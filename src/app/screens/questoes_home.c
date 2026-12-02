// questoes_home.c — a capa da aba Questões, no desenho do Edital (docs/design-visual.md,
// "Questões"): o cabeçalho da página com o progresso (as respondidas do acervo), uma linha
// "Continuar" (só se há bateria em andamento ou do dia por começar) e duas abas de texto: Acervo
// (as matérias em cartões que abrem no lugar, com os tópicos dentro; o tópico abre a página das
// questões dele, as objetivas e depois as discursivas, numa lista só) e Histórico (as baterias
// feitas: hoje e as anteriores). As discursivas contam como questões: a curta no acerto, as longas
// na nota média, numa segunda linha. Tudo vem de db_load_questions_home (e da lista do tópico, lida
// ao abrir a página); sem questões o estado vazio diz o que pedir aos agentes.

// "Nota média das discursivas: 7,25 de 10" (as longas corrigidas, cada uma pela nota da última
// correção sobre a máxima); vazio sem nenhuma corrigida.
static Str8 quest_essay_note(Arena *arena, Db_EssayStats essays)
{
    if (essays.graded == 0) {
        return (Str8) {0};
    }
    // Os milésimos da máxima são os centésimos de uma nota de 0 a 10.
    i32 cents = (i32) ((essays.points + essays.graded / 2u) / essays.graded);
    Str8 grade = disc_grade_text(arena, cents);
    return str8_fmt(arena, "Nota média das discursivas: %.*s de 10", (int) grade.len,
                    (const char *) grade.data);
}

// "8 respondidas · 62% de acerto" (o acerto das objetivas e das curtas); só longas respondidas,
// "sem acerto calculado".
static Str8 quest_done_text(Arena *arena, u32 done, u32 graded, u32 correct)
{
    if (done == 0) {
        return S8("Nenhuma respondida");
    }
    Str8 count = quest_number(arena, done);
    Str8 accuracy = graded > 0 ? str8_fmt(arena, "%u%% de acerto", app_percent(correct, graded))
                               : S8("sem acerto calculado");
    return str8_fmt(arena, "%.*s %s · %.*s", (int) count.len, (const char *) count.data,
                    done == 1 ? "respondida" : "respondidas", (int) accuracy.len,
                    (const char *) accuracy.data);
}

// ---- Cabeçalho e "Continuar" --------------------------------------------------------------------

// O cabeçalho da aba (app_list_header_begin): "Questões", o acervo e o acerto, e o progresso (as
// respondidas do acervo).
static void quest_home_header(App *app, const Db_QuestionsHome *home, bool ready)
{
    bool stock = ready && home->stock_total > 0;
    Str8 subtitle = {0};
    if (stock) {
        Str8 total = quest_number(app->frame_arena, home->stock_total);
        subtitle =
            str8_fmt(app->frame_arena, "%.*s %s no acervo", (int) total.len,
                     (const char *) total.data, home->stock_total == 1 ? "questão" : "questões");
        if (home->graded > 0) {
            subtitle =
                str8_fmt(app->frame_arena, "%.*s · %u%% de acerto", (int) subtitle.len,
                         (const char *) subtitle.data, app_percent(home->correct, home->graded));
        }
    }
    App_ListHeader header = {
        .screen = APP_SCREEN_QUESTOES,
        .subtitle = subtitle,
        .note = stock ? quest_essay_note(app->frame_arena, home->essays) : (Str8) {0},
        .progress = stock,
        .done = home->done,
        .total = home->stock_total,
        .detail = str8_fmt(app->frame_arena, "%u de %u %s respondidas", home->done,
                           home->stock_total, home->stock_total == 1 ? "questão" : "questões"),
        .seen = &app->quest.seen_total,
    };
    app_list_header_begin(app, &header);
    app_list_header_end(app);
}

// A bateria que o dono provavelmente quer retomar: uma em andamento (de hoje e, depois, do
// histórico) e, sem nenhuma, a primeira de hoje por começar. nullptr se não há.
static const Db_BatterySummary *quest_pending(const Db_QuestionsHome *home)
{
    for (u32 i = 0; i < home->today_count; i++) {
        const Db_BatterySummary *s = &home->today[i];
        if (app_battery_answered(s) > 0 && app_battery_answered(s) < app_battery_items(s)) {
            return s;
        }
    }
    for (u32 i = 0; i < home->history_count; i++) {
        const Db_BatterySummary *s = &home->history[i];
        if (app_battery_answered(s) > 0 && app_battery_answered(s) < app_battery_items(s)) {
            return s;
        }
    }
    for (u32 i = 0; i < home->today_count; i++) {
        const Db_BatterySummary *s = &home->today[i];
        if (app_battery_answered(s) == 0 && app_battery_items(s) > 0) {
            return s;
        }
    }
    return nullptr;
}

// "Continuar: Regência verbal · 3 de 8" e o botão cheio.
static void quest_continue_line(App *app, const Db_BatterySummary *s, f32 width)
{
    UI_State *ui = app->ui;
    Arena *arena = app->frame_arena;
    u32 items = app_battery_items(s);
    u32 answered = app_battery_answered(s);
    Str8 materia = quest_materia_name(app, s->materia);
    Str8 detail = answered > 0
                      ? str8_fmt(arena, "%u de %u respondidas", answered, items)
                      : str8_fmt(arena, "%u %s", items, items == 1 ? "questão" : "questões");
    if (materia.len > 0) {
        detail = str8_fmt(arena, "%.*s · %.*s", (int) materia.len, (const char *) materia.data,
                          (int) detail.len, (const char *) detail.data);
    }
    Str8 label = answered > 0 ? S8("Continuar") : S8("Começar");
    f32 button_w = 56.0f + app_measure(&app->text.button, label);
    f32 text_w = width - button_w - APP_SPACE_5;
    u32 lines = MAX(1u, quest_title_lines(app, s->title, text_w)); // o título inteiro, até 3
    f32 extra = QUEST_ROW_LINE * (f32) (lines - 1u);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(72.0f + extra)})
    {
        quest_row_title(app, s->title, lines, 0.0f, 30.0f, text_w);
        app_text_box(app, detail, &app->text.row_meta, 0.0f, 52.0f + extra, text_w, UI_ALIGN_START);
        App_Button button = {
            .kind = APP_BUTTON_PRIMARY,
            .label = label,
            .text = &app->text.button,
            .box = app_place(width - button_w, 16.0f, button_w, QUEST_BUTTON_H),
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id_index(ui, S8("continuar"), hash_str8(s->key, 0)), &button)
                .clicked) {
            quest_request_battery(app, s->key);
            app->quest.request_review = false;
        }
    }
    app_divider(app);
}

// ---- Acervo ------------------------------------------------------------------------------------

static void quest_nav(App *app, App_QuestAct act, i32 arg)
{
    app->quest.act = act;
    app->quest.act_arg = arg;
}

// O acerto de `correct` em `done` respondidas, com a cor pela meta de acerto da matéria (`goal`;
// sem ela, neutro de 70% em diante, âmbar de 50%, vermelho abaixo; "—" sem resposta), à esquerda de
// `right`, centrado em `cy`.
static void quest_accuracy(App *app, u32 done, u32 correct, u32 goal, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    UI_TextStyle style = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text_muted);
    Str8 text = S8("—");
    if (done > 0) {
        u32 percent = app_percent(correct, done);
        // O acerto bom fica neutro; o baixo chama (o verde é só do feito e do certo).
        style.color = app_accuracy_color(theme, percent, goal, theme->text);
        text = str8_fmt(app->frame_arena, "%u%%", percent);
    }
    app_text_box(app, text, &style, right - 60.0f,
                 app_baseline_center(app, cy - 10.0f, 20.0f, &style), 60.0f, UI_ALIGN_END);
}

// Um número com o ícone antes, à esquerda de `right` (a coluna de `width` dp), centrado em `cy`.
static void quest_icon_count(App *app, App_IconId icon, Color tint, Str8 text, f32 right, f32 width,
                             f32 cy)
{
    UI_TextStyle style = app->text.row_body;
    f32 x = right - width;
    app_icon(app, app->icons[icon], 13.0f, tint, x + 7.0f, cy);
    app_text_box(app, text, &style, x + 22.0f, app_baseline_center(app, cy - 10.0f, 20.0f, &style),
                 width - 22.0f, UI_ALIGN_START);
}

// Um tópico dentro do cartão aberto (linha sem caixa, como os assuntos do Edital): a seta, o nome
// e, à direita, as questões, as respondidas e o acerto. O clique abre a página dele.
// A altura da linha de um tópico: 50 dp; com a nota média das discursivas embaixo dos números, 70.
static f32 quest_topic_height(const Db_QuestionTopicRow *topic)
{
    return topic->essays.graded > 0 ? 70.0f : 50.0f;
}

// A geometria de uma linha de tópico na largura `width`: o nome inteiro em até três linhas; à
// direita as contagens ("8 questões", "5 respondidas") e o acerto; quando o nome ficaria com menos
// de 240 dp, as contagens e o acerto descem juntos para uma linha embaixo dele, em texto ("8
// questões · 5 respondidas", com a nota das discursivas).
typedef struct Quest_TopicLayout {
    bool stacked;
    u32 lines;
    f32 name_w;
    f32 height;
} Quest_TopicLayout;

static constexpr f32 QUEST_TOPIC_NAME_X = 44.0f;
static constexpr f32 QUEST_TOPIC_COUNTS_W = 150.0f + 8.0f + 130.0f + 16.0f; // as duas contagens

static Quest_TopicLayout quest_topic_layout(const App *app, const Db_QuestionTopicRow *topic,
                                            f32 width)
{
    Quest_TopicLayout l = {0};
    f32 rx = width - 20.0f;
    f32 inline_w = rx - 60.0f - 24.0f - QUEST_TOPIC_COUNTS_W - QUEST_TOPIC_NAME_X;
    l.stacked = inline_w < 240.0f;
    l.name_w = l.stacked ? rx - QUEST_TOPIC_NAME_X : inline_w;
    Str8 name = topic->general ? S8("Geral") : topic->name;
    l.lines = quest_wrap_count(&app->text.group_name, name, l.name_w, 3u);
    f32 extra = QUEST_ROW_LINE * (f32) (l.lines - 1u);
    l.height = l.stacked ? 72.0f + extra : quest_topic_height(topic) + extra;
    return l;
}

static void quest_topic_row(App *app, const Db_QuestionTopicRow *topic, u32 goal, UI_Id id,
                            f32 width, bool first)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    Quest_TopicLayout l = quest_topic_layout(app, topic, width);
    f32 H = l.height;
    Str8 note = quest_essay_note(arena, topic->essays);
    if (!first) { // entre os tópicos, só a divisória fina
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(1.0f)})
        {
            app_rect(app, 12.0f, 0.0f, width - 24.0f, 1.0f, theme->divider, 0.0f);
        }
    }
    UI_Signal signal = ui_signal(ui, id);
    UI_Style row = {
        .width = ui_fixed(width),
        .height = ui_fixed(H),
        .background = app_row_veil(app, id, signal),
        .radius = ui_corners_all(8.0f),
        .focus_ring = {.inside = true, .inset = {4.0f, 2.0f, 4.0f, 2.0f}, .radius = 8.0f},
    };
    Str8 name_text = topic->general ? S8("Geral") : topic->name;
    Str8 total = app_format_count(arena, topic->total, "questão", "questões");
    Str8 done =
        str8_fmt(arena, "%u %s", topic->done, topic->done == 1 ? "respondida" : "respondidas");
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &row)
    {
        // O nome do tópico (os textos de dentro dependem do espaço da linha).
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = name_text});
        const UI_TextStyle *name = &app->text.group_name;
        f32 rx = width - 20.0f;
        if (l.stacked) {
            // O nome em cima; embaixo, as contagens em texto e o acerto à direita.
            constexpr f32 first_mid = 24.0f;
            app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                     signal.hovered ? theme->text : theme->text_muted, 24.0f, first_mid);
            quest_title_block(app, name, QUEST_ROW_LINE, name_text, l.lines, QUEST_TOPIC_NAME_X,
                              app_baseline_center(app, first_mid - 10.0f, 20.0f, name), l.name_w);
            f32 cy = first_mid + QUEST_ROW_LINE * (f32) (l.lines - 1u) + 24.0f;
            quest_accuracy(app, topic->graded, topic->correct, goal, rx, cy);
            Str8 counts =
                str8_fmt(arena, "%.*s · %.*s%s%.*s", (int) total.len, (const char *) total.data,
                         (int) done.len, (const char *) done.data, note.len > 0 ? " · " : "",
                         (int) note.len, (const char *) note.data);
            app_text_box(app, counts, &app->text.row_meta, QUEST_TOPIC_NAME_X,
                         app_baseline_center(app, cy - 10.0f, 20.0f, &app->text.row_meta),
                         rx - 60.0f - 16.0f - QUEST_TOPIC_NAME_X, UI_ALIGN_START);
        } else {
            f32 mid = H * 0.5f;
            f32 cy = note.len > 0 ? mid - 10.0f : mid; // os números sobem para a nota caber embaixo
            app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                     signal.hovered ? theme->text : theme->text_muted, 24.0f, mid);
            quest_accuracy(app, topic->graded, topic->correct, goal, rx, cy);
            if (note.len > 0) {
                UI_TextStyle small =
                    app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
                app_text_box(app, note, &small, 0.0f,
                             app_baseline_center(app, cy + 10.0f, 20.0f, &small), rx, UI_ALIGN_END);
            }
            f32 limit = rx - 60.0f - 24.0f;
            quest_icon_count(app, APP_ICON_CIRCLE_CHECK, theme->text_muted, done, limit, 150.0f,
                             cy);
            quest_icon_count(app, APP_ICON_RECTANGLE_LIST, theme->text_muted, total,
                             limit - 150.0f - 8.0f, 130.0f, cy);
            f32 extra = QUEST_ROW_LINE * (f32) (l.lines - 1u);
            quest_title_block(app, name, QUEST_ROW_LINE, name_text, l.lines, QUEST_TOPIC_NAME_X,
                              app_baseline_center(app, mid - extra * 0.5f - 10.0f, 20.0f, name),
                              l.name_w);
        }
    }
}

// O que fica à direita da barra do cartão de uma matéria (a barra diz a cobertura, as respondidas;
// o par diz o desempenho): o acerto "76%" (SemiBold 16, na cor pela meta) e, embaixo, "meta 80%"
// quando o agente a ajustou (meta.acerto); sem resposta, "Nenhuma respondida"; só com longas
// respondidas, "Sem acerto calculado".
typedef struct Quest_MateriaFigure {
    Str8 value;
    UI_TextStyle style;
    Str8 note;
} Quest_MateriaFigure;

static Quest_MateriaFigure quest_materia_figure(App *app, const Db_QuestionMateriaRow *m, u32 goal)
{
    const App_Theme *theme = app->theme;
    Quest_MateriaFigure f = {.style = app->text.block_meta};
    f.style.color = theme->text_muted;
    if (m->done == 0 || m->graded == 0) {
        f.value = m->done == 0 ? S8("Nenhuma respondida") : S8("Sem acerto calculado");
        return f;
    }
    u32 percent = app_percent(m->correct, m->graded);
    f.value = str8_fmt(app->frame_arena, "%u%%", percent);
    f.style = app_text_style(app->fonts.semibold, APP_TYPE_ROW,
                             app_accuracy_color(theme, percent, goal, theme->text));
    f.note = goal > 0 ? str8_fmt(app->frame_arena, "meta %u%%", goal) : (Str8) {0};
    return f;
}

// "1 tópico · 6 questões · 3 respondidas", e a nota média das discursivas, quando há: os fatos da
// matéria, embaixo do nome.
static Str8 quest_materia_meta(App *app, const Db_QuestionMateriaRow *m)
{
    Arena *arena = app->frame_arena;
    Str8 topics = app_format_count(arena, m->topic_count, "tópico", "tópicos");
    Str8 total = quest_number(arena, m->total);
    Str8 meta = str8_fmt(arena, "%.*s · %.*s %s", (int) topics.len, (const char *) topics.data,
                         (int) total.len, (const char *) total.data,
                         m->total == 1 ? "questão" : "questões");
    if (m->done > 0) {
        Str8 done = quest_number(arena, m->done);
        meta = str8_fmt(arena, "%.*s · %.*s %s", (int) meta.len, (const char *) meta.data,
                        (int) done.len, (const char *) done.data,
                        m->done == 1 ? "respondida" : "respondidas");
    }
    if (m->essays.graded > 0) {
        i32 cents = (i32) ((m->essays.points + m->essays.graded / 2u) / m->essays.graded);
        Str8 grade = disc_grade_text(arena, cents);
        meta = str8_fmt(arena, "%.*s · nota média das discursivas %.*s", (int) meta.len,
                        (const char *) meta.data, (int) grade.len, (const char *) grade.data);
    }
    return meta;
}

// A altura aberta dos tópicos de uma matéria (o ritmo da revelação).
static f32 quest_topics_height(const Db_QuestionMateriaRow *m)
{
    f32 height = 22.0f;
    for (u32 t = 0; t < m->topic_count; t++) {
        height += quest_topic_height(&m->topics[t]) + 1.0f;
    }
    return height;
}

// O cartão de uma matéria do acervo (app_cartao.c): o ícone dela, o nome, "7 tópicos · 1.850
// questões", a barra das respondidas e o acerto; aberto (no lugar, vários ao mesmo tempo, lembrado
// na sessão), os tópicos.
static void quest_materia_card(App *app, const Db_QuestionsHome *home, u32 index,
                               const App_CardGeometry *g, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    const Db_QuestionMateriaRow *m = &home->materias[index];
    i32 mi = app_materia_of(app, m->materia);
    App_Materia *materia = mi >= 0 ? &app->materias[mi] : nullptr;
    bool open = materia != nullptr && materia->quest_open;
    UI_Id id = ui_id_index(ui, S8("materia"), index);
    UI_Id card_id = ui_id_index(ui, S8("cartao"), index);
    f32 opened =
        ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    Quest_MateriaFigure figure =
        quest_materia_figure(app, m, materia != nullptr ? materia->accuracy_goal : 0u);
    UI_Style card = app_card_style(app, width, opened);
    UI_NODE(ui, card_id, 0, &card)
    {
        UI_Signal head = app_card_head(
            app,
            &(App_CardHead) {
                .id = id,
                .focusable = true,
                .icon = materia != nullptr ? materia->icon : app->icons[APP_ICON_RECTANGLE_LIST],
                .tint = materia != nullptr
                            ? theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT]
                            : theme->text_muted,
                .name = m->name,
                .meta = quest_materia_meta(app, m),
                .fraction = app_fraction(m->done, m->total),
                .value = figure.value,
                .value_style = figure.style,
                .note = figure.note,
                .open = open,
            },
            g, width);
        if (head.clicked && materia != nullptr) {
            materia->quest_open = !open;
            open = !open;
            if (open) {
                app_scroll_reveal(app, id, quest_topics_height(m));
            }
        }
        App_CardReveal reveal = app_card_reveal(app, card_id, open, quest_topics_height(m));
        if (open || reveal.reveal > 0.0f) {
            f32 left = compact ? 8.0f : 24.0f;
            f32 right = compact ? 8.0f : 16.0f;
            UI_Style body = app_card_body_style(width, left, right, reveal);
            UI_NODE(ui, 0, 0, &body)
            {
                for (u32 t = 0; t < m->topic_count; t++) {
                    UI_Id topic_id = ui_id_index(ui, S8("topico"), hash_str8(m->topics[t].item, 0));
                    if (ui_signal(ui, topic_id).clicked && open) {
                        app->quest.nav_materia = (i32) index;
                        quest_nav(app, APP_QUEST_ACT_HOME_TOPIC, (i32) t);
                    }
                    quest_topic_row(app, &m->topics[t],
                                    materia != nullptr ? materia->accuracy_goal : 0u, topic_id,
                                    width - left - right, t == 0);
                }
            }
        }
    }
}

// O nível das matérias: um cartão por matéria com questões.
static void quest_stock_materias(App *app, const Db_QuestionsHome *home, f32 width)
{
    bool compact = app->layout.compact;
    f32 value_w = 0.0f;
    for (u32 i = 0; i < home->materia_count; i++) {
        if (home->materias[i].total > 0) {
            i32 mi = app_materia_of(app, home->materias[i].materia);
            u32 goal = mi >= 0 ? app->materias[mi].accuracy_goal : 0u;
            Quest_MateriaFigure f = quest_materia_figure(app, &home->materias[i], goal);
            value_w = MAX(value_w, app_measure(&f.style, f.value));
            value_w = MAX(value_w, app_measure(&app->text.block_meta, f.note));
        }
    }
    App_CardGeometry geometry = app_card_geometry(width, compact, value_w);
    UI_NODE(app->ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_COLUMN,
                         .gap = compact ? 8.0f : 12.0f})
    {
        app_anchor_fill(app, APP_ANCHOR_QUESTOES, 0.0f);
        for (u32 i = 0; i < home->materia_count; i++) {
            if (home->materias[i].total > 0) {
                quest_materia_card(app, home, i, &geometry, width);
            }
        }
    }
}

// A largura do selo de uma questão (quest_state_pill), com a bandeira quando marcada.
static f32 quest_state_width(const App *app, const Db_Question *q)
{
    Str8 label = !q->answered         ? S8("Não respondida")
                 : q->attempt.correct ? S8("Certa")
                                      : S8("Errada");
    return app_seal_width(app, label) + (q->marked_at.len > 0 ? 30.0f : 0.0f);
}

// "Não respondida", "Certa" ou "Errada" de uma questão (a última tentativa): o selo (o do Edital:
// ícone e rótulo na cor do estado), à esquerda de `right`, centrado em `cy`; marcada para revisão,
// a bandeira antes. Devolve a borda esquerda.
static f32 quest_state_pill(App *app, const Db_Question *q, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    f32 left = right;
    if (q->answered) {
        bool correct = q->attempt.correct;
        App_ToneStyle tone = app_tone_style(theme, correct ? APP_TONE_CORRECT : APP_TONE_WRONG);
        Color base = correct ? theme->accent : theme->danger;
        left = app_seal(app, correct ? S8("Certa") : S8("Errada"),
                        correct ? APP_ICON_CIRCLE_CHECK : APP_ICON_CIRCLE_XMARK, tone.text, base,
                        right, cy);
    } else {
        left = app_seal(app, S8("Não respondida"), APP_ICON_CIRCLE_QUESTION, theme->text_muted, 0,
                        right, cy);
    }
    if (q->marked_at.len > 0) {
        app_icon(app, app->icons[APP_ICON_FLAG], 13.0f, theme->warn, left - 18.0f, cy);
        left -= 30.0f;
    }
    return left;
}

// A altura da linha de uma questão da lista do tópico com o título numa linha; cada linha a mais
// soma QUEST_ROW_LINE (o conteúdo decide a altura).
static constexpr f32 QUEST_ROW_H = 72.0f;

// A largura do título de uma linha da lista (de 68 dp até 24 antes do selo), com o selo de
// `state_w` dp.
static f32 quest_row_text_width(f32 width, f32 state_w)
{
    return MAX(80.0f, width - 48.0f - state_w - 24.0f - 68.0f);
}

// Quantas linhas o começo do enunciado ocupa (1 ou 2: a prévia, com "…" na segunda; Codex: pela
// largura, não por bytes).
static u32 quest_excerpt_lines(const App *app, Str8 plain, f32 text_w)
{
    return app_measure(&app->text.row_title, plain) > text_w ? 2u : 1u;
}

// A largura do título de uma discursiva: o selo dela varia ("Nota 7,25 de 10", "Aguardando
// correção"), e a coluna reserva o mais largo (a medida da altura e o desenho dividem o mesmo).
static f32 quest_disc_text_width(const App *app, f32 width)
{
    return quest_row_text_width(width, app_seal_width(app, S8("Aguardando correção")));
}

// A origem que todas as objetivas geradas por IA da lista dividem (o autor e a validação iguais),
// para a nota única no começo dela ("Objetiva · Gerada por IA · Claude · validada em 19/11"
// repetida em toda linha era uma segunda lista); vazia se não há duas ou se alguma difere. As
// linhas com essa origem mostram só "Objetiva"; as outras (a prova real), a delas.
static Str8 quest_common_origin(App *app, const Db_QuestionList *list)
{
    Str8 common = {0};
    u32 shared = 0;
    for (u32 i = 0; i < list->count; i++) {
        const Db_Question *q = &list->questions[i];
        if (!str8_equal(q->origin, S8("gerada"))) {
            continue;
        }
        Str8 origin = quest_origin_text(app, q);
        if (shared > 0 && !str8_equal(origin, common)) {
            return (Str8) {0};
        }
        common = origin;
        shared++;
    }
    return shared >= 2 ? common : (Str8) {0};
}

// A nota da origem comum: "Questões geradas por IA · Claude · validadas em 19/11".
static Str8 quest_common_origin_note(App *app, const Db_QuestionList *list)
{
    Arena *arena = app->frame_arena;
    for (u32 i = 0; i < list->count; i++) {
        const Db_Question *q = &list->questions[i];
        if (!str8_equal(q->origin, S8("gerada"))) {
            continue;
        }
        Str8List parts = {0};
        str8_list_push(arena, &parts, S8("Questões geradas por IA"));
        if (q->author.len > 0) {
            str8_list_push(arena, &parts, quest_author_name(q->author));
        }
        App_DateTime validated = {0};
        if (q->validated_on.len >= 10 &&
            app_date_parse_iso(str8_prefix(q->validated_on, 10), &validated)) {
            str8_list_push(
                arena, &parts,
                str8_fmt(arena, "validadas em %02d/%02d", validated.day, validated.month));
        }
        return str8_list_join(arena, &parts, S8(" · "));
    }
    return (Str8) {0};
}

// Uma questão da lista do tópico: o número num ladrilho, o começo do enunciado (até duas linhas,
// `lines`), "Objetiva" e a origem (sem ela, quando é a `common` da nota da lista), o estado e a
// seta (`rule`: a linha fina em cima, quando vem depois de outra). O clique começa a prática nela.
static void quest_question_row(App *app, const Db_QuestionList *list, u32 i, u32 lines, Str8 common,
                               f32 width, bool rule)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_Question *q = &list->questions[i];
    f32 H = QUEST_ROW_H + QUEST_ROW_LINE * (f32) (lines - 1u);
    UI_Id id = ui_id_index(ui, S8("questao"), i);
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
        Str8 statement = quest_plain(app->frame_arena, q->statement);
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = statement});
        f32 cy = H * 0.5f;
        if (rule) {
            app_rect(app, 68.0f, 0.0f, width - 84.0f, 1.0f, theme->hairline, 0.0f);
        }
        constexpr f32 TILE = 36.0f;
        app_rect(app, 16.0f, cy - TILE * 0.5f, TILE, TILE,
                 app_alpha(theme->overlay, theme->dark ? 0.06f : 0.05f), 9.0f);
        UI_TextStyle number = app_text_style(app->fonts.semibold, 14.0f, theme->text);
        app_text_box(app, str8_fmt(app->frame_arena, "%02u", i + 1u), &number, 16.0f,
                     app_baseline_center(app, cy - TILE * 0.5f, TILE, &number), TILE,
                     UI_ALIGN_CENTER);
        app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                 signal.hovered ? theme->text : theme->text_muted, width - 24.0f, cy);
        (void) quest_state_pill(app, q, width - 48.0f, cy);
        f32 tx = 68.0f;
        f32 text_w = quest_row_text_width(width, quest_state_width(app, q));
        Str8 origin = quest_origin_text(app, q);
        Str8 detail = common.len > 0 && str8_equal(origin, common)
                          ? S8("Objetiva")
                          : str8_fmt(app->frame_arena, "Objetiva · %.*s", (int) origin.len,
                                     (const char *) origin.data);
        f32 base = H * 0.5f - 3.0f - QUEST_ROW_LINE * 0.5f * (f32) (lines - 1u);
        quest_row_title(app, statement, lines, tx, base, text_w);
        app_text_box(app, detail, &app->text.row_meta, tx,
                     base + 19.0f + QUEST_ROW_LINE * (f32) (lines - 1u), text_w, UI_ALIGN_START);
    }
    if (signal.clicked) {
        quest_nav(app, APP_QUEST_ACT_PRACTICE, (i32) i);
    }
}

// Uma discursiva na lista do tópico, na mesma linha das objetivas (tudo junto, com o desenho que
// separa): no quadrado do número, o ícone do tipo; o título; "Redação · 20 a 30 linhas · 60 min ·
// Gerada por IA"; o selo do estado (discursivas.c) e a seta. O título é inteiro, em até três linhas
// (`lines`). O clique abre a página dela, e o voltar traz de volta a este ponto da lista.
static void quest_disc_row(App *app, const Db_DiscursiveSummary *s, u32 i, u32 lines, f32 width,
                           bool rule)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    f32 H = QUEST_ROW_H + QUEST_ROW_LINE * (f32) (lines - 1u);
    UI_Id id = ui_id_index(ui, S8("questao"), i);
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
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = s->title});
        f32 cy = H * 0.5f;
        if (rule) {
            app_rect(app, 68.0f, 0.0f, width - 84.0f, 1.0f, theme->hairline, 0.0f);
        }
        constexpr f32 TILE = 36.0f;
        app_rect(app, 16.0f, cy - TILE * 0.5f, TILE, TILE,
                 app_alpha(theme->overlay, theme->dark ? 0.06f : 0.05f), 9.0f);
        app_icon(app, app->icons[disc_kind_icon(s->kind)], 18.0f, theme->text, 16.0f + TILE * 0.5f,
                 cy);
        app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                 signal.hovered ? theme->text : theme->text_muted, width - 24.0f, cy);
        (void) disc_state_seal(app, s, width - 48.0f, cy);
        f32 text_w = quest_disc_text_width(app, width);
        Str8List parts = {0};
        str8_list_push(arena, &parts, db_discursive_kind_label(s->kind));
        Str8 sheet = disc_sheet_rule(arena, s->lines_min, s->lines_max, s->minutes);
        if (sheet.len > 0) {
            str8_list_push(arena, &parts, sheet);
        }
        str8_list_push(arena, &parts, s->origin_name);
        Str8 detail = str8_list_join(arena, &parts, S8(" · "));
        f32 tx = 68.0f;
        f32 base = H * 0.5f - 3.0f - QUEST_ROW_LINE * 0.5f * (f32) (lines - 1u);
        quest_row_title(app, s->title, lines, tx, base, text_w);
        app_text_box(app, detail, &app->text.row_meta, tx,
                     base + 19.0f + QUEST_ROW_LINE * (f32) (lines - 1u), text_w, UI_ALIGN_START);
    }
    if (signal.clicked) {
        disc_request_open(app, s->key);
        app->quest.home_scroll = ui_scroll(ui, app->content_id).offset;
    }
}

// A altura do separador de um subtópico na lista do assunto (48, da escala).
static constexpr f32 QUEST_GROUP_H = 48.0f;

// O separador de um subtópico: a seta, o nome dele e, à direita, "5 questões · 3 respondidas"; a
// linha fina em cima quando vem depois de outra coisa. O clique (ou Enter) recolhe e abre as
// questões dele.
static void quest_group_row(App *app, const App_QuestGroup *g, const Db_QuestionList *list,
                            const Db_DiscursiveList *discs, bool collapsed, f32 width, bool rule)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    constexpr f32 H = QUEST_GROUP_H;
    UI_Id id = ui_id_with(ui_id(ui, S8("subtopico")), hash_str8(g->key, 0));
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
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                        .states = !collapsed ? (u16) UI_SEM_EXPANDED
                                                             : (u16) UI_SEM_COLLAPSED});
        f32 cy = H * 0.5f + (rule ? 3.0f : 0.0f);
        if (rule) {
            app_rect(app, 16.0f, 0.0f, width - 32.0f, 1.0f, theme->divider, 0.0f);
        }
        Color chevron = signal.hovered ? theme->text : theme->text_muted;
        app_icon(app, app->icons[collapsed ? APP_ICON_CHEVRON_RIGHT : APP_ICON_CHEVRON_DOWN], 12.0f,
                 chevron, 16.0f + 18.0f, cy);
        u32 total = g->count + g->disc_count;
        u32 answered = 0;
        for (u32 i = g->first; i < g->first + g->count; i++) {
            answered += list->questions[i].answered ? 1u : 0u;
        }
        for (u32 i = g->disc_first; i < g->disc_first + g->disc_count; i++) {
            answered += discs->items[i].state != DB_DISC_NONE ? 1u : 0u;
        }
        Str8 meta = app_format_count(arena, total, "questão", "questões");
        if (answered > 0) {
            meta = str8_fmt(arena, "%.*s · %u %s", (int) meta.len, (const char *) meta.data,
                            answered, answered == 1 ? "respondida" : "respondidas");
        }
        UI_TextStyle small = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        f32 meta_w = app_measure(&small, meta);
        app_text_box(app, meta, &small, width - 20.0f - meta_w,
                     app_baseline_center(app, cy - 10.0f, 20.0f, &small), meta_w + 1.0f,
                     UI_ALIGN_START);
        UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text);
        app_text_box(app, g->name, &name, 52.0f, app_baseline_center(app, cy - 10.0f, 20.0f, &name),
                     width - 52.0f - meta_w - 40.0f, UI_ALIGN_START);
    }
    if (signal.clicked) {
        quest_group_toggle(&app->quest, g->key);
        app_request_frame(app);
    }
}

// Uma entrada da lista do assunto: o separador de um subtópico, uma objetiva ou uma discursiva.
typedef struct Quest_ListEntry {
    u8 kind; // 0 o separador, 1 a objetiva, 2 a discursiva
    u32 index;
} Quest_ListEntry;

// As questões de um tópico num cartão sem borda, separadas pela linha fina e agrupadas pelos
// subtópicos (App_Quest.groups): as do assunto em geral primeiro, sem separador; depois cada
// subtópico, com o separador que recolhe e abre, as objetivas e então as discursivas. Um tópico
// pode ter centenas: a lista monta só as visíveis (ui_list_*); a focada fica sempre montada.
static void quest_question_rows(App *app, const Db_QuestionList *list,
                                const Db_DiscursiveList *discs, Str8 common, f32 width)
{
    UI_State *ui = app->ui;
    const App_Quest *q = &app->quest;
    UI_Style card = app_card_style(app, width, 1.0f);
    card.padding = (UI_Edges) {.top = 4.0f, .bottom = 4.0f};
    // Sem os grupos (a carga falhou no meio), um grupo só com tudo.
    App_QuestGroup whole = {.general = true, .count = list->count, .disc_count = discs->count};
    const App_QuestGroup *groups = q->group_count > 0 ? q->groups : &whole;
    u32 group_count = q->group_count > 0 ? q->group_count : 1u;
    u32 capacity = list->count + discs->count + group_count;
    Quest_ListEntry *entries = PUSH_ARRAY(app->frame_arena, Quest_ListEntry, MAX(capacity, 1u));
    f32 *heights = PUSH_ARRAY(app->frame_arena, f32, MAX(capacity, 1u));
    u32 *lines = PUSH_ARRAY(app->frame_arena, u32, MAX(capacity, 1u));
    f32 disc_w = quest_disc_text_width(app, width);
    u32 count = 0;
    for (u32 g = 0; g < group_count; g++) {
        const App_QuestGroup *group = &groups[g];
        if (!group->general) {
            heights[count] = QUEST_GROUP_H + (count > 0 ? 6.0f : 0.0f);
            entries[count++] = (Quest_ListEntry) {.kind = 0, .index = g};
            if (quest_group_collapsed(q, group->key)) {
                continue;
            }
        }
        // A altura pelo conteúdo: a medida que o desenho usa (Codex: a lista virtual, o foco e a
        // rolagem precisam da mesma).
        for (u32 i = group->first; i < group->first + group->count; i++) {
            const Db_Question *question = &list->questions[i];
            lines[count] =
                quest_excerpt_lines(app, quest_plain(app->frame_arena, question->statement),
                                    quest_row_text_width(width, quest_state_width(app, question)));
            heights[count] = QUEST_ROW_H + QUEST_ROW_LINE * (f32) (lines[count] - 1u);
            entries[count++] = (Quest_ListEntry) {.kind = 1, .index = i};
        }
        for (u32 i = group->disc_first; i < group->disc_first + group->disc_count; i++) {
            lines[count] = MAX(1u, quest_title_lines(app, discs->items[i].title, disc_w));
            heights[count] = QUEST_ROW_H + QUEST_ROW_LINE * (f32) (lines[count] - 1u);
            entries[count++] = (Quest_ListEntry) {.kind = 2, .index = i};
        }
    }
    UI_Id focus = ui_focus_id(ui);
    UI_NODE(ui, 0, 0, &card)
    {
        UI_List rows = ui_list_begin(
            ui, ui_id(ui, S8("questoes-lista")),
            &(UI_ListParams) {.scroll = app->content_id, .heights = heights, .count = count},
            &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN});
        for (u32 k = 0; k < count; k++) {
            const Quest_ListEntry *e = &entries[k];
            bool rule =
                k > 0 && entries[k - 1].kind != 0; // depois de outra linha, não do separador
            u32 slot = e->kind == 2 ? list->count + e->index : e->index;
            UI_Id id = e->kind == 0 ? ui_id_with(ui_id(ui, S8("subtopico")),
                                                 hash_str8(groups[e->index].key, 0))
                                    : ui_id_index(ui, S8("questao"), slot);
            if (!ui_list_item(ui, &rows, k, id == focus)) {
                continue;
            }
            if (e->kind == 0) {
                const App_QuestGroup *group = &groups[e->index];
                quest_group_row(app, group, list, discs, quest_group_collapsed(q, group->key),
                                width, k > 0);
            } else if (e->kind == 1) {
                quest_question_row(app, list, e->index, lines[k], common, width, rule);
            } else {
                quest_disc_row(app, &discs->items[e->index], slot, lines[k], width, rule);
            }
        }
        ui_list_end(ui);
    }
}

// O título de uma lista (o tópico), o resumo com o ícone embaixo, a nota média das discursivas
// numa linha a mais (`note`, vazia = nenhuma) e, à direita, o botão cheio da ação ("Praticar
// objetivas"; vazia = nenhum). Devolve true no clique do botão.
static bool quest_list_head(App *app, Str8 title, Str8 summary, Str8 note, Str8 action,
                            bool primary, f32 width)
{
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    f32 w = action.len > 0 ? 26.0f + 12.0f + 8.0f + app_measure(&app->text.button, action) + 20.0f
                           : 0.0f;
    f32 limit = width - w - 24.0f;
    // O título inteiro, em até três linhas; o resto desce junto.
    f32 line = compact ? 30.0f : 36.0f;
    u32 lines = quest_wrap_count(&app->text.page_title, title, limit, 3u);
    f32 extra = line * (f32) (lines - 1u);
    f32 base = (compact ? 56.0f : 66.0f) + extra;
    f32 height = base + (note.len > 0 ? 20.0f : 0.0f);
    bool clicked = false;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        App_Button button = {
            .kind = primary ? APP_BUTTON_PRIMARY : APP_BUTTON_SECONDARY,
            .icon = app->icons[APP_ICON_PLAY],
            .icon_size = 11.0f,
            .label = action,
            .text = &app->text.button,
            .box = app_place(width - w, (height - QUEST_BUTTON_H) * 0.5f, w, QUEST_BUTTON_H),
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (action.len > 0) {
            clicked = app_button(app, ui_id(app->ui, S8("praticar")), &button).clicked;
        }
        quest_title_block(app, &app->text.page_title, line, title, lines, 0.0f,
                          compact ? 26.0f : 32.0f, limit);
        app_icon(app, app->icons[APP_ICON_RECTANGLE_LIST], 12.0f, theme->text_muted, 7.0f,
                 (compact ? 44.0f : 53.0f) + extra);
        f32 summary_y = (compact ? 48.0f : 57.0f) + extra;
        app_text_box(app, summary, &app->text.page_subtitle, 22.0f, summary_y, limit - 22.0f,
                     UI_ALIGN_START);
        if (note.len > 0) {
            UI_TextStyle small =
                app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text_muted);
            app_text_box(app, note, &small, 22.0f, summary_y + 20.0f, limit - 22.0f,
                         UI_ALIGN_START);
        }
    }
    return clicked;
}

// "8 questões · 3 respondidas · 66% de acerto" de um tópico: os mesmos números do cartão dele (a
// primeira tentativa de cada questão, D9), não os da lista, que mostra a última tentativa.
static Str8 quest_list_summary(App *app, const Db_QuestionTopicRow *topic)
{
    Arena *arena = app->frame_arena;
    Str8 text = app_format_count(arena, topic->total, "questão", "questões");
    if (topic->done > 0) {
        Str8 done = quest_done_text(arena, topic->done, topic->graded, topic->correct);
        text = str8_fmt(arena, "%.*s · %.*s", (int) text.len, (const char *) text.data,
                        (int) done.len, (const char *) done.data);
    }
    return text;
}

// O primeiro índice da lista sem resposta (para começar por ele); 0 se todas têm.
static u32 quest_first_open(const Db_QuestionList *list)
{
    for (u32 i = 0; i < list->count; i++) {
        if (!list->questions[i].answered) {
            return i;
        }
    }
    return 0;
}

static void quest_stock(App *app, const Db_QuestionsHome *home, f32 width)
{
    App_Quest *q = &app->quest;
    const Db_QuestionTopicRow *topic = quest_nav_topic(q);
    if (topic == nullptr) {
        quest_stock_materias(app, home, width);
        return;
    }
    // A página do tópico: o voltar à matéria, o título, o resumo e "Iniciar prática", e as
    // questões.
    const Db_QuestionMateriaRow *materia = &home->materias[q->nav_materia];
    if (app_back_link_in(app, ui_id(app->ui, S8("acima")), materia->name, width)) {
        quest_nav(app, APP_QUEST_ACT_HOME_UP, 0);
    }
    app_space_y(app, APP_SPACE_2);
    const Db_QuestionList *list = &q->topic_list;
    Str8 title = topic->general ? S8("Geral") : topic->name;
    if (q->list_error.len > 0) {
        // O tópico continua dito: a falha é dele (sobrava só o voltar à matéria).
        (void) quest_list_head(app, title, quest_list_summary(app, topic), (Str8) {0}, (Str8) {0},
                               false, width);
        app_space_y(app, APP_SPACE_4);
        if (app_empty_block(app, S8("Não foi possível ler as questões"),
                            app_failure_reason(app->frame_arena, q->list_error, true),
                            app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                .clicked) {
            quest_nav(app, APP_QUEST_ACT_HOME_TOPIC, q->nav_topic); // relê o tópico
        }
        return;
    }
    const Db_DiscursiveList *discs = &q->topic_discs;
    if (list->count == 0 && discs->count == 0) {
        (void) quest_list_head(app, title, quest_list_summary(app, topic), (Str8) {0}, (Str8) {0},
                               false, width);
        app_space_y(app, APP_SPACE_4);
        (void) app_empty_block(app, S8("Sem questões neste tópico"),
                               S8("Peça ao agente questões sobre este tópico."), (App_Icon) {0},
                               (Str8) {0});
        return;
    }
    // A prática resolve só as objetivas (as discursivas abrem a página delas).
    if (quest_list_head(app, title, quest_list_summary(app, topic),
                        quest_essay_note(app->frame_arena, topic->essays),
                        list->count > 0 ? S8("Praticar objetivas") : (Str8) {0}, true, width)) {
        quest_nav(app, APP_QUEST_ACT_PRACTICE, (i32) quest_first_open(list));
    }
    app_space_y(app, APP_SPACE_4);
    Str8 common = quest_common_origin(app, list);
    if (common.len > 0) {
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(20.0f)})
        {
            app_text_box(app, quest_common_origin_note(app, list), &app->text.row_meta, 0.0f,
                         app_baseline_center(app, 0.0f, 20.0f, &app->text.row_meta), width,
                         UI_ALIGN_START);
        }
        app_space_y(app, APP_SPACE_4);
    }
    quest_question_rows(app, list, discs, common, width);
}

// ---- Histórico ----------------------------------------------------------------------------------

// O estado de uma bateria do histórico (o percentual das objetivas nunca passa por resultado de uma
// bateria com discursivas longas): por começar, "8 questões" (muted); no meio, "3 de 8
// respondidas"; com uma longa esperando o agente, "Todas respondidas · 1 aguardando correção"
// (`info`); esses três em texto, sem pílula (o que ainda não é resultado não ganha selo). Terminada
// com longas, o selo "Nota 7,40 de 10"; só com objetivas e curtas, o selo "6 de 8 · 75%" na cor do
// acerto.
typedef struct Quest_BatteryState {
    Str8 label;
    bool seal;
    App_IconId icon;
    Color ink, tone;
} Quest_BatteryState;

static Quest_BatteryState quest_battery_state(App *app, const Db_BatterySummary *s)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    u32 items = app_battery_items(s);
    u32 answered = app_battery_answered(s);
    u32 graded = app_battery_graded(s);
    u32 correct = app_battery_correct(s);
    bool finished = answered >= items && items > 0;
    u32 waiting = s->discursives_answered - MIN(s->discursives_done, s->discursives_answered);
    u32 essays = s->discursives - MIN(s->short_graded, s->discursives); // terminada: as longas
    if (finished && waiting > 0) {
        return (Quest_BatteryState) {
            .label = str8_fmt(arena, "Todas respondidas · %u aguardando correção", waiting),
            .ink = app_tone_style(theme, APP_TONE_INFO).text};
    }
    if (finished && (essays > 0 ? s->points_max > 0 : graded > 0)) {
        u32 percent =
            essays > 0 ? (u32) (s->points * 100 / s->points_max) : app_percent(correct, graded);
        Color tone = percent >= 70 ? 0 : percent >= 50 ? theme->warn : theme->danger;
        Str8 grade = quest_end_grade(arena, s->points, s->points_max);
        return (Quest_BatteryState) {
            .label = essays > 0 ? str8_fmt(arena, "Nota %.*s de 10", (int) grade.len,
                                           (const char *) grade.data)
                                : str8_fmt(arena, "%u de %u · %u%%", correct, graded, percent),
            .seal = true,
            .icon = essays > 0 ? APP_ICON_CHART_COLUMN : APP_ICON_CIRCLE_CHECK,
            .ink = color_a(tone) > 0 ? tone : theme->text,
            .tone = tone};
    }
    if (answered > 0) {
        return (Quest_BatteryState) {
            .label = str8_fmt(arena, "%u de %u respondidas", answered, items), .ink = theme->text};
    }
    return (Quest_BatteryState) {.label = app_format_count(arena, items, "questão", "questões"),
                                 .ink = theme->text_muted};
}

// A largura do estado (o selo, ou o texto em Medium 13).
static f32 quest_battery_state_width(const App *app, const Quest_BatteryState *st)
{
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_META, st->ink);
    return st->seal ? app_seal_width(app, st->label) : app_measure(&style, st->label);
}

// Uma bateria do histórico no cartão: o ladrilho, o título (inteiro, até três linhas: a linha de
// 68 dp cresce 22 por linha), o apoio, o estado (quest_battery_state) e a seta. O clique abre a
// bateria.
static void quest_battery_row(App *app, const Db_BatterySummary *s, u32 index, Str8 detail,
                              f32 width, bool first)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Quest_BatteryState state = quest_battery_state(app, s);
    f32 state_w = quest_battery_state_width(app, &state);
    f32 text_w = MAX(80.0f, width - 48.0f - state_w - 24.0f - 68.0f);
    u32 lines = MAX(1u, quest_title_lines(app, s->title, text_w));
    f32 H = 68.0f + QUEST_ROW_LINE * (f32) (lines - 1u);
    UI_Id id = ui_id_index(ui, S8("bateria"), index);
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
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = s->title});
        f32 cy = H * 0.5f;
        if (!first) {
            app_rect(app, 68.0f, 0.0f, width - 84.0f, 1.0f, theme->hairline, 0.0f);
        }
        constexpr f32 TILE = 36.0f;
        app_rect(app, 16.0f, cy - TILE * 0.5f, TILE, TILE,
                 app_alpha(theme->overlay, theme->dark ? 0.06f : 0.05f), 9.0f);
        app_icon(app, app->icons[APP_ICON_CLIPBOARD_LIST], 15.0f, theme->text_muted,
                 16.0f + TILE * 0.5f, cy);
        app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                 signal.hovered ? theme->text : theme->text_muted, width - 24.0f, cy);
        f32 right = width - 48.0f;
        if (state.seal) {
            (void) app_seal(app, state.label, state.icon, state.ink, state.tone, right, cy);
        } else {
            UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_META, state.ink);
            app_text_fit(
                app, state.label, &style, right - state_w,
                app_baseline_center(app, cy - APP_SEAL_HEIGHT * 0.5f, APP_SEAL_HEIGHT, &style));
        }
        f32 tx = 68.0f;
        f32 base = cy - 3.0f - QUEST_ROW_LINE * 0.5f * (f32) (lines - 1u);
        quest_row_title(app, s->title, lines, tx, base, text_w);
        app_text_box(app, detail, &app->text.row_meta, tx,
                     base + 19.0f + QUEST_ROW_LINE * (f32) (lines - 1u), text_w, UI_ALIGN_START);
    }
    if (signal.clicked) {
        quest_request_battery(app, s->key);
        app->quest.request_review = false;
    }
}

// O título de um grupo do histórico ("No cronograma de hoje", "Outras baterias") com a contagem.
static void quest_history_title(App *app, App_IconId icon, Str8 title, u32 count, f32 width)
{
    quest_section_title(
        app, 0, icon,
        str8_fmt(app->frame_arena, "%.*s · %u", (int) title.len, (const char *) title.data, count),
        width);
    app_space_y(app, APP_SPACE_2);
}

// O histórico: as baterias do cronograma de hoje (as dos blocos do dia) e as outras com tentativa,
// cada grupo num cartão sem borda ("Anteriores" punha nele uma bateria de hoje, avulsa). Os tempos
// na convenção do app: "~1 h 15 min previstos", "18 min 42 s".
static void quest_history_tab(App *app, const Db_QuestionsHome *home, f32 width)
{
    Arena *arena = app->frame_arena;
    UI_Style card = app_card_style(app, width, 1.0f);
    card.padding = (UI_Edges) {.top = 4.0f, .bottom = 4.0f};
    if (home->today_count > 0) {
        quest_history_title(app, APP_ICON_CALENDAR_DAYS, S8("No cronograma de hoje"),
                            home->today_count, width);
        UI_NODE(app->ui, 0, 0, &card)
        {
            for (u32 i = 0; i < home->today_count; i++) {
                const Db_BatterySummary *s = &home->today[i];
                Str8 materia = quest_materia_name(app, s->materia);
                Str8 planned = app_format_minutes(arena, s->planned_minutes);
                Str8 detail =
                    s->planned_minutes > 0
                        ? str8_fmt(arena, "%.*s%s~%.*s previstos", (int) materia.len,
                                   (const char *) materia.data, materia.len > 0 ? " · " : "",
                                   (int) planned.len, (const char *) planned.data)
                        : materia;
                quest_battery_row(app, s, i, detail, width, i == 0);
            }
        }
        app_space_y(app, APP_SPACE_6);
    }
    quest_history_title(app, APP_ICON_CLOCK, S8("Outras baterias"), home->history_count, width);
    if (home->history_count == 0) {
        UI_TextStyle empty = app->text.row_body;
        empty.color = app->theme->text_muted;
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
        {
            ui_text(app->ui,
                    home->today_count > 0
                        ? S8("Nenhuma outra bateria iniciada.")
                        : S8("Nenhuma bateria iniciada. Escolha questões no Acervo para praticar."),
                    &empty);
        }
        if (home->today_count == 0) {
            // O caminho dito, com o atalho (a frase deixava a ação implícita).
            app_space_y(app, APP_SPACE_2);
            UI_TextStyle link = app_text_style(app->fonts.medium, APP_TYPE_META, app->theme->text);
            App_Button go = {
                .kind = APP_BUTTON_GHOST,
                .icon = app->icons[APP_ICON_ARROW_RIGHT],
                .icon_size = 11.0f,
                .icon_after = true,
                .label = S8("Ver acervo"),
                .text = &link,
                .box = {.width = ui_fixed(12.0f + app_measure(&link, S8("Ver acervo")) + 6.0f +
                                          11.0f + 12.0f),
                        .height = ui_fixed(32.0f),
                        .radius = ui_corners_all(APP_BUTTON_RADIUS)},
            };
            if (app_button(app, ui_id(app->ui, S8("ver-acervo")), &go).clicked) {
                quest_nav(app, APP_QUEST_ACT_HOME_TAB, 0);
            }
        }
        return;
    }
    UI_NODE(app->ui, 0, 0, &card)
    {
        for (u32 i = 0; i < home->history_count; i++) {
            const Db_BatterySummary *s = &home->history[i];
            Str8 materia = quest_materia_name(app, s->materia);
            Str8 detail = quest_when(app, s->last_at);
            if (materia.len > 0) {
                detail = str8_fmt(arena, "%.*s%s%.*s", (int) detail.len, (const char *) detail.data,
                                  detail.len > 0 ? " · " : "", (int) materia.len,
                                  (const char *) materia.data);
            }
            i64 spent = s->seconds + s->discursive_seconds; // com a escrita das discursivas
            if (spent > 0) {
                Str8 d = app_format_spent(arena, spent);
                detail = str8_fmt(arena, "%.*s · %.*s", (int) detail.len,
                                  (const char *) detail.data, (int) d.len, (const char *) d.data);
            }
            quest_battery_row(app, s, home->today_count + i, detail, width, i == 0);
        }
    }
}

// ---- A aba -------------------------------------------------------------------------------------

static void quest_home_body(App *app, const Db_QuestionsHome *home, bool ready, f32 width)
{
    App_Quest *q = &app->quest;
    // Com um tópico aberto, a página é dele: sem o cabeçalho geral e as abas, o título do tópico
    // comanda a leitura (eram duas camadas de cabeçalho antes do assunto).
    bool at_questions = q->home_tab == APP_QUEST_TAB_STOCK && quest_nav_topic(q) != nullptr &&
                        home->stock_total > 0;
    if (!at_questions) {
        quest_home_header(app, home, ready);
        app_space_y(app, APP_SPACE_3);
    }
    if (app_state_no_cargo(app, S8("As questões se organizam pelos tópicos do edital.")) ||
        app_state_load_error(app, S8("as questões"), q->home_error)) {
        return;
    }
    if (home->stock_total == 0) {
        (void) app_empty_module(
            app, S8("Nenhuma questão no acervo"),
            S8("Peça ao agente questões de prova ou de treino para os tópicos do edital."),
            &(App_EmptyOffer) {
                .ask = S8("Pedir questões"),
                .ask_key = S8("questoes-vazio"),
                .suggest =
                    {
                        .title = S8("Montar questões?"),
                        .text = S8("O agente escolhe os tópicos pelo seu andamento e monta "
                                   "questões de prova e de treino, que aparecem no acervo."),
                        .action = S8("Montar questões"),
                        .prompt = S8("Monte questões para o edital em estudo: escolha os tópicos "
                                     "pelo meu andamento e pelo plano, prefira questões de prova "
                                     "reais e complete com questões de treino, siga o método do "
                                     "brain e importe as questões no app."),
                        .icon = APP_ICON_RECTANGLE_LIST,
                    },
            });
        return;
    }
    if (at_questions) {
        quest_stock(app, home, width);
        return;
    }
    static const Str8 labels[APP_QUEST_TAB_COUNT] = {APP_STR8_INIT("Acervo"),
                                                     APP_STR8_INIT("Histórico")};
    i32 picked = quest_tabs(app, width, labels, APP_QUEST_TAB_COUNT, q->home_tab);
    if (picked >= 0 && (u32) picked != q->home_tab) {
        quest_nav(app, APP_QUEST_ACT_HOME_TAB, picked);
    }
    const Db_BatterySummary *pending = quest_pending(home);
    if (pending != nullptr) {
        quest_continue_line(app, pending, width);
    }
    app_space_y(app, APP_SPACE_5);
    switch ((App_QuestTab) q->home_tab) {
    case APP_QUEST_TAB_STOCK:
        quest_stock(app, home, width);
        break;
    case APP_QUEST_TAB_HISTORY:
    default:
        quest_history_tab(app, home, width);
        break;
    }
}

static void quest_home(App *app)
{
    App_Quest *q = &app->quest;
    bool ready =
        app->db != nullptr && app->db_error.len == 0 && app->has_cargo && q->home_error.len == 0;
    f32 width = app->layout.column; // a coluna inteira, como o Edital
    UI_Style outer = quest_outer(app);
    UI_Style inner = quest_inner(width);
    UI_NODE(app->ui, 0, 0, &outer)
    {
        UI_NODE(app->ui, 0, 0, &inner) { quest_home_body(app, &q->home, ready, width); }
    }
    if (q->scroll_top) {
        ui_scroll_to(app->ui, app->content_id, 0.0f, ui_motion(0));
        q->scroll_top = false;
    } else if (q->home_scroll >= 0.0f) { // de volta de uma discursiva do tópico
        ui_scroll_to(app->ui, app->content_id, q->home_scroll, ui_motion(0));
        q->home_scroll = -1.0f;
    }
}
