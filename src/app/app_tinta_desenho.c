// app_tinta_desenho.c — o desenho das marcações (app_tinta.h; docs/arquitetura.md, "Marcações"):
// a geometria de cada traço, a cobertura, as máscaras guardadas, o traço em curso aos pedaços e a
// pintura em conjuntos. Incluído por app_tinta.c.
//
// Cada pedaço de um traço (os pontos na tela entre as quebras) é suavizado (Chaikin, duas passadas,
// as pontas presas), simplificado (um vértice só onde o trecho reto desde o anterior se afastaria
// mais de APP_INK_SIMPLIFY_PX dos pontos suavizados) e pintado como a união das cápsulas dos
// trechos (o segmento com as pontas redondas, no raio da ferramenta): cada pixel recebe clamp(r +
// 0,5 − d), d a distância do centro dele à poligonal. As pontas e as dobras saem redondas e exatas,
// a borda suavizada em 1 px, sem emenda nem furo: a união é o máximo das coberturas, em qualquer
// ordem e sobreposição. Os traços da mesma ferramenta e cor que se tocam são misturados juntos,
// numa camada só (o máximo das máscaras): passar de novo no mesmo lugar não dobra a tinta.

static constexpr f32 APP_INK_SIMPLIFY_PX = 0.1f; // px: o desvio do trecho reto até o suavizado
static constexpr u32 APP_INK_RUN_MAX = 64u;      // pontos suavizados num trecho reto, no máximo
static constexpr u32 APP_INK_LAYERS_MAX = 256u;  // camadas guardadas antes de recomeçar a lista
static constexpr i64 APP_INK_MASK_MAX_PX = 64LL * 1024 * 1024; // a maior máscara (ou camada)

// O raio da tinta (px): a metade da espessura do lápis (a linha de pelo menos 0,9 px) ou da altura
// do marca-texto.
static f32 app_ink_radius(const App_InkStroke *s, f32 scale)
{
    return s->marker ? s->size * scale * 0.5f : MAX(0.9f, s->size * scale) * 0.5f;
}

// O quanto a tinta passa dos pontos (px): o raio, a borda suavizada (meio pixel) e a folga do
// arredondamento para pixels inteiros.
static f32 app_ink_reach(const App_InkStroke *s, f32 scale)
{
    return app_ink_radius(s, scale) + 1.5f;
}

static u64 app_ink_hash(u64 h, const void *data, u64 len)
{
    const u8 *p = data;
    for (u64 i = 0; i < len; i++) {
        h = (h ^ p[i]) * 1099511628211ull;
    }
    return h;
}

// ---- A cobertura -------------------------------------------------------------------------------

// A cápsula do segmento a–b, com o que cada linha usa já calculado (sem divisão por linha).
typedef struct App_InkCapsule {
    V2 a, b, ab;
    f32 len, inv; // |ab| e 1/|ab|² (0 no disco)
    // A faixa: a projeção no segmento dá u ∈ [dy·proj, dy·proj + span] (ordenado) e a distância à
    // reta, u ∈ dy·slope ± reach (por raio: reach = r·|ab|/|ab.y|). u = x − a.x, dy = y − a.y.
    bool cut_x, cut_y; // ab.x e ab.y não são (quase) zero: a restrição vale como intervalo
    f32 proj, span, slope, per_r;
} App_InkCapsule;

static App_InkCapsule app_ink_capsule_make(V2 a, V2 b)
{
    App_InkCapsule c = {.a = a, .b = b, .ab = v2_sub(b, a)};
    f32 len2 = c.ab.x * c.ab.x + c.ab.y * c.ab.y;
    c.len = sqrtf(len2);
    c.inv = c.len > 1e-6f ? 1.0f / len2 : 0.0f;
    f32 tiny = c.len * 1e-6f;
    c.cut_x = fabsf(c.ab.x) > tiny;
    c.cut_y = fabsf(c.ab.y) > tiny;
    if (c.cut_x) {
        c.proj = -c.ab.y / c.ab.x;
        c.span = len2 / c.ab.x;
    }
    if (c.cut_y) {
        c.slope = c.ab.x / c.ab.y;
        c.per_r = c.len / fabsf(c.ab.y);
    }
    return c;
}

// O intervalo de x em que a reta horizontal y = `py` corta o disco de centro `c` e raio `r`,
// juntado a [lo, hi].
static void app_ink_span_disc(V2 c, f32 py, f32 r, f32 *lo, f32 *hi)
{
    f32 dy = py - c.y;
    f32 rest = r * r - dy * dy;
    if (rest > 0.0f) {
        f32 half = sqrtf(rest);
        *lo = MIN(*lo, c.x - half);
        *hi = MAX(*hi, c.x + half);
    }
}

// O intervalo de x da linha y = `py` dentro do estádio de raio `r` da cápsula (os pontos a até r do
// segmento): a união dos intervalos dos dois discos e da faixa, que é um só (o estádio é convexo).
// false se a linha não o corta.
static bool app_ink_stadium_span(const App_InkCapsule *c, f32 py, f32 r, f32 *lo, f32 *hi)
{
    *lo = 1e30f;
    *hi = -1e30f;
    app_ink_span_disc(c->a, py, r, lo, hi);
    app_ink_span_disc(c->b, py, r, lo, hi);
    if (c->len > 1e-6f) {
        // A faixa: a projeção cai no segmento e a distância à reta é até r. Cada restrição é um
        // intervalo em u = x − a.x (ou tudo, ou nada, com o segmento vertical ou horizontal).
        f32 dy = py - c->a.y;
        f32 low = -1e30f;
        f32 high = 1e30f;
        bool band = true;
        if (c->cut_x) {
            f32 first = dy * c->proj;
            f32 second = first + c->span;
            low = MIN(first, second);
            high = MAX(first, second);
        } else {
            f32 along = dy * c->ab.y;
            band = along >= 0.0f && along <= c->len * c->len;
        }
        if (c->cut_y) {
            f32 mid = dy * c->slope;
            f32 reach = r * c->per_r;
            low = MAX(low, mid - reach);
            high = MIN(high, mid + reach);
        } else {
            band = band && fabsf(dy) <= r;
        }
        if (band && low <= high) {
            *lo = MIN(*lo, c->a.x + low);
            *hi = MAX(*hi, c->a.x + high);
        }
    }
    return *lo <= *hi;
}

// Junta à máscara `m` (w × h, linhas a cada `stride` bytes), pelo máximo, a cápsula de raio `r` em
// volta do segmento a–b (px na máscara; a = b é o disco): cada pixel, a cobertura clamp(r + 0,5 −
// d), d a distância do centro dele ao segmento. Por linha, o intervalo do estádio de raio r + 0,5
// (fora dele, nada) e, nos traços largos, o de raio r − 0,5, todo 255 (preenchido sem conta): só as
// pontas da linha, na faixa da borda, pedem a distância. O custo segue o contorno da cápsula, não a
// área.
static void app_ink_capsule(u8 *m, i32 w, i32 h, i32 stride, V2 a, V2 b, f32 r)
{
    if (!(r > 0.0f) ||
        !(fabsf(a.x) < 1e7f && fabsf(a.y) < 1e7f && fabsf(b.x) < 1e7f && fabsf(b.y) < 1e7f)) {
        return; // um ponto absurdo (NaN, longe demais) não pinta nada
    }
    App_InkCapsule c = app_ink_capsule_make(a, b);
    f32 outer = r + 0.5f;
    f32 outer2 = outer * outer;
    f32 inner = r - 0.5f;
    bool fill = inner > 2.0f; // no traço fino, o miolo é estreito demais para compensar a conta
    i32 y0 = MAX((i32) floorf(MIN(a.y, b.y) - outer), 0);
    i32 y1 = MIN((i32) ceilf(MAX(a.y, b.y) + outer), h);
    for (i32 y = y0; y < y1; y++) {
        f32 py = (f32) y + 0.5f;
        f32 lo = 0.0f;
        f32 hi = 0.0f;
        if (!app_ink_stadium_span(&c, py, outer, &lo, &hi)) {
            continue;
        }
        // Os centros x + 0,5 dentro de [lo, hi]; os de [f0, f1), cheios.
        i32 x0 = MAX((i32) ceilf(lo - 0.5f), 0);
        i32 x1 = MIN((i32) floorf(hi - 0.5f) + 1, w);
        i32 f0 = x1;
        i32 f1 = x1;
        f32 ilo = 0.0f;
        f32 ihi = 0.0f;
        if (fill && app_ink_stadium_span(&c, py, inner, &ilo, &ihi)) {
            f0 = MAX((i32) ceilf(ilo - 0.5f), x0);
            f1 = MIN((i32) floorf(ihi - 0.5f) + 1, x1);
            if (f1 <= f0) {
                f0 = f1 = x1;
            }
        }
        u8 *row = m + (i64) y * stride;
        if (f1 > f0) {
            memset(row + f0, 255, (u64) (f1 - f0));
        }
        f32 dy = py - a.y;
        for (u32 side = 0; side < 2; side++) {
            i32 from = side == 0 ? x0 : f1;
            i32 to = side == 0 ? f0 : x1;
            for (i32 x = from; x < to; x++) {
                if (row[x] == 255u) {
                    continue;
                }
                f32 dx = (f32) x + 0.5f - a.x;
                f32 t = (dx * c.ab.x + dy * c.ab.y) * c.inv;
                t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
                f32 ex = dx - t * c.ab.x;
                f32 ey = dy - t * c.ab.y;
                f32 d2 = ex * ex + ey * ey;
                if (d2 >= outer2) {
                    continue;
                }
                f32 cover = outer - sqrtf(d2);
                u8 v = cover >= 1.0f ? 255u : (u8) f32_round_to_i32(cover * 255.0f);
                row[x] = MAX(row[x], v);
            }
        }
    }
}

// Junta `src` (w × h, linhas a cada `src_stride`), com o canto em (x, y) de `dst` (dw × dh), pelo
// máximo, no que cabe.
static void app_ink_max_into(u8 *dst, i32 dw, i32 dh, i32 dst_stride, i32 x, i32 y, const u8 *src,
                             i32 w, i32 h, i32 src_stride)
{
    i32 c0 = MAX(0, -x);
    i32 c1 = MIN(w, dw - x);
    i32 r0 = MAX(0, -y);
    i32 r1 = MIN(h, dh - y);
    for (i32 row = r0; row < r1; row++) {
        u8 *d = dst + (i64) (y + row) * dst_stride + x;
        const u8 *s = src + (i64) row * src_stride;
        for (i32 col = c0; col < c1; col++) {
            d[col] = MAX(d[col], s[col]);
        }
    }
}

// ---- A geometria -------------------------------------------------------------------------------

// Chaikin: cada segmento vira dois pontos a 1/4 e 3/4, as pontas ficam. Duas passadas suavizam a
// mão tremida e a escada dos pixels do mouse sem tirar o traço do lugar. Com n pontos, os 4n − 4
// primeiros suavizados não mudam mais quando outro ponto entra no fim (cada um depende só dos
// vizinhos): é o que o traço em curso já pode guardar.
static u32 app_ink_smooth(Arena *arena, const V2 *in, u32 n, V2 **out)
{
    if (n < 3) {
        *out = (V2 *) in;
        return n;
    }
    V2 *a = (V2 *) in;
    u32 count = n;
    for (u32 pass = 0; pass < 2; pass++) {
        V2 *b = PUSH_ARRAY_NO_ZERO(arena, V2, (u64) count * 2u);
        u32 m = 0;
        b[m++] = a[0];
        for (u32 i = 0; i + 1u < count; i++) {
            V2 p = a[i];
            V2 q = a[i + 1u];
            b[m++] = v2(0.75f * p.x + 0.25f * q.x, 0.75f * p.y + 0.25f * q.y);
            b[m++] = v2(0.25f * p.x + 0.75f * q.x, 0.25f * p.y + 0.75f * q.y);
        }
        b[m++] = a[count - 1u];
        a = b;
        count = m;
    }
    *out = a;
    return count;
}

// Os pontos suavizados de n pontos que não mudam mais com os seguintes (app_ink_smooth).
static u32 app_ink_smooth_ready(u32 n) { return n >= 3u ? 4u * n - 4u : 0u; }

// O quadrado da distância de `p` ao segmento a–b.
static f32 app_ink_segment_distance2(V2 p, V2 a, V2 b)
{
    V2 ab = v2_sub(b, a);
    V2 ap = v2_sub(p, a);
    f32 len2 = ab.x * ab.x + ab.y * ab.y;
    f32 t = len2 > 0.0f ? (ap.x * ab.x + ap.y * ab.y) / len2 : 0.0f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    V2 c = v2(a.x + ab.x * t - p.x, a.y + ab.y * t - p.y);
    return c.x * c.x + c.y * c.y;
}

// O guloso que simplifica os pontos suavizados `p`: `*from` é o último vértice; o ponto `i` (os
// anteriores, desde o vértice, já aceitos) fecha o trecho reto quando algum ponto do meio ficaria a
// mais de APP_INK_SIMPLIFY_PX do segmento até ele, ou quando o trecho passaria de APP_INK_RUN_MAX
// pontos: então o ponto anterior, i − 1, vira o vértice (devolve true, com `*from` nele). É causal:
// os vértices de um começo não dependem do que vem depois (o traço em curso guarda `from` e
// continua de onde parou, e a ponta continua de uma cópia).
static bool app_ink_simplify_push(u32 *from, const V2 *p, u32 i)
{
    u32 start = *from;
    if (i <= start + 1u) {
        return false;
    }
    bool straight = i - start <= APP_INK_RUN_MAX;
    constexpr f32 TOLERANCE2 = APP_INK_SIMPLIFY_PX * APP_INK_SIMPLIFY_PX;
    for (u32 k = start + 1u; straight && k < i; k++) {
        straight = app_ink_segment_distance2(p[k], p[start], p[i]) <= TOLERANCE2;
    }
    if (straight) {
        return false;
    }
    *from = i - 1u;
    return true;
}

// A poligonal de um traço (os vértices de cada pedaço, um pedaço depois do outro).
typedef struct App_InkPolyline {
    V2 *points;
    u32 *ends; // o fim (exclusivo) de cada pedaço em `points`
    u32 count, pieces;
} App_InkPolyline;

// A poligonal dos pontos na tela `shown` (n, com as quebras `breaks`): cada pedaço suavizado e
// simplificado. Um pedaço de um ponto só tem um vértice (o disco).
static App_InkPolyline app_ink_polyline(Arena *arena, const V2 *shown, const u8 *breaks, u32 n)
{
    App_InkPolyline out = {0};
    if (n == 0) {
        return out;
    }
    u32 pieces = 1;
    for (u32 i = 1; i < n; i++) {
        pieces += breaks[i] != 0;
    }
    // Cada pedaço de k pontos tem até 4k suavizados.
    out.points = PUSH_ARRAY_NO_ZERO(arena, V2, (u64) n * 4u + 1u);
    out.ends = PUSH_ARRAY_NO_ZERO(arena, u32, pieces);
    u32 start = 0;
    for (u32 i = 1; i <= n; i++) {
        if (i < n && breaks[i] == 0) {
            continue;
        }
        TempArena temp = temp_begin(arena);
        V2 *s = nullptr;
        u32 m = app_ink_smooth(temp.arena, shown + start, i - start, &s);
        // Os vértices vão para a lista antes de a memória do suavizado voltar.
        out.points[out.count++] = s[0];
        u32 from = 0;
        for (u32 k = 1; k < m; k++) {
            if (app_ink_simplify_push(&from, s, k)) {
                out.points[out.count++] = s[from];
            }
        }
        if (m > 1) {
            out.points[out.count++] = s[m - 1u];
        }
        temp_end(temp);
        out.ends[out.pieces++] = out.count;
        start = i;
    }
    return out;
}

// Pinta em `m` (w × h) a poligonal `poly`, deslocada por −origin, no raio `r`.
static void app_ink_polyline_stamp(u8 *m, i32 w, i32 h, V2 origin, const App_InkPolyline *poly,
                                   f32 r)
{
    u32 begin = 0;
    for (u32 p = 0; p < poly->pieces; p++) {
        u32 end = poly->ends[p];
        for (u32 k = begin; k < end; k++) {
            V2 a = v2_sub(poly->points[k], origin);
            V2 b = k + 1u < end ? v2_sub(poly->points[k + 1u], origin) : a;
            if (k + 1u < end || k == begin) {
                app_ink_capsule(m, w, h, w, a, b, r);
            }
        }
        begin = end;
    }
}

// ---- As máscaras guardadas ---------------------------------------------------------------------

// A máscara de `s` (os pontos de app_ink_place) e o canto dela na tela (`x`, `y`). A guardada vale
// enquanto a forma é a mesma (os pontos relativos ao primeiro, a menos de APP_INK_SHAPE_EPS, as
// quebras e a escala) e o deslocamento é de pixels inteiros (a rolagem): sem conta de
// arredondamento que a refaça à toa. Refeita, vai para a arena das máscaras (a do traço em curso
// partido, `live`, para a dele, esvaziada antes). false sem pontos ou grande demais.
static bool app_ink_mask(App *app, App_InkFrame *f, App_InkStroke *s, bool live, i32 *x, i32 *y)
{
    App_Ink *ink = &app->ink;
    u32 n = s->shown_count;
    if (n == 0) {
        return false;
    }
    if (s->mask != nullptr && s->mask_count == n && s->mask_scale == f->scale) {
        V2 move = v2_sub(s->shown[0], s->mask_ref);
        f32 mx = roundf(move.x);
        f32 my = roundf(move.y);
        bool same =
            fabsf(move.x - mx) <= APP_INK_SHAPE_EPS && fabsf(move.y - my) <= APP_INK_SHAPE_EPS;
        for (u32 i = 1; same && i < n; i++) {
            V2 d = v2_sub(v2_sub(s->shown[i], s->shown[0]), s->mask_shape[i]);
            same = fabsf(d.x) <= APP_INK_SHAPE_EPS && fabsf(d.y) <= APP_INK_SHAPE_EPS &&
                   s->mask_breaks[i] == s->shown_break[i];
        }
        if (same && fabsf(mx) < 1e7f && fabsf(my) < 1e7f) {
            *x = s->mask_x + (i32) mx;
            *y = s->mask_y + (i32) my;
            return true;
        }
    }
    f32 reach = app_ink_reach(s, f->scale);
    Rect box = s->shown_box;
    if (!(fabsf(box.x0) < 1e7f && fabsf(box.y0) < 1e7f && fabsf(box.x1) < 1e7f &&
          fabsf(box.y1) < 1e7f)) {
        return false;
    }
    i32 ox = (i32) floorf(box.x0 - reach);
    i32 oy = (i32) floorf(box.y0 - reach);
    i32 w = (i32) ceilf(box.x1 + reach) - ox;
    i32 h = (i32) ceilf(box.y1 + reach) - oy;
    // shortcut: o traço cujos pedaços ficaram espalhados por mais de 64 Mpx (um texto refeito muito
    // mais comprido) não aparece até a página voltar a um tamanho comum; máscara por pedaço, se
    // algum dia acontecer de verdade.
    if (w <= 0 || h <= 0 || (i64) w * h > APP_INK_MASK_MAX_PX) {
        return false;
    }
    Arena *arena = ink->mask_arena;
    if (live) {
        arena = ink->live_mask_arena;
        arena_clear(arena); // a máscara anterior do traço em curso já foi pintada
    }
    u8 *coverage = PUSH_ARRAY(arena, u8, (u64) w * (u64) h);
    V2 *shape = PUSH_ARRAY_NO_ZERO(arena, V2, n);
    u8 *breaks = PUSH_ARRAY_NO_ZERO(arena, u8, n);
    if (!live) {
        ink->mask_bytes += (u64) w * (u64) h + (u64) n * (sizeof(V2) + 1u);
    }
    TempArena scratch = scratch_begin(&arena, 1);
    App_InkPolyline poly = app_ink_polyline(scratch.arena, s->shown, s->shown_break, n);
    app_ink_polyline_stamp(coverage, w, h, v2((f32) ox, (f32) oy), &poly,
                           app_ink_radius(s, f->scale));
    scratch_end(scratch);
    for (u32 i = 0; i < n; i++) {
        shape[i] = v2_sub(s->shown[i], s->shown[0]);
        breaks[i] = s->shown_break[i];
    }
    s->mask = coverage;
    s->mask_id = ++ink->mask_serial;
    s->mask_x = ox;
    s->mask_y = oy;
    s->mask_w = w;
    s->mask_h = h;
    s->mask_ref = s->shown[0];
    s->mask_shape = shape;
    s->mask_breaks = breaks;
    s->mask_count = n;
    s->mask_scale = f->scale;
    *x = ox;
    *y = oy;
    return true;
}

// Uma cobertura na tela, em (x, y), na tinta da ferramenta: o lápis por cima, opaco; o marca-texto
// translúcido, na mistura do tema (no escuro, a tela: o fundo pega a cor e a letra clara fica
// acesa; no claro, a multiplicação: a tinta no papel).
static void app_ink_draw(App *app, R_Frame *render, bool marker, u32 rgb, R_Mask mask, i32 x, i32 y)
{
    bool dark = app->theme->dark;
    Color color = color_hex(rgb);
    R_Blend blend = R_BLEND_OVER;
    if (marker) {
        color = (color & 0x00FFFFFFu) | ((u32) (dark ? 110u : 150u) << 24u);
        blend = dark ? R_BLEND_SCREEN : R_BLEND_MULTIPLY;
    }
    r_mask_blend(render, x, y, mask, color, blend);
}

// ---- O traço em curso, aos pedaços --------------------------------------------------------------

// `v` arredondado para baixo (ou para cima) num i32, com o NaN e o absurdo presos a ±10⁷ (a
// conversão de um f32 fora do i32 seria indefinida).
static i32 app_ink_floor(f32 v) { return (i32) floorf(f32_clamp(v, -1e7f, 1e7f)); }
static i32 app_ink_ceil(f32 v) { return (i32) ceilf(f32_clamp(v, -1e7f, 1e7f)); }

// O retângulo (px, inteiro, para fora) dos pontos `p` (n) mais `reach`.
static RectI app_ink_points_box(const V2 *p, u32 n, f32 reach)
{
    Rect box = {p[0].x, p[0].y, p[0].x, p[0].y};
    for (u32 i = 1; i < n; i++) {
        box.x0 = MIN(box.x0, p[i].x);
        box.y0 = MIN(box.y0, p[i].y);
        box.x1 = MAX(box.x1, p[i].x);
        box.y1 = MAX(box.y1, p[i].y);
    }
    return (RectI) {app_ink_floor(box.x0 - reach), app_ink_floor(box.y0 - reach),
                    app_ink_ceil(box.x1 + reach), app_ink_ceil(box.y1 + reach)};
}

// Garante que a máscara do traço em curso cobre `need` (px na referência dela: a tela com o
// primeiro ponto em live.mask_ref): cresce com folga (metade do tamanho, ao menos 64 px de cada
// lado), copiando o que já tinha. false se passaria do limite.
static bool app_ink_live_cover(App_Ink *ink, RectI need)
{
    App_InkStroke *s = &ink->live;
    RectI have = {s->mask_x, s->mask_y, s->mask_x + s->mask_w, s->mask_y + s->mask_h};
    if (s->mask != nullptr && need.x0 >= have.x0 && need.y0 >= have.y0 && need.x1 <= have.x1 &&
        need.y1 <= have.y1) {
        return true;
    }
    RectI want = need;
    if (s->mask != nullptr) {
        want = (RectI) {MIN(need.x0, have.x0), MIN(need.y0, have.y0), MAX(need.x1, have.x1),
                        MAX(need.y1, have.y1)};
    }
    i32 pad_x = MAX(64, (want.x1 - want.x0) / 2);
    i32 pad_y = MAX(64, (want.y1 - want.y0) / 2);
    want = (RectI) {want.x0 - pad_x, want.y0 - pad_y, want.x1 + pad_x, want.y1 + pad_y};
    i32 w = want.x1 - want.x0;
    i32 h = want.y1 - want.y0;
    if ((i64) w * h > APP_INK_MASK_MAX_PX) {
        return false;
    }
    u8 *grown = PUSH_ARRAY(ink->live_mask_arena, u8, (u64) w * (u64) h);
    if (s->mask != nullptr) {
        for (i32 row = 0; row < s->mask_h; row++) {
            memcpy(grown + (i64) (row + s->mask_y - want.y0) * w + (s->mask_x - want.x0),
                   s->mask + (i64) row * s->mask_w, (u64) s->mask_w);
        }
    }
    s->mask = grown;
    s->mask_x = want.x0;
    s->mask_y = want.y0;
    s->mask_w = w;
    s->mask_h = h;
    return true;
}

// O traço em curso neste quadro, pronto para a camada dele.
typedef struct App_InkLive {
    V2 move;  // px: o quanto a tela andou desde a referência da máscara (pixels inteiros)
    V2 *tail; // a ponta: os vértices do último pronto até o fim (px na tela)
    u32 tail_count;
    f32 radius; // px
    RectI rect; // px na tela: a máscara e a ponta
} App_InkLive;

// Prepara o traço em curso (os pontos de app_ink_place): junta à máscara dele, pelo máximo, os
// trechos que ficaram prontos (os pontos suavizados que não mudam mais, simplificados pelo guloso,
// que guarda onde parou) e calcula a ponta (o guloso continua de uma cópia até o fim, e o último
// ponto fecha). A guardada vale se os pontos que já estão nela continuam no mesmo lugar (a menos de
// um deslocamento inteiro: a rolagem no meio do traço); senão (o texto mudou de lugar, o Shift
// refez a reta), recomeça. O traço partido (raro: o texto mudou de linha no meio dele) é
// rasterizado inteiro a cada quadro, como os feitos. false se não há o que pintar.
static bool app_ink_live_prepare(App *app, App_InkFrame *f, App_InkLive *out)
{
    App_Ink *ink = &app->ink;
    App_InkStroke *s = &ink->live;
    u32 n = s->shown_count;
    *out = (App_InkLive) {.radius = app_ink_radius(s, f->scale)};
    if (n == 0) {
        return false;
    }
    // Um ponto sem o lugar à vista (raro: rolou para longe no meio do traço) também parte: os
    // índices dos pontos na tela deixam de ser os da lista.
    bool broken = n != s->point_count;
    for (u32 i = 1; i < n && !broken; i++) {
        broken = s->shown_break[i] != 0;
    }
    if (broken || ink->live_full) {
        if (!ink->live_full) {
            arena_clear(ink->live_mask_arena);
            s->mask = nullptr;
            s->mask_count = 0;
            ink->live_full = true;
        }
        i32 x = 0;
        i32 y = 0;
        if (!app_ink_mask(app, f, s, true, &x, &y)) {
            return false;
        }
        out->rect = (RectI) {x, y, x + s->mask_w, y + s->mask_h};
        out->move = v2((f32) (x - s->mask_x), (f32) (y - s->mask_y));
        return true;
    }
    // Só os pontos assentados (app_ink_live_point) entram na máscara; o trecho provisório do fim
    // vai sempre na ponta. A parte que já está na máscara continua igual?
    u32 settled = MIN(ink->live_settled, n);
    V2 move = {0};
    bool valid = s->mask_count > 0 && settled >= s->mask_count && s->mask_scale == f->scale;
    if (valid) {
        V2 d = v2_sub(s->shown[0], s->mask_ref);
        move = v2(roundf(d.x), roundf(d.y));
        valid = fabsf(d.x - move.x) <= APP_INK_SHAPE_EPS &&
                fabsf(d.y - move.y) <= APP_INK_SHAPE_EPS && fabsf(move.x) < 1e7f &&
                fabsf(move.y) < 1e7f;
        for (u32 i = 1; valid && i < s->mask_count; i++) {
            V2 e = v2_sub(v2_sub(s->shown[i], s->shown[0]), s->mask_shape[i]);
            valid = fabsf(e.x) <= APP_INK_SHAPE_EPS && fabsf(e.y) <= APP_INK_SHAPE_EPS;
        }
    }
    if (!valid) {
        arena_clear(ink->live_mask_arena);
        s->mask = nullptr;
        s->mask_count = 0;
        s->mask_shape = nullptr;
        s->mask_ref = s->shown[0];
        s->mask_scale = f->scale;
        ink->live_smooth_done = 0;
        ink->live_from = 0;
        ink->live_shape_capacity = 0;
        move = v2(0.0f, 0.0f);
    }
    // A forma dos pontos assentados novos, para conferir no quadro seguinte.
    if (settled > ink->live_shape_capacity) {
        u32 capacity = MAX(256u, ink->live_shape_capacity * 2u);
        capacity = MAX(capacity, settled);
        V2 *grown = PUSH_ARRAY_NO_ZERO(ink->live_mask_arena, V2, capacity);
        if (s->mask_count > 0) {
            memcpy(grown, s->mask_shape, sizeof(V2) * s->mask_count);
        }
        s->mask_shape = grown;
        ink->live_shape_capacity = capacity;
    }
    for (u32 i = s->mask_count; i < settled; i++) {
        s->mask_shape[i] = v2_sub(s->shown[i], s->shown[0]);
    }
    s->mask_count = MAX(s->mask_count, settled);
    // Os suavizados (os de todo o traço; só os que dependem só dos assentados ficam prontos e
    // entram na máscara).
    V2 *smooth = nullptr;
    u32 m = app_ink_smooth(f->arena, s->shown, n, &smooth);
    u32 ready = MIN(app_ink_smooth_ready(settled), m);
    f32 r = out->radius;
    u32 from = ink->live_from;
    for (u32 i = MAX(ink->live_smooth_done, 1u); i < ready; i++) {
        u32 start = from;
        if (!app_ink_simplify_push(&from, smooth, i)) {
            continue;
        }
        // O trecho start–from ficou pronto: entra na máscara (na referência dela).
        V2 a = v2_sub(smooth[start], move);
        V2 b = v2_sub(smooth[from], move);
        V2 pair[2] = {a, b};
        RectI need = app_ink_points_box(pair, 2, r + 1.5f);
        if (app_ink_live_cover(ink, need)) {
            app_ink_capsule(s->mask, s->mask_w, s->mask_h, s->mask_w,
                            v2(a.x - (f32) s->mask_x, a.y - (f32) s->mask_y),
                            v2(b.x - (f32) s->mask_x, b.y - (f32) s->mask_y), r);
            s->mask_id = ++ink->mask_serial;
        }
    }
    ink->live_from = from;
    ink->live_smooth_done = MAX(ink->live_smooth_done, ready);
    // A ponta: do último vértice ao fim, com o guloso numa cópia (o que ele fará quando os pontos
    // ficarem prontos, se nada mais entrar).
    V2 *tail = PUSH_ARRAY_NO_ZERO(f->arena, V2, (u64) (m - from) + 2u);
    u32 count = 0;
    tail[count++] = smooth[from];
    u32 copy = from;
    for (u32 i = MAX(ready, from + 1u); i < m; i++) {
        if (app_ink_simplify_push(&copy, smooth, i)) {
            tail[count++] = smooth[copy];
        }
    }
    if (m - 1u != from || count == 1u) {
        tail[count++] = smooth[m - 1u];
    }
    out->move = move;
    out->tail = tail;
    out->tail_count = count;
    out->rect = app_ink_points_box(tail, count, r + 1.5f);
    if (s->mask != nullptr) {
        RectI have = {s->mask_x + (i32) move.x, s->mask_y + (i32) move.y,
                      s->mask_x + (i32) move.x + s->mask_w, s->mask_y + (i32) move.y + s->mask_h};
        out->rect = (RectI) {MIN(out->rect.x0, have.x0), MIN(out->rect.y0, have.y0),
                             MAX(out->rect.x1, have.x1), MAX(out->rect.y1, have.y1)};
    }
    return true;
}

// ---- A pintura em conjuntos --------------------------------------------------------------------

// Um traço à vista no quadro (ou o em curso), com a máscara e o lugar dela na tela.
typedef struct App_InkItem {
    App_InkStroke *stroke;
    bool live;
    RectI rect; // px na tela: a máscara (no em curso, também a ponta)
    i32 x, y;   // o canto da máscara na tela
    u32 parent; // o conjunto (a união dos que se tocam)
    u32 next;   // o próximo do mesmo conjunto, na ordem dos traços (UINT32_MAX no fim)
} App_InkItem;

static u32 app_ink_root(App_InkItem *items, u32 i)
{
    while (items[i].parent != i) {
        items[i].parent = items[items[i].parent].parent;
        i = items[i].parent;
    }
    return i;
}

// A ordem da varredura: a ferramenta e a cor, depois o alto do retângulo.
typedef struct App_InkSweep {
    u64 key;
    i32 y0;
    u32 item;
} App_InkSweep;

static int app_ink_sweep_order(const void *pa, const void *pb)
{
    const App_InkSweep *a = pa;
    const App_InkSweep *b = pb;
    if (a->key != b->key) {
        return a->key < b->key ? -1 : 1;
    }
    if (a->y0 != b->y0) {
        return a->y0 < b->y0 ? -1 : 1;
    }
    return a->item < b->item ? -1 : (a->item > b->item ? 1 : 0);
}

static u64 app_ink_group_key(const App_InkStroke *s) { return ((u64) s->marker << 32u) | s->color; }

// Junta os itens da mesma ferramenta e cor cujos retângulos se tocam: a varredura por chave e pelo
// alto (cada item só compara com os que começam antes do fim dele).
static void app_ink_cluster(Arena *arena, App_InkItem *items, u32 count)
{
    App_InkSweep *order = PUSH_ARRAY_NO_ZERO(arena, App_InkSweep, MAX(count, 1u));
    for (u32 i = 0; i < count; i++) {
        items[i].parent = i;
        order[i] = (App_InkSweep) {app_ink_group_key(items[i].stroke), items[i].rect.y0, i};
    }
    qsort(order, count, sizeof(App_InkSweep), app_ink_sweep_order);
    for (u32 i = 0; i < count; i++) {
        const App_InkItem *a = &items[order[i].item];
        for (u32 j = i + 1u; j < count && order[j].key == order[i].key && order[j].y0 <= a->rect.y1;
             j++) {
            const App_InkItem *b = &items[order[j].item];
            if (b->rect.x0 <= a->rect.x1 && a->rect.x0 <= b->rect.x1) {
                u32 ra = app_ink_root(items, order[i].item);
                u32 rb = app_ink_root(items, order[j].item);
                if (ra != rb) {
                    items[MAX(ra, rb)].parent = MIN(ra, rb); // o de menor índice fica a raiz
                }
            }
        }
    }
    // As listas de cada conjunto, na ordem dos itens (o primeiro é o traço mais antigo).
    u32 *last = PUSH_ARRAY_NO_ZERO(arena, u32, MAX(count, 1u));
    for (u32 i = 0; i < count; i++) {
        items[i].next = UINT32_MAX;
        u32 root = app_ink_root(items, i);
        if (root != i) {
            items[last[root]].next = i;
        }
        last[root] = i;
    }
}

// A camada guardada de um conjunto de traços feitos (o máximo das máscaras deles): a chave diz os
// membros (os ids das máscaras e as posições relativas), e o canto é relativo ao da máscara do
// primeiro, então a rolagem só a desloca.
static const App_InkLayer *app_ink_layer_cached(App *app, App_InkItem *items, u32 first)
{
    App_Ink *ink = &app->ink;
    const App_InkItem *lead = &items[first];
    u64 key = 1469598103934665603ull;
    RectI box = lead->rect;
    for (u32 i = first; i != UINT32_MAX; i = items[i].next) {
        const App_InkItem *it = &items[i];
        i32 rel[2] = {it->x - lead->x, it->y - lead->y};
        key = app_ink_hash(key, &it->stroke->mask_id, sizeof(it->stroke->mask_id));
        key = app_ink_hash(key, rel, sizeof(rel));
        box = (RectI) {MIN(box.x0, it->rect.x0), MIN(box.y0, it->rect.y0), MAX(box.x1, it->rect.x1),
                       MAX(box.y1, it->rect.y1)};
    }
    for (u32 i = 0; i < ink->layer_count; i++) {
        if (ink->layers[i].key == key) {
            return &ink->layers[i];
        }
    }
    i32 w = box.x1 - box.x0;
    i32 h = box.y1 - box.y0;
    if (w <= 0 || h <= 0 || (i64) w * h > APP_INK_MASK_MAX_PX) {
        return nullptr;
    }
    if (ink->layer_count == ink->layer_capacity) {
        if (ink->layer_capacity >= APP_INK_LAYERS_MAX) {
            ink->layer_count = 0; // as velhas ficam na arena até o limite das máscaras
        } else {
            u32 capacity = MAX(16u, ink->layer_capacity * 2u);
            App_InkLayer *grown = PUSH_ARRAY(ink->mask_arena, App_InkLayer, capacity);
            if (ink->layer_count > 0) {
                memcpy(grown, ink->layers, sizeof(App_InkLayer) * ink->layer_count);
            }
            ink->layers = grown;
            ink->layer_capacity = capacity;
        }
    }
    u8 *coverage = PUSH_ARRAY(ink->mask_arena, u8, (u64) w * (u64) h);
    ink->mask_bytes += (u64) w * (u64) h;
    for (u32 i = first; i != UINT32_MAX; i = items[i].next) {
        const App_InkStroke *s = items[i].stroke;
        app_ink_max_into(coverage, w, h, w, items[i].x - box.x0, items[i].y - box.y0, s->mask,
                         s->mask_w, s->mask_h, s->mask_w);
    }
    App_InkLayer *layer = &ink->layers[ink->layer_count++];
    *layer = (App_InkLayer) {.key = key,
                             .coverage = coverage,
                             .w = w,
                             .h = h,
                             .dx = box.x0 - lead->x,
                             .dy = box.y0 - lead->y,
                             .id = ++ink->mask_serial};
    return layer;
}

// Pinta o conjunto que começa no item `first` (o traço mais antigo dele). Um traço feito sozinho
// vai com a máscara dele; vários, com a camada guardada; com o traço em curso, uma camada do quadro
// (só a parte na área que desenha), com a ponta pintada direto nela.
static void app_ink_paint_cluster(App *app, App_InkFrame *f, R_Frame *render, App_InkItem *items,
                                  u32 first, const App_InkLive *live)
{
    App_Ink *ink = &app->ink;
    const App_InkStroke *lead = items[first].stroke;
    bool has_live = false;
    u32 members = 0;
    for (u32 i = first; i != UINT32_MAX; i = items[i].next) {
        has_live = has_live || items[i].live;
        members++;
    }
    if (members == 1u && !has_live) {
        const App_InkStroke *s = lead;
        app_ink_draw(app, render, s->marker, s->color,
                     (R_Mask) {.coverage = s->mask,
                               .width = s->mask_w,
                               .height = s->mask_h,
                               .stride = s->mask_w,
                               .id = s->mask_id},
                     items[first].x, items[first].y);
        return;
    }
    if (!has_live) {
        const App_InkLayer *layer = app_ink_layer_cached(app, items, first);
        if (layer != nullptr) {
            app_ink_draw(app, render, lead->marker, lead->color,
                         (R_Mask) {.coverage = layer->coverage,
                                   .width = layer->w,
                                   .height = layer->h,
                                   .stride = layer->w,
                                   .id = layer->id},
                         items[first].x + layer->dx, items[first].y + layer->dy);
            return;
        }
        // Grande demais para uma camada (raro: um conjunto espalhado por dezenas de milhões de
        // pixels): cada um com a máscara dele (a tinta dobra onde eles se cruzam, mas nada some).
        for (u32 i = first; i != UINT32_MAX; i = items[i].next) {
            const App_InkStroke *s = items[i].stroke;
            app_ink_draw(app, render, s->marker, s->color,
                         (R_Mask) {.coverage = s->mask,
                                   .width = s->mask_w,
                                   .height = s->mask_h,
                                   .stride = s->mask_w,
                                   .id = s->mask_id},
                         items[i].x, items[i].y);
        }
        return;
    }
    // Com o traço em curso: a camada do quadro, recortada pela área que desenha.
    RectI box = items[first].rect;
    for (u32 i = first; i != UINT32_MAX; i = items[i].next) {
        RectI r = items[i].rect;
        box = (RectI) {MIN(box.x0, r.x0), MIN(box.y0, r.y0), MAX(box.x1, r.x1), MAX(box.y1, r.y1)};
    }
    RectI canvas = {(i32) floorf(f->canvas.x0), (i32) floorf(f->canvas.y0),
                    (i32) ceilf(f->canvas.x1), (i32) ceilf(f->canvas.y1)};
    box = recti_intersect(box, canvas);
    i32 w = box.x1 - box.x0;
    i32 h = box.y1 - box.y0;
    if (w <= 0 || h <= 0 || (i64) w * h > APP_INK_MASK_MAX_PX) {
        return;
    }
    u8 *coverage = PUSH_ARRAY(f->arena, u8, (u64) w * (u64) h);
    for (u32 i = first; i != UINT32_MAX; i = items[i].next) {
        const App_InkStroke *s = items[i].stroke;
        if (s->mask != nullptr) {
            app_ink_max_into(coverage, w, h, w, items[i].x - box.x0, items[i].y - box.y0, s->mask,
                             s->mask_w, s->mask_h, s->mask_w);
        }
        if (items[i].live && live->tail_count > 0) {
            V2 origin = v2((f32) box.x0, (f32) box.y0);
            for (u32 k = 0; k < live->tail_count; k++) {
                V2 a = v2_sub(live->tail[k], origin);
                V2 b = k + 1u < live->tail_count ? v2_sub(live->tail[k + 1u], origin) : a;
                if (k + 1u < live->tail_count || k == 0) {
                    app_ink_capsule(coverage, w, h, w, a, b, live->radius);
                }
            }
        }
    }
    app_ink_draw(
        app, render, lead->marker, lead->color,
        (R_Mask) {
            .coverage = coverage, .width = w, .height = h, .stride = w, .id = ++ink->mask_serial},
        box.x0, box.y0);
}

// ---- A camada ----------------------------------------------------------------------------------

// O retângulo da tinta de `s` (os pontos de app_ink_place) toca a área que desenha?
static bool app_ink_in_canvas(const App_InkFrame *f, const App_InkStroke *s)
{
    if (s->shown_count == 0) {
        return false;
    }
    f32 reach = app_ink_reach(s, f->scale);
    Rect box = s->shown_box;
    return box.x1 + reach > f->canvas.x0 && box.x0 - reach < f->canvas.x1 &&
           box.y1 + reach > f->canvas.y0 && box.y0 - reach < f->canvas.y1;
}

static void app_ink_paint(void *user, R_Frame *render, Rect rect, Rect visible)
{
    (void) rect;
    App *app = user;
    App_Ink *ink = &app->ink;
    App_InkFrame *f = app_ink_building(ink);
    f->scale = app->scale;
    // As máscaras guardadas passaram do limite: saem todas agora, antes de qualquer comando deste
    // quadro apontar para elas (os do anterior já foram pintados), e as à vista são refeitas.
    bool reset = ink->mask_bytes > ink->mask_budget;
    if (reset) {
        app_ink_masks_reset(ink);
    }
    app_ink_spots_measure(app, f);
    app_ink_spot_index(f);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    Rect canvas = rect_is_empty(scroll.view) ? visible : scroll.view;
    canvas.y1 -= app->footer_h * app->scale;
    f->canvas = canvas;
    f->bar = scroll.max > 0.0f ? APP_INK_SCROLLBAR_DP * app->scale : 0.0f;
    f->painted = true;
    // Os traços à vista, cada um com a máscara dele (o que está fora da área que desenha nem é
    // rasterizado: a máscara guardada fica para quando ele voltar), e o em curso.
    App_InkItem *items = PUSH_ARRAY_NO_ZERO(f->arena, App_InkItem, (u64) ink->count + 1u);
    u32 count = 0;
    for (u32 i = 0; i < ink->count; i++) {
        App_InkStroke *s = &ink->strokes[i];
        if (s->erased) {
            s->shown_count = 0;
            continue;
        }
        app_ink_place(f, s);
        i32 x = 0;
        i32 y = 0;
        if (!app_ink_in_canvas(f, s) || !app_ink_mask(app, f, s, false, &x, &y)) {
            continue;
        }
        items[count++] = (App_InkItem) {
            .stroke = s, .rect = {x, y, x + s->mask_w, y + s->mask_h}, .x = x, .y = y};
    }
    App_InkLive live = {0};
    if (ink->drawing && ink->live.point_count > 0) {
        App_InkStroke *s = &ink->live;
        app_ink_place(f, s);
        if (app_ink_in_canvas(f, s) && app_ink_live_prepare(app, f, &live)) {
            items[count++] = (App_InkItem) {.stroke = s,
                                            .live = true,
                                            .rect = live.rect,
                                            .x = s->mask_x + (i32) live.move.x,
                                            .y = s->mask_y + (i32) live.move.y};
        }
    }
    app_ink_cluster(f->arena, items, count);
    // Os marca-textos antes (embaixo) dos lápis; cada conjunto na ordem do traço mais antigo dele.
    r_push_clip(render, canvas);
    for (u32 pass = 0; pass < 2; pass++) {
        for (u32 i = 0; i < count; i++) {
            if (items[i].stroke->marker == (pass == 0) && app_ink_root(items, i) == i) {
                app_ink_paint_cluster(app, f, render, items, i, &live);
            }
        }
    }
    r_pop_clip(render);
    if (reset && ink->mask_bytes > ink->mask_budget) {
        // Só as máscaras à vista já passam do limite: ele cresce, senão tudo seria refeito a cada
        // quadro.
        ink->mask_budget = ink->mask_bytes * 2u;
    }
}
