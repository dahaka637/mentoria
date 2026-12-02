// app_tutorial_desenho.c — a camada do tutorial de primeiro uso (o modelo em app_tutorial.c;
// docs/design-visual.md, "Tutorial"): o véu com o destaque recortado e o anel de luz, o balão de
// cada parada, o cartão das boas-vindas e do fim e o trilho dos passos, embaixo.
//
// A camada é um modal da janela inteira (nada atrás recebe mouse nem roda) com o véu transparente:
// o escurecido é uma caixa só, com uma borda do tamanho da janela em volta do destaque (a borda é
// desenhada para dentro e os raios de dentro são os de fora menos a largura dela, então o buraco
// sai com os cantos redondos do destaque). O destaque, o balão e o conteúdo andam juntos de uma
// parada para a outra.

enum : u32 {
    TOUR_PROP_X = 1,
    TOUR_PROP_Y,
    TOUR_PROP_W,
    TOUR_PROP_H,
    TOUR_PROP_IN,
};

#define TOUR_BALLOON_W    392.0f // a largura do balão
#define TOUR_BALLOON_WIDE 420.0f // a do balão com a lista dos módulos
#define TOUR_HOLE_PAD     10.0f  // do que a tela marcou à borda do destaque
#define TOUR_HOLE_RADIUS  14.0f
#define TOUR_GAP          22.0f // do destaque ao balão
#define TOUR_EDGE         20.0f // da janela ao balão
#define TOUR_DOCK_H       48.0f
#define TOUR_DOCK_BOTTOM  22.0f
#define TOUR_PULSE_US     1600000u // o anel pulsa ao chegar a uma parada
#define TOUR_CARD_W       780.0f
// Os tempos do tutorial, fora da escala por papel (docs/design-visual.md, "Movimento"): o destaque
// e o balão viajam juntos de uma parada para a outra (a distância é a da tela inteira); o texto
// do balão entra de novo; o cartão do meio sobe ao entrar.
#define TOUR_MOVE    ui_motion(380u)
#define TOUR_TEXT_IN ui_motion(260u)
#define TOUR_CARD_IN ui_motion(420u)

static f32 tour_window_w(const App *app) { return (f32) app->width / app->scale; }
static f32 tour_window_h(const App *app) { return (f32) app->height / app->scale; }

// O véu: escuro nos dois temas (o que está em volta recua; o destaque mostra a tela como ela é).
static Color tour_scrim(const App *app)
{
    return app->theme->dark ? color_rgba(3, 7, 9, 168) : color_rgba(11, 18, 22, 150);
}

// O retângulo (px) da âncora `anchor` no último layout: as do assistente (a estrela e o balão) têm
// ids fixos; as outras, o que a tela marcou. Vazio se ela não está na tela.
static Rect tour_anchor_rect(App *app, App_Anchor anchor)
{
    UI_Id id = anchor == APP_ANCHOR_FAB         ? app_assistant_fab_id()
               : anchor == APP_ANCHOR_ASSISTANT ? app_assistant_bubble_id()
               : anchor == APP_ANCHOR_CRONO_PREPARE
                   ? ui_id_in(0, S8("pedir-agente/cronograma-preparar"))
                   : app->tour.anchors[anchor];
    return id != 0 ? ui_rect(app->ui, id) : (Rect) {0};
}

// O retângulo (dp) que a parada destaca: o da âncora no último layout, com a folga, dentro da
// janela. Sem a âncora desenhada ainda (a tela acabou de trocar), o último achado.
static Rect tour_target(App *app, const App_TourStep *step)
{
    App_Tutorial *t = &app->tour;
    f32 w = tour_window_w(app);
    f32 h = tour_window_h(app);
    if (step->kind != APP_TOUR_SPOT) {
        return rect_xywh(w * 0.5f, h * 0.48f, 0.0f, 0.0f); // fecha no meio (o cartão, a cena)
    }
    Rect r = tour_anchor_rect(app, step->anchor);
    if (rect_is_empty(r)) {
        return t->hole;
    }
    f32 pad = TOUR_HOLE_PAD + t->anchor_outset[step->anchor];
    Rect dp = {
        r.x0 / app->scale - pad,
        r.y0 / app->scale - pad,
        r.x1 / app->scale + pad,
        r.y1 / app->scale + pad,
    };
    dp.x0 = MAX(dp.x0, 6.0f);
    dp.y0 = MAX(dp.y0, 6.0f);
    dp.x1 = MIN(dp.x1, w - 6.0f);
    dp.y1 = MIN(dp.y1, h - 6.0f);
    t->hole = dp;
    return dp;
}

// O que rola na parada (`step`, com destaque no conteúdo): o corpo do formulário do pedido ou a
// página, e a faixa livre dele (px), entre a margem de cima e o trilho. Devolve false sem um alvo
// na tela.
typedef struct Tour_ScrollFrame {
    UI_Id scroller;
    Rect target; // a âncora, px
    UI_Scroll scroll;
    f32 top, floor;
} Tour_ScrollFrame;

static bool tour_scroll_frame(App *app, const App_TourStep *step, Tour_ScrollFrame *f)
{
    const App_Tutorial *t = &app->tour;
    if (step->kind != APP_TOUR_SPOT || step->anchor == APP_ANCHOR_MENU ||
        step->anchor == APP_ANCHOR_ASSISTANT || step->action == APP_TOUR_DO_CHOOSER) {
        return false;
    }
    bool form = step->action == APP_TOUR_DO_FORM;
    f->scroller = form ? t->anchors[APP_ANCHOR_FORM_BODY] : app->content_id;
    f->target = ui_rect(app->ui, t->anchors[step->anchor]);
    f->scroll = ui_scroll(app->ui, f->scroller);
    if (rect_is_empty(f->target) || rect_is_empty(f->scroll.view)) {
        return false;
    }
    f32 margin = (form ? 8.0f : 28.0f) * app->scale;
    f32 bottom = (form ? 8.0f : TOUR_DOCK_H + TOUR_DOCK_BOTTOM + 24.0f) * app->scale;
    f->top = f->scroll.view.y0 + margin;
    f->floor = f->scroll.view.y1 - bottom;
    return true;
}

// A roda numa parada com o destaque mais alto que a faixa livre: a página rola só entre o topo do
// destaque no alto e o fim dele embaixo (o modal não deixa a roda chegar à página, e a pessoa
// ficava presa na parte escolhida). Os cliques continuam com o tutorial. Devolve true se usou a
// roda.
static bool app_tour_wheel(App *app, f32 lines)
{
    if (!app_tour_holds(app) || lines == 0.0f) {
        return false;
    }
    Tour_ScrollFrame f = {0};
    if (!tour_scroll_frame(app, app_tour_step(app->tour.step), &f) ||
        rect_height(f.target) <= f.floor - f.top) {
        return false;
    }
    f32 lo = f.scroll.offset + (f.target.y0 - f.top);   // o topo do destaque no alto
    f32 hi = f.scroll.offset + (f.target.y1 - f.floor); // o fim dele embaixo
    f32 to = f.scroll.offset - lines * UI_WHEEL_STEP_DP * app->scale;
    to = f32_clamp(f32_clamp(to, MIN(lo, hi), MAX(lo, hi)), 0.0f, MAX(f.scroll.max, 0.0f));
    if (fabsf(to - f.scroll.offset) > 0.5f) {
        ui_scroll_to(app->ui, f.scroller, to, ui_motion(UI_DURATION_FAST));
    }
    return true;
}

// Traz a âncora da parada para a área visível do conteúdo, uma vez por parada (depois, num destaque
// mais alto que a janela, a roda rola dentro dele: app_tour_wheel).
static void tour_scroll_into_view(App *app, const App_TourStep *step)
{
    App_Tutorial *t = &app->tour;
    Tour_ScrollFrame f = {0};
    if (t->scrolled == t->step + 1u || !tour_scroll_frame(app, step, &f)) {
        return;
    }
    t->scrolled = t->step + 1u;
    Rect r = f.target;
    UI_Scroll scroll = f.scroll;
    UI_Id scroller = f.scroller;
    // O que cabe fica inteiro à vista, no meio do espaço livre; o que não cabe, com o topo em cima.
    f32 top = f.top;
    f32 floor = f.floor;
    f32 to = scroll.offset;
    if (rect_height(r) <= floor - top) {
        if (r.y0 < top || r.y1 > floor) {
            to = scroll.offset + ((r.y0 + r.y1) - (top + floor)) * 0.5f;
        }
    } else if (fabsf(r.y0 - top) > 2.0f * app->scale) {
        to = scroll.offset + (r.y0 - top);
    }
    to = f32_clamp(to, 0.0f, MAX(scroll.max, 0.0f));
    if (fabsf(to - scroll.offset) > 0.5f) {
        ui_scroll_to(app->ui, scroller, to, TOUR_MOVE);
    }
}

// O escurecido com o buraco do destaque (`hole`, dp; vazio = escuro inteiro) e o anel de luz em
// volta dele, que pulsa uma vez ao chegar. O buraco secundário (`primary` false: o item do menu da
// tela da parada) só recorta, com o fio fraco e sem o halo (sinais demais em paralelo).
static void tour_veil_hole(App *app, Rect hole, f32 radius, f32 pulse, bool primary);

// O véu da região `region` (dp da janela: o menu ou o conteúdo), recortado nela, com o buraco
// `hole` (dp da janela; vazio = a região inteira escura).
static void tour_veil(App *app, Rect region, Rect hole, f32 radius, f32 pulse, bool primary)
{
    UI_Style clip = app_place(region.x0, region.y0, rect_width(region), rect_height(region));
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE | UI_NODE_CLIP, &clip)
    {
        Rect local = rect_is_empty(hole)
                         ? rect_xywh(rect_width(region) * 0.5f, rect_height(region) * 0.5f, 0, 0)
                         : (Rect) {hole.x0 - region.x0, hole.y0 - region.y0, hole.x1 - region.x0,
                                   hole.y1 - region.y0};
        tour_veil_hole(app, local, radius, pulse, primary);
    }
}

static void tour_veil_hole(App *app, Rect hole, f32 radius, f32 pulse, bool primary)
{
    f32 w = tour_window_w(app);
    f32 h = tour_window_h(app);
    f32 big = 2.0f * (w + h); // a borda cobre a janela inteira a partir de qualquer buraco
    f32 hw = MAX(rect_width(hole), 0.0f);
    f32 hh = MAX(rect_height(hole), 0.0f);
    UI_Style veil = app_place(hole.x0 - big, hole.y0 - big, hw + 2.0f * big, hh + 2.0f * big);
    veil.border_color = tour_scrim(app);
    veil.border_width = big;
    veil.radius = ui_corners_all(MIN(radius, MIN(hw, hh) * 0.5f) + big);
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &veil) {}
    if (hw < 4.0f || hh < 4.0f) {
        return;
    }
    // O halo: anéis cada vez maiores e mais fracos por fora do buraco, e o fio claro na borda (o
    // sálvia, mais forte e mais largo, nas paradas em destaque: o agente de IA).
    bool emphasis = primary && app_tour_step(app->tour.step)->emphasis;
    Color light = emphasis ? app->theme->info : color_rgba(255, 255, 255, 255);
    if (!primary) {
        UI_Style edge = app_place(hole.x0 - 1.0f, hole.y0 - 1.0f, hw + 2.0f, hh + 2.0f);
        edge.border_color = app_alpha(light, app->theme->dark ? 0.16f : 0.30f);
        edge.border_width = 1.0f;
        edge.radius = ui_corners_all(radius + 1.0f);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &edge) {}
        return;
    }
    for (u32 k = 1; k <= 4u; k++) {
        f32 grow = 3.0f * (f32) k;
        UI_Style ring =
            app_place(hole.x0 - grow, hole.y0 - grow, hw + 2.0f * grow, hh + 2.0f * grow);
        ring.border_color = app_alpha(light, (emphasis ? 0.20f : 0.085f) / (f32) k);
        ring.border_width = 3.0f;
        ring.radius = ui_corners_all(radius + grow);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &ring) {}
    }
    UI_Style edge = app_place(hole.x0 - 1.5f, hole.y0 - 1.5f, hw + 3.0f, hh + 3.0f);
    edge.border_color = app_alpha(light, emphasis ? 0.95f : app->theme->dark ? 0.42f : 0.70f);
    edge.border_width = emphasis ? 2.0f : 1.5f;
    edge.border_fractional = true;
    edge.radius = ui_corners_all(radius + 1.5f);
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &edge) {}
    if (pulse > 0.0f && pulse < 1.0f) {
        f32 grow = 4.0f + 14.0f * pulse;
        UI_Style wave =
            app_place(hole.x0 - grow, hole.y0 - grow, hw + 2.0f * grow, hh + 2.0f * grow);
        wave.border_color = app_alpha(light, 0.30f * (1.0f - pulse) * (1.0f - pulse));
        wave.border_width = 2.0f;
        wave.border_fractional = true;
        wave.radius = ui_corners_all(radius + grow);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &wave) {}
    }
}

// O fundo das peças do tutorial (o balão, o cartão, o trilho): o vidro escuro com a borda e um
// brilho neutro em volta, de `w` × `h` dp a partir de (x, y) do espaço interno do pai (−padding:
// o canto da peça).
static void tour_glass(App *app, f32 x, f32 y, f32 w, f32 h, f32 radius)
{
    const App_Theme *t = app->theme;
    for (u32 k = 4; k >= 1; k--) {
        f32 grow = 3.0f * (f32) k;
        UI_Style glow = app_place(x - grow, y - grow, w + 2.0f * grow, h + 2.0f * grow);
        glow.background = app_alpha(t->dark ? color_rgba(255, 255, 255, 255) : t->text,
                                    (t->dark ? 0.018f : 0.03f) / (f32) k);
        glow.radius = ui_corners_all(radius + grow);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &glow) {}
    }
    UI_Style body = app_place(x, y, w, h);
    body.background = app_alpha(t->dark ? app_over(t->card, t->sidebar, 0.35f) : t->card, 0.985f);
    body.border_color = t->dark ? app_alpha(color_rgba(255, 255, 255, 255), 0.11f) : t->border;
    body.border_width = 1.0f;
    body.radius = ui_corners_all(radius);
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &body) {}
}

// A altura (dp) que o nó `id` teve no último layout, guardada em `*height` para posicionar o balão
// ou o cartão e desenhar o vidro dele. Dentro da mesma parada, só uma mudança de mais de 3 dp
// conta: a altura em pixels depende da fração do pixel em que o nó cai, e a posição depende da
// altura; sem a folga, os dois se alimentam e o balão treme.
static void tour_measure(App *app, UI_Id id, f32 *height, u32 *step)
{
    Rect drawn = ui_rect(app->ui, id);
    if (rect_is_empty(drawn)) {
        return;
    }
    f32 h = roundf(rect_height(drawn) / app->scale);
    bool same = *step == app->tour.step + 1u;
    if (!same || fabsf(h - *height) > 3.0f) {
        *height = h;
        *step = app->tour.step + 1u;
        app_request_frame(app);
    }
}

// O "Entendi" (ou o rótulo do passo) e, à esquerda, o "Voltar"; `ready` false deixa o principal
// esperando (o agente, o edital), sem agir.
static void tour_buttons(App *app, f32 width, Str8 next_label, bool can_back, Str8 extra_label,
                         App_IconId extra_icon, bool *extra_clicked)
{
    UI_State *ui = app->ui;
    const App_Tutorial *t = &app->tour;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_BUTTON_HEIGHT)})
    {
        f32 x = 0.0f;
        if (can_back) {
            Str8 label = S8("Voltar");
            f32 w = app_measure(&app->text.button, label) + 32.0f + 18.0f;
            App_Button back = {
                .kind = APP_BUTTON_GHOST,
                .icon = app->icons[APP_ICON_ARROW_LEFT],
                .icon_size = 12.0f,
                .label = label,
                .text = &app->text.button,
                .box = app_place(-10.0f, 0.0f, w, APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE,
            };
            back.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("tutorial-voltar")), &back).clicked) {
                app->tour.pending = APP_TOUR_BACK;
            }
            x = w;
        }
        if (extra_label.len > 0) {
            f32 w = app_measure(&app->text.button, extra_label) + 32.0f + 20.0f;
            App_Button extra = {
                .kind = APP_BUTTON_SECONDARY,
                .icon = app->icons[extra_icon],
                .icon_size = 13.0f,
                .label = extra_label,
                .text = &app->text.button,
                .box = app_place(can_back ? x - 2.0f : 0.0f, 0.0f, w, APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE,
            };
            extra.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            *extra_clicked = app_button(app, ui_id(ui, S8("tutorial-acao")), &extra).clicked;
        }
        f32 w = app_measure(&app->text.button, next_label) + 32.0f + 22.0f;
        App_Button next = {
            .kind = APP_BUTTON_PRIMARY,
            .icon = app->icons[APP_ICON_ARROW_RIGHT],
            .icon_size = 12.0f,
            .label = next_label,
            .text = &app->text.button,
            .box = app_place(width - w, 0.0f, w, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
            .icon_after = true,
        };
        next.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("tutorial-seguir")), &next).clicked) {
            app->tour.pending = APP_TOUR_NEXT;
        }
        (void) t;
    }
}

// O "Voltar" da parada `step`: a anterior do mesmo tutorial, na mesma parte e fora do cartão do
// meio (as boas-vindas não se revisitam; a cena do terminal, sim).
static bool tour_can_back(App *app, const App_TourStep *step)
{
    u32 prev = app_tour_next_in(app->tour.step, app->tour.chapter, -1);
    return prev < APP_TOUR_STEP_COUNT && app_tour_step(prev)->part == step->part &&
           app_tour_step(prev)->kind != APP_TOUR_CARD;
}

// O título já diz cada palavra da categoria, inteira, sem caixa nem acento ("O assistente" diz
// "Assistente"; a busca de Materiais dobra as letras, app_mat_search.c).
static bool tour_title_names(Str8 title, Str8 kicker)
{
    App_SearchQuery q = app_search_parse(kicker);
    for (u32 i = 0; i < q.count; i++) {
        if (app_search_field_term(title, q.letters[i], q.length[i]) != 3u) {
            return false;
        }
    }
    return q.count > 0;
}

// Os tópicos de uma parada: o ícone, o nome e o texto (na lista dos módulos, numa linha só).
static void tour_points(App *app, const App_TourStep *step, f32 width, bool inline_text)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_BODY, t->text);
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
    body.wrap = UI_WRAP_WORDS;
    body.ellipsis = false;
    body.line_height = 1.25f;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_COLUMN,
                         .gap = inline_text ? 9.0f : 12.0f})
    {
        for (u32 i = 0; i < step->point_count; i++) {
            const App_TourPoint *p = &step->points[i];
            UI_NODE(
                ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_ROW, .gap = 12.0f})
            {
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(22.0f), .height = ui_fixed(20.0f)})
                {
                    app_icon(app, app->icons[p->icon], 14.0f, t->text_muted, 11.0f, 10.0f);
                }
                if (inline_text) {
                    UI_NODE(ui, 0, 0,
                            &(UI_Style) {.direction = UI_DIRECTION_ROW,
                                         .gap = 8.0f,
                                         .align_y = UI_ALIGN_CENTER,
                                         .height = ui_fixed(20.0f)})
                    {
                        ui_text(ui, p->title, &name);
                        if (p->text.len > 0) {
                            ui_text(ui, p->text, &body);
                        }
                    }
                } else {
                    UI_NODE(ui, 0, 0,
                            &(UI_Style) {.width = ui_fixed(width - 34.0f),
                                         .direction = UI_DIRECTION_COLUMN,
                                         .gap = 2.0f})
                    {
                        ui_text(ui, p->title, &name);
                        if (p->text.len > 0) {
                            ui_text(ui, p->text, &body);
                        }
                    }
                }
            }
        }
    }
}

// O balão de uma parada, ao lado do destaque `hole` (dp): à direita, à esquerda, embaixo ou em
// cima, onde couber sem cobri-lo; sem lugar, num canto, o que menos o cobre.
static void tour_balloon(App *app, const App_TourStep *step, Rect hole, f32 fade)
{
    UI_State *ui = app->ui;
    App_Tutorial *t = &app->tour;
    const App_Theme *theme = app->theme;
    f32 W = tour_window_w(app);
    f32 H = tour_window_h(app);
    bool modules = step->point_count > 4;
    f32 bw = MIN(modules ? TOUR_BALLOON_WIDE : TOUR_BALLOON_W, W - 2.0f * TOUR_EDGE);
    f32 bh = t->balloon_h > 0.0f ? t->balloon_h : 260.0f;
    // O balão não cobre o trilho, embaixo ou em cima.
    f32 floor_y = t->dock_top ? H - TOUR_EDGE : H - TOUR_DOCK_H - TOUR_DOCK_BOTTOM - 16.0f;
    f32 ceil_y = t->dock_top ? TOUR_DOCK_BOTTOM + TOUR_DOCK_H + 16.0f : TOUR_EDGE;
    // Os lugares, nesta ordem: à direita, à esquerda, embaixo, em cima e os cantos de baixo e de
    // cima; cada um ajustado à janela e ao trilho, e vale o primeiro que não cobre o destaque (com
    // uma folga), ou o que cobre menos (o ajuste à janela podia levar o balão para cima do alvo que
    // ele explica).
    f32 mid_y = (hole.y0 + hole.y1) * 0.5f - bh * 0.5f;
    f32 mid_x = (hole.x0 + hole.x1) * 0.5f - bw * 0.5f;
    V2 spots[] = {
        {hole.x1 + TOUR_GAP, mid_y},
        {hole.x0 - TOUR_GAP - bw, mid_y},
        {mid_x, hole.y1 + TOUR_GAP},
        {mid_x, hole.y0 - TOUR_GAP - bh},
        {W - bw - 2.0f * TOUR_EDGE, floor_y - bh},
        {2.0f * TOUR_EDGE, floor_y - bh},
        {W - bw - 2.0f * TOUR_EDGE, ceil_y},
        {2.0f * TOUR_EDGE, ceil_y},
    };
    Rect guard = {hole.x0 - 8.0f, hole.y0 - 8.0f, hole.x1 + 8.0f, hole.y1 + 8.0f};
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 best = -1.0f;
    for (u32 k = 0; k < ARRAY_COUNT(spots); k++) {
        f32 cx = roundf(f32_clamp(spots[k].x, TOUR_EDGE, MAX(W - bw - TOUR_EDGE, TOUR_EDGE)));
        f32 cy = roundf(f32_clamp(spots[k].y, ceil_y, MAX(floor_y - bh, ceil_y)));
        Rect cover = rect_intersect((Rect) {cx, cy, cx + bw, cy + bh}, guard);
        f32 area = rect_is_empty(cover) ? 0.0f : (cover.x1 - cover.x0) * (cover.y1 - cover.y0);
        if (best < 0.0f || area < best) {
            best = area;
            x = cx;
            y = cy;
        }
        if (area <= 0.0f) {
            break;
        }
    }
    UI_Id id = ui_id(ui, S8("tutorial-balao"));
    bool measured = t->balloon_h > 0.0f;
    f32 bx = ui_anim_f32(ui, id, TOUR_PROP_X, x, measured ? TOUR_MOVE : ui_motion(0));
    f32 by = ui_anim_f32(ui, id, TOUR_PROP_Y, y, measured ? TOUR_MOVE : ui_motion(0));
    // O conteúdo de cada parada entra de novo (desliza 8 dp e aparece).
    f32 enter = ui_anim_f32_from(ui, ui_id_index(ui, S8("tutorial-passo"), t->step), TOUR_PROP_IN,
                                 0.0f, 1.0f, TOUR_TEXT_IN);
    f32 pad = 22.0f;
    f32 inner = bw - 2.0f * pad;
    UI_Style box = {
        .width = ui_fixed(bw),
        .direction = UI_DIRECTION_COLUMN,
        .padding = {.left = pad, .right = pad, .top = 20.0f, .bottom = 20.0f},
        .gap = 14.0f,
        .float_offset = {bx, by},
        .fade = MAX(1.0f - fade, measured ? 0.0f : 1.0f),
    };
    UI_NODE(ui, id, UI_NODE_ABSOLUTE, &box)
    {
        tour_glass(app, -pad, -20.0f, bw, bh, 18.0f);
        if (step->emphasis) {
            // A parada em destaque: a borda sálvia do vidro, e um brilho curto em volta (o sálvia
            // fica no alvo e na borda).
            for (u32 k = 2; k >= 1; k--) {
                f32 grow = 4.0f * (f32) k;
                app_rect(app, -pad - grow, -20.0f - grow, bw + 2.0f * grow, bh + 2.0f * grow,
                         app_alpha(theme->info, 0.04f / (f32) k), 18.0f + grow);
            }
            app_outline_rect(app, -pad, -20.0f, bw, bh, app_alpha(theme->info, 0.0f),
                             app_alpha(theme->info, 0.75f), 18.0f);
        }
        UI_Style content = {
            .width = ui_fixed(inner),
            .direction = UI_DIRECTION_COLUMN,
            .gap = 14.0f,
            .fade = 1.0f - enter,
            .translate = {0.0f, 8.0f * (1.0f - enter)},
        };
        UI_NODE(ui, 0, 0, &content)
        {
            // O ladrilho, a parada e o título. A categoria sai quando o título já a diz
            // ("Assistente" sobre "O assistente": o mesmo substantivo em dois níveis), e o título
            // fica no meio do ladrilho.
            bool kicker_shown = step->emphasis || !tour_title_names(step->title, step->kicker);
            UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(44.0f)})
            {
                app_icon_tile(app, app->icons[step->icon], 0.0f, 0.0f, 44.0f, 18.0f,
                              step->emphasis ? theme->info : theme->text_muted);
                UI_TextStyle kicker =
                    app_text_style(app->fonts.semibold, APP_TYPE_CAPTION, theme->info);
                if (!kicker_shown) {
                    // Só o título.
                } else if (step->emphasis) {
                    // O nome da parada numa pílula sálvia cheia.
                    UI_TextStyle pill =
                        app_text_style(app->fonts.semibold, APP_TYPE_CAPTION, theme->bg);
                    f32 pw = app_measure(&pill, step->kicker) + 16.0f;
                    app_rect(app, 58.0f, 1.0f, pw, 19.0f, theme->info, 9.5f);
                    app_text_fit(app, step->kicker, &pill, 66.0f,
                                 app_baseline_center(app, 1.0f, 19.0f, &pill));
                } else {
                    app_text_box(app, step->kicker, &kicker, 58.0f, 16.0f, inner - 58.0f,
                                 UI_ALIGN_START);
                }
                f32 base = kicker_shown ? 39.0f : app_baseline_center(app, 0.0f, 44.0f, &title);
                app_text_box(app, step->title, &title, 58.0f, base, inner - 58.0f, UI_ALIGN_START);
            }
            // O corpo no degrau da interface (14), com a entrelinha de ~21 dp para as explicações
            // longas.
            UI_TextStyle text =
                app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text_muted);
            text.wrap = UI_WRAP_WORDS;
            text.ellipsis = false;
            text.line_height = 1.25f;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
            {
                ui_text(ui, step->text, &text);
            }
            if (step->point_count > 0) {
                // Numa linha só: a lista dos módulos e os passos sem texto (a configuração).
                tour_points(app, step, inner, modules || step->points[0].text.len == 0);
            }
            app_rule(app, theme->divider);
            bool can_back = tour_can_back(app, step);
            bool unused = false;
            // Nas paradas que soltam o cursor, o botão diz o que ele vai fazer e, enquanto ele faz,
            // "Demonstrando…" (o "Entendi" escondia ações diferentes).
            Str8 next_label = S8("Entendi");
            if (step->on_next && step->beat_count > 0 && t->on_demo) {
                bool started = (t->acted & TOUR_STARTED) != 0;
                next_label = started              ? S8("Demonstrando…")
                             : step->next.len > 0 ? step->next
                                                  : S8("Mostrar");
            }
            tour_buttons(app, inner, next_label, can_back, (Str8) {0}, APP_ICON_COPY, &unused);
        }
    }
    tour_measure(app, id, &t->balloon_h, &t->balloon_step);
}

// O cartão do meio: as boas-vindas (a marca, o título, o texto, os quatro pilares e o começo) ou
// o fim (o que acontece agora).
// Um pilar do cartão do meio (o ícone, o nome e o texto) na coluna de `col` dp; entra depois dos
// de antes.
static void tour_card_pillar(App *app, const App_TourPoint *p, u32 i, f32 col)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    f32 v = ui_anim_f32_from(ui, ui_id_index(ui, S8("tutorial-pilar"), i + 16u * app->tour.step),
                             TOUR_PROP_IN, 0.0f, 1.0f,
                             (UI_Motion) {.duration_ms = 360u, .delay_ms = 140u + 70u * i});
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(col),
                         .direction = UI_DIRECTION_COLUMN,
                         .gap = 6.0f,
                         .fade = 1.0f - v,
                         .translate = {0.0f, 10.0f * (1.0f - v)}})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(30.0f), .height = ui_fixed(30.0f)})
        {
            app_icon(app, app->icons[p->icon], 20.0f, theme->text_muted, 12.0f, 15.0f);
        }
        UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_BODY, theme->text);
        name.wrap = UI_WRAP_WORDS;
        name.ellipsis = false;
        ui_text(ui, p->title, &name);
        UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        body.wrap = UI_WRAP_WORDS;
        body.ellipsis = false;
        body.line_height = 1.25f;
        ui_text(ui, p->text, &body);
    }
}

// O mascote do Claude Code, como o terminal o desenha com os blocos (▐▛███▜▌ / ▝▜█████▛▘ / ▘▘ ▝▝):
// cada caractere é um quadrado de 2 × 2 meias células; aqui, as meias células cheias de cada meia
// linha, de cima para baixo (os olhos são os buracos da segunda). Em (x, y), cada meia célula com
// `w` × `h` dp (a do terminal tem o dobro da altura da largura).
#define TOUR_MASCOT_COLS 18u
#define TOUR_MASCOT_ROWS 5u
#define TOUR_CLAUDE      color_rgba(215, 119, 87, 255) // o laranja do Claude Code

static void tour_mascot(App *app, f32 x, f32 y, f32 w, f32 h, Color color)
{
    static const char *const PIXELS[TOUR_MASCOT_ROWS] = {
        "...############...", //
        "...##.######.##...", //
        ".################.", //
        "...############...", //
        "....#.#....#.#....", //
    };
    for (u32 r = 0; r < TOUR_MASCOT_ROWS; r++) {
        const char *line = PIXELS[r];
        for (u32 c = 0; line[c] != '\0';) {
            if (line[c] != '#') {
                c++;
                continue;
            }
            u32 run = c;
            while (line[run] == '#') {
                run++;
            }
            app_rect(app, x + (f32) c * w, y + (f32) r * h, (f32) (run - c) * w, h, color, 0.0f);
            c = run;
        }
    }
}

// As marcas da OpenAI (Font Awesome Free 7.3.1, CC BY 4.0; uma por tema, ela é monocromática) e do
// Gemini (simple-icons 16.35.0, CC0, com o degradê da marca), PNG de 128 × 128
// (assets/licencas/MARCAS.txt).
static const u8 TOUR_MARK_OPENAI_LIGHT[] = {
#embed "../../assets/images/agente-openai-claro.png"
};
static const u8 TOUR_MARK_OPENAI_DARK[] = {
#embed "../../assets/images/agente-openai-escuro.png"
};
static const u8 TOUR_MARK_GEMINI[] = {
#embed "../../assets/images/agente-gemini.png"
};

// Os três agentes da parada "Ainda não tem um agente?": o nome, quem faz, a conta e o site
// oficial (conferidos em 30/11/2026).
typedef struct Tour_Agent {
    const char *name;
    const char *maker;
    const char *account;
    const char *url;
} Tour_Agent;

static const Tour_Agent TOUR_AGENTS[3] = {
    {"Claude Code", "Anthropic", "Com a sua conta do Claude.",
     "https://claude.com/product/claude-code"},
    {"Codex", "OpenAI", "Com a sua conta do ChatGPT.", "https://learn.chatgpt.com/docs/codex/cli"},
    {"Gemini CLI", "Google", "Com a sua conta do Google.", "https://geminicli.com"},
};

// A marca do agente `i` num quadrado de `side` dp em (x, y): o mascote em blocos do Claude Code
// (mais largo que o quadrado, para ter o peso das outras: ele é baixo), as imagens da OpenAI e do
// Gemini.
static void tour_agent_mark(App *app, u32 i, f32 x, f32 y, f32 side)
{
    if (i == 0) {
        f32 w = roundf(side * 1.4f / (f32) TOUR_MASCOT_COLS * 2.0f) * 0.5f;
        f32 h = 2.0f * w;
        f32 mw = w * (f32) TOUR_MASCOT_COLS;
        tour_mascot(app, x + (side - mw) * 0.5f, y + (side - h * (f32) TOUR_MASCOT_ROWS) * 0.5f, w,
                    h, TOUR_CLAUDE);
        return;
    }
    UI_State *ui = app->ui;
    bool dark = app->theme->dark;
    Str8 file = i == 2 ? str8(TOUR_MARK_GEMINI, sizeof(TOUR_MARK_GEMINI))
                : dark ? str8(TOUR_MARK_OPENAI_DARK, sizeof(TOUR_MARK_OPENAI_DARK))
                       : str8(TOUR_MARK_OPENAI_LIGHT, sizeof(TOUR_MARK_OPENAI_LIGHT));
    i32 px = ui_px_size(ui, side);
    Str8 key = str8_fmt(app->frame_arena, "agente:%u:%d:%d", i, dark ? 1 : 0, px);
    Bitmap image = {0};
    if (!app_image(app, key, file, px, px, &image)) {
        return; // o PNG embutido é conferido nos testes; aqui, só não desenha
    }
    UI_Style box = app_place(x, y, side, side);
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &box)
    {
        ui_image(ui, image, &(UI_ImageStyle) {.width = side, .height = side});
    }
}

// A coluna do agente `i` (sem caixa, como os pilares das boas-vindas): a marca, o nome, quem faz,
// a conta e o botão que abre o site oficial no navegador.
static void tour_agent(App *app, u32 i, f32 col)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Tour_Agent *a = &TOUR_AGENTS[i];
    f32 v = ui_anim_f32_from(ui, ui_id_index(ui, S8("tutorial-agente"), i), TOUR_PROP_IN, 0.0f,
                             1.0f, (UI_Motion) {.duration_ms = 360u, .delay_ms = 140u + 70u * i});
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(col),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_CENTER,
                         .gap = 4.0f,
                         .fade = 1.0f - v,
                         .translate = {0.0f, 10.0f * (1.0f - v)}})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(48.0f), .height = ui_fixed(48.0f)})
        {
            tour_agent_mark(app, i, 0.0f, 0.0f, 48.0f);
        }
        app_space_y(app, 10.0f);
        UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_BODY, theme->text);
        ui_text(ui, str8_cstr(a->name), &name);
        UI_TextStyle meta = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        meta.wrap = UI_WRAP_WORDS;
        meta.ellipsis = false;
        meta.align = UI_ALIGN_CENTER;
        ui_text(ui, str8_fmt(app->frame_arena, "da %s", a->maker), &meta);
        // Duas linhas sempre, para os botões dos três ficarem na mesma altura.
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(col),
                             .height = ui_fixed(2.0f * app_text_line_height(&meta)),
                             .align_x = UI_ALIGN_CENTER})
        {
            ui_text(ui, str8_cstr(a->account), &meta);
        }
        app_space_y(app, 10.0f);
        Str8 label = S8("Abrir o site oficial");
        App_Button open = {
            .kind = APP_BUTTON_SECONDARY,
            .icon = app->icons[APP_ICON_EXTERNAL],
            .icon_size = 12.0f,
            .label = label,
            .text = &app->text.button,
            .box = {.width = ui_fixed(app_measure(&app->text.button, label) + 32.0f + 20.0f),
                    .height = ui_fixed(APP_BUTTON_HEIGHT),
                    .radius = ui_corners_all(APP_BUTTON_RADIUS)},
            .icon_after = true,
            .name = str8_fmt(app->frame_arena, "Abrir o site oficial do %s", a->name),
        };
        if (app_button(app, ui_id_index(ui, S8("tutorial-agente-site"), i), &open).clicked) {
            (void) app_open(app, str8_cstr(a->url));
        }
    }
}

static void tour_card(App *app, const App_TourStep *step, f32 fade)
{
    UI_State *ui = app->ui;
    App_Tutorial *t = &app->tour;
    const App_Theme *theme = app->theme;
    f32 W = tour_window_w(app);
    f32 H = tour_window_h(app);
    bool agents = step->kind == APP_TOUR_AGENTS;
    bool welcome = !agents && step->part == APP_TOUR_SHOW;
    f32 cw = MIN(TOUR_CARD_W, W - 48.0f);
    f32 pad = cw >= 640.0f ? 48.0f : 28.0f;
    f32 inner = cw - 2.0f * pad;
    UI_Id id = ui_id_index(ui, S8("tutorial-cartao"), t->step);
    f32 enter = ui_anim_f32_from(ui, id, TOUR_PROP_IN, 0.0f, 1.0f, TOUR_CARD_IN);
    f32 ease = enter;
    bool measured = t->card_h > 0.0f && t->card_step == t->step + 1u;
    f32 ch = t->card_h > 0.0f ? t->card_h : 520.0f;
    f32 room = H - TOUR_DOCK_H - TOUR_DOCK_BOTTOM - 32.0f;
    if (!measured || W != t->card_room_w || H != t->card_room_h) {
        t->card_level = measured ? t->card_level : 0u;
        if (W != t->card_room_w || H != t->card_room_h) {
            t->card_level = 0;
            t->card_room_w = W;
            t->card_room_h = H;
        }
    } else if (ch > room && t->card_level < 2u) {
        t->card_level++; // mede de novo no quadro seguinte, mais enxuto
        app_request_frame(app);
    }
    bool compact = t->card_level >= 1u;
    bool pillars = t->card_level < 2u;
    f32 y = roundf(MAX((H - TOUR_DOCK_H - TOUR_DOCK_BOTTOM - ch) * 0.5f, 16.0f));
    UI_Style box = {
        .width = ui_fixed(cw),
        .direction = UI_DIRECTION_COLUMN,
        .align_x = UI_ALIGN_CENTER,
        .padding = {.left = pad,
                    .right = pad,
                    .top = compact ? 24.0f : 40.0f,
                    .bottom = compact ? 20.0f : 30.0f},
        .gap = 0.0f,
        .float_offset = {(W - cw) * 0.5f, y},
        .fade = MAX(1.0f - fade, measured ? 1.0f - ease : 1.0f),
        .translate = {0.0f, 14.0f * (1.0f - ease)},
    };
    UI_NODE(ui, id, UI_NODE_ABSOLUTE, &box)
    {
        tour_glass(app, -pad, compact ? -24.0f : -40.0f, cw, ch, 24.0f);
        // A marca com o brilho dela; na dos agentes, o nome da parada em cima do título.
        if (agents) {
            UI_TextStyle kicker = app_text_style(app->fonts.medium, APP_TYPE_META,
                                                 app_tone_style(theme, APP_TONE_INFO).text);
            ui_text(ui, step->kicker, &kicker);
            app_space_y(app, 8.0f);
        } else {
            f32 mark = compact ? 48.0f : 72.0f;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(mark), .height = ui_fixed(mark)})
            {
                app_logo_view(app, ui_id(ui, S8("tutorial-marca")), 0.0f, 0.0f, mark, true, 1.0f);
            }
            app_space_y(app, compact ? 12.0f : 20.0f);
        }
        UI_TextStyle title = app_text_style(app->fonts.serif, welcome ? 34.0f : 30.0f, theme->text);
        if (welcome) {
            UI_NODE(ui, 0, 0, &(UI_Style) {.direction = UI_DIRECTION_ROW})
            {
                ui_text(ui, S8("Bem-vindo ao Mentor"), &title);
                UI_TextStyle brand = title;
                brand.color = theme->accent;
                ui_text(ui, S8("IA"), &brand);
            }
        } else {
            ui_text(ui, step->title, &title);
        }
        app_space_y(app, 14.0f);
        UI_TextStyle text = app_text_style(app->fonts.regular, 16.0f, theme->text_muted);
        text.wrap = UI_WRAP_WORDS;
        text.ellipsis = false;
        text.align = UI_ALIGN_CENTER;
        text.line_height = 1.2f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(MIN(inner, 600.0f))})
        {
            ui_text(ui, step->text, &text);
        }
        app_space_y(app, compact ? 20.0f : 32.0f);
        // Os pilares: lado a lado (sem caixas), com uma régua em cima; no estreito, em duas
        // colunas (compacto) ou um embaixo do outro; sem altura nenhuma, eles saem.
        u32 n = agents ? 0u : pillars ? step->point_count : 0u;
        f32 gap = 28.0f;
        bool row = inner >= 560.0f || n <= 2;
        u32 per_row = row ? MAX(n, 1u) : (compact && inner >= 300.0f ? 2u : 1u);
        f32 col = (inner - gap * (f32) (per_row - 1u)) / (f32) per_row;
        if (n > 0) {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
            {
                app_rule(app, theme->divider);
            }
            app_space_y(app, compact ? 16.0f : 24.0f);
        }
        UI_NODE(
            ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_COLUMN, .gap = 16.0f})
        {
            for (u32 first = 0; first < n; first += per_row) {
                UI_NODE(ui, 0, 0, &(UI_Style) {.direction = UI_DIRECTION_ROW, .gap = gap})
                {
                    for (u32 i = first; i < MIN(first + per_row, n); i++) {
                        tour_card_pillar(app, &step->points[i], i, col);
                    }
                }
            }
        }
        app_space_y(app, n > 0 ? (compact ? 20.0f : 34.0f) : 0.0f);
        // Os três agentes, lado a lado (um embaixo do outro no estreito), e a extensão do VS Code.
        if (agents) {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
            {
                app_rule(app, theme->divider);
            }
            app_space_y(app, compact ? 18.0f : 28.0f);
            bool side_by_side = inner >= 560.0f;
            f32 agent_gap = 24.0f;
            f32 agent_col = side_by_side ? (inner - 2.0f * agent_gap) / 3.0f : inner;
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.direction = side_by_side ? UI_DIRECTION_ROW : UI_DIRECTION_COLUMN,
                                 .gap = side_by_side ? agent_gap : 20.0f})
            {
                for (u32 i = 0; i < ARRAY_COUNT(TOUR_AGENTS); i++) {
                    tour_agent(app, i, agent_col);
                }
            }
            app_space_y(app, compact ? 18.0f : 26.0f);
            UI_TextStyle note =
                app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
            note.wrap = UI_WRAP_WORDS;
            note.ellipsis = false;
            note.align = UI_ALIGN_CENTER;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(MIN(inner, 600.0f))})
            {
                ui_text(ui,
                        S8("Prefere o VS Code? Os três também vêm como extensão oficial dele: na "
                           "aba Extensões, procure por Claude Code, Codex ou Gemini Code Assist."),
                        &note);
            }
            app_space_y(app, compact ? 18.0f : 26.0f);
        }
        // O começo (ou o fim, com as instruções do agente para copiar): o botão à direita.
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(APP_BUTTON_HEIGHT)})
        {
            if (!welcome && !agents) {
                Str8 copy_label = S8("Copiar instruções de configuração");
                App_Button copy = {
                    .kind = APP_BUTTON_SECONDARY,
                    .icon = app->icons[APP_ICON_COPY],
                    .icon_size = 13.0f,
                    .label = copy_label,
                    .text = &app->text.button,
                    .box = app_place(0.0f, 0.0f,
                                     app_measure(&app->text.button, copy_label) + 32.0f + 20.0f,
                                     APP_BUTTON_HEIGHT),
                    .flags = UI_NODE_ABSOLUTE,
                };
                copy.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                if (app_button(app, ui_id(ui, S8("tutorial-copiar")), &copy).clicked) {
                    app->assistant.copy_prompt = true; // o do banco de verdade: o fim já é nele
                }
            }
            Str8 label = welcome ? S8("Começar") : agents ? S8("Continuar") : S8("Concluir");
            f32 w = app_measure(&app->text.button, label) + 32.0f + 22.0f;
            App_Button go = {
                .kind = APP_BUTTON_PRIMARY,
                .icon = app->icons[APP_ICON_ARROW_RIGHT],
                .icon_size = 12.0f,
                .label = label,
                .text = &app->text.button,
                .box = app_place(inner - w, 0.0f, w, APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE,
                .icon_after = true,
            };
            go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("tutorial-comecar")), &go).clicked) {
                t->pending = APP_TOUR_NEXT;
            }
        }
    }
    tour_measure(app, id, &t->card_h, &t->card_step);
}

// As medidas do trilho: o "Sair", os pontos (ou, com muitas paradas, a linha) e o contador (no
// lugar do algarismo mais largo: a fonte não é tabular, e o trilho não muda de largura de uma
// parada para a outra).
#define TOUR_DOTS_MAX 12u    // acima disso, a linha de progresso (46 pontos, 659 dp)
#define TOUR_LINE_W   168.0f // a linha

typedef struct Tour_DockSize {
    f32 skip_w;
    f32 count_w;
    f32 w;
    bool line; // a linha no lugar dos pontos
} Tour_DockSize;

// O contador: "Exemplo · 3 de 11" sobre o exemplo (a demonstração dita o tempo todo), "Questões ·
// 18 de 46" no tour completo (o módulo), "11 de 11" no banco de verdade.
static Str8 tour_dock_where(App *app, const App_TourStep *step, u32 at, u32 total)
{
    const App_Tutorial *t = &app->tour;
    if (t->chapter == APP_TOUR_COMPLETO) {
        Str8 module = APP_SCREENS[step->screen].title;
        return str8_fmt(app->frame_arena, "%.*s · %u de %u", (int) module.len,
                        (const char *) module.data, at, total);
    }
    return str8_fmt(app->frame_arena, "%s%u de %u", t->on_demo ? "Exemplo · " : "", at, total);
}

static Tour_DockSize tour_dock_size(App *app)
{
    const App_Tutorial *t = &app->tour;
    bool leave = t->chapter != APP_TOUR_INICIO; // o da primeira abertura vai até o fim
    Tour_DockSize d = {0};
    d.skip_w = leave ? app_measure(&app->text.button, S8("Sair do tutorial")) + 28.0f : 0.0f;
    u32 steps = app_tour_count_in(t->chapter, t->step, nullptr);
    d.line = steps > TOUR_DOTS_MAX;
    f32 dots = d.line ? TOUR_LINE_W : 29.0f + 14.0f * (f32) (steps - 1u); // o atual: 22 + 7
    UI_TextStyle count = app_text_style(app->fonts.medium, 12.5f, app->theme->text_faint);
    // O prefixo mais largo (o "Exemplo · ", ou o maior nome de módulo no tour completo).
    f32 prefix = app_measure(&count, S8("Exemplo · "));
    if (t->chapter == APP_TOUR_COMPLETO) {
        prefix = 0.0f;
        for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
            prefix = MAX(prefix, app_measure(&count, APP_SCREENS[s].title));
        }
        prefix += app_measure(&count, S8(" · "));
    }
    for (u32 digit = '0'; digit <= '9'; digit++) {
        u8 c = (u8) digit;
        u8 widest[] = {c, c, ' ', 'd', 'e', ' ', c, c};
        d.count_w = MAX(d.count_w, app_measure(&count, str8(widest, sizeof(widest))));
    }
    d.count_w += prefix;
    d.w = 22.0f + (leave ? d.skip_w + 14.0f : 0.0f) + dots + 10.0f + d.count_w + 22.0f;
    return d;
}

// O trilho do tutorial no lugar dele (`top`: em cima, quando o destaque ocupa a parte de baixo).
static Rect tour_dock_rect(App *app, const App_TourStep *step, bool top)
{
    f32 W = tour_window_w(app);
    (void) step;
    f32 w = tour_dock_size(app).w;
    f32 y0 = top ? TOUR_DOCK_BOTTOM : tour_window_h(app) - TOUR_DOCK_BOTTOM - TOUR_DOCK_H;
    return rect_xywh((W - w) * 0.5f, y0, w, TOUR_DOCK_H);
}

// Onde o trilho fica nesta parada: embaixo, ou em cima quando o destaque desce até ele (e cabe
// livre em cima); sem lugar livre, o destaque para antes dele. Devolve o destaque, cortado se
// preciso.
static Rect tour_dock_place(App *app, const App_TourStep *step, Rect hole)
{
    App_Tutorial *t = &app->tour;
    t->dock_top = false;
    if (step->kind != APP_TOUR_SPOT) {
        return hole;
    }
    constexpr f32 GAP = 12.0f;
    Rect below = tour_dock_rect(app, step, false);
    bool hits_below = hole.x1 > below.x0 && hole.x0 < below.x1 && hole.y1 > below.y0 - GAP;
    if (!hits_below) {
        return hole;
    }
    Rect above = tour_dock_rect(app, step, true);
    bool hits_above = hole.x1 > above.x0 && hole.x0 < above.x1 && hole.y0 < above.y1 + GAP;
    if (!hits_above) {
        t->dock_top = true;
        return hole;
    }
    hole.y1 = MAX(hole.y0 + 40.0f, below.y0 - GAP);
    return hole;
}

// O trilho: um ponto por passo (o atual alongado; os feitos mais claros), a apresentação e a
// configuração separadas, e o "Pular para a configuração" enquanto a apresentação dura. Embaixo,
// ou em cima quando o destaque precisa da parte de baixo (desliza de um lugar ao outro).
static void tour_dock(App *app, const App_TourStep *step, f32 fade)
{
    UI_State *ui = app->ui;
    const App_Tutorial *t = &app->tour;
    const App_Theme *theme = app->theme;
    bool leave = t->chapter != APP_TOUR_INICIO;
    Tour_DockSize size = tour_dock_size(app);
    UI_TextStyle count = app_text_style(app->fonts.medium, 12.5f, theme->text_faint);
    u32 at_step = 0;
    u32 total = app_tour_count_in(t->chapter, t->step, &at_step);
    Str8 where = tour_dock_where(app, step, at_step + 1u, total);
    Rect at = tour_dock_rect(app, step, t->dock_top);
    f32 w = size.w;
    f32 y0 = ui_anim_f32(ui, ui_id(ui, S8("tutorial-trilho-lugar")), TOUR_PROP_Y, at.y0, TOUR_MOVE);
    UI_Style box = app_place(at.x0, y0, w, TOUR_DOCK_H);
    box.fade = 1.0f - fade;
    UI_NODE(ui, ui_id(ui, S8("tutorial-trilho")), UI_NODE_ABSOLUTE, &box)
    {
        tour_glass(app, 0.0f, 0.0f, w, TOUR_DOCK_H, TOUR_DOCK_H * 0.5f);
        f32 x = 22.0f;
        if (leave) {
            App_Button jump = {
                .kind = APP_BUTTON_GHOST,
                .label = S8("Sair do tutorial"),
                .text = &app->text.button,
                .box = app_place(x - 12.0f, (TOUR_DOCK_H - 34.0f) * 0.5f, size.skip_w, 34.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            jump.box.radius = ui_corners_all(17.0f);
            if (app_button(app, ui_id(ui, S8("tutorial-sair")), &jump).clicked) {
                app->tour.pending = APP_TOUR_SKIP;
            }
            x += size.skip_w + 14.0f - 12.0f;
            app_rect(app, x - 8.0f, 14.0f, 1.0f, TOUR_DOCK_H - 28.0f, theme->divider, 0.0f);
        }
        if (size.line) {
            // Muitas paradas: a linha do quanto já foi, em vez de uma régua de pontos.
            f32 done = TOUR_LINE_W * (f32) (at_step + 1u) / (f32) MAX(total, 1u);
            f32 shown = ui_anim_f32(ui, ui_id(ui, S8("tutorial-linha")), TOUR_PROP_W, done,
                                    ui_motion(UI_DURATION_LONG));
            app_rect(app, x, (TOUR_DOCK_H - 4.0f) * 0.5f, TOUR_LINE_W, 4.0f, theme->track_strong,
                     2.0f);
            app_rect(app, x, (TOUR_DOCK_H - 4.0f) * 0.5f, shown, 4.0f, theme->text, 2.0f);
            x += TOUR_LINE_W + 7.0f;
        }
        for (u32 k = 0; !size.line && k < total; k++) {
            UI_Id dot_id = ui_id_index(ui, S8("tutorial-ponto"), k);
            f32 dw = ui_anim_f32(ui, dot_id, TOUR_PROP_W, k == at_step ? 22.0f : 7.0f,
                                 ui_motion(UI_DURATION_LONG));
            Color c = k == at_step  ? theme->text
                      : k < at_step ? app_alpha(theme->text_muted, 0.85f)
                                    : theme->track_strong;
            app_rect(app, x, (TOUR_DOCK_H - 7.0f) * 0.5f, dw, 7.0f,
                     ui_anim_color(ui, dot_id, TOUR_PROP_IN, c, ui_motion(UI_DURATION_LONG)), 3.5f);
            x += dw + 7.0f;
        }
        app_text_box(app, where, &count, x + 10.0f,
                     app_baseline_center(app, 0.0f, TOUR_DOCK_H, &count), size.count_w,
                     UI_ALIGN_START);
    }
}

// O centro (dp) da âncora `anchor` no último layout; false se ela não está na tela.
static bool tour_anchor_center(App *app, App_Anchor anchor, V2 *center)
{
    Rect r = tour_anchor_rect(app, anchor);
    if (rect_is_empty(r)) {
        return false;
    }
    *center = v2((r.x0 + r.x1) * 0.5f / app->scale, (r.y0 + r.y1) * 0.5f / app->scale);
    return true;
}

// O cursor simulado: entra perto do primeiro alvo, desliza até cada um, aperta (encolhe um pouco e
// solta uma onda) e descansa; some devagar depois do último. A conta do tempo é a de
// app_tour_script, que faz os cliques.
static void tour_cursor(App *app, const App_TourStep *step)
{
    App_Tutorial *t = &app->tour;
    if (!app_tour_running(t, step) || app->time_us < t->script_at_us) {
        return;
    }
    u64 elapsed = app->time_us - t->script_at_us;
    u32 beat = 0;
    while (beat + 1u < step->beat_count && elapsed >= app_tour_beat_at(step, beat + 1u)) {
        beat++;
    }
    f32 within = (f32) (elapsed - app_tour_beat_at(step, beat));
    V2 to = t->cursor;
    bool found = tour_anchor_center(app, step->beats[beat].target, &to);
    V2 from = to;
    if (beat > 0) {
        (void) tour_anchor_center(app, step->beats[beat - 1u].target, &from);
    } else {
        from = v2(to.x + 150.0f, to.y + 110.0f); // entra de baixo, à direita
    }
    if (!found && beat == 0) {
        return; // o alvo ainda não está na tela
    }
    f32 m = f32_clamp(within / (f32) TOUR_MOVE_US, 0.0f, 1.0f);
    // Com "Reduzir movimento", o cursor aparece já em cada alvo, sem deslizar, apertar nem a onda;
    // a demonstração e o tempo de cada gesto ficam.
    bool still = app->state.reduce_motion;
    f32 ease = still ? 1.0f : 0.5f - 0.5f * cosf(m * 3.14159265f);
    V2 at = v2(from.x + (to.x - from.x) * ease, from.y + (to.y - from.y) * ease);
    t->cursor = at;
    f32 press =
        still ? 0.0f : f32_clamp((within - (f32) TOUR_MOVE_US) / (f32) TOUR_PRESS_US, 0.0f, 1.0f);
    f32 end = (f32) app_tour_beat_at(step, step->beat_count);
    f32 alpha = f32_clamp((f32) elapsed / 220000.0f, 0.0f, 1.0f) *
                (1.0f - f32_clamp(((f32) elapsed - end) / 500000.0f, 0.0f, 1.0f));
    if (alpha <= 0.0f) {
        return;
    }
    Color light = color_rgba(255, 255, 255, 255);
    if (press > 0.0f && press < 1.0f) {
        f32 r = 6.0f + 20.0f * press;
        UI_Style wave = app_place(at.x - r, at.y - r, 2.0f * r, 2.0f * r);
        wave.border_color = app_alpha(light, 0.55f * (1.0f - press) * alpha);
        wave.border_width = 2.0f;
        wave.border_fractional = true;
        wave.radius = ui_corners_all(r);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &wave) {}
    }
    // A seta com a ponta em `at`: a sombra, o contorno escuro e o corpo claro.
    f32 squeeze = press > 0.0f && press < 1.0f ? 1.0f - 0.12f * sinf(press * 3.14159265f) : 1.0f;
    f32 size = 22.0f * squeeze;
    V2 c = v2(at.x + size * 0.30f, at.y + size * 0.47f);
    app_icon_ex(app, app->icons[APP_ICON_ARROW_POINTER], size + 5.0f, color_rgba(0, 0, 0, 255),
                c.x + 1.0f, c.y + 2.0f, 1.0f, 0.35f * alpha);
    app_icon_ex(app, app->icons[APP_ICON_ARROW_POINTER], size + 3.0f, color_rgba(10, 14, 18, 255),
                c.x, c.y, 1.0f, alpha);
    app_icon_ex(app, app->icons[APP_ICON_ARROW_POINTER], size, light, c.x, c.y, 1.0f, alpha);
}

// A cena do terminal no lugar do balão (app_tutorial_terminal.c).
static void tour_scene(App *app, const App_TourStep *step, f32 fade);

// A camada inteira, por cima de tudo (app_shell a chama por último).
static void app_tutorial_layer(App *app)
{
    App_Tutorial *t = &app->tour;
    if (!t->active) {
        return;
    }
    UI_State *ui = app->ui;
    const App_TourStep *step = app_tour_step(t->step);
    UI_Id layer = ui_id(ui, S8("tutorial"));
    f32 fade = ui_anim_f32_from(ui, layer, TOUR_PROP_IN, 0.0f, t->leaving ? 0.0f : 1.0f,
                                ui_motion(t->leaving ? 300u : 360u));
    tour_scroll_into_view(app, step);
    Rect target = tour_dock_place(app, step, tour_target(app, step));
    UI_Id hole_id = ui_id(ui, S8("tutorial-destaque"));
    Rect hole = {
        ui_anim_f32(ui, hole_id, TOUR_PROP_X, target.x0, TOUR_MOVE),
        ui_anim_f32(ui, hole_id, TOUR_PROP_Y, target.y0, TOUR_MOVE),
        ui_anim_f32(ui, hole_id, TOUR_PROP_W, target.x1, TOUR_MOVE),
        ui_anim_f32(ui, hole_id, TOUR_PROP_H, target.y1, TOUR_MOVE),
    };
    if (t->pulse_step != t->step + 1u) {
        t->pulse_on =
            t->pulse_step == 0 || step->kind != APP_TOUR_SPOT || step->anchor != t->pulse_anchor;
        t->pulse_step = t->step + 1u;
        t->pulse_anchor = step->kind == APP_TOUR_SPOT ? step->anchor : APP_ANCHOR_COUNT;
    }
    f32 pulse = 0.0f;
    if (step->kind == APP_TOUR_SPOT && t->pulse_on &&
        app->time_us - t->step_at_us < TOUR_PULSE_US && !app->state.reduce_motion) {
        // Começa depois que o destaque chega (o movimento leva ~380 ms).
        f32 since = (f32) (app->time_us - t->step_at_us) / (f32) TOUR_PULSE_US;
        pulse = f32_clamp((since - 0.24f) / 0.76f, 0.0f, 1.0f);
        app_request_frame(app);
    }
    f32 W = tour_window_w(app);
    f32 H = tour_window_h(app);
    UI_ModalStyle modal = {
        .scrim = 0,
        .box = {.width = ui_fixed(W), .height = ui_fixed(H)},
        .top = 0.0f,
        .opacity = fade,
        .closing = t->leaving,
    };
    // O menu e o conteúdo têm cada um o seu véu: o destaque fica no que a parada mostra, e o item
    // do menu da tela dela ganha um recorte próprio (para não confundir onde se está).
    f32 menu_w = MIN(app->layout.menu, W);
    bool in_menu = step->kind == APP_TOUR_SPOT && (target.x0 + target.x1) * 0.5f < menu_w;
    Rect item = {0};
    if (!in_menu && t->menu_screen < APP_SCREEN_COUNT) {
        Rect r = ui_rect(ui, t->anchors[APP_ANCHOR_MENU_ITEM]);
        if (!rect_is_empty(r)) {
            item = (Rect) {r.x0 / app->scale - 3.0f, r.y0 / app->scale - 3.0f,
                           r.x1 / app->scale + 3.0f, r.y1 / app->scale + 3.0f};
            UI_Id item_id = ui_id(ui, S8("tutorial-item"));
            item = (Rect) {
                ui_anim_f32(ui, item_id, TOUR_PROP_X, item.x0, TOUR_MOVE),
                ui_anim_f32(ui, item_id, TOUR_PROP_Y, item.y0, TOUR_MOVE),
                ui_anim_f32(ui, item_id, TOUR_PROP_W, item.x1, TOUR_MOVE),
                ui_anim_f32(ui, item_id, TOUR_PROP_H, item.y1, TOUR_MOVE),
            };
        }
    }
    (void) ui_modal_begin(ui, layer, &modal);
    // A camada é um diálogo, com o título da parada e onde se está (o leitor de tela ouvia a
    // explicação misturada aos controles da tela de trás).
    {
        u32 at_step = 0;
        u32 total = app_tour_count_in(t->chapter, t->step, &at_step);
        Str8 title = step->kind == APP_TOUR_CARD && step->part == APP_TOUR_SHOW
                         ? S8("Bem-vindo ao MentorIA")
                         : step->title;
        ui_semantic(ui, &(UI_Semantic) {
                            .role = UI_ROLE_DIALOG,
                            .name = str8_fmt(app->frame_arena, "Tutorial: %.*s", (int) title.len,
                                             (const char *) title.data),
                            .description = str8_fmt(app->frame_arena, "%sParada %u de %u",
                                                    t->on_demo ? "Com dados de exemplo. " : "",
                                                    at_step + 1u, total),
                        });
    }
    tour_veil(app, (Rect) {0.0f, 0.0f, menu_w, H}, in_menu ? hole : item,
              in_menu ? TOUR_HOLE_RADIUS : 10.0f, in_menu ? pulse : 0.0f, in_menu);
    tour_veil(app, (Rect) {menu_w, 0.0f, W, H}, in_menu ? (Rect) {0} : hole, TOUR_HOLE_RADIUS,
              in_menu ? 0.0f : pulse, true);
    if (step->kind == APP_TOUR_CARD || step->kind == APP_TOUR_AGENTS) {
        tour_card(app, step, fade);
    } else if (step->kind == APP_TOUR_SCENE) {
        tour_scene(app, step, fade);
    } else {
        tour_balloon(app, step, target, fade);
    }
    tour_dock(app, step, fade);
    // Os avisos ficam por cima do véu, acima do trilho (o "Instruções copiadas", o edital enviado).
    if (!t->on_demo) { // sobre o exemplo, nenhuma notificação (o fim, já no banco de verdade, tem)
        app_notifs_inside_at(app, t->dock_top ? 0.0f : -(TOUR_DOCK_BOTTOM + TOUR_DOCK_H + 12.0f));
    }
    tour_cursor(app, step);
    ui_modal_end(ui);
    if (t->leaving && fade <= 0.0f) {
        app_tour_end_if_gone(app);
    }
}

// ---- As bússolas --------------------------------------------------------------------------------
// O farol no canto de cima das telas dos módulos, enquanto o tour completo não foi visto nem
// ignorado (o modelo em app_tour_beacon_chapter): o círculo de vidro com a bússola sálvia e um
// brilho que respira; um ponto de luz dá uma volta nele a cada 8 s, e na primeira vez na tela a
// dica aparece ao lado por alguns segundos. O clique abre o cartão (um popover): o que o tour
// mostra, "Ignorar" (some de vez) e "Começar".

#define TOUR_BEACON_D        42.0f
#define TOUR_BEACON_EDGE     22.0f
#define TOUR_BEACON_TOP      12.0f
#define TOUR_BEACON_CYCLE_US 8000000u // uma volta do ponto de luz a cada 8 s
#define TOUR_BEACON_ORBIT_US 2400000u
#define TOUR_BEACON_HINT_US  6000000u // a dica da primeira visita
#define TOUR_BEACON_CARD_W   360.0f

static UI_Id tour_beacon_id(void) { return ui_id_in(0, S8("tutorial-bussola")); }

// O cartão da bússola do tutorial `chapter`, embaixo dela.
static void tour_beacon_card(App *app, u32 chapter)
{
    UI_State *ui = app->ui;
    App_TourBeacons *b = &app->tour.beacons;
    const App_Theme *theme = app->theme;
    const App_TourChapterInfo *info = &APP_TOUR_CHAPTERS[chapter];
    constexpr f32 PAD = 20.0f;
    constexpr f32 H = 300.0f;
    f32 inner = TOUR_BEACON_CARD_W - 2.0f * PAD;
    UI_Id id = ui_id(ui, S8("tutorial-bussola-cartao"));
    f32 shown = ui_anim_f32_from(ui, id, TOUR_PROP_IN, 0.0f, 1.0f, ui_motion(UI_DURATION_FAST));
    UI_PopoverStyle style = {
        .box =
            {
                .width = ui_fixed(TOUR_BEACON_CARD_W),
                .height = ui_fixed(H),
                .padding = {PAD, PAD, PAD, PAD},
                .background = app_alpha(theme->dark ? app_over(theme->card, theme->sidebar, 0.35f)
                                                    : theme->card,
                                        0.99f),
                .border_color = theme->dark ? app_alpha(color_rgba(255, 255, 255, 255), 0.11f)
                                            : theme->border_strong,
                .border_width = 1.0f,
                .radius = ui_corners_all(16.0f),
            },
        .anchor = ui_rect(ui, tour_beacon_id()),
        .gap = 12.0f,
        .margin = 14.0f,
        .opacity = shown,
        .offset_y = -6.0f * (1.0f - shown),
    };
    UI_PopoverSignal signal = ui_popover_begin(ui, id, &style);
    {
        UI_TextStyle kicker = app_text_style(app->fonts.semibold, 12.5f, theme->info);
        app_text_fit(app, str8_cstr(info->name), &kicker, 0.0f, 12.0f);
        UI_TextStyle title = app_text_style(app->fonts.semibold, 18.0f, theme->text);
        app_text_fit(app,
                     chapter == APP_TOUR_COMPLETO ? S8("Conheça o MentorIA")
                                                  : S8("Como esta tela funciona"),
                     &title, 0.0f, 37.0f);
        UI_TextStyle meta = app_text_style(app->fonts.regular, 12.5f, theme->text_faint);
        app_text_fit(app,
                     str8_fmt(app->frame_arena, "%u passos · com dados de exemplo",
                              app_tour_count_in(chapter, APP_TOUR_STEP_COUNT, nullptr)),
                     &meta, 0.0f, 57.0f);
        app_rect(app, 0.0f, 74.0f, inner, 1.0f, theme->divider, 0.0f);
        for (u32 i = 0; i < 3; i++) {
            f32 y = 90.0f + 44.0f * (f32) i;
            app_icon(app, app_icon_for_name(app, str8_cstr(info->items[i][0])), 14.0f,
                     theme->text_muted, 10.0f, y + 11.0f);
            UI_TextStyle name = app_text_style(app->fonts.semibold, 14.0f, theme->text);
            app_text_box(app, str8_cstr(info->items[i][1]), &name, 30.0f, y + 13.0f, inner - 30.0f,
                         UI_ALIGN_START);
            UI_TextStyle body = app_text_style(app->fonts.regular, 13.0f, theme->text_muted);
            app_text_box(app, str8_cstr(info->items[i][2]), &body, 30.0f, y + 31.0f, inner - 30.0f,
                         UI_ALIGN_START);
        }
        app_rect(app, 0.0f, 218.0f, inner, 1.0f, theme->divider, 0.0f);
        const UI_TextStyle *button = &app->text.button;
        Str8 go = S8("Começar");
        f32 go_w = app_measure(button, go) + 32.0f + 22.0f;
        App_Button show = {
            .kind = APP_BUTTON_PRIMARY,
            .icon = app->icons[APP_ICON_ARROW_RIGHT],
            .icon_size = 12.0f,
            .icon_after = true,
            .label = go,
            .text = button,
            .box = app_place(inner - go_w, 230.0f, go_w, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        show.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("tutorial-bussola-mostrar")), &show).clicked) {
            b->start = (u8) (chapter + 1u);
            app_request_frame(app);
        }
        Str8 later = S8("Ignorar");
        App_Button skip = {
            .kind = APP_BUTTON_GHOST,
            .label = later,
            .text = button,
            .box = app_place(-10.0f, 230.0f, app_measure(button, later) + 32.0f, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        skip.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("tutorial-bussola-ignorar")), &skip).clicked) {
            app_tour_mark_seen(app, chapter, true); // some de vez (o painel ainda o começa)
            b->card_open = false;
        }
    }
    ui_popover_end(ui);
    if (signal.dismissed || signal.escape) {
        b->card_open = false;
    }
}

// A bússola da tela, por cima dela (app_shell a chama depois do assistente).
static void app_tour_beacon_layer(App *app)
{
    App_TourBeacons *b = &app->tour.beacons;
    u32 chapter = app_tour_beacon_chapter(app);
    if (chapter >= APP_TOUR_CHAPTER_COUNT) {
        b->card_open = false;
        b->shown_screen = APP_SCREEN_COUNT;
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    u16 bit = (u16) (1u << chapter);
    if ((b->hinted & bit) == 0) {
        b->hinted |= bit;
        b->hint_chapter = (u8) chapter;
        b->hint_at_us = app->time_us;
    }
    if (b->card_open && b->card_chapter != chapter) {
        b->card_open = false;
    }
    if (b->shown_screen != app->state.screen) {
        b->shown_screen = (u8) app->state.screen;
        b->shown_at_us = app->time_us;
    }
    // Parada depois do começo da visita, com a janela longe ou com "Reduzir movimento": o app
    // parado não desenha por ela.
    bool still = !app_attention(app, b->shown_at_us);
    u64 now = app->time_us;
    UI_Id id = tour_beacon_id();
    UI_Signal signal = ui_signal(ui, id);
    if (signal.clicked) {
        b->card_open = !b->card_open;
        b->card_chapter = (u8) chapter;
    }
    bool open = b->card_open;
    f32 hover = ui_anim_f32(ui, id, TOUR_PROP_W, signal.hovered || open ? 1.0f : 0.0f,
                            ui_motion(UI_DURATION_FAST));
    constexpr f32 D = TOUR_BEACON_D;
    UI_Style anchor = {
        .width = ui_fixed(D),
        .height = ui_fixed(D),
        .float_align_x = UI_ALIGN_END,
        .float_align_y = UI_ALIGN_START,
        .float_offset = {-TOUR_BEACON_EDGE, TOUR_BEACON_TOP},
    };
    // A dica da primeira visita, à esquerda: entra, fica e sai.
    u64 since_hint = now - b->hint_at_us;
    f32 hint = 0.0f;
    if (b->hint_chapter == chapter && since_hint < TOUR_BEACON_HINT_US && !open) {
        f32 t = (f32) since_hint / 1e6f;
        hint = f32_clamp(MIN(t / 0.35f, ((f32) TOUR_BEACON_HINT_US / 1e6f - t) / 0.5f), 0.0f, 1.0f);
        app_wake_at(app, b->hint_at_us + TOUR_BEACON_HINT_US);
    }
    // Com o mouse em cima ou o foco do teclado nela, a dica diz o que ela é, a qualquer hora
    // (passados os 6 s, o sentido dependia de lembrar).
    bool asked = (signal.hovered || signal.focus_visible) && !open;
    Str8 hint_text =
        hint > 0.0f ? S8("Novo por aqui? Veja como funciona") : S8("Tour completo do MentorIA");
    hint = asked ? 1.0f : hint;
    // O ponto de luz: uma volta a cada ciclo, enquanto ela não assenta.
    u64 cycle = now % TOUR_BEACON_CYCLE_US;
    bool orbiting = !still && !open && cycle < TOUR_BEACON_ORBIT_US;
    UI_NODE(ui, id, UI_NODE_FLOATING | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &anchor)
    {
        ui_semantic(ui, &(UI_Semantic) {
                            .role = UI_ROLE_BUTTON,
                            .name = S8("Tour completo do MentorIA"),
                            .states = open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED,
                        });
        // Um ciclo inteiro do seno por volta do resto (2π / 2,6 s), sem emenda.
        f32 glow = still ? 0.5f : 0.5f + 0.5f * sinf((f32) (now % 2416610u) / 1e6f * 2.6f);
        f32 r = D * 0.5f + 9.0f;
        app_rect(app, D * 0.5f - r, D * 0.5f - r, 2.0f * r, 2.0f * r,
                 app_alpha(theme->info, open ? 0.10f : 0.05f + 0.09f * glow + 0.05f * hover), r);
        tour_glass(app, 0.0f, 0.0f, D, D, D * 0.5f);
        app_outline_rect(app, 0.0f, 0.0f, D, D,
                         app_alpha(theme->info, open ? 0.20f : 0.12f + 0.06f * hover),
                         app_alpha(theme->info, open ? 0.85f : 0.5f + 0.3f * hover), D * 0.5f);
        app_icon(app, app->icons[APP_ICON_COMPASS], 19.0f, theme->info, D * 0.5f, D * 0.5f);
        if (orbiting) {
            constexpr u32 TRAIL = 9;
            f32 head = (f32) cycle / (f32) TOUR_BEACON_ORBIT_US * 6.2831853f - 1.5707963f;
            f32 fade = f32_clamp(
                MIN((f32) cycle / 300000.0f, (f32) (TOUR_BEACON_ORBIT_US - cycle) / 300000.0f),
                0.0f, 1.0f);
            for (u32 i = 0; i < TRAIL; i++) {
                f32 a = head - (f32) i * 0.23f;
                f32 orbit = D * 0.5f + 5.0f;
                f32 size = 5.0f - 0.38f * (f32) i;
                app_rect(app, D * 0.5f + cosf(a) * orbit - size * 0.5f,
                         D * 0.5f + sinf(a) * orbit - size * 0.5f, size, size,
                         app_alpha(theme->info, fade * (1.0f - (f32) i / (f32) TRAIL)),
                         size * 0.5f);
            }
        }
        if (hint > 0.0f) {
            UI_TextStyle say = app_text_style(app->fonts.medium, 13.0f, theme->text);
            Str8 text = hint_text;
            f32 hw = app_measure(&say, text) + 30.0f;
            f32 hx = -14.0f - hw + 10.0f * (1.0f - hint);
            UI_Style tip = app_place(hx, D * 0.5f - 16.0f, hw, 32.0f);
            tip.fade = 1.0f - hint;
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE | UI_NODE_PASSTHROUGH, &tip)
            {
                tour_glass(app, 0.0f, 0.0f, hw, 32.0f, 16.0f);
                app_text_fit(app, text, &say, 15.0f, app_baseline_center(app, 0.0f, 32.0f, &say));
                app_rect(app, hw + 4.0f, 14.0f, 5.0f, 4.0f, app_alpha(theme->info, 0.8f), 2.0f);
            }
        }
    }
    if (open) {
        tour_beacon_card(app, chapter);
    }
    // O brilho respira e o ponto de luz anda: os quadros só enquanto há movimento (no resto do
    // ciclo, um acordar para a próxima volta).
    if (!still && (orbiting || hint > 0.0f || hover > 0.0f)) {
        app_request_frame(app);
    } else if (!still) {
        app_wake_at(app, now - cycle + TOUR_BEACON_CYCLE_US);
    }
}

// O painel Tutoriais de Configurações: um botão por módulo, que começa o tutorial dele (o ponto
// sálvia nos ainda não vistos).
static void app_tour_panel(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_TourBeacons *b = &app->tour.beacons;
    app_tour_seen_load(app);
    f32 inner = app_panel_inner(width);
    UI_Style panel = app_panel(app, width);
    constexpr u32 FIRST = APP_TOUR_CRONOGRAMA; // os de cada módulo (o completo fica no cabeçalho)
    constexpr u32 COUNT = APP_TOUR_CHAPTER_COUNT - FIRST;
    u32 columns = inner >= 900.0f ? 4u : inner >= 460.0f ? 2u : 1u;
    u32 rows = (COUNT + columns - 1u) / columns;
    constexpr f32 GAP = 12.0f;
    constexpr f32 ROW = 44.0f;
    f32 cell = (inner - GAP * (f32) (columns - 1u)) / (f32) columns;
    UI_NODE(ui, 0, 0, &panel)
    {
        app_anchor_fill(app, APP_ANCHOR_CONFIG_TUTORIALS, APP_PANEL_PAD_X);
        // O tour completo à direita; embaixo, o de cada módulo, mais detalhado.
        Str8 label = S8("Fazer o tour completo");
        f32 w = app_measure(&app->text.button, label) + 32.0f + 22.0f;
        Str8 subtitle = S8("Conheça o app inteiro ou reveja um módulo");
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .height =
                                 ui_fixed(app_panel_head_height(app, subtitle, inner - w - 24.0f))})
        {
            // Secundário: o primário de Configurações é o próximo passo (configuracoes_editais.c).
            App_Button tour = {
                .kind = APP_BUTTON_SECONDARY,
                .icon = app->icons[APP_ICON_COMPASS],
                .icon_size = 14.0f,
                .label = label,
                .text = &app->text.button,
                .box = app_place(inner - w, (APP_PANEL_HEAD - APP_BUTTON_HEIGHT) * 0.5f, w,
                                 APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE,
            };
            tour.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("tutorial-completo")), &tour).clicked) {
                b->start = APP_TOUR_COMPLETO + 1u;
                app_request_frame(app);
            }
            app_panel_head_wrapped(app, APP_ICON_COMPASS, theme->text_muted, S8("Tutoriais"),
                                   (Str8) {0}, subtitle, inner - w - 24.0f);
        }
        app_space_y(app, 16.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .height = ui_fixed((f32) rows * ROW + (f32) (rows - 1u) * GAP)})
        {
            for (u32 i = 0; i < COUNT; i++) {
                u32 chapter = FIRST + i;
                const App_TourChapterInfo *info = &APP_TOUR_CHAPTERS[chapter];
                u32 row = i / columns; // a linha do botão na grade
                f32 x = (cell + GAP) * (f32) (i % columns);
                f32 y = (ROW + GAP) * (f32) row;
                // Quietos: o fantasma sobre um fundo discreto, sem a grade de contornos competir
                // com os controles da página; o alvo de 44 e o foco ficam.
                bool unseen = (b->seen & (1u << chapter)) == 0;
                app_rect(app, x, y, cell, ROW,
                         app_alpha(theme->overlay, theme->dark ? 0.045f : 0.04f),
                         APP_BUTTON_RADIUS);
                Str8 name = str8_cstr(info->name);
                // Quantas paradas ele tem, discreto à direita: o compromisso de cada escolha (de 4
                // a 18, todos com o mesmo peso).
                u32 steps = app_tour_count_in(chapter, APP_TOUR_STEP_COUNT, nullptr);
                Str8 count = str8_fmt(app->frame_arena, "%u passos", steps);
                App_Button button = {
                    .kind = APP_BUTTON_GHOST,
                    .icon = app->icons[info->icon],
                    .icon_size = 14.0f,
                    .label = name,
                    .text = &app->text.button,
                    .box = app_place(x, y, cell, ROW),
                    .flags = UI_NODE_ABSOLUTE,
                    // O ponto sálvia diz "ainda não visto": a dica explica, e o leitor de tela
                    // ouve.
                    .tip = unseen ? S8("Ainda não visto") : (Str8) {0},
                    .name = str8_fmt(app->frame_arena, "%.*s, %.*s%s", (int) name.len,
                                     (const char *) name.data, (int) count.len,
                                     (const char *) count.data, unseen ? ", ainda não visto" : ""),
                };
                button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                if (app_button(app, ui_id_index(ui, S8("tutorial-capitulo"), chapter), &button)
                        .clicked) {
                    b->start = (u8) (chapter + 1u);
                    app_request_frame(app);
                }
                if (unseen) {
                    app_rect(app, x + cell - 16.0f, y + ROW * 0.5f - 4.0f, 8.0f, 8.0f,
                             app_alpha(theme->info, 0.9f), 4.0f);
                }
                if (cell >= 220.0f) {
                    UI_TextStyle meta =
                        app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_faint);
                    app_text_box(app, count, &meta, x,
                                 y + app_baseline_center(app, 0.0f, ROW, &meta),
                                 cell - (unseen ? 28.0f : 14.0f), UI_ALIGN_END);
                }
            }
        }
    }
}
