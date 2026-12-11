// test_app.c — testes do app com o edital real num banco ":memory:": todas as telas e matérias
// nos dois temas em vários tamanhos e escalas; entrar e voltar (clique, Esc, Alt+←, botão
// lateral) e avançar; marcar e desmarcar com o banco conferido por db_load_cargo; "Marcar todos"
// e o desfazer; contagens e porcentagens; grupos abertos lembrados e a primeira visita; teclado
// da lista e da árvore; sessão de estudo (estados, intervalos gravados, encerrar e desfazer,
// despertar na virada do segundo, fechar o app contando); preferências gravadas; sem banco, sem
// edital e erro do banco; animações que assentam no mesmo quadro de "Reduzir movimento";
// determinismo, memória, ritmo de quadros; datas, formatos, ícones e fontes; a aba Notas (lista,
// busca, leitura com sumário e painel, favoritas, revisões com o desfazer, recarga).
//
// Os testes leem internos (estado do app, tabela de linhas, retângulos do cache da UI) graças ao
// build em unidade única.

#include "base/base.c"
#include "markdown/markdown.c" // notas; o db confere as imagens delas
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
#include "fixture_evolucao.h"

#include <float.h>  // FLT_MAX
#include <stdlib.h> // getenv
#include <unistd.h> // getpid (o mingw-w64 também tem)

static const u8 TEST_EDITAL[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};

#define TEST_CARGO "concordia-2026/analista-gestao-administrativa"
#define TEST_LP    TEST_CARGO "/lingua-portuguesa"
#define TEST_CE    TEST_CARGO "/conhecimentos-especificos"

#define TEST_MAX_EVENTS 16

static const App_DateTime TEST_DATE = {
    .year = 2026, .month = 11, .day = 18, .weekday = 3, .hour = 9, .minute = 30};

// Relógio dos quadros de teste (µs): começa num instante qualquer e anda 1/60 s por quadro.
#define TEST_START_US 5000000u
#define TEST_FRAME_US 16667u

// ---- Ambiente ------------------------------------------------------------------------------

typedef struct TestApp {
    App *app;
    Db *db; // do teste (nullptr nos testes sem banco); fechado em test_app_free
    Arena *arena;
    Bitmap target;
    InputEvent events[TEST_MAX_EVENTS];
    u32 event_count;
    Input input; // posição do mouse e botões entre quadros
    f32 display_scale;
    bool system_dark;
    App_DateTime local;
    u64 time_us;      // instante do próximo quadro
    R_Canvas *canvas; // App_FrameInput.canvas (nullptr: cada quadro pinta o alvo inteiro)
    App_FrameOutput output;
    // O vigia do -wal da plataforma (App_FrameInput): por padrão os testes fazem de conta que ele
    // existe (o app não confere o banco a cada 2 s); `db_changed` é a gravação que ele viu,
    // entregue no próximo quadro.
    bool no_watch;
    bool db_changed;
    // As notificações (App_FrameInput): a janela sem foco e a pilha de fora possível.
    bool away;
    bool overlay;
    bool semantics;        // a árvore semântica (App_FrameInput.semantics)
    u64 agent_failed;      // o pedido do agente que não começou, entregue no próximo quadro
    App_FileResult chosen; // a resposta do seletor de arquivo, entregue no próximo quadro
    // Respostas de rede entregues no próximo quadro (test_net_answer) e os pedidos ainda sem
    // resposta, de todos os quadros (cópias em `arena`).
    App_FetchResult *fetched;
    u32 fetched_count;
    App_FetchRequest requests[APP_FETCH_MAX_PENDING * 8u];
    u32 request_count;
} TestApp;

// Banco em memória com o edital real importado.
static Db *test_db_create(Arena *arena)
{
    Str8 error = {0};
    Db *db = db_open(arena, S8(":memory:"), &error);
    ASSERT(db != nullptr);
    bool imported =
        db_import_edital(db, arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error);
    ASSERT(imported);
    return db;
}

static void test_app_start(TestApp *t, const App_Config *config)
{
    t->app = app_create(config);
    ASSERT(t->app != nullptr);
    // Os testes de telas e interação conferem o estado final: sem animações. Os do movimento
    // ligam de novo.
    app_set_reduce_motion(t->app, true);
}

// App com um banco próprio (o edital real), ou sem banco se `with_db` é false.
static void test_app_init_ex(TestApp *t, i32 width, i32 height, f32 display_scale, bool with_db)
{
    *t = (TestApp) {0};
    t->arena = arena_create(0);
    if (with_db) {
        t->db = test_db_create(t->arena);
    }
    test_app_start(t, &(App_Config) {.db = t->db});
    t->target = (Bitmap) {
        .pixels = PUSH_ARRAY(t->arena, u32, (u64) width * (u64) height),
        .width = width,
        .height = height,
        .stride = width,
    };
    t->display_scale = display_scale;
    t->local = TEST_DATE;
    t->time_us = TEST_START_US;
}

static void test_app_init(TestApp *t, i32 width, i32 height, f32 display_scale)
{
    test_app_init_ex(t, width, height, display_scale, true);
}

// Fecha o app e abre outro no mesmo banco (o que o usuário vê ao reabrir o programa).
static void test_app_restart(TestApp *t)
{
    app_destroy(t->app);
    test_app_start(t, &(App_Config) {.db = t->db});
}

static void test_app_free(TestApp *t)
{
    app_destroy(t->app);
    if (t->db != nullptr) {
        db_close(t->db);
    }
    arena_destroy(t->arena);
}

// `needle` aparece em `text` (str8_find devolve text.len quando não acha; comparar com SIZE_MAX
// passaria sempre).
static bool test_contains(Str8 text, Str8 needle) { return str8_find(text, needle, 0) < text.len; }

static void test_frame(TestApp *t)
{
    t->input.events = t->events;
    t->input.event_count = t->event_count;
    App_FrameInput frame = {
        .input = &t->input,
        .display_scale = t->display_scale,
        .system_dark = t->system_dark,
        .time_us = t->time_us,
        .local = t->local,
        .canvas = t->canvas,
        .fetched = t->fetched,
        .fetched_count = t->fetched_count,
        .db_watched = !t->no_watch,
        .db_changed = t->db_changed,
        .away = t->away,
        .overlay = t->overlay,
        .semantics = t->semantics,
        .agent_failed = t->agent_failed,
        .chosen = t->chosen,
    };
    app_frame(t->app, &frame, t->target, &t->output);
    t->db_changed = false;
    t->agent_failed = 0;
    t->chosen = (App_FileResult) {0};
    t->fetched = nullptr;
    t->fetched_count = 0;
    for (u32 i = 0; i < t->output.fetch_count && t->request_count < ARRAY_COUNT(t->requests); i++) {
        t->requests[t->request_count++] = (App_FetchRequest) {
            .id = t->output.fetches[i].id,
            .url = str8_copy(t->arena, t->output.fetches[i].url),
        };
    }
    t->event_count = 0;
    t->time_us += TEST_FRAME_US;
}

// Quadros até a tela assentar (sem animação pedida), no máximo `limit`; devolve quantos.
static u32 test_settle(TestApp *t, u32 limit)
{
    u32 frames = 0;
    while (t->output.animating && frames < limit) {
        test_frame(t);
        frames++;
    }
    return frames;
}

static void test_push(TestApp *t, InputEvent event)
{
    ASSERT(t->event_count < TEST_MAX_EVENTS);
    t->events[t->event_count++] = event;
}

static void test_key(TestApp *t, Key key, u32 mods)
{
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods});
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods});
}

// Um quadro só com a tecla.
static void test_key_frame(TestApp *t, Key key, u32 mods)
{
    test_key(t, key, mods);
    test_frame(t);
}

static void test_mouse_move(TestApp *t, V2 point)
{
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = point});
    t->input.mouse_position = point;
    t->input.mouse_inside = true;
}

// Pressiona e solta um botão do mouse em `point`, no mesmo quadro.
static void test_button(TestApp *t, V2 point, MouseButton button)
{
    test_mouse_move(t, point);
    test_push(t,
              (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN, .button = button, .position = point});
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP, .button = button, .position = point});
    test_frame(t);
}

static void test_click(TestApp *t, V2 point) { test_button(t, point, MOUSE_BUTTON_LEFT); }

static V2 test_rect_center(Rect r) { return v2((r.x0 + r.x1) * 0.5f, (r.y0 + r.y1) * 0.5f); }

// O ponto (x, y) da janela em dp, em pixels do último quadro (a escala acompanha a janela).
static V2 test_dp(const TestApp *t, f32 x, f32 y)
{
    return v2(x * t->app->scale, y * t->app->scale);
}

// O retângulo de (x0, y0) a (x1, y1) em dp, em pixels do último quadro (arredondado para fora).
static RectI test_dp_rect(const TestApp *t, f32 x0, f32 y0, f32 x1, f32 y1)
{
    f32 s = t->app->scale;
    return (RectI) {(i32) floorf(x0 * s), (i32) floorf(y0 * s), (i32) ceilf(x1 * s),
                    (i32) ceilf(y1 * s)};
}

// Começo da coluna de conteúdo (dp), no último quadro.
static f32 test_column_x(const TestApp *t)
{
    const App_Layout *layout = &t->app->layout;
    return layout->menu + (layout->width - layout->menu - layout->column) * 0.5f;
}

// Clique no centro do nó `id` (retângulo do último quadro).
static void test_click_id(TestApp *t, UI_Id id)
{
    Rect rect = ui_rect(t->app->ui, id);
    ASSERT(!rect_is_empty(rect));
    V2 at = test_rect_center(rect);
    if (at.y < 0.0f || at.y >= (f32) t->target.height) {
        // Fora da janela: a página rola até ele antes (um clique de verdade o pediria à vista).
        UI_Scroll scroll = ui_scroll(t->app->ui, t->app->content_id);
        ui_scroll_to(t->app->ui, t->app->content_id,
                     scroll.offset + at.y - (f32) t->target.height * 0.5f, ui_motion(0));
        test_frame(t);
        test_frame(t);
        at = test_rect_center(ui_rect(t->app->ui, id));
    }
    test_click(t, at);
}

static u32 test_pixel(const TestApp *t, i32 x, i32 y)
{
    ASSERT(x >= 0 && y >= 0 && x < t->target.width && y < t->target.height);
    return t->target.pixels[(u64) y * (u64) t->target.stride + (u64) x] & 0x00FFFFFFu;
}

static u32 test_rgb(Color color) { return color & 0x00FFFFFFu; }

// O fundo da janela no pixel (x, y) (app_fundo.c): o que aparece onde nada é desenhado.
static u32 test_ground(const TestApp *t, i32 x, i32 y)
{
    Bitmap b = t->app->backdrop.sharp;
    ASSERT(x >= 0 && y >= 0 && x < b.width && y < b.height);
    return b.pixels[(u64) y * (u64) b.stride + (u64) x] & 0x00FFFFFFu;
}

// O pixel (x, y) é o vidro de tom `tint` (o fundo fosco com o tom por cima) ou, sem `tint`, o fundo
// nítido; com 1 de folga por canal (o render arredonda a mistura do seu jeito).
static bool test_is_ground(const TestApp *t, i32 x, i32 y, const Color *tint)
{
    u32 want = test_ground(t, x, y);
    if (tint != nullptr) {
        Bitmap b = t->app->backdrop.soft;
        Color soft = b.pixels[(u64) y * (u64) b.stride + (u64) x];
        want = test_rgb(app_over(soft, *tint, (f32) color_a(*tint) / 255.0f));
    }
    u32 got = test_pixel(t, x, y);
    for (u32 shift = 0; shift < 24u; shift += 8u) {
        i32 d = (i32) ((got >> shift) & 255u) - (i32) ((want >> shift) & 255u);
        if (d < -1 || d > 1) {
            return false;
        }
    }
    return true;
}

// Algum pixel do retângulo (recortado ao alvo) não é o fundo (test_is_ground).
static bool test_region_has_ink_on(const TestApp *t, RectI r, const Color *tint)
{
    r = recti_intersect(r, (RectI) {0, 0, t->target.width, t->target.height});
    for (i32 y = r.y0; y < r.y1; y++) {
        for (i32 x = r.x0; x < r.x1; x++) {
            if (!test_is_ground(t, x, y, tint)) {
                return true;
            }
        }
    }
    return false;
}

// Item do cargo carregado no app pela chave completa.
static Db_Item *test_item_in(Db_Item *items, u32 count, Str8 key)
{
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(items[i].key, key)) {
            return &items[i];
        }
        Db_Item *found = test_item_in(items[i].children, items[i].child_count, key);
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

static Db_Item *test_item(TestApp *t, Str8 key)
{
    Db_Item *item = test_item_in(t->app->cargo.materias, t->app->cargo.materia_count, key);
    ASSERT(item != nullptr);
    return item;
}

// O mesmo item lido de novo do banco (o que ficou gravado), por um app novo no mesmo banco,
// como ao reabrir o programa. Devolve uma cópia (as strings em t->arena).
static Db_Item test_item_in_db(TestApp *t, Str8 key)
{
    App *reopened = app_create(&(App_Config) {.db = t->db});
    ASSERT(reopened != nullptr && reopened->has_cargo);
    Db_Item *item = test_item_in(reopened->cargo.materias, reopened->cargo.materia_count, key);
    ASSERT(item != nullptr);
    Db_Item copy = *item;
    copy.key = str8_copy(t->arena, item->key);
    copy.done_on = str8_copy(t->arena, item->done_on);
    copy.children = nullptr;
    app_destroy(reopened);
    return copy;
}

// Linha da árvore (do último quadro) de um item.
static const App_TreeRow *test_row(TestApp *t, Str8 key)
{
    for (u32 i = 0; i < t->app->row_count; i++) {
        if (str8_equal(t->app->rows[i].item->key, key)) {
            return &t->app->rows[i];
        }
    }
    return nullptr;
}

static void test_click_row(TestApp *t, Str8 key)
{
    const App_TreeRow *row = test_row(t, key);
    ASSERT(row != nullptr);
    test_click_id(t, row->id);
}

// Deixa aberta no Edital só a matéria `index` (-1: nenhuma), direto no estado (sem clique).
static void test_only_materia(TestApp *t, i32 index)
{
    for (u32 i = 0; i < t->app->cargo.materia_count; i++) {
        app_set_materia_open(t->app, (i32) i, (i32) i == index);
    }
}

// Abre a matéria `index` pela lista (clique no cartão), como o usuário faz; as outras ficam
// fechadas (a tabela de linhas do quadro é só dela).
static void test_open_materia(TestApp *t, u32 index)
{
    app_set_screen(t->app, APP_SCREEN_EDITAL);
    for (u32 i = 0; i < t->app->cargo.materia_count; i++) {
        if (i != index) {
            app_set_materia_open(t->app, (i32) i, false);
        }
    }
    test_frame(t);
    if (!app_materia_open(t->app, (i32) index)) {
        test_click_id(t, t->app->card_ids[index]);
    }
    test_frame(t); // as linhas entram na tabela
    ASSERT(app_materia_open(t->app, (i32) index));
}

// O agente marca o tópico `key` (só ele marca o estudado): inteiro, com `part` 0, ou a parte `part`
// de `parts`, no dia de TEST_DATE. Grava pelo banco do teste; quem chama reabre o app
// (test_app_restart) para a árvore relida.
static void test_agent_mark(TestApp *t, Str8 key, i32 part, i32 parts)
{
    Str8 error = {0};
    db_set_actor(t->db, DB_ACTOR_AGENTE);
    bool ok = part == 0 ? db_set_done(t->db, t->arena, &key, 1, true, S8("2026-11-18"), &error)
                        : db_set_topic_study(t->db, t->arena, key, 0, part, parts, true,
                                             S8("2026-11-18"), &error);
    db_set_actor(t->db, DB_ACTOR_DONO);
    if (!ok) {
        fprintf(stderr, "    a marca do agente: %.*s\n", (int) error.len,
                (const char *) error.data);
    }
    ASSERT(ok);
}

// Parado: sem animação e sem despertar, a não ser o da virada do dia de estudo (04:00, horas
// adiante), quando a contagem e o "hoje" do Cronograma mudam.
static bool test_idle(const TestApp *t)
{
    u64 turn = t->app->time_us +
               (u64) app_date_seconds_to_turn(t->local, t->app->day_turn) * APP_MICROSECONDS;
    return !t->output.animating && (t->output.wake_at_us == 0 || t->output.wake_at_us == turn);
}

// ---- Telas, tamanhos e escalas ------------------------------------------------------------

// Todas as telas num tamanho de janela, nas três escalas e nos dois temas (um teste por tamanho,
// para as fatias do build.sh dividirem o trabalho: a 4K sozinha é a metade).
static void test_all_screens_at(i32 width, i32 height)
{
    static const f32 scales[] = {1.0f, 1.25f, 2.0f};
    u32 frames = 0;
    bool all_ok = true;
    {
        TestApp t;
        test_app_init(&t, width, height, 1.0f);
        for (u32 k = 0; k < ARRAY_COUNT(scales); k++) {
            t.display_scale = scales[k];
            for (u32 dark = 0; dark < 2; dark++) {
                app_set_theme(t.app, dark != 0 ? APP_THEME_DARK : APP_THEME_LIGHT);
                const App_Theme *theme = dark != 0 ? &APP_PALETTE_DARK : &APP_PALETTE_LIGHT;
                // As sete telas e, na aba Edital, cada uma das matérias abertas.
                for (u32 view = 0; view < APP_SCREEN_COUNT + 4u; view++) {
                    if (view < APP_SCREEN_COUNT) {
                        test_only_materia(&t, -1);
                        app_set_screen(t.app, (App_Screen) view);
                    } else {
                        app_set_screen(t.app, APP_SCREEN_EDITAL);
                        test_only_materia(&t, (i32) (view - APP_SCREEN_COUNT));
                    }
                    test_frame(&t);
                    frames++;
                    i32 w = t.target.width;
                    i32 h = t.target.height;
                    // Canto inferior direito: o fundo (no Edital, o vidro do rodapé). Canto
                    // inferior esquerdo: o vidro do menu.
                    Color menu = app_alpha(theme->sidebar, APP_GLASS_SIDEBAR);
                    Color bar = app_alpha(theme->bg, APP_GLASS_BAR);
                    bool footer = view == APP_SCREEN_EDITAL || view >= APP_SCREEN_COUNT;
                    bool ok = test_is_ground(&t, w - 1, h - 1, footer ? &bar : nullptr) &&
                              test_is_ground(&t, 1, h - 1, &menu);
                    // O ladrilho do cabeçalho aparece no começo da coluna.
                    f32 scale = t.app->scale;
                    i32 left = (i32) (test_column_x(&t) * scale);
                    if (view == APP_SCREEN_NOTAS) {
                        // A lista de Notas é uma coluna centrada (até 2400 dp); a capa de Questões
                        // ocupa a coluna inteira, como o Edital.
                        left += (i32) (MAX(0.0f, t.app->layout.column - NOTES_LIST_WIDTH) * 0.5f *
                                       scale);
                    }
                    i32 top = (i32) (t.app->layout.top * scale);
                    RectI tile = {left, top, left + (i32) (40.0f * scale),
                                  top + (i32) (40.0f * scale)};
                    ok = ok && test_region_has_ink_on(&t, tile, nullptr);
                    ok = ok && !t.output.quit;
                    if (!ok) {
                        fprintf(stderr, "  falhou: %dx%d escala %.2f tema %u tela %u\n", w, h,
                                (double) scales[k], dark, view);
                    }
                    all_ok = all_ok && ok;
                }
            }
        }
        test_app_free(&t);
    }
    CHECK(all_ok);
    CHECK_EQ_INT(frames, 3 * 2 * (APP_SCREEN_COUNT + 4));
}

// A janela mínima, duas no piso do ajuste, a de referência e uma 4K (ajuste 1,75).
TEST(test_all_screens_760) { test_all_screens_at(760, 520); }
TEST(test_all_screens_1280) { test_all_screens_at(1280, 800); }
TEST(test_all_screens_1920) { test_all_screens_at(1920, 1040); }
TEST(test_all_screens_4k) { test_all_screens_at(3840, 2160); }

// Os pontos de quebra da geometria (docs/design-visual.md): a coluna ocupa a área inteira menos as
// margens, sem máximo.
TEST(test_layout)
{
    // A janela de referência (1920 × 1040 px a 0,875 px por dp): coluna de 296 dp até a margem.
    f32 reference = 1920.0f / APP_FIT_BASE;
    App_Layout wide = app_layout_compute(reference, 1040.0f / APP_FIT_BASE, false);
    CHECK(!wide.rail && !wide.compact);
    CHECK_NEAR(wide.menu + wide.margin, 296.0f, 0.0f);
    CHECK_NEAR(wide.column, reference - 240.0f - 2.0f * 56.0f, 1e-3f);
    CHECK_NEAR(app_layout_compute(4000.0f, 2000.0f, false).column, 4000.0f - 352.0f, 0.0f);
    App_Layout medium = app_layout_compute(1280.0f, 800.0f, false);
    CHECK(!medium.rail && !medium.compact && medium.column >= 920.0f);
    CHECK(app_layout_compute(1271.0f, 800.0f, false).compact); // coluna abaixo de 920
    App_Layout narrow = app_layout_compute(1024.0f, 640.0f, false);
    CHECK(!narrow.rail && narrow.compact); // 1280 × 800 a 125%
    App_Layout rail = app_layout_compute(760.0f, 520.0f, false);
    CHECK(rail.rail && rail.compact);
    CHECK_NEAR(rail.column, 760.0f - 64.0f - 48.0f, 0.0f);
    CHECK(app_layout_compute(1600.0f, 579.0f, false).rail);
    CHECK(app_layout_compute(999.0f, 1000.0f, false).rail);
    CHECK(app_layout_compute(100.0f, 100.0f, false).column > 0.0f); // zoom absurdo: nada quebra
    CHECK(rail.narrow && !wide.narrow);
    // Recolhido pelo dono numa janela larga: o trilho, sem o modo compacto (a coluna ganha os 176
    // dp do menu com as margens de sempre).
    App_Layout folded = app_layout_compute(reference, 1040.0f / APP_FIT_BASE, true);
    CHECK(folded.rail && !folded.narrow && !folded.compact);
    CHECK_NEAR(folded.column, reference - 64.0f - 2.0f * 56.0f, 1e-3f);
    CHECK(app_layout_compute(1271.0f, 800.0f, true).compact == false); // a coluna passa de 920
}

// O ajuste da janela (docs/design-visual.md, "Janela, coluna e pontos de quebra").
TEST(test_user_message)
{
    // A frase da falha para o dono: maiúscula e sem o diagnóstico do SQLite (o último, se há dois).
    Arena *arena = arena_create(0);
    CHECK_STR8(app_user_message(arena, S8("não abriu o banco (SQLite 14: unable to open)")),
               S8("Não abriu o banco"));
    CHECK_STR8(app_user_message(arena, S8("a (SQLite 1: x) b (SQLite 5: locked)")),
               S8("A (SQLite 1: x) b"));
    CHECK_STR8(app_user_message(arena, S8("Sem diagnóstico.")), S8("Sem diagnóstico."));
    CHECK_EQ_INT(app_user_message(arena, (Str8) {0}).len, 0);
    arena_destroy(arena);
}

TEST(test_window_fit)
{
    // A referência dá exatamente a base, com qualquer escala do sistema.
    CHECK_NEAR(app_window_fit(1920, 1040, 1.0f), APP_FIT_BASE, 0.0f);
    CHECK_NEAR(app_window_fit(3840, 2080, 2.0f), APP_FIT_BASE, 0.0f);
    CHECK_NEAR(app_window_fit(2400, 1300, 1.25f), APP_FIT_BASE, 0.0f);
    // Na proporção da janela, pelo lado que aperta mais.
    CHECK_NEAR(app_window_fit(3840, 2080, 1.0f), 1.75f, 0.0f);
    CHECK_NEAR(app_window_fit(3840, 1040, 1.0f), APP_FIT_BASE, 0.0f); // larga e baixa
    CHECK_NEAR(app_window_fit(1920, 2080, 1.0f), APP_FIT_BASE, 0.0f); // estreita e alta
    // Passos de 1/40, ao mais próximo: 0,875 × 2000/1920 = 0,911 → 0,9.
    CHECK_NEAR(app_window_fit(2000, 1100, 1.0f), 0.9f, 0.0f);
    // Redimensionando de pixel em pixel: só passos inteiros, nunca para trás, e poucos tamanhos.
    f32 previous = 0.0f;
    u32 changes = 0;
    for (i32 width = 1280; width <= 3840; width++) {
        f32 fit = app_window_fit(width, width * 1040 / 1920, 1.0f);
        CHECK_NEAR(fit * APP_FIT_STEPS, roundf(fit * APP_FIT_STEPS), 0.0f);
        CHECK(fit >= previous);
        changes += fit != previous ? 1u : 0u;
        previous = fit;
    }
    CHECK_EQ_INT(changes, 1 + 70 - 32); // de 0,8 (32/40) a 1,75 (70/40)
    // Piso e teto.
    CHECK_NEAR(app_window_fit(1280, 720, 1.0f), APP_FIT_MIN, 0.0f);
    CHECK_NEAR(app_window_fit(760, 520, 1.0f), APP_FIT_MIN, 0.0f);
    CHECK_NEAR(app_window_fit(1, 1, 1.0f), APP_FIT_MIN, 0.0f);
    CHECK_NEAR(app_window_fit(15360, 8640, 1.0f), APP_FIT_MAX, 0.0f);
    CHECK_NEAR(app_window_fit(INT32_MAX, INT32_MAX, 1.0f), APP_FIT_MAX, 0.0f);
    CHECK_NEAR(app_window_fit(1920, 1040, 1e-30f), APP_FIT_MAX, 0.0f);
    CHECK_NEAR(app_window_fit(1920, 1040, FLT_MAX), APP_FIT_MIN, 0.0f);
    // Sem tamanho (janela minimizada), a base; escala do sistema inválida vale 1.
    CHECK_NEAR(app_window_fit(0, 1040, 1.0f), APP_FIT_BASE, 0.0f);
    CHECK_NEAR(app_window_fit(1920, 0, 1.0f), APP_FIT_BASE, 0.0f);
    CHECK_NEAR(app_window_fit(-5, -5, 1.0f), APP_FIT_BASE, 0.0f);
    static const f32 invalid[] = {0.0f, -1.0f, NAN, INFINITY, -INFINITY};
    for (u32 i = 0; i < ARRAY_COUNT(invalid); i++) {
        CHECK_NEAR(app_window_fit(1920, 1040, invalid[i]), APP_FIT_BASE, 0.0f);
        CHECK_NEAR(app_window_fit(3840, 2080, invalid[i]), 1.75f, 0.0f);
    }
}

// ---- Navegação ------------------------------------------------------------------------------

TEST(test_open_and_back)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    CHECK_EQ_INT(t.app->cargo.materia_count, 4);

    // Clique no cartão: a matéria abre no lugar, já no quadro do clique (a tela é a mesma: nem a
    // rolagem nem a entrada animada mudam).
    u32 view = app_view_code(&t.app->state);
    test_click_id(&t, t.app->card_ids[0]);
    CHECK(app_materia_open(t.app, 0));
    CHECK_EQ_INT(app_view_code(&t.app->state), view);
    test_frame(&t);
    // Outra abre junto: várias ao mesmo tempo.
    test_click_id(&t, t.app->card_ids[3]);
    test_frame(&t);
    CHECK(app_materia_open(t.app, 0) && app_materia_open(t.app, 3));
    CHECK(!app_materia_open(t.app, 1) && !app_materia_open(t.app, 2));

    // Esc com o foco no cartão aberto o fecha (e só ele); de novo, é da UI (tira o foco).
    ui_focus_set(t.app->ui, t.app->card_ids[3], false);
    test_frame(&t);
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK(!app_materia_open(t.app, 3) && app_materia_open(t.app, 0));
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[3]);
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_EDITAL);
    CHECK(app_materia_open(t.app, 0));

    // Voltar e avançar não abrem nem fecham matérias (não são navegação).
    test_key_frame(&t, KEY_LEFT, MOD_ALT);
    test_button(&t, v2(800, 500), MOUSE_BUTTON_BACK);
    test_key_frame(&t, KEY_RIGHT, MOD_ALT);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_EDITAL);
    CHECK(app_materia_open(t.app, 0) && !app_materia_open(t.app, 3));

    // O cabeçalho do cartão aberto o fecha.
    test_click_id(&t, t.app->card_ids[0]);
    CHECK(!app_materia_open(t.app, 0));
    test_frame(&t);

    // As abertas ficam lembradas no banco: ao trocar de aba, com o Edital de novo pelo menu e ao
    // reabrir o programa.
    test_click_id(&t, t.app->card_ids[1]);
    test_frame(&t);
    test_key_frame(&t, KEY_DIGIT_1, MOD_CTRL);
    test_key_frame(&t, KEY_DIGIT_2, MOD_CTRL);
    test_key_frame(&t, KEY_DIGIT_2, MOD_CTRL);
    CHECK(app_materia_open(t.app, 1));
    test_app_restart(&t);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    CHECK(app_materia_open(t.app, 1) && !app_materia_open(t.app, 0));
    test_app_free(&t);
}

// Teclado da lista: setas, Home, End, Enter e → abrem, ← e Esc fecham; ↑ e ↓ passam pelas
// árvores abertas.
TEST(test_list_keyboard)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    ui_focus_set(t.app->ui, t.app->card_ids[0], true);
    test_frame(&t);
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[1]);
    test_key_frame(&t, KEY_END, 0);
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[3]);
    test_key_frame(&t, KEY_DOWN, 0); // no fim, fica
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[3]);
    test_key_frame(&t, KEY_HOME, 0);
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[0]);
    test_key_frame(&t, KEY_UP, 0);
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[0]);
    test_key_frame(&t, KEY_DOWN, 0);
    test_key_frame(&t, KEY_RIGHT, 0); // → abre na hora
    CHECK(app_materia_open(t.app, 1));
    test_frame(&t);
    // ↓ entra na árvore; do cartão de baixo, ↑ volta à última linha dela.
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK(ui_focus_id(t.app->ui) == t.app->rows[0].id && t.app->rows[0].materia == 1);
    ui_focus_set(t.app->ui, t.app->card_ids[2], true);
    test_frame(&t);
    test_key_frame(&t, KEY_UP, 0);
    UI_Id last = 0;
    for (u32 i = 0; i < t.app->row_count; i++) {
        last = t.app->rows[i].navigable ? t.app->rows[i].id : last;
    }
    CHECK(last != 0 && ui_focus_id(t.app->ui) == last);
    // Esc com o foco visível numa linha: a matéria fecha e o foco vai ao cartão dela.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(!app_materia_open(t.app, 1));
    CHECK(ui_focus_id(t.app->ui) == t.app->card_ids[1]);
    CHECK(ui_signal(t.app->ui, t.app->card_ids[1]).focus_visible);
    // Enter com o foco no cartão: clique (abre); ← fecha.
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t);
    CHECK(app_materia_open(t.app, 1));
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK(!app_materia_open(t.app, 1));
    test_app_free(&t);
}

// A opção "Mostrar desempenho" do rodapé preso ao pé do Edital esconde as colunas das questões e do
// acerto e fica gravada nas preferências.
TEST(test_edital_questions_option)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    CHECK(!t.app->state.hide_questions);
    const App_Layout *l = &t.app->layout;
    f32 width = l->width - l->menu;
    f32 right = l->menu + l->margin + (width - 2.0f * l->margin - l->column) * 0.5f + l->column;
    test_click(&t, test_dp(&t, right - 18.0f, l->height - 26.0f)); // o interruptor
    test_frame(&t);
    CHECK(t.app->state.hide_questions);
    test_app_restart(&t);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    CHECK(t.app->state.hide_questions);
    test_app_free(&t);
}

// ---- Marcações -----------------------------------------------------------------------------

// O estudado é do agente: o Edital mostra as marcas e as partes que ele grava, e nem o clique, nem
// o Espaço, nem o E (o antigo modo de edição) marcam um tópico.
TEST(test_marks_by_agent)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_open_materia(&t, 0);
    // Folha dentro de um assunto (o primeiro com pendências abriu na primeira visita).
    Str8 group = S8(TEST_LP "/leitura-interpretacao");
    Str8 leaf = S8(TEST_LP "/leitura-interpretacao/tipologia-textual");
    test_click_row(&t, leaf);
    test_frame(&t);
    ui_focus_set(t.app->ui, test_row(&t, leaf)->id, true);
    test_frame(&t);
    test_key_frame(&t, KEY_SPACE, 0);
    test_key_frame(&t, KEY_E, 0);
    test_key(&t, KEY_SPACE, MOD_SHIFT);
    test_frame(&t);
    CHECK(!test_item(&t, leaf)->done && !test_item_in_db(&t, leaf).done);
    CHECK_EQ_INT(t.app->cargo.done_count, 0);

    // O agente marca um tópico inteiro e duas partes de outro: a árvore relida mostra os dois, e o
    // tópico em partes conta como em progresso no assunto e na matéria (não como concluído).
    Str8 parted = S8(TEST_LP "/leitura-interpretacao/niveis-linguagem");
    test_agent_mark(&t, leaf, 0, 0);
    test_agent_mark(&t, parted, 1, 3);
    test_agent_mark(&t, parted, 2, 3);
    test_app_restart(&t);
    test_open_materia(&t, 0);
    Db_Item *item = test_item(&t, leaf);
    CHECK(item->done && item->parts_done == 0);
    CHECK_STR8(item->done_on, S8("2026-11-18"));
    Db_Item *half = test_item(&t, parted);
    CHECK(!half->done && half->parts_done == 2 && half->parts_total == 3);
    const Db_Item *lp = t.app->materias[0].item;
    CHECK_EQ_INT(test_item(&t, group)->done_count, 1);
    CHECK_EQ_INT(test_item(&t, group)->started_count, 1);
    CHECK_EQ_INT(lp->done_count, 1);
    CHECK_EQ_INT(lp->started_count, 1);
    CHECK_EQ_INT(lp->leaf_count, 31);
    CHECK_EQ_INT(t.app->cargo.done_count, 1);
    CHECK_EQ_INT(t.app->cargo.leaf_count, 164);
    CHECK_EQ_INT(t.app->materias[0].complete, 0);

    // A última parte conclui o tópico; com a outra folha, o assunto fica completo.
    test_agent_mark(&t, parted, 3, 3);
    test_agent_mark(&t, S8(TEST_LP "/leitura-interpretacao/compreensao-interpretacao"), 0, 0);
    test_app_restart(&t);
    test_open_materia(&t, 0);
    half = test_item(&t, parted);
    CHECK(half->done && half->voltas == 1 && half->parts_done == 0);
    CHECK_EQ_INT(test_item(&t, group)->done_count, 3);
    CHECK_EQ_INT(test_item(&t, group)->started_count, 0);
    CHECK_EQ_INT(t.app->materias[0].complete, 1);
    test_app_free(&t);
}

// ---- Abertos e fechados -----------------------------------------------------------------------

// As chaves das folhas da subárvore de `item`, em ordem, a partir de `out[count]`; devolve o total.
static u32 test_leaf_keys(const Db_Item *item, Str8 *out, u32 count)
{
    if (item->child_count == 0) {
        out[count] = item->key;
        return count + 1u;
    }
    for (u32 i = 0; i < item->child_count; i++) {
        count = test_leaf_keys(&item->children[i], out, count);
    }
    return count;
}

// Duas voltas completas e outra em partes chegam à árvore, às contas e à coluna de estudo.
TEST(test_marks_rounds)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    Str8 keys[200];
    u32 count = 0;
    for (u32 m = 0; m < t.app->cargo.materia_count; m++) {
        count = test_leaf_keys(&t.app->cargo.materias[m], keys, count);
    }
    for (u32 i = 0; i < count; i++) {
        keys[i] = str8_copy(t.arena, keys[i]);
    }
    Str8 error = {};
    db_set_actor(t.db, DB_ACTOR_AGENTE);
    for (u32 i = 0; i < count; i++) {
        CHECK(db_set_topic_study(t.db, t.arena, keys[i], 1, 0, 0, true, S8("2026-11-18"), &error));
    }
    CHECK(db_set_topic_study(t.db, t.arena, keys[0], 2, 1, 3, true, S8("2026-11-18"), &error));
    test_app_restart(&t);
    test_open_materia(&t, 0);
    Db_Item *leaf = test_item(&t, keys[0]);
    CHECK(leaf->done && leaf->voltas == 1 && leaf->volta_now == 2);
    CHECK_EQ_INT(t.app->cargo.round, 2);
    CHECK_EQ_INT(t.app->cargo.done_count, 0);
    UI_TextStyle style = app_text_style(t.app->fonts.medium, APP_TYPE_META, t.app->theme->info);
    CHECK(app_measure(&style, S8("2ª volta · 1/3")) <= MATERIA_STATUS_W);
    db_set_actor(t.db, DB_ACTOR_AGENTE);
    for (u32 i = 0; i < count; i++) {
        CHECK(db_set_topic_study(t.db, t.arena, keys[i], 2, 0, 0, true, S8("2026-11-18"), &error));
    }
    test_app_restart(&t);
    test_open_materia(&t, 0);
    CHECK_EQ_INT(test_item(&t, keys[0])->voltas, 2);
    CHECK_EQ_INT(t.app->cargo.times, 2);
    CHECK_EQ_INT(t.app->cargo.done_count, count);
    CHECK_EQ_INT(t.app->cargo.materias[0].times, 2);
    style = app_text_style(t.app->fonts.medium, APP_TYPE_META, t.app->theme->info);
    CHECK(app_measure(&style, S8("Estudado ×2")) <= MATERIA_STATUS_W);
    CHECK(app_measure(&style, S8("Concluído ×2")) <= MATERIA_STATUS_W);
    test_app_free(&t);
}

TEST(test_open_state)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    // Primeira visita: abre o primeiro assunto com subitens pendentes, e lembra.
    CHECK(t.app->materias[3].first_visit);
    test_open_materia(&t, 3);
    Db_Item *laws = test_item(&t, S8(TEST_CE "/leis-municipais"));
    CHECK_EQ_INT(laws->open, 1);
    CHECK_EQ_INT(test_item_in_db(&t, S8(TEST_CE "/leis-municipais")).open, 1);
    Db_Item *admin = test_item(&t, S8(TEST_CE "/administracao-publica"));
    CHECK_EQ_INT(admin->open, -1);

    // Clique no cabeçalho abre; num tópico com subitens, a linha abre também.
    test_click_row(&t, S8(TEST_CE "/administracao-publica"));
    CHECK_EQ_INT(admin->open, 1);
    test_frame(&t);
    Str8 nested = S8(TEST_CE "/administracao-publica/administrador-publico");
    test_click_row(&t, nested);
    CHECK_EQ_INT(test_item(&t, nested)->open, 1);
    test_frame(&t);
    CHECK(test_row(&t, S8(TEST_CE "/administracao-publica/administrador-publico/poderes")) !=
          nullptr);
    test_click_row(&t, S8(TEST_CE "/leis-municipais"));
    CHECK_EQ_INT(laws->open, 0);

    // Reabrir o programa: tudo como ficou, sem nova "primeira visita".
    test_app_restart(&t);
    CHECK(!t.app->materias[3].first_visit);
    test_open_materia(&t, 3);
    CHECK_EQ_INT(test_item(&t, S8(TEST_CE "/leis-municipais"))->open, 0);
    CHECK_EQ_INT(test_item(&t, S8(TEST_CE "/administracao-publica"))->open, 1);
    CHECK_EQ_INT(test_item(&t, nested)->open, 1);
    // Fechado, os filhos saem da tabela de linhas (e do teclado).
    test_click_row(&t, S8(TEST_CE "/administracao-publica"));
    test_frame(&t);
    CHECK(test_row(&t, nested) == nullptr);

    // Matéria com tudo concluído na primeira visita: nada abre.
    TestApp u;
    test_app_init(&u, 1600, 1000, 1.0f);
    Str8 leaves[16] = {0};
    u32 count = test_leaf_keys(u.app->materias[2].item, leaves, 0);
    CHECK(count == 12);
    Str8 error = {0};
    CHECK(db_set_done(u.db, u.arena, leaves, count, true, S8("2026-11-18"), &error));
    test_app_restart(&u);
    test_open_materia(&u, 2);
    CHECK_EQ_INT(test_item(&u, S8(TEST_CARGO "/raciocinio-logico/aritmetica/numeros-reais"))->open,
                 -1);
    test_app_free(&u);
    test_app_free(&t);
}

// ---- Teclado da árvore ------------------------------------------------------------------------

TEST(test_tree_keyboard)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_open_materia(&t, 0);
    App_Materia *lp = &t.app->materias[0];
    // A parada do Tab é o primeiro assunto; o foco do teclado entra nela.
    ui_focus_set(t.app->ui, t.app->rows[0].id, true);
    test_frame(&t);
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK(lp->focus == t.app->rows[1].item);
    CHECK(ui_focus_id(t.app->ui) == t.app->rows[1].id);
    test_key_frame(&t, KEY_END, 0); // Home e End são da árvore, não da rolagem
    CHECK_STR8(lp->focus->key, S8(TEST_LP "/redacao-oficial"));
    test_key_frame(&t, KEY_HOME, 0);
    // O assunto aberto na primeira visita é o primeiro: ← fecha, → abre, → de novo desce ao 1º
    // filho.
    Str8 group = S8(TEST_LP "/leitura-interpretacao");
    CHECK_STR8(lp->focus->key, group);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(test_item(&t, group)->open, 0);
    test_key_frame(&t, KEY_DOWN, 0); // fechado: o próximo é o assunto seguinte
    CHECK_STR8(lp->focus->key, S8(TEST_LP "/semantica"));
    test_key_frame(&t, KEY_UP, 0);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(test_item(&t, group)->open, 1);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_STR8(lp->focus->key, S8(TEST_LP "/leitura-interpretacao/compreensao-interpretacao"));
    // Espaço numa folha não marca (o estudado é do agente); ← sobe ao pai.
    test_key_frame(&t, KEY_SPACE, 0);
    CHECK(!lp->focus->done);
    CHECK(
        !test_item_in_db(&t, S8(TEST_LP "/leitura-interpretacao/compreensao-interpretacao")).done);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_STR8(lp->focus->key, group);
    // Enter num assunto abre e fecha; Shift+Espaço (era o "Marcar todos") é o Espaço: fecha, sem
    // marcar nada.
    Db_Item *group_item = test_item(&t, group);
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK_EQ_INT(group_item->open, 0);
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK_EQ_INT(group_item->open, 1);
    test_key_frame(&t, KEY_SPACE, MOD_SHIFT);
    CHECK_EQ_INT(group_item->open, 0);
    CHECK_EQ_INT(group_item->done_count, 0);
    // A linha lembrada continua a parada do Tab ao voltar à matéria.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_key_frame(&t, KEY_RIGHT, MOD_ALT);
    test_frame(&t);
    CHECK(lp->focus == test_item(&t, group));
    test_app_free(&t);
}

// ---- Banco do teste ----------------------------------------------------------------------

// O resultado de uma consulta ao banco do teste (primeira coluna da primeira linha, como texto).
static Str8 test_query(TestApp *t, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v2(t->db->conn, sql, -1, &stmt, nullptr);
    ASSERT(rc == SQLITE_OK);
    Str8 out = S8("(nenhuma linha)");
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = str8_copy(t->arena, str8_cstr((const char *) sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
    return out;
}

// ---- Preferências -------------------------------------------------------------------------------

// Retângulo (px, do último quadro) do n-ésimo nó focável na ordem do Tab.
static Rect test_focusable_rect(const TestApp *t, u32 index)
{
    const UI_State *ui = t->app->ui;
    ASSERT(index < ui->focus_order_count);
    const UI_CacheEntry *entry = ui_cache_find(ui, ui->focus_order[index]);
    ASSERT(entry != nullptr);
    return entry->rect;
}

static Str8 test_setting(TestApp *t, const char *key)
{
    Str8 value = {0};
    Str8 error = {0};
    if (!db_get_setting(t->db, t->arena, str8_cstr(key), &value, &error)) {
        return S8("(nenhum)");
    }
    return value;
}

// O botão do canto recolhe o menu no trilho e o do trilho o expande, com a largura animada; o
// Ctrl+B faz o mesmo e a escolha fica no banco para a próxima abertura.
TEST(test_menu_collapse)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_set_reduce_motion(t.app, false);
    test_frame(&t);
    CHECK(!t.app->layout.rail);
    f32 wide_column = t.app->layout.column;
    test_click(&t, test_dp(&t, 240.0f - 1.0f - 12.0f - 14.0f, 35.0f));
    CHECK(t.app->state.menu_collapsed);
    test_frame(&t); // a troca começa
    test_frame(&t);
    CHECK(t.app->layout.fold > 0.0f && t.app->layout.fold < 1.0f); // desliza
    test_settle(&t, 120);
    CHECK(t.app->layout.rail && !t.app->layout.compact);
    CHECK_NEAR(t.app->layout.menu, 64.0f, 1e-3f);
    CHECK_NEAR(t.app->layout.column, wide_column + 176.0f, 1e-3f);
    CHECK_STR8(test_setting(&t, "menu_recolhido"), S8("1"));
    test_click(&t, test_dp(&t, 32.0f, 28.0f)); // o » no lugar da marca
    CHECK(!t.app->state.menu_collapsed);
    test_settle(&t, 120);
    CHECK_NEAR(t.app->layout.menu, 240.0f, 1e-3f);
    test_key_frame(&t, KEY_B, MOD_CTRL);
    CHECK(t.app->state.menu_collapsed);
    test_settle(&t, 120);
    test_app_restart(&t);
    test_frame(&t);
    CHECK(t.app->state.menu_collapsed);
    CHECK_NEAR(t.app->layout.fold, 1.0f, 0.0f); // reaberto já recolhido, sem animar
    test_app_free(&t);
}

TEST(test_preferences)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_set_reduce_motion(t.app, false);
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    app_set_theme(t.app, APP_THEME_LIGHT); // controle direto: não grava
    test_frame(&t);
    CHECK_STR8(test_setting(&t, "tema"), S8("(nenhum)"));
    // Ordem do Tab: o botão de recolher o menu, 8 itens do menu, 3 temas, 5 escalas, o interruptor.
    test_click(&t, test_rect_center(test_focusable_rect(&t, 11)));
    test_frame(&t);
    CHECK_EQ_INT(t.app->state.theme, APP_THEME_DARK);
    CHECK_STR8(test_setting(&t, "tema"), S8("escuro"));
    test_click(&t, test_rect_center(test_focusable_rect(&t, 17)));
    test_frame(&t);
    CHECK(t.app->state.reduce_motion);
    CHECK_STR8(test_setting(&t, "reduzir_movimento"), S8("1"));
    test_key_frame(&t, KEY_EQUALS, MOD_CTRL);
    test_frame(&t);
    CHECK_STR8(test_setting(&t, "escala"), S8("110"));

    test_app_restart(&t);
    CHECK_EQ_INT(t.app->state.theme, APP_THEME_DARK);
    CHECK(t.app->state.reduce_motion);
    CHECK_NEAR(t.app->state.zoom, 1.1f, 1e-6f);
    // Valor estranho no banco (editado à mão) é ignorado.
    Str8 error = {0};
    CHECK(db_set_setting(t.db, t.arena, S8("escala"), S8("muito"), &error));
    CHECK(db_set_setting(t.db, t.arena, S8("tema"), S8("roxo"), &error));
    test_app_restart(&t);
    CHECK_EQ_INT(t.app->state.theme, APP_THEME_DARK - 2); // o padrão: sistema
    CHECK_NEAR(t.app->state.zoom, 1.0f, 0.0f);
    test_app_free(&t);
}

// ---- Sem banco, sem edital, erro do banco -----------------------------------------------------

TEST(test_without_database)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 800, 1.0f, false);
    CHECK(!t.app->has_cargo);
    for (u32 screen = 0; screen < APP_SCREEN_COUNT; screen++) {
        app_set_screen(t.app, (App_Screen) screen);
        test_frame(&t);
    }
    // Cronograma sem banco: o motivo, sem faixa nem plano (e as teclas dele não fazem nada).
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    test_key_frame(&t, KEY_RIGHT, MOD_CTRL);
    test_key_frame(&t, KEY_DIGIT_2, MOD_CTRL);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_EDITAL);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_key_frame(&t, KEY_RIGHT, MOD_ALT);
    test_key_frame(&t, KEY_Z, MOD_CTRL);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_EDITAL);
    test_app_free(&t);

    // Com o motivo da falha: o app guarda e mostra.
    App *app = app_create(&(App_Config) {.db_error = S8("o arquivo é de outro programa")});
    ASSERT(app != nullptr);
    CHECK_STR8(app->db_error, S8("o arquivo é de outro programa"));
    CHECK(!app_open_materia(app, S8(TEST_LP)));
    app_destroy(app);

    // Banco sem edital importado: nenhum erro, só o estado vazio.
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Db *db = db_open(arena, S8(":memory:"), &error);
    ASSERT(db != nullptr);
    app = app_create(&(App_Config) {.db = db});
    ASSERT(app != nullptr);
    CHECK(!app->has_cargo && app->db_error.len == 0);
    app_destroy(app);
    db_close(db);

    // A leitura do edital falha (um agente apagou o cargo ativo com o app fechado): o app abre
    // com o motivo, que mora na arena do edital até ser copiado.
    fprintf(stderr, "  (o erro do edital a seguir é esperado)\n");
    db = test_db_create(arena);
    CHECK(sqlite3_exec(db->conn,
                       "CREATE TEMP TABLE antes AS SELECT valor FROM configuracao WHERE chave = "
                       "'cargo_ativo'; UPDATE configuracao SET valor = 'nada/x' WHERE chave = "
                       "'cargo_ativo'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    app = app_create(&(App_Config) {.db = db});
    ASSERT(app != nullptr);
    // A falha é do edital, não do banco: as telas oferecem reler.
    CHECK(!app->has_cargo && app->db_error.len == 0 && app->cargo_error.len > 0);
    CHECK(str8_find(app->cargo_error, S8("nada/x"), 0) < app->cargo_error.len);
    // Consertado por fora, a releitura instala o edital e a falha some.
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE configuracao SET valor = (SELECT valor FROM antes) WHERE chave = "
                       "'cargo_ativo'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    app_cargo_reload(app);
    CHECK(app->has_cargo && app->cargo_error.len == 0);
    app_destroy(app);
    db_close(db);
    arena_destroy(arena);
}

// A leitura do desempenho do Edital que falha guarda a última boa (os números ficam) e diz, com
// "Tentar de novo"; quando volta a ler, a nota some (as colunas zeravam, como se não houvesse
// estudo).
static const UI_AccessNode *test_semantic_find(TestApp *t, UI_Role role, const char *name);

// A causa de uma falha no estado: sem o "erro ao …:" (o título já diz), sem o SQLite, com o ponto e
// o que fazer quando a causa passa sozinha.
TEST(test_failure_reason)
{
    Arena *arena = arena_create(0);
    CHECK_STR8(app_failure_reason(arena,
                                  S8("erro ao ler as notas: o banco está em uso por outro programa "
                                     "(SQLite 5)"),
                                  true),
               S8("O banco está em uso por outro programa. Tente de novo em instantes."));
    CHECK_STR8(app_failure_reason(arena, S8("erro ao ler as notas: o disco está cheio"), false),
               S8("O disco está cheio."));
    CHECK_STR8(app_failure_reason(arena, S8("o edital nada/x não existe."), true),
               S8("O edital nada/x não existe."));
    CHECK_STR8(app_failure_reason(arena, S8("erro ao ler: "), true), S8("Erro ao ler."));
    arena_destroy(arena);
}

TEST(test_edital_study_failure)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.semantics = true;
    test_open_materia(&t, 0);
    test_frame(&t);
    CHECK(t.app->study_good && !t.app->study_failed);
    u32 count = t.app->study.count;
    fprintf(stderr, "  (o erro do desempenho a seguir é esperado)\n");
    // Uma visão temporária com o mesmo nome esconde a do banco e a consulta falha.
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW v_questao_item AS SELECT 1 AS nada", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    t.app->study_stale = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->study_failed && t.app->study_good && t.app->study.count == count);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Tentar de novo") != nullptr);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.v_questao_item", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    t.app->study_stale = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(!t.app->study_failed && t.app->study_good && t.app->study.count == count);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Tentar de novo") == nullptr);
    test_app_free(&t);
}

TEST(test_database_errors)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_open_materia(&t, 0);
    // Um agente reimporta o edital com o assunto renomeado enquanto o app está aberto: abrir a
    // chave antiga falha ao gravar (a tela abre mesmo assim: é só a lembrança) e o aviso aparece.
    fprintf(stderr, "  (os dois avisos a seguir são esperados)\n");
    Str8 json = str8_copy(t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)));
    Str8 old_key = S8("\"chave\": \"morfologia\"");
    u64 at = str8_find(json, old_key, 0);
    ASSERT(at < json.len);
    Str8 renamed = str8_fmt(t.arena, "%.*s\"chave\": \"morfologia-nova\"%.*s", (int) at,
                            (const char *) json.data, (int) (json.len - at - old_key.len),
                            (const char *) json.data + at + old_key.len);
    Str8 error = {0};
    CHECK(db_import_edital(t.db, t.arena, renamed, nullptr, &error));
    Str8 key = S8(TEST_LP "/morfologia");
    test_click_row(&t, key);
    CHECK(str8_starts_with(t.app->notice, S8("Erro ao gravar o grupo aberto")));
    // A chave sai inteira: cortada, apontaria para outra.
    CHECK(str8_ends_with(t.app->notice, S8(TEST_LP "/morfologia\")")));
    CHECK(app_materia_open(t.app, 0));
    u64 until = t.app->notice_until_us;
    test_frame(&t);
    CHECK(t.output.wake_at_us != 0 && t.output.wake_at_us <= until);
    t.time_us = until;
    test_frame(&t);
    CHECK(t.app->notice.len == 0);

    // Falha do próprio SQLite (banco só de leitura): o aviso é a frase em português, com
    // maiúscula, sem o diagnóstico em inglês do fim (esse vai só para o log).
    fprintf(stderr, "  (o aviso do banco a seguir é esperado)\n");
    CHECK(sqlite3_exec(t.db->conn, "PRAGMA query_only = 1", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    test_frame(&t);
    test_click_row(&t, S8(TEST_LP "/sintaxe"));
    CHECK(str8_starts_with(t.app->notice, S8("Erro ")));
    CHECK(t.app->notice.len > 0 && str8_find(t.app->notice, S8("SQLite"), 0) == t.app->notice.len);
    CHECK(sqlite3_exec(t.db->conn, "PRAGMA query_only = 0", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    test_app_free(&t);
}

// Banco em arquivo na pasta temporária ("<pasta>/concurseiro-test-app-<pid>-<nome>.db"), apagado
// antes, para abrir duas conexões nele (o app e "outro processo").
static Str8 test_temp_db(Arena *arena, const char *name)
{
    const char *dir = nullptr;
    const char *names[] = {"TMPDIR", "TEMP", "TMP"};
    for (u32 i = 0; i < ARRAY_COUNT(names) && (dir == nullptr || dir[0] == '\0'); i++) {
        dir = getenv(names[i]);
    }
    Str8 path = str8_fmt(arena, "%s/concurseiro-test-app-%d-%s.db",
                         dir != nullptr && dir[0] != '\0' ? dir : "/tmp", (int) getpid(), name);
    const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        (void) remove(str8_to_cstr(arena, str8_fmt(arena, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    return path;
}

// Outro processo (um agente) grava no banco com o app aberto. Uma preferência não relê o edital nem
// avisa nada; uma reimportação do edital (com um assunto renomeado) relê a árvore no lugar: a
// matéria continua aberta e no modo de edição, o assunto novo aparece, o velho sai, e marcar nele
// grava. O vigia acorda o app (db_changed): nenhuma troca de tela nem foco é preciso.
TEST(test_changed_elsewhere)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    Str8 path = test_temp_db(t.arena, "outro");
    Str8 error = {0};
    t.db = db_open(t.arena, path, &error);
    Db *other =
        db_open_with(t.arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(t.db != nullptr && other != nullptr);
    Str8 json = str8(TEST_EDITAL, sizeof(TEST_EDITAL));
    CHECK(db_import_edital(t.db, t.arena, json, nullptr, &error));
    test_app_restart(&t);
    test_open_materia(&t, 0);
    App_Materia *before = t.app->materias;

    CHECK(db_set_setting(other, t.arena, S8("tema"), S8("escuro"), &error));
    t.db_changed = true;
    test_frame(&t);
    CHECK(t.app->materias == before && t.app->notice.len == 0); // nada relido

    Str8 old_key = S8("\"chave\": \"tipologia-textual\"");
    u64 at = str8_find(json, old_key, 0);
    ASSERT(at < json.len);
    Str8 renamed = str8_fmt(t.arena, "%.*s\"chave\": \"tipologia-textual-nova\"%.*s", (int) at,
                            (const char *) json.data, (int) (json.len - at - old_key.len),
                            (const char *) json.data + at + old_key.len);
    CHECK(db_import_edital(other, t.arena, renamed, nullptr, &error));
    t.db_changed = true;
    test_frame(&t);
    test_frame(&t); // as linhas da árvore nova entram na tabela
    CHECK(t.app->materias != before);
    CHECK(app_materia_open(t.app, 0));
    CHECK(t.app->notice.len == 0);
    Str8 key = S8(TEST_LP "/leitura-interpretacao/tipologia-textual-nova");
    CHECK(test_item_in(t.app->cargo.materias, t.app->cargo.materia_count,
                       S8(TEST_LP "/leitura-interpretacao/tipologia-textual")) == nullptr);
    ASSERT(test_item_in(t.app->cargo.materias, t.app->cargo.materia_count, key) != nullptr);
    CHECK(test_row(&t, key) != nullptr);
    // O agente marca uma parte do tópico novo (o estudo em partes): o app aberto relê no lugar.
    CHECK(db_set_topic_study(other, t.arena, key, 0, 1, 2, true, S8("2026-11-18"), &error));
    t.db_changed = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(app_materia_open(t.app, 0));
    CHECK_EQ_INT(test_item(&t, key)->parts_done, 1);
    CHECK_EQ_INT(test_item(&t, key)->parts_total, 2);
    CHECK(!test_item(&t, key)->done);
    db_close(other);
    app_destroy(t.app);
    db_close(t.db);
    (void) test_temp_db(t.arena, "outro"); // apaga os arquivos, já fechados
    arena_destroy(t.arena);
}

// O primeiro uso, com o app aberto do começo ao fim (o caminho que um testador seguiu): banco novo,
// sem edital e sem agente; o agente se registra por fora, o dono envia o edital em Configurações
// (o pedido da análise abre pronto no assistente) e o agente importa o edital e o plano. Cada
// gravação de fora aparece sem fechar o app: o registro desbloqueia o chat, o edital entra no
// lugar (o Edital deixa o "Nenhum edital em estudo") e o Cronograma relê o plano.
TEST(test_changed_elsewhere_first_use)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    Str8 path = test_temp_db(t.arena, "primeiro-uso");
    Str8 error = {0};
    t.db = db_open(t.arena, path, &error);
    Db *other =
        db_open_with(t.arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(t.db != nullptr && other != nullptr);
    test_app_restart(&t);
    t.app->tour.active = false; // o tutorial da primeira abertura não é o assunto aqui
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    test_frame(&t);
    CHECK(!t.app->has_cargo);
    CHECK(!t.app->assistant.agent.present);

    Db_AgentNew agent = {.kind = DB_AGENT_CLAUDE,
                         .command = S8("/usr/bin/claude"),
                         .version = S8("2.1.325"),
                         .models = S8("opus,sonnet")};
    CHECK(db_agent_register(other, t.arena, &agent, S8("2026-11-18 09:31:00"), &error));
    t.db_changed = true;
    test_frame(&t);
    t.db_changed = false;
    test_frame(&t);
    CHECK(t.app->assistant.agent.present);

    // O dono envia o edital: o pedido grava e a análise abre pronta no assistente, com o número.
    Str8 dir = path;
    while (dir.len > 0 && dir.data[dir.len - 1] != '/') {
        dir.len--;
    }
    Str8 pdf =
        str8_fmt(t.arena, "%.*sedital-primeiro-uso.pdf", (int) dir.len, (const char *) dir.data);
    CHECK(file_write_atomic(t.arena, pdf, S8("%PDF-1.7 edital"), &error));
    App_Configuracoes *c = &t.app->configuracoes;
    c->popup.modal.open = true;
    c->submit_values = (App_ConfigRequest) {.kind = APP_CONFIG_POS,
                                            .pdf_path = pdf,
                                            .cargo = S8("Analista"),
                                            .start = app_date_days(TEST_DATE),
                                            .days = 0x1F,
                                            .time_auto = true};
    c->submit = true;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(c->request_count, 1);
    CHECK(t.app->assistant.open && t.app->assistant.suggestion.active);
    CHECK(test_contains(t.app->assistant.suggestion.prompt,
                        str8_fmt(t.arena, "pedido de edital %lld", (long long) c->requests[0].id)));
    CHECK(test_contains(t.app->assistant.suggestion.prompt, S8("conferir")));
    app_assistant_set_open(t.app, false);

    Str8 json = str8(TEST_EDITAL, sizeof(TEST_EDITAL));
    CHECK(db_import_edital(other, t.arena, json, nullptr, &error));
    t.db_changed = true;
    test_frame(&t);
    t.db_changed = false;
    test_frame(&t);
    CHECK(t.app->has_cargo);
    CHECK(t.app->cargo.materia_count > 0);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->has_cargo && t.app->cargo_error.len == 0);

    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    test_frame(&t);
    CHECK(app_crono_day(t.app, app_date_days(TEST_DATE)) == nullptr ||
          app_crono_day(t.app, app_date_days(TEST_DATE))->block_count == 0);
    Str8 plan = S8("{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":"
                   "\"primeiro\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-18 09:00:00\"},"
                   "\"dias\":[{\"data\":\"2026-11-18\",\"blocos\":[{\"chave\":\"b1\",\"tipo\":"
                   "\"teoria\",\"titulo\":\"Primeiro bloco\",\"minutos\":30}]}]}");
    CHECK(db_import_cronograma(other, t.arena, plan, S8("2026-11-18 09:40:00"), nullptr, &error));
    t.db_changed = true;
    test_frame(&t);
    t.db_changed = false;
    test_frame(&t);
    const Db_CronoDay *day = app_crono_day(t.app, app_date_days(TEST_DATE));
    CHECK(day != nullptr && day->block_count == 1);
    db_close(other);
    app_destroy(t.app);
    db_close(t.db);
    (void) test_temp_db(t.arena, "primeiro-uso");
    (void) file_delete(t.arena, pdf, &error);
    arena_destroy(t.arena);
}

// O aviso barato do banco (PRAGMA data_version) perdido: a gravação de um agente aparece mesmo
// assim, pela conferência funda (o edital em estudo e o diário) na conferência seguinte.
TEST(test_changed_elsewhere_missed_signal)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    Str8 path = test_temp_db(t.arena, "aviso-perdido");
    Str8 error = {0};
    t.db = db_open(t.arena, path, &error);
    Db *other =
        db_open_with(t.arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(t.db != nullptr && other != nullptr);
    test_app_restart(&t);
    t.app->tour.active = false;
    test_frame(&t);
    CHECK(!t.app->has_cargo);
    CHECK(
        db_import_edital(other, t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error));
    (void) db_changed_elsewhere(t.db); // o aviso some antes de o app conferir
    t.time_us += APP_POLL_PERIOD_US;   // a conferência funda já pode rodar de novo
    t.db_changed = true;               // o vigia acorda o app, mas o PRAGMA não acusa nada
    test_frame(&t);
    t.db_changed = false;
    test_frame(&t);
    CHECK(t.app->has_cargo);
    db_close(other);
    app_destroy(t.app);
    db_close(t.db);
    (void) test_temp_db(t.arena, "aviso-perdido");
    arena_destroy(t.arena);
}

// O menu de um tópico no Edital: o clique esquerdo não o abre (só dá o foco à linha); o direito
// abre, no tema da tela (o fundo das listas suspensas, não o escuro das dicas, em que o texto do
// tema claro sumia).
TEST(test_edital_topic_menu)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    Str8 key = S8(TEST_LP "/leitura-interpretacao/tipologia-textual");
    Str8 json = str8_fmt(
        t.arena,
        "{\"formato\":\"concurseiro-materiais\",\"versao\":1,\"lote\":{\"chave\":\"m\","
        "\"autor\":\"claude\",\"escrito_em\":\"2026-11-18 09:00:00\"},\"materiais\":[{\"chave\":"
        "\"m1\",\"item\":\"%.*s\",\"tipo\":\"outro\",\"titulo\":\"Tipologia\",\"link\":"
        "\"https://exemplo.com.br/tipologia\"}]}",
        (int) key.len, (const char *) key.data);
    Str8 error = {0};
    CHECK(db_import_materiais(t.db, t.arena, json, S8("2026-11-18 09:10:00"), nullptr, &error));
    test_app_restart(&t);
    test_open_materia(&t, 0);
    const App_TreeRow *row = test_row(&t, key);
    ASSERT(row != nullptr);
    V2 at = test_rect_center(ui_rect(t.app->ui, row->id));
    test_click(&t, at);
    test_frame(&t);
    CHECK(!t.app->menu.open);
    test_button(&t, at, MOUSE_BUTTON_RIGHT);
    test_frame(&t);
    CHECK(t.app->menu.open);
    test_app_free(&t);
}

// ---- Movimento ------------------------------------------------------------------------------

// As mesmas ações com movimento e com "Reduzir movimento": depois que as animações assentam,
// os pixels são os mesmos (toda animação termina exatamente no alvo).
TEST(test_animations_settle)
{
    TestApp a;
    TestApp b;
    test_app_init(&a, 1280, 800, 1.0f);
    test_app_init(&b, 1280, 800, 1.0f);
    app_set_reduce_motion(a.app, false);
    TestApp *apps[2] = {&a, &b};
    u32 longest = 0;
    for (u32 i = 0; i < 2; i++) {
        TestApp *t = apps[i];
        app_set_screen(t->app, APP_SCREEN_EDITAL);
        test_frame(t);
        u32 frames[5] = {0};
        test_click_id(t, t->app->card_ids[0]);
        frames[0] = test_settle(t, 200);
        test_click_row(t, S8(TEST_LP "/semantica"));
        frames[1] = test_settle(t, 200);
        test_click_row(t, S8(TEST_LP "/morfologia"));
        frames[2] = test_settle(t, 200);
        test_click_row(t, S8(TEST_LP "/leitura-interpretacao"));
        frames[3] = test_settle(t, 200);
        test_key_frame(t, KEY_ESCAPE, 0); // a lista volta, com a matéria fechando
        frames[4] = test_settle(t, 200);
        test_frame(t);
        for (u32 k = 0; k < ARRAY_COUNT(frames); k++) {
            longest = MAX(longest, frames[k]);
        }
    }
    CHECK(longest > 5 && longest < 40); // animou, e assentou em menos de 0,7 s
    u64 bytes = (u64) a.target.width * (u64) a.target.height * sizeof(u32);
    CHECK(memcmp(a.target.pixels, b.target.pixels, bytes) == 0);
    test_app_free(&a);
    test_app_free(&b);
}

// Ctrl segurado sozinho por 400 ms mostra os atalhos de todos os itens do menu.
TEST(test_ctrl_hold)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    Color menu = app_alpha(t.app->theme->sidebar, APP_GLASS_SIDEBAR);
    const Color *sidebar = &menu;
    RectI notas_shortcut = test_dp_rect(&t, 160, 186, 226, 206); // item "Notas": y 176..216
    CHECK(!test_region_has_ink_on(&t, notas_shortcut, sidebar));
    t.input.mods = MOD_CTRL;
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_CTRL, .mods = MOD_CTRL});
    u64 now = t.time_us;
    test_frame(&t);
    CHECK_EQ_INT(t.output.wake_at_us, now + 400000u);
    CHECK(!test_region_has_ink_on(&t, notas_shortcut, sidebar));
    t.time_us = now + 400000u;
    test_frame(&t);
    CHECK(test_region_has_ink_on(&t, notas_shortcut, sidebar));
    t.input.mods = 0;
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = KEY_CTRL});
    test_frame(&t);
    test_frame(&t);
    CHECK(!test_region_has_ink_on(&t, notas_shortcut, sidebar));
    // Ctrl + outra tecla não mostra nada.
    t.input.mods = MOD_CTRL;
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_CTRL, .mods = MOD_CTRL});
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_A, .mods = MOD_CTRL});
    test_frame(&t);
    CHECK_EQ_INT(t.app->ctrl_since_us, 0);
    test_app_free(&t);
}

// Ritmo de quadros (app.h): parado não pede nada; uma rolagem pede quadros até assentar e
// depois só o despertar do polegar, 800 ms depois; nesse instante ele volta ao repouso e tudo
// para. Com "Reduzir movimento" nada anima, mas o despertar continua (é espera, não movimento).
TEST(test_frame_rhythm)
{
    TestApp t;
    test_app_init(&t, 1280, 520, 1.0f);
    app_set_zoom(t.app, 2.0f); // Configurações não cabe: o conteúdo rola
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    app_set_reduce_motion(t.app, false);
    // O mouse fica sobre o conteúdo, fora de qualquer controle: rolar não muda o hover.
    test_mouse_move(&t, (V2) {1236, 260});
    test_frame(&t);
    test_frame(&t);
    CHECK(test_idle(&t));

    // Um passo da roda: 160 ms de rolagem, a 60 quadros por segundo.
    test_push(&t, (InputEvent) {
                      .kind = INPUT_EVENT_MOUSE_WHEEL, .position = {1236, 260}, .wheel = {0, -1}});
    test_frame(&t);
    CHECK(t.output.animating);
    u32 frames = 1 + test_settle(&t, 60);
    CHECK(frames >= 10 && frames <= 12);
    u64 last = t.time_us - TEST_FRAME_US; // instante do último quadro
    CHECK(!t.output.animating);
    CHECK(t.output.wake_at_us > last && t.output.wake_at_us <= last + 800000u);

    // Acordado no instante pedido: o polegar volta ao repouso e depois tudo para.
    t.time_us = t.output.wake_at_us;
    test_frame(&t);
    CHECK(t.output.animating);
    frames = 1 + test_settle(&t, 60);
    CHECK(frames >= 9 && frames <= 11);
    CHECK(test_idle(&t));

    // Reduzir movimento: a rolagem vale no próprio quadro; só o despertar do polegar fica.
    app_set_reduce_motion(t.app, true);
    test_push(&t, (InputEvent) {
                      .kind = INPUT_EVENT_MOUSE_WHEEL, .position = {1236, 260}, .wheel = {0, 1}});
    u64 now = t.time_us;
    test_frame(&t);
    CHECK(!t.output.animating && t.output.wake_at_us == now + 800000u);
    t.time_us = now + 800000u;
    test_frame(&t);
    CHECK(test_idle(&t));

    // Relógio que volta (não deveria, mas é dado de fora) vale o último instante.
    t.time_us = TEST_START_US;
    test_frame(&t);
    CHECK(test_idle(&t));
    test_app_free(&t);
}

// ---- Cronograma ------------------------------------------------------------------------------

static const u8 TEST_SEMANA[] = {
#embed "dados/semana-2026-11-16.json"
};
static const u8 TEST_REPLANO[] = {
#embed "dados/replanejamento-2026-11-19.json"
};

// Quinta, 19/11/2026, às 20:42: o "agora" das telas do Cronograma.
static const App_DateTime TEST_THURSDAY = {
    .year = 2026, .month = 11, .day = 19, .weekday = 4, .hour = 20, .minute = 42};

static i64 test_day(i32 year, i32 month, i32 day)
{
    return app_date_days((App_DateTime) {
        .year = year, .month = month, .day = day, .weekday = app_date_weekday(year, month, day)});
}

// O app no Cronograma com a semana de teste importada "em 15/11" e o relógio em quinta às 20:42.
static void test_crono_init(TestApp *t, i32 width, i32 height)
{
    test_app_init(t, width, height, 1.0f);
    Str8 error = {0};
    bool ok = db_import_cronograma(t->db, t->arena, str8(TEST_SEMANA, sizeof(TEST_SEMANA)),
                                   S8("2026-11-15 20:41:00"), nullptr, &error);
    ASSERT(ok);
    t->local = TEST_THURSDAY;
    test_frame(t);
}

// O bloco `key` do dia escolhido, na memória do app.
static Db_CronoBlock *test_block(TestApp *t, const char *key)
{
    Db_CronoDay *day = app_crono_day(t->app, t->app->crono_day);
    ASSERT(day != nullptr);
    for (u32 i = 0; i < day->block_count; i++) {
        if (str8_equal(day->blocks[i].key, str8_cstr(key))) {
            return &day->blocks[i];
        }
    }
    ASSERT(false);
    return nullptr;
}

static u32 test_block_index(TestApp *t, const char *key)
{
    return (u32) (test_block(t, key) - app_crono_day(t->app, t->app->crono_day)->blocks);
}

// A linha do plano (tabela do último quadro): o cabeçalho de um bloco ou um tópico dele; 0 se não
// há.
static UI_Id test_crono_row(TestApp *t, App_CronoRowKind kind, const char *block, u32 index)
{
    u32 b = test_block_index(t, block);
    for (u32 i = 0; i < t->app->crono_row_count; i++) {
        const App_CronoRow *row = &t->app->crono_rows[i];
        if (row->kind == kind && row->block == b &&
            (kind == APP_CRONO_ROW_HEAD || row->index == index)) {
            return row->id;
        }
    }
    return 0;
}

// Leva o foco (visível) a uma linha do plano, como as setas fazem.
static void test_crono_focus(TestApp *t, App_CronoRowKind kind, const char *block, u32 index)
{
    UI_Id id = test_crono_row(t, kind, block, index);
    ASSERT(id != 0);
    ui_focus_set(t->app->ui, id, true);
    test_frame(t);
}

#define TEST_DONE_SQL(date, block) \
    "SELECT concluido_em FROM crono_bloco_feito WHERE data = '" date "' AND bloco = '" block "'"
// Dias: Ctrl+←/→ com qualquer foco, Esc volta a hoje, a faixa pelo teclado e pelo mouse; o dia
// escolhido nunca muda sozinho e não entra no histórico de voltar e avançar.
TEST(test_crono_days)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    i64 thursday = test_day(2026, 11, 19);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_CRONOGRAMA);
    CHECK_EQ_INT(t.app->today, thursday);
    CHECK_EQ_INT(t.app->crono_day, thursday);
    CHECK(t.app->crono.has_plan);
    test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    CHECK_EQ_INT(t.app->crono_day, thursday - 1);
    test_key_frame(&t, KEY_LEFT, MOD_ALT); // não é histórico: nada muda
    CHECK_EQ_INT(t.app->crono_day, thursday - 1);
    test_key_frame(&t, KEY_RIGHT, MOD_CTRL);
    test_key_frame(&t, KEY_RIGHT, MOD_CTRL);
    CHECK_EQ_INT(t.app->crono_day, thursday + 1);
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(t.app->crono_day, thursday);
    test_key_frame(&t, KEY_ESCAPE, 0); // em hoje, Esc só tira o foco
    CHECK_EQ_INT(t.app->crono_day, thursday);
    CHECK_EQ_INT(t.app->state.screen, APP_SCREEN_CRONOGRAMA);

    // A faixa: uma parada de Tab; ←/→ trocam o dia, Home/End vão a segunda e domingo, PgUp/PgDn
    // andam uma semana (a semana nova é lida do banco).
    ui_focus_set(t.app->ui, t.app->crono_strip_id, true);
    test_frame(&t);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(t.app->crono_day, thursday + 1);
    test_key_frame(&t, KEY_HOME, 0);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 16));
    test_key_frame(&t, KEY_END, 0);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 22));
    test_key_frame(&t, KEY_PAGE_DOWN, 0);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 29));
    CHECK_EQ_INT(t.app->crono_week, test_day(2026, 11, 23));
    CHECK(!app_crono_day(t.app, t.app->crono_day)->planned);
    test_key_frame(&t, KEY_PAGE_UP, 0);
    CHECK_EQ_INT(t.app->crono_week, test_day(2026, 11, 16));
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 21));

    // Mouse: a seta da esquerda anda uma semana; um dia da faixa escolhe o dia; "Voltar a hoje".
    // A faixa começa 24 dp depois do cabeçalho; as células, de x + 52 a x + coluna − 52.
    f32 column_x = test_column_x(&t);
    f32 strip_y = APP_PAGE_TOP + CRONO_HEADER_H + 24.0f + CRONO_STRIP_HEIGHT * 0.5f;
    test_click(&t, test_dp(&t, column_x + 28.0f, strip_y));
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 14));
    test_frame(&t); // o clique pede o quadro seguinte, que já mostra a semana nova
    f32 cell = (t.app->layout.column - 104.0f) / 7.0f;
    test_click(&t,
               test_dp(&t, column_x + 52.0f + cell * 2.5f, strip_y)); // quarta da semana de 9/11
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 11));
    // "Voltar a hoje" termina 40 dp antes do progresso do dia (à direita), no meio do cabeçalho.
    f32 progress = MIN(CRONO_PROGRESS_W, t.app->layout.column * 0.34f);
    test_click(&t, test_dp(&t, column_x + t.app->layout.column - progress - 40.0f - 10.0f,
                           APP_PAGE_TOP + CRONO_HEADER_H * 0.5f));
    CHECK_EQ_INT(t.app->crono_day, thursday);

    // A virada do dia (a meia-noite, o padrão) muda o "hoje" e a contagem, sem polling (o app
    // acorda na hora), mas não o dia escolhido.
    t.local = (App_DateTime) {2026, 11, 19, 4, 23, 59, 59};
    u64 now = t.time_us;
    test_frame(&t);
    CHECK_EQ_INT(t.app->today, thursday);
    CHECK_EQ_INT(t.output.wake_at_us, now + 1000000u);
    t.local = (App_DateTime) {2026, 11, 20, 5, 0, 0, 0};
    test_frame(&t);
    CHECK_EQ_INT(t.app->today, thursday + 1);
    CHECK_EQ_INT(t.app->crono_day, thursday);
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(t.app->crono_day, thursday + 1);
    // Parado, o Cronograma não pede quadros: só o despertar da próxima virada.
    test_settle(&t, 100);
    test_frame(&t);
    CHECK(test_idle(&t));
    test_app_free(&t);
}

// "No edital" pelo teclado abre o tópico no Edital; Esc volta ao Cronograma no mesmo dia, com o
// foco (visível) na linha que abriu, e as setas seguem dela.
TEST(test_crono_edital_back)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    // Os blocos começam recolhidos: abrir um mostra os tópicos dele.
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "ce-contratacao-direta", 0));
    test_frame(&t);
    UI_Id topic = 0;
    for (u32 i = 0; i < t.app->crono_row_count && topic == 0; i++) {
        if (t.app->crono_rows[i].kind == APP_CRONO_ROW_TOPIC) {
            topic = t.app->crono_rows[i].id;
        }
    }
    ASSERT(topic != 0);
    i64 day = t.app->crono_day;
    ui_focus_set(t.app->ui, topic, true);
    test_frame(&t);
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t);
    CHECK(t.app->state.screen == APP_SCREEN_EDITAL && t.app->state.from_crono);
    test_settle(&t, 60);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(t.app->state.screen == APP_SCREEN_CRONOGRAMA && t.app->crono_day == day);
    CHECK(ui_focus_id(t.app->ui) == topic && ui_signal(t.app->ui, topic).focus_visible);
    test_settle(&t, 60);
    test_key_frame(&t, KEY_UP, 0);
    CHECK(ui_focus_id(t.app->ui) != topic && ui_focus_id(t.app->ui) != 0);
    test_app_free(&t);
}

// O que cada dia aceita: hoje e o atrasado gravam; o futuro e o decidido pelo agente são só leitura
// (nem clique, nem tecla gravam nada).
TEST(test_crono_modes)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    // Futuro (sexta): as linhas do teclado são só cabeçalhos e "No edital".
    test_key_frame(&t, KEY_RIGHT, MOD_CTRL);
    for (u32 i = 0; i < t.app->crono_row_count; i++) {
        App_CronoRowKind kind = t.app->crono_rows[i].kind;
        CHECK(kind == APP_CRONO_ROW_HEAD || kind == APP_CRONO_ROW_TOPIC);
    }
    test_crono_focus(&t, APP_CRONO_ROW_HEAD, "ce-contratos", 0);
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM crono_bloco_feito"), S8("0"));

    // Passado sem decisão (quarta): atrasado. O Ctrl+Enter não conclui (a conclusão é automática).
    test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    CHECK_EQ_INT(crono_mode(t.app, t.app->crono_day, test_block(&t, "ce-lc-90")), CRONO_MODE_LATE);
    test_crono_focus(&t, APP_CRONO_ROW_HEAD, "ce-lc-90", 0);
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    CHECK_STR8(test_query(&t, TEST_DONE_SQL("2026-11-18", "ce-lc-90")), S8("(nenhuma linha)"));
    CHECK_EQ_INT(crono_mode(t.app, t.app->crono_day, test_block(&t, "ce-lc-90")), CRONO_MODE_LATE);

    // O agente replaneja (outra conexão): os blocos retomados noutro dia, sem estudo neles, saem
    // do dia que passou (o registro fica no banco), e o resto do dia continua.
    Str8 error = {0};
    CHECK(db_import_cronograma(t.db, t.arena, str8(TEST_REPLANO, sizeof(TEST_REPLANO)),
                               S8("2026-11-19 22:15:00"), nullptr, &error));
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA,
              -1); // a mesma conexão: o diário não acusa (o teste usa uma só)
    test_frame(&t);
    Db_CronoBlock *moved = test_block(&t, "ce-lc-90");
    CHECK_STR8(moved->moved_to, S8("2026-11-20"));
    CHECK(moved->superseded && !crono_block_shown(moved));
    CHECK_EQ_INT(crono_mode(t.app, t.app->crono_day, moved), CRONO_MODE_DECIDED);
    CHECK_EQ_INT(test_crono_row(&t, APP_CRONO_ROW_HEAD, "ce-lc-90", 0), 0);
    CHECK_EQ_INT(test_crono_row(&t, APP_CRONO_ROW_HEAD, "rl-regra-de-tres", 0), 0);
    CHECK(test_crono_row(&t, APP_CRONO_ROW_HEAD, "lp-regencia", 0) != 0);
    const Db_CronoDay *day = app_crono_day(t.app, t.app->crono_day);
    CHECK(!crono_day_replanned(day));
    CHECK_EQ_INT(crono_day_counts(t.app, day).blocks, 1);
    test_app_free(&t);
}

// O recomeço: o agente descarta tudo de segunda (já passou). A segunda vira o dia sem plano, sem
// nada do plano antigo (nem blocos, nem andamento, nem a contagem na faixa), e o "Próximo plano"
// pula ela, de dentro da semana e de fora dela (db_load_crono).
static const char TEST_DESCARTE_SEGUNDA[] =
    "{\"formato\": \"concurseiro-cronograma\", \"versao\": 1, "
    "\"plano\": {\"chave\": \"recomeco\", \"autor\": \"claude\", "
    "\"escrito_em\": \"2026-11-19 22:29:00\"}, "
    "\"dias\": [{\"data\": \"2026-11-23\", \"apagar\": true}], "
    "\"descartar\": ["
    "{\"data\": \"2026-11-16\", \"bloco\": \"ce-licitacao\", "
    "\"motivo\": \"A licitação volta inteira na semana que vem.\"}, "
    "{\"data\": \"2026-11-16\", \"bloco\": \"lp-concordancia\", "
    "\"motivo\": \"A concordância volta com a nominal.\"}, "
    "{\"data\": \"2026-11-16\", \"bloco\": \"rl-porcentagem\", "
    "\"motivo\": \"Porcentagem volta na revisão.\"}]}";

// Hoje (quinta), o agente descarta Atualidades.
static const char TEST_DESCARTE_QUINTA[] =
    "{\"formato\": \"concurseiro-cronograma\", \"versao\": 1, "
    "\"plano\": {\"chave\": \"recomeco\", \"autor\": \"claude\", "
    "\"escrito_em\": \"2026-11-19 22:39:00\"}, "
    "\"dias\": [{\"data\": \"2026-11-23\", \"apagar\": true}], "
    "\"descartar\": [{\"data\": \"2026-11-19\", \"bloco\": \"cg-atualidades\", "
    "\"motivo\": \"Atualidades volta na revisão de Gerais.\"}]}";

// Algum nó do último quadro tem `needle` no nome ou no valor (o texto de um documento, como a nota
// do dia: UI_ROLE_DOCUMENT); a árvore semântica, com t.semantics.
static bool test_semantic_contains(TestApp *t, const char *needle)
{
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(t->app->ui, &nodes);
    Str8 part = str8_cstr(needle);
    for (u32 i = 0; i < count; i++) {
        if (str8_find(nodes[i].name, part, 0) < nodes[i].name.len ||
            str8_find(nodes[i].value, part, 0) < nodes[i].value.len) {
            return true;
        }
    }
    return false;
}

TEST(test_crono_superseded)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    t.semantics = true;
    Str8 error = {0};
    CHECK(db_import_cronograma(t.db, t.arena, str8_cstr(TEST_DESCARTE_SEGUNDA),
                               S8("2026-11-19 22:30:00"), nullptr, &error));
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(&t);
    for (u32 i = 0; i < 3; i++) {
        test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    }
    i64 monday = test_day(2026, 11, 16);
    CHECK_EQ_INT(t.app->crono_day, monday);
    const Db_CronoDay *day = app_crono_day(t.app, monday);
    CHECK(day->planned && crono_day_replanned(day));
    CHECK_EQ_INT(crono_day_counts(t.app, day).blocks, 0);
    test_settle(&t, 200);
    CHECK_EQ_INT(t.app->crono_row_count, 0);
    CHECK(test_semantic_find(&t, UI_ROLE_HEADING, "Nenhum plano para segunda-feira") != nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_TEXT, "Nenhum estudo registrado neste dia.") != nullptr);
    // O "Próximo plano" da segunda vai à terça.
    CHECK(t.app->crono_empty_action != 0);
    test_click_id(&t, t.app->crono_empty_action);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 17));
    // O domingo é da semana anterior: o próximo plano vem da carga e também pula a segunda.
    test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 15));
    test_settle(&t, 200);
    CHECK(t.app->crono_empty_action != 0);
    test_click_id(&t, t.app->crono_empty_action);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 17));

    // Hoje (quinta), o bloco descartado sai já, e a nota do dia continua: hoje o agente a
    // reescreve. Na sexta, a quinta passou, e a nota, que falava do plano antigo, sai também.
    CHECK(db_import_cronograma(t.db, t.arena, str8_cstr(TEST_DESCARTE_QUINTA),
                               S8("2026-11-19 22:40:00"), nullptr, &error));
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_settle(&t, 200);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 19));
    CHECK(test_block(&t, "cg-atualidades")->superseded);
    CHECK_EQ_INT(test_crono_row(&t, APP_CRONO_ROW_HEAD, "cg-atualidades", 0), 0);
    CHECK(test_crono_row(&t, APP_CRONO_ROW_HEAD, "lp-crase", 0) != 0);
    CHECK(test_semantic_contains(&t, "Contratação direta fecha"));
    t.local.day = 20;
    t.local.weekday = 5;
    test_frame(&t);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    test_settle(&t, 200);
    CHECK_EQ_INT(t.app->today, test_day(2026, 11, 20));
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 19));
    CHECK(test_crono_row(&t, APP_CRONO_ROW_HEAD, "lp-crase", 0) != 0);
    CHECK(!test_semantic_contains(&t, "Contratação direta fecha"));
    test_app_free(&t);
}

// Abrir e recolher; o dono não conclui nada (nem o Ctrl+Enter nem o clique no selo gravam: a
// conclusão é automática, pelos itens: os objetivos também), e o bloco sem itens que o agente
// conclui aparece concluído, com a nota dele.
TEST(test_crono_progress)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    // Ao entrar, todos os blocos do dia estão recolhidos; clicar no cabeçalho abre e recolhe.
    CHECK(!crono_is_open(t.app, t.app->crono_day, test_block(&t, "ce-contratacao-direta")));
    CHECK(!crono_is_open(t.app, t.app->crono_day, test_block(&t, "lp-crase")));
    CHECK(!crono_is_open(t.app, t.app->crono_day, test_block(&t, "cg-atualidades")));
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "ce-contratacao-direta", 0));
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "lp-crase", 0));
    test_frame(&t); // o clique é tratado na construção: o corpo aparece no quadro seguinte
    CHECK(crono_is_open(t.app, t.app->crono_day, test_block(&t, "ce-contratacao-direta")));
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "ce-contratacao-direta", 0));
    test_frame(&t);
    CHECK(!crono_is_open(t.app, t.app->crono_day, test_block(&t, "ce-contratacao-direta")));
    CHECK(crono_is_open(t.app, t.app->crono_day, test_block(&t, "lp-crase")));

    // Nem o Ctrl+Enter na linha nem o clique no selo concluem.
    test_crono_focus(&t, APP_CRONO_ROW_HEAD, "lp-crase", 0);
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    Rect lp = ui_rect(t.app->ui, test_crono_row(&t, APP_CRONO_ROW_HEAD, "lp-crase", 0));
    f32 scale = t.app->scale;
    V2 seal = v2(lp.x1 - (52.0f + 40.0f) * scale, (lp.y0 + lp.y1) * 0.5f);
    test_click(&t, seal);
    CHECK(!crono_block_done(test_block(&t, "lp-crase")));
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM crono_bloco_feito WHERE data = '2026-11-19'"),
               S8("0"));
    Crono_DayCounts counts = crono_day_counts(t.app, app_crono_day(t.app, t.app->crono_day));
    CHECK_EQ_INT(counts.done, 0);
    CHECK_EQ_INT(counts.blocks, 3);

    // A crase tem objetivos (migração 50): o agente não a conclui; feitos os dois, ela conclui
    // sozinha, no instante do último.
    Str8 error = {0};
    CHECK(!db_set_crono_block_done(t.db, t.arena, S8("2026-11-19"), S8("lp-crase"), true,
                                   S8("2026-11-19 20:41:00"), (Str8) {0}, &error));
    CHECK(db_set_crono_task(t.db, t.arena, S8("2026-11-19"), S8("lp-crase"), S8("teoria"), 1,
                            S8("2026-11-19 20:35:00"), &error));
    CHECK(db_set_crono_task(t.db, t.arena, S8("2026-11-19"), S8("lp-crase"), S8("questoes"), 20,
                            S8("2026-11-19 20:41:00"), &error));
    // A revisão adicional não tem itens: o agente a conclui (pela ferramenta), com a nota.
    CHECK(db_set_crono_block_done(t.db, t.arena, S8("2026-11-19"), S8("rev-regencia"), true,
                                  S8("2026-11-19 20:45:00"), S8("Revisamos a crase no chat"),
                                  &error));
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1); // a mesma conexão: o diário não acusa
    test_frame(&t);
    Db_CronoBlock *block = test_block(&t, "lp-crase");
    CHECK(crono_block_done(block));
    CHECK_STR8(block->done_by, S8("auto"));
    CHECK_STR8(block->done_at, S8("2026-11-19 20:41:00"));
    CHECK_EQ_INT(block->items, 2);
    Db_CronoBlock *review = test_block(&t, "rev-regencia");
    CHECK(crono_block_done(review));
    CHECK_STR8(review->done_by, S8("agente"));
    CHECK_STR8(review->done_note, S8("Revisamos a crase no chat"));
    CHECK_EQ_INT(review->items, 0);
    counts = crono_day_counts(t.app, app_crono_day(t.app, t.app->crono_day));
    CHECK_EQ_INT(counts.done, 1); // a adicional fica fora do progresso do dia
    // Reabrir o app mostra o que ficou gravado.
    test_app_restart(&t);
    test_frame(&t);
    CHECK(crono_block_done(test_block(&t, "lp-crase")));
    CHECK(crono_block_done(test_block(&t, "rev-regencia")));
    test_app_free(&t);
}

// O botão de um objetivo do agente abre o chat com o pedido pronto (migração 57): o genérico leva o
// objetivo e a descrição, com o "Pedir ao agente"; o sob medida leva o pedido que quem planejou
// escreveu, com o nome de botão dele. Os dois dizem onde está o bloco e como concluir.
TEST(test_crono_agent_request)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    t.semantics = true;
    const char *plan =
        "{\"formato\": \"concurseiro-cronograma\", \"versao\": 1, \"plano\": {\"chave\": "
        "\"pedidos\", \"autor\": \"claude\", \"escrito_em\": \"2026-11-19 20:00:00\"}, \"dias\": "
        "[{\"data\": \"2026-11-19\", \"blocos\": [{\"chave\": \"conversa\", \"tipo\": \"outro\", "
        "\"titulo\": \"Fechamento da semana\", \"minutos\": 30, \"tarefas\": [{\"chave\": "
        "\"duvidas\", \"texto\": \"Tirar as dúvidas da semana\", \"descricao\": \"Traga o que "
        "ficou confuso.\", \"conclui\": \"agente\"}, {\"chave\": \"analise\", \"texto\": "
        "\"Analisar a semana com você\", \"conclui\": \"agente\", \"acao\": \"Pedir a análise da "
        "semana\", \"pedido\": \"Analise a semana: desempenho --por materia.\\nCombine um ajuste "
        "com o dono.\"}]}]}]}";
    Str8 error = {0};
    bool ok = db_import_cronograma(t.db, t.arena, str8_cstr(plan), S8("2026-11-19 20:41:00"),
                                   nullptr, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
        test_app_free(&t);
        return;
    }
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(&t);
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "conversa", 0));
    test_frame(&t);
    test_frame(&t);
    App_Assistant *s = &t.app->assistant;
    // O sob medida: o nome do botão e o pedido escrito.
    const UI_AccessNode *custom =
        test_semantic_find(&t, UI_ROLE_BUTTON, "Pedir a análise da semana");
    CHECK(custom != nullptr);
    test_click_id(&t, ui_id_in(0, S8("pedir-agente/objetivo/conversa/analise")));
    test_frame(&t);
    CHECK(s->suggestion.active);
    CHECK_STR8(s->suggestion.action, S8("Pedir a análise da semana"));
    CHECK(test_contains(s->suggestion.prompt,
                        S8("Quem planejou deixou o que fazer:\n\nAnalise a semana: desempenho "
                           "--por materia.\nCombine um ajuste com o dono.\n\n")));
    CHECK(
        test_contains(s->suggestion.prompt, S8("O bloco inteiro está na operação dia 2026-11-19")));
    CHECK(
        test_contains(s->suggestion.prompt, S8("data 2026-11-19, bloco conversa, tarefa analise")));
    CHECK(!test_contains(s->suggestion.prompt, S8("seguindo o método do brain")));
    // O genérico: "Pedir ao agente", com o objetivo e a descrição.
    app_assistant_set_open(t.app, false);
    s->suggestion.active = false;
    test_frame(&t);
    test_click_id(&t, ui_id_in(0, S8("pedir-agente/objetivo/conversa/duvidas")));
    test_frame(&t);
    CHECK(s->suggestion.active);
    CHECK_STR8(s->suggestion.action, S8("Começar"));
    CHECK(
        test_contains(s->suggestion.prompt,
                      S8("o objetivo “Tirar as dúvidas da semana” (Traga o que ficou confuso.) "
                         "é seu: faça a sua parte com o dono agora, seguindo o método do brain.")));
    CHECK(
        test_contains(s->suggestion.prompt, S8("data 2026-11-19, bloco conversa, tarefa duvidas")));
    test_app_free(&t);
}

// Outro processo importa um plano com o app aberto: ao ganhar o foco, o Cronograma relê a semana.
TEST(test_crono_reload)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    Str8 path = test_temp_db(t.arena, "crono");
    Str8 error = {0};
    t.db = db_open(t.arena, path, &error);
    Db *other = db_open(t.arena, path, &error);
    ASSERT(t.db != nullptr && other != nullptr);
    CHECK(db_import_edital(t.db, t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error));
    test_app_restart(&t);
    t.local = TEST_THURSDAY;
    test_frame(&t);
    CHECK(!t.app->crono.has_plan);
    CHECK(db_import_cronograma(other, t.arena, str8(TEST_SEMANA, sizeof(TEST_SEMANA)),
                               S8("2026-11-15 20:41:00"), nullptr, &error));
    test_frame(&t);
    CHECK(!t.app->crono.has_plan); // nada é lido a cada quadro
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
    test_frame(&t);
    CHECK(t.app->crono.has_plan);
    CHECK_STR8(app_crono_day(t.app, t.app->crono_day)->title, S8("Reta final da licitação"));
    db_close(other);
    app_destroy(t.app);
    db_close(t.db);
    (void) test_temp_db(t.arena, "crono"); // apaga os arquivos, já fechados
    arena_destroy(t.arena);
}

// Estados vazios: nenhum cronograma, dia sem plano (com o atalho ao próximo plano) e folga.
TEST(test_crono_empty)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.local = TEST_THURSDAY;
    test_frame(&t);
    CHECK(!t.app->crono.has_plan);
    CHECK_EQ_INT(t.app->crono_row_count, 0);
    test_app_free(&t);

    test_crono_init(&t, 1600, 1000);
    // Domingo, 15/11: sem plano; o botão leva a segunda, 16/11.
    for (u32 i = 0; i < 4; i++) {
        test_key_frame(&t, KEY_LEFT, MOD_CTRL);
    }
    CHECK(!app_crono_day(t.app, t.app->crono_day)->planned);
    test_settle(&t, 200);
    CHECK(t.app->crono_empty_action != 0);
    test_click_id(&t, t.app->crono_empty_action);
    CHECK_EQ_INT(t.app->crono_day, test_day(2026, 11, 16));
    // Um dia planejado não tem o botão do estado vazio (o quadro do clique ainda era o domingo).
    test_frame(&t);
    CHECK_EQ_INT(t.app->crono_empty_action, 0);
    test_app_free(&t);
}

// A abertura: o app nasce sem banco e desenha a cena (a marca, o nome, a barra na porcentagem
// pedida), recebe o banco depois e abre o edital como se o tivesse desde o começo.
TEST(test_splash_attach)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    CHECK(!t.app->has_cargo);
    i32 w = (i32) APP_SPLASH_WIDTH;
    i32 h = (i32) APP_SPLASH_HEIGHT;
    Bitmap splash = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h),
                     .width = w,
                     .height = h,
                     .stride = w};
    App_SplashInput input = {.display_scale = 1.0f,
                             .time_us = 2000000u,
                             .progress = 0.5f,
                             .status = S8("Abrindo o banco de dados…")};
    app_splash_frame(t.app, &input, splash);
    // A barra (400 dp no meio, em y 396): cheia até a metade, no verde da marca; o fim, o trilho
    // apagado.
    u32 filled = splash.pixels[(u64) 400 * (u64) w + (u64) (w / 2 - 150)] & 0xFFFFFFu;
    u32 track = splash.pixels[(u64) 400 * (u64) w + (u64) (w / 2 + 190)] & 0xFFFFFFu;
    CHECK(color_g(filled) > 150 && color_r(filled) < 140);
    CHECK(color_g(track) < 60);
    // O fundo é o grafite frio: o azul passa o verde num canto sem feixe.
    u32 ground = splash.pixels[(u64) 240 * (u64) w + (u64) 300] & 0xFFFFFFu;
    CHECK(color_b(ground) >= color_g(ground));
    // A marca no topo: verde no meio do "M".
    u32 logo = splash.pixels[(u64) 150 * (u64) w + (u64) (w / 2 - 40)] & 0xFFFFFFu;
    CHECK(color_g(logo) > 150);
    // O fim da abertura devolve o que só ela usava (o fundo e os três desenhos dela); um quadro
    // dela depois desenha tudo de novo, igual.
    u64 bytes = (u64) w * (u64) h * sizeof(u32);
    u32 *before = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h);
    memcpy(before, splash.pixels, bytes);
    u32 charts = 0;
    for (App_ChartCache *cache = t.app->charts; cache != nullptr; cache = cache->next) {
        charts++;
    }
    app_splash_end(t.app);
    CHECK(t.app->backdrop.splash_arena == nullptr);
    u32 left = 0;
    for (App_ChartCache *cache = t.app->charts; cache != nullptr; cache = cache->next) {
        left++;
    }
    CHECK_EQ_INT(left + 3u, charts);
    app_splash_frame(t.app, &input, splash);
    CHECK(memcmp(before, splash.pixels, bytes) == 0);
    Db *db = test_db_create(t.arena);
    app_attach_db(t.app, db, (Str8) {0});
    t.db = db;
    CHECK(t.app->has_cargo);
    // Ao receber o banco, o app grava a marca de fechamento sujo (db_mark_open); ao fechar, apaga.
    Str8 mark = {0};
    Str8 error = {0};
    CHECK(db_get_setting(db, t.arena, S8("app_aberto"), &mark, &error));
    CHECK_EQ_INT(mark.len, 28);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    CHECK(t.app->cargo.materia_count > 0);
    app_destroy(t.app);
    t.app = nullptr;
    CHECK(!db_get_setting(db, t.arena, S8("app_aberto"), &mark, &error) && error.len == 0);
    test_app_free(&t);
}

// Os dias e o tempo de um pedido do popup "Configurar análise do edital": a faixa de dias seguidos,
// os salteados, um só, nenhum, e o tempo por parte da semana (só a que tem dia marcado).
TEST(test_config_request_texts)
{
    Arena *arena = arena_create(0);
    CHECK_STR8(config_days_text(arena, 0x1F, 0, 6), S8("Seg – Sex"));
    CHECK_STR8(config_days_text(arena, 0x15, 0, 6), S8("Seg, Qua, Sex"));
    CHECK_STR8(config_days_text(arena, 0x60, 5, 6), S8("Sáb – Dom"));
    CHECK_STR8(config_days_text(arena, 0x04, 0, 4), S8("Qua"));
    CHECK_EQ_INT(config_days_text(arena, 0x60, 0, 4).len, 0);
    CHECK_STR8(config_duration_text(arena, 30), S8("30 min"));
    // Os parâmetros do pedido: o JSON que o agente lê, com o texto do dono escapado.
    App_ConfigRequest r = {.cargo = S8("Analista \"A\""),
                           .start = test_day(2026, 11, 24),
                           .days = 0x41,
                           .time_auto = true,
                           .routine = S8("Trabalho\nde dia")};
    CHECK_STR8(config_request_params(arena, &r),
               S8("{\"cargo\":\"Analista \\\"A\\\"\",\"inicio\":\"2026-11-24\",\"dias\":[\"seg\","
                  "\"dom\"],\"tempo\":\"auto\",\"rotina\":\"Trabalho\\nde dia\"}"));
    r.time_auto = false;
    r.weekday_minutes = 90;
    r.weekend_minutes = 300;
    CHECK(str8_find(config_request_params(arena, &r),
                    S8("\"tempo\":{\"semana_minutos\":90,\"fim_de_semana_minutos\":300}"),
                    0) < config_request_params(arena, &r).len);
    arena_destroy(arena);
}

// Com movimento e com "Reduzir movimento", as mesmas ações dão os mesmos pixels quando assentam.
TEST(test_crono_settle)
{
    TestApp a;
    TestApp b;
    test_crono_init(&a, 1280, 800);
    test_crono_init(&b, 1280, 800);
    app_set_reduce_motion(a.app, false);
    TestApp *apps[2] = {&a, &b};
    for (u32 k = 0; k < 2; k++) {
        TestApp *t = apps[k];
        test_click_id(t, test_crono_row(t, APP_CRONO_ROW_HEAD, "lp-crase", 0));
        test_settle(t, 200);
        test_crono_focus(t, APP_CRONO_ROW_HEAD, "ce-contratacao-direta", 0);
        test_key_frame(t, KEY_ENTER, MOD_CTRL);
        test_settle(t, 200);
        test_key_frame(t, KEY_RIGHT, MOD_CTRL);
        test_settle(t, 200);
        test_key_frame(t, KEY_ESCAPE, 0);
        test_settle(t, 200);
        test_mouse_move(t, v2(-10.0f, -10.0f));
        t->input.mouse_inside = false;
        test_frame(t);
        test_settle(t, 200);
        t->time_us += 1000000u; // o polegar da rolagem volta ao repouso (espera, não movimento)
        test_frame(t);
        test_settle(t, 200);
    }
    u64 pixels = (u64) a.target.width * (u64) a.target.height;
    CHECK(memcmp(a.target.pixels, b.target.pixels, pixels * sizeof(u32)) == 0);
    test_app_free(&a);
    test_app_free(&b);
}

// A fase de concluir (os tempos do desenho: "Concluir" some em 60 ms e o selo entra de 200 a 360;
// sem onda nem fundo) e a do reabrir (tudo junto).
TEST(test_selos_done_phase)
{
    f32 ms = (f32) UI_DURATION_CONCLUDE;
    App_DonePhase start = app_done_phase(true, 0.0f);
    CHECK_NEAR(start.out, 1.0f, 0.001f);
    CHECK_NEAR(start.seal, 0.0f, 0.001f);
    App_DonePhase early = app_done_phase(true, 60.0f / ms);
    CHECK_NEAR(early.out, 0.0f, 0.001f);
    App_DonePhase mid = app_done_phase(true, 120.0f / ms);
    CHECK_NEAR(mid.seal, 0.0f, 0.001f);
    App_DonePhase late = app_done_phase(true, 360.0f / ms);
    CHECK_NEAR(late.seal, 1.0f, 0.001f);
    App_DonePhase end = app_done_phase(true, 1.0f);
    CHECK_NEAR(end.settled, 1.0f, 0.001f);
    CHECK_NEAR(end.seal, 1.0f, 0.001f);
    CHECK_NEAR(end.out, 0.0f, 0.001f);
    // Reabrir: o selo e a lombada voltam juntos e o "Concluir" volta.
    App_DonePhase reopen = app_done_phase(false, 0.5f);
    CHECK_NEAR(reopen.settled, 0.5f, 0.001f);
    CHECK_NEAR(reopen.seal, 0.5f, 0.001f);
    CHECK_NEAR(reopen.out, 0.5f, 0.001f);
    App_DonePhase idle = app_done_phase(false, 0.0f);
    CHECK_NEAR(idle.out, 1.0f, 0.001f);
    CHECK_NEAR(idle.settled, 0.0f, 0.001f);
}

// As cores do concluído: o selo é só texto e ícone no verde legível (o do claro mais fundo, 4,5:1
// sobre o fundo), e o selo de estado do feito não tem pílula.
TEST(test_selos_colors)
{
    App_DoneColors dark = app_done_colors(&APP_PALETTE_DARK);
    CHECK_EQ_INT(dark.seal_text & 0xFFFFFFu, 0x6DE58Cu);
    App_DoneColors light = app_done_colors(&APP_PALETTE_LIGHT);
    CHECK_EQ_INT(light.seal_text & 0xFFFFFFu, 0x07692Fu);
    CHECK(color_a(light.seal_hover) > 0 && color_a(light.seal_hover) < 40);
    // Os papéis: o verde não está nos links, na seleção nem na 1ª matéria.
    for (u32 dark_theme = 0; dark_theme < 2; dark_theme++) {
        const App_Theme *t = dark_theme != 0 ? &APP_PALETTE_DARK : &APP_PALETTE_LIGHT;
        CHECK((t->link & 0xFFFFFFu) == (t->info & 0xFFFFFFu));
        CHECK((t->selection & 0xFFFFFFu) == (t->info & 0xFFFFFFu));
        CHECK((t->subjects[0] & 0xFFFFFFu) != (t->accent & 0xFFFFFFu));
    }
}

TEST(test_theme_pixels)
{
    // 1600 × 1000 px a 125%: o piso do ajuste (0,8) dá 1 px por dp, e as bordas de 1 dp caem em
    // pixels inteiros.
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.25f);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    for (u32 dark = 0; dark < 2; dark++) {
        const App_Theme *theme = dark != 0 ? &APP_PALETTE_DARK : &APP_PALETTE_LIGHT;
        app_set_theme(t.app, dark != 0 ? APP_THEME_DARK : APP_THEME_LIGHT);
        test_frame(&t);
        CHECK_NEAR(t.app->scale, 1.0f, 0.0f);
        // O menu é vidro: o fundo fosco com o tom dele por cima.
        Color menu = app_alpha(theme->sidebar, APP_GLASS_SIDEBAR);
        CHECK(test_is_ground(&t, 4, 600, &menu));
        CHECK_EQ_INT(test_pixel(&t, 239, 600), test_rgb(theme->hairline)); // borda do menu
        CHECK(test_is_ground(&t, 270, 600, nullptr));                 // margem (a coluna em 296)
        CHECK_EQ_INT(test_pixel(&t, 13, 154), test_rgb(theme->text)); // barra do selecionado
        // O 1º cartão do Edital (topo 40 + cabeçalho 64 + 24 = 128): sem borda, o vidro um tico
        // acima da página (no claro, o branco dos cartões a 55% com a matéria fechada).
        Color fill =
            theme->dark ? app_alpha(theme->overlay, 0.016f) : app_alpha(theme->card, 0.55f);
        CHECK(test_is_ground(&t, 900, 127, nullptr));
        CHECK(test_is_ground(&t, 900, 128, &fill));
        CHECK(test_is_ground(&t, 900, 170, &fill));
        // O sistema decide quando a escolha é "Sistema".
        app_set_theme(t.app, APP_THEME_SYSTEM);
        t.system_dark = dark != 0;
        test_frame(&t);
        CHECK(test_is_ground(&t, 270, 600, nullptr));
        CHECK(test_is_ground(&t, 4, 600, &menu));
    }
    test_app_free(&t);
}

// Luminância relativa (WCAG 2) de uma cor opaca.
static f64 test_luminance(Color color)
{
    u8 channels[3] = {color_r(color), color_g(color), color_b(color)};
    f64 linear[3];
    for (u32 i = 0; i < 3; i++) {
        f64 v = (f64) channels[i] / 255.0;
        linear[i] = v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2];
}

static f64 test_contrast(Color a, Color b)
{
    f64 la = test_luminance(a);
    f64 lb = test_luminance(b);
    return (MAX(la, lb) + 0.05) / (MIN(la, lb) + 0.05);
}

// O texto pequeno em `note` (a dica dos campos, a nota do edital e a descrição do material, de
// 12,5 a 14,5 dp) passa do mínimo AA de 4,5:1 sobre todos os fundos em que aparece, nos dois
// temas: o cartão, o campo (`seg_track`) e a linha com o véu de hover.
TEST(test_theme_contrast)
{
    const App_Theme *themes[] = {&APP_PALETTE_LIGHT, &APP_PALETTE_DARK};
    for (u32 i = 0; i < ARRAY_COUNT(themes); i++) {
        const App_Theme *theme = themes[i];
        Color grounds[] = {theme->card, theme->seg_track,
                           app_over(theme->card, theme->overlay, APP_ALPHA_HOVER)};
        for (u32 g = 0; g < ARRAY_COUNT(grounds); g++) {
            f64 ratio = test_contrast(theme->note, grounds[g]);
            CHECK(ratio >= 4.5);
            if (ratio < 4.5) {
                fprintf(stderr, "    tema %u, fundo %u: %.2f:1\n", i, g, ratio);
            }
        }
        // `note` continua abaixo de `text_muted` (a hierarquia).
        CHECK(test_contrast(theme->note, theme->card) <
              test_contrast(theme->text_muted, theme->card));
    }
}

// ---- Alvos, escala, determinismo e memória ------------------------------------------------------

// Pixels por dp: a escala do sistema × o zoom × o ajuste da janela; a geometria em dp acompanha.
TEST(test_effective_scale)
{
    TestApp t;
    test_app_init(&t, 1920, 1040, 1.0f);
    test_frame(&t);
    CHECK_NEAR(t.app->scale, APP_FIT_BASE, 0.0f);
    CHECK_NEAR(t.app->layout.width, 1920.0f / APP_FIT_BASE, 1e-3f);
    // Escala do sistema inválida (≤ 0, NaN, infinita) vale 1.
    static const f32 invalid[] = {0.0f, -1.0f, NAN, INFINITY, -INFINITY};
    for (u32 i = 0; i < ARRAY_COUNT(invalid); i++) {
        t.display_scale = invalid[i];
        test_frame(&t);
        CHECK_NEAR(t.app->scale, APP_FIT_BASE, 0.0f);
    }
    // O zoom vale por cima do ajuste.
    t.display_scale = 1.0f;
    app_set_zoom(t.app, 1.25f);
    test_frame(&t);
    CHECK_NEAR(t.app->scale, APP_FIT_BASE * 1.25f, 1e-6f);
    // Em 200%, a mesma janela tem metade das unidades do sistema: o piso do ajuste.
    t.display_scale = 2.0f;
    test_frame(&t);
    CHECK_NEAR(t.app->fit, APP_FIT_MIN, 0.0f);
    CHECK_NEAR(t.app->scale, 2.0f * 1.25f * APP_FIT_MIN, 1e-6f);
    // Uma escala do sistema que estoura o produto vira 1 px por dp.
    t.display_scale = FLT_MAX;
    test_frame(&t);
    CHECK_NEAR(t.app->scale, 1.0f, 0.0f);
    test_app_free(&t);
}

// A coluna larga acompanha a janela sem esticar o que tem proporção própria: Configurações em dois
// lados, a barra dos cartões em 35% da largura e três atividades adicionais por linha; numa coluna
// menor, o desenho de antes.
TEST(test_wide_column)
{
    // A barra dos cartões (Edital, Notas e Materiais: app_card_geometry): 18%, sem passar de w −
    // 640 (compacto, w − 520) com o número de 52 dp (40) e sumindo abaixo de 80.
    CHECK_NEAR(app_card_geometry(1040.0f, false, edital_value_width(false)).bar_width, 187.0f,
               0.0f);
    CHECK_NEAR(app_card_geometry(1842.0f, false, edital_value_width(false)).bar_width, 331.0f,
               0.0f);
    CHECK_NEAR(app_card_geometry(700.0f, true, edital_value_width(true)).bar_width, 126.0f, 0.0f);
    CHECK_NEAR(app_card_geometry(560.0f, true, edital_value_width(true)).bar_width, 0.0f, 0.0f);

    // Configurações: os painéis ocupam a coluna inteira; o interruptor de "Reduzir movimento" (no
    // Tab: o botão de recolher o menu, 8 itens, 3 temas e 5 escalas antes dele) termina na borda de
    // dentro do painel, lado a lado com o tema e a escala ou embaixo deles.
    static const i32 sizes[][2] = {{1920, 1040}, {1280, 720}};
    for (u32 i = 0; i < ARRAY_COUNT(sizes); i++) {
        TestApp t;
        test_app_init(&t, sizes[i][0], sizes[i][1], 1.0f);
        app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
        test_frame(&t);
        Rect toggle = test_focusable_rect(&t, 17);
        CHECK_NEAR(toggle.x1,
                   (test_column_x(&t) + t.app->layout.column - APP_PANEL_PAD_X) * t.app->scale,
                   1.0f);
        test_app_free(&t);
    }

    // Cronograma: os ícones da linha do tempo ficam no centro do ladrilho do número, e o conteúdo
    // das seções começa no x do título, em qualquer largura.
    f32 widths[] = {1355.0f, 900.0f};
    for (u32 i = 0; i < ARRAY_COUNT(widths); i++) {
        Crono_HeadCols cols = crono_head_cols(widths[i], false);
        CHECK_NEAR(cols.node_cx, cols.badge_x + cols.badge * 0.5f, 0.01f);
        CHECK(cols.title_x > cols.badge_x + cols.badge && cols.right < widths[i]);
        CHECK(cols.seal_end < cols.chevron);
    }
}

TEST(test_shortcuts)
{
    TestApp t;
    test_app_init(&t, 1280, 800, 1.0f);
    test_frame(&t);
    test_key_frame(&t, KEY_DIGIT_3, MOD_CTRL);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_NOTAS);
    CHECK_EQ_INT(t.app->enter, APP_ENTER_MENU);
    test_key_frame(&t, KEY_DIGIT_6, MOD_CTRL);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_SIMULADOS);
    test_key_frame(&t, KEY_DIGIT_8, MOD_CTRL | MOD_SHIFT); // Shift não atrapalha
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CONFIGURACOES);
    // Sem Ctrl, com AltGr (Ctrl+Alt no Windows), com Super ou além da última tela: nada.
    test_key_frame(&t, KEY_DIGIT_4, 0);
    test_key_frame(&t, KEY_DIGIT_4, MOD_CTRL | MOD_ALT);
    test_key_frame(&t, KEY_DIGIT_4, MOD_CTRL | MOD_SUPER);
    test_key_frame(&t, KEY_DIGIT_9, MOD_CTRL);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CONFIGURACOES);
    // Escala: passos e limites.
    test_key_frame(&t, KEY_MINUS, MOD_CTRL);
    CHECK_NEAR(t.app->state.zoom, 0.9f, 0.0f);
    for (u32 i = 0; i < 10; i++) {
        test_key_frame(&t, KEY_MINUS, MOD_CTRL);
    }
    CHECK_NEAR(t.app->state.zoom, 0.8f, 0.0f);
    for (u32 i = 0; i < 10; i++) {
        test_key_frame(&t, KEY_PLUS, MOD_CTRL);
    }
    CHECK_NEAR(t.app->state.zoom, 2.0f, 0.0f);
    test_key_frame(&t, KEY_DIGIT_0, MOD_CTRL);
    CHECK_NEAR(t.app->state.zoom, 1.0f, 0.0f);
    // Ctrl + roda: um passo por linha; as frações do touchpad somam até dar um passo.
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                .position = {900, 500},
                                .wheel = {0, 1},
                                .mods = MOD_CTRL});
    test_frame(&t);
    CHECK_NEAR(t.app->state.zoom, 1.1f, 0.0f);
    for (u32 i = 0; i < 3; i++) {
        test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                    .position = {900, 500},
                                    .wheel = {0, -0.4f},
                                    .mods = MOD_CTRL});
        test_frame(&t);
    }
    CHECK_NEAR(t.app->state.zoom, 1.0f, 0.0f);
    // Sem Ctrl, a roda rola e não muda o zoom.
    test_push(&t, (InputEvent) {
                      .kind = INPUT_EVENT_MOUSE_WHEEL, .position = {900, 500}, .wheel = {0, 1}});
    test_frame(&t);
    CHECK_NEAR(t.app->state.zoom, 1.0f, 0.0f);
    test_key_frame(&t, KEY_DIGIT_0, MOD_CTRL);
    // F12 alterna o painel (repetição não pisca); Ctrl+Q pede para sair.
    test_key_frame(&t, KEY_F12, 0);
    CHECK(t.app->state.perf_panel);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_F12, .repeat = true});
    test_frame(&t);
    CHECK(t.app->state.perf_panel);
    test_key_frame(&t, KEY_Q, MOD_CTRL);
    CHECK(t.output.quit);
    // Clique num item do menu: troca no quadro seguinte.
    test_click(&t, test_dp(&t, 120.0f, 154.0f));
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_EDITAL);
    CHECK_EQ_INT(t.app->enter, APP_ENTER_MENU);
    test_app_free(&t);
}

TEST(test_empty_targets)
{
    App *app = app_create(&(App_Config) {0});
    ASSERT(app != nullptr);
    InputEvent events[] = {
        {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_DIGIT_3, .mods = MOD_CTRL},
        {.kind = INPUT_EVENT_MOUSE_DOWN, .button = MOUSE_BUTTON_LEFT, .position = {10, 10}},
    };
    Input input = {.events = events, .event_count = ARRAY_COUNT(events), .mouse_inside = true};
    App_FrameInput frame = {
        .input = &input, .display_scale = 1.0f, .time_us = TEST_START_US, .local = TEST_DATE};
    u32 pixel = 0xABCDEFu;
    Bitmap targets[] = {
        {.pixels = nullptr, .width = 0, .height = 0, .stride = 0},
        {.pixels = &pixel, .width = 0, .height = 1, .stride = 1},
        {.pixels = &pixel, .width = 1, .height = 0, .stride = 1},
    };
    for (u32 i = 0; i < ARRAY_COUNT(targets); i++) {
        App_FrameOutput output = {.animating = true, .wake_at_us = 123, .quit = true};
        app_frame(app, &frame, targets[i], &output);
        // Só o despertar da virada do dia de estudo (04:00 do dia seguinte).
        u64 turn = TEST_START_US + (u64) app_date_seconds_to_turn(TEST_DATE, APP_DAY_TURN_DEFAULT) *
                                       APP_MICROSECONDS;
        CHECK(!output.animating && output.wake_at_us == turn && !output.quit);
        CHECK_EQ_INT(output.cursor, UI_CURSOR_DEFAULT);
    }
    CHECK_EQ_INT(pixel, 0xABCDEFu);
    CHECK_EQ_INT(app_screen(app), APP_SCREEN_NOTAS); // os atalhos valem mesmo sem desenho

    // Depois de quadros vazios, um quadro normal funciona.
    u32 pixels[64 * 48];
    input.event_count = 0;
    App_FrameOutput output = {0};
    app_frame(app, &frame, (Bitmap) {.pixels = pixels, .width = 64, .height = 48, .stride = 64},
              &output);
    CHECK(!output.quit);
    app_destroy(app);
}

TEST(test_stride)
{
    TestApp t;
    test_app_init(&t, 700, 500, 1.0f);
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    // O mesmo quadro num alvo com 13 pixels a mais por linha, marcados com uma sentinela.
    const i32 stride = t.target.width + 13;
    u32 *pixels = PUSH_ARRAY(t.arena, u32, (u64) stride * (u64) t.target.height);
    for (i32 i = 0; i < stride * t.target.height; i++) {
        pixels[i] = 0x00C0FFEEu;
    }
    Bitmap original = t.target;
    t.target = (Bitmap) {
        .pixels = pixels, .width = t.target.width, .height = t.target.height, .stride = stride};
    test_frame(&t);
    bool same = true;
    bool sentinel = true;
    for (i32 y = 0; y < t.target.height; y++) {
        same = same && memcmp(&pixels[(u64) y * (u64) stride], &original.pixels[(u64) y * 700u],
                              700u * sizeof(u32)) == 0;
        for (i32 x = t.target.width; x < stride; x++) {
            sentinel = sentinel && pixels[(u64) y * (u64) stride + (u64) x] == 0x00C0FFEEu;
        }
    }
    CHECK(same);
    CHECK(sentinel);
    test_app_free(&t);
}

// O que falta na árvore semântica do último quadro (ui.h, "Semântica"), uma linha por defeito:
// um controle sem nome, ou um alvo focável (Tab) que ninguém anotou. Vazio: nada falta.
static Str8 test_semantic_gaps(TestApp *t)
{
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(t->app->ui, &nodes);
    Str8List gaps = {0};
    for (u32 i = 0; i < count; i++) {
        UI_Role role = nodes[i].role;
        bool control = role == UI_ROLE_BUTTON || role == UI_ROLE_CHECKBOX ||
                       role == UI_ROLE_SWITCH || role == UI_ROLE_RADIO || role == UI_ROLE_TEXTBOX ||
                       role == UI_ROLE_COMBOBOX || role == UI_ROLE_OPTION || role == UI_ROLE_TAB ||
                       role == UI_ROLE_LINK || role == UI_ROLE_MENUITEM;
        if (control && nodes[i].name.len == 0) {
            str8_list_push(t->arena, &gaps,
                           str8_fmt(t->arena, "%.*s sem nome (id %llx)",
                                    (int) ui_role_name(role).len, ui_role_name(role).data,
                                    (unsigned long long) nodes[i].id));
        }
    }
    UI_Target targets[4096];
    u32 target_count = MIN(ui_targets(t->app->ui, targets, ARRAY_COUNT(targets)), 4096u);
    for (u32 i = 0; i < target_count; i++) {
        if ((targets[i].flags & UI_NODE_FOCUSABLE) == 0) {
            continue;
        }
        bool found = false;
        for (u32 j = 0; j < count && !found; j++) {
            found = nodes[j].id == targets[i].id && nodes[j].role != UI_ROLE_TEXT;
        }
        if (!found) {
            str8_list_push(t->arena, &gaps,
                           str8_fmt(t->arena, "focável sem papel (id %llx) em %.0f,%.0f",
                                    (unsigned long long) targets[i].id, (double) targets[i].rect.x0,
                                    (double) targets[i].rect.y0));
        }
    }
    return str8_list_join(t->arena, &gaps, S8("\n"));
}

// Quantos nós de papel `role` a árvore semântica do último quadro tem.
static u32 test_semantic_roles(TestApp *t, UI_Role role)
{
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(t->app->ui, &nodes);
    u32 found = 0;
    for (u32 i = 0; i < count; i++) {
        found += nodes[i].role == role ? 1u : 0u;
    }
    return found;
}

// O nó de papel `role` e nome `name` na árvore semântica do último quadro (nullptr = não há).
static const UI_AccessNode *test_semantic_find(TestApp *t, UI_Role role, const char *name)
{
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(t->app->ui, &nodes);
    for (u32 i = 0; i < count; i++) {
        if (nodes[i].role == role && str8_equal(nodes[i].name, str8_cstr(name))) {
            return &nodes[i];
        }
    }
    return nullptr;
}

// A árvore semântica de cada tela: o título da página está lá, todo controle tem nome e nenhum
// alvo do Tab ficou sem papel (o que a tela desenha à mão também se anota).
TEST(test_semantic_screens)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.semantics = true;
    for (u32 screen = 0; screen < APP_SCREEN_COUNT; screen++) {
        app_set_screen(t.app, (App_Screen) screen);
        test_frame(&t);
        test_frame(&t);
        const UI_AccessNode *nodes = nullptr;
        CHECK(ui_access(t.app->ui, &nodes) > 0);
        Str8 gaps = test_semantic_gaps(&t);
        if (gaps.len > 0) {
            fprintf(stderr, "tela %u:\n%.*s\n", screen, (int) gaps.len, gaps.data);
        }
        CHECK_STR8(gaps, S8(""));
    }
    test_app_free(&t);
}

TEST(test_deterministic)
{
    const i32 w = 1280;
    const i32 h = 800;
    TestApp a;
    TestApp b;
    test_app_init(&a, w, h, 1.25f);
    test_app_init(&b, w, h, 1.25f);
    u64 bytes = (u64) w * (u64) h * sizeof(u32);
    u32 *copy = PUSH_ARRAY(a.arena, u32, (u64) w * (u64) h);

    // O mesmo quadro duas vezes no mesmo app.
    CHECK(app_open_materia(a.app, S8(TEST_CE)));
    test_frame(&a);
    test_frame(&a);
    memcpy(copy, a.target.pixels, bytes);
    test_frame(&a);
    CHECK(memcmp(copy, a.target.pixels, bytes) == 0);

    // Num app novo, depois de passar por outras telas e escalas (cache de glifos diferente).
    for (u32 screen = 0; screen < APP_SCREEN_COUNT; screen++) {
        app_set_screen(b.app, (App_Screen) screen);
        app_set_zoom(b.app, 0.5f + 0.25f * (f32) screen);
        test_frame(&b);
    }
    app_set_zoom(b.app, 1.0f);
    CHECK(app_open_materia(b.app, S8(TEST_CE)));
    test_frame(&b);
    test_frame(&b);
    test_frame(&b);
    CHECK(memcmp(copy, b.target.pixels, bytes) == 0);
    test_app_free(&a);
    test_app_free(&b);
}

TEST(test_memory_stable)
{
    TestApp t;
    test_app_init(&t, 1024, 700, 1.0f);
    u64 permanent = 0;
    u64 cargo = 0;
    u64 frame_peak = 0;
    // 300 quadros: a foto no 100 e duas voltas inteiras depois dela por todas as combinações de
    // tela, matéria, tema e zoom.
    for (u32 i = 0; i < 300; i++) {
        app_set_screen(t.app, (App_Screen) (i % APP_SCREEN_COUNT));
        test_only_materia(&t, (i32) (i / APP_SCREEN_COUNT % 5u) - 1);
        app_set_theme(t.app, (App_ThemeChoice) (i % 3));
        app_set_zoom(t.app, APP_ZOOM_STEPS[i % ARRAY_COUNT(APP_ZOOM_STEPS)]);
        t.app->state.perf_panel = i % 2 == 0;
        test_mouse_move(&t, v2((f32) (i * 37 % 1024), (f32) (i * 53 % 700)));
        test_frame(&t);
        // Abrir e fechar um assunto não acumula nada no edital.
        Db_Item *group = test_item(&t, S8(TEST_LP "/sintaxe"));
        app_set_open(t.app, group, i % 2 == 0);
        if (i == 100) {
            permanent = arena_pos(t.app->arena);
            cargo = arena_pos(t.app->cargo_arena);
        }
        frame_peak = MAX(frame_peak, arena_pos(t.app->frame_arena));
    }
    CHECK_EQ_INT(arena_pos(t.app->arena), permanent); // nada cresce por quadro
    CHECK_EQ_INT(arena_pos(t.app->cargo_arena), cargo);
    CHECK(frame_peak < MB(4)); // a matéria maior inteira, com folga
    test_app_free(&t);
}

// A vitrine dos componentes (app_vitrine.c, só nas capturas): constrói nos dois temas, as peças com
// os estados forçados aparecem (o botão "Salvar" em cada estado) e nada fica do forçado: nenhum
// foco de verdade, e o app volta à tela de sempre sem a vitrine.
TEST(test_showcase)
{
    TestApp t;
    test_app_init_ex(&t, 1920, 1400, 1.0f, false);
    t.semantics = true;
    app_show_showcase(t.app);
    for (u32 theme = 0; theme < 2; theme++) {
        app_set_theme(t.app, theme == 0 ? APP_THEME_DARK : APP_THEME_LIGHT);
        test_frame(&t);
        test_frame(&t);
        CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Salvar") != nullptr);
        CHECK(test_semantic_find(&t, UI_ROLE_SWITCH, "Mostrar desempenho") != nullptr);
        CHECK(ui_focus_id(t.app->ui) == 0);
    }
    test_app_free(&t);
}

// ---- Datas e formatos -----------------------------------------------------------------------

TEST(test_date_weekday)
{
    CHECK_EQ_INT(app_date_weekday(2026, 11, 18), 3); // quarta-feira
    CHECK_EQ_INT(app_date_weekday(2000, 2, 29), 2);  // bissexto (divisível por 400)
    CHECK_EQ_INT(app_date_weekday(2024, 2, 29), 4);
    CHECK_EQ_INT(app_date_weekday(1970, 1, 1), 4);
    CHECK_EQ_INT(app_date_weekday(1, 1, 1), 1);
    CHECK_EQ_INT(app_date_weekday(9999, 12, 31), 5);
    CHECK_EQ_INT(app_date_weekday(2027, 1, 31), 0);
    CHECK_EQ_INT(app_date_weekday(1900, 2, 29), -1); // não bissexto (divisível por 100)
    CHECK_EQ_INT(app_date_weekday(2026, 4, 31), -1);
    CHECK_EQ_INT(app_date_weekday(2026, 13, 1), -1);
    CHECK_EQ_INT(app_date_weekday(0, 1, 1), -1);
    CHECK_EQ_INT(app_date_weekday(INT32_MIN, INT32_MIN, INT32_MIN), -1);
    CHECK_EQ_INT(app_date_weekday(INT32_MAX, INT32_MAX, INT32_MAX), -1);
}

TEST(test_dates)
{
    Arena *arena = arena_create(0);
    CHECK_STR8(app_date_format_long(arena, TEST_DATE, true),
               S8("quarta-feira, 18 de novembro de 2026"));
    CHECK_STR8(app_date_format_long(arena, TEST_DATE, false), S8("quarta-feira, 18 de novembro"));
    CHECK_STR8(app_date_format_long(arena, (App_DateTime) {2026, 12, 1, 2, 0, 0, 0}, true),
               S8("terça-feira, 1º de dezembro de 2026"));
    CHECK_EQ_INT(app_date_format_long(arena, (App_DateTime) {2026, 11, 18, 4, 0, 0, 0}, true).len,
                 0);
    CHECK_EQ_INT(app_date_format_long(arena, (App_DateTime) {2026, 11, 18, 3, 24, 0, 0}, true).len,
                 0);
    // A faixa e as datas perto do dia escolhido.
    CHECK_STR8(app_date_format_day(arena, TEST_DATE, false), S8("18"));
    CHECK_STR8(app_date_format_day(arena, TEST_DATE, true), S8("18 nov"));
    CHECK_STR8(app_date_format_day(arena, (App_DateTime) {2026, 12, 1, 2, 0, 0, 0}, true),
               S8("1º dez"));
    CHECK_STR8(app_date_format_near(arena, (App_DateTime) {2026, 11, 20, 5, 0, 0, 0}, 2),
               S8("sex, 20/11"));
    CHECK_STR8(app_date_format_near(arena, (App_DateTime) {2026, 12, 5, 6, 0, 0, 0}, 17),
               S8("05/12"));
    CHECK_STR8(app_date_format_short(arena, TEST_DATE), S8("18/11/2026"));
    CHECK_STR8(app_date_format_iso(arena, TEST_DATE), S8("2026-11-18"));
    CHECK_STR8(app_datetime_format_iso(arena, TEST_DATE), S8("2026-11-18 09:30:00"));

    App_DateTime exam = {0};
    CHECK(app_date_parse_iso(S8("2027-01-31"), &exam));
    CHECK(exam.year == 2027 && exam.month == 1 && exam.day == 31 && exam.weekday == 0);
    App_DateTime today = {2026, 11, 19, 4, 10, 0, 0};
    CHECK_EQ_INT(app_date_days(exam) - app_date_days(today), 73); // a contagem do design
    CHECK_EQ_INT(app_date_days((App_DateTime) {1970, 1, 1, 4, 0, 0, 0}), 0);
    CHECK_EQ_INT(app_date_days((App_DateTime) {2000, 3, 1, 3, 0, 0, 0}) -
                     app_date_days((App_DateTime) {2000, 2, 28, 1, 0, 0, 0}),
                 2);
    static const char *const invalid[] = {"2027-02-29", "2027-1-31",  "2027/01/31", "",
                                          "20270131",   "2027-01-3x", "-027-01-31"};
    for (u32 i = 0; i < ARRAY_COUNT(invalid); i++) {
        CHECK(!app_date_parse_iso(str8_cstr(invalid[i]), &exam));
    }
    // Ida e volta dos dias desde 1970 (inclusive antes dele e na virada do século).
    static const i64 days[] = {-719162, -1, 0, 10957, 11016, 20776, 2932896};
    for (u32 i = 0; i < ARRAY_COUNT(days); i++) {
        App_DateTime date = app_date_from_days(days[i]);
        CHECK_EQ_INT(app_date_days(date), days[i]);
        CHECK_EQ_INT(date.weekday, app_date_weekday(date.year, date.month, date.day));
    }
    // O dia de estudo vira às 04:00 (a preferência "dia_vira_as"): 03:59 ainda é ontem.
    i64 day = app_date_days(TEST_DATE);
    CHECK_EQ_INT(app_date_study_day(TEST_DATE, 4 * 60), day);
    CHECK_EQ_INT(app_date_study_day((App_DateTime) {2026, 11, 18, 3, 3, 59, 59}, 4 * 60), day - 1);
    CHECK_EQ_INT(app_date_study_day((App_DateTime) {2026, 11, 18, 3, 4, 0, 0}, 4 * 60), day);
    CHECK_EQ_INT(app_date_study_day((App_DateTime) {2026, 11, 18, 3, 0, 30, 0}, 0), day);
    CHECK_EQ_INT(app_date_seconds_to_turn(TEST_DATE, 4 * 60), 18 * 3600 + 30 * 60);
    CHECK_EQ_INT(app_date_seconds_to_turn((App_DateTime) {2026, 1, 1, 4, 3, 59, 59}, 4 * 60), 1);
    CHECK_EQ_INT(app_date_seconds_to_turn((App_DateTime) {2026, 1, 1, 4, 4, 0, 0}, 4 * 60), 86400);
    CHECK_EQ_INT(app_date_seconds_to_turn((App_DateTime) {2026, 1, 1, 4, 23, 59, 59}, 0), 1);
    i32 turn = -1;
    CHECK(app_day_turn_parse(S8("04:00"), &turn) && turn == 240);
    CHECK(app_day_turn_parse(S8("11:59"), &turn) && turn == 719);
    static const char *const bad_turns[] = {"12:00", "4:00",  "04:60", "04-00",
                                            "",      "0400 ", "-1:00"};
    for (u32 i = 0; i < ARRAY_COUNT(bad_turns); i++) {
        CHECK(!app_day_turn_parse(str8_cstr(bad_turns[i]), &turn));
    }
    arena_destroy(arena);
}

TEST(test_formats)
{
    Arena *arena = arena_create(0);
    // Porcentagem (docs/design-visual.md, "Dados e formatos").
    CHECK_EQ_INT(app_percent(0, 164), 0);
    CHECK_EQ_INT(app_percent(1, 1000), 1);
    CHECK_EQ_INT(app_percent(1, 3), 33);
    CHECK_EQ_INT(app_percent(999, 1000), 99);
    CHECK_EQ_INT(app_percent(164, 164), 100);
    CHECK_EQ_INT(app_percent(0, 0), 0);
    CHECK_EQ_INT(app_percent(5, 0), 0);
    CHECK_NEAR(app_fraction(1, 4), 0.25f, 0.0f);
    CHECK_NEAR(app_fraction(3, 0), 0.0f, 0.0f);
    // Pontos e plurais.
    CHECK_STR8(app_format_cents(arena, 300, false), S8("3,00"));
    CHECK_STR8(app_format_cents(arena, 125, false), S8("1,25"));
    CHECK_STR8(app_format_cents(arena, 1000, true), S8("10"));
    CHECK_STR8(app_format_cents(arena, 1050, true), S8("10,50"));
    CHECK_STR8(app_format_cents(arena, 5, false), S8("0,05"));
    CHECK_STR8(app_format_count(arena, 1, "tópico", "tópicos"), S8("1 tópico"));
    CHECK_STR8(app_format_count(arena, 0, "tópico", "tópicos"), S8("0 tópicos"));
    CHECK_STR8(app_format_count(arena, 35, "questão", "questões"), S8("35 questões"));
    // Cronômetro.
    // Decimais do painel F12.
    CHECK_STR8(app_format_decimal(arena, 0.84, 2, false), S8("0,84"));
    CHECK_STR8(app_format_decimal(arena, 12.345, 2, false), S8("12,35"));
    CHECK_STR8(app_format_decimal(arena, 1.0, 2, true), S8("1"));
    CHECK_STR8(app_format_decimal(arena, -1.5, 1, false), S8("-1,5"));
    CHECK_STR8(app_format_decimal(arena, (f64) NAN, 2, false), S8("—"));
    CHECK_STR8(app_format_decimal(arena, 1e13, 2, false), S8("—"));
    arena_destroy(arena);
}

// Textos derivados do edital real: meta dos cartões, contexto do menu.
TEST(test_edital_texts)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    App *app = t.app;
    CHECK_STR8(edital_card_meta(app, app->materias[0].item, true),
               S8("7 assuntos · 31 tópicos · 10 questões na prova · 3,00 pontos"));
    CHECK_STR8(edital_card_meta(app, app->materias[1].item, true),
               S8("7 assuntos · 45 tópicos · 5 questões na prova · 1,25 pontos"));
    CHECK_STR8(edital_card_meta(app, app->materias[3].item, false), S8("10 assuntos · 76 tópicos"));
    CHECK_STR8(app_edital_context(app, 1000.0f), S8("Concórdia (SC) · 001/2026"));
    CHECK_STR8(app_edital_context(app, 20.0f), S8("Concórdia (SC)")); // sem o número, se não cabe
    // O órgão curto: sem o prefixo genérico e sem a unidade depois do travessão.
    CHECK_STR8(
        app_orgao_short(S8("Município de Abelardo Luz (SC) — Secretaria Municipal de Educação")),
        S8("Abelardo Luz (SC)"));
    CHECK_STR8(app_orgao_short(S8("Tribunal de Justiça - SP")), S8("Tribunal de Justiça"));
    CHECK_STR8(app_orgao_short(S8("Prefeitura de São-José")), S8("São-José"));
    // A contagem até a prova sob o edital, contada de hoje.
    App_DateTime exam = {0};
    ASSERT(app_date_parse_iso(app->cargo.prova_em, &exam));
    i64 days = app_date_days(exam) - app->today;
    CHECK(days > 1);
    CHECK_STR8(app_exam_countdown(app), str8_fmt(t.arena, "Prova em %lld dias", (long long) days));
    CHECK_STR8(app_orgao_short(S8("Prefeitura de Exemplo (SC)")), S8("Exemplo (SC)"));
    CHECK_STR8(app_orgao_short(S8("Tribunal de Justiça")), S8("Tribunal de Justiça"));
    CHECK_STR8(app_orgao_short(S8("Município de ")), S8("Município de "));
    // Matérias: ícones do banco e cores pela ordem na prova.
    CHECK_EQ_INT(app->materias[0].icon.codepoint, 0xF56Bu); // feather-pointed
    CHECK_EQ_INT(app->materias[3].icon.codepoint, 0xF24Eu); // scale-balanced
    CHECK_EQ_INT(app->materias[2].color, 2);
    test_app_free(&t);
}

// ---- Ícones e fontes ---------------------------------------------------------------------------

TEST(test_icons)
{
    TestApp t;
    test_app_init_ex(&t, 64, 64, 1.0f, false);
    App *app = t.app;
    CHECK(app->icon_index.count > 1000);
    CHECK_EQ_INT(app_icon_lookup(&app->icon_index, S8("earth-americas")), 0xF57Du);
    CHECK_EQ_INT(app_icon_lookup(&app->icon_index, S8("nao-existe")), 0);
    for (u32 i = 0; i < APP_ICON_COUNT; i++) {
        CHECK(app->icons[i].codepoint != 0);
    }
    // Nome desconhecido, vazio ou só em contorno (sem glifo sólido): o ícone de reserva.
    App_Icon book = app->icons[APP_ICON_BOOK];
    CHECK_EQ_INT(app_icon_for_name(app, S8("nao-existe")).codepoint, book.codepoint);
    CHECK_EQ_INT(app_icon_for_name(app, (Str8) {0}).codepoint, book.codepoint);
    CHECK_EQ_INT(app_icon_for_name(app, S8("calculator")).codepoint, 0xF1ECu);
    // Linhas malformadas ficam de fora do índice.
    App_IconIndex index = app_icon_index_parse(
        t.arena, S8("# comentário\nbom\tU+F00C\tsolid\tx\nsem-codigo\tF00C\n\tU+F00C\n"
                    "grande\tU+110000\nlixo\tU+12G4\nultimo\tU+E000"));
    CHECK_EQ_INT(index.count, 2);
    CHECK_EQ_INT(app_icon_lookup(&index, S8("bom")), 0xF00Cu);
    CHECK_EQ_INT(app_icon_lookup(&index, S8("ultimo")), 0xE000u);
    test_app_free(&t);
}

// As alturas das maiúsculas usadas para alinhar textos conferem com o "H" rasterizado.
TEST(test_cap_heights)
{
    Arena *arena = arena_create(0);
    App_Fonts fonts = {0};
    CHECK(app_fonts_load_embedded(arena, &fonts));
    Font_Cache *cache = font_cache_create(0);
    const struct {
        const Font_Face *face;
        f32 cap;
    } faces[] = {{fonts.regular, APP_INTER_CAP},
                 {fonts.semibold, APP_INTER_CAP},
                 {fonts.serif, APP_LITERATA_CAP}};
    for (u32 i = 0; i < ARRAY_COUNT(faces); i++) {
        font_cache_begin_frame(cache);
        u32 glyph = font_glyph_index(faces[i].face, 'H');
        Font_GlyphBitmap mask =
            font_cache_glyph(cache, faces[i].face, glyph, 200.0f, 0, 0xFF000000u);
        CHECK(mask.coverage != nullptr);
        CHECK_NEAR((f32) -mask.offset_y, faces[i].cap * 200.0f, 1.5f);
    }
    font_cache_destroy(cache);
    arena_destroy(arena);
}

TEST(test_fonts)
{
    Arena *arena = arena_create(0);
    App_Fonts fonts = {0};
    CHECK(app_fonts_load_embedded(arena, &fonts));
    CHECK(fonts.regular != nullptr && fonts.serif != nullptr && fonts.icons_regular != nullptr);
    CHECK(str8_starts_with(font_face_name(fonts.serif), S8("Literata")));
    // Um arquivo corrompido faz a carga falhar (o motivo vai para o log).
    static const u8 junk[64] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x04};
    App_FontFile files[APP_FONT_COUNT] = {
        APP_FONT_EMBEDDED("Inter Regular", APP_FONT_FILE_REGULAR),
        {S8("lixo"), str8(junk, sizeof(junk))},
    };
    for (u32 i = 2; i < APP_FONT_COUNT; i++) {
        files[i] = files[0];
    }
    App_Fonts broken = {0};
    fputs("  (o erro de fonte a seguir é esperado)\n", stderr);
    CHECK(!app_fonts_load(arena, files, &broken));
    CHECK(broken.medium == nullptr);
    arena_destroy(arena);
}

TEST(test_screen_table)
{
    for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
        Str8 slug = app_screen_slug((App_Screen) i);
        CHECK(slug.len > 0 && utf8_is_valid(app_screen_title((App_Screen) i)));
        for (u64 c = 0; c < slug.len; c++) {
            CHECK(slug.data[c] >= 'a' && slug.data[c] <= 'z'); // nome de arquivo em ASCII
        }
        for (u32 j = 0; j < i; j++) {
            CHECK(!str8_equal(slug, app_screen_slug((App_Screen) j)));
        }
    }
    CHECK_STR8(app_screen_slug(APP_SCREEN_QUESTOES), S8("questoes"));
    CHECK_STR8(app_screen_title(APP_SCREEN_CONFIGURACOES), S8("Configurações"));
}

// ---- Pedidos ao sistema, imagens e componentes do popup -------------------------------------

static const u8 TEST_MQ_JPEG[] = {
#embed "dados/jpeg/mq-320x180.jpg"
};

static const u8 TEST_HQ_JPEG[] = {
#embed "dados/jpeg/hq-480x360-prog.jpg"
};

TEST(test_io_requests)
{
    TestApp t;
    test_app_init_ex(&t, 800, 600, 1.0f, false);
    test_frame(&t);
    App *app = t.app;
    // Os pedidos de um quadro saem no App_FrameOutput dele, com ids distintos.
    arena_clear(app->frame_arena);
    app_io_receive(app, &(App_FrameInput) {0});
    u64 first = app_fetch(app, S8("https://i.ytimg.com/vi/x/mqdefault.jpg"), KB(64));
    u64 second = app_fetch(app, S8("https://i.ytimg.com/vi/y/mqdefault.jpg"), KB(64));
    u64 open = app_open(app, S8("/home/dahaka/a.pdf"));
    u64 file = app_choose_file(app, S8("PDF"), S8("pdf"));
    App_FrameOutput output = {0};
    app_io_send(app, &output);
    CHECK(first != 0 && second != 0 && first != second && open != 0 && file != 0);
    CHECK_EQ_INT(output.fetch_count, 2);
    ASSERT(output.fetches != nullptr);
    CHECK_STR8(output.fetches[1].url, S8("https://i.ytimg.com/vi/y/mqdefault.jpg"));
    CHECK(output.open.id == open && output.choose_file.id == file);
    CHECK_STR8(output.choose_file.filter_pattern, S8("pdf"));
    CHECK(app_fetch_pending(app, first) && app_fetch_pending(app, second));
    // Até APP_FETCH_MAX_PENDING sem resposta; depois, 0 (peça num quadro seguinte).
    u32 accepted = 2;
    while (app_fetch(app, S8("https://i.ytimg.com/vi/z/mqdefault.jpg"), 100) != 0) {
        accepted++;
    }
    CHECK_EQ_INT(accepted, APP_FETCH_MAX_PENDING);
    // As respostas (falsas) chegam num quadro seguinte e valem só nele; ids desconhecidos não
    // contam.
    App_FetchResult results[] = {
        {.id = second, .status = APP_FETCH_OK, .http_status = 404, .body = S8("nada")},
        {.id = 999999, .status = APP_FETCH_OK, .http_status = 200},
        {.id = first, .status = APP_FETCH_OFFLINE},
    };
    t.output = (App_FrameOutput) {0};
    App_FrameInput input = {
        .input = &t.input,
        .display_scale = 1.0f,
        .time_us = t.time_us,
        .local = t.local,
        .fetched = results,
        .fetched_count = ARRAY_COUNT(results),
        .db_watched = true,
        .opened = {.id = open, .status = APP_OPEN_NOT_FOUND},
        .chosen = {.id = file, .status = APP_FILE_CHOSEN, .path = S8("/tmp/x.pdf")},
    };
    app_frame(app, &input, t.target, &t.output);
    CHECK(app_fetch_result(app, second) != nullptr &&
          app_fetch_result(app, second)->http_status == 404);
    CHECK(app_fetch_result(app, first)->status == APP_FETCH_OFFLINE);
    CHECK(!app_fetch_pending(app, first) && !app_fetch_pending(app, second));
    CHECK_EQ_INT(app->io.pending_count, APP_FETCH_MAX_PENDING - 2);
    CHECK(app_open_result(app, open)->status == APP_OPEN_NOT_FOUND);
    CHECK_STR8(app_file_result(app, file)->path, S8("/tmp/x.pdf"));
    CHECK(t.output.fetch_count == 0 && t.output.open.id == 0);
    t.time_us += TEST_FRAME_US;
    test_frame(&t);
    CHECK(app_fetch_result(app, second) == nullptr && app_open_result(app, open) == nullptr);
    test_app_free(&t);
}

TEST(test_image_cache)
{
    TestApp t;
    test_app_init_ex(&t, 800, 600, 1.0f, false);
    App *app = t.app;
    Str8 mq = str8(TEST_MQ_JPEG, sizeof(TEST_MQ_JPEG));
    Str8 hq = str8(TEST_HQ_JPEG, sizeof(TEST_HQ_JPEG));
    app_images_begin_frame(app);
    Bitmap image = {0};
    CHECK(app_image(app, S8("video-a"), mq, 160, 90, &image));
    CHECK(image.width == 160 && image.height == 90 && image.pixels != nullptr);
    CHECK_EQ_INT(app->images.decoded, 1);
    // De novo, no mesmo tamanho: do cache, sem decodificar.
    Bitmap again = {0};
    CHECK(app_image(app, S8("video-a"), mq, 160, 90, &again) && again.pixels == image.pixels);
    CHECK_EQ_INT(app->images.decoded, 1);
    // Só procurar (app_image_cached): acha a que está; a que não está não decodifica.
    CHECK(app_image_cached(app, S8("video-a"), 160, 90, &again) && again.pixels == image.pixels);
    CHECK(!app_image_cached(app, S8("video-a"), 161, 90, &again) && again.pixels == nullptr);
    CHECK_EQ_INT(app->images.decoded, 1);
    // Outro tamanho (outra escala) é outra entrada; 4:3 sai recortada em 16:9.
    CHECK(app_image(app, S8("video-a"), mq, 320, 180, &image) && image.width == 320);
    CHECK(app_image(app, S8("video-b"), hq, 160, 90, &image) && image.height == 90);
    CHECK_EQ_INT(app->images.decoded, 3);
    // Bytes que não decodificam: false, e a falha fica guardada (não tenta de novo).
    CHECK(!app_image(app, S8("lixo"), S8("\xFF\xD8\xFF\x00"), 160, 90, &image));
    CHECK(!app_image(app, S8("lixo"), S8("\xFF\xD8\xFF\x00"), 160, 90, &image));
    CHECK_EQ_INT(app->images.decoded, 4);
    // Acima do orçamento, saem as menos usadas, nunca as pedidas no quadro.
    for (u32 i = 0; i < 12; i++) {
        app_images_begin_frame(app);
        Str8 key = str8_fmt(app->frame_arena, "grande-%u", i);
        CHECK(app_image(app, key, mq, 1024, 576, &image)); // 2,25 MiB cada
        CHECK(app->images.bytes <= APP_IMAGE_BUDGET);
    }
    Bitmap kept = {0};
    CHECK(app_image(app, S8("grande-11"), mq, 1024, 576, &kept) && kept.pixels == image.pixels);
    u32 decoded = app->images.decoded;
    CHECK(app_image(app, S8("grande-0"), mq, 1024, 576, &image)); // saiu: decodifica de novo
    CHECK_EQ_INT(app->images.decoded, decoded + 1);
    test_app_free(&t);
}

typedef void Test_Build(App *app, void *user);

// Um quadro só com `build` (componentes) no contexto do app: tema claro, escala, estilos.
static void test_widget_frame(TestApp *t, Test_Build *build, void *user)
{
    App *app = t->app;
    t->input.events = t->events;
    t->input.event_count = t->event_count;
    arena_clear(app->frame_arena);
    app->time_us = t->time_us;
    app_io_receive(app, &(App_FrameInput) {0});
    app_images_begin_frame(app);
    app->theme = &APP_PALETTE_LIGHT;
    app->scale = t->display_scale;
    app->width = t->target.width;
    app->height = t->target.height;
    app->layout = app_layout_compute((f32) app->width / app->scale, (f32) app->height / app->scale,
                                     app->state.menu_collapsed);
    app->text = app_text_styles(&app->fonts, app->theme, false);
    R_Frame *render = r_begin(app->frame_arena, t->target, app->theme->bg);
    UI_FrameParams params = {
        .arena = app->frame_arena,
        .font_cache = app->font_cache,
        .width = t->target.width,
        .height = t->target.height,
        .scale = app->scale,
        .input = &t->input,
        .time_us = t->time_us,
        .reduce_motion = app->state.reduce_motion,
        .focus_ring = app->theme->accent,
        .scrollbar = app->theme->scrollbar,
        .scrollbar_active = app->theme->scrollbar_active,
    };
    ui_begin(app->ui, &params);
    build(app, user);
    UI_FrameResult result = {0};
    ui_end(app->ui, render, &result);
    (void) r_end(render);
    app_focus_after(app); // como app_frame
    t->output.animating = result.animating;
    t->event_count = 0;
    t->time_us += TEST_FRAME_US;
}

typedef struct TestCombo {
    App_Combo combo;
    App_ComboResult result;
    UI_Id id;
    UI_Id opener; // um botão fora do popup, que o abre
    bool close_on_escape;
    App_Modal modal;
    UI_ModalSignal modal_signal;
    bool modal_built;
} TestCombo;

static Str8 TEST_COMBO_PARENTS_A[] = {APP_STR8_INIT("Ortografia")};
static Str8 TEST_COMBO_PARENTS_B[] = {APP_STR8_INIT("Licitações e contratos")};
static Str8 TEST_COMBO_PARENTS_C[] = {APP_STR8_INIT("Licitações e contratos"),
                                      APP_STR8_INIT("Licitação")};
static const App_ComboItem TEST_COMBO_ITEMS[] = {
    {.label = APP_STR8_INIT("Língua Portuguesa"), .color = 0, .level = 0},
    {.label = APP_STR8_INIT("Ortografia"), .color = 0, .level = 1},
    {.label = APP_STR8_INIT("Acentuação gráfica"),
     .parents = TEST_COMBO_PARENTS_A,
     .parent_count = 1,
     .color = 0,
     .level = 2},
    {.label = APP_STR8_INIT("Conhecimentos Específicos"), .color = 1, .level = 0},
    {.label = APP_STR8_INIT("Licitações e contratos"), .color = 1, .level = 1},
    {.label = APP_STR8_INIT("Licitação"),
     .parents = TEST_COMBO_PARENTS_B,
     .parent_count = 1,
     .color = 1,
     .level = 2},
    {.label = APP_STR8_INIT("Modalidades de licitação"),
     .parents = TEST_COMBO_PARENTS_C,
     .parent_count = 2,
     .color = 1,
     .level = 3},
};

static void test_combo_build(App *app, void *user)
{
    TestCombo *c = user;
    c->opener = ui_id(app->ui, S8("abrir"));
    UI_NODE(app->ui, c->opener, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
            &(UI_Style) {.width = ui_fixed(96), .height = ui_fixed(40)})
    {}
    c->modal_built = app_modal_begin(app, &c->modal, ui_id(app->ui, S8("popup")), &c->modal_signal);
    if (c->close_on_escape && c->modal_signal.escape) {
        app_modal_close(app, &c->modal); // como o popup de Materiais: no quadro do Esc
    }
    c->id = ui_id(app->ui, S8("topico"));
    App_ComboStyle style = {
        .items = TEST_COMBO_ITEMS,
        .count = ARRAY_COUNT(TEST_COMBO_ITEMS),
        .width = 376.0f,
        .list_width = 552.0f,
        .placeholder = S8("Escolha um tópico"),
        .empty_prefix = S8("Nenhum tópico com “"),
        .empty_suffix = S8("”."),
    };
    c->result = app_combobox(app, c->id, &c->combo, &style);
    // Uma segunda parada de Tab no popup (o Tab sai do combobox).
    UI_NODE(app->ui, ui_id(app->ui, S8("salvar")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
            &(UI_Style) {.width = ui_fixed(96), .height = ui_fixed(40)})
    {}
    if (c->modal_built) {
        app_modal_end(app);
    }
}

TEST(test_combobox)
{
    TestApp t;
    test_app_init_ex(&t, 800, 600, 1.0f, false);
    Arena *arena = arena_create(0);
    TestCombo c = {0};
    app_combo_init(&c.combo, arena);
    // O botão de fora tem o foco (do teclado) e abre o popup: ele é quem abriu.
    test_widget_frame(&t, test_combo_build, &c);
    ui_focus_set(t.app->ui, c.opener, true);
    test_widget_frame(&t, test_combo_build, &c);
    app_modal_open(t.app, &c.modal, 0, 300.0f);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.modal_built && ui_modal_active(t.app->ui));
    ui_focus_set(t.app->ui, c.id, true);
    test_widget_frame(&t, test_combo_build, &c);
    // Digitar filtra sem caixa nem acento e abre a lista com o primeiro resultado ativo.
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = S8("LICITACAO")});
    test_widget_frame(&t, test_combo_build, &c);
    App_ComboShown shown = app_combo_filter(t.app->frame_arena, &c.combo, TEST_COMBO_ITEMS,
                                            ARRAY_COUNT(TEST_COMBO_ITEMS));
    CHECK(c.combo.open && c.combo.active == 0);
    CHECK_EQ_INT(shown.count, 2);
    CHECK(shown.items[0] == 5 && shown.items[1] == 6);
    CHECK(shown.match_begin[1] == 15 && shown.match_end[1] == 26); // "licitação" em bytes
    // ↓ e Enter escolhem; a busca some e a lista fecha.
    test_key(&t, KEY_DOWN, 0);
    test_key(&t, KEY_ENTER, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.result.chosen && c.combo.selected == 6 && !c.combo.open && c.combo.query.len == 0);
    CHECK(!c.result.field.submitted); // o Enter foi da lista, não do campo
    // ↓ abre sem busca, na árvore, com o escolhido ativo; Esc fecha só a lista (o popup fica).
    test_key(&t, KEY_DOWN, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.combo.open && c.combo.active == 6);
    test_key(&t, KEY_UP, 0);
    test_key(&t, KEY_HOME, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.combo.active == 0);
    test_widget_frame(&t, test_combo_build, &c);
    t.app->animating = false;
    test_key(&t, KEY_ESCAPE, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(!c.combo.open && !c.modal_signal.escape && c.combo.selected == 6);
    CHECK(t.app->animating); // fechou depois do campo e da lista: o quadro seguinte a mostra
    // Com a lista fechada, o Esc é do popup; Enter no campo envia.
    test_key(&t, KEY_ESCAPE, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.modal_signal.escape);
    test_key(&t, KEY_ENTER, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.result.field.submitted);
    // Busca sem resultado: a lista mostra a frase; Tab sai e descarta a busca (o valor fica).
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = S8("xyz")});
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(c.combo.open && c.combo.active == -1);
    test_key(&t, KEY_TAB, 0);
    test_widget_frame(&t, test_combo_build, &c);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(!c.combo.open && c.combo.query.len == 0 && c.combo.selected == 6);
    // Esc fecha o popup no meio do quadro (com a camada já declarada aberta): o foco volta a quem
    // abriu, visível como estava, e fica; saindo, o popup não prende mais nada.
    c.close_on_escape = true;
    test_key(&t, KEY_ESCAPE, 0);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(!c.modal.open && ui_focus_id(t.app->ui) == c.opener);
    test_widget_frame(&t, test_combo_build, &c);
    test_widget_frame(&t, test_combo_build, &c);
    CHECK(ui_focus_id(t.app->ui) == c.opener && ui_signal(t.app->ui, c.opener).focus_visible);
    CHECK(!c.modal.visible && !ui_modal_active(t.app->ui));
    arena_destroy(arena);
    test_app_free(&t);
}

typedef struct TestFieldApp {
    UI_TextEdit edit;
    UI_TextFieldResult result;
    UI_Id id;
    bool error;
    u32 segment;
    i32 segment_clicked;
    UI_Id segments;
} TestFieldApp;

static void test_field_build(App *app, void *user)
{
    TestFieldApp *f = user;
    f->id = ui_id(app->ui, S8("nome"));
    App_TextField field = {.placeholder = S8("Do que trata"), .width = 300.0f, .error = f->error};
    UI_NODE(app->ui, 0, 0,
            &(UI_Style) {.padding = ui_edges_all(20), .direction = UI_DIRECTION_COLUMN})
    {
        f->result = app_text_field(app, f->id, &f->edit, &field);
        f->segments = ui_id(app->ui, S8("tipo"));
        Str8 labels[] = {S8("Vídeo"), S8("PDF"), S8("Outro")};
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(400), .height = ui_fixed(40)})
        {
            f->segment_clicked =
                app_segmented(app, f->segments, S8("Teste"), 0, 0, labels, 3, f->segment);
        }
    }
}

TEST(test_text_field_and_segmented)
{
    TestApp t;
    test_app_init_ex(&t, 800, 600, 1.0f, false);
    Arena *arena = arena_create(0);
    TestFieldApp f = {.segment = UINT32_MAX};
    ui_text_edit_init(&f.edit, arena, 120, false);
    test_widget_frame(&t, test_field_build, &f);
    // O campo com foco recebe o texto e liga a entrada de texto do sistema; a borda de foco
    // aparece.
    ui_focus_set(t.app->ui, f.id, false);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = S8("Lei 14.133")});
    test_widget_frame(&t, test_field_build, &f);
    CHECK_STR8(ui_text_edit_text(&f.edit), S8("Lei 14.133"));
    CHECK(ui_text_focused(t.app->ui));
    // Com um campo com foco, as letras e o Ctrl+Z não são atalhos do app (ficam com a UI).
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_Z, .mods = MOD_CTRL});
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = KEY_F12});
    t.input.events = t.events;
    t.input.event_count = t.event_count;
    App_FrameOutput output = {0};
    Input filtered = app_handle_input(t.app, &t.input, &output);
    CHECK_EQ_INT(filtered.event_count, 1);
    CHECK(filtered.events[0].key == KEY_Z && t.app->state.perf_panel);
    t.app->state.perf_panel = false;
    test_widget_frame(&t, test_field_build, &f); // o Ctrl+Z chega ao campo: desfaz a digitação
    CHECK(f.edit.len == 0);
    // Segmentado sem escolha: Tab do campo vai à primeira opção; → escolhe a primeira (a partir
    // do nada) e, escolhida, a seguinte, levando o foco junto.
    test_key(&t, KEY_TAB, 0);
    test_widget_frame(&t, test_field_build, &f);
    CHECK(f.result.focus_lost && !ui_text_focused(t.app->ui));
    test_key(&t, KEY_RIGHT, 0);
    test_widget_frame(&t, test_field_build, &f);
    CHECK_EQ_INT(f.segment_clicked, 0);
    f.segment = 0;
    test_key(&t, KEY_RIGHT, 0);
    test_widget_frame(&t, test_field_build, &f);
    CHECK_EQ_INT(f.segment_clicked, 1);
    f.segment = 1;
    test_key(&t, KEY_LEFT, 0);
    test_key(&t, KEY_LEFT, 0);
    test_widget_frame(&t, test_field_build, &f);
    CHECK_EQ_INT(f.segment_clicked, 0); // não passa da primeira
    arena_destroy(arena);
    test_app_free(&t);
}

// ---- Materiais ---------------------------------------------------------------------------------

static const u8 TEST_MATERIAIS[] = {
#embed "dados/materiais-exemplo.json"
};

static const u8 TEST_OEMBED_CRASE[] = {
#embed "dados/rede/oembed-5uMooAjtVis.json"
};

static const u8 TEST_MQ_CRASE[] = {
#embed "dados/rede/mq-5uMooAjtVis.jpg"
};

#define TEST_CRASE_VIDEO "5uMooAjtVis"
#define TEST_CRASE_KEY   "lp-crase-video"

// Quinta, 19/11/2026, às 15:00 (os materiais de exemplo foram escritos às 13:00).
static const App_DateTime TEST_MAT_DATE = {
    .year = 2026, .month = 11, .day = 19, .weekday = 4, .hour = 15, .minute = 0};

// O app com o edital real e os materiais de exemplo, na aba Materiais (a lista).
static void test_mat_init(TestApp *t, i32 width, i32 height)
{
    test_app_init(t, width, height, 1.0f);
    Str8 error = {0};
    Db_MaterialImportStats stats = {0};
    bool ok = db_import_materiais(t->db, t->arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                                  S8("2026-11-19 14:00:00"), &stats, &error);
    ASSERT(ok && stats.new_count == 19);
    t->local = TEST_MAT_DATE;
    app_set_screen(t->app, APP_SCREEN_MATERIAIS);
    test_frame(t);
}

// Índice da matéria `key` no cargo.
static u32 test_materia_index(TestApp *t, Str8 key)
{
    for (u32 i = 0; i < t->app->cargo.materia_count; i++) {
        if (str8_equal(t->app->cargo.materias[i].key, key)) {
            return i;
        }
    }
    ASSERT(false);
    return 0;
}

// Abre a matéria pela lista de Materiais (clique no cartão).
static void test_mat_open(TestApp *t, Str8 key)
{
    u32 index = test_materia_index(t, key);
    test_click_id(t, t->app->mat.card_ids[index]);
    test_frame(t);
    ASSERT(t->app->materias[index].mat_open && t->app->mat.last == (i32) index);
}

// A carga da última matéria aberta em Materiais.
static Db_MaterialMateria *test_mat_data(TestApp *t)
{
    App_MatLoad *load = app_mat_load_of(t->app, t->app->mat.last);
    ASSERT(load != nullptr);
    return &load->data;
}

// A linha (da tabela do último quadro) do material `key`; nullptr se não está.
static const App_MatRow *test_mat_row(TestApp *t, Str8 key)
{
    for (u32 r = 0; r < t->app->mat.row_count; r++) {
        const Db_Material *m = mat_row_material(t->app, &t->app->mat.rows[r]);
        if (m != nullptr && str8_equal(m->key, key)) {
            return &t->app->mat.rows[r];
        }
    }
    return nullptr;
}

static const Db_Material *test_mat_material(TestApp *t, Str8 key)
{
    const App_MatRow *row = test_mat_row(t, key);
    return row != nullptr ? mat_row_material(t->app, row) : nullptr;
}

// O material como está no banco (lido de novo); `found` diz se está vivo.
static Db_Material test_mat_in_db(TestApp *t, Str8 materia, Str8 key, bool *found)
{
    Db_MaterialMateria data = {0};
    Str8 error = {0};
    bool ok = db_load_material_materia(t->db, t->arena, materia, &data, &error);
    ASSERT(ok);
    *found = false;
    for (u32 g = 0; g < data.group_count; g++) {
        for (u32 i = 0; i < data.groups[g].material_count; i++) {
            if (str8_equal(data.groups[g].materials[i].key, key)) {
                *found = true;
                return data.groups[g].materials[i];
            }
        }
    }
    return (Db_Material) {0};
}

// Digita `text` no campo com o foco (como o sistema entrega).
static void test_type(TestApp *t, const char *text)
{
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = str8_cstr(text)});
    test_frame(t);
}

// Uma regra de resposta: os pedidos cuja URL contém `contains` recebem esta resposta.
typedef struct Test_NetRule {
    const char *contains;
    App_FetchStatus status;
    i32 http;
    Str8 body;
} Test_NetRule;

// Responde (no próximo quadro) os pedidos de rede ainda sem resposta, de qualquer quadro, pela
// primeira regra que pega a URL; os que nenhuma pega continuam sem resposta. Devolve quantos.
static u32 test_net_answer(TestApp *t, const Test_NetRule *rules, u32 count)
{
    t->fetched = PUSH_ARRAY(t->arena, App_FetchResult, t->request_count + 1u);
    t->fetched_count = 0;
    u32 kept = 0;
    for (u32 i = 0; i < t->request_count; i++) {
        const App_FetchRequest *request = &t->requests[i];
        bool answered = false;
        for (u32 r = 0; r < count && !answered; r++) {
            if (str8_find(request->url, str8_cstr(rules[r].contains), 0) < request->url.len) {
                t->fetched[t->fetched_count++] = (App_FetchResult) {
                    .id = request->id,
                    .status = rules[r].status,
                    .http_status = rules[r].http,
                    .body = rules[r].body,
                };
                answered = true;
            }
        }
        if (!answered) {
            t->requests[kept++] = *request;
        }
    }
    t->request_count = kept;
    return t->fetched_count;
}

// Algum pedido do último quadro tem `part` na URL.
static bool test_net_asked(const TestApp *t, const char *part)
{
    for (u32 i = 0; i < t->output.fetch_count; i++) {
        if (str8_find(t->output.fetches[i].url, str8_cstr(part), 0) <
            t->output.fetches[i].url.len) {
            return true;
        }
    }
    return false;
}

static Db_YoutubeCache test_youtube(TestApp *t, const char *id)
{
    Db_YoutubeCache cache = {0};
    Str8 error = {0};
    bool ok = db_youtube_get(t->db, t->arena, str8_cstr(id), &cache, &error);
    ASSERT(ok);
    return cache;
}

// ---- Quadro igual (render.h) ----------------------------------------------------------------
//
// Dois apps iguais com as mesmas entradas: um com o canvas (o quadro igual não é pintado) e um que
// pinta tudo a cada quadro. Depois de cada quadro os pixels têm de ser os mesmos: pular o quadro
// nunca deixa a tela velha.

typedef struct TestSkipPair {
    TestApp with; // com o canvas
    TestApp plain;
    R_Canvas canvas;
} TestSkipPair;

// Um quadro nos dois, com as entradas de `with`; devolve se o `with` pintou.
static bool test_skip_frame(TestSkipPair *p, int line)
{
    TestApp *a = &p->with;
    TestApp *b = &p->plain;
    memcpy(b->events, a->events, sizeof(InputEvent) * a->event_count);
    b->event_count = a->event_count;
    b->input.mouse_position = a->input.mouse_position;
    b->input.mouse_inside = a->input.mouse_inside;
    b->input.mouse_buttons = a->input.mouse_buttons;
    b->input.mods = a->input.mods;
    b->time_us = a->time_us;
    b->system_dark = a->system_dark;
    test_frame(a);
    test_frame(b);
    test_check_count++;
    bool same = a->target.width == b->target.width && a->target.height == b->target.height;
    for (i32 y = 0; same && y < a->target.height; y++) {
        same = memcmp(a->target.pixels + (i64) y * a->target.stride,
                      b->target.pixels + (i64) y * b->target.stride,
                      (u64) a->target.width * sizeof(u32)) == 0;
    }
    if (!same) {
        test_failure_count++;
        fprintf(stderr, "%s:%d: o quadro com o canvas difere do pintado inteiro\n", __FILE__, line);
    }
    CHECK(b->output.drawn); // sem canvas, todo quadro com alvo pinta
    return a->output.drawn;
}

#define TEST_SKIP_FRAME(p) test_skip_frame((p), __LINE__)

static void test_skip_both(TestSkipPair *p, void (*step)(TestApp *t))
{
    step(&p->with);
    step(&p->plain);
}

static void test_skip_dark(TestApp *t) { app_set_theme(t->app, APP_THEME_DARK); }
static void test_skip_motion(TestApp *t) { app_set_reduce_motion(t->app, false); }

// Troca o alvo dos dois por um de outro tamanho.
static void test_skip_resize(TestSkipPair *p, i32 width, i32 height)
{
    TestApp *apps[2] = {&p->with, &p->plain};
    for (u32 i = 0; i < 2; i++) {
        apps[i]->target = (Bitmap) {
            .pixels = PUSH_ARRAY(apps[i]->arena, u32, (u64) width * (u64) height),
            .width = width,
            .height = height,
            .stride = width,
        };
    }
}

// Quadros até `with` parar de pedir animação (no máximo 120); devolve quantos pintaram.
static u32 test_skip_settle(TestSkipPair *p)
{
    u32 drawn = 0;
    for (u32 i = 0; i < 120 && p->with.output.animating; i++) {
        drawn += TEST_SKIP_FRAME(p) ? 1u : 0u;
    }
    return drawn;
}

TEST(test_frame_same_skipped)
{
    TestSkipPair p = {0};
    test_mat_init(&p.with, 1280, 800);
    test_mat_init(&p.plain, 1280, 800);
    p.with.canvas = &p.canvas;
    test_skip_both(&p, test_skip_motion);
    CHECK(TEST_SKIP_FRAME(&p)); // o canvas ainda não conhece o alvo
    (void) test_skip_settle(&p);
    // Parado, sem evento nenhum, e com o mouse "andando" para onde já estava: nada a pintar.
    CHECK(!TEST_SKIP_FRAME(&p));
    test_mouse_move(&p.with, p.with.input.mouse_position);
    CHECK(!TEST_SKIP_FRAME(&p));

    // O hover chega num cartão de matéria: o véu anima, quadro a quadro, até assentar. O quadro em
    // que o alvo muda ainda mostra o valor de partida (ui.h, "Movimento"): pode sair igual.
    Rect card = ui_rect(p.with.app->ui, p.with.app->mat.card_ids[0]);
    ASSERT(!rect_is_empty(card));
    test_mouse_move(&p.with, test_rect_center(card));
    (void) TEST_SKIP_FRAME(&p);
    CHECK(p.with.output.animating);
    CHECK(test_skip_settle(&p) > 0);
    CHECK(!TEST_SKIP_FRAME(&p));

    // O campo de busca com o foco: o cursor pisca (cada troca pinta) e para aceso depois de 5 s.
    test_key(&p.with, KEY_F, MOD_CTRL);
    CHECK(TEST_SKIP_FRAME(&p));
    test_push(&p.with, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = S8("a")});
    CHECK(TEST_SKIP_FRAME(&p));
    (void) test_skip_settle(&p);
    u32 blinks = 0;
    for (u32 i = 0; i < 40 && p.with.output.wake_at_us != 0 &&
                    p.with.output.wake_at_us < p.with.time_us + 6000000u;
         i++) {
        p.with.time_us = p.with.output.wake_at_us;
        blinks += TEST_SKIP_FRAME(&p) ? 1u : 0u;
        (void) test_skip_settle(&p);
    }
    CHECK(blinks >= 8);
    CHECK(!TEST_SKIP_FRAME(&p));

    // Outro tamanho e outro tema pintam de novo.
    test_skip_resize(&p, 1100, 700);
    CHECK(TEST_SKIP_FRAME(&p));
    (void) test_skip_settle(&p);
    CHECK(!TEST_SKIP_FRAME(&p));
    test_skip_both(&p, test_skip_dark);
    CHECK(TEST_SKIP_FRAME(&p));
    (void) test_skip_settle(&p);
    CHECK(!TEST_SKIP_FRAME(&p));
    // O alvo reescrito por fora (o canvas zerado, como a plataforma faz): pinta inteiro.
    p.canvas = (R_Canvas) {0};
    CHECK(TEST_SKIP_FRAME(&p));
    // Redimensionar: o fundo esticado no arraste e repintado quando o tamanho assenta, num
    // despertar; esse quadro muda o fundo e pinta (nada de tela velha).
    test_skip_resize(&p, 1150, 720);
    CHECK(TEST_SKIP_FRAME(&p));
    (void) test_skip_settle(&p);
    CHECK(p.with.app->backdrop.resized_us != 0);
    CHECK(p.with.output.wake_at_us != 0);
    p.with.time_us = p.with.output.wake_at_us;
    CHECK(TEST_SKIP_FRAME(&p));
    CHECK(p.with.app->backdrop.resized_us == 0 && p.with.app->backdrop.painted_width == 1150);
    CHECK(!TEST_SKIP_FRAME(&p));
    test_app_free(&p.with);
    test_app_free(&p.plain);
}

// O que a plataforma manda à tela ao trocar de buffer (app_canvas_difference): o buffer inteiro se
// o canvas dele não descreve um quadro do tamanho (a abertura pinta por fora dos canvas e os zera:
// com "nada mudou", no Wayland nenhum quadro dela depois do primeiro ia ao compositor, e a janela
// ficava na opacidade 0 do começo do fade); vazio se os dois descrevem o mesmo quadro.
TEST(test_canvas_difference_unknown)
{
    Arena *arena = arena_create(0);
    u32 *one = PUSH_ARRAY(arena, u32, (u64) 640 * 400);
    u32 *two = PUSH_ARRAY(arena, u32, (u64) 640 * 400);
    R_Canvas zero = {0};
    RectI d = app_canvas_difference(&zero, &zero, 640, 400);
    CHECK(d.x0 == 0 && d.y0 == 0 && d.x1 == 640 && d.y1 == 400);
    R_Canvas a = {0};
    R_Canvas b = {0};
    for (u32 k = 0; k < 2; k++) {
        Bitmap bitmap = {.pixels = k == 0 ? one : two, .width = 640, .height = 400, .stride = 640};
        R_Frame *frame = r_begin(arena, bitmap, color_hex(0x202020));
        r_rect(frame, (Rect) {10, 10, 600, 380}, 0xFF3366AAu);
        (void) r_end_canvas(frame, k == 0 ? &a : &b, nullptr);
    }
    CHECK(recti_is_empty(app_canvas_difference(&b, &a, 640, 400))); // o mesmo quadro
    d = app_canvas_difference(&zero, &a, 640, 400);
    CHECK(d.x0 == 0 && d.y0 == 0 && d.x1 == 640 && d.y1 == 400);
    d = app_canvas_difference(&b, &zero, 640, 400);
    CHECK(d.x0 == 0 && d.y0 == 0 && d.x1 == 640 && d.y1 == 400);
    d = app_canvas_difference(&b, &a, 800, 400); // o canvas de outro tamanho que o buffer
    CHECK(d.x0 == 0 && d.y0 == 0 && d.x1 == 800 && d.y1 == 400);
    arena_destroy(arena);
}

// O fundo da janela (app_fundo.c): pintado uma vez por tamanho assentado e tema, só do tema em uso;
// no arraste de redimensionar, só ampliado de novo, e repintado quando o tamanho para ou se afasta
// demais do pintado. O repintado no tamanho é igual ao de um app que nasceu nele.
TEST(test_backdrop_resize)
{
    TestApp t;
    test_app_init(&t, 1200, 760, 1.0f);
    t.target.pixels = PUSH_ARRAY(t.arena, u32, 1600u * 800u); // cabe em todos os tamanhos abaixo
    test_frame(&t);
    App_Backdrop *b = &t.app->backdrop;
    CHECK(b->painted_width == 1200 && b->painted_height == 760 && b->resized_us == 0);
    CHECK(b->sharp.width == 1200 && b->soft.height == 760);
    u64 first_id = b->sharp.id;
    // O arraste: tamanhos perto do pintado só ampliam (a pintura fica a de 1200 × 760).
    i32 sizes[][2] = {{1210, 765}, {1230, 772}, {1260, 790}};
    for (u32 i = 0; i < ARRAY_COUNT(sizes); i++) {
        t.target.width = sizes[i][0];
        t.target.height = sizes[i][1];
        t.target.stride = sizes[i][0];
        u64 at = t.time_us; // test_frame avança o relógio depois do quadro
        test_frame(&t);
        CHECK(b->painted_width == 1200 && b->sharp.width == sizes[i][0]);
        CHECK(b->resized_us == at);
        CHECK(t.output.wake_at_us != 0 && t.output.wake_at_us <= at + 150000u);
    }
    CHECK(b->sharp.id != first_id); // pixels novos, identidade nova
    // Parado até o despertar: repintado no tamanho, igual ao fundo de um app que nasceu nele.
    t.time_us = t.output.wake_at_us;
    test_frame(&t);
    CHECK(b->painted_width == 1260 && b->painted_height == 790 && b->resized_us == 0);
    TestApp fresh;
    test_app_init(&fresh, 1260, 790, 1.0f);
    test_frame(&fresh);
    test_check_count++;
    u64 bytes = (u64) 1260 * 790 * sizeof(u32);
    if (memcmp(b->sharp.pixels, fresh.app->backdrop.sharp.pixels, bytes) != 0 ||
        memcmp(b->soft.pixels, fresh.app->backdrop.soft.pixels, bytes) != 0) {
        test_failure_count++;
        fprintf(stderr, "%s:%d: o fundo repintado difere do de um app novo\n", __FILE__, __LINE__);
    }
    test_app_free(&fresh);
    // Longe demais do pintado (mais de 15% num lado): repintado na hora.
    t.target.width = 1600;
    t.target.stride = 1600;
    test_frame(&t);
    CHECK(b->painted_width == 1600 && b->resized_us == 0);
    // Outro tema: repintado na hora, e o do tema anterior não fica guardado.
    app_set_theme(t.app, APP_THEME_DARK);
    const App_Theme *light = b->painted_theme;
    test_frame(&t);
    CHECK(b->painted_theme != light && b->painted_theme->dark);
    test_app_free(&t);
}

// Uma matéria com centenas de materiais num grupo aberto (a lista virtual de mat_rows_list): só as
// linhas da tela (e a folga) são construídas; Home/End e as setas levam o foco a qualquer linha,
// que é construída, ganha o foco e vem à tela.
TEST(test_materiais_long_list)
{
    TestApp t;
    test_mat_init(&t, 1280, 800);
    Str8 ce = S8("concordia-2026/analista-gestao-administrativa/conhecimentos-especificos");
    Str8 item = S8("concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/"
                   "licitacoes-contratos/licitacao");
    enum {
        COUNT = 240
    };
    Str8 json = str8_fmt(t.arena, "{\"formato\": \"concurseiro-materiais\", \"versao\": 1, "
                                  "\"lote\": {\"chave\": \"muitos\", \"autor\": \"claude\", "
                                  "\"escrito_em\": \"2026-11-19 13:30:00\"}, \"materiais\": [");
    for (u32 i = 0; i < COUNT; i++) {
        json = str8_fmt(t.arena,
                        "%.*s%s{\"chave\": \"muitos-%03u\", \"item\": \"%.*s\", \"tipo\": \"pdf\", "
                        "\"titulo\": \"Apostila número %u\", \"link\": "
                        "\"https://www.gov.br/apostila-%u.pdf\", \"ordem\": %u}",
                        (int) json.len, (const char *) json.data, i > 0 ? ", " : "", i,
                        (int) item.len, (const char *) item.data, i, i, i + 1);
    }
    json = str8_fmt(t.arena, "%.*s]}", (int) json.len, (const char *) json.data);
    Str8 error = {0};
    CHECK(db_import_materiais(t.db, t.arena, json, S8("2026-11-19 14:00:00"), nullptr, &error));
    app_set_screen(t.app, APP_SCREEN_MATERIAIS); // relê com os novos
    test_frame(&t);
    test_mat_open(&t, ce);
    (void) test_settle(&t, 200);
    // O grupo da licitação, aberto pelo teclado (Home, a seta até ele e →).
    const App_MatRow *last = test_mat_row(&t, S8("muitos-239"));
    const App_MatRow *first = test_mat_row(&t, S8("muitos-000"));
    ASSERT(first != nullptr && last != nullptr);
    UI_Id group = first->group;
    i32 index = first->materia;
    mat_set_open(t.app, index, group, true);
    test_frame(&t);
    // O cabeçalho do grupo com o foco do teclado: vem à tela, e as linhas logo abaixo dele.
    mat_focus(t.app, index, (u32) mat_row_find(t.app, group, nullptr), APP_MAT_PART_ROW, true);
    test_frame(&t);
    (void) test_settle(&t, 200);
    u32 built = 0;
    for (u32 i = 0; i < COUNT; i++) {
        const App_MatRow *row = test_mat_row(&t, str8_fmt(t.arena, "muitos-%03u", i));
        built += rect_is_empty(ui_rect(t.app->ui, row->ids[APP_MAT_PART_ROW])) ? 0u : 1u;
    }
    CHECK(built > 0 && built < 40); // 240 abertos: só a tela e a folga
    // O foco do teclado na última linha (como as setas e Home/End fazem, mat_focus): ela é
    // construída fora da faixa, fica com o foco e vem à tela; a primeira sai da tela.
    last = test_mat_row(&t, S8("muitos-239"));
    mat_focus(t.app, index, (u32) mat_row_find(t.app, last->ids[APP_MAT_PART_ROW], nullptr),
              APP_MAT_PART_ROW, true);
    test_frame(&t);
    (void) test_settle(&t, 200);
    last = test_mat_row(&t, S8("muitos-239"));
    Rect rect = ui_rect(t.app->ui, last->ids[APP_MAT_PART_ROW]);
    CHECK(ui_focus_id(t.app->ui) == last->ids[APP_MAT_PART_ROW]);
    CHECK(!rect_is_empty(rect) && rect.y0 >= 0.0f && rect.y1 <= (f32) t.target.height);
    first = test_mat_row(&t, S8("muitos-000"));
    CHECK(rect_is_empty(ui_rect(t.app->ui, first->ids[APP_MAT_PART_ROW])));
    // De volta à primeira e 30 vezes ↓: o foco anda de linha em linha, sempre construída e à vista.
    mat_focus(t.app, index, (u32) mat_row_find(t.app, first->ids[APP_MAT_PART_ROW], nullptr),
              APP_MAT_PART_ROW, true);
    test_frame(&t);
    (void) test_settle(&t, 200);
    for (u32 k = 0; k < 30; k++) {
        test_key_frame(&t, KEY_DOWN, 0);
        (void) test_settle(&t, 200);
    }
    const App_MatRow *target = test_mat_row(&t, S8("muitos-030"));
    rect = ui_rect(t.app->ui, target->ids[APP_MAT_PART_ROW]);
    CHECK(ui_focus_id(t.app->ui) == target->ids[APP_MAT_PART_ROW]);
    CHECK(!rect_is_empty(rect) && rect.y0 >= 0.0f && rect.y1 <= (f32) t.target.height);
    test_app_free(&t);
}

TEST(test_materiais_formats)
{
    Arena *arena = arena_create(0);
    CHECK_STR8(app_mat_format_duration(arena, 1), S8("1 min"));
    CHECK_STR8(app_mat_format_duration(arena, 2538), S8("42 min"));      // 42:18
    CHECK_STR8(app_mat_format_duration(arena, 3900), S8("1 h 5 min"));   // 1:05:00
    CHECK_STR8(app_mat_format_duration(arena, 32400), S8("9 h"));        // 9:00:00
    CHECK_STR8(app_mat_format_duration(arena, 10480), S8("2 h 55 min")); // 2:54:40
    const struct {
        const char *text;
        i32 seconds; // -1 = recusado
        const char *normal;
    } cases[] = {
        {"", 0, ""},
        {"35", 35 * 60, "35 min"},
        {"35 min", 35 * 60, "35 min"},
        {"35MIN", 35 * 60, "35 min"},
        {"35m", 35 * 60, "35 min"},
        {"42:18", 42 * 60 + 18, "42:18"},
        {"1:05:30", 3600 + 5 * 60 + 30, "1:05:30"},
        {"1:30", 90, "1:30"}, // os exemplos de docs/design-visual.md, "Materiais"
        {"1:15:00", 4500, "1 h 15 min"},
        {"1h", 3600, "1 h"},
        {"1h20", 4800, "1 h 20 min"},
        {"1h 20", 4800, "1 h 20 min"},
        {"1h20min", 4800, "1 h 20 min"},
        {"1 h 20 min", 4800, "1 h 20 min"},
        {"99:59:59", 359999, "99:59:59"},
        {"0", -1, ""},
        {"75:00", -1, ""},
        {"1:60", -1, ""},
        {"1:5", -1, ""},
        {"1h60", -1, ""},
        {"100:00:00", -1, ""},
        {"abc", -1, ""},
        {"1h20x", -1, ""},
        {"12345678", -1, ""},
        {":30", -1, ""},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        i32 seconds = -2;
        bool ok = app_mat_parse_duration(str8_cstr(cases[i].text), &seconds);
        CHECK(ok == (cases[i].seconds >= 0));
        if (ok) {
            CHECK_EQ_INT(seconds, cases[i].seconds);
            CHECK_STR8(app_mat_duration_field(arena, seconds), str8_cstr(cases[i].normal));
        }
    }
    // O que o popup deduz do link.
    CHECK_STR8(app_mat_deduce_type(S8("https://youtu.be/jdqhnVUvqOc")), S8("video"));
    CHECK_STR8(app_mat_deduce_type(S8("https://site.gov.br/lei.PDF?x=1")), S8("pdf"));
    CHECK_STR8(app_mat_deduce_type(S8("https://www.planalto.gov.br/lei.htm")), S8("outro"));
    CHECK_STR8(app_mat_deduce_type(S8("/home/dahaka/aula.mkv")), S8("video"));
    CHECK_STR8(app_mat_deduce_type(S8("C:\\Estudos\\mapa.xmind")), S8("outro"));
    CHECK_STR8(app_mat_deduce_type(S8("\\\\servidor\\a.pdf")), S8("pdf"));
    CHECK(app_mat_deduce_type(S8("lei.pdf")).len == 0); // nem link nem caminho completo
    CHECK_STR8(app_mat_domain(S8("https://www.planalto.gov.br:443/ccivil")), S8("planalto.gov.br"));
    CHECK_STR8(app_mat_file_name(S8("C:\\Estudos\\afo.pdf")), S8("afo.pdf"));
    // O link colado, normalizado (brain/API/banco-de-dados.md, "No app e na plataforma").
    CHECK_STR8(app_mat_normalize_link(arena, S8("\xC2\xA0 https://x.gov.br/a \xEF\xBB\xBF")),
               S8("https://x.gov.br/a"));
    CHECK_STR8(app_mat_normalize_link(
                   arena, S8("file:///home/dahaka/%C3%81rea%20de%20trabalho/Lei%2090.pdf")),
               S8("/home/dahaka/Área de trabalho/Lei 90.pdf"));
    CHECK_STR8(app_mat_normalize_link(arena, S8("file:///C:/Users/dahaka/apostila.pdf")),
               S8("C:/Users/dahaka/apostila.pdf"));
    CHECK_STR8(app_mat_normalize_link(arena, S8("file://localhost/tmp/a.pdf")), S8("/tmp/a.pdf"));
    CHECK_STR8(app_mat_normalize_link(arena, S8("file://servidor/pasta/a.pdf")),
               S8("file://servidor/pasta/a.pdf"));
    CHECK_STR8(app_mat_normalize_link(arena, S8("file:///tmp/%FF.pdf")), S8("file:///tmp/%FF.pdf"));
    CHECK_STR8(app_mat_normalize_link(arena, S8("www.planalto.gov.br")),
               S8("https://www.planalto.gov.br"));
    CHECK_STR8(app_mat_normalize_link(arena, S8("www.a b")), S8("www.a b"));
    CHECK_STR8(app_mat_deduce_type(S8("/home/aula.M4V")), S8("video"));
    arena_destroy(arena);
}

TEST(test_materiais_navigation)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    App *app = t.app;
    CHECK_EQ_INT(app->mat.overview.materia_count, 4);
    CHECK(app->mat.error.len == 0);
    Str8 ce = S8(TEST_CE);
    test_mat_open(&t, ce);
    test_frame(&t);
    CHECK_EQ_INT(test_mat_data(&t)->material_count, 13);
    CHECK(test_mat_data(&t)->group_count > 3);
    // Primeira visita com mais de 3 grupos: só o primeiro aberto.
    CHECK(mat_is_open(app, app->mat.last, app->mat.rows[0].group));
    u32 open = 0;
    for (u32 r = 0; r < app->mat.row_count; r++) {
        open +=
            app->mat.rows[r].material < 0 && mat_is_open(app, app->mat.last, app->mat.rows[r].group)
                ? 1u
                : 0u;
    }
    CHECK_EQ_INT(open, 1);
    // No Edital ela continua fechada: a matéria aberta em Materiais é da aba.
    CHECK(!app_materia_open(app, (i32) test_materia_index(&t, ce)));
    // Várias ao mesmo tempo (como no Edital): na lista, as setas andam entre os cartões e → abre
    // outra sem fechar a primeira.
    u32 ce_index = test_materia_index(&t, ce);
    ASSERT(ce_index != 1);
    test_frame(&t);
    ui_focus_set(app->ui, app->mat.card_ids[0], true);
    test_frame(&t);
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK(ui_focus_id(app->ui) == app->mat.card_ids[1]);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK(app->materias[1].mat_open && app->materias[ce_index].mat_open);
    CHECK_EQ_INT(app->mat.last, 1);
    // Ela abre no lugar: ↓ entra na primeira linha dela e ↑ volta ao cartão.
    test_frame(&t);
    test_key_frame(&t, KEY_DOWN, 0);
    i32 first = mat_row_step(app, 1, -1, 1);
    CHECK(first >= 0 && ui_focus_id(app->ui) == app->mat.rows[first].ids[APP_MAT_PART_ROW]);
    test_key_frame(&t, KEY_UP, 0);
    CHECK(ui_focus_id(app->ui) == app->mat.card_ids[1]);
    // Trocar de aba e voltar mantém as duas abertas.
    test_frame(&t);
    test_key_frame(&t, KEY_DIGIT_2, MOD_CTRL);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_EDITAL);
    test_key_frame(&t, KEY_DIGIT_5, MOD_CTRL);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_MATERIAIS);
    CHECK(app->materias[1].mat_open && app->materias[ce_index].mat_open);
    // ← no cartão fecha só a dele.
    test_frame(&t);
    ui_focus_set(app->ui, app->mat.card_ids[1], true);
    test_frame(&t);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK(!app->materias[1].mat_open && app->materias[ce_index].mat_open);
    test_app_free(&t);
}

// A linha de material na árvore semântica: o nome é o título (ele é desenhado à parte; antes, o
// nome era a duração da prévia, e um material sem duração ficava sem nome: o passeio achou, 27/11),
// e o Estudado de dentro é da linha. Nenhuma lacuna com a matéria aberta.
TEST(test_materiais_semantic)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    t.semantics = true;
    test_mat_open(&t, S8(TEST_CE));
    test_frame(&t);
    test_frame(&t);
    const Db_Material *m = nullptr;
    for (u32 r = 0; m == nullptr && r < t.app->mat.row_count; r++) {
        if (t.app->mat.rows[r].navigable) {
            m = mat_row_material(t.app, &t.app->mat.rows[r]); // nullptr num cabeçalho
        }
    }
    ASSERT(m != nullptr);
    // Um item da lista (a linha só ganha o foco; abrir é pelo Acessar).
    const UI_AccessNode *row = ui_access_find(t.app->ui, UI_ROLE_LISTITEM, m->title);
    CHECK(row != nullptr);
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(t.app->ui, &nodes);
    bool studied = false;
    for (u32 i = 0; row != nullptr && i < count; i++) {
        studied = studied ||
                  (nodes[i].role == UI_ROLE_CHECKBOX && str8_equal(nodes[i].name, S8("Estudado")) &&
                   nodes[i].parent != UINT32_MAX && &nodes[nodes[i].parent] == row);
    }
    CHECK(studied);
    CHECK_STR8(test_semantic_gaps(&t), S8(""));
    // Na janela estreita com zoom 2, o título de uma linha pode não caber (e não é desenhado): o
    // nome dela não depende disso (o passeio longo achou linhas de nota e de tópico sem nome
    // assim).
    app_set_zoom(t.app, 2.0f);
    for (u32 i = 0; i < 4; i++) {
        test_frame(&t);
    }
    CHECK_STR8(test_semantic_gaps(&t), S8(""));
    test_app_free(&t);
}

TEST(test_materiais_studied)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    App *app = t.app;
    Str8 lp = S8(TEST_LP);
    u32 index = test_materia_index(&t, lp);
    test_mat_open(&t, lp);
    test_frame(&t);
    // A matéria tem até 3 grupos: todos abertos na primeira visita.
    const App_MatRow *row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    ASSERT(row != nullptr && row->navigable);
    // Marcar grava no banco com o instante e muda a memória (matéria e resumo).
    test_click_id(&t, row->ids[APP_MAT_PART_STUDIED]);
    bool found = false;
    Db_Material saved = test_mat_in_db(&t, lp, S8(TEST_CRASE_KEY), &found);
    CHECK(found);
    CHECK_STR8(saved.studied_at, S8("2026-11-19 15:00:00"));
    CHECK_EQ_INT(test_mat_data(&t)->studied_count, 1);
    CHECK_EQ_INT(app_mat_summary(app, (i32) index)->studied, 1);
    CHECK(test_mat_material(&t, S8(TEST_CRASE_KEY))->studied_at.len > 0);
    // Desmarcar e marcar de novo em seguida devolve o instante antigo.
    t.local.minute = 1;
    row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    test_click_id(&t, row->ids[APP_MAT_PART_STUDIED]);
    saved = test_mat_in_db(&t, lp, S8(TEST_CRASE_KEY), &found);
    CHECK(saved.studied_at.len == 0 && test_mat_data(&t)->studied_count == 0);
    row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    test_click_id(&t, row->ids[APP_MAT_PART_STUDIED]);
    saved = test_mat_in_db(&t, lp, S8(TEST_CRASE_KEY), &found);
    CHECK_STR8(saved.studied_at, S8("2026-11-19 15:00:00"));
    // Pelo teclado: Espaço na linha marca e desmarca; → anda pelos controles; Enter acessa.
    row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    ui_focus_set(app->ui, row->ids[APP_MAT_PART_ROW], true);
    app->materias[index].mat_focus = row->ids[APP_MAT_PART_ROW];
    test_frame(&t);
    test_key_frame(&t, KEY_SPACE, 0);
    CHECK(test_mat_material(&t, S8(TEST_CRASE_KEY))->studied_at.len == 0);
    test_key_frame(&t, KEY_RIGHT, 0);
    row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    CHECK(ui_focus_id(app->ui) == row->ids[APP_MAT_PART_EDIT]);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK(ui_focus_id(app->ui) == row->ids[APP_MAT_PART_STUDIED]);
    test_key_frame(&t, KEY_SPACE, 0); // a UI aciona o controle
    test_frame(&t);
    CHECK(test_mat_material(&t, S8(TEST_CRASE_KEY))->studied_at.len > 0);
    test_key_frame(&t, KEY_RIGHT, 0);
    test_key_frame(&t, KEY_ENTER, 0); // Acessar: o pedido sai para a plataforma no quadro
    CHECK_STR8(t.output.open.target, S8("https://www.youtube.com/watch?v=5uMooAjtVis"));
    // A resposta "arquivo não encontrado" vira aviso.
    app->mat.open_name_len = 7;
    memcpy(app->mat.open_name, "afo.pdf", 7);
    App_FrameInput input = {.input = &t.input,
                            .display_scale = 1.0f,
                            .time_us = t.time_us,
                            .local = t.local,
                            .opened = {.id = app->mat.open_request, .status = APP_OPEN_NOT_FOUND},
                            .db_watched = true};
    app_frame(app, &input, t.target, &t.output);
    t.time_us += TEST_FRAME_US;
    CHECK_STR8(app->notice, S8("Arquivo não encontrado: afo.pdf"));
    // ← volta pelos controles até a linha; ← na linha vai ao cabeçalho do grupo.
    test_key_frame(&t, KEY_LEFT, 0);
    test_key_frame(&t, KEY_LEFT, 0);
    test_key_frame(&t, KEY_LEFT, 0);
    row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    CHECK(ui_focus_id(app->ui) == row->ids[APP_MAT_PART_ROW]);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK(ui_focus_id(app->ui) == row->group);
    // app_edit_material (capturas): o Editar do material abre no quadro seguinte.
    app_edit_material(app, S8(TEST_CRASE_KEY));
    test_frame(&t);
    CHECK(app->mat.popup.modal.open && app->mat.popup.editing);
    CHECK_STR8(ui_text_edit_text(&app->mat.popup.name), S8("Crase: as 6 regras mais cobradas"));
    test_app_free(&t);
}

// O material que o dono marca como estudado conclui o bloco de teoria, e o banco dá o tópico por
// estudado (migração 64): o edital em memória é relido sem reabrir o app (app_wrote_edital).
// Desmarcado, o bloco reabre e a marca do plano sai.
TEST(test_marks_by_plan)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    const char *plan =
        "{\"formato\": \"concurseiro-cronograma\", \"versao\": 1, \"plano\": {\"chave\": "
        "\"crase\", \"autor\": \"claude\", \"escrito_em\": \"2026-11-19 14:10:00\"}, \"dias\": "
        "[{\"data\": \"2026-11-19\", \"blocos\": [{\"chave\": \"lp-crase\", \"tipo\": "
        "\"teoria\", \"titulo\": \"Crase\", \"minutos\": 40, \"edital\": [\"" TEST_LP
        "/concordancia-regencia-crase/crase\"], \"materiais\": [\"" TEST_CRASE_KEY "\"]}]}]}";
    Str8 error = {0};
    bool ok = db_import_cronograma(t.db, t.arena, str8_cstr(plan), S8("2026-11-19 14:20:00"),
                                   nullptr, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
        test_app_free(&t);
        return;
    }
    // O app lê agora o diário da importação (do agente): o que vem depois é só a gravação do dono.
    t.app->journal_pending = true;
    t.app->poll_due = true;
    test_frame(&t);
    Str8 crase = S8(TEST_LP "/concordancia-regencia-crase/crase");
    CHECK(!test_item(&t, crase)->done);
    test_mat_open(&t, S8(TEST_LP));
    test_frame(&t);
    const App_MatRow *row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    ASSERT(row != nullptr && row->navigable);
    test_click_id(&t, row->ids[APP_MAT_PART_STUDIED]);
    test_frame(&t);
    test_frame(&t);
    CHECK(test_item(&t, crase)->done);
    CHECK_STR8(test_item(&t, crase)->done_on, S8("2026-11-19"));
    row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    test_click_id(&t, row->ids[APP_MAT_PART_STUDIED]);
    test_frame(&t);
    test_frame(&t);
    CHECK(!test_item(&t, crase)->done);
    test_app_free(&t);
}

// O material feito pelo agente abre na versão do tema do app (app_mat_own_file): no escuro, o
// <nome>.escuro.pdf; no claro, o <nome>.pdf; com só uma das duas, ela; sem nenhuma, a do link.
TEST(test_materiais_proprio_tema)
{
    Arena *arena = arena_create(MB(1));
    Str8 error = {0};
    Str8 folder = test_temp_db(arena, "proprio-tema");
    Str8 shelf =
        str8_fmt(arena, "%.*s/brain/materiais", (int) folder.len, (const char *) folder.data);
    CHECK(file_make_dirs(arena, shelf, &error));
    Str8 light = str8_fmt(arena, "%.*s/x.pdf", (int) shelf.len, (const char *) shelf.data);
    Str8 dark = str8_fmt(arena, "%.*s/x.escuro.pdf", (int) shelf.len, (const char *) shelf.data);
    Str8 link = S8("materiais/x.pdf");
    // Nenhuma: a do link, para o aviso dizer o nome.
    CHECK_STR8(app_mat_own_file(arena, folder, link, true), light);
    // Só a clara: ela, nos dois temas.
    CHECK(file_write_atomic(arena, light, S8("%PDF-"), &error));
    CHECK_STR8(app_mat_own_file(arena, folder, link, true), light);
    CHECK_STR8(app_mat_own_file(arena, folder, link, false), light);
    // As duas: a do tema.
    CHECK(file_write_atomic(arena, dark, S8("%PDF-"), &error));
    CHECK_STR8(app_mat_own_file(arena, folder, link, true), dark);
    CHECK_STR8(app_mat_own_file(arena, folder, link, false), light);
    // Só a escura: ela, nos dois temas.
    CHECK(file_delete(arena, light, &error));
    CHECK_STR8(app_mat_own_file(arena, folder, link, false), dark);
    CHECK(file_delete(arena, dark, &error));
    CHECK(file_remove_dir(arena, shelf, &error));
    CHECK(file_remove_dir(
        arena, str8_fmt(arena, "%.*s/brain", (int) folder.len, (const char *) folder.data),
        &error));
    CHECK(file_remove_dir(arena, folder, &error));
    arena_destroy(arena);
}

TEST(test_materiais_popup)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    App *app = t.app;
    App_MatPopup *popup = &app->mat.popup;
    Str8 ce = S8(TEST_CE);
    test_mat_open(&t, ce);
    test_frame(&t);
    u32 before = test_mat_data(&t)->material_count;

    // N abre o Cadastrar, com o tópico na matéria e o foco no link.
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    CHECK(popup->modal.open && !popup->editing);
    CHECK(popup->topic.selected >= 0 &&
          str8_equal(app->mat.topic_items[popup->topic.selected]->key, ce));
    CHECK(ui_text_focused(app->ui));
    // Salvar vazio: erros por campo, nada gravado, o popup continua.
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    CHECK_STR8(popup->errors[APP_MAT_FIELD_TYPE], S8(MAT_ERROR_TYPE));
    CHECK_STR8(popup->errors[APP_MAT_FIELD_LINK], S8(MAT_ERROR_LINK));
    CHECK_STR8(popup->errors[APP_MAT_FIELD_NAME], S8(MAT_ERROR_NAME));
    CHECK(popup->modal.open);
    // O foco foi ao primeiro inválido (o Tipo); Tab leva ao link. 200 ms depois da última tecla, o
    // tipo é deduzido (PDF) e o domínio aparece.
    test_key_frame(&t, KEY_TAB, 0);
    test_type(&t, "https://www.planalto.gov.br/manual.pdf");
    CHECK(popup->errors[APP_MAT_FIELD_LINK].len == 0); // o erro some quando o campo muda
    t.time_us += 250000u;
    test_frame(&t);
    CHECK_EQ_INT(popup->link_state, APP_MAT_LINK_WEB);
    CHECK_STR8(popup->domain, S8("planalto.gov.br"));
    CHECK_STR8(app->mat.overview.types[popup->type].key, S8("pdf"));
    // Duração ilegível: erro ao salvar; o nome e a duração vêm pelo Tab.
    test_key_frame(&t, KEY_TAB, 0); // Escolher arquivo…
    test_key_frame(&t, KEY_TAB, 0); // Nome
    test_type(&t, "  Manual de redação  ");
    test_key_frame(&t, KEY_TAB, 0); // Tópico
    test_key_frame(&t, KEY_TAB, 0); // Duração
    test_type(&t, "abc");
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t);
    CHECK_STR8(popup->errors[APP_MAT_FIELD_DURATION], S8(MAT_ERROR_DURATION));
    CHECK(popup->modal.open && test_mat_data(&t)->material_count == before);
    // Corrigida (sair do campo normaliza), salva: grava como do dono e mostra na tela.
    test_key(&t, KEY_A, MOD_CTRL);
    test_type(&t, "1h 20");
    test_key_frame(&t, KEY_TAB, 0);
    CHECK_STR8(ui_text_edit_text(&popup->duration), S8("1 h 20 min"));
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    test_frame(&t);
    CHECK(!popup->modal.open);
    CHECK_EQ_INT(test_mat_data(&t)->material_count, before + 1u);
    const Db_Material *created = nullptr;
    for (u32 r = 0; r < app->mat.row_count && created == nullptr; r++) {
        const Db_Material *m = mat_row_material(app, &app->mat.rows[r]);
        if (m != nullptr && str8_equal(m->title, S8("Manual de redação"))) {
            created = m;
        }
    }
    ASSERT(created != nullptr);
    CHECK(str8_starts_with(created->key, S8("dono-20261119-150000")));
    CHECK_STR8(created->author, S8("dono"));
    CHECK_STR8(created->type, S8("pdf"));
    CHECK_EQ_INT(created->seconds, 4800);
    // O material criado ganha o foco (o popup foi usado pelo teclado).
    const App_MatRow *row = test_mat_row(&t, created->key);
    CHECK(row != nullptr && ui_focus_id(app->ui) == row->ids[APP_MAT_PART_ROW]);

    // E edita o material em foco: o nome muda e o conteúdo passa a ser do dono.
    Str8 key = str8_copy(t.arena, S8("ce-principios-video"));
    row = test_mat_row(&t, key);
    ASSERT(row != nullptr);
    UI_Id row_id = row->ids[APP_MAT_PART_ROW];
    ui_focus_set(app->ui, row_id, true);
    app->materias[app->mat.last].mat_focus = row_id;
    test_frame(&t);
    test_key_frame(&t, KEY_E, 0);
    test_frame(&t);
    CHECK(popup->modal.open && popup->editing);
    CHECK_STR8(app->mat.overview.types[popup->type].key, S8("video"));
    // Sem mudança, Esc fecha, e o foco (visível) volta à linha que abriu: as setas seguem dela.
    // Assim também com o N (Cadastrar com o tópico da linha).
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(!popup->modal.open && ui_focus_id(app->ui) == row_id);
    CHECK(ui_signal(app->ui, row_id).focus_visible);
    test_settle(&t, 60);
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK(ui_focus_id(app->ui) != row_id && ui_focus_id(app->ui) != 0);
    test_key_frame(&t, KEY_UP, 0);
    CHECK(ui_focus_id(app->ui) == row_id);
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    CHECK(popup->modal.open && !popup->editing);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(!popup->modal.open && ui_focus_id(app->ui) == row_id);
    test_settle(&t, 60);
    // Com mudança, Esc pede confirmação no rodapé; Esc de novo volta à edição no campo em que se
    // digitava, com o cursor onde estava: o texto continua (nada se perde, nada salva sozinho).
    test_key_frame(&t, KEY_E, 0);
    test_frame(&t);
    test_key(&t, KEY_A, MOD_CTRL);
    test_type(&t, "Princípios");
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(popup->modal.open && popup->confirm);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(popup->modal.open && !popup->confirm && ui_text_focused(app->ui));
    test_type(&t, " (resumo");
    CHECK_STR8(ui_text_edit_text(&popup->name), S8("Princípios (resumo"));
    // Enter em "Continuar editando" (com o foco, depois da troca do rodapé) faz o mesmo.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_settle(&t, 60);
    CHECK(popup->confirm);
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t);
    CHECK(popup->modal.open && !popup->confirm && ui_text_focused(app->ui));
    test_type(&t, ")");
    CHECK_STR8(ui_text_edit_text(&popup->name), S8("Princípios (resumo)"));
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    CHECK(!popup->modal.open);
    bool found = false;
    Db_Material edited = test_mat_in_db(&t, ce, key, &found);
    CHECK(found);
    CHECK_STR8(edited.title, S8("Princípios (resumo)"));
    CHECK_STR8(edited.author, S8("dono"));

    // Excluir (pelo popup) e desfazer pelo aviso ou Ctrl+Z.
    u32 alive = test_mat_data(&t)->material_count;
    CHECK(app_mat_delete(app, key, (Str8) {0}));
    test_frame(&t);
    (void) test_mat_in_db(&t, ce, key, &found);
    CHECK(!found);
    CHECK_EQ_INT(test_mat_data(&t)->material_count, alive - 1u);
    CHECK(!test_mat_row(&t, key)->navigable);
    CHECK_STR8(app->notice, S8("Material excluído"));
    CHECK(app->notice_undo);
    test_key_frame(&t, KEY_Z, MOD_CTRL);
    test_frame(&t);
    (void) test_mat_in_db(&t, ce, key, &found);
    CHECK(found && test_mat_data(&t)->material_count == alive);
    CHECK(test_mat_row(&t, key)->navigable);
    CHECK(app->notice.len == 0);
    // Depois dos 5 s, não há o que desfazer.
    CHECK(app_mat_delete(app, key, (Str8) {0}));
    t.time_us += 6000000u;
    test_frame(&t);
    test_key_frame(&t, KEY_Z, MOD_CTRL);
    (void) test_mat_in_db(&t, ce, key, &found);
    CHECK(!found);
    test_app_free(&t);
}

// A miniatura sob demanda: a carga da matéria traz só o tamanho dela (nenhum byte de JPEG fica
// na memória da lista); a linha construída pede, o passo de dados seguinte lê do banco e
// decodifica no tamanho do desenho, e daí em diante ela vem do cache de imagens, sem banco.
TEST(test_materiais_miniatura_sob_demanda)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    App *app = t.app;
    Str8 error = {0};
    CHECK(db_youtube_store(t.db, t.arena, S8(TEST_CRASE_VIDEO), DB_YOUTUBE_IMAGE, DB_FETCH_OK,
                           str8(TEST_MQ_CRASE, sizeof(TEST_MQ_CRASE)), S8("2026-11-19 15:00:00"),
                           &error));
    app_wrote(app, DB_DOMAIN_MATERIAL, -1);
    test_frame(&t);
    test_mat_open(&t, S8(TEST_LP));
    (void) test_settle(&t, 200);
    const Db_Material *crase = nullptr;
    Db_MaterialMateria *data = test_mat_data(&t);
    for (u32 g = 0; g < data->group_count; g++) {
        for (u32 i = 0; i < data->groups[g].material_count; i++) {
            const Db_Material *m = &data->groups[g].materials[i];
            CHECK_EQ_INT(m->thumbnail.len, 0); // a lista nunca traz os bytes
            if (str8_equal(m->youtube, S8(TEST_CRASE_VIDEO))) {
                crase = m;
            }
        }
    }
    CHECK(crase != nullptr && crase->thumbnail_size == sizeof(TEST_MQ_CRASE));
    // A linha dela foi construída e a miniatura está no cache, já decodificada.
    CHECK_EQ_INT(app->mat.thumb_count, 0);
    i32 w = ui_px_size(app->ui, MAT_PREVIEW_WIDTH);
    i32 h = ui_px_size(app->ui, MAT_PREVIEW_HEIGHT);
    Bitmap image = {0};
    Str8 key = app_mat_thumb_key(app->frame_arena, S8(TEST_CRASE_VIDEO), crase->thumbnail_size);
    CHECK(app_image_cached(app, key, w, h, &image) && image.pixels != nullptr);
    // Parada, a tela não lê de novo nem decodifica.
    u32 decoded = app->images.decoded;
    for (u32 i = 0; i < 5; i++) {
        test_frame(&t);
    }
    CHECK_EQ_INT(app->images.decoded, decoded);
    CHECK_EQ_INT(app->mat.thumb_count, 0);
    test_app_free(&t);
}

TEST(test_materiais_youtube)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    App *app = t.app;
    // Ao abrir, a fila pede o oEmbed e a miniatura dos vídeos (pelo id, não pelo link).
    CHECK(test_net_asked(
        &t,
        "oembed?format=json&url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3D" TEST_CRASE_VIDEO));
    CHECK(test_net_asked(&t, "i.ytimg.com/vi/" TEST_CRASE_VIDEO "/mqdefault.jpg"));
    u32 asked = t.output.fetch_count;
    CHECK(asked > 2 && asked <= APP_FETCH_MAX_PENDING - APP_MAT_POPUP_SLOTS);
    // Primeiro a aula de crase chega inteira; depois, o resto falha sem rede.
    Test_NetRule crase_ok[] = {
        {"v%3D" TEST_CRASE_VIDEO, APP_FETCH_OK, 200,
         str8(TEST_OEMBED_CRASE, sizeof(TEST_OEMBED_CRASE))},
        {TEST_CRASE_VIDEO "/mqdefault", APP_FETCH_OK, 200,
         str8(TEST_MQ_CRASE, sizeof(TEST_MQ_CRASE))},
    };
    CHECK_EQ_INT(test_net_answer(&t, crase_ok, ARRAY_COUNT(crase_ok)), 2);
    test_frame(&t);
    Db_YoutubeCache crase = test_youtube(&t, TEST_CRASE_VIDEO);
    CHECK(crase.data == DB_YOUTUBE_OK && crase.image == DB_YOUTUBE_OK);
    CHECK_STR8(crase.channel, S8("Prof. Álvaro Ferreira"));
    CHECK(crase.thumbnail.len == sizeof(TEST_MQ_CRASE));
    Test_NetRule offline_all[] = {{"https://", APP_FETCH_OFFLINE, 0, {0}}};
    CHECK(test_net_answer(&t, offline_all, ARRAY_COUNT(offline_all)) > 0);
    test_frame(&t);
    // O que já veio nunca é pedido de novo; o que falhou fica adiado (o app dorme até lá).
    CHECK(!test_net_asked(&t, TEST_CRASE_VIDEO) && !test_net_asked(&t, "4pmxaESSBKw"));
    CHECK(app->mat.queue_wake_us > t.time_us && app->mat.offline);
    // Os que nunca foram tentados saem quando houver vaga (na ordem dos ids); sem rede também.
    for (u32 round = 0; round < 4 && t.request_count > 0; round++) {
        (void) test_net_answer(&t, offline_all, ARRAY_COUNT(offline_all));
        test_frame(&t);
    }
    CHECK_EQ_INT(t.request_count, 0);
    CHECK(app->mat.offline && app->mat.queue_wake_us > t.time_us);
    for (u32 i = 0; i < 5; i++) {
        test_frame(&t);
        CHECK(t.output.fetch_count == 0); // nada em laço
    }
    CHECK_EQ_INT(app->io.pending_count, 0);
    // A rede volta (o popup busca um vídeo já adiado, na hora, e recebe resposta): os adiados vão
    // já, sem esperar o intervalo.
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    test_push(&t,
              (InputEvent) {.kind = INPUT_EVENT_PASTE, .text = S8("https://youtu.be/KlWYfDPJpGQ")});
    test_frame(&t);
    // A construção só anotou; o passo de dados lê o cache do vídeo no começo do quadro seguinte.
    CHECK(app->mat.popup.video_due && t.output.fetch_count == 0);
    test_frame(&t);
    CHECK(!app->mat.popup.video_due);
    CHECK_EQ_INT(app->mat.popup.link_state, APP_MAT_LINK_SEARCHING);
    CHECK(test_net_asked(&t, "v%3DKlWYfDPJpGQ") && test_net_asked(&t, "KlWYfDPJpGQ/mqdefault"));
    // A miniatura 404 (mqdefault) leva à hqdefault; o oEmbed 404 é "o YouTube não tem". Uma
    // resposta HTTP depois da falta de rede antecipa os adiados, sem esperar o intervalo.
    Test_NetRule missing[] = {
        {"defaul", APP_FETCH_OK, 404, S8("nada")},
        {"oembed", APP_FETCH_OK, 404, S8("Not Found")},
    };
    CHECK(test_net_answer(&t, missing, ARRAY_COUNT(missing)) == 2);
    test_frame(&t);
    CHECK(!app->mat.offline);
    CHECK_EQ_INT(app->mat.popup.link_state, APP_MAT_LINK_SEARCHING); // ainda a hqdefault
    CHECK(test_net_asked(&t, "4pmxaESSBKw"));                        // adiado, antecipado
    Db_YoutubeCache gone = test_youtube(&t, "KlWYfDPJpGQ");
    CHECK(gone.data == DB_YOUTUBE_MISSING && gone.image == DB_YOUTUBE_PENDING);
    CHECK(test_net_asked(&t, "KlWYfDPJpGQ/hqdefault.jpg"));
    Test_NetRule hq_missing[] = {{"KlWYfDPJpGQ/hqdefault", APP_FETCH_OK, 404, S8("nada")}};
    (void) test_net_answer(&t, hq_missing, ARRAY_COUNT(hq_missing));
    test_frame(&t);
    CHECK_EQ_INT(app->mat.popup.link_state, APP_MAT_LINK_MISSING);
    mat_popup_close(app);
    // Tudo respondido com 404: nada fica a buscar, e a fila não pede de novo o que o YouTube
    // não tem (nem muito depois): nada de laço, nada de despertar.
    for (u32 round = 0; round < 16 && t.request_count > 0; round++) {
        (void) test_net_answer(&t, missing, ARRAY_COUNT(missing));
        test_frame(&t);
    }
    CHECK_EQ_INT(t.output.fetch_count, 0);
    CHECK_EQ_INT(app->io.pending_count, 0);
    t.local.hour = 23;
    t.time_us += (u64) 8 * 3600 * APP_MICROSECONDS;
    app->mat.queue_due = true;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.output.fetch_count, 0);
    CHECK(app->mat.queue_wake_us == 0);
    gone = test_youtube(&t, "KlWYfDPJpGQ");
    CHECK(gone.data == DB_YOUTUBE_MISSING && gone.image == DB_YOUTUBE_MISSING);
    crase = test_youtube(&t, TEST_CRASE_VIDEO);
    CHECK(crase.data == DB_YOUTUBE_OK && crase.image == DB_YOUTUBE_OK); // o que já veio fica

    // O popup: um vídeo já no cache aparece na hora (miniatura, canal, o nome vazio recebe o
    // título), sem pedido de rede.
    test_mat_open(&t, S8(TEST_LP));
    test_frame(&t);
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_PASTE,
                                .text = S8("https://youtu.be/" TEST_CRASE_VIDEO)});
    test_frame(&t);
    test_frame(&t);
    App_MatPopup *popup = &app->mat.popup;
    CHECK_EQ_INT(popup->link_state, APP_MAT_LINK_YOUTUBE);
    CHECK_STR8(popup->channel, S8("Prof. Álvaro Ferreira"));
    CHECK(popup->thumbnail.len > 0 && t.output.fetch_count == 0);
    CHECK(str8_starts_with(ui_text_edit_text(&popup->name), S8("CRASE - As 6 regras")));
    CHECK(popup->name_auto); // o rótulo diz "do YouTube, editável"
    CHECK_STR8(app->mat.overview.types[popup->type].key, S8("video"));
    // Outro tipo num link do YouTube volta a Vídeo e diz por quê.
    popup->focus_field = APP_MAT_FIELD_TYPE + 1u;
    test_frame(&t);
    test_key_frame(&t, KEY_RIGHT, 0);
    test_frame(&t);
    CHECK_STR8(app->mat.overview.types[popup->type].key, S8("video"));
    CHECK_STR8(popup->type_note, S8("Links do YouTube usam o tipo Vídeo."));
    CHECK_EQ_INT(popup->errors[APP_MAT_FIELD_TYPE].len, 0); // um aviso: não impede salvar
    popup->focus_field = APP_MAT_FIELD_LINK + 1u; // o foco volta ao link, para o resto do teste
    test_frame(&t);
    // Um vídeo novo: busca na hora; sem rede, o estado diz e o material é salvo assim mesmo.
    test_key(&t, KEY_A, MOD_CTRL);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_PASTE,
                                .text = S8("https://www.youtube.com/watch?v=CJCksN6jzFI")});
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(popup->link_state, APP_MAT_LINK_SEARCHING);
    CHECK(test_net_asked(&t, "v%3DCJCksN6jzFI") && test_net_asked(&t, "CJCksN6jzFI/mqdefault"));
    Test_NetRule offline[] = {{"CJCksN6jzFI", APP_FETCH_OFFLINE, 0, {0}}};
    (void) test_net_answer(&t, offline, ARRAY_COUNT(offline));
    test_frame(&t);
    CHECK_EQ_INT(popup->link_state, APP_MAT_LINK_OFFLINE);
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    CHECK(!popup->modal.open);
    Db_YoutubeCache fresh = test_youtube(&t, "CJCksN6jzFI");
    CHECK(fresh.found && fresh.data == DB_YOUTUBE_PENDING);
    test_app_free(&t);
}

// Um portal de rede (Wi-Fi de hotel) responde 200 com HTML a tudo, com o popup aberto num vídeo
// novo: o oEmbed e a miniatura são pedidos uma vez cada, gravados como falha (adiados), o popup
// não pede de novo a cada resposta (seria um laço na velocidade da rede) e diz que não conseguiu
// consultar (não "sem conexão").
// O prompt de configuração do agente (Configurações › Copiar instruções): o aviso para um chat da
// web vem antes de tudo, e os passos levam os caminhos de verdade (a ferramenta, o banco, o brain).
TEST(test_prompt_configuracao)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    Str8 prompt = str8_copy(t.arena, app_assistant_prompt(t.app));
    Str8 web = S8("Se você é um chat no navegador ou num aplicativo de conversa");
    Str8 steps = S8("Os passos\n");
    CHECK(
        str8_starts_with(prompt, S8("Instruções de configuração do assistente de IA do MentorIA")));
    CHECK(test_contains(prompt, web) && test_contains(prompt, steps));
    CHECK(str8_find(prompt, web, 0) < str8_find(prompt, steps, 0));
    CHECK(test_contains(prompt, S8("Configurações › Agente de IA, clicar em Copiar instruções")));
    Str8 tool = app_assistant_tool(t.arena);
    Str8 registrar =
        str8_fmt(t.arena, "\"%.*s\" agente registrar --banco \"%.*s\"", (int) tool.len, tool.data,
                 (int) db_file(t.db, t.arena).len, db_file(t.db, t.arena).data);
    CHECK(test_contains(prompt, registrar));
    CHECK(test_contains(prompt, S8("O Gemini CLI não tem nível de esforço")));
    CHECK(test_contains(prompt, S8("Se um passo falhar, não contorne")));
    CHECK(!test_contains(prompt, S8("%")) && !test_contains(prompt, S8("(null)")));
    test_app_free(&t);
}

// A busca de atualizações (app_atualizacao.c): a versão "X.Y.Z", a etiqueta do release na resposta
// da API do GitHub e a comparação.
TEST(test_atualizacao_versoes)
{
    u32 v[3] = {0};
    CHECK(app_version_parse(S8("0.2.0"), v) && v[0] == 0 && v[1] == 2 && v[2] == 0);
    CHECK(app_version_parse(S8("10.20.300"), v) && v[0] == 10 && v[1] == 20 && v[2] == 300);
    CHECK(app_version_parse(S8(MENTORIA_VERSAO), v)); // o build.sh só aceita X.Y.Z
    const char *invalid[] = {"",       "1",          "1.2",           "1.2.",   "1.2.3.4",
                             "v1.2.3", "1.2.3-rc.1", "1..3",          " 1.2.3", "1.2.x",
                             "-1.2.3", "1.2.3 ",     "1234567890.0.0"};
    for (u32 i = 0; i < ARRAY_COUNT(invalid); i++) {
        CHECK(!app_version_parse(str8_cstr(invalid[i]), v));
    }
    const u32 a[3] = {0, 9, 9};
    const u32 b[3] = {0, 10, 0};
    const u32 c[3] = {1, 0, 0};
    CHECK(app_version_compare(a, b) < 0 && app_version_compare(b, a) > 0);
    CHECK(app_version_compare(b, c) < 0 && app_version_compare(a, a) == 0);
    // A etiqueta: com ou sem espaços; a de um texto (as aspas escapadas) não conta.
    CHECK(app_update_tag(S8("{\"url\":\"x\",\"tag_name\": \"v1.4.2\",\"name\":\"MentorIA\"}"), v) &&
          v[0] == 1 && v[1] == 4 && v[2] == 2);
    CHECK(app_update_tag(S8("{\"body\":\"o \\\"tag_name\\\":\\\"v9.9.9\\\"\",\n"
                            "  \"tag_name\" :\n  \"v1.0.0\"}"),
                         v) &&
          v[0] == 1 && v[1] == 0);
    const char *refused[] = {
        "{\"tag_name\":\"1.0.0\"}",       // sem o v
        "{\"tag_name\":\"v1.0.0-rc.1\"}", // pré-lançamento
        "{\"tag_name\":\"v1.0\"}",
        "{\"tag_name\":1}",
        "{\"tag_name\":\"v1.0.0", // cortada
        "{\"tag_name\":",
        "{\"message\":\"Not Found\"}",
        "",
    };
    for (u32 i = 0; i < ARRAY_COUNT(refused); i++) {
        CHECK(!app_update_tag(str8_cstr(refused[i]), v));
    }
}

// Quantas notificações da versão nova estão na lista.
static u32 test_update_notices(const App *app)
{
    u32 count = 0;
    for (u32 i = 0; i < app->notifs.count; i++) {
        count += app->notifs.items[i].update ? 1u : 0u;
    }
    return count;
}

// A busca de verdade: só com a plataforma de rede, depois da abertura e uma vez por dia; a versão
// nova aparece no rodapé do menu e numa notificação; desligada em Configurações, nada sai.
TEST(test_atualizacao_busca)
{
    static const char URL[] = "https://api.github.com/repos/dahaka637/mentoria/releases/latest";
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.semantics = true;
    App *app = t.app;
    test_frame(&t);
    test_frame(&t);
    CHECK(!test_net_asked(&t, URL)); // sem App_Config.updates (as capturas, os testes), nunca
    app->update.enabled = true;
    test_frame(&t);
    CHECK(!test_net_asked(&t, URL)); // não disputa a abertura
    CHECK(t.output.wake_at_us != 0 && t.output.wake_at_us <= t.time_us + APP_UPDATE_FIRST_US);
    t.time_us += APP_UPDATE_FIRST_US;
    test_frame(&t);
    CHECK(test_net_asked(&t, URL));
    test_frame(&t);
    CHECK(!test_net_asked(&t, URL)); // um pedido só, esperando a resposta
    // Sem rede: tenta de novo dali a uma hora.
    Test_NetRule offline[] = {{"api.github.com", APP_FETCH_OFFLINE, 0, {0}}};
    CHECK_EQ_INT(test_net_answer(&t, offline, ARRAY_COUNT(offline)), 1);
    test_frame(&t);
    CHECK(!app->update.available && app->update.next_us > t.time_us + APP_UPDATE_FIRST_US &&
          app->update.next_us <= t.time_us + APP_UPDATE_RETRY_US);
    // A publicada é esta mesma: nada aparece, e a próxima é dali a um dia.
    t.time_us = app->update.next_us;
    test_frame(&t);
    CHECK(test_net_asked(&t, URL));
    Test_NetRule same[] = {
        {"api.github.com", APP_FETCH_OK, 200, S8("{\"tag_name\":\"v" MENTORIA_VERSAO "\"}")}};
    CHECK_EQ_INT(test_net_answer(&t, same, ARRAY_COUNT(same)), 1);
    test_frame(&t);
    CHECK(!app->update.available && app->update.next_us > t.time_us + APP_UPDATE_RETRY_US);
    CHECK_EQ_INT(test_update_notices(app), 0);
    // Uma mais nova: o link no rodapé do menu e a notificação, uma vez por versão.
    t.time_us = app->update.next_us;
    test_frame(&t);
    Test_NetRule newer[] = {{"api.github.com", APP_FETCH_OK, 200,
                             S8("{\"url\":\"x\",\"tag_name\":\"v999.0.0\",\"draft\":false}")}};
    CHECK_EQ_INT(test_net_answer(&t, newer, ARRAY_COUNT(newer)), 1);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->update.available && app->update.latest[0] == 999);
    CHECK_EQ_INT(test_update_notices(app), 1);
    CHECK(test_semantic_find(&t, UI_ROLE_LINK, "Versão 999.0.0 disponível") != nullptr);
    i64 pushed = app->notifs.next_system; // as do sistema descem a partir dele
    t.time_us = app->update.next_us;
    test_frame(&t);
    CHECK_EQ_INT(test_net_answer(&t, newer, ARRAY_COUNT(newer)), 1);
    test_frame(&t);
    CHECK(app->notifs.next_system == pushed); // a mesma versão não avisa de novo
    // Desligada em Configurações: o link some, nada sai e a escolha fica no banco.
    app_set_screen(app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    test_frame(&t);
    CHECK(test_semantic_find(&t, UI_ROLE_SWITCH, "Procurar atualizações") != nullptr);
    app->state.skip_updates = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(test_semantic_find(&t, UI_ROLE_LINK, "Versão 999.0.0 disponível") == nullptr);
    t.time_us = app->update.next_us + APP_UPDATE_EVERY_US;
    test_frame(&t);
    CHECK(!test_net_asked(&t, URL));
    Str8 value = {0};
    Str8 error = {0};
    CHECK(db_get_setting(t.db, t.arena, S8("procurar_atualizacoes"), &value, &error));
    CHECK_STR8(value, S8("0"));
    test_app_free(&t);
}

// O relato da atualização automática da abertura (app_update_report): instalada sozinha, a
// notificação diz só a versão e que os dados ficaram (sucinta: o que mudou fica na página, pelo
// botão); desfeita, ela avisa que a versão não abriu. Em Configurações, um interruptor só, o
// "Procurar atualizações", procura e instala.
TEST(test_atualizacao_relato)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.semantics = true;
    App *app = t.app;
    test_frame(&t);
    u32 before = app->notifs.count;
    app_update_report(app, S8("0.0.1"), (Str8) {0});
    test_frame(&t);
    CHECK_EQ_INT(app->notifs.count, before + 1u);
    App_Notif *n = &app->notifs.items[app->notifs.count - 1u];
    CHECK(n->update && n->kind == APP_NOTIF_SUCCESS);
    CHECK_STR8(str8(n->title, n->title_len),
               S8("O MentorIA foi atualizado para a " MENTORIA_VERSAO));
    CHECK_STR8(str8(n->text, n->text_len), S8("Seus dados continuam como estavam."));
    CHECK_STR8(str8(n->label, n->label_len), S8("Ver o que mudou"));
    // A versão que segue baixando em segundo plano: o aviso dela diz que entra na próxima abertura.
    app_update_pending(app, S8("998.0.0"));
    u32 pending[3] = {998, 0, 0};
    app_update_found(app, pending);
    n = &app->notifs.items[app->notifs.count - 1u];
    CHECK_STR8(str8(n->text, n->text_len),
               S8("Ela está sendo baixada e entra sozinha na próxima vez que o MentorIA abrir."));
    app->update.pending = false;
    app_update_report(app, (Str8) {0}, S8("9.9.9"));
    test_frame(&t);
    n = &app->notifs.items[app->notifs.count - 1u];
    CHECK(n->kind == APP_NOTIF_WARNING && n->update);
    CHECK_STR8(str8(n->title, n->title_len), S8("A atualização para a 9.9.9 foi desfeita"));
    app_set_screen(app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    test_frame(&t);
    CHECK(test_semantic_find(&t, UI_ROLE_SWITCH, "Procurar atualizações") != nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_SWITCH, "Instalar as versões novas sozinho") == nullptr);
    // A instalação numa pasta protegida: o aviso da versão nova diz por que ela não vem sozinha e
    // como instalar na pasta do usuário (no Windows, pelo instalador; no Linux, de novo sem sudo).
    app->state.skip_updates = false;
    app_update_protected(app, S8("C:\\Program Files\\MentorIA"),
                         S8("C:\\Users\\voce\\AppData\\Local\\Programs\\MentorIA"), true);
    Str8 warning = app_update_protected_text(t.arena, &app->update);
    CHECK(str8_find(warning, S8("C:\\Program Files\\MentorIA"), 0) < warning.len);
    CHECK(str8_find(warning, S8("pelo instalador do GitHub, que o põe em C:\\Users"), 0) <
          warning.len);
    u32 latest[3] = {999, 0, 0};
    app_update_found(app, latest);
    n = &app->notifs.items[app->notifs.count - 1u];
    CHECK(str8_starts_with(str8(n->text, n->text_len), S8("O MentorIA está em C:\\Program Files")));
    app_update_protected(app, S8("/usr/local"), S8("/home/voce/.local"), false);
    warning = app_update_protected_text(t.arena, &app->update);
    CHECK(str8_find(warning, S8("instalado para todos os usuários"), 0) < warning.len);
    test_app_free(&t);
}

TEST(test_materiais_youtube_portal)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    Test_NetRule offline_all[] = {{"https://", APP_FETCH_OFFLINE, 0, {0}}};
    for (u32 round = 0; round < 8 && t.request_count > 0; round++) {
        (void) test_net_answer(&t, offline_all, ARRAY_COUNT(offline_all)); // a fila da abertura
        test_frame(&t);
    }
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_PASTE,
                                .text = S8("https://www.youtube.com/watch?v=CJCksN6jzFI")});
    test_frame(&t);
    CHECK_EQ_INT(t.app->mat.popup.link_state, APP_MAT_LINK_SEARCHING);
    Test_NetRule portal[] = {
        {"CJCksN6jzFI", APP_FETCH_OK, 200, S8("<html><body>Entre no Wi-Fi</body></html>")},
    };
    u32 answered = 0;
    for (u32 round = 0; round < 20; round++) {
        answered += test_net_answer(&t, portal, ARRAY_COUNT(portal));
        test_frame(&t);
    }
    CHECK_EQ_INT(answered, 2);
    Db_YoutubeCache cache = test_youtube(&t, "CJCksN6jzFI");
    CHECK(cache.data == DB_YOUTUBE_PENDING && cache.image == DB_YOUTUBE_PENDING);
    CHECK_STR8(test_query(&t, "SELECT tentativas > 0 AND proxima_em > '2026-11-19 15:00:00' "
                              "FROM youtube WHERE id = 'CJCksN6jzFI'"),
               S8("1")); // adiado como qualquer falha
    // A rede respondeu (o portal): não é "sem conexão", é a consulta que não serviu.
    CHECK_EQ_INT(t.app->mat.popup.link_state, APP_MAT_LINK_FAILED);
    test_app_free(&t);
}

// Um agente importa materiais com o app aberto: a lista e a matéria releem quando o dono volta
// ao app (a janela ganha o foco) ou troca de tela, nunca com o popup aberto, e a fila do cache
// pede os vídeos novos.
TEST(test_materiais_reload)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    Str8 path = test_temp_db(t.arena, "materiais");
    Str8 error = {0};
    t.db = db_open(t.arena, path, &error);
    Db *agent = db_open(t.arena, path, &error);
    ASSERT(t.db != nullptr && agent != nullptr);
    CHECK(db_import_edital(t.db, t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error));
    test_app_restart(&t);
    t.local = TEST_MAT_DATE;
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    CHECK_EQ_INT(t.app->mat.overview.materia_count, 4);
    CHECK(t.app->mat.overview.materias[0].materials == 0);
    CHECK(t.output.fetch_count == 0);
    // O agente importa por fora; o app só confere quando o dono volta (sem polling).
    CHECK(db_import_materiais(agent, t.arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                              S8("2026-11-19 14:00:00"), nullptr, &error));
    test_frame(&t);
    CHECK(t.app->mat.overview.materias[0].materials == 0);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
    test_frame(&t);
    test_frame(&t);
    u32 total = 0;
    for (u32 i = 0; i < t.app->mat.overview.materia_count; i++) {
        total += t.app->mat.overview.materias[i].materials;
    }
    CHECK_EQ_INT(total, 19);
    CHECK(t.request_count > 0); // a fila pede os vídeos novos
    // Com o popup aberto, a releitura espera ele fechar.
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    ASSERT(t.app->mat.popup.modal.open);
    Str8 json = str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS));
    Str8 old = S8("\"titulo\": \"Crase: as 6 regras mais cobradas\"");
    u64 at = str8_find(json, old, 0);
    ASSERT(at < json.len);
    Str8 changed = str8_fmt(t.arena, "%.*s\"titulo\": \"Crase em 6 regras\"%.*s", (int) at,
                            (const char *) json.data, (int) (json.len - at - old.len),
                            (const char *) json.data + at + old.len);
    // Escrito depois da primeira importação (senão a importação o recusa: o material mudou).
    Str8 written = S8("\"escrito_em\": \"2026-11-19 13:00:00\"");
    at = str8_find(changed, written, 0);
    ASSERT(at < changed.len);
    changed = str8_fmt(t.arena, "%.*s\"escrito_em\": \"2026-11-19 14:20:00\"%.*s", (int) at,
                       (const char *) changed.data, (int) (changed.len - at - written.len),
                       (const char *) changed.data + at + written.len);
    CHECK(db_import_materiais(agent, t.arena, changed, S8("2026-11-19 14:30:00"), nullptr, &error));
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
    test_frame(&t);
    CHECK(t.app->mat.stale);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    test_frame(&t);
    CHECK(!t.app->mat.popup.modal.visible && !t.app->mat.stale);
    db_close(agent);
    app_destroy(t.app);
    db_close(t.db);
    (void) test_temp_db(t.arena, "materiais");
    arena_destroy(t.arena);
}

TEST(test_materiais_screens)
{
    // As duas telas e o popup nos dois temas, larga e compacta, e o "Reduzir movimento".
    const struct {
        i32 width, height;
        f32 scale;
    } sizes[] = {{1600, 1000, 1.0f}, {760, 520, 1.0f}, {1280, 800, 1.25f}, {3840, 2160, 2.0f}};
    for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
        TestApp t;
        test_mat_init(&t, sizes[s].width, sizes[s].height);
        t.display_scale = sizes[s].scale;
        for (u32 dark = 0; dark < 2; dark++) {
            app_set_theme(t.app, dark ? APP_THEME_DARK : APP_THEME_LIGHT);
            test_frame(&t);
            CHECK(test_region_has_ink_on(&t, (RectI) {0, 0, t.target.width, t.target.height},
                                         nullptr));
        }
        for (u32 m = 0; m < t.app->cargo.materia_count; m++) {
            t.app->materias[m].mat_open = true;
            t.app->mat.last = (i32) m;
            test_frame(&t);
            test_frame(&t);
            test_key_frame(&t, KEY_N, 0);
            test_frame(&t);
            CHECK(t.app->mat.popup.modal.open);
            test_key_frame(&t, KEY_ESCAPE, 0);
            test_frame(&t);
            test_settle(&t, 60);
            CHECK(!t.app->mat.popup.modal.visible);
        }
        test_app_free(&t);
    }
}

// ---- Notas (screens/notas.c) -------------------------------------------------------------------

// Um parágrafo longo (para a leitura rolar), em JSON.
#define TEST_NOTE_P                                                                                \
    "Texto corrido para a rolagem da leitura, com frases de tamanho comum e palavras suficientes " \
    "para ocupar várias linhas na medida do texto das notas. "

// Cinco notas em três matérias (Conhecimentos Gerais sem nenhuma): a crase, longa (montada em
// test_notas_json) e com a linha fina no front matter; uma nota da matéria inteira (Específicos,
// "Geral").
static const char TEST_NOTAS_BEFORE[] =
    "{\"formato\": \"concurseiro-notas\", \"versao\": 1, \"lote\": {\"chave\": \"notas-teste\", "
    "\"autor\": \"claude\", \"escrito_em\": \"2026-11-19 13:00:00\"}, \"notas\": ["
    "{\"chave\": \"lp-crase\", \"tipo\": \"base\", \"titulo\": \"Crase\", \"itens\": [{\"item\": "
    "\"" TEST_LP "/concordancia-regencia-crase/crase\", \"principal\": true}], \"markdown\": "
    "\"---\\nsubtitulo: O acento grave em três testes\\n---\\n# Crase\\n\\n";
static const char TEST_NOTAS_AFTER[] =
    "\"}, {\"chave\": \"lp-concordancia\", \"tipo\": \"dificuldade\", \"titulo\": \"Concordância "
    "verbal\", \"itens\": [{\"item\": \"" TEST_LP "/concordancia-regencia-crase/concordancia/"
    "verbal\", \"principal\": true}], \"markdown\": \"O verbo concorda com o sujeito.\"}, "
    "{\"chave\": \"ce-dispensa\", \"tipo\": \"comparacao\", \"titulo\": \"Dispensa e "
    "inexigibilidade\", \"itens\": [{\"item\": \"" TEST_CE "/licitacoes-contratos/contratacao-"
    "direta\", \"principal\": true}, {\"item\": \"" TEST_CE "/licitacoes-contratos/licitacao/"
    "modalidades\"}], \"markdown\": \"Na dispensa, a competição é possível.\"}, "
    "{\"chave\": \"ce-vespera\", \"tipo\": \"vespera\", \"titulo\": \"Véspera de Específicos\", "
    "\"itens\": [{\"item\": \"" TEST_CE "\", \"principal\": true}], \"markdown\": \"O que "
    "importa.\"}, "
    "{\"chave\": \"rl-regra\", \"tipo\": \"resumo\", \"titulo\": \"Regra de três\", \"itens\": "
    "[{\"item\": \"" TEST_CARGO "/raciocinio-logico/aritmetica/regra-de-tres\", \"principal\": "
    "true}], \"markdown\": \"Grandezas proporcionais.\"}]}";

// O arquivo de notas de teste: a crase tem cinco seções de nível 2 com dois parágrafos de cinco
// frases cada e, depois da segunda, uma de nível 3 com um parágrafo.
static Str8 test_notas_json(Arena *arena)
{
    static const char *const sections[] = {"O que é", "O teste da troca", "Proibida", "Facultativa",
                                           "Para fechar"};
    Str8List parts = {0};
    str8_list_push(arena, &parts, str8_cstr(TEST_NOTAS_BEFORE));
    for (u32 s = 0; s < ARRAY_COUNT(sections); s++) {
        str8_list_push(arena, &parts, str8_fmt(arena, "## %s\\n\\n", sections[s]));
        for (u32 p = 0; p < (s == 1 ? 3u : 2u); p++) {
            if (s == 1 && p == 2) {
                str8_list_push(arena, &parts, S8("### Casos fixos\\n\\n"));
            }
            for (u32 i = 0; i < 5; i++) {
                str8_list_push(arena, &parts, S8(TEST_NOTE_P));
            }
            str8_list_push(arena, &parts, S8("\\n\\n"));
        }
    }
    str8_list_push(arena, &parts, str8_cstr(TEST_NOTAS_AFTER));
    return str8_list_join(arena, &parts, (Str8) {0});
}

static void test_notes_import(TestApp *t, Db *db, Str8 json, const char *now)
{
    Str8 error = {0};
    bool ok = db_import_notas(db, t->arena, json, nullptr, 0, str8_cstr(now), nullptr, &error);
    if (!ok) {
        fprintf(stderr, "%.*s\n", (int) error.len, (const char *) error.data);
    }
    ASSERT(ok);
}

// O app com o edital real e as notas de teste, na lista de Notas, com todas as matérias abertas
// (elas começam recolhidas; os assuntos, abertos).
static void test_notes_init(TestApp *t, i32 width, i32 height)
{
    test_app_init(t, width, height, 1.0f);
    test_notes_import(t, t->db, test_notas_json(t->arena), "2026-11-19 14:00:00");
    t->local = TEST_MAT_DATE;
    app_set_screen(t->app, APP_SCREEN_NOTAS);
    test_frame(t);
    for (u32 m = 0; m < t->app->cargo.materia_count; m++) {
        notes_fold_set(t->app, t->app->materias[m].item->key, true);
    }
    test_frame(t);
}

// A linha (do último quadro) da nota `key`; -1 se não está.
static i32 test_note_row(const TestApp *t, const char *key)
{
    const App_Notes *n = &t->app->notes;
    for (u32 r = 0; r < n->row_count; r++) {
        if (n->rows[r].note >= 0 &&
            str8_equal(n->list.notes[n->rows[r].note].key, str8_cstr(key))) {
            return (i32) r;
        }
    }
    return -1;
}

// Abre a leitura da nota `key` pela lista (clique na linha), abrindo as matérias se preciso.
static void test_note_open(TestApp *t, const char *key)
{
    i32 shown = test_note_row(t, key); // na tabela, mas talvez recolhida
    if (shown < 0 || !t->app->notes.rows[shown].navigable) {
        for (u32 m = 0; m < t->app->cargo.materia_count; m++) {
            notes_fold_set(t->app, t->app->materias[m].item->key, true);
        }
        test_frame(t);
    }
    i32 row = test_note_row(t, key);
    ASSERT(row >= 0);
    test_click_id(t, t->app->notes.rows[row].ids[APP_NOTE_PART_ROW]);
    test_frame(t); // o clique abre no quadro seguinte
    ASSERT(t->app->state.note >= 0);
}

// O resumo da nota como está no banco.
static Db_NoteSummary test_note_in_db(TestApp *t, const char *key)
{
    Db_Note note = {0};
    Str8 error = {0};
    bool ok = db_load_note(t->db, t->arena, str8_cstr(key), &note, &error);
    ASSERT(ok);
    return note.summary;
}

// O n-ésimo nó focável (na ordem do Tab) com o centro entre x0 e x1 dp, abaixo do voltar (y > 64
// dp); 0 se não há.
static UI_Id test_focusable_in(const TestApp *t, f32 x0, f32 x1, u32 nth)
{
    const UI_State *ui = t->app->ui;
    for (u32 i = 0; i < ui->focus_order_count; i++) {
        const UI_CacheEntry *entry = ui_cache_find(ui, ui->focus_order[i]);
        f32 x = entry != nullptr ? (entry->rect.x0 + entry->rect.x1) * 0.5f / t->app->scale : -1.0f;
        f32 y = entry != nullptr ? entry->rect.y0 / t->app->scale : -1.0f;
        if (x >= x0 && x < x1 && y > 64.0f && nth-- == 0) {
            return ui->focus_order[i];
        }
    }
    return 0;
}

// Uma nota aberta pelo Cronograma (as notas de revisão do bloco): o voltar diz "Cronograma" e volta
// para lá, e a aba Notas volta à lista.
TEST(test_notas_from_crono)
{
    TestApp t;
    test_notes_init(&t, 1600, 1000);
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    // O estado que app_open_note e o clique do Cronograma deixam (app_open_note vale dentro do
    // quadro).
    t.app->state.screen = APP_SCREEN_NOTAS;
    t.app->state.note = notes_slot(t.app, S8("rl-regra"));
    t.app->state.from_crono = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->state.screen == APP_SCREEN_NOTAS && t.app->state.note >= 0);
    CHECK(t.app->state.from_crono && app_menu_screen(t.app) == APP_SCREEN_CRONOGRAMA);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(t.app->state.screen == APP_SCREEN_CRONOGRAMA && !t.app->state.from_crono);
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    CHECK(t.app->state.screen == APP_SCREEN_NOTAS && t.app->state.note < 0);
    test_app_free(&t);
}

TEST(test_notas_texts)
{
    CHECK_EQ_INT(notes_minutes(0), 1);
    CHECK_EQ_INT(notes_minutes(299), 1);
    CHECK_EQ_INT(notes_minutes(300), 2);
    CHECK_EQ_INT(notes_minutes(2000), 10);
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.local = TEST_MAT_DATE;
    test_frame(&t);
    CHECK_STR8(notes_when(t.app, S8("2026-11-19 09:05:00")), S8("hoje"));
    CHECK_STR8(notes_when(t.app, S8("2026-11-03 21:10:00")), S8("03/11"));
    CHECK_STR8(notes_when(t.app, S8("2025-12-31 21:10:00")), S8("31/12/2025"));
    CHECK_STR8(notes_when(t.app, S8("lixo")), S8(""));
    CHECK_STR8(notes_by(S8("codex")), S8("pelo Codex"));
    CHECK_STR8(notes_by(S8("dono")), S8("por você"));
    test_app_free(&t);
}

// As linhas da lista de notas à vista (nas setas).
static u32 test_notes_visible(const App_Notes *n)
{
    u32 count = 0;
    for (u32 r = 0; r < n->row_count; r++) {
        count += n->rows[r].navigable ? 1u : 0u;
    }
    return count;
}

TEST(test_notas_list)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App_Notes *n = &t.app->notes;
    CHECK_EQ_INT(n->list.note_count, 5);
    // Uma matéria por vez com nota, na ordem do edital (sem Conhecimentos Gerais), os assuntos
    // dela e as notas de cada assunto; tudo entra nas setas e no Tab.
    const App_NoteRowKind M = APP_NOTE_ROW_MATERIA;
    const App_NoteRowKind G = APP_NOTE_ROW_GROUP;
    const App_NoteRowKind N = APP_NOTE_ROW_NOTE;
    App_NoteRowKind kinds[] = {M, G, N, N, M, G, N, M, G, N, G, N};
    i32 materias[] = {0, 0, 0, 0, 2, 2, 2, 3, 3, 3, 3, 3};
    CHECK_EQ_INT(n->row_count, ARRAY_COUNT(kinds));
    for (u32 r = 0; r < n->row_count && r < ARRAY_COUNT(kinds); r++) {
        CHECK_EQ_INT(n->rows[r].kind, kinds[r]);
        CHECK_EQ_INT(n->rows[r].materia, materias[r]);
        CHECK(n->rows[r].navigable);
    }
    CHECK(test_note_row(&t, "lp-concordancia") < test_note_row(&t, "lp-crase"));
    CHECK(test_note_row(&t, "ce-vespera") < test_note_row(&t, "ce-dispensa")); // "Geral" primeiro
    CHECK_STR8(n->rows[test_note_row(&t, "ce-vespera")].group,
               t.app->materias[3].item->key); // a nota da matéria inteira fica no "Geral"
    // O tempo de leitura sai das palavras (a crase tem ~1300: 7 min).
    i32 crase = n->rows[test_note_row(&t, "lp-crase")].note;
    CHECK(n->words[crase] > 1000 && n->words[crase] < 1600);
    CHECK_EQ_INT(n->words[n->rows[test_note_row(&t, "lp-concordancia")].note], 6);
    // Teclado: ↓ anda de linha em linha (os cabeçalhos também); → vai à estrela e ← volta; na
    // nota, ← sobe ao assunto; no assunto aberto, ← recolhe; no recolhido, → abre.
    i32 first = test_note_row(&t, "lp-concordancia");
    n->stop = n->rows[first].ids[APP_NOTE_PART_ROW]; // a parada do Tab: só ela aceita o foco
    test_frame(&t);
    ui_focus_set(t.app->ui, n->rows[first].ids[APP_NOTE_PART_ROW], true);
    test_frame(&t);
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK_EQ_INT(ui_focus_id(t.app->ui),
                 n->rows[test_note_row(&t, "lp-crase")].ids[APP_NOTE_PART_ROW]);
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK_EQ_INT(ui_focus_id(t.app->ui), n->rows[4].ids[APP_NOTE_PART_ROW]); // Raciocínio
    test_key_frame(&t, KEY_UP, 0);
    test_key_frame(&t, KEY_UP, 0);
    CHECK_EQ_INT(ui_focus_id(t.app->ui), n->rows[first].ids[APP_NOTE_PART_ROW]);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(ui_focus_id(t.app->ui), n->rows[first].ids[APP_NOTE_PART_STAR]);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(ui_focus_id(t.app->ui), n->rows[first].ids[APP_NOTE_PART_ROW]);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(ui_focus_id(t.app->ui), n->rows[1].ids[APP_NOTE_PART_ROW]); // o assunto
    test_key_frame(&t, KEY_LEFT, 0);
    test_frame(&t);
    // Recolheu as duas notas dele: continuam na tabela (o recolher anima), fora das setas.
    CHECK_EQ_INT(n->row_count, ARRAY_COUNT(kinds));
    CHECK_EQ_INT(test_notes_visible(n), ARRAY_COUNT(kinds) - 2u);
    test_key_frame(&t, KEY_RIGHT, 0);
    test_frame(&t);
    CHECK_EQ_INT(test_notes_visible(n), ARRAY_COUNT(kinds));
    // Clicar no cabeçalho da matéria a recolhe.
    test_click_id(&t, n->rows[0].ids[APP_NOTE_PART_ROW]);
    test_frame(&t);
    CHECK_EQ_INT(test_notes_visible(n), ARRAY_COUNT(kinds) - 3u);
    test_click_id(&t, n->rows[0].ids[APP_NOTE_PART_ROW]);
    test_frame(&t);
    // Busca (Ctrl+F): só os títulos que casam, sem caixa nem acento, com tudo aberto.
    test_key_frame(&t, KEY_F, MOD_CTRL);
    test_frame(&t);
    CHECK(ui_text_focused(t.app->ui));
    test_type(&t, "VESPERA");
    test_frame(&t);
    CHECK_EQ_INT(n->row_count, 3);
    CHECK(test_note_row(&t, "ce-vespera") == 2);
    test_type(&t, "zz");
    test_frame(&t);
    CHECK_EQ_INT(n->row_count, 0);
    test_app_free(&t);
}

TEST(test_notas_navigation)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App *app = t.app;
    // O menu: Simulados entre Materiais e Evolução, e de volta a Notas (no Tab, os itens vêm
    // depois do botão de recolher o menu).
    test_click(&t, test_rect_center(test_focusable_rect(&t, 1 + APP_SCREEN_SIMULADOS)));
    test_frame(&t);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_SIMULADOS);
    test_key_frame(&t, KEY_DIGIT_3, MOD_CTRL);
    test_frame(&t);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_NOTAS);
    // Abrir a leitura: o documento, a linha fina do front matter, o tempo de leitura.
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    CHECK(app->notes.doc != nullptr && app->notes.open == app->state.note);
    CHECK_STR8(app->notes.subtitle, S8("O acento grave em três testes"));
    CHECK_EQ_INT(notes_minutes(app->notes.note_words), 7);
    i32 crase = app->state.note;
    // Voltar: Esc, Alt+← e o botão X1; avançar: Alt+→.
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(app->state.note, -1);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_NOTAS);
    test_key_frame(&t, KEY_RIGHT, MOD_ALT);
    CHECK_EQ_INT(app->state.note, crase);
    test_frame(&t);
    test_key_frame(&t, KEY_LEFT, MOD_ALT);
    CHECK_EQ_INT(app->state.note, -1);
    test_key_frame(&t, KEY_RIGHT, MOD_ALT);
    test_frame(&t);
    test_button(&t, v2(1000, 500), MOUSE_BUTTON_BACK);
    CHECK_EQ_INT(app->state.note, -1);
    // A leitura volta na rolagem em que estava.
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    test_key_frame(&t, KEY_PAGE_DOWN, 0);
    test_settle(&t, 60);
    f32 scrolled = ui_scroll(app->ui, app->content_id).offset;
    CHECK(scrolled > 0.0f);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_settle(&t, 60);
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    CHECK_NEAR(ui_scroll(app->ui, app->content_id).offset, scrolled, 1.0f);
    // Outra nota tem a própria rolagem (do começo).
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_settle(&t, 60);
    test_note_open(&t, "ce-dispensa");
    test_settle(&t, 60);
    CHECK_NEAR(ui_scroll(app->ui, app->content_id).offset, 0.0f, 0.5f);
    // "No edital": o item abre no Edital; o voltar volta à nota (e o menu fica em Notas).
    f32 column = test_column_x(&t);
    f32 right = column + app->layout.column - 280.0f;
    UI_Id item = test_focusable_in(&t, right, column + app->layout.column, 1);
    ASSERT(item != 0);
    test_click_id(&t, item);
    test_frame(&t);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_EDITAL);
    CHECK(app->state.from_note && app_menu_screen(app) == APP_SCREEN_NOTAS);
    CHECK(app_materia_open(app, 3));
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK_EQ_INT(app->state.screen, APP_SCREEN_NOTAS);
    CHECK(app->state.note >= 0);
    CHECK_STR8(app_note_slot(app, app->state.note)->key, S8("ce-dispensa"));
    test_frame(&t);
    CHECK(!app->state.from_note);
    // A lista de novo pelo menu (a mesma aba: volta à lista).
    test_click(&t, test_rect_center(test_focusable_rect(&t, 1 + APP_SCREEN_NOTAS)));
    test_frame(&t);
    CHECK_EQ_INT(app->state.note, -1);
    test_app_free(&t);
}

// A leitura da nota que falha diz e relê pelo "Tentar de novo" (a tela marcada como velha); a nota
// que saiu do banco é outra frase, sem a tentativa.
TEST(test_notas_open_retry)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App *app = t.app;
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW nota_imagem AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    test_note_open(&t, "rl-regra");
    test_frame(&t);
    test_frame(&t);
    CHECK(app->notes.note_error.len > 0 && app->notes.doc == nullptr);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.nota_imagem", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    app_screen_invalidate(app); // o que o "Tentar de novo" faz
    test_frame(&t);
    test_frame(&t);
    CHECK(app->notes.note_error.len == 0 && app->notes.doc != nullptr);
    test_app_free(&t);
}

TEST(test_notas_favorite_and_review)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App *app = t.app;
    // A estrela na lista grava no banco e muda a linha.
    i32 row = test_note_row(&t, "rl-regra");
    test_click_id(&t, app->notes.rows[row].ids[APP_NOTE_PART_STAR]);
    test_frame(&t);
    CHECK(test_note_in_db(&t, "rl-regra").favorite_at.len > 0);
    CHECK(app->notes.list.notes[app->notes.rows[row].note].favorite_at.len > 0);
    CHECK_EQ_INT(app->state.note, -1); // a estrela não abre a nota
    test_click_id(&t, app->notes.rows[row].ids[APP_NOTE_PART_STAR]);
    test_frame(&t);
    CHECK(test_note_in_db(&t, "rl-regra").favorite_at.len == 0);
    // Marcar como revisada na leitura: grava a versão lida; o Desfazer (Ctrl+Z) apaga.
    test_note_open(&t, "rl-regra");
    test_settle(&t, 60);
    f32 column = test_column_x(&t);
    UI_Id review =
        test_focusable_in(&t, column + app->layout.column - 280.0f, column + app->layout.column, 0);
    ASSERT(review != 0);
    test_click_id(&t, review);
    test_frame(&t);
    Db_NoteSummary s = test_note_in_db(&t, "rl-regra");
    CHECK_EQ_INT(s.review_count, 1);
    CHECK_EQ_INT(s.reviewed_version, 1);
    CHECK_STR8(s.last_review_at, S8("2026-11-19 15:00:00"));
    CHECK_EQ_INT(app->notes.note.summary.review_count, 1);
    CHECK(app->notice_undo && notes_undo_active(app));
    test_key_frame(&t, KEY_Z, MOD_CTRL);
    CHECK_EQ_INT(test_note_in_db(&t, "rl-regra").review_count, 0);
    CHECK_EQ_INT(app->notes.note.summary.review_count, 0);
    CHECK(!notes_undo_active(app) && app->notice.len == 0);
    // Uma revisão por dia: marcada hoje, o botão vira "Desmarcar a revisão de hoje" (a qualquer
    // hora, sem o prazo do Desfazer), e marcar de novo no mesmo dia não soma outra.
    test_click_id(&t, review);
    test_frame(&t);
    CHECK(notes_reviewed_today(app, &app->notes.note.summary));
    // Uma versão nova depois da revisão de hoje: a revisão não vale mais como "de hoje" (a mudança
    // prevalece sobre a data).
    Db_NoteSummary newer = app->notes.note.summary;
    CHECK(notes_reviewed_today_current(app, &newer));
    newer.version = newer.reviewed_version + 1;
    CHECK(notes_reviewed_today(app, &newer) && !notes_reviewed_today_current(app, &newer));
    notes_mark_reviewed(app);
    CHECK_EQ_INT(test_note_in_db(&t, "rl-regra").review_count, 1);
    UI_Id undo =
        test_focusable_in(&t, column + app->layout.column - 280.0f, column + app->layout.column, 0);
    ASSERT(undo != 0 && undo != review);
    test_click_id(&t, undo);
    test_frame(&t);
    test_frame(&t); // a lista e a nota são relidas
    CHECK_EQ_INT(test_note_in_db(&t, "rl-regra").review_count, 0);
    CHECK_EQ_INT(app->notes.note.summary.review_count, 0);
    test_click_id(&t, review);
    test_frame(&t);
    CHECK_EQ_INT(test_note_in_db(&t, "rl-regra").review_count, 1);
    // Favoritar na leitura também (a estrela no fim da linha do tipo); e a lista mostra o que
    // mudou.
    f32 measure = notes_measure(app->layout.column, 280.0f);
    f32 measure_right = column + 280.0f + (app->layout.column - 560.0f - measure) * 0.5f + measure;
    UI_Id star = test_focusable_in(&t, measure_right - 40.0f, measure_right + 1.0f, 0);
    ASSERT(star != 0);
    test_click_id(&t, star);
    test_frame(&t);
    CHECK(app->notes.note.summary.favorite_at.len > 0);
    CHECK(test_note_in_db(&t, "rl-regra").favorite_at.len > 0);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    row = test_note_row(&t, "rl-regra");
    const Db_NoteSummary *listed = &app->notes.list.notes[app->notes.rows[row].note];
    CHECK_EQ_INT(listed->review_count, 1);
    CHECK(listed->favorite_at.len > 0);
    // O cartão da matéria conta a revisão nova (seguia com a conta da carga).
    i32 materia = app->notes.rows[row].materia;
    CHECK(materia >= 0 && app->notes.counts[materia].reviewed >= 1);
    test_app_free(&t);
}

// O índice do título de texto `text` no documento aberto; UINT32_MAX se não há.
static u32 test_heading(const TestApp *t, const char *text)
{
    const App_DocHeading *headings = nullptr;
    u32 count = app_doc_headings(t->app->notes.doc, &headings);
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(headings[i].text, str8_cstr(text))) {
            return i;
        }
    }
    return UINT32_MAX;
}

// O menu de contexto da leitura: o clique direito sobre o texto abre; Copiar só com seleção;
// Selecionar tudo e Copiar a nota em Markdown pelo teclado; Esc fecha; o clique fora do texto não
// abre nada.
TEST(test_notas_context_menu)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    App *app = t.app;
    Rect body = ui_rect(app->ui, app->notes.doc->id);
    V2 inside = v2((body.x0 + body.x1) * 0.5f, body.y0 + 40.0f);
    test_button(&t, v2(4.0f, 4.0f), MOUSE_BUTTON_RIGHT); // fora do texto: nada
    CHECK(!app->menu.open);
    test_button(&t, inside, MOUSE_BUTTON_RIGHT);
    test_frame(&t);
    CHECK(app->menu.open);
    App_MenuItem items[5];
    CHECK_EQ_INT(app_menu_items(app, app->notes.doc, items), 5); // na nota: as cinco
    CHECK(!items[0].enabled);                                    // Copiar sem seleção
    // ↓ pula o Copiar desabilitado e cai em Selecionar tudo; Enter seleciona e fecha.
    test_key_frame(&t, KEY_DOWN, 0);
    CHECK_EQ_INT(app->menu.active, 1);
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK(!app->menu.open);
    CHECK(app_doc_has_selection(app->notes.doc));
    // De novo, com a seleção: Copiar habilitado; "Copiar a nota em Markdown" leva o markdown cru.
    test_button(&t, inside, MOUSE_BUTTON_RIGHT);
    test_frame(&t);
    CHECK_EQ_INT(app_menu_items(app, app->notes.doc, items), 5);
    CHECK(items[0].enabled);
    app_menu_run(app, app->notes.doc, APP_MENU_COPY_MARKDOWN);
    CHECK_STR8(app->doc_clip, app->notes.note.markdown);
    CHECK(!app->menu.open);
    test_button(&t, inside, MOUSE_BUTTON_RIGHT);
    test_frame(&t);
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK(!app->menu.open);
    test_app_free(&t);
}

// O menu do tópico no Edital: só o que o tópico tem, com quantos; sem nada, nenhum menu. "Ver as
// notas" abre a lista de Notas só com as notas ligadas a ele, e "Ver todas" tira o filtro.
TEST(test_edital_item_menu)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App *app = t.app;
    Str8 materia = S8("concordia-2026/analista-gestao-administrativa/raciocinio-logico");
    Str8 rl = str8_fmt(t.arena, "%.*s/aritmetica", (int) materia.len, (const char *) materia.data);
    Str8 porcentagem =
        str8_fmt(t.arena, "%.*s/regra-de-tres", (int) rl.len, (const char *) rl.data);
    app->state.screen = APP_SCREEN_EDITAL;
    app->study_stale = true; // as notas entraram depois da primeira carga
    app_set_materia_open(app, (i32) test_materia_index(&t, materia), true);
    Db_Item *item = app_item_by_key(app, porcentagem);
    Db_Item *group = app_item_by_key(app, rl);
    CHECK(item != nullptr && group != nullptr);
    if (item == nullptr || group == nullptr) {
        test_app_free(&t);
        return;
    }
    app_set_open(app, group, true);
    test_frame(&t);
    test_frame(&t);
    App_MenuItem items[5] = {};
    CHECK_EQ_INT(app_menu_item_entries(app, item, items), 1);
    CHECK_EQ_INT(items[0].action, APP_MENU_ITEM_NOTES);
    CHECK_STR8(items[0].hint, S8("1"));
    CHECK(materia_has_menu(app, item));
    // O assunto sem nota própria, material ou questão: nenhum menu.
    CHECK_EQ_INT(app_menu_item_entries(app, group, items), 0);
    CHECK(!app_menu_open_item(app, group, v2(10.0f, 10.0f)));
    CHECK(!app->menu.open);
    // O menu do tópico, e "Ver as notas" pelo teclado: a lista só com a nota de regra de três (a
    // ligação secundária é do teste do banco, test_load em test_notas.c).
    CHECK(app_menu_open_item(app, item, v2(600.0f, 400.0f)));
    test_frame(&t);
    CHECK(app->menu.open);
    test_key_frame(&t, KEY_DOWN, 0);
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t);
    CHECK(!app->menu.open);
    CHECK_EQ_INT(app_screen(app), APP_SCREEN_NOTAS);
    CHECK_EQ_INT(app->notes.about_count, 1);
    u32 shown = 0;
    for (u32 r = 0; r < app->notes.row_count; r++) {
        const App_NoteRow *row = &app->notes.rows[r];
        if (row->kind == APP_NOTE_ROW_NOTE) {
            shown++;
            CHECK_STR8(app->notes.list.notes[row->note].key, S8("rl-regra"));
        }
    }
    CHECK_EQ_INT(shown, 1);
    // No recorte, a busca e os filtros saem (faziam interseções escondidas com ele); Ctrl+F volta a
    // todas as notas e dá o foco à busca.
    t.semantics = true;
    test_frame(&t);
    CHECK_EQ_INT(test_semantic_roles(&t, UI_ROLE_TEXTBOX), 0);
    CHECK_EQ_INT(test_semantic_roles(&t, UI_ROLE_COMBOBOX), 0);
    test_key_frame(&t, KEY_F, MOD_CTRL);
    test_frame(&t);
    CHECK_EQ_INT(app->notes.about_item.len, 0);
    CHECK(ui_text_focused(app->ui));
    CHECK_EQ_INT(test_semantic_roles(&t, UI_ROLE_COMBOBOX), 2);
    t.semantics = false;
    shown = 0;
    for (u32 r = 0; r < app->notes.row_count; r++) {
        shown += app->notes.rows[r].kind == APP_NOTE_ROW_NOTE ? 1u : 0u;
    }
    CHECK_EQ_INT(shown, 5);
    // A leitura das notas do tópico falha: o recorte fica, sem notas (não vira o acervo inteiro), e
    // diz; de volta o banco, reler traz a nota.
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW nota_cobertura AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    notes_open_about(app, item->key, item->name);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->notes.about_item.len > 0 && app->notes.about_error.len > 0);
    shown = 0;
    for (u32 r = 0; r < app->notes.row_count; r++) {
        shown += app->notes.rows[r].kind == APP_NOTE_ROW_NOTE ? 1u : 0u;
    }
    CHECK_EQ_INT(shown, 0);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.nota_cobertura", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    app->notes.about_load = true; // o que o "Tentar de novo" faz
    test_frame(&t);
    test_frame(&t);
    CHECK(app->notes.about_error.len == 0 && app->notes.about_count == 1);
    test_app_free(&t);
}

TEST(test_notas_toc)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App *app = t.app;
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    App_Doc *doc = app->notes.doc;
    u32 first_heading = test_heading(&t, "O que é");
    u32 target = test_heading(&t, "O teste da troca");
    ASSERT(first_heading != UINT32_MAX && target != UINT32_MAX);
    CHECK_EQ_INT(notes_toc_current(app, doc, doc->id), first_heading);
    // O sumário: um alvo por título de nível 2 e 3, na coluna da esquerda.
    f32 column = test_column_x(&t);
    UI_Id entries[6] = {0};
    for (u32 i = 0; i < 6; i++) {
        entries[i] = test_focusable_in(&t, column, column + 280.0f, i);
        CHECK(entries[i] != 0);
    }
    CHECK_EQ_INT(test_focusable_in(&t, column, column + 280.0f, 6), 0);
    Rect first = ui_rect(app->ui, entries[0]);
    // Clicar no 2º rola até ele; o sumário o destaca, e as colunas ficam presas ao topo.
    test_click_id(&t, entries[1]);
    test_settle(&t, 60);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    CHECK(scroll.offset > 0.0f);
    const App_DocHeading *headings = nullptr;
    (void) app_doc_headings(doc, &headings);
    f32 top = ui_rect(app->ui, doc->id).y0 + headings[target].y * app->scale;
    CHECK_NEAR(top, scroll.view.y0 + 24.0f * app->scale, 2.0f);
    CHECK_EQ_INT(notes_toc_current(app, doc, doc->id), target);
    Rect stuck = ui_rect(app->ui, entries[0]);
    CHECK(stuck.y0 < first.y0);
    CHECK_NEAR(stuck.y0, (NOTES_STICKY_TOP + 26.0f) * app->scale, 2.0f);
    // De volta ao topo: o sumário desce junto, ao lugar dele.
    test_key_frame(&t, KEY_HOME, 0);
    test_settle(&t, 60);
    CHECK_NEAR(ui_rect(app->ui, entries[0]).y0, first.y0, 1.0f);
    CHECK_EQ_INT(notes_toc_current(app, doc, doc->id), first_heading);
    test_app_free(&t);

    // Na janela estreita (coluna < 1220 dp), o sumário e o painel descem para baixo do título.
    test_notes_init(&t, 1280, 800);
    t.display_scale = 1.5f;
    test_frame(&t);
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    app = t.app;
    CHECK(app->layout.column < NOTES_MEDIUM);
    Rect body = ui_rect(app->ui, app->notes.doc->id);
    f32 narrow = notes_measure(app->layout.column, 0.0f);
    f32 measure_x = (test_column_x(&t) + (app->layout.column - narrow) * 0.5f) * app->scale;
    f32 middle = measure_x + narrow * 0.5f * app->scale;
    u32 left = 0;
    u32 right = 0;
    const UI_State *ui = app->ui;
    for (u32 i = 0; i < ui->focus_order_count; i++) {
        Rect r = ui_cache_find(ui, ui->focus_order[i])->rect;
        if (r.y1 <= body.y0 && r.x0 >= measure_x - 1.0f) {
            left += (r.x0 + r.x1) * 0.5f < middle ? 1u : 0u;
            right += (r.x0 + r.x1) * 0.5f >= middle ? 1u : 0u;
        }
    }
    // A prévia do sumário: os três primeiros títulos e "Ver o sumário inteiro"; à direita, a
    // estrela, "Marcar como revisada" e as partes recolhidas.
    CHECK_EQ_INT(left, 4);
    CHECK(right >= 2);
    CHECK(!app->notes.side_open[2]);
    test_app_free(&t);
}

TEST(test_notas_reload)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    Str8 path = test_temp_db(t.arena, "notas");
    Str8 error = {0};
    t.db = db_open(t.arena, path, &error);
    Db *agent = db_open(t.arena, path, &error);
    ASSERT(t.db != nullptr && agent != nullptr);
    CHECK(db_import_edital(t.db, t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error));
    test_app_restart(&t);
    t.local = TEST_MAT_DATE;
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    CHECK_EQ_INT(t.app->notes.list.note_count, 0);
    // O agente importa por fora; o app só confere quando o dono volta (sem polling).
    Str8 json = test_notas_json(t.arena);
    test_notes_import(&t, agent, json, "2026-11-19 14:00:00");
    test_frame(&t);
    CHECK_EQ_INT(t.app->notes.list.note_count, 0);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.app->notes.list.note_count, 5);
    // A nota aberta também: uma versão nova troca o documento.
    test_note_open(&t, "lp-concordancia");
    test_settle(&t, 60);
    u64 before = t.app->notes.doc->key; // a chave do documento ("nota:<chave>/<versão>")
    CHECK_EQ_INT(t.app->notes.note.summary.version, 1);
    Str8 old = S8("O verbo concorda com o sujeito.");
    u64 at = str8_find(json, old, 0);
    ASSERT(at < json.len);
    Str8 changed = str8_fmt(t.arena, "%.*sO verbo concorda com o núcleo do sujeito.%.*s", (int) at,
                            (const char *) json.data, (int) (json.len - at - old.len),
                            (const char *) json.data + at + old.len);
    Str8 written = S8("2026-11-19 13:00:00");
    at = str8_find(changed, written, 0);
    ASSERT(at < changed.len);
    changed = str8_fmt(t.arena, "%.*s2026-11-19 14:20:00%.*s", (int) at,
                       (const char *) changed.data, (int) (changed.len - at - written.len),
                       (const char *) changed.data + at + written.len);
    test_notes_import(&t, agent, changed, "2026-11-19 14:30:00");
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.app->notes.note.summary.version, 2);
    CHECK(t.app->notes.doc != nullptr && t.app->notes.doc->key != before);
    CHECK_EQ_INT(t.app->notes.note_words, 8);
    // As duas versões chegam ao painel, da mais nova para a mais antiga.
    CHECK_EQ_INT(t.app->notes.note.version_count, 2);
    CHECK_EQ_INT(t.app->notes.note.versions[0].version, 2);
    CHECK_EQ_INT(t.app->notes.note.versions[1].version, 1);
    db_close(agent);
    app_destroy(t.app);
    db_close(t.db);
    (void) test_temp_db(t.arena, "notas");
    arena_destroy(t.arena);
}

TEST(test_notas_empty)
{
    // Sem notas: o estado vazio diz o que pedir aos agentes; a leitura de uma nota que saiu do
    // banco mostra o motivo.
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    CHECK_EQ_INT(t.app->notes.list.note_count, 0);
    CHECK_EQ_INT(t.app->notes.row_count, 0);
    CHECK(!app_show_note(t.app, S8("nao-existe")));
    test_app_free(&t);
}

// A busca das notas usa o motor de Materiais (palavras, em título, caminho do edital e matéria), o
// filtro de estado separa favoritas, para revisar e revisadas, e Esc limpa a busca.
TEST(test_notas_busca_e_filtros)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    App_Notes *n = &t.app->notes;
    test_key_frame(&t, KEY_F, MOD_CTRL);
    test_frame(&t);
    test_type(&t, "especificos"); // o nome da matéria: as notas de Específicos, sem o título
    test_frame(&t);
    CHECK(test_note_row(&t, "ce-vespera") >= 0 && test_note_row(&t, "ce-dispensa") >= 0);
    CHECK(test_note_row(&t, "lp-crase") < 0);
    test_key_frame(&t, KEY_A, MOD_CTRL);
    test_type(&t, "contratacao"); // o caminho do edital da nota (não está em nenhum título)
    test_frame(&t);
    CHECK(test_note_row(&t, "ce-dispensa") >= 0 && test_note_row(&t, "ce-vespera") < 0);
    test_key_frame(&t, KEY_A, MOD_CTRL);
    test_type(&t, "licitacoes dispensa"); // título e caminho, em qualquer ordem
    test_frame(&t);
    CHECK(test_note_row(&t, "ce-dispensa") >= 0 && test_note_row(&t, "ce-vespera") < 0);
    // Esc limpa a busca.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK_EQ_INT(app_search_text(&n->search).len, 0);
    CHECK(test_note_row(&t, "lp-crase") >= 0);
    // Estado: favoritas (nenhuma ainda), depois a crase.
    n->state.selected = NOTES_STATE_FAVORITE;
    test_frame(&t);
    CHECK_EQ_INT(n->row_count, 0);
    notes_set_favorite(t.app, S8("lp-crase"), true);
    test_frame(&t);
    CHECK(test_note_row(&t, "lp-crase") >= 0 && test_note_row(&t, "ce-vespera") < 0);
    // E aparece de fato, com o cartão (que começa recolhido) aberto à força como na busca: a tabela
    // e o desenho usam a mesma abertura (o filtro de estado abria na tabela e não no desenho).
    test_frame(&t);
    test_frame(&t);
    i32 fav = test_note_row(&t, "lp-crase");
    CHECK(fav >= 0 && n->rows[fav].navigable &&
          !rect_is_empty(ui_rect(t.app->ui, n->rows[fav].ids[APP_NOTE_PART_ROW])));
    // Para revisar: todas (nenhuma revisada); revisadas: nenhuma. Depois de revisar a crase, ela
    // muda de lado.
    n->state.selected = NOTES_STATE_REVIEWED;
    test_frame(&t);
    CHECK_EQ_INT(n->row_count, 0);
    Str8 error = {0};
    CHECK(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-19 14:30:00"),
                                nullptr, &error));
    app_wrote(t.app, DB_DOMAIN_NOTA, -1); // a gravação é desta conexão: o diário não avisa
    test_frame(&t);
    CHECK(test_note_row(&t, "lp-crase") >= 0 && test_note_row(&t, "ce-vespera") < 0);
    n->state.selected = NOTES_STATE_TO_REVIEW;
    test_frame(&t);
    CHECK(test_note_row(&t, "lp-crase") < 0 && test_note_row(&t, "ce-vespera") >= 0);
    // O cartão conta as revisadas na versão atual.
    CHECK_EQ_INT(n->counts[0].reviewed, 1);
    CHECK_EQ_INT(n->counts[0].total, 2);
    test_app_free(&t);
}

// Os títulos e os nomes inteiros: a nota de título longo ganha linhas, e a altura dela é a mesma no
// desenho e na lista virtual; no estreito, o selo da revisada desce para baixo do apoio (sobrariam
// menos de 240 dp ao título) e a estrela fica na ponta.
TEST(test_notas_linhas_medidas)
{
    TestApp t;
    test_app_init(&t, 760, 1000, 1.5f); // o estreito das capturas
    test_notes_import(&t, t.db, test_notas_json(t.arena), "2026-11-19 14:00:00");
    t.local = TEST_MAT_DATE;
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    notes_fold_set(t.app, t.app->materias[0].item->key, true);
    App_Notes *n = &t.app->notes;
    Str8 error = {0};
    CHECK(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-19 14:30:00"),
                                nullptr, &error));
    app_wrote(t.app, DB_DOMAIN_NOTA, -1);
    test_frame(&t);
    test_frame(&t);
    i32 row = test_note_row(&t, "lp-crase");
    ASSERT(row >= 0);
    u32 note = (u32) n->rows[row].note;
    Notes_RowGeom before = notes_row_geom(t.app, note, n->row_width);
    CHECK_EQ_INT(before.lines, 1);
    CHECK(before.seal == 0 && before.seal_down && !before.star_down);
    CHECK(before.height > before.block); // a faixa do selo embaixo do apoio
    n->list.notes[note].title = S8("Crase: os casos que mais enganam nas provas da banca, com "
                                   "exemplos de locuções, horas e nomes de lugares");
    n->lines_width = 0.0f; // as medidas guardadas eram do título curto
    test_frame(&t);
    test_frame(&t);
    row = test_note_row(&t, "lp-crase");
    Notes_RowGeom g = notes_row_geom(t.app, note, n->row_width);
    CHECK(g.lines >= 2 && g.lines <= 3);
    CHECK(g.height > before.height);
    f32 s = t.app->scale;
    Rect r = ui_rect(t.app->ui, n->rows[row].ids[APP_NOTE_PART_ROW]);
    CHECK_NEAR(rect_height(r), g.height * s, 1.0f);
    // A estrela na ponta, no meio do título e do apoio (não na faixa do selo).
    Rect star = ui_rect(t.app->ui, n->rows[row].ids[APP_NOTE_PART_STAR]);
    CHECK_NEAR((star.y0 + star.y1) * 0.5f - r.y0, g.block * 0.5f * s, 1.0f);
    CHECK(star.x1 <= r.x1 + 0.5f);
    test_app_free(&t);
}

// A leitura lista as revisões do dono (a versão que ele leu e o dia), da mais nova para a mais
// antiga; o painel de versões e o de revisões desenham sem estourar.
TEST(test_notas_versoes_e_revisoes)
{
    TestApp t;
    test_notes_init(&t, 1920, 1040);
    Str8 error = {0};
    CHECK(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-17 09:00:00"),
                                nullptr, &error));
    CHECK(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-18 09:00:00"),
                                nullptr, &error));
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
    test_frame(&t);
    test_frame(&t);
    test_note_open(&t, "lp-crase");
    test_settle(&t, 60);
    const Db_Note *note = &t.app->notes.note;
    CHECK_EQ_INT(note->version_count, 1);
    CHECK_EQ_INT(note->review_count, 2);
    CHECK_STR8(note->reviews[0].at, S8("2026-11-18 09:00:00"));
    CHECK_STR8(note->reviews[1].at, S8("2026-11-17 09:00:00"));
    CHECK_EQ_INT(note->reviews[0].version, 1);
    test_app_free(&t);
}

// Volume: 600 notas num assunto aberto. A lista monta só as linhas que aparecem (e a que tem o
// foco), a conta por matéria sai da carga e o quadro continua barato.
TEST(test_notas_volume)
{
    TestApp t;
    test_app_init(&t, 1920, 1040, 1.0f);
    constexpr u32 COUNT = 600;
    constexpr u32 BATCH = 100; // o teto de notas por arquivo
    for (u32 first = 0; first < COUNT; first += BATCH) {
        Str8List parts = {0};
        str8_list_push(t.arena, &parts,
                       str8_fmt(t.arena,
                                "{\"formato\": \"concurseiro-notas\", \"versao\": 1, \"lote\": "
                                "{\"chave\": \"volume-%u\", \"autor\": \"claude\", \"escrito_em\": "
                                "\"2026-11-19 13:00:00\"}, \"notas\": [",
                                first));
        for (u32 i = first; i < first + BATCH; i++) {
            str8_list_push(t.arena, &parts,
                           str8_fmt(t.arena,
                                    "%s{\"chave\": \"vol-%04u\", \"tipo\": \"base\", \"titulo\": "
                                    "\"Nota de volume %04u\", \"itens\": [{\"item\": \"" TEST_LP
                                    "/concordancia-regencia-crase/crase\", \"principal\": true}], "
                                    "\"markdown\": \"Texto %u.\"}",
                                    i == first ? "" : ", ", i, i, i));
        }
        str8_list_push(t.arena, &parts, S8("]}"));
        test_notes_import(&t, t.db, str8_list_join(t.arena, &parts, (Str8) {0}),
                          "2026-11-19 14:00:00");
    }
    t.local = TEST_MAT_DATE;
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    App_Notes *n = &t.app->notes;
    CHECK_EQ_INT(n->list.note_count, COUNT);
    notes_fold_set(t.app, t.app->materias[0].item->key, true);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(n->counts[0].total, COUNT);
    CHECK_EQ_INT(n->counts[0].groups, 1);
    // Só as primeiras linhas existem no quadro; a última não (a altura dela é só um espaço).
    i32 first = test_note_row(&t, "vol-0000");
    i32 last = test_note_row(&t, "vol-0599");
    ASSERT(first >= 0 && last >= 0);
    CHECK(ui_cache_find(t.app->ui, n->rows[first].ids[APP_NOTE_PART_ROW]) != nullptr);
    CHECK(ui_cache_find(t.app->ui, n->rows[last].ids[APP_NOTE_PART_ROW]) == nullptr);
    // O foco numa linha distante a mantém construída.
    n->stop = n->rows[last].ids[APP_NOTE_PART_ROW];
    ui_focus_set(t.app->ui, n->stop, true);
    test_frame(&t);
    test_frame(&t);
    CHECK(ui_cache_find(t.app->ui, n->rows[last].ids[APP_NOTE_PART_ROW]) != nullptr);
    // A busca acha uma entre as 600 e a lista inteira volta ao limpar.
    test_key_frame(&t, KEY_F, MOD_CTRL);
    test_frame(&t);
    test_type(&t, "volume 0123");
    test_frame(&t);
    CHECK(test_note_row(&t, "vol-0123") >= 0);
    test_app_free(&t);
}

// ---- Documentos (app_doc*.c) -------------------------------------------------------------------

static const u8 TEST_DOC_PNG[] = {
#embed "dados/markdown/vitrine-setas.png"
};

// Mostra `markdown` na aba Notas (o documento de app_show_document) e assenta.
static App_Doc *test_doc_show(TestApp *t, Str8 key, const char *markdown,
                              const Db_NoteImage *images, u32 count)
{
    app_show_document(t->app, key, str8_cstr(markdown), images, count);
    test_frame(t);
    test_frame(t);
    test_settle(t, 120);
    ASSERT(t->app->preview != nullptr && t->app->preview->composed);
    return t->app->preview;
}

// O primeiro alvo do tipo `kind` (UINT32_MAX = nenhum).
static u32 test_doc_target(const App_Doc *doc, App_DocTargetKind kind, u32 index)
{
    for (u32 i = 0; i < doc->layout.target_count; i++) {
        const App_DocTarget *target = &doc->layout.targets[i];
        if (target->kind == kind && target->index == index &&
            (target->part == 0 || kind == APP_DOC_TARGET_NOTE_REF)) {
            return i;
        }
    }
    return UINT32_MAX;
}

static void test_doc_click(TestApp *t, const App_Doc *doc, u32 target)
{
    ASSERT(target != UINT32_MAX);
    test_click_id(t, app_doc_target_id(doc, &doc->layout.targets[target]));
}

// A primeira operação do tipo `kind` na árvore.
static const App_DocOp *test_doc_find_op(const App_DocBox *box, App_DocOpKind kind)
{
    for (u32 i = 0; i < box->op_count; i++) {
        if (box->ops[i].kind == kind) {
            return &box->ops[i];
        }
    }
    for (const App_DocBox *child = box->first; child != nullptr; child = child->next) {
        const App_DocOp *op = test_doc_find_op(child, kind);
        if (op != nullptr) {
            return op;
        }
    }
    return nullptr;
}

// Um contexto de composição sobre o app (a fonte e o tema do quadro), para medir texto corrido.
typedef struct TestDocText {
    App_DocBuild build;
    App_DocLayout layout;
    Arena *arena;
} TestDocText;

static App_DocInline test_doc_measure(TestDocText *c, const char *markdown, f32 width)
{
    Md_Document md = md_parse(c->arena, str8_cstr(markdown), MD_CONCURSEIRO);
    ASSERT(md.root != nullptr && md.root->first != nullptr);
    App_DocPieces pieces = {0};
    app_doc_flatten(&c->build, c->arena, &pieces, md.root->first, 0, 0);
    App_DocStyle style = app_doc_body_style(&c->build);
    return app_doc_inline(&c->build, nullptr, nullptr, &pieces, &style, 0.0f, 0.0f, width, 0);
}

// Quebra de linhas: espaços, hífen entre letras, barra, a quebra forçada, a palavra maior que a
// linha (por caractere) e "R$ 100" junto.
TEST(test_doc_line_breaks)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 800, 1.0f, false);
    test_frame(&t);
    TestDocText c = {.arena = arena_create(0)};
    c.build = (App_DocBuild) {
        .app = t.app,
        .doc = PUSH_STRUCT(c.arena, App_Doc),
        .arena = c.arena,
        .theme = t.app->theme,
        .scale = 1.0f,
        .layout = &c.layout,
    };
    App_DocInline one = test_doc_measure(&c, "palavra", INFINITY);
    App_DocInline two = test_doc_measure(&c, "palavra palavra", INFINITY);
    CHECK_EQ_INT(one.line_count, 1);
    CHECK(two.width > 2.0f * one.width && two.width < 2.5f * one.width);
    CHECK_NEAR(two.min_width, one.width, 0.01f); // o maior trecho sem quebra
    CHECK_NEAR(one.height, 31.0f, 0.01f);        // a linha do corpo, 31 dp
    // Na largura de uma palavra, uma por linha (o espaço do fim não conta).
    App_DocInline narrow = test_doc_measure(&c, "palavra palavra palavra", one.width + 1.0f);
    CHECK_EQ_INT(narrow.line_count, 3);
    CHECK_NEAR(narrow.width, one.width, 0.01f);
    // Hífen entre letras e barra quebram; o hífen fica na linha de cima.
    App_DocInline hyphen = test_doc_measure(&c, "pré-qualificação", INFINITY);
    App_DocInline second = test_doc_measure(&c, "qualificação", INFINITY);
    CHECK(hyphen.min_width < hyphen.width);
    CHECK_NEAR(hyphen.min_width, second.width, 0.01f);
    CHECK_EQ_INT(test_doc_measure(&c, "pré-qualificação", second.width + 1.0f).line_count, 2);
    CHECK(test_doc_measure(&c, "art./inc", INFINITY).min_width <
          test_doc_measure(&c, "art./inc", INFINITY).width);
    CHECK_NEAR(test_doc_measure(&c, "-5", INFINITY).min_width,
               test_doc_measure(&c, "-5", INFINITY).width, 0.01f); // nunca antes de um número
    // "R$ 100", "§ 1º", "nº 14": o símbolo não fica sozinho.
    App_DocInline money = test_doc_measure(&c, "R$ 100", INFINITY);
    CHECK_NEAR(money.min_width, money.width, 0.01f);
    CHECK(test_doc_measure(&c, "de 100", INFINITY).min_width <
          test_doc_measure(&c, "de 100", INFINITY).width);
    // Quebra forçada; palavra maior que a linha quebra por caractere.
    CHECK_EQ_INT(test_doc_measure(&c, "a\\\nb", INFINITY).line_count, 2);
    CHECK_EQ_INT(test_doc_measure(&c, "a<br>b", INFINITY).line_count, 2);
    CHECK(test_doc_measure(&c, "inconstitucionalissimamente", 40.0f).line_count > 3);
    // Fórmula em linha alta faz a linha crescer; uma baixa, não.
    CHECK_NEAR(test_doc_measure(&c, "$x^2$", INFINITY).height, 31.0f, 0.01f);
    CHECK(test_doc_measure(&c, "$\\frac{n(A)}{n(\\Omega)}$", INFINITY).height > 31.0f);
    // A cadeia de reserva (app_fonts.c): o que a Literata não tem cai na Inter do mesmo peso,
    // depois na de matemática, na de emoji e nas de símbolos; a Inter, direto na de matemática. A
    // reserva vai nos bits altos do glifo (font.h, "Reserva").
    const App_Fonts *fonts = &t.app->fonts;
    const u32 shift = FONT_GLYPH_FALLBACK_SHIFT;
    const struct {
        const Font_Face *face;
        u32 codepoint;
        u32 slot;
        const Font_Face *owner;
    } chain[] = {
        {fonts->read, 'a', 0, fonts->read},
        {fonts->read, 0x2713u, 1, fonts->regular},           // ✓
        {fonts->read_semibold, 0x2713u, 1, fonts->semibold}, // ✓
        {fonts->read, 0x2234u, 2, fonts->math},              // ∴
        {fonts->read, 0x2714u, 3, fonts->symbols2},          // ✔ (texto por padrão)
        {fonts->read, 0x2718u, 3, fonts->symbols2},          // ✘
        {fonts->read, 0x2469u, 4, fonts->symbols},           // ⑩
        {fonts->read, 0x251Cu, 5, fonts->mono},              // ├ (os desenhos de caixa)
        {fonts->read, 0x1F4A1u, 6, fonts->emoji},            // 💡
        {fonts->read, 0x05D0u, 7, fonts->last_resort},       // א: o glifo do bloco hebraico
        {fonts->regular, 0x2714u, 2, fonts->symbols2},       // ✔ na interface
        {fonts->regular, 0x2502u, 4, fonts->mono},           // │ na interface
        {fonts->mono, 0x1F4A1u, 5, fonts->emoji},            // 💡 no código
        {fonts->mono, 0x2502u, 0, fonts->mono},              // │ no código: a própria mono
    };
    for (u32 i = 0; i < ARRAY_COUNT(chain); i++) {
        u32 glyph = font_glyph_index(chain[i].face, chain[i].codepoint);
        CHECK_EQ_INT(glyph >> shift, chain[i].slot);
        CHECK_EQ_INT(glyph & ((1u << shift) - 1u),
                     font_glyph_index(chain[i].owner, chain[i].codepoint));
        CHECK(glyph != 0);
    }
    arena_destroy(c.arena);
    test_app_free(&t);
}

static const char TEST_DOC_TEXT[] =
    "# Título da nota\n\nParágrafo com [link](https://exemplo.gov.br/a) e [interno](#fim)"
    " e nota[^1].\n\n## Seção um\n\n> [!nota]- Recolhida\n> Corpo escondido.\n\n"
    "> [!pergunta]- Qual a pergunta?\n> A resposta.\n\n"
    "| a | b |\n|---|--:|\n| 1 | 2 |\n\n"
    "```grafico\ntipo: barras\nrotulos: a | b\nserie: s | 1 | 2\n```\n\n"
    "![Figura](setas.png){largura=50%}\n\n"
    "Texto 1.\n\nTexto 2.\n\nTexto 3.\n\nTexto 4.\n\nTexto 5.\n\nTexto 6.\n\nTexto 7.\n\n"
    "Texto 8.\n\nTexto 9.\n\nTexto 10.\n\nTexto 11.\n\nTexto 12.\n\nTexto 13.\n\n"
    "Texto 14.\n\nTexto 15.\n\nTexto 16.\n\nTexto 17.\n\nTexto 18.\n\nTexto 19.\n\n"
    "## Fim\n\nÚltimo parágrafo.\n\n[^1]: A nota de rodapé.\n";

static const Db_NoteImage TEST_DOC_IMAGES[] = {
    {.name = APP_STR8_INIT("setas.png"),
     .type = APP_STR8_INIT("png"),
     .width = 1200,
     .height = 480,
     .bytes = {TEST_DOC_PNG, sizeof(TEST_DOC_PNG)}},
};

// Cada controle do documento diz o que é na árvore semântica: o link pelo texto (o destino na
// descrição), o recolhível pelo título, a pergunta pelo número, o gráfico pela troca.
TEST(test_doc_semantic_names)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    t.semantics = true;
    (void) test_doc_show(&t, S8("teste-nomes"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    test_frame(&t);
    const UI_AccessNode *link = test_semantic_find(&t, UI_ROLE_LINK, "link");
    CHECK(link != nullptr && str8_equal(link->description, S8("https://exemplo.gov.br/a")));
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Recolhida") != nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Mostrar a resposta da pergunta 1") != nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Ver tabela") != nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Recolhível") == nullptr);
    test_app_free(&t);
}

// A figura que não decodifica vira o aviso, com a legenda (era um retângulo cinza, que parecia
// parte do desenho).
TEST(test_doc_image_failed)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    static const u8 junk[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3};
    const Db_NoteImage image = {.name = APP_STR8_INIT("ruim.png"),
                                .type = APP_STR8_INIT("png"),
                                .width = 400,
                                .height = 200,
                                .bytes = {junk, sizeof(junk)}};
    App_Doc *doc = test_doc_show(&t, S8("teste-figura"), "# T\n\n![Setas](ruim.png)\n", &image, 1);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(doc->failed_images, 1);
    CHECK(doc->compositions >= 2);
    u32 before = doc->compositions;
    test_frame(&t);
    CHECK_EQ_INT(doc->compositions, before); // uma vez só
    test_app_free(&t);
}

// As âncoras repetidas ganham o primeiro sufixo livre ("X", "X-2", "X" davam "x", "x-2", "x-2", e o
// link interno ficava ambíguo).
TEST(test_doc_anchors)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_doc_show(&t, S8("teste-ancoras"), "# T\n\n## X\n\n## X-2\n\n## X\n\n## X\n",
                                 nullptr, 0);
    const App_DocHeading *headings = nullptr;
    CHECK_EQ_INT(app_doc_headings(doc, &headings), 5);
    CHECK_STR8(headings[1].anchor, S8("x"));
    CHECK_STR8(headings[2].anchor, S8("x-2"));
    CHECK_STR8(headings[3].anchor, S8("x-1"));
    CHECK_STR8(headings[4].anchor, S8("x-3"));
    test_app_free(&t);
}

// Composição com cache: compõe uma vez por largura, escala e tema; os títulos, as âncoras, os
// alvos, a figura na largura pedida e o desenho só do que está visível.
TEST(test_doc_compose)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_doc_show(&t, S8("teste-1"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    CHECK_EQ_INT(doc->compositions, 1);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(doc->compositions, 1); // o mesmo quadro de novo: só a soma das alturas
    CHECK_STR8(app_doc_title(doc), S8("Título da nota"));
    const App_DocHeading *headings = nullptr;
    CHECK_EQ_INT(app_doc_headings(doc, &headings), 3);
    CHECK_STR8(headings[1].anchor, S8("seção-um"));
    CHECK_STR8(headings[2].text, S8("Fim"));
    CHECK(headings[2].y > headings[1].y && !headings[1].hidden);
    CHECK_EQ_INT(doc->layout.link_count, 2);
    CHECK_EQ_INT(doc->layout.fold_count, 3); // a chamada, a pergunta e o gráfico ⇄ tabela
    CHECK_EQ_INT(doc->layout.note_count, 1);
    // O documento solto na coluna inteira; a figura com 50% dela, na proporção da imagem.
    f32 measure = (f32) doc->width_px;
    CHECK_NEAR(measure, floorf(t.app->layout.column * t.app->scale + 0.5f), 0.01f);
    const App_DocOp *image = test_doc_find_op(doc->layout.root, APP_DOC_OP_IMAGE);
    CHECK(image != nullptr && rect_width(image->rect) == floorf(measure * 0.5f + 0.5f));
    CHECK(image != nullptr &&
          fabsf(rect_height(image->rect) - rect_width(image->rect) * 0.4f) < 1.0f);
    // Tema e escala novos compõem de novo; a mesma escala, não.
    app_set_theme(t.app, APP_THEME_DARK);
    test_frame(&t);
    CHECK_EQ_INT(doc->compositions, 2);
    app_set_zoom(t.app, 1.25f);
    test_frame(&t);
    CHECK_EQ_INT(doc->compositions, 3);
    test_frame(&t);
    CHECK_EQ_INT(doc->compositions, 3);
    test_app_free(&t);
}

// O texto do documento para quem não vê o desenho leva só o que está à vista: a resposta de uma
// pergunta fechada e o corpo de um recolhível fechado ficam de fora até abrirem (a árvore semântica
// entregava a resposta escondida).
TEST(test_doc_visible_text)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_doc_show(&t, S8("teste-visivel"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    test_frame(&t);
    Str8 text = app_doc_visible_text(t.arena, &doc->layout);
    CHECK(str8_find(text, S8("A resposta."), 0) >= text.len);
    CHECK(str8_find(text, S8("Corpo escondido."), 0) >= text.len);
    CHECK(str8_find(text, S8("Último parágrafo."), 0) < text.len);
    CHECK(str8_find(text, S8("Qual a pergunta?"), 0) < text.len);
    u32 question = test_doc_target(doc, APP_DOC_TARGET_FOLD, 1);
    test_doc_click(&t, doc, question);
    test_settle(&t, 60);
    text = app_doc_visible_text(t.arena, &doc->layout);
    CHECK(str8_find(text, S8("A resposta."), 0) < text.len);
    CHECK(str8_find(text, S8("Corpo escondido."), 0) >= text.len);
    test_app_free(&t);
}

// Recolhíveis: começam como o markdown manda, abrem e fecham pelo clique e pelo teclado (com a
// altura animada), e o estado fica na sessão pela chave do documento.
TEST(test_doc_folds)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_doc_show(&t, S8("teste-2"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    CHECK(!doc->layout.folds[0].open && !doc->layout.folds[1].open);
    CHECK(doc->layout.folds[0].box->first->shown == 0.0f); // o corpo fechado não aparece
    f32 closed = doc->height;
    u32 fold = test_doc_target(doc, APP_DOC_TARGET_FOLD, 0);
    test_doc_click(&t, doc, fold);
    test_settle(&t, 60);
    CHECK(doc->layout.folds[0].open && doc->layout.folds[0].box->first->shown > 0.0f);
    CHECK(doc->height > closed);
    // A mesma chave lembra; outra chave começa do markdown.
    doc = test_doc_show(&t, S8("teste-2"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    CHECK(doc->layout.folds[0].open);
    doc = test_doc_show(&t, S8("teste-3"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    CHECK(!doc->layout.folds[0].open);
    // A pergunta pelo teclado (Enter no botão com foco), animada: no meio, a altura está entre as
    // duas.
    app_set_reduce_motion(t.app, false);
    closed = doc->height;
    u32 question = test_doc_target(doc, APP_DOC_TARGET_FOLD, 1);
    ui_focus_set(t.app->ui, app_doc_target_id(doc, &doc->layout.targets[question]), true);
    test_frame(&t);
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t);
    test_frame(&t);
    CHECK(doc->layout.folds[1].open);
    CHECK(doc->layout.folds[1].fraction > 0.0f && doc->layout.folds[1].fraction < 1.0f);
    test_settle(&t, 60);
    CHECK_NEAR(doc->layout.folds[1].fraction, 1.0f, 0.0f);
    CHECK(doc->height > closed);
    // O gráfico troca pela tabela na hora ("Ver tabela").
    u32 chart = test_doc_target(doc, APP_DOC_TARGET_FOLD, 2);
    f32 before = doc->height;
    test_doc_click(&t, doc, chart);
    test_frame(&t);
    CHECK(doc->layout.folds[2].open && doc->layout.folds[2].fraction == 1.0f);
    CHECK(doc->height != before);
    test_app_free(&t);
}

// O alvo do tipo `kind` com `index` e `part` que está no quadro (UINT32_MAX = nenhum).
static u32 test_doc_live(const App_Doc *doc, App_DocTargetKind kind, u32 index, u32 part)
{
    for (u32 i = 0; i < doc->layout.target_count; i++) {
        const App_DocTarget *target = &doc->layout.targets[i];
        if (target->kind == kind && target->index == index && target->part == part &&
            app_doc_target_live(&doc->layout, target)) {
            return i;
        }
    }
    return UINT32_MAX;
}

static const char TEST_DOC_STUDY[] =
    "# Estudo\n\n"
    "O prazo é de {{10 dias::quantos?}} e o órgão é o {{TCU}}.\n\n"
    "> [!cartao] Frente um\n> Verso um.\n\n"
    "> [!cartao] Frente dois\n> Verso dois.\n\n"
    "> [!cartão] Frente três\n> Verso três.\n\n"
    "> [!teste] Qual é a capital?\n> - [ ] Rio\n> - [x] Brasília\n> - [ ] Salvador\n>\n"
    "> Brasília desde 1960.\n\n"
    "> [!teste] Sem alternativa certa\n> - [ ] a\n> - [ ] b\n\n"
    "> [!cartao]\n> Sem frente.\n";

// Estudo ativo (app_doc_estudo.c, app_doc_cloze): o baralho troca e vira, o teste responde e
// refaz, a lacuna abre; nada compõe de novo, a sessão lembra, e o texto à vista não entrega a
// resposta de uma lacuna fechada. Sem a certa ou sem a frente, a chamada comum.
TEST(test_doc_study)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 900, 1.0f, false);
    t.semantics = true;
    App_Doc *doc = test_doc_show(&t, S8("teste-estudo"), TEST_DOC_STUDY, nullptr, 0);
    App_DocLayout *layout = &doc->layout;
    CHECK_EQ_INT(layout->deck_count, 1);
    CHECK_EQ_INT(layout->quiz_count, 1); // o sem certa é uma chamada comum
    App_DocDeck *deck = &layout->decks[0];
    CHECK_EQ_INT(deck->count, 3); // o sem frente fica de fora
    CHECK_EQ_INT(deck->current, 0);
    u32 compositions = doc->compositions;
    // Virar e trocar de cartão: as páginas e os versos são recolhíveis com dono.
    u32 flip = test_doc_live(doc, APP_DOC_TARGET_DECK, 0, APP_DOC_DECK_FLIP);
    test_doc_click(&t, doc, flip);
    test_settle(&t, 60);
    CHECK(layout->folds[deck->fold + 1].open && layout->folds[deck->fold + 1].fraction == 1.0f);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Esconder o verso do cartão 1 de 3") != nullptr);
    test_doc_click(&t, doc, test_doc_live(doc, APP_DOC_TARGET_DECK, 0, APP_DOC_DECK_NEXT));
    test_settle(&t, 60);
    CHECK_EQ_INT(deck->current, 1);
    CHECK(!layout->folds[deck->fold + 1].open);                 // o que saiu desvirou
    CHECK(!layout->folds[deck->fold].open);                     // a página 1 sumiu
    CHECK(layout->folds[deck->fold + 2].open);                  // a 2 apareceu
    CHECK(layout->folds[deck->fold].box->first->shown == 0.0f); // o corpo da página 1 não aparece
    test_doc_click(&t, doc, test_doc_live(doc, APP_DOC_TARGET_DECK, 0, APP_DOC_DECK_PREVIOUS));
    test_doc_click(&t, doc, test_doc_live(doc, APP_DOC_TARGET_DECK, 0, APP_DOC_DECK_PREVIOUS));
    test_settle(&t, 10);
    CHECK_EQ_INT(deck->current, 2); // em ciclo: do primeiro para o último
    // Pelo teclado: → com o foco num botão do baralho (o foco fica: o mesmo id na outra página).
    flip = test_doc_live(doc, APP_DOC_TARGET_DECK, 0, APP_DOC_DECK_FLIP);
    UI_Id flip_id = app_doc_target_id(doc, &layout->targets[flip]);
    ui_focus_set(t.app->ui, flip_id, true);
    test_frame(&t);
    test_key_frame(&t, KEY_RIGHT, 0);
    test_frame(&t);
    CHECK_EQ_INT(deck->current, 0);
    CHECK(ui_focus_id(t.app->ui) == flip_id);
    // O teste: a errada escolhida, a certa e o comentário aparecem; as alternativas saem do quadro
    // e o Refazer entra.
    App_DocQuiz *quiz = &layout->quizzes[0];
    CHECK_EQ_INT(quiz->count, 3);
    CHECK(!layout->folds[quiz->fold].open);
    CHECK(test_doc_live(doc, APP_DOC_TARGET_QUIZ, 0, APP_DOC_QUIZ_REDO) == UINT32_MAX);
    test_doc_click(&t, doc, test_doc_live(doc, APP_DOC_TARGET_QUIZ, 0, 0));
    test_settle(&t, 10);
    CHECK_EQ_INT(quiz->chosen, 1);
    CHECK(layout->folds[quiz->fold].open && layout->folds[quiz->fold + 1].open);
    CHECK(!layout->folds[quiz->fold + 2].open);
    CHECK(test_doc_live(doc, APP_DOC_TARGET_QUIZ, 0, 1) == UINT32_MAX);
    const UI_AccessNode *redo = test_semantic_find(&t, UI_ROLE_BUTTON, "Refazer o teste 1");
    CHECK(redo != nullptr && str8_equal(redo->description, S8("Você marcou A; a certa é B.")));
    test_doc_click(&t, doc, test_doc_live(doc, APP_DOC_TARGET_QUIZ, 0, APP_DOC_QUIZ_REDO));
    test_settle(&t, 10);
    CHECK_EQ_INT(quiz->chosen, 0);
    CHECK(!layout->folds[quiz->fold].open && !layout->folds[quiz->fold + 1].open);
    test_doc_click(&t, doc, test_doc_live(doc, APP_DOC_TARGET_QUIZ, 0, 1));
    test_settle(&t, 10);
    redo = test_semantic_find(&t, UI_ROLE_BUTTON, "Refazer o teste 1");
    CHECK(redo != nullptr && str8_equal(redo->description, S8("Você acertou: B.")));
    // A lacuna: fechada, a resposta não vai no texto à vista; aberta, vai.
    Str8 text = app_doc_visible_text(t.arena, layout);
    CHECK(str8_find(text, S8("10 dias"), 0) >= text.len);
    CHECK(str8_find(text, S8("O prazo é de … e o órgão é o …."), 0) < text.len);
    u32 cloze = UINT32_MAX;
    for (u32 i = 0; i < layout->target_count && cloze == UINT32_MAX; i++) {
        const App_DocTarget *target = &layout->targets[i];
        if (target->kind == APP_DOC_TARGET_FOLD &&
            layout->folds[target->index].role == APP_DOC_FOLD_CLOZE) {
            cloze = i;
        }
    }
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Mostrar a lacuna") != nullptr);
    test_doc_click(&t, doc, cloze);
    test_settle(&t, 10);
    CHECK(layout->folds[layout->targets[cloze].index].open);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "10 dias") != nullptr);
    text = app_doc_visible_text(t.arena, layout);
    CHECK(str8_find(text, S8("O prazo é de 10 dias e o órgão é o …."), 0) < text.len);
    CHECK_EQ_INT(doc->compositions, compositions); // nada compôs de novo
    // A sessão lembra o cartão à vista, a resposta e a lacuna; o tema novo compõe com eles.
    app_set_theme(t.app, APP_THEME_DARK);
    test_frame(&t);
    layout = &doc->layout;
    CHECK(doc->compositions > compositions);
    CHECK_EQ_INT(layout->decks[0].current, 0);
    CHECK_EQ_INT(layout->quizzes[0].chosen, 2);
    doc = test_doc_show(&t, S8("teste-estudo"), TEST_DOC_STUDY, nullptr, 0);
    CHECK_EQ_INT(doc->layout.quizzes[0].chosen, 2);
    test_app_free(&t);
}

// Há na árvore uma operação `kind` na cor `color`?
static bool test_doc_has_op(const App_DocBox *box, App_DocOpKind kind, Color color)
{
    for (u32 i = 0; i < box->op_count; i++) {
        if (box->ops[i].kind == kind && box->ops[i].color == color) {
            return true;
        }
    }
    for (const App_DocBox *child = box->first; child != nullptr; child = child->next) {
        if (test_doc_has_op(child, kind, color)) {
            return true;
        }
    }
    return false;
}

// Marcações ([texto]{.tom}, {.marca .tom}, {.etiqueta .tom}): o texto no tom, o marca-texto no tom
// (o ==destaque== continua amarelo, mesmo dentro de outro) e a etiqueta, a pílula no tom com o
// texto nele; um span inválido fica texto.
TEST(test_doc_marks)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    for (u32 pass = 0; pass < 2; pass++) {
        app_set_theme(t.app, pass == 0 ? APP_THEME_LIGHT : APP_THEME_DARK);
        App_Doc *doc = test_doc_show(&t, S8("teste-marcas"),
                                     "[a]{.erro} [b ==c==]{.marca .certo} [STF]{.etiqueta .alerta} "
                                     "[d]{.azul}\n",
                                     nullptr, 0);
        const App_Theme *theme = t.app->theme;
        const App_DocBox *root = doc->layout.root;
        CHECK(test_doc_has_op(root, APP_DOC_OP_GLYPHS, theme->danger));
        CHECK(test_doc_has_op(root, APP_DOC_OP_BOX,
                              app_alpha(theme->success_text, theme->dark ? 0.28f : 0.24f)));
        CHECK(test_doc_has_op(root, APP_DOC_OP_BOX, theme->mark));
        CHECK(test_doc_has_op(root, APP_DOC_OP_GLYPHS, theme->warn));
        CHECK(test_doc_has_op(root, APP_DOC_OP_BOX,
                              app_alpha(theme->warn, theme->dark ? 0.18f : 0.13f)));
        Str8 text = str8(doc->layout.text, doc->layout.text_len);
        CHECK(str8_find(text, S8("[d]{.azul}"), 0) < text.len);
    }
    test_app_free(&t);
}

// Links: o externo vira um pedido de abrir; o interno rola até o título; rodapé: a referência
// rola até a nota, e o número da nota volta.
TEST(test_doc_links_and_notes)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_doc_show(&t, S8("teste-4"), TEST_DOC_TEXT, TEST_DOC_IMAGES, 1);
    test_doc_click(&t, doc, test_doc_target(doc, APP_DOC_TARGET_LINK, 0));
    CHECK_STR8(t.output.open.target, S8("https://exemplo.gov.br/a"));
    test_settle(&t, 60);
    UI_Id content = t.app->content_id;
    CHECK_NEAR(ui_scroll(t.app->ui, content).offset, 0.0f, 0.0f);
    test_doc_click(&t, doc, test_doc_target(doc, APP_DOC_TARGET_LINK, 1)); // #fim
    test_settle(&t, 60);
    UI_Scroll scroll = ui_scroll(t.app->ui, content);
    const App_DocHeading *headings = nullptr;
    (void) app_doc_headings(doc, &headings);
    Rect rect = ui_rect(t.app->ui, doc->id);
    f32 heading = rect.y0 + headings[2].y * t.app->scale;
    CHECK(scroll.offset > 0.0f);
    CHECK(scroll.offset >= scroll.max - 0.5f ||
          fabsf(heading - (scroll.view.y0 + 24.0f * t.app->scale)) < 2.0f);
    // Rodapé: volta ao topo, clica na referência e no número.
    ui_scroll_to(t.app->ui, content, 0.0f, ui_motion(0));
    test_frame(&t);
    test_frame(&t);
    test_doc_click(&t, doc, test_doc_target(doc, APP_DOC_TARGET_NOTE_REF, 1));
    test_settle(&t, 60);
    f32 down = ui_scroll(t.app->ui, content).offset;
    CHECK(down > 0.0f);
    test_doc_click(&t, doc, test_doc_target(doc, APP_DOC_TARGET_NOTE, 1));
    test_settle(&t, 60);
    CHECK(ui_scroll(t.app->ui, content).offset < down);
    // Link para uma seção que não existe: o aviso.
    doc = test_doc_show(&t, S8("teste-5"), "[x](#nada)\n", nullptr, 0);
    test_doc_click(&t, doc, test_doc_target(doc, APP_DOC_TARGET_LINK, 0));
    CHECK(t.app->notice.len > 0);
    test_app_free(&t);
}

// Uma nota longa com 120 rodapés: o texto de cada um começa depois do número dele ("120."), com o
// vão; o de um algarismo só fica no recuo de sempre.
TEST(test_doc_many_notes)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    Str8List parts = {0};
    for (u32 i = 1; i <= 120; i++) {
        str8_list_push(t.arena, &parts, str8_fmt(t.arena, "Frase %u.[^n%u]\n\n", i, i));
    }
    for (u32 i = 1; i <= 120; i++) {
        str8_list_push(t.arena, &parts, str8_fmt(t.arena, "[^n%u]: O rodapé %u.\n", i, i));
    }
    Str8 text = str8_list_join(t.arena, &parts, (Str8) {0});
    App_Doc *doc = test_doc_show(&t, S8("teste-rodapes"), str8_to_cstr(t.arena, text), nullptr, 0);
    u32 last = test_doc_target(doc, APP_DOC_TARGET_NOTE, 120);
    u32 nine = test_doc_target(doc, APP_DOC_TARGET_NOTE, 9);
    CHECK(last != UINT32_MAX && nine != UINT32_MAX);
    const App_DocTarget *target = &doc->layout.targets[last];
    CHECK(target->leaf->first != nullptr);
    f32 scale = t.app->scale;
    f32 number_end = target->rect.x1 - 3.0f * scale; // o alvo passa 3 dp do número
    CHECK(target->leaf->first->x >= number_end + 7.5f * scale);
    CHECK_NEAR(doc->layout.targets[nine].leaf->first->x, target->leaf->first->x, 0.01f);
    test_app_free(&t);
}

static u32 test_count_commands(const R_Frame *frame, R_CommandKind kind)
{
    u32 count = 0;
    for (const R_CommandBlock *block = frame->first_block; block != nullptr; block = block->next) {
        for (u32 i = 0; i < block->count; i++) {
            count += block->commands[i].kind == kind ? 1u : 0u;
        }
    }
    return count;
}

// O desenho só emite o que está visível: uma nota longa custa o que cabe na tela.
TEST(test_doc_paint_visible)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    Str8List parts = {0};
    for (u32 i = 0; i < 120; i++) {
        str8_list_push(t.arena, &parts,
                       S8("Um parágrafo de enchimento com **negrito** e $x^2$ para pesar.\n\n"));
    }
    Str8 text = str8_list_join(t.arena, &parts, (Str8) {0});
    App_Doc *doc = test_doc_show(&t, S8("teste-6"), str8_to_cstr(t.arena, text), nullptr, 0);
    CHECK(doc->height > 3600.0f);
    // Um alvo do tamanho do documento: o que sai dele seria descartado na gravação.
    i32 width = doc->width_px;
    i32 height = (i32) doc->height;
    Bitmap target = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) width * (u64) height),
                     .width = width,
                     .height = height,
                     .stride = width};
    Rect rect = {0.0f, 0.0f, (f32) width, (f32) height};
    TempArena temp = temp_begin(t.arena);
    R_Frame *all = r_begin(temp.arena, target, 0);
    app_doc_paint(doc, all, rect, rect);
    u32 every = test_count_commands(all, R_COMMAND_MASK);
    (void) r_end(all);
    R_Frame *part = r_begin(temp.arena, target, 0);
    app_doc_paint(doc, part, rect, (Rect) {0.0f, 1500.0f, rect.x1, 2220.0f});
    u32 visible = test_count_commands(part, R_COMMAND_MASK);
    (void) r_end(part);
    temp_end(temp);
    CHECK(visible > 0 && visible * 4u < every);
    test_app_free(&t);
}

// O formato dos gráficos (brain/API/conteudo/markdown.md, "Gráficos"): leitura, mensagens e
// números.
TEST(test_doc_chart_format)
{
    Arena *arena = arena_create(0);
    App_Chart chart = {0};
    Str8 error = {0};
    CHECK(app_chart_parse(arena,
                          S8("# comentário\ntipo: barras\ntítulo: T\nrótulos: a | b | c\n"
                             "série: S | 1 | 2,5 | 1234.5\nprefixo: R$\ndestaque: 2\n"),
                          &chart, &error));
    CHECK_EQ_INT(chart.kind, APP_CHART_BARS);
    CHECK_EQ_INT(chart.label_count, 3);
    CHECK_STR8(chart.labels[2], S8("c"));
    CHECK_NEAR(chart.series[0].values[1], 2.5, 1e-12);
    CHECK_EQ_INT(chart.decimals, 1);
    CHECK_EQ_INT(chart.highlight, 2);
    CHECK_STR8(app_chart_format(arena, &chart, 1234.5), S8("R$ 1.234,5"));
    chart.prefix = (Str8) {0};
    chart.suffix = S8("%");
    chart.decimals = 0;
    CHECK_STR8(app_chart_format(arena, &chart, -1234567.0), S8("-1.234.567%"));
    chart.suffix = S8("h");
    CHECK_STR8(app_chart_format(arena, &chart, 6.0), S8("6 h"));
    const struct {
        const char *text;
        const char *error;
    } bad[] = {
        {"rotulos: a\nserie: s | 1\n", "falta a linha \"tipo"},
        {"tipo: colunas\n", "linha 1: tipo \"colunas\" não existe"},
        {"tipo: barras\nserie: s | 1\n", "falta a linha \"rotulos"},
        {"tipo: barras\nrotulos: a | b\nserie: s | 1\n", "linha 3: 1 valores para 2 rótulos"},
        {"tipo: barras\nrotulos: a\nserie: s | 1.000,5\n", "linha 3: \"1.000,5\" não é"},
        {"tipo: barras\nrotulos: a\nserie: s | 1\ncor: azul\n", "linha 4: chave \"cor\""},
        {"tipo: barras\nrotulos: a\nserie: s | 1\ndestaque: 3\n", "linha 4: destaque 3"},
        {"tipo: barras\nrotulos: a\nserie: s | 1\ndestaque: 4294967296\n",
         "linha 4: destaque é o número do rótulo"},
        {"tipo: pizza\nrotulos: a\nserie: s | -1\n", "pizza e rosca não têm valores negativos"},
        {"tipo: radar\nrotulos: a | b\nserie: s | 1 | 2\n",
         "o radar precisa de pelo menos 3 rótulos"},
        {"tipo barras\n", "linha 1: falta o ':'"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(bad); i++) {
        error = (Str8) {0};
        CHECK(!app_chart_parse(arena, str8_cstr(bad[i].text), &chart, &error));
        if (!str8_starts_with(error, str8_cstr(bad[i].error))) {
            CHECK_STR8(error, str8_cstr(bad[i].error));
        }
    }
    // Seno e cosseno sem libm: o erro fica abaixo de 1e-6 na volta inteira.
    f32 worst = 0.0f;
    for (u32 i = 0; i <= 3600; i++) {
        f32 turns = (f32) i / 3600.0f;
        f32 sine = 0.0f;
        f32 cosine = 0.0f;
        app_chart_sincos(turns, &sine, &cosine);
        f64 angle = (f64) turns * 6.283185307179586;
        worst = MAX(worst, (f32) fabs((f64) sine - sin(angle)));
        worst = MAX(worst, (f32) fabs((f64) cosine - cos(angle)));
    }
    CHECK(worst < 1e-6f);
    arena_destroy(arena);
}

static const u8 TEST_VITRINE[] = {
#embed "dados/markdown/vitrine.md"
};
static const u8 TEST_VITRINE_JPEG[] = {
#embed "dados/markdown/vitrine-fases.jpg"
};

// A vitrine (todos os elementos) dá os mesmos pixels em dois apps e com ou sem "Reduzir
// movimento" depois de assentar; a imagem PNG e a JPEG aparecem; a roda horizontal rola um bloco
// de código largo e Shift + roda também.
TEST(test_doc_vitrine)
{
    const Db_NoteImage images[] = {
        {.name = APP_STR8_INIT("vitrine-setas.png"),
         .type = APP_STR8_INIT("png"),
         .width = 1200,
         .height = 480,
         .bytes = {TEST_DOC_PNG, sizeof(TEST_DOC_PNG)}},
        {.name = APP_STR8_INIT("vitrine-fases.jpg"),
         .type = APP_STR8_INIT("jpeg"),
         .width = 1600,
         .height = 700,
         .bytes = {TEST_VITRINE_JPEG, sizeof(TEST_VITRINE_JPEG)}},
    };
    Str8 text = str8(TEST_VITRINE, sizeof(TEST_VITRINE));
    u32 *first = nullptr;
    TestApp keep = {0};
    for (u32 run = 0; run < 2; run++) {
        TestApp t;
        // A janela estreita: o documento solto ocupa a coluna inteira, e só numa coluna menor que a
        // tabela larga, o código longo e as fórmulas compridas eles rolam na horizontal.
        test_app_init_ex(&t, 840, 6000, 1.0f, false);
        app_set_theme(t.app, APP_THEME_DARK);
        app_set_reduce_motion(t.app, run == 0);
        app_show_document(t.app, S8("vitrine"), text, images, ARRAY_COUNT(images));
        test_frame(&t);
        test_frame(&t);
        test_settle(&t, 200);
        CHECK(t.app->preview->layout.scroller_count >= 4);
        u64 pixels = (u64) t.target.width * (u64) t.target.height;
        if (run == 0) {
            first = PUSH_ARRAY_NO_ZERO(t.arena, u32, pixels);
            memcpy(first, t.target.pixels, pixels * sizeof(u32));
            keep = t;
            continue;
        }
        CHECK(memcmp(first, t.target.pixels, pixels * sizeof(u32)) == 0);
        // A roda horizontal sobre o primeiro bloco que rola.
        App_DocScroller *scroller = &t.app->preview->layout.scrollers[0];
        V2 at = test_rect_center(scroller->screen);
        test_push(&t, (InputEvent) {
                          .kind = INPUT_EVENT_MOUSE_WHEEL, .position = at, .wheel = {2.0f, 0.0f}});
        test_frame(&t);
        CHECK(scroller->offset > 0.0f);
        f32 moved = scroller->offset;
        test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                    .position = at,
                                    .wheel = {0.0f, 1.0f},
                                    .mods = MOD_SHIFT});
        test_frame(&t);
        CHECK(scroller->offset < moved);
        test_app_free(&t);
    }
    test_app_free(&keep);
}

// ---- Ligações: materiais e questões no Cronograma, colunas do Edital ---------------------------

static const u8 TEST_QUESTOES[] = {
#embed "dados/questoes-exemplo.json"
};
static const u8 TEST_BATERIAS[] = {
#embed "dados/baterias-ligacoes.json"
};
static const u8 TEST_LIGACOES[] = {
#embed "dados/ligacoes-quinta.json"
};

static void test_ok(bool ok, Str8 error)
{
    if (!ok) {
        fprintf(stderr, "%.*s\n", (int) error.len, (const char *) error.data);
    }
    ASSERT(ok);
}

// Responde `question` em `battery` (vazia: fora de bateria) em `at`.
static void test_answer(TestApp *t, const char *question, const char *answer, const char *battery,
                        const char *at)
{
    Str8 error = {0};
    Db_AttemptNew in = {.question = str8_cstr(question),
                        .answer = str8_cstr(answer),
                        .seconds = 30,
                        .battery = str8_cstr(battery),
                        .now = str8_cstr(at)};
    test_ok(db_add_attempt(t->db, t->arena, &in, nullptr, &error), error);
}

// O edital real, os materiais e as questões de exemplo (e as baterias dos blocos), no banco.
static void test_ligacoes_data(TestApp *t)
{
    Str8 error = {0};
    test_ok(db_import_materiais(t->db, t->arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                                S8("2026-11-19 14:00:00"), nullptr, &error),
            error);
    test_ok(db_import_questoes(t->db, t->arena, str8(TEST_QUESTOES, sizeof(TEST_QUESTOES)),
                               S8("2026-11-19 19:30:00"), nullptr, &error),
            error);
    test_ok(db_import_questoes(t->db, t->arena, str8(TEST_BATERIAS, sizeof(TEST_BATERIAS)),
                               S8("2026-11-19 19:31:00"), nullptr, &error),
            error);
}

// O app no Cronograma de quinta, 19/11, às 20:42, com a semana de teste, os blocos de 19 e 20/11
// citando materiais e baterias, e o progresso do roteiro de quinta: contratação direta com os dois
// materiais estudados e a bateria feita (1 de 2 certa), a crase com 1 de 2 materiais, 3 de 6
// questões (2 certas) e 1 dos 3 objetivos (o quadro; 5 de 12 cartões; a conversa com o agente por
// fazer), a bateria de 20/11 por começar.
static void test_ligacoes_init(TestApp *t, i32 width, i32 height)
{
    test_app_init(t, width, height, 1.0f);
    test_ligacoes_data(t);
    Str8 error = {0};
    test_ok(db_import_cronograma(t->db, t->arena, str8(TEST_SEMANA, sizeof(TEST_SEMANA)),
                                 S8("2026-11-15 20:41:00"), nullptr, &error),
            error);
    test_ok(db_import_cronograma(t->db, t->arena, str8(TEST_LIGACOES, sizeof(TEST_LIGACOES)),
                                 S8("2026-11-15 20:42:00"), nullptr, &error),
            error);
    test_ok(db_set_material_studied(t->db, t->arena, S8("ce-lei-14133"), true,
                                    S8("2026-11-19 19:25:00"), &error),
            error);
    test_ok(db_set_material_studied(t->db, t->arena, S8("ce-licitacoes-serie-herbert"), true,
                                    S8("2026-11-19 19:46:00"), &error),
            error);
    test_ok(db_set_material_studied(t->db, t->arena, S8("lp-crase-video"), true,
                                    S8("2026-11-19 20:30:00"), &error),
            error);
    test_answer(t, "ce-inexigibilidade-04", "certo", "bateria-ce-contratacao-direta",
                "2026-11-19 20:00:00");
    test_answer(t, "ce-principios-05", "A", "bateria-ce-contratacao-direta", "2026-11-19 20:05:00");
    test_answer(t, "lp-crase-01", "C", "bateria-lp-crase-reforco", "2026-11-19 20:36:00");
    test_answer(t, "lp-crase-03", "certo", "bateria-lp-crase-reforco", "2026-11-19 20:38:00");
    test_answer(t, "lp-crase-04", "errado", "bateria-lp-crase-reforco", "2026-11-19 20:40:00");
    // Os objetivos da crase: o quadro feito, 5 de 12 cartões, a conversa com o agente por fazer.
    test_ok(db_set_crono_task(t->db, t->arena, S8("2026-11-19"), S8("lp-crase"), S8("quadro"), 1,
                              S8("2026-11-19 20:33:00"), &error),
            error);
    test_ok(db_set_crono_task(t->db, t->arena, S8("2026-11-19"), S8("lp-crase"), S8("cartoes"), 5,
                              S8("2026-11-19 20:41:00"), &error),
            error);
    t->local = TEST_THURSDAY;
    test_frame(t);
}

// A conclusão automática (migrações 39 e 50): o bloco conclui sozinho quando os itens terminam (os
// materiais estudados, a bateria respondida, os objetivos feitos), com o instante do último; o
// andamento aparece no selo ("2 de 6"); com tudo feito menos o objetivo do agente, o bloco espera
// por ele; o agente não conclui um bloco com itens; desmarcar um material reabre.
TEST(test_crono_auto_done)
{
    TestApp t;
    test_ligacoes_init(&t, 1920, 1040);
    // A contratação direta já terminou tudo: concluída pelo app, no instante do último item (a
    // bateria, às 20:05, depois dos dois materiais).
    Db_CronoBlock *ce = test_block(&t, "ce-contratacao-direta");
    CHECK(crono_block_done(ce));
    CHECK_STR8(ce->done_by, S8("auto"));
    CHECK_STR8(ce->done_at, S8("2026-11-19 20:05:00"));
    CHECK_EQ_INT(ce->items, 3);
    CHECK_EQ_INT(ce->items_done, 3);
    // A crase: 1 de 2 materiais, 3 de 6 questões e 1 de 3 objetivos: dois itens de seis feitos.
    Db_CronoBlock *lp = test_block(&t, "lp-crase");
    CHECK(!crono_block_done(lp));
    CHECK_EQ_INT(lp->items, 6);
    CHECK_EQ_INT(lp->items_done, 2);
    CHECK_EQ_INT(lp->items_agent, 1);
    Crono_Build build = {.app = t.app,
                         .day = app_crono_day(t.app, t.app->crono_day),
                         .day_number = t.app->crono_day};
    CHECK_EQ_INT(crono_seal_kind(&build, lp, crono_open_mode(t.app, t.app->crono_day, lp)),
                 CRONO_SEAL_PROGRESS);
    Str8 error = {0};
    CHECK(!db_set_crono_block_done(t.db, t.arena, S8("2026-11-19"), S8("lp-crase"), true,
                                   S8("2026-11-19 20:41:00"), (Str8) {0}, &error));
    CHECK(str8_find(error, S8("conclui sozinho"), 0) < error.len);
    // O outro material e as três questões que faltam: concluída, no instante da última resposta.
    test_ok(db_set_material_studied(t.db, t.arena, S8("lp-concordancia-verbal-video"), true,
                                    S8("2026-11-19 20:50:00"), &error),
            error);
    test_answer(&t, "lp-crase-05", "errado", "bateria-lp-crase-reforco", "2026-11-19 20:52:00");
    test_answer(&t, "lp-crase-06", "errado", "bateria-lp-crase-reforco", "2026-11-19 20:54:00");
    test_answer(&t, "lp-concordancia-02", "certo", "bateria-lp-crase-reforco",
                "2026-11-19 20:56:00");
    test_ok(db_set_crono_task(t.db, t.arena, S8("2026-11-19"), S8("lp-crase"), S8("cartoes"), 12,
                              S8("2026-11-19 20:57:00"), &error),
            error);
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(&t);
    // Falta só a conversa, que é do agente: o bloco espera por ele (não é atraso nem pendência).
    lp = test_block(&t, "lp-crase");
    CHECK(!crono_block_done(lp));
    CHECK_EQ_INT(lp->items_done, 5);
    build.day = app_crono_day(t.app, t.app->crono_day); // a semana foi relida
    CHECK_EQ_INT(crono_seal_kind(&build, lp, crono_open_mode(t.app, t.app->crono_day, lp)),
                 CRONO_SEAL_AGENT);
    Db_ConclusionImportStats stats = {0};
    test_ok(db_import_conclusoes(
                t.db, t.arena,
                S8("{\"formato\": \"concurseiro-conclusoes\", \"versao\": 1, \"autor\": "
                   "\"claude\", \"conclusoes\": [{\"data\": \"2026-11-19\", \"bloco\": "
                   "\"lp-crase\", \"tarefa\": \"conversa\", \"concluida\": true, \"em\": "
                   "\"2026-11-19 20:58:00\"}]}"),
                S8("2026-11-19 20:59:00"), &stats, &error),
            error);
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(&t);
    lp = test_block(&t, "lp-crase");
    CHECK(crono_block_done(lp));
    CHECK_STR8(lp->done_by, S8("auto"));
    CHECK_STR8(lp->done_at, S8("2026-11-19 20:58:00"));
    Crono_DayCounts counts = crono_day_counts(t.app, app_crono_day(t.app, t.app->crono_day));
    CHECK_EQ_INT(counts.done, 2);
    // Desmarcar um material reabre o bloco (a conclusão sai: o item voltou a faltar).
    test_ok(db_set_material_studied(t.db, t.arena, S8("lp-crase-video"), false, (Str8) {0}, &error),
            error);
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(&t);
    lp = test_block(&t, "lp-crase");
    CHECK(!crono_block_done(lp));
    CHECK_EQ_INT(lp->items_done, 5);
    CHECK_STR8(test_query(&t, TEST_DONE_SQL("2026-11-19", "lp-crase")), S8("(nenhuma linha)"));
    test_app_free(&t);
}

// O aviso do agente (migração 58): sob o objetivo que ele concluiu, a nota em parágrafos e itens de
// lista, com a hora; a linha cresce com ele, e sem nota não há aviso.
TEST(test_crono_obj_notice)
{
    TestApp t;
    test_app_init_ex(&t, 1600, 1000, 1.0f, false);
    test_frame(&t);
    Db_CronoTask task = {.key = S8("analise"),
                         .text = S8("Analisar a semana com você"),
                         .agent = true,
                         .amount = 1,
                         .by_agent = true,
                         .updated_at = S8("2026-11-30 20:15:00")};
    Crono_ObjLayout plain = crono_obj_layout(t.app, S8("b"), &task, 900.0f);
    CHECK(plain.notice.height == 0.0f);
    task.agent_note = S8("Analisamos a semana.\n\n- **Crase**: 6 erros\n- Regência melhorou");
    Crono_ObjLayout l = crono_obj_layout(t.app, S8("b"), &task, 900.0f);
    CHECK(l.notice.height > 0.0f);
    CHECK(l.height > plain.height);
    CHECK_EQ_INT(l.notice.lines.count, 3);
    CHECK_EQ_INT(l.notice.kind[0], CRONO_NOTICE_PARAGRAPH);
    CHECK_EQ_INT(l.notice.kind[1], CRONO_NOTICE_ITEM);
    CHECK_EQ_INT(l.notice.kind[2], CRONO_NOTICE_ITEM);
    CHECK_STR8(l.notice.lines.line[1], S8("Crase: 6 erros"));
    CHECK_STR8(crono_notice_when(t.app, task.updated_at), S8("30/11 às 20:15"));
    // Por fazer, a nota antiga não aparece.
    task.amount = 0;
    CHECK(crono_obj_layout(t.app, S8("b"), &task, 900.0f).notice.height == 0.0f);
    test_app_free(&t);
}

// Troca a nota do bloco da crase direto no banco (como uma importação do agente) e relê a semana.
static void test_crono_set_note(TestApp *t, const char *note)
{
    sqlite3_stmt *stmt = nullptr;
    ASSERT(sqlite3_prepare_v2(t->db->conn,
                              "UPDATE crono_bloco_todos SET nota = ?1 "
                              "WHERE data = '2026-11-19' AND chave = 'lp-crase'",
                              -1, &stmt, nullptr) == SQLITE_OK);
    sqlite3_bind_text(stmt, 1, note, -1, SQLITE_STATIC);
    CHECK(sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    app_wrote(t->app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(t);
    test_frame(t);
}

// A nota do bloco em markdown, no começo do corpo aberto: curta e só de texto, inteira; com uma
// tabela (ou mais de 6 linhas), a prévia do texto e o "Ler tudo", que abre o documento no lugar e
// vira "Recolher".
TEST(test_crono_block_note)
{
    TestApp t;
    test_ligacoes_init(&t, 1920, 1040);
    t.semantics = true;
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "lp-crase", 0));
    test_frame(&t);
    test_crono_set_note(&t, "Seis erros em vinte questões de crase na **quinta**.");
    CHECK(ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Ler tudo")) == nullptr);
    CHECK_STR8(test_semantic_gaps(&t), S8(""));
    test_crono_set_note(&t, "Seis erros em vinte questões de crase na quinta: o padrão é a crase "
                            "antes de palavra masculina.\n\n| Caso | Erros |\n|---|---|\n"
                            "| Masculina | 4 |\n| Verbo | 2 |");
    const UI_AccessNode *more = ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Ler tudo"));
    CHECK(more != nullptr);
    CHECK_STR8(test_semantic_gaps(&t), S8(""));
    if (more != nullptr) {
        test_click_id(&t, more->id);
        test_frame(&t);
        test_frame(&t);
    }
    CHECK(ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Recolher")) != nullptr);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Ler tudo")) == nullptr);
    // O aberto fica na sessão: relida a semana, a nota continua aberta.
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, -1);
    test_frame(&t);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Recolher")) != nullptr);
    test_app_free(&t);
}

// O cache das notas nunca troca uma vaga usada no quadro atual (o documento dela ainda vai ser
// pintado): a 17ª nota do mesmo quadro sai sem vaga (o texto simples); no quadro seguinte, ela toma
// a vaga usada há mais tempo.
TEST(test_crono_note_slots)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    t.app->frame_serial += 10; // um quadro que nenhuma nota viu
    App_CronoNote *first = nullptr;
    for (u32 i = 0; i < APP_CRONO_NOTES; i++) {
        App_CronoNote *n = crono_note_get(t.app, str8_fmt(t.arena, "teste/%u", i), S8("Uma nota."));
        CHECK(n != nullptr);
        first = i == 0 ? n : first;
    }
    CHECK(crono_note_get(t.app, S8("teste/extra"), S8("Uma nota.")) == nullptr);
    CHECK(crono_note_get(t.app, S8("teste/0"), S8("Uma nota.")) == first); // a mesma, achada
    t.app->frame_serial++;
    (void) crono_note_get(t.app, S8("teste/0"), S8("Uma nota.")); // usada neste quadro: fica
    App_CronoNote *extra = crono_note_get(t.app, S8("teste/extra"), S8("Uma nota."));
    CHECK(extra != nullptr && extra != first);
    CHECK(crono_note_get(t.app, S8("teste/0"), S8("Uma nota.")) == first);
    // O texto corrido da nota (a cena da folga) traz também a citação e o título, que a marcam
    // como rica (a prévia); a tabela não dá texto.
    t.app->frame_serial++;
    CHECK_STR8(crono_note_text(t.app, S8("folga/1"), S8("> Retomar só na segunda-feira.")),
               S8("Retomar só na segunda-feira."));
    CHECK_STR8(
        crono_note_text(t.app, S8("folga/2"),
                        S8("## Descanso\n\nVolte amanhã.\n\n| a | b |\n|---|---|\n| 1 | 2 |")),
        S8("Descanso\nVolte amanhã."));
    App_CronoNote *quote =
        crono_note_get(t.app, S8("folga/1"), S8("> Retomar só na segunda-feira."));
    CHECK(quote != nullptr && quote->rich);
    test_app_free(&t);
}

// Os estados da bateria, os textos da linha de apoio e do resumo do dia, e a altura do corpo.
TEST(test_crono_links)
{
    TestApp t;
    test_ligacoes_init(&t, 1920, 1040);
    App *app = t.app;
    Arena *arena = t.arena;
    Db_CronoBlockLinks *ce = app_crono_links(app, S8("2026-11-19"), S8("ce-contratacao-direta"));
    Db_CronoBlockLinks *lp = app_crono_links(app, S8("2026-11-19"), S8("lp-crase"));
    Db_CronoBlockLinks *cg = app_crono_links(app, S8("2026-11-19"), S8("cg-atualidades"));
    Db_CronoBlockLinks *nova = app_crono_links(app, S8("2026-11-20"), S8("lp-pontuacao"));
    ASSERT(ce != nullptr && lp != nullptr && cg != nullptr && nova != nullptr);
    CHECK(app_crono_links(app, S8("2026-11-19"), S8("rev-regencia")) == nullptr);

    // Os três estados da bateria (e o bloco sem ela): as que aparecem e as terminadas.
    ASSERT(ce->battery_count == 1 && lp->battery_count == 1 && nova->battery_count == 1);
    CHECK_EQ_INT(crono_battery_state(&ce->batteries[0]), CRONO_BATTERY_FINISHED);
    CHECK_EQ_INT(crono_battery_state(&lp->batteries[0]), CRONO_BATTERY_RUNNING);
    CHECK_EQ_INT(crono_battery_state(&nova->batteries[0]), CRONO_BATTERY_NEW);
    u32 finished = 9;
    CHECK(crono_battery_count(ce, &finished) == 1 && finished == 1);
    CHECK(crono_battery_count(lp, &finished) == 1 && finished == 0);
    CHECK(crono_battery_count(cg, &finished) == 0 && finished == 0);
    CHECK_EQ_INT(crono_battery_count(nullptr, nullptr), 0);

    // A linha de apoio dos blocos: a matéria, a quantidade, a previsão (no concluído, a conclusão,
    // com "Concluído" de 10 bytes cortado inteiro) e o registro.
    i64 day19 = app_day_of(S8("2026-11-19"));
    Crono_Build build = {.app = app, .day = app_crono_day(app, day19), .day_number = day19};
    ASSERT(build.day != nullptr);
    for (u32 i = 0; i < build.day->block_count; i++) {
        const Db_CronoBlock *block = &build.day->blocks[i];
        Str8 support = crono_support_text(&build, block, crono_mode(app, day19, block), false);
        CHECK(!test_contains(support, S8("concluídoo")));
        if (crono_block_done(block)) {
            CHECK(test_contains(support, S8(" · concluído às ")));
        } else if (block->minutes > 0) {
            CHECK(test_contains(support, S8(" previstos")));
        }
    }

    // Os números do cartão: o acerto, o tempo gasto e a origem; o resumo dos materiais.
    CHECK_STR8(crono_materials_meta(app, lp), S8("1 de 2 estudados · ~1 h 26 min"));
    CHECK_EQ_INT(crono_materials_meta(app, nullptr).len, 0);
    CHECK_STR8(crono_accuracy(arena, lp->batteries[0].done, lp->batteries[0].correct),
               S8("66% de acerto"));
    CHECK_STR8(app_format_spent(arena, 42), S8("42 s"));
    CHECK_STR8(app_format_spent(arena, 1122), S8("18 min 42 s"));
    CHECK_STR8(app_format_spent(arena, 3900), S8("1 h 05 min"));
    CHECK_STR8(crono_battery_origin(arena, &lp->batteries[0]), S8("Inéditas"));

    // O resumo do dia soma as baterias dos blocos: 5 de 8 feitas, 3 certas.
    Crono_DayCounts counts = crono_day_counts(app, app_crono_day(app, app->crono_day));
    CHECK_EQ_INT(counts.questions, 8);
    CHECK_EQ_INT(counts.questions_done, 5);
    CHECK_EQ_INT(counts.questions_correct, 3);

    // O dia de estudo de uma revisão de nota (a virada vale: à meia-noite, o padrão, e às 04:00)
    // e o instante inválido.
    CHECK_EQ_INT(app_date_study_day_of(S8("2026-11-20 10:00:00"), app->day_turn),
                 test_day(2026, 11, 20));
    CHECK_EQ_INT(app_date_study_day_of(S8("2026-11-20 02:00:00"), app->day_turn),
                 test_day(2026, 11, 20));
    CHECK_EQ_INT(app_date_study_day_of(S8("2026-11-20 02:00:00"), 4 * 60), test_day(2026, 11, 19));
    CHECK_EQ_INT(app_date_study_day_of(S8("2026-11-20"), app->day_turn), -1);
    CHECK_EQ_INT(app_date_study_day_of(S8("2026-11-20 1x:00:00"), app->day_turn), -1);

    // A altura das seções acompanha o que o bloco leva: uma linha por material, a da bateria ou a
    // de "Sem ...".
    const Db_CronoBlock *crase = test_block(&t, "lp-crase");
    CHECK(crono_section_height(app, crase, lp, CRONO_SECTION_MATERIALS) ==
          CRONO_SECTION_HEAD + 2.0f * crono_material_row_height(app));
    CHECK(crono_section_height(app, crase, lp, CRONO_SECTION_QUESTIONS) ==
          CRONO_SECTION_HEAD + CRONO_BATTERY_ROW);
    // Duas baterias no bloco: um cartão para cada, com o vão entre eles.
    Db_BatterySummary two[2] = {lp->batteries[0], ce->batteries[0]};
    Db_CronoBlockLinks pair = *lp;
    pair.batteries = two;
    pair.battery_count = 2;
    CHECK(crono_battery_count(&pair, &finished) == 2 && finished == 1);
    CHECK(crono_section_height(app, crase, &pair, CRONO_SECTION_QUESTIONS) ==
          CRONO_SECTION_HEAD + 2.0f * CRONO_BATTERY_ROW + CRONO_BATTERY_GAP);
    CHECK(crono_section_height(app, crase, cg, CRONO_SECTION_QUESTIONS) ==
          CRONO_SECTION_HEAD + CRONO_EMPTY_ROW);
    test_app_free(&t);
}

// Estudado no bloco grava como na aba Materiais (mesma escrita), em qualquer momento; a aba
// Materiais relê ao abrir e mostra o mesmo.
TEST(test_crono_material_studied)
{
    TestApp t;
    test_ligacoes_init(&t, 1920, 1040);
    App *app = t.app;
    Db_CronoBlockLinks *lp = app_crono_links(app, S8("2026-11-19"), S8("lp-crase"));
    ASSERT(lp != nullptr && lp->material_count == 2);
    CHECK(lp->materials[1].studied_at.len == 0);
    i64 block_before = test_block(&t, "lp-crase")->study_seconds;
    i64 day_before = crono_day_study(app, app->today);
    i64 material_seconds = lp->materials[1].seconds;
    CHECK(material_seconds > 0);
    app_crono_set_material_studied(app, lp, 1, true);
    CHECK_EQ_INT(lp->studied_count, 2);
    CHECK_STR8(crono_materials_meta(app, lp), S8("2 de 2 estudados · ~1 h 26 min"));
    CHECK_STR8(test_query(&t, "SELECT estudado_em FROM material_feito WHERE material = "
                              "'lp-concordancia-verbal-video'"),
               S8("2026-11-19 20:42:00"));
    // O tempo de estudo do bloco e do dia ganham a duração do material (a semana é relida).
    test_frame(&t);
    CHECK_EQ_INT(test_block(&t, "lp-crase")->study_seconds, block_before + material_seconds);
    CHECK_EQ_INT(crono_day_study(app, app->today), day_before + material_seconds);
    // A aba Materiais lê o mesmo do banco.
    app_set_screen(app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    CHECK(app->mat.overview.materia_count > 0);
    // Desmarcar volta atrás.
    app_set_screen(app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    test_frame(&t);
    lp = app_crono_links(app, S8("2026-11-19"), S8("lp-crase"));
    ASSERT(lp != nullptr);
    CHECK_EQ_INT(lp->studied_count, 2); // relido do banco ao entrar
    app_crono_set_material_studied(app, lp, 1, false);
    CHECK_EQ_INT(lp->studied_count, 1);
    CHECK_STR8(test_query(&t, "SELECT estudado_em FROM material_feito WHERE material = "
                              "'lp-concordancia-verbal-video'"),
               S8("(nenhuma linha)"));
    test_app_free(&t);
}

// O teclado chega aos controles do bloco aberto (paradas de Tab comuns): Estudado grava, e o botão
// da bateria pede a bateria à aba Questões.
TEST(test_crono_areas_keyboard)
{
    TestApp t;
    test_ligacoes_init(&t, 1920, 1040);
    App *app = t.app;
    test_click_id(&t, test_crono_row(&t, APP_CRONO_ROW_HEAD, "ce-contratacao-direta", 0));
    test_frame(&t); // os blocos começam recolhidos: o clique abre este
    CHECK(crono_is_open(app, app->crono_day, test_block(&t, "ce-contratacao-direta")));
    test_crono_focus(&t, APP_CRONO_ROW_HEAD, "ce-contratacao-direta", 0);
    // A ordem da tela: Acessar e Estudado de cada material, depois o botão da bateria.
    test_key_frame(&t, KEY_TAB, 0);
    test_key_frame(&t, KEY_TAB, 0);
    test_key_frame(&t, KEY_SPACE, 0); // Estudado do 1º material: estava estudado
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM material_feito WHERE material = "
                              "'ce-lei-14133'"),
               S8("0"));
    Db_CronoBlockLinks *ce = app_crono_links(app, S8("2026-11-19"), S8("ce-contratacao-direta"));
    ASSERT(ce != nullptr);
    CHECK_EQ_INT(ce->studied_count, 1);
    for (u32 i = 0; i < 3; i++) {
        test_key_frame(&t, KEY_TAB, 0); // Acessar 2, Estudado 2, o botão
    }
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK_STR8(str8(app->quest.request, app->quest.request_len),
               S8("bateria-ce-contratacao-direta"));
    test_app_free(&t);
}

// As colunas do Edital: o selo "Revisado N×" e as questões da folha; o assunto soma as folhas. Os
// nomes inteiros na árvore do Edital: no estreito, o tópico longo quebra em mais linhas, a linha
// dele cresce na mesma medida que as alturas da árvore usam, e a medida se refaz quando a largura
// muda. A quebra das linhas medidas (app_wrap): uma palavra sozinha mais larga que a linha (o nome
// do PDF na ficha) quebra dentro dela, em limites de caractere, sem que nenhum pedaço passe da
// largura (só o de um caractere, se ele sozinho não couber); as palavras comuns seguem inteiras.
TEST(test_wrap_long_word)
{
    TestApp t;
    test_app_init(&t, 1280, 800, 1.0f);
    test_frame(&t); // as fontes e os estilos do app
    const UI_TextStyle *style = &t.app->text.row_meta;
    Str8 name = S8("2026_001_CP_Concórdia_Educa_TR01_TR02_edital_completo_retificado.pdf");
    f32 width = 120.0f;
    App_Lines lines = app_wrap(style, name, width);
    CHECK(lines.count >= 3);
    u64 total = 0;
    for (u32 i = 0; i < lines.count; i++) {
        CHECK(app_measure(style, lines.line[i]) <= width);
        CHECK(lines.line[i].len > 0 && (lines.line[i].data[0] & 0xC0u) != 0x80u);
        total += lines.line[i].len;
    }
    CHECK_EQ_INT((i64) total, (i64) name.len); // nada perdido nem repetido
    // As palavras que cabem não quebram: as linhas, juntas por espaço, refazem a frase.
    Str8 phrase = S8("Curso Superior em Direito ou Administração.");
    App_Lines words = app_wrap(style, phrase, width);
    CHECK(words.count >= 2);
    Str8List joined = {0};
    for (u32 i = 0; i < words.count; i++) {
        str8_list_push(t.arena, &joined, words.line[i]);
    }
    CHECK_STR8(str8_list_join(t.arena, &joined, S8(" ")), phrase);
    test_app_free(&t);
}

TEST(test_edital_names_lines)
{
    TestApp t;
    test_app_init(&t, 760, 1000, 1.5f);
    App *app = t.app;
    Str8 rl = S8(TEST_CARGO "/raciocinio-logico");
    u32 index = test_materia_index(&t, rl);
    test_open_materia(&t, index);
    Db_Item *group = test_item(&t, S8(TEST_CARGO "/raciocinio-logico/aritmetica"));
    ASSERT(group != nullptr);
    app_set_open(app, group, true);
    test_frame(&t);
    test_frame(&t);
    Db_Item *item = test_item(&t, S8(TEST_CARGO "/raciocinio-logico/aritmetica/porcentagem"));
    ASSERT(item != nullptr);
    CHECK(item->lines >= 2 && item->lines <= 3);
    Rect r = ui_rect(app->ui, ui_id_in(app->materia_scope, item->key));
    CHECK_NEAR(rect_height(r), materia_row_height(item) * app->scale, 1.0f);
    CHECK(materia_row_height(item) > APP_ROW_HEIGHT);
    // Na janela larga (e na escala 1), a mesma linha volta a uma só.
    t.target = (Bitmap) {.pixels = PUSH_ARRAY(t.arena, u32, (u64) 1920 * 1040),
                         .width = 1920,
                         .height = 1040,
                         .stride = 1920};
    t.display_scale = 1.0f;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(item->lines, 1);
    test_app_free(&t);
}

TEST(test_edital_columns)
{
    TestApp t;
    test_app_init(&t, 1920, 1040, 1.0f);
    App *app = t.app;
    test_ligacoes_data(&t);
    test_notes_import(&t, t.db, test_notas_json(t.arena), "2026-11-19 14:00:00");
    Str8 error = {0};
    test_ok(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-12 19:40:00"),
                                  nullptr, &error),
            error);
    test_ok(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-17 20:05:00"),
                                  nullptr, &error),
            error);
    test_answer(&t, "lp-crase-01", "C", "", "2026-11-12 20:10:00");
    test_answer(&t, "lp-crase-03", "certo", "", "2026-11-12 20:14:00");
    test_answer(&t, "lp-crase-05", "certo", "",
                "2026-11-18 20:23:00"); // errada (o gabarito é errado)
    test_answer(&t, "lp-concordancia-02", "certo", "", "2026-11-18 20:44:00");
    t.local = TEST_MAT_DATE;
    u32 lp = test_materia_index(&t, S8(TEST_LP));
    app->state.screen = APP_SCREEN_EDITAL;
    app_set_materia_open(app, (i32) lp, true);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->study.count > 0);
    const Db_Item *crase = nullptr;
    const Db_Item *assunto = nullptr;
    for (u32 i = 0; i < app->cargo.materias[lp].child_count; i++) {
        const Db_Item *child = &app->cargo.materias[lp].children[i];
        if (str8_equal(child->key, S8(TEST_LP "/concordancia-regencia-crase"))) {
            assunto = child;
            for (u32 k = 0; k < child->child_count; k++) {
                if (str8_equal(child->children[k].key,
                               S8(TEST_LP "/concordancia-regencia-crase/crase"))) {
                    crase = &child->children[k];
                }
            }
        }
    }
    ASSERT(crase != nullptr && assunto != nullptr);
    // A folha: 3 questões, 2 certas; a nota e as questões dão os indicadores e o menu (as revisões
    // saíram da linha).
    Materia_Stats leaf = materia_stats(app, crase);
    CHECK(materia_has_menu(app, crase));
    CHECK(materia_marks_width(app, crase) > 0.0f);
    CHECK_EQ_INT(leaf.questions, 3);
    CHECK_EQ_INT(leaf.correct, 2);
    // O assunto: soma das questões (com a concordância).
    Materia_Stats group = materia_stats(app, assunto);
    CHECK_EQ_INT(group.questions, 4);
    CHECK_EQ_INT(group.correct, 3);
    // Um item sem nada: tudo zerado.
    Materia_Stats none = materia_stats(app, &app->cargo.materias[lp].children[0]);
    CHECK_EQ_INT(none.questions, 0);
    CHECK(!materia_has_menu(app, &app->cargo.materias[lp].children[0]));
    CHECK_EQ_INT(materia_marks_width(app, &app->cargo.materias[lp].children[0]), 0);
    // Sem a revisão do banco (outro item), nenhuma coluna aparece como dado.
    CHECK(app_study_of(app, S8("nao-existe")) == nullptr);
    test_app_free(&t);
}

#include "test_evolucao.inc"
#include "test_pecas.inc"
#include "test_edital_materiais.inc"
#include "test_doc_selecao.inc"
#include "test_nucleo.inc"
#include "test_notificacoes.inc"
#include "test_assistente.inc"
#include "test_tutorial.inc"

int main(void)
{
    RUN_TEST(test_chart_scale);
    RUN_TEST(test_chart_empty_kinds);
    RUN_TEST(test_evolucao_real_data);
    RUN_TEST(test_evolucao_escala);
    RUN_TEST(test_evolucao_eight_series);
    RUN_TEST(test_evolucao_logic);
    RUN_TEST(test_doc_chart_inspection);
    RUN_TEST(test_doc_radar_inspection);
    RUN_TEST(test_chart_markers);
    RUN_TEST(test_chart_view);
    RUN_TEST(test_section_header_frameless);
    RUN_TEST(test_edital_no_edit_mode);
    RUN_TEST(test_mat_search_rules);
    RUN_TEST(test_search_index_matches_score);
    RUN_TEST(test_search_index_volume);
    RUN_TEST(test_mat_search_results);
    RUN_TEST(test_mat_search_keyboard);
    RUN_TEST(test_mat_search_load_failure);
    RUN_TEST(test_mat_delete_last_of_group);
    RUN_TEST(test_mat_first_new_key_topic);
    RUN_TEST(test_mat_page_error_retry);
    RUN_TEST(test_mat_save_reveals_closed);
    RUN_TEST(test_mat_popup_conflict);
    RUN_TEST(test_mat_search_long_query);
    RUN_TEST(test_mat_search_keyboard_moves);
    RUN_TEST(test_mat_search_row_failure);
    RUN_TEST(test_mat_types_and_preview);
    RUN_TEST(test_accuracy_color);
    RUN_TEST(test_tone_styles);
    RUN_TEST(test_button_kinds);
    RUN_TEST(test_chart_line_starts_at_axis);
    RUN_TEST(test_chart_line_pixels_touch_axis);
    RUN_TEST(test_chart_hbars_order);
    RUN_TEST(test_chart_hbars_view);
    RUN_TEST(test_chart_tip_place);
    RUN_TEST(test_chart_tip_follows_cursor);
    RUN_TEST(test_evolucao_screen);
    RUN_TEST(test_all_screens_760);
    RUN_TEST(test_all_screens_1280);
    RUN_TEST(test_all_screens_1920);
    RUN_TEST(test_all_screens_4k);
    RUN_TEST(test_layout);
    RUN_TEST(test_menu_collapse);
    RUN_TEST(test_user_message);
    RUN_TEST(test_window_fit);
    RUN_TEST(test_open_and_back);
    RUN_TEST(test_list_keyboard);
    RUN_TEST(test_edital_questions_option);
    RUN_TEST(test_marks_by_agent);
    RUN_TEST(test_marks_rounds);
    RUN_TEST(test_showcase);
    RUN_TEST(test_open_state);
    RUN_TEST(test_tree_keyboard);
    RUN_TEST(test_preferences);
    RUN_TEST(test_without_database);
    RUN_TEST(test_edital_study_failure);
    RUN_TEST(test_failure_reason);
    RUN_TEST(test_database_errors);
    RUN_TEST(test_changed_elsewhere);
    RUN_TEST(test_changed_elsewhere_first_use);
    RUN_TEST(test_changed_elsewhere_missed_signal);
    RUN_TEST(test_edital_topic_menu);
    RUN_TEST(test_nucleo_contract);
    RUN_TEST(test_nucleo_no_db_in_build);
    RUN_TEST(test_nucleo_generations);
    RUN_TEST(test_nucleo_prepare);
    RUN_TEST(test_nucleo_idle_refresh);
    RUN_TEST(test_nucleo_agent_notice_and_refresh);
    RUN_TEST(test_nucleo_agent_show);
    RUN_TEST(test_notif_system_notice);
    RUN_TEST(test_notif_place_switch);
    RUN_TEST(test_notif_stack_queue);
    RUN_TEST(test_notif_close_and_hover);
    RUN_TEST(test_notif_overlay_sheet);
    RUN_TEST(test_notif_visual);
    RUN_TEST(test_notif_compact_lines);
    RUN_TEST(test_notif_database);
    RUN_TEST(test_notif_expired_update);
    RUN_TEST(test_notif_fit_measured);
    RUN_TEST(test_notif_first_frame);
    RUN_TEST(test_notif_undo_paused);
    RUN_TEST(test_notif_ended_pending);
    RUN_TEST(test_assistente_bloqueado);
    RUN_TEST(test_assistente_pedido);
    RUN_TEST(test_assistente_anexo_fechado);
    RUN_TEST(test_assistente_nao_comecou);
    RUN_TEST(test_assistente_sugestao);
    RUN_TEST(test_assistente_conversa);
    RUN_TEST(test_assistente_replica);
    RUN_TEST(test_assistente_configuracoes);
    RUN_TEST(test_assistente_arrastar);
    RUN_TEST(test_assistente_uso);
    RUN_TEST(test_assistente_parado);
    RUN_TEST(test_assistente_alem_do_cache);
    RUN_TEST(test_assistente_redimensionar);
    RUN_TEST(test_tutorial_first_run);
    RUN_TEST(test_tutorial_terminal_scene);
    RUN_TEST(test_tutorial_terminal_rows);
    RUN_TEST(test_tutorial_chapter);
    RUN_TEST(test_tutorial_beacon_settles);
    RUN_TEST(test_tutorial_complete_tour);
    RUN_TEST(test_tutorial_edital_request);
    RUN_TEST(test_tutorial_analysis_real);
    RUN_TEST(test_tutorial_prepare_day);
    RUN_TEST(test_tutorial_closed_midway);
    RUN_TEST(test_tutorial_real_date);
    RUN_TEST(test_tutorial_tall_highlight);
    RUN_TEST(test_tutorial_returns_place);
    RUN_TEST(test_crono_obj_notice);
    RUN_TEST(test_crono_preparacao);
    RUN_TEST(test_crono_preparacao_sozinha);
    RUN_TEST(test_crono_antecipar);
    RUN_TEST(test_nucleo_cargo_switch_elsewhere);
    RUN_TEST(test_nucleo_material_popup_reload);
    RUN_TEST(test_nucleo_writes_many_recovered);
    RUN_TEST(test_nucleo_write_queue_busy);
    RUN_TEST(test_nucleo_youtube_ocupado);
    RUN_TEST(test_nucleo_material_editado_na_fila);
    RUN_TEST(test_nucleo_material_conflito_na_fila);
    RUN_TEST(test_nucleo_write_queue_refused);
    RUN_TEST(test_nucleo_favorita_na_fila);
    RUN_TEST(test_nucleo_revisao_trocada_na_fila);
    RUN_TEST(test_nucleo_writes_drop);
    RUN_TEST(test_nucleo_write_queue_recovery);
    RUN_TEST(test_nucleo_material_writes_busy);
    RUN_TEST(test_nucleo_periodic_poll);
    RUN_TEST(test_nucleo_personalizacao);
    RUN_TEST(test_nucleo_settings_elsewhere);
    RUN_TEST(test_nucleo_end_to_end);
    RUN_TEST(test_nucleo_config_switch);
    RUN_TEST(test_nucleo_pedido_na_fila);
    RUN_TEST(test_nucleo_config_requests);
    RUN_TEST(test_nucleo_config_pre_edital);
    RUN_TEST(test_animations_settle);
    RUN_TEST(test_ctrl_hold);
    RUN_TEST(test_frame_rhythm);
    RUN_TEST(test_frame_same_skipped);
    RUN_TEST(test_canvas_difference_unknown);
    RUN_TEST(test_backdrop_resize);
    RUN_TEST(test_crono_days);
    RUN_TEST(test_crono_edital_back);
    RUN_TEST(test_crono_modes);
    RUN_TEST(test_crono_superseded);
    RUN_TEST(test_crono_progress);
    RUN_TEST(test_crono_agent_request);
    RUN_TEST(test_crono_reload);
    RUN_TEST(test_crono_empty);
    RUN_TEST(test_config_request_texts);
    RUN_TEST(test_splash_attach);
    RUN_TEST(test_crono_settle);
    RUN_TEST(test_crono_block_note);
    RUN_TEST(test_crono_note_slots);
    RUN_TEST(test_crono_links);
    RUN_TEST(test_crono_auto_done);
    RUN_TEST(test_crono_material_studied);
    RUN_TEST(test_crono_areas_keyboard);
    RUN_TEST(test_edital_columns);
    RUN_TEST(test_wrap_long_word);
    RUN_TEST(test_edital_names_lines);
    RUN_TEST(test_edital_volume);
    RUN_TEST(test_selos_done_phase);
    RUN_TEST(test_selos_colors);
    RUN_TEST(test_theme_pixels);
    RUN_TEST(test_theme_contrast);
    RUN_TEST(test_effective_scale);
    RUN_TEST(test_wide_column);
    RUN_TEST(test_shortcuts);
    RUN_TEST(test_empty_targets);
    RUN_TEST(test_stride);
    RUN_TEST(test_semantic_screens);
    RUN_TEST(test_deterministic);
    RUN_TEST(test_memory_stable);
    RUN_TEST(test_date_weekday);
    RUN_TEST(test_dates);
    RUN_TEST(test_formats);
    RUN_TEST(test_edital_texts);
    RUN_TEST(test_icons);
    RUN_TEST(test_cap_heights);
    RUN_TEST(test_fonts);
    RUN_TEST(test_screen_table);
    RUN_TEST(test_io_requests);
    RUN_TEST(test_image_cache);
    RUN_TEST(test_combobox);
    RUN_TEST(test_text_field_and_segmented);
    RUN_TEST(test_materiais_long_list);
    RUN_TEST(test_materiais_formats);
    RUN_TEST(test_materiais_navigation);
    RUN_TEST(test_materiais_semantic);
    RUN_TEST(test_materiais_studied);
    RUN_TEST(test_marks_by_plan);
    RUN_TEST(test_materiais_proprio_tema);
    RUN_TEST(test_materiais_popup);
    RUN_TEST(test_materiais_youtube);
    RUN_TEST(test_atualizacao_versoes);
    RUN_TEST(test_atualizacao_busca);
    RUN_TEST(test_atualizacao_relato);
    RUN_TEST(test_prompt_configuracao);
    RUN_TEST(test_materiais_miniatura_sob_demanda);
    RUN_TEST(test_materiais_youtube_portal);
    RUN_TEST(test_materiais_reload);
    RUN_TEST(test_materiais_screens);
    RUN_TEST(test_notas_from_crono);
    RUN_TEST(test_notas_texts);
    RUN_TEST(test_notas_list);
    RUN_TEST(test_notas_navigation);
    RUN_TEST(test_notas_favorite_and_review);
    RUN_TEST(test_notas_open_retry);
    RUN_TEST(test_notas_context_menu);
    RUN_TEST(test_edital_item_menu);
    RUN_TEST(test_notas_toc);
    RUN_TEST(test_notas_reload);
    RUN_TEST(test_notas_empty);
    RUN_TEST(test_notas_busca_e_filtros);
    RUN_TEST(test_notas_linhas_medidas);
    RUN_TEST(test_notas_versoes_e_revisoes);
    RUN_TEST(test_notas_volume);
    RUN_TEST(test_doc_line_breaks);
    RUN_TEST(test_doc_compose);
    RUN_TEST(test_doc_anchors);
    RUN_TEST(test_doc_semantic_names);
    RUN_TEST(test_doc_image_failed);
    RUN_TEST(test_doc_visible_text);
    RUN_TEST(test_doc_folds);
    RUN_TEST(test_doc_study);
    RUN_TEST(test_doc_marks);
    RUN_TEST(test_doc_links_and_notes);
    RUN_TEST(test_doc_many_notes);
    RUN_TEST(test_doc_paint_visible);
    RUN_TEST(test_doc_chart_format);
    RUN_TEST(test_doc_vitrine);
    RUN_TEST(test_doc_select_stream);
    RUN_TEST(test_doc_emoji);
    RUN_TEST(test_doc_select_table_heads);
    RUN_TEST(test_doc_select_drag_across_blocks);
    RUN_TEST(test_doc_select_word_paragraph_shift);
    RUN_TEST(test_doc_select_all_and_cursor);
    scratch_release_thread();
    return test_finish("app");
}
