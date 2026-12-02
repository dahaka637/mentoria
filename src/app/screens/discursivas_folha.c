// discursivas_folha.c — a folha de prova das discursivas (docs/design-visual.md, "Discursivas"):
// um papel pautado com as linhas numeradas na margem esquerda, o texto em Literata sobre a pauta e
// a margem direita do corretor, e a barra de formatação por cima (negrito, itálico, sublinhado,
// título, os alinhamentos e o recuo). Na escrita, o campo rico do motor, sem moldura, fica sobre a
// pauta (a entrelinha do texto é a da pauta: cada linha cai num risco); as linhas que ele quebrou
// vão com a resposta (ui_text_field_lines). Na leitura, o texto rico do motor desenha a resposta
// com as linhas gravadas e a formatação, e os grifos dos apontamentos por baixo das letras; o
// número de cada apontamento fica na margem do corretor, na linha em que o trecho começa.

static constexpr f32 DISC_LINE = 36.0f;      // a entrelinha: a distância entre dois riscos
static constexpr f32 DISC_TEXT_SIZE = 18.0f; // Literata
static constexpr f32 DISC_TEXT_MAX = 720.0f; // a largura do texto (~85 caracteres, como a da prova)
static constexpr f32 DISC_GUTTER = 58.0f;    // a margem dos números, até o começo do texto
static constexpr f32 DISC_MARGIN = 64.0f;    // a margem do corretor, depois do texto
static constexpr f32 DISC_PAD_Y = 20.0f;     // do topo do papel à primeira linha (e no pé)
static constexpr f32 DISC_BADGE = 20.0f;     // o número de um apontamento
static constexpr f32 DISC_INDENT = 36.0f;    // o recuo da primeira linha do parágrafo
static constexpr f32 DISC_TOOL = 34.0f;      // um botão da barra de formatação

// A largura do texto da folha numa coluna de `width` dp.
static f32 disc_text_width(f32 width)
{
    return MIN(DISC_TEXT_MAX, MAX(240.0f, width - DISC_GUTTER - DISC_MARGIN));
}

static f32 disc_sheet_width(f32 width)
{
    return DISC_GUTTER + disc_text_width(width) + DISC_MARGIN;
}

// O texto da folha: Literata 18 com a entrelinha da pauta e as faces das marcas (a mesma na
// escrita, no envio e na leitura: é ela que decide onde as linhas quebram).
static UI_TextStyle disc_sheet_text(const App *app)
{
    UI_TextStyle style = app_text_style(app->fonts.read, DISC_TEXT_SIZE, app->theme->text);
    style.line_height = DISC_LINE / font_vmetrics(style.font, style.size).line_height;
    style.bold = app->fonts.read_semibold;
    style.italic = app->fonts.read_italic;
    style.bold_italic = app->fonts.read_semibold_italic;
    style.indent = DISC_INDENT;
    return style;
}

// O id do campo da folha: fixo (o envio o procura antes da construção, fora do escopo da tela).
static UI_Id disc_sheet_id(void) { return ui_id_in(0, S8("discursiva-folha")); }

// A cor de um tipo de apontamento.
static Color disc_mark_color(const App_Theme *theme, Db_MarkKind kind)
{
    switch (kind) {
    case DB_MARK_ERROR:
        return theme->danger;
    case DB_MARK_ATTENTION:
        return theme->warn;
    case DB_MARK_GOOD:
        return theme->accent;
    case DB_MARK_SUGGESTION:
        return theme->info;
    }
    return theme->info;
}

static Str8 disc_mark_label(Db_MarkKind kind)
{
    static const Str8 labels[] = {APP_STR8_INIT("Erro"), APP_STR8_INIT("Atenção"),
                                  APP_STR8_INIT("Acerto"), APP_STR8_INIT("Sugestão")};
    return kind < ARRAY_COUNT(labels) ? labels[kind] : (Str8) {0};
}

// O papel: o fundo, a margem dos números (o filete vertical) e, para cada uma das `rows` linhas, o
// risco e o número (`over`: as linhas escritas depois dela, até `written`, passam do máximo e saem
// em vermelho; a de continuação, vazia, não; `min`: a linha do mínimo leva o tique neutro).
// Coordenadas no nó do papel. O fundo é firme (a onda do fundo atravessava a folha, que é a
// superfície mais estável da página), na cor de antes sobre a página.
static void disc_paper(App *app, f32 width, u32 rows, u32 min, u32 over, u32 written)
{
    const App_Theme *theme = app->theme;
    f32 height = DISC_PAD_Y * 2.0f + (f32) rows * DISC_LINE;
    app_rect(app, 0.0f, 0.0f, width, height,
             color_mix(theme->bg, theme->overlay, theme->dark ? 0.035f : 0.03f), 14.0f);
    app_rect(app, DISC_GUTTER - 12.0f, 10.0f, 1.0f, height - 20.0f,
             app_alpha(theme->danger, theme->dark ? 0.30f : 0.25f), 0.0f);
    UI_TextStyle number = app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_faint);
    UI_TextStyle sheet = disc_sheet_text(app);
    f32 baseline = app_text_baseline(&sheet);
    for (u32 l = 0; l < rows; l++) {
        f32 top = DISC_PAD_Y + (f32) l * DISC_LINE;
        bool beyond = over > 0 && l + 1 > over && l + 1 <= written;
        if (beyond) {
            app_rect(app, 2.0f, top, width - 4.0f, DISC_LINE, app_alpha(theme->danger, 0.07f),
                     0.0f);
        }
        app_rect(app, DISC_GUTTER - 4.0f, top + baseline + 6.0f, width - DISC_GUTTER - 4.0f, 1.0f,
                 beyond ? app_alpha(theme->danger, 0.45f)
                        : app_alpha(theme->overlay, theme->dark ? 0.10f : 0.11f),
                 0.0f);
        UI_TextStyle n = number;
        n.color = beyond ? theme->danger : theme->text_faint;
        app_text_box(app, str8_fmt(app->frame_arena, "%u", l + 1), &n, 0.0f, top + baseline,
                     DISC_GUTTER - 22.0f, UI_ALIGN_END);
        if (min > 0 && l + 1 == min) {
            app_rect(app, DISC_GUTTER - 15.0f, top + baseline - 8.0f, 7.0f, 2.0f, theme->text_muted,
                     1.0f);
            // O tique se explica com o mouse (parecia um sinal solto).
            UI_Id tick = ui_id(app->ui, S8("folha-minimo"));
            Str8 tip = str8_fmt(app->frame_arena, "Mínimo: %u linhas", min);
            UI_NODE(app->ui, tick,
                    UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW | UI_NODE_KEEP_FOCUS,
                    &(UI_Style) {.float_offset = {DISC_GUTTER - 19.0f, top + baseline - 15.0f},
                                 .width = ui_fixed(15.0f),
                                 .height = ui_fixed(16.0f)})
            {
                // A marca é um sinal gráfico com a dica: uma imagem com o nome (o papel de texto é
                // só da coleta, ui.h).
                ui_semantic(app->ui, &(UI_Semantic) {.role = UI_ROLE_IMAGE, .name = tip});
                app_tip(app, tick, ui_signal(app->ui, tick).hovered, APP_TIP_RIGHT, 15.0f, 16.0f,
                        6.0f, tip, (Str8) {0});
            }
        }
    }
}

// ---- A barra de formatação ----------------------------------------------------------------------

// Um botão da barra em (x, 0): o ícone, aceso quando o estilo vale onde está o cursor, e a dica.
// Não tira o foco do campo (UI_NODE_KEEP_FOCUS): a seleção e o cursor continuam lá. Devolve o
// clique.
static bool disc_tool(App *app, UI_Id id, App_IconId icon, bool on, f32 x, Str8 tip, Str8 hint)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    UI_Style box = app_place(x, 0.0f, DISC_TOOL, DISC_TOOL);
    box.radius = ui_corners_all(8.0f);
    box.background =
        ui_anim_color(ui, id, APP_PROP_BACKGROUND,
                      on               ? app_alpha(theme->overlay, theme->dark ? 0.14f : 0.12f)
                      : signal.hovered ? app_alpha(theme->overlay, theme->dark ? 0.08f : 0.07f)
                                       : 0u,
                      app_hover_motion(signal.hovered));
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_KEEP_FOCUS, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_SWITCH,
                                        .name = tip,
                                        .description = hint,
                                        .states = on ? (u16) UI_SEM_CHECKED : 0});
        Color ink = on ? theme->text : signal.hovered ? theme->text : theme->text_muted;
        app_icon(app, app->icons[icon], 14.0f, ink, DISC_TOOL * 0.5f, DISC_TOOL * 0.5f);
        app_tip(app, id, signal.hovered, APP_TIP_BELOW, DISC_TOOL, DISC_TOOL, 8.0f, tip, hint);
    }
    return signal.clicked;
}

// Um filete entre os grupos da barra em `x`.
static void disc_tool_rule(App *app, f32 x)
{
    app_rect(app, x, 8.0f, 1.0f, DISC_TOOL - 16.0f, app->theme->divider, 0.0f);
}

// O título: o parágrafo (ou os da seleção) centralizado e todo em negrito; aplicado de novo, volta
// a ser texto. A seleção e o cursor ficam onde estavam.
static void disc_toggle_title(UI_TextEdit *e)
{
    u32 cursor = e->cursor;
    u32 anchor = e->anchor;
    u32 start = MIN(cursor, anchor);
    while (start > 0 && e->data[start - 1] != '\n') {
        start--;
    }
    u32 end = MAX(cursor, anchor);
    while (end < e->len && e->data[end] != '\n') {
        end++;
    }
    e->anchor = start;
    e->cursor = end;
    bool bold = start < end && (ui_text_edit_marks(e) & UI_RICH_BOLD) != 0;
    bool centered = (ui_text_edit_paragraph(e) & UI_RICH_ALIGN) == UI_RICH_ALIGN_CENTER;
    if (bold && centered) {
        ui_text_edit_set_paragraph(e, 0, UI_RICH_ALIGN);
        ui_text_edit_toggle_marks(e, UI_RICH_BOLD);
    } else {
        ui_text_edit_set_paragraph(e, UI_RICH_ALIGN_CENTER, UI_RICH_ALIGN);
        if (!bold && start < end) {
            ui_text_edit_toggle_marks(e, UI_RICH_BOLD);
        }
    }
    e->anchor = anchor;
    e->cursor = cursor;
}

// As marcas da barra (o mesmo em todo editor) e o título, os alinhamentos e o recuo (só na folha).
typedef struct Disc_InlineTool {
    App_IconId icon;
    u8 mark;
    const char *tip;
    const char *hint;
} Disc_InlineTool;

static const Disc_InlineTool DISC_INLINE_TOOLS[] = {
    {APP_ICON_BOLD, UI_RICH_BOLD, "Negrito", "Ctrl+B"},
    {APP_ICON_ITALIC, UI_RICH_ITALIC, "Itálico", "Ctrl+I"},
    {APP_ICON_UNDERLINE, UI_RICH_UNDERLINE, "Sublinhado", "Ctrl+U"},
};

typedef struct Disc_AlignTool {
    App_IconId icon;
    u8 align;
    const char *tip;
} Disc_AlignTool;

static const Disc_AlignTool DISC_ALIGN_TOOLS[] = {
    {APP_ICON_ALIGN_LEFT, 0, "Alinhar à esquerda"},
    {APP_ICON_ALIGN_CENTER, UI_RICH_ALIGN_CENTER, "Centralizar"},
    {APP_ICON_ALIGN_RIGHT, UI_RICH_ALIGN_END, "Alinhar à direita"},
    {APP_ICON_ALIGN_JUSTIFY, UI_RICH_ALIGN_JUSTIFY, "Justificar"},
};

// O título, os alinhamentos e o recuo, a partir de `x` no grupo; devolve o fim.
static f32 disc_paragraph_tools(App *app, f32 x, u8 marks, u8 paragraph)
{
    UI_State *ui = app->ui;
    UI_TextEdit *e = &app->disc.edit;
    u8 align = paragraph & UI_RICH_ALIGN;
    disc_tool_rule(app, x + 4.0f);
    x += 10.0f;
    bool title = (marks & UI_RICH_BOLD) != 0 && align == UI_RICH_ALIGN_CENTER;
    if (disc_tool(app, ui_id(ui, S8("ferramenta-titulo")), APP_ICON_HEADING, title, x, S8("Título"),
                  S8("centralizado e em negrito"))) {
        disc_toggle_title(e);
    }
    x += DISC_TOOL + 2.0f;
    disc_tool_rule(app, x + 4.0f);
    x += 10.0f;
    for (u32 i = 0; i < ARRAY_COUNT(DISC_ALIGN_TOOLS); i++) {
        UI_Id id = ui_id_index(ui, S8("ferramenta-alinhar"), i);
        if (disc_tool(app, id, DISC_ALIGN_TOOLS[i].icon, align == DISC_ALIGN_TOOLS[i].align, x,
                      str8_cstr(DISC_ALIGN_TOOLS[i].tip), (Str8) {0})) {
            ui_text_edit_set_paragraph(e, DISC_ALIGN_TOOLS[i].align, UI_RICH_ALIGN);
        }
        x += DISC_TOOL + 2.0f;
    }
    disc_tool_rule(app, x + 4.0f);
    x += 10.0f;
    bool indent = (paragraph & UI_RICH_INDENT) != 0;
    if (disc_tool(app, ui_id(ui, S8("ferramenta-recuo")), APP_ICON_INDENT, indent, x,
                  S8("Recuo do parágrafo"), (Str8) {0})) {
        ui_text_edit_set_paragraph(e, indent ? 0 : UI_RICH_INDENT, UI_RICH_INDENT);
    }
    return x + DISC_TOOL;
}

// A largura do grupo das ferramentas: as marcas e, com `full`, o título, os alinhamentos e o
// recuo.
static f32 disc_tools_width(bool full)
{
    u32 inline_count = ARRAY_COUNT(DISC_INLINE_TOOLS);
    u32 align_count = ARRAY_COUNT(DISC_ALIGN_TOOLS);
    f32 marks = (f32) inline_count * (DISC_TOOL + 2.0f);
    f32 paragraph = 3.0f * 10.0f + (2.0f + (f32) align_count) * (DISC_TOOL + 2.0f);
    return full ? marks + paragraph - 2.0f : marks - 2.0f;
}

// Os atalhos da formatação (Ctrl+B, Ctrl+I, Ctrl+U) com o campo focado: antes da construção dele,
// que fica com todas as teclas.
static void disc_format_keys(App *app)
{
    static const Key keys[] = {KEY_B, KEY_I, KEY_U};
    for (u32 i = 0; i < ARRAY_COUNT(keys); i++) {
        while (ui_key_take(app->ui, disc_sheet_id(), keys[i], MOD_CTRL)) {
            ui_text_edit_toggle_marks(&app->disc.edit, DISC_INLINE_TOOLS[i].mark);
        }
    }
}

// As ferramentas da formatação num grupo em (left, top) do nó atual: as marcas e, na folha
// (`full`), o título, os alinhamentos e o recuo. Cada uma acesa quando vale onde está o cursor.
static void disc_tools(App *app, f32 left, f32 top, bool full)
{
    UI_State *ui = app->ui;
    UI_TextEdit *e = &app->disc.edit;
    u8 marks = ui_text_edit_marks(e);
    u8 paragraph = ui_text_edit_paragraph(e);
    UI_Style group = app_place(left, top, disc_tools_width(full), DISC_TOOL);
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &group)
    {
        f32 x = 0.0f;
        for (u32 i = 0; i < ARRAY_COUNT(DISC_INLINE_TOOLS); i++) {
            const Disc_InlineTool *tool = &DISC_INLINE_TOOLS[i];
            UI_Id id = ui_id_index(ui, S8("ferramenta-marca"), i);
            if (disc_tool(app, id, tool->icon, (marks & tool->mark) != 0, x, str8_cstr(tool->tip),
                          str8_cstr(tool->hint))) {
                ui_text_edit_toggle_marks(e, tool->mark);
            }
            x += DISC_TOOL + 2.0f;
        }
        if (full) {
            (void) disc_paragraph_tools(app, x - 2.0f, marks, paragraph);
        }
    }
}

// ---- A escrita ----------------------------------------------------------------------------------

// A folha em branco (ou com o rascunho): o papel com tantas linhas quanto o máximo da questão (ou
// as escritas, mais uma, quando passam dele) e o campo por cima. `width`: a coluna da folha. A
// barra de formatação fica na faixa de cima da escrita (discursivas.c).
static UI_TextFieldResult disc_sheet_writer(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Disc *d = &app->disc;
    const Db_Discursive *q = &d->d;
    f32 text_w = disc_text_width(width);
    f32 sheet_w = disc_sheet_width(width);
    UI_TextStyle text = disc_sheet_text(app);
    UI_Id id = disc_sheet_id();
    u32 *starts = nullptr;
    u32 lines = ui_text_field_lines(ui, id, &d->edit, &text, app->frame_arena, &starts);
    d->sheet_lines = lines;
    u32 max = q->lines_max > 0 ? (u32) q->lines_max : 30u;
    u32 rows = MAX(max, lines + (lines >= max ? 1u : 0u));
    f32 height = DISC_PAD_Y * 2.0f + (f32) rows * DISC_LINE;
    if (d->focus_sheet) {
        ui_focus_set(ui, id, false);
        d->focus_sheet = false;
    }
    UI_TextFieldResult result = {0};
    disc_format_keys(app);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(sheet_w), .height = ui_fixed(height)})
    {
        disc_paper(app, sheet_w, rows, (u32) MAX(q->lines_min, 0), max, lines);
        UI_TextFieldStyle style = {
            .box = {.width = ui_fixed(text_w), .height = ui_fixed((f32) rows * DISC_LINE)},
            .text = text,
            .placeholder = S8("Escreva aqui a sua resposta."),
            .placeholder_color = theme->note,
            .selection = theme->selection,
            .caret = theme->info,
            .caret_width = APP_CARET_WIDTH,
            .caret_height = 22.0f,
        };
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE,
                &(UI_Style) {.float_offset = {DISC_GUTTER, DISC_PAD_Y},
                             .width = ui_fixed(text_w),
                             .height = ui_fixed((f32) rows * DISC_LINE)})
        {
            result = ui_text_field(ui, id, &d->edit, &style);
        }
    }
    return result;
}

// ---- A leitura ---------------------------------------------------------------------------------

// O número de um apontamento (um círculo na cor dele) centrado em (cx, cy); aceso, cheio.
static void disc_badge(App *app, u32 number, Color color, bool hot, f32 cx, f32 cy)
{
    const App_Theme *theme = app->theme;
    f32 r = DISC_BADGE * 0.5f;
    app_outline_rect(app, cx - r, cy - r, DISC_BADGE, DISC_BADGE,
                     hot ? color : app_alpha(color, theme->dark ? 0.20f : 0.16f),
                     app_alpha(color, hot ? 1.0f : 0.55f), r);
    UI_TextStyle style =
        app_text_style(app->fonts.semibold, APP_TYPE_CAPTION, hot ? theme->bg : color);
    app_text_box(app, str8_fmt(app->frame_arena, "%u", number), &style, cx - r,
                 app_baseline_center(app, cy - r, DISC_BADGE, &style), DISC_BADGE, UI_ALIGN_CENTER);
}

// Rola a página até o retângulo `rect` (px, do quadro anterior) quando ele não está à vista: ele
// fica a um terço da altura da janela. false se o retângulo ainda não existe (o primeiro quadro).
static bool disc_scroll_into_view(App *app, Rect rect)
{
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    if (rect_is_empty(rect) || rect_is_empty(scroll.view)) {
        return false;
    }
    f32 margin = 80.0f * app->scale;
    if (rect.y0 >= scroll.view.y0 + margin && rect.y1 <= scroll.view.y1 - margin) {
        return true;
    }
    f32 target = scroll.offset + (rect.y0 - scroll.view.y0) - rect_height(scroll.view) / 3.0f;
    ui_scroll_to(app->ui, app->content_id, MAX(0.0f, target), ui_motion(UI_DURATION_MEDIUM));
    return true;
}

// A linha da folha em que fica o byte `pos` da resposta.
static u32 disc_answer_line_of(const Db_DiscursiveAnswer *a, u32 pos)
{
    u32 line = 0;
    for (u32 l = 1; l < a->line_count && a->lines[l] <= pos; l++) {
        line = l;
    }
    return line;
}

// O apontamento do byte `pos` (o de trecho menor, se vários o cobrem); -1 se nenhum.
static i32 disc_mark_at(const Db_DiscursiveAnswer *a, u32 count, i64 pos)
{
    i32 found = -1;
    u32 span = UINT32_MAX;
    for (u32 m = 0; pos >= 0 && m < count; m++) {
        const Db_DiscursiveMark *mark = &a->marks[m];
        if ((u32) pos >= mark->begin && (u32) pos < mark->end && mark->end - mark->begin < span) {
            span = mark->end - mark->begin;
            found = (i32) m;
        }
    }
    return found;
}

// As linhas da folha na leitura: a página inteira (o máximo da questão, e pelo menos 30), ou as
// escritas, se passam dela. A resposta curta de duas linhas fica numa folha de 30, como na prova.
static u32 disc_reader_rows(const App_Disc *d)
{
    u32 page = MAX(30u, d->d.lines_max > 0 ? (u32) d->d.lines_max : 0u);
    return MAX(d->answer.line_count, page);
}

// A altura do papel da leitura (dp).
static f32 disc_reader_height(const App_Disc *d)
{
    return DISC_PAD_Y * 2.0f + (f32) disc_reader_rows(d) * DISC_LINE;
}

static constexpr f32 DISC_REF_SIZE = 12.0f; // a chamada de um apontamento (Inter SemiBold)
static constexpr f32 DISC_REF_RAISE = 7.0f; // a base dela acima da do texto
static constexpr f32 DISC_REF_HIT = 6.0f;   // o alvo além do número, de cada lado

// O caractere em `pos` é parte de uma palavra (letra ou algarismo, com os acentos do português).
static bool disc_word_char(Str8 text, u32 pos)
{
    UTF8Decode c = utf8_decode(text.data + pos, text.len - pos);
    u32 cp = c.codepoint;
    return (cp >= '0' && cp <= '9') || ((cp | 0x20u) >= 'a' && (cp | 0x20u) <= 'z') ||
           (cp >= 0xC0u && cp <= 0x24Fu && cp != 0xD7u && cp != 0xF7u);
}

// O byte depois do qual vem a chamada do trecho [begin, end): o fim dele sem os espaços e as
// quebras do fim; se ele acaba no meio de uma palavra, o fim da palavra (a chamada não a parte).
static u32 disc_ref_at(Str8 text, u32 begin, u32 end)
{
    end = MIN(end, (u32) text.len);
    while (end > begin && (text.data[end - 1] == ' ' || text.data[end - 1] == '\n')) {
        end--;
    }
    u32 last = end; // o começo do último caractere do trecho
    while (last > begin && (last == end || (text.data[last] & 0xC0u) == 0x80u)) {
        last--;
    }
    if (end > begin && disc_word_char(text, last)) {
        // O trecho acaba numa letra: a chamada vai ao fim da palavra, se ela continua.
        while (end < text.len && disc_word_char(text, end)) {
            end += utf8_decode(text.data + end, text.len - end).size;
        }
    }
    return end;
}

// ---- A seleção na leitura ----------------------------------------------------------------------
// Como nos documentos (app_doc_view.c): arrastar seleciona, o duplo clique pega a palavra e o
// triplo o parágrafo, o Shift estende a partir da ponta fixa; Ctrl+C copia, e Ctrl+A e o menu de
// contexto pegam a resposta inteira. O fundo é o da seleção dos campos, por cima dos grifos.

// O id do texto da leitura: fixo (o clique, o Ctrl+A e o menu o procuram fora da construção).
static UI_Id disc_reader_text_id(void) { return ui_id_in(0, S8("discursiva-leitura-texto")); }

static bool disc_sel_any(const App_Disc *d) { return d->sel.anchor != d->sel.focus; }

// O lugar do cursor sob `p` (px) na leitura do quadro anterior (com `inside`, o caractere sob ele).
static u32 disc_sel_caret(App *app, V2 p, bool inside)
{
    const Db_DiscursiveAnswer *a = &app->disc.answer;
    UI_TextStyle text = disc_sheet_text(app);
    UI_RichText rich = {.style = a->style,
                        .first_paragraph = a->first_paragraph,
                        .breaks = a->lines,
                        .break_count = a->line_count};
    u32 at = ui_rich_text_caret(app->ui, disc_reader_text_id(), a->text, &text, &rich, p, inside);
    return MIN(at, (u32) a->text.len);
}

// Move a ponta móvel para `pos` sem soltar a faixa do clique.
static void disc_sel_extend(App_DiscSel *s, u32 pos)
{
    if (pos < s->from) {
        s->anchor = s->to;
        s->focus = pos;
    } else {
        s->anchor = s->from;
        s->focus = MAX(pos, s->to);
    }
}

// O parágrafo (entre duas quebras) que contém `pos`: o triplo clique.
static void disc_paragraph_at(Str8 text, u32 pos, u32 *begin, u32 *end)
{
    u32 b = MIN(pos, (u32) text.len);
    u32 e = b;
    while (b > 0 && text.data[b - 1] != '\n') {
        b--;
    }
    while (e < text.len && text.data[e] != '\n') {
        e++;
    }
    *begin = b;
    *end = e;
}

// O botão esquerdo apertado em `event->position` (o app chama antes da construção): sobre as letras
// da leitura do quadro anterior, fica pendente até a construção (que confere que nada a cobre); em
// qualquer outro lugar, tira a seleção. Não consome o evento: o clique num grifo o escolhe.
static void disc_sheet_mouse_down(App *app, const InputEvent *event)
{
    App_Disc *d = &app->disc;
    App_DiscSel *s = &d->sel;
    Rect rect = d->sheet_shown ? ui_rect(app->ui, disc_reader_text_id()) : (Rect) {0};
    if (!rect_is_empty(rect) && rect_contains(rect, event->position) && d->answer.text.len > 0) {
        s->pending = true;
        s->pending_at = event->position;
        s->pending_mods = event->mods;
    } else if (disc_sel_any(d) || s->dragging) {
        s->anchor = s->focus = s->from = s->to = 0;
        s->dragging = false;
        app_request_frame(app);
    }
}

// Na construção da leitura: o botão apertado sobre ela (`landed`: a UI o deu ao nó da folha) começa
// a seleção (o clique simples zera a anterior), e o arrasto em curso leva a ponta móvel ao
// ponteiro.
static void disc_sheet_select(App *app, bool landed)
{
    App_Disc *d = &app->disc;
    App_DiscSel *s = &d->sel;
    Str8 text = d->answer.text;
    if (s->pending) {
        s->pending = false;
        if (!landed) {
            s->anchor = s->focus = s->from = s->to = 0;
        } else {
            f32 near = APP_DOC_DOUBLE_DP * app->scale;
            V2 delta = v2_sub(s->pending_at, s->click_at);
            bool again = s->clicks > 0 && app->time_us - s->click_us <= APP_DOC_DOUBLE_US &&
                         delta.x * delta.x + delta.y * delta.y <= near * near;
            s->clicks = again ? s->clicks + 1u : 1u;
            s->click_us = app->time_us;
            s->click_at = s->pending_at;
            if (s->clicks >= 2) {
                u32 at = disc_sel_caret(app, s->pending_at, true);
                if (s->clicks >= 3) {
                    disc_paragraph_at(text, at, &s->from, &s->to);
                } else {
                    ui_text_word_at(text, at, &s->from, &s->to);
                }
                s->anchor = s->from;
                s->focus = s->to;
            } else if ((s->pending_mods & MOD_SHIFT) != 0) {
                s->from = s->to = s->anchor;
                disc_sel_extend(s, disc_sel_caret(app, s->pending_at, false));
            } else {
                u32 at = disc_sel_caret(app, s->pending_at, false);
                s->anchor = s->focus = s->from = s->to = at;
            }
            s->dragging = true;
        }
    }
    if (s->dragging) {
        if (!app->mouse_down) {
            s->dragging = false;
        } else {
            disc_sel_extend(s, disc_sel_caret(app, app->mouse, false));
            // Perto da borda da página (ou fora dela), a página rola, mais depressa quanto mais
            // longe, como nos documentos (app_doc_drag: a seleção parava na borda visível). Com o
            // ponteiro na coluna dos apontamentos (à direita da folha), nada rola.
            UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
            Rect sheet = ui_rect(app->ui, disc_reader_text_id());
            bool beside =
                !rect_is_empty(sheet) && app->mouse.x > sheet.x1 + DISC_MARGIN * app->scale;
            if (app->content_id != 0 && !rect_is_empty(scroll.view) && !beside) {
                f32 edge = APP_DOC_EDGE_DP * app->scale;
                f32 upper = scroll.view.y0 + edge;
                f32 lower = scroll.view.y1 - edge;
                f32 away = app->mouse.y < upper   ? app->mouse.y - upper
                           : app->mouse.y > lower ? app->mouse.y - lower
                                                  : 0.0f;
                if (away != 0.0f) {
                    f32 step = f32_clamp(away * 0.25f, -APP_DOC_AUTOSCROLL_DP * app->scale,
                                         APP_DOC_AUTOSCROLL_DP * app->scale);
                    ui_scroll_to(app->ui, app->content_id, scroll.offset + step, ui_motion(0));
                }
            }
            app_request_frame(app); // enquanto o botão estiver apertado, o próximo quadro vem
        }
    }
}

// Ctrl+C: a seleção da leitura vai para a área de transferência. true se havia o que copiar.
static bool disc_sheet_copy(App *app)
{
    const App_Disc *d = &app->disc;
    if (!d->sheet_shown || !disc_sel_any(d)) {
        return false;
    }
    u32 len = (u32) d->answer.text.len;
    u32 from = MIN(MIN(d->sel.anchor, d->sel.focus), len);
    u32 to = MIN(MAX(d->sel.anchor, d->sel.focus), len);
    app->doc_clip = str8_copy(app->frame_arena, str8(d->answer.text.data + from, to - from));
    return to > from;
}

// Seleciona a resposta inteira na leitura (o Ctrl+A e o "Selecionar tudo" do menu): com
// `preferred`, só se o ponteiro está nela ou ela já tem a seleção (senão o Ctrl+A é dos
// documentos da página). false se a leitura não está na tela.
static bool disc_sheet_select_all(App *app, bool preferred)
{
    App_Disc *d = &app->disc;
    if (!d->sheet_shown || d->answer.text.len == 0) {
        return false;
    }
    if (preferred) {
        Rect rect = ui_rect(app->ui, disc_reader_text_id());
        bool under = !rect_is_empty(rect) && rect_contains(rect, app->mouse);
        if (!under && !disc_sel_any(d)) {
            return false;
        }
    }
    app_doc_clear_selection(app);
    d->sel.anchor = d->sel.from = 0;
    d->sel.focus = d->sel.to = (u32) d->answer.text.len;
    d->sel.dragging = false;
    app_request_frame(app);
    return true;
}

// O cursor sobre a leitura (o I nas letras, a mão num grifo), se nenhum outro nó o quer.
static UI_Cursor disc_sheet_cursor(const App *app, UI_Cursor current)
{
    if (current != UI_CURSOR_DEFAULT || ui_modal_active(app->ui)) {
        return current;
    }
    return app->disc.sheet_cursor;
}

// A resposta enviada na folha, com a formatação e, com `marks` (a correção) e as marcações à mostra
// (o olho), os grifos dos apontamentos e as chamadas: o número de cada um, sobrescrito, logo depois
// do fim do trecho. O mouse num grifo ou numa chamada acende o apontamento; o clique o escolhe e
// leva ao cartão dele. O texto se seleciona e copia (as chamadas não entram). Devolve o apontamento
// aceso neste quadro (-1 = nenhum).
static i32 disc_sheet_reader(App *app, f32 width, bool marks)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    App_Disc *d = &app->disc;
    const Db_DiscursiveAnswer *a = &d->answer;
    f32 text_w = disc_text_width(width);
    f32 sheet_w = disc_sheet_width(width);
    UI_TextStyle text = disc_sheet_text(app);
    u32 rows = disc_reader_rows(d);
    f32 height = disc_reader_height(d);
    u32 mark_count = marks && !d->marks_hidden ? MIN(a->mark_count, APP_DISC_MARKS_MAX) : 0u;
    UI_TextMark *paint = PUSH_ARRAY(arena, UI_TextMark, mark_count + 1u);
    UI_TextRef *refs = PUSH_ARRAY(arena, UI_TextRef, MAX(mark_count, 1u));
    u32 *ref_mark = PUSH_ARRAY(arena, u32, MAX(mark_count, 1u)); // o apontamento de cada chamada
    for (u32 m = 0; m < mark_count; m++) {
        const Db_DiscursiveMark *mark = &a->marks[m];
        Color color = disc_mark_color(theme, mark->kind);
        bool lit = d->mark_hot == (i32) m || d->mark_pick == (i32) m;
        paint[m] = (UI_TextMark) {
            .begin = mark->begin,
            .end = mark->end,
            .fill = app_alpha(color, lit ? 0.30f : (theme->dark ? 0.16f : 0.13f)),
            .line = app_alpha(color, 0.9f),
            .line_width = lit ? 2.5f : 2.0f,
        };
        // As chamadas em ordem do lugar (e, no mesmo lugar, do número).
        UI_TextRef ref = {.at = disc_ref_at(a->text, mark->begin, mark->end),
                          .label = str8_fmt(arena, "%u", mark->number),
                          .color = color};
        u32 k = m;
        while (k > 0 &&
               (refs[k - 1].at > ref.at ||
                (refs[k - 1].at == ref.at && a->marks[ref_mark[k - 1]].number > mark->number))) {
            refs[k] = refs[k - 1];
            ref_mark[k] = ref_mark[k - 1];
            k--;
        }
        refs[k] = ref;
        ref_mark[k] = m;
    }
    UI_Id area = ui_id(ui, S8("folha-leitura"));
    UI_Id text_id = disc_reader_text_id();
    UI_Signal signal = ui_signal(ui, area);
    disc_sheet_select(app, signal.pressed || signal.clicked);
    d->sheet_next = true;
    bool selected = disc_sel_any(d);
    if (selected) {
        paint[mark_count] = (UI_TextMark) {
            .begin = MIN(d->sel.anchor, d->sel.focus),
            .end = MAX(d->sel.anchor, d->sel.focus),
            .fill = theme->selection,
        };
    }
    UI_TextRefStyle ref_style = {
        .font = app->fonts.semibold,
        .size = DISC_REF_SIZE,
        .raise = DISC_REF_RAISE,
        .before = 2.0f,
        .after = 0.0f, // o lado do algarismo já o separa da pontuação
        .comma = theme->text_muted,
    };
    UI_RichText rich = {
        .style = a->style,
        .first_paragraph = a->first_paragraph,
        .breaks = a->lines,
        .break_count = a->line_count,
        .marks = paint,
        .mark_count = mark_count + (selected ? 1u : 0u),
        .refs = refs,
        .ref_count = mark_count,
        .ref_style = &ref_style,
    };
    i64 under =
        signal.hovered ? ui_rich_text_hit(ui, text_id, a->text, &text, &rich, app->mouse) : -1;
    i32 hot = disc_mark_at(a, mark_count, under);
    d->sheet_cursor = d->sel.dragging ? UI_CURSOR_TEXT
                      : under < 0     ? UI_CURSOR_DEFAULT
                      : hot >= 0      ? UI_CURSOR_POINTER
                                      : UI_CURSOR_TEXT;
    if (signal.clicked && hot >= 0 && !disc_sel_any(d)) {
        // O clique simples num grifo o escolhe; o que selecionou texto (arrastou, ou o duplo
        // clique) fica só com a seleção.
        d->mark_pick = hot;
        d->scroll_to_mark = true;
    }
    // O escolhido num cartão ou num link: a página rola até a linha em que o trecho começa.
    if (d->scroll_to_text && d->mark_pick >= 0 && (u32) d->mark_pick < mark_count) {
        Rect sheet = ui_rect(ui, area);
        if (!rect_is_empty(sheet)) {
            u32 line = disc_answer_line_of(a, a->marks[d->mark_pick].begin);
            f32 y = sheet.y0 + (f32) line * DISC_LINE * app->scale;
            if (disc_scroll_into_view(app,
                                      (Rect) {sheet.x0, y, sheet.x1, y + DISC_LINE * app->scale})) {
                d->scroll_to_text = false;
            }
        }
    }
    // Os alvos das chamadas (dp, no canto do texto): o número e 6 dp de cada lado, até o meio entre
    // duas do mesmo lugar e, à esquerda, sem cobrir as letras do trecho.
    Rect *ref_rect = PUSH_ARRAY(arena, Rect, MAX(mark_count, 1u));
    ui_rich_text_ref_rects(ui, a->text, &text, &rich, text_w, ref_rect);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(sheet_w), .height = ui_fixed(height)})
    {
        disc_paper(app, sheet_w, rows, (u32) MAX(d->d.lines_min, 0), 0, 0);
        UI_Style box = app_place(DISC_GUTTER, DISC_PAD_Y, text_w, (f32) a->line_count * DISC_LINE);
        UI_NODE(ui, area, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &box)
        {
            ui_rich_text(ui, text_id, a->text, &text, &rich);
        }
        for (u32 r = 0; r < mark_count; r++) {
            Rect at = ref_rect[r];
            if (rect_is_empty(at)) {
                continue;
            }
            bool same_before = r > 0 && refs[r - 1].at == refs[r].at;
            bool same_after = r + 1 < mark_count && refs[r + 1].at == refs[r].at;
            f32 x0 = same_before ? (ref_rect[r - 1].x1 + at.x0) * 0.5f : at.x0 - ref_style.before;
            f32 x1 = same_after ? (at.x1 + ref_rect[r + 1].x0) * 0.5f : at.x1 + DISC_REF_HIT;
            u32 m = ref_mark[r];
            UI_Id ref_id = ui_id_index(ui, S8("chamada"), m);
            UI_Signal ref = ui_signal(ui, ref_id);
            if (ref.hovered) {
                hot = (i32) m;
            }
            if (ref.clicked) {
                d->mark_pick = (i32) m;
                d->scroll_to_mark = true;
            }
            // A chamada também se alcança pelo teclado e diz o que é (só o mouse a usava).
            UI_Style hit = app_place(DISC_GUTTER + x0, DISC_PAD_Y + at.y0, x1 - x0, DISC_LINE);
            hit.focus_ring = (UI_FocusRing) {.radius = 4.0f};
            UI_NODE(ui, ref_id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &hit)
            {
                const Db_DiscursiveMark *mark = &a->marks[m];
                ui_semantic(ui, &(UI_Semantic) {
                                    .role = UI_ROLE_BUTTON,
                                    .name = app_semantic_fmt(app, "Apontamento %u: %.*s",
                                                             mark->number, (int) mark->title.len,
                                                             (const char *) mark->title.data),
                                    .states = d->mark_pick == (i32) m ? (u16) UI_SEM_SELECTED : 0,
                                });
            }
        }
    }
    return hot;
}
