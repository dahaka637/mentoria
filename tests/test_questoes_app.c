// test_questoes_app.c — a aba Questões no app, com o edital real e as questões de treino
// (tests/dados/questoes-treino.json) num banco ":memory:": app_open_battery de outra aba e o
// voltar, responder (a tentativa é um evento imutável, com os segundos do relógio do app), a
// dificuldade percebida, marcar para revisão, pular, o teclado (A–E, 1–5, setas, X, Enter, R, T,
// Esc), o clique direito que risca, o fim da bateria com o resumo do banco, "Rever os erros", os
// estados vazios e as telas em vários tamanhos e nos dois temas.
//
// Lê internos (App.quest, a tabela de ids da UI) graças ao build em unidade única.

#include "base/base.c"
#include "markdown/markdown.c"
#include "db/db.c"
#include "png/png.c"
#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c"
#include "render/render.c"
#include "jpeg/jpeg.c"
#include "import/import.c" // o pedido de análise (Configurações)
#include "ui/ui.c"
#include "app/app.c"

#include "test.h"

#include <unistd.h> // getpid

static const u8 TQ_EDITAL[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const u8 TQ_TREINO[] = {
#embed "dados/questoes-treino.json"
};

#define TQ_BATTERY    "bateria-treino-licitacoes"
#define TQ_START_US   5000000u
#define TQ_FRAME_US   16667u
#define TQ_MAX_EVENTS 16

// A resposta certa de cada questão da bateria, como tecla (Certo = C, Errado = E no julgamento).
static const Key TQ_RIGHT[8] = {KEY_C, KEY_C, KEY_C, KEY_E, KEY_A, KEY_C, KEY_C, KEY_E};
static const Key TQ_WRONG[8] = {KEY_B, KEY_E, KEY_A, KEY_C, KEY_B, KEY_E, KEY_E, KEY_C};

typedef struct TQ {
    App *app;
    Db *db;
    Arena *arena;
    Bitmap target;
    InputEvent events[TQ_MAX_EVENTS];
    u32 event_count;
    Input input;
    u64 time_us;
    App_FrameOutput output;
    bool db_changed; // o vigia viu uma gravação de outro processo (entregue no próximo quadro)
} TQ;

static void tq_init(TQ *t, bool with_questions, i32 width, i32 height)
{
    *t = (TQ) {0};
    t->arena = arena_create(0);
    Str8 error = {0};
    t->db = db_open(t->arena, S8(":memory:"), &error);
    ASSERT(t->db != nullptr);
    bool ok =
        db_import_edital(t->db, t->arena, str8(TQ_EDITAL, sizeof(TQ_EDITAL)), nullptr, &error);
    ASSERT(ok);
    if (with_questions) {
        ok = db_import_questoes(t->db, t->arena, str8(TQ_TREINO, sizeof(TQ_TREINO)),
                                S8("2026-11-19 18:00:00"), nullptr, &error);
        ASSERT(ok);
    }
    t->app = app_create(&(App_Config) {.db = t->db});
    ASSERT(t->app != nullptr);
    app_set_reduce_motion(t->app, true);
    t->target = (Bitmap) {.pixels = PUSH_ARRAY(t->arena, u32, (u64) width * (u64) height),
                          .width = width,
                          .height = height,
                          .stride = width};
    t->time_us = TQ_START_US;
}

static void tq_free(TQ *t)
{
    app_destroy(t->app);
    db_close(t->db);
    arena_destroy(t->arena);
}

static void tq_frame(TQ *t)
{
    t->input.events = t->events;
    t->input.event_count = t->event_count;
    App_FrameInput frame = {
        .input = &t->input,
        .display_scale = 1.0f,
        .time_us = t->time_us,
        .local = {.year = 2026, .month = 11, .day = 19, .weekday = 4, .hour = 20, .minute = 42},
        .db_watched = true, // como a plataforma com o vigia do -wal: sem conferência periódica
        .db_changed = t->db_changed,
    };
    app_frame(t->app, &frame, t->target, &t->output);
    t->db_changed = false;
    t->event_count = 0;
    t->time_us += TQ_FRAME_US;
}

static void tq_settle(TQ *t)
{
    tq_frame(t);
    for (u32 i = 0; i < 8 && t->output.animating; i++) {
        tq_frame(t);
    }
}

static void tq_key(TQ *t, Key key)
{
    ASSERT(t->event_count + 2u <= TQ_MAX_EVENTS);
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key};
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key};
    tq_frame(t);
    tq_settle(t); // os cliques e as trocas de tela chegam no quadro seguinte
}

static void tq_click(TQ *t, V2 point, MouseButton button)
{
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = point};
    t->input.mouse_position = point;
    t->input.mouse_inside = true;
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN, .button = button, .position = point};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP, .button = button, .position = point};
    tq_frame(t);
    tq_settle(t);
}

// O mesmo, num banco em arquivo (`path`) que outra conexão pode prender (a do agente).
static void tq_init_file(TQ *t, Str8 path)
{
    *t = (TQ) {0};
    t->arena = arena_create(0);
    Str8 error = {0};
    t->db = db_open(t->arena, path, &error);
    ASSERT(t->db != nullptr);
    bool ok =
        db_import_edital(t->db, t->arena, str8(TQ_EDITAL, sizeof(TQ_EDITAL)), nullptr, &error) &&
        db_import_questoes(t->db, t->arena, str8(TQ_TREINO, sizeof(TQ_TREINO)),
                           S8("2026-11-19 18:00:00"), nullptr, &error);
    ASSERT(ok);
    t->app = app_create(&(App_Config) {.db = t->db});
    ASSERT(t->app != nullptr);
    app_set_reduce_motion(t->app, true);
    i32 width = 1280;
    i32 height = 800;
    t->target = (Bitmap) {.pixels = PUSH_ARRAY(t->arena, u32, (u64) width * (u64) height),
                          .width = width,
                          .height = height,
                          .stride = width};
    t->time_us = TQ_START_US;
}

// Abre a bateria de treino a partir do Cronograma e assenta.
static void tq_open(TQ *t)
{
    tq_settle(t);
    CHECK_EQ_INT(app_screen(t->app), APP_SCREEN_CRONOGRAMA);
    app_open_battery(t->app, S8(TQ_BATTERY));
    tq_settle(t);
}

// Escolhe, responde e vai para a próxima.
static void tq_answer(TQ *t, Key choice)
{
    tq_key(t, choice);
    tq_key(t, KEY_ENTER);
    tq_key(t, KEY_ENTER);
}

// Fechar o app com uma resposta na fila (o banco estava preso por outro processo, que soltou): a
// fila grava antes de as telas devolverem a memória delas (a bateria aberta é atualizada pela
// gravação), e a resposta está no banco depois.
TEST(test_questoes_close_with_queued_answer)
{
    Arena *names = arena_create(0);
    const char *dir = getenv("TMPDIR");
    Str8 path = str8_fmt(names, "%s/concurseiro-test-questoes-app-fila-%d.db",
                         dir != nullptr && dir[0] != '\0' ? dir : "/tmp", (int) getpid());
    for (u32 i = 0; i < 3; i++) {
        static const char *const suffixes[] = {"", "-wal", "-shm"};
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    TQ t;
    tq_init_file(&t, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    tq_open(&t);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    tq_answer(&t, KEY_A);
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    app_destroy(t.app); // sem outro quadro: a fila grava no fechamento
    t.app = nullptr;
    i64 count = 0;
    CHECK(db_query_i64(agent->conn, names, "SELECT count(*) FROM tentativa", "", &count, &error));
    CHECK_EQ_INT(count, 1);
    db_close(agent);
    db_close(t.db);
    arena_destroy(t.arena);
    for (u32 i = 0; i < 3; i++) {
        static const char *const suffixes[] = {"", "-wal", "-shm"};
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    arena_destroy(names);
}

static const Db_Question *tq_question(TQ *t, u32 index);

// Com o banco preso por um agente, a marcação para revisão entra na fila e a resposta seguinte
// entra atrás dela (a ordem do dono vale); solto o banco, as duas gravam, na ordem, e a questão
// aparece respondida e marcada.
TEST(test_questoes_answer_behind_queue)
{
    Arena *names = arena_create(0);
    const char *dir = getenv("TMPDIR");
    Str8 path = str8_fmt(names, "%s/concurseiro-test-questoes-app-ordem-%d.db",
                         dir != nullptr && dir[0] != '\0' ? dir : "/tmp", (int) getpid());
    static const char *const suffixes[] = {"", "-wal", "-shm"};
    for (u32 i = 0; i < 3; i++) {
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    TQ t;
    tq_init_file(&t, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    tq_open(&t);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    tq_key(&t, KEY_R); // marcar para revisão: presa
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    tq_key(&t, TQ_RIGHT[0]);
    tq_key(&t, KEY_ENTER); // responder: atrás da marcação, sem tentar
    CHECK_EQ_INT((i64) t.app->writes.count, 2);
    CHECK(!tq_question(&t, 0)->answered);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += APP_WRITES_RETRY_US;
    tq_settle(&t);
    tq_settle(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK(tq_question(&t, 0)->answered && tq_question(&t, 0)->marked_at.len > 0);
    i64 count = 0;
    CHECK(db_query_i64(agent->conn, names, "SELECT count(*) FROM tentativa", "", &count, &error));
    CHECK_EQ_INT(count, 1);
    i64 ordered = 0;
    CHECK(db_query_i64(agent->conn, names,
                       "SELECT (SELECT min(id) FROM mudanca WHERE dominio = 'questao' AND acao <> "
                       "'respondeu') < (SELECT max(id) FROM mudanca WHERE acao = 'respondeu')",
                       "", &ordered, &error));
    CHECK_EQ_INT(ordered, 1);
    db_close(agent);
    tq_free(&t);
    for (u32 i = 0; i < 3; i++) {
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    arena_destroy(names);
}

static void tq_wait(TQ *t, u32 seconds);

// Uma resposta presa na fila quando o app fecha (o banco ainda preso) vai para o arquivo de
// recuperação, e a abertura seguinte a grava com tudo: a questão, a alternativa, a bateria e o
// tempo (o arquivo guarda os textos da tentativa, que a leitura liga de volta).
TEST(test_questoes_answer_recovered)
{
    Arena *names = arena_create(0);
    const char *tmp = getenv("TMPDIR");
    Str8 dir = str8_fmt(names, "%s/concurseiro-test-questoes-recuperacao-%d",
                        tmp != nullptr && tmp[0] != '\0' ? tmp : "/tmp", (int) getpid());
    Str8 error = {0};
    CHECK(file_make_dirs(names, dir, &error));
    Str8 path = str8_fmt(names, "%.*s/banco.db", (int) dir.len, (const char *) dir.data);
    TQ t;
    tq_init_file(&t, path);
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    tq_open(&t);
    tq_wait(&t, 7);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    tq_key(&t, TQ_WRONG[0]);
    tq_key(&t, KEY_ENTER);
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    app_writes_flush(t.app, 1); // o fechamento que desiste: a fila vai para o arquivo
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    app_destroy(t.app);
    // A abertura seguinte: a resposta volta à fila e grava.
    t.app = app_create(&(App_Config) {.db = t.db});
    ASSERT(t.app != nullptr);
    app_set_reduce_motion(t.app, true);
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    tq_settle(&t);
    tq_settle(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    i64 count = 0;
    CHECK(db_query_i64(agent->conn, names,
                       "SELECT count(*) FROM tentativa WHERE questao = 'ce-modalidades-01' AND "
                       "bateria = '" TQ_BATTERY "' AND segundos >= 7 AND certa = 0",
                       "", &count, &error));
    CHECK_EQ_INT(count, 1);
    db_close(agent);
    tq_free(&t);
    static const char *const files[] = {"banco.db", "banco.db-wal", "banco.db-shm",
                                        "fila-pendente.bin"};
    for (u32 i = 0; i < ARRAY_COUNT(files); i++) {
        (void) remove(str8_to_cstr(
            names, str8_fmt(names, "%.*s/%s", (int) dir.len, (const char *) dir.data, files[i])));
    }
    (void) file_remove_dir(names, dir, &error);
    arena_destroy(names);
}

// "Ver as questões" de um tópico no Edital (quest_open_item): a aba Questões abre no acervo, com a
// matéria e o tópico do item já escolhidos; uma bateria aberta antes fecha.
TEST(test_questoes_open_from_edital)
{
    TQ t;
    tq_init(&t, true, 1280, 800);
    tq_open(&t); // uma bateria aberta: a ida ao acervo a fecha
    App_Quest *q = &t.app->quest;
    CHECK(q->view == APP_QUEST_SOLVE);
    Str8 item = S8("concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/"
                   "licitacoes-contratos/licitacao/modalidades");
    quest_open_item(t.app, item);
    tq_settle(&t);
    tq_settle(&t);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_QUESTOES);
    CHECK(q->view == APP_QUEST_HOME && !q->battery_ok);
    CHECK(q->home_tab == APP_QUEST_TAB_STOCK);
    CHECK_EQ_INT(q->goto_item_len, 0); // consumido pela carga
    CHECK(q->nav_materia >= 0 && (u32) q->nav_materia < q->home.materia_count);
    if (q->nav_materia >= 0 && (u32) q->nav_materia < q->home.materia_count) {
        const Db_QuestionMateriaRow *materia = &q->home.materias[q->nav_materia];
        CHECK(str8_starts_with(item, materia->materia));
        CHECK(q->nav_topic >= 0 && (u32) q->nav_topic < materia->topic_count);
        if (q->nav_topic >= 0 && (u32) q->nav_topic < materia->topic_count) {
            CHECK(str8_starts_with(item, materia->topics[q->nav_topic].item));
        }
    }
    tq_free(&t);
}

// O agente reescreve uma questão da bateria (uma versão nova) enquanto o dono a resolve: o app relê
// a bateria no lugar (o texto novo aparece antes da resposta, com um aviso), o resolver continua
// onde estava e a resposta seguinte é gravada com a versão nova, a que a tela mostrou (antes, o
// banco recusava a resposta da versão velha e o dono tinha de reabrir a bateria).
TEST(test_questoes_external_change_while_solving)
{
    Arena *names = arena_create(0);
    const char *dir = getenv("TMPDIR");
    Str8 path = str8_fmt(names, "%s/concurseiro-test-questoes-app-externa-%d.db",
                         dir != nullptr && dir[0] != '\0' ? dir : "/tmp", (int) getpid());
    static const char *const suffixes[] = {"", "-wal", "-shm"};
    for (u32 i = 0; i < 3; i++) {
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    TQ t;
    tq_init_file(&t, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    tq_open(&t);
    tq_answer(&t, TQ_RIGHT[0]);
    App_Quest *q = &t.app->quest;
    CHECK(q->view == APP_QUEST_SOLVE && q->current == 1);
    i32 before = tq_question(&t, 1)->version;

    // O agente relê e reimporta as questões (um lote novo, escrito depois da importação de
    // antes) com o enunciado da segunda reescrito.
    struct {
        Str8 from, to;
    } edits[] = {
        {S8("O pregão é a modalidade adequada"),
         S8("Enunciado reescrito pelo agente: o pregão é adequado")},
        {S8("\"escrito_em\": \"2026-11-19 12:00:00\""),
         S8("\"escrito_em\": \"2026-11-19 20:42:00\"")},
        {S8("\"questoes-treino-2026-11-19\""), S8("\"questoes-treino-2026-11-19-b\"")},
    };
    Str8 changed = str8(TQ_TREINO, sizeof(TQ_TREINO));
    for (u32 e = 0; e < ARRAY_COUNT(edits); e++) {
        u64 at = str8_find(changed, edits[e].from, 0);
        ASSERT(at < changed.len);
        changed = str8_fmt(names, "%.*s%.*s%.*s", (int) at, (const char *) changed.data,
                           (int) edits[e].to.len, (const char *) edits[e].to.data,
                           (int) (changed.len - at - edits[e].from.len),
                           (const char *) changed.data + at + edits[e].from.len);
    }
    CHECK(db_import_questoes(agent, names, changed, S8("2026-11-19 20:43:00"), nullptr, &error));
    t.db_changed = true;
    tq_settle(&t);
    tq_settle(&t);
    CHECK(q->view == APP_QUEST_SOLVE && q->battery_ok);
    CHECK_EQ_INT(q->current, 1);
    CHECK(tq_question(&t, 0)->answered);
    i32 shown = tq_question(&t, 1)->version;
    CHECK_EQ_INT(shown, before + 1);
    CHECK(str8_find(tq_question(&t, 1)->statement, S8("reescrito pelo agente"), 0) <
          tq_question(&t, 1)->statement.len);
    CHECK(str8_find(t.app->notice, S8("atualizou esta questão"), 0) < t.app->notice.len);

    // A resposta seguinte: gravada, com a versão que estava na tela.
    tq_answer(&t, TQ_RIGHT[1]);
    i64 count = 0;
    CHECK(db_query_i64(agent->conn, names, "SELECT count(*) FROM tentativa", "", &count, &error));
    CHECK_EQ_INT(count, 2);
    i64 version = 0;
    CHECK(db_query_i64(agent->conn, names,
                       "SELECT versao FROM tentativa WHERE questao = 'ce-modalidades-02'", "",
                       &version, &error));
    CHECK_EQ_INT(version, shown);
    db_close(agent);
    tq_free(&t);
    for (u32 i = 0; i < 3; i++) {
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    arena_destroy(names);
}

// O acervo aberto relido quando um agente importa questões: ele continua no mesmo tópico, pela
// chave. Uma questão presa à própria matéria faz o Geral aparecer primeiro, e todos os tópicos
// andam uma posição: antes, a posição velha abria o Geral no lugar do tópico.
TEST(test_questoes_stock_keeps_topic)
{
    Arena *names = arena_create(0);
    const char *dir = getenv("TMPDIR");
    Str8 path = str8_fmt(names, "%s/concurseiro-test-questoes-app-acervo-%d.db",
                         dir != nullptr && dir[0] != '\0' ? dir : "/tmp", (int) getpid());
    static const char *const suffixes[] = {"", "-wal", "-shm"};
    for (u32 i = 0; i < 3; i++) {
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    TQ t;
    tq_init_file(&t, path);
    Str8 error = {0};
    Db *agent =
        db_open_with(names, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(agent != nullptr);
    app_set_screen(t.app, APP_SCREEN_QUESTOES);
    tq_settle(&t);
    App_Quest *q = &t.app->quest;
    q->act = APP_QUEST_ACT_HOME_MATERIA;
    q->act_arg = 0;
    for (u32 i = 0; i < q->home.materia_count; i++) {
        if (q->home.materias[i].total > 0) {
            q->act_arg = (i32) i; // a matéria das questões de treino
            break;
        }
    }
    tq_settle(&t);
    q->act = APP_QUEST_ACT_HOME_TOPIC;
    q->act_arg = 0;
    tq_settle(&t);
    ASSERT(q->nav_materia >= 0 && q->nav_topic == 0);
    const Db_QuestionMateriaRow *materia = &q->home.materias[q->nav_materia];
    Str8 item = str8_copy(names, materia->topics[0].item);
    Str8 materia_key = str8_copy(names, materia->materia);
    CHECK(!materia->topics[0].general);
    // Uma questão presa à matéria (a segunda do treino, com outra chave).
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(
              agent->conn,
              "SELECT json_object('formato', 'concurseiro-questoes', 'versao', 1, 'lote', "
              "json_object('chave', 'acervo-geral', 'autor', 'codex', 'escrito_em', "
              "'2026-11-19 20:42:00'), 'questoes', json_array(json_set(json_extract(?1, "
              "'$.questoes[1]'), '$.chave', 'ce-geral-01', '$.itens', json_array(?2))))",
              -1, &stmt, nullptr) == SQLITE_OK);
    db_bind_text(stmt, 1, str8(TQ_TREINO, sizeof(TQ_TREINO)));
    db_bind_text(stmt, 2, materia_key);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    Str8 file = str8_copy(names, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    CHECK(db_import_questoes(agent, names, file, S8("2026-11-19 20:43:00"), nullptr, &error));
    t.db_changed = true;
    tq_settle(&t);
    tq_settle(&t);
    ASSERT(q->nav_materia >= 0 && q->nav_topic >= 0);
    materia = &q->home.materias[q->nav_materia];
    CHECK(materia->topic_count > 1 && materia->topics[0].general); // o Geral entrou antes
    CHECK_EQ_INT(q->nav_topic, 1);
    CHECK_STR8(materia->topics[q->nav_topic].item, item);
    db_close(agent);
    tq_free(&t);
    for (u32 i = 0; i < 3; i++) {
        (void) remove(str8_to_cstr(names, str8_fmt(names, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    arena_destroy(names);
}

static const Db_Question *tq_question(TQ *t, u32 index)
{
    ASSERT(t->app->quest.battery.questions != nullptr &&
           index < t->app->quest.battery.question_count);
    return &t->app->quest.battery.questions[index];
}

// A bateria lida do banco (fora do app) para conferir o que ele gravou.
static Db_Battery tq_db(TQ *t)
{
    Db_Battery out = {0};
    Str8 error = {0};
    bool ok = db_load_battery(t->db, t->arena, S8(TQ_BATTERY), &out, &error);
    ASSERT(ok && out.questions != nullptr);
    return out;
}

// A tira de números do cabeçalho do resolver: no máximo 10 por vez, a mostrada no meio da janela.
TEST(test_questoes_strip_window)
{
    u32 first = 99;
    CHECK_EQ_INT(quest_strip_window(8, 3, 20, &first), 8);
    CHECK_EQ_INT(first, 0);
    CHECK_EQ_INT(quest_strip_window(30, 0, 20, &first), 10);
    CHECK_EQ_INT(first, 0);
    CHECK_EQ_INT(quest_strip_window(30, 15, 20, &first), 10);
    CHECK_EQ_INT(first, 10);
    CHECK_EQ_INT(quest_strip_window(30, 29, 20, &first), 10);
    CHECK_EQ_INT(first, 20);
    CHECK_EQ_INT(quest_strip_window(30, 15, 4, &first), 4); // a janela estreita: os que cabem
    CHECK_EQ_INT(first, 13);
}

// A dificuldade média percebida do fim: a média das marcadas (1 a 3), arredondada.
TEST(test_questoes_end_difficulty)
{
    struct {
        u32 counts[3];
        const char *expected;
    } cases[] = {
        {{0, 0, 0}, ""},      {{2, 0, 0}, "Fácil"},   {{0, 3, 0}, "Média"}, {{1, 1, 1}, "Média"},
        {{1, 1, 0}, "Média"}, {{0, 1, 1}, "Difícil"}, {{3, 1, 0}, "Fácil"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Db_BatteryResult r = {0};
        memcpy(r.perceived_counts, cases[i].counts, sizeof(r.perceived_counts));
        CHECK_STR8(quest_end_difficulty(&r), str8_cstr(cases[i].expected));
    }
}

TEST(test_questoes_open_and_back)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_QUESTOES);
    CHECK_EQ_INT(q->view, APP_QUEST_SOLVE);
    CHECK(q->battery_ok);
    CHECK_EQ_INT(q->battery.question_count, 8);
    CHECK_EQ_INT(q->current, 0);
    CHECK(q->from_other);
    CHECK_EQ_INT(q->origin, APP_SCREEN_CRONOGRAMA);
    CHECK_STR8(app_questoes_stage(t.app), S8("resolver"));
    CHECK(q->doc_statement != nullptr);
    CHECK(q->doc_text != nullptr); // a primeira questão tem texto-base
    // Esc volta para a tela de origem e a bateria sai da memória.
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    CHECK(!q->battery_ok);
    CHECK_EQ_INT(q->view, APP_QUEST_HOME);
    CHECK_STR8(app_questoes_stage(t.app), S8(""));
    // De novo, e agora o clique no "voltar" do cabeçalho (o pedido vale no quadro seguinte).
    app_open_battery(t.app, S8(TQ_BATTERY));
    tq_settle(&t);
    CHECK_EQ_INT(q->view, APP_QUEST_SOLVE);
    // O "voltar" no começo da coluna do resolver (até QUEST_READ_WIDTH, centrada na coluna).
    const App_Layout *l = &t.app->layout;
    f32 inner = l->width - l->menu - 2.0f * l->margin;
    f32 column_x = l->menu + l->margin + (inner - l->column) * 0.5f;
    f32 read_x = column_x + (l->column - MIN(QUEST_READ_WIDTH, l->column)) * 0.5f;
    tq_click(&t, v2((read_x + 30.0f) * t.app->scale, 48.0f * t.app->scale), MOUSE_BUTTON_LEFT);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    tq_free(&t);
}

TEST(test_questoes_invalid_battery)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_settle(&t);
    app_open_battery(t.app, S8("nao-existe"));
    tq_settle(&t);
    App_Quest *q = &t.app->quest;
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_QUESTOES);
    CHECK(!q->battery_ok);
    CHECK(q->battery_error.len > 0);
    tq_key(&t, KEY_ESCAPE); // sai do estado de erro
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    tq_free(&t);
}

TEST(test_questoes_answer_is_recorded)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    // Escolher não grava; Enter sem escolha não faz nada.
    tq_key(&t, KEY_ENTER);
    CHECK(!tq_question(&t, 0)->answered);
    tq_key(&t, KEY_B);
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    Db_Battery before = tq_db(&t);
    CHECK(!before.questions[0].answered);
    // Sete segundos de relógio na questão e Enter: a tentativa leva os segundos e a escolha.
    t.time_us += 7ull * 1000000ull;
    tq_key(&t, KEY_ENTER);
    const Db_Question *answered = tq_question(&t, 0);
    CHECK(answered->answered);
    CHECK_STR8(answered->attempt.answer, S8("B"));
    CHECK(!answered->attempt.correct);
    CHECK(answered->attempt.seconds >= 7 && answered->attempt.seconds <= 8);
    CHECK_STR8(app_questoes_stage(t.app), S8("correcao"));
    Db_Battery after = tq_db(&t);
    CHECK(after.questions[0].answered);
    CHECK_STR8(after.questions[0].attempt.answer, S8("B"));
    CHECK_EQ_INT(after.questions[0].attempt.seconds, answered->attempt.seconds);
    CHECK_STR8(after.questions[0].attempt.context, S8("treino"));
    CHECK_STR8(after.questions[0].attempt.battery, S8(TQ_BATTERY));
    CHECK_EQ_INT(after.summary.done, 1);
    // Imutável: outro Enter só avança; não grava uma segunda tentativa na questão.
    tq_key(&t, KEY_ENTER);
    CHECK_EQ_INT(q->current, 1);
    CHECK_STR8(app_questoes_stage(t.app), S8("resolver"));
    after = tq_db(&t);
    CHECK_EQ_INT(after.questions[0].attempt_count, 1);
    CHECK_EQ_INT(after.summary.done, 1);
    // Voltar à primeira mostra a correção, com a escolha do banco; escolher não muda a resposta.
    tq_key(&t, KEY_LEFT);
    CHECK_EQ_INT(q->current, 0);
    CHECK_STR8(app_questoes_stage(t.app), S8("correcao"));
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    tq_key(&t, KEY_D);
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    // Dentro de uma bateria não se responde de novo: o resultado é a primeira tentativa.
    q->act = APP_QUEST_ACT_RESET;
    tq_settle(&t);
    CHECK(tq_question(&t, 0)->answered);
    CHECK_STR8(app_questoes_stage(t.app), S8("correcao"));
    tq_free(&t);
}

// A sequência conta na ordem em que as questões foram respondidas (a das tentativas), não na da
// bateria; duas no mesmo segundo ficam na ordem em que foram dadas.
TEST(test_sequencia_na_ordem_respondida)
{
    Db_Question qs[3] = {
        {.answered = true,
         .attempt = {.id = 3, .correct = true, .at = APP_STR8_INIT("2026-11-22T10:00:03")}},
        {.answered = true,
         .attempt = {.id = 2, .correct = false, .at = APP_STR8_INIT("2026-11-22T10:00:02")}},
        {.answered = true,
         .attempt = {.id = 1, .correct = true, .at = APP_STR8_INIT("2026-11-22T10:00:01")}},
    };
    App_Quest q = {.battery_ok = true};
    q.battery.questions = qs;
    q.battery.question_count = 3;
    // Respondidas: 3ª (certa), 2ª (errada), 1ª (certa): a sequência até a última é 1, não 0.
    Quest_Tally t = quest_tally(&q);
    CHECK_EQ_INT(t.answered, 3);
    CHECK_EQ_INT(t.correct, 2);
    CHECK_EQ_INT(t.streak, 1);
    qs[1].attempt.correct = true;
    CHECK_EQ_INT(quest_tally(&q).streak, 3);
    // A errada e a certa seguinte no mesmo segundo: a certa conta (antes, pelo instante, não).
    qs[1] = (Db_Question) {
        .answered = true,
        .attempt = {.id = 2, .correct = false, .at = APP_STR8_INIT("2026-11-22T10:00:03")}};
    CHECK_EQ_INT(quest_tally(&q).streak, 1);
}

// A revisão percorre também as discursivas: a curta conferida errada e a marcada entram; a longa
// corrigida sem marca, não; a objetiva certa, não.
TEST(test_questoes_review_discursives)
{
    Db_Question qs[1] = {
        {.answered = true,
         .attempt = {.id = 1, .correct = true, .at = APP_STR8_INIT("2026-11-22T10:00:01")}},
    };
    Db_DiscursiveSummary ds[3] = {
        {.kind = DB_DISC_DISCURSIVA, .state = DB_DISC_CORRECTED, .grade = 300, .grade_max = 1000},
        {.kind = DB_DISC_CURTA, .state = DB_DISC_CHECKED, .verdict = DB_VERDICT_WRONG},
        {.kind = DB_DISC_REDACAO,
         .state = DB_DISC_PENDING,
         .marked_at = APP_STR8_INIT("2026-11-22 10:00:00")},
    };
    App_Quest q = {.battery_ok = true};
    q.battery.questions = qs;
    q.battery.question_count = 1;
    q.battery_discs.items = ds;
    q.battery_discs.count = 3;
    CHECK_EQ_INT(quest_next_review(&q, 0), 2); // a curta errada (o lugar 1 é a longa sem marca)
    CHECK_EQ_INT(quest_next_review(&q, 3), 3); // a redação marcada
    CHECK_EQ_INT(quest_next_review(&q, 4), UINT32_MAX);
    CHECK_EQ_INT(quest_review_total(&q), 2);
    CHECK_EQ_INT(quest_review_count(&q), 2); // o "2 para rever nesta bateria" do resolver
}

// A bateria que não abriu oferece "Tentar de novo", que a lê outra vez. A falha: uma visão
// temporária com o nome da tabela, sem as colunas da leitura.
TEST(test_questoes_retry_battery)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW bateria_questao AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    app_open_battery(t.app, S8(TQ_BATTERY));
    tq_settle(&t);
    CHECK(!t.app->quest.battery_ok);
    CHECK(t.app->quest.battery_error.len > 0);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.bateria_questao", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    t.app->quest.act = APP_QUEST_ACT_RETRY;
    tq_settle(&t);
    CHECK(t.app->quest.battery_ok);
    CHECK_STR8(app_questoes_stage(t.app), S8("resolver"));
    tq_free(&t);
}

// Na tabela do fim, o tópico se reconhece pelo último trecho do caminho; dois que terminam igual
// levam o de cima.
TEST(test_questoes_end_topic_names)
{
    Db_BatteryTopicResult topics[3] = {
        {.label = APP_STR8_INIT("Licitações › Licitação › Princípios")},
        {.label = APP_STR8_INIT("Direito Administrativo › Atos › Princípios")},
        {.label = APP_STR8_INIT("Licitações › Contratação direta")},
    };
    Db_BatteryResult r = {.topics = topics, .topic_count = 3};
    CHECK_STR8(quest_end_topic_name(&r, 0), S8("Licitação › Princípios"));
    CHECK_STR8(quest_end_topic_name(&r, 1), S8("Atos › Princípios"));
    CHECK_STR8(quest_end_topic_name(&r, 2), S8("Contratação direta"));
    CHECK_STR8(quest_end_tail(S8("Sem caminho"), 2), S8("Sem caminho"));
}

// A origem comum da lista do tópico: as geradas com o mesmo autor e a mesma validação viram a nota
// única; a prova real fica de fora (mostra a dela); uma validação diferente desfaz o grupo; uma só
// gerada não agrupa.
TEST(test_questoes_common_origin)
{
    TQ t;
    tq_init(&t, false, 1280, 800);
    Db_Question qs[3] = {
        {.origin = APP_STR8_INIT("gerada"),
         .origin_name = APP_STR8_INIT("Gerada por IA"),
         .author = APP_STR8_INIT("claude"),
         .validated_on = APP_STR8_INIT("2026-11-19")},
        {.origin = APP_STR8_INIT("real"),
         .origin_name = APP_STR8_INIT("Prova real"),
         .banca = APP_STR8_INIT("FEPESE"),
         .year = 2023},
        {.origin = APP_STR8_INIT("gerada"),
         .origin_name = APP_STR8_INIT("Gerada por IA"),
         .author = APP_STR8_INIT("claude"),
         .validated_on = APP_STR8_INIT("2026-11-19")},
    };
    Db_QuestionList list = {.questions = qs, .count = 3};
    CHECK_STR8(quest_common_origin(t.app, &list), S8("Gerada por IA · Claude · validada em 19/11"));
    CHECK_STR8(quest_common_origin_note(t.app, &list),
               S8("Questões geradas por IA · Claude · validadas em 19/11"));
    qs[2].validated_on = S8("2026-11-20");
    CHECK_EQ_INT(quest_common_origin(t.app, &list).len, 0);
    list.count = 2; // uma gerada só
    CHECK_EQ_INT(quest_common_origin(t.app, &list).len, 0);
    tq_free(&t);
}

// `seconds` segundos de relógio, um quadro por segundo (um salto maior que 3 s é o tempo de outra
// aba, que o resolver não conta).
static void tq_wait(TQ *t, u32 seconds)
{
    for (u32 i = 0; i < seconds; i++) {
        t->time_us += 1000000ull;
        tq_frame(t);
    }
}

// Voltar à bateria depois de uma hora em outra tela: o relógio da questão começa na volta (o
// quadro antigo do resolver não desconta nada do intervalo novo, que antes ia para o futuro e
// gravava o teto de tempo na primeira resposta).
TEST(test_questoes_clock_after_return)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    tq_wait(&t, 2);
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    t.time_us += 3600ull * 1000000ull;
    tq_settle(&t);
    app_open_battery(t.app, S8(TQ_BATTERY));
    tq_settle(&t);
    CHECK_STR8(app_questoes_stage(t.app), S8("resolver"));
    tq_wait(&t, 2);
    i32 shown = quest_question_seconds(t.app, 0);
    CHECK(shown >= 2 && shown <= 5);
    tq_key(&t, KEY_B);
    tq_key(&t, KEY_ENTER);
    const Db_Question *answered = tq_question(&t, 0);
    CHECK(answered->answered);
    CHECK(answered->attempt.seconds >= 2 && answered->attempt.seconds <= 5);
    tq_free(&t);
}

// Pular uma questão não tira da bateria o tempo gasto nela (o total somava só as respondidas e a
// questão atual, e voltava a quase zero ao pular).
TEST(test_questoes_battery_time_skip)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    tq_wait(&t, 40);
    i64 before = quest_battery_seconds(t.app);
    CHECK(before >= 40);
    tq_key(&t, KEY_RIGHT); // pula a primeira sem responder
    CHECK_EQ_INT(t.app->quest.current, 1);
    tq_wait(&t, 2);
    CHECK(quest_battery_seconds(t.app) >= before + 2);
    tq_free(&t);
}

// A pausa da bateria (o botão do rodapé ou P): o cronômetro para e o tempo pausado não vai para a
// questão; P de novo continua, e responder grava só o tempo corrido.
TEST(test_questoes_pause)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    tq_wait(&t, 5);
    i32 before = quest_question_seconds(t.app, 0);
    CHECK(before >= 5 && before <= 6);
    tq_key(&t, KEY_P);
    CHECK(q->paused);
    tq_wait(&t, 60); // um minuto pausado
    CHECK_EQ_INT(quest_question_seconds(t.app, 0), before);
    tq_key(&t, KEY_P);
    CHECK(!q->paused);
    tq_wait(&t, 3);
    tq_key(&t, KEY_B);
    tq_key(&t, KEY_ENTER);
    const Db_Question *answered = tq_question(&t, 0);
    CHECK(answered->answered);
    CHECK(answered->attempt.seconds >= before + 3 && answered->attempt.seconds <= before + 4);
    // Pausar e ir a outra questão retoma o cronômetro.
    tq_key(&t, KEY_P);
    CHECK(q->paused);
    tq_key(&t, KEY_RIGHT);
    CHECK(!q->paused && q->current == 1);
    tq_free(&t);
}

TEST(test_questoes_difficulty_and_mark)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    // Antes de responder, 1–3 escolhem a alternativa (não a dificuldade).
    tq_key(&t, KEY_DIGIT_3);
    CHECK_EQ_INT(q->slots[0].chosen, 2);
    tq_key(&t, KEY_ENTER); // C: certa
    CHECK(tq_question(&t, 0)->attempt.correct);
    tq_key(&t, KEY_DIGIT_3);
    CHECK_STR8(tq_question(&t, 0)->attempt.perceived, S8("dificil"));
    Db_Battery db = tq_db(&t);
    CHECK_STR8(db.questions[0].attempt.perceived, S8("dificil"));
    tq_key(&t, KEY_DIGIT_1);
    db = tq_db(&t);
    CHECK_STR8(db.questions[0].attempt.perceived, S8("facil"));
    tq_key(&t, KEY_DIGIT_1); // a mesma de novo tira a escolha
    db = tq_db(&t);
    CHECK_EQ_INT(db.questions[0].attempt.perceived.len, 0);
    // Marcar para revisão (R) grava e desmarca.
    tq_key(&t, KEY_R);
    CHECK(tq_question(&t, 0)->marked_at.len > 0);
    db = tq_db(&t);
    CHECK(db.questions[0].marked_at.len > 0);
    CHECK_EQ_INT(db.summary.marked, 1);
    tq_key(&t, KEY_R);
    db = tq_db(&t);
    CHECK_EQ_INT(db.questions[0].marked_at.len, 0);
    CHECK_EQ_INT(db.summary.marked, 0);
    tq_free(&t);
}

TEST(test_questoes_keyboard)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    // ↑ e ↓ andam pela escolha; A–E e 1–5 escolhem; a letra fora da questão não faz nada.
    tq_key(&t, KEY_DOWN);
    CHECK_EQ_INT(q->slots[0].chosen, 0);
    tq_key(&t, KEY_DOWN);
    tq_key(&t, KEY_DOWN);
    CHECK_EQ_INT(q->slots[0].chosen, 2);
    tq_key(&t, KEY_UP);
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    tq_key(&t, KEY_E);
    CHECK_EQ_INT(q->slots[0].chosen, 4);
    tq_key(&t, KEY_DIGIT_2);
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    // Riscar a escolhida a desfaz a escolha.
    quest_strike(t.app, 1);
    CHECK((q->slots[0].struck & 2u) != 0);
    CHECK_EQ_INT(q->slots[0].chosen, -1);
    quest_strike(t.app, 1);
    CHECK_EQ_INT(q->slots[0].struck, 0);
    // S pula (sem gravar) e a pulada continua para depois; → e ← navegam.
    tq_key(&t, KEY_S);
    CHECK_EQ_INT(q->current, 1);
    Db_Battery db = tq_db(&t);
    CHECK_EQ_INT(db.summary.done, 0);
    // Certo/Errado: C e E escolhem; 1 e 2 também.
    tq_key(&t, KEY_E);
    CHECK_EQ_INT(q->slots[1].chosen, 1);
    tq_key(&t, KEY_C);
    CHECK_EQ_INT(q->slots[1].chosen, 0);
    tq_key(&t, KEY_DIGIT_3);
    CHECK_EQ_INT(q->slots[1].chosen, 0); // não há terceira opção no julgamento
    tq_key(&t, KEY_LEFT);
    CHECK_EQ_INT(q->current, 0);
    tq_key(&t, KEY_LEFT);
    CHECK_EQ_INT(q->current, 0);
    tq_key(&t, KEY_RIGHT);
    CHECK_EQ_INT(q->current, 1);
    tq_free(&t);
}

TEST(test_questoes_right_click_strikes)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    CHECK_EQ_INT(q->alt_count, 5);
    Rect rect = ui_rect(t.app->ui, q->alt_ids[3]);
    CHECK(!rect_is_empty(rect));
    V2 center = v2((rect.x0 + rect.x1) * 0.5f, (rect.y0 + rect.y1) * 0.5f);
    tq_click(&t, center, MOUSE_BUTTON_RIGHT);
    CHECK((q->slots[0].struck & 8u) != 0);
    CHECK_EQ_INT(q->slots[0].chosen, -1);
    // O clique esquerdo escolhe a alternativa sob o ponteiro.
    Rect other = ui_rect(t.app->ui, q->alt_ids[1]);
    tq_click(&t, v2((other.x0 + other.x1) * 0.5f, (other.y0 + other.y1) * 0.5f), MOUSE_BUTTON_LEFT);
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    // Depois de responder, o clique direito não risca.
    tq_key(&t, KEY_ENTER);
    tq_click(&t, center, MOUSE_BUTTON_RIGHT);
    CHECK_EQ_INT(q->slots[0].struck & ~8u, 0);
    tq_free(&t);
}

TEST(test_questoes_buttons)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    // Escolhida a alternativa, o clique em Responder (o pedido que ele deixa) grava a tentativa.
    tq_key(&t, KEY_C);
    CHECK_EQ_INT(q->slots[0].chosen, 2);
    q->act = APP_QUEST_ACT_ANSWER; // o que o clique no botão deixa para o quadro seguinte
    tq_frame(&t);
    CHECK(tq_question(&t, 0)->answered);
    CHECK(tq_question(&t, 0)->attempt.correct);
    // O mapa da bateria: o segmento de uma questão respondida volta a ela.
    q->act = APP_QUEST_ACT_NEXT;
    tq_frame(&t);
    CHECK_EQ_INT(q->current, 1);
    q->act = APP_QUEST_ACT_GOTO;
    q->act_arg = 0;
    tq_frame(&t);
    CHECK_EQ_INT(q->current, 0);
    tq_free(&t);
}

TEST(test_questoes_finish_and_review)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_open(&t);
    App_Quest *q = &t.app->quest;
    // Oito respostas: a 3ª, a 5ª e a 8ª erradas.
    for (u32 i = 0; i < 8; i++) {
        bool wrong = i == 2 || i == 4 || i == 7;
        tq_answer(&t, wrong ? TQ_WRONG[i] : TQ_RIGHT[i]);
    }
    CHECK_EQ_INT(q->view, APP_QUEST_END);
    CHECK_STR8(app_questoes_stage(t.app), S8("fim"));
    CHECK(q->result_ok);
    CHECK_EQ_INT(q->result.answered, 8);
    CHECK_EQ_INT(q->result.correct, 5);
    CHECK_EQ_INT(q->result.wrong, 3);
    CHECK(q->result.topic_count >= 3);
    CHECK(q->result.best_streak >= 2);
    // Rever questões: o resolver, na correção da primeira errada (com a explicação aberta); Enter
    // (a Próxima) anda só entre as erradas e, depois da última, volta ao fim.
    tq_key(&t, KEY_R);
    CHECK_EQ_INT(q->view, APP_QUEST_SOLVE);
    CHECK(q->reviewing);
    CHECK_EQ_INT(q->current, 2);
    CHECK_STR8(app_questoes_stage(t.app), S8("revisao"));
    tq_settle(&t);
    CHECK(q->doc_statement != nullptr && q->doc_explain != nullptr);
    tq_key(&t, KEY_ENTER);
    CHECK_EQ_INT(q->current, 4);
    tq_key(&t, KEY_ENTER);
    CHECK_EQ_INT(q->current, 7);
    tq_key(&t, KEY_ENTER);
    CHECK_EQ_INT(q->view, APP_QUEST_END);
    CHECK(!q->reviewing);
    // De novo, e Esc volta ao resultado.
    tq_key(&t, KEY_R);
    CHECK(q->reviewing && q->current == 2);
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(q->view, APP_QUEST_END);
    CHECK(!q->reviewing);
    // Esc no fim volta à tela de origem.
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    // Reabrir uma bateria toda respondida cai no fim; com o pedido de revisão, na primeira errada.
    app_open_battery(t.app, S8(TQ_BATTERY));
    tq_settle(&t);
    CHECK_EQ_INT(q->view, APP_QUEST_END);
    tq_key(&t, KEY_ESCAPE);
    q->request_review = true;
    app_open_battery(t.app, S8(TQ_BATTERY));
    tq_settle(&t);
    CHECK(q->view == APP_QUEST_SOLVE && q->reviewing && q->current == 2);
    tq_free(&t);
}

TEST(test_questoes_home)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_settle(&t);
    app_set_screen(t.app, APP_SCREEN_QUESTOES);
    tq_settle(&t);
    App_Quest *q = &t.app->quest;
    CHECK(q->home_loaded);
    CHECK_EQ_INT(q->home.stock_total, 8);
    CHECK_EQ_INT(q->home.done, 0);
    CHECK_EQ_INT(q->view, APP_QUEST_HOME);
    // Abrir uma bateria da própria aba: o voltar é a aba (não há origem) e ela recarrega o
    // andamento.
    app_open_battery(t.app, S8(TQ_BATTERY));
    tq_settle(&t);
    CHECK(!q->from_other);
    tq_answer(&t, TQ_RIGHT[0]);
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_QUESTOES);
    CHECK_EQ_INT(q->view, APP_QUEST_HOME);
    tq_settle(&t);
    CHECK_EQ_INT(q->home.done, 1);
    CHECK_EQ_INT(q->home.correct, 1); // TQ_RIGHT[0] é a resposta certa da primeira questão
    // O acervo: matéria → tópico → questões, e a prática de um tópico (tentativa fora de bateria).
    q->act = APP_QUEST_ACT_HOME_MATERIA;
    q->act_arg = 0;
    for (u32 i = 0; i < q->home.materia_count; i++) {
        if (q->home.materias[i].total > 0) {
            q->act_arg = (i32) i; // a matéria das questões de treino
            break;
        }
    }
    tq_settle(&t);
    CHECK(q->nav_materia >= 0);
    CHECK_EQ_INT(q->nav_topic, -1);
    q->act = APP_QUEST_ACT_HOME_TOPIC;
    q->act_arg = 0;
    tq_settle(&t);
    CHECK(q->topic_list.count > 0);
    CHECK_STR8(app_questoes_stage(t.app), S8("topico"));
    u32 done = 0; // a questão respondida na bateria, na lista do tópico
    for (u32 i = 0; i < q->topic_list.count; i++) {
        done = q->topic_list.questions[i].answered ? i : done;
    }
    CHECK(q->topic_list.questions[done].answered);
    // Volume: um tópico com mil questões monta só as visíveis (a lista virtual), não as mil.
    Db_QuestionList saved = q->topic_list;
    Db_Question *many = PUSH_ARRAY(t.arena, Db_Question, 1000);
    for (u32 i = 0; i < 1000; i++) {
        many[i] = saved.questions[0];
    }
    q->topic_list = (Db_QuestionList) {.questions = many, .count = 1000};
    tq_settle(&t);
    tq_settle(&t);
    CHECK(t.app->ui->nodes.entry_count > 0 && t.app->ui->nodes.entry_count < 600);
    q->topic_list = saved;
    tq_settle(&t);
    q->act = APP_QUEST_ACT_PRACTICE;
    q->act_arg = (i32) done;
    tq_settle(&t);
    CHECK_EQ_INT(q->view, APP_QUEST_SOLVE);
    CHECK(q->practice);
    CHECK_EQ_INT(q->key_len, 0);
    CHECK_EQ_INT(q->current, done);
    // A já respondida aparece respondida, com a última tentativa; o "responder de novo" a abre
    // para uma tentativa nova (a anterior fica no banco).
    CHECK(tq_question(&t, done)->answered && tq_question(&t, done)->attempt.correct);
    CHECK_STR8(app_questoes_stage(t.app), S8("correcao"));
    q->act = APP_QUEST_ACT_RESET;
    tq_settle(&t);
    CHECK(!tq_question(&t, done)->answered);
    CHECK_STR8(app_questoes_stage(t.app), S8("resolver"));
    CHECK_EQ_INT(q->slots[done].chosen, -1);
    // A prática não tem cronômetro: o tempo não anda e P não pausa.
    t.time_us += 9ull * 1000000ull;
    CHECK_EQ_INT(quest_question_seconds(t.app, done), 0);
    tq_key(&t, KEY_P);
    CHECK(!q->paused);
    tq_key(&t, KEY_ESCAPE); // volta ao tópico
    CHECK_EQ_INT(q->view, APP_QUEST_HOME);
    CHECK(!q->practice);
    CHECK_EQ_INT(q->nav_topic, 0);
    tq_key(&t, KEY_ESCAPE); // sobe às matérias (os cartões, que abrem no lugar)
    CHECK_EQ_INT(q->nav_topic, -1);
    CHECK_EQ_INT(app_questoes_stage(t.app).len, 0);
    tq_free(&t);
}

// Os subtópicos na lista do assunto: as questões agrupadas pelos filhos do assunto no edital, na
// ordem dele, cada grupo contíguo (a numeração e a prática seguem a tela); o separador recolhe e
// abre.
TEST(test_questoes_subtopics)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    tq_settle(&t);
    app_set_screen(t.app, APP_SCREEN_QUESTOES);
    tq_settle(&t);
    App_Quest *q = &t.app->quest;
    q->act = APP_QUEST_ACT_HOME_MATERIA;
    q->act_arg = 0;
    for (u32 i = 0; i < q->home.materia_count; i++) {
        if (q->home.materias[i].total > 0) {
            q->act_arg = (i32) i;
            break;
        }
    }
    tq_settle(&t);
    q->act = APP_QUEST_ACT_HOME_TOPIC;
    q->act_arg = 0;
    tq_settle(&t);
    // Licitações e contratos: "Licitação" (modalidades, fases, princípios: 6) e "Contratação
    // direta" (2), sem questão do assunto em geral.
    CHECK_EQ_INT(q->group_count, 2);
    if (q->group_count != 2) {
        tq_free(&t);
        return;
    }
    CHECK(!q->groups[0].general && str8_ends_with(q->groups[0].key, S8("/licitacao")));
    CHECK(q->groups[0].first == 0 && q->groups[0].count == 6);
    CHECK(str8_ends_with(q->groups[1].key, S8("/contratacao-direta")));
    CHECK(q->groups[1].first == 6 && q->groups[1].count == 2);
    for (u32 g = 0; g < q->group_count; g++) {
        for (u32 i = q->groups[g].first; i < q->groups[g].first + q->groups[g].count; i++) {
            CHECK(app_key_within(q->topic_list.questions[i].topic, q->groups[g].key));
        }
    }
    // Recolher e abrir o primeiro: a lista continua montando (sem as questões dele).
    quest_group_toggle(q, q->groups[0].key);
    CHECK(quest_group_collapsed(q, q->groups[0].key));
    tq_settle(&t);
    CHECK_STR8(app_questoes_stage(t.app), S8("topico"));
    quest_group_toggle(q, q->groups[0].key);
    CHECK(!quest_group_collapsed(q, q->groups[0].key));
    tq_settle(&t);
    tq_free(&t);
}

TEST(test_questoes_empty)
{
    TQ t;
    tq_init(&t, false, 1920, 1040);
    tq_settle(&t);
    app_set_screen(t.app, APP_SCREEN_QUESTOES);
    tq_settle(&t);
    CHECK_EQ_INT(t.app->quest.home.stock_total, 0);
    CHECK_EQ_INT(t.app->quest.home_error.len, 0);
    app_open_battery(t.app, S8(TQ_BATTERY)); // sem questões no banco: o motivo, não a queda
    tq_settle(&t);
    CHECK(!t.app->quest.battery_ok);
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(t.app->quest.view, APP_QUEST_HOME);
    tq_free(&t);
}

TEST(test_questoes_screens_sizes)
{
    static const i32 sizes[][2] = {{1920, 1040}, {1366, 768}, {1000, 700}, {620, 900}};
    for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
        TQ t;
        tq_init(&t, true, sizes[s][0], sizes[s][1]);
        tq_settle(&t);
        for (u32 theme = 0; theme < 2; theme++) {
            app_set_theme(t.app, theme == 0 ? APP_THEME_LIGHT : APP_THEME_DARK);
            app_set_screen(t.app, APP_SCREEN_QUESTOES);
            tq_settle(&t); // a aba
            app_open_battery(t.app, S8(TQ_BATTERY));
            tq_settle(&t); // resolver, com texto-base
            tq_key(&t, KEY_C);
            tq_key(&t, KEY_ENTER); // correção
            tq_key(&t, KEY_T);     // texto-base na aba do painel
            tq_key(&t, KEY_ENTER); // a próxima questão
            for (u32 i = 1; i < 8; i++) {
                tq_answer(&t, TQ_WRONG[i]);
            }
            CHECK_EQ_INT(t.app->quest.view, APP_QUEST_END);
            tq_settle(&t); // o fim
            tq_key(&t, KEY_ESCAPE);
        }
        tq_free(&t);
    }
}

int main(void)
{
    RUN_TEST(test_questoes_close_with_queued_answer);
    RUN_TEST(test_questoes_external_change_while_solving);
    RUN_TEST(test_questoes_stock_keeps_topic);
    RUN_TEST(test_questoes_open_from_edital);
    RUN_TEST(test_questoes_answer_behind_queue);
    RUN_TEST(test_questoes_answer_recovered);
    RUN_TEST(test_sequencia_na_ordem_respondida);
    RUN_TEST(test_questoes_strip_window);
    RUN_TEST(test_questoes_end_difficulty);
    RUN_TEST(test_questoes_open_and_back);
    RUN_TEST(test_questoes_invalid_battery);
    RUN_TEST(test_questoes_answer_is_recorded);
    RUN_TEST(test_questoes_clock_after_return);
    RUN_TEST(test_questoes_battery_time_skip);
    RUN_TEST(test_questoes_review_discursives);
    RUN_TEST(test_questoes_common_origin);
    RUN_TEST(test_questoes_end_topic_names);
    RUN_TEST(test_questoes_retry_battery);
    RUN_TEST(test_questoes_pause);
    RUN_TEST(test_questoes_difficulty_and_mark);
    RUN_TEST(test_questoes_keyboard);
    RUN_TEST(test_questoes_right_click_strikes);
    RUN_TEST(test_questoes_buttons);
    RUN_TEST(test_questoes_finish_and_review);
    RUN_TEST(test_questoes_home);
    RUN_TEST(test_questoes_subtopics);
    RUN_TEST(test_questoes_empty);
    RUN_TEST(test_questoes_screens_sizes);
    scratch_release_thread();
    return test_finish("questoes_app");
}
