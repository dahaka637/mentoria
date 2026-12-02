// discursivas.c — a página de uma discursiva na aba Questões (docs/design-visual.md,
// "Discursivas"; ela fica no acervo junto com as objetivas: a linha dela, questoes_home.c, usa o
// selo daqui). De cima para baixo: o voltar, o cabeçalho (o tipo, o título e a folha), a linha da
// matéria (a dificuldade sentida, o responder de novo e a bandeira), o tema, o texto-base e o
// enunciado e, embaixo, conforme o estado: a folha para escrever com a faixa de cima (a
// formatação, as linhas, o tempo e o Enviar); a curta, numa caixa, e a conferência dela (o app
// confere; o dono marca certa ou errada quando ela errou); a resposta enviada esperando a
// correção, com o "Pedir correção"; ou a correção (discursivas_correcao.c). A folha fica em
// discursivas_folha.c; os dados, em app_discursivas.c.
//
// Teclado: Ctrl+Enter envia; Esc sai do campo e, fora dele, volta ao acervo; R marca para revisão;
// 1 a 3, a dificuldade.

// "20 a 30 linhas" (ou "até 15 linhas") e o tempo sugerido; vazio na curta.
static Str8 disc_sheet_rule(Arena *arena, i32 lines_min, i32 lines_max, i32 minutes)
{
    Str8 text = {0};
    if (lines_max > 0) {
        text = lines_min > 0 ? str8_fmt(arena, "%d–%d linhas", lines_min, lines_max)
                             : str8_fmt(arena, "até %d linhas", lines_max);
    }
    if (minutes > 0) { // a previsão na convenção do app ("~1 h 30 min")
        Str8 time = app_format_minutes(arena, minutes);
        text = str8_fmt(arena, "%.*s%s~%.*s", (int) text.len, (const char *) text.data,
                        text.len > 0 ? " · " : "", (int) time.len, (const char *) time.data);
    }
    return text;
}

// O selo do estado de uma discursiva na lista (a última resposta) à esquerda de `right`.
static f32 disc_state_seal(App *app, const Db_DiscursiveSummary *s, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    switch (s->state) {
    case DB_DISC_NONE:
        return app_seal(app, S8("Não respondida"), APP_ICON_CIRCLE_QUESTION, theme->text_muted, 0,
                        right, cy);
    case DB_DISC_PENDING: // esperar não é processar: sem a ampulheta
        return app_seal(app, S8("Aguardando correção"), APP_ICON_CIRCLE,
                        app_tone_style(theme, APP_TONE_INFO).text, theme->info, right, cy);
    case DB_DISC_CHECKED:
        return disc_verdict_seal(app, s->verdict, right, cy);
    case DB_DISC_CORRECTED:
        if (s->grade_max > 0) {
            Str8 grade = disc_grade_text(arena, s->grade);
            Str8 max = disc_grade_text(arena, s->grade_max);
            Color tone = disc_grade_tone(theme, s->grade, s->grade_max);
            // A nota diz o resultado; o ✓ de "certo" numa nota baixa contradizia a cor.
            return app_seal(
                app,
                str8_fmt(arena, "Nota %.*s de %.*s", (int) grade.len, (const char *) grade.data,
                         (int) max.len, (const char *) max.data),
                APP_ICON_CHART_COLUMN, color_a(tone) > 0 ? tone : theme->text, tone, right, cy);
        }
        if (s->verdict != DB_VERDICT_NONE) {
            return disc_verdict_seal(app, s->verdict, right, cy);
        }
        return app_seal(app, S8("Corrigida"), APP_ICON_CIRCLE_CHECK, theme->accent, theme->accent,
                        right, cy);
    }
    return right;
}

// ---- O cabeçalho da página ----------------------------------------------------------------------

// O ladrilho do tipo, o título e "Redação · 20 a 30 linhas · 60 min" (o tipo e a regra da folha; o
// lugar no edital fica na linha da matéria, embaixo).
static void disc_page_header(App *app, f32 width)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    const Db_Discursive *q = &app->disc.d;
    constexpr f32 H = 64.0f;
    constexpr f32 TILE = 48.0f;
    constexpr f32 LINE = 36.0f; // a entrelinha do título de página
    f32 tx = TILE + 16.0f;
    // O título inteiro, em até três linhas; o subtítulo desce junto.
    u32 lines = quest_wrap_count(&app->text.page_title, q->title, width - tx, 3u);
    f32 extra = LINE * (f32) (lines - 1u);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H + extra)})
    {
        app_icon_tile(app, app->icons[disc_kind_icon(q->kind)], 0.0f, (H - TILE) * 0.5f, TILE,
                      20.0f, theme->text_muted);
        Str8 meta = db_discursive_kind_label(q->kind);
        Str8 rule = disc_sheet_rule(arena, q->lines_min, q->lines_max, q->minutes);
        if (rule.len > 0) {
            meta = str8_fmt(arena, "%.*s · %.*s%s", (int) meta.len, (const char *) meta.data,
                            (int) rule.len, (const char *) rule.data,
                            q->minutes > 0 ? " previstos" : "");
        }
        quest_title_block(app, &app->text.page_title, LINE, q->title, lines, tx, 28.0f, width - tx);
        app_text_box(app, meta, &app->text.page_subtitle, tx, 52.0f + extra, width - tx,
                     UI_ALIGN_START);
    }
}

// A dificuldade que vale na tela: a da resposta mostrada ou, escrevendo (ou sem resposta), a
// escolhida para a próxima (1 a 3; 0 = nenhuma).
static i32 disc_perceived(const App_Disc *d)
{
    if (d->writing || !d->answer_ok) {
        return d->perceived;
    }
    static const char *const names[] = {"facil", "media", "dificil"};
    for (i32 i = 0; i < 3; i++) {
        if (str8_equal(d->answer.perceived, str8_cstr(names[i]))) {
            return i + 1;
        }
    }
    return 0;
}

// A linha da matéria, a mesma das objetivas (questoes_resolver.c, quest_context_row): o ladrilho,
// a matéria e o tópico; à direita, a dificuldade na percepção do dono, o responder de novo (com
// uma resposta mostrada: Reescrever, ou Responder de novo na curta) e a bandeira de revisão. Uma
// resposta só aparece: responder de novo a troca (as anteriores ficam no banco, para o agente).
static void disc_context_row(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Disc *d = &app->disc;
    const Db_Discursive *q = &d->d;
    bool curta = q->kind == DB_DISC_CURTA;
    constexpr f32 TILE = 40.0f;
    i32 mi = app_materia_of(app, q->materia);
    const App_Materia *materia = mi >= 0 ? &app->materias[mi] : nullptr;
    bool again_shown = !d->writing && d->answer_ok && d->draft_error.len == 0;
    f32 toggles = APP_HEADER_TOGGLE_SIZE + (again_shown ? APP_HEADER_TOGGLE_SIZE : 0.0f);
    f32 tx = materia != nullptr ? TILE + 14.0f : 0.0f;
    bool stacked = quest_difficulty_stacked(app, width, toggles, tx);
    UI_TextStyle meta = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
    Str8 path = q->rotulo.len > 0 ? q->rotulo : q->materia_name;
    u32 path_lines = quest_wrap_count(
        &meta, path, quest_difficulty_limit(app, width - toggles, stacked) - tx, 2u);
    f32 H = 60.0f + QUEST_PATH_LINE * (f32) (path_lines - 1u);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(stacked ? H + QUEST_DIFFICULTY_BAND : H)})
    {
        bool marked = q->marked_at.len > 0;
        App_HeaderToggle flag = {
            .id = ui_id(ui, S8("marcar")),
            .icon = app->icons[APP_ICON_FLAG],
            .active = marked,
            .tint = theme->warn,
            .tip = marked ? S8("Marcada para revisar") : S8("Marcar para revisar"),
            .tip_hint = S8("R"),
        };
        f32 x = width - APP_HEADER_TOGGLE_SIZE;
        app_header_toggle(app, &flag, x, (H - APP_HEADER_TOGGLE_SIZE) * 0.5f);
        if (flag.clicked) {
            d->act = APP_DISC_ACT_MARK;
        }
        if (again_shown) {
            App_HeaderToggle again = {
                .id = ui_id(ui, S8("reescrever")),
                .icon = app->icons[curta ? APP_ICON_UNDO : APP_ICON_PEN],
                .tip = curta ? S8("Responder de novo") : S8("Reescrever: uma resposta nova"),
            };
            x -= APP_HEADER_TOGGLE_SIZE; // os alvos de 36 encostados
            app_header_toggle(app, &again, x, (H - APP_HEADER_TOGGLE_SIZE) * 0.5f);
            if (again.clicked) {
                d->act = curta ? APP_DISC_ACT_RETRY : APP_DISC_ACT_REWRITE;
            }
        }
        i32 perceived = disc_perceived(d);
        f32 limit = 0.0f;
        i32 picked = quest_difficulty(app, x, H, stacked,
                                      perceived > 0 ? (u32) (perceived - 1) : 3u, &limit);
        if (picked >= 0) {
            d->act = APP_DISC_ACT_DIFFICULTY;
            d->act_arg = picked + 1;
        }
        if (materia != nullptr) {
            app_icon_tile(app, materia->icon, 0.0f, (H - TILE) * 0.5f, TILE, 17.0f,
                          theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT]);
        }
        UI_TextStyle name = app->text.group_name;
        app_text_box(app, q->materia_name, &name, tx, 27.0f, limit - tx, UI_ALIGN_START);
        quest_title_block(app, &meta, QUEST_PATH_LINE, path, path_lines, tx, 45.0f, limit - tx);
    }
}

// A regra da conferência da curta.
static const Str8 DISC_SHORT_RULE =
    APP_STR8_INIT("A conferência ignora acentos, maiúsculas e a pontuação do fim.");

// O tema (redação, peça) num quadro de destaque, o texto-base e o enunciado.
static void disc_statement(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Disc *d = &app->disc;
    const Db_Discursive *q = &d->d;
    // O tema (o caso, na peça): o rótulo e o texto em Literata, sem quadro (ele não pode pesar mais
    // que a tarefa, o enunciado).
    if (q->theme.len > 0) {
        UI_NODE(
            ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN, .gap = 8.0f})
        {
            UI_TextStyle label =
                app_text_style(app->fonts.semibold, APP_TYPE_META, theme->text_muted);
            ui_text(ui, q->kind == DB_DISC_PECA ? S8("O caso") : S8("Tema"), &label);
            UI_TextStyle body = app_text_style(app->fonts.read, APP_TYPE_READING, theme->text);
            body.wrap = UI_WRAP_WORDS;
            ui_text(ui, q->theme, &body);
        }
        app_space_y(app, APP_SPACE_5);
    }
    if (d->doc_base != nullptr) {
        quest_section_title(app, 0, APP_ICON_FILE_LINES,
                            q->base_title.len > 0 ? q->base_title : S8("Texto-base"), width);
        (void) app_doc_view(app, d->doc_base, ui_id(ui, S8("discursiva-texto-base")), width,
                            app->content_id);
        app_space_y(app, APP_SPACE_4);
    }
    quest_section_title(app, 0, APP_ICON_CIRCLE_QUESTION, S8("Enunciado"), width);
    if (d->doc_statement != nullptr) {
        (void) app_doc_view(app, d->doc_statement, ui_id(ui, S8("discursiva-enunciado")), width,
                            app->content_id);
    }
    // A curta: a regra da conferência, embaixo da pergunta, enquanto se escreve (depois, ela vai no
    // resultado que não bateu, onde explica).
    if (q->kind == DB_DISC_CURTA && d->writing) {
        app_space_y(app, APP_SPACE_2);
        disc_paragraph(app, DISC_SHORT_RULE,
                       app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted), width);
    }
    // A grade da correção, numa linha discreta: o que pesa, antes de escrever.
    if (q->criterion_count > 0) {
        Arena *arena = app->frame_arena;
        Str8List parts = {0};
        for (u32 i = 0; i < q->criterion_count; i++) {
            Str8 points = disc_grade_text(arena, q->criteria[i].points);
            str8_list_push(arena, &parts,
                           // O peso preso ao nome (o espaço inseparável): "— 2 pontos" não
                           // quebra sozinho na linha de baixo.
                           str8_fmt(arena, "%.*s\u00A0—\u00A0%.*s\u00A0%s",
                                    (int) q->criteria[i].name.len,
                                    (const char *) q->criteria[i].name.data, (int) points.len,
                                    (const char *) points.data,
                                    q->criteria[i].points == 100 ? "ponto" : "pontos"));
        }
        Str8 list = str8_list_join(arena, &parts, S8(" · "));
        app_space_y(app, APP_SPACE_3);
        // Os pesos por extenso (os parênteses pareciam uma ressalva).
        disc_paragraph(app,
                       str8_fmt(arena, "Critérios: %.*s", (int) list.len, (const char *) list.data),
                       app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted), width);
    }
}

// ---- A escrita ----------------------------------------------------------------------------------

static constexpr f32 DISC_BAR_ROW = 50.0f; // uma linha da faixa de cima da escrita
static constexpr f32 DISC_SEND_W = 164.0f; // o "Enviar resposta"

// Na prova de um simulado, no lugar do Enviar (`width` dp a partir de `x`, centrado em `cy`):
// "Rascunho salvo", com o disco; o rascunho vai sozinho para a sessão (o simulado o grava).
static void disc_exam_status(App *app, f32 x, f32 cy, f32 width)
{
    const App_Theme *theme = app->theme;
    // O que o banco tem ("salvo" era dito sempre): com o texto mudado desde a última gravação,
    // "Alterações por salvar"; com ela recusada, o aviso de que o texto ficou.
    const App_Sim *s = &app->sim;
    bool pending = app->disc.edit_ready && app->disc.edit.revision != s->essay_revision;
    Str8 label = s->essay_save_failed ? S8("Não foi salvo: o texto continua aqui")
                 : pending            ? S8("Alterações por salvar")
                                      : S8("Rascunho salvo");
    Color ink = s->essay_save_failed ? theme->danger : theme->text_muted;
    UI_TextStyle text = app_text_style(app->fonts.medium, APP_TYPE_META, ink);
    f32 w = 14.0f + 8.0f + app_measure(&text, label);
    f32 left = x + width - w;
    app_icon(app, app->icons[APP_ICON_FLOPPY_DISK], 13.0f, ink, left + 7.0f, cy);
    app_text_fit(app, label, &text, left + 22.0f,
                 app_baseline_center(app, cy - 18.0f, 36.0f, &text));
}
static constexpr f32 DISC_SHORT_W = 760.0f;  // a coluna da curta
static constexpr f32 DISC_NOTES_W = 320.0f;  // a margem dos apontamentos, ao lado da folha
static constexpr f32 DISC_NOTES_GAP = 32.0f; // entre a folha e ela

// O andamento da folha em texto: "12 linhas · exigidas 40–60" (o número na cor do estado: o
// vermelho acima do máximo; o âmbar só depois do aviso de envio abaixo do mínimo: começar abaixo
// dele é o normal da escrita) e o tempo; o que falta ou sobra, na dica.
typedef struct Disc_Progress {
    Str8 count; // "12 linhas"
    Str8 rule;  // "· exigidas 40–60" (vazio sem limite)
    Str8 hint;  // "Faltam 8 para o mínimo de 40." (vazio: dentro do limite)
    Str8 clock; // "04:12"
    Str8 limit; // "Tempo sugerido: 60 min" (vazio sem ele)
    Color tone;
} Disc_Progress;

static Disc_Progress disc_progress(App *app)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    App_Disc *d = &app->disc;
    const Db_Discursive *q = &d->d;
    bool empty = str8_trim(ui_text_edit_text(&d->edit)).len == 0;
    u32 used = empty ? 0 : d->sheet_lines;
    u32 min = (u32) MAX(q->lines_min, 0);
    u32 max = q->lines_max > 0 ? (u32) q->lines_max : 0;
    bool over = max > 0 && used > max;
    bool under = min > 0 && used < min;
    Disc_Progress p = {
        .count = str8_fmt(arena, "%u %s", used, used == 1 ? "linha" : "linhas"),
        .rule = min > 0 && max > 0 ? str8_fmt(arena, "· exigidas %u–%u", min, max)
                : max > 0          ? str8_fmt(arena, "· até %u", max)
                : min > 0          ? str8_fmt(arena, "· mínimo %u", min)
                                   : (Str8) {0},
        .clock = quest_clock(arena, (i64) (disc_spent_us(app) / QUEST_SECOND_US)),
        .limit =
            q->minutes > 0 ? str8_fmt(arena, "Tempo sugerido: %d min", q->minutes) : (Str8) {0},
        .tone = over                       ? theme->danger
                : under && d->send_warning ? theme->warn
                                           : theme->text,
    };
    if (over) {
        p.hint = str8_fmt(arena, "Passa %u do máximo: corte antes de enviar.", used - max);
    } else if (under && !empty) {
        p.hint = str8_fmt(arena, "Faltam %u para o mínimo de %u.", min - used, min);
    } else if (under) {
        p.hint = str8_fmt(arena, "O mínimo é de %u linhas.", min);
    }
    return p;
}

// O andamento na faixa, terminando em `right` (centro em `cy`): as linhas e o tempo. Devolve a
// borda esquerda.
static f32 disc_progress_draw(App *app, f32 right, f32 cy)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Disc_Progress p = disc_progress(app);
    UI_TextStyle value = app_text_style(app->fonts.medium, APP_TYPE_META, theme->text);
    UI_TextStyle muted = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
    f32 base = app_baseline_center(app, cy - 12.0f, 24.0f, &value) - (cy - 16.0f);
    // O tempo: o relógio e "04:12"; o sugerido, na dica.
    f32 clock_w = 20.0f + MAX(app_measure(&value, p.clock), app_measure(&value, S8("00:00")));
    f32 x = right - clock_w;
    UI_Id clock_id = ui_id(ui, S8("relogio"));
    UI_Signal clock = ui_signal(ui, clock_id);
    UI_Style clock_box = app_place(x, cy - 16.0f, clock_w, 32.0f);
    UI_NODE(ui, clock_id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &clock_box)
    {
        app_icon(app, app->icons[APP_ICON_CLOCK], 13.0f, theme->text_muted, 6.5f, 16.0f);
        app_text_fit(app, p.clock, &value, 20.0f, base);
        app_tip(app, clock_id, clock.hovered, APP_TIP_BELOW, clock_w, 32.0f, 8.0f,
                p.limit.len > 0 ? p.limit : S8("O tempo de escrita"), (Str8) {0});
    }
    x -= 24.0f;
    // As linhas: "12 linhas" e "· exigidas 40–60"; a dica diz o que falta ou sobra.
    UI_TextStyle count = value;
    count.color = p.tone;
    f32 count_w = app_measure(&count, p.count);
    f32 rule_w = p.rule.len > 0 ? 5.0f + app_measure(&muted, p.rule) : 0.0f;
    f32 w = count_w + rule_w;
    f32 left = x - w;
    UI_Id id = ui_id(ui, S8("andamento"));
    UI_Signal signal = ui_signal(ui, id);
    UI_Style hit = app_place(left, cy - 16.0f, w, 32.0f);
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &hit)
    {
        app_text_fit(app, p.count, &count, 0.0f, base);
        if (p.rule.len > 0) {
            app_text_fit(app, p.rule, &muted, count_w + 5.0f, base);
        }
        if (p.hint.len > 0) {
            app_tip(app, id, signal.hovered, APP_TIP_BELOW, w, 32.0f, 8.0f, p.hint, (Str8) {0});
        }
    }
    return left;
}

// A faixa de cima da escrita (`width` dp, `rows` linhas): as ferramentas da formatação à esquerda;
// à direita o andamento e o "Enviar resposta". Em duas linhas, quando não cabe numa; com a recusa
// (ou o aviso, em âmbar) do último envio embaixo. `stuck`: presa ao topo da área que rola (o fundo
// firme de vidro, sem vão em cima: nada da folha aparece acima dela). A mensagem do último envio
// embaixo da faixa (o aviso do mínimo, ou a recusa): o estilo e a altura, que cresce com as linhas
// da mensagem (numa altura fixa de 34, ela saía cortada no estreito). 0 sem mensagem.
static UI_TextStyle disc_send_style(const App *app)
{
    const App_Disc *d = &app->disc;
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_META,
                                        d->send_warning ? app->theme->warn : app->theme->danger);
    style.wrap = UI_WRAP_WORDS;
    return style;
}

static f32 disc_send_height(const App *app, f32 width)
{
    const App_Disc *d = &app->disc;
    if (d->send_error.len == 0) {
        return 0.0f;
    }
    UI_TextStyle style = disc_send_style(app);
    u32 lines = MAX(1u, app_wrap(&style, d->send_error, width - 38.0f - 16.0f).count);
    return 14.0f + 20.0f * (f32) lines;
}

static void disc_writing_bar(App *app, f32 width, u32 rows, f32 offset, bool stuck)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Disc *d = &app->disc;
    f32 height = (f32) rows * DISC_BAR_ROW;
    f32 error_h = disc_send_height(app, width);
    UI_Style bar = {
        .width = ui_fixed(width),
        .height = ui_fixed(height + error_h),
        .float_offset = {0.0f, offset},
        .background = stuck ? app_alpha(theme->bg, 0.94f)
                            : app_alpha(theme->overlay, theme->dark ? 0.045f : 0.04f),
        .border_color = stuck ? theme->border : 0u,
        .border_width = 1.0f,
        .radius = stuck ? (UI_Corners) {.bottom_left = 14.0f, .bottom_right = 14.0f}
                        : ui_corners_all(14.0f),
        .backdrop = stuck,
    };
    UI_NODE(ui, ui_id(ui, S8("faixa-escrita")), UI_NODE_ABSOLUTE, &bar)
    {
        disc_tools(app, 8.0f, (DISC_BAR_ROW - DISC_TOOL) * 0.5f, true);
        f32 cy = (f32) (rows - 1) * DISC_BAR_ROW + DISC_BAR_ROW * 0.5f;
        f32 right = width - 8.0f;
        if (d->exam) { // a prova: o rascunho vai sozinho, e a folha se entrega com a prova
            disc_exam_status(app, right - DISC_SEND_W, cy, DISC_SEND_W);
        } else {
            // Sem o ✓: enviar entrega, não acerta; o verbo basta.
            App_Button send = {
                .kind = APP_BUTTON_PRIMARY,
                .label = S8("Enviar resposta"),
                .text = &app->text.button,
                .box = app_place(right - DISC_SEND_W, cy - 18.0f, DISC_SEND_W, 36.0f),
                .flags = UI_NODE_ABSOLUTE,
                .tip_hint = S8("Ctrl+Enter"),
            };
            send.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("enviar")), &send).clicked) {
                d->act = APP_DISC_ACT_SEND;
            }
        }
        (void) disc_progress_draw(app, right - DISC_SEND_W - 24.0f, cy);
        if (error_h > 0.0f) {
            UI_TextStyle error = disc_send_style(app);
            app_rect(app, 12.0f, height, width - 24.0f, 1.0f, theme->divider, 0.0f);
            app_icon(
                app,
                app->icons[d->send_warning ? APP_ICON_TRIANGLE_EXCLAMATION : APP_ICON_CIRCLE_XMARK],
                13.0f, error.color, 24.0f, height + 7.0f + 10.0f);
            UI_Style text = app_place(38.0f, height + 7.0f, width - 38.0f - 16.0f, error_h - 14.0f);
            error.line_height = 20.0f / app_text_line_height(&error); // 20 dp por linha
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &text) { ui_text(ui, d->send_error, &error); }
        }
    }
}

// A largura que a faixa pede numa linha só: as ferramentas, o andamento e o Enviar.
static f32 disc_bar_need(void)
{
    return 8.0f + disc_tools_width(true) + 24.0f + 230.0f + 24.0f + DISC_SEND_W + 8.0f;
}

// O estado do rascunho embaixo da folha: "Rascunho salvo", "Rascunho na fila: grava quando o banco
// liberar" ou "O rascunho não foi salvo"; vazio sem nada a dizer (a folha vazia, ou o texto ainda
// não mudou).
static Str8 disc_draft_status(const App *app)
{
    switch (app->disc.draft_state) {
    case APP_DISC_DRAFT_SAVED:
        return S8("Rascunho salvo");
    case APP_DISC_DRAFT_QUEUED:
        return S8("Rascunho na fila: grava quando o banco liberar");
    case APP_DISC_DRAFT_FAILED:
        return S8("O rascunho não foi salvo");
    case APP_DISC_DRAFT_NONE:
        break;
    }
    return (Str8) {0};
}

static Color disc_draft_status_color(const App *app)
{
    const App_Theme *theme = app->theme;
    switch (app->disc.draft_state) {
    case APP_DISC_DRAFT_QUEUED:
        return theme->warn;
    case APP_DISC_DRAFT_FAILED:
        return theme->danger;
    default:
        return theme->text_muted;
    }
}

// A escrita das longas, na coluna da folha (`width`): a faixa de cima (presa ao topo da área que
// rola enquanto a folha passa), a folha e, embaixo, a volta à resposta enviada (na reescrita).
static void disc_writing(App *app, f32 width)
{
    UI_State *ui = app->ui;
    App_Disc *d = &app->disc;
    f32 sheet_w = disc_sheet_width(width);
    u32 rows = sheet_w >= disc_bar_need() ? 1u : 2u;
    f32 bar_h = (f32) rows * DISC_BAR_ROW + disc_send_height(app, sheet_w);
    // A faixa presa: a coluna da escrita no último quadro diz onde ela começa no conteúdo; a
    // rolagem deste quadro (UI_Scroll.now) diz quanto ela desce para ficar à vista, sem passar da
    // folha.
    UI_Id column_id = ui_id(ui, S8("escrita"));
    Rect column = ui_rect(ui, column_id);
    UI_Scroll scroll = ui_scroll(ui, app->content_id);
    f32 offset = 0.0f;
    if (!rect_is_empty(column) && !rect_is_empty(scroll.view)) {
        f32 top = (column.y0 - scroll.view.y0 + scroll.offset) / app->scale; // no conteúdo, dp
        offset = MAX(0.0f, roundf(scroll.now) / app->scale - top);
        offset = MIN(offset, MAX(0.0f, rect_height(column) / app->scale - bar_h - 120.0f));
    }
    UI_NODE(ui, column_id, 0,
            &(UI_Style) {.width = ui_fixed(sheet_w), .direction = UI_DIRECTION_COLUMN})
    {
        app_space_y(app, bar_h + 12.0f);
        UI_TextFieldResult result = disc_sheet_writer(app, sheet_w);
        if (result.submitted) {
            d->act = APP_DISC_ACT_SEND;
        }
        bool back_shown = d->d.attempt_count > 0 && !d->exam;       // na prova não há a enviada
        Str8 saved = d->exam ? (Str8) {0} : disc_draft_status(app); // a prova diz o dela na faixa
        if (back_shown || saved.len > 0) {
            app_space_y(app, APP_SPACE_3);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(sheet_w),
                                 .height = ui_fixed(36.0f),
                                 .align_x = UI_ALIGN_END})
            {
                if (saved.len > 0) { // o estado do rascunho, à esquerda (13)
                    UI_TextStyle status = app_text_style(app->fonts.regular, APP_TYPE_META,
                                                         disc_draft_status_color(app));
                    app_text_box(app, saved, &status, 4.0f,
                                 app_baseline_center(app, 0.0f, 36.0f, &status),
                                 sheet_w - (back_shown ? 250.0f : 0.0f), UI_ALIGN_START);
                }
                if (back_shown) {
                    App_Button back = {
                        .kind = APP_BUTTON_GHOST,
                        .icon = app->icons[APP_ICON_UNDO],
                        .icon_size = 12.0f,
                        .label = S8("Voltar à resposta enviada"),
                        .text = &app->text.button,
                        .box = {.width = ui_fixed(230.0f), .height = ui_fixed(36.0f)},
                        .tip = S8("O texto fica guardado até você voltar"),
                    };
                    back.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                    if (app_button(app, ui_id(ui, S8("descartar")), &back).clicked) {
                        d->act = APP_DISC_ACT_DISCARD;
                    }
                }
            }
        }
        // Por último: desenhada e clicável por cima da folha quando desce com a rolagem.
        disc_writing_bar(app, sheet_w, rows, offset, offset > 0.5f);
    }
}

// O texto da caixa da curta: o da folha, com a entrelinha de uma caixa (27 dp).
static UI_TextStyle disc_short_text(const App *app)
{
    UI_TextStyle style = disc_sheet_text(app);
    style.line_height = 27.0f / font_vmetrics(style.font, style.size).line_height;
    return style;
}

// A curta, na coluna dela (`width`): a caixa de escrita (a barra completa de formatação em cima,
// dentro da caixa; o texto embaixo, que cresce com as linhas) e, embaixo, os atalhos e o
// Responder. Enter quebra a linha; Ctrl+Enter (ou o botão) responde.
static void disc_short_writer(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Disc *d = &app->disc;
    constexpr f32 TOOLS_H = 50.0f;
    constexpr f32 PAD = 16.0f;
    constexpr f32 LINE = 27.0f;
    UI_Id id = disc_sheet_id();
    UI_TextStyle text = disc_short_text(app);
    u32 *starts = nullptr;
    u32 lines = ui_text_field_lines(ui, id, &d->edit, &text, app->frame_arena, &starts);
    f32 field_h = (f32) MAX(lines, 4u) * LINE; // ~108 dp vazia: a caixa começa com ~180
    if (d->focus_sheet) {
        ui_focus_set(ui, id, false);
        d->focus_sheet = false;
    }
    UI_Signal signal = ui_signal(ui, id);
    UI_Motion fast = ui_motion(UI_DURATION_FAST);
    UI_Id box_id = ui_id(ui, S8("caixa-curta"));
    Color border = ui_anim_color(ui, box_id, APP_PROP_BORDER,
                                 signal.focused   ? theme->info
                                 : signal.hovered ? theme->border_strong
                                                  : theme->border,
                                 fast);
    f32 text_w = width - 2.0f - 2.0f * PAD;
    UI_Style box = {
        .width = ui_fixed(width),
        .height = ui_fixed(TOOLS_H + 1.0f + field_h + 2.0f * PAD),
        .background = theme->seg_track,
        .border_color = border,
        .border_width = 1.0f,
        .radius = ui_corners_all(8.0f),
    };
    UI_TextFieldResult result = {0};
    disc_format_keys(app);
    UI_NODE(ui, box_id, 0, &box)
    {
        disc_tools(app, 7.0f, (TOOLS_H - DISC_TOOL) * 0.5f, true);
        app_rect(app, 0.0f, TOOLS_H, width - 2.0f, 1.0f, theme->divider, 0.0f);
        UI_TextFieldStyle style = {
            .box = {.width = ui_fixed(text_w), .height = ui_fixed(field_h)},
            .text = text,
            .placeholder = S8("Sua resposta"),
            .placeholder_color = theme->note,
            .selection = theme->selection,
            .caret = theme->info,
            .caret_width = APP_CARET_WIDTH,
            .caret_height = 20.0f,
        };
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE,
                &(UI_Style) {.float_offset = {PAD, TOOLS_H + 1.0f + PAD},
                             .width = ui_fixed(text_w),
                             .height = ui_fixed(field_h)})
        {
            result = ui_text_field(ui, id, &d->edit, &style);
        }
    }
    if (result.submitted) {
        d->act = APP_DISC_ACT_SEND;
    }
    app_space_y(app, 12.0f);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        UI_TextStyle hint = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        app_text_box(app,
                     d->exam ? S8("Enter quebra a linha · a resposta vai com a prova")
                             : S8("Enter quebra a linha · Ctrl+Enter responde"),
                     &hint, 0.0f, app_baseline_center(app, 0.0f, 36.0f, &hint),
                     width - 144.0f - 16.0f, UI_ALIGN_START);
        if (d->exam) {
            disc_exam_status(app, width - 144.0f, 18.0f, 144.0f);
        } else {
            App_Button button = {
                .kind = APP_BUTTON_PRIMARY,
                .label = S8("Responder"),
                .text = &app->text.button,
                .box = app_place(width - 144.0f, 0.0f, 144.0f, 36.0f),
                .flags = UI_NODE_ABSOLUTE,
                .tip_hint = S8("Ctrl+Enter"),
            };
            button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("responder")), &button).clicked) {
                d->act = APP_DISC_ACT_SEND;
            }
        }
    }
    // A recusa embaixo, na largura toda e quebrando (dividia uma linha fixa com o botão).
    if (d->send_error.len > 0) {
        app_space_y(app, APP_SPACE_2);
        disc_paragraph(app, d->send_error, disc_send_style(app), width);
    }
}

// ---- A resposta enviada -------------------------------------------------------------------------

// O botão da curta que troca a conferência: "Marcar como certa" na errada, "Marcar como errada" na
// certa, neutro (secundário), com a dica do porquê.
static f32 disc_verdict_button_width(const App *app, bool to_right)
{
    UI_TextStyle text = app_text_style(app->fonts.semibold, APP_TYPE_META, 0);
    Str8 label = to_right ? S8("Marcar como certa") : S8("Marcar como errada");
    return 14.0f + 14.0f + 9.0f + app_measure(&text, label) + 16.0f;
}

static void disc_verdict_button(App *app, bool to_right)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_Id id = ui_id(ui, S8("curta-marcar"));
    UI_Signal s = ui_signal(ui, id);
    Str8 label = to_right ? S8("Marcar como certa") : S8("Marcar como errada");
    UI_TextStyle text = app_text_style(app->fonts.semibold, APP_TYPE_META, t->text);
    f32 w = disc_verdict_button_width(app, to_right);
    // Neutro, secundário (o vermelho dentro do quadro verde disputava o resultado); a cor fica no
    // estado que a troca produz.
    UI_Style box = {
        .width = ui_fixed(w),
        .height = ui_fixed(36.0f),
        .radius = ui_corners_all(APP_BUTTON_RADIUS),
        .background = ui_anim_color(ui, id, APP_PROP_BACKGROUND,
                                    app_alpha(t->overlay, s.hovered ? APP_ALPHA_HOVER : 0.0f),
                                    app_hover_motion(s.hovered)),
        .border_color = t->border_strong,
        .border_width = 1.0f,
    };
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = label});
        app_icon(app, app->icons[to_right ? APP_ICON_CIRCLE_CHECK : APP_ICON_CIRCLE_XMARK], 14.0f,
                 t->text_muted, 14.0f + 7.0f, 18.0f);
        app_text_fit(app, label, &text, 14.0f + 14.0f + 9.0f,
                     app_baseline_center(app, 0.0f, 36.0f, &text));
        app_tip(app, id, s.hovered, APP_TIP_BELOW, w - 2.0f, 34.0f, 9.0f,
                to_right ? S8("Estava certa com outras palavras")
                         : S8("Bateu com uma aceita, mas estava errada"),
                (Str8) {0});
    }
    if (s.clicked) {
        app->disc.act = APP_DISC_ACT_VERDICT;
        app->disc.act_arg = to_right ? 1 : 0;
    }
}

// Um quadro de estado (o ícone, o título, o texto e, à direita, a ação: o "Pedir correção" em
// APP_DISC_ACT_ASK; na curta, APP_DISC_ACT_VERDICT, o botão que troca a conferência para certa
// quando `tone` é o da errada, e para errada no resto), na cor de `tone`.
static void disc_state_box(App *app, App_Tone tone, App_IconId icon, Str8 title, Str8 text,
                           App_DiscAct action, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_ToneStyle st = app_tone_style(theme, tone);
    // Uma faixa de fundo suave, sem o contorno (borda, fundo, ícone e título na mesma cor pesavam
    // como um aviso para um estado normal). Quando a ação deixaria menos de 240 dp ao texto, ela
    // desce para baixo dele.
    UI_TextStyle ask = app_text_style(app->fonts.semibold, APP_TYPE_META, 0);
    f32 action_w = action == APP_DISC_ACT_ASK ? 55.0f + app_measure(&ask, S8("Pedir correção"))
                   : action == APP_DISC_ACT_VERDICT
                       ? disc_verdict_button_width(app, tone == APP_TONE_WRONG)
                       : 0.0f;
    bool stacked = action_w > 0.0f && width - 52.0f - 18.0f - 16.0f - action_w < 240.0f;
    UI_Style box = {
        .width = ui_fixed(width),
        .direction = stacked ? UI_DIRECTION_COLUMN : UI_DIRECTION_ROW,
        .gap = stacked ? 12.0f : 16.0f,
        .align_y = stacked ? UI_ALIGN_START : UI_ALIGN_CENTER,
        .padding = {.left = 52.0f, .right = 18.0f, .top = 14.0f, .bottom = 16.0f},
        .background = st.fill,
        .radius = ui_corners_all(12.0f),
    };
    UI_NODE(ui, 0, 0, &box)
    {
        app_icon(app, app->icons[icon], 17.0f, st.text, -30.0f, 22.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = stacked ? ui_fixed(width - 70.0f) : ui_grow(1.0f),
                             .direction = UI_DIRECTION_COLUMN,
                             .gap = 3.0f})
        {
            UI_TextStyle t = app_text_style(app->fonts.semibold, APP_TYPE_ROW, st.text);
            ui_text(ui, title, &t);
            UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text);
            body.wrap = UI_WRAP_WORDS;
            ui_text(ui, text, &body);
        }
        if (action == APP_DISC_ACT_ASK &&
            app_assistant_ask_button(app, S8("discursiva-corrigir"), S8("Pedir correção"))
                .clicked) {
            app->disc.act = APP_DISC_ACT_ASK;
        }
        if (action == APP_DISC_ACT_VERDICT) {
            disc_verdict_button(app, tone == APP_TONE_WRONG);
        }
    }
}

// A resposta da curta e a conferência dela: a do app (bateu ou não com as aceitas) ou a que o dono
// marcou, com o botão que a troca.
static void disc_short_result(App *app, f32 width)
{
    Arena *arena = app->frame_arena;
    App_Disc *d = &app->disc;
    const Db_DiscursiveAnswer *a = &d->answer;
    const Db_Discursive *q = &d->d;
    bool right = a->verdict == DB_VERDICT_RIGHT;
    // A resposta como o dono escreveu (o ponto que a frase acrescentava virava "Mata Atlântica.."
    // numa resposta terminada em ponto), cada parte na sua linha.
    Str8 text =
        str8_fmt(arena, "Sua resposta: %.*s", (int) a->text.len, (const char *) a->text.data);
    // As aceitas, menos na certa que bateu com elas (ali não dizem nada).
    if (!right || a->adjusted) {
        Str8List accepted = {0};
        for (u32 i = 0; i < q->accepted_count; i++) {
            str8_list_push(arena, &accepted, q->accepted[i]);
        }
        Str8 list = str8_list_join(arena, &accepted, S8(" · "));
        text = str8_fmt(arena, "%.*s\nAceitas: %.*s", (int) text.len, (const char *) text.data,
                        (int) list.len, (const char *) list.data);
    }
    Str8 title = a->adjusted
                     ? (right ? S8("Certa · marcada por você") : S8("Errada · marcada por você"))
                 : right ? S8("Certa")
                         : S8("Não bateu com as respostas aceitas");
    if (!right && !a->adjusted) {
        text = str8_fmt(arena, "%.*s\n%.*s Se estava certa com outras palavras, marque como certa.",
                        (int) text.len, (const char *) text.data, (int) DISC_SHORT_RULE.len,
                        (const char *) DISC_SHORT_RULE.data);
    }
    disc_state_box(app, right ? APP_TONE_CORRECT : APP_TONE_WRONG,
                   right ? APP_ICON_CIRCLE_CHECK : APP_ICON_CIRCLE_XMARK, title, text,
                   APP_DISC_ACT_VERDICT, width);
}

// A resposta longa esperando a correção: o quadro com o "Pedir correção" e a folha como foi.
static void disc_pending(App *app, f32 width)
{
    Arena *arena = app->frame_arena;
    App_Disc *d = &app->disc;
    const Db_DiscursiveAnswer *a = &d->answer;
    Str8 when = quest_when(app, a->sent_at);
    // Esperar não é processar: o círculo, sem a ampulheta; o texto diz o que fazer (a contagem de
    // caracteres não orientava nada aqui).
    disc_state_box(app, APP_TONE_INFO, APP_ICON_CIRCLE, S8("Aguardando correção"),
                   str8_fmt(arena,
                            "Enviada %.*s · %u %s. Peça a correção para receber a nota e os "
                            "apontamentos.",
                            (int) when.len, (const char *) when.data, a->line_count,
                            a->line_count == 1 ? "linha" : "linhas"),
                   APP_DISC_ACT_ASK, width);
    app_space_y(app, APP_SPACE_5);
    (void) disc_sheet_reader(app, width, false);
}

// A correção: a faixa da nota na coluna; a folha com os grifos no mesmo lugar dos outros estados
// e, na tela larga, os apontamentos na margem à direita dela (fora da coluna, numa moldura que rola
// e acaba junto com o papel); na estreita, embaixo da folha. Depois, o documento do agente.
static void disc_corrected(App *app, f32 width)
{
    UI_State *ui = app->ui;
    App_Disc *d = &app->disc;
    UI_Style column = quest_inner(width);
    UI_NODE(ui, 0, 0, &column)
    {
        UI_NODE(ui, 0, 0, &column)
        {
            app_anchor_fill(app, APP_ANCHOR_DISC_GRADE, 0.0f);
            disc_score_band(app, width);
        }
        app_space_y(app, APP_SPACE_6);
    }
    f32 margin = DISC_NOTES_GAP + DISC_NOTES_W;
    bool notes = d->answer.mark_count > 0;
    bool wide = notes && app->layout.column >= width + 2.0f * margin;
    i32 hot = -1;
    if (wide) {
        // A folha fica centrada como nas outras: a margem da direita tem um vão igual à esquerda.
        UI_Style row = {.width = ui_fixed(width + 2.0f * margin),
                        .direction = UI_DIRECTION_ROW,
                        .align_y = UI_ALIGN_START};
        UI_NODE(ui, 0, 0, &row)
        {
            app_space_x(app, margin);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width + margin),
                                 .direction = UI_DIRECTION_ROW,
                                 .align_y = UI_ALIGN_START})
            {
                app_anchor_fill(app, APP_ANCHOR_DISC_MARKS, 0.0f);
                UI_NODE(ui, 0, 0, &column)
                {
                    quest_section_title(app, 0, APP_ICON_FILE_LINES, S8("Sua resposta"), width);
                    app_space_y(app, APP_SPACE_2);
                    hot = disc_sheet_reader(app, width, true);
                }
                app_space_x(app, DISC_NOTES_GAP);
                i32 card_hot = disc_mark_cards(app, DISC_NOTES_W, disc_reader_height(d));
                hot = card_hot >= 0 ? card_hot : hot;
            }
        }
    } else {
        UI_NODE(ui, 0, 0, &column)
        {
            app_anchor_fill(app, APP_ANCHOR_DISC_MARKS, 0.0f);
            if (notes) {
                disc_title_eye(app, APP_ICON_FILE_LINES, S8("Sua resposta"), width);
            } else {
                quest_section_title(app, 0, APP_ICON_FILE_LINES, S8("Sua resposta"), width);
            }
            app_space_y(app, APP_SPACE_2);
            hot = disc_sheet_reader(app, width, true);
            if (notes) {
                app_space_y(app, APP_SPACE_5);
                i32 card_hot = disc_mark_cards(app, width, 0.0f);
                hot = card_hot >= 0 ? card_hot : hot;
            }
        }
    }
    d->mark_hot = hot;
    if (d->doc_correction != nullptr) {
        UI_NODE(ui, 0, 0, &column)
        {
            app_space_y(app, APP_SPACE_7); // o documento começa sem título (os dele bastam)
            disc_correction_doc(app, width);
        }
    }
}

// ---- A página ----------------------------------------------------------------------------------

// A coluna da página: a da folha (842 dp) nas longas e 760 na curta, centrada; tudo nela fica na
// mesma borda (o voltar, o cabeçalho, o enunciado, a faixa e a folha).
static f32 disc_column(const App *app)
{
    f32 room = app->layout.column;
    if (app->disc.open_ok && app->disc.d.kind == DB_DISC_CURTA) {
        return MIN(room, DISC_SHORT_W);
    }
    return disc_sheet_width(MIN(room, DISC_TEXT_MAX + DISC_GUTTER + DISC_MARGIN));
}

// "Reescrever" (a longa: uma resposta nova a partir da mostrada) ou "Responder de novo" (a curta),
// secundário, à esquerda.
static void disc_again_button(App *app, bool curta, f32 width)
{
    Str8 label = curta ? S8("Responder de novo") : S8("Reescrever");
    f32 w = 26.0f + 14.0f + 8.0f + app_measure(&app->text.button, label) + 24.0f;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        App_Button button = {
            .kind = APP_BUTTON_SECONDARY,
            .icon = app->icons[curta ? APP_ICON_UNDO : APP_ICON_PEN],
            .icon_size = 13.0f,
            .label = label,
            .text = &app->text.button,
            .box = app_place(0.0f, 0.0f, w, 36.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(app->ui, S8("reescrever-fim")), &button).clicked) {
            app->disc.act = curta ? APP_DISC_ACT_RETRY : APP_DISC_ACT_REWRITE;
        }
    }
}

// O enunciado (com o caso, o texto-base e os critérios): aberto enquanto se escreve e na curta (uma
// linha só); com uma resposta mostrada, recolhido numa linha "Enunciado e critérios", que abre no
// lugar (ele empurrava o resultado e a resposta para baixo em toda visita).
static UI_Id disc_statement_fold_id(void) { return ui_id_in(0, S8("discursiva-enunciado-dobra")); }

static void disc_statement_block(App *app, f32 width, bool curta)
{
    App_Disc *d = &app->disc;
    if (curta || d->writing || !d->answer_ok) {
        app_space_y(app, APP_SPACE_5);
        disc_statement(app, width);
        app_space_y(app, curta ? APP_SPACE_4 : APP_SPACE_5);
        return;
    }
    app_space_y(app, APP_SPACE_3);
    if (disc_fold_row(app, disc_statement_fold_id(), APP_ICON_CIRCLE_QUESTION,
                      S8("Enunciado e critérios"), d->statement_open, width)) {
        d->statement_open = !d->statement_open;
    }
    if (d->statement_open) {
        app_space_y(app, APP_SPACE_3);
        disc_statement(app, width);
    }
    app_space_y(app, APP_SPACE_5);
}

// A discursiva que não abriu: o motivo em linguagem de gente e "Tentar de novo" (o técnico fica no
// log).
static void disc_open_failed(App *app)
{
    App_Disc *d = &app->disc;
    Str8 reason = d->open_error.len > 0 ? app_failure_reason(app->frame_arena, d->open_error, true)
                                        : S8("A discursiva não está no edital.");
    if (app_empty_block(app, S8("Não foi possível abrir a discursiva"), reason,
                        app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
            .clicked) {
        d->act = APP_DISC_ACT_REOPEN;
    }
}

// A página: o voltar e o cabeçalho (sem eles, `embedded`: dentro do resolver de uma bateria, que
// desenha os dele), a linha da matéria, o enunciado, o que o estado pede e o padrão de resposta.
static void disc_page_body(App *app, f32 width, bool embedded)
{
    UI_State *ui = app->ui;
    App_Disc *d = &app->disc;
    UI_Style column = quest_inner(width);
    bool curta = d->d.kind == DB_DISC_CURTA;
    UI_NODE(ui, 0, 0, &column)
    {
        if (embedded) {
            if (!d->open_ok) {
                disc_open_failed(app);
            } else {
                app_divider(app);
                disc_context_row(app, width);
                app_divider(app);
                disc_statement_block(app, width, curta);
            }
        } else {
            // O voltar: a tela que a abriu, ou o tópico do acervo (a capa, sem ele).
            const Db_QuestionTopicRow *topic = quest_nav_topic(&app->quest);
            Str8 back = d->from_other      ? app_screen_title(d->origin)
                        : topic == nullptr ? S8("Questões")
                        : topic->general   ? S8("Geral")
                                           : topic->name;
            if (app_back_link_in(app, ui_id(ui, S8("voltar")), back, width)) {
                d->act = APP_DISC_ACT_BACK;
            }
            app_space_y(app, APP_SPACE_2);
            if (!d->open_ok) {
                disc_open_failed(app);
            } else {
                disc_page_header(app, width);
                app_space_y(app, APP_SPACE_3);
                app_divider(app);
                disc_context_row(app, width);
                app_divider(app);
                disc_statement_block(app, width, curta);
            }
        }
    }
    if (!d->open_ok) {
        return;
    }
    if (d->draft_error.len > 0) { // o rascunho não pôde ser lido: nada abre por cima dele
        UI_NODE(ui, 0, 0, &column)
        {
            if (app_empty_block(app, S8("Não foi possível ler o rascunho"),
                                app_failure_reason(app->frame_arena, d->draft_error, true),
                                app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                    .clicked) {
                d->act = APP_DISC_ACT_REOPEN;
            }
        }
        return;
    }
    if (!d->writing && d->answer_ok && !curta && d->answer.state == DB_DISC_CORRECTED) {
        disc_corrected(app, width);
    } else {
        UI_NODE(ui, 0, 0, &column)
        {
            if (d->writing) {
                if (curta) {
                    disc_short_writer(app, width);
                } else {
                    disc_writing(app, width);
                }
            } else if (!d->answer_ok) {
                Str8 reason = d->answer_error.len > 0
                                  ? app_failure_reason(app->frame_arena, d->answer_error, true)
                                  : S8("A resposta não foi encontrada.");
                if (app_empty_block(app, S8("Não foi possível ler a resposta"), reason,
                                    app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                        .clicked) {
                    d->act = APP_DISC_ACT_REOPEN;
                }
            } else if (curta) {
                disc_short_result(app, width);
            } else {
                disc_pending(app, width);
            }
        }
    }
    UI_NODE(ui, 0, 0, &column)
    {
        // O padrão de resposta: fora da escrita (ele daria a resposta antes da tentativa).
        if (!d->writing && d->answer_ok) {
            app_space_y(app, APP_SPACE_5);
            app_divider(app);
            app_space_y(app, APP_SPACE_3);
            disc_standard(app, width);
            // No fim da leitura, a ação que o lápis do alto também faz (depois de uma correção
            // longa, ele estava telas acima).
            if (!d->exam) {
                app_space_y(app, APP_SPACE_5);
                disc_again_button(app, curta, width);
            }
        }
        app_space_y(app, APP_SPACE_7);
    }
}

static void disc_page(App *app)
{
    UI_State *ui = app->ui;
    App_Disc *d = &app->disc;
    UI_Style outer = quest_outer(app);
    if (d->scroll_top) {
        ui_scroll_to(ui, app->content_id, 0.0f, ui_motion(0));
        d->scroll_top = false;
    }
    UI_NODE(ui, 0, 0, &outer) { disc_page_body(app, disc_column(app), false); }
    // O relógio da escrita anda: o próximo quadro quando o segundo virar.
    if (d->writing && d->since_us != 0) {
        u64 spent = disc_spent_us(app);
        app_wake_at(app, app->time_us + (QUEST_SECOND_US - spent % QUEST_SECOND_US));
    }
}

// ---- O ciclo da tela ----------------------------------------------------------------------------

// Os pedidos do quadro anterior, antes da construção.
static void disc_apply_request(App *app)
{
    App_Disc *d = &app->disc;
    App_Quest *q = &app->quest;
    App_DiscAct act = d->act;
    d->act = APP_DISC_ACT_NONE;
    switch (act) {
    case APP_DISC_ACT_NONE:
        break;
    case APP_DISC_ACT_OPEN:
        if (app->state.screen != APP_SCREEN_QUESTOES) {
            app_navigate(app, APP_SCREEN_QUESTOES, -1, APP_ENTER_OPEN);
        }
        quest_close_battery(app);
        q->view = APP_QUEST_DISC;
        disc_open_answer(app, str8(d->act_key, d->act_key_len), d->act_answer);
        d->act_key_len = 0;
        d->act_answer = 0;
        break;
    case APP_DISC_ACT_BACK: {
        bool other = d->from_other;
        disc_close(app);
        q->view = APP_QUEST_HOME;
        q->home_tab = APP_QUEST_TAB_STOCK; // o acervo, no tópico de onde ela veio
        q->stale = true;
        q->scroll_top = q->home_scroll < 0.0f;
        d->from_other = false;
        if (other) {
            app_navigate(app, d->origin, app_screen_materia(&app->state, d->origin),
                         APP_ENTER_BACK);
        }
        break;
    }
    case APP_DISC_ACT_SEND: {
        if (d->exam) {
            break; // na prova, a folha vai com a entrega (Ctrl+Enter não envia)
        }
        UI_TextStyle sheet = disc_sheet_text(app);
        disc_send(app, disc_sheet_id(), &sheet);
        break;
    }
    case APP_DISC_ACT_REWRITE:
        disc_rewrite(app);
        break;
    case APP_DISC_ACT_RETRY:
        disc_start_writing(app, (Str8) {0}, nullptr, 0, 0, true);
        break;
    case APP_DISC_ACT_REOPEN: { // o "Tentar de novo" de uma leitura que falhou
        u8 key[sizeof d->key];
        u8 len = d->key_len;
        memcpy(key, d->key, len); // disc_open reescreve d->key
        disc_open(app, str8(key, len));
        break;
    }
    case APP_DISC_ACT_ASK:
        disc_ask(app);
        break;
    case APP_DISC_ACT_DISCARD:
        disc_discard(app);
        break;
    case APP_DISC_ACT_VERDICT:
        disc_set_verdict(app, d->act_arg != 0);
        break;
    case APP_DISC_ACT_MARK:
        disc_toggle_marked(app);
        break;
    case APP_DISC_ACT_DIFFICULTY:
        disc_set_difficulty(app, (i32) d->act_arg);
        break;
    }
}

// Esc fora do campo volta à lista.
static bool disc_handle_key(App *app, const InputEvent *event)
{
    if (event->key == KEY_ESCAPE) {
        app->disc.act = APP_DISC_ACT_BACK;
        return true;
    }
    // Fora do campo, como nas objetivas: R marca para revisão; 1, 2 e 3, a dificuldade sentida.
    if (!app->disc.open_ok || (event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT)) != 0) {
        return false;
    }
    if (event->key == KEY_R) {
        app->disc.act = APP_DISC_ACT_MARK;
        return true;
    }
    if (event->key >= KEY_DIGIT_1 && event->key <= KEY_DIGIT_3) {
        app->disc.act = APP_DISC_ACT_DIFFICULTY;
        app->disc.act_arg = (i64) event->key - (i64) KEY_DIGIT_1 + 1;
        return true;
    }
    return false;
}
