// render.c — rasterizador de interface em CPU (ver render.h).
//
// Gravação: cada r_box/r_mask vira um comando, guardado em blocos na arena do quadro junto
// com o recorte vigente e com o alfa das cores já multiplicado pela opacidade de grupo
// (r_push_alpha); o que não desenharia nada (NaN, vazio, transparente, fora do recorte) é
// descartado já aqui. Execução (r_end): limpa o alvo e desenha os comandos em ordem, cada um
// limitado ao próprio recorte.
//
// Determinismo: as cores usam só aritmética inteira exata; a geometria usa f32 apenas com
// operações exatas do IEEE 754 (+, -, *, sqrtf, floorf, ceilf) e -ffp-contract=off. Os laços
// em SSE2 fazem exatamente as contas dos escalares (o teste compara os dois). As mesmas
// entradas dão os mesmos pixels em qualquer compilador e sistema.

#include "render/render.h"

// SSE2 existe em todo x86-64. Sem ele (outras arquiteturas), só os laços escalares rodam.
#if defined(__SSE2__)
#    include <emmintrin.h>
#    define R_SSE2 1
#else
#    define R_SSE2 0
#endif

// ---- Utilitários ------------------------------------------------------------------

// Coordenadas são saturadas em ±2^24 ao gravar: além disso o f32 já não representa todo
// inteiro, e com a saturação nenhuma conta seguinte estoura para infinito (inf - inf = NaN).
#define R_COORD_LIMIT 16777216.0f

// Satura em [lo, hi]; NaN vira lo.
static inline f32 r_clamp(f32 x, f32 lo, f32 hi) { return x >= lo ? (x <= hi ? x : hi) : lo; }
static inline f32 r_clamp01(f32 x) { return r_clamp(x, 0.0f, 1.0f); }
static inline f32 r_coord(f32 x) { return r_clamp(x, -R_COORD_LIMIT, R_COORD_LIMIT); }

static inline bool r_rect_has_nan(Rect r)
{
    return isnan(r.x0) || isnan(r.y0) || isnan(r.x1) || isnan(r.y1);
}

// Pixels que um retângulo saneado (finito, dentro de ±R_COORD_LIMIT) toca:
// [floor(x0), ceil(x1)) × [floor(y0), ceil(y1)). As conversões para i32 são exatas.
static inline RectI r_rect_pixels(Rect r)
{
    return (RectI) {(i32) floorf(r.x0), (i32) floorf(r.y0), (i32) ceilf(r.x1), (i32) ceilf(r.y1)};
}

// Fração do intervalo [p, p + 1) coberta por [a, b): a sobreposição de um pixel em um eixo.
static inline f32 r_overlap(f32 p, f32 a, f32 b) { return r_clamp01(MIN(p + 1.0f, b) - MAX(p, a)); }

static inline u32 *r_row(const Bitmap *target, i32 y)
{
    return target->pixels + (i64) y * target->stride;
}

// ---- Faixas paralelas ("Trabalho em paralelo", render.h) ------------------------------------
//
// A ampliação (r_image_enlarge) divide a imagem em faixas de linhas inteiras, R_BANDS_PER_THREAD
// por thread do executor (as de conteúdo leve terminam antes e a thread pega outra), de pelo menos
// R_BAND_MIN_ROWS linhas. O quadro é dividido pelas linhas de ladrilhos ("Ladrilhos").
#define R_BANDS_PER_THREAD 2u
#define R_BAND_MIN_ROWS    32

// Quantas faixas para `height` linhas com o executor (1: numa thread só, de uma vez) e de quantas
// linhas cada uma.
static u32 r_band_split(i32 height, const R_Executor *executor, i32 *rows)
{
    u32 wanted =
        executor != nullptr && executor->threads > 1 ? executor->threads * R_BANDS_PER_THREAD : 1u;
    u32 most = (u32) ((height + R_BAND_MIN_ROWS - 1) / R_BAND_MIN_ROWS);
    u32 count = MAX(1u, MIN(wanted, most));
    *rows = (height + (i32) count - 1) / (i32) count;
    return (u32) ((height + *rows - 1) / *rows);
}

// ---- Quadro e comandos ---------------------------------------------------------------

typedef enum : u8 {
    R_COMMAND_BOX,
    R_COMMAND_MASK,
    R_COMMAND_IMAGE,
} R_CommandKind;

typedef struct R_MaskCommand {
    const u8 *coverage;
    i32 x, y;
    i32 width, height, stride;
    Color color;
    R_Blend blend;
    u64 id; // R_Mask.id: o resumo do quadro usa o id no lugar dos bytes (0 = os bytes)
} R_MaskCommand;

typedef struct R_ImageCommand {
    const u32 *pixels;
    u64 id; // Bitmap.id: o resumo do quadro usa o id no lugar dos pixels (0 = os pixels)
    i32 x, y;
    i32 width, height, stride;
    R_Corners radius; // saneados: cada um em [0, metade do menor lado]
    u32 alpha;        // opacidade de grupo na gravação, 0..255
    Color tint;       // a tinta por cima (r_image_tint), já com a opacidade de grupo; alfa 0 = sem
    bool opaque;
} R_ImageCommand;

typedef struct R_Command {
    R_CommandKind kind;
    RectI clip;    // recorte vigente na gravação: dentro do alvo
    RectI touched; // os pixels que o comando pode tocar, dentro do recorte: a área pintada pula o
                   // comando que não passa por ela sem olhar a forma, e é por ele que o comando
                   // entra no resumo de cada ladrilho ("Ladrilhos")
    union {
        R_Box box; // já saneada por r_box_sanitize
        R_MaskCommand mask;
        R_ImageCommand image;
    };
} R_Command;

// Blocos de 256 comandos (~18 KB): poucos por quadro, sem limite de quantidade.
#define R_COMMAND_BLOCK_CAPACITY 256

typedef struct R_CommandBlock R_CommandBlock;
struct R_CommandBlock {
    R_CommandBlock *next;
    u32 count;
    R_Command commands[R_COMMAND_BLOCK_CAPACITY];
};

struct R_Frame {
    Arena *arena;
    Bitmap target;
    u32 clear_rgb;
    RectI clip; // interseção dos recortes empilhados com o alvo
    u32 clip_depth;
    RectI clip_stack[R_MAX_CLIP_DEPTH]; // o recorte anterior a cada push
    u32 alpha;                          // opacidade de grupo em vigor, 0..255 (255: nenhuma)
    u32 alpha_depth;
    u32 alpha_stack[R_MAX_ALPHA_DEPTH]; // a opacidade anterior a cada push
    R_CommandBlock *first_block;
    R_CommandBlock *last_block;
    u32 command_count;
    bool ended;
};

// ---- Mistura de cores -------------------------------------------------------------
//
// "Source over" sobre o destino opaco: canal = round((s·α + d·(255 − α)) / 255), α em 0..255.
// Com α = 0 o pixel fica como estava e com α = 255 vira a cor da fonte, sem erro.
// Os pixels do alvo são sempre 0x00RRGGBB (o byte alto sai zerado de toda escrita).

// round(x / 255), exato para x em [0, 255·255] (o teste confere todos). Não há empates:
// x / 255 nunca termina em ,5. Nos laços SSE2 a mesma conta é (x + 128)·257 >> 16.
static inline u32 r_div255(u32 x)
{
    x += 128;
    return (x + (x >> 8u)) >> 8u;
}

// round(a·b / 255) para a e b em 0..255 (ex.: cobertura × alfa da cor).
static inline u32 r_mul255(u32 a, u32 b) { return r_div255(a * b); }

// Cobertura em [0, 1] para 0..255, arredondando a metade para cima: o mesmo que roundf, sem
// chamar a libm (o teste confere). NaN vira 0.
static inline u32 r_coverage_u8(f32 coverage)
{
    f32 scaled = r_clamp01(coverage) * 255.0f;
    u32 whole = (u32) scaled; // trunca: scaled >= 0
    return whole + (u32) (scaled - (f32) whole >= 0.5f);
}

// Mistura `rgb` (0x00RRGGBB) com opacidade `alpha` sobre `dst`. R e B andam juntos em
// metades de 16 bits (cada metade fica abaixo de 65536, então não há vai-um entre elas);
// G vai separado.
static inline u32 r_blend(u32 dst, u32 rgb, u32 alpha)
{
    u32 inverse = 255 - alpha;
    u32 rb = (rgb & 0x00FF00FFu) * alpha + (dst & 0x00FF00FFu) * inverse + 0x00800080u;
    u32 g = (rgb & 0x0000FF00u) * alpha + (dst & 0x0000FF00u) * inverse + 0x00008000u;
    rb = ((rb + ((rb >> 8u) & 0x00FF00FFu)) >> 8u) & 0x00FF00FFu;
    g = ((g + ((g >> 8u) & 0x0000FF00u)) >> 8u) & 0x0000FF00u;
    return rb | g;
}

#if R_SSE2
// Canais de `rgb` em 16 bits, para dois pixels: [B, G, R, 0, B, G, R, 0].
static inline __m128i r_sse2_channels(u32 rgb)
{
    __m128i channels = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int) rgb), _mm_setzero_si128());
    return _mm_unpacklo_epi64(channels, channels);
}

// round(t' / 255) por canal, onde t = t' + 128 (t' em [0, 255·255]): (t·257) >> 16.
static inline __m128i r_sse2_div255(__m128i t) { return _mm_mulhi_epu16(t, _mm_set1_epi16(257)); }
#endif

static void r_span_fill(u32 *pixels, i32 count, u32 rgb)
{
    i32 i = 0;
#if R_SSE2
    __m128i value = _mm_set1_epi32((int) rgb);
    for (; i + 4 <= count; i += 4) {
        _mm_storeu_si128((__m128i *) (pixels + i), value);
    }
#endif
    for (; i < count; i++) {
        pixels[i] = rgb;
    }
}

// A conta de r_blend com α constante, a parte da fonte calculada uma vez para a faixa: cada pixel
// de `under` (o byte alto é ignorado) com `rgb` por cima vai para `pixels` (pode ser o próprio
// `under`: a mistura no lugar).
static void r_span_blend_over(u32 *pixels, const u32 *under, i32 count, u32 rgb, u32 alpha)
{
    u32 inverse = 255 - alpha;
    i32 i = 0;
#if R_SSE2
    if (count >= 4) {
        // 16 bits por canal: t = d·(255 − α) + s·α + 128 <= 65153. O canal X recebe
        // 0·d + 128, que dá 0.
        __m128i zero = _mm_setzero_si128();
        __m128i source =
            _mm_add_epi16(_mm_mullo_epi16(r_sse2_channels(rgb), _mm_set1_epi16((i16) alpha)),
                          _mm_set1_epi16(128));
        i16 w = (i16) inverse;
        __m128i weight = _mm_set_epi16(0, w, w, w, 0, w, w, w);
        for (; i + 4 <= count; i += 4) {
            __m128i dst = _mm_loadu_si128((const __m128i *) (under + i));
            __m128i lo = _mm_mullo_epi16(_mm_unpacklo_epi8(dst, zero), weight);
            __m128i hi = _mm_mullo_epi16(_mm_unpackhi_epi8(dst, zero), weight);
            lo = r_sse2_div255(_mm_add_epi16(lo, source));
            hi = r_sse2_div255(_mm_add_epi16(hi, source));
            _mm_storeu_si128((__m128i *) (pixels + i), _mm_packus_epi16(lo, hi));
        }
    }
#endif
    u32 source_rb = (rgb & 0x00FF00FFu) * alpha + 0x00800080u;
    u32 source_g = (rgb & 0x0000FF00u) * alpha + 0x00008000u;
    for (; i < count; i++) {
        u32 dst = under[i];
        u32 rb = (dst & 0x00FF00FFu) * inverse + source_rb;
        u32 g = (dst & 0x0000FF00u) * inverse + source_g;
        rb = ((rb + ((rb >> 8u) & 0x00FF00FFu)) >> 8u) & 0x00FF00FFu;
        g = ((g + ((g >> 8u) & 0x0000FF00u)) >> 8u) & 0x0000FF00u;
        pixels[i] = rb | g;
    }
}

static void r_span_blend(u32 *pixels, i32 count, u32 rgb, u32 alpha)
{
    r_span_blend_over(pixels, pixels, count, rgb, alpha);
}

static void r_span_paint(u32 *pixels, i32 count, u32 rgb, u32 alpha)
{
    if (alpha == 255) {
        r_span_fill(pixels, count, rgb);
    } else if (alpha > 0) {
        r_span_blend(pixels, count, rgb, alpha);
    }
}

// ---- Caixas ------------------------------------------------------------------------
//
// Cobertura de um pixel [px, px + 1) × [py, py + 1) por um retângulo de cantos arredondados:
//  - em geral, a fração da área do pixel dentro do retângulo (produto das sobreposições em x
//    e em y): exata para bordas retas fracionárias e cantos vivos;
//  - se o centro do pixel está a menos de r das duas bordas de um canto de raio r > 0, vale
//    a distância com sinal d do centro ao arco: clamp(0.5 - d, 0, 1), limitada pela área
//    acima (uma forma mais fina que um pixel não fica mais forte que o próprio retângulo).
// A borda é o anel entre esse contorno e o interno (recuado border_width, raios diminuídos do
// mesmo tanto): cobertura externa menos interna. O preenchimento cobre a forma inteira e a
// borda é misturada por cima.
//
// O valor de cada pixel depende só da geometria, nunca do caminho que o calculou. Os
// caminhos rápidos apenas evitam recalcular o que se sabe constante:
//  - cada linha vira trechos com alfas constantes: as colunas inteiras dentro de cada contorno
//    e longe dos arcos formam um trecho pintado em laço contínuo; a conta por pixel fica nas
//    colunas de bordas fracionárias, da borda da caixa e, nos cantos, só perto do arco (a
//    mais de meio pixel dele a cobertura já é 0 ou a área; ver r_shape_row);
//  - as linhas do meio (cobertura vertical 1 nos dois contornos, longe dos arcos) têm todas
//    os mesmos trechos: calculados uma vez e repetidos.

typedef struct R_Shape {
    Rect rect;
    R_Corners radius; // cada raio em [0, metade do menor lado]
    RectI pixels;     // pixels que a forma toca (r_rect_pixels)
    i32 inside_x0;    // colunas [inside_x0, inside_x1): inteiramente dentro na horizontal
    i32 inside_x1;
} R_Shape;

static R_Shape r_shape_make(Rect rect, R_Corners radius)
{
    return (R_Shape) {
        .rect = rect,
        .radius = radius,
        .pixels = r_rect_pixels(rect),
        .inside_x0 = (i32) ceilf(rect.x0),
        .inside_x1 = (i32) floorf(rect.x1),
    };
}

// O que é comum a todos os pixels de uma linha da forma.
typedef struct R_ShapeRow {
    f32 cover;        // fração da altura da linha dentro do retângulo
    f32 left_radius;  // raio do canto que a linha atravessa à esquerda (0: nenhum)
    f32 left_v;       // distância do centro da linha à borda horizontal desse canto
    f32 right_radius; // idem, à direita
    f32 right_v;
    i32 zero_x0; // colunas fora de [zero_x0, zero_x1) têm cobertura 0
    i32 zero_x1;
    i32 flat_x0; // colunas [flat_x0, flat_x1) têm cobertura exatamente `cover`
    i32 flat_x1;
} R_ShapeRow;

// Folga, em pixels, das fronteiras do arco calculadas por linha (r_shape_row): os pixels
// deixados fora da conta estão de fato a mais de meio pixel do arco, com sobra para o erro
// de arredondamento das contas em f32.
#define R_ARC_MARGIN 0.25f

// Onde o arco de um canto (raio r, centro a r das duas bordas do canto) cruza uma linha cujo
// centro está a v da borda horizontal do canto (v < r): centros de pixel a menos de
// `outside` da borda vertical ficam a mais de meio pixel para fora do arco (cobertura 0); a
// mais de `inside`, a mais de meio pixel para dentro (cobertura = área).
typedef struct R_ArcCrossing {
    f32 outside;
    f32 inside;
} R_ArcCrossing;

static R_ArcCrossing r_arc_crossing(f32 radius, f32 v)
{
    f32 dy = radius - v; // em (0, r + 0.5): v > -0.5 em toda linha que a forma toca
    f32 grown = radius + 0.5f;
    f32 shrunk = radius - 0.5f;
    R_ArcCrossing crossing = {
        .outside = radius - sqrtf(MAX(grown * grown - dy * dy, 0.0f)),
        .inside = radius, // nenhum pixel do quadrado do canto inteiramente dentro
    };
    if (shrunk > 0.0f && dy < shrunk) {
        crossing.inside = radius - sqrtf(shrunk * shrunk - dy * dy);
    }
    return crossing;
}

static R_ShapeRow r_shape_row(const R_Shape *shape, i32 py)
{
    f32 y = (f32) py;
    f32 top = (y + 0.5f) - shape->rect.y0;
    f32 bottom = shape->rect.y1 - (y + 0.5f);
    const R_Corners *radius = &shape->radius;
    R_ShapeRow row = {
        .cover = r_overlap(y, shape->rect.y0, shape->rect.y1),
        .zero_x0 = shape->pixels.x0,
        .zero_x1 = shape->pixels.x1,
        .flat_x0 = shape->inside_x0,
        .flat_x1 = shape->inside_x1,
    };
    // Os raios cabem na metade da altura: a linha cruza no máximo um canto de cada lado.
    if (radius->top_left > 0.0f && top < radius->top_left) {
        row.left_radius = radius->top_left;
        row.left_v = top;
    } else if (radius->bottom_left > 0.0f && bottom < radius->bottom_left) {
        row.left_radius = radius->bottom_left;
        row.left_v = bottom;
    }
    if (radius->top_right > 0.0f && top < radius->top_right) {
        row.right_radius = radius->top_right;
        row.right_v = top;
    } else if (radius->bottom_right > 0.0f && bottom < radius->bottom_right) {
        row.right_radius = radius->bottom_right;
        row.right_v = bottom;
    }
    // Nos cantos, só os pixels perto do arco precisam de conta: o pixel px tem centro a
    // u = px + 0.5 - x0 da borda esquerda (x1 - px - 0.5 da direita); com u <= outside -
    // R_ARC_MARGIN a cobertura é 0, com u >= inside + R_ARC_MARGIN é a área.
    f32 offset = 0.5f - R_ARC_MARGIN;
    if (row.left_radius > 0.0f) {
        R_ArcCrossing arc = r_arc_crossing(row.left_radius, row.left_v);
        row.zero_x0 = (i32) floorf(shape->rect.x0 + (arc.outside + offset));
        row.flat_x0 = MAX(row.flat_x0, (i32) ceilf(shape->rect.x0 + (arc.inside - offset)));
    }
    if (row.right_radius > 0.0f) {
        R_ArcCrossing arc = r_arc_crossing(row.right_radius, row.right_v);
        row.zero_x1 = (i32) ceilf(shape->rect.x1 - (arc.outside + offset));
        row.flat_x1 = MIN(row.flat_x1, (i32) floorf(shape->rect.x1 - (arc.inside - offset)));
    }
    return row;
}

// Linhas [*y0, *y1) com cobertura vertical 1 e longe de todos os arcos: em todas elas
// r_shape_row dá cover = 1 e nenhum canto (o centro da linha fica pelo menos meio pixel além
// de r da borda, folga bem maior que o erro de arredondamento).
static void r_shape_flat_rows(const R_Shape *shape, i32 *y0, i32 *y1)
{
    f32 top = MAX(shape->radius.top_left, shape->radius.top_right);
    f32 bottom = MAX(shape->radius.bottom_left, shape->radius.bottom_right);
    *y0 = (i32) ceilf(shape->rect.y0 + top);
    *y1 = (i32) floorf(shape->rect.y1 - bottom);
}

// Cobertura do pixel `px` da linha `row` (regras no comentário da seção). As fronteiras
// por linha de r_shape_row fazem parte da definição: assim os caminhos rápidos, que se
// guiam por elas, coincidem sempre com esta conta.
static f32 r_shape_coverage(const R_Shape *shape, const R_ShapeRow *row, i32 px)
{
    if (px < row->zero_x0 || px >= row->zero_x1) {
        return 0.0f;
    }
    f32 x = (f32) px;
    f32 area = r_overlap(x, shape->rect.x0, shape->rect.x1) * row->cover;
    if (area <= 0.0f || (px >= row->flat_x0 && px < row->flat_x1)) {
        return area;
    }
    f32 left = (x + 0.5f) - shape->rect.x0;
    f32 right = shape->rect.x1 - (x + 0.5f);
    f32 radius;
    f32 u; // distância do centro do pixel à borda vertical do canto
    f32 v; // e à borda horizontal
    if (row->left_radius > 0.0f && left < row->left_radius) {
        radius = row->left_radius;
        u = left;
        v = row->left_v;
    } else if (row->right_radius > 0.0f && right < row->right_radius) {
        radius = row->right_radius;
        u = right;
        v = row->right_v;
    } else {
        return area;
    }
    // O centro do arco fica a `radius` das duas bordas do canto.
    f32 dx = radius - u;
    f32 dy = radius - v;
    f32 distance = sqrtf(dx * dx + dy * dy) - radius;
    return MIN(r_clamp01(0.5f - distance), area);
}

typedef struct R_BoxPaint {
    u32 fill_rgb;
    u32 fill_alpha; // 0: sem preenchimento
    u32 border_rgb;
    u32 border_alpha; // 0: sem borda
} R_BoxPaint;

static R_BoxPaint r_box_paint(const R_Box *box)
{
    return (R_BoxPaint) {
        .fill_rgb = box->fill & 0x00FFFFFFu,
        .fill_alpha = color_a(box->fill),
        .border_rgb = box->border_color & 0x00FFFFFFu,
        .border_alpha = color_a(box->border_color),
    };
}

// Contorno interno da borda: recuado border_width, com os raios diminuídos do mesmo tanto
// (os arcos ficam concêntricos e o anel tem a mesma espessura em toda a volta). Devolve
// false se não há borda ou se ela ocupa a caixa inteira (aí o anel é a forma toda).
static bool r_box_inner_shape(const R_Box *box, R_Shape *inner)
{
    f32 width = box->border_width;
    Rect rect = {box->rect.x0 + width, box->rect.y0 + width, box->rect.x1 - width,
                 box->rect.y1 - width};
    if (color_a(box->border_color) == 0 || width <= 0.0f || rect_is_empty(rect)) {
        return false;
    }
    R_Corners radius = {
        MAX(box->radius.top_left - width, 0.0f),
        MAX(box->radius.top_right - width, 0.0f),
        MAX(box->radius.bottom_right - width, 0.0f),
        MAX(box->radius.bottom_left - width, 0.0f),
    };
    *inner = r_shape_make(rect, radius);
    return true;
}

// Trecho [x0, x1) de uma linha com os mesmos alfas, já multiplicados pelo alfa das cores:
// o preenchimento com a cobertura do contorno externo e a borda com a do anel.
typedef struct R_Run {
    i32 x0, x1;
    u32 fill_alpha;
    u32 border_alpha;
} R_Run;

static R_Run r_box_run(const R_BoxPaint *paint, i32 x0, i32 x1, f32 outer, f32 inner)
{
    return (R_Run) {
        .x0 = x0,
        .x1 = x1,
        .fill_alpha = r_mul255(r_coverage_u8(outer), paint->fill_alpha),
        .border_alpha = r_mul255(r_coverage_u8(outer - inner), paint->border_alpha),
    };
}

// Pinta o preenchimento e, por cima, a borda numa faixa de pixels.
static void r_box_span(u32 *pixels, const R_BoxPaint *paint, const R_Run *run)
{
    i32 count = run->x1 - run->x0;
    if (count == 1) { // pixel isolado (arcos, bordas fracionárias): direto, sem preparar laços
        u32 value = *pixels;
        if (run->border_alpha < 255) {
            value = r_blend(value, paint->fill_rgb, run->fill_alpha);
        }
        *pixels = r_blend(value, paint->border_rgb, run->border_alpha);
        return;
    }
    if (run->border_alpha == 255) { // borda opaca esconde o preenchimento
        r_span_fill(pixels, count, paint->border_rgb);
        return;
    }
    r_span_paint(pixels, count, paint->fill_rgb, run->fill_alpha);
    r_span_paint(pixels, count, paint->border_rgb, run->border_alpha);
}

// Trechos de uma linha, da esquerda para a direita. Se não cabem, os primeiros são pintados
// para abrir espaço e `complete` vira false (a lista deixa de descrever a linha inteira).
#define R_ROW_RUN_CAPACITY 64

typedef struct R_RowRuns {
    i32 count;
    bool complete;
    R_Run runs[R_ROW_RUN_CAPACITY];
} R_RowRuns;

static void r_row_runs_paint(const R_RowRuns *runs, u32 *pixels, const R_BoxPaint *paint)
{
    for (i32 i = 0; i < runs->count; i++) {
        r_box_span(pixels + runs->runs[i].x0, paint, &runs->runs[i]);
    }
}

// Acrescenta um trecho. Alfas zero não geram trecho (o pixel não é tocado); vizinhos com os
// mesmos alfas viram um só.
static void r_row_runs_push(R_RowRuns *runs, R_Run run, u32 *pixels, const R_BoxPaint *paint)
{
    if (run.fill_alpha == 0 && run.border_alpha == 0) {
        return;
    }
    if (runs->count > 0) {
        R_Run *last = &runs->runs[runs->count - 1];
        if (last->x1 == run.x0 && last->fill_alpha == run.fill_alpha &&
            last->border_alpha == run.border_alpha) {
            last->x1 = run.x1;
            return;
        }
    }
    if (runs->count == R_ROW_RUN_CAPACITY) {
        r_row_runs_paint(runs, pixels, paint);
        runs->count = 0;
        runs->complete = false;
    }
    runs->runs[runs->count++] = run;
}

// O que r_draw_box sabe de uma caixa durante a execução.
typedef struct R_BoxRaster {
    R_BoxPaint paint;
    R_Shape outer;
    R_Shape inner; // contorno interno da borda, se has_inner
    bool has_inner;
    RectI area; // pixels da caixa dentro do recorte
} R_BoxRaster;

#define R_ROW_CUT_COUNT 10

// Satura os cortes em [lo, hi] e os ordena (inserção: são só R_ROW_CUT_COUNT).
static void r_row_cuts_sort(i32 cuts[static R_ROW_CUT_COUNT], i32 lo, i32 hi)
{
    for (i32 i = 0; i < R_ROW_CUT_COUNT; i++) {
        i32 value = CLAMP(cuts[i], lo, hi);
        i32 j = i;
        for (; j > 0 && cuts[j - 1] > value; j--) {
            cuts[j] = cuts[j - 1];
        }
        cuts[j] = value;
    }
}

// Calcula os trechos da linha py e os pinta em `pixels` (a linha do alvo). No fim, `runs`
// tem os trechos da linha, inteiros se `complete`.
static void r_box_row(const R_BoxRaster *raster, i32 py, u32 *pixels, R_RowRuns *runs)
{
    const R_Shape *outer = &raster->outer;
    const R_Shape *inner = &raster->inner;
    const R_BoxPaint *paint = &raster->paint;
    RectI area = raster->area;
    R_ShapeRow outer_row = r_shape_row(outer, py);
    R_ShapeRow inner_row = {0}; // cobertura 0: o contorno interno não passa por esta linha
    bool row_has_inner = raster->has_inner && py >= inner->pixels.y0 && py < inner->pixels.y1;

    // A linha se divide nos pontos onde algum contorno muda de natureza (zero, conta por
    // pixel ou constante). Entre dois cortes vizinhos nada muda. Os cortes começam na ordem
    // em que costumam aparecer, para a ordenação quase não mover nada; sem contorno interno,
    // as posições dele repetem um corte vizinho (trechos vazios).
    i32 split = outer_row.flat_x0;
    i32 cuts[R_ROW_CUT_COUNT] = {
        area.x0, outer_row.zero_x0, outer_row.flat_x0, split,   split, split,
        split,   outer_row.flat_x1, outer_row.zero_x1, area.x1,
    };
    if (row_has_inner) {
        inner_row = r_shape_row(inner, py);
        cuts[3] = inner_row.zero_x0;
        cuts[4] = inner_row.flat_x0;
        cuts[5] = inner_row.flat_x1;
        cuts[6] = inner_row.zero_x1;
    }
    r_row_cuts_sort(cuts, area.x0, area.x1);

    runs->count = 0;
    runs->complete = true;
    for (i32 k = 0; k + 1 < R_ROW_CUT_COUNT; k++) {
        i32 x0 = cuts[k];
        i32 x1 = cuts[k + 1];
        if (x0 == x1) {
            continue;
        }
        if (x0 < outer_row.zero_x0 || x0 >= outer_row.zero_x1) {
            continue; // fora do contorno externo: nem preenchimento nem borda
        }
        bool outer_flat = x0 >= outer_row.flat_x0 && x0 < outer_row.flat_x1;
        bool inner_flat = row_has_inner && x0 >= inner_row.flat_x0 && x0 < inner_row.flat_x1;
        bool inner_zero = !row_has_inner || x0 < inner_row.zero_x0 || x0 >= inner_row.zero_x1;
        if (outer_flat && (inner_flat || inner_zero)) {
            f32 inner_cover = inner_flat ? inner_row.cover : 0.0f;
            r_row_runs_push(runs, r_box_run(paint, x0, x1, outer_row.cover, inner_cover), pixels,
                            paint);
            continue;
        }
        for (i32 px = x0; px < x1; px++) {
            f32 outer_coverage = r_shape_coverage(outer, &outer_row, px);
            f32 inner_coverage = row_has_inner ? r_shape_coverage(inner, &inner_row, px) : 0.0f;
            r_row_runs_push(runs, r_box_run(paint, px, px + 1, outer_coverage, inner_coverage),
                            pixels, paint);
        }
    }
    r_row_runs_paint(runs, pixels, paint);
}

static void r_draw_box(const Bitmap *target, RectI clip, const R_Box *box)
{
    R_BoxRaster raster = {
        .paint = r_box_paint(box),
        .outer = r_shape_make(box->rect, box->radius),
    };
    raster.has_inner = r_box_inner_shape(box, &raster.inner);
    raster.area = recti_intersect(raster.outer.pixels, clip);

    // Linhas do meio: os mesmos trechos em todas (ver o comentário da seção).
    i32 band_y0 = 0;
    i32 band_y1 = 0;
    r_shape_flat_rows(&raster.outer, &band_y0, &band_y1);
    if (raster.has_inner) {
        i32 inner_y0 = 0;
        i32 inner_y1 = 0;
        r_shape_flat_rows(&raster.inner, &inner_y0, &inner_y1);
        band_y0 = MAX(band_y0, inner_y0);
        band_y1 = MIN(band_y1, inner_y1);
    }

    R_RowRuns runs; // só os `count` primeiros trechos valem: zerar o resto seria desperdício
    runs.count = 0;
    runs.complete = false;
    bool band_ready = false;
    for (i32 py = raster.area.y0; py < raster.area.y1; py++) {
        u32 *pixels = r_row(target, py);
        bool in_band = py >= band_y0 && py < band_y1;
        if (in_band && band_ready) {
            r_row_runs_paint(&runs, pixels, &raster.paint);
            continue;
        }
        r_box_row(&raster, py, pixels, &runs);
        band_ready = in_band && runs.complete;
    }
}

// Saneia uma caixa recebida: false se ela não desenha nada (NaN, vazia ou invertida,
// transparente). Infinitos e coordenadas enormes são saturados em ±R_COORD_LIMIT; raios e
// border_width negativos ou NaN viram 0 e ficam limitados à metade do menor lado.
static bool r_box_sanitize(const R_Box *box, R_Box *out)
{
    if (r_rect_has_nan(box->rect)) {
        return false;
    }
    Rect rect = {r_coord(box->rect.x0), r_coord(box->rect.y0), r_coord(box->rect.x1),
                 r_coord(box->rect.y1)};
    if (rect_is_empty(rect)) {
        return false;
    }
    f32 half = 0.5f * MIN(rect_width(rect), rect_height(rect));
    f32 border_width =
        color_a(box->border_color) != 0 ? r_clamp(box->border_width, 0.0f, half) : 0.0f;
    if (color_a(box->fill) == 0 && border_width <= 0.0f) {
        return false;
    }
    *out = (R_Box) {
        .rect = rect,
        .fill = box->fill,
        .border_color = border_width > 0.0f ? box->border_color : 0,
        .border_width = border_width,
        .radius =
            {
                r_clamp(box->radius.top_left, 0.0f, half),
                r_clamp(box->radius.top_right, 0.0f, half),
                r_clamp(box->radius.bottom_right, 0.0f, half),
                r_clamp(box->radius.bottom_left, 0.0f, half),
            },
    };
    return true;
}

// ---- Máscaras ----------------------------------------------------------------------

// Parte visível da máscara dentro de `clip` (em i64: x + width pode passar de INT32_MAX).
static bool r_mask_visible(const R_MaskCommand *mask, RectI clip, RectI *visible)
{
    i64 x0 = MAX((i64) mask->x, (i64) clip.x0);
    i64 y0 = MAX((i64) mask->y, (i64) clip.y0);
    i64 x1 = MIN((i64) mask->x + mask->width, (i64) clip.x1);
    i64 y1 = MIN((i64) mask->y + mask->height, (i64) clip.y1);
    if (x0 >= x1 || y0 >= y1) {
        return false;
    }
    // Dentro do recorte, que cabe no alvo: tudo cabe em i32.
    *visible = (RectI) {(i32) x0, (i32) y0, (i32) x1, (i32) y1};
    return true;
}

// Uma linha de máscara: alfa = cobertura × alfa da cor, misturado como em r_blend.
// Cobertura zero não toca o pixel no laço escalar; no SSE2, um grupo de 4 coberturas zero é
// pulado e, num grupo misto, o pixel de cobertura zero é regravado com o mesmo valor.
static void r_mask_row(u32 *pixels, const u8 *coverage, i32 count, u32 rgb, u32 alpha)
{
    i32 i = 0;
#if R_SSE2
    if (count >= 4) {
        __m128i zero = _mm_setzero_si128();
        __m128i source = r_sse2_channels(rgb);
        __m128i color_alpha = _mm_set1_epi16((i16) alpha);
        __m128i rgb_mask = _mm_set1_epi32(0x00FFFFFF);
        __m128i k128 = _mm_set1_epi16(128);
        __m128i k255 = _mm_set1_epi16(255);
        __m128i solid = _mm_set1_epi32((int) rgb);
        for (; i + 4 <= count; i += 4) {
            __m128i group = _mm_loadu_si32(coverage + i);
            u32 bits = (u32) _mm_cvtsi128_si32(group);
            if (bits == 0) {
                continue;
            }
            if (bits == 0xFFFFFFFFu && alpha == 255) {
                _mm_storeu_si128((__m128i *) (pixels + i), solid);
                continue;
            }
            // α de cada pixel em 16 bits; com cor translúcida, round(cobertura·α / 255).
            __m128i a = _mm_unpacklo_epi8(group, zero);
            if (alpha != 255) {
                a = r_sse2_div255(_mm_add_epi16(_mm_mullo_epi16(a, color_alpha), k128));
            }
            __m128i pairs = _mm_unpacklo_epi16(a, a);            // a0 a0 a1 a1 a2 a2 a3 a3
            __m128i alpha_lo = _mm_unpacklo_epi32(pairs, pairs); // a0 ×4, a1 ×4
            __m128i alpha_hi = _mm_unpackhi_epi32(pairs, pairs); // a2 ×4, a3 ×4
            __m128i dst = _mm_loadu_si128((const __m128i *) (pixels + i));
            __m128i lo = _mm_add_epi16(
                _mm_mullo_epi16(source, alpha_lo),
                _mm_mullo_epi16(_mm_unpacklo_epi8(dst, zero), _mm_sub_epi16(k255, alpha_lo)));
            __m128i hi = _mm_add_epi16(
                _mm_mullo_epi16(source, alpha_hi),
                _mm_mullo_epi16(_mm_unpackhi_epi8(dst, zero), _mm_sub_epi16(k255, alpha_hi)));
            lo = r_sse2_div255(_mm_add_epi16(lo, k128));
            hi = r_sse2_div255(_mm_add_epi16(hi, k128));
            __m128i result = _mm_and_si128(_mm_packus_epi16(lo, hi), rgb_mask);
            _mm_storeu_si128((__m128i *) (pixels + i), result);
        }
    }
#endif
    if (alpha == 255) {
        for (; i < count; i++) {
            u32 c = coverage[i];
            if (c == 255) {
                pixels[i] = rgb;
            } else if (c != 0) {
                pixels[i] = r_blend(pixels[i], rgb, c);
            }
        }
        return;
    }
    for (; i < count; i++) {
        u32 a = r_mul255(coverage[i], alpha);
        if (a != 0) {
            pixels[i] = r_blend(pixels[i], rgb, a);
        }
    }
}

// A cor que a fonte `rgb` e o fundo `dst` dão juntos na mistura `blend` (SCREEN ou MULTIPLY),
// canal a canal, arredondada como r_mul255.
static inline u32 r_blend_mode_color(u32 dst, u32 rgb, R_Blend blend)
{
    u32 out = 0;
    for (u32 shift = 0; shift < 24; shift += 8) {
        u32 d = (dst >> shift) & 0xFFu;
        u32 s = (rgb >> shift) & 0xFFu;
        u32 c = blend == R_BLEND_SCREEN ? 255u - r_mul255(255u - d, 255u - s) : r_mul255(d, s);
        out |= c << shift;
    }
    return out;
}

// Uma linha de máscara numa mistura que não é OVER (o marca-texto): a cor da mistura
// (r_blend_mode_color) entra com alfa = cobertura × alfa da cor, como em r_mask_row. No SSE2,
// grupos de 4 (um grupo de coberturas zero é pulado; num grupo misto, o pixel de cobertura zero sai
// igual: α = 0 devolve o destino exato), com as mesmas contas do escalar, que faz o resto.
static void r_mask_row_mode(u32 *pixels, const u8 *coverage, i32 count, u32 rgb, u32 alpha,
                            R_Blend blend)
{
    i32 i = 0;
#if R_SSE2
    if (count >= 4) {
        __m128i zero = _mm_setzero_si128();
        __m128i k128 = _mm_set1_epi16(128);
        __m128i k255 = _mm_set1_epi16(255);
        __m128i source = r_sse2_channels(rgb);
        __m128i source_inverse = _mm_sub_epi16(k255, source);
        __m128i color_alpha = _mm_set1_epi16((i16) alpha);
        __m128i rgb_mask = _mm_set1_epi32(0x00FFFFFF);
        bool screen = blend == R_BLEND_SCREEN;
        for (; i + 4 <= count; i += 4) {
            __m128i group = _mm_loadu_si32(coverage + i);
            if (_mm_cvtsi128_si32(group) == 0) {
                continue;
            }
            __m128i a = _mm_unpacklo_epi8(group, zero);
            if (alpha != 255) {
                a = r_sse2_div255(_mm_add_epi16(_mm_mullo_epi16(a, color_alpha), k128));
            }
            __m128i pairs = _mm_unpacklo_epi16(a, a);
            __m128i alpha_lo = _mm_unpacklo_epi32(pairs, pairs);
            __m128i alpha_hi = _mm_unpackhi_epi32(pairs, pairs);
            __m128i dst = _mm_loadu_si128((const __m128i *) (pixels + i));
            __m128i dst_lo = _mm_unpacklo_epi8(dst, zero);
            __m128i dst_hi = _mm_unpackhi_epi8(dst, zero);
            // A cor da mistura por canal: na tela, 255 − (255 − d)(255 − s)/255; na
            // multiplicação, d·s/255 (os dois arredondados como r_mul255).
            __m128i mixed_lo;
            __m128i mixed_hi;
            if (screen) {
                mixed_lo = _mm_sub_epi16(
                    k255, r_sse2_div255(_mm_add_epi16(
                              _mm_mullo_epi16(_mm_sub_epi16(k255, dst_lo), source_inverse), k128)));
                mixed_hi = _mm_sub_epi16(
                    k255, r_sse2_div255(_mm_add_epi16(
                              _mm_mullo_epi16(_mm_sub_epi16(k255, dst_hi), source_inverse), k128)));
            } else {
                mixed_lo = r_sse2_div255(_mm_add_epi16(_mm_mullo_epi16(dst_lo, source), k128));
                mixed_hi = r_sse2_div255(_mm_add_epi16(_mm_mullo_epi16(dst_hi, source), k128));
            }
            __m128i lo = _mm_add_epi16(_mm_mullo_epi16(mixed_lo, alpha_lo),
                                       _mm_mullo_epi16(dst_lo, _mm_sub_epi16(k255, alpha_lo)));
            __m128i hi = _mm_add_epi16(_mm_mullo_epi16(mixed_hi, alpha_hi),
                                       _mm_mullo_epi16(dst_hi, _mm_sub_epi16(k255, alpha_hi)));
            lo = r_sse2_div255(_mm_add_epi16(lo, k128));
            hi = r_sse2_div255(_mm_add_epi16(hi, k128));
            __m128i result = _mm_and_si128(_mm_packus_epi16(lo, hi), rgb_mask);
            _mm_storeu_si128((__m128i *) (pixels + i), result);
        }
    }
#endif
    for (; i < count; i++) {
        u32 a = alpha == 255 ? coverage[i] : r_mul255(coverage[i], alpha);
        if (a == 0) {
            continue;
        }
        u32 mixed = r_blend_mode_color(pixels[i] & 0x00FFFFFFu, rgb, blend);
        pixels[i] = a == 255 ? mixed : r_blend(pixels[i], mixed, a);
    }
}

static void r_draw_mask(const Bitmap *target, RectI clip, const R_MaskCommand *mask)
{
    RectI visible;
    if (!r_mask_visible(mask, clip, &visible)) {
        return;
    }
    u32 rgb = mask->color & 0x00FFFFFFu;
    u32 alpha = color_a(mask->color);
    i32 count = recti_width(visible);
    // Os deslocamentos ficam em [0, width) e [0, height): não estouram.
    i32 source_x = visible.x0 - mask->x;
    for (i32 y = visible.y0; y < visible.y1; y++) {
        const u8 *coverage = mask->coverage + (i64) (y - mask->y) * mask->stride + source_x;
        if (mask->blend == R_BLEND_OVER) {
            r_mask_row(r_row(target, y) + visible.x0, coverage, count, rgb, alpha);
        } else {
            r_mask_row_mode(r_row(target, y) + visible.x0, coverage, count, rgb, alpha,
                            mask->blend);
        }
    }
}

// ---- Imagens -----------------------------------------------------------------------
// Cobertura dos cantos pela mesma conta das caixas (R_Shape): o retângulo da imagem é inteiro,
// então longe dos arcos a cobertura é exatamente 1 e a linha é copiada (opaca) ou misturada
// pixel a pixel pelo alfa da imagem. A tinta (r_image_tint) entra no mesmo pixel, com a mesma
// cobertura: é a conta de uma caixa com o retângulo e os cantos da imagem pintada por cima.

// Um pixel da imagem com cobertura `coverage` (0..255) e opacidade de grupo `alpha` (0..255).
static inline u32 r_image_pixel(u32 dst, u32 src, u32 coverage, u32 alpha)
{
    u32 a = r_mul255(r_mul255(src >> 24u, coverage), alpha);
    if (a == 255) {
        return src & 0x00FFFFFFu;
    }
    return a == 0 ? dst : r_blend(dst, src & 0x00FFFFFFu, a);
}

// O pixel da imagem com cobertura `coverage` e, por cima, a tinta (`tint_alpha` 0: nenhuma) com a
// mesma cobertura: a conta de r_box_run para uma caixa com o retângulo e os cantos da imagem.
static inline u32 r_image_tinted_pixel(u32 dst, u32 src, u32 coverage, u32 alpha, u32 tint_rgb,
                                       u32 tint_alpha)
{
    u32 under = r_image_pixel(dst, src, coverage, alpha);
    return tint_alpha == 0 ? under : r_blend(under, tint_rgb, r_mul255(coverage, tint_alpha));
}

static void r_draw_image(const Bitmap *target, RectI clip, const R_ImageCommand *image)
{
    RectI area = {image->x, image->y, image->x + image->width, image->y + image->height};
    RectI visible = recti_intersect(area, clip);
    if (recti_is_empty(visible)) {
        return;
    }
    R_Shape shape = r_shape_make(
        (Rect) {(f32) area.x0, (f32) area.y0, (f32) area.x1, (f32) area.y1}, image->radius);
    bool copy = image->opaque && image->alpha == 255;
    u32 alpha = image->alpha;
    u32 tint_rgb = image->tint & 0x00FFFFFFu;
    u32 tint_alpha = color_a(image->tint);
    i32 count = recti_width(visible);
    for (i32 y = visible.y0; y < visible.y1; y++) {
        R_ShapeRow row = r_shape_row(&shape, y);
        // As linhas da imagem e do alvo a partir da coluna visible.x0: os índices i ficam em
        // [0, count), dentro das duas (nenhum ponteiro antes do começo da imagem).
        const u32 *src =
            image->pixels + (i64) (y - image->y) * image->stride + (visible.x0 - image->x);
        u32 *dst = r_row(target, y) + visible.x0;
        // Colunas de cobertura cheia: [flat0, flat1), relativas a visible.x0; as outras passam
        // pela conta do arco.
        i32 flat0 = CLAMP(row.flat_x0, visible.x0, visible.x1) - visible.x0;
        i32 flat1 = CLAMP(row.flat_x1, visible.x0 + flat0, visible.x1) - visible.x0;
        for (i32 i = 0; i < flat0; i++) {
            u32 coverage = r_coverage_u8(r_shape_coverage(&shape, &row, visible.x0 + i));
            dst[i] = r_image_tinted_pixel(dst[i], src[i], coverage, alpha, tint_rgb, tint_alpha);
        }
        if (copy && tint_alpha == 0) {
            for (i32 i = flat0; i < flat1; i++) {
                dst[i] = src[i] & 0x00FFFFFFu;
            }
        } else if (copy) {
            // Opaca: o pixel da imagem com a tinta por cima, numa passada (o vidro).
            r_span_blend_over(dst + flat0, src + flat0, flat1 - flat0, tint_rgb, tint_alpha);
        } else {
            for (i32 i = flat0; i < flat1; i++) {
                dst[i] = r_image_tinted_pixel(dst[i], src[i], 255, alpha, tint_rgb, tint_alpha);
            }
        }
        for (i32 i = flat1; i < count; i++) {
            u32 coverage = r_coverage_u8(r_shape_coverage(&shape, &row, visible.x0 + i));
            dst[i] = r_image_tinted_pixel(dst[i], src[i], coverage, alpha, tint_rgb, tint_alpha);
        }
    }
}

// Os pesos de um eixo da reamostragem: para cada pixel novo, os de origem [first, first + count)
// e os pesos deles (somam 1), em `weights` a partir de `offset`.
typedef struct R_Taps {
    i32 *first;
    i32 *count;
    i32 *offset;
    f32 *weights;
    i32 max_count;
} R_Taps;

// Trecho [c0, c1) de um eixo de `source_size` pixels para `out_size` pixels: por área na
// redução (cada pixel novo cobre `step` pixels de origem), bilinear na ampliação (centros
// alinhados), sem sair do trecho.
static R_Taps r_resample_taps(Arena *arena, f32 c0, f32 c1, i32 out_size)
{
    f32 step = (c1 - c0) / (f32) out_size;
    i32 lo = (i32) floorf(c0);
    i32 hi = (i32) ceilf(c1) - 1;
    i32 max_count = step > 1.0f ? (i32) ceilf(step) + 1 : 2;
    R_Taps taps = {
        .first = PUSH_ARRAY_NO_ZERO(arena, i32, out_size),
        .count = PUSH_ARRAY_NO_ZERO(arena, i32, out_size),
        .offset = PUSH_ARRAY_NO_ZERO(arena, i32, out_size),
        .weights = PUSH_ARRAY(arena, f32, (u64) out_size * (u64) max_count),
        .max_count = max_count,
    };
    for (i32 i = 0; i < out_size; i++) {
        f32 *w = taps.weights + (i64) i * max_count;
        taps.offset[i] = i * max_count;
        i32 count = 0;
        if (step > 1.0f) {
            f32 a = c0 + (f32) i * step;
            f32 b = i + 1 == out_size ? c1 : c0 + (f32) (i + 1) * step;
            i32 j0 = MAX(lo, (i32) floorf(a));
            i32 j1 = MIN(hi, (i32) ceilf(b) - 1);
            taps.first[i] = j0;
            for (i32 j = j0; j <= j1 && count < max_count; j++) {
                w[count++] = MAX(0.0f, MIN(b, (f32) (j + 1)) - MAX(a, (f32) j));
            }
        } else {
            // Centro do pixel novo em coordenadas de origem, menos meio pixel: entre os centros
            // de j0 e j0 + 1.
            f32 t = c0 + ((f32) i + 0.5f) * step - 0.5f;
            f32 j0f = floorf(t);
            f32 frac = t - j0f;
            i32 j0 = (i32) j0f;
            i32 a = CLAMP(j0, lo, hi);
            i32 b = CLAMP(j0 + 1, lo, hi);
            taps.first[i] = a;
            if (a == b) {
                w[count++] = 1.0f;
            } else {
                w[count++] = 1.0f - frac;
                w[count++] = frac;
            }
        }
        f32 sum = 0.0f;
        for (i32 k = 0; k < count; k++) {
            sum += w[k];
        }
        for (i32 k = 0; k < count && sum > 0.0f; k++) {
            w[k] /= sum;
        }
        taps.count[i] = count;
    }
    return taps;
}

Bitmap r_image_resample(Arena *arena, Bitmap source, Rect crop, i32 width, i32 height)
{
    ASSERT(arena != nullptr && width > 0 && height > 0);
    ASSERT(source.pixels != nullptr && source.width > 0 && source.height > 0 &&
           source.stride >= source.width);
    // O trecho é conferido em f32, exato só até 2^24: os decodificadores param muito antes (16 384
    // por lado no PNG), e uma imagem maior seria lida além do fim.
    ASSERT((u32) source.width <= (1u << 24u) && (u32) source.height <= (1u << 24u));
    Rect bounds = {0.0f, 0.0f, (f32) source.width, (f32) source.height};
    ASSERT(!r_rect_has_nan(crop));
    crop = rect_intersect(crop, bounds);
    ASSERT(!rect_is_empty(crop) && "trecho vazio na reamostragem");

    Bitmap out = {
        .pixels = PUSH_ARRAY_NO_ZERO(arena, u32, (u64) width * (u64) height),
        .width = width,
        .height = height,
        .stride = width,
    };
    TempArena scratch = scratch_begin(&arena, 1);
    R_Taps tx = r_resample_taps(scratch.arena, crop.x0, crop.x1, width);
    R_Taps ty = r_resample_taps(scratch.arena, crop.y0, crop.y1, height);
    i32 row0 = (i32) floorf(crop.y0);
    i32 rows = (i32) ceilf(crop.y1) - row0;
    // Passo horizontal: cada linha de origem do trecho vira `width` pixels (RGBA pré-
    // multiplicado em f32); o vertical combina essas linhas.
    f32 *mid = PUSH_ARRAY_NO_ZERO(scratch.arena, f32, (u64) rows * (u64) width * 4u);
    for (i32 r = 0; r < rows; r++) {
        const u32 *src = source.pixels + (i64) (row0 + r) * source.stride;
        f32 *line = mid + (i64) r * width * 4;
        for (i32 x = 0; x < width; x++) {
            const f32 *w = tx.weights + tx.offset[x];
            f32 sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (i32 k = 0; k < tx.count[x]; k++) {
                u32 p = src[tx.first[x] + k];
                f32 a = (f32) (p >> 24u);
                f32 premultiply = a / 255.0f;
                sum[0] += w[k] * ((f32) ((p >> 16u) & 0xFFu) * premultiply);
                sum[1] += w[k] * ((f32) ((p >> 8u) & 0xFFu) * premultiply);
                sum[2] += w[k] * ((f32) (p & 0xFFu) * premultiply);
                sum[3] += w[k] * a;
            }
            for (u32 c = 0; c < 4; c++) {
                line[x * 4 + (i32) c] = sum[c];
            }
        }
    }
    for (i32 y = 0; y < height; y++) {
        const f32 *w = ty.weights + ty.offset[y];
        u32 *dst = out.pixels + (i64) y * width;
        for (i32 x = 0; x < width; x++) {
            f32 sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (i32 k = 0; k < ty.count[y]; k++) {
                const f32 *p = mid + ((i64) (ty.first[y] - row0 + k) * width + x) * 4;
                for (u32 c = 0; c < 4; c++) {
                    sum[c] += w[k] * p[c];
                }
            }
            f32 alpha = r_clamp(sum[3], 0.0f, 255.0f);
            u32 a8 = (u32) (alpha + 0.5f);
            u32 rgb = 0;
            if (a8 > 0) {
                f32 unpremultiply = 255.0f / alpha;
                for (u32 c = 0; c < 3; c++) {
                    f32 v = r_clamp(sum[c] * unpremultiply, 0.0f, 255.0f);
                    rgb = (rgb << 8u) | (u32) (v + 0.5f);
                }
            }
            dst[x] = a8 << 24u | rgb;
        }
    }
    scratch_end(scratch);
    return out;
}

// ---- Ampliação em ponto fixo (r_image_enlarge) --------------------------------------------
//
// A geometria da ampliação de r_image_resample (centros alinhados: o pixel novo i fica em
// t = (i + 0.5)·S/D − 0.5 da origem, entre os vizinhos floor(t) e floor(t) + 1, presos às
// bordas), com o peso do segundo vizinho arredondado para 1/256. Os canais (B, G, R e A, os bytes
// de cada u32) andam em 16 bits: a linha horizontal guarda (p·(256 − w) + q·w + 1) >> 1 ≤ 32640
// (o bit perdido vale 1/512 de nível), e a vertical dá (h·(256 − w) + k·w + 2^14) >> 15 ≤ 255.
// Tudo inteiro: igual em qualquer sistema, com SSE2 ou sem. As linhas horizontais ficam numa
// janela de duas (as de origem só avançam).

typedef struct R_EnlargeTap {
    i32 first;  // o vizinho de baixo (ou da esquerda)
    i32 second; // o de cima, preso à borda; igual a first com o peso 0
    u32 weight; // do segundo, em 1/256: [0, 255]
} R_EnlargeTap;

static void r_enlarge_taps(R_EnlargeTap *taps, i32 source, i32 dest)
{
    i64 den = 2 * (i64) dest;
    for (i32 i = 0; i < dest; i++) {
        // t = num / den, com num = (2i + 1)·S − D; floor e resto sem divisão de negativos.
        i64 num = (2 * (i64) i + 1) * source - dest;
        i64 shifted = num + den; // num ≥ −D > −den: shifted > 0
        i64 floor_t = shifted / den - 1;
        i64 rest = shifted % den;               // [0, den)
        i64 weight = (rest * 256 + dest) / den; // round(rest / den · 256), em [0, 256]
        if (weight == 256) {
            floor_t++;
            weight = 0;
        }
        i32 first = (i32) CLAMP(floor_t, 0, (i64) source - 1);
        i32 second = (i32) CLAMP(floor_t + 1, 0, (i64) source - 1);
        taps[i] = (R_EnlargeTap) {first, second, first == second ? 0u : (u32) weight};
    }
}

// A linha de origem `src` ampliada na horizontal: 4 canais por pixel de destino, cada um
// (p·(256 − w) + q·w + 1) >> 1 ≤ 32640 (cabe em 16 bits com sinal, para a passada vertical).
static void r_enlarge_row(u16 *restrict out, const u32 *restrict src, const R_EnlargeTap *taps,
                          i32 dest)
{
    const u8 *bytes = (const u8 *) src;
    for (i32 x = 0; x < dest; x++) {
        const u8 *p = bytes + (i64) taps[x].first * 4;
        const u8 *q = bytes + (i64) taps[x].second * 4;
        u32 w = taps[x].weight;
        u32 v = 256u - w;
        for (u32 c = 0; c < 4; c++) {
            out[(i64) x * 4 + c] = (u16) ((p[c] * v + q[c] * w + 1u) >> 1u);
        }
    }
}

// Uma linha de destino: as duas linhas horizontais misturadas na vertical, canal a canal:
// (h·(256 − w) + k·w + 2^14) >> 15 ≤ 255.
static void r_enlarge_blend(u8 *restrict out, const u16 *restrict lo, const u16 *restrict hi,
                            u64 count, u32 w)
{
    u32 v = 256u - w;
    u64 i = 0;
#if R_SSE2
    // Os pares (h, k) intercalados, vezes (v, w) e somados de dois em dois (_mm_madd_epi16: os
    // valores cabem em 16 bits com sinal e a soma, ≤ 32640·256, em 32).
    __m128i weights = _mm_set1_epi32((i32) (v | w << 16u));
    __m128i half = _mm_set1_epi32(16384); // 2^14: o arredondamento do >> 15
    for (; i + 16 <= count; i += 16) {
        __m128i a0 = _mm_loadu_si128((const __m128i *) (lo + i));
        __m128i b0 = _mm_loadu_si128((const __m128i *) (hi + i));
        __m128i a1 = _mm_loadu_si128((const __m128i *) (lo + i + 8));
        __m128i b1 = _mm_loadu_si128((const __m128i *) (hi + i + 8));
        __m128i s0 = _mm_madd_epi16(_mm_unpacklo_epi16(a0, b0), weights);
        __m128i s1 = _mm_madd_epi16(_mm_unpackhi_epi16(a0, b0), weights);
        __m128i s2 = _mm_madd_epi16(_mm_unpacklo_epi16(a1, b1), weights);
        __m128i s3 = _mm_madd_epi16(_mm_unpackhi_epi16(a1, b1), weights);
        s0 = _mm_srli_epi32(_mm_add_epi32(s0, half), 15);
        s1 = _mm_srli_epi32(_mm_add_epi32(s1, half), 15);
        s2 = _mm_srli_epi32(_mm_add_epi32(s2, half), 15);
        s3 = _mm_srli_epi32(_mm_add_epi32(s3, half), 15);
        __m128i bytes = _mm_packus_epi16(_mm_packs_epi32(s0, s1), _mm_packs_epi32(s2, s3));
        _mm_storeu_si128((__m128i *) (out + i), bytes);
    }
#endif
    for (; i < count; i++) {
        out[i] = (u8) (((u32) lo[i] * v + (u32) hi[i] * w + (1u << 14u)) >> 15u);
    }
}

// A janela das linhas de origem ampliadas na horizontal: duas, com a linha que cada uma tem.
typedef struct R_EnlargeRows {
    u16 *rows[2];
    i32 held[2]; // −1: nenhuma
    Bitmap source;
    const R_EnlargeTap *taps;
    i32 width; // de destino
} R_EnlargeRows;

// A linha de origem `index` ampliada; se precisa calcular, não sobrescreve a que tem `keep` (a
// outra de que o pixel precisa).
static const u16 *r_enlarge_fetch(R_EnlargeRows *w, i32 index, i32 keep)
{
    for (u32 k = 0; k < 2; k++) {
        if (w->held[k] == index) {
            return w->rows[k];
        }
    }
    u32 k = w->held[0] == keep ? 1u : 0u;
    r_enlarge_row(w->rows[k], w->source.pixels + (i64) index * w->source.stride, w->taps, w->width);
    w->held[k] = index;
    return w->rows[k];
}

// Uma ampliação dividida em faixas de linhas de destino (r_image_enlarge com executor).
typedef struct R_Enlarge {
    Bitmap dest;
    Bitmap source;
    const R_EnlargeTap *tx;
    const R_EnlargeTap *ty;
    i32 rows;     // por faixa
    u16 *windows; // as duas linhas horizontais de cada faixa, lado a lado
} R_Enlarge;

// As linhas de destino [y0, y1), com a janela de linhas horizontais em `rows` (2 × 4 × largura
// canais: a faixa não aloca, e a thread que a roda fica sem rascunho; render.h, "Trabalho em
// paralelo").
static void r_enlarge_rows(const R_Enlarge *e, i32 y0, i32 y1, u16 *rows)
{
    u64 channels = (u64) e->dest.width * 4u;
    R_EnlargeRows window = {
        .rows = {rows, rows + channels},
        .held = {-1, -1},
        .source = e->source,
        .taps = e->tx,
        .width = e->dest.width,
    };
    for (i32 y = y0; y < y1; y++) {
        const R_EnlargeTap *tap = &e->ty[y];
        // As duas linhas de origem do pixel (iguais quando presas à borda); elas só avançam, então
        // cada linha de origem é ampliada na horizontal uma vez por faixa.
        const u16 *lo = r_enlarge_fetch(&window, tap->first, tap->second);
        const u16 *hi = r_enlarge_fetch(&window, tap->second, tap->first);
        r_enlarge_blend((u8 *) (e->dest.pixels + (i64) y * e->dest.stride), lo, hi, channels,
                        tap->weight);
    }
}

static void r_enlarge_task(void *data, u32 index)
{
    const R_Enlarge *e = data;
    i32 y0 = (i32) index * e->rows;
    u16 *rows = e->windows + (u64) index * 2u * (u64) e->dest.width * 4u;
    r_enlarge_rows(e, y0, MIN(y0 + e->rows, e->dest.height), rows);
}

void r_image_enlarge(Bitmap dest, Bitmap source, const R_Executor *executor)
{
    ASSERT(source.pixels != nullptr && source.width > 0 && source.height > 0 &&
           source.stride >= source.width);
    ASSERT(dest.pixels != nullptr && dest.stride >= dest.width);
    ASSERT(dest.width >= source.width && dest.height >= source.height && "não é ampliação");
    ASSERT(executor == nullptr || (executor->run != nullptr && executor->threads >= 1));
    TempArena scratch = scratch_begin(nullptr, 0);
    R_EnlargeTap *tx = PUSH_ARRAY_NO_ZERO(scratch.arena, R_EnlargeTap, dest.width);
    R_EnlargeTap *ty = PUSH_ARRAY_NO_ZERO(scratch.arena, R_EnlargeTap, dest.height);
    r_enlarge_taps(tx, source.width, dest.width);
    r_enlarge_taps(ty, source.height, dest.height);
    R_Enlarge e = {.dest = dest, .source = source, .tx = tx, .ty = ty};
    u32 count = r_band_split(dest.height, executor, &e.rows);
    e.windows = PUSH_ARRAY_NO_ZERO(scratch.arena, u16, (u64) count * 2u * (u64) dest.width * 4u);
    if (count <= 1 || executor == nullptr) { // sem executor, r_band_split já dá uma faixa só
        r_enlarge_rows(&e, 0, dest.height, e.windows);
    } else {
        executor->run(executor->user, r_enlarge_task, &e, count);
    }
    scratch_end(scratch);
}

// ---- Resumo do quadro ("Quadro igual", render.h) -----------------------------------------
//
// Quatro acumuladores independentes com a rodada do XXH64 (a multiplicação de um não espera a do
// outro): cada palavra de 64 bits entra no próximo deles, em rodízio; um bloco de bytes entra de 32
// em 32 (oito bytes em cada acumulador), o resto em palavras completadas com zeros, e o tamanho no
// fim. Os quatro se juntam pelo finalizador do splitmix64 (hash_u64). Endereços entram no resumo:
// ele só vale dentro do processo e nunca é gravado.

#define R_DIGEST_PRIME1 0x9E3779B185EBCA87ull
#define R_DIGEST_PRIME2 0xC2B2AE3D27D4EB4Full

typedef struct R_Digest {
    u64 lane[4];
    u32 next; // o acumulador da próxima palavra
} R_Digest;

static R_Digest r_digest_begin(void)
{
    return (R_Digest) {
        .lane = {R_DIGEST_PRIME1 + R_DIGEST_PRIME2, R_DIGEST_PRIME2, 0, 0 - R_DIGEST_PRIME1}};
}

static inline u64 r_digest_round(u64 acc, u64 word)
{
    acc += word * R_DIGEST_PRIME2;
    acc = (acc << 31u) | (acc >> 33u);
    return acc * R_DIGEST_PRIME1;
}

static inline void r_digest_word(R_Digest *d, u64 word)
{
    u32 k = d->next++ & 3u;
    d->lane[k] = r_digest_round(d->lane[k], word);
}

static inline u64 r_digest_load(const u8 *p)
{
    u64 word;
    memcpy(&word, p, sizeof(word));
    return word;
}

static void r_digest_bytes(R_Digest *d, const void *data, u64 len)
{
    const u8 *bytes = data;
    u64 i = 0;
    for (; i + 32 <= len; i += 32) {
        d->lane[0] = r_digest_round(d->lane[0], r_digest_load(bytes + i));
        d->lane[1] = r_digest_round(d->lane[1], r_digest_load(bytes + i + 8));
        d->lane[2] = r_digest_round(d->lane[2], r_digest_load(bytes + i + 16));
        d->lane[3] = r_digest_round(d->lane[3], r_digest_load(bytes + i + 24));
    }
    for (; i + 8 <= len; i += 8) {
        r_digest_word(d, r_digest_load(bytes + i));
    }
    if (i < len) {
        u64 tail = 0;
        memcpy(&tail, bytes + i, len - i);
        r_digest_word(d, tail);
    }
    r_digest_word(d, len);
}

// O resumo nunca é 0 (o R_Canvas zerado quer dizer "nada conhecido").
static u64 r_digest_end(const R_Digest *d)
{
    u64 h = hash_u64(d->lane[0]);
    for (u32 k = 1; k < 4; k++) {
        h = hash_u64(h ^ d->lane[k]);
    }
    h = hash_u64(h ^ d->next);
    return h != 0 ? h : 1;
}

static inline u64 r_pack(u32 lo, u32 hi) { return (u64) lo | (u64) hi << 32u; }
static inline u32 r_f32_bits(f32 x)
{
    u32 bits;
    memcpy(&bits, &x, sizeof(bits));
    return bits;
}

static void r_digest_corners(R_Digest *d, R_Corners radius)
{
    r_digest_word(d, r_pack(r_f32_bits(radius.top_left), r_f32_bits(radius.top_right)));
    r_digest_word(d, r_pack(r_f32_bits(radius.bottom_right), r_f32_bits(radius.bottom_left)));
}

// Linhas de `height` × `row_bytes` bytes, `stride_bytes` uma da outra (contíguas: um bloco só).
static void r_digest_rows(R_Digest *d, const void *data, i32 height, u64 row_bytes,
                          u64 stride_bytes)
{
    const u8 *bytes = data;
    if (row_bytes == stride_bytes) {
        r_digest_bytes(d, bytes, row_bytes * (u64) height);
        return;
    }
    for (i32 y = 0; y < height; y++) {
        r_digest_bytes(d, bytes + (u64) y * stride_bytes, row_bytes);
    }
}

static void r_digest_command(R_Digest *d, const R_Command *command)
{
    r_digest_word(d, command->kind);
    r_digest_word(d, r_pack((u32) command->clip.x0, (u32) command->clip.y0));
    r_digest_word(d, r_pack((u32) command->clip.x1, (u32) command->clip.y1));
    switch (command->kind) {
    case R_COMMAND_BOX: {
        const R_Box *box = &command->box;
        r_digest_word(d, r_pack(r_f32_bits(box->rect.x0), r_f32_bits(box->rect.y0)));
        r_digest_word(d, r_pack(r_f32_bits(box->rect.x1), r_f32_bits(box->rect.y1)));
        r_digest_word(d, r_pack(box->fill, box->border_color));
        r_digest_word(d, r_f32_bits(box->border_width));
        r_digest_corners(d, box->radius);
        break;
    }
    case R_COMMAND_MASK: {
        const R_MaskCommand *mask = &command->mask;
        r_digest_word(d, r_pack((u32) mask->x, (u32) mask->y));
        r_digest_word(d, r_pack((u32) mask->width, (u32) mask->height));
        r_digest_word(d, r_pack(mask->color, mask->blend));
        if (mask->id != 0) {
            r_digest_word(d, mask->id);
            r_digest_word(d, (u64) (uintptr_t) mask->coverage);
            r_digest_word(d, (u64) mask->stride);
        } else {
            r_digest_rows(d, mask->coverage, mask->height, (u64) mask->width, (u64) mask->stride);
        }
        break;
    }
    case R_COMMAND_IMAGE: {
        const R_ImageCommand *image = &command->image;
        r_digest_word(d, r_pack((u32) image->x, (u32) image->y));
        r_digest_word(d, r_pack((u32) image->width, (u32) image->height));
        r_digest_corners(d, image->radius);
        r_digest_word(d, r_pack(image->alpha, image->opaque));
        r_digest_word(d, image->tint);
        r_digest_word(d, image->id);
        if (image->id != 0) {
            r_digest_word(d, (u64) (uintptr_t) image->pixels);
            r_digest_word(d, (u64) image->stride);
        } else {
            r_digest_rows(d, image->pixels, image->height, (u64) image->width * sizeof(u32),
                          (u64) image->stride * sizeof(u32));
        }
        break;
    }
    }
}

// ---- API ---------------------------------------------------------------------------

static void r_frame_check(const R_Frame *frame)
{
    ASSERT(frame != nullptr);
    ASSERT(!frame->ended); // o quadro já foi executado por r_end
}

// Um comando novo com o recorte vigente; `touched` são os pixels que ele pode tocar (dentro do
// recorte): um retângulo que contém todo pixel que a forma cobre, mesmo de leve.
static R_Command *r_command_push(R_Frame *frame, R_CommandKind kind, RectI touched)
{
    R_CommandBlock *block = frame->last_block;
    if (block == nullptr || block->count == R_COMMAND_BLOCK_CAPACITY) {
        R_CommandBlock *fresh = PUSH_ARRAY_NO_ZERO(frame->arena, R_CommandBlock, 1);
        fresh->next = nullptr;
        fresh->count = 0;
        if (block == nullptr) {
            frame->first_block = fresh;
        } else {
            block->next = fresh;
        }
        frame->last_block = fresh;
        block = fresh;
    }
    R_Command *command = &block->commands[block->count++];
    command->kind = kind;
    command->clip = frame->clip;
    command->touched = touched;
    frame->command_count++;
    return command;
}

R_Frame *r_begin(Arena *arena, Bitmap target, Color clear)
{
    ASSERT(arena != nullptr);
    ASSERT(target.width >= 0 && target.height >= 0 && target.stride >= target.width);
    ASSERT(target.pixels != nullptr || target.width == 0 || target.height == 0);
    R_Frame *frame = PUSH_STRUCT(arena, R_Frame);
    frame->arena = arena;
    frame->target = target;
    frame->clear_rgb = clear & 0x00FFFFFFu;
    frame->clip = (RectI) {0, 0, target.width, target.height};
    frame->alpha = 255;
    return frame;
}

void r_push_clip(R_Frame *frame, Rect clip)
{
    r_frame_check(frame);
    ASSERT(frame->clip_depth < R_MAX_CLIP_DEPTH);
    frame->clip_stack[frame->clip_depth++] = frame->clip;
    // Um recorte com NaN não delimita área nenhuma: a área desenhável fica vazia.
    RectI rounded = {0};
    if (!r_rect_has_nan(clip)) {
        rounded = r_rect_pixels(
            (Rect) {r_coord(clip.x0), r_coord(clip.y0), r_coord(clip.x1), r_coord(clip.y1)});
    }
    frame->clip = recti_intersect(frame->clip, rounded);
}

void r_pop_clip(R_Frame *frame)
{
    r_frame_check(frame);
    ASSERT(frame->clip_depth > 0); // r_pop_clip sem o r_push_clip correspondente
    frame->clip = frame->clip_stack[--frame->clip_depth];
}

void r_push_alpha(R_Frame *frame, f32 alpha)
{
    r_frame_check(frame);
    ASSERT(frame->alpha_depth < R_MAX_ALPHA_DEPTH);
    frame->alpha_stack[frame->alpha_depth++] = frame->alpha;
    frame->alpha = r_mul255(frame->alpha, r_coverage_u8(alpha)); // r_clamp01: NaN vira 0
}

void r_pop_alpha(R_Frame *frame)
{
    r_frame_check(frame);
    ASSERT(frame->alpha_depth > 0); // r_pop_alpha sem o r_push_alpha correspondente
    frame->alpha = frame->alpha_stack[--frame->alpha_depth];
}

// A cor com o alfa multiplicado pela opacidade de grupo em vigor.
static Color r_group_color(const R_Frame *frame, Color color)
{
    if (frame->alpha == 255) {
        return color;
    }
    return (color & 0x00FFFFFFu) | r_mul255(color_a(color), frame->alpha) << 24u;
}

void r_box(R_Frame *frame, const R_Box *box)
{
    r_frame_check(frame);
    ASSERT(box != nullptr);
    R_Box grouped = *box;
    grouped.fill = r_group_color(frame, box->fill);
    grouped.border_color = r_group_color(frame, box->border_color);
    R_Box clean;
    if (!r_box_sanitize(&grouped, &clean)) {
        return;
    }
    RectI touched = recti_intersect(r_rect_pixels(clean.rect), frame->clip);
    if (recti_is_empty(touched)) {
        return;
    }
    R_Command *command = r_command_push(frame, R_COMMAND_BOX, touched);
    command->box = clean;
}

void r_rect(R_Frame *frame, Rect rect, Color color)
{
    r_box(frame, &(R_Box) {.rect = rect, .fill = color});
}

void r_mask(R_Frame *frame, i32 x, i32 y, const u8 *coverage, i32 width, i32 height, i32 stride,
            Color color)
{
    r_mask_blend(
        frame, x, y,
        (R_Mask) {.coverage = coverage, .width = width, .height = height, .stride = stride}, color,
        R_BLEND_OVER);
}

void r_mask_blend(R_Frame *frame, i32 x, i32 y, R_Mask source, Color color, R_Blend blend)
{
    r_frame_check(frame);
    ASSERT(source.width >= 0 && source.height >= 0);
    ASSERT(blend <= R_BLEND_MULTIPLY);
    color = r_group_color(frame, color);
    if (source.width == 0 || source.height == 0 || color_a(color) == 0) {
        return;
    }
    ASSERT(source.coverage != nullptr && source.stride >= source.width);
    R_MaskCommand mask = {source.coverage, x,     y,     source.width, source.height,
                          source.stride,   color, blend, source.id};
    RectI visible;
    if (!r_mask_visible(&mask, frame->clip, &visible)) {
        return;
    }
    r_command_push(frame, R_COMMAND_MASK, visible)->mask = mask;
}

void r_image_tint(R_Frame *frame, i32 x, i32 y, Bitmap image, R_Corners radius, bool opaque,
                  Color tint)
{
    r_frame_check(frame);
    ASSERT(image.width >= 0 && image.height >= 0 && image.stride >= image.width);
    if (image.width == 0 || image.height == 0 || frame->alpha == 0) {
        return;
    }
    ASSERT(image.pixels != nullptr);
    // As pontas saturadas em i32: uma imagem que sairia dele está fora do recorte (o alvo cabe em
    // i32) e não desenha nada.
    RectI area = {x, y, (i32) MIN((i64) x + image.width, (i64) INT32_MAX),
                  (i32) MIN((i64) y + image.height, (i64) INT32_MAX)};
    RectI visible = recti_intersect(area, frame->clip);
    if (recti_is_empty(visible)) {
        return;
    }
    f32 half = 0.5f * (f32) MIN(image.width, image.height);
    tint = r_group_color(frame, tint);
    R_ImageCommand command = {
        .pixels = image.pixels,
        .id = image.id,
        .x = x,
        .y = y,
        .width = image.width,
        .height = image.height,
        .stride = image.stride,
        .radius =
            {
                r_clamp(radius.top_left, 0.0f, half),
                r_clamp(radius.top_right, 0.0f, half),
                r_clamp(radius.bottom_right, 0.0f, half),
                r_clamp(radius.bottom_left, 0.0f, half),
            },
        .alpha = frame->alpha,
        .tint = color_a(tint) != 0 ? tint : 0,
        .opaque = opaque,
    };
    r_command_push(frame, R_COMMAND_IMAGE, visible)->image = command;
}

void r_image(R_Frame *frame, i32 x, i32 y, Bitmap image, R_Corners radius, bool opaque)
{
    r_image_tint(frame, x, y, image, radius, opaque, 0);
}

// Fecha a gravação do quadro (o R_Frame não pode mais ser usado).
static void r_frame_close(R_Frame *frame)
{
    r_frame_check(frame);
    ASSERT(frame->clip_depth == 0);  // r_push_clip sem o r_pop_clip correspondente
    ASSERT(frame->alpha_depth == 0); // r_push_alpha sem o r_pop_alpha correspondente
    frame->ended = true;
}

static bool r_target_empty(const Bitmap *target)
{
    return target->width <= 0 || target->height <= 0;
}

// O comando escreve cada pixel de `area` com uma cor opaca, sem ler o que havia: uma imagem opaca
// sem cantos e sem opacidade de grupo que cobre a área dentro do próprio recorte (o fundo da
// janela). A tinta por cima não muda isso (mistura sobre o pixel opaco da própria imagem).
static bool r_command_covers(const R_Command *command, RectI area)
{
    if (command->kind != R_COMMAND_IMAGE) {
        return false;
    }
    const R_ImageCommand *image = &command->image;
    const R_Corners *r = &image->radius;
    bool square = r->top_left == 0.0f && r->top_right == 0.0f && r->bottom_right == 0.0f &&
                  r->bottom_left == 0.0f;
    RectI drawn =
        recti_intersect(command->clip, (RectI) {image->x, image->y, image->x + image->width,
                                                image->y + image->height});
    return image->opaque && image->alpha == 255 && square && drawn.x0 <= area.x0 &&
           drawn.y0 <= area.y0 && drawn.x1 >= area.x1 && drawn.y1 >= area.y1;
}

// Pinta a área `area` do alvo: o fundo e, por cima, os comandos que passam por ela, na ordem, cada
// um no próprio recorte cortado à área. Quando o primeiro comando cobre a área com pixels opacos, o
// fundo não é pintado antes (cada pixel seria escrito duas vezes). O valor de um pixel só depende
// dos comandos que o tocam, na ordem, e da geometria deles (nunca de onde a conta começou): pintar
// o alvo em pedaços dá os mesmos pixels que pintá-lo de uma vez.
static void r_execute_area(const R_Frame *frame, RectI area)
{
    const Bitmap *target = &frame->target;
    const R_CommandBlock *first = frame->first_block;
    if (first == nullptr || first->count == 0 || !r_command_covers(&first->commands[0], area)) {
        for (i32 y = area.y0; y < area.y1; y++) {
            r_span_fill(r_row(target, y) + area.x0, recti_width(area), frame->clear_rgb);
        }
    }
    for (const R_CommandBlock *block = frame->first_block; block != nullptr; block = block->next) {
        for (u32 i = 0; i < block->count; i++) {
            const R_Command *command = &block->commands[i];
            const RectI *t = &command->touched;
            if (t->y1 <= area.y0 || t->y0 >= area.y1 || t->x1 <= area.x0 || t->x0 >= area.x1) {
                continue;
            }
            RectI clip = recti_intersect(command->clip, area);
            switch (command->kind) {
            case R_COMMAND_BOX:
                r_draw_box(target, clip, &command->box);
                break;
            case R_COMMAND_MASK:
                r_draw_mask(target, clip, &command->mask);
                break;
            case R_COMMAND_IMAGE:
                r_draw_image(target, clip, &command->image);
                break;
            }
        }
    }
}

R_Stats r_end(R_Frame *frame)
{
    r_frame_close(frame);
    R_Stats stats = {.command_count = frame->command_count};
    const Bitmap *target = &frame->target;
    if (!r_target_empty(target)) {
        stats.dirty = (RectI) {0, 0, target->width, target->height};
        r_execute_area(frame, stats.dirty);
        stats.drawn = true;
    }
    return stats;
}

R_Stats r_end_transparent(R_Frame *frame, Bitmap scratch)
{
    r_frame_close(frame);
    R_Stats stats = {.command_count = frame->command_count};
    Bitmap target = frame->target;
    if (r_target_empty(&target)) {
        return stats;
    }
    ASSERT(scratch.pixels != nullptr && scratch.width == target.width &&
           scratch.height == target.height && scratch.stride >= scratch.width);
    stats.dirty = (RectI) {0, 0, target.width, target.height};
    // Sobre preto, o pixel é a cor já multiplicada pela opacidade (C); sobre branco, C + 255·T,
    // T a transparência que sobra (o produto de 1 − α de tudo que cobriu o pixel). Os três canais
    // dão o mesmo T (a menos do arredondamento de cada mistura): vale a média.
    frame->clear_rgb = 0x000000u;
    r_execute_area(frame, stats.dirty);
    frame->target = scratch;
    frame->clear_rgb = 0xFFFFFFu;
    r_execute_area(frame, stats.dirty);
    frame->target = target;
    for (i32 y = 0; y < target.height; y++) {
        u32 *row = r_row(&target, y);
        const u32 *white = r_row(&scratch, y);
        for (i32 x = 0; x < target.width; x++) {
            u32 b = row[x];
            u32 w = white[x];
            i32 clear = 0;
            for (u32 shift = 0; shift < 24; shift += 8) {
                clear += (i32) ((w >> shift) & 0xFFu) - (i32) ((b >> shift) & 0xFFu);
            }
            u32 alpha = (u32) (255 - CLAMP((clear + 1) / 3, 0, 255));
            u32 out = alpha << 24u;
            for (u32 shift = 0; shift < 24; shift += 8) {
                out |= MIN((b >> shift) & 0xFFu, alpha) << shift; // pré-multiplicado: cor ≤ alfa
            }
            row[x] = out;
        }
    }
    stats.drawn = true;
    return stats;
}

// ---- Ladrilhos ("Quadro igual", render.h) ---------------------------------------------------
//
// O alvo é dividido numa grade de ladrilhos de pelo menos R_TILE_MIN_WIDTH × R_TILE_MIN_HEIGHT
// pixels, no máximo R_CANVAS_COLUMNS × R_CANVAS_ROWS deles (num alvo maior, os ladrilhos crescem).
// Cada ladrilho tem um resumo: o do quadro (tamanho e fundo) seguido do resumo de cada comando
// que pode tocá-lo, na ordem. Dois quadros com o mesmo resumo num ladrilho pintam nele os mesmos
// pixels, porque cada pixel só depende dos comandos que o tocam (r_execute_area).

#define R_TILE_MIN_WIDTH  128
#define R_TILE_MIN_HEIGHT 32

// Abaixo disto (pixels a pintar), o quadro é pintado na thread que chamou: acordar as outras
// custaria mais que o desenho (um hover, o cursor do texto piscando).
#define R_PARALLEL_MIN_PIXELS ((u64) 256 * 1024)

typedef struct R_Grid {
    i32 tile_width, tile_height;
    i32 columns, rows;
} R_Grid;

static R_Grid r_grid(i32 width, i32 height)
{
    R_Grid grid = {
        .tile_width = (i32) MAX((i64) R_TILE_MIN_WIDTH,
                                ((i64) width + R_CANVAS_COLUMNS - 1) / R_CANVAS_COLUMNS),
        .tile_height =
            (i32) MAX((i64) R_TILE_MIN_HEIGHT, ((i64) height + R_CANVAS_ROWS - 1) / R_CANVAS_ROWS),
    };
    grid.columns = (i32) (((i64) width + grid.tile_width - 1) / grid.tile_width);
    grid.rows = (i32) (((i64) height + grid.tile_height - 1) / grid.tile_height);
    return grid;
}

// O resumo de cada ladrilho em `tiles` (linha a linha) e o do quadro inteiro (o tamanho do alvo, o
// fundo e os comandos, na ordem), que é o que a função devolve.
static u64 r_frame_digest(const R_Frame *frame, R_Grid grid, u64 *tiles)
{
    R_Digest whole = r_digest_begin();
    r_digest_word(&whole, r_pack((u32) frame->target.width, (u32) frame->target.height));
    r_digest_word(&whole, frame->clear_rgb);
    u64 seed = r_digest_end(&whole);
    for (i32 i = 0; i < grid.columns * grid.rows; i++) {
        tiles[i] = seed;
    }
    for (const R_CommandBlock *block = frame->first_block; block != nullptr; block = block->next) {
        for (u32 i = 0; i < block->count; i++) {
            const R_Command *command = &block->commands[i];
            R_Digest d = r_digest_begin();
            r_digest_command(&d, command);
            u64 digest = r_digest_end(&d);
            r_digest_word(&whole, digest);
            // `touched` é não vazio e fica dentro do alvo (r_command_push).
            const RectI *t = &command->touched;
            i32 c0 = t->x0 / grid.tile_width;
            i32 c1 = (t->x1 - 1) / grid.tile_width;
            for (i32 row = t->y0 / grid.tile_height; row <= (t->y1 - 1) / grid.tile_height; row++) {
                u64 *line = tiles + (i64) row * grid.columns;
                for (i32 c = c0; c <= c1; c++) {
                    line[c] = r_digest_round(line[c], digest);
                }
            }
        }
    }
    return r_digest_end(&whole);
}

// O canvas conhece o que está pintado em `target` (o mesmo alvo e o mesmo tamanho).
static bool r_canvas_knows(const R_Canvas *canvas, const Bitmap *target)
{
    return canvas->digest != 0 && canvas->pixels == target->pixels &&
           canvas->width == target->width && canvas->height == target->height &&
           canvas->stride == target->stride;
}

static RectI r_rect_union(RectI a, RectI b)
{
    if (recti_is_empty(a)) {
        return b;
    }
    if (recti_is_empty(b)) {
        return a;
    }
    return (RectI) {MIN(a.x0, b.x0), MIN(a.y0, b.y0), MAX(a.x1, b.x1), MAX(a.y1, b.y1)};
}

// As áreas a pintar: em cada linha de ladrilhos, do primeiro ao último ladrilho cujo resumo mudou
// (`old` nullptr: todos mudaram), e as linhas vizinhas com o mesmo trecho numa área só (cada área
// é uma passada pela lista de comandos). Devolve quantas; `pixels` recebe a soma das áreas.
static u32 r_dirty_areas(R_Grid grid, i32 width, i32 height, const u64 *tiles, const u64 *old,
                         RectI *areas, u64 *pixels)
{
    u32 count = 0;
    *pixels = 0;
    for (i32 row = 0; row < grid.rows; row++) {
        i32 first = 0;
        i32 last = grid.columns - 1;
        if (old != nullptr) {
            const u64 *now = tiles + (i64) row * grid.columns;
            const u64 *before = old + (i64) row * grid.columns;
            while (first <= last && now[first] == before[first]) {
                first++;
            }
            while (last >= first && now[last] == before[last]) {
                last--;
            }
            if (first > last) {
                continue;
            }
        }
        // Em i64: o fim do último ladrilho passa do i32 num alvo de largura perto do teto.
        RectI area = {
            first * grid.tile_width,
            row * grid.tile_height,
            (i32) MIN((i64) (last + 1) * grid.tile_width, (i64) width),
            (i32) MIN((i64) (row + 1) * grid.tile_height, (i64) height),
        };
        *pixels += (u64) recti_width(area) * (u64) recti_height(area);
        RectI *before = count > 0 ? &areas[count - 1] : nullptr;
        if (before != nullptr && before->y1 == area.y0 && before->x0 == area.x0 &&
            before->x1 == area.x1) {
            before->y1 = area.y1;
        } else {
            areas[count++] = area;
        }
    }
    return count;
}

// Com threads, as áreas em faixas: R_BANDS_PER_THREAD por thread, de pelo menos R_BAND_MIN_ROWS
// linhas (como a ampliação). Devolve quantas faixas há em `bands`, que cabe uma por linha do alvo.
static u32 r_area_bands(const RectI *areas, u32 count, u64 pixels, i32 width, u32 threads,
                        RectI *bands)
{
    u64 rows = pixels / (u64) MAX(width, 1); // as linhas de alvo inteiro que o trabalho vale
    u64 wanted = (u64) threads * R_BANDS_PER_THREAD;
    i32 band = (i32) MAX((u64) R_BAND_MIN_ROWS, (rows + wanted - 1) / wanted);
    u32 total = 0;
    for (u32 i = 0; i < count; i++) {
        for (i32 y = areas[i].y0; y < areas[i].y1; y += band) {
            bands[total++] = (RectI) {areas[i].x0, y, areas[i].x1, MIN(y + band, areas[i].y1)};
        }
    }
    return total;
}

typedef struct R_Areas {
    const R_Frame *frame;
    const RectI *areas;
} R_Areas;

static void r_area_task(void *data, u32 index)
{
    const R_Areas *work = data;
    r_execute_area(work->frame, work->areas[index]);
}

R_Stats r_end_canvas(R_Frame *frame, R_Canvas *canvas, const R_Executor *executor)
{
    ASSERT(canvas != nullptr);
    ASSERT(executor == nullptr || (executor->run != nullptr && executor->threads >= 1));
    r_frame_close(frame);
    R_Stats stats = {.command_count = frame->command_count};
    const Bitmap *target = &frame->target;
    if (r_target_empty(target)) {
        return stats; // nada a pintar; o que o canvas conhece continua valendo
    }
    R_Grid grid = r_grid(target->width, target->height);
    u64 *tiles = PUSH_ARRAY_NO_ZERO(frame->arena, u64, (u64) grid.columns * (u64) grid.rows);
    u64 digest = r_frame_digest(frame, grid, tiles);
    bool known = r_canvas_knows(canvas, target);
    if (known && canvas->digest == digest) {
        return stats;
    }
    RectI *areas = PUSH_ARRAY_NO_ZERO(frame->arena, RectI, (u64) grid.rows);
    u64 pixels = 0;
    u32 count = r_dirty_areas(grid, target->width, target->height, tiles,
                              known ? canvas->tiles : nullptr, areas, &pixels);
    if (executor != nullptr && executor->threads > 1 && pixels >= R_PARALLEL_MIN_PIXELS) {
        RectI *bands = PUSH_ARRAY_NO_ZERO(frame->arena, RectI, (u64) target->height);
        u32 total = r_area_bands(areas, count, pixels, target->width, executor->threads, bands);
        R_Areas work = {.frame = frame, .areas = bands};
        executor->run(executor->user, r_area_task, &work, total);
    } else {
        for (u32 i = 0; i < count; i++) {
            r_execute_area(frame, areas[i]);
        }
    }
    for (u32 i = 0; i < count; i++) {
        stats.dirty = r_rect_union(stats.dirty, areas[i]);
    }
    canvas->pixels = target->pixels;
    canvas->width = target->width;
    canvas->height = target->height;
    canvas->stride = target->stride;
    canvas->digest = digest;
    memcpy(canvas->tiles, tiles, sizeof(u64) * (u64) grid.columns * (u64) grid.rows);
    stats.drawn = true;
    return stats;
}

RectI r_canvas_difference(const R_Canvas *a, const R_Canvas *b)
{
    ASSERT(a != nullptr && b != nullptr);
    if (a->width <= 0 || a->height <= 0) {
        return (RectI) {0};
    }
    if (a->digest == 0 || b->digest == 0 || a->width != b->width || a->height != b->height) {
        return (RectI) {0, 0, a->width, a->height};
    }
    if (a->digest == b->digest) {
        return (RectI) {0};
    }
    R_Grid grid = r_grid(a->width, a->height);
    RectI difference = {0};
    RectI areas[R_CANVAS_ROWS];
    u64 pixels = 0;
    u32 count = r_dirty_areas(grid, a->width, a->height, a->tiles, b->tiles, areas, &pixels);
    for (u32 i = 0; i < count; i++) {
        difference = r_rect_union(difference, areas[i]);
    }
    return difference;
}
