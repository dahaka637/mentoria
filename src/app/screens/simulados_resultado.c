// simulados_resultado.c — Simulados: o resultado de uma sessão entregue, numa página só. O
// cabeçalho; os números num cartão (a nota final, os acertos, a taxa geral e o tempo total); o
// gabarito final (cada questão com a correta e a sua, verde na certa, vermelho na errada; clicar
// desce até ela), na largura toda; o desempenho por área em barras; e, embaixo, a revisão de todas
// as questões (simulados_prova.c, sim_questions), com o separador de cada disciplina, a explicação
// num quadro e o porquê de cada alternativa. A vista APP_SIM_REVIEW é a mesma página rolada até a
// revisão.

// Uma célula do resumo (sem ícones): a linha principal (`main`, no tamanho `size` e na cor `color`)
// e a de apoio embaixo (13, `text_muted`); `label_first`: o rótulo em cima (o tempo: "Tempo total"
// e o valor).
static void sim_stat(App *app, Str8 main, f32 size, Color color, Str8 support, bool label_first,
                     f32 width, f32 height)
{
    const App_Theme *theme = app->theme;
    UI_TextStyle big = app_text_style(app->fonts.semibold, size, color);
    UI_TextStyle small = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
    f32 cy = height * 0.5f;
    if (label_first) {
        app_text_box(app, support, &small, 20.0f, cy - 8.0f, width - 40.0f, UI_ALIGN_START);
        app_text_box(app, main, &big, 20.0f, cy + 16.0f, width - 40.0f, UI_ALIGN_START);
        return;
    }
    app_text_box(app, main, &big, 20.0f, cy + 4.0f, width - 40.0f, UI_ALIGN_START);
    app_text_box(app, support, &small, 20.0f, cy + 24.0f, width - 40.0f, UI_ALIGN_START);
}

// O cartão do resumo: três células, a nota primeiro e maior ("Nota 7,50 de 10", SemiBold 24 na cor
// da meta, e "Meta 9,50" embaixo; parcial, neutra e "1 discursiva aguardando correção"), as
// objetivas ("26 de 35 objetivas", 18, e "74,2% de acerto" na cor do acerto) e o tempo ("Tempo
// total", "3 h 28 min", 16); separadas por divisórias verticais; abaixo de 760 dp, a nota na
// primeira linha e as outras duas na segunda.
static void sim_summary(App *app, f32 width)
{
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    const Db_SimuladoRun *run = &s->result.run;
    Arena *frame = app->frame_arena;
    bool wide = width >= 760.0f;
    constexpr f32 ROW_H = 88.0f;
    UI_Style card = app_card_style(app, width, 1.0f);
    card.height = ui_fixed(wide ? ROW_H : 2.0f * ROW_H);
    UI_NODE(app->ui, 0, 0, &card)
    {
        bool partial = run->essays_waiting > 0; // faltam as correções das discursivas
        Color score = partial ? theme->text : sim_goal_color(theme, run, sim_goal_of(&app->sim));
        u32 permille = run->total > 0 ? 1000u * run->correct / run->total : 0u;
        Str8 grade =
            str8_fmt(frame, "Nota %.*s de %.*s", SIM_S(sim_points_text(frame, run->score_cents)),
                     SIM_S(sim_points_text(frame, run->max_cents)));
        Str8 grade_support =
            partial ? str8_fmt(frame, "Nota parcial · %u %s", run->essays_waiting,
                               run->essays_waiting == 1 ? "discursiva aguardando correção"
                                                        : "discursivas aguardando correção")
                    : str8_fmt(frame, "Meta %.*s",
                               SIM_S(sim_points_text(
                                   frame, sim_goal_cents(run->max_cents, sim_goal_of(&app->sim)))));
        // A nota: a primeira célula (a linha toda no estreito), maior.
        f32 first_w = wide ? width * 0.4f : width;
        UI_Style first = app_place(0.0f, 0.0f, first_w, ROW_H);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &first)
        {
            sim_stat(app, grade, 24.0f, score, grade_support, false, first_w, ROW_H);
        }
        f32 rest_y = wide ? 0.0f : ROW_H;
        f32 rest_x = wide ? first_w : 0.0f;
        f32 rest_w = (width - rest_x) * 0.5f;
        UI_Style second = app_place(rest_x, rest_y, rest_w, ROW_H);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &second)
        {
            sim_stat(app, str8_fmt(frame, "%u de %u objetivas", run->correct, run->total), 18.0f,
                     theme->text,
                     str8_fmt(frame, "%u,%u%% de acerto", permille / 10u, permille % 10u), false,
                     rest_w, ROW_H);
        }
        UI_Style third = app_place(rest_x + rest_w, rest_y, rest_w, ROW_H);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &third)
        {
            sim_stat(app, app_format_spent(frame, run->seconds), APP_TYPE_ROW, theme->text,
                     S8("Tempo total"), true, rest_w, ROW_H);
        }
        if (wide) {
            app_rect(app, first_w, 22.0f, 1.0f, ROW_H - 44.0f, theme->divider, 0.0f);
        }
        app_rect(app, rest_x + rest_w, rest_y + 22.0f, 1.0f, ROW_H - 44.0f, theme->divider, 0.0f);
    }
}

// O gabarito final: a largura mínima de um item, a altura e o vão entre eles.
static constexpr f32 SIM_FINAL_MIN_W = 160.0f;
static constexpr f32 SIM_FINAL_H = 44.0f;
static constexpr f32 SIM_FINAL_GAP = 8.0f;

// Um item do gabarito final (w × 44), sem borda (o contorno em cada uma das 35 dava mais cor que
// localização): o número (SemiBold 13) e a resposta (13), na certa "01 · C" sobre o verde suave; na
// errada "08 · Sua D · certa C" sobre o vermelho suave; em branco "09 · Em branco · certa C",
// neutro. Devolve o clique.
static bool sim_final_chip(App *app, u32 index, const Db_SimuladoItem *item, f32 x, f32 y, f32 w)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    constexpr f32 H = SIM_FINAL_H;
    UI_Id id = ui_id_index(ui, S8("sim-gabarito-final"), index);
    UI_Signal signal = ui_signal(ui, id);
    bool blank = item->answer.len == 0;
    Color tone = item->correct ? theme->accent : (blank ? theme->overlay : theme->danger);
    f32 base_alpha = blank ? (theme->dark ? 0.04f : 0.035f) : (theme->dark ? 0.12f : 0.10f);
    UI_Style box = app_place(x, y, w, H);
    box.background = app_alpha(tone, base_alpha + (signal.hovered ? 0.06f : 0.0f));
    box.radius = ui_corners_all(8.0f);
    box.focus_ring = (UI_FocusRing) {.radius = 10.0f};
    Str8 right = quest_answer_label(item->question.answer);
    Str8 mine = quest_answer_label(item->answer);
    if (right.len > 2) {
        right = str8_prefix(right, 1); // "Certo" e "Errado": C e E
    }
    if (mine.len > 2) {
        mine = str8_prefix(mine, 1);
    }
    Str8 answer = item->correct ? right
                  : blank ? str8_fmt(frame, "Em branco · certa %.*s", SIM_S(right))
                          : str8_fmt(frame, "Sua %.*s · certa %.*s", SIM_S(mine), SIM_S(right));
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        Str8 state = item->correct ? S8("certa") : blank ? S8("em branco") : S8("errada");
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                .name = app_semantic_fmt(app, "Questão %u, %.*s: %.*s", index + 1u,
                                                         SIM_S(state), SIM_S(answer))});
        UI_TextStyle number = app_text_style(app->fonts.semibold, APP_TYPE_META, theme->text);
        UI_TextStyle text =
            app_text_style(app->fonts.regular, APP_TYPE_META,
                           item->correct ? app_tone_style(theme, APP_TONE_CORRECT).text
                           : blank       ? theme->text_muted
                                         : app_tone_style(theme, APP_TONE_WRONG).text);
        Str8 num = str8_fmt(frame, "%02u · ", index + 1u);
        f32 base = app_baseline_center(app, 0.0f, H, &number);
        app_text_fit(app, num, &number, 12.0f, base);
        app_text_box(app, answer, &text, 12.0f + app_measure(&number, num), base,
                     w - 24.0f - app_measure(&number, num), UI_ALIGN_START);
    }
    return signal.clicked;
}

// O gabarito final na largura toda: as linhas equilibradas (35 questões em 9, 9, 9 e 8, não em
// 10, 10, 10 e 5) e os itens esticados até a borda.
static void sim_final_sheet(App *app, f32 width)
{
    UI_State *ui = app->ui;
    App_Sim *s = &app->sim;
    const Db_SimuladoSession *session = &s->review;
    UI_Style card = app_card_style(app, width, 1.0f);
    card.padding = (UI_Edges) {.left = 20.0f, .right = 20.0f, .top = 14.0f, .bottom = 20.0f};
    f32 inner = width - 40.0f;
    u32 count = session->item_count;
    u32 fit = MAX(1u, (u32) floorf((inner + SIM_FINAL_GAP) / (SIM_FINAL_MIN_W + SIM_FINAL_GAP)));
    u32 rows = MAX(1u, (count + fit - 1u) / fit);
    u32 per_row = MAX(1u, (count + rows - 1u) / rows);
    f32 chip_w = (inner - (f32) (per_row - 1u) * SIM_FINAL_GAP) / (f32) per_row;
    UI_Id anchor = ui_id(ui, S8("sim-gabarito-final-cartao")); // a volta dos separadores da revisão
    s->scroll_final = sim_scroll_anchor(app, anchor, s->scroll_final);
    UI_NODE(ui, anchor, 0, &card)
    {
        sim_sheet_title(app, S8("Gabarito final"), inner);
        app_space_y(app, APP_SPACE_3);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {
                    .width = ui_fixed(inner),
                    .height = ui_fixed((f32) rows * (SIM_FINAL_H + SIM_FINAL_GAP) - SIM_FINAL_GAP)})
        {
            for (u32 i = 0; i < count; i++) {
                u32 row = i / per_row;
                u32 col = i % per_row;
                if (sim_final_chip(app, i, &session->items[i], (f32) col * (chip_w + SIM_FINAL_GAP),
                                   (f32) row * (SIM_FINAL_H + SIM_FINAL_GAP), chip_w)) {
                    s->current = i;
                    s->scroll_item = (i32) i;
                }
            }
        }
    }
}

// O desempenho por área: uma linha por disciplina (o nome, a barra na cor do acerto e "7/10 •
// 70%"), num cartão com o título.
static void sim_areas(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_SimuladoResult *r = &app->sim.result;
    Arena *frame = app->frame_arena;
    UI_Style card = app_card_style(app, width, 1.0f);
    card.padding = (UI_Edges) {.left = 20.0f, .right = 20.0f, .top = 14.0f, .bottom = 14.0f};
    f32 inner = width - 40.0f;
    UI_NODE(ui, 0, 0, &card)
    {
        constexpr f32 TITLE_H = 40.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(TITLE_H)})
        {
            UI_TextStyle style = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
            app_icon(app, app->icons[APP_ICON_CHART_COLUMN], 17.0f, theme->text_muted, 10.0f,
                     TITLE_H * 0.5f);
            app_text_fit(app, S8("Desempenho por área"), &style, 32.0f,
                         app_baseline_center(app, 0.0f, TITLE_H, &style));
            app_rect(app, 0.0f, TITLE_H - 1.0f, inner, 1.0f, theme->divider, 0.0f);
        }
        // O nome inteiro, em até três linhas; a barra e "9 de 10 · 90%" na primeira. Quando o nome
        // ou a barra ficariam com menos de 160 dp, o nome vai em cima e a barra e os números
        // embaixo, como na tabela do cartão.
        f32 name_w = MIN(320.0f, inner * 0.3f);
        f32 value_w = 130.0f;
        f32 bar_x = name_w + 24.0f;
        f32 bar_w = inner - bar_x - value_w - 24.0f;
        bool stacked = name_w < 160.0f || bar_w < 160.0f;
        UI_TextStyle name = app_text_style(app->fonts.medium, APP_TYPE_ROW, theme->text);
        f32 size = stacked ? APP_TYPE_META : APP_TYPE_ROW;
        for (u32 i = 0; i < r->materia_count; i++) {
            const Db_SimuladoMateriaResult *m = &r->materias[i];
            f32 text_w = stacked ? inner - 12.0f : name_w - 12.0f;
            u32 lines = quest_wrap_count(&name, m->name, text_w, 3u);
            f32 extra = QUEST_ROW_LINE * (f32) (lines - 1u);
            f32 h = (stacked ? 72.0f : 44.0f) + extra;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(h)})
            {
                constexpr f32 first = 22.0f; // o meio da primeira linha do nome
                quest_title_block(app, &name, QUEST_ROW_LINE, m->name, lines, 12.0f,
                                  app_baseline_center(app, first - 10.0f, 20.0f, &name), text_w);
                u32 percent = app_percent(m->correct, m->total);
                Color tone = sim_hit_color(theme, percent);
                UI_TextStyle count = app_text_style(app->fonts.regular, size, theme->text);
                UI_TextStyle pct = app_text_style(app->fonts.semibold, size, tone);
                Str8 pct_text = str8_fmt(frame, "%u%%", percent);
                Str8 hits = str8_fmt(frame, "%u de %u ·", m->correct, m->total);
                f32 pct_w = app_measure(&pct, pct_text);
                f32 hits_w = app_measure(&count, hits);
                f32 cy = stacked ? 12.0f + 20.0f + extra + 8.0f + 10.0f : first;
                f32 base = app_baseline_center(app, cy - 10.0f, 20.0f, &count);
                app_text_fit(app, pct_text, &pct, inner - pct_w, base);
                app_text_fit(app, hits, &count, inner - pct_w - 6.0f - hits_w, base);
                f32 bx = stacked ? 12.0f : bar_x;
                f32 bw = stacked ? inner - 12.0f - (pct_w + 6.0f + hits_w) - 12.0f : bar_w;
                app_progress_bar(app, ui_id_index(ui, S8("sim-area"), i), bx, cy - 4.5f,
                                 MAX(40.0f, bw), 9.0f, app_fraction(m->correct, m->total), tone);
                if (i + 1 < r->materia_count) {
                    app_rect(app, 0.0f, h - 1.0f, inner, 1.0f, theme->hairline, 0.0f);
                }
            }
        }
    }
}

// O resultado: o voltar, o cabeçalho (o título, quando e como foi entregue, a nota de revisão), os
// números, o gabarito final, o desempenho por área e a revisão de todas.
static void simulados_resultado(App *app)
{
    App_Sim *s = &app->sim;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    if (!s->has_result) {
        sim_defer(app, APP_SIM_PENDING_VIEW, (Str8) {0}, 0, APP_SIM_LIST);
        return;
    }
    sim_docs_sync(app);
    const Db_SimuladoRun *run = &s->result.run;
    f32 width = sim_page_width(app);
    bool open_note = false;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(app->layout.column),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_CENTER})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
        {
            app_anchor_fill(app, APP_ANCHOR_SIM_RESULT, 0.0f);
            // Aberto pelo Cronograma, o voltar volta para lá (app_go_back).
            bool crono = app->state.from_crono;
            if (app_back_link_in(app, ui_id(ui, S8("sim-voltar-lista")),
                                 crono ? S8("Cronograma") : S8("Simulados"), width)) {
                if (crono) {
                    app_go_back(app, false, false);
                } else {
                    sim_defer(app, APP_SIM_PENDING_VIEW, (Str8) {0}, 0, APP_SIM_LIST);
                }
            }
            app_space_y(app, APP_SPACE_2);
            App_DateTime day = {0};
            Str8 date = app_date_parse_iso(
                            str8_prefix(run->delivered_at, MIN(run->delivered_at.len, 10u)), &day)
                            ? app_date_format_long(frame, day, false)
                            : (Str8) {0};
            Str8 subtitle = str8_fmt(
                frame, "Entregue %s%.*s",
                str8_equal(run->delivered_by, S8("tempo")) ? "pelo tempo, " : "", SIM_S(date));
            // A meta e a espera das correções ficam no resumo, embaixo da nota (o subtítulo as
            // repetia).
            bool compact = app->layout.compact;
            f32 icon = compact ? 24.0f : 30.0f;
            f32 tx = icon + (compact ? 22.0f : 28.0f);
            Str8 note_label = S8("Nota de revisão");
            f32 note_w =
                s->note_key.len > 0
                    ? 26.0f + 12.0f + 8.0f + app_measure(&app->text.button, note_label) + 20.0f
                    : 0.0f;
            f32 limit = note_w > 0.0f ? width - note_w - 24.0f : width;
            u32 lines = sim_page_title_lines(app, run->title, tx, limit);
            f32 height = sim_page_head_height(app, lines);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
            {
                f32 first = sim_page_head_height(app, 1u); // o ícone e o botão na primeira linha
                app_icon(app, app->icons[APP_ICON_CLIPBOARD_LIST], icon, theme->text_muted,
                         icon * 0.5f + 4.0f, first * 0.5f);
                if (s->note_key.len > 0) {
                    Str8 label = note_label;
                    f32 w = note_w;
                    App_Button note = {
                        .kind = APP_BUTTON_SECONDARY,
                        .icon = app->icons[APP_ICON_FILE_LINES],
                        .icon_size = 12.0f,
                        .label = label,
                        .text = &app->text.button,
                        .box = app_place(width - w, (first - 40.0f) * 0.5f, w, 40.0f),
                        .flags = UI_NODE_ABSOLUTE,
                    };
                    note.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                    open_note =
                        app_button(app, sim_id(app, APP_SIM_ID_NOTE, S8("sim-abrir-nota")), &note)
                            .clicked;
                }
                sim_page_title(app, run->title, lines, subtitle, tx, limit);
            }
            app_space_y(app, APP_SPACE_5);
            sim_summary(app, width);
            app_space_y(app, APP_SPACE_4);
            sim_final_sheet(app, width);
            if (s->review.essay_count > 0) {
                app_space_y(app, APP_SPACE_6);
                sim_essays_result(app, width);
            }
            app_space_y(app, APP_SPACE_4);
            sim_areas(app, width);
            app_space_y(app, APP_SPACE_7);
            UI_Id review = ui_id(ui, S8("sim-revisao"));
            s->scroll_review = sim_scroll_anchor(app, review, s->scroll_review);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
            {
                app_anchor_fill(app, APP_ANCHOR_SIM_REVIEW, 0.0f);
                UI_NODE(ui, review, 0,
                        &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
                {
                    quest_section_title(app, 0, APP_ICON_FILE_LINES, S8("Revisão completa"), width);
                    app_divider(app);
                }
                sim_questions(app, &s->review, width, true);
            }
            app_space_y(app, APP_SPACE_7);
        }
    }
    if (open_note) {
        simulados_open_note(app);
    }
}
