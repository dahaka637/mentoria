// test_simulados.c — a aba Simulados: a lista (próximo, histórico), iniciar e retomar a prova, cada
// resposta gravada na hora, marcar para revisar, nenhuma pista de gabarito antes da entrega,
// entregar pelo botão (Ctrl+Enter e a confirmação) e pelo tempo, o resultado e a correção, o
// teclado, os despertares (1 por segundo só com a prova em vista) e as vistas em vários tamanhos.
//
// Os dados são tests/dados/simulados-exemplo.json (a prova inteira de 35 questões, quatro
// simulados) sobre o edital real, num banco ":memory:".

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

static const u8 TEST_EDITAL[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};

static const u8 TEST_SIMULADOS[] = {
#embed "dados/simulados-exemplo.json"
};

#define TEST_START_US 5000000u
#define TEST_FRAME_US 16667u
#define TEST_SIM      "simulado-exemplo-1"
#define TEST_CARGO    "concordia-2026/analista-gestao-administrativa"

// Domingo, 22/11/2026, 10:20: o dia do simulado.
static const App_DateTime TEST_SUNDAY = {
    .year = 2026, .month = 11, .day = 22, .weekday = 0, .hour = 10, .minute = 20};

typedef struct TestApp {
    App *app;
    Db *db;
    Arena *arena;
    Bitmap target;
    InputEvent events[8];
    u32 event_count;
    Input input;
    App_DateTime local;
    u64 time_us;
    App_FrameOutput output;
} TestApp;

static void test_app_open(TestApp *t)
{
    t->app = app_create(&(App_Config) {.db = t->db});
    ASSERT(t->app != nullptr);
    app_set_reduce_motion(t->app, true);
    app_set_screen(t->app, APP_SCREEN_SIMULADOS);
}

static void test_app_init(TestApp *t, i32 width, i32 height)
{
    *t = (TestApp) {0};
    t->arena = arena_create(0);
    Str8 error = {0};
    t->db = db_open(t->arena, S8(":memory:"), &error);
    ASSERT(t->db != nullptr);
    ASSERT(
        db_import_edital(t->db, t->arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error));
    ASSERT(db_import_questoes(t->db, t->arena, str8(TEST_SIMULADOS, sizeof(TEST_SIMULADOS)),
                              S8("2026-11-20 09:00:00"), nullptr, &error));
    test_app_open(t);
    t->target = (Bitmap) {.pixels = PUSH_ARRAY(t->arena, u32, (u64) width * (u64) height),
                          .width = width,
                          .height = height,
                          .stride = width};
    t->local = TEST_SUNDAY;
    t->time_us = TEST_START_US;
}

static void test_app_free(TestApp *t)
{
    app_destroy(t->app);
    db_close(t->db);
    arena_destroy(t->arena);
}

static void test_frame(TestApp *t)
{
    t->input.events = t->events;
    t->input.event_count = t->event_count;
    App_FrameInput frame = {.input = &t->input,
                            .display_scale = 1.0f,
                            .time_us = t->time_us,
                            .local = t->local,
                            .db_watched = true}; // com o vigia do -wal: sem conferência periódica
    app_frame(t->app, &frame, t->target, &t->output);
    t->event_count = 0;
    t->time_us += TEST_FRAME_US;
}

static void test_settle(TestApp *t)
{
    for (u32 i = 0; i < 30 && (i == 0 || t->output.animating); i++) {
        test_frame(t);
    }
}

static void test_key(TestApp *t, Key key, u32 mods)
{
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods};
    test_settle(t);
}

static void test_click_id(TestApp *t, UI_Id id)
{
    Rect r = ui_rect(t->app->ui, id);
    ASSERT(!rect_is_empty(r));
    V2 p = v2((r.x0 + r.x1) * 0.5f, (r.y0 + r.y1) * 0.5f);
    t->input.mouse_position = p;
    t->input.mouse_inside = true;
    t->events[t->event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = p};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN, .button = MOUSE_BUTTON_LEFT, .position = p};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP, .button = MOUSE_BUTTON_LEFT, .position = p};
    test_settle(t);
}

static bool test_has_ink(const TestApp *t, RectI r)
{
    r = recti_intersect(r, (RectI) {0, 0, t->target.width, t->target.height});
    u32 first = t->target.pixels[(u64) r.y0 * (u64) t->target.stride + (u64) r.x0];
    for (i32 y = r.y0; y < r.y1; y++) {
        for (i32 x = r.x0; x < r.x1; x++) {
            if (t->target.pixels[(u64) y * (u64) t->target.stride + (u64) x] != first) {
                return true;
            }
        }
    }
    return false;
}

// Abre o simulado `key` na prova, como o dono ao clicar em Começar.
static void test_start(TestApp *t, Str8 key)
{
    app_open_simulado(t->app, key, APP_SIMULADO_PROVA);
    test_settle(t);
    ASSERT(t->app->sim.view == APP_SIM_PROVA && t->app->sim.has_prova);
}

// A sessão aberta lida do banco (o que sobreviveria a fechar o app).
static Db_SimuladoSession test_db_session(TestApp *t)
{
    Db_SimuladoSession session = {0};
    Str8 error = {0};
    bool ok = db_load_simulado_session(t->db, t->arena, t->app->sim.prova.id, &session, &error);
    ASSERT(ok);
    return session;
}

// ---- A lista ------------------------------------------------------------------------------------

TEST(test_lista)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    CHECK(s->loaded && s->view == APP_SIM_LIST && s->error.len == 0);
    CHECK_EQ_INT(s->list.upcoming_count, 4);
    CHECK_EQ_INT(s->list.history_count, 0);
    CHECK_STR8(s->list.upcoming[0].key, S8("simulado-exemplo-1")); // o de data mais antiga primeiro
    CHECK_EQ_INT(s->list.upcoming[0].question_count, 35);
    CHECK_EQ_INT(s->list.upcoming[0].duration_minutes, 210);
    CHECK(s->list.upcoming[0].complete);
    CHECK_EQ_INT(s->list.upcoming[0].min_cents, 500);
    CHECK(!s->has_prova);
    // O cartão do próximo desenha algo; aberto (o clique no cabeçalho), mostra Começar.
    CHECK(!rect_is_empty(ui_rect(t.app->ui, t.app->sim.ids[APP_SIM_ID_NEXT])));
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_NEXT]);
    test_settle(&t);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, t.app->sim.ids[APP_SIM_ID_START])));
    test_app_free(&t);
}

// 300 sessões entregues (a lista posta na memória, como a carga a deixaria): a lista virtual tem a
// altura de todos os cartões, constrói só os que aparecem (o primeiro sai quando a página rola até
// o fim) e mantém construído o cartão aberto, mesmo fora da tela.
TEST(test_lista_volume)
{
    enum {
        RUNS = 300
    };
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    Db_SimuladoRun *runs = PUSH_ARRAY(t.arena, Db_SimuladoRun, RUNS);
    for (u32 i = 0; i < RUNS; i++) {
        runs[i] = (Db_SimuladoRun) {
            .session = 1000 + i,
            .simulado = S8("simulado-exemplo-1"),
            .title = str8_fmt(t.arena, "Simulado de volume %u", i),
            .started_at = S8("2026-11-01 09:00:00"),
            .delivered_at = S8("2026-11-01 12:00:00"),
            .delivered_by = S8("entrega"),
            .score_cents = 700,
            .max_cents = 1000,
            .min_cents = -1,
            .correct = 20,
            .wrong = 10,
            .blank = 5,
            .total = 35,
            .seconds = 7200,
        };
    }
    s->list.history = runs;
    s->list.history_count = RUNS;
    test_settle(&t);
    UI_Id first = s->ids[APP_SIM_ID_HISTORY];
    CHECK(!rect_is_empty(ui_rect(t.app->ui, first)));
    // A página tem a altura dos 300 cartões (o cabeçalho de 76 dp de cada um), construídos ou não.
    CHECK(ui_scroll(t.app->ui, t.app->content_id).max > (f32) RUNS * 74.0f);
    // Rolada até o fim, o primeiro cartão não é mais construído.
    V2 p = v2(960.0f, 600.0f);
    t.input.mouse_position = p;
    t.input.mouse_inside = true;
    t.events[t.event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, -100000.0f)};
    test_settle(&t);
    test_settle(&t);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset > (f32) RUNS * 60.0f);
    CHECK(rect_is_empty(ui_rect(t.app->ui, first)));
    // Aberto (o estado da lista: o clique no cabeçalho), ele fica construído onde estiver.
    memcpy(s->open_card, "s:1000", 6);
    s->open_card_len = 6;
    test_settle(&t);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, first)));
    test_app_free(&t);
}

// Os títulos inteiros: um título longo ocupa três linhas, o cabeçalho cresce com ele (76 dp + 2 ×
// 26) e a lista virtual mede cada cartão como o cartão se desenha: a página tem a altura certa e,
// rolada até o fim e de volta, fica parada (uma altura medida diferente da desenhada faria a lista
// pedir quadros). A prova aberta vem primeiro na lista, antes dos realizados e dos outros
// pendentes, e leva os ids do teclado do próximo (ela ficava depois de todos os realizados).
TEST(test_lista_aberta_primeiro)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM)); // um realizado
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ESCAPE, 0);
    t.local.minute = 40;
    test_start(&t, S8("simulado-exemplo-3")); // aberta, sem entregar
    App_Sim *s = &t.app->sim;
    sim_set_view(t.app, APP_SIM_LIST);
    test_settle(&t);
    test_settle(&t);
    CHECK_EQ_INT(s->list.history_count, 1);
    UI_Id next = s->ids[APP_SIM_ID_NEXT];
    CHECK(next != 0);
    Rect open = ui_rect(t.app->ui, next);
    Rect done = ui_rect(t.app->ui, s->ids[APP_SIM_ID_HISTORY]);
    CHECK(!rect_is_empty(open) && !rect_is_empty(done));
    CHECK(open.y1 <= done.y0); // a aberta em cima do realizado
    // Aberto, o cartão dela oferece continuar (o Começar do teclado é o dela).
    test_click_id(&t, next);
    test_settle(&t);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, s->ids[APP_SIM_ID_START])));
    test_click_id(&t, s->ids[APP_SIM_ID_START]);
    test_settle(&t);
    CHECK_EQ_INT(s->view, APP_SIM_PROVA);
    CHECK_STR8(s->prova.simulado, S8("simulado-exemplo-3"));
    test_app_free(&t);
}

TEST(test_lista_titulos_longos)
{
    enum {
        RUNS = 200
    };
    TestApp t;
    test_app_init(&t, 1100, 800);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    Str8 title = S8("Simulado completo no formato FEPESE, com as quatro disciplinas do edital, a "
                    "redação oficial e as discursivas, cronometrado como no dia da prova");
    Db_SimuladoRun *runs = PUSH_ARRAY(t.arena, Db_SimuladoRun, RUNS);
    for (u32 i = 0; i < RUNS; i++) {
        runs[i] = (Db_SimuladoRun) {
            .session = 1000 + i,
            .simulado = S8("simulado-exemplo-1"),
            .title = i % 2 == 0 ? title : str8_fmt(t.arena, "Simulado %u", i),
            .started_at = S8("2026-11-01 09:00:00"),
            .delivered_at = S8("2026-11-01 12:00:00"),
            .delivered_by = S8("entrega"),
            .score_cents = 700,
            .max_cents = 1000,
            .min_cents = -1,
            .correct = 20,
            .wrong = 10,
            .blank = 5,
            .total = 35,
            .seconds = 7200,
        };
    }
    s->list.history = runs;
    s->list.history_count = RUNS;
    test_settle(&t);
    f32 scale = t.app->scale;
    Rect head = ui_rect(t.app->ui, s->ids[APP_SIM_ID_HISTORY]);
    CHECK(!rect_is_empty(head));
    CHECK(rect_height(head) / scale > 76.0f + 2.0f * 26.0f - 0.5f); // três linhas
    // Metade dos cartões com três linhas: a página soma as alturas medidas.
    CHECK(ui_scroll(t.app->ui, t.app->content_id).max > (f32) RUNS * (76.0f + 26.0f) * scale);
    V2 p = v2(600.0f, 500.0f);
    t.input.mouse_position = p;
    t.input.mouse_inside = true;
    t.events[t.event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, -100000.0f)};
    test_settle(&t);
    test_settle(&t);
    CHECK(!t.output.animating);
    t.events[t.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, 100000.0f)};
    test_settle(&t);
    test_settle(&t);
    CHECK(!t.output.animating);
    CHECK(fabsf(rect_height(ui_rect(t.app->ui, s->ids[APP_SIM_ID_HISTORY])) - rect_height(head)) <
          0.5f);
    test_app_free(&t);
}

// O cartão aberto (o resultado de verdade, com as quatro disciplinas: bem mais alto que o
// cabeçalho) acima da área visível: os cartões que aparecem embaixo dele são construídos (a lista
// não deixa buraco no topo da tela nem pede quadros sem parar).
TEST(test_lista_aberto_acima)
{
    enum {
        RUNS = 300
    };
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    CHECK_EQ_INT(s->list.history_count, 1);
    Db_SimuladoRun *runs = PUSH_ARRAY(t.arena, Db_SimuladoRun, RUNS);
    runs[0] = s->list.history[0];
    for (u32 i = 1; i < RUNS; i++) {
        runs[i] = runs[0];
        runs[i].session = 100000 + i;
        runs[i].title = str8_fmt(t.arena, "Simulado de volume %u", i);
    }
    s->list.history = runs;
    s->list.history_count = RUNS;
    test_settle(&t);
    V2 p = v2(960.0f, 600.0f);
    t.input.mouse_position = p;
    t.input.mouse_inside = true;
    // Todos fechados, rolada até o fim e de volta: a lista fica parada (nenhum buraco na tela).
    t.events[t.event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, -100000.0f)};
    test_settle(&t);
    test_settle(&t);
    CHECK(!t.output.animating);
    t.events[t.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, 100000.0f)};
    test_settle(&t);
    test_settle(&t);
    test_click_id(&t, s->ids[APP_SIM_ID_HISTORY]); // abre o primeiro (o resultado real)
    test_settle(&t);
    CHECK(s->card_loaded && s->card_result.materia_count == 4);
    // Rolada até o fim: o aberto fica bem acima da área visível. Um item não construído na área
    // visível faz o layout pedir outro quadro (ui_layout.c), e o quadro seguinte faria o mesmo.
    t.events[t.event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, -100000.0f)};
    test_settle(&t);
    test_settle(&t);
    CHECK(!t.output.animating);
    test_app_free(&t);
}

// O cabeçalho com o foco fica construído fora da área visível (sim_note_focus): o foco segue nele.
TEST(test_lista_foco_fora_da_janela)
{
    enum {
        RUNS = 300
    };
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    Db_SimuladoRun *runs = PUSH_ARRAY(t.arena, Db_SimuladoRun, RUNS);
    for (u32 i = 0; i < RUNS; i++) {
        runs[i] = (Db_SimuladoRun) {
            .session = 1000 + i,
            .simulado = S8("simulado-exemplo-1"),
            .title = str8_fmt(t.arena, "Simulado de volume %u", i),
            .started_at = S8("2026-11-01 09:00:00"),
            .delivered_at = S8("2026-11-01 12:00:00"),
            .delivered_by = S8("entrega"),
            .score_cents = 700,
            .max_cents = 1000,
            .min_cents = -1,
            .correct = 20,
            .wrong = 10,
            .blank = 5,
            .total = 35,
            .seconds = 7200,
        };
    }
    s->list.history = runs;
    s->list.history_count = RUNS;
    test_settle(&t);
    UI_Id first = s->ids[APP_SIM_ID_HISTORY];
    test_click_id(&t, first); // abre
    test_click_id(&t, first); // fecha: o foco fica no cabeçalho
    test_settle(&t);
    CHECK(s->open_card_len == 0);
    CHECK(ui_focus_id(t.app->ui) == first);
    V2 p = v2(960.0f, 600.0f);
    t.input.mouse_position = p;
    t.input.mouse_inside = true;
    t.events[t.event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, -100000.0f)};
    test_settle(&t);
    test_settle(&t);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset > (f32) RUNS * 60.0f);
    CHECK(ui_focus_id(t.app->ui) == first);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, first)));
    test_app_free(&t);
}

TEST(test_meta_por_cargo)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    CHECK_EQ_INT(s->goal_cents, 950); // a padrão, sem preferência gravada
    CHECK_EQ_INT(s->min_cents, 500);  // a nota mínima do edital, ao lado
    sim_set_goal(t.app, 800);
    CHECK_EQ_INT(s->goal_cents, 800);
    test_settle(&t);
    CHECK_EQ_INT(s->goal_cents, 800); // a lista relida traz a gravada
    Db_SimuladoGoal goal = {0};
    Str8 error = {0};
    CHECK(db_load_simulado_goal(t.db, t.arena, &goal, &error));
    CHECK_EQ_INT(goal.goal_cents, 800);
    CHECK(!goal.is_default);
    sim_set_goal(t.app, 1010); // fora da faixa: nada muda
    CHECK_EQ_INT(s->goal_cents, 800);
    // A meta que não se lê não fica com os valores de antes: a falha é dita, e a releitura a traz
    // de volta. A falha: uma visão temporária com o nome da do cargo.
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW v_meta_simulado AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    s->dirty = true;
    test_settle(&t);
    CHECK(s->goal_failed);
    CHECK_EQ_INT(s->goal_cents, 0);
    CHECK_EQ_INT(s->min_cents, -1);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.v_meta_simulado", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    s->dirty = true;
    test_settle(&t);
    CHECK(!s->goal_failed);
    CHECK_EQ_INT(s->goal_cents, 800);
    test_app_free(&t);
}

// A tecla vale para a questão do teclado; se ela saiu da janela, a primeira só rola até ela.
TEST(test_prova_tecla_fora_da_janela)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    s->current = 0;
    ui_scroll_to(t.app->ui, t.app->content_id, 6000.0f, (UI_Motion) {0});
    test_settle(&t);
    app_request_frame(t.app);
    test_settle(&t);
    CHECK(!s->current_visible);
    test_key(&t, KEY_DIGIT_1, 0); // só rola até a questão 1
    CHECK_EQ_INT(test_db_session(&t).items[0].answer.len, 0);
    test_settle(&t);
    CHECK(s->current_visible);
    test_key(&t, KEY_DIGIT_1, 0);
    CHECK(test_db_session(&t).items[0].answer.len > 0);
    test_app_free(&t);
}

TEST(test_clock_helpers)
{
    i64 seconds = 0;
    CHECK(sim_parse_datetime(S8("2026-11-22 10:20:30"), &seconds));
    CHECK_EQ_INT(seconds, sim_wall_seconds((App_DateTime) {2026, 11, 22, 0, 10, 20, 30}));
    CHECK(!sim_parse_datetime(S8("2026-11-22 25:00:00"), &seconds));
    CHECK(!sim_parse_datetime(S8("2026-11-22T10:20:30"), &seconds));
    CHECK(!sim_parse_datetime(S8("2026-02-30 10:00:00"), &seconds));
    Arena *arena = arena_create(0);
    CHECK_STR8(sim_clock_text(arena, 8076), S8("02:14:36"));
    CHECK_STR8(sim_clock_text(arena, -5), S8("00:00:00"));
    CHECK_STR8(sim_duration_text(arena, 210), S8("3 h 30 min"));
    CHECK_STR8(sim_duration_text(arena, 60), S8("1 h"));
    CHECK_STR8(sim_duration_text(arena, 45), S8("45 min"));
    CHECK_STR8(sim_used_text(arena, 10080), S8("2 h 48 min"));
    CHECK_STR8(sim_used_text(arena, 50), S8("50 s"));
    CHECK_STR8(app_format_spent(arena, 12480), S8("3 h 28 min")); // o tempo de uma prova entregue
    CHECK_STR8(sim_points_text(arena, 685), S8("6,85"));
    arena_destroy(arena);
    // A meta: 95% da nota máxima (9,50 de 10), sem estouro numa prova enorme.
    CHECK(sim_goal_cents(1000, SIM_GOAL_DEFAULT) == 950);
    CHECK(sim_goal_cents(30000000, SIM_GOAL_DEFAULT) == 28500000);
    CHECK(sim_goal_cents(1000, 700) == 700);
    CHECK(sim_goal_reached(&(Db_SimuladoRun) {.score_cents = 950, .max_cents = 1000}, 950));
    CHECK(!sim_goal_reached(&(Db_SimuladoRun) {.score_cents = 949, .max_cents = 1000}, 950));
    CHECK(sim_goal_reached(&(Db_SimuladoRun) {.score_cents = 949, .max_cents = 1000}, 900));
    CHECK(!sim_goal_reached(&(Db_SimuladoRun) {.score_cents = 0, .max_cents = 0}, 950));
    // A cor: verde na meta; abaixo, do vermelho (até a metade dela) ao amarelo (encostando nela).
    const App_Theme *theme = &APP_PALETTE_DARK;
    CHECK(sim_goal_color(theme, &(Db_SimuladoRun) {.score_cents = 950, .max_cents = 1000}, 950) ==
          theme->accent);
    CHECK(sim_goal_color(theme, &(Db_SimuladoRun) {.score_cents = 300, .max_cents = 1000}, 950) ==
          theme->danger);
    CHECK(sim_goal_color(theme, &(Db_SimuladoRun) {.score_cents = 475, .max_cents = 1000}, 950) ==
          theme->danger);
    Color near =
        sim_goal_color(theme, &(Db_SimuladoRun) {.score_cents = 940, .max_cents = 1000}, 950);
    Color mid =
        sim_goal_color(theme, &(Db_SimuladoRun) {.score_cents = 712, .max_cents = 1000}, 950);
    CHECK(near != theme->warn && color_g(near) > color_g(mid) &&
          color_g(mid) > color_g(theme->danger));
}

// ---- A prova ------------------------------------------------------------------------------------

TEST(test_prova_responder_grava)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    CHECK_EQ_INT(s->prova.item_count, 35);
    CHECK_EQ_INT(s->current, 0);
    // Marcar a opção B (tecla 2) grava na hora, antes de qualquer entrega.
    test_key(&t, KEY_DIGIT_2, 0);
    CHECK_STR8(s->prova.items[0].answer, S8("B"));
    Db_SimuladoSession stored = test_db_session(&t);
    CHECK_STR8(stored.items[0].answer, S8("B"));
    // A letra também marca (muda a resposta); a mesma de novo limpa.
    test_key(&t, KEY_D, 0);
    CHECK_STR8(test_db_session(&t).items[0].answer, S8("D"));
    test_key(&t, KEY_D, 0);
    CHECK_EQ_INT(test_db_session(&t).items[0].answer.len, 0);
    test_key(&t, KEY_A, 0);
    test_key(&t, KEY_DELETE, 0);
    CHECK_EQ_INT(test_db_session(&t).items[0].answer.len, 0);
    // Marcar para revisar grava a marcação sem tocar na resposta.
    test_key(&t, KEY_C, 0);
    test_key(&t, KEY_M, 0);
    stored = test_db_session(&t);
    CHECK(stored.items[0].flagged);
    CHECK_STR8(stored.items[0].answer, S8("C"));
    test_key(&t, KEY_M, 0);
    CHECK(!test_db_session(&t).items[0].flagged);
    // → vai à próxima, ← volta; o tempo gasto vai junto.
    test_key(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(s->current, 1);
    test_key(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(s->current, 0);
    test_key(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(s->current, 0);
    test_app_free(&t);
}

// A prova numa página só: a dificuldade sentida grava (de novo, sai), marcar numa questão a torna a
// do teclado, e Ctrl+Enter desce ao gabarito preenchido com a confirmação aberta. A questão que usa
// o texto-base de uma anterior tem a ligação "Texto-base da questão N", que rola até ele e guarda a
// volta; o texto-base mostra "Voltar à questão M", que rola de volta e se apaga.
TEST(test_prova_texto_base_ligacao)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    // O exemplo usa o comunicado numa questão só: a seguinte passa a usá-lo também (como numa prova
    // com duas questões sobre o mesmo texto).
    u32 k = 0;
    for (u32 i = 0; i + 1 < s->prova.item_count && k == 0; i++) {
        if (s->prova.items[i].question.text_key.len > 0) {
            k = i + 1;
        }
    }
    ASSERT(k > 0);
    s->prova.items[k].question.text_key = s->prova.items[k - 1].question.text_key;
    s->current = k;
    s->scroll_item = (i32) k;
    test_settle(&t);
    test_settle(&t);
    UI_Id link = s->ids[APP_SIM_ID_TEXT_FROM];
    CHECK(link != 0 && !rect_is_empty(ui_rect(t.app->ui, link)));
    test_click_id(&t, link);
    CHECK_EQ_INT(s->text_return, k + 1u);
    test_settle(&t);
    // Rolada até o texto-base: a volta aparece na janela.
    UI_Id back = s->ids[APP_SIM_ID_TEXT_BACK];
    Rect shown = ui_rect(t.app->ui, back);
    CHECK(back != 0 && !rect_is_empty(shown) && shown.y0 >= 0.0f && shown.y1 <= 1040.0f);
    test_click_id(&t, back);
    CHECK_EQ_INT(s->text_return, 0);
    test_settle(&t);
    CHECK(rect_is_empty(ui_rect(t.app->ui, back))); // a volta se apaga
    shown = ui_rect(t.app->ui, link);               // e a questão de onde ele foi volta à janela
    CHECK(!rect_is_empty(shown) && shown.y0 >= 0.0f && shown.y1 <= 1040.0f);
    test_app_free(&t);
}

TEST(test_prova_pagina_unica)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    simulados_difficulty_at(t.app, 3, 3); // o "Difícil" da questão 4
    CHECK_STR8(test_db_session(&t).items[3].perceived, S8("dificil"));
    CHECK_EQ_INT(s->current, 3);
    simulados_difficulty_at(t.app, 3, 3);
    CHECK_EQ_INT(test_db_session(&t).items[3].perceived.len, 0);
    u32 m = 5; // uma de múltipla escolha depois da 5ª
    while (m < s->prova.item_count && s->prova.items[m].question.alternative_count < 3) {
        m++;
    }
    ASSERT(m < s->prova.item_count);
    simulados_answer_at(t.app, m, 1); // o clique na B dela
    CHECK_STR8(test_db_session(&t).items[m].answer, S8("B"));
    CHECK_EQ_INT(s->current, m);
    test_key(&t, KEY_DIGIT_3, 0); // o teclado vale para ela
    CHECK_STR8(test_db_session(&t).items[m].answer, S8("C"));
    simulados_flag_at(t.app, 7);
    CHECK(test_db_session(&t).items[7].flagged);
    f32 before = ui_scroll(t.app->ui, t.app->content_id).offset;
    test_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK(s->confirm && s->has_prova);
    test_settle(&t);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset > before + 1000.0f);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, s->ids[APP_SIM_ID_DELIVER_NOW])));
    test_app_free(&t);
}

TEST(test_prova_certo_errado)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    u32 ce = 0;
    while (ce < s->prova.item_count &&
           !str8_equal(s->prova.items[ce].question.format, S8("certo_errado"))) {
        ce++;
    }
    ASSERT(ce < s->prova.item_count);
    simulados_goto(t.app, ce);
    test_settle(&t);
    test_key(&t, KEY_E, 0); // errado
    CHECK_STR8(s->prova.items[ce].answer, S8("errado"));
    test_key(&t, KEY_DIGIT_1, 0); // certo
    CHECK_STR8(s->prova.items[ce].answer, S8("certo"));
    test_key(&t, KEY_DIGIT_3, 0); // não existe
    CHECK_STR8(s->prova.items[ce].answer, S8("certo"));
    CHECK_STR8(test_db_session(&t).items[ce].answer, S8("certo"));
    test_app_free(&t);
}

TEST(test_prova_sem_gabarito)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    for (u32 i = 0; i < s->prova.item_count; i++) {
        const Db_Question *q = &s->prova.items[i].question;
        CHECK_EQ_INT(q->answer.len, 0);
        CHECK_EQ_INT(q->explanation.len, 0);
        for (u32 a = 0; a < q->alternative_count; a++) {
            CHECK_EQ_INT(q->alternatives[a].explanation.len, 0);
        }
        CHECK(!s->prova.items[i].correct);
    }
    // A prova é uma página só: os documentos de todas as questões abrem juntos, sem a explicação
    // de nenhuma; e a correção não abre antes da entrega.
    CHECK_EQ_INT(s->item_doc_count, s->prova.item_count * APP_SIM_DOC_COUNT);
    for (u32 i = 0; i < s->prova.item_count; i++) {
        CHECK(s->item_docs[(u64) i * APP_SIM_DOC_COUNT + APP_SIM_DOC_EXPLANATION] == nullptr);
        CHECK(s->item_docs[(u64) i * APP_SIM_DOC_COUNT + APP_SIM_DOC_STATEMENT] != nullptr);
    }
    Db_SimuladoSession review = {0};
    Str8 error = {0};
    CHECK(!db_load_simulado_review(t.db, t.arena, s->prova.id, &review, &error));
    test_key(&t, KEY_ESCAPE, 0);
    CHECK(s->view == APP_SIM_PROVA); // Esc não sai da prova
    test_app_free(&t);
}

TEST(test_prova_sobrevive_a_fechar)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_DIGIT_3, 0);
    test_key(&t, KEY_RIGHT, 0);
    test_key(&t, KEY_M, 0);
    i64 id = t.app->sim.prova.id;
    // Fecha o app e abre outro no mesmo banco: a lista mostra a sessão e Continuar a retoma.
    app_destroy(t.app);
    test_app_open(&t);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    CHECK(s->has_prova && s->prova.id == id);
    CHECK_STR8(s->prova.items[0].answer, S8("C"));
    CHECK(s->prova.items[1].flagged);
    CHECK_EQ_INT(s->view, APP_SIM_LIST);
    CHECK_EQ_INT(s->list.upcoming[0].open_session, id);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_NEXT]); // abre o cartão: "Continuar simulado"
    test_settle(&t);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_START]);
    test_settle(&t);
    CHECK_EQ_INT(s->view, APP_SIM_PROVA);
    CHECK_EQ_INT(s->current, 1); // a primeira em branco (a 2ª está só marcada)
    // Outro simulado não começa com um aberto.
    CHECK(!simulados_start(t.app, S8("simulado-exemplo-2")));
    test_app_free(&t);
}

TEST(test_prova_cronometro)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    i64 left = sim_remaining(t.app);
    CHECK_EQ_INT(left, 210 * 60);
    // Com a prova em vista, o app acorda em até 1 s; passa 1 s no relógio local, o cronômetro anda.
    CHECK(t.output.wake_at_us != 0 && t.output.wake_at_us <= t.time_us + 1000000u);
    t.local.second += 5;
    test_frame(&t);
    CHECK_EQ_INT(sim_remaining(t.app), 210 * 60 - 5);
    // Em outra aba, só o despertar do limite (longe), nenhum por segundo.
    t.app->state.screen = APP_SCREEN_EDITAL;
    test_frame(&t);
    test_frame(&t);
    CHECK(t.output.wake_at_us == 0 || t.output.wake_at_us > t.time_us + UINT64_C(60000000));
    CHECK(s->has_prova);
    // Parada em outra aba, a prova continua contando pelo relógio: ao voltar, o tempo andou.
    t.local.minute += 30;
    t.app->state.screen = APP_SCREEN_SIMULADOS;
    test_frame(&t);
    CHECK_EQ_INT(sim_remaining(t.app), 210 * 60 - 5 - 30 * 60);
    test_app_free(&t);
}

// A pausa (P ou o botão do rodapé): no banco; o que resta para de correr, as questões somem e o
// app não acorda por segundo; ao continuar, o limite avança o tempo pausado.
TEST(test_prova_pausa)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    t.local.second += 5;
    test_frame(&t);
    test_key(&t, KEY_P, 0);
    test_frame(&t);
    CHECK(s->paused_s > 0);
    CHECK(test_db_session(&t).paused_at.len > 0);
    t.local.minute += 20; // vinte minutos pausada
    test_frame(&t);
    CHECK_EQ_INT(sim_remaining(t.app), 210 * 60 - 5);
    CHECK(t.output.wake_at_us == 0 || t.output.wake_at_us > t.time_us + UINT64_C(60000000));
    test_key(&t, KEY_DIGIT_1, 0); // pausada, as respostas não entram
    test_frame(&t);
    CHECK(test_db_session(&t).items[0].answer.len == 0);
    test_key(&t, KEY_P, 0);
    test_frame(&t);
    CHECK_EQ_INT(s->paused_s, 0);
    CHECK_EQ_INT(sim_remaining(t.app), 210 * 60 - 5);
    Db_SimuladoSession stored = test_db_session(&t);
    CHECK(stored.paused_at.len == 0);
    CHECK_STR8(stored.deadline, s->prova.deadline);
    test_app_free(&t);
}

TEST(test_entregar_por_botao)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    for (u32 i = 0; i < 4; i++) {
        test_key(&t, KEY_DIGIT_1, 0);
        test_key(&t, KEY_RIGHT, 0);
    }
    // Ctrl+Enter pede a confirmação, com as em branco; Esc a desfaz; nada foi entregue.
    test_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK(s->confirm && s->has_prova);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, t.app->sim.ids[APP_SIM_ID_DELIVER_NOW])));
    test_key(&t, KEY_ESCAPE, 0);
    CHECK(!s->confirm && s->has_prova);
    // O botão Entregar abre a mesma confirmação; "Continuar a prova" a fecha.
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_DELIVER]);
    CHECK(s->confirm);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_KEEP]);
    CHECK(!s->confirm && s->has_prova);
    // Confirmar no botão entrega e abre o resultado.
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_DELIVER]);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_DELIVER_NOW]);
    test_settle(&t);
    CHECK(!s->has_prova);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    CHECK(s->has_result);
    CHECK_EQ_INT(s->result.run.total, 35);
    CHECK_EQ_INT(s->result.run.blank, 31);
    CHECK_STR8(s->result.run.delivered_by, S8("entrega"));
    // Entregue, a lista mostra o histórico e a correção abre.
    CHECK_EQ_INT(s->list.history_count, 1); // a lista foi recarregada depois da gravação
    simulados_open_review(t.app); // a mesma página rolada até a revisão (o headless, /correcao)
    test_settle(&t);
    CHECK_EQ_INT(s->view, APP_SIM_REVIEW);
    CHECK(s->review.items[0].question.answer.len > 0); // o gabarito, agora
    // A correção é uma lista: os documentos de todas as questões abrem juntos.
    CHECK_EQ_INT(s->item_doc_count, s->review.item_count * APP_SIM_DOC_COUNT);
    CHECK(s->item_docs[APP_SIM_DOC_EXPLANATION] != nullptr);
    test_key(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    test_key(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(s->view, APP_SIM_LIST);
    test_settle(&t);
    CHECK_EQ_INT(s->list.history_count, 1);
    CHECK_EQ_INT(s->list.upcoming_count, 3);
    test_app_free(&t);
}

TEST(test_entregar_ctrl_enter_duas_vezes)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_DIGIT_1, 0);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    App_Sim *s = &t.app->sim;
    CHECK(!s->has_prova && s->has_result);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    // A resposta marcada entrou na nota: 1 respondida; a nota segue a regra do edital.
    CHECK_EQ_INT(s->result.run.correct + s->result.run.wrong, 1);
    CHECK_EQ_INT(s->result.run.max_cents, 1000);
    CHECK_EQ_INT(s->result.run.min_cents, 500);
    CHECK(!s->result.run.approved);
    test_app_free(&t);
}

// As marcações na prova (app_tinta.c): o lápis no enunciado da primeira questão fica gravado no
// escopo da tentativa e, depois da entrega, aparece sobre o mesmo enunciado na revisão do
// resultado (a página é outra, com o veredito e o porquê no meio).
TEST(test_marcacoes_na_prova_e_no_resultado)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    App_Sim *s = &t.app->sim;
    App_Ink *ink = &t.app->ink;
    Str8 question = str8_copy(t.arena, s->prova.items[0].question.key);
    Str8 scope = str8_fmt(t.arena, "simulado:%lld", (long long) s->prova.id);
    test_key(&t, KEY_L, 0);
    CHECK_EQ_INT(ink->tool, APP_INK_PENCIL);
    const App_InkFrame *f = app_ink_shown(ink);
    const App_InkSpot *spot = nullptr;
    for (u32 i = 0; i < f->count; i++) {
        if (f->spots[i].kind == APP_INK_AT_STATEMENT && str8_equal(f->spots[i].key, question)) {
            spot = &f->spots[i];
        }
    }
    CHECK(spot != nullptr);
    if (spot == nullptr) {
        test_app_free(&t);
        return;
    }
    f32 y = spot->rect.y0 + 10.0f;
    V2 points[] = {
        {spot->rect.x0 + 4.0f, y}, {spot->rect.x0 + 50.0f, y}, {spot->rect.x0 + 90.0f, y}};
    for (u32 i = 0; i < ARRAY_COUNT(points); i++) {
        t.input.mouse_position = points[i];
        t.input.mouse_inside = true;
        t.events[t.event_count++] =
            (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = points[i]};
        t.events[t.event_count++] =
            (InputEvent) {.kind = i == 0 ? INPUT_EVENT_MOUSE_DOWN
                                         : (i + 1u == ARRAY_COUNT(points) ? INPUT_EVENT_MOUSE_UP
                                                                          : INPUT_EVENT_MOUSE_MOVE),
                          .button = MOUSE_BUTTON_LEFT,
                          .position = points[i]};
        test_frame(&t);
    }
    test_settle(&t);
    CHECK_EQ_INT(ink->count, 1);
    Db_InkStrokes rows = {0};
    Str8 error = {0};
    CHECK(db_ink_load(t.db, t.arena, scope, &rows, &error));
    CHECK_EQ_INT(rows.count, 1);
    // A entrega: o resultado mostra a revisão de todas, com o traço no mesmo enunciado.
    test_key(&t, KEY_ESCAPE, 0);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    test_settle(&t);
    CHECK(str8_equal(ink->scope, scope));
    CHECK_EQ_INT(ink->count, 1);
    f = app_ink_shown(ink);
    spot = nullptr;
    for (u32 i = 0; i < f->count; i++) {
        if (f->spots[i].kind == APP_INK_AT_STATEMENT && str8_equal(f->spots[i].key, question)) {
            spot = &f->spots[i];
        }
    }
    CHECK(spot != nullptr && ink->count == 1 && ink->strokes[0].shown_count > 0);
    if (spot != nullptr && ink->count == 1 && ink->strokes[0].shown_count > 0) {
        V2 p = ink->strokes[0].shown[0];
        CHECK(p.x >= spot->rect.x0 && p.x <= spot->rect.x1 && p.y >= spot->rect.y0 &&
              p.y <= spot->rect.y1);
    }
    test_app_free(&t);
}

TEST(test_entregar_pelo_tempo)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_DIGIT_1, 0);
    App_Sim *s = &t.app->sim;
    // Um segundo antes do fim ainda é prova; no limite, entrega sozinha e abre o resultado.
    t.local.hour = 13;
    t.local.minute = 49;
    t.local.second = 59;
    test_frame(&t);
    CHECK(s->has_prova);
    CHECK_EQ_INT(sim_remaining(t.app), 1);
    t.local.hour = 13;
    t.local.minute = 50;
    t.local.second = 0;
    test_frame(&t);
    test_settle(&t);
    CHECK(!s->has_prova && s->has_result);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    CHECK_STR8(s->result.run.delivered_by, S8("tempo"));
    CHECK_EQ_INT(s->result.run.correct + s->result.run.wrong, 1);
    test_app_free(&t);
}

TEST(test_entregar_pelo_tempo_fora_da_aba)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    t.app->state.screen = APP_SCREEN_CRONOGRAMA;
    test_settle(&t);
    // O app acorda no limite mesmo em outra aba (um só despertar), e entrega ali.
    CHECK(t.output.wake_at_us > t.time_us + UINT64_C(3600000000));
    t.local.hour = 14;
    t.local.minute = 0;
    test_frame(&t);
    App_Sim *s = &t.app->sim;
    CHECK(!s->has_prova);
    Db_SimuladoList list = {0};
    Str8 error = {0};
    CHECK(db_load_simulados(t.db, t.arena, &list, &error));
    CHECK_EQ_INT(list.history_count, 1);
    ASSERT(list.history_count == 1);
    CHECK_STR8(list.history[0].delivered_by, S8("tempo"));
    CHECK_EQ_INT(s->view, APP_SIM_LIST); // não puxa a pessoa para o resultado
    test_app_free(&t);
}

// O tempo acabou com o app fechado: ao abrir de novo (a anexação do banco), a sessão é entregue no
// limite dela, pelo ator "app" (não pelo dono), com o aviso; a lista já a mostra entre os feitos.
TEST(test_entregar_vencido_ao_abrir)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    app_destroy(t.app); // fecha no meio da prova
    t.local.hour = 15;  // o limite (13:50) passou com o app fechado
    t.local.minute = 0;
    test_app_open(&t);
    test_frame(&t);
    Db_SimuladoList list = {0};
    Str8 error = {0};
    CHECK(db_load_simulados(t.db, t.arena, &list, &error));
    ASSERT(list.history_count == 1);
    CHECK_STR8(list.history[0].delivered_by, S8("tempo"));
    CHECK(!t.app->sim.has_prova);
    CHECK(str8_starts_with(t.app->notice, S8("O tempo de um simulado acabou com o app fechado")));
    sqlite3_stmt *stmt = nullptr;
    ASSERT(sqlite3_prepare_v2(t.db->conn,
                              "SELECT ator FROM mudanca WHERE dominio = 'simulado' AND "
                              "acao = 'concluiu' ORDER BY id DESC LIMIT 1",
                              -1, &stmt, nullptr) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    CHECK_STR8(str8_cstr((const char *) sqlite3_column_text(stmt, 0)), S8("app"));
    sqlite3_finalize(stmt);
    test_app_free(&t);
}

TEST(test_resultado_e_historico)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    // Duas sessões entregues (a 1ª errando tudo que marca, a 2ª sem marcar nada).
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ESCAPE, 0);
    t.local.minute = 40;
    test_start(&t, S8("simulado-exemplo-2"));
    test_key(&t, KEY_DIGIT_1, 0);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    App_Sim *s = &t.app->sim;
    CHECK(s->result.has_previous); // há uma sessão anterior para a variação
    CHECK(s->result.materia_count == 4);
    u32 total = 0;
    for (u32 m = 0; m < s->result.materia_count; m++) {
        total += s->result.materias[m].total;
    }
    CHECK_EQ_INT(total, 35);
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    CHECK_EQ_INT(s->list.history_count, 2);
    CHECK_STR8(s->list.history[0].simulado, S8("simulado-exemplo-2")); // a mais recente primeiro
    // Clicar no cartão do realizado mais recente o abre (o acerto por disciplina); "Ver
    // resultado" abre o resultado dele.
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_HISTORY]);
    test_settle(&t);
    CHECK_EQ_INT(s->view, APP_SIM_LIST);
    CHECK(s->card_loaded && s->card_result.materia_count == 4);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_ACCESS]);
    test_settle(&t);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    CHECK_STR8(s->result.run.simulado, S8("simulado-exemplo-2"));
    // Sem nota de simulado ligada: o estado "o agente ainda vai escrever".
    CHECK_EQ_INT(s->note_key.len, 0);
    // Na revisão, "Gabarito final" no separador da disciplina rola de volta até o gabarito.
    sim_set_view(t.app, APP_SIM_REVIEW);
    test_settle(&t);
    test_settle(&t);
    f32 deep = ui_scroll(t.app->ui, t.app->content_id).offset;
    CHECK(deep > 0.0f);
    test_click_id(&t, s->ids[APP_SIM_ID_FINAL_LINK]);
    test_settle(&t);
    CHECK(!s->scroll_final);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset < deep);
    test_app_free(&t);
}

TEST(test_resetar_simulado)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    App_Confirm *c = &t.app->confirm;
    CHECK_EQ_INT(s->list.history_count, 1);
    u32 pending = s->list.upcoming_count;
    i64 session = s->list.history[0].session;
    // Entregue e sem reset: não se abre sessão nova no mesmo simulado (ficaria órfã).
    CHECK(!simulados_start(t.app, S8(TEST_SIM)));
    CHECK(!s->has_prova);
    // O ícone de reset (no cartão aberto) só abre a confirmação, com o foco em Cancelar.
    test_click_id(&t, s->ids[APP_SIM_ID_HISTORY]);
    test_settle(&t);
    test_click_id(&t, s->ids[APP_SIM_ID_RESET]);
    test_settle(&t);
    CHECK(c->modal.open && c->action == APP_CONFIRM_SIM_RESET && c->target == session);
    CHECK(ui_focus_id(t.app->ui) == c->cancel_id);
    CHECK_EQ_INT(s->list.history_count, 1);
    // Esc fecha sem resetar; Cancelar também.
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    CHECK(!c->modal.open && !c->modal.visible);
    CHECK_EQ_INT(s->list.history_count, 1);
    test_click_id(&t, s->ids[APP_SIM_ID_RESET]);
    test_settle(&t);
    test_click_id(&t, c->cancel_id);
    test_settle(&t);
    CHECK(!c->modal.open);
    CHECK_EQ_INT(s->list.history_count, 1);
    // Confirmar: o simulado volta para os pendentes (a sessão fica no banco, descartada).
    test_click_id(&t, s->ids[APP_SIM_ID_RESET]);
    test_settle(&t);
    test_click_id(&t, c->confirm_id);
    test_settle(&t);
    CHECK(!c->modal.open);
    CHECK_EQ_INT(s->list.history_count, 0);
    CHECK_EQ_INT(s->list.upcoming_count, pending + 1u);
    CHECK_EQ_INT(s->open_card_len, 0);
    test_app_free(&t);
}

TEST(test_nota_de_revisao)
{
    TestApp t;
    test_app_init(&t, 1920, 1040);
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    App_Sim *s = &t.app->sim;
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    CHECK_EQ_INT(s->note_key.len, 0); // ainda não há nota: "o agente ainda vai escrever"
    // Uma nota de simulado ligada pelo nome entra: o resultado a acha e o botão abre a leitura.
    Str8 error = {0};
    Str8 note = S8(
        "{\"formato\": \"concurseiro-notas\", \"versao\": 1, \"lote\": {\"chave\": \"n1\", "
        "\"autor\": \"claude\", \"escrito_em\": \"2026-11-22 13:00:00\"}, \"notas\": [{\"chave\": "
        "\"simulado-exemplo-1-revisao\", \"tipo\": \"simulado\", \"titulo\": \"Revisão do simulado "
        "1\", \"itens\": [{\"item\": \"" TEST_CARGO "/lingua-portuguesa\", \"principal\": true}], "
        "\"markdown\": \"# Revisão\\n\\nRetome a crase.\"}]}");
    CHECK(db_import_notas(t.db, t.arena, note, nullptr, 0, S8("2026-11-22 13:00:00"), nullptr,
                          &error));
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_HISTORY]);
    test_settle(&t);
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_ACCESS]);
    test_settle(&t);
    CHECK_EQ_INT(s->view, APP_SIM_RESULT);
    CHECK_STR8(s->note_key, S8("simulado-exemplo-1-revisao"));
    test_click_id(&t, t.app->sim.ids[APP_SIM_ID_NOTE]);
    test_settle(&t);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_NOTAS);
    CHECK(t.app->state.note >= 0);
    test_app_free(&t);
}

// ---- As vistas em vários tamanhos ---------------------------------------------------------------

TEST(test_vistas_tamanhos)
{
    const i32 sizes[][2] = {{1920, 1040}, {1280, 720}, {1024, 700}, {800, 600}};
    for (u32 n = 0; n < ARRAY_COUNT(sizes); n++) {
        for (u32 dark = 0; dark < 2; dark++) {
            TestApp t;
            test_app_init(&t, sizes[n][0], sizes[n][1]);
            app_set_theme(t.app, dark ? APP_THEME_DARK : APP_THEME_LIGHT);
            test_settle(&t);
            CHECK(test_has_ink(&t, (RectI) {0, 0, sizes[n][0], sizes[n][1]}));
            test_start(&t, S8(TEST_SIM));
            test_key(&t, KEY_DIGIT_2, 0);
            test_key(&t, KEY_M, 0);
            CHECK(test_has_ink(&t, (RectI) {300, 100, sizes[n][0], sizes[n][1]}));
            test_key(&t, KEY_ENTER, MOD_CTRL); // com a confirmação
            CHECK(test_has_ink(&t, (RectI) {300, 100, sizes[n][0], sizes[n][1]}));
            test_key(&t, KEY_ENTER, MOD_CTRL);
            CHECK_EQ_INT(t.app->sim.view, APP_SIM_RESULT);
            CHECK(test_has_ink(&t, (RectI) {300, 100, sizes[n][0], sizes[n][1]}));
            simulados_open_review(t.app);
            test_settle(&t);
            CHECK_EQ_INT(t.app->sim.view, APP_SIM_REVIEW);
            CHECK(test_has_ink(&t, (RectI) {300, 100, sizes[n][0], sizes[n][1]}));
            test_app_free(&t);
        }
    }
}

TEST(test_sem_banco_e_sem_edital)
{
    TestApp t = {0};
    t.arena = arena_create(0);
    t.app = app_create(&(App_Config) {0});
    ASSERT(t.app != nullptr);
    app_set_screen(t.app, APP_SCREEN_SIMULADOS);
    t.target = (Bitmap) {
        .pixels = PUSH_ARRAY(t.arena, u32, 800 * 600), .width = 800, .height = 600, .stride = 800};
    t.local = TEST_SUNDAY;
    t.time_us = TEST_START_US;
    test_settle(&t);
    CHECK(!t.app->sim.has_prova && t.app->sim.view == APP_SIM_LIST);
    app_open_simulado(t.app, S8(TEST_SIM), APP_SIMULADO_PROVA);
    test_settle(&t);
    CHECK(!t.app->sim.has_prova);
    app_destroy(t.app);
    arena_destroy(t.arena);
}

// "Acessar simulado" no Cronograma: o cartão do simulado na lista, aberto, sem começar a prova; o
// voltar (e o Esc) volta ao Cronograma. "Ver resultado" de lá também volta para lá.
TEST(test_aberto_pelo_cronograma)
{
    TestApp t;
    test_app_init(&t, 1600, 1000);
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_settle(&t);
    crono_open_simulado(t.app, S8(TEST_SIM), APP_SIMULADO_CARTAO);
    test_settle(&t);
    App_Sim *s = &t.app->sim;
    CHECK(t.app->state.screen == APP_SCREEN_SIMULADOS && t.app->state.from_crono);
    CHECK(s->view == APP_SIM_LIST && !s->has_prova && !s->scroll_card);
    CHECK_STR8(str8(s->open_card, s->open_card_len), S8("p:" TEST_SIM));
    CHECK(app_menu_screen(t.app) == APP_SCREEN_CRONOGRAMA);
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    CHECK(t.app->state.screen == APP_SCREEN_CRONOGRAMA && !t.app->state.from_crono);

    // Entregue, o resultado aberto de lá: o voltar volta ao Cronograma, não à lista.
    test_start(&t, S8(TEST_SIM));
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_key(&t, KEY_ENTER, MOD_CTRL);
    test_settle(&t);
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_settle(&t);
    crono_open_simulado(t.app, S8(TEST_SIM), APP_SIMULADO_RESULTADO);
    test_settle(&t);
    CHECK(s->view == APP_SIM_RESULT && t.app->state.from_crono);
    test_key(&t, KEY_ESCAPE, 0);
    test_settle(&t);
    CHECK(t.app->state.screen == APP_SCREEN_CRONOGRAMA);
    test_app_free(&t);
}

int main(void)
{
    RUN_TEST(test_lista);
    RUN_TEST(test_lista_volume);
    RUN_TEST(test_lista_titulos_longos);
    RUN_TEST(test_lista_aberta_primeiro);
    RUN_TEST(test_lista_aberto_acima);
    RUN_TEST(test_lista_foco_fora_da_janela);
    RUN_TEST(test_aberto_pelo_cronograma);
    RUN_TEST(test_meta_por_cargo);
    RUN_TEST(test_prova_tecla_fora_da_janela);
    RUN_TEST(test_clock_helpers);
    RUN_TEST(test_prova_responder_grava);
    RUN_TEST(test_prova_pagina_unica);
    RUN_TEST(test_prova_texto_base_ligacao);
    RUN_TEST(test_prova_certo_errado);
    RUN_TEST(test_prova_sem_gabarito);
    RUN_TEST(test_prova_sobrevive_a_fechar);
    RUN_TEST(test_prova_cronometro);
    RUN_TEST(test_prova_pausa);
    RUN_TEST(test_entregar_por_botao);
    RUN_TEST(test_entregar_ctrl_enter_duas_vezes);
    RUN_TEST(test_marcacoes_na_prova_e_no_resultado);
    RUN_TEST(test_entregar_pelo_tempo);
    RUN_TEST(test_entregar_pelo_tempo_fora_da_aba);
    RUN_TEST(test_entregar_vencido_ao_abrir);
    RUN_TEST(test_resultado_e_historico);
    RUN_TEST(test_resetar_simulado);
    RUN_TEST(test_nota_de_revisao);
    RUN_TEST(test_vistas_tamanhos);
    RUN_TEST(test_sem_banco_e_sem_edital);
    scratch_release_thread();
    return test_finish("simulados");
}
