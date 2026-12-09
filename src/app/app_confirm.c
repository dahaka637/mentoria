// app_confirm.c — o popup de confirmação (docs/design-visual.md, "Confirmação"): antes de uma ação
// que não se desfaz com um clique (resetar um simulado, desistir de um pedido de análise), uma
// caixa estreita no meio da janela, sobre o véu do modal do app: à esquerda, o ladrilho com o ícone
// da ação no vermelho do perigo; ao lado, a pergunta e o que muda e o que fica; embaixo, à direita,
// Cancelar e a ação (APP_BUTTON_DANGER). O foco abre em Cancelar (Enter não confirma por engano;
// Tab chega à ação); Esc, o clique no véu e Cancelar fecham sem fazer nada. Cada ação é uma linha
// de App_ConfirmAction, com os textos em app_confirm_texts e o efeito em app_confirm_run.

static constexpr f32 APP_CONFIRM_WIDTH = 460.0f;
static constexpr f32 APP_CONFIRM_TILE = 40.0f;

typedef struct App_ConfirmTexts {
    App_IconId icon;
    Str8 title;
    Str8 message;
    Str8 action; // o rótulo do botão que confirma
} App_ConfirmTexts;

static App_ConfirmTexts app_confirm_texts(App *app, const App_Confirm *confirm)
{
    Str8 subject = str8(confirm->subject, confirm->subject_len);
    switch (confirm->action) {
    case APP_CONFIRM_SIM_RESET:
        return (App_ConfirmTexts) {
            .icon = APP_ICON_UNDO,
            .title = S8("Descartar esta tentativa?"),
            .message = str8_fmt(app->frame_arena,
                                "Esta tentativa de “%.*s” sai dos resultados, e o simulado volta "
                                "para os pendentes, para ser feito de novo do zero. A nota sai da "
                                "lista e da Evolução; as respostas desta vez continuam no "
                                "histórico das questões.",
                                (int) subject.len, (const char *) subject.data),
            .action = S8("Descartar tentativa"),
        };
    case APP_CONFIRM_REQUEST_CANCEL:
        return (App_ConfirmTexts) {
            .icon = APP_ICON_XMARK,
            .title = S8("Desistir do pedido?"),
            .message = str8_fmt(app->frame_arena,
                                "“%.*s” sai da fila do agente. Se a análise já começou, o que "
                                "ele já trouxe continua no app. O PDF, se houver, fica "
                                "guardado; para pedir de novo, adicione o edital outra vez.",
                                (int) subject.len, (const char *) subject.data),
            .action = S8("Desistir do pedido"),
        };
    case APP_CONFIRM_INK_CLEAR:
        return (App_ConfirmTexts) {
            .icon = APP_ICON_TRASH_CAN,
            .title = S8("Limpar todas as marcações?"),
            .message = confirm->target == 1
                           ? str8_fmt(app->frame_arena,
                                      "A marcação %.*s sai. Logo depois, Ctrl+Z a traz de volta.",
                                      (int) subject.len, (const char *) subject.data)
                           : str8_fmt(app->frame_arena,
                                      "As %lld marcações %.*s saem, de todas as questões: o "
                                      "marca-texto e o lápis. Logo depois, Ctrl+Z as traz de "
                                      "volta.",
                                      (long long) confirm->target, (int) subject.len,
                                      (const char *) subject.data),
            .action = S8("Limpar tudo"),
        };
    case APP_CONFIRM_AGENT_UNREGISTER:
        return (App_ConfirmTexts) {
            .icon = APP_ICON_XMARK,
            .title = S8("Desvincular o agente?"),
            .message = str8_fmt(app->frame_arena,
                                "O %.*s deixa de ser o assistente do app, e o chat fica parado "
                                "até outro agente ser configurado. As conversas e o histórico de "
                                "estudo continuam guardados.",
                                (int) subject.len, (const char *) subject.data),
            .action = S8("Desvincular"),
        };
    }
    UNREACHABLE();
}

// Abre a confirmação de `action` sobre `target`; `subject` é o nome citado na mensagem e `opener`
// recebe o foco de volta ao fechar.
static void app_confirm_open(App *app, App_ConfirmAction action, i64 target, Str8 subject,
                             UI_Id opener)
{
    App_Confirm *c = &app->confirm;
    app_modal_open(app, &c->modal, opener, 220.0f);
    c->modal.width = APP_CONFIRM_WIDTH;
    c->action = action;
    c->target = target;
    u64 len = str8_clip(subject, sizeof(c->subject)).len; // sem cortar um caractere ao meio
    memcpy(c->subject, subject.data, len);
    c->subject_len = (u16) len;
    c->focus_cancel = true;
    app_request_frame(app);
}

// Faz a ação confirmada e fecha. As ações que trocam dados que o quadro em curso ainda desenha
// ficam para o começo do quadro seguinte (o pedido adiado da tela).
static void app_confirm_run(App *app)
{
    App_Confirm *c = &app->confirm;
    switch (c->action) {
    case APP_CONFIRM_SIM_RESET:
        sim_defer(app, APP_SIM_PENDING_RESET, (Str8) {0}, c->target, APP_SIM_LIST);
        break;
    case APP_CONFIRM_REQUEST_CANCEL:
        app->configuracoes.cancel = c->target; // configuracoes_tick, no quadro seguinte
        app_request_frame(app);
        break;
    case APP_CONFIRM_AGENT_UNREGISTER:
        app->assistant.unregister = true; // app_assistant_tick, no quadro seguinte
        app_request_frame(app);
        break;
    case APP_CONFIRM_INK_CLEAR:
        app_ink_clear_all(app);
        break;
    }
    app_modal_close(app, &c->modal);
}

// O popup aberto, por cima do conteúdo (chamado pelo shell).
static void app_confirm_build(App *app)
{
    App_Confirm *c = &app->confirm;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_ModalSignal signal = {0};
    if (!app_modal_begin(app, &c->modal, ui_id(ui, S8("popup-confirmacao")), &signal)) {
        return;
    }
    App_ConfirmTexts texts = app_confirm_texts(app, c);
    f32 inner = app_modal_width(app, &c->modal) - 2.0f * APP_MODAL_PAD;
    UI_NODE(
        ui, 0, 0,
        &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_ROW, .gap = APP_SPACE_4})
    {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(APP_CONFIRM_TILE),
                             .height = ui_fixed(APP_CONFIRM_TILE),
                             .background = app_alpha(theme->danger, theme->dark ? 0.14f : 0.10f),
                             .radius = ui_corners_all(12.0f)})
        {
            app_icon(app, app->icons[texts.icon], 16.0f, theme->danger, APP_CONFIRM_TILE * 0.5f,
                     APP_CONFIRM_TILE * 0.5f);
        }
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner - APP_CONFIRM_TILE - APP_SPACE_4),
                             .direction = UI_DIRECTION_COLUMN,
                             .gap = APP_SPACE_2,
                             .padding = {.top = 6.0f}})
        {
            UI_TextStyle title = app_text_style(app->fonts.serif, 20.0f, theme->text);
            ui_text(ui, texts.title, &title);
            UI_TextStyle message = app_text_style(app->fonts.regular, 14.0f, theme->text_muted);
            message.wrap = UI_WRAP_WORDS;
            message.ellipsis = false;
            message.line_height = 1.55f;
            ui_text(ui, texts.message, &message);
        }
    }
    app_space_y(app, APP_SPACE_5);
    UI_Signal cancel = {0};
    UI_Signal confirm = {0};
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(inner),
                         .direction = UI_DIRECTION_ROW,
                         .align_x = UI_ALIGN_END,
                         .gap = APP_SPACE_3})
    {
        const UI_TextStyle *text = &app->text.button;
        App_Button no = {
            .kind = APP_BUTTON_SECONDARY,
            .label = S8("Cancelar"),
            .text = text,
            .box = {.width = ui_fixed(app_measure(text, S8("Cancelar")) + 40.0f),
                    .height = ui_fixed(APP_BUTTON_HEIGHT),
                    .radius = ui_corners_all(APP_BUTTON_RADIUS)},
        };
        c->cancel_id = ui_id(ui, S8("cancelar"));
        cancel = app_button(app, c->cancel_id, &no);
        App_Button yes = {
            .kind = APP_BUTTON_DANGER,
            .icon = app->icons[texts.icon],
            .icon_size = 12.0f,
            .label = texts.action,
            .text = text,
            .box = {.width = ui_fixed(app_measure(text, texts.action) + 12.0f +
                                      APP_BUTTON_ICON_GAP + 40.0f),
                    .height = ui_fixed(APP_BUTTON_HEIGHT),
                    .radius = ui_corners_all(APP_BUTTON_RADIUS)},
        };
        c->confirm_id = ui_id(ui, S8("confirmar"));
        confirm = app_button(app, c->confirm_id, &yes);
    }
    if (c->focus_cancel && c->modal.open) {
        c->focus_cancel = false;
        ui_focus_set(ui, c->cancel_id, c->modal.opener_visible);
    }
    app_modal_end(app);
    if (!c->modal.open) {
        return; // saindo: inerte
    }
    if (confirm.clicked) {
        app_confirm_run(app);
    } else if (cancel.clicked || signal.escape || signal.scrim_clicked) {
        app_modal_close(app, &c->modal);
    }
}
