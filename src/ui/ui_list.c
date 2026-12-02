// ui_list.c — listas virtuais (ui.h, "Listas longas"): a faixa de itens que cada quadro constrói.
//
// A faixa sai das contas do quadro anterior: o topo da lista no conteúdo do rolável (o retângulo
// dela no último layout, menos a área visível do rolável, mais a rolagem de então) e a rolagem
// deste quadro (UI_Scroll.now, com a roda e as teclas já tratadas). Os itens que cruzam a área
// visível mais a folga, acima e abaixo, entram; as alturas declaradas dão as posições (as reais só
// diferem nos itens em transição, que quem chama fixa). O layout (ui_layout.c) soma as alturas dos
// itens não construídos na ordem, como somaria os nós, e confere se algum deles caiu na área
// visível: nesse caso pede outro quadro.

UI_List ui_list_begin(UI_State *ui, UI_Id id, const UI_ListParams *params, const UI_Style *style)
{
    ASSERT(ui != nullptr && params != nullptr && style != nullptr);
    ASSERT(id != 0 && "a lista precisa de id (o retângulo do quadro anterior dá a faixa)");
    ASSERT(params->heights != nullptr || params->count == 0);
    ASSERT(style->direction == UI_DIRECTION_COLUMN && style->gap == 0.0f &&
           style->height.kind == UI_SIZE_FIT && style->width.kind != UI_SIZE_FIT &&
           "a lista é uma coluna sem gap, de altura FIT e largura que não depende dos itens");
    ASSERT(params->margin >= 0.0f && isfinite(params->margin));
    ASSERT(params->first_frame >= 0.0f && isfinite(params->first_frame));
    // O retângulo do último layout só vale se a lista já existia: a entrada dela sobreviveu ao
    // descarte do começo do quadro (ui_cache_collect), então ela foi construída no anterior.
    const UI_CacheEntry *last = ui_cache_find(ui, id);
    bool known = last != nullptr;
    Rect previous = known ? last->rect : (Rect) {0};
    ui_node_begin(ui, id, 0, style);
    UI_Node *node = ui->current;
    UI_ListBlock *list = PUSH_STRUCT(ui->frame_arena, UI_ListBlock);
    list->count = params->count;
    list->heights = PUSH_ARRAY_NO_ZERO(ui->frame_arena, f32, MAX(params->count, 1u));
    for (u32 i = 0; i < params->count; i++) {
        ASSERT(params->heights[i] >= 0.0f && isfinite(params->heights[i]));
        list->heights[i] = ui_px(ui, params->heights[i]); // o valor de um nó FIXED com esse dp
    }
    list->pending = UINT32_MAX;
    node->list = list;

    UI_List range = {.first = 0, .end = params->count};
    UI_Scroll scroll = ui_scroll(ui, params->scroll);
    f32 view = rect_height(scroll.view);
    if (view <= 0.0f) {
        // Sem rolável conhecido (o primeiro quadro dele: o app que abre, a tela em que se entra),
        // a área visível vale a janela, com a rolagem no começo: a lista começa no topo do conteúdo
        // ou abaixo dele, então o que aparece está nessa faixa. O quadro seguinte, com a geometria
        // de verdade, confere. Construir a lista inteira custava, com 10 mil simulados, 200 ms e
        // 70 MB no primeiro quadro da aba.
        view = (f32) ui->height;
        ui->animating = true;
        if (view <= 0.0f) {
            return range;
        }
    }
    // A área visível no conteúdo do rolável, com a folga; e o topo da lista nele. Sem o retângulo
    // anterior, a lista começa no topo da área visível (a que acabou de abrir, embaixo de quem a
    // abriu) e o quadro seguinte confere.
    f32 margin = params->margin > 0.0f ? ui_px(ui, params->margin) : 0.5f * view;
    f32 lo = scroll.now - margin;
    f32 hi = scroll.now + view + margin;
    f32 top = scroll.now;
    if (known) {
        top = previous.y0 - scroll.view.y0 + ui_round(scroll.offset);
    } else {
        ui->animating = true;
    }
    top += node->axis[UI_AXIS_Y].pad_start;
    if (!known && params->first_frame > 0.0f) {
        hi = MIN(hi, top + ui_px(ui, params->first_frame));
    }
    u32 first = params->count;
    u32 end = params->count;
    f32 y = top;
    for (u32 i = 0; i < params->count; i++) {
        f32 bottom = y + list->heights[i];
        if (first == params->count && bottom > lo) {
            first = i;
        }
        if (y >= hi) {
            end = i;
            break;
        }
        y = bottom;
    }
    range.first = MIN(first, end);
    range.end = end;
    return range;
}

bool ui_list_item(UI_State *ui, UI_List *list, u32 index, bool pinned)
{
    ASSERT(ui != nullptr && list != nullptr);
    UI_ListBlock *block = ui->current->list;
    ASSERT(block != nullptr && "ui_list_item fora da lista (entre ui_list_begin e ui_list_end)");
    ASSERT(index < block->count && index >= list->next && "itens fora da ordem crescente");
    if (!pinned && (index < list->first || index >= list->end)) {
        return false;
    }
    list->next = index + 1u;
    block->pending = index;
    return true;
}

void ui_list_end(UI_State *ui)
{
    ASSERT(ui != nullptr && ui->current->list != nullptr && "ui_list_end sem ui_list_begin");
    ui->current->list->pending = UINT32_MAX;
    ui_node_end(ui);
}
