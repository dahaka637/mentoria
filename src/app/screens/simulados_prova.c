// simulados_prova.c — Simulados: a prova numa página só: uma questão abaixo da outra, separadas
// pela divisória, com o separador de cada disciplina (o ícone dela e "Questões 11 a 20"). Em cada
// questão, a dificuldade sentida e a bandeira de revisão no cabeçalho; clicar numa alternativa a
// marca (de novo, desmarca), sem Responder nem Pular: cada marcação é gravada na hora como rascunho
// (simulados_dados.c). No fim, o gabarito preenchido (o número e a letra marcada; clicar volta à
// questão) e "Revisar entrega": só a confirmação ("Entregar simulado") entrega e abre o resultado
// com a revisão de todas. Presa ao pé da janela, a linha com o tempo que resta, as marcadas e "Ir
// ao gabarito" (sim_overlay, chamada pela casca). O corpo da questão também serve à revisão
// (simulados_resultado.c).

// O cronômetro de algarismos de largura fixa mora na casca (app_shell.c, incluída depois das
// telas).
static f32 app_timer_width(const UI_TextStyle *style, Str8 text);
static void app_timer_text(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 baseline);

// As discursivas da prova (simulados_discursivas.c, incluído depois).
static void sim_essays_section(App *app, f32 width);
static void sim_essay_page(App *app);
static u32 sim_essays_filled(const Db_SimuladoSession *session);

static constexpr f32 SIM_FOOTER_H = 52.0f; // a linha presa ao pé da janela
static f32 sim_footer_height(App *app);    // a altura do rodapé preso (uma ou duas linhas)

// A largura da coluna da prova e do resultado: a da tela.
static f32 sim_page_width(const App *app) { return app->layout.column; }

// Um documento (texto-base, enunciado, explicação) de `width` dp no fluxo; `index` o distingue na
// tela.
static void sim_doc(App *app, App_Doc *doc, u64 index, f32 width)
{
    if (doc == nullptr) {
        return;
    }
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        (void) app_doc_view(app, doc, ui_id_index(app->ui, S8("sim-doc"), index), width,
                            app->content_id);
    }
}

// Se `want`, rola a página até o nó `id` (do quadro anterior: o que está acima não mudou), com o
// topo dele um respiro abaixo do topo da janela. Devolve se o pedido continua (o nó ainda não foi
// desenhado: tenta no quadro seguinte).
static bool sim_scroll_anchor(App *app, UI_Id id, bool want)
{
    if (!want || app->content_id == 0) {
        return want;
    }
    Rect rect = ui_rect(app->ui, id);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    if (rect_is_empty(rect) || rect_is_empty(scroll.view)) {
        app_request_frame(app);
        return true;
    }
    f32 top = rect.y0 - scroll.view.y0 + scroll.offset - APP_SPACE_4 * app->scale;
    ui_scroll_to(app->ui, app->content_id, MAX(0.0f, top), ui_motion(UI_DURATION_MEDIUM));
    // Além do fim (o conteúdo de baixo acabou de crescer, como a confirmação que abre no
    // gabarito): a rolagem para no fim de agora e o pedido fica para os quadros seguintes, até 3
    // (perto do fim da página o nó nunca chega ao topo).
    App_Sim *s = &app->sim;
    if (top > scroll.max + 1.0f && s->scroll_tries < 3) {
        s->scroll_tries++;
        app_request_frame(app);
        return true;
    }
    s->scroll_tries = 0;
    return false;
}

// ---- O separador de disciplina -----------------------------------------------------------------

// A primeira questão de cada disciplina abre o separador: o ladrilho com o ícone na cor dela, o
// nome (SemiBold 20, inteiro em até três linhas) e, à direita, `detail` ("Questões 11 a 20", ou na
// revisão "7 de 10 certas", 13) e, na revisão, a ligação "Gabarito final" (`link`, 0 = sem ela: a
// revisão longa perdia o caminho de volta). Quando o nome ficaria com menos de 240 dp, a contagem e
// a ligação descem para baixo dele. Devolve o clique na ligação.
static bool sim_area(App *app, Str8 materia_key, Str8 name, Str8 detail, UI_Id link, f32 width)
{
    const App_Theme *theme = app->theme;
    constexpr f32 H = 56.0f;
    constexpr f32 LINE = 26.0f;
    Str8 link_label = S8("Gabarito final");
    i32 mi = app_materia_of(app, materia_key);
    f32 tx = mi >= 0 ? 54.0f : 0.0f;
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
    UI_TextStyle meta = app->text.row_meta;
    f32 side =
        app_measure(&meta, detail) + (link != 0 ? 16.0f + sim_link_width(app, link_label) : 0.0f);
    bool below = width - tx - side - 24.0f < 240.0f;
    f32 name_w = below ? width - tx : width - tx - side - 24.0f;
    u32 lines = quest_wrap_count(&title, name, name_w, 3u);
    f32 extra = LINE * (f32) (lines - 1u);
    f32 h = H + extra + (below ? SIM_LINK_H + 4.0f : 0.0f);
    bool clicked = false;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(h)})
    {
        constexpr f32 MID = H * 0.5f;
        if (mi >= 0) {
            const App_Materia *materia = &app->materias[mi];
            app_icon_tile(app, materia->icon, 0.0f, MID - 20.0f, 40.0f, 17.0f,
                          theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT]);
        }
        quest_title_block(app, &title, LINE, name, lines, tx,
                          app_baseline_center(app, 0.0f, H, &title), name_w);
        // A contagem e a ligação: na linha do nome, à direita; descidas, embaixo dele, à esquerda.
        f32 cy = below ? H + extra + SIM_LINK_H * 0.5f - 6.0f : MID;
        f32 x = below ? tx : width - side;
        app_text_fit(app, detail, &meta, x, app_baseline_center(app, cy - 10.0f, 20.0f, &meta));
        if (link != 0) {
            // O fantasma começa 10 dp antes do ícone: o ícone fica a 16 dp da contagem.
            f32 lx = x + app_measure(&meta, detail) + 16.0f;
            clicked =
                sim_link(app, link, APP_ICON_ARROW_UP, link_label, lx, cy - SIM_LINK_H * 0.5f);
        }
        app_rect(app, 0.0f, h - 1.0f, width, 1.0f, theme->divider, 0.0f);
    }
    return clicked;
}

// As questões da disciplina da questão `index` (as consecutivas da mesma matéria): a primeira em
// `first` e quantas; `correct` conta as certas (na revisão).
static u32 sim_area_span(const Db_SimuladoSession *session, u32 index, u32 *first, u32 *correct)
{
    Str8 materia = session->items[index].question.materia;
    u32 start = index;
    while (start > 0 && str8_equal(session->items[start - 1].question.materia, materia)) {
        start--;
    }
    u32 end = index + 1;
    while (end < session->item_count && str8_equal(session->items[end].question.materia, materia)) {
        end++;
    }
    *first = start;
    *correct = 0;
    for (u32 i = start; i < end; i++) {
        *correct += session->items[i].correct ? 1u : 0u;
    }
    return end - start;
}

// ---- A questão ---------------------------------------------------------------------------------

// O veredito de uma questão na revisão, logo depois do enunciado (o mesmo de Questões,
// quest_verdict: ele vinha no cabeçalho, antes da pergunta): o ícone de 16 e "Você acertou: C",
// "Você marcou B; a correta é C" ou "Em branco; a correta é C" (Medium 16).
static void sim_verdict(App *app, const Db_SimuladoItem *item, i32 chosen, i32 right, f32 width)
{
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    const Db_Question *q = &item->question;
    bool blank = item->answer.len == 0;
    Str8 key = right >= 0 ? sim_option_label(q, (u32) right) : S8("–");
    Str8 mine = chosen >= 0 ? sim_option_label(q, (u32) chosen) : S8("–");
    Str8 text =
        item->correct ? str8_fmt(frame, "Você acertou: %.*s", SIM_S(key))
        : blank ? str8_fmt(frame, "Em branco; a correta é %.*s", SIM_S(key))
                : str8_fmt(frame, "Você marcou %.*s; a correta é %.*s", SIM_S(mine), SIM_S(key));
    Color ink = item->correct ? app_tone_style(theme, APP_TONE_CORRECT).text
                : blank       ? theme->text_muted
                              : app_tone_style(theme, APP_TONE_WRONG).text;
    App_IconId icon = item->correct ? APP_ICON_CIRCLE_CHECK_REGULAR
                      : blank       ? APP_ICON_CIRCLE
                                    : APP_ICON_CIRCLE_XMARK_REGULAR;
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_ROW, ink);
    constexpr f32 H = 28.0f;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H)})
    {
        app_icon(app, app->icons[icon], 16.0f, ink, 8.0f, H * 0.5f);
        app_text_box(app, text, &style, 26.0f, app_baseline_center(app, 0.0f, H, &style),
                     width - 26.0f, UI_ALIGN_START);
    }
}

// O cabeçalho de uma questão: "Questão 12" (SemiBold 16) e o caminho do tópico (13, inteiro em até
// duas linhas, 18 dp entre elas) à esquerda; à direita, na prova, "Dificuldade percebida", o
// seletor e a bandeira de revisão (quando deixariam menos de 240 dp ao texto, o rótulo e o seletor
// descem inteiros para uma faixa de 44 dp embaixo, como no resolver de Questões); na revisão, a
// dificuldade marcada e o tempo gasto, em 13.
static void sim_question_head(App *app, f32 width, u32 index, const Db_SimuladoItem *item,
                              bool review)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    static const Str8 names[3] = {APP_STR8_INIT("facil"), APP_STR8_INIT("media"),
                                  APP_STR8_INIT("dificil")};
    Str8 prompt_label = S8("Dificuldade percebida");
    UI_TextStyle prompt = quest_difficulty_prompt(app);
    f32 prompt_w = app_measure(&prompt, prompt_label);
    f32 seg = 0.0f;
    f32 seg_w = app_segmented_width(app, QUEST_DIFFICULTY_LABELS, 3, &seg);
    // A borda direita do texto e se a dificuldade desce.
    f32 limit = width;
    bool stacked = false;
    Str8 facts = {0};
    if (!review) {
        f32 flag_r = width - APP_HEADER_TOGGLE_SIZE - 16.0f;
        stacked = flag_r - seg_w - 12.0f - prompt_w - 24.0f < 240.0f;
        limit = stacked ? flag_r - 8.0f : flag_r - seg_w - 12.0f - prompt_w - 24.0f;
    } else {
        facts = item->seconds > 0
                    ? str8_fmt(frame, "%.*s na questão", SIM_S(sim_used_text(frame, item->seconds)))
                    : (Str8) {0};
        for (u32 i = 0; i < 3; i++) {
            if (str8_equal(item->perceived, names[i])) {
                facts = str8_fmt(frame, "%.*s%s%.*s", SIM_S(QUEST_DIFFICULTY_LABELS[i]),
                                 facts.len > 0 ? " · " : "", SIM_S(facts));
            }
        }
        if (facts.len > 0) {
            limit = width - 16.0f - app_measure(&app->text.row_meta, facts) - 24.0f;
        }
    }
    Str8 topic = item->question.topic_label.len > 0 ? item->question.topic_label
                                                    : item->question.materia_name;
    u32 path_lines = quest_wrap_count(&app->text.row_meta, topic, limit, 2u);
    f32 H = 52.0f + QUEST_PATH_LINE * (f32) (path_lines - 1u);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(stacked ? H + QUEST_DIFFICULTY_BAND : H)})
    {
        constexpr f32 cy = 26.0f; // o meio da primeira faixa (52 dp)
        if (!review) {
            App_HeaderToggle flag = {
                .id = ui_id_index(ui, S8("sim-marcar"), index),
                .icon = app->icons[APP_ICON_FLAG],
                .active = item->flagged,
                .tint = theme->warn,
                .tip = item->flagged ? S8("Marcada para revisar") : S8("Marcar para revisar"),
                .tip_hint = S8("M"),
            };
            app_header_toggle(app, &flag, width - APP_HEADER_TOGGLE_SIZE,
                              cy - APP_HEADER_TOGGLE_SIZE * 0.5f);
            if (flag.clicked) {
                simulados_flag_at(app, index);
            }
            u32 selected = 3;
            for (u32 i = 0; i < 3; i++) {
                selected = str8_equal(item->perceived, names[i]) ? i : selected;
            }
            // Na linha: o rótulo e o seletor à esquerda da bandeira; descidos: na faixa de baixo,
            // a partir da borda esquerda.
            f32 band = stacked ? H + QUEST_DIFFICULTY_BAND * 0.5f : cy;
            f32 seg_x = stacked ? prompt_w + 12.0f : width - APP_HEADER_TOGGLE_SIZE - 16.0f - seg_w;
            i32 picked =
                app_segmented(app, ui_id_index(ui, S8("sim-dificuldade"), index), prompt_label,
                              seg_x, band - 17.0f, QUEST_DIFFICULTY_LABELS, 3, selected);
            if (picked >= 0) {
                simulados_difficulty_at(app, index, picked + 1);
            }
            app_text_fit(app, prompt_label, &prompt, stacked ? 0.0f : seg_x - 12.0f - prompt_w,
                         app_baseline_center(app, band - 10.0f, 20.0f, &prompt));
        } else if (facts.len > 0) {
            f32 w = app_measure(&app->text.row_meta, facts);
            app_text_fit(app, facts, &app->text.row_meta, width - 16.0f - w,
                         app_baseline_center(app, cy - 10.0f, 20.0f, &app->text.row_meta));
        }
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text);
        app_text_box(app, str8_fmt(frame, "Questão %u", index + 1u), &title, 0.0f, cy - 3.0f, limit,
                     UI_ALIGN_START);
        quest_title_block(app, &app->text.row_meta, QUEST_PATH_LINE, topic, path_lines, 0.0f,
                          cy + 15.0f, limit);
    }
}

// O corpo de uma questão, na largura `width`: o texto-base (só na primeira que o usa; nas
// seguintes, a ligação "Texto-base da questão 2", que rola até ele), o enunciado, as alternativas
// e, na revisão, o veredito e a explicação. `docs` são os três documentos dela, `doc_base`
// distingue os ids; `text_from` é a questão que mostra o texto-base desta (-1 = esta mesma).
static void sim_question_body(App *app, f32 width, u32 index, const Db_SimuladoItem *item,
                              App_Doc *const *docs, u64 doc_base, bool review, i32 text_from)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    const Db_Question *q = &item->question;
    if (docs[APP_SIM_DOC_TEXT] != nullptr && text_from < 0) {
        // Quem veio de uma questão adiante ("Texto-base da questão 2") tem a volta ao lado do
        // título da seção.
        u32 back = s->text_return;
        bool returning =
            back > index + 1u && back - 1u < sim_session(s)->item_count &&
            str8_equal(sim_session(s)->items[back - 1u].question.text_key, q->text_key);
        quest_section_title(app, 0, APP_ICON_FILE_LINES, S8("Texto-base"), width);
        if (returning) {
            Str8 label = str8_fmt(frame, "Voltar à questão %u", back);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(SIM_LINK_H)})
            {
                UI_Id id = ui_id_index(ui, S8("sim-texto-volta"), index);
                s->ids[APP_SIM_ID_TEXT_BACK] = id;
                if (sim_link(app, id, APP_ICON_ARROW_DOWN, label, -10.0f, 0.0f)) {
                    s->scroll_item = (i32) back - 1;
                    s->text_return = 0;
                }
            }
            app_space_y(app, APP_SPACE_2);
        }
        if (q->text_title.len > 0 && !quest_text_starts_with(q->text_markdown, q->text_title)) {
            // O título do texto inteiro, em até três linhas (SemiBold 17, 24 dp entre elas).
            UI_TextStyle title =
                app_text_style(app->fonts.semibold, APP_TYPE_READING_SANS, theme->text);
            u32 lines = quest_wrap_count(&title, q->text_title, width, 3u);
            f32 h = 30.0f + 24.0f * (f32) (lines - 1u);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(h)})
            {
                quest_title_block(app, &title, 24.0f, q->text_title, lines, 0.0f,
                                  app_baseline_center(app, 0.0f, 30.0f, &title), width);
            }
        }
        sim_doc(app, docs[APP_SIM_DOC_TEXT], doc_base, width);
        app_ink_doc(app, APP_INK_AT_TEXT, q->text_key, q->key, docs[APP_SIM_DOC_TEXT]);
        app_space_y(app, APP_SPACE_4);
    } else if (text_from >= 0) {
        // O mesmo texto de uma questão anterior: a ligação até ele, que guarda a volta.
        Str8 label = str8_fmt(frame, "Texto-base da questão %d", text_from + 1);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(SIM_LINK_H)})
        {
            UI_Id id = ui_id_index(ui, S8("sim-texto-de"), index);
            if (index == s->current) {
                s->ids[APP_SIM_ID_TEXT_FROM] = id;
            }
            if (sim_link(app, id, APP_ICON_FILE_LINES, label, -10.0f, 0.0f)) {
                s->scroll_item = text_from;
                s->text_return = index + 1u;
            }
        }
        app_space_y(app, APP_SPACE_2);
    }
    sim_doc(app, docs[APP_SIM_DOC_STATEMENT], doc_base + 1u, width);
    app_ink_doc(app, APP_INK_AT_STATEMENT, q->key, q->key, docs[APP_SIM_DOC_STATEMENT]);
    app_space_y(app, APP_SPACE_4);
    i32 chosen = sim_option_of(q, item->answer);
    i32 right = review ? sim_option_of(q, q->answer) : -1;
    if (review) { // o veredito depois do enunciado, antes das alternativas
        sim_verdict(app, item, chosen, right, width);
        app_space_y(app, APP_SPACE_4);
    }
    Quest_Styles styles = quest_styles(app);
    for (u32 i = 0; i < sim_option_count(q); i++) {
        // A linha é a da aba Questões (questoes_alternativas.c): na prova, a marcada; na revisão,
        // o gabarito e as demais erradas, com a marcada dita "Sua resposta".
        Quest_AltLine alt = {
            .id = review ? 0 : ui_id_index(ui, S8("sim-opcao"), (u64) index * 8u + i),
            .letter = sim_option_label(q, i),
            .text = sim_option_text(q, i),
            .why = review ? sim_option_explanation(q, i) : (Str8) {0},
            .state = review ? ((i32) i == right ? QUEST_ALT_CORRECT : QUEST_ALT_WRONG)
                            : ((i32) i == chosen ? QUEST_ALT_CHOSEN : QUEST_ALT_IDLE),
            .mine = review && (i32) i == chosen,
            .interactive = !review,
            .width = width,
            .ink_question = q->key,
            .ink_option = i,
        };
        if (quest_alt_line(app, &styles, &alt).clicked) {
            simulados_answer_at(app, index, i);
        }
    }
    if (review && docs[APP_SIM_DOC_EXPLANATION] != nullptr) { // depois das alternativas
        app_space_y(app, APP_SPACE_4);
        quest_explanation_box(app, docs[APP_SIM_DOC_EXPLANATION],
                              ui_id_index(ui, S8("sim-explicacao"), index), width);
    }
}

// As questões da sessão, uma abaixo da outra, com o separador de cada disciplina: a prova
// (`review` falso) ou a revisão de todas. Atende ao pedido de rolar até uma delas.
static void sim_questions(App *app, const Db_SimuladoSession *session, f32 width, bool review)
{
    UI_State *ui = app->ui;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    // As marcações: a tentativa inteira (a prova e o resultado dela) é um escopo só.
    app_ink_scope(app, str8_fmt(frame, "simulado:%lld", (long long) session->id));
    for (u32 i = 0; i < session->item_count; i++) {
        const Db_SimuladoItem *item = &session->items[i];
        bool new_area =
            i == 0 || !str8_equal(session->items[i - 1].question.materia, item->question.materia);
        if (new_area) {
            u32 first = 0;
            u32 correct = 0;
            u32 count = sim_area_span(session, i, &first, &correct);
            Str8 detail = review ? str8_fmt(frame, "%u de %u certas", correct, count)
                                 : str8_fmt(frame, "Questões %u a %u", first + 1u, first + count);
            app_space_y(app, i == 0 ? APP_SPACE_2 : APP_SPACE_7);
            UI_Id link = review ? ui_id_index(ui, S8("sim-ao-gabarito"), i) : 0;
            if (link != 0 && i == 0) {
                s->ids[APP_SIM_ID_FINAL_LINK] = link;
            }
            if (sim_area(app, item->question.materia, item->question.materia_name, detail, link,
                         width)) {
                s->scroll_final = true;
            }
            app_space_y(app, APP_SPACE_3);
        } else {
            app_space_y(app, APP_SPACE_5);
            app_divider(app);
            app_space_y(app, APP_SPACE_4);
        }
        UI_Id anchor = ui_id_index(ui, S8("sim-questao"), i);
        if (i == s->current && !review && app->content_id != 0) {
            Rect shown = ui_rect(ui, anchor);
            UI_Scroll page = ui_scroll(ui, app->content_id);
            // Sem retângulo (ainda não desenhada, ou fora do que se monta): não está na janela.
            s->current_visible = !rect_is_empty(shown) && !rect_is_empty(page.view) &&
                                 shown.y1 > page.view.y0 && shown.y0 < page.view.y1;
        }
        if (s->scroll_item == (i32) i) {
            s->scroll_item = sim_scroll_anchor(app, anchor, true) ? (i32) i : -1;
        }
        // A questão na coluna inteira, como o cabeçalho, os separadores e o gabarito (o texto
        // corrido sai justificado).
        f32 measure = width;
        f32 inset = 0.0f;
        UI_NODE(ui, anchor, 0,
                &(UI_Style) {.width = ui_fixed(width),
                             .direction = UI_DIRECTION_COLUMN,
                             .padding = {.left = inset, .right = inset}})
        {
            app_ink_block(app, item->question.key, anchor);
            sim_question_head(app, measure, i, item, review);
            app_space_y(app, APP_SPACE_2);
            // A primeira da sequência que usa o mesmo texto-base é a que o mostra.
            i32 text_from = -1;
            if (item->question.text_key.len > 0) {
                u32 first = i;
                while (first > 0 && str8_equal(session->items[first - 1].question.text_key,
                                               item->question.text_key)) {
                    first--;
                }
                text_from = first < i ? (i32) first : -1;
            }
            sim_question_body(app, measure, i, item, &s->item_docs[(u64) i * APP_SIM_DOC_COUNT],
                              (u64) i * APP_SIM_DOC_COUNT, review, text_from);
        }
    }
}

// ---- O gabarito preenchido ---------------------------------------------------------------------

// O título de um gabarito ("Gabarito preenchido", "Gabarito final") com a dica à direita.
static void sim_sheet_title(App *app, Str8 title, f32 width)
{
    const App_Theme *theme = app->theme;
    constexpr f32 H = 40.0f;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H)})
    {
        UI_TextStyle style = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
        app_icon(app, app->icons[APP_ICON_CLIPBOARD_LIST], 18.0f, theme->text_muted, 10.0f,
                 H * 0.5f);
        app_text_fit(app, title, &style, 32.0f, app_baseline_center(app, 0.0f, H, &style));
        Str8 hint = S8("Clique em um item para voltar à questão.");
        f32 w = app_measure(&app->text.row_meta, hint);
        if (32.0f + app_measure(&style, title) + 48.0f + w + 22.0f < width) {
            app_icon(app, app->icons[APP_ICON_CIRCLE_INFO], 12.0f, theme->text_muted,
                     width - w - 14.0f, H * 0.5f);
            app_text_fit(app, hint, &app->text.row_meta, width - w,
                         app_baseline_center(app, 0.0f, H, &app->text.row_meta));
        }
    }
}

// Um item do gabarito preenchido (72 × 32): o número, a letra marcada ("–" em branco, em
// `text_muted`) e, marcada para revisar, a bandeira âmbar e a borda âmbar. O nome e a dica dizem
// tudo em texto: "Questão 12, alternativa C, marcada para revisar" (o nome era só "Questão 12" e o
// branco, só um traço apagado). Devolve o clique.
static constexpr f32 SIM_SHEET_W = 72.0f;

static bool sim_sheet_chip(App *app, u32 index, const Db_SimuladoItem *item, f32 x, f32 y)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    constexpr f32 W = SIM_SHEET_W;
    constexpr f32 H = 32.0f;
    UI_Id id = ui_id_index(ui, S8("sim-gabarito"), index);
    UI_Signal signal = ui_signal(ui, id);
    UI_Style box = app_place(x, y, W, H);
    box.background = color_mix(app_alpha(theme->overlay, 0.04f), app_alpha(theme->overlay, 0.10f),
                               signal.hovered ? 1.0f : 0.0f);
    box.border_color = item->flagged ? app_alpha(theme->warn, 0.70f)
                                     : app_alpha(theme->overlay, theme->dark ? 0.10f : 0.12f);
    box.border_width = 1.0f;
    box.radius = ui_corners_all(APP_ROW_RADIUS);
    box.focus_ring = (UI_FocusRing) {.radius = APP_ROW_RADIUS + 2.0f};
    bool blank = item->answer.len == 0;
    bool binary = str8_equal(item->answer, S8("certo")) || str8_equal(item->answer, S8("errado"));
    Str8 mark = blank                                    ? S8("–")
                : str8_equal(item->answer, S8("certo"))  ? S8("C")
                : str8_equal(item->answer, S8("errado")) ? S8("E")
                                                         : item->answer;
    Str8 said = blank    ? S8("em branco")
                : binary ? (mark.data[0] == 'C' ? S8("certo") : S8("errado"))
                         : str8_fmt(app->frame_arena, "alternativa %.*s", SIM_S(mark));
    Str8 name = str8_fmt(app->frame_arena, "Questão %u, %.*s%s", index + 1u, SIM_S(said),
                         item->flagged ? ", marcada para revisar" : "");
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = name});
        UI_TextStyle number = app_text_style(app->fonts.semibold, APP_TYPE_META, theme->text_muted);
        UI_TextStyle letter = app_text_style(app->fonts.semibold, APP_TYPE_BODY,
                                             blank ? theme->text_muted : theme->text);
        f32 base = app_baseline_center(app, 0.0f, H, &number);
        app_text_fit(app, str8_fmt(app->frame_arena, "%02u", index + 1u), &number, 10.0f, base);
        app_text_box(app, mark, &letter, 32.0f, base, 18.0f, UI_ALIGN_CENTER);
        if (item->flagged) {
            app_icon(app, app->icons[APP_ICON_FLAG], 10.0f, theme->warn, W - 13.0f, H * 0.5f);
        }
        app_tip(app, id, signal.hovered, APP_TIP_BELOW, W, H, 8.0f, name, (Str8) {0});
    }
    return signal.clicked;
}

// O que a entrega leva, em linhas, para a confirmação (ela contava só as objetivas, dizia "todas
// têm resposta" com discursivas vazias e calava as marcadas quando não havia branco): "33 de 35
// objetivas marcadas · 2 em branco", "2 objetivas para revisar", "1 de 2 discursivas preenchidas: a
// vazia vale zero" e o que acontece na entrega.
static Str8 sim_confirm_text(const App_Sim *s, Arena *arena)
{
    u32 answered = 0, blank = 0, flagged = 0;
    sim_counts(s, &answered, &blank, &flagged);
    u32 total = answered + blank;
    Str8List lines = {0};
    str8_list_push(arena, &lines,
                   blank > 0 ? str8_fmt(arena, "%u de %u objetivas marcadas · %u em branco",
                                        answered, total, blank)
                             : str8_fmt(arena, "%u de %u objetivas marcadas", answered, total));
    if (flagged > 0) {
        str8_list_push(arena, &lines,
                       str8_fmt(arena, "%u %s para revisar", flagged,
                                flagged == 1 ? "objetiva marcada" : "objetivas marcadas"));
    }
    u32 essays = s->prova.essay_count;
    if (essays > 0) {
        u32 filled = 0;
        for (u32 i = 0; i < essays; i++) {
            filled += str8_trim(s->prova.essays[i].text).len > 0 ? 1u : 0u;
        }
        str8_list_push(arena, &lines,
                       filled < essays
                           ? str8_fmt(arena, "%u de %u discursivas preenchidas: a vazia vale zero",
                                      filled, essays)
                           : str8_fmt(arena, "%u de %u discursivas preenchidas", filled, essays));
    }
    str8_list_push(arena, &lines,
                   essays > 0 ? S8("As objetivas são corrigidas agora; as discursivas vão com a "
                                   "prova para a correção. Depois de entregar, não dá para mudar.")
                              : S8("As objetivas são corrigidas agora. Depois de entregar, não dá "
                                   "para mudar."));
    return str8_list_join(arena, &lines, S8("\n"));
}

// A confirmação, no lugar: o que a entrega leva (sim_confirm_text), "Entregar simulado" e "Voltar
// às questões".
static void sim_confirm_bar(App *app, f32 width)
{
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW,
                                        app_tone_style(theme, APP_TONE_EXPLAIN).text);
    UI_TextStyle detail = sim_paragraph(app, APP_TYPE_BODY, theme->text_muted);
    UI_NODE(app->ui, 0, 0,
            &(UI_Style) {
                .width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN, .gap = APP_SPACE_2})
    {
        ui_text(app->ui, S8("Entregar o simulado agora?"), &title);
        ui_text(app->ui, sim_confirm_text(s, app->frame_arena), &detail);
        // Os dois botões na largura da coluna, um sob o outro (o principal em cima).
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width),
                             .direction = UI_DIRECTION_COLUMN,
                             .gap = APP_SPACE_2,
                             .padding = {.top = APP_SPACE_1}})
        {
            App_Button deliver = {
                // sem o ✓: entregar não é acertar
                .kind = APP_BUTTON_PRIMARY,
                .label = S8("Entregar simulado"),
                .text = &app->text.button,
                .box = {.width = ui_fixed(width),
                        .height = ui_fixed(42.0f),
                        .radius = ui_corners_all(APP_BUTTON_RADIUS)},
            };
            if (app_button(app, sim_id(app, APP_SIM_ID_DELIVER_NOW, S8("sim-entregar-agora")),
                           &deliver)
                    .clicked) {
                sim_defer(app, APP_SIM_PENDING_DELIVER, (Str8) {0}, 0, APP_SIM_LIST);
            }
            App_Button keep = {
                .kind = APP_BUTTON_SECONDARY,
                .label = S8("Voltar às questões"),
                .text = &app->text.button,
                .box = {.width = ui_fixed(width),
                        .height = ui_fixed(40.0f),
                        .radius = ui_corners_all(APP_BUTTON_RADIUS)},
            };
            if (app_button(app, sim_id(app, APP_SIM_ID_KEEP, S8("sim-continuar")), &keep).clicked) {
                s->confirm = false;
            }
        }
    }
    if (s->focus_keep) {
        ui_focus_set(app->ui, s->ids[APP_SIM_ID_KEEP], true);
        s->focus_keep = false;
    }
}

// O gabarito preenchido, depois de todas as questões: os itens à esquerda (quebrando em linhas) e,
// à direita, "Confirmar respostas" com a frase do que vem depois (ou a confirmação, aberta).
static void sim_sheet(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    const Db_SimuladoSession *session = &s->prova;
    UI_Id anchor = ui_id(ui, S8("sim-gabarito-preenchido"));
    s->scroll_gabarito = sim_scroll_anchor(app, anchor, s->scroll_gabarito);
    UI_Style card = app_card_style(app, width, 1.0f);
    card.padding = (UI_Edges) {.left = 20.0f, .right = 20.0f, .top = 14.0f, .bottom = 20.0f};
    f32 inner = width - 40.0f;
    bool side = inner >= 860.0f;
    f32 action_w = side ? 280.0f : inner;
    f32 grid_w = side ? inner - action_w - 40.0f : inner;
    constexpr f32 STEP_X = SIM_SHEET_W + 8.0f;
    constexpr f32 STEP_Y = 40.0f;
    u32 per_row = MAX(1u, (u32) floorf((grid_w + 8.0f) / STEP_X));
    u32 rows = (session->item_count + per_row - 1u) / per_row;
    width = inner;
    UI_NODE(ui, anchor, 0, &card)
    {
        sim_sheet_title(app, S8("Gabarito preenchido"), width);
        app_space_y(app, APP_SPACE_3);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width),
                             .direction = side ? UI_DIRECTION_ROW : UI_DIRECTION_COLUMN,
                             .gap = side ? 40.0f : APP_SPACE_4})
        {
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(grid_w),
                                 .height = ui_fixed((f32) rows * STEP_Y - 8.0f)})
            {
                for (u32 i = 0; i < session->item_count; i++) {
                    u32 row = i / per_row;
                    f32 x = (f32) (i % per_row) * STEP_X;
                    f32 y = (f32) row * STEP_Y;
                    if (sim_sheet_chip(app, i, &session->items[i], x, y)) {
                        simulados_goto(app, i);
                    }
                }
            }
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(action_w),
                                 .direction = UI_DIRECTION_COLUMN,
                                 .gap = APP_SPACE_3})
            {
                if (s->confirm) {
                    sim_confirm_bar(app, action_w);
                } else {
                    Str8 label = S8("Revisar entrega");
                    App_Button button = {
                        .kind = APP_BUTTON_PRIMARY,
                        .label = label,
                        .text = &app->text.button,
                        .box = {.width = ui_fixed(action_w),
                                .height = ui_fixed(44.0f),
                                .radius = ui_corners_all(APP_BUTTON_RADIUS)},
                    };
                    if (app_button(app, sim_id(app, APP_SIM_ID_DELIVER, S8("sim-entregar")),
                                   &button)
                            .clicked) {
                        s->confirm = true;
                        s->focus_keep = true;
                    }
                    UI_TextStyle note = sim_paragraph(app, APP_TYPE_META, theme->text_muted);
                    note.align = UI_ALIGN_CENTER;
                    ui_text(ui,
                            S8("Antes de entregar, você confere o que vai: as em branco, as "
                               "marcadas para revisar e as discursivas."),
                            &note);
                }
            }
        }
    }
}

// ---- A prova -----------------------------------------------------------------------------------

// O cabeçalho: o ícone, o título e a linha de apoio (as questões, o órgão e a banca).
static void sim_prova_header(App *app, f32 width)
{
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    bool compact = app->layout.compact;
    f32 icon = compact ? 24.0f : 30.0f;
    f32 tx = icon + (compact ? 22.0f : 28.0f);
    u32 lines = sim_page_title_lines(app, s->prova.title, tx, width);
    f32 height = sim_page_head_height(app, lines);
    Str8 subtitle = str8_fmt(frame, "%u questões  ·  %.*s", s->prova.item_count,
                             SIM_S(sim_duration_text(frame, s->prova.duration_minutes)));
    if (app->cargo.banca.len > 0) {
        subtitle = str8_fmt(frame, "%.*s  ·  %.*s", SIM_S(subtitle), SIM_S(app->cargo.banca));
    }
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        app_icon(app, app->icons[APP_ICON_CLIPBOARD_LIST], icon, theme->text_muted,
                 icon * 0.5f + 4.0f, sim_page_head_height(app, 1u) * 0.5f);
        sim_page_title(app, s->prova.title, lines, subtitle, tx, width);
    }
}

// A prova pausada: no lugar das questões e do gabarito (que somem até continuar), o aviso com o
// tempo que resta e o botão de continuar.
static void sim_paused(App *app, f32 width)
{
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    i64 remaining = sim_remaining(app);
    app_space_y(app, APP_SPACE_7);
    UI_NODE(app->ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_CENTER,
                         .gap = 10.0f})
    {
        // O ícone da pausa sozinho (o círculo em volta era decoração).
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(32.0f), .height = ui_fixed(32.0f)})
        {
            app_icon(app, app->icons[APP_ICON_CIRCLE_PAUSE], 28.0f, theme->text_muted, 16.0f,
                     16.0f);
        }
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
        ui_text(app->ui, S8("Prova pausada"), &title);
        UI_TextStyle text = app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text_muted);
        ui_text(app->ui,
                str8_fmt(frame,
                         "O relógio parou com %.*s restantes. As questões voltam quando você "
                         "continuar.",
                         SIM_S(sim_clock_text(frame, remaining == INT64_MAX ? 0 : remaining))),
                &text);
        app_space_y(app, APP_SPACE_2);
        Str8 label = S8("Continuar a prova");
        f32 w = 18.0f + 12.0f + 8.0f + app_measure(&app->text.button, label) + 20.0f;
        App_Button go = {
            .kind = APP_BUTTON_PRIMARY,
            .icon = app->icons[APP_ICON_PLAY],
            .icon_size = 12.0f,
            .label = label,
            .text = &app->text.button,
            .box = {.width = ui_fixed(w), .height = ui_fixed(40.0f)},
        };
        go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(app->ui, S8("sim-continuar")), &go).clicked) {
            simulados_toggle_pause(app);
        }
    }
}

// A prova: o cabeçalho, as questões por disciplina e o gabarito preenchido, numa coluna; pausada,
// o aviso da pausa no lugar das questões e do gabarito.
static void simulados_prova(App *app)
{
    App_Sim *s = &app->sim;
    sim_docs_sync(app);
    if (s->prova.item_count == 0) {
        return;
    }
    if (s->essay_slot > 0) {
        if (app->disc.exam && s->paused_s == 0) {
            sim_essay_page(app); // a discursiva aberta para escrever
            return;
        }
        if (!app->disc.exam) {
            s->essay_slot = 0; // outra tela abriu outra discursiva por cima
        }
        // Pausada, a folha continua presa à prova: o aviso da pausa fica no lugar e, ao continuar,
        // ela volta.
    }
    f32 width = sim_page_width(app);
    UI_NODE(app->ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(app->layout.column),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_CENTER})
    {
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
        {
            sim_prova_header(app, width);
            app_space_y(app, APP_SPACE_4);
            app_divider(app);
            if (s->paused_s > 0) {
                sim_paused(app, width);
            } else {
                sim_questions(app, &s->prova, width, false);
                if (s->prova.essay_count > 0) {
                    app_space_y(app, APP_SPACE_7);
                    sim_essays_section(app, width);
                }
                app_space_y(app, APP_SPACE_7);
                sim_sheet(app, width);
            }
            app_space_y(app, sim_footer_height(app) + APP_SPACE_6);
        }
    }
}

// ---- A linha presa ao pé da janela ------------------------------------------------------------

// Na prova: o tempo que resta (âmbar nos últimos 10 minutos e vermelho no último), as marcadas e as
// para revisar, e "Ir ao gabarito" à direita. Presa ao pé da janela como a de Questões (o fundo da
// página e a régua em cima); chamada pela casca depois do conteúdo. As medidas do rodapé preso da
// prova: as ações (Pausar, ou Continuar, e Ir ao gabarito) reservadas primeiro à direita; o relógio
// com "restantes" e as contagens à esquerda; abaixo de 900 dp, ou quando não cabem numa linha, duas
// (72 dp: o relógio e as ações em cima, as contagens embaixo: no estreito, as contagens corriam por
// baixo dos botões).
typedef struct Sim_Footer {
    f32 width; // a barra
    f32 left;  // a borda da coluna da prova
    f32 right;
    f32 actions; // a largura das ações, da direita
    Str8 counts;
    bool two_lines;
    f32 height;
} Sim_Footer;

static constexpr f32 SIM_FOOTER_TWO_H = 72.0f;

static Sim_Footer sim_footer(App *app)
{
    App_Sim *s = &app->sim;
    const App_Layout *layout = &app->layout;
    Arena *frame = app->frame_arena;
    Sim_Footer f = {.width = layout->width - layout->menu};
    f32 page = sim_page_width(app);
    f.left = layout->margin + (f.width - 2.0f * layout->margin - page) * 0.5f;
    f.right = f.left + page;
    u32 answered = 0, blank = 0, flagged = 0;
    sim_counts(s, &answered, &blank, &flagged);
    f.counts = str8_fmt(frame, "%u de %u objetivas marcadas", answered, s->prova.item_count);
    if (s->prova.essay_count > 0) { // "· 1 de 2 discursivas preenchidas"
        f.counts = str8_fmt(frame, "%.*s  ·  %u de %u discursivas preenchidas", SIM_S(f.counts),
                            sim_essays_filled(&s->prova), s->prova.essay_count);
    }
    if (flagged > 0) {
        f.counts = str8_fmt(frame, "%.*s  ·  %u para revisar", SIM_S(f.counts), flagged);
    }
    f32 pause_w = 12.0f + 12.0f + 8.0f +
                  MAX(app_measure(&app->text.button_small, S8("Pausar")),
                      app_measure(&app->text.button_small, S8("Continuar"))) +
                  14.0f;
    f32 go_w =
        26.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, S8("Ir ao gabarito")) + 18.0f;
    f.actions = pause_w + 10.0f + go_w;
    if (app->ink.active) {
        f.actions += app_ink_toolbar_width() + 20.0f; // as marcações, à esquerda das ações
    }
    UI_TextStyle clock = app_text_style(app->fonts.semibold, APP_TYPE_READING_SANS, 0);
    UI_TextStyle text = app_text_style(app->fonts.regular, APP_TYPE_BODY, 0);
    f32 clock_w = 26.0f + app_timer_width(&clock, S8("00:00:00")) + 8.0f +
                  app_measure(&app->text.row_meta, S8("restantes")) + 40.0f;
    f32 one_line = clock_w + app_measure(&text, f.counts) + 16.0f + f.actions;
    f.two_lines = page < 900.0f || one_line > f.right - f.left;
    f.height = f.two_lines ? SIM_FOOTER_TWO_H : SIM_FOOTER_H;
    return f;
}

static f32 sim_footer_height(App *app) { return sim_footer(app).height; }

// No resultado (sem o rodapé da prova): as ferramentas das marcações numa barrinha flutuante no
// canto de baixo, à esquerda, sobre a revisão das questões.
static void sim_ink_pill(App *app)
{
    const App_Theme *theme = app->theme;
    constexpr f32 PAD = 6.0f;
    constexpr f32 H = 42.0f;
    UI_Style pill = {
        .width = ui_fixed(app_ink_toolbar_width() + 2.0f * PAD),
        .height = ui_fixed(H),
        .background = theme->card,
        .border_color = theme->border_strong,
        .border_width = 1.0f,
        .radius = ui_corners_all(12.0f),
        .float_align_x = UI_ALIGN_START,
        .float_align_y = UI_ALIGN_END,
        .float_offset = {-app->layout.margin + 16.0f, APP_PAGE_END - 16.0f},
    };
    UI_NODE(app->ui, 0, UI_NODE_FLOATING, &pill)
    {
        app_ink_toolbar(app, PAD - 1.0f, H * 0.5f - 1.0f);
    }
}

static void sim_overlay(App *app)
{
    App_Sim *s = &app->sim;
    if (app->state.screen == APP_SCREEN_SIMULADOS &&
        (s->view == APP_SIM_RESULT || s->view == APP_SIM_REVIEW) && app->ink.active) {
        sim_ink_pill(app);
        return;
    }
    if (app->state.screen != APP_SCREEN_SIMULADOS || s->view != APP_SIM_PROVA || !s->has_prova) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_Layout *layout = &app->layout;
    Arena *frame = app->frame_arena;
    Sim_Footer f = sim_footer(app);
    f32 left = f.left;
    f32 right = f.right;
    i64 remaining = sim_remaining(app);
    Color color = s->paused_s > 0    ? theme->text_muted
                  : remaining <= 60  ? app_tone_style(theme, APP_TONE_WRONG).text
                  : remaining <= 600 ? app_tone_style(theme, APP_TONE_EXPLAIN).text
                                     : theme->text;
    UI_Style bar = {
        .width = ui_fixed(f.width),
        .height = ui_fixed(f.height),
        .direction = UI_DIRECTION_COLUMN,
        .background = app_alpha(theme->bg, APP_GLASS_BAR),
        .backdrop = true,
        .float_align_x = UI_ALIGN_START,
        .float_align_y = UI_ALIGN_END,
        .float_offset = {-layout->margin, APP_PAGE_END},
    };
    app->footer_h = f.height;
    UI_NODE(ui, 0, UI_NODE_FLOATING, &bar)
    {
        app_divider(app);
        f32 height = f.height - 1.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(f.width), .height = ui_fixed(height)})
        {
            // Em duas linhas, a de cima (o relógio e as ações) tem 36 dp; a de baixo, as contagens.
            f32 row = f.two_lines ? 36.0f : height;
            f32 row_top = f.two_lines ? 4.0f : 0.0f;
            f32 cy = row_top + row * 0.5f;
            UI_TextStyle clock = app_text_style(app->fonts.semibold, APP_TYPE_READING_SANS, color);
            Str8 time = sim_clock_text(frame, remaining == INT64_MAX ? 0 : remaining);
            app_icon(app, app->icons[APP_ICON_CLOCK], 15.0f, color, left + 9.0f, cy);
            f32 x = left + 26.0f;
            app_timer_text(app, time, &clock, x, app_baseline_center(app, row_top, row, &clock));
            x += app_timer_width(&clock, S8("00:00:00")) + 8.0f;
            UI_TextStyle meta = app->text.row_meta;
            app_text_fit(app, S8("restantes"), &meta, x,
                         app_baseline_center(app, row_top, row, &meta));
            x += app_measure(&meta, S8("restantes")) + 20.0f;
            UI_TextStyle text = app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text);
            if (f.two_lines) {
                app_text_box(app, f.counts, &text, left,
                             app_baseline_center(app, row_top + row, height - row_top - row, &text),
                             right - left, UI_ALIGN_START);
            } else {
                app_rect(app, x, cy - 10.0f, 1.0f, 20.0f, theme->divider, 0.0f);
                x += 20.0f;
                app_text_box(app, f.counts, &text, x, app_baseline_center(app, 0.0f, height, &text),
                             right - f.actions - 16.0f - x, UI_ALIGN_START);
            }
            // A pausa, discreta, à esquerda de "Ir ao gabarito" (que some com a prova pausada).
            bool paused = s->paused_s > 0;
            Str8 pause_label = paused ? S8("Continuar") : S8("Pausar");
            f32 pw =
                12.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, pause_label) + 14.0f;
            Str8 label = S8("Ir ao gabarito");
            f32 w = 26.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, label) + 18.0f;
            App_Button pause = {
                .kind = APP_BUTTON_GHOST,
                .icon = app->icons[paused ? APP_ICON_PLAY : APP_ICON_CIRCLE_PAUSE],
                .icon_size = 12.0f,
                .label = pause_label,
                .text = &app->text.button_small,
                .box = app_place(right - (paused ? 0.0f : w + 10.0f) - pw, cy - 15.0f, pw, 30.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            pause.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            // Pausada, o rodapé só diz que está pausada: a ação de continuar é a do centro, uma só.
            if (paused) {
                UI_TextStyle state =
                    app_text_style(app->fonts.medium, APP_TYPE_META, theme->text_muted);
                f32 sw = app_measure(&state, S8("Pausada"));
                app_text_fit(app, S8("Pausada"), &state, right - sw,
                             app_baseline_center(app, cy - 15.0f, 30.0f, &state));
            } else if (app_button(app, ui_id(ui, S8("sim-pausa")), &pause).clicked) {
                simulados_toggle_pause(app);
            }
            App_Button go = {
                .kind = APP_BUTTON_SECONDARY,
                .icon = app->icons[APP_ICON_CLIPBOARD_LIST],
                .icon_size = 12.0f,
                .label = label,
                .text = &app->text.button_small,
                .box = app_place(right - w, cy - 17.0f, w, 34.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (!paused && app_button(app, ui_id(ui, S8("sim-ir-gabarito")), &go).clicked) {
                s->scroll_gabarito = true;
                if (s->essay_slot > 0) {
                    s->pending_essay = -1; // de uma discursiva: volta à prova, no gabarito
                }
            }
            // As marcações, à esquerda da pausa (só com as questões à vista).
            if (!paused && app->ink.active) {
                app_ink_toolbar(app, right - f.actions, cy);
            }
        }
    }
}
