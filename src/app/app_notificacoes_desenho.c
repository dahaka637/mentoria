// app_notificacoes_desenho.c — o desenho das notificações (o modelo em app_notificacoes.c;
// docs/design-visual.md, "Notificações"): o cartão compacto da pilha de dentro (embaixo, no centro
// da coluna: a barra de cor à esquerda, o ícone, o título, o texto, o fechar, a ação e o tempo) e o
// cartão rico da pilha de fora (no canto da área de trabalho: a marca, a hora, o ícone grande, o
// título, o texto, o contexto, a ação e o "Dispensar", a barra do tempo ou do progresso, o brilho
// da cor do tipo em volta). As duas pilhas animam a entrada, a saída e o lugar de cada cartão.

// ---- O tipo: a cor e o ícone --------------------------------------------------------------------

// A cor do tipo no tema do quadro: o verde, o sálvia, o âmbar e o vermelho do tema. O processamento
// é o sálvia da informação, como "Trabalhando" e "Em análise" no resto do app; o anel o distingue
// (o violeta era um tom fora dos papéis).
static Color app_notif_color(const App *app, App_NotifKind kind)
{
    const App_Theme *t = app->theme;
    switch (kind) {
    case APP_NOTIF_SUCCESS:
        return t->accent;
    case APP_NOTIF_WARNING:
        return t->warn;
    case APP_NOTIF_ERROR:
        return t->danger;
    case APP_NOTIF_INFO:
    case APP_NOTIF_PROCESSING:
    case APP_NOTIF_KIND_COUNT:
        break;
    }
    return t->info;
}

// O ícone do tipo (o traço vazado dos círculos, como as referências); o aviso do app pode trazer o
// dele (App_Notif.icon).
static App_Icon app_notif_icon(const App *app, const App_Notif *n)
{
    if (n->icon < APP_ICON_COUNT) {
        return app->icons[n->icon];
    }
    static const char *const names[APP_NOTIF_KIND_COUNT] = {
        [APP_NOTIF_SUCCESS] = "circle-check",         [APP_NOTIF_INFO] = "circle-info",
        [APP_NOTIF_WARNING] = "triangle-exclamation", [APP_NOTIF_ERROR] = "circle-xmark",
        [APP_NOTIF_PROCESSING] = "circle-notch",
    };
    App_Icon icon = app->icons[APP_ICON_CIRCLE_INFO];
    Str8 name = str8_cstr(names[n->kind]);
    if (!app_icon_resolve(&app->icon_index, &app->fonts, name, APP_ICON_REGULAR, &icon)) {
        (void) app_icon_resolve(&app->icon_index, &app->fonts, name, APP_ICON_SOLID, &icon);
    }
    return icon;
}

// ---- Peças --------------------------------------------------------------------------------------

// As linhas de `text` para `width` dp, até `max` linhas, quebradas como as do app inteiro
// (app_wrap: nas palavras e, numa palavra longa demais, dentro dela); a última que não coube
// termina em reticências medidas dentro da largura (uma palavra longa passava do cartão).
typedef struct App_NotifLines {
    Str8 line[6];
    u32 count;
} App_NotifLines;

static App_NotifLines app_notif_lines(App *app, const UI_TextStyle *style, Str8 text, f32 width,
                                      u32 max)
{
    App_NotifLines out = {0};
    max = MIN(max, (u32) ARRAY_COUNT(out.line));
    text = str8_trim(text);
    if (text.len == 0 || max == 0) {
        return out;
    }
    App_Lines all = app_wrap(style, text, width);
    for (u32 i = 0; i < all.count && out.count < max; i++) {
        out.line[out.count++] = str8_trim(all.line[i]);
    }
    if (all.count > max) {
        Str8 last = out.line[max - 1u];
        f32 dots = app_measure(style, S8("…"));
        while (last.len > 0 && app_measure(style, last) + dots > width) {
            last.len--;
            while (last.len > 0 && (last.data[last.len] & 0xC0u) == 0x80u) {
                last.len--;
            }
        }
        last = str8_trim(last);
        out.line[max - 1u] =
            str8_fmt(app->frame_arena, "%.*s…", (int) last.len, (const char *) last.data);
    }
    return out;
}

// Uma linha de um bloco quebrado em (x, baseline), alinhada à esquerda (justificadas, as linhas
// curtas do cartão abriam buracos entre as palavras).
static void app_notif_line(App *app, Str8 line, const UI_TextStyle *style, f32 x, f32 baseline)
{
    app_text_fit(app, line, style, x, baseline);
}

// O brilho da cor em volta de um cartão (caixas cada vez maiores e mais fracas, atrás dele).
static void app_notif_glow(App *app, f32 w, f32 h, f32 radius, Color color, f32 strength)
{
    for (u32 k = 5; k >= 1; k--) {
        f32 grow = 2.2f * (f32) k;
        f32 a = strength * 0.11f / (f32) (k * k);
        UI_Style box = app_place(-grow, -grow, w + 2.0f * grow, h + 2.0f * grow);
        box.background = app_alpha(color, a);
        box.radius = ui_corners_all(radius + grow);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) {}
    }
}

// O anel de pontos girando (o processamento), centrado em (cx, cy), de raio `r` dp. Ele mesmo pede
// os quadros (app_request_spin): com "reduzir movimento", fica parado.
static void app_notif_spinner(App *app, f32 cx, f32 cy, f32 r, Color color)
{
    constexpr u32 DOTS = 12u;
    f32 turn = app->state.reduce_motion
                   ? 0.0f
                   : (f32) (app->time_us % 1100000u) / 1100000.0f; // uma volta a cada 1,1 s
    app_request_spin(app);
    for (u32 i = 0; i < DOTS; i++) {
        f32 at = (f32) i / (f32) DOTS;
        f32 behind = at - turn;
        behind -= floorf(behind);
        f32 a = 0.18f + 0.82f * (1.0f - behind) * (1.0f - behind);
        V2 p = app_chart_polar(v2(cx, cy), r, at);
        f32 d = 2.6f + 2.2f * (1.0f - behind);
        app_rect(app, p.x - d * 0.5f, p.y - d * 0.5f, d, d, app_alpha(color, a), d * 0.5f);
    }
}

// Quanto da barra: o tempo que falta (com tempo) ou o progresso que o trabalho deu; −1 = sem barra.
// A estimativa não vira barra (o avanço inventado pelo relógio passava de 100%): ela é dita em
// texto (app_notif_caption).
static f32 app_notif_bar(const App *app, const App_Notif *n)
{
    (void) app;
    if (n->kind == APP_NOTIF_PROCESSING) {
        return n->progress >= 0 ? f32_clamp((f32) n->progress / 100.0f, 0.0f, 1.0f) : -1.0f;
    }
    if (n->duration_ms == 0) {
        return -1.0f;
    }
    return 1.0f - f32_clamp((f32) n->shown_us / ((f32) n->duration_ms * 1000.0f), 0.0f, 1.0f);
}

// A linha do que se sabe de um processamento sem progresso: a previsão ("Previsão: cerca de 2
// min"), o prazo passado ("Mais demorado que o previsto") ou o silêncio longo ("Sem atualização há
// 35 min": ele não some sozinho); vazio quando não há o que dizer.
static Str8 app_notif_caption(App *app, const App_Notif *n)
{
    if (n->kind != APP_NOTIF_PROCESSING || n->progress >= 0) {
        return (Str8) {0};
    }
    u64 since = app->time_us > n->updated_us ? app->time_us - n->updated_us : 0u;
    if (since >= APP_NOTIF_STALE_US) {
        Str8 quiet = app_format_minutes(app->frame_arena, (i64) (since / 60000000u));
        return str8_fmt(app->frame_arena, "Sem atualização há %.*s", (int) quiet.len, quiet.data);
    }
    if (n->estimate_ms == 0) {
        return (Str8) {0};
    }
    if (since / 1000u > n->estimate_ms) {
        return S8("Mais demorado que o previsto");
    }
    i64 minutes = ((i64) n->estimate_ms + 59999) / 60000;
    if (n->estimate_ms < 60000u) {
        return S8("Previsão: menos de 1 min");
    }
    Str8 time = app_format_minutes(app->frame_arena, minutes);
    return str8_fmt(app->frame_arena, "Previsão: cerca de %.*s", (int) time.len, time.data);
}

// "Agora", "Há 12 s", "Há 3 min", "Há 2 h".
static Str8 app_notif_age(App *app, const App_Notif *n)
{
    u64 s = (app->time_us - n->born_us) / 1000000u;
    if (s < 10u) {
        return S8("Agora");
    }
    if (s < 60u) {
        return str8_fmt(app->frame_arena, "Há %u s", (u32) s);
    }
    if (s < 3600u) {
        return str8_fmt(app->frame_arena, "Há %u min", (u32) (s / 60u));
    }
    return str8_fmt(app->frame_arena, "Há %u h", (u32) (s / 3600u));
}

#define APP_NOTIF_TARGET 36.0f // o alvo dos controles do cartão (o glifo fica pequeno)

// O botão fechar (×): o glifo de 12 num alvo de 36 dp em (x, y), focável, com o nome do cartão.
static bool app_notif_close_button(App *app, UI_Id id, f32 x, f32 y, Str8 title)
{
    const App_Theme *t = app->theme;
    UI_Signal s = ui_signal(app->ui, id);
    UI_Style box = app_place(x, y, APP_NOTIF_TARGET, APP_NOTIF_TARGET);
    box.background =
        ui_anim_color(app->ui, id, APP_PROP_BACKGROUND,
                      s.hovered ? app_alpha(t->overlay, 0.10f) : 0, app_hover_motion(s.hovered));
    box.radius = ui_corners_all(10.0f);
    UI_NODE(app->ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_ABSOLUTE, &box)
    {
        ui_semantic(app->ui,
                    &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                    .name = app_semantic_fmt(app, "Dispensar “%.*s”",
                                                             (int) title.len, title.data)});
        app_icon(app, app->icons[APP_ICON_XMARK], 12.0f, s.hovered ? t->text : t->text_muted,
                 APP_NOTIF_TARGET * 0.5f, APP_NOTIF_TARGET * 0.5f);
    }
    return s.clicked;
}

// A largura de um botão do cartão de fora com o rótulo inteiro.
static f32 app_notif_button_width(App *app, Str8 label)
{
    UI_TextStyle text = app_text_style(app->fonts.semibold, APP_TYPE_META, app->theme->text);
    return app_measure(&text, label) + 28.0f;
}

// Um botão do cartão de fora, neutro (a cor do tipo fica no ícone e na barra): a ação com o
// contorno, o "Dispensar" sem; só o rótulo, inteiro; 36 dp de alto, focável.
static bool app_notif_button(App *app, UI_Id id, Rect r, Str8 label, bool primary)
{
    const App_Theme *t = app->theme;
    UI_Signal s = ui_signal(app->ui, id);
    Color fill = app_alpha(t->overlay, s.hovered ? 0.10f : (primary ? 0.04f : 0.0f));
    UI_Style box = app_place(r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0);
    box.background =
        ui_anim_color(app->ui, id, APP_PROP_BACKGROUND, fill, app_hover_motion(s.hovered));
    if (primary) {
        box.border_color = t->border_strong;
        box.border_width = 1.0f;
    }
    box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    UI_TextStyle text =
        app_text_style(app->fonts.semibold, APP_TYPE_META, primary ? t->text : t->text_muted);
    f32 h = r.y1 - r.y0;
    UI_NODE(app->ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_ABSOLUTE, &box)
    {
        ui_semantic(app->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = label});
        app_text_box(app, label, &text, 14.0f, app_baseline_center(app, 0.0f, h, &text),
                     r.x1 - r.x0 - 28.0f, UI_ALIGN_START);
    }
    return s.clicked;
}

// O ladrilho do ícone (o processamento: o anel), de lado `size`, em (x, y): o fundo neutro e o
// ícone na cor do tipo (o sinal do estado: o ladrilho tingido repetia a cor).
static void app_notif_tile(App *app, const App_Notif *n, f32 x, f32 y, f32 size, Color tint)
{
    const App_Theme *t = app->theme;
    UI_Style box = app_place(x, y, size, size);
    box.background = app_alpha(t->overlay, t->dark ? 0.06f : 0.05f);
    box.radius = ui_corners_all(8.0f);
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box)
    {
        if (n->kind == APP_NOTIF_PROCESSING) {
            app_notif_spinner(app, size * 0.5f, size * 0.5f, size * 0.27f, tint);
        } else if (n->kind == APP_NOTIF_INFO && n->icon >= APP_ICON_COUNT) {
            // O "i" num anel vazado, como os outros (o círculo com i só existe cheio).
            f32 d = size * 0.44f;
            UI_Style ring = app_place((size - d) * 0.5f, (size - d) * 0.5f, d, d);
            ring.border_color = tint;
            ring.border_width = MAX(1.6f, size * 0.038f);
            ring.radius = ui_corners_all(d * 0.5f);
            UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &ring) {}
            app_icon(app, app_icon_for_name(app, S8("info")), size * 0.20f, tint, size * 0.5f,
                     size * 0.5f + size * 0.005f);
        } else {
            app_icon(app, app_notif_icon(app, n), size * 0.46f, tint, size * 0.5f, size * 0.5f);
        }
    }
}

// A barra embaixo do cartão: o trilho e a parte cheia (o tempo que falta, ou o progresso).
static void app_notif_bar_draw(App *app, f32 x, f32 y, f32 w, f32 h, f32 shown, Color tint)
{
    app_rect(app, x, y, w, h, app_alpha(app->theme->overlay, 0.08f), h * 0.5f);
    if (shown > 0.0f) {
        app_rect(app, x, y, w * f32_clamp(shown, 0.0f, 1.0f), h, tint, h * 0.5f);
    }
}

// O mouse está sobre o cartão `id` inteiro, com os controles dele (sobre o "Abrir" ou o ×, o hover
// era do controle, e o tempo corria justo quando o dono ia agir), ou o foco está num controle dele.
static bool app_notif_engaged(App *app, UI_Id id)
{
    UI_State *ui = app->ui;
    Rect r = ui_rect(ui, id);
    V2 mouse = {0};
    bool over = ui_mouse(ui, &mouse) && rect_contains(r, mouse);
    Rect focused = ui_rect(ui, ui_focus_id(ui));
    bool focus = ui_focus_id(ui) != 0 && rect_contains(r, v2(focused.x0 + 1.0f, focused.y0 + 1.0f));
    return over || focus;
}

// ---- O que um clique faz ------------------------------------------------------------------------

// A ação do cartão: o "Desfazer" do aviso do app, ou o destino (como o "mostrar" de um agente: a
// tela e o alvo, no fim do quadro, como um clique do dono). Fora da janela, o app vem para a
// frente.
static void app_notif_act(App *app, App_Notif *n)
{
    if (n->undo) {
        const App_ScreenInfo *owner = &APP_SCREENS[app->notice_undo_screen];
        if (owner->undo != nullptr) {
            (void) owner->undo(app, true);
        }
    } else if (n->assistant) {
        app_assistant_set_open(app, true);
        // A conversa mudou desde a resposta (o edital em estudo trocou, uma conversa nova começou):
        // o chat abre no que está aberto, e o aviso diz onde a resposta ficou.
        if (n->conversation != 0 && app->assistant.view.conversation != n->conversation) {
            app_notice(app, S8("Essa resposta é de outra conversa (de outro edital ou de antes de "
                               "uma conversa nova): ela continua guardada no histórico."));
        }
    } else if (n->update) {
        app_update_open(app);
    } else if (n->screen < APP_SCREEN_COUNT) {
        app->agent_show.pending = true;
        app->agent_show.screen = n->screen;
        app->agent_show.what = n->what;
        memcpy(app->agent_show.target, n->target, n->target_len);
        app->agent_show.target_len = n->target_len;
        app_request_frame(app);
    }
    if (n->place == APP_NOTIF_OUTSIDE) {
        app->notifs.activate = true;
    }
    app_notif_close(n, APP_NOTIF_END_ACTED);
}

// ---- O cartão compacto (a pilha de dentro) ----------------------------------------------------

#define APP_NOTIF_IN_WIDTH   468.0f
#define APP_NOTIF_IN_GAP     12.0f
#define APP_NOTIF_TITLE_LINE 22.0f // o título (16)
#define APP_NOTIF_TEXT_LINE  20.0f // o texto (14) e a linha do que se sabe
#define APP_NOTIF_IN_TEXT    68.0f // a coluna do título e do texto

// O "Desfazer" do aviso do app no cartão de dentro: um link discreto na linha do título (o rótulo e
// o atalho), não um botão: os cartões de dentro são simples.
static f32 app_notif_undo_width(App *app)
{
    UI_TextStyle label = app_text_style(app->fonts.medium, APP_TYPE_META, app->theme->text);
    UI_TextStyle hint =
        app_text_style(app->fonts.regular, APP_TYPE_CAPTION, app->theme->text_muted);
    return app_measure(&label, S8("Desfazer")) + 6.0f + app_measure(&hint, S8("Ctrl Z")) + 20.0f;
}

typedef struct App_NotifLayout {
    f32 width, height;
    f32 undo_w;           // o "Desfazer" na linha do título (dp; 0 = sem)
    App_NotifLines title; // o título, quebrado em até 6 linhas (inteiro, quase sempre)
    App_NotifLines text;  // o texto, em até 3
    Str8 caption;         // o que se sabe de um processamento sem progresso (vazio: nada)
    f32 title_top;        // o topo da primeira linha do título
    f32 text_top;         // o topo da primeira linha do texto
    f32 caption_top;
    f32 extra_top;  // o topo da linha dos botões (cartão de fora)
    f32 extra_rows; // as linhas dos botões (cartão de fora: quebram quando não cabem)
    f32 bar_top;    // o topo da barra do tempo ou do progresso (0 = sem)
} App_NotifLayout;

typedef struct App_NotifText {
    UI_TextStyle title;
    UI_TextStyle text;
    UI_TextStyle caption;
} App_NotifText;

// A escala do cartão (14,5 e 13 ficavam abaixo da escala do app): o título 16, o texto 14, a linha
// do que se sabe 13.
static App_NotifText app_notif_text_styles(const App *app)
{
    const App_Theme *t = app->theme;
    return (App_NotifText) {
        .title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text),
        .text = app_text_style(app->fonts.regular, APP_TYPE_BODY, t->text_muted),
        .caption = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted),
    };
}

// O cartão de dentro: o título (até 6 linhas de 22) e o texto (até 6 de 20), 4 dp entre eles, a
// linha do que se sabe; o bloco no meio da altura (64 dp no mínimo), acima da barra.
static App_NotifLayout app_notif_compact_layout(App *app, const App_Notif *n, f32 width)
{
    App_NotifLayout l = {.width = width};
    App_NotifText st = app_notif_text_styles(app);
    f32 column = width - APP_NOTIF_IN_TEXT - APP_NOTIF_TARGET - 8.0f;
    l.undo_w = n->undo ? app_notif_undo_width(app) : 0.0f;
    l.title = app_notif_lines(app, &st.title, app_notif_title(n), column - l.undo_w, 6);
    l.text = app_notif_lines(app, &st.text, app_notif_text(n), column, 6);
    l.caption = app_notif_caption(app, n);
    f32 title_h = APP_NOTIF_TITLE_LINE * (f32) MAX(l.title.count, 1u);
    f32 text_h = l.text.count > 0 ? 4.0f + APP_NOTIF_TEXT_LINE * (f32) l.text.count : 0.0f;
    f32 caption_h = l.caption.len > 0 ? 2.0f + APP_NOTIF_TEXT_LINE : 0.0f;
    f32 block = title_h + text_h + caption_h;
    bool percent = n->kind == APP_NOTIF_PROCESSING && n->progress >= 0;
    f32 bar = app_notif_bar(app, n) >= 0.0f ? (percent ? 16.0f : 6.0f) : 0.0f;
    l.height = MAX(64.0f, block + 28.0f + bar);
    l.title_top = floorf((l.height - bar - block) * 0.5f);
    l.text_top = l.title_top + title_h + 4.0f;
    l.caption_top = l.title_top + title_h + text_h + 2.0f;
    return l;
}

// Um cartão compacto em (x, y) da pilha de dentro, com a presença `vis` (0 a 1). A superfície quase
// neutra, a borda discreta, a cor do tipo na barra da esquerda, no ícone e na barra de baixo (o
// halo, a luz da esquerda, o fundo e a borda tingidos repetiam a mesma cor). Saindo, ele fica
// inerte.
static void app_notif_compact(App *app, App_Notif *n, const App_NotifLayout *l, f32 x, f32 y,
                              f32 vis, bool leaving)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    Color tint = app_notif_color(app, n->kind);
    f32 w = l->width;
    f32 h = l->height;
    f32 ease = leaving ? vis * vis : 1.0f - (1.0f - vis) * (1.0f - vis) * (1.0f - vis);
    UI_Id id = ui_id_index(ui, S8("notificacao"), (u64) (n->id + 0x7FFFFFFF));
    n->hovered = !leaving && app_notif_engaged(app, id);
    UI_Style card = app_place(x, y, w, h);
    card.fade = 1.0f - ease;
    card.translate = v2(0.0f, (1.0f - ease) * (leaving ? 6.0f : 10.0f));
    // Clicável só para cobrir o que está embaixo (a seta: o corpo não é uma ação).
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &card)
    {
        if (leaving) {
            ui_node_inert(ui);
        }
        Str8 title = n->title_len > 0 ? app_notif_title(n) : app_notif_text(n);
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_GROUP,
                                .name = title,
                                .description = n->title_len > 0 ? app_notif_text(n) : (Str8) {0}});
        UI_Style body = app_place(0.0f, 0.0f, w, h);
        body.background = app_alpha(t->dark ? t->sidebar : t->card, 0.98f);
        body.border_color = n->hovered ? t->border_strong : t->border;
        body.border_width = 1.0f;
        body.radius = ui_corners_all(12.0f);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &body)
        {
            // A barra de cor é a fatia da esquerda da própria forma do cartão: acompanha a curva
            // da borda nos cantos (afina neles), em vez de um retângulo com cantos próprios.
            UI_Style bar = app_place(0.0f, 0.0f, 4.0f, h);
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE | UI_NODE_CLIP, &bar)
            {
                UI_Style shape = app_place(0.0f, 0.0f, w, h);
                shape.background = tint;
                shape.radius = ui_corners_all(12.0f);
                UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &shape) {}
            }
            app_notif_tile(app, n, 16.0f, (h - 38.0f) * 0.5f > 14.0f ? 14.0f : (h - 38.0f) * 0.5f,
                           38.0f, tint);
            App_NotifText st = app_notif_text_styles(app);
            for (u32 i = 0; i < l->title.count; i++) {
                app_notif_line(app, l->title.line[i], &st.title, APP_NOTIF_IN_TEXT,
                               l->title_top + APP_NOTIF_TITLE_LINE * (f32) i +
                                   app_baseline_center(app, 0.0f, APP_NOTIF_TITLE_LINE, &st.title));
            }
            for (u32 i = 0; i < l->text.count; i++) {
                app_notif_line(app, l->text.line[i], &st.text, APP_NOTIF_IN_TEXT,
                               l->text_top + APP_NOTIF_TEXT_LINE * (f32) i +
                                   app_baseline_center(app, 0.0f, APP_NOTIF_TEXT_LINE, &st.text));
            }
            if (l->caption.len > 0) {
                app_text_box(app, l->caption, &st.caption, APP_NOTIF_IN_TEXT,
                             l->caption_top +
                                 app_baseline_center(app, 0.0f, APP_NOTIF_TEXT_LINE, &st.caption),
                             w - APP_NOTIF_IN_TEXT - 18.0f, UI_ALIGN_START);
            }
            if (n->undo) {
                // O "Desfazer": o rótulo e o atalho, com o véu no hover, num alvo de 36 dp.
                UI_Id uid = ui_id(ui, S8("desfazer"));
                UI_Signal us = ui_signal(ui, uid);
                UI_TextStyle label =
                    app_text_style(app->fonts.medium, APP_TYPE_META, us.hovered ? t->text : tint);
                UI_TextStyle hint =
                    app_text_style(app->fonts.regular, APP_TYPE_CAPTION, t->text_muted);
                f32 x0 = w - APP_NOTIF_TARGET - 8.0f - l->undo_w;
                f32 lw = app_measure(&label, S8("Desfazer"));
                f32 top = l->title_top + APP_NOTIF_TITLE_LINE * 0.5f - APP_NOTIF_TARGET * 0.5f;
                UI_Style link = app_place(x0, top, l->undo_w - 4.0f, APP_NOTIF_TARGET);
                link.radius = ui_corners_all(8.0f);
                link.background = us.hovered ? app_alpha(t->overlay, 0.08f) : 0;
                UI_NODE(ui, uid, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_ABSOLUTE, &link)
                {
                    ui_semantic(ui,
                                &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = S8("Desfazer")});
                    f32 base = app_baseline_center(app, 0.0f, APP_NOTIF_TARGET, &label);
                    app_text_fit(app, S8("Desfazer"), &label, 8.0f, base);
                    app_text_fit(app, S8("Ctrl Z"), &hint, 8.0f + lw + 6.0f, base);
                }
                if (us.clicked && !leaving) {
                    app_notif_act(app, n); // um clique resolvido no quadro em que ela saiu não vale
                }
            }
            f32 close_y = l->title_top + APP_NOTIF_TITLE_LINE * 0.5f - APP_NOTIF_TARGET * 0.5f;
            if (app_notif_close_button(app, ui_id(ui, S8("fechar")), w - APP_NOTIF_TARGET - 6.0f,
                                       MAX(close_y, 4.0f), title) &&
                !leaving) {
                app_notif_close(n, APP_NOTIF_END_DISMISSED);
            }
            // A barra embaixo: o tempo que falta para fechar (parado com o mouse em cima), ou o
            // progresso do processamento, com a porcentagem (ela só existia fora).
            f32 shown = app_notif_bar(app, n);
            if (shown >= 0.0f) {
                f32 bar_w = w - APP_NOTIF_IN_TEXT - 18.0f;
                f32 bar_y = h - 9.0f;
                if (n->kind == APP_NOTIF_PROCESSING && n->progress >= 0) {
                    UI_TextStyle pct = app_text_style(app->fonts.medium, APP_TYPE_CAPTION, t->text);
                    Str8 label = str8_fmt(app->frame_arena, "%d%%", n->progress);
                    bar_w -= app_measure(&pct, label) + 10.0f;
                    bar_y = h - 14.0f;
                    app_text_box(app, label, &pct, APP_NOTIF_IN_TEXT + bar_w + 10.0f,
                                 bar_y + 1.0f + app_cap(app, &pct) * 0.5f, 60.0f, UI_ALIGN_START);
                }
                app_notif_bar_draw(app, APP_NOTIF_IN_TEXT, bar_y, bar_w, 2.0f, shown, tint);
            }
        }
    }
}

// ---- O cartão rico (a pilha de fora) ------------------------------------------------------------

#define APP_NOTIF_OUT_WIDTH  380.0f
#define APP_NOTIF_OUT_GAP    12.0f
#define APP_NOTIF_OUT_MARGIN 20.0f // da borda da folha
#define APP_NOTIF_OUT_TILE   38.0f
#define APP_NOTIF_OUT_COLUMN 64.0f // a coluna do título, do texto, dos botões e da barra

// A ação do cartão de fora: a do agente ou o "Desfazer" do aviso do app (ele sumia ao passar para
// fora); vazio = nenhuma.
static Str8 app_notif_action(const App_Notif *n)
{
    return n->undo ? S8("Desfazer") : app_notif_label(n);
}

// O cartão de fora: a linha da marca (14 a 30 dp); o ladrilho à esquerda e, na coluna ao lado dele,
// o título (até 6 linhas de 22) e o texto (até 6 de 20), o contexto (até 2 de 18), a linha do que
// se sabe, os botões (só com uma ação; numa linha, ou em duas quando os rótulos inteiros não
// cabem) e a barra, tudo começando na mesma coluna.
static App_NotifLayout app_notif_rich_layout(App *app, const App_Notif *n)
{
    App_NotifLayout l = {.width = APP_NOTIF_OUT_WIDTH};
    App_NotifText st = app_notif_text_styles(app);
    f32 column = l.width - APP_NOTIF_OUT_COLUMN - 16.0f;
    l.title = app_notif_lines(app, &st.title, app_notif_title(n), column, 6);
    l.text = app_notif_lines(app, &st.text, app_notif_text(n), column, 6);
    l.caption = app_notif_caption(app, n);
    l.title_top = 40.0f;
    l.text_top = l.title_top + APP_NOTIF_TITLE_LINE * (f32) MAX(l.title.count, 1u) + 4.0f;
    f32 y = l.text_top + APP_NOTIF_TEXT_LINE * (f32) l.text.count;
    if (n->context_len > 0) {
        App_NotifLines ctx = app_notif_lines(app, &st.caption, app_notif_context(n), column, 2);
        y += 4.0f + 18.0f * (f32) ctx.count;
    }
    if (l.caption.len > 0) {
        l.caption_top = y + 2.0f;
        y = l.caption_top + APP_NOTIF_TEXT_LINE;
    }
    y = MAX(y, l.title_top + APP_NOTIF_OUT_TILE);
    Str8 action = app_notif_action(n);
    if (action.len > 0) {
        f32 both = app_notif_button_width(app, action) + 8.0f +
                   app_notif_button_width(app, S8("Dispensar"));
        l.extra_rows = both <= column ? 1.0f : 2.0f;
        l.extra_top = y + 12.0f;
        y = l.extra_top + APP_NOTIF_TARGET * l.extra_rows + 8.0f * (l.extra_rows - 1.0f);
    }
    if (app_notif_bar(app, n) >= 0.0f) {
        l.bar_top = y + 12.0f;
        y = l.bar_top + 3.0f;
    }
    l.height = y + 16.0f;
    return l;
}

// Um cartão rico em (x, y) da folha de fora, com a presença `vis` (0 a 1): a mesma superfície calma
// do de dentro; entra deslizando 20 dp da direita, sem passar do ponto, e sai para a direita, já
// inerte.
static void app_notif_rich(App *app, App_Notif *n, const App_NotifLayout *l, f32 x, f32 y, f32 vis,
                           bool leaving)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    Color tint = app_notif_color(app, n->kind);
    f32 w = l->width;
    f32 h = l->height;
    f32 col = APP_NOTIF_OUT_COLUMN;
    f32 ease = leaving ? vis * vis : 1.0f - (1.0f - vis) * (1.0f - vis) * (1.0f - vis);
    UI_Id id = ui_id_index(ui, S8("notificacao"), (u64) (n->id + 0x7FFFFFFF));
    n->hovered = !leaving && app_notif_engaged(app, id);
    UI_Style card = app_place(x, y, w, h);
    card.fade = 1.0f - ease;
    card.translate = v2((1.0f - ease) * 20.0f, 0.0f);
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &card)
    {
        if (leaving) {
            ui_node_inert(ui);
        }
        Str8 title = n->title_len > 0 ? app_notif_title(n) : app_notif_text(n);
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_GROUP,
                                .name = title,
                                .description = n->title_len > 0 ? app_notif_text(n) : (Str8) {0}});
        // Uma sombra só, para separar da área de trabalho (sem o halo da cor).
        app_notif_glow(app, w, h, 12.0f, APP_RGB(0x000000), t->dark ? 1.6f : 0.9f);
        UI_Style body = app_place(0.0f, 0.0f, w, h);
        body.background = app_alpha(t->dark ? t->sidebar : t->card, 0.98f);
        body.border_color = n->hovered ? t->border_strong : t->border;
        body.border_width = 1.0f;
        body.radius = ui_corners_all(12.0f);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &body)
        {
            // A linha da marca: "MentorIA · Agora", pequena, e o fechar.
            app_logo_view(app, ui_id(ui, S8("marca")), 16.0f, 14.0f, 15.0f, false, 1.0f);
            UI_TextStyle brand = app_text_style(app->fonts.semibold, APP_TYPE_META, t->text);
            f32 base_line = 21.5f + app_cap(app, &brand) * 0.5f;
            f32 bx = 16.0f + 15.0f + 7.0f;
            app_text_fit(app, S8("Mentor"), &brand, bx, base_line);
            bx += app_measure(&brand, S8("Mentor"));
            UI_TextStyle brand_ia = brand;
            brand_ia.color = t->accent;
            app_text_fit(app, S8("IA"), &brand_ia, bx, base_line);
            bx += app_measure(&brand_ia, S8("IA"));
            UI_TextStyle age = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
            Str8 when = str8_fmt(app->frame_arena, " · %.*s", (int) app_notif_age(app, n).len,
                                 (const char *) app_notif_age(app, n).data);
            app_text_box(app, when, &age, bx, base_line, w - bx - 48.0f, UI_ALIGN_START);
            if (app_notif_close_button(app, ui_id(ui, S8("fechar")), w - 6.0f - APP_NOTIF_TARGET,
                                       4.0f, title) &&
                !leaving) {
                app_notif_close(n, APP_NOTIF_END_DISMISSED);
            }
            // O ícone e, na coluna, o título, o texto, o contexto e o que se sabe.
            app_notif_tile(app, n, 16.0f, l->title_top, APP_NOTIF_OUT_TILE, tint);
            App_NotifText st = app_notif_text_styles(app);
            f32 column = w - col - 16.0f;
            for (u32 i = 0; i < l->title.count; i++) {
                app_notif_line(app, l->title.line[i], &st.title, col,
                               l->title_top + APP_NOTIF_TITLE_LINE * (f32) i +
                                   app_baseline_center(app, 0.0f, APP_NOTIF_TITLE_LINE, &st.title));
            }
            UI_TextStyle text = st.text;
            text.color = color_mix(t->text_muted, t->text, 0.35f);
            for (u32 i = 0; i < l->text.count; i++) {
                app_notif_line(app, l->text.line[i], &text, col,
                               l->text_top + APP_NOTIF_TEXT_LINE * (f32) i +
                                   app_baseline_center(app, 0.0f, APP_NOTIF_TEXT_LINE, &text));
            }
            if (n->context_len > 0) {
                // O contexto em texto, sem ícone (ele pode ser de qualquer coisa).
                App_NotifLines ctx =
                    app_notif_lines(app, &st.caption, app_notif_context(n), column, 2);
                f32 cy = l->text_top + APP_NOTIF_TEXT_LINE * (f32) l->text.count + 4.0f;
                for (u32 i = 0; i < ctx.count; i++) {
                    app_notif_line(app, ctx.line[i], &st.caption, col,
                                   cy + 18.0f * (f32) i +
                                       app_baseline_center(app, 0.0f, 18.0f, &st.caption));
                }
            }
            if (l->caption.len > 0) {
                app_text_box(app, l->caption, &st.caption, col,
                             l->caption_top +
                                 app_baseline_center(app, 0.0f, APP_NOTIF_TEXT_LINE, &st.caption),
                             column, UI_ALIGN_START);
            }
            // Com uma ação: ela e o "Dispensar", com os rótulos inteiros (sem ação, o fechar
            // basta); numa linha, ou um embaixo do outro.
            Str8 action = app_notif_action(n);
            if (action.len > 0) {
                f32 act_w = MIN(app_notif_button_width(app, action), column);
                Rect act = {col, l->extra_top, col + act_w, l->extra_top + APP_NOTIF_TARGET};
                if (app_notif_button(app, ui_id(ui, S8("acao")), act, action, true) && !leaving) {
                    app_notif_act(app, n);
                }
                f32 dw = app_notif_button_width(app, S8("Dispensar"));
                Rect dismiss =
                    l->extra_rows > 1.0f
                        ? (Rect) {col, act.y1 + 8.0f, col + dw, act.y1 + 8.0f + APP_NOTIF_TARGET}
                        : (Rect) {act.x1 + 8.0f, act.y0, act.x1 + 8.0f + dw, act.y1};
                if (app_notif_button(app, ui_id(ui, S8("dispensar")), dismiss, S8("Dispensar"),
                                     false) &&
                    !leaving) {
                    app_notif_close(n, APP_NOTIF_END_DISMISSED);
                }
            }
            // A barra, na coluna: o tempo que falta, ou o progresso (com a porcentagem).
            f32 shown = app_notif_bar(app, n);
            if (shown >= 0.0f && l->bar_top > 0.0f) {
                f32 bar_w = column;
                if (n->kind == APP_NOTIF_PROCESSING && n->progress >= 0) {
                    UI_TextStyle pct = app_text_style(app->fonts.medium, APP_TYPE_CAPTION, t->text);
                    Str8 label = str8_fmt(app->frame_arena, "%d%%", n->progress);
                    bar_w -= app_measure(&pct, label) + 10.0f;
                    app_text_box(app, label, &pct, col + bar_w + 10.0f,
                                 l->bar_top + 1.5f + app_cap(app, &pct) * 0.5f, 60.0f,
                                 UI_ALIGN_START);
                }
                app_notif_bar_draw(app, col, l->bar_top, bar_w, 3.0f, shown, tint);
            }
        }
    }
}

// A altura do cartão de `n` na pilha `place` (a fila decide por ela quantos cabem).
static f32 app_notif_height(App *app, App_Notif *n, App_NotifPlace place)
{
    if (n->height > 0.0f && n->place == place) {
        return n->height;
    }
    return place == APP_NOTIF_OUTSIDE
               ? app_notif_rich_layout(app, n).height
               : app_notif_compact_layout(app, n, MIN(APP_NOTIF_IN_WIDTH, app->layout.column))
                     .height;
}

// ---- As pilhas ----------------------------------------------------------------------------------

// A posição de cada cartão anda até o lugar dele na pilha (uma mola amortecida, sem passar do
// ponto), pelo tempo desde o último desenho dele (a folha de fora não é pintada a cada quadro do
// app: só com um buffer livre); o primeiro quadro de um cartão o põe direto.
static void app_notif_settle(App *app, App_Notif *n, f32 target)
{
    u64 now = app->time_us;
    f32 dt = n->settled_us != 0 && now > n->settled_us
                 ? MIN((f32) (now - n->settled_us) / 1000.0f, 100.0f)
                 : 0.0f;
    n->settled_us = now;
    if (!n->placed || app->state.reduce_motion) {
        n->y = target;
        n->placed = true;
    } else {
        n->y += (target - n->y) * (1.0f - expf(-dt / 85.0f));
    }
    n->settling = fabsf(target - n->y) > 0.25f;
    if (!n->settling) {
        n->y = target;
    }
}

// A altura que o cartão ocupa na pilha: inteira à vista, crescendo ao entrar e encolhendo ao sair
// (as outras deslizam para o lugar).
static f32 app_notif_slot(const App_Notif *n, f32 height, f32 gap)
{
    f32 v = n->phase == APP_NOTIF_SHOWN ? 1.0f : n->vis;
    f32 ease = 1.0f - (1.0f - v) * (1.0f - v);
    return (height + gap) * ease;
}

// A pilha de dentro: embaixo, no centro do nó atual, a mais nova embaixo, com a base em `base` dp
// da borda de baixo dele (positivo desce). Chamada na construção do conteúdo (app_shell.c), por
// cima das telas, ou na camada do tutorial, acima do trilho dele.
static void app_notifs_inside_at(App *app, f32 base)
{
    App_Notifs *s = &app->notifs;
    f32 width = MIN(APP_NOTIF_IN_WIDTH, app->layout.column);
    f32 below = 0.0f; // da base da pilha (o lugar do aviso de antes, 16 dp na margem da página)
    for (u32 k = s->count; k-- > 0;) {
        App_Notif *n = &s->items[k];
        if (n->place != APP_NOTIF_INSIDE || n->phase == APP_NOTIF_WAITING) {
            continue;
        }
        App_NotifLayout l = app_notif_compact_layout(app, n, width);
        n->height = l.height;
        app_notif_settle(app, n, below);
        below += app_notif_slot(n, l.height, APP_NOTIF_IN_GAP);
        UI_Style anchor = {
            .width = ui_fixed(width),
            .height = ui_fixed(l.height),
            .float_align_x = UI_ALIGN_CENTER,
            .float_align_y = UI_ALIGN_END,
            .float_offset = {0.0f, base - n->y}, // o deslocamento positivo desce
        };
        UI_NODE(app->ui, 0, UI_NODE_FLOATING | UI_NODE_PASSTHROUGH, &anchor)
        {
            app_notif_compact(app, n, &l, 0.0f, 0.0f, n->vis,
                              n->phase == APP_NOTIF_LEAVING || n->phase == APP_NOTIF_MOVING);
        }
    }
}

// ---- A pilha de fora ----------------------------------------------------------------------------

bool app_overlay_wanted(const App *app)
{
    ASSERT(app != nullptr);
    const App_Notifs *s = &app->notifs;
    for (u32 i = 0; i < s->count; i++) {
        const App_Notif *n = &s->items[i];
        if (n->place == APP_NOTIF_OUTSIDE && n->phase != APP_NOTIF_WAITING) {
            return true;
        }
    }
    return false;
}

void app_overlay_frame(App *app, const App_OverlayInput *input, Bitmap target, Bitmap scratch,
                       App_OverlayOutput *output)
{
    ASSERT(app != nullptr && input != nullptr && input->input != nullptr && output != nullptr);
    *output = (App_OverlayOutput) {.cursor = UI_CURSOR_DEFAULT};
    App_Notifs *s = &app->notifs;
    if (target.width <= 0 || target.height <= 0 || app->theme == nullptr) {
        return;
    }
    f32 scale = input->scale > 0.0f && isfinite(input->scale) ? input->scale : 1.0f;
    // A folha tem a interface dela (o mouse, o foco, as animações dos botões) e a escala do
    // monitor dela: as peças do app desenham em App.ui e App.scale, trocados durante a construção.
    UI_State *window_ui = app->ui;
    f32 window_scale = app->scale;
    app->ui = s->overlay_ui;
    app->scale = scale;
    R_Frame *render = r_begin(app->frame_arena, target, 0);
    UI_FrameParams params = {
        .arena = app->frame_arena,
        .font_cache = app->font_cache,
        .width = target.width,
        .height = target.height,
        .scale = scale,
        .input = input->input,
        .time_us = input->time_us,
        .reduce_motion = app->state.reduce_motion,
        .focus_ring = app->theme->info,
        .scrollbar = app->theme->scrollbar,
        .scrollbar_active = app->theme->scrollbar_active,
    };
    ui_begin(app->ui, &params);
    app->building = true;
    f32 sheet_w = (f32) target.width / scale;
    f32 sheet_h = (f32) target.height / scale;
    s->overlay_height = sheet_h;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(sheet_w), .height = ui_fixed(sheet_h)})
    {
        // A mais nova em cima; as outras descem.
        f32 top = APP_NOTIF_OUT_MARGIN;
        for (u32 k = s->count; k-- > 0;) {
            App_Notif *n = &s->items[k];
            if (n->place != APP_NOTIF_OUTSIDE || n->phase == APP_NOTIF_WAITING) {
                continue;
            }
            App_NotifLayout l = app_notif_rich_layout(app, n);
            n->height = l.height;
            app_notif_settle(app, n, top);
            top += app_notif_slot(n, l.height, APP_NOTIF_OUT_GAP);
            f32 x = sheet_w - APP_NOTIF_OUT_MARGIN - l.width;
            bool leaving = n->phase == APP_NOTIF_LEAVING || n->phase == APP_NOTIF_MOVING;
            app_notif_rich(app, n, &l, x, n->y, n->vis, leaving);
            if (!leaving && output->region_count < APP_OVERLAY_REGIONS) {
                f32 x0 = x * scale;
                f32 y0 = n->y * scale;
                output->regions[output->region_count++] =
                    (RectI) {(i32) floorf(x0), (i32) floorf(y0), (i32) ceilf(x0 + l.width * scale),
                             (i32) ceilf(y0 + l.height * scale)};
            }
        }
    }
    app->building = false;
    UI_FrameResult result = {0};
    ui_end(app->ui, render, &result);
    (void) r_end_transparent(render, scratch);
    app->ui = window_ui;
    app->scale = window_scale;
    output->cursor = result.cursor;
    output->animating = result.animating || app->animating;
    output->wake_at_us = result.wake_at_us;
    output->activate = s->activate;
    s->activate = false;
}
