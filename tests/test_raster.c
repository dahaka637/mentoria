// test_raster.c — testes do rasterizador de contornos (src/raster).

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"

#include "test.h"

#include <float.h>
#include <stdlib.h>

#define MASK_SIDE 16

typedef struct Mask {
    u8 pixels[MASK_SIDE * MASK_SIDE];
} Mask;

static void path_polygon(Raster_Path *path, const V2 *points, u32 count)
{
    raster_move_to(path, points[0]);
    for (u32 i = 1; i < count; i++) {
        raster_line_to(path, points[i]);
    }
    raster_close(path);
}

static void path_rect(Raster_Path *path, f32 x0, f32 y0, f32 x1, f32 y1, bool clockwise)
{
    V2 cw[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    V2 ccw[4] = {{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}};
    path_polygon(path, clockwise ? cw : ccw, 4);
}

// Preenche uma máscara MASK_SIDE x MASK_SIDE; antes, suja os bytes para provar que todos são
// escritos.
static void fill_mask(Raster_Path *path, Mask *mask)
{
    memset(mask->pixels, 0xAB, sizeof(mask->pixels));
    raster_fill(path, mask->pixels, MASK_SIDE, MASK_SIDE, MASK_SIDE);
}

static u8 mask_at(const Mask *mask, i32 x, i32 y) { return mask->pixels[y * MASK_SIDE + x]; }

static f64 coverage_area(const u8 *coverage, i32 width, i32 height, i32 stride)
{
    u64 sum = 0;
    for (i32 y = 0; y < height; y++) {
        for (i32 x = 0; x < width; x++) {
            sum += coverage[y * stride + x];
        }
    }
    return (f64) sum / 255.0;
}

// Verifica que todos os pixels de [x0, x1) × [y0, y1) valem `inside` e os demais, `outside`.
static bool mask_matches_box(const Mask *mask, i32 x0, i32 y0, i32 x1, i32 y1, u8 inside,
                             u8 outside)
{
    for (i32 y = 0; y < MASK_SIDE; y++) {
        for (i32 x = 0; x < MASK_SIDE; x++) {
            bool in = x >= x0 && x < x1 && y >= y0 && y < y1;
            if (mask_at(mask, x, y) != (in ? inside : outside)) {
                return false;
            }
        }
    }
    return true;
}

TEST(test_aligned_square)
{
    Arena *arena = arena_create(0);
    Raster_Path path;
    Mask mask;
    for (int clockwise = 0; clockwise < 2; clockwise++) {
        raster_path_begin(&path, arena, 0.0f);
        path_rect(&path, 3.0f, 4.0f, 9.0f, 12.0f, clockwise != 0);
        fill_mask(&path, &mask);
        CHECK(mask_matches_box(&mask, 3, 4, 9, 12, 255, 0));
    }
    arena_destroy(arena);
}

TEST(test_half_pixel_edges)
{
    Arena *arena = arena_create(0);
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 2.5f, 3.5f, 8.5f, 9.5f, true);
    Mask mask;
    fill_mask(&path, &mask);
    CHECK_EQ_INT(mask_at(&mask, 5, 6), 255); // interior
    CHECK_EQ_INT(mask_at(&mask, 2, 6), 128); // borda esquerda: meio pixel
    CHECK_EQ_INT(mask_at(&mask, 8, 6), 128); // borda direita
    CHECK_EQ_INT(mask_at(&mask, 5, 3), 128); // borda de cima
    CHECK_EQ_INT(mask_at(&mask, 5, 9), 128); // borda de baixo
    CHECK_EQ_INT(mask_at(&mask, 2, 3), 64);  // canto: um quarto
    CHECK_EQ_INT(mask_at(&mask, 8, 9), 64);  // canto oposto
    CHECK_EQ_INT(mask_at(&mask, 1, 6), 0);   // fora
    CHECK_EQ_INT(mask_at(&mask, 9, 6), 0);   // fora
    CHECK_EQ_INT(mask_at(&mask, 5, 10), 0);  // fora
    CHECK_NEAR(coverage_area(mask.pixels, MASK_SIDE, MASK_SIDE, MASK_SIDE), 36.0,
               0.06); // bordas 127,5 e cantos 63,75 arredondam para cima
    arena_destroy(arena);
}

TEST(test_triangle_areas)
{
    // Triângulos com vértices fracionários e lados em todas as direções.
    static const V2 triangles[][3] = {
        {{1.0f, 1.0f}, {15.0f, 2.5f}, {6.25f, 14.75f}},
        {{0.3f, 15.7f}, {7.9f, 0.2f}, {15.6f, 15.1f}},
        {{2.2f, 2.2f}, {2.7f, 13.9f}, {13.4f, 8.1f}},
        {{14.9f, 0.1f}, {0.1f, 7.3f}, {12.0f, 15.9f}},
        {{4.0f, 4.0f}, {12.0f, 4.0f}, {8.0f, 4.5f}}, // achatado
    };
    Arena *arena = arena_create(0);
    for (u32 i = 0; i < ARRAY_COUNT(triangles); i++) {
        const V2 *t = triangles[i];
        f64 area = 0.5 * fabs((f64) (t[1].x - t[0].x) * (f64) (t[2].y - t[0].y) -
                              (f64) (t[2].x - t[0].x) * (f64) (t[1].y - t[0].y));
        Raster_Path path;
        raster_path_begin(&path, arena, 0.0f);
        path_polygon(&path, t, 3);
        Mask mask;
        fill_mask(&path, &mask);
        f64 measured = coverage_area(mask.pixels, MASK_SIDE, MASK_SIDE, MASK_SIDE);
        // 0,5% da área, mais o arredondamento para 8 bits nos pixels da borda.
        CHECK_NEAR(measured, area, area * 0.005 + 0.05);
    }
    arena_destroy(arena);
}

// Círculo de `arcs` arcos quadráticos (controle sobre a bissetriz, a r / cos(θ/2) do centro).
// Devolve a área exata da figura de quadráticas (teorema de Green: cada arco contribui
// (2 P0×P1 + 2 P1×P2 + P0×P2) / 6).
static f64 path_circle(Raster_Path *path, V2 center, f32 radius, u32 arcs)
{
    f64 step = 2.0 * 3.14159265358979323846 / (f64) arcs;
    f64 control_radius = (f64) radius / cos(step / 2.0);
    f64 area = 0.0;
    V2 p0 = {center.x + radius, center.y};
    raster_move_to(path, p0);
    for (u32 i = 0; i < arcs; i++) {
        f64 a1 = step * (f64) (i + 1);
        f64 am = a1 - step / 2.0;
        V2 c = {center.x + (f32) (control_radius * cos(am)),
                center.y + (f32) (control_radius * sin(am))};
        V2 p2 = {center.x + (f32) ((f64) radius * cos(a1)),
                 center.y + (f32) ((f64) radius * sin(a1))};
        if (i + 1 == arcs) {
            p2 = (V2) {center.x + radius, center.y};
        }
        raster_quad_to(path, c, p2);
        V2 q0 = v2_sub(p0, center);
        V2 q1 = v2_sub(c, center);
        V2 q2 = v2_sub(p2, center);
        f64 cross01 = (f64) q0.x * (f64) q1.y - (f64) q0.y * (f64) q1.x;
        f64 cross12 = (f64) q1.x * (f64) q2.y - (f64) q1.y * (f64) q2.x;
        f64 cross02 = (f64) q0.x * (f64) q2.y - (f64) q0.y * (f64) q2.x;
        area += (2.0 * cross01 + 2.0 * cross12 + cross02) / 6.0;
        p0 = p2;
    }
    raster_close(path);
    return fabs(area);
}

TEST(test_circle_of_quadratics_area)
{
    Arena *arena = arena_create(0);
    enum {
        SIDE = 208
    };
    u8 *pixels = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    f64 circle = 3.14159265358979323846 * 100.0 * 100.0;

    // Tolerância padrão: a área fica a menos de 0,5% da geométrica.
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    f64 exact = path_circle(&path, v2(104.0f, 104.0f), 100.0f, 16);
    raster_fill(&path, pixels, SIDE, SIDE, SIDE);
    f64 measured = coverage_area(pixels, SIDE, SIDE, SIDE);
    CHECK_NEAR(measured, circle, circle * 0.005);
    CHECK_NEAR(measured, exact, exact * 0.005);
    f64 default_error = fabs(measured - exact);

    // Tolerância menor: mais retas por curva e erro menor.
    u32 default_lines = path.line_count;
    raster_path_begin(&path, arena, 0.02f);
    (void) path_circle(&path, v2(104.0f, 104.0f), 100.0f, 16);
    raster_fill(&path, pixels, SIDE, SIDE, SIDE);
    measured = coverage_area(pixels, SIDE, SIDE, SIDE);
    CHECK(path.line_count > default_lines);
    CHECK(fabs(measured - exact) < default_error);
    CHECK_NEAR(measured, exact, exact * 0.0005);
    arena_destroy(arena);
}

// Distância do ponto p ao segmento ab.
static f32 distance_to_segment(V2 p, V2 a, V2 b)
{
    V2 ab = v2_sub(b, a);
    V2 ap = v2_sub(p, a);
    f32 length_sq = ab.x * ab.x + ab.y * ab.y;
    f32 t = length_sq > 0.0f ? f32_clamp((ap.x * ab.x + ap.y * ab.y) / length_sq, 0.0f, 1.0f) : 0;
    V2 closest = v2_add(a, v2_scale(ab, t));
    V2 d = v2_sub(p, closest);
    return sqrtf(d.x * d.x + d.y * d.y);
}

TEST(test_flattening_tolerance)
{
    // Curvas assimétricas: nenhuma corda sai exatamente horizontal (essas seriam descartadas
    // pelo caminho e a medição de distância abaixo não as encontraria).
    static const V2 curves[][3] = {
        {{0.0f, 0.0f}, {60.0f, 80.0f}, {100.0f, 10.0f}},
        {{3.0f, 3.0f}, {3.5f, 9.0f}, {4.2f, 3.7f}},
        {{0.0f, 0.0f}, {200.0f, 0.0f}, {0.0f, 1.0f}}, // quase uma dobra
        {{10.0f, 10.0f}, {10.2f, 10.3f}, {10.4f, 10.1f}},
    };
    static const f32 tolerances[] = {0.2f, 0.05f, 1.0f};
    Arena *arena = arena_create(0);
    for (u32 c = 0; c < ARRAY_COUNT(curves); c++) {
        for (u32 k = 0; k < ARRAY_COUNT(tolerances); k++) {
            const V2 *q = curves[c];
            Raster_Path path;
            raster_path_begin(&path, arena, tolerances[k]);
            raster_move_to(&path, q[0]);
            raster_quad_to(&path, q[1], q[2]);
            f32 worst = 0.0f;
            for (u32 i = 0; i <= 1000; i++) {
                f32 t = (f32) i / 1000.0f;
                f32 u = 1.0f - t;
                V2 p = {u * u * q[0].x + 2.0f * u * t * q[1].x + t * t * q[2].x,
                        u * u * q[0].y + 2.0f * u * t * q[1].y + t * t * q[2].y};
                f32 best = INFINITY;
                for (u32 l = 0; l < path.line_count; l++) {
                    best = MIN(best, distance_to_segment(p, path.lines[l].p0, path.lines[l].p1));
                }
                worst = MAX(worst, best);
            }
            CHECK(worst <= tolerances[k] * 1.001f + 1e-4f);
            // E sem retas demais: o número vem do desvio da curva.
            f32 dx = q[0].x - 2.0f * q[1].x + q[2].x;
            f32 dy = q[0].y - 2.0f * q[1].y + q[2].y;
            f32 needed = ceilf(sqrtf(sqrtf(dx * dx + dy * dy) / (4.0f * tolerances[k])));
            CHECK(path.line_count <= (u32) MAX(needed, 1.0f));
        }
    }
    arena_destroy(arena);
}

TEST(test_orientation_independent)
{
    Arena *arena = arena_create(0);
    static const V2 shape[] = {
        {1.3f, 2.1f}, {12.7f, 1.4f}, {14.2f, 9.9f}, {7.5f, 14.6f}, {2.2f, 11.3f}};
    V2 reversed[ARRAY_COUNT(shape)];
    for (u32 i = 0; i < ARRAY_COUNT(shape); i++) {
        reversed[i] = shape[ARRAY_COUNT(shape) - 1 - i];
    }
    Raster_Path path;
    Mask forward_mask;
    Mask backward_mask;
    // Retas: o mesmo segmento nas duas direções deposita valores exatamente opostos.
    raster_path_begin(&path, arena, 0.0f);
    path_polygon(&path, shape, ARRAY_COUNT(shape));
    fill_mask(&path, &forward_mask);
    raster_path_begin(&path, arena, 0.0f);
    path_polygon(&path, reversed, ARRAY_COUNT(reversed));
    fill_mask(&path, &backward_mask);
    CHECK(memcmp(forward_mask.pixels, backward_mask.pixels, sizeof(forward_mask.pixels)) == 0);

    // Curva: percorrida ao contrário, os pontos do achatamento saem com arredondamento
    // diferente; a cobertura pode variar no máximo 1 nível.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(1.5f, 13.0f));
    raster_quad_to(&path, v2(8.0f, -6.0f), v2(14.5f, 13.0f)); // contorno aberto: fill fecha
    fill_mask(&path, &forward_mask);
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(14.5f, 13.0f));
    raster_quad_to(&path, v2(8.0f, -6.0f), v2(1.5f, 13.0f));
    fill_mask(&path, &backward_mask);
    i32 worst = 0;
    for (u32 i = 0; i < ARRAY_COUNT(forward_mask.pixels); i++) {
        worst = MAX(worst, abs((i32) forward_mask.pixels[i] - (i32) backward_mask.pixels[i]));
    }
    CHECK(worst <= 1);
    CHECK(coverage_area(forward_mask.pixels, MASK_SIDE, MASK_SIDE, MASK_SIDE) > 50.0);
    arena_destroy(arena);
}

TEST(test_hole)
{
    Arena *arena = arena_create(0);
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 2.0f, 2.0f, 14.0f, 14.0f, true);
    path_rect(&path, 5.0f, 5.0f, 11.0f, 11.0f, false); // contorno interno invertido
    Mask mask;
    fill_mask(&path, &mask);
    bool ok = true;
    for (i32 y = 0; y < MASK_SIDE; y++) {
        for (i32 x = 0; x < MASK_SIDE; x++) {
            bool outer = x >= 2 && x < 14 && y >= 2 && y < 14;
            bool hole = x >= 5 && x < 11 && y >= 5 && y < 11;
            ok = ok && mask_at(&mask, x, y) == (outer && !hole ? 255 : 0);
        }
    }
    CHECK(ok);
    arena_destroy(arena);
}

TEST(test_partially_outside)
{
    Arena *arena = arena_create(0);
    Raster_Path path;
    Mask mask;

    // Começa à esquerda e acima, entra na máscara.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, -20.0f, -7.0f, 5.0f, 6.0f, true);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, 5, 6, 255, 0));

    // Sai pela direita e por baixo.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 9.0f, 11.0f, 40.0f, 90.0f, false);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 9, 11, MASK_SIDE, MASK_SIDE, 255, 0));

    // Atravessa a máscara de cima a baixo.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 4.0f, -100.0f, 7.0f, 100.0f, true);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 4, 0, 7, MASK_SIDE, 255, 0));

    // Borda esquerda fora e borda direita no meio de um pixel.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, -30.0f, 2.0f, 3.5f, 8.0f, true);
    fill_mask(&path, &mask);
    CHECK_EQ_INT(mask_at(&mask, 0, 2), 255);
    CHECK_EQ_INT(mask_at(&mask, 2, 7), 255);
    CHECK_EQ_INT(mask_at(&mask, 3, 5), 128);
    CHECK_EQ_INT(mask_at(&mask, 4, 5), 0);
    CHECK_EQ_INT(mask_at(&mask, 0, 8), 0);

    // Reta inclinada que cruza a coluna 0: a forma à esquerda dela entra só de y = 8 em
    // diante (x da reta = -4 + y/2). Área dentro da máscara = ∫ de 8 a 16 de (-4 + y/2) dy = 16.
    raster_path_begin(&path, arena, 0.0f);
    static const V2 wedge[] = {{-4.0f, 0.0f}, {4.0f, 16.0f}, {-50.0f, 16.0f}, {-50.0f, 0.0f}};
    path_polygon(&path, wedge, ARRAY_COUNT(wedge));
    fill_mask(&path, &mask);
    CHECK_NEAR(coverage_area(mask.pixels, MASK_SIDE, MASK_SIDE, MASK_SIDE), 16.0, 0.05);
    bool top_empty = true;
    for (i32 y = 0; y < 8; y++) {
        for (i32 x = 0; x < MASK_SIDE; x++) {
            top_empty = top_empty && mask_at(&mask, x, y) == 0;
        }
    }
    CHECK(top_empty);
    CHECK_EQ_INT(mask_at(&mask, 0, 15), 255);
    CHECK(mask_at(&mask, 3, 15) > 0 && mask_at(&mask, 3, 15) < 255);

    // Inteiramente fora: nada.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 20.0f, 2.0f, 30.0f, 8.0f, true);
    path_rect(&path, 2.0f, -9.0f, 8.0f, -1.0f, true);
    path_rect(&path, 2.0f, 17.0f, 8.0f, 30.0f, true);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, 0, 0, 255, 0));

    // Inteiramente à esquerda: sem cobertura (as duas bordas verticais se anulam).
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, -9.0f, 2.0f, -1.0f, 8.0f, true);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, 0, 0, 255, 0));
    arena_destroy(arena);
}

TEST(test_stride_and_dimensions)
{
    Arena *arena = arena_create(0);
    enum {
        WIDTH = 5,
        HEIGHT = 3,
        STRIDE = 8
    };
    u8 pixels[STRIDE * HEIGHT];
    memset(pixels, 0x5A, sizeof(pixels));
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 1.0f, 0.0f, 4.0f, 3.0f, true);
    raster_fill(&path, pixels, WIDTH, HEIGHT, STRIDE);
    bool ok = true;
    for (i32 y = 0; y < HEIGHT; y++) {
        for (i32 x = 0; x < STRIDE; x++) {
            u8 expected = x >= WIDTH ? 0x5A : (x >= 1 && x < 4 ? 255 : 0);
            ok = ok && pixels[y * STRIDE + x] == expected;
        }
    }
    CHECK(ok); // os bytes entre width e stride não são tocados

    // Dimensões nulas ou negativas não escrevem nada.
    memset(pixels, 0x5A, sizeof(pixels));
    raster_fill(&path, pixels, 0, HEIGHT, STRIDE);
    raster_fill(&path, pixels, WIDTH, -1, STRIDE);
    raster_fill(&path, nullptr, 0, 0, 0);
    CHECK(pixels[0] == 0x5A && pixels[STRIDE * HEIGHT - 1] == 0x5A);
    arena_destroy(arena);
}

TEST(test_empty_and_degenerate)
{
    Arena *arena = arena_create(0);
    Raster_Path path;
    Mask mask;

    raster_path_begin(&path, arena, 0.0f);
    fill_mask(&path, &mask); // caminho vazio
    CHECK(mask_matches_box(&mask, 0, 0, 0, 0, 255, 0));

    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(3.0f, 3.0f)); // só um ponto
    raster_move_to(&path, v2(5.0f, 5.0f));
    raster_line_to(&path, v2(5.0f, 5.0f)); // reta de comprimento zero
    raster_move_to(&path, v2(1.0f, 1.0f));
    raster_line_to(&path, v2(9.0f, 9.0f)); // ida e volta: área zero
    raster_line_to(&path, v2(1.0f, 1.0f));
    static const V2 collinear[] = {{2.0f, 2.0f}, {6.0f, 6.0f}, {12.0f, 12.0f}};
    path_polygon(&path, collinear, ARRAY_COUNT(collinear));
    raster_move_to(&path, v2(2.0f, 7.0f));
    raster_quad_to(&path, v2(2.0f, 7.0f), v2(2.0f, 7.0f)); // curva degenerada
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, 0, 0, 255, 0));

    // line_to sem move_to começa na origem.
    raster_path_begin(&path, arena, 0.0f);
    raster_line_to(&path, v2(8.0f, 0.0f));
    raster_line_to(&path, v2(8.0f, 8.0f));
    raster_line_to(&path, v2(0.0f, 8.0f));
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, 8, 8, 255, 0));
    arena_destroy(arena);
}

TEST(test_huge_and_non_finite)
{
    Arena *arena = arena_create(0);
    Raster_Path path;
    Mask mask;

    // Retângulo gigantesco: a máscara inteira fica coberta.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, -1e30f, -1e30f, 1e30f, 1e30f, true);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, MASK_SIDE, MASK_SIDE, 255, 0));

    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, -FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX, false);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 0, 0, MASK_SIDE, MASK_SIDE, 255, 0));

    // Vértices enormes misturados com normais, curvas absurdas, NaN e infinitos: nada pode
    // quebrar e o resultado é determinístico.
    static const f32 weird[] = {1e30f, -1e30f, 3e38f, -3e38f, 1e-30f, 7.5f, 0.0f, 16.0f};
    u64 seed = 12345;
    Mask first;
    for (int round = 0; round < 2; round++) {
        seed = 12345;
        raster_path_begin(&path, arena, 0.0f);
        for (int i = 0; i < 400; i++) {
            seed = hash_u64(seed + 1);
            V2 p = {weird[seed % ARRAY_COUNT(weird)], weird[(seed >> 8u) % ARRAY_COUNT(weird)]};
            V2 c = {weird[(seed >> 16u) % ARRAY_COUNT(weird)],
                    weird[(seed >> 24u) % ARRAY_COUNT(weird)]};
            switch ((seed >> 32u) % 4) {
            case 0:
                raster_move_to(&path, p);
                break;
            case 1:
                raster_line_to(&path, p);
                break;
            case 2:
                raster_quad_to(&path, c, p);
                break;
            default:
                raster_close(&path);
                break;
            }
        }
        raster_line_to(&path, v2(NAN, 3.0f));
        raster_line_to(&path, v2(4.0f, INFINITY));
        raster_quad_to(&path, v2(NAN, NAN), v2(5.0f, 5.0f));
        raster_quad_to(&path, v2(-INFINITY, 2.0f), v2(9.0f, 1.0f));
        fill_mask(&path, round == 0 ? &first : &mask);
    }
    CHECK(memcmp(first.pixels, mask.pixels, sizeof(mask.pixels)) == 0);

    // Um contorno válido junto de lixo descartado continua correto.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(NAN, NAN));
    raster_line_to(&path, v2(INFINITY, 1.0f));
    path_rect(&path, 2.0f, 2.0f, 6.0f, 6.0f, true);
    fill_mask(&path, &mask);
    CHECK(mask_matches_box(&mask, 2, 2, 6, 6, 255, 0));
    arena_destroy(arena);
}

TEST(test_path_growth)
{
    // Polígono de 20 000 lados (quase um círculo): o vetor de retas dobra muitas vezes.
    Arena *arena = arena_create(KB(64));
    enum {
        SIDES = 20000,
        SIDE = 64
    };
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    f64 step = 2.0 * 3.14159265358979323846 / (f64) SIDES;
    raster_move_to(&path, v2(32.0f + 30.0f, 32.0f));
    for (u32 i = 1; i < SIDES; i++) {
        raster_line_to(&path, v2(32.0f + (f32) (30.0 * cos(step * (f64) i)),
                                 32.0f + (f32) (30.0 * sin(step * (f64) i))));
    }
    raster_close(&path);
    CHECK(path.line_count > SIDES - 64); // só as horizontais exatas são descartadas
    CHECK(path.line_capacity >= path.line_count);
    u8 *pixels = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    raster_fill(&path, pixels, SIDE, SIDE, SIDE);
    f64 area = 3.14159265358979323846 * 30.0 * 30.0;
    CHECK_NEAR(coverage_area(pixels, SIDE, SIDE, SIDE), area, area * 0.002);
    arena_destroy(arena);
}

TEST(test_scratch_conflict)
{
    // O caminho pode viver numa arena de rascunho: raster_fill usa a outra.
    TempArena scratch = scratch_begin(nullptr, 0);
    Raster_Path path;
    raster_path_begin(&path, scratch.arena, 0.0f);
    path_rect(&path, 1.0f, 1.0f, 15.0f, 15.0f, true);
    u64 before = arena_pos(scratch.arena);
    Mask mask;
    fill_mask(&path, &mask);
    CHECK_EQ_INT(arena_pos(scratch.arena), before);
    CHECK(mask_matches_box(&mask, 1, 1, 15, 15, 255, 0));
    scratch_end(scratch);
}

int main(void)
{
    RUN_TEST(test_aligned_square);
    RUN_TEST(test_half_pixel_edges);
    RUN_TEST(test_triangle_areas);
    RUN_TEST(test_circle_of_quadratics_area);
    RUN_TEST(test_flattening_tolerance);
    RUN_TEST(test_orientation_independent);
    RUN_TEST(test_hole);
    RUN_TEST(test_partially_outside);
    RUN_TEST(test_stride_and_dimensions);
    RUN_TEST(test_empty_and_degenerate);
    RUN_TEST(test_huge_and_non_finite);
    RUN_TEST(test_path_growth);
    RUN_TEST(test_scratch_conflict);
    scratch_release_thread();
    return test_finish("raster");
}
