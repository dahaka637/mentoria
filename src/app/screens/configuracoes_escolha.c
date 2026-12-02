// configuracoes_escolha.c — o popup "Adicionar edital" (docs/design-visual.md, "Configurações ›
// Adicionar edital"): dois cartões lado a lado (um embaixo do outro na janela estreita), o
// pré-edital (o edital ainda não saiu: o plano amplo, por temas; também para a OAB e outras provas)
// e o pós-edital (o edital publicado: o plano focado nele), o marcado pelo contraste neutro
// (escolher não é verde); Cancelar e Continuar embaixo. Continuar fecha a escolha e abre o popup do
// tipo marcado (configuracoes_popup.c). O pós vem marcado; ←/→ (e ↑/↓) trocam, o foco abre no
// Continuar (Enter segue), Esc e o clique no véu fecham.

#define CONFIG_CHOOSER_WIDTH 720.0f
#define CONFIG_CHOICE_H      188.0f // a altura mínima de um cartão (o texto pode pedir mais)
#define CONFIG_CHOICE_PAD    24.0f

static void config_chooser_open(App *app, UI_Id opener)
{
    App_Configuracoes *c = &app->configuracoes;
    // A altura prevista pela disposição que a janela vai ter (empilhados abaixo de 520 dp).
    f32 width = MIN(CONFIG_CHOOSER_WIDTH, app->layout.width - 48.0f) - 2.0f * APP_MODAL_PAD;
    f32 cards = width >= 520.0f ? CONFIG_CHOICE_H : 2.0f * CONFIG_CHOICE_H + 16.0f;
    app_modal_open(app, &c->chooser, opener, 60.0f + 24.0f + cards + 88.0f + 48.0f);
    c->chooser.width = CONFIG_CHOOSER_WIDTH;
    c->chooser_kind = APP_CONFIG_POS;
    c->chooser_focus = true;
}

// As setas com a escolha aberta (app_handle_layer_key): o pré-edital fica à esquerda (ou em cima,
// com os cartões empilhados).
static bool config_chooser_key(App *app, Key key)
{
    App_Configuracoes *c = &app->configuracoes;
    bool first = key == KEY_LEFT || key == KEY_UP;
    if (!c->chooser.open || (!first && key != KEY_RIGHT && key != KEY_DOWN)) {
        return false;
    }
    c->chooser_kind = first ? APP_CONFIG_PRE : APP_CONFIG_POS;
    app_request_frame(app);
    return true;
}

typedef struct Config_ChoiceText {
    UI_TextStyle title;
    UI_TextStyle line;
    UI_TextStyle more;
} Config_ChoiceText;

static Config_ChoiceText config_choice_text(const App *app)
{
    const App_Theme *t = app->theme;
    return (Config_ChoiceText) {
        .title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, t->text),
        .line = app_text_style(app->fonts.medium, APP_TYPE_BODY, t->text),
        .more = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted),
    };
}

// A altura de um cartão de `w` dp com a frase e o apoio inteiros (CONFIG_CHOICE_H ao menos).
static f32 config_choice_height(const App *app, Str8 line, Str8 more, f32 w)
{
    Config_ChoiceText st = config_choice_text(app);
    f32 text_w = w - 2.0f * CONFIG_CHOICE_PAD;
    f32 line_lines = (f32) app_wrap(&st.line, line, text_w).count;
    f32 more_lines = (f32) app_wrap(&st.more, more, text_w).count;
    return MAX(CONFIG_CHOICE_H, CONFIG_CHOICE_PAD + 52.0f + 72.0f + 20.0f * (line_lines - 1.0f) +
                                    18.0f * more_lines + CONFIG_CHOICE_PAD);
}

// Um cartão de escolha em (x, 0) com `w` × `h`: o ladrilho, o tipo, a situação de quem escolhe
// (a frase) e o que ele é (o apoio), inteiros. Devolve true no clique.
static bool config_choice(App *app, UI_Id id, App_Icon icon, Str8 title, Str8 line, Str8 more,
                          bool on, f32 x, f32 w, f32 h)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    UI_Motion motion = app_press_motion(signal);
    // A escolhida em neutro, pelo contraste (escolher não é verde).
    Color fill = on ? app_alpha(t->overlay, t->dark ? 0.06f : 0.05f)
                    : app_alpha(t->overlay, signal.hovered ? (t->dark ? 0.045f : 0.05f)
                                                           : (t->dark ? 0.02f : 0.025f));
    Color border = on               ? app_alpha(t->text, signal.hovered ? 0.85f : 0.65f)
                   : signal.hovered ? t->text_faint
                                    : t->border_strong;
    UI_Style box = app_place(x, 0.0f, w, h);
    box.radius = ui_corners_all(16.0f);
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, fill, motion);
    box.border_color = ui_anim_color(ui, id, APP_PROP_BORDER, border, motion);
    box.border_width = on ? 1.5f : 1.0f;
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_RADIO,
                                        .states = on ? (u16) UI_SEM_CHECKED : 0,
                                        .name = title,
                                        .description = line});
        constexpr f32 PAD = CONFIG_CHOICE_PAD;
        Config_ChoiceText st = config_choice_text(app);
        app_icon_tile(app, icon, PAD, PAD, 52.0f, 24.0f, on ? t->text : t->text_muted);
        app_text_box(app, title, &st.title, PAD, PAD + 52.0f + 34.0f, w - 2.0f * PAD,
                     UI_ALIGN_START);
        u32 lines =
            config_lines(app, line, &st.line, PAD, PAD + 52.0f + 58.0f, w - 2.0f * PAD, 20.0f);
        if (more.len > 0) {
            config_wrapped(app, more, &st.more, PAD,
                           PAD + 52.0f + 72.0f + 20.0f * (f32) (lines - 1u), w - 2.0f * PAD);
        }
        if (on) {
            app_icon(app, app->icons[APP_ICON_CIRCLE_CHECK], 18.0f, t->text, w - PAD - 2.0f,
                     PAD + 9.0f);
        }
    }
    return signal.clicked;
}

static void configuracoes_chooser(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_ModalSignal signal = {0};
    if (!app_modal_begin(app, &c->chooser, ui_id(ui, S8("adicionar-edital-escolha")), &signal)) {
        return;
    }
    bool open = c->chooser.open;
    if (open && (signal.escape || signal.scrim_clicked)) {
        app_modal_close(app, &c->chooser);
    }
    f32 width = app_modal_width(app, &c->chooser) - 2.0f * APP_MODAL_PAD;
    app_anchor_fill(app, APP_ANCHOR_CHOOSER, APP_MODAL_PAD);

    // Cabeçalho: o ladrilho, o título, a explicação e o ×.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(60.0f)})
    {
        app_icon_tile(app, app_icon_for_name(app, S8("file-circle-plus")), 0.0f, 2.0f, 52.0f, 22.0f,
                      theme->text_muted);
        app_text_fit(app, S8("Adicionar edital"), &app->text.modal_title, 68.0f, 24.0f);
        UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        app_text_box(app, S8("Escolha o tipo de planejamento que deseja criar."), &sub, 68.0f,
                     47.0f, width - 68.0f - 32.0f, UI_ALIGN_START);
        App_Button close = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_XMARK],
            .icon_size = 14.0f,
            .box = app_place(width - 24.0f, -8.0f, 32.0f, 32.0f),
            .flags = UI_NODE_ABSOLUTE,
            .tip = S8("Fechar"),
            .tip_hint = S8("Esc"),
        };
        close.box.radius = ui_corners_all(8.0f);
        if (app_button(app, ui_id(ui, S8("fechar")), &close).clicked && open) {
            app_modal_close(app, &c->chooser);
        }
    }
    app_space_y(app, 24.0f);

    // Os dois cartões (um embaixo do outro numa janela estreita). A situação primeiro
    // ("planejamento amplo" e "focado" pediam entender o produto antes de escolher); o modo do
    // plano e o uso para outras provas, no apoio.
    const Str8 pre_line = S8("O edital ainda não foi publicado.");
    const Str8 pre_more = S8("Um plano amplo, por temas. Também serve para a OAB e outras provas.");
    const Str8 pos_line = S8("Já tenho o edital publicado.");
    const Str8 pos_more = S8("Um plano focado nele: o agente lê do PDF as matérias, os tópicos e "
                             "as datas.");
    bool beside = width >= 520.0f;
    f32 card_w = beside ? floorf((width - 20.0f) * 0.5f) : width;
    f32 pre_h = config_choice_height(app, pre_line, pre_more, card_w);
    f32 pos_h = config_choice_height(app, pos_line, pos_more, card_w);
    if (beside) {
        pre_h = pos_h = MAX(pre_h, pos_h); // lado a lado, da mesma altura
    }
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(beside ? pre_h : pre_h + 16.0f + pos_h)})
    {
        bool pre = c->chooser_kind == APP_CONFIG_PRE;
        UI_Id pre_id = ui_id(ui, S8("pre-edital"));
        app_anchor_node(app, APP_ANCHOR_CHOOSER_PRE, pre_id);
        if (config_choice(app, pre_id, app->icons[APP_ICON_LAYER_GROUP], S8("Pré-Edital"), pre_line,
                          pre_more, pre, 0.0f, card_w, pre_h) &&
            open) {
            c->chooser_kind = APP_CONFIG_PRE;
        }
        UI_Style second =
            app_place(beside ? card_w + 20.0f : 0.0f, beside ? 0.0f : pre_h + 16.0f, card_w, pos_h);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &second)
        {
            if (config_choice(app, ui_id(ui, S8("pos-edital")), app->icons[APP_ICON_CALENDAR_DAYS],
                              S8("Pós-Edital"), pos_line, pos_more, !pre, 0.0f, card_w, pos_h) &&
                open) {
                c->chooser_kind = APP_CONFIG_POS;
            }
        }
    }
    app_space_y(app, 24.0f);
    app_divider(app);

    // Rodapé: Cancelar e Continuar, no meio.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(64.0f)})
    {
        const UI_TextStyle *style = &app->text.button;
        Str8 next_label = S8("Continuar");
        f32 next_w = app_measure(style, next_label) + 32.0f + 22.0f;
        f32 cancel_w = MAX(120.0f, app_measure(style, S8("Cancelar")) + 32.0f);
        f32 left = floorf((width - cancel_w - 16.0f - next_w) * 0.5f);
        App_Button cancel = {
            .kind = APP_BUTTON_SECONDARY,
            .label = S8("Cancelar"),
            .text = style,
            .box = app_place(left, 24.0f, cancel_w, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        cancel.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("cancelar")), &cancel).clicked && open) {
            app_modal_close(app, &c->chooser);
        }
        UI_Id next_id = ui_id(ui, S8("continuar"));
        app_anchor_node(app, APP_ANCHOR_CHOOSER_GO, next_id);
        App_Button next = {
            .kind = APP_BUTTON_PRIMARY,
            .icon = app->icons[APP_ICON_ARROW_RIGHT],
            .icon_size = 13.0f,
            .icon_after = true,
            .label = next_label,
            .text = style,
            .box = app_place(left + cancel_w + 16.0f, 24.0f, next_w, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        next.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, next_id, &next).clicked && open) {
            // A escolha sai e o popup do tipo entra no lugar; o foco volta ao "Adicionar edital".
            UI_Id opener = c->chooser.opener;
            app_modal_close(app, &c->chooser);
            app->focus_after = 0;
            config_popup_open(app, c->chooser_kind, opener);
        }
        if (open && c->chooser_focus) {
            c->chooser_focus = false;
            ui_focus_set(ui, next_id, false);
        }
    }
    app_modal_end(app);
}
