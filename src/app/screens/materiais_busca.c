// materiais_busca.c — o campo de busca da aba Materiais e a lista de resultados
// (docs/design-visual.md, "Materiais › Busca"). O campo fica no cabeçalho da página; com texto, a
// busca substitui os cartões por uma lista plana de materiais de todas as matérias, ordenada por
// relevância, com o que casou realçado. As regras do casamento estão em app_mat_search.c; aqui só o
// desenho e as cargas. Tudo em memória: a busca lê todas as matérias uma vez (cache até o banco
// mudar).

#define MAT_HIT_HEIGHT 116.0f // a linha com as ações ao lado (mat_row_height dá a de agora)

// Pesos dos campos na relevância (app_search_score).
enum : u32 {
    MAT_WEIGHT_TITLE = 8,
    MAT_WEIGHT_ORIGIN = 4,
    MAT_WEIGHT_TOPIC = 3,
    MAT_WEIGHT_DESCRIPTION = 2,
};

// O que desenha uma linha de material da matéria aberta (materiais.c) e dos resultados da busca.
typedef struct Mat_Build {
    App *app;
    i32 index;
    App_Materia *materia;
    App_MatLoad *load; // a carga da matéria
    f32 width;
    UI_Id stop;
    Color color; // a cor da matéria
} Mat_Build;

static f32 mat_row_controls(Mat_Build *b, const App_MatRow *row, const Db_Material *m, bool stacked,
                            f32 top, f32 height, bool show_pencil, bool row_hover);
// A geometria da linha do material, a mesma na matéria e na busca (materiais.c).
static f32 mat_text_x(const App *app);
static f32 mat_inline_limit(const App *app, f32 width);
static bool mat_row_stacked(const App *app, f32 width);
static f32 mat_row_height(const App *app, f32 width);

static void material_popup_open_edit(App *app, UI_Id opener, const Db_Material *m);

// Um material pesquisável (um registro do índice, na ordem da carga).
typedef struct Mat_Hit {
    const Db_MaterialSearch *entry;
    const Db_Material *material;
    i32 materia;
    u32 score;   // a relevância na última conta
    u32 order;   // posição na carga: desempata a relevância
    bool failed; // a leitura da linha completa falhou: a linha diz e oferece ler de novo
} Mat_Hit;

// ---- Carga (a lista de matérias pesquisa todas) ------------------------------------------------

// A carga de todas as matérias está em dia com as cargas (app_mat_load_overview muda a geração a
// cada recarga: o app gravou ou outro processo gravou).
static bool mat_search_ready(const App *app)
{
    return app->mat.search_data != nullptr && app->mat.search_generation == app->mat.generation &&
           !app->mat.search_stale;
}

// Há busca em curso (o campo foi usado ou tem texto): o passo de dados mantém a cópia em dia.
static bool mat_search_wanted(const App *app)
{
    const App_Mat *mat = &app->mat;
    return app->has_cargo && (mat->search.was_focused || app_search_text(&mat->search).len > 0);
}

// Os campos de um material no índice da busca, com os pesos da relevância.
enum : u32 {
    MAT_FIELD_TITLE,
    MAT_FIELD_DESCRIPTION,
    MAT_FIELD_ORIGIN,
    MAT_FIELD_TYPE,
    MAT_FIELD_PATH, // a matéria, o assunto e o tópico (o caminho que o resultado mostra)
    MAT_FIELD_COUNT
};

static const u32 MAT_FIELD_WEIGHTS[MAT_FIELD_COUNT] = {MAT_WEIGHT_TITLE, MAT_WEIGHT_DESCRIPTION,
                                                       MAT_WEIGHT_ORIGIN, MAT_WEIGHT_ORIGIN,
                                                       MAT_WEIGHT_TOPIC};

// Lê todas as matérias para a busca da lista, uma vez por geração das cargas, e monta os registros
// (um por material, na ordem da carga) e o índice das palavras deles: no passo de dados
// (materiais_load), quando há o que buscar. Os resultados de antes saem.
static void mat_search_load_all(App *app)
{
    App_Mat *mat = &app->mat;
    if (mat_search_ready(app)) {
        return;
    }
    if (mat->search_arena == nullptr) {
        mat->search_arena = arena_create(0);
    }
    arena_clear(mat->search_arena);
    u32 count = app->cargo.materia_count;
    mat->search_data = PUSH_ARRAY(mat->search_arena, Db_MaterialMateria, count + 1u);
    mat->search_records = nullptr;
    mat->search_record_count = 0;
    mat->search_index = nullptr;
    mat->search_results_valid = false;
    mat->search_want_count = 0; // apontavam para os registros de antes
    mat->search_generation = mat->generation;
    mat->search_stale = false;
    Db_MaterialSearch *read = nullptr;
    u32 records = 0;
    Str8 error = {0};
    mat->search_error = (Str8) {0};
    if (app->db == nullptr ||
        !db_load_material_search(app->db, mat->search_arena, &read, &records, &error)) {
        // A falha não vira "nenhum resultado": os resultados dizem e oferecem reler. Sem banco, o
        // erro vem vazio: o log e a tela dizem o motivo (o GCC do release recusava o texto nulo no
        // formato).
        mat->search_error = error.len > 0 ? error : S8("o banco não está disponível");
        LOG_ERROR("%.*s", (int) mat->search_error.len, (const char *) mat->search_error.data);
        return;
    }
    mat->search_records = PUSH_ARRAY(mat->search_arena, Mat_Hit, records + 1u);
    mat->search_index = PUSH_STRUCT(mat->search_arena, App_SearchIndex);
    App_SearchIndex *x = mat->search_index;
    app_search_index_begin(x, mat->search_arena, records, MAT_FIELD_WEIGHTS, MAT_FIELD_COUNT);
    u32 r = 0;
    for (u32 k = 0; k < records; k++) {
        const Db_MaterialSearch *m = &read[k];
        i32 i = app_materia_of(app, m->materia);
        if (i < 0) {
            continue;
        }
        mat->search_records[r] = (Mat_Hit) {.entry = m, .materia = i, .order = r};
        app_search_index_add(x, r, MAT_FIELD_TITLE, m->title);
        app_search_index_add(x, r, MAT_FIELD_DESCRIPTION, m->description);
        app_search_index_add(x, r, MAT_FIELD_ORIGIN, m->origin);
        app_search_index_add(x, r, MAT_FIELD_TYPE, m->type_name);
        app_search_index_add(x, r, MAT_FIELD_PATH, app->materias[i].item->name);
        if (!m->general) {
            app_search_index_add(x, r, MAT_FIELD_PATH, m->group_name);
        }
        app_search_index_add(x, r, MAT_FIELD_PATH, m->topic_label);
        r++;
    }
    app_search_index_end(x);
    mat->search_record_count = r;
}

// ---- Resultados --------------------------------------------------------------------------------

// A matéria e o assunto de um material, "Língua Portuguesa › Crase › Regras": o caminho que a busca
// mostra (nos resultados não há grupos para dizê-lo).
static Str8 mat_hit_path(App *app, const Mat_Hit *hit)
{
    Str8List parts = {0};
    str8_list_push(app->frame_arena, &parts, app->materias[hit->materia].item->name);
    if (!hit->entry->general) {
        str8_list_push(app->frame_arena, &parts, hit->entry->group_name);
    }
    if (hit->entry->topic_label.len > 0) {
        str8_list_push(app->frame_arena, &parts, hit->entry->topic_label);
    }
    return str8_list_join(app->frame_arena, &parts, S8(" › "));
}

// Os materiais que casam com `text`, em todas as matérias do cargo (a cópia da busca), por
// relevância e, no empate, na ordem da carga: pelo índice das palavras, uma vez por texto (os
// quadros seguintes com o mesmo texto e a mesma carga reaproveitam o resultado).
static void mat_search_run(App *app, Str8 text)
{
    App_Mat *mat = &app->mat;
    if (!mat_search_ready(app)) {
        mat->search_hit_count = 0;
        mat->search_results_valid = false;
        app_request_frame(app); // a busca acabou de começar: o passo de dados lê no seguinte
        return;
    }
    if (mat->search_results_valid && text.len == mat->search_text_len &&
        memcmp(text.data, mat->search_text, text.len) == 0) {
        return;
    }
    if (mat->search_index == nullptr) {
        // Sem índice com a carga em dia, a leitura falhou: nenhum resultado, e os resultados dizem
        // a falha (search_error) com o "Tentar de novo", que pede a carga nova.
        mat->search_hit_count = 0;
        mat->search_results_valid = text.len <= sizeof(mat->search_text);
        memcpy(mat->search_text, text.data, MIN(text.len, sizeof(mat->search_text)));
        mat->search_text_len = (u32) MIN(text.len, sizeof(mat->search_text));
        return;
    }
    if (mat->results_arena == nullptr) {
        mat->results_arena = arena_create(0);
    }
    arena_clear(mat->results_arena);
    App_SearchQuery query = app_search_parse(text);
    u32 records = mat->search_record_count;
    u32 *scores = PUSH_ARRAY_NO_ZERO(app->frame_arena, u32, records + 1u);
    u32 *best = PUSH_ARRAY_NO_ZERO(app->frame_arena, u32, records + 1u);
    u32 *counts = PUSH_ARRAY_NO_ZERO(app->frame_arena, u32, APP_SEARCH_SCORE_MAX + 1u);
    u32 count = app_search_index_score(mat->search_index, &query, scores, best);
    mat->search_order = PUSH_ARRAY_NO_ZERO(mat->results_arena, u32, count + 1u);
    app_search_rank(scores, records, mat->search_order, counts);
    mat->search_hit_count = count;
    for (u32 i = 0; i < count; i++) {
        mat->search_records[mat->search_order[i]].score = scores[mat->search_order[i]];
    }
    // O texto cabe sempre (o campo tem até 120 caracteres); maior, a conta é refeita a cada quadro.
    mat->search_results_valid = text.len <= sizeof(mat->search_text);
    if (mat->search_results_valid) {
        memcpy(mat->search_text, text.data, text.len);
        mat->search_text_len = (u32) text.len;
    }
}

// O resultado na posição `rank` da última conta.
static const Mat_Hit *mat_search_hit(const App *app, u32 rank)
{
    return &app->mat.search_records[app->mat.search_order[rank]];
}

// Os resultados do topo que o passo de dados lê inteiros antes de a lista os mostrar: os que cabem
// na altura da janela e mais dois; os outros, quando a lista virtual os constrói (a folga dela os
// pede antes de aparecerem), no passo de dados seguinte.
static u32 mat_search_prefetch(const App *app)
{
    f32 rows = app->scale > 0.0f ? (f32) app->height / app->scale / (MAT_HIT_HEIGHT + 1.0f) : 0.0f;
    return (u32) CLAMP(ceilf(rows), 0.0f, 64.0f) + 2u;
}

// A linha completa do registro `record` (db_load_material_key), no passo de dados; a cópia vive até
// a próxima carga. Em falha, a chave vazia evita repetir a leitura até lá.
static void mat_search_fetch(App *app, u32 record)
{
    Mat_Hit *hit = &app->mat.search_records[record];
    if (hit->material != nullptr || app->db == nullptr) {
        return;
    }
    Db_Material *saved = PUSH_STRUCT(app->mat.search_arena, Db_Material);
    hit->material = saved;
    Str8 error = {};
    if (!db_load_material_key(app->db, app->mat.search_arena, hit->entry->key, saved, &error)) {
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        hit->failed = true; // a linha diz (ficava um buraco de 115 dp)
    }
}

// O passo de dados da busca (materiais_load): os resultados do texto do campo como o último quadro
// o deixou (a lista os mostra no quadro seguinte ao da tecla, como um clique) e as linhas completas
// dos que ela vai mostrar: as do topo e as que a construção pediu. Nada de banco na construção.
static void mat_search_step(App *app)
{
    App_Mat *mat = &app->mat;
    mat_search_run(app, app_search_text(&mat->search));
    u32 wanted = mat->search_want_count;
    mat->search_want_count = 0;
    if (!mat->search_results_valid || mat->search_index == nullptr) {
        return;
    }
    u32 top = MIN(mat->search_hit_count, mat_search_prefetch(app));
    for (u32 i = 0; i < top; i++) {
        mat_search_fetch(app, mat->search_order[i]);
    }
    for (u32 i = 0; i < wanted; i++) {
        if (mat->search_want[i] < mat->search_record_count) {
            mat_search_fetch(app, mat->search_want[i]);
        }
    }
}

// O texto que a lista mostra: o da última conta do passo de dados (o campo já pode ter a tecla
// deste quadro, que a lista mostra no seguinte). O campo vazio mostra a lista das matérias na hora.
static Str8 mat_search_shown(App *app, Str8 typed)
{
    const App_Mat *mat = &app->mat;
    Str8 shown =
        mat->search_results_valid ? str8(mat->search_text, mat->search_text_len) : (Str8) {0};
    if (typed.len == 0) {
        return typed;
    }
    if (!str8_equal(shown, typed)) {
        app_request_frame(app);
    }
    return shown;
}

// A linha completa do resultado, se o passo de dados já a leu; senão, o pedido para o seguinte (a
// linha fica vazia neste quadro).
static const Db_Material *mat_hit_material(App *app, const Mat_Hit *hit)
{
    App_Mat *mat = &app->mat;
    if (hit->material == nullptr) {
        if (mat->search_want_count < ARRAY_COUNT(mat->search_want)) {
            mat->search_want[mat->search_want_count++] = hit->order;
        }
        app_request_frame(app);
        return nullptr;
    }
    return hit->material->key.len > 0 ? hit->material : nullptr;
}

// As partes (linha, lápis, Estudado, Acessar) da linha de resultado do material `key`.
static App_MatRow mat_hit_ids(App *app, Str8 key)
{
    static const char *const PARTS[APP_MAT_PART_COUNT] = {"busca-linha", "busca-editar",
                                                          "busca-estudado", "busca-acessar"};
    App_MatRow ids = {0};
    u64 hash = hash_str8(key, 0);
    for (u32 p = 0; p < APP_MAT_PART_COUNT; p++) {
        ids.ids[p] = ui_id_index(app->ui, str8_cstr(PARTS[p]), hash);
    }
    return ids;
}

static bool mat_hit_holds(const App_MatRow *ids, UI_Id focus)
{
    for (u32 p = 0; focus != 0 && p < APP_MAT_PART_COUNT; p++) {
        if (ids->ids[p] == focus) {
            return true;
        }
    }
    return false;
}

// Os resultados de agora (a busca sai inteira com a tela: materiais_tick).
static void mat_search_release(App_Mat *mat)
{
    arena_destroy(mat->search_arena);
    arena_destroy(mat->results_arena);
    mat->search_arena = nullptr;
    mat->results_arena = nullptr;
    mat->search_data = nullptr;
    mat->search_records = nullptr;
    mat->search_record_count = 0;
    mat->search_index = nullptr;
    mat->search_order = nullptr;
    mat->search_hit_count = 0;
    mat->search_results_valid = false;
}

// ---- Desenho -----------------------------------------------------------------------------------

// Estudado de um resultado: grava pela chave (a matéria pode não estar aberta) e pede a releitura
// das cargas e da cópia da busca; o resultado muda no quadro seguinte.
static void mat_hit_set_studied(App *app, const Db_Material *m)
{
    Str8 at = {0};
    if (app_mat_studied_commit(app, m, m->studied_at.len == 0, app->frame_arena, &at)) {
        app->mat.dirty = true;
    }
}

// Uma linha de resultado: a prévia, o título, o caminho, a linha de apoio e a descrição, com o que
// casou realçado, e à direita os controles da linha da matéria (Acessar, Estudado e o lápis). Cada
// linha é uma parada do Tab; Enter nela só dá o foco (abrir é pelo Acessar), como na matéria.
static void mat_hit_row(App *app, const Mat_Hit *hit, u32 rank, const App_SearchQuery *query,
                        f32 width, UI_Id stop)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    const Db_Material *m = mat_hit_material(app, hit);
    if (m == nullptr) {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(MAT_HIT_HEIGHT + 1.0f)})
        {
            if (hit->failed) {
                // O título do índice, o que houve e "Tentar de novo", que pede a linha outra vez
                // (no passo de dados seguinte).
                f32 tx = app->layout.compact ? 148.0f : 200.0f;
                app_text_box(app, hit->entry->title, &text->material_title, tx, 36.0f,
                             width - tx - 24.0f, UI_ALIGN_START);
                app_text_box(app, S8("Não foi possível ler este material."), &text->row_meta, tx,
                             58.0f, width - tx - 24.0f, UI_ALIGN_START);
                Str8 label = S8("Tentar de novo");
                f32 w = 26.0f + 12.0f + 8.0f + app_measure(&app->text.button, label) + 20.0f;
                App_Button retry = {
                    .kind = APP_BUTTON_SECONDARY,
                    .icon = app->icons[APP_ICON_UNDO],
                    .icon_size = 12.0f,
                    .label = label,
                    .text = &app->text.button,
                    .box = app_place(tx, 72.0f, w, 32.0f),
                    .flags = UI_NODE_ABSOLUTE,
                };
                retry.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                if (app_button(app,
                               ui_id_index(ui, S8("busca-reler"), hash_str8(hit->entry->key, 0)),
                               &retry)
                        .clicked) {
                    Mat_Hit *again = &app->mat.search_records[hit->order];
                    again->failed = false;
                    again->material = nullptr; // o passo de dados lê de novo
                    app_request_frame(app);
                }
            }
        }
        return;
    }
    bool compact = app->layout.compact;
    App_MatRow ids = mat_hit_ids(app, m->key);
    if (mat_hit_holds(&ids, ui_focus_id(ui))) {
        // A linha com o foco: o próximo quadro a constrói onde estiver (mat_search_results).
        app->mat.search_focus_hit = rank;
        app->mat.search_focus_key = hash_str8(m->key, 0);
        for (u32 p = 0; p < APP_MAT_PART_COUNT; p++) {
            if (ids.ids[p] == ui_focus_id(ui)) {
                app->mat.search_focus_part = p;
            }
        }
    }
    bool control_hover = false;
    bool control_focus = false;
    for (u32 p = APP_MAT_PART_EDIT; p < APP_MAT_PART_COUNT; p++) {
        UI_Signal s = ui_signal(ui, ids.ids[p]);
        control_hover = control_hover || s.hovered;
        control_focus = control_focus || s.focus_visible;
    }
    UI_Id id = ids.ids[APP_MAT_PART_ROW];
    UI_Signal signal = ui_signal(ui, id);
    bool hover = signal.hovered || control_hover;
    bool stacked = mat_row_stacked(app, width);
    f32 height = mat_row_height(app, width);
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(height + 1.0f),
        .focus_ring = {.inside = true, .inset = {8.0f, 1.0f, 8.0f, 1.0f}, .radius = 10.0f},
    };
    Mat_Build b = {.app = app, .width = width, .stop = stop};
    UI_NODE(ui, id, UI_NODE_CLICKABLE | (stop == id ? UI_NODE_FOCUSABLE : 0u), &box)
    {
        // Um item da lista (a linha só ganha o foco: abrir é pelo Acessar), como na matéria.
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LISTITEM,
                                        .name = m->title,
                                        .description = mat_hit_path(app, hit)});
        app_rect(app, 8.0f, 0.0f, width - 16.0f, height,
                 app_veil(app, id, hover, signal.pressed && signal.hovered), 10.0f);
        app_divider_at(app, 0.0f, height, width);
        mat_preview(app, &(Mat_Preview) {
                             .x = 20.0f,
                             .y = 12.0f,
                             .width = compact ? MAT_PREVIEW_COMPACT_W : MAT_PREVIEW_WIDTH,
                             .height = compact ? MAT_PREVIEW_COMPACT_H : MAT_PREVIEW_HEIGHT,
                             .type = m->type,
                             .title = m->title,
                             .label = app_mat_domain(m->link),
                             .own = m->own,
                             .color = theme->text_muted,
                             .video = m->youtube,
                             .thumbnail = m->thumbnail,
                             .thumbnail_size = m->thumbnail_size,
                             .fade_id = id,
                             .seconds = m->seconds,
                         });
        // O texto na altura da linha: o título em até duas linhas (22 dp), o caminho (13, até duas
        // com o título numa), o apoio e, quando sobra, uma linha da descrição (14); o que casou
        // realçado em cada linha.
        f32 tx = mat_text_x(app);
        f32 limit = stacked ? width - MAT_RIGHT_PAD : mat_inline_limit(app, width);
        f32 tw = limit - tx;
        UI_TextStyle title = text->material_title;
        title.color = m->studied_at.len > 0 ? app_done_colors(theme).seal_text : theme->text;
        Str8 path = mat_hit_path(app, hit);
        u32 title_lines = quest_wrap_count(&title, m->title, tw, 2u);
        u32 path_lines =
            title_lines == 1u ? quest_wrap_count(&text->material_meta, path, tw, 2u) : 1u;
        bool note = m->description.len > 0 && title_lines == 1u && path_lines == 1u;
        f32 y = 12.0f;
        app_search_hl_lines(app, m->title, &title, 22.0f, title_lines, tx,
                            app_baseline_center(app, y, 22.0f, &title), tw, query);
        y += 22.0f * (f32) title_lines + 4.0f;
        app_search_hl_lines(app, path, &text->material_meta, 18.0f, path_lines, tx,
                            app_baseline_center(app, y, 18.0f, &text->material_meta), tw, query);
        y += 18.0f * (f32) path_lines + 2.0f;
        // Sem "· estudado" no apoio: o título verde e a caixa já dizem.
        app_text_box(app, mat_support_line(app, m), &text->material_meta, tx,
                     app_baseline_center(app, y, 18.0f, &text->material_meta), tw, UI_ALIGN_START);
        y += 18.0f;
        if (note) {
            Str8 desc = str8_copy(app->frame_arena, m->description);
            for (u64 i = 0; i < desc.len; i++) {
                if (desc.data[i] == '\n') {
                    ((u8 *) desc.data)[i] = ' ';
                }
            }
            y += 6.0f;
            app_search_hl_text(app, desc, &text->material_note, tx,
                               app_baseline_center(app, y, 20.0f, &text->material_note),
                               MIN(tw, MAT_DESC_MAX_W), query);
            y += 20.0f;
        }
        bool show_pencil = hover || signal.focus_visible || control_focus;
        (void) mat_row_controls(&b, &ids, m, stacked, stacked ? y + 8.0f : 7.0f,
                                stacked ? 36.0f : 32.0f, show_pencil, hover);
    }
    if (ui_signal(ui, ids.ids[APP_MAT_PART_ACCESS]).clicked) {
        app_mat_access(app, m);
    } else if (ui_signal(ui, ids.ids[APP_MAT_PART_STUDIED]).clicked) {
        mat_hit_set_studied(app, m);
    } else if (ui_signal(ui, ids.ids[APP_MAT_PART_EDIT]).clicked) {
        material_popup_open_edit(app, 0, m);
    }
}

// O teclado nos resultados (como na matéria): ↑/↓ entre as linhas e Home/End nas pontas, na mesma
// parte; →/← pelas partes (a linha, o lápis, Estudado, Acessar); Espaço na linha marca Estudado; E
// edita; Enter num controle o aciona (a UI). O foco muda na construção seguinte (search_nav).
// false se o foco não está num resultado.
static bool mat_handle_hit_key(App *app, Key key)
{
    App_Mat *mat = &app->mat;
    u32 count = mat->search_hit_count;
    if (mat->search_focus_key == 0 || !mat->search_results_valid || count == 0 ||
        mat->search_focus_hit >= count || ui_focus_id(app->ui) == 0) {
        return false;
    }
    u32 hit = mat->search_focus_hit;
    u32 part = mat->search_focus_part;
    const Db_Material *m = mat_search_hit(app, hit)->material;
    bool live = m != nullptr && m->key.len > 0;
    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
    case KEY_HOME:
    case KEY_END:
        mat->search_nav_hit = key == KEY_HOME  ? 0u
                              : key == KEY_END ? count - 1u
                              : key == KEY_UP  ? (hit > 0 ? hit - 1u : 0u)
                                               : MIN(hit + 1u, count - 1u);
        mat->search_nav_part = part;
        mat->search_nav = true;
        app_request_frame(app);
        return true;
    case KEY_LEFT:
    case KEY_RIGHT:
        mat->search_nav_hit = hit;
        mat->search_nav_part = key == KEY_LEFT ? (part > 0 ? part - 1u : 0u)
                                               : MIN(part + 1u, (u32) APP_MAT_PART_COUNT - 1u);
        mat->search_nav = true;
        app_request_frame(app);
        return true;
    case KEY_SPACE:
        if (part == APP_MAT_PART_ROW && live) {
            mat_hit_set_studied(app, m);
            return true;
        }
        return false; // num controle, a UI o aciona
    case KEY_E:
        if (live) {
            material_popup_open_edit(app, 0, m);
            return true;
        }
        return false;
    default:
        return false;
    }
}

// A lista de resultados de `text` (em todas as matérias): linhas separadas por
// divisória, sem moldura, numa lista virtual (ui.h, "Listas longas": só as que aparecem viram nós,
// e só elas pedem a miniatura); sem resultado, uma frase que diz o que tentar.
static void mat_search_results(App *app, Str8 text)
{
    f32 width = app->layout.column;
    App_Mat *mat = &app->mat;
    u32 count = mat->search_hit_count;
    App_SearchQuery query = app_search_parse(text);
    if (count == 0) {
        // A falha da leitura diz e relê; sem resultado, o que tentar e o que desfaz a busca ("casa
        // com" era a palavra do mecanismo, e a falha virava ausência).
        if (mat->search_error.len > 0) {
            if (app_empty_block(app, S8("Não foi possível pesquisar os materiais"),
                                app_failure_reason(app->frame_arena, mat->search_error, true),
                                app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                    .clicked) {
                mat->search_stale = true; // o passo de dados lê de novo
                app_request_frame(app);
            }
            return;
        }
        Str8 message = str8_fmt(app->frame_arena,
                                "A busca por “%.*s” não achou nada. Tente menos palavras ou parte "
                                "do título.",
                                (int) text.len, (const char *) text.data);
        if (app_empty_block(app, S8("Nenhum material encontrado"), message, (App_Icon) {0},
                            S8("Limpar busca"))
                .clicked) {
            app_search_clear(&mat->search);
        }
        return;
    }
    UI_State *ui = app->ui;
    // Quantos a busca achou, discreto, antes da lista (o progresso do cabeçalho não é a contagem da
    // busca).
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(28.0f)})
    {
        Str8 found = str8_fmt(app->frame_arena, "%u %s", count,
                              count == 1 ? "material encontrado" : "materiais encontrados");
        app_text_box(app, found, &app->text.row_meta, 20.0f,
                     app_baseline_center(app, 0.0f, 20.0f, &app->text.row_meta), width - 40.0f,
                     UI_ALIGN_START);
    }
    f32 *heights = PUSH_ARRAY_NO_ZERO(app->frame_arena, f32, count);
    for (u32 i = 0; i < count; i++) {
        heights[i] = mat_row_height(app, width) + 1.0f;
    }
    UI_List list = ui_list_begin(
        ui, ui_id(ui, S8("busca-lista")),
        &(UI_ListParams) {.scroll = app->content_id, .heights = heights, .count = count},
        &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN});
    // A linha com o foco no último quadro (mat_hit_row a anota), se o foco segue nela e ela segue
    // entre os resultados (pela chave: a ordem muda com o texto), fica construída onde estiver e é
    // a parada do Tab; sem ela, o primeiro resultado. Os ids saem dentro da lista, na semente
    // dela, como os das linhas (mat_hit_row).
    UI_Id focus = ui_focus_id(ui);
    u32 held = UINT32_MAX;
    if (mat->search_nav && mat->search_nav_hit < count) {
        // O teclado pediu outra linha (ou parte): ela fica construída, é a parada do Tab e ganha o
        // foco, trazida à área visível.
        mat->search_nav = false;
        held = mat->search_nav_hit;
        App_MatRow ids = mat_hit_ids(app, mat_search_hit(app, held)->entry->key);
        focus = ids.ids[mat->search_nav_part];
        ui_focus_set(ui, focus, true);
        mat->search_focus_hit = held;
        mat->search_focus_key = hash_str8(mat_search_hit(app, held)->entry->key, 0);
    }
    mat->search_nav = false;
    if (held == UINT32_MAX && focus != 0 && mat->search_focus_key != 0) {
        u32 at = mat->search_focus_hit;
        if (at >= count ||
            hash_str8(mat_search_hit(app, at)->entry->key, 0) != mat->search_focus_key) {
            for (at = 0; at < count; at++) {
                if (hash_str8(mat_search_hit(app, at)->entry->key, 0) == mat->search_focus_key) {
                    break;
                }
            }
        }
        if (at < count) {
            App_MatRow ids = mat_hit_ids(app, mat_search_hit(app, at)->entry->key);
            held = mat_hit_holds(&ids, focus) ? at : UINT32_MAX;
        }
    }
    UI_Id stop = held != UINT32_MAX
                     ? focus
                     : mat_hit_ids(app, mat_search_hit(app, 0)->entry->key).ids[APP_MAT_PART_ROW];
    mat->search_focus_key = 0; // a linha que tiver o foco anota de novo
    for (u32 i = 0; i < count; i++) {
        if (ui_list_item(ui, &list, i, i == held)) {
            mat_hit_row(app, mat_search_hit(app, i), i, &query, width, stop);
        }
    }
    ui_list_end(ui);
}
