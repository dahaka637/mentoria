// configuracoes_popup.c — o popup de cada tipo de planejamento (docs/design-visual.md,
// "Configurações › Adicionar edital"), aberto pela escolha de configuracoes_escolha.c:
// - pós-edital, "Configurar análise do edital": o PDF do edital (obrigatório) e o cargo;
// - pré-edital, "Configurar plano pré-edital": o edital anterior (opcional), o objetivo da
//   preparação e a previsão da prova (mês e ano, opcional);
// e, nos dois, o que o agente precisa para montar um plano sob medida: o início dos estudos, os
// dias da semana em que o dono estuda, o tempo de estudo (a estimativa pela rotina; ou o
// tempo por dia de semana e de fim de semana) e a rotina. O PDF é escolhido dentro do popup (a área
// tracejada). "Enviar para a fila" valida e, no quadro seguinte, cria o pedido de verdade
// (config_submit). Fechar com algo preenchido pede confirmação no lugar do rodapé, como o popup de
// Materiais.

#define CONFIG_POPUP_WIDTH 760.0f
#define CONFIG_POPUP_HEAD  78.0f // o cabeçalho e o espaço até o corpo
#define CONFIG_POPUP_FOOT  64.0f // os botões
#define CONFIG_ROUTINE_H   84.0f
#define CONFIG_FIELD_X     36.0f // o campo, depois do ícone do bloco
#define CONFIG_CHIP_H      40.0f // os dias e a faixa da estimativa
#define CONFIG_TIME_BOX_H  176.0f
#define CONFIG_PDF_H       80.0f // a área do PDF
#define CONFIG_DATE_W      200.0f

typedef enum : u8 {
    CONFIG_FIELD_PDF,
    CONFIG_FIELD_CARGO,
    CONFIG_FIELD_START,
    CONFIG_FIELD_EXAM,
    CONFIG_FIELD_DAYS,
    CONFIG_FIELD_ROUTINE,
} Config_Field;

static_assert(CONFIG_FIELD_ROUTINE + 1u == APP_CONFIG_FIELD_COUNT);

// "24/11/2026" do dia `day`.
static Str8 config_day_text(Arena *arena, i64 day)
{
    App_DateTime d = app_date_from_days(day);
    return str8_fmt(arena, "%02d/%02d/%04d", d.day, d.month, d.year);
}

// Os números de "a/b/c" (ou "a/b"): `count` partes de algarismos, a última com 4; false se não é
// isso.
static bool config_parse_parts(Str8 text, i32 *parts, u32 count)
{
    text = str8_trim(text);
    u32 part = 0;
    u32 digits = 0;
    for (u32 k = 0; k < count; k++) {
        parts[k] = 0;
    }
    for (u64 i = 0; i < text.len; i++) {
        u8 ch = text.data[i];
        if (ch == '/') {
            if (digits == 0 || part + 1u == count) {
                return false;
            }
            part++;
            digits = 0;
        } else if (ch >= '0' && ch <= '9' && digits < 4) {
            parts[part] = parts[part] * 10 + (ch - '0');
            digits++;
        } else {
            return false;
        }
    }
    return part + 1u == count && digits == 4;
}

// Lê "dd/mm/aaaa" (o dia e o mês com um ou dois algarismos); false se não é uma data.
static bool config_parse_day(Str8 text, i64 *day)
{
    i32 parts[3];
    // O ano pela regra da previsão (de 1900 em diante): "00/00/0000" não é um começo de estudos.
    if (!config_parse_parts(text, parts, 3) || parts[1] < 1 || parts[1] > 12 || parts[0] < 1 ||
        parts[2] < 1900) {
        return false;
    }
    App_DateTime date = {.year = parts[2], .month = parts[1], .day = parts[0]};
    *day = app_date_days(date);
    App_DateTime back = app_date_from_days(*day);
    return back.day == date.day && back.month == date.month && back.year == date.year;
}

// Lê "mm/aaaa" como ano × 12 + mês − 1; false se não é um mês.
static bool config_parse_month(Str8 text, i32 *month)
{
    i32 parts[2];
    if (!config_parse_parts(text, parts, 2) || parts[0] < 1 || parts[0] > 12 || parts[1] < 1900) {
        return false;
    }
    *month = parts[1] * 12 + parts[0] - 1;
    return true;
}

// A máscara das datas (UI_TextFieldStyle.filter): só algarismos, com as barras postas sozinhas
// entre os grupos de tamanhos `sizes`, para a edição ser fluida em qualquer ponto:
// - digitar no fim põe as barras ("24112026" → "24/11/2026"; "032027" → "03/2027");
// - a barra digitada fecha o grupo e completa com zero o de um algarismo ("1/" → "01/"); só a que
//   acabou de ser digitada: apagar um algarismo no meio deixa o grupo curto, sem zero, à espera do
//   novo ("02/1|/2026");
// - digitar num grupo cheio sobrescreve o algarismo seguinte ("02/1|2/2026" + 5 → "02/15/2026"),
//   e no fim de um grupo cheio, o primeiro do grupo seguinte (o campo aceita um caractere além da
//   data inteira para isso: CONFIG_DATE_SLACK);
// - a barra no fim fica quando é a última coisa do texto ("24/").
// O cursor fica depois do mesmo algarismo de antes (no fim, se estava no fim).
#define CONFIG_MASK_SEGS   4u
#define CONFIG_DATE_SLACK  1u
#define CONFIG_MASK_DIGITS 12u
static void config_date_mask(UI_TextEdit *edit, const u32 *sizes, u32 count)
{
    ASSERT(count >= 1u && count <= CONFIG_MASK_SEGS);
    // Os grupos como as barras do texto os separam, e onde o cursor está neles.
    u8 seg[CONFIG_MASK_SEGS][CONFIG_MASK_DIGITS] = {};
    u32 len[CONFIG_MASK_SEGS] = {};
    u32 segs = 1;
    u32 cur_seg = 0;
    u32 cur_off = 0;
    i32 typed = -1; // o grupo que a barra digitada agora (logo antes do cursor) fechou
    bool at_end = edit->cursor == edit->len;
    for (u32 i = 0; i <= edit->len; i++) {
        if (i == edit->cursor) {
            cur_seg = segs - 1u;
            cur_off = len[segs - 1u];
        }
        if (i == edit->len) {
            break;
        }
        u8 c = edit->data[i];
        u32 g = segs - 1u;
        if (c >= '0' && c <= '9' && len[g] < CONFIG_MASK_DIGITS) {
            seg[g][len[g]++] = c;
        } else if (c == '/' && len[g] > 0 && segs < CONFIG_MASK_SEGS) {
            typed = i + 1u == edit->cursor ? (i32) g : typed;
            segs++;
        }
    }
    // Barras demais: o que vem depois da última que cabe é do último grupo.
    while (segs > count) {
        u32 from = segs - 1u;
        u32 to = from - 1u;
        if (cur_seg == from) {
            cur_seg = to;
            cur_off += len[to];
        }
        for (u32 k = 0; k < len[from] && len[to] < CONFIG_MASK_DIGITS; k++) {
            seg[to][len[to]++] = seg[from][k];
        }
        segs--;
    }
    // Os grupos fechados por uma barra: o que passa do tamanho é sobrescrita.
    for (u32 i = 0; i + 1u < segs; i++) {
        while (len[i] > sizes[i]) {
            if (cur_seg == i && cur_off < len[i]) {
                // O algarismo depois do cursor dá lugar ao digitado.
                memmove(&seg[i][cur_off], &seg[i][cur_off + 1u], len[i] - cur_off - 1u);
                len[i]--;
            } else {
                // No fim do grupo: o último passa ao seguinte, no lugar do primeiro dele.
                u8 d = seg[i][--len[i]];
                bool moves = cur_seg == i && cur_off > len[i];
                if (len[i + 1u] > 0) {
                    seg[i + 1u][0] = d;
                } else {
                    seg[i + 1u][len[i + 1u]++] = d;
                }
                if (moves) {
                    cur_seg = i + 1u;
                    cur_off = 1;
                }
            }
        }
        if (len[i] == 1u && sizes[i] == 2u && typed == (i32) i) {
            seg[i][1] = seg[i][0];
            seg[i][0] = '0';
            len[i] = 2u;
            cur_off += cur_seg == i ? 1u : 0u;
        }
    }
    // O texto: os grupos fechados como estão e o último aberto, com as barras postas sozinhas (o
    // que passa da data inteira sai).
    u8 out[CONFIG_MASK_SEGS * (CONFIG_MASK_DIGITS + 1u)];
    u32 n = 0;
    u32 cursor = 0;
    for (u32 i = 0; i + 1u < segs; i++) {
        if (i > 0) {
            out[n++] = '/';
        }
        for (u32 k = 0; k < len[i]; k++) {
            cursor = cur_seg == i && cur_off == k ? n : cursor;
            out[n++] = seg[i][k];
        }
        cursor = cur_seg == i && cur_off >= len[i] ? n : cursor;
    }
    u32 last = segs - 1u;
    u32 g = last;
    u32 filled = 0;
    for (u32 k = 0; k < len[last]; k++) {
        cursor = cur_seg == last && cur_off == k ? n : cursor; // antes da barra posta sozinha
        if (filled == sizes[g]) {
            if (g + 1u >= count) {
                break;
            }
            g++;
            filled = 0;
            out[n++] = '/';
        } else if (k == 0 && last > 0) {
            out[n++] = '/';
            cursor = cur_seg == last && cur_off == 0 ? n : cursor; // depois da barra digitada
        }
        out[n++] = seg[last][k];
        filled++;
    }
    cursor = cur_seg == last && cur_off >= len[last] ? n : cursor;
    if (len[last] == 0 && last > 0) {
        out[n++] = '/'; // a barra que fecha o último grupo, à espera do seguinte
        cursor = cur_seg == last ? n : cursor;
    }
    ui_text_edit_set(edit, str8(out, n));
    edit->cursor = edit->anchor = at_end ? n : cursor;
}

static void config_mask_day(UI_TextEdit *edit)
{
    static const u32 sizes[3] = {2, 2, 4};
    config_date_mask(edit, sizes, 3);
}

static void config_mask_month(UI_TextEdit *edit)
{
    static const u32 sizes[2] = {2, 4};
    config_date_mask(edit, sizes, 2);
}

// O nome do arquivo de um caminho (depois da última barra, das duas direções).
static Str8 config_file_name(Str8 path)
{
    u64 start = 0;
    for (u64 i = 0; i < path.len; i++) {
        if (path.data[i] == '/' || path.data[i] == '\\') {
            start = i + 1u;
        }
    }
    return str8_skip(path, start);
}

// O envio recusado pelo arquivo ou pelo banco (o PDF ilegível, o mesmo PDF já na fila): o motivo
// fica junto do PDF, com o popup preenchido e o foco no botão de trocar (ia só para o aviso
// passageiro, e o nome escolhido parecia validado).
static void config_popup_fail_pdf(App *app, Str8 error)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    if (!p->modal.open) {
        app_notice(app, error);
        return;
    }
    p->errors[CONFIG_FIELD_PDF] = str8_copy(p->arena, app_user_message(app->frame_arena, error));
    p->focus_field = CONFIG_FIELD_PDF + 1u;
    p->focus_reveal = true;
    app_request_frame(app);
}

// O PDF escolhido no seletor (ou nenhum, com `path` vazio).
static void config_popup_set_pdf(App *app, Str8 path)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    p->pdf_path = path.len > 0 ? str8_copy(p->arena, path) : (Str8) {0};
    p->pdf_name = config_file_name(p->pdf_path);
    if (path.len > 0) {
        p->errors[CONFIG_FIELD_PDF] = (Str8) {0};
    }
}

static void config_popup_open(App *app, App_ConfigKind kind, UI_Id opener)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    if (p->arena == nullptr) {
        p->arena = arena_create(0);
        ui_text_edit_init(&p->cargo, app->arena, APP_CONFIG_CARGO_MAX, false);
        // Um caractere além da data inteira: o algarismo digitado num campo cheio chega à máscara,
        // que sobrescreve o seguinte (config_date_mask).
        ui_text_edit_init(&p->start, app->arena, 10 + CONFIG_DATE_SLACK, false);
        ui_text_edit_init(&p->exam, app->arena, 7 + CONFIG_DATE_SLACK, false);
        ui_text_edit_init(&p->routine, app->arena, APP_CONFIG_ROUTINE_MAX, true);
        app_combo_init(&p->weekday_time, app->arena);
        app_combo_init(&p->weekend_time, app->arena);
    }
    arena_clear(p->arena);
    p->kind = kind;
    p->file_request = 0;
    config_popup_set_pdf(app, (Str8) {0});
    p->start_default = config_day_text(p->arena, app->today);
    p->confirm = false;
    p->focus_keep = false;
    p->queued = false; // um pedido na fila de antes fica com o aviso, sem voltar a este formulário
    p->recover = false;
    ui_text_edit_set(&p->cargo, (Str8) {0});
    ui_text_edit_set(&p->start, p->start_default);
    ui_text_edit_set(&p->exam, (Str8) {0});
    ui_text_edit_set(&p->routine, (Str8) {0});
    p->days = APP_CONFIG_DAYS_DEFAULT;
    p->time_auto = true;
    app_combo_close(&p->weekday_time);
    app_combo_close(&p->weekend_time);
    p->weekday_time.selected = CONFIG_WEEKDAY_TIME;
    p->weekend_time.selected = CONFIG_WEEKEND_TIME;
    for (u32 f = 0; f < APP_CONFIG_FIELD_COUNT; f++) {
        p->errors[f] = (Str8) {0};
    }
    p->focus_field = CONFIG_FIELD_CARGO + 1u;
    app_modal_open(app, &p->modal, opener,
                   CONFIG_POPUP_HEAD + 860.0f + CONFIG_POPUP_FOOT + 2.0f * APP_MODAL_PAD);
    p->modal.width = CONFIG_POPUP_WIDTH; // app_modal_open refaz o estado
}

// O dono mudou algo desde a abertura (fechar pede confirmação).
static bool config_popup_dirty(const App_ConfigPopup *p)
{
    return p->pdf_path.len > 0 || str8_trim(ui_text_edit_text(&p->cargo)).len > 0 ||
           str8_trim(ui_text_edit_text(&p->exam)).len > 0 ||
           str8_trim(ui_text_edit_text(&p->routine)).len > 0 ||
           !str8_equal(ui_text_edit_text(&p->start), p->start_default) ||
           p->days != APP_CONFIG_DAYS_DEFAULT || !p->time_auto ||
           p->weekday_time.selected != CONFIG_WEEKDAY_TIME ||
           p->weekend_time.selected != CONFIG_WEEKEND_TIME;
}

// Fecha o formulário sem a confirmação (quem chama sabe que nada do dono se perde: o tutorial).
static void config_popup_dismiss(App *app)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    p->confirm = false;
    app_modal_close(app, &p->modal);
}

// Fechar pedido (Esc, clique fora, ×, Cancelar): com algo preenchido, a confirmação no rodapé (e
// de novo, na confirmação, volta a preencher); sem nada, fecha.
static void config_popup_request_close(App *app)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    app_request_frame(app);
    if (p->confirm) {
        p->confirm = false;
    } else if (config_popup_dirty(p)) {
        p->confirm = true;
        p->focus_keep = true;
    } else {
        app_modal_close(app, &p->modal);
    }
}

// Confere os campos; com tudo certo, o pedido vai para o quadro seguinte (config_submit, que
// fecha o popup quando ele fica gravado). Devolve o primeiro campo inválido
// (APP_CONFIG_FIELD_COUNT = nenhum).
static u32 config_popup_send(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    App_ConfigPopup *p = &c->popup;
    bool pre = p->kind == APP_CONFIG_PRE;
    Str8 cargo = str8_trim(ui_text_edit_text(&p->cargo));
    Str8 routine = str8_trim(ui_text_edit_text(&p->routine));
    Str8 exam_text = str8_trim(ui_text_edit_text(&p->exam));
    i64 start = 0;
    i32 exam = -1;
    bool start_ok = config_parse_day(ui_text_edit_text(&p->start), &start);
    p->errors[CONFIG_FIELD_PDF] =
        !pre && p->pdf_path.len == 0 ? S8("Escolha o PDF do edital.") : (Str8) {0};
    p->errors[CONFIG_FIELD_CARGO] =
        cargo.len > 0 ? (Str8) {0}
        : pre         ? S8("Diga o objetivo da preparação (o concurso, a carreira ou a prova).")
                      : S8("Diga o cargo que você vai estudar neste edital.");
    p->errors[CONFIG_FIELD_START] =
        !start_ok ? S8("Use dd/mm/aaaa (por exemplo, 24/11/2026).") : (Str8) {0};
    p->errors[CONFIG_FIELD_EXAM] = (Str8) {0};
    if (pre && exam_text.len > 0) {
        if (!config_parse_month(exam_text, &exam)) {
            p->errors[CONFIG_FIELD_EXAM] = S8("Use mm/aaaa (por exemplo, 03/2027).");
        } else if (start_ok) {
            App_DateTime first = app_date_from_days(start);
            if (exam < first.year * 12 + first.month - 1) {
                p->errors[CONFIG_FIELD_EXAM] = S8("A prova não pode vir antes do início.");
            }
        }
    }
    p->errors[CONFIG_FIELD_DAYS] =
        p->days == 0 ? S8("Marque ao menos um dia em que você consegue estudar.") : (Str8) {0};
    p->errors[CONFIG_FIELD_ROUTINE] =
        routine.len == 0 ? S8("Conte um pouco da sua rotina: o agente precisa dela para o plano.")
                         : (Str8) {0};
    for (u32 f = 0; f < APP_CONFIG_FIELD_COUNT; f++) {
        if (p->errors[f].len > 0) {
            return f;
        }
    }
    if (c->pending_arena == nullptr) {
        c->pending_arena = arena_create(0);
    }
    Arena *a = c->pending_arena;
    c->submit_values = (App_ConfigRequest) {
        .kind = p->kind,
        .pdf_path = str8_copy(a, p->pdf_path),
        .cargo = str8_copy(a, cargo),
        .start = start,
        .exam_month = exam,
        .days = p->days,
        .time_auto = p->time_auto,
        .weekday_minutes = config_duration((u32) MAX(p->weekday_time.selected, 0)),
        .weekend_minutes = config_duration((u32) MAX(p->weekend_time.selected, 0)),
        .routine = str8_copy(a, routine),
    };
    c->submit = true;
    app_request_frame(app);
    return APP_CONFIG_FIELD_COUNT;
}

// O campo `id` ganha o foco se é o pedido (a abertura, o primeiro inválido ao enviar).
static void config_popup_take_focus(App *app, u32 field, UI_Id id)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    if (p->focus_field == field + 1u && p->modal.open) {
        p->focus_field = 0;
        // O inválido ao enviar recebe o foco visível, que traz o campo e a frase dele para a área à
        // vista do corpo que rola; a abertura, o discreto.
        ui_focus_set(app->ui, id, p->focus_reveal);
        p->focus_reveal = false;
    }
}

// O ícone de um bloco de campo (na coluna da esquerda) e o rótulo acima do campo; com `hint`, a
// frase menor embaixo do rótulo.
static void config_field_head(App *app, App_Icon icon, Str8 label, Str8 hint)
{
    app_icon(app, icon, 16.0f, app->theme->text_muted, 12.0f, 10.0f);
    app_text_fit(app, label, &app->text.field_label, CONFIG_FIELD_X, 15.0f);
    if (hint.len > 0) {
        UI_TextStyle small =
            app_text_style(app->fonts.regular, APP_TYPE_CAPTION, app->theme->text_muted);
        app_text_fit(app, hint, &small, CONFIG_FIELD_X, 33.0f);
    }
}

// Um botão que liga e desliga, em (x, y): a caixa de marcar (os dias) ou o ícone `icon` antes do
// rótulo. Ligado, o véu neutro com a borda clara (escolher não é verde). Devolve true no clique.
static bool config_toggle(App *app, UI_Id id, Str8 label, App_Icon icon, bool on, f32 x, f32 y,
                          f32 w)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    UI_Motion motion = app_press_motion(signal);
    f32 veil = signal.pressed && signal.hovered ? APP_ALPHA_PRESSED
               : signal.hovered                 ? APP_ALPHA_HOVER
                                                : 0.0f;
    Color fill = on ? app_alpha(t->overlay, t->dark ? 0.07f : 0.06f) : app_alpha(t->overlay, veil);
    Color border = on ? app_alpha(t->text, signal.hovered ? 0.75f : 0.55f)
                      : (signal.hovered ? t->text_faint : t->border_strong);
    UI_Style box = app_place(x, y, w, CONFIG_CHIP_H);
    box.radius = ui_corners_all(10.0f);
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, fill, motion);
    box.border_color = ui_anim_color(ui, id, APP_PROP_BORDER, border, motion);
    box.border_width = 1.0f;
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_CHECKBOX, .states = on ? (u16) UI_SEM_CHECKED : 0});
        UI_TextStyle text = app_text_style(on ? app->fonts.semibold : app->fonts.medium, 14.0f,
                                           on ? t->text : t->text_muted);
        f32 mark = icon.codepoint != 0 ? 16.0f : APP_CHECK;
        f32 content = mark + 9.0f + app_measure(&text, label);
        f32 left = floorf((w - content) * 0.5f);
        f32 mid = CONFIG_CHIP_H * 0.5f;
        if (icon.codepoint != 0) {
            app_icon(app, icon, 15.0f, on ? t->text : t->text_muted, left + mark * 0.5f, mid);
        } else {
            // A caixa neutra: a app_checkbox é a do feito, em verde (os dias marcados ficavam
            // verdes dentro do botão que segue "escolher não é verde").
            f32 cy = mid - APP_CHECK * 0.5f;
            app_outline_rect(app, left, cy, APP_CHECK, APP_CHECK, on ? t->text : 0,
                             on ? t->text : (signal.hovered ? t->text_muted : t->check_border),
                             APP_CHECK_RADIUS);
            if (on) {
                app_icon(app, app->icons[APP_ICON_CHECK], 12.0f, t->bg, left + APP_CHECK * 0.5f,
                         mid);
            }
        }
        app_text_fit(app, label, &text, left + mark + 9.0f,
                     app_baseline_center(app, 0.0f, CONFIG_CHIP_H, &text));
    }
    return signal.clicked;
}

// Um seletor de tempo que não se escolhe (a estimativa ligada, ou nenhum dia daquela parte da
// semana): a frase do porquê no lugar do valor, sem cadeado (não é uma permissão que falta).
static void config_time_locked(App *app, Str8 text, f32 x, f32 y, f32 w)
{
    const App_Theme *t = app->theme;
    app_outline_rect(app, x, y, w, APP_FIELD_HEIGHT, app_alpha(t->overlay, t->dark ? 0.03f : 0.04f),
                     app_alpha(t->overlay, t->dark ? 0.08f : 0.10f), APP_FIELD_RADIUS);
    UI_TextStyle style = app_text_style(app->fonts.regular, APP_TYPE_BODY, t->text_muted);
    app_text_box(app, text, &style, x + APP_FIELD_PAD_X,
                 app_baseline_center(app, y, APP_FIELD_HEIGHT, &style), w - 2.0f * APP_FIELD_PAD_X,
                 UI_ALIGN_START);
}

// A caixa do tempo de estudo, em (x, y) com `w` de largura: a estimativa pela rotina (um
// interruptor, ligado de início), os dois seletores (dias de semana e fim de semana, com os dias
// marcados entre parênteses) e uma explicação só, embaixo (o AUTO se explicava três vezes, e o
// botão era o mesmo ligado ou desligado).
static void config_time_box(App *app, f32 x, f32 y, f32 w)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    Arena *frame = app->frame_arena;
    bool open = p->modal.open;
    app_outline_rect(app, x, y, w, CONFIG_TIME_BOX_H,
                     app_alpha(t->overlay, t->dark ? 0.025f : 0.03f),
                     app_alpha(t->overlay, t->dark ? 0.09f : 0.11f), 12.0f);
    constexpr f32 PAD = 16.0f;
    // A estimativa: o interruptor e o rótulo, que diz o estado sem depender do contraste.
    Str8 auto_label = S8("Estimar pela minha rotina");
    if (app_switch(app, ui_id(ui, S8("tempo-auto")), auto_label, x + PAD,
                   y + PAD + (CONFIG_CHIP_H - 20.0f) * 0.5f, p->time_auto) &&
        open) {
        p->time_auto = !p->time_auto;
        app_combo_close(&p->weekday_time);
        app_combo_close(&p->weekend_time);
    }
    UI_TextStyle strong = app_text_style(app->fonts.medium, APP_TYPE_BODY, t->text);
    app_text_box(app, auto_label, &strong, x + PAD + 48.0f,
                 app_baseline_center(app, y + PAD, CONFIG_CHIP_H, &strong), w - 2.0f * PAD - 48.0f,
                 UI_ALIGN_START);
    UI_TextStyle note = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);

    // As duas colunas: o rótulo com os dias e o seletor (ou o travado).
    App_ComboItem *items = PUSH_ARRAY(frame, App_ComboItem, CONFIG_DURATION_COUNT);
    for (u32 i = 0; i < CONFIG_DURATION_COUNT; i++) {
        items[i] = (App_ComboItem) {.label = config_duration_text(frame, config_duration(i)),
                                    .color = UINT32_MAX,
                                    .level = 1};
    }
    constexpr f32 GAP = 32.0f;
    f32 col_w = (w - 2.0f * PAD - GAP) * 0.5f;
    f32 label_y = y + PAD + CONFIG_CHIP_H + 18.0f;
    f32 field_y = label_y + 26.0f;
    app_rect(app, x + PAD + col_w + GAP * 0.5f, label_y, 1.0f, field_y + APP_FIELD_HEIGHT - label_y,
             t->divider, 0.0f);
    for (u32 col = 0; col < 2; col++) {
        bool week = col == 0;
        f32 cx = x + PAD + (col_w + GAP) * (f32) col;
        Str8 days =
            week ? config_days_text(frame, p->days, 0, 4) : config_days_text(frame, p->days, 5, 6);
        app_icon(app, app->icons[APP_ICON_CALENDAR_DAYS], 13.0f, t->text_muted, cx + 7.0f,
                 label_y + 9.0f);
        Str8 title = week ? S8("Durante a semana") : S8("No fim de semana");
        UI_TextStyle label = app_text_style(app->fonts.semibold, APP_TYPE_META, t->text);
        app_text_fit(app, title, &label, cx + 22.0f, label_y + 14.0f);
        UI_TextStyle muted = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
        f32 after = cx + 22.0f + app_measure(&label, title) + 6.0f;
        if (days.len > 0) {
            app_text_box(app, str8_fmt(frame, "(%.*s)", (int) days.len, days.data), &muted, after,
                         label_y + 14.0f, cx + col_w - after, UI_ALIGN_START);
        }
        if (p->time_auto || days.len == 0) {
            config_time_locked(
                app, days.len == 0 ? S8("Sem estudo nesses dias") : S8("Definido pela rotina"), cx,
                field_y, col_w);
            continue;
        }
        App_Combo *combo = week ? &p->weekday_time : &p->weekend_time;
        (void) app_combobox(app, ui_id(ui, week ? S8("tempo-semana") : S8("tempo-fim")), combo,
                            &(App_ComboStyle) {.items = items,
                                               .count = CONFIG_DURATION_COUNT,
                                               .width = col_w,
                                               .placeholder = S8("Escolha o tempo"),
                                               .label = week ? S8("Tempo durante a semana")
                                                             : S8("Tempo no fim de semana"),
                                               .empty_prefix = S8("Nenhum tempo com “"),
                                               .empty_suffix = S8("”."),
                                               .flags = UI_NODE_ABSOLUTE,
                                               .x = cx,
                                               .y = field_y});
    }
    // A explicação, uma só: o que a estimativa faz, ou como o agente usa o tempo escolhido.
    f32 note_y = field_y + APP_FIELD_HEIGHT + 22.0f;
    app_text_box(app,
                 p->time_auto ? S8("O agente define a duração dos dias marcados pela rotina que "
                                   "você contar abaixo.")
                              : S8("O tempo líquido por dia, em média: o agente distribui os "
                                   "conteúdos dentro dele."),
                 &note, x + PAD, note_y, w - 2.0f * PAD, UI_ALIGN_START);
}

// ---- A área do PDF ------------------------------------------------------------------------------

// A área do PDF, em (0, 0) do nó atual com `width` dp: a borda tracejada, o ícone, o título e a
// explicação (ou o arquivo escolhido) e o botão que abre o seletor; no pré-edital, o × que tira o
// PDF escolhido.
static void config_pdf_zone(App *app, f32 width)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    bool pre = p->kind == APP_CONFIG_PRE;
    bool chosen = p->pdf_path.len > 0;
    bool wrong = p->errors[CONFIG_FIELD_PDF].len > 0;
    // Discreta no repouso (o tracejado sálvia, o fundo tingido, o PDF grande e o botão davam peso
    // demais ao primeiro campo); o vermelho do erro continua forte.
    Color tone = wrong ? t->danger : t->info;
    app_outline_rect(app, 0.0f, 0.0f, width, CONFIG_PDF_H,
                     app_alpha(tone, wrong    ? 0.05f
                                     : chosen ? (t->dark ? 0.05f : 0.045f)
                                              : (t->dark ? 0.025f : 0.02f)),
                     0, 12.0f);
    App_Dashed dashed = {.radius = 12.0f,
                         .color = app_alpha(tone, wrong    ? 0.7f
                                                  : chosen ? 0.5f
                                                           : 0.35f)};
    app_canvas(app, ui_id(ui, S8("pdf-borda")),
               hash_u64((u64) dashed.color ^ (u64) chosen << 40u ^ (u64) width << 44u), 0.0f, 0.0f,
               width, CONFIG_PDF_H, app_dashed_paint, &dashed);
    f32 mid = CONFIG_PDF_H * 0.5f;
    app_icon(app, app->icons[APP_ICON_FILE_PDF], 28.0f, chosen ? t->info : t->text_muted, 40.0f,
             mid);
    app_rect(app, 72.0f, 18.0f, 1.0f, CONFIG_PDF_H - 36.0f, t->divider, 0.0f);

    // O botão: Selecionar PDF (Trocar, com um escolhido) e, no pré-edital, o × que tira.
    const UI_TextStyle *style = &app->text.button;
    Str8 label = chosen ? S8("Trocar PDF") : S8("Selecionar PDF");
    f32 button_w = app_measure(style, label) + 32.0f + 22.0f;
    f32 right = width - 18.0f;
    if (pre && chosen) {
        App_Button remove = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_XMARK],
            .icon_size = 13.0f,
            .box = app_place(right - 32.0f, mid - 16.0f, 32.0f, 32.0f),
            .flags = UI_NODE_ABSOLUTE,
            .tip = S8("Tirar o PDF"),
        };
        remove.box.radius = ui_corners_all(8.0f);
        if (app_button(app, ui_id(ui, S8("tirar-pdf")), &remove).clicked && p->modal.open) {
            config_popup_set_pdf(app, (Str8) {0});
        }
        right -= 32.0f + 8.0f;
    }
    UI_Id choose_id = ui_id(ui, S8("selecionar-pdf"));
    App_Button choose = {
        .kind = APP_BUTTON_SECONDARY,
        .icon = app->icons[APP_ICON_FOLDER_OPEN],
        .icon_size = 13.0f,
        .label = label,
        .text = style,
        .box = app_place(right - button_w, mid - APP_BUTTON_HEIGHT * 0.5f, button_w,
                         APP_BUTTON_HEIGHT),
        .flags = UI_NODE_ABSOLUTE,
    };
    choose.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    if (app_button(app, choose_id, &choose).clicked && p->modal.open && p->file_request == 0) {
        p->file_request = app_choose_file(app, S8("PDF"), S8("pdf"));
    }
    const App_FileResult *file = app_file_result(app, p->file_request);
    if (file != nullptr) {
        p->file_request = 0;
        if (file->status == APP_FILE_CHOSEN) {
            config_popup_set_pdf(app, file->path);
        } else if (file->status == APP_FILE_FAILED) {
            app_notice(app, S8("O seletor de arquivo do sistema não abriu."));
        }
    }
    config_popup_take_focus(app, CONFIG_FIELD_PDF, choose_id);

    // O título e a explicação, ou o arquivo escolhido.
    f32 tx = 90.0f;
    f32 text_w = right - button_w - 20.0f - tx;
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text);
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
    Str8 head = chosen ? p->pdf_name
                : pre  ? S8("Edital anterior (opcional)")
                       : S8("Selecione o PDF do edital");
    Str8 hint = chosen ? (pre ? S8("O edital anterior: o agente prevê por ele os temas e o peso.")
                              : S8("O agente lê dele as matérias, os tópicos e as datas."))
                : pre  ? S8("Ajuda o agente a prever os temas e o peso de cada matéria.")
                       : S8("O agente lê dele as matérias, os tópicos e as datas.");
    app_text_box(app, head, &title, tx, mid - 4.0f, text_w, UI_ALIGN_START);
    app_text_box(app, hint, &body, tx, mid + 15.0f, text_w, UI_ALIGN_START);
    if (wrong) {
        app_field_error_lines(app, choose_id, p->errors[CONFIG_FIELD_PDF], 0.0f, CONFIG_PDF_H,
                              width);
    }
}

// ---- O corpo ------------------------------------------------------------------------------------

// A largura do corpo do popup e a da frase de erro de cada campo (a do PDF, a da área inteira; as
// outras, a do campo).
static f32 config_body_width(App *app)
{
    return app_modal_width(app, &app->configuracoes.popup.modal) - 2.0f * APP_MODAL_PAD;
}

static f32 config_error_width(App *app, u32 field)
{
    f32 width = config_body_width(app);
    return field == CONFIG_FIELD_PDF ? width : width - CONFIG_FIELD_X;
}

// As alturas dos blocos do corpo, com a frase de erro inteira quando há (ela quebra em linhas, em
// vez das reticências: os motivos do banco e do arquivo são longos).
static f32 config_block_h(App *app, u32 field, f32 base)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    return base + app_field_error_height(app, p->errors[field], config_error_width(app, field));
}

// A faixa das datas: com a frase de erro do início ou da previsão.
static f32 config_dates_h(App *app)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    f32 width = config_error_width(app, CONFIG_FIELD_START);
    return 78.0f + MAX(app_field_error_height(app, p->errors[CONFIG_FIELD_START], width),
                       app_field_error_height(app, p->errors[CONFIG_FIELD_EXAM],
                                              width - CONFIG_DATE_W - 32.0f));
}

static f32 config_popup_body_height(App *app)
{
    return config_block_h(app, CONFIG_FIELD_PDF, CONFIG_PDF_H) + 22.0f +
           config_block_h(app, CONFIG_FIELD_CARGO, 78.0f) + config_dates_h(app) +
           config_block_h(app, CONFIG_FIELD_DAYS, 44.0f + CONFIG_CHIP_H + 20.0f) +
           (44.0f + CONFIG_TIME_BOX_H + 20.0f) +
           config_block_h(app, CONFIG_FIELD_ROUTINE, 22.0f + CONFIG_ROUTINE_H + 8.0f) + 6.0f +
           1.0f + 14.0f + 40.0f;
}

// Um campo de data de uma linha (o início ou a previsão) em (x, 22) do bloco, CONFIG_DATE_W, com a
// máscara `mask`.
// O nome para o leitor de tela é `name` (a dica é só o formato), com o erro `error` como descrição;
// mudar o texto apaga o erro de antes.
static bool config_date_field(App *app, UI_Id id, UI_TextEdit *edit, Str8 placeholder, Str8 name,
                              Str8 *error, f32 x, void (*mask)(UI_TextEdit *edit))
{
    UI_TextFieldResult r =
        app_text_field(app, id, edit,
                       &(App_TextField) {.placeholder = placeholder,
                                         .width = CONFIG_DATE_W,
                                         .error = error->len > 0,
                                         .flags = UI_NODE_ABSOLUTE,
                                         .x = x,
                                         .y = 22.0f,
                                         .filter = mask,
                                         .semantic = {.name = name, .description = *error}});
    if (r.changed) {
        *error = (Str8) {0};
    }
    return r.submitted;
}

// A primeira parte do formulário: o PDF, o cargo ou o objetivo e as datas. Devolve true se Enter
// num campo pediu o envio.
static bool config_popup_exam(App *app, f32 width)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Color structure = theme->text_muted; // os ícones de estrutura
    bool pre = p->kind == APP_CONFIG_PRE;
    bool send = false;
    f32 field_x = CONFIG_FIELD_X;
    f32 field_w = width - field_x;

    // O PDF: o do edital (pós) ou o anterior (pré, opcional).
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(config_block_h(app, CONFIG_FIELD_PDF, CONFIG_PDF_H))})
    {
        config_pdf_zone(app, width);
    }
    app_space_y(app, 22.0f);

    // O cargo (pós) ou o objetivo da preparação (pré).
    UI_Id cargo_id = ui_id(ui, S8("cargo"));
    app_anchor_node(app, APP_ANCHOR_FORM_GOAL_FIELD, cargo_id);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(config_block_h(app, CONFIG_FIELD_CARGO, 78.0f))})
    {
        config_field_head(app, pre ? app->icons[APP_ICON_BULLSEYE] : app->icons[APP_ICON_BRIEFCASE],
                          pre ? S8("Objetivo da preparação")
                              : S8("Cargo que vou estudar neste edital"),
                          (Str8) {0});
        UI_TextFieldResult r = app_text_field(
            app, cargo_id, &p->cargo,
            &(App_TextField) {.placeholder =
                                  pre ? S8("Ex.: Polícia Federal, carreiras fiscais, OAB 1ª fase")
                                      : S8("Ex.: Analista de Gestão Administrativa"),
                              .width = field_w,
                              .error = p->errors[CONFIG_FIELD_CARGO].len > 0,
                              .flags = UI_NODE_ABSOLUTE,
                              .x = field_x,
                              .y = 22.0f,
                              .semantic = {.name = pre ? S8("Objetivo da preparação")
                                                       : S8("Cargo que vou estudar neste edital"),
                                           .description = p->errors[CONFIG_FIELD_CARGO]}});
        if (r.changed) {
            p->errors[CONFIG_FIELD_CARGO] = (Str8) {0}; // o erro de antes já não vale
        }
        send = send || r.submitted;
        config_popup_take_focus(app, CONFIG_FIELD_CARGO, cargo_id);
        if (p->errors[CONFIG_FIELD_CARGO].len > 0) {
            app_field_error_lines(app, cargo_id, p->errors[CONFIG_FIELD_CARGO], field_x, 62.0f,
                                  field_w);
        }
    }
    // O início dos estudos e, no pré-edital, a previsão da prova ao lado.
    UI_Id start_id = ui_id(ui, S8("inicio"));
    UI_Id exam_id = ui_id(ui, S8("previsao"));
    app_anchor_node(app, APP_ANCHOR_FORM_DATE_FIELD, pre ? exam_id : start_id);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(config_dates_h(app))})
    {
        config_field_head(app, app->icons[APP_ICON_CALENDAR_DAYS], S8("Início dos estudos"),
                          (Str8) {0});
        send =
            config_date_field(app, start_id, &p->start, S8("dd/mm/aaaa"), S8("Início dos estudos"),
                              &p->errors[CONFIG_FIELD_START], field_x, config_mask_day) ||
            send;
        config_popup_take_focus(app, CONFIG_FIELD_START, start_id);
        f32 exam_x = field_x + CONFIG_DATE_W + 32.0f;
        if (pre) {
            app_icon(app, app->icons[APP_ICON_FLAG_CHECKERED], 13.0f, structure, exam_x + 7.0f,
                     10.0f);
            app_text_fit(app, S8("Previsão da prova"), &app->text.field_label, exam_x + 22.0f,
                         15.0f);
            UI_TextStyle optional =
                app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_faint);
            app_text_fit(app, S8("(mês e ano, se souber)"), &optional,
                         exam_x + 22.0f +
                             app_measure(&app->text.field_label, S8("Previsão da prova")) + 6.0f,
                         15.0f);
            send = config_date_field(app, exam_id, &p->exam, S8("mm/aaaa"),
                                     S8("Previsão da prova, mês e ano (opcional)"),
                                     &p->errors[CONFIG_FIELD_EXAM], exam_x, config_mask_month) ||
                   send;
            config_popup_take_focus(app, CONFIG_FIELD_EXAM, exam_id);
        } else {
            UI_TextStyle hint = app_text_style(app->fonts.regular, 13.0f, theme->text_muted);
            app_text_fit(app, S8("O primeiro dia do plano (já vem com hoje)."), &hint,
                         field_x + CONFIG_DATE_W + 16.0f,
                         22.0f + app_baseline_center(app, 0.0f, 40.0f, &hint));
        }
        if (p->errors[CONFIG_FIELD_START].len > 0) {
            app_field_error_lines(app, start_id, p->errors[CONFIG_FIELD_START], field_x, 62.0f,
                                  field_w);
        } else if (p->errors[CONFIG_FIELD_EXAM].len > 0) {
            app_field_error_lines(app, exam_id, p->errors[CONFIG_FIELD_EXAM], exam_x, 62.0f,
                                  width - exam_x);
        }
    }
    return send;
}

// A segunda parte: os dias da semana e o tempo de estudo.
static void config_popup_time(App *app, f32 width)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    UI_State *ui = app->ui;
    bool open = p->modal.open;
    f32 field_x = CONFIG_FIELD_X;
    f32 field_w = width - field_x;
    // Os dias da semana: sete botões de marcar, quantos quiser.
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(config_block_h(app, CONFIG_FIELD_DAYS,
                                                           44.0f + CONFIG_CHIP_H + 20.0f))})
    {
        config_field_head(app, app->icons[APP_ICON_CALENDAR_DAYS],
                          S8("Dias da semana em que posso estudar"), S8("Marque um ou mais dias."));
        constexpr f32 GAP = 8.0f;
        f32 chip_w = floorf((field_w - 6.0f * GAP) / 7.0f);
        UI_Id first = 0;
        for (u32 d = 0; d < 7; d++) {
            UI_Id id = ui_id_index(ui, S8("dia"), d);
            first = d == 0 ? id : first;
            if (d == 5) {
                app_anchor_node(app, APP_ANCHOR_FORM_DAY_FIELD, id); // o sábado, no tutorial
            }
            bool on = (p->days & (1u << d)) != 0;
            if (config_toggle(app, id, str8_cstr(CONFIG_DAY_NAMES[d]), (App_Icon) {0}, on,
                              field_x + (chip_w + GAP) * (f32) d, 44.0f, chip_w) &&
                open) {
                p->days = (u8) (p->days ^ (1u << d));
                if (p->days != 0) {
                    p->errors[CONFIG_FIELD_DAYS] = (Str8) {0};
                }
            }
        }
        config_popup_take_focus(app, CONFIG_FIELD_DAYS, first);
        if (p->errors[CONFIG_FIELD_DAYS].len > 0) {
            app_field_error_lines(app, first, p->errors[CONFIG_FIELD_DAYS], field_x,
                                  44.0f + CONFIG_CHIP_H, field_w);
        }
    }
    // O tempo de estudo.
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(44.0f + CONFIG_TIME_BOX_H + 20.0f)})
    {
        config_field_head(app, app->icons[APP_ICON_CLOCK], S8("Tempo de estudo"),
                          S8("Quanto tempo, em média, consigo estudar por dia?"));
        config_time_box(app, field_x, 44.0f, field_w);
    }
}

// A terceira parte: a rotina, em várias linhas, e o que o agente faz com as respostas.
static void config_popup_routine(App *app, f32 width)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Color structure = theme->text_muted;
    bool pre = p->kind == APP_CONFIG_PRE;
    f32 field_x = CONFIG_FIELD_X;
    f32 field_w = width - field_x;
    UI_Id routine_id = ui_id(ui, S8("rotina"));
    app_anchor_node(app, APP_ANCHOR_FORM_ROUTINE_FIELD, routine_id);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(config_block_h(app, CONFIG_FIELD_ROUTINE,
                                                           22.0f + CONFIG_ROUTINE_H + 8.0f))})
    {
        config_field_head(app, app->icons[APP_ICON_PEN_TO_SQUARE], S8("Rotina de estudo"),
                          (Str8) {0});
        // A orientação fica à vista enquanto o dono escreve (a dica do campo some ao digitar).
        UI_TextStyle guide =
            app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_muted);
        app_text_box(
            app, S8("seus horários livres, o trabalho e o deslocamento"), &guide,
            CONFIG_FIELD_X + app_measure(&app->text.field_label, S8("Rotina de estudo")) + 8.0f,
            15.0f, field_w - app_measure(&app->text.field_label, S8("Rotina de estudo")) - 8.0f,
            UI_ALIGN_START);
        UI_TextFieldResult routine_r = app_text_field(
            app, routine_id, &p->routine,
            &(App_TextField) {.placeholder =
                                  S8("Os horários livres na semana e no fim de semana, o "
                                     "trabalho, o deslocamento e quanto tempo de verdade "
                                     "sobra para estudar."),
                              .width = field_w,
                              .height = CONFIG_ROUTINE_H,
                              .error = p->errors[CONFIG_FIELD_ROUTINE].len > 0,
                              .flags = UI_NODE_ABSOLUTE,
                              .x = field_x,
                              .y = 22.0f,
                              .semantic = {.name = S8("Rotina de estudo"),
                                           .description = p->errors[CONFIG_FIELD_ROUTINE]}});
        if (routine_r.changed) {
            p->errors[CONFIG_FIELD_ROUTINE] = (Str8) {0};
        }
        config_popup_take_focus(app, CONFIG_FIELD_ROUTINE, routine_id);
        if (p->errors[CONFIG_FIELD_ROUTINE].len > 0) {
            app_field_error_lines(app, routine_id, p->errors[CONFIG_FIELD_ROUTINE], field_x,
                                  22.0f + CONFIG_ROUTINE_H, field_w);
        }
    }
    app_space_y(app, 6.0f);
    app_divider(app);
    app_space_y(app, 14.0f);
    // O que o agente faz com as respostas.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(40.0f)})
    {
        app_icon(app, app->icons[APP_ICON_WAND], 16.0f, structure, 12.0f, 12.0f);
        UI_TextStyle note = app_text_style(app->fonts.regular, 13.5f, theme->text_muted);
        config_wrapped(app,
                       pre ? S8("O agente usa estas respostas para montar um plano amplo, por "
                                "temas, até a previsão da prova, e ajustá-lo à sua rotina.")
                           : S8("O agente usa estas respostas para estimar suas horas reais de "
                                "estudo, distribuir os conteúdos no cronograma e ajustar o plano "
                                "à sua rotina."),
                       &note, field_x, 0.0f, field_w);
    }
}

// Os campos do corpo, na largura `width`. Devolve true se Enter num campo de uma linha pediu o
// envio.
static bool config_popup_fields(App *app, f32 width)
{
    UI_State *ui = app->ui;
    bool send = false;
    // O tutorial destaca o formulário em três partes: o PDF, o objetivo e as datas; os dias e o
    // tempo; a rotina.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        app_anchor_fill(app, APP_ANCHOR_FORM_EXAM, 0.0f);
        send = config_popup_exam(app, width) || send;
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        app_anchor_fill(app, APP_ANCHOR_FORM_TIME, 0.0f);
        config_popup_time(app, width);
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        app_anchor_fill(app, APP_ANCHOR_FORM_ROUTINE, 0.0f);
        config_popup_routine(app, width);
    }
    return send;
}

// A confirmação não cabe numa linha (a pergunta e os dois botões): a pergunta vai em cima e os
// botões embaixo, e o rodapé cresce isso (réplica 19: os três ficavam presos na mesma faixa).
static constexpr f32 CONFIG_CONFIRM_STACK = 34.0f;

static bool config_confirm_stacked(const App *app, f32 width)
{
    const UI_TextStyle *style = &app->text.button;
    f32 keep_w = app_measure(style, S8("Continuar preenchendo")) + 32.0f;
    f32 discard_w = MAX(96.0f, app_measure(style, S8("Descartar")) + 32.0f);
    return app_measure(&app->text.confirm, S8("Descartar o que você preencheu?")) + 24.0f +
               discard_w + 12.0f + keep_w >
           width;
}

// A altura do rodapé: a dos botões; com a confirmação empilhada, mais a linha da pergunta.
static f32 config_popup_foot_h(const App *app, f32 width)
{
    const App_ConfigPopup *p = &app->configuracoes.popup;
    return CONFIG_POPUP_FOOT +
           (p->confirm && config_confirm_stacked(app, width) ? CONFIG_CONFIRM_STACK : 0.0f);
}

// A confirmação de descartar no lugar do rodapé: a pergunta, Descartar e "Continuar preenchendo"
// (primário, com o foco: Enter continua); a pergunta em cima quando não cabem numa linha.
static void config_popup_footer_confirm(App *app, f32 width, bool open)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    UI_State *ui = app->ui;
    const UI_TextStyle *style = &app->text.button;
    const UI_TextStyle *question = &app->text.confirm;
    bool stacked = config_confirm_stacked(app, width);
    f32 top = 24.0f + (stacked ? CONFIG_CONFIRM_STACK : 0.0f); // a faixa dos botões
    app_text_fit(app, S8("Descartar o que você preencheu?"), question, 0.0f,
                 stacked ? 24.0f + app_text_baseline(question)
                         : app_baseline_center(app, 24.0f, APP_BUTTON_HEIGHT, question));
    Str8 keep_label = S8("Continuar preenchendo");
    f32 keep_w = app_measure(style, keep_label) + 32.0f;
    UI_Id keep_id = ui_id(ui, S8("continuar"));
    App_Button keep = {
        .kind = APP_BUTTON_PRIMARY,
        .label = keep_label,
        .text = style,
        .box = app_place(width - keep_w, top, keep_w, APP_BUTTON_HEIGHT),
        .flags = UI_NODE_ABSOLUTE,
    };
    keep.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    f32 discard_w = MAX(96.0f, app_measure(style, S8("Descartar")) + 32.0f);
    App_Button discard = {
        .kind = APP_BUTTON_SECONDARY,
        .label = S8("Descartar"),
        .text = style,
        .box = app_place(width - keep_w - 12.0f - discard_w, top, discard_w, APP_BUTTON_HEIGHT),
        .flags = UI_NODE_ABSOLUTE,
    };
    discard.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    bool kept = app_button(app, keep_id, &keep).clicked;
    bool discarded = app_button(app, ui_id(ui, S8("descartar")), &discard).clicked;
    if (open && p->focus_keep) {
        p->focus_keep = false;
        ui_focus_set(ui, keep_id, true);
    }
    if (!open) {
        return;
    }
    if (discarded) {
        p->confirm = false;
        app_modal_close(app, &p->modal);
    } else if (kept) {
        config_popup_request_close(app); // na confirmação, volta a preencher
    }
}

static void configuracoes_popup(App *app)
{
    App_Configuracoes *c = &app->configuracoes;
    App_ConfigPopup *p = &c->popup;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_ModalSignal signal = {0};
    if (!app_modal_begin(app, &p->modal, ui_id(ui, S8("popup-edital")), &signal)) {
        return;
    }
    bool open = p->modal.open;
    bool pre = p->kind == APP_CONFIG_PRE;
    if (open && (signal.escape || signal.scrim_clicked)) {
        config_popup_request_close(app);
    }
    f32 width = app_modal_width(app, &p->modal) - 2.0f * APP_MODAL_PAD;
    Color structure = theme->text_muted; // os ícones de estrutura

    // Cabeçalho: o ladrilho do tipo, o título, a explicação e o ×.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(60.0f)})
    {
        app_icon_tile(app, pre ? app->icons[APP_ICON_LAYER_GROUP] : app->icons[APP_ICON_FILE_PDF],
                      0.0f, 2.0f, 52.0f, 24.0f, structure);
        app_text_fit(app,
                     pre ? S8("Configurar plano pré-edital") : S8("Configurar análise do edital"),
                     &app->text.modal_title, 68.0f, 24.0f);
        UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        // No pré-edital há campos opcionais (o edital anterior, a previsão): a frase diz que eles
        // estão indicados; no pós, todos valem.
        app_text_box(app,
                     pre ? S8("Conte o seu objetivo e um pouco sobre você; os campos opcionais "
                              "estão indicados.")
                         : S8("Antes de o agente montar o cronograma, conte um pouco sobre você."),
                     &sub, 68.0f, 47.0f, width - 68.0f - 32.0f, UI_ALIGN_START);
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
            config_popup_request_close(app);
        }
    }
    app_space_y(app, CONFIG_POPUP_HEAD - 60.0f);

    // Corpo: rola entre o cabeçalho e o rodapé quando a caixa não cabe na janela, com réguas nas
    // bordas do lado em que há conteúdo escondido (como o popup de Materiais).
    f32 body = config_popup_body_height(app);
    f32 foot_h = config_popup_foot_h(app, width);
    f32 room = app->layout.height - 2.0f * APP_MODAL_MARGIN - 2.0f * APP_MODAL_PAD -
               CONFIG_POPUP_HEAD - foot_h;
    f32 visible = MAX(120.0f, MIN(body, room));
    UI_Id scroll_id = ui_id(ui, S8("corpo"));
    app_anchor_node(app, APP_ANCHOR_FORM_BODY, scroll_id); // o tutorial rola até a parte dele
    bool send = false;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(visible)})
    {
        UI_NODE(ui, scroll_id, UI_NODE_SCROLL_Y | UI_NODE_ABSOLUTE,
                &(UI_Style) {.width = ui_fixed(width + APP_MODAL_PAD - 5.0f),
                             .height = ui_fixed(visible)})
        {
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width),
                                 .height = ui_fixed(body),
                                 .direction = UI_DIRECTION_COLUMN})
            {
                send = config_popup_fields(app, width);
            }
        }
        UI_Scroll scroll = ui_scroll(ui, scroll_id);
        f32 edge = width + 2.0f * APP_MODAL_PAD - 2.0f;
        if (scroll.offset > 0.5f) {
            app_rect(app, 1.0f - APP_MODAL_PAD, 0.0f, edge, 1.0f, theme->divider, 0.0f);
        }
        if (body > visible && scroll.offset < scroll.max - 0.5f) {
            app_rect(app, 1.0f - APP_MODAL_PAD, visible - 1.0f, edge, 1.0f, theme->divider, 0.0f);
        }
    }
    // Rodapé: Cancelar e Enviar para a fila; ou, fechando com algo preenchido, a confirmação.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(foot_h)})
    {
        if (p->confirm) {
            config_popup_footer_confirm(app, width, open);
        } else {
            const UI_TextStyle *style = &app->text.button;
            Str8 send_label = S8("Enviar para a fila");
            f32 send_w = app_measure(style, send_label) + 32.0f + 20.0f;
            App_Button primary = {
                .kind = APP_BUTTON_PRIMARY,
                .icon = app->icons[APP_ICON_UPLOAD],
                .icon_size = 13.0f,
                .label = send_label,
                .text = style,
                .box = app_place(width - send_w, 24.0f, send_w, APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE,
            };
            primary.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            app_anchor_node(app, APP_ANCHOR_FORM_SEND, ui_id(ui, S8("enviar")));
            if (app_button(app, ui_id(ui, S8("enviar")), &primary).clicked && open) {
                send = true;
            }
            f32 cancel_w = MAX(96.0f, app_measure(style, S8("Cancelar")) + 32.0f);
            App_Button cancel = {
                .kind = APP_BUTTON_SECONDARY,
                .label = S8("Cancelar"),
                .text = style,
                .box = app_place(width - send_w - 12.0f - cancel_w, 24.0f, cancel_w,
                                 APP_BUTTON_HEIGHT),
                .flags = UI_NODE_ABSOLUTE,
            };
            cancel.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("cancelar")), &cancel).clicked && open) {
                config_popup_request_close(app);
            }
        }
    }
    if (send && open && p->modal.open && !p->confirm && !app->configuracoes.submit) {
        u32 invalid = config_popup_send(app);
        if (invalid < APP_CONFIG_FIELD_COUNT) {
            p->focus_field = (u8) (invalid + 1u); // no próximo quadro, no primeiro inválido
            p->focus_reveal = true;
        }
    }
    app_modal_end(app);
}
