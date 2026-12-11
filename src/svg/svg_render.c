// svg_render.c — o desenho (svg.c): a árvore percorrida com o estilo calculado e as transformações.
//
// Cada forma vira um caminho no espaço do usuário; o traço é feito ali (a largura no espaço do
// usuário, como o SVG manda, também com escala desigual), e os dois são levados à imagem pela
// transformação e preenchidos (o preenchimento pela regra dele, o traço pela não-zero) só na caixa
// deles. A pintura é a cor ou o degradê (as coordenadas na caixa do elemento ou no espaço do
// usuário). Os marcadores vão depois do traço, nos vértices. O texto é posto em pedaços (um por x
// absoluto), alinhado pelo text-anchor e pela linha de base, e desenhado pelos contornos dos
// glifos (os coloridos pela COLR, em qualquer transformação). Um grupo ou uma forma com opacidade
// e mais de uma camada de tinta é desenhado numa camada própria e composto com ela; passando de
// SVG_MAX_LAYERS camadas, a opacidade vai na tinta de cada forma.
//
// A recursão (os elementos, os <use>, os marcadores e os <svg> de dentro) é limitada a
// SVG_MAX_RENDER_DEPTH níveis: a pilha fica abaixo de algumas centenas de KB.

#define SVG_MAX_RENDER_DEPTH 96u

typedef struct Svg_Render {
    Svg_Context ctx;
    const Svg_Fonts *fonts;
    Arena *scratch; // rascunho: caminhos, máscaras, camadas (devolvidos por elemento)
    Bitmap canvas;  // a camada em que se pinta (pré-multiplicada)
    V2 viewport;    // o viewport em vigor: a base das medidas em %
    f32 alpha;      // a opacidade dos grupos que ficaram sem camada
    u32 layers;
    u32 depth;
    const Svg_Node *active[SVG_MAX_REFS]; // os alvos de <use> e os marcadores em curso
    u32 active_count;
    u64 points; // os pontos das formas desenhadas até aqui (SVG_MAX_POINTS)
    u64 filled; // os pixels pintados até aqui (SVG_MAX_FILLED)
} Svg_Render;

static bool svg_render_spent(const Svg_Render *r)
{
    return r->points > SVG_MAX_POINTS || r->filled > SVG_MAX_FILLED;
}

static void svg_render_node(Svg_Render *r, const Svg_Node *node, const Svg_Style *parent,
                            Raster_Affine ctm);

typedef enum : u8 {
    SVG_AXIS_X,
    SVG_AXIS_Y,
    SVG_AXIS_DIAGONAL, // a diagonal normalizada do viewport (√((w² + h²)/2)): raios e traços
} Svg_Axis;

static f32 svg_axis_base(const Svg_Render *r, Svg_Axis axis)
{
    switch (axis) {
    case SVG_AXIS_X:
        return r->viewport.x;
    case SVG_AXIS_Y:
        return r->viewport.y;
    case SVG_AXIS_DIAGONAL:
        return sqrtf((r->viewport.x * r->viewport.x + r->viewport.y * r->viewport.y) * 0.5f);
    }
    return 0.0f;
}

// Um atributo de medida em px (sem ele, ou inválido, `fallback`).
static f32 svg_attr_px(const Svg_Render *r, const Svg_Node *node, Str8 name, f32 font_size,
                       Svg_Axis axis, f32 fallback)
{
    Svg_Length length;
    if (!svg_length(svg_attr(node, name), &length)) {
        return fallback;
    }
    return svg_length_px(length, font_size, svg_axis_base(r, axis));
}

static f32 svg_affine_scale(Raster_Affine m) { return sqrtf(fabsf(m.xx * m.yy - m.xy * m.yx)); }

static Raster_Affine svg_translate(f32 x, f32 y)
{
    return (Raster_Affine) {1.0f, 0.0f, 0.0f, 1.0f, x, y};
}

// O viewBox: x, y, largura e altura (positivas).
static bool svg_viewbox(Str8 s, Rect *out)
{
    f32 v[4];
    u64 at = 0;
    if (!svg_numbers(s, &at, v, 4) || !(v[2] > 0.0f) || !(v[3] > 0.0f)) {
        return false;
    }
    svg_skip_separator(s, &at);
    if (at != s.len) {
        return false;
    }
    *out = (Rect) {v[0], v[1], v[0] + v[2], v[1] + v[3]};
    return true;
}

// A transformação que encaixa o viewBox no viewport (x, y, w, h) pelo preserveAspectRatio
// (xMidYMid meet, sem ele).
static Raster_Affine svg_fit(Rect box, Str8 aspect, f32 x, f32 y, f32 w, f32 h)
{
    f32 bw = rect_width(box);
    f32 bh = rect_height(box);
    f32 sx = w / bw;
    f32 sy = h / bh;
    aspect = str8_trim(aspect);
    if (str8_starts_with(aspect, S8("defer"))) {
        aspect = str8_trim(str8_skip(aspect, 5));
    }
    u64 space = 0;
    while (space < aspect.len && !svg_is_space(aspect.data[space])) {
        space++;
    }
    Str8 align = str8_prefix(aspect, space);
    bool slice = svg_equal_nocase(str8_trim(str8_skip(aspect, space)), "slice");
    f32 ax = 0.5f;
    f32 ay = 0.5f;
    if (svg_equal_nocase(align, "none")) {
        return (Raster_Affine) {sx, 0.0f, 0.0f, sy, x - box.x0 * sx, y - box.y0 * sy};
    }
    if (align.len == 8) {
        // xMinYMin ... xMaxYMax: a letra 3 e a 7 dizem o lado (n: Min, d: Mid, x: Max).
        ax = align.data[3] == 'n' ? 0.0f : (align.data[3] == 'x' ? 1.0f : 0.5f);
        ay = align.data[7] == 'n' ? 0.0f : (align.data[7] == 'x' ? 1.0f : 0.5f);
    }
    f32 s = slice ? MAX(sx, sy) : MIN(sx, sy);
    return (Raster_Affine) {
        s, 0.0f, 0.0f, s, x - box.x0 * s + (w - bw * s) * ax, y - box.y0 * s + (h - bh * s) * ay};
}

// Entra num alvo de <use> ou num marcador: false (não desenha) num ciclo ou no limite.
static bool svg_render_enter(Svg_Render *r, const Svg_Node *target)
{
    if (r->active_count >= SVG_MAX_REFS) {
        return false;
    }
    for (u32 i = 0; i < r->active_count; i++) {
        if (r->active[i] == target) {
            return false;
        }
    }
    r->active[r->active_count++] = target;
    return true;
}

static void svg_render_leave(Svg_Render *r) { r->active_count--; }

// O estilo calculado de `node` pelos ancestrais dele (o de um marcador e o de uma parada, que não
// herdam de quem os usa).
static void svg_style_chain(const Svg_Render *r, const Svg_Node *node, Svg_Style *out)
{
    const Svg_Node *chain[SVG_MAX_DEPTH + 1];
    u32 count = 0;
    for (const Svg_Node *at = node; at != nullptr && count < ARRAY_COUNT(chain); at = at->parent) {
        chain[count++] = at;
    }
    Svg_Style style = svg_style_initial(r->ctx.theme);
    for (u32 i = count; i > 0; i--) {
        Svg_Style next;
        svg_style_compute(&r->ctx, r->scratch, chain[i - 1], &style, &next);
        style = next;
    }
    *out = style;
}

// ---- Pintura
// -------------------------------------------------------------------------------------

static Color svg_color_alpha(Color c, f32 alpha)
{
    f32 a = (f32) color_a(c) * f32_clamp(alpha, 0.0f, 1.0f);
    return (c & 0x00FFFFFFu) | (Color) (u32) (a + 0.5f) << 24u;
}

// Uma coordenada de degradê: nas unidades da caixa, o número ou o % (fração); no espaço do
// usuário, a medida (o % do viewport).
static f32 svg_gradient_coord(const Svg_Render *r, Str8 value, bool user, Svg_Axis axis,
                              f32 fallback)
{
    Svg_Length length;
    if (!svg_length(value, &length)) {
        return fallback;
    }
    if (!user) {
        return length.unit == SVG_UNIT_PERCENT ? length.value / 100.0f : length.value;
    }
    return svg_length_px(length, 16.0f, svg_axis_base(r, axis));
}

// O degradê `g` (linear ou radial, com os atributos e as paradas que o href empresta) para um
// elemento de caixa `bbox` (espaço do usuário) pela transformação m; false se ele não pinta nada
// (sem paradas, ou nas unidades de uma caixa sem largura ou altura).
static bool svg_gradient(Svg_Render *r, const Svg_Node *g, f32 opacity, Rect bbox, Raster_Affine m,
                         Raster_Paint *out, Raster_Stop *stops)
{
    const Svg_Node *chain[16];
    u32 n = 0;
    for (const Svg_Node *at = g; at != nullptr && n < ARRAY_COUNT(chain);) {
        bool seen = false;
        for (u32 i = 0; i < n; i++) {
            seen = seen || chain[i] == at;
        }
        if (seen) {
            break;
        }
        chain[n++] = at;
        Str8 href = str8_trim(svg_attr(at, S8("href")));
        const Svg_Node *next =
            str8_starts_with(href, S8("#")) ? svg_by_id(r->ctx.doc, str8_skip(href, 1)) : nullptr;
        if (next == nullptr ||
            (next->tag != SVG_TAG_LINEAR_GRADIENT && next->tag != SVG_TAG_RADIAL_GRADIENT)) {
            break;
        }
        at = next;
    }
#define SVG_GRADIENT_ATTR(name, out_value)                   \
    do {                                                     \
        (out_value) = (Str8) {nullptr, 0};                   \
        for (u32 i_ = 0; i_ < n; i_++) {                     \
            if (svg_has_attr(chain[i_], S8(name))) {         \
                (out_value) = svg_attr(chain[i_], S8(name)); \
                break;                                       \
            }                                                \
        }                                                    \
    } while (0)
    // As paradas: as do primeiro da cadeia que tem alguma.
    const Svg_Node *owner = nullptr;
    for (u32 i = 0; i < n && owner == nullptr; i++) {
        for (const Svg_Node *child = chain[i]->first; child != nullptr; child = child->next) {
            if (child->tag == SVG_TAG_STOP && !child->is_text) {
                owner = chain[i];
                break;
            }
        }
    }
    if (owner == nullptr) {
        return false;
    }
    u32 count = 0;
    f32 last = 0.0f;
    for (const Svg_Node *child = owner->first; child != nullptr; child = child->next) {
        if (child->tag != SVG_TAG_STOP || child->is_text || count + 2 >= SVG_MAX_STOPS) {
            continue;
        }
        Svg_Style style;
        svg_style_chain(r, child, &style);
        f32 offset = 0.0f;
        Str8 value = str8_trim(svg_attr(child, S8("offset")));
        if (value.len > 0) {
            offset = svg_gradient_coord(r, value, false, SVG_AXIS_X, 0.0f);
        }
        offset = MAX(f32_clamp(offset, 0.0f, 1.0f), last);
        last = offset;
        Color color =
            style.stop_color.kind == SVG_PAINT_CURRENT ? style.color : style.stop_color.color;
        stops[1 + count++] =
            (Raster_Stop) {offset, svg_color_alpha(color, style.stop_opacity * opacity)};
    }
    if (count == 0) {
        return false;
    }
    if (count == 1) {
        *out = (Raster_Paint) {.kind = RASTER_PAINT_SOLID, .color = stops[1].color};
        return true;
    }
    // A linha do raster vale do primeiro ao último offset; a do SVG, de 0 a 1 (com as cores das
    // pontas antes e depois): as paradas das pontas completam o intervalo.
    Raster_Stop *list = stops + 1;
    if (list[0].offset > 0.0f) {
        list = stops;
        list[0] = (Raster_Stop) {0.0f, stops[1].color};
        count++;
    }
    if (list[count - 1].offset < 1.0f) {
        list[count] = (Raster_Stop) {1.0f, list[count - 1].color};
        count++;
    }
    Str8 value;
    SVG_GRADIENT_ATTR("gradientUnits", value);
    bool user = svg_equal_nocase(str8_trim(value), "userSpaceOnUse");
    SVG_GRADIENT_ATTR("gradientTransform", value);
    Raster_Affine local = svg_transform(value);
    SVG_GRADIENT_ATTR("spreadMethod", value);
    value = str8_trim(value);
    Raster_Extend extend = svg_equal_nocase(value, "reflect")  ? RASTER_EXTEND_REFLECT
                           : svg_equal_nocase(value, "repeat") ? RASTER_EXTEND_REPEAT
                                                               : RASTER_EXTEND_PAD;
    Raster_Affine base = m;
    if (!user) {
        f32 w = rect_width(bbox);
        f32 h = rect_height(bbox);
        if (!(w > 0.0f) || !(h > 0.0f)) {
            return false;
        }
        base = raster_affine_multiply(m, (Raster_Affine) {w, 0.0f, 0.0f, h, bbox.x0, bbox.y0});
    }
    *out = (Raster_Paint) {
        .extend = extend,
        .stops = list,
        .stop_count = count,
        .transform = raster_affine_multiply(base, local),
    };
    if (g->tag == SVG_TAG_LINEAR_GRADIENT) {
        Str8 x1, y1, x2, y2;
        SVG_GRADIENT_ATTR("x1", x1);
        SVG_GRADIENT_ATTR("y1", y1);
        SVG_GRADIENT_ATTR("x2", x2);
        SVG_GRADIENT_ATTR("y2", y2);
        out->kind = RASTER_PAINT_LINEAR;
        out->p0 = (V2) {svg_gradient_coord(r, x1, user, SVG_AXIS_X, 0.0f),
                        svg_gradient_coord(r, y1, user, SVG_AXIS_Y, 0.0f)};
        out->p1 = (V2) {svg_gradient_coord(r, x2, user, SVG_AXIS_X, user ? r->viewport.x : 1.0f),
                        svg_gradient_coord(r, y2, user, SVG_AXIS_Y, 0.0f)};
        if (out->p0.x == out->p1.x && out->p0.y == out->p1.y) {
            *out = (Raster_Paint) {.kind = RASTER_PAINT_SOLID, .color = list[count - 1].color};
        }
        return true;
    }
    Str8 cx, cy, radius, fx, fy, fr;
    SVG_GRADIENT_ATTR("cx", cx);
    SVG_GRADIENT_ATTR("cy", cy);
    SVG_GRADIENT_ATTR("r", radius);
    SVG_GRADIENT_ATTR("fx", fx);
    SVG_GRADIENT_ATTR("fy", fy);
    SVG_GRADIENT_ATTR("fr", fr);
#undef SVG_GRADIENT_ATTR
    f32 half_x = user ? r->viewport.x * 0.5f : 0.5f;
    f32 half_y = user ? r->viewport.y * 0.5f : 0.5f;
    f32 half_d = user ? svg_axis_base(r, SVG_AXIS_DIAGONAL) * 0.5f : 0.5f;
    V2 center = {svg_gradient_coord(r, cx, user, SVG_AXIS_X, half_x),
                 svg_gradient_coord(r, cy, user, SVG_AXIS_Y, half_y)};
    out->kind = RASTER_PAINT_RADIAL;
    out->p1 = center;
    out->r1 = svg_gradient_coord(r, radius, user, SVG_AXIS_DIAGONAL, half_d);
    out->p0 = (V2) {svg_gradient_coord(r, fx, user, SVG_AXIS_X, center.x),
                    svg_gradient_coord(r, fy, user, SVG_AXIS_Y, center.y)};
    out->r0 = MAX(svg_gradient_coord(r, fr, user, SVG_AXIS_DIAGONAL, 0.0f), 0.0f);
    if (!(out->r1 > 0.0f)) {
        *out = (Raster_Paint) {.kind = RASTER_PAINT_SOLID, .color = list[count - 1].color};
    }
    return true;
}

// A pintura (fill ou stroke) para o elemento de caixa `bbox` pela transformação m, com a
// opacidade; false = nada a pintar. As paradas de um degradê vão em `stops` (SVG_MAX_STOPS).
static bool svg_paint(Svg_Render *r, const Svg_Paint *paint, const Svg_Style *style, f32 opacity,
                      Rect bbox, Raster_Affine m, Raster_Paint *out, Raster_Stop *stops)
{
    opacity *= r->alpha;
    Svg_PaintKind kind = paint->kind;
    Color color = paint->color;
    if (kind == SVG_PAINT_URL) {
        const Svg_Node *target = svg_by_id(r->ctx.doc, paint->url);
        if (target != nullptr &&
            (target->tag == SVG_TAG_LINEAR_GRADIENT || target->tag == SVG_TAG_RADIAL_GRADIENT) &&
            svg_gradient(r, target, opacity, bbox, m, out, stops)) {
            return true;
        }
        kind = paint->fallback_kind;
        color = paint->fallback;
    }
    if (kind == SVG_PAINT_NONE) {
        return false;
    }
    if (kind == SVG_PAINT_CURRENT) {
        color = style->color;
    }
    color = svg_color_alpha(color, opacity);
    if (color_a(color) == 0) {
        return false;
    }
    *out = (Raster_Paint) {.kind = RASTER_PAINT_SOLID, .color = color};
    return true;
}

// Preenche o caminho (já em px da imagem) pela regra, com a pintura, só na caixa dele.
static void svg_fill(Svg_Render *r, const Raster_Path *path, Raster_FillRule rule,
                     const Raster_Paint *paint)
{
    Rect box = raster_path_bounds(path);
    f32 x0 = MAX(floorf(box.x0), 0.0f);
    f32 y0 = MAX(floorf(box.y0), 0.0f);
    f32 x1 = MIN(ceilf(box.x1), (f32) r->canvas.width);
    f32 y1 = MIN(ceilf(box.y1), (f32) r->canvas.height);
    if (!(x1 > x0 && y1 > y0)) {
        return;
    }
    RectI area = {(i32) x0, (i32) y0, (i32) x1, (i32) y1};
    i32 w = area.x1 - area.x0;
    r->filled += (u64) w * (u64) (area.y1 - area.y0);
    r->points += path->point_count;
    if (svg_render_spent(r)) {
        return;
    }
    TempArena temp = temp_begin(r->scratch);
    u8 *mask = PUSH_ARRAY_NO_ZERO(temp.arena, u8, (u64) w * (u64) (area.y1 - area.y0));
    raster_fill_area(path, mask, area, w, rule);
    raster_paint_fill(r->canvas, mask, area, w, paint);
    temp_end(temp);
}

// O traço de `path` (espaço do usuário) em `out`, com o estilo; false sem traço.
static bool svg_stroke_outline(Svg_Render *r, const Raster_Path *path, const Svg_Style *style,
                               Raster_Path *out)
{
    f32 diagonal = svg_axis_base(r, SVG_AXIS_DIAGONAL);
    f32 width = svg_length_px(style->stroke_width, style->font_size, diagonal);
    if (!(width > 0.0f)) {
        return false;
    }
    f32 dashes[SVG_MAX_DASHES];
    f32 total = 0.0f;
    for (u32 i = 0; i < style->dash_count; i++) {
        dashes[i] = svg_length_px(style->dashes[i], style->font_size, diagonal);
        total += dashes[i];
    }
    Raster_Stroke stroke = {
        .width = width,
        .join = style->join,
        .cap = style->cap,
        .miter_limit = style->miter_limit,
        .dashes = style->dash_count > 0 && total > 0.0f ? dashes : nullptr,
        .dash_count = style->dash_count,
        .dash_offset = svg_length_px(style->dash_offset, style->font_size, diagonal),
    };
    raster_stroke(path, out, &stroke);
    return out->point_count > 0;
}

// ---- Marcadores
// ----------------------------------------------------------------------------------

static V2 svg_unit(V2 v)
{
    f32 length = sqrtf(v.x * v.x + v.y * v.y);
    return length > 0.0f ? v2_scale(v, 1.0f / length) : v;
}

static void svg_render_markers(Svg_Render *r, const Svg_Shape *shape, const Svg_Style *style,
                               Raster_Affine m)
{
    f32 stroke_width =
        svg_length_px(style->stroke_width, style->font_size, svg_axis_base(r, SVG_AXIS_DIAGONAL));
    for (u32 i = 0; i < shape->vertex_count; i++) {
        bool first = i == 0;
        bool last = i + 1 == shape->vertex_count;
        Str8 id = first ? style->marker_start : (last ? style->marker_end : style->marker_mid);
        const Svg_Node *marker = svg_by_id(r->ctx.doc, id);
        if (marker == nullptr || marker->tag != SVG_TAG_MARKER || !svg_render_enter(r, marker)) {
            continue;
        }
        const Svg_Vertex *v = &shape->vertices[i];
        V2 direction;
        if (first) {
            direction = svg_direction(v->out, v->in, (V2) {0.0f, 0.0f});
        } else if (last) {
            direction = svg_direction(v->in, v->out, (V2) {0.0f, 0.0f});
        } else {
            V2 sum = v2_add(svg_unit(v->in), svg_unit(v->out));
            direction = sum.x != 0.0f || sum.y != 0.0f ? sum : svg_direction(v->in, v->out, sum);
        }
        f32 angle = 0.0f;
        Str8 orient = str8_trim(svg_attr(marker, S8("orient")));
        bool reverse = svg_equal_nocase(orient, "auto-start-reverse");
        if (svg_equal_nocase(orient, "auto") || reverse) {
            if (direction.x != 0.0f || direction.y != 0.0f) {
                angle = f32_atan2(direction.y, direction.x) * (180.0f / F32_PI);
            }
            if (reverse && first) {
                angle += 180.0f;
            }
        } else if (orient.len > 0) {
            f32 values[4];
            bool percent[4];
            if (svg_color_args(orient, values, percent) == 1) {
                angle = values[0];
            }
        }
        f32 scale =
            svg_equal_nocase(str8_trim(svg_attr(marker, S8("markerUnits"))), "userSpaceOnUse")
                ? 1.0f
                : stroke_width;
        f32 mw = svg_attr_px(r, marker, S8("markerWidth"), style->font_size, SVG_AXIS_X, 3.0f);
        f32 mh = svg_attr_px(r, marker, S8("markerHeight"), style->font_size, SVG_AXIS_Y, 3.0f);
        Rect box;
        Raster_Affine fit = raster_affine_identity();
        V2 viewport = {mw, mh};
        if (svg_viewbox(svg_attr(marker, S8("viewBox")), &box)) {
            fit = svg_fit(box, svg_attr(marker, S8("preserveAspectRatio")), 0.0f, 0.0f, mw, mh);
            viewport = (V2) {rect_width(box), rect_height(box)};
        }
        V2 ref = {svg_attr_px(r, marker, S8("refX"), style->font_size, SVG_AXIS_X, 0.0f),
                  svg_attr_px(r, marker, S8("refY"), style->font_size, SVG_AXIS_Y, 0.0f)};
        ref = raster_affine_apply(fit, ref);
        f32 sine, cosine;
        svg_sincos_degrees(angle, &sine, &cosine);
        Raster_Affine place =
            raster_affine_multiply(m, (Raster_Affine) {cosine * scale, sine * scale, -sine * scale,
                                                       cosine * scale, v->point.x, v->point.y});
        Raster_Affine content = raster_affine_multiply(
            place, raster_affine_multiply(svg_translate(-ref.x, -ref.y), fit));
        TempArena temp = temp_begin(r->scratch);
        Svg_Style marker_style;
        svg_style_chain(r, marker, &marker_style);
        V2 saved = r->viewport;
        r->viewport = viewport;
        for (const Svg_Node *child = marker->first; child != nullptr; child = child->next) {
            svg_render_node(r, child, &marker_style, content);
        }
        r->viewport = saved;
        temp_end(temp);
        svg_render_leave(r);
    }
}

// ---- Formas ----------------------------------------------------------------------------------

static bool svg_has_markers(const Svg_Node *node, const Svg_Style *style)
{
    bool shape = node->tag == SVG_TAG_PATH || node->tag == SVG_TAG_LINE ||
                 node->tag == SVG_TAG_POLYLINE || node->tag == SVG_TAG_POLYGON;
    return shape &&
           (style->marker_start.len > 0 || style->marker_mid.len > 0 || style->marker_end.len > 0);
}

static void svg_render_shape(Svg_Render *r, const Svg_Node *node, const Svg_Style *style,
                             Raster_Affine m)
{
    f32 scale = svg_affine_scale(m);
    if (!style->visible || !(scale > 1e-6f) || !isfinite(scale)) {
        return;
    }
    f32 tolerance = SVG_TOLERANCE / scale;
    f32 fs = style->font_size;
    TempArena temp = temp_begin(r->scratch);
    Svg_Shape shape;
    svg_shape_begin(&shape, temp.arena, tolerance, svg_has_markers(node, style));
    switch (node->tag) {
    case SVG_TAG_PATH:
        svg_path_data(&shape, svg_attr(node, S8("d")));
        break;
    case SVG_TAG_RECT: {
        f32 x = svg_attr_px(r, node, S8("x"), fs, SVG_AXIS_X, 0.0f);
        f32 y = svg_attr_px(r, node, S8("y"), fs, SVG_AXIS_Y, 0.0f);
        f32 w = svg_attr_px(r, node, S8("width"), fs, SVG_AXIS_X, 0.0f);
        f32 h = svg_attr_px(r, node, S8("height"), fs, SVG_AXIS_Y, 0.0f);
        f32 rx = svg_attr_px(r, node, S8("rx"), fs, SVG_AXIS_X, -1.0f);
        f32 ry = svg_attr_px(r, node, S8("ry"), fs, SVG_AXIS_Y, -1.0f);
        if (rx < 0.0f) {
            rx = ry; // o que falta é o outro
        }
        if (ry < 0.0f) {
            ry = rx;
        }
        if (w > 0.0f && h > 0.0f) {
            svg_shape_rect(&shape, x, y, w, h, f32_clamp(rx, 0.0f, w * 0.5f),
                           f32_clamp(ry, 0.0f, h * 0.5f));
        }
        break;
    }
    case SVG_TAG_CIRCLE: {
        f32 radius = svg_attr_px(r, node, S8("r"), fs, SVG_AXIS_DIAGONAL, 0.0f);
        if (radius > 0.0f) {
            svg_shape_ellipse(&shape, svg_attr_px(r, node, S8("cx"), fs, SVG_AXIS_X, 0.0f),
                              svg_attr_px(r, node, S8("cy"), fs, SVG_AXIS_Y, 0.0f), radius, radius);
        }
        break;
    }
    case SVG_TAG_ELLIPSE: {
        f32 rx = svg_attr_px(r, node, S8("rx"), fs, SVG_AXIS_X, -1.0f);
        f32 ry = svg_attr_px(r, node, S8("ry"), fs, SVG_AXIS_Y, -1.0f);
        if (rx < 0.0f) {
            rx = ry;
        }
        if (ry < 0.0f) {
            ry = rx;
        }
        if (rx > 0.0f && ry > 0.0f) {
            svg_shape_ellipse(&shape, svg_attr_px(r, node, S8("cx"), fs, SVG_AXIS_X, 0.0f),
                              svg_attr_px(r, node, S8("cy"), fs, SVG_AXIS_Y, 0.0f), rx, ry);
        }
        break;
    }
    case SVG_TAG_LINE: {
        V2 a = {svg_attr_px(r, node, S8("x1"), fs, SVG_AXIS_X, 0.0f),
                svg_attr_px(r, node, S8("y1"), fs, SVG_AXIS_Y, 0.0f)};
        V2 b = {svg_attr_px(r, node, S8("x2"), fs, SVG_AXIS_X, 0.0f),
                svg_attr_px(r, node, S8("y2"), fs, SVG_AXIS_Y, 0.0f)};
        raster_move_to(&shape.path, a);
        raster_line_to(&shape.path, b);
        svg_vertex_push(&shape, a, (V2) {0.0f, 0.0f}, v2_sub(b, a));
        svg_vertex_push(&shape, b, v2_sub(b, a), (V2) {0.0f, 0.0f});
        break;
    }
    case SVG_TAG_POLYLINE:
    case SVG_TAG_POLYGON:
        svg_shape_points(&shape, svg_attr(node, S8("points")), node->tag == SVG_TAG_POLYGON);
        break;
    default:
        break;
    }
    if (shape.path.point_count > 0) {
        Rect bbox = raster_path_bounds(&shape.path);
        Raster_Stop *stops = PUSH_ARRAY_NO_ZERO(temp.arena, Raster_Stop, 2 * SVG_MAX_STOPS);
        Raster_Path outline;
        raster_path_begin(&outline, temp.arena, tolerance);
        Raster_Paint stroke_paint;
        bool stroked = svg_paint(r, &style->stroke, style, style->stroke_opacity, bbox, m,
                                 &stroke_paint, stops + SVG_MAX_STOPS) &&
                       svg_stroke_outline(r, &shape.path, style, &outline);
        Raster_Paint fill_paint;
        bool filled =
            node->tag != SVG_TAG_LINE &&
            svg_paint(r, &style->fill, style, style->fill_opacity, bbox, m, &fill_paint, stops);
        if (filled) {
            raster_path_transform(&shape.path, m);
            svg_fill(r, &shape.path, style->fill_rule, &fill_paint);
        }
        if (stroked) {
            raster_path_transform(&outline, m);
            svg_fill(r, &outline, RASTER_NONZERO, &stroke_paint);
        }
        if (shape.collect) {
            svg_render_markers(r, &shape, style, m);
        }
    }
    temp_end(temp);
}

// ---- Texto -------------------------------------------------------------------------------------

typedef struct Svg_TextRun {
    Str8 text;
    const Svg_Style *style;
    bool has_x, has_y;
    f32 x, y, dx, dy;
} Svg_TextRun;

typedef struct Svg_TextGlyph {
    const Font_Face *face;
    u32 glyph;
    f32 x, y;
    u32 run;
} Svg_TextGlyph;

static const Font_Face *svg_face(const Svg_Fonts *fonts, const Svg_Style *style)
{
    bool bold = style->font_weight >= 600;
    switch (style->family) {
    case SVG_FAMILY_MONO:
        return fonts->mono;
    case SVG_FAMILY_SERIF:
        return bold ? (style->italic ? fonts->serif_bold_italic : fonts->serif_bold)
                    : (style->italic ? fonts->serif_italic : fonts->serif);
    case SVG_FAMILY_SANS:
        break;
    }
    if (style->italic) {
        return bold ? fonts->sans_bold_italic : fonts->sans_italic;
    }
    return bold ? fonts->sans_bold : (style->font_weight >= 500 ? fonts->sans_medium : fonts->sans);
}

// Os pedaços de texto de <text> (o texto dele e o dos <tspan>, na ordem), com o estilo e as
// posições de cada um; o branco tratado como no CSS (quebras e tabulações viram espaço, os
// seguidos viram um, sem os das pontas).
static u32 svg_text_runs(Svg_Render *r, const Svg_Node *text, const Svg_Style *style,
                         Svg_TextRun *runs, u32 capacity)
{
    u32 count = 0;
    // Pilha dos elementos abertos (text e os tspan de dentro), com o estilo de cada um.
    const Svg_Node *stack[SVG_MAX_DEPTH];
    Svg_Style *styles = PUSH_ARRAY_NO_ZERO(r->scratch, Svg_Style, SVG_MAX_DEPTH);
    u32 depth = 1;
    stack[0] = text;
    styles[0] = *style;
    const Svg_Node *node = text->first;
    // As posições pendentes: as do elemento que abriu, para o primeiro pedaço dele.
    bool has_x = false, has_y = false;
    f32 x = 0.0f, y = 0.0f, dx = 0.0f, dy = 0.0f;
    const Svg_Style *current = &styles[0];
    has_x = svg_has_attr(text, S8("x"));
    has_y = svg_has_attr(text, S8("y"));
    x = svg_attr_px(r, text, S8("x"), style->font_size, SVG_AXIS_X, 0.0f);
    y = svg_attr_px(r, text, S8("y"), style->font_size, SVG_AXIS_Y, 0.0f);
    dx = svg_attr_px(r, text, S8("dx"), style->font_size, SVG_AXIS_X, 0.0f);
    dy = svg_attr_px(r, text, S8("dy"), style->font_size, SVG_AXIS_Y, 0.0f);
    bool space = true; // o anterior foi espaço (ou o começo): o branco seguinte some
    while (depth > 0) {
        if (node == nullptr) {
            depth--;
            if (depth > 0) {
                node = stack[depth]->next;
                current = &styles[depth - 1];
            }
            continue;
        }
        if (node->is_text) {
            u8 *out = PUSH_ARRAY_NO_ZERO(r->scratch, u8, MAX(node->text.len, 1u));
            u64 n = 0;
            for (u64 i = 0; i < node->text.len; i++) {
                u8 c = node->text.data[i];
                if (svg_is_space(c)) {
                    if (!space) {
                        out[n++] = ' ';
                    }
                    space = true;
                } else {
                    out[n++] = c;
                    space = false;
                }
            }
            if ((n > 0 || has_x || has_y || dx != 0.0f || dy != 0.0f) && count < capacity) {
                runs[count++] = (Svg_TextRun) {str8(out, n), current, has_x, has_y, x, y, dx, dy};
                has_x = has_y = false;
                dx = dy = 0.0f;
            }
            node = node->next;
            continue;
        }
        if (node->tag == SVG_TAG_TSPAN && depth < SVG_MAX_DEPTH) {
            svg_style_compute(&r->ctx, r->scratch, node, &styles[depth - 1], &styles[depth]);
            const Svg_Style *s = &styles[depth];
            if (!s->display_none) {
                if (svg_has_attr(node, S8("x"))) {
                    has_x = true;
                    x = svg_attr_px(r, node, S8("x"), s->font_size, SVG_AXIS_X, 0.0f);
                }
                if (svg_has_attr(node, S8("y"))) {
                    has_y = true;
                    y = svg_attr_px(r, node, S8("y"), s->font_size, SVG_AXIS_Y, 0.0f);
                }
                dx += svg_attr_px(r, node, S8("dx"), s->font_size, SVG_AXIS_X, 0.0f);
                dy += svg_attr_px(r, node, S8("dy"), s->font_size, SVG_AXIS_Y, 0.0f);
                stack[depth++] = node;
                current = s;
                node = node->first;
                continue;
            }
        }
        node = node->next; // outro elemento dentro do texto: ignorado
    }
    // Sem o espaço no começo e no fim de cada trecho (um x absoluto começa outro): o espaço entre
    // as linhas de um texto em <tspan> não entra na largura que o text-anchor alinha.
    for (u32 i = 0; i < count; i++) {
        if (runs[i].has_x && runs[i].text.len > 0 && runs[i].text.data[0] == ' ') {
            runs[i].text = str8_skip(runs[i].text, 1);
        }
        bool chunk_ends = i + 1 == count || runs[i + 1].has_x;
        for (u32 k = i + 1; chunk_ends && k > 0; k--) {
            Svg_TextRun *run = &runs[k - 1];
            if (run->text.len > 0) {
                if (run->text.data[run->text.len - 1] == ' ') {
                    run->text.len--;
                }
                break;
            }
        }
    }
    return count;
}

static void svg_render_text(Svg_Render *r, const Svg_Node *text, const Svg_Style *style,
                            Raster_Affine m)
{
    f32 scale = svg_affine_scale(m);
    if (!(scale > 1e-6f) || !isfinite(scale)) {
        return;
    }
    TempArena temp = temp_begin(r->scratch);
    enum {
        RUNS = 256
    };
    Svg_TextRun *runs = PUSH_ARRAY_NO_ZERO(temp.arena, Svg_TextRun, RUNS);
    u32 run_count = svg_text_runs(r, text, style, runs, RUNS);
    // A posição de cada glifo, pedaço a pedaço; um x absoluto começa um trecho novo, que o
    // text-anchor do primeiro pedaço dele alinha.
    u32 capacity = 0;
    for (u32 i = 0; i < run_count; i++) {
        capacity += (u32) runs[i].text.len;
    }
    Svg_TextGlyph *glyphs = PUSH_ARRAY_NO_ZERO(temp.arena, Svg_TextGlyph, MAX(capacity, 1u));
    u32 glyph_count = 0;
    f32 pen_x = 0.0f;
    f32 pen_y = 0.0f;
    u32 chunk_glyph = 0;
    f32 chunk_x = 0.0f;
    Svg_Anchor chunk_anchor = style->anchor;
    for (u32 i = 0; i <= run_count; i++) {
        bool ends = i == run_count || runs[i].has_x;
        if (ends && glyph_count > chunk_glyph) {
            f32 width = pen_x - chunk_x;
            f32 shift = chunk_anchor == SVG_ANCHOR_MIDDLE ? -0.5f * width
                        : chunk_anchor == SVG_ANCHOR_END  ? -width
                                                          : 0.0f;
            for (u32 g = chunk_glyph; g < glyph_count; g++) {
                glyphs[g].x += shift;
            }
        }
        if (i == run_count) {
            break;
        }
        const Svg_TextRun *run = &runs[i];
        if (run->has_x) {
            pen_x = run->x;
            chunk_glyph = glyph_count;
            chunk_x = pen_x + run->dx;
            chunk_anchor = run->style->anchor;
        } else if (i == 0) {
            chunk_x = pen_x + run->dx;
            chunk_anchor = run->style->anchor;
        }
        if (run->has_y) {
            pen_y = run->y;
        }
        pen_x += run->dx;
        pen_y += run->dy;
        f32 size = run->style->font_size;
        if (run->text.len == 0 || !(size > 0.0f)) {
            continue;
        }
        const Font_Face *face = svg_face(r->fonts, run->style);
        Font_VMetrics metrics = font_vmetrics(face, size);
        f32 baseline = 0.0f;
        switch (run->style->baseline) {
        case SVG_BASELINE_ALPHABETIC:
            break;
        case SVG_BASELINE_MIDDLE:
            baseline = (metrics.ascent - metrics.descent) * 0.5f;
            break;
        case SVG_BASELINE_HANGING:
            baseline = metrics.ascent;
            break;
        case SVG_BASELINE_BOTTOM:
            baseline = -metrics.descent;
            break;
        }
        Font_Run shaped = font_shape(temp.arena, face, size, run->text);
        for (u32 g = 0; g < shaped.count && glyph_count < capacity; g++) {
            glyphs[glyph_count++] = (Svg_TextGlyph) {
                face, shaped.glyphs[g].glyph, pen_x + shaped.glyphs[g].x, pen_y + baseline, i};
        }
        pen_x += shaped.width;
    }
    // O desenho, pedaço a pedaço (a pintura é a do pedaço): os contornos juntos num caminho; os
    // glifos coloridos pintados direto.
    {
        u32 g = 0;
        while (g < glyph_count) {
            u32 run_index = glyphs[g].run;
            const Svg_Style *s = runs[run_index].style;
            f32 size = s->font_size;
            Raster_Path path;
            raster_path_begin(&path, temp.arena, SVG_TOLERANCE / scale);
            u32 end = g;
            while (end < glyph_count && glyphs[end].run == run_index) {
                const Svg_TextGlyph *tg = &glyphs[end];
                if (s->visible) {
                    if (font_glyph_is_color(tg->face, tg->glyph)) {
                        Raster_Affine at = raster_affine_multiply(m, svg_translate(tg->x, tg->y));
                        (void) font_glyph_paint(tg->face, tg->glyph, size, r->canvas, at, s->color);
                    } else {
                        (void) font_glyph_outline(tg->face, tg->glyph, size, &path,
                                                  svg_translate(tg->x, tg->y));
                    }
                }
                end++;
            }
            if (path.point_count > 0) {
                Rect bbox = raster_path_bounds(&path);
                Raster_Stop *stops = PUSH_ARRAY_NO_ZERO(temp.arena, Raster_Stop, 2 * SVG_MAX_STOPS);
                Raster_Path outline;
                raster_path_begin(&outline, temp.arena, SVG_TOLERANCE / scale);
                Raster_Paint stroke_paint;
                bool stroked = svg_paint(r, &s->stroke, s, s->stroke_opacity, bbox, m,
                                         &stroke_paint, stops + SVG_MAX_STOPS) &&
                               svg_stroke_outline(r, &path, s, &outline);
                Raster_Paint fill_paint;
                if (svg_paint(r, &s->fill, s, s->fill_opacity, bbox, m, &fill_paint, stops)) {
                    raster_path_transform(&path, m);
                    svg_fill(r, &path, RASTER_NONZERO, &fill_paint);
                }
                if (stroked) {
                    raster_path_transform(&outline, m);
                    svg_fill(r, &outline, RASTER_NONZERO, &stroke_paint);
                }
            }
            g = end;
        }
    }
    temp_end(temp);
}

// ---- Estrutura ---------------------------------------------------------------------------------

static void svg_render_children(Svg_Render *r, const Svg_Node *node, const Svg_Style *style,
                                Raster_Affine m)
{
    for (const Svg_Node *child = node->first; child != nullptr; child = child->next) {
        svg_render_node(r, child, style, m);
    }
}

static void svg_render_use(Svg_Render *r, const Svg_Node *node, const Svg_Style *style,
                           Raster_Affine m)
{
    Str8 href = str8_trim(svg_attr(node, S8("href")));
    const Svg_Node *target =
        str8_starts_with(href, S8("#")) ? svg_by_id(r->ctx.doc, str8_skip(href, 1)) : nullptr;
    if (target == nullptr || !svg_render_enter(r, target)) {
        return;
    }
    // O alvo não pode ser um ancestral do <use> (ele se repetiria dentro de si).
    bool ancestor = false;
    for (const Svg_Node *up = node; up != nullptr && !ancestor; up = up->parent) {
        ancestor = up == target;
    }
    if (!ancestor) {
        f32 fs = style->font_size;
        Raster_Affine at = raster_affine_multiply(
            m, svg_translate(svg_attr_px(r, node, S8("x"), fs, SVG_AXIS_X, 0.0f),
                             svg_attr_px(r, node, S8("y"), fs, SVG_AXIS_Y, 0.0f)));
        if (target->tag == SVG_TAG_SYMBOL) {
            f32 w = svg_attr_px(r, node, S8("width"), fs, SVG_AXIS_X, r->viewport.x);
            f32 h = svg_attr_px(r, node, S8("height"), fs, SVG_AXIS_Y, r->viewport.y);
            Rect box;
            V2 saved = r->viewport;
            if (svg_viewbox(svg_attr(target, S8("viewBox")), &box)) {
                at = raster_affine_multiply(
                    at,
                    svg_fit(box, svg_attr(target, S8("preserveAspectRatio")), 0.0f, 0.0f, w, h));
                r->viewport = (V2) {rect_width(box), rect_height(box)};
            } else {
                r->viewport = (V2) {w, h};
            }
            Svg_Style symbol;
            svg_style_compute(&r->ctx, r->scratch, target, style, &symbol);
            if (!symbol.display_none) {
                svg_render_children(r, target, &symbol, at);
            }
            r->viewport = saved;
        } else {
            svg_render_node(r, target, style, at);
        }
    }
    svg_render_leave(r);
}

// Um <svg> de dentro: o viewport dele (x, y, largura e altura) e o viewBox.
static void svg_render_nested(Svg_Render *r, const Svg_Node *node, const Svg_Style *style,
                              Raster_Affine m)
{
    f32 fs = style->font_size;
    f32 x = svg_attr_px(r, node, S8("x"), fs, SVG_AXIS_X, 0.0f);
    f32 y = svg_attr_px(r, node, S8("y"), fs, SVG_AXIS_Y, 0.0f);
    f32 w = svg_attr_px(r, node, S8("width"), fs, SVG_AXIS_X, r->viewport.x);
    f32 h = svg_attr_px(r, node, S8("height"), fs, SVG_AXIS_Y, r->viewport.y);
    if (!(w > 0.0f) || !(h > 0.0f)) {
        return;
    }
    V2 saved = r->viewport;
    Rect box;
    if (svg_viewbox(svg_attr(node, S8("viewBox")), &box)) {
        m = raster_affine_multiply(
            m, svg_fit(box, svg_attr(node, S8("preserveAspectRatio")), x, y, w, h));
        r->viewport = (V2) {rect_width(box), rect_height(box)};
    } else {
        m = raster_affine_multiply(m, svg_translate(x, y));
        r->viewport = (V2) {w, h};
    }
    svg_render_children(r, node, style, m);
    r->viewport = saved;
}

static void svg_render_node(Svg_Render *r, const Svg_Node *node, const Svg_Style *parent,
                            Raster_Affine ctm)
{
    if (node->is_text || r->depth >= SVG_MAX_RENDER_DEPTH || svg_render_spent(r)) {
        return;
    }
    switch (node->tag) {
    case SVG_TAG_SVG:
    case SVG_TAG_G:
    case SVG_TAG_A:
    case SVG_TAG_SWITCH:
    case SVG_TAG_USE:
    case SVG_TAG_PATH:
    case SVG_TAG_RECT:
    case SVG_TAG_CIRCLE:
    case SVG_TAG_ELLIPSE:
    case SVG_TAG_LINE:
    case SVG_TAG_POLYLINE:
    case SVG_TAG_POLYGON:
    case SVG_TAG_TEXT:
        break;
    default:
        return; // defs, título, estilo, degradês, marcadores, símbolos e o desconhecido
    }
    r->depth++;
    TempArena temp = temp_begin(r->scratch);
    Svg_Style style;
    svg_style_compute(&r->ctx, r->scratch, node, parent, &style);
    if (style.display_none || !(style.opacity > 0.0f)) {
        temp_end(temp);
        r->depth--;
        return;
    }
    Raster_Affine m = raster_affine_multiply(ctm, svg_transform(svg_attr(node, S8("transform"))));
    bool group = node->tag == SVG_TAG_SVG || node->tag == SVG_TAG_G || node->tag == SVG_TAG_A ||
                 node->tag == SVG_TAG_SWITCH || node->tag == SVG_TAG_USE;
    f32 saved_alpha = r->alpha;
    Bitmap saved_canvas = r->canvas;
    bool layered = false;
    if (style.opacity < 1.0f) {
        bool inks = group || svg_has_markers(node, &style) ||
                    (style.fill.kind != SVG_PAINT_NONE && style.stroke.kind != SVG_PAINT_NONE);
        if (inks && r->layers < SVG_MAX_LAYERS) {
            layered = true;
            r->canvas.pixels =
                PUSH_ARRAY(temp.arena, u32, (u64) r->canvas.width * (u64) r->canvas.height);
            r->canvas.stride = r->canvas.width;
            r->alpha = 1.0f;
            r->layers++;
        } else {
            r->alpha *= style.opacity;
        }
    }
    switch (node->tag) {
    case SVG_TAG_SVG:
        if (node == r->ctx.doc->root) {
            svg_render_children(r, node, &style, m);
        } else {
            svg_render_nested(r, node, &style, m);
        }
        break;
    case SVG_TAG_G:
    case SVG_TAG_A:
        svg_render_children(r, node, &style, m);
        break;
    case SVG_TAG_SWITCH:
        for (const Svg_Node *child = node->first; child != nullptr; child = child->next) {
            if (!child->is_text && child->tag != SVG_TAG_OTHER) {
                svg_render_node(r, child, &style, m);
                break;
            }
        }
        break;
    case SVG_TAG_USE:
        svg_render_use(r, node, &style, m);
        break;
    case SVG_TAG_TEXT:
        svg_render_text(r, node, &style, m);
        break;
    default:
        svg_render_shape(r, node, &style, m);
        break;
    }
    if (layered) {
        raster_composite(saved_canvas, r->canvas, RASTER_COMPOSITE_SRC_OVER,
                         style.opacity * saved_alpha);
        r->canvas = saved_canvas;
        r->layers--;
    }
    r->alpha = saved_alpha;
    temp_end(temp);
    r->depth--;
}

// ---- A API -------------------------------------------------------------------------------------

Svg_ParseResult svg_parse(Arena *arena, Str8 text)
{
    ASSERT(arena != nullptr);
    // A cópia em UTF-8 válido (o inválido vira U+FFFD): os nomes e os textos citados nas
    // mensagens e desenhados vêm dela.
    Str8 valid = str8_utf8_repair(arena, text);
    Svg_Xml x = {.arena = arena, .text = valid.data == text.data ? str8_copy(arena, text) : valid};
    Svg_Document *doc = PUSH_STRUCT(arena, Svg_Document);
    if (!svg_xml_parse(&x, doc)) {
        return (Svg_ParseResult) {nullptr, x.error};
    }
    doc->node_count = x.node_count;
    svg_xml_index(&x, doc);
    svg_css_collect(arena, doc);
    return (Svg_ParseResult) {doc, {nullptr, 0}};
}

V2 svg_size(const Svg_Document *doc, f32 available)
{
    ASSERT(doc != nullptr);
    const Svg_Node *root = doc->root;
    Rect box;
    bool has_box = svg_viewbox(svg_attr(root, S8("viewBox")), &box);
    f32 ratio = has_box ? rect_height(box) / rect_width(box) : 0.5f;
    Svg_Length lw, lh;
    bool has_w = svg_length(svg_attr(root, S8("width")), &lw);
    bool has_h = svg_length(svg_attr(root, S8("height")), &lh) && lh.unit != SVG_UNIT_PERCENT;
    f32 w = has_w ? svg_length_px(lw, 16.0f, available) : 0.0f;
    f32 h = has_h ? svg_length_px(lh, 16.0f, 0.0f) : 0.0f;
    has_w = has_w && w > 0.0f && isfinite(w);
    has_h = has_h && h > 0.0f && isfinite(h);
    V2 size;
    if (has_w && has_h) {
        size = (V2) {w, h};
    } else if (has_w) {
        size = (V2) {w, has_box ? w * ratio : 150.0f};
    } else if (has_h) {
        size = (V2) {has_box ? h / ratio : 300.0f, h};
    } else if (has_box) {
        size = (V2) {rect_width(box), rect_height(box)};
    } else {
        size = (V2) {300.0f, 150.0f};
    }
    size.x = f32_clamp(size.x, 1.0f, 100000.0f);
    size.y = f32_clamp(size.y, 1.0f, 100000.0f);
    return size;
}

Str8 svg_title(const Svg_Document *doc)
{
    ASSERT(doc != nullptr);
    for (const Svg_Node *child = doc->root->first; child != nullptr; child = child->next) {
        if (child->tag == SVG_TAG_TITLE && child->first != nullptr && child->first->is_text) {
            return str8_trim(child->first->text);
        }
    }
    return (Str8) {nullptr, 0};
}

Bitmap svg_render(Arena *arena, const Svg_Document *doc, f32 available, i32 width, i32 height,
                  const Svg_Fonts *fonts, const Svg_Theme *theme)
{
    ASSERT(arena != nullptr && doc != nullptr && fonts != nullptr && theme != nullptr);
    ASSERT(width >= 1 && height >= 1 && width <= SVG_MAX_SIDE && height <= SVG_MAX_SIDE);
    ASSERT((i64) width * height <= SVG_MAX_PIXELS);
    Bitmap canvas = {PUSH_ARRAY(arena, u32, (u64) width * (u64) height), width, height, width, 0};
    TempArena scratch = scratch_begin(&arena, 1);
    Svg_Render r = {
        .ctx = {doc, theme},
        .fonts = fonts,
        .scratch = scratch.arena,
        .canvas = canvas,
        .alpha = 1.0f,
    };
    const Svg_Node *root = doc->root;
    Rect box;
    Raster_Affine m;
    if (svg_viewbox(svg_attr(root, S8("viewBox")), &box)) {
        m = svg_fit(box, svg_attr(root, S8("preserveAspectRatio")), 0.0f, 0.0f, (f32) width,
                    (f32) height);
        r.viewport = (V2) {rect_width(box), rect_height(box)};
    } else {
        V2 natural = svg_size(doc, available);
        m = (Raster_Affine) {(f32) width / natural.x,  0.0f, 0.0f,
                             (f32) height / natural.y, 0.0f, 0.0f};
        r.viewport = natural;
    }
    Svg_Style initial = svg_style_initial(theme);
    svg_render_node(&r, root, &initial, m);
    scratch_end(scratch);
    raster_image_unpremultiply(canvas);
    return canvas;
}
