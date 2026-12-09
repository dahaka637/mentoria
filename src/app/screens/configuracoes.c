// configuracoes.c — Configurações (docs/design-visual.md, "Configurações"): painéis na coluna
// inteira (app_panel): a aparência numa linha só (tema, escala da interface e reduzir movimento,
// que valem assim que clicados e ficam no banco); os editais (o "Adicionar edital", o edital em
// estudo e os dados dele, a fila do agente: configuracoes_editais.c, com a escolha do tipo em
// configuracoes_escolha.c e o popup de cada um em configuracoes_popup.c); e o agente de IA
// (configuracoes_agente.c); no pé, fora dos painéis, a busca de atualizações. Os créditos que as
// licenças pedem vão nos arquivos de licença do pacote (docs/dependencias.md).

static const App_ThemeChoice CONFIGURACOES_THEMES[] = {APP_THEME_SYSTEM, APP_THEME_LIGHT,
                                                       APP_THEME_DARK};
static const f32 CONFIGURACOES_ZOOMS[] = {0.9f, 1.0f, 1.1f, 1.25f, 1.5f};

static constexpr f32 CONFIG_GAP = 24.0f; // entre os painéis

// app_shell.c: "Município de Concórdia (SC)" → "Concórdia (SC)".
static Str8 app_orgao_short(Str8 orgao);

// ---- Dados --------------------------------------------------------------------------------------

static void configuracoes_destroy(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    arena_destroy(c->arena);
    arena_destroy(c->popup.arena);
    arena_destroy(c->pending_arena);
}

// O passo de dados: os editais e os pedidos, ao entrar na tela e quando um edital, o edital em
// estudo ou um pedido mudou (`stale`); o seletor começa no edital em estudo.
static void configuracoes_load(App *app, bool entering, bool stale)
{
    App_Configuracoes *c = &app->configuracoes;
    if (c->loaded && !entering && !stale) {
        return;
    }
    if (c->arena == nullptr) {
        c->arena = arena_create(0);
    }
    arena_clear(c->arena);
    c->loaded = true;
    c->cargos = nullptr;
    c->cargo_count = 0;
    c->items = nullptr;
    c->requests = nullptr;
    c->request_count = 0;
    c->requests_error = (Str8) {0};
    c->error = (Str8) {0};
    app_combo_init(&c->edital, c->arena);
    if (app->db == nullptr) {
        return;
    }
    Str8 error = {0};
    if (!db_load_requests(app->db, c->arena, &c->requests, &c->request_count, &error)) {
        // Os pedidos dizem que não puderam ser lidos, com "Tentar de novo" (a lista sumia, e
        // parecia que não havia pedido nenhum); o resto da tela fica.
        c->requests = nullptr;
        c->request_count = 0;
        c->requests_error = str8_copy(c->arena, error);
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        error = (Str8) {0};
    }
    if (!db_list_cargos(app->db, c->arena, &c->cargos, &c->cargo_count, &error)) {
        c->error = str8_copy(c->arena, error);
        return;
    }
    c->items = PUSH_ARRAY(c->arena, App_ComboItem, MAX(c->cargo_count, 1u));
    for (u32 i = 0; i < c->cargo_count; i++) {
        const Db_CargoSummary *s = &c->cargos[i];
        Str8 orgao = app_orgao_short(s->orgao);
        c->items[i] = (App_ComboItem) {
            .label =
                str8_fmt(c->arena, "%.*s – %.*s – %.*s", (int) orgao.len, (const char *) orgao.data,
                         (int) s->edital_numero.len, (const char *) s->edital_numero.data,
                         (int) s->name.len, (const char *) s->name.data),
            .color = UINT32_MAX,
        };
        if (s->active) {
            c->edital.selected = (i32) i;
        }
    }
}

// ---- Ações --------------------------------------------------------------------------------------
// Os cliques da tela pedem; o quadro seguinte faz, antes da construção (configuracoes_tick).

// Troca o edital em estudo pela chave `cargo` (db_set_active_cargo): o app inteiro relê o outro
// no lugar (app_cargo_reload, no mesmo passo de dados). Não com o agente num pedido: ele grava no
// edital em estudo, e o pedido é da conversa deste.
static void config_select_active(App_Configuracoes *c); // configuracoes_editais.c

static void config_switch(App *app, Str8 cargo)
{
    // A troca recusada devolve o seletor ao edital em estudo de verdade (a ficha mostrava o
    // recusado como se fosse o em estudo).
    if (app->assistant.view.open_turn != 0) {
        config_select_active(&app->configuracoes);
        app_notice(app, S8("O agente está atendendo um pedido neste edital: espere a resposta (ou "
                           "pare o pedido no chat) para trocar."));
        return;
    }
    Str8 error = {0};
    App_Write write = {
        .kind = APP_WRITE_ACTIVE_CARGO, .domain = DB_DOMAIN_CONFIGURACAO, .text = {cargo}};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        config_select_active(&app->configuracoes);
        app_notice(app, error);
        return;
    }
    if (result == APP_WRITE_OK) {
        app->cargo_due = true;
        app_wrote(app, DB_DOMAIN_CONFIGURACAO, -1);
        app_notice_icon(app, S8("O edital em estudo mudou: o app inteiro mostra o escolhido."),
                        APP_ICON_CIRCLE_CHECK);
    }
}

// Os parâmetros do pedido (brain/API/banco-de-dados.md, "Os pedidos"): o objeto JSON que o agente
// lê. O pós-edital traz o cargo; o pré-edital, o objetivo e a previsão da prova ("AAAA-MM", ou
// null).
static Str8 config_request_params(Arena *arena, const App_ConfigRequest *r)
{
    static const char *const day_keys[7] = {"seg", "ter", "qua", "qui", "sex", "sab", "dom"};
    Str8List days = {0};
    for (u32 d = 0; d < 7; d++) {
        if ((r->days & (1u << d)) != 0) {
            str8_list_push(arena, &days, str8_fmt(arena, "\"%s\"", day_keys[d]));
        }
    }
    Str8 list = str8_list_join(arena, &days, S8(","));
    Str8 start = app_date_format_iso(arena, app_date_from_days(r->start));
    Str8 time = r->time_auto
                    ? S8("\"auto\"")
                    : str8_fmt(arena, "{\"semana_minutos\":%u,\"fim_de_semana_minutos\":%u}",
                               (u32) r->weekday_minutes, (u32) r->weekend_minutes);
    Str8 cargo = app_json_string(arena, r->cargo);
    Str8 routine = app_json_string(arena, r->routine);
    Str8 head = str8_fmt(arena, "\"cargo\":%.*s", (int) cargo.len, (const char *) cargo.data);
    if (r->kind == APP_CONFIG_PRE) {
        Str8 exam = r->exam_month >= 0 ? str8_fmt(arena, "\"%04d-%02d\"", r->exam_month / 12,
                                                  r->exam_month % 12 + 1)
                                       : S8("null");
        head = str8_fmt(arena, "\"objetivo\":%.*s,\"previsao_prova\":%.*s", (int) cargo.len,
                        (const char *) cargo.data, (int) exam.len, (const char *) exam.data);
    }
    return str8_fmt(arena,
                    "{%.*s,\"inicio\":\"%.*s\",\"dias\":[%.*s],\"tempo\":%.*s,"
                    "\"rotina\":%.*s}",
                    (int) head.len, (const char *) head.data, (int) start.len,
                    (const char *) start.data, (int) list.len, (const char *) list.data,
                    (int) time.len, (const char *) time.data, (int) routine.len,
                    (const char *) routine.data);
}

// O pedido do popup vira um pedido de verdade: o PDF (quando há) copiado para a pasta de dados com
// o SHA-256 e a linha "recebido" no banco (import_request), que o agente vê. Recusado (o arquivo,
// o mesmo PDF já na fila), o popup continua aberto com o que foi preenchido; com o banco ocupado,
// o pedido vai para a fila de gravações.
static void config_popup_fail_pdf(App *app, Str8 error); // configuracoes_popup.c

static void config_submit(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    App_ConfigPopup *p = &c->popup;
    if (!p->modal.open || app->db == nullptr) {
        return;
    }
    if (!app->local_valid) {
        app_notice(app, S8("A data do sistema é inválida: o pedido não foi enviado."));
        return;
    }
    Arena *frame = app->frame_arena;
    const App_ConfigRequest *values = &c->submit_values;
    Str8 params = config_request_params(frame, values);
    Str8 now = app_datetime_format_iso(frame, app->local);
    Db_RequestKind kind =
        values->kind == APP_CONFIG_PRE ? DB_REQUEST_PRE_EDITAL : DB_REQUEST_ANALISE_EDITAL;
    Str8 error = {0};
    // O PDF guardado primeiro: com o banco ocupado, a fila leva a cópia, não o arquivo de origem,
    // que o dono pode mover ou trocar antes de ela gravar.
    Import_Pdf pdf = {0};
    if (values->pdf_path.len > 0 &&
        !import_request_pdf(app->db, frame, values->pdf_path, &pdf, &error)) {
        config_popup_fail_pdf(app, error); // o motivo junto do PDF, com o popup preenchido
        return;
    }
    Db_RequestNew request = {.kind = kind,
                             .file = pdf.file,
                             .sha256 = pdf.sha256,
                             .original_name = pdf.original_name,
                             .params = params};
    i64 id = 0;
    if (!db_request_create(app->db, frame, &request, now, &id, &error)) {
        if (db_last_failure(app->db) != DB_FAILURE_BUSY) {
            config_popup_fail_pdf(app, error); // o mesmo PDF já na fila, o arquivo recusado
            return;
        }
        App_Write write = {.kind = APP_WRITE_REQUEST_STORED,
                           .domain = DB_DOMAIN_PEDIDO,
                           .text = {pdf.file, pdf.sha256, pdf.original_name, params, now},
                           .number = kind};
        app_writes_push(app, &write);
        p->queued = true; // os campos ficam até a fila gravar ou recusar (config_refused)
        app_modal_close(app, &p->modal);
        app_notice_icon(app, S8("Guardando o pedido: o banco está em uso por outro programa."),
                        APP_ICON_HOURGLASS);
        return;
    }
    app_wrote(app, DB_DOMAIN_PEDIDO, -1); // a fila relê
    app_modal_close(app, &p->modal);
    // O passo seguinte já pronto: o pedido de análise no assistente, que o dono só envia (o
    // tutorial propõe o dele no fim, com o edital de verdade).
    if (!app->tour.active) {
        app_assistant_propose_analysis(app, id);
    }
    app_notice_icon(app, S8("Pedido guardado. Envie a análise ao agente pelo assistente."),
                    APP_ICON_CIRCLE_CHECK);
}

// O dono desiste do pedido `id` (o popup de confirmação confirmou).
static void config_cancel(App *app, i64 id)
{
    if (!app->local_valid) {
        app_notice(app, S8("A data do sistema é inválida: o pedido não foi cancelado."));
        return;
    }
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_REQUEST_CANCEL,
                       .domain = DB_DOMAIN_PEDIDO,
                       .text = {app_datetime_format_iso(app->frame_arena, app->local)},
                       .number = id};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        app_notice(app, error);
    } else if (result == APP_WRITE_OK) {
        app_wrote(app, DB_DOMAIN_PEDIDO, -1);
        app_notice_icon(app, S8("Você desistiu do pedido: ele saiu da fila do agente."),
                        APP_ICON_CIRCLE_CHECK);
    }
}

// Antes do quadro, em qualquer tela: o que os cliques de Configurações pediram no anterior.
static void configuracoes_tick(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    if (c->switch_to.len > 0) {
        Str8 cargo = str8_copy(app->frame_arena, c->switch_to);
        c->switch_to = (Str8) {0};
        config_switch(app, cargo);
    }
    if (c->submit) {
        c->submit = false;
        config_submit(app);
    }
    if (c->cancel != 0) {
        i64 id = c->cancel;
        c->cancel = 0;
        config_cancel(app, id);
    }
    if (c->pending_arena != nullptr) {
        arena_clear(c->pending_arena);
    }
}

// Guarda para o próximo quadro (pending_arena): trocar o edital em estudo para `cargo`.
static void config_request_switch(App *app, Str8 cargo)
{
    App_Configuracoes *c = &app->configuracoes;
    if (c->pending_arena == nullptr) {
        c->pending_arena = arena_create(0);
    }
    c->switch_to = str8_copy(c->pending_arena, cargo);
    app_request_frame(app);
}

// ---- Textos -------------------------------------------------------------------------------------

// "31/01/2027" de "2027-01-31"; vazio se não é uma data.
static Str8 config_date_br(Arena *arena, Str8 iso)
{
    App_DateTime d = {0};
    if (iso.len < 10 || !app_date_parse_iso(str8_prefix(iso, 10), &d)) {
        return (Str8) {0};
    }
    return str8_fmt(arena, "%02d/%02d/%04d", d.day, d.month, d.year);
}

// "R$ 6.523,47" de centavos.
static Str8 config_money(Arena *arena, i64 cents)
{
    char digits[32];
    i32 n = snprintf(digits, sizeof(digits), "%lld", (long long) (cents / 100));
    char grouped[48];
    i32 at = 0;
    for (i32 i = 0; i < n; i++) {
        if (i > 0 && (n - i) % 3 == 0) {
            grouped[at++] = '.';
        }
        grouped[at++] = digits[i];
    }
    return str8_fmt(arena, "R$ %.*s,%02lld", at, grouped, (long long) (cents % 100));
}

// ---- Aparência ----------------------------------------------------------------------------------

// Um ajuste da aparência: o ícone, o rótulo e a descrição em (x, 0) de uma faixa de `height` dp,
// até `limit`.
static void config_setting_text(App *app, App_IconId icon, Str8 label, Str8 description, f32 x,
                                f32 height, f32 limit)
{
    const App_Theme *theme = app->theme;
    f32 mid = height * 0.5f;
    app_icon(app, app->icons[icon], 15.0f, theme->text_muted, x + 9.0f, mid - 7.0f);
    app_text_box(app, label, &app->text.row_title, x + 28.0f, mid - 3.0f, limit - x - 28.0f,
                 UI_ALIGN_START);
    app_text_box(app, description, &app->text.row_meta, x + 28.0f, mid + 15.0f, limit - x - 28.0f,
                 UI_ALIGN_START);
}

static f32 config_setting_text_width(App *app, Str8 label, Str8 description)
{
    return 28.0f + MAX(app_measure(&app->text.row_title, label),
                       app_measure(&app->text.row_meta, description));
}

// O controle `k` da aparência (0 o tema, 1 a escala, 2 reduzir movimento) com o canto em (x, y)
// de uma faixa de `height` dp.
static void config_setting_control(App *app, u32 k, f32 x, f32 y, f32 height,
                                   const Str8 *theme_labels, u32 theme_selected,
                                   const Str8 *zoom_labels, u32 zoom_selected)
{
    UI_State *ui = app->ui;
    if (k == 0) {
        i32 clicked =
            app_segmented(app, ui_id(ui, S8("tema")), S8("Tema"), x, y + (height - 34.0f) * 0.5f,
                          theme_labels, ARRAY_COUNT(CONFIGURACOES_THEMES), theme_selected);
        if (clicked >= 0) {
            app->next.theme = CONFIGURACOES_THEMES[clicked];
        }
    } else if (k == 1) {
        i32 clicked = app_segmented(app, ui_id(ui, S8("escala")), S8("Escala da interface"), x,
                                    y + (height - 34.0f) * 0.5f, zoom_labels,
                                    ARRAY_COUNT(CONFIGURACOES_ZOOMS), zoom_selected);
        if (clicked >= 0) {
            app->next.zoom = CONFIGURACOES_ZOOMS[clicked];
        }
    } else if (app_switch(app, ui_id(ui, S8("reduzir-movimento")), S8("Reduzir movimento"), x,
                          y + (height - 20.0f) * 0.5f, app->state.reduce_motion)) {
        app->next.reduce_motion = !app->state.reduce_motion;
    }
}

// O tema, a escala e reduzir movimento: lado a lado, separados por divisórias, quando cabem; um
// embaixo do outro quando não, e, num ajuste em que o texto e o controle não cabem juntos, o
// controle embaixo do texto.
static void configuracoes_appearance(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Str8 theme_labels[] = {S8("Sistema"), S8("Claro"), S8("Escuro")};
    static_assert(ARRAY_COUNT(theme_labels) == ARRAY_COUNT(CONFIGURACOES_THEMES));
    u32 theme_selected = ARRAY_COUNT(CONFIGURACOES_THEMES);
    for (u32 i = 0; i < ARRAY_COUNT(CONFIGURACOES_THEMES); i++) {
        if (CONFIGURACOES_THEMES[i] == app->state.theme) {
            theme_selected = i;
        }
    }
    // Escala fora das opções (80%, 175% e 200%, pelo teclado) não marca nenhuma: a descrição diz
    // qual está em uso.
    Str8 zoom_labels[ARRAY_COUNT(CONFIGURACOES_ZOOMS)];
    u32 zoom_selected = ARRAY_COUNT(CONFIGURACOES_ZOOMS);
    for (u32 i = 0; i < ARRAY_COUNT(CONFIGURACOES_ZOOMS); i++) {
        f32 zoom = CONFIGURACOES_ZOOMS[i];
        zoom_labels[i] = str8_fmt(app->frame_arena, "%d%%", f32_round_to_i32(zoom * 100.0f));
        if (fabsf(zoom - app->state.zoom) < 0.001f) {
            zoom_selected = i;
        }
    }
    f32 segment = 0.0f;
    f32 controls[3] = {
        app_segmented_width(app, theme_labels, ARRAY_COUNT(theme_labels), &segment),
        app_segmented_width(app, zoom_labels, ARRAY_COUNT(zoom_labels), &segment),
        36.0f,
    };
    const App_IconId icons[3] = {APP_ICON_CIRCLE_HALF, APP_ICON_EXPAND, APP_ICON_CIRCLE_PAUSE};
    const Str8 labels[3] = {S8("Tema"), S8("Escala da interface"), S8("Reduzir movimento")};
    Str8 descriptions[3] = {S8("Claro, escuro ou o mesmo do sistema"),
                            S8("Tamanho do texto e dos controles"),
                            S8("Desliga as animações e a rolagem suave")};
    if (zoom_selected == ARRAY_COUNT(CONFIGURACOES_ZOOMS)) {
        descriptions[1] =
            str8_fmt(app->frame_arena, "Tamanho do texto e dos controles · agora %d%%",
                     f32_round_to_i32(app->state.zoom * 100.0f));
    }
    f32 inner = app_panel_inner(width);
    f32 natural = 0.0f;
    f32 needs[3];
    for (u32 i = 0; i < 3; i++) {
        needs[i] = config_setting_text_width(app, labels[i], descriptions[i]) + 20.0f + controls[i];
        natural += needs[i];
    }
    bool beside = natural + 2.0f * 49.0f <= inner;
    UI_Style panel = app_panel(app, width);
    UI_NODE(ui, 0, 0, &panel)
    {
        app_anchor_fill(app, APP_ANCHOR_CONFIG_APPEARANCE, APP_PANEL_PAD_X);
        Str8 subtitle = S8("Valem na hora e ficam guardados");
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .height = ui_fixed(app_panel_head_height(app, subtitle, inner))})
        {
            app_panel_head_wrapped(app, APP_ICON_DISPLAY, theme->text_muted, S8("Aparência"),
                                   (Str8) {0}, subtitle, inner);
        }
        app_space_y(app, 16.0f);
        constexpr f32 ROW = 60.0f;
        if (beside) {
            // O que sobra vai para os três por igual; as divisórias ficam no meio dos vãos de 48.
            f32 extra = (inner - natural - 2.0f * 49.0f) / 3.0f;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(ROW)})
            {
                f32 x = 0.0f;
                for (u32 k = 0; k < 3; k++) {
                    f32 w = needs[k] + extra;
                    if (k > 0) {
                        app_rect(app, x - 25.0f, 8.0f, 1.0f, ROW - 16.0f, theme->divider, 0.0f);
                    }
                    f32 right = x + w;
                    config_setting_text(app, icons[k], labels[k], descriptions[k], x, ROW,
                                        right - controls[k] - 20.0f);
                    config_setting_control(app, k, right - controls[k], 0.0f, ROW, theme_labels,
                                           theme_selected, zoom_labels, zoom_selected);
                    x += w + 49.0f;
                }
            }
        } else {
            for (u32 k = 0; k < 3; k++) {
                if (k > 0) {
                    app_divider(app);
                }
                bool under = needs[k] > inner; // o controle desce para baixo do texto
                f32 h = under ? ROW + 34.0f + 12.0f : ROW;
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(h)})
                {
                    config_setting_text(app, icons[k], labels[k], descriptions[k], 0.0f, ROW,
                                        under ? inner : inner - controls[k] - 20.0f);
                    config_setting_control(app, k, under ? 28.0f : inner - controls[k],
                                           under ? ROW - 6.0f : 0.0f, under ? 34.0f : ROW,
                                           theme_labels, theme_selected, zoom_labels,
                                           zoom_selected);
                }
            }
        }
    }
}

// O pé da tela, fora dos painéis (um ajuste só não pede um painel): as atualizações, um interruptor
// só, que procura e instala as versões novas sozinho (docs/versoes.md), alinhado ao conteúdo dos
// painéis. Ligado de novo, consulta na hora.
static void configuracoes_updates(App *app, f32 width)
{
    constexpr f32 ROW = 60.0f;
    constexpr f32 SWITCH = 36.0f;
    f32 right = width - APP_PANEL_PAD_X;
    Str8 label = S8("Procurar atualizações");
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(ROW)})
    {
        config_setting_text(app, APP_ICON_ARROWS_ROTATE, label,
                            S8("Consulta o GitHub ao abrir o app e instala as versões novas "
                               "sozinho"),
                            APP_PANEL_PAD_X, ROW, right - SWITCH - 20.0f);
        bool on = !app->state.skip_updates;
        if (app_switch(app, ui_id(app->ui, S8("procurar-atualizacoes")), label, right - SWITCH,
                       (ROW - 20.0f) * 0.5f, on)) {
            app->next.skip_updates = on;
            app->update.next_us = app->time_us;
        }
    }
    Str8 protected_text = app_update_protected_text(app->frame_arena, &app->update);
    if (!app->state.skip_updates && protected_text.len > 0) {
        // A pasta protegida: o aviso na cor de atenção, embaixo do ajuste e alinhado ao texto dele,
        // com a pasta sugerida.
        UI_TextStyle style = app->text.row_meta;
        style.color = app->theme->warn;
        f32 x = APP_PANEL_PAD_X + 28.0f;
        f32 w = right - x;
        App_Lines lines = app_wrap(&style, protected_text, w);
        f32 line = app_text_line_height(&style);
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width),
                             .height = ui_fixed(line * (f32) lines.count + 14.0f)})
        {
            for (u32 k = 0; k < lines.count; k++) {
                app_text_box(app, lines.line[k], &style, x,
                             app_text_baseline(&style) + line * (f32) k, w, UI_ALIGN_START);
            }
        }
    }
}

static void app_tour_panel(App *app, f32 width);

#include "configuracoes_editais.c"
#include "configuracoes_escolha.c"
#include "configuracoes_popup.c"
#include "configuracoes_agente.c"

// A fila gravou o pedido que o popup adiou: os campos já podem ser esquecidos.
static void config_written(App *app, const App_Write *w)
{
    if (w->kind == APP_WRITE_REQUEST_STORED) {
        app->configuracoes.popup.queued = false;
        app_notice_icon(app, S8("Pedido enviado. Aguardando a análise do agente."),
                        APP_ICON_CIRCLE_CHECK);
    }
}

// A fila recusou de vez o pedido que o popup adiou (outro processo pôs o mesmo PDF na fila, por
// exemplo): o popup volta com o que o dono preencheu e o motivo junto do PDF quando ele abrir
// Configurações (config_recover_open), em vez de o pedido sumir num aviso passageiro.
static void config_refused(App *app, const App_Write *w, Str8 error)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    if (w->kind != APP_WRITE_REQUEST_STORED || !p->queued) {
        return;
    }
    p->queued = false;
    p->recover = true;
    p->errors[CONFIG_FIELD_PDF] = str8_copy(p->arena, app_user_message(app->frame_arena, error));
    app_notice(app, S8("O pedido não pôde ser gravado: o que você preencheu volta ao formulário "
                       "em Configurações."));
    app_request_frame(app);
}

// O formulário recusado pela fila volta aberto, como estava (o popup não foi aberto de novo desde
// o envio: os campos e o PDF são os de antes).
static void config_recover_open(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    App_ConfigPopup *p = &c->popup;
    if (!p->recover || p->modal.open || c->chooser.open) {
        return;
    }
    p->recover = false;
    app_modal_open(app, &p->modal, 0,
                   CONFIG_POPUP_HEAD + 860.0f + CONFIG_POPUP_FOOT + 2.0f * APP_MODAL_PAD);
    p->modal.width = CONFIG_POPUP_WIDTH;
    p->focus_field = CONFIG_FIELD_PDF + 1u; // onde está o motivo
}

static void screen_configuracoes(App *app)
{
    // O cabeçalho das telas com ladrilho (o do Cronograma e o da Evolução) e o primeiro painel logo
    // abaixo, como a faixa da semana no Cronograma.
    config_recover_open(app);
    app_page_tile_header(app, app->icons[APP_ICON_GEAR],
                         APP_SCREENS[APP_SCREEN_CONFIGURACOES].title,
                         S8("Ajuste a interface, gerencie seus editais e acompanhe seus pedidos"));
    f32 width = app->layout.column;
    app_space_y(app, app->layout.compact ? 18.0f : 24.0f);
    configuracoes_appearance(app, width);
    app_space_y(app, CONFIG_GAP);
    configuracoes_editais(app, width);
    app_space_y(app, CONFIG_GAP);
    configuracoes_agent(app, width);
    app_space_y(app, CONFIG_GAP);
    app_tour_panel(app, width); // os tutoriais (app_tutorial_desenho.c)
    app_space_y(app, 12.0f);
    configuracoes_updates(app, width);
    app_space_y(app, APP_SPACE_7);
    configuracoes_chooser(app);
    configuracoes_popup(app);
}
