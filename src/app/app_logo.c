// app_logo.c — a marca do MentorIA (docs/design-visual.md, "Marca"): o arco, a estrela de quatro
// pontas, o "M" e o livro aberto, em verde com degradê do menta claro (em cima) ao verde (embaixo)
// e um contorno escuro fino. Desenhada pelo app, numa prancheta de 256 × 256 unidades: a mesma arte
// nítida do ícone de 16 px à abertura, sem arquivo de imagem. Pintada por app_canvas
// (app_logo_view) e, para os ícones da janela e do .exe, pelo headless (--icone).

#define APP_LOGO_UNITS  256.0f
#define APP_LOGO_POINTS 128u

typedef struct App_LogoStyle {
    bool glow;   // o brilho atrás da estrela (fora dos ícones pequenos)
    f32 opacity; // 1 = a marca; menos = a marca d'água da abertura
    bool mono;   // em cinza, pela luminância de cada cor (a marca d'água: sem o verde no fundo)
} App_LogoStyle;

// Um contorno em unidades da prancheta.
typedef struct App_LogoPen {
    V2 points[APP_LOGO_POINTS];
    u32 count;
} App_LogoPen;

static void app_logo_move(App_LogoPen *p, f32 x, f32 y)
{
    p->points[0] = v2(x, y);
    p->count = 1;
}

static void app_logo_line(App_LogoPen *p, f32 x, f32 y)
{
    ASSERT(p->count > 0 && p->count < APP_LOGO_POINTS);
    p->points[p->count++] = v2(x, y);
}

static void app_logo_quad(App_LogoPen *p, f32 cx, f32 cy, f32 x, f32 y)
{
    ASSERT(p->count > 0);
    V2 a = p->points[p->count - 1u];
    constexpr u32 STEPS = 12u;
    for (u32 i = 1; i <= STEPS; i++) {
        f32 t = (f32) i / (f32) STEPS;
        f32 u = 1.0f - t;
        app_logo_line(p, u * u * a.x + 2.0f * u * t * cx + t * t * x,
                      u * u * a.y + 2.0f * u * t * cy + t * t * y);
    }
}

// A folha: a escala (px por unidade) e a origem, a arena dos desenhos e o rascunho dos caminhos.
typedef struct App_LogoSheet {
    App_DocBuild *b;
    App_DocOps *ops;
    f32 unit;
    V2 at;
    f32 w, h;
    f32 opacity;
    bool mono;
    Arena *scratch;
} App_LogoSheet;

static V2 app_logo_px(const App_LogoSheet *s, V2 p)
{
    return v2(s->at.x + p.x * s->unit, s->at.y + p.y * s->unit);
}

// A cobertura do contorno fechado `pen` na folha inteira (na arena do desenho).
static u8 *app_logo_cover(App_LogoSheet *s, const App_LogoPen *pen)
{
    Raster_Path path = {0};
    raster_path_begin(&path, s->scratch, 0.0f);
    V2 px[APP_LOGO_POINTS];
    for (u32 i = 0; i < pen->count; i++) {
        px[i] = app_logo_px(s, pen->points[i]);
    }
    app_chart_polygon(&path, v2(0.0f, 0.0f), px, pen->count);
    i32 w = (i32) s->w;
    i32 h = (i32) s->h;
    u8 *coverage = PUSH_ARRAY(s->b->arena, u8, (u64) w * (u64) h);
    raster_fill(&path, coverage, w, h, w);
    return coverage;
}

static void app_logo_mask(App_LogoSheet *s, const u8 *coverage, Color color)
{
    App_DocOp *op = app_doc_op(s->b->arena, s->ops, APP_DOC_OP_MASK);
    op->rect = (Rect) {0.0f, 0.0f, s->w, s->h};
    if (s->mono) {
        f32 y = 0.2126f * (f32) ((color >> 16u) & 255u) + 0.7152f * (f32) ((color >> 8u) & 255u) +
                0.0722f * (f32) (color & 255u);
        u32 g = (u32) (y + 0.5f);
        color = (color & 0xFF000000u) | g << 16u | g << 8u | g;
    }
    op->color = app_alpha(color, s->opacity);
    op->mask.coverage = coverage;
    op->mask.width = (i32) s->w;
    op->mask.height = (i32) s->h;
}

// O contorno `pen` cheio: o traço escuro por fora (`outline` unidades, 0 = nenhum) e o degradê de
// `top` (na altura `y0`) a `bottom` (em `y1`).
static void app_logo_fill(App_LogoSheet *s, const App_LogoPen *pen, f32 outline, Color top,
                          Color bottom, f32 y0, f32 y1)
{
    if (outline > 0.0f) {
        Raster_Path path = {0};
        raster_path_begin(&path, s->scratch, 0.0f);
        V2 px[APP_LOGO_POINTS];
        for (u32 i = 0; i < pen->count; i++) {
            px[i] = app_logo_px(s, pen->points[i]);
        }
        app_chart_stroke(&path, v2(0.0f, 0.0f), px, pen->count, 2.0f * outline * s->unit, true);
        i32 w = (i32) s->w;
        i32 h = (i32) s->h;
        u8 *ring = PUSH_ARRAY(s->b->arena, u8, (u64) w * (u64) h);
        raster_fill(&path, ring, w, h, w);
        app_logo_mask(s, ring, APP_RGB(0x0B4A28u));
    }
    u8 *coverage = app_logo_cover(s, pen);
    app_logo_mask(s, coverage, bottom);
    // O degradê: a cor de cima por cima da de baixo, com a cobertura caindo na altura.
    i32 w = (i32) s->w;
    i32 h = (i32) s->h;
    u8 *upper = PUSH_ARRAY_NO_ZERO(s->b->arena, u8, (u64) w * (u64) h);
    f32 py0 = s->at.y + y0 * s->unit;
    f32 py1 = s->at.y + y1 * s->unit;
    for (i32 y = 0; y < h; y++) {
        f32 t = f32_clamp(((f32) y + 0.5f - py0) / MAX(py1 - py0, 1.0f), 0.0f, 1.0f);
        f32 k = 1.0f - t;
        for (i32 x = 0; x < w; x++) {
            u64 i = (u64) y * (u64) w + (u64) x;
            upper[i] = (u8) ((f32) coverage[i] * k + 0.5f);
        }
    }
    app_logo_mask(s, upper, top);
}

// Um brilho redondo em `c` (unidades), de raio `r`, com `strength` no centro.
static void app_logo_glow(App_LogoSheet *s, V2 c, f32 r, f32 strength, Color color)
{
    i32 w = (i32) s->w;
    i32 h = (i32) s->h;
    u8 *coverage = PUSH_ARRAY_NO_ZERO(s->b->arena, u8, (u64) w * (u64) h);
    V2 pc = app_logo_px(s, c);
    f32 pr = r * s->unit;
    for (i32 y = 0; y < h; y++) {
        f32 dy = ((f32) y + 0.5f - pc.y) / pr;
        for (i32 x = 0; x < w; x++) {
            f32 dx = ((f32) x + 0.5f - pc.x) / pr;
            f32 q = dx * dx + dy * dy;
            f32 k = q < 1.0f ? (1.0f - q) * (1.0f - q) : 0.0f;
            coverage[(u64) y * (u64) w + (u64) x] = (u8) (255.0f * strength * k + 0.5f);
        }
    }
    app_logo_mask(s, coverage, color);
}

// A marca na folha de `w` × `h` px, centrada e do maior tamanho que cabe.
static void app_logo_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const App_LogoStyle *style = data;
    TempArena scratch = scratch_begin(&b->arena, 1);
    f32 side = MIN(w, h);
    App_LogoSheet s = {
        .b = b,
        .ops = ops,
        .unit = side / APP_LOGO_UNITS,
        .at = v2((w - side) * 0.5f, (h - side) * 0.5f),
        .w = w,
        .h = h,
        .opacity = style->opacity,
        .mono = style->mono,
        .scratch = scratch.arena,
    };
    // O contorno some nos tamanhos pequenos (viraria borrão); em cima de 48 px, 1,1 unidade.
    f32 outline = side >= 48.0f ? 1.1f : 0.0f;
    Color mint = APP_RGB(0xC9FBDCu);
    Color green = APP_RGB(0x2BD677u);
    Color deep = APP_RGB(0x16A957u);
    if (style->glow) {
        app_logo_glow(&s, v2(128.0f, 66.0f), 58.0f, 0.32f, APP_RGB(0x3BEA8Au));
    }

    // O arco: um traço grosso de pontas redondas, do canto esquerdo ao direito do "M".
    {
        Raster_Path path = {0};
        raster_path_begin(&path, s.scratch, 0.0f);
        V2 px[49];
        u32 n = 0;
        for (u32 k = 0; k <= 48; k++) {
            // De −62° a +62° em volta do topo, no círculo de centro (128, 101) e raio 78.
            f32 turns = -0.172f + 0.344f * (f32) k / 48.0f;
            px[n++] = app_logo_px(&s, app_chart_polar(v2(128.0f, 101.0f), 78.0f, turns));
        }
        app_chart_stroke(&path, v2(0.0f, 0.0f), px, n, 9.0f * s.unit, false);
        i32 iw = (i32) w;
        i32 ih = (i32) h;
        u8 *coverage = PUSH_ARRAY(b->arena, u8, (u64) iw * (u64) ih);
        raster_fill(&path, coverage, iw, ih, iw);
        app_logo_mask(&s, coverage, APP_RGB(0x2FDC7Fu));
    }

    // A estrela de quatro pontas, de lados côncavos.
    App_LogoPen star;
    app_logo_move(&star, 128.0f, 34.0f);
    app_logo_quad(&star, 133.0f, 59.0f, 158.0f, 64.0f);
    app_logo_quad(&star, 133.0f, 69.0f, 128.0f, 94.0f);
    app_logo_quad(&star, 123.0f, 69.0f, 98.0f, 64.0f);
    app_logo_quad(&star, 123.0f, 59.0f, 128.0f, 34.0f);
    app_logo_fill(&s, &star, outline * 0.8f, APP_RGB(0xF2FFF6u), APP_RGB(0x34E384u), 40.0f, 92.0f);

    // O "M": as duas pernas, o vale do meio e a ponta que desce até o livro.
    App_LogoPen m;
    app_logo_move(&m, 37.0f, 180.0f);
    app_logo_line(&m, 37.0f, 85.0f);
    app_logo_quad(&m, 37.0f, 75.0f, 46.0f, 76.0f);
    app_logo_line(&m, 128.0f, 120.0f);
    app_logo_line(&m, 210.0f, 76.0f);
    app_logo_quad(&m, 219.0f, 75.0f, 219.0f, 85.0f);
    app_logo_line(&m, 219.0f, 180.0f);
    app_logo_line(&m, 190.0f, 180.0f);
    app_logo_line(&m, 190.0f, 118.0f);
    app_logo_quad(&m, 154.0f, 146.0f, 128.0f, 192.0f);
    app_logo_quad(&m, 102.0f, 146.0f, 66.0f, 118.0f);
    app_logo_line(&m, 66.0f, 180.0f);
    app_logo_fill(&s, &m, outline, mint, green, 76.0f, 182.0f);

    // O livro aberto: duas folhas que se encontram no meio, embaixo do "M".
    for (u32 side_index = 0; side_index < 2; side_index++) {
        f32 sign = side_index == 0 ? -1.0f : 1.0f;
        App_LogoPen page;
        app_logo_move(&page, 128.0f - sign * 2.0f, 205.0f);
        app_logo_quad(&page, 128.0f + sign * 46.0f, 182.0f, 128.0f + sign * 100.0f, 184.0f);
        app_logo_quad(&page, 128.0f + sign * 110.0f, 192.0f, 128.0f + sign * 114.0f, 204.0f);
        app_logo_quad(&page, 128.0f + sign * 54.0f, 205.0f, 128.0f, 232.0f);
        app_logo_fill(&s, &page, outline, APP_RGB(0x7FF2B0u), deep, 182.0f, 232.0f);
    }
    scratch_end(scratch);
}

// A marca pintada em `target` (já com o fundo): as operações compostas numa arena própria.
static void app_logo_draw(App *app, Bitmap target, Color ground, bool glow)
{
    Arena *arena = arena_create(0);
    App_Doc doc = {.app = app, .composed = true};
    App_DocBuild b = {.app = app,
                      .doc = &doc,
                      .arena = arena,
                      .theme = &APP_PALETTE_DARK,
                      .scale = 1.0f,
                      .layout = &doc.layout};
    App_DocBox *box = app_doc_new_box(&b, APP_DOC_LEAF, 0.0f, (f32) target.width);
    App_DocOps ops = {0};
    App_LogoStyle style = {.glow = glow, .opacity = 1.0f};
    app_logo_paint(&b, &ops, (f32) target.width, (f32) target.height, &style);
    box->height = (f32) target.height;
    app_doc_set_ops(box, &ops);
    box->shown = 1.0f;
    doc.layout.root = box;
    R_Frame *render = r_begin(arena, target, ground);
    Rect all = {0.0f, 0.0f, (f32) target.width, (f32) target.height};
    app_doc_paint(&doc, render, all, all);
    (void) r_end(render);
    arena_destroy(arena);
}

Bitmap app_logo_bitmap(App *app, Arena *arena, i32 size)
{
    ASSERT(app != nullptr && size > 0 && size <= 4096);
    // A mesma arte sobre preto e sobre branco: a diferença dá o alfa de cada pixel (a mistura do
    // render é linear), e o preto dividido pelo alfa, a cor.
    Bitmap out = {.pixels = PUSH_ARRAY_NO_ZERO(arena, u32, (u64) size * (u64) size),
                  .width = size,
                  .height = size,
                  .stride = size};
    TempArena scratch = scratch_begin(&arena, 1);
    Bitmap black = {.pixels = PUSH_ARRAY_NO_ZERO(scratch.arena, u32, (u64) size * (u64) size),
                    .width = size,
                    .height = size,
                    .stride = size};
    Bitmap white = black;
    white.pixels = PUSH_ARRAY_NO_ZERO(scratch.arena, u32, (u64) size * (u64) size);
    bool glow = size >= 64;
    app_logo_draw(app, black, APP_RGB(0x000000u), glow);
    app_logo_draw(app, white, APP_RGB(0xFFFFFFu), glow);
    for (u64 i = 0; i < (u64) size * (u64) size; i++) {
        u32 k = black.pixels[i];
        u32 w = white.pixels[i];
        // alfa = 255 − (branco − preto), a média dos três canais.
        i32 spread = 0;
        for (u32 c = 0; c < 3; c++) {
            u32 shift = 16u - 8u * c;
            spread += (i32) ((w >> shift) & 255u) - (i32) ((k >> shift) & 255u);
        }
        i32 alpha = CLAMP(255 - (spread + 1) / 3, 0, 255);
        u32 pixel = (u32) alpha << 24u;
        for (u32 c = 0; alpha > 0 && c < 3; c++) {
            u32 shift = 16u - 8u * c;
            i32 value = ((i32) ((k >> shift) & 255u) * 255 + alpha / 2) / alpha;
            pixel |= (u32) CLAMP(value, 0, 255) << shift;
        }
        out.pixels[i] = pixel;
    }
    scratch_end(scratch);
    return out;
}

// A marca num quadrado de `size` dp em (x, y) do nó atual, pintada do cache.
static void app_logo_view(App *app, UI_Id id, f32 x, f32 y, f32 size, bool glow, f32 opacity)
{
    App_LogoStyle style = {.glow = glow, .opacity = opacity};
    u64 hash = 0x4D454E544F52ull ^ (glow ? 1u : 0u) ^ ((u64) (opacity * 1000.0f) << 8u);
    app_canvas(app, id, hash, x, y, size, size, app_logo_paint, &style);
}

// A marca em cinza, quase apagada (`opacity`), num quadrado de `size` dp em (x, y): a marca d'água
// da abertura, que não tinge o fundo de verde.
static void app_logo_watermark(App *app, UI_Id id, f32 x, f32 y, f32 size, f32 opacity)
{
    App_LogoStyle style = {.opacity = opacity, .mono = true};
    u64 hash = 0x57415445524D4Bull ^ ((u64) (opacity * 1000.0f) << 8u); // "WATERMK"
    app_canvas(app, id, hash, x, y, size, size, app_logo_paint, &style);
}
