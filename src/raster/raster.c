// raster.c — rasterização vetorial (ver raster.h): o caminho, o preenchimento e as partes do
// traço (raster_traco.c) e da pintura (raster_pintura.c).
//
// O caminho guarda pontos, contorno a contorno: as curvas são achatadas no momento em que entram.
// raster_fill_area recorta cada reta à máscara e deposita, numa grade de acumulação com width + 2
// colunas por linha, a área e a cobertura com sinal de cada pedaço (técnica do font-rs). Uma soma
// de prefixo por linha transforma a grade em cobertura. As duas colunas extras recebem o que cai
// exatamente na borda direita sem afetar nenhum pixel visível.

#include "raster/raster.h"

#define RASTER_DEFAULT_TOLERANCE 0.2f

// Capacidade inicial dos vetores de pontos e de contornos; depois ela dobra a cada estouro.
#define RASTER_INITIAL_CAPACITY 64u

// Teto de retas por curva. Só é atingido por curvas com centenas de milhares de pixels de
// desvio (coordenadas absurdas); limita o trabalho sem afetar nenhum contorno real.
#define RASTER_MAX_CURVE_LINES 1024u

// Lado máximo da máscara: até 2^24 a conversão para f32 é exata, o que garante que as
// coordenadas recortadas nunca apontem para fora da grade de acumulação.
#define RASTER_MAX_SIDE 16777216 // 2^24

// ---- Caminho ---------------------------------------------------------------------

void raster_path_begin(Raster_Path *path, Arena *arena, f32 tolerance)
{
    ASSERT(path != nullptr && arena != nullptr);
    *path = (Raster_Path) {
        .arena = arena,
        .tolerance = tolerance > 0.0f ? tolerance : RASTER_DEFAULT_TOLERANCE,
    };
}

static bool raster_point_is_finite(V2 p) { return isfinite(p.x) && isfinite(p.y); }

// Dobra a capacidade de um vetor da arena do caminho (o antigo fica para trás).
static void *raster_path_grow(Raster_Path *path, void *items, u32 count, u32 *capacity, u64 size)
{
    if (*capacity > UINT32_MAX / 2) {
        base_fatal("caminho grande demais (%u)", *capacity);
    }
    u32 grown = *capacity == 0 ? RASTER_INITIAL_CAPACITY : *capacity * 2;
    void *array = arena_push_array_no_zero(path->arena, size, grown, alignof(V2));
    if (count > 0) {
        memcpy(array, items, size * count);
    }
    *capacity = grown;
    return array;
}

static void raster_path_push_point(Raster_Path *path, V2 point)
{
    if (path->point_count == path->point_capacity) {
        path->points = raster_path_grow(path, path->points, path->point_count,
                                        &path->point_capacity, sizeof(V2));
    }
    path->points[path->point_count++] = point;
}

// O índice do primeiro ponto do contorno `contour` (o aberto é o de número contour_count).
static u32 raster_contour_first(const Raster_Path *path, u32 contour)
{
    return contour == 0 ? 0 : path->contour_ends[contour - 1] & ~RASTER_CONTOUR_CLOSED;
}

// Os contornos do caminho, o aberto incluído (como não fechado).
static u32 raster_contour_total(const Raster_Path *path)
{
    return path->contour_count + (path->contour_open ? 1u : 0u);
}

// O contorno `contour`: os pontos [*first, *end) e se foi fechado.
static void raster_contour_range(const Raster_Path *path, u32 contour, u32 *first, u32 *end,
                                 bool *closed)
{
    *first = raster_contour_first(path, contour);
    if (contour < path->contour_count) {
        *end = path->contour_ends[contour] & ~RASTER_CONTOUR_CLOSED;
        *closed = (path->contour_ends[contour] & RASTER_CONTOUR_CLOSED) != 0;
    } else {
        *end = path->point_count;
        *closed = false;
    }
}

static void raster_path_end_contour(Raster_Path *path, bool closed)
{
    if (!path->contour_open) {
        return;
    }
    if (path->contour_count == path->contour_capacity) {
        path->contour_ends = raster_path_grow(path, path->contour_ends, path->contour_count,
                                              &path->contour_capacity, sizeof(u32));
    }
    path->contour_ends[path->contour_count++] =
        path->point_count | (closed ? RASTER_CONTOUR_CLOSED : 0u);
    path->contour_open = false;
}

// Sem contorno aberto, um começa no ponto atual.
static void raster_path_ensure_open(Raster_Path *path)
{
    if (!path->contour_open) {
        raster_path_push_point(path, path->cursor);
        path->contour_open = true;
    }
}

void raster_move_to(Raster_Path *path, V2 point)
{
    ASSERT(path != nullptr);
    raster_path_end_contour(path, false);
    raster_path_push_point(path, point);
    path->contour_open = true;
    path->cursor = point;
}

void raster_line_to(Raster_Path *path, V2 point)
{
    ASSERT(path != nullptr);
    raster_path_ensure_open(path);
    raster_path_push_point(path, point);
    path->cursor = point;
}

// Quantas retas iguais em t achatam uma curva cuja derivada segunda tem módulo até `bound`: cada
// corda de passo 1/n se afasta da curva no máximo bound / (8n²).
static u32 raster_curve_lines(f32 bound, f32 tolerance)
{
    f32 needed = sqrtf(bound / (8.0f * tolerance));
    if (!(needed > 1.0f)) { // também para NaN: uma reta só, descartada adiante se não é finita
        return 1;
    }
    return needed >= (f32) RASTER_MAX_CURVE_LINES ? RASTER_MAX_CURVE_LINES : (u32) ceilf(needed);
}

void raster_quad_to(Raster_Path *path, V2 control, V2 point)
{
    ASSERT(path != nullptr);
    raster_path_ensure_open(path);
    V2 p0 = path->cursor;

    // B(t) = p0 + 2t(c - p0) + t²D, com D = p0 - 2c + p2: B'' = 2D é constante.
    V2 d = {p0.x - 2.0f * control.x + point.x, p0.y - 2.0f * control.y + point.y};
    u32 n = raster_curve_lines(2.0f * sqrtf(d.x * d.x + d.y * d.y), path->tolerance);
    V2 b = {2.0f * (control.x - p0.x), 2.0f * (control.y - p0.y)};
    for (u32 i = 1; i < n; i++) {
        f32 t = (f32) i / (f32) n;
        raster_path_push_point(path, (V2) {p0.x + t * (b.x + t * d.x), p0.y + t * (b.y + t * d.y)});
    }
    raster_path_push_point(path, point);
    path->cursor = point;
}

void raster_cubic_to(Raster_Path *path, V2 control1, V2 control2, V2 point)
{
    ASSERT(path != nullptr);
    raster_path_ensure_open(path);
    V2 p0 = path->cursor;

    // B''(t) = 6[(1 − t)·d1 + t·d2], com d1 = p0 − 2c1 + c2 e d2 = c1 − 2c2 + p3: |B''| ≤ 6·max.
    V2 d1 = {p0.x - 2.0f * control1.x + control2.x, p0.y - 2.0f * control1.y + control2.y};
    V2 d2 = {control1.x - 2.0f * control2.x + point.x, control1.y - 2.0f * control2.y + point.y};
    f32 bound = 6.0f * sqrtf(MAX(d1.x * d1.x + d1.y * d1.y, d2.x * d2.x + d2.y * d2.y));
    u32 n = raster_curve_lines(bound, path->tolerance);
    // B(t) = ((a3·t + a2)·t + a1)·t + p0.
    V2 a1 = {3.0f * (control1.x - p0.x), 3.0f * (control1.y - p0.y)};
    V2 a2 = {3.0f * (control2.x - 2.0f * control1.x + p0.x),
             3.0f * (control2.y - 2.0f * control1.y + p0.y)};
    V2 a3 = {point.x - p0.x + 3.0f * (control1.x - control2.x),
             point.y - p0.y + 3.0f * (control1.y - control2.y)};
    for (u32 i = 1; i < n; i++) {
        f32 t = (f32) i / (f32) n;
        raster_path_push_point(path, (V2) {((a3.x * t + a2.x) * t + a1.x) * t + p0.x,
                                           ((a3.y * t + a2.y) * t + a1.y) * t + p0.y});
    }
    raster_path_push_point(path, point);
    path->cursor = point;
}

void raster_close(Raster_Path *path)
{
    ASSERT(path != nullptr);
    if (path->contour_open) {
        path->cursor = path->points[raster_contour_first(path, path->contour_count)];
        raster_path_end_contour(path, true);
    }
}

Rect raster_path_bounds(const Raster_Path *path)
{
    ASSERT(path != nullptr);
    Rect box = {INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (u32 i = 0; i < path->point_count; i++) {
        V2 p = path->points[i];
        if (raster_point_is_finite(p)) {
            box.x0 = MIN(box.x0, p.x);
            box.y0 = MIN(box.y0, p.y);
            box.x1 = MAX(box.x1, p.x);
            box.y1 = MAX(box.y1, p.y);
        }
    }
    return box;
}

bool raster_affine_invert(Raster_Affine m, Raster_Affine *inverse)
{
    ASSERT(inverse != nullptr);
    f32 det = m.xx * m.yy - m.xy * m.yx;
    if (!isfinite(det) || det == 0.0f || !isfinite(m.dx) || !isfinite(m.dy)) {
        *inverse = raster_affine_identity();
        return false;
    }
    f32 inv = 1.0f / det;
    Raster_Affine r = {m.yy * inv, -m.yx * inv, -m.xy * inv, m.xx * inv, 0.0f, 0.0f};
    r.dx = -(r.xx * m.dx + r.xy * m.dy);
    r.dy = -(r.yx * m.dx + r.yy * m.dy);
    if (!isfinite(r.xx) || !isfinite(r.yx) || !isfinite(r.xy) || !isfinite(r.yy) ||
        !isfinite(r.dx) || !isfinite(r.dy)) {
        *inverse = raster_affine_identity();
        return false;
    }
    *inverse = r;
    return true;
}

void raster_path_transform(Raster_Path *path, Raster_Affine m)
{
    ASSERT(path != nullptr);
    for (u32 i = 0; i < path->point_count; i++) {
        path->points[i] = raster_affine_apply(m, path->points[i]);
    }
    path->cursor = raster_affine_apply(m, path->cursor);
}

// ---- Acumulação ----------------------------------------------------------------------

typedef struct Raster_Grid {
    f32 *cells;    // `rows` linhas de `row_cells` células
    u64 row_cells; // width + 2
    i32 columns;   // width da máscara
    i32 rows;      // height da máscara
    f32 width;     // os mesmos limites em f32, para o recorte
    f32 height;
} Raster_Grid;

// Limita x a [0, width]; NaN vira 0 (nunca chega aqui, mas o índice derivado dele precisa
// ficar dentro da grade em qualquer caso).
static f32 raster_clamp_x(const Raster_Grid *grid, f32 x)
{
    if (!(x >= 0.0f)) {
        return 0.0f;
    }
    return x > grid->width ? grid->width : x;
}

// Deposita o trecho de reta de xa a xb (ambos em [0, width]) dentro de uma linha de pixels,
// com altura com sinal d. Cada célula recebe a diferença entre a área à direita da reta no
// pixel dela e no anterior; a soma de prefixo reconstrói a área.
static void raster_row_deposit(f32 *row, f32 xa, f32 xb, f32 d)
{
    f32 x0 = MIN(xa, xb);
    f32 x1 = MAX(xa, xb);
    f32 x0_floor = floorf(x0);
    f32 x1_ceil = ceilf(x1);
    i32 x0i = (i32) x0_floor;
    i32 x1i = (i32) x1_ceil;

    if (x1i <= x0i + 1) {
        // O trecho fica numa só coluna: a área à direita dele é dada pela posição média.
        f32 middle = 0.5f * (xa + xb) - x0_floor;
        row[x0i] += d - d * middle;
        row[x0i + 1] += d * middle;
        return;
    }

    // Várias colunas: triângulo na primeira, trapézios no meio, triângulo na última.
    f32 inverse_width = 1.0f / (x1 - x0);
    f32 x0_frac = x0 - x0_floor;
    f32 first_area = 0.5f * inverse_width * (1.0f - x0_frac) * (1.0f - x0_frac);
    f32 x1_frac = x1 - x1_ceil + 1.0f;
    f32 last_area = 0.5f * inverse_width * x1_frac * x1_frac;
    row[x0i] += d * first_area;
    if (x1i == x0i + 2) {
        row[x0i + 1] += d * (1.0f - first_area - last_area);
    } else {
        f32 second_area = inverse_width * (1.5f - x0_frac);
        row[x0i + 1] += d * (second_area - first_area);
        for (i32 x = x0i + 2; x < x1i - 1; x++) {
            row[x] += d * inverse_width;
        }
        f32 before_last = second_area + (f32) (x1i - x0i - 3) * inverse_width;
        row[x1i - 1] += d * (1.0f - before_last - last_area);
    }
    row[x1i] += d * last_area;
}

// Deposita a reta de p a q (p.y < q.y), já dentro de [0, width] × [0, height], linha a linha.
// `direction` é +1 para retas que descem e -1 para as que sobem.
static void raster_grid_deposit(Raster_Grid *grid, V2 p, V2 q, f32 direction)
{
    f32 dx_dy = (q.x - p.x) / (q.y - p.y);
    i32 row_first = MAX((i32) floorf(p.y), 0);
    i32 row_end = MIN((i32) ceilf(q.y), grid->rows);
    f32 x = p.x;
    for (i32 y = row_first; y < row_end; y++) {
        f32 top = MAX((f32) y, p.y);
        f32 bottom = MIN((f32) (y + 1), q.y);
        // x recalculado a partir de p em cada linha: sem erro acumulado de linha em linha.
        f32 x_next = bottom >= q.y ? q.x : raster_clamp_x(grid, p.x + dx_dy * (bottom - p.y));
        raster_row_deposit(grid->cells + (u64) y * grid->row_cells, x, x_next,
                           (bottom - top) * direction);
        x = x_next;
    }
}

// Um pedaço da reta inteiro de um lado das verticais x = 0 e x = width.
static void raster_grid_add_piece(Raster_Grid *grid, V2 p, V2 q, f32 direction)
{
    if (!(p.y < q.y)) {
        return;
    }
    f32 middle = 0.5f * (p.x + q.x);
    if (middle >= grid->width) {
        return; // à direita da máscara: só afetaria pixels que não existem
    }
    if (middle <= 0.0f) {
        // À esquerda: equivale a uma vertical em x = 0, que cobre a linha inteira.
        p.x = 0.0f;
        q.x = 0.0f;
    } else {
        p.x = raster_clamp_x(grid, p.x);
        q.x = raster_clamp_x(grid, q.x);
    }
    raster_grid_deposit(grid, p, q, direction);
}

// Se a reta de top a bottom cruza a vertical x = cut, acrescenta o ponto de cruzamento.
static void raster_add_cut(V2 *points, u32 *count, V2 top, V2 bottom, f32 cut)
{
    if (!((top.x < cut && bottom.x > cut) || (top.x > cut && bottom.x < cut))) {
        return;
    }
    f32 y = top.y + (bottom.y - top.y) * ((cut - top.x) / (bottom.x - top.x));
    // Mantém os pontos em ordem de y mesmo com arredondamento.
    y = f32_clamp(y, points[*count - 1].y, bottom.y);
    points[(*count)++] = (V2) {cut, y};
}

static void raster_grid_add_line(Raster_Grid *grid, V2 a, V2 b)
{
    if (!raster_point_is_finite(a) || !raster_point_is_finite(b)) {
        return;
    }
    f32 direction = 1.0f;
    if (a.y > b.y) {
        V2 swap = a;
        a = b;
        b = swap;
        direction = -1.0f;
    }
    // Fora da faixa vertical (acima ou abaixo da máscara): descartada.
    if (!(a.y < b.y && a.y < grid->height && b.y > 0.0f)) {
        return;
    }

    // Recorte vertical, sempre a partir dos extremos originais.
    f32 dx_dy = (b.x - a.x) / (b.y - a.y);
    V2 top = a;
    V2 bottom = b;
    if (a.y < 0.0f) {
        top = (V2) {a.x - dx_dy * a.y, 0.0f};
    }
    if (b.y > grid->height) {
        bottom = (V2) {a.x + dx_dy * (grid->height - a.y), grid->height};
    }
    if (!raster_point_is_finite(top) || !raster_point_is_finite(bottom)) {
        return;
    }

    // Corta nas verticais x = 0 e x = width, na ordem em que a reta (descendo) as encontra.
    V2 points[4];
    u32 count = 0;
    points[count++] = top;
    bool rightward = top.x < bottom.x;
    raster_add_cut(points, &count, top, bottom, rightward ? 0.0f : grid->width);
    raster_add_cut(points, &count, top, bottom, rightward ? grid->width : 0.0f);
    points[count++] = bottom;
    for (u32 i = 0; i + 1 < count; i++) {
        raster_grid_add_piece(grid, points[i], points[i + 1], direction);
    }
}

// Soma de prefixo por linha: o número de voltas de cada pixel, levado à cobertura pela regra
// (não-zero: min(1, |voltas|); par-ímpar: a distância de |voltas| ao par mais próximo).
static void raster_grid_resolve(const Raster_Grid *grid, u8 *coverage, i32 stride,
                                Raster_FillRule rule)
{
    for (i32 y = 0; y < grid->rows; y++) {
        const f32 *row = grid->cells + (u64) y * grid->row_cells;
        u8 *out = coverage + (i64) y * stride;
        f32 sum = 0.0f;
        for (i32 x = 0; x < grid->columns; x++) {
            sum += row[x];
            f32 amount = fabsf(sum);
            if (rule == RASTER_EVENODD) {
                amount -= 2.0f * floorf(amount * 0.5f);
                if (amount > 1.0f) {
                    amount = 2.0f - amount;
                }
            }
            if (!(amount < 1.0f)) { // também segura NaN
                amount = 1.0f;
            }
            out[x] = (u8) (amount * 255.0f + 0.5f);
        }
    }
}

void raster_fill_area(const Raster_Path *path, u8 *coverage, RectI area, i32 stride,
                      Raster_FillRule rule)
{
    ASSERT(path != nullptr);
    i32 width = area.x1 - area.x0;
    i32 height = area.y1 - area.y0;
    if (width <= 0 || height <= 0) {
        return;
    }
    ASSERT(coverage != nullptr && stride >= width);
    ASSERT(width <= RASTER_MAX_SIDE && height <= RASTER_MAX_SIDE);

    Arena *conflict = path->arena;
    TempArena scratch = scratch_begin(&conflict, 1);
    Raster_Grid grid = {
        .row_cells = (u64) width + 2,
        .columns = width,
        .rows = height,
        .width = (f32) width,
        .height = (f32) height,
    };
    grid.cells = PUSH_ARRAY(scratch.arena, f32, grid.row_cells * (u64) height);
    V2 origin = {(f32) area.x0, (f32) area.y0};
    u32 contours = raster_contour_total(path);
    for (u32 c = 0; c < contours; c++) {
        u32 first, end;
        bool closed;
        raster_contour_range(path, c, &first, &end, &closed);
        if (end - first < 2) {
            continue;
        }
        // Todo contorno conta como fechado: a última reta volta ao primeiro ponto.
        for (u32 i = first; i < end; i++) {
            V2 a = path->points[i];
            V2 b = path->points[i + 1 < end ? i + 1 : first];
            raster_grid_add_line(&grid, v2_sub(a, origin), v2_sub(b, origin));
        }
    }
    raster_grid_resolve(&grid, coverage, stride, rule);
    scratch_end(scratch);
}

void raster_fill(Raster_Path *path, u8 *coverage, i32 width, i32 height, i32 stride)
{
    ASSERT(path != nullptr);
    raster_fill_area(path, coverage, (RectI) {0, 0, width, height}, stride, RASTER_NONZERO);
}

#include "raster/raster_traco.c"
#include "raster/raster_pintura.c"
