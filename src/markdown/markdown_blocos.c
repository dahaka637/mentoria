// markdown_blocos.c — a estrutura de blocos (parte de markdown.c).
//
// O algoritmo do spec ("Phase 1: block structure") como o cmark o implementa (blocks.c), linha a
// linha: (1) os contêineres abertos tentam casar o prefixo da linha (">" da citação, a
// indentação do item, ...); (2) do último que casou, abrem-se blocos novos enquanto a linha os
// começar; (3) o resto da linha vai para o bloco folha aberto, ou é uma linha "preguiçosa" de
// parágrafo, ou começa um parágrafo. As posições (offset, first_nonspace) são da origem; as
// colunas contam a partir do começo da linha, com tabs de 4 consumidos pela metade quando a
// indentação de um contêiner termina no meio de um tab.
//
// Extensões daqui: tabelas, linhas de tabela e definições de rodapé (MD_GFM, como o cmark-gfm) e
// o bloco $$ de matemática (MD_EXTENSOES).

static bool md_accepts_lines(Md_Node_Type type)
{
    return type == MD_PARAGRAPH || type == MD_HEADING || type == MD_CODE_BLOCK ||
           type == MD_MATH_BLOCK || type == MD_HTML_BLOCK;
}

static bool md_can_contain(Md_Node_Type parent, Md_Node_Type child)
{
    switch (parent) {
    case MD_DOCUMENT:
    case MD_BLOCK_QUOTE:
    case MD_ITEM:
    case MD_FOOTNOTE_DEF:
        return child != MD_ITEM && child != MD_TABLE_ROW && child != MD_TABLE_CELL;
    case MD_LIST:
        return child == MD_ITEM;
    case MD_TABLE:
        return child == MD_TABLE_ROW;
    case MD_TABLE_ROW:
        return child == MD_TABLE_CELL;
    default:
        return false;
    }
}

static inline Md_Block *md_block(Md_Node *node) { return (Md_Block *) node; }

static inline u8 md_peek(const Md_Parser *p, u32 pos)
{
    if (pos < p->line_end) {
        return p->src[pos];
    }
    return pos == p->line_end ? '\n' : 0;
}

static Md_Block *md_block_new(Md_Parser *p, Md_Node_Type type, u32 begin)
{
    Md_Block *block = PUSH_STRUCT(p->arena, Md_Block);
    block->node.type = type;
    block->node.begin = begin;
    block->node.end = MAX(begin, p->line_end);
    block->open = true;
    return block;
}

static void md_add_line(Md_Parser *p, Md_Block *block)
{
    Md_Line *line = PUSH_STRUCT(p->arena, Md_Line);
    if (p->partially_consumed_tab) {
        p->offset++; // o tab inteiro sai; o que faltava dele vira espaços
        line->pad = (u8) (MD_TAB_STOP - p->column % MD_TAB_STOP);
    }
    line->begin = MIN(p->offset, p->line_end);
    line->end = p->line_end;
    if (block->line_first == nullptr && block->node.type == MD_PARAGRAPH) {
        block->node.begin = line->begin;
    }
    if (block->line_last != nullptr) {
        block->line_last->next = line;
    } else {
        block->line_first = line;
    }
    block->line_last = line;
    block->node.end = MAX(block->node.end, p->line_end);
}

// ---- Posição na linha -------------------------------------------------------------------------

static void md_find_first_nonspace(Md_Parser *p)
{
    u32 chars_to_tab = MD_TAB_STOP - p->column % MD_TAB_STOP;
    if (p->first_nonspace <= p->offset) {
        p->first_nonspace = p->offset;
        p->first_nonspace_column = p->column;
        for (;;) {
            u8 c = md_peek(p, p->first_nonspace);
            if (c == ' ') {
                p->first_nonspace++;
                p->first_nonspace_column++;
                chars_to_tab--;
                if (chars_to_tab == 0) {
                    chars_to_tab = MD_TAB_STOP;
                }
            } else if (c == '\t') {
                p->first_nonspace++;
                p->first_nonspace_column += chars_to_tab;
                chars_to_tab = MD_TAB_STOP;
            } else {
                break;
            }
        }
    }
    p->indent = p->first_nonspace_column - p->column;
    p->blank = md_is_line_end(md_peek(p, p->first_nonspace));
}

// Avança `count` caracteres (columns = false) ou colunas (columns = true; um tab pode ficar
// consumido pela metade).
static void md_advance_offset(Md_Parser *p, u32 count, bool columns)
{
    while (count > 0) {
        u8 c = md_peek(p, p->offset);
        if (c == 0 || c == '\n') {
            break;
        }
        if (c == '\t') {
            u32 chars_to_tab = MD_TAB_STOP - p->column % MD_TAB_STOP;
            if (columns) {
                p->partially_consumed_tab = chars_to_tab > count;
                u32 advance = MIN(count, chars_to_tab);
                p->column += advance;
                p->offset += p->partially_consumed_tab ? 0 : 1;
                count -= advance;
            } else {
                p->partially_consumed_tab = false;
                p->column += chars_to_tab;
                p->offset++;
                count--;
            }
        } else {
            p->partially_consumed_tab = false;
            p->offset++;
            p->column++;
            count--;
        }
    }
}

static void md_advance_to(Md_Parser *p, u32 pos, bool columns)
{
    if (pos > p->offset) {
        md_advance_offset(p, pos - p->offset, columns);
    }
}

// ---- Varreduras de começo de bloco ------------------------------------------------------------

// "#" a "######" seguido de espaço, tab ou fim de linha; devolve o tamanho com os espaços.
static u32 md_scan_atx_start(const Md_Parser *p, u32 pos, u32 *level)
{
    u32 i = pos;
    while (md_peek(p, i) == '#' && i - pos < 7) {
        i++;
    }
    u32 n = i - pos;
    if (n == 0 || n > 6) {
        return 0;
    }
    u8 c = md_peek(p, i);
    if (c != '\n' && !md_is_space_or_tab(c)) {
        return 0;
    }
    while (md_is_space_or_tab(md_peek(p, i))) {
        i++;
    }
    *level = n;
    return i - pos;
}

// Linha de título setext: só '=' (1) ou só '-' (2), com espaço depois.
static u32 md_scan_setext_line(const Md_Parser *p, u32 pos)
{
    u8 c = md_peek(p, pos);
    if (c != '=' && c != '-') {
        return 0;
    }
    u32 i = pos;
    while (md_peek(p, i) == c) {
        i++;
    }
    while (md_is_space_or_tab(md_peek(p, i))) {
        i++;
    }
    if (md_peek(p, i) != '\n') {
        return 0;
    }
    return c == '=' ? 1 : 2;
}

static bool md_scan_thematic_break(Md_Parser *p, u32 pos)
{
    u8 c = md_peek(p, pos);
    if (c != '*' && c != '_' && c != '-') {
        p->thematic_break_kill_pos = pos;
        return false;
    }
    u32 count = 1;
    u32 i = pos + 1;
    u8 next;
    while ((next = md_peek(p, i)) != 0 && next != '\n') {
        if (next == c) {
            count++;
        } else if (!md_is_space_or_tab(next)) {
            break;
        }
        i++;
    }
    if (count >= 3 && md_peek(p, i) == '\n') {
        return true;
    }
    p->thematic_break_kill_pos = i;
    return false;
}

// Cerca de abertura (``` ou ~~~, 3 ou mais); a de crases não pode ter crase na info string.
static u32 md_scan_open_fence(const Md_Parser *p, u32 pos)
{
    u8 c = md_peek(p, pos);
    if (c != '`' && c != '~') {
        return 0;
    }
    u32 i = pos;
    while (md_peek(p, i) == c) {
        i++;
    }
    u32 n = i - pos;
    if (n < 3) {
        return 0;
    }
    if (c == '`' && memchr(p->src + i, '`', p->line_end - i) != nullptr) {
        return 0;
    }
    return n;
}

static u32 md_scan_close_fence(const Md_Parser *p, u32 pos, u8 c)
{
    u32 i = pos;
    while (md_peek(p, i) == c) {
        i++;
    }
    u32 n = i - pos;
    if (n < 3) {
        return 0;
    }
    while (md_is_space_or_tab(md_peek(p, i))) {
        i++;
    }
    return md_peek(p, i) == '\n' ? n : 0;
}

// "$$" sozinho na linha (com espaço depois): a cerca do bloco de matemática.
static bool md_scan_math_fence(const Md_Parser *p, u32 pos)
{
    if (md_peek(p, pos) != '$' || md_peek(p, pos + 1) != '$') {
        return false;
    }
    u32 i = pos + 2;
    while (md_is_space_or_tab(md_peek(p, i))) {
        i++;
    }
    return md_peek(p, i) == '\n';
}

static bool md_name_is(const u8 *d, u32 len, Str8 name)
{
    if (len != name.len) {
        return false;
    }
    for (u32 i = 0; i < len; i++) {
        if (md_lower(d[i]) != name.data[i]) {
            return false;
        }
    }
    return true;
}

static const Str8 md_block_tag_names[] = {
    MD_LIT("address"),  MD_LIT("article"),    MD_LIT("aside"),    MD_LIT("base"),
    MD_LIT("basefont"), MD_LIT("blockquote"), MD_LIT("body"),     MD_LIT("caption"),
    MD_LIT("center"),   MD_LIT("col"),        MD_LIT("colgroup"), MD_LIT("dd"),
    MD_LIT("details"),  MD_LIT("dialog"),     MD_LIT("dir"),      MD_LIT("div"),
    MD_LIT("dl"),       MD_LIT("dt"),         MD_LIT("fieldset"), MD_LIT("figcaption"),
    MD_LIT("figure"),   MD_LIT("footer"),     MD_LIT("form"),     MD_LIT("frame"),
    MD_LIT("frameset"), MD_LIT("h1"),         MD_LIT("h2"),       MD_LIT("h3"),
    MD_LIT("h4"),       MD_LIT("h5"),         MD_LIT("h6"),       MD_LIT("head"),
    MD_LIT("header"),   MD_LIT("hr"),         MD_LIT("html"),     MD_LIT("iframe"),
    MD_LIT("legend"),   MD_LIT("li"),         MD_LIT("link"),     MD_LIT("main"),
    MD_LIT("menu"),     MD_LIT("menuitem"),   MD_LIT("nav"),      MD_LIT("noframes"),
    MD_LIT("ol"),       MD_LIT("optgroup"),   MD_LIT("option"),   MD_LIT("p"),
    MD_LIT("param"),    MD_LIT("search"),     MD_LIT("section"),  MD_LIT("summary"),
    MD_LIT("table"),    MD_LIT("tbody"),      MD_LIT("td"),       MD_LIT("tfoot"),
    MD_LIT("th"),       MD_LIT("thead"),      MD_LIT("title"),    MD_LIT("tr"),
    MD_LIT("track"),    MD_LIT("ul"),
};

static const Str8 md_raw_tag_names[] = {MD_LIT("pre"), MD_LIT("script"), MD_LIT("style"),
                                        MD_LIT("textarea")};

// Começo de bloco HTML dos tipos 1 a 6 (spec, "HTML blocks"); 0 se não é.
static u8 md_scan_html_block_start(const Md_Parser *p, u32 pos)
{
    const u8 *d = p->src;
    u32 end = p->line_end;
    if (md_peek(p, pos) != '<') {
        return 0;
    }
    u32 i = pos + 1;
    if (md_peek(p, i) == '!') {
        if (md_peek(p, i + 1) == '-' && md_peek(p, i + 2) == '-') {
            return 2;
        }
        if (i + 8 <= end && memcmp(d + i + 1, "[CDATA[", 7) == 0) {
            return 5;
        }
        if (md_is_alpha(md_peek(p, i + 1))) {
            return 4;
        }
        return 0;
    }
    if (md_peek(p, i) == '?') {
        return 3;
    }
    bool closing = md_peek(p, i) == '/';
    u32 name = closing ? i + 1 : i;
    u32 name_end = name;
    while (name_end < end && (md_is_alnum(d[name_end]) || d[name_end] == '-')) {
        name_end++;
    }
    if (name_end == name || !md_is_alpha(d[name])) {
        return 0;
    }
    u8 after = md_peek(p, name_end);
    if (!closing) {
        for (u32 k = 0; k < ARRAY_COUNT(md_raw_tag_names); k++) {
            if (md_name_is(d + name, name_end - name, md_raw_tag_names[k]) &&
                (md_is_space(after) || after == '>')) {
                return 1;
            }
        }
    }
    for (u32 k = 0; k < ARRAY_COUNT(md_block_tag_names); k++) {
        if (md_name_is(d + name, name_end - name, md_block_tag_names[k]) &&
            (md_is_space(after) || after == '>' ||
             (after == '/' && md_peek(p, name_end + 1) == '>'))) {
            return 6;
        }
    }
    return 0;
}

// Tipo 7: uma tag completa (que não seja pre, script, style, textarea) e só espaço depois.
static bool md_scan_html_block_start_7(const Md_Parser *p, u32 pos)
{
    if (md_peek(p, pos) != '<') {
        return false;
    }
    u32 end = md_scan_html_tag(p->src, p->line_end, pos + 1);
    if (end == 0) {
        return false;
    }
    u32 name = pos + 1 + (p->src[pos + 1] == '/');
    u32 name_end = md_scan_tag_name(p->src, p->line_end, name);
    for (u32 k = 0; k < ARRAY_COUNT(md_raw_tag_names); k++) {
        if (md_name_is(p->src + name, name_end - name, md_raw_tag_names[k])) {
            return false;
        }
    }
    while (end < p->line_end && md_is_space(p->src[end])) {
        end++;
    }
    return end == p->line_end;
}

static bool md_line_contains_ci(const Md_Parser *p, u32 pos, const char *needle)
{
    u32 n = (u32) strlen(needle);
    for (u32 i = pos; i + n <= p->line_end; i++) {
        u32 k = 0;
        while (k < n && md_lower(p->src[i + k]) == (u8) needle[k]) {
            k++;
        }
        if (k == n) {
            return true;
        }
    }
    return false;
}

static bool md_html_block_ends(const Md_Parser *p, u8 type, u32 pos)
{
    switch (type) {
    case 1:
        return md_line_contains_ci(p, pos, "</script>") || md_line_contains_ci(p, pos, "</pre>") ||
               md_line_contains_ci(p, pos, "</style>") ||
               md_line_contains_ci(p, pos, "</textarea>");
    case 2:
        return md_line_contains_ci(p, pos, "-->");
    case 3:
        return md_line_contains_ci(p, pos, "?>");
    case 4:
        return md_line_contains_ci(p, pos, ">");
    case 5:
        return md_line_contains_ci(p, pos, "]]>");
    default:
        return false;
    }
}

// Marcador de item de lista em pos; devolve o tamanho (0 se não é) e os dados em *list.
static u32 md_parse_list_marker(const Md_Parser *p, u32 pos, bool interrupts_paragraph,
                                Md_Node *list)
{
    u8 c = md_peek(p, pos);
    u32 i = pos;
    if (c == '*' || c == '-' || c == '+') {
        i++;
        if (!md_is_space(md_peek(p, i))) {
            return 0;
        }
        if (interrupts_paragraph) {
            u32 k = i;
            while (md_is_space_or_tab(md_peek(p, k))) {
                k++;
            }
            if (md_peek(p, k) == '\n') {
                return 0;
            }
        }
        list->list.ordered = false;
        list->list.marker = c;
        list->list.start = 0;
        return i - pos;
    }
    if (!md_is_digit(c)) {
        return 0;
    }
    u32 start = 0;
    u32 digits = 0;
    do {
        start = start * 10 + (u32) (md_peek(p, i) - '0');
        i++;
        digits++;
    } while (digits < 9 && md_is_digit(md_peek(p, i)));
    if (interrupts_paragraph && start != 1) {
        return 0;
    }
    c = md_peek(p, i);
    if (c != '.' && c != ')') {
        return 0;
    }
    i++;
    if (!md_is_space(md_peek(p, i))) {
        return 0;
    }
    if (interrupts_paragraph) {
        u32 k = i;
        while (md_is_space_or_tab(md_peek(p, k))) {
            k++;
        }
        if (md_peek(p, k) == '\n') {
            return 0;
        }
    }
    list->list.ordered = true;
    list->list.marker = c;
    list->list.start = start;
    return i - pos;
}

// "[^rótulo]:" de uma definição de rodapé (MD_GFM); devolve o tamanho com o espaço depois.
static u32 md_scan_footnote_def(const Md_Parser *p, u32 pos, Str8 *label)
{
    if (md_peek(p, pos) != '[' || md_peek(p, pos + 1) != '^') {
        return 0;
    }
    u32 i = pos + 2;
    while (i < p->line_end && p->src[i] != ']' && !md_is_space_or_tab(p->src[i])) {
        i++;
    }
    if (i == pos + 2 || md_peek(p, i) != ']' || md_peek(p, i + 1) != ':') {
        return 0;
    }
    *label = str8(p->src + pos + 2, i - pos - 2);
    i += 2;
    while (md_is_space_or_tab(md_peek(p, i))) {
        i++;
    }
    return i - pos;
}

// ---- Tabelas (MD_GFM) -------------------------------------------------------------------------

typedef struct Md_Cell_Span {
    u32 begin; // o conteúdo da célula na origem, já sem o espaço das pontas
    u32 end;
} Md_Cell_Span;

static bool md_is_table_space(u8 c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f'; }

// Divide a linha [begin, end) em células, como o cmark-gfm (row_from_string): '|' sem escape
// separa, os das pontas são opcionais. Devolve quantas células (escreve até `max` em cells).
static u32 md_split_row(const u8 *d, u32 begin, u32 end, Md_Cell_Span *cells, u32 max)
{
    u32 i = begin;
    if (i < end && d[i] == '|') {
        i++;
        while (i < end && md_is_table_space(d[i])) {
            i++;
        }
    }
    u32 count = 0;
    while (i < end) {
        u32 cell = i;
        while (i < end && d[i] != '|') {
            if (d[i] == '\\' && i + 1 < end && md_is_ascii_punct(d[i + 1])) {
                i++;
            }
            i++;
        }
        u32 cell_end = i;
        bool pipe = i < end && d[i] == '|';
        if (cell_end > cell || pipe) {
            u32 b = cell;
            u32 e = cell_end;
            while (b < e && md_is_space(d[b])) {
                b++;
            }
            while (e > b && md_is_space(d[e - 1])) {
                e--;
            }
            if (count < max) {
                cells[count] = (Md_Cell_Span) {b, e};
            }
            count++;
        }
        if (!pipe) {
            break;
        }
        i++;
        while (i < end && md_is_table_space(d[i])) {
            i++;
        }
    }
    return count;
}

// Linha delimitadora (|:--|--:|); devolve quantas colunas (0 se não é) e os alinhamentos.
static u32 md_scan_delimiter_row(const Md_Parser *p, u32 pos, Md_Align *align, u32 max)
{
    const u8 *d = p->src;
    u32 end = p->line_end;
    while (end > pos && md_is_table_space(d[end - 1])) {
        end--;
    }
    if (pos >= end) {
        return 0;
    }
    // Só '|', '-', ':' e espaço; cada célula com pelo menos um '-'.
    for (u32 i = pos; i < end; i++) {
        u8 c = d[i];
        if (c != '|' && c != '-' && c != ':' && !md_is_table_space(c)) {
            return 0;
        }
    }
    Md_Cell_Span spans[MD_MAX_TABLE_COLUMNS + 1];
    u32 count = md_split_row(d, pos, end, spans, MD_MAX_TABLE_COLUMNS + 1);
    if (count == 0 || count > max) {
        return 0;
    }
    for (u32 k = 0; k < count; k++) {
        u32 b = spans[k].begin;
        u32 e = spans[k].end;
        bool left = b < e && d[b] == ':';
        bool right = e > b && d[e - 1] == ':';
        u32 dashes = 0;
        for (u32 i = b + left; i < e - right; i++) {
            if (d[i] != '-') {
                return 0;
            }
            dashes++;
        }
        if (dashes == 0) {
            return 0;
        }
        align[k] = left && right ? MD_ALIGN_CENTER
                   : left        ? MD_ALIGN_LEFT
                   : right       ? MD_ALIGN_RIGHT
                                 : MD_ALIGN_NONE;
    }
    return count;
}

// Copia o conteúdo de uma célula para o inline, com "\|" virando "|" (como o cmark-gfm, antes
// do inline: vale até dentro de code spans).
static Md_Content md_cell_content(Arena *arena, const u8 *src, Md_Cell_Span span)
{
    u32 len = span.end - span.begin;
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, MAX(len, 1u));
    u32 pipes = 0;
    for (u32 i = span.begin; i < span.end; i++) {
        pipes += src[i] == '\\' && i + 1 < span.end && src[i + 1] == '|';
    }
    Md_Anchor *anchors = PUSH_ARRAY_NO_ZERO(arena, Md_Anchor, pipes + 1);
    u32 anchor_count = 0;
    anchors[anchor_count++] = (Md_Anchor) {0, span.begin};
    u32 w = 0;
    for (u32 r = span.begin; r < span.end; r++) {
        if (src[r] == '\\' && r + 1 < span.end && src[r + 1] == '|') {
            r++;
            anchors[anchor_count++] = (Md_Anchor) {w, r};
        }
        data[w++] = src[r];
    }
    return (Md_Content) {data, w, anchors, anchor_count};
}

static Md_Block *md_add_child(Md_Parser *p, Md_Block *parent, Md_Node_Type type, u32 begin);

// Uma linha da tabela (cabeçalho ou corpo) em [begin, end) da linha atual, como filho de table.
static void md_add_table_row(Md_Parser *p, Md_Block *table, u32 begin, u32 end, bool header)
{
    u32 columns = table->node.table.columns;
    Md_Cell_Span spans[MD_MAX_TABLE_COLUMNS];
    u32 count = MIN(md_split_row(p->src, begin, end, spans, columns), columns);
    Md_Block *row = md_block_new(p, MD_TABLE_ROW, begin);
    row->node.row.header = header;
    row->node.end = end;
    row->open = false;
    row->depth = table->depth + 1;
    md_node_append(&table->node, &row->node);
    for (u32 k = 0; k < count; k++) {
        Md_Block *cell = md_block_new(p, MD_TABLE_CELL, spans[k].begin);
        cell->node.end = spans[k].end;
        cell->node.cell.align = table->node.table.align[k];
        cell->open = false;
        cell->depth = row->depth + 1;
        cell->content = md_cell_content(p->arena, p->src, spans[k]);
        md_node_append(&row->node, &cell->node);
    }
    table->node.end = MAX(table->node.end, end);
}

// ---- Fechar um bloco --------------------------------------------------------------------------

static void md_remove_block(Md_Block *block) { md_node_unlink(&block->node); }

// Colhe as definições de link do começo de um parágrafo; devolve se sobrou conteúdo (o que
// sobrou fica em block->content, para o inline).
static bool md_resolve_references(Md_Parser *p, Md_Block *block)
{
    Md_Content content = md_content_from_lines(p->arena, block->line_first, p->src, false);
    u32 pos = 0;
    while (pos < content.len && content.data[pos] == '[') {
        u32 next = md_parse_reference(p, content.data, content.len, pos);
        if (next == 0) {
            break;
        }
        pos = next;
    }
    if (pos > 0) {
        // As definições sempre terminam num fim de linha: tira as linhas consumidas.
        u32 consumed = 0;
        Md_Line *line = block->line_first;
        while (line != nullptr && consumed + (line->end - line->begin) + 1 <= pos) {
            consumed += (line->end - line->begin) + 1;
            line = line->next;
        }
        block->line_first = line;
        if (line == nullptr) {
            block->line_last = nullptr;
            block->content = (Md_Content) {0};
            return false;
        }
        block->node.begin = line->begin;
        content = md_content_from_lines(p->arena, block->line_first, p->src, false);
    }
    block->content = content;
    for (u32 i = 0; i < content.len; i++) {
        if (!md_is_space(content.data[i])) {
            return true;
        }
    }
    return false;
}

static bool md_ends_with_blank_line(Md_Block *block)
{
    while (block != nullptr) {
        if (block->last_line_blank) {
            return true;
        }
        if (block->node.type == MD_LIST || block->node.type == MD_ITEM) {
            block = md_block(block->node.last);
        } else {
            block = nullptr;
        }
    }
    return false;
}

static Md_Block *md_finalize(Md_Parser *p, Md_Block *block)
{
    Md_Block *parent = md_block(block->node.parent);
    ASSERT(block->open);
    block->open = false;
    if (block->node.last != nullptr) {
        block->node.end = MAX(block->node.end, block->node.last->end);
    }
    switch (block->node.type) {
    case MD_PARAGRAPH:
        if (!md_resolve_references(p, block)) {
            md_remove_block(block);
        }
        break;
    case MD_CODE_BLOCK: {
        Md_Line *first = block->line_first;
        if (block->node.code.fence == 0) {
            // Indentado: sem as linhas em branco do fim.
            Md_Line *last_content = nullptr;
            for (Md_Line *line = first; line != nullptr; line = line->next) {
                bool blank = true;
                for (u32 i = line->begin; i < line->end && blank; i++) {
                    blank = md_is_space(p->src[i]);
                }
                if (!blank) {
                    last_content = line;
                }
            }
            if (last_content != nullptr) {
                last_content->next = nullptr;
                block->line_last = last_content;
                block->node.end = last_content->end;
            } else {
                first = nullptr;
            }
        }
        if (first != nullptr) {
            Md_Content content = md_content_from_lines(p->arena, first, p->src, false);
            block->node.text = str8(content.data, content.len);
        }
        // ```math é matemática (MD_EXTENSOES).
        if ((p->options & MD_EXTENSOES) != 0 && block->node.code.fence != 0) {
            Str8 info = block->node.code.info;
            u64 word = 0;
            while (word < info.len && !md_is_space(info.data[word])) {
                word++;
            }
            if (str8_equal(str8_prefix(info, word), S8("math"))) {
                block->node.type = MD_MATH_BLOCK;
                block->node.code.info = (Str8) {0};
                block->node.code.fence = 0;
            }
        }
        break;
    }
    case MD_HEADING:
        if (!block->setext) {
            block->content = md_content_from_lines(p->arena, block->line_first, p->src, false);
        }
        break;
    case MD_MATH_BLOCK:
    case MD_HTML_BLOCK:
        if (block->line_first != nullptr) {
            Md_Content content = md_content_from_lines(p->arena, block->line_first, p->src, false);
            block->node.text = str8(content.data, content.len);
        }
        break;
    case MD_LIST: {
        block->node.list.tight = true;
        for (Md_Node *item = block->node.first; item != nullptr; item = item->next) {
            if (md_block(item)->last_line_blank && item->next != nullptr) {
                block->node.list.tight = false;
                break;
            }
            for (Md_Node *sub = item->first; sub != nullptr; sub = sub->next) {
                if ((item->next != nullptr || sub->next != nullptr) &&
                    md_ends_with_blank_line(md_block(sub))) {
                    block->node.list.tight = false;
                    break;
                }
            }
            if (!block->node.list.tight) {
                break;
            }
        }
        break;
    }
    case MD_FOOTNOTE_DEF: {
        Str8 key = md_normalize_label(p->arena, block->node.footnote.label);
        Md_Ref *ref = md_map_insert(p->arena, &p->notes, key);
        if (ref != nullptr) {
            ref->def = &block->node;
        } else {
            md_remove_block(block); // repetida: a primeira definição vale
        }
        break;
    }
    default:
        break;
    }
    if (parent != nullptr && block->node.parent != nullptr) {
        parent->node.end = MAX(parent->node.end, block->node.end);
    }
    return parent;
}

static Md_Block *md_add_child(Md_Parser *p, Md_Block *parent, Md_Node_Type type, u32 begin)
{
    while (!md_can_contain(parent->node.type, type)) {
        parent = md_finalize(p, parent);
    }
    Md_Block *child = md_block_new(p, type, begin);
    child->depth = parent->depth + 1;
    md_node_append(&parent->node, &child->node);
    return child;
}

// A profundidade que um bloco novo do tipo `type` teria se aberto a partir de `container`.
static u32 md_child_depth(Md_Block *container, Md_Node_Type type)
{
    while (container != nullptr && !md_can_contain(container->node.type, type)) {
        container = md_block(container->node.parent);
    }
    return container != nullptr ? container->depth + 1 : 0;
}

// ---- As três etapas de uma linha --------------------------------------------------------------

static bool md_parse_block_quote_prefix(Md_Parser *p)
{
    if (p->indent > 3 || md_peek(p, p->first_nonspace) != '>') {
        return false;
    }
    md_advance_offset(p, p->indent + 1, true);
    if (md_is_space_or_tab(md_peek(p, p->offset))) {
        md_advance_offset(p, 1, true);
    }
    return true;
}

static bool md_parse_item_prefix(Md_Parser *p, Md_Block *item)
{
    if (p->indent >= item->marker_offset + item->padding) {
        md_advance_offset(p, item->marker_offset + item->padding, true);
        return true;
    }
    if (p->blank && item->node.first != nullptr) {
        // Uma linha em branco continua o item, a menos que ele tenha começado vazio.
        md_advance_to(p, p->first_nonspace, false);
        return true;
    }
    return false;
}

static bool md_parse_code_prefix(Md_Parser *p, Md_Block *code, bool *should_continue)
{
    bool math = code->node.type == MD_MATH_BLOCK;
    if (!math && code->node.code.fence == 0) {
        if (p->indent >= MD_CODE_INDENT) {
            md_advance_offset(p, MD_CODE_INDENT, true);
            return true;
        }
        if (p->blank) {
            md_advance_to(p, p->first_nonspace, false);
            return true;
        }
        return false;
    }
    bool closes = false;
    if (p->indent <= 3) {
        if (math) {
            closes = md_scan_math_fence(p, p->first_nonspace);
        } else if (md_peek(p, p->first_nonspace) == code->node.code.fence) {
            closes = md_scan_close_fence(p, p->first_nonspace, code->node.code.fence) >=
                     code->fence_length;
        }
    }
    if (closes) {
        // A cerca de fechamento termina o bloco e a linha.
        *should_continue = false;
        code->node.end = p->line_end;
        p->current = md_finalize(p, code);
        return false;
    }
    for (u32 i = code->fence_offset; i > 0 && md_is_space_or_tab(md_peek(p, p->offset)); i--) {
        md_advance_offset(p, 1, true);
    }
    return true;
}

static bool md_parse_html_prefix(const Md_Parser *p, const Md_Block *html)
{
    return html->html_type <= 5 || !p->blank;
}

static bool md_table_row_matches(const Md_Parser *p)
{
    if (p->blank) {
        return false;
    }
    Md_Cell_Span span;
    return md_split_row(p->src, p->first_nonspace, p->line_end, &span, 1) > 0;
}

static Md_Block *md_check_open_blocks(Md_Parser *p, bool *all_matched)
{
    bool should_continue = true;
    *all_matched = false;
    Md_Block *container = p->root;
    while (container->node.last != nullptr && md_block(container->node.last)->open) {
        container = md_block(container->node.last);
        md_find_first_nonspace(p);
        bool matched = true;
        switch (container->node.type) {
        case MD_BLOCK_QUOTE:
            matched = md_parse_block_quote_prefix(p);
            break;
        case MD_ITEM:
            matched = md_parse_item_prefix(p, container);
            break;
        case MD_FOOTNOTE_DEF:
            if (p->indent >= 4) {
                md_advance_offset(p, 4, true);
            } else {
                matched = p->blank;
            }
            break;
        case MD_CODE_BLOCK:
        case MD_MATH_BLOCK:
            matched = md_parse_code_prefix(p, container, &should_continue);
            break;
        case MD_HEADING:
            matched = false;
            break;
        case MD_HTML_BLOCK:
            matched = md_parse_html_prefix(p, container);
            break;
        case MD_PARAGRAPH:
            matched = !p->blank;
            break;
        case MD_TABLE:
            matched = md_table_row_matches(p);
            break;
        default:
            break;
        }
        if (!matched) {
            container = md_block(container->node.parent);
            goto done;
        }
        if (p->line_has_content &&
            (container->node.type == MD_BLOCK_QUOTE || container->node.type == MD_ITEM ||
             container->node.type == MD_FOOTNOTE_DEF)) {
            container->node.end = MAX(container->node.end, p->line_end);
        }
    }
    *all_matched = true;
done:
    return should_continue ? container : nullptr;
}

// Item de lista em fns (o marcador tem `matched` bytes); false se passaria do limite.
static bool md_open_list_item(Md_Parser *p, Md_Block **container, u32 fns, u32 matched,
                              const Md_Node *list_data)
{
    Md_Node_Type type = (*container)->node.type;
    bool new_list = type != MD_LIST || (*container)->node.list.ordered != list_data->list.ordered ||
                    (*container)->node.list.marker != list_data->list.marker;
    u32 depth = new_list ? md_child_depth(*container, MD_LIST) + 1 : (*container)->depth + 1;
    if (depth > MD_MAX_NESTING) {
        return false; // fundo demais: o marcador fica como texto
    }
    // O conteúdo do item começa depois do marcador e de 1 a 4 espaços; com 5 ou mais (ou nada
    // depois), só um espaço conta e o resto é do conteúdo.
    md_advance_to(p, fns + matched, false);
    bool save_tab = p->partially_consumed_tab;
    u32 save_offset = p->offset;
    u32 save_column = p->column;
    while (p->column - save_column <= 5 && md_is_space_or_tab(md_peek(p, p->offset))) {
        md_advance_offset(p, 1, true);
    }
    u32 spaces = p->column - save_column;
    u32 padding;
    if (spaces >= 5 || spaces < 1 || md_is_line_end(md_peek(p, p->offset))) {
        padding = matched + 1;
        p->offset = save_offset;
        p->column = save_column;
        p->partially_consumed_tab = save_tab;
        if (spaces > 0) {
            md_advance_offset(p, 1, true);
        }
    } else {
        padding = matched + spaces;
    }
    if (new_list) {
        *container = md_add_child(p, *container, MD_LIST, fns);
        (*container)->node.list = list_data->list;
    }
    *container = md_add_child(p, *container, MD_ITEM, fns);
    (*container)->marker_offset = p->indent;
    (*container)->padding = padding;
    return true;
}

// Tabela (MD_GFM): a linha atual é a delimitadora e a última linha do parágrafo `container` é o
// cabeçalho, com o mesmo número de células.
static bool md_open_table(Md_Parser *p, Md_Block **container, Md_Block **last_matched, u32 fns)
{
    Md_Align align[MD_MAX_TABLE_COLUMNS];
    u32 columns = md_scan_delimiter_row(p, fns, align, MD_MAX_TABLE_COLUMNS);
    Md_Block *paragraph = *container;
    Md_Line *header = paragraph->line_last;
    if (columns == 0 || header == nullptr) {
        return false;
    }
    Md_Cell_Span probe[MD_MAX_TABLE_COLUMNS + 1];
    if (md_split_row(p->src, header->begin, header->end, probe, MD_MAX_TABLE_COLUMNS + 1) !=
        columns) {
        return false;
    }
    // As linhas de antes continuam um parágrafo (fechado aqui).
    Md_Line *before = nullptr;
    for (Md_Line *line = paragraph->line_first; line != header; line = line->next) {
        before = line;
    }
    Md_Block *parent = md_block(paragraph->node.parent);
    if (before != nullptr) {
        before->next = nullptr;
        paragraph->line_last = before;
        paragraph->node.end = before->end;
        p->current = md_finalize(p, paragraph);
    } else {
        paragraph->open = false;
        md_remove_block(paragraph);
        p->current = parent;
    }
    *last_matched = parent;
    Md_Block *table = md_add_child(p, parent, MD_TABLE, header->begin);
    Md_Align *aligns = PUSH_ARRAY(p->arena, Md_Align, columns);
    memcpy(aligns, align, columns * sizeof(Md_Align));
    table->node.table.columns = columns;
    table->node.table.align = aligns;
    md_add_table_row(p, table, header->begin, header->end, true);
    table->node.end = p->line_end;
    *container = table;
    p->line_consumed = true;
    md_advance_to(p, p->line_end, false);
    return true;
}

// Abre o bloco que a linha começa em first_nonspace, se algum (na ordem do cmark e do
// cmark-gfm); devolve se abriu (ou se a linha virou título setext).
static bool md_open_block(Md_Parser *p, Md_Block **container, Md_Block **last_matched,
                          bool all_matched, bool maybe_lazy)
{
    Md_Node_Type type = (*container)->node.type;
    bool gfm = (p->options & MD_GFM) != 0;
    bool ext = (p->options & MD_EXTENSOES) != 0;
    md_find_first_nonspace(p);
    bool indented = p->indent >= MD_CODE_INDENT;
    u32 fns = p->first_nonspace;
    u8 c = md_peek(p, fns);
    if (indented) {
        // Indentado, só código (e não no meio de um parágrafo, onde é linha preguiçosa).
        if (!maybe_lazy && !p->blank) {
            md_advance_offset(p, MD_CODE_INDENT, true);
            *container = md_add_child(p, *container, MD_CODE_BLOCK, p->offset);
            return true;
        }
        return false;
    }
    if (c == '>' && md_child_depth(*container, MD_BLOCK_QUOTE) <= MD_MAX_NESTING) {
        md_advance_to(p, fns + 1, false);
        if (md_is_space_or_tab(md_peek(p, p->offset))) {
            md_advance_offset(p, 1, true);
        }
        *container = md_add_child(p, *container, MD_BLOCK_QUOTE, fns);
        return true;
    }
    u32 level = 0;
    u32 matched = md_scan_atx_start(p, fns, &level);
    if (matched != 0) {
        md_advance_to(p, fns + matched, false);
        *container = md_add_child(p, *container, MD_HEADING, fns);
        (*container)->node.heading.level = (u8) level;
        return true;
    }
    matched = md_scan_open_fence(p, fns);
    if (matched != 0) {
        *container = md_add_child(p, *container, MD_CODE_BLOCK, fns);
        (*container)->node.code.fence = c;
        (*container)->fence_length = matched;
        (*container)->fence_offset = fns - p->offset;
        Str8 info = str8(p->src + fns + matched, p->line_end - fns - matched);
        (*container)->node.code.info = str8_trim(md_unescape(p->arena, info));
        md_advance_to(p, p->line_end, false);
        p->line_consumed = true;
        return true;
    }
    if (ext && md_scan_math_fence(p, fns)) {
        *container = md_add_child(p, *container, MD_MATH_BLOCK, fns);
        (*container)->fence_length = 2;
        (*container)->fence_offset = fns - p->offset;
        md_advance_to(p, p->line_end, false);
        p->line_consumed = true;
        return true;
    }
    u8 html = md_scan_html_block_start(p, fns);
    if (html == 0 && type != MD_PARAGRAPH && md_scan_html_block_start_7(p, fns)) {
        html = 7;
    }
    if (html != 0) {
        *container = md_add_child(p, *container, MD_HTML_BLOCK, fns);
        (*container)->html_type = html;
        return true; // o offset não anda: a tag é parte do texto
    }
    level = type == MD_PARAGRAPH ? md_scan_setext_line(p, fns) : 0;
    if (level != 0) {
        if (md_resolve_references(p, *container)) {
            (*container)->node.type = MD_HEADING;
            (*container)->node.heading.level = (u8) level;
            (*container)->setext = true;
            (*container)->node.end = p->line_end;
            md_advance_to(p, p->line_end, false);
        } else {
            // Só havia definições: o parágrafo ficou vazio e a linha é texto dele.
            (*container)->line_first = nullptr;
            (*container)->line_last = nullptr;
            (*container)->node.begin = fns;
        }
        return true;
    }
    if (!(type == MD_PARAGRAPH && !all_matched) && p->thematic_break_kill_pos <= fns &&
        md_scan_thematic_break(p, fns)) {
        *container = md_add_child(p, *container, MD_THEMATIC_BREAK, fns);
        (*container)->node.end = p->line_end;
        md_advance_to(p, p->line_end, false);
        return true;
    }
    Str8 label = {0};
    matched = gfm ? md_scan_footnote_def(p, fns, &label) : 0;
    if (matched != 0 && md_child_depth(*container, MD_FOOTNOTE_DEF) <= MD_MAX_NESTING) {
        md_advance_to(p, fns + matched, false);
        *container = md_add_child(p, *container, MD_FOOTNOTE_DEF, fns);
        (*container)->node.footnote.label = label;
        return true;
    }
    Md_Node list_data = {0};
    matched = md_parse_list_marker(p, fns, type == MD_PARAGRAPH, &list_data);
    if (matched != 0) {
        return md_open_list_item(p, container, fns, matched, &list_data);
    }
    if (gfm && type == MD_PARAGRAPH) {
        return md_open_table(p, container, last_matched, fns);
    }
    if (gfm && type == MD_TABLE) {
        md_add_table_row(p, *container, fns, p->line_end, false);
        p->line_consumed = true;
        md_advance_to(p, p->line_end, false);
        return true;
    }
    return false;
}

static void md_open_new_blocks(Md_Parser *p, Md_Block **container, Md_Block **last_matched,
                               bool all_matched)
{
    bool maybe_lazy = p->current->node.type == MD_PARAGRAPH;
    for (;;) {
        Md_Node_Type type = (*container)->node.type;
        if (type == MD_CODE_BLOCK || type == MD_HTML_BLOCK || type == MD_MATH_BLOCK ||
            !md_open_block(p, container, last_matched, all_matched, maybe_lazy) ||
            p->line_consumed || md_accepts_lines((*container)->node.type)) {
            return;
        }
        maybe_lazy = false;
    }
}

// Tira do fim da linha a sequência de fechamento de um título ATX ("## Título ##").
static u32 md_atx_content_end(const Md_Parser *p, u32 begin)
{
    u32 end = p->line_end;
    while (end > begin && md_is_space(p->src[end - 1])) {
        end--;
    }
    u32 k = end;
    while (k > begin && p->src[k - 1] == '#') {
        k--;
    }
    if (k != end && (k == begin || md_is_space_or_tab(p->src[k - 1]))) {
        end = k;
        while (end > begin && md_is_space(p->src[end - 1])) {
            end--;
        }
    }
    return end;
}

static void md_set_last_line_blank(Md_Block *block, bool blank) { block->last_line_blank = blank; }

static void md_add_text_to_container(Md_Parser *p, Md_Block *container, Md_Block *last_matched)
{
    md_find_first_nonspace(p);
    if (p->blank && container->node.last != nullptr) {
        md_set_last_line_blank(md_block(container->node.last), true);
    }
    // Linhas em branco não contam para listas soltas dentro de citações, títulos, quebras,
    // código cercado nem no item que acabou de abrir vazio.
    Md_Node_Type type = container->node.type;
    bool last_line_blank =
        p->blank && type != MD_BLOCK_QUOTE && type != MD_HEADING && type != MD_THEMATIC_BREAK &&
        !((type == MD_CODE_BLOCK && container->node.code.fence != 0) || type == MD_MATH_BLOCK) &&
        !(type == MD_ITEM && container->node.first == nullptr &&
          container->node.begin >= p->line_begin);
    md_set_last_line_blank(container, last_line_blank);
    for (Md_Block *b = container; b->node.parent != nullptr; b = md_block(b->node.parent)) {
        md_set_last_line_blank(md_block(b->node.parent), false);
    }

    // Linha preguiçosa: nem todos os prefixos casaram, nada novo abriu, a linha não está em
    // branco e o bloco aberto é um parágrafo: a linha continua o parágrafo.
    if (!p->line_consumed && p->current != last_matched && container == last_matched && !p->blank &&
        p->current->node.type == MD_PARAGRAPH) {
        md_add_line(p, p->current);
        for (Md_Block *b = md_block(p->current->node.parent); b != nullptr;
             b = md_block(b->node.parent)) {
            b->node.end = MAX(b->node.end, p->line_end);
        }
        return;
    }
    while (p->current != last_matched) {
        p->current = md_finalize(p, p->current);
    }
    if (p->line_consumed) {
        // A linha já foi usada inteira (cerca de abertura, linha de tabela).
        p->current = container;
        return;
    }
    if (type == MD_CODE_BLOCK || type == MD_MATH_BLOCK) {
        md_add_line(p, container);
    } else if (type == MD_HTML_BLOCK) {
        md_add_line(p, container);
        if (md_html_block_ends(p, container->html_type, p->first_nonspace)) {
            container = md_finalize(p, container);
        }
    } else if (p->blank) {
        // nada
    } else if (md_accepts_lines(type)) {
        if (type == MD_HEADING && !container->setext) {
            md_advance_to(p, p->first_nonspace, false);
            u32 end = md_atx_content_end(p, p->offset);
            Md_Line *line = PUSH_STRUCT(p->arena, Md_Line);
            line->begin = MIN(p->offset, end);
            line->end = end;
            container->line_first = line;
            container->line_last = line;
            container->node.end = MAX(container->node.end, p->line_end);
        } else {
            md_advance_to(p, p->first_nonspace, false);
            md_add_line(p, container);
        }
    } else {
        container = md_add_child(p, container, MD_PARAGRAPH, p->first_nonspace);
        md_advance_to(p, p->first_nonspace, false);
        md_add_line(p, container);
    }
    p->current = container;
}

static void md_process_line(Md_Parser *p, u32 begin, u32 end)
{
    p->line_begin = begin;
    p->line_end = end;
    p->offset = begin;
    p->column = 0;
    p->first_nonspace = begin;
    p->first_nonspace_column = 0;
    p->indent = 0;
    p->thematic_break_kill_pos = begin;
    p->blank = false;
    p->partially_consumed_tab = false;
    p->line_consumed = false;
    p->line_has_content = false;
    for (u32 i = begin; i < end; i++) {
        if (!md_is_space(p->src[i])) {
            p->line_has_content = true;
            break;
        }
    }
    bool all_matched;
    Md_Block *last_matched = md_check_open_blocks(p, &all_matched);
    if (last_matched == nullptr) {
        return;
    }
    Md_Block *container = last_matched;
    md_open_new_blocks(p, &container, &last_matched, all_matched);
    md_add_text_to_container(p, container, last_matched);
}

// Uma linha do meio de um front matter, pela regra do pandoc (só um bloco de YAML que é um mapa
// de chave: valor é front matter): `chave: valor` (ou `chave:`), que liga `*has_key`; comentário
// (#) ou linha em branco; ou, depois de uma chave, a continuação dela (recuada, ou um item "- " de
// lista). Assim uma nota que começa com uma linha horizontal e tem texto comum adiante não perde
// esse texto.
static bool md_front_matter_line(const u8 *d, u32 line, u32 end, bool *has_key)
{
    u32 i = line;
    while (i < end && md_is_space_or_tab(d[i])) {
        i++;
    }
    if (i == end || d[i] == '#') {
        return true;
    }
    if (i > line || (d[i] == '-' && (i + 1 == end || md_is_space_or_tab(d[i + 1])))) {
        return *has_key;
    }
    for (u32 k = i + 1; k < end; k++) {
        if (d[k] == ':' && (k + 1 == end || md_is_space_or_tab(d[k + 1]))) {
            *has_key = true;
            return true;
        }
    }
    return false;
}

// Front matter (MD_EXTENSOES): "---" na primeira linha, um mapa YAML de chave: valor logo depois
// (md_front_matter_line; a abertura seguida de linha em branco não é front matter, como no
// pandoc) e outra linha "---" ou "..." mais adiante. Devolve onde o resto do documento começa
// (begin se não há front matter).
static u32 md_parse_front_matter(Md_Parser *p, u32 begin)
{
    const u8 *d = p->src;
    u32 len = p->src_len;
    if (len - begin < 3 || memcmp(d + begin, "---", 3) != 0) {
        return begin;
    }
    u32 i = begin + 3;
    while (i < len && md_is_space_or_tab(d[i])) {
        i++;
    }
    if (i >= len || !md_is_line_end(d[i])) {
        return begin;
    }
    i += (d[i] == '\r' && i + 1 < len && d[i + 1] == '\n') ? 2 : 1;
    u32 content = i;
    bool has_key = false;
    while (i < len) {
        u32 line = i;
        while (i < len && !md_is_line_end(d[i])) {
            i++;
        }
        u32 line_end = i;
        u32 trimmed = line_end;
        while (trimmed > line && md_is_space_or_tab(d[trimmed - 1])) {
            trimmed--;
        }
        if (i < len) {
            i += (d[i] == '\r' && i + 1 < len && d[i + 1] == '\n') ? 2 : 1;
        }
        if (has_key && trimmed - line == 3 &&
            (memcmp(d + line, "---", 3) == 0 || memcmp(d + line, "...", 3) == 0)) {
            Md_Block *front = PUSH_STRUCT(p->arena, Md_Block);
            front->node.type = MD_FRONT_MATTER;
            front->node.begin = begin;
            front->node.end = line_end;
            front->depth = 1;
            // O YAML como está, com fins de linha \n.
            Md_Buf buf = {.arena = p->arena};
            for (u32 k = content; k < line; k++) {
                if (d[k] == '\r') {
                    if (k + 1 < line && d[k + 1] == '\n') {
                        continue;
                    }
                    md_buf_putc(&buf, '\n');
                } else {
                    md_buf_putc(&buf, d[k]);
                }
            }
            front->node.text = md_buf_str(&buf);
            md_node_append(&p->root->node, &front->node);
            return i;
        }
        if ((line == content && trimmed == line) ||
            !md_front_matter_line(d, line, trimmed, &has_key)) {
            return begin;
        }
    }
    return begin;
}

static void md_parse_blocks(Md_Parser *p)
{
    p->root = PUSH_STRUCT(p->arena, Md_Block);
    p->root->node.type = MD_DOCUMENT;
    p->root->node.end = p->src_len;
    p->root->open = true;
    p->current = p->root;
    u32 pos = 0;
    // O BOM do começo não é texto.
    if (p->src_len >= 3 && memcmp(p->src, "\xEF\xBB\xBF", 3) == 0) {
        pos = 3;
    }
    if ((p->options & MD_EXTENSOES) != 0) {
        pos = md_parse_front_matter(p, pos);
    }
    while (pos < p->src_len) {
        u32 end = pos;
        while (end < p->src_len && !md_is_line_end(p->src[end])) {
            end++;
        }
        md_process_line(p, pos, end);
        pos = end;
        if (pos < p->src_len) {
            pos += (p->src[pos] == '\r' && pos + 1 < p->src_len && p->src[pos + 1] == '\n') ? 2 : 1;
        }
    }
    p->line_begin = p->line_end = p->src_len;
    while (p->current != nullptr) {
        p->current = md_finalize(p, p->current);
    }
}
