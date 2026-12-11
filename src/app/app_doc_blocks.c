// app_doc_blocks.c — o renderizador de documento, segunda parte: os blocos do markdown viram a
// árvore de caixas (parágrafos, títulos, listas e tarefas, citações, chamadas e recolhíveis,
// código, fórmulas, tabelas, figuras, gráficos, linha horizontal e rodapés), com os espaços entre
// eles, os alvos interativos e os títulos para o sumário. Medidas em docs/design-visual.md,
// "Notas: leitura".

// Espaços entre blocos (dp).
static constexpr f32 APP_DOC_LIST_INDENT = 30.0f;
static constexpr f32 APP_DOC_ITEM_GAP = 8.0f;   // entre itens de uma lista justa
static constexpr f32 APP_DOC_LOOSE_GAP = 14.0f; // entre itens de uma lista solta
static constexpr f32 APP_DOC_BULLET = 5.5f;
static constexpr f32 APP_DOC_TASK = 18.0f;
static constexpr f32 APP_DOC_QUOTE_INDENT = 24.0f;
static constexpr f32 APP_DOC_CALLOUT_RADIUS = 12.0f;
static constexpr f32 APP_DOC_CALLOUT_PAD = 20.0f;
static constexpr f32 APP_DOC_FOLD_HEAD = 44.0f;
static constexpr f32 APP_DOC_FOLD_PAD = 18.0f;
static constexpr f32 APP_DOC_FOLD_INDENT = 22.0f;
static constexpr f32 APP_DOC_CODE_SIZE = 14.0f;
static constexpr f32 APP_DOC_CODE_LINE = 22.0f;
static constexpr f32 APP_DOC_CODE_BLOCK_PAD = 18.0f;
static constexpr f32 APP_DOC_FIGURE_RADIUS = 10.0f;
static constexpr f32 APP_DOC_NOTE_INDENT = 22.0f;
static constexpr f32 APP_DOC_NOTE_GAP = 8.0f;     // do número mais largo ao texto do rodapé
static constexpr f32 APP_DOC_INTER_CAP = 0.7275f; // altura das maiúsculas da Inter, em ems

// A classe de um bloco, para o espaço antes dele.
typedef enum : u8 {
    APP_DOC_K_NONE,
    APP_DOC_K_PARA,
    APP_DOC_K_H1,
    APP_DOC_K_H2,
    APP_DOC_K_H3,
    APP_DOC_K_H4,
    APP_DOC_K_H5,
    APP_DOC_K_LIST,
    APP_DOC_K_QUOTE,
    APP_DOC_K_RULE,
    APP_DOC_K_NOTES,
    APP_DOC_K_OTHER, // chamadas, código, fórmulas, tabelas, figuras, gráficos
} App_DocKind;

// O espaço (dp) entre um bloco `previous` e o seguinte `next` (a maquete: kit/rich.py).
static f32 app_doc_gap(App_DocKind previous, App_DocKind next)
{
    if (previous == APP_DOC_K_NONE) {
        return 0.0f;
    }
    if (previous == APP_DOC_K_RULE || next == APP_DOC_K_RULE) {
        return 36.0f;
    }
    if (previous >= APP_DOC_K_H1 && previous <= APP_DOC_K_H5) {
        static const f32 after[] = {16.0f, 14.0f, 10.0f, 8.0f, 8.0f};
        bool text = next == APP_DOC_K_PARA || next == APP_DOC_K_LIST;
        return text ? after[previous - APP_DOC_K_H1] : 18.0f;
    }
    switch (next) {
    case APP_DOC_K_H1:
        return 56.0f;
    case APP_DOC_K_H2:
        return 52.0f;
    case APP_DOC_K_H3:
        return 34.0f;
    case APP_DOC_K_H4:
        return 26.0f;
    case APP_DOC_K_H5:
        return 24.0f;
    case APP_DOC_K_PARA:
        return previous == APP_DOC_K_PARA ? 16.0f : (previous == APP_DOC_K_LIST ? 16.0f : 26.0f);
    case APP_DOC_K_LIST:
        return previous == APP_DOC_K_PARA ? 12.0f : 26.0f;
    case APP_DOC_K_NOTES:
        return 40.0f;
    default:
        return 26.0f;
    }
}

// ---- Caixas -------------------------------------------------------------------------------------

static App_DocBox *app_doc_new_box(App_DocBuild *b, App_DocBoxKind kind, f32 x, f32 width)
{
    App_DocBox *box = PUSH_STRUCT(b->arena, App_DocBox);
    box->kind = kind;
    box->x = x;
    box->width = width;
    return box;
}

static void app_doc_append(App_DocBox *parent, App_DocBox *child, f32 space)
{
    child->space = space;
    if (parent->last != nullptr) {
        parent->last->next = child;
    } else {
        parent->first = child;
    }
    parent->last = child;
}

static void app_doc_set_ops(App_DocBox *box, const App_DocOps *ops)
{
    box->ops = ops->items;
    box->op_count = ops->count;
}

// Primeira linha de base de uma caixa (px do topo), pela primeira folha que tem texto.
static f32 app_doc_first_baseline(const App_DocBox *box)
{
    if (box->kind == APP_DOC_LEAF) {
        return box->first_baseline;
    }
    if (box->first == nullptr) {
        return box->first_baseline;
    }
    return box->pad_top + box->first->space + app_doc_first_baseline(box->first);
}

// Uma folha só de texto corrido (parágrafo, título, célula), com as medidas.
static App_DocBox *app_doc_text_leaf(App_DocBuild *b, const App_DocPieces *pieces,
                                     const App_DocStyle *style, f32 x, f32 width)
{
    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    App_DocInline text = app_doc_inline(b, &ops, leaf, pieces, style, 0.0f, 0.0f, width, 0);
    leaf->height = text.height;
    leaf->first_baseline = text.first_baseline;
    app_doc_set_ops(leaf, &ops);
    return leaf;
}

// ---- Estilos ------------------------------------------------------------------------------------

static App_DocStyle app_doc_style(const App_DocBuild *b, App_DocFamily family, u8 weight, f32 size,
                                  f32 line, Color color)
{
    if (family == APP_DOC_READ && (b->doc->flags & APP_DOC_SANS) != 0) {
        family = APP_DOC_UI; // a Inter, um tico menor que a Literata (a mesma medida aparente)
        f32 scale = (b->doc->flags & APP_DOC_SMALL) != 0 ? 0.765f : 0.9f; // 14,5 ou 17 dp
        size *= scale;
        line *= scale;
    }
    return (App_DocStyle) {
        .family = family,
        .weight = weight,
        .size = size,
        .line = line,
        .base = APP_DOC_BASELINE,
        .color = color,
        .strong = b->theme->text,
    };
}

// O texto corrido: justificado (App_DocStyle.justify).
static App_DocStyle app_doc_body_style(const App_DocBuild *b)
{
    App_DocStyle style =
        app_doc_style(b, APP_DOC_READ, 0, APP_DOC_BODY, APP_DOC_BODY_LINE, b->theme->read);
    style.justify = true;
    return style;
}

static App_DocStyle app_doc_inner_style(const App_DocBuild *b)
{
    App_DocStyle style =
        app_doc_style(b, APP_DOC_READ, 0, APP_DOC_INNER, APP_DOC_INNER_LINE, b->theme->read);
    style.justify = true;
    return style;
}

// Estilo de um título de nível `level` (1..6) e a fração da linha acima da base.
static App_DocStyle app_doc_heading_style(const App_DocBuild *b, u32 level)
{
    const App_Theme *theme = b->theme;
    App_DocStyle style = {0};
    switch (level) {
    case 1:
        style = app_doc_style(b, APP_DOC_TITLE, 2, 40.0f, 48.0f, theme->text);
        style.base = 0.78f;
        break;
    case 2:
        style = app_doc_style(b, APP_DOC_TITLE, 2, 26.0f, 34.0f, theme->text);
        style.base = 0.765f;
        break;
    case 3:
        style = app_doc_style(b, APP_DOC_READ, 2, 20.5f, 28.0f, theme->text);
        style.base = 0.75f;
        break;
    case 4:
        style = app_doc_style(b, APP_DOC_UI, 2, 15.5f, 21.0f, theme->text);
        style.base = 0.76f;
        break;
    case 5:
        style = app_doc_style(b, APP_DOC_UI, 2, 14.0f, 20.0f, theme->text);
        style.base = 0.75f;
        break;
    default:
        style = app_doc_style(b, APP_DOC_UI, 1, 13.5f, 20.0f, theme->text_muted);
        style.base = 0.75f;
        break;
    }
    style.strong = style.color;
    return style;
}

// ---- Títulos e âncoras --------------------------------------------------------------------------

// A âncora `anchor` já é de um título anterior.
static bool app_doc_anchor_taken(const App_DocLayout *layout, Str8 anchor)
{
    for (u32 i = 0; i < layout->heading_count; i++) {
        if (str8_equal(layout->headings[i].anchor, anchor)) {
            return true;
        }
    }
    return false;
}

// A âncora de um título, como o GitHub a faz: minúsculas, espaços e hífens viram '-', letras e
// algarismos (com acento) ficam, a pontuação sai; repetida, ganha o primeiro "-1", "-2"... livre
// (contar os prefixos dava "x", "x-2", "x-2" para "X", "X-2", "X").
static Str8 app_doc_anchor(App_DocBuild *b, Str8 text)
{
    u8 *out = PUSH_ARRAY_NO_ZERO(b->arena, u8, text.len + 12u);
    u64 len = 0;
    for (u64 at = 0; at < text.len;) {
        UTF8Decode decoded = utf8_decode(text.data + at, text.len - at);
        at += decoded.size;
        u32 c = decoded.codepoint;
        if ((c >= 'A' && c <= 'Z') || (c >= 0xC0u && c <= 0xDEu && c != 0xD7u)) {
            c += 0x20u;
        }
        if (c == ' ' || c == '-') {
            out[len++] = '-';
        } else if (app_doc_is_alnum(c) || c == '_') {
            len += utf8_encode(c, out + len);
        }
    }
    Str8 base = str8(out, len);
    Str8 anchor = base;
    for (u32 k = 1; app_doc_anchor_taken(b->layout, anchor); k++) {
        anchor = str8_fmt(b->arena, "%.*s-%u", (int) base.len, (const char *) base.data, k);
    }
    return anchor;
}

static void app_doc_heading(App_DocBuild *b, const Md_Node *node, App_DocBox *leaf)
{
    App_DocLayout *layout = b->layout;
    Str8 text = app_doc_plain(b->arena, node);
    App_DocHeading *heading =
        APP_DOC_PUSH(b->arena, layout->headings, layout->heading_count, layout->heading_capacity);
    u32 box_count = layout->heading_count - 1;
    App_DocBox **slot =
        APP_DOC_PUSH(b->arena, layout->heading_boxes, box_count, layout->heading_box_capacity);
    *slot = leaf;
    layout->heading_count--; // a âncora confere as anteriores
    *heading = (App_DocHeading) {
        .level = node->heading.level,
        .text = text,
        .anchor = app_doc_anchor(b, text),
    };
    layout->heading_count++;
}

// ---- Blocos -------------------------------------------------------------------------------------

typedef struct App_DocFlow {
    const App_DocStyle *style; // o texto corrido do contêiner
    u32 depth;                 // listas sem número em volta (marcador cheio ou vazado)
    bool tight;                // dentro de um item de lista justa: 8 dp entre os blocos
    bool inner;                // dentro de chamada ou citação: 10 dp entre parágrafos
} App_DocFlow;

static void app_doc_blocks(App_DocBuild *b, App_DocBox *parent, const Md_Node *first, f32 x,
                           f32 width, const App_DocFlow *flow);
static App_DocBox *app_doc_chart(App_DocBuild *b, const Md_Node *node, f32 x, f32 width);
static App_DocBox *app_doc_drawing(App_DocBuild *b, const Md_Node *node, f32 x, f32 width);
static bool app_doc_is_card(const Md_Node *node);
static App_DocBox *app_doc_deck(App_DocBuild *b, const Md_Node *first, const Md_Node **last, f32 x,
                                f32 width);
static App_DocBox *app_doc_quiz(App_DocBuild *b, const Md_Node *callout, f32 x, f32 width);

// Um parágrafo que é só uma imagem (espaços em volta não contam) vira figura.
static const Md_Node *app_doc_lone(const Md_Node *paragraph, Md_Node_Type type)
{
    const Md_Node *found = nullptr;
    for (const Md_Node *node = paragraph->first; node != nullptr; node = node->next) {
        if (node->type == MD_TEXT && str8_trim(node->text).len == 0) {
            continue;
        }
        if (node->type == MD_SOFT_BREAK || found != nullptr || node->type != type) {
            return nullptr;
        }
        found = node;
    }
    return found;
}

// A legenda de uma figura (a imagem ou o desenho de `box_width` px a partir de `left`, embaixo
// em `y`): "Figura N." e o texto, centrada; devolve o y depois dela.
static f32 app_doc_caption(App_DocBuild *b, App_DocOps *ops, App_DocBox *leaf, Str8 caption,
                           f32 left, f32 box_width, f32 width, f32 y)
{
    const App_Theme *theme = b->theme;
    b->figures++;
    App_DocStyle style = app_doc_style(b, APP_DOC_UI, 0, 13.5f, 20.0f, theme->text_muted);
    style.strong = theme->text_muted;
    style.align = MD_ALIGN_CENTER;
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocPieces pieces = {0};
    app_doc_piece(scratch.arena, &pieces, APP_DOC_PIECE_TEXT,
                  str8_fmt(scratch.arena, "Figura %u. ", b->figures), APP_DOC_STRONG, 0);
    app_doc_piece(scratch.arena, &pieces, APP_DOC_PIECE_TEXT, caption, 0, 0);
    f32 caption_width = MAX(box_width, MIN(width, app_doc_px(b, 320.0f)));
    f32 caption_left = app_doc_round(
        MIN(MAX(left + (box_width - caption_width) * 0.5f, 0.0f), width - caption_width));
    y += app_doc_px(b, 12.0f);
    App_DocInline text =
        app_doc_inline(b, ops, leaf, &pieces, &style, caption_left, y, caption_width, 0);
    y += text.height + app_doc_px(b, 2.0f);
    scratch_end(scratch);
    return y;
}

// Figura: a imagem na largura pedida (encolhe se não cabe), alinhada, com cantos de 10 dp e borda,
// e a legenda ("Figura N." + o título ou o texto alternativo) centrada embaixo.
static App_DocBox *app_doc_figure(App_DocBuild *b, const Md_Node *image_node, f32 x, f32 width)
{
    const App_Theme *theme = b->theme;
    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    u32 index = 0;
    const Db_NoteImage *image = app_doc_image_find(b->doc, image_node->link.url, &index);
    Str8 caption = image_node->link.title.len > 0 ? image_node->link.title
                                                  : app_doc_plain(b->arena, image_node);
    f32 y = 0.0f;
    f32 box_width = 0.0f;
    f32 left = 0.0f;
    bool failed = image != nullptr && index < 64u && ((b->doc->failed_images >> index) & 1u) != 0;
    if (image != nullptr && !failed) {
        V2 size = app_doc_image_size(b, image, &image_node->link.attrs, width);
        Md_Align align = image_node->link.attrs.align;
        left = align == MD_ALIGN_LEFT
                   ? 0.0f
                   : (align == MD_ALIGN_RIGHT ? width - size.x
                                              : app_doc_round((width - size.x) * 0.5f));
        Rect rect = {left, 0.0f, left + size.x, size.y};
        App_DocOp *op = app_doc_op(b->arena, &ops, APP_DOC_OP_IMAGE);
        op->rect = rect;
        op->image.index = index;
        op->image.radius = app_doc_px(b, APP_DOC_FIGURE_RADIUS);
        App_DocOp *border = app_doc_box(b, &ops, rect, 0, APP_DOC_FIGURE_RADIUS);
        border->box.border = theme->border;
        border->box.border_width = app_doc_crisp(b, 1.0f);
        y = size.y;
        box_width = size.x;
    } else {
        // A imagem não veio com a nota (ou é remota), ou não decodificou: um quadro com o que
        // houve, sem quebrar a leitura; a legenda continua embaixo.
        Str8 message = failed ? S8("Não foi possível exibir esta figura.")
                              : str8_fmt(b->arena, "Imagem não encontrada: %.*s",
                                         (int) image_node->link.url.len,
                                         (const char *) image_node->link.url.data);
        f32 text = app_doc_label(b, nullptr, message, b->app->fonts.regular, 13.0f, 0, 0.0f, 0.0f,
                                 MD_ALIGN_LEFT, 0);
        f32 w = MIN(width, MAX(app_doc_px(b, 360.0f), text + app_doc_px(b, 40.0f)));
        f32 h = app_doc_px(b, 96.0f);
        left = app_doc_round((width - w) * 0.5f);
        App_DocOp *frame =
            app_doc_box(b, &ops, (Rect) {left, 0.0f, left + w, h}, 0, APP_DOC_FIGURE_RADIUS);
        frame->box.border = theme->border;
        frame->box.border_width = app_doc_crisp(b, 1.0f);
        app_doc_icon(b, &ops, b->app->icons[APP_ICON_IMAGE], 22.0f, theme->text_muted,
                     left + w * 0.5f, app_doc_px(b, 36.0f));
        app_doc_label(b, &ops, message, b->app->fonts.regular, 13.0f, theme->text_muted,
                      left + w * 0.5f, app_doc_px(b, 72.0f), MD_ALIGN_CENTER, 0);
        y = h;
        box_width = w;
    }
    if (caption.len > 0) {
        y = app_doc_caption(b, &ops, leaf, caption, left, box_width, width, y);
    }
    leaf->height = app_doc_round(y);
    app_doc_set_ops(leaf, &ops);
    return leaf;
}

// Uma folha que rola na horizontal: o alvo de foco (← e →) e o registro.
static void app_doc_scroller(App_DocBuild *b, App_DocBox *leaf, Rect view, f32 content)
{
    App_DocLayout *layout = b->layout;
    App_DocScroller *scroller = APP_DOC_PUSH(b->arena, layout->scrollers, layout->scroller_count,
                                             layout->scroller_capacity);
    scroller->leaf = leaf;
    scroller->view = view;
    scroller->content = content;
    leaf->scroller = layout->scroller_count;
    App_DocTarget *target =
        app_doc_target(b, APP_DOC_TARGET_SCROLL, layout->scroller_count - 1, leaf, view);
    target->radius = app_doc_px(b, 10.0f);
    target->inside = true;
    scroller->target = layout->target_count - 1;
}

// Bloco de código: JetBrains Mono 14/22 num fundo de raio 10, a linguagem no canto; não quebra
// linhas: o que passa da largura rola na horizontal.
// shortcut: sem realce de sintaxe (todo o código em `text`); fazer um realce simples (cadeias,
// números, comentários) se as notas passarem a ter código com frequência.
static App_DocBox *app_doc_code(App_DocBuild *b, Str8 code, Str8 info, f32 x, f32 width, bool error)
{
    const App_Theme *theme = b->theme;
    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    f32 pad = app_doc_px(b, APP_DOC_CODE_BLOCK_PAD);
    f32 line = app_doc_px(b, APP_DOC_CODE_LINE);
    // Linhas (o último \n não abre uma linha vazia); tabulação vira quatro espaços.
    u32 lines = 0;
    for (u64 at = 0; at < code.len;) {
        u64 end = at;
        while (end < code.len && code.data[end] != '\n') {
            end++;
        }
        lines++;
        at = end + 1;
    }
    lines = MAX(lines, 1u);
    f32 height =
        app_doc_round(pad + app_doc_px(b, 8.0f) + (f32) lines * line + pad - app_doc_px(b, 4.0f));
    Color background = error ? color_with_alpha(theme->danger, 0.08f) : theme->code_block;
    app_doc_box(b, &ops, (Rect) {0.0f, 0.0f, width, height}, background, 10.0f);
    Str8 language = str8_trim(info);
    for (u64 i = 0; i < language.len; i++) {
        if (language.data[i] == ' ') {
            language = str8_prefix(language, i);
            break;
        }
    }
    if (language.len > 0) {
        app_doc_label(b, &ops, language, b->app->fonts.medium, 12.0f, theme->text_muted,
                      width - app_doc_px(b, 14.0f), app_doc_px(b, 22.0f), MD_ALIGN_RIGHT, 0);
    }
    f32 content = 0.0f;
    f32 baseline = pad + app_doc_px(b, APP_DOC_CODE_SIZE);
    b->sel_leaf = leaf; // as linhas de código são selecionáveis
    TempArena scratch = scratch_begin(&b->arena, 1);
    for (u64 at = 0; at < code.len;) {
        u64 end = at;
        while (end < code.len && code.data[end] != '\n') {
            end++;
        }
        Str8 text = str8_substr(code, at, end);
        Str8List parts = {0};
        u64 from = 0;
        for (u64 i = 0; i < text.len; i++) {
            if (text.data[i] == '\t') {
                str8_list_push(scratch.arena, &parts, str8_substr(text, from, i));
                str8_list_push(scratch.arena, &parts, S8("    "));
                from = i + 1;
            }
        }
        str8_list_push(scratch.arena, &parts, str8_skip(text, from));
        text = str8_list_join(scratch.arena, &parts, (Str8) {0});
        f32 w = app_doc_label(b, &ops, text, b->app->fonts.mono, APP_DOC_CODE_SIZE,
                              error ? theme->danger : theme->text, pad, app_doc_round(baseline),
                              MD_ALIGN_LEFT, APP_DOC_OP_SCROLLS);
        content = MAX(content, w);
        baseline += line;
        at = end + 1;
    }
    scratch_end(scratch);
    b->sel_leaf = nullptr;
    leaf->height = height;
    leaf->first_baseline = pad + app_doc_px(b, APP_DOC_CODE_SIZE);
    app_doc_set_ops(leaf, &ops);
    if (content + 2.0f * pad > width) {
        app_doc_scroller(b, leaf, (Rect) {0.0f, 0.0f, width, height}, content + 2.0f * pad);
    }
    return leaf;
}

// Fórmula em destaque: centrada, 21 dp; mais larga que a coluna, rola na horizontal. Inválida: o
// LaTeX cru e o motivo, como código.
static App_DocBox *app_doc_math_block(App_DocBuild *b, Str8 latex, f32 x, f32 width)
{
    TempArena scratch = scratch_begin(&b->arena, 1);
    Math_Layout math = math_layout(scratch.arena, b->app->fonts.math, latex, true);
    if (math.error.len > 0) {
        Str8 raw = str8_trim(latex);
        Str8 text =
            str8_fmt(scratch.arena, "%.*s\n%% fórmula inválida: %.*s", (int) raw.len,
                     (const char *) raw.data, (int) math.error.len, (const char *) math.error.data);
        App_DocBox *leaf = app_doc_code(b, str8_copy(b->arena, text), (Str8) {0}, x, width, true);
        scratch_end(scratch);
        return leaf;
    }
    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    f32 size = app_doc_px(b, APP_DOC_MATH_DISPLAY);
    App_DocAtom atom = {
        .width = math.width * size,
        .ascent = math.height * size,
        .descent = math.depth * size,
        .math = math,
        .math_size = size,
    };
    f32 pad = app_doc_px(b, 10.0f);
    f32 baseline = app_doc_round(pad + atom.ascent);
    bool wide = atom.width > width;
    f32 left = wide ? 0.0f : (width - atom.width) * 0.5f;
    app_doc_math_ops(b, &ops, &atom, left, baseline, b->theme->read, wide ? APP_DOC_OP_SCROLLS : 0);
    App_DocSelLine *sel =
        app_doc_sel_line(b, leaf, 0.0f, app_doc_round(baseline + atom.descent + pad), wide, true);
    Str8 source = str8_trim(latex);
    app_doc_sel_atom(b, sel, left, left + atom.width, source.data, (u32) source.len);
    leaf->height = app_doc_round(baseline + atom.descent + pad);
    leaf->first_baseline = baseline;
    app_doc_set_ops(leaf, &ops);
    if (wide) {
        app_doc_scroller(b, leaf, (Rect) {0.0f, 0.0f, width, leaf->height}, atom.width);
    }
    scratch_end(scratch);
    return leaf;
}

// Tabela: Inter 15/22, cabeçalho SemiBold 13 muted com régua forte embaixo, divisórias entre as
// linhas, sem linhas verticais nem caixa. Larguras pelo conteúdo (o algoritmo automático do CSS:
// a natural se cabe, esticada até a coluna; senão a mínima mais a sobra na proporção do que cada
// uma queria a mais); nem a mínima cabe, rola na horizontal. `cells`: rows × columns peças, a
// primeira linha é o cabeçalho.
static App_DocBox *app_doc_grid(App_DocBuild *b, App_DocPieces *cells, u32 rows, u32 columns,
                                const Md_Align *align, f32 x, f32 width)
{
    const App_Theme *theme = b->theme;
    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocStyle head = app_doc_style(b, APP_DOC_UI, 2, 13.0f, 18.0f, theme->text_muted);
    head.strong = theme->text_muted;
    App_DocStyle first = app_doc_style(b, APP_DOC_UI, 1, 15.0f, 22.0f, theme->text);
    App_DocStyle body = app_doc_style(b, APP_DOC_UI, 0, 15.0f, 22.0f, theme->read);
    f32 pad = app_doc_px(b, 14.0f);
    f32 *natural = PUSH_ARRAY(scratch.arena, f32, columns);
    f32 *minimum = PUSH_ARRAY(scratch.arena, f32, columns);
    for (u32 r = 0; r < rows; r++) {
        for (u32 c = 0; c < columns; c++) {
            const App_DocStyle *style = r == 0 ? &head : (c == 0 ? &first : &body);
            App_DocInline size = app_doc_inline(b, nullptr, leaf, &cells[(u64) r * columns + c],
                                                style, 0.0f, 0.0f, INFINITY, 0);
            f32 extra = c == 0 ? pad : 2.0f * pad;
            natural[c] = MAX(natural[c], size.width + extra);
            // Uma palavra enorme (um link) não alarga a coluna sem limite: ela quebra.
            minimum[c] = MAX(minimum[c], MIN(size.min_width, app_doc_px(b, 220.0f)) + extra);
        }
    }
    f32 total_natural = 0.0f;
    f32 total_minimum = 0.0f;
    for (u32 c = 0; c < columns; c++) {
        minimum[c] = MAX(minimum[c], app_doc_px(b, 32.0f));
        natural[c] = MAX(natural[c], minimum[c]);
        total_natural += natural[c];
        total_minimum += minimum[c];
    }
    f32 *widths = PUSH_ARRAY(scratch.arena, f32, columns);
    f32 table_width = 0.0f;
    for (u32 c = 0; c < columns; c++) {
        if (total_natural <= width) {
            widths[c] = natural[c] + (width - total_natural) * natural[c] / total_natural;
        } else if (total_minimum <= width && total_natural > total_minimum) {
            widths[c] = minimum[c] + (width - total_minimum) * (natural[c] - minimum[c]) /
                                         (total_natural - total_minimum);
        } else {
            widths[c] = minimum[c];
        }
        // Em px inteiros, sem ficar abaixo da mínima (uma palavra não pode quebrar por 1 px).
        widths[c] = MAX(floorf(widths[c]), ceilf(minimum[c]));
        table_width += widths[c];
    }
    bool wide = table_width > width + 0.5f;
    u32 scrolls = wide ? APP_DOC_OP_SCROLLS : 0;
    f32 line_width = wide ? table_width : width;
    f32 y = 0.0f;
    for (u32 r = 0; r < rows; r++) {
        App_DocStyle styles[2] = {r == 0 ? head : first, r == 0 ? head : body};
        // A altura da linha: a maior célula, medida na largura da coluna.
        f32 tallest = 0.0f;
        f32 *heights = PUSH_ARRAY(scratch.arena, f32, columns);
        for (u32 c = 0; c < columns; c++) {
            App_DocStyle *style = &styles[c == 0 ? 0 : 1];
            style->align = align[c] == MD_ALIGN_NONE ? MD_ALIGN_LEFT : align[c];
            f32 inner = widths[c] - (c == 0 ? pad : 2.0f * pad);
            heights[c] = app_doc_inline(b, nullptr, leaf, &cells[(u64) r * columns + c], style,
                                        0.0f, 0.0f, inner, 0)
                             .height;
            tallest = MAX(tallest, heights[c]);
        }
        f32 row_height = r == 0 ? MAX(app_doc_px(b, 38.0f), tallest + app_doc_px(b, 20.0f))
                                : tallest + app_doc_px(b, 22.0f);
        row_height = app_doc_round(row_height);
        f32 cx = 0.0f;
        b->sel_in_row = true; // as células da linha, com tabulação entre elas na cópia
        b->sel_row_top = y;
        for (u32 c = 0; c < columns; c++) {
            App_DocStyle *style = &styles[c == 0 ? 0 : 1];
            style->align = align[c] == MD_ALIGN_NONE ? MD_ALIGN_LEFT : align[c];
            f32 inner = widths[c] - (c == 0 ? pad : 2.0f * pad);
            f32 top = r == 0 ? (row_height - heights[c]) * 0.5f : app_doc_px(b, 11.0f);
            (void) app_doc_inline(b, &ops, leaf, &cells[(u64) r * columns + c], style,
                                  cx + (c == 0 ? 0.0f : pad), app_doc_round(y + top), inner,
                                  scrolls);
            cx += widths[c];
        }
        y += row_height;
        if (r == 0 || r + 1 < rows) {
            f32 rule = app_doc_crisp(b, 1.0f);
            App_DocOp *op = app_doc_box(b, &ops, (Rect) {0.0f, y - rule, line_width, y},
                                        r == 0 ? theme->border_strong : theme->divider, 0.0f);
            op->flags = scrolls;
        }
    }
    b->sel_in_row = false;
    scratch_end(scratch);
    leaf->height = y;
    leaf->first_baseline = app_doc_px(b, 24.0f);
    app_doc_set_ops(leaf, &ops);
    if (wide) {
        app_doc_scroller(b, leaf, (Rect) {0.0f, 0.0f, width, y}, table_width);
    }
    return leaf;
}

static App_DocBox *app_doc_table(App_DocBuild *b, const Md_Node *table, f32 x, f32 width)
{
    u32 columns = table->table.columns;
    u32 rows = 0;
    for (const Md_Node *row = table->first; row != nullptr; row = row->next) {
        rows++;
    }
    App_DocPieces *cells = PUSH_ARRAY(b->arena, App_DocPieces, (u64) rows * columns);
    u32 r = 0;
    for (const Md_Node *row = table->first; row != nullptr; row = row->next, r++) {
        u32 c = 0;
        for (const Md_Node *cell = row->first; cell != nullptr && c < columns;
             cell = cell->next, c++) {
            app_doc_flatten(b, b->arena, &cells[(u64) r * columns + c], cell, 0, 0);
        }
    }
    return app_doc_grid(b, cells, rows, columns, table->table.align, x, width);
}

// Lista: cada item é um contêiner com o marcador (cheio no primeiro nível, vazado nos de dentro;
// o número em muted, alinhado à direita da coluna de 30; a caixa de tarefa, só de leitura) e os
// blocos dele recuados 30 dp.
static App_DocBox *app_doc_list(App_DocBuild *b, const Md_Node *list, f32 x, f32 width,
                                const App_DocFlow *flow)
{
    const App_Theme *theme = b->theme;
    App_DocBox *box = app_doc_new_box(b, APP_DOC_STACK, x, width);
    f32 indent = app_doc_px(b, APP_DOC_LIST_INDENT);
    f32 size = app_doc_px(b, flow->style->size);
    u32 number = list->list.start;
    bool first = true;
    for (const Md_Node *item = list->first; item != nullptr; item = item->next, number++) {
        App_DocBox *entry = app_doc_new_box(b, APP_DOC_STACK, 0.0f, width);
        bool done = item->item.task == MD_TASK_DONE;
        App_DocStyle muted = *flow->style;
        if (done) {
            muted.color = theme->text_muted;
            muted.strong = theme->text_muted;
        }
        App_DocFlow inner = {
            .style = done ? &muted : flow->style,
            .depth = flow->depth + (list->list.ordered ? 0u : 1u),
            .tight = list->list.tight,
            .inner = flow->inner,
        };
        app_doc_blocks(b, entry, item->first, indent, width - indent, &inner);
        f32 baseline =
            entry->first != nullptr ? app_doc_first_baseline(entry) : app_doc_round(size);
        App_DocOps ops = {0};
        if (item->item.task != MD_TASK_NONE) {
            f32 side = app_doc_px(b, APP_DOC_TASK);
            f32 cy = baseline - size * 0.33f;
            Rect rect = {app_doc_round(app_doc_px(b, 1.0f)), app_doc_round(cy - side * 0.5f), 0, 0};
            rect.x1 = rect.x0 + app_doc_round(side);
            rect.y1 = rect.y0 + app_doc_round(side);
            App_DocOp *op = app_doc_box(b, &ops, rect, done ? theme->accent : 0, 5.0f);
            if (!done) {
                op->box.border = theme->check_border;
                op->box.border_width = app_doc_px(b, 1.5f);
            } else {
                app_doc_icon(b, &ops, b->app->icons[APP_ICON_CHECK], 11.0f, theme->on_accent,
                             (rect.x0 + rect.x1) * 0.5f, (rect.y0 + rect.y1) * 0.5f);
            }
        } else if (list->list.ordered) {
            Str8 label = str8_fmt(b->arena, "%u.", number);
            const Font_Face *face = app_doc_face(&b->app->fonts, flow->style->family, 0, false);
            app_doc_label(b, &ops, label, face, flow->style->size, theme->text_muted,
                          indent - app_doc_px(b, 10.0f), baseline, MD_ALIGN_RIGHT, 0);
        } else {
            f32 d = app_doc_px(b, APP_DOC_BULLET);
            f32 cx = app_doc_px(b, 9.0f);
            f32 cy = baseline - size * 0.30f;
            Rect rect = {cx - d * 0.5f, cy - d * 0.5f, cx + d * 0.5f, cy + d * 0.5f};
            App_DocOp *op =
                app_doc_box(b, &ops, rect, flow->depth == 0 ? theme->text_muted : 0, 0.0f);
            op->box.radius = (R_Corners) {d * 0.5f, d * 0.5f, d * 0.5f, d * 0.5f};
            if (flow->depth > 0) {
                op->box.border = theme->text_muted;
                op->box.border_width = app_doc_px(b, 1.3f);
            }
        }
        app_doc_set_ops(entry, &ops);
        f32 gap = list->list.tight ? APP_DOC_ITEM_GAP : APP_DOC_LOOSE_GAP;
        app_doc_append(box, entry, first ? 0.0f : app_doc_px(b, gap));
        first = false;
    }
    return box;
}

// O nome, o ícone e o tom de uma chamada (brain/API/conteudo/markdown.md, "Chamadas"): só dois tons
// além do neutro (Dica e Importante em info; Atenção e Cuidado em warn).
typedef enum : u8 {
    APP_DOC_TONE_NEUTRAL,
    APP_DOC_TONE_INFO,
    APP_DOC_TONE_WARN,
} App_DocTone;

static const struct {
    App_IconId icon;
    App_DocTone tone;
    Str8 title;
} APP_DOC_CALLOUTS[MD_CALLOUT_KIND_COUNT] = {
    [MD_CALLOUT_NOTA] = {APP_ICON_CIRCLE_INFO, APP_DOC_TONE_NEUTRAL, APP_STR8_INIT("Nota")},
    [MD_CALLOUT_DICA] = {APP_ICON_LIGHTBULB, APP_DOC_TONE_INFO, APP_STR8_INIT("Dica")},
    [MD_CALLOUT_IMPORTANTE] = {APP_ICON_CIRCLE_EXCLAMATION, APP_DOC_TONE_INFO,
                               APP_STR8_INIT("Importante")},
    [MD_CALLOUT_ATENCAO] = {APP_ICON_TRIANGLE_EXCLAMATION, APP_DOC_TONE_WARN,
                            APP_STR8_INIT("Atenção")},
    [MD_CALLOUT_CUIDADO] = {APP_ICON_HAND, APP_DOC_TONE_WARN, APP_STR8_INIT("Cuidado")},
    [MD_CALLOUT_EXEMPLO] = {APP_ICON_PEN_TO_SQUARE, APP_DOC_TONE_NEUTRAL, APP_STR8_INIT("Exemplo")},
    [MD_CALLOUT_PERGUNTA] = {APP_ICON_CIRCLE_QUESTION, APP_DOC_TONE_NEUTRAL,
                             APP_STR8_INIT("Pergunta")},
    [MD_CALLOUT_RESPOSTA] = {APP_ICON_CIRCLE_CHECK_REGULAR, APP_DOC_TONE_NEUTRAL,
                             APP_STR8_INIT("Resposta")},
    [MD_CALLOUT_DETALHES] = {APP_ICON_CHEVRON_RIGHT, APP_DOC_TONE_NEUTRAL,
                             APP_STR8_INIT("Detalhes")},
    [MD_CALLOUT_CARTAO] = {APP_ICON_LAYER_GROUP, APP_DOC_TONE_NEUTRAL, APP_STR8_INIT("Cartão")},
    [MD_CALLOUT_TESTE] = {APP_ICON_LIST_CHECK, APP_DOC_TONE_NEUTRAL, APP_STR8_INIT("Teste")},
};

// Fundo, cor do ícone e cor do título de uma chamada.
static void app_doc_tone(const App_Theme *theme, App_DocTone tone, Color *background, Color *icon,
                         Color *title)
{
    switch (tone) {
    case APP_DOC_TONE_INFO:
        *background = theme->callout_info;
        *icon = theme->info;
        *title = theme->info;
        return;
    case APP_DOC_TONE_WARN:
        *background = theme->callout_warn;
        *icon = theme->warn;
        *title = theme->warn;
        return;
    case APP_DOC_TONE_NEUTRAL:
        *background = theme->callout_neutral;
        *icon = theme->text_muted;
        *title = theme->text;
        return;
    }
    UNREACHABLE();
}

// O título de uma chamada (o escrito ou o nome do tipo), em Inter SemiBold 14,5.
static App_DocPieces app_doc_callout_title(App_DocBuild *b, Arena *arena, const Md_Node *callout)
{
    App_DocPieces pieces = {0};
    const Md_Node *title = callout->first != nullptr && callout->first->type == MD_CALLOUT_TITLE
                               ? callout->first
                               : nullptr;
    if (title != nullptr && title->first != nullptr) {
        app_doc_flatten(b, arena, &pieces, title, 0, 0);
    } else {
        app_doc_piece(arena, &pieces, APP_DOC_PIECE_TEXT,
                      APP_DOC_CALLOUTS[callout->callout.kind].title, 0, 0);
    }
    return pieces;
}

static const Md_Node *app_doc_callout_body(const Md_Node *callout)
{
    const Md_Node *first = callout->first;
    return first != nullptr && first->type == MD_CALLOUT_TITLE ? first->next : first;
}

// Contêiner com o fundo de uma chamada (decoração que acompanha a altura do quadro).
static App_DocBox *app_doc_panel(App_DocBuild *b, f32 x, f32 width, Color background)
{
    App_DocBox *box = app_doc_new_box(b, APP_DOC_STACK, x, width);
    App_DocOps ops = {0};
    App_DocOp *op =
        app_doc_box(b, &ops, (Rect) {0.0f, 0.0f, width, 0.0f}, background, APP_DOC_CALLOUT_RADIUS);
    op->flags = APP_DOC_OP_STRETCH;
    app_doc_set_ops(box, &ops);
    return box;
}

static App_DocStyle app_doc_title_style(const App_DocBuild *b, Color color)
{
    App_DocStyle style = app_doc_style(b, APP_DOC_UI, 2, 14.5f, 22.0f, color);
    style.base = (11.0f + 14.5f * APP_DOC_INTER_CAP * 0.5f) / 22.0f; // maiúsculas no meio
    style.strong = color;
    return style;
}

// Chamada: fundo da cor a 7,5% (raio 12), folga 20 nos lados, 16 em cima e 18 embaixo, o ícone 14
// e o título na linha de 22, e o corpo em Literata 18/29 8 dp abaixo.
static App_DocBox *app_doc_callout(App_DocBuild *b, const Md_Node *callout, f32 x, f32 width,
                                   const App_DocFlow *flow)
{
    const App_Theme *theme = b->theme;
    Color background = 0;
    Color icon_color = 0;
    Color title_color = 0;
    app_doc_tone(theme, APP_DOC_CALLOUTS[callout->callout.kind].tone, &background, &icon_color,
                 &title_color);
    App_DocBox *box = app_doc_panel(b, x, width, background);
    f32 pad = app_doc_px(b, APP_DOC_CALLOUT_PAD);
    box->pad_top = app_doc_px(b, 16.0f);
    box->pad_bottom = app_doc_px(b, 18.0f);
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocPieces title = app_doc_callout_title(b, scratch.arena, callout);
    App_DocStyle title_style = app_doc_title_style(b, title_color);
    f32 inner = width - 2.0f * pad;
    App_DocBox *head = app_doc_new_box(b, APP_DOC_LEAF, pad, inner);
    App_DocOps ops = {0};
    f32 icon_x = app_doc_px(b, 24.0f);
    App_DocInline text =
        app_doc_inline(b, &ops, head, &title, &title_style, icon_x, 0.0f, inner - icon_x, 0);
    app_doc_icon(b, &ops, b->app->icons[APP_DOC_CALLOUTS[callout->callout.kind].icon], 14.0f,
                 icon_color, app_doc_px(b, 7.0f), app_doc_px(b, 11.0f));
    head->height = MAX(text.height, app_doc_px(b, 22.0f));
    head->first_baseline = text.first_baseline;
    app_doc_set_ops(head, &ops);
    app_doc_append(box, head, 0.0f);
    scratch_end(scratch);
    App_DocStyle body_style = app_doc_inner_style(b);
    App_DocFlow body = {.style = &body_style, .depth = 0, .inner = true};
    (void) flow;
    App_DocBox *rest = app_doc_new_box(b, APP_DOC_STACK, pad, inner);
    app_doc_blocks(b, rest, app_doc_callout_body(callout), 0.0f, inner, &body);
    if (rest->first != nullptr) {
        app_doc_append(box, rest, app_doc_px(b, 8.0f));
    }
    return box;
}

// Recolhível genérico (> [!tipo]- Título, <details>): cabeçalho de 44 com o chevron (→ fechado,
// ↓ aberto) e o título, clicável na largura toda; o corpo recuado 22 dp, que abre e fecha
// animado.
static App_DocBox *app_doc_collapsible(App_DocBuild *b, const Md_Node *callout, f32 x, f32 width)
{
    const App_Theme *theme = b->theme;
    Color background = 0;
    Color icon_color = 0;
    Color title_color = 0;
    app_doc_tone(theme, APP_DOC_CALLOUTS[callout->callout.kind].tone, &background, &icon_color,
                 &title_color);
    u32 fold = app_doc_fold(b, APP_DOC_FOLD_SECTION, callout->begin,
                            callout->callout.fold == MD_FOLD_OPEN, false);
    // O nome do botão na árvore semântica: o título que aparece (o do tipo, sem título próprio).
    const Md_Node *named = callout->first;
    b->layout->folds[fold].name =
        named != nullptr && named->type == MD_CALLOUT_TITLE && named->first != nullptr
            ? app_doc_plain(b->arena, named)
            : APP_DOC_CALLOUTS[callout->callout.kind].title;
    App_DocBox *box = app_doc_panel(b, x, width, background);
    f32 pad = app_doc_px(b, APP_DOC_FOLD_PAD);
    f32 indent = pad + app_doc_px(b, APP_DOC_FOLD_INDENT);
    App_DocBox *head = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, width);
    App_DocOps ops = {0};
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocPieces title = app_doc_callout_title(b, scratch.arena, callout);
    App_DocStyle title_style = app_doc_title_style(b, title_color);
    f32 top = app_doc_px(b, (APP_DOC_FOLD_HEAD - 22.0f) * 0.5f);
    App_DocInline text =
        app_doc_inline(b, &ops, head, &title, &title_style, indent, top, width - indent - pad, 0);
    scratch_end(scratch);
    head->height = app_doc_round(MAX(app_doc_px(b, APP_DOC_FOLD_HEAD), text.height + 2.0f * top));
    head->first_baseline = top + text.first_baseline;
    // O chevron: 11 dp, no meio da primeira linha.
    const Font_Face *face = b->app->fonts.icons_solid;
    f32 side = app_doc_px(b, 11.0f);
    f32 size_px = MAX(1.0f, app_doc_round(side));
    Font_VMetrics metrics = font_vmetrics(face, size_px);
    f32 cx = pad + app_doc_px(b, 5.0f);
    f32 cy = top + app_doc_px(b, 11.0f);
    App_DocOp *chevron = app_doc_op(b->arena, &ops, APP_DOC_OP_CHEVRON);
    u32 right = font_glyph_index(face, b->app->icons[APP_ICON_CHEVRON_RIGHT].codepoint);
    u32 down = font_glyph_index(face, b->app->icons[APP_ICON_CHEVRON_DOWN].codepoint);
    f32 x0 = app_doc_round(cx - side * 0.5f);
    f32 y0 = app_doc_round(cy - side * 0.5f);
    chevron->ref = fold;
    chevron->rect = (Rect) {x0, y0, x0 + side, y0 + side};
    chevron->color = title_color;
    chevron->chevron.face = face;
    chevron->chevron.size = size_px;
    chevron->chevron.baseline =
        y0 + app_doc_round((side - (metrics.ascent + metrics.descent)) * 0.5f + metrics.ascent);
    chevron->chevron.closed = right;
    chevron->chevron.closed_x =
        x0 + app_doc_round((side - font_glyph_advance(face, right, size_px)) * 0.5f);
    chevron->chevron.open = down;
    chevron->chevron.open_x =
        x0 + app_doc_round((side - font_glyph_advance(face, down, size_px)) * 0.5f);
    app_doc_set_ops(head, &ops);
    App_DocTarget *target = app_doc_target(b, APP_DOC_TARGET_FOLD, fold, head,
                                           (Rect) {0.0f, 0.0f, width, head->height});
    target->veil = true;
    target->inside = true;
    target->radius = app_doc_px(b, APP_DOC_CALLOUT_RADIUS);
    app_doc_append(box, head, 0.0f);

    App_DocBox *body = app_doc_new_box(b, APP_DOC_FOLD, 0.0f, width);
    body->fold = fold;
    body->pad_bottom = app_doc_px(b, 16.0f);
    b->layout->folds[fold].box = body;
    App_DocStyle body_style = app_doc_inner_style(b);
    App_DocFlow flow = {.style = &body_style, .inner = true};
    app_doc_blocks(b, body, app_doc_callout_body(callout), indent, width - indent - pad, &flow);
    app_doc_append(box, body, 0.0f);
    return box;
}

// ---- Estudo ativo: as peças comuns --------------------------------------------------------------
// A pergunta de recuperação ativa, o baralho de cartões e o teste (app_doc_estudo.c) têm o mesmo
// desenho: o fundo neutro da chamada, o cabeçalho (o ícone 14 e o rótulo Inter Medium 12,5 muted na
// linha de 28, 14 dp abaixo do topo, e os botões à direita), o enunciado em Literata 18,5/30 e o
// que se revela (régua, o rótulo e o corpo).

// Recuos de um bloco de estudo de `width` px: a folga dos lados e o começo do texto.
typedef struct App_DocStudy {
    f32 width;
    f32 pad;        // px: a folga dos lados (a da chamada)
    f32 text_x;     // px: o texto, depois do ícone
    f32 text_width; // px
} App_DocStudy;

static App_DocStudy app_doc_study(const App_DocBuild *b, f32 width)
{
    f32 pad = app_doc_px(b, APP_DOC_CALLOUT_PAD);
    f32 icon = app_doc_px(b, 24.0f);
    return (App_DocStudy) {
        .width = width,
        .pad = pad,
        .text_x = pad + icon,
        .text_width = width - 2.0f * pad - icon,
    };
}

// O ícone e o rótulo do cabeçalho. Devolve a altura do cabeçalho (px).
static f32 app_doc_study_head(App_DocBuild *b, App_DocOps *ops, const App_DocStudy *s,
                              App_IconId icon, Str8 label)
{
    const App_Theme *theme = b->theme;
    f32 row = app_doc_px(b, 14.0f);
    app_doc_icon(b, ops, b->app->icons[icon], 14.0f, theme->info, s->pad + app_doc_px(b, 7.0f),
                 row + app_doc_px(b, 14.0f));
    f32 base = app_doc_round(row + app_doc_px(b, 14.0f + 12.5f * APP_DOC_INTER_CAP * 0.5f));
    app_doc_label(b, ops, label, b->app->fonts.medium, 12.5f, theme->text_muted, s->text_x, base,
                  MD_ALIGN_LEFT, 0);
    return row + app_doc_px(b, 28.0f);
}

// A faixa dos botões do cabeçalho: 32 dp de altura, 12 dp abaixo do topo.
static f32 app_doc_button_top(const App_DocBuild *b) { return app_doc_px(b, 12.0f); }

static f32 app_doc_button_height(const App_DocBuild *b) { return app_doc_px(b, 32.0f); }

// O botão fantasma de texto (Inter Medium 13,5) com o ícone 12 depois dele (ou antes, com
// `icon_first`), a borda direita em `right` (px); com duas faces, elas seguem o recolhível `fold`
// (fechado: a 1ª, aberto: a 2ª), na largura da maior. Devolve o retângulo (px na folha).
static Rect app_doc_text_button(App_DocBuild *b, App_DocOps *ops, const Str8 *labels,
                                const App_IconId *icons, u32 faces, u32 fold, f32 right,
                                bool icon_first)
{
    const App_Theme *theme = b->theme;
    const Font_Face *face = b->app->fonts.medium;
    f32 button_pad = app_doc_px(b, 12.0f);
    f32 icon = app_doc_px(b, 12.0f);
    f32 gap = app_doc_px(b, 6.0f);
    f32 widest = 0.0f;
    for (u32 i = 0; i < faces; i++) {
        widest = MAX(widest, app_doc_label(b, nullptr, labels[i], face, 13.5f, theme->text, 0.0f,
                                           0.0f, MD_ALIGN_LEFT, 0));
    }
    f32 button_width = button_pad * 2.0f + widest + gap + icon;
    f32 top = app_doc_button_top(b);
    f32 height = app_doc_button_height(b);
    f32 base = app_doc_round(top + height * 0.5f + app_doc_px(b, 13.5f) * APP_DOC_INTER_CAP * 0.5f);
    for (u32 i = 0; i < faces; i++) {
        u32 first = ops->count;
        f32 left = right - button_width + button_pad;
        if (icon_first) {
            app_doc_icon(b, ops, b->app->icons[icons[i]], 12.0f, theme->text, left + icon * 0.5f,
                         top + height * 0.5f);
            app_doc_label(b, ops, labels[i], face, 13.5f, theme->text, left + icon + gap, base,
                          MD_ALIGN_LEFT, 0);
        } else {
            app_doc_label(b, ops, labels[i], face, 13.5f, theme->text,
                          right - button_pad - icon - gap, base, MD_ALIGN_RIGHT, 0);
            app_doc_icon(b, ops, b->app->icons[icons[i]], 12.0f, theme->text,
                         right - button_pad - icon * 0.5f, top + height * 0.5f);
        }
        if (faces > 1) {
            app_doc_ops_when(ops, first, fold, i == 0 ? APP_DOC_OP_IF_CLOSED : APP_DOC_OP_IF_OPEN);
        }
    }
    return (Rect) {right - button_width, top, right, top + height};
}

// O botão fantasma só de ícone (32 × 32, o ícone 12), a borda direita em `right` (px).
static Rect app_doc_icon_button(App_DocBuild *b, App_DocOps *ops, App_IconId icon, f32 right)
{
    f32 top = app_doc_button_top(b);
    f32 side = app_doc_button_height(b);
    app_doc_icon(b, ops, b->app->icons[icon], 12.0f, b->theme->text, right - side * 0.5f,
                 top + side * 0.5f);
    return (Rect) {right - side, top, right, top + side};
}

// O alvo de um botão do cabeçalho: véu de hover, raio 8.
static App_DocTarget *app_doc_button_target(App_DocBuild *b, App_DocTargetKind kind, u32 index,
                                            u32 part, App_DocBox *leaf, Rect rect)
{
    App_DocTarget *target = app_doc_target(b, kind, index, leaf, rect);
    target->part = part;
    target->veil = true;
    target->radius = app_doc_px(b, 8.0f);
    return target;
}

// O enunciado: o título da chamada em Literata 18,5/30 (`text`), justificado, com 18 dp embaixo.
static App_DocBox *app_doc_prompt(App_DocBuild *b, const Md_Node *callout, const App_DocStudy *s)
{
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocPieces pieces = {0};
    const Md_Node *title = callout->first != nullptr && callout->first->type == MD_CALLOUT_TITLE
                               ? callout->first
                               : nullptr;
    if (title != nullptr) {
        app_doc_flatten(b, scratch.arena, &pieces, title, 0, 0);
    }
    App_DocStyle style =
        app_doc_style(b, APP_DOC_READ, 0, APP_DOC_QUESTION, APP_DOC_QUESTION_LINE, b->theme->text);
    style.justify = true;
    App_DocBox *leaf = app_doc_text_leaf(b, &pieces, &style, s->text_x, s->text_width);
    leaf->height += app_doc_px(b, 18.0f);
    scratch_end(scratch);
    return leaf;
}

// O estilo do corpo do que se revela (a resposta, o verso, o comentário): Literata 18,5/30 `read`.
static App_DocStyle app_doc_answer_style(const App_DocBuild *b)
{
    App_DocStyle style =
        app_doc_style(b, APP_DOC_READ, 0, APP_DOC_QUESTION, APP_DOC_QUESTION_LINE, b->theme->read);
    style.justify = true;
    return style;
}

// O que se revela com o recolhível `fold`: régua, o rótulo (Inter Medium 12,5 muted) e os blocos
// de `first` em diante, com 20 dp embaixo.
static App_DocBox *app_doc_reveal(App_DocBuild *b, u32 fold, Str8 label, const Md_Node *first,
                                  const App_DocStudy *s)
{
    const App_Theme *theme = b->theme;
    App_DocBox *body = app_doc_new_box(b, APP_DOC_FOLD, 0.0f, s->width);
    body->fold = fold;
    body->pad_bottom = app_doc_px(b, 20.0f);
    b->layout->folds[fold].box = body;
    App_DocBox *rule = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, s->width);
    App_DocOps ops = {0};
    app_doc_box(b, &ops, (Rect) {s->pad, 0.0f, s->width - s->pad, app_doc_crisp(b, 1.0f)},
                theme->divider, 0.0f);
    f32 base = app_doc_round(app_doc_px(b, 1.0f + 16.0f + 9.0f + 12.5f * APP_DOC_INTER_CAP * 0.5f));
    app_doc_label(b, &ops, label, b->app->fonts.medium, 12.5f, theme->text_muted, s->text_x, base,
                  MD_ALIGN_LEFT, 0);
    rule->height = app_doc_px(b, 1.0f + 16.0f + 18.0f);
    app_doc_set_ops(rule, &ops);
    app_doc_append(body, rule, 0.0f);
    App_DocStyle style = app_doc_answer_style(b);
    App_DocFlow flow = {.style = &style, .inner = true};
    App_DocBox *answer = app_doc_new_box(b, APP_DOC_STACK, s->text_x, s->text_width);
    app_doc_blocks(b, answer, first, 0.0f, s->text_width, &flow);
    app_doc_append(body, answer, app_doc_px(b, 8.0f));
    return body;
}

// Pergunta de recuperação ativa (> [!pergunta]- …): o rótulo "Pergunta N · recuperação ativa" com
// o ícone e, à direita, Mostrar/Esconder resposta; a pergunta embaixo e, aberta, régua, "Resposta"
// e o corpo.
// shortcut: sem "Você lembrou? Lembrei · Em parte · Não lembrei" da maquete (n3): a resposta
// precisa de lugar no banco (por nota, pergunta e dia) para retroalimentar o plano; desenhar
// quando a tabela existir.
static App_DocBox *app_doc_question(App_DocBuild *b, const Md_Node *callout, f32 x, f32 width)
{
    u32 fold = app_doc_fold(b, APP_DOC_FOLD_QUESTION, callout->begin,
                            callout->callout.fold == MD_FOLD_OPEN, false);
    u32 number = ++b->questions;
    b->layout->folds[fold].number = number;
    App_DocStudy s = app_doc_study(b, width);
    App_DocBox *box = app_doc_panel(b, x, width, b->theme->callout_neutral);

    App_DocBox *head = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, width);
    App_DocOps ops = {0};
    head->height =
        app_doc_study_head(b, &ops, &s, APP_ICON_CIRCLE_QUESTION,
                           str8_fmt(b->arena, "Pergunta %u · recuperação ativa", number));
    static const Str8 labels[2] = {APP_STR8_INIT("Mostrar resposta"),
                                   APP_STR8_INIT("Esconder resposta")};
    static const App_IconId icons[2] = {APP_ICON_CHEVRON_DOWN, APP_ICON_CHEVRON_UP};
    Rect button = app_doc_text_button(b, &ops, labels, icons, 2, fold,
                                      width - s.pad + app_doc_px(b, 8.0f), false);
    App_DocTarget *target = app_doc_target(b, APP_DOC_TARGET_FOLD, fold, head, button);
    target->veil = true;
    target->radius = app_doc_px(b, 8.0f);
    app_doc_set_ops(head, &ops);
    app_doc_append(box, head, 0.0f);
    app_doc_append(box, app_doc_prompt(b, callout, &s), app_doc_px(b, 4.0f));
    app_doc_append(box, app_doc_reveal(b, fold, S8("Resposta"), app_doc_callout_body(callout), &s),
                   0.0f);
    return box;
}

// Citação: régua de 3 dp à esquerda, o texto recuado 24 dp em Literata 18/29.
static App_DocBox *app_doc_quote(App_DocBuild *b, const Md_Node *quote, f32 x, f32 width)
{
    App_DocBox *box = app_doc_new_box(b, APP_DOC_STACK, x, width);
    App_DocOps ops = {0};
    App_DocOp *rule =
        app_doc_box(b, &ops, (Rect) {0.0f, app_doc_px(b, 4.0f), app_doc_crisp(b, 3.0f), 0.0f},
                    b->theme->quote_rule, 1.5f);
    rule->flags = APP_DOC_OP_STRETCH;
    app_doc_set_ops(box, &ops);
    App_DocStyle style = app_doc_inner_style(b);
    App_DocFlow flow = {.style = &style, .inner = true};
    f32 indent = app_doc_px(b, APP_DOC_QUOTE_INDENT);
    app_doc_blocks(b, box, quote->first, indent, width - indent, &flow);
    return box;
}

// Linha horizontal: 1 dp `divider`.
static App_DocBox *app_doc_rule(App_DocBuild *b, f32 x, f32 width)
{
    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    f32 thickness = app_doc_crisp(b, 1.0f);
    app_doc_box(b, &ops, (Rect) {0.0f, 0.0f, width, thickness}, b->theme->divider, 0.0f);
    leaf->height = thickness;
    app_doc_set_ops(leaf, &ops);
    return leaf;
}

// Rodapés: régua de 96 e, por nota, o número (na cor de link: volta à referência) e o texto em
// Inter 14/21 muted, recuado 22.
static App_DocBox *app_doc_notes(App_DocBuild *b, const Md_Node *first, f32 x, f32 width)
{
    const App_Theme *theme = b->theme;
    App_DocLayout *layout = b->layout;
    App_DocBox *box = app_doc_new_box(b, APP_DOC_STACK, x, width);
    App_DocOps ops = {0};
    app_doc_box(b, &ops, (Rect) {0.0f, 0.0f, app_doc_px(b, 96.0f), app_doc_crisp(b, 1.0f)},
                theme->border_strong, 0.0f);
    app_doc_set_ops(box, &ops);
    box->pad_top = app_doc_px(b, 18.0f);
    // O recuo é o de 22 dp ou, numa nota com muitos rodapés ("249."), o maior número e um vão.
    u32 count = 0;
    f32 indent = app_doc_px(b, APP_DOC_NOTE_INDENT);
    for (const Md_Node *node = first; node != nullptr; node = node->next) {
        if (node->type == MD_FOOTNOTE_DEF) {
            count++;
            Str8 label = str8_fmt(b->arena, "%u.", node->footnote.number);
            f32 w = app_doc_label(b, nullptr, label, b->app->fonts.medium, 14.0f, theme->link, 0.0f,
                                  0.0f, MD_ALIGN_LEFT, 0);
            indent = MAX(indent, w + app_doc_px(b, APP_DOC_NOTE_GAP));
        }
    }
    layout->notes = PUSH_ARRAY(b->arena, App_DocBox *, count);
    layout->note_count = count;
    App_DocStyle style = app_doc_style(b, APP_DOC_UI, 0, 14.0f, 21.0f, theme->text_muted);
    style.strong = theme->text;
    App_DocFlow flow = {.style = &style, .inner = true};
    bool first_note = true;
    for (const Md_Node *node = first; node != nullptr; node = node->next) {
        if (node->type != MD_FOOTNOTE_DEF) {
            continue;
        }
        App_DocBox *entry = app_doc_new_box(b, APP_DOC_STACK, 0.0f, width);
        app_doc_blocks(b, entry, node->first, indent, width - indent, &flow);
        f32 baseline = entry->first != nullptr ? app_doc_first_baseline(entry)
                                               : app_doc_round(app_doc_px(b, 15.0f));
        App_DocOps number_ops = {0};
        Str8 label = str8_fmt(b->arena, "%u.", node->footnote.number);
        f32 w = app_doc_label(b, &number_ops, label, b->app->fonts.medium, 14.0f, theme->link, 0.0f,
                              baseline, MD_ALIGN_LEFT, 0);
        app_doc_set_ops(entry, &number_ops);
        App_DocTarget *target =
            app_doc_target(b, APP_DOC_TARGET_NOTE, node->footnote.number, entry,
                           (Rect) {-app_doc_px(b, 3.0f), baseline - app_doc_px(b, 15.0f),
                                   w + app_doc_px(b, 3.0f), baseline + app_doc_px(b, 5.0f)});
        target->radius = app_doc_px(b, 3.0f);
        u32 number = node->footnote.number;
        if (number >= 1 && number <= count) {
            layout->notes[number - 1] = entry;
        }
        app_doc_append(box, entry, first_note ? 0.0f : app_doc_px(b, 6.0f));
        first_note = false;
    }
    return box;
}

// Os blocos irmãos a partir de `first`, um depois do outro em `parent`, com os espaços entre eles.
// Os blocos de `first` até antes de `stop` (nulo: até o fim) em `parent`.
static void app_doc_blocks_range(App_DocBuild *b, App_DocBox *parent, const Md_Node *first,
                                 const Md_Node *stop, f32 x, f32 width, const App_DocFlow *flow)
{
    App_DocKind previous = APP_DOC_K_NONE;
    bool skip_title = parent == b->layout->root && (b->doc->flags & APP_DOC_SKIP_TITLE) != 0;
    for (const Md_Node *node = first; node != nullptr && node != stop; node = node->next) {
        App_DocBox *box = nullptr;
        App_DocKind kind = APP_DOC_K_OTHER;
        switch (node->type) {
        case MD_PARAGRAPH: {
            const Md_Node *image = app_doc_lone(node, MD_IMAGE);
            const Md_Node *math = app_doc_lone(node, MD_MATH);
            if (image != nullptr) {
                box = app_doc_figure(b, image, x, width);
                break;
            }
            if (math != nullptr && math->math.display) {
                box = app_doc_math_block(b, math->text, x, width);
                break;
            }
            TempArena scratch = scratch_begin(&b->arena, 1);
            App_DocPieces pieces = {0};
            app_doc_flatten(b, scratch.arena, &pieces, node, 0, 0);
            box = app_doc_text_leaf(b, &pieces, flow->style, x, width);
            scratch_end(scratch);
            kind = APP_DOC_K_PARA;
            break;
        }
        case MD_HEADING: {
            u32 level = node->heading.level;
            if (skip_title && level == 1 && previous == APP_DOC_K_NONE) {
                skip_title = false;
                continue; // a tela mostra o título no cabeçalho dela
            }
            App_DocStyle style = app_doc_heading_style(b, level);
            TempArena scratch = scratch_begin(&b->arena, 1);
            App_DocPieces pieces = {0};
            app_doc_flatten(b, scratch.arena, &pieces, node, 0, 0);
            box = app_doc_text_leaf(b, &pieces, &style, x, width);
            scratch_end(scratch);
            app_doc_heading(b, node, box);
            kind = (App_DocKind) (APP_DOC_K_H1 + MIN(level, 5u) - 1u);
            break;
        }
        case MD_LIST:
            box = app_doc_list(b, node, x, width, flow);
            kind = APP_DOC_K_LIST;
            break;
        case MD_BLOCK_QUOTE:
            box = app_doc_quote(b, node, x, width);
            kind = APP_DOC_K_QUOTE;
            break;
        case MD_CALLOUT:
            if (app_doc_is_card(node)) {
                box = app_doc_deck(b, node, &node, x, width); // os cartões seguidos: um baralho
                break;
            }
            if (node->callout.kind == MD_CALLOUT_TESTE) {
                box = app_doc_quiz(b, node, x, width); // sem alternativas: a chamada comum
                if (box != nullptr) {
                    break;
                }
            }
            if (node->callout.fold == MD_FOLD_NONE) {
                box = app_doc_callout(b, node, x, width, flow);
            } else if (node->callout.kind == MD_CALLOUT_PERGUNTA) {
                box = app_doc_question(b, node, x, width);
            } else {
                box = app_doc_collapsible(b, node, x, width);
            }
            break;
        case MD_CODE_BLOCK:
            if (str8_equal(str8_trim(node->code.info), S8("grafico"))) {
                box = app_doc_chart(b, node, x, width);
            } else if (str8_equal(str8_trim(node->code.info), S8("svg"))) {
                box = app_doc_drawing(b, node, x, width);
            } else {
                box = app_doc_code(b, node->text, node->code.info, x, width, false);
            }
            break;
        case MD_MATH_BLOCK:
            box = app_doc_math_block(b, node->text, x, width);
            break;
        case MD_TABLE:
            box = app_doc_table(b, node, x, width);
            break;
        case MD_THEMATIC_BREAK:
            box = app_doc_rule(b, x, width);
            kind = APP_DOC_K_RULE;
            break;
        case MD_FOOTNOTE_DEF:
            // As usadas ficam no fim do documento (markdown.h): todas numa lista só.
            box = app_doc_notes(b, node, x, width);
            app_doc_append(parent, box, app_doc_px(b, app_doc_gap(previous, APP_DOC_K_NOTES)));
            return;
        default:
            continue; // front matter; HTML cru não existe com MD_EXTENSOES
        }
        f32 gap = app_doc_gap(previous, kind);
        if (previous != APP_DOC_K_NONE && flow->tight) {
            gap = APP_DOC_ITEM_GAP;
        } else if (previous == APP_DOC_K_PARA && kind == APP_DOC_K_PARA && flow->inner) {
            gap = 10.0f;
        }
        app_doc_append(parent, box, app_doc_px(b, gap));
        previous = kind;
    }
}

static void app_doc_blocks(App_DocBuild *b, App_DocBox *parent, const Md_Node *first, f32 x,
                           f32 width, const App_DocFlow *flow)
{
    app_doc_blocks_range(b, parent, first, nullptr, x, width, flow);
}
