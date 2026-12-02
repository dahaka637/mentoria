// ui_semantic.c — a árvore semântica (ui.h, "Semântica"): as anotações dos nós e dos textos durante
// a construção, e a árvore achatada em pré-ordem no fim do quadro. Tudo na arena da semântica, que
// só existe e só trabalha com UI_FrameParams.semantics.

#define UI_SEMANTIC_BLOCK_SIZE KB(64)
#define UI_SEMANTIC_NAME_MAX   400u // bytes do nome tirado dos textos de dentro de um atômico

static const char *const UI_ROLE_NAMES[] = {
    "nenhum",       "texto",
    "botão",        "caixa de marcar",
    "interruptor",  "opção exclusiva",
    "campo",        "combobox",
    "opção",        "aba",
    "link",         "título",
    "diálogo",      "menu",
    "item de menu", "lista",
    "item",         "grupo",
    "progresso",    "imagem",
    "documento",
};
static_assert(ARRAY_COUNT(UI_ROLE_NAMES) == UI_ROLE_COUNT);

Str8 ui_role_name(UI_Role role)
{
    ASSERT(role < UI_ROLE_COUNT);
    return str8_cstr(UI_ROLE_NAMES[role]);
}

// Os papéis atômicos: os textos de dentro são o nome deles, não filhos.
static bool ui_role_atomic(UI_Role role)
{
    switch (role) {
    case UI_ROLE_TEXT:
    case UI_ROLE_BUTTON:
    case UI_ROLE_CHECKBOX:
    case UI_ROLE_SWITCH:
    case UI_ROLE_RADIO:
    case UI_ROLE_TEXTBOX:
    case UI_ROLE_COMBOBOX:
    case UI_ROLE_OPTION:
    case UI_ROLE_TAB:
    case UI_ROLE_LINK:
    case UI_ROLE_HEADING:
    case UI_ROLE_MENUITEM:
    case UI_ROLE_PROGRESS:
    case UI_ROLE_IMAGE:
        return true;
    case UI_ROLE_NONE:
    case UI_ROLE_DIALOG:
    case UI_ROLE_MENU:
    case UI_ROLE_LIST:
    case UI_ROLE_LISTITEM:
    case UI_ROLE_GROUP:
    case UI_ROLE_DOCUMENT:
    case UI_ROLE_COUNT:
        break;
    }
    return false;
}

static void ui_semantic_begin(UI_State *ui, bool on)
{
    ui->semantics = on;
    ui->semantic_count = 0;
    ui->access = nullptr;
    ui->access_count = 0;
    if (on && ui->semantic_arena == nullptr) {
        ui->semantic_arena = arena_create(UI_SEMANTIC_BLOCK_SIZE);
    }
    if (ui->semantic_arena != nullptr) {
        arena_clear(ui->semantic_arena);
    }
}

// O texto de uma folha (a origem do nome dos atômicos e dos nós de texto).
static void ui_semantic_text(UI_State *ui, UI_TextBlock *block, Str8 text)
{
    if (ui->semantics) {
        block->source = str8_copy(ui->semantic_arena, text);
    }
}

bool ui_semantic_active(const UI_State *ui)
{
    ASSERT(ui != nullptr);
    return ui->semantics;
}

void ui_semantic(UI_State *ui, const UI_Semantic *semantic)
{
    ASSERT(ui != nullptr && semantic != nullptr && ui->in_frame);
    if (!ui->semantics) {
        return;
    }
    ASSERT(semantic->role != UI_ROLE_TEXT && semantic->role < UI_ROLE_COUNT);
    UI_Node *node = ui->current;
    ASSERT(node != ui->root && "ui_semantic fora de um nó");
    ASSERT(node->semantic == nullptr && "o nó já foi anotado");
    UI_Semantic *copy = PUSH_STRUCT(ui->semantic_arena, UI_Semantic);
    *copy = *semantic;
    copy->name = str8_copy(ui->semantic_arena, semantic->name);
    copy->value = str8_copy(ui->semantic_arena, semantic->value);
    copy->description = str8_copy(ui->semantic_arena, semantic->description);
    node->semantic = copy;
    ui->semantic_count++;
}

// Os textos de dentro de `node`, separados por espaço, até UI_SEMANTIC_NAME_MAX bytes, sem o
// texto igual a `skip` (o nome, quando o resto vira a descrição); um controle anotado lá dentro
// tem o nome dele, e o que há nele não entra neste.
static void ui_semantic_gather(const UI_Node *node, Str8 skip, Str8List *parts, u64 *total,
                               Arena *arena)
{
    for (const UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        if (*total >= UI_SEMANTIC_NAME_MAX) {
            return;
        }
        if (child->semantic != nullptr) {
            continue;
        }
        if (child->text != nullptr && child->text->source.len > 0) {
            Str8 piece = str8_trim(child->text->source);
            if (piece.len > 0 && !str8_equal(piece, skip)) {
                str8_list_push(arena, parts, piece);
                *total += piece.len + 1u;
            }
        }
        ui_semantic_gather(child, skip, parts, total, arena);
    }
}

typedef struct UI_SemanticWalk {
    UI_State *ui;
    u32 capacity;
} UI_SemanticWalk;

static void ui_semantic_push(UI_SemanticWalk *walk, const UI_Node *node, u32 parent, UI_Role role,
                             const UI_Semantic *semantic, Str8 name, Str8 description)
{
    UI_State *ui = walk->ui;
    if (ui->access_count == walk->capacity) {
        // Os textos não foram contados antes: a lista dobra quando enche.
        u32 grown = MAX(walk->capacity * 2u, 64u);
        UI_AccessNode *bigger = PUSH_ARRAY_NO_ZERO(ui->semantic_arena, UI_AccessNode, grown);
        if (ui->access_count > 0) {
            memcpy(bigger, ui->access, sizeof(UI_AccessNode) * ui->access_count);
        }
        ui->access = bigger;
        walk->capacity = grown;
    }
    Rect rect = rect_intersect(node->rect, node->clip);
    ui->access[ui->access_count++] = (UI_AccessNode) {
        .id = node->id,
        .parent = parent,
        .role = role,
        .states = semantic != nullptr ? semantic->states : 0,
        .level = semantic != nullptr ? semantic->level : 0,
        .focused = node->id != 0 && node->id == ui->focus_id,
        .focusable = (node->flags & UI_NODE_FOCUSABLE) != 0,
        .rect = rect_is_empty(rect) ? (Rect) {0} : rect,
        .name = name,
        .value = semantic != nullptr ? semantic->value : (Str8) {0},
        .description = description,
    };
}

// `quiet`: dentro de um atômico, cujos textos já são o nome dele (os controles anotados lá dentro
// continuam na árvore, filhos dele).
static void ui_semantic_walk(UI_SemanticWalk *walk, const UI_Node *node, u32 parent, bool quiet)
{
    if (node->inert) {
        return; // uma camada saindo: fora da árvore, como fora do Tab
    }
    // Com um modal aberto, a página atrás fica fora da árvore, como fica fora do Tab (o leitor de
    // tela ouvia o modal misturado aos controles de trás); o que está dentro dele (uma camada, ou
    // um nó modal no meio da página) entra.
    if (walk->ui->modal_built && !node->in_modal) {
        for (const UI_Node *child = node->first_child; child != nullptr;
             child = child->next_sibling) {
            ui_semantic_walk(walk, child, parent, quiet);
        }
        return;
    }
    const UI_Semantic *semantic = node->semantic;
    if (semantic != nullptr) {
        // Num atômico, os textos de dentro: o nome, quando não foi dado; quando foi, a descrição
        // (o selo e o andamento de um bloco cujo nome é o título), se ela não foi dada.
        Str8 name = semantic->name;
        Str8 description = semantic->description;
        bool atomic = ui_role_atomic(semantic->role);
        if (atomic && (name.len == 0 || description.len == 0)) {
            Str8List parts = {0};
            u64 total = 0;
            ui_semantic_gather(node, name, &parts, &total, walk->ui->semantic_arena);
            Str8 inside = str8_list_join(walk->ui->semantic_arena, &parts, S8(" "));
            if (name.len == 0) {
                name = inside;
            } else {
                description = inside;
            }
        }
        u32 self = walk->ui->access_count;
        ui_semantic_push(walk, node, parent, semantic->role, semantic, name, description);
        parent = self;
        quiet = ui_role_atomic(semantic->role);
    } else if (!quiet && node->text != nullptr && node->text->source.len > 0) {
        // O texto que repete o nome do pai (o nome de um item, já dito) não entra de novo.
        Str8 text = str8_trim(node->text->source);
        if (parent == UINT32_MAX || !str8_equal(walk->ui->access[parent].name, text)) {
            ui_semantic_push(walk, node, parent, UI_ROLE_TEXT, nullptr, text, (Str8) {0});
        }
    }
    for (const UI_Node *child = node->first_child; child != nullptr; child = child->next_sibling) {
        ui_semantic_walk(walk, child, parent, quiet);
    }
}

static void ui_semantic_collect(UI_State *ui)
{
    if (!ui->semantics || ui->root == nullptr) {
        return;
    }
    UI_SemanticWalk walk = {.ui = ui};
    ui_semantic_walk(&walk, ui->root, UINT32_MAX, false);
}

u32 ui_access(const UI_State *ui, const UI_AccessNode **nodes)
{
    ASSERT(ui != nullptr && nodes != nullptr);
    *nodes = ui->access;
    return ui->access_count;
}

const UI_AccessNode *ui_access_find(const UI_State *ui, UI_Role role, Str8 name)
{
    ASSERT(ui != nullptr);
    for (u32 i = 0; i < ui->access_count; i++) {
        if (ui->access[i].role == role && str8_equal(ui->access[i].name, name)) {
            return &ui->access[i];
        }
    }
    return nullptr;
}

// Um texto da árvore em texto: numa linha só (as quebras viram espaço) e cortado em
// UI_SEMANTIC_DUMP_MAX bytes numa fronteira de caractere, com "…".
#define UI_SEMANTIC_DUMP_MAX 160u
static Str8 ui_semantic_dump_text(Arena *arena, Str8 text)
{
    u64 len = str8_clip(text, UI_SEMANTIC_DUMP_MAX).len;
    bool cut = len < text.len;
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, len + 3u);
    for (u64 i = 0; i < len; i++) {
        out[i] = text.data[i] == '\n' || text.data[i] == '\t' ? (u8) ' ' : text.data[i];
    }
    if (cut) {
        static const u8 ELLIPSIS[3] = {0xE2, 0x80, 0xA6}; // "…"
        memcpy(out + len, ELLIPSIS, sizeof ELLIPSIS);
    }
    return str8(out, len + (cut ? 3u : 0u));
}

Str8 ui_access_dump(const UI_State *ui, Arena *arena)
{
    ASSERT(ui != nullptr && arena != nullptr);
    static const struct {
        u16 bit;
        const char *label;
    } states[] = {
        {UI_SEM_CHECKED, "marcado"},     {UI_SEM_MIXED, "em parte"},
        {UI_SEM_EXPANDED, "aberto"},     {UI_SEM_COLLAPSED, "fechado"},
        {UI_SEM_SELECTED, "escolhido"},  {UI_SEM_DISABLED, "desabilitado"},
        {UI_SEM_READONLY, "só leitura"}, {UI_SEM_INVALID, "inválido"},
        {UI_SEM_BUSY, "ocupado"},
    };
    TempArena scratch = scratch_begin(&arena, 1);
    u32 *depth = PUSH_ARRAY(scratch.arena, u32, MAX(ui->access_count, 1u));
    Str8List lines = {0};
    for (u32 i = 0; i < ui->access_count; i++) {
        const UI_AccessNode *n = &ui->access[i];
        depth[i] = n->parent == UINT32_MAX ? 0 : depth[n->parent] + 1u;
        Str8List line = {0};
        for (u32 d = 0; d < depth[i]; d++) {
            str8_list_push(scratch.arena, &line, S8("  "));
        }
        str8_list_push(scratch.arena, &line, ui_role_name(n->role));
        if (n->level > 0) {
            str8_list_push(scratch.arena, &line, str8_fmt(scratch.arena, " %u", n->level));
        }
        if (n->name.len > 0) {
            str8_list_push(scratch.arena, &line, S8(" “"));
            str8_list_push(scratch.arena, &line, n->name);
            str8_list_push(scratch.arena, &line, S8("”"));
        }
        if (n->value.len > 0) {
            str8_list_push(scratch.arena, &line, S8(" = “"));
            str8_list_push(scratch.arena, &line, ui_semantic_dump_text(scratch.arena, n->value));
            str8_list_push(scratch.arena, &line, S8("”"));
        }
        if (n->description.len > 0) {
            str8_list_push(scratch.arena, &line, S8(" — “"));
            str8_list_push(scratch.arena, &line,
                           ui_semantic_dump_text(scratch.arena, n->description));
            str8_list_push(scratch.arena, &line, S8("”"));
        }
        for (u32 s = 0; s < ARRAY_COUNT(states); s++) {
            if ((n->states & states[s].bit) != 0) {
                str8_list_push(scratch.arena, &line,
                               str8_fmt(scratch.arena, " [%s]", states[s].label));
            }
        }
        if (n->focused) {
            str8_list_push(scratch.arena, &line, S8(" [foco]"));
        }
        if (rect_is_empty(n->rect)) {
            str8_list_push(scratch.arena, &line, S8(" [fora da vista]"));
        }
        str8_list_push(scratch.arena, &lines, str8_list_join(scratch.arena, &line, (Str8) {0}));
    }
    Str8 out = str8_list_join(arena, &lines, S8("\n"));
    scratch_end(scratch);
    return out;
}
