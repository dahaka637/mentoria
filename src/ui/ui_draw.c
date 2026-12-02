// ui_draw.c — comandos de desenho da árvore e os alvos do mouse para o quadro seguinte.
//
// Ordem: pré-ordem (fundo e borda do nó → texto ou ícone → filhos → barra de rolagem → anel de
// foco). Um nó esmaecido (fade) envolve tudo isso numa opacidade de grupo (r_push_alpha). Os
// nós flutuantes entram numa fila e são desenhados depois de todos os outros, só com o recorte
// da janela e com a opacidade herdada dos ancestrais. Os alvos do mouse saem na mesma ordem do
// desenho, então o último alvo que contém um ponto é o que está por cima dele.

// ---- Barra de rolagem ---------------------------------------------------------------------

typedef struct UI_Scrollbar {
    Rect hit;       // faixa que responde ao mouse: polegar e margens, na altura visível toda
    Rect thumb;     // polegar, em pixels inteiros
    f32 max_scroll; // px
    f32 travel;     // px que o polegar percorre de uma ponta à outra do trilho
} UI_Scrollbar;

// Geometria da barra de um contêiner a partir do último layout dele (retângulo visível,
// conteúdo e rolagem guardados no cache). false se o conteúdo cabe: sem barra.
static bool ui_scrollbar_layout(const UI_State *ui, const UI_CacheEntry *entry, UI_Scrollbar *bar)
{
    Rect view = entry->clip;
    f32 visible = rect_height(view);
    f32 max_scroll = ui_scroll_limit(entry->content_height, visible);
    if (max_scroll <= 0.0f) {
        return false;
    }
    f32 margin = ui_px_crisp(ui, UI_SCROLLBAR_MARGIN_DP);
    f32 width = ui_px_crisp(ui, UI_SCROLLBAR_WIDTH_DP);
    f32 track = MAX(0.0f, visible - 2.0f * margin);
    // Altura proporcional à fração visível (o conteúdo é maior que a área: sem divisão por 0).
    f32 proportional = ui_round(track * visible / entry->content_height);
    f32 length = MIN(track, MAX(ui_px_crisp(ui, UI_SCROLLBAR_MIN_THUMB_DP), proportional));
    f32 travel = track - length;
    f32 offset = ui_round(travel * f32_clamp(entry->scroll / max_scroll, 0.0f, 1.0f));
    f32 right = view.x1 - margin;
    f32 top = view.y0 + margin + offset;
    *bar = (UI_Scrollbar) {
        .hit = {right - width - margin, view.y0, view.x1, view.y1},
        .thumb = {right - width, top, right, top + length},
        .max_scroll = max_scroll,
        .travel = travel,
    };
    return true;
}

// ---- Alvos do mouse -----------------------------------------------------------------------

// Recomeça as listas de alvos, com capacidade para o quadro que está sendo terminado.
static void ui_targets_begin(UI_State *ui)
{
    arena_clear(ui->targets_arena);
    // Cada clicável ou flutuante dá no máximo um alvo; cada rolável, mais um (a barra).
    ui->hit_capacity =
        ui->clickable_count + ui->floating_count + ui->scroll_count + ui->blocker_count;
    ui->hits = PUSH_ARRAY_NO_ZERO(ui->targets_arena, UI_Hit, ui->hit_capacity);
    ui->hit_count = 0;
    ui->scroll_target_capacity = ui->scroll_count;
    ui->scroll_targets =
        PUSH_ARRAY_NO_ZERO(ui->targets_arena, UI_ScrollTarget, ui->scroll_target_capacity);
    ui->scroll_target_count = 0;
    ui->focus_order_capacity = ui->focusable_count;
    ui->focus_order = PUSH_ARRAY_NO_ZERO(ui->targets_arena, UI_Id, ui->focus_order_capacity);
    ui->focus_order_count = 0;
}

static UI_Hit *ui_hit_push(UI_State *ui, Rect rect, UI_Id id, UI_HitKind kind, bool focusable,
                           UI_Cursor cursor)
{
    if (rect_is_empty(rect)) {
        return nullptr; // nada visível: não há onde clicar
    }
    ASSERT(ui->hit_count < ui->hit_capacity);
    ui->hits[ui->hit_count] =
        (UI_Hit) {.rect = rect, .id = id, .kind = kind, .focusable = focusable, .cursor = cursor};
    return &ui->hits[ui->hit_count++];
}

// ---- Desenho ------------------------------------------------------------------------------

// O vidro: o trecho da imagem de fundo atrás do nó, 1:1, nos cantos dele. O que passa da janela
// fica de fora; o canto do lado cortado fica reto (ele cai fora da área de desenho). Com o nó
// inteiro na imagem, o fundo do nó vai junto, como tinta (r_image_tint: uma passada, os mesmos
// pixels da imagem seguida da caixa): devolve true, e a caixa do nó fica só com a borda.
static bool ui_draw_backdrop(const UI_State *ui, R_Frame *render, const UI_Node *node)
{
    Bitmap image = ui->backdrop;
    if (!node->backdrop || image.pixels == nullptr) {
        return false;
    }
    Rect r = node->rect;
    i32 x0 = ui_i32(floorf(r.x0 + 0.5f));
    i32 y0 = ui_i32(floorf(r.y0 + 0.5f));
    i32 x1 = ui_i32(floorf(r.x1 + 0.5f));
    i32 y1 = ui_i32(floorf(r.y1 + 0.5f));
    i32 cx0 = MAX(x0, 0);
    i32 cy0 = MAX(y0, 0);
    i32 cx1 = MIN(x1, image.width);
    i32 cy1 = MIN(y1, image.height);
    if (cx1 <= cx0 || cy1 <= cy0) {
        return false;
    }
    Bitmap view = {
        .pixels = image.pixels + (u64) cy0 * (u64) image.stride + (u64) cx0,
        .width = cx1 - cx0,
        .height = cy1 - cy0,
        .stride = image.stride,
        .id = image.id, // um recorte da mesma imagem: os mesmos pixels enquanto o id valer
    };
    bool left = cx0 > x0;
    bool top = cy0 > y0;
    bool right = cx1 < x1;
    bool bottom = cy1 < y1;
    R_Corners radius = node->radius;
    radius.top_left = left || top ? 0.0f : radius.top_left;
    radius.top_right = right || top ? 0.0f : radius.top_right;
    radius.bottom_right = right || bottom ? 0.0f : radius.bottom_right;
    radius.bottom_left = left || bottom ? 0.0f : radius.bottom_left;
    // A caixa do nó tem o mesmo retângulo (os do layout são inteiros) e os mesmos cantos da imagem
    // quando nada foi cortado: aí o fundo vira a tinta do vidro.
    bool whole = !left && !top && !right && !bottom && (f32) x0 == r.x0 && (f32) y0 == r.y0 &&
                 (f32) x1 == r.x1 && (f32) y1 == r.y1;
    if (whole && color_a(node->background) > 0) {
        r_image_tint(render, cx0, cy0, view, radius, true, node->background);
        return true;
    }
    r_image(render, cx0, cy0, view, radius, true);
    return false;
}

// O fundo e a borda do nó; `tinted`: o fundo já foi com o vidro (ui_draw_backdrop), só a borda.
static void ui_draw_box(R_Frame *render, const UI_Node *node, bool tinted)
{
    bool fill = !tinted && color_a(node->background) > 0;
    bool border = color_a(node->border_color) > 0 && node->border > 0.0f;
    if (!fill && !border) {
        return;
    }
    R_Box box = {
        .rect = node->rect,
        .fill = fill ? node->background : 0,
        .border_color = border ? node->border_color : 0,
        .border_width = border ? node->border : 0.0f,
        .radius = node->radius,
    };
    r_box(render, &box);
}

// O polegar fica ativo enquanto a rolagem anda, durante o arraste e com o mouse perto da borda
// direita; depois da última atividade, espera UI_SCROLLBAR_REST_MS e volta ao repouso. Mouse
// parado perto da borda não agenda despertares: sair de lá já é um evento.
static f32 ui_scrollbar_activity(UI_State *ui, const UI_Node *node, Rect visible)
{
    UI_CacheEntry *entry = node->entry;
    Rect edge = {visible.x1 - ui_px(ui, UI_SCROLLBAR_NEAR_DP), visible.y0, visible.x1, visible.y1};
    bool active = ui->drag_id == node->id || !ui_tween_done(ui, &entry->scroll_tween) ||
                  (ui->mouse_inside && rect_contains(edge, ui->mouse));
    f32 target = 0.0f;
    if (active) {
        entry->thumb_active_us = ui->now_us;
        target = 1.0f;
    } else if (entry->thumb_active_us != 0) {
        u64 rest = entry->thumb_active_us + ui_ms_to_us(UI_SCROLLBAR_REST_MS);
        if (ui->now_us < rest) {
            target = 1.0f;
            ui_wake_at(ui, rest);
        }
    }
    if (target != entry->thumb.to) {
        u32 duration = target > 0.0f ? UI_DURATION_FAST : UI_DURATION_SHORT;
        ui_tween_start(ui, &entry->thumb, ui_tween_sample(ui, &entry->thumb), target,
                       ui_motion(duration));
    }
    return ui_tween_value(ui, &entry->thumb);
}

static void ui_draw_scrollbar(UI_State *ui, R_Frame *render, const UI_Node *node)
{
    UI_Scrollbar bar = {0};
    if (!ui_scrollbar_layout(ui, node->entry, &bar)) {
        return;
    }
    Rect visible = rect_intersect(node->viewport, node->clip);
    if (!node->inert) {
        ui_hit_push(ui, rect_intersect(bar.hit, visible), node->id, UI_HIT_SCROLLBAR, false,
                    UI_CURSOR_DEFAULT);
    }
    f32 active = ui_scrollbar_activity(ui, node, visible);
    f32 radius = rect_width(bar.thumb) * 0.5f;
    R_Box thumb = {
        .rect = bar.thumb,
        .fill = color_mix(ui->scrollbar_color, ui->scrollbar_active_color, active),
        .radius = {radius, radius, radius, radius},
    };
    r_box(render, &thumb);
}

// Anel de 2 dp (UI_FocusRing): por fora, a 2 dp do nó com os cantos do nó mais a folga e a
// espessura; por dentro, na borda do retângulo recuado, com os cantos dados. Entra por
// opacidade quando o foco visível chega ao nó.
static void ui_draw_focus_ring(UI_State *ui, R_Frame *render, const UI_Node *node, f32 alpha)
{
    f32 ring = ui_px_crisp(ui, UI_FOCUS_RING_DP);
    Rect outer = {0};
    R_Corners radius = {0};
    if (node->ring_inside) {
        const Rect *inset = &node->ring_inset;
        outer = (Rect) {node->rect.x0 + inset->x0, node->rect.y0 + inset->y0,
                        node->rect.x1 - inset->x1, node->rect.y1 - inset->y1};
        radius = (R_Corners) {node->ring_radius, node->ring_radius, node->ring_radius,
                              node->ring_radius};
    } else {
        f32 out = ui_px_crisp(ui, UI_FOCUS_RING_GAP_DP) + ring;
        outer = (Rect) {node->rect.x0 - out, node->rect.y0 - out, node->rect.x1 + out,
                        node->rect.y1 + out};
        radius = (R_Corners) {
            node->radius.top_left + out,
            node->radius.top_right + out,
            node->radius.bottom_right + out,
            node->radius.bottom_left + out,
        };
    }
    R_Box box = {
        .rect = outer,
        .border_color = ui->focus_ring_color,
        .border_width = ring,
        .radius = radius,
    };
    r_push_alpha(render, alpha);
    r_box(render, &box);
    r_pop_alpha(render);
}

static void ui_draw_node(UI_State *ui, R_Frame *render, const UI_Node *node)
{
    bool faded = node->alpha < 1.0f;
    if (faded) {
        r_push_alpha(render, node->alpha);
    }
    Rect visible = rect_intersect(node->rect, node->clip);
    if (!rect_is_empty(visible)) {
        ui_draw_box(render, node, ui_draw_backdrop(ui, render, node));
    }
    if (node->inert) {
        // Camada saindo: aparece, mas o mouse já passa para o que está embaixo.
    } else if (node->scrim) {
        ui_hit_push(ui, visible, node->id, UI_HIT_SCRIM, false, UI_CURSOR_DEFAULT);
    } else if ((node->flags & UI_NODE_CLICKABLE) != 0) {
        bool enabled = (node->flags & UI_NODE_DISABLED) == 0;
        // Desabilitado não interage, mas continua cobrindo o que está embaixo. Focável só o que o
        // Tab alcança: com um modal aberto, a página atrás não (como na árvore semântica).
        bool reachable = !ui->modal_built || node->in_modal;
        UI_Hit *hit = ui_hit_push(ui, visible, node->id, enabled ? UI_HIT_NODE : UI_HIT_BLOCKER,
                                  enabled && reachable && (node->flags & UI_NODE_FOCUSABLE) != 0,
                                  node->cursor);
        if (hit != nullptr) {
            hit->keep_focus = (node->flags & UI_NODE_KEEP_FOCUS) != 0;
        }
    } else if ((node->flags & (UI_NODE_FLOATING | UI_NODE_PASSTHROUGH)) == UI_NODE_FLOATING ||
               node->blocker) {
        // Painel por cima de outros nós (ou a caixa de um modal sobre o véu dele).
        ui_hit_push(ui, visible, 0, UI_HIT_BLOCKER, false, UI_CURSOR_DEFAULT);
    }
    if (node->text != nullptr) {
        ui_text_draw(ui, render, node);
    } else if (node->icon != nullptr) {
        ui_icon_draw(ui, render, node);
    } else if (node->image != nullptr) {
        ui_image_draw(render, node);
    }
    if (node->paint != nullptr && !rect_is_empty(visible)) {
        node->paint(node->paint_user, render, node->rect, visible);
    }

    bool clips = (node->flags & UI_NODE_CLIP) != 0;
    bool scrolls = (node->flags & UI_NODE_SCROLL_Y) != 0;
    if (clips) {
        r_push_clip(render, node->viewport);
    }
    // Com um modal aberto, a roda e as teclas de rolagem não chegam ao que está atrás dele.
    if (scrolls && !node->inert && (!ui->modal_built || node->in_modal)) {
        // Pré-ordem: um rolável interno entra depois dos que o contêm.
        ASSERT(ui->scroll_target_count < ui->scroll_target_capacity);
        ui->scroll_targets[ui->scroll_target_count++] =
            (UI_ScrollTarget) {rect_intersect(node->viewport, node->clip), node->id};
    }
    for (UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        if (ui_is_floating(child)) {
            ASSERT(ui->floating_queue_count < ui->floating_count);
            ui->floating_queue[ui->floating_queue_count++] = child;
        } else {
            ui_draw_node(ui, render, child);
        }
    }
    if (clips) {
        r_pop_clip(render);
    }
    if (scrolls) {
        ui_draw_scrollbar(ui, render, node);
    }
    bool can_focus = (node->flags & (UI_NODE_FOCUSABLE | UI_NODE_DISABLED)) == UI_NODE_FOCUSABLE;
    if (can_focus && !node->ring_none && node->id == ui->focus_id && ui->focus_visible) {
        ui_draw_focus_ring(ui, render, node, ui_tween_value(ui, &ui->focus_fade));
    } else if (can_focus && !node->ring_none && ui_signal(ui, node->id).focus_visible) {
        ui_draw_focus_ring(ui, render, node, 1.0f); // o foco forçado (ui_force_signal)
    }
    if (faded) {
        r_pop_alpha(render);
    }
}

static void ui_draw_tree(UI_State *ui, R_Frame *render)
{
    ui->floating_queue = PUSH_ARRAY_NO_ZERO(ui->frame_arena, UI_Node *, ui->floating_count);
    ui->floating_queue_count = 0;
    ui_draw_node(ui, render, ui->root);
    // Flutuantes por último, na ordem de construção; os aninhados entram no fim da fila. Cada
    // um herda a opacidade dos ancestrais (o fade dele mesmo vem em ui_draw_node).
    for (u32 i = 0; i < ui->floating_queue_count; i++) {
        const UI_Node *node = ui->floating_queue[i];
        f32 inherited = node->parent->opacity;
        if (inherited < 1.0f) {
            r_push_alpha(render, inherited);
        }
        ui_draw_node(ui, render, node);
        if (inherited < 1.0f) {
            r_pop_alpha(render);
        }
    }
}
