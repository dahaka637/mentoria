// test_discursivas_app.c — as discursivas na aba Questões, com o edital real e as discursivas de
// exemplo (tests/dados/discursivas-exemplo.json) num banco ":memory:": a aba Discursivas e o
// filtro, abrir de outra tela e voltar a ela, escrever na folha e enviar (as linhas gravadas são as
// que a folha quebrou, e o relógio conta), a formatação que vai com a resposta, o rascunho que
// sobrevive a sair e voltar, a curta conferida na
// hora (certa, e a errada esperando o agente), o "Pedir correção" (o pedido pronto com o id), a
// correção que chega de outro processo com a página aberta, os grifos e o link do documento que
// escolhe um apontamento, e as telas em vários tamanhos e nos dois temas.
//
// Lê internos (App.disc, App.quest) graças ao build em unidade única.

#include "base/base.c"
#include "markdown/markdown.c"
#include "db/db.c"
#include "png/png.c"
#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c"
#include "svg/svg.c"
#include "render/render.c"
#include "jpeg/jpeg.c"
#include "import/import.c" // o pedido de análise (Configurações)
#include "ui/ui.c"
#include "app/app.c"

#include "test.h"

#include <stdlib.h> // getenv
#include <unistd.h> // getpid

static const u8 TD_EDITAL[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const u8 TD_DISCURSIVAS[] = {
#embed "dados/discursivas-exemplo.json"
};
static const u8 TD_TREINO[] = {
#embed "dados/questoes-treino.json"
};
static const u8 TD_BATERIA_MISTA[] = {
#embed "dados/bateria-mista.json"
};
static const u8 TD_SIMULADO_MISTO[] = {
#embed "dados/simulado-misto.json"
};

#define TD_START_US   5000000u
#define TD_FRAME_US   16667u
#define TD_MAX_EVENTS 16

typedef struct TD {
    App *app;
    Db *db;
    Arena *arena;
    Bitmap target;
    InputEvent events[TD_MAX_EVENTS];
    u32 event_count;
    Input input;
    u64 time_us;
    App_DateTime local; // a data e a hora dos quadros (o limite de um simulado)
    bool changed;       // o próximo quadro diz ao app que outro processo gravou
    App_FrameOutput output;
} TD;

// O banco de um teste em arquivo (o agente grava nele por outra conexão, como a ferramenta).
static Str8 td_temp_path(Arena *arena)
{
    const char *dir = getenv("TMPDIR");
    return str8_fmt(arena, "%s/concurseiro-test-discursivas-app-%d.db",
                    dir != nullptr && dir[0] != '\0' ? dir : "/tmp", (int) getpid());
}

static void td_remove(Arena *arena, Str8 path)
{
    const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        (void) remove(str8_to_cstr(arena, str8_fmt(arena, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
}

static void td_init_at(TD *t, i32 width, i32 height, Str8 path)
{
    *t = (TD) {0};
    t->arena = arena_create(0);
    Str8 error = {0};
    t->db = db_open(t->arena, path, &error);
    ASSERT(t->db != nullptr);
    bool ok =
        db_import_edital(t->db, t->arena, str8(TD_EDITAL, sizeof(TD_EDITAL)), nullptr, &error);
    ASSERT(ok);
    ok = db_import_discursivas(t->db, t->arena, str8(TD_DISCURSIVAS, sizeof(TD_DISCURSIVAS)),
                               S8("2026-11-20 09:00:00"), nullptr, &error);
    ASSERT(ok);
    t->app = app_create(&(App_Config) {.db = t->db});
    ASSERT(t->app != nullptr);
    app_set_reduce_motion(t->app, true);
    t->target = (Bitmap) {.pixels = PUSH_ARRAY(t->arena, u32, (u64) width * (u64) height),
                          .width = width,
                          .height = height,
                          .stride = width};
    t->time_us = TD_START_US;
    t->local = (App_DateTime) {
        .year = 2026, .month = 11, .day = 21, .weekday = 6, .hour = 21, .minute = 10};
}

static void td_init(TD *t, i32 width, i32 height) { td_init_at(t, width, height, S8(":memory:")); }

static void td_free(TD *t)
{
    app_destroy(t->app);
    db_close(t->db);
    arena_destroy(t->arena);
}

static void td_frame(TD *t)
{
    t->input.events = t->events;
    t->input.event_count = t->event_count;
    App_FrameInput frame = {
        .input = &t->input,
        .display_scale = 1.0f,
        .time_us = t->time_us,
        .local = t->local,
        .db_watched = true,
        .db_changed = t->changed,
    };
    app_frame(t->app, &frame, t->target, &t->output);
    t->event_count = 0;
    t->changed = false;
    t->time_us += TD_FRAME_US;
}

static void td_settle(TD *t)
{
    td_frame(t);
    for (u32 i = 0; i < 8 && t->output.animating; i++) {
        td_frame(t);
    }
}

static void td_key(TD *t, Key key, u32 mods)
{
    ASSERT(t->event_count + 2u <= TD_MAX_EVENTS);
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods};
    td_frame(t);
    td_settle(t);
}

static void td_type(TD *t, Str8 text)
{
    ASSERT(t->event_count + 1u <= TD_MAX_EVENTS);
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = text};
    td_frame(t);
    td_settle(t);
}

static Str8 td_stage(TD *t) { return app_questoes_stage(t->app); }

// O mouse em `point` (px) e, com `click`, o clique do botão esquerdo nele.
static void td_mouse(TD *t, V2 point, bool click)
{
    ASSERT(t->event_count + 3u <= TD_MAX_EVENTS);
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = point};
    t->input.mouse_position = point;
    t->input.mouse_inside = true;
    if (click) {
        t->events[t->event_count++] = (InputEvent) {
            .kind = INPUT_EVENT_MOUSE_DOWN, .button = MOUSE_BUTTON_LEFT, .position = point};
        t->events[t->event_count++] = (InputEvent) {
            .kind = INPUT_EVENT_MOUSE_UP, .button = MOUSE_BUTTON_LEFT, .position = point};
    }
    td_frame(t);
    td_settle(t);
}

// O centro do nó `key` (com `index`, o item dele) que a página da discursiva construiu no quadro
// anterior, direto no contêiner da tela: vazio se ele não existe.
static Rect td_node(TD *t, const char *key, i64 index)
{
    UI_Id base = ui_id_in(t->app->content_id, str8_cstr(key));
    return ui_rect(t->app->ui, index >= 0 ? ui_id_with(base, (u64) index) : base);
}

static V2 td_center(Rect r) { return v2((r.x0 + r.x1) * 0.5f, (r.y0 + r.y1) * 0.5f); }

// Todas as linhas de `sql` no banco do teste: colunas por '|', linhas por '\n'.
static Str8 test_rows_td(TD *t, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(t->db->conn, sql, -1, 0, &stmt, nullptr);
    CHECK(rc == SQLITE_OK);
    if (rc != SQLITE_OK) {
        return (Str8) {0};
    }
    Str8List list = {0};
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Str8List row = {0};
        for (int i = 0; i < sqlite3_column_count(stmt); i++) {
            str8_list_push(t->arena, &row, str8_copy(t->arena, db_column_view(stmt, i)));
        }
        str8_list_push(t->arena, &list, str8_list_join(t->arena, &row, S8("|")));
    }
    sqlite3_finalize(stmt);
    return str8_list_join(t->arena, &list, S8("\n"));
}

// Abre a discursiva `key` a partir da tela em que o app está e assenta.
static void td_open(TD *t, const char *key)
{
    app_open_discursive(t->app, str8_cstr(key));
    td_settle(t);
}

// Uma resposta gravada pelo banco (fora da tela), com as linhas dadas.
static i64 td_answer(TD *t, const char *key, Str8 text, const u32 *lines, u32 count)
{
    i64 id = 0;
    Db_Verdict checked = DB_VERDICT_NONE;
    Str8 error = {0};
    bool ok =
        db_discursive_answer_add(t->db, t->arena, str8_cstr(key), 0, text, nullptr, 0, lines, count,
                                 900, S8("2026-11-21 19:00:00"), &id, &checked, &error);
    CHECK(ok);
    return id;
}

// ---- A aba e abrir ------------------------------------------------------------------------------

TEST(test_disc_tab_and_open)
{
    TD t;
    td_init(&t, 1600, 1000);
    td_settle(&t);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    // As discursivas ficam no acervo, contadas como questões (não há mais a aba delas).
    app_open_discursive(t.app, (Str8) {0});
    td_settle(&t);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_QUESTOES);
    CHECK_STR8(td_stage(&t), S8(""));
    App_Quest *q = &t.app->quest;
    CHECK_EQ_INT(q->home.stock_total, 4);
    CHECK_EQ_INT(q->home.essays.total, 3);
    // O tópico da peça: a lista traz as discursivas dele, depois das objetivas (nenhuma aqui).
    i32 materia = -1;
    i32 topic = -1;
    for (u32 m = 0; m < q->home.materia_count && topic < 0; m++) {
        for (u32 k = 0; k < q->home.materias[m].topic_count; k++) {
            if (str8_ends_with(q->home.materias[m].topics[k].item, S8("/licitacoes-contratos"))) {
                materia = (i32) m;
                topic = (i32) k;
            }
        }
    }
    CHECK(topic >= 0);
    q->nav_materia = materia;
    q->act = APP_QUEST_ACT_HOME_TOPIC;
    q->act_arg = topic;
    td_settle(&t);
    CHECK_STR8(td_stage(&t), S8("topico"));
    CHECK_EQ_INT(q->topic_list.count, 0);
    CHECK(q->topic_discs.count >= 1);
    // A peça, sem resposta: a folha, com o foco.
    td_open(&t, "peca-parecer-dispensa");
    CHECK_STR8(td_stage(&t), S8("discursiva-folha"));
    CHECK(t.app->disc.writing);
    CHECK(ui_focus_id(t.app->ui) == disc_sheet_id());
    CHECK_EQ_INT(t.app->disc.d.lines_max, 60);
    // Esc com o campo focado só tira o foco; fora dele, volta ao tópico do acervo.
    td_key(&t, KEY_ESCAPE, 0);
    CHECK_STR8(td_stage(&t), S8("discursiva-folha"));
    td_key(&t, KEY_ESCAPE, 0);
    CHECK_STR8(td_stage(&t), S8("topico"));
    // Uma chave que não existe: a página diz o motivo.
    td_open(&t, "nao-existe");
    CHECK(!t.app->disc.open_ok);
    CHECK(t.app->disc.open_error.len > 0);
    td_free(&t);
}

// ---- A bateria com discursivas ------------------------------------------------------------------

// A bateria mista (migração 42): as objetivas e depois as discursivas na mesma tira; a discursiva
// mostrada é a página dela dentro do resolver (sem o voltar dela), e responder a curta soma nos
// acertos do rodapé; com tudo respondido, o fim mostra a nota parcial (a peça espera a correção).
TEST(test_disc_battery)
{
    TD t;
    td_init(&t, 1600, 1000);
    Str8 error = {0};
    Db_QuestionImportStats stats = {0};
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_TREINO, sizeof(TD_TREINO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_BATERIA_MISTA, sizeof(TD_BATERIA_MISTA)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    td_settle(&t);
    app_open_battery(t.app, S8("bateria-mista-contratacao"));
    td_settle(&t);
    App_Quest *q = &t.app->quest;
    CHECK(q->battery_ok);
    CHECK_EQ_INT(q->battery.question_count, 3);
    CHECK_EQ_INT(q->battery_discs.count, 2);
    CHECK_EQ_INT(quest_slot_count(q), 5);
    // Uma releitura que falha não vira "sem discursivas": a lista boa fica, e a falha fica marcada.
    // A falha: uma visão temporária com o nome da do cargo, sem as colunas que a leitura pede (no
    // SQLite, o esquema temporário vem antes do principal).
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW bateria_discursiva AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    quest_load_discs(t.app);
    CHECK(q->discs_error);
    CHECK_EQ_INT(q->battery_discs.count, 2);
    ASSERT(q->battery_discs.items != nullptr); // a lista boa ficou
    CHECK_STR8(q->battery_discs.items[0].key, S8("cg-bioma-sc"));
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.bateria_discursiva", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    quest_load_discs(t.app);
    CHECK(!q->discs_error);
    CHECK_EQ_INT(q->battery_discs.count, 2);
    // A 4ª é a curta: a página dela no resolver.
    q->act = APP_QUEST_ACT_GOTO;
    q->act_arg = 3;
    td_settle(&t);
    CHECK_STR8(td_stage(&t), S8("resolver"));
    CHECK(t.app->disc.embedded);
    CHECK_STR8(str8(t.app->disc.key, t.app->disc.key_len), S8("cg-bioma-sc"));
    CHECK(t.app->disc.writing);
    for (u32 second = 0; second < 5; second++) { // cinco segundos de escrita, um quadro em cada
        t.time_us += 1000000u;
        td_frame(&t);
    }
    td_type(&t, S8("Mata Atlântica"));
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK(!t.app->disc.writing);
    CHECK_EQ_INT(t.app->disc.answer.verdict, DB_VERDICT_RIGHT);
    CHECK_EQ_INT(q->battery_discs.items[0].state, DB_DISC_CHECKED);
    Quest_Tally tally = quest_tally(q);
    CHECK_EQ_INT(tally.answered, 1);
    CHECK_EQ_INT(tally.correct, 1);
    // O tempo da escrita entra no relógio da bateria e no resumo do banco.
    i32 wrote = q->battery_discs.items[0].seconds;
    CHECK(wrote >= 4 && wrote <= 7);
    CHECK(quest_battery_seconds(t.app) >= wrote);
    Db_Battery fresh = {0};
    CHECK(db_load_battery(t.db, t.arena, S8("bateria-mista-contratacao"), &fresh, &error));
    CHECK_EQ_INT(fresh.summary.discursive_seconds, wrote);
    // Esc fora do campo sai da bateria (não volta a uma página da discursiva).
    td_key(&t, KEY_ESCAPE, 0);
    CHECK(!t.app->disc.embedded);
    CHECK_EQ_INT(q->view, APP_QUEST_HOME);
    td_free(&t);
}

// O agente reescreve a questão enquanto o dono escreve a resposta: o envio é recusado com o motivo
// e o texto fica na folha; relida a questão (a versão nova na tela), o envio seguinte passa. Antes,
// a resposta à versão velha era gravada, e a curta conferida, pela versão nova.
TEST(test_disc_send_after_rewrite)
{
    Arena *names = arena_create(0);
    Str8 path = td_temp_path(names);
    td_remove(names, path);
    TD t;
    td_init_at(&t, 1600, 1000, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    td_settle(&t);
    td_open(&t, "cg-bioma-sc");
    u32 before = t.app->disc.d.version;
    td_type(&t, S8("Mata Atlântica"));
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(agent->conn,
                             "SELECT json_set(?1, '$.lote.chave', 'discursivas-b', "
                             "'$.lote.escrito_em', '2026-11-20 09:05:00', "
                             "'$.discursivas[0].enunciado', "
                             "json_extract(?1, '$.discursivas[0].enunciado') || ' (revista)')",
                             -1, &stmt, nullptr) == SQLITE_OK);
    db_bind_text(stmt, 1, str8(TD_DISCURSIVAS, sizeof(TD_DISCURSIVAS)));
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    Str8 file = str8_copy(names, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    CHECK(db_import_discursivas(agent, names, file, S8("2026-11-20 09:10:00"), nullptr, &error));
    // O envio no mesmo quadro em que o app ainda não viu a mudança.
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK(str8_starts_with(t.app->disc.send_error, S8("A questão mudou enquanto você escrevia")));
    CHECK(!t.app->disc.send_warning); // um erro, em vermelho, não o aviso do mínimo
    CHECK_EQ_INT(t.app->disc.d.attempt_count, 0);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("Mata Atlântica"));
    t.changed = true;
    td_settle(&t);
    td_settle(&t);
    CHECK_EQ_INT(t.app->disc.d.version, before + 1);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("Mata Atlântica"));
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_EQ_INT(t.app->disc.answer.verdict, DB_VERDICT_RIGHT);
    CHECK_STR8(test_rows_td(&t, "SELECT versao FROM discursiva_resposta"),
               str8_fmt(names, "%u", before + 1));
    db_close(agent);
    td_free(&t);
    td_remove(names, path);
    arena_destroy(names);
}

// A bateria relida com uma discursiva na tela, quando um agente reordena as discursivas dela: o
// resolver continua na mesma discursiva (pela chave, no lugar novo) e a página é a dela. Antes, a
// posição velha caía numa objetiva com a página da peça aberta.
TEST(test_disc_battery_reordered)
{
    Arena *names = arena_create(0);
    Str8 path = td_temp_path(names);
    td_remove(names, path);
    TD t;
    td_init_at(&t, 1600, 1000, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    Db_QuestionImportStats stats = {0};
    CHECK(db_import_questoes(agent, names, str8(TD_TREINO, sizeof(TD_TREINO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    CHECK(db_import_questoes(agent, names, str8(TD_BATERIA_MISTA, sizeof(TD_BATERIA_MISTA)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    t.changed = true;
    td_settle(&t);
    app_open_battery(t.app, S8("bateria-mista-contratacao"));
    td_settle(&t);
    App_Quest *q = &t.app->quest;
    ASSERT(q->battery_ok && quest_slot_count(q) == 5);
    q->act = APP_QUEST_ACT_GOTO;
    q->act_arg = 4; // a peça, a segunda discursiva
    td_settle(&t);
    CHECK_STR8(str8(t.app->disc.key, t.app->disc.key_len), S8("peca-parecer-dispensa"));
    // O agente põe a peça antes da curta.
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(agent->conn,
                             "SELECT json_set(?1, '$.lote.chave', 'bateria-mista-b', "
                             "'$.lote.escrito_em', '2026-11-20 09:05:00', "
                             "'$.baterias[0].discursivas', json_array("
                             "json_extract(?1, '$.baterias[0].discursivas[1]'), "
                             "json_extract(?1, '$.baterias[0].discursivas[0]')))",
                             -1, &stmt, nullptr) == SQLITE_OK);
    db_bind_text(stmt, 1, str8(TD_BATERIA_MISTA, sizeof(TD_BATERIA_MISTA)));
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    Str8 file = str8_copy(names, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    CHECK(db_import_questoes(agent, names, file, S8("2026-11-20 09:10:00"), &stats, &error));
    t.changed = true;
    td_settle(&t);
    td_settle(&t);
    CHECK_STR8(q->battery_discs.count > 0 ? q->battery_discs.items[0].key : (Str8) {0},
               S8("peca-parecer-dispensa"));
    CHECK_EQ_INT(q->current, 3); // a peça, agora a primeira discursiva
    CHECK(t.app->disc.embedded);
    CHECK_STR8(str8(t.app->disc.key, t.app->disc.key_len), S8("peca-parecer-dispensa"));
    db_close(agent);
    td_free(&t);
    td_remove(names, path);
    arena_destroy(names);
}

// A entrega com o banco preso por outro processo (o agente gravando): o rascunho da folha aberta
// não grava, a folha fica aberta com o texto e a entrega espera; quando o banco solta, ela vai com
// o texto de agora, nunca com o rascunho de antes.
TEST(test_disc_simulado_busy)
{
    Arena *names = arena_create(0);
    Str8 path = td_temp_path(names);
    td_remove(names, path);
    TD t;
    td_init_at(&t, 1600, 1000, path);
    Str8 error = {0};
    Db_QuestionImportStats stats = {0};
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_TREINO, sizeof(TD_TREINO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_SIMULADO_MISTO, sizeof(TD_SIMULADO_MISTO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    td_settle(&t);
    app_open_simulado(t.app, S8("simulado-misto"), APP_SIMULADO_PROVA);
    td_settle(&t);
    App_Sim *s = &t.app->sim;
    s->pending_essay = 2;
    td_settle(&t);
    td_type(&t, S8("PARECER antigo"));
    t.time_us += 3000000u;
    td_settle(&t); // o rascunho de antes, gravado
    td_type(&t, S8(" e o final"));
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    simulados_deliver(t.app, false);
    td_settle(&t);
    CHECK(!s->has_result);
    CHECK_EQ_INT(s->essay_slot, 2); // a folha continua aberta, com o texto
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("PARECER antigo e o final"));
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += 3000000u;
    td_settle(&t);
    td_settle(&t);
    CHECK(s->has_result);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM discursiva_resposta WHERE sessao IS NOT NULL"),
               S8("PARECER antigo e o final"));
    db_close(agent);
    td_free(&t);
    td_remove(names, path);
    arena_destroy(names);
}

// A prova com discursivas (migração 43): escrever abre a página da discursiva dentro da prova, sem
// Enviar; o rascunho grava sozinho quando o texto muda (2 s depois) e ao voltar à prova; a entrega
// faz dele a resposta presa à sessão, e o resultado tem a nota parcial (a peça espera a correção).
TEST(test_disc_simulado)
{
    TD t;
    td_init(&t, 1600, 1000);
    Str8 error = {0};
    Db_QuestionImportStats stats = {0};
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_TREINO, sizeof(TD_TREINO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_SIMULADO_MISTO, sizeof(TD_SIMULADO_MISTO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    td_settle(&t);
    app_open_simulado(t.app, S8("simulado-misto"), APP_SIMULADO_PROVA);
    td_settle(&t);
    App_Sim *s = &t.app->sim;
    CHECK(s->has_prova);
    CHECK_EQ_INT(s->prova.essay_count, 2);
    s->pending_essay = 2; // a peça
    td_settle(&t);
    CHECK_EQ_INT(s->essay_slot, 2);
    CHECK(t.app->disc.exam);
    CHECK(t.app->disc.writing);
    td_type(&t, S8("PARECER Nº 12/2026"));
    t.time_us += 3000000u; // o rascunho grava 2 s depois da mudança
    td_settle(&t);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM simulado_rascunho"), S8("PARECER Nº 12/2026"));
    // Ctrl+Enter não envia na prova.
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(test_rows_td(&t, "SELECT count(*) FROM discursiva_resposta"), S8("0"));
    s->pending_essay = -1; // volta à prova
    td_settle(&t);
    CHECK_EQ_INT(s->essay_slot, 0);
    CHECK(!t.app->disc.exam);
    CHECK_EQ_INT(sim_essays_filled(&s->prova), 1);
    // A confirmação conta as discursivas (dizia "todas têm resposta").
    Str8 confirm = sim_confirm_text(s, t.arena);
    CHECK(str8_find(confirm, S8("1 de 2 discursivas preenchidas: a vazia vale zero"), 0) <
          confirm.len);
    CHECK(str8_find(confirm, S8("as discursivas vão com a prova"), 0) < confirm.len);
    simulados_deliver(t.app, false);
    td_settle(&t);
    CHECK(s->has_result);
    CHECK_EQ_INT(s->result.run.essays_waiting, 1);
    CHECK_EQ_INT(s->review.essay_count, 2);
    CHECK_STR8(test_rows_td(&t, "SELECT discursiva, sessao IS NOT NULL FROM discursiva_resposta"),
               S8("peca-parecer-dispensa|1"));
    // Respondida de novo no treino, a revisão do resultado ainda abre a resposta desta sessão (a
    // que produziu a nota), não a mais nova.
    i64 session_answer = 0;
    for (u32 i = 0; i < s->review.essay_count; i++) {
        if (str8_equal(s->review.essays[i].key, S8("peca-parecer-dispensa"))) {
            session_answer = s->review.essays[i].answer;
        }
    }
    CHECK(session_answer > 0);
    // Uma correção que chega de fora relê o resultado aberto: a nota parcial vira a final (ficava
    // "aguardando" até reabrir).
    Str8 correction = str8_fmt(t.arena,
                               "{\"formato\":\"concurseiro-correcoes\",\"versao\":1,"
                               "\"autor\":\"claude\",\"correcoes\":[{\"resposta\":%lld,"
                               "\"nota\":5,\"nota_max\":10,\"resumo\":\"Parecer curto.\","
                               "\"documento\":\"Faltou o fundamento legal.\"}]}",
                               (long long) session_answer);
    CHECK(
        db_import_correcoes(t.db, t.arena, correction, S8("2026-11-20 10:00:00"), nullptr, &error));
    t.app->gens[DB_DOMAIN_QUESTAO]++; // o que o diário diria de outro processo (o banco é :memory:)
    td_settle(&t);
    CHECK(s->has_result);
    CHECK_EQ_INT(s->result.run.essays_waiting, 0);
    u32 one_line[] = {0};
    i64 newer = td_answer(&t, "peca-parecer-dispensa", S8("Outro parecer, depois."), one_line, 1);
    CHECK(newer > session_answer);
    app_open_discursive(t.app, S8("peca-parecer-dispensa"));
    t.app->disc.act_answer = session_answer;
    td_settle(&t);
    CHECK_EQ_INT(t.app->disc.answer_id, session_answer);
    CHECK(!t.app->disc.writing);
    td_free(&t);
}

// A folha da prova e a pausa: pausar logo depois de digitar grava o rascunho e deixa a folha presa
// à prova (o relógio dela parado); ao continuar, ela volta. Ler sem digitar e voltar à prova guarda
// o tempo; o estado diz "Alterações por salvar" até a gravação.
TEST(test_disc_simulado_pausa)
{
    TD t;
    td_init(&t, 1600, 1000);
    Str8 error = {0};
    Db_QuestionImportStats stats = {0};
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_TREINO, sizeof(TD_TREINO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_SIMULADO_MISTO, sizeof(TD_SIMULADO_MISTO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    td_settle(&t);
    app_open_simulado(t.app, S8("simulado-misto"), APP_SIMULADO_PROVA);
    td_settle(&t);
    App_Sim *s = &t.app->sim;
    s->pending_essay = 2; // a peça
    td_settle(&t);
    CHECK(t.app->disc.exam);
    td_type(&t, S8("PARECER curto"));
    CHECK(t.app->disc.edit.revision != s->essay_revision); // "Alterações por salvar"
    simulados_toggle_pause(t.app);                         // antes dos 2 s do rascunho
    td_settle(&t);
    CHECK(s->paused_s > 0);
    CHECK_EQ_INT(s->essay_slot, 2); // a folha continua presa à prova
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM simulado_rascunho"), S8("PARECER curto"));
    u64 spent = t.app->disc.spent_us;
    t.time_us += 60000000u; // um minuto pausado não conta na escrita
    td_settle(&t);
    simulados_toggle_pause(t.app);
    td_settle(&t);
    CHECK_EQ_INT(s->paused_s, 0);
    CHECK(t.app->disc.exam); // a folha voltou
    CHECK(disc_spent_us(t.app) < spent + 5000000u);
    // Meio minuto lendo, sem digitar, e a volta à prova guarda o tempo.
    for (u32 second = 0; second < 30; second++) {
        t.time_us += 1000000u;
        td_frame(&t);
    }
    i64 seconds = (i64) (disc_spent_us(t.app) / 1000000u);
    s->pending_essay = -1;
    td_settle(&t);
    CHECK_EQ_INT(s->essay_slot, 0);
    CHECK_STR8(test_rows_td(&t, "SELECT segundos FROM simulado_rascunho"),
               str8_fmt(t.arena, "%lld", (long long) seconds));
    td_free(&t);
}

// A folha da prova e o que pode se perder dela: a formatação gravada volta ao reabrir a folha; o
// app fechado antes dos 2 s guarda o texto (pela fila); e o texto escrito antes do limite, com o
// sistema suspenso até depois dele, grava com o instante do limite e a entrega acontece (antes, o
// banco recusava o rascunho para sempre e a entrega esperava por ele).
TEST(test_disc_simulado_saida)
{
    TD t;
    td_init(&t, 1600, 1000);
    Str8 error = {0};
    Db_QuestionImportStats stats = {0};
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_TREINO, sizeof(TD_TREINO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    CHECK(db_import_questoes(t.db, t.arena, str8(TD_SIMULADO_MISTO, sizeof(TD_SIMULADO_MISTO)),
                             S8("2026-11-20 09:00:00"), &stats, &error));
    td_settle(&t);
    app_open_simulado(t.app, S8("simulado-misto"), APP_SIMULADO_PROVA);
    td_settle(&t);
    App_Sim *s = &t.app->sim;
    s->pending_essay = 2;
    td_settle(&t);
    td_type(&t, S8("PARECER"));
    disc_toggle_title(&t.app->disc.edit); // em negrito
    t.time_us += 3000000u;
    td_settle(&t);
    s->pending_essay = -1;
    td_settle(&t);
    s->pending_essay = 2;
    td_settle(&t);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("PARECER"));
    CHECK((t.app->disc.edit.style[0] & UI_RICH_BOLD) != 0);
    // Fechado antes dos 2 s.
    td_key(&t, KEY_END, 0);
    td_type(&t, S8(" final"));
    app_destroy(t.app);
    t.app = app_create(&(App_Config) {.db = t.db});
    ASSERT(t.app != nullptr);
    app_set_reduce_motion(t.app, true);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM simulado_rascunho"), S8("PARECER final"));
    td_settle(&t);
    app_open_simulado(t.app, S8("simulado-misto"), APP_SIMULADO_PROVA);
    td_settle(&t);
    s = &t.app->sim;
    CHECK(s->has_prova);
    s->pending_essay = 2;
    td_settle(&t);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("PARECER final"));
    // O sistema suspenso com texto por gravar, até 20 minutos depois do limite (23h10).
    td_key(&t, KEY_END, 0);
    td_type(&t, S8(" e o fim"));
    t.local.hour = 23;
    t.local.minute = 30;
    t.time_us += 3000000u;
    td_settle(&t);
    td_settle(&t);
    CHECK(s->has_result);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM discursiva_resposta WHERE sessao IS NOT NULL"),
               S8("PARECER final e o fim"));
    td_free(&t);
}

// ---- Escrever e enviar --------------------------------------------------------------------------

TEST(test_disc_write_and_send)
{
    TD t;
    td_init(&t, 1600, 1000);
    td_settle(&t);
    td_open(&t, "red-eficiencia-servicos");
    CHECK_STR8(td_stage(&t), S8("discursiva-folha"));
    // Um parágrafo longo (quebra na folha), um curto e uma quebra no fim (sai no envio).
    Str8 first = S8("A eficiência é dever da Administração Pública e direito do cidadão, que paga "
                    "os tributos e espera serviços à altura do que contribui todos os meses.");
    td_type(&t, first);
    td_key(&t, KEY_ENTER, 0);
    td_type(&t, S8("Ela orienta a gestão."));
    td_key(&t, KEY_ENTER, 0);
    td_frame(&t);
    u32 shown = t.app->disc.sheet_lines;
    CHECK(shown >= 4); // o primeiro parágrafo em duas linhas ou mais, o segundo e a vazia do fim
    // Dez segundos escrevendo.
    for (u32 i = 0; i < 600; i++) {
        td_frame(&t);
    }
    // Abaixo do mínimo (20 linhas): o primeiro envio avisa e não grava; o segundo manda.
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(td_stage(&t), S8("discursiva-folha"));
    CHECK(t.app->disc.under_warned);
    CHECK(str8_find(t.app->disc.send_error, S8("o mínimo é 20"), 0) < t.app->disc.send_error.len);
    CHECK_EQ_INT(t.app->disc.d.attempt_count, 0);
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(td_stage(&t), S8("discursiva-aguardando"));
    CHECK(!t.app->disc.writing);
    const Db_DiscursiveAnswer *a = &t.app->disc.answer;
    CHECK(a->state == DB_DISC_PENDING);
    CHECK_EQ_INT(a->line_count, shown - 1); // a linha vazia do fim saiu com a quebra
    CHECK(a->text.len > 0 && a->text.data[a->text.len - 1] == '.');
    CHECK_EQ_INT(a->lines[0], 0);
    CHECK_EQ_INT(a->lines[a->line_count - 1], first.len + 1); // o segundo parágrafo
    CHECK(a->seconds >= 10 && a->seconds <= 12);
    // Enviada, o enunciado e os critérios ficam recolhidos numa linha; ela abre no lugar.
    td_settle(&t);
    CHECK(!t.app->disc.statement_open);
    Rect fold = ui_rect(t.app->ui, disc_statement_fold_id());
    CHECK(!rect_is_empty(fold));
    td_mouse(&t, v2((fold.x0 + fold.x1) * 0.5f, (fold.y0 + fold.y1) * 0.5f), true);
    td_settle(&t);
    CHECK(t.app->disc.statement_open);
    // O "Pedir correção": o pedido pronto, com o id da resposta.
    t.app->disc.act = APP_DISC_ACT_ASK;
    td_settle(&t);
    const App_AssistSuggestion *s = &t.app->assistant.suggestion;
    CHECK(s->active);
    Str8 expected = str8_fmt(t.arena, "mentoria-agente resposta %lld", (long long) a->id);
    CHECK(str8_find(s->prompt, expected, 0) < s->prompt.len);
    td_free(&t);
}

// Sair com a folha escrita guarda o rascunho; voltar o traz, com o tempo já gasto. Aberta de outra
// tela (o bloco do Cronograma), o voltar leva a ela; aberta da aba, à lista.
TEST(test_disc_draft)
{
    TD t;
    td_init(&t, 1600, 1000);
    td_settle(&t);
    CHECK_EQ_INT((int) t.app->state.screen, (int) APP_SCREEN_CRONOGRAMA);
    td_open(&t, "ce-eficiencia-discursiva");
    CHECK_EQ_INT((int) t.app->state.screen, (int) APP_SCREEN_QUESTOES);
    td_type(&t, S8("Rascunho da resposta"));
    td_key(&t, KEY_ESCAPE, 0); // sai do campo
    td_key(&t, KEY_ESCAPE, 0); // volta ao Cronograma, de onde veio
    CHECK_EQ_INT((int) t.app->state.screen, (int) APP_SCREEN_CRONOGRAMA);
    td_open(&t, "ce-eficiencia-discursiva");
    CHECK(t.app->disc.writing);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("Rascunho da resposta"));
    // Do acervo: o voltar é o acervo.
    td_key(&t, KEY_ESCAPE, 0);
    td_key(&t, KEY_ESCAPE, 0);
    app_open_discursive(t.app, (Str8) {0});
    td_settle(&t);
    CHECK_STR8(td_stage(&t), S8(""));
    td_open(&t, "ce-eficiencia-discursiva");
    td_key(&t, KEY_ESCAPE, 0);
    td_key(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT((int) t.app->state.screen, (int) APP_SCREEN_QUESTOES);
    CHECK_STR8(td_stage(&t), S8(""));
    // O rascunho está no banco (migração 47): escrevendo, ele grava 2 s depois da mudança, sem
    // sair da folha; e o app fechado no meio da escrita o guarda (um app novo no mesmo banco o
    // traz, com o tempo).
    td_open(&t, "ce-eficiencia-discursiva");
    td_type(&t, S8(" e mais"));
    t.time_us += 3000000u;
    td_frame(&t);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM discursiva_rascunho"),
               S8("Rascunho da resposta e mais"));
    td_type(&t, S8(" no fim"));
    app_destroy(t.app); // fechado com a folha aberta, antes dos 2 s
    t.app = app_create(&(App_Config) {.db = t.db});
    ASSERT(t.app != nullptr);
    app_set_reduce_motion(t.app, true);
    td_settle(&t);
    td_open(&t, "ce-eficiencia-discursiva");
    CHECK(t.app->disc.writing);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("Rascunho da resposta e mais no fim"));
    CHECK(t.app->disc.spent_us > 0);
    td_free(&t);
}

// A continuidade da escrita: pensar sem digitar e sair guarda o tempo (antes voltava ao da última
// gravação); o aviso do mínimo vale para o texto avisado (mudou: avisa de novo e o aviso velho
// some); um rascunho que não se lê não vira folha vazia, e "Tentar de novo" o traz quando a leitura
// volta.
TEST(test_disc_draft_continuity)
{
    TD t;
    td_init(&t, 1600, 1000);
    td_settle(&t);
    td_open(&t, "ce-eficiencia-discursiva");
    td_type(&t, S8("Rascunho curto"));
    t.time_us += 3000000u; // grava 2 s depois da mudança
    td_frame(&t);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM discursiva_rascunho"), S8("Rascunho curto"));
    for (u32 second = 0; second < 30; second++) { // meio minuto pensando, sem digitar
        t.time_us += 1000000u;
        td_frame(&t);
    }
    i64 spent = (i64) (disc_spent_us(t.app) / 1000000u);
    CHECK(spent >= 30);
    td_key(&t, KEY_ESCAPE, 0); // sai do campo
    td_key(&t, KEY_ESCAPE, 0); // e da página
    CHECK_STR8(test_rows_td(&t, "SELECT segundos FROM discursiva_rascunho"),
               str8_fmt(t.arena, "%lld", (long long) spent));
    // O mínimo (10 linhas): o primeiro envio avisa; com o texto mudado, o segundo avisa de novo.
    td_open(&t, "ce-eficiencia-discursiva");
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK(t.app->disc.send_warning);
    CHECK(t.app->disc.send_error.len > 0);
    td_type(&t, S8(" e mais"));
    CHECK_EQ_INT(t.app->disc.send_error.len, 0); // o aviso era do texto de antes
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_EQ_INT(t.app->disc.d.attempt_count, 0); // avisou de novo, não enviou
    CHECK(t.app->disc.send_warning);
    td_key(&t, KEY_ESCAPE, 0);
    td_key(&t, KEY_ESCAPE, 0);
    // O rascunho que não se lê: a leitura falha (uma visão temporária com o nome da tabela, sem
    // as colunas), e a página não abre a folha vazia por cima dele.
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW discursiva_rascunho AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    td_open(&t, "ce-eficiencia-discursiva");
    CHECK(!t.app->disc.writing);
    CHECK(t.app->disc.draft_error.len > 0);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.discursiva_rascunho", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    t.app->disc.act = APP_DISC_ACT_REOPEN;
    td_settle(&t);
    CHECK_EQ_INT(t.app->disc.draft_error.len, 0);
    CHECK(t.app->disc.writing);
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("Rascunho curto e mais"));
    td_free(&t);
}

// O estado do rascunho embaixo da folha: "salvo" só quando o banco tem; com o banco ocupado, "na
// fila", até a fila gravar.
TEST(test_disc_draft_status)
{
    Arena *names = arena_create(0);
    Str8 path = td_temp_path(names);
    td_remove(names, path);
    TD t;
    td_init_at(&t, 1600, 1000, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    td_settle(&t);
    td_open(&t, "ce-eficiencia-discursiva");
    CHECK_EQ_INT(t.app->disc.draft_state, APP_DISC_DRAFT_NONE); // a folha vazia
    td_type(&t, S8("Primeiro trecho"));
    t.time_us += 3000000u;
    td_frame(&t);
    CHECK_EQ_INT(t.app->disc.draft_state, APP_DISC_DRAFT_SAVED);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    td_type(&t, S8(" e mais"));
    t.time_us += 3000000u;
    td_frame(&t);
    CHECK_EQ_INT(t.app->disc.draft_state, APP_DISC_DRAFT_QUEUED);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    for (u32 i = 0; i < 4; i++) { // o prazo da fila e o quadro que ela acorda depois de gravar
        t.time_us += 300000u;
        td_frame(&t);
    }
    CHECK_EQ_INT(t.app->disc.draft_state, APP_DISC_DRAFT_SAVED);
    CHECK_STR8(test_rows_td(&t, "SELECT texto FROM discursiva_rascunho"),
               S8("Primeiro trecho e mais"));
    db_close(agent);
    td_free(&t);
    td_remove(names, path);
    arena_destroy(names);
}

// A formatação: Ctrl+B na folha é o negrito (o menu fica como está), o título centraliza e põe em
// negrito o parágrafo, o recuo vale para o parágrafo do cursor; tudo vai com a resposta e volta na
// leitura, byte a byte.
TEST(test_disc_format)
{
    TD t;
    td_init(&t, 1600, 1000);
    td_settle(&t);
    td_open(&t, "peca-parecer-dispensa");
    CHECK_STR8(td_stage(&t), S8("discursiva-folha"));
    bool collapsed = t.app->state.menu_collapsed;
    UI_TextEdit *e = &t.app->disc.edit;
    td_type(&t, S8("Parecer"));
    disc_toggle_title(e); // o botão Título
    CHECK_EQ_INT(ui_text_edit_paragraph(e) & UI_RICH_ALIGN, UI_RICH_ALIGN_CENTER);
    CHECK((e->style[0] & UI_RICH_BOLD) != 0 && (e->style[6] & UI_RICH_BOLD) != 0);
    td_key(&t, KEY_ENTER, 0);
    td_key(&t, KEY_B, MOD_CTRL); // o negrito herdado do título sai
    CHECK(t.app->state.menu_collapsed == collapsed);
    ui_text_edit_set_paragraph(e, UI_RICH_INDENT, UI_RICH_ALIGN | UI_RICH_INDENT);
    td_type(&t, S8("Trata-se de "));
    td_key(&t, KEY_I, MOD_CTRL);
    td_type(&t, S8("dispensa"));
    td_key(&t, KEY_I, MOD_CTRL);
    td_type(&t, S8("."));
    Str8 text = ui_text_edit_text(e);
    CHECK_STR8(text, S8("Parecer\nTrata-se de dispensa."));
    u64 italic = str8_find(text, S8("dispensa"), 0);
    CHECK_EQ_INT(e->style[8] & UI_RICH_MARKS, 0);
    CHECK_EQ_INT(e->style[italic] & UI_RICH_MARKS, UI_RICH_ITALIC);
    CHECK_EQ_INT(e->style[italic + 8] & UI_RICH_MARKS, 0);
    td_key(&t, KEY_ENTER, MOD_CTRL); // abaixo do mínimo: o aviso
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(td_stage(&t), S8("discursiva-aguardando"));
    // Lida de volta do banco: o mesmo texto e os mesmos estilos.
    const Db_DiscursiveAnswer *a = &t.app->disc.answer;
    CHECK_STR8(a->text, text);
    CHECK(a->style != nullptr);
    CHECK_EQ_INT(a->first_paragraph & UI_RICH_ALIGN, UI_RICH_ALIGN_CENTER);
    for (u64 i = 0; a->style != nullptr && i < a->text.len; i++) {
        u8 want = i < 7 ? UI_RICH_BOLD : i >= italic && i < italic + 8 ? UI_RICH_ITALIC : 0;
        if (a->text.data[i] == '\n') {
            CHECK_EQ_INT(a->style[i] & UI_RICH_PARAGRAPH, UI_RICH_INDENT);
        } else {
            CHECK_EQ_INT(a->style[i] & UI_RICH_MARKS, want);
        }
    }
    // Reescrever parte da enviada, com a formatação dela.
    t.app->disc.act = APP_DISC_ACT_REWRITE;
    td_settle(&t);
    CHECK(t.app->disc.writing);
    CHECK_EQ_INT(t.app->disc.edit.style[italic] & UI_RICH_MARKS, UI_RICH_ITALIC);
    CHECK_EQ_INT(t.app->disc.edit.first_paragraph & UI_RICH_ALIGN, UI_RICH_ALIGN_CENTER);
    td_free(&t);
}

// ---- A curta ------------------------------------------------------------------------------------

TEST(test_disc_short)
{
    TD t;
    td_init(&t, 1600, 1000);
    td_settle(&t);
    td_open(&t, "cg-bioma-sc");
    CHECK_STR8(td_stage(&t), S8("discursiva-curta"));
    // Enter quebra a linha (o editor é o mesmo da folha); Ctrl+Enter responde.
    td_type(&t, S8("mata"));
    td_key(&t, KEY_ENTER, 0);
    CHECK_STR8(td_stage(&t), S8("discursiva-curta"));
    CHECK_STR8(ui_text_edit_text(&t.app->disc.edit), S8("mata\n"));
    td_key(&t, KEY_BACKSPACE, 0);
    td_type(&t, S8(" atlantica."));
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(td_stage(&t), S8("discursiva-conferida"));
    CHECK(t.app->disc.standard_open); // o padrão aberto: a explicação é o retorno da curta
    CHECK_EQ_INT(t.app->disc.answer.verdict, DB_VERDICT_RIGHT);
    // Responder de novo, com outras palavras: a conferência não aceita, e o dono marca como certa
    // pelo botão do quadro (o agente não corrige a curta).
    t.app->disc.act = APP_DISC_ACT_RETRY;
    td_settle(&t);
    CHECK_STR8(td_stage(&t), S8("discursiva-curta"));
    CHECK_EQ_INT(t.app->disc.edit.len, 0);
    td_type(&t, S8("Floresta Ombrófila"));
    td_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(td_stage(&t), S8("discursiva-conferida"));
    CHECK_EQ_INT(t.app->disc.d.attempt_count, 2);
    CHECK_EQ_INT(t.app->disc.answer.verdict, DB_VERDICT_WRONG);
    CHECK(!t.app->disc.answer.adjusted);
    Rect mark = td_node(&t, "curta-marcar", -1);
    CHECK(mark.x1 > mark.x0);
    td_mouse(&t, td_center(mark), true);
    CHECK_EQ_INT(t.app->disc.answer.verdict, DB_VERDICT_RIGHT);
    CHECK(t.app->disc.answer.adjusted);
    // E desfaz: o mesmo botão, agora "Marcar como errada".
    td_mouse(&t, td_center(td_node(&t, "curta-marcar", -1)), true);
    CHECK_EQ_INT(t.app->disc.answer.verdict, DB_VERDICT_WRONG);
    CHECK(t.app->disc.answer.adjusted);
    // Como nas objetivas: R marca para revisão e 1 a 3 dão a dificuldade sentida, gravada na
    // resposta mostrada (a mesma de novo desfaz).
    td_key(&t, KEY_R, 0);
    CHECK(t.app->disc.d.marked_at.len > 0);
    td_key(&t, KEY_DIGIT_2, 0);
    CHECK_STR8(t.app->disc.answer.perceived, S8("media"));
    td_key(&t, KEY_DIGIT_2, 0);
    CHECK_STR8(t.app->disc.answer.perceived, S8(""));
    td_key(&t, KEY_DIGIT_3, 0);
    // Reaberta, a marca e a dificuldade vêm do banco.
    t.app->disc.act = APP_DISC_ACT_BACK;
    td_settle(&t);
    td_open(&t, "cg-bioma-sc");
    CHECK(t.app->disc.d.marked_at.len > 0);
    CHECK_STR8(t.app->disc.answer.perceived, S8("dificil"));
    td_key(&t, KEY_R, 0);
    CHECK_EQ_INT(t.app->disc.d.marked_at.len, 0);
    td_free(&t);
}

// ---- A correção ---------------------------------------------------------------------------------

static Str8 td_correction(Arena *arena, i64 id)
{
    return str8_fmt(
        arena,
        "{\"formato\":\"concurseiro-correcoes\",\"versao\":1,\"autor\":\"claude\","
        "\"correcoes\":[{\"resposta\":%lld,\"nota\":6.5,\"nota_max\":10,\"resumo\":\"Boa tese.\","
        "\"criterios\":[{\"nome\":\"Tema e tese\",\"nota\":2,\"max\":2}],"
        "\"apontamentos\":[{\"numero\":1,\"tipo\":\"acerto\",\"trecho\":\"dever do Estado\","
        "\"titulo\":\"Tese\",\"comentario\":\"A tese **clara**.\"},{\"numero\":2,\"tipo\":\"erro\","
        "\"trecho\":\"recursos publicos\",\"titulo\":\"Acento\",\"sugestao\":\"recursos "
        "públicos\"}],\"documento\":\"Veja o [2](#apontamento-2).\"}]}",
        (long long) id);
}

TEST(test_disc_correction_arrives)
{
    Arena *scratch = arena_create(0);
    Str8 path = td_temp_path(scratch);
    td_remove(scratch, path);
    TD t;
    td_init_at(&t, 1600, 1000, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(t.arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    td_settle(&t);
    Str8 text = S8("A eficiência é dever do Estado.\nEla exige o bom uso dos recursos publicos.");
    u32 lines[] = {0, (u32) str8_find(text, S8("Ela"), 0)};
    i64 id = td_answer(&t, "red-eficiencia-servicos", text, lines, 2);
    td_open(&t, "red-eficiencia-servicos");
    CHECK_STR8(td_stage(&t), S8("discursiva-aguardando"));
    // O agente importa a correção (outro processo): a página a mostra sozinha.
    CHECK(db_import_correcoes(agent, t.arena, td_correction(t.arena, id), S8("2026-11-21 20:00:00"),
                              nullptr, &error));
    t.changed = true;
    td_settle(&t);
    td_settle(&t);
    CHECK_STR8(td_stage(&t), S8("discursiva-corrigida"));
    App_Disc *d = &t.app->disc;
    CHECK_EQ_INT(d->answer.mark_count, 2);
    CHECK_EQ_INT(d->answer.grade, 650);
    CHECK(d->doc_correction != nullptr);
    CHECK(d->doc_marks[0] != nullptr); // o comentário do primeiro
    CHECK(d->doc_marks[1] == nullptr); // o segundo não tem
    CHECK_EQ_INT(d->mark_pick, -1);
    // O grifo do segundo apontamento é o trecho dele na segunda linha.
    if (d->answer.mark_count == 2) {
        CHECK_STR8(str8_substr(d->answer.text, d->answer.marks[1].begin, d->answer.marks[1].end),
                   S8("recursos publicos"));
    }
    // O link do documento ("#apontamento-2") escolhe o apontamento e pede a rolagem até o grifo;
    // um número que não existe, nem outro link, não escolhem nada.
    CHECK(disc_pick_anchor(d, S8("apontamento-2")));
    CHECK_EQ_INT(d->mark_pick, 1);
    CHECK(d->scroll_to_text);
    d->mark_pick = -1;
    CHECK(!disc_pick_anchor(d, S8("apontamento-9")));
    CHECK(!disc_pick_anchor(d, S8("apontamento-x")));
    CHECK(!disc_pick_anchor(d, S8("outra-secao")));
    CHECK_EQ_INT(d->mark_pick, -1);
    td_settle(&t); // a rolagem até o grifo acontece e o pedido se cumpre
    db_close(agent);
    td_free(&t);
    td_remove(scratch, path);
    arena_destroy(scratch);
}

// A correção na tela larga: a folha com a página inteira (30 linhas para 2 escritas), os
// apontamentos na moldura que acaba junto com o papel, e a chamada de cada um logo depois do fim do
// trecho: o mouse nela acende o apontamento, o clique o escolhe e centraliza o cartão. O olho
// oculta os grifos e as chamadas; o clique num cartão os mostra de novo.
TEST(test_disc_margin)
{
    TD t;
    td_init(&t, 1920, 1040);
    td_settle(&t);
    Str8 text = S8("A eficiência é dever do Estado.\nEla exige o bom uso dos recursos publicos.");
    u32 lines[] = {0, (u32) str8_find(text, S8("Ela"), 0)};
    i64 id = td_answer(&t, "red-eficiencia-servicos", text, lines, 2);
    Str8 correction = str8_fmt(
        t.arena,
        "{\"formato\":\"concurseiro-correcoes\",\"versao\":1,\"autor\":\"claude\","
        "\"correcoes\":[{\"resposta\":%lld,\"nota\":6,\"nota_max\":10,\"apontamentos\":["
        "{\"numero\":1,\"tipo\":\"acerto\",\"trecho\":\"dever do Estado\",\"titulo\":\"Tese\"},"
        "{\"numero\":2,\"tipo\":\"atencao\",\"trecho\":\"Ela exige\",\"titulo\":\"Coesão\"},"
        "{\"numero\":3,\"tipo\":\"erro\",\"trecho\":\"recursos publicos\",\"titulo\":\"Acento\"}],"
        "\"documento\":\"Veja.\"}]}",
        (long long) id);
    Str8 error = {0};
    CHECK(
        db_import_correcoes(t.db, t.arena, correction, S8("2026-11-21 20:00:00"), nullptr, &error));
    td_open(&t, "red-eficiencia-servicos");
    CHECK_STR8(td_stage(&t), S8("discursiva-corrigida"));
    App_Disc *d = &t.app->disc;
    CHECK_EQ_INT(disc_reader_rows(d), 30);
    // A moldura dos apontamentos tem a altura do papel.
    UI_Scroll frame = ui_scroll(t.app->ui, ui_id_in(t.app->content_id, S8("apontamentos-moldura")));
    CHECK(!rect_is_empty(frame.view));
    CHECK(fabsf(rect_height(frame.view) - disc_reader_height(d) * t.app->scale) <= 2.0f);
    // As chamadas: a de "dever do Estado" logo depois dele, antes do ponto (à direita do grifo, na
    // primeira linha); as dos dois da segunda linha, cada uma no fim do seu trecho.
    Rect text_rect = ui_rect(t.app->ui, disc_reader_text_id());
    Rect ref1 = td_node(&t, "chamada", 0);
    Rect ref2 = td_node(&t, "chamada", 1);
    Rect ref3 = td_node(&t, "chamada", 2);
    CHECK(!rect_is_empty(ref1) && !rect_is_empty(ref2) && !rect_is_empty(ref3));
    f32 line = DISC_LINE * t.app->scale;
    CHECK(ref1.y0 < text_rect.y0 + line && ref2.y0 >= text_rect.y0 + line - 1.0f);
    CHECK(ref2.x1 < ref3.x0); // "Ela exige" vem antes de "recursos publicos" na linha
    // O mouse na chamada 3 acende o apontamento; o clique na 2 o escolhe e centraliza o cartão.
    td_mouse(&t, td_center(ref3), false);
    CHECK_EQ_INT(d->mark_hot, 2);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_POINTER);
    td_mouse(&t, td_center(ref2), true);
    CHECK_EQ_INT(d->mark_pick, 1);
    CHECK(!d->scroll_to_mark); // a moldura centralizou o cartão
    // O olho oculta as marcações (as chamadas somem) e mostra de novo.
    Rect eye = td_node(&t, "olho-marcacoes", -1);
    CHECK(!rect_is_empty(eye));
    td_mouse(&t, td_center(eye), true);
    CHECK(d->marks_hidden);
    CHECK_EQ_INT(d->mark_pick, -1);
    UI_TextStyle sheet = disc_sheet_text(t.app);
    UI_RichText plain = {.style = d->answer.style,
                         .first_paragraph = d->answer.first_paragraph,
                         .breaks = d->answer.lines,
                         .break_count = d->answer.line_count};
    // Sem as chamadas, o texto volta à geometria da escrita: o ponto do caractere é o mesmo da
    // folha sem marcações (o "E" de "Ela", começo da segunda linha).
    V2 second = v2(text_rect.x0 + 1.0f, text_rect.y0 + line * 1.5f);
    CHECK_EQ_INT(
        ui_rich_text_hit(t.app->ui, disc_reader_text_id(), d->answer.text, &sheet, &plain, second),
        (i64) lines[1]);
    // O clique num cartão mostra as marcações e escolhe o apontamento dele.
    UI_Id moldura = ui_id_in(t.app->content_id, S8("apontamentos-moldura"));
    Rect card = ui_rect(t.app->ui, ui_id_with(ui_id_in(moldura, S8("apontamento")), 0));
    CHECK(!rect_is_empty(card));
    td_mouse(&t, td_center(card), true);
    CHECK(!d->marks_hidden);
    CHECK_EQ_INT(d->mark_pick, 0);
    // Outra resposta aberta começa com as marcações à mostra.
    d->marks_hidden = true;
    disc_close_answer(t.app);
    CHECK(!d->marks_hidden);
    td_free(&t);
}

// O lugar da chamada de um trecho: o fim dele, sem os espaços do fim; no meio de uma palavra
// (acentos inclusos), o fim da palavra; numa pontuação, logo depois dela.
TEST(test_disc_ref_at)
{
    Str8 text = S8("Os recursos públicos. A ação é dever.");
    u32 recursos = (u32) str8_find(text, S8("recursos"), 0);
    CHECK_EQ_INT(disc_ref_at(text, recursos, recursos + 8), recursos + 8); // a palavra inteira
    CHECK_EQ_INT(disc_ref_at(text, recursos, recursos + 9), recursos + 8); // sem o espaço
    CHECK_EQ_INT(disc_ref_at(text, recursos, recursos + 5), recursos + 8); // "recur": o fim dela
    u32 publicos = (u32) str8_find(text, S8("públicos"), 0);
    CHECK_EQ_INT(disc_ref_at(text, publicos, publicos + 3), publicos + 9);   // "pú" → "públicos"
    CHECK_EQ_INT(disc_ref_at(text, publicos, publicos + 10), publicos + 10); // com o ponto
    u32 acao = (u32) str8_find(text, S8("ação"), 0);
    CHECK_EQ_INT(disc_ref_at(text, acao, acao + 3), acao + 6); // "aç" → "ação"
    CHECK_EQ_INT(disc_ref_at(text, (u32) text.len - 6, (u32) text.len), (u32) text.len);
}

// O botão `button` apertado (`down`) ou solto em `point` (px), com o mouse indo até lá, num quadro.
static void td_button(TD *t, V2 point, MouseButton button, bool down)
{
    ASSERT(t->event_count + 2u <= TD_MAX_EVENTS);
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = point};
    t->events[t->event_count++] =
        (InputEvent) {.kind = down ? INPUT_EVENT_MOUSE_DOWN : INPUT_EVENT_MOUSE_UP,
                      .button = button,
                      .position = point};
    t->input.mouse_position = point;
    t->input.mouse_inside = true;
    u32 bit = 1u << (u32) button;
    t->input.mouse_buttons = down ? t->input.mouse_buttons | bit : t->input.mouse_buttons & ~bit;
    td_frame(t);
}

// A tecla num quadro só (a saída dele fica em t->output: a área de transferência).
static void td_key_once(TD *t, Key key, u32 mods)
{
    ASSERT(t->event_count + 2u <= TD_MAX_EVENTS);
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods};
    td_frame(t);
}

// O texto selecionado na leitura.
static Str8 td_selected(TD *t)
{
    const App_Disc *d = &t->app->disc;
    return str8_substr(d->answer.text, MIN(d->sel.anchor, d->sel.focus),
                       MAX(d->sel.anchor, d->sel.focus));
}

// A seleção na leitura da resposta corrigida: arrastar seleciona (e não escolhe o grifo em que
// soltou), o duplo clique pega a palavra e o triplo a linha, o clique fora tira; Ctrl+C copia;
// Ctrl+A com o ponteiro na folha pega a resposta inteira; o I nas letras; o menu de contexto da
// folha (Copiar e Selecionar tudo), cujo clique não perde a seleção.
TEST(test_disc_select)
{
    TD t;
    td_init(&t, 1920, 1040);
    td_settle(&t);
    Str8 text = S8("A eficiência é dever do Estado.\nEla exige o bom uso dos recursos publicos.");
    u32 lines[] = {0, (u32) str8_find(text, S8("Ela"), 0)};
    i64 id = td_answer(&t, "red-eficiencia-servicos", text, lines, 2);
    Str8 error = {0};
    CHECK(db_import_correcoes(t.db, t.arena, td_correction(t.arena, id), S8("2026-11-21 20:00:00"),
                              nullptr, &error));
    td_open(&t, "red-eficiencia-servicos");
    CHECK_STR8(td_stage(&t), S8("discursiva-corrigida"));
    App *app = t.app;
    App_Disc *d = &app->disc;
    Rect rect = ui_rect(app->ui, disc_reader_text_id());
    CHECK(!rect_is_empty(rect));
    f32 line = DISC_LINE * app->scale;
    V2 first = v2(rect.x0 + 1.0f, rect.y0 + line * 0.5f);
    // O I sobre as letras.
    td_mouse(&t, first, false);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_TEXT);
    // Arrastar do começo da primeira linha até depois do fim dela: a linha inteira.
    td_button(&t, first, MOUSE_BUTTON_LEFT, true);
    CHECK(d->sel.dragging);
    td_mouse(&t, v2(rect.x1 - 1.0f, first.y), false);
    td_button(&t, v2(rect.x1 - 1.0f, first.y), MOUSE_BUTTON_LEFT, false);
    td_settle(&t);
    CHECK(!d->sel.dragging);
    CHECK_STR8(td_selected(&t), S8("A eficiência é dever do Estado."));
    CHECK_EQ_INT(d->mark_pick, -1);
    td_key_once(&t, KEY_C, MOD_CTRL);
    CHECK_STR8(t.output.clipboard, S8("A eficiência é dever do Estado."));
    // O arrasto que passa da borda de baixo rola a página; na coluna dos apontamentos, à direita da
    // folha, não.
    UI_Scroll page = ui_scroll(app->ui, app->content_id);
    f32 before = page.offset;
    td_button(&t, first, MOUSE_BUTTON_LEFT, true);
    V2 below = v2(rect.x0 + 40.0f, page.view.y1 - 2.0f);
    for (u32 i = 0; i < 5; i++) {
        td_mouse(&t, below, false);
    }
    CHECK(ui_scroll(app->ui, app->content_id).offset > before);
    f32 rolled = ui_scroll(app->ui, app->content_id).offset;
    V2 beside = v2(rect.x1 + 200.0f, page.view.y1 - 2.0f);
    for (u32 i = 0; i < 5; i++) {
        td_mouse(&t, beside, false);
    }
    CHECK(ui_scroll(app->ui, app->content_id).offset == rolled);
    td_button(&t, beside, MOUSE_BUTTON_LEFT, false);
    ui_scroll_to(app->ui, app->content_id, before, ui_motion(0));
    td_settle(&t);
    rect = ui_rect(app->ui, disc_reader_text_id());
    first = v2(rect.x0 + 1.0f, rect.y0 + line * 0.5f);
    V2 second = v2(rect.x0 + 1.0f, rect.y0 + line * 1.5f);
    // O duplo clique pega a palavra; o triplo, o parágrafo.
    td_frame(&t);
    for (u32 i = 0; i < 20; i++) {
        td_frame(&t); // longe do clique anterior no tempo
    }
    td_button(&t, second, MOUSE_BUTTON_LEFT, true);
    td_button(&t, second, MOUSE_BUTTON_LEFT, false);
    CHECK_EQ_INT(d->sel.anchor, d->sel.focus); // o clique simples só põe o ponto
    td_button(&t, second, MOUSE_BUTTON_LEFT, true);
    td_button(&t, second, MOUSE_BUTTON_LEFT, false);
    CHECK_STR8(td_selected(&t), S8("Ela"));
    td_button(&t, second, MOUSE_BUTTON_LEFT, true);
    td_button(&t, second, MOUSE_BUTTON_LEFT, false);
    CHECK_STR8(td_selected(&t), S8("Ela exige o bom uso dos recursos publicos."));
    // O clique fora tira a seleção.
    td_button(&t, v2(5.0f, 5.0f), MOUSE_BUTTON_LEFT, true);
    td_button(&t, v2(5.0f, 5.0f), MOUSE_BUTTON_LEFT, false);
    CHECK_EQ_INT(d->sel.anchor, d->sel.focus);
    // Ctrl+A com o ponteiro na folha: a resposta inteira.
    td_mouse(&t, first, false);
    td_key_once(&t, KEY_A, MOD_CTRL);
    CHECK_STR8(td_selected(&t), text);
    td_key_once(&t, KEY_C, MOD_CTRL);
    CHECK_STR8(t.output.clipboard, text);
    // O menu de contexto da folha: Copiar (habilitado com a seleção) e Selecionar tudo.
    td_button(&t, first, MOUSE_BUTTON_RIGHT, true);
    td_button(&t, first, MOUSE_BUTTON_RIGHT, false);
    td_frame(&t);
    CHECK(app->menu.open);
    CHECK_EQ_INT(app->menu.doc, disc_reader_text_id());
    App_MenuItem items[5];
    CHECK_EQ_INT(app_menu_items(app, nullptr, items), 2);
    CHECK(items[0].enabled);
    // O botão esquerdo com o menu aberto é do menu: a seleção fica para o Copiar.
    td_button(&t, first, MOUSE_BUTTON_LEFT, true);
    CHECK_STR8(td_selected(&t), text);
    td_button(&t, first, MOUSE_BUTTON_LEFT, false);
    if (!app->menu.open) {
        td_button(&t, first, MOUSE_BUTTON_RIGHT, true);
        td_button(&t, first, MOUSE_BUTTON_RIGHT, false);
        td_frame(&t);
    }
    CHECK(app->menu.open);
    td_key_once(&t, KEY_DOWN, 0);
    CHECK_EQ_INT(app->menu.active, 0);
    td_key_once(&t, KEY_ENTER, 0);
    CHECK(!app->menu.open);
    CHECK_STR8(t.output.clipboard, text);
    // Outra resposta mostrada (a página fechada e aberta de novo) nasce sem seleção.
    disc_close_answer(app);
    CHECK_EQ_INT(d->sel.anchor, d->sel.focus);
    td_free(&t);
}

// ---- Telas -------------------------------------------------------------------------------------

// Cada estado nos dois temas e em três tamanhos, sem cair (os sanitizadores olham).
TEST(test_disc_screens_sizes)
{
    static const i32 sizes[][2] = {{1920, 1040}, {1100, 800}, {760, 900}};
    for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
        for (u32 theme = 0; theme < 2; theme++) {
            TD t;
            td_init(&t, sizes[s][0], sizes[s][1]);
            app_set_theme(t.app, theme == 0 ? APP_THEME_LIGHT : APP_THEME_DARK);
            td_settle(&t);
            Str8 text = S8("A eficiência é dever do Estado e direito do cidadão.\nEla exige o bom "
                           "uso dos recursos publicos em cada serviço oferecido.");
            u32 lines[] = {0, (u32) str8_find(text, S8("Ela"), 0)};
            i64 id = td_answer(&t, "red-eficiencia-servicos", text, lines, 2);
            Str8 error = {0};
            CHECK(db_import_correcoes(t.db, t.arena, td_correction(t.arena, id),
                                      S8("2026-11-21 20:00:00"), nullptr, &error));
            app_open_discursive(t.app, (Str8) {0});
            td_settle(&t);
            td_open(&t, "red-eficiencia-servicos");
            CHECK_STR8(td_stage(&t), S8("discursiva-corrigida"));
            td_open(&t, "peca-parecer-dispensa");
            CHECK_STR8(td_stage(&t), S8("discursiva-folha"));
            td_open(&t, "cg-bioma-sc");
            CHECK_STR8(td_stage(&t), S8("discursiva-curta"));
            td_free(&t);
        }
    }
}

int main(void)
{
    RUN_TEST(test_disc_tab_and_open);
    RUN_TEST(test_disc_battery);
    RUN_TEST(test_disc_battery_reordered);
    RUN_TEST(test_disc_send_after_rewrite);
    RUN_TEST(test_disc_simulado);
    RUN_TEST(test_disc_simulado_pausa);
    RUN_TEST(test_disc_simulado_busy);
    RUN_TEST(test_disc_simulado_saida);
    RUN_TEST(test_disc_write_and_send);
    RUN_TEST(test_disc_draft);
    RUN_TEST(test_disc_draft_continuity);
    RUN_TEST(test_disc_draft_status);
    RUN_TEST(test_disc_format);
    RUN_TEST(test_disc_short);
    RUN_TEST(test_disc_correction_arrives);
    RUN_TEST(test_disc_margin);
    RUN_TEST(test_disc_select);
    RUN_TEST(test_disc_ref_at);
    RUN_TEST(test_disc_screens_sizes);
    return test_finish("discursivas_app");
}
