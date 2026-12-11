// raster.h — rasterização vetorial: contornos em máscara de cobertura (A8) com antisserrilhado
// analítico, o traço (o contorno de uma linha com largura) e a pintura numa imagem RGBA (cores
// sólidas, degradês e os modos de composição).
//
// Caminho: contornos de pontos, feitos de retas, curvas quadráticas (as dos glifos TrueType) e
// cúbicas (as do SVG), achatadas em retas com erro máximo `tolerance` (pixels) quando entram. Cada
// contorno lembra se foi fechado (raster_close): o preenchimento fecha todos; o traço, só esses.
//
// Preenchimento: acumulação de área com sinal por célula (a técnica do font-rs). Cada reta
// deposita, em cada pixel que atravessa, a área e a "cobertura" com sinal; uma soma de prefixo por
// linha dá o número de voltas de cada pixel, exato no interior. A regra não-zero vale min(1,
// |voltas|); a par-ímpar, a distância de |voltas| ao par mais próximo (0 com 0 ou 2 voltas, 1 com
// 1). Nos pixels de borda em que contornos com sentidos diferentes se encontram, as duas são
// aproximações da área.
//
// Coordenadas em pixels da máscara: origem no canto superior esquerdo, y para baixo. Segmentos fora
// da máscara são recortados corretamente: o que passa à esquerda da coluna 0 continua contribuindo
// cobertura (a forma pode começar fora e entrar), o que está acima, abaixo ou à direita é
// descartado.
//
// Determinístico: só + − × ÷ e sqrtf em f32 (com -ffp-contract=off, o mesmo resultado em qualquer
// compilador e sistema; os ângulos vêm de f32_atan2, da base).

#ifndef RASTER_H
#define RASTER_H

#include "base/base.h"

// ---- Caminho
// -------------------------------------------------------------------------------------

// Bit de raster_path.contour_ends: o contorno foi fechado.
#define RASTER_CONTOUR_CLOSED 0x80000000u

typedef struct Raster_Path {
    Arena *arena; // onde os pontos e os contornos crescem
    V2 *points;   // os pontos de todos os contornos, um contorno depois do outro
    u32 point_count;
    u32 point_capacity;
    // Por contorno: o índice depois do último ponto dele, com RASTER_CONTOUR_CLOSED se fechado.
    u32 *contour_ends;
    u32 contour_count;
    u32 contour_capacity;
    f32 tolerance;     // erro máximo do achatamento de curvas, em pixels
    V2 cursor;         // ponto atual
    bool contour_open; // o último contorno ainda recebe pontos
} Raster_Path;

// tolerance <= 0 usa o padrão (0.2 px).
void raster_path_begin(Raster_Path *path, Arena *arena, f32 tolerance);

// Termina o contorno aberto (sem fechá-lo) e começa outro em `point`.
void raster_move_to(Raster_Path *path, V2 point);
// Sem contorno aberto, o novo começa no ponto atual (de início, a origem).
void raster_line_to(Raster_Path *path, V2 point);
void raster_quad_to(Raster_Path *path, V2 control, V2 point);
void raster_cubic_to(Raster_Path *path, V2 control1, V2 control2, V2 point);
// Fecha o contorno aberto (o segmento de volta ao começo dele) e o termina; o ponto atual volta ao
// começo. Sem contorno aberto, nada.
void raster_close(Raster_Path *path);

// Caixa de todos os pontos (vazia, x0 > x1, sem pontos).
Rect raster_path_bounds(const Raster_Path *path);

// ---- Preenchimento
// -------------------------------------------------------------------------------

typedef enum : u8 {
    RASTER_NONZERO, // não-zero (as fontes, os traços)
    RASTER_EVENODD, // par-ímpar
} Raster_FillRule;

// Preenche `coverage` (width x height bytes, linhas a cada `stride` bytes) com a cobertura do
// caminho pela regra não-zero: 0 = vazio, 255 = pixel inteiro coberto. Todo contorno conta como
// fechado. A memória temporária vem de uma arena de rascunho. width e height até 2^24.
void raster_fill(Raster_Path *path, u8 *coverage, i32 width, i32 height, i32 stride);

// Como raster_fill, com a regra `rule` e a máscara no trecho `area` do caminho: o byte (0, 0) de
// `coverage` é o pixel (area.x0, area.y0) do caminho. Lados até 2^24; o caminho fica como está.
void raster_fill_area(const Raster_Path *path, u8 *coverage, RectI area, i32 stride,
                      Raster_FillRule rule);

// ---- Traço -------------------------------------------------------------------------------------

typedef enum : u8 {
    RASTER_JOIN_MITER, // em ponta, até miter_limit (depois, chanfrado)
    RASTER_JOIN_ROUND,
    RASTER_JOIN_BEVEL,
} Raster_Join;

typedef enum : u8 {
    RASTER_CAP_BUTT, // a linha acaba no ponto
    RASTER_CAP_ROUND,
    RASTER_CAP_SQUARE, // meia largura além do ponto
} Raster_Cap;

typedef struct Raster_Stroke {
    f32 width; // px; ≤ 0 (ou NaN) não traça nada
    Raster_Join join;
    Raster_Cap cap;
    f32 miter_limit;   // a razão entre o comprimento da ponta e a largura (o SVG usa 4); < 1 vale 1
    const f32 *dashes; // tracejado: comprimentos (px) alternados de traço e vão; nullptr = contínuo
    u32 dash_count;    // ímpar repete a lista (como no SVG); soma ≤ 0 ou valor negativo = contínuo
    f32 dash_offset;   // px do padrão já andados no começo de cada contorno
} Raster_Stroke;

// Acrescenta a `out` o contorno do traço de `path` com o estilo dado, para preencher pela regra
// não-zero: cada contorno aberto vira um contorno fechado com as pontas; cada fechado, dois (por
// fora e por dentro). As junções e as pontas redondas são achatadas com a tolerância de `out`. Um
// contorno de comprimento zero desenha só as pontas (o ponto redondo ou quadrado do SVG); um só
// com o ponto do move_to, nada.
void raster_stroke(const Raster_Path *path, Raster_Path *out, const Raster_Stroke *style);

// ---- Transformação afim
// -------------------------------------------------------------------------- x' = xx·x + xy·y + dx,
// y' = yx·x + yy·y + dy (a matriz [xx xy dx; yx yy dy] do SVG e do COLR).

typedef struct Raster_Affine {
    f32 xx, yx, xy, yy, dx, dy;
} Raster_Affine;

static inline Raster_Affine raster_affine_identity(void)
{
    return (Raster_Affine) {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
}

static inline V2 raster_affine_apply(Raster_Affine m, V2 p)
{
    return (V2) {m.xx * p.x + m.xy * p.y + m.dx, m.yx * p.x + m.yy * p.y + m.dy};
}

// A transformação que aplica `inner` e depois `outer`.
static inline Raster_Affine raster_affine_multiply(Raster_Affine outer, Raster_Affine inner)
{
    return (Raster_Affine) {
        outer.xx * inner.xx + outer.xy * inner.yx,
        outer.yx * inner.xx + outer.yy * inner.yx,
        outer.xx * inner.xy + outer.xy * inner.yy,
        outer.yx * inner.xy + outer.yy * inner.yy,
        outer.xx * inner.dx + outer.xy * inner.dy + outer.dx,
        outer.yx * inner.dx + outer.yy * inner.dy + outer.dy,
    };
}

// A inversa em *inverse; false (e a identidade) se a matriz é singular ou não finita.
bool raster_affine_invert(Raster_Affine m, Raster_Affine *inverse);

// Aplica `m` a todos os pontos do caminho.
void raster_path_transform(Raster_Path *path, Raster_Affine m);

// ---- Pintura
// ------------------------------------------------------------------------------------- As imagens
// da pintura são Bitmap com os pixels 0xAARRGGBB **pré-multiplicados** (cada canal ≤ o alfa). As
// cores de entrada (Color, as das paradas) não são pré-multiplicadas, como no resto do programa. A
// pintura é amostrada no centro de cada pixel.

typedef enum : u8 {
    RASTER_PAINT_SOLID,
    RASTER_PAINT_LINEAR, // de p0 (t = 0) a p1 (t = 1); as linhas de mesma cor, perpendiculares
    RASTER_PAINT_RADIAL, // cônico de dois círculos: (p0, r0) em t = 0 e (p1, r1) em t = 1
    RASTER_PAINT_SWEEP,  // em volta de p0, de start a end (graus, anti-horário a partir de +x)
} Raster_PaintKind;

typedef enum : u8 {
    RASTER_EXTEND_PAD,     // fora de [0, 1], a cor da ponta
    RASTER_EXTEND_REPEAT,  // o padrão se repete
    RASTER_EXTEND_REFLECT, // o padrão vai e volta
} Raster_Extend;

typedef struct Raster_Stop {
    f32 offset; // posição na linha do degradê (qualquer valor finito; em ordem não decrescente)
    Color color;
} Raster_Stop;

typedef struct Raster_Paint {
    Raster_PaintKind kind;
    Raster_Extend extend;
    Color color;              // SOLID
    const Raster_Stop *stops; // os degradês: em ordem de offset; nenhuma = transparente
    u32 stop_count;
    // Do espaço do degradê (onde ficam p0, p1, os raios e os ângulos) para o da imagem (px). Sem
    // inversa, o degradê é transparente.
    Raster_Affine transform;
    V2 p0, p1;
    f32 r0, r1;
    f32 start, end; // SWEEP
} Raster_Paint;

// Os modos de composição, na ordem e com os números do COLRv1 (CompositeMode): o resultado em cada
// pixel é f(fonte, fundo).
typedef enum : u8 {
    RASTER_COMPOSITE_CLEAR,
    RASTER_COMPOSITE_SRC,
    RASTER_COMPOSITE_DEST,
    RASTER_COMPOSITE_SRC_OVER,
    RASTER_COMPOSITE_DEST_OVER,
    RASTER_COMPOSITE_SRC_IN,
    RASTER_COMPOSITE_DEST_IN,
    RASTER_COMPOSITE_SRC_OUT,
    RASTER_COMPOSITE_DEST_OUT,
    RASTER_COMPOSITE_SRC_ATOP,
    RASTER_COMPOSITE_DEST_ATOP,
    RASTER_COMPOSITE_XOR,
    RASTER_COMPOSITE_PLUS,
    RASTER_COMPOSITE_SCREEN,
    RASTER_COMPOSITE_OVERLAY,
    RASTER_COMPOSITE_DARKEN,
    RASTER_COMPOSITE_LIGHTEN,
    RASTER_COMPOSITE_COLOR_DODGE,
    RASTER_COMPOSITE_COLOR_BURN,
    RASTER_COMPOSITE_HARD_LIGHT,
    RASTER_COMPOSITE_SOFT_LIGHT,
    RASTER_COMPOSITE_DIFFERENCE,
    RASTER_COMPOSITE_EXCLUSION,
    RASTER_COMPOSITE_MULTIPLY,
    RASTER_COMPOSITE_HUE,
    RASTER_COMPOSITE_SATURATION,
    RASTER_COMPOSITE_COLOR,
    RASTER_COMPOSITE_LUMINOSITY,
    RASTER_COMPOSITE_COUNT,
} Raster_Composite;

// Pinta `paint` em `image` através da máscara: no pixel (x, y) de `area` (px da imagem, limitado a
// ela), a pintura com o alfa multiplicado por coverage[(y − area.y0)·stride + (x − area.x0)] / 255,
// por cima do que está lá (source over). coverage nullptr = a área inteira coberta.
void raster_paint_fill(Bitmap image, const u8 *coverage, RectI area, i32 stride,
                       const Raster_Paint *paint);

// Compõe `source` em `backdrop` (o mesmo tamanho), pixel a pixel, pelo modo: backdrop = f(source ×
// opacity, backdrop) na imagem inteira (os modos que apagam onde a fonte é transparente, como o
// SRC_IN, apagam). opacity em [0, 1] (NaN vale 0).
void raster_composite(Bitmap backdrop, Bitmap source, Raster_Composite mode, f32 opacity);

// Os pixels pré-multiplicados de `image` passam a não pré-multiplicados (o formato de r_image),
// no lugar.
void raster_image_unpremultiply(Bitmap image);

#endif // RASTER_H
