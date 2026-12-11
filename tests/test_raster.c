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
    u32 default_points = path.point_count;
    raster_path_begin(&path, arena, 0.02f);
    (void) path_circle(&path, v2(104.0f, 104.0f), 100.0f, 16);
    raster_fill(&path, pixels, SIDE, SIDE, SIDE);
    measured = coverage_area(pixels, SIDE, SIDE, SIDE);
    CHECK(path.point_count > default_points);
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
                for (u32 l = 0; l + 1 < path.point_count; l++) {
                    best = MIN(best, distance_to_segment(p, path.points[l], path.points[l + 1]));
                }
                worst = MAX(worst, best);
            }
            CHECK(worst <= tolerances[k] * 1.001f + 1e-4f);
            // E sem retas demais: o número vem do desvio da curva.
            f32 dx = q[0].x - 2.0f * q[1].x + q[2].x;
            f32 dy = q[0].y - 2.0f * q[1].y + q[2].y;
            f32 needed = ceilf(sqrtf(sqrtf(dx * dx + dy * dy) / (4.0f * tolerances[k])));
            CHECK(path.point_count - 1 <= (u32) MAX(needed, 1.0f));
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
    // Polígono de 20 000 lados (quase um círculo): o vetor de pontos dobra muitas vezes.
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
    CHECK_EQ_INT(path.point_count, SIDES);
    CHECK(path.point_capacity >= path.point_count);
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

TEST(test_cubic_flattening)
{
    // As cordas de uma cúbica ficam a até `tolerance` da curva, sem retas demais.
    static const V2 curves[][4] = {
        {{0.0f, 0.0f}, {30.0f, 90.0f}, {70.0f, -40.0f}, {100.0f, 10.0f}},
        {{5.0f, 5.0f}, {5.5f, 9.0f}, {6.0f, 2.0f}, {7.0f, 6.0f}},
        {{0.0f, 0.0f}, {100.0f, 0.0f}, {0.0f, 100.0f}, {100.0f, 100.0f}},
    };
    static const f32 tolerances[] = {0.2f, 0.05f, 1.0f};
    Arena *arena = arena_create(0);
    for (u32 c = 0; c < ARRAY_COUNT(curves); c++) {
        for (u32 k = 0; k < ARRAY_COUNT(tolerances); k++) {
            const V2 *q = curves[c];
            Raster_Path path;
            raster_path_begin(&path, arena, tolerances[k]);
            raster_move_to(&path, q[0]);
            raster_cubic_to(&path, q[1], q[2], q[3]);
            f32 worst = 0.0f;
            for (u32 i = 0; i <= 2000; i++) {
                f32 t = (f32) i / 2000.0f;
                f32 u = 1.0f - t;
                f32 w0 = u * u * u, w1 = 3.0f * u * u * t, w2 = 3.0f * u * t * t, w3 = t * t * t;
                V2 p = {w0 * q[0].x + w1 * q[1].x + w2 * q[2].x + w3 * q[3].x,
                        w0 * q[0].y + w1 * q[1].y + w2 * q[2].y + w3 * q[3].y};
                f32 best = INFINITY;
                for (u32 l = 0; l + 1 < path.point_count; l++) {
                    best = MIN(best, distance_to_segment(p, path.points[l], path.points[l + 1]));
                }
                worst = MAX(worst, best);
            }
            CHECK(worst <= tolerances[k] * 1.001f + 1e-4f);
            CHECK(path.point_count - 1 <= RASTER_MAX_CURVE_LINES);
            CHECK(path.point_count > 2);
        }
    }
    // A cúbica degenerada numa reta vira uma reta só.
    Raster_Path line;
    raster_path_begin(&line, arena, 0.2f);
    raster_move_to(&line, v2(0, 0));
    raster_cubic_to(&line, v2(1, 1), v2(2, 2), v2(3, 3));
    CHECK_EQ_INT(line.point_count, 2);
    arena_destroy(arena);
}

TEST(test_fill_rules)
{
    // Dois quadrados no mesmo sentido, um dentro do outro: não-zero enche tudo, par-ímpar fura.
    Arena *arena = arena_create(0);
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 2.0f, 2.0f, 14.0f, 14.0f, true);
    path_rect(&path, 5.0f, 5.0f, 11.0f, 11.0f, true);
    Mask mask;
    raster_fill_area(&path, mask.pixels, (RectI) {0, 0, MASK_SIDE, MASK_SIDE}, MASK_SIDE,
                     RASTER_NONZERO);
    CHECK(mask_matches_box(&mask, 2, 2, 14, 14, 255, 0));
    raster_fill_area(&path, mask.pixels, (RectI) {0, 0, MASK_SIDE, MASK_SIDE}, MASK_SIDE,
                     RASTER_EVENODD);
    CHECK_EQ_INT(mask_at(&mask, 3, 3), 255);
    CHECK_EQ_INT(mask_at(&mask, 8, 8), 0);
    CHECK_NEAR(coverage_area(mask.pixels, MASK_SIDE, MASK_SIDE, MASK_SIDE), 144.0 - 36.0, 0.01);
    // Em sentidos opostos, as duas regras furam.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 2.0f, 2.0f, 14.0f, 14.0f, true);
    path_rect(&path, 5.0f, 5.0f, 11.0f, 11.0f, false);
    raster_fill_area(&path, mask.pixels, (RectI) {0, 0, MASK_SIDE, MASK_SIDE}, MASK_SIDE,
                     RASTER_NONZERO);
    CHECK_EQ_INT(mask_at(&mask, 8, 8), 0);
    // Três voltas: par-ímpar enche (ímpar), não-zero também.
    raster_path_begin(&path, arena, 0.0f);
    for (u32 i = 0; i < 3; i++) {
        path_rect(&path, 4.0f, 4.0f, 12.0f, 12.0f, true);
    }
    raster_fill_area(&path, mask.pixels, (RectI) {0, 0, MASK_SIDE, MASK_SIDE}, MASK_SIDE,
                     RASTER_EVENODD);
    CHECK(mask_matches_box(&mask, 4, 4, 12, 12, 255, 0));
    arena_destroy(arena);
}

TEST(test_fill_area_offset)
{
    // A máscara de um trecho é o mesmo trecho da máscara inteira, com o caminho onde está.
    Arena *arena = arena_create(0);
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    (void) path_circle(&path, v2(30.3f, 20.7f), 17.2f, 12);
    enum {
        W = 64,
        H = 48
    };
    u8 *full = PUSH_ARRAY(arena, u8, W * H);
    raster_fill(&path, full, W, H, W);
    RectI area = {13, 9, 41, 33};
    i32 aw = area.x1 - area.x0;
    i32 ah = area.y1 - area.y0;
    u8 *part = PUSH_ARRAY(arena, u8, aw * ah);
    raster_fill_area(&path, part, area, aw, RASTER_NONZERO);
    bool same = true;
    for (i32 y = 0; y < ah; y++) {
        for (i32 x = 0; x < aw; x++) {
            i32 a = part[y * aw + x];
            i32 b = full[(y + area.y0) * W + x + area.x0];
            same = same && abs(a - b) <= 1;
        }
    }
    CHECK(same);
    Rect box = raster_path_bounds(&path);
    CHECK(box.x0 < 13.2f && box.x1 > 47.4f && box.y0 < 3.6f && box.y1 > 37.8f);
    Raster_Path empty;
    raster_path_begin(&empty, arena, 0.0f);
    CHECK(rect_is_empty(raster_path_bounds(&empty)));
    arena_destroy(arena);
}

// A área coberta pelo traço de `path` numa máscara SIDE × SIDE.
static f64 stroke_area(Raster_Path *path, const Raster_Stroke *style, u8 *pixels, i32 side)
{
    Raster_Path out;
    raster_path_begin(&out, path->arena, 0.01f);
    raster_stroke(path, &out, style);
    raster_fill(&out, pixels, side, side, side);
    return coverage_area(pixels, side, side, side);
}

TEST(test_stroke_caps_and_joins)
{
    Arena *arena = arena_create(0);
    enum {
        SIDE = 64
    };
    u8 *pixels = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    Raster_Stroke style = {.width = 4.0f, .miter_limit = 4.0f};
    Raster_Path path;

    // Uma reta de 30 px: as três pontas.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(10.0f, 20.0f));
    raster_line_to(&path, v2(40.0f, 20.0f));
    style.cap = RASTER_CAP_BUTT;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 120.0, 0.05);
    style.cap = RASTER_CAP_SQUARE;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 136.0, 0.05);
    style.cap = RASTER_CAP_ROUND;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 120.0 + 3.14159265 * 4.0, 0.1);

    // Um anel quadrado fechado (lado 30 no eixo do traço): por fora 34, por dentro 26.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 15.0f, 15.0f, 45.0f, 45.0f, true);
    style.cap = RASTER_CAP_BUTT;
    style.join = RASTER_JOIN_MITER;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 34.0 * 34.0 - 26.0 * 26.0, 0.05);
    CHECK_EQ_INT(pixels[30 * SIDE + 30], 0); // o meio do anel fica vazio
    // Chanfrado: cada canto de fora perde um triângulo de 2 × 2.
    style.join = RASTER_JOIN_BEVEL;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 34.0 * 34.0 - 26.0 * 26.0 - 8.0, 0.05);
    // Redondo: cada canto de fora é um quarto de disco de raio 2.
    style.join = RASTER_JOIN_ROUND;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE),
               34.0 * 34.0 - 26.0 * 26.0 - 16.0 + 4.0 * 3.14159265, 0.1);
    // No sentido contrário, o mesmo anel.
    raster_path_begin(&path, arena, 0.0f);
    path_rect(&path, 15.0f, 15.0f, 45.0f, 45.0f, false);
    style.join = RASTER_JOIN_MITER;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 34.0 * 34.0 - 26.0 * 26.0, 0.05);

    // A ponta de um ângulo agudo passa do limite e vira chanfro; com limite alto, fica em ponta.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(10.0f, 50.0f));
    raster_line_to(&path, v2(50.0f, 30.0f));
    raster_line_to(&path, v2(10.0f, 40.0f));
    style.join = RASTER_JOIN_MITER;
    style.miter_limit = 4.0f;
    f64 beveled = stroke_area(&path, &style, pixels, SIDE);
    style.miter_limit = 50.0f;
    f64 mitered = stroke_area(&path, &style, pixels, SIDE);
    CHECK(mitered > beveled + 10.0);
    // Sem furo no lado de dentro da dobra (os pixels na bissetriz, perto da ponta).
    CHECK_EQ_INT(pixels[31 * SIDE + 45], 255);
    CHECK_EQ_INT(pixels[32 * SIDE + 42], 255);
    arena_destroy(arena);
}

TEST(test_stroke_union_and_dots)
{
    Arena *arena = arena_create(0);
    enum {
        SIDE = 64
    };
    u8 *pixels = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    Raster_Stroke style = {.width = 4.0f, .cap = RASTER_CAP_BUTT, .miter_limit = 4.0f};

    // Um X em dois contornos: o cruzamento soma, não fura.
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(10.0f, 10.0f));
    raster_line_to(&path, v2(50.0f, 50.0f));
    raster_move_to(&path, v2(50.0f, 10.0f));
    raster_line_to(&path, v2(10.0f, 50.0f));
    f64 area = stroke_area(&path, &style, pixels, SIDE);
    CHECK_EQ_INT(pixels[30 * SIDE + 30], 255);
    f64 each = 4.0 * sqrt(2.0) * 40.0;
    CHECK_NEAR(area, 2.0 * each - 16.0, 1.0); // as duas tiras menos o quadrado do meio

    // Uma reta que volta sobre si mesma não fura.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(10.0f, 30.0f));
    raster_line_to(&path, v2(50.0f, 30.0f));
    raster_line_to(&path, v2(20.0f, 30.0f));
    (void) stroke_area(&path, &style, pixels, SIDE);
    CHECK_EQ_INT(pixels[30 * SIDE + 30], 255);
    CHECK_EQ_INT(pixels[30 * SIDE + 15], 255);

    // Contorno de comprimento zero: o ponto redondo ou quadrado; com a ponta reta, nada.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(30.0f, 30.0f));
    raster_line_to(&path, v2(30.0f, 30.0f));
    style.cap = RASTER_CAP_ROUND;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 3.14159265 * 4.0, 0.1);
    style.cap = RASTER_CAP_SQUARE;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 16.0, 0.01);
    style.cap = RASTER_CAP_BUTT;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 0.0, 0.001);
    // Só o move_to: nada, nem com ponta redonda.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(30.0f, 30.0f));
    style.cap = RASTER_CAP_ROUND;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 0.0, 0.001);
    // Largura zero ou NaN: nada.
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(10.0f, 30.0f));
    raster_line_to(&path, v2(50.0f, 30.0f));
    style.width = 0.0f;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 0.0, 0.001);
    style.width = NAN;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 0.0, 0.001);
    arena_destroy(arena);
}

TEST(test_stroke_dashes)
{
    Arena *arena = arena_create(0);
    enum {
        SIDE = 64
    };
    u8 *pixels = PUSH_ARRAY(arena, u8, SIDE * SIDE);
    Raster_Path path;
    raster_path_begin(&path, arena, 0.0f);
    raster_move_to(&path, v2(2.0f, 20.0f));
    raster_line_to(&path, v2(26.0f, 20.0f)); // 24 px
    f32 dashes[] = {4.0f, 4.0f};
    Raster_Stroke style = {
        .width = 2.0f, .cap = RASTER_CAP_BUTT, .dashes = dashes, .dash_count = 2};
    // Três traços de 4 px.
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 3.0 * 4.0 * 2.0, 0.05);
    CHECK_EQ_INT(pixels[20 * SIDE + 3], 255);
    CHECK_EQ_INT(pixels[20 * SIDE + 7], 0);
    // Deslocado em 2: começa no meio de um traço (2 px), depois dois inteiros e mais 2 px.
    style.dash_offset = 2.0f;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), (2.0 + 4.0 + 4.0 + 2.0) * 2.0, 0.05);
    CHECK_EQ_INT(pixels[20 * SIDE + 3], 255);
    CHECK_EQ_INT(pixels[20 * SIDE + 5], 0);
    // Deslocamento negativo vale o mesmo que o positivo equivalente.
    style.dash_offset = -6.0f;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), (2.0 + 4.0 + 4.0 + 2.0) * 2.0, 0.05);
    // Lista ímpar repete: {4} = {4, 4}.
    f32 odd[] = {4.0f};
    style.dashes = odd;
    style.dash_count = 1;
    style.dash_offset = 0.0f;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 3.0 * 4.0 * 2.0, 0.05);
    // Traço de comprimento zero com ponta redonda: os pontos (em 0, 5, 10, 15 e 20).
    f32 dots[] = {0.0f, 5.0f};
    style.dashes = dots;
    style.dash_count = 2;
    style.cap = RASTER_CAP_ROUND;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 5.0 * 3.14159265, 0.15);
    // Padrão inválido (negativo, ou soma zero): contínuo.
    f32 bad[] = {4.0f, -1.0f};
    style.dashes = bad;
    style.cap = RASTER_CAP_BUTT;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 48.0, 0.05);
    f32 zero[] = {0.0f, 0.0f};
    style.dashes = zero;
    CHECK_NEAR(stroke_area(&path, &style, pixels, SIDE), 48.0, 0.05);
    arena_destroy(arena);
}

// ---- Pintura ----------------------------------------------------------------------------------

static Bitmap image_new(Arena *arena, i32 width, i32 height)
{
    return (Bitmap) {PUSH_ARRAY(arena, u32, width * height), width, height, width, 0};
}

static u32 channel(u32 pixel, u32 shift) { return (pixel >> shift) & 0xFFu; }

TEST(test_paint_solid_and_mask)
{
    Arena *arena = arena_create(0);
    Bitmap image = image_new(arena, 8, 8);
    // Vermelho a 50% numa máscara de cobertura 255 e 128: pré-multiplicado.
    u8 mask[4] = {255, 128, 0, 255};
    Raster_Paint red = {.kind = RASTER_PAINT_SOLID, .color = 0x80FF0000u};
    raster_paint_fill(image, mask, (RectI) {2, 3, 6, 4}, 4, &red);
    u32 *row = image.pixels + 24; // a linha 3
    CHECK_EQ_INT(row[2], 0x80800000u);
    CHECK_EQ_INT(channel(row[3], 24), 64);
    CHECK_EQ_INT(row[4], 0);
    CHECK_EQ_INT(row[1], 0);
    // Por cima, verde opaco sem máscara numa área que passa da imagem: só o que cabe.
    Raster_Paint green = {.kind = RASTER_PAINT_SOLID, .color = 0xFF00FF00u};
    raster_paint_fill(image, nullptr, (RectI) {6, 6, 20, 20}, 0, &green);
    CHECK_EQ_INT(image.pixels[7 * 8 + 7], 0xFF00FF00u);
    CHECK_EQ_INT(image.pixels[5 * 8 + 7], 0);
    // Verde a 50% sobre o vermelho a 50%.
    Raster_Paint half = {.kind = RASTER_PAINT_SOLID, .color = 0x8000FF00u};
    raster_paint_fill(image, nullptr, (RectI) {2, 3, 3, 4}, 0, &half);
    u32 p = image.pixels[3 * 8 + 2];
    CHECK_EQ_INT(channel(p, 24), 192);
    CHECK_EQ_INT(channel(p, 16), 64);
    CHECK_EQ_INT(channel(p, 8), 128);
    raster_image_unpremultiply(image);
    p = image.pixels[3 * 8 + 2];
    CHECK_EQ_INT(channel(p, 16), 85);
    CHECK_EQ_INT(channel(p, 8), 170);
    CHECK_EQ_INT(image.pixels[0], 0);
    arena_destroy(arena);
}

TEST(test_paint_gradients)
{
    Arena *arena = arena_create(0);
    Bitmap image = image_new(arena, 100, 1);
    Raster_Stop stops[] = {{0.0f, 0xFF000000u}, {1.0f, 0xFFFFFFFFu}};
    Raster_Paint linear = {
        .kind = RASTER_PAINT_LINEAR,
        .stops = stops,
        .stop_count = 2,
        .transform = raster_affine_identity(),
        .p0 = {20.0f, 0.0f},
        .p1 = {80.0f, 0.0f},
    };
    // Pad: preto antes de 20, branco depois de 80, a rampa no meio (no centro de cada pixel).
    raster_paint_fill(image, nullptr, (RectI) {0, 0, 100, 1}, 0, &linear);
    CHECK_EQ_INT(image.pixels[5], 0xFF000000u);
    CHECK_EQ_INT(image.pixels[95], 0xFFFFFFFFu);
    CHECK_EQ_INT(channel(image.pixels[50], 0), 130); // t = 30,5/60: 129,6
    // Repeat e reflect: a mesma rampa vai de novo, ou volta.
    memset(image.pixels, 0, 100 * sizeof(u32));
    linear.extend = RASTER_EXTEND_REPEAT;
    raster_paint_fill(image, nullptr, (RectI) {0, 0, 100, 1}, 0, &linear);
    CHECK_EQ_INT(channel(image.pixels[85], 0), channel(image.pixels[25], 0));
    memset(image.pixels, 0, 100 * sizeof(u32));
    linear.extend = RASTER_EXTEND_REFLECT;
    raster_paint_fill(image, nullptr, (RectI) {0, 0, 100, 1}, 0, &linear);
    CHECK_EQ_INT(channel(image.pixels[85], 0), channel(image.pixels[74], 0));
    CHECK_EQ_INT(channel(image.pixels[14], 0), channel(image.pixels[25], 0));
    // A transformação: a mesma rampa, escalada em 2 a partir da origem.
    memset(image.pixels, 0, 100 * sizeof(u32));
    linear.extend = RASTER_EXTEND_PAD;
    linear.p0 = v2(10.0f, 0.0f);
    linear.p1 = v2(40.0f, 0.0f);
    linear.transform = (Raster_Affine) {2.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f};
    raster_paint_fill(image, nullptr, (RectI) {0, 0, 100, 1}, 0, &linear);
    CHECK_EQ_INT(channel(image.pixels[50], 0), 130);
    // Paradas no mesmo offset: um degrau (abaixo a primeira, a partir dele a última).
    Raster_Stop hard[] = {
        {0.0f, 0xFFFF0000u}, {0.5f, 0xFFFF0000u}, {0.5f, 0xFF0000FFu}, {1.0f, 0xFF0000FFu}};
    linear.stops = hard;
    linear.stop_count = 4;
    memset(image.pixels, 0, 100 * sizeof(u32));
    raster_paint_fill(image, nullptr, (RectI) {0, 0, 100, 1}, 0, &linear);
    CHECK_EQ_INT(image.pixels[49], 0xFFFF0000u);
    CHECK_EQ_INT(image.pixels[50], 0xFF0000FFu);
    // Sem direção (p0 = p1): nada.
    memset(image.pixels, 0, 100 * sizeof(u32));
    linear.p1 = linear.p0;
    raster_paint_fill(image, nullptr, (RectI) {0, 0, 100, 1}, 0, &linear);
    CHECK_EQ_INT(image.pixels[50], 0);

    // Radial concêntrico: o centro na primeira cor, a borda na última; fora dela, o pad.
    Bitmap square = image_new(arena, 41, 41);
    Raster_Paint radial = {
        .kind = RASTER_PAINT_RADIAL,
        .stops = stops,
        .stop_count = 2,
        .transform = raster_affine_identity(),
        .p0 = {20.5f, 20.5f},
        .p1 = {20.5f, 20.5f},
        .r0 = 0.0f,
        .r1 = 20.0f,
    };
    raster_paint_fill(square, nullptr, (RectI) {0, 0, 41, 41}, 0, &radial);
    CHECK_EQ_INT(square.pixels[20 * 41 + 20], 0xFF000000u);
    CHECK_EQ_INT(channel(square.pixels[20 * 41 + 30], 0), 128); // a meio raio
    CHECK_EQ_INT(square.pixels[0], 0xFFFFFFFFu);
    // Cone aberto (os círculos lado a lado, um fora do outro): fora do cone, nada.
    memset(square.pixels, 0, sizeof(u32) * 41 * 41);
    radial.p0 = v2(10.0f, 20.5f);
    radial.r0 = 2.0f;
    radial.p1 = v2(30.0f, 20.5f);
    radial.r1 = 6.0f;
    raster_paint_fill(square, nullptr, (RectI) {0, 0, 41, 41}, 0, &radial);
    CHECK_EQ_INT(square.pixels[20 * 41 + 30], 0xFFFFFFFFu);
    CHECK_EQ_INT(square.pixels[0 * 41 + 0], 0);
    CHECK(square.pixels[20 * 41 + 10] != 0);
    // Os dois raios zero: nada (nem a reta entre os centros).
    memset(square.pixels, 0, sizeof(u32) * 41 * 41);
    radial.r0 = 0.0f;
    radial.r1 = 0.0f;
    raster_paint_fill(square, nullptr, (RectI) {0, 0, 41, 41}, 0, &radial);
    CHECK_EQ_INT(square.pixels[20 * 41 + 20], 0);
    radial.r0 = 2.0f;
    radial.r1 = 6.0f;
    // Os dois círculos iguais: nada.
    memset(square.pixels, 0, sizeof(u32) * 41 * 41);
    radial.p1 = radial.p0;
    radial.r1 = radial.r0;
    raster_paint_fill(square, nullptr, (RectI) {0, 0, 41, 41}, 0, &radial);
    CHECK_EQ_INT(square.pixels[20 * 41 + 10], 0);

    // Cônico: de 0° a 360° no sentido anti-horário a partir de +x, no espaço do degradê (y para
    // cima: a transformação inverte o y).
    memset(square.pixels, 0, sizeof(u32) * 41 * 41);
    Raster_Paint sweep = {
        .kind = RASTER_PAINT_SWEEP,
        .stops = stops,
        .stop_count = 2,
        .transform = {1.0f, 0.0f, 0.0f, -1.0f, 20.5f, 20.5f},
        .p0 = {0.0f, 0.0f},
        .start = 0.0f,
        .end = 360.0f,
    };
    raster_paint_fill(square, nullptr, (RectI) {0, 0, 41, 41}, 0, &sweep);
    u32 east = channel(square.pixels[20 * 41 + 40], 0);  // perto de 0°
    u32 north = channel(square.pixels[0 * 41 + 20], 0);  // 90°: em cima na tela
    u32 west = channel(square.pixels[20 * 41 + 0], 0);   // 180°
    u32 south = channel(square.pixels[40 * 41 + 20], 0); // 270°
    CHECK(east < 10);
    CHECK_NEAR((f64) north, 64.0, 2.0);
    CHECK_NEAR((f64) west, 128.0, 2.0);
    CHECK_NEAR((f64) south, 191.0, 2.0);
    arena_destroy(arena);
}

TEST(test_composite_modes)
{
    Arena *arena = arena_create(0);
    Bitmap back = image_new(arena, 1, 1);
    Bitmap src = image_new(arena, 1, 1);
    struct {
        Raster_Composite mode;
        u32 source, backdrop, expected;
    } cases[] = {
        {RASTER_COMPOSITE_CLEAR, 0xFFFF0000u, 0xFF00FF00u, 0x00000000u},
        {RASTER_COMPOSITE_SRC, 0x80800000u, 0xFF00FF00u, 0x80800000u},
        {RASTER_COMPOSITE_DEST, 0x80800000u, 0xFF00FF00u, 0xFF00FF00u},
        {RASTER_COMPOSITE_SRC_OVER, 0x80800000u, 0xFF00FF00u, 0xFF807F00u},
        {RASTER_COMPOSITE_DEST_OVER, 0xFFFF0000u, 0x80008000u, 0xFF7F8000u},
        {RASTER_COMPOSITE_SRC_IN, 0xFFFF0000u, 0x80008000u, 0x80800000u},
        {RASTER_COMPOSITE_DEST_IN, 0x80800000u, 0xFF00FF00u, 0x80008000u},
        {RASTER_COMPOSITE_SRC_OUT, 0xFFFF0000u, 0x80008000u, 0x7F7F0000u},
        {RASTER_COMPOSITE_DEST_OUT, 0x80800000u, 0xFF00FF00u, 0x7F007F00u},
        {RASTER_COMPOSITE_XOR, 0xFFFF0000u, 0xFF00FF00u, 0x00000000u},
        {RASTER_COMPOSITE_PLUS, 0xFF800000u, 0xFF900000u, 0xFFFF0000u},
        {RASTER_COMPOSITE_MULTIPLY, 0xFF808080u, 0xFF808080u, 0xFF404040u},
        {RASTER_COMPOSITE_SCREEN, 0xFF808080u, 0xFF808080u, 0xFFC0C0C0u},
        {RASTER_COMPOSITE_DARKEN, 0xFF20C020u, 0xFF808080u, 0xFF208020u},
        {RASTER_COMPOSITE_LIGHTEN, 0xFF20C020u, 0xFF808080u, 0xFF80C080u},
        {RASTER_COMPOSITE_DIFFERENCE, 0xFFFFFFFFu, 0xFF204060u, 0xFFDFBF9Fu},
        {RASTER_COMPOSITE_SOFT_LIGHT, 0xFF808080u, 0xFF808080u, 0xFF808080u},
        {RASTER_COMPOSITE_LUMINOSITY, 0xFF000000u, 0xFFFF0000u, 0xFF000000u},
        {RASTER_COMPOSITE_COLOR, 0xFFFF0000u, 0xFF000000u, 0xFF000000u},
        // Sobre o fundo transparente, toda mistura dá a fonte.
        {RASTER_COMPOSITE_HUE, 0xFF336699u, 0x00000000u, 0xFF336699u},
        {RASTER_COMPOSITE_OVERLAY, 0xFF336699u, 0x00000000u, 0xFF336699u},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        src.pixels[0] = cases[i].source;
        back.pixels[0] = cases[i].backdrop;
        raster_composite(back, src, cases[i].mode, 1.0f);
        if (back.pixels[0] != cases[i].expected) {
            fprintf(stderr, "modo %u: %08X, esperado %08X\n", cases[i].mode, back.pixels[0],
                    cases[i].expected);
        }
        CHECK_EQ_INT(back.pixels[0], cases[i].expected);
    }
    // A opacidade multiplica a fonte antes da composição.
    src.pixels[0] = 0xFFFF0000u;
    back.pixels[0] = 0;
    raster_composite(back, src, RASTER_COMPOSITE_SRC_OVER, 0.5f);
    CHECK_EQ_INT(back.pixels[0], 0x80800000u);
    raster_composite(back, src, RASTER_COMPOSITE_SRC_OVER, NAN);
    CHECK_EQ_INT(back.pixels[0], 0x80800000u);
    arena_destroy(arena);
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
    RUN_TEST(test_cubic_flattening);
    RUN_TEST(test_fill_rules);
    RUN_TEST(test_fill_area_offset);
    RUN_TEST(test_stroke_caps_and_joins);
    RUN_TEST(test_stroke_union_and_dots);
    RUN_TEST(test_stroke_dashes);
    RUN_TEST(test_paint_solid_and_mask);
    RUN_TEST(test_paint_gradients);
    RUN_TEST(test_composite_modes);
    scratch_release_thread();
    return test_finish("raster");
}
