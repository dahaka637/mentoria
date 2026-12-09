// questoes_alternativas.c — as peças de uma questão que Questões (resolver, revisão) e Simulados
// compartilham: o enunciado, a linha de alternativa e o veredito. A alternativa é um cartão sem
// borda (o fundo um tico acima da página), com a letra num ladrilho, 8 dp entre elas; a escolhida
// ganha o acento (fundo a 9%, borda, ladrilho cheio). Depois de responder, só a certa (verde) e a
// escolhida errada (vermelha, "Sua resposta") se destacam, com o ícone à direita; as outras erradas
// ficam neutras (quatro cartões vermelhos disputavam com a resposta do dono). Cada uma traz o
// porquê embaixo, em texto normal, começado por "Correta:" ou "Incorreta:" em negrito (a cor só no
// rótulo e no marcador); a cor nunca é o único sinal (o ícone e o rótulo, e "Sua resposta" na
// marcada). docs/design-visual.md, "Questões".

typedef enum : u8 {
    QUEST_ALT_IDLE,
    QUEST_ALT_CHOSEN,  // escolhida, ainda sem responder
    QUEST_ALT_STRUCK,  // riscada
    QUEST_ALT_CORRECT, // depois de responder: a certa
    QUEST_ALT_WRONG,   // depois de responder: uma errada (a marcada ou não)
} Quest_AltState;

typedef struct Quest_AltLine {
    UI_Id id;
    Str8 letter; // "A".."E"; no Certo/Errado, "C" e "E"
    Str8 text;   // o texto da alternativa (markdown em linha simples)
    Str8 why;    // o porquê (depois de responder); vazio = nenhum
    Quest_AltState state;
    bool mine;        // depois de responder: foi a que o dono marcou
    bool interactive; // clica e foca (antes de responder)
    f32 width;
    // As marcações (app_tinta.c): a questão e o índice da alternativa, que prendem os traços às
    // palavras dela; vazia = a alternativa não aceita marcações.
    Str8 ink_question;
    u32 ink_option;
} Quest_AltLine;

// O enunciado (o documento já aberto) na largura da coluna, justificado; `index` separa os ids
// de várias questões na mesma tela (a revisão).
static void quest_statement(App *app, App_Doc *doc, u32 index, f32 width, UI_Id scroll)
{
    if (doc != nullptr) {
        (void) app_doc_view(app, doc, ui_id_index(app->ui, S8("enunciado"), index), width, scroll);
    }
}

// O porquê sem o veredito que o formato dos dados manda começar ("Errada: ..."): a tela já põe o
// dela ("Incorreta:"), e os dois juntos saíam "Incorreta: Errada: ...".
static Str8 quest_strip_verdict(Str8 why)
{
    static const Str8 verdicts[] = {APP_STR8_INIT("Certa:"), APP_STR8_INIT("Errada:"),
                                    APP_STR8_INIT("Correta:"), APP_STR8_INIT("Incorreta:")};
    for (u32 i = 0; i < ARRAY_COUNT(verdicts); i++) {
        if (str8_starts_with(why, verdicts[i])) {
            return str8_trim(str8_skip(why, verdicts[i].len));
        }
    }
    return why;
}

// A linha de uma alternativa: o ladrilho da letra, o texto quebrado e, depois de responder, o
// porquê ("Correta:"/"Incorreta:") e o ícone à direita. Devolve o sinal (clique e foco só se
// `interactive`).
static UI_Signal quest_alt_line(App *app, const Quest_Styles *st, const Quest_AltLine *alt)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = alt->interactive ? ui_signal(ui, alt->id) : (UI_Signal) {0};
    App_ToneStyle correct = app_tone_style(theme, APP_TONE_CORRECT);
    App_ToneStyle wrong = app_tone_style(theme, APP_TONE_WRONG);
    UI_TextStyle text = alt->state == QUEST_ALT_STRUCK ? st->alt_muted : st->alt;
    UI_TextStyle letter = st->letter;
    Color fill = app_alpha(theme->overlay, theme->dark ? 0.022f : 0.03f);
    Color border = 0;
    Color badge = app_alpha(theme->overlay, theme->dark ? 0.07f : 0.06f);
    App_IconId mark = APP_ICON_COUNT; // nenhum
    Color mark_color = 0;
    Str8 prefix = {0};
    Str8 tag = {0};
    switch (alt->state) {
    case QUEST_ALT_CHOSEN: // escolhida, antes da correção: o grafite da seleção (escolher não é
                           // acertar; o sálvia, perto do verde, parecia a certa: 30/11)
        fill = app_alpha(theme->overlay, theme->dark ? 0.07f : 0.06f);
        border = app_alpha(theme->text_muted, 0.65f);
        badge = theme->text;
        letter.color = theme->bg;
        break;
    case QUEST_ALT_CORRECT: // a certa: o fundo verde leve e o marcador, sem a borda
        fill = app_alpha(theme->accent, 0.08f);
        border = 0;
        badge = theme->accent;
        letter.color = theme->bg;
        mark = APP_ICON_CIRCLE_CHECK;
        mark_color = correct.text;
        prefix = S8("Correta:");
        tag = alt->mine ? S8("Sua resposta") : (Str8) {0};
        break;
    case QUEST_ALT_WRONG:
        prefix = S8("Incorreta:");
        if (!alt->mine) { // a errada que o dono não marcou: neutra, só o porquê
            break;
        }
        fill = app_alpha(theme->danger, 0.10f);
        border = app_alpha(theme->danger, 0.50f);
        badge = app_alpha(theme->danger, 0.22f);
        letter.color = wrong.text;
        mark = APP_ICON_CIRCLE_XMARK_REGULAR;
        mark_color = wrong.text;
        tag = S8("Sua resposta");
        break;
    case QUEST_ALT_STRUCK:
        letter.color = theme->text_faint;
        break;
    case QUEST_ALT_IDLE:
        break;
    }
    UI_TextStyle tag_style = app_text_style(app->fonts.medium, 13.0f, mark_color);
    constexpr f32 PAD = 14.0f;
    constexpr f32 BADGE = 34.0f;
    constexpr f32 GAP = 8.0f; // entre as alternativas
    f32 text_x = PAD + BADGE + 16.0f;
    f32 right_w = (mark != APP_ICON_COUNT ? 36.0f : 0.0f) +
                  (tag.len > 0 ? app_measure(&tag_style, tag) + 12.0f : 0.0f);
    f32 text_w = MAX(120.0f, alt->width - text_x - PAD - right_w);
    Str8 alt_text = quest_plain(app->frame_arena, alt->text);
    App_Lines lines = app_wrap(&text, alt_text, text_w);
    App_Lines why = {0};
    UI_TextStyle why_style = st->alt_why;
    why_style.color = theme->text;
    // O rótulo em negrito na cor do veredito (a certa verde, a escolhida errada vermelha, as outras
    // apagadas); o corpo em texto normal (o parágrafo inteiro colorido cansava).
    UI_TextStyle prefix_style = why_style;
    prefix_style.font = app->fonts.semibold;
    prefix_style.color = alt->state == QUEST_ALT_CORRECT ? correct.text
                         : alt->mine                     ? wrong.text
                                                         : theme->text_muted;
    Str8 why_text = {0};
    if (alt->why.len > 0) {
        Str8 plain = quest_strip_verdict(quest_plain(app->frame_arena, alt->why));
        why_text = prefix.len > 0 ? str8_fmt(app->frame_arena, "%.*s %.*s", (int) prefix.len,
                                             (const char *) prefix.data, (int) plain.len,
                                             (const char *) plain.data)
                                  : plain;
        why = app_wrap(&why_style, why_text, text_w);
    }
    f32 text_h = (f32) lines.count * QUEST_ALT_LINE;
    f32 why_h = why.count > 0 ? 4.0f + (f32) why.count * QUEST_WHY_LINE : 0.0f;
    f32 pad_y = 13.0f;
    f32 height = MAX(BADGE + 2.0f * 10.0f, 2.0f * pad_y + text_h + why_h);
    UI_Style row = {
        .width = ui_fixed(alt->width),
        .height = ui_fixed(height),
        .background = fill,
        .border_color = border,
        .border_width = border != 0 ? 1.0f : 0.0f,
        .radius = ui_corners_all(10.0f),
        .focus_ring = {.inside = true, .inset = {2.0f, 2.0f, 2.0f, 2.0f}, .radius = 8.0f},
    };
    if (alt->state == QUEST_ALT_IDLE && alt->interactive) { // o hover clareia o cartão
        row.background =
            color_mix(fill, app_alpha(theme->overlay, 0.07f),
                      ui_anim_f32(ui, alt->id, APP_PROP_BACKGROUND, signal.hovered ? 1.0f : 0.0f,
                                  app_hover_motion(signal.hovered)));
    }
    u32 flags = alt->interactive ? (UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE) : 0u;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(alt->width), .height = ui_fixed(height + GAP)})
    {
        UI_NODE(ui, alt->id, flags, &row)
        {
            ui_semantic(
                ui,
                &(UI_Semantic) {
                    .role = UI_ROLE_RADIO,
                    .description = alt->why,
                    .states =
                        (u16) ((alt->state == QUEST_ALT_CHOSEN || alt->mine ? UI_SEM_CHECKED : 0u) |
                               (alt->interactive ? 0u : UI_SEM_READONLY)),
                });
            f32 first_mid = pad_y + QUEST_ALT_LINE * 0.5f;
            f32 badge_y = MAX(10.0f, first_mid - BADGE * 0.5f);
            app_rect(app, PAD, badge_y, BADGE, BADGE, badge, 8.0f);
            app_text_box(app, alt->letter, &letter, PAD,
                         app_baseline_center(app, badge_y, BADGE, &letter), BADGE, UI_ALIGN_CENTER);
            f32 lines_y =
                lines.count == 1 && why.count == 0 ? (height - QUEST_ALT_LINE) * 0.5f : pad_y;
            UI_Style lines_box = app_place(text_x, lines_y, text_w, text_h);
            UI_Id lines_id = 0;
            if (alt->ink_question.len > 0) {
                lines_id = ui_id(
                    ui, str8_fmt(app->frame_arena, "tinta-alt:%.*s#%u", (int) alt->ink_question.len,
                                 (const char *) alt->ink_question.data, alt->ink_option));
                app_ink_lines(app, alt->ink_question, alt->ink_option, lines_id, &lines, alt_text,
                              &text, QUEST_ALT_LINE);
            }
            UI_NODE(ui, lines_id, UI_NODE_ABSOLUTE, &lines_box)
            {
                app_lines_draw(app, &lines, &text, 0.0f, QUEST_ALT_LINE,
                               alt->state == QUEST_ALT_STRUCK);
            }
            if (why.count > 0) {
                f32 why_y = lines_y + text_h + 4.0f;
                UI_Style why_box =
                    app_place(text_x, why_y, text_w, (f32) why.count * QUEST_WHY_LINE);
                UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &why_box)
                {
                    // O rótulo da primeira linha em negrito; o resto na mesma cor.
                    App_Lines rest = why;
                    if (prefix.len > 0 && rest.line[0].len >= prefix.len) {
                        f32 base = (QUEST_WHY_LINE - app_text_line_height(&why_style)) * 0.5f +
                                   app_text_baseline(&why_style);
                        app_text_fit(app, prefix, &prefix_style, 0.0f, base);
                        Str8 tail = str8_skip(rest.line[0], prefix.len);
                        app_text_fit(app, tail, &why_style, app_measure(&prefix_style, prefix),
                                     base);
                        rest.line[0] = (Str8) {0};
                    }
                    app_lines_draw(app, &rest, &why_style, 0.0f, QUEST_WHY_LINE, false);
                }
            }
            f32 right = alt->width - PAD;
            if (mark != APP_ICON_COUNT) {
                app_icon(app, app->icons[mark], 18.0f, mark_color, right - 11.0f, first_mid);
                right -= 36.0f;
            }
            if (tag.len > 0) {
                app_text_box(app, tag, &tag_style, right - app_measure(&tag_style, tag),
                             app_baseline_center(app, first_mid - 10.0f, 20.0f, &tag_style),
                             app_measure(&tag_style, tag), UI_ALIGN_END);
            }
        }
    }
    return signal;
}

// Como o dono escreve a resposta: a letra, "Certo" ou "Errado".
static Str8 quest_answer_label(Str8 answer)
{
    if (str8_equal(answer, S8("certo"))) {
        return S8("Certo");
    }
    return str8_equal(answer, S8("errado")) ? S8("Errado") : answer;
}

static bool quest_is_judge(const Db_Question *question)
{
    return str8_equal(question->format, S8("certo_errado"));
}

static u32 quest_choice_count(const Db_Question *question)
{
    return quest_is_judge(question) ? 2u : question->alternative_count;
}
