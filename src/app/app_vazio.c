// app_vazio.c — a cena dos estados vazios (docs/design-visual.md, "Estados vazios"): uma
// ilustração de traço no sálvia da informação, com um halo suave atrás e um brilho no chão, o
// título em Literata, o texto, as ações opcionais e uma régua com um ícone, centrados na coluna. O
// Cronograma tem os desenhos dele (cronograma_vazio.c: o calendário e a folga); os outros módulos
// sem conteúdo (Edital, Notas, Questões, Materiais, Simulados, Evolução) usam o mesmo, o módulo
// vazio (app_art_module), com o ícone e o texto de cada um (app_empty_module).
//
// As ilustrações são desenhadas pelo app (caminhos do rasterizador, como os gráficos), numa
// prancheta de APP_ART_W × APP_ART_H unidades, compostas uma vez por tamanho e tema (app_canvas)
// e pintadas do cache.

// ---- A caneta e a folha -------------------------------------------------------------------------

#define APP_ART_W      320.0f // a prancheta, em unidades
#define APP_ART_H      190.0f
#define APP_ART_STROKE 2.4f // a espessura do traço principal, em unidades
#define APP_ART_POINTS 96u  // pontos de uma linha da caneta

// Uma linha da caneta, em unidades da prancheta: retas e curvas viram pontos.
typedef struct App_Pen {
    V2 points[APP_ART_POINTS];
    u32 count;
} App_Pen;

static void app_pen_move(App_Pen *p, f32 x, f32 y)
{
    p->points[0] = v2(x, y);
    p->count = 1;
}

static void app_pen_line(App_Pen *p, f32 x, f32 y)
{
    ASSERT(p->count > 0 && p->count < APP_ART_POINTS);
    p->points[p->count++] = v2(x, y);
}

static void app_pen_quad(App_Pen *p, f32 cx, f32 cy, f32 x, f32 y)
{
    ASSERT(p->count > 0);
    V2 a = p->points[p->count - 1u];
    constexpr u32 STEPS = 10u;
    for (u32 i = 1; i <= STEPS; i++) {
        f32 t = (f32) i / (f32) STEPS;
        f32 u = 1.0f - t;
        app_pen_line(p, u * u * a.x + 2.0f * u * t * cx + t * t * x,
                     u * u * a.y + 2.0f * u * t * cy + t * t * y);
    }
}

static void app_pen_cubic(App_Pen *p, f32 c1x, f32 c1y, f32 c2x, f32 c2y, f32 x, f32 y)
{
    ASSERT(p->count > 0);
    V2 a = p->points[p->count - 1u];
    constexpr u32 STEPS = 14u;
    for (u32 i = 1; i <= STEPS; i++) {
        f32 t = (f32) i / (f32) STEPS;
        f32 u = 1.0f - t;
        f32 k0 = u * u * u, k1 = 3.0f * u * u * t, k2 = 3.0f * u * t * t, k3 = t * t * t;
        app_pen_line(p, k0 * a.x + k1 * c1x + k2 * c2x + k3 * x,
                     k0 * a.y + k1 * c1y + k2 * c2y + k3 * y);
    }
}

// Retângulo de cantos `r` (o contorno fecha sozinho no traço).
static void app_pen_round_rect(App_Pen *p, f32 x0, f32 y0, f32 x1, f32 y1, f32 r)
{
    app_pen_move(p, x0 + r, y0);
    app_pen_line(p, x1 - r, y0);
    app_pen_quad(p, x1, y0, x1, y0 + r);
    app_pen_line(p, x1, y1 - r);
    app_pen_quad(p, x1, y1, x1 - r, y1);
    app_pen_line(p, x0 + r, y1);
    app_pen_quad(p, x0, y1, x0, y1 - r);
    app_pen_line(p, x0, y0 + r);
    app_pen_quad(p, x0, y0, x0 + r, y0);
}

// A folha de desenho: a escala, as camadas (o brilho largo e o traço nítido de cada cor) e a
// memória dos caminhos.
typedef struct App_Art {
    App_DocBuild *b;
    App_DocOps *ops;
    f32 unit; // px por unidade da prancheta
    f32 w, h; // a folha, em px
    Arena *scratch;
    Raster_Path glow;  // o mesmo traço, largo: o brilho em volta da linha
    Raster_Path sharp; // o traço
} App_Art;

// Os tons das ilustrações, iguais em todas: o traço no sálvia da informação e o brilho dele, fraco
// (com o triplo da espessura, ele engrossava os detalhes pequenos); o detalhe que ajuda a
// reconhecer o objeto (a grade do calendário: firme também no claro); o enfeite (as estrelas, os
// botões da janela), abaixo do objeto; o halo de trás e o chão, discretos.
typedef struct App_ArtTones {
    Color line, detail, soft;
    f32 glow, halo, floor;
} App_ArtTones;

static App_ArtTones app_art_tones(const App_Theme *t)
{
    return (App_ArtTones) {
        .line = t->info,
        .detail = app_alpha(t->info, t->dark ? 0.62f : 0.78f),
        .soft = app_alpha(t->info, t->dark ? 0.36f : 0.44f),
        .glow = t->dark ? 0.05f : 0.03f,
        .halo = t->dark ? 0.10f : 0.08f,
        .floor = t->dark ? 0.10f : 0.07f,
    };
}

static void app_art_reset(App_Art *a)
{
    raster_path_begin(&a->glow, a->scratch, 0.0f);
    raster_path_begin(&a->sharp, a->scratch, 0.0f);
}

// O traço da caneta na camada atual, com `width` unidades (o brilho tem o triplo).
static void app_art_stroke(App_Art *a, const App_Pen *p, f32 width, bool closed)
{
    V2 px[APP_ART_POINTS];
    for (u32 i = 0; i < p->count; i++) {
        px[i] = v2(p->points[i].x * a->unit, p->points[i].y * a->unit);
    }
    app_chart_stroke(&a->sharp, v2(0.0f, 0.0f), px, p->count, width * a->unit, closed);
    app_chart_stroke(&a->glow, v2(0.0f, 0.0f), px, p->count, width * 3.2f * a->unit, closed);
}

// Pinta a camada na cor `color` (o brilho a `glow` dela) e começa outra.
static void app_art_flush(App_Art *a, Color color, f32 glow)
{
    Rect sheet = {0.0f, 0.0f, a->w, a->h};
    if (glow > 0.0f) {
        app_chart_mask(a->b, a->ops, &a->glow, sheet, app_alpha(color, glow));
    }
    app_chart_mask(a->b, a->ops, &a->sharp, sheet, color);
    app_art_reset(a);
}

// Um brilho elíptico em (cx, cy) com raios (rx, ry), em unidades: `strength` no centro, caindo
// suave até zero na borda.
static void app_art_halo(App_Art *a, f32 cx, f32 cy, f32 rx, f32 ry, f32 strength, Color color)
{
    f32 x0 = floorf(MAX(0.0f, (cx - rx) * a->unit));
    f32 y0 = floorf(MAX(0.0f, (cy - ry) * a->unit));
    f32 x1 = ceilf(MIN(a->w, (cx + rx) * a->unit));
    f32 y1 = ceilf(MIN(a->h, (cy + ry) * a->unit));
    i32 w = (i32) (x1 - x0);
    i32 h = (i32) (y1 - y0);
    if (w <= 0 || h <= 0) {
        return;
    }
    u8 *coverage = PUSH_ARRAY(a->b->arena, u8, (u64) w * (u64) h);
    for (i32 y = 0; y < h; y++) {
        f32 dy = ((y0 + (f32) y + 0.5f) / a->unit - cy) / ry;
        for (i32 x = 0; x < w; x++) {
            f32 dx = ((x0 + (f32) x + 0.5f) / a->unit - cx) / rx;
            f32 q = dx * dx + dy * dy;
            f32 k = q < 1.0f ? (1.0f - q) * (1.0f - q) : 0.0f;
            coverage[(u64) y * (u64) w + (u64) x] = (u8) (255.0f * strength * k + 0.5f);
        }
    }
    App_DocOp *op = app_doc_op(a->b->arena, a->ops, APP_DOC_OP_MASK);
    op->rect = (Rect) {x0, y0, x1, y1};
    op->color = color;
    op->mask.coverage = coverage;
    op->mask.width = w;
    op->mask.height = h;
}

// Um brilho de quatro pontas em (x, y), de raio `r` (os enfeites em volta do desenho).
static void app_art_sparkle(App_Art *a, f32 x, f32 y, f32 r)
{
    App_Pen p;
    app_pen_move(&p, x - r, y);
    app_pen_line(&p, x + r, y);
    app_art_stroke(a, &p, 1.8f, false);
    app_pen_move(&p, x, y - r);
    app_pen_line(&p, x, y + r);
    app_art_stroke(a, &p, 1.8f, false);
}

// ---- O módulo vazio -----------------------------------------------------------------------------

// Um quadro de imagem: a moldura, o sol e as duas montanhas, em (x0, y0)–(x1, y1).
static void app_art_picture(App_Art *a, f32 x0, f32 y0, f32 x1, f32 y1)
{
    App_Pen p;
    f32 w = x1 - x0;
    f32 h = y1 - y0;
    app_pen_round_rect(&p, x0, y0, x1, y1, 2.5f);
    app_art_stroke(a, &p, 1.8f, true);
    app_pen_move(&p, x0 + w * 0.70f + 3.0f, y0 + h * 0.30f);
    for (u32 k = 1; k <= 24; k++) {
        V2 q = app_chart_polar(v2(x0 + w * 0.70f, y0 + h * 0.30f), 3.0f, (f32) k / 24.0f);
        app_pen_line(&p, q.x, q.y);
    }
    app_art_stroke(a, &p, 1.6f, true);
    app_pen_move(&p, x0 + 2.0f, y1 - 2.0f);
    app_pen_line(&p, x0 + w * 0.36f, y0 + h * 0.42f);
    app_pen_line(&p, x0 + w * 0.58f, y0 + h * 0.70f);
    app_pen_line(&p, x0 + w * 0.70f, y0 + h * 0.56f);
    app_pen_line(&p, x1 - 2.0f, y1 - 2.0f);
    app_art_stroke(a, &p, 1.8f, false);
}

// O módulo vazio: uma janela com a barra de título e quatro ladrilhos (um texto, uma lista, um
// vídeo e uma imagem: o que os agentes trazem), com brilhos de quatro pontas em volta.
static void app_art_module(App_Art *a)
{
    const App_Theme *t = a->b->theme;
    App_ArtTones tone = app_art_tones(t); // no sálvia (o verde é só do feito)
    Color line = tone.line;
    Color soft = tone.soft;
    f32 glow = tone.glow;
    app_art_halo(a, 160.0f, 98.0f, 106.0f, 104.0f, tone.halo, t->info);
    app_art_halo(a, 160.0f, 172.0f, 124.0f, 13.0f, tone.floor, t->info);
    App_Pen p;
    // O que é suave: os botões da barra e os brilhos em volta.
    for (u32 i = 0; i < 3; i++) {
        f32 x = 101.0f + 9.5f * (f32) i;
        app_pen_move(&p, x + 2.4f, 45.0f);
        for (u32 k = 1; k <= 16; k++) {
            V2 q = app_chart_polar(v2(x, 45.0f), 2.4f, (f32) k / 16.0f);
            app_pen_line(&p, q.x, q.y);
        }
        app_art_stroke(a, &p, 1.6f, true);
    }
    app_art_sparkle(a, 66.0f, 86.0f, 6.5f);
    app_art_sparkle(a, 254.0f, 40.0f, 5.0f);
    app_art_sparkle(a, 258.0f, 130.0f, 4.5f);
    app_art_flush(a, soft, 0.0f);

    // A janela e a barra de título.
    app_pen_round_rect(&p, 86.0f, 32.0f, 234.0f, 164.0f, 15.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, true);
    app_pen_move(&p, 86.0f, 58.0f);
    app_pen_line(&p, 234.0f, 58.0f);
    app_art_stroke(a, &p, 2.0f, false);
    // Os quatro ladrilhos (centros em cx, cy).
    constexpr f32 TILE_W = 59.5f;
    constexpr f32 TILE_H = 38.5f;
    f32 cx[2] = {96.0f + TILE_W * 0.5f, 164.5f + TILE_W * 0.5f};
    f32 cy[2] = {68.0f + TILE_H * 0.5f, 115.5f + TILE_H * 0.5f};
    for (u32 row = 0; row < 2; row++) {
        for (u32 col = 0; col < 2; col++) {
            f32 x = cx[col] - TILE_W * 0.5f;
            f32 y = cy[row] - TILE_H * 0.5f;
            app_pen_round_rect(&p, x, y, x + TILE_W, y + TILE_H, 7.0f);
            app_art_stroke(a, &p, 1.9f, true);
        }
    }
    // O texto: a folha com a ponta dobrada.
    f32 x = cx[0];
    f32 y = cy[0];
    app_pen_move(&p, x - 8.0f, y - 11.0f);
    app_pen_line(&p, x + 3.0f, y - 11.0f);
    app_pen_line(&p, x + 8.0f, y - 6.0f);
    app_pen_line(&p, x + 8.0f, y + 11.0f);
    app_pen_line(&p, x - 8.0f, y + 11.0f);
    app_pen_line(&p, x - 8.0f, y - 11.0f);
    app_art_stroke(a, &p, 1.9f, true);
    app_pen_move(&p, x + 3.0f, y - 11.0f);
    app_pen_line(&p, x + 3.0f, y - 6.0f);
    app_pen_line(&p, x + 8.0f, y - 6.0f);
    app_art_stroke(a, &p, 1.5f, false);
    // A lista: três marcadores com as linhas.
    x = cx[1];
    y = cy[0];
    for (u32 i = 0; i < 3; i++) {
        f32 ly = y - 8.0f + 8.0f * (f32) i;
        app_pen_move(&p, x - 13.0f, ly);
        app_pen_line(&p, x - 11.4f, ly);
        app_art_stroke(a, &p, 2.8f, false);
        app_pen_move(&p, x - 6.0f, ly);
        app_pen_line(&p, x + 14.0f, ly);
        app_art_stroke(a, &p, 1.9f, false);
    }
    // O vídeo: o triângulo do play.
    x = cx[0];
    y = cy[1];
    app_pen_move(&p, x - 6.0f, y - 10.0f);
    app_pen_line(&p, x + 10.0f, y);
    app_pen_line(&p, x - 6.0f, y + 10.0f);
    app_pen_line(&p, x - 6.0f, y - 10.0f);
    app_art_stroke(a, &p, 1.9f, true);
    // A imagem.
    app_art_picture(a, cx[1] - 14.0f, cy[1] - 10.5f, cx[1] + 14.0f, cy[1] + 10.5f);
    app_art_flush(a, line, glow);
}

static void app_art_module_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    (void) data;
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_Art a = {
        .b = b, .ops = ops, .unit = w / APP_ART_W, .w = w, .h = h, .scratch = scratch.arena};
    app_art_reset(&a);
    app_art_module(&a);
    scratch_end(scratch);
}

// ---- A cena -------------------------------------------------------------------------------------

// A cena de um estado vazio: a ilustração (`paint` com `art`, no cache pela chave `art_hash`), o
// título em Literata, o texto, a ação (o botão secundário; vazio = nenhuma; o id dele vai para
// `action_id`, se não nulo) e o ícone no meio da régua de baixo.
typedef struct App_EmptyScene {
    App_CanvasPaint *paint;
    const void *art;
    u64 art_hash;
    Str8 title;
    Str8 text;
    Str8 action;
    UI_Id *action_id;
    // O pedido ao agente: o botão "Pedir ao agente" (`ask`, com a chave `ask_key` do id), antes da
    // ação; o clique sai em `*asked`.
    Str8 ask;
    Str8 ask_key;
    bool *asked;
    App_Icon rule_icon;
} App_EmptyScene;

// A cena na coluna de `width` dp. Devolve o sinal do botão. Os vãos na escala: 16 da ilustração ao
// título, 8 dele ao texto, 24 do texto às ações e 32 delas à régua (no compacto, 12, 8, 20 e 24). O
// título quebra em até duas linhas na largura e é o cabeçalho da cena na árvore semântica (a
// ilustração é enfeite: o texto diz o estado inteiro).
static UI_Signal app_empty_scene(App *app, UI_Id id, const App_EmptyScene *s, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    UI_TextStyle title = app_text_style(
        app->fonts.serif, compact ? APP_TYPE_PAGE_COMPACT : APP_TYPE_PAGE, theme->text);
    f32 title_w = MIN(width, 700.0f);
    f32 line_h = compact ? 30.0f : 36.0f;
    App_Lines lines = app_wrap(&title, s->title, title_w);
    u32 count = CLAMP(lines.count, 1u, 2u);
    UI_TextStyle body = app->text.empty_text;
    body.size = compact ? APP_TYPE_BODY : APP_TYPE_ROW;
    body.align = UI_ALIGN_CENTER;
    f32 body_line = compact ? 22.0f : 24.0f;
    body.line_height = body_line / font_vmetrics(body.font, body.size).line_height;
    u32 body_lines = MAX(app_wrap(&body, s->text, MIN(width, 700.0f)).count, 1u);
    const UI_TextStyle *label = &app->text.button_small;
    f32 action_w =
        s->action.len > 0 ? 16.0f + app_measure(label, s->action) + 8.0f + 13.0f + 16.0f : 0.0f;
    UI_TextStyle ask_text = app_text_style(app->fonts.semibold, 13.0f, theme->text);
    f32 ask_w =
        s->ask.len > 0 ? 14.0f + 16.0f + 9.0f + app_measure(&ask_text, s->ask) + 16.0f : 0.0f;
    bool stack = action_w > 0.0f && ask_w > 0.0f && ask_w + 12.0f + action_w > width;
    // A altura do que não é a arte (o título, o texto, as ações e a régua, com os vãos); a arte e o
    // respiro de cima cabem no que sobra da altura útil (a janela sem o cabeçalho da tela):
    // primeiro o respiro encolhe, depois a prancheta, até 0,7 dp por unidade (a cena só olhava a
    // altura da janela inteira).
    f32 actions = s->action.len > 0 || s->ask.len > 0
                      ? (compact ? 20.0f : 24.0f) + (stack ? 82.0f : 36.0f)
                      : 0.0f;
    f32 rest = (compact ? 12.0f : 16.0f) + (compact ? 32.0f : 40.0f) + line_h * (f32) (count - 1u) +
               8.0f + body_line * (f32) body_lines + actions + (compact ? 24.0f : 32.0f) + 20.0f +
               APP_SPACE_7;
    f32 room = app->layout.height - (compact ? 150.0f : 190.0f) - rest;
    f32 k = compact ? 0.9f : 1.3f;
    f32 pad = CLAMP(app->layout.height * 0.05f, 4.0f, 56.0f);
    pad = CLAMP(room - APP_ART_H * k, 4.0f, pad);
    k = CLAMP((room - pad) / APP_ART_H, 0.7f, k);

    f32 art_w = APP_ART_W * k;
    f32 art_h = APP_ART_H * k;
    // Entra subindo de leve e aparecendo (a cena de outro tipo, ou o Cronograma aberto agora): um
    // gesto curto, de estado comum (240 ms e 10 dp davam solenidade demais).
    f32 shown =
        ui_anim_f32_from(ui, id, APP_PROP_ENTER, 0.0f, 1.0f, (UI_Motion) {.duration_ms = 180});
    UI_Style column = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .align_x = UI_ALIGN_CENTER,
        // Um respiro que cresce com a janela: a cena fica no meio da área livre, não colada em
        // cima; sem altura, ele é o primeiro a encolher.
        .padding = {.top = pad, .bottom = APP_SPACE_7},
        .fade = 1.0f - shown,
        .translate = {0.0f, 6.0f * (1.0f - shown)},
    };
    UI_Signal signal = {0};
    UI_NODE(ui, id, 0, &column)
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(art_w), .height = ui_fixed(art_h)})
        {
            app_canvas(app, ui_id(ui, S8("ilustracao")), s->art_hash, 0.0f, 0.0f, art_w, art_h,
                       s->paint, s->art);
        }
        app_space_y(app, compact ? 12.0f : 16.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width),
                             .height =
                                 ui_fixed((compact ? 32.0f : 40.0f) + line_h * (f32) (count - 1u))})
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_HEADING, .level = 2, .name = s->title});
            // As linhas quebradas por palavra; a última leva o resto, cortado com "…" se ainda
            // não couber.
            u64 used = 0;
            for (u32 i = 0; i < count; i++) {
                Str8 line = str8_trim(lines.line[i]);
                UI_TextStyle style = title;
                if (i + 1u == count) {
                    line = str8_trim(str8_skip(s->title, used));
                    style.ellipsis = true;
                }
                used = (u64) (lines.line[i].data + lines.line[i].len - s->title.data);
                app_text_box(app, line, &style, (width - title_w) * 0.5f,
                             (compact ? 24.0f : 30.0f) + line_h * (f32) i, title_w,
                             UI_ALIGN_CENTER);
            }
        }
        app_space_y(app, 8.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(MIN(width, 700.0f)), .align_x = UI_ALIGN_CENTER})
        {
            ui_text(ui, s->text, &body);
        }
        if (s->action.len > 0 || s->ask.len > 0) {
            app_space_y(app, compact ? 20.0f : 24.0f);
        }
        // O pedido ao agente e a ação, lado a lado no meio; um embaixo do outro, na mesma ordem,
        // quando os dois não cabem na coluna.
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.direction = stack ? UI_DIRECTION_COLUMN : UI_DIRECTION_ROW,
                             .align_x = UI_ALIGN_CENTER,
                             .gap = stack ? 10.0f : 12.0f})
        {
            if (s->ask.len > 0) {
                bool clicked = app_assistant_ask_button(app, s->ask_key, s->ask).clicked;
                if (s->asked != nullptr) {
                    *s->asked = clicked;
                }
            }
            if (s->action.len > 0) {
                App_Button button = {
                    .kind = APP_BUTTON_SECONDARY,
                    .icon = app->icons[APP_ICON_ARROW_RIGHT],
                    .icon_size = 13.0f,
                    .icon_after = true,
                    .label = s->action,
                    .text = label,
                    .box =
                        {
                            .width = ui_fixed(action_w),
                            .height = ui_fixed(36.0f),
                            .radius = ui_corners_all(APP_BUTTON_RADIUS),
                        },
                };
                UI_Id action = ui_id(ui, S8("acao-vazio"));
                if (s->action_id != nullptr) {
                    *s->action_id = action;
                }
                signal = app_button(app, action, &button);
            }
        }
        app_space_y(app, compact ? 24.0f : 32.0f);
        // A régua: dois traços com o ícone no meio, mais leve que o texto (150 dp e o ícone de 15
        // pesavam como uma segunda assinatura da tela).
        constexpr f32 ICON = 12.0f;
        f32 line = CLAMP((width - ICON) * 0.5f - 14.0f, 0.0f, 104.0f);
        f32 total = ICON + 2.0f * (line + 14.0f);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(total), .height = ui_fixed(20.0f)})
        {
            Color rule = app_alpha(theme->overlay, theme->dark ? 0.14f : 0.16f);
            if (line > 0.0f) {
                app_rect(app, 0.0f, 10.0f, line, 1.0f, rule, 0.0f);
                app_rect(app, total - line, 10.0f, line, 1.0f, rule, 0.0f);
            }
            app_icon(app, s->rule_icon, ICON, theme->text_muted, total * 0.5f, 10.0f);
        }
    }
    return signal;
}

// O módulo sem conteúdo (o desenho comum), com o título, o texto, o que ele oferece e o ícone da
// régua da tela atual. O pedido ao agente abre o pedido pronto no assistente (sem agente, o balão
// diz o que falta, com o pedido guardado: o caminho que o Cronograma já usa).
static bool app_empty_module(App *app, Str8 title, Str8 text, const App_EmptyOffer *offer)
{
    bool asked = false;
    App_EmptyScene s = {
        .paint = app_art_module_paint,
        .art_hash = 0x6d6f64756c6fu, // "modulo": um desenho só
        .title = title,
        .text = text,
        .rule_icon = app->icons[APP_SCREENS[app->state.screen].icon],
    };
    if (offer != nullptr) {
        s.action = offer->action;
        if (offer->ask.len > 0) {
            s.ask = offer->ask;
            s.ask_key = offer->ask_key;
            s.asked = &asked;
        }
    }
    bool clicked =
        app_empty_scene(app, ui_id(app->ui, S8("vazio-modulo")), &s, app->layout.column).clicked;
    if (asked) {
        app_assistant_propose(app, &offer->suggest);
    }
    return clicked;
}
