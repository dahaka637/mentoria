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
#include "svg/svg.c"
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

// ---- As marcações (app_tinta.c)
// ------------------------------------------------------------------

// Uma tecla com modificadores (o Ctrl+Z das marcações).
static void tq_key_mods(TQ *t, Key key, u32 mods)
{
    ASSERT(t->event_count + 2u <= TQ_MAX_EVENTS);
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods};
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods};
    t->input.mods = 0;
    tq_frame(t);
    tq_settle(t);
}

// Um arrasto com `button` pelos `count` pontos (px), um quadro por ponto, como a mão: aperta no
// primeiro, anda pelos outros e solta no último.
static void tq_drag(TQ *t, const V2 *points, u32 count, MouseButton button)
{
    for (u32 i = 0; i < count; i++) {
        t->input.mouse_position = points[i];
        t->input.mouse_inside = true;
        t->events[t->event_count++] =
            (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = points[i]};
        if (i == 0) {
            t->input.mouse_buttons |= 1u << button;
            t->events[t->event_count++] = (InputEvent) {
                .kind = INPUT_EVENT_MOUSE_DOWN, .button = button, .position = points[i]};
        }
        if (i + 1u == count) {
            t->input.mouse_buttons &= ~(1u << button);
            t->events[t->event_count++] = (InputEvent) {
                .kind = INPUT_EVENT_MOUSE_UP, .button = button, .position = points[i]};
        }
        tq_frame(t);
    }
    tq_settle(t);
}

// O lugar `kind` (com a chave `key`) do último quadro desenhado; nullptr se não está.
static const App_InkSpot *tq_spot(TQ *t, App_InkAt kind, Str8 key)
{
    const App_InkFrame *f = app_ink_shown(&t->app->ink);
    for (u32 i = 0; i < f->count; i++) {
        if (f->spots[i].kind == kind && str8_equal(f->spots[i].key, key)) {
            return &f->spots[i];
        }
    }
    return nullptr;
}

static u32 tq_ink_rows(TQ *t)
{
    Db_InkStrokes rows = {0};
    Str8 error = {0};
    CHECK(db_ink_load(t->db, t->arena, S8("bateria:" TQ_BATTERY), &rows, &error));
    return rows.count;
}

// As marcações na bateria: o marca-texto no enunciado e o lápis numa alternativa (G e L), cada um
// preso ao texto em que foi feito e gravado ao soltar (o toque sem arrasto, com a ferramenta na
// mão, continua escolhendo a alternativa); depois de responder (o veredito e o porquê entram no
// meio), o traço da alternativa continua sobre ela; a borracha (O) apaga o traço que toca, Ctrl+Z o
// traz de volta e Ctrl+Shift+Z apaga de novo; o "Limpar tudo" apaga o escopo e o desfazer o
// devolve; o Esc volta ao mouse sem sair da questão.
TEST(test_questoes_marcacoes)
{
    TQ t;
    tq_init(&t, true, 1280, 800);
    tq_open(&t);
    App_Ink *ink = &t.app->ink;
    const Db_Question *first = quest_current(&t.app->quest);
    CHECK(first != nullptr);
    if (first == nullptr) {
        tq_free(&t);
        return;
    }
    Str8 question = str8_copy(t.arena, first->key);
    CHECK(ink->active || ink->was_active);
    // Sem traços e sem ferramenta, a tela não registra lugar nenhum (nem mede as palavras).
    CHECK_EQ_INT(app_ink_shown(ink)->count, 0);
    // O marca-texto, de lado a lado na primeira linha do enunciado.
    tq_key(&t, KEY_G);
    CHECK_EQ_INT(ink->tool, APP_INK_MARKER);
    const App_InkSpot *statement = tq_spot(&t, APP_INK_AT_STATEMENT, question);
    CHECK(statement != nullptr);
    if (statement == nullptr) {
        tq_free(&t);
        return;
    }
    f32 y = statement->rect.y0 + 10.0f;
    V2 mark[] = {{statement->rect.x0 + 8.0f, y},
                 {statement->rect.x0 + 60.0f, y},
                 {statement->rect.x0 + 140.0f, y + 1.0f},
                 {statement->rect.x0 + 220.0f, y}};
    tq_drag(&t, mark, ARRAY_COUNT(mark), MOUSE_BUTTON_LEFT);
    CHECK_EQ_INT(ink->count, 1);
    CHECK(ink->strokes[0].marker);
    CHECK_EQ_INT(ink->strokes[0].anchors[0].kind, APP_INK_AT_STATEMENT);
    CHECK(ink->strokes[0].point_count >= 4); // os do meio entram a cada 6 dp, no máximo
    CHECK_EQ_INT(tq_ink_rows(&t), 1);
    // O lápis, um risco sobre o começo da alternativa C (a terceira).
    tq_key(&t, KEY_L);
    CHECK_EQ_INT(ink->tool, APP_INK_PENCIL);
    Str8 option = str8_fmt(t.arena, "%.*s#2", (int) question.len, (const char *) question.data);
    const App_InkSpot *c = tq_spot(&t, APP_INK_AT_OPTION, option);
    CHECK(c != nullptr);
    if (c == nullptr) {
        tq_free(&t);
        return;
    }
    f32 cy = (c->rect.y0 + c->rect.y1) * 0.5f;
    V2 line[] = {{c->rect.x0 + 2.0f, cy}, {c->rect.x0 + 40.0f, cy}, {c->rect.x0 + 80.0f, cy}};
    tq_drag(&t, line, ARRAY_COUNT(line), MOUSE_BUTTON_LEFT);
    CHECK_EQ_INT(ink->count, 2);
    CHECK(!ink->strokes[1].marker);
    CHECK_EQ_INT(ink->strokes[1].anchors[0].kind, APP_INK_AT_OPTION);
    CHECK_EQ_INT(tq_ink_rows(&t), 2);
    // O arrasto com a ferramenta não escolhe a alternativa: o traço é que fica. O toque sem arrasto
    // é o clique de sempre: escolhe a alternativa A e não deixa traço.
    CHECK_EQ_INT(t.app->quest.slots[t.app->quest.current].chosen, -1);
    Str8 option_a = str8_fmt(t.arena, "%.*s#0", (int) question.len, (const char *) question.data);
    const App_InkSpot *a = tq_spot(&t, APP_INK_AT_OPTION, option_a);
    CHECK(a != nullptr);
    if (a != nullptr) {
        V2 tap = v2(a->rect.x0 + 20.0f, (a->rect.y0 + a->rect.y1) * 0.5f);
        CHECK(app_ink_on_sheet(app_ink_shown(ink), tap));
        tq_click(&t, tap, MOUSE_BUTTON_LEFT);
        CHECK_EQ_INT(t.app->quest.slots[t.app->quest.current].chosen, 0);
        CHECK_EQ_INT(ink->count, 2);
        CHECK_EQ_INT(ink->tool, APP_INK_PENCIL);
    }
    // Um risco na margem, à esquerda da alternativa C (longe do texto dela): ele se prende à C.
    c = tq_spot(&t, APP_INK_AT_OPTION, option);
    V2 margin_at = {0};
    if (c != nullptr) {
        f32 mx = c->rect.x0 - 50.0f;
        f32 my = (c->rect.y0 + c->rect.y1) * 0.5f;
        CHECK(app_ink_on_sheet(app_ink_shown(ink), v2(mx, my - 8.0f)));
        V2 tick[] = {{mx, my - 8.0f}, {mx, my}, {mx, my + 8.0f}};
        tq_drag(&t, tick, ARRAY_COUNT(tick), MOUSE_BUTTON_LEFT);
        CHECK_EQ_INT(ink->count, 3);
        c = tq_spot(&t, APP_INK_AT_OPTION, option);
        if (ink->count == 3 && c != nullptr) {
            CHECK_EQ_INT(ink->strokes[2].anchors[0].kind, APP_INK_AT_OPTION);
            margin_at = v2_sub(ink->strokes[2].shown[0], v2(c->rect.x0, c->rect.y0));
        }
    }
    // Responder: o veredito entra antes das alternativas e elas ganham o porquê; o traço do lápis
    // continua sobre a alternativa C (o lugar dela desceu), e o risco da margem desceu com ela.
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(ink->tool, APP_INK_NONE);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_QUESTOES); // o Esc foi das marcações
    tq_key(&t, KEY_B);
    tq_key(&t, KEY_ENTER);
    tq_settle(&t);
    c = tq_spot(&t, APP_INK_AT_OPTION, option);
    CHECK(c != nullptr && ink->strokes[1].shown_count > 0);
    if (c != nullptr && ink->strokes[1].shown_count > 0) {
        V2 p = ink->strokes[1].shown[0];
        CHECK(p.x >= c->rect.x0 - 1.0f && p.x <= c->rect.x1 && p.y >= c->rect.y0 &&
              p.y <= c->rect.y1);
    }
    if (c != nullptr && ink->count == 3 && ink->strokes[2].shown_count > 0) {
        V2 now = v2_sub(ink->strokes[2].shown[0], v2(c->rect.x0, c->rect.y0));
        CHECK(fabsf(now.x - margin_at.x) < 0.5f && fabsf(now.y - margin_at.y) < 0.5f);
    }
    // O risco da margem sai pelo desfazer (o último traço feito).
    tq_key_mods(&t, KEY_Z, MOD_CTRL);
    CHECK(ink->count == 3 && ink->strokes[2].erased);
    CHECK_EQ_INT(tq_ink_rows(&t), 2);
    // A borracha apaga o traço que toca e grava ao soltar.
    tq_key(&t, KEY_O);
    CHECK_EQ_INT(ink->tool, APP_INK_ERASER);
    V2 at = ink->strokes[1].shown_count > 0 ? ink->strokes[1].shown[0] : v2(0.0f, 0.0f);
    V2 rub[] = {at, v2(at.x + 4.0f, at.y)};
    tq_drag(&t, rub, ARRAY_COUNT(rub), MOUSE_BUTTON_LEFT);
    CHECK(ink->strokes[1].erased && !ink->strokes[0].erased);
    CHECK_EQ_INT(tq_ink_rows(&t), 1);
    // Ctrl+Z traz de volta; Ctrl+Shift+Z apaga de novo.
    tq_key_mods(&t, KEY_Z, MOD_CTRL);
    CHECK(!ink->strokes[1].erased);
    CHECK_EQ_INT(tq_ink_rows(&t), 2);
    tq_key_mods(&t, KEY_Z, MOD_CTRL | MOD_SHIFT);
    CHECK(ink->strokes[1].erased);
    CHECK_EQ_INT(tq_ink_rows(&t), 1);
    // "Limpar tudo" (pela confirmação): o escopo fica vazio; o desfazer devolve o que estava à
    // vista.
    app_confirm_open(t.app, APP_CONFIRM_INK_CLEAR, 1, S8("desta bateria"), 0);
    app_confirm_run(t.app);
    tq_settle(&t);
    CHECK_EQ_INT(tq_ink_rows(&t), 0);
    tq_key_mods(&t, KEY_Z, MOD_CTRL);
    CHECK_EQ_INT(tq_ink_rows(&t), 1);
    CHECK(!ink->strokes[0].erased && ink->strokes[1].erased);
    tq_free(&t);
}

// A roda sobre a página, `lines` linhas (> 0 sobe), com a animação até o fim.
static void tq_wheel(TQ *t, f32 lines)
{
    V2 p = v2(640.0f, 300.0f);
    t->input.mouse_position = p;
    t->input.mouse_inside = true;
    t->events[t->event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = {0.0f, lines}};
    tq_frame(t);
    for (u32 i = 0; i < 40 && t->output.animating; i++) {
        tq_frame(t);
    }
}

// Os bytes das máscaras guardadas dos traços (a conta de app_ink_mask).
static u64 tq_mask_bytes(const App_Ink *ink)
{
    u64 total = 0;
    for (u32 i = 0; i < ink->count; i++) {
        const App_InkStroke *s = &ink->strokes[i];
        if (s->mask != nullptr) {
            total += (u64) s->mask_w * (u64) s->mask_h + (u64) s->mask_count * (sizeof(V2) + 1u);
        }
    }
    return total;
}

// Rolar a página com traços (a animação, quadro a quadro) não refaz máscara nenhuma: a rolagem só
// as desloca, e o traço continua sobre a palavra. O traço em curso, refeito a cada ponto, não deixa
// lixo nas máscaras guardadas. Passado o limite delas, todas saem no começo da pintura seguinte e
// só as à vista são refeitas: a do traço fora da área fica para quando ele voltar (e, se só as à
// vista já passam do limite, ele cresce, sem refazer tudo a cada quadro).
TEST(test_marcacoes_rolagem)
{
    TQ t;
    tq_init(&t, true, 1280, 560);
    app_set_reduce_motion(t.app, false);
    tq_open(&t);
    App_Ink *ink = &t.app->ink;
    const Db_Question *first = quest_current(&t.app->quest);
    CHECK(first != nullptr);
    if (first == nullptr) {
        tq_free(&t);
        return;
    }
    tq_key(&t, KEY_G);
    // O texto-base da primeira questão, no alto da página (o enunciado vem depois dele).
    const App_InkFrame *shown = app_ink_shown(ink);
    Str8 text = {0};
    for (u32 i = 0; i < shown->count; i++) {
        if (shown->spots[i].kind == APP_INK_AT_TEXT) {
            text = str8_copy(t.arena, shown->spots[i].key);
            break;
        }
    }
    const App_InkSpot *base = tq_spot(&t, APP_INK_AT_TEXT, text);
    CHECK(base != nullptr);
    if (base == nullptr) {
        tq_free(&t);
        return;
    }
    f32 x0 = base->rect.x0;
    f32 y = base->rect.y0 + 10.0f;
    V2 mark[] = {{x0 + 8.0f, y}, {x0 + 160.0f, y}, {x0 + 320.0f, y + 1.0f}, {x0 + 480.0f, y}};
    tq_drag(&t, mark, ARRAY_COUNT(mark), MOUSE_BUTTON_LEFT);
    tq_key(&t, KEY_L);
    V2 squiggle[48];
    for (u32 i = 0; i < ARRAY_COUNT(squiggle); i++) {
        squiggle[i] = v2(x0 + 20.0f + (f32) i * 12.0f, y + 30.0f + 14.0f * sinf((f32) i * 0.6f));
    }
    tq_drag(&t, squiggle, ARRAY_COUNT(squiggle), MOUSE_BUTTON_LEFT);
    CHECK_EQ_INT(ink->count, 2);
    if (ink->count != 2) {
        tq_free(&t);
        return;
    }
    // Só as máscaras dos dois traços: as do traço em curso (uma por ponto) ficaram de fora.
    CHECK(ink->strokes[0].mask != nullptr && ink->strokes[1].mask != nullptr);
    CHECK(ink->mask_bytes == tq_mask_bytes(ink));
    // Descer e subir rolando, quadro a quadro: nenhuma máscara refeita, o traço no mesmo lugar do
    // texto-base.
    base = tq_spot(&t, APP_INK_AT_TEXT, text); // o registro é do último quadro
    CHECK(base != nullptr && ink->strokes[0].shown_count > 0);
    if (base == nullptr || ink->strokes[0].shown_count == 0) {
        tq_free(&t);
        return;
    }
    V2 at = v2_sub(ink->strokes[0].shown[0], v2(base->rect.x0, base->rect.y0));
    u64 serial = ink->mask_serial;
    tq_wheel(&t, -1.0f);
    tq_wheel(&t, -1.0f);
    UI_Scroll down = ui_scroll(t.app->ui, t.app->content_id);
    CHECK(down.offset > 0.0f);
    base = tq_spot(&t, APP_INK_AT_TEXT, text);
    if (base != nullptr && ink->strokes[0].shown_count > 0) {
        V2 now = v2_sub(ink->strokes[0].shown[0], v2(base->rect.x0, base->rect.y0));
        CHECK(fabsf(now.x - at.x) < 0.01f && fabsf(now.y - at.y) < 0.01f);
    }
    tq_wheel(&t, 1.0f);
    tq_wheel(&t, 1.0f);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset == 0.0f);
    CHECK(ink->mask_serial == serial);
    // No fim da página, o marca-texto do começo do texto-base sai da área que desenha.
    for (u32 i = 0; i < 12 && ui_scroll(t.app->ui, t.app->content_id).offset <
                                  ui_scroll(t.app->ui, t.app->content_id).max;
         i++) {
        tq_wheel(&t, -1.0f);
    }
    const App_InkFrame *f = app_ink_shown(ink);
    f32 reach = app_ink_reach(&ink->strokes[0], f->scale);
    CHECK(ink->strokes[0].shown_box.y1 + reach < f->canvas.y0);
    // O limite das máscaras passou: a pintura seguinte tira todas e refaz só a do lápis, que
    // continua à vista; a do marca-texto volta quando ele volta.
    bool pencil_shown =
        ink->strokes[1].shown_box.y1 + app_ink_reach(&ink->strokes[1], f->scale) >= f->canvas.y0;
    ink->mask_budget = 1;
    tq_frame(&t);
    CHECK(ink->strokes[0].mask == nullptr);
    CHECK((ink->strokes[1].mask != nullptr) == pencil_shown);
    // Se só as à vista já passam do limite, ele cresce: o quadro seguinte não refaz nada.
    CHECK(ink->mask_budget >= ink->mask_bytes);
    u64 after = ink->mask_serial;
    tq_frame(&t);
    CHECK(ink->mask_serial == after);
    ink->mask_budget = APP_INK_MASK_BUDGET;
    for (u32 i = 0; i < 12 && ui_scroll(t.app->ui, t.app->content_id).offset > 0.0f; i++) {
        tq_wheel(&t, 1.0f);
    }
    CHECK(ink->strokes[0].mask != nullptr && ink->strokes[1].mask != nullptr);
    CHECK(ink->mask_bytes == tq_mask_bytes(ink));
    tq_free(&t);
}

// O traço em curso é rasterizado aos pedaços: a cada ponto novo, o que já está na máscara continua
// lá (os suavizados até 4n − 4 dos n pontos assentados; o resto é a ponta, pintada na camada do
// quadro), sem refazer o traço inteiro. O que aparece enquanto ele é desenhado é o que fica depois
// de solto (rasterizado inteiro): os mesmos pixels, a menos do arredondamento.
static void tq_live_matches(TQ *t, Key tool, bool marker)
{
    App_Ink *ink = &t->app->ink;
    tq_key(t, tool);
    const App_InkFrame *shown = app_ink_shown(ink);
    Str8 text = {0};
    for (u32 i = 0; i < shown->count; i++) {
        if (shown->spots[i].kind == APP_INK_AT_TEXT) {
            text = str8_copy(t->arena, shown->spots[i].key);
            break;
        }
    }
    const App_InkSpot *base = tq_spot(t, APP_INK_AT_TEXT, text);
    CHECK(base != nullptr);
    if (base == nullptr) {
        return;
    }
    V2 at = v2(base->rect.x0 + 40.0f, base->rect.y0 + 30.0f);
    u32 before = ink->count;
    enum {
        POINTS = 40
    };
    V2 points[POINTS];
    for (u32 i = 0; i < POINTS; i++) {
        f32 k = (f32) i;
        points[i] = v2(at.x + k * 11.0f, at.y + (marker ? 2.0f : 26.0f) * sinf(k * 0.45f));
    }
    t->input.mouse_inside = true;
    bool steady = true;
    for (u32 i = 0; i < POINTS; i++) {
        t->input.mouse_position = points[i];
        t->events[t->event_count++] =
            (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = points[i]};
        if (i == 0) {
            t->input.mouse_buttons |= 1u << MOUSE_BUTTON_LEFT;
            t->events[t->event_count++] = (InputEvent) {
                .kind = INPUT_EVENT_MOUSE_DOWN, .button = MOUSE_BUTTON_LEFT, .position = points[i]};
        }
        tq_frame(t);
        u32 settled = ink->live_settled;
        if (ink->drawing && settled > 0) {
            steady = steady && ink->live.mask_count == settled && !ink->live_full;
            if (settled >= 3) {
                steady = steady && ink->live_smooth_done == 4u * settled - 4u;
            }
        }
    }
    CHECK(ink->drawing && ink->live.shown_count > 10);
    CHECK(steady);
    // O quadro do traço em curso, inteiro, e o retângulo dele.
    RectI box = {(i32) ink->live.shown_box.x0 - 24, (i32) ink->live.shown_box.y0 - 24,
                 (i32) ink->live.shown_box.x1 + 24, (i32) ink->live.shown_box.y1 + 24};
    box = recti_intersect(box, (RectI) {0, 0, t->target.width, t->target.height});
    u64 pixels = (u64) t->target.width * (u64) t->target.height;
    u32 *drawing = PUSH_ARRAY_NO_ZERO(t->arena, u32, pixels);
    memcpy(drawing, t->target.pixels, sizeof(u32) * pixels);
    // Solta no mesmo ponto: o traço feito, rasterizado inteiro.
    t->input.mouse_buttons = 0;
    t->events[t->event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_UP, .button = MOUSE_BUTTON_LEFT, .position = points[POINTS - 1]};
    tq_frame(t);
    tq_settle(t);
    CHECK_EQ_INT(ink->count, before + 1u);
    u32 off = 0;
    for (i32 y = box.y0; y < box.y1; y++) {
        for (i32 x = box.x0; x < box.x1; x++) {
            u64 at_px = (u64) y * (u64) t->target.width + (u64) x;
            u32 a = drawing[at_px];
            u32 b = t->target.pixels[at_px];
            u32 worst = 0;
            for (u32 shift = 0; shift < 24; shift += 8) {
                i32 d = (i32) ((a >> shift) & 0xFFu) - (i32) ((b >> shift) & 0xFFu);
                worst = MAX(worst, (u32) (d < 0 ? -d : d));
            }
            off += worst > 48u ? 1u : 0u;
        }
    }
    // Quase nada além da borda: menos de 0,2% dos pixels em volta do traço.
    CHECK((u64) off * 500u <= (u64) (box.x1 - box.x0) * (u64) (box.y1 - box.y0));
    tq_key(t, KEY_ESCAPE);
}

TEST(test_marcacoes_traco_em_curso)
{
    TQ t;
    tq_init(&t, true, 1280, 800);
    tq_open(&t);
    tq_live_matches(&t, KEY_L, false);
    tq_live_matches(&t, KEY_G, true);
    tq_free(&t);
}

// ---- A pintura das marcações ------------------------------------------------------------------

// A distância de `p` à poligonal `pts` (n), na força bruta (a referência das contas de cobertura).
static f32 tq_polyline_distance(V2 p, const V2 *pts, u32 n)
{
    f32 best = 1e30f;
    for (u32 k = 0; k < n; k++) {
        V2 b = k + 1u < n ? pts[k + 1u] : pts[k];
        best = MIN(best, sqrtf(app_ink_segment_distance2(p, pts[k], b)));
    }
    return best;
}

// Um traço pelos `count` pontos (px), com até `per_frame` movimentos por quadro (o mouse manda
// vários entre dois quadros): aperta no primeiro, solta no último.
static void tq_stroke(TQ *t, const V2 *points, u32 count, MouseButton button, u32 per_frame)
{
    t->input.mouse_inside = true;
    for (u32 i = 0; i < count;) {
        for (u32 k = 0; k < per_frame && i < count; k++, i++) {
            t->input.mouse_position = points[i];
            t->events[t->event_count++] =
                (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = points[i]};
            if (i == 0) {
                t->input.mouse_buttons |= 1u << button;
                t->events[t->event_count++] = (InputEvent) {
                    .kind = INPUT_EVENT_MOUSE_DOWN, .button = button, .position = points[i]};
            }
        }
        if (i == count) {
            t->input.mouse_buttons &= ~(1u << button);
            t->events[t->event_count++] = (InputEvent) {
                .kind = INPUT_EVENT_MOUSE_UP, .button = button, .position = points[count - 1u]};
        }
        tq_frame(t);
    }
    tq_settle(t);
}

// O canto de um quadrado de side × side px no fim da área que desenha (embaixo, à direita, antes da
// barra de rolagem), onde os testes da pintura desenham.
static V2 tq_ink_corner(TQ *t, f32 side)
{
    const App_InkFrame *f = app_ink_shown(&t->app->ink);
    return v2(floorf(f->canvas.x1 - f->bar - side - 24.0f), floorf(f->canvas.y1 - side - 24.0f));
}

static u32 tq_pixel(TQ *t, V2 p)
{
    return t->target.pixels[(i64) floorf(p.y) * t->target.stride + (i64) floorf(p.x)];
}

// Grava a tela em <pasta de TEST_INK_PNG>/<name>.png (sem a variável, nada).
static void tq_ink_png(TQ *t, const char *name)
{
    const char *dir = getenv("TEST_INK_PNG");
    if (dir == nullptr) {
        return;
    }
    Str8 error = {0};
    Str8 path = str8_fmt(t->arena, "%s/%s.png", dir, name);
    if (!file_write_atomic(t->arena, path, png_encode(t->arena, t->target), &error)) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
}

// A cobertura da tinta: a cápsula tem a borda de 1 px no lugar exato (clamp(r + 0,5 − d)); a
// união de um zigue-zague de dobras fechadas para os dois lados é a da distância à poligonal, pixel
// a pixel (nenhum furo nas dobras, as pontas e as dobras redondas), e não depende da ordem dos
// trechos.
static void tq_ink_coverage(void)
{
    Arena *arena = arena_create(0);
    enum {
        SIDE = 96
    };
    u8 *m = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    app_ink_capsule(m, SIDE, SIDE, SIDE, v2(20.5f, 48.5f), v2(76.5f, 48.5f), 6.0f);
    CHECK_EQ_INT(m[48 * SIDE + 48], 255);
    CHECK_EQ_INT(m[(48 - 5) * SIDE + 48], 255); // d = 5: dentro da borda
    CHECK_EQ_INT(m[(48 + 6) * SIDE + 48], 128); // d = 6: o meio da borda
    CHECK_EQ_INT(m[(48 - 7) * SIDE + 48], 0);   // d = 7: fora
    CHECK_EQ_INT(m[48 * SIDE + 13], 0);         // além da ponta redonda (d = 7)
    CHECK_EQ_INT(m[48 * SIDE + 14], 128);       // a ponta: d = 6
    // O zigue-zague: dobras de 120° para os dois lados, e um ponto que volta sobre o caminho.
    V2 zig[] = {{12.0f, 20.0f}, {30.0f, 70.0f}, {48.0f, 22.0f}, {50.0f, 80.0f},
                {70.0f, 30.0f}, {84.0f, 76.0f}, {60.0f, 60.0f}};
    u32 n = ARRAY_COUNT(zig);
    f32 r = 4.5f;
    u8 *a = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    u8 *b = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    for (u32 k = 0; k + 1u < n; k++) {
        app_ink_capsule(a, SIDE, SIDE, SIDE, zig[k], zig[k + 1u], r);
        app_ink_capsule(b, SIDE, SIDE, SIDE, zig[n - 2u - k], zig[n - 1u - k], r);
    }
    u32 worst = 0;
    for (i32 y = 0; y < SIDE; y++) {
        for (i32 x = 0; x < SIDE; x++) {
            f32 d = tq_polyline_distance(v2((f32) x + 0.5f, (f32) y + 0.5f), zig, n);
            f32 want = f32_clamp(r + 0.5f - d, 0.0f, 1.0f) * 255.0f;
            f32 diff = fabsf((f32) a[y * SIDE + x] - want);
            worst = MAX(worst, (u32) (diff + 0.5f));
        }
    }
    CHECK(worst <= 1u); // o arredondamento de 1/255
    CHECK(memcmp(a, b, (u64) SIDE * SIDE) == 0);
    arena_destroy(arena);
}

// O traço na tela: os marca-textos da mesma cor que se cruzam pintados uma vez só (o cruzamento
// tem a cor de um traço sozinho sobre o mesmo fundo); o lápis em zigue-zague sem furo (o centro é a
// cor cheia em cada vértice da poligonal desenhada); e a borracha que acerta um traço apaga o
// conjunto ligado a ele (os da mesma ferramenta e cor que se tocam), não o que só encosta noutro de
// outra ferramenta nem o da mesma cor longe deles; o desfazer traz o conjunto inteiro.
static void tq_ink_screen(bool dark)
{
    TQ t;
    tq_init(&t, true, 1280, 800);
    app_set_theme(t.app, dark ? APP_THEME_DARK : APP_THEME_LIGHT);
    tq_open(&t);
    App_Ink *ink = &t.app->ink;
    tq_key(&t, KEY_G);
    CHECK_EQ_INT(ink->tool, APP_INK_MARKER);
    V2 at = tq_ink_corner(&t, 400.0f);
    V2 center = v2(at.x + 100.5f, at.y + 100.5f);
    u32 before = tq_pixel(&t, center);
    // O X do marca-texto: dois traços da mesma cor. O cruzamento, com o segundo por cima, continua
    // da cor que tinha só com o primeiro (a tinta não dobra), e o fundo mudou com o primeiro.
    V2 one[24];
    V2 two[24];
    for (u32 i = 0; i < 24; i++) {
        f32 k = (f32) i / 23.0f;
        one[i] = v2(at.x + 20.0f + 160.0f * k, at.y + 20.0f + 160.0f * k);
        two[i] = v2(at.x + 180.0f - 160.0f * k, at.y + 20.0f + 160.0f * k);
    }
    tq_stroke(&t, one, 24, MOUSE_BUTTON_LEFT, 6);
    u32 single = tq_pixel(&t, center);
    CHECK(single != before);
    tq_stroke(&t, two, 24, MOUSE_BUTTON_LEFT, 6);
    CHECK_EQ_INT(ink->count, 2);
    CHECK_EQ_INT(tq_pixel(&t, center), single);
    // O lápis em zigue-zague, de dobras fechadas para os dois lados, ao lado do X (4 dp: o centro
    // cheio a 0,71 px de cada vértice, na escala da janela do teste).
    tq_key(&t, KEY_L);
    ink->prefs.pencil_size = 4.0f;
    V2 zig[] = {{at.x + 10.0f, at.y + 190.0f},  {at.x + 40.0f, at.y + 120.0f},
                {at.x + 70.0f, at.y + 190.0f},  {at.x + 100.0f, at.y + 125.0f},
                {at.x + 130.0f, at.y + 195.0f}, {at.x + 160.0f, at.y + 120.0f},
                {at.x + 190.0f, at.y + 190.0f}};
    tq_stroke(&t, zig, ARRAY_COUNT(zig), MOUSE_BUTTON_LEFT, 2);
    CHECK_EQ_INT(ink->count, 3);
    if (ink->count == 3) {
        const App_InkStroke *s = &ink->strokes[2];
        App_InkPolyline poly = app_ink_polyline(t.arena, s->shown, s->shown_break, s->shown_count);
        u32 pencil = ink->prefs.pencil_color & 0x00FFFFFFu;
        u32 holes = 0;
        for (u32 k = 0; k < poly.count; k++) {
            holes += (tq_pixel(&t, poly.points[k]) & 0x00FFFFFFu) != pencil; // a tela é XRGB
        }
        CHECK_EQ_INT(holes, 0);
    }
    tq_ink_png(&t, dark ? "marcacoes-desenho-escuro" : "marcacoes-desenho-claro");
    // A borracha: um toque no primeiro marca-texto, longe do lápis.
    tq_key(&t, KEY_G);
    V2 far[] = {{at.x + 300.0f, at.y + 20.0f},
                {at.x + 300.0f, at.y + 60.0f},
                {at.x + 300.0f, at.y + 100.0f}};
    if (at.x + 320.0f < app_ink_shown(ink)->canvas.x1) {
        tq_stroke(&t, far, ARRAY_COUNT(far), MOUSE_BUTTON_LEFT, 3);
    }
    u32 strokes = ink->count;
    tq_key(&t, KEY_O);
    tq_click(&t, v2(at.x + 30.0f, at.y + 30.0f), MOUSE_BUTTON_LEFT);
    CHECK(ink->count >= 3 && ink->strokes[0].erased && ink->strokes[1].erased);
    CHECK(ink->count >= 3 && !ink->strokes[2].erased); // o lápis só encosta: outra ferramenta
    if (strokes == 4) {
        CHECK(!ink->strokes[3].erased); // o da mesma cor, longe deles
    }
    tq_key_mods(&t, KEY_Z, MOD_CTRL);
    CHECK(ink->count >= 3 && !ink->strokes[0].erased && !ink->strokes[1].erased);
    tq_free(&t);
}

// A escada dos pixels do mouse (o movimento lento numa curva suave: cada ponto um pixel inteiro) e
// a volta rápida (poucos pontos, longe um do outro) saem lisas: grava as telas para ver (com
// TEST_INK_PNG) e confere que o traço do marca-texto lento ficou sobre o caminho.
static void tq_ink_smoothness(void)
{
    TQ t;
    tq_init(&t, true, 1280, 800);
    app_set_theme(t.app, APP_THEME_DARK);
    tq_open(&t);
    App_Ink *ink = &t.app->ink;
    tq_key(&t, KEY_G);
    V2 at = tq_ink_corner(&t, 400.0f);
    enum {
        SLOW = 180
    };
    V2 slow[SLOW];
    for (u32 i = 0; i < SLOW; i++) {
        f32 x = (f32) i;
        slow[i] = v2(floorf(at.x + 10.0f + x), floorf(at.y + 40.0f + 14.0f * sinf(x / 40.0f)));
    }
    tq_stroke(&t, slow, SLOW, MOUSE_BUTTON_LEFT, 12);
    tq_key(&t, KEY_L);
    V2 fast[13];
    for (u32 i = 0; i < 13; i++) {
        f32 angle = (f32) i * 6.2831853f / 12.0f;
        fast[i] = v2(floorf(at.x + 100.0f + 60.0f * cosf(angle)),
                     floorf(at.y + 130.0f + 50.0f * sinf(angle)));
    }
    tq_stroke(&t, fast, 13, MOUSE_BUTTON_LEFT, 1);
    CHECK_EQ_INT(ink->count, 2);
    tq_ink_png(&t, "marcacoes-suavidade");
    tq_free(&t);
}

// O rabisco longo e a rolagem com traços: o traço em curso só acrescenta à máscara dele (nada é
// refeito a cada ponto: o que fica pronto vai crescendo junto com o traço) e, solto, entra inteiro.
// Com TEST_INK_BENCH=1, mede o tempo de cada quadro (compilado em release: o tempo de um quadro com
// os sanitizers não diz nada), desenhando e rolando, com e sem traços.
static f64 tq_bench_ms(TQ *t, u32 frames, f64 *worst)
{
    u64 total = 0;
    *worst = 0.0;
    for (u32 i = 0; i < frames; i++) {
        u64 start = process_clock_us();
        tq_frame(t);
        u64 took = process_clock_us() - start;
        total += took;
        *worst = MAX(*worst, (f64) took / 1000.0);
    }
    return (f64) total / 1000.0 / (f64) frames;
}

static void tq_ink_long(Key tool, const char *name, bool bench)
{
    TQ t;
    tq_init(&t, true, bench ? 1920 : 1280, bench ? 1040 : 800);
    app_set_theme(t.app, APP_THEME_DARK);
    tq_open(&t);
    App_Ink *ink = &t.app->ink;
    tq_key(&t, tool);
    V2 at = tq_ink_corner(&t, 600.0f);
    enum {
        PER_FRAME = 12
    };
    u32 POINTS = bench ? 1700u : 300u; // o longo só na medição: com os sanitizers, demora
    V2 *path = PUSH_ARRAY_NO_ZERO(t.arena, V2, POINTS);
    for (u32 i = 0; i < POINTS; i++) {
        f32 k = (f32) i;
        path[i] =
            v2(floorf(at.x + 300.0f + 260.0f * sinf(k * 0.011f) + 20.0f * sinf(k * 0.13f)),
               floorf(at.y + 300.0f + 240.0f * sinf(k * 0.0073f + 1.0f) + 15.0f * cosf(k * 0.17f)));
    }
    t.input.mouse_inside = true;
    u64 total = 0;
    f64 worst = 0.0;
    u32 frames = 0;
    u32 resets = 0;
    u32 done = 0;
    for (u32 i = 0; i < POINTS;) {
        for (u32 k = 0; k < PER_FRAME && i < POINTS; k++, i++) {
            t.input.mouse_position = path[i];
            t.events[t.event_count++] =
                (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = path[i]};
            if (i == 0) {
                t.input.mouse_buttons |= 1u << MOUSE_BUTTON_LEFT;
                t.events[t.event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                                                          .button = MOUSE_BUTTON_LEFT,
                                                          .position = path[i]};
            }
        }
        u64 start = process_clock_us();
        tq_frame(&t);
        u64 took = process_clock_us() - start;
        total += took;
        worst = MAX(worst, (f64) took / 1000.0);
        frames++;
        // O que fica pronto só cresce: um recomeço da máscara no meio do traço seria um bug.
        resets += ink->live_smooth_done < done;
        done = ink->live_smooth_done;
    }
    CHECK(ink->drawing && ink->live_settled > POINTS / 10u);
    CHECK_EQ_INT(resets, 0);
    t.input.mouse_buttons = 0;
    t.events[t.event_count++] = (InputEvent) {
        .kind = INPUT_EVENT_MOUSE_UP, .button = MOUSE_BUTTON_LEFT, .position = path[POINTS - 1]};
    u64 start = process_clock_us();
    tq_frame(&t);
    f64 release_ms = (f64) (process_clock_us() - start) / 1000.0;
    tq_settle(&t);
    CHECK_EQ_INT(ink->count, 1);
    if (bench) {
        fprintf(stderr,
                "    %s: desenhando %.2f ms por quadro (pior %.2f), %u quadros; o de soltar %.2f\n",
                name, (f64) total / 1000.0 / (f64) frames, worst, frames, release_ms);
        // As partes do traço feito: a geometria (suavizar e simplificar) e a pintura das cápsulas.
        App_InkStroke *s = &ink->strokes[0];
        f32 scale = app_ink_shown(ink)->scale;
        u64 geometry = 0;
        u64 stamping = 0;
        u32 vertices = 0;
        for (u32 k = 0; k < 10; k++) {
            TempArena temp = temp_begin(t.arena);
            u64 t0 = process_clock_us();
            App_InkPolyline poly =
                app_ink_polyline(temp.arena, s->shown, s->shown_break, s->shown_count);
            u64 t1 = process_clock_us();
            u8 *m = PUSH_ARRAY(temp.arena, u8, (u64) s->mask_w * (u64) s->mask_h);
            app_ink_polyline_stamp(m, s->mask_w, s->mask_h, v2((f32) s->mask_x, (f32) s->mask_y),
                                   &poly, app_ink_radius(s, scale));
            u64 t2 = process_clock_us();
            geometry += t1 - t0;
            stamping += t2 - t1;
            vertices = poly.count;
            temp_end(temp);
        }
        fprintf(
            stderr,
            "    %s: %u pontos, %u vértices; geometria %.2f ms, cápsulas %.2f ms, máscara %dx%d\n",
            name, s->shown_count, vertices, (f64) geometry / 10000.0, (f64) stamping / 10000.0,
            s->mask_w, s->mask_h);
        // Todas as máscaras refeitas (o limite delas passou, como numa mudança de largura).
        ink->mask_budget = 1;
        start = process_clock_us();
        tq_frame(&t);
        fprintf(stderr, "    %s: o quadro que refaz a máscara %.2f ms\n", name,
                (f64) (process_clock_us() - start) / 1000.0);
        ink->mask_budget = APP_INK_MASK_BUDGET;
        // A rolagem, com o rabisco e com 24 traços espalhados, e sem nenhum.
        f64 worst_scroll = 0.0;
        for (u32 r = 0; r < 2; r++) {
            t.events[t.event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                                      .position = v2(900.0f, 500.0f),
                                                      .wheel = {0.0f, r == 0 ? -1.0f : 1.0f}};
            f64 ms = tq_bench_ms(&t, 30, &worst_scroll);
            fprintf(stderr, "    %s: rolando com o rabisco %.2f ms por quadro (pior %.2f)\n", name,
                    ms, worst_scroll);
        }
    }
    tq_free(&t);
}

static void tq_ink_scroll_bench(bool strokes)
{
    TQ t;
    tq_init(&t, true, 1920, 1040);
    app_set_reduce_motion(t.app, false);
    app_set_theme(t.app, APP_THEME_DARK);
    tq_open(&t);
    if (strokes) {
        V2 at = tq_ink_corner(&t, 700.0f);
        for (u32 k = 0; k < 24; k++) {
            tq_key(&t, k % 2 == 0 ? KEY_G : KEY_L);
            V2 line[8];
            for (u32 i = 0; i < 8; i++) {
                line[i] = v2(at.x + 20.0f + (f32) i * 70.0f,
                             at.y + 20.0f + (f32) k * 26.0f + 8.0f * sinf((f32) (i + k)));
            }
            tq_stroke(&t, line, 8, MOUSE_BUTTON_LEFT, 4);
        }
        tq_key(&t, KEY_ESCAPE);
    }
    f64 worst = 0.0;
    f64 sum = 0.0;
    for (u32 r = 0; r < 4; r++) {
        t.events[t.event_count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                                  .position = v2(900.0f, 500.0f),
                                                  .wheel = {0.0f, r < 2 ? -1.0f : 1.0f}};
        f64 w = 0.0;
        sum += tq_bench_ms(&t, 20, &w);
        worst = MAX(worst, w);
    }
    fprintf(stderr, "    rolando %s: %.2f ms por quadro (pior %.2f)\n",
            strokes ? "com 24 traços" : "sem traços", sum / 4.0, worst);
    tq_free(&t);
}

TEST(test_marcacoes_rabisco_longo)
{
    bool bench = getenv("TEST_INK_BENCH") != nullptr;
    tq_ink_long(KEY_L, "lápis", bench);
    tq_ink_long(KEY_G, "marca-texto", bench);
    if (bench) {
        tq_ink_scroll_bench(false);
        tq_ink_scroll_bench(true);
    }
}

TEST(test_marcacoes_desenho)
{
    tq_ink_coverage();
    tq_ink_screen(true);
    tq_ink_screen(false);
    tq_ink_smoothness();
}

// O formato gravado de um traço volta igual (as âncoras, os bytes e os deslocamentos com sinal);
// bytes truncados ou fora do formato são recusados. As preferências vêm do banco (a cor em
// "#rrggbb", o tamanho dentro dos limites; o resto fica no padrão).
TEST(test_marcacoes_formato)
{
    Arena *arena = arena_create(0);
    App_InkAnchor anchors[] = {{APP_INK_AT_TEXT, S8("tb-1")}, {APP_INK_AT_OPTION, S8("q-1#2")}};
    App_InkPoint points[] = {{0, 12, 3, -40}, {1, 0x01020304u, -32760, 32760}, {0, 7, 0, 0}};
    App_InkStroke s = {.anchors = anchors, .anchor_count = 2, .points = points, .point_count = 3};
    Str8 bytes = app_ink_encode(arena, &s);
    App_InkStroke back = {0};
    CHECK(app_ink_decode(arena, bytes, &back));
    CHECK_EQ_INT(back.anchor_count, 2);
    CHECK_EQ_INT(back.point_count, 3);
    CHECK(back.anchor_count == 2 && str8_equal(back.anchors[1].key, S8("q-1#2")) &&
          back.anchors[1].kind == APP_INK_AT_OPTION);
    CHECK(back.point_count == 3 && back.points[1].offset == 0x01020304u &&
          back.points[1].dx == -32760 && back.points[1].dy == 32760 && back.points[0].dy == -40);
    CHECK(!app_ink_decode(arena, str8_prefix(bytes, bytes.len - 1u), &back));
    CHECK(!app_ink_decode(arena, S8("\x02\x01"), &back));
    TQ t;
    tq_init(&t, false, 800, 600);
    Str8 error = {0};
    CHECK(db_set_setting(t.db, t.arena, S8("tinta_lapis_cor"), S8("#e5484d"), &error));
    CHECK(db_set_setting(t.db, t.arena, S8("tinta_marca_altura"), S8("30"), &error));
    CHECK(db_set_setting(t.db, t.arena, S8("tinta_borracha_tamanho"), S8("999"), &error));
    app_ink_load_prefs(t.app);
    CHECK_EQ_INT(t.app->ink.prefs.pencil_color, 0xE5484D);
    CHECK(t.app->ink.prefs.marker_size == 30.0f);
    CHECK(t.app->ink.prefs.eraser_size == APP_INK_DEFAULTS.eraser_size); // fora dos limites
    tq_free(&t);
    arena_destroy(arena);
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
    // O "voltar" no começo da coluna do resolver (a coluna inteira da página).
    const App_Layout *l = &t.app->layout;
    f32 inner = l->width - l->menu - 2.0f * l->margin;
    f32 read_x = l->menu + l->margin + (inner - l->column) * 0.5f;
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
    // Com o lápis na mão, o toque direito sem traço embaixo continua riscando a alternativa (a
    // borracha do botão direito só apaga o que toca) e não deixa traço.
    tq_key(&t, KEY_L);
    CHECK_EQ_INT(t.app->ink.tool, APP_INK_PENCIL);
    Rect first = ui_rect(t.app->ui, q->alt_ids[0]);
    V2 first_center = v2((first.x0 + first.x1) * 0.5f, (first.y0 + first.y1) * 0.5f);
    CHECK(app_ink_on_sheet(app_ink_shown(&t.app->ink), first_center));
    tq_click(&t, first_center, MOUSE_BUTTON_RIGHT);
    CHECK((q->slots[0].struck & 1u) != 0);
    CHECK_EQ_INT(t.app->ink.count, 0);
    tq_key(&t, KEY_ESCAPE);
    CHECK_EQ_INT(t.app->ink.tool, APP_INK_NONE);
    // O clique esquerdo escolhe a alternativa sob o ponteiro.
    Rect other = ui_rect(t.app->ui, q->alt_ids[1]);
    tq_click(&t, v2((other.x0 + other.x1) * 0.5f, (other.y0 + other.y1) * 0.5f), MOUSE_BUTTON_LEFT);
    CHECK_EQ_INT(q->slots[0].chosen, 1);
    // Depois de responder, o clique direito não risca.
    tq_key(&t, KEY_ENTER);
    tq_click(&t, center, MOUSE_BUTTON_RIGHT);
    CHECK_EQ_INT(q->slots[0].struck & ~9u, 0);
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
    RUN_TEST(test_questoes_marcacoes);
    RUN_TEST(test_marcacoes_formato);
    RUN_TEST(test_marcacoes_rolagem);
    RUN_TEST(test_marcacoes_traco_em_curso);
    RUN_TEST(test_marcacoes_desenho);
    RUN_TEST(test_marcacoes_rabisco_longo);
    scratch_release_thread();
    return test_finish("questoes_app");
}
