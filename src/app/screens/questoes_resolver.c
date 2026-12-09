// questoes_resolver.c — o resolver (modo treino): uma coluna larga e centrada. De cima para baixo:
// o voltar, o cabeçalho da página (a bateria, a matéria, "Questão 2 de 8" com a barra e as setas),
// a linha da matéria (o ladrilho, o tópico, a dificuldade na percepção do dono e a bandeira de
// revisão), o texto-base e o enunciado (cada um com o seu título), as alternativas em cartões e o
// rodapé da questão (a origem e Pular/Responder). Depois de responder: a explicação da IA num
// quadro sálvia acima das alternativas, as alternativas com as cores e o porquê, e no rodapé o
// resultado ("Resposta: C · Você acertou"), "Ver no edital" e "Próxima questão". A linha "Nesta
// questão · Na bateria · Sequência · Acertos" fica presa ao pé da janela (quest_overlay, chamada
// pela casca). docs/design-visual.md, "Questões".
//
// As discursivas de uma bateria vêm depois das objetivas, na mesma tira (um grupo à parte); a
// discursiva mostrada é a página dela (discursivas.c, App.disc com `embedded`) na coluna dela (842
// dp, ou 760 na curta: a coluna inteira acompanha a questão), com o cabeçalho do resolver em cima e
// Pular ou Próxima questão embaixo.

static f32 disc_column(const App *app);                         // discursivas.c
static void disc_page_body(App *app, f32 width, bool embedded); // discursivas.c

static constexpr f32 QUEST_BUTTON_H = 40.0f;
static constexpr u32 QUEST_STRIP_MAX = 10u; // números da tira do cabeçalho por vez
static constexpr f32 QUEST_FOOTER_H = 44.0f;

typedef struct Quest_Solve {
    App *app;
    Quest_Styles st;
    const Db_Question *question;
    App_QuestSlot *slot;
    bool answered;
    bool judge; // certo/errado
    f32 width;  // a coluna de leitura
} Quest_Solve;

// ---- Alternativas ------------------------------------------------------------------------------

static Quest_AltState quest_alt_state(const Db_Question *q, const App_QuestSlot *slot, u32 i)
{
    if (q->answered) {
        return (i32) i == quest_answer_index(q, q->answer) ? QUEST_ALT_CORRECT : QUEST_ALT_WRONG;
    }
    if ((slot->struck & (1u << i)) != 0) {
        return QUEST_ALT_STRUCK;
    }
    return slot->chosen == (i32) i ? QUEST_ALT_CHOSEN : QUEST_ALT_IDLE;
}

// As alternativas de uma questão, uma linha cada. Antes de responder clicam e focam (o clique
// escolhe em `slot`, que guarda também o que foi riscado) e os ids ficam em App.quest.alt_ids
// para o teclado e o clique direito; respondida, `slot` pode ser nulo. `id_base` separa os ids
// de várias questões na mesma tela (a revisão).
static void quest_alternatives(App *app, const Quest_Styles *st, const Db_Question *question,
                               App_QuestSlot *slot, u32 id_base, f32 width)
{
    bool answered = question->answered;
    bool judge = quest_is_judge(question);
    i32 mine = answered ? quest_answer_index(question, question->attempt.answer) : -1;
    u32 count = quest_choice_count(question);
    for (u32 i = 0; i < count; i++) {
        Quest_AltLine alt = {
            .id = ui_id_index(app->ui, S8("alt"), id_base + i),
            .state = quest_alt_state(question, slot, i),
            .mine = (i32) i == mine,
            .interactive = !answered,
            .width = width,
            .ink_question = question->key,
            .ink_option = i,
        };
        if (judge) {
            alt.letter = i == 0 ? S8("C") : S8("E");
            alt.text = i == 0 ? S8("Certo") : S8("Errado");
        } else {
            alt.letter = question->alternatives[i].letter;
            alt.text = question->alternatives[i].text;
            if (answered) {
                alt.why = question->alternatives[i].explanation;
            }
        }
        if (!answered && i < APP_QUEST_ALT_MAX) {
            app->quest.alt_ids[i] = alt.id;
            if (!judge && str8_equal(alt.letter, question->answer)) {
                app_anchor_node(app, APP_ANCHOR_QUEST_ALT,
                                alt.id); // o cursor do tutorial a escolhe
            }
        }
        if (quest_alt_line(app, st, &alt).clicked && !answered) {
            slot->chosen = (i32) i;
        }
    }
}

// ---- Cabeçalho ---------------------------------------------------------------------------------

// Um botão quadrado de 30 dp com um ícone (as setas do cabeçalho) em (x, y). Devolve o clique.
static bool quest_icon_button(App *app, UI_Id id, App_IconId icon, Str8 name, f32 x, f32 y,
                              bool disabled)
{
    App_Button button = {
        .name = name,
        .kind = APP_BUTTON_SECONDARY,
        .icon = app->icons[icon],
        .icon_size = 12.0f,
        .text = &app->text.button,
        .box = app_place(x, y, 30.0f, 30.0f),
        .flags = UI_NODE_ABSOLUTE | (disabled ? UI_NODE_DISABLED : 0u),
    };
    button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    if (disabled) {
        button.box.fade = 0.55f;
    }
    return app_button(app, id, &button).clicked;
}

// A janela da tira de números: quantos aparecem (no máximo QUEST_STRIP_MAX e `fit`, os que cabem) e
// o primeiro em `first`, com a questão `current` no meio quando há mais questões que lugares.
static u32 quest_strip_window(u32 count, u32 current, u32 fit, u32 *first)
{
    u32 shown = MIN(MIN(fit, QUEST_STRIP_MAX), count);
    *first = 0;
    if (count > shown) {
        *first = current >= shown / 2u ? current - shown / 2u : 0;
        *first = MIN(*first, count - shown);
    }
    return shown;
}

// O que um quadradinho da tira diz no leitor de tela e na dica (a cor sozinha não basta): "Questão
// 2 · errada · marcada para revisar".
static Str8 quest_tile_name(App *app, u32 number, Str8 state, bool marked)
{
    return str8_fmt(app->frame_arena, "Questão %u · %.*s%s", number, (int) state.len,
                    (const char *) state.data, marked ? " · marcada para revisar" : "");
}

// O nome e a dica de um quadradinho (dentro do nó dele).
static void quest_tile_label(App *app, UI_Id id, bool hovered, bool current, Str8 name)
{
    ui_semantic(app->ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                         .name = name,
                                         .states = current ? (u16) UI_SEM_SELECTED : 0});
    app_tip(app, id, hovered, APP_TIP_BELOW, 30.0f, 30.0f, 8.0f, name, (Str8) {0});
}

// O quadradinho de uma questão na tira do cabeçalho (30 dp em x, y): o número, verde se a
// resposta foi certa, vermelho se errada e neutro sem resposta; marcada para revisão, só o número
// fica amarelo (o quadradinho continua na cor do resultado); a mostrada com a borda do acento.
// Devolve o clique.
static bool quest_number_tile(App *app, UI_Id id, u32 number, const Db_Question *question,
                              bool current, f32 x, f32 y)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    constexpr f32 SIZE = 30.0f;
    Color fill = app_alpha(theme->overlay, theme->dark ? 0.05f : 0.045f);
    Color border = app_alpha(theme->overlay, theme->dark ? 0.10f : 0.12f);
    UI_TextStyle style = app_text_style(app->fonts.semibold, 13.0f, theme->text_muted);
    if (question->answered) {
        Color tone = question->attempt.correct ? theme->accent : theme->danger;
        fill = app_alpha(tone, theme->dark ? 0.20f : 0.16f);
        border = app_alpha(tone, 0.45f);
        style.color =
            app_tone_style(theme, question->attempt.correct ? APP_TONE_CORRECT : APP_TONE_WRONG)
                .text;
    }
    if (current) {
        border = theme->text; // a mostrada: o contorno neutro
        style.color = question->answered ? style.color : theme->text;
    }
    if (question->marked_at.len > 0) {
        style.color = theme->warn; // a marca: só o número
    }
    UI_Style box = app_place(x, y, SIZE, SIZE);
    box.background =
        color_mix(fill, app_alpha(theme->overlay, 0.10f), signal.hovered && !current ? 0.5f : 0.0f);
    box.border_color = border;
    box.border_width = current ? 2.0f : 1.0f;
    box.radius = ui_corners_all(APP_ROW_RADIUS);
    box.focus_ring = (UI_FocusRing) {.radius = APP_ROW_RADIUS + 2.0f};
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        Str8 state = !question->answered         ? S8("sem resposta")
                     : question->attempt.correct ? S8("certa")
                                                 : S8("errada");
        quest_tile_label(app, id, signal.hovered, current,
                         quest_tile_name(app, number, state, question->marked_at.len > 0));
        app_text_box(app, str8_fmt(app->frame_arena, "%u", number), &style, 0.0f,
                     app_baseline_center(app, 0.0f, SIZE, &style), SIZE, UI_ALIGN_CENTER);
    }
    return signal.clicked;
}

// O quadradinho de uma discursiva na tira (o grupo depois das objetivas): o número, neutro sem
// resposta; sálvia esperando a correção; a curta na cor da conferência; a longa corrigida na cor da
// nota (o verde não vem sozinho: a nota diz o resultado). Marcada, o número em âmbar.
static bool quest_disc_tile(App *app, UI_Id id, u32 number, const Db_DiscursiveSummary *disc,
                            bool current, f32 x, f32 y)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    constexpr f32 SIZE = 30.0f;
    Color fill = app_alpha(theme->overlay, theme->dark ? 0.05f : 0.045f);
    Color border = app_alpha(theme->overlay, theme->dark ? 0.10f : 0.12f);
    UI_TextStyle style = app_text_style(app->fonts.semibold, 13.0f, theme->text_muted);
    Color tone = {0};
    bool toned = true;
    switch (disc->state) {
    case DB_DISC_NONE:
        toned = false;
        break;
    case DB_DISC_PENDING:
        tone = app_tone_style(theme, APP_TONE_INFO).text;
        break;
    case DB_DISC_CHECKED:
    case DB_DISC_CORRECTED:
        tone = disc->grade_max > 0 ? disc_grade_color(theme, disc->grade, disc->grade_max)
               : disc->verdict == DB_VERDICT_RIGHT   ? theme->accent
               : disc->verdict == DB_VERDICT_PARTIAL ? theme->warn
                                                     : theme->danger;
        break;
    }
    if (toned) {
        fill = app_alpha(tone, theme->dark ? 0.20f : 0.16f);
        border = app_alpha(tone, 0.45f);
        style.color = tone;
    }
    if (current) {
        border = theme->text;
        style.color = toned ? style.color : theme->text;
    }
    if (disc->marked_at.len > 0) {
        style.color = theme->warn;
    }
    UI_Style box = app_place(x, y, SIZE, SIZE);
    box.background =
        color_mix(fill, app_alpha(theme->overlay, 0.10f), signal.hovered && !current ? 0.5f : 0.0f);
    box.border_color = border;
    box.border_width = current ? 2.0f : 1.0f;
    box.radius = ui_corners_all(APP_ROW_RADIUS);
    box.focus_ring = (UI_FocusRing) {.radius = APP_ROW_RADIUS + 2.0f};
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        Str8 state = S8("sem resposta");
        if (disc->state == DB_DISC_PENDING) {
            state = S8("aguardando correção");
        } else if (disc->state != DB_DISC_NONE && disc->grade_max > 0) {
            Str8 grade = disc_grade_text(app->frame_arena, disc->grade);
            Str8 max = disc_grade_text(app->frame_arena, disc->grade_max);
            state = str8_fmt(app->frame_arena, "nota %.*s de %.*s", (int) grade.len,
                             (const char *) grade.data, (int) max.len, (const char *) max.data);
        } else if (disc->state != DB_DISC_NONE) {
            state = disc->verdict == DB_VERDICT_RIGHT     ? S8("certa")
                    : disc->verdict == DB_VERDICT_PARTIAL ? S8("parcial")
                    : disc->verdict == DB_VERDICT_WRONG   ? S8("errada")
                                                          : S8("corrigida");
        }
        quest_tile_label(app, id, signal.hovered, current,
                         quest_tile_name(app, number, state, disc->marked_at.len > 0));
        app_text_box(app, str8_fmt(app->frame_arena, "%u", number), &style, 0.0f,
                     app_baseline_center(app, 0.0f, SIZE, &style), SIZE, UI_ALIGN_CENTER);
    }
    return signal.clicked;
}

// O cabeçalho da página: o ícone, o título da bateria (ou do tópico da prática) e "Matéria ·
// treino"; à direita, "Questão 3 de 8", o cronômetro da bateria (o relógio e o tempo gasto nela,
// que anda enquanto a questão mostrada não tem resposta) e a tira das questões (o número de cada
// uma na cor do resultado, a mostrada em destaque; clicar vai a ela) entre as setas da anterior e
// da próxima. Com muitas questões, a tira mostra uma janela em volta da mostrada.
static void quest_solve_header(Quest_Solve *s)
{
    App *app = s->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Quest *q = &app->quest;
    const Db_BatterySummary *sum = &q->battery.summary;
    Arena *arena = app->frame_arena;
    bool compact = app->layout.compact;
    f32 width = s->width;
    f32 height = compact ? 60.0f : 66.0f;
    const Db_DiscursiveSummary *disc = quest_disc_slot(q, q->current);
    Str8 materia = quest_materia_name(
        app, sum->materia.len > 0 ? sum->materia
                                  : (disc != nullptr ? disc->materia : s->question->materia));
    u32 to_review = q->reviewing ? quest_review_count(q) : 0u;
    Str8 kind = q->reviewing             ? str8_fmt(arena, "%u para rever nesta bateria", to_review)
                : sum->block_key.len > 0 ? S8("bateria do dia")
                                         : (q->practice ? S8("prática") : S8("treino"));
    Str8 subtitle = materia.len > 0 ? str8_fmt(arena, "%.*s · %.*s", (int) materia.len,
                                               (const char *) materia.data, (int) kind.len,
                                               (const char *) kind.data)
                                    : kind;
    if (disc != nullptr) { // a discursiva: o tipo e o valor dela ("Redação · 4 pontos")
        Str8 type = db_discursive_kind_label(disc->kind);
        Str8 points = disc_grade_text(arena, disc->value);
        subtitle = str8_fmt(arena, "%.*s · %.*s %s", (int) type.len, (const char *) type.data,
                            (int) points.len, (const char *) points.data,
                            disc->value == 100 ? "ponto" : "pontos");
    }
    u32 count = quest_slot_count(q);
    u32 objective = q->battery.question_count;
    constexpr f32 TILE = 30.0f;
    constexpr f32 STEP = TILE + 6.0f;
    constexpr f32 GROUP_GAP = 12.0f; // entre as objetivas e as discursivas
    // Abaixo de 900 dp de coluna, duas faixas: o título e o subtítulo em cima; 16 dp abaixo, a
    // posição, o relógio e a tira, com a largura toda. Numa faixa só, a tira deixa ao menos metade
    // da coluna para o título.
    bool stacked = width < 900.0f;
    f32 band_y = stacked ? height + 16.0f : 0.0f; // o topo da faixa da tira
    f32 room = (stacked ? width : width * 0.5f) - 2.0f * (TILE + 8.0f) -
               (count > objective ? GROUP_GAP : 0.0f);
    u32 first = 0;
    u32 shown = quest_strip_window(count, q->current, (u32) MAX(1.0f, floorf((room + 6.0f) / STEP)),
                                   &first);
    bool split = first < objective && first + shown > objective; // a janela pega os dois grupos
    f32 strip_w = (TILE + 8.0f) * 2.0f + (f32) shown * STEP - 6.0f + (split ? GROUP_GAP : 0.0f);
    f32 strip_x = width - strip_w;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(band_y + height)})
    {
        f32 icon = compact ? 24.0f : 30.0f;
        app_icon(app, app->icons[APP_ICON_RECTANGLE_LIST], icon, theme->text_muted,
                 icon * 0.5f + 4.0f, height * 0.5f);
        f32 tx = icon + (compact ? 22.0f : 28.0f);
        f32 limit = stacked ? width : strip_x - 32.0f;
        app_text_box(app, sum->title, &app->text.page_title, tx, height * 0.5f - 5.0f, limit - tx,
                     UI_ALIGN_START);
        app_text_box(app, subtitle, &app->text.page_subtitle, tx, height * 0.5f + 19.0f, limit - tx,
                     UI_ALIGN_START);
        UI_TextStyle label = app_text_style(app->fonts.semibold, 14.0f, theme->text);
        Str8 where = str8_fmt(arena, "Questão %u de %u", q->current + 1u, count);
        app_text_fit(app, where, &label, strip_x + TILE + 8.0f, band_y + 15.0f);
        if (!q->practice) { // a prática não tem cronômetro; pausado, o relógio fica apagado
            UI_TextStyle clock = app_text_style(app->fonts.semibold, 14.0f,
                                                q->paused ? theme->text_muted : theme->text);
            Str8 spent = quest_clock(arena, quest_battery_seconds(app));
            f32 clock_x = width - app_measure(&clock, spent);
            app_text_fit(app, spent, &clock, clock_x, band_y + 15.0f);
            app_icon(app, app->icons[q->paused ? APP_ICON_CIRCLE_PAUSE : APP_ICON_CLOCK], 13.0f,
                     theme->text_muted, clock_x - 12.0f,
                     band_y + 15.0f - app_cap(app, &clock) * 0.5f);
        }
        f32 y = band_y + height - TILE - 4.0f;
        if (quest_icon_button(app, ui_id(ui, S8("anterior")), APP_ICON_CHEVRON_LEFT,
                              S8("Questão anterior"), strip_x, y, q->current == 0)) {
            q->act = APP_QUEST_ACT_GOTO;
            q->act_arg = (i32) q->current - 1;
        }
        f32 x = strip_x + TILE + 8.0f;
        for (u32 i = first; i < first + shown; i++) {
            if (i == objective && i > first) {
                x += GROUP_GAP;
            }
            UI_Id tile = ui_id_index(ui, S8("numero"), i);
            const Db_DiscursiveSummary *slot = quest_disc_slot(q, i);
            bool clicked = slot != nullptr
                               ? quest_disc_tile(app, tile, i + 1u, slot, i == q->current, x, y)
                               : quest_number_tile(app, tile, i + 1u, &q->battery.questions[i],
                                                   i == q->current, x, y);
            if (clicked && i != q->current) {
                q->act = APP_QUEST_ACT_GOTO;
                q->act_arg = (i32) i;
            }
            x += STEP;
        }
        if (quest_icon_button(app, ui_id(ui, S8("seguinte")), APP_ICON_CHEVRON_RIGHT,
                              S8("Próxima questão"), x - 6.0f + 8.0f, y,
                              q->current + 1u >= count)) {
            q->act = APP_QUEST_ACT_GOTO;
            q->act_arg = (i32) q->current + 1;
        }
    }
}

// A linha da matéria: o ladrilho dela, o nome e o caminho do tópico; à direita, a dificuldade
// percebida (antes de responder, vai junto com a resposta; desce para uma faixa quando não cabe:
// quest_difficulty) e a bandeira de revisão.
static void quest_context_row(Quest_Solve *s)
{
    App *app = s->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Quest *q = &app->quest;
    const Db_Question *question = s->question;
    f32 width = s->width;
    constexpr f32 TILE = 40.0f;
    i32 mi = app_materia_of(app, question->materia);
    const App_Materia *materia = mi >= 0 ? &app->materias[mi] : nullptr;
    bool reset_shown = question->answered && q->practice;
    f32 toggles = APP_HEADER_TOGGLE_SIZE + (reset_shown ? APP_HEADER_TOGGLE_SIZE : 0.0f);
    f32 name_x = materia != nullptr ? TILE + 14.0f : 0.0f;
    bool stacked = quest_difficulty_stacked(app, width, toggles, name_x);
    Str8 path = quest_topic_path(app, question);
    u32 path_lines = quest_wrap_count(
        &s->st.meta, path, quest_difficulty_limit(app, width - toggles, stacked) - name_x, 2u);
    f32 H = 60.0f + QUEST_PATH_LINE * (f32) (path_lines - 1u);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(stacked ? H + QUEST_DIFFICULTY_BAND : H)})
    {
        // À direita: a bandeira, a divisória e a dificuldade.
        bool marked = question->marked_at.len > 0;
        App_HeaderToggle flag = {
            .id = ui_id(ui, S8("marcar")),
            .icon = app->icons[APP_ICON_FLAG],
            .active = marked,
            .tint = theme->warn, // marcada: amarela, como o número dela na tira
            .tip = marked ? S8("Marcada para revisar") : S8("Marcar para revisar"),
            .tip_hint = S8("R"),
        };
        f32 flag_x = width - APP_HEADER_TOGGLE_SIZE;
        app_header_toggle(app, &flag, flag_x, (H - APP_HEADER_TOGGLE_SIZE) * 0.5f);
        if (flag.clicked) {
            q->act = APP_QUEST_ACT_MARK;
        }
        if (reset_shown) {
            // Respondida na prática (fora de bateria): o recomeço discreto, ao lado da bandeira.
            // Dentro de uma bateria não há: o resultado dela é a primeira tentativa (D9).
            App_HeaderToggle reset = {
                .id = ui_id(ui, S8("recomecar")),
                .icon = app->icons[APP_ICON_UNDO],
                .tip = S8("Responder de novo"),
            };
            flag_x -= APP_HEADER_TOGGLE_SIZE; // os alvos de 36 encostados
            app_header_toggle(app, &reset, flag_x, (H - APP_HEADER_TOGGLE_SIZE) * 0.5f);
            if (reset.clicked) {
                q->act = APP_QUEST_ACT_RESET;
            }
        }
        static const char *const names[] = {"facil", "media", "dificil"};
        u32 selected = 3;
        for (u32 i = 0; i < 3; i++) {
            bool perceived = question->answered
                                 ? str8_equal(question->attempt.perceived, str8_cstr(names[i]))
                                 : s->slot->difficulty == (i32) i + 1;
            if (perceived) {
                selected = i;
            }
        }
        f32 limit = 0.0f;
        i32 picked = quest_difficulty(app, flag_x, H, stacked, selected, &limit);
        if (picked >= 0) {
            q->act = APP_QUEST_ACT_DIFFICULTY;
            q->act_arg = picked + 1;
        }
        // À esquerda: a matéria e o tópico.
        if (materia != nullptr) {
            app_icon_tile(app, materia->icon, 0.0f, (H - TILE) * 0.5f, TILE, 17.0f,
                          theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT]);
        }
        f32 tx = name_x;
        UI_TextStyle name = app->text.group_name;
        app_text_box(app, quest_materia_name(app, question->materia), &name, tx, 27.0f, limit - tx,
                     UI_ALIGN_START);
        quest_title_block(app, &s->st.meta, QUEST_PATH_LINE, path, path_lines, tx, 45.0f,
                          limit - tx);
    }
}

// O texto-base já começa pelo título (uma linha só com ele, em negrito ou como cabeçalho): a tela
// não o repete.
static bool quest_text_starts_with(Str8 markdown, Str8 title)
{
    Str8 rest = str8_trim(markdown);
    u64 end = str8_find(rest, S8("\n"), 0);
    Str8 line = str8_trim(str8_prefix(rest, MIN(end, rest.len)));
    while (line.len > 0 && (line.data[0] == '#' || line.data[0] == '*' || line.data[0] == '_' ||
                            line.data[0] == ' ')) {
        line = str8_skip(line, 1);
    }
    while (line.len > 0 && (line.data[line.len - 1] == '*' || line.data[line.len - 1] == '_' ||
                            line.data[line.len - 1] == ' ')) {
        line.len--;
    }
    return str8_equal(line, str8_trim(title));
}

// O título de uma seção da questão (o ícone em acento e o nome em SemiBold 17): "Texto-base",
// "Enunciado". `id`: o nó (0 = anônimo), para a rolagem que o procura.
static void quest_section_title(App *app, UI_Id id, App_IconId icon, Str8 title, f32 width)
{
    const App_Theme *theme = app->theme;
    UI_TextStyle style = app_text_style(app->fonts.semibold, 17.0f, theme->text);
    UI_NODE(app->ui, id, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        app_icon(app, app->icons[icon], 17.0f, theme->text_muted, 10.0f, 18.0f);
        app_text_fit(app, title, &style, 32.0f, app_baseline_center(app, 0.0f, 36.0f, &style));
    }
}

// A explicação da IA depois de responder, uma seção do fluxo (sem o quadro sálvia, a lâmpada e o
// recuo de 52 dp): o título "Explicação" (SemiBold 16) e, 12 dp abaixo, o documento na coluna, com
// a citação e a chamada que ele traz (`id`: o do documento; a revisão de Simulados tem um por
// questão). Vem depois das alternativas: o porquê de cada uma responde primeiro "por que errei", e
// a explicação aprofunda.
static void quest_explanation_box(App *app, App_Doc *doc, UI_Id id, f32 width)
{
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, app->theme->text);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(24.0f)})
    {
        app_text_fit(app, S8("Explicação"), &title, 0.0f,
                     app_baseline_center(app, 0.0f, 24.0f, &title));
    }
    app_space_y(app, APP_SPACE_3);
    (void) app_doc_view(app, doc, id, width, app->content_id);
}

// O veredito logo depois do enunciado (antes ele vinha no rodapé, depois da explicação longa): o
// ícone de 16 e "Você acertou: C" ou "Você marcou B; a correta é C" (Medium 16), na cor do
// resultado. `id`: o nó, para a rolagem que o procura depois de responder.
static void quest_verdict(App *app, UI_Id id, const Db_Question *question, f32 width)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    bool correct = question->attempt.correct;
    App_ToneStyle tone = app_tone_style(theme, correct ? APP_TONE_CORRECT : APP_TONE_WRONG);
    Str8 marked = quest_answer_label(question->attempt.answer);
    Str8 key = quest_answer_label(question->answer);
    Str8 text = correct
                    ? str8_fmt(arena, "Você acertou: %.*s", (int) key.len, (const char *) key.data)
                    : str8_fmt(arena, "Você marcou %.*s; a correta é %.*s", (int) marked.len,
                               (const char *) marked.data, (int) key.len, (const char *) key.data);
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_ROW, tone.text);
    constexpr f32 H = 28.0f;
    UI_NODE(app->ui, id, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H)})
    {
        app_icon(
            app,
            app->icons[correct ? APP_ICON_CIRCLE_CHECK_REGULAR : APP_ICON_CIRCLE_XMARK_REGULAR],
            16.0f, tone.text, 8.0f, H * 0.5f);
        app_text_box(app, text, &style, 26.0f, app_baseline_center(app, 0.0f, H, &style),
                     width - 26.0f, UI_ALIGN_START);
    }
}

// ---- O rodapé da questão ---------------------------------------------------------------------

// O rodapé da questão, depois das alternativas: à esquerda, a origem (antes de responder); à
// direita, Pular e Responder, ou "Ver no edital" e "Próxima questão" (ou "Ver resultado" na
// última). O resultado fica no veredito, depois do enunciado (quest_verdict).
static void quest_actions(Quest_Solve *s)
{
    App *app = s->app;
    UI_State *ui = app->ui;
    App_Quest *q = &app->quest;
    const Db_Question *question = s->question;
    f32 width = s->width;
    constexpr f32 H = 64.0f;
    app_space_y(app, APP_SPACE_3);
    app_divider(app);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H)})
    {
        f32 cy = H * 0.5f;
        f32 right = width;
        f32 y = (H - QUEST_BUTTON_H) * 0.5f;
        if (!s->answered) {
            // Sem o ✓: responder entrega, não acerta; o verbo basta.
            Str8 label = S8("Responder");
            f32 w = 48.0f + app_measure(&app->text.button, label);
            App_Button answer = {
                .kind = APP_BUTTON_PRIMARY,
                .label = label,
                .text = &app->text.button,
                .box = app_place(right - w, y, w, QUEST_BUTTON_H),
                .flags = UI_NODE_ABSOLUTE | (s->slot->chosen < 0 ? UI_NODE_DISABLED : 0u),
            };
            answer.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (s->slot->chosen < 0) {
                answer.box.fade = 0.55f;
            }
            app_anchor_node(app, APP_ANCHOR_QUEST_ANSWER, ui_id(ui, S8("responder")));
            if (app_button(app, ui_id(ui, S8("responder")), &answer).clicked) {
                q->act = APP_QUEST_ACT_ANSWER;
            }
            right -= w + 12.0f;
            Str8 skip = S8("Pular");
            f32 skip_w = 32.0f + app_measure(&app->text.button, skip);
            App_Button pass = {
                .kind = APP_BUTTON_GHOST,
                .label = skip,
                .text = &app->text.button,
                .box = app_place(right - skip_w, y, skip_w, QUEST_BUTTON_H),
                .flags = UI_NODE_ABSOLUTE | (quest_slot_count(q) < 2 ? UI_NODE_DISABLED : 0u),
            };
            pass.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("pular")), &pass).clicked) {
                q->act = APP_QUEST_ACT_SKIP;
            }
            right -= skip_w + 24.0f;
            // A origem não é um tempo: sem o relógio.
            app_text_box(app, quest_origin_text(app, question), &s->st.meta, 0.0f,
                         app_baseline_center(app, cy - 10.0f, 20.0f, &s->st.meta), right,
                         UI_ALIGN_START);
        } else {
            bool last =
                q->reviewing
                    ? quest_next_review(q, q->current + 1u) == UINT32_MAX
                    : quest_next_open(q, (q->current + 1u) % quest_slot_count(q)) == UINT32_MAX;
            Str8 next =
                last ? (q->practice ? S8("Concluir") : S8("Ver resultado")) : S8("Próxima questão");
            f32 w = 26.0f + 14.0f + 8.0f + app_measure(&app->text.button, next) + 24.0f;
            App_Button go = {
                .kind = APP_BUTTON_PRIMARY,
                .icon = app->icons[APP_ICON_ARROW_RIGHT],
                .icon_size = 13.0f,
                .label = next,
                .text = &app->text.button,
                .box = app_place(right - w, y, w, QUEST_BUTTON_H),
                .flags = UI_NODE_ABSOLUTE,
            };
            go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("proxima")), &go).clicked) {
                q->act = APP_QUEST_ACT_NEXT;
            }
            right -= w + 12.0f;
            if (question->topic.len > 0 && question->topic.len <= sizeof q->topic) {
                Str8 label = S8("Ver no edital");
                f32 ew = 26.0f + 14.0f + 8.0f + app_measure(&app->text.button, label) + 24.0f;
                App_Button edital = {
                    .kind = APP_BUTTON_SECONDARY,
                    .icon = app->icons[APP_ICON_BOOK_OPEN],
                    .icon_size = 13.0f,
                    .label = label,
                    .text = &app->text.button,
                    .box = app_place(right - ew, y, ew, QUEST_BUTTON_H),
                    .flags = UI_NODE_ABSOLUTE,
                };
                edital.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                if (app_button(app, ui_id(ui, S8("no-edital")), &edital).clicked) {
                    memcpy(q->topic, question->topic.data, question->topic.len);
                    q->topic_len = (u8) question->topic.len;
                    q->act = APP_QUEST_ACT_OPEN_TOPIC;
                }
            }
        }
    }
}

// ---- Rodapé ------------------------------------------------------------------------------------

// A largura do botão da pausa (o maior dos dois rótulos: o rodapé reserva o lugar dele antes dos
// indicadores, e ele não empurra nada ao trocar).
static f32 quest_pause_width(const App *app)
{
    f32 label = MAX(app_measure(&app->text.button_small, S8("Pausar")),
                    app_measure(&app->text.button_small, S8("Continuar")));
    return 12.0f + 12.0f + 8.0f + label + 14.0f;
}

// O botão discreto da pausa, com a borda direita em `right`, centrado na faixa de `height`: o
// fantasma "Pausar" (`circle-pause`) ou, pausada, "Continuar" (`play`). A tecla é P (sem dica: no
// pé da janela ela ficaria fora dela).
static void quest_pause_button(App *app, f32 right, f32 height)
{
    App_Quest *q = &app->quest;
    Str8 label = q->paused ? S8("Continuar") : S8("Pausar");
    f32 w = 12.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, label) + 14.0f;
    App_Button button = {
        .kind = APP_BUTTON_GHOST,
        .icon = app->icons[q->paused ? APP_ICON_PLAY : APP_ICON_CIRCLE_PAUSE],
        .icon_size = 12.0f,
        .label = label,
        .text = &app->text.button_small,
        .box = app_place(right - w, (height - 30.0f) * 0.5f, w, 30.0f),
        .flags = UI_NODE_ABSOLUTE,
    };
    button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    if (app_button(app, ui_id(app->ui, S8("pausa")), &button).clicked) {
        quest_toggle_pause(app);
    }
}

// O rodapé medido: os indicadores ("Nesta questão 00:42", "Na bateria 08:16 de ~50 min", "Sequência
// 2 certas", "Acertos 2 de 3 (66%)"; a prática, sem cronômetro, só os dois últimos), a largura de
// cada um, a borda direita deles (antes da pausa reservada e 16 dp) e se vão em duas linhas (abaixo
// de 900 dp ou quando não cabem numa: 72 dp em vez de 44, quebrando entre indicadores; Codex). O
// corpo da página reserva a mesma altura.
typedef struct Quest_FooterItem {
    Str8 label;
    Str8 value;
    Str8 tail;
    f32 width;
} Quest_FooterItem;

typedef struct Quest_Footer {
    Quest_FooterItem items[4];
    u32 first; // o primeiro indicador mostrado
    f32 width; // a barra
    f32 left;  // de onde os indicadores podem ir (depois das ferramentas das marcações)
    f32 right; // até onde os indicadores vão
    bool two_lines;
    f32 height;
} Quest_Footer;

static constexpr f32 QUEST_FOOTER_GAP = 24.0f; // entre dois indicadores (com o "·" no meio)

static Quest_Footer quest_footer(App *app)
{
    App_Quest *q = &app->quest;
    Arena *arena = app->frame_arena;
    Quest_Styles st = quest_styles(app);
    Quest_Tally t = quest_tally(q);
    Quest_Footer f = {.first = q->practice ? 2u : 0u,
                      .width = app->layout.width - app->layout.menu};
    // Na discursiva, o tempo da escrita dela (o relógio da página).
    Str8 here = quest_current(q) != nullptr
                    ? quest_clock(arena, quest_question_seconds(app, q->current))
                    : quest_clock(arena, (i64) (disc_spent_us(app) / QUEST_SECOND_US));
    Str8 planned = q->battery.summary.planned_minutes > 0
                       ? str8_fmt(arena, " de ~%d min", q->battery.summary.planned_minutes)
                       : (Str8) {0};
    Str8 hits = t.answered > 0 ? str8_fmt(arena, "%u de %u (%u%%)", t.correct, t.answered,
                                          app_percent(t.correct, t.answered))
                               : S8("—");
    if (t.waiting > 0) { // as discursivas longas enviadas que esperam a correção
        hits = str8_fmt(arena, "%.*s · %u aguardando correção", (int) hits.len,
                        (const char *) hits.data, t.waiting);
    }
    f.items[0] = (Quest_FooterItem) {.label = S8("Nesta questão"), .value = here};
    f.items[1] = (Quest_FooterItem) {.label = S8("Na bateria"),
                                     .value = quest_clock(arena, quest_battery_seconds(app)),
                                     .tail = planned};
    f.items[2] = (Quest_FooterItem) {
        .label = S8("Sequência"),
        .value = str8_fmt(arena, "%u %s", t.streak, t.streak == 1 ? "certa" : "certas")};
    f.items[3] = (Quest_FooterItem) {.label = S8("Acertos"), .value = hits};
    f32 whole = 0.0f;
    for (u32 i = f.first; i < 4; i++) {
        Quest_FooterItem *item = &f.items[i];
        item->width = app_measure(&st.foot, item->label) + 6.0f +
                      app_measure(&st.foot_value, item->value) +
                      (item->tail.len > 0 ? app_measure(&st.foot, item->tail) : 0.0f);
        whole += (i > f.first ? QUEST_FOOTER_GAP : 0.0f) + item->width;
    }
    f.right = f.width - app->layout.margin - (q->practice ? 0.0f : quest_pause_width(app) + 16.0f);
    f.left = app->layout.margin + (app->ink.active ? app_ink_toolbar_width() + 24.0f : 0.0f);
    f.two_lines = f.width < 900.0f || whole > f.right - f.left;
    f.height = f.two_lines ? 72.0f : QUEST_FOOTER_H;
    return f;
}

// Uma linha de indicadores, de `from` a `to` (exclusivo), centrada na barra sem passar de
// `right`, com a linha de base em `base`.
static void quest_footer_line(App *app, const Quest_Footer *f, u32 from, u32 to, f32 base)
{
    Quest_Styles st = quest_styles(app);
    f32 whole = 0.0f;
    for (u32 i = from; i < to; i++) {
        whole += (i > from ? QUEST_FOOTER_GAP : 0.0f) + f->items[i].width;
    }
    f32 x = MAX(f->left, MIN((f->width - whole) * 0.5f, f->right - whole));
    for (u32 i = from; i < to; i++) {
        const Quest_FooterItem *item = &f->items[i];
        if (i > from) {
            app_text_fit(app, S8("·"), &st.foot, x + 8.0f, base);
            x += QUEST_FOOTER_GAP;
        }
        app_text_fit(app, item->label, &st.foot, x, base);
        x += app_measure(&st.foot, item->label) + 6.0f;
        app_text_fit(app, item->value, &st.foot_value, x, base);
        x += app_measure(&st.foot_value, item->value);
        if (item->tail.len > 0) {
            app_text_fit(app, item->tail, &st.foot, x, base);
            x += app_measure(&st.foot, item->tail);
        }
    }
}

// O rodapé (quest_footer), preso ao pé da janela em texto de rodapé (sem caixa; só a divisória em
// cima e o fundo da página, que esconde o que rola por baixo), com a pausa na ponta direita.
// Chamado pela casca depois da coluna, como filho do contêiner rolável: o nó flutuante fica no
// espaço interno dele, na borda de baixo da janela.
static void quest_overlay(App *app)
{
    App_Quest *q = &app->quest;
    if (app->state.screen != APP_SCREEN_QUESTOES || q->view != APP_QUEST_SOLVE ||
        (quest_current(q) == nullptr && quest_disc_slot(q, q->current) == nullptr)) {
        return;
    }
    const App_Theme *theme = app->theme;
    Quest_Styles st = quest_styles(app);
    Quest_Footer f = quest_footer(app);
    UI_Style bar = {
        .width = ui_fixed(f.width),
        .height = ui_fixed(f.height),
        .direction = UI_DIRECTION_COLUMN,
        .background = app_alpha(theme->bg, APP_GLASS_BAR),
        .backdrop = true,
        .float_align_x = UI_ALIGN_START,
        .float_align_y = UI_ALIGN_END,
        .float_offset = {-app->layout.margin, APP_PAGE_END},
    };
    app->footer_h = f.height;
    UI_NODE(app->ui, 0, UI_NODE_FLOATING, &bar)
    {
        app_divider(app); // em fluxo: uma régua de 1 dp em qualquer escala
        f32 inner = f.height - 1.0f;
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(f.width), .height = ui_fixed(inner)})
        {
            if (f.two_lines) { // a quebra entre indicadores: a metade em cada linha
                u32 mid = f.first + (4u - f.first + 1u) / 2u;
                quest_footer_line(app, &f, f.first, mid,
                                  app_baseline_center(app, 8.0f, 28.0f, &st.foot_value));
                quest_footer_line(app, &f, mid, 4u,
                                  app_baseline_center(app, 36.0f, 28.0f, &st.foot_value));
            } else {
                quest_footer_line(app, &f, f.first, 4u,
                                  app_baseline_center(app, 0.0f, inner, &st.foot_value));
            }
            if (!q->practice) {
                quest_pause_button(app, f.width - app->layout.margin, inner);
            }
            // As marcações, na ponta esquerda (na primeira linha, com duas).
            app_ink_toolbar(app, app->layout.margin, f.two_lines ? 22.0f : inner * 0.5f);
        }
    }
}

// ---- A tela ------------------------------------------------------------------------------------

static void quest_solve_body(App *app, Quest_Solve *s)
{
    App_Quest *q = &app->quest;
    UI_State *ui = app->ui;
    Str8 back = q->reviewing    ? S8("Resultado")
                : q->from_other ? app_screen_title(q->origin)
                                : S8("Questões");
    // As marcações desta página: o escopo (a bateria; na prática, a questão) e o canto da página,
    // que prende o que não cai em nenhum texto.
    Str8 scope =
        q->practice
            ? str8_fmt(app->frame_arena, "pratica:%.*s", (int) s->question->key.len,
                       (const char *) s->question->key.data)
            : str8_fmt(app->frame_arena, "bateria:%.*s", (int) q->key_len, (const char *) q->key);
    app_ink_scope(app, scope);
    UI_Id back_id = ui_id(ui, S8("voltar"));
    app_ink_block(app, s->question->key, back_id);
    if (app_back_link_in(app, back_id, back, s->width)) {
        q->act = APP_QUEST_ACT_BACK;
    }
    app_space_y(app, APP_SPACE_2);
    quest_solve_header(s);
    app_space_y(app, APP_SPACE_4);
    app_divider(app);
    quest_context_row(s);
    app_divider(app);
    if (q->doc_text != nullptr) {
        app_space_y(app, APP_SPACE_4);
        quest_section_title(app, 0, APP_ICON_FILE_LINES, S8("Texto-base"), s->width);
        if (s->question->text_title.len > 0 &&
            !quest_text_starts_with(s->question->text_markdown, s->question->text_title)) {
            UI_TextStyle title =
                app_text_style(app->fonts.semibold, APP_TYPE_READING_SANS, app->theme->text);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(s->width), .height = ui_fixed(30.0f)})
            {
                app_text_box(app, s->question->text_title, &title, 0.0f,
                             app_baseline_center(app, 0.0f, 30.0f, &title), s->width,
                             UI_ALIGN_START);
            }
        }
        (void) app_doc_view(app, q->doc_text, ui_id_index(ui, S8("texto-base"), 0), s->width,
                            app->content_id);
        app_ink_doc(app, APP_INK_AT_TEXT, s->question->text_key, s->question->key, q->doc_text);
        app_space_y(app, APP_SPACE_4);
        app_divider(app);
    }
    app_space_y(app, APP_SPACE_4);
    UI_Id verdict = ui_id(ui, S8("veredito"));
    if (q->scroll_answer) {
        // Respondida há pouco: o veredito sobe ao topo (16 dp de folga), com as alternativas
        // corrigidas logo abaixo. Ele aparece no quadro da resposta: a medida vem no seguinte.
        Rect rect = ui_rect(ui, verdict);
        UI_Scroll scroll = ui_scroll(ui, app->content_id);
        if (!s->answered || (!rect_is_empty(rect) && !rect_is_empty(scroll.view))) {
            q->scroll_answer = false;
        } else {
            app_request_frame(app); // o quadro que mede o veredito
        }
        if (s->answered && !rect_is_empty(rect) && !rect_is_empty(scroll.view)) {
            f32 top = rect.y0 - scroll.view.y0 + scroll.offset - APP_SPACE_4 * app->scale;
            ui_scroll_to(ui, app->content_id, MAX(0.0f, top), ui_motion(UI_DURATION_MEDIUM));
        }
    }
    quest_section_title(app, ui_id(ui, S8("enunciado-titulo")), APP_ICON_CIRCLE_QUESTION,
                        S8("Enunciado"), s->width);
    quest_statement(app, q->doc_statement, 0, s->width, app->content_id);
    app_ink_doc(app, APP_INK_AT_STATEMENT, s->question->key, s->question->key, q->doc_statement);
    app_space_y(app, APP_SPACE_4);
    if (s->answered) {
        quest_verdict(app, verdict, s->question, s->width);
        app_space_y(app, APP_SPACE_4);
    }
    quest_alternatives(app, &s->st, s->question, s->slot, 0, s->width);
    if (s->answered && q->doc_explain != nullptr) {
        app_space_y(app, APP_SPACE_4); // com os 8 de baixo da última alternativa, 24
        quest_explanation_box(app, q->doc_explain, ui_id(ui, S8("explicacao")), s->width);
    }
    quest_actions(s);
    app_space_y(app, quest_footer(app).height + APP_SPACE_5);
}

// A navegação embaixo da discursiva mostrada (Codex): Pular antes da resposta; depois dela, Próxima
// questão (Ver resultado na última). O Enviar é o da faixa da folha (ou o Responder da caixa da
// curta), uma instância só.
static void quest_disc_actions(App *app, f32 width)
{
    UI_State *ui = app->ui;
    App_Quest *q = &app->quest;
    constexpr f32 H = 64.0f;
    bool answered = quest_slot_answered(q, q->current);
    app_space_y(app, APP_SPACE_5);
    app_divider(app);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H)})
    {
        f32 y = (H - QUEST_BUTTON_H) * 0.5f;
        if (!answered) {
            Str8 skip = S8("Pular");
            f32 w = 32.0f + app_measure(&app->text.button, skip);
            App_Button pass = {
                .kind = APP_BUTTON_GHOST,
                .label = skip,
                .text = &app->text.button,
                .box = app_place(width - w, y, w, QUEST_BUTTON_H),
                .flags = UI_NODE_ABSOLUTE | (quest_slot_count(q) < 2 ? UI_NODE_DISABLED : 0u),
            };
            pass.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("pular")), &pass).clicked) {
                q->act = APP_QUEST_ACT_SKIP;
            }
        } else {
            bool last = quest_next_open(q, (q->current + 1u) % quest_slot_count(q)) == UINT32_MAX;
            Str8 next = last ? S8("Ver resultado") : S8("Próxima questão");
            f32 w = 26.0f + 14.0f + 8.0f + app_measure(&app->text.button, next) + 24.0f;
            App_Button go = {
                .kind = APP_BUTTON_PRIMARY,
                .icon = app->icons[APP_ICON_ARROW_RIGHT],
                .icon_size = 13.0f,
                .label = next,
                .text = &app->text.button,
                .box = app_place(width - w, y, w, QUEST_BUTTON_H),
                .flags = UI_NODE_ABSOLUTE,
            };
            go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("proxima")), &go).clicked) {
                q->act = APP_QUEST_ACT_NEXT;
            }
        }
    }
}

// A discursiva do lugar mostrado: o voltar e o cabeçalho do resolver na coluna dela (842 dp; 760
// na curta), a página dela (a linha da matéria, o enunciado, a escrita ou a resposta) e a
// navegação. O relógio da escrita acorda o quadro a cada segundo, como na página.
static void quest_disc_frame(App *app)
{
    UI_State *ui = app->ui;
    App_Quest *q = &app->quest;
    App_Disc *d = &app->disc;
    f32 width = disc_column(app);
    Quest_Solve s = {.app = app, .st = quest_styles(app), .width = width};
    if (q->scroll_top) {
        ui_scroll_to(ui, app->content_id, 0.0f, ui_motion(0));
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        Str8 back = q->from_other ? app_screen_title(q->origin) : S8("Questões");
        if (app_back_link_in(app, ui_id(ui, S8("voltar")), back, width)) {
            q->act = APP_QUEST_ACT_BACK;
        }
        app_space_y(app, APP_SPACE_2);
        quest_solve_header(&s);
        app_space_y(app, APP_SPACE_4);
    }
    disc_page_body(app, width, true);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        quest_disc_actions(app, width);
        app_space_y(app, quest_footer(app).height + APP_SPACE_5);
    }
    if (d->writing && d->since_us != 0) {
        u64 spent = disc_spent_us(app);
        app_wake_at(app, app->time_us + (QUEST_SECOND_US - spent % QUEST_SECOND_US));
    }
}

static void quest_solve(App *app)
{
    UI_State *ui = app->ui;
    App_Quest *q = &app->quest;
    // O relógio de quando a bateria ficou fora de tela não conta (o tempo de outra aba). Um
    // intervalo que começou fora de tela (a bateria aberta de novo) começa agora: o que veio
    // antes dele já não é dele.
    if (q->built_us != 0 && app->time_us > q->built_us + 3 * QUEST_SECOND_US) {
        q->since_us += app->time_us - MAX(q->built_us, q->since_us);
    }
    q->built_us = app->time_us;
    UI_Style outer = quest_outer(app);
    if (q->battery_ok && quest_disc_slot(q, q->current) != nullptr) {
        // A discursiva: a coluna inteira acompanha a dela (842 dp; 760 na curta).
        UI_NODE(ui, 0, 0, &outer) { quest_disc_frame(app); }
        q->scroll_top = false;
        return;
    }
    f32 width = quest_column_width(app);
    UI_Style inner = quest_inner(width);
    UI_NODE(ui, 0, 0, &outer)
    {
        UI_NODE(ui, 0, 0, &inner)
        {
            app_anchor_fill(app, APP_ANCHOR_QUEST_SOLVE, 0.0f);
            bool empty =
                q->battery_ok && (quest_slot_count(q) == 0 || q->current >= quest_slot_count(q));
            if (!q->battery_ok ||
                empty) { // o voltar sempre, e o tentar de novo onde a leitura falhou
                if (app_back_link_in(app, ui_id(ui, S8("voltar")),
                                     q->from_other ? app_screen_title(q->origin) : S8("Questões"),
                                     width)) {
                    q->act = APP_QUEST_ACT_BACK;
                }
                app_space_y(app, APP_SPACE_3);
            }
            if (!q->battery_ok) {
                Str8 reason = q->battery_error.len > 0
                                  ? app_failure_reason(app->frame_arena, q->battery_error, true)
                                  : S8("A bateria não foi encontrada.");
                if (app_empty_block(app, S8("Não foi possível abrir a bateria"), reason,
                                    app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                        .clicked) {
                    q->act = APP_QUEST_ACT_RETRY;
                }
            } else if (empty && quest_slot_count(q) == 0) {
                (void) app_empty_block(app, S8("Bateria sem questões"),
                                       S8("Nenhuma questão disponível nesta bateria."),
                                       (App_Icon) {0}, (Str8) {0});
            } else if (empty) {
                // A posição passou do fim (a bateria mudou por fora): não é falta de questões.
                // Reler devolve o lugar certo.
                if (app_empty_block(app, S8("Não foi possível mostrar a questão"),
                                    S8("A bateria mudou enquanto estava aberta."),
                                    app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                        .clicked) {
                    q->act = APP_QUEST_ACT_RETRY;
                }
            } else {
                Quest_Solve s = {
                    .app = app,
                    .st = quest_styles(app),
                    .question = &q->battery.questions[q->current],
                    .slot = &q->slots[q->current],
                    .width = width,
                };
                s.answered = s.question->answered;
                s.judge = quest_is_judge(s.question);
                quest_prepare_docs(app, s.answered);
                q->alt_count = MIN(quest_choice_count(s.question), (u32) APP_QUEST_ALT_MAX);
                if (q->scroll_top) {
                    ui_scroll_to(ui, app->content_id, 0.0f, ui_motion(0));
                }
                quest_solve_body(app, &s);
                // O cronômetro da questão anda: o próximo quadro quando o segundo virar.
                if (!s.answered && quest_clock_running(q)) {
                    u64 elapsed = q->slots[q->current].spent_us + (app->time_us - q->since_us);
                    app_wake_at(app, app->time_us + (QUEST_SECOND_US - elapsed % QUEST_SECOND_US));
                }
            }
        }
    }
    q->scroll_top = false;
}
