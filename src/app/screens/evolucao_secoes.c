// evolucao_secoes.c — Evolução: as seções da página, de cima para baixo (docs/design-visual.md,
// "Evolução"): as etapas da preparação; os dois radares (o estudo teórico e o último simulado); a
// consistência; a evolução do acerto por matéria; a atividade de estudo; a nota nos simulados; o
// progresso por disciplina; e as observações do agente. Cada uma é um cartão (evolucao_pecas.c) e
// só lê o retrato (App_Evolucao.source).

// A cor de uma matéria (a do edital, pela ordem na prova); sem a matéria, a de apoio.
static Color evo_materia_color(App *app, Str8 key)
{
    i32 mi = app_materia_of(app, key);
    return mi >= 0 ? app->theme->subjects[app->materias[mi].color % APP_SUBJECT_COLOR_COUNT]
                   : app->theme->info;
}

// ---- Etapas da preparação ----------------------------------------------------------------------

// A trilha das etapas reais (evo_trail): o ladrilho de cada uma (a atual com a borda), a linha com
// os nós (✓ nas feitas, o anel com o miolo na atual), o nome embaixo e, com o plano de etapas, os
// dias de cada etapa entre parênteses e, sobre cada ligação ainda não alcançada, os dias que faltam
// para a etapa seguinte, com a linha enchendo como uma carga até ela.
static void evolucao_stages(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    Evo_Trail trail = evo_trail(e, app->today);
    bool now_valid = trail.current >= 0 && trail.current < (i32) trail.count;
    f32 inner = app_panel_inner(width);
    Str8 subtitle = S8("Etapas ainda não definidas pelo agente");
    if (now_valid) {
        subtitle = str8_fmt(frame, "Etapa atual: %s", EVO_STAGES[trail.stage[trail.current]].label);
    } else if (trail.planned && trail.current < 0) {
        App_DateTime first = app_date_from_days(trail.start[0]);
        subtitle = str8_fmt(frame, "As etapas começam em %02d/%02d", first.day, first.month);
    } else if (trail.planned) {
        subtitle = S8("Todas as etapas cumpridas");
    }
    // A prova: quantos dias faltam, "a prova é hoje" e, depois dela, a data ("0 dias até a prova",
    // e depois nada).
    i64 exam = evo_day(e->exam_date);
    if (exam >= 0) {
        Str8 when = exam > app->today
                        ? str8_fmt(frame, "%lld %s até a prova", (long long) (exam - app->today),
                                   exam - app->today == 1 ? "dia" : "dias")
                    : exam == app->today ? S8("a prova é hoje")
                                         : str8_fmt(frame, "prova em %.*s/%.*s/%.*s", 2,
                                                    (const char *) e->exam_date.data + 8, 2,
                                                    (const char *) e->exam_date.data + 5, 4,
                                                    (const char *) e->exam_date.data);
        subtitle = str8_fmt(frame, "%.*s · %.*s", (int) subtitle.len, (const char *) subtitle.data,
                            (int) when.len, (const char *) when.data);
    }
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(APP_PANEL_HEAD)})
        {
            app_panel_head(app, APP_ICON_FLAG_CHECKERED, theme->text_muted,
                           S8("Etapas da preparação"), (Str8) {0}, subtitle, inner);
        }
        app_space_y(app, 20.0f);
        constexpr f32 TILE = 48.0f;
        constexpr f32 NODE = 22.0f;
        constexpr f32 LINE_Y = TILE + 32.0f;
        constexpr f32 ROW = 18.0f;
        Color surface = app_panel_surface(app);
        // Os nomes quebram pela largura da coluna, em até três linhas medidas; com o plano, os dias
        // da etapa vêm na linha de baixo.
        f32 col = inner / (f32) trail.count;
        UI_TextStyle label_style = app_text_style(app->fonts.semibold, APP_TYPE_BODY, theme->text);
        UI_TextStyle days_style =
            app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        u32 most = 1;
        for (u32 i = 0; i < trail.count; i++) {
            most =
                MAX(most, app_wrap_count(&label_style, str8_cstr(EVO_STAGES[trail.stage[i]].label),
                                         col - 8.0f, 3u));
        }
        f32 H = LINE_Y + 34.0f + ROW * (f32) (most - 1u) + (trail.planned ? ROW : 0.0f) + 8.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(H)})
        {
            // As ligações: o trilho apagado e, por cima, o quanto já andou; sobre a que ainda não
            // chegou, os dias que faltam para a etapa seguinte.
            Color rail = app_alpha(theme->overlay, theme->dark ? 0.16f : 0.14f);
            for (u32 i = 0; i + 1 < trail.count; i++) {
                f32 x0 = col * ((f32) i + 0.5f);
                f32 x1 = col * ((f32) i + 1.5f);
                app_rect(app, x0, LINE_Y - 1.5f, x1 - x0, 3.0f, rail, 1.5f);
                f32 run = (x1 - x0) * CLAMP(trail.fill[i], 0.0f, 1.0f);
                if (run > 0.5f) {
                    app_rect(app, x0, LINE_Y - 1.5f, run, 3.0f, theme->accent, 1.5f);
                }
                if (trail.planned && trail.left[i] > 0) {
                    Str8 left = trail.left[i] == 1 ? S8("falta 1 dia")
                                                   : str8_fmt(frame, "faltam %lld dias",
                                                              (long long) trail.left[i]);
                    UI_TextStyle note = days_style;
                    note.color = (i32) i == trail.current ? theme->text : theme->text_muted;
                    app_text_box(app, left, &note, x0 + NODE * 0.5f, LINE_Y - 24.0f, x1 - x0 - NODE,
                                 UI_ALIGN_CENTER);
                }
            }
            for (u32 i = 0; i < trail.count; i++) {
                bool done = (i32) i < trail.current;
                bool now = (i32) i == trail.current;
                const Evo_Stage *stage = &EVO_STAGES[trail.stage[i]];
                f32 cx = col * ((f32) i + 0.5f);
                f32 tx = cx - TILE * 0.5f;
                // A etapa atual neutra e destacada pelo contraste (o ladrilho com a borda e o nó em
                // anel, sem os halos); as anteriores com o ✓ verde no traço (o verde é só do
                // feito).
                Color fill = now ? app_alpha(theme->overlay, theme->dark ? 0.09f : 0.08f)
                                 : app_alpha(theme->overlay, theme->dark ? 0.05f : 0.045f);
                Color border =
                    now ? theme->text : app_alpha(theme->overlay, theme->dark ? 0.14f : 0.16f);
                app_outline_rect(app, tx, 0.0f, TILE, TILE, fill, border, 13.0f);
                Color ink = now ? theme->text : theme->text_muted;
                app_icon(app, app->icons[stage->icon], 19.0f, ink, cx, TILE * 0.5f);
                f32 ny = LINE_Y - NODE * 0.5f;
                if (done) {
                    app_rect(app, cx - NODE * 0.5f, ny, NODE, NODE, theme->accent, NODE * 0.5f);
                    app_icon(app, app->icons[APP_ICON_CHECK], 10.0f, theme->on_accent, cx, LINE_Y);
                } else if (now) {
                    app_rect(app, cx - NODE * 0.5f, ny, NODE, NODE, theme->text, NODE * 0.5f);
                    app_rect(app, cx - NODE * 0.5f + 3.0f, ny + 3.0f, NODE - 6.0f, NODE - 6.0f,
                             surface, NODE * 0.5f - 3.0f);
                    app_rect(app, cx - 4.5f, LINE_Y - 4.5f, 9.0f, 9.0f, theme->text, 4.5f);
                } else {
                    app_rect(app, cx - NODE * 0.5f, ny, NODE, NODE,
                             app_alpha(theme->overlay, theme->dark ? 0.30f : 0.28f), NODE * 0.5f);
                    app_rect(app, cx - NODE * 0.5f + 2.5f, ny + 2.5f, NODE - 5.0f, NODE - 5.0f,
                             surface, NODE * 0.5f - 2.5f);
                }
                UI_TextStyle label = label_style;
                label.color = done || now ? theme->text : theme->text_muted;
                App_Lines lines = app_wrap(&label, str8_cstr(stage->label), col - 8.0f);
                u32 shown = MIN(lines.count, 3u);
                for (u32 l = 0; l < shown; l++) {
                    app_text_box(app, lines.line[l], &label, cx - col * 0.5f + 4.0f,
                                 LINE_Y + 34.0f + ROW * (f32) l, col - 8.0f, UI_ALIGN_CENTER);
                }
                if (trail.planned) {
                    Str8 days = trail.days[i] == 1 ? S8("(1 dia)")
                                                   : str8_fmt(frame, "(%u dias)", trail.days[i]);
                    app_text_box(app, days, &days_style, cx - col * 0.5f + 4.0f,
                                 LINE_Y + 34.0f + ROW * (f32) shown, col - 8.0f, UI_ALIGN_CENTER);
                }
            }
        }
    }
}

// ---- Radares -----------------------------------------------------------------------------------

// Um radar no painel, sempre no tamanho inteiro: sem amostra, os eixos com "—" e o ponto no centro
// (os dois radares lado a lado ficam iguais, com ou sem dados).
static void evo_radar_card(App *app, UI_Id id, App_IconId icon, Str8 title, Str8 subtitle,
                           const Evo_Radar *radar, f32 width)
{
    UI_State *ui = app->ui;
    f32 inner = app_panel_inner(width);
    constexpr f32 H = 360.0f;
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(APP_PANEL_HEAD)})
        {
            app_panel_head(app, icon, app->theme->text_muted, title, (Str8) {0}, subtitle, inner);
        }
        app_space_y(app, 8.0f);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(H)})
        {
            app_canvas(app, id, evo_radar_hash(radar), 0.0f, 0.0f, inner, H, evo_radar_paint,
                       radar);
        }
    }
}

// Lado a lado (embaixo um do outro na coluna estreita): a completude do estudo teórico por matéria
// (tópicos concluídos sobre os do edital) e o acerto por matéria no último simulado entregue.
static void evolucao_radars(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    Evo_Radar *theory = PUSH_STRUCT(frame, Evo_Radar);
    Evo_Radar *exam = PUSH_STRUCT(frame, Evo_Radar);
    u32 n = MIN(e->materia_count, EVO_RADAR_MAX);
    theory->count = n;
    exam->count = n;
    theory->color = app->theme->info; // a série quantitativa: o sálvia
    exam->color = theory->color;
    for (u32 i = 0; i < n; i++) {
        const Db_EvoMateria *m = &e->materias[i];
        theory->names[i] = m->name;
        exam->names[i] = m->name;
        theory->values[i] = m->topics > 0 ? 100.0 * (f64) m->done / (f64) m->topics : 0.0;
        theory->missing |= m->topics == 0 ? (u64) 1 << i : 0u;
        exam->values[i] =
            m->sim_total > 0 ? 100.0 * (f64) m->sim_correct / (f64) m->sim_total : 0.0;
        exam->missing |= m->sim_total == 0 ? (u64) 1 << i : 0u;
    }
    bool side = width >= 1080.0f;
    f32 card_w = side ? floorf((width - EVO_GAP) * 0.5f) : width;
    Str8 exam_sub = S8("Taxa de acerto por disciplina · nenhum simulado entregue ainda");
    if (e->simulado.has) {
        exam_sub = str8_fmt(frame, "Taxa de acerto por disciplina · %.*s, %.*s",
                            (int) e->simulado.title.len, (const char *) e->simulado.title.data,
                            (int) evo_day_month(frame, e->simulado.date).len,
                            (const char *) evo_day_month(frame, e->simulado.date).data);
    }
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = side ? UI_DIRECTION_ROW : UI_DIRECTION_COLUMN,
                         .gap = EVO_GAP})
    {
        evo_radar_card(app, ui_id(ui, S8("evo-radar-teoria")), APP_ICON_BOOK_OPEN,
                       S8("Estudo teórico"), S8("Taxa de completude por disciplina"), theory,
                       card_w);
        evo_radar_card(app, ui_id(ui, S8("evo-radar-simulado")), APP_ICON_BULLSEYE,
                       S8("Desempenho no último simulado"), exam_sub, exam, card_w);
    }
}

// ---- Consistência ------------------------------------------------------------------------------

// A cor de um nível: o vazio quase invisível e o sálvia subindo até o cheio (a quantidade é sálvia;
// o verde é só do feito).
static Color evo_heat_color(const App_Theme *t, u8 level)
{
    static const f32 alphas[5] = {0.0f, 0.24f, 0.46f, 0.72f, 1.0f};
    return level == 0 ? app_alpha(t->overlay, t->dark ? 0.065f : 0.07f)
                      : app_alpha(t->info, alphas[MIN(level, 4)]);
}

static const char *const EVO_MONTHS[12] = {"jan", "fev", "mar", "abr", "mai", "jun",
                                           "jul", "ago", "set", "out", "nov", "dez"};

// A dica de um dia do calendário: a data e o que houve (plano, foco, questões).
static void evo_heat_tip(App *app, const Evo_HeatDay *d, f32 x, f32 y, f32 limit)
{
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    App_DateTime date = app_date_from_days(d->day);
    Str8 lines[4];
    u32 count = 0;
    lines[count++] = app_date_format_long(frame, date, false);
    if (d->future) {
        lines[count++] = S8("Ainda não chegou");
    } else if (d->before && d->data == nullptr) {
        lines[count++] = S8("Antes da preparação");
    } else if (d->data == nullptr) {
        lines[count++] = S8("Fora do plano");
    } else {
        const Db_EvoDay *data = d->data;
        lines[count++] = data->blocks > 0 ? str8_fmt(frame, "Plano: %u de %u blocos",
                                                     data->blocks_done, data->blocks)
                                          : S8("Sem plano neste dia");
        lines[count++] =
            str8_fmt(frame, "Estudo: %.*s", (int) evo_hours_text(frame, data->study_seconds).len,
                     (const char *) evo_hours_text(frame, data->study_seconds).data);
        lines[count++] =
            app_format_count(frame, data->questions_done, "questão feita", "questões feitas");
    }
    UI_TextStyle head = app_text_style(app->fonts.semibold, 13.5f, theme->tip_text);
    UI_TextStyle row = app_text_style(app->fonts.regular, 13.0f, theme->tip_text);
    f32 w = app_measure(&head, lines[0]);
    for (u32 i = 1; i < count; i++) {
        w = MAX(w, app_measure(&row, lines[i]));
    }
    w += 28.0f;
    f32 h = 16.0f + 22.0f * (f32) count;
    UI_Style tip = app_place(MIN(x, limit - w), y, w, h);
    tip.background = theme->tip_bg;
    tip.border_color = theme->tip_border;
    tip.border_width = color_a(theme->tip_border) > 0 ? 1.0f : 0.0f;
    tip.radius = ui_corners_all(10.0f);
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &tip)
    {
        for (u32 i = 0; i < count; i++) {
            app_text_fit(app, lines[i], i == 0 ? &head : &row, 14.0f, 24.0f + 22.0f * (f32) i);
        }
    }
}

// O mês que começa na coluna `w` do calendário (1 a 12; 0 = nenhum): o do dia 1 que cai nela. A
// primeira coluna leva o mês do domingo dela, a menos que outro comece nas `ahead` seguintes (o
// rótulo do primeiro espremeria o dele).
static i32 evo_month_at(const Evo_Heat *heat, u32 w, u32 ahead)
{
    App_DateTime monday = app_date_from_days(heat->first + (i64) w * 7);
    App_DateTime sunday = app_date_from_days(heat->first + (i64) w * 7 + 6);
    if (monday.day == 1) {
        return monday.month;
    }
    if (sunday.month != monday.month) {
        return sunday.month;
    }
    if (w > 0) {
        return 0;
    }
    for (u32 next = 1; next <= ahead && next < heat->weeks; next++) {
        if (evo_month_at(heat, next, 0) != 0) {
            return 0;
        }
    }
    return sunday.month;
}

// O calendário da preparação inteira, uma coluna por semana (segunda a domingo), um quadrado por
// dia na cor do quanto se estudou; as semanas que sobram na largura vêm antes da preparação, mais
// apagadas. À direita, a sequência atual, a maior e os dias com o plano cumprido; embaixo, a
// escala. A dica do ponteiro diz o que houve no dia.
static void evolucao_consistency(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    f32 inner = app_panel_inner(width);
    constexpr f32 LABEL_W = 36.0f;
    constexpr f32 MONTH_H = 24.0f;
    f32 stats_w = inner >= 900.0f ? 200.0f : 0.0f;
    f32 grid_w = inner - LABEL_W - (stats_w > 0.0f ? stats_w + 36.0f : 0.0f);
    // Quadrados de 24 (vão de 5) enchem a largura: as semanas que cabem viram colunas (as que a
    // preparação não usa vêm antes dela); a preparação mais longa encolhe os quadrados.
    u32 columns = (u32) CLAMP(floorf((grid_w + 5.0f) / 29.0f), 1.0f, (f32) EVO_HEAT_WEEKS);
    Evo_Heat *heat = PUSH_STRUCT(frame, Evo_Heat);
    evo_heat_build(&app->evolucao.source, app->today, columns, heat);
    f32 step_x = grid_w / (f32) MAX(heat->weeks, 1u);
    f32 gap = MIN(5.0f, floorf(step_x * 0.18f));
    f32 cell_w = CLAMP(floorf(step_x - gap), 1.0f, 32.0f);
    f32 cell_h = cell_w;
    step_x = cell_w + gap;
    f32 step_y = cell_h + gap;
    f32 body_h = MONTH_H + 7.0f * step_y;
    // O calendário (os dias da semana e as colunas) centrado no espaço que sobra dos números.
    f32 ox = MAX(0.0f, floorf((grid_w - (f32) heat->weeks * step_x + gap) * 0.5f));
    f32 gx = ox + LABEL_W;
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(APP_PANEL_HEAD)})
        {
            // Desde quando: as semanas antes dela, mais apagadas, não são meses sem estudo.
            Str8 since = app->evolucao.source.preparation_first;
            Str8 subtitle =
                since.len == 10
                    ? str8_fmt(frame, "Frequência de estudo desde %.*s/%.*s/%.*s", 2,
                               (const char *) since.data + 8, 2, (const char *) since.data + 5, 4,
                               (const char *) since.data)
                    : S8("Frequência de estudo ao longo da preparação");
            app_panel_head(app, APP_ICON_FIRE, theme->text_muted, S8("Consistência"), (Str8) {0},
                           subtitle, inner);
        }
        evo_rule(app, 16.0f, 16.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(MAX(body_h, 180.0f))})
        {
            UI_TextStyle muted =
                app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_muted);
            static const char *const days[7] = {"seg", "ter", "qua", "qui", "sex", "sáb", "dom"};
            for (u32 r = 0; r < 7; r++) {
                app_text_fit(app, str8_cstr(days[r]), &muted, ox,
                             app_baseline_center(app, MONTH_H + (f32) r * step_y, cell_h, &muted));
            }
            f32 last_month_x = -100.0f;
            for (u32 w = 0; w < heat->weeks; w++) {
                f32 x = gx + (f32) w * step_x;
                // O mês entra na semana em que ele começa, com 36 dp até o rótulo anterior.
                i32 month = evo_month_at(heat, w, (u32) ceilf(36.0f / step_x));
                if (month > 0 && x - last_month_x >= 36.0f) {
                    app_text_fit(app, str8_cstr(EVO_MONTHS[(month - 1) % 12]), &muted, x, 14.0f);
                    last_month_x = x;
                }
                for (u32 r = 0; r < 7; r++) {
                    const Evo_HeatDay *d = &heat->days[w * 7u + r];
                    f32 y = MONTH_H + (f32) r * step_y;
                    f32 radius = MIN(5.0f, cell_h * 0.22f);
                    if (d->future) {
                        app_outline_rect(app, x, y, cell_w, cell_h, 0,
                                         app_alpha(theme->overlay, theme->dark ? 0.09f : 0.10f),
                                         radius);
                    } else {
                        Color fill = evo_heat_color(theme, d->level);
                        app_rect(app, x, y, cell_w, cell_h,
                                 d->before && d->level == 0 ? app_alpha(fill, 0.5f) : fill, radius);
                    }
                    if (d->day == app->today) {
                        app_outline_rect(app, x - 2.0f, y - 2.0f, cell_w + 4.0f, cell_h + 4.0f, 0,
                                         theme->text, radius + 2.0f);
                    }
                }
            }
            // A dica: o dia sob o ponteiro, ou o escolhido pelo teclado (o calendário é uma parada
            // do Tab; ←/→ andam por semanas, ↑/↓ por dias, Home e End vão às pontas; o leitor de
            // tela recebe o dia).
            UI_Id grid_id = ui_id(ui, S8("evo-consistencia"));
            u32 cells = heat->weeks * 7u;
            u32 cell = 0;
            if (app->evolucao.heat_pick > 0 && app->evolucao.heat_pick <= cells) {
                cell = app->evolucao.heat_pick - 1u;
            } else {
                for (u32 c = 0; c < cells; c++) {
                    cell = heat->days[c].day == app->today ? c : cell;
                }
            }
            if (cells > 0) {
                if (ui_key_take(ui, grid_id, KEY_RIGHT, 0) && cell + 7u < cells) {
                    cell += 7u;
                }
                if (ui_key_take(ui, grid_id, KEY_LEFT, 0) && cell >= 7u) {
                    cell -= 7u;
                }
                if (ui_key_take(ui, grid_id, KEY_DOWN, 0) && cell % 7u < 6u) {
                    cell += 1u;
                }
                if (ui_key_take(ui, grid_id, KEY_UP, 0) && cell % 7u > 0u) {
                    cell -= 1u;
                }
                if (ui_key_take(ui, grid_id, KEY_HOME, 0)) {
                    cell = 0;
                }
                if (ui_key_take(ui, grid_id, KEY_END, 0)) {
                    cell = cells - 1u;
                }
                app->evolucao.heat_pick = cell + 1u;
            }
            u32 *pick = &cell;
            UI_Style hit = app_place(gx, MONTH_H, (f32) heat->weeks * step_x, 7.0f * step_y);
            hit.radius = ui_corners_all(4.0f);
            UI_NODE(ui, grid_id,
                    UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW | UI_NODE_FOCUSABLE |
                        UI_NODE_HOME_END,
                    &hit)
            {
                Str8 day = cells > 0 ? app_date_format_long(
                                           frame, app_date_from_days(heat->days[*pick].day), false)
                                     : S8("Sem dias");
                ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_IMAGE,
                                                .name = S8("Calendário da consistência"),
                                                .value = day});
            }
            Rect rect = ui_rect(ui, grid_id);
            UI_Signal grid = ui_signal(ui, grid_id);
            if (!grid.hovered && grid.focus_visible && ui_focus_id(ui) == grid_id && cells > 0) {
                u32 w = *pick / 7u;
                u32 r = *pick % 7u;
                f32 cx = gx + (f32) w * step_x;
                app_outline_rect(app, cx - 2.0f, MONTH_H + (f32) r * step_y - 2.0f, cell_w + 4.0f,
                                 cell_h + 4.0f, 0, theme->info, MIN(5.0f, cell_h * 0.22f) + 2.0f);
                evo_heat_tip(app, &heat->days[*pick], cx + cell_w + 10.0f,
                             MONTH_H + (f32) r * step_y, inner - stats_w);
            } else if (grid.hovered && !rect_is_empty(rect)) {
                f32 mx = (app->mouse.x - rect.x0) / app->scale;
                f32 my = (app->mouse.y - rect.y0) / app->scale;
                i32 w = (i32) floorf(mx / step_x);
                i32 r = (i32) floorf(my / step_y);
                if (w >= 0 && w < (i32) heat->weeks && r >= 0 && r < 7) {
                    f32 cx = gx + (f32) w * step_x;
                    evo_heat_tip(app, &heat->days[w * 7 + r], cx + cell_w + 10.0f,
                                 MONTH_H + (f32) r * step_y, inner - stats_w);
                }
            }
            if (stats_w > 0.0f) {
                f32 sx = inner - stats_w;
                app_rect(app, sx - 18.0f, MONTH_H - 8.0f, 1.0f, 7.0f * step_y + 8.0f,
                         theme->divider, 0.0f);
                UI_TextStyle label = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text);
                UI_TextStyle big =
                    app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
                UI_TextStyle plain = big;
                plain.color = theme->text;
                f32 block = (7.0f * step_y) / 3.0f;
                Str8 values[3] = {app_format_count(frame, heat->streak, "dia", "dias"),
                                  app_format_count(frame, heat->best, "dia", "dias"),
                                  str8_fmt(frame, "%u de %u", heat->done_days, heat->planned_days)};
                Str8 labels[3] = {S8("Sequência atual"), S8("Maior sequência"),
                                  S8("dias cumpridos")};
                for (u32 i = 0; i < 3; i++) {
                    f32 top = MONTH_H + block * (f32) i;
                    if (i > 0) {
                        app_rect(app, sx, top, stats_w, 1.0f, theme->divider, 0.0f);
                    }
                    if (i < 2) {
                        app_text_fit(app, labels[i], &label, sx, top + block * 0.5f - 4.0f);
                        app_text_fit(app, values[i], &big, sx, top + block * 0.5f + 22.0f);
                    } else {
                        app_text_fit(app, values[i], &plain, sx, top + block * 0.5f + 3.0f);
                        UI_TextStyle sub = label;
                        sub.color = theme->text_muted;
                        app_text_fit(app, labels[i], &sub, sx, top + block * 0.5f + 21.0f);
                    }
                }
            }
        }
        if (stats_w == 0.0f) {
            // No estreito, os três números embaixo do calendário, lado a lado (eles sumiam).
            Str8 values[3] = {app_format_count(frame, heat->streak, "dia", "dias"),
                              app_format_count(frame, heat->best, "dia", "dias"),
                              str8_fmt(frame, "%u de %u", heat->done_days, heat->planned_days)};
            Str8 labels[3] = {S8("Sequência atual"), S8("Maior sequência"), S8("Dias cumpridos")};
            evo_rule(app, 14.0f, 12.0f);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(48.0f)})
            {
                UI_TextStyle label =
                    app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
                UI_TextStyle big =
                    app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
                f32 cell = inner / 3.0f;
                for (u32 i = 0; i < 3; i++) {
                    app_text_box(app, labels[i], &label, cell * (f32) i, 14.0f, cell - 12.0f,
                                 UI_ALIGN_START);
                    app_text_box(app, values[i], &big, cell * (f32) i, 40.0f, cell - 12.0f,
                                 UI_ALIGN_START);
                }
            }
        }
        evo_rule(app, 14.0f, 12.0f);
        // A legenda e o que os tons querem dizer (a personalização: o agente ajusta o limiar à
        // rotina do dono): ao lado quando cabe, embaixo quando não (a frase sumia, e "menos → mais"
        // não dizia que o plano conta).
        UI_TextStyle muted =
            app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_muted);
        f32 legend_w = app_measure(&muted, S8("menos")) + 10.0f + 5.0f * 21.0f + 6.0f +
                       app_measure(&muted, S8("mais"));
        i64 full = app->evolucao.source.full_seconds;
        Str8 hint = {0};
        if (full > 0) { // sem limiar, nada a dizer (nunca "0 horas")
            Str8 hours = full % 3600 == 0 ? str8_fmt(frame, "%lld %s", (long long) (full / 3600),
                                                     full == 3600 ? "hora" : "horas")
                                          : app_format_spent(frame, full);
            hint = str8_fmt(frame,
                            "Os tons combinam o tempo de estudo e o plano cumprido; o mais forte é "
                            "o plano cumprido com %.*s de estudo ou mais.",
                            (int) hours.len, (const char *) hours.data);
        }
        bool beside = hint.len > 0 && inner - app_measure(&muted, hint) >= legend_w + 32.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(22.0f)})
        {
            f32 base = app_baseline_center(app, 0.0f, 22.0f, &muted);
            app_text_fit(app, S8("menos"), &muted, 0.0f, base);
            f32 x = app_measure(&muted, S8("menos")) + 10.0f;
            for (u8 level = 0; level <= 4; level++) {
                app_rect(app, x, 3.0f, 16.0f, 16.0f, evo_heat_color(theme, level), 4.0f);
                x += 21.0f;
            }
            app_text_fit(app, S8("mais"), &muted, x + 6.0f, base);
            if (beside) {
                app_text_fit(app, hint, &muted, inner - app_measure(&muted, hint), base);
            }
        }
        if (hint.len > 0 && !beside) {
            app_space_y(app, 8.0f);
            UI_TextStyle wrapped = muted;
            wrapped.wrap = UI_WRAP_WORDS;
            wrapped.ellipsis = false;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
            {
                ui_text(ui, hint, &wrapped);
            }
        }
    }
}

// ---- Os gráficos de linha ----------------------------------------------------------------------

// ---- A escala de tempo ------------------------------------------------------------------------

typedef enum : u8 {
    EVO_GRAIN_DAY,
    EVO_GRAIN_WEEK,
    EVO_GRAIN_MONTH,
} Evo_Grain;

// A escala de tempo de um gráfico pelo tamanho da preparação (do primeiro dia a hoje): por dia até
// 6 semanas (só onde um dia sozinho diz algo: `daily`), por semana até 26 semanas e por mês depois.
// A preparação que cresce passa de uma escala à outra sozinha.
static Evo_Grain evo_grain(const Db_Evolution *e, i64 today, bool daily)
{
    i64 first = evo_day(e->preparation_first);
    i64 span = first >= 0 && first <= today ? today - first + 1 : 1;
    if (daily && span <= (i64) 6 * 7) {
        return EVO_GRAIN_DAY;
    }
    return span <= (i64) 26 * 7 ? EVO_GRAIN_WEEK : EVO_GRAIN_MONTH;
}

// "por dia", "por semana", "por mês".
static Str8 evo_grain_word(Evo_Grain grain)
{
    return grain == EVO_GRAIN_DAY    ? S8("por dia")
           : grain == EVO_GRAIN_WEEK ? S8("por semana")
                                     : S8("por mês");
}

// O começo do período de `day`: o próprio dia, a segunda-feira ou o dia 1 do mês.
static i64 evo_period_start(Evo_Grain grain, i64 day)
{
    if (grain == EVO_GRAIN_WEEK) {
        return evo_monday(day);
    }
    if (grain == EVO_GRAIN_MONTH) {
        return day - (i64) (app_date_from_days(day).day - 1);
    }
    return day;
}

// O começo do período seguinte ao que começa em `start` (do dia 1, 31 dias caem sempre no mês
// seguinte).
static i64 evo_period_next(Evo_Grain grain, i64 start)
{
    return grain == EVO_GRAIN_DAY    ? start + 1
           : grain == EVO_GRAIN_WEEK ? start + 7
                                     : evo_period_start(EVO_GRAIN_MONTH, start + 31);
}

// Os períodos de um gráfico, do que contém `first` ao que contém `last`, todos (a linha não pula
// período); no máximo os EVO_LINE_MAX mais recentes.
typedef struct Evo_Periods {
    Evo_Grain grain;
    u32 count;
    i64 start[EVO_LINE_MAX];
} Evo_Periods;

static void evo_periods(Evo_Periods *p, Evo_Grain grain, i64 first, i64 last)
{
    *p = (Evo_Periods) {.grain = grain};
    i64 end = evo_period_start(grain, last);
    u32 total = 0;
    for (i64 at = evo_period_start(grain, first); at <= end; at = evo_period_next(grain, at)) {
        total++;
    }
    u32 skip = total > EVO_LINE_MAX ? total - EVO_LINE_MAX : 0u;
    u32 i = 0;
    for (i64 at = evo_period_start(grain, first); at <= end; at = evo_period_next(grain, at)) {
        if (i++ >= skip) {
            p->start[p->count++] = at;
        }
    }
}

// O índice do período que contém `day`; UINT32_MAX fora deles.
static u32 evo_period_of(const Evo_Periods *p, i64 day)
{
    i64 start = evo_period_start(p->grain, day);
    for (u32 i = 0; i < p->count; i++) {
        if (p->start[i] == start) {
            return i;
        }
    }
    return UINT32_MAX;
}

// Os rótulos do eixo x: por dia "26/11" e o dia da semana ("hoje" no de hoje); por semana "Sem 7"
// (contada da primeira da preparação) e a segunda-feira; por mês "nov" e o ano. O período de hoje
// ainda corre ("em curso"): os números dele são parciais. `thursday`: os períodos somam semanas
// pela quinta-feira (o acerto): o mês em curso é o da quinta desta semana (na segunda 30/11, a
// semana já é de dezembro).
static void evo_period_labels(App *app, const Evo_Periods *p, Evo_Lines *l, bool thursday)
{
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    i64 prep = evo_day(e->preparation_first);
    i64 base = prep >= 0 ? evo_monday(prep) : -1;
    i64 now = evo_period_start(p->grain, thursday ? evo_monday(app->today) + 3 : app->today);
    l->count = p->count;
    l->open_last = p->count > 0 && p->start[p->count - 1u] == now;
    for (u32 i = 0; i < p->count; i++) {
        i64 start = p->start[i];
        App_DateTime date = app_date_from_days(start);
        switch (p->grain) {
        case EVO_GRAIN_DAY:
            l->top[i] = str8_fmt(frame, "%02d/%02d", date.day, date.month);
            l->bottom[i] = start == now ? S8("hoje") : str8_cstr(APP_WEEKDAYS_SHORT[date.weekday]);
            break;
        case EVO_GRAIN_WEEK: {
            i64 number = base >= 0 && start >= base ? (start - base) / 7 + 1 : (i64) i + 1;
            l->top[i] = str8_fmt(frame, "Sem %lld", (long long) number);
            l->bottom[i] =
                start == now ? S8("em curso") : str8_fmt(frame, "%02d/%02d", date.day, date.month);
            break;
        }
        case EVO_GRAIN_MONTH:
            l->top[i] = str8_cstr(APP_MONTHS_SHORT[date.month - 1]);
            l->bottom[i] = start == now ? S8("em curso") : str8_fmt(frame, "%d", date.year);
            break;
        }
    }
}

// A legenda de um gráfico de linhas em `columns` colunas, a partir de (x, y): um item por série,
// que a liga e desliga (as chaves dos itens saem de `key`).
static void evo_legend_block(App *app, u32 chart, Str8 key, const Evo_Lines *l, f32 x, f32 y,
                             u32 columns)
{
    App_EvoChart *st = &app->evolucao.charts[chart];
    f32 col_w[4] = {0};
    UI_TextStyle style = app_text_style(app->fonts.regular, 13.0f, app->theme->text);
    for (u32 s = 0; s < l->series_count; s++) {
        col_w[s % columns] =
            MAX(col_w[s % columns], 26.0f + app_measure(&style, l->series[s].name));
    }
    for (u32 s = 0; s < l->series_count; s++) {
        f32 cx = x;
        for (u32 c = 0; c < s % columns; c++) {
            cx += col_w[c] + 28.0f;
        }
        u32 row = s / columns;
        if (evo_legend_item(app, ui_id_index(app->ui, key, s), l->series[s].color,
                            l->series[s].name, l->shown[s], cx,
                            y + EVO_LEGEND_ROW * 0.5f + EVO_LEGEND_ROW * (f32) row)) {
            st->hidden ^= 1u << s;
            app_request_frame(app);
        }
    }
}

static f32 evo_legend_width(App *app, const Evo_Lines *l, u32 columns)
{
    f32 col_w[4] = {0};
    UI_TextStyle style = app_text_style(app->fonts.regular, 13.0f, app->theme->text);
    for (u32 s = 0; s < l->series_count; s++) {
        col_w[s % columns] =
            MAX(col_w[s % columns], 26.0f + app_measure(&style, l->series[s].name));
    }
    f32 w = 0.0f;
    for (u32 c = 0; c < columns; c++) {
        w += col_w[c] + (c > 0 ? 28.0f : 0.0f);
    }
    return w;
}

// O cabeçalho de um cartão de linhas: o título (com o trecho verde) e a legenda que liga e desliga
// as séries, à direita quando cabe, embaixo quando não.
static void evo_lines_head(App *app, u32 chart, Str8 key, const Evo_Lines *l, App_IconId icon,
                           Str8 title, Str8 accent, Str8 subtitle, f32 inner, u32 columns)
{
    f32 legend_w = evo_legend_width(app, l, columns);
    u32 legend_rows = (l->series_count + columns - 1u) / columns;
    bool beside = inner - app_panel_head_width(app, title, accent, subtitle) - 32.0f >= legend_w;
    f32 head_h = beside ? MAX(APP_PANEL_HEAD, EVO_LEGEND_ROW * (f32) legend_rows)
                        : APP_PANEL_HEAD + 12.0f + EVO_LEGEND_ROW * (f32) legend_rows;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(head_h)})
    {
        UI_Style head = app_place(0.0f, 0.0f, inner, APP_PANEL_HEAD);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &head)
        {
            app_panel_head(app, icon, app->theme->text_muted, title, accent, subtitle,
                           beside ? inner - legend_w - 24.0f : inner);
        }
        evo_legend_block(app, chart, key, l, beside ? inner - legend_w : 0.0f,
                         beside ? (APP_PANEL_HEAD - EVO_LEGEND_ROW * (f32) legend_rows) * 0.5f
                                : APP_PANEL_HEAD + 12.0f,
                         columns);
    }
}

// A evolução da taxa de acerto: uma linha por matéria (na cor dela), nas primeiras tentativas,
// por semana ou por mês (evo_grain; por dia, quase nenhum teria amostra). Só o período com 8
// questões ou mais na matéria vira ponto (DB_EVO_MIN_WEEK_SAMPLE), e o eixo vai do primeiro ao
// último período com ponto: as linhas chegam ao fim do desenho. O mês soma as semanas pela
// quinta-feira de cada uma (a regra da ISO 8601: a semana é do mês em que tem mais dias).
static bool evo_accuracy_lines(App *app, Evo_Grain grain, Evo_Lines *l)
{
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    l->series_count = MIN(e->materia_count, (u32) ARRAY_COUNT(l->series));
    for (u32 s = 0; s < l->series_count; s++) {
        Evo_LineSeries *series = &l->series[s];
        series->name = e->materias[s].name;
        series->color = evo_materia_color(app, e->materias[s].key);
        series->missing = UINT64_MAX;
        i32 mi = app_materia_of(app, e->materias[s].key);
        series->goal = mi >= 0 ? app->materias[mi].accuracy_goal : 0u;
    }
    i64 lo = INT64_MAX;
    i64 hi = INT64_MIN;
    for (u32 i = 0; i < e->week_count; i++) {
        i64 thursday = evo_day(e->weeks[i].week) + 3;
        if (e->weeks[i].materia < l->series_count && thursday >= 3) {
            lo = MIN(lo, thursday);
            hi = MAX(hi, thursday);
        }
    }
    Evo_Periods *all = PUSH_STRUCT(frame, Evo_Periods);
    // As questões e as certas de cada período e matéria (período * EVO_SERIES_MAX + matéria).
    u32 *n = PUSH_ARRAY(frame, u32, EVO_LINE_MAX * EVO_SERIES_MAX);
    u32 *correct = PUSH_ARRAY(frame, u32, EVO_LINE_MAX * EVO_SERIES_MAX);
    u32 a = UINT32_MAX;
    u32 z = 0;
    if (lo <= hi) {
        evo_periods(all, grain, lo, hi);
        for (u32 i = 0; i < e->week_count; i++) {
            const Db_EvoWeekPoint *p = &e->weeks[i];
            // A conta vem por semana, que não se divide entre dois meses: ela conta no mês da
            // quinta-feira dela, a regra das semanas ISO.
            u32 at = evo_period_of(all, evo_day(p->week) + 3);
            if (p->materia < l->series_count && at != UINT32_MAX) {
                n[at * EVO_SERIES_MAX + p->materia] += p->n;
                correct[at * EVO_SERIES_MAX + p->materia] += p->correct;
            }
        }
        for (u32 i = 0; i < all->count; i++) {
            for (u32 m = 0; m < l->series_count; m++) {
                if (n[i * EVO_SERIES_MAX + m] >= DB_EVO_MIN_WEEK_SAMPLE) {
                    a = MIN(a, i);
                    z = MAX(z, i);
                }
            }
        }
    }
    bool any = a != UINT32_MAX;
    if (any) {
        Evo_Periods *shown = PUSH_STRUCT(frame, Evo_Periods);
        *shown = (Evo_Periods) {.grain = grain, .count = z - a + 1u};
        memcpy(shown->start, all->start + a, sizeof(i64) * shown->count);
        evo_period_labels(app, shown, l, true);
        for (u32 x = 0; x < shown->count; x++) {
            for (u32 m = 0; m < l->series_count; m++) {
                u32 at = (a + x) * EVO_SERIES_MAX + m;
                u32 count = n[at];
                if (count < DB_EVO_MIN_WEEK_SAMPLE) {
                    continue;
                }
                Evo_LineSeries *series = &l->series[m];
                series->values[x] = 100.0 * (f64) correct[at] / (f64) count;
                series->texts[x] = str8_fmt(frame, "%u%%", app_percent(correct[at], count));
                series->missing &= ~((u64) 1 << x);
            }
        }
    }
    return any;
}

static void evolucao_accuracy(App *app, f32 width)
{
    UI_State *ui = app->ui;
    Arena *frame = app->frame_arena;
    Evo_Lines *l = PUSH_STRUCT(frame, Evo_Lines);
    Evo_Grain grain = evo_grain(&app->evolucao.source, app->today, false);
    bool any = evo_accuracy_lines(app, grain, l);
    l->left = (Evo_Axis) {.max = 100.0, .step = 25.0}; // 0, 25, 50, 75 e 100
    l->left_suffix = S8("%");
    l->pills = EVO_PILLS_LAST;
    l->surface = app_panel_surface(app);
    f32 inner = app_panel_inner(width);
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        evo_lines_animate(app, APP_EVO_CHART_ACCURACY, S8("evo-acerto-serie"), l);
        evo_lines_head(
            app, APP_EVO_CHART_ACCURACY, S8("evo-acerto-legenda"), l, APP_ICON_TREND_UP,
            S8("Evolução da "), S8("taxa de acerto"),
            // Por mês, cada semana conta no mês da quinta-feira dela: dito.
            grain == EVO_GRAIN_MONTH
                ? S8("Desempenho de cada disciplina por mês (cada semana no mês da quinta-feira "
                     "dela), nas primeiras tentativas")
                : str8_fmt(frame, "Desempenho de cada disciplina %.*s, nas primeiras tentativas",
                           (int) evo_grain_word(grain).len,
                           (const char *) evo_grain_word(grain).data),
            inner, l->series_count > 4 ? 3u : 2u);
        app_space_y(app, 12.0f);
        constexpr f32 H = 300.0f;
        if (!any) {
            evo_empty(app,
                      str8_fmt(frame,
                               "A linha de cada matéria aparece quando ela soma 8 questões ou "
                               "mais %s (nas primeiras tentativas).",
                               grain == EVO_GRAIN_MONTH ? "num mês" : "numa semana"),
                      inner, 110.0f);
        } else {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(H)})
            {
                l->name = S8("Evolução da taxa de acerto");
                evo_lines_view(app, APP_EVO_CHART_ACCURACY, ui_id(ui, S8("evo-acerto")), l, 0.0f,
                               inner, H);
            }
        }
    }
}

// A atividade de estudo por semana: as respostas (tentativas, não questões distintas:
// brain/API/banco-de-dados.md, "As visões e os indicadores") e os tópicos concluídos (eixo da
// esquerda) e as horas de estudo (eixo da direita). Os eixos medem só as séries ligadas na legenda:
// sem as questões, os tópicos ganham a altura toda (as linhas deslizam até a escala nova).
static void evolucao_activity(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_Evolution *e = &app->evolucao.source;
    const App_EvoChart *st = &app->evolucao.charts[APP_EVO_CHART_ACTIVITY];
    Arena *frame = app->frame_arena;
    Evo_Lines *l = PUSH_STRUCT(frame, Evo_Lines);
    // Do primeiro dia da preparação a hoje (sem preparação, só hoje), somado dos dias na escala.
    Evo_Grain grain = evo_grain(e, app->today, true);
    i64 first = evo_day(e->preparation_first);
    Evo_Periods *periods = PUSH_STRUCT(frame, Evo_Periods);
    evo_periods(periods, grain, first >= 0 && first <= app->today ? first : app->today, app->today);
    evo_period_labels(app, periods, l, false);
    u32 *questions = PUSH_ARRAY(frame, u32, EVO_LINE_MAX);
    u32 *topics = PUSH_ARRAY(frame, u32, EVO_LINE_MAX);
    i64 *seconds = PUSH_ARRAY(frame, i64, EVO_LINE_MAX);
    for (u32 i = 0; i < e->day_count; i++) {
        const Db_EvoDay *d = &e->days[i];
        i64 day = evo_day(d->date);
        u32 at = day >= 0 && day <= app->today ? evo_period_of(periods, day) : UINT32_MAX;
        if (at != UINT32_MAX) {
            questions[at] += d->answers;
            topics[at] += d->topics;
            seconds[at] += d->study_seconds;
        }
    }
    l->series_count = 3;
    l->series[0] = (Evo_LineSeries) {.name = S8("Respostas"), .color = theme->info, .area = true};
    // Marcar não é estudar (o calendário não conta): o nome diz o que a série mede.
    l->series[1] = (Evo_LineSeries) {.name = S8("Tópicos marcados"), .color = theme->subjects[0]};
    l->series[2] =
        (Evo_LineSeries) {.name = S8("Horas estudadas"), .color = theme->review, .right = true};
    bool questions_on = (st->hidden & 1u) == 0;
    bool topics_on = (st->hidden & 2u) == 0;
    f64 left_max = 0.0;
    f64 left_all = 0.0;
    f64 right_max = 0.0;
    for (u32 i = 0; i < l->count; i++) {
        l->series[0].values[i] = (f64) questions[i];
        l->series[0].texts[i] = evo_thousands(frame, questions[i]);
        l->series[1].values[i] = (f64) topics[i];
        l->series[2].values[i] = (f64) seconds[i] / 3600.0;
        l->series[2].texts[i] = evo_hours_text(frame, seconds[i]);
        left_all = MAX(left_all, MAX((f64) questions[i], (f64) topics[i]));
        left_max = MAX(left_max, questions_on ? (f64) questions[i] : 0.0);
        left_max = MAX(left_max, topics_on ? (f64) topics[i] : 0.0);
        right_max = MAX(right_max, l->series[2].values[i]);
    }
    l->left = evo_count_axis(questions_on || topics_on ? left_max : left_all, 6);
    u32 ticks = (u32) floor(l->left.max / l->left.step + 0.5);
    Evo_Axis right = evo_axis(right_max / (f64) MAX(ticks, 1u), 1);
    l->right = (Evo_Axis) {.max = right.max * (f64) ticks, .step = right.max};
    l->has_right = true;
    l->right_decimals = floor(l->right.step) == l->right.step ? 0u : 1u;
    l->left_thousands = true;
    l->right_suffix = S8("h");
    l->surface = app_panel_surface(app);
    f32 inner = app_panel_inner(width);
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        evo_lines_animate(app, APP_EVO_CHART_ACTIVITY, S8("evo-atividade-serie"), l);
        UI_Id scale = ui_id(ui, S8("evo-atividade-escala"));
        l->left_scale = (f64) ui_anim_f32(ui, scale, APP_PROP_X, (f32) l->left.max,
                                          ui_motion(UI_DURATION_LONG));
        l->right_scale = (f64) ui_anim_f32(ui, scale, APP_PROP_Y, (f32) l->right.max,
                                           ui_motion(UI_DURATION_LONG));
        evo_lines_head(app, APP_EVO_CHART_ACTIVITY, S8("evo-atividade-legenda"), l,
                       APP_ICON_CHART_COLUMN, S8("Atividade de estudo"), (Str8) {0},
                       str8_fmt(frame, "Respostas, tópicos estudados e horas estudadas, %.*s",
                                (int) evo_grain_word(grain).len,
                                (const char *) evo_grain_word(grain).data),
                       inner, 3u);
        app_space_y(app, 12.0f);
        constexpr f32 H = 290.0f;
        if (l->count == 0 || (left_all <= 0.0 && right_max <= 0.0)) { // sem nada: a frase
            evo_empty(app, S8("A atividade aparece com o primeiro dia de estudo."), inner, 90.0f);
        } else {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(H)})
            {
                l->name = S8("Atividade de estudo");
                evo_lines_view(app, APP_EVO_CHART_ACTIVITY, ui_id(ui, S8("evo-atividade")), l, 0.0f,
                               inner, H);
            }
        }
    }
}

// O nome de um simulado no eixo: o título até os dois-pontos ("Simulado 3: com os erros dos
// anteriores" vira "Simulado 3"); a ordem da entrega não é a do nome (o 3 pode vir antes do 2).
static Str8 evo_score_label(Str8 title)
{
    for (u64 i = 0; i < title.len; i++) {
        if (title.data[i] == ':') {
            return str8_trim(str8_prefix(title, i));
        }
    }
    return title;
}

// A nota de cada simulado entregue (do mais antigo), com o valor sobre cada ponto; a melhor, a
// última e a evolução desde o primeiro.
static void evolucao_scores(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    Evo_Lines *l = PUSH_STRUCT(frame, Evo_Lines);
    u32 skip = e->score_count > EVO_LINE_MAX ? e->score_count - EVO_LINE_MAX : 0u;
    l->count = MIN(e->score_count, EVO_LINE_MAX);
    l->series_count = 1;
    l->series[0] = (Evo_LineSeries) {.name = S8("Nota"), .color = theme->info, .area = true};
    for (u32 i = 0; i < l->count; i++) {
        const Db_EvoScore *s = &e->scores[skip + i];
        i32 norm = evo_score_norm(s); // todas na escala de 0 a 10: o máximo muda entre simulados
        l->top[i] = evo_score_label(s->title);
        Str8 day = evo_day_month(frame, s->date);
        // A nota com discursiva esperando a correção é parcial: ela aparece, dita (entrava como
        // definitiva).
        l->bottom[i] = s->waiting > 0 ? str8_fmt(frame, "%.*s · parcial", (int) day.len,
                                                 (const char *) day.data)
                                      : day;
        l->series[0].values[i] = (f64) norm / 100.0;
        l->series[0].texts[i] = evo_points(frame, norm);
    }
    l->left = (Evo_Axis) {.max = 10.0, .step = 2.0};
    l->left_decimals = 2;
    l->pills = EVO_PILLS_ALL;
    l->surface = app_panel_surface(app);
    l->shown[0] = 1.0f;
    // Os números, das notas definitivas de todas as sessões (Db_EvoScoreSummary), neutros: a melhor
    // e a última (uma só quando são a mesma) e a variação desde a primeira; sem nota definitiva,
    // nenhum (o mesmo 8,40 três vezes, o troféu âmbar e a variação violeta).
    const Db_EvoScoreSummary *sum = &e->score_summary;
    // Com uma nota parcial no gráfico, os números dizem que são das definitivas ("Última nota 8,40"
    // com uma entrega de 6,00 depois, esperando a correção).
    bool partial = false;
    for (u32 i = 0; i < e->score_count; i++) {
        partial = partial || e->scores[i].waiting > 0;
    }
    Evo_Kpi kpis[3] = {0};
    u32 kpi_count = 0;
    if (sum->count > 0 && sum->best == sum->last) {
        kpis[kpi_count++] = (Evo_Kpi) {.icon = APP_ICON_TROPHY,
                                       .label = partial ? S8("Última e melhor definitiva")
                                                        : S8("Última e melhor nota"),
                                       .value = evo_points(frame, sum->last)};
    } else if (sum->count > 0) {
        kpis[kpi_count++] = (Evo_Kpi) {.icon = APP_ICON_TROPHY,
                                       .label = S8("Melhor nota"),
                                       .value = evo_points(frame, sum->best)};
        kpis[kpi_count++] =
            (Evo_Kpi) {.icon = APP_ICON_CHART_COLUMN,
                       .label = partial ? S8("Última nota definitiva") : S8("Última nota"),
                       .value = evo_points(frame, sum->last)};
    }
    if (sum->count > 1) {
        i32 change = sum->last - sum->first;
        Str8 points = evo_points(frame, change < 0 ? -change : change);
        kpis[kpi_count++] = (Evo_Kpi) {
            .icon = APP_ICON_TREND_UP,
            .label = S8("Variação desde o primeiro"),
            .value = str8_fmt(frame, "%s%.*s",
                              change > 0   ? "+"
                              : change < 0 ? "−"
                                           : "",
                              (int) points.len, (const char *) points.data),
            .tail = S8("pontos"),
        };
    }
    f32 inner = app_panel_inner(width);
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        // O recorte dito: as parciais fora dos números; as 64 últimas entregas no desenho.
        Str8 subtitle = partial ? S8("Nota de 0,00 a 10,00; as parciais ficam fora da melhor e "
                                     "da variação")
                                : S8("Desempenho geral por simulado (nota de 0,00 a 10,00)");
        if (e->totals.simulados > EVO_LINE_MAX) {
            subtitle = str8_fmt(frame, "%.*s · as %u últimas entregas", (int) subtitle.len,
                                (const char *) subtitle.data, EVO_LINE_MAX);
        }
        evo_head_kpis(app, APP_ICON_BULLSEYE, S8("Evolução da nota nos simulados"), subtitle, kpis,
                      kpi_count, inner);
        app_space_y(app, 14.0f);
        constexpr f32 H = 300.0f;
        if (l->count == 0) {
            evo_empty(app, S8("Entregue seu primeiro simulado para acompanhar as notas."), inner,
                      64.0f);
        } else {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(H)})
            {
                l->name = S8("Evolução da nota nos simulados");
                evo_lines_view(app, APP_EVO_CHART_SCORES, ui_id(ui, S8("evo-notas")), l, 0.0f,
                               inner, H);
            }
        }
    }
}

// ---- Progresso por disciplina ------------------------------------------------------------------

// Por matéria, três barras de 0 a 100%: o estudado (tópicos concluídos no edital), o revisado
// (tópicos com nota revisada) e as questões (as do acervo já resolvidas), sobre a grade de 20%.
static void evolucao_progress(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    f32 inner = app_panel_inner(width);
    Color colors[3] = {app_tone_style(theme, APP_TONE_CORRECT).text, theme->info, theme->review};
    // O que cada barra mede, com o denominador dito ("Revisado (notas)" parecia a fração das notas
    // revisadas).
    Str8 names[3] = {S8("Tópicos estudados"), S8("Tópicos com nota revisada"),
                     S8("Questões do acervo respondidas")};
    UI_TextStyle legend = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text);
    f32 legend_w = 0.0f;
    for (u32 i = 0; i < 3; i++) {
        legend_w += 20.0f + app_measure(&legend, names[i]) + (i > 0 ? 20.0f : 0.0f);
    }
    Str8 title = S8("Progresso por disciplina");
    Str8 subtitle = S8("O quanto de cada matéria já foi estudado, revisado e resolvido");
    bool beside =
        inner - app_panel_head_width(app, title, (Str8) {0}, subtitle) - 32.0f >= legend_w;
    // O nome ao lado das barras, inteiro em até três linhas; abaixo de 240 dp para ele, em cima
    // delas, com as barras na largura toda ("Conhecimentos G…").
    f32 name_w = MIN(300.0f, floorf(inner * 0.26f));
    bool stacked = name_w - 54.0f < 240.0f && inner < 900.0f;
    f32 bar_x = stacked ? 0.0f : name_w + 20.0f;
    f32 bar_w = inner - bar_x - 56.0f;
    UI_TextStyle name_style = app_text_style(app->fonts.semibold, APP_TYPE_BODY, theme->text);
    f32 name_room = stacked ? inner - 54.0f : name_w - 54.0f;
    constexpr f32 BARS = 74.0f; // as três barras com o respiro
    constexpr f32 NAME_LINE = 18.0f;
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        f32 head_h = beside ? APP_PANEL_HEAD : APP_PANEL_HEAD + 12.0f + 34.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(head_h)})
        {
            UI_Style head = app_place(0.0f, 0.0f, inner, APP_PANEL_HEAD);
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &head)
            {
                app_panel_head(app, APP_ICON_CHART_COLUMN, theme->text_muted, title, (Str8) {0},
                               subtitle, beside ? inner - legend_w - 24.0f : inner);
            }
            // A legenda sem a caixa em volta: as três marcas e os nomes bastam.
            f32 lx = beside ? inner - legend_w : 0.0f;
            f32 ly = beside ? (APP_PANEL_HEAD - 34.0f) * 0.5f : APP_PANEL_HEAD + 12.0f;
            f32 x = lx;
            for (u32 i = 0; i < 3; i++) {
                app_rect(app, x, ly + 11.0f, 12.0f, 12.0f, colors[i], 3.5f);
                app_text_fit(app, names[i], &legend, x + 20.0f,
                             app_baseline_center(app, ly, 34.0f, &legend));
                x += 20.0f + app_measure(&legend, names[i]) + 20.0f;
            }
        }
        app_space_y(app, 14.0f);
        // O eixo: 0% a 100% de 20 em 20, sobre a régua.
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(28.0f)})
        {
            UI_TextStyle tick =
                app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_muted);
            for (u32 k = 0; k <= 5; k++) {
                Str8 text = str8_fmt(frame, "%u%%", k * 20u);
                f32 tx = bar_x + bar_w * (f32) k / 5.0f;
                f32 tw = app_measure(&tick, text);
                app_text_fit(app, text, &tick, tx - tw * 0.5f, 17.0f);
            }
            app_rect(app, 0.0f, 27.0f, inner, 1.0f, theme->divider, 0.0f);
        }
        for (u32 m = 0; m < e->materia_count; m++) {
            const Db_EvoMateria *materia = &e->materias[m];
            i32 mi = app_materia_of(app, materia->key);
            f64 values[3] = {
                materia->topics > 0 ? (f64) materia->done / (f64) materia->topics : 0.0,
                materia->topics > 0 ? (f64) materia->reviewed / (f64) materia->topics : 0.0,
                materia->bank > 0 ? (f64) materia->bank_done / (f64) materia->bank : 0.0,
            };
            u32 lines = app_wrap_count(&name_style, materia->name, name_room, 3u);
            f32 name_h = 36.0f + NAME_LINE * (f32) (lines - 1u); // o ladrilho e o nome
            f32 ROW = stacked ? 12.0f + name_h + BARS - 8.0f : MAX(BARS, name_h + 16.0f);
            f32 bars_top = stacked ? 12.0f + name_h + 6.0f : ROW * 0.5f - 22.5f;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(ROW)})
            {
                for (u32 k = 0; k <= 5; k++) { // a grade, contínua de uma linha à outra
                    f32 top = stacked ? bars_top - 6.0f : 0.0f;
                    app_rect(app, bar_x + bar_w * (f32) k / 5.0f, top, 1.0f, ROW - top,
                             app_alpha(theme->overlay, theme->dark ? 0.07f : 0.08f), 0.0f);
                }
                f32 head_y = stacked ? 12.0f : (ROW - name_h) * 0.5f;
                if (mi >= 0) {
                    const App_Materia *am = &app->materias[mi];
                    app_icon_tile(app, am->icon, 4.0f, head_y + name_h * 0.5f - 18.0f, 36.0f, 15.0f,
                                  theme->subjects[am->color % APP_SUBJECT_COLOR_COUNT]);
                }
                app_text_lines(app, &name_style, NAME_LINE, materia->name, lines, 54.0f,
                               app_baseline_center(app, head_y, 36.0f, &name_style), name_room);
                for (u32 b = 0; b < 3; b++) {
                    f32 y = bars_top + 17.0f * (f32) b;
                    app_rect(app, bar_x, y, bar_w, 11.0f,
                             app_alpha(theme->overlay, theme->dark ? 0.06f : 0.07f), 5.5f);
                    UI_TextStyle pct =
                        app_text_style(app->fonts.semibold, APP_TYPE_CAPTION, theme->text);
                    if (b == 2 && materia->bank == 0) {
                        pct.color = theme->text_muted;
                        app_text_fit(app, S8("sem questões no acervo"), &pct, bar_x + 8.0f,
                                     y + 9.5f);
                        continue;
                    }
                    // O tamanho de verdade, sem o mínimo de 11 dp que exagerava o pouco, e "<1%"
                    // para o que é mais que nada.
                    f32 fill = bar_w * (f32) CLAMP(values[b], 0.0, 1.0);
                    if (fill > 0.0f) {
                        app_rect(app, bar_x, y, fill, 11.0f, colors[b], MIN(5.5f, fill * 0.5f));
                    }
                    Str8 text = values[b] > 0.0 && values[b] < 0.005
                                    ? S8("<1%")
                                    : str8_fmt(frame, "%u%%", (u32) floor(values[b] * 100.0 + 0.5));
                    app_text_fit(app, text, &pct, bar_x + fill + 8.0f, y + 10.0f);
                }
                app_rect(app, 0.0f, ROW - 1.0f, inner, 1.0f, theme->hairline, 0.0f);
            }
        }
    }
}

// ---- Observações do agente ---------------------------------------------------------------------

// As classes de observação: o título, o ícone e a cor que a caixa tem quando o arquivo não diz.
typedef struct Evo_Section {
    const char *kind;
    const char *title;
    App_IconId icon;
} Evo_Section;

static const Evo_Section EVO_SECTIONS[] = {
    {"situacao", "Situação atual", APP_ICON_CHART_COLUMN},
    {"atencao", "Pontos críticos identificados", APP_ICON_CROSSHAIRS},
    {"avanco", "Evolução e pontos positivos", APP_ICON_CIRCLE_CHECK_REGULAR},
    {"recomendacao", "Planejamento e próximos passos", APP_ICON_CALENDAR_DAYS},
    {"conclusao", "Conclusão do agente", APP_ICON_FLAG},
    {"outro", "Outras observações", APP_ICON_LIGHTBULB},
};

static Color evo_section_tone(const App_Theme *theme, u32 section)
{
    switch (section) {
    case 1:
        return theme->danger;
    case 3:
        return theme->review;
    case 5:
        return theme->warn;
    default:
        return theme->info;
    }
}

// O desenho de uma caixa do relatório: o título da seção que ela abre, o ícone, a cor (neutra: o
// véu do tema, sem tom) e a fração da largura do cartão.
typedef struct Evo_ObsBox {
    Str8 title;
    App_Icon icon;
    Color tone;
    bool neutral;
    f32 fraction; // 1, 1/2, 1/3 ou 2/3
} Evo_ObsBox;

// O desenho da observação `o`: o que o arquivo disse e, no que ele não disse, o do tipo dela (um
// ícone desconhecido no índice também fica o do tipo).
static Evo_ObsBox evo_obs_box(const App *app, const Db_Observation *o)
{
    const App_Theme *theme = app->theme;
    u32 s = ARRAY_COUNT(EVO_SECTIONS) - 1u; // "outro"
    for (u32 i = 0; i < ARRAY_COUNT(EVO_SECTIONS); i++) {
        s = str8_equal(o->kind, str8_cstr(EVO_SECTIONS[i].kind)) ? i : s;
    }
    Evo_ObsBox box = {
        .title = o->title.len > 0 ? o->title : str8_cstr(EVO_SECTIONS[s].title),
        .icon = app->icons[EVO_SECTIONS[s].icon],
        .tone = evo_section_tone(theme, s),
        .neutral = s == 0, // a Situação atual: a caixa neutra, o ícone verde
        .fraction = 1.0f,
    };
    if (o->icon.len > 0) {
        (void) app_icon_resolve(&app->icon_index, &app->fonts, o->icon, APP_ICON_SOLID, &box.icon);
    }
    if (str8_equal(o->color, S8("neutro"))) {
        box.neutral = true;
        box.tone = theme->text_muted;
    } else if (app_named_tone(theme, o->color, &box.tone)) {
        box.neutral = false;
    }
    box.fraction = str8_equal(o->width, S8("metade"))        ? 0.5f
                   : str8_equal(o->width, S8("terco"))       ? 1.0f / 3.0f
                   : str8_equal(o->width, S8("dois-tercos")) ? 2.0f / 3.0f
                                                             : 1.0f;
    return box;
}

static bool evo_obs_same_section(const Evo_ObsBox *a, const Evo_ObsBox *b)
{
    return str8_equal(a->title, b->title) && a->icon.codepoint == b->icon.codepoint &&
           a->icon.style == b->icon.style && a->tone == b->tone && a->neutral == b->neutral;
}

// O título da seção em `width` dp: o ícone na cor dela e o nome (cortado com "…" se não cabe). O
// título de uma seção do relatório, inteiro em até três linhas medidas (numa linha de 26 dp, um
// título de 120 caracteres era cortado).
static void evo_obs_heading(App *app, const Evo_ObsBox *box, f32 width)
{
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, app->theme->text);
    u32 lines = app_wrap_count(&title, box->title, width - 30.0f, 3u);
    f32 height = 26.0f + 22.0f * (f32) (lines - 1u);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        app_icon(app, box->icon, 15.0f, box->tone, 10.0f, 13.0f);
        app_text_lines(app, &title, 22.0f, box->title, lines, 30.0f,
                       app_baseline_center(app, 0.0f, 26.0f, &title), width - 30.0f);
    }
}

static constexpr f32 EVO_OBS_PAD_X = 18.0f;
static constexpr f32 EVO_OBS_PAD_TOP = 12.0f;
static constexpr f32 EVO_OBS_PAD_BOTTOM = 14.0f;

// Uma caixa de `width` dp tingida da cor da seção com as observações `items` (índices de
// source.observations), uma embaixo da outra: o texto de cada uma e o que o plano já fez a
// respeito. O conteúdo fica no nó `content` (a altura natural dele iguala as caixas de uma linha);
// `min_h` é a altura mínima da caixa.
static void evo_obs_box_view(App *app, const Evo_ObsBox *box, const u32 *items, u32 count,
                             f32 width, UI_Id content, f32 min_h)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_Evolucao *ev = &app->evolucao;
    Arena *frame = app->frame_arena;
    f32 inner = width - 2.0f * EVO_OBS_PAD_X;
    UI_Style style = {
        .width = ui_fixed(width),
        .height = {.kind = UI_SIZE_FIT, .min = min_h},
        .direction = UI_DIRECTION_COLUMN,
        .padding = {.left = EVO_OBS_PAD_X,
                    .right = EVO_OBS_PAD_X,
                    .top = EVO_OBS_PAD_TOP,
                    .bottom = EVO_OBS_PAD_BOTTOM},
        .background = box->neutral ? app_alpha(theme->overlay, 0.02f)
                                   : app_alpha(box->tone, theme->dark ? 0.045f : 0.04f),
        .border_color = box->neutral ? app_alpha(theme->overlay, theme->dark ? 0.06f : 0.07f)
                                     : app_alpha(box->tone, theme->dark ? 0.13f : 0.14f),
        .border_width = 1.0f,
        .radius = ui_corners_all(12.0f),
    };
    UI_NODE(ui, 0, 0, &style)
    {
        UI_NODE(
            ui, content, 0,
            &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_COLUMN, .gap = 8.0f})
        {
            for (u32 k = 0; k < count; k++) {
                u32 i = items[k];
                const Db_Observation *o = &ev->source.observations[i];
                // O texto na largura inteira da caixa, justificado.
                (void) app_doc_view(app, ev->docs[i], ui_id_index(ui, S8("evo-observacao"), i),
                                    inner, app->content_id);
                if (o->action.len == 0) {
                    continue;
                }
                Str8 day = evo_day_month(frame, o->action_day);
                Str8 text = day.len > 0
                                ? str8_fmt(frame, "No plano: %.*s (%.*s)", (int) o->action.len,
                                           (const char *) o->action.data, (int) day.len,
                                           (const char *) day.data)
                                : str8_fmt(frame, "No plano: %.*s", (int) o->action.len,
                                           (const char *) o->action.data);
                // A ação inteira, quebrando (numa faixa de 22 dp, cortada).
                UI_NODE(ui, 0, 0,
                        &(UI_Style) {.width = ui_fixed(inner),
                                     .direction = UI_DIRECTION_ROW,
                                     .padding = {.left = 20.0f, .top = 2.0f, .bottom = 2.0f}})
                {
                    app_icon(app, app->icons[APP_ICON_CALENDAR_DAYS], 12.0f,
                             box->neutral ? theme->text_muted : box->tone, -14.0f, 11.0f);
                    UI_TextStyle note =
                        app_text_style(app->fonts.medium, APP_TYPE_META, theme->text_muted);
                    note.wrap = UI_WRAP_WORDS;
                    note.ellipsis = false;
                    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner - 20.0f)})
                    {
                        ui_text(ui, text, &note);
                    }
                }
            }
        }
    }
}

// A meia caixa mínima para as inteiras irem de duas em duas: num cartão largo, o relatório vira
// duas colunas (o texto enche cada caixa, justificado, sem linhas de 200 caracteres na tela
// inteira).
static constexpr f32 EVO_OBS_COLUMN = 600.0f;

// As caixas do relatório, na ordem do arquivo. A célula é uma caixa parcial (metade, terço, dois
// terços) ou as inteiras seguidas da mesma seção, numa caixa só. As células parciais que cabem numa
// linha ficam lado a lado, cada uma com o título, todas da altura da maior (abaixo de 280 dp cada,
// uma embaixo da outra); a inteira abre a seção dela na largura do cartão ou, num cartão com
// espaço para duas colunas de EVO_OBS_COLUMN, vale meia linha e vai lado a lado como as metades.
static void evo_obs_report(App *app, f32 inner)
{
    UI_State *ui = app->ui;
    const App_Evolucao *ev = &app->evolucao;
    constexpr f32 GAP = 16.0f;
    constexpr f32 MIN_W = 280.0f;
    u32 n = 0;
    u32 items[APP_EVO_DOCS];
    Evo_ObsBox boxes[APP_EVO_DOCS];
    UI_Id contents[APP_EVO_DOCS];
    for (u32 i = 0; i < ev->doc_count; i++) {
        if (ev->docs[i] != nullptr) {
            items[n] = i;
            boxes[n] = evo_obs_box(app, &ev->source.observations[i]);
            contents[n] = ui_id_index(ui, S8("evo-obs-conteudo"), i);
            n++;
        }
    }
    bool wide = (inner - GAP) * 0.5f >= EVO_OBS_COLUMN;
    u32 cells = 0;
    u32 first[APP_EVO_DOCS];
    u32 count[APP_EVO_DOCS];
    f32 fraction[APP_EVO_DOCS];
    for (u32 k = 0; k < n;) {
        u32 last = k + 1u;
        while (boxes[k].fraction >= 0.999f && last < n && boxes[last].fraction >= 0.999f &&
               evo_obs_same_section(&boxes[k], &boxes[last])) {
            last++;
        }
        first[cells] = k;
        count[cells] = last - k;
        fraction[cells] = boxes[k].fraction >= 0.999f && wide ? 0.5f : boxes[k].fraction;
        cells++;
        k = last;
    }
    bool halves = wide && cells > 1u;
    for (u32 j = 0; j < cells; j++) {
        halves = halves && fraction[j] == 0.5f;
    }
    if (halves) {
        // Só meias: duas colunas que empilham cada uma no seu ritmo (a célula vai para a coluna
        // mais baixa, na ordem do arquivo), sem o vão que a linha da altura da maior deixava
        // embaixo de uma caixa curta ao lado de uma longa. As alturas são as do quadro anterior.
        f32 w = 0.5f * (inner - GAP);
        f32 height[2] = {0.0f, 0.0f};
        u8 column[APP_EVO_DOCS];
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, app->theme->text);
        for (u32 j = 0; j < cells; j++) {
            u32 k = first[j];
            Rect r = ui_rect(ui, contents[k]);
            u32 lines = app_wrap_count(&title, boxes[k].title, w - 30.0f, 3u);
            column[j] = height[1] < height[0] ? 1u : 0u;
            height[column[j]] += 16.0f + 26.0f + 22.0f * (f32) (lines - 1u) + 6.0f +
                                 (r.y1 - r.y0) / app->scale + EVO_OBS_PAD_TOP + EVO_OBS_PAD_BOTTOM;
        }
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_ROW, .gap = GAP})
        {
            for (u8 side = 0; side < 2u; side++) {
                UI_NODE(ui, 0, 0,
                        &(UI_Style) {.width = ui_fixed(w), .direction = UI_DIRECTION_COLUMN})
                {
                    for (u32 j = 0; j < cells; j++) {
                        if (column[j] != side) {
                            continue;
                        }
                        u32 k = first[j];
                        app_space_y(app, 16.0f);
                        evo_obs_heading(app, &boxes[k], w);
                        app_space_y(app, 6.0f);
                        evo_obs_box_view(app, &boxes[k], &items[k], count[j], w, contents[k], 0.0f);
                    }
                }
            }
        }
        return;
    }
    u32 c = 0;
    while (c < cells) {
        // A linha: as células parciais seguidas que cabem (a soma das frações até 1).
        u32 end = c + 1u;
        f32 sum = fraction[c];
        while (fraction[c] < 0.999f && end < cells && fraction[end] < 0.999f &&
               sum + fraction[end] <= 1.001f) {
            sum += fraction[end];
            end++;
        }
        f32 narrowest = inner;
        for (u32 j = c; j < end; j++) {
            narrowest = MIN(narrowest, fraction[j] * (inner + GAP) - GAP);
        }
        if (fraction[c] >= 0.999f || narrowest < MIN_W) {
            // Na largura do cartão: a célula com o título em cima (a linha estreita demais vira
            // células inteiras, uma a uma).
            u32 k = first[c];
            app_space_y(app, 16.0f);
            evo_obs_heading(app, &boxes[k], inner);
            app_space_y(app, 6.0f);
            evo_obs_box_view(app, &boxes[k], &items[k], count[c], inner, contents[k], 0.0f);
            c++;
            continue;
        }
        // Lado a lado: as caixas da linha na altura da maior (a do conteúdo no quadro anterior).
        f32 tallest = 0.0f;
        for (u32 j = c; j < end; j++) {
            Rect r = ui_rect(ui, contents[first[j]]);
            tallest = MAX(tallest, (r.y1 - r.y0) / app->scale);
        }
        f32 min_h = tallest > 0.0f ? tallest + EVO_OBS_PAD_TOP + EVO_OBS_PAD_BOTTOM + 2.0f : 0.0f;
        app_space_y(app, 16.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_ROW, .gap = GAP})
        {
            for (u32 j = c; j < end; j++) {
                u32 k = first[j];
                f32 w = fraction[j] * (inner + GAP) - GAP;
                UI_NODE(ui, 0, 0,
                        &(UI_Style) {.width = ui_fixed(w), .direction = UI_DIRECTION_COLUMN})
                {
                    evo_obs_heading(app, &boxes[k], w);
                    app_space_y(app, 6.0f);
                    evo_obs_box_view(app, &boxes[k], &items[k], count[j], w, contents[k], min_h);
                }
            }
        }
        c = end;
    }
}

// O relatório mais recente do agente (evo_obs_report: as caixas que ele desenhou, na ordem do
// arquivo); em cima, à direita, quando foi escrito; embaixo, quem escreveu e a base.
static void evolucao_observations(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_Evolucao *ev = &app->evolucao;
    const Db_Evolution *e = &ev->source;
    Arena *frame = app->frame_arena;
    f32 inner = app_panel_inner(width);
    // A data é a da análise, um retrato escrito naquele dia (os números da página seguem o banco):
    // no subtítulo, não numa pílula que reservava largura e cortava o cabeçalho.
    Str8 subtitle = S8("A análise do agente sobre a sua evolução e os próximos passos do plano");
    if (e->observation_count > 0) {
        Str8 at = e->observations[0].written_at;
        i64 day = evo_day(at);
        if (day >= 0 && at.len >= 16) {
            App_DateTime d = app_date_from_days(day);
            subtitle = str8_fmt(frame, "Análise de %02d/%02d/%04d às %.*s", d.day, d.month, d.year,
                                5, (const char *) at.data + 11);
        }
    }
    UI_Style card = app_panel(app, width);
    UI_NODE(ui, 0, 0, &card)
    {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(APP_PANEL_HEAD)})
        {
            app_panel_head(app, APP_ICON_ROBOT, theme->text_muted, S8("Observações do agente"),
                           (Str8) {0}, subtitle, inner);
        }
        if (e->observation_count == 0) {
            evo_empty(app,
                      S8("O agente ainda não escreveu um relatório. Peça a ele \"analise minha "
                         "evolução\": ele lê o seu estudo e escreve as observações."),
                      inner, 90.0f);
        }
        evo_obs_report(app, inner);
        if (e->observation_count > 0) {
            const Db_Observation *o = &e->observations[0];
            app_space_y(app, 14.0f);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(18.0f)})
            {
                UI_TextStyle note = app_text_style(app->fonts.regular, 12.0f, theme->text_muted);
                Str8 author = str8_equal(o->author, S8("codex"))    ? S8("Codex")
                              : str8_equal(o->author, S8("gemini")) ? S8("Gemini")
                              : str8_equal(o->author, S8("dono"))   ? S8("você")
                                                                    : S8("Claude");
                app_text_box(app,
                             str8_fmt(frame, "Escrito por %.*s com base em %.*s.", (int) author.len,
                                      (const char *) author.data, (int) o->base.len,
                                      (const char *) o->base.data),
                             &note, 0.0f, 13.0f, inner, UI_ALIGN_START);
            }
        }
    }
}
