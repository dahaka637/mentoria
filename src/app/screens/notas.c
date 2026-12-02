// notas.c — a aba Notas (docs/design-visual.md, "Notas"): a lista das notas do cargo ativo e a
// leitura de uma nota. Os dados vêm do banco (db_load_notes, db_load_note); o dono lê, marca como
// revisada (com o Desfazer do aviso) e favorita. Também mostra, no lugar da lista, um documento
// solto (app_show_document: capturas e testes do renderizador). Aqui ficam as medidas, os estilos,
// os dados e os textos que as duas telas dividem; cada tela é uma parte:
//
//   notas_lista.c    a lista: seção por matéria, o tópico como subtítulo de grupo, uma linha por
//                    nota, a busca, os cliques e o teclado (a tabela de linhas App_NoteRow);
//   notas_leitura.c  a leitura: o cabeçalho, o sumário à esquerda, o texto pelo renderizador de
//                    documento (app_doc*.c) e o painel (revisão, itens do edital, versões).
//
// Tempo de leitura: as palavras do markdown, contadas pelo banco (sequências sem espaço com ao
// menos uma letra ou um algarismo, acentuadas inclusive: "##", "-", "|", "·", "×" e "—" sozinhos
// não contam) a 200 por minuto, arredondado, no mínimo 1 min.

static constexpr f32 APP_NOTE_MEASURE =
    760.0f; // a medida mínima da leitura (~80 caracteres) e a do documento solto
static constexpr f32 NOTES_MEASURE_MAX = 1160.0f; // a medida máxima: o texto não passa disso
static constexpr f32 NOTES_GUTTER = 56.0f;        // do texto ao sumário e ao painel
static constexpr f32 NOTES_LIST_WIDTH = 2400.0f;  // a lista ocupa a coluna inteira (até 2400)

#define NOTES_WORDS_PER_MINUTE 200u
#define NOTES_ROW              66.0f   // a linha da nota: ícone, título e uma linha de metadado
#define NOTES_GROUP_H          50.0f   // o cabeçalho de um assunto (como no Edital)
#define NOTES_NOTE_X           44.0f   // a nota, recuada sob a pasta do assunto
#define NOTES_CONTROL          32.0f   // a estrela
#define NOTES_STICKY_TOP       32.0f   // as colunas da leitura param a 32 dp do topo da janela
#define NOTES_TOC_ROW          36.0f   // linha do sumário (o mínimo: o título longo quebra)
#define NOTES_WIDE             1600.0f // coluna a partir da qual: sumário e painel de 280
// Sumário e painel de 240 a partir da coluna que comporta a medida mínima e os dois com os vãos (em
// 1300, sobravam 30 dp de cada lado, não os 56 de NOTES_GUTTER); abaixo, os dois sob o título.
#define NOTES_MEDIUM (APP_NOTE_MEASURE + 2.0f * (240.0f + NOTES_GUTTER)) // 1352

enum : u32 {
    NOTES_PROP_STAR = 140,
};

// ---- Estilos -----------------------------------------------------------------------------------

typedef struct Notes_Styles {
    UI_TextStyle label;      // "Nesta nota", "Revisão", "No edital", "Versões"
    UI_TextStyle toc;        // título de nível 2 no sumário
    UI_TextStyle toc_small;  // de nível 3
    UI_TextStyle path;       // o caminho no edital, acima do título
    UI_TextStyle title;      // título da nota (Literata 36pt 40, quebra)
    UI_TextStyle subtitle;   // a linha fina (Literata Italic 20, quebra)
    UI_TextStyle facts;      // "Resumo de revisão · ~2 min de leitura · Atualizada hoje…" (quebra)
    UI_TextStyle meta;       // as datas das versões e das revisões (quebra)
    UI_TextStyle panel;      // texto do painel (quebra)
    UI_TextStyle panel_link; // nome do item do edital no painel
    UI_TextStyle version;    // "v3"
} Notes_Styles;

static UI_TextStyle notes_wrapped(UI_TextStyle style, f32 line)
{
    style.ellipsis = false;
    style.wrap = UI_WRAP_WORDS;
    style.line_height = line / font_vmetrics(style.font, style.size).line_height;
    return style;
}

static Notes_Styles notes_styles(const App *app)
{
    const App_Fonts *f = &app->fonts;
    const App_Theme *t = app->theme;
    Notes_Styles s = {
        // A escala do app (havia 12,5 e 13,5): o rótulo 12, o metadado 13 e o apoio 14.
        .label = app_text_style(f->medium, 12.0f, t->text_muted),
        .toc = app_text_style(f->regular, 14.0f, t->text_muted),
        .toc_small = app_text_style(f->regular, 13.0f, t->text_muted),
        .path = app_text_style(f->regular, 13.0f, t->text_muted),
        .title = notes_wrapped(app_text_style(f->serif, 40.0f, t->text), 48.0f),
        .subtitle = notes_wrapped(app_text_style(f->read_italic, 20.0f, t->text_muted), 28.0f),
        .facts = notes_wrapped(app_text_style(f->regular, 14.0f, t->text_muted), 21.0f),
        .meta = notes_wrapped(app_text_style(f->regular, 13.0f, t->text_muted), 19.0f),
        .panel = notes_wrapped(app_text_style(f->regular, 14.0f, t->text_muted), 21.0f),
        .panel_link = app_text_style(f->regular, 14.0f, t->text),
        .version = notes_wrapped(app_text_style(f->medium, 13.0f, t->text), 19.0f),
    };
    return s;
}

// ---- Dados --------------------------------------------------------------------------------------

static u32 notes_minutes(u32 words)
{
    return MAX(1u, (words + NOTES_WORDS_PER_MINUTE / 2u) / NOTES_WORDS_PER_MINUTE);
}

// O índice de sessão da nota `key` (App_State.note), criado na primeira vez que ela é aberta.
static i32 notes_slot(App *app, Str8 key)
{
    App_Notes *n = &app->notes;
    for (App_NoteOpen *o = n->opened; o != nullptr; o = o->next) {
        if (str8_equal(o->key, key)) {
            return o->index;
        }
    }
    App_NoteOpen *o = PUSH_STRUCT(n->keep_arena, App_NoteOpen);
    *o = (App_NoteOpen) {
        .next = n->opened,
        .index = n->opened_count++,
        .key = str8_copy(n->keep_arena, key),
    };
    n->opened = o;
    return o->index;
}

// As notas do filtro "Notas sobre" (o item em about_item), no passo de dados. Em falha, o filtro
// fica, sem notas, e a lista diz que não pôde ler, com "Tentar de novo" (o filtro saía calado, e
// quem veio do Edital via o acervo inteiro como se fossem as do tópico).
static void notes_load_about(App *app)
{
    App_Notes *n = &app->notes;
    n->about_load = false;
    n->about_error = (Str8) {0};
    Str8 *keys = nullptr;
    u32 count = 0;
    Str8 error = {0};
    if (app->db == nullptr ||
        !db_load_item_notes(app->db, app->frame_arena, n->about_item, &keys, &count, &error)) {
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        n->about_error =
            str8_copy(n->about_arena, error.len > 0 ? error : S8("o banco não está disponível"));
        n->about_count = 0;
        return;
    }
    n->about_hashes = PUSH_ARRAY_NO_ZERO(n->about_arena, u64, MAX(count, 1u));
    for (u32 i = 0; i < count; i++) {
        n->about_hashes[i] = hash_str8(keys[i], 0);
    }
    n->about_count = count;
}

// Abre a lista de Notas só com as notas ligadas ao item `item` (`name`, o nome dele no edital): o
// ícone de nota das linhas do Edital. A busca e os filtros saem (não podem esconder o destino); as
// categorias delas aparecem abertas, e "Ver todas" desfaz o filtro.
static void notes_open_about(App *app, Str8 item, Str8 name)
{
    App_Notes *n = &app->notes;
    arena_clear(n->about_arena);
    n->about_item = str8_copy(n->about_arena, item);
    n->about_name = str8_copy(n->about_arena, name);
    n->about_hashes = nullptr;
    n->about_count = 0;
    n->about_load = true;
    app_search_clear(&n->search);
    if (n->filter_ready) {
        n->filter.selected = 0;
    }
    if (n->state_ready) {
        n->state.selected = 0;
    }
    n->list_scroll_dp = 0.0f;
    n->stop = 0;
    app_navigate(app, APP_SCREEN_NOTAS, -1, APP_ENTER_OPEN);
}

// Tira o filtro "Notas sobre" (o "Ver todas").
static void notes_clear_about(App *app)
{
    App_Notes *n = &app->notes;
    arena_clear(n->about_arena);
    n->about_item = (Str8) {0};
    n->about_name = (Str8) {0};
    n->about_hashes = nullptr;
    n->about_count = 0;
    n->about_load = false;
    app_request_frame(app);
}

void app_open_note(App *app, Str8 key)
{
    ASSERT(app != nullptr);
    if (key.len == 0) {
        return;
    }
    app->next.screen = APP_SCREEN_NOTAS;
    app->next.note = notes_slot(app, key);
    app->next.from_note = false;
    app->next_enter = APP_ENTER_OPEN;
}

static void notes_index(App *app);

// Lê a lista do cargo ativo, com as palavras de cada nota. Em falha, `error` diz o motivo (a tela o
// mostra).
static void notes_load_list(App *app)
{
    App_Notes *n = &app->notes;
    arena_clear(n->arena);
    n->list = (Db_NoteList) {0};
    n->words = nullptr;
    n->materia_of = nullptr;
    n->counts = nullptr;
    n->materia_first = nullptr;
    n->materia_end = nullptr;
    n->card_alive = nullptr;
    n->key_hash = nullptr;
    n->title_lines = nullptr;
    n->group_lines = nullptr;
    n->group_count = nullptr;
    n->lines_width = 0.0f;
    n->index = nullptr;
    n->match = nullptr;
    n->match_valid = false;
    n->error = (Str8) {0};
    n->loaded = true;
    n->row_count = 0; // a tabela apontava para a carga anterior
    if (app->db == nullptr || !app->has_cargo) {
        return;
    }
    Str8 error = {0};
    if (!db_load_notes(app->db, n->arena, &n->list, &error)) {
        n->list = (Db_NoteList) {0};
        if (error.len > 0) {
            n->error = error;
            LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        }
        return;
    }
    n->words = PUSH_ARRAY(n->arena, u32, n->list.note_count + 1u);
    for (u32 i = 0; i < n->list.note_count; i++) {
        n->words[i] = n->list.notes[i].words; // contadas pelo banco, no resumo (Db_NoteSummary)
    }
    notes_index(app);
}

// A linha fina da nota: a chave "subtitulo" do front matter (brain/API/conteudo/markdown.md), uma
// linha, sem as aspas em volta; vazia se não há.
static Str8 notes_front_subtitle(const App_Doc *doc)
{
    const Md_Node *first = doc->md.root != nullptr ? doc->md.root->first : nullptr;
    if (first == nullptr || first->type != MD_FRONT_MATTER) {
        return (Str8) {0};
    }
    Str8 yaml = first->text;
    Str8 key = S8("subtitulo:");
    for (u64 begin = 0; begin < yaml.len;) {
        u64 end = str8_find(yaml, S8("\n"), begin);
        Str8 line = str8_substr(yaml, begin, end);
        begin = end + 1;
        if (str8_starts_with(line, key)) {
            Str8 value = str8_trim(str8_skip(line, key.len));
            if (value.len >= 2 && (value.data[0] == '"' || value.data[0] == '\'') &&
                value.data[value.len - 1] == value.data[0]) {
                value = str8_substr(value, 1, value.len - 1);
            }
            return value;
        }
    }
    return (Str8) {0};
}

// Lê a nota `index` (App_State.note) inteira e prepara o documento dela (de novo só quando a nota
// ou a versão mudou: o aberto dos recolhíveis e a composição ficam).
static void notes_load_note(App *app, i32 index)
{
    App_Notes *n = &app->notes;
    i32 version = n->open == index && n->doc != nullptr ? n->note.summary.version : 0;
    arena_clear(n->note_arena);
    n->note = (Db_Note) {0};
    n->note_error = (Str8) {0};
    n->subtitle = (Str8) {0};
    n->open = index;
    App_NoteOpen *slot = app_note_slot(app, index);
    Str8 error = {0};
    if (app->db == nullptr || slot == nullptr ||
        !db_load_note(app->db, n->note_arena, slot->key, &n->note, &error)) {
        n->note = (Db_Note) {0};
        n->note_error = error.len > 0 ? error : S8("A nota não foi encontrada.");
        LOG_WARN("%.*s", (int) n->note_error.len, (const char *) n->note_error.data);
        app_doc_close(n->doc);
        n->doc = nullptr;
        return;
    }
    const Db_NoteSummary *s = &n->note.summary;
    n->note_words = s->words; // contadas pelo banco (palavras(), db_nota.c)
    if (n->doc == nullptr || s->version != version) {
        app_doc_close(n->doc);
        Str8 key = str8_fmt(app->frame_arena, "nota:%.*s/%d", (int) s->key.len,
                            (const char *) s->key.data, s->version);
        n->doc = app_doc_open(app, key, n->note.markdown, n->note.images, n->note.image_count,
                              APP_DOC_SKIP_TITLE);
    }
    n->subtitle = str8_copy(n->note_arena, notes_front_subtitle(n->doc));
}

// Registra que o dono abriu a nota `key` (db_mark_note_opened: a primeira e a última abertura, que
// não entram no diário). Sem relógio, não registra; o banco ocupado põe na fila.
static void notes_mark_opened(App *app, Str8 key)
{
    Str8 now = app_now_iso(app);
    if (app->db == nullptr || now.len == 0) {
        return;
    }
    App_Write write = {
        .kind = APP_WRITE_NOTE_OPENED, .domain = DB_DOMAIN_COUNT, .text = {key, now}};
    Str8 error = {0};
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data); // a tela não depende dela
    }
}

// Relê o que a tela vai mostrar: na primeira vez, quando uma nota mudou (um agente importou notas,
// outra tela revisou) e depois de uma gravação desta tela que pede a lista de novo (`stale` da
// aba). Abrir uma nota registra a leitura (db_mark_note_opened: aberta não é revisada).
static void notes_prepare(App *app, bool entering, bool stale)
{
    App_Notes *n = &app->notes;
    // Entrar (abrir uma nota, voltar à lista) não relê: as gerações dizem quando o banco mudou.
    (void) entering;
    bool reload = n->stale || stale;
    if (!n->loaded || reload) {
        notes_load_list(app);
    }
    if (n->about_item.len > 0 && (n->about_load || reload)) {
        notes_load_about(app);
    }
    i32 index = app->state.note;
    if (index >= 0 && (n->open != index || reload)) {
        bool opening = n->open != index;
        notes_load_note(app, index);
        if (opening && n->note_error.len == 0) {
            notes_mark_opened(app, n->note.summary.key);
        }
    }
    n->stale = false;
}

// As cópias em memória do resumo da nota `key` (a da lista e a da nota aberta): até duas.
static u32 notes_summaries(App *app, Str8 key, Db_NoteSummary *out[2], Arena *arenas[2])
{
    App_Notes *n = &app->notes;
    u32 count = 0;
    for (u32 i = 0; i < n->list.note_count && count == 0; i++) {
        if (str8_equal(n->list.notes[i].key, key)) {
            arenas[count] = n->arena;
            out[count++] = &n->list.notes[i];
        }
    }
    if (n->open >= 0 && n->note_error.len == 0 && str8_equal(n->note.summary.key, key)) {
        arenas[count] = n->note_arena;
        out[count++] = &n->note.summary;
    }
    return count;
}

// Favorita ou desfavorita a nota `key`: grava no banco e só então muda a memória (em falha, o
// aviso diz o motivo).
static void notes_set_favorite(App *app, Str8 key, bool favorite)
{
    Str8 now = app_now_iso(app);
    if (favorite && now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: a nota não foi favoritada."));
        return;
    }
    // A estrela desta nota ainda espera o banco: a memória mostra o que está gravado, e um clique
    // agora calcularia de novo a mesma intenção (ligar duas vezes, em vez de ligar e desligar). Ela
    // espera a primeira gravar.
    if (app_writes_has(app, APP_WRITE_NOTE_FAVORITE, key)) {
        app_notice_icon(app,
                        S8("A favorita desta nota ainda está sendo gravada (o banco está em uso "
                           "por outro programa): tente de novo assim que ele liberar."),
                        APP_ICON_HOURGLASS);
        return;
    }
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_NOTE_FAVORITE,
                       .domain = DB_DOMAIN_NOTA,
                       .text = {key, now},
                       .flag = favorite};
    App_WriteResult result = app_write(app, &write, &error);
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error);
        }
        return;
    }
    app_wrote(app, DB_DOMAIN_NOTA, APP_SCREEN_NOTAS);
    Db_NoteSummary *copies[2] = {0};
    Arena *arenas[2] = {0};
    u32 count = notes_summaries(app, key, copies, arenas);
    for (u32 i = 0; i < count; i++) {
        copies[i]->favorite_at = favorite ? str8_copy(arenas[i], now) : (Str8) {0};
    }
}

static bool notes_undo_active(const App *app)
{
    return app->undo.kind == APP_UNDO_REVIEW_NOTE && app->time_us < app->undo.expires_us;
}

// "Marcar como revisada" na nota aberta: grava a revisão da versão mostrada e só então muda a
// memória; o aviso traz o Desfazer (Ctrl+Z) por APP_UNDO_US.
// A nota já foi revisada no dia de estudo de hoje (uma revisão por dia: o botão vira "Desmarcar").
static bool notes_reviewed_today(const App *app, const Db_NoteSummary *summary)
{
    return summary->review_count > 0 &&
           app_date_study_day_of(summary->last_review_at, app->day_turn) == app->today;
}

// Revisada hoje e na versão de agora: a revisão de hoje vale. Se a nota mudou depois dela (o agente
// importou outra versão no mesmo dia), não: a mudança prevalece sobre a data (o painel dizia
// "Revisada hoje" de uma versão que o dono não leu).
static bool notes_reviewed_today_current(const App *app, const Db_NoteSummary *summary)
{
    return notes_reviewed_today(app, summary) && summary->reviewed_version >= summary->version;
}

static void notes_mark_reviewed(App *app)
{
    App_Notes *n = &app->notes;
    Db_NoteSummary *summary = &n->note.summary;
    if (notes_reviewed_today_current(app, summary) ||
        app_writes_has(app, APP_WRITE_NOTE_REVIEWED, summary->key)) {
        // Uma revisão por dia: o segundo clique não soma outra, nem com a primeira ainda esperando
        // o banco (a troca de versão enfileirava apagar, marcar, apagar).
        return;
    }
    Str8 now = app_now_iso(app);
    if (now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: a revisão não foi gravada."));
        return;
    }
    // A revisão de hoje de uma versão anterior dá lugar à da versão atual, na mesma gravação
    // (continua uma por dia; uma falha não apaga a de antes).
    bool replace = notes_reviewed_today(app, summary);
    Str8 since = replace ? app_date_study_day_start(app->frame_arena, app->today, app->day_turn)
                         : (Str8) {0};
    i64 id = 0;
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_NOTE_REVIEWED,
                       .domain = DB_DOMAIN_NOTA,
                       .text = {summary->key, now, since},
                       .number = summary->version};
    if (app->writes.count > 0) {
        app_writes_push(app, &write); // atrás das outras (sem Desfazer: a lista relê ao gravar)
        return;
    }
    if (!db_replace_note_review(app->db, app->frame_arena, summary->key, summary->version, now,
                                since, &id, &error)) {
        if (!app_write_defer(app, &write)) {
            app_notice(app, error);
        }
        return;
    }
    // A tela relê (a conta das matérias e o histórico da nota acompanham; o documento fica, porque
    // a versão é a mesma); a memória muda já, para o painel responder no clique (o cartão seguia
    // com a conta de antes).
    app_wrote(app, DB_DOMAIN_NOTA, -1);
    i32 version = summary->version;
    Db_NoteSummary *copies[2] = {0};
    Arena *arenas[2] = {0};
    u32 count = notes_summaries(app, summary->key, copies, arenas);
    if (replace) {
        // A troca não tem Desfazer (ele apagaria a nova sem devolver a de antes): o "Desmarcar a
        // revisão de hoje" continua no painel.
        for (u32 i = 0; i < count; i++) {
            copies[i]->last_review_at = str8_copy(arenas[i], now);
            copies[i]->reviewed_version = version;
        }
        app_notice(app, S8("Nota marcada como revisada"));
        return;
    }
    arena_clear(app->undo_arena);
    app->undo = (App_Undo) {
        .kind = APP_UNDO_REVIEW_NOTE,
        .expires_us = app->time_us + APP_UNDO_US,
        .note = str8_copy(app->undo_arena, summary->key),
        .review_id = id,
        .last_review_at = str8_copy(app->undo_arena, summary->last_review_at),
        .reviewed_version = summary->reviewed_version,
    };
    for (u32 i = 0; i < count; i++) {
        copies[i]->review_count++;
        copies[i]->last_review_at = str8_copy(arenas[i], now);
        copies[i]->reviewed_version = version;
    }
    app_notice(app, S8("Nota marcada como revisada"));
    app->notice_until_us = app->undo.expires_us;
    app->notice_icon = APP_ICON_CIRCLE_CHECK;
    app->notice_undo = true;
    app->notice_undo_screen = APP_SCREEN_NOTAS;
}

// Desfaz a última revisão: apaga o registro e devolve à memória o que a nota mostrava antes.
// "Desmarcar a revisão de hoje" (desfazer uma marcação acidental a qualquer hora do dia): apaga as
// revisões de hoje da nota aberta, um clique a mais inclusive, e relê a lista e a nota no próximo
// quadro.
static void notes_unmark_today(App *app)
{
    App_Notes *n = &app->notes;
    Str8 since = app_date_study_day_start(app->frame_arena, app->today, app->day_turn);
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_NOTE_UNREVIEWED,
                       .domain = DB_DOMAIN_NOTA,
                       .text = {n->note.summary.key, since}};
    App_WriteResult result = app_write(app, &write, &error);
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error);
        }
        return;
    }
    app_wrote(app, DB_DOMAIN_NOTA, -1);
    if (app->undo.kind == APP_UNDO_REVIEW_NOTE) { // o Desfazer da marcação já não vale
        app->undo = (App_Undo) {0};
        app->notice_undo = false;
        arena_clear(app->undo_arena);
    }
    n->stale = true;
    app_notice(app, S8("Revisão de hoje desmarcada"));
    app_request_frame(app);
}

static void notes_review_undo(App *app)
{
    App_Undo undo = app->undo;
    Str8 error = {0};
    App_Write write = {
        .kind = APP_WRITE_NOTE_UNDO_REVIEW, .domain = DB_DOMAIN_NOTA, .number = undo.review_id};
    App_WriteResult result = app_write(app, &write, &error);
    bool ok = result == APP_WRITE_OK;
    app->undo = (App_Undo) {0};
    app->notice = (Str8) {0}; // o aviso do Desfazer sai junto
    app->notice_undo = false;
    if (ok) {
        app_wrote(app, DB_DOMAIN_NOTA, -1); // a tela relê, como na marcação
        Db_NoteSummary *copies[2] = {0};
        Arena *arenas[2] = {0};
        u32 count = notes_summaries(app, undo.note, copies, arenas);
        for (u32 i = 0; i < count; i++) {
            copies[i]->review_count =
                copies[i]->review_count > 0 ? copies[i]->review_count - 1u : 0u;
            copies[i]->last_review_at = str8_copy(arenas[i], undo.last_review_at);
            copies[i]->reviewed_version = undo.reviewed_version;
        }
    }
    arena_clear(app->undo_arena);
    if (result == APP_WRITE_FAILED) {
        app_notice(app, error);
    }
}

// ---- Textos ------------------------------------------------------------------------------------

// "18/11" (de outro ano: "18/11/2025").
static Str8 notes_day(App *app, App_DateTime date)
{
    if (app->local_valid && date.year == app->local.year) {
        return str8_fmt(app->frame_arena, "%02d/%02d", date.day, date.month);
    }
    return str8_fmt(app->frame_arena, "%02d/%02d/%04d", date.day, date.month, date.year);
}

static bool notes_is_today(const App *app, App_DateTime date)
{
    return app->local_valid && date.year == app->local.year && date.month == app->local.month &&
           date.day == app->local.day;
}

// Na lista: "hoje" ou "18/11" (de outro ano: "18/11/2025"); vazio se não é um instante.
static Str8 notes_when(App *app, Str8 at)
{
    App_DateTime date = {0};
    if (!app_datetime_parse_iso(at, &date)) {
        return (Str8) {0};
    }
    return notes_is_today(app, date) ? S8("hoje") : notes_day(app, date);
}

// "pelo Claude", "pelo Codex", "pelo Gemini", "por você".
static Str8 notes_by(Str8 author)
{
    if (str8_equal(author, S8("claude"))) {
        return S8("pelo Claude");
    }
    if (str8_equal(author, S8("codex"))) {
        return S8("pelo Codex");
    }
    if (str8_equal(author, S8("gemini"))) {
        return S8("pelo Gemini");
    }
    return S8("por você");
}

static const Db_NoteType *notes_type(const App *app, Str8 key)
{
    for (u32 i = 0; i < app->notes.list.type_count; i++) {
        if (str8_equal(app->notes.list.types[i].key, key)) {
            return &app->notes.list.types[i];
        }
    }
    return nullptr;
}

static Str8 notes_type_name(const App *app, Str8 key)
{
    const Db_NoteType *type = notes_type(app, key);
    return type != nullptr ? type->name : key;
}

// ---- Peças das duas telas -----------------------------------------------------------------------

// A estrela (fantasma de 32 dp em x, y): cheia e amarela na favorita; vazia só no hover e no foco
// da linha, ou sempre com `show`.
static void notes_star(App *app, UI_Id id, f32 x, f32 y, bool favorite, bool show, bool focusable)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal s = ui_signal(ui, id);
    bool visible = favorite || show || s.focused;
    f32 shown =
        ui_anim_f32(ui, id, NOTES_PROP_STAR, visible ? 1.0f : 0.0f, app_hover_motion(visible));
    UI_Style box = app_place(x, y, NOTES_CONTROL, NOTES_CONTROL);
    box.radius = ui_corners_all(8.0f);
    box.background = app_veil(app, id, s.hovered, s.pressed && s.hovered);
    box.fade = 1.0f - shown;
    u32 flags = UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | (focusable ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, id, flags, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_SWITCH,
                                        .name = S8("Favorita"),
                                        .states = favorite ? (u16) UI_SEM_CHECKED : 0});
        Color color = favorite ? theme->warn : (s.hovered ? theme->text : theme->text_muted);
        app_icon(app, app->icons[favorite ? APP_ICON_STAR_SOLID : APP_ICON_STAR], 13.0f,
                 ui_anim_color(ui, id, APP_PROP_ICON, color, app_hover_motion(s.hovered)),
                 NOTES_CONTROL * 0.5f, NOTES_CONTROL * 0.5f);
        app_tip(app, id, s.hovered, APP_TIP_BELOW, NOTES_CONTROL, NOTES_CONTROL, 8.0f,
                favorite ? S8("Tirar das favoritas") : S8("Favoritar"), (Str8) {0});
    }
}

#include "notas_lista.c"
#include "notas_leitura.c"

// ---- Tela --------------------------------------------------------------------------------------

static void screen_notas(App *app)
{
    if (app->preview != nullptr && app->state.note < 0) {
        // Um documento solto (app_show_document), centrado numa coluna de leitura de 640 dp.
        UI_State *ui = app->ui;
        UI_Style row = {.width = ui_grow(1.0f), .align_x = UI_ALIGN_CENTER};
        UI_NODE(ui, 0, 0, &row)
        {
            f32 width = MIN(APP_NOTE_MEASURE, app->layout.column);
            (void) app_doc_view(app, app->preview, ui_id(ui, S8("documento")), width,
                                app->content_id); // o contêiner rolável desta tela
        }
        return;
    }
    if (app->state.note >= 0) {
        notes_reading(app);
    } else {
        notes_list(app);
    }
}

// ---- Ganchos da tela (App_ScreenInfo) ----------------------------------------------------------

static void notas_load(App *app, bool entering, bool stale)
{
    if (app->preview != nullptr && app->state.note < 0) {
        return; // um documento solto (app_show_document), fora do banco
    }
    notes_prepare(app, entering, stale);
}

// Na leitura, Esc é sempre "voltar" (precedência sobre a UI: ui.h); na lista, as setas.
static bool notas_input(App *app, const InputEvent *event)
{
    if (event->kind != INPUT_EVENT_KEY_DOWN) {
        return false;
    }
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods == 0 && event->key == KEY_ESCAPE && app_in_materia(&app->state)) {
        app_go_back(app, app_focus_visible(app), true);
        return true;
    }
    if (mods == 0 && event->key == KEY_ESCAPE && app_search_text(&app->notes.search).len > 0) {
        app_search_clear(&app->notes.search); // Esc limpa a busca, como em Materiais
        return true;
    }
    return notas_handle_key(app, event);
}

static bool notas_undo(App *app, bool apply)
{
    bool active = notes_undo_active(app);
    if (active && apply) {
        notes_review_undo(app);
    }
    return active;
}

// O edital relido: as linhas guardavam o índice da matéria, e o filtro também (pela chave); outro
// edital volta à lista (as notas abertas eram do outro).
static void notas_invalidate(App *app, const i32 *map, u32 old_count, bool switched)
{
    App_Notes *n = &app->notes;
    n->row_count = 0;
    n->stop = 0;
    n->stale = true; // a matéria de cada nota e as contas vêm do edital que saiu
    i32 filter = n->filter_ready ? n->filter.selected - 1 : -1;
    if (filter >= 0) {
        n->filter.selected = (u32) filter < old_count && map[filter] >= 0 ? map[filter] + 1 : 0;
    }
    if (switched) {
        app->state.note = -1;
        app->next.note = -1;
        n->open = -1;
    }
}

// Fecha a leitura de uma nota (volta à lista): pela navegação, com a tela à vista; senão, só o
// estado (a tela volta na lista).
static void notes_close_reading(App *app)
{
    if (app->state.screen == APP_SCREEN_NOTAS) {
        app_navigate(app, APP_SCREEN_NOTAS, -1, APP_ENTER_BACK);
    } else {
        app->state.note = -1;
    }
}

static void notas_destroy(App *app)
{
    App_Notes *n = &app->notes;
    app_doc_close(n->doc);
    n->doc = nullptr;
    arena_destroy(n->rows_arena);
    arena_destroy(n->about_arena);
    arena_destroy(n->keep_arena);
    arena_destroy(n->note_arena);
    arena_destroy(n->arena);
}
