// Cache e interação dos gráficos fora de um documento. Usa a mesma composição e o mesmo pintor
// das notas; rolar não rasteriza caminhos nem recompõe texto.
struct App_ChartCache {
    App_ChartCache *next;
    UI_Id id;
    Arena *arena;
    u64 hash;
    i32 width, height;
    f32 scale;
    bool dark;
    App_Doc doc;
    u32 selected;
};

static u64 app_chart_hash(const App_Chart *chart)
{
    u64 hash =
        hash_u64((u64) chart->kind | (u64) chart->dashboard << 8u | (u64) chart->embedded << 9u |
                 (u64) chart->mini << 10u | (u64) chart->sort << 11u);
    const Str8 texts[] = {chart->title, chart->subtitle, chart->note, chart->prefix, chart->suffix};
    for (u32 i = 0; i < ARRAY_COUNT(texts); i++) {
        hash = hash_str8(texts[i], hash);
    }
    hash = hash_u64(hash ^ chart->label_count ^ (u64) chart->series_count << 32u);
    hash = hash_bytes(&chart->max, sizeof(chart->max), hash);
    hash = hash_bytes(&chart->min, sizeof(chart->min), hash);
    hash = hash_u64(hash ^ (u64) chart->has_max ^ (u64) chart->has_min << 1u ^
                    (u64) (u32) chart->decimals << 16u ^ (u64) chart->highlight << 32u);
    for (u32 i = 0; i < chart->label_count; i++) {
        hash = hash_str8(chart->labels[i], hash);
        hash = hash_str8(chart->labels_detail[i], hash);
        hash = hash_u64(hash ^ chart->label_colors[i]);
    }
    for (u32 i = 0; i < chart->series_count; i++) {
        const App_ChartSeries *series = &chart->series[i];
        hash = hash_str8(series->name, hash);
        hash = hash_bytes(series->values, sizeof(f64) * chart->label_count, hash);
        for (u32 j = 0; j < chart->label_count; j++) {
            hash = hash_str8(series->details[j], hash);
        }
        hash = hash_u64(hash ^ series->missing ^ series->color ^ (u64) series->dashed << 32u ^
                        (u64) series->marker << 40u);
    }
    return hash;
}

static void app_chart_close_all(App *app)
{
    for (App_ChartCache *cache = app->charts; cache != nullptr; cache = cache->next) {
        arena_destroy(cache->arena);
    }
}

// O cache do desenho `id` (criado na primeira vez; vive até o app fechar).
static App_ChartCache *app_chart_cache(App *app, UI_Id id)
{
    App_ChartCache *cache = app->charts;
    while (cache != nullptr && cache->id != id) {
        cache = cache->next;
    }
    if (cache == nullptr) {
        cache = PUSH_STRUCT(app->arena, App_ChartCache);
        cache->id = id;
        cache->arena = arena_create(0);
        cache->next = app->charts;
        app->charts = cache;
    }
    return cache;
}

// Solta o cache do desenho `id`, se houver, devolvendo a memória dele (um pedido depois compõe de
// novo). O nó da lista fica em app->arena (poucos bytes): só para o que não volta, como a abertura.
static void app_chart_drop(App *app, UI_Id id)
{
    for (App_ChartCache **link = &app->charts; *link != nullptr; link = &(*link)->next) {
        if ((*link)->id == id) {
            App_ChartCache *cache = *link;
            *link = cache->next;
            arena_destroy(cache->arena);
            return;
        }
    }
}

// Uma pintura de tela: as operações (caixas, rótulos, máscaras) numa folha de `width` × `height`
// px, a partir de `data` (que só precisa viver durante a chamada).
typedef void App_CanvasPaint(App_DocBuild *b, App_DocOps *ops, f32 width, f32 height,
                             const void *data);

// Compõe `paint` no cache, se o conteúdo (`hash`), o tamanho, a escala ou o tema mudaram.
static void app_canvas_compose(App *app, App_ChartCache *cache, i32 width, i32 height, u64 hash,
                               App_CanvasPaint *paint, const void *data)
{
    if (cache->hash == hash && cache->width == width && cache->height == height &&
        cache->scale == app->scale && cache->dark == app->theme->dark &&
        cache->doc.layout.root != nullptr) {
        return;
    }
    arena_clear(cache->arena);
    cache->doc = (App_Doc) {.app = app, .composed = true};
    App_DocBuild b = {.app = app,
                      .doc = &cache->doc,
                      .arena = cache->arena,
                      .theme = app->theme,
                      .scale = app->scale,
                      .layout = &cache->doc.layout};
    App_DocBox *box = app_doc_new_box(&b, APP_DOC_LEAF, 0.0f, (f32) width);
    App_DocOps ops = {0};
    paint(&b, &ops, (f32) width, (f32) height, data);
    box->height = (f32) height;
    app_doc_set_ops(box, &ops);
    box->shown = 1.0f;
    cache->doc.layout.root = box;
    cache->hash = hash;
    cache->width = width;
    cache->height = height;
    cache->scale = app->scale;
    cache->dark = app->theme->dark;
}

// Uma tela de desenho como app_canvas, com o nó e o cache separados: `node` (0 = anônimo) com os
// `flags` do nó além de UI_NODE_ABSOLUTE, e o cache `cache_id`, que vários nós com o mesmo desenho
// dividem (a estrela dos avatares do assistente: um cache, não um por resposta). Sem
// UI_NODE_CLICKABLE, o desenho deixa o clique passar para quem está embaixo.
static void app_canvas_node(App *app, UI_Id node, UI_Id cache_id, u32 flags, u64 hash, f32 x, f32 y,
                            f32 width, f32 height, App_CanvasPaint *paint, const void *data)
{
    App_ChartCache *cache = app_chart_cache(app, cache_id);
    i32 w = MAX(1, f32_round_to_i32(width * app->scale));
    i32 h = MAX(1, f32_round_to_i32(height * app->scale));
    app_canvas_compose(app, cache, w, h, hash, paint, data);
    UI_Style style = app_place(x, y, width, height);
    UI_NODE(app->ui, node, UI_NODE_ABSOLUTE | flags, &style)
    {
        ui_node_paint(app->ui, app_doc_paint, &cache->doc);
    }
}

// ---- A borda tracejada --------------------------------------------------------------------------

typedef struct App_Dashed {
    f32 radius; // dp
    Color color;
} App_Dashed;

// A borda tracejada de uma caixa de cantos redondos (a área do PDF de Configurações, o que o agente
// ainda vai preparar no Cronograma): traços de pontas redondas ao longo do contorno inteiro, cantos
// incluídos, num passo que fecha certo a volta.
static void app_dashed_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const App_Dashed *d = data;
    f32 line = app_doc_px(b, 1.2f);
    f32 inset = line * 0.5f + 0.5f;
    f32 r = MIN(app_doc_px(b, d->radius), MIN(w, h) * 0.5f - inset);
    // O contorno: os quatro cantos (de 8 passos cada), em sentido horário a partir do de cima à
    // direita; os lados são as ligações entre eles.
    V2 corners[4] = {v2(w - inset - r, inset + r), v2(w - inset - r, h - inset - r),
                     v2(inset + r, h - inset - r), v2(inset + r, inset + r)};
    V2 points[4 * 9];
    u32 n = 0;
    for (u32 c = 0; c < 4; c++) {
        for (u32 k = 0; k <= 8; k++) {
            points[n++] = app_chart_polar(corners[c], r, 0.25f * (f32) c + 0.25f * (f32) k / 8.0f);
        }
    }
    f32 total = 0.0f;
    for (u32 i = 0; i < n; i++) {
        V2 e = v2_sub(points[(i + 1u) % n], points[i]);
        total += sqrtf(e.x * e.x + e.y * e.y);
    }
    u32 periods = MAX(1u, (u32) (total / app_doc_px(b, 11.0f) + 0.5f));
    f32 period = total / (f32) periods;
    f32 on = period * 0.55f;
    TempArena scratch = scratch_begin(&b->arena, 1);
    Raster_Path path = {0};
    raster_path_begin(&path, scratch.arena, 0.0f);
    f32 at = 0.0f; // o caminho já percorrido
    for (u32 i = 0; i < n; i++) {
        V2 a = points[i];
        V2 e = v2_sub(points[(i + 1u) % n], a);
        f32 len = sqrtf(e.x * e.x + e.y * e.y);
        f32 s = 0.0f;
        while (len > 0.0f && s < len) {
            // O resto da divisão sem o fmodf: o símbolo dele pede a glibc 2.38, e a mínima é
            // a 2.34.
            f32 phase = at + s - floorf((at + s) / period) * period;
            bool drawn = phase < on;
            f32 end = MIN(len, s + MAX(drawn ? on - phase : period - phase, 0.01f));
            if (drawn) {
                V2 piece[2] = {v2_add(a, v2_scale(e, s / len)), v2_add(a, v2_scale(e, end / len))};
                app_chart_stroke(&path, v2(0.0f, 0.0f), piece, 2, line, false);
            }
            s = end;
        }
        at += len;
    }
    app_chart_mask(b, ops, &path, (Rect) {0.0f, 0.0f, w, h}, d->color);
    scratch_end(scratch);
}

// A borda tracejada de uma caixa de `width` × `height` dp em (x, y) do nó atual, de cantos `radius`
// dp, pintada do cache `cache` (as caixas de mesmo tamanho e cor dividem um), sem receber o mouse.
static void app_dashed_box(App *app, UI_Id cache, f32 x, f32 y, f32 width, f32 height, f32 radius,
                           Color color)
{
    App_Dashed dashed = {.radius = radius, .color = color};
    app_canvas_node(app, 0, cache, 0, hash_u64((u64) color ^ ((u64) (radius * 16.0f) << 32u)), x, y,
                    width, height, app_dashed_paint, &dashed);
}

// Uma tela de desenho de `width` × `height` dp no nó atual, em (x, y), pintada do cache: rolar a
// página não rasteriza caminhos nem recompõe texto. O nó `id` recebe o ponteiro (as dicas de quem
// chama) com a seta (um desenho não é botão), e não entra na ordem do Tab.
static void app_canvas(App *app, UI_Id id, u64 hash, f32 x, f32 y, f32 width, f32 height,
                       App_CanvasPaint *paint, const void *data)
{
    app_canvas_node(app, id, id, UI_NODE_CLICKABLE | UI_NODE_ARROW, hash, x, y, width, height,
                    paint, data);
}

static void app_chart_cache_compose(App *app, App_ChartCache *cache, const App_Chart *chart,
                                    i32 width, i32 height, u64 hash)
{
    arena_clear(cache->arena);
    cache->doc = (App_Doc) {.app = app, .composed = true};
    App_DocBuild b = {.app = app,
                      .doc = &cache->doc,
                      .arena = cache->arena,
                      .theme = app->theme,
                      .scale = app->scale,
                      .layout = &cache->doc.layout};
    App_DocBox *box = app_doc_new_box(&b, APP_DOC_LEAF, 0.0f, (f32) width);
    App_DocOps ops = {0};
    app_chart_plot(&b, &ops, chart, (f32) width, 0.0f, (f32) height);
    box->height = (f32) height;
    app_doc_set_ops(box, &ops);
    box->shown = 1.0f;
    cache->doc.layout.root = box;
    cache->hash = hash;
    cache->width = width;
    cache->height = height;
    cache->scale = app->scale;
    cache->dark = app->theme->dark;
}

// A altura do cabeçalho de um gráfico de tela (com título e subtítulo): o cabeçalho de seção
// (título + divisória) e a linha do subtítulo.
static constexpr f32 APP_CHART_HEAD = 72.0f;

// Um alvo por gráfico; ←/→ percorrem categorias e a dica é a alternativa textual dos valores. Sem
// fundo, sem borda: o gráfico vive na página (com `dashboard` sem `embedded`, ele abre com o
// título como seção). Os dados só precisam viver até o fim desta chamada: o cache guarda glifos e
// máscaras próprios. Hoje nenhuma tela a usa (a Evolução desenha os seus em app_canvas); os
// testes do compositor (o mesmo das notas) passam por ela.
[[maybe_unused]] static void app_chart_view(App *app, UI_Id id, const App_Chart *chart, f32 width,
                                            f32 height)
{
    App_ChartCache *cache = app_chart_cache(app, id);
    bool titled = chart->dashboard && !chart->embedded && !chart->mini;
    f32 head = titled ? APP_CHART_HEAD : 0.0f;
    f32 inner_height = MAX(1.0f, height - head - (chart->mini ? 0.0f : 12.0f));
    i32 w = MAX(1, f32_round_to_i32(width * app->scale));
    i32 h = MAX(1, f32_round_to_i32(inner_height * app->scale));
    u64 hash = app_chart_hash(chart);
    if (cache->hash != hash || cache->width != w || cache->height != h ||
        cache->scale != app->scale || cache->dark != app->theme->dark) {
        app_chart_cache_compose(app, cache, chart, w, h, hash);
    }
    UI_Style style = {.width = ui_fixed(width),
                      .height = ui_fixed(height),
                      .radius = ui_corners_all(APP_ROW_RADIUS),
                      .focus_ring = {.inside = true, .radius = APP_ROW_RADIUS}};
    UI_NODE(app->ui, id, UI_NODE_FOCUSABLE | UI_NODE_CLICKABLE | UI_NODE_ARROW | UI_NODE_HOME_END,
            &style)
    {
        ui_semantic(app->ui,
                    &(UI_Semantic) {.role = UI_ROLE_IMAGE,
                                    .name = chart->title.len > 0 ? chart->title : S8("Gráfico"),
                                    .description = chart->subtitle});
        if (titled) {
            UI_Style section = app_place(0.0f, 0.0f, width, APP_SECTION_HEAD);
            UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &section)
            {
                app_section_header(app, width, chart->title, (Str8) {0});
            }
            app_text_box(app, chart->subtitle, &app->text.row_meta, 0.0f, APP_SECTION_HEAD + 20.0f,
                         width, UI_ALIGN_START);
        }
        UI_Style plot = {.width = ui_fixed(width),
                         .height = ui_fixed(inner_height),
                         .float_offset = {0.0f, head}};
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &plot)
        {
            ui_node_paint(app->ui, app_doc_paint, &cache->doc);
        }
        app_chart_inspect(app, id, chart, &cache->selected, width, 0.0f, head, inner_height);
    }
}
