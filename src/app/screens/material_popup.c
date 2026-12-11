// material_popup.c — o popup "Cadastrar material" / "Editar material" da aba Materiais
// (docs/design-visual.md, "Materiais › Popup"): Tipo (segmentado), Link ou arquivo (com o seletor
// nativo), Nome, Tópico do edital (combobox com busca), Duração e Descrição; validação por campo,
// no rodapé Cancelar e Salvar (e Excluir, em Editar) e a confirmação de descartar no lugar dele.
//
// O link é reconhecido 200 ms depois da última tecla (colar vale na hora): um link do YouTube marca
// Vídeo; o passo de dados (app_mat_popup_tick) lê o cache no banco (db_youtube_get) e busca o que
// falta em segundo plano (a resposta
// chega em app_mat_youtube_dispatch, que chama app_mat_popup_video_refresh); o Nome vazio recebe o
// título. Sem rede, o material é salvo assim mesmo: a fila do cache busca depois.

#define MAT_POPUP_HEIGHT 626.0f // altura da caixa sem erros (a de app_modal_open)
#define MAT_POPUP_HEAD   40.0f  // título e ×, dentro da folga de 24
#define MAT_POPUP_FOOT   64.0f  // 24 de vão + os botões de 40
#define MAT_POPUP_BODY   474.0f // corpo sem erros
// O Tipo embaixo da prévia: os campos descem a altura da prévia larga (90; a do compacto, 72, mais
// os 18 que o compacto já tinha subido) e o vão de 20.
#define MAT_POPUP_TYPE_DROP 110.0f
#define MAT_DURATION_W      160.0f

// As frases fixas do popup (docs/design-visual.md, "Materiais › Textos fixos").
#define MAT_ERROR_TYPE     "Escolha o tipo."
#define MAT_ERROR_LINK     "Cole um link ou escolha um arquivo."
#define MAT_ERROR_LINK_BAD "Use um link http(s) ou o caminho completo de um arquivo."
#define MAT_ERROR_NAME     "Dê um nome ao material."
#define MAT_ERROR_TOPIC    "Escolha um tópico do edital."
#define MAT_ERROR_DURATION "Use 35 min, 1 h 20 min ou 42:18 (minutos e segundos)."

// ---- Tópicos do edital --------------------------------------------------------------------------

// Acrescenta `item` (no nível `level`) e a subárvore dele à lista do combobox.
static void mat_topics_add(App *app, Db_Item *item, u32 color, u8 level, Str8 *path, u32 depth)
{
    App_Mat *mat = &app->mat;
    u32 at = mat->topic_count++;
    App_ComboItem *combo = &mat->topics[at];
    *combo = (App_ComboItem) {.label = item->name, .color = color, .level = level};
    if (depth > 0) {
        combo->parents = PUSH_ARRAY(app->cargo_arena, Str8, depth);
        memcpy(combo->parents, path, sizeof(Str8) * depth);
        combo->parent_count = depth;
    }
    mat->topic_items[at] = item;
    for (u32 i = 0; i < item->child_count; i++) {
        // O caminho dentro da matéria: os pais abaixo dela.
        if (level > 0) {
            path[depth] = item->name;
        }
        mat_topics_add(app, &item->children[i], color, (u8) MIN(level + 1u, 255u), path,
                       level > 0 ? depth + 1u : depth);
    }
}

static u32 mat_topics_count(const Db_Item *item)
{
    u32 count = 1;
    for (u32 i = 0; i < item->child_count; i++) {
        count += mat_topics_count(&item->children[i]);
    }
    return count;
}

static u32 mat_topics_depth(const Db_Item *item)
{
    u32 depth = 0;
    for (u32 i = 0; i < item->child_count; i++) {
        depth = MAX(depth, mat_topics_depth(&item->children[i]));
    }
    return depth + 1u;
}

// O edital do cargo inteiro como itens do combobox, na ordem (uma vez por edital carregado).
static void mat_topics_build(App *app)
{
    App_Mat *mat = &app->mat;
    if (mat->topics != nullptr || !app->has_cargo) {
        return;
    }
    u32 count = 0;
    u32 depth = 0;
    for (u32 m = 0; m < app->cargo.materia_count; m++) {
        count += mat_topics_count(&app->cargo.materias[m]);
        depth = MAX(depth, mat_topics_depth(&app->cargo.materias[m]));
    }
    mat->topics = PUSH_ARRAY(app->cargo_arena, App_ComboItem, count + 1u);
    mat->topic_items = PUSH_ARRAY(app->cargo_arena, Db_Item *, count + 1u);
    TempArena scratch = scratch_begin(&app->cargo_arena, 1);
    Str8 *path = PUSH_ARRAY(scratch.arena, Str8, depth + 1u);
    for (u32 m = 0; m < app->cargo.materia_count; m++) {
        mat_topics_add(app, &app->cargo.materias[m], app->materias[m].color, 0, path, 0);
    }
    scratch_end(scratch);
}

static i32 mat_topic_index(const App *app, Str8 key)
{
    for (u32 i = 0; i < app->mat.topic_count; i++) {
        if (str8_equal(app->mat.topic_items[i]->key, key)) {
            return (i32) i;
        }
    }
    return -1;
}

// ---- Estado do popup ---------------------------------------------------------------------------

static void mat_popup_init(App *app)
{
    App_MatPopup *popup = &app->mat.popup;
    if (popup->arena != nullptr) {
        return;
    }
    popup->arena = arena_create(0);
    ui_text_edit_init(&popup->link, app->arena, DB_MATERIAL_LINK_MAX, false);
    ui_text_edit_init(&popup->name, app->arena, DB_MATERIAL_TITLE_MAX, false);
    ui_text_edit_init(&popup->duration, app->arena, 20, false);
    ui_text_edit_init(&popup->description, app->arena, DB_MATERIAL_DESCRIPTION_MAX, true);
    app_combo_init(&popup->topic, app->arena);
}

static void mat_popup_destroy(App *app)
{
    if (app->mat.popup.arena != nullptr) {
        arena_destroy(app->mat.popup.arena);
    }
}

// O tipo e o tópico escolhidos, conferidos contra as listas de agora: elas são relidas fora daqui
// (a visão geral, o edital), e o popup é desenhado até o fim da animação de saída. Um índice que já
// não cabe vale como nada escolhido.
static Str8 mat_popup_type_key(const App *app)
{
    i32 type = app->mat.popup.type;
    return type >= 0 && (u32) type < app->mat.overview.type_count
               ? app->mat.overview.types[type].key
               : (Str8) {0};
}

static i32 mat_popup_topic_index(const App *app)
{
    i32 topic = app->mat.popup.topic.selected;
    return topic >= 0 && app->mat.topics != nullptr && (u32) topic < app->mat.topic_count ? topic
                                                                                          : -1;
}

// Alguma coisa difere de como o popup abriu.
static bool mat_popup_dirty(const App_MatPopup *popup)
{
    return popup->type != popup->initial_type || popup->topic.selected != popup->initial_topic ||
           !str8_equal(ui_text_edit_text(&popup->link), popup->initial_link) ||
           !str8_equal(ui_text_edit_text(&popup->name), popup->initial_name) ||
           !str8_equal(ui_text_edit_text(&popup->duration), popup->initial_duration) ||
           !str8_equal(ui_text_edit_text(&popup->description), popup->initial_description);
}

// O link mudou: o tipo deduzido (a escolha à mão vence, menos num link do YouTube, que só pode ser
// vídeo) e o estado do link, com a busca do que falta do vídeo.
static void mat_popup_recognize(App *app, bool deduce);

// Abre o popup com os campos já postos (`opener` recebe o foco de volta ao fechar).
static void mat_popup_open(App *app, UI_Id opener)
{
    App_MatPopup *popup = &app->mat.popup;
    popup->initial_link = str8_copy(popup->arena, ui_text_edit_text(&popup->link));
    popup->initial_name = str8_copy(popup->arena, ui_text_edit_text(&popup->name));
    popup->initial_duration = str8_copy(popup->arena, ui_text_edit_text(&popup->duration));
    popup->initial_description = str8_copy(popup->arena, ui_text_edit_text(&popup->description));
    popup->initial_type = popup->type;
    popup->initial_topic = popup->topic.selected;
    for (u32 f = 0; f < APP_MAT_FIELD_COUNT; f++) {
        popup->errors[f] = (Str8) {0};
    }
    popup->confirm = false;
    popup->closing_saved = false;
    popup->link_due_us = 0;
    popup->link_revision = popup->link.revision;
    popup->file_request = 0;
    popup->save_requested = false;
    popup->keyboard = ui_signal(app->ui, opener).focus_visible;
    popup->focus_field = (u8) ((popup->editing ? APP_MAT_FIELD_NAME : APP_MAT_FIELD_LINK) + 1u);
    popup->focus_keep = false;
    app_combo_close(&popup->topic);
    app_modal_open(app, &popup->modal, opener, MAT_POPUP_HEIGHT);
    mat_popup_recognize(app, false);
}

static void material_popup_open_new(App *app, UI_Id opener, const Db_Item *topic)
{
    if (app->db == nullptr || !app->has_cargo || app->mat.overview.type_count == 0) {
        return;
    }
    mat_popup_init(app);
    mat_topics_build(app);
    App_MatPopup *popup = &app->mat.popup;
    arena_clear(popup->arena);
    popup->editing = false;
    popup->key_len = 0;
    popup->seen_len = 0;
    ui_text_edit_set(&popup->link, (Str8) {0});
    ui_text_edit_set(&popup->name, (Str8) {0});
    popup->name_auto = false;
    popup->save_error = (Str8) {0};
    ui_text_edit_set(&popup->duration, (Str8) {0});
    ui_text_edit_set(&popup->description, (Str8) {0});
    popup->topic.selected = topic != nullptr ? mat_topic_index(app, topic->key) : -1;
    popup->type = -1;
    popup->type_manual = false;
    mat_popup_open(app, opener);
}

static void material_popup_open_edit(App *app, UI_Id opener, const Db_Material *m)
{
    if (app->db == nullptr || !app->has_cargo) {
        return;
    }
    // Uma edição (ou a exclusão) dele ainda espera o banco: a tela mostra o material de antes, e
    // uma segunda edição sobre ele seria recusada quando a primeira gravasse, perdida com o popup
    // fechado. Edita depois que a fila gravar.
    if (app_writes_has(app, APP_WRITE_MATERIAL_SAVE, m->key) ||
        app_writes_has(app, APP_WRITE_MATERIAL_DELETE, m->key)) {
        app_notice_icon(app,
                        S8("Esse material ainda está sendo gravado (o banco está em uso por outro "
                           "programa): edite de novo assim que ele liberar."),
                        APP_ICON_HOURGLASS);
        return;
    }
    mat_popup_init(app);
    mat_topics_build(app);
    App_MatPopup *popup = &app->mat.popup;
    arena_clear(popup->arena);
    if (!app_mat_keep(popup->key, &popup->key_len, sizeof(popup->key), m->key) ||
        !app_mat_keep(popup->seen, &popup->seen_len, sizeof(popup->seen), m->changed_at)) {
        return;
    }
    popup->editing = true;
    ui_text_edit_set(&popup->link, m->link);
    ui_text_edit_set(&popup->name, m->title);
    popup->name_auto = false;
    popup->save_error = (Str8) {0};
    ui_text_edit_set(&popup->duration, app_mat_duration_field(app->frame_arena, m->seconds));
    ui_text_edit_set(&popup->description, m->description);
    // Um material cujo item saiu do edital vem com o item acima que ainda existe (m->topic); salvar
    // o liga o material a ele.
    popup->topic.selected = mat_topic_index(app, m->topic);
    popup->type = app_mat_type_index(app, m->type);
    popup->type_manual = true; // o tipo do material já é uma escolha
    mat_popup_open(app, opener);
}

// O Salvar que a fila recusou (app_mat_refused) volta ao formulário: o material como está agora no
// banco (a versão que salvar de novo substitui), com o que o dono tinha preenchido por cima; sem
// ele (excluído) ou novo, o Cadastrar com o preenchimento.
static void mat_recover_open(App *app)
{
    App_Mat *mat = &app->mat;
    App_MatPopup *popup = &mat->popup;
    if (!mat->recover_pending || popup->modal.open || app->db == nullptr || !app->has_cargo) {
        return;
    }
    mat->recover_pending = false;
    Db_Material current = {0};
    Str8 error = {0};
    bool found =
        mat->recover_key.len > 0 &&
        db_load_material_key(app->db, app->frame_arena, mat->recover_key, &current, &error) &&
        current.key.len > 0;
    if (found) {
        material_popup_open_edit(app, 0, &current);
    } else {
        material_popup_open_new(app, 0, app_item_by_key(app, mat->recover_item));
    }
    if (!popup->modal.open) {
        return;
    }
    ui_text_edit_set(&popup->link, mat->recover_link);
    ui_text_edit_set(&popup->name, mat->recover_title);
    ui_text_edit_set(&popup->duration,
                     app_mat_duration_field(app->frame_arena, mat->recover_seconds));
    ui_text_edit_set(&popup->description, mat->recover_description);
    popup->topic.selected = mat_topic_index(app, mat->recover_item);
    popup->type = app_mat_type_index(app, mat->recover_type);
    popup->type_manual = true;
}

// ---- Link e vídeo ------------------------------------------------------------------------------

static void app_mat_popup_video_refresh(App *app, const Db_YoutubePart *answered)
{
    App_MatPopup *popup = &app->mat.popup;
    if (popup->video.len == 0 || app->db == nullptr) {
        return;
    }
    Db_YoutubeCache cache = {0};
    Str8 error = {0};
    bool read = db_youtube_get(app->db, popup->arena, popup->video, &cache, &error);
    if (!read) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
    }
    bool data_ok = cache.found && cache.data == DB_YOUTUBE_OK;
    bool image_ok = cache.found && cache.image == DB_YOUTUBE_OK;
    popup->channel = data_ok ? cache.channel : (Str8) {0};
    popup->thumbnail = image_ok ? cache.thumbnail : (Str8) {0};
    if (data_ok && popup->name_from_video && popup->name.len == 0) {
        ui_text_edit_set(&popup->name, cache.title); // editável; conta como mudança
        popup->errors[APP_MAT_FIELD_NAME] = (Str8) {0};
        popup->name_auto = true;
    }
    if (data_ok) {
        popup->name_from_video = false;
    }
    // O que falta e está "a buscar" (não o que o YouTube disse que não tem) vai já, sem esperar a
    // fila; depois de uma falha, não (a fila tenta de novo, adiada). Falhou a resposta que deixou a
    // parte dela ainda "a buscar", qualquer que tenha sido o HTTP: sem rede, ou um 200 cujo corpo
    // não serve (o portal de um Wi-Fi responde HTML), que db_youtube_store grava como falha.
    // Pedir de novo na chegada dela seria um laço na velocidade da rede.
    Db_YoutubeState state = DB_YOUTUBE_OK;
    if (answered != nullptr) {
        state = *answered == DB_YOUTUBE_DATA ? cache.data : cache.image;
    }
    bool failed = answered != nullptr && (!cache.found || state == DB_YOUTUBE_PENDING);
    if (!failed) {
        if (!cache.found || cache.data == DB_YOUTUBE_PENDING) {
            (void) app_mat_fetch_start(app, popup->video, popup->playlist, false, (Str8) {0},
                                       false);
        }
        Str8 image_of = popup->playlist ? cache.image_of : popup->video;
        if ((!cache.found || cache.image == DB_YOUTUBE_PENDING) && image_of.len > 0) {
            (void) app_mat_fetch_start(app, popup->video, popup->playlist, true, image_of, false);
        }
    }
    bool fetching =
        app_mat_fetching(app, popup->video, false) || app_mat_fetching(app, popup->video, true);
    if (data_ok || image_ok) {
        popup->link_state = APP_MAT_LINK_YOUTUBE;
    } else if (fetching) {
        popup->link_state = APP_MAT_LINK_SEARCHING;
    } else if (cache.found && cache.data == DB_YOUTUBE_MISSING) {
        popup->link_state = APP_MAT_LINK_MISSING;
    } else {
        // "Sem conexão" só quando a última resposta da rede veio sem ela; a leitura do cache que
        // falhou e a resposta que não serviu são outra coisa.
        popup->link_state = read && app->mat.offline ? APP_MAT_LINK_OFFLINE : APP_MAT_LINK_FAILED;
    }
}

// O passo de dados do popup (materiais_tick, antes da construção): lê o cache do vídeo que o
// reconhecimento do link anotou, pede o que falta e atualiza o estado do link. A uma parte que o
// YouTube disse que não tem, o link colado de novo pede outra busca (o vídeo pode ter voltado).
static void app_mat_popup_tick(App *app)
{
    App_MatPopup *popup = &app->mat.popup;
    if (!popup->video_due) {
        return;
    }
    popup->video_due = false;
    if (popup->video.len == 0 || app->db == nullptr || !popup->modal.open) {
        return;
    }
    Db_YoutubeCache cache = {0};
    Str8 error = {0};
    if (db_youtube_get(app->db, popup->arena, popup->video, &cache, &error) && cache.found) {
        if (cache.data == DB_YOUTUBE_MISSING) {
            (void) app_mat_fetch_start(app, popup->video, popup->playlist, false, (Str8) {0},
                                       false);
        }
        Str8 image_of = popup->playlist ? cache.image_of : popup->video;
        if (cache.image == DB_YOUTUBE_MISSING && image_of.len > 0) {
            (void) app_mat_fetch_start(app, popup->video, popup->playlist, true, image_of, false);
        }
    }
    app_mat_popup_video_refresh(app, nullptr);
    app_request_frame(app);
}

static void mat_popup_recognize(App *app, bool deduce)
{
    App_MatPopup *popup = &app->mat.popup;
    app_request_frame(app); // a prévia e o estado, já desenhados neste quadro, mudam
    popup->link_due_us = 0;
    popup->link_revision = popup->link.revision;
    popup->recognize_serial++;
    popup->video = (Str8) {0};
    popup->playlist = false;
    popup->channel = (Str8) {0};
    popup->thumbnail = (Str8) {0};
    popup->domain = (Str8) {0};
    popup->type_note = (Str8) {0};
    popup->link_state = APP_MAT_LINK_NONE;
    Str8 link = app_mat_normalize_link(app->frame_arena, ui_text_edit_text(&popup->link));
    if (link.len == 0) {
        return;
    }
    bool playlist = false;
    Str8 video = db_youtube_id(link, &playlist);
    Str8 type = app_mat_deduce_type(link);
    if (type.len > 0 && (video.len > 0 || (deduce && !popup->type_manual))) {
        i32 index = app_mat_type_index(app, type);
        if (index >= 0 && index != popup->type) {
            popup->type = index;
            popup->errors[APP_MAT_FIELD_TYPE] = (Str8) {0};
        }
    }
    if (video.len > 0) {
        // O cache do YouTube é lido fora da construção (app_mat_popup_tick, no começo do próximo
        // quadro): aqui só se anota que a leitura é devida.
        popup->video = str8_copy(popup->arena, video);
        popup->playlist = playlist;
        popup->name_from_video = popup->name.len == 0;
        popup->link_state = APP_MAT_LINK_SEARCHING;
        popup->video_due = true;
        app_request_frame(app);
    } else if (app_mat_is_local_path(link)) {
        popup->link_state = APP_MAT_LINK_FILE;
    } else if (app_mat_is_web(link)) {
        popup->link_state = APP_MAT_LINK_WEB;
        popup->domain = str8_copy(popup->arena, app_mat_domain(link));
    }
}

// ---- Salvar ------------------------------------------------------------------------------------

// A frase de uma recusa do banco ("campo: motivo") sob o campo dela; false se o campo não é do
// popup.
static bool mat_popup_db_error(App *app, Str8 error)
{
    App_MatPopup *popup = &app->mat.popup;
    static const struct {
        const char *name;
        App_MatField field;
    } fields[] = {
        {"item", APP_MAT_FIELD_TOPIC},        {"tipo", APP_MAT_FIELD_TYPE},
        {"titulo", APP_MAT_FIELD_NAME},       {"link", APP_MAT_FIELD_LINK},
        {"segundos", APP_MAT_FIELD_DURATION}, {"descricao", APP_MAT_FIELD_DESCRIPTION},
    };
    u64 colon = str8_find(error, S8(": "), 0);
    if (colon >= error.len) {
        return false;
    }
    Str8 name = str8_prefix(error, colon);
    for (u32 i = 0; i < ARRAY_COUNT(fields); i++) {
        if (str8_equal(name, str8_cstr(fields[i].name))) {
            Str8 reason = str8_skip(error, colon + 2);
            u8 *text = PUSH_ARRAY(popup->arena, u8, reason.len + 2u);
            memcpy(text, reason.data, reason.len);
            if (reason.len > 0 && text[0] >= 'a' && text[0] <= 'z') {
                text[0] = (u8) (text[0] - 'a' + 'A');
            }
            u64 len = reason.len;
            if (len > 0 && text[len - 1] != '.') {
                text[len++] = '.';
            }
            popup->errors[fields[i].field] = str8(text, len);
            return true;
        }
    }
    return false;
}

// Confere os campos (cada inválido ganha a frase); devolve o primeiro inválido, ou
// APP_MAT_FIELD_COUNT se está tudo certo.
static App_MatField mat_popup_validate(App *app, i32 *seconds)
{
    App_MatPopup *popup = &app->mat.popup;
    Str8 link = app_mat_normalize_link(app->frame_arena, ui_text_edit_text(&popup->link));
    if (mat_popup_type_key(app).len == 0) {
        popup->errors[APP_MAT_FIELD_TYPE] = S8(MAT_ERROR_TYPE);
    }
    if (link.len == 0) {
        popup->errors[APP_MAT_FIELD_LINK] = S8(MAT_ERROR_LINK);
    } else {
        Str8 problem = db_material_link_problem(link);
        if (problem.len > 0) {
            // O espaço e o programa têm a frase do banco (a geral diria outra coisa).
            bool specific = str8_find(problem, S8("espaço"), 0) < problem.len ||
                            str8_find(problem, S8("programa"), 0) < problem.len;
            popup->errors[APP_MAT_FIELD_LINK] = S8(MAT_ERROR_LINK_BAD);
            if (specific) {
                (void) mat_popup_db_error(app,
                                          str8_fmt(app->frame_arena, "link: %.*s",
                                                   (int) problem.len, (const char *) problem.data));
            }
        }
    }
    if (str8_trim(ui_text_edit_text(&popup->name)).len == 0) {
        popup->errors[APP_MAT_FIELD_NAME] = S8(MAT_ERROR_NAME);
    }
    if (mat_popup_topic_index(app) < 0) {
        popup->errors[APP_MAT_FIELD_TOPIC] = S8(MAT_ERROR_TOPIC);
    }
    if (!app_mat_parse_duration(ui_text_edit_text(&popup->duration), seconds)) {
        popup->errors[APP_MAT_FIELD_DURATION] = S8(MAT_ERROR_DURATION);
    }
    for (u32 f = 0; f < APP_MAT_FIELD_COUNT; f++) {
        if (popup->errors[f].len > 0) {
            return (App_MatField) f;
        }
    }
    return APP_MAT_FIELD_COUNT;
}

// Fecha o popup (o foco volta a quem abriu).
static void mat_popup_close(App *app)
{
    App_MatPopup *popup = &app->mat.popup;
    app_request_frame(app);
    app_combo_close(&popup->topic);
    app_modal_close(app, &popup->modal);
    popup->confirm = false;
    popup->file_request = 0;
}

// Salvar: valida, grava e fecha, mostrando o material na tela. Devolve o campo a focar quando
// algo está inválido (APP_MAT_FIELD_COUNT: nenhum).
static App_MatField mat_popup_save(App *app)
{
    App_Mat *mat = &app->mat;
    App_MatPopup *popup = &mat->popup;
    app_request_frame(app); // o rodapé e os campos já foram construídos: os erros vêm no próximo
    i32 seconds = 0;
    App_MatField invalid = mat_popup_validate(app, &seconds);
    if (invalid != APP_MAT_FIELD_COUNT) {
        return invalid;
    }
    if (popup->editing && !mat_popup_dirty(popup)) {
        mat_popup_close(app);
        return APP_MAT_FIELD_COUNT;
    }
    Str8 now = app_now_iso(app);
    if (now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: o material não foi salvo."));
        return APP_MAT_FIELD_COUNT;
    }
    Db_MaterialInput input = {
        .item = mat->topic_items[mat_popup_topic_index(app)]->key, // conferidos acima
        .type = mat_popup_type_key(app),
        .title = str8_trim(ui_text_edit_text(&popup->name)),
        .link = app_mat_normalize_link(app->frame_arena, ui_text_edit_text(&popup->link)),
        .seconds = seconds,
        .description = str8_trim(ui_text_edit_text(&popup->description)),
    };
    Str8 key = str8(popup->key, popup->key_len);
    Str8 saved = {0};
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_MATERIAL_SAVE,
                       .domain = DB_DOMAIN_MATERIAL,
                       .text = {key, str8(popup->seen, popup->seen_len), now, input.item,
                                input.type, input.title, input.link, input.description},
                       .number = seconds};
    // Com gravações do dono na fila, esta entra atrás delas (a ordem vale); com o banco ocupado, na
    // fila também: o popup fecha e a tela mostra o material quando ela gravar.
    bool behind = app->writes.count > 0;
    bool written = !behind && db_save_material(app->db, app->frame_arena, key,
                                               str8(popup->seen, popup->seen_len), &input, now,
                                               &saved, &error);
    if (behind) {
        app_writes_push(app, &write);
    }
    if (behind || (!written && app_write_defer(app, &write))) {
        mat_popup_close(app);
        return APP_MAT_FIELD_COUNT;
    }
    popup->save_error = (Str8) {0};
    if (!written) {
        // A falha que não é de um campo fica no formulário, acima do rodapé, e diz que o
        // preenchimento continua (era só o aviso do app, longe dos campos).
        if (error.len == 0) {
            // O material mudou no banco enquanto o popup estava aberto: a versão nova passa a ser
            // a referência, e salvar de novo grava o que o dono preencheu por cima dela (nada é
            // trocado sem ele pedir).
            Db_Material current = {0};
            Str8 read_error = {0};
            bool alive =
                popup->editing &&
                db_load_material_key(app->db, app->frame_arena, key, &current, &read_error) &&
                current.key.len > 0 &&
                app_mat_keep(popup->seen, &popup->seen_len, sizeof(popup->seen),
                             current.changed_at);
            popup->save_error =
                alive ? S8("O agente mudou este material enquanto você editava. O que você "
                           "preencheu continua aqui: salve de novo para gravar por cima, ou "
                           "cancele para ficar com a versão nova.")
                      : S8("O material mudou enquanto você editava. O que você preencheu "
                           "continua aqui.");
        } else if (!mat_popup_db_error(app, error)) {
            Str8 reason = app_user_message(app->frame_arena, error);
            popup->save_error = str8_fmt(popup->arena,
                                         "Não foi possível salvar: %.*s. O que você preencheu "
                                         "continua aqui.",
                                         (int) reason.len, (const char *) reason.data);
        }
        for (u32 f = 0; f < APP_MAT_FIELD_COUNT; f++) {
            if (popup->errors[f].len > 0) {
                return (App_MatField) f;
            }
        }
        return APP_MAT_FIELD_COUNT;
    }
    if (!popup->editing) {
        key = saved;
    }
    {
        // Numa matéria aberta: o material criado entra animado, e o salvo ganha o foco e vem para a
        // tela (mat_reveal_saved; numa fechada, nada acontece).
        if (!popup->editing) {
            (void) app_mat_keep(mat->appear, &mat->appear_len, sizeof(mat->appear), key);
        }
        (void) app_mat_keep(mat->reveal, &mat->reveal_len, sizeof(mat->reveal), key);
        mat->reveal_visible = popup->keyboard;
        // A matéria do material, fechada, abre para ele aparecer (salvar numa matéria fechada, ou
        // noutra que a do popup, não mostrava nada).
        for (u32 i = 0; i < app->cargo.materia_count; i++) {
            if (app_key_within(input.item, app->cargo.materias[i].key)) {
                if (!app->materias[i].mat_open && app_mat_slot_free(app)) {
                    app->materias[i].mat_open = true;
                    mat->last = (i32) i;
                }
                break;
            }
        }
    }
    mat->dirty = true;
    mat->queue_due = true; // um vídeo novo entra na fila do cache
    popup->closing_saved = true;
    mat_popup_close(app);
    return APP_MAT_FIELD_COUNT;
}

// ---- Construção --------------------------------------------------------------------------------

// Rótulo de um bloco de campo (Inter Medium 13, base +15), "opcional" 6 dp depois e, perto do
// limite, o contador à direita.
static void mat_field_label(App *app, f32 x, f32 top, f32 width, Str8 label, Str8 note,
                            const UI_TextEdit *edit, u32 counter_from)
{
    const App_TextStyles *text = &app->text;
    app_text_fit(app, label, &text->field_label, x, top + 15.0f);
    if (note.len > 0) { // "opcional", ou de onde veio o valor ("do YouTube")
        app_text_fit(app, note, &text->field_optional,
                     x + app_measure(&text->field_label, label) + 6.0f, top + 15.0f);
    }
    u32 chars = edit != nullptr ? ui_text_edit_chars(edit) : 0;
    if (edit != nullptr && chars >= counter_from) {
        Str8 counter = str8_fmt(app->frame_arena, "%u de %u", chars, edit->max_chars);
        app_text_box(app, counter, &text->field_counter, x, top + 15.0f, width, UI_ALIGN_END);
    }
}

// Um botão do rodapé (40 de altura, no mínimo 96 de largura) com a borda direita em `right`.
static UI_Signal mat_footer_button(App *app, UI_Id id, App_ButtonKind kind, Str8 label, f32 right,
                                   f32 *left)
{
    const UI_TextStyle *style = &app->text.button;
    f32 width = MAX(96.0f, app_measure(style, label) + 32.0f);
    App_Button button = {
        .kind = kind,
        .label = label,
        .text = style,
        .box = app_place(right - width, 24.0f, width, APP_BUTTON_HEIGHT),
        .flags = UI_NODE_ABSOLUTE,
    };
    button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    *left = right - width;
    return app_button(app, id, &button);
}

// O estado do link sob o Tipo: ícone 12 `text_faint` e o texto (Inter 13 muted), ou o erro do tipo.
static void mat_link_state(App *app, UI_Id owner, f32 x, f32 baseline, f32 width)
{
    App_MatPopup *popup = &app->mat.popup;
    if (popup->errors[APP_MAT_FIELD_TYPE].len > 0) {
        app_field_error(app, owner, popup->errors[APP_MAT_FIELD_TYPE], x, baseline, width);
        return;
    }
    Arena *arena = app->frame_arena;
    App_IconId icon = APP_ICON_CIRCLE_INFO;
    Str8 text = {0};
    if (popup->type_note.len > 0) { // o Tipo que voltou a Vídeo diz por quê, no lugar do estado
        const UI_TextStyle *style = &app->text.link_state;
        app_icon(app, app->icons[icon], 12.0f, app->theme->text_faint, x + 6.0f,
                 baseline - app_cap(app, style) * 0.5f);
        app_text_box(app, popup->type_note, style, x + 20.0f, baseline, width - 20.0f,
                     UI_ALIGN_START);
        return;
    }
    switch (popup->link_state) {
    case APP_MAT_LINK_NONE:
        return;
    case APP_MAT_LINK_SEARCHING:
        icon = APP_ICON_COUNT; // sem ícone e sem animação de espera
        text = S8("Buscando os dados do vídeo…");
        break;
    case APP_MAT_LINK_YOUTUBE:
        icon = APP_ICON_CIRCLE_PLAY;
        text = popup->playlist ? S8("Lista do YouTube") : S8("Vídeo do YouTube");
        if (popup->channel.len > 0) {
            text = str8_fmt(arena, "%.*s · %.*s", (int) text.len, (const char *) text.data,
                            (int) popup->channel.len, (const char *) popup->channel.data);
        }
        break;
    case APP_MAT_LINK_OFFLINE:
        text = S8("Sem conexão: você pode salvar, e os dados vêm depois.");
        break;
    case APP_MAT_LINK_FAILED:
        text = S8("Não foi possível consultar o YouTube: você pode salvar assim mesmo.");
        break;
    case APP_MAT_LINK_MISSING:
        // O YouTube não deu os dados: a causa a resposta não diz.
        text = S8("O YouTube não deu os dados desse vídeo: ele pode ter sido removido ou estar "
                  "privado.");
        break;
    case APP_MAT_LINK_FILE:
        text = S8("Arquivo neste computador");
        break;
    case APP_MAT_LINK_WEB:
        text = popup->domain;
        break;
    }
    const UI_TextStyle *style = &app->text.link_state;
    f32 text_x = x;
    if (icon != APP_ICON_COUNT) {
        app_icon(app, app->icons[icon], 12.0f, app->theme->text_faint, x + 6.0f,
                 baseline - app_cap(app, style) * 0.5f);
        text_x = x + 20.0f;
    }
    // Uma linha; o que falhou ganha "Tentar de novo" na segunda (pede os dados outra vez); o resto
    // quebra em até duas linhas, em vez das reticências.
    f32 text_w = x + width - text_x;
    bool retry =
        popup->link_state == APP_MAT_LINK_OFFLINE || popup->link_state == APP_MAT_LINK_FAILED;
    u32 lines = retry ? 1u : app_wrap_count(style, text, text_w, 2u);
    app_text_lines(app, style, 17.0f, text, lines, text_x, baseline, text_w);
    if (retry) {
        Str8 label = S8("Tentar de novo");
        f32 w =
            10.0f + 12.0f + APP_BUTTON_ICON_GAP + app_measure(&app->text.row_meta, label) + 10.0f;
        App_Button again = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_UNDO],
            .icon_size = 12.0f,
            .label = label,
            .text = &app->text.row_meta,
            .box = app_place(text_x - 10.0f, baseline + 4.0f, w, 26.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        again.box.radius = ui_corners_all(6.0f);
        if (app_button(app, ui_id(app->ui, S8("link-de-novo")), &again).clicked) {
            popup->video_due = true; // o passo de dados lê o cache e pede o que falta
            app_request_frame(app);
        }
    }
}

// O corpo (do topo do bloco de prévia ao fim da Descrição), em coordenadas do corpo. Devolve a
// altura dele. `focus`: o campo que ganha o foco neste quadro (APP_MAT_FIELD_COUNT: nenhum).
typedef struct Mat_PopupIds {
    UI_Id type, link, choose, name, topic, duration, description;
} Mat_PopupIds;

// O quanto os blocos sobem com a prévia menor do modo compacto (128 × 72).
static f32 mat_popup_preview_shift(const App *app)
{
    return app->layout.compact ? MAT_PREVIEW_HEIGHT - 72.0f : 0.0f;
}

// O Tipo desce para baixo da prévia quando não cabe ao lado dela, inteiro (no popup estreito, as
// quatro opções passavam da borda); devolve o quanto os campos descem com ele (0 ao lado). `width`:
// a de dentro do popup.
static f32 mat_popup_type_drop(const App *app, f32 width)
{
    f32 pw = app->layout.compact ? 128.0f : MAT_PREVIEW_WIDTH;
    f32 widest = 0.0f;
    u32 count = app->mat.overview.type_count;
    for (u32 t = 0; t < count; t++) {
        widest = MAX(widest, app_measure(&app->text.segment, app->mat.overview.types[t].name));
    }
    f32 seg_w =
        count > 0 ? 6.0f + (widest + 24.0f) * (f32) count + 2.0f * (f32) (count - 1u) : 0.0f;
    return pw + 20.0f + seg_w > width ? MAT_POPUP_TYPE_DROP : 0.0f;
}

// A largura de dentro do popup (a dos campos).
static f32 mat_popup_inner_width(const App *app)
{
    return app_modal_width(app, &app->mat.popup.modal) - 2.0f * APP_MODAL_PAD;
}

// O que a linha Tópico/Duração cresce com os erros: o maior dos dois blocos.
static f32 mat_popup_row_error(const App *app, const App_MatPopup *popup, f32 width)
{
    f32 combo = width - 16.0f - MAT_DURATION_W;
    return MAX(app_field_error_height(app, popup->errors[APP_MAT_FIELD_TOPIC], combo),
               app_field_error_height(app, popup->errors[APP_MAT_FIELD_DURATION], MAT_DURATION_W));
}

static f32 mat_popup_body_height(const App *app, const App_MatPopup *popup)
{
    f32 width = mat_popup_inner_width(app);
    f32 height = MAT_POPUP_BODY - mat_popup_preview_shift(app) + mat_popup_type_drop(app, width);
    height += app_field_error_height(app, popup->errors[APP_MAT_FIELD_LINK], width);
    height += app_field_error_height(app, popup->errors[APP_MAT_FIELD_NAME], width);
    height += mat_popup_row_error(app, popup, width);
    height += app_field_error_height(app, popup->errors[APP_MAT_FIELD_DESCRIPTION], width);
    height += popup->save_error.len > 0
                  ? app_field_error_height(app, popup->save_error, width) + 4.0f
                  : 0.0f;
    return height;
}

// O campo `field` ganha o foco se é o pedido (a abertura, o primeiro inválido ao salvar).
static void mat_popup_take_focus(App *app, App_MatField field, UI_Id id)
{
    App_MatPopup *popup = &app->mat.popup;
    if (popup->focus_field == field + 1u && popup->modal.open) {
        popup->focus_field = 0;
        ui_focus_set(app->ui, id, popup->keyboard);
    }
}

// Os campos; devolve true se algum pediu para salvar (Enter num campo de uma linha).
static bool mat_popup_fields(App *app, const Mat_PopupIds *ids, f32 width)
{
    App_Mat *mat = &app->mat;
    App_MatPopup *popup = &mat->popup;
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    bool submit = false;

    // Prévia e Tipo.
    f32 pw = compact ? 128.0f : MAT_PREVIEW_WIDTH;
    f32 ph = compact ? 72.0f : MAT_PREVIEW_HEIGHT;
    i32 materia_color = -1;
    i32 chosen_topic = mat_popup_topic_index(app);
    if (chosen_topic >= 0) {
        materia_color = (i32) mat->topics[chosen_topic].color;
    }
    i32 seconds = 0;
    (void) app_mat_parse_duration(ui_text_edit_text(&popup->duration), &seconds);
    mat_preview(
        app, &(Mat_Preview) {
                 .x = 0.0f,
                 .y = 4.0f,
                 .width = pw,
                 .height = ph,
                 .type = mat_popup_type_key(app),
                 .empty = popup->type < 0 && popup->thumbnail.len == 0,
                 .title = ui_text_edit_text(&popup->name),
                 .label = app_mat_domain(ui_text_edit_text(&popup->link)),
                 .own = db_material_own(ui_text_edit_text(&popup->link)),
                 .color = materia_color >= 0 ? theme->subjects[materia_color] : theme->text_muted,
                 .video = popup->video,
                 .thumbnail = popup->thumbnail,
                 .fade_id = hash_u64(ids->type ^ (u64) popup->recognize_serial),
                 .seconds = seconds,
             });
    // Ao lado da prévia ou, sem lugar, embaixo dela (mat_popup_type_drop).
    f32 drop = mat_popup_type_drop(app, width);
    f32 tx = drop > 0.0f ? 0.0f : pw + 20.0f;
    f32 ty = drop > 0.0f ? ph + 4.0f + 16.0f : 0.0f; // o topo do bloco do Tipo
    app_text_fit(app, S8("Tipo"), &app->text.field_label, tx, ty + 15.0f);
    Str8 *labels = PUSH_ARRAY(app->frame_arena, Str8, mat->overview.type_count + 1u);
    for (u32 t = 0; t < mat->overview.type_count; t++) {
        labels[t] = mat->overview.types[t].name;
    }
    bool focus_type = popup->focus_field == APP_MAT_FIELD_TYPE + 1u;
    if (focus_type) {
        popup->focus_field = 0;
    }
    i32 chosen = app_segmented_ex(
        app, ids->type, S8("Tipo"), tx, ty + 24.0f, labels, mat->overview.type_count,
        popup->type >= 0 ? (u32) popup->type : UINT32_MAX, true, focus_type);
    if (chosen >= 0) {
        popup->type = chosen;
        popup->type_manual = true;
        popup->errors[APP_MAT_FIELD_TYPE] = (Str8) {0};
        // Um link do YouTube é sempre vídeo: outra escolha volta e diz por quê, em vez de o banco
        // recusar só no Salvar.
        i32 video = app_mat_type_index(app, S8("video"));
        popup->type_note = (Str8) {0};
        if (popup->video.len > 0 && video >= 0 && chosen != video) {
            popup->type = video;
            popup->type_note = S8("Links do YouTube usam o tipo Vídeo."); // um aviso, não um erro
        }
    }
    mat_link_state(app, ids->type, tx, ty + 84.0f, width - tx);

    // Link ou arquivo, com "Escolher arquivo…".
    f32 y = 118.0f - mat_popup_preview_shift(app) + drop;
    Str8 choose_label = S8("Escolher arquivo…");
    f32 choose_width =
        16.0f + 13.0f + 8.0f + app_measure(&app->text.button_small, choose_label) + 16.0f;
    f32 link_width = width - 12.0f - choose_width;
    mat_field_label(app, 0.0f, y, link_width, S8("Link ou arquivo"), (Str8) {0}, nullptr, 0);
    UI_TextFieldResult link =
        app_text_field(app, ids->link, &popup->link,
                       &(App_TextField) {.placeholder = S8("https://… ou o caminho de um arquivo"),
                                         .semantic = {.name = S8("Link ou arquivo")},
                                         .width = link_width,
                                         .error = popup->errors[APP_MAT_FIELD_LINK].len > 0,
                                         .flags = UI_NODE_ABSOLUTE,
                                         .y = y + 22.0f});
    mat_popup_take_focus(app, APP_MAT_FIELD_LINK, ids->link);
    if (link.changed) {
        popup->errors[APP_MAT_FIELD_LINK] = (Str8) {0};
        if (app->pasted) {
            // O link colado entra normalizado ("file:///..." vira o caminho; "www." ganha
            // "https://") e é reconhecido na hora.
            Str8 normal = app_mat_normalize_link(app->frame_arena, ui_text_edit_text(&popup->link));
            if (!str8_equal(normal, ui_text_edit_text(&popup->link))) {
                ui_text_edit_set(&popup->link, normal);
            }
            mat_popup_recognize(app, true);
        } else {
            popup->link_due_us = app->time_us + APP_MAT_LINK_DELAY_US;
        }
    }
    submit = submit || link.submitted;
    App_Button choose = {
        .kind = APP_BUTTON_SECONDARY,
        .icon = app->icons[APP_ICON_FOLDER_OPEN],
        .icon_size = 13.0f,
        .label = choose_label,
        .text = &app->text.button_small,
        .box = app_place(width - choose_width, y + 22.0f, choose_width, APP_BUTTON_HEIGHT),
        .flags = UI_NODE_ABSOLUTE,
    };
    choose.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    if (app_button(app, ids->choose, &choose).clicked && popup->file_request == 0) {
        bool pdf = str8_equal(mat_popup_type_key(app), S8("pdf"));
        popup->file_request =
            app_choose_file(app, pdf ? S8("PDF") : (Str8) {0}, pdf ? S8("pdf") : (Str8) {0});
    }
    app_field_error_lines(app, ids->link, popup->errors[APP_MAT_FIELD_LINK], 0.0f, y + 62.0f,
                          width);
    y += 78.0f + app_field_error_height(app, popup->errors[APP_MAT_FIELD_LINK], width);

    // Nome. O título que veio do YouTube diz de onde veio: um valor que o dono pode trocar, não uma
    // decisão já tomada.
    mat_field_label(app, 0.0f, y, width, S8("Nome"),
                    popup->name_auto ? S8("do YouTube, editável") : (Str8) {0}, &popup->name, 100);
    UI_TextFieldResult name =
        app_text_field(app, ids->name, &popup->name,
                       &(App_TextField) {.width = width,
                                         .semantic = {.name = S8("Nome")},
                                         .error = popup->errors[APP_MAT_FIELD_NAME].len > 0,
                                         .flags = UI_NODE_ABSOLUTE,
                                         .y = y + 22.0f});
    mat_popup_take_focus(app, APP_MAT_FIELD_NAME, ids->name);
    if (name.changed) {
        popup->errors[APP_MAT_FIELD_NAME] = (Str8) {0};
        popup->name_from_video = false;
        popup->name_auto = false;
    }
    submit = submit || name.submitted;
    app_field_error_lines(app, ids->name, popup->errors[APP_MAT_FIELD_NAME], 0.0f, y + 62.0f,
                          width);
    y += 78.0f + app_field_error_height(app, popup->errors[APP_MAT_FIELD_NAME], width);

    // Tópico do edital e Duração.
    f32 combo_width = width - 16.0f - MAT_DURATION_W;
    f32 duration_x = width - MAT_DURATION_W;
    mat_field_label(app, 0.0f, y, combo_width, S8("Tópico do edital"), (Str8) {0}, nullptr, 0);
    mat_field_label(app, duration_x, y, MAT_DURATION_W, S8("Duração"), S8("opcional"), nullptr, 0);
    App_ComboResult topic =
        app_combobox(app, ids->topic, &popup->topic,
                     &(App_ComboStyle) {.items = mat->topics,
                                        .count = mat->topic_count,
                                        .width = combo_width,
                                        .list_width = width,
                                        .placeholder = S8("Escolha um tópico"),
                                        .label = S8("Tópico do edital"),
                                        .empty_prefix = S8("Nenhum tópico com “"),
                                        .empty_suffix = S8("”."),
                                        .error = popup->errors[APP_MAT_FIELD_TOPIC].len > 0,
                                        .flags = UI_NODE_ABSOLUTE,
                                        .y = y + 22.0f});
    mat_popup_take_focus(app, APP_MAT_FIELD_TOPIC, ids->topic);
    if (topic.chosen) {
        popup->errors[APP_MAT_FIELD_TOPIC] = (Str8) {0};
    }
    submit = submit || topic.field.submitted;
    UI_TextFieldResult duration =
        app_text_field(app, ids->duration, &popup->duration,
                       &(App_TextField) {.placeholder = S8("Ex.: 1 h 20 min"),
                                         .semantic = {.name = S8("Duração")},
                                         .width = MAT_DURATION_W,
                                         .error = popup->errors[APP_MAT_FIELD_DURATION].len > 0,
                                         .flags = UI_NODE_ABSOLUTE,
                                         .x = duration_x,
                                         .y = y + 22.0f});
    mat_popup_take_focus(app, APP_MAT_FIELD_DURATION, ids->duration);
    if (duration.changed) {
        popup->errors[APP_MAT_FIELD_DURATION] = (Str8) {0};
    }
    if (duration.focus_lost) {
        // Ao sair do campo, o texto lido é mostrado normalizado ("1h 20" vira "1h20").
        i32 value = 0;
        if (app_mat_parse_duration(ui_text_edit_text(&popup->duration), &value) && value > 0) {
            Str8 normal = app_mat_duration_field(app->frame_arena, value);
            if (!str8_equal(normal, ui_text_edit_text(&popup->duration))) {
                ui_text_edit_set(&popup->duration, normal);
            }
        }
    }
    submit = submit || duration.submitted;
    app_field_error_lines(app, ids->topic, popup->errors[APP_MAT_FIELD_TOPIC], 0.0f, y + 62.0f,
                          combo_width);
    app_field_error_lines(app, ids->duration, popup->errors[APP_MAT_FIELD_DURATION], duration_x,
                          y + 62.0f, MAT_DURATION_W);
    y += 78.0f + mat_popup_row_error(app, popup, width);

    // Descrição (várias linhas; Enter quebra a linha, Ctrl+Enter salva).
    mat_field_label(app, 0.0f, y, width, S8("Descrição"), S8("opcional"), &popup->description, 250);
    UI_TextFieldResult description =
        app_text_field(app, ids->description, &popup->description,
                       &(App_TextField) {.placeholder = S8("Do que trata e quando usar"),
                                         .semantic = {.name = S8("Descrição")},
                                         .width = width,
                                         .height = 100.0f,
                                         .error = popup->errors[APP_MAT_FIELD_DESCRIPTION].len > 0,
                                         .flags = UI_NODE_ABSOLUTE,
                                         .y = y + 22.0f});
    mat_popup_take_focus(app, APP_MAT_FIELD_DESCRIPTION, ids->description);
    if (description.changed) {
        popup->errors[APP_MAT_FIELD_DESCRIPTION] = (Str8) {0};
    }
    submit = submit || description.submitted;
    app_field_error_lines(app, ids->description, popup->errors[APP_MAT_FIELD_DESCRIPTION], 0.0f,
                          y + 122.0f, width);
    if (popup->save_error.len > 0) {
        f32 below = y + 122.0f +
                    app_field_error_height(app, popup->errors[APP_MAT_FIELD_DESCRIPTION], width);
        app_field_error_lines(app, ids->description, popup->save_error, 0.0f, below + 4.0f, width);
    }
    return submit;
}

// Fechar pedido (Esc, Cancelar, ×): com mudanças, a confirmação no rodapé; sem, fecha.
static void mat_popup_request_close(App *app)
{
    App_MatPopup *popup = &app->mat.popup;
    UI_State *ui = app->ui;
    app_request_frame(app);
    if (popup->confirm) {
        // Esc de novo (ou "Continuar editando"): volta à edição onde o foco estava. Um campo existe
        // neste quadro e o recebe já (o que se digitar vai para ele); um botão do rodapé só volta
        // com o rodapé de edição, que então o foca (ou o Salvar, se não havia foco).
        popup->confirm = false;
        popup->confirm_serial++;
        if (popup->focus_back != 0) {
            ui_focus_set(ui, popup->focus_back, popup->focus_back_visible);
        }
        popup->focus_field = APP_MAT_FIELD_COUNT + 1u;
    } else if (mat_popup_dirty(popup)) {
        // Num campo de texto, o foco volta como pelo mouse: o pelo teclado selecionaria o texto
        // todo, e o que se digitasse depois o apagaria (o cursor fica onde estava; a borda mostra o
        // foco).
        popup->focus_back = ui_focus_id(ui);
        popup->focus_back_visible =
            ui_signal(ui, popup->focus_back).focus_visible && !ui_text_focused(ui);
        popup->confirm = true;
        popup->confirm_serial++;
        popup->focus_keep = true;
    } else {
        mat_popup_close(app);
    }
}

// O rodapé de edição: Excluir (Editar), Cancelar e Salvar. Devolve true no clique de Salvar.
static bool mat_popup_footer_form(App *app, f32 width, bool active)
{
    App_MatPopup *popup = &app->mat.popup;
    UI_State *ui = app->ui;
    bool save = false;
    if (popup->editing) {
        Str8 label = S8("Excluir");
        f32 delete_width =
            12.0f + 13.0f + 8.0f + app_measure(&app->text.button_small, label) + 14.0f;
        App_Button remove = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_TRASH_CAN],
            .icon_size = 13.0f,
            .label = label,
            .text = &app->text.button_small,
            .box = app_place(-12.0f, 28.0f, delete_width, MAT_CONTROL),
            .flags = UI_NODE_ABSOLUTE,
            // O que acontece antes de acontecer.
            .tip = S8("Excluir o material: dá para desfazer por 5 segundos"),
        };
        remove.box.radius = ui_corners_all(8.0f);
        if (app_button(app, ui_id(ui, S8("excluir")), &remove).clicked && active &&
            app_mat_delete(app, str8(popup->key, popup->key_len),
                           str8(popup->seen, popup->seen_len))) {
            mat_popup_close(app);
        }
    }
    f32 left = 0.0f;
    f32 save_width = MAX(96.0f, app_measure(&app->text.button, S8("Salvar")) + 32.0f);
    if (mat_footer_button(app, ui_id(ui, S8("cancelar")), APP_BUTTON_SECONDARY, S8("Cancelar"),
                          width - save_width - 12.0f, &left)
            .clicked &&
        active) {
        mat_popup_request_close(app);
    }
    UI_Id save_id = ui_id(ui, S8("salvar"));
    UI_Signal s = mat_footer_button(app, save_id, APP_BUTTON_PRIMARY, S8("Salvar"), width, &left);
    if (active && popup->focus_field == APP_MAT_FIELD_COUNT + 1u) {
        // De volta da confirmação: sem foco agora, o de antes era um botão deste rodapé (que não
        // existia enquanto a confirmação estava no lugar) ou nenhum.
        popup->focus_field = 0;
        if (ui_focus_id(ui) == 0) {
            bool back = popup->focus_back != 0;
            ui_focus_set(ui, back ? popup->focus_back : save_id,
                         back ? popup->focus_back_visible : true);
        }
    }
    if (s.clicked && active) {
        save = true;
        popup->keyboard = popup->keyboard || s.focus_visible;
    }
    return save;
}

// A confirmação de descartar no lugar do rodapé: a pergunta, Descartar e "Continuar editando"
// (primário, com o foco: Enter continua).
static void mat_popup_footer_confirm(App *app, f32 width, bool active)
{
    App_MatPopup *popup = &app->mat.popup;
    UI_State *ui = app->ui;
    const UI_TextStyle *style = &app->text.confirm;
    // No cadastro não há "alterações": há o que foi preenchido.
    app_text_fit(app,
                 popup->editing ? S8("Descartar as alterações?")
                                : S8("Descartar o que você preencheu?"),
                 style, 0.0f, app_baseline_center(app, 24.0f, APP_BUTTON_HEIGHT, style));
    f32 left = 0.0f;
    UI_Id keep = ui_id(ui, S8("continuar"));
    UI_Signal discard = {0};
    UI_Signal cont =
        mat_footer_button(app, keep, APP_BUTTON_PRIMARY, S8("Continuar editando"), width, &left);
    discard = mat_footer_button(app, ui_id(ui, S8("descartar")), APP_BUTTON_SECONDARY,
                                S8("Descartar"), left - 12.0f, &left);
    if (active && popup->focus_keep) {
        popup->focus_keep = false;
        ui_focus_set(ui, keep, true);
    }
    if (!active) {
        return;
    }
    if (discard.clicked) {
        mat_popup_close(app);
    } else if (cont.clicked) {
        mat_popup_request_close(app); // na confirmação, volta à edição
    }
}

static void material_popup(App *app)
{
    App_Mat *mat = &app->mat;
    App_MatPopup *popup = &mat->popup;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_ModalSignal signal = {0};
    if (!app_modal_begin(app, &popup->modal, ui_id(ui, S8("popup-material")), &signal)) {
        return;
    }
    app_anchor_fill(app, APP_ANCHOR_MAT_POPUP, APP_MODAL_PAD);
    f32 width = app_modal_width(app, &popup->modal) - 2.0f * APP_MODAL_PAD;
    Mat_PopupIds ids = {
        .type = ui_id(ui, S8("tipo")),
        .link = ui_id(ui, S8("link")),
        .choose = ui_id(ui, S8("escolher")),
        .name = ui_id(ui, S8("nome")),
        .topic = ui_id(ui, S8("topico")),
        .duration = ui_id(ui, S8("duracao")),
        .description = ui_id(ui, S8("descricao")),
    };
    bool open = popup->modal.open;
    // O seletor de arquivo respondeu, e o link digitado assentou (200 ms).
    const App_FileResult *file = app_file_result(app, popup->file_request);
    if (file != nullptr) {
        popup->file_request = 0;
        if (file->status == APP_FILE_CHOSEN && open) {
            ui_text_edit_set(&popup->link, file->path);
            popup->errors[APP_MAT_FIELD_LINK] = (Str8) {0};
            mat_popup_recognize(app, true);
        }
    }
    if (popup->link_due_us != 0) {
        if (app->time_us >= popup->link_due_us) {
            mat_popup_recognize(app, true);
        } else {
            app_wake_at(app, popup->link_due_us);
        }
    }
    if (open && signal.escape) {
        mat_popup_request_close(app);
    } else if (open && signal.scrim_clicked && !popup->confirm && !mat_popup_dirty(popup)) {
        mat_popup_close(app); // com mudanças, o clique no véu não faz nada
    }

    // Cabeçalho: o título e o ×.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(MAT_POPUP_HEAD)})
    {
        app_text_fit(app, popup->editing ? S8("Editar material") : S8("Cadastrar material"),
                     &app->text.modal_title, 0.0f, 16.0f);
        App_Button close = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_XMARK],
            .icon_size = 14.0f,
            .box = app_place(width - 24.0f, -8.0f, MAT_CONTROL, MAT_CONTROL),
            .flags = UI_NODE_ABSOLUTE,
            .tip = S8("Fechar"),
            .tip_hint = S8("Esc"),
        };
        close.box.radius = ui_corners_all(8.0f);
        if (app_button(app, ui_id(ui, S8("fechar")), &close).clicked && open) {
            mat_popup_request_close(app);
        }
    }

    // Corpo: rola entre o cabeçalho e o rodapé quando a caixa não cabe na janela, com réguas nas
    // bordas do lado em que há conteúdo escondido.
    f32 body = mat_popup_body_height(app, popup);
    f32 room = app->layout.height - 2.0f * APP_MODAL_MARGIN - 2.0f * APP_MODAL_PAD -
               MAT_POPUP_HEAD - MAT_POPUP_FOOT;
    f32 visible = MAX(80.0f, MIN(body, room));
    UI_Id scroll_id = ui_id(ui, S8("corpo"));
    bool submit = false;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(visible)})
    {
        // O rolável entra na folga da direita: o polegar fica a 9 dp da borda da caixa, fora dos
        // campos.
        UI_NODE(ui, scroll_id, UI_NODE_SCROLL_Y | UI_NODE_ABSOLUTE,
                &(UI_Style) {.width = ui_fixed(width + APP_MODAL_PAD - 5.0f),
                             .height = ui_fixed(visible)})
        {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(body)})
            {
                submit = mat_popup_fields(app, &ids, width);
            }
        }
        UI_Scroll scroll = ui_scroll(ui, scroll_id);
        f32 edge = width + 2.0f * APP_MODAL_PAD - 2.0f;
        if (scroll.offset > 0.5f) {
            app_rect(app, 1.0f - APP_MODAL_PAD, 0.0f, edge, 1.0f, theme->divider, 0.0f);
        }
        if (body > visible && scroll.offset < scroll.max - 0.5f) {
            app_rect(app, 1.0f - APP_MODAL_PAD, visible - 1.0f, edge, 1.0f, theme->divider, 0.0f);
        }
    }

    // Rodapé: a troca com a confirmação sai por alfa e entra por alfa, em sequência (rápido +
    // rápido). Só a camada do estado atual age; a que sai é só desenho.
    f32 swap = 1.0f;
    if (popup->confirm_serial > 0) {
        UI_Id key = hash_u64(ui_id(ui, S8("rodape")) ^ (u64) popup->confirm_serial);
        swap = ui_anim_f32_from(
            ui, key, APP_PROP_ENTER, 0.0f, 1.0f,
            (UI_Motion) {.duration_ms = 2u * UI_DURATION_FAST, .curve = UI_CURVE_LINEAR});
    }
    bool first_half = swap < 0.5f;
    bool show_confirm = first_half ? !popup->confirm : popup->confirm;
    f32 alpha = first_half ? 1.0f - swap * 2.0f : swap * 2.0f - 1.0f;
    bool active = open && show_confirm == popup->confirm;
    bool save = false;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(MAT_POPUP_FOOT)})
    {
        UI_Style layer = {.width = ui_grow(1.0f), .height = ui_grow(1.0f), .fade = 1.0f - alpha};
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &layer)
        {
            if (show_confirm) {
                mat_popup_footer_confirm(app, width, active);
            } else {
                save = mat_popup_footer_form(app, width, active);
            }
        }
    }
    if ((submit || popup->save_requested) && !popup->confirm) {
        save = true;
        popup->keyboard = true;
    }
    popup->save_requested = false;
    if (save && open && popup->modal.open && !popup->confirm) {
        App_MatField invalid = mat_popup_save(app);
        if (invalid != APP_MAT_FIELD_COUNT) {
            popup->focus_field = (u8) (invalid + 1u); // no próximo quadro, no primeiro inválido
        }
    }
    app_modal_end(app);
}

// Fecha o popup sem perguntar (quem chama sabe que nada do dono se perde: o tutorial).
static void material_popup_dismiss(App *app) { app_modal_close(app, &app->mat.popup.modal); }
