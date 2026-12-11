// cronograma_cabecalho.c — o topo da tela Cronograma (docs/design-visual.md, "Cronograma"): o
// cabeçalho (o ladrilho do calendário, "Plano de estudos", a data do dia escolhido e, à direita, o
// andamento do dia com a barra), a faixa com os 7 dias da semana e a nota do dia escrita pelo
// agente. A contagem até a prova fica no menu, sob o edital (app_shell.c), contada de hoje.

// ---- Cabeçalho da tela -------------------------------------------------------------------------

// A data do dia escolhido, inteira: "Sexta-feira, 20 de novembro de 2026"; hoje, "Hoje,
// quinta-feira, 19 de novembro de 2026".
static Str8 crono_header_subtitle(App *app)
{
    Arena *arena = app->frame_arena;
    Str8 date = app_date_format_long(arena, app_date_from_days(app->crono_day), true);
    if (date.len == 0) {
        return date;
    }
    if (app->crono_day == app->today) {
        return str8_fmt(arena, "Hoje, %.*s", (int) date.len, (const char *) date.data);
    }
    return str8_fmt(
        arena, "%c%.*s",
        (char) (date.data[0] >= 'a' && date.data[0] <= 'z' ? date.data[0] - 32 : date.data[0]),
        (int) date.len - 1, (const char *) date.data + 1);
}

// O andamento do dia escolhido à direita, em (x, 0) com `width`: "1 de 3 blocos concluídos" e,
// embaixo, "~1 h 30 min previstos", com a barra (sem o percentual, que dizia o mesmo). No futuro,
// "4 blocos planejados" e a previsão, sem barra.
static void crono_header_progress(App *app, f32 x, f32 width, f32 height)
{
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    Arena *arena = app->frame_arena;
    bool compact = app->layout.compact;
    const Db_CronoDay *day = app_crono_day(app, app->crono_day);
    if (day == nullptr || !day->planned) {
        return;
    }
    Crono_DayCounts counts = crono_day_counts(app, day);
    if (counts.blocks == 0) {
        return;
    }
    bool future = app->crono_day > app->today;
    app_anchor_here(app, APP_ANCHOR_CRONO_PROGRESS, x, 0.0f, width, height);
    f32 top = compact ? 6.0f : 8.0f;
    Str8 head = future ? str8_fmt(arena, "%u %s", counts.blocks,
                                  counts.blocks == 1 ? "bloco planejado" : "blocos planejados")
                       : str8_fmt(arena, "%u de %u %s", counts.done, counts.blocks,
                                  counts.blocks == 1 ? "bloco concluído" : "blocos concluídos");
    app_text_box(app, head, &text->crono_progress, x, top + (compact ? 13.0f : 15.0f), width,
                 UI_ALIGN_START);
    if (counts.minutes > 0) {
        Str8 planned = app_format_minutes(arena, counts.minutes);
        app_text_box(
            app, str8_fmt(arena, "~%.*s previstos", (int) planned.len, (const char *) planned.data),
            &text->block_detail, x, top + (compact ? 31.0f : 36.0f), width, UI_ALIGN_START);
    }
    if (!future) {
        app_progress_bar(app, ui_id(app->ui, S8("progresso-do-dia")), x, height - 10.0f, width,
                         6.0f, app_fraction(counts.done, counts.blocks), theme->accent);
    }
}

// A descrição de um dia da faixa para quem não vê a cor: a data inteira, o andamento e se o agente
// já o preparou ("Quinta-feira, 19 de novembro de 2026 · 1 de 3 blocos concluídos · preparado pelo
// agente").
static Str8 crono_day_description(App *app, i64 day_number)
{
    Arena *arena = app->frame_arena;
    Str8 date = app_date_format_long(arena, app_date_from_days(day_number), true);
    const Db_CronoDay *day = app_crono_day(app, day_number);
    if (day == nullptr || !day->planned || crono_day_replanned(day)) {
        return str8_fmt(arena, "%.*s · sem plano", (int) date.len, (const char *) date.data);
    }
    Crono_DayCounts counts = crono_day_counts(app, day);
    return str8_fmt(arena, "%.*s · %u de %u blocos concluídos%s", (int) date.len,
                    (const char *) date.data, counts.done, counts.blocks,
                    crono_day_prepared(app, day) ? " · preparado pelo agente" : "");
}

static void crono_header(App *app)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    f32 height = compact ? CRONO_HEADER_H_COMPACT : CRONO_HEADER_H;
    f32 tile = compact ? CRONO_HEADER_TILE_SMALL : CRONO_HEADER_TILE;
    f32 progress_width = compact ? CRONO_PROGRESS_W_SMALL : CRONO_PROGRESS_W;
    progress_width = MIN(progress_width, width * 0.34f);
    f32 progress_x = width - progress_width;
    bool back = app->crono_started && app->crono_day != app->today;
    Str8 back_label = compact ? S8("Hoje") : S8("Voltar a hoje");
    f32 back_width = 14.0f + app_measure(&text->button_small, back_label) + 14.0f;
    f32 back_x = progress_x - (compact ? 20.0f : 40.0f) - back_width;
    f32 text_x = tile + (compact ? 14.0f : 18.0f);
    f32 limit = (back ? back_x : progress_x) - (compact ? 16.0f : 32.0f);
    UI_Style header = {.width = ui_fixed(width), .height = ui_fixed(height)};
    UI_NODE(ui, 0, 0, &header)
    {
        f32 tile_y = (height - tile) * 0.5f;
        app_icon_tile(app, app->icons[APP_ICON_CALENDAR_DAYS], 0.0f, tile_y, tile,
                      compact ? 19.0f : 24.0f, theme->text_muted);
        f32 title_base = compact ? 23.0f : 28.0f;
        f32 sub_base = compact ? 43.0f : 52.0f;
        app_heading_box(app, 1, S8("Plano de estudos"), &text->page_title, text_x, title_base,
                        limit - text_x);
        if (app->crono_started) {
            app_text_box(app, crono_header_subtitle(app), &text->page_subtitle, text_x, sub_base,
                         limit - text_x, UI_ALIGN_START);
            crono_header_progress(app, progress_x, progress_width, height);
        }
        if (back) {
            UI_Id id = ui_id(ui, S8("hoje"));
            App_Button button = {
                .kind = APP_BUTTON_SECONDARY,
                .label = back_label,
                .text = &text->button_small,
                .box = app_place(back_x, (height - 34.0f) * 0.5f, back_width, 34.0f),
                .flags = UI_NODE_ABSOLUTE,
                .tip_hint = S8("Esc"),
            };
            button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, id, &button).clicked) {
                crono_go_to(app, app->today, true);
            }
        }
    }
}

// ---- Faixa de 7 dias ---------------------------------------------------------------------------

// O que fica sob a data de um dia na faixa: ✓ (todos os blocos concluídos), a barrinha do andamento
// (algum concluído) ou nada.
typedef enum : u8 {
    CRONO_DAY_MARK_NONE,
    CRONO_DAY_MARK_DONE,
    CRONO_DAY_MARK_PARTIAL,
} Crono_DayMark;

static Crono_DayMark crono_day_mark(App *app, i64 day_number, Crono_DayCounts *counts)
{
    const Db_CronoDay *day = app_crono_day(app, day_number);
    *counts = day != nullptr && day->planned ? crono_day_counts(app, day) : (Crono_DayCounts) {0};
    if (counts->blocks == 0 || day_number > app->today || counts->done == 0) {
        return CRONO_DAY_MARK_NONE;
    }
    return counts->done >= counts->blocks ? CRONO_DAY_MARK_DONE : CRONO_DAY_MARK_PARTIAL;
}

static void crono_strip(App *app, bool animate_week)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    Arena *arena = app->frame_arena;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    f32 height = compact ? CRONO_STRIP_HEIGHT_COMPACT : CRONO_STRIP_HEIGHT;
    f32 arrow_x = compact ? 8.0f : 14.0f;
    f32 cells_x = arrow_x + CRONO_ARROW + 6.0f;
    f32 cell = (width - 2.0f * cells_x) / 7.0f;
    i64 week = app->crono_week;
    i64 selected = app->crono_day - week;
    App_DateTime exam = {0};
    i64 exam_day = app_date_parse_iso(app->cargo.prova_em, &exam) ? app_date_days(exam) : -1;
    f32 label_base = compact ? 23.0f : 29.0f;
    f32 number_base = compact ? 41.0f : 50.0f;
    f32 mark_y = compact ? 53.0f : 66.0f; // centro do ✓ e da barrinha
    UI_Style card = {
        .width = ui_fixed(width),
        .height = ui_fixed(height),
        .background = crono_card_fill(app),
        .border_color = theme->border,
        .border_width = 1.0f,
        .radius = ui_corners_all(CRONO_CARD_RADIUS),
        .backdrop = true,
    };
    UI_NODE(ui, 0, 0, &card)
    {
        app_anchor_here(app, APP_ANCHOR_CRONO_WEEK, 0.0f, 0.0f, width, height);
        // Setas: uma semana para trás e para a frente, mantendo o dia da semana.
        for (u32 side = 0; side < 2; side++) {
            UI_Id id = ui_id(ui, side == 0 ? S8("semana-anterior") : S8("semana-seguinte"));
            UI_Signal signal = ui_signal(ui, id);
            f32 x = side == 0 ? arrow_x : width - arrow_x - CRONO_ARROW;
            UI_Style box = app_place(x, (height - CRONO_ARROW) * 0.5f, CRONO_ARROW, CRONO_ARROW);
            box.radius = ui_corners_all(8.0f);
            box.background = app_veil(app, id, signal.hovered, false);
            Color color = ui_anim_color(ui, id, CRONO_PROP_CHEVRON,
                                        signal.hovered ? theme->text : theme->text_muted,
                                        app_hover_motion(signal.hovered));
            UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE, &box)
            {
                ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                                .name = side == 0 ? S8("Semana anterior")
                                                                  : S8("Semana seguinte")});
                app_icon(app,
                         app->icons[side == 0 ? APP_ICON_CHEVRON_LEFT : APP_ICON_CHEVRON_RIGHT],
                         13.0f, color, CRONO_ARROW * 0.5f, CRONO_ARROW * 0.5f);
            }
            if (signal.clicked) {
                crono_go_to(app, app->crono_day + (side == 0 ? -7 : 7), true);
            }
        }

        // O dia escolhido: o ladrilho da célula inteira, de cima a baixo por dentro da borda, sem
        // cantos, num fundo neutro (escolher não é verde) com o traço de 2 dp embaixo. Desliza
        // (nasce no lugar numa semana nova) e é a parada do Tab da faixa (o anel por dentro).
        UI_Id indicator = ui_id(ui, S8("faixa"));
        app->crono_strip_id = indicator;
        f32 target = cells_x + (f32) selected * cell;
        UI_Id mark_id = ui_id_index(ui, S8("indicador"), (u64) week);
        f32 x = ui_anim_f32(ui, mark_id, APP_PROP_X, target, ui_motion(UI_DURATION_MEDIUM));
        UI_Style mark = app_place(x, 1.0f, cell, height - 2.0f);
        mark.background = app_alpha(theme->overlay, theme->dark ? 0.07f : 0.05f);
        mark.focus_ring = (UI_FocusRing) {.inside = true, .inset = {2.0f, 2.0f, 2.0f, 2.0f}};
        UI_NODE(ui, indicator, UI_NODE_ABSOLUTE | UI_NODE_FOCUSABLE, &mark)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LIST, .name = S8("Dias da semana")});
            app_rect(app, 0.0f, height - 2.0f - 2.0f, cell, 2.0f, theme->text, 0.0f);
        }

        // As células: a semana nova entra como o plano (x ±16 → 0, alfa 0,35 → 1).
        UI_Id cells_id = ui_id_index(ui, S8("semana"), (u64) week);
        f32 v = ui_anim_f32_from(ui, cells_id, APP_PROP_ENTER, animate_week ? 0.0f : 1.0f, 1.0f,
                                 ui_motion(UI_DURATION_MEDIUM));
        UI_Style cells = app_place(0.0f, 0.0f, width, height);
        cells.fade = 0.65f * (1.0f - v);
        cells.translate = (V2) {(f32) app->crono_slide * 16.0f * (1.0f - v), 0.0f};
        UI_NODE(ui, cells_id, UI_NODE_ABSOLUTE, &cells)
        {
            for (u32 i = 0; i < 7; i++) {
                i64 day_number = week + (i64) i;
                App_DateTime date = app_date_from_days(day_number);
                UI_Id id = ui_id_index(ui, S8("dia"), i);
                UI_Signal signal = ui_signal(ui, id);
                bool is_selected = (i64) i == selected;
                bool is_today = day_number == app->today;
                bool is_exam = day_number == exam_day;
                Str8 label = str8_cstr(APP_WEEKDAYS_SHORT[date.weekday]);
                if (label.len > 0 && label.data[0] >= 'a' && label.data[0] <= 'z') {
                    label = str8_fmt(arena, "%c%.*s", (char) (label.data[0] - 32),
                                     (int) label.len - 1, (const char *) label.data + 1);
                }
                if (is_exam) {
                    label = S8("Prova");
                } else if (is_today) {
                    label = S8("Hoje");
                }
                UI_Motion short_motion = ui_motion(UI_DURATION_SHORT);
                bool strong = is_selected || is_today || is_exam;
                // O sálvia é só do "Hoje", escolhido ou não; a data dos dias fortes em `text`. Que
                // o agente já preparou o dia fica na descrição (e ao entrar).
                Color ink = strong ? theme->text : theme->text_muted;
                UI_TextStyle label_style = text->day_label;
                label_style.color = ui_anim_color(ui, id, CRONO_PROP_LABEL,
                                                  is_today ? theme->info : ink, short_motion);
                UI_TextStyle number_style = text->day_number;
                number_style.color = ui_anim_color(ui, id, CRONO_PROP_NUMBER, ink, short_motion);
                f32 cx = cells_x + (f32) i * cell;
                UI_Style box = app_place(cx, 0.0f, cell, height);
                UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE, &box)
                {
                    ui_semantic(ui, &(UI_Semantic) {
                                        .role = UI_ROLE_TAB,
                                        .name = crono_day_description(app, day_number),
                                        .states = is_selected ? (u16) UI_SEM_SELECTED : 0,
                                    });
                    bool hover = signal.hovered && !is_selected;
                    app_rect(app, 0.0f, 1.0f, cell, height - 2.0f, app_veil(app, id, hover, false),
                             0.0f);
                    app_text_box(app, label, &label_style, 0.0f, label_base, cell, UI_ALIGN_CENTER);
                    Str8 number = app_date_format_day(arena, date, true);
                    app_text_box(app, number, &number_style, 0.0f, number_base, cell,
                                 UI_ALIGN_CENTER);
                    // Sob a data: ✓ no dia completo; a barrinha do progresso no andamento (o verde
                    // é o feito: sem nada feito, nada).
                    Crono_DayCounts counts = {0};
                    Crono_DayMark day_mark = crono_day_mark(app, day_number, &counts);
                    if (day_mark == CRONO_DAY_MARK_DONE) {
                        app_icon(app, app->icons[APP_ICON_CIRCLE_CHECK], compact ? 13.0f : 15.0f,
                                 theme->accent, cell * 0.5f, mark_y);
                    } else if (day_mark == CRONO_DAY_MARK_PARTIAL) {
                        f32 bar = compact ? 26.0f : 30.0f;
                        app_progress_bar(app, id, (cell - bar) * 0.5f, mark_y - 1.5f, bar, 3.0f,
                                         app_fraction(counts.done, counts.blocks), theme->accent);
                    }
                }
                if (signal.clicked) {
                    crono_go_to(app, day_number, true);
                }
            }
        }
    }
}

// ---- A nota do dia -----------------------------------------------------------------------------

// Entre a faixa e os blocos: a nota do dia escrita pelo agente (o porquê do dia), se houver, e a
// folga (dia planejado sem blocos).
static void crono_day_note(Crono_Build *b)
{
    App *app = b->app;
    const Db_CronoDay *day = b->day;
    Crono_DayCounts counts = crono_day_counts(app, day);
    if (counts.blocks == 0) {
        crono_empty_rest(b);
        return;
    }
    // A nota de um dia que passou e teve blocos superados fala do plano antigo, que não existe
    // mais, e o passado não se reescreve: a tela não a mostra. Hoje, o agente a reescreve.
    bool stale = b->day_number < app->today && crono_day_superseded(day);
    if (day->note.len > 0 && !stale) { // em markdown (cronograma_nota.c), 2 dp para dentro
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {
                    .width = ui_fixed(b->width),
                    .padding = {.left = 2.0f, .top = 4.0f, .bottom = b->compact ? 16.0f : 20.0f}})
        {
            crono_note_view(app, b->day_number,
                            str8_fmt(app->frame_arena, "dia/%.*s", (int) day->date.len,
                                     (const char *) day->date.data),
                            day->note, b->width - 2.0f);
        }
    }
}
