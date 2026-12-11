// raster_pintura.c — a pintura (raster.h, "Pintura"), incluída por raster.c: a cor de cada ponto de
// uma pintura (sólida ou degradê), a mistura pela máscara (source over) e os modos de composição
// (os do Compositing and Blending Level 1 do W3C, na ordem do COLRv1).
//
// Tudo no espaço sRGB, como os navegadores e o Skia desenham o COLRv1 e o SVG: a conta em f32 sobre
// os canais pré-multiplicados de 8 bits, arredondada de volta a cada escrita. As paradas de um
// degradê são interpoladas sem pré-multiplicar (como o SVG e o Skia), e a cor resultante é
// pré-multiplicada para a mistura. A linha do degradê vale do menor ao maior offset das paradas, e
// o pad, o repeat e o reflect agem fora desse intervalo (o COLRv1; quem quer o [0, 1] do SVG põe
// paradas em 0 e em 1). Paradas com o mesmo offset: abaixo dele vale a primeira, a partir dele a
// última.

typedef struct Raster_Rgba {
    f32 r, g, b, a; // pré-multiplicados, em [0, 1]
} Raster_Rgba;

static Raster_Rgba raster_rgba_from_pixel(u32 p)
{
    static constexpr f32 k = 1.0f / 255.0f;
    return (Raster_Rgba) {(f32) ((p >> 16u) & 0xFFu) * k, (f32) ((p >> 8u) & 0xFFu) * k,
                          (f32) (p & 0xFFu) * k, (f32) (p >> 24u) * k};
}

static u32 raster_channel(f32 v)
{
    if (!(v > 0.0f)) {
        return 0;
    }
    return v >= 1.0f ? 255u : (u32) (v * 255.0f + 0.5f);
}

static u32 raster_rgba_to_pixel(Raster_Rgba c)
{
    u32 a = raster_channel(c.a);
    u32 r = MIN(raster_channel(c.r), a);
    u32 g = MIN(raster_channel(c.g), a);
    u32 b = MIN(raster_channel(c.b), a);
    return a << 24u | r << 16u | g << 8u | b;
}

// A cor (não pré-multiplicada) de 8 bits em f32 pré-multiplicado.
static Raster_Rgba raster_rgba_from_color(Color c)
{
    static constexpr f32 k = 1.0f / 255.0f;
    f32 a = (f32) color_a(c) * k;
    return (Raster_Rgba) {(f32) color_r(c) * k * a, (f32) color_g(c) * k * a,
                          (f32) color_b(c) * k * a, a};
}

// ---- Degradês
// ------------------------------------------------------------------------------------

typedef struct Raster_Shader {
    const Raster_Paint *paint;
    Raster_Rgba solid;
    Raster_Affine inverse; // imagem → degradê
    f32 first, last;       // o intervalo das paradas
    // LINEAR: a direção sobre o comprimento ao quadrado.
    V2 axis;
    // RADIAL: as diferenças dos círculos e o coeficiente do quadrado.
    V2 dc;
    f32 dr, a, a_epsilon;
} Raster_Shader;

// A cor da linha do degradê em t (já com o pad, o repeat ou o reflect); false = transparente.
static bool raster_color_line(const Raster_Shader *s, f32 t, Raster_Rgba *out)
{
    const Raster_Paint *p = s->paint;
    if (!isfinite(t)) {
        if (isnan(t) || p->extend != RASTER_EXTEND_PAD) {
            return false;
        }
    }
    if (p->stop_count == 1) {
        *out = raster_rgba_from_color(p->stops[0].color); // uma parada: a linha inteira
        return true;
    }
    f32 span = s->last - s->first;
    if (!(span > 0.0f)) {
        // Todas no mesmo offset: só o pad tem cor (a primeira abaixo, a última a partir dele).
        if (p->extend != RASTER_EXTEND_PAD) {
            return false;
        }
        *out = raster_rgba_from_color(p->stops[t < s->first ? 0 : p->stop_count - 1].color);
        return true;
    }
    switch (p->extend) {
    case RASTER_EXTEND_PAD:
        t = f32_clamp(t, s->first, s->last);
        break;
    case RASTER_EXTEND_REPEAT: {
        f32 u = (t - s->first) / span;
        u -= floorf(u);
        t = s->first + u * span;
        break;
    }
    case RASTER_EXTEND_REFLECT: {
        f32 u = (t - s->first) / span;
        u -= 2.0f * floorf(u * 0.5f);
        if (u > 1.0f) {
            u = 2.0f - u;
        }
        t = s->first + u * span;
        break;
    }
    }
    // O primeiro offset maior que t: o trecho é o da parada antes dele até ele.
    u32 next = 0;
    while (next < p->stop_count && !(p->stops[next].offset > t)) {
        next++;
    }
    if (next == 0) {
        *out = raster_rgba_from_color(p->stops[0].color);
        return true;
    }
    if (next == p->stop_count) {
        *out = raster_rgba_from_color(p->stops[p->stop_count - 1].color);
        return true;
    }
    const Raster_Stop *a = &p->stops[next - 1];
    const Raster_Stop *b = &p->stops[next];
    f32 f = (t - a->offset) / (b->offset - a->offset);
    f32 alpha = f32_lerp((f32) color_a(a->color), (f32) color_a(b->color), f) / 255.0f;
    f32 scale = alpha / 255.0f;
    *out = (Raster_Rgba) {
        f32_lerp((f32) color_r(a->color), (f32) color_r(b->color), f) * scale,
        f32_lerp((f32) color_g(a->color), (f32) color_g(b->color), f) * scale,
        f32_lerp((f32) color_b(a->color), (f32) color_b(b->color), f) * scale,
        alpha,
    };
    return true;
}

static bool raster_shader_prepare(const Raster_Paint *paint, Raster_Shader *s)
{
    *s = (Raster_Shader) {.paint = paint};
    if (paint->kind == RASTER_PAINT_SOLID) {
        s->solid = raster_rgba_from_color(paint->color);
        return s->solid.a > 0.0f;
    }
    if (paint->stops == nullptr || paint->stop_count == 0 ||
        !raster_affine_invert(paint->transform, &s->inverse)) {
        return false;
    }
    s->first = paint->stops[0].offset;
    s->last = paint->stops[paint->stop_count - 1].offset;
    if (!isfinite(s->first) || !isfinite(s->last)) {
        return false;
    }
    switch (paint->kind) {
    case RASTER_PAINT_SOLID:
        break;
    case RASTER_PAINT_LINEAR: {
        V2 d = v2_sub(paint->p1, paint->p0);
        f32 length_sq = d.x * d.x + d.y * d.y;
        if (!(length_sq > 0.0f) || !isfinite(length_sq)) {
            return false; // sem direção: nada
        }
        s->axis = v2_scale(d, 1.0f / length_sq);
        break;
    }
    case RASTER_PAINT_RADIAL: {
        if (paint->r0 == 0.0f && paint->r1 == 0.0f) {
            return false; // raio zero sempre: nada
        }
        s->dc = v2_sub(paint->p1, paint->p0);
        s->dr = paint->r1 - paint->r0;
        f32 dc_sq = s->dc.x * s->dc.x + s->dc.y * s->dc.y;
        s->a = dc_sq - s->dr * s->dr;
        s->a_epsilon = 1e-6f * (dc_sq + s->dr * s->dr);
        if (!isfinite(s->a)) {
            return false;
        }
        break;
    }
    case RASTER_PAINT_SWEEP:
        if (!isfinite(paint->start) || !isfinite(paint->end)) {
            return false;
        }
        break;
    }
    return true;
}

// A cor da pintura no ponto (x, y) da imagem; false = transparente ali.
static bool raster_shader_at(const Raster_Shader *s, f32 x, f32 y, Raster_Rgba *out)
{
    const Raster_Paint *p = s->paint;
    if (p->kind == RASTER_PAINT_SOLID) {
        *out = s->solid;
        return true;
    }
    V2 q = raster_affine_apply(s->inverse, (V2) {x, y});
    f32 t = 0.0f;
    switch (p->kind) {
    case RASTER_PAINT_SOLID:
        break;
    case RASTER_PAINT_LINEAR:
        t = (q.x - p->p0.x) * s->axis.x + (q.y - p->p0.y) * s->axis.y;
        break;
    case RASTER_PAINT_RADIAL: {
        // O maior t com o ponto no círculo t (centro p0 + t·dc, raio r0 + t·dr): a·t² − 2b·t + c
        // = 0. O raio zero conta (o COLRv1 pede raio > 0, mas o ponto amostrado em cima do foco
        // ficaria sem cor, um furo de um pixel no centro de um degradê concêntrico).
        V2 pd = v2_sub(q, p->p0);
        f32 b = pd.x * s->dc.x + pd.y * s->dc.y + p->r0 * s->dr;
        f32 c = pd.x * pd.x + pd.y * pd.y - p->r0 * p->r0;
        if (fabsf(s->a) <= s->a_epsilon) {
            if (b == 0.0f) {
                return false;
            }
            t = c / (2.0f * b);
            if (!(p->r0 + t * s->dr >= 0.0f)) {
                return false;
            }
            break;
        }
        f32 discriminant = b * b - s->a * c;
        if (!(discriminant >= 0.0f)) {
            return false;
        }
        f32 root = sqrtf(discriminant);
        f32 t1 = (b + root) / s->a;
        f32 t2 = (b - root) / s->a;
        f32 high = MAX(t1, t2);
        f32 low = MIN(t1, t2);
        if (p->r0 + high * s->dr >= 0.0f) {
            t = high;
        } else if (p->r0 + low * s->dr >= 0.0f) {
            t = low;
        } else {
            return false;
        }
        break;
    }
    case RASTER_PAINT_SWEEP: {
        // O ângulo do ponto em [0°, 360°), anti-horário a partir de +x no espaço do degradê.
        f32 angle = f32_atan2(q.y - p->p0.y, q.x - p->p0.x) * (180.0f / F32_PI);
        if (angle < 0.0f) {
            angle += 360.0f;
        }
        if (p->end == p->start) {
            if (p->extend != RASTER_EXTEND_PAD) {
                return false;
            }
            t = angle < p->start ? -INFINITY : INFINITY;
        } else {
            t = (angle - p->start) / (p->end - p->start);
        }
        break;
    }
    }
    return raster_color_line(s, t, out);
}

void raster_paint_fill(Bitmap image, const u8 *coverage, RectI area, i32 stride,
                       const Raster_Paint *paint)
{
    ASSERT(paint != nullptr);
    RectI clip = recti_intersect(area, (RectI) {0, 0, image.width, image.height});
    if (recti_is_empty(clip)) {
        return;
    }
    ASSERT(image.pixels != nullptr && image.stride >= image.width);
    Raster_Shader shader;
    if (!raster_shader_prepare(paint, &shader)) {
        return;
    }
    for (i32 y = clip.y0; y < clip.y1; y++) {
        u32 *row = image.pixels + (i64) y * image.stride;
        for (i32 x = clip.x0; x < clip.x1; x++) {
            u32 cover = 255;
            if (coverage != nullptr) {
                cover = coverage[(i64) (y - area.y0) * stride + (x - area.x0)];
                if (cover == 0) {
                    continue;
                }
            }
            Raster_Rgba s;
            if (!raster_shader_at(&shader, (f32) x + 0.5f, (f32) y + 0.5f, &s)) {
                continue;
            }
            f32 k = (f32) cover / 255.0f;
            Raster_Rgba d = raster_rgba_from_pixel(row[x]);
            f32 keep = 1.0f - s.a * k;
            row[x] = raster_rgba_to_pixel((Raster_Rgba) {
                s.r * k + d.r * keep,
                s.g * k + d.g * keep,
                s.b * k + d.b * keep,
                s.a * k + d.a * keep,
            });
        }
    }
}

// ---- Composição
// ----------------------------------------------------------------------------------

typedef struct Raster_Rgb {
    f32 r, g, b;
} Raster_Rgb;

static f32 raster_lum(Raster_Rgb c) { return 0.3f * c.r + 0.59f * c.g + 0.11f * c.b; }

static Raster_Rgb raster_clip_color(Raster_Rgb c)
{
    f32 l = raster_lum(c);
    f32 n = MIN(c.r, MIN(c.g, c.b));
    f32 x = MAX(c.r, MAX(c.g, c.b));
    if (n < 0.0f && l - n > 0.0f) {
        f32 k = l / (l - n);
        c = (Raster_Rgb) {l + (c.r - l) * k, l + (c.g - l) * k, l + (c.b - l) * k};
    }
    if (x > 1.0f && x - l > 0.0f) {
        f32 k = (1.0f - l) / (x - l);
        c = (Raster_Rgb) {l + (c.r - l) * k, l + (c.g - l) * k, l + (c.b - l) * k};
    }
    return c;
}

static Raster_Rgb raster_set_lum(Raster_Rgb c, f32 l)
{
    f32 d = l - raster_lum(c);
    return raster_clip_color((Raster_Rgb) {c.r + d, c.g + d, c.b + d});
}

static f32 raster_sat(Raster_Rgb c) { return MAX(c.r, MAX(c.g, c.b)) - MIN(c.r, MIN(c.g, c.b)); }

static Raster_Rgb raster_set_sat(Raster_Rgb c, f32 s)
{
    f32 *v[3] = {&c.r, &c.g, &c.b};
    // Ordena os ponteiros: v[0] o menor, v[2] o maior.
    for (u32 i = 0; i < 2; i++) {
        for (u32 j = 0; j + 1 < 3 - i; j++) {
            if (*v[j] > *v[j + 1]) {
                f32 *swap = v[j];
                v[j] = v[j + 1];
                v[j + 1] = swap;
            }
        }
    }
    if (*v[2] > *v[0]) {
        *v[1] = (*v[1] - *v[0]) * s / (*v[2] - *v[0]);
        *v[2] = s;
    } else {
        *v[1] = 0.0f;
        *v[2] = 0.0f;
    }
    *v[0] = 0.0f;
    return c;
}

// As funções de mistura separáveis, B(fundo, fonte), em cores não pré-multiplicadas.
static f32 raster_blend_channel(Raster_Composite mode, f32 cb, f32 cs)
{
    switch (mode) {
    case RASTER_COMPOSITE_SCREEN:
        return cb + cs - cb * cs;
    case RASTER_COMPOSITE_OVERLAY:
        return cb <= 0.5f ? 2.0f * cs * cb : 1.0f - 2.0f * (1.0f - cs) * (1.0f - cb);
    case RASTER_COMPOSITE_DARKEN:
        return MIN(cb, cs);
    case RASTER_COMPOSITE_LIGHTEN:
        return MAX(cb, cs);
    case RASTER_COMPOSITE_COLOR_DODGE:
        if (cb == 0.0f) {
            return 0.0f;
        }
        return cs >= 1.0f ? 1.0f : MIN(1.0f, cb / (1.0f - cs));
    case RASTER_COMPOSITE_COLOR_BURN:
        if (cb >= 1.0f) {
            return 1.0f;
        }
        return cs <= 0.0f ? 0.0f : 1.0f - MIN(1.0f, (1.0f - cb) / cs);
    case RASTER_COMPOSITE_HARD_LIGHT:
        return cs <= 0.5f ? 2.0f * cb * cs : 1.0f - 2.0f * (1.0f - cb) * (1.0f - cs);
    case RASTER_COMPOSITE_SOFT_LIGHT: {
        if (cs <= 0.5f) {
            return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
        }
        f32 d = cb <= 0.25f ? ((16.0f * cb - 12.0f) * cb + 4.0f) * cb : sqrtf(cb);
        return cb + (2.0f * cs - 1.0f) * (d - cb);
    }
    case RASTER_COMPOSITE_DIFFERENCE:
        return fabsf(cb - cs);
    case RASTER_COMPOSITE_EXCLUSION:
        return cb + cs - 2.0f * cb * cs;
    case RASTER_COMPOSITE_MULTIPLY:
        return cb * cs;
    default:
        return cs;
    }
}

static Raster_Rgba raster_composite_pixel(Raster_Composite mode, Raster_Rgba s, Raster_Rgba d)
{
    // Porter-Duff: o resultado é s·Fa + d·Fb.
    f32 fa = 0.0f;
    f32 fb = 0.0f;
    switch (mode) {
    case RASTER_COMPOSITE_CLEAR:
        break;
    case RASTER_COMPOSITE_SRC:
        fa = 1.0f;
        break;
    case RASTER_COMPOSITE_DEST:
        fb = 1.0f;
        break;
    case RASTER_COMPOSITE_SRC_OVER:
        fa = 1.0f;
        fb = 1.0f - s.a;
        break;
    case RASTER_COMPOSITE_DEST_OVER:
        fa = 1.0f - d.a;
        fb = 1.0f;
        break;
    case RASTER_COMPOSITE_SRC_IN:
        fa = d.a;
        break;
    case RASTER_COMPOSITE_DEST_IN:
        fb = s.a;
        break;
    case RASTER_COMPOSITE_SRC_OUT:
        fa = 1.0f - d.a;
        break;
    case RASTER_COMPOSITE_DEST_OUT:
        fb = 1.0f - s.a;
        break;
    case RASTER_COMPOSITE_SRC_ATOP:
        fa = d.a;
        fb = 1.0f - s.a;
        break;
    case RASTER_COMPOSITE_DEST_ATOP:
        fa = 1.0f - d.a;
        fb = s.a;
        break;
    case RASTER_COMPOSITE_XOR:
        fa = 1.0f - d.a;
        fb = 1.0f - s.a;
        break;
    case RASTER_COMPOSITE_PLUS:
        return (Raster_Rgba) {MIN(1.0f, s.r + d.r), MIN(1.0f, s.g + d.g), MIN(1.0f, s.b + d.b),
                              MIN(1.0f, s.a + d.a)};
    default: {
        // As misturas: co = cs·(1 − αb) + cb·(1 − αs) + αs·αb·B(Cb, Cs).
        Raster_Rgb cs = {0.0f, 0.0f, 0.0f};
        Raster_Rgb cb = {0.0f, 0.0f, 0.0f};
        if (s.a > 0.0f) {
            cs = (Raster_Rgb) {s.r / s.a, s.g / s.a, s.b / s.a};
        }
        if (d.a > 0.0f) {
            cb = (Raster_Rgb) {d.r / d.a, d.g / d.a, d.b / d.a};
        }
        Raster_Rgb blended;
        switch (mode) {
        case RASTER_COMPOSITE_HUE:
            blended = raster_set_lum(raster_set_sat(cs, raster_sat(cb)), raster_lum(cb));
            break;
        case RASTER_COMPOSITE_SATURATION:
            blended = raster_set_lum(raster_set_sat(cb, raster_sat(cs)), raster_lum(cb));
            break;
        case RASTER_COMPOSITE_COLOR:
            blended = raster_set_lum(cs, raster_lum(cb));
            break;
        case RASTER_COMPOSITE_LUMINOSITY:
            blended = raster_set_lum(cb, raster_lum(cs));
            break;
        default:
            blended = (Raster_Rgb) {raster_blend_channel(mode, cb.r, cs.r),
                                    raster_blend_channel(mode, cb.g, cs.g),
                                    raster_blend_channel(mode, cb.b, cs.b)};
            break;
        }
        f32 both = s.a * d.a;
        return (Raster_Rgba) {
            s.r * (1.0f - d.a) + d.r * (1.0f - s.a) + both * blended.r,
            s.g * (1.0f - d.a) + d.g * (1.0f - s.a) + both * blended.g,
            s.b * (1.0f - d.a) + d.b * (1.0f - s.a) + both * blended.b,
            s.a + d.a - both,
        };
    }
    }
    return (Raster_Rgba) {s.r * fa + d.r * fb, s.g * fa + d.g * fb, s.b * fa + d.b * fb,
                          s.a * fa + d.a * fb};
}

void raster_composite(Bitmap backdrop, Bitmap source, Raster_Composite mode, f32 opacity)
{
    ASSERT(backdrop.width == source.width && backdrop.height == source.height);
    ASSERT(mode < RASTER_COMPOSITE_COUNT);
    if (backdrop.width <= 0 || backdrop.height <= 0) {
        return;
    }
    ASSERT(backdrop.pixels != nullptr && source.pixels != nullptr);
    f32 k = opacity >= 0.0f ? MIN(opacity, 1.0f) : 0.0f; // NaN vale 0
    for (i32 y = 0; y < backdrop.height; y++) {
        u32 *d = backdrop.pixels + (i64) y * backdrop.stride;
        const u32 *s = source.pixels + (i64) y * source.stride;
        for (i32 x = 0; x < backdrop.width; x++) {
            if (mode == RASTER_COMPOSITE_SRC_OVER && (s[x] == 0 || k == 0.0f)) {
                continue; // o caso comum: nada a misturar
            }
            Raster_Rgba src = raster_rgba_from_pixel(s[x]);
            src = (Raster_Rgba) {src.r * k, src.g * k, src.b * k, src.a * k};
            d[x] = raster_rgba_to_pixel(
                raster_composite_pixel(mode, src, raster_rgba_from_pixel(d[x])));
        }
    }
}

void raster_image_unpremultiply(Bitmap image)
{
    for (i32 y = 0; y < image.height; y++) {
        u32 *row = image.pixels + (i64) y * image.stride;
        for (i32 x = 0; x < image.width; x++) {
            u32 p = row[x];
            u32 a = p >> 24u;
            if (a == 0) {
                row[x] = 0;
                continue;
            }
            if (a == 255) {
                continue;
            }
            u32 r = MIN(255u, (((p >> 16u) & 0xFFu) * 255u + a / 2u) / a);
            u32 g = MIN(255u, (((p >> 8u) & 0xFFu) * 255u + a / 2u) / a);
            u32 b = MIN(255u, ((p & 0xFFu) * 255u + a / 2u) / a);
            row[x] = a << 24u | r << 16u | g << 8u | b;
        }
    }
}
