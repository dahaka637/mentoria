// raster.c — rasterização de contornos em máscara de cobertura (ver raster.h).
//
// O caminho guarda apenas retas: raster_quad_to achata a curva no momento em que ela entra.
// raster_fill recorta cada reta à máscara e deposita, numa grade de acumulação com
// width + 2 colunas por linha, a área e a cobertura com sinal de cada pedaço (técnica do
// font-rs). Uma soma de prefixo por linha transforma a grade em cobertura. As duas colunas
// extras recebem o que cai exatamente na borda direita sem afetar nenhum pixel visível.

#include "raster/raster.h"

#define RASTER_DEFAULT_TOLERANCE 0.2f

// Capacidade inicial do vetor de retas; depois ela dobra a cada estouro.
#define RASTER_INITIAL_LINE_CAPACITY 64u

// Teto de retas por curva. Só é atingido por curvas com centenas de milhares de pixels de
// desvio (coordenadas absurdas); limita o trabalho sem afetar nenhum contorno real.
#define RASTER_MAX_QUAD_LINES 1024u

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

static void raster_path_push_line(Raster_Path *path, V2 p0, V2 p1)
{
    // Retas horizontais não depositam nada; coordenadas não finitas são descartadas.
    if (!raster_point_is_finite(p0) || !raster_point_is_finite(p1) || p0.y == p1.y) {
        return;
    }
    if (path->line_count == path->line_capacity) {
        if (path->line_capacity > UINT32_MAX / 2) {
            base_fatal("caminho com retas demais (%u)", path->line_capacity);
        }
        u32 capacity =
            path->line_capacity == 0 ? RASTER_INITIAL_LINE_CAPACITY : path->line_capacity * 2;
        Raster_Line *lines = PUSH_ARRAY_NO_ZERO(path->arena, Raster_Line, capacity);
        if (path->line_count > 0) {
            memcpy(lines, path->lines, sizeof(Raster_Line) * path->line_count);
        }
        path->lines = lines;
        path->line_capacity = capacity;
    }
    path->lines[path->line_count++] = (Raster_Line) {p0, p1};
}

// Sem move_to anterior, o contorno começa no ponto atual (de início, a origem).
static void raster_path_ensure_open(Raster_Path *path)
{
    if (!path->contour_open) {
        path->start = path->cursor;
        path->contour_open = true;
    }
}

void raster_move_to(Raster_Path *path, V2 point)
{
    ASSERT(path != nullptr);
    raster_close(path);
    path->start = point;
    path->cursor = point;
    path->contour_open = true;
}

void raster_line_to(Raster_Path *path, V2 point)
{
    ASSERT(path != nullptr);
    raster_path_ensure_open(path);
    raster_path_push_line(path, path->cursor, point);
    path->cursor = point;
}

void raster_quad_to(Raster_Path *path, V2 control, V2 point)
{
    ASSERT(path != nullptr);
    raster_path_ensure_open(path);
    V2 p0 = path->cursor;

    // B(t) = p0 + 2t(c - p0) + t²D, com D = p0 - 2c + p2. Como B'' = 2D é constante, cada
    // uma das n cordas de mesmo passo em t se afasta da curva no máximo |D| / (4n²); o menor
    // n com erro <= tolerance é ceil(sqrt(|D| / (4 tolerance))).
    V2 d = {p0.x - 2.0f * control.x + point.x, p0.y - 2.0f * control.y + point.y};
    f32 needed = sqrtf(sqrtf(d.x * d.x + d.y * d.y) / (4.0f * path->tolerance));
    u32 n = 1;
    if (needed > 1.0f) { // falso também para NaN: a reta única será descartada adiante
        n = needed >= (f32) RASTER_MAX_QUAD_LINES ? RASTER_MAX_QUAD_LINES : (u32) ceilf(needed);
    }

    V2 b = {2.0f * (control.x - p0.x), 2.0f * (control.y - p0.y)};
    V2 previous = p0;
    for (u32 i = 1; i < n; i++) {
        f32 t = (f32) i / (f32) n;
        V2 p = {p0.x + t * (b.x + t * d.x), p0.y + t * (b.y + t * d.y)};
        raster_path_push_line(path, previous, p);
        previous = p;
    }
    raster_path_push_line(path, previous, point);
    path->cursor = point;
}

void raster_close(Raster_Path *path)
{
    ASSERT(path != nullptr);
    if (path->contour_open) {
        raster_path_push_line(path, path->cursor, path->start);
        path->cursor = path->start;
        path->contour_open = false;
    }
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

static void raster_grid_add_line(Raster_Grid *grid, Raster_Line line)
{
    V2 a = line.p0;
    V2 b = line.p1;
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

// Soma de prefixo por linha: cobertura = round(min(1, |soma|) * 255).
static void raster_grid_resolve(const Raster_Grid *grid, u8 *coverage, i32 stride)
{
    for (i32 y = 0; y < grid->rows; y++) {
        const f32 *row = grid->cells + (u64) y * grid->row_cells;
        u8 *out = coverage + (i64) y * stride;
        f32 sum = 0.0f;
        for (i32 x = 0; x < grid->columns; x++) {
            sum += row[x];
            f32 amount = fabsf(sum);
            if (!(amount < 1.0f)) { // também segura NaN
                amount = 1.0f;
            }
            out[x] = (u8) (amount * 255.0f + 0.5f);
        }
    }
}

void raster_fill(Raster_Path *path, u8 *coverage, i32 width, i32 height, i32 stride)
{
    ASSERT(path != nullptr);
    raster_close(path);
    if (width <= 0 || height <= 0) {
        return;
    }
    ASSERT(coverage != nullptr && stride >= width);
    ASSERT(width <= RASTER_MAX_SIDE && height <= RASTER_MAX_SIDE);

    TempArena scratch = scratch_begin(&path->arena, 1);
    Raster_Grid grid = {
        .row_cells = (u64) width + 2,
        .columns = width,
        .rows = height,
        .width = (f32) width,
        .height = (f32) height,
    };
    grid.cells = PUSH_ARRAY(scratch.arena, f32, grid.row_cells * (u64) height);
    for (u32 i = 0; i < path->line_count; i++) {
        raster_grid_add_line(&grid, path->lines[i]);
    }
    raster_grid_resolve(&grid, coverage, stride);
    scratch_end(scratch);
}
