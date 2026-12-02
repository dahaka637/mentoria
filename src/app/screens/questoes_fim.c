// questoes_fim.c — o fim da bateria. O fim é uma coluna só: o cabeçalho ("Bateria concluída às
// 20:42 · matéria"), os quatro números numa faixa com divisórias verticais (a taxa de acerto, o
// tempo total, os acertos e a dificuldade média percebida; cada um com o ícone e o rótulo em cima e
// o valor grande embaixo), "Rever questões", a divisória e o desempenho por tópico numa tabela (o
// nome, a barra na cor do acerto e "50% (2 de 4)"); tudo do resumo do banco
// (db_load_battery_result). "Rever questões" abre o próprio resolver, na correção das erradas e das
// marcadas (App_Quest.reviewing). docs/design-visual.md, "Questões".
//
// Com discursivas, os números passam a ser a nota (parcial enquanto falta responder ou corrigir;
// geral quando tudo está definido), os acertos das objetivas e das curtas, as discursivas
// corrigidas e o tempo; depois do desempenho por tópico, a seção "Discursivas", uma linha por
// discursiva com os pontos dela (o clique a abre no resolver).

// ---- Fim ---------------------------------------------------------------------------------------

static f32 disc_state_seal(App *app, const Db_DiscursiveSummary *s, f32 right,
                           f32 cy); // discursivas.c

static constexpr f32 QUEST_END_STAT_H = 84.0f;
static constexpr f32 QUEST_END_ROW_H = 46.0f;

// A cor de um acerto: neutra de 70% (o número diz o resultado; o verde é só do feito), âmbar de
// 50%, vermelho abaixo (a dos Simulados e do Cronograma).
static Color quest_end_hit_color(const App_Theme *theme, u32 percent)
{
    return percent >= 70 ? theme->text : percent >= 50 ? theme->warn : theme->danger;
}

// Um número do fim em (x, 0) da faixa: o ícone e o rótulo em cima, o valor grande embaixo (vazio:
// "Não informada", pequeno).
static void quest_end_stat(App *app, App_IconId icon, Str8 label, Str8 value, Color color, f32 x,
                           f32 width)
{
    const App_Theme *theme = app->theme;
    UI_TextStyle small = app_text_style(app->fonts.regular, 14.0f, theme->text_muted);
    UI_TextStyle big = app_text_style(app->fonts.semibold, APP_TYPE_NUMBER, color);
    f32 base = 26.0f;
    app_icon(app, app->icons[icon], 16.0f, theme->text_muted, x + 9.0f,
             base - app_cap(app, &small) * 0.5f);
    app_text_box(app, label, &small, x + 28.0f, base, width - 28.0f, UI_ALIGN_START);
    if (value.len == 0) { // o que o dono não informou não pesa como um número
        UI_TextStyle absent = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        app_text_box(app, S8("Não informada"), &absent, x + 28.0f, 60.0f, width - 28.0f,
                     UI_ALIGN_START);
        return;
    }
    app_text_box(app, value, &big, x + 28.0f, 66.0f, width - 28.0f, UI_ALIGN_START);
}

// "Fácil", "Média" ou "Difícil": a média das dificuldades que o dono marcou (1 a 3, arredondada);
// vazio sem nenhuma.
static Str8 quest_end_difficulty(const Db_BatteryResult *r)
{
    u32 easy = r->perceived_counts[0];
    u32 medium = r->perceived_counts[1];
    u32 hard = r->perceived_counts[2];
    u32 n = easy + medium + hard;
    if (n == 0) {
        return (Str8) {0};
    }
    u32 sum2 = 2u * (easy + 2u * medium + 3u * hard); // o dobro da soma: a média ×2 sem fração
    return sum2 < 3u * n ? S8("Fácil") : sum2 < 5u * n ? S8("Média") : S8("Difícil");
}

// As discursivas longas da bateria aberta: quantas, as corrigidas e as que esperam a correção.
typedef struct Quest_EndEssays {
    u32 total, corrected, waiting;
} Quest_EndEssays;

static Quest_EndEssays quest_end_essays(const App_Quest *q)
{
    Quest_EndEssays e = {0};
    for (u32 i = 0; i < q->battery_discs.count; i++) {
        const Db_DiscursiveSummary *d = &q->battery_discs.items[i];
        if (d->kind == DB_DISC_CURTA) {
            continue;
        }
        e.total++;
        e.corrected += d->state == DB_DISC_CORRECTED ? 1u : 0u;
        e.waiting += d->state == DB_DISC_PENDING ? 1u : 0u;
    }
    return e;
}

// "7,40": uma nota de 0 a 10 com duas casas, de `points` sobre `max`.
static Str8 quest_end_grade(Arena *arena, i64 points, i64 max)
{
    i64 cents = max > 0 ? (points * 1000 + max / 2) / max : 0;
    return str8_fmt(arena, "%lld,%02lld", (long long) (cents / 100), (long long) (cents % 100));
}

// Os quatro números de uma bateria com discursivas: a nota (parcial ou geral), os acertos das
// objetivas e das curtas, as discursivas corrigidas e o tempo.
static void quest_end_figures_mixed(App *app, f32 width)
{
    App_Quest *q = &app->quest;
    const Db_BatteryResult *r = &q->result;
    const Db_BatterySummary *sum = &r->summary;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    Quest_EndEssays essays = quest_end_essays(q);
    bool partial = r->unanswered > 0 || sum->discursives_done < sum->discursives;
    i64 spent = r->seconds + sum->discursive_seconds; // as objetivas e a escrita das discursivas
    u32 answered = r->answered + sum->short_graded;
    u32 correct = r->correct + sum->short_correct;
    u32 percent = app_percent(correct, answered);
    u32 grade_percent = sum->points_max > 0 ? (u32) (sum->points * 100 / sum->points_max) : 0u;
    struct {
        App_IconId icon;
        Str8 label;
        Str8 value;
        Color color;
    } stats[] = {
        {APP_ICON_TROPHY, partial ? S8("Nota parcial") : S8("Nota geral"),
         str8_fmt(arena, "%.*s / 10,00",
                  (int) quest_end_grade(arena, sum->points, sum->points_max).len,
                  (const char *) quest_end_grade(arena, sum->points, sum->points_max).data),
         partial ? theme->text : quest_end_hit_color(theme, grade_percent)},
        {APP_ICON_CIRCLE_CHECK_REGULAR, S8("Acertos — objetivas e curtas"),
         answered > 0 ? str8_fmt(arena, "%u de %u · %u%%", correct, answered, percent) : S8("—"),
         theme->text},
        {APP_ICON_PEN_NIB, S8("Discursivas corrigidas"),
         essays.total > 0 ? str8_fmt(arena, "%u de %u", essays.corrected, essays.total) : S8("—"),
         theme->text},
        {APP_ICON_CLOCK, S8("Tempo total"), spent > 0 ? app_format_spent(arena, spent) : S8("—"),
         theme->text},
    };
    u32 per_row = width >= 760.0f ? 4u : 2u;
    u32 rows = (u32) ARRAY_COUNT(stats) / per_row;
    f32 cell = width / (f32) per_row;
    UI_NODE(
        app->ui, 0, 0,
        &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed((f32) rows * QUEST_END_STAT_H)})
    {
        for (u32 i = 0; i < ARRAY_COUNT(stats); i++) {
            u32 col = i % per_row;
            u32 row = i / per_row;
            f32 x = (f32) col * cell;
            f32 y = (f32) row * QUEST_END_STAT_H;
            if (col > 0) {
                app_rect(app, x, y + 10.0f, 1.0f, QUEST_END_STAT_H - 20.0f, theme->divider, 0.0f);
            }
            f32 pad = col > 0 ? 28.0f : 0.0f;
            UI_Style place = app_place(x + pad, y, cell - pad - 12.0f, QUEST_END_STAT_H);
            UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &place)
            {
                quest_end_stat(app, stats[i].icon, stats[i].label, stats[i].value, stats[i].color,
                               0.0f, cell - pad - 12.0f);
            }
        }
    }
}

// A seção "Discursivas": uma linha (72 dp) por discursiva da bateria, o número dela na tira, o tipo
// e o título; à direita os pontos ("4,35 de 6 pontos") quando corrigida ou conferida, senão o selo
// do estado; o clique a abre no resolver.
static void quest_end_discursives(App *app, f32 width)
{
    App_Quest *q = &app->quest;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
        app_text_box(app, S8("Discursivas"), &title, 0.0f, 26.0f, width, UI_ALIGN_START);
    }
    app_space_y(app, APP_SPACE_3);
    constexpr f32 H = 72.0f;
    for (u32 i = 0; i < q->battery_discs.count; i++) {
        const Db_DiscursiveSummary *d = &q->battery_discs.items[i];
        u32 slot = q->battery.question_count + i;
        UI_Id id = ui_id_index(ui, S8("fim-discursiva"), i);
        UI_Signal signal = ui_signal(ui, id);
        UI_Style row = {
            .width = ui_fixed(width),
            .height = ui_fixed(H),
            .background = app_row_veil(app, id, signal),
            .radius = ui_corners_all(APP_CARD_RADIUS),
            .focus_ring = {.inside = true, .inset = {3.0f, 3.0f, 3.0f, 3.0f}, .radius = 10.0f},
        };
        UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &row)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = d->title});
            f32 cy = H * 0.5f;
            if (i > 0) {
                app_rect(app, 12.0f, 0.0f, width - 24.0f, 1.0f, theme->hairline, 0.0f);
            }
            app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                     signal.hovered ? theme->text : theme->text_muted, width - 20.0f, cy);
            f32 right = width - 40.0f;
            bool scored = d->state == DB_DISC_CHECKED || d->state == DB_DISC_CORRECTED;
            if (scored) {
                i64 points = d->state == DB_DISC_CHECKED
                                 ? (d->verdict == DB_VERDICT_RIGHT ? d->value : 0)
                             : d->grade_max > 0 ? (i64) d->value * d->grade / d->grade_max
                             : d->verdict == DB_VERDICT_RIGHT   ? d->value
                             : d->verdict == DB_VERDICT_PARTIAL ? d->value / 2
                                                                : 0;
                Str8 got = disc_grade_text(arena, (i32) points);
                Str8 max = disc_grade_text(arena, d->value);
                Str8 text = str8_fmt(arena, "%.*s de %.*s %s", (int) got.len,
                                     (const char *) got.data, (int) max.len,
                                     (const char *) max.data, d->value == 100 ? "ponto" : "pontos");
                UI_TextStyle style =
                    app_text_style(app->fonts.semibold, APP_TYPE_ROW,
                                   disc_grade_color(theme, (i32) points, MAX(d->value, 1)));
                f32 w = app_measure(&style, text);
                app_text_fit(app, text, &style, right - w,
                             app_baseline_center(app, 0.0f, H, &style));
                right -= w + 24.0f;
            } else {
                right = disc_state_seal(app, d, right, cy) - 24.0f;
            }
            Str8 kind = db_discursive_kind_label(d->kind);
            Str8 head =
                str8_fmt(arena, "%u · %.*s", slot + 1u, (int) kind.len, (const char *) kind.data);
            app_text_box(app, d->title, &app->text.row_title, 16.0f, cy - 3.0f, right - 16.0f,
                         UI_ALIGN_START);
            app_text_box(app, head, &app->text.row_meta, 16.0f, cy + 16.0f, right - 16.0f,
                         UI_ALIGN_START);
        }
        if (signal.clicked) {
            q->act = APP_QUEST_ACT_GOTO;
            q->act_arg = (i32) slot;
        }
    }
}

// Os quatro números numa faixa, separados por divisórias verticais (dois por linha na coluna
// estreita).
static void quest_end_figures(App *app, f32 width)
{
    const Db_BatteryResult *r = &app->quest.result;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    if (r->summary.discursives > 0) {
        quest_end_figures_mixed(app, width);
        return;
    }
    u32 percent = app_percent(r->correct, r->answered);
    Str8 difficulty = quest_end_difficulty(r);
    struct {
        App_IconId icon;
        Str8 label;
        Str8 value;
        Color color;
    } stats[] = {
        {APP_ICON_BULLSEYE, S8("Taxa de acerto"),
         r->answered > 0 ? str8_fmt(arena, "%u%%", percent) : S8("—"),
         r->answered > 0 ? quest_end_hit_color(theme, percent) : theme->text_muted},
        {APP_ICON_CLOCK, S8("Tempo total"),
         r->seconds > 0 ? app_format_spent(arena, r->seconds) : S8("—"), theme->text},
        {APP_ICON_CIRCLE_CHECK_REGULAR, S8("Acertos"),
         str8_fmt(arena, "%u de %u", r->correct, r->summary.total), theme->text},
        {APP_ICON_CHART_COLUMN, S8("Dificuldade média percebida"), difficulty, theme->text},
    };
    u32 per_row = width >= 760.0f ? 4u : 2u;
    u32 rows = (u32) ARRAY_COUNT(stats) / per_row;
    f32 cell = width / (f32) per_row;
    UI_NODE(
        app->ui, 0, 0,
        &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed((f32) rows * QUEST_END_STAT_H)})
    {
        for (u32 i = 0; i < ARRAY_COUNT(stats); i++) {
            u32 col = i % per_row;
            u32 row = i / per_row;
            f32 x = (f32) col * cell;
            f32 y = (f32) row * QUEST_END_STAT_H;
            if (col > 0) {
                app_rect(app, x, y + 10.0f, 1.0f, QUEST_END_STAT_H - 20.0f, theme->divider, 0.0f);
            }
            f32 pad = col > 0 ? 28.0f : 0.0f;
            UI_Style place = app_place(x + pad, y, cell - pad - 12.0f, QUEST_END_STAT_H);
            UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &place)
            {
                quest_end_stat(app, stats[i].icon, stats[i].label, stats[i].value, stats[i].color,
                               0.0f, cell - pad - 12.0f);
            }
        }
    }
}

// Os últimos `parts` trechos do caminho de um tópico ("Licitação › Princípios").
static Str8 quest_end_tail(Str8 label, u32 parts)
{
    u64 cut = label.len;
    for (u32 found = 0; cut > 0;) {
        cut--;
        if (str8_starts_with(str8_skip(label, cut), S8(" › ")) && ++found == parts) {
            return str8_skip(label, cut + S8(" › ").len);
        }
    }
    return label;
}

// O nome de um tópico na tabela: o último trecho do caminho, e com o de cima quando outro tópico da
// bateria termina igual (dois "Princípios" ficavam indistinguíveis).
static Str8 quest_end_topic_name(const Db_BatteryResult *r, u32 index)
{
    Str8 name = quest_end_tail(r->topics[index].label, 1);
    for (u32 j = 0; j < r->topic_count; j++) {
        if (j != index && str8_equal(quest_end_tail(r->topics[j].label, 1), name)) {
            return quest_end_tail(r->topics[index].label, 2);
        }
    }
    return name;
}

// O desempenho por tópico desta bateria numa tabela: o cabeçalho das colunas e, por tópico, o nome
// (quest_end_topic_name), a barra na cor do acerto e "50% (2 de 4)".
static void quest_end_topics(App *app, f32 width)
{
    const Db_BatteryResult *r = &app->quest.result;
    if (r->topic_count == 0) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(60.0f)})
    {
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
        UI_TextStyle sub = app_text_style(app->fonts.regular, 14.0f, theme->text_muted);
        app_text_box(app, S8("Desempenho por tópico"), &title, 0.0f, 24.0f, width, UI_ALIGN_START);
        app_text_box(app, S8("Taxa de acerto por tópico nesta bateria."), &sub, 0.0f, 50.0f, width,
                     UI_ALIGN_START);
    }
    app_space_y(app, APP_SPACE_3);
    constexpr f32 PAD = 10.0f;
    f32 value_w = 150.0f;
    f32 value_x = width - PAD - value_w;
    f32 bar_x = MIN(width * 0.42f, 520.0f);
    f32 bar_w = MAX(80.0f, value_x - 40.0f - bar_x);
    UI_TextStyle column = app_text_style(app->fonts.regular, 13.0f, theme->text_muted);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        f32 base = app_baseline_center(app, 0.0f, 36.0f, &column);
        app_text_fit(app, S8("Tópico"), &column, PAD, base);
        app_text_fit(app, S8("Acerto"), &column, value_x, base);
        app_rect(app, PAD, 35.0f, width - PAD, 1.0f, theme->divider, 0.0f);
    }
    UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text);
    UI_TextStyle count = app_text_style(app->fonts.regular, APP_TYPE_ROW, theme->text_muted);
    for (u32 i = 0; i < r->topic_count; i++) {
        const Db_BatteryTopicResult *t = &r->topics[i];
        Str8 label = quest_end_topic_name(r, i);
        u32 percent = app_percent(t->correct, t->total);
        Color tone = quest_end_hit_color(theme, percent);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(QUEST_END_ROW_H)})
        {
            f32 cy = QUEST_END_ROW_H * 0.5f;
            f32 base = app_baseline_center(app, 0.0f, QUEST_END_ROW_H, &name);
            app_text_box(app, label, &name, PAD, base, bar_x - PAD - 24.0f, UI_ALIGN_START);
            app_progress_bar(app, ui_id_index(ui, S8("fim-topico"), i), bar_x, cy - 4.0f, bar_w,
                             8.0f, app_fraction(t->correct, t->total), tone);
            UI_TextStyle rate = app_text_style(app->fonts.semibold, APP_TYPE_ROW, tone);
            Str8 pct = str8_fmt(arena, "%u%%", percent);
            app_text_fit(app, pct, &rate, value_x, base);
            app_text_fit(app, str8_fmt(arena, "(%u de %u)", t->correct, t->total), &count,
                         value_x + app_measure(&rate, pct) + 8.0f, base);
            app_rect(app, PAD, QUEST_END_ROW_H - 1.0f, width - PAD, 1.0f, theme->hairline, 0.0f);
        }
    }
}

// As questões a rever da bateria: as objetivas erradas e as marcadas, e as discursivas de
// quest_disc_reviewable (a curta errada, a marcada).
static u32 quest_review_total(const App_Quest *q)
{
    const Db_BatteryResult *r = &q->result;
    u32 n = 0;
    for (u32 i = 0; i < r->answer_count; i++) {
        const Db_BatteryAnswer *a = &r->answers[i];
        n += a->answered && (!a->correct || a->marked) ? 1u : 0u;
    }
    for (u32 i = 0; q->battery_ok && i < q->battery_discs.count; i++) {
        n += quest_disc_reviewable(&q->battery_discs.items[i]) ? 1u : 0u;
    }
    return n;
}

// "Rever 2 questões" (as erradas e as marcadas: o tamanho da tarefa no botão), ou, sem nada a
// rever, "Voltar ao Cronograma" (de onde a bateria veio).
static void quest_end_actions(App *app, f32 width, u32 review)
{
    App_Quest *q = &app->quest;
    UI_State *ui = app->ui;
    Arena *arena = app->frame_arena;
    Str8 label =
        review > 0 ? str8_fmt(arena, "Rever %u %s", review, review == 1 ? "questão" : "questões")
        : q->from_other ? str8_fmt(arena, "Voltar ao %.*s", (int) app_screen_title(q->origin).len,
                                   (const char *) app_screen_title(q->origin).data)
                        : S8("Voltar às questões");
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(QUEST_BUTTON_H)})
    {
        f32 w = 64.0f + app_measure(&app->text.button, label);
        App_Button primary = {
            .kind = APP_BUTTON_PRIMARY,
            .label = label,
            .text = &app->text.button,
            .box = app_place(0.0f, 0.0f, w, QUEST_BUTTON_H),
            .flags = UI_NODE_ABSOLUTE,
        };
        primary.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, review > 0 ? S8("rever-erros") : S8("voltar-origem")),
                       &primary)
                .clicked) {
            q->act = review > 0 ? APP_QUEST_ACT_REVIEW : APP_QUEST_ACT_BACK;
        }
    }
}

static void quest_end_body(App *app, f32 width)
{
    App_Quest *q = &app->quest;
    const Db_BatteryResult *r = &q->result;
    UI_State *ui = app->ui;
    Quest_Styles st = quest_styles(app);
    Arena *arena = app->frame_arena;
    Str8 back = q->from_other ? app_screen_title(q->origin) : S8("Questões");
    if (app_back_link_in(app, ui_id(ui, S8("voltar")), back, width)) {
        q->act = APP_QUEST_ACT_BACK;
    }
    app_space_y(app, APP_SPACE_3);
    if (!q->result_ok) {
        if (app_empty_block(app, S8("Não foi possível abrir o resultado"),
                            app_user_message(arena, q->result_error), app->icons[APP_ICON_UNDO],
                            S8("Tentar de novo"))
                .clicked) {
            q->act = APP_QUEST_ACT_RETRY;
        }
        return;
    }
    Str8 materia = quest_materia_name(app, r->summary.materia);
    Str8 hour = quest_hour(app, r->summary.finished_at);
    Str8 subtitle = hour.len > 0 ? str8_fmt(arena, "Bateria concluída às %.*s", (int) hour.len,
                                            (const char *) hour.data)
                                 : S8("Bateria em andamento");
    if (materia.len > 0) {
        subtitle = str8_fmt(arena, "%.*s · %.*s", (int) subtitle.len, (const char *) subtitle.data,
                            (int) materia.len, (const char *) materia.data);
    }
    Quest_EndEssays essays = quest_end_essays(q);
    if (essays.waiting > 0) {
        subtitle =
            str8_fmt(arena, "%.*s · %u %s correção", (int) subtitle.len,
                     (const char *) subtitle.data, essays.waiting,
                     essays.waiting == 1 ? "discursiva aguardando" : "discursivas aguardando");
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(44.0f)})
    {
        app_text_box(app, r->summary.title, &app->text.page_title, 0.0f,
                     app_baseline_center(app, 0.0f, 44.0f, &app->text.page_title), width,
                     UI_ALIGN_START);
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(24.0f)})
    {
        UI_TextStyle sub = st.meta;
        sub.size = 14.0f;
        app_text_box(app, subtitle, &sub, 0.0f, app_baseline_center(app, 0.0f, 24.0f, &sub), width,
                     UI_ALIGN_START);
    }
    app_space_y(app, APP_SPACE_5);
    quest_end_figures(app, width);
    app_space_y(app, APP_SPACE_5);
    quest_end_actions(app, width, quest_review_total(&app->quest));
    if (r->topic_count > 0) {
        app_space_y(app, APP_SPACE_6);
        app_divider(app);
        app_space_y(app, APP_SPACE_5);
        quest_end_topics(app, width);
    }
    if (q->battery_discs.count > 0) {
        app_space_y(app, APP_SPACE_7);
        quest_end_discursives(app, width);
    }
    app_space_y(app, APP_SPACE_6);
}

static void quest_end(App *app)
{
    f32 width = quest_column_width(app, QUEST_READ_WIDTH);
    UI_Style outer = quest_outer(app);
    UI_Style inner = quest_inner(width);
    UI_NODE(app->ui, 0, 0, &outer)
    {
        UI_NODE(app->ui, 0, 0, &inner)
        {
            app_anchor_fill(app, APP_ANCHOR_QUEST_END, 0.0f);
            quest_end_body(app, width);
        }
    }
    if (app->quest.scroll_top) {
        ui_scroll_to(app->ui, app->content_id, 0.0f, ui_motion(0));
        app->quest.scroll_top = false;
    }
}
