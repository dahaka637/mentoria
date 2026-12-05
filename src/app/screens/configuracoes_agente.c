// configuracoes_agente.c — Configurações › Agente de IA (docs/design-visual.md, "Configurações" e
// "Assistente de IA"). Sem agente registrado: o que fazer e o botão que copia as instruções de
// configuração (o agente as lê e aparece aqui sozinho). Com agente: à esquerda, quem é (o robô, o
// nome, o selo do teste, a versão e quando foi testado), o modelo e o esforço padrão e as
// permissões (combobox, gravados no banco para o registro que o dono viu: o restrito, recomendado,
// ou o completo, com o alcance de cada um por extenso); à direita, as janelas de uso de verdade (a
// barra, o quanto foi usado e quando volta), lidas pelo teste e a cada pedido, ou a nota curta
// embaixo dos controles quando não há janelas; embaixo, Testar conexão, Copiar instruções e
// Desvincular (com confirmação), que descem de linha quando não cabem.

static constexpr f32 CONFIG_AGENT_TOP = 196.0f;         // o topo da frase das permissões
static constexpr f32 CONFIG_USAGE_ROW = 52.0f;          // uma janela de uso
static constexpr f32 CONFIG_NOTE_LINE = 19.0f;          // a entrelinha das frases do painel
static constexpr u64 CONFIG_TEST_LIMIT_US = 180000000u; // o teste que não volta em 3 min desiste
static constexpr i64 CONFIG_DAY_MINUTES = 1440;

// "Volta em 1 h 42 min", "Volta em 3 d 12 h", "Volta em 12 min"; vazio se não se sabe; `renewed`
// diz se a hora já passou.
static Str8 config_reset_text(App *app, Str8 resets_at, bool *renewed)
{
    *renewed = false;
    i64 at = app_iso_seconds(resets_at);
    i64 now = app_iso_seconds(app_now_iso(app));
    if (at < 0 || now < 0) {
        return (Str8) {0};
    }
    i64 left = at - now;
    if (left <= 0) {
        *renewed = true;
        return S8("Já renovou");
    }
    i64 minutes = (left + 59) / 60;
    if (minutes < CONFIG_DAY_MINUTES) {
        Str8 time = app_format_minutes(app->frame_arena, minutes);
        return str8_fmt(app->frame_arena, "Volta em %.*s", (int) time.len, time.data);
    }
    return str8_fmt(app->frame_arena, "Volta em %lld d %lld h",
                    (long long) (minutes / CONFIG_DAY_MINUTES), (long long) (minutes / 60 % 24));
}

// "há instantes", "há 12 min", "há 3 h", "em 21/11" (o quanto faz de um instante do banco).
static Str8 config_ago(App *app, Str8 at)
{
    i64 then = app_iso_seconds(at);
    i64 now = app_iso_seconds(app_now_iso(app));
    if (then < 0 || now < 0) {
        return (Str8) {0};
    }
    i64 minutes = (now - then) / 60;
    if (minutes < 1) {
        return S8("há instantes");
    }
    if (minutes < 60) {
        return str8_fmt(app->frame_arena, "há %lld min", (long long) minutes);
    }
    if (minutes < CONFIG_DAY_MINUTES) {
        return str8_fmt(app->frame_arena, "há %lld h", (long long) (minutes / 60));
    }
    return str8_fmt(app->frame_arena, "em %.*s/%.*s", 2, at.data + 8, 2, at.data + 5);
}

// Uma janela de uso numa linha de `h` dp em (x, y): o ícone, o nome, a barra, o uso e a volta.
// Depois da hora da volta, o relógio prova que a janela renovou, não o quanto já se usou dela: a
// barra sai e a linha espera a próxima leitura (um "0% usado" seria inventado).
static void config_usage_row(App *app, u32 index, const Db_AgentWindow *window, f32 x, f32 y, f32 w,
                             f32 h)
{
    const App_Theme *t = app->theme;
    bool renewed = false;
    Str8 reset = config_reset_text(app, window->resets_at, &renewed);
    f32 used = f32_clamp(window->used / 100.0f, 0.0f, 1.0f);
    Color tone = used >= 0.9f ? t->danger : used >= 0.7f ? t->warn : t->info; // o uso é quantidade
    f32 mid = y + h * 0.5f;
    bool weekly =
        window->minutes >= 24 * 60 || str8_find(window->name, S8("eman"), 0) < window->name.len;
    app_icon(app, app->icons[weekly ? APP_ICON_CALENDAR_DAYS : APP_ICON_CLOCK], 15.0f,
             renewed ? t->text_faint : tone, x + 10.0f, mid);
    UI_TextStyle label = app_text_style(app->fonts.medium, APP_TYPE_BODY, t->text);
    f32 name_w = MIN(190.0f, floorf(w * 0.3f));
    app_text_box(app, window->name, &label, x + 34.0f, app_baseline_center(app, y, h, &label),
                 name_w - 34.0f, UI_ALIGN_START);
    UI_TextStyle value = app_text_style(app->fonts.medium, APP_TYPE_BODY, t->text);
    UI_TextStyle muted = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
    f32 reset_w = 150.0f;
    f32 used_w = 92.0f;
    f32 bar_x = x + name_w + 8.0f;
    f32 bar_w = MAX(48.0f, w - name_w - 8.0f - used_w - reset_w - 16.0f);
    if (renewed) {
        app_text_box(app, S8("Aguardando a próxima leitura"), &muted, bar_x,
                     app_baseline_center(app, y, h, &muted), bar_w + 16.0f + used_w,
                     UI_ALIGN_START);
    } else {
        app_progress_bar(app, ui_id_index(app->ui, S8("uso"), index), bar_x, mid - 3.5f, bar_w,
                         7.0f, used, tone);
        app_text_box(app, str8_fmt(app->frame_arena, "%d%% usado", f32_round_to_i32(used * 100.0f)),
                     &value, bar_x + bar_w + 16.0f, app_baseline_center(app, y, h, &value), used_w,
                     UI_ALIGN_START);
    }
    f32 rule_x = x + w - reset_w;
    app_rect(app, rule_x, y + 12.0f, 1.0f, h - 24.0f, t->divider, 0.0f);
    app_text_box(app, reset.len > 0 ? reset : S8("Volta: —"), &muted, rule_x + 18.0f,
                 app_baseline_center(app, y, h, &muted), reset_w - 18.0f, UI_ALIGN_START);
}

// O que o teste comprova: o do Claude pede o uso à CLI (ela responde, logada); o do Codex e o do
// Gemini só a versão (o programa existe e abre). O selo diz o que foi comprovado.
static bool config_agent_connects(const Db_Agent *agent) { return agent->kind == DB_AGENT_CLAUDE; }

// O selo do teste ao lado do nome: Conectado ou Disponível (verde), Falhou (vermelho), Testando…
// (com os pontos girando) ou Não testado. O pedido de teste que não deu resultado (não começou ou
// não terminou) é Falhou, sem reaproveitar o resultado de antes.
static f32 config_agent_seal(App *app, f32 x, f32 y)
{
    const App_Theme *t = app->theme;
    const App_Assistant *s = &app->assistant;
    Str8 label = S8("Não testado");
    Color tone = t->text_muted;
    if (s->testing) {
        label = S8("Testando…");
        tone = t->info; // esperar a CLI é processar algo acompanhado
    } else if (s->test_issue != APP_TEST_ISSUE_NONE) {
        label = S8("Falhou");
        tone = t->danger;
    } else if (s->agent.tested_at.len > 0) {
        label = !s->agent.test_ok                  ? S8("Falhou")
                : config_agent_connects(&s->agent) ? S8("Conectado")
                                                   : S8("Disponível");
        tone = s->agent.test_ok ? app_tone_style(t, APP_TONE_CORRECT).text : t->danger;
    }
    UI_TextStyle seal = app_text_style(app->fonts.medium, APP_TYPE_META, tone);
    f32 w = 25.0f + app_measure(&seal, label) + 12.0f;
    app_outline_rect(app, x, y, w, 26.0f, app_alpha(tone, 0.13f), app_alpha(tone, 0.38f), 13.0f);
    if (s->testing) {
        app_notif_spinner(app, x + 14.0f, y + 13.0f, 5.0f, tone);
    } else {
        app_rect(app, x + 11.0f, y + 9.5f, 7.0f, 7.0f, tone, 3.5f);
    }
    app_text_fit(app, label, &seal, x + 25.0f, app_baseline_center(app, y, 26.0f, &seal));
    return w;
}

// Um combobox de escolha (o modelo ou o esforço): "Padrão do agente" e os da lista do registro. Um
// valor gravado fora da lista (a lista vazia aceita qualquer um) aparece como ele é, não como o
// padrão. Devolve o escolhido (vazio: o padrão) quando muda neste quadro; `changed` diz se mudou.
static Str8 config_agent_pick(App *app, UI_Id id, Str8 label, App_Combo *combo, const Str8 *values,
                              u32 count, Str8 current, f32 x, f32 y, f32 w, bool *changed)
{
    App_ComboItem *items = PUSH_ARRAY(app->frame_arena, App_ComboItem, count + 2u);
    const Str8 *names = values;
    items[0] = (App_ComboItem) {.label = S8("Padrão do agente"), .color = UINT32_MAX};
    i32 selected = 0;
    for (u32 i = 0; i < count; i++) {
        items[i + 1u] = (App_ComboItem) {.label = values[i], .color = UINT32_MAX};
        if (str8_equal(values[i], current)) {
            selected = (i32) i + 1;
        }
    }
    u32 total = count + 1u;
    if (current.len > 0 && selected == 0) {
        Str8 *extended = PUSH_ARRAY(app->frame_arena, Str8, count + 1u);
        for (u32 i = 0; i < count; i++) {
            extended[i] = values[i];
        }
        extended[count] = current;
        names = extended;
        items[total] = (App_ComboItem) {.label = current, .color = UINT32_MAX};
        selected = (i32) total++;
    }
    if (!combo->open) {
        combo->selected = selected; // o banco manda (outro processo pode ter trocado)
    }
    App_ComboResult result = app_combobox(app, id, combo,
                                          &(App_ComboStyle) {.items = items,
                                                             .count = total,
                                                             .width = w,
                                                             .placeholder = S8("Padrão do agente"),
                                                             .label = label,
                                                             .empty_prefix = S8("Nada com “"),
                                                             .empty_suffix = S8("”."),
                                                             .flags = UI_NODE_ABSOLUTE,
                                                             .x = x,
                                                             .y = y});
    *changed = result.chosen && combo->selected >= 0 && combo->selected != selected;
    return *changed && combo->selected > 0 ? names[combo->selected - 1] : (Str8) {0};
}

// O alcance das permissões do agente, por extenso (o que o dono precisa saber, sem o mecanismo):
// `warn` quando ele age no computador sem pedir confirmação.
static Str8 config_agent_reach(App *app, const Db_Agent *agent, bool *warn)
{
    const char *reason = "";
    bool restricted_ok = db_agent_restricted_available(agent->kind, &reason);
    *warn = !restricted_ok || agent->profile == DB_AGENT_COMPLETO;
    if (!restricted_ok) {
        // O motivo técnico (reason) fica na ferramenta; aqui, o que muda para o dono.
        Str8 kind = db_agent_kind_label(agent->kind);
        return str8_fmt(app->frame_arena,
                        "O %.*s não tem o modo restrito: pode alterar arquivos e executar ações no "
                        "computador sem pedir confirmação.",
                        (int) kind.len, kind.data);
    }
    if (agent->profile == DB_AGENT_COMPLETO) {
        return S8("Pode alterar arquivos e executar ações no computador sem pedir confirmação.");
    }
    // O Restrito do Codex limita a escrita e a rede, não a leitura: a tela diz a verdade
    // (etapa-10/PRIVACIDADE.md); o do Claude Code prende as duas aos dados de estudo.
    return agent->kind == DB_AGENT_CLAUDE
               ? S8("Lê e altera apenas os dados de estudo do MentorIA.")
               : S8("Altera apenas os dados de estudo do MentorIA, sem acesso à internet, mas "
                    "pode ler os arquivos do computador.");
}

// As permissões: "Restrito (recomendado)" e "Completo" (sem o restrito para a CLI aqui, só o
// completo).
static void config_agent_profile(App *app, const Db_Agent *agent, f32 x, f32 y, f32 w)
{
    App_Assistant *s = &app->assistant;
    const char *reason = "";
    bool restricted_ok = db_agent_restricted_available(agent->kind, &reason);
    App_ComboItem items[2] = {
        {.label = S8("Restrito (recomendado)"), .color = UINT32_MAX},
        {.label = S8("Completo"), .color = UINT32_MAX},
    };
    u32 first = restricted_ok ? 0u : 1u; // sem o restrito, a lista é só o completo
    i32 selected = agent->profile == DB_AGENT_COMPLETO ? 1 - (i32) first : restricted_ok ? 0 : -1;
    if (!s->profile.open) {
        s->profile.selected = selected; // o banco manda
    }
    App_ComboResult result =
        app_combobox(app, ui_id(app->ui, S8("perfil")), &s->profile,
                     &(App_ComboStyle) {.items = items + first,
                                        .count = 2u - first,
                                        .width = w,
                                        .placeholder = S8("Restrito (não disponível aqui)"),
                                        .label = S8("Permissões"),
                                        .empty_prefix = S8("Nada com “"),
                                        .empty_suffix = S8("”."),
                                        .flags = UI_NODE_ABSOLUTE,
                                        .x = x,
                                        .y = y});
    if (result.chosen && s->profile.selected >= 0 && s->profile.selected != selected) {
        s->pick_profile =
            (u32) s->profile.selected + first == 0u ? DB_AGENT_RESTRITO : DB_AGENT_COMPLETO;
        s->pick_seen = app_agent_seen(agent);
        s->set_profile = true;
        app_request_frame(app);
    }
}

// Uma frase em várias linhas de CONFIG_NOTE_LINE dp com o topo em (x, top), `w` dp; devolve a
// altura.
static f32 config_note(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 top, f32 w)
{
    App_Lines lines = app_wrap(style, text, w);
    for (u32 i = 0; i < lines.count; i++) {
        app_text_box(app, lines.line[i], style, x,
                     top + CONFIG_NOTE_LINE * (f32) i +
                         app_baseline_center(app, 0.0f, CONFIG_NOTE_LINE, style),
                     w, UI_ALIGN_START);
    }
    return CONFIG_NOTE_LINE * (f32) lines.count;
}

static f32 config_note_height(const UI_TextStyle *style, Str8 text, f32 w)
{
    return CONFIG_NOTE_LINE * (f32) app_wrap(style, text, w).count;
}

// Sem agente: uma declaração só, em tom neutro (é o estado normal de quem começa, não um alarme),
// o que fazer e o botão das instruções.
static void config_agent_missing(App *app, f32 inner)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    App_Assistant *s = &app->assistant;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_ROW, .gap = 18.0f})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(52.0f), .height = ui_fixed(52.0f)})
        {
            app_icon_tile(app, app->icons[APP_ICON_ROBOT], 0.0f, 0.0f, 52.0f, 22.0f, t->text_muted);
        }
        f32 column = inner - 52.0f - 18.0f; // o texto na largura do painel
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(column),
                             .direction = UI_DIRECTION_COLUMN,
                             .gap = 6.0f,
                             .padding = {.top = 2.0f}})
        {
            UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text);
            ui_text(ui, S8("Nenhum agente de IA configurado"), &title);
            UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_BODY, t->text_muted);
            body.wrap = UI_WRAP_WORDS;
            body.ellipsis = false;
            ui_rich_text(
                ui, 0,
                S8("O assistente do app precisa de um agente de IA. Copie as instruções e "
                   "cole no Claude Code, no Codex ou no Gemini CLI: depois da configuração, "
                   "o agente aparece aqui, com o modelo e o uso."),
                &body, &(UI_RichText) {.first_paragraph = UI_RICH_ALIGN_JUSTIFY});
            app_space_y(app, 10.0f);
            Str8 label = S8("Copiar instruções de configuração");
            f32 w = MIN(app_measure(&app->text.button, label) + 32.0f + 22.0f, column);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(column), .height = ui_fixed(APP_BUTTON_HEIGHT)})
            {
                App_Button copy = {
                    .kind = APP_BUTTON_PRIMARY,
                    .icon = app->icons[APP_ICON_COPY],
                    .icon_size = 13.0f,
                    .label = label,
                    .text = &app->text.button,
                    .box = app_place(0.0f, 0.0f, w, APP_BUTTON_HEIGHT),
                    .flags = UI_NODE_ABSOLUTE,
                };
                copy.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                app_anchor_node(app, APP_ANCHOR_AGENT_COPY, ui_id(ui, S8("copiar-prompt")));
                if (app_button(app, ui_id(ui, S8("copiar-prompt")), &copy).clicked) {
                    s->copy_prompt = true;
                    app_request_frame(app);
                }
            }
        }
    }
}

// A frase do pedido de teste que não deu resultado, ou do último teste que falhou; vazio = nenhuma.
static Str8 config_agent_failure(App *app)
{
    const App_Assistant *s = &app->assistant;
    const Db_Agent *agent = &s->agent;
    if (s->testing) {
        return (Str8) {0};
    }
    if (s->test_issue == APP_TEST_ISSUE_NOT_STARTED) {
        return S8("O teste não começou: o programa do agente não abriu neste computador.");
    }
    if (s->test_issue == APP_TEST_ISSUE_NOT_FINISHED) {
        return S8("O teste não terminou em 3 minutos: o agente não respondeu.");
    }
    if (agent->tested_at.len > 0 && !agent->test_ok && agent->test_message.len > 0) {
        return str8_fmt(app->frame_arena, "O último teste falhou: %.*s",
                        (int) agent->test_message.len, agent->test_message.data);
    }
    return (Str8) {0};
}

// As ações, da esquerda para a direita e descendo de linha quando não cabem inteiras (o
// Desvincular, à parte, na direita da última linha quando cabe com folga). Devolve a altura.
static f32 config_agent_actions(App *app, f32 inner, bool draw)
{
    UI_State *ui = app->ui;
    App_Assistant *s = &app->assistant;
    const Db_Agent *agent = &s->agent;
    bool failed = config_agent_failure(app).len > 0;
    Str8 test_label = s->testing                     ? S8("Testando…")
                      : failed                       ? S8("Tentar de novo")
                      : config_agent_connects(agent) ? S8("Testar conexão")
                                                     : S8("Verificar agente");
    struct {
        const char *key;
        App_ButtonKind kind;
        App_IconId icon;
        Str8 label;
        bool disabled;
    } actions[] = {
        {"testar", APP_BUTTON_SECONDARY, APP_ICON_ARROWS_ROTATE, test_label, s->testing},
        {"copiar-de-novo", APP_BUTTON_GHOST, APP_ICON_COPY, S8("Copiar instruções"), false},
        {"desvincular", APP_BUTTON_GHOST, APP_ICON_XMARK, S8("Desvincular"), false},
    };
    constexpr f32 GAP = 12.0f;
    f32 x = 0.0f;
    f32 y = 0.0f;
    for (u32 i = 0; i < ARRAY_COUNT(actions); i++) {
        f32 w = MIN(app_measure(&app->text.button, actions[i].label) + 32.0f + 22.0f, inner);
        bool last = i + 1u == ARRAY_COUNT(actions);
        // O Desvincular fica longe das outras (24 dp ao menos); sem folga, na linha de baixo.
        f32 need = last ? 24.0f : 0.0f;
        if (x > 0.0f && x + need + w > inner) {
            x = 0.0f;
            y += APP_BUTTON_HEIGHT + 8.0f;
        }
        f32 bx = last && x > 0.0f ? inner - w : x;
        if (draw) {
            App_Button button = {
                .kind = actions[i].kind,
                .icon = app->icons[actions[i].icon],
                .icon_size = 13.0f,
                .label = actions[i].label,
                .text = &app->text.button,
                .box = app_place(bx, y, w, APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE | (actions[i].disabled ? UI_NODE_DISABLED : 0u),
            };
            button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (actions[i].disabled) {
                button.box.fade = 0.5f;
            }
            UI_Id id = ui_id(ui, str8_cstr(actions[i].key));
            if (app_button(app, id, &button).clicked && !actions[i].disabled) {
                if (i == 0) {
                    s->test = true;
                } else if (i == 1) {
                    s->copy_prompt = true;
                } else {
                    s->unregister_seen = app_agent_seen(agent);
                    app_confirm_open(app, APP_CONFIRM_AGENT_UNREGISTER, 0,
                                     db_agent_kind_label(agent->kind), id);
                }
                app_request_frame(app);
            }
        }
        x += w + GAP;
    }
    return y + APP_BUTTON_HEIGHT;
}

// Com agente: quem é, o modelo e o esforço, as permissões, as janelas de uso e as ações.
static void config_agent_present(App *app, f32 inner)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    App_Assistant *s = &app->assistant;
    const Db_Agent *agent = &s->agent;
    if (s->model.query.data == nullptr) {
        app_combo_init(&s->model, app->arena);
        app_combo_init(&s->effort, app->arena);
        app_combo_init(&s->profile, app->arena);
    }
    // A coluna dos limites só com janelas para mostrar: sem elas, a nota vai embaixo dos
    // controles, sem reservar 60% da largura para uma frase.
    bool windows = agent->window_count > 0;
    // O uso ao lado só quando os seletores ainda ficam com 220 dp cada (réplica 19b: no limiar de
    // 980, cortavam "Padrão do agente").
    bool beside = windows && floorf(inner * 0.40f) - 70.0f >= 2.0f * 220.0f + 16.0f;
    f32 left_w = beside ? floorf(inner * 0.40f) : inner;
    f32 control_w = MIN(left_w - 70.0f, 620.0f); // os seletores não esticam na largura inteira
    bool warn = false;
    Str8 reach = config_agent_reach(app, agent, &warn);
    UI_TextStyle note =
        app_text_style(app->fonts.regular, APP_TYPE_META, warn ? t->warn : t->text_muted);
    f32 reach_h = config_note_height(&note, reach, control_w);
    // A dica do modelo: o método guia o agente, mas a qualidade do plano vem do modelo.
    Str8 tip = S8("Para montar o edital e o cronograma, um modelo forte no esforço alto dá um "
                  "resultado bem melhor; o dia a dia pode ir com um mais leve.");
    UI_TextStyle tip_style = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
    f32 tip_h = config_note_height(&tip_style, tip, control_w);
    f32 left_h = CONFIG_AGENT_TOP + reach_h + 10.0f + tip_h;
    UI_TextStyle head = app_text_style(app->fonts.medium, APP_TYPE_META, t->text_muted);
    UI_TextStyle usage_note = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
    Str8 usage_text = agent->usage_note.len > 0
                          ? agent->usage_note
                          : S8("O uso aparece depois do teste de conexão ou do primeiro pedido.");
    f32 usage_h = windows ? CONFIG_USAGE_ROW * (f32) agent->window_count + 22.0f
                          : 30.0f + config_note_height(&usage_note, usage_text, control_w);
    f32 block_h = beside    ? MAX(left_h, usage_h)
                  : windows ? left_h + 20.0f + usage_h
                            : left_h + 16.0f + usage_h;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(block_h)})
    {
        // Quem é: o robô, o nome, o selo, a versão e quando foi testado (o caminho do executável
        // é diagnóstico: fica na ferramenta).
        app_icon_tile(app, app->icons[APP_ICON_ROBOT], 0.0f, 0.0f, 52.0f, 22.0f, t->text_muted);
        Str8 kind = db_agent_kind_label(agent->kind);
        UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text);
        app_text_fit(app, kind, &name, 70.0f, 22.0f);
        (void) config_agent_seal(app, 70.0f + app_measure(&name, kind) + 14.0f, 3.0f);
        UI_TextStyle meta = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
        Str8List facts = {0};
        if (agent->version.len > 0) {
            str8_list_push(app->frame_arena, &facts,
                           str8_fmt(app->frame_arena, "versão %.*s", (int) agent->version.len,
                                    agent->version.data));
        }
        Str8 tested = config_ago(app, agent->tested_at);
        if (tested.len > 0) {
            str8_list_push(
                app->frame_arena, &facts,
                str8_fmt(app->frame_arena, "testado %.*s", (int) tested.len, tested.data));
        }
        app_text_box(app, str8_list_join(app->frame_arena, &facts, S8(" · ")), &meta, 70.0f, 44.0f,
                     left_w - 70.0f, UI_ALIGN_START);
        // O modelo e o esforço padrão; a escolha vale para o registro que estava na tela.
        f32 select_w = floorf((control_w - 16.0f) * 0.5f);
        UI_TextStyle label = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
        app_text_box(app, S8("Modelo"), &label, 70.0f, 70.0f, select_w, UI_ALIGN_START);
        app_text_box(app, S8("Esforço de raciocínio"), &label, 70.0f + select_w + 16.0f, 70.0f,
                     select_w, UI_ALIGN_START);
        bool model_changed = false;
        bool effort_changed = false;
        Str8 model = config_agent_pick(app, ui_id(ui, S8("modelo")), S8("Modelo"), &s->model,
                                       agent->models, agent->model_count, agent->model, 70.0f,
                                       78.0f, select_w, &model_changed);
        Str8 effort =
            config_agent_pick(app, ui_id(ui, S8("esforco")), S8("Esforço de raciocínio"),
                              &s->effort, agent->efforts, agent->effort_count, agent->effort,
                              70.0f + select_w + 16.0f, 78.0f, select_w, &effort_changed);
        if (model_changed || effort_changed) {
            Arena *a = app_assistant_pending(app);
            s->pick_model = str8_copy(a, model_changed ? model : agent->model);
            s->pick_effort = str8_copy(a, effort_changed ? effort : agent->effort);
            s->pick_seen = app_agent_seen(agent);
            s->set_defaults = true;
            app_request_frame(app);
        }
        // As permissões, embaixo, na largura dos dois, com o alcance por extenso.
        app_text_fit(app, S8("Permissões"), &label, 70.0f, 140.0f);
        config_agent_profile(app, agent, 70.0f, 148.0f, control_w);
        (void) config_note(app, reach, &note, 70.0f, CONFIG_AGENT_TOP, control_w);
        (void) config_note(app, tip, &tip_style, 70.0f, CONFIG_AGENT_TOP + reach_h + 10.0f,
                           control_w);

        // O uso: as janelas à direita (ou embaixo); sem janelas, a nota embaixo dos controles.
        f32 ux = beside ? left_w + 40.0f : windows ? 0.0f : 70.0f;
        f32 uy = beside ? 0.0f : left_h + (windows ? 20.0f : 16.0f);
        f32 uw = beside ? inner - ux : windows ? inner : control_w;
        if (beside) {
            app_rect(app, left_w + 16.0f, 4.0f, 1.0f, block_h - 8.0f, t->divider, 0.0f);
        }
        app_text_fit(app, S8("Limites de uso"), &head, ux, uy + 12.0f);
        Str8 when = config_ago(app, agent->usage_at);
        if (when.len > 0) {
            UI_TextStyle faint = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_faint);
            app_text_fit(app, str8_fmt(app->frame_arena, "· lidos %.*s", (int) when.len, when.data),
                         &faint, ux + app_measure(&head, S8("Limites de uso")) + 6.0f, uy + 12.0f);
        }
        for (u32 i = 0; i < agent->window_count; i++) {
            f32 ry = uy + 22.0f + CONFIG_USAGE_ROW * (f32) i;
            if (i > 0) {
                app_rect(app, ux, ry, uw, 1.0f, t->hairline, 0.0f);
            }
            config_usage_row(app, i, &agent->windows[i], ux, ry, uw, CONFIG_USAGE_ROW);
        }
        if (!windows) {
            (void) config_note(app, usage_text, &usage_note, ux, uy + 24.0f, uw);
        }
    }
    // O teste que não deu resultado, ou o último que falhou, por extenso.
    Str8 failure = config_agent_failure(app);
    if (failure.len > 0) {
        app_space_y(app, 12.0f);
        UI_TextStyle error = app_text_style(app->fonts.regular, APP_TYPE_META, t->danger);
        error.wrap = UI_WRAP_WORDS;
        error.ellipsis = false;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)}) { ui_text(ui, failure, &error); }
    }
    app_space_y(app, 18.0f);
    app_divider(app);
    app_space_y(app, 16.0f);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(inner),
                         .height = ui_fixed(config_agent_actions(app, inner, false))})
    {
        (void) config_agent_actions(app, inner, true);
    }
}

// A leitura do agente falhou antes da primeira boa: o painel diz, com "Tentar de novo", em vez de
// parecer que não há agente.
static void config_agent_load_failed(App *app, f32 inner)
{
    App_Assistant *s = &app->assistant;
    UI_NODE(app->ui, ui_id(app->ui, S8("agente-falhou")), 0,
            &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_COLUMN})
    {
        if (app_empty_block_in(
                app, inner, S8("Não foi possível ler o agente de IA"),
                app_failure_reason(app->frame_arena, str8(s->load_error, s->load_error_len), true),
                app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                .clicked) {
            s->due = true;
            app_request_frame(app);
        }
    }
}

static void configuracoes_agent(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    App_Assistant *s = &app->assistant;
    f32 inner = app_panel_inner(width);
    // O teste que não volta (o runner não abriu, a CLI travou) desiste e diz: o botão volta a
    // valer como "Tentar de novo".
    if (s->testing && app->time_us - s->testing_since_us > CONFIG_TEST_LIMIT_US) {
        s->testing = false;
        s->test_issue = APP_TEST_ISSUE_NOT_FINISHED;
    }
    // "Volta em…" e "lidos há…" andam com o relógio (só com o agente, que é quem os mostra).
    if (s->agent.present) {
        app_wake_at(app, app->time_us + 30000000u);
    }
    bool failed = !s->loaded && s->load_error_len > 0;
    UI_Style panel = app_panel(app, width);
    UI_NODE(ui, 0, 0, &panel)
    {
        app_anchor_fill(app, APP_ANCHOR_CONFIG_AGENT, APP_PANEL_PAD_X);
        Str8 subtitle = S8("O agente do assistente, o modelo, as permissões e o uso");
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .height = ui_fixed(app_panel_head_height(app, subtitle, inner))})
        {
            app_panel_head_wrapped(app, APP_ICON_WAND, t->text_muted, S8("Agente de IA"),
                                   (Str8) {0}, subtitle, inner);
        }
        app_space_y(app, 14.0f);
        app_divider(app);
        app_space_y(app, 18.0f);
        if (failed) {
            config_agent_load_failed(app, inner);
        } else if (s->agent.present) {
            config_agent_present(app, inner);
        } else if (s->loaded) {
            config_agent_missing(app, inner);
        }
    }
}
