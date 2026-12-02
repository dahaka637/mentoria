// discursivas_correcao.c — a correção de uma resposta discursiva (docs/design-visual.md,
// "Discursivas"): a faixa da nota (a nota grande sobre a máxima, o veredito, o resumo de uma linha,
// quem corrigiu e as barras dos critérios), os cartões dos apontamentos (o número na cor do tipo,
// o título, o trecho citado, o comentário e a sugestão de reescrita), ligados aos grifos da folha
// nos dois sentidos, o documento livre do agente e o padrão de resposta, recolhido.

// O selo do veredito à esquerda de `right`, centrado em `cy`; devolve a borda esquerda.
static f32 disc_verdict_seal(App *app, Db_Verdict verdict, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    switch (verdict) {
    case DB_VERDICT_RIGHT:
        return app_seal(app, S8("Certa"), APP_ICON_CIRCLE_CHECK,
                        app_tone_style(theme, APP_TONE_CORRECT).text, theme->accent, right, cy);
    case DB_VERDICT_PARTIAL:
        return app_seal(app, S8("Parcial"), APP_ICON_CIRCLE_EXCLAMATION,
                        app_tone_style(theme, APP_TONE_EXPLAIN).text, theme->warn, right, cy);
    case DB_VERDICT_WRONG:
        return app_seal(app, S8("Errada"), APP_ICON_CIRCLE_XMARK,
                        app_tone_style(theme, APP_TONE_WRONG).text, theme->danger, right, cy);
    case DB_VERDICT_NONE:
        break;
    }
    return right;
}

// Um texto que quebra em linhas na largura do nó (o fluxo da coluna).
static void disc_paragraph(App *app, Str8 text, UI_TextStyle style, f32 width)
{
    style.wrap = UI_WRAP_WORDS;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
    {
        ui_text(app->ui, text, &style);
    }
}

// ---- A faixa da nota ----------------------------------------------------------------------------

// Um critério: o nome (quebra em até três linhas), "2,25 de 3" à direita, o traço e o comentário
// embaixo. O valor e o traço na régua da nota (disc_grade_color: neutros no bom: o verde cheio
// parecia tarefa concluída).
static void disc_criterion(App *app, const Db_DiscursiveScore *s, f32 width)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    Color tone = disc_grade_color(theme, s->grade, s->max);
    UI_TextStyle name = app_text_style(app->fonts.medium, APP_TYPE_BODY, theme->text);
    UI_TextStyle value = app_text_style(app->fonts.semibold, APP_TYPE_BODY, tone);
    Str8 grade = disc_grade_text(arena, s->grade);
    Str8 max = disc_grade_text(arena, s->max);
    Str8 shown = str8_fmt(arena, "%.*s de %.*s", (int) grade.len, (const char *) grade.data,
                          (int) max.len, (const char *) max.data);
    f32 value_w = app_measure(&value, shown);
    f32 name_w = width - value_w - 16.0f;
    constexpr f32 LINE = 20.0f;
    u32 lines = quest_wrap_count(&name, s->name, name_w, 3u);
    f32 extra = LINE * (f32) (lines - 1u);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(34.0f + extra)})
        {
            quest_title_block(app, &name, LINE, s->name, lines, 0.0f, 16.0f, name_w);
            app_text_box(app, shown, &value, width - value_w, 16.0f, value_w, UI_ALIGN_END);
            f32 f = s->max > 0 ? CLAMP((f32) s->grade / (f32) s->max, 0.0f, 1.0f) : 0.0f;
            app_rect(app, 0.0f, 25.0f + extra, width, 4.0f, theme->track, 2.0f);
            if (f > 0.0f) {
                // O bom em `text_muted` (um traço, não uma conquista); o baixo, na cor da régua.
                app_rect(app, 0.0f, 25.0f + extra, MAX(4.0f, width * f), 4.0f,
                         tone == theme->text ? theme->text_muted : tone, 2.0f);
            }
        }
        if (s->comment.len > 0) {
            app_space_y(app, 2.0f);
            disc_paragraph(app, s->comment,
                           app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text_muted),
                           width);
        }
    }
}

// A faixa da nota, na coluna, sem painel em volta (o fundo arredondado fazia outra borda de leitura
// antes da folha; o resultado se destaca pela escala e pelo espaço): a nota grande (SemiBold 48, na
// régua da nota) sobre a máxima, ou o veredito sem nota; o selo, o resumo e quem corrigiu; 24 dp e
// os critérios.
static void disc_score_band(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    const Db_DiscursiveAnswer *a = &app->disc.answer;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(58.0f)})
        {
            f32 x = 0.0f;
            if (a->grade_max > 0) {
                UI_TextStyle big = app_text_style(app->fonts.semibold, 48.0f,
                                                  disc_grade_color(theme, a->grade, a->grade_max));
                Str8 grade = disc_grade_text(arena, a->grade);
                app_text_fit(app, grade, &big, 0.0f, 46.0f);
                x = app_measure(&big, grade) + 10.0f;
                Str8 max = disc_grade_text(arena, a->grade_max);
                UI_TextStyle of =
                    app_text_style(app->fonts.regular, APP_TYPE_ROW, theme->text_muted);
                app_text_fit(app,
                             str8_fmt(arena, "de %.*s", (int) max.len, (const char *) max.data),
                             &of, x, 46.0f);
                x += app_measure(&of, S8("de 1000")) + 14.0f;
            }
            if (a->verdict != DB_VERDICT_NONE) {
                f32 seal_w = app_seal_width(app, S8("Parcial"));
                (void) disc_verdict_seal(app, a->verdict, x + seal_w,
                                         a->grade_max > 0 ? 38.0f : 29.0f);
            }
        }
        if (a->summary.len > 0) {
            app_space_y(app, APP_SPACE_2);
            disc_paragraph(app, a->summary,
                           app_text_style(app->fonts.medium, APP_TYPE_ROW, theme->text), width);
        }
        app_space_y(app, APP_SPACE_3);
        Str8 who = quest_author_name(a->author);
        Str8 when = quest_when(app, a->corrected_at);
        UI_TextStyle meta = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(18.0f)})
        {
            app_icon(app, app->icons[APP_ICON_ROBOT], 12.0f, theme->text_muted, 7.0f, 9.0f);
            app_text_box(app,
                         str8_fmt(arena, "Corrigida por %.*s%s%.*s", (int) who.len,
                                  (const char *) who.data, when.len > 0 ? " · " : "",
                                  (int) when.len, (const char *) when.data),
                         &meta, 20.0f, 13.0f, width - 20.0f, UI_ALIGN_START);
        }
        if (a->score_count > 0) {
            app_space_y(app, APP_SPACE_5);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {
                        .width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN, .gap = 16.0f})
            {
                for (u32 i = 0; i < a->score_count; i++) {
                    disc_criterion(app, &a->scores[i], width);
                }
            }
        }
    }
}

// ---- Os apontamentos ----------------------------------------------------------------------------

// Centraliza o cartão `card` (px, do quadro anterior) na parte visível da moldura `frame` (a que
// a janela mostra), em 160 ms; mais alto que ela, o título fica a 12 dp do topo visível. false se
// o cartão ou a moldura ainda não existem (o primeiro quadro).
static bool disc_center_in_frame(App *app, UI_Id frame, Rect card)
{
    UI_Scroll box = ui_scroll(app->ui, frame);
    UI_Scroll page = ui_scroll(app->ui, app->content_id);
    if (rect_is_empty(card) || rect_is_empty(box.view)) {
        return false;
    }
    Rect visible = box.view;
    if (!rect_is_empty(page.view)) {
        visible.y0 = MAX(visible.y0, page.view.y0);
        visible.y1 = MIN(visible.y1, page.view.y1);
    }
    if (visible.y1 <= visible.y0) {
        visible = box.view;
    }
    f32 top = card.y0 - box.view.y0 + box.offset; // o topo do cartão no conteúdo da moldura
    f32 skip = visible.y0 - box.view.y0;          // a parte da moldura acima da janela
    f32 room = rect_height(visible);
    f32 target = rect_height(card) <= room ? top - skip - (room - rect_height(card)) * 0.5f
                                           : top - skip - 12.0f * app->scale;
    ui_scroll_to(app->ui, frame, MAX(0.0f, target), ui_motion(UI_DURATION_SHORT));
    return true;
}

// O cartão do apontamento `m`, sem moldura: o número na cor do tipo e o título inteiro; embaixo,
// o tipo e a categoria; o trecho citado, o comentário (o documento dele) e "Como fica". Aceso (o
// mouse nele ou no grifo) ou escolhido, o fundo toma a cor e o filete de 2 dp aparece à esquerda.
// `frame`: a moldura que rola os cartões (0 = a página). Devolve o sinal do cartão.
static UI_Signal disc_mark_card(App *app, u32 m, f32 width, UI_Id frame)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    App_Disc *d = &app->disc;
    const Db_DiscursiveMark *mark = &d->answer.marks[m];
    Color color = disc_mark_color(theme, mark->kind);
    bool lit = d->mark_hot == (i32) m || d->mark_pick == (i32) m;
    UI_Id id = ui_id_index(ui, S8("apontamento"), m);
    UI_Signal signal = ui_signal(ui, id);
    if (d->scroll_to_mark && d->mark_pick == (i32) m) {
        bool done = frame != 0 ? disc_center_in_frame(app, frame, ui_rect(ui, id))
                               : disc_scroll_into_view(app, ui_rect(ui, id));
        if (done) {
            d->scroll_to_mark = false;
        }
    }
    constexpr f32 PAD = 16.0f;
    f32 inner = width - 2.0f * PAD;
    UI_Style card = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .padding = {.left = PAD, .right = PAD, .top = 14.0f, .bottom = PAD},
        .background = ui_anim_color(ui, id, APP_PROP_BACKGROUND,
                                    lit ? app_alpha(color, theme->dark ? 0.10f : 0.08f)
                                        : app_alpha(theme->overlay, theme->dark ? 0.02f : 0.018f),
                                    app_hover_motion(lit)),
        .radius = ui_corners_all(10.0f),
        .focus_ring = {.inside = true, .inset = {2.0f, 2.0f, 2.0f, 2.0f}, .radius = 8.0f},
    };
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &card)
    {
        ui_semantic(ui, &(UI_Semantic) {
                            .role = UI_ROLE_BUTTON,
                            .name = app_semantic_fmt(app, "Apontamento %u: %.*s", mark->number,
                                                     (int) mark->title.len,
                                                     (const char *) mark->title.data),
                            .states = d->mark_pick == (i32) m ? (u16) UI_SEM_SELECTED : 0,
                        });
        if (lit) {
            app_rect(app, -PAD, -14.0f + 10.0f, 2.0f, 30.0f, color, 1.0f);
        }
        // O número e o título, que quebra (inteiro, sem reticências).
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .padding = {.left = DISC_BADGE + 10.0f},
                             .direction = UI_DIRECTION_COLUMN,
                             .gap = 2.0f})
        {
            // No vão do preenchimento, à esquerda do título (as coordenadas começam nele).
            disc_badge(app, mark->number, color, true, -10.0f - DISC_BADGE * 0.5f, 11.0f);
            // Três níveis: o título 16, o trecho, o comentário e a sugestão em 14, a categoria e
            // "Como fica" em 13.
            UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text);
            title.wrap = UI_WRAP_WORDS;
            ui_text(ui, mark->title, &title);
            Str8 kind = disc_mark_label(mark->kind);
            Str8 tag =
                mark->category.len > 0
                    ? str8_fmt(arena, "%.*s · %.*s", (int) kind.len, (const char *) kind.data,
                               (int) mark->category.len, (const char *) mark->category.data)
                    : kind;
            UI_TextStyle tag_style = app_text_style(app->fonts.medium, APP_TYPE_META, color);
            tag_style.wrap = UI_WRAP_WORDS;
            ui_text(ui, tag, &tag_style);
        }
        app_space_y(app, 10.0f);
        // O trecho citado, entre aspas, como a banca o leu.
        Str8 quote = str8_substr(d->answer.text, mark->begin, mark->end);
        Str8 excerpt = quest_excerpt(arena, quote, 220u);
        UI_TextStyle quoted = app_text_style(app->fonts.read_italic, 14.0f, theme->text_muted);
        disc_paragraph(app,
                       str8_fmt(arena, "“%.*s”", (int) excerpt.len, (const char *) excerpt.data),
                       quoted, inner);
        if (d->doc_marks[m] != nullptr) {
            app_space_y(app, 6.0f);
            (void) app_doc_view(app, d->doc_marks[m], ui_id_index(ui, S8("apontamento-doc"), m),
                                inner, frame != 0 ? frame : app->content_id);
        }
        // Como fica: o rótulo sálvia (o "aqui está", não o feito) e a reescrita em Literata, sem
        // caixa.
        if (mark->suggestion.len > 0) {
            app_space_y(app, 10.0f);
            UI_TextStyle label = app_text_style(app->fonts.semibold, APP_TYPE_META,
                                                app_tone_style(theme, APP_TONE_INFO).text);
            ui_text(ui, S8("Como fica"), &label);
            app_space_y(app, 3.0f);
            disc_paragraph(app, mark->suggestion,
                           app_text_style(app->fonts.read, APP_TYPE_BODY, theme->text), inner);
        }
    }
    if (signal.clicked) {
        // Com as marcações ocultas (o olho), o clique as mostra e escolhe este.
        bool reveal = d->marks_hidden;
        d->marks_hidden = false;
        d->mark_pick = d->mark_pick == (i32) m && !reveal ? -1 : (i32) m;
        d->scroll_to_text = d->mark_pick >= 0;
    }
    return signal;
}

// O título de uma seção da correção com o olho à direita (ao lado de "Apontamentos · N" com os
// cartões na margem; de "Sua resposta" com eles embaixo): oculta ou mostra as marcações da folha
// (os grifos e as chamadas).
static void disc_title_eye(App *app, App_IconId icon, Str8 title, f32 width)
{
    App_Disc *d = &app->disc;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        quest_section_title(app, 0, icon, title, width - APP_HEADER_TOGGLE_SIZE - 8.0f);
        App_HeaderToggle eye = {
            .id = ui_id(app->ui, S8("olho-marcacoes")),
            .icon = app->icons[d->marks_hidden ? APP_ICON_EYE_SLASH : APP_ICON_EYE],
            .active = d->marks_hidden,
            .tint = app->theme->text,
            .tip = d->marks_hidden ? S8("Mostrar as marcações") : S8("Ocultar as marcações"),
        };
        f32 row = 36.0f; // a linha do título (o alvo do olho a ocupa inteira hoje)
        app_header_toggle(app, &eye, width - APP_HEADER_TOGGLE_SIZE,
                          (row - APP_HEADER_TOGGLE_SIZE) * 0.5f);
        if (eye.clicked) {
            d->marks_hidden = !d->marks_hidden;
            d->mark_pick = -1;
            d->mark_hot = -1;
        }
    }
}

// O degradê de 24 dp (em faixas de 2 dp, do transparente à cor da página) a partir de `y`, na
// largura da moldura: `down`, ficando opaco para baixo (a borda de baixo); senão, para cima.
static void disc_frame_fade(App *app, f32 y, f32 width, bool down)
{
    constexpr u32 STEPS = 12;
    for (u32 i = 0; i < STEPS; i++) {
        f32 t = (f32) (i + 1u) / (f32) STEPS; // 0 longe da borda, 1 nela
        f32 strip = down ? y + (f32) i * 2.0f : y + (f32) (STEPS - 1u - i) * 2.0f;
        app_rect(app, 0.0f, strip, width, 2.0f, app_alpha(app->theme->bg, t * 0.95f), 0.0f);
    }
}

// Os cartões, na ordem dos números, com o título da seção. Com `frame_h` (a altura da folha, na
// margem ao lado dela), dentro de uma moldura sem borda que rola sozinha e acaba junto com o
// papel; sem ele (empilhados embaixo da folha), no fluxo da página. Devolve o apontamento aceso
// pelo mouse num cartão (-1 = nenhum).
static i32 disc_mark_cards(App *app, f32 width, f32 frame_h)
{
    UI_State *ui = app->ui;
    App_Disc *d = &app->disc;
    const Db_DiscursiveAnswer *a = &d->answer;
    u32 count = MIN(a->mark_count, APP_DISC_MARKS_MAX);
    i32 hot = -1;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        Str8 title = str8_fmt(app->frame_arena, "Apontamentos · %u", count);
        if (frame_h > 0.0f) {
            disc_title_eye(app, APP_ICON_HIGHLIGHTER, title, width);
        } else {
            quest_section_title(app, 0, APP_ICON_HIGHLIGHTER, title, width);
        }
        app_space_y(app, APP_SPACE_2);
        UI_Id frame = frame_h > 0.0f ? ui_id(ui, S8("apontamentos-moldura")) : 0;
        UI_Style list = {
            .width = ui_fixed(width),
            .height = frame_h > 0.0f ? ui_fixed(frame_h) : ui_fit(),
            .direction = UI_DIRECTION_COLUMN,
            .gap = 12.0f,
        };
        UI_NODE(ui, frame, frame != 0 ? UI_NODE_SCROLL_Y : 0, &list)
        {
            for (u32 m = 0; m < count; m++) {
                if (disc_mark_card(app, m, width, frame).hovered) {
                    hot = (i32) m;
                }
            }
        }
        // Há mais cartões numa direção: o degradê de 24 dp naquela borda (o último cartão cortado
        // não dizia que a moldura rola). Por cima, sem ocupar lugar nem pegar o mouse; no fim da
        // rolagem, some.
        if (frame != 0) {
            UI_Scroll scroll = ui_scroll(ui, frame);
            f32 top = 36.0f + APP_SPACE_2; // o título e o vão até a moldura
            if (scroll.offset > 1.0f) {
                disc_frame_fade(app, top, width, false);
            }
            if (scroll.offset < scroll.max - 1.0f) {
                disc_frame_fade(app, top + frame_h - 24.0f, width, true);
            }
        }
    }
    return hot;
}

// O apontamento de número `number` (o índice na lista), ou -1.
static i32 disc_mark_by_number(const Db_DiscursiveAnswer *a, u32 number)
{
    for (u32 m = 0; m < a->mark_count && m < APP_DISC_MARKS_MAX; m++) {
        if (a->marks[m].number == number) {
            return (i32) m;
        }
    }
    return -1;
}

// O link "#apontamento-N" do documento (sem o "#"): escolhe o apontamento N e pede a rolagem até o
// grifo dele. false se o link não é de um apontamento desta correção.
static bool disc_pick_anchor(App_Disc *d, Str8 anchor)
{
    Str8 prefix = S8("apontamento-");
    i64 number = 0;
    if (!str8_starts_with(anchor, prefix) || !str8_to_i64(str8_skip(anchor, prefix.len), &number) ||
        number <= 0 || number > (i64) APP_DISC_MARKS_MAX) {
        return false;
    }
    i32 m = disc_mark_by_number(&d->answer, (u32) number);
    if (m < 0) {
        return false;
    }
    d->mark_pick = m;
    d->scroll_to_text = true;
    d->marks_hidden = false;
    return true;
}

// ---- O documento e o padrão ---------------------------------------------------------------------

// O documento livre da correção, sem um título antes dele ("A correção do agente" repetia a autoria
// da faixa da nota, e o documento tem os títulos dele); o link "#apontamento-3" escolhe o
// apontamento e leva ao grifo.
static void disc_correction_doc(App *app, f32 width)
{
    App_Disc *d = &app->disc;
    if (d->doc_correction == nullptr) {
        return;
    }
    App_DocEvents events = app_doc_view(app, d->doc_correction, ui_id(app->ui, S8("correcao-doc")),
                                        MIN(width, 900.0f), app->content_id);
    if (events.anchor.len > 0) {
        (void) disc_pick_anchor(d, events.anchor);
    }
}

// Uma linha que abre e recolhe (44 dp: o ícone, o título, "Mostrar"/"Recolher" e a seta; o estado
// na semântica). Devolve o clique.
static bool disc_fold_row(App *app, UI_Id id, App_IconId icon, Str8 title, bool open, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    UI_Style row = {
        .width = ui_fixed(width),
        .height = ui_fixed(44.0f),
        .background = app_row_veil(app, id, signal),
        .radius = ui_corners_all(10.0f),
        .focus_ring = {.inside = true, .inset = {2.0f, 2.0f, 2.0f, 2.0f}, .radius = 8.0f},
    };
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &row)
    {
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                .name = title,
                                .states = open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED});
        app_icon(app, app->icons[icon], 16.0f, theme->text_muted, 18.0f, 22.0f);
        UI_TextStyle text = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text);
        app_text_fit(app, title, &text, 40.0f, app_baseline_center(app, 0.0f, 44.0f, &text));
        UI_TextStyle hint = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        Str8 label = open ? S8("Recolher") : S8("Mostrar");
        f32 hint_w = app_measure(&hint, label);
        app_text_fit(app, label, &hint, width - 38.0f - hint_w,
                     app_baseline_center(app, 0.0f, 44.0f, &hint));
        app_icon(app, app->icons[open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN], 12.0f,
                 theme->text_muted, width - 20.0f, 22.0f);
    }
    return signal.clicked;
}

// O padrão de resposta: a linha que abre e recolhe e, aberto, o documento na borda da coluna (a
// curta mostra antes as respostas aceitas: o recuo de 40 abria uma terceira borda de leitura).
static void disc_standard(App *app, f32 width)
{
    UI_State *ui = app->ui;
    App_Disc *d = &app->disc;
    if (d->doc_standard == nullptr) {
        return;
    }
    if (disc_fold_row(app, ui_id(ui, S8("padrao")), APP_ICON_BOOK_OPEN, S8("Padrão de resposta"),
                      d->standard_open, width)) {
        d->standard_open = !d->standard_open;
    }
    if (d->standard_open) {
        app_space_y(app, APP_SPACE_2);
        (void) app_doc_view(app, d->doc_standard, ui_id(ui, S8("padrao-doc")), MIN(width, 860.0f),
                            app->content_id);
    }
}
