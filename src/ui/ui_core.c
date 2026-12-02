// ui_core.c — estado da UI, tabelas por id (hash com lista livre: nós e animações), ids,
// construção dos nós (estilos convertidos de dp para px) e sinais de interação.

#define UI_ARENA_BLOCK_SIZE      KB(256)
#define UI_TARGETS_BLOCK_SIZE    KB(64)
#define UI_CACHE_INITIAL_BUCKETS 256u

static void ui_table_init(Arena *arena, UI_Table *table)
{
    table->bucket_count = UI_CACHE_INITIAL_BUCKETS;
    table->buckets = PUSH_ARRAY(arena, UI_CacheEntry *, table->bucket_count);
}

UI_State *ui_create(void)
{
    Arena *arena = arena_create(UI_ARENA_BLOCK_SIZE);
    UI_State *ui = PUSH_STRUCT(arena, UI_State);
    ui->arena = arena;
    ui->targets_arena = arena_create(UI_TARGETS_BLOCK_SIZE);
    ui_table_init(arena, &ui->nodes);
    ui_table_init(arena, &ui->anims);
    return ui;
}

void ui_destroy(UI_State *ui)
{
    if (ui == nullptr) {
        return;
    }
    arena_destroy(ui->shapes[0].arena);
    arena_destroy(ui->shapes[1].arena);
    arena_destroy(ui->targets_arena);
    arena_destroy(ui->semantic_arena);
    arena_destroy(ui->arena); // o próprio estado mora nela
}

// ---- Tabelas por id ---------------------------------------------------------------------------
// Ids já são hashes bem misturados: os bits baixos escolhem a posição da tabela.

static UI_CacheEntry *ui_table_find(const UI_Table *table, UI_Id id)
{
    UI_CacheEntry *entry = table->buckets[id & (table->bucket_count - 1)];
    while (entry != nullptr && entry->id != id) {
        entry = entry->next;
    }
    return entry;
}

// Entrada do nó `id` na tabela dos nós (nullptr se ele não existia no último quadro).
static UI_CacheEntry *ui_cache_find(const UI_State *ui, UI_Id id)
{
    return ui_table_find(&ui->nodes, id);
}

// Dobra a tabela. A antiga fica na arena: a tabela só cresce quando o número de chaves passa
// do maior já visto, então o desperdício é limitado (soma geométrica).
static void ui_table_grow(Arena *arena, UI_Table *table)
{
    u32 old_count = table->bucket_count;
    UI_CacheEntry **old_buckets = table->buckets;
    table->bucket_count = old_count * 2;
    table->buckets = PUSH_ARRAY(arena, UI_CacheEntry *, table->bucket_count);
    for (u32 i = 0; i < old_count; i++) {
        UI_CacheEntry *entry = old_buckets[i];
        while (entry != nullptr) {
            UI_CacheEntry *next = entry->next;
            UI_CacheEntry **bucket = &table->buckets[entry->id & (table->bucket_count - 1)];
            entry->next = *bucket;
            *bucket = entry;
            entry = next;
        }
    }
}

// Entrada nova e zerada para `id`, que não pode estar na tabela.
static UI_CacheEntry *ui_table_insert(Arena *arena, UI_Table *table, UI_Id id)
{
    if (table->entry_count + 1 > table->bucket_count) {
        ui_table_grow(arena, table);
    }
    UI_CacheEntry *entry = table->free_entries;
    if (entry != nullptr) {
        table->free_entries = entry->next;
        *entry = (UI_CacheEntry) {0};
    } else {
        entry = PUSH_STRUCT(arena, UI_CacheEntry);
    }
    entry->id = id;
    UI_CacheEntry **bucket = &table->buckets[id & (table->bucket_count - 1)];
    entry->next = *bucket;
    *bucket = entry;
    table->entry_count++;
    return entry;
}

// Começo do quadro: as entradas que ninguém usou no quadro anterior vão para a lista livre (a
// memória é reaproveitada, então alternar telas por horas não faz a arena crescer). Na tabela
// dos nós (`nodes`), a rolagem das que ficam acompanha a mudança de escala.
static void ui_table_collect(UI_Table *table, u64 frame_index, f32 scale_ratio, bool nodes)
{
    for (u32 i = 0; i < table->bucket_count; i++) {
        UI_CacheEntry **link = &table->buckets[i];
        while (*link != nullptr) {
            UI_CacheEntry *entry = *link;
            if (entry->last_frame + 1 != frame_index) {
                *link = entry->next;
                entry->next = table->free_entries;
                table->free_entries = entry;
                table->entry_count--;
                continue;
            }
            if (nodes && scale_ratio != 1.0f) {
                entry->scroll *= scale_ratio;
                entry->scroll_tween.from *= scale_ratio;
                entry->scroll_tween.to *= scale_ratio;
            }
            link = &entry->next;
        }
    }
}

static void ui_cache_collect(UI_State *ui, f32 scale_ratio)
{
    ui_table_collect(&ui->nodes, ui->frame_index, scale_ratio, true);
    ui_table_collect(&ui->anims, ui->frame_index, 1.0f, false);
}

// ---- Ids ------------------------------------------------------------------------------------

UI_Id ui_id(const UI_State *ui, Str8 key)
{
    ASSERT(ui != nullptr && ui->current != nullptr && "ui_id fora de ui_begin/ui_end");
    UI_Id id = hash_str8(key, ui->current->seed);
    return id != 0 ? id : 1; // 0 é reservado para nós anônimos
}

UI_Id ui_id_in(UI_Id scope, Str8 key)
{
    UI_Id id = hash_str8(key, scope);
    return id != 0 ? id : 1;
}

UI_Id ui_id_with(UI_Id base, u64 index)
{
    // hash_u64 é bijetora: para a mesma chave, índices diferentes nunca dão o mesmo id.
    UI_Id id = hash_u64(base ^ hash_u64(index));
    return id != 0 ? id : 1;
}

UI_Id ui_id_index(const UI_State *ui, Str8 key, u64 index)
{
    return ui_id_with(ui_id(ui, key), index);
}

// ---- Sinais e consultas ---------------------------------------------------------------------

UI_Signal ui_signal(const UI_State *ui, UI_Id id)
{
    ASSERT(ui != nullptr);
    if (id == 0) {
        return (UI_Signal) {0};
    }
    bool focused = id == ui->focus_id;
    UI_Signal signal = {
        .hovered = id == ui->hover_id,
        .pressed = id == ui->active_id,
        .clicked = id == ui->clicked_id,
        .focused = focused,
        .focus_visible = focused && ui->focus_visible,
    };
    for (u32 i = 0; i < ui->forced_count; i++) {
        if (ui->forced[i].id == id) {
            UI_Signal f = ui->forced[i].state;
            signal.hovered = signal.hovered || f.hovered;
            signal.pressed = signal.pressed || f.pressed;
            signal.focused = signal.focused || f.focused || f.focus_visible;
            signal.focus_visible = signal.focus_visible || f.focus_visible;
        }
    }
    return signal;
}

void ui_force_signal(UI_State *ui, UI_Id id, UI_Signal state)
{
    ASSERT(ui != nullptr && ui->in_frame);
    if (id == 0 || ui->forced_count >= UI_FORCED_MAX) {
        return;
    }
    state.clicked = false;
    ui->forced[ui->forced_count].id = id;
    ui->forced[ui->forced_count].state = state;
    ui->forced_count++;
}

bool ui_mouse(const UI_State *ui, V2 *at)
{
    ASSERT(ui != nullptr && at != nullptr);
    *at = ui->mouse;
    return ui->mouse_inside;
}

Rect ui_rect(const UI_State *ui, UI_Id id)
{
    ASSERT(ui != nullptr);
    const UI_CacheEntry *entry = id != 0 ? ui_cache_find(ui, id) : nullptr;
    return entry != nullptr ? entry->rect : (Rect) {0};
}

UI_Id ui_focus_id(const UI_State *ui)
{
    ASSERT(ui != nullptr);
    return ui->focus_id;
}

// ---- Construção da árvore -----------------------------------------------------------------

static void ui_tree_begin(UI_State *ui)
{
    UI_Node *root = PUSH_STRUCT(ui->frame_arena, UI_Node);
    root->seed = UI_ROOT_SEED;
    root->direction = UI_DIRECTION_ROW;
    root->alpha = 1.0f;
    root->axis[UI_AXIS_X] =
        (UI_AxisLayout) {.kind = UI_SIZE_FIXED, .value = (f32) ui->width, .max = INFINITY};
    root->axis[UI_AXIS_Y] =
        (UI_AxisLayout) {.kind = UI_SIZE_FIXED, .value = (f32) ui->height, .max = INFINITY};
    ui->root = root;
    ui->current = root;
    ui->depth = 0;
    ui->first_text = nullptr;
    ui->last_text = nullptr;
    ui->clickable_count = 0;
    ui->focusable_count = 0;
    ui->scroll_count = 0;
    ui->floating_count = 0;
    ui->blocker_count = 0;
    ui->focus_node = nullptr;
}

// Novo nó como último filho do nó aberto. Tamanho FIT nos dois eixos, sem estilo.
static UI_Node *ui_node_push(UI_State *ui, UI_Id id, u32 flags)
{
    ASSERT(ui != nullptr && ui->in_frame && "nó criado fora de ui_begin/ui_end");
    UI_Node *parent = ui->current;
    UI_Node *node = PUSH_STRUCT(ui->frame_arena, UI_Node);
    node->parent = parent;
    node->id = id;
    node->seed = id != 0 ? id : parent->seed;
    node->flags = flags;
    node->alpha = 1.0f;
    node->cursor = (flags & UI_NODE_ARROW) != 0 ? UI_CURSOR_DEFAULT : UI_CURSOR_POINTER;
    node->in_modal = parent->in_modal;
    node->inert = parent->inert;
    node->axis[UI_AXIS_X].max = INFINITY;
    node->axis[UI_AXIS_Y].max = INFINITY;
    if (parent->list != nullptr) {
        // Filho de uma lista virtual: o item pedido por ui_list_item, um nó por item.
        UI_ListBlock *list = parent->list;
        ASSERT(list->pending != UINT32_MAX && "item de lista sem ui_list_item (um nó por item)");
        ASSERT((flags & (UI_NODE_FLOATING | UI_NODE_ABSOLUTE)) == 0 &&
               "item de lista flutuante ou absoluto");
        node->list_index = list->pending;
        list->pending = UINT32_MAX;
    }
    if (parent->last_child != nullptr) {
        parent->last_child->next_sibling = node;
    } else {
        parent->first_child = node;
    }
    parent->last_child = node;

    if (id != 0) {
        UI_CacheEntry *entry = ui_cache_find(ui, id);
        if (entry == nullptr) {
            entry = ui_table_insert(ui->arena, &ui->nodes, id);
        }
        ASSERT(entry->last_frame != ui->frame_index &&
               "id repetido no mesmo quadro (em listas, use ui_id_index)");
        entry->last_frame = ui->frame_index;
        entry->home_end = (flags & UI_NODE_HOME_END) != 0;
        node->entry = entry;
    }
    ui->clickable_count += (flags & UI_NODE_CLICKABLE) != 0 ? 1u : 0u;
    ui->focusable_count += (flags & UI_NODE_FOCUSABLE) != 0 ? 1u : 0u;
    ui->scroll_count += (flags & UI_NODE_SCROLL_Y) != 0 ? 1u : 0u;
    ui->floating_count += (flags & UI_NODE_FLOATING) != 0 ? 1u : 0u;
    return node;
}

static UI_AxisLayout ui_axis_from_style(const UI_State *ui, UI_Size size, f32 pad_start_dp,
                                        f32 pad_end_dp, f32 border)
{
    ASSERT(size.kind <= UI_SIZE_REVEAL);
    UI_AxisLayout axis = {.kind = size.kind};
    switch (size.kind) {
    case UI_SIZE_FIT:
        break;
    case UI_SIZE_FIXED:
        axis.value = ui_px(ui, size.value);
        break;
    case UI_SIZE_GROW:
        ASSERT(size.value > 0.0f && isfinite(size.value) && "peso de ui_grow precisa ser > 0");
        axis.value = size.value;
        break;
    case UI_SIZE_PERCENT:
    case UI_SIZE_REVEAL:
        // Frações calculadas pelo app (progresso, animações) podem passar um pouco de 1.
        axis.value = size.value > 0.0f ? MIN(size.value, 1.0f) : 0.0f;
        break;
    }
    axis.min = ui_px(ui, size.min);
    axis.max = size.max > 0.0f ? MAX(size.max * ui->scale, axis.min) : INFINITY;
    axis.pad_start = ui_px(ui, pad_start_dp) + border;
    axis.pad_end = ui_px(ui, pad_end_dp) + border;
    return axis;
}

// dp → px para deslocamentos (com sinal); não finitos viram 0, e o resto fica em ±UI_MAX_PX.
static f32 ui_offset_px(const UI_State *ui, f32 dp)
{
    return isfinite(dp) ? f32_clamp(dp * ui->scale, -UI_MAX_PX, UI_MAX_PX) : 0.0f;
}

static bool ui_size_hides(UI_Size size)
{
    return size.kind == UI_SIZE_REVEAL && !(size.value >= 1.0f);
}

static void ui_node_set_style(const UI_State *ui, UI_Node *node, const UI_Style *style)
{
    ASSERT(style->direction <= UI_DIRECTION_COLUMN);
    ASSERT(style->align_x <= UI_ALIGN_END && style->align_y <= UI_ALIGN_END);
    ASSERT(style->float_align_x <= UI_ALIGN_END && style->float_align_y <= UI_ALIGN_END);
    // A borda ocupa espaço (o espaço interno desconta padding e borda) e tem pixels inteiros,
    // a menos que o estilo peça a espessura exata.
    f32 border = style->border_fractional ? ui_px(ui, style->border_width)
                                          : ui_px_crisp(ui, style->border_width);
    node->axis[UI_AXIS_X] =
        ui_axis_from_style(ui, style->width, style->padding.left, style->padding.right, border);
    node->axis[UI_AXIS_Y] =
        ui_axis_from_style(ui, style->height, style->padding.top, style->padding.bottom, border);
    // Revelação incompleta: o que ainda não apareceu fica cortado (desenho e mouse).
    if (ui_size_hides(style->width) || ui_size_hides(style->height)) {
        node->flags |= UI_NODE_CLIP;
    }
    node->direction = style->direction;
    node->align[UI_AXIS_X] = style->align_x;
    node->align[UI_AXIS_Y] = style->align_y;
    node->float_align[UI_AXIS_X] = style->float_align_x;
    node->float_align[UI_AXIS_Y] = style->float_align_y;
    node->float_offset[UI_AXIS_X] = ui_offset_px(ui, style->float_offset.x);
    node->float_offset[UI_AXIS_Y] = ui_offset_px(ui, style->float_offset.y);
    node->gap = ui_px(ui, style->gap);
    node->border = border;
    node->background = style->background;
    node->border_color = style->border_color;
    node->backdrop = style->backdrop;
    node->radius = (R_Corners) {
        ui_px(ui, style->radius.top_left),
        ui_px(ui, style->radius.top_right),
        ui_px(ui, style->radius.bottom_right),
        ui_px(ui, style->radius.bottom_left),
    };
    // fade NaN vale 0 (opaco): um valor animado inválido não some com a tela.
    node->alpha = 1.0f - (style->fade > 0.0f ? MIN(style->fade, 1.0f) : 0.0f);
    node->translate = v2(ui_round(ui_offset_px(ui, style->translate.x)),
                         ui_round(ui_offset_px(ui, style->translate.y)));
    const UI_FocusRing *ring = &style->focus_ring;
    node->ring_inside = ring->inside;
    if (ring->inside) {
        node->ring_inset = (Rect) {
            ui_round(ui_px(ui, ring->inset.left)), ui_round(ui_px(ui, ring->inset.top)),
            ui_round(ui_px(ui, ring->inset.right)), ui_round(ui_px(ui, ring->inset.bottom))};
        node->ring_radius = ui_px(ui, ring->radius);
    }
}

void ui_node_begin(UI_State *ui, UI_Id id, u32 flags, const UI_Style *style)
{
    ASSERT(ui != nullptr && style != nullptr);
    ASSERT((flags & ~UI_NODE_FLAGS_ALL) == 0 && "flag de nó desconhecida");
    ASSERT(((flags & UI_NODE_ARROW) == 0 || (flags & UI_NODE_CLICKABLE) != 0) &&
           "UI_NODE_ARROW só vale num nó clicável");
    // Interagir e rolar exigem estado entre quadros, que só nós com id guardam.
    ASSERT((id != 0 || (flags & (UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_SCROLL_Y)) == 0) &&
           "nó clicável, focável ou rolável precisa de id");
    ASSERT((flags & (UI_NODE_FLOATING | UI_NODE_ABSOLUTE)) !=
               (UI_NODE_FLOATING | UI_NODE_ABSOLUTE) &&
           "nó flutuante ou absoluto, não os dois");
    ASSERT(((flags & UI_NODE_PASSTHROUGH) == 0 ||
            (flags & (UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_SCROLL_Y)) == 0) &&
           "nó que deixa o mouse passar não pode ser clicável, focável nem rolável");
    ASSERT(ui->depth < UI_MAX_DEPTH && "árvore de nós funda demais");
    if ((flags & UI_NODE_SCROLL_Y) != 0) {
        flags |= UI_NODE_CLIP;
    }
    UI_Node *node = ui_node_push(ui, id, flags);
    ui_node_set_style(ui, node, style);
    ui->current = node;
    ui->depth++;
}

void ui_node_inert(UI_State *ui) { ui->current->inert = true; }

void ui_node_modal(UI_State *ui)
{
    if (ui->layer_open) {
        return; // um modal de camada por cima é o único dono do teclado
    }
    ui->current->in_modal = true;
    ui->modal_built = ui->modal_built || !ui->current->inert;
}

void ui_node_end(UI_State *ui)
{
    ASSERT(ui != nullptr && ui->in_frame && "ui_node_end fora de ui_begin/ui_end");
    ASSERT(ui->current != ui->root && "ui_node_end sem o ui_node_begin correspondente");
    ui->current = ui->current->parent;
    ui->depth--;
}

void ui_node_paint(UI_State *ui, UI_PaintFn *paint, void *user)
{
    ASSERT(ui != nullptr && ui->in_frame && ui->current != ui->root && paint != nullptr &&
           "ui_node_paint fora de um nó aberto");
    ui->current->paint = paint;
    ui->current->paint_user = user;
}

void ui_spacer(UI_State *ui)
{
    UI_Node *node = ui_node_push(ui, 0, 0);
    for (u32 axis = 0; axis < UI_AXIS_COUNT; axis++) {
        node->axis[axis].kind = UI_SIZE_GROW;
        node->axis[axis].value = 1.0f;
    }
}
