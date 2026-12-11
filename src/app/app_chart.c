// Composição comum de gráficos: notas e Evolução usam as mesmas operações em cache.
// As unidades internas são pixels; medidas de estilo entram em dp. Sem trigonometria da libm.

// "1.234,50" com o prefixo e o sufixo do gráfico ("%" cola no número; os outros, com espaço).
static Str8 app_chart_format(Arena *arena, const App_Chart *chart, f64 value)
{
    u64 unit = 1;
    for (i32 i = 0; i < chart->decimals; i++) {
        unit *= 10u;
    }
    u64 scaled = (u64) round(fabs(value) * (f64) unit);
    u64 whole = scaled / unit;
    u64 fraction = scaled % unit;
    u8 digits[32];
    u32 n = 0;
    u32 group = 0;
    do {
        if (group == 3) {
            digits[n++] = '.';
            group = 0;
        }
        digits[n++] = (u8) ('0' + whole % 10u);
        whole /= 10u;
        group++;
    } while (whole > 0 && n < 30);
    u8 text[48];
    u32 len = 0;
    if (value < 0.0 && scaled > 0) {
        text[len++] = '-';
    }
    while (n > 0) {
        text[len++] = digits[--n];
    }
    Str8 number = str8(text, len);
    if (chart->decimals > 0) {
        number = str8_fmt(arena, "%.*s,%0*llu", (int) len, (const char *) text, chart->decimals,
                          (unsigned long long) fraction);
    }
    bool glue = chart->suffix.len == 0 || str8_equal(chart->suffix, S8("%"));
    return str8_fmt(arena, "%.*s%s%.*s%s%.*s", (int) chart->prefix.len,
                    (const char *) chart->prefix.data, chart->prefix.len > 0 ? " " : "",
                    (int) number.len, (const char *) number.data, glue ? "" : " ",
                    (int) chart->suffix.len, (const char *) chart->suffix.data);
}

// ---- Geometria sem trigonometria ----------------------------------------------------------------

// Seno e cosseno de uma fração de volta: redução ao quadrante e polinômios de Taylor de grau 11 e
// 10 em [0, π/2] (erro < 1e-7; só + − ×, o mesmo resultado em qualquer libm).
static void app_chart_sincos(f32 turns, f32 *sine, f32 *cosine)
{
    f32 t = turns - floorf(turns);
    f32 quarter = t * 4.0f;
    f32 q = floorf(quarter);
    f32 x = (quarter - q) * 1.57079632679f;
    f32 x2 = x * x;
    f32 s = x * (1.0f -
                 x2 / 6.0f *
                     (1.0f - x2 / 20.0f *
                                 (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f * (1.0f - x2 / 110.0f)))));
    f32 c = 1.0f - x2 / 2.0f *
                       (1.0f - x2 / 12.0f *
                                   (1.0f - x2 / 30.0f * (1.0f - x2 / 56.0f * (1.0f - x2 / 90.0f))));
    switch ((u32) q & 3u) {
    case 0:
        *sine = s;
        *cosine = c;
        break;
    case 1:
        *sine = c;
        *cosine = -s;
        break;
    case 2:
        *sine = -s;
        *cosine = -c;
        break;
    default:
        *sine = -c;
        *cosine = s;
        break;
    }
}

// O ponto a `turns` de volta (0 = em cima, sentido horário) num círculo de raio `r`.
static V2 app_chart_polar(V2 center, f32 r, f32 turns)
{
    f32 s = 0.0f;
    f32 c = 0.0f;
    app_chart_sincos(turns, &s, &c);
    return v2(center.x + r * s, center.y - r * c);
}

// Polígono no sentido positivo (todas as formas de uma máscara no mesmo sentido: a união).
static void app_chart_polygon(Raster_Path *path, V2 origin, const V2 *points, u32 count)
{
    f32 area = 0.0f;
    for (u32 i = 0; i < count; i++) {
        V2 a = points[i];
        V2 b = points[(i + 1u) % count];
        area += a.x * b.y - b.x * a.y;
    }
    bool reverse = area < 0.0f;
    for (u32 i = 0; i < count; i++) {
        V2 p = v2_sub(points[reverse ? count - 1u - i : i], origin);
        if (i == 0) {
            raster_move_to(path, p);
        } else {
            raster_line_to(path, p);
        }
    }
    raster_close(path);
}

// Traço de espessura `width` (px) por uma linha poligonal: um quadrilátero por segmento e um
// polígono de 12 lados em cada vértice (as juntas redondas).
static void app_chart_stroke(Raster_Path *path, V2 origin, const V2 *points, u32 count, f32 width,
                             bool closed)
{
    f32 h = width * 0.5f;
    u32 segments = closed ? count : count - 1u;
    for (u32 i = 0; i < segments; i++) {
        V2 a = points[i];
        V2 b = points[(i + 1u) % count];
        V2 d = v2_sub(b, a);
        f32 len = sqrtf(d.x * d.x + d.y * d.y);
        if (!(len > 0.0f)) {
            continue;
        }
        V2 n = v2(-d.y / len * h, d.x / len * h);
        V2 quad[4] = {v2_add(a, n), v2_add(b, n), v2_sub(b, n), v2_sub(a, n)};
        app_chart_polygon(path, origin, quad, 4);
    }
    for (u32 i = 0; i < count; i++) {
        V2 circle[12];
        for (u32 k = 0; k < 12; k++) {
            circle[k] = app_chart_polar(points[i], h, (f32) k / 12.0f);
        }
        app_chart_polygon(path, origin, circle, 12);
    }
}

// Uma máscara de `rect` (px na folha, arredondado para fora) com o que `path` acumulou.
static void app_chart_mask(App_DocBuild *b, App_DocOps *ops, Raster_Path *path, Rect rect,
                           Color color)
{
    i32 width = (i32) (rect.x1 - rect.x0);
    i32 height = (i32) (rect.y1 - rect.y0);
    if (width <= 0 || height <= 0 || path->point_count == 0) {
        return;
    }
    u8 *coverage = PUSH_ARRAY(b->arena, u8, (u64) width * (u64) height);
    raster_fill(path, coverage, width, height, width);
    App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_MASK);
    op->rect = rect;
    op->color = color;
    op->mask.coverage = coverage;
    op->mask.width = width;
    op->mask.height = height;
}

static Rect app_chart_bounds(const V2 *points, u32 count, f32 margin)
{
    Rect r = {points[0].x, points[0].y, points[0].x, points[0].y};
    for (u32 i = 1; i < count; i++) {
        r.x0 = MIN(r.x0, points[i].x);
        r.y0 = MIN(r.y0, points[i].y);
        r.x1 = MAX(r.x1, points[i].x);
        r.y1 = MAX(r.y1, points[i].y);
    }
    return (Rect) {floorf(r.x0 - margin), floorf(r.y0 - margin), ceilf(r.x1 + margin),
                   ceilf(r.y1 + margin)};
}

// ---- Desenho ------------------------------------------------------------------------------------

// A cor da série `index`: info, warn e as cores das matérias (nunca o verde, que é de progresso).
static Color app_chart_color(const App_Theme *theme, u32 index)
{
    const Color colors[] = {theme->info,        theme->warn,        theme->subjects[0],
                            theme->subjects[1], theme->subjects[3], theme->subjects[4],
                            theme->subjects[2], theme->subjects[5]};
    return colors[index % ARRAY_COUNT(colors)];
}

typedef struct App_ChartArea {
    f32 x, width;  // px
    f32 top;       // px do topo da área do desenho
    f32 height;    // px da área (barras e linhas: até a régua)
    f64 low, high; // a faixa de valores
} App_ChartArea;

static f32 app_chart_y(const App_ChartArea *area, f64 value)
{
    f64 span = area->high - area->low;
    f64 t = span > 0.0 ? (value - area->low) / span : 0.0;
    return area->top + area->height * (1.0f - (f32) t);
}

// Marcadores por série: a identidade também existe sem distinguir as cores.
static void app_chart_marker(App_DocBuild *b, App_DocOps *ops, V2 at, u32 series, f32 diameter,
                             Color color)
{
    f32 r = app_doc_px(b, diameter * 0.5f);
    V2 points[12];
    u32 count = 0;
    switch (series % 4u) {
    case 1:
        points[0] = v2(at.x - r, at.y - r);
        points[1] = v2(at.x + r, at.y - r);
        points[2] = v2(at.x + r, at.y + r);
        points[3] = v2(at.x - r, at.y + r);
        count = 4;
        break;
    case 2:
        for (u32 i = 0; i < 4; i++) {
            points[i] = app_chart_polar(at, r * 1.2f, (f32) i / 4.0f);
        }
        count = 4;
        break;
    case 3:
        for (u32 i = 0; i < 3; i++) {
            points[i] = app_chart_polar(at, r * 1.3f, (f32) i / 3.0f);
        }
        count = 3;
        break;
    default:
        for (u32 i = 0; i < 12; i++) {
            points[i] = app_chart_polar(at, r, (f32) i / 12.0f);
        }
        count = 12;
        break;
    }
    TempArena scratch = scratch_begin(&b->arena, 1);
    Raster_Path path = {0};
    raster_path_begin(&path, scratch.arena, 0.0f);
    Rect bounds = app_chart_bounds(points, count, 1.0f);
    app_chart_polygon(&path, v2(bounds.x0, bounds.y0), points, count);
    app_chart_mask(b, ops, &path, bounds, color);
    scratch_end(scratch);
}

static Color app_chart_series_color(const App_DocBuild *b, const App_Chart *chart, u32 series)
{
    Color color = chart->series[series].color;
    return color != 0 ? color : app_chart_color(b->theme, series);
}

static bool app_chart_missing(const App_ChartSeries *series, u32 index)
{
    return (series->missing & ((u64) 1 << index)) != 0;
}

static u32 app_chart_series_marker(const App_Chart *chart, u32 index)
{
    u32 marker = chart->series[index].marker;
    return marker > 0 ? (marker - 1u) % 4u : index;
}

// Traços com passo em pixels: pontes sem amostra e comparação anterior.
static void app_chart_dashes(Raster_Path *path, V2 origin, V2 a, V2 b, f32 width, f32 step)
{
    V2 d = v2_sub(b, a);
    f32 length = sqrtf(d.x * d.x + d.y * d.y);
    if (!(length > 0.0f)) {
        return;
    }
    u32 count = (u32) ceilf(length / (step * 2.0f));
    for (u32 i = 0; i < count; i++) {
        f32 at = (f32) i * step * 2.0f;
        V2 points[2] = {v2_add(a, v2_scale(d, at / length)),
                        v2_add(a, v2_scale(d, MIN(at + step, length) / length))};
        app_chart_stroke(path, origin, points, 2, width, false);
    }
}

// Rótulos das categorias embaixo. Barras: centrados em cada faixa. Linhas (`ends`): o primeiro
// alinhado à esquerda do eixo e o último à direita, para não sair da área. Se não cabem, um sim e
// outro não (o último nunca some nas linhas: é o que importa). `mini`: só o primeiro e o último.
static void app_chart_labels(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart,
                             const f32 *centers, f32 slot, f32 baseline, bool ends)
{
    u32 n = chart->label_count;
    f32 widest = 0.0f;
    for (u32 i = 0; i < n; i++) {
        widest = MAX(widest, app_doc_label(b, nullptr, chart->labels[i], b->app->fonts.regular,
                                           13.0f, 0, 0.0f, 0.0f, MD_ALIGN_LEFT, 0));
    }
    u32 step = 1;
    while (widest + app_doc_px(b, 8.0f) > slot * (f32) step && step < n) {
        step++;
    }
    for (u32 i = 0; i < n; i += step) {
        bool first = ends && i == 0;
        bool last = ends && i == n - 1u;
        if (chart->mini && !first && !last) {
            continue;
        }
        app_doc_label(b, ops, chart->labels[i], b->app->fonts.regular, 13.0f, b->theme->text_muted,
                      centers[i], baseline,
                      first ? MD_ALIGN_LEFT : (last ? MD_ALIGN_RIGHT : MD_ALIGN_CENTER), 0);
    }
    if (ends && n > 1 && (n - 1u) % step != 0 && !chart->mini) {
        // O passo não cai no último ponto: ele entra mesmo assim, se não encosta no anterior.
        u32 prev = (n - 1u) / step * step;
        f32 gap = centers[n - 1u] - centers[prev];
        f32 w = app_doc_label(b, nullptr, chart->labels[n - 1u], b->app->fonts.regular, 13.0f, 0,
                              0.0f, 0.0f, MD_ALIGN_LEFT, 0);
        if (gap > w + app_doc_px(b, 12.0f)) {
            app_doc_label(b, ops, chart->labels[n - 1u], b->app->fonts.regular, 13.0f,
                          b->theme->text_muted, centers[n - 1u], baseline, MD_ALIGN_RIGHT, 0);
        }
    }
}

// Legenda das séries numa linha (quadradinho + nome), a partir de (x, baseline).
static f32 app_chart_legend(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart, f32 x,
                            f32 baseline, f32 width)
{
    f32 pen = x;
    f32 line = baseline;
    f32 swatch = app_doc_px(b, 10.0f);
    for (u32 s = 0; s < chart->series_count; s++) {
        f32 w = app_doc_label(b, nullptr, chart->series[s].name, b->app->fonts.regular, 13.0f, 0,
                              0.0f, 0.0f, MD_ALIGN_LEFT, 0);
        f32 need = swatch + app_doc_px(b, 6.0f) + w + app_doc_px(b, 18.0f);
        if (pen > x && pen + need > x + width) {
            pen = x;
            line += app_doc_px(b, 20.0f);
        }
        f32 top = line - app_doc_px(b, 9.5f);
        app_doc_box(b, ops, (Rect) {pen, top, pen + swatch, top + swatch},
                    app_chart_color(b->theme, s), 2.5f);
        app_doc_label(b, ops, chart->series[s].name, b->app->fonts.regular, 13.0f,
                      b->theme->text_muted, pen + swatch + app_doc_px(b, 6.0f), line, MD_ALIGN_LEFT,
                      0);
        pen += need;
    }
    return line - baseline + app_doc_px(b, 20.0f);
}

// Barras (agrupadas com mais de uma série) com o topo arredondado e a base reta na régua do zero,
// o valor em cima, as categorias embaixo. Uma série com destaque: a pedida cheia, as outras
// esmaecidas.
static void app_chart_bars(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart,
                           const App_ChartArea *area, f32 *centers)
{
    const App_Theme *theme = b->theme;
    u32 n = chart->label_count;
    u32 k = chart->series_count;
    f32 gap = app_doc_px(b, 24.0f);
    f32 slot = area->width / (f32) n;
    f32 group = MIN(slot - MIN(gap, slot * 0.3f), app_doc_px(b, k == 1 ? 72.0f : 34.0f * (f32) k));
    f32 inner_gap = k > 1 ? app_doc_px(b, 3.0f) : 0.0f;
    f32 bar = (group - inner_gap * (f32) (k - 1)) / (f32) k;
    f32 zero = app_chart_y(area, 0.0);
    bool values = bar >= app_doc_px(b, 22.0f);
    for (u32 i = 0; i < n; i++) {
        f32 center = area->x + slot * ((f32) i + 0.5f);
        centers[i] = center;
        f32 left = center - group * 0.5f;
        for (u32 s = 0; s < k; s++) {
            f64 v = chart->series[s].values[i];
            f32 y = app_chart_y(area, v);
            f32 x0 = app_doc_round(left + (bar + inner_gap) * (f32) s);
            f32 x1 = app_doc_round(left + (bar + inner_gap) * (f32) s + bar);
            bool up = v >= 0.0;
            Rect rect = up ? (Rect) {x0, y, x1, zero} : (Rect) {x0, zero, x1, y};
            Color color = app_chart_series_color(b, chart, s);
            bool dim = k == 1 && chart->highlight != 0 && chart->highlight != i + 1;
            if (dim) {
                color = color_with_alpha(color, theme->chart_dim_alpha);
            }
            App_DocOp *op = app_doc_box(b, ops, rect, color, 0.0f);
            f32 r = MIN(app_doc_px(b, 4.0f), (x1 - x0) * 0.5f);
            op->box.radius = up ? (R_Corners) {r, r, 0.0f, 0.0f} : (R_Corners) {0.0f, 0.0f, r, r};
            if (values) {
                Str8 label = app_chart_format(b->arena, chart, v);
                bool strong = k == 1 && chart->highlight == i + 1;
                f32 base = up ? y - app_doc_px(b, 8.0f) : y + app_doc_px(b, 20.0f);
                app_doc_label(b, ops, label, b->app->fonts.medium, k > 1 ? 12.0f : 13.0f,
                              strong ? theme->text : theme->text_muted, (x0 + x1) * 0.5f, base,
                              MD_ALIGN_CENTER, 0);
            }
        }
    }
}

// X (px) do ponto `i` de uma linha: o primeiro no início do eixo, o último no fim (PRINCIPIOS §10,
// item 2: a linha encosta no eixo Y; nada de margem vazia antes do primeiro ponto). Um ponto só
// fica no meio.
static f32 app_chart_line_x(const App_ChartArea *area, u32 count, u32 i)
{
    if (count < 2) {
        return area->x + area->width * 0.5f;
    }
    return area->x + area->width * (f32) i / (f32) (count - 1u);
}

// Linhas: uma por série (traço de 2 dp no dashboard, 2,5 dp nas notas). Marcador (anel na cor do
// fundo e miolo na cor da série) só no último ponto com amostra; com uma série só e poucos pontos,
// o valor escrito em cima de cada um. No dashboard o nome e o valor ficam no fim da linha.
static void app_chart_lines(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart,
                            const App_ChartArea *area, f32 *centers)
{
    u32 n = chart->label_count;
    TempArena scratch = scratch_begin(&b->arena, 1);
    V2 *points = PUSH_ARRAY(scratch.arena, V2, n);
    for (u32 i = 0; i < n; i++) {
        centers[i] = app_chart_line_x(area, n, i);
    }
    bool values = chart->series_count == 1 && n <= 8 && !chart->dashboard;
    for (u32 s = 0; s < chart->series_count; s++) {
        Color color = app_chart_series_color(b, chart, s);
        for (u32 i = 0; i < n; i++) {
            points[i] = v2(centers[i], app_chart_y(area, chart->series[s].values[i]));
        }
        Raster_Path path = {0};
        raster_path_begin(&path, scratch.arena, 0.0f);
        Rect bounds = app_chart_bounds(points, n, app_doc_px(b, 5.0f));
        if (chart->dashboard) {
            i32 previous = -1;
            for (u32 i = 0; i < n; i++) {
                if (app_chart_missing(&chart->series[s], i)) {
                    continue;
                }
                if (previous >= 0) {
                    V2 segment[2] = {points[previous], points[i]};
                    if ((u32) previous + 1u != i || chart->series[s].dashed) {
                        app_chart_dashes(&path, v2(bounds.x0, bounds.y0), segment[0], segment[1],
                                         app_doc_px(b, 2.0f), app_doc_px(b, 4.0f));
                    } else {
                        app_chart_stroke(&path, v2(bounds.x0, bounds.y0), segment, 2,
                                         app_doc_px(b, 2.0f), false);
                    }
                }
                previous = (i32) i;
            }
        } else {
            app_chart_stroke(&path, v2(bounds.x0, bounds.y0), points, n, app_doc_px(b, 2.5f),
                             false);
        }
        app_chart_mask(b, ops, &path, bounds, color);
        i32 last = -1;
        for (u32 i = n; i-- > 0;) {
            if (!app_chart_missing(&chart->series[s], i)) {
                last = (i32) i;
                break;
            }
        }
        if (last >= 0) {
            u32 marker = app_chart_series_marker(chart, s);
            app_chart_marker(b, ops, points[last], marker, 11.0f, b->theme->bg);
            app_chart_marker(b, ops, points[last], marker, 7.0f, color);
        }
        if (values) {
            for (u32 i = 0; i < n; i++) {
                if (app_chart_missing(&chart->series[s], i)) {
                    continue;
                }
                app_doc_label(
                    b, ops, app_chart_format(b->arena, chart, chart->series[s].values[i]),
                    b->app->fonts.medium, 12.0f,
                    (i32) i == last ? b->theme->text : b->theme->text_muted, points[i].x,
                    points[i].y - app_doc_px(b, 12.0f),
                    i == 0 ? MD_ALIGN_LEFT : (i == n - 1u ? MD_ALIGN_RIGHT : MD_ALIGN_CENTER), 0);
            }
        }
    }
    if (chart->dashboard && !chart->mini) {
        f32 bases[APP_CHART_MAX_SERIES] = {0};
        u32 order[APP_CHART_MAX_SERIES] = {0};
        bool valid[APP_CHART_MAX_SERIES] = {0};
        for (u32 s = 0; s < chart->series_count; s++) {
            order[s] = s;
            for (u32 i = n; i-- > 0;) {
                if (!app_chart_missing(&chart->series[s], i)) {
                    bases[s] = app_chart_y(area, chart->series[s].values[i]);
                    valid[s] = true;
                    break;
                }
            }
        }
        for (u32 i = 1; i < chart->series_count; i++) {
            u32 at = i;
            while (at > 0 && bases[order[at]] < bases[order[at - 1]]) {
                u32 swap = order[at];
                order[at] = order[at - 1];
                order[--at] = swap;
            }
        }
        f32 last = area->top - app_doc_px(b, 22.0f);
        for (u32 k = 0; k < chart->series_count; k++) {
            u32 s = order[k];
            if (!valid[s]) {
                continue;
            }
            f32 y = MAX(bases[s], last + app_doc_px(b, 22.0f));
            last = y;
            f32 x = area->x + area->width + app_doc_px(b, 12.0f);
            Color color = app_chart_series_color(b, chart, s);
            u32 index = n - 1u;
            while (index > 0 && app_chart_missing(&chart->series[s], index)) {
                index--;
            }
            Str8 value = app_chart_format(b->arena, chart, chart->series[s].values[index]);
            Str8 label = str8_fmt(b->arena, "%.*s  %.*s", (int) chart->series[s].name.len,
                                  (const char *) chart->series[s].name.data, (int) value.len,
                                  (const char *) value.data);
            app_doc_label(b, ops, label, b->app->fonts.medium, 12.0f, color, x,
                          y + app_doc_px(b, 4.0f), MD_ALIGN_LEFT, 0);
        }
    }
    scratch_end(scratch);
}

// Pizza e rosca: as fatias a partir do topo, no sentido horário, separadas por um fio da cor do
// fundo; a legenda à direita com o valor e a porcentagem. Devolve a altura (px).
static f32 app_chart_round(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart, f32 width,
                           f32 top, bool donut)
{
    const App_Theme *theme = b->theme;
    u32 n = chart->label_count;
    f64 total = 0.0;
    for (u32 i = 0; i < n; i++) {
        total += chart->series[0].values[i];
    }
    f32 diameter = MIN(app_doc_px(b, 200.0f), width * 0.42f);
    f32 r = diameter * 0.5f;
    f32 legend_row = app_doc_px(b, 26.0f);
    f32 legend_height = legend_row * (f32) n;
    f32 height = MAX(diameter, legend_height);
    V2 center = v2(app_doc_round(r + app_doc_px(b, 8.0f)), app_doc_round(top + height * 0.5f));
    f32 inner = donut ? r * 0.58f : 0.0f;
    TempArena scratch = scratch_begin(&b->arena, 1);
    f64 start = 0.0;
    for (u32 i = 0; i < n && total > 0.0; i++) {
        f64 share = chart->series[0].values[i] / total;
        if (!(share > 0.0)) {
            continue;
        }
        // Um ponto a cada 2° do arco (o erro da corda fica abaixo de 0,02 px).
        u32 steps = MAX(2u, (u32) ceil(share * 180.0));
        V2 *points = PUSH_ARRAY(scratch.arena, V2, (u64) steps * 2u + 4u);
        u32 count = 0;
        for (u32 k = 0; k <= steps; k++) {
            points[count++] = app_chart_polar(center, r, (f32) (start + share * (f64) k / steps));
        }
        if (donut) {
            for (u32 k = steps + 1; k-- > 0;) {
                points[count++] =
                    app_chart_polar(center, inner, (f32) (start + share * (f64) k / steps));
            }
        } else {
            points[count++] = center;
        }
        Raster_Path path = {0};
        raster_path_begin(&path, scratch.arena, 0.0f);
        Rect bounds = app_chart_bounds(points, count, 2.0f);
        app_chart_polygon(&path, v2(bounds.x0, bounds.y0), points, count);
        app_chart_mask(b, ops, &path, bounds, app_chart_color(theme, i));
        start += share;
    }
    // Os fios entre as fatias, na cor do fundo.
    // shortcut: a cor é a do fundo da página (`bg`); um gráfico dentro de uma chamada ganharia fios
    // um pouco mais escuros que o fundo dela; passar o fundo do contêiner se isso aparecer.
    if (n > 1 && total > 0.0) {
        Raster_Path path = {0};
        raster_path_begin(&path, scratch.arena, 0.0f);
        Rect bounds = {center.x - r - 2.0f, center.y - r - 2.0f, center.x + r + 2.0f,
                       center.y + r + 2.0f};
        bounds = (Rect) {floorf(bounds.x0), floorf(bounds.y0), ceilf(bounds.x1), ceilf(bounds.y1)};
        f64 at = 0.0;
        for (u32 i = 0; i < n; i++) {
            if (chart->series[0].values[i] > 0.0) {
                V2 line[2] = {app_chart_polar(center, inner, (f32) at),
                              app_chart_polar(center, r + 1.0f, (f32) at)};
                app_chart_stroke(&path, v2(bounds.x0, bounds.y0), line, 2, app_doc_px(b, 2.0f),
                                 false);
            }
            at += chart->series[0].values[i] / total;
        }
        app_chart_mask(b, ops, &path, bounds, theme->bg);
    }
    scratch_end(scratch);
    // A legenda.
    f32 x = center.x + r + app_doc_px(b, 40.0f);
    f32 y = top + (height - legend_height) * 0.5f;
    f32 swatch = app_doc_px(b, 12.0f);
    for (u32 i = 0; i < n; i++) {
        f32 base = app_doc_round(y + legend_row * 0.5f + app_doc_px(b, 14.0f) * 0.36f);
        f32 sy = y + (legend_row - swatch) * 0.5f;
        app_doc_box(b, ops, (Rect) {x, sy, x + swatch, sy + swatch}, app_chart_color(theme, i),
                    3.0f);
        app_doc_label(b, ops, chart->labels[i], b->app->fonts.regular, 14.0f, theme->text,
                      x + swatch + app_doc_px(b, 10.0f), base, MD_ALIGN_LEFT, 0);
        f64 percent = total > 0.0 ? chart->series[0].values[i] * 100.0 / total : 0.0;
        Str8 amount = app_chart_format(b->arena, chart, chart->series[0].values[i]);
        Str8 share = app_format_decimal(b->arena, percent, 1, true);
        Str8 value =
            str8_fmt(b->arena, "%.*s · %.*s%%", (int) amount.len, (const char *) amount.data,
                     (int) share.len, (const char *) share.data);
        app_doc_label(b, ops, value, b->app->fonts.regular, 14.0f, theme->text_muted, width, base,
                      MD_ALIGN_RIGHT, 0);
        y += legend_row;
    }
    return height;
}

// Radar: os eixos a partir do topo, a grade de 4 polígonos, cada série preenchida a 18% com o
// contorno, e os rótulos na ponta dos eixos. Devolve a altura (px). O raio do radar e a folga dos
// rótulos em volta, numa unidade só (`unit`: pixels por dp no desenho, 1 na inspeção, que conta em
// dp). A mesma conta nos dois: o centro do desenho fica em `top + r + label_room`, e a dica aponta
// o eixo que o desenho mostra.
static void app_chart_radar_size(const App_Chart *chart, f32 width, f32 top, f32 available_height,
                                 f32 unit, f32 *r, f32 *label_room)
{
    *label_room = (chart->dashboard ? 65.0f : 28.0f) * unit;
    *r = chart->dashboard ? MIN(160.0f * unit, width * 0.20f) : MIN(130.0f * unit, width * 0.30f);
    if (chart->dashboard && available_height > 0.0f) {
        *r = MIN(*r, MAX(24.0f * unit, (available_height - top) * 0.5f - *label_room));
    }
}

static f32 app_chart_radar(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart, f32 width,
                           f32 top, f32 available_height)
{
    const App_Theme *theme = b->theme;
    u32 n = chart->label_count;
    f32 label_room = 0.0f;
    f32 r = 0.0f;
    app_chart_radar_size(chart, width, top, available_height, b->scale, &r, &label_room);
    f32 height = 2.0f * (r + label_room);
    V2 center = v2(app_doc_round(width * 0.5f), app_doc_round(top + height * 0.5f));
    f64 high = chart->has_max ? chart->max : 0.0;
    for (u32 s = 0; s < chart->series_count && !chart->has_max; s++) {
        for (u32 i = 0; i < n; i++) {
            high = MAX(high, chart->series[s].values[i]);
        }
    }
    if (!(high > 0.0)) {
        high = 1.0;
    }
    TempArena scratch = scratch_begin(&b->arena, 1);
    V2 *points = PUSH_ARRAY(scratch.arena, V2, n);
    Raster_Path grid = {0};
    raster_path_begin(&grid, scratch.arena, 0.0f);
    Rect bounds = {floorf(center.x - r - 2.0f), floorf(center.y - r - 2.0f),
                   ceilf(center.x + r + 2.0f), ceilf(center.y + r + 2.0f)};
    V2 origin = v2(bounds.x0, bounds.y0);
    for (u32 level = 1; level <= 4; level++) {
        for (u32 i = 0; i < n; i++) {
            points[i] = app_chart_polar(center, r * (f32) level / 4.0f, (f32) i / (f32) n);
        }
        app_chart_stroke(&grid, origin, points, n, app_doc_crisp(b, 1.0f), true);
    }
    for (u32 i = 0; i < n; i++) {
        V2 axis[2] = {center, app_chart_polar(center, r, (f32) i / (f32) n)};
        app_chart_stroke(&grid, origin, axis, 2, app_doc_crisp(b, 1.0f), false);
    }
    app_chart_mask(b, ops, &grid, bounds, theme->divider);
    for (u32 s = 0; s < chart->series_count; s++) {
        Color color = app_chart_series_color(b, chart, s);
        for (u32 i = 0; i < n; i++) {
            f64 v = MAX(0.0, MIN(chart->series[s].values[i], high));
            points[i] = app_chart_polar(center, r * (f32) (v / high), (f32) i / (f32) n);
        }
        Raster_Path fill = {0};
        raster_path_begin(&fill, scratch.arena, 0.0f);
        if (!chart->dashboard || chart->series[s].missing == 0) {
            app_chart_polygon(&fill, origin, points, n);
            app_chart_mask(b, ops, &fill, bounds,
                           color_with_alpha(color, chart->dashboard ? 0.12f : 0.18f));
        }
        Raster_Path line = {0};
        raster_path_begin(&line, scratch.arena, 0.0f);
        if (chart->dashboard) {
            for (u32 i = 0; i < n; i++) {
                if (app_chart_missing(&chart->series[s], i)) {
                    continue;
                }
                u32 next = (i + 1u) % n;
                while (next != i && app_chart_missing(&chart->series[s], next)) {
                    next = (next + 1u) % n;
                }
                if (next != i) {
                    V2 edge[2] = {points[i], points[next]};
                    if (next != (i + 1u) % n || chart->series[s].dashed) {
                        app_chart_dashes(&line, origin, edge[0], edge[1], app_doc_px(b, 2.0f),
                                         app_doc_px(b, 4.0f));
                    } else {
                        app_chart_stroke(&line, origin, edge, 2, app_doc_px(b, 2.0f), false);
                    }
                }
            }
        } else {
            app_chart_stroke(&line, origin, points, n, app_doc_px(b, 2.0f), true);
        }
        app_chart_mask(b, ops, &line, bounds, color);
        if (chart->dashboard && !chart->series[s].dashed) {
            for (u32 i = 0; i < n; i++) {
                if (!app_chart_missing(&chart->series[s], i)) {
                    app_chart_marker(b, ops, points[i], 0, 13.0f, theme->bg);
                    app_chart_marker(b, ops, points[i], 0, 9.0f, color);
                }
            }
        }
    }
    scratch_end(scratch);
    for (u32 i = 0; i < n; i++) {
        f32 s = 0.0f;
        f32 c = 0.0f;
        app_chart_sincos((f32) i / (f32) n, &s, &c);
        f32 label_gap = chart->dashboard ? (c < -0.5f ? 14.0f : 34.0f) : 12.0f;
        V2 at = app_chart_polar(center, r + app_doc_px(b, label_gap), (f32) i / (f32) n);
        Md_Align align = s > 0.2f ? MD_ALIGN_LEFT : (s < -0.2f ? MD_ALIGN_RIGHT : MD_ALIGN_CENTER);
        f32 base = at.y + app_doc_px(b, 4.5f) + (c < -0.5f ? app_doc_px(b, 8.0f) : 0.0f) -
                   (c > 0.5f ? app_doc_px(b, 4.0f) : 0.0f);
        if (chart->dashboard && chart->label_colors[i] != 0) {
            f32 label_width = app_doc_label(b, nullptr, chart->labels[i], b->app->fonts.regular,
                                            14.0f, 0, 0, 0, MD_ALIGN_LEFT, 0);
            f32 label_left = align == MD_ALIGN_RIGHT    ? at.x - label_width
                             : align == MD_ALIGN_CENTER ? at.x - label_width * 0.5f
                                                        : at.x;
            f32 swatch_x = label_left - app_doc_px(b, 18.0f);
            app_doc_box(b, ops,
                        (Rect) {swatch_x, base - app_doc_px(b, 10.0f),
                                swatch_x + app_doc_px(b, 10.0f), base},
                        chart->label_colors[i], 2.5f);
        }
        app_doc_label(b, ops, chart->labels[i], b->app->fonts.regular,
                      chart->dashboard ? 14.0f : 13.0f,
                      chart->dashboard ? theme->text : theme->text_muted, at.x, app_doc_round(base),
                      align, 0);
        if (chart->dashboard) {
            app_doc_label(b, ops, chart->labels_detail[i], b->app->fonts.regular, 13.0f,
                          theme->text_muted, at.x, app_doc_round(base + app_doc_px(b, 21.0f)),
                          align, 0);
        }
    }
    if (chart->dashboard) {
        app_doc_label(b, ops, S8("50%"), b->app->fonts.regular, APP_TYPE_CAPTION, theme->note,
                      center.x + r * 0.5f, center.y + app_doc_px(b, 16.0f), MD_ALIGN_CENTER, 0);
        app_doc_label(b, ops, S8("100%"), b->app->fonts.regular, APP_TYPE_CAPTION, theme->note,
                      center.x + r, center.y + app_doc_px(b, 16.0f), MD_ALIGN_CENTER, 0);
    }
    return height;
}

// A faixa de valores de barras e linhas. Barras sempre começam no zero (senão mentem a proporção);
// linhas com valores todos positivos e próximos entre si começam perto do menor, e `min`/`max`
// do gráfico mandam. O rótulo do eixo Y declara a faixa (mínimo, meio e máximo escritos).
static void app_chart_range(const App_Chart *chart, f64 *low_out, f64 *high_out)
{
    f64 low = 0.0;
    f64 high = 0.0;
    f64 smallest = 0.0;
    bool first = true;
    for (u32 s = 0; s < chart->series_count; s++) {
        for (u32 i = 0; i < chart->label_count; i++) {
            f64 v = chart->series[s].values[i];
            low = MIN(low, v);
            high = MAX(high, v);
            smallest = first ? v : MIN(smallest, v);
            first = false;
        }
    }
    if (chart->kind == APP_CHART_LINES && smallest > 0.0 && smallest > high * 0.5) {
        low = smallest - (high - smallest) * 0.25;
    }
    if (chart->has_max) {
        high = MAX(high, chart->max);
    }
    if (chart->has_min && chart->kind == APP_CHART_LINES) {
        low = chart->min;
    }
    if (!(high > low)) {
        high = low + 1.0;
    }
    *low_out = low;
    *high_out = high;
}

// A área do desenho (px) de barras e linhas. `scale` converte dp em px. Linhas fora do dashboard
// ganham 8 dp de folga nos dois lados (o marcador e o primeiro rótulo não saem da área); o
// dashboard reserva 48 dp à esquerda para o eixo Y e 300 à direita para os nomes no fim das
// linhas; a célula mini, 44 e 10.
static App_ChartArea app_chart_area(const App_Chart *chart, f32 scale, f32 width, f32 top,
                                    f32 available_height, f64 low, f64 high)
{
    App_ChartArea area = {.low = low, .high = high, .top = top + 6.0f * scale};
    bool lines = chart->kind == APP_CHART_LINES;
    if (chart->mini) {
        area.x = 44.0f * scale;
        area.width = MAX(40.0f * scale, width - 54.0f * scale);
        area.height = MAX(40.0f * scale, available_height - top - 30.0f * scale);
    } else if (chart->dashboard) {
        area.x = 48.0f * scale;
        area.width = MAX(40.0f * scale, width - 300.0f * scale);
        area.height = MAX(80.0f * scale, available_height - top - 40.0f * scale);
    } else {
        area.x = lines ? 8.0f * scale : 0.0f;
        area.width = lines ? width - 16.0f * scale : width;
        area.height = 184.0f * scale;
    }
    return area;
}

// Barras horizontais, a forma padrão de comparar matérias: uma linha por categoria com o nome à
// esquerda, a barra fina a partir do zero (um fio vertical marca a base) e o valor escrito logo
// depois da ponta, com o "x de y" (labels_detail) em texto secundário. A faixa 0 … máximo escrita
// em cima. Uma segunda série é a comparação ("antes"): um traço na posição dela. Sem moldura, sem
// trilho, sem legenda. Devolve a altura (px).
static f32 app_chart_hbars(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart, f32 width,
                           f32 top)
{
    const App_Theme *theme = b->theme;
    const App_ChartSeries *series = &chart->series[0];
    u32 n = chart->label_count;
    u32 order[APP_CHART_MAX_LABELS];
    for (u32 i = 0; i < n; i++) {
        order[i] = i;
    }
    if (chart->sort) {
        for (u32 i = 1; i < n; i++) {
            u32 at = i;
            while (at > 0) {
                u32 a = order[at];
                u32 c = order[at - 1];
                bool a_missing = app_chart_missing(series, a);
                bool c_missing = app_chart_missing(series, c);
                bool before =
                    c_missing ? !a_missing : (!a_missing && series->values[a] > series->values[c]);
                if (!before) {
                    break;
                }
                order[at] = c;
                order[at - 1] = a;
                at--;
            }
        }
    }
    f64 max = chart->has_max ? chart->max : 0.0;
    for (u32 s = 0; s < chart->series_count; s++) {
        for (u32 i = 0; i < n; i++) {
            max = MAX(max, chart->series[s].values[i]);
        }
    }
    if (!(max > 0.0)) {
        max = 1.0;
    }
    f32 name_width = 0.0f;
    f32 value_width = 0.0f;
    for (u32 i = 0; i < n; i++) {
        name_width =
            MAX(name_width, app_doc_label(b, nullptr, chart->labels[i], b->app->fonts.regular,
                                          14.0f, 0, 0, 0, MD_ALIGN_LEFT, 0));
        Str8 value = app_chart_missing(series, i)
                         ? S8("Sem dados")
                         : app_chart_format(b->arena, chart, series->values[i]);
        f32 w = app_doc_label(b, nullptr, value, b->app->fonts.medium, 13.0f, 0, 0, 0,
                              MD_ALIGN_LEFT, 0);
        if (chart->labels_detail[i].len > 0 && !app_chart_missing(series, i)) {
            w += app_doc_px(b, 8.0f) + app_doc_label(b, nullptr, chart->labels_detail[i],
                                                     b->app->fonts.regular, 13.0f, 0, 0, 0,
                                                     MD_ALIGN_LEFT, 0);
        }
        value_width = MAX(value_width, w);
    }
    f32 x0 = MIN(MAX(name_width, app_doc_px(b, 120.0f)) + app_doc_px(b, 20.0f), width * 0.4f);
    f32 reach = MAX(app_doc_px(b, 60.0f), width - x0 - value_width - app_doc_px(b, 16.0f));
    f32 row = app_doc_px(b, 40.0f);
    f32 head = app_doc_px(b, 22.0f);
    f32 bar = app_doc_px(b, 10.0f);
    // A faixa do eixo, em texto: 0 na base e o máximo na ponta.
    Str8 zero_text = app_chart_format(b->arena, chart, 0.0);
    Str8 max_text = app_chart_format(b->arena, chart, max);
    app_doc_label(b, ops, zero_text, b->app->fonts.regular, 12.0f, theme->text_muted, x0,
                  top + app_doc_px(b, 14.0f), MD_ALIGN_LEFT, 0);
    app_doc_label(b, ops, max_text, b->app->fonts.regular, 12.0f, theme->text_muted, x0 + reach,
                  top + app_doc_px(b, 14.0f), MD_ALIGN_RIGHT, 0);
    f32 first = top + head;
    app_doc_box(b, ops, (Rect) {x0, first, x0 + app_doc_crisp(b, 1.0f), first + row * (f32) n},
                theme->border_strong, 0.0f);
    for (u32 k = 0; k < n; k++) {
        u32 i = order[k];
        f32 y = first + row * (f32) k;
        f32 mid = y + row * 0.5f;
        f32 base = app_doc_round(mid + app_doc_px(b, 5.0f));
        app_doc_label(b, ops, chart->labels[i], b->app->fonts.regular, 14.0f, theme->text, 0.0f,
                      base, MD_ALIGN_LEFT, 0);
        if (app_chart_missing(series, i)) {
            app_doc_label(b, ops, S8("Sem dados"), b->app->fonts.regular, 13.0f, theme->text_muted,
                          x0 + app_doc_px(b, 12.0f), base, MD_ALIGN_LEFT, 0);
            continue;
        }
        f32 length = reach * (f32) (MAX(0.0, MIN(series->values[i], max)) / max);
        f32 end = x0 + MAX(length, app_doc_px(b, 2.0f));
        bool dim = chart->highlight != 0 && chart->highlight != i + 1;
        Color color = app_chart_series_color(b, chart, 0);
        if (dim) {
            color = color_with_alpha(color, theme->chart_dim_alpha);
        }
        f32 r = app_doc_px(b, 3.0f);
        App_DocOp *op =
            app_doc_box(b, ops,
                        (Rect) {x0 + app_doc_crisp(b, 1.0f), app_doc_round(mid - bar * 0.5f), end,
                                app_doc_round(mid - bar * 0.5f) + bar},
                        color, 0.0f);
        op->box.radius = (R_Corners) {0.0f, r, r, 0.0f};
        for (u32 s = 1; s < chart->series_count; s++) {
            if (app_chart_missing(&chart->series[s], i)) {
                continue;
            }
            f32 at = x0 + reach * (f32) (MAX(0.0, MIN(chart->series[s].values[i], max)) / max);
            app_doc_box(b, ops,
                        (Rect) {app_doc_round(at), mid - bar * 0.9f,
                                app_doc_round(at) + app_doc_crisp(b, 2.0f), mid + bar * 0.9f},
                        theme->text_muted, 0.0f);
        }
        Str8 value = app_chart_format(b->arena, chart, series->values[i]);
        f32 w = app_doc_label(b, ops, value, b->app->fonts.medium, 13.0f, theme->text,
                              end + app_doc_px(b, 10.0f), base, MD_ALIGN_LEFT, 0);
        if (chart->labels_detail[i].len > 0) {
            app_doc_label(b, ops, chart->labels_detail[i], b->app->fonts.regular, 13.0f,
                          theme->text_muted, end + app_doc_px(b, 18.0f) + w, base, MD_ALIGN_LEFT,
                          0);
        }
    }
    return top + head + row * (f32) n + app_doc_px(b, 6.0f);
}

static f32 app_chart_plot(App_DocBuild *b, App_DocOps *ops, const App_Chart *chart, f32 width,
                          f32 top, f32 available_height)
{
    const App_Theme *theme = b->theme;
    bool available = chart->label_count > 0 && chart->series_count > 0;
    if (chart->kind == APP_CHART_RADAR && chart->label_count < 3) {
        available = false;
    }
    if (available && (chart->kind == APP_CHART_PIE || chart->kind == APP_CHART_DONUT)) {
        f64 total = 0;
        for (u32 i = 0; i < chart->label_count; i++) {
            total += chart->series[0].values[i];
        }
        available = total > 0;
    }
    if (available && chart->dashboard) {
        bool observed = false;
        for (u32 series = 0; series < chart->series_count; series++) {
            for (u32 i = 0; i < chart->label_count; i++) {
                observed = observed || !app_chart_missing(&chart->series[series], i);
            }
        }
        available = observed;
    }
    if (!available) {
        // O vazio é uma frase que diz o que falta (PRINCIPIOS §12), alinhada à esquerda.
        app_doc_label(b, ops, S8("Ainda não há dados suficientes para este gráfico."),
                      b->app->fonts.regular, 14.0f, theme->text_muted, 0.0f,
                      top + app_doc_px(b, 28.0f), MD_ALIGN_LEFT, 0);
        return top + app_doc_px(b, 56.0f);
    }
    f32 height = 0.0f;
    if (chart->kind == APP_CHART_BARS || chart->kind == APP_CHART_LINES) {
        f64 low = 0.0;
        f64 high = 0.0;
        app_chart_range(chart, &low, &high);
        App_ChartArea area =
            app_chart_area(chart, b->scale, width, top, available_height, low, high);
        if (chart->dashboard) {
            // Grade mínima: três fios cinza (mínimo, meio, máximo), cada um com o rótulo escrito.
            // A célula mini só rotula as pontas.
            for (u32 level = 0; level <= 2; level++) {
                if (chart->mini && level == 1) {
                    continue;
                }
                f64 value = low + (high - low) * (f64) level / 2.0;
                f32 y = app_doc_round(app_chart_y(&area, value));
                app_doc_box(b, ops,
                            (Rect) {area.x, y, area.x + area.width, y + app_doc_crisp(b, 1.0f)},
                            theme->divider, 0.0f);
                app_doc_label(b, ops, app_chart_format(b->arena, chart, value),
                              b->app->fonts.regular, 12.0f, theme->text_muted,
                              area.x - app_doc_px(b, 10.0f), y + app_doc_px(b, 4.0f),
                              MD_ALIGN_RIGHT, 0);
            }
        }
        f32 centers[APP_CHART_MAX_LABELS] = {0};
        if (chart->kind == APP_CHART_BARS) {
            app_chart_bars(b, ops, chart, &area, centers);
        } else {
            app_chart_lines(b, ops, chart, &area, centers);
        }
        f32 bottom = area.top + area.height;
        f32 zero = app_doc_round(low <= 0.0 ? app_chart_y(&area, 0.0) : bottom);
        app_doc_box(b, ops,
                    (Rect) {area.x, zero, area.x + area.width, zero + app_doc_crisp(b, 1.0f)},
                    theme->border_strong, 0.0f);
        bool lines = chart->kind == APP_CHART_LINES;
        f32 slot = lines && chart->label_count > 1 ? area.width / (f32) (chart->label_count - 1u)
                                                   : area.width / (f32) chart->label_count;
        app_chart_labels(b, ops, chart, centers, slot, app_doc_round(bottom + app_doc_px(b, 20.0f)),
                         lines);
        height = bottom + app_doc_px(b, 30.0f);
    } else if (chart->kind == APP_CHART_HBARS) {
        height = app_chart_hbars(b, ops, chart, width, top);
    } else if (chart->kind == APP_CHART_RADAR) {
        height = top + app_chart_radar(b, ops, chart, width, top,
                                       available_height); // a legenda: no cabeçalho
    } else {
        height = top + app_chart_round(b, ops, chart, width, top, chart->kind == APP_CHART_DONUT);
    }
    return height;
}
