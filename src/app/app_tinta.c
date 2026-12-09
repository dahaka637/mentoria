// app_tinta.c — as marcações do dono nas questões (app_tinta.h): o formato gravado, o escopo dos
// traços, os lugares que os prendem ao conteúdo e a entrada que os cria e apaga. O desenho (a
// geometria, a cobertura, as máscaras guardadas e a pintura em conjuntos) fica em
// app_tinta_desenho.c; o rodapé (os botões e o painel dos ajustes) e o cursor de cada ferramenta,
// em app_tinta_painel.c. docs/design-visual.md, "Marcações".

static constexpr App_InkPrefs APP_INK_DEFAULTS = {
    .pencil_color = 0x4C8DF6,
    .pencil_size = 3.0f,
    .marker_color = 0xFFD43B,
    .marker_size = 22.0f,
    .eraser_size = 24.0f,
};
// Os limites dos tamanhos (dp), os mesmos do painel.
static constexpr f32 APP_INK_PENCIL_MIN = 1.0f;
static constexpr f32 APP_INK_PENCIL_MAX = 14.0f;
static constexpr f32 APP_INK_MARKER_MIN = 10.0f;
static constexpr f32 APP_INK_MARKER_MAX = 40.0f;
static constexpr f32 APP_INK_ERASER_MIN = 8.0f;
static constexpr f32 APP_INK_ERASER_MAX = 80.0f;
// O ponto do mouse entra no traço quando anda pelo menos o passo mínimo (app_ink_min_step) desde o
// último: o tremor e a escada dos pixels do mouse não viram ponto. Com o traço pronto, pontos a no
// máximo APP_INK_STEP dp um do outro (os do meio, sobre a curva): depois de recompor, um salto
// maior é o texto que mudou de linha (o traço se parte ali).
static constexpr f32 APP_INK_MIN_STEP = 1.0f;
static constexpr f32 APP_INK_STEP = 6.0f;
static constexpr f32 APP_INK_SPLIT = 24.0f; // dp além do passo e da espessura: o salto que parte
static constexpr f32 APP_INK_FAR_TEXT = 600.0f; // dp: até aqui de um texto, o ponto se prende a ele
static constexpr u64 APP_INK_MASK_BUDGET = MB(96); // máscaras guardadas antes de refazer tudo
static constexpr f32 APP_INK_SHAPE_EPS = 0.02f;    // px: a forma que muda menos que isso é a mesma
static constexpr u32 APP_INK_POINTS_MAX = 20000u;  // pontos de um traço: passou, outro continua
static constexpr u32 APP_INK_FORMAT = 1u;          // a versão dos bytes gravados
static constexpr f32 APP_INK_DRAG_PX = 5.0f;       // px: o arrasto que vira traço (menos é clique)
// dp: a faixa da barra de rolagem na borda direita da vista (ui.h, "Barra de rolagem": o polegar de
// 5 dp a 4 dp da borda, e 4 dp de folga), que continua rolando com uma ferramenta na mão.
static constexpr f32 APP_INK_SCROLLBAR_DP = 13.0f;

#define APP_SETTING_INK_PENCIL_COLOR "tinta_lapis_cor"
#define APP_SETTING_INK_PENCIL_SIZE  "tinta_lapis_espessura"
#define APP_SETTING_INK_MARKER_COLOR "tinta_marca_cor"
#define APP_SETTING_INK_MARKER_SIZE  "tinta_marca_altura"
#define APP_SETTING_INK_ERASER_SIZE  "tinta_borracha_tamanho"

static void app_ink_init(App *app)
{
    App_Ink *ink = &app->ink;
    *ink = (App_Ink) {.prefs = APP_INK_DEFAULTS};
    ink->arena = arena_create(0);
    ink->undo_arena = arena_create(0);
    ink->mask_arena = arena_create(0);
    ink->mask_budget = APP_INK_MASK_BUDGET;
    ink->live_mask_arena = arena_create(0);
    ink->live_arena = arena_create(0);
    ink->frames[0].arena = arena_create(0);
    ink->frames[1].arena = arena_create(0);
    ink->picker_arena = arena_create(0);
    ink->cursor_arena = arena_create(0);
}

static void app_ink_destroy(App *app)
{
    App_Ink *ink = &app->ink;
    Arena *arenas[] = {ink->arena,           ink->undo_arena,   ink->mask_arena,
                       ink->live_mask_arena, ink->live_arena,   ink->frames[0].arena,
                       ink->frames[1].arena, ink->picker_arena, ink->cursor_arena};
    for (u32 i = 0; i < ARRAY_COUNT(arenas); i++) {
        if (arenas[i] != nullptr) {
            arena_destroy(arenas[i]);
        }
    }
    *ink = (App_Ink) {0};
}

// ---- As preferências ---------------------------------------------------------------------------

// "#rrggbb" → 0xRRGGBB; false se não é isso.
static bool app_ink_parse_color(Str8 text, u32 *out)
{
    if (text.len != 7 || text.data[0] != '#') {
        return false;
    }
    u32 value = 0;
    for (u64 i = 1; i < 7; i++) {
        u8 c = text.data[i];
        u32 digit = c >= '0' && c <= '9'   ? (u32) (c - '0')
                    : c >= 'a' && c <= 'f' ? (u32) (c - 'a' + 10)
                    : c >= 'A' && c <= 'F' ? (u32) (c - 'A' + 10)
                                           : 16u;
        if (digit > 15u) {
            return false;
        }
        value = value * 16u + digit;
    }
    *out = value;
    return true;
}

static Str8 app_ink_color_text(Arena *arena, u32 color)
{
    return str8_fmt(arena, "#%06x", color & 0x00FFFFFFu);
}

static f32 app_ink_parse_size(Str8 text, f32 low, f32 high, f32 fallback)
{
    f64 value = 0.0;
    if (!str8_to_f64(text, &value) || !(value >= (f64) low && value <= (f64) high)) {
        return fallback;
    }
    return (f32) value;
}

// As preferências guardadas (as que faltam ou não valem ficam no padrão).
static void app_ink_load_prefs(App *app)
{
    App_Ink *ink = &app->ink;
    ink->prefs = APP_INK_DEFAULTS;
    if (app->db == nullptr) {
        return;
    }
    TempArena scratch = scratch_begin(nullptr, 0);
    Str8 value = {0};
    Str8 error = {0};
    u32 color = 0;
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_INK_PENCIL_COLOR), &value, &error) &&
        app_ink_parse_color(value, &color)) {
        ink->prefs.pencil_color = color;
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_INK_MARKER_COLOR), &value, &error) &&
        app_ink_parse_color(value, &color)) {
        ink->prefs.marker_color = color;
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_INK_PENCIL_SIZE), &value, &error)) {
        ink->prefs.pencil_size = app_ink_parse_size(value, APP_INK_PENCIL_MIN, APP_INK_PENCIL_MAX,
                                                    APP_INK_DEFAULTS.pencil_size);
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_INK_MARKER_SIZE), &value, &error)) {
        ink->prefs.marker_size = app_ink_parse_size(value, APP_INK_MARKER_MIN, APP_INK_MARKER_MAX,
                                                    APP_INK_DEFAULTS.marker_size);
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_INK_ERASER_SIZE), &value, &error)) {
        ink->prefs.eraser_size = app_ink_parse_size(value, APP_INK_ERASER_MIN, APP_INK_ERASER_MAX,
                                                    APP_INK_DEFAULTS.eraser_size);
    }
    scratch_end(scratch);
}

// Grava uma preferência (a fila guarda o que achar o banco ocupado).
static void app_ink_save_pref(App *app, const char *key, Str8 value)
{
    if (app->db == nullptr) {
        return;
    }
    App_Write write = {
        .kind = APP_WRITE_SETTING, .domain = DB_DOMAIN_COUNT, .text = {str8_cstr(key), value}};
    Str8 error = {0};
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    }
}

// ---- O formato gravado -------------------------------------------------------------------------
// Os bytes de um traço (little-endian): a versão (u8), o número de âncoras (u8, 1 a 255) e cada uma
// (o tipo u8, o tamanho da chave u16 e a chave), o número de pontos (u32) e cada ponto (a âncora
// u8, o byte u32, dx e dy i16 em 1/8 dp). O banco guarda como veio; a leitura confere tudo.

static Str8 app_ink_encode(Arena *arena, const App_InkStroke *s)
{
    u64 size = 2u + 4u + (u64) s->point_count * 9u;
    for (u32 i = 0; i < s->anchor_count; i++) {
        size += 3u + s->anchors[i].key.len;
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, size);
    u64 at = 0;
    out[at++] = (u8) APP_INK_FORMAT;
    out[at++] = (u8) s->anchor_count;
    for (u32 i = 0; i < s->anchor_count; i++) {
        const App_InkAnchor *a = &s->anchors[i];
        out[at++] = (u8) a->kind;
        out[at++] = (u8) (a->key.len & 0xFFu);
        out[at++] = (u8) (a->key.len >> 8u);
        memcpy(out + at, a->key.data, a->key.len);
        at += a->key.len;
    }
    for (u32 b = 0; b < 4; b++) {
        out[at++] = (u8) (s->point_count >> (8u * b));
    }
    for (u32 i = 0; i < s->point_count; i++) {
        const App_InkPoint *p = &s->points[i];
        out[at++] = p->anchor;
        for (u32 b = 0; b < 4; b++) {
            out[at++] = (u8) (p->offset >> (8u * b));
        }
        u16 dx = (u16) p->dx;
        u16 dy = (u16) p->dy;
        out[at++] = (u8) (dx & 0xFFu);
        out[at++] = (u8) (dx >> 8u);
        out[at++] = (u8) (dy & 0xFFu);
        out[at++] = (u8) (dy >> 8u);
    }
    ASSERT(at == size);
    return str8(out, size);
}

// Lê os bytes de um traço; false se não são do formato (o traço é ignorado, com o resto).
static bool app_ink_decode(Arena *arena, Str8 bytes, App_InkStroke *s)
{
    const u8 *d = bytes.data;
    u64 n = bytes.len;
    if (n < 6u || d[0] != APP_INK_FORMAT || d[1] == 0) {
        return false;
    }
    u64 at = 2;
    s->anchor_count = d[1];
    s->anchors = PUSH_ARRAY(arena, App_InkAnchor, s->anchor_count);
    for (u32 i = 0; i < s->anchor_count; i++) {
        if (at + 3u > n || d[at] >= APP_INK_AT_COUNT) {
            return false;
        }
        u64 len = (u64) d[at + 1u] | ((u64) d[at + 2u] << 8u);
        s->anchors[i].kind = (App_InkAt) d[at];
        at += 3u;
        if (len == 0 || at + len > n) {
            return false;
        }
        s->anchors[i].key = str8_copy(arena, str8(d + at, len));
        at += len;
    }
    if (at + 4u > n) {
        return false;
    }
    u32 count = (u32) d[at] | ((u32) d[at + 1u] << 8u) | ((u32) d[at + 2u] << 16u) |
                ((u32) d[at + 3u] << 24u);
    at += 4u;
    if (count == 0 || (n - at) / 9u != count || (n - at) % 9u != 0) {
        return false;
    }
    s->point_count = count;
    s->points = PUSH_ARRAY_NO_ZERO(arena, App_InkPoint, count);
    for (u32 i = 0; i < count; i++, at += 9u) {
        App_InkPoint *p = &s->points[i];
        p->anchor = d[at];
        if (p->anchor >= s->anchor_count) {
            return false;
        }
        p->offset = (u32) d[at + 1u] | ((u32) d[at + 2u] << 8u) | ((u32) d[at + 3u] << 16u) |
                    ((u32) d[at + 4u] << 24u);
        p->dx = (i16) (u16) ((u32) d[at + 5u] | ((u32) d[at + 6u] << 8u));
        p->dy = (i16) (u16) ((u32) d[at + 7u] | ((u32) d[at + 8u] << 8u));
    }
    return true;
}

// ---- O escopo e os traços ----------------------------------------------------------------------

// Um id novo: os segundos da data local em cima (os traços de um escopo saem na ordem em que foram
// feitos) e um contador embaixo; nunca menor que o maior já visto.
static i64 app_ink_new_id(App *app)
{
    App_Ink *ink = &app->ink;
    i64 seconds = (i64) (app->time_us / 1000000u);
    if (app->local_valid) {
        seconds = (i64) app_date_days(app->local) * 86400 + (i64) app->local.hour * 3600 +
                  (i64) app->local.minute * 60 + app->local.second;
    }
    i64 id = MAX(seconds, (i64) 1) * 65536; // os 16 bits de baixo são do contador
    if (id <= ink->last_id) {
        id = ink->last_id + 1;
    }
    ink->last_id = id;
    return id;
}

static App_InkStroke *app_ink_push(App_Ink *ink)
{
    if (ink->count == ink->capacity) {
        u32 capacity = MAX(64u, ink->capacity * 2u);
        App_InkStroke *grown = PUSH_ARRAY(ink->arena, App_InkStroke, capacity);
        if (ink->count > 0) {
            memcpy(grown, ink->strokes, sizeof(App_InkStroke) * ink->count);
        }
        ink->strokes = grown;
        ink->capacity = capacity;
    }
    App_InkStroke *s = &ink->strokes[ink->count++];
    *s = (App_InkStroke) {0};
    return s;
}

static App_InkStroke *app_ink_find(App_Ink *ink, i64 id)
{
    for (u32 i = 0; i < ink->count; i++) {
        if (ink->strokes[i].id == id) {
            return &ink->strokes[i];
        }
    }
    return nullptr;
}

// As máscaras guardadas saem (a memória delas volta); a próxima pintura refaz as que aparecem.
static void app_ink_masks_reset(App_Ink *ink)
{
    arena_clear(ink->mask_arena);
    ink->mask_bytes = 0;
    ink->layers = nullptr;
    ink->layer_count = ink->layer_capacity = 0;
    for (u32 i = 0; i < ink->count; i++) {
        ink->strokes[i].mask = nullptr;
        ink->strokes[i].mask_count = 0;
    }
}

static void app_ink_cancel_live(App_Ink *ink)
{
    ink->pending = false;
    ink->drawing = false;
    ink->erasing = false;
    ink->right_button = false;
    ink->live = (App_InkStroke) {0};
    ink->live_smooth_done = 0;
    ink->live_from = 0;
    ink->live_settled = 0;
    ink->live_key[0] = ink->live_key[1] = UINT32_MAX;
    ink->live_pending = false;
    ink->live_straight = false;
    ink->live_shape_capacity = 0;
    ink->live_full = false;
    arena_clear(ink->live_arena);
    arena_clear(ink->live_mask_arena);
    ink->live_capacity_points = 0;
    ink->live_capacity_anchors = 0;
    ink->erased_now = nullptr;
    ink->erased_now_count = 0;
    ink->erased_now_capacity = 0;
}

// O escopo da tela em construção: as telas que mostram questões chamam a cada quadro. Um escopo
// novo lê os traços dele do banco (uma vez) e zera o desfazer.
static void app_ink_scope(App *app, Str8 scope)
{
    App_Ink *ink = &app->ink;
    ink->active = true;
    if (scope.len == 0 || (ink->loaded && str8_equal(scope, ink->scope))) {
        return;
    }
    app_ink_cancel_live(ink);
    arena_clear(ink->arena);
    arena_clear(ink->undo_arena);
    ink->strokes = nullptr;
    ink->count = ink->capacity = 0;
    ink->undo_count = ink->redo_count = 0;
    app_ink_masks_reset(ink);
    ink->scope = str8_copy(ink->arena, str8_prefix(scope, DB_INK_SCOPE_MAX));
    ink->loaded = true;
    ink->load_error = (Str8) {0};
    if (app->db == nullptr) {
        return;
    }
    TempArena scratch = scratch_begin(&ink->arena, 1);
    Db_InkStrokes rows = {0};
    Str8 error = {0};
    if (!db_ink_load(app->db, scratch.arena, ink->scope, &rows, &error)) {
        ink->load_error = str8_copy(ink->arena, error);
        LOG_WARN("marcações: %.*s", (int) error.len, (const char *) error.data);
    }
    for (u32 i = 0; i < rows.count; i++) {
        const Db_InkStroke *row = &rows.items[i];
        App_InkStroke decoded = {
            .id = row->id, .marker = row->marker, .color = row->color, .size = row->size};
        if (!app_ink_decode(ink->arena, row->points, &decoded)) {
            LOG_WARN("marcações: o traço %lld não é do formato e ficou de fora",
                     (long long) row->id);
            continue;
        }
        decoded.question = str8_copy(ink->arena, row->question);
        *app_ink_push(ink) = decoded;
        ink->last_id = MAX(ink->last_id, row->id);
    }
    scratch_end(scratch);
}

// ---- As gravações ------------------------------------------------------------------------------

static void app_ink_write_add(App *app, const App_InkStroke *s)
{
    App_Ink *ink = &app->ink;
    if (app->db == nullptr) {
        return;
    }
    Arena *frame = app->frame_arena;
    Str8 now = app->local_valid ? app_datetime_format_iso(frame, app->local) : (Str8) {0};
    if (now.len == 0) {
        now = S8("2000-01-01 00:00:00");
    }
    App_Write write = {
        .kind = APP_WRITE_INK_ADD,
        .domain = DB_DOMAIN_COUNT,
        .number = s->id,
        .flag = s->marker,
        .text = {ink->scope, s->question, app_ink_encode(frame, s), now,
                 app_ink_color_text(frame, s->color), str8_fmt(frame, "%.2f", (f64) s->size)},
    };
    Str8 error = {0};
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    }
}

// Os ids em bytes (8 cada, little-endian), para a fila.
static Str8 app_ink_ids_bytes(Arena *arena, const i64 *ids, u32 count)
{
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) count * 8u);
    for (u32 i = 0; i < count; i++) {
        for (u32 b = 0; b < 8; b++) {
            out[i * 8u + b] = (u8) ((u64) ids[i] >> (8u * b));
        }
    }
    return str8(out, (u64) count * 8u);
}

static void app_ink_write_delete(App *app, const i64 *ids, u32 count)
{
    if (app->db == nullptr || count == 0) {
        return;
    }
    App_Write write = {.kind = APP_WRITE_INK_DELETE,
                       .domain = DB_DOMAIN_COUNT,
                       .number = count,
                       .text = {app_ink_ids_bytes(app->frame_arena, ids, count)}};
    Str8 error = {0};
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    }
}

// ---- O desfazer --------------------------------------------------------------------------------

static void app_ink_action_push(App_InkAction *stack, u32 *count, Arena *arena, App_InkDid did,
                                const i64 *ids, u32 n)
{
    if (*count == APP_INK_UNDO_MAX) { // o mais antigo sai
        memmove(stack, stack + 1, sizeof(App_InkAction) * (APP_INK_UNDO_MAX - 1u));
        (*count)--;
    }
    i64 *copy = PUSH_ARRAY_NO_ZERO(arena, i64, MAX(n, 1u));
    memcpy(copy, ids, sizeof(i64) * n);
    stack[(*count)++] = (App_InkAction) {.did = did, .ids = copy, .count = n};
}

// Uma ação nova: entra no desfazer e o refazer acaba.
static void app_ink_did(App_Ink *ink, App_InkDid did, const i64 *ids, u32 n)
{
    app_ink_action_push(ink->undo, &ink->undo_count, ink->undo_arena, did, ids, n);
    ink->redo_count = 0;
}

// Mostra (`back` = os traços voltam) ou apaga os traços `ids`, gravando.
static void app_ink_set_erased(App *app, const i64 *ids, u32 n, bool erased)
{
    App_Ink *ink = &app->ink;
    for (u32 i = 0; i < n; i++) {
        App_InkStroke *s = app_ink_find(ink, ids[i]);
        if (s == nullptr) {
            continue;
        }
        s->erased = erased;
        if (!erased) {
            app_ink_write_add(app, s);
        }
    }
    if (erased) {
        app_ink_write_delete(app, ids, n);
    }
}

static void app_ink_undo(App *app, bool redo)
{
    App_Ink *ink = &app->ink;
    App_InkAction *from = redo ? ink->redo : ink->undo;
    u32 *from_count = redo ? &ink->redo_count : &ink->undo_count;
    if (*from_count == 0 || ink->drawing || ink->erasing) {
        return;
    }
    App_InkAction action = from[--(*from_count)];
    // Desfazer um traço feito o apaga; desfazer uma borrachada traz os apagados (e refazer, o
    // contrário).
    bool erase = (action.did == APP_INK_DID_ADD) != redo;
    app_ink_set_erased(app, action.ids, action.count, erase);
    if (redo) {
        app_ink_action_push(ink->undo, &ink->undo_count, ink->undo_arena, action.did, action.ids,
                            action.count);
    } else {
        app_ink_action_push(ink->redo, &ink->redo_count, ink->undo_arena, action.did, action.ids,
                            action.count);
    }
    app_request_frame(app);
}

// "Limpar tudo" (depois da confirmação): todos os traços do escopo saem, numa gravação só; o
// desfazer os traz de volta.
static void app_ink_clear_all(App *app)
{
    App_Ink *ink = &app->ink;
    if (!ink->loaded || ink->scope.len == 0) {
        return;
    }
    TempArena scratch = scratch_begin(nullptr, 0);
    i64 *ids = PUSH_ARRAY_NO_ZERO(scratch.arena, i64, MAX(ink->count, 1u));
    u32 n = 0;
    for (u32 i = 0; i < ink->count; i++) {
        if (!ink->strokes[i].erased) {
            ink->strokes[i].erased = true;
            ids[n++] = ink->strokes[i].id;
        }
    }
    if (n > 0 && app->db != nullptr) {
        App_Write write = {
            .kind = APP_WRITE_INK_CLEAR, .domain = DB_DOMAIN_COUNT, .text = {ink->scope}};
        Str8 error = {0};
        if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
            app_notice_write_failure(app, error);
        }
        app_ink_did(ink, APP_INK_DID_ERASE, ids, n);
    }
    scratch_end(scratch);
    app_request_frame(app);
}

// Os traços à vista no escopo (os do painel: "Limpar tudo" só aparece com algum).
static u32 app_ink_visible_count(const App_Ink *ink)
{
    u32 n = 0;
    for (u32 i = 0; i < ink->count; i++) {
        n += !ink->strokes[i].erased;
    }
    return n;
}

// ---- Os lugares do quadro ----------------------------------------------------------------------

static App_InkFrame *app_ink_building(App_Ink *ink) { return &ink->frames[ink->current]; }
static App_InkFrame *app_ink_shown(App_Ink *ink) { return &ink->frames[ink->current ^ 1u]; }

// O começo de cada quadro: o registro em construção passa a ser o do quadro mostrado, e o novo
// começa vazio.
static void app_ink_frame_begin(App *app)
{
    App_Ink *ink = &app->ink;
    ink->was_active = ink->active;
    ink->active = false;
    ink->current ^= 1u;
    App_InkFrame *f = app_ink_building(ink);
    arena_clear(f->arena);
    *f = (App_InkFrame) {.arena = f->arena};
    if (!ink->was_active && ink->tool != APP_INK_NONE) {
        // Saiu das questões: a ferramenta volta ao mouse (o traço em curso some).
        ink->tool = APP_INK_NONE;
        ink->panel_open = false;
        app_ink_cancel_live(ink);
    }
}

// Os lugares só servem com traços na página (mesmo apagados, que o desfazer traz de volta) ou com
// uma ferramenta na mão: sem isso, as telas não registram nada nem medem as palavras (quem não usa
// as marcações não paga por elas). A ferramenta escolhida num quadro vale no registro dele, antes
// da entrada do seguinte.
static bool app_ink_needed(const App_Ink *ink)
{
    return ink->active && (ink->count > 0 || ink->tool != APP_INK_NONE);
}

static App_InkSpot *app_ink_spot_push(App *app, App_InkAt kind, Str8 key, Str8 question, UI_Id id)
{
    App_InkFrame *f = app_ink_building(&app->ink);
    if (id == 0 || key.len == 0) {
        return nullptr;
    }
    if (f->count == f->capacity) {
        u32 capacity = MAX(32u, f->capacity * 2u);
        App_InkSpot *grown = PUSH_ARRAY(f->arena, App_InkSpot, capacity);
        if (f->count > 0) {
            memcpy(grown, f->spots, sizeof(App_InkSpot) * f->count);
        }
        f->spots = grown;
        f->capacity = capacity;
    }
    App_InkSpot *spot = &f->spots[f->count++];
    *spot = (App_InkSpot) {.kind = kind,
                           .key = str8_copy(f->arena, str8_prefix(key, DB_INK_SCOPE_MAX)),
                           .question = str8_copy(f->arena, str8_prefix(question, DB_INK_SCOPE_MAX)),
                           .id = id};
    return spot;
}

// O documento de um texto (o texto-base, `kind` APP_INK_AT_TEXT com a chave dele, ou o enunciado,
// APP_INK_AT_STATEMENT com a da questão), depois de app_doc_view.
static void app_ink_doc(App *app, App_InkAt kind, Str8 key, Str8 question, const App_Doc *doc)
{
    if (!app_ink_needed(&app->ink) || doc == nullptr || doc->id == 0) {
        return;
    }
    App_InkSpot *spot = app_ink_spot_push(app, kind, key, question, doc->id);
    if (spot != nullptr) {
        spot->doc = doc;
    }
}

// As linhas de uma alternativa: o nó `id` é a caixa delas (x = 0 no começo de cada linha, `line`
// dp por linha), `text` o texto puro de onde `lines` foi quebrado. As palavras ficam medidas aqui.
static void app_ink_lines(App *app, Str8 question, u32 option, UI_Id id, const App_Lines *lines,
                          Str8 text, const UI_TextStyle *style, f32 line)
{
    if (!app_ink_needed(&app->ink) || lines->count == 0) {
        return;
    }
    App_InkFrame *f = app_ink_building(&app->ink);
    Str8 key =
        str8_fmt(f->arena, "%.*s#%u", (int) question.len, (const char *) question.data, option);
    App_InkSpot *spot = app_ink_spot_push(app, APP_INK_AT_OPTION, key, question, id);
    if (spot == nullptr) {
        return;
    }
    u32 words = 0;
    for (u32 i = 0; i < lines->count; i++) {
        words += 1u;
        for (u64 c = 0; c < lines->line[i].len; c++) {
            words += lines->line[i].data[c] == ' ';
        }
    }
    spot->lines = PUSH_ARRAY(f->arena, App_InkLine, lines->count);
    spot->atoms = PUSH_ARRAY(f->arena, App_InkAtom, words);
    spot->line_count = lines->count;
    for (u32 i = 0; i < lines->count; i++) {
        Str8 l = lines->line[i];
        spot->lines[i] = (App_InkLine) {.y0 = (f32) i * line, .y1 = (f32) (i + 1u) * line};
        u64 base = l.data != nullptr && l.data >= text.data && l.data <= text.data + text.len
                       ? (u64) (l.data - text.data)
                       : 0u;
        // A linha medida de uma vez: a largura de um prefixo é o fim do avanço do último glifo
        // antes dele (o que font_measure daria, sem medir um prefixo por palavra).
        Font_Run run = font_shape(f->arena, style->font, style->size, l);
        u32 glyph = 0;
        u64 at = 0;
        while (at <= l.len) {
            u64 end = at;
            while (end < l.len && l.data[end] != ' ') {
                end++;
            }
            if (end > at || l.len == 0) {
                while (glyph < run.count && run.glyphs[glyph].byte_offset < at) {
                    glyph++;
                }
                f32 x0 =
                    glyph > 0 ? run.glyphs[glyph - 1u].x + run.glyphs[glyph - 1u].advance : 0.0f;
                while (glyph < run.count && run.glyphs[glyph].byte_offset < end) {
                    glyph++;
                }
                f32 x1 =
                    glyph > 0 ? run.glyphs[glyph - 1u].x + run.glyphs[glyph - 1u].advance : 0.0f;
                spot->atoms[spot->atom_count++] =
                    (App_InkAtom) {.x0 = x0, .x1 = x1, .begin = (u32) (base + at), .line = i};
            }
            at = end + 1u;
        }
    }
}

// O bloco de uma questão (o nó `id`): o que não cai em nenhum texto se prende ao canto dele.
static void app_ink_block(App *app, Str8 question, UI_Id id)
{
    if (app_ink_needed(&app->ink)) {
        (void) app_ink_spot_push(app, APP_INK_AT_BLOCK, question, question, id);
    }
}

// Na pintura: o retângulo de cada lugar e, nos documentos, as linhas e as letras (dp), copiadas
// para valer no quadro seguinte (a entrada) mesmo que o documento troque.
static void app_ink_spots_measure(App *app, App_InkFrame *f)
{
    f32 scale = app->scale;
    for (u32 i = 0; i < f->count; i++) {
        App_InkSpot *spot = &f->spots[i];
        spot->rect = ui_rect(app->ui, spot->id);
        if (spot->doc == nullptr || rect_is_empty(spot->rect)) {
            continue;
        }
        const App_Doc *doc = spot->doc;
        const App_DocLayout *layout = &doc->layout;
        spot->lines = PUSH_ARRAY_NO_ZERO(f->arena, App_InkLine, MAX(layout->sel_line_count, 1u));
        spot->atoms = PUSH_ARRAY_NO_ZERO(f->arena, App_InkAtom, MAX(layout->sel_atom_count, 1u));
        spot->line_count = spot->atom_count = 0;
        for (u32 l = 0; l < layout->sel_line_count; l++) {
            const App_DocSelLine *line = &layout->sel_lines[l];
            const App_DocBox *leaf = line->leaf;
            if (leaf->shown <= 0.0f || line->count == 0) {
                continue;
            }
            f32 shift = line->scrolls && leaf->scroller != 0
                            ? layout->scrollers[leaf->scroller - 1].offset
                            : 0.0f;
            u32 index = spot->line_count++;
            spot->lines[index] = (App_InkLine) {.y0 = (leaf->top + line->y0) / scale,
                                                .y1 = (leaf->top + line->y1) / scale};
            for (u32 a = 0; a < line->count; a++) {
                const App_DocSelAtom *atom = &layout->sel_atoms[line->first + a];
                spot->atoms[spot->atom_count++] = (App_InkAtom) {
                    .x0 = (leaf->left - shift + atom->x0) / scale,
                    .x1 = (leaf->left - shift + atom->x1) / scale,
                    .begin = atom->begin,
                    .line = index,
                };
            }
        }
        spot->doc = nullptr; // não vale no quadro seguinte
    }
}

// O índice dos lugares do quadro por tipo e chave, feito na pintura, depois da medição (só os
// lugares com retângulo): sem ele, cada âncora de cada traço percorreria todos os lugares (num
// simulado longo, centenas) a cada quadro.
static void app_ink_spot_index(App_InkFrame *f)
{
    u32 size = 64u;
    while (size < f->count * 2u) {
        size *= 2u;
    }
    f->index = PUSH_ARRAY(f->arena, u32, size);
    f->index_mask = size - 1u;
    for (u32 i = 0; i < f->count; i++) {
        const App_InkSpot *spot = &f->spots[i];
        if (rect_is_empty(spot->rect)) {
            continue;
        }
        u32 slot = (u32) hash_str8(spot->key, spot->kind) & f->index_mask;
        while (f->index[slot] != 0) {
            slot = (slot + 1u) & f->index_mask;
        }
        f->index[slot] = i + 1u;
    }
}

// O lugar `kind`/`key` do quadro (o primeiro registrado, se há dois), com retângulo; nullptr se não
// está.
static const App_InkSpot *app_ink_spot_find(const App_InkFrame *f, App_InkAt kind, Str8 key)
{
    if (f->index == nullptr) {
        return nullptr;
    }
    u32 slot = (u32) hash_str8(key, kind) & f->index_mask;
    while (f->index[slot] != 0) {
        const App_InkSpot *spot = &f->spots[f->index[slot] - 1u];
        if (spot->kind == kind && str8_equal(spot->key, key)) {
            return spot;
        }
        slot = (slot + 1u) & f->index_mask;
    }
    return nullptr;
}

// ---- Prender um ponto e achar o lugar dele -----------------------------------------------------

static f32 app_ink_rect_distance(Rect r, V2 p)
{
    f32 dx = p.x < r.x0 ? r.x0 - p.x : (p.x > r.x1 ? p.x - r.x1 : 0.0f);
    f32 dy = p.y < r.y0 ? r.y0 - p.y : (p.y > r.y1 ? p.y - r.y1 : 0.0f);
    return dx > dy ? dx : dy;
}

// O lugar que prende o ponto `p` (px), no quadro que o dono viu: o texto sob ele (o menor, se dois
// se cobrem) ou o mais perto, a até APP_INK_FAR_TEXT dp (a seta na margem acompanha a alternativa
// quando o porquê entra no meio); sem texto por perto, o bloco da questão sob ele (ou o mais
// perto).
static const App_InkSpot *app_ink_spot_at(const App_InkFrame *f, V2 p)
{
    // Dentro ganha de perto: entre os de dentro, o menor; entre os de fora, o mais perto.
    const App_InkSpot *inside = nullptr;
    f32 inside_area = 0.0f;
    const App_InkSpot *near = nullptr;
    f32 near_d = APP_INK_FAR_TEXT * f->scale;
    for (u32 i = 0; i < f->count; i++) {
        const App_InkSpot *spot = &f->spots[i];
        if (spot->kind == APP_INK_AT_BLOCK || rect_is_empty(spot->rect) || spot->atom_count == 0) {
            continue;
        }
        f32 d = app_ink_rect_distance(spot->rect, p);
        if (d <= 0.0f) {
            f32 area = rect_width(spot->rect) * rect_height(spot->rect);
            if (inside == nullptr || area < inside_area) {
                inside = spot;
                inside_area = area;
            }
        } else if (d <= near_d) {
            near = spot;
            near_d = d;
        }
    }
    if (inside != nullptr || near != nullptr) {
        return inside != nullptr ? inside : near;
    }
    const App_InkSpot *best = nullptr;
    f32 best_score = 0.0f;
    for (u32 i = 0; i < f->count; i++) {
        const App_InkSpot *spot = &f->spots[i];
        if (spot->kind != APP_INK_AT_BLOCK || rect_is_empty(spot->rect)) {
            continue;
        }
        f32 d = app_ink_rect_distance(spot->rect, p);
        if (best == nullptr || d < best_score) {
            best = spot;
            best_score = d;
        }
    }
    return best;
}

static i16 app_ink_quantize(f32 dp)
{
    f32 v = dp * 8.0f;
    v = v < -32760.0f ? -32760.0f : (v > 32760.0f ? 32760.0f : v);
    return (i16) (v < 0.0f ? v - 0.5f : v + 0.5f);
}

// Prende `p` (px) ao lugar `spot`: a letra (ou palavra) mais perto e o deslocamento até ela.
static App_InkPoint app_ink_locate(const App_InkFrame *f, const App_InkSpot *spot, V2 p)
{
    V2 local = v2((p.x - spot->rect.x0) / f->scale, (p.y - spot->rect.y0) / f->scale);
    if (spot->kind == APP_INK_AT_BLOCK || spot->atom_count == 0) {
        return (App_InkPoint) {.dx = app_ink_quantize(local.x), .dy = app_ink_quantize(local.y)};
    }
    // A linha mais perto na vertical; nela, a letra mais perto na horizontal.
    u32 line = 0;
    f32 line_d = 0.0f;
    for (u32 i = 0; i < spot->line_count; i++) {
        const App_InkLine *l = &spot->lines[i];
        f32 d = local.y < l->y0 ? l->y0 - local.y : (local.y > l->y1 ? local.y - l->y1 : 0.0f);
        if (i == 0 || d < line_d) {
            line = i;
            line_d = d;
        }
    }
    const App_InkAtom *best = nullptr;
    f32 best_d = 0.0f;
    for (u32 i = 0; i < spot->atom_count; i++) {
        const App_InkAtom *a = &spot->atoms[i];
        if (a->line != line) {
            continue;
        }
        f32 d = local.x < a->x0 ? a->x0 - local.x : (local.x > a->x1 ? local.x - a->x1 : 0.0f);
        if (best == nullptr || d < best_d) {
            best = a;
            best_d = d;
        }
    }
    if (best == nullptr) {
        best = &spot->atoms[0];
    }
    return (App_InkPoint) {.offset = best->begin,
                           .dx = app_ink_quantize(local.x - best->x0),
                           .dy = app_ink_quantize(local.y - spot->lines[best->line].y0)};
}

// O canto (dp, a partir do canto do lugar) da letra do byte `offset`: a última que começa nele ou
// antes (o texto que mudou desde o traço cai na mais perto).
static V2 app_ink_atom_corner(const App_InkSpot *spot, u32 offset)
{
    if (spot->atom_count == 0) {
        return v2(0.0f, 0.0f);
    }
    u32 lo = 0;
    u32 hi = spot->atom_count;
    while (hi - lo > 1u) {
        u32 mid = (lo + hi) / 2u;
        if (spot->atoms[mid].begin <= offset) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const App_InkAtom *a = &spot->atoms[lo];
    return v2(a->x0, spot->lines[a->line].y0);
}

// ---- A geometria de um traço na tela -----------------------------------------------------------

// Onde o ponto `p`, preso ao lugar `spot`, está na tela (px), na escala `scale`.
static V2 app_ink_point_on(const App_InkSpot *spot, const App_InkPoint *p, f32 scale)
{
    V2 corner =
        spot->kind == APP_INK_AT_BLOCK ? v2(0.0f, 0.0f) : app_ink_atom_corner(spot, p->offset);
    return v2(spot->rect.x0 + (corner.x + (f32) p->dx / 8.0f) * scale,
              spot->rect.y0 + (corner.y + (f32) p->dy / 8.0f) * scale);
}

// O mesmo para o ponto `p`, preso a uma das âncoras do traço `s`, no registro `f`; false se o lugar
// dele não está.
static bool app_ink_point_screen(const App_InkFrame *f, const App_InkStroke *s,
                                 const App_InkPoint *p, V2 *out)
{
    if (p->anchor >= s->anchor_count) {
        return false;
    }
    const App_InkAnchor *a = &s->anchors[p->anchor];
    const App_InkSpot *spot = app_ink_spot_find(f, a->kind, a->key);
    if (spot == nullptr) {
        return false;
    }
    *out = app_ink_point_on(spot, p, f->scale);
    return true;
}

// Os pontos do traço na tela (px) e as quebras: um ponto cujo lugar não está à vista quebra, e um
// salto maior que o passo e a espessura (o texto recomposto) começa um pedaço novo. Guarda o
// resultado no traço, na arena do registro (a borracha do quadro seguinte o usa).
static void app_ink_place(App_InkFrame *f, App_InkStroke *s)
{
    s->shown = nullptr;
    s->shown_break = nullptr;
    s->shown_count = 0;
    if (s->point_count == 0) {
        return;
    }
    const App_InkSpot **spots = PUSH_ARRAY(f->arena, const App_InkSpot *, s->anchor_count);
    for (u32 i = 0; i < s->anchor_count; i++) {
        spots[i] = app_ink_spot_find(f, s->anchors[i].kind, s->anchors[i].key);
    }
    s->shown = PUSH_ARRAY_NO_ZERO(f->arena, V2, s->point_count);
    s->shown_break = PUSH_ARRAY_NO_ZERO(f->arena, u8, s->point_count);
    f32 split = (APP_INK_STEP + APP_INK_SPLIT + s->size) * f->scale;
    bool gap = true;
    for (u32 i = 0; i < s->point_count; i++) {
        const App_InkPoint *p = &s->points[i];
        const App_InkSpot *spot = spots[p->anchor];
        if (spot == nullptr) {
            gap = true;
            continue;
        }
        V2 at = app_ink_point_on(spot, p, f->scale);
        bool jump = false;
        if (!gap && s->shown_count > 0) {
            V2 d = v2_sub(at, s->shown[s->shown_count - 1]);
            jump = d.x * d.x + d.y * d.y > split * split;
        }
        s->shown_break[s->shown_count] = (u8) (gap || jump);
        s->shown[s->shown_count++] = at;
        gap = false;
    }
    if (s->shown_count > 0) {
        Rect box = {s->shown[0].x, s->shown[0].y, s->shown[0].x, s->shown[0].y};
        for (u32 i = 1; i < s->shown_count; i++) {
            box.x0 = MIN(box.x0, s->shown[i].x);
            box.y0 = MIN(box.y0, s->shown[i].y);
            box.x1 = MAX(box.x1, s->shown[i].x);
            box.y1 = MAX(box.y1, s->shown[i].y);
        }
        s->shown_box = box;
    }
}

#include "app/app_tinta_desenho.c"

static void app_ink_cursor_update(App *app); // app_tinta_painel.c

// A camada dos traços: um nó flutuante sobre a vista rolável (antes do rodapé preso, que fica por
// cima), que deixa o mouse passar: o clique é das alternativas e dos botões de baixo (a entrada das
// marcações, app_ink_mouse, fica com os arrastos). Chamada pela casca, depois da tela.
static void app_ink_layer(App *app)
{
    App_Ink *ink = &app->ink;
    if (!ink->active) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Layout *layout = &app->layout;
    UI_Scroll scroll = ui_scroll(ui, app->content_id);
    f32 height = rect_is_empty(scroll.view) ? (f32) app->height / app->scale
                                            : rect_height(scroll.view) / app->scale;
    UI_Style style = {
        .width = ui_fixed(layout->width - layout->menu),
        .height = ui_fixed(MAX(height, 1.0f)),
        .float_align_x = UI_ALIGN_START,
        .float_align_y = UI_ALIGN_START,
        .float_offset = {-layout->margin, -layout->top},
    };
    UI_NODE(ui, 0, UI_NODE_FLOATING | UI_NODE_PASSTHROUGH, &style)
    {
        ui_node_paint(ui, app_ink_paint, app);
    }
    app_ink_cursor_update(app);
}

// ---- A entrada ---------------------------------------------------------------------------------

static void app_ink_live_point(App *app, V2 p);

// O ponto `p` (px) cai na folha do registro `f`: a área que desenha (a vista rolável sem o rodapé
// preso) menos a faixa da barra de rolagem.
static bool app_ink_on_sheet(const App_InkFrame *f, V2 p)
{
    return f->painted && rect_contains(f->canvas, p) && p.x < f->canvas.x1 - f->bar;
}

// O ponto `p` (px) cai na folha do quadro que o dono viu.
static bool app_ink_over_canvas(App *app, V2 p)
{
    App_Ink *ink = &app->ink;
    return ink->was_active && app_ink_on_sheet(app_ink_shown(ink), p);
}

// A âncora `kind`/`key` no traço em curso (nova no fim da lista, até 255).
static i32 app_ink_live_anchor(App *app, App_InkAt kind, Str8 key)
{
    App_Ink *ink = &app->ink;
    App_InkStroke *s = &ink->live;
    for (u32 i = 0; i < s->anchor_count; i++) {
        if (s->anchors[i].kind == kind && str8_equal(s->anchors[i].key, key)) {
            return (i32) i;
        }
    }
    if (s->anchor_count >= 255u) {
        return -1;
    }
    if (s->anchor_count == ink->live_capacity_anchors) {
        u32 capacity = MAX(8u, ink->live_capacity_anchors * 2u);
        App_InkAnchor *grown = PUSH_ARRAY(ink->live_arena, App_InkAnchor, capacity);
        if (s->anchor_count > 0) {
            memcpy(grown, s->anchors, sizeof(App_InkAnchor) * s->anchor_count);
        }
        s->anchors = grown;
        ink->live_capacity_anchors = capacity;
    }
    s->anchors[s->anchor_count] =
        (App_InkAnchor) {.kind = kind, .key = str8_copy(ink->live_arena, key)};
    return (i32) s->anchor_count++;
}

// Um ponto do traço em curso em `p` (px), preso ao conteúdo do quadro que o dono viu.
static void app_ink_live_add(App *app, V2 p)
{
    App_Ink *ink = &app->ink;
    const App_InkFrame *f = app_ink_shown(ink);
    const App_InkSpot *spot = app_ink_spot_at(f, p);
    if (spot == nullptr) {
        return;
    }
    i32 anchor = app_ink_live_anchor(app, spot->kind, spot->key);
    if (anchor < 0) {
        return;
    }
    App_InkStroke *s = &ink->live;
    if (s->point_count == 0) {
        s->question = str8_copy(ink->live_arena, spot->question);
    }
    if (s->point_count == ink->live_capacity_points) {
        u32 capacity = MAX(256u, ink->live_capacity_points * 2u);
        App_InkPoint *grown = PUSH_ARRAY(ink->live_arena, App_InkPoint, capacity);
        if (s->point_count > 0) {
            memcpy(grown, s->points, sizeof(App_InkPoint) * s->point_count);
        }
        s->points = grown;
        ink->live_capacity_points = capacity;
    }
    App_InkPoint point = app_ink_locate(f, spot, p);
    point.anchor = (u8) anchor;
    s->points[s->point_count++] = point;
}

static void app_ink_finish(App *app);
static void app_ink_begin(App *app, V2 p, bool right);

// O passo mínimo do traço `s` (dp): no lápis, 1 dp (a letra miúda escrita à mão continua inteira)
// ou um quarto da espessura; no marca-texto, 15% da altura.
static f32 app_ink_min_step(const App_InkStroke *s)
{
    return MAX(APP_INK_MIN_STEP, s->size * (s->marker ? 0.15f : 0.25f));
}

static V2 app_ink_lerp(V2 a, V2 b, f32 t)
{
    return v2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
}

// A distância elevada a 1/2: o espaço entre os nós da curva centrípeta.
static f32 app_ink_knot(V2 a, V2 b)
{
    V2 d = v2_sub(b, a);
    return sqrtf(sqrtf(d.x * d.x + d.y * d.y));
}

// O ponto u ∈ [0, 1] do trecho p1–p2 da Catmull-Rom centrípeta por p0, p1, p2 e p3 (a pirâmide de
// Barry e Goldman): a curva passa pelos pontos, sem laço nem bico, mesmo com eles espaçados de
// jeito desigual. Com dois pontos seguidos no mesmo lugar, a reta p1–p2.
static V2 app_ink_catmull(V2 p0, V2 p1, V2 p2, V2 p3, f32 u)
{
    f32 d01 = app_ink_knot(p0, p1);
    f32 d12 = app_ink_knot(p1, p2);
    f32 d23 = app_ink_knot(p2, p3);
    if (!(d01 > 1e-3f) || !(d12 > 1e-3f) || !(d23 > 1e-3f)) {
        return app_ink_lerp(p1, p2, u);
    }
    f32 t1 = d01;
    f32 t2 = t1 + d12;
    f32 t3 = t2 + d23;
    f32 t = t1 + d12 * u;
    V2 a1 = app_ink_lerp(p0, p1, t / t1);
    V2 a2 = app_ink_lerp(p1, p2, (t - t1) / d12);
    V2 a3 = app_ink_lerp(p2, p3, (t - t2) / d23);
    V2 b1 = app_ink_lerp(a1, a2, t / t2);
    V2 b2 = app_ink_lerp(a2, a3, (t - t1) / (t3 - t1));
    return app_ink_lerp(b1, b2, (t - t1) / d12);
}

// `a` espelhado do outro lado de `b` (o ponto que falta numa ponta da curva: a reta continua).
static V2 app_ink_mirror(V2 a, V2 b) { return v2(2.0f * b.x - a.x, 2.0f * b.y - a.y); }

// A direção vira mais de 70° em `at` (de `from` para `to`): é uma quina, não uma volta.
static bool app_ink_corner(V2 from, V2 at, V2 to)
{
    V2 in = v2_sub(at, from);
    V2 out = v2_sub(to, at);
    f32 lens = sqrtf((in.x * in.x + in.y * in.y) * (out.x * out.x + out.y * out.y));
    return lens > 0.0f && (in.x * out.x + in.y * out.y) < 0.34202f * lens; // cos 70°
}

// O trecho a–b (px na tela do quadro que o dono viu) no traço em curso: os pontos do meio, a no
// máximo APP_INK_STEP dp um do outro, sobre a curva por `before`, a, b e `after` (cada um preso ao
// seu lugar), e o b. Numa quina em a ou em b, o trecho sai ou chega reto (a ponta do ✓ e do
// zigue-zague fica ponta; a volta continua lisa).
static void app_ink_live_span(App *app, V2 before, V2 a, V2 b, V2 after, f32 scale)
{
    if (app_ink_corner(before, a, b)) {
        before = app_ink_mirror(b, a);
    }
    if (app_ink_corner(a, b, after)) {
        after = app_ink_mirror(a, b);
    }
    V2 d = v2_sub(b, a);
    f32 len = sqrtf(d.x * d.x + d.y * d.y);
    u32 steps = (u32) ceilf(len / (APP_INK_STEP * scale));
    steps = MIN(MAX(steps, 1u), 4096u);
    for (u32 k = 1; k < steps; k++) {
        app_ink_live_add(app, app_ink_catmull(before, a, b, after, (f32) k / (f32) steps));
    }
    app_ink_live_add(app, b);
}

// Onde o ponto `index` do traço em curso está na tela do quadro que o dono viu; sem o lugar dele
// (raro), `fallback`.
static V2 app_ink_live_at(App *app, u32 index, V2 fallback)
{
    V2 at = fallback;
    const App_InkStroke *s = &app->ink.live;
    if (index < s->point_count) {
        (void) app_ink_point_screen(app_ink_shown(&app->ink), s, &s->points[index], &at);
    }
    return at;
}

// O ponto `p` (px) do mouse no traço em curso. Os pontos do mouse que entram (a cada passo mínimo)
// são os nós, cada um suavizado com os vizinhos (¼, ½, ¼: o mouse dá pixels inteiros, e a curva
// passando por cada meio pixel de erro dobraria a cada nó), menos o primeiro, o último e os de
// quina; entre dois nós longe um do outro (o movimento rápido), os pontos do meio vão sobre a
// curva por eles (app_ink_catmull), não na reta. O trecho até o último nó é provisório: a curva
// dele precisa do nó seguinte, que ainda não veio (ele é estimado pelo espelho do anterior); quando
// o seguinte chega, ele é refeito. Os pontos de antes dele (live_settled) não mudam mais: o desenho
// do traço em curso guarda o que eles pintam. Solto o botão, o trecho provisório fica como está
// (o que se via é o que fica). Com o Shift, o traço é a reta do primeiro ponto até `p` (refeita a
// cada movimento); solto o Shift, a reta fica e o traço continua do fim dela.
static void app_ink_live_point(App *app, V2 p)
{
    App_Ink *ink = &app->ink;
    App_InkStroke *s = &ink->live;
    f32 scale = MAX(app_ink_shown(ink)->scale, 0.01f);
    if ((ink->mods & MOD_SHIFT) != 0) {
        s->point_count = 0;
        app_ink_live_add(app, ink->live_start);
        ink->live_settled = s->point_count;
        ink->live_key[0] = UINT32_MAX;
        ink->live_key[1] = s->point_count > 0 ? 0u : UINT32_MAX;
        ink->live_pending = false;
        ink->live_straight = true;
        app_ink_live_span(app, ink->live_start, ink->live_start, p, p, scale);
        ink->live_last = p;
        return;
    }
    if (ink->live_straight) {
        ink->live_straight = false;
        ink->live_settled = s->point_count;
        ink->live_key[0] = 0;
        ink->live_key[1] = s->point_count > 0 ? s->point_count - 1u : UINT32_MAX;
        ink->live_pending = false;
        if (s->point_count > 0) {
            ink->live_raw = s->points[s->point_count - 1u];
        }
    }
    f32 step = app_ink_min_step(s) * scale;
    V2 d = v2_sub(p, ink->live_last);
    if (s->point_count > 0 && d.x * d.x + d.y * d.y < step * step) {
        return;
    }
    V2 last = ink->live_last;
    f32 len = sqrtf(d.x * d.x + d.y * d.y);
    u32 more = (u32) ceilf(len / (APP_INK_STEP * scale)) + 1u;
    if (ink->live_pending) {
        more += s->point_count - ink->live_settled; // o trecho provisório, refeito
    }
    if (s->point_count + more > APP_INK_POINTS_MAX) {
        // O traço chegou ao tamanho máximo (o banco e o desenho de cada quadro têm limite): ele
        // entra como está, e outro continua do último nó, sem o dono perceber.
        app_ink_finish(app);
        app_ink_begin(app, last, false);
    }
    if (ink->live_pending) {
        // O trecho até o nó pendente fica pronto, agora com o nó seguinte de verdade: o pendente
        // (cru, o último da lista) vai suavizado com o de antes (cru, guardado) e o seguinte.
        App_InkPoint pending = s->points[s->point_count - 1u];
        V2 b_raw = app_ink_live_at(app, s->point_count - 1u, last);
        s->point_count = ink->live_settled;
        V2 a = app_ink_live_at(app, ink->live_key[1], b_raw);
        V2 a_raw = a;
        (void) app_ink_point_screen(app_ink_shown(ink), s, &ink->live_raw, &a_raw);
        V2 b = app_ink_corner(a_raw, b_raw, p) ? b_raw
                                               : v2((a_raw.x + 2.0f * b_raw.x + p.x) * 0.25f,
                                                    (a_raw.y + 2.0f * b_raw.y + p.y) * 0.25f);
        V2 before = ink->live_key[0] == UINT32_MAX ? app_ink_mirror(b, a)
                                                   : app_ink_live_at(app, ink->live_key[0], a);
        app_ink_live_span(app, before, a, b, p, scale);
        ink->live_settled = s->point_count;
        ink->live_key[0] = ink->live_key[1];
        ink->live_key[1] = s->point_count > 0 ? s->point_count - 1u : UINT32_MAX;
        ink->live_raw = pending;
    }
    // O trecho até `p`, provisório.
    V2 a = app_ink_live_at(app, ink->live_key[1], last);
    V2 before = ink->live_key[0] == UINT32_MAX ? app_ink_mirror(p, a)
                                               : app_ink_live_at(app, ink->live_key[0], a);
    app_ink_live_span(app, before, a, p, app_ink_mirror(a, p), scale);
    ink->live_pending = s->point_count > ink->live_settled;
    ink->live_last = p;
}

// O quadrado da menor distância entre os segmentos a0–a1 e b0–b1 (0 se eles se cruzam).
static f32 app_ink_segments_distance2(V2 a0, V2 a1, V2 b0, V2 b1)
{
    V2 da = v2_sub(a1, a0);
    V2 db = v2_sub(b1, b0);
    f32 s0 = da.x * (b0.y - a0.y) - da.y * (b0.x - a0.x);
    f32 s1 = da.x * (b1.y - a0.y) - da.y * (b1.x - a0.x);
    f32 t0 = db.x * (a0.y - b0.y) - db.y * (a0.x - b0.x);
    f32 t1 = db.x * (a1.y - b0.y) - db.y * (a1.x - b0.x);
    if (((s0 > 0.0f && s1 < 0.0f) || (s0 < 0.0f && s1 > 0.0f)) &&
        ((t0 > 0.0f && t1 < 0.0f) || (t0 < 0.0f && t1 > 0.0f))) {
        return 0.0f;
    }
    f32 d = app_ink_segment_distance2(a0, b0, b1);
    d = MIN(d, app_ink_segment_distance2(a1, b0, b1));
    d = MIN(d, app_ink_segment_distance2(b0, a0, a1));
    return MIN(d, app_ink_segment_distance2(b1, a0, a1));
}

// O trecho k de um pedaço [begin, end) da poligonal: o segmento até o vértice seguinte (o ponto
// sozinho, no pedaço de um vértice). false no último vértice de um pedaço com mais de um.
static bool app_ink_piece_segment(const App_InkPolyline *poly, u32 begin, u32 end, u32 k, V2 *a,
                                  V2 *b)
{
    if (k + 1u >= end && k != begin) {
        return false;
    }
    *a = poly->points[k];
    *b = k + 1u < end ? poly->points[k + 1u] : *a;
    return true;
}

// A poligonal `poly` passa a até `reach` px do segmento p–q (o disco da borracha, com q = p, ou um
// trecho de outro traço)?
static bool app_ink_polyline_near(const App_InkPolyline *poly, V2 p, V2 q, f32 reach)
{
    Rect box = {MIN(p.x, q.x) - reach, MIN(p.y, q.y) - reach, MAX(p.x, q.x) + reach,
                MAX(p.y, q.y) + reach};
    f32 reach2 = reach * reach;
    u32 begin = 0;
    for (u32 piece = 0; piece < poly->pieces; piece++) {
        u32 end = poly->ends[piece];
        for (u32 k = begin; k < end; k++) {
            V2 a = {0};
            V2 b = {0};
            if (!app_ink_piece_segment(poly, begin, end, k, &a, &b) || MAX(a.x, b.x) < box.x0 ||
                MIN(a.x, b.x) > box.x1 || MAX(a.y, b.y) < box.y0 || MIN(a.y, b.y) > box.y1) {
                continue;
            }
            if (app_ink_segments_distance2(a, b, p, q) <= reach2) {
                return true;
            }
        }
        begin = end;
    }
    return false;
}

// Os traços `a` e `b` (as poligonais do último quadro desenhado) se tocam: algum trecho de um passa
// a até `reach` (a soma dos raios) de algum trecho do outro.
static bool app_ink_polylines_touch(const App_InkPolyline *a, Rect box_a, const App_InkPolyline *b,
                                    Rect box_b, f32 reach)
{
    if (box_a.x1 + reach < box_b.x0 || box_b.x1 + reach < box_a.x0 || box_a.y1 + reach < box_b.y0 ||
        box_b.y1 + reach < box_a.y0) {
        return false;
    }
    u32 begin = 0;
    for (u32 piece = 0; piece < a->pieces; piece++) {
        u32 end = a->ends[piece];
        for (u32 k = begin; k < end; k++) {
            V2 p = {0};
            V2 q = {0};
            if (!app_ink_piece_segment(a, begin, end, k, &p, &q) ||
                MAX(p.x, q.x) + reach < box_b.x0 || MIN(p.x, q.x) - reach > box_b.x1 ||
                MAX(p.y, q.y) + reach < box_b.y0 || MIN(p.y, q.y) - reach > box_b.y1) {
                continue;
            }
            if (app_ink_polyline_near(b, p, q, reach)) {
                return true;
            }
        }
        begin = end;
    }
    return false;
}

// A poligonal de `s` no último quadro desenhado, feita uma vez por borrachada (em `polys`, na
// arena `arena`).
static const App_InkPolyline *app_ink_erase_poly(Arena *arena, App_InkPolyline *polys, bool *made,
                                                 const App_InkStroke *s, u32 index)
{
    if (!made[index]) {
        polys[index] = app_ink_polyline(arena, s->shown, s->shown_break, s->shown_count);
        made[index] = true;
    }
    return &polys[index];
}

static void app_ink_erased_push(App *app, App_InkStroke *s)
{
    App_Ink *ink = &app->ink;
    s->erased = true;
    if (ink->erased_now_count == ink->erased_now_capacity) {
        u32 capacity = MAX(16u, ink->erased_now_capacity * 2u);
        i64 *grown = PUSH_ARRAY(ink->live_arena, i64, capacity);
        if (ink->erased_now_count > 0) {
            memcpy(grown, ink->erased_now, sizeof(i64) * ink->erased_now_count);
        }
        ink->erased_now = grown;
        ink->erased_now_capacity = capacity;
    }
    ink->erased_now[ink->erased_now_count++] = s->id;
}

// A borracha em `p` (px), no quadro que o dono viu: o traço que ela toca sai com o conjunto dele
// (os traços da mesma ferramenta e cor que se tocam, de toque em toque: o item só que o dono fez
// em vários traços). Apaga na memória; a gravação vai ao soltar o botão, de uma vez.
static void app_ink_erase_at(App *app, V2 p)
{
    App_Ink *ink = &app->ink;
    const App_InkFrame *f = app_ink_shown(ink);
    f32 scale = MAX(f->scale, 0.01f);
    f32 radius = ink->prefs.eraser_size * 0.5f * scale;
    TempArena scratch = scratch_begin(&ink->live_arena, 1);
    App_InkPolyline *polys = PUSH_ARRAY(scratch.arena, App_InkPolyline, MAX(ink->count, 1u));
    bool *made = PUSH_ARRAY(scratch.arena, bool, MAX(ink->count, 1u));
    u32 *queue = PUSH_ARRAY_NO_ZERO(scratch.arena, u32, MAX(ink->count, 1u));
    for (u32 i = 0; i < ink->count; i++) {
        App_InkStroke *s = &ink->strokes[i];
        if (s->erased || s->shown_count == 0) {
            continue;
        }
        f32 reach = radius + app_ink_radius(s, scale);
        Rect box = s->shown_box;
        if (p.x < box.x0 - reach || p.x > box.x1 + reach || p.y < box.y0 - reach ||
            p.y > box.y1 + reach ||
            !app_ink_polyline_near(app_ink_erase_poly(scratch.arena, polys, made, s, i), p, p,
                                   reach)) {
            continue;
        }
        // O conjunto: os da mesma ferramenta e cor ligados a ele, de toque em toque.
        app_ink_erased_push(app, s);
        u32 head = 0;
        u32 tail = 0;
        queue[tail++] = i;
        while (head < tail) {
            u32 q = queue[head++];
            const App_InkStroke *a = &ink->strokes[q];
            for (u32 j = 0; j < ink->count; j++) {
                App_InkStroke *b = &ink->strokes[j];
                if (b->erased || b->shown_count == 0 || b->marker != a->marker ||
                    b->color != a->color) {
                    continue;
                }
                f32 touch = app_ink_radius(a, scale) + app_ink_radius(b, scale);
                if (app_ink_polylines_touch(app_ink_erase_poly(scratch.arena, polys, made, a, q),
                                            a->shown_box,
                                            app_ink_erase_poly(scratch.arena, polys, made, b, j),
                                            b->shown_box, touch)) {
                    app_ink_erased_push(app, b);
                    queue[tail++] = j;
                }
            }
        }
        app_request_frame(app);
    }
    scratch_end(scratch);
}

// Solta o botão: o traço em curso entra (gravado) ou a borrachada grava os apagados.
static void app_ink_finish(App *app)
{
    App_Ink *ink = &app->ink;
    if (ink->drawing && ink->live.point_count > 0 && ink->live.question.len > 0) {
        App_InkStroke *s = app_ink_push(ink);
        App_InkStroke *live = &ink->live;
        *s = (App_InkStroke) {
            .id = app_ink_new_id(app),
            .question = str8_copy(ink->arena, live->question),
            .marker = live->marker,
            .color = live->color,
            .size = live->size,
            .anchor_count = live->anchor_count,
            .point_count = live->point_count,
        };
        s->anchors = PUSH_ARRAY(ink->arena, App_InkAnchor, live->anchor_count);
        for (u32 i = 0; i < live->anchor_count; i++) {
            s->anchors[i] = (App_InkAnchor) {.kind = live->anchors[i].kind,
                                             .key = str8_copy(ink->arena, live->anchors[i].key)};
        }
        s->points = PUSH_ARRAY_NO_ZERO(ink->arena, App_InkPoint, live->point_count);
        memcpy(s->points, live->points, sizeof(App_InkPoint) * live->point_count);
        app_ink_write_add(app, s);
        app_ink_did(ink, APP_INK_DID_ADD, &s->id, 1);
    } else if (ink->erasing && ink->erased_now_count > 0) {
        app_ink_write_delete(app, ink->erased_now, ink->erased_now_count);
        app_ink_did(ink, APP_INK_DID_ERASE, ink->erased_now, ink->erased_now_count);
    }
    app_ink_cancel_live(ink);
    app_request_frame(app);
}

static void app_ink_begin(App *app, V2 p, bool right)
{
    App_Ink *ink = &app->ink;
    app_ink_cancel_live(ink);
    bool eraser = ink->tool == APP_INK_ERASER || right;
    if (eraser) {
        ink->erasing = true;
        ink->right_button = right;
        app_ink_erase_at(app, p);
        return;
    }
    bool marker = ink->tool == APP_INK_MARKER;
    ink->drawing = true;
    ink->live = (App_InkStroke) {
        .marker = marker,
        .color = marker ? ink->prefs.marker_color : ink->prefs.pencil_color,
        .size = marker ? ink->prefs.marker_size : ink->prefs.pencil_size,
    };
    ink->live_start = p;
    ink->live_last = p;
    app_ink_live_add(app, p);
    ink->live_settled = ink->live.point_count;
    ink->live_key[0] = UINT32_MAX;
    ink->live_key[1] = ink->live.point_count > 0 ? 0u : UINT32_MAX;
    if (ink->live.point_count > 0) {
        ink->live_raw = ink->live.points[0];
    }
    app_request_frame(app);
}

// O que a entrada das marcações fez com um evento de mouse (app_ink_mouse).
typedef enum : u8 {
    APP_INK_PASS,   // não é delas: segue para a UI
    APP_INK_TAKEN,  // é delas: a UI não vê
    APP_INK_REPLAY, // é delas, e o clique guardado vai para a UI (o aperto e este solto)
} App_InkMouse;

// Um evento de mouse do quadro. Com uma ferramenta, o botão apertado sobre a folha fica guardado:
// solto antes de andar APP_INK_DRAG_PX, é um clique, que vai para a UI como veio (a alternativa
// escolhida, o botão, o número da tira) — menos com a borracha (ou o botão direito com o lápis ou o
// marca-texto) sobre um traço, que o apaga; andando, vira o traço (o esquerdo) ou a borrachada (a
// borracha, ou o direito), a partir do ponto do aperto. Enquanto o botão está apertado, tudo é
// delas. Com APP_INK_REPLAY, `replay` recebe o aperto guardado e o solto.
static App_InkMouse app_ink_mouse(App *app, const InputEvent *event, InputEvent replay[2])
{
    App_Ink *ink = &app->ink;
    bool busy = ink->drawing || ink->erasing;
    switch (event->kind) {
    case INPUT_EVENT_MOUSE_DOWN: {
        if (busy || ink->pending) {
            return APP_INK_TAKEN; // o outro botão no meio do traço
        }
        bool right = event->button == MOUSE_BUTTON_RIGHT;
        if (ink->tool == APP_INK_NONE || ink->panel_open ||
            (event->button != MOUSE_BUTTON_LEFT && !right) ||
            (right && ink->tool == APP_INK_ERASER) || ui_modal_active(app->ui) ||
            !app_ink_over_canvas(app, event->position)) {
            return APP_INK_PASS;
        }
        ink->pending = true;
        ink->pending_down = *event;
        return APP_INK_TAKEN;
    }
    case INPUT_EVENT_MOUSE_MOVE:
        if (ink->pending) {
            V2 d = v2_sub(event->position, ink->pending_down.position);
            if (d.x * d.x + d.y * d.y < APP_INK_DRAG_PX * APP_INK_DRAG_PX) {
                return APP_INK_TAKEN;
            }
            ink->pending = false;
            app_ink_begin(app, ink->pending_down.position,
                          ink->pending_down.button == MOUSE_BUTTON_RIGHT);
            busy = true;
        }
        if (!busy) {
            return APP_INK_PASS;
        }
        if (ink->erasing) {
            app_ink_erase_at(app, event->position);
        } else {
            app_ink_live_point(app, event->position);
            app_request_frame(app);
        }
        return APP_INK_TAKEN;
    case INPUT_EVENT_MOUSE_UP: {
        if (ink->pending && event->button == ink->pending_down.button) {
            ink->pending = false;
            // O toque da borracha (ou do botão direito) apaga o traço sob ele; sem traço, e com o
            // lápis ou o marca-texto, é o clique de sempre.
            bool rub = ink->tool == APP_INK_ERASER || event->button == MOUSE_BUTTON_RIGHT;
            if (rub) {
                app_ink_begin(app, ink->pending_down.position, event->button == MOUSE_BUTTON_RIGHT);
                if (ink->erased_now_count > 0) {
                    app_ink_finish(app);
                    return APP_INK_TAKEN;
                }
                app_ink_cancel_live(ink);
            }
            replay[0] = ink->pending_down;
            replay[1] = *event;
            return APP_INK_REPLAY;
        }
        bool mine = busy && ((ink->right_button && event->button == MOUSE_BUTTON_RIGHT) ||
                             (!ink->right_button && event->button == MOUSE_BUTTON_LEFT));
        if (!mine) {
            return busy || ink->pending ? APP_INK_TAKEN : APP_INK_PASS;
        }
        if (ink->drawing) {
            app_ink_live_point(app, event->position);
        }
        app_ink_finish(app);
        return APP_INK_TAKEN;
    }
    case INPUT_EVENT_MOUSE_LEAVE:
    case INPUT_EVENT_FOCUS_GAINED: // o botão pode ter sido solto com o foco em outra janela
        ink->pending = false;
        if (busy) {
            app_ink_finish(app);
        }
        return APP_INK_PASS;
    default:
        return APP_INK_PASS;
    }
}

static void app_ink_set_tool(App *app, App_InkTool tool)
{
    App_Ink *ink = &app->ink;
    if (ink->drawing || ink->erasing) {
        app_ink_finish(app);
    }
    ink->pending = false; // o botão apertado antes da troca não vira traço da ferramenta nova
    ink->tool = ink->tool == tool ? APP_INK_NONE : tool;
    app_request_frame(app);
}

// As teclas das marcações nas telas de questões: G (o marca-texto), L (o lápis) e O (a borracha)
// escolhem (de novo, voltam ao mouse); Esc volta ao mouse antes de qualquer outra coisa; Ctrl+Z
// desfaz e Ctrl+Shift+Z (ou Ctrl+Y) refaz. true se a tecla foi delas.
static bool app_ink_key(App *app, const InputEvent *event)
{
    App_Ink *ink = &app->ink;
    if (!ink->was_active || event->kind != INPUT_EVENT_KEY_DOWN) {
        return false;
    }
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods == MOD_CTRL && event->key == KEY_Z) {
        app_ink_undo(app, false);
        return ink->undo_count > 0 || ink->redo_count > 0;
    }
    if ((mods == (MOD_CTRL | MOD_SHIFT) && event->key == KEY_Z) ||
        (mods == MOD_CTRL && event->key == KEY_Y)) {
        app_ink_undo(app, true);
        return true;
    }
    if (mods != 0 || event->repeat) {
        return false;
    }
    switch (event->key) {
    case KEY_ESCAPE:
        if (ink->panel_open) {
            return false; // o painel fecha pelo Esc dele
        }
        if (ink->tool == APP_INK_NONE) {
            return false;
        }
        app_ink_set_tool(app, ink->tool); // a mesma: volta ao mouse
        return true;
    case KEY_G:
        app_ink_set_tool(app, APP_INK_MARKER);
        return true;
    case KEY_L:
        app_ink_set_tool(app, APP_INK_PENCIL);
        return true;
    case KEY_O:
        app_ink_set_tool(app, APP_INK_ERASER);
        return true;
    default:
        return false;
    }
}
