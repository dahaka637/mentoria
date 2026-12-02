// evolucao_graficos.c — Evolução: os desenhos vetoriais, compostos uma vez e pintados do cache
// (app_canvas): o radar (as matérias nos eixos, de 0 a 100%) e o gráfico de linhas por semana ou
// por simulado (várias séries, a área embaixo, o eixo da direita, os valores em pílulas, a entrada
// animada, as séries que a legenda liga e desliga e a dica do ponteiro). Nada aqui inventa
// amostra: o ponto sem amostra interrompe a linha.

// ---- Peças de desenho --------------------------------------------------------------------------

// Uma forma de `count` pontos numa máscara: o traço de `width` px (0 = preenchida), na cor `color`.
static void evo_shape(App_DocBuild *b, App_DocOps *ops, const V2 *points, u32 count, f32 width,
                      bool closed, Color color)
{
    if (count == 0 || (width <= 0.0f && count < 3)) {
        return;
    }
    TempArena scratch = scratch_begin(&b->arena, 1);
    Raster_Path path = {0};
    raster_path_begin(&path, scratch.arena, 0.0f);
    Rect bounds = app_chart_bounds(points, count, width + 2.0f);
    V2 origin = v2(bounds.x0, bounds.y0);
    if (width > 0.0f) {
        app_chart_stroke(&path, origin, points, count, width, closed);
    } else {
        app_chart_polygon(&path, origin, points, count);
    }
    app_chart_mask(b, ops, &path, bounds, color);
    scratch_end(scratch);
}

static void evo_disc(App_DocBuild *b, App_DocOps *ops, V2 center, f32 radius, Color color)
{
    V2 points[24];
    for (u32 i = 0; i < 24; i++) {
        points[i] = app_chart_polar(center, radius, (f32) i / 24.0f);
    }
    evo_shape(b, ops, points, 24, 0.0f, true, color);
}

// A largura em px de `text` na face e no tamanho (dp) dados.
static f32 evo_measure_px(const App_DocBuild *b, const Font_Face *face, f32 size, Str8 text)
{
    UI_TextStyle style = app_text_style(face, size, 0);
    return app_measure(&style, text) * b->scale;
}

// O ponto de uma série: o anel na cor dela e o miolo no fundo do cartão, com a opacidade `alpha`.
static void evo_point(App_DocBuild *b, App_DocOps *ops, V2 at, Color color, Color surface,
                      f32 alpha)
{
    evo_disc(b, ops, at, app_doc_px(b, 4.5f), app_alpha(color, alpha));
    evo_disc(b, ops, at, app_doc_px(b, 2.25f), app_alpha(surface, alpha));
}

// Uma pílula com `text` centrada em (cx, cy): a borda na cor, o fundo do cartão tingido dela, com
// a opacidade `alpha`.
static void evo_pill(App_DocBuild *b, App_DocOps *ops, Str8 text, f32 cx, f32 cy, Color color,
                     Color surface, f32 alpha)
{
    const Font_Face *face = b->app->fonts.semibold;
    f32 size = 12.0f;
    f32 tw = evo_measure_px(b, face, size, text);
    f32 w = tw + app_doc_px(b, 14.0f);
    f32 h = app_doc_px(b, 22.0f);
    Rect outer = {app_doc_round(cx - w * 0.5f), app_doc_round(cy - h * 0.5f),
                  app_doc_round(cx + w * 0.5f), app_doc_round(cy + h * 0.5f)};
    f32 edge = app_doc_crisp(b, 1.5f);
    app_doc_box(b, ops, outer, app_alpha(color, alpha), app_doc_px(b, 7.0f));
    app_doc_box(b, ops, (Rect) {outer.x0 + edge, outer.y0 + edge, outer.x1 - edge, outer.y1 - edge},
                app_alpha(color_mix(surface, color, 0.14f), alpha), app_doc_px(b, 7.0f) - edge);
    app_doc_label(b, ops, text, face, size, app_alpha(color, alpha), cx, cy + app_doc_px(b, 4.2f),
                  MD_ALIGN_CENTER, 0);
}

// `text` cortado com "…" para caber em `max_px` (px, medida na fonte), pelas letras inteiras.
static Str8 evo_fit(const App_DocBuild *b, const Font_Face *face, f32 size, Str8 text, f32 max_px)
{
    if (evo_measure_px(b, face, size, text) <= max_px) {
        return text;
    }
    Str8 dots = S8("…");
    f32 room = max_px - evo_measure_px(b, face, size, dots);
    u64 keep = 0;
    for (u64 at = 0; at < text.len;) {
        UTF8Decode d = utf8_decode(text.data + at, text.len - at);
        if (evo_measure_px(b, face, size, str8_prefix(text, at + d.size)) > room) {
            break;
        }
        at += d.size;
        keep = at;
    }
    return str8_fmt(b->arena, "%.*s…", (int) keep, (const char *) text.data);
}

// Um nome de eixo em até duas linhas na largura `max_px` (px, medida na fonte): a primeira com o
// que cabe até um espaço, a segunda com o resto (a quebra era pelo meio dos bytes, sem medir).
static u32 evo_split(const App_DocBuild *b, const Font_Face *face, f32 size, Str8 name, f32 max_px,
                     Str8 lines[2])
{
    lines[0] = name;
    lines[1] = (Str8) {0};
    if (evo_measure_px(b, face, size, name) <= max_px) {
        return 1;
    }
    u64 cut = name.len;
    for (u64 i = 0; i < name.len; i++) {
        if (name.data[i] == ' ' &&
            (cut == name.len || evo_measure_px(b, face, size, str8_prefix(name, i)) <= max_px)) {
            cut = i;
        }
    }
    if (cut == name.len) {
        return 1;
    }
    lines[0] = str8_prefix(name, cut);
    lines[1] = evo_fit(b, face, size, str8_skip(name, cut + 1), max_px);
    return 2;
}

// ---- Radar -------------------------------------------------------------------------------------

#define EVO_RADAR_MAX 16u

typedef struct Evo_Radar {
    u32 count; // eixos (3 ou mais; com menos, os nomes e os valores em linhas)
    Str8 names[EVO_RADAR_MAX];
    f64 values[EVO_RADAR_MAX]; // 0 a 100
    u64 missing;               // bit por eixo sem amostra: "—" e o ponto no centro
    Color color;
} Evo_Radar;

static u64 evo_radar_hash(const Evo_Radar *r)
{
    u64 hash = hash_u64(r->count ^ r->missing ^ (u64) r->color << 32u);
    for (u32 i = 0; i < r->count; i++) {
        hash = hash_str8(r->names[i], hash);
        hash = hash_bytes(&r->values[i], sizeof(f64), hash);
    }
    return hash;
}

// O radar: quatro anéis (25 a 100%) e os raios, o polígono dos valores (preenchido de leve, a
// borda e os pontos na cor) e, fora de cada ponta, o nome e o valor.
static void evo_radar_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const Evo_Radar *r = data;
    const App_Theme *t = b->theme;
    const App_Fonts *fonts = &b->app->fonts;
    u32 n = MIN(r->count, EVO_RADAR_MAX);
    if (n < 3) {
        // Uma ou duas matérias não fazem radar: os nomes e os valores em linhas, no meio do cartão
        // (a frase dizia que faltavam matérias e escondia os resultados).
        f32 row = app_doc_px(b, 32.0f);
        f32 half = MIN(w * 0.5f - app_doc_px(b, 8.0f), app_doc_px(b, 180.0f));
        f32 top = h * 0.5f - row * (f32) n * 0.5f;
        for (u32 i = 0; i < n; i++) {
            f32 y = top + row * (f32) i + row * 0.5f + app_doc_px(b, 5.0f);
            bool missing = (r->missing & ((u64) 1 << i)) != 0;
            // O nome até a coluna do valor (64 dp), cortado com "…" se não couber.
            Str8 name =
                evo_fit(b, fonts->regular, 14.0f, r->names[i], 2.0f * half - app_doc_px(b, 64.0f));
            app_doc_label(b, ops, name, fonts->regular, 14.0f, t->text, w * 0.5f - half, y,
                          MD_ALIGN_LEFT, 0);
            app_doc_label(b, ops,
                          missing ? S8("—")
                                  : str8_fmt(b->arena, "%d%%", (i32) floor(r->values[i] + 0.5)),
                          fonts->semibold, 16.0f, missing ? t->text_muted : t->text,
                          w * 0.5f + half, y, MD_ALIGN_RIGHT, 0);
        }
        return;
    }
    V2 c = v2(w * 0.5f, h * 0.5f + app_doc_px(b, 4.0f));
    f32 radius = MIN(w * 0.5f - app_doc_px(b, 140.0f), h * 0.5f - app_doc_px(b, 78.0f));
    radius = MAX(radius, app_doc_px(b, 50.0f));
    V2 ring[EVO_RADAR_MAX];
    TempArena scratch = scratch_begin(&b->arena, 1);
    Raster_Path grid = {0};
    raster_path_begin(&grid, scratch.arena, 0.0f);
    for (u32 i = 0; i < n; i++) {
        ring[i] = app_chart_polar(c, radius, (f32) i / (f32) n);
    }
    Rect bounds = app_chart_bounds(ring, n, app_doc_px(b, 4.0f));
    V2 origin = v2(bounds.x0, bounds.y0);
    f32 hair = app_doc_crisp(b, 1.0f);
    for (u32 k = 1; k <= 4; k++) {
        V2 level[EVO_RADAR_MAX];
        for (u32 i = 0; i < n; i++) {
            level[i] = app_chart_polar(c, radius * (f32) k / 4.0f, (f32) i / (f32) n);
        }
        app_chart_stroke(&grid, origin, level, n, hair, true);
    }
    for (u32 i = 0; i < n; i++) {
        V2 spoke[2] = {c, ring[i]};
        app_chart_stroke(&grid, origin, spoke, 2, hair, false);
    }
    app_chart_mask(b, ops, &grid, bounds, app_alpha(t->overlay, t->dark ? 0.16f : 0.18f));
    scratch_end(scratch);
    V2 points[EVO_RADAR_MAX];
    for (u32 i = 0; i < n; i++) {
        bool missing = (r->missing & ((u64) 1 << i)) != 0;
        f32 v = missing ? 0.0f : (f32) CLAMP(r->values[i], 0.0, 100.0) / 100.0f;
        points[i] = app_chart_polar(c, radius * v, (f32) i / (f32) n);
    }
    u64 all = n >= 64u ? ~(u64) 0 : ((u64) 1 << n) - 1u;
    if ((r->missing & all) == 0) {
        evo_shape(b, ops, points, n, 0.0f, true, app_alpha(r->color, t->dark ? 0.22f : 0.18f));
        evo_shape(b, ops, points, n, app_doc_px(b, 2.0f), true, r->color);
    } else {
        // O eixo sem amostra não é zero: sem o polígono fechado, só os lados entre dois eixos com
        // valor (o ponto ia ao centro e deformava o radar).
        for (u32 i = 0; i < n; i++) {
            u32 next = (i + 1u) % n;
            if (((r->missing >> i) & 1u) == 0 && ((r->missing >> next) & 1u) == 0) {
                V2 side[2] = {points[i], points[next]};
                evo_shape(b, ops, side, 2, app_doc_px(b, 2.0f), false, r->color);
            }
        }
    }
    for (u32 i = 0; i < n; i++) {
        if (((r->missing >> i) & 1u) == 0) {
            evo_disc(b, ops, points[i], app_doc_px(b, 4.0f), r->color);
        }
    }
    // Os nomes e os valores, fora das pontas: em cima e embaixo centrados, dos lados encostados.
    for (u32 i = 0; i < n; i++) {
        f32 turns = (f32) i / (f32) n;
        V2 dir = app_chart_polar(v2(0.0f, 0.0f), 1.0f, turns);
        V2 at = app_chart_polar(c, radius + app_doc_px(b, 16.0f), turns);
        Md_Align align = dir.x > 0.3f    ? MD_ALIGN_LEFT
                         : dir.x < -0.3f ? MD_ALIGN_RIGHT
                                         : MD_ALIGN_CENTER;
        Str8 lines[2];
        u32 count = evo_split(b, fonts->regular, 13.0f, r->names[i], app_doc_px(b, 124.0f), lines);
        f32 line = app_doc_px(b, 17.0f);
        f32 value_h = app_doc_px(b, 21.0f);
        f32 total = line * (f32) count + value_h;
        f32 top = dir.y < -0.5f ? at.y - total : dir.y > 0.5f ? at.y : at.y - total * 0.5f;
        for (u32 l = 0; l < count; l++) {
            app_doc_label(b, ops, lines[l], fonts->regular, 13.0f, t->text, at.x,
                          top + line * (f32) (l + 1u) - app_doc_px(b, 4.0f), align, 0);
        }
        bool missing = (r->missing & ((u64) 1 << i)) != 0;
        Str8 value =
            missing ? S8("—") : str8_fmt(b->arena, "%d%%", (i32) floor(r->values[i] + 0.5));
        // O valor em `text` (o sálvia fica no polígono).
        app_doc_label(b, ops, value, fonts->semibold, 16.0f, missing ? t->text_muted : t->text,
                      at.x, top + line * (f32) count + app_doc_px(b, 17.0f), align, 0);
    }
}

// ---- Linhas ------------------------------------------------------------------------------------

#define EVO_LINE_MAX 64u
// As séries de um gráfico de linhas: uma por matéria no acerto (eram quatro, e a quinta matéria
// sumia calada). shortcut: um edital com mais de 8 matérias mostra as 8 primeiras; dividir em
// gráficos menores no mesmo cartão se aparecer um.
#define EVO_SERIES_MAX 8u

typedef struct Evo_LineSeries {
    Str8 name;
    Color color;
    f64 values[EVO_LINE_MAX];
    Str8 texts[EVO_LINE_MAX]; // o valor escrito (pílulas e dica); vazio = o número formatado
    u64 missing;              // bit por ponto sem amostra: a linha se interrompe ali
    bool right;               // no eixo da direita
    bool area;                // a área embaixo da linha, de leve
    u32 goal; // a meta da série (a de acerto da matéria, em %); 0 = nenhuma: a dica diz a distância
} Evo_LineSeries;

typedef enum : u8 {
    EVO_PILLS_NONE,
    EVO_PILLS_LAST, // o último valor de cada série numa pílula, à direita do desenho
    EVO_PILLS_ALL,  // o valor numa pílula sobre cada ponto (uma série só)
} Evo_Pills;

typedef struct Evo_Lines {
    u32 count;                 // pontos no eixo x
    Str8 top[EVO_LINE_MAX];    // o rótulo de cada ponto ("Sem 3", "Simulado 2")
    Str8 bottom[EVO_LINE_MAX]; // a segunda linha ("10/11"); vazia = nenhuma
    Evo_LineSeries series[EVO_SERIES_MAX];
    u32 series_count;
    Evo_Axis left;
    Str8 left_suffix; // "%", "h"
    u32 left_decimals;
    bool left_thousands; // "1.250"
    bool has_right;
    Evo_Axis right;
    Str8 right_suffix;
    u32 right_decimals; // o passo de 2,5 h escreve "2,5h"
    Evo_Pills pills;
    bool open_last; // o último período ainda corre (o de hoje): o trecho até ele é tracejado
    Str8 name;      // o nome do gráfico na árvore semântica ("Evolução da taxa de acerto")
    Color surface;  // o fundo do cartão (o miolo dos pontos, o fundo das pílulas)
    // A animação, valores do quadro (evo_lines_animate e evo_lines_view): a opacidade de cada
    // série (a legenda a liga e desliga), quanto da linha já se desenhou da esquerda para a direita
    // (a entrada) e os máximos em que os valores são postos (quando a legenda muda a escala, as
    // linhas deslizam até a nova; os números dos eixos já são os de `left` e `right`). Escala 0 =
    // o máximo do eixo.
    f32 shown[EVO_SERIES_MAX];
    f32 reveal;
    f64 left_scale, right_scale;
} Evo_Lines;

// Onde fica o desenho na folha (px): o retângulo dos dados, onde vão o primeiro e o último ponto e
// o passo entre eles. O primeiro ponto fica no eixo da esquerda e o último na borda da direita (um
// ponto só, no meio); com as pílulas sobre os pontos, as pontas recuam meia pílula, para a primeira
// não cobrir os números do eixo.
typedef struct Evo_LinesGeometry {
    f32 x0, x1, y0, y1;
    f32 first, last;
    f32 slot;
    u32 count;
} Evo_LinesGeometry;

static Evo_LinesGeometry evo_lines_geometry(const Evo_Lines *l, f32 w, f32 h, f32 scale)
{
    bool two = false;
    for (u32 i = 0; i < l->count; i++) {
        two = two || l->bottom[i].len > 0;
    }
    // A margem da direita guarda o eixo da direita, as pílulas dos últimos valores ou a metade do
    // rótulo do último ponto.
    f32 right = l->has_right ? 52.0f : l->pills == EVO_PILLS_LAST ? 76.0f : 44.0f;
    Evo_LinesGeometry g = {
        .x0 = 56.0f * scale,
        .x1 = w - right * scale,
        .y0 = (l->pills == EVO_PILLS_ALL ? 40.0f : 12.0f) * scale,
        .y1 = h - (two ? 48.0f : 30.0f) * scale,
        .count = l->count,
    };
    f32 inset = (l->pills == EVO_PILLS_ALL ? 26.0f : 0.0f) * scale;
    g.first = g.x0 + inset;
    g.last = g.x1 - inset;
    g.slot = l->count > 1 ? (g.last - g.first) / (f32) (l->count - 1u) : 0.0f;
    return g;
}

static f32 evo_lines_x(const Evo_LinesGeometry *g, u32 i)
{
    return g->count > 1 ? g->first + g->slot * (f32) i : (g->x0 + g->x1) * 0.5f;
}

// A altura de `value` num eixo que vai de 0 a `max`.
static f32 evo_lines_y(const Evo_LinesGeometry *g, f64 max, f64 value)
{
    f64 t = max > 0.0 ? CLAMP(value / max, 0.0, 1.0) : 0.0;
    return g->y1 - (g->y1 - g->y0) * (f32) t;
}

// O máximo em que os valores da série são postos neste quadro.
static f64 evo_series_scale(const Evo_Lines *l, const Evo_LineSeries *s)
{
    if (s->right) {
        return l->right_scale > 0.0 ? l->right_scale : l->right.max;
    }
    return l->left_scale > 0.0 ? l->left_scale : l->left.max;
}

// O texto de um valor de eixo: com as casas, o milhar com ponto e o sufixo.
static Str8 evo_axis_text(Arena *arena, f64 value, u32 decimals, bool thousands, Str8 suffix)
{
    Str8 number = thousands && decimals == 0 ? evo_thousands(arena, (i64) floor(value + 0.5))
                                             : app_format_decimal(arena, value, decimals, false);
    return str8_fmt(arena, "%.*s%.*s", (int) number.len, (const char *) number.data,
                    (int) suffix.len, (const char *) suffix.data);
}

static Str8 evo_series_text(Arena *arena, const Evo_Lines *l, const Evo_LineSeries *s, u32 i)
{
    if (s->texts[i].len > 0) {
        return s->texts[i];
    }
    return s->right ? evo_axis_text(arena, s->values[i], 0, false, l->right_suffix)
                    : evo_axis_text(arena, s->values[i], l->left_decimals, l->left_thousands,
                                    l->left_suffix);
}

static u64 evo_lines_hash(const Evo_Lines *l)
{
    u64 hash = hash_u64(l->count ^ (u64) l->series_count << 8u ^ (u64) l->pills << 16u ^
                        (u64) l->has_right << 24u ^ (u64) l->surface << 32u);
    hash = hash_bytes(&l->left, sizeof(l->left), hash);
    hash = hash_bytes(&l->right, sizeof(l->right), hash);
    hash = hash_str8(l->left_suffix, hash);
    hash = hash_str8(l->right_suffix, hash);
    hash = hash_u64(hash ^ l->left_decimals ^ (u64) l->left_thousands << 8u ^
                    (u64) l->right_decimals << 16u);
    hash = hash_bytes(l->shown, sizeof(l->shown), hash);
    hash = hash_bytes(&l->reveal, sizeof(l->reveal), hash);
    hash = hash_bytes(&l->left_scale, sizeof(l->left_scale), hash);
    hash = hash_bytes(&l->right_scale, sizeof(l->right_scale), hash);
    for (u32 i = 0; i < l->count; i++) {
        hash = hash_str8(l->top[i], hash);
        hash = hash_str8(l->bottom[i], hash);
    }
    for (u32 s = 0; s < l->series_count; s++) {
        const Evo_LineSeries *series = &l->series[s];
        hash = hash_str8(series->name, hash);
        hash = hash_bytes(series->values, sizeof(f64) * l->count, hash);
        for (u32 i = 0; i < l->count; i++) {
            hash = hash_str8(series->texts[i], hash);
        }
        hash = hash_u64(hash ^ series->missing ^ (u64) series->color << 32u ^
                        (u64) series->right << 1u ^ (u64) series->area << 2u);
    }
    return hash;
}

static bool evo_missing(const Evo_LineSeries *s, u32 i)
{
    return (s->missing & ((u64) 1 << i)) != 0;
}

// Os eixos: a grade (uma linha por passo do eixo), os números dos dois lados e os rótulos do x que
// cabem, de `stride` em `stride` pontos contados do último (o ponto de hoje sempre aparece), cada
// um com o fio vertical. O eixo da direita acompanha a opacidade das séries dele.
static void evo_lines_axes(App_DocBuild *b, App_DocOps *ops, const Evo_Lines *l,
                           const Evo_LinesGeometry *g)
{
    const App_Theme *t = b->theme;
    const App_Fonts *fonts = &b->app->fonts;
    f32 hair = app_doc_crisp(b, 1.0f);
    Color grid = app_alpha(t->overlay, t->dark ? 0.075f : 0.09f);
    f32 right_alpha = 0.0f;
    for (u32 s = 0; s < l->series_count; s++) {
        right_alpha = l->series[s].right ? MAX(right_alpha, l->shown[s]) : right_alpha;
    }
    u32 ticks = l->left.step > 0.0 ? (u32) floor(l->left.max / l->left.step + 0.5) : 0u;
    for (u32 k = 0; k <= ticks; k++) {
        f64 value = l->left.step * (f64) k;
        f32 y = app_doc_round(evo_lines_y(g, l->left.max, value));
        if (k > 0) {
            app_doc_box(b, ops, (Rect) {g->x0, y, g->x1, y + hair}, grid, 0.0f);
        }
        app_doc_label(
            b, ops,
            evo_axis_text(b->arena, value, l->left_decimals, l->left_thousands, l->left_suffix),
            fonts->regular, 12.0f, t->text_muted, g->x0 - app_doc_px(b, 9.0f),
            y + app_doc_px(b, 4.0f), MD_ALIGN_RIGHT, 0);
        if (l->has_right && right_alpha > 0.0f) {
            f64 right = ticks > 0 ? l->right.max * (f64) k / (f64) ticks : 0.0;
            app_doc_label(b, ops,
                          evo_axis_text(b->arena, right, l->right_decimals, false, l->right_suffix),
                          fonts->regular, 12.0f, app_alpha(t->text_muted, right_alpha),
                          g->x1 + app_doc_px(b, 9.0f), y + app_doc_px(b, 4.0f), MD_ALIGN_LEFT, 0);
        }
    }
    f32 widest = 0.0f;
    for (u32 i = 0; i < l->count; i++) {
        widest = MAX(widest, evo_measure_px(b, fonts->regular, 12.5f, l->top[i]));
        widest = MAX(widest, evo_measure_px(b, fonts->regular, APP_TYPE_CAPTION, l->bottom[i]));
    }
    u32 stride = 1;
    if (l->count > 1 && g->slot > 0.0f) {
        stride = MAX(1u, (u32) ceilf((widest + app_doc_px(b, 14.0f)) / g->slot));
    }
    for (u32 i = 0; i < l->count; i++) {
        if ((l->count - 1u - i) % stride != 0) {
            continue;
        }
        f32 x = app_doc_round(evo_lines_x(g, i));
        app_doc_box(b, ops, (Rect) {x, g->y0, x + hair, g->y1}, app_alpha(grid, 0.6f), 0.0f);
        app_doc_label(b, ops, l->top[i], fonts->regular, 12.5f, t->text, x,
                      g->y1 + app_doc_px(b, 21.0f), MD_ALIGN_CENTER, 0);
        if (l->bottom[i].len > 0) {
            app_doc_label(b, ops, l->bottom[i], fonts->regular, APP_TYPE_CAPTION, t->text_muted, x,
                          g->y1 + app_doc_px(b, 37.0f), MD_ALIGN_CENTER, 0);
        }
    }
    app_doc_box(b, ops, (Rect) {g->x0, g->y0, g->x0 + hair, g->y1}, t->border_strong, 0.0f);
    app_doc_box(b, ops, (Rect) {g->x0, g->y1, g->x1, g->y1 + hair}, t->border_strong, 0.0f);
    if (l->has_right && right_alpha > 0.0f) {
        app_doc_box(b, ops, (Rect) {g->x1, g->y0, g->x1 + hair, g->y1},
                    app_alpha(t->border_strong, right_alpha), 0.0f);
    }
}

// As pílulas do último valor de cada série à vista, à direita, afastadas para não se cobrirem;
// aparecem quando a linha chega ao fim.
static void evo_lines_last_pills(App_DocBuild *b, App_DocOps *ops, const Evo_Lines *l,
                                 const Evo_LinesGeometry *g)
{
    f32 arrive = f32_clamp((l->reveal - 0.8f) / 0.2f, 0.0f, 1.0f);
    f32 ys[EVO_SERIES_MAX];
    u32 order[EVO_SERIES_MAX];
    u32 last[EVO_SERIES_MAX];
    u32 count = 0;
    for (u32 s = 0; s < l->series_count && count < EVO_SERIES_MAX; s++) {
        const Evo_LineSeries *series = &l->series[s];
        u32 i = l->count;
        // Só a série com valor no último período: um valor antigo na borda direita parecia atual; o
        // dela fica no ponto, para a dica.
        if (i == 0 || evo_missing(series, i - 1u) || l->shown[s] <= 0.0f) {
            continue;
        }
        last[count] = i - 1u;
        ys[count] = evo_lines_y(g, evo_series_scale(l, series), series->values[i - 1u]);
        order[count++] = s;
    }
    for (u32 i = 1; i < count; i++) { // pela altura (inserção: são poucas)
        for (u32 j = i; j > 0 && ys[j] < ys[j - 1u]; j--) {
            f32 y = ys[j];
            ys[j] = ys[j - 1u];
            ys[j - 1u] = y;
            u32 o = order[j];
            order[j] = order[j - 1u];
            order[j - 1u] = o;
            u32 k = last[j];
            last[j] = last[j - 1u];
            last[j - 1u] = k;
        }
    }
    f32 gap = app_doc_px(b, 26.0f);
    for (u32 i = 1; i < count; i++) {
        ys[i] = MAX(ys[i], ys[i - 1u] + gap);
    }
    if (count > 0 && ys[count - 1u] > g->y1) {
        f32 shift = ys[count - 1u] - g->y1;
        for (u32 i = 0; i < count; i++) {
            ys[i] -= shift;
        }
    }
    for (u32 i = 0; i < count; i++) {
        const Evo_LineSeries *series = &l->series[order[i]];
        Str8 text = evo_series_text(b->arena, l, series, last[i]);
        f32 tw = evo_measure_px(b, b->app->fonts.semibold, 12.0f, text);
        evo_pill(b, ops, text, g->x1 + app_doc_px(b, 12.0f) + (tw + app_doc_px(b, 14.0f)) * 0.5f,
                 ys[i], series->color, l->surface, l->shown[order[i]] * arrive);
    }
}

// O gráfico: os eixos; por série à vista, a área, a linha (interrompida onde falta amostra) e os
// pontos, até onde a entrada já chegou; as pílulas.
// Um trecho tracejado de `a` a `z` (traços de 6 dp, vãos de 5).
static void evo_dashed(App_DocBuild *b, App_DocOps *ops, V2 a, V2 z, f32 width, Color color)
{
    f32 dx = z.x - a.x;
    f32 dy = z.y - a.y;
    f32 length = sqrtf(dx * dx + dy * dy);
    f32 dash = app_doc_px(b, 6.0f);
    f32 step = dash + app_doc_px(b, 5.0f);
    u32 pieces = length > 0.0f ? (u32) ceilf(length / step) : 0u;
    for (u32 k = 0; k < pieces; k++) {
        f32 t = step * (f32) k;
        f32 t1 = MIN(t + dash, length);
        V2 piece[2] = {v2(a.x + dx * t / length, a.y + dy * t / length),
                       v2(a.x + dx * t1 / length, a.y + dy * t1 / length)};
        evo_shape(b, ops, piece, 2, width, false, color);
    }
}

static void evo_lines_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const Evo_Lines *l = data;
    const App_Theme *t = b->theme;
    Evo_LinesGeometry g = evo_lines_geometry(l, w, h, b->scale);
    evo_lines_axes(b, ops, l, &g);
    // A cortina da entrada: o que passa dela ainda não se desenhou.
    f32 curtain = l->reveal >= 1.0f ? g.x1 + w : g.first + (g.last - g.first) * l->reveal;
    // As áreas primeiro (todas por baixo das linhas), depois as linhas e os pontos.
    for (u32 pass = 0; pass < 2; pass++) {
        for (u32 s = 0; s < l->series_count; s++) {
            const Evo_LineSeries *series = &l->series[s];
            f32 alpha = l->shown[s];
            if (alpha <= 0.0f) {
                continue;
            }
            f64 scale = evo_series_scale(l, series);
            V2 run[EVO_LINE_MAX + 3];
            u32 count = 0;
            bool stop = false;
            // O período em curso fica fora do traço cheio e da área: ele é parcial, e a queda até
            // ele parecia uma queda de verdade.
            u32 solid = l->open_last && l->count > 1u ? l->count - 1u : l->count;
            for (u32 i = 0; i <= solid && !stop; i++) {
                bool end = i == solid || evo_missing(series, i);
                if (!end) {
                    V2 p = v2(evo_lines_x(&g, i), evo_lines_y(&g, scale, series->values[i]));
                    if (p.x <= curtain) {
                        run[count++] = p;
                        continue;
                    }
                    if (count > 0) { // a linha vai até a cortina
                        V2 a = run[count - 1u];
                        f32 k = (curtain - a.x) / (p.x - a.x);
                        run[count++] = v2(curtain, a.y + (p.y - a.y) * k);
                    }
                    stop = true;
                }
                if (count > 1 && pass == 0 && series->area) {
                    run[count] = v2(run[count - 1].x, g.y1);
                    run[count + 1] = v2(run[0].x, g.y1);
                    // As áreas de leve: duas que se cruzam não viram uma terceira cor.
                    f32 area = series->right ? 0.07f : (t->dark ? 0.14f : 0.12f);
                    evo_shape(b, ops, run, count + 2, 0.0f, true,
                              app_alpha(series->color, area * alpha));
                }
                if (count > 1 && pass == 1) {
                    evo_shape(b, ops, run, count, app_doc_px(b, 2.5f), false,
                              app_alpha(series->color, alpha));
                }
                count = 0;
            }
            u32 z = l->count - 1u;
            if (pass == 1 && solid < l->count && !evo_missing(series, z - 1u) &&
                !evo_missing(series, z)) {
                V2 a = v2(evo_lines_x(&g, z - 1u), evo_lines_y(&g, scale, series->values[z - 1u]));
                V2 p = v2(evo_lines_x(&g, z), evo_lines_y(&g, scale, series->values[z]));
                if (p.x > curtain) {
                    p = v2(curtain, a.y + (p.y - a.y) * (curtain - a.x) / MAX(p.x - a.x, 1.0f));
                }
                if (p.x > a.x) {
                    evo_dashed(b, ops, a, p, app_doc_px(b, 2.0f),
                               app_alpha(series->color, alpha * 0.8f));
                }
            }
        }
    }
    for (u32 s = 0; s < l->series_count; s++) {
        const Evo_LineSeries *series = &l->series[s];
        f64 scale = evo_series_scale(l, series);
        for (u32 i = 0; i < l->count && l->shown[s] > 0.0f; i++) {
            V2 at = v2(evo_lines_x(&g, i), evo_lines_y(&g, scale, series->values[i]));
            if (!evo_missing(series, i) && at.x <= curtain + 0.5f) {
                evo_point(b, ops, at, series->color, l->surface, l->shown[s]);
            }
        }
    }
    if (l->pills == EVO_PILLS_ALL) {
        // Pontos densos demais para uma pílula em cada (64 simulados em 600 dp): só a do último e a
        // do maior; o valor dos outros fica na dica.
        bool dense = l->count > 1u && g.slot < app_doc_px(b, 52.0f);
        for (u32 s = 0; s < l->series_count; s++) {
            const Evo_LineSeries *series = &l->series[s];
            f64 scale = evo_series_scale(l, series);
            f32 alpha = l->shown[s];
            u32 best = 0;
            for (u32 i = 1; i < l->count; i++) {
                best = series->values[i] > series->values[best] ? i : best;
            }
            for (u32 i = 0; i < l->count && alpha > 0.0f; i++) {
                V2 at = v2(evo_lines_x(&g, i), evo_lines_y(&g, scale, series->values[i]));
                if (evo_missing(series, i) || at.x > curtain + 0.5f ||
                    (dense && i != best && i + 1u != l->count)) {
                    continue;
                }
                f32 cy = at.y - app_doc_px(b, 23.0f);
                V2 tip[3] = {v2(at.x - app_doc_px(b, 4.5f), cy + app_doc_px(b, 10.5f)),
                             v2(at.x + app_doc_px(b, 4.5f), cy + app_doc_px(b, 10.5f)),
                             v2(at.x, cy + app_doc_px(b, 15.5f))};
                evo_shape(b, ops, tip, 3, 0.0f, true, app_alpha(series->color, alpha));
                evo_pill(b, ops, evo_series_text(b->arena, l, series, i), at.x, cy, series->color,
                         l->surface, alpha);
            }
        }
    } else if (l->pills == EVO_PILLS_LAST) {
        evo_lines_last_pills(b, ops, l, &g);
    }
}

// ---- A dica do ponteiro ------------------------------------------------------------------------

static constexpr f32 EVO_TIP_REACH = 24.0f; // a distância da linha (dp) em que a dica aparece

static bool evo_series_on(const Evo_Lines *l, u32 s) { return l->shown[s] >= 0.5f; }

// A distância vertical (dp) do ponteiro (mx, my) à linha à vista mais perto: à altura dela em mx
// (entre dois pontos com amostra) ou ao ponto `index`. Infinita sem linha à vista.
static f32 evo_lines_reach(const Evo_Lines *l, const Evo_LinesGeometry *g, f32 mx, f32 my,
                           u32 index)
{
    f32 best = INFINITY;
    for (u32 s = 0; s < l->series_count; s++) {
        const Evo_LineSeries *series = &l->series[s];
        if (!evo_series_on(l, s)) {
            continue;
        }
        f64 scale = evo_series_scale(l, series);
        if (!evo_missing(series, index)) {
            best = MIN(best, fabsf(my - evo_lines_y(g, scale, series->values[index])));
        }
        if (l->count < 2 || g->slot <= 0.0f) {
            continue;
        }
        f32 at = (mx - g->first) / g->slot;
        u32 a = (u32) CLAMP((i32) floorf(at), 0, (i32) l->count - 2);
        if (!evo_missing(series, a) && !evo_missing(series, a + 1u)) {
            f32 k = f32_clamp(at - (f32) a, 0.0f, 1.0f);
            f32 ya = evo_lines_y(g, scale, series->values[a]);
            f32 yb = evo_lines_y(g, scale, series->values[a + 1u]);
            best = MIN(best, fabsf(my - (ya + (yb - ya) * k)));
        }
    }
    return best;
}

// A dica, como nos gráficos de mercado: com o ponteiro perto de uma linha (EVO_TIP_REACH), o fio
// vertical no ponto mais perto, os pontos dele realçados e, junto do ponteiro (em cima e à direita,
// virando para não sair do gráfico), uma caixa pequena e translúcida com o rótulo do ponto e o
// valor de cada série à vista nele, na ordem em que os pontos aparecem; longe das linhas, nada. A
// caixa segue o ponteiro deslizando, aparece rápido e some no lugar.
static void evo_lines_tip(App *app, App_EvoChart *st, UI_Id id, const Evo_Lines *l, f32 y,
                          f32 width, f32 height)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Evo_LinesGeometry g = evo_lines_geometry(l, width, height, 1.0f);
    UI_Signal signal = ui_signal(ui, id);
    Rect rect = ui_rect(ui, id);
    bool show = false;
    // Pelo teclado (o foco visível no gráfico, sem o ponteiro em cima): a dica do ponto escolhido
    // pelas setas, junto do ponto mais alto dele (a dica só vinha do mouse).
    if (!signal.hovered && signal.focus_visible && ui_focus_id(ui) == id && l->count > 0 &&
        l->reveal >= 1.0f) {
        st->tip_index = MIN(st->tip_index, l->count - 1u);
        f32 top = g.y1;
        for (u32 s = 0; s < l->series_count; s++) {
            if (evo_series_on(l, s) && !evo_missing(&l->series[s], st->tip_index)) {
                top = MIN(top, evo_lines_y(&g, evo_series_scale(l, &l->series[s]),
                                           l->series[s].values[st->tip_index]));
            }
        }
        st->tip_x = evo_lines_x(&g, st->tip_index);
        st->tip_y = top;
        show = true;
    } else if (signal.hovered && !rect_is_empty(rect) && l->count > 0 && l->reveal >= 1.0f) {
        f32 mx = (app->mouse.x - rect.x0) / app->scale;
        f32 my = (app->mouse.y - rect.y0) / app->scale;
        u32 index = l->count > 1 ? (u32) CLAMP((i32) floorf((mx - g.first) / g.slot + 0.5f), 0,
                                               (i32) l->count - 1)
                                 : 0u;
        bool inside = mx >= MIN(g.x0, g.first - g.slot * 0.5f) &&
                      mx <= MAX(g.x1, g.last + g.slot * 0.5f) && my >= g.y0 - 30.0f &&
                      my <= g.y1 + 6.0f;
        show = inside && evo_lines_reach(l, &g, mx, my, index) <= EVO_TIP_REACH;
        if (show) {
            st->tip_index = index;
            st->tip_x = mx;
            st->tip_y = my;
        }
    }
    f32 alpha = ui_anim_f32(ui, id, APP_PROP_TIP, show ? 1.0f : 0.0f,
                            ui_motion(show ? UI_DURATION_FAST : UI_DURATION_SHORT));
    if (alpha <= 0.0f || st->tip_index >= l->count) {
        return;
    }
    u32 index = st->tip_index;
    // As linhas da caixa: as séries à vista com amostra no ponto.
    UI_TextStyle head =
        app_text_style(app->fonts.regular, APP_TYPE_CAPTION, app_alpha(theme->tip_text, 0.7f));
    UI_TextStyle name =
        app_text_style(app->fonts.regular, 12.0f, app_alpha(theme->tip_text, 0.86f));
    UI_TextStyle value = app_text_style(app->fonts.semibold, 12.0f, theme->tip_text);
    Str8 title = l->bottom[index].len > 0
                     ? str8_fmt(app->frame_arena, "%.*s · %.*s", (int) l->top[index].len,
                                (const char *) l->top[index].data, (int) l->bottom[index].len,
                                (const char *) l->bottom[index].data)
                     : l->top[index];
    u32 rows[EVO_SERIES_MAX];
    Str8 values[EVO_SERIES_MAX];
    f32 heights[EVO_SERIES_MAX];
    u32 row_count = 0;
    f32 name_w = 0.0f;
    f32 value_w = 0.0f;
    f32 x = evo_lines_x(&g, index);
    for (u32 s = 0; s < l->series_count; s++) {
        const Evo_LineSeries *series = &l->series[s];
        if (!evo_series_on(l, s) || evo_missing(series, index)) {
            continue;
        }
        values[row_count] = evo_series_text(app->frame_arena, l, series, index);
        if (series->goal > 0) { // "72% · meta 80% · 8 p.p. abaixo"
            i64 gap = (i64) f32_round_to_i32((f32) series->values[index]) - (i64) series->goal;
            Str8 where = gap == 0 ? S8("na meta")
                         : gap > 0
                             ? str8_fmt(app->frame_arena, "%lld p.p. acima", (long long) gap)
                             : str8_fmt(app->frame_arena, "%lld p.p. abaixo", (long long) -gap);
            values[row_count] =
                str8_fmt(app->frame_arena, "%.*s · meta %u%% · %.*s", (int) values[row_count].len,
                         (const char *) values[row_count].data, series->goal, (int) where.len,
                         (const char *) where.data);
        }
        heights[row_count] = evo_lines_y(&g, evo_series_scale(l, series), series->values[index]);
        name_w = MAX(name_w, app_measure(&name, series->name));
        value_w = MAX(value_w, app_measure(&value, values[row_count]));
        rows[row_count++] = s;
    }
    // Na ordem em que os pontos aparecem, de cima para baixo (inserção: são até quatro).
    for (u32 i = 1; i < row_count; i++) {
        for (u32 j = i; j > 0 && heights[j] < heights[j - 1u]; j--) {
            f32 h = heights[j];
            heights[j] = heights[j - 1u];
            heights[j - 1u] = h;
            u32 r = rows[j];
            rows[j] = rows[j - 1u];
            rows[j - 1u] = r;
            Str8 v = values[j];
            values[j] = values[j - 1u];
            values[j - 1u] = v;
        }
    }
    if (row_count == 0) {
        return;
    }
    app_rect(app, x - 0.5f, y + g.y0, 1.0f, g.y1 - g.y0,
             app_alpha(theme->overlay, (theme->dark ? 0.22f : 0.18f) * alpha), 0.0f);
    for (u32 i = 0; i < row_count; i++) { // os pontos realçados: o halo e o ponto cheio
        const Evo_LineSeries *series = &l->series[rows[i]];
        f32 py = y + heights[i];
        app_rect(app, x - 9.0f, py - 9.0f, 18.0f, 18.0f, app_alpha(series->color, 0.2f * alpha),
                 9.0f);
        app_rect(app, x - 4.5f, py - 4.5f, 9.0f, 9.0f, app_alpha(series->color, alpha), 4.5f);
    }
    constexpr f32 PAD = 10.0f;
    constexpr f32 ROW = 19.0f;
    f32 box_w = PAD + MAX(app_measure(&head, title), 7.0f + 7.0f + name_w + 16.0f + value_w) + PAD;
    f32 box_h = 8.0f + 14.0f + ROW * (f32) row_count + 6.0f;
    // A caixa segue o ponteiro, deslizando; nasce no lugar.
    f32 px = ui_anim_f32(ui, id, APP_PROP_X, st->tip_x, ui_motion(UI_DURATION_FAST));
    f32 py = ui_anim_f32(ui, id, APP_PROP_Y, st->tip_y, ui_motion(UI_DURATION_FAST));
    f32 bx = px + 14.0f + box_w <= width ? px + 14.0f : px - 14.0f - box_w;
    f32 by = py - 12.0f - box_h >= 0.0f ? py - 12.0f - box_h : py + 18.0f;
    bx = f32_clamp(bx, 0.0f, MAX(0.0f, width - box_w));
    by = f32_clamp(by, 0.0f, MAX(0.0f, height - box_h));
    UI_Style tip = app_place(bx, y + by, box_w, box_h);
    tip.background = app_alpha(theme->tip_bg, 0.86f);
    tip.border_color = app_alpha(theme->tip_border, 0.8f);
    tip.border_width = color_a(theme->tip_border) > 0 ? 1.0f : 0.0f;
    tip.radius = ui_corners_all(8.0f);
    tip.fade = 1.0f - alpha;
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &tip)
    {
        app_text_fit(app, title, &head, PAD, 8.0f + 11.0f);
        for (u32 i = 0; i < row_count; i++) {
            const Evo_LineSeries *series = &l->series[rows[i]];
            f32 base = 8.0f + 14.0f + ROW * (f32) (i + 1u) - 4.0f;
            app_rect(app, PAD, base - 7.5f, 7.0f, 7.0f, series->color, 3.5f);
            app_text_fit(app, series->name, &name, PAD + 14.0f, base);
            app_text_fit(app, values[i], &value, box_w - PAD - app_measure(&value, values[i]),
                         base);
        }
    }
}

// O ponto `index` em texto, para a árvore semântica: o período e o valor de cada série à vista
// ("Sem 3 · 09/11: Língua Portuguesa 77%, Raciocínio Lógico sem amostra").
static Str8 evo_lines_point_text(App *app, const Evo_Lines *l, u32 index)
{
    if (l->count == 0) {
        return S8("Sem dados");
    }
    Arena *arena = app->frame_arena;
    index = MIN(index, l->count - 1u);
    Str8List parts = {0};
    for (u32 s = 0; s < l->series_count; s++) {
        const Evo_LineSeries *series = &l->series[s];
        if (!evo_series_on(l, s)) {
            continue;
        }
        Str8 value = evo_missing(series, index) ? S8("sem amostra")
                                                : evo_series_text(arena, l, series, index);
        str8_list_push(arena, &parts,
                       str8_fmt(arena, "%.*s %.*s", (int) series->name.len,
                                (const char *) series->name.data, (int) value.len,
                                (const char *) value.data));
    }
    Str8 when = l->bottom[index].len > 0
                    ? str8_fmt(arena, "%.*s · %.*s", (int) l->top[index].len,
                               (const char *) l->top[index].data, (int) l->bottom[index].len,
                               (const char *) l->bottom[index].data)
                    : l->top[index];
    Str8 values = str8_list_join(arena, &parts, S8(", "));
    return str8_fmt(arena, "%.*s: %.*s", (int) when.len, (const char *) when.data, (int) values.len,
                    (const char *) values.data);
}

// ---- O gráfico na página -----------------------------------------------------------------------

// A opacidade de cada série no quadro: a legenda a liga e desliga (longo). As chaves saem de `key`
// (uma por gráfico, para não se cruzarem entre os cartões).
static void evo_lines_animate(App *app, u32 chart, Str8 key, Evo_Lines *l)
{
    const App_EvoChart *st = &app->evolucao.charts[chart];
    for (u32 s = 0; s < l->series_count; s++) {
        bool on = (st->hidden & (1u << s)) == 0;
        l->shown[s] = ui_anim_f32(app->ui, ui_id_index(app->ui, key, s), APP_PROP_ALPHA,
                                  on ? 1.0f : 0.0f, ui_motion(UI_DURATION_LONG));
    }
}

// O gráfico de linhas em (0, y) do nó atual, `width` × `height` dp: na primeira vez que ele aparece
// na janela depois de a aba abrir, as linhas se desenham da esquerda para a direita (EVO_ENTER_MS);
// depois, a dica do ponteiro.
static void evo_lines_view(App *app, u32 chart, UI_Id id, Evo_Lines *l, f32 y, f32 width,
                           f32 height)
{
    UI_State *ui = app->ui;
    App_EvoChart *st = &app->evolucao.charts[chart];
    Rect rect = ui_rect(ui, id);
    Rect view = ui_scroll(ui, app->content_id).view;
    f32 margin = 60.0f * app->scale;
    if (!st->seen && !rect_is_empty(rect) &&
        (rect_is_empty(view) || (rect.y0 < view.y1 - margin && rect.y1 > view.y0 + margin))) {
        st->seen = true;
    }
    l->reveal = ui_anim_f32_from(ui, id, APP_PROP_REVEAL, 0.0f, st->seen ? 1.0f : 0.0f,
                                 (UI_Motion) {.duration_ms = EVO_ENTER_MS});
    // O teclado: o gráfico é uma parada do Tab; ←/→ andam entre os pontos, Home e End vão às
    // pontas, e a dica mostra o escolhido.
    if (l->count > 0) {
        u32 *at = &st->tip_index;
        *at = MIN(*at, l->count - 1u);
        if (ui_key_take(ui, id, KEY_RIGHT, 0)) {
            *at = MIN(*at + 1u, l->count - 1u);
        }
        if (ui_key_take(ui, id, KEY_LEFT, 0)) {
            *at = *at > 0 ? *at - 1u : 0u;
        }
        if (ui_key_take(ui, id, KEY_HOME, 0)) {
            *at = 0;
        }
        if (ui_key_take(ui, id, KEY_END, 0)) {
            *at = l->count - 1u;
        }
    }
    UI_Style box = app_place(0.0f, y, width, height);
    box.radius = ui_corners_all(APP_ROW_RADIUS);
    box.focus_ring = (UI_FocusRing) {.inside = true, .radius = APP_ROW_RADIUS};
    UI_NODE(ui, id,
            UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW | UI_NODE_FOCUSABLE |
                UI_NODE_HOME_END,
            &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_IMAGE,
                                        .name = l->name.len > 0 ? l->name : S8("Gráfico"),
                                        .value = evo_lines_point_text(app, l, st->tip_index)});
        app_canvas_node(app, 0, id, 0, evo_lines_hash(l), 0.0f, 0.0f, width, height,
                        evo_lines_paint, l);
    }
    evo_lines_tip(app, st, id, l, y, width, height);
    // Todas desligadas na legenda: os eixos sozinhos pareciam um gráfico quebrado.
    bool any = false;
    for (u32 s = 0; s < l->series_count; s++) {
        any = any || (st->hidden & (1u << s)) == 0;
    }
    if (l->series_count > 0 && !any) {
        UI_TextStyle note =
            app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text_muted);
        app_text_box(app, S8("Todas as séries estão ocultas. Ative uma na legenda."), &note, 0.0f,
                     y + height * 0.5f, width, UI_ALIGN_CENTER);
    }
}
