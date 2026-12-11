// test_ui.c — testes da interface imediata (ui).
//
// Layout: FIXED, GROW (pesos, min/max), PERCENT, FIT, alinhamentos, gap, padding, borda,
// encolhimento, eixo cruzado, texto (quebra por palavras e por glifo, '\n', reticências) e
// flutuantes; alinhamento a pixels em escalas 1,25 e 1,5. Interação simulada por vários
// quadros: hover, clique, foco pelo teclado, roda, arraste da barra de rolagem, needs_redraw.
// Desenho: ordem, anel de foco, barra, flutuantes por cima, descarte de glifos fora do recorte,
// linha de base inteira. Cache: descarte, lista livre e memória estável por milhares de quadros.
// Movimento: valores exatos da curva e das animações em tempos dados, inversão no meio, espera
// e despertar, reduzir movimento, opacidade e deslocamento de subárvore nos pixels e no mouse,
// nós absolutos e dicas que deixam o mouse passar, revelação por recorte, rolagem suave, polegar
// voltando ao repouso, anel que entra por opacidade e borda fracionária. Ícones: centralização,
// alinhamento com texto e tamanhos quantizados.
//
// Os valores esperados são contas à mão (nos comentários) ou medidas do próprio Inter com
// font_measure. O teste lê internos (cache, nós, texto) graças ao build em unidade única.

#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"
#include "render/render.c"
#include "ui/ui.c"

#include "test.h"

static const u8 inter_regular[] = {
#embed "../assets/fonts/Inter-Regular.ttf"
};

static const u8 icons_solid[] = {
#embed "../assets/fonts/ConcurseiroIcones-Solid.ttf"
};

static const Font_Face *test_font;
static const Font_Face *test_icons;

// Cores do alvo (0x00RRGGBB) e dos parâmetros.
#define TEST_CLEAR        0x00FFFFFFu
#define TEST_RING         0xFFFF0000u
#define TEST_THUMB        0xFF00FF00u
#define TEST_THUMB_ACTIVE 0xFF008000u
#define TEST_INK          0xFF000000u
#define TEST_BLUE         0xFF0000FFu
#define TEST_RED          0xFFFF0000u

#define TEST_MAX_EVENTS 32

// ---- Ambiente ---------------------------------------------------------------------------

typedef struct TestUI {
    UI_State *ui;
    Arena *arena;       // alvo de desenho
    Arena *frame_arena; // zerada a cada quadro, como faz o app
    Font_Cache *cache;
    Bitmap target;
    f32 scale;
    InputEvent events[TEST_MAX_EVENTS];
    u32 event_count;
    Input input;
    UI_FrameResult result;
    u32 mask_count;        // comandos r_mask gravados no último quadro
    u64 time_us;           // relógio dos quadros (os testes o avançam à mão)
    bool reduce_motion;    // ligado por padrão: os testes de layout e interação veem o estado final
    bool semantics;        // a coleta da árvore semântica (desligada por padrão, como no app)
    UI_Signal forced_seen; // test_force_signal: o sinal visto durante a construção
} TestUI;

static void test_ui_init(TestUI *t, i32 width, i32 height, f32 scale)
{
    *t = (TestUI) {0};
    t->ui = ui_create();
    t->arena = arena_create(0);
    t->frame_arena = arena_create(0);
    t->cache = font_cache_create(0);
    u32 *pixels = PUSH_ARRAY(t->arena, u32, (u64) width * (u64) height);
    t->target = (Bitmap) {.pixels = pixels, .width = width, .height = height, .stride = width};
    t->scale = scale;
    t->time_us = 1000000;
    t->reduce_motion = true;
}

static void test_ui_free(TestUI *t)
{
    ui_destroy(t->ui);
    font_cache_destroy(t->cache);
    arena_destroy(t->frame_arena);
    arena_destroy(t->arena);
}

static void test_begin(TestUI *t)
{
    arena_clear(t->frame_arena);
    t->input.events = t->events;
    t->input.event_count = t->event_count;
    UI_FrameParams params = {
        .arena = t->frame_arena,
        .font_cache = t->cache,
        .width = t->target.width,
        .height = t->target.height,
        .scale = t->scale,
        .input = &t->input,
        .time_us = t->time_us,
        .reduce_motion = t->reduce_motion,
        .focus_ring = TEST_RING,
        .scrollbar = TEST_THUMB,
        .scrollbar_active = TEST_THUMB_ACTIVE,
        .semantics = t->semantics,
    };
    ui_begin(t->ui, &params);
}

static u32 test_count_masks(const R_Frame *frame)
{
    u32 count = 0;
    for (const R_CommandBlock *block = frame->first_block; block != nullptr; block = block->next) {
        for (u32 i = 0; i < block->count; i++) {
            count += block->commands[i].kind == R_COMMAND_MASK ? 1u : 0u;
        }
    }
    return count;
}

static void test_end(TestUI *t)
{
    R_Frame *render = r_begin(t->frame_arena, t->target, TEST_CLEAR);
    ui_end(t->ui, render, &t->result);
    t->mask_count = test_count_masks(render);
    (void) r_end(render);
    t->event_count = 0;
}

static void test_push_event(TestUI *t, InputEvent event)
{
    ASSERT(t->event_count < TEST_MAX_EVENTS);
    t->events[t->event_count++] = event;
}

static void test_mouse_move(TestUI *t, f32 x, f32 y)
{
    test_push_event(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = {x, y}});
    t->input.mouse_position = v2(x, y);
    t->input.mouse_inside = true;
}

static void test_mouse_button(TestUI *t, f32 x, f32 y, bool down)
{
    test_mouse_move(t, x, y);
    test_push_event(t, (InputEvent) {
                           .kind = down ? INPUT_EVENT_MOUSE_DOWN : INPUT_EVENT_MOUSE_UP,
                           .button = MOUSE_BUTTON_LEFT,
                           .position = {x, y},
                       });
    if (down) {
        t->input.mouse_buttons |= 1u << MOUSE_BUTTON_LEFT;
    } else {
        t->input.mouse_buttons &= ~(1u << MOUSE_BUTTON_LEFT);
    }
}

static void test_mouse_leave(TestUI *t)
{
    test_push_event(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
    t->input.mouse_inside = false;
}

static void test_key(TestUI *t, Key key, u32 mods, bool repeat)
{
    test_push_event(
        t, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods, .repeat = repeat});
    test_push_event(t, (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods});
}

static void test_wheel(TestUI *t, f32 x, f32 y, f32 lines)
{
    test_push_event(t, (InputEvent) {
                           .kind = INPUT_EVENT_MOUSE_WHEEL,
                           .position = {x, y},
                           .wheel = {0.0f, lines},
                       });
}

// Retângulo do último layout de um nó com id.
static Rect test_rect(const TestUI *t, UI_Id id)
{
    const UI_CacheEntry *entry = ui_cache_find(t->ui, id);
    CHECK(entry != nullptr);
    return entry != nullptr ? entry->rect : (Rect) {0};
}

static f32 test_scroll(const TestUI *t, UI_Id id)
{
    const UI_CacheEntry *entry = ui_cache_find(t->ui, id);
    CHECK(entry != nullptr);
    return entry != nullptr ? entry->scroll : -1.0f;
}

static void test_check_rect(Rect actual, f32 x0, f32 y0, f32 x1, f32 y1, int line)
{
    test_check_count++;
    if (actual.x0 != x0 || actual.y0 != y0 || actual.x1 != x1 || actual.y1 != y1) {
        test_failure_count++;
        fprintf(stderr, "%s:%d: retângulo (%g, %g, %g, %g), esperado (%g, %g, %g, %g)\n", __FILE__,
                line, (double) actual.x0, (double) actual.y0, (double) actual.x1,
                (double) actual.y1, (double) x0, (double) y0, (double) x1, (double) y1);
    }
}

#define CHECK_RECT(actual, x0, y0, x1, y1) \
    test_check_rect((actual), (f32) (x0), (f32) (y0), (f32) (x1), (f32) (y1), __LINE__)

static u32 test_pixel(const TestUI *t, i32 x, i32 y)
{
    return t->target.pixels[(i64) y * t->target.stride + x] & 0x00FFFFFFu;
}

// Folha sem filhos, com id e estilo.
static UI_Id test_box(UI_State *ui, Str8 key, u32 flags, UI_Style style)
{
    UI_Id id = ui_id(ui, key);
    ui_node_begin(ui, id, flags, &style);
    ui_node_end(ui);
    return id;
}

// Nó de texto recém-criado (o último filho do nó aberto); vale até o fim do quadro.
static const UI_Node *test_text(UI_State *ui, Str8 text, const UI_TextStyle *style)
{
    ui_text(ui, text, style);
    return ui->current->last_child;
}

static UI_TextStyle test_text_style(f32 size, UI_Wrap wrap)
{
    return (UI_TextStyle) {.font = test_font, .size = size, .color = TEST_INK, .wrap = wrap};
}

// ---- Layout: tamanhos -------------------------------------------------------------------

TEST(test_layout_fixed_and_grow)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id row = ui_id(t.ui, S8("linha"));
    UI_Id a = 0;
    UI_Id b = 0;
    UI_NODE(t.ui, row, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(50)})
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(100), .height = ui_grow(1)});
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_grow(1)});
    }
    test_end(&t);
    // A raiz é uma linha do tamanho da janela: o GROW dela ocupa os 400 px.
    CHECK_RECT(test_rect(&t, row), 0, 0, 400, 50);
    CHECK_RECT(test_rect(&t, a), 0, 0, 100, 50);
    CHECK_RECT(test_rect(&t, b), 100, 0, 400, 50); // 400 − 100; GROW no eixo cruzado estica
    test_ui_free(&t);
}

// Uma divisória de 1 dp numa escala abaixo de 1 (0,875 px) nunca some: na posição em que as duas
// bordas arredondariam para o mesmo pixel (y = 346,5 px), ela fica com 1 px.
TEST(test_layout_hairline_never_vanishes)
{
    TestUI t;
    test_ui_init(&t, 400, 600, 0.875f);
    test_begin(&t);
    UI_Id line = 0;
    UI_NODE(t.ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .direction = UI_DIRECTION_COLUMN})
    {
        (void) test_box(t.ui, S8("acima"), 0,
                        (UI_Style) {.width = ui_grow(1), .height = ui_fixed(396)});
        line =
            test_box(t.ui, S8("linha"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_fixed(1)});
    }
    test_end(&t);
    Rect rect = test_rect(&t, line);
    CHECK_NEAR(rect.y1 - rect.y0, 1.0f, 0.0f);
    test_ui_free(&t);
}

TEST(test_layout_grow_weights)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id ids[3] = {0};
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
            &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(10), .gap = 20})
    {
        for (u32 i = 0; i < 3; i++) {
            ids[i] = ui_id_index(t.ui, S8("celula"), i);
            f32 weight = i == 1 ? 2.0f : 1.0f;
            UI_NODE(t.ui, ids[i], 0, &(UI_Style) {.width = ui_grow(weight), .height = ui_grow(1)})
            {}
        }
    }
    test_end(&t);
    // 400 − 2 gaps de 20 = 360, pesos 1:2:1 → 90, 180, 90.
    CHECK_RECT(test_rect(&t, ids[0]), 0, 0, 90, 10);
    CHECK_RECT(test_rect(&t, ids[1]), 110, 0, 290, 10);
    CHECK_RECT(test_rect(&t, ids[2]), 310, 0, 400, 10);
    test_ui_free(&t);
}

TEST(test_layout_min_max)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);

    // Máximo: a parte de 133,3 do primeiro passa de 50; ele congela em 50 e os outros dividem
    // os 350 restantes.
    test_begin(&t);
    UI_Id a = 0;
    UI_Id b = 0;
    UI_Id c = 0;
    UI_NODE(t.ui, ui_id(t.ui, S8("maximo")), 0,
            &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(10)})
    {
        UI_Size limited = {.kind = UI_SIZE_GROW, .value = 1, .max = 50};
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = limited, .height = ui_grow(1)});
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_grow(1)});
        c = test_box(t.ui, S8("c"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_grow(1)});
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, a), 0, 0, 50, 10);
    CHECK_RECT(test_rect(&t, b), 50, 0, 225, 10);
    CHECK_RECT(test_rect(&t, c), 225, 0, 400, 10);

    // Mínimo: as partes seriam 200 e 200; o primeiro sobe para 300 e o segundo fica com 100.
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("minimo")), 0,
            &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(10)})
    {
        UI_Size at_least = {.kind = UI_SIZE_GROW, .value = 1, .min = 300};
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = at_least, .height = ui_grow(1)});
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_grow(1)});
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, a), 0, 0, 300, 10);
    CHECK_RECT(test_rect(&t, b), 300, 0, 400, 10);

    // FIT com min e max; max menor que min vale o min.
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("fit")), 0,
            &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(10)})
    {
        UI_Size fit_min = {.kind = UI_SIZE_FIT, .min = 50};
        UI_Size fit_max = {.kind = UI_SIZE_FIT, .max = 60};
        UI_Size inverted = {.kind = UI_SIZE_GROW, .value = 1, .min = 30, .max = 20};
        UI_NODE(t.ui, a = ui_id(t.ui, S8("a")), 0, &(UI_Style) {.width = fit_min})
        {
            test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(30), .height = ui_fixed(5)});
        }
        UI_NODE(t.ui, b = ui_id(t.ui, S8("b")), UI_NODE_CLIP, &(UI_Style) {.width = fit_max})
        {
            test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(80), .height = ui_fixed(5)});
        }
        c = test_box(t.ui, S8("c"), 0, (UI_Style) {.width = inverted, .height = ui_grow(1)});
        test_box(t.ui, S8("d"), 0, (UI_Style) {.width = ui_fixed(250), .height = ui_grow(1)});
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, a), 0, 0, 50, 5);     // conteúdo 30, mínimo 50
    CHECK_RECT(test_rect(&t, b), 50, 0, 110, 5);   // conteúdo 80, máximo 60
    CHECK_RECT(test_rect(&t, c), 110, 0, 140, 10); // sobram 40, mas o máximo efetivo é 30
    test_ui_free(&t);
}

TEST(test_layout_percent)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id a = 0;
    UI_Id b = 0;
    UI_Style row = {
        .width = ui_grow(1),
        .height = ui_fixed(100),
        .padding = {20, 10, 20, 10},
        .gap = 4,
    };
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0, &row)
    {
        a = test_box(t.ui, S8("a"), 0,
                     (UI_Style) {.width = ui_percent(0.25f), .height = ui_percent(0.5f)});
        b = test_box(t.ui, S8("b"), 0,
                     (UI_Style) {.width = ui_percent(0.5f), .height = ui_percent(1.5f)});
    }
    test_end(&t);
    // Espaço interno 360 × 80: 25% = 90, 50% = 180 (o gap não entra na conta); a fração
    // passa de 1 é saturada em 100%.
    CHECK_RECT(test_rect(&t, a), 20, 10, 110, 50);
    CHECK_RECT(test_rect(&t, b), 114, 10, 294, 90);
    test_ui_free(&t);
}

TEST(test_layout_fit_container)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id row = ui_id(t.ui, S8("linha"));
    UI_Id column = 0;
    UI_Id bordered = 0;
    UI_NODE(t.ui, row, 0, &(UI_Style) {.padding = ui_edges_all(10), .gap = 5})
    {
        test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(30), .height = ui_fixed(20)});
        test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_fixed(40), .height = ui_fixed(10)});
        column = ui_id(t.ui, S8("coluna"));
        UI_NODE(t.ui, column, 0, &(UI_Style) {.direction = UI_DIRECTION_COLUMN, .gap = 5})
        {
            test_box(t.ui, S8("c"), 0, (UI_Style) {.width = ui_fixed(30), .height = ui_fixed(20)});
            test_box(t.ui, S8("d"), 0, (UI_Style) {.width = ui_fixed(45), .height = ui_fixed(10)});
        }
    }
    bordered = ui_id(t.ui, S8("borda"));
    UI_NODE(t.ui, bordered, 0, &(UI_Style) {.padding = ui_edges_all(3), .border_width = 2})
    {
        test_box(t.ui, S8("e"), 0, (UI_Style) {.width = ui_fixed(10), .height = ui_fixed(10)});
    }
    test_end(&t);
    // Coluna: maior filho 45; 20 + 5 + 10 = 35. Linha: 10 + 30 + 5 + 40 + 5 + 45 + 10 = 145;
    // altura 10 + 35 + 10 = 55.
    CHECK_RECT(test_rect(&t, column), 90, 10, 135, 45);
    CHECK_RECT(test_rect(&t, row), 0, 0, 145, 55);
    // A borda ocupa espaço como o padding: 2 + 3 + 10 + 3 + 2 = 20.
    CHECK_RECT(test_rect(&t, bordered), 145, 0, 165, 20);
    test_ui_free(&t);
}

TEST(test_layout_alignment)
{
    TestUI t;
    test_ui_init(&t, 600, 300, 1.0f);
    test_begin(&t);
    UI_Id a = 0;
    UI_Id b = 0;
    UI_Id c = 0;
    UI_Id d = 0;
    UI_Style row = {
        .width = ui_fixed(300),
        .height = ui_fixed(100),
        .align_x = UI_ALIGN_CENTER,
        .align_y = UI_ALIGN_END,
    };
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0, &row)
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(20)});
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(40)});
    }
    UI_Style column = {
        .width = ui_fixed(200),
        .height = ui_fixed(200),
        .direction = UI_DIRECTION_COLUMN,
        .align_x = UI_ALIGN_END,
        .align_y = UI_ALIGN_CENTER,
    };
    UI_NODE(t.ui, ui_id(t.ui, S8("coluna")), 0, &column)
    {
        c = test_box(t.ui, S8("c"), 0, (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(20)});
        d = test_box(t.ui, S8("d"), 0, (UI_Style) {.width = ui_fixed(80), .height = ui_fixed(20)});
    }
    test_end(&t);
    // Linha: sobra 200 → começa em 100; embaixo.
    CHECK_RECT(test_rect(&t, a), 100, 80, 150, 100);
    CHECK_RECT(test_rect(&t, b), 150, 60, 200, 100);
    // Coluna (x = 300): sobra 160 na vertical → começa em 80; cada filho à direita.
    CHECK_RECT(test_rect(&t, c), 450, 80, 500, 100);
    CHECK_RECT(test_rect(&t, d), 420, 100, 500, 120);
    test_ui_free(&t);
}

TEST(test_layout_alignment_overflow_starts)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id a = 0;
    UI_Style row = {.width = ui_fixed(100), .height = ui_fixed(50), .align_x = UI_ALIGN_END};
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0, &row)
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(150), .height = ui_fixed(10)});
    }
    test_end(&t);
    // Conteúdo maior que o espaço não vai para posições negativas: alinha ao início.
    CHECK_RECT(test_rect(&t, a), 0, 0, 150, 10);
    test_ui_free(&t);
}

TEST(test_layout_gap_padding_border)
{
    TestUI t;
    test_ui_init(&t, 400, 400, 1.0f);
    test_begin(&t);
    UI_Id a = 0;
    UI_Id b = 0;
    UI_Style column = {
        .width = ui_fixed(200),
        .height = ui_fixed(300),
        .direction = UI_DIRECTION_COLUMN,
        .padding = {10, 20, 30, 40},
        .gap = 8,
        .border_width = 2,
    };
    UI_NODE(t.ui, ui_id(t.ui, S8("coluna")), 0, &column)
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(30)});
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_fixed(30)});
    }
    test_end(&t);
    // Início interno: borda 2 + padding (10, 20) = (12, 22); largura interna 200 − 2·2 − 40.
    CHECK_RECT(test_rect(&t, a), 12, 22, 62, 52);
    CHECK_RECT(test_rect(&t, b), 12, 60, 168, 90);
    test_ui_free(&t);
}

TEST(test_layout_shrink)
{
    TestUI t;
    test_ui_init(&t, 600, 300, 1.0f);

    // Contêineres FIT que recortam podem encolher abaixo do conteúdo. 200 + 150 + 50 = 400 em
    // 300: o maior desce até 150 e depois os dois juntos até 125. FIXED não encolhe.
    UI_Id a = 0;
    UI_Id b = 0;
    UI_Id c = 0;
    for (u32 variant = 0; variant < 2; variant++) {
        test_begin(&t);
        UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
                &(UI_Style) {.width = ui_fixed(300), .height = ui_fixed(10)})
        {
            UI_Size fit = {.kind = UI_SIZE_FIT, .min = variant == 1 ? 140.0f : 0.0f};
            UI_NODE(t.ui, a = ui_id(t.ui, S8("a")), UI_NODE_CLIP, &(UI_Style) {.width = fit})
            {
                test_box(t.ui, S8("x"), 0,
                         (UI_Style) {.width = ui_fixed(200), .height = ui_fixed(5)});
            }
            UI_NODE(t.ui, b = ui_id(t.ui, S8("b")), UI_NODE_CLIP, &(UI_Style) {.width = ui_fit()})
            {
                test_box(t.ui, S8("x"), 0,
                         (UI_Style) {.width = ui_fixed(150), .height = ui_fixed(5)});
            }
            c = test_box(t.ui, S8("c"), 0,
                         (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(5)});
        }
        test_end(&t);
        if (variant == 0) {
            CHECK_RECT(test_rect(&t, a), 0, 0, 125, 5);
            CHECK_RECT(test_rect(&t, b), 125, 0, 250, 5);
            CHECK_RECT(test_rect(&t, c), 250, 0, 300, 5);
        } else {
            // Com mínimo 140 em "a": a para em 140 e "b" absorve o resto (110).
            CHECK_RECT(test_rect(&t, a), 0, 0, 140, 5);
            CHECK_RECT(test_rect(&t, b), 140, 0, 250, 5);
            CHECK_RECT(test_rect(&t, c), 250, 0, 300, 5);
        }
    }

    // Só FIXED: nada encolhe, o conteúdo transborda.
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(10)})
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(80), .height = ui_fixed(5)});
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_fixed(80), .height = ui_fixed(5)});
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, a), 0, 0, 80, 5);
    CHECK_RECT(test_rect(&t, b), 80, 0, 160, 5);

    // FIT sem recorte não encolhe abaixo do conteúdo (o mínimo dele é o do conteúdo).
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(10)})
    {
        UI_NODE(t.ui, a = ui_id(t.ui, S8("a")), 0, &(UI_Style) {.width = ui_fit()})
        {
            test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(150), .height = ui_fixed(5)});
        }
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, a), 0, 0, 150, 5);
    test_ui_free(&t);
}

TEST(test_layout_cross_axis)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id grow = 0;
    UI_Id fit = 0;
    UI_Id fit_min = 0;
    UI_Id fixed = 0;
    UI_Style column = {
        .width = ui_fixed(300),
        .height = ui_fixed(200),
        .direction = UI_DIRECTION_COLUMN,
        .padding = ui_edges_all(10),
    };
    UI_NODE(t.ui, ui_id(t.ui, S8("coluna")), 0, &column)
    {
        grow = test_box(t.ui, S8("g"), 0, (UI_Style) {.width = ui_grow(1), .height = ui_fixed(10)});
        UI_NODE(t.ui, fit = ui_id(t.ui, S8("f")), 0, &(UI_Style) {.width = ui_fit()})
        {
            test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(400), .height = ui_fixed(10)});
        }
        UI_Size wide_min = {.kind = UI_SIZE_FIT, .min = 290};
        UI_NODE(t.ui, fit_min = ui_id(t.ui, S8("m")), 0, &(UI_Style) {.width = wide_min})
        {
            test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(400), .height = ui_fixed(10)});
        }
        fixed =
            test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(320), .height = ui_fixed(10)});
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, grow), 10, 10, 290, 20);    // estica até o espaço interno (280)
    CHECK_RECT(test_rect(&t, fit), 10, 20, 290, 30);     // FIT limitado ao espaço interno
    CHECK_RECT(test_rect(&t, fit_min), 10, 30, 300, 40); // o min do estilo vence o limite
    CHECK_RECT(test_rect(&t, fixed), 10, 40, 330, 50);   // FIXED é o valor
    test_ui_free(&t);
}

// Tamanhos e deslocamentos absurdos calculados pelo app (infinito, 1e30, NaN) viram geometria
// finita e saturada, e o desenho converte sem comportamento indefinido (o UBSan acusaria a
// conversão para i32 fora da faixa): o nó infinito fica com o teto de UI_MAX_PX, o NaN com 0.
TEST(test_layout_absurd_sizes)
{
    TestUI t;
    test_ui_init(&t, 200, 120, 1.25f);
    Bitmap image = {.pixels = (u32[4]) {0xFF102030u, 0xFF405060u, 0xFF708090u, 0xFFA0B0C0u},
                    .width = 2,
                    .height = 2,
                    .stride = 2};
    UI_TextStyle text = test_text_style(12.0f, UI_WRAP_WORDS);
    const f32 absurd[] = {INFINITY, 1e30f, -INFINITY, NAN, 3.0e38f};
    for (u32 k = 0; k < ARRAY_COUNT(absurd); k++) {
        f32 v = absurd[k];
        UI_Id big = 0;
        test_begin(&t);
        UI_NODE(t.ui, ui_id(t.ui, S8("rolagem")), UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(160),
                             .height = ui_fixed(90),
                             .direction = UI_DIRECTION_COLUMN})
        {
            big = ui_id(t.ui, S8("grande"));
            UI_NODE(t.ui, big, 0,
                    &(UI_Style) {.width = ui_fixed(v),
                                 .height = ui_fixed(v),
                                 .gap = v,
                                 .padding = ui_edges_all(v),
                                 .border_width = v,
                                 .border_color = TEST_INK,
                                 .background = TEST_BLUE,
                                 .radius = ui_corners_all(v),
                                 .translate = {v, v},
                                 .backdrop = true})
            {
                ui_text(t.ui, S8("texto num nó absurdo"), &text);
                ui_image(t.ui, image, &(UI_ImageStyle) {.width = v, .height = 2, .radius = v});
                UI_NODE(t.ui, 0, UI_NODE_FLOATING,
                        &(UI_Style) {.width = ui_fixed(10),
                                     .height = ui_fixed(10),
                                     .float_offset = {v, v},
                                     .background = TEST_RED})
                {}
            }
            UI_NODE(t.ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(v)}) {}
        }
        test_end(&t);
        Rect r = ui_rect(t.ui, big);
        CHECK(isfinite(r.x0) && isfinite(r.y0) && isfinite(r.x1) && isfinite(r.y1));
        CHECK(r.x1 - r.x0 <= UI_MAX_PX && r.y1 - r.y0 <= UI_MAX_PX);
    }
    test_ui_free(&t);
}

TEST(test_layout_spacer_and_scale)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 2.0f);
    test_begin(&t);
    UI_Id a = 0;
    UI_Id b = 0;
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
            &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(20), .padding = ui_edges_xy(5, 0)})
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(30), .height = ui_grow(1)});
        ui_spacer(t.ui);
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_fixed(30), .height = ui_grow(1)});
    }
    test_end(&t);
    // Escala 2: dp vira o dobro em px; o espaçador empurra "b" para a direita.
    CHECK_RECT(test_rect(&t, a), 10, 0, 70, 40);
    CHECK_RECT(test_rect(&t, b), 330, 0, 390, 40);
    test_ui_free(&t);
}

// ---- Layout: texto ----------------------------------------------------------------------

TEST(test_text_wrap_words)
{
    TestUI t;
    test_ui_init(&t, 800, 400, 1.0f);
    UI_TextStyle style = test_text_style(14, UI_WRAP_WORDS);
    Str8 text = S8("um dois tres quatro");
    f32 full = font_measure(test_font, 14, text);
    f32 three = font_measure(test_font, 14, S8("um dois tres"));
    Font_VMetrics metrics = font_vmetrics(test_font, 14);

    struct {
        f32 width;
        u32 lines;
    } cases[] = {{full + 10, 1}, {full, 1}, {three + 0.5f, 2}};
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        test_begin(&t);
        const UI_Node *node = nullptr;
        UI_NODE(t.ui, ui_id(t.ui, S8("coluna")), 0,
                &(UI_Style) {.width = ui_fixed(cases[i].width), .direction = UI_DIRECTION_COLUMN})
        {
            node = test_text(t.ui, text, &style);
        }
        test_end(&t);
        const UI_TextBlock *block = node->text;
        CHECK_EQ_INT(block->line_count, cases[i].lines);
        CHECK_NEAR(block->natural_width, full, 1e-3);
        CHECK_NEAR(node->axis[UI_AXIS_Y].size, (f32) cases[i].lines * metrics.line_height, 1e-3);
        if (cases[i].lines == 2) {
            // "um dois tres" | "quatro": o espaço da quebra fica de fora das duas linhas.
            CHECK_EQ_INT(block->lines[0].begin, 0);
            CHECK_EQ_INT(block->lines[0].end, 12);
            CHECK_EQ_INT(block->lines[1].begin, 13);
            CHECK_EQ_INT(block->lines[1].end, 19);
            CHECK_NEAR(block->lines[0].width, three, 1e-3);
        }
    }

    // A palavra mais longa é a largura mínima; numa linha estreita ela encolhe o texto até lá.
    test_begin(&t);
    const UI_Node *node = nullptr;
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
            &(UI_Style) {.width = ui_fixed(60), .height = ui_fixed(100)})
    {
        node = test_text(t.ui, text, &style);
    }
    test_end(&t);
    f32 longest = font_measure(test_font, 14, S8("quatro"));
    CHECK_NEAR(node->text->min_width, longest, 1e-3);
    CHECK_NEAR(node->axis[UI_AXIS_X].size, MAX(60.0f, longest), 1e-3);
    test_ui_free(&t);
}

TEST(test_text_wrap_narrowing)
{
    TestUI t;
    test_ui_init(&t, 800, 600, 1.0f);
    UI_TextStyle style = test_text_style(13.5f, UI_WRAP_WORDS);
    Str8 text = S8("Quando o cronograma for montado, as tarefas do dia aparecem aqui.");
    f32 natural = font_measure(test_font, 13.5f, text);
    u32 previous_lines = 0;
    for (u32 step = 0; natural + 4.0f - 7.3f * (f32) step > 10.0f; step++) {
        f32 width = natural + 4.0f - 7.3f * (f32) step;
        test_begin(&t);
        const UI_Node *node = nullptr;
        UI_NODE(t.ui, ui_id(t.ui, S8("pai")), 0,
                &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
        {
            node = test_text(t.ui, text, &style);
        }
        test_end(&t);
        const UI_TextBlock *block = node->text;
        // Estreitar o pai nunca diminui o número de linhas.
        CHECK(block->line_count >= previous_lines);
        previous_lines = block->line_count;
        u32 glyphs = 0;
        for (u32 l = 0; l < block->line_count; l++) {
            const UI_TextLine *line = &block->lines[l];
            CHECK(line->end > line->begin);
            // Cada linha cabe; abaixo da palavra mais longa, as linhas de um glifo podem passar.
            CHECK(line->width <= width + UI_LAYOUT_EPSILON || line->end - line->begin == 1);
            for (u32 g = line->begin; g < line->end; g++) {
                glyphs += ui_glyph_is_space(&block->run.glyphs[g]) ? 0u : 1u;
            }
        }
        CHECK_EQ_INT(glyphs, 55); // todos os glifos visíveis aparecem uma única vez
    }
    CHECK(previous_lines > 10); // na largura de 10 px as palavras quebram por glifo
    test_ui_free(&t);
}

TEST(test_text_spaces_newlines_and_empty)
{
    TestUI t;
    test_ui_init(&t, 800, 400, 1.0f);
    UI_TextStyle none = test_text_style(14, UI_WRAP_NONE);
    Font_VMetrics metrics = font_vmetrics(test_font, 14);

    test_begin(&t);
    const UI_Node *trailing = test_text(t.ui, S8("abc   "), &none);
    const UI_Node *lines = test_text(t.ui, S8("linha um\nlinha dois"), &none);
    const UI_Node *blank = test_text(t.ui, S8("a\n\nb"), &none);
    const UI_Node *empty = test_text(t.ui, S8(""), &none);
    test_end(&t);

    // Espaços no fim não contam na largura.
    CHECK_NEAR(trailing->text->natural_width, font_measure(test_font, 14, S8("abc")), 1e-3);
    // '\n' quebra mesmo sem quebra automática; a largura natural é a da linha mais larga.
    CHECK_EQ_INT(lines->text->line_count, 2);
    CHECK_EQ_INT(lines->text->lines[0].begin, 0);
    CHECK_EQ_INT(lines->text->lines[0].end, 8);
    CHECK_EQ_INT(lines->text->lines[1].begin, 8);
    CHECK_EQ_INT(lines->text->lines[1].end, 18);
    CHECK_NEAR(lines->text->natural_width, font_measure(test_font, 14, S8("linha dois")), 1e-3);
    CHECK_NEAR(lines->axis[UI_AXIS_Y].size, 2 * metrics.line_height, 1e-3);
    // Linha vazia no meio e texto vazio: uma linha de largura 0 cada.
    CHECK_EQ_INT(blank->text->line_count, 3);
    CHECK_EQ_INT(blank->text->lines[1].end - blank->text->lines[1].begin, 0);
    CHECK_EQ_INT(empty->text->line_count, 1);
    CHECK_NEAR(empty->axis[UI_AXIS_X].size, 0, 1e-6);
    CHECK_NEAR(empty->axis[UI_AXIS_Y].size, metrics.line_height, 1e-3);

    // Entrelinha 1,5: a altura cresce e a linha de base desce metade da sobra.
    UI_TextStyle tall = none;
    tall.line_height = 1.5f;
    test_begin(&t);
    const UI_Node *spaced = test_text(t.ui, S8("a\nb"), &tall);
    test_end(&t);
    CHECK_NEAR(spaced->axis[UI_AXIS_Y].size, 2 * 1.5f * metrics.line_height, 1e-3);
    f32 leading = 1.5f * metrics.line_height - (metrics.ascent + metrics.descent);
    CHECK_NEAR(spaced->text->baseline, 0.5f * leading + metrics.ascent, 1e-3);
    test_ui_free(&t);
}

TEST(test_text_ellipsis)
{
    TestUI t;
    test_ui_init(&t, 800, 400, 1.0f);
    UI_TextStyle style = test_text_style(13, UI_WRAP_NONE);
    style.ellipsis = true;
    Str8 text = S8("Nenhum edital ativo");
    f32 natural = font_measure(test_font, 13, text);
    f32 ellipsis = font_measure(test_font, 13, S8("…"));
    f32 head = font_measure(test_font, 13, S8("Nenhum edital"));
    f32 head_space = font_measure(test_font, 13, S8("Nenhum edital "));

    struct {
        f32 width;
        bool cut;
        u32 end;
    } cases[] = {
        {natural + 1, false, 19},
        {head + ellipsis + 1, true, 13}, // "Nenhum edital…"
        // O espaço cabe, a palavra seguinte não: o espaço não fica pendurado antes do "…".
        {head_space + ellipsis + 1, true, 13},
        {ellipsis, true, 0}, // só "…"
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        test_begin(&t);
        const UI_Node *node = nullptr;
        UI_NODE(t.ui, ui_id(t.ui, S8("coluna")), 0,
                &(UI_Style) {.width = ui_fixed(cases[i].width), .direction = UI_DIRECTION_COLUMN})
        {
            node = test_text(t.ui, text, &style);
        }
        test_end(&t);
        const UI_TextBlock *block = node->text;
        CHECK_EQ_INT(block->line_count, 1);
        CHECK(block->lines[0].ellipsis == cases[i].cut);
        CHECK_EQ_INT(block->lines[0].end, cases[i].end);
        CHECK(block->lines[0].width <= cases[i].width + UI_LAYOUT_EPSILON);
    }

    // A largura mínima de um texto com reticências é a do "…": numa linha apertada ele encolhe
    // até lá, e não até a palavra mais longa.
    test_begin(&t);
    const UI_Node *node = nullptr;
    UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(20)})
    {
        node = test_text(t.ui, text, &style);
        test_box(t.ui, S8("fixo"), 0, (UI_Style) {.width = ui_fixed(99), .height = ui_fixed(5)});
    }
    test_end(&t);
    CHECK_NEAR(node->text->min_width, ellipsis, 1e-3);
    CHECK_NEAR(node->axis[UI_AXIS_X].size, ellipsis, 1e-3);
    CHECK(node->text->lines[0].ellipsis);
    test_ui_free(&t);
}

// ---- Layout: flutuantes -------------------------------------------------------------------

TEST(test_layout_floating)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    test_begin(&t);
    UI_Id parent = ui_id(t.ui, S8("pai"));
    UI_Id a = 0;
    UI_Id b = 0;
    UI_Id floating = 0;
    UI_Id fit = 0;
    UI_Style column = {
        .width = ui_fixed(200),
        .height = ui_fixed(100),
        .direction = UI_DIRECTION_COLUMN,
        .padding = ui_edges_all(10),
    };
    UI_NODE(t.ui, parent, 0, &column)
    {
        a = test_box(t.ui, S8("a"), 0, (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(50)});
        floating = test_box(t.ui, S8("f"), UI_NODE_FLOATING,
                            (UI_Style) {
                                .width = ui_fixed(30),
                                .height = ui_fixed(20),
                                .float_align_x = UI_ALIGN_END,
                                .float_align_y = UI_ALIGN_END,
                                .float_offset = {-5, -5},
                            });
        b = test_box(t.ui, S8("b"), 0, (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(50)});
    }
    UI_NODE(t.ui, fit = ui_id(t.ui, S8("fit")), 0, &(UI_Style) {.width = ui_fit()})
    {
        test_box(t.ui, S8("x"), 0, (UI_Style) {.width = ui_fixed(20), .height = ui_fixed(20)});
        test_box(t.ui, S8("grande"), UI_NODE_FLOATING,
                 (UI_Style) {.width = ui_fixed(300), .height = ui_fixed(300)});
    }
    test_end(&t);
    // O flutuante não empurra "b" nem aumenta o pai.
    CHECK_RECT(test_rect(&t, a), 10, 10, 60, 60);
    CHECK_RECT(test_rect(&t, b), 10, 60, 60, 110);
    // Espaço interno (10, 10)–(190, 90); fim nos dois eixos, menos 5 dp.
    CHECK_RECT(test_rect(&t, floating), 155, 65, 185, 85);
    CHECK_RECT(test_rect(&t, fit), 200, 0, 220, 20);
    test_ui_free(&t);
}

// ---- Alinhamento a pixels ------------------------------------------------------------------

static bool test_is_integer(f32 v) { return floorf(v) == v; }

static void test_pixel_alignment_at(f32 scale)
{
    TestUI t;
    test_ui_init(&t, 333, 211, scale);
    enum {
        CELLS = 7
    };
    UI_Id cells[CELLS] = {0};
    UI_Id rows[CELLS] = {0};
    test_begin(&t);
    UI_Style outer = {
        .width = ui_grow(1),
        .height = ui_grow(1),
        .direction = UI_DIRECTION_COLUMN,
        .padding = ui_edges_all(1.3f),
    };
    UI_NODE(t.ui, ui_id(t.ui, S8("fora")), 0, &outer)
    {
        UI_NODE(t.ui, ui_id(t.ui, S8("linha")), 0,
                &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(37.3f)})
        {
            for (u32 i = 0; i < CELLS; i++) {
                cells[i] = ui_id_index(t.ui, S8("celula"), i);
                UI_Style cell = {
                    .width = ui_grow((f32) (i % 3) + 1.0f),
                    .height = ui_grow(1),
                    .background = i % 2 == 0 ? TEST_BLUE : TEST_RED,
                };
                UI_NODE(t.ui, cells[i], 0, &cell) {}
            }
        }
        for (u32 i = 0; i < CELLS; i++) {
            rows[i] = ui_id_index(t.ui, S8("faixa"), i);
            UI_Style band = {
                .width = ui_grow(1),
                .height = ui_grow(1.0f + 0.37f * (f32) i),
                .background = i % 2 == 0 ? TEST_BLUE : TEST_RED,
            };
            UI_NODE(t.ui, rows[i], 0, &band) {}
        }
    }
    test_end(&t);

    f32 inset = ui_round(1.3f * scale);
    for (u32 i = 0; i < CELLS; i++) {
        Rect cell = test_rect(&t, cells[i]);
        Rect band = test_rect(&t, rows[i]);
        CHECK(test_is_integer(cell.x0) && test_is_integer(cell.x1) && test_is_integer(cell.y0) &&
              test_is_integer(cell.y1));
        CHECK(test_is_integer(band.x0) && test_is_integer(band.x1) && test_is_integer(band.y0) &&
              test_is_integer(band.y1));
        if (i + 1 < CELLS) {
            // Irmãos adjacentes compartilham a fronteira: sem fresta e sem sobreposição.
            CHECK(cell.x1 == test_rect(&t, cells[i + 1]).x0);
            CHECK(band.y1 == test_rect(&t, rows[i + 1]).y0);
        }
    }
    CHECK(test_rect(&t, cells[0]).x0 == inset);
    CHECK(test_rect(&t, cells[CELLS - 1]).x1 == 333.0f - inset);
    CHECK(test_rect(&t, rows[CELLS - 1]).y1 == 211.0f - inset);

    // Nos pixels: cada coluna (e cada linha) da área é de uma cor só, sem mistura nem fundo.
    Rect first_cell = test_rect(&t, cells[0]);
    i32 y = (i32) first_cell.y0 + 3;
    bool clean = true;
    for (i32 x = (i32) inset; x < 333 - (i32) inset; x++) {
        u32 pixel = test_pixel(&t, x, y);
        clean = clean && (pixel == (TEST_BLUE & 0xFFFFFFu) || pixel == (TEST_RED & 0xFFFFFFu));
    }
    for (i32 row_y = (i32) test_rect(&t, rows[0]).y0; row_y < 211 - (i32) inset; row_y++) {
        u32 pixel = test_pixel(&t, 100, row_y);
        clean = clean && (pixel == (TEST_BLUE & 0xFFFFFFu) || pixel == (TEST_RED & 0xFFFFFFu));
    }
    CHECK(clean);
    test_ui_free(&t);
}

TEST(test_pixel_alignment)
{
    test_pixel_alignment_at(1.0f);
    test_pixel_alignment_at(1.25f);
    test_pixel_alignment_at(1.5f);
    test_pixel_alignment_at(1.75f);
}

// ---- Interação ---------------------------------------------------------------------------

typedef struct TestButtons {
    UI_Id a, b, disabled;
    UI_Signal sa, sb, sd;
} TestButtons;

// Três botões de 100 × 40 lado a lado; o terceiro desabilitado.
static void test_buttons_frame(TestUI *t, TestButtons *s)
{
    test_begin(t);
    UI_Style box = {.width = ui_fixed(100), .height = ui_fixed(40)};
    s->a = ui_id(t->ui, S8("a"));
    s->b = ui_id(t->ui, S8("b"));
    s->disabled = ui_id(t->ui, S8("desabilitado"));
    s->sa = ui_signal(t->ui, s->a);
    s->sb = ui_signal(t->ui, s->b);
    s->sd = ui_signal(t->ui, s->disabled);
    u32 flags = UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE;
    UI_NODE(t->ui, s->a, flags, &box) {}
    UI_NODE(t->ui, s->b, flags, &box) {}
    UI_NODE(t->ui, s->disabled, flags | UI_NODE_DISABLED, &box) {}
    test_end(t);
}

// UI_NODE_ARROW: o nó recebe o hover (a dica de um gráfico), mas o cursor fica a seta.
TEST(test_interaction_arrow_cursor)
{
    TestUI t;
    test_ui_init(&t, 400, 200, 1.0f);
    UI_Signal signal = {0};
    for (u32 frame = 0; frame < 2; frame++) {
        if (frame == 1) {
            test_mouse_move(&t, 50, 20);
        }
        test_begin(&t);
        UI_Id id = ui_id(t.ui, S8("grafico"));
        signal = ui_signal(t.ui, id);
        UI_NODE(t.ui, id, UI_NODE_CLICKABLE | UI_NODE_ARROW,
                &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)})
        {}
        test_end(&t);
    }
    CHECK(signal.hovered);
    CHECK(t.result.cursor == UI_CURSOR_DEFAULT);
    test_ui_free(&t);
}

TEST(test_interaction_hover_and_click)
{
    TestUI t;
    test_ui_init(&t, 400, 200, 1.0f);
    TestButtons s;
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.hovered && !s.sb.hovered);

    test_mouse_move(&t, 50, 20);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.hovered && !s.sb.hovered);
    CHECK(t.result.cursor == UI_CURSOR_POINTER);
    CHECK(!t.result.animating);

    // Pressionar dá o foco sem o anel; o clique só vem ao soltar.
    test_mouse_button(&t, 50, 20, true);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.pressed && !s.sa.clicked);
    CHECK(s.sa.focused && !s.sa.focus_visible);
    test_mouse_button(&t, 52, 22, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.clicked && !s.sa.pressed);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.clicked);

    // Pressionar e soltar no mesmo quadro.
    test_mouse_button(&t, 150, 20, true);
    test_mouse_button(&t, 150, 20, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.clicked && !s.sb.pressed && s.sb.focused);
    CHECK(!s.sa.clicked && !s.sa.focused);

    // Soltar fora do nó pressionado não clica nenhum dos dois.
    test_mouse_button(&t, 50, 20, true);
    test_buttons_frame(&t, &s);
    test_mouse_move(&t, 150, 20);
    test_mouse_button(&t, 150, 20, false);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.clicked && !s.sb.clicked);

    // Botão solto sem evento (fora da janela): nada fica pressionado.
    test_mouse_button(&t, 50, 20, true);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.pressed);
    t.input.mouse_buttons = 0;
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.pressed && !s.sa.clicked);

    // Fora da janela: sem hover.
    test_mouse_leave(&t);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.hovered && !s.sb.hovered);
    CHECK(t.result.cursor == UI_CURSOR_DEFAULT);
    test_ui_free(&t);
}

TEST(test_interaction_disabled)
{
    TestUI t;
    test_ui_init(&t, 400, 200, 1.0f);
    TestButtons s;
    test_buttons_frame(&t, &s);
    test_mouse_move(&t, 250, 20);
    test_buttons_frame(&t, &s);
    CHECK(!s.sd.hovered);
    CHECK(t.result.cursor == UI_CURSOR_DEFAULT);
    test_mouse_button(&t, 250, 20, true);
    test_mouse_button(&t, 250, 20, false);
    test_buttons_frame(&t, &s);
    CHECK(!s.sd.clicked && !s.sd.pressed && !s.sd.focused);

    // Desabilitado cobre o clicável de baixo: o pai não recebe o clique por ele.
    UI_Id parent = 0;
    UI_Id child = 0;
    UI_Signal parent_signal = {0};
    for (u32 frame = 0; frame < 3; frame++) {
        if (frame == 1) {
            test_mouse_button(&t, 20, 20, true);
            test_mouse_button(&t, 20, 20, false);
        }
        test_begin(&t);
        parent = ui_id(t.ui, S8("pai"));
        parent_signal = ui_signal(t.ui, parent);
        UI_NODE(t.ui, parent, UI_NODE_CLICKABLE,
                &(UI_Style) {
                    .width = ui_fixed(200), .height = ui_fixed(100), .padding = ui_edges_all(10)})
        {
            child = test_box(t.ui, S8("filho"), UI_NODE_CLICKABLE | UI_NODE_DISABLED,
                             (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(50)});
        }
        test_end(&t);
        if (frame == 1) {
            CHECK(!parent_signal.clicked && !parent_signal.hovered);
            CHECK(!ui_signal(t.ui, child).clicked);
        }
    }
    test_ui_free(&t);
}

TEST(test_interaction_keyboard)
{
    TestUI t;
    test_ui_init(&t, 400, 200, 1.0f);
    TestButtons s;
    test_buttons_frame(&t, &s);

    test_key(&t, KEY_TAB, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.focused && s.sa.focus_visible);
    test_key(&t, KEY_TAB, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.focused && s.sb.focus_visible && !s.sa.focused);
    // O desabilitado fica fora da ordem: o Tab volta ao primeiro.
    test_key(&t, KEY_TAB, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.focused && !s.sd.focused);
    test_key(&t, KEY_TAB, MOD_SHIFT, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.focused);

    // Enter e Espaço com foco equivalem a um clique; a repetição da tecla não.
    test_key(&t, KEY_ENTER, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.clicked && !s.sa.clicked);
    test_key(&t, KEY_ENTER, 0, true);
    test_buttons_frame(&t, &s);
    CHECK(!s.sb.clicked);
    test_key(&t, KEY_SPACE, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.clicked);

    // Com Ctrl a tecla é atalho do app.
    test_key(&t, KEY_TAB, MOD_CTRL, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.focused);

    // Esc tira o foco; Shift+Tab sem foco vai para o último.
    test_key(&t, KEY_ESCAPE, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.focused && !s.sb.focused);
    test_key(&t, KEY_ENTER, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.clicked && !s.sb.clicked);
    test_key(&t, KEY_TAB, MOD_SHIFT, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sb.focused && s.sb.focus_visible);

    // Clicar tira o anel; clicar fora de qualquer focável tira o foco.
    test_mouse_button(&t, 50, 20, true);
    test_mouse_button(&t, 50, 20, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.focused && !s.sa.focus_visible);
    test_mouse_button(&t, 350, 150, true);
    test_mouse_button(&t, 350, 150, false);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.focused && !s.sb.focused);

    // O foco some com o nó.
    test_key(&t, KEY_TAB, 0, false);
    test_buttons_frame(&t, &s);
    CHECK(s.sa.focused);
    test_begin(&t);
    test_end(&t);
    test_buttons_frame(&t, &s);
    CHECK(!s.sa.focused);
    test_ui_free(&t);
}

TEST(test_interaction_needs_redraw)
{
    TestUI t;
    test_ui_init(&t, 400, 200, 1.0f);
    UI_Id a = 0;
    for (u32 frame = 0; frame < 4; frame++) {
        if (frame == 1) {
            test_mouse_move(&t, 50, 20);
        }
        test_begin(&t);
        if (frame >= 2) {
            // O layout muda sob o mouse parado: "a" sai de baixo dele.
            test_box(t.ui, S8("espaco"), 0,
                     (UI_Style) {.width = ui_fixed(150), .height = ui_fixed(40)});
        }
        a = ui_id(t.ui, S8("a"));
        UI_Signal signal = ui_signal(t.ui, a);
        UI_NODE(t.ui, a, UI_NODE_CLICKABLE,
                &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)})
        {}
        test_end(&t);
        switch (frame) {
        case 0:
        case 1:
            CHECK(!t.result.animating);
            CHECK(signal.hovered == (frame == 1));
            break;
        case 2:
            CHECK(signal.hovered);     // resolvido com o layout anterior...
            CHECK(t.result.animating); // ...que o layout novo desmentiu
            CHECK(t.result.cursor == UI_CURSOR_DEFAULT);
            break;
        default:
            CHECK(!signal.hovered);
            CHECK(!t.result.animating);
            break;
        }
    }
    // Um clique também pede o quadro seguinte, sem animação nem hover novo: quem o trata
    // durante a construção muda o que já foi declarado neste quadro.
    Rect rect = test_rect(&t, a);
    f32 x = (rect.x0 + rect.x1) * 0.5f;
    f32 y = (rect.y0 + rect.y1) * 0.5f;
    test_mouse_move(&t, x, y);
    for (u32 frame = 0; frame < 4; frame++) {
        if (frame == 2) { // pressionar e soltar no mesmo lote de eventos
            test_mouse_button(&t, x, y, true);
            test_mouse_button(&t, x, y, false);
        }
        test_begin(&t);
        test_box(t.ui, S8("espaco"), 0,
                 (UI_Style) {.width = ui_fixed(150), .height = ui_fixed(40)});
        UI_Signal signal = ui_signal(t.ui, a);
        UI_NODE(t.ui, a, UI_NODE_CLICKABLE,
                &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)})
        {}
        test_end(&t);
        CHECK(signal.clicked == (frame == 2));
        if (frame >= 1) { // o quadro 0 é o do hover novo
            CHECK(signal.hovered);
            CHECK(t.result.animating == (frame == 2));
        }
    }
    test_ui_free(&t);
}

TEST(test_interaction_clip_and_nesting)
{
    TestUI t;
    test_ui_init(&t, 400, 200, 1.0f);
    UI_Id outer = 0;
    UI_Id inner = 0;
    UI_Id hidden = 0;
    UI_Signal outer_signal = {0};
    UI_Signal inner_signal = {0};
    UI_Signal hidden_signal = {0};
    for (u32 frame = 0; frame < 3; frame++) {
        if (frame == 1) {
            test_mouse_move(&t, 30, 30); // sobre o filho clicável
        } else if (frame == 2) {
            test_mouse_move(&t, 150, 30); // sobre a parte recortada do nó escondido
        }
        test_begin(&t);
        outer = ui_id(t.ui, S8("fora"));
        outer_signal = ui_signal(t.ui, outer);
        UI_NODE(t.ui, outer, UI_NODE_CLICKABLE | UI_NODE_CLIP,
                &(UI_Style) {
                    .width = ui_fixed(100), .height = ui_fixed(100), .padding = ui_edges_all(10)})
        {
            inner = ui_id(t.ui, S8("dentro"));
            inner_signal = ui_signal(t.ui, inner);
            UI_NODE(t.ui, inner, UI_NODE_CLICKABLE,
                    &(UI_Style) {.width = ui_fixed(40), .height = ui_fixed(40)})
            {}
            hidden = ui_id(t.ui, S8("escondido"));
            hidden_signal = ui_signal(t.ui, hidden);
            UI_NODE(t.ui, hidden, UI_NODE_CLICKABLE,
                    &(UI_Style) {.width = ui_fixed(200), .height = ui_fixed(40)})
            {}
        }
        test_end(&t);
        if (frame == 1) {
            CHECK(inner_signal.hovered && !outer_signal.hovered); // o mais acima vence
        } else if (frame == 2) {
            CHECK(!hidden_signal.hovered && !outer_signal.hovered); // fora do recorte do pai
        }
    }
    test_ui_free(&t);
}

// ---- Rolagem ------------------------------------------------------------------------------

// Contêiner rolável de 200 × 100 com `count` linhas de 30 px.
static UI_Id test_scroll_frame(TestUI *t, u32 count)
{
    test_begin(t);
    UI_Id scroll = ui_id(t->ui, S8("rolagem"));
    UI_Style style = {
        .width = ui_fixed(200), .height = ui_fixed(100), .direction = UI_DIRECTION_COLUMN};
    UI_NODE(t->ui, scroll, UI_NODE_SCROLL_Y, &style)
    {
        for (u32 i = 0; i < count; i++) {
            UI_NODE(t->ui, ui_id_index(t->ui, S8("item"), i), 0,
                    &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(30)})
            {}
        }
    }
    test_end(t);
    return scroll;
}

TEST(test_scroll_wheel_and_limits)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    UI_Id scroll = test_scroll_frame(&t, 10); // conteúdo 300, visível 100: rola até 200
    CHECK_NEAR(test_scroll(&t, scroll), 0, 0);

    test_wheel(&t, 50, 50, -1); // uma "linha" para baixo: 48 dp
    test_scroll_frame(&t, 10);
    CHECK_NEAR(test_scroll(&t, scroll), 48, 0);
    // A primeira linha subiu 48 px (o recorte do contêiner esconde o que saiu).
    UI_Id first = 0;
    test_begin(&t);
    UI_NODE(t.ui, scroll, UI_NODE_SCROLL_Y,
            &(UI_Style) {
                .width = ui_fixed(200), .height = ui_fixed(100), .direction = UI_DIRECTION_COLUMN})
    {
        first = ui_id_index(t.ui, S8("item"), 0);
        UI_NODE(t.ui, first, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(300)}) {}
    }
    test_end(&t);
    CHECK_RECT(test_rect(&t, first), 0, -48, 200, 252);

    test_wheel(&t, 50, 50, -10);
    test_scroll_frame(&t, 10);
    CHECK_NEAR(test_scroll(&t, scroll), 200, 0); // limitado a conteúdo − visível
    test_wheel(&t, 50, 50, 1);
    test_scroll_frame(&t, 10);
    CHECK_NEAR(test_scroll(&t, scroll), 152, 0);

    // Roda fora do contêiner não rola.
    test_wheel(&t, 300, 50, 3);
    test_scroll_frame(&t, 10);
    CHECK_NEAR(test_scroll(&t, scroll), 152, 0);

    // Conteúdo que encolhe puxa a rolagem: 5 linhas = 150, máximo 50.
    test_scroll_frame(&t, 5);
    CHECK_NEAR(test_scroll(&t, scroll), 50, 0);
    // Conteúdo que cabe: rolagem 0 e a roda não faz nada.
    test_scroll_frame(&t, 3);
    CHECK_NEAR(test_scroll(&t, scroll), 0, 0);
    test_wheel(&t, 50, 50, -1);
    test_scroll_frame(&t, 3);
    CHECK_NEAR(test_scroll(&t, scroll), 0, 0);

    // Nó que some por um quadro perde o estado: a entrada é descartada e volta zerada. Só o
    // contêiner tem id aqui, então ele recebe de volta a própria entrada (topo da lista livre).
    UI_Style alone = {
        .width = ui_fixed(200), .height = ui_fixed(100), .direction = UI_DIRECTION_COLUMN};
    for (u32 frame = 0; frame < 4; frame++) {
        if (frame == 1) {
            test_wheel(&t, 50, 50, -1); // resolvida com o layout do quadro 0
        }
        test_begin(&t);
        if (frame != 2) {
            UI_NODE(t.ui, scroll, UI_NODE_SCROLL_Y, &alone)
            {
                UI_NODE(t.ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(300)}) {}
            }
        }
        test_end(&t);
        if (frame == 1) {
            CHECK_NEAR(test_scroll(&t, scroll), 48, 0);
        }
    }
    CHECK_NEAR(test_scroll(&t, scroll), 0, 0);

    // Escala nova: a rolagem acompanha (48 px em escala 1 → 96 px em escala 2).
    test_wheel(&t, 50, 50, -1);
    test_scroll_frame(&t, 10);
    t.scale = 2.0f;
    test_scroll_frame(&t, 10);
    CHECK_NEAR(test_scroll(&t, scroll), 96, 0);
    test_ui_free(&t);
}

// ---- Listas virtuais ------------------------------------------------------------------------
//
// A mesma tela em dois UI_State: um com a lista virtual (ui_list_begin) e outro com todos os itens
// construídos como nós comuns. Depois de cada quadro, os pixels, a rolagem e os retângulos têm de
// ser iguais bit a bit, em escalas exatas e inexatas em binário.

#define TEST_LIST_COUNT 600u

typedef struct TestList {
    TestUI virtual_ui;
    TestUI full_ui;
    f32 heights[TEST_LIST_COUNT];
    u32 built;                        // itens construídos no último quadro da lista virtual
    u32 pinned;                       // o item fixado (UINT32_MAX = nenhum)
    bool animated;                    // o último quadro da lista virtual pediu outro
    bool hidden;                      // sem a lista neste quadro (ela some e volta)
    UI_Id scroll_id, list_id, far_id; // os ids (os mesmos nos dois UI_State)
} TestList;

// Altura do item i em dp: alturas variadas, com itens de altura 0 (o que não desenha nada).
static f32 test_list_height(u32 i) { return i % 17u == 5u ? 0.0f : 23.0f + (f32) ((i * 7u) % 19u); }

static void test_list_item(UI_State *ui, u32 i, f32 height)
{
    Color color = 0xFF000000u | ((i * 2654435761u) & 0x00FFFFFFu);
    UI_NODE(ui, ui_id_index(ui, S8("item"), i), UI_NODE_FOCUSABLE | UI_NODE_CLICKABLE,
            &(UI_Style) {.width = ui_grow(1),
                         .height = ui_fixed(height),
                         .background = color,
                         .radius = ui_corners_all(3)})
    {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(12), .height = ui_fixed(5), .background = TEST_INK})
        {}
    }
}

// Um quadro: cabeçalho, a lista e o rodapé dentro de um rolável; `virtual` escolhe a lista.
static void test_list_frame_one(TestList *l, TestUI *t, bool virtual)
{
    test_begin(t);
    UI_State *ui = t->ui;
    UI_Id scroll = ui_id(ui, S8("rolagem"));
    l->scroll_id = scroll;
    UI_NODE(ui, scroll, UI_NODE_SCROLL_Y,
            &(UI_Style) {.width = ui_fixed(260),
                         .height = ui_fixed(300),
                         .direction = UI_DIRECTION_COLUMN,
                         .padding = {.top = 7}})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(41)}) {}
        UI_Style column = {.width = ui_grow(1),
                           .direction = UI_DIRECTION_COLUMN,
                           .padding = {.top = 3, .bottom = 5}};
        UI_Id id = ui_id(ui, S8("lista"));
        l->list_id = id;
        if (l->hidden) {
            // nada: a lista some por um quadro
        } else if (virtual) {
            UI_List list = ui_list_begin(ui, id,
                                         &(UI_ListParams) {.scroll = scroll,
                                                           .heights = l->heights,
                                                           .count = TEST_LIST_COUNT},
                                         &column);
            l->built = 0;
            for (u32 i = 0; i < TEST_LIST_COUNT; i++) {
                if (ui_list_item(ui, &list, i, i == l->pinned)) {
                    l->built++;
                    if (l->heights[i] > 0.0f) {
                        test_list_item(ui, i, l->heights[i]);
                    }
                }
            }
            l->far_id = ui_id_index(ui, S8("item"), 3);
            ui_list_end(ui);
        } else {
            UI_NODE(ui, id, 0, &column)
            {
                for (u32 i = 0; i < TEST_LIST_COUNT; i++) {
                    if (l->heights[i] > 0.0f) {
                        test_list_item(ui, i, l->heights[i]);
                    }
                }
            }
        }
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(53)}) {}
    }
    test_end(t);
    if (virtual) {
        l->animated = t->result.animating;
    }
}

// Um quadro nos dois, com os mesmos eventos (`events` no da lista virtual) e o mesmo relógio.
static void test_list_frame(TestList *l)
{
    TestUI *a = &l->virtual_ui;
    TestUI *b = &l->full_ui;
    memcpy(b->events, a->events, sizeof(InputEvent) * a->event_count);
    b->event_count = a->event_count;
    b->input = a->input;
    b->time_us = a->time_us;
    test_list_frame_one(l, a, true);
    test_list_frame_one(l, b, false);
    a->time_us += 16667u;
    b->time_us += 16667u;
}

static bool test_list_same(const TestList *l)
{
    const TestUI *a = &l->virtual_ui;
    const TestUI *b = &l->full_ui;
    for (i32 y = 0; y < a->target.height; y++) {
        if (memcmp(a->target.pixels + (i64) y * a->target.stride,
                   b->target.pixels + (i64) y * b->target.stride,
                   (u64) a->target.width * sizeof(u32)) != 0) {
            return false;
        }
    }
    return true;
}

#define CHECK_LIST_SAME(l) CHECK(test_list_same(l))

static void test_list_at_scale(f32 scale)
{
    static TestList state; // grande para a pilha dos testes sob o ASan
    state = (TestList) {0};
    TestList *l = &state;
    test_ui_init(&l->virtual_ui, 300, 340, scale);
    test_ui_init(&l->full_ui, 300, 340, scale);
    l->pinned = UINT32_MAX;
    for (u32 i = 0; i < TEST_LIST_COUNT; i++) {
        l->heights[i] = test_list_height(i);
    }
    // Primeiro quadro: nem o rolável existia, a área visível vale a janela (do topo do conteúdo);
    // os pixels já são os da lista inteira, e ele pede outro quadro. Depois, só a faixa.
    test_list_frame(l);
    CHECK(l->built > 0u && l->built < 60u); // de 600
    CHECK_LIST_SAME(l);
    test_list_frame(l);
    CHECK_LIST_SAME(l);
    CHECK(l->built < 60u); // de 600: a área visível e a folga
    UI_Id scroll = l->scroll_id;
    UI_Id list = l->list_id;
    // A rolagem e o retângulo da lista (a soma das alturas) iguais aos da lista inteira.
    UI_Scroll sa = ui_scroll(l->virtual_ui.ui, scroll);
    UI_Scroll sb = ui_scroll(l->full_ui.ui, scroll);
    CHECK(sa.max == sb.max && sa.max > 0.0f);
    Rect ra = ui_rect(l->virtual_ui.ui, list);
    Rect rb = ui_rect(l->full_ui.ui, list);
    CHECK(ra.y0 == rb.y0 && ra.y1 == rb.y1);

    // A roda, aos poucos: cada quadro igual ao da lista inteira, sem buraco.
    for (u32 k = 0; k < 40; k++) {
        test_wheel(&l->virtual_ui, 100, 150, -1.5f);
        test_list_frame(l);
        CHECK_LIST_SAME(l);
        CHECK(!l->animated);
    }
    // Um salto para longe (sem animação): o primeiro quadro pode sair com buraco e pede outro; o
    // seguinte já é o certo.
    for (u32 jump = 0; jump < 3; jump++) {
        f32 targets[] = {sb.max * 0.71f, 0.0f, sb.max};
        ui_scroll_to(l->virtual_ui.ui, scroll, targets[jump], ui_motion(0));
        ui_scroll_to(l->full_ui.ui, scroll, targets[jump], ui_motion(0));
        test_list_frame(l);
        if (!test_list_same(l)) {
            CHECK(l->animated);
        }
        test_list_frame(l);
        CHECK_LIST_SAME(l);
        CHECK(!l->animated);
    }
    // A lista some por um quadro e volta (o rolável já existe): sem o retângulo dela, a faixa
    // parte do topo da área visível e pede outro quadro, que já é o certo.
    l->hidden = true;
    test_list_frame(l);
    l->hidden = false;
    test_list_frame(l);
    CHECK(l->animated);
    test_list_frame(l);
    CHECK_LIST_SAME(l);
    // Um item fixado fora da faixa (o foco): construído e com o foco mantido, longe da tela.
    l->pinned = 3u;
    UI_Id far = l->far_id;
    ui_focus_set(l->virtual_ui.ui, far, false);
    ui_focus_set(l->full_ui.ui, far, false);
    test_list_frame(l);
    test_list_frame(l);
    CHECK(ui_focus_id(l->virtual_ui.ui) == far);
    CHECK(!rect_is_empty(ui_rect(l->virtual_ui.ui, far)));
    CHECK_LIST_SAME(l);
    test_ui_free(&l->virtual_ui);
    test_ui_free(&l->full_ui);
}

// O foco do teclado num item fora da área visível rola até ele no quadro seguinte, e esse quadro é
// pedido (UI_FrameResult.animating) mesmo com o movimento reduzido, em que a rolagem salta: sem o
// pedido, o item só apareceria no próximo evento.
TEST(test_scroll_focus_reveal_requests_frame)
{
    TestUI t;
    test_ui_init(&t, 300, 300, 1.0f);
    UI_Id items[10] = {0};
    UI_Id scroll = 0;
    for (u32 frame = 0; frame < 3; frame++) {
        if (frame == 1) {
            ui_focus_set(t.ui, items[8], true);
        }
        test_begin(&t);
        scroll = ui_id(t.ui, S8("rolagem"));
        UI_NODE(t.ui, scroll, UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(200),
                             .height = ui_fixed(100),
                             .direction = UI_DIRECTION_COLUMN})
        {
            for (u32 i = 0; i < 10; i++) {
                items[i] = ui_id_index(t.ui, S8("item"), i);
                UI_NODE(t.ui, items[i], UI_NODE_FOCUSABLE | UI_NODE_CLICKABLE,
                        &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(30)})
                {}
            }
        }
        test_end(&t);
        if (frame == 1) {
            CHECK(t.result.animating); // a rolagem do foco só aparece no quadro seguinte
            CHECK(test_rect(&t, items[8]).y0 >= 100.0f);
        }
    }
    Rect rect = test_rect(&t, items[8]);
    CHECK(rect.y0 >= 0.0f && rect.y1 <= 100.0f);
    CHECK(!t.result.animating);
    test_ui_free(&t);
}

TEST(test_list_virtual_matches_full)
{
    // Escalas exatas (1, 1,5) e inexatas em binário (0,9, 1,2, 1,35): as somas na mesma ordem.
    const f32 scales[] = {1.0f, 0.9f, 1.2f, 1.35f, 1.5f};
    for (u32 s = 0; s < ARRAY_COUNT(scales); s++) {
        test_list_at_scale(scales[s]);
    }
}

TEST(test_scroll_rigid)
{
    // Escala 1,5 e linhas de 7 dp (10,5 px): as posições têm meio pixel. Rolar um número
    // inteiro de pixels desloca todos os retângulos por igual, inclusive os que já saíram por
    // cima (coordenadas negativas): o arredondamento não depende do sinal.
    TestUI t;
    test_ui_init(&t, 300, 300, 1.5f);
    enum {
        ROWS = 30
    };
    Rect before[ROWS] = {0};
    UI_Id ids[ROWS] = {0};
    for (u32 frame = 0; frame < 2; frame++) {
        if (frame == 1) {
            test_wheel(&t, 50, 50, -1); // 48 dp = 72 px
        }
        test_begin(&t);
        UI_NODE(t.ui, ui_id(t.ui, S8("rolagem")), UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(150),
                             .height = ui_fixed(100),
                             .direction = UI_DIRECTION_COLUMN})
        {
            for (u32 i = 0; i < ROWS; i++) {
                ids[i] = ui_id_index(t.ui, S8("linha"), i);
                UI_NODE(t.ui, ids[i], 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(7)})
                {}
            }
        }
        test_end(&t);
        for (u32 i = 0; i < ROWS; i++) {
            Rect rect = test_rect(&t, ids[i]);
            if (frame == 0) {
                before[i] = rect;
            } else {
                CHECK_RECT(rect, before[i].x0, before[i].y0 - 72, before[i].x1, before[i].y1 - 72);
            }
        }
    }
    test_ui_free(&t);
}

TEST(test_scroll_nested_chaining)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    UI_Id outer = 0;
    UI_Id inner = 0;
    for (u32 frame = 0; frame < 4; frame++) {
        if (frame > 0) {
            test_wheel(&t, 50, 20, -1);
        }
        test_begin(&t);
        outer = ui_id(t.ui, S8("fora"));
        UI_NODE(t.ui, outer, UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(200),
                             .height = ui_fixed(100),
                             .direction = UI_DIRECTION_COLUMN})
        {
            inner = ui_id(t.ui, S8("dentro"));
            UI_NODE(t.ui, inner, UI_NODE_SCROLL_Y,
                    &(UI_Style) {.width = ui_grow(1),
                                 .height = ui_fixed(50),
                                 .direction = UI_DIRECTION_COLUMN})
            {
                test_box(t.ui, S8("conteudo"), 0,
                         (UI_Style) {.width = ui_grow(1), .height = ui_fixed(110)});
            }
            test_box(t.ui, S8("resto"), 0,
                     (UI_Style) {.width = ui_grow(1), .height = ui_fixed(400)});
        }
        test_end(&t);
        switch (frame) {
        case 1:
            CHECK_NEAR(test_scroll(&t, inner), 48, 0); // o mais interno rola primeiro
            CHECK_NEAR(test_scroll(&t, outer), 0, 0);
            break;
        case 2:
            CHECK_NEAR(test_scroll(&t, inner), 60, 0); // chegou ao fim (110 − 50)
            CHECK_NEAR(test_scroll(&t, outer), 0, 0);
            break;
        case 3:
            CHECK_NEAR(test_scroll(&t, inner), 60, 0); // sem para onde rolar: passa para fora
            CHECK_NEAR(test_scroll(&t, outer), 48, 0);
            break;
        default:
            break;
        }
    }
    test_ui_free(&t);
}

TEST(test_scrollbar_drag_and_page)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    // Conteúdo 390 em 100: rolagem máxima 290. Trilho de 92 px (margens de 4), polegar de
    // max(24, round(92 · 100/390)) = 24 px, percurso 68. Polegar de 5 px em x 191..196.
    UI_Id scroll = test_scroll_frame(&t, 13);
    UI_Scrollbar bar = {0};
    CHECK(ui_scrollbar_layout(t.ui, ui_cache_find(t.ui, scroll), &bar));
    CHECK_RECT(bar.thumb, 191, 4, 196, 28);
    CHECK_NEAR(bar.travel, 68, 0);
    // O polegar aparece na cor de repouso dos parâmetros.
    CHECK(test_pixel(&t, 193, 14) == (TEST_THUMB & 0xFFFFFFu));
    CHECK(test_pixel(&t, 189, 14) == TEST_CLEAR);

    // Arrastar: 34 px de mouse = metade do percurso = metade da rolagem, na hora.
    test_mouse_button(&t, 193, 10, true);
    test_scroll_frame(&t, 13);
    CHECK(t.ui->drag_id == scroll);
    test_mouse_move(&t, 193, 44);
    test_scroll_frame(&t, 13);
    CHECK_NEAR(test_scroll(&t, scroll), 145, 1e-3);
    CHECK(t.result.cursor == UI_CURSOR_DEFAULT); // o mouse é do arraste
    test_mouse_move(&t, 300, 1000);              // passar do fim satura
    test_scroll_frame(&t, 13);
    CHECK_NEAR(test_scroll(&t, scroll), 290, 0);
    test_mouse_button(&t, 300, 1000, false);
    test_scroll_frame(&t, 13);
    CHECK(t.ui->drag_id == 0);

    // Clique no trilho acima do polegar: uma página (7/8 de 100 px) para cima.
    test_mouse_button(&t, 193, 10, true);
    test_mouse_button(&t, 193, 10, false);
    test_scroll_frame(&t, 13);
    CHECK_NEAR(test_scroll(&t, scroll), 202.5f, 0);
    test_mouse_button(&t, 193, 10, true);
    test_mouse_button(&t, 193, 10, false);
    test_scroll_frame(&t, 13);
    CHECK_NEAR(test_scroll(&t, scroll), 115, 0);
    // Abaixo do polegar (que agora está em 4 + round(68 · 115/290) = 31): para baixo.
    test_mouse_button(&t, 193, 90, true);
    test_mouse_button(&t, 193, 90, false);
    test_scroll_frame(&t, 13);
    CHECK_NEAR(test_scroll(&t, scroll), 202.5f, 0);
    test_ui_free(&t);
}

TEST(test_scrollbar_covers_content)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    UI_Id row = 0;
    UI_Signal row_signal = {0};
    for (u32 frame = 0; frame < 2; frame++) {
        if (frame == 1) {
            test_mouse_move(&t, 195, 10); // sobre o polegar, em cima da linha clicável
        }
        test_begin(&t);
        UI_NODE(t.ui, ui_id(t.ui, S8("rolagem")), UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(200),
                             .height = ui_fixed(100),
                             .direction = UI_DIRECTION_COLUMN})
        {
            row = ui_id(t.ui, S8("linha"));
            row_signal = ui_signal(t.ui, row);
            UI_NODE(t.ui, row, UI_NODE_CLICKABLE,
                    &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(400)})
            {}
        }
        test_end(&t);
    }
    CHECK(!row_signal.hovered);
    test_ui_free(&t);
}

// ---- Desenho -------------------------------------------------------------------------------

TEST(test_draw_focus_ring)
{
    TestUI t;
    test_ui_init(&t, 200, 100, 1.0f);
    for (u32 frame = 0; frame < 2; frame++) {
        if (frame == 1) {
            test_key(&t, KEY_TAB, 0, false);
        }
        test_begin(&t);
        UI_Style style = {.width = ui_fixed(100), .height = ui_fixed(40), .background = TEST_BLUE};
        UI_NODE(t.ui, ui_id(t.ui, S8("margem")), 0,
                &(UI_Style) {.padding = ui_edges_all(20), .width = ui_fit()})
        {
            UI_NODE(t.ui, ui_id(t.ui, S8("botao")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &style)
            {}
        }
        test_end(&t);
    }
    // Botão em (20, 20)–(120, 60); anel de 2 px a 2 px de distância: colunas 16 e 17
    // vermelhas, 18 e 19 com o fundo (a folga).
    CHECK(test_pixel(&t, 16, 40) == (TEST_RING & 0xFFFFFFu));
    CHECK(test_pixel(&t, 17, 40) == (TEST_RING & 0xFFFFFFu));
    CHECK(test_pixel(&t, 15, 40) == TEST_CLEAR);
    CHECK(test_pixel(&t, 18, 40) == TEST_CLEAR);
    CHECK(test_pixel(&t, 19, 40) == TEST_CLEAR);
    CHECK(test_pixel(&t, 20, 40) == (TEST_BLUE & 0xFFFFFFu));
    CHECK(test_pixel(&t, 123, 40) == (TEST_RING & 0xFFFFFFu));
    CHECK(test_pixel(&t, 60, 61) == TEST_CLEAR);
    CHECK(test_pixel(&t, 60, 62) == (TEST_RING & 0xFFFFFFu));
    CHECK(test_pixel(&t, 60, 63) == (TEST_RING & 0xFFFFFFu));
    CHECK(test_pixel(&t, 60, 64) == TEST_CLEAR);

    // Sem foco pelo teclado (clique), sem anel.
    test_mouse_button(&t, 50, 30, true);
    test_mouse_button(&t, 50, 30, false);
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("margem")), 0,
            &(UI_Style) {.padding = ui_edges_all(20), .width = ui_fit()})
    {
        UI_NODE(
            t.ui, ui_id(t.ui, S8("botao")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40), .background = TEST_BLUE})
        {}
    }
    test_end(&t);
    CHECK(test_pixel(&t, 17, 40) == TEST_CLEAR);
    test_ui_free(&t);
}

TEST(test_draw_floating_on_top)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    UI_Id under = 0;
    UI_Signal under_signal = {0};
    for (u32 frame = 0; frame < 2; frame++) {
        if (frame == 1) {
            test_mouse_move(&t, 70, 20);
        }
        test_begin(&t);
        // O pai recorta em 60 × 40, mas o flutuante ignora o recorte e fica por cima até do
        // irmão construído depois dele.
        UI_NODE(t.ui, ui_id(t.ui, S8("pai")), UI_NODE_CLIP,
                &(UI_Style) {.width = ui_fixed(60), .height = ui_fixed(40)})
        {
            test_box(t.ui, S8("painel"), UI_NODE_FLOATING,
                     (UI_Style) {
                         .width = ui_fixed(120), .height = ui_fixed(30), .background = TEST_BLUE});
        }
        under = ui_id(t.ui, S8("embaixo"));
        under_signal = ui_signal(t.ui, under);
        UI_NODE(
            t.ui, under, UI_NODE_CLICKABLE,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(100), .background = TEST_RED})
        {}
        test_end(&t);
    }
    CHECK(test_pixel(&t, 70, 20) == (TEST_BLUE & 0xFFFFFFu)); // flutuante sobre o vizinho
    CHECK(test_pixel(&t, 70, 35) == (TEST_RED & 0xFFFFFFu));
    CHECK(test_pixel(&t, 10, 10) == (TEST_BLUE & 0xFFFFFFu));
    CHECK(!under_signal.hovered); // o painel cobre o clicável de baixo
    test_ui_free(&t);
}

// Algum slot do cache de glifos guarda `glyph`?
static bool test_cache_has_glyph(const Font_Cache *cache, u32 glyph)
{
    for (u32 i = 0; i < cache->slot_count; i++) {
        if (cache->slots[i].face != nullptr && cache->slots[i].glyph == glyph) {
            return true;
        }
    }
    return false;
}

TEST(test_draw_text_culling)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    UI_TextStyle style = test_text_style(16, UI_WRAP_NONE);
    // Linhas num recorte que só mostra a primeira, que por sua vez passa muito da direita. As
    // linhas de baixo ficam a mais de 1 em do recorte (a margem dos descartes rápidos).
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("janela")), UI_NODE_CLIP,
            &(UI_Style) {
                .width = ui_fixed(60), .height = ui_fixed(24), .direction = UI_DIRECTION_COLUMN})
    {
        ui_text(t.ui, S8("ab cdefghijklmnopqrstuvwxyz\n\n\n\nKKKK\n\n\n\nQQQQ"), &style);
    }
    test_end(&t);
    // Nem chegaram ao cache: as linhas de baixo e os glifos muito à direita foram descartados
    // antes de pedir a máscara.
    CHECK(test_cache_has_glyph(t.cache, font_glyph_index(test_font, 'a')));
    CHECK(!test_cache_has_glyph(t.cache, font_glyph_index(test_font, 'K')));
    CHECK(!test_cache_has_glyph(t.cache, font_glyph_index(test_font, 'Q')));
    CHECK(!test_cache_has_glyph(t.cache, font_glyph_index(test_font, 'z')));
    CHECK(t.mask_count > 0 && t.mask_count < 12);

    // Texto rolado para fora da área visível: nenhuma máscara.
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("janela")), UI_NODE_CLIP,
            &(UI_Style) {.width = ui_fixed(60), .height = ui_fixed(18), .padding = {0, 40, 0, 0}})
    {
        ui_text(t.ui, S8("abc"), &style);
    }
    test_end(&t);
    CHECK_EQ_INT(t.mask_count, 0);
    test_ui_free(&t);
}

// ---- Texto moldado entre quadros ------------------------------------------------------------

// Um quadro com os textos dados, todos no mesmo estilo (e o primeiro também a 20 dp).
static void test_shape_frame(TestUI *t, const char *const *texts, u32 count)
{
    test_begin(t);
    UI_TextStyle style = test_text_style(14.0f, UI_WRAP_NONE);
    UI_TextStyle big = test_text_style(20.0f, UI_WRAP_NONE);
    for (u32 i = 0; i < count; i++) {
        ui_text(t->ui, str8_cstr(texts[i]), &style);
    }
    if (count > 0) {
        ui_text(t->ui, str8_cstr(texts[0]), &big);
    }
    test_end(t);
}

// O run guardado na geração deste quadro é o mesmo de font_shape, glifo a glifo.
static bool test_shape_matches(TestUI *t, const char *text, f32 size_dp)
{
    TempArena temp = temp_begin(t->arena);
    f32 px = size_dp * t->scale;
    Str8 s = str8_cstr(text);
    Font_Run want = font_shape(temp.arena, test_font, px, s);
    const UI_ShapeEntry *got = ui_shape_find(&t->ui->shapes[t->ui->shape_now],
                                             ui_shape_hash(test_font, px, s), test_font, px, s);
    bool same = got != nullptr && got->run.count == want.count && got->run.width == want.width &&
                (want.count == 0 ||
                 memcmp(got->run.glyphs, want.glyphs, sizeof(Font_Glyph) * want.count) == 0);
    temp_end(temp);
    return same;
}

TEST(test_text_shape_cache)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.25f);
    const char *first[] = {"Língua Portuguesa", "Concordância verbal", "Língua Portuguesa"};
    test_shape_frame(&t, first, 3);
    // O repetido no mesmo quadro já vem do cache; o de outro tamanho é outra entrada.
    CHECK_EQ_INT(t.ui->shape_misses, 3);
    CHECK_EQ_INT(t.ui->shape_hits, 1);
    CHECK(test_shape_matches(&t, "Língua Portuguesa", 14.0f));
    CHECK(test_shape_matches(&t, "Língua Portuguesa", 20.0f));
    // O quadro seguinte com os mesmos textos não molda nada: copia da geração anterior.
    test_shape_frame(&t, first, 3);
    CHECK_EQ_INT(t.ui->shape_misses, 0);
    CHECK_EQ_INT(t.ui->shape_hits, 4);
    CHECK(test_shape_matches(&t, "Concordância verbal", 14.0f));
    // Um quadro sem eles e outro com eles de volta: foram descartados (como as tabelas por id).
    const char *other[] = {"Raciocínio lógico"};
    test_shape_frame(&t, other, 1);
    CHECK_EQ_INT(t.ui->shape_misses, 2);
    test_shape_frame(&t, other, 0);
    test_shape_frame(&t, first, 3);
    CHECK_EQ_INT(t.ui->shape_misses, 3);
    // Outra escala: outro tamanho em px, moldado de novo.
    t.scale = 1.5f;
    test_shape_frame(&t, first, 3);
    CHECK_EQ_INT(t.ui->shape_misses, 3);
    CHECK(test_shape_matches(&t, "Língua Portuguesa", 20.0f));
    // A memória não cresce: textos que mudam a cada quadro, por milhares de quadros.
    u64 high = 0;
    char line[64];
    for (u32 frame = 0; frame < 3000; frame++) {
        snprintf(line, sizeof(line), "Questão %u de 3000, acerto de %u%%", frame, frame % 101u);
        const char *texts[] = {line, "Simulados", "Evolução"};
        test_shape_frame(&t, texts, 3);
        u64 used = arena_pos(t.ui->shapes[0].arena) + arena_pos(t.ui->shapes[1].arena);
        if (frame == 100) {
            high = used;
        } else if (frame > 100) {
            CHECK(used <= high + KB(1));
        }
    }
    test_ui_free(&t);
}

TEST(test_draw_text_baseline)
{
    // Escala 1,25 e posição fracionária: a linha de base cai num pixel inteiro, então a base
    // do "H" é nítida (a linha logo abaixo dela fica limpa e a de cima tem tinta cheia).
    TestUI t;
    test_ui_init(&t, 200, 100, 1.25f);
    UI_TextStyle style = test_text_style(20, UI_WRAP_NONE);
    test_begin(&t);
    const UI_Node *node = nullptr;
    UI_NODE(t.ui, ui_id(t.ui, S8("margem")), 0, &(UI_Style) {.padding = {3.3f, 7.7f, 0, 0}})
    {
        node = test_text(t.ui, S8("H"), &style);
    }
    test_end(&t);
    f32 baseline = ui_round(node->axis[UI_AXIS_Y].pos + node->text->baseline);
    CHECK(baseline != node->axis[UI_AXIS_Y].pos + node->text->baseline); // havia fração
    i32 below = (i32) baseline;
    bool clean_below = true;
    bool full_above = false;
    for (i32 x = 0; x < 60; x++) {
        clean_below = clean_below && test_pixel(&t, x, below) == TEST_CLEAR;
        full_above = full_above || test_pixel(&t, x, below - 1) == 0x000000u;
    }
    CHECK(clean_below);
    CHECK(full_above);
    test_ui_free(&t);
}

TEST(test_draw_text_subpixel)
{
    // x fracionário: o glifo usa a máscara do subpixel certo (x arredondado para o 1/4 de px mais
    // próximo: 10,2 → 10,25), posta no pixel inteiro de baixo, com a linha de base inteira. Preto
    // sobre branco: a tinta de cada pixel é exatamente a cobertura da máscara, então o alvo inteiro
    // é comparado com ela.
    TestUI t;
    test_ui_init(&t, 60, 40, 1.0f);
    UI_TextStyle style = test_text_style(20, UI_WRAP_NONE);
    u32 glyph = font_glyph_index(test_font, 'I');
    for (u32 k = 0; k < 5; k++) {
        test_begin(&t);
        const UI_Node *node = nullptr;
        UI_NODE(t.ui, ui_id(t.ui, S8("margem")), 0,
                &(UI_Style) {.padding = {10.2f + 0.25f * (f32) k, 5, 0, 0}})
        {
            node = test_text(t.ui, S8("I"), &style);
        }
        test_end(&t);
        Font_GlyphBitmap mask =
            font_cache_glyph(t.cache, test_font, glyph, 20, (k + 1) % 4, 0xFF000000u);
        CHECK(mask.coverage != nullptr);
        i32 left = 10 + (i32) ((k + 1) / 4) + mask.offset_x;
        i32 top = (i32) ui_round(node->axis[UI_AXIS_Y].pos + node->text->baseline) + mask.offset_y;
        bool same = mask.coverage != nullptr;
        for (i32 y = 0; y < 40 && same; y++) {
            for (i32 x = 0; x < 60 && same; x++) {
                i32 mx = x - left;
                i32 my = y - top;
                bool inside = mx >= 0 && mx < mask.width && my >= 0 && my < mask.height;
                u32 coverage = inside ? mask.coverage[my * mask.stride + mx] : 0u;
                same = 255u - (test_pixel(&t, x, y) & 0xFFu) == coverage;
            }
        }
        CHECK(same);
    }
    test_ui_free(&t);
}

// ---- Ids e cache ----------------------------------------------------------------------------

TEST(test_ids)
{
    TestUI t;
    test_ui_init(&t, 100, 100, 1.0f);
    test_begin(&t);
    UI_Id top = ui_id(t.ui, S8("x"));
    UI_Id in_a = 0;
    UI_Id in_b = 0;
    UI_Id in_anonymous = 0;
    UI_Id a = ui_id(t.ui, S8("a"));
    UI_NODE(t.ui, a, 0, &(UI_Style) {0})
    {
        in_a = ui_id(t.ui, S8("x"));
        // Nó anônimo: os ids de dentro continuam derivados de "a".
        UI_NODE(t.ui, 0, 0, &(UI_Style) {0}) { in_anonymous = ui_id(t.ui, S8("x")); }
    }
    UI_NODE(t.ui, ui_id(t.ui, S8("b")), 0, &(UI_Style) {0}) { in_b = ui_id(t.ui, S8("x")); }
    UI_Id first = ui_id_index(t.ui, S8("item"), 0);
    UI_Id second = ui_id_index(t.ui, S8("item"), 1);
    UI_Id third = ui_id_index(t.ui, S8("item"), 2);
    UI_Id plain = ui_id(t.ui, S8("item"));
    test_end(&t);
    CHECK(top != 0 && in_a != 0 && in_b != 0);
    CHECK(top != in_a && in_a != in_b && top != in_b);
    CHECK(in_anonymous == in_a);
    CHECK(first != second && first != third && second != third);
    CHECK(first != plain && second != plain);
    test_ui_free(&t);
}

TEST(test_cache_reuse)
{
    TestUI t;
    test_ui_init(&t, 200, 200, 1.0f);
    // Três "telas" com ids diferentes e quantidades diferentes de nós, alternando por milhares
    // de quadros: as entradas descartadas voltam para a lista livre e a arena para de crescer.
    static const u32 counts[] = {120, 40, 300};
    static const char *const names[] = {"hoje", "edital", "notas"};
    u64 settled = 0;
    u32 peak_entries = 0;
    for (u32 frame = 0; frame < 6000; frame++) {
        u32 screen = (frame / 3) % 3; // cada tela fica 3 quadros
        test_begin(&t);
        Str8 name = str8_cstr(names[screen]);
        UI_NODE(t.ui, ui_id(t.ui, name), UI_NODE_SCROLL_Y,
                &(UI_Style) {
                    .width = ui_grow(1), .height = ui_grow(1), .direction = UI_DIRECTION_COLUMN})
        {
            for (u32 i = 0; i < counts[screen]; i++) {
                UI_NODE(t.ui, ui_id_index(t.ui, name, i), UI_NODE_CLICKABLE,
                        &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(4)})
                {}
            }
        }
        test_end(&t);
        peak_entries = MAX(peak_entries, t.ui->nodes.entry_count);
        if (frame == 30) {
            settled = arena_pos(t.ui->arena);
        }
    }
    CHECK(arena_pos(t.ui->arena) == settled);
    // No máximo as entradas de duas telas ao mesmo tempo (a de antes ainda não foi descartada).
    CHECK(peak_entries <= 301 + 121);
    test_ui_free(&t);
}

TEST(test_cache_growth)
{
    TestUI t;
    test_ui_init(&t, 200, 200, 1.0f);
    // Muitos ids num quadro: a tabela cresce e todas as entradas continuam achadas.
    enum {
        MANY = 3000
    };
    for (u32 frame = 0; frame < 2; frame++) {
        test_begin(&t);
        for (u32 i = 0; i < MANY; i++) {
            UI_NODE(t.ui, ui_id_index(t.ui, S8("n"), i), 0,
                    &(UI_Style) {.width = ui_fixed(1), .height = ui_fixed(1)})
            {}
        }
        test_end(&t);
    }
    CHECK(t.ui->nodes.bucket_count >= MANY);
    test_begin(&t);
    bool all = true;
    for (u32 i = 0; i < MANY; i++) {
        const UI_CacheEntry *entry = ui_cache_find(t.ui, ui_id_index(t.ui, S8("n"), i));
        all = all && entry != nullptr && entry->rect.x0 == (f32) i;
    }
    test_end(&t);
    CHECK(all);
    test_ui_free(&t);
}

// ---- Movimento ----------------------------------------------------------------------------
// Os tempos são escolhidos para que t e a curva sejam exatos em f32: t = 0,25 dá
// 1 − 0,75³ = 0,578125 e t = 0,5 dá 1 − 0,5³ = 0,875, sem arredondamento nenhum.

#define TEST_MS ((u64) 1000) // µs por ms

TEST(test_motion_curve)
{
    CHECK(f32_ease_out_cubic(0.0f) == 0.0f);
    CHECK(f32_ease_out_cubic(1.0f) == 1.0f);
    CHECK(f32_ease_out_cubic(0.25f) == 0.578125f);
    CHECK(f32_ease_out_cubic(0.5f) == 0.875f);
    CHECK(f32_ease_out_cubic(-1.0f) == 0.0f); // satura
    CHECK(f32_ease_out_cubic(2.0f) == 1.0f);
    CHECK(f32_ease_out_cubic(NAN) == 0.0f);
    CHECK(f32_ease_out_cubic(INFINITY) == 1.0f);
    // Crescente e nunca acima de 1 (nada passa do valor final).
    bool monotonic = true;
    f32 previous = 0.0f;
    for (u32 i = 0; i <= 10000; i++) {
        f32 value = f32_ease_out_cubic((f32) i / 10000.0f);
        monotonic = monotonic && value >= previous && value <= 1.0f;
        previous = value;
    }
    CHECK(monotonic);
}

// Um quadro só com a consulta de (id 42, propriedade 1) no instante `time_us`.
static f32 test_anim_frame(TestUI *t, u64 time_us, f32 target, UI_Motion motion)
{
    t->time_us = time_us;
    test_begin(t);
    f32 value = ui_anim_f32(t->ui, 42, 1, target, motion);
    test_end(t);
    return value;
}

TEST(test_anim_values)
{
    TestUI t;
    test_ui_init(&t, 50, 50, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    UI_Motion motion = ui_motion(200);

    // Nasce no alvo, sem animar.
    CHECK(test_anim_frame(&t, start - 100 * TEST_MS, 10.0f, motion) == 10.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == 0);

    // Alvo novo: parte do valor atual no próprio quadro, e o quadro seguinte é pedido.
    CHECK(test_anim_frame(&t, start, 20.0f, motion) == 10.0f);
    CHECK(t.result.animating);
    CHECK(test_anim_frame(&t, start + 50 * TEST_MS, 20.0f, motion) == 15.78125f); // t = 0,25
    CHECK(test_anim_frame(&t, start + 100 * TEST_MS, 20.0f, motion) == 18.75f);   // t = 0,5
    CHECK(t.result.animating);
    // O quadro em que o tempo acaba já é o alvo exato, e nada mais é pedido.
    CHECK(test_anim_frame(&t, start + 200 * TEST_MS, 20.0f, motion) == 20.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == 0);
    CHECK(test_anim_frame(&t, start + 900 * TEST_MS, 20.0f, motion) == 20.0f);

    // Relógio que volta vale o instante do quadro anterior (nada anda para trás).
    CHECK(test_anim_frame(&t, start + 1000 * TEST_MS, 30.0f, motion) == 20.0f);
    CHECK(test_anim_frame(&t, start + 1100 * TEST_MS, 30.0f, motion) == 28.75f);
    CHECK(test_anim_frame(&t, start, 30.0f, motion) == 28.75f);

    // A mesma chave consultada de novo no quadro, com o mesmo alvo, dá o mesmo valor; ui_anim
    // aceita qualquer id (não precisa ser de nó) e propriedades do mesmo id são independentes.
    t.time_us = start + 1150 * TEST_MS;
    test_begin(&t);
    f32 first = ui_anim_f32(t.ui, 42, 1, 30.0f, motion);
    f32 again = ui_anim_f32(t.ui, 42, 1, 30.0f, motion);
    f32 other = ui_anim_f32(t.ui, 42, 2, -5.0f, motion);
    test_end(&t);
    CHECK(first == again && first > 28.75f && first < 30.0f);
    CHECK(other == -5.0f);
    test_ui_free(&t);
}

TEST(test_anim_interrupt)
{
    TestUI t;
    test_ui_init(&t, 50, 50, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    UI_Motion motion = ui_motion(200);
    test_anim_frame(&t, start - 16667, 0.0f, motion);
    CHECK(test_anim_frame(&t, start, 100.0f, motion) == 0.0f);
    CHECK(test_anim_frame(&t, start + 100 * TEST_MS, 100.0f, motion) == 87.5f);
    // Volta no meio: parte de 87,5 (sem salto) com a duração cheia.
    CHECK(test_anim_frame(&t, start + 100 * TEST_MS, 0.0f, motion) == 87.5f);
    CHECK(test_anim_frame(&t, start + 200 * TEST_MS, 0.0f, motion) == 10.9375f); // 87,5 · 0,125
    CHECK(t.result.animating);
    CHECK(test_anim_frame(&t, start + 299 * TEST_MS, 0.0f, motion) > 0.0f);
    CHECK(test_anim_frame(&t, start + 300 * TEST_MS, 0.0f, motion) == 0.0f);
    CHECK(!t.result.animating);
    test_ui_free(&t);
}

TEST(test_anim_from_delay_and_wake)
{
    TestUI t;
    test_ui_init(&t, 50, 50, 1.0f);
    t.reduce_motion = false;
    u64 start = 2000000;

    // ui_anim_f32_from nasce no valor inicial e já anima (conteúdo que entra).
    t.time_us = start;
    test_begin(&t);
    f32 value = ui_anim_f32_from(t.ui, 7, 0, 0.35f, 1.0f, ui_motion(200));
    test_end(&t);
    CHECK(value == 0.35f && t.result.animating);
    t.time_us = start + 100 * TEST_MS;
    test_begin(&t);
    value = ui_anim_f32_from(t.ui, 7, 0, 0.35f, 1.0f, ui_motion(200));
    test_end(&t);
    CHECK(value == 0.35f + 0.65f * 0.875f);

    // Espera antes de começar (a dica que aparece depois de 400 ms de hover): sem quadros
    // durante a espera, só o despertar no fim dela.
    UI_Motion tip = {.duration_ms = UI_DURATION_FAST, .delay_ms = 400};
    start += 1000 * TEST_MS;
    test_anim_frame(&t, start, 0.0f, tip);
    CHECK(test_anim_frame(&t, start + 10 * TEST_MS, 1.0f, tip) == 0.0f);
    CHECK(!t.result.animating);
    CHECK(t.result.wake_at_us == start + 410 * TEST_MS);
    CHECK(test_anim_frame(&t, start + 300 * TEST_MS, 1.0f, tip) == 0.0f);
    CHECK(t.result.wake_at_us == start + 410 * TEST_MS);
    CHECK(test_anim_frame(&t, start + 410 * TEST_MS, 1.0f, tip) == 0.0f);
    CHECK(t.result.animating && t.result.wake_at_us == 0);
    CHECK(test_anim_frame(&t, start + 460 * TEST_MS, 1.0f, tip) == 0.875f);
    CHECK(test_anim_frame(&t, start + 510 * TEST_MS, 1.0f, tip) == 1.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == 0);

    // Sair antes do fim da espera: o valor ainda não saiu do lugar, então nada anima.
    test_anim_frame(&t, start + 600 * TEST_MS, 0.0f, ui_motion(UI_DURATION_FAST));
    test_anim_frame(&t, start + 800 * TEST_MS, 0.0f, ui_motion(UI_DURATION_FAST));
    CHECK(test_anim_frame(&t, start + 900 * TEST_MS, 1.0f, tip) == 0.0f);
    CHECK(t.result.wake_at_us == start + 1300 * TEST_MS);
    CHECK(test_anim_frame(&t, start + 1000 * TEST_MS, 0.0f, tip) == 0.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == 0);
    test_ui_free(&t);
}

TEST(test_anim_color)
{
    TestUI t;
    test_ui_init(&t, 50, 50, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    const Color from = 0x00FFFFFFu; // branco transparente
    const Color to = 0xFF000000u;   // preto opaco
    Color values[5] = {0};
    const u64 times[5] = {0, 0, 50, 100, 101};
    for (u32 i = 0; i < 5; i++) {
        t.time_us = start + times[i] * TEST_MS;
        test_begin(&t);
        values[i] = ui_anim_color(t.ui, 9, 0, i == 0 ? from : to, ui_motion(100));
        test_end(&t);
    }
    CHECK(values[0] == from);
    CHECK(values[1] == from);
    // t = 0,5 → 0,875 do caminho, por canal com arredondamento: 255 · 0,125 = 31,875 → 32 nos
    // canais de cor, 255 · 0,875 = 223,125 → 223 no alfa.
    CHECK(values[2] == 0xDF202020u);
    CHECK(values[3] == to);
    CHECK(values[4] == to && !t.result.animating);

    // Inversão no meio: parte da cor exibida.
    t.time_us = start + 200 * TEST_MS;
    test_begin(&t);
    ui_anim_color(t.ui, 9, 0, from, ui_motion(100));
    test_end(&t);
    t.time_us = start + 250 * TEST_MS;
    test_begin(&t);
    Color middle = ui_anim_color(t.ui, 9, 0, from, ui_motion(100));
    test_end(&t);
    CHECK(middle == 0x20DFDFDFu);
    t.time_us = start + 250 * TEST_MS;
    test_begin(&t);
    Color back = ui_anim_color(t.ui, 9, 0, to, ui_motion(100));
    test_end(&t);
    CHECK(back == middle);
    test_ui_free(&t);
}

TEST(test_anim_reduce_motion_and_discard)
{
    TestUI t;
    test_ui_init(&t, 50, 50, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    UI_Motion motion = ui_motion(200);
    test_anim_frame(&t, start, 0.0f, motion);
    test_anim_frame(&t, start + 16 * TEST_MS, 100.0f, motion);
    CHECK(test_anim_frame(&t, start + 116 * TEST_MS, 100.0f, motion) == 87.5f);
    // Reduzir movimento ligado no meio: a animação em curso assenta no mesmo quadro.
    t.reduce_motion = true;
    CHECK(test_anim_frame(&t, start + 132 * TEST_MS, 100.0f, motion) == 100.0f);
    CHECK(!t.result.animating);
    // Alvos novos saltam na hora...
    CHECK(test_anim_frame(&t, start + 148 * TEST_MS, -3.0f, motion) == -3.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == 0);
    // ...mas a espera continua (não é movimento): o valor muda só no fim dela.
    UI_Motion tip = {.duration_ms = UI_DURATION_FAST, .delay_ms = 400};
    CHECK(test_anim_frame(&t, start + 200 * TEST_MS, 1.0f, tip) == -3.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == start + 600 * TEST_MS);
    CHECK(test_anim_frame(&t, start + 600 * TEST_MS, 1.0f, tip) == 1.0f);
    CHECK(!t.result.animating && t.result.wake_at_us == 0);

    // Chave esquecida por um quadro é descartada: volta nascendo no alvo, sem animar.
    t.reduce_motion = false;
    test_anim_frame(&t, start + 700 * TEST_MS, 1.0f, motion);
    t.time_us = start + 716 * TEST_MS;
    test_begin(&t);
    test_end(&t);
    CHECK(test_anim_frame(&t, start + 732 * TEST_MS, 50.0f, motion) == 50.0f);
    CHECK(!t.result.animating);
    test_ui_free(&t);
}

// Raiz com um nó de 40 × 40 (fundo vermelho) em (10, 10) dentro de um pai com o estilo dado.
static void test_fade_frame(TestUI *t, UI_Style parent, UI_Style child)
{
    test_begin(t);
    UI_NODE(t->ui, ui_id(t->ui, S8("pai")), 0, &parent)
    {
        UI_NODE(t->ui, ui_id(t->ui, S8("filho")), UI_NODE_CLICKABLE, &child) {}
    }
    test_end(t);
}

TEST(test_subtree_fade_and_translate)
{
    TestUI t;
    test_ui_init(&t, 120, 80, 1.0f);
    UI_Style parent = {.padding = ui_edges_all(10)};
    UI_Style child = {.width = ui_fixed(40), .height = ui_fixed(40), .background = TEST_RED};

    // fade 0,5: α = 128 sobre branco. G e B: round(255 · 127 / 255) = 127.
    parent.fade = 0.5f;
    test_fade_frame(&t, parent, child);
    CHECK(test_pixel(&t, 30, 30) == 0xFF7F7Fu);
    // Aninhados multiplicam: 0,5 · 0,5 → 128 · 128 / 255 = 64; G = round(255 · 191 / 255).
    child.fade = 0.5f;
    test_fade_frame(&t, parent, child);
    CHECK(test_pixel(&t, 30, 30) == 0xFFBFBFu);
    // Invisível (fade 1) não desenha nada, mas continua interagindo (a entrada nunca espera).
    parent.fade = 1.0f;
    test_mouse_move(&t, 30, 30);
    test_fade_frame(&t, parent, child);
    test_fade_frame(&t, parent, child);
    CHECK(test_pixel(&t, 30, 30) == TEST_CLEAR);
    UI_Id child_id = 0;
    test_begin(&t);
    UI_NODE(t.ui, ui_id(t.ui, S8("pai")), 0, &parent)
    {
        child_id = ui_id(t.ui, S8("filho"));
        CHECK(ui_signal(t.ui, child_id).hovered);
        UI_NODE(t.ui, child_id, UI_NODE_CLICKABLE, &child) {}
    }
    test_end(&t);
    // fade NaN vale 0 (opaco).
    parent.fade = NAN;
    child.fade = 0.0f;
    test_fade_frame(&t, parent, child);
    CHECK(test_pixel(&t, 30, 30) == (TEST_RED & 0xFFFFFFu));

    // translate desloca desenho, retângulo e alvo do mouse, sem mudar o layout de ninguém.
    parent = (UI_Style) {.padding = ui_edges_all(10), .translate = {30.0f, 10.0f}};
    test_mouse_move(&t, 15, 15); // onde o filho estava
    test_fade_frame(&t, parent, child);
    test_fade_frame(&t, parent, child);
    CHECK_RECT(ui_rect(t.ui, child_id), 40, 20, 80, 60);
    CHECK(test_pixel(&t, 15, 15) == TEST_CLEAR);
    CHECK(test_pixel(&t, 45, 25) == (TEST_RED & 0xFFFFFFu));
    CHECK(test_pixel(&t, 79, 59) == (TEST_RED & 0xFFFFFFu));
    CHECK(test_pixel(&t, 80, 59) == TEST_CLEAR);
    CHECK(ui_signal(t.ui, child_id).hovered == false);
    test_mouse_move(&t, 75, 55);
    test_fade_frame(&t, parent, child);
    CHECK(ui_signal(t.ui, child_id).hovered);

    // Deslocamento fracionário anda em pixels inteiros: 7 dp em escala 1,5 = 10,5 → 11, e o
    // filho não muda de tamanho.
    t.scale = 1.5f;
    parent.translate = (V2) {7.0f, 0.0f};
    test_fade_frame(&t, parent, child);
    CHECK_RECT(ui_rect(t.ui, child_id), 26, 15, 86, 75);
    test_ui_free(&t);
}

// Contêiner rolável de 100 × 100 em (50, 50) com um absoluto azul em y = 30 (clicável), um
// normal vermelho de 50 × 50 e 250 px de conteúdo depois dele.
static void test_absolute_frame(TestUI *t, UI_Id *scroll, UI_Id *under, UI_Id *over)
{
    test_begin(t);
    UI_NODE(t->ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(50)})
    {
        *scroll = ui_id(t->ui, S8("rolagem"));
        UI_NODE(t->ui, *scroll, UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(100),
                             .height = ui_fixed(100),
                             .direction = UI_DIRECTION_COLUMN})
        {
            *under = test_box(t->ui, S8("absoluto"), UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE,
                              (UI_Style) {.width = ui_grow(1),
                                          .height = ui_fixed(20),
                                          .float_offset = {0.0f, 30.0f},
                                          .background = TEST_BLUE});
            *over = test_box(
                t->ui, S8("normal"), UI_NODE_CLICKABLE,
                (UI_Style) {.width = ui_fixed(50), .height = ui_fixed(50), .background = TEST_RED});
            UI_NODE(t->ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(250)}) {}
        }
    }
    test_end(t);
}

TEST(test_absolute_nodes)
{
    TestUI t;
    test_ui_init(&t, 200, 200, 1.0f);
    UI_Id scroll = 0;
    UI_Id under = 0;
    UI_Id over = 0;
    test_absolute_frame(&t, &scroll, &under, &over);
    // Fora do fluxo: o normal começa no topo e o conteúdo é 50 + 250 (o absoluto não conta);
    // GROW no absoluto é a largura interna do pai.
    CHECK_RECT(test_rect(&t, over), 50, 50, 100, 100);
    CHECK_RECT(test_rect(&t, under), 50, 80, 150, 100);
    CHECK_NEAR(ui_scroll(t.ui, scroll).max, 200, 0);
    // Na ordem da árvore: o normal, criado depois, fica por cima no desenho e no mouse.
    CHECK(test_pixel(&t, 60, 90) == (TEST_RED & 0xFFFFFFu));
    CHECK(test_pixel(&t, 120, 90) == (TEST_BLUE & 0xFFFFFFu));
    CHECK(test_pixel(&t, 120, 60) == TEST_CLEAR);
    test_mouse_move(&t, 60, 90);
    test_absolute_frame(&t, &scroll, &under, &over);
    CHECK(ui_signal(t.ui, over).hovered && !ui_signal(t.ui, under).hovered);
    test_mouse_move(&t, 120, 90);
    test_absolute_frame(&t, &scroll, &under, &over);
    CHECK(ui_signal(t.ui, under).hovered);

    // Rola com o pai (fração de linha: 24 px na hora).
    test_wheel(&t, 120, 90, -0.5f);
    test_absolute_frame(&t, &scroll, &under, &over);
    CHECK_RECT(test_rect(&t, under), 50, 56, 150, 76);
    CHECK(test_pixel(&t, 120, 60) == (TEST_BLUE & 0xFFFFFFu));
    CHECK(test_pixel(&t, 120, 90) == TEST_CLEAR);

    // Recortado pelos ancestrais, no desenho e no mouse: com 40 de rolagem, só y 50..60 aparece.
    test_wheel(&t, 120, 90, -1.0f / 3.0f);
    test_absolute_frame(&t, &scroll, &under, &over);
    CHECK_RECT(test_rect(&t, under), 50, 40, 150, 60);
    CHECK(test_pixel(&t, 120, 45) == TEST_CLEAR);
    CHECK(test_pixel(&t, 120, 55) == (TEST_BLUE & 0xFFFFFFu));
    test_mouse_move(&t, 120, 45);
    test_absolute_frame(&t, &scroll, &under, &over);
    CHECK(!ui_signal(t.ui, under).hovered);
    test_mouse_move(&t, 120, 55);
    test_absolute_frame(&t, &scroll, &under, &over);
    CHECK(ui_signal(t.ui, under).hovered);
    test_ui_free(&t);
}

// Desenho próprio (ui_node_paint): chamado no desenho com o retângulo final e a parte visível,
// depois do fundo do nó e antes dos filhos; fora da área visível, não é chamado.
typedef struct TestPaint {
    u32 calls;
    Rect rect;
    Rect visible;
} TestPaint;

static void test_paint_red(void *user, R_Frame *render, Rect rect, Rect visible)
{
    TestPaint *paint = user;
    paint->calls++;
    paint->rect = rect;
    paint->visible = visible;
    r_rect(render, (Rect) {rect.x0, rect.y0, rect.x0 + 10.0f, rect.y0 + 10.0f}, TEST_RED);
}

static void test_paint_frame(TestUI *t, TestPaint *paint, f32 top)
{
    test_begin(t);
    UI_State *ui = t->ui;
    UI_NODE(ui, ui_id(ui, S8("rolo")), UI_NODE_SCROLL_Y,
            &(UI_Style) {
                .width = ui_fixed(100), .height = ui_fixed(100), .direction = UI_DIRECTION_COLUMN})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(top)}) {}
        UI_NODE(
            ui, ui_id(ui, S8("doc")), 0,
            &(UI_Style) {.width = ui_fixed(50), .height = ui_fixed(40), .background = TEST_BLUE})
        {
            ui_node_paint(ui, test_paint_red, paint);
            // Um filho por cima do desenho próprio.
            UI_NODE(
                ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(5), .height = ui_fixed(5), .background = TEST_INK})
            {}
        }
    }
    test_end(t);
}

TEST(test_node_paint)
{
    TestUI t;
    test_ui_init(&t, 200, 200, 1.0f);
    TestPaint paint = {0};
    test_paint_frame(&t, &paint, 20);
    CHECK_EQ_INT(paint.calls, 1);
    CHECK_RECT(paint.rect, 0, 20, 50, 60);
    CHECK_RECT(paint.visible, 0, 20, 50, 60);
    CHECK(test_pixel(&t, 2, 22) == (TEST_INK & 0xFFFFFFu));   // o filho por cima
    CHECK(test_pixel(&t, 7, 27) == (TEST_RED & 0xFFFFFFu));   // o desenho por cima do fundo
    CHECK(test_pixel(&t, 30, 40) == (TEST_BLUE & 0xFFFFFFu)); // o fundo
    // Cortado pelo contêiner: a parte visível é a que sobra dentro dele.
    test_paint_frame(&t, &paint, 80);
    CHECK_EQ_INT(paint.calls, 2);
    CHECK_RECT(paint.visible, 0, 80, 50, 100);
    // Inteiro fora: sem chamada.
    test_paint_frame(&t, &paint, 150);
    CHECK_EQ_INT(paint.calls, 2);
    test_ui_free(&t);
}

TEST(test_passthrough_tip)
{
    TestUI t;
    test_ui_init(&t, 100, 100, 1.0f);
    test_mouse_move(&t, 10, 40);
    UI_Id target = 0;
    for (u32 frame = 0; frame < 2; frame++) {
        test_begin(&t);
        target = test_box(
            t.ui, S8("alvo"), UI_NODE_CLICKABLE,
            (UI_Style) {.width = ui_fixed(60), .height = ui_fixed(60), .background = TEST_INK});
        // Dica flutuante sobre o alvo: desenhada por cima, sem roubar o hover dele.
        UI_NODE(t.ui, 0, UI_NODE_FLOATING | UI_NODE_PASSTHROUGH,
                &(UI_Style) {.width = ui_fixed(40),
                             .height = ui_fixed(40),
                             .float_offset = {0.0f, 20.0f},
                             .background = TEST_BLUE})
        {}
        test_end(&t);
    }
    CHECK(test_pixel(&t, 10, 40) == (TEST_BLUE & 0xFFFFFFu));
    CHECK(ui_signal(t.ui, target).hovered);
    CHECK(t.result.cursor == UI_CURSOR_POINTER);
    test_ui_free(&t);
}

// Coluna com um grupo revelado pela fração `fraction` (três linhas de 20 px: a última é um
// contêiner que recorta, que poderia encolher até 0) e um irmão vermelho depois dele.
static void test_reveal_build(TestUI *t, f32 fraction, UI_Id *group, UI_Id *rows, UI_Id *after)
{
    UI_NODE(t->ui, 0, 0, &(UI_Style) {.width = ui_fixed(100), .direction = UI_DIRECTION_COLUMN})
    {
        *group = ui_id(t->ui, S8("grupo"));
        UI_NODE(t->ui, *group, 0,
                &(UI_Style) {.width = ui_grow(1),
                             .height = ui_reveal(fraction),
                             .direction = UI_DIRECTION_COLUMN})
        {
            for (u32 i = 0; i < 3; i++) {
                rows[i] = ui_id_index(t->ui, S8("linha"), i);
                UI_NODE(t->ui, rows[i], UI_NODE_CLICKABLE | (i == 2 ? UI_NODE_CLIP : 0u),
                        &(UI_Style) {.width = ui_grow(1), .background = i == 1 ? TEST_BLUE : 0})
                {
                    UI_NODE(t->ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(20)})
                    {}
                }
            }
        }
        *after = test_box(
            t->ui, S8("depois"), UI_NODE_CLICKABLE,
            (UI_Style) {.width = ui_grow(1), .height = ui_fixed(30), .background = TEST_RED});
    }
}

static void test_reveal_frame(TestUI *t, f32 fraction, UI_Id *group, UI_Id *rows, UI_Id *after)
{
    test_begin(t);
    test_reveal_build(t, fraction, group, rows, after);
    test_end(t);
}

TEST(test_reveal_clip)
{
    TestUI t;
    test_ui_init(&t, 100, 120, 1.0f);
    UI_Id group = 0;
    UI_Id rows[3] = {0};
    UI_Id after = 0;

    test_reveal_frame(&t, 0.0f, &group, rows, &after);
    CHECK_RECT(test_rect(&t, group), 0, 0, 100, 0);
    CHECK_RECT(test_rect(&t, after), 0, 0, 100, 30);
    CHECK(test_pixel(&t, 50, 10) == (TEST_RED & 0xFFFFFFu));

    // Metade: 30 dos 60 px. As linhas ficam no lugar e com o tamanho natural (inclusive a que
    // recorta e poderia encolher); o que passa de 30 é cortado no desenho e no mouse.
    test_reveal_frame(&t, 0.5f, &group, rows, &after);
    CHECK_RECT(test_rect(&t, group), 0, 0, 100, 30);
    CHECK_RECT(test_rect(&t, rows[1]), 0, 20, 100, 40);
    CHECK_RECT(test_rect(&t, rows[2]), 0, 40, 100, 60);
    CHECK_RECT(test_rect(&t, after), 0, 30, 100, 60);
    CHECK(test_pixel(&t, 50, 25) == (TEST_BLUE & 0xFFFFFFu));
    CHECK(test_pixel(&t, 50, 35) == (TEST_RED & 0xFFFFFFu));
    test_mouse_move(&t, 50, 35);
    test_reveal_frame(&t, 0.5f, &group, rows, &after);
    CHECK(ui_signal(t.ui, after).hovered && !ui_signal(t.ui, rows[1]).hovered);
    test_mouse_move(&t, 50, 25);
    test_reveal_frame(&t, 0.5f, &group, rows, &after);
    CHECK(ui_signal(t.ui, rows[1]).hovered);

    // Inteiro: sem recorte, igual a ui_fit().
    test_reveal_frame(&t, 1.0f, &group, rows, &after);
    CHECK_RECT(test_rect(&t, group), 0, 0, 100, 60);
    CHECK_RECT(test_rect(&t, after), 0, 60, 100, 90);
    CHECK(test_pixel(&t, 50, 35) == (TEST_BLUE & 0xFFFFFFu));
    // Frações fora de [0, 1] (valores animados) saturam.
    test_reveal_frame(&t, 1.5f, &group, rows, &after);
    CHECK_RECT(test_rect(&t, group), 0, 0, 100, 60);
    test_reveal_frame(&t, -1.0f, &group, rows, &after);
    CHECK_RECT(test_rect(&t, group), 0, 0, 100, 0);

    // Animada: a altura acompanha a curva (200 ms, 60 px · 0,875 = 52,5 → 53 no meio).
    t.reduce_motion = false;
    for (u32 i = 0; i < 3; i++) {
        t.time_us = 3000000 + (u64) i * 100 * TEST_MS;
        test_begin(&t);
        f32 open = ui_anim_f32(t.ui, group, 0, i == 0 ? 0.0f : 1.0f, ui_motion(200));
        test_reveal_build(&t, open, &group, rows, &after);
        test_end(&t);
    }
    CHECK_RECT(test_rect(&t, group), 0, 0, 100, 53);
    test_ui_free(&t);
}

TEST(test_smooth_scroll)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    t.time_us = start - 16 * TEST_MS;
    UI_Id scroll = test_scroll_frame(&t, 10); // conteúdo 300, visível 100: rola até 200

    // Um passo da roda: 48 px em UI_DURATION_SHORT (160 ms), a partir do próprio quadro.
    test_mouse_move(&t, 50, 50);
    test_wheel(&t, 50, 50, -1);
    t.time_us = start;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 0.0f && t.result.animating);
    CHECK(ui_scroll(t.ui, scroll).target == 48.0f);
    t.time_us = start + 80 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 42.0f); // 48 · 0,875

    // Outro passo no meio: o alvo acumula (96) e a animação parte de onde está (42).
    test_wheel(&t, 50, 50, -1);
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 42.0f && ui_scroll(t.ui, scroll).target == 96.0f);
    t.time_us = start + 160 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 89.25f); // 42 + 54 · 0,875
    // Fração de linha (touchpad) no meio do passo: a animação inteira anda 12 px, sem salto.
    test_wheel(&t, 50, 50, -0.25f);
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 101.25f && ui_scroll(t.ui, scroll).target == 108.0f);
    t.time_us = start + 240 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 108.0f && t.result.animating == false);

    // Teclas de rolagem: UI_DURATION_MEDIUM (200 ms). PgDn = 7/8 de 100 = 87,5 → 195,5.
    test_key(&t, KEY_PAGE_DOWN, 0, false);
    t.time_us = start + 300 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 108.0f);
    t.time_us = start + 400 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 108.0f + 87.5f * 0.875f);
    t.time_us = start + 500 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 195.5f);

    // ui_scroll_to além do conteúdo (um grupo que ainda abre): a tela para no fim do conteúdo
    // de cada quadro, e o alvo é limitado quando a animação termina.
    t.time_us = start + 600 * TEST_MS;
    test_begin(&t);
    UI_NODE(t.ui, scroll, UI_NODE_SCROLL_Y,
            &(UI_Style) {
                .width = ui_fixed(200), .height = ui_fixed(100), .direction = UI_DIRECTION_COLUMN})
    {
        ui_scroll_to(t.ui, scroll, 500.0f, ui_motion(UI_DURATION_MEDIUM));
        UI_NODE(t.ui, 0, 0, &(UI_Style) {.width = ui_grow(1), .height = ui_fixed(300)}) {}
    }
    test_end(&t);
    CHECK(ui_scroll(t.ui, scroll).target == 500.0f);
    t.time_us = start + 700 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 200.0f);
    t.time_us = start + 800 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 200.0f && ui_scroll(t.ui, scroll).target == 200.0f);

    // Reduzir movimento: a roda e as teclas rolam na hora.
    t.reduce_motion = true;
    test_wheel(&t, 50, 50, 2);
    test_scroll_frame(&t, 10);
    CHECK(test_scroll(&t, scroll) == 104.0f);
    test_ui_free(&t);
}

TEST(test_scrollbar_rest)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    t.time_us = start;
    test_scroll_frame(&t, 10);
    // Polegar de 5 px a 4 px da borda direita (x 191..196), em repouso.
    CHECK(test_pixel(&t, 193, 20) == (TEST_THUMB & 0xFFFFFFu));
    CHECK(!t.result.animating && t.result.wake_at_us == 0);

    test_wheel(&t, 50, 50, -1);
    t.time_us = start + 100 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(t.result.animating);
    // Durante a rolagem o polegar vai ao ativo em UI_DURATION_FAST.
    t.time_us = start + 200 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(test_pixel(&t, 193, 40) == (TEST_THUMB_ACTIVE & 0xFFFFFFu));
    // Fim da rolagem (160 ms): parado, sem quadros; o polegar volta 800 ms depois da última
    // atividade (o último quadro em que a rolagem andava).
    t.time_us = start + 260 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(!t.result.animating);
    CHECK(t.result.wake_at_us == start + 1000 * TEST_MS);
    t.time_us = start + 1000 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(t.result.animating && t.result.wake_at_us == 0);
    t.time_us = start + 1080 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(t.result.animating);
    t.time_us = start + 1160 * TEST_MS;
    test_scroll_frame(&t, 10);
    CHECK(!t.result.animating && t.result.wake_at_us == 0); // parado de verdade
    CHECK(test_pixel(&t, 193, 40) == (TEST_THUMB & 0xFFFFFFu));
    test_ui_free(&t);
}

TEST(test_focus_ring_fade)
{
    TestUI t;
    test_ui_init(&t, 200, 100, 1.0f);
    t.reduce_motion = false;
    const u64 start = 2000000;
    for (u32 frame = 0; frame < 4; frame++) {
        if (frame == 1) {
            test_key(&t, KEY_TAB, 0, false);
        }
        t.time_us = start + (u64) frame * 50 * TEST_MS;
        test_begin(&t);
        UI_NODE(t.ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(20)})
        {
            UI_NODE(t.ui, ui_id(t.ui, S8("botao")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                    &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)})
            {}
        }
        test_end(&t);
        switch (frame) {
        case 1: // o anel nasce transparente e entra em UI_DURATION_FAST
            CHECK(test_pixel(&t, 16, 40) == TEST_CLEAR && t.result.animating);
            break;
        case 2: // t = 0,5 → α = round(0,875 · 255) = 223; G = B = 255 · 32 / 255
            CHECK(test_pixel(&t, 16, 40) == 0xFF2020u && t.result.animating);
            break;
        case 3:
            CHECK(test_pixel(&t, 16, 40) == (TEST_RING & 0xFFFFFFu) && !t.result.animating);
            break;
        default:
            break;
        }
    }
    test_ui_free(&t);
}

TEST(test_fractional_border)
{
    TestUI t;
    test_ui_init(&t, 60, 60, 1.0f);
    UI_Style box = {
        .width = ui_fixed(20),
        .height = ui_fixed(20),
        .border_color = TEST_INK,
        .border_width = 1.5f,
        .padding = ui_edges_all(2),
    };
    UI_Id inner = 0;
    for (u32 pass = 0; pass < 2; pass++) {
        box.border_fractional = pass == 1;
        test_begin(&t);
        UI_NODE(t.ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(10)})
        {
            UI_NODE(t.ui, 0, 0, &box)
            {
                inner = test_box(t.ui, S8("dentro"), 0,
                                 (UI_Style) {.width = ui_grow(1), .height = ui_grow(1)});
            }
        }
        test_end(&t);
        if (pass == 0) {
            // Nítida: 1,5 dp arredonda para 2 px.
            CHECK(test_pixel(&t, 11, 20) == 0);
            CHECK(test_pixel(&t, 12, 20) == TEST_CLEAR);
            CHECK_RECT(test_rect(&t, inner), 14, 14, 26, 26);
        }
    }
    // Exata: o segundo pixel fica com meia cobertura (α = 128: 255 · 127 / 255 = 127) e o
    // espaço interno desconta 1,5 de cada lado: 13,5..26,5, arredondado para 14..27.
    CHECK(test_pixel(&t, 10, 20) == 0);
    CHECK(test_pixel(&t, 11, 20) == 0x7F7F7Fu);
    CHECK(test_pixel(&t, 12, 20) == TEST_CLEAR);
    CHECK_RECT(test_rect(&t, inner), 14, 14, 27, 27);
    test_ui_free(&t);
}

// ---- Ícones -------------------------------------------------------------------------------

#define TEST_ICON_STOP  0xF04Du // quadrado: avanço e tinta de 0,875 em, centrado no em
#define TEST_ICON_CHECK 0xF00Cu

// Menor retângulo com os pixels que não são o fundo.
static RectI test_ink_box(const TestUI *t)
{
    RectI box = {t->target.width, t->target.height, 0, 0};
    for (i32 y = 0; y < t->target.height; y++) {
        for (i32 x = 0; x < t->target.width; x++) {
            if (test_pixel(t, x, y) != TEST_CLEAR) {
                box = (RectI) {MIN(box.x0, x), MIN(box.y0, y), MAX(box.x1, x + 1),
                               MAX(box.y1, y + 1)};
            }
        }
    }
    return box;
}

TEST(test_icon_centering)
{
    TestUI t;
    test_ui_init(&t, 60, 60, 1.0f);
    UI_IconStyle style = {.font = test_icons, .size = 16, .color = TEST_INK};
    test_begin(&t);
    UI_NODE(t.ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(10)})
    {
        ui_icon(t.ui, TEST_ICON_STOP, &style);
        const UI_Node *node = t.ui->current->last_child;
        CHECK(node->icon != nullptr && node->icon->size_px == 16.0f);
    }
    test_end(&t);
    // Nó de 16 × 16 em (10, 10). O avanço (14 px) fica centrado: origem em 10 + 1; o em
    // (ascendente 14 + descendente 2) ocupa o nó: linha de base em 10 + 14. A tinta do quadrado
    // (14 × 14, centrada no em) cai em 11..25 nos dois eixos, em pixels inteiros.
    RectI ink = test_ink_box(&t);
    CHECK(ink.x0 == 11 && ink.y0 == 11 && ink.x1 == 25 && ink.y1 == 25);
    CHECK(test_pixel(&t, 18, 18) == 0);

    // Em escala 1,25 o nó fica em (13, 13) com 20 px, e o glifo também tem 20 px: avanço 17,5,
    // origem em 13 + round(1,25) = 14 (pixel inteiro, sem subpixel); linha de base em
    // 13 + round(17,5) = 31. A tinta (17,5 px) vai de 14 a 31,5 na horizontal e de 14,75 a
    // 32,25 na vertical (centro 0,375 em acima da linha de base).
    t.scale = 1.25f;
    test_begin(&t);
    UI_NODE(t.ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(10)})
    {
        ui_icon(t.ui, TEST_ICON_STOP, &style);
        CHECK(t.ui->current->last_child->icon->size_px == 20.0f);
    }
    test_end(&t);
    ink = test_ink_box(&t);
    CHECK(ink.x0 == 14 && ink.x1 == 32 && ink.y0 == 14 && ink.y1 == 33);

    // Cor transparente não desenha.
    t.scale = 1.0f;
    style.color = 0;
    test_begin(&t);
    ui_icon(t.ui, TEST_ICON_STOP, &style);
    test_end(&t);
    CHECK(t.mask_count == 0);
    test_ui_free(&t);
}

TEST(test_icon_with_text)
{
    TestUI t;
    test_ui_init(&t, 200, 60, 1.0f);
    UI_TextStyle text = test_text_style(14, UI_WRAP_NONE);
    UI_IconStyle icon = {.font = test_icons, .size = 13, .color = TEST_INK};
    const UI_Node *icon_node = nullptr;
    const UI_Node *text_node = nullptr;
    test_begin(&t);
    UI_NODE(t.ui, 0, 0, &(UI_Style) {.align_y = UI_ALIGN_CENTER, .gap = 8, .height = ui_fixed(32)})
    {
        ui_icon(t.ui, TEST_ICON_CHECK, &icon);
        icon_node = t.ui->current->last_child;
        text_node = test_text(t.ui, S8("Marcar todos"), &text);
    }
    test_end(&t);
    // Lado a lado e centrados na mesma linha: os centros verticais coincidem (até o
    // arredondamento a pixels) e o texto começa 8 dp depois do ícone.
    f32 icon_center = (icon_node->rect.y0 + icon_node->rect.y1) * 0.5f;
    f32 text_center = (text_node->rect.y0 + text_node->rect.y1) * 0.5f;
    CHECK_NEAR(icon_center, 16.0f, 0.5f);
    CHECK_NEAR(text_center, 16.0f, 0.5f);
    CHECK(icon_node->rect.x1 - icon_node->rect.x0 == 13.0f);
    CHECK(text_node->rect.x0 == 21.0f);
    test_ui_free(&t);
}

TEST(test_icon_scale_quantized)
{
    // A ✓ que cresce de 55 a 100 %: o nó fica com 12 × 12 e o glifo passa por poucos tamanhos
    // inteiros (7 a 12 px), o que mantém o cache de glifos pequeno.
    TestUI t;
    test_ui_init(&t, 60, 60, 1.0f);
    f32 seen[16] = {0};
    u32 seen_count = 0;
    bool fixed_size = true;
    for (u32 i = 0; i <= 100; i++) {
        UI_IconStyle style = {
            .font = test_icons, .size = 12, .color = TEST_INK, .scale = 0.55f + 0.0045f * (f32) i};
        style.scale = MIN(style.scale, 1.0f);
        test_begin(&t);
        ui_icon(t.ui, TEST_ICON_CHECK, &style);
        const UI_Node *node = t.ui->current->last_child;
        f32 size = node->icon->size_px;
        test_end(&t);
        fixed_size =
            fixed_size && rect_width(node->rect) == 12.0f && rect_height(node->rect) == 12.0f;
        bool known = false;
        for (u32 s = 0; s < seen_count; s++) {
            known = known || seen[s] == size;
        }
        if (!known && seen_count < ARRAY_COUNT(seen)) {
            seen[seen_count++] = size;
        }
        CHECK(size == floorf(size) && size >= 7.0f && size <= 12.0f);
    }
    CHECK(fixed_size);
    CHECK(seen_count == 6);
    test_ui_free(&t);
}

// ---- Campos de texto -------------------------------------------------------------------

#define TEST_FIELD_X 10.0f
#define TEST_FIELD_Y 10.0f

typedef struct TestField {
    UI_TextEdit edit;
    UI_Id id;
    UI_TextFieldResult result;
    bool disabled;
    f32 width; // dp
} TestField;

static void test_text_event(TestUI *t, InputEventKind kind, Str8 text)
{
    test_push_event(t, (InputEvent) {.kind = kind, .text = text});
}

// Um campo em (10, 10): de uma linha (200 × 40, padding 12) ou de várias (200 × 100, 4 linhas
// de 20 px, padding 10/12).
static void test_field_frame(TestUI *t, TestField *f)
{
    test_begin(t);
    UI_NODE(t->ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(TEST_FIELD_X)})
    {
        f->id = ui_id(t->ui, S8("campo"));
        bool multi = f->edit.multiline;
        UI_TextFieldStyle style = {
            .box =
                {
                    .width = ui_fixed(f->width > 0.0f ? f->width : 200.0f),
                    .height = ui_fixed(multi ? 100.0f : 40.0f),
                    .padding = multi ? (UI_Edges) {12, 10, 12, 10} : ui_edges_xy(12, 0),
                },
            .text = {.font = test_font, .size = 14.5f, .color = TEST_INK},
            .placeholder = S8("dica"),
            .placeholder_color = TEST_THUMB,
            .selection = TEST_THUMB_ACTIVE,
            .caret = TEST_BLUE,
            .caret_width = 1.5f,
            .caret_height = 18.0f,
            .disabled = f->disabled,
        };
        f->result = ui_text_field(t->ui, f->id, &f->edit, &style);
    }
    test_end(t);
}

static void test_field_init(TestUI *t, TestField *f, Arena *arena, u32 max_chars, bool multiline,
                            f32 width)
{
    *f = (TestField) {.width = width};
    ui_text_edit_init(&f->edit, arena, max_chars, multiline);
    test_field_frame(t, f);
    ui_focus_set(t->ui, f->id, false);
    test_field_frame(t, f);
}

static Str8 test_field_text(const TestField *f) { return ui_text_edit_text(&f->edit); }

TEST(test_text_edit_utf8)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 20, false, 0.0f);
    CHECK(f.result.signal.focused && t.result.text_input);
    CHECK(!rect_is_empty(t.result.text_input_rect));

    test_text_event(&t, INPUT_EVENT_TEXT, S8("Ação"));
    test_field_frame(&t, &f);
    CHECK(f.result.changed);
    CHECK_STR8(test_field_text(&f), S8("Ação"));
    CHECK_EQ_INT(f.edit.cursor, 6); // "ç" e "ã" têm 2 bytes
    // ← anda um caractere inteiro: de 6 para 5 ("o") e para 3 (antes do "ã").
    test_key(&t, KEY_LEFT, 0, false);
    test_key(&t, KEY_LEFT, 0, false);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.cursor, 3);
    // Delete apaga o "ã" inteiro; Backspace, o "ç".
    test_key(&t, KEY_DELETE, 0, false);
    test_key(&t, KEY_BACKSPACE, 0, false);
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("Ao"));
    CHECK_EQ_INT(f.edit.cursor, 1);
    CHECK(utf8_is_valid(test_field_text(&f)));
    // Home e End; Shift+← seleciona; o texto digitado troca a seleção.
    test_key(&t, KEY_END, 0, false);
    test_key(&t, KEY_LEFT, MOD_SHIFT, false);
    test_key(&t, KEY_LEFT, MOD_SHIFT, false);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.anchor, 2);
    CHECK_EQ_INT(f.edit.cursor, 0);
    test_text_event(&t, INPUT_EVENT_TEXT, S8("é"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("é"));
    // Espaço e Enter num campo não clicam (vão para o campo); Enter envia.
    test_key(&t, KEY_SPACE, 0, false);
    test_text_event(&t, INPUT_EVENT_TEXT, S8(" "));
    test_key(&t, KEY_ENTER, 0, false);
    test_field_frame(&t, &f);
    CHECK(!f.result.signal.clicked && f.result.submitted);
    CHECK_STR8(test_field_text(&f), S8("é "));
    // Ctrl+A e Backspace limpam; a dica aparece de novo.
    test_key(&t, KEY_A, MOD_CTRL, false);
    test_key(&t, KEY_BACKSPACE, 0, false);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.len, 0);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_text_edit_words)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 60, false, 0.0f);
    ui_text_edit_set(&f.edit, S8("um dois, três"));
    CHECK_EQ_INT(f.edit.cursor, 14);
    // Ctrl+←: começo de "três", a vírgula, "dois", "um".
    u32 expected_left[] = {9, 7, 3, 0, 0};
    for (u32 i = 0; i < ARRAY_COUNT(expected_left); i++) {
        test_key(&t, KEY_LEFT, MOD_CTRL, false);
        test_field_frame(&t, &f);
        CHECK_EQ_INT(f.edit.cursor, expected_left[i]);
    }
    // Ctrl+→: começo da palavra seguinte (o trecho e os espaços depois dele).
    u32 expected_right[] = {3, 7, 9, 14};
    for (u32 i = 0; i < ARRAY_COUNT(expected_right); i++) {
        test_key(&t, KEY_RIGHT, MOD_CTRL, false);
        test_field_frame(&t, &f);
        CHECK_EQ_INT(f.edit.cursor, expected_right[i]);
    }
    // Ctrl+Backspace apaga "três"; de novo, ", " e depois "dois"... (até o trecho anterior).
    test_key(&t, KEY_BACKSPACE, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("um dois, "));
    test_key(&t, KEY_HOME, 0, false);
    test_key(&t, KEY_DELETE, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("dois, "));
    test_ui_free(&t);
    arena_destroy(arena);
}

// Texto colado com os acentos decompostos (NFD, como o de alguns sistemas e PDFs) entra com a letra
// pronta: o campo mostra "ç" e "ã", não a letra com o acento solto ao lado, e conta um caractere.
TEST(test_text_edit_paste_composes)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 32, false, 0.0f);
    test_text_event(&t, INPUT_EVENT_PASTE,
                    S8("Licitac\xCC\xA7"
                       "a\xCC\x83"
                       "o"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("Licitação"));
    CHECK_EQ_INT(ui_text_edit_chars(&f.edit), 9);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_text_edit_paste_limit_undo_clipboard)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 8, false, 0.0f);
    // Colar com quebras de linha e tabulação num campo de uma linha: viram espaço; controles saem.
    test_text_event(&t, INPUT_EVENT_PASTE,
                    S8("a\r\nb\tc\x01"
                       "d"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("a b cd"));
    // Limite de 8 caracteres: digitar além não entra; colar corta num caractere inteiro.
    test_text_event(&t, INPUT_EVENT_TEXT, S8("ç"));
    test_text_event(&t, INPUT_EVENT_PASTE, S8("ããã"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("a b cdçã"));
    CHECK_EQ_INT(ui_text_edit_chars(&f.edit), 8);
    test_text_event(&t, INPUT_EVENT_TEXT, S8("x"));
    test_field_frame(&t, &f);
    CHECK(!f.result.changed);
    // Desfazer de um nível: o texto antes da última edição contínua (o colar).
    test_key(&t, KEY_Z, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("a b cdç"));
    test_key(&t, KEY_Z, MOD_CTRL, false); // um nível só
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("a b cdç"));
    // UTF-8 inválido colado vira U+FFFD (3 bytes por byte ruim), sem passar do limite.
    ui_text_edit_set(&f.edit, S8("ab"));
    test_text_event(&t, INPUT_EVENT_PASTE, S8("\xFF\xFEx"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("ab\xEF\xBF\xBD\xEF\xBF\xBDx"));
    CHECK(utf8_is_valid(test_field_text(&f)));
    // Digitação contínua desfaz junto; depois de mover o cursor, começa outra.
    ui_text_edit_set(&f.edit, S8(""));
    test_text_event(&t, INPUT_EVENT_TEXT, S8("a"));
    test_text_event(&t, INPUT_EVENT_TEXT, S8("b"));
    test_key(&t, KEY_LEFT, 0, false);
    test_text_event(&t, INPUT_EVENT_TEXT, S8("x"));
    test_text_event(&t, INPUT_EVENT_TEXT, S8("y"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("axyb"));
    test_key(&t, KEY_Z, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("ab"));
    CHECK_EQ_INT(f.edit.cursor, 1);
    // Ctrl+C copia a seleção; Ctrl+X copia e apaga.
    test_key(&t, KEY_A, MOD_CTRL, false);
    test_key(&t, KEY_C, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK_STR8(t.result.clipboard, S8("ab"));
    test_key(&t, KEY_END, 0, false);
    test_key(&t, KEY_LEFT, MOD_SHIFT, false);
    test_key(&t, KEY_X, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK_STR8(t.result.clipboard, S8("b"));
    CHECK_STR8(test_field_text(&f), S8("a"));
    test_field_frame(&t, &f);
    CHECK(t.result.clipboard.len == 0);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_text_field_mouse)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f = {0};
    ui_text_edit_init(&f.edit, arena, 60, false);
    ui_text_edit_set(&f.edit, S8("um dois três"));
    test_field_frame(&t, &f);
    // O cursor sobre o campo é o de texto; clicar dá o foco (sem anel) e põe o cursor no clique.
    f32 text_x = TEST_FIELD_X + 12.0f;
    f32 dois = font_measure(test_font, 14.5f, S8("um "));
    test_mouse_move(&t, 100, 30);
    test_field_frame(&t, &f);
    CHECK(t.result.cursor == UI_CURSOR_TEXT);
    test_mouse_button(&t, text_x + dois + 1.0f, 30, true);
    test_mouse_button(&t, text_x + dois + 1.0f, 30, false);
    test_field_frame(&t, &f);
    CHECK(f.result.signal.focused && !f.result.signal.focus_visible && f.result.focus_gained);
    CHECK_EQ_INT(f.edit.cursor, 3);
    CHECK_EQ_INT(f.edit.anchor, 3);
    // Duplo clique (perto e logo depois) seleciona a palavra sob o mouse.
    test_mouse_button(&t, text_x + dois + 4.0f, 30, true);
    test_mouse_button(&t, text_x + dois + 4.0f, 30, false);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.anchor, 3);
    CHECK_EQ_INT(f.edit.cursor, 7);
    // Arrastar seleciona do clique até o mouse (o clique longe do anterior não é duplo).
    t.time_us += 1000000;
    test_mouse_button(&t, text_x + 1.0f, 30, true);
    test_mouse_move(&t, text_x + 200.0f, 30);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.anchor, 0);
    CHECK_EQ_INT(f.edit.cursor, (i64) f.edit.len);
    test_mouse_button(&t, text_x + 200.0f, 30, false);
    // Shift+clique estende a seleção.
    t.time_us += 1000000;
    test_mouse_button(&t, text_x + 1.0f, 30, true);
    test_mouse_button(&t, text_x + 1.0f, 30, false);
    test_push_event(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                                      .button = MOUSE_BUTTON_LEFT,
                                      .position = {text_x + dois + 1.0f, 30},
                                      .mods = MOD_SHIFT});
    t.input.mouse_buttons |= 1u << MOUSE_BUTTON_LEFT;
    test_mouse_button(&t, text_x + dois + 1.0f, 30, false);
    t.time_us += 1000000;
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.anchor, 0);
    CHECK_EQ_INT(f.edit.cursor, 3);
    // Duplo clique em "x" com o botão ainda apertado, "é" digitado no lugar e o arraste até o
    // começo: as pontas da palavra seguem nas fronteiras do texto novo, nunca no meio do "é" (a
    // âncora caía no segundo byte dele).
    t.time_us += 1000000;
    ui_text_edit_set(&f.edit, S8("ab x"));
    test_field_frame(&t, &f);
    f32 x_at = text_x + font_measure(test_font, 14.5f, S8("ab ")) + 2.0f;
    test_mouse_button(&t, x_at, 30, true);
    test_mouse_button(&t, x_at, 30, false);
    test_mouse_button(&t, x_at, 30, true);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.anchor, 3);
    CHECK_EQ_INT(f.edit.cursor, 4);
    test_push_event(&t, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = S8("é")});
    test_field_frame(&t, &f);
    CHECK_STR8(ui_text_edit_text(&f.edit), S8("ab é"));
    test_mouse_move(&t, text_x + 1.0f, 30);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.anchor, 5);
    CHECK_EQ_INT(f.edit.cursor, 0);
    test_mouse_button(&t, text_x + 1.0f, 30, false);
    test_field_frame(&t, &f);
    // Clicar fora tira o foco: as reticências voltam e o campo avisa.
    test_mouse_button(&t, 280, 180, true);
    test_mouse_button(&t, 280, 180, false);
    test_field_frame(&t, &f);
    CHECK(!f.result.signal.focused && f.result.focus_lost && !t.result.text_input);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_text_field_scroll_and_caret)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    t.reduce_motion = false;
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 200, false, 100.0f);
    // Texto maior que o campo: com foco, rola até o cursor (a 12 px da borda, a largura dele).
    test_text_event(&t, INPUT_EVENT_TEXT, S8("Constituição Federal, art. 37"));
    test_field_frame(&t, &f);
    test_field_frame(&t, &f);
    Rect caret = t.result.text_input_rect;
    f32 view_right = TEST_FIELD_X + 100.0f - 12.0f;
    CHECK(caret.x1 <= view_right + 0.01f && caret.x1 >= view_right - 1.0f);
    // O cursor pisca: aceso agora, despertar na troca (530 ms), e para aceso 5 s depois da tecla.
    CHECK(t.result.wake_at_us == t.time_us + 530000);
    t.time_us += 600000;
    test_field_frame(&t, &f);
    CHECK(t.result.wake_at_us == t.time_us - 600000 + 1060000);
    t.time_us += 5000000;
    test_field_frame(&t, &f);
    CHECK(t.result.wake_at_us == 0 && !t.result.animating);
    // Home volta ao começo (rolagem 0).
    test_key(&t, KEY_HOME, 0, false);
    test_field_frame(&t, &f);
    CHECK_NEAR(t.result.text_input_rect.x0, TEST_FIELD_X + 12.0f, 0.5f);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_text_field_multiline_and_ime)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 300, true, 0.0f);
    // Enter quebra a linha; Ctrl+Enter envia; ↑ e ↓ andam por linha.
    test_text_event(&t, INPUT_EVENT_TEXT, S8("abc"));
    test_key(&t, KEY_ENTER, 0, false);
    test_text_event(&t, INPUT_EVENT_TEXT, S8("ab"));
    test_field_frame(&t, &f);
    CHECK(!f.result.submitted);
    CHECK_STR8(test_field_text(&f), S8("abc\nab"));
    test_key(&t, KEY_UP, 0, false);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.cursor, 2); // a mesma coluna: depois de "ab"
    test_key(&t, KEY_END, 0, false);
    test_key(&t, KEY_DOWN, 0, false);
    test_field_frame(&t, &f);
    CHECK_EQ_INT(f.edit.cursor, 6); // a coluna do fim de "abc" passa do fim de "ab"
    test_key(&t, KEY_ENTER, MOD_CTRL, false);
    test_field_frame(&t, &f);
    CHECK(f.result.submitted);
    // Colar quebras de linha num campo de várias linhas: "\r\n" e "\r" viram "\n".
    test_text_event(&t, INPUT_EVENT_PASTE, S8("\r\nx\ry"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("abc\nab\nx\ny"));
    // Composição do IME: aparece no cursor sem mudar o texto; confirmada, entra como texto.
    test_text_event(&t, INPUT_EVENT_TEXT_EDITING, S8("´"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("abc\nab\nx\ny"));
    CHECK(t.ui->compose_len == 2);
    // A composição que acabou chega vazia, e o texto vazio pode não ter ponteiro: copiar dele
    // era comportamento indefinido (o passeio aleatório achou, 23/11).
    test_text_event(&t, INPUT_EVENT_TEXT_EDITING, (Str8) {0});
    test_text_event(&t, INPUT_EVENT_TEXT, S8("é"));
    test_field_frame(&t, &f);
    CHECK_STR8(test_field_text(&f), S8("abc\nab\nx\nyé"));
    CHECK(t.ui->compose_len == 0);
    // Muitas linhas: a linha do cursor fica à vista (o campo rola por dentro).
    for (u32 i = 0; i < 8; i++) {
        test_key(&t, KEY_ENTER, 0, false);
    }
    test_text_event(&t, INPUT_EVENT_TEXT, S8("fim"));
    test_field_frame(&t, &f);
    test_field_frame(&t, &f);
    Rect caret = t.result.text_input_rect;
    CHECK(caret.y1 <= TEST_FIELD_Y + 100.0f && caret.y0 >= TEST_FIELD_Y);
    test_ui_free(&t);
    arena_destroy(arena);
}

// ---- Texto rico ---------------------------------------------------------------------------

static void test_type(TestUI *t, Str8 text)
{
    test_push_event(t, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = text});
}

// Um campo rico de várias linhas (200 × 100, como o do test_field_frame) no quadro.
static void test_rich_frame(TestUI *t, TestField *f)
{
    test_begin(t);
    UI_NODE(t->ui, 0, 0, &(UI_Style) {.padding = ui_edges_all(TEST_FIELD_X)})
    {
        f->id = ui_id(t->ui, S8("rico"));
        UI_TextFieldStyle style = {
            .box = {.width = ui_fixed(200.0f), .height = ui_fixed(100.0f)},
            .text = {.font = test_font, .size = 14.5f, .color = TEST_INK},
            .caret = TEST_BLUE,
            .caret_width = 1.5f,
        };
        f->result = ui_text_field(t->ui, f->id, &f->edit, &style);
    }
    test_end(t);
}

// A edição leva os estilos junto: o que se digita herda as marcas do caractere antes do cursor (ou
// as ligadas sem seleção), a quebra de parágrafo herda o parágrafo, apagar a quebra deixa o do
// primeiro, o desfazer devolve os estilos e set_rich guarda o que recebeu.
TEST(test_rich_edit)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f = {0};
    ui_text_edit_init_rich(&f.edit, arena, 500);
    UI_TextEdit *e = &f.edit;
    test_rich_frame(&t, &f);
    ui_focus_set(t.ui, f.id, false);
    test_rich_frame(&t, &f);
    // "ab", o negrito ligado sem seleção, "cd": só "cd" em negrito.
    test_type(&t, S8("ab"));
    test_rich_frame(&t, &f);
    ui_text_edit_toggle_marks(e, UI_RICH_BOLD);
    CHECK_EQ_INT(ui_text_edit_marks(e), UI_RICH_BOLD);
    test_type(&t, S8("cd"));
    test_rich_frame(&t, &f);
    CHECK_STR8(ui_text_edit_text(e), S8("abcd"));
    CHECK_EQ_INT(e->style[1], 0);
    CHECK_EQ_INT(e->style[2], UI_RICH_BOLD);
    CHECK_EQ_INT(e->style[3], UI_RICH_BOLD);
    // Selecionar "bc" e ligar o itálico: toda a seleção; as marcas dela são as comuns.
    e->anchor = 1;
    e->cursor = 3;
    CHECK_EQ_INT(ui_text_edit_marks(e), 0);
    ui_text_edit_toggle_marks(e, UI_RICH_ITALIC);
    CHECK_EQ_INT(e->style[1], UI_RICH_ITALIC);
    CHECK_EQ_INT(e->style[2], UI_RICH_BOLD | UI_RICH_ITALIC);
    CHECK_EQ_INT(ui_text_edit_marks(e), UI_RICH_ITALIC);
    ui_text_edit_toggle_marks(e, UI_RICH_ITALIC); // toda já tinha: desliga
    CHECK_EQ_INT(e->style[1], 0);
    // O parágrafo: centralizado; Enter no fim dele abre outro centralizado; o recuo só no segundo.
    e->anchor = e->cursor = 4;
    ui_text_edit_set_paragraph(e, UI_RICH_ALIGN_CENTER, UI_RICH_ALIGN);
    CHECK_EQ_INT(ui_text_edit_paragraph(e), UI_RICH_ALIGN_CENTER);
    test_key(&t, KEY_ENTER, 0, false);
    test_type(&t, S8("é"));
    test_rich_frame(&t, &f);
    CHECK_STR8(ui_text_edit_text(e), S8("abcd\né"));
    CHECK_EQ_INT(e->style[4], UI_RICH_ALIGN_CENTER); // o '\n' leva o parágrafo novo
    CHECK_EQ_INT(e->style[5], UI_RICH_BOLD);         // os dois bytes do "é"
    CHECK_EQ_INT(e->style[6], UI_RICH_BOLD);
    ui_text_edit_set_paragraph(e, UI_RICH_INDENT, UI_RICH_INDENT);
    CHECK_EQ_INT(e->style[4], UI_RICH_ALIGN_CENTER | UI_RICH_INDENT);
    CHECK_EQ_INT(e->first_paragraph, UI_RICH_ALIGN_CENTER);
    // A seleção pelos dois parágrafos: os dois mudam.
    e->anchor = 0;
    e->cursor = e->len;
    ui_text_edit_set_paragraph(e, UI_RICH_ALIGN_END, UI_RICH_ALIGN);
    CHECK_EQ_INT(e->first_paragraph, UI_RICH_ALIGN_END);
    CHECK_EQ_INT(e->style[4], UI_RICH_ALIGN_END | UI_RICH_INDENT);
    // Desfazer devolve o estilo de antes.
    test_key(&t, KEY_Z, MOD_CTRL, false);
    test_rich_frame(&t, &f);
    CHECK_EQ_INT(e->first_paragraph, UI_RICH_ALIGN_CENTER);
    CHECK_EQ_INT(e->style[4], UI_RICH_ALIGN_CENTER | UI_RICH_INDENT);
    // Apagar a quebra: o parágrafo junto fica com o estilo do primeiro.
    e->anchor = e->cursor = 5;
    test_key(&t, KEY_BACKSPACE, 0, false);
    test_rich_frame(&t, &f);
    CHECK_STR8(ui_text_edit_text(e), S8("abcdé"));
    CHECK_EQ_INT(ui_text_edit_paragraph(e), UI_RICH_ALIGN_CENTER);
    CHECK_EQ_INT(e->style[4], UI_RICH_BOLD);
    // set_rich: o estilo dado; um texto que o campo limpa entra sem estilo.
    const u8 styled[] = {UI_RICH_UNDERLINE, 0, UI_RICH_ALIGN_JUSTIFY, UI_RICH_BOLD};
    ui_text_edit_set_rich(e, S8("ab\nc"), styled, UI_RICH_INDENT);
    CHECK_EQ_INT(e->style[0], UI_RICH_UNDERLINE);
    CHECK_EQ_INT(e->style[2], UI_RICH_ALIGN_JUSTIFY);
    CHECK_EQ_INT(e->first_paragraph, UI_RICH_INDENT);
    CHECK_EQ_INT(e->typing, UI_RICH_BOLD);
    ui_text_edit_set_rich(e, S8("a\tb"), styled, UI_RICH_INDENT);
    CHECK_EQ_INT(e->style[0], 0);
    CHECK_EQ_INT(e->first_paragraph, 0);
    test_ui_free(&t);
    arena_destroy(arena);
}

// O lugar das linhas do texto rico: centralizado, no fim, o recuo da primeira linha (que quebra
// mais cedo), o justificado (as linhas cheias até a borda, a última no começo) e as quebras dadas.
// Desfazer devolve também as marcas de quem digita: o negrito aplicado à seleção e desfeito não
// fica ligado para o caractere seguinte.
TEST(test_rich_undo_typing)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f = {0};
    ui_text_edit_init_rich(&f.edit, arena, 500);
    UI_TextEdit *e = &f.edit;
    test_rich_frame(&t, &f);
    ui_focus_set(t.ui, f.id, false);
    test_rich_frame(&t, &f);
    test_type(&t, S8("a"));
    test_rich_frame(&t, &f);
    e->anchor = 0;
    e->cursor = 1;
    ui_text_edit_toggle_marks(e, UI_RICH_BOLD);
    CHECK_EQ_INT(e->style[0], UI_RICH_BOLD);
    test_key(&t, KEY_Z, MOD_CTRL, false);
    test_rich_frame(&t, &f);
    CHECK_EQ_INT(e->style[0], 0);
    test_type(&t, S8("b")); // troca a seleção de volta, "a"
    test_rich_frame(&t, &f);
    CHECK_STR8(ui_text_edit_text(e), S8("b"));
    CHECK_EQ_INT(e->style[0], 0);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_rich_layout)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    test_begin(&t);
    UI_TextStyle style = {.font = test_font, .size = 14.0f, .color = TEST_INK, .indent = 30.0f};
    Str8 text = S8("um dois tres quatro cinco seis sete oito\ncentro\nfim");
    u8 *bytes = PUSH_ARRAY(t.ui->frame_arena, u8, text.len);
    u64 first_nl = str8_find(text, S8("\n"), 0);
    u64 second_nl = str8_find(text, S8("\n"), first_nl + 1);
    bytes[first_nl] = UI_RICH_ALIGN_CENTER;
    bytes[second_nl] = UI_RICH_ALIGN_END;
    bytes[0] = bytes[1] = UI_RICH_BOLD;
    UI_TextBlock *b = ui_text_block_rich(t.ui, text, &style, bytes,
                                         UI_RICH_ALIGN_JUSTIFY | UI_RICH_INDENT, nullptr);
    f32 width = 150.0f;
    ui_text_wrap(t.ui->frame_arena, b, width);
    CHECK(b->line_count >= 4);
    CHECK_EQ_INT(b->glyph_marks[0], UI_RICH_BOLD);
    CHECK_EQ_INT(b->glyph_marks[2], 0);
    // O primeiro parágrafo: justificado com recuo; a primeira linha começa no recuo e quebrou em
    // largura − recuo; as cheias vão até a borda; a última dele não abre os espaços.
    u32 last_first = 0;
    while (last_first + 1 < b->line_count && b->lines[last_first + 1].paragraph == 0) {
        last_first++;
    }
    CHECK(last_first >= 1);
    CHECK(b->lines[0].x == 30.0f);
    CHECK(b->lines[0].width <= width - 30.0f + UI_LAYOUT_EPSILON);
    for (u32 l = 0; l < last_first; l++) {
        const UI_TextLine *line = &b->lines[l];
        u32 spaces = 0;
        for (u32 g = line->begin; g < line->end; g++) {
            spaces += ui_glyph_is_space(&b->run.glyphs[g]);
        }
        if (line->gap > 0.0f) {
            CHECK(fabsf(line->x + line->width + line->gap * (f32) spaces - width) < 0.01f);
        }
    }
    CHECK(b->lines[last_first].gap == 0.0f);
    // "centro" no meio e "fim" no fim da largura.
    const UI_TextLine *center = &b->lines[last_first + 1];
    const UI_TextLine *end = &b->lines[last_first + 2];
    CHECK(fabsf(center->x - (width - center->width) * 0.5f) < 0.01f);
    CHECK(fabsf(end->x - (width - end->width)) < 0.01f);
    // As quebras dadas: as linhas começam nelas (uma repetida e uma no fim do parágrafo saem), e
    // o '\n' abre linha mesmo sem quebra.
    u32 breaks[] = {0, 8, 8, (u32) first_nl, 20};
    b->breaks = breaks;
    b->break_count = ARRAY_COUNT(breaks);
    ui_text_wrap(t.ui->frame_arena, b, width);
    CHECK_EQ_INT(b->line_count, 5);
    CHECK_EQ_INT(b->run.glyphs[b->lines[1].begin].byte_offset, 8);
    CHECK_EQ_INT(b->run.glyphs[b->lines[2].begin].byte_offset, 20);
    CHECK_EQ_INT(b->lines[3].paragraph, 1);
    test_end(&t);
    test_ui_free(&t);
}

// O texto rico de leitura: o byte sob o mouse (o acerto que a correção usa para os grifos) e
// -1 fora das letras.
TEST(test_rich_text_hit)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    UI_TextStyle style = {.font = test_font, .size = 14.0f, .color = TEST_INK};
    Str8 text = S8("primeira linha\nsegunda");
    const UI_TextMark mark = {.begin = 0, .end = 8, .fill = TEST_THUMB};
    UI_RichText rich = {.marks = &mark, .mark_count = 1};
    UI_Id id = 0;
    for (u32 frame = 0; frame < 2; frame++) {
        test_begin(&t);
        UI_NODE(t.ui, 0, 0, &(UI_Style) {.width = ui_fixed(240.0f), .padding = ui_edges_all(10)})
        {
            id = ui_id(t.ui, S8("leitura"));
            ui_rich_text(t.ui, id, text, &style, &rich);
        }
        test_end(&t);
    }
    Rect rect = ui_rect(t.ui, id);
    CHECK(!rect_is_empty(rect));
    CHECK_EQ_INT(
        ui_rich_text_hit(t.ui, id, text, &style, &rich, v2(rect.x0 + 2.0f, rect.y0 + 4.0f)), 0);
    f32 second = rect.y0 + rect_height(rect) * 0.75f;
    CHECK_EQ_INT(ui_rich_text_hit(t.ui, id, text, &style, &rich, v2(rect.x0 + 2.0f, second)),
                 str8_find(text, S8("segunda"), 0));
    CHECK_EQ_INT(ui_rich_text_hit(t.ui, id, text, &style, &rich, v2(rect.x1 - 1.0f, second)), -1);
    CHECK_EQ_INT(ui_rich_text_hit(t.ui, id, text, &style, &rich, v2(5.0f, 5.0f)), -1);
    test_ui_free(&t);
}

// As chamadas (UI_TextRef): a largura delas entra depois do caractere (os seguintes andam) sem
// mudar as quebras dadas; na linha justificada, ela sai do espaço entre as palavras (a linha fecha
// na mesma borda); os retângulos vêm logo depois do caractere, os do mesmo lugar em sequência.
TEST(test_rich_text_refs)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    test_begin(&t);
    UI_TextStyle style = {.font = test_font, .size = 14.0f, .color = TEST_INK};
    Str8 text = S8("um dois tres quatro cinco seis sete oito");
    u32 breaks[] = {0, 20}; // "um dois tres quatro " | "cinco seis sete oito"
    const UI_TextRefStyle ref_style = {
        .font = test_font, .size = 9.0f, .raise = 5.0f, .before = 2.0f, .comma = TEST_INK};
    const UI_TextRef refs[] = {{.at = 2, .label = S8("1"), .color = TEST_INK},
                               {.at = 2, .label = S8("2"), .color = TEST_INK}};
    UI_RichText plain = {
        .first_paragraph = UI_RICH_ALIGN_JUSTIFY, .breaks = breaks, .break_count = 2};
    UI_RichText rich = plain;
    rich.refs = refs;
    rich.ref_count = ARRAY_COUNT(refs);
    rich.ref_style = &ref_style;
    UI_TextBlock *a = ui_rich_block(t.ui, text, &style, &plain);
    UI_TextBlock *b = ui_rich_block(t.ui, text, &style, &rich);
    ui_text_wrap(t.ui->frame_arena, b, 280.0f);
    f32 slot = b->glyph_slot[1]; // depois do "m" de "um"
    CHECK(slot > 2.0f);
    CHECK_EQ_INT(b->ref_glyph[0], 1);
    CHECK_EQ_INT(b->ref_glyph[1], 1);
    CHECK(fabsf((b->run.glyphs[2].x - a->run.glyphs[2].x) - slot) < 0.01f);
    // Numa largura em que as duas linhas justificam: as mesmas quebras, a mesma borda, e os
    // espaços da linha com as chamadas abrem menos.
    f32 width = b->lines[0].width + 3.0f;
    ui_text_wrap(t.ui->frame_arena, a, width);
    ui_text_wrap(t.ui->frame_arena, b, width);
    CHECK_EQ_INT(a->line_count, 2);
    CHECK_EQ_INT(b->line_count, 2);
    CHECK_EQ_INT(a->lines[1].begin, b->lines[1].begin);
    u32 spaces = 0;
    for (u32 g = b->lines[0].begin; g < b->lines[0].end; g++) {
        spaces += ui_glyph_is_space(&b->run.glyphs[g]);
    }
    CHECK(b->lines[0].gap > 0.0f && b->lines[0].gap < a->lines[0].gap);
    CHECK(fabsf(b->lines[0].x + b->lines[0].width + b->lines[0].gap * (f32) spaces - width) <
          0.01f);
    // Os retângulos: o primeiro número a 2 dp do "m", o segundo depois dele e da vírgula; a altura
    // da linha.
    Rect out[2];
    ui_rich_text_ref_rects(t.ui, text, &style, &rich, width, out);
    f32 m_right = a->run.glyphs[1].x + a->run.glyphs[1].advance;
    CHECK(fabsf(out[0].x0 - (m_right + 2.0f)) < 0.01f);
    CHECK(out[1].x0 > out[0].x1);
    CHECK(fabsf(out[1].x1 - (m_right + slot)) < 0.01f);
    CHECK(out[0].y0 == 0.0f && fabsf(out[0].y1 - b->line_height) < 0.01f);
    test_end(&t);
    test_ui_free(&t);
}

// Um botão com UI_NODE_KEEP_FOCUS não tira o foco do campo (a barra do editor).
TEST(test_keep_focus)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f = {0};
    ui_text_edit_init_rich(&f.edit, arena, 100);
    UI_Id button = 0;
    bool clicked = false;
    for (u32 frame = 0; frame < 6; frame++) {
        test_begin(&t);
        UI_NODE(t.ui, 0, 0, &(UI_Style) {.direction = UI_DIRECTION_COLUMN})
        {
            button = ui_id(t.ui, S8("negrito"));
            UI_NODE(t.ui, button, UI_NODE_CLICKABLE | UI_NODE_KEEP_FOCUS,
                    &(UI_Style) {.width = ui_fixed(40.0f), .height = ui_fixed(30.0f)})
            {}
            clicked = clicked || ui_signal(t.ui, button).clicked;
            f.id = ui_id(t.ui, S8("campo-rico"));
            f.result =
                ui_text_field(t.ui, f.id, &f.edit,
                              &(UI_TextFieldStyle) {
                                  .box = {.width = ui_fixed(200.0f), .height = ui_fixed(60.0f)},
                                  .text = {.font = test_font, .size = 14.0f, .color = TEST_INK}});
        }
        test_end(&t);
        if (frame == 1) {
            ui_focus_set(t.ui, f.id, false);
        }
        if (frame == 3) {
            test_mouse_button(&t, 20.0f, 15.0f, true);
            test_mouse_button(&t, 20.0f, 15.0f, false);
        }
    }
    CHECK(clicked);
    CHECK(ui_focus_id(t.ui) == f.id);
    test_ui_free(&t);
    arena_destroy(arena);
}

// As linhas visuais de um campo de várias linhas: o começo de cada uma em bytes, na largura do
// último quadro (a folha das discursivas grava isto com a resposta).
TEST(test_text_field_lines)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f;
    test_field_init(&t, &f, arena, 2000, true, 120.0f);
    u32 *starts = nullptr;
    UI_TextStyle style = {.font = test_font, .size = 14.5f, .color = TEST_INK};
    // Vazio: uma linha, no 0. Um campo de uma linha não tem linhas.
    CHECK_EQ_INT(ui_text_field_lines(t.ui, f.id, &f.edit, &style, arena, &starts), 1);
    ASSERT(starts != nullptr); // com uma linha, a lista existe
    CHECK_EQ_INT(starts[0], 0);
    // Dois parágrafos, o primeiro longo (quebra na largura de 96 px), e um parágrafo vazio.
    Str8 text = S8("palavra palavra palavra palavra palavra palavra\n\nfim");
    ui_text_edit_set(&f.edit, text);
    test_field_frame(&t, &f);
    u32 count = ui_text_field_lines(t.ui, f.id, &f.edit, &style, arena, &starts);
    CHECK(count >= 4);
    CHECK_EQ_INT(starts[0], 0);
    for (u32 i = 1; i < count; i++) {
        CHECK(starts[i] > starts[i - 1]);
    }
    CHECK_EQ_INT(starts[count - 1], text.len - 3); // "fim"
    CHECK_EQ_INT(starts[count - 2], text.len - 4); // o parágrafo vazio
    CHECK_EQ_INT(text.data[starts[1] - 1], ' ');   // a quebra cai depois do espaço
    CHECK(str8_starts_with(str8_skip(text, starts[1]), S8("palavra")));
    // Mais largo, menos linhas: a quebra segue a largura do último quadro.
    f.width = 280.0f;
    test_field_frame(&t, &f);
    CHECK(ui_text_field_lines(t.ui, f.id, &f.edit, &style, arena, &starts) < count);
    test_ui_free(&t);
    arena_destroy(arena);
}

TEST(test_text_field_disabled_and_keys)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    Arena *arena = arena_create(0);
    TestField f = {.disabled = true};
    ui_text_edit_init(&f.edit, arena, 20, false);
    test_field_frame(&t, &f);
    test_mouse_button(&t, 50, 30, true);
    test_mouse_button(&t, 50, 30, false);
    test_text_event(&t, INPUT_EVENT_TEXT, S8("x"));
    test_field_frame(&t, &f);
    CHECK(!f.result.signal.focused && f.edit.len == 0);
    // ui_key_take: uma tecla não usada pela UI, com o foco num botão, é pega na construção.
    UI_Id button = 0;
    for (u32 frame = 0; frame < 3; frame++) {
        if (frame == 1) {
            ui_focus_set(t.ui, button, true);
            test_key(&t, KEY_RIGHT, 0, false);
            test_key(&t, KEY_RIGHT, MOD_SHIFT, false);
        }
        test_begin(&t);
        button = ui_id(t.ui, S8("botao"));
        if (frame == 2) {
            CHECK(!ui_key_take(t.ui, button, KEY_RIGHT, 0));
        }
        if (frame == 1) {
            CHECK(ui_key_take(t.ui, button, KEY_RIGHT, MOD_SHIFT));
            CHECK(ui_key_take(t.ui, button, KEY_RIGHT, 0));
            CHECK(!ui_key_take(t.ui, button, KEY_RIGHT, 0));
        }
        UI_NODE(t.ui, button, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                &(UI_Style) {.width = ui_fixed(20), .height = ui_fixed(20)})
        {}
        test_end(&t);
    }
    test_ui_free(&t);
    arena_destroy(arena);
}

// ---- Camadas ---------------------------------------------------------------------------------

typedef struct TestModal {
    UI_Id behind, modal, first, second;
    UI_ModalSignal signal;
    bool open;
    bool closing;
} TestModal;

// Um botão atrás (0..100 × 0..40) e um modal de 120 × 80 centrado em 300 × 200 (90..210 ×
// 60..140) com dois botões (100..140 e 150..190, y 70..90).
static void test_modal_frame(TestUI *t, TestModal *m)
{
    test_begin(t);
    m->behind = test_box(t->ui, S8("atras"), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                         (UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)});
    m->modal = ui_id(t->ui, S8("modal"));
    if (m->open) {
        UI_ModalStyle style = {
            .scrim = 0x80000000u,
            .box = {.width = ui_fixed(120),
                    .height = ui_fixed(80),
                    .padding = ui_edges_all(10),
                    .gap = 10,
                    .background = TEST_CLEAR | 0xFF000000u},
            .top = -1.0f,
            .opacity = 1.0f,
            .closing = m->closing,
        };
        m->signal = ui_modal_begin(t->ui, m->modal, &style);
        m->first = test_box(t->ui, S8("primeiro"), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                            (UI_Style) {.width = ui_fixed(40), .height = ui_fixed(20)});
        m->second = test_box(t->ui, S8("segundo"), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                             (UI_Style) {.width = ui_fixed(40), .height = ui_fixed(20)});
        ui_modal_end(t->ui);
    }
    test_end(t);
}

TEST(test_modal_layer)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    TestModal m = {0};
    test_modal_frame(&t, &m);
    ui_focus_set(t.ui, m.behind, true);
    m.open = true;
    test_modal_frame(&t, &m);
    test_modal_frame(&t, &m);
    CHECK(ui_modal_active(t.ui));
    CHECK_RECT(test_rect(&t, m.first), 100, 70, 140, 90);
    // O véu cobre o que está atrás: sem hover nem clique, e o Enter do foco que ficou atrás
    // não clica.
    test_mouse_move(&t, 50, 20);
    test_modal_frame(&t, &m);
    CHECK(!ui_signal(t.ui, m.behind).hovered && t.result.cursor == UI_CURSOR_DEFAULT);
    test_key(&t, KEY_ENTER, 0, false);
    test_modal_frame(&t, &m);
    CHECK(!ui_signal(t.ui, m.behind).clicked);
    // Tab circula só dentro do modal.
    UI_Id order[] = {m.first, m.second, m.first};
    for (u32 i = 0; i < ARRAY_COUNT(order); i++) {
        test_key(&t, KEY_TAB, 0, false);
        test_modal_frame(&t, &m);
        CHECK(ui_focus_id(t.ui) == order[i]);
    }
    test_key(&t, KEY_TAB, MOD_SHIFT, false);
    test_modal_frame(&t, &m);
    CHECK(ui_focus_id(t.ui) == m.second);
    // Esc é do modal: sinalizado, e o foco fica.
    test_key(&t, KEY_ESCAPE, 0, false);
    test_modal_frame(&t, &m);
    CHECK(m.signal.escape && ui_focus_id(t.ui) == m.second);
    // Clique no véu é sinalizado; na caixa (fora dos botões), não.
    test_mouse_button(&t, 20, 180, true);
    test_mouse_button(&t, 20, 180, false);
    test_modal_frame(&t, &m);
    CHECK(m.signal.scrim_clicked && !ui_signal(t.ui, m.behind).clicked);
    test_mouse_button(&t, 200, 130, true);
    test_mouse_button(&t, 200, 130, false);
    test_modal_frame(&t, &m);
    CHECK(!m.signal.scrim_clicked);
    // Saindo: visível, mas o que está atrás já recebe o clique.
    m.closing = true;
    test_mouse_button(&t, 50, 20, true);
    test_mouse_button(&t, 50, 20, false);
    test_modal_frame(&t, &m);
    test_mouse_button(&t, 50, 20, true);
    test_mouse_button(&t, 50, 20, false);
    test_modal_frame(&t, &m);
    CHECK(ui_signal(t.ui, m.behind).clicked && !ui_modal_active(t.ui));
    m.open = false;
    test_modal_frame(&t, &m);
    test_ui_free(&t);
}

TEST(test_popover_layer)
{
    TestUI t;
    test_ui_init(&t, 300, 200, 1.0f);
    UI_Id under = 0;
    UI_Id popover = 0;
    UI_PopoverSignal signal = {0};
    bool open = true;
    Rect anchor = {20, 20, 120, 40};
    for (u32 frame = 0; frame < 6; frame++) {
        if (frame == 2) { // clique fora: fecha só o popover, e o botão embaixo não o recebe
            test_mouse_button(&t, 250, 20, true);
            test_mouse_button(&t, 250, 20, false);
        }
        if (frame == 4) {
            test_key(&t, KEY_ESCAPE, 0, false);
        }
        test_begin(&t);
        under = test_box(t.ui, S8("embaixo"), UI_NODE_CLICKABLE,
                         (UI_Style) {.width = ui_fixed(300), .height = ui_fixed(200)});
        popover = ui_id(t.ui, S8("lista"));
        if (open) {
            UI_PopoverStyle style = {
                .box = {.width = ui_fixed(100), .height = ui_fixed(60), .background = TEST_BLUE},
                .anchor = anchor,
                .gap = 4,
                .margin = 8,
                .opacity = 1,
            };
            signal = ui_popover_begin(t.ui, popover, &style);
            ui_popover_end(t.ui);
        }
        test_end(&t);
        if (frame == 1) {
            CHECK_RECT(test_rect(&t, popover), 20, 44, 120, 104);
            CHECK(!signal.above);
        }
        if (frame == 2) {
            CHECK(signal.dismissed && !ui_signal(t.ui, under).clicked);
            anchor = (Rect) {20, 150, 120, 170}; // perto do fim: abre em cima
        }
        if (frame == 3) {
            CHECK(signal.above);
            CHECK_RECT(test_rect(&t, popover), 20, 86, 120, 146);
        }
        if (frame == 4) {
            CHECK(signal.escape && !signal.dismissed);
            open = false;
        }
    }
    test_ui_free(&t);
}

// A árvore de test_semantic_tree: um grupo com um texto solto, um botão nomeado pelo texto de
// dentro, uma caixa de marcar com o nome dado e um botão rolado para fora da vista.
static UI_Id test_semantic_frame(TestUI *t, const UI_TextStyle *style)
{
    UI_Id salvar = 0;
    test_begin(t);
    UI_NODE(t->ui, ui_id(t->ui, S8("painel")), 0,
            &(UI_Style) {.width = ui_fixed(300), .direction = UI_DIRECTION_COLUMN})
    {
        ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_GROUP, .name = S8("Painel")});
        ui_text(t->ui, S8("Um texto solto"), style);
        salvar = ui_id(t->ui, S8("salvar"));
        UI_NODE(t->ui, salvar, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                &(UI_Style) {.width = ui_fixed(80), .height = ui_fixed(30)})
        {
            ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON});
            ui_text(t->ui, S8("Salvar"), style);
        }
        UI_NODE(t->ui, ui_id(t->ui, S8("lembrar")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                &(UI_Style) {.width = ui_fixed(20), .height = ui_fixed(20)})
        {
            ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_CHECKBOX,
                                               .states = UI_SEM_CHECKED,
                                               .name = S8("Lembrar")});
            ui_text(t->ui, S8("não é o nome"), style);
        }
        // Um título (atômico) com um botão de ícone dentro: o botão fica, filho do título, e o
        // texto dele não entra no nome do título.
        UI_NODE(t->ui, 0, 0, &(UI_Style) {.width = ui_fixed(200)})
        {
            ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_HEADING, .level = 1});
            ui_text(t->ui, S8("Configurações"), style);
            UI_NODE(t->ui, ui_id(t->ui, S8("alternar")), UI_NODE_CLICKABLE,
                    &(UI_Style) {.width = ui_fixed(20), .height = ui_fixed(20)})
            {
                ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = S8("Editar")});
                ui_text(t->ui, S8("lápis"), style);
            }
        }
        UI_NODE(t->ui, ui_id(t->ui, S8("rolagem")), UI_NODE_SCROLL_Y,
                &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)})
        {
            UI_NODE(t->ui, 0, UI_NODE_ABSOLUTE,
                    &(UI_Style) {
                        .width = ui_fixed(80), .height = ui_fixed(30), .float_offset = {0, 500}})
            {
                ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = S8("Longe")});
            }
        }
    }
    test_end(t);
    return salvar;
}

// A árvore semântica: o pai semântico é o ancestral anotado mais próximo; os textos soltos de um
// grupo viram nós de texto, e os de dentro de um botão, o nome dele (ou a descrição, quando o nome
// foi dado); o nome dado vale; o estado,
// o foco e o recorte (o botão rolado para fora fica sem retângulo) chegam; desligada, a coleta
// não guarda nada (e ui_semantic não faz nada).
TEST(test_semantic_tree)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    UI_TextStyle style = test_text_style(14, UI_WRAP_NONE);
    t.semantics = true;
    UI_Id salvar = test_semantic_frame(&t, &style);
    const UI_AccessNode *check = ui_access_find(t.ui, UI_ROLE_CHECKBOX, S8("Lembrar"));
    CHECK(check != nullptr && (check->states & UI_SEM_CHECKED) != 0);
    ui_focus_set(t.ui, salvar, true);

    t.semantics = false;
    (void) test_semantic_frame(&t, &style);
    const UI_AccessNode *nodes = nullptr;
    CHECK_EQ_INT(ui_access(t.ui, &nodes), 0);
    CHECK(ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Salvar")) == nullptr);

    t.semantics = true;
    (void) test_semantic_frame(&t, &style);
    CHECK_EQ_INT(ui_access(t.ui, &nodes), 7);
    const UI_AccessNode *heading = ui_access_find(t.ui, UI_ROLE_HEADING, S8("Configurações"));
    const UI_AccessNode *edit = ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Editar"));
    CHECK(heading != nullptr && heading->level == 1 && edit != nullptr);
    if (heading != nullptr && edit != nullptr) {
        CHECK_EQ_INT(edit->parent, (u32) (heading - nodes));
    }
    const UI_AccessNode *group = ui_access_find(t.ui, UI_ROLE_GROUP, S8("Painel"));
    const UI_AccessNode *text = ui_access_find(t.ui, UI_ROLE_TEXT, S8("Um texto solto"));
    const UI_AccessNode *button = ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Salvar"));
    const UI_AccessNode *far = ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Longe"));
    CHECK(ui_access_find(t.ui, UI_ROLE_TEXT, S8("não é o nome")) == nullptr);
    CHECK(group != nullptr && text != nullptr && button != nullptr && far != nullptr);
    if (group != nullptr && text != nullptr && button != nullptr && far != nullptr) {
        u32 g = (u32) (group - nodes);
        CHECK_EQ_INT(group->parent, UINT32_MAX);
        CHECK_EQ_INT(text->parent, g);
        CHECK_EQ_INT(button->parent, g);
        CHECK_EQ_INT(far->parent, g);
        CHECK(button->focused && button->focusable && button->id == salvar);
        CHECK(!rect_is_empty(button->rect));
        CHECK(rect_is_empty(far->rect));
    }
    Str8 dump = ui_access_dump(t.ui, t.frame_arena);
    CHECK(str8_find(dump, S8("\n  botão “Salvar” [foco]\n"), 0) < dump.len);
    CHECK(str8_find(dump, S8("  caixa de marcar “Lembrar” — “não é o nome” [marcado]"), 0) <
          dump.len);
    CHECK(str8_find(dump, S8("botão “Longe” [fora da vista]"), 0) < dump.len);
    test_ui_free(&t);
}

// Com um modal aberto, a árvore semântica tem só o que está dentro dele, como o Tab: a página de
// trás sai (o leitor de tela ouvia as duas misturadas); fechado, ela volta.
static void test_semantic_modal_frame(TestUI *t, bool open)
{
    test_begin(t);
    UI_NODE(t->ui, ui_id(t->ui, S8("atras")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40)})
    {
        ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = S8("Atrás")});
    }
    if (open) {
        UI_ModalStyle style = {
            .scrim = 0x80000000u,
            .box = {.width = ui_fixed(120), .height = ui_fixed(80)},
            .top = -1.0f,
            .opacity = 1.0f,
        };
        (void) ui_modal_begin(t->ui, ui_id(t->ui, S8("modal")), &style);
        ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_DIALOG, .name = S8("Diálogo")});
        UI_NODE(t->ui, ui_id(t->ui, S8("dentro")), UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
                &(UI_Style) {.width = ui_fixed(40), .height = ui_fixed(20)})
        {
            ui_semantic(t->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = S8("Dentro")});
        }
        ui_modal_end(t->ui);
    }
    test_end(t);
}

TEST(test_semantic_modal)
{
    TestUI t;
    test_ui_init(&t, 400, 300, 1.0f);
    t.semantics = true;
    test_semantic_modal_frame(&t, true);
    CHECK(ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Dentro")) != nullptr);
    CHECK(ui_access_find(t.ui, UI_ROLE_DIALOG, S8("Diálogo")) != nullptr);
    CHECK(ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Atrás")) == nullptr);
    test_semantic_modal_frame(&t, false);
    test_semantic_modal_frame(&t, false);
    CHECK(ui_access_find(t.ui, UI_ROLE_BUTTON, S8("Atrás")) != nullptr);
    test_ui_free(&t);
}

// Os estados forçados (ui_force_signal, a vitrine dos componentes): o nó responde com o estado
// pedido só no quadro do pedido, o clique nunca é forçado, o foco de verdade não muda, e o foco
// forçado desenha o anel inteiro em volta do nó.
static void test_force_frame(TestUI *t, bool force)
{
    test_begin(t);
    UI_Id id = ui_id(t->ui, S8("botao"));
    if (force) {
        ui_force_signal(t->ui, id,
                        (UI_Signal) {.hovered = true, .clicked = true, .focus_visible = true});
    }
    t->forced_seen = ui_signal(t->ui, id);
    UI_NODE(t->ui, ui_id(t->ui, S8("margem")), 0,
            &(UI_Style) {.padding = ui_edges_all(20), .width = ui_fit()})
    {
        UI_NODE(
            t->ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE,
            &(UI_Style) {.width = ui_fixed(100), .height = ui_fixed(40), .background = TEST_BLUE})
        {}
    }
    test_end(t);
}

TEST(test_force_signal)
{
    TestUI t;
    test_ui_init(&t, 200, 100, 1.0f);
    test_force_frame(&t, true);
    CHECK(t.forced_seen.hovered && t.forced_seen.focused && t.forced_seen.focus_visible);
    CHECK(!t.forced_seen.clicked && !t.forced_seen.pressed);
    CHECK(ui_focus_id(t.ui) == 0);
    // O botão em (20, 20)–(120, 60) e o anel de 2 px a 2 px dele: colunas 16 e 17.
    CHECK(test_pixel(&t, 16, 40) == (TEST_RING & 0xFFFFFFu));
    // No quadro seguinte, sem o pedido: nada forçado, e o anel sai.
    test_force_frame(&t, false);
    CHECK(!t.forced_seen.hovered && !t.forced_seen.focused);
    CHECK(test_pixel(&t, 16, 40) == TEST_CLEAR);
    test_ui_free(&t);
}

int main(void)
{
    Arena *arena = arena_create(0);
    Font_LoadResult font =
        font_face_load(arena, str8(inter_regular, sizeof(inter_regular)), S8("Inter Regular"));
    ASSERT(font.face != nullptr);
    test_font = font.face;
    Font_LoadResult icons =
        font_face_load(arena, str8(icons_solid, sizeof(icons_solid)), S8("Ícones sólidos"));
    ASSERT(icons.face != nullptr);
    test_icons = icons.face;

    RUN_TEST(test_layout_fixed_and_grow);
    RUN_TEST(test_layout_hairline_never_vanishes);
    RUN_TEST(test_layout_grow_weights);
    RUN_TEST(test_layout_min_max);
    RUN_TEST(test_layout_percent);
    RUN_TEST(test_layout_fit_container);
    RUN_TEST(test_layout_alignment);
    RUN_TEST(test_layout_alignment_overflow_starts);
    RUN_TEST(test_layout_gap_padding_border);
    RUN_TEST(test_layout_shrink);
    RUN_TEST(test_layout_cross_axis);
    RUN_TEST(test_layout_spacer_and_scale);
    RUN_TEST(test_layout_absurd_sizes);
    RUN_TEST(test_text_wrap_words);
    RUN_TEST(test_text_wrap_narrowing);
    RUN_TEST(test_text_spaces_newlines_and_empty);
    RUN_TEST(test_text_ellipsis);
    RUN_TEST(test_layout_floating);
    RUN_TEST(test_pixel_alignment);
    RUN_TEST(test_interaction_hover_and_click);
    RUN_TEST(test_interaction_arrow_cursor);
    RUN_TEST(test_interaction_disabled);
    RUN_TEST(test_interaction_keyboard);
    RUN_TEST(test_interaction_needs_redraw);
    RUN_TEST(test_interaction_clip_and_nesting);
    RUN_TEST(test_scroll_wheel_and_limits);
    RUN_TEST(test_scroll_rigid);
    RUN_TEST(test_scroll_focus_reveal_requests_frame);
    RUN_TEST(test_list_virtual_matches_full);
    RUN_TEST(test_scroll_nested_chaining);
    RUN_TEST(test_scrollbar_drag_and_page);
    RUN_TEST(test_scrollbar_covers_content);
    RUN_TEST(test_draw_focus_ring);
    RUN_TEST(test_draw_floating_on_top);
    RUN_TEST(test_draw_text_culling);
    RUN_TEST(test_text_shape_cache);
    RUN_TEST(test_draw_text_baseline);
    RUN_TEST(test_draw_text_subpixel);
    RUN_TEST(test_ids);
    RUN_TEST(test_cache_reuse);
    RUN_TEST(test_cache_growth);
    RUN_TEST(test_motion_curve);
    RUN_TEST(test_anim_values);
    RUN_TEST(test_anim_interrupt);
    RUN_TEST(test_anim_from_delay_and_wake);
    RUN_TEST(test_anim_color);
    RUN_TEST(test_anim_reduce_motion_and_discard);
    RUN_TEST(test_subtree_fade_and_translate);
    RUN_TEST(test_absolute_nodes);
    RUN_TEST(test_node_paint);
    RUN_TEST(test_passthrough_tip);
    RUN_TEST(test_reveal_clip);
    RUN_TEST(test_smooth_scroll);
    RUN_TEST(test_scrollbar_rest);
    RUN_TEST(test_focus_ring_fade);
    RUN_TEST(test_fractional_border);
    RUN_TEST(test_icon_centering);
    RUN_TEST(test_icon_with_text);
    RUN_TEST(test_icon_scale_quantized);
    RUN_TEST(test_text_edit_utf8);
    RUN_TEST(test_text_edit_words);
    RUN_TEST(test_text_edit_paste_composes);
    RUN_TEST(test_text_edit_paste_limit_undo_clipboard);
    RUN_TEST(test_text_field_mouse);
    RUN_TEST(test_text_field_scroll_and_caret);
    RUN_TEST(test_text_field_multiline_and_ime);
    RUN_TEST(test_text_field_lines);
    RUN_TEST(test_rich_edit);
    RUN_TEST(test_rich_undo_typing);
    RUN_TEST(test_rich_layout);
    RUN_TEST(test_rich_text_hit);
    RUN_TEST(test_rich_text_refs);
    RUN_TEST(test_keep_focus);
    RUN_TEST(test_text_field_disabled_and_keys);
    RUN_TEST(test_modal_layer);
    RUN_TEST(test_popover_layer);
    RUN_TEST(test_semantic_tree);
    RUN_TEST(test_semantic_modal);
    RUN_TEST(test_force_signal);

    arena_destroy(arena);
    scratch_release_thread();
    return test_finish("ui");
}
