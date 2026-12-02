// notas_lista.c — a lista da aba Notas (parte de notas.c; docs/design-visual.md, "Notas"), no sem
// molduras: as matérias com nota, cada uma com o ícone dela na cor dela, o nome, "N assuntos · M
// notas · R revisadas" e o andamento (a barra e a porcentagem), separadas por divisórias finas.
// Aberta, a matéria mostra os assuntos (a pasta, o nome inteiro e "3 notas"), e o assunto aberto,
// as notas: o ícone do documento, o título inteiro, "Tipo · ~7 min de leitura · Atualizada em
// 18/11", o selo "Revisada" e a estrela. As matérias começam recolhidas e os assuntos abertos; com
// a busca ou um filtro, tudo o que casa aparece aberto.
//
// A lista é uma tabela de linhas (App_NoteRow) montada no começo da construção, como a matéria de
// Materiais: os cliques e o teclado resolvem sobre ela, e o quadro já sai com o estado novo. Uma
// parada de Tab só para a lista; as setas andam entre as linhas, → abre (ou entra) e ← recolhe (ou
// sobe), e na nota → vai à estrela.

// ---- Aberto e recolhido (só durante a sessão) -------------------------------------------------

static App_NoteFold *notes_fold_find(const App *app, Str8 key)
{
    for (App_NoteFold *f = app->notes.folds; f != nullptr; f = f->next) {
        if (str8_equal(f->key, key)) {
            return f;
        }
    }
    return nullptr;
}

// A matéria começa recolhida e o assunto aberto (`fallback`).
static bool notes_fold_open(const App *app, Str8 key, bool fallback)
{
    const App_NoteFold *f = notes_fold_find(app, key);
    return f != nullptr ? f->open : fallback;
}

static void notes_fold_set(App *app, Str8 key, bool open)
{
    App_NoteFold *f = notes_fold_find(app, key);
    if (f == nullptr) {
        App_Notes *n = &app->notes;
        f = PUSH_STRUCT(n->keep_arena, App_NoteFold);
        *f = (App_NoteFold) {.next = n->folds, .key = str8_copy(n->keep_arena, key)};
        n->folds = f;
    }
    f->open = open;
}

// ---- Assuntos ----------------------------------------------------------------------------------

// O assunto da nota (o filho da matéria que contém o item principal): a chave e o nome; a nota da
// matéria inteira fica no "Geral", com a chave da própria matéria.
static Str8 notes_group_key(const Db_NoteSummary *note)
{
    if (str8_equal(note->topic, note->materia) || note->topic.len <= note->materia.len + 1u) {
        return note->materia;
    }
    u64 start = note->materia.len + 1u;
    u64 end = str8_find(note->topic, S8("/"), start);
    return str8_prefix(note->topic, MIN(end, note->topic.len));
}

static Str8 notes_group_name(const Db_NoteSummary *note)
{
    if (str8_equal(notes_group_key(note), note->materia)) {
        return S8("Geral");
    }
    u64 end = str8_find(note->topic_label, S8(" › "), 0);
    return str8_prefix(note->topic_label, MIN(end, note->topic_label.len));
}

// O caminho da nota abaixo do assunto ("Contratação direta › Dispensa"); vazio na nota do próprio
// assunto ou da matéria.
static Str8 notes_deep_path(const Db_NoteSummary *note)
{
    if (str8_equal(notes_group_key(note), note->materia)) {
        return (Str8) {0};
    }
    Str8 separator = S8(" › ");
    u64 cut = str8_find(note->topic_label, separator, 0);
    return cut < note->topic_label.len ? str8_skip(note->topic_label, cut + separator.len)
                                       : (Str8) {0};
}

// A nota foi revisada e a revisão é da versão de hoje (depois dela, a nota não mudou).
static bool notes_reviewed_current(const Db_NoteSummary *note)
{
    return note->review_count > 0 && note->reviewed_version >= note->version;
}

// Pesos dos campos da busca (app_search_score, o mesmo motor de Materiais): o título pesa mais que
// o caminho no edital e a matéria.
enum : u32 {
    NOTES_FIELD_TITLE,
    NOTES_FIELD_PATH,
    NOTES_FIELD_MATERIA,
    NOTES_FIELD_COUNT
};
static const u32 NOTES_FIELD_WEIGHTS[NOTES_FIELD_COUNT] = {4, 2, 1};

// A matéria de cada nota, as contas e a faixa de cada matéria e o índice das palavras da busca,
// uma vez por carga (o quadro só lê).
static void notes_index(App *app)
{
    App_Notes *n = &app->notes;
    u32 materias = app->cargo.materia_count;
    u32 count = n->list.note_count;
    n->materia_of = PUSH_ARRAY(n->arena, i32, count + 1u);
    n->match = PUSH_ARRAY(n->arena, u8, count + 1u);
    n->counts = PUSH_ARRAY(n->arena, App_NoteCount, materias + 1u);
    n->materia_first = PUSH_ARRAY(n->arena, u32, materias + 1u);
    n->materia_end = PUSH_ARRAY(n->arena, u32, materias + 1u);
    n->card_alive = PUSH_ARRAY(n->arena, bool, materias + 1u);
    n->key_hash = PUSH_ARRAY_NO_ZERO(n->arena, u64, count + 1u);
    n->title_lines = PUSH_ARRAY(n->arena, u8, count + 1u);
    n->group_lines = PUSH_ARRAY(n->arena, u8, count + 1u);
    n->group_count = PUSH_ARRAY(n->arena, u32, count + 1u);
    n->lines_width = 0.0f;
    for (u32 i = 0; i < count; i++) {
        n->key_hash[i] = hash_str8(n->list.notes[i].key, 0);
    }
    n->index = PUSH_STRUCT(n->arena, App_SearchIndex);
    app_search_index_begin(n->index, n->arena, count, NOTES_FIELD_WEIGHTS, NOTES_FIELD_COUNT);
    Str8 *last_group = PUSH_ARRAY(app->frame_arena, Str8, materias + 1u);
    for (u32 i = 0; i < count; i++) {
        const Db_NoteSummary *note = &n->list.notes[i];
        i32 m = app_materia_of(app, note->materia);
        n->materia_of[i] = m;
        app_search_index_add(n->index, i, NOTES_FIELD_TITLE, note->title);
        app_search_index_add(n->index, i, NOTES_FIELD_PATH, note->topic_label);
        if (m < 0) {
            continue;
        }
        app_search_index_add(n->index, i, NOTES_FIELD_MATERIA, app->materias[m].item->name);
        if (n->counts[m].total == 0) {
            n->materia_first[m] = i;
        }
        n->materia_end[m] = i + 1u;
        App_NoteCount *c = &n->counts[m];
        c->total++;
        c->reviewed += notes_reviewed_current(note) ? 1u : 0u;
        Str8 key = notes_group_key(note);
        if (last_group[m].len == 0 || !str8_equal(key, last_group[m])) {
            c->groups++;
            last_group[m] = key;
        }
    }
    app_search_index_end(n->index);
}

// ---- A tabela de linhas, os cliques e o teclado ------------------------------------------------

// O que o filtro de estado deixa passar (App_Notes.state, na ordem do combo).
typedef enum : u8 {
    NOTES_STATE_ALL,
    NOTES_STATE_FAVORITE,
    NOTES_STATE_TO_REVIEW, // nunca revisada, ou mudou depois da revisão
    NOTES_STATE_REVIEWED,  // revisada na versão atual
    NOTES_STATE_COUNT,
} Notes_State;

static Notes_State notes_state(const App *app)
{
    const App_Notes *n = &app->notes;
    return n->state_ready && n->state.selected >= 0 && n->state.selected < NOTES_STATE_COUNT
               ? (Notes_State) n->state.selected
               : NOTES_STATE_ALL;
}

static bool notes_state_passes(const Db_NoteSummary *note, Notes_State state)
{
    switch (state) {
    case NOTES_STATE_FAVORITE:
        return note->favorite_at.len > 0;
    case NOTES_STATE_TO_REVIEW:
        return !notes_reviewed_current(note);
    case NOTES_STATE_REVIEWED:
        return notes_reviewed_current(note);
    default:
        return true;
    }
}

// Recalcula o que casa com a busca `query` (palavras sem caixa nem acento, em qualquer ordem, no
// título, no caminho do edital e na matéria), se ela mudou desde a última conta: pelo índice das
// palavras da carga (notes_index), sem dobrar os textos a cada tecla.
static void notes_match_prepare(App *app, Str8 query)
{
    App_Notes *n = &app->notes;
    if (query.len == 0 || n->match == nullptr || n->index == nullptr ||
        (n->match_valid && n->match_query_len == query.len &&
         memcmp(n->match_query, query.data, query.len) == 0)) {
        return;
    }
    App_SearchQuery parsed = app_search_parse(query);
    u32 count = n->list.note_count;
    u32 *scores = PUSH_ARRAY_NO_ZERO(app->frame_arena, u32, count + 1u);
    u32 *best = PUSH_ARRAY_NO_ZERO(app->frame_arena, u32, count + 1u);
    (void) app_search_index_score(n->index, &parsed, scores, best);
    for (u32 i = 0; i < count; i++) {
        n->match[i] = scores[i] > 0;
    }
    n->match_valid = query.len <= sizeof(n->match_query);
    if (n->match_valid) {
        memcpy(n->match_query, query.data, query.len);
        n->match_query_len = (u32) query.len;
    }
}

// A nota `i` da lista passa no filtro "Notas sobre" (sem o filtro, todas).
static bool notes_about_passes(const App *app, u32 i)
{
    const App_Notes *n = &app->notes;
    if (n->about_item.len == 0) {
        return true;
    }
    for (u32 k = 0; k < n->about_count; k++) {
        if (n->about_hashes[k] == n->key_hash[i]) {
            return true;
        }
    }
    return false;
}

// A matéria escolhida no filtro (índice em App.materias); -1 = todas.
static i32 notes_filter(const App *app)
{
    const App_Notes *n = &app->notes;
    return n->filter_ready && n->filter.selected > 0 ? n->filter.selected - 1 : -1;
}

// A busca, um filtro (matéria ou estado) ou o recorte "Notas sobre": tudo o que casa aparece
// aberto, na tabela, no desenho e no teclado (App_Notes.forced).
static bool notes_forced(const App *app, Str8 query)
{
    return query.len > 0 || notes_filter(app) >= 0 || notes_state(app) != NOTES_STATE_ALL ||
           app->notes.about_item.len > 0;
}

// Monta a tabela deste quadro: o cabeçalho de cada matéria com notas que casam (com a busca e o
// filtro), os assuntos e as notas deles, na ordem da lista do banco (a do edital); só o que está
// à vista (a matéria e o assunto abertos) entra nas setas. Devolve quantas notas casam.
static u32 notes_rows_build(App *app, Str8 query)
{
    App_Notes *n = &app->notes;
    arena_clear(n->rows_arena);
    n->row_count = 0;
    n->rows = nullptr;
    if (!app->has_cargo || n->materia_first == nullptr) {
        return 0;
    }
    i32 filter = notes_filter(app);
    Notes_State state = notes_state(app);
    bool forced = notes_forced(app, query); // abre
    n->forced = forced;
    notes_match_prepare(app, query);
    // Só as linhas que podem aparecer: o cabeçalho de cada matéria e, das abertas (ou fechando: o
    // corpo foi construído no quadro anterior), os assuntos e as notas. A matéria recolhida e
    // parada não percorre as notas dela.
    u32 materias = app->cargo.materia_count;
    bool *inside = PUSH_ARRAY_NO_ZERO(app->frame_arena, bool, materias + 1u);
    u32 capacity = materias + 1u;
    for (u32 m = 0; m < materias; m++) {
        inside[m] =
            forced || n->card_alive[m] || notes_fold_open(app, app->materias[m].item->key, false);
        capacity += inside[m] ? 2u * (n->materia_end[m] - n->materia_first[m]) : 0u;
    }
    n->rows = PUSH_ARRAY_NO_ZERO(n->rows_arena, App_NoteRow, capacity);
    UI_Id row_base = ui_id(app->ui, S8("nota"));
    UI_Id star_base = ui_id(app->ui, S8("nota-estrela"));
    u32 shown = 0;
    for (u32 m = 0; m < materias; m++) {
        if (filter >= 0 && (i32) m != filter) {
            continue;
        }
        u32 head = n->row_count;
        Str8 materia_key = app->materias[m].item->key;
        n->rows[n->row_count++] = (App_NoteRow) {
            .ids = {ui_id_index(app->ui, S8("materia"), hash_str8(materia_key, 0))},
            .kind = APP_NOTE_ROW_MATERIA,
            .materia = (i32) m,
            .note = -1,
            .navigable = true,
        };
        if (!inside[m]) {
            // Recolhida, sem busca nem filtro: as notas dela são todas (as contas da carga).
            u32 total = n->counts[m].total;
            n->row_count = total > 0 ? n->row_count : head;
            shown += total;
            continue;
        }
        bool open = forced || notes_fold_open(app, materia_key, false);
        Str8 group = {0};
        bool group_open = false;
        u32 matched = 0;
        for (u32 i = n->materia_first[m]; i < n->materia_end[m]; i++) {
            const Db_NoteSummary *note = &n->list.notes[i];
            if (n->materia_of[i] != (i32) m || !notes_state_passes(note, state) ||
                (query.len > 0 && !n->match[i]) || !notes_about_passes(app, i)) {
                continue;
            }
            matched++;
            // As linhas de dentro entram mesmo recolhidas (fora das setas): o recolher anima.
            Str8 key = notes_group_key(note);
            if (group.len == 0 || !str8_equal(key, group)) {
                group = str8_copy(n->rows_arena, key);
                group_open = forced || notes_fold_open(app, group, true);
                n->rows[n->row_count++] = (App_NoteRow) {
                    .ids = {ui_id_index(app->ui, S8("assunto"), hash_str8(group, 0))},
                    .kind = APP_NOTE_ROW_GROUP,
                    .materia = (i32) m,
                    .note = -1,
                    .group = group,
                    .navigable = open,
                };
            }
            n->rows[n->row_count++] = (App_NoteRow) {
                // A linha e a estrela: "nota" e "nota-estrela" com o hash da chave (o da carga).
                .ids = {ui_id_with(row_base, n->key_hash[i]),
                        ui_id_with(star_base, n->key_hash[i])},
                .kind = APP_NOTE_ROW_NOTE,
                .materia = (i32) m,
                .note = (i32) i,
                .group = group,
                .navigable = open && group_open,
            };
        }
        if (matched == 0) {
            n->row_count = head; // matéria sem nota (ou sem nenhuma que case): fora da lista
        }
        shown += matched;
    }
    return shown;
}

// A linha da tabela com o id `id` (em qualquer parte); -1 se não está. `part` recebe a parte.
static i32 notes_row_find(const App *app, UI_Id id, App_NotePart *part)
{
    for (u32 r = 0; id != 0 && r < app->notes.row_count; r++) {
        for (u32 p = 0; p < APP_NOTE_PART_COUNT; p++) {
            if (app->notes.rows[r].ids[p] == id) {
                if (part != nullptr) {
                    *part = (App_NotePart) p;
                }
                return (i32) r;
            }
        }
    }
    return -1;
}

// Leva o foco à parte `part` da linha `row` (a linha, nos cabeçalhos) e a lembra como a parada do
// Tab.
static void notes_focus(App *app, u32 row, App_NotePart part, bool visible)
{
    const App_NoteRow *r = &app->notes.rows[row];
    UI_Id id = r->ids[part] != 0 ? r->ids[part] : r->ids[APP_NOTE_PART_ROW];
    app->notes.stop = id;
    ui_focus_set(app->ui, id, visible);
}

// A linha navegável antes (dir < 0) ou depois de `row`; -1 se não há.
static i32 notes_row_step(const App *app, i32 row, i32 dir)
{
    for (i32 r = row + dir; r >= 0 && r < (i32) app->notes.row_count; r += dir) {
        if (app->notes.rows[r].navigable) {
            return r;
        }
    }
    return -1;
}

// A chave que o cabeçalho `row` abre e recolhe, e se ele está aberto agora.
static Str8 notes_fold_key(const App *app, const App_NoteRow *row, bool *open)
{
    if (row->kind == APP_NOTE_ROW_MATERIA) {
        Str8 key = app->materias[row->materia].item->key;
        *open = app->notes.forced || notes_fold_open(app, key, false);
        return key;
    }
    *open = app->notes.forced || notes_fold_open(app, row->group, true);
    return row->group;
}

// ---- Alturas medidas ---------------------------------------------------------------------------

// A linha da nota: o ícone do documento sem moldura um degrau (20 dp) para dentro do nome do
// assunto, o título inteiro em até três linhas de 22 dp e o apoio embaixo; o selo e a estrela na
// ponta, no meio do bloco. Quando sobrariam menos de 240 dp ao título, o selo desce para uma faixa
// própria embaixo do apoio (e a estrela também, se nem só ela cabia).
#define NOTES_TITLE_X   92.0f
#define NOTES_LINE      22.0f // a linha de um título de 16 (o da nota e o nome do assunto)
#define NOTES_STAR_ROOM (8.0f + NOTES_CONTROL + 16.0f)
#define NOTES_TEXT_MIN  240.0f
#define NOTES_BAND      28.0f // a faixa do selo e da estrela descidos
#define NOTES_GROUP_X   72.0f // o nome do assunto (depois da seta e da pasta)

static const Str8 NOTES_SEALS[2] = {APP_STR8_INIT("Revisada"),
                                    APP_STR8_INIT("Mudou desde a revisão")};

// As medidas guardadas valem na largura `width` e na escala de agora; fora delas, zeram (e os
// selos são medidos de novo).
static void notes_lines_check(App *app, f32 width)
{
    App_Notes *n = &app->notes;
    f32 px = width * app->scale;
    if (n->lines_width == px && n->lines_scale == app->scale) {
        return;
    }
    u32 count = n->list.note_count;
    memset(n->title_lines, 0, count);
    memset(n->group_count, 0, count * sizeof(u32));
    n->lines_width = px;
    n->lines_scale = app->scale;
    for (u32 k = 0; k < 2u; k++) {
        n->seal_w[k] =
            12.0f + 12.0f + 6.0f + app_measure(&app->text.button_small, NOTES_SEALS[k]) + 12.0f;
    }
}

typedef struct Notes_RowGeom {
    u32 lines;      // do título, 1 a 3
    f32 title_w;    // a largura do título e do apoio
    i32 seal;       // -1 sem selo; 0 revisada (na versão atual); 1 mudou desde a revisão
    bool seal_down; // o selo vai para a faixa embaixo do apoio
    bool star_down; // a estrela também
    f32 block; // a altura do título e do apoio (o meio dela é o do ícone, do selo e da estrela)
    f32 height;
} Notes_RowGeom;

// A geometria da nota `note` (em list.notes) numa linha de `width` dp.
static Notes_RowGeom notes_row_geom(App *app, u32 note, f32 width)
{
    App_Notes *n = &app->notes;
    notes_lines_check(app, width);
    const Db_NoteSummary *s = &n->list.notes[note];
    Notes_RowGeom g = {.seal = s->review_count == 0 ? -1 : notes_reviewed_current(s) ? 0 : 1};
    f32 right = width - NOTES_STAR_ROOM; // a borda do título com a estrela na linha
    f32 seal_room = g.seal >= 0 ? n->seal_w[g.seal] + 20.0f : 0.0f;
    g.star_down = right - NOTES_TITLE_X < NOTES_TEXT_MIN;
    g.seal_down = g.star_down || right - seal_room - NOTES_TITLE_X < NOTES_TEXT_MIN;
    f32 limit = g.star_down ? width - 16.0f : g.seal_down ? right : right - seal_room;
    g.title_w = MAX(1.0f, limit - NOTES_TITLE_X);
    if (n->title_lines[note] == 0) {
        n->title_lines[note] = (u8) app_wrap_count(&app->text.row_title, s->title, g.title_w, 3u);
    }
    g.lines = n->title_lines[note];
    g.block = NOTES_ROW + NOTES_LINE * (f32) (g.lines - 1u);
    bool band = g.star_down || (g.seal >= 0 && g.seal_down);
    g.height = g.block + (band ? NOTES_BAND + 8.0f : 0.0f);
    return g;
}

// A largura do nome de um assunto com a contagem `count_w` reservada à direita.
static f32 notes_group_name_w(f32 width, f32 count_w)
{
    return MAX(1.0f, width - 44.0f - count_w - NOTES_GROUP_X);
}

// As linhas (1 a 3) do nome do assunto de `count` notas que começa na nota `note`.
static u32 notes_group_lines(App *app, u32 note, u32 count, f32 width)
{
    App_Notes *n = &app->notes;
    notes_lines_check(app, width);
    if (n->group_count[note] != count) {
        Str8 count_text = app_format_count(app->frame_arena, count, "nota", "notas");
        f32 name_w = notes_group_name_w(width, app_measure(&app->text.row_meta, count_text));
        n->group_lines[note] = (u8) app_wrap_count(
            &app->text.group_name, notes_group_name(&n->list.notes[note]), name_w, 3u);
        n->group_count[note] = count;
    }
    return n->group_lines[note];
}

static f32 notes_group_height(u32 lines) { return NOTES_GROUP_H + NOTES_LINE * (f32) (lines - 1u); }

// O corpo aberto de um assunto (as linhas [row, end) da tabela): as notas e o respiro de cima e de
// baixo.
static f32 notes_group_body(App *app, u32 row, u32 end, f32 width)
{
    f32 height = 4.0f + 8.0f;
    for (u32 r = row + 1u; r < end; r++) {
        height += notes_row_geom(app, (u32) app->notes.rows[r].note, width).height;
    }
    return height;
}

// Altura aberta (dp) do que fica sob o cabeçalho `row`, na largura `width` das linhas: na matéria,
// os assuntos e as notas dos abertos (com o respiro do cartão); no assunto, as notas. Serve à
// rolagem e ao ritmo.
static f32 notes_body_full(App *app, u32 row, f32 width)
{
    const App_Notes *n = &app->notes;
    App_NoteRowKind kind = n->rows[row].kind;
    if (kind == APP_NOTE_ROW_GROUP) {
        u32 end = row + 1u;
        while (end < n->row_count && n->rows[end].kind == APP_NOTE_ROW_NOTE) {
            end++;
        }
        return notes_group_body(app, row, end, width);
    }
    f32 height = 22.0f;
    for (u32 r = row + 1u; r < n->row_count && n->rows[r].kind == APP_NOTE_ROW_GROUP;) {
        u32 end = r + 1u;
        while (end < n->row_count && n->rows[end].kind == APP_NOTE_ROW_NOTE) {
            end++;
        }
        if (end > r + 1u) {
            height += notes_group_height(
                          notes_group_lines(app, (u32) n->rows[r + 1u].note, end - r - 1u, width)) +
                      1.0f;
            if (n->forced || notes_fold_open(app, n->rows[r].group, true)) {
                height += notes_group_body(app, r, end, width);
            }
        }
        r = end;
    }
    return height;
}

// Abre ou recolhe o cabeçalho `row`; ao abrir, a página rola junto o mínimo para o que abre caber.
static void notes_toggle(App *app, u32 row, bool open)
{
    bool now = false;
    Str8 key = notes_fold_key(app, &app->notes.rows[row], &now);
    notes_fold_set(app, key, open);
    if (open && !now) {
        app_scroll_reveal(app, app->notes.rows[row].ids[APP_NOTE_PART_ROW],
                          notes_body_full(app, row, app->notes.row_width));
    }
}

// Abre a leitura da nota `index` (em list.notes) no quadro seguinte.
static void notes_open(App *app, i32 index)
{
    app->next.note = notes_slot(app, app->notes.list.notes[index].key);
    app->next_enter = APP_ENTER_OPEN;
    app->forward_materia = -1;
}

// O que o teclado ou o mouse pediu numa parte de uma linha: o cabeçalho abre ou recolhe; a nota
// abre a leitura; a estrela favorita.
static void notes_activate(App *app, u32 row, App_NotePart part)
{
    const App_NoteRow *r = &app->notes.rows[row];
    if (r->kind != APP_NOTE_ROW_NOTE) {
        bool open = false;
        (void) notes_fold_key(app, r, &open);
        notes_toggle(app, row, !open);
        return;
    }
    const Db_NoteSummary *note = &app->notes.list.notes[r->note];
    if (part == APP_NOTE_PART_STAR) {
        notes_set_favorite(app, note->key, note->favorite_at.len == 0);
    } else {
        notes_open(app, r->note);
    }
}

// Os cliques do quadro (e Enter/Espaço que a UI transformou em clique), sobre a tabela.
static void notes_handle_clicks(App *app)
{
    for (u32 r = 0; r < app->notes.row_count; r++) {
        if (!app->notes.rows[r].navigable) {
            continue; // recolhendo
        }
        for (u32 p = APP_NOTE_PART_COUNT; p-- > 0;) {
            UI_Id id = app->notes.rows[r].ids[p];
            UI_Signal signal = ui_signal(app->ui, id);
            if (id != 0 && signal.clicked) {
                notes_focus(app, r, (App_NotePart) p, signal.focus_visible);
                notes_activate(app, r, (App_NotePart) p);
                return;
            }
        }
    }
}

// O cabeçalho acima da linha `row` (o assunto de uma nota, a matéria de um assunto); -1 se não há.
static i32 notes_row_parent(const App *app, u32 row)
{
    App_NoteRowKind want =
        app->notes.rows[row].kind == APP_NOTE_ROW_NOTE ? APP_NOTE_ROW_GROUP : APP_NOTE_ROW_MATERIA;
    for (u32 r = row; r-- > 0;) {
        if (app->notes.rows[r].kind == want) {
            return (i32) r;
        }
    }
    return -1;
}

// As teclas da aba (antes da UI), na lista, com o foco numa linha ou na estrela dela. Devolve true
// se usou.
static bool notas_handle_key(App *app, const InputEvent *event)
{
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods != 0 || app->state.note >= 0 || app->preview != nullptr) {
        return false;
    }
    App_NotePart part = APP_NOTE_PART_ROW;
    i32 current = notes_row_find(app, ui_focus_id(app->ui), &part);
    if (current < 0 || !app->notes.rows[current].navigable) {
        return false;
    }
    const App_NoteRow *row = &app->notes.rows[current];
    bool header = row->kind != APP_NOTE_ROW_NOTE;
    switch (event->key) {
    case KEY_UP:
    case KEY_DOWN: {
        i32 next = notes_row_step(app, current, event->key == KEY_UP ? -1 : 1);
        if (next >= 0) {
            notes_focus(app, (u32) next, part, true);
        }
        return true;
    }
    case KEY_HOME:
    case KEY_END: {
        i32 edge = event->key == KEY_HOME ? notes_row_step(app, -1, 1)
                                          : notes_row_step(app, (i32) app->notes.row_count, -1);
        if (edge >= 0) {
            notes_focus(app, (u32) edge, part, true);
        }
        return true;
    }
    case KEY_RIGHT:
        if (header) {
            bool open = false;
            (void) notes_fold_key(app, row, &open);
            i32 next = notes_row_step(app, current, 1);
            if (!open) {
                notes_toggle(app, (u32) current, true);
            } else if (next >= 0 && app->notes.rows[next].kind > row->kind) {
                notes_focus(app, (u32) next, APP_NOTE_PART_ROW, true);
            }
        } else if (part == APP_NOTE_PART_ROW) {
            notes_focus(app, (u32) current, APP_NOTE_PART_STAR, true);
        }
        return true;
    case KEY_LEFT:
        if (part == APP_NOTE_PART_STAR) {
            notes_focus(app, (u32) current, APP_NOTE_PART_ROW, true);
            return true;
        }
        if (header) {
            bool open = false;
            Str8 key = notes_fold_key(app, row, &open);
            // Aberto à força (a busca, um filtro): ← sobe ao pai, sem mexer no que está à vista.
            if (open && !app->notes.forced) {
                notes_fold_set(app, key, false);
                return true;
            }
        }
        if (row->kind != APP_NOTE_ROW_MATERIA) {
            i32 parent = notes_row_parent(app, (u32) current);
            if (parent >= 0) {
                notes_focus(app, (u32) parent, APP_NOTE_PART_ROW, true);
            }
        }
        return true;
    default:
        return false;
    }
}

// ---- Construção --------------------------------------------------------------------------------

typedef struct Notes_Build {
    App *app;
    Notes_Styles st;
    f32 width; // a coluna da lista (os cartões); dentro de um cartão aberto, a do corpo
    UI_Id stop;
    App_CardGeometry geometry; // o cabeçalho dos cartões
    bool forced;               // busca ou filtro: tudo o que casa aparece aberto
    bool revealing;            // o cartão em volta está se revelando (abrindo ou fechando)
    Str8 query;
    const App_SearchQuery *parsed; // a busca, para o realce (vazia sem busca)
} Notes_Build;

// "Resumo de revisão · ~7 min de leitura · Atualizada em 18/11" (cada parte só se existe).
static Str8 notes_row_meta(App *app, const Db_NoteSummary *note, u32 words)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    str8_list_push(arena, &parts, notes_type_name(app, note->type));
    if (words > 0) {
        Str8 minutes = app_format_minutes(arena, notes_minutes(words));
        str8_list_push(
            arena, &parts,
            str8_fmt(arena, "~%.*s de leitura", (int) minutes.len, (const char *) minutes.data));
    }
    Str8 when = notes_when(app, note->changed_at);
    if (when.len > 0) {
        bool today = str8_equal(when, S8("hoje"));
        str8_list_push(arena, &parts,
                       str8_fmt(arena, "Atualizada %s%.*s", today ? "" : "em ", (int) when.len,
                                (const char *) when.data));
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// Uma nota: o ícone do documento, o título inteiro (com o que casou com a busca realçado), a linha
// de apoio, o selo "Revisada" (ou "Mudou desde a revisão") e a estrela; o véu no hover. Clicar
// abre a leitura. A geometria é a de notes_row_geom (a mesma da lista virtual e das aberturas).
static void notes_row(Notes_Build *b, const App_NoteRow *row, bool first)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_NoteSummary *note = &app->notes.list.notes[row->note];
    UI_Id id = row->ids[APP_NOTE_PART_ROW];
    UI_Id star_id = row->ids[APP_NOTE_PART_STAR];
    UI_Signal signal = ui_signal(ui, id);
    UI_Signal star = ui_signal(ui, star_id);
    bool hover = signal.hovered || star.hovered;
    bool favorite = note->favorite_at.len > 0;
    Notes_RowGeom g = notes_row_geom(app, (u32) row->note, b->width);
    constexpr f32 X = NOTES_NOTE_X; // o véu e o foco, recuados sob a pasta do assunto
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(g.height),
        .focus_ring = {.inside = true, .inset = {X - 8.0f, 1.0f, 0.0f, 1.0f}, .radius = 8.0f},
    };
    u32 flags = UI_NODE_CLICKABLE | (b->stop == id ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, id, flags, &box)
    {
        // O título é o nome (ele é desenhado à parte: sem isso, o nome era o selo, e a nota ainda
        // sem revisão ficava sem nome); o selo e o resto viram a descrição.
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = note->title});
        if (!first) {
            app_rect(app, NOTES_TITLE_X, 0.0f, b->width - NOTES_TITLE_X, 1.0f, theme->hairline,
                     0.0f);
        }
        app_rect(app, X - 8.0f, 2.0f, b->width - X + 8.0f, g.height - 4.0f,
                 app_row_veil(
                     app, id,
                     (UI_Signal) {.hovered = hover, .pressed = signal.pressed && signal.hovered}),
                 APP_ROW_RADIUS);
        f32 mid = g.block * 0.5f;
        f32 band = g.block - 4.0f + NOTES_BAND * 0.5f; // o meio da faixa de baixo
        app_icon(app, app->icons[APP_ICON_FILE_LINES], 15.0f, theme->text_muted,
                 NOTES_TITLE_X - 20.0f, mid);
        // A estrela na ponta (sempre à vista; amarela na favorita) e o selo antes dela.
        f32 star_x = b->width - 8.0f - NOTES_CONTROL;
        notes_star(app, star_id, star_x, (g.star_down ? band : mid) - NOTES_CONTROL * 0.5f,
                   favorite, true, b->stop == star_id);
        if (g.seal >= 0) {
            bool current = g.seal == 0;
            Color color = current ? app_done_colors(theme).seal_text : theme->warn;
            UI_TextStyle style = app->text.button_small;
            style.color = color;
            f32 pill_w = app->notes.seal_w[g.seal];
            // Descido, o selo começa no título (a revisada, sem pílula, pelo ícone).
            f32 px =
                g.seal_down ? NOTES_TITLE_X - (current ? 12.0f : 0.0f) : star_x - 16.0f - pill_w;
            f32 cy = g.seal_down ? band : mid;
            // A revisada sem pílula (o feito discreto); a que mudou, na pílula âmbar.
            app_outline_rect(app, px, cy - 14.0f, pill_w, 28.0f,
                             current ? 0 : app_alpha(theme->warn, 0.10f),
                             current ? 0 : app_alpha(theme->warn, 0.35f), 8.0f);
            app_icon(app, app->icons[current ? APP_ICON_CHECK : APP_ICON_ROTATE], 11.0f, color,
                     px + 12.0f + 6.0f, cy);
            app_text_fit(app, NOTES_SEALS[g.seal], &style, px + 12.0f + 12.0f + 6.0f,
                         app_baseline_center(app, cy - 14.0f, 28.0f, &style));
        }
        f32 base = 30.0f;
        app_search_hl_lines(app, note->title, &app->text.row_title, NOTES_LINE, g.lines,
                            NOTES_TITLE_X, base, g.title_w, b->parsed);
        f32 meta_base = base + NOTES_LINE * (f32) (g.lines - 1u) + 19.0f;
        // A busca que casou só no caminho abaixo do assunto (que a linha não mostra): o apoio vira
        // esse caminho, com o realce (a nota aparecia sem dizer por quê).
        Str8 deep = notes_deep_path(note);
        if (b->parsed->count > 0 && deep.len > 0 &&
            app_search_ranges(b->parsed, note->title).count == 0 &&
            app_search_ranges(b->parsed, deep).count > 0) {
            app_search_hl_text(app, deep, &app->text.row_meta, NOTES_TITLE_X, meta_base, g.title_w,
                               b->parsed);
        } else {
            u32 words = app->notes.words != nullptr ? app->notes.words[row->note] : 0;
            app_text_box(app, notes_row_meta(app, note, words), &app->text.row_meta, NOTES_TITLE_X,
                         meta_base, g.title_w, UI_ALIGN_START);
        }
    }
}

// Um assunto dentro do cartão aberto, as linhas [row, end) da tabela: o cabeçalho (a seta, a
// pasta, o nome inteiro (até três linhas, medidas) e "3 notas"; aberto, um degrau mais claro) e,
// embaixo, as notas, reveladas de cima para baixo como os assuntos do Edital.
static void notes_group(Notes_Build *b, u32 row, u32 end)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_Notes *n = &app->notes;
    const App_NoteRow *head = &n->rows[row];
    u32 count = end - row - 1u;
    const Db_NoteSummary *first = count > 0 ? &n->list.notes[n->rows[row + 1u].note] : nullptr;
    UI_Id id = head->ids[APP_NOTE_PART_ROW];
    UI_Signal signal = ui_signal(ui, id);
    bool open = b->forced || notes_fold_open(app, head->group, true);
    f32 lifted =
        ui_anim_f32(ui, id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    // As alturas das notas (notes_row_geom) servem à lista virtual e ao ritmo da abertura.
    f32 *heights = PUSH_ARRAY_NO_ZERO(app->frame_arena, f32, count + 1u);
    f32 notes_h = 0.0f;
    for (u32 k = 0; k < count; k++) {
        heights[k] = notes_row_geom(app, (u32) n->rows[row + 1u + k].note, b->width).height;
        notes_h += heights[k];
    }
    App_CardReveal reveal = app_card_reveal(app, id, open, notes_h + 4.0f + 8.0f);
    u32 lines = first != nullptr
                    ? notes_group_lines(app, (u32) n->rows[row + 1u].note, count, b->width)
                    : 1u;
    f32 H = notes_group_height(lines);
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(H),
        .background = app_row_veil(app, id, signal),
        .radius = ui_corners_all(8.0f),
        .focus_ring = {.inside = true, .inset = {4.0f, 2.0f, 4.0f, 2.0f}, .radius = 8.0f},
    };
    u32 flags = UI_NODE_CLICKABLE | (b->stop == id ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, id, flags, &box)
    {
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                .states = open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED});
        app_group_lift(app, b->width, H, lifted);
        f32 mid = H * 0.5f;
        Color chevron = ui_anim_color(ui, id, APP_PROP_ICON,
                                      signal.hovered || open ? theme->text : theme->text_muted,
                                      app_hover_motion(signal.hovered));
        app_icon(app, app->icons[open ? APP_ICON_CHEVRON_DOWN : APP_ICON_CHEVRON_RIGHT], 12.0f,
                 chevron, 24.0f, mid);
        app_icon(app, app->icons[APP_ICON_FOLDER], 15.0f, theme->text_muted, 52.0f, mid);
        UI_TextStyle name = app->text.group_name;
        Str8 count_text = app_format_count(app->frame_arena, count, "nota", "notas");
        f32 count_w = app_measure(&app->text.row_meta, count_text);
        app_text_fit(app, count_text, &app->text.row_meta, b->width - 20.0f - count_w,
                     app_baseline_center(app, 0.0f, H, &app->text.row_meta));
        // O nome inteiro em até três linhas: a primeira onde ficava a única, e as outras abaixo (a
        // seta, a pasta e a contagem no meio da altura medida).
        f32 base = app_baseline_center(app, 0.0f, NOTES_GROUP_H, &name);
        app_search_hl_lines(app, first != nullptr ? notes_group_name(first) : (Str8) {0}, &name,
                            NOTES_LINE, lines, NOTES_GROUP_X, base,
                            notes_group_name_w(b->width, count_w), b->parsed);
    }
    if (open || reveal.reveal > 0.0f) {
        UI_Style body = {
            .width = ui_grow(1.0f),
            .height = ui_reveal(reveal.reveal),
            .direction = UI_DIRECTION_COLUMN,
            .padding = {.top = 4.0f, .bottom = 8.0f},
            .fade = 1.0f - reveal.content,
        };
        UI_NODE(ui, 0, 0, &body)
        {
            // As notas numa lista virtual (ui.h, "Listas longas"): só as que aparecem viram nós; a
            // linha com o foco e a parada do Tab ficam construídas onde estiverem.
            UI_Id focus = ui_focus_id(ui);
            UI_List list = ui_list_begin(
                ui, ui_id_index(ui, S8("notas"), id),
                // Nascendo num corpo que se revela (o assunto ou o cartão abrindo: recortado em
                // zero no primeiro quadro), só o primeiro item; o quadro seguinte sabe onde ela
                // está (a busca abre todos os cartões e dezenas de listas nascem juntas).
                &(UI_ListParams) {.scroll = app->content_id,
                                  .heights = heights,
                                  .count = count,
                                  .first_frame =
                                      b->revealing || reveal.reveal < 1.0f ? heights[0] : 0.0f},
                &(UI_Style) {.width = ui_grow(1.0f), .direction = UI_DIRECTION_COLUMN});
            for (u32 k = 0; k < count; k++) {
                const App_NoteRow *note = &n->rows[row + 1u + k];
                bool held = false;
                for (u32 p = 0; p < APP_NOTE_PART_COUNT; p++) {
                    held = held || note->ids[p] == focus || note->ids[p] == b->stop;
                }
                if (ui_list_item(ui, &list, k, held)) {
                    notes_row(b, note, k == 0);
                }
            }
            ui_list_end(ui);
        }
    }
}

// O cartão de uma matéria (app_card_style), as linhas [row, end) da tabela: o cabeçalho (o ícone
// dela na cor dela, o nome, "3 assuntos · 6 notas · 5 revisadas", a barra e "83%") e, aberta,
// os assuntos separados pela divisória fina, revelados de cima para baixo.
static void notes_card(Notes_Build *b, u32 row, u32 end)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_Notes *n = &app->notes;
    const App_NoteRow *head = &n->rows[row];
    const App_Materia *materia = &app->materias[head->materia];
    bool compact = app->layout.compact;
    f32 width = b->width;
    bool open = b->forced || notes_fold_open(app, materia->item->key, false);
    UI_Id id = head->ids[APP_NOTE_PART_ROW];
    UI_Id card_id = ui_id_index(ui, S8("cartao"), hash_str8(materia->item->key, 0));
    f32 opened =
        ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    App_NoteCount c = app->notes.counts[head->materia];
    Arena *arena = app->frame_arena;
    // "2 assuntos · 6 notas · 3 revisadas" e a porcentagem, como os cartões do Edital e de
    // Materiais (o número, a fração e a porcentagem vinham juntos à direita).
    Str8List meta = {0};
    str8_list_push(arena, &meta, app_format_count(arena, c.groups, "assunto", "assuntos"));
    str8_list_push(arena, &meta, app_format_count(arena, c.total, "nota", "notas"));
    if (c.reviewed > 0) {
        str8_list_push(arena, &meta, app_format_count(arena, c.reviewed, "revisada", "revisadas"));
    }
    u32 percent = app_percent(c.reviewed, c.total);
    UI_Style card = app_card_style(app, width, opened);
    UI_NODE(ui, card_id, 0, &card)
    {
        (void) app_card_head(
            app,
            &(App_CardHead) {
                .id = id,
                .focusable = b->stop == id,
                .icon = materia->icon,
                .tint = theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT],
                .name = materia->item->name,
                .meta = str8_list_join(arena, &meta, S8(" · ")),
                .fraction = app_fraction(c.reviewed, c.total),
                .value = str8_fmt(arena, "%u%%", percent),
                .value_style = app_percent_style(app, &app->text.card_percent, percent),
                .open = open,
            },
            &b->geometry, width); // o clique já foi resolvido na tabela (notes_handle_clicks)
        f32 left = compact ? 8.0f : 24.0f;
        f32 right = compact ? 8.0f : 16.0f;
        f32 inner_w = width - left - right;
        app->notes.row_width = inner_w; // a abertura pelo teclado mede nesta largura
        App_CardReveal reveal =
            app_card_reveal(app, card_id, open, notes_body_full(app, row, inner_w));
        // O quadro seguinte monta as linhas desta matéria enquanto o corpo aparece (o recolher).
        app->notes.card_alive[head->materia] = open || reveal.reveal > 0.0f;
        if (open || reveal.reveal > 0.0f) {
            UI_Style body = app_card_body_style(width, left, right, reveal);
            UI_NODE(ui, 0, 0, &body)
            {
                Notes_Build inner = *b;
                inner.width = inner_w;
                inner.revealing = reveal.reveal < 1.0f;
                for (u32 r = row + 1u; r < end;) {
                    u32 group_end = r + 1u;
                    while (group_end < end && n->rows[group_end].kind == APP_NOTE_ROW_NOTE) {
                        group_end++;
                    }
                    if (r > row + 1u) { // entre os assuntos, só a divisória fina
                        UI_NODE(ui, 0, 0,
                                &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(1.0f)})
                        {
                            app_rect(app, 12.0f, 0.0f, inner.width - 24.0f, 1.0f, theme->divider,
                                     0.0f);
                        }
                    }
                    notes_group(&inner, r, group_end);
                    r = group_end;
                }
            }
        }
    }
}

// O filtro de matéria ("Todas as matérias" ou uma) em (x, y), com a largura `width`.
static void notes_filter_box(App *app, f32 x, f32 y, f32 width)
{
    App_Notes *n = &app->notes;
    if (!n->filter_ready) {
        app_combo_init(&n->filter, n->keep_arena);
        n->filter.selected = 0;
        n->filter_ready = true;
    }
    u32 count = 1u + app->cargo.materia_count;
    App_ComboItem *items = PUSH_ARRAY(app->frame_arena, App_ComboItem, count);
    items[0] = (App_ComboItem) {.label = S8("Todas as matérias"), .color = UINT32_MAX};
    for (u32 m = 0; m < app->cargo.materia_count; m++) {
        items[1u + m] =
            (App_ComboItem) {.label = app->materias[m].item->name, .color = app->materias[m].color};
    }
    (void) app_combobox(app, ui_id(app->ui, S8("filtro")), &n->filter,
                        &(App_ComboStyle) {.items = items,
                                           .count = count,
                                           .width = width,
                                           .placeholder = S8("Todas as matérias"),
                                           .label = S8("Matéria"),
                                           .empty_prefix = S8("Nenhuma matéria com “"),
                                           .empty_suffix = S8("”."),
                                           .flags = UI_NODE_ABSOLUTE,
                                           .x = x,
                                           .y = y});
}

// O filtro de estado ("Todas", "Favoritas", "Para revisar", "Revisadas") em (x, y).
static void notes_state_box(App *app, f32 x, f32 y, f32 width)
{
    App_Notes *n = &app->notes;
    if (!n->state_ready) {
        app_combo_init(&n->state, n->keep_arena);
        n->state.selected = NOTES_STATE_ALL;
        n->state_ready = true;
    }
    static const Str8 LABELS[NOTES_STATE_COUNT] = {
        APP_STR8_INIT("Todas"), // o nome acessível diz de quê: "Situação das notas"
        APP_STR8_INIT("Favoritas"),
        APP_STR8_INIT("Para revisar"),
        APP_STR8_INIT("Revisadas"),
    };
    App_ComboItem *items = PUSH_ARRAY(app->frame_arena, App_ComboItem, NOTES_STATE_COUNT);
    for (u32 i = 0; i < NOTES_STATE_COUNT; i++) {
        items[i] = (App_ComboItem) {.label = LABELS[i], .color = UINT32_MAX};
    }
    (void) app_combobox(app, ui_id(app->ui, S8("filtro-estado")), &n->state,
                        &(App_ComboStyle) {.items = items,
                                           .count = NOTES_STATE_COUNT,
                                           .width = width,
                                           .placeholder = LABELS[0],
                                           .label = S8("Situação das notas"),
                                           .flags = UI_NODE_ABSOLUTE,
                                           .x = x,
                                           .y = y});
}

// O cabeçalho da lista (app_list_header_begin): "Notas" e o subtítulo (vazio = nenhum); com
// `search`, à direita, a busca, o filtro de matéria, o de estado e o andamento das revisões ("3 de
// 7 notas revisadas" e a barra). Devolve true quando Enter foi apertado na busca.
static bool notes_header(App *app, Str8 subtitle, bool search, u32 reviewed, u32 total)
{
    App_Notes *n = &app->notes;
    f32 filter_w = app_list_filter_width(app);
    f32 state_w = app->layout.compact ? 140.0f : 160.0f;
    App_ListHeader header = {
        .screen = APP_SCREEN_NOTAS,
        .subtitle = subtitle,
        .search = search ? &n->search : nullptr,
        .placeholder = S8("Buscar notas"),
        .search_arena = n->keep_arena,
        .search_max = DB_NOTE_TITLE_MAX,
        .tools = search ? filter_w + APP_LIST_GAP + state_w : 0.0f,
        .progress = search,
        .done = reviewed,
        .total = total,
        .detail = str8_fmt(app->frame_arena, "%u de %u %s revisada%s", reviewed, total,
                           total == 1 ? "nota" : "notas", total == 1 ? "" : "s"),
        .seen = &n->seen_total,
    };
    app_list_header_begin(app, &header);
    if (search) {
        notes_filter_box(app, header.tools_x, header.field_y, filter_w);
        notes_state_box(app, header.tools_x + filter_w + APP_LIST_GAP, header.field_y, state_w);
    }
    app_list_header_end(app);
    return header.search_result.submitted;
}

// A parada do Tab da lista: a lembrada, se está na tela; senão a primeira linha.
static UI_Id notes_resolve_stop(App *app)
{
    i32 row = notes_row_find(app, app->notes.stop, nullptr);
    if (row >= 0 && app->notes.rows[row].navigable) {
        return app->notes.stop;
    }
    i32 first = notes_row_step(app, -1, 1);
    return first >= 0 ? app->notes.rows[first].ids[0] : 0;
}

// A faixa do filtro "Notas sobre" (o ícone de nota do Edital), em cima dos cartões: "Notas sobre ·
// 2 notas" como rótulo, o nome inteiro do tópico em até três linhas embaixo e "Ver todas" (tira o
// filtro) à direita, ou embaixo do nome quando sobrariam menos de 240 dp a ele (tudo numa linha de
// 40 dp, o nome era o primeiro a ser cortado).
static void notes_about_bar(App *app, f32 width, u32 shown)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Notes *n = &app->notes;
    constexpr f32 X = 28.0f;
    UI_TextStyle label_style = app->text.row_meta;
    UI_TextStyle name_style = app->text.group_name;
    Str8 label =
        str8_fmt(app->frame_arena, "Notas sobre · %u %s", shown, shown == 1 ? "nota" : "notas");
    Str8 all_label = S8("Ver todas");
    f32 button_w = 14.0f + 11.0f + APP_BUTTON_ICON_GAP +
                   app_measure(&app->text.button_small, all_label) + 16.0f;
    bool down = width - button_w - 24.0f - X < NOTES_TEXT_MIN;
    f32 name_w = MAX(1.0f, down ? width - X - 8.0f : width - button_w - 24.0f - X);
    u32 lines = app_wrap_count(&name_style, n->about_name, name_w, 3u);
    f32 text_h = 40.0f + NOTES_LINE * (f32) (lines - 1u); // o rótulo e o nome
    f32 height = text_h + (down ? 8.0f + 34.0f : 0.0f);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        f32 label_base = 13.0f;
        app_icon(app, app->icons[APP_ICON_FILE_LINES], 13.0f, theme->info, 10.0f,
                 label_base - app_cap(app, &label_style) * 0.5f);
        app_text_box(app, label, &label_style, X, label_base, name_w, UI_ALIGN_START);
        app_text_lines(app, &name_style, NOTES_LINE, n->about_name, lines, X, label_base + 22.0f,
                       name_w);
        App_Button all = {
            .kind = APP_BUTTON_SECONDARY,
            .icon = app->icons[APP_ICON_XMARK],
            .icon_size = 11.0f,
            .label = all_label,
            .text = &app->text.button_small,
            .box = down ? app_place(X, text_h + 8.0f, button_w, 34.0f)
                        : app_place(width - button_w, (text_h - 34.0f) * 0.5f, button_w, 34.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        all.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("notas-sobre-todas")), &all).clicked) {
            notes_clear_about(app);
        }
    }
}

// O corpo da lista na coluna de `width` dp: o cabeçalho e, conforme o estado, o vazio ou as
// matérias.
static void notes_list_body(App *app, f32 width, u32 total, u32 reviewed, Str8 subtitle)
{
    UI_State *ui = app->ui;
    App_Notes *n = &app->notes;
    bool compact = app->layout.compact;
    // No recorte "Notas sobre", a busca e os filtros saem (notes_open_about os limpa: eles ficavam
    // e faziam interseções escondidas com o recorte).
    bool submitted =
        notes_header(app, subtitle, total > 0 && n->about_item.len == 0, reviewed, total);
    app_space_y(app, compact ? 16.0f : APP_SPACE_5);
    n->row_count = 0;
    if (app_state_no_cargo(app, S8("As notas se organizam pelos tópicos do edital.")) ||
        app_state_load_error(app, S8("as notas"), n->error)) {
        return;
    }
    if (total == 0) {
        (void) app_empty_module(
            app, S8("Nenhuma nota ainda"), S8("Peça ao agente uma nota sobre um tópico do edital."),
            &(App_EmptyOffer) {
                .ask = S8("Pedir uma nota"),
                .ask_key = S8("notas-vazio"),
                .suggest =
                    {
                        .title = S8("Escrever uma nota?"),
                        .text = S8("O agente escolhe um tópico do edital pelo seu andamento e "
                                   "escreve a nota. Ela aparece aqui quando estiver pronta."),
                        .action = S8("Escrever a nota"),
                        .prompt = S8("Escreva uma nota de estudo sobre um tópico do edital em "
                                     "estudo: escolha o tópico pelo meu andamento e pelo plano, "
                                     "siga o método do brain e importe a nota no app."),
                        .icon = APP_ICON_PEN_TO_SQUARE,
                    },
            });
        return;
    }
    Str8 query = app_search_text(&n->search);
    (void) notes_rows_build(app, query);
    notes_handle_clicks(app);
    // O cursor do tutorial abre a primeira nota à vista.
    for (u32 r = 0; app->tour.active && r < n->row_count; r++) {
        if (n->rows[r].kind == APP_NOTE_ROW_NOTE) {
            app_anchor_node(app, APP_ANCHOR_NOTE_ROW, n->rows[r].ids[APP_NOTE_PART_ROW]);
            break;
        }
    }
    u32 shown = notes_rows_build(app, query); // um clique pode ter mudado a tabela
    if (submitted) {
        // Enter na busca: o foco vai à primeira nota que aparece.
        for (u32 r = 0; r < n->row_count; r++) {
            if (n->rows[r].kind == APP_NOTE_ROW_NOTE) {
                notes_focus(app, r, APP_NOTE_PART_ROW, true);
                break;
            }
        }
    }
    if (app->focus_card && app->focus_card_index >= 0) {
        // De volta da leitura com o foco visível: o foco vai à linha da nota.
        App_NoteOpen *slot = app_note_slot(app, app->focus_card_index);
        for (u32 r = 0; slot != nullptr && r < n->row_count; r++) {
            const App_NoteRow *row = &n->rows[r];
            if (row->note >= 0 && str8_equal(n->list.notes[row->note].key, slot->key)) {
                notes_focus(app, r, APP_NOTE_PART_ROW, true);
                break;
            }
        }
    }
    app->focus_card = false;
    bool forced = notes_forced(app, query);
    App_SearchQuery *parsed = PUSH_STRUCT(app->frame_arena, App_SearchQuery);
    if (query.len > 0) {
        *parsed = app_search_parse(query);
    }
    if (n->about_item.len > 0) {
        notes_about_bar(app, width, shown);
        app_space_y(app, compact ? 10.0f : APP_SPACE_3);
    }
    Notes_Build b = {
        .app = app,
        .st = notes_styles(app),
        .width = width,
        .stop = notes_resolve_stop(app),
        .geometry = app_card_geometry(width, compact, compact ? 40.0f : 52.0f), // "100%"
        .forced = forced,
        .query = query,
        .parsed = parsed,
    };
    if (shown == 0) {
        // A falha do recorte diz e relê; sem resultado, o que houve e o que desfaz a busca e os
        // filtros (a frase em 22 dp fixos não dizia qual filtro nem oferecia saída).
        if (n->about_item.len > 0 && n->about_error.len > 0) {
            if (app_empty_block(app, S8("Não foi possível ler as notas deste tópico"),
                                app_failure_reason(app->frame_arena, n->about_error, true),
                                app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                    .clicked) {
                n->about_load = true;
                app_request_frame(app);
            }
            return;
        }
        if (n->about_item.len > 0) {
            (void) app_empty_block(app, S8("Nenhuma nota sobre este tópico"),
                                   S8("Peça ao agente uma nota dele, ou veja todas as notas."),
                                   (App_Icon) {0}, (Str8) {0});
            return;
        }
        bool filters = notes_filter(app) >= 0 || notes_state(app) != NOTES_STATE_ALL;
        Str8 text = query.len > 0 && filters ? S8("Nenhuma nota com esta busca e estes filtros.")
                    : query.len > 0 ? str8_fmt(app->frame_arena, "Nenhuma nota com “%.*s”.",
                                               (int) query.len, (const char *) query.data)
                                    : S8("Nenhuma nota com estes filtros.");
        if (app_empty_block(app, S8("Nenhuma nota encontrada"), text, (App_Icon) {0},
                            query.len > 0 && filters ? S8("Limpar busca e filtros")
                            : query.len > 0          ? S8("Limpar busca")
                                                     : S8("Limpar filtros"))
                .clicked) {
            app_search_clear(&n->search);
            n->filter.selected = 0;
            n->state.selected = NOTES_STATE_ALL;
        }
        return;
    }
    if (n->about_item.len == 0 && forced) {
        // Quantas a busca ou os filtros acharam, discreto, antes dos cartões (o progresso do
        // cabeçalho é o do acervo; como em Materiais).
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(28.0f)})
        {
            Str8 found = str8_fmt(app->frame_arena, "%u %s", shown,
                                  shown == 1 ? "nota encontrada" : "notas encontradas");
            app_text_box(app, found, &app->text.row_meta, 20.0f,
                         app_baseline_center(app, 0.0f, 20.0f, &app->text.row_meta), width - 40.0f,
                         UI_ALIGN_START);
        }
    }
    // Os cartões e os cabeçalhos dos assuntos abertos são construídos (um por matéria e por
    // assunto); as notas de cada assunto vão numa lista virtual (notes_group), e a matéria
    // recolhida nem entra na tabela com as notas dela (notes_rows_build).
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_COLUMN,
                         .gap = compact ? 8.0f : 12.0f})
    {
        app_anchor_fill(app, APP_ANCHOR_NOTAS, 0.0f);
        for (u32 r = 0; r < n->row_count;) {
            u32 end = r + 1u;
            while (end < n->row_count && n->rows[end].kind != APP_NOTE_ROW_MATERIA) {
                end++;
            }
            notes_card(&b, r, end);
            r = end;
        }
    }
}

static void notes_list(App *app)
{
    App_Notes *n = &app->notes;
    bool ready =
        app->db != nullptr && app->db_error.len == 0 && app->has_cargo && n->error.len == 0;
    u32 total = ready ? n->list.note_count : 0;
    u32 reviewed = 0;
    for (u32 i = 0; i < total; i++) {
        reviewed += notes_reviewed_current(&n->list.notes[i]) ? 1u : 0u;
    }
    // As revisadas ficam só no progresso à direita (no estreito, a frase dele fecha o subtítulo):
    // aqui elas apareciam duas vezes.
    Str8 subtitle =
        total > 0 ? app_format_count(app->frame_arena, total, "nota", "notas") : (Str8) {0};
    f32 width = MIN(app->layout.column, NOTES_LIST_WIDTH);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .align_x = UI_ALIGN_CENTER})
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        notes_list_body(app, width, total, reviewed, subtitle);
    }
}
