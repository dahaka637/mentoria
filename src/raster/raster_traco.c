// raster_traco.c — o traço (raster.h, "Traço"), incluído por raster.c.
//
// Cada contorno (ou cada pedaço dele que o tracejado deixa) vira o contorno do traço: aberto, o
// lado +normal para a frente, a ponta, o mesmo lado do caminho invertido (o outro lado, de volta) e
// a ponta do começo, num contorno só; fechado, os dois lados em voltas opostas (o anel). As junções
// do lado de fora seguem o estilo; as de dentro passam pelo ponto do caminho (o pivô, como no
// Skia), o que fecha qualquer dobra sem furo pela regra não-zero. Toda região de traço sai com o
// mesmo sentido (área com sinal negativo nas contas de y para cima): dois traços do mesmo caminho
// que se cruzam somam voltas, nunca se anulam. Os arcos (as junções e as pontas redondas) saem de
// bissecções sucessivas do ângulo, só com sqrtf.

// Bissecções de um arco, no máximo (1024 retas): só um raio absurdo chega lá.
#define RASTER_ARC_MAX_DEPTH 10u

// Comprimento abaixo do qual dois pontos seguidos são o mesmo (px).
#define RASTER_STROKE_EPSILON 1e-6f

// Pedaços de tracejado por contorno, no máximo: um padrão minúsculo num caminho enorme vira traço
// contínuo em vez de milhões de pedaços.
#define RASTER_DASH_MAX_PIECES 100000.0f

typedef struct Raster_Stroker {
    Raster_Path *out;
    f32 half; // meia largura
    Raster_Join join;
    Raster_Cap cap;
    f32 miter_limit;
    bool started; // o contorno de saída já tem o primeiro ponto
} Raster_Stroker;

static V2 raster_normal(V2 d) { return (V2) {-d.y, d.x}; }

static f32 raster_length(V2 v) { return sqrtf(v.x * v.x + v.y * v.y); }

static void raster_stroke_point(Raster_Stroker *s, V2 p)
{
    if (s->started) {
        raster_line_to(s->out, p);
    } else {
        raster_move_to(s->out, p);
        s->started = true;
    }
}

static void raster_stroke_finish(Raster_Stroker *s)
{
    if (s->started) {
        raster_close(s->out);
        s->started = false;
    }
}

static void raster_stroke_arc_split(Raster_Stroker *s, V2 c, V2 u0, V2 u1, u32 depth)
{
    if (depth == 0) {
        raster_stroke_point(s, v2_add(c, v2_scale(u1, s->half)));
        return;
    }
    V2 m = v2_add(u0, u1);
    m = v2_scale(m, 1.0f / raster_length(m)); // arcos de até 90°: |u0 + u1| ≥ √2
    raster_stroke_arc_split(s, c, u0, m, depth - 1);
    raster_stroke_arc_split(s, c, m, u1, depth - 1);
}

// O arco de centro c e raio half de u0 a u1 (unitários, até 90° entre eles): os pontos depois do
// de u0, até o de u1. Bisseca até a flecha de cada corda, half·(1 − cos(β/2)), ficar na
// tolerância.
static void raster_stroke_arc(Raster_Stroker *s, V2 c, V2 u0, V2 u1)
{
    f32 cosine = f32_clamp(u0.x * u1.x + u0.y * u1.y, -1.0f, 1.0f);
    u32 depth = 0;
    while (depth < RASTER_ARC_MAX_DEPTH) {
        f32 half_cosine = sqrtf((1.0f + cosine) * 0.5f);
        if (s->half * (1.0f - half_cosine) <= s->out->tolerance) {
            break;
        }
        cosine = half_cosine;
        depth++;
    }
    raster_stroke_arc_split(s, c, u0, u1, depth);
}

// A junção em v do lado +normal de quem chega na direção a e sai na direção b (unitárias): os
// pontos do fim do lado do segmento que chega ao começo do lado do que sai.
static void raster_stroke_join(Raster_Stroker *s, V2 v, V2 a, V2 b)
{
    V2 na = raster_normal(a);
    V2 nb = raster_normal(b);
    V2 pa = v2_add(v, v2_scale(na, s->half));
    V2 pb = v2_add(v, v2_scale(nb, s->half));
    f32 cross = a.x * b.y - a.y * b.x;
    f32 dot = a.x * b.x + a.y * b.y;
    if (fabsf(cross) <= 1e-7f && dot > 0.0f) {
        raster_stroke_point(s, pb); // reto: os dois lados se encontram
        return;
    }
    if (cross > 0.0f) {
        // O lado +normal é o de dentro da dobra: pelo pivô.
        raster_stroke_point(s, pa);
        raster_stroke_point(s, v);
        raster_stroke_point(s, pb);
        return;
    }
    raster_stroke_point(s, pa);
    switch (s->join) {
    case RASTER_JOIN_MITER: {
        // A ponta fica a half / cos(θ/2) de v (θ, o ângulo da dobra); vale enquanto essa razão
        // sobre a largura, 1 / cos(θ/2), não passa do limite: cos²(θ/2)·limite² ≥ 1.
        f32 cos_half_sq = (1.0f + dot) * 0.5f;
        if (cos_half_sq * s->miter_limit * s->miter_limit >= 1.0f && 1.0f + dot > 1e-6f) {
            V2 tip = v2_add(v, v2_scale(v2_add(na, nb), s->half / (1.0f + dot)));
            raster_stroke_point(s, tip);
        }
        break;
    }
    case RASTER_JOIN_ROUND: {
        // Em duas metades pela bissetriz (na volta inteira, a direção de quem chega).
        V2 mid = v2_add(na, nb);
        f32 length = raster_length(mid);
        mid = length > 1e-3f ? v2_scale(mid, 1.0f / length) : a;
        raster_stroke_arc(s, v, na, mid);
        raster_stroke_arc(s, v, mid, nb);
        break;
    }
    case RASTER_JOIN_BEVEL:
        break;
    }
    raster_stroke_point(s, pb);
}

// A ponta em e de quem chega na direção d: os pontos depois do lado +normal, até o −normal.
static void raster_stroke_cap(Raster_Stroker *s, V2 e, V2 d)
{
    V2 n = raster_normal(d);
    V2 side = v2_scale(n, s->half);
    switch (s->cap) {
    case RASTER_CAP_BUTT:
        break;
    case RASTER_CAP_SQUARE: {
        V2 ahead = v2_scale(d, s->half);
        raster_stroke_point(s, v2_add(v2_add(e, side), ahead));
        raster_stroke_point(s, v2_add(v2_sub(e, side), ahead));
        break;
    }
    case RASTER_CAP_ROUND:
        raster_stroke_arc(s, e, n, d);
        raster_stroke_arc(s, e, d, v2_scale(n, -1.0f));
        return; // o arco termina no lado −normal
    }
    raster_stroke_point(s, v2_sub(e, side));
}

// Um ponto (o contorno de comprimento zero): o disco ou o quadrado (alinhado ao eixo x) das pontas.
static void raster_stroke_dot(Raster_Stroker *s, V2 c)
{
    if (s->cap == RASTER_CAP_BUTT) {
        return;
    }
    f32 h = s->half;
    if (s->cap == RASTER_CAP_SQUARE) {
        raster_stroke_point(s, (V2) {c.x - h, c.y - h});
        raster_stroke_point(s, (V2) {c.x - h, c.y + h});
        raster_stroke_point(s, (V2) {c.x + h, c.y + h});
        raster_stroke_point(s, (V2) {c.x + h, c.y - h});
    } else {
        // No sentido das outras regiões de traço.
        static const V2 axes[] = {{1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}};
        raster_stroke_point(s, (V2) {c.x + h, c.y});
        for (u32 i = 0; i < 4; i++) {
            raster_stroke_arc(s, c, axes[i], axes[(i + 1) % 4]);
        }
    }
    raster_stroke_finish(s);
}

// A direção unitária do segmento i da poligonal p (n pontos; fechada: o último volta ao primeiro),
// percorrida para a frente ou de trás para a frente.
static V2 raster_stroke_direction(const V2 *p, u32 n, u32 i, bool reversed)
{
    V2 from = reversed ? p[n - 1 - i] : p[i];
    V2 to = reversed ? p[(2 * n - 2 - i) % n] : p[(i + 1) % n];
    V2 d = v2_sub(to, from);
    return v2_scale(d, 1.0f / raster_length(d));
}

static V2 raster_stroke_vertex(const V2 *p, u32 n, u32 i, bool reversed)
{
    return reversed ? p[n - 1 - i] : p[i];
}

// O lado +normal da poligonal aberta (n ≥ 2), do primeiro ao último ponto (ou ao contrário): as
// junções do meio e o fim do último segmento.
static void raster_stroke_open_side(Raster_Stroker *s, const V2 *p, u32 n, bool reversed)
{
    V2 previous = raster_stroke_direction(p, n, 0, reversed);
    for (u32 i = 1; i + 1 < n; i++) {
        V2 next = raster_stroke_direction(p, n, i, reversed);
        raster_stroke_join(s, raster_stroke_vertex(p, n, i, reversed), previous, next);
        previous = next;
    }
    V2 last = raster_stroke_vertex(p, n, n - 1, reversed);
    raster_stroke_point(s, v2_add(last, v2_scale(raster_normal(previous), s->half)));
    raster_stroke_cap(s, last, previous);
}

// O traço da poligonal p de n pontos, sem pontos seguidos repetidos (n ≥ 1; n = 1 é o ponto).
static void raster_stroke_polyline(Raster_Stroker *s, const V2 *p, u32 n, bool closed)
{
    if (n == 1) {
        raster_stroke_dot(s, p[0]);
        return;
    }
    if (!closed) {
        V2 first = raster_stroke_direction(p, n, 0, false);
        raster_stroke_point(s, v2_add(p[0], v2_scale(raster_normal(first), s->half)));
        raster_stroke_open_side(s, p, n, false);
        raster_stroke_open_side(s, p, n, true);
        raster_stroke_finish(s);
        return;
    }
    // Fechada: cada lado é uma volta, com a junção também no primeiro ponto.
    for (u32 side = 0; side < 2; side++) {
        bool reversed = side == 1;
        V2 previous = raster_stroke_direction(p, n, n - 1, reversed);
        for (u32 i = 0; i < n; i++) {
            V2 next = raster_stroke_direction(p, n, i, reversed);
            raster_stroke_join(s, raster_stroke_vertex(p, n, i, reversed), previous, next);
            previous = next;
        }
        raster_stroke_finish(s);
    }
}

// Copia os pontos finitos de p[first, end) sem os seguidos repetidos; fechada, sem o último igual
// ao primeiro. Devolve quantos ficaram.
static u32 raster_stroke_clean(const V2 *points, u32 first, u32 end, bool closed, V2 *out)
{
    u32 n = 0;
    for (u32 i = first; i < end; i++) {
        V2 p = points[i];
        if (!raster_point_is_finite(p)) {
            continue;
        }
        if (n > 0 && raster_length(v2_sub(p, out[n - 1])) <= RASTER_STROKE_EPSILON) {
            continue;
        }
        out[n++] = p;
    }
    if (closed && n > 1 && raster_length(v2_sub(out[n - 1], out[0])) <= RASTER_STROKE_EPSILON) {
        n--;
    }
    return n;
}

// O padrão do tracejado normalizado: os comprimentos (pares traço, vão), o total e se vale.
typedef struct Raster_Dash {
    f32 lengths[64];
    u32 count;
    f32 total;
} Raster_Dash;

static bool raster_dash_prepare(const Raster_Stroke *style, Raster_Dash *dash)
{
    if (style->dashes == nullptr || style->dash_count == 0) {
        return false;
    }
    u32 count = style->dash_count % 2 == 1 ? style->dash_count * 2 : style->dash_count;
    if (count > ARRAY_COUNT(dash->lengths)) {
        return false; // padrão absurdo: contínuo
    }
    dash->count = count;
    dash->total = 0.0f;
    for (u32 i = 0; i < count; i++) {
        f32 length = style->dashes[i % style->dash_count];
        if (!(length >= 0.0f) || !isfinite(length)) {
            return false;
        }
        dash->lengths[i] = length;
        dash->total += length;
    }
    return dash->total > 0.0f && isfinite(dash->total);
}

// O tracejado da poligonal p (n ≥ 2 pontos limpos; fechada, com o segmento de volta): cada trecho
// de traço vira uma poligonal aberta, traçada com as pontas (um trecho de comprimento zero, o
// ponto).
static void raster_stroke_dashed(Raster_Stroker *s, const Raster_Dash *dash, f32 offset,
                                 const V2 *p, u32 n, bool closed, V2 *piece)
{
    u32 segments = closed ? n : n - 1;
    f32 length = 0.0f;
    for (u32 i = 0; i < segments; i++) {
        length += raster_length(v2_sub(p[(i + 1) % n], p[i]));
    }
    if (length / dash->total > RASTER_DASH_MAX_PIECES) {
        raster_stroke_polyline(s, p, n, closed);
        return;
    }
    // Onde o padrão está no começo: o deslocamento dentro de uma volta dele. O resto da divisão
    // sem o fmodf (o símbolo dele pede a glibc 2.38, e a mínima é a 2.34); um deslocamento
    // enorme perde a precisão e cai fora da volta: aí o padrão começa do início.
    f32 phase = offset - floorf(offset / dash->total) * dash->total;
    if (!(phase >= 0.0f && phase < dash->total)) {
        phase = 0.0f;
    }
    u32 k = 0;
    while (phase >= dash->lengths[k] && phase > 0.0f) {
        phase -= dash->lengths[k];
        k = (k + 1) % dash->count;
    }
    f32 left = dash->lengths[k] - phase; // o que falta do trecho k
    bool on = k % 2 == 0;
    u32 count = 0;
    if (on) {
        piece[count++] = p[0];
    }
    for (u32 i = 0; i < segments; i++) {
        V2 a = p[i];
        V2 b = p[(i + 1) % n];
        f32 segment = raster_length(v2_sub(b, a));
        f32 done = 0.0f;
        while (segment - done > left) {
            done += left;
            V2 at = v2_add(a, v2_scale(v2_sub(b, a), done / segment));
            if (on) {
                piece[count++] = at;
                raster_stroke_polyline(s, piece, raster_stroke_clean(piece, 0, count, false, piece),
                                       false);
                count = 0;
            } else {
                piece[count++] = at;
            }
            k = (k + 1) % dash->count;
            on = !on;
            left = dash->lengths[k];
        }
        left -= segment - done;
        if (on) {
            piece[count++] = b;
        }
    }
    if (on && count > 0) {
        raster_stroke_polyline(s, piece, raster_stroke_clean(piece, 0, count, false, piece), false);
    }
}

void raster_stroke(const Raster_Path *path, Raster_Path *out, const Raster_Stroke *style)
{
    ASSERT(path != nullptr && out != nullptr && style != nullptr);
    if (!(style->width > 0.0f) || !isfinite(style->width)) {
        return;
    }
    Raster_Stroker s = {
        .out = out,
        .half = style->width * 0.5f,
        .join = style->join,
        .cap = style->cap,
        .miter_limit = style->miter_limit >= 1.0f ? style->miter_limit : 1.0f,
    };
    Raster_Dash dash;
    bool dashed = raster_dash_prepare(style, &dash);

    Arena *conflicts[] = {path->arena, out->arena};
    TempArena scratch = scratch_begin(conflicts, 2);
    u32 contours = raster_contour_total(path);
    for (u32 c = 0; c < contours; c++) {
        u32 first, end;
        bool closed;
        raster_contour_range(path, c, &first, &end, &closed);
        if (end - first < 2 && !closed) {
            continue; // só o ponto do move_to: nada
        }
        TempArena temp = temp_begin(scratch.arena);
        // Um pedaço de tracejado tem no máximo os pontos do contorno, o de volta e dois cortes.
        V2 *clean = PUSH_ARRAY_NO_ZERO(temp.arena, V2, end - first + 3);
        u32 n = raster_stroke_clean(path->points, first, end, closed, clean);
        if (n >= 2 && dashed) {
            V2 *piece = PUSH_ARRAY_NO_ZERO(temp.arena, V2, n + 3);
            raster_stroke_dashed(&s, &dash, style->dash_offset, clean, n, closed, piece);
        } else if (n >= 1) {
            raster_stroke_polyline(&s, clean, n, closed);
        }
        temp_end(temp);
    }
    scratch_end(scratch);
}
