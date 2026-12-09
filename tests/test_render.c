// test_render.c — testes do rasterizador (render): limpeza, retângulos, antisserrilhado,
// mistura, recortes, opacidade de grupo, caixas arredondadas com borda, máscaras, stride e
// entradas absurdas.
// Os valores esperados são calculados à mão (as contas estão nos comentários); no fim, cenas
// inteiras são comparadas com as imagens de referência de tests/golden/ (aceita
// --update-golden para regravá-las).

#include <float.h>
#include <stdatomic.h>
#include <threads.h> // os executores de teste das faixas paralelas (só Linux: não roda no Wine)

#include "base/base.c"
#include "png/png.c"
#include "render/render.c"

#include "test.h"

// ---- Utilitários ------------------------------------------------------------------

// Valor que nenhum desenho pode escrever: ocupa o espaço entre width e stride das linhas.
#define TEST_SENTINEL 0xDEADBEEFu

#define TEST_BLACK 0x00000000u
#define TEST_WHITE 0x00FFFFFFu

// Alvo com todos os pixels (inclusive entre width e stride) iguais a TEST_SENTINEL.
static Bitmap test_bitmap(Arena *arena, i32 width, i32 height, i32 stride)
{
    u64 count = (u64) stride * (u64) height;
    u32 *pixels = PUSH_ARRAY(arena, u32, count);
    for (u64 i = 0; i < count; i++) {
        pixels[i] = TEST_SENTINEL;
    }
    return (Bitmap) {.pixels = pixels, .width = width, .height = height, .stride = stride};
}

static u32 test_pixel(Bitmap bitmap, i32 x, i32 y)
{
    return bitmap.pixels[(i64) y * bitmap.stride + x];
}

static u32 test_gray(u32 level) { return level << 16u | level << 8u | level; }

static bool test_padding_intact(Bitmap bitmap)
{
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = bitmap.width; x < bitmap.stride; x++) {
            if (test_pixel(bitmap, x, y) != TEST_SENTINEL) {
                return false;
            }
        }
    }
    return true;
}

static void test_check_pixel(Bitmap bitmap, i32 x, i32 y, u32 expected, int line)
{
    test_check_count++;
    u32 actual = test_pixel(bitmap, x, y);
    if (actual != expected) {
        test_failure_count++;
        fprintf(stderr, "%s:%d: pixel (%d, %d) = %08X, esperado %08X\n", __FILE__, line, x, y,
                actual, expected);
    }
}

#define CHECK_PIXEL(bitmap, x, y, expected) \
    test_check_pixel((bitmap), (x), (y), (expected), __LINE__)

// Confere o alvo inteiro contra `expected` (mesmas dimensões), apontando a primeira diferença.
static void test_check_same(Bitmap actual, Bitmap expected, int line)
{
    test_check_count++;
    i32 differences = 0;
    for (i32 y = 0; y < actual.height; y++) {
        for (i32 x = 0; x < actual.width; x++) {
            u32 a = test_pixel(actual, x, y);
            u32 e = test_pixel(expected, x, y);
            if (a != e && differences++ == 0) {
                fprintf(stderr, "%s:%d: pixel (%d, %d) = %08X, esperado %08X\n", __FILE__, line, x,
                        y, a, e);
            }
        }
    }
    if (differences > 0) {
        test_failure_count++;
        fprintf(stderr, "%s:%d: %d pixels diferentes\n", __FILE__, line, differences);
    }
}

#define CHECK_SAME(actual, expected) test_check_same((actual), (expected), __LINE__)

// Referência da mistura: round((s·α + d·(255 − α)) / 255) por divisão inteira direta.
static u32 test_blend_reference(u32 dst, u32 src, u32 alpha)
{
    u32 out = 0;
    for (u32 shift = 0; shift <= 16; shift += 8) {
        u32 s = (src >> shift) & 255u;
        u32 d = (dst >> shift) & 255u;
        out |= ((2 * (s * alpha + d * (255 - alpha)) + 255) / 510) << shift;
    }
    return out;
}

// Gerador pseudoaleatório determinístico (xorshift64*) para os testes de comparação.
typedef struct TestRandom {
    u64 state;
} TestRandom;

static u32 test_random_u32(TestRandom *rng)
{
    rng->state ^= rng->state >> 12u;
    rng->state ^= rng->state << 25u;
    rng->state ^= rng->state >> 27u;
    return (u32) ((rng->state * 0x2545F4914F6CDD1Dull) >> 32u);
}

static f32 test_random_f32(TestRandom *rng, f32 lo, f32 hi)
{
    return lo + (hi - lo) * ((f32) (test_random_u32(rng) >> 8u) / 16777216.0f);
}

// ---- Mistura ----------------------------------------------------------------------

TEST(test_blend_arithmetic)
{
    // r_div255 arredonda corretamente em todo o domínio usado.
    bool division_ok = true;
    for (u32 x = 0; x <= 255 * 255; x++) {
        division_ok = division_ok && r_div255(x) == (2 * x + 255) / 510;
    }
    CHECK(division_ok);

    // r_blend contra a fórmula direta para todo alfa, fonte e destino. Cada canal percorre
    // uma combinação diferente; o vermelho cobre todas.
    bool blend_ok = true;
    for (u32 alpha = 0; alpha <= 255; alpha++) {
        for (u32 s = 0; s <= 255; s++) {
            for (u32 d = 0; d <= 255; d++) {
                u32 src = s << 16u | (255 - s) << 8u | (s ^ 0x5Au);
                u32 dst = d << 16u | (d ^ 0xA5u) << 8u | (255 - d);
                blend_ok =
                    blend_ok && r_blend(dst, src, alpha) == test_blend_reference(dst, src, alpha);
            }
        }
    }
    CHECK(blend_ok);

    // r_coverage_u8 arredonda como roundf (metade para cima) sem chamar a libm. Confere uma
    // amostra espalhada de [0, 1] e, em volta de cada empate k + 0.5, os 64 f32 de cada lado.
    bool coverage_ok = true;
    for (u32 bits = 0; bits <= 0x3F800000u; bits += 4099) {
        f32 c;
        memcpy(&c, &bits, sizeof(c));
        coverage_ok = coverage_ok && r_coverage_u8(c) == (u32) roundf(c * 255.0f);
    }
    for (u32 k = 0; k < 255; k++) {
        f32 c = ((f32) k + 0.5f) / 255.0f;
        u32 bits;
        memcpy(&bits, &c, sizeof(bits));
        for (u32 b = bits - 64; b <= bits + 64; b++) {
            memcpy(&c, &b, sizeof(c));
            coverage_ok = coverage_ok && r_coverage_u8(c) == (u32) roundf(c * 255.0f);
        }
    }
    coverage_ok = coverage_ok && r_coverage_u8(NAN) == 0 && r_coverage_u8(-1.0f) == 0 &&
                  r_coverage_u8(2.0f) == 255 && r_coverage_u8(1.0f) == 255;
    CHECK(coverage_ok);
}

TEST(test_spans_match_scalar)
{
    // Os laços de faixa (SSE2 em grupos de 4, escalar no resto) dão exatamente o mesmo que a
    // conta escalar pixel a pixel, para todo comprimento e todo alinhamento.
    enum {
        MAX_COUNT = 67
    };
    TestRandom rng = {0x243F6A8885A308D3ull};
    u32 pixels[MAX_COUNT];
    u32 expected[MAX_COUNT];
    u8 coverage[MAX_COUNT];
    bool fill_ok = true;
    bool blend_ok = true;
    bool mask_ok = true;
    bool mode_ok = true;
    for (i32 iteration = 0; iteration < 600; iteration++) {
        u32 rgb = test_random_u32(&rng) & 0x00FFFFFFu;
        i32 count = (i32) (test_random_u32(&rng) % MAX_COUNT);

        // Preenchimento opaco.
        for (i32 i = 0; i < count; i++) {
            pixels[i] = test_random_u32(&rng) & 0x00FFFFFFu;
        }
        r_span_fill(pixels, count, rgb);
        for (i32 i = 0; i < count; i++) {
            fill_ok = fill_ok && pixels[i] == rgb;
        }

        // Mistura com α constante; o byte alto do destino é ignorado e sai zerado.
        u32 alpha = 1 + test_random_u32(&rng) % 254;
        for (i32 i = 0; i < count; i++) {
            pixels[i] = test_random_u32(&rng);
            expected[i] = r_blend(pixels[i], rgb, alpha);
        }
        r_span_blend(pixels, count, rgb, alpha);
        for (i32 i = 0; i < count; i++) {
            blend_ok = blend_ok && pixels[i] == expected[i];
        }

        // Máscara com coberturas parecidas com as de glifos (muito 0 e 255, grupos inteiros
        // de cada), com cor opaca e translúcida.
        u32 mask_alpha = iteration % 2 == 0 ? 255 : test_random_u32(&rng) % 256;
        for (i32 i = 0; i < count; i++) {
            u32 pick = test_random_u32(&rng) % 8;
            coverage[i] = (u8) (pick < 3 ? 0 : (pick < 5 ? 255 : test_random_u32(&rng) % 256));
            if (i % 8 >= 4 && iteration % 3 == 0) {
                coverage[i] = coverage[i - 4]; // grupos repetidos: todos 0 ou todos 255
            }
            pixels[i] = test_random_u32(&rng) & 0x00FFFFFFu;
            u32 a = mask_alpha == 255 ? coverage[i] : r_mul255(coverage[i], mask_alpha);
            expected[i] = a == 0 ? pixels[i] : r_blend(pixels[i], rgb, a);
        }
        r_mask_row(pixels, coverage, count, rgb, mask_alpha);
        for (i32 i = 0; i < count; i++) {
            mask_ok = mask_ok && pixels[i] == expected[i];
        }

        // A mesma máscara nas misturas do marca-texto (a tela e a multiplicação).
        R_Blend blend = iteration % 2 == 0 ? R_BLEND_SCREEN : R_BLEND_MULTIPLY;
        for (i32 i = 0; i < count; i++) {
            pixels[i] = test_random_u32(&rng) & 0x00FFFFFFu;
            u32 a = mask_alpha == 255 ? coverage[i] : r_mul255(coverage[i], mask_alpha);
            u32 mixed = r_blend_mode_color(pixels[i], rgb, blend);
            expected[i] = a == 0 ? pixels[i] : (a == 255 ? mixed : r_blend(pixels[i], mixed, a));
        }
        r_mask_row_mode(pixels, coverage, count, rgb, mask_alpha, blend);
        for (i32 i = 0; i < count; i++) {
            mode_ok = mode_ok && pixels[i] == expected[i];
        }
    }
    CHECK(fill_ok);
    CHECK(blend_ok);
    CHECK(mask_ok);
    CHECK(mode_ok);
}

// ---- Limpeza e retângulos -----------------------------------------------------------

TEST(test_clear)
{
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 7, 5, 9);
    R_Frame *frame = r_begin(arena, bitmap, 0x80123456u); // o alfa da limpeza é ignorado
    R_Stats stats = r_end(frame);
    CHECK_EQ_INT(stats.command_count, 0);
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = 0; x < bitmap.width; x++) {
            CHECK_PIXEL(bitmap, x, y, 0x00123456u);
        }
    }
    CHECK(test_padding_intact(bitmap));
    arena_destroy(arena);
}

TEST(test_rect_opaque)
{
    // Retângulo inteiro: exatamente [2, 7) × [3, 9), sem antisserrilhado nem vazamento.
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 12, 11, 12);
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    r_rect(frame, (Rect) {2, 3, 7, 9}, color_hex(0xC81E3A));
    CHECK_EQ_INT(r_end(frame).command_count, 1);
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = 0; x < bitmap.width; x++) {
            bool inside = x >= 2 && x < 7 && y >= 3 && y < 9;
            CHECK_PIXEL(bitmap, x, y, inside ? 0x00C81E3Au : TEST_BLACK);
        }
    }
    arena_destroy(arena);
}

TEST(test_rect_fractional_edges)
{
    // Retângulo (1.5, 2.25)–(4.75, 5.5), branco sobre preto: cada pixel recebe a fração de
    // área coberta (sobreposição em x vezes em y), arredondada para 0..255.
    //   colunas: x=1 → 0.5;  x=2, 3 → 1;  x=4 → 0.75
    //   linhas:  y=2 → 0.75; y=3, 4 → 1;  y=5 → 0.5
    //   0.375 → 95.625 → 96;  0.5 → 127.5 → 128;  0.5625 → 143.4375 → 143;
    //   0.75 → 191.25 → 191;  0.25 → 63.75 → 64.
    // Branco sobre preto com opacidade α dá exatamente α em cada canal.
    static const u8 expected[8][7] = {
        {0, 0, 0, 0, 0, 0, 0},         {0, 0, 0, 0, 0, 0, 0},         {0, 96, 191, 191, 143, 0, 0},
        {0, 128, 255, 255, 191, 0, 0}, {0, 128, 255, 255, 191, 0, 0}, {0, 64, 128, 128, 96, 0, 0},
        {0, 0, 0, 0, 0, 0, 0},         {0, 0, 0, 0, 0, 0, 0},
    };
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 7, 8, 7);
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    r_rect(frame, (Rect) {1.5f, 2.25f, 4.75f, 5.5f}, color_hex(0xFFFFFF));
    r_end(frame);
    for (i32 y = 0; y < 8; y++) {
        for (i32 x = 0; x < 7; x++) {
            CHECK_PIXEL(bitmap, x, y, test_gray(expected[y][x]));
        }
    }

    // Retângulo mais fino que um pixel, dentro de uma coluna: 0.25 × 1 → 64.
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_rect(frame, (Rect) {3.25f, 1, 3.5f, 2}, color_hex(0xFFFFFF));
    r_end(frame);
    CHECK_PIXEL(bitmap, 3, 1, test_gray(64));
    CHECK_PIXEL(bitmap, 2, 1, TEST_BLACK);
    CHECK_PIXEL(bitmap, 4, 1, TEST_BLACK);
    arena_destroy(arena);
}

TEST(test_rect_translucent)
{
    // 0xC08040 com α = 128 sobre 0x204060: round((s·128 + d·127) / 255) por canal:
    //   R: (192·128 + 32·127) / 255 = 28640 / 255 = 112.31 → 112 (0x70)
    //   G: (128·128 + 64·127) / 255 = 24512 / 255 =  96.13 →  96 (0x60)
    //   B: ( 64·128 + 96·127) / 255 = 20384 / 255 =  79.94 →  80 (0x50)
    // Por cima, branco com α = 64: round((255·64 + d·191) / 255):
    //   R: 37712 / 255 = 147.89 → 0x94;  G: 34656 / 255 = 135.91 → 0x88;
    //   B: 31600 / 255 = 123.92 → 0x7C.
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 6, 4, 6);
    R_Frame *frame = r_begin(arena, bitmap, color_hex(0x204060));
    r_rect(frame, (Rect) {1, 1, 5, 3}, 0x80C08040u);
    r_rect(frame, (Rect) {3, 1, 5, 3}, 0x40FFFFFFu);
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 0, 0x00204060u);
    CHECK_PIXEL(bitmap, 1, 1, 0x00706050u);
    CHECK_PIXEL(bitmap, 2, 2, 0x00706050u);
    CHECK_PIXEL(bitmap, 3, 1, 0x0094887Cu);
    CHECK_PIXEL(bitmap, 4, 2, 0x0094887Cu);
    CHECK_PIXEL(bitmap, 5, 2, 0x00204060u);
    arena_destroy(arena);
}

// O alvo transparente (r_end_transparent): o vazio sai transparente; o opaco, opaco; o translúcido
// com a opacidade dele e a cor multiplicada por ela; dois sobrepostos, a composição dos dois. A
// janela que o sistema compõe sobre um fundo F mostra cor + F·(1 − α): o mesmo que o r_end pinta
// sobre F.
TEST(test_transparent_target)
{
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 8, 4, 8);
    Bitmap scratch = test_bitmap(arena, 8, 4, 8);
    R_Frame *frame = r_begin(arena, bitmap, color_hex(0x123456)); // o clear é ignorado
    r_rect(frame, (Rect) {1, 0, 3, 4}, 0xFFC08040u);
    r_rect(frame, (Rect) {4, 0, 6, 4}, 0x80FFFFFFu);
    r_rect(frame, (Rect) {5, 0, 7, 4}, 0x80C08040u);
    R_Stats stats = r_end_transparent(frame, scratch);
    CHECK(stats.drawn);
    CHECK_PIXEL(bitmap, 0, 0, 0x00000000u); // nada: transparente
    CHECK_PIXEL(bitmap, 1, 1, 0xFFC08040u); // opaco
    CHECK_PIXEL(bitmap, 4, 1, 0x80808080u); // branco a 50%: 128 de alfa, 128 de cor
    CHECK_PIXEL(bitmap, 7, 0, 0x00000000u);
    // Pré-multiplicado em todo pixel; e, composto sobre qualquer fundo, o mesmo do r_end.
    static const u32 backgrounds[] = {0x000000u, 0xFFFFFFu, 0x204060u, 0x7F7F7Fu};
    for (u32 k = 0; k < ARRAY_COUNT(backgrounds); k++) {
        Bitmap direct = test_bitmap(arena, 8, 4, 8);
        R_Frame *same = r_begin(arena, direct, color_hex(backgrounds[k]));
        r_rect(same, (Rect) {1, 0, 3, 4}, 0xFFC08040u);
        r_rect(same, (Rect) {4, 0, 6, 4}, 0x80FFFFFFu);
        r_rect(same, (Rect) {5, 0, 7, 4}, 0x80C08040u);
        r_end(same);
        for (i32 x = 0; x < 8; x++) {
            u32 p = test_pixel(bitmap, x, 2);
            u32 alpha = p >> 24u;
            u32 composed = 0;
            for (u32 shift = 0; shift < 24; shift += 8) {
                u32 color = (p >> shift) & 0xFFu;
                CHECK(color <= alpha);
                u32 under = (backgrounds[k] >> shift) & 0xFFu;
                u32 channel = color + (under * (255u - alpha) + 127u) / 255u;
                composed |= MIN(channel, 255u) << shift;
            }
            u32 want = test_pixel(direct, x, 2);
            for (u32 shift = 0; shift < 24; shift += 8) {
                i32 diff = (i32) ((composed >> shift) & 0xFFu) - (i32) ((want >> shift) & 0xFFu);
                CHECK(diff >= -2 && diff <= 2); // o arredondamento das duas passadas
            }
        }
    }
    arena_destroy(arena);
}

// ---- Recortes ---------------------------------------------------------------------

TEST(test_group_alpha)
{
    static const u8 mask[4] = {255, 255, 255, 255};
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 8, 4, 8);
    R_Frame *frame = r_begin(arena, bitmap, color_hex(0x204060));

    // 0,5 vira α = round(127,5) = 128: 0xC08040 opaco sai igual ao translúcido de
    // test_rect_translucent (0x706050).
    r_push_alpha(frame, 0.5f);
    r_rect(frame, (Rect) {0, 0, 1, 1}, color_hex(0xC08040));
    // Cor já translúcida (α = 128) multiplica: 128 · 128 / 255 = 64,25 → 64. Branco sobre
    // 0x204060 com α = 64: round((255 · 64 + d · 191) / 255) = 0x587088.
    r_rect(frame, (Rect) {1, 0, 2, 1}, 0x80FFFFFFu);
    // Aninhados multiplicam (64 também), e a máscara e a borda entram na conta.
    r_push_alpha(frame, 0.5f);
    r_mask(frame, 2, 0, mask, 1, 1, 1, color_hex(0xFFFFFF));
    r_box(
        frame,
        &(R_Box) {.rect = {3, 0, 4, 1}, .border_color = color_hex(0xFFFFFF), .border_width = 1.0f});
    r_pop_alpha(frame);
    r_pop_alpha(frame);
    // Depois do pop, opaco de novo.
    r_rect(frame, (Rect) {4, 0, 5, 1}, color_hex(0xC08040));

    // Transparente (0, negativo, NaN) é descartado já na gravação; acima de 1 satura.
    u32 recorded = frame->command_count;
    r_push_alpha(frame, 0.0f);
    r_rect(frame, (Rect) {0, 1, 8, 2}, color_hex(0xFFFFFF));
    r_pop_alpha(frame);
    r_push_alpha(frame, -3.0f);
    r_rect(frame, (Rect) {0, 1, 8, 2}, color_hex(0xFFFFFF));
    r_pop_alpha(frame);
    r_push_alpha(frame, NAN);
    r_mask(frame, 0, 1, mask, 4, 1, 4, color_hex(0xFFFFFF));
    r_pop_alpha(frame);
    CHECK(frame->command_count == recorded);
    r_push_alpha(frame, 7.0f);
    r_rect(frame, (Rect) {0, 2, 1, 3}, color_hex(0xC08040));
    r_pop_alpha(frame);
    // O recorte e a opacidade são pilhas independentes.
    r_push_alpha(frame, 0.5f);
    r_push_clip(frame, (Rect) {6, 0, 7, 4});
    r_rect(frame, (Rect) {5, 3, 8, 4}, color_hex(0xC08040));
    r_pop_clip(frame);
    r_pop_alpha(frame);
    r_end(frame);

    CHECK_PIXEL(bitmap, 0, 0, 0x00706050u);
    CHECK_PIXEL(bitmap, 1, 0, 0x00587088u);
    CHECK_PIXEL(bitmap, 2, 0, 0x00587088u);
    CHECK_PIXEL(bitmap, 3, 0, 0x00587088u);
    CHECK_PIXEL(bitmap, 4, 0, 0x00C08040u);
    CHECK_PIXEL(bitmap, 0, 1, 0x00204060u);
    CHECK_PIXEL(bitmap, 0, 2, 0x00C08040u);
    CHECK_PIXEL(bitmap, 5, 3, 0x00204060u);
    CHECK_PIXEL(bitmap, 6, 3, 0x00706050u);
    CHECK_PIXEL(bitmap, 7, 3, 0x00204060u);
    CHECK(test_padding_intact(bitmap));
    arena_destroy(arena);
}

TEST(test_clip)
{
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 16, 12, 16);
    const u32 a = 0x00AA0000u;
    const u32 b = 0x0000BB00u;
    const u32 c = 0x000000CCu;

    // Simples: só [2, 6) × [3, 7) recebe a cor.
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    r_push_clip(frame, (Rect) {2, 3, 6, 7});
    r_rect(frame, (Rect) {0, 0, 16, 12}, color_hex(a));
    r_pop_clip(frame);
    r_end(frame);
    for (i32 y = 0; y < 12; y++) {
        for (i32 x = 0; x < 16; x++) {
            CHECK_PIXEL(bitmap, x, y, x >= 2 && x < 6 && y >= 3 && y < 7 ? a : TEST_BLACK);
        }
    }

    // Fracionário: arredondado para fora, (1.5, 1.25)–(4.2, 4.75) vira [1, 5) × [1, 5).
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_push_clip(frame, (Rect) {1.5f, 1.25f, 4.2f, 4.75f});
    r_rect(frame, (Rect) {0, 0, 16, 12}, color_hex(a));
    r_pop_clip(frame);
    r_end(frame);
    for (i32 y = 0; y < 12; y++) {
        for (i32 x = 0; x < 16; x++) {
            CHECK_PIXEL(bitmap, x, y, x >= 1 && x < 5 && y >= 1 && y < 5 ? a : TEST_BLACK);
        }
    }

    // Aninhado: o segundo recorte vale só dentro do primeiro; cada pop restaura o anterior.
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_push_clip(frame, (Rect) {0, 0, 8, 8});
    r_push_clip(frame, (Rect) {4, 4, 12, 12});
    r_rect(frame, (Rect) {0, 0, 16, 12}, color_hex(a)); // [4, 8) × [4, 8)
    r_pop_clip(frame);
    r_rect(frame, (Rect) {0, 0, 6, 16}, color_hex(b)); // [0, 6) × [0, 8)
    r_pop_clip(frame);
    r_rect(frame, (Rect) {10, 9, 12, 11}, color_hex(c)); // sem recorte
    r_end(frame);
    for (i32 y = 0; y < 12; y++) {
        for (i32 x = 0; x < 16; x++) {
            u32 expected = TEST_BLACK;
            if (x < 6 && y < 8) {
                expected = b;
            } else if (x >= 4 && x < 8 && y >= 4 && y < 8) {
                expected = a;
            } else if (x >= 10 && x < 12 && y >= 9 && y < 11) {
                expected = c;
            }
            CHECK_PIXEL(bitmap, x, y, expected);
        }
    }

    // Recorte maior que o alvo não muda nada; recorte fora do alvo não deixa desenhar.
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_push_clip(frame, (Rect) {-100, -100, 100, 100});
    r_rect(frame, (Rect) {0, 0, 16, 12}, color_hex(a));
    r_push_clip(frame, (Rect) {20, 0, 30, 12});
    r_rect(frame, (Rect) {0, 0, 16, 12}, color_hex(b));
    r_pop_clip(frame);
    r_pop_clip(frame);
    CHECK_EQ_INT(r_end(frame).command_count, 1); // o segundo retângulo foi descartado
    CHECK_PIXEL(bitmap, 0, 0, a);
    CHECK_PIXEL(bitmap, 15, 11, a);

    // Pilha cheia: R_MAX_CLIP_DEPTH níveis empilham e desempilham sem problema.
    frame = r_begin(arena, bitmap, TEST_BLACK);
    for (i32 i = 0; i < R_MAX_CLIP_DEPTH; i++) {
        r_push_clip(frame, (Rect) {0, 0, (f32) (16 - i % 3), 12});
    }
    r_rect(frame, (Rect) {0, 0, 16, 12}, color_hex(a));
    for (i32 i = 0; i < R_MAX_CLIP_DEPTH; i++) {
        r_pop_clip(frame);
    }
    r_end(frame);
    CHECK_PIXEL(bitmap, 13, 0, a);
    CHECK_PIXEL(bitmap, 14, 0, TEST_BLACK);
    arena_destroy(arena);
}

TEST(test_clip_does_not_change_pixels)
{
    // Uma caixa desenhada em quatro pedaços (um recorte por quadrante) tem de dar os mesmos
    // pixels que desenhada inteira: o valor de cada pixel não depende do recorte.
    Arena *arena = arena_create(0);
    Bitmap whole = test_bitmap(arena, 30, 24, 30);
    Bitmap pieces = test_bitmap(arena, 30, 24, 30);
    R_Box box = {
        .rect = {2.3f, 1.7f, 27.6f, 21.9f},
        .fill = 0xE0336699u,
        .border_color = 0xB0F0C020u,
        .border_width = 2.5f,
        .radius = {7.5f, 3, 9.2f, 0.6f},
    };
    R_Frame *frame = r_begin(arena, whole, color_hex(0x202020));
    r_box(frame, &box);
    r_end(frame);
    frame = r_begin(arena, pieces, color_hex(0x202020));
    const Rect quadrants[4] = {{0, 0, 13, 9}, {13, 0, 30, 9}, {0, 9, 13, 24}, {13, 9, 30, 24}};
    for (u32 i = 0; i < ARRAY_COUNT(quadrants); i++) {
        r_push_clip(frame, quadrants[i]);
        r_box(frame, &box);
        r_pop_clip(frame);
    }
    r_end(frame);
    CHECK_SAME(pieces, whole);
    arena_destroy(arena);
}

// ---- Caixas arredondadas e bordas ---------------------------------------------------------

// Confere a simetria de um alvo quadrado: espelhamentos horizontal, vertical e diagonal.
static void test_check_square_symmetry(Bitmap bitmap, int line)
{
    test_check_count++;
    i32 n = bitmap.width;
    i32 differences = 0;
    for (i32 y = 0; y < n; y++) {
        for (i32 x = 0; x < n; x++) {
            u32 p = test_pixel(bitmap, x, y);
            if (p != test_pixel(bitmap, n - 1 - x, y) || p != test_pixel(bitmap, x, n - 1 - y) ||
                p != test_pixel(bitmap, y, x)) {
                if (differences++ == 0) {
                    fprintf(stderr, "%s:%d: assimetria no pixel (%d, %d)\n", __FILE__, line, x, y);
                }
            }
        }
    }
    if (differences > 0) {
        test_failure_count++;
    }
}

TEST(test_rounded_box_symmetry)
{
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 24, 24, 24);
    const u32 background = 0x00101820u;

    // Caixa centrada com raios iguais, borda translúcida: os quatro cantos são idênticos.
    R_Frame *frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {
                     .rect = {2, 2, 22, 22},
                     .fill = color_hex(0x3060C0),
                     .border_color = 0xA0F0E0D0u,
                     .border_width = 2,
                     .radius = {7, 7, 7, 7},
                 });
    r_end(frame);
    test_check_square_symmetry(bitmap, __LINE__);
    // Centro do pixel (2, 2) a 6.5·√2 ≈ 9.19 do centro do arco (9, 9): fora do raio 7 por mais
    // de meio pixel, cobertura zero, pixel intocado.
    CHECK_PIXEL(bitmap, 2, 2, background);
    CHECK_PIXEL(bitmap, 21, 21, background);
    CHECK_PIXEL(bitmap, 12, 12, 0x003060C0u); // interior: só o preenchimento
    // (3, 3): centro a 5.5·√2 ≈ 7.78 do centro do arco, d ≈ 0.78 ≥ 0.5: também vazio;
    // (4, 3): d = √(4.5² + 5.5²) − 7 ≈ 0.106, cobertura ≈ 0.394: parcial.
    CHECK_PIXEL(bitmap, 3, 3, background);
    CHECK(test_pixel(bitmap, 4, 3) != background);

    // Posição fracionária e espessuras com frações exatas em binário: mesma simetria.
    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {
                     .rect = {2.25f, 2.25f, 21.75f, 21.75f},
                     .fill = 0xC0408020u,
                     .border_color = 0x80FFFFFFu,
                     .border_width = 1.5f,
                     .radius = {6.5f, 6.5f, 6.5f, 6.5f},
                 });
    r_end(frame);
    test_check_square_symmetry(bitmap, __LINE__);
    arena_destroy(arena);
}

TEST(test_rounded_box_thin)
{
    // Caixa arredondada mais fina que um pixel: (2.375, 2.375)–(8, 2.875), raio 0.25.
    // Pixel (2, 2): centro a 0.125 das bordas esquerda e superior, dentro do quadrado do
    // canto. Pela distância ao arco, d = 0.125·√2 − 0.25 ≈ −0.073 daria cobertura ≈ 0.573;
    // mas a área do pixel dentro do retângulo é só 0.625 × 0.5 = 0.3125 → 79.69 → 80.
    // Pixel (5, 2): reta, 1 × 0.5 → 128.
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 10, 5, 10);
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    r_box(frame, &(R_Box) {
                     .rect = {2.375f, 2.375f, 8, 2.875f},
                     .fill = color_hex(0xFFFFFF),
                     .radius = {0.25f, 0.25f, 0.25f, 0.25f},
                 });
    r_end(frame);
    CHECK_PIXEL(bitmap, 2, 2, test_gray(80));
    CHECK_PIXEL(bitmap, 5, 2, test_gray(128));
    CHECK_PIXEL(bitmap, 5, 1, TEST_BLACK);
    CHECK_PIXEL(bitmap, 5, 3, TEST_BLACK);
    arena_destroy(arena);
}

TEST(test_rounded_box_mirroring)
{
    // Uma caixa com raios diferentes e seus espelhos (horizontal, vertical, diagonal): cada
    // espelho, desenhado de verdade, tem de ser exatamente a imagem espelhada da original.
    // As coordenadas têm frações exatas em binário, então as contas espelhadas são exatas.
    enum {
        N = 20
    };
    Arena *arena = arena_create(0);
    const u32 background = 0x00203040u;
    const Color fill = 0xF0336699u;
    const Color border = 0xC0E0A030u;
    struct {
        Rect rect;
        R_Corners radius;
    } cases[4] = {
        {{1.5f, 2.25f, 17.75f, 13.5f}, {6, 2.5f, 0, 4.25f}}, // original
        {{2.25f, 2.25f, 18.5f, 13.5f}, {2.5f, 6, 4.25f, 0}}, // x → N − x
        {{1.5f, 6.5f, 17.75f, 17.75f}, {4.25f, 0, 2.5f, 6}}, // y → N − y
        {{2.25f, 1.5f, 13.5f, 17.75f}, {6, 4.25f, 0, 2.5f}}, // (x, y) → (y, x)
    };
    Bitmap images[4];
    for (u32 i = 0; i < 4; i++) {
        images[i] = test_bitmap(arena, N, N, N);
        R_Frame *frame = r_begin(arena, images[i], background);
        r_box(frame, &(R_Box) {
                         .rect = cases[i].rect,
                         .fill = fill,
                         .border_color = border,
                         .border_width = 1.25f,
                         .radius = cases[i].radius,
                     });
        r_end(frame);
    }
    i32 differences = 0;
    for (i32 y = 0; y < N; y++) {
        for (i32 x = 0; x < N; x++) {
            u32 p = test_pixel(images[0], x, y);
            differences += p != test_pixel(images[1], N - 1 - x, y);
            differences += p != test_pixel(images[2], x, N - 1 - y);
            differences += p != test_pixel(images[3], y, x);
        }
    }
    CHECK_EQ_INT(differences, 0);
    // Canto inferior direito vivo (raio 0) com bordas fracionárias: área pura.
    // Pixel (17, 13): cobertura 0.75 × 0.5 = 0.375 do contorno externo; o interno (recuado
    // 1.25) não chega lá. Preenchimento: α = round(96 · 240 / 255) = 90; borda por cima com
    // α = round(96 · 192 / 255) = 72.
    u32 expected = test_blend_reference(background, fill & 0x00FFFFFFu, 90);
    expected = test_blend_reference(expected, border & 0x00FFFFFFu, 72);
    CHECK_PIXEL(images[0], 17, 13, expected);
    arena_destroy(arena);
}

TEST(test_border)
{
    Arena *arena = arena_create(0);
    const u32 background = 0x00102030u;
    const u32 red = 0x00FF0000u;
    const u32 blue = 0x000000FFu;

    // Borda de 2 px em caixa inteira e sem raio: anel exato de 2 px, interior com o fundo.
    Bitmap bitmap = test_bitmap(arena, 20, 16, 20);
    R_Frame *frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {
                     .rect = {2, 2, 18, 14},
                     .fill = color_hex(blue),
                     .border_color = color_hex(red),
                     .border_width = 2,
                 });
    r_end(frame);
    for (i32 y = 0; y < 16; y++) {
        for (i32 x = 0; x < 20; x++) {
            bool inside = x >= 2 && x < 18 && y >= 2 && y < 14;
            bool ring = inside && (x < 4 || x >= 16 || y < 4 || y >= 12);
            CHECK_PIXEL(bitmap, x, y, ring ? red : (inside ? blue : background));
        }
    }

    // Arredondada (raio 7): nas partes retas a borda continua com 2 px exatos.
    Bitmap rounded = test_bitmap(arena, 24, 24, 24);
    frame = r_begin(arena, rounded, background);
    r_box(frame, &(R_Box) {
                     .rect = {2, 2, 22, 22},
                     .fill = color_hex(blue),
                     .border_color = color_hex(red),
                     .border_width = 2,
                     .radius = {7, 7, 7, 7},
                 });
    r_end(frame);
    const u32 profile[24] = {
        background, background, red,  red,  blue, blue, blue,       blue,
        blue,       blue,       blue, blue, blue, blue, blue,       blue,
        blue,       blue,       blue, blue, red,  red,  background, background,
    };
    for (i32 i = 0; i < 24; i++) {
        CHECK_PIXEL(rounded, i, 12, profile[i]); // linha do meio
        CHECK_PIXEL(rounded, 12, i, profile[i]); // coluna do meio
    }

    // Borda translúcida sobre preenchimento opaco: 0xFF0000 com α = 128 sobre 0x0000FF:
    // R = round(255·128 / 255) = 128, B = round(255·127 / 255) = 127.
    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {
                     .rect = {1, 1, 7, 7},
                     .fill = color_hex(blue),
                     .border_color = 0x80FF0000u,
                     .border_width = 1,
                 });
    r_end(frame);
    CHECK_PIXEL(bitmap, 1, 1, 0x0080007Fu);
    CHECK_PIXEL(bitmap, 6, 3, 0x0080007Fu);
    CHECK_PIXEL(bitmap, 2, 2, blue);

    // Preenchimento e borda translúcidos: a borda é misturada sobre o preenchimento (que
    // cobre a forma inteira), com as contas de test_rect_translucent.
    frame = r_begin(arena, bitmap, color_hex(0x204060));
    r_box(frame, &(R_Box) {
                     .rect = {1, 1, 7, 7},
                     .fill = 0x80C08040u,
                     .border_color = 0x40FFFFFFu,
                     .border_width = 1,
                 });
    r_end(frame);
    CHECK_PIXEL(bitmap, 3, 3, 0x00706050u);
    CHECK_PIXEL(bitmap, 1, 4, 0x0094887Cu);
    CHECK_PIXEL(bitmap, 0, 4, 0x00204060u);

    // Só borda (preenchimento transparente): o interior mostra o fundo.
    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {
                     .rect = {1, 1, 7, 7},
                     .border_color = color_hex(red),
                     .border_width = 1,
                     .radius = {2, 2, 2, 2},
                 });
    r_end(frame);
    CHECK_PIXEL(bitmap, 4, 1, red);
    CHECK_PIXEL(bitmap, 4, 4, background);

    // Borda mais grossa que meia caixa: a caixa inteira fica com a cor da borda.
    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {
                     .rect = {1, 1, 5, 4},
                     .fill = color_hex(blue),
                     .border_color = color_hex(red),
                     .border_width = 10,
                 });
    r_end(frame);
    for (i32 y = 1; y < 4; y++) {
        for (i32 x = 1; x < 5; x++) {
            CHECK_PIXEL(bitmap, x, y, red);
        }
    }

    // Borda fracionária: (0.5, 0.5)–(9.5, 9.5) com borda de 1 px fica dividida entre duas
    // colunas. Coluna 0: externo 0.5, interno 0 → anel 0.5; coluna 1: externo 1, interno
    // (que começa em 1.5) 0.5 → anel 0.5; coluna 2: só preenchimento. Branco sobre preto com
    // α = 128 (borda) dá 128; o preenchimento é transparente.
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_box(frame, &(R_Box) {
                     .rect = {0.5f, 0.5f, 9.5f, 9.5f},
                     .border_color = color_hex(0xFFFFFF),
                     .border_width = 1,
                 });
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 5, test_gray(128));
    CHECK_PIXEL(bitmap, 1, 5, test_gray(128));
    CHECK_PIXEL(bitmap, 2, 5, TEST_BLACK);
    CHECK_PIXEL(bitmap, 9, 5, test_gray(128));
    CHECK_PIXEL(bitmap, 8, 5, test_gray(128));
    arena_destroy(arena);
}

// Referência sem caminhos rápidos: todo pixel do retângulo envolvente passa pela conta por
// pixel (r_shape_coverage + r_box_run), sem trechos nem linhas repetidas. r_draw_box tem de
// dar exatamente o mesmo.
static void test_reference_box(Bitmap bitmap, const R_Box *input)
{
    R_Box box;
    if (!r_box_sanitize(input, &box)) {
        return;
    }
    R_BoxPaint paint = r_box_paint(&box);
    R_Shape outer = r_shape_make(box.rect, box.radius);
    R_Shape inner = {0};
    bool has_inner = r_box_inner_shape(&box, &inner);
    RectI area = recti_intersect(outer.pixels, (RectI) {0, 0, bitmap.width, bitmap.height});
    for (i32 py = area.y0; py < area.y1; py++) {
        R_ShapeRow outer_row = r_shape_row(&outer, py);
        bool row_has_inner = has_inner && py >= inner.pixels.y0 && py < inner.pixels.y1;
        R_ShapeRow inner_row = row_has_inner ? r_shape_row(&inner, py) : (R_ShapeRow) {0};
        for (i32 px = area.x0; px < area.x1; px++) {
            f32 outer_coverage = r_shape_coverage(&outer, &outer_row, px);
            f32 inner_coverage = row_has_inner ? r_shape_coverage(&inner, &inner_row, px) : 0.0f;
            R_Run run = r_box_run(&paint, px, px + 1, outer_coverage, inner_coverage);
            r_box_span(&bitmap.pixels[(i64) py * bitmap.stride + px], &paint, &run);
        }
    }
}

static f32 test_random_coord(TestRandom *rng, f32 lo, f32 hi)
{
    f32 value = test_random_f32(rng, lo, hi);
    switch (test_random_u32(rng) % 3) {
    case 0:
        return floorf(value); // inteira
    case 1:
        return floorf(value * 4.0f) / 4.0f; // quartos de pixel
    default:
        return value;
    }
}

static Color test_random_color(TestRandom *rng)
{
    u32 rgb = test_random_u32(rng) & 0x00FFFFFFu;
    switch (test_random_u32(rng) % 4) {
    case 0:
        return rgb; // transparente
    case 1:
    case 2:
        return 0xFF000000u | rgb;
    default:
        return (test_random_u32(rng) & 0xFF000000u) | rgb;
    }
}

TEST(test_box_fast_paths_match_reference)
{
    // Caixas aleatórias (fracionárias, raios e bordas de todo tamanho, parcialmente fora do
    // alvo) desenhadas por r_box e pela referência pixel a pixel: resultado idêntico.
    enum {
        W = 40,
        H = 32
    };
    Arena *arena = arena_create(0);
    Bitmap fast = test_bitmap(arena, W, H, W);
    Bitmap reference = test_bitmap(arena, W, H, W);
    TestRandom rng = {0x9E3779B97F4A7C15ull};
    i32 failures = 0;
    for (i32 iteration = 0; iteration < 600; iteration++) {
        f32 x0 = test_random_coord(&rng, -8, W + 2);
        f32 y0 = test_random_coord(&rng, -8, H + 2);
        R_Box box = {
            .rect = {x0, y0, x0 + test_random_coord(&rng, 0, 36),
                     y0 + test_random_coord(&rng, 0, 28)},
            .fill = test_random_color(&rng),
            .border_color = test_random_color(&rng),
            .border_width = test_random_coord(&rng, -1, 9),
            .radius =
                {
                    test_random_coord(&rng, -2, 18),
                    test_random_coord(&rng, -2, 18),
                    test_random_coord(&rng, -2, 18),
                    test_random_coord(&rng, -2, 18),
                },
        };
        // Fundo não uniforme, igual nos dois alvos.
        Rect stripe = {0, (f32) (iteration % H), W, (f32) (iteration % H + 7)};
        TempArena temp = temp_begin(arena);
        R_Frame *frame = r_begin(arena, fast, color_hex(0x204060));
        r_rect(frame, stripe, 0xFFE0C0A0u);
        r_box(frame, &box);
        r_end(frame);
        frame = r_begin(arena, reference, color_hex(0x204060));
        r_rect(frame, stripe, 0xFFE0C0A0u);
        r_end(frame);
        temp_end(temp);
        test_reference_box(reference, &box);
        bool same = memcmp(fast.pixels, reference.pixels, sizeof(u32) * W * H) == 0;
        if (!same && failures++ == 0) {
            fprintf(stderr, "  caixa %d: (%g, %g)–(%g, %g) borda %g raios %g %g %g %g\n", iteration,
                    (double) box.rect.x0, (double) box.rect.y0, (double) box.rect.x1,
                    (double) box.rect.y1, (double) box.border_width, (double) box.radius.top_left,
                    (double) box.radius.top_right, (double) box.radius.bottom_right,
                    (double) box.radius.bottom_left);
            CHECK_SAME(fast, reference);
        }
    }
    CHECK_EQ_INT(failures, 0);
    arena_destroy(arena);
}

TEST(test_box_wide_arcs)
{
    // Raio enorme: perto da tangente, a faixa de antisserrilhado atravessa dezenas de pixels
    // por linha, com alfas distintos — mais trechos do que cabem na lista de uma linha, que
    // então é pintada aos pedaços. Tem de continuar idêntico à referência pixel a pixel.
    enum {
        W = 8010,
        H = 6
    };
    Arena *arena = arena_create(0);
    Bitmap fast = test_bitmap(arena, W, H, W);
    Bitmap reference = test_bitmap(arena, W, H, W);
    const R_Box boxes[] = {
        {.rect = {5, 1, 8005, 8001}, .fill = 0xFF336699u, .radius = {4000, 4000, 4000, 4000}},
        {
            .rect = {5.5f, 0.25f, 8004.5f, 7999.25f},
            .fill = 0xC0336699u,
            .border_color = 0xA0FFE0C0u,
            .border_width = 2.5f,
            .radius = {3999.5f, 3999.5f, 3999.5f, 3999.5f},
        },
    };
    for (u32 i = 0; i < ARRAY_COUNT(boxes); i++) {
        R_Frame *frame = r_begin(arena, fast, color_hex(0x204060));
        r_box(frame, &boxes[i]);
        r_end(frame);
        frame = r_begin(arena, reference, color_hex(0x204060));
        r_end(frame);
        test_reference_box(reference, &boxes[i]);
        CHECK_SAME(fast, reference);
    }
    arena_destroy(arena);
}

// ---- Máscaras ---------------------------------------------------------------------

TEST(test_mask_values)
{
    // Máscara 3 × 2 com stride 4: o quarto byte de cada linha (255) não faz parte dela.
    static const u8 mask[8] = {0, 128, 255, 255, 64, 255, 0, 255};
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 6, 4, 6);

    // Cor opaca: α = cobertura; branco sobre preto mostra a própria cobertura.
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    r_mask(frame, 1, 1, mask, 3, 2, 4, color_hex(0xFFFFFF));
    r_end(frame);
    CHECK_PIXEL(bitmap, 1, 1, TEST_BLACK); // cobertura zero
    CHECK_PIXEL(bitmap, 2, 1, test_gray(128));
    CHECK_PIXEL(bitmap, 3, 1, TEST_WHITE);
    CHECK_PIXEL(bitmap, 4, 1, TEST_BLACK); // byte fora da largura
    CHECK_PIXEL(bitmap, 1, 2, test_gray(64));
    CHECK_PIXEL(bitmap, 2, 2, TEST_WHITE);
    CHECK_PIXEL(bitmap, 3, 2, TEST_BLACK);

    // Cor translúcida (α = 128): α efetivo = round(cobertura · 128 / 255):
    //   128 → 64.25 → 64;  255 → 128;  64 → 32.13 → 32.
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_mask(frame, 1, 1, mask, 3, 2, 4, 0x80FFFFFFu);
    r_end(frame);
    CHECK_PIXEL(bitmap, 1, 1, TEST_BLACK);
    CHECK_PIXEL(bitmap, 2, 1, test_gray(64));
    CHECK_PIXEL(bitmap, 3, 1, test_gray(128));
    CHECK_PIXEL(bitmap, 1, 2, test_gray(32));
    CHECK_PIXEL(bitmap, 2, 2, test_gray(128));

    // Mistura colorida: cobertura 128 de 0xC08040 sobre 0x204060 = 0x706050 (ver
    // test_rect_translucent); cobertura 255 com cor opaca copia a cor.
    frame = r_begin(arena, bitmap, color_hex(0x204060));
    r_mask(frame, 1, 1, mask, 3, 2, 4, color_hex(0xC08040));
    r_end(frame);
    CHECK_PIXEL(bitmap, 2, 1, 0x00706050u);
    CHECK_PIXEL(bitmap, 3, 1, 0x00C08040u);
    arena_destroy(arena);
}

// As misturas do marca-texto (r_mask_blend): SCREEN só clareia e MULTIPLY só escurece, canal a
// canal, e a cobertura mistura o resultado com o fundo como a OVER.
TEST(test_mask_blend_modes)
{
    static const u8 mask[3] = {255, 128, 0};
    R_Mask line = {.coverage = mask, .width = 3, .height = 1, .stride = 3, .id = 7};
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 4, 2, 4);
    // Tela: 0x204060 com 0xC08040: 255 − (255 − d)(255 − s)/255 por canal = 0xC8A088.
    R_Frame *frame = r_begin(arena, bitmap, color_hex(0x204060));
    r_mask_blend(frame, 0, 0, line, color_hex(0xC08040), R_BLEND_SCREEN);
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 0, 0x00C8A088u);
    CHECK_PIXEL(bitmap, 1, 0, 0x00747074u); // cobertura 128: 0xC8A088 misturado como em r_blend
    CHECK_PIXEL(bitmap, 2, 0, 0x00204060u); // cobertura zero
    // O branco debaixo continua branco na tela; o preto continua preto na multiplicação.
    frame = r_begin(arena, bitmap, TEST_WHITE);
    r_mask_blend(frame, 0, 0, line, color_hex(0xC08040), R_BLEND_SCREEN);
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 0, TEST_WHITE);
    frame = r_begin(arena, bitmap, TEST_BLACK);
    r_mask_blend(frame, 0, 0, line, color_hex(0xC08040), R_BLEND_MULTIPLY);
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 0, TEST_BLACK);
    // Multiplicação: 0xFFFFFF vira a própria cor; 0x204060 com 0xC08040: d·s/255 = 0x182018.
    frame = r_begin(arena, bitmap, TEST_WHITE);
    r_mask_blend(frame, 0, 0, line, color_hex(0xC08040), R_BLEND_MULTIPLY);
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 0, 0x00C08040u);
    frame = r_begin(arena, bitmap, color_hex(0x204060));
    r_mask_blend(frame, 0, 0, line, color_hex(0xC08040), R_BLEND_MULTIPLY);
    r_end(frame);
    CHECK_PIXEL(bitmap, 0, 0, 0x00182018u);
    arena_destroy(arena);
}

TEST(test_mask_clipping)
{
    // Máscara 4 × 3 com valores distintos, recortada nas quatro bordas do alvo.
    enum {
        MW = 4,
        MH = 3,
        W = 5,
        H = 4
    };
    u8 mask[MH][MW];
    for (i32 j = 0; j < MH; j++) {
        for (i32 i = 0; i < MW; i++) {
            mask[j][i] = (u8) (10 + 20 * j + 5 * i);
        }
    }
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, W, H, W + 3);
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    r_mask(frame, -2, -1, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF)); // [0, 2) × [0, 2)
    r_mask(frame, 3, 2, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF));   // [3, 5) × [2, 4)
    // Fora do alvo, inclusive onde x + width passaria de INT32_MAX: descartadas.
    r_mask(frame, -4, 0, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF));
    r_mask(frame, 0, H, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF));
    r_mask(frame, INT32_MAX - 1, 0, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF));
    r_mask(frame, INT32_MIN, INT32_MIN, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF));
    r_mask(frame, 0, INT32_MAX, &mask[0][0], MW, MH, MW, color_hex(0xFFFFFF));
    // Uma imagem no mesmo lugar (a conta de x + width era em i32: a rodada 22 do Codex).
    u32 pixel = 0xFFFFFFFFu;
    Bitmap dot = {.pixels = &pixel, .width = 1, .height = 1, .stride = 1};
    r_image(frame, INT32_MAX, 0, dot, (R_Corners) {0}, true);
    r_image(frame, 0, INT32_MAX, dot, (R_Corners) {0}, true);
    // Vazias ou transparentes: descartadas.
    r_mask(frame, 0, 0, &mask[0][0], 0, MH, MW, color_hex(0xFFFFFF));
    r_mask(frame, 0, 0, nullptr, 0, 0, 0, color_hex(0xFFFFFF));
    r_mask(frame, 0, 0, &mask[0][0], MW, MH, MW, 0x00FFFFFFu);
    CHECK_EQ_INT(r_end(frame).command_count, 2);
    for (i32 y = 0; y < H; y++) {
        for (i32 x = 0; x < W; x++) {
            u32 expected = TEST_BLACK;
            if (x < 2 && y < 2) {
                expected = test_gray(mask[y + 1][x + 2]);
            } else if (x >= 3 && y >= 2) {
                expected = test_gray(mask[y - 2][x - 3]);
            }
            CHECK_PIXEL(bitmap, x, y, expected);
        }
    }
    CHECK(test_padding_intact(bitmap));
    arena_destroy(arena);
}

// ---- Robustez ----------------------------------------------------------------------

TEST(test_stride_untouched)
{
    // stride > width: nada escreve entre width e stride, nem desenhos que passam da borda.
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 10, 6, 13);
    static const u8 mask[2][6] = {{255, 255, 255, 128, 255, 255}, {64, 255, 255, 255, 0, 255}};
    R_Frame *frame = r_begin(arena, bitmap, color_hex(0x112233));
    r_rect(frame, (Rect) {-5, -5, 100, 100}, 0x80FFFFFFu);
    r_rect(frame, (Rect) {9.5f, 0, 10.5f, 6}, color_hex(0xFF0000));
    r_box(frame, &(R_Box) {
                     .rect = {6.3f, 0.5f, 30, 5.5f},
                     .fill = 0xC000FF00u,
                     .border_color = color_hex(0x0000FF),
                     .border_width = 1.5f,
                     .radius = {3, 3, 3, 3},
                 });
    r_mask(frame, 7, 2, &mask[0][0], 6, 2, 6, color_hex(0xFFFFFF));
    r_mask(frame, 8, 4, &mask[0][0], 6, 2, 6, 0x80FF00FFu);
    r_end(frame);
    CHECK(test_padding_intact(bitmap));
    CHECK(test_pixel(bitmap, 9, 2) == TEST_WHITE); // a máscara chegou até a última coluna
    arena_destroy(arena);
}

TEST(test_absurd_inputs)
{
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, 8, 6, 10);
    const u32 background = 0x00101010u;
    const f32 nan = NAN;
    const f32 inf = INFINITY;

    // Ignorados: NaN, invertidos, vazios (também depois de saturar), transparentes.
    R_Frame *frame = r_begin(arena, bitmap, background);
    const Rect ignored[] = {
        {nan, 0, 4, 4},    {0, nan, 4, 4},
        {0, 0, nan, 4},    {0, 0, 4, nan},
        {5, 5, 2, 2},      {3, 1, 3, 5},
        {inf, 0, inf, 4},  {-inf, 0, -inf, 4},
        {0, inf, 4, -inf}, {-1e30f, -1e30f, -1e30f, 1e30f},
    };
    for (u32 i = 0; i < ARRAY_COUNT(ignored); i++) {
        r_rect(frame, ignored[i], color_hex(0xFF0000));
        r_box(frame, &(R_Box) {.rect = ignored[i],
                               .border_color = color_hex(0xFF0000),
                               .border_width = 1,
                               .radius = {2, 2, 2, 2}});
    }
    r_rect(frame, (Rect) {0, 0, 4, 4}, 0x00FF0000u); // alfa zero
    r_box(frame, &(R_Box) {.rect = {0, 0, 4, 4},
                           .border_color = color_hex(0xFF0000),
                           .border_width = nan}); // sem preenchimento e borda NaN
    r_box(frame,
          &(R_Box) {.rect = {0, 0, 4, 4}, .border_color = color_hex(0xFF0000), .border_width = -3});
    CHECK_EQ_INT(r_end(frame).command_count, 0);
    for (i32 y = 0; y < 6; y++) {
        for (i32 x = 0; x < 8; x++) {
            CHECK_PIXEL(bitmap, x, y, background);
        }
    }

    // Recortados: infinitos e enormes cobrem o alvo (ou a faixa pedida).
    frame = r_begin(arena, bitmap, background);
    r_rect(frame, (Rect) {-inf, -inf, inf, inf}, color_hex(0xAA0000));
    r_rect(frame, (Rect) {-1e30f, 2, 1e30f, 3}, color_hex(0x00BB00));
    r_rect(frame, (Rect) {-FLT_MAX, 4, FLT_MAX, FLT_MAX}, color_hex(0x0000CC));
    r_end(frame);
    for (i32 x = 0; x < 8; x++) {
        CHECK_PIXEL(bitmap, x, 0, 0x00AA0000u);
        CHECK_PIXEL(bitmap, x, 2, 0x0000BB00u);
        CHECK_PIXEL(bitmap, x, 5, 0x000000CCu);
    }

    // Raios NaN e negativos viram 0 (a caixa fica igual a r_rect); raio infinito fica na
    // metade do menor lado; borda infinita ocupa a caixa inteira.
    Bitmap expected = test_bitmap(arena, 8, 6, 10);
    frame = r_begin(arena, expected, background);
    r_rect(frame, (Rect) {1, 1, 7, 5}, color_hex(0x445566));
    r_end(frame);
    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {.rect = {1, 1, 7, 5},
                           .fill = color_hex(0x445566),
                           .radius = {nan, -4, -inf, nan}});
    r_end(frame);
    CHECK_SAME(bitmap, expected);

    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {.rect = {1, 1, 7, 5},
                           .fill = color_hex(0x445566),
                           .border_color = color_hex(0x778899),
                           .border_width = inf});
    r_end(frame);
    frame = r_begin(arena, expected, background);
    r_rect(frame, (Rect) {1, 1, 7, 5}, color_hex(0x778899));
    r_end(frame);
    CHECK_SAME(bitmap, expected);

    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {.rect = {1, 1, 7, 5},
                           .fill = color_hex(0x445566),
                           .radius = {inf, FLT_MAX, 1e30f, inf}});
    r_end(frame);
    frame = r_begin(arena, expected, background);
    r_box(frame,
          &(R_Box) {.rect = {1, 1, 7, 5}, .fill = color_hex(0x445566), .radius = {2, 2, 2, 2}});
    r_end(frame);
    CHECK_SAME(bitmap, expected);

    // Caixas gigantescas (saturadas em ±2^24) com raios e bordas enormes cobrem o alvo
    // inteiro. A primeira tem borda maior que meia caixa (o anel é a forma toda); na segunda
    // o anel de 3 px fica longe do alvo. Uma caixa minúscula, de cobertura zero, não pinta.
    frame = r_begin(arena, bitmap, background);
    r_box(frame, &(R_Box) {.rect = {-1e30f, -1e30f, 1e30f, 1e30f},
                           .fill = 0x40FFFFFFu,
                           .border_color = 0x40000000u,
                           .border_width = 1e30f,
                           .radius = {FLT_MAX, inf, 1e20f, FLT_MAX}});
    r_box(frame, &(R_Box) {.rect = {-FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX},
                           .fill = 0x40FFFFFFu,
                           .border_color = 0x40000000u,
                           .border_width = 3,
                           .radius = {FLT_MAX, inf, 1e20f, FLT_MAX}});
    r_box(frame,
          &(R_Box) {.rect = {3.0f, 2.0f, 3.0f + 1e-6f, 2.0f + 1e-6f}, .fill = color_hex(0xFFFFFF)});
    r_end(frame);
    u32 layered = test_blend_reference(background, TEST_WHITE, 64);
    layered = test_blend_reference(layered, TEST_BLACK, 64);
    layered = test_blend_reference(layered, TEST_WHITE, 64);
    for (i32 y = 0; y < 6; y++) {
        for (i32 x = 0; x < 8; x++) {
            CHECK_PIXEL(bitmap, x, y, layered);
        }
    }

    // Recortes absurdos: NaN e invertido esvaziam a área; infinito não restringe nada.
    frame = r_begin(arena, bitmap, background);
    r_push_clip(frame, (Rect) {nan, 0, 8, 6});
    r_rect(frame, (Rect) {0, 0, 8, 6}, color_hex(0xFF0000));
    r_mask(frame, 0, 0, (const u8[1]) {255}, 1, 1, 1, color_hex(0xFF0000));
    r_pop_clip(frame);
    r_push_clip(frame, (Rect) {6, 5, 2, 1});
    r_rect(frame, (Rect) {0, 0, 8, 6}, color_hex(0xFF0000));
    r_pop_clip(frame);
    r_push_clip(frame, (Rect) {-inf, -inf, inf, inf});
    r_rect(frame, (Rect) {0, 0, 1, 1}, color_hex(0x00FF00));
    r_pop_clip(frame);
    CHECK_EQ_INT(r_end(frame).command_count, 1);
    CHECK_PIXEL(bitmap, 0, 0, 0x0000FF00u);
    CHECK_PIXEL(bitmap, 4, 3, background);
    CHECK(test_padding_intact(bitmap));

    // Alvos de tamanho zero (sem pixels): tudo funciona e nada é gravado.
    const Bitmap empty_targets[] = {
        {.pixels = nullptr, .width = 0, .height = 0, .stride = 0},
        {.pixels = nullptr, .width = 0, .height = 5, .stride = 0},
        {.pixels = nullptr, .width = 5, .height = 0, .stride = 5},
    };
    for (u32 i = 0; i < ARRAY_COUNT(empty_targets); i++) {
        frame = r_begin(arena, empty_targets[i], background);
        r_push_clip(frame, (Rect) {0, 0, 10, 10});
        r_rect(frame, (Rect) {-inf, -inf, inf, inf}, color_hex(0xFF0000));
        r_mask(frame, 0, 0, (const u8[1]) {255}, 1, 1, 1, color_hex(0xFF0000));
        r_pop_clip(frame);
        CHECK_EQ_INT(r_end(frame).command_count, 0);
    }
    arena_destroy(arena);
}

TEST(test_many_commands)
{
    // Mais comandos que um bloco comporta: todos gravados e executados em ordem.
    enum {
        W = 40,
        H = 25
    };
    Arena *arena = arena_create(0);
    Bitmap bitmap = test_bitmap(arena, W, H, W);
    R_Frame *frame = r_begin(arena, bitmap, TEST_BLACK);
    for (i32 i = 0; i < W * H; i++) {
        i32 x = i % W;
        i32 y = i / W;
        r_rect(frame, rect_xywh((f32) x, (f32) y, 1, 1), color_hex((u32) i * 0x010307u));
    }
    // Um último retângulo cobre a primeira linha: a ordem dos comandos vale.
    r_rect(frame, (Rect) {0, 0, W, 1}, color_hex(0xABCDEF));
    CHECK_EQ_INT(r_end(frame).command_count, W * H + 1);
    i32 wrong = 0;
    for (i32 i = W; i < W * H; i++) {
        wrong += test_pixel(bitmap, i % W, i / W) != (((u32) i * 0x010307u) & 0x00FFFFFFu);
    }
    CHECK_EQ_INT(wrong, 0);
    CHECK_PIXEL(bitmap, 7, 0, 0x00ABCDEFu);
    arena_destroy(arena);
}

// ---- Imagens --------------------------------------------------------------------------

// Imagem width × height com `pixel(x, y)` em cada posição (0xAARRGGBB).
static Bitmap test_image(Arena *arena, i32 width, i32 height, u32 (*pixel)(i32 x, i32 y))
{
    Bitmap image = {.pixels = PUSH_ARRAY(arena, u32, (u64) width * (u64) height),
                    .width = width,
                    .height = height,
                    .stride = width};
    for (i32 y = 0; y < height; y++) {
        for (i32 x = 0; x < width; x++) {
            image.pixels[(i64) y * width + x] = pixel(x, y);
        }
    }
    return image;
}

static u32 test_image_gradient(i32 x, i32 y)
{
    return 0xFF000000u | (u32) (x * 20) << 16u | (u32) (y * 30) << 8u | 0x40u;
}

static u32 test_image_white(i32 x, i32 y)
{
    (void) x;
    (void) y;
    return 0xFFFFFFFFu;
}

static u32 test_image_half(i32 x, i32 y)
{
    (void) y;
    return x % 2 == 0 ? 0x80FF0000u : 0x0000FF00u; // vermelho a 50%, verde transparente
}

static u32 test_image_checker(i32 x, i32 y) { return (x + y) % 2 == 0 ? 0xFF000000u : 0xFFFFFFFFu; }

TEST(test_image_copy_and_clip)
{
    Arena *arena = arena_create(0);
    Bitmap target = test_bitmap(arena, 10, 8, 12);
    Bitmap image = test_image(arena, 6, 4, test_image_gradient);
    R_Frame *frame = r_begin(arena, target, TEST_BLACK);
    r_image(frame, 2, 1, image, (R_Corners) {0}, true);
    (void) r_end(frame);
    for (i32 y = 0; y < 8; y++) {
        for (i32 x = 0; x < 10; x++) {
            bool inside = x >= 2 && x < 8 && y >= 1 && y < 5;
            u32 expected = inside ? test_image_gradient(x - 2, y - 1) & 0xFFFFFFu : TEST_BLACK;
            CHECK_PIXEL(target, x, y, expected);
        }
    }
    CHECK(test_padding_intact(target));
    // Fora do alvo e recortada: só a parte dentro do recorte e do alvo aparece.
    frame = r_begin(arena, target, TEST_BLACK);
    r_push_clip(frame, (Rect) {0, 0, 3, 8});
    r_image(frame, -2, -1, image, (R_Corners) {0}, false);
    r_pop_clip(frame);
    (void) r_end(frame);
    CHECK_PIXEL(target, 0, 0, test_image_gradient(2, 1) & 0xFFFFFFu);
    CHECK_PIXEL(target, 2, 2, test_image_gradient(4, 3) & 0xFFFFFFu);
    CHECK_PIXEL(target, 3, 0, TEST_BLACK);
    CHECK_PIXEL(target, 0, 3, TEST_BLACK);
    CHECK(test_padding_intact(target));
    arena_destroy(arena);
}

TEST(test_image_alpha)
{
    Arena *arena = arena_create(0);
    Bitmap target = test_bitmap(arena, 4, 1, 4);
    Bitmap image = test_image(arena, 4, 1, test_image_half);
    R_Frame *frame = r_begin(arena, target, TEST_WHITE);
    r_image(frame, 0, 0, image, (R_Corners) {0}, false);
    (void) r_end(frame);
    CHECK_PIXEL(target, 0, 0, test_blend_reference(TEST_WHITE, 0xFF0000u, 0x80));
    CHECK_PIXEL(target, 1, 0, TEST_WHITE);
    // A opacidade de grupo multiplica o alfa de cada pixel.
    frame = r_begin(arena, target, TEST_WHITE);
    r_push_alpha(frame, 0.5f);
    r_image(frame, 0, 0, image, (R_Corners) {0}, false);
    r_pop_alpha(frame);
    (void) r_end(frame);
    CHECK_PIXEL(target, 2, 0, test_blend_reference(TEST_WHITE, 0xFF0000u, r_mul255(0x80, 128)));
    // Transparente por inteiro: nada é gravado.
    frame = r_begin(arena, target, TEST_WHITE);
    r_push_alpha(frame, 0.0f);
    r_image(frame, 0, 0, image, (R_Corners) {0}, true);
    r_pop_alpha(frame);
    CHECK(r_end(frame).command_count == 0);
    arena_destroy(arena);
}

// Uma imagem de uma cor só com cantos arredondados dá exatamente os pixels da caixa da mesma
// cor e raio (a mesma conta de cobertura), nos caminhos opaco e com alfa, com opacidade de grupo.
TEST(test_image_rounded_matches_box)
{
    Arena *arena = arena_create(0);
    Bitmap image = test_image(arena, 23, 17, test_image_white);
    f32 radii[] = {0.0f, 3.0f, 6.5f, 8.5f};
    f32 alphas[] = {1.0f, 0.6f};
    for (u32 r = 0; r < ARRAY_COUNT(radii); r++) {
        for (u32 a = 0; a < ARRAY_COUNT(alphas); a++) {
            for (u32 opaque = 0; opaque < 2; opaque++) {
                Bitmap drawn = test_bitmap(arena, 30, 24, 30);
                Bitmap boxed = test_bitmap(arena, 30, 24, 30);
                R_Corners radius = {radii[r], radii[r] * 0.5f, radii[r], 0.0f};
                R_Frame *frame = r_begin(arena, drawn, color_hex(0x203040));
                r_push_alpha(frame, alphas[a]);
                r_image(frame, 3, 4, image, radius, opaque == 1);
                r_pop_alpha(frame);
                (void) r_end(frame);
                frame = r_begin(arena, boxed, color_hex(0x203040));
                r_push_alpha(frame, alphas[a]);
                r_box(frame,
                      &(R_Box) {.rect = {3, 4, 26, 21}, .fill = 0xFFFFFFFFu, .radius = radius});
                r_pop_alpha(frame);
                (void) r_end(frame);
                test_check_same(drawn, boxed, __LINE__);
            }
        }
    }
    arena_destroy(arena);
}

// A imagem com tinta (o vidro) dá os mesmos pixels que a imagem seguida da caixa com o retângulo,
// os cantos e a cor da tinta: opaca ou não, com opacidade de grupo, recortada, com tintas
// translúcidas e opaca, sobre um fundo que aparece nos cantos.
TEST(test_image_tint_matches_image_then_box)
{
    Arena *arena = arena_create(0);
    Bitmap images[2] = {test_image(arena, 23, 17, test_image_gradient),
                        test_image(arena, 23, 17, test_image_half)};
    f32 radii[] = {0.0f, 3.0f, 8.5f};
    f32 alphas[] = {1.0f, 0.6f};
    Color tints[] = {color_rgba(255, 255, 255, 140), color_rgba(10, 200, 90, 4),
                     color_rgba(40, 40, 40, 255)};
    Rect clips[] = {{0, 0, 30, 24}, {5, 6, 18, 24}};
    for (u32 n = 0; n < 2; n++) {
        for (u32 r = 0; r < ARRAY_COUNT(radii); r++) {
            for (u32 a = 0; a < ARRAY_COUNT(alphas); a++) {
                for (u32 t = 0; t < ARRAY_COUNT(tints); t++) {
                    for (u32 c = 0; c < ARRAY_COUNT(clips); c++) {
                        bool opaque = n == 0;
                        R_Corners radius = {radii[r], radii[r] * 0.5f, radii[r], 0.0f};
                        Bitmap tinted = test_bitmap(arena, 30, 24, 32);
                        Bitmap stacked = test_bitmap(arena, 30, 24, 32);
                        R_Frame *frame = r_begin(arena, tinted, color_hex(0x203040));
                        r_push_clip(frame, clips[c]);
                        r_push_alpha(frame, alphas[a]);
                        r_image_tint(frame, 3, 4, images[n], radius, opaque, tints[t]);
                        r_pop_alpha(frame);
                        r_pop_clip(frame);
                        (void) r_end(frame);
                        frame = r_begin(arena, stacked, color_hex(0x203040));
                        r_push_clip(frame, clips[c]);
                        r_push_alpha(frame, alphas[a]);
                        r_image(frame, 3, 4, images[n], radius, opaque);
                        r_box(
                            frame,
                            &(R_Box) {.rect = {3, 4, 26, 21}, .fill = tints[t], .radius = radius});
                        r_pop_alpha(frame);
                        r_pop_clip(frame);
                        (void) r_end(frame);
                        test_check_same(tinted, stacked, __LINE__);
                        CHECK(test_padding_intact(tinted));
                    }
                }
            }
        }
    }
    // Tinta transparente é a imagem sozinha.
    Bitmap plain = test_bitmap(arena, 30, 24, 30);
    Bitmap clear = test_bitmap(arena, 30, 24, 30);
    R_Frame *frame = r_begin(arena, plain, color_hex(0x203040));
    r_image(frame, 3, 4, images[0], (R_Corners) {4, 4, 4, 4}, true);
    (void) r_end(frame);
    frame = r_begin(arena, clear, color_hex(0x203040));
    r_image_tint(frame, 3, 4, images[0], (R_Corners) {4, 4, 4, 4}, true, color_rgba(9, 9, 9, 0));
    (void) r_end(frame);
    CHECK_SAME(clear, plain);
    arena_destroy(arena);
}

// O fundo não é pintado quando o primeiro comando cobre o alvo com pixels opacos: o resultado é o
// mesmo (nada do que o alvo tinha antes aparece). Nos casos em que a cobertura não vale (cantos,
// opacidade de grupo, imagem menor, recorte), o fundo continua sendo pintado.
TEST(test_cover_skips_clear)
{
    Arena *arena = arena_create(0);
    Bitmap cover = test_image(arena, 12, 9, test_image_gradient);
    Bitmap target = test_bitmap(arena, 12, 9, 14); // TEST_SENTINEL em tudo
    R_Frame *frame = r_begin(arena, target, color_hex(0x102030));
    r_image(frame, 0, 0, cover, (R_Corners) {0}, true);
    r_box(frame, &(R_Box) {.rect = {2, 2, 7, 6}, .fill = color_rgba(255, 255, 255, 90)});
    (void) r_end(frame);
    for (i32 y = 0; y < 9; y++) {
        for (i32 x = 0; x < 12; x++) {
            bool inside = x >= 2 && x < 7 && y >= 2 && y < 6;
            u32 base = test_image_gradient(x, y) & 0x00FFFFFFu;
            u32 want = inside ? test_blend_reference(base, 0xFFFFFFu, 90) : base;
            CHECK_PIXEL(target, x, y, want);
        }
    }
    CHECK(test_padding_intact(target));
    // Cobertura que não vale: o fundo aparece onde a imagem não pinta, e nada do rabisco fica.
    for (u32 k = 0; k < 4; k++) {
        Bitmap scribbled = test_bitmap(arena, 12, 9, 12); // TEST_SENTINEL em tudo
        frame = r_begin(arena, scribbled, color_hex(0x102030));
        if (k == 0) {
            r_image(frame, 0, 0, cover, (R_Corners) {3, 0, 0, 0}, true);
        } else if (k == 1) {
            r_push_alpha(frame, 0.9f);
            r_image(frame, 0, 0, cover, (R_Corners) {0}, true);
            r_pop_alpha(frame);
        } else if (k == 2) {
            r_image(frame, 1, 0, cover, (R_Corners) {0}, true);
        } else {
            r_push_clip(frame, (Rect) {0, 0, 11, 9});
            r_image(frame, 0, 0, cover, (R_Corners) {0}, true);
            r_pop_clip(frame);
        }
        (void) r_end(frame);
        for (i32 y = 0; y < 9; y++) {
            for (i32 x = 0; x < 12; x++) {
                CHECK(test_pixel(scribbled, x, y) != TEST_SENTINEL);
            }
        }
    }
    arena_destroy(arena);
}

// A ampliação bilinear exata (centros alinhados, vizinhos presos às bordas), em f64, de um canal.
static f64 test_enlarge_reference(Bitmap source, i32 dest_w, i32 dest_h, i32 x, i32 y, u32 shift)
{
    f64 tx = ((f64) x + 0.5) * source.width / dest_w - 0.5;
    f64 ty = ((f64) y + 0.5) * source.height / dest_h - 0.5;
    i64 x0 = (i64) floor(tx);
    i64 y0 = (i64) floor(ty);
    f64 fx = tx - (f64) x0;
    f64 fy = ty - (f64) y0;
    f64 sum = 0.0;
    for (i64 j = 0; j < 2; j++) {
        for (i64 i = 0; i < 2; i++) {
            i64 sx = CLAMP(x0 + i, 0, (i64) source.width - 1);
            i64 sy = CLAMP(y0 + j, 0, (i64) source.height - 1);
            u32 p = source.pixels[sy * source.stride + sx];
            f64 w = (i == 0 ? 1.0 - fx : fx) * (j == 0 ? 1.0 - fy : fy);
            sum += w * (f64) ((p >> shift) & 0xFFu);
        }
    }
    return sum;
}

TEST(test_image_enlarge)
{
    Arena *arena = arena_create(0);
    TestRandom rng = {0x5EED1234ull};
    // Origem e destino: 2× e 8× exatos (o fundo), proporções quaisquer e o mesmo tamanho.
    const i32 cases[][4] = {{5, 4, 10, 8}, {3, 2, 24, 16}, {7, 5, 23, 11},  {6, 6, 6, 6},
                            {1, 1, 9, 3},  {4, 9, 4, 20},  {33, 7, 64, 50}, {2, 3, 5, 5}};
    for (u32 c = 0; c < ARRAY_COUNT(cases); c++) {
        i32 sw = cases[c][0];
        i32 sh = cases[c][1];
        i32 dw = cases[c][2];
        i32 dh = cases[c][3];
        Bitmap source = test_bitmap(arena, sw, sh, sw + 3);
        for (i32 y = 0; y < sh; y++) {
            for (i32 x = 0; x < sw; x++) {
                source.pixels[(i64) y * source.stride + x] =
                    0xFF000000u | (test_random_u32(&rng) & 0x00FFFFFFu);
            }
        }
        Bitmap dest = test_bitmap(arena, dw, dh, dw + 2);
        r_image_enlarge(dest, source, nullptr);
        CHECK(test_padding_intact(dest));
        i32 worst = 0;
        for (i32 y = 0; y < dh; y++) {
            for (i32 x = 0; x < dw; x++) {
                u32 got = test_pixel(dest, x, y);
                CHECK((got >> 24u) == 0xFFu); // continua opaca
                for (u32 shift = 0; shift < 24u; shift += 8u) {
                    f64 want = test_enlarge_reference(source, dw, dh, x, y, shift);
                    i32 d = (i32) ((got >> shift) & 0xFFu) - (i32) floor(want + 0.5);
                    worst = MAX(worst, d < 0 ? -d : d);
                }
            }
        }
        CHECK(worst <= 1); // pesos de 1/256 e um arredondamento no fim
        if (sw == dw && sh == dh) {
            CHECK_SAME(dest, source); // o mesmo tamanho copia
        }
    }
    // Uma cor só continua uma cor só, em qualquer proporção.
    Bitmap flat = test_bitmap(arena, 3, 3, 3);
    for (u32 i = 0; i < 9; i++) {
        flat.pixels[i] = 0xFF3A7FC1u;
    }
    Bitmap big = test_bitmap(arena, 29, 17, 29);
    r_image_enlarge(big, flat, nullptr);
    for (i32 y = 0; y < 17; y++) {
        for (i32 x = 0; x < 29; x++) {
            CHECK_PIXEL(big, x, y, 0xFF3A7FC1u);
        }
    }
    arena_destroy(arena);
}

TEST(test_image_resample)
{
    Arena *arena = arena_create(0);
    // Redução 2:1 por área de um xadrez: cada pixel novo é a média de 4 (127,5 → 128).
    Bitmap checker = test_image(arena, 8, 6, test_image_checker);
    Bitmap half = r_image_resample(arena, checker, (Rect) {0, 0, 8, 6}, 4, 3);
    for (i32 i = 0; i < 12; i++) {
        CHECK_EQ_INT(half.pixels[i], 0xFF808080u);
    }
    // Mesmo tamanho: cópia exata.
    Bitmap gradient = test_image(arena, 6, 4, test_image_gradient);
    Bitmap same = r_image_resample(arena, gradient, (Rect) {0, 0, 6, 4}, 6, 4);
    for (i32 i = 0; i < 24; i++) {
        CHECK_EQ_INT(same.pixels[i], gradient.pixels[i]);
    }
    // Recorte: o centro 16:9 de uma imagem 4:3 com tarjas pretas em cima e embaixo.
    Bitmap framed = {
        .pixels = PUSH_ARRAY(arena, u32, 48u * 36u), .width = 48, .height = 36, .stride = 48};
    for (i32 y = 0; y < 36; y++) {
        for (i32 x = 0; x < 48; x++) {
            framed.pixels[(i64) y * 48 + x] = y < 5 || y >= 31 ? 0xFF000000u : 0xFF3366CCu;
        }
    }
    Bitmap cropped = r_image_resample(arena, framed, (Rect) {0, 4.5f, 48, 31.5f}, 16, 9);
    CHECK_EQ_INT(cropped.pixels[(i64) 4 * 16 + 8], 0xFF3366CCu);
    CHECK_EQ_INT(cropped.pixels[(i64) 7 * 16 + 8], 0xFF3366CCu);
    // As pontas do recorte pegam meia linha da tarja (o trecho não é inteiro).
    CHECK((cropped.pixels[0] & 0xFFu) < 0xCCu && (cropped.pixels[(i64) 8 * 16] & 0xFFu) < 0xCCu);
    // Ampliação bilinear de 2 para 4: as pontas ficam nos valores, o meio interpolado.
    Bitmap pair = {.pixels = PUSH_ARRAY(arena, u32, 2), .width = 2, .height = 1, .stride = 2};
    pair.pixels[0] = 0xFF000000u;
    pair.pixels[1] = 0xFFC8C8C8u;
    Bitmap wide = r_image_resample(arena, pair, (Rect) {0, 0, 2, 1}, 4, 1);
    CHECK_EQ_INT(wide.pixels[0], 0xFF000000u);
    CHECK_EQ_INT(wide.pixels[1], 0xFF323232u); // 200 × 0,25
    CHECK_EQ_INT(wide.pixels[2], 0xFF969696u); // 200 × 0,75
    CHECK_EQ_INT(wide.pixels[3], 0xFFC8C8C8u);
    // Alfa pré-multiplicado no filtro: um transparente não escurece o vizinho.
    pair.pixels[0] = 0x00000000u;
    pair.pixels[1] = 0xFFFFFFFFu;
    Bitmap merged = r_image_resample(arena, pair, (Rect) {0, 0, 2, 1}, 1, 1);
    CHECK_EQ_INT(merged.pixels[0], 0x80FFFFFFu);
    arena_destroy(arena);
}

// ---- Quadro igual ---------------------------------------------------------------------

// O que a cena de teste do quadro igual leva: cada campo muda um pedaço do que é gravado.
typedef struct TestCanvasScene {
    Color clear;
    Color box;
    Rect clip;
    const u8 *mask; // 4 × 3, stride 5
    Bitmap image;   // 3 × 2
    bool skip_mask;
} TestCanvasScene;

// Grava a cena num quadro novo e termina com o canvas; devolve se pintou.
static bool test_canvas_frame(Arena *arena, Bitmap target, R_Canvas *canvas,
                              const TestCanvasScene *scene)
{
    TempArena temp = temp_begin(arena);
    R_Frame *frame = r_begin(temp.arena, target, scene->clear);
    r_push_clip(frame, scene->clip);
    r_box(frame, &(R_Box) {.rect = {1, 1, 9, 7}, .fill = scene->box, .radius = {2, 2, 2, 2}});
    if (!scene->skip_mask) {
        r_mask(frame, 2, 2, scene->mask, 4, 3, 5, color_hex(0x2040FF));
    }
    r_image(frame, 5, 4, scene->image, (R_Corners) {0}, false);
    r_pop_clip(frame);
    R_Stats stats = r_end_canvas(frame, canvas, nullptr);
    temp_end(temp);
    return stats.drawn;
}

// Pinta o alvo inteiro de TEST_SENTINEL: um quadro pulado não pode ter escrito nada.
static void test_canvas_scribble(Bitmap target)
{
    for (i32 y = 0; y < target.height; y++) {
        for (i32 x = 0; x < target.width; x++) {
            target.pixels[(i64) y * target.stride + x] = TEST_SENTINEL;
        }
    }
}

// ---- Faixas paralelas -------------------------------------------------------------------
//
// Dois executores de teste: um com threads de verdade (C11: até `threads`, que pegam as tarefas
// de um contador) e um sequencial que roda as tarefas de trás para a frente (a ordem não pode
// importar). O resultado tem de ser bit a bit o de r_end, numa thread só.

typedef struct TestPool {
    R_TaskFn *task;
    void *data;
    u32 count;
    atomic_uint next;
} TestPool;

static void test_pool_drain(TestPool *pool)
{
    for (;;) {
        u32 i = atomic_fetch_add(&pool->next, 1u);
        if (i >= pool->count) {
            return;
        }
        pool->task(pool->data, i);
    }
}

// Quantas arenas de rascunho as threads emprestadas criaram (as tarefas do render não alocam).
static atomic_uint test_pool_scratch;

static int test_pool_worker(void *arg)
{
    test_pool_drain(arg);
    atomic_fetch_add(&test_pool_scratch, scratch_release_thread());
    return 0;
}

static void test_pool_run(void *user, R_TaskFn *task, void *data, u32 count)
{
    u32 threads = MIN(*(const u32 *) user, 8u);
    TestPool pool = {.task = task, .data = data, .count = count};
    atomic_init(&pool.next, 0u);
    thrd_t workers[8];
    u32 started = 0;
    for (u32 i = 1; i < threads; i++) {
        if (thrd_create(&workers[started], test_pool_worker, &pool) == thrd_success) {
            started++;
        }
    }
    test_pool_drain(&pool); // a thread que chamou trabalha junto
    for (u32 i = 0; i < started; i++) {
        thrd_join(workers[i], nullptr);
    }
}

static void test_reverse_run(void *user, R_TaskFn *task, void *data, u32 count)
{
    (void) user;
    for (u32 i = count; i-- > 0;) {
        task(data, i);
    }
}

// Uma cena aleatória com tudo o que o render grava: caixas (frações, cantos, bordas, translúcidas),
// máscaras, imagens (cantos, alfa, tinta), recortes aninhados e opacidade de grupo.
static void test_random_scene(R_Frame *frame, TestRandom *rng, i32 width, i32 height, Bitmap image,
                              const u8 *mask)
{
    for (u32 k = 0; k < 160; k++) {
        u32 kind = test_random_u32(rng) % 6;
        f32 x0 = test_random_coord(rng, -20.0f, (f32) width);
        f32 y0 = test_random_coord(rng, -20.0f, (f32) height);
        f32 w = test_random_coord(rng, 0.5f, 90.0f);
        f32 h = test_random_coord(rng, 0.5f, 90.0f);
        if (kind <= 1) {
            f32 r = test_random_f32(rng, 0.0f, 20.0f);
            R_Box box = {
                .rect = {x0, y0, x0 + w, y0 + h},
                .fill = test_random_color(rng),
                .border_color = test_random_color(rng),
                .border_width = test_random_f32(rng, 0.0f, 4.0f),
                .radius = {r, r * 0.5f, test_random_f32(rng, 0.0f, 9.0f), 0.0f},
            };
            r_box(frame, &box);
        } else if (kind == 2) {
            r_mask(frame, (i32) x0, (i32) y0, mask, 24, 24, 24,
                   test_random_color(rng) | 0x80000000u);
        } else if (kind == 3) {
            f32 r = test_random_f32(rng, 0.0f, 12.0f);
            bool opaque = (test_random_u32(rng) & 1u) != 0;
            Color tint = (test_random_u32(rng) & 1u) != 0 ? test_random_color(rng) : 0;
            r_image_tint(frame, (i32) x0, (i32) y0, image, (R_Corners) {r, r, 0.0f, r}, opaque,
                         tint);
        } else if (kind == 4) {
            r_push_clip(frame, (Rect) {x0, y0, x0 + w * 2.0f, y0 + h * 2.0f});
            r_box(frame, &(R_Box) {.rect = {0, 0, (f32) width, (f32) height},
                                   .fill = test_random_color(rng)});
            r_push_alpha(frame, test_random_f32(rng, 0.0f, 1.0f));
            r_mask(frame, (i32) x0 + 3, (i32) y0 + 2, mask, 24, 24, 24, 0xFF102030u);
            r_pop_alpha(frame);
            r_pop_clip(frame);
        } else {
            r_push_alpha(frame, test_random_f32(rng, 0.2f, 1.0f));
            r_box(frame, &(R_Box) {.rect = {x0, y0, x0 + w, y0 + h},
                                   .fill = test_random_color(rng),
                                   .radius = {6, 6, 6, 6}});
            r_pop_alpha(frame);
        }
    }
}

TEST(test_bands_match_single_thread)
{
    Arena *arena = arena_create(0);
    TestRandom rng = {0x0123456789ABCDEFull};
    Bitmap image = test_image(arena, 37, 29, test_image_gradient);
    u8 *mask = PUSH_ARRAY(arena, u8, 24u * 24u);
    for (u32 i = 0; i < 24u * 24u; i++) {
        mask[i] = (u8) (test_random_u32(&rng) & 0xFFu);
    }
    u32 threads[] = {2, 3, 8};
    // Os dois últimos passam de R_PARALLEL_MIN_PIXELS: só neles o quadro vai para as threads.
    const i32 sizes[][2] = {{97, 211},  {300, 77}, {1, 50},    {64, 1},
                            {256, 129}, {33, 640}, {700, 400}, {530, 517}};
    for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
        for (u32 n = 0; n < ARRAY_COUNT(threads); n++) {
            for (u32 order = 0; order < 2; order++) {
                i32 w = sizes[s][0];
                i32 h = sizes[s][1];
                Bitmap single = test_bitmap(arena, w, h, w + 5);
                Bitmap banded = test_bitmap(arena, w, h, w + 5);
                // O fundo da janela como primeiro comando em metade das cenas (o pulo do clear).
                bool cover = (s + n) % 2 == 0;
                Bitmap ground = test_image(arena, w, h, test_image_gradient);
                TestRandom scene = {rng.state + s};
                R_Frame *frame = r_begin(arena, single, color_hex(0x203040));
                if (cover) {
                    r_image(frame, 0, 0, ground, (R_Corners) {0}, true);
                }
                test_random_scene(frame, &scene, w, h, image, mask);
                (void) r_end(frame);
                scene = (TestRandom) {rng.state + s};
                frame = r_begin(arena, banded, color_hex(0x203040));
                if (cover) {
                    r_image(frame, 0, 0, ground, (R_Corners) {0}, true);
                }
                test_random_scene(frame, &scene, w, h, image, mask);
                R_Executor executor = {
                    .run = order == 0 ? test_pool_run : test_reverse_run,
                    .user = &threads[n],
                    .threads = threads[n],
                };
                R_Canvas canvas = {0};
                CHECK(r_end_canvas(frame, &canvas, &executor).drawn);
                test_check_same(banded, single, __LINE__);
                CHECK(test_padding_intact(banded));
            }
        }
    }
    // A ampliação do fundo em faixas: os mesmos pixels.
    Bitmap small = test_image(arena, 61, 33, test_image_gradient);
    Bitmap one = test_bitmap(arena, 487, 263, 490);
    Bitmap many = test_bitmap(arena, 487, 263, 490);
    r_image_enlarge(one, small, nullptr);
    u32 four = 4;
    r_image_enlarge(many, small,
                    &(R_Executor) {.run = test_pool_run, .user = &four, .threads = four});
    CHECK_SAME(many, one);
    CHECK(test_padding_intact(many));
    // Nenhuma faixa alocou nas threads emprestadas (render.h, "Trabalho em paralelo").
    CHECK(atomic_load(&test_pool_scratch) == 0);
    arena_destroy(arena);
}

TEST(test_canvas_skips_same_frame)
{
    Arena *arena = arena_create(0);
    Bitmap target = test_bitmap(arena, 12, 9, 12);
    Bitmap expected = test_bitmap(arena, 12, 9, 12);
    u8 *mask = PUSH_ARRAY(arena, u8, 5u * 3u);
    for (u32 i = 0; i < 15; i++) {
        mask[i] = (u8) (i * 17u);
    }
    TestCanvasScene scene = {
        .clear = color_hex(0x101820),
        .box = color_rgba(200, 120, 40, 180),
        .clip = {0, 0, 12, 9},
        .mask = mask,
        .image = test_image(arena, 3, 2, test_image_half),
    };
    R_Canvas canvas = {0};
    CHECK(test_canvas_frame(arena, target, &canvas, &scene)); // nada conhecido: pinta
    CHECK(canvas.digest != 0);
    R_Canvas reference = {0};
    CHECK(test_canvas_frame(arena, expected, &reference, &scene));
    CHECK_SAME(target, expected);
    CHECK_EQ_INT(reference.digest, canvas.digest); // o resumo não depende do alvo, só do quadro
    // O mesmo quadro de novo: nada é pintado (o rabisco fica).
    test_canvas_scribble(target);
    CHECK(!test_canvas_frame(arena, target, &canvas, &scene));
    CHECK_PIXEL(target, 4, 4, TEST_SENTINEL);
    // Zerado, o canvas não conhece nada.
    canvas = (R_Canvas) {0};
    CHECK(test_canvas_frame(arena, target, &canvas, &scene));
    CHECK_SAME(target, expected);
    // Outro alvo do mesmo tamanho, ou o mesmo com outra largura: desconhecido, pinta.
    Bitmap other = test_bitmap(arena, 12, 9, 12);
    CHECK(test_canvas_frame(arena, other, &canvas, &scene));
    CHECK_SAME(other, expected);
    Bitmap narrower = {.pixels = other.pixels, .width = 11, .height = 9, .stride = 12};
    CHECK(test_canvas_frame(arena, narrower, &canvas, &scene));
    CHECK(!test_canvas_frame(arena, narrower, &canvas, &scene));
    arena_destroy(arena);
}

TEST(test_canvas_sees_changes)
{
    Arena *arena = arena_create(0);
    Bitmap target = test_bitmap(arena, 12, 9, 12);
    u8 *mask = PUSH_ARRAY(arena, u8, 5u * 3u);
    for (u32 i = 0; i < 15; i++) {
        mask[i] = (u8) (255u - i * 9u);
    }
    TestCanvasScene base = {
        .clear = color_hex(0xF0EEE8),
        .box = color_hex(0x336699),
        .clip = {0, 0, 12, 9},
        .mask = mask,
        .image = test_image(arena, 3, 2, test_image_gradient),
    };
    R_Canvas canvas = {0};
    CHECK(test_canvas_frame(arena, target, &canvas, &base));
    CHECK(!test_canvas_frame(arena, target, &canvas, &base));

    // Cada mudança pinta de novo, e o quadro seguinte igual a ela não.
    TestCanvasScene scene = base;
    scene.clear = color_hex(0xF0EEE9);
    CHECK(test_canvas_frame(arena, target, &canvas, &scene));
    CHECK(!test_canvas_frame(arena, target, &canvas, &scene));
    scene = base;
    scene.box = color_hex(0x336698);
    CHECK(test_canvas_frame(arena, target, &canvas, &scene));
    scene = base;
    scene.clip = (Rect) {0, 0, 11, 9};
    CHECK(test_canvas_frame(arena, target, &canvas, &scene));
    scene = base;
    scene.skip_mask = true;
    CHECK(test_canvas_frame(arena, target, &canvas, &scene));
    CHECK(test_canvas_frame(arena, target, &canvas, &base));
    // Os bytes da máscara mudam no mesmo endereço (o cache de glifos reaproveitado): pinta.
    mask[7] ^= 1u;
    CHECK(test_canvas_frame(arena, target, &canvas, &base));
    // O byte além da largura (o stride) não aparece: não pinta.
    mask[4] ^= 0xFFu;
    CHECK(!test_canvas_frame(arena, target, &canvas, &base));
    // Uma imagem sem id é lida pelos pixels.
    base.image.pixels[1] ^= 0x00010000u;
    CHECK(test_canvas_frame(arena, target, &canvas, &base));
    // Com id, vale a promessa: os mesmos pixels enquanto o id for o mesmo (o resumo não os lê), e
    // quem os reescreve dá um id novo.
    base.image.id = bitmap_id_new();
    CHECK(test_canvas_frame(arena, target, &canvas, &base));
    base.image.pixels[1] ^= 0x00010000u;
    CHECK(!test_canvas_frame(arena, target, &canvas, &base));
    base.image.id = bitmap_id_new();
    CHECK(test_canvas_frame(arena, target, &canvas, &base));
    // Um recorte da mesma imagem (outro endereço) com o mesmo id é outro desenho.
    Bitmap row = base.image;
    row.pixels += row.stride;
    row.height = 1;
    scene = base;
    scene.image = row;
    CHECK(test_canvas_frame(arena, target, &canvas, &scene));
    arena_destroy(arena);
}

// Uma cena da sequência dos ladrilhos: a cena aleatória de `seed` e, por cima, `extra` caixas de
// `rng` (as mudanças de um quadro para o outro: um hover, um texto que muda, algo que anda).
static void test_tile_scene(R_Frame *frame, u64 seed, TestRandom *rng, u32 extra, i32 w, i32 h,
                            Bitmap image, const u8 *mask, Bitmap ground)
{
    r_image(frame, 0, 0, ground, (R_Corners) {0}, true);
    TestRandom scene = {seed};
    test_random_scene(frame, &scene, w, h, image, mask);
    for (u32 k = 0; k < extra; k++) {
        f32 x = test_random_coord(rng, 0.0f, (f32) w);
        f32 y = test_random_coord(rng, 0.0f, (f32) h);
        if (test_random_u32(rng) % 2 == 0) {
            r_box(frame, &(R_Box) {.rect = {x, y, x + 9.5f, y + 6.25f},
                                   .fill = test_random_color(rng),
                                   .radius = {3, 3, 3, 3}});
        } else {
            r_mask(frame, (i32) x, (i32) y, mask, 24, 24, 24, test_random_color(rng) | 0xFF000000u);
        }
    }
}

// Os pixels de r_end_canvas pintando só os ladrilhos que mudaram são os de r_end, quadro a quadro,
// com e sem threads; o que fica fora de `dirty` não muda; uma mudança pequena suja pouco.
TEST(test_tiles_match_full)
{
    Arena *arena = arena_create(0);
    Bitmap image = test_image(arena, 37, 29, test_image_gradient);
    u8 *mask = PUSH_ARRAY(arena, u8, 24u * 24u);
    TestRandom fill = {0xC0FFEE};
    for (u32 i = 0; i < 24u * 24u; i++) {
        mask[i] = (u8) (test_random_u32(&fill) & 0xFFu);
    }
    u32 threads = 4;
    const R_Executor executors[] = {
        {.run = test_pool_run, .user = &threads, .threads = threads},
        {.run = test_reverse_run, .user = nullptr, .threads = 3},
    };
    // Um alvo pequeno (ladrilhos de 128 × 32 e os da borda, menores), um alto demais e um largo
    // demais para a grade (ladrilhos maiores, 36 linhas e 132 colunas), todos com sobra de stride.
    const i32 sizes[][2] = {{300, 200}, {260, 2300}, {4200, 70}};
    for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
        for (u32 e = 0; e <= ARRAY_COUNT(executors); e++) {
            const R_Executor *executor = e < ARRAY_COUNT(executors) ? &executors[e] : nullptr;
            TempArena temp = temp_begin(arena);
            i32 w = sizes[s][0];
            i32 h = sizes[s][1];
            Bitmap tiled = test_bitmap(temp.arena, w, h, w + 3);
            Bitmap full = test_bitmap(temp.arena, w, h, w + 3);
            Bitmap before = test_bitmap(temp.arena, w, h, w + 3);
            Bitmap ground = test_image(temp.arena, w, h, test_image_gradient);
            R_Canvas *canvas = PUSH_ARRAY(temp.arena, R_Canvas, 1);
            TestRandom rng = {0x5EED + s * 7 + e};
            for (u32 step = 0; step < 12; step++) {
                // A cena muda de vez em quando; as caixas e máscaras por cima, quase sempre.
                u64 seed = 0xABCDEF + step / 4;
                u32 extra = step % 3 == 2 ? 0 : 1 + test_random_u32(&rng) % 3;
                TestRandom marks = {rng.state};
                for (i32 y = 0; y < h; y++) {
                    memcpy(before.pixels + (i64) y * before.stride,
                           tiled.pixels + (i64) y * tiled.stride, (u64) w * sizeof(u32));
                }
                R_Frame *frame = r_begin(temp.arena, tiled, color_hex(0x203040));
                test_tile_scene(frame, seed, &rng, extra, w, h, image, mask, ground);
                R_Stats stats = r_end_canvas(frame, canvas, executor);
                frame = r_begin(temp.arena, full, color_hex(0x203040));
                test_tile_scene(frame, seed, &marks, extra, w, h, image, mask, ground);
                (void) r_end(frame);
                test_check_same(tiled, full, __LINE__);
                CHECK(test_padding_intact(tiled));
                // Fora de `dirty`, nada mudou.
                bool outside_same = true;
                for (i32 y = 0; y < h && step > 0; y++) {
                    for (i32 x = 0; x < w; x++) {
                        bool inside = stats.drawn && x >= stats.dirty.x0 && x < stats.dirty.x1 &&
                                      y >= stats.dirty.y0 && y < stats.dirty.y1;
                        u64 i = (u64) y * (u64) tiled.stride + (u64) x;
                        outside_same =
                            outside_same && (inside || tiled.pixels[i] == before.pixels[i]);
                    }
                }
                CHECK(outside_same);
            }
            temp_end(temp);
        }
    }
    // Uma mudança pequena (uma caixa de 10 × 7 px) suja no máximo 2 × 2 ladrilhos.
    Bitmap target = test_bitmap(arena, 1920, 1040, 1920);
    Bitmap ground = test_image(arena, 1920, 1040, test_image_gradient);
    R_Canvas *canvas = PUSH_ARRAY(arena, R_Canvas, 1);
    for (u32 step = 0; step < 3; step++) {
        R_Frame *frame = r_begin(arena, target, color_hex(0x101010));
        r_image(frame, 0, 0, ground, (R_Corners) {0}, true);
        f32 x = step == 2 ? 700.0f : 500.0f;
        r_box(frame, &(R_Box) {.rect = {x, 300.5f, x + 10.0f, 307.5f}, .fill = 0xFFFF8800u});
        R_Stats stats = r_end_canvas(frame, canvas, &executors[0]);
        CHECK(stats.drawn == (step != 1)); // o quadro igual não pinta nada
        if (step == 2) {
            // A caixa saiu de x = 500 e foi para x = 700: os ladrilhos das duas, numa linha só.
            CHECK_EQ_INT(stats.dirty.y0, 288);
            CHECK_EQ_INT(stats.dirty.y1, 320);
            CHECK_EQ_INT(stats.dirty.x0, 384);
            CHECK_EQ_INT(stats.dirty.x1, 768);
        }
    }
    arena_destroy(arena);
}

// A diferença entre dois canvas: os ladrilhos de resumos diferentes, tudo quando um não conhece
// nada ou os tamanhos diferem, nada quando são o mesmo quadro (os buffers que a plataforma
// alterna).
TEST(test_canvas_difference)
{
    Arena *arena = arena_create(0);
    Bitmap one = test_bitmap(arena, 640, 400, 640);
    Bitmap two = test_bitmap(arena, 640, 400, 640);
    R_Canvas *a = PUSH_ARRAY(arena, R_Canvas, 1);
    R_Canvas *b = PUSH_ARRAY(arena, R_Canvas, 1);
    RectI all = {0, 0, 640, 400};
    RectI d = r_canvas_difference(a, b);
    CHECK(recti_is_empty(d)); // `a` vazio (nem tamanho tem)
    for (u32 k = 0; k < 2; k++) {
        R_Frame *frame = r_begin(arena, k == 0 ? one : two, color_hex(0x202020));
        r_rect(frame, (Rect) {10, 10, 600, 380}, 0xFF3366AAu);
        if (k == 1) {
            r_rect(frame, (Rect) {300, 100, 310, 110}, 0xFFFFFFFFu);
        }
        (void) r_end_canvas(frame, k == 0 ? a : b, nullptr);
    }
    d = r_canvas_difference(b, a);
    CHECK_EQ_INT(d.x0, 256);
    CHECK_EQ_INT(d.x1, 384);
    CHECK_EQ_INT(d.y0, 96);
    CHECK_EQ_INT(d.y1, 128);
    R_Canvas *unknown = PUSH_ARRAY(arena, R_Canvas, 1);
    d = r_canvas_difference(b, unknown);
    CHECK(d.x0 == all.x0 && d.y0 == all.y0 && d.x1 == all.x1 && d.y1 == all.y1);
    *unknown = *b;
    unknown->pixels = one.pixels; // outro buffer, o mesmo quadro
    CHECK(recti_is_empty(r_canvas_difference(b, unknown)));
    arena_destroy(arena);
}

TEST(test_bitmap_ids_unique)
{
    u64 a = bitmap_id_new();
    u64 b = bitmap_id_new();
    CHECK(a != 0 && b != 0 && a != b);
}

// ---- Imagens de referência ----------------------------------------------------------
//
// Cenas pequenas que juntam o que os testes acima conferem isoladamente (cantos, bordas,
// translucidez, recortes, máscaras) e comparam o quadro inteiro, pixel a pixel, com a
// referência tests/golden/render_<cena>.png decodificada por png_decode. O caminho é relativo
// à raiz do repositório, de onde o build.sh roda os testes. Depois de uma mudança visual
// intencional no render, regrave as referências (da raiz do repositório) com
//     out/test/clang/test_render --update-golden
// e confira as imagens antes de aceitar.

#define TEST_GOLDEN_DIR    "tests/golden/"
#define TEST_GOLDEN_WIDTH  160
#define TEST_GOLDEN_HEIGHT 120

static bool test_update_golden = false;

// Lê o arquivo inteiro em `arena`; false se ele não existe ou não pôde ser lido.
static bool test_read_file(Arena *arena, const char *path, Str8 *out)
{
    FILE *file = fopen(path, "rb");
    if (file == nullptr) {
        return false;
    }
    bool ok = fseek(file, 0, SEEK_END) == 0;
    long size = ok ? ftell(file) : -1;
    ok = size >= 0 && fseek(file, 0, SEEK_SET) == 0;
    if (ok) {
        u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) size);
        ok = fread(data, 1, (size_t) size, file) == (size_t) size;
        *out = str8(data, (u64) size);
    }
    fclose(file);
    return ok;
}

static bool test_write_file(const char *path, Str8 data)
{
    FILE *file = fopen(path, "wb");
    if (file == nullptr) {
        return false;
    }
    bool written = fwrite(data.data, 1, data.len, file) == data.len;
    return fclose(file) == 0 && written;
}

typedef void TestScene(R_Frame *frame, Arena *arena);

// Desenha a cena num alvo TEST_GOLDEN_WIDTH × TEST_GOLDEN_HEIGHT e compara com a referência
// (com --update-golden, regrava a referência).
static void test_golden(const char *name, Color clear, TestScene *scene)
{
    Arena *arena = arena_create(0);
    Bitmap actual = test_bitmap(arena, TEST_GOLDEN_WIDTH, TEST_GOLDEN_HEIGHT, TEST_GOLDEN_WIDTH);
    R_Frame *frame = r_begin(arena, actual, clear);
    scene(frame, arena);
    (void) r_end(frame);
    const char *path = str8_to_cstr(arena, str8_fmt(arena, TEST_GOLDEN_DIR "render_%s.png", name));

    Str8 file = {0};
    if (test_update_golden) {
        test_check_count++;
        if (test_write_file(path, png_encode(arena, actual))) {
            fprintf(stderr, "  referência gravada: %s\n", path);
        } else {
            test_failure_count++;
            fprintf(stderr, "%s: não foi possível gravar a referência\n", path);
        }
    } else if (!test_read_file(arena, path, &file)) {
        test_check_count++;
        test_failure_count++;
        fprintf(stderr,
                "%s: referência ausente ou ilegível (rode da raiz do repositório; para "
                "gerar, use --update-golden)\n",
                path);
    } else {
        PNG_Decoded expected = png_decode(arena, file);
        if (expected.error.len > 0 || expected.bitmap.width != actual.width ||
            expected.bitmap.height != actual.height) {
            test_check_count++;
            test_failure_count++;
            fprintf(stderr, "%s: referência inválida (%.*s)\n", path, (int) expected.error.len,
                    (const char *) expected.error.data);
        } else {
            u64 count = (u64) expected.bitmap.width * (u64) expected.bitmap.height;
            for (u64 i = 0; i < count; i++) {
                expected.bitmap.pixels[i] &= 0x00FFFFFFu; // o PNG é RGB: alfa 0xFF na leitura
            }
            int failures_before = test_failure_count;
            test_check_same(actual, expected.bitmap, __LINE__);
            if (test_failure_count != failures_before) {
                fprintf(stderr,
                        "%s: difere da referência (mudança intencional? regrave com "
                        "--update-golden)\n",
                        path);
            }
        }
    }
    arena_destroy(arena);
}

static R_Corners test_round(f32 radius) { return (R_Corners) {radius, radius, radius, radius}; }

// Máscaras sintéticas, só com aritmética inteira (as mesmas em qualquer sistema).

// Rampa horizontal 0..255, com `stride` maior que a largura para exercitar o passo de linha.
static const u8 *test_mask_ramp(Arena *arena, i32 width, i32 height, i32 stride)
{
    u8 *mask = PUSH_ARRAY(arena, u8, (u64) stride * (u64) height);
    for (i32 y = 0; y < height; y++) {
        for (i32 x = 0; x < width; x++) {
            mask[y * stride + x] = (u8) (x * 255 / (width - 1));
        }
    }
    return mask;
}

// Disco de diâmetro `size` com antisserrilhado por 4×4 amostras (posições em 1/8 de pixel).
static const u8 *test_mask_disc(Arena *arena, i32 size)
{
    u8 *mask = PUSH_ARRAY(arena, u8, (u64) size * (u64) size);
    i32 center = 4 * size;
    for (i32 y = 0; y < size; y++) {
        for (i32 x = 0; x < size; x++) {
            i32 inside = 0;
            for (i32 sy = 0; sy < 4; sy++) {
                for (i32 sx = 0; sx < 4; sx++) {
                    i32 dx = 8 * x + 2 * sx + 1 - center;
                    i32 dy = 8 * y + 2 * sy + 1 - center;
                    inside += dx * dx + dy * dy <= center * center;
                }
            }
            mask[y * size + x] = (u8) ((inside * 255 + 8) / 16);
        }
    }
    return mask;
}

// Xadrez de casas 4×4 com três níveis (0, 128 e 255).
static const u8 *test_mask_checker(Arena *arena, i32 size)
{
    u8 *mask = PUSH_ARRAY(arena, u8, (u64) size * (u64) size);
    for (i32 y = 0; y < size; y++) {
        for (i32 x = 0; x < size; x++) {
            i32 cell = x / 4 + y / 4;
            mask[y * size + x] = (u8) (cell % 2 == 0 ? 0 : (cell % 3 == 0 ? 128 : 255));
        }
    }
    return mask;
}

// Caixas opacas: raios iguais e por canto, bordas de 1, 1,5, 2 e 3 px, coordenadas
// fracionárias, pílula, círculo, só borda, linha fina e borda mais grossa que o raio.
static void test_scene_boxes(R_Frame *frame, [[maybe_unused]] Arena *arena)
{
    r_box(frame,
          &(R_Box) {.rect = {8, 8, 72, 40}, .fill = color_hex(0x0F766E), .radius = test_round(8)});
    r_box(frame, &(R_Box) {.rect = {80.5f, 8.5f, 152.5f, 40.5f},
                           .fill = color_hex(0xFFFFFF),
                           .border_color = color_hex(0xA29D95),
                           .border_width = 1,
                           .radius = test_round(7)});
    r_box(frame, &(R_Box) {.rect = {8, 48, 72, 68},
                           .fill = color_hex(0xECEAE7),
                           .border_color = color_hex(0x6F6A63),
                           .border_width = 1.5f,
                           .radius = test_round(10)});
    r_box(frame, &(R_Box) {.rect = {80, 48, 152, 80},
                           .fill = color_hex(0x2BB3A3),
                           .border_color = color_hex(0x1C1A17),
                           .border_width = 3,
                           .radius = {0, 14, 4, 16}});
    r_box(frame, &(R_Box) {.rect = {8, 76, 48, 116},
                           .fill = color_hex(0xE5E3DF),
                           .border_color = color_hex(0x0F766E),
                           .border_width = 2,
                           .radius = test_round(20)});
    r_box(frame, &(R_Box) {.rect = {56.25f, 88.75f, 100.75f, 112.25f},
                           .border_color = color_hex(0x1C1A17),
                           .border_width = 1,
                           .radius = test_round(6)});
    r_rect(frame, (Rect) {108, 88, 152, 88.5f}, color_hex(0x1C1A17));
    r_rect(frame, (Rect) {108, 93.5f, 152, 94.5f}, color_hex(0x1C1A17));
    r_box(frame, &(R_Box) {.rect = {108, 100, 152, 116},
                           .fill = color_hex(0xFFFFFF),
                           .border_color = color_hex(0x6F6A63),
                           .border_width = 5,
                           .radius = test_round(3)});
}

// Translucidez sobre um fundo listrado: círculos sobrepostos a 50%, preenchimento translúcido
// com borda opaca, borda translúcida sobre preenchimento opaco, anel de foco (só borda) e uma
// camada escura por cima de tudo.
static void test_scene_translucent(R_Frame *frame, [[maybe_unused]] Arena *arena)
{
    for (i32 x = 0; x < TEST_GOLDEN_WIDTH; x += 16) {
        r_rect(frame, (Rect) {(f32) x, 0, (f32) x + 8, TEST_GOLDEN_HEIGHT}, color_hex(0x1C1A17));
    }
    const struct {
        V2 center;
        Color color;
    } discs[] = {
        {{30, 34}, 0x80D03030u},
        {{54, 34}, 0x8030A040u},
        {{42, 56}, 0x803050D0u},
    };
    for (u32 i = 0; i < ARRAY_COUNT(discs); i++) {
        V2 c = discs[i].center;
        r_box(frame, &(R_Box) {.rect = {c.x - 22, c.y - 22, c.x + 22, c.y + 22},
                               .fill = discs[i].color,
                               .radius = test_round(22)});
    }
    r_box(frame, &(R_Box) {.rect = {92, 10, 150, 46},
                           .fill = 0xB3FFFFFFu,
                           .border_color = color_hex(0x0F766E),
                           .border_width = 2,
                           .radius = test_round(8)});
    r_box(frame, &(R_Box) {.rect = {92, 54, 150, 92},
                           .fill = color_hex(0x0F766E),
                           .border_color = 0x66FFFFFFu,
                           .border_width = 4,
                           .radius = test_round(12)});
    r_box(frame, &(R_Box) {.rect = {86.5f, 100.5f, 155.5f, 115.5f},
                           .border_color = 0x992BB3A3u,
                           .border_width = 2,
                           .radius = test_round(6)});
    r_rect(frame, (Rect) {0, 84, 80, 120}, 0x40000000u);
}

// Recortes: fracionário (arredondado para fora), aninhado, uma lista "rolada" cortada em
// cima e embaixo, máscara cortada e recortes que não deixam nada passar (NaN, fora do alvo).
static void test_scene_clips(R_Frame *frame, Arena *arena)
{
    r_push_clip(frame, (Rect) {10.5f, 10.5f, 70.25f, 50.75f});
    r_box(frame, &(R_Box) {.rect = {0, 0, 80, 60},
                           .fill = color_hex(0x0F766E),
                           .border_color = color_hex(0x1C1A17),
                           .border_width = 2,
                           .radius = test_round(16)});
    r_push_clip(frame, (Rect) {30, 20, 100, 100});
    r_rect(frame, (Rect) {0, 0, 160, 120}, 0x80FFFFFFu);
    r_pop_clip(frame);
    r_rect(frame, (Rect) {12, 40, 40, 48}, color_hex(0xFBFAF9)); // de volta ao primeiro recorte
    r_pop_clip(frame);

    r_push_clip(frame, (Rect) {90, 10, 150, 110});
    for (i32 row = 0; row < 8; row++) {
        f32 y = -5.0f + 14.0f * (f32) row;
        r_box(frame, &(R_Box) {.rect = {92, y, 142, y + 12},
                               .fill = color_hex(row % 2 == 0 ? 0xFFFFFF : 0xE5E3DF),
                               .border_color = color_hex(0xA29D95),
                               .border_width = 1,
                               .radius = test_round(4)});
    }
    r_box(frame,
          &(R_Box) {.rect = {144, 30, 148, 70}, .fill = 0x591C1A17u, .radius = test_round(2)});
    r_pop_clip(frame);

    r_push_clip(frame, (Rect) {10, 60, 80, 110});
    r_mask(frame, 54, 64, test_mask_disc(arena, 40), 40, 40, 40, color_hex(0x2BB3A3));
    r_mask(frame, 4, 90, test_mask_disc(arena, 28), 28, 28, 28, 0xCC1C1A17u);
    r_pop_clip(frame);

    r_push_clip(frame, (Rect) {NAN, 0, 160, 120});
    r_rect(frame, (Rect) {0, 0, 160, 120}, color_hex(0xFF0000));
    r_pop_clip(frame);
    r_push_clip(frame, (Rect) {200, 200, 300, 300});
    r_rect(frame, (Rect) {0, 0, 160, 120}, color_hex(0xFF0000));
    r_pop_clip(frame);
}

// Máscaras sobre fundo escuro (esquerda) e claro (direita): rampa com stride maior que a
// largura, discos opacos e translúcidos sobrepostos, xadrez de três níveis, máscaras saindo
// pelas bordas do alvo (inclusive com x e y negativos) e máscara cortada por um recorte.
// Uma miniatura sintética reduzida (por área) e desenhada com cantos arredondados, com alfa de
// grupo, recortada e ampliada (bilinear), sobre o fundo claro do app.
static u32 test_scene_image_pixel(i32 x, i32 y)
{
    u32 r = (u32) (x * 255 / 135);
    u32 g = (u32) (y * 255 / 75);
    u32 b = ((x / 12 + y / 12) % 2 == 0) ? 0xE0u : 0x30u;
    return 0xFF000000u | r << 16u | g << 8u | b;
}

static void test_scene_images(R_Frame *frame, Arena *arena)
{
    Bitmap source = test_image(arena, 136, 76, test_scene_image_pixel);
    Bitmap thumb = r_image_resample(arena, source, (Rect) {0, 0, 136, 76}, 68, 38);
    r_image(frame, 6, 6, thumb, test_round(6.0f), true);
    r_push_alpha(frame, 0.5f);
    r_image(frame, 84, 6, thumb, test_round(6.0f), true);
    r_pop_alpha(frame);
    Bitmap small = r_image_resample(arena, source, (Rect) {20, 10.5f, 120, 66}, 56, 31);
    r_push_clip(frame, (Rect) {6, 54, 40, 100});
    r_image(frame, 6, 54, small, test_round(5.0f), true);
    r_pop_clip(frame);
    Bitmap big = r_image_resample(arena, small, (Rect) {0, 0, 56, 31}, 80, 52);
    r_image(frame, 70, 58, big, (R_Corners) {12, 0, 12, 0}, false);
}

static void test_scene_masks(R_Frame *frame, Arena *arena)
{
    r_rect(frame, (Rect) {80, 0, 160, 120}, color_hex(0xFBFAF9));
    const u8 *ramp = test_mask_ramp(arena, 64, 12, 80);
    const u8 *disc = test_mask_disc(arena, 32);
    const u8 *checker = test_mask_checker(arena, 24);
    r_mask(frame, 8, 8, ramp, 64, 12, 80, color_hex(0xEEECE8));
    r_mask(frame, 88, 8, ramp, 64, 12, 80, color_hex(0x1C1A17));
    r_mask(frame, 8, 28, disc, 32, 32, 32, color_hex(0x2BB3A3));
    r_mask(frame, 24, 44, disc, 32, 32, 32, 0x80EEECE8u);
    r_mask(frame, 88, 28, disc, 32, 32, 32, color_hex(0x0F766E));
    r_mask(frame, 104, 44, disc, 32, 32, 32, 0x801C1A17u);
    r_mask(frame, 48, 84, checker, 24, 24, 24, color_hex(0xEEECE8));
    r_mask(frame, 128, 84, checker, 24, 24, 24, color_hex(0x1C1A17));
    r_mask(frame, -12, 96, disc, 32, 32, 32, color_hex(0xEEECE8));
    r_mask(frame, 148, -10, disc, 32, 32, 32, color_hex(0x0F766E));
    r_mask(frame, 140, 104, disc, 32, 32, 32, 0xB30F766Eu);
    r_push_clip(frame, (Rect) {60.5f, 30.5f, 75.5f, 70.5f});
    r_mask(frame, 52, 30, disc, 32, 32, 32, color_hex(0xE5E3DF));
    r_pop_clip(frame);
}

TEST(test_golden_images)
{
    test_golden("caixas", color_hex(0xFBFAF9), test_scene_boxes);
    test_golden("translucidas", color_hex(0xFFFFFF), test_scene_translucent);
    test_golden("recortes", color_hex(0xF3F2F0), test_scene_clips);
    test_golden("mascaras", color_hex(0x141312), test_scene_masks);
    test_golden("imagens", color_hex(0xFBFAF9), test_scene_images);
}

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; i++) {
        if (str8_equal(str8_cstr(argv[i]), S8("--update-golden"))) {
            test_update_golden = true;
        } else {
            fprintf(stderr, "argumento desconhecido: %s (uso: test_render [--update-golden])\n",
                    argv[i]);
            return 2;
        }
    }
    RUN_TEST(test_blend_arithmetic);
    RUN_TEST(test_spans_match_scalar);
    RUN_TEST(test_clear);
    RUN_TEST(test_rect_opaque);
    RUN_TEST(test_rect_fractional_edges);
    RUN_TEST(test_rect_translucent);
    RUN_TEST(test_transparent_target);
    RUN_TEST(test_group_alpha);
    RUN_TEST(test_clip);
    RUN_TEST(test_clip_does_not_change_pixels);
    RUN_TEST(test_rounded_box_symmetry);
    RUN_TEST(test_rounded_box_thin);
    RUN_TEST(test_rounded_box_mirroring);
    RUN_TEST(test_border);
    RUN_TEST(test_box_fast_paths_match_reference);
    RUN_TEST(test_box_wide_arcs);
    RUN_TEST(test_mask_values);
    RUN_TEST(test_mask_blend_modes);
    RUN_TEST(test_mask_clipping);
    RUN_TEST(test_stride_untouched);
    RUN_TEST(test_absurd_inputs);
    RUN_TEST(test_many_commands);
    RUN_TEST(test_image_copy_and_clip);
    RUN_TEST(test_image_alpha);
    RUN_TEST(test_image_rounded_matches_box);
    RUN_TEST(test_image_tint_matches_image_then_box);
    RUN_TEST(test_cover_skips_clear);
    RUN_TEST(test_image_enlarge);
    RUN_TEST(test_image_resample);
    RUN_TEST(test_bands_match_single_thread);
    RUN_TEST(test_canvas_skips_same_frame);
    RUN_TEST(test_canvas_sees_changes);
    RUN_TEST(test_tiles_match_full);
    RUN_TEST(test_canvas_difference);
    RUN_TEST(test_bitmap_ids_unique);
    RUN_TEST(test_golden_images);
    scratch_release_thread();
    return test_finish("render");
}
