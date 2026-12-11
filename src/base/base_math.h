// base_math.h — escalares, curvas de movimento, vetores, retângulos, cores e o buffer de pixels
// (Bitmap).

#ifndef BASE_MATH_H
#define BASE_MATH_H

#include <math.h>

// ---- Escalares ---------------------------------------------------------------

static inline f32 f32_clamp(f32 x, f32 lo, f32 hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline f32 f32_lerp(f32 a, f32 b, f32 t) { return a + (b - a) * t; }

// ---- Curvas de movimento -------------------------------------------------------
// Levam o tempo decorrido (t em [0, 1]) à fração do caminho percorrida, com f(0) = 0 e f(1) = 1
// exatos e sem passar de 1. t fora de [0, 1] satura; NaN vale 0. Só polinômios em f32: com
// -ffp-contract=off, o resultado é o mesmo bit a bit em qualquer compilador e sistema (as
// funções transcendentais da libm, não).

// Saída cúbica, 1 − (1 − t)³: começa rápido e assenta devagar (a curva de toda a interface).
static inline f32 f32_ease_out_cubic(f32 t)
{
    if (!(t > 0.0f)) {
        return 0.0f;
    }
    if (t >= 1.0f) {
        return 1.0f;
    }
    f32 u = 1.0f - t;
    return 1.0f - u * u * u;
}

// ---- Trigonometria determinística ------------------------------------------------
// Seno, cosseno e arco-tangente só com + − × ÷ e roundf (os polinômios de Cephes, erro abaixo de
// 2·10⁻⁷ nos intervalos reduzidos): o mesmo resultado bit a bit em qualquer compilador e sistema,
// o que a sinf e a atan2f da libm não garantem. Para os caminhos de desenho (os degradês, as
// rotações e os arcos dos emoji e dos desenhos).

static constexpr f32 F32_PI = 3.14159265358979f;

// Seno e cosseno de x (radianos). A redução é exata para |x| ≤ 10⁵; NaN e infinito dão NaN.
static inline void f32_sincos(f32 x, f32 *sine, f32 *cosine)
{
    if (!isfinite(x)) {
        *sine = NAN;
        *cosine = NAN;
        return;
    }
    // x = k·π/2 + r, |r| ≤ π/4, com π/2 em três partes (Cody-Waite): k·C1 é exato.
    f32 k = roundf(x * 0.636619772367581f);
    f32 r = ((x - k * 1.5703125f) - k * 4.837512969970703125e-4f) - k * 7.54978995489188e-8f;
    f32 z = r * r;
    f32 s = ((-1.9515295891e-4f * z + 8.3321608736e-3f) * z - 1.6666654611e-1f) * z * r + r;
    f32 c =
        ((2.443315711809948e-5f * z - 1.388731625493765e-3f) * z + 4.166664568298827e-2f) * z * z -
        0.5f * z + 1.0f;
    u64 quadrant = (u64) (i64) k & 3u; // o resto por 4 também para k negativo
    switch (quadrant) {
    case 0:
        *sine = s;
        *cosine = c;
        break;
    case 1:
        *sine = c;
        *cosine = -s;
        break;
    case 2:
        *sine = -s;
        *cosine = -c;
        break;
    default:
        *sine = -c;
        *cosine = s;
        break;
    }
}

static inline f32 f32_sin(f32 x)
{
    f32 s, c;
    f32_sincos(x, &s, &c);
    return s;
}

static inline f32 f32_cos(f32 x)
{
    f32 s, c;
    f32_sincos(x, &s, &c);
    return c;
}

// O ângulo (radianos, em [−π, π]) do ponto (x, y), como a atan2 da libm; (0, 0) dá 0, NaN dá NaN.
static inline f32 f32_atan2(f32 y, f32 x)
{
    if (isnan(x) || isnan(y)) {
        return NAN;
    }
    f32 ax = fabsf(x);
    f32 ay = fabsf(y);
    if (ax == 0.0f && ay == 0.0f) {
        return 0.0f;
    }
    // A tangente em [0, 1] (o menor lado sobre o maior), reduzida a [0, tan(π/8)].
    bool steep = ay > ax;
    f32 t = steep ? ax / ay : ay / ax;
    f32 base = 0.0f;
    if (t > 0.414213562373095f) {
        base = 0.785398163397448f;
        t = (t - 1.0f) / (t + 1.0f);
    }
    f32 z = t * t;
    f32 angle = base +
                (((8.05374449538e-2f * z - 1.38776856032e-1f) * z + 1.99777106478e-1f) * z -
                 3.33329491539e-1f) *
                    z * t +
                t;
    if (steep) {
        angle = 1.5707963267949f - angle;
    }
    if (x < 0.0f) {
        angle = F32_PI - angle;
    }
    return y < 0.0f ? -angle : angle;
}

// Arredonda para o inteiro mais próximo (meio para longe do zero) e satura em i32.
static inline i32 f32_round_to_i32(f32 x)
{
    if (isnan(x)) {
        return 0;
    }
    f32 r = roundf(x);
    if (r >= 2147483647.0f) {
        return INT32_MAX;
    }
    if (r <= -2147483648.0f) {
        return INT32_MIN;
    }
    return (i32) r;
}

// ---- Vetores -----------------------------------------------------------------

typedef struct V2 {
    f32 x, y;
} V2;

typedef struct V2i {
    i32 x, y;
} V2i;

static inline V2 v2(f32 x, f32 y) { return (V2) {x, y}; }
static inline V2 v2_add(V2 a, V2 b) { return (V2) {a.x + b.x, a.y + b.y}; }
static inline V2 v2_sub(V2 a, V2 b) { return (V2) {a.x - b.x, a.y - b.y}; }
static inline V2 v2_scale(V2 a, f32 s) { return (V2) {a.x * s, a.y * s}; }

// ---- Retângulos ----------------------------------------------------------------
// Semiabertos: contêm os pontos com x0 <= x < x1 e y0 <= y < y1. Coordenadas em pixels,
// origem no canto superior esquerdo, y para baixo.

typedef struct Rect {
    f32 x0, y0, x1, y1;
} Rect;

typedef struct RectI {
    i32 x0, y0, x1, y1;
} RectI;

static inline Rect rect_xywh(f32 x, f32 y, f32 w, f32 h) { return (Rect) {x, y, x + w, y + h}; }
static inline f32 rect_width(Rect r) { return r.x1 - r.x0; }
static inline f32 rect_height(Rect r) { return r.y1 - r.y0; }
static inline bool rect_is_empty(Rect r) { return !(r.x1 > r.x0 && r.y1 > r.y0); }

static inline bool rect_contains(Rect r, V2 p)
{
    return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1;
}

// Interseção; quando não há sobreposição o resultado é vazio (largura ou altura zero).
static inline Rect rect_intersect(Rect a, Rect b)
{
    Rect r = {MAX(a.x0, b.x0), MAX(a.y0, b.y0), MIN(a.x1, b.x1), MIN(a.y1, b.y1)};
    if (r.x1 < r.x0) {
        r.x1 = r.x0;
    }
    if (r.y1 < r.y0) {
        r.y1 = r.y0;
    }
    return r;
}

static inline i32 recti_width(RectI r) { return r.x1 - r.x0; }
static inline i32 recti_height(RectI r) { return r.y1 - r.y0; }
static inline bool recti_is_empty(RectI r) { return !(r.x1 > r.x0 && r.y1 > r.y0); }

static inline RectI recti_intersect(RectI a, RectI b)
{
    RectI r = {MAX(a.x0, b.x0), MAX(a.y0, b.y0), MIN(a.x1, b.x1), MIN(a.y1, b.y1)};
    if (r.x1 < r.x0) {
        r.x1 = r.x0;
    }
    if (r.y1 < r.y0) {
        r.y1 = r.y0;
    }
    return r;
}

// ---- Cores -----------------------------------------------------------------------
// 0xAARRGGBB, alfa linear, não pré-multiplicado, canais no espaço sRGB.

typedef u32 Color;

static inline Color color_rgba(u8 r, u8 g, u8 b, u8 a)
{
    return ((u32) a << 24u) | ((u32) r << 16u) | ((u32) g << 8u) | (u32) b;
}

// Cor opaca a partir de 0xRRGGBB.
static inline Color color_hex(u32 rgb) { return 0xFF000000u | (rgb & 0x00FFFFFFu); }

static inline u8 color_a(Color c) { return (u8) (c >> 24u); }
static inline u8 color_r(Color c) { return (u8) (c >> 16u); }
static inline u8 color_g(Color c) { return (u8) (c >> 8u); }
static inline u8 color_b(Color c) { return (u8) c; }

// Substitui o alfa (0..1, saturado).
static inline Color color_with_alpha(Color c, f32 alpha)
{
    u8 a = (u8) f32_round_to_i32(f32_clamp(alpha, 0.0f, 1.0f) * 255.0f);
    return (c & 0x00FFFFFFu) | ((u32) a << 24u);
}

// Interpolação canal a canal (inclusive alfa); t é saturado em [0, 1].
static inline Color color_mix(Color a, Color b, f32 t)
{
    t = f32_clamp(t, 0.0f, 1.0f);
    u8 r = (u8) f32_round_to_i32(f32_lerp((f32) color_r(a), (f32) color_r(b), t));
    u8 g = (u8) f32_round_to_i32(f32_lerp((f32) color_g(a), (f32) color_g(b), t));
    u8 bl = (u8) f32_round_to_i32(f32_lerp((f32) color_b(a), (f32) color_b(b), t));
    u8 al = (u8) f32_round_to_i32(f32_lerp((f32) color_a(a), (f32) color_a(b), t));
    return color_rgba(r, g, bl, al);
}

// ---- Bitmap ----------------------------------------------------------------------
// Buffer de pixels XRGB8888: cada u32 é 0x00RRGGBB (o byte alto é ignorado na saída).
// `stride` é a distância entre linhas, em pixels (>= width).
//
// `id` é a identidade do conteúdo de uma imagem guardada entre quadros (render.h, "Quadro
// igual"): 0 = nenhuma (quem precisa saber se a imagem mudou olha os pixels); ≠ 0, de
// bitmap_id_new, promete que os pixels a partir de `pixels` não mudam enquanto o id for o mesmo.
// Quem reescreve os pixels de uma imagem com id dá a ela um id novo. Um recorte da imagem (outro
// `pixels`, outro tamanho) pode levar o mesmo id.

typedef struct Bitmap {
    u32 *pixels;
    i32 width;
    i32 height;
    i32 stride;
    u64 id;
} Bitmap;

// Um id de conteúdo que nunca se repete no processo (seguro de qualquer thread; nunca 0).
u64 bitmap_id_new(void);

#endif // BASE_MATH_H
