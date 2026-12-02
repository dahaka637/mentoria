// ui_layout.c — layout da árvore do quadro, na ordem descrita no topo de ui.h:
//
//   1 e 4a. ui_measure: tamanhos de conteúdo, de baixo para cima (pref e min_size).
//   2 e 4b. ui_size_children: tamanhos finais, de cima para baixo (GROW por peso com min/max,
//           PERCENT, FIT e REVEAL, encolhimento dos maiores primeiro, eixo cruzado).
//   3.      quebra de linhas dos textos com as larguras finais (ui_text_wrap).
//   5.      ui_place: alinhamento, gap, rolagem (animada), deslocamento e opacidade da
//           subárvore, arredondamento para pixels e recortes.
//
// Tudo em pixels; os estilos já chegam convertidos de dp na construção dos nós.

static u32 ui_main_axis(const UI_Node *node)
{
    return node->direction == UI_DIRECTION_ROW ? UI_AXIS_X : UI_AXIS_Y;
}

static bool ui_is_floating(const UI_Node *node) { return (node->flags & UI_NODE_FLOATING) != 0; }

// Fora do fluxo (flutuantes e absolutos): não pesam no tamanho do pai nem empurram os irmãos.
static bool ui_is_out_of_flow(const UI_Node *node)
{
    return (node->flags & (UI_NODE_FLOATING | UI_NODE_ABSOLUTE)) != 0;
}

static f32 ui_clamp_size(f32 size, const UI_AxisLayout *axis)
{
    return MIN(MAX(size, axis->min), axis->max);
}

// ---- Listas virtuais (ui_list.c) ----------------------------------------------------------
// No eixo vertical de uma lista, os itens entram na ordem, construídos ou não: o construído com o
// tamanho do nó, o outro com a altura declarada. São as mesmas somas, na mesma ordem, que a lista
// inteira construída faria (a lista não tem gap), então os números saem iguais bit a bit.

// O nó do item `index`, se ele foi construído; `*next` anda pelos filhos (em ordem de índice).
static UI_Node *ui_list_take(UI_Node **next, u32 index)
{
    UI_Node *child = *next;
    if (child != nullptr && child->list_index == index) {
        *next = child->next_sibling;
        return child;
    }
    return nullptr;
}

// Soma na ordem dos itens: o pref (`sizes` falso) ou o tamanho final de cada construído, e a
// altura declarada dos outros; com `total_min`, também os mínimos.
static void ui_list_sum(UI_Node *node, u32 axis, bool sizes, f32 *total, f32 *total_min)
{
    const UI_ListBlock *list = node->list;
    UI_Node *next = node->first_child;
    for (u32 i = 0; i < list->count; i++) {
        const UI_Node *child = ui_list_take(&next, i);
        if (child != nullptr) {
            const UI_AxisLayout *c = &child->axis[axis];
            *total += sizes ? c->size : c->pref;
            if (total_min != nullptr) {
                *total_min += c->min_size;
            }
        } else {
            *total += list->heights[i];
            if (total_min != nullptr) {
                *total_min += list->heights[i];
            }
        }
    }
    ASSERT(next == nullptr && "filho da lista sem o índice de um item");
}

// ---- Passos 1 e 4a: tamanhos de conteúdo ----------------------------------------------------

static void ui_measure(UI_Node *node, u32 axis)
{
    f32 content = 0.0f;     // o que o conteúdo pede
    f32 content_min = 0.0f; // até onde o conteúdo aceita encolher
    if (node->text != nullptr) {
        const UI_TextBlock *text = node->text;
        if (axis == UI_AXIS_X) {
            content = text->natural_width;
            content_min = text->min_width;
        } else {
            content = (f32) text->line_count * text->line_height;
            content_min = content;
        }
    } else {
        bool main = ui_main_axis(node) == axis;
        bool listed = main && node->list != nullptr; // a soma vai na ordem dos itens (abaixo)
        u32 flow_count = 0;
        for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
            ui_measure(child, axis);
            if (ui_is_out_of_flow(child)) {
                continue; // não pesa no tamanho do pai
            }
            const UI_AxisLayout *c = &child->axis[axis];
            if (listed) {
                // somado em ui_list_sum
            } else if (main) {
                content += c->pref;
                content_min += c->min_size;
            } else {
                content = MAX(content, c->pref);
                content_min = MAX(content_min, c->min_size);
            }
            flow_count++;
        }
        if (listed) {
            ui_list_sum(node, axis, false, &content, &content_min);
        } else if (main && flow_count > 1) {
            f32 gaps = node->gap * (f32) (flow_count - 1);
            content += gaps;
            content_min += gaps;
        }
    }

    UI_AxisLayout *a = &node->axis[axis];
    switch (a->kind) {
    case UI_SIZE_FIXED:
        a->pref = a->value;
        a->min_size = a->value;
        break;
    case UI_SIZE_GROW:
    case UI_SIZE_PERCENT:
        // O tamanho vem do pai; para cima, contribuem só com o próprio mínimo.
        a->pref = a->min;
        a->min_size = a->min;
        break;
    case UI_SIZE_FIT:
    case UI_SIZE_REVEAL: {
        f32 padding = a->pad_start + a->pad_end;
        a->pref = ui_clamp_size(content + padding, a);
        // Quem recorta pode ficar menor que o conteúdo (o resto é cortado ou rolado), como
        // overflow diferente de visible no CSS: o mínimo dele é só o do estilo.
        a->min_size =
            (node->flags & UI_NODE_CLIP) != 0 ? a->min : ui_clamp_size(content_min + padding, a);
        if (a->kind == UI_SIZE_REVEAL) {
            // A fração do tamanho natural; abaixo de 1 o nó recorta (ui_node_set_style).
            a->natural = a->pref;
            a->pref *= a->value;
            a->min_size = MIN(a->min_size, a->pref);
        }
        break;
    }
    }
}

// ---- Passos 2 e 4b: tamanhos finais ---------------------------------------------------------

// Fora do fluxo: dimensionados contra o espaço interno do pai.
static f32 ui_floating_size(const UI_AxisLayout *a, f32 inner)
{
    switch (a->kind) {
    case UI_SIZE_FIXED:
        return a->value;
    case UI_SIZE_FIT:
    case UI_SIZE_REVEAL:
        return a->pref;
    case UI_SIZE_GROW:
        return ui_clamp_size(inner, a);
    case UI_SIZE_PERCENT:
        return ui_clamp_size(a->value * inner, a);
    }
    UNREACHABLE();
}

static bool ui_is_flow_grow(const UI_Node *node, u32 axis)
{
    return !ui_is_out_of_flow(node) && node->axis[axis].kind == UI_SIZE_GROW;
}

// Divide `space` entre os filhos GROW do fluxo, proporcional ao peso, respeitando min e max.
// É o algoritmo do flexbox (CSS Flexbox, 9.7): calcula as partes, e se a soma das violações
// é positiva congela quem ficou no mínimo (negativa: no máximo) e redistribui o resto. Cada
// volta com violação congela alguém, então termina em até n + 1 voltas.
static void ui_distribute_grow(UI_Node *node, u32 axis, f32 space)
{
    for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        child->grow_frozen = false;
    }
    for (;;) {
        f32 weight = 0.0f;
        f32 remaining = space;
        for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
            if (!ui_is_flow_grow(child, axis)) {
                continue;
            }
            if (child->grow_frozen) {
                remaining -= child->axis[axis].size;
            } else {
                weight += child->axis[axis].value;
            }
        }
        if (weight <= 0.0f) {
            return;
        }
        f32 violation = 0.0f;
        for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
            if (ui_is_flow_grow(child, axis) && !child->grow_frozen) {
                UI_AxisLayout *c = &child->axis[axis];
                f32 target = remaining * (c->value / weight);
                c->size = ui_clamp_size(target, c);
                violation += c->size - target;
            }
        }
        if (fabsf(violation) <= UI_LAYOUT_EPSILON) {
            return;
        }
        for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
            if (ui_is_flow_grow(child, axis) && !child->grow_frozen) {
                const UI_AxisLayout *c = &child->axis[axis];
                f32 target = remaining * (c->value / weight);
                child->grow_frozen = violation > 0.0f ? c->size > target : c->size < target;
            }
        }
    }
}

static bool ui_can_shrink(const UI_Node *node, u32 axis)
{
    const UI_AxisLayout *a = &node->axis[axis];
    bool shrinks = a->kind == UI_SIZE_FIT || a->kind == UI_SIZE_GROW || a->kind == UI_SIZE_REVEAL;
    return !ui_is_out_of_flow(node) && shrinks && a->size > a->min_size;
}

// Tira `overflow` dos filhos FIT, REVEAL e GROW do fluxo, os maiores primeiro, sem passar do mínimo
// de cada um (FIXED e PERCENT não encolhem). Cada volta baixa o grupo dos maiores até o próximo
// tamanho, ou só o que falta: toda volta acaba o excesso, junta dois grupos ou leva alguém ao
// mínimo, então bastam 2n + 1 voltas. O limite explícito protege contra a estagnação de ponto
// flutuante com tamanhos absurdos (quando size − passo == size).
static void ui_shrink(UI_Node *node, u32 axis, f32 overflow, u32 flow_count)
{
    for (u32 pass = 0; pass < 2 * flow_count + 1 && overflow > UI_LAYOUT_EPSILON; pass++) {
        f32 largest = 0.0f;
        f32 second = 0.0f;
        u32 count = 0;
        for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
            if (!ui_can_shrink(child, axis)) {
                continue;
            }
            f32 size = child->axis[axis].size;
            if (size > largest) {
                second = largest;
                largest = size;
                count = 1;
            } else if (size == largest) {
                count++;
            } else {
                second = MAX(second, size);
            }
        }
        if (count == 0) {
            return; // ninguém mais encolhe: o conteúdo transborda
        }
        f32 step = overflow / (f32) count;
        f32 target = largest - step > second ? largest - step : second;
        for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
            UI_AxisLayout *c = &child->axis[axis];
            if (ui_can_shrink(child, axis) && c->size == largest) {
                f32 next = MAX(target, c->min_size);
                overflow -= c->size - next;
                c->size = next;
            }
        }
    }
}

static void ui_size_main(UI_Node *node, u32 axis, f32 inner)
{
    u32 flow_count = 0;
    bool has_grow = false;
    f32 used = 0.0f;     // filhos que não são GROW
    f32 grow_min = 0.0f; // mínimos dos GROW
    for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        UI_AxisLayout *c = &child->axis[axis];
        if (ui_is_out_of_flow(child)) {
            c->size = ui_floating_size(c, inner);
            continue;
        }
        flow_count++;
        switch (c->kind) {
        case UI_SIZE_FIXED:
            c->size = c->value;
            used += c->size;
            break;
        case UI_SIZE_FIT:
        case UI_SIZE_REVEAL:
            c->size = c->pref;
            used += c->size;
            break;
        case UI_SIZE_PERCENT:
            c->size = ui_clamp_size(c->value * inner, c);
            used += c->size;
            break;
        case UI_SIZE_GROW:
            c->size = c->min;
            grow_min += c->min;
            has_grow = true;
            break;
        }
    }
    if (node->list != nullptr) {
        ASSERT(!has_grow && "item de lista com GROW na altura");
        used = 0.0f;
        ui_list_sum(node, axis, true, &used, nullptr);
    }
    f32 available = inner - (flow_count > 1 ? node->gap * (f32) (flow_count - 1) : 0.0f);
    if (has_grow && available - used > grow_min) {
        ui_distribute_grow(node, axis, available - used);
        return;
    }
    // Falta espaço. Na rolagem vertical nada encolhe na vertical: o excesso vira conteúdo.
    bool scrolls = axis == UI_AXIS_Y && (node->flags & UI_NODE_SCROLL_Y) != 0;
    f32 overflow = used + grow_min - available;
    if (!scrolls && overflow > UI_LAYOUT_EPSILON) {
        ui_shrink(node, axis, overflow, flow_count);
    }
}

static void ui_size_cross(UI_Node *node, u32 axis, f32 inner)
{
    bool unlimited = axis == UI_AXIS_Y && (node->flags & UI_NODE_SCROLL_Y) != 0;
    for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        UI_AxisLayout *c = &child->axis[axis];
        if (ui_is_out_of_flow(child)) {
            c->size = ui_floating_size(c, inner);
            continue;
        }
        switch (c->kind) {
        case UI_SIZE_FIXED:
            c->size = c->value;
            break;
        case UI_SIZE_FIT:
            // Limitado ao espaço interno (texto quebra linhas para caber); o min do estilo vence.
            c->size = unlimited ? c->pref : MAX(MIN(c->pref, inner), c->min);
            break;
        case UI_SIZE_REVEAL:
            // A fração já levou o min em conta (é a do tamanho FIT): fechar chega a zero.
            c->size = unlimited ? c->pref : MIN(c->pref, inner);
            break;
        case UI_SIZE_GROW:
            c->size = ui_clamp_size(inner, c);
            break;
        case UI_SIZE_PERCENT:
            c->size = ui_clamp_size(c->value * inner, c);
            break;
        }
    }
}

// Tamanho em que os filhos se arrumam: o final, menos na revelação incompleta, em que é o
// natural (os filhos ficam no lugar de quando o nó estiver inteiro e vão aparecendo pelo
// recorte, sem encolher nem se espremer).
static f32 ui_children_frame(const UI_AxisLayout *a)
{
    return a->kind == UI_SIZE_REVEAL && a->value < 1.0f ? MAX(a->size, a->natural) : a->size;
}

static void ui_size_children(UI_Node *node, u32 axis)
{
    if (node->first_child == nullptr) {
        return;
    }
    const UI_AxisLayout *a = &node->axis[axis];
    f32 inner = MAX(0.0f, ui_children_frame(a) - a->pad_start - a->pad_end);
    if (ui_main_axis(node) == axis) {
        ui_size_main(node, axis, inner);
    } else {
        ui_size_cross(node, axis, inner);
    }
    for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        ui_size_children(child, axis);
    }
}

// ---- Passo 5: posições ----------------------------------------------------------------

// Rolagem do contêiner neste quadro: o valor da animação (se houver), limitado ao conteúdo
// recém-medido. Animação terminada assenta com o alvo também dentro do limite (o conteúdo pode
// ter encolhido, ou o alvo foi pedido antes de o conteúdo crescer).
static f32 ui_place_scroll(UI_State *ui, UI_CacheEntry *entry, f32 max_scroll)
{
    f32 value = ui_tween_value(ui, &entry->scroll_tween);
    if (ui_tween_done(ui, &entry->scroll_tween)) {
        value = f32_clamp(value, 0.0f, max_scroll);
        ui_tween_set(&entry->scroll_tween, value);
    }
    entry->scroll = f32_clamp(value, 0.0f, max_scroll);
    return ui_round(entry->scroll);
}

// Posiciona os filhos de `node` (cuja posição o pai já definiu) e desce na árvore. Também
// atualiza o cache (retângulo, recorte, conteúdo e rolagem) e refaz a ordem do Tab, que é a
// ordem de construção (a pré-ordem da árvore, flutuantes no lugar em que foram criados).
// `shift` é o deslocamento (px inteiros) e `opacity` a opacidade acumulados dos ancestrais.
static void ui_place(UI_State *ui, UI_Node *node, Rect clip, V2 shift, f32 opacity)
{
    const UI_AxisLayout *ax = &node->axis[UI_AXIS_X];
    const UI_AxisLayout *ay = &node->axis[UI_AXIS_Y];
    node->shift = v2_add(shift, node->translate);
    node->opacity = opacity * node->alpha;
    // Arredonda as posições absolutas de início e fim, não a largura: irmãos adjacentes têm a
    // mesma fronteira em ponto flutuante e nunca deixam fresta nem se sobrepõem. O
    // deslocamento é inteiro: a subárvore anda inteira, sem mudar nenhum arredondamento.
    Rect rect = {ui_round(ax->pos), ui_round(ay->pos), ui_round(ax->pos + ax->size),
                 ui_round(ay->pos + ay->size)};
    // Um nó mais fino que 1 px (a divisória de 1 dp numa escala abaixo de 1) não some no
    // arredondamento: conforme a posição, as duas bordas cairiam no mesmo pixel. Fica com 1 px a
    // partir do início arredondado.
    if (ax->size > 0.0f && rect.x1 <= rect.x0) {
        rect.x1 = rect.x0 + 1.0f;
    }
    if (ay->size > 0.0f && rect.y1 <= rect.y0) {
        rect.y1 = rect.y0 + 1.0f;
    }
    node->rect = ui_rect_offset(rect, node->shift);
    node->clip = clip;
    Rect children_clip = clip;
    if ((node->flags & UI_NODE_CLIP) != 0) {
        node->viewport = ui_rect_inset(node->rect, node->border);
        children_clip = rect_intersect(clip, node->viewport);
    }
    // Com um modal aberto, o Tab circula só dentro dele (foco preso).
    bool can_focus = (node->flags & (UI_NODE_FOCUSABLE | UI_NODE_DISABLED)) == UI_NODE_FOCUSABLE;
    if (can_focus && !node->inert && (!ui->modal_built || node->in_modal)) {
        ASSERT(ui->focus_order_count < ui->focus_order_capacity);
        ui->focus_order[ui->focus_order_count++] = node->id;
    }
    if (node->id != 0 && node->id == ui->focus_id) {
        ui->focus_node = node;
    }

    bool row = node->direction == UI_DIRECTION_ROW;
    u32 main = row ? UI_AXIS_X : UI_AXIS_Y;
    u32 cross = row ? UI_AXIS_Y : UI_AXIS_X;
    f32 start[UI_AXIS_COUNT];
    f32 inner[UI_AXIS_COUNT];
    for (u32 a = 0; a < UI_AXIS_COUNT; a++) {
        const UI_AxisLayout *layout = &node->axis[a];
        start[a] = layout->pos + layout->pad_start;
        inner[a] = MAX(0.0f, ui_children_frame(layout) - layout->pad_start - layout->pad_end);
    }

    // Extensão dos filhos do fluxo: soma (com os gaps) no eixo principal, maior no cruzado.
    f32 extent = 0.0f;
    f32 cross_extent = 0.0f;
    u32 flow_count = 0;
    for (const UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        if (!ui_is_out_of_flow(child)) {
            extent += child->axis[main].size;
            cross_extent = MAX(cross_extent, child->axis[cross].size);
            flow_count++;
        }
    }
    if (node->list != nullptr) {
        extent = 0.0f;
        ui_list_sum(node, main, true, &extent, nullptr);
    } else if (flow_count > 1) {
        extent += node->gap * (f32) (flow_count - 1);
    }

    f32 scroll = 0.0f; // deslocamento da rolagem, px inteiros
    UI_CacheEntry *entry = node->entry;
    if (entry != nullptr) {
        entry->rect = node->rect;
        entry->clip = (node->flags & UI_NODE_CLIP) != 0 ? node->viewport : node->rect;
        if ((node->flags & UI_NODE_SCROLL_Y) != 0) {
            // O conteúdo rola dentro da borda: o padding faz parte dele.
            f32 padding = ay->pad_start + ay->pad_end - 2.0f * node->border;
            entry->content_height = (main == UI_AXIS_Y ? extent : cross_extent) + padding;
            // Conteúdo que encolheu puxa a rolagem de volta para dentro do limite.
            f32 max_scroll = ui_scroll_limit(entry->content_height, rect_height(node->viewport));
            scroll = ui_place_scroll(ui, entry, max_scroll);
        }
    }

    // Conteúdo maior que o espaço fica alinhado ao início (senão parte dele seria inalcançável).
    f32 free = inner[main] - extent;
    f32 cursor = start[main] + (free > 0.0f ? ui_align_offset(node->align[main], free) : 0.0f);
    if (main == UI_AXIS_Y) {
        cursor -= scroll;
    }
    Rect window = {0.0f, 0.0f, (f32) ui->width, (f32) ui->height};
    if (node->list != nullptr) {
        // Lista virtual: os itens na ordem; o não construído só avança o cursor pela altura
        // declarada. Se um deles cai na área visível, este quadro saiu com um buraco: outro quadro
        // constrói os certos (ui_list_begin parte deste layout).
        const UI_ListBlock *list = node->list;
        UI_Node *next = node->first_child;
        for (u32 i = 0; i < list->count; i++) {
            UI_Node *child = ui_list_take(&next, i);
            if (child == nullptr) {
                f32 top = cursor + node->shift.y;
                f32 height = list->heights[i];
                if (height > 0.0f && top < children_clip.y1 && top + height > children_clip.y0 &&
                    !rect_is_empty(children_clip)) {
                    ui->animating = true;
                }
                cursor = cursor + height;
                cursor += node->gap;
                continue;
            }
            UI_AxisLayout *child_main = &child->axis[main];
            UI_AxisLayout *child_cross = &child->axis[cross];
            child_main->pos = cursor;
            cursor = child_main->pos + child_main->size;
            cursor += node->gap;
            f32 cross_free = inner[cross] - child_cross->size;
            child_cross->pos =
                start[cross] +
                (cross_free > 0.0f ? ui_align_offset(node->align[cross], cross_free) : 0.0f);
            ui_place(ui, child, children_clip, node->shift, node->opacity);
        }
        return;
    }
    for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        if (ui_is_out_of_flow(child)) {
            // No espaço interno do pai; o deslocamento e a opacidade do pai valem também para
            // ele. O flutuante fica acima dos recortes dos ancestrais e não rola com o pai; o
            // absoluto, no lugar dele na árvore, rola e é recortado como os irmãos.
            bool floating = ui_is_floating(child);
            for (u32 a = 0; a < UI_AXIS_COUNT; a++) {
                UI_AxisLayout *layout = &child->axis[a];
                layout->pos = start[a] +
                              ui_align_offset(child->float_align[a], inner[a] - layout->size) +
                              child->float_offset[a];
            }
            if (!floating) {
                child->axis[UI_AXIS_Y].pos -= scroll;
            }
            ui_place(ui, child, floating ? window : children_clip, node->shift, node->opacity);
            continue;
        }
        UI_AxisLayout *child_main = &child->axis[main];
        UI_AxisLayout *child_cross = &child->axis[cross];
        child_main->pos = cursor;
        cursor = child_main->pos + child_main->size; // o fim exato deste é o início do próximo
        cursor += node->gap;
        f32 cross_free = inner[cross] - child_cross->size;
        child_cross->pos =
            start[cross] +
            (cross_free > 0.0f ? ui_align_offset(node->align[cross], cross_free) : 0.0f);
        if (cross == UI_AXIS_Y) {
            child_cross->pos -= scroll;
        }
        ui_place(ui, child, children_clip, node->shift, node->opacity);
    }
}

// ---- Os passos em ordem ------------------------------------------------------------------

static void ui_layout(UI_State *ui)
{
    UI_Node *root = ui->root;
    ui_measure(root, UI_AXIS_X);
    root->axis[UI_AXIS_X].size = root->axis[UI_AXIS_X].value;
    ui_size_children(root, UI_AXIS_X);
    for (UI_TextBlock *text = ui->first_text; text != nullptr; text = text->next) {
        ui_text_wrap(ui->frame_arena, text, text->node->axis[UI_AXIS_X].size);
    }
    ui_measure(root, UI_AXIS_Y);
    root->axis[UI_AXIS_Y].size = root->axis[UI_AXIS_Y].value;
    ui_size_children(root, UI_AXIS_Y);
    Rect window = {0.0f, 0.0f, (f32) ui->width, (f32) ui->height};
    ui_place(ui, root, window, v2(0.0f, 0.0f), 1.0f);
}
