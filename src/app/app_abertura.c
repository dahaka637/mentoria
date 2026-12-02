// app_abertura.c — a abertura do MentorIA (docs/design-visual.md, "Abertura"): numa janela sem
// moldura, antes da janela do app, a marca, o nome, a frase e a barra do carregamento real (a
// plataforma diz a etapa e quanto já foi; docs/arquitetura.md, "Abertura"). Sempre no tema escuro,
// na paleta do app: o grafite frio do fundo, os dois feixes de luz nos cantos no cinza do brilho e
// a marca d'água à direita, em cinza, desenhados uma vez por tamanho; o verde só na marca, no "IA"
// (como no menu), na barra e no anel. A marca entra crescendo e aparecendo.

// O fundo da abertura em `out`: o degradê do grafite (o `bg` do tema escuro em cima, mais fundo
// embaixo, como o fundo do app), os feixes de luz (em cima à esquerda e embaixo à direita) e um
// brilho largo atrás da marca, no cinza do brilho do app (o traço, o mesmo tom mais
// claro). Só + − × ÷ e sqrt (o mesmo quadro no Windows).
static void app_splash_paint_ground(Bitmap out)
{
    const App_Theme *t = &APP_PALETTE_DARK;
    f32 page[3], halo[3], core[3];
    for (u32 k = 0; k < 3; k++) {
        u32 shift = 16u - 8u * k;
        page[k] = (f32) ((t->bg >> shift) & 255u);
        halo[k] = (f32) ((t->glow >> shift) & 255u);
        core[k] = halo[k] + (255.0f - halo[k]) * 0.35f; // o brilho, clareado
    }
    f32 w = (f32) out.width;
    f32 h = (f32) out.height;
    for (i32 y = 0; y < out.height; y++) {
        f32 v = ((f32) y + 0.5f) / h;
        u32 *row = out.pixels + (u64) y * (u64) out.stride;
        for (i32 x = 0; x < out.width; x++) {
            f32 u = ((f32) x + 0.5f) / w;
            f32 px = u * w / h; // em alturas
            // O tom: o grafite do app, que escurece para baixo (a 62% no pé, como o fundo).
            f32 deep = 0.62f + 0.38f * (1.0f - v);
            // Os feixes: curvas de luz com o traço fino e o halo, que somem para dentro.
            f32 top = 0.58f - 2.6f * u + 1.6f * u * u; // corta o canto de cima, à esquerda
            f32 bottom =
                0.62f + 1.15f * (1.0f - u) - 0.4f * (1.0f - u) * (1.0f - u); // e o de baixo
            f32 da = (v - top) * 18.0f;
            f32 db = (v - bottom) * 18.0f;
            f32 fade_a = f32_clamp(1.0f - u * 3.2f, 0.0f, 1.0f);
            f32 fade_b = f32_clamp((u - 0.58f) * 3.0f, 0.0f, 1.0f);
            // O traço fino e o halo dele, no cinza do brilho, mais calmos que os verdes de antes.
            f32 sharp_a = fade_a * 0.55f / (1.0f + 900.0f * da * da);
            f32 sharp_b = fade_b * 0.55f / (1.0f + 900.0f * db * db);
            f32 soft_a = fade_a * 0.16f / (1.0f + 12.0f * da * da);
            f32 soft_b = fade_b * 0.16f / (1.0f + 12.0f * db * db);
            // O brilho atrás da marca.
            f32 cx = px - 0.5f * w / h;
            f32 cy = v - 0.30f;
            f32 q = (cx * cx + cy * cy) / 0.09f;
            f32 glow = 0.09f / (1.0f + q * q);
            u32 pixel = 0xFF000000u;
            for (u32 k = 0; k < 3; k++) {
                f32 value = page[k] * deep + (soft_a + soft_b + glow) * halo[k] +
                            (sharp_a + sharp_b) * core[k];
                pixel |= (u32) (f32_clamp(value, 0.0f, 255.0f) + 0.5f) << (16u - 8u * k);
            }
            row[x] = pixel;
        }
    }
}

// O anel da etapa: um círculo apagado e um arco no verde da barra que gira (`turn` em voltas).
typedef struct App_SplashRing {
    f32 turn;
} App_SplashRing;

static void app_splash_ring_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const App_SplashRing *ring = data;
    TempArena scratch = scratch_begin(&b->arena, 1);
    V2 c = v2(w * 0.5f, h * 0.5f);
    f32 r = MIN(w, h) * 0.5f - app_doc_px(b, 2.0f);
    f32 stroke = app_doc_px(b, 2.0f);
    Rect sheet = {0.0f, 0.0f, w, h};
    for (u32 layer = 0; layer < 2; layer++) {
        Raster_Path path = {0};
        raster_path_begin(&path, scratch.arena, 0.0f);
        V2 points[33];
        u32 n = layer == 0 ? 32u : 10u;
        for (u32 k = 0; k <= n; k++) {
            f32 t = layer == 0 ? (f32) k / (f32) n : ring->turn + 0.28f * (f32) k / (f32) n;
            points[k] = app_chart_polar(c, r, t);
        }
        app_chart_stroke(&path, v2(0.0f, 0.0f), points, layer == 0 ? n : n + 1u, stroke,
                         layer == 0);
        Color green = APP_PALETTE_DARK.accent;
        app_chart_mask(b, ops, &path, sheet, layer == 0 ? app_alpha(green, 0.16f) : green);
    }
    scratch_end(scratch);
}

// Os desenhos da abertura (a marca d'água, a marca e o anel) têm ids fora da árvore do quadro:
// app_splash_end os acha para soltar.
static const Str8 APP_SPLASH_CANVASES[] = {APP_STR8_INIT("abertura-marca-dagua"),
                                           APP_STR8_INIT("abertura-marca"),
                                           APP_STR8_INIT("abertura-anel")};

static UI_Id app_splash_canvas_id(u32 index)
{
    return ui_id_in(0x4142455254555241ull, APP_SPLASH_CANVASES[index]); // "ABERTURA"
}

// A cena, no nó atual, que ocupa a janela (`width` × `height` dp). `shown`: a entrada (0 a 1).
static void app_splash_scene(App *app, const App_SplashInput *in, f32 width, f32 height, f32 shown)
{
    // A marca d'água: a marca grande, quase apagada, saindo pela direita.
    f32 mark = height * 0.86f;
    app_logo_watermark(app, app_splash_canvas_id(0), width - mark * 0.78f, height * 0.04f, mark,
                       0.04f);
    // A marca: cresce de 88% a 100% enquanto aparece.
    f32 grow = 0.88f + 0.12f * shown;
    f32 logo = 156.0f * grow;
    app_logo_view(app, app_splash_canvas_id(1), (width - logo) * 0.5f,
                  58.0f + (156.0f - logo) * 0.5f, logo, true, 1.0f);
    // O nome: "Mentor" no texto e "IA" no verde da marca, como no menu.
    const App_Theme *t = app->theme;
    UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_HERO, t->text);
    UI_TextStyle ia = app_text_style(app->fonts.semibold, APP_TYPE_HERO, t->accent);
    f32 name_w = app_measure(&name, S8("Mentor")) + app_measure(&ia, S8("IA"));
    f32 name_x = (width - name_w) * 0.5f;
    app_text_fit(app, S8("Mentor"), &name, name_x, 278.0f);
    app_text_fit(app, S8("IA"), &ia, name_x + app_measure(&name, S8("Mentor")), 278.0f);
    // A frase em duas linhas, com os traços dos lados da primeira (neutros, um pouco abaixo do
    // texto).
    UI_TextStyle tagline =
        app_text_style(app->fonts.regular, 17.0f, color_mix(t->text_muted, t->text, 0.45f));
    Str8 line1 = S8("Seu agente inteligente de preparação");
    Str8 line2 = S8("para concursos públicos.");
    app_text_box(app, line1, &tagline, 0.0f, 318.0f, width, UI_ALIGN_CENTER);
    app_text_box(app, line2, &tagline, 0.0f, 342.0f, width, UI_ALIGN_CENTER);
    f32 half = app_measure(&tagline, line1) * 0.5f;
    for (u32 side = 0; side < 2; side++) {
        f32 x = side == 0 ? width * 0.5f - half - 66.0f : width * 0.5f + half + 22.0f;
        app_rect(app, x, 312.0f, 44.0f, 2.0f, app_alpha(t->text_muted, 0.45f), 1.0f);
    }
    // A barra, a porcentagem e a etapa.
    constexpr f32 BAR_W = 400.0f;
    f32 bar_x = (width - BAR_W) * 0.5f;
    f32 bar_y = 396.0f;
    f32 progress = f32_clamp(in->progress, 0.0f, 1.0f);
    app_rect(app, bar_x, bar_y, BAR_W, 8.0f, APP_RGB_ALPHA(0xFFFFFFu, 8), 4.0f);
    if (progress > 0.0f) {
        // O feito na proporção certa (o mínimo de 8 dp mostrava 2% em qualquer começo) e a ponta
        // mais clara nos últimos 20 dp, crescendo em degraus até ela (a metade clara parecia uma
        // segunda medida).
        f32 fill = BAR_W * progress;
        app_rect(app, bar_x, bar_y, fill, 8.0f, t->accent, MIN(4.0f, fill * 0.5f));
        f32 tip = MIN(20.0f, fill);
        for (u32 k = 0; k < 4; k++) {
            f32 w = tip * (f32) (4u - k) / 4.0f;
            app_rect(app, bar_x + fill - w, bar_y, w, 8.0f, app_alpha(t->text, 0.07f),
                     MIN(4.0f, w * 0.5f));
        }
    }
    // A porcentagem truncada: 100% só com tudo feito (arredondada, dizia 100% antes).
    UI_TextStyle percent = app_text_style(app->fonts.medium, 15.0f, t->text);
    app_text_fit(app, str8_fmt(app->frame_arena, "%u%%", (u32) floorf(progress * 100.0f)), &percent,
                 bar_x + BAR_W + 16.0f, bar_y + 9.0f);
    // A etapa começa na borda da barra, com o anel no mesmo lugar em todas (centrada, ela andava
    // para os lados a cada texto). Com reduzir movimento, o anel fica parado.
    UI_TextStyle status =
        app_text_style(app->fonts.regular, 14.5f, color_mix(t->text_muted, t->text, 0.25f));
    f32 ring = 18.0f;
    f32 status_x = bar_x;
    f32 seconds = (f32) (in->time_us - MIN(in->time_us, in->start_us)) / 1e6f;
    App_SplashRing spin = {
        .turn = app->state.reduce_motion ? 0.0f : (f32) ((u32) (seconds * 48.0f) % 48u) / 48.0f};
    app_canvas(app, app_splash_canvas_id(2), (u64) (spin.turn * 48.0f), status_x, bar_y + 30.0f,
               ring, ring, app_splash_ring_paint, &spin);
    app_text_fit(app, in->status, &status, status_x + ring + 12.0f, bar_y + 44.0f);
    (void) height;
}

Str8 app_splash_label(u32 stage, u32 step, bool has_db)
{
    switch (stage) {
    case 0:
        return S8("Abrindo o banco de dados…");
    case 1:
        return S8("Carregando o edital e as preferências…");
    case 2:
        return S8("Desenhando a janela…");
    case 3:
        return app_prepare_label(MIN(step, app_prepare_steps() - 1u));
    default:
        // Sem banco, o app abre para dizer o que houve: "Pronto" prometeria o conteúdo.
        return has_db ? S8("Pronto") : S8("Abrindo sem o banco de dados");
    }
}

void app_splash_frame(App *app, const App_SplashInput *input, Bitmap target)
{
    ASSERT(app != nullptr && input != nullptr);
    arena_clear(app->frame_arena);
    if (target.width <= 0 || target.height <= 0) {
        return;
    }
    app->theme = &APP_PALETTE_DARK;
    f32 scale =
        input->display_scale > 0.0f && input->display_scale < 8.0f ? input->display_scale : 1.0f;
    app->scale = scale;
    app->width = target.width;
    app->height = target.height;
    f32 width = (f32) target.width / scale;
    f32 height = (f32) target.height / scale;
    app->layout = app_layout_compute(width, height, false);
    app->text = app_text_styles(&app->fonts, app->theme, false);
    // O fundo, desenhado uma vez por tamanho.
    App_Backdrop *b = &app->backdrop;
    if (b->splash_arena == nullptr) {
        b->splash_arena = arena_create(0);
    }
    if (b->splash.pixels == nullptr || b->splash.width != target.width ||
        b->splash.height != target.height) {
        arena_clear(b->splash_arena);
        b->splash = (Bitmap) {
            .pixels =
                PUSH_ARRAY_NO_ZERO(b->splash_arena, u32, (u64) target.width * (u64) target.height),
            .width = target.width,
            .height = target.height,
            .stride = target.width,
        };
        app_splash_paint_ground(b->splash);
    }
    R_Frame *render = r_begin(app->frame_arena, target, app->theme->bg);
    r_image(render, 0, 0, b->splash, (R_Corners) {0}, true);
    // A entrada: aparece e sobe 6 dp em 350 ms, com a curva que desacelera no fim; com reduzir
    // movimento (quando as preferências já foram lidas), já assentada.
    f32 t = f32_clamp((f32) (input->time_us - MIN(input->time_us, input->start_us)) / 350000.0f,
                      0.0f, 1.0f);
    t = app->state.reduce_motion ? 1.0f : t;
    f32 shown = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    Input none = {0};
    UI_FrameParams params = {
        .arena = app->frame_arena,
        .font_cache = app->font_cache,
        .width = target.width,
        .height = target.height,
        .scale = scale,
        .input = &none,
        .time_us = input->time_us,
        .reduce_motion = true,
        .focus_ring = app->theme->info,
        .scrollbar = app->theme->scrollbar,
        .scrollbar_active = app->theme->scrollbar_active,
    };
    ui_begin(app->ui, &params);
    UI_Style root = {
        .width = ui_fixed(width),
        .height = ui_fixed(height),
        .fade = 1.0f - shown,
        .translate = {0.0f, 6.0f * (1.0f - shown)},
    };
    UI_NODE(app->ui, ui_id(app->ui, S8("abertura")), 0, &root)
    {
        app_splash_scene(app, input, width, height, shown);
    }
    UI_FrameResult result = {0};
    ui_end(app->ui, render, &result);
    (void) r_end(render);
}

void app_splash_end(App *app)
{
    ASSERT(app != nullptr);
    App_Backdrop *b = &app->backdrop;
    arena_destroy(b->splash_arena);
    b->splash_arena = nullptr;
    b->splash = (Bitmap) {0};
    for (u32 i = 0; i < ARRAY_COUNT(APP_SPLASH_CANVASES); i++) {
        app_chart_drop(app, app_splash_canvas_id(i));
    }
}
