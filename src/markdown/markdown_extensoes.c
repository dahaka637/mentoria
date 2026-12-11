// markdown_extensoes.c — o que acontece entre os blocos e o inline, e depois do inline (parte de
// markdown.c).
//
// Antes do inline (a árvore só tem blocos):
//   - listas de tarefa (MD_GFM): "[ ]", "[x]" ou "[X]" no começo do primeiro parágrafo do item;
//   - chamadas (MD_EXTENSOES): a citação cuja primeira linha é "[!tipo]", com "+" ou "-" e um
//     título opcionais, vira MD_CALLOUT;
//   - <details> (MD_EXTENSOES): os blocos HTML de <details>…</details>, com o <summary> como
//     título, viram uma MD_CALLOUT recolhível com os blocos de entre eles dentro;
//   - os demais blocos HTML (MD_EXTENSOES) viram parágrafos: o inline decide o que é seguro.
// Depois do inline de cada bloco folha:
//   - HTML seguro (MD_EXTENSOES): <br>, <img>, <sub>, <sup>, <mark>, <kbd>, <u> viram nós; os
//     comentários somem; o resto vira texto;
//   - textos vizinhos se fundem num nó só;
//   - autolinks de e-mail (MD_GFM, como o cmark-gfm), nos textos fora de links.
// No fim: as notas de rodapé (MD_GFM) são numeradas na ordem da primeira referência e vão para o
// fim do documento; as sem referência saem.

// ---- Conteúdo: recortes -----------------------------------------------------------------------

// O pedaço [begin, end) de um conteúdo, com as âncoras ajustadas.
static Md_Content md_content_slice(Arena *arena, const Md_Content *content, u32 begin, u32 end)
{
    Md_Content out = {0};
    out.data = content->data + begin;
    out.len = end - begin;
    out.anchors = PUSH_ARRAY_NO_ZERO(arena, Md_Anchor, content->anchor_count + 1);
    out.anchors[out.anchor_count++] = (Md_Anchor) {0, md_content_source(content, begin)};
    for (u32 k = 0; k < content->anchor_count; k++) {
        const Md_Anchor *a = &content->anchors[k];
        if (a->buf > begin && a->buf < end) {
            out.anchors[out.anchor_count++] = (Md_Anchor) {a->buf - begin, a->src};
        }
    }
    return out;
}

static Md_Block *md_leaf_new(Md_Parser *p, Md_Node_Type type, const Md_Content *content, u32 depth)
{
    Md_Block *block = PUSH_STRUCT(p->arena, Md_Block);
    block->node.type = type;
    block->content = *content;
    block->depth = depth;
    block->node.begin = md_content_source(content, 0);
    block->node.end =
        content->len > 0 ? md_content_source(content, content->len - 1) + 1 : block->node.begin;
    return block;
}

static u32 md_skip_space_in(const Md_Content *c, u32 i, u32 end)
{
    while (i < end && md_is_space(c->data[i])) {
        i++;
    }
    return i;
}

static u32 md_trim_end_in(const Md_Content *c, u32 begin, u32 end)
{
    while (end > begin && md_is_space(c->data[end - 1])) {
        end--;
    }
    return end;
}

// ---- Listas de tarefa (MD_GFM) ----------------------------------------------------------------

static void md_task_item(Md_Parser *p, Md_Block *item)
{
    Md_Node *first = item->node.first;
    if (first == nullptr || first->type != MD_PARAGRAPH) {
        return;
    }
    Md_Block *paragraph = md_block(first);
    const Md_Content *c = &paragraph->content;
    if (c->len < 4 || c->data[0] != '[' || c->data[2] != ']' || !md_is_space_or_tab(c->data[3])) {
        return;
    }
    u8 mark = c->data[1];
    if (mark != ' ' && mark != '\t' && mark != 'x' && mark != 'X') {
        return;
    }
    item->node.item.task = mark == ' ' || mark == '\t' ? MD_TASK_OPEN : MD_TASK_DONE;
    u32 start = md_skip_space_in(c, 3, c->len);
    if (start >= c->len) {
        // Nada depois do marcador: o parágrafo fica vazio, no fim dele.
        Md_Anchor *anchor = PUSH_STRUCT(p->arena, Md_Anchor);
        *anchor = (Md_Anchor) {0, paragraph->node.end};
        paragraph->content = (Md_Content) {c->data + c->len, 0, anchor, 1};
        paragraph->node.begin = paragraph->node.end;
        return;
    }
    paragraph->node.begin = md_content_source(c, start);
    paragraph->content = md_content_slice(p->arena, c, start, c->len);
}

// ---- Chamadas (MD_EXTENSOES) ------------------------------------------------------------------

typedef struct Md_Callout_Name {
    Str8 name;
    Md_Callout_Kind kind;
} Md_Callout_Name;

static const Md_Callout_Name md_callout_names[] = {
    {MD_LIT("nota"), MD_CALLOUT_NOTA},
    {MD_LIT("note"), MD_CALLOUT_NOTA},
    {MD_LIT("dica"), MD_CALLOUT_DICA},
    {MD_LIT("tip"), MD_CALLOUT_DICA},
    {MD_LIT("importante"), MD_CALLOUT_IMPORTANTE},
    {MD_LIT("important"), MD_CALLOUT_IMPORTANTE},
    {MD_LIT("atencao"), MD_CALLOUT_ATENCAO},
    {MD_LIT("warning"), MD_CALLOUT_ATENCAO},
    {MD_LIT("cuidado"), MD_CALLOUT_CUIDADO},
    {MD_LIT("caution"), MD_CALLOUT_CUIDADO},
    {MD_LIT("exemplo"), MD_CALLOUT_EXEMPLO},
    {MD_LIT("example"), MD_CALLOUT_EXEMPLO},
    {MD_LIT("pergunta"), MD_CALLOUT_PERGUNTA},
    {MD_LIT("question"), MD_CALLOUT_PERGUNTA},
    {MD_LIT("resposta"), MD_CALLOUT_RESPOSTA},
    {MD_LIT("answer"), MD_CALLOUT_RESPOSTA},
    {MD_LIT("cartao"), MD_CALLOUT_CARTAO},
    {MD_LIT("flashcard"), MD_CALLOUT_CARTAO},
    {MD_LIT("teste"), MD_CALLOUT_TESTE},
    {MD_LIT("quiz"), MD_CALLOUT_TESTE},
};

// O tipo pelo nome, sem caixa nem acento ("ATENÇÃO" = "atencao"); false se não é um tipo.
static bool md_callout_kind(Str8 name, Md_Callout_Kind *kind)
{
    u8 folded[32];
    u32 len = 0;
    for (u64 i = 0; i < name.len;) {
        UTF8Decode d = utf8_decode(name.data + i, name.len - i);
        i += d.size;
        u32 cp = utf8_fold(d.codepoint);
        if (cp >= 0x80 || len == sizeof(folded)) {
            return false;
        }
        folded[len++] = md_lower((u8) cp);
    }
    for (u32 k = 0; k < ARRAY_COUNT(md_callout_names); k++) {
        if (str8_equal(str8(folded, len), md_callout_names[k].name)) {
            *kind = md_callout_names[k].kind;
            return true;
        }
    }
    return false;
}

static void md_try_callout(Md_Parser *p, Md_Block *quote)
{
    Md_Node *first = quote->node.first;
    if (first == nullptr || first->type != MD_PARAGRAPH) {
        return;
    }
    Md_Block *paragraph = md_block(first);
    const Md_Content *c = &paragraph->content;
    if (c->len < 4 || c->data[0] != '[' || c->data[1] != '!') {
        return;
    }
    u32 line_end = 0;
    while (line_end < c->len && c->data[line_end] != '\n') {
        line_end++;
    }
    u32 i = 2;
    while (i < line_end && c->data[i] != ']' && !md_is_space(c->data[i]) && c->data[i] != '[') {
        i++;
    }
    if (i >= line_end || c->data[i] != ']' || i == 2) {
        return;
    }
    Md_Callout_Kind kind;
    if (!md_callout_kind(str8(c->data + 2, i - 2), &kind)) {
        return;
    }
    i++;
    Md_Fold fold = MD_FOLD_NONE;
    if (i < line_end && (c->data[i] == '+' || c->data[i] == '-')) {
        fold = c->data[i] == '+' ? MD_FOLD_OPEN : MD_FOLD_CLOSED;
        i++;
    }
    if (i < line_end && !md_is_space_or_tab(c->data[i])) {
        return;
    }
    quote->node.type = MD_CALLOUT;
    quote->node.callout.kind = kind;
    quote->node.callout.fold = fold;
    u32 title_begin = md_skip_space_in(c, i, line_end);
    u32 title_end = md_trim_end_in(c, title_begin, line_end);
    if (title_end > title_begin) {
        Md_Content title = md_content_slice(p->arena, c, title_begin, title_end);
        Md_Block *block = md_leaf_new(p, MD_CALLOUT_TITLE, &title, quote->depth + 1);
        md_node_insert_before(first, &block->node);
    }
    u32 rest = line_end < c->len ? line_end + 1 : c->len;
    if (md_trim_end_in(c, rest, c->len) == rest) {
        md_node_unlink(first);
    } else {
        paragraph->node.begin = md_content_source(c, rest);
        paragraph->content = md_content_slice(p->arena, c, rest, c->len);
    }
}

// ---- <details> e o HTML de bloco (MD_EXTENSOES) -----------------------------------------------

typedef struct Md_Tag {
    Str8 name; // em minúsculas, até 16 bytes
    u8 name_buf[16];
    bool closing;
    bool comment;
    Str8 attrs; // o texto depois do nome, até antes do '>'
} Md_Tag;

static bool md_parse_tag(Str8 raw, Md_Tag *tag)
{
    *tag = (Md_Tag) {0};
    if (raw.len >= 4 && memcmp(raw.data, "<!--", 4) == 0) {
        tag->comment = true;
        return true;
    }
    u64 i = 1;
    if (i < raw.len && raw.data[i] == '/') {
        tag->closing = true;
        i++;
    }
    u64 start = i;
    while (i < raw.len && (md_is_alnum(raw.data[i]) || raw.data[i] == '-')) {
        if (i - start < sizeof(tag->name_buf)) {
            tag->name_buf[i - start] = md_lower(raw.data[i]);
        }
        i++;
    }
    if (i == start || i - start > sizeof(tag->name_buf)) {
        return false;
    }
    tag->name = str8(tag->name_buf, i - start);
    u64 end = raw.len - 1; // o '>'
    if (end > i && raw.data[end - 1] == '/') {
        end--;
    }
    tag->attrs = str8_substr(raw, i, end);
    return true;
}

// Valor do atributo `name` (sem caixa) da tag; entidades resolvidas.
static bool md_tag_attr(Arena *arena, Str8 attrs, const char *name, Str8 *value)
{
    u64 n = strlen(name);
    u64 i = 0;
    while (i < attrs.len) {
        while (i < attrs.len && md_is_space(attrs.data[i])) {
            i++;
        }
        u64 key = i;
        while (i < attrs.len && !md_is_space(attrs.data[i]) && attrs.data[i] != '=') {
            i++;
        }
        u64 key_end = i;
        while (i < attrs.len && md_is_space(attrs.data[i])) {
            i++;
        }
        Str8 v = {0};
        if (i < attrs.len && attrs.data[i] == '=') {
            i++;
            while (i < attrs.len && md_is_space(attrs.data[i])) {
                i++;
            }
            if (i < attrs.len && (attrs.data[i] == '"' || attrs.data[i] == '\'')) {
                u8 quote = attrs.data[i++];
                u64 vb = i;
                while (i < attrs.len && attrs.data[i] != quote) {
                    i++;
                }
                v = str8_substr(attrs, vb, i);
                i++;
            } else {
                u64 vb = i;
                while (i < attrs.len && !md_is_space(attrs.data[i])) {
                    i++;
                }
                v = str8_substr(attrs, vb, i);
            }
        }
        if (key_end - key == n) {
            bool same = true;
            for (u64 k = 0; k < n && same; k++) {
                same = md_lower(attrs.data[key + k]) == (u8) name[k];
            }
            if (same) {
                *value = md_decode(arena, v, false);
                return true;
            }
        }
        if (key_end == key && i < attrs.len) {
            i++; // lixo: anda para não travar
        }
    }
    return false;
}

// Tag no começo de [i, end) de um conteúdo, sem caixa: "<nome" seguido de espaço, '>' ou "/>".
static bool md_starts_with_tag(const Md_Content *c, u32 i, u32 end, const char *tag)
{
    u32 n = (u32) strlen(tag);
    if (i + n > end) {
        return false;
    }
    for (u32 k = 0; k < n; k++) {
        if (md_lower(c->data[i + k]) != (u8) tag[k]) {
            return false;
        }
    }
    if (i + n == end) {
        return tag[n - 1] == '>';
    }
    u8 after = c->data[i + n];
    return tag[n - 1] == '>' || md_is_space(after) || after == '>' || after == '/';
}

// Posição da primeira ocorrência de `needle` (sem caixa) em [i, end); end se não há.
static u32 md_find_ci(const Md_Content *c, u32 i, u32 end, const char *needle)
{
    u32 n = (u32) strlen(needle);
    for (; i + n <= end; i++) {
        u32 k = 0;
        while (k < n && md_lower(c->data[i + k]) == (u8) needle[k]) {
            k++;
        }
        if (k == n) {
            return i;
        }
    }
    return end;
}

// Profundidade máxima dos blocos da subárvore (para o limite de aninhamento) e, com `delta`,
// soma delta a todos eles.
static u32 md_subtree_depth(Md_Node *root, u32 delta)
{
    u32 max = 0;
    Md_Walk walk = md_walk_begin(root);
    while (md_walk_next(&walk)) {
        if (walk.entering) {
            md_block(walk.node)->depth += delta;
            max = MAX(max, md_block(walk.node)->depth);
        }
    }
    return max;
}

static Md_Block *md_paragraph_from(Md_Parser *p, const Md_Content *c, u32 begin, u32 end, u32 depth)
{
    begin = md_skip_space_in(c, begin, end);
    end = md_trim_end_in(c, begin, end);
    if (end <= begin) {
        return nullptr;
    }
    Md_Content slice = md_content_slice(p->arena, c, begin, end);
    return md_leaf_new(p, MD_PARAGRAPH, &slice, depth);
}

// Um bloco HTML visto como parte de um <details>.
typedef enum Md_Details_Kind : u8 {
    MD_DETAILS_OTHER, // não é <details> (ou um quebrado)
    MD_DETAILS_OPEN,  // <details>[<summary>…</summary>][texto], fechado num irmão adiante
    MD_DETAILS_WHOLE, // <details>…</details> inteiro no próprio bloco
    MD_DETAILS_CLOSE, // começa com </details>
} Md_Details_Kind;

typedef struct Md_Details {
    Md_Block *block;
    Md_Content content; // o texto do bloco
    u32 title_begin;    // o <summary> (vazio se não há)
    u32 title_end;
    u32 rest;  // depois do <summary> (ou da tag): o começo do corpo
    u32 close; // MD_DETAILS_WHOLE: onde está o </details>
    bool start_open;
    Md_Details_Kind kind;
} Md_Details;

static Md_Details md_details_classify(Md_Parser *p, Md_Block *block)
{
    Md_Details d = {.block = block};
    d.content = md_content_from_lines(p->arena, block->line_first, p->src, false);
    const Md_Content *c = &d.content;
    u32 i = md_skip_space_in(c, 0, c->len);
    if (md_starts_with_tag(c, i, c->len, "</details>")) {
        d.kind = MD_DETAILS_CLOSE;
        return d;
    }
    if (!md_starts_with_tag(c, i, c->len, "<details")) {
        return d;
    }
    u32 tag_end = md_scan_html_tag(c->data, c->len, i + 1);
    if (tag_end == 0) {
        return d;
    }
    // Abre se tem o atributo "open".
    Md_Tag tag;
    Str8 ignored;
    d.start_open = md_parse_tag(str8(c->data + i, tag_end - i), &tag) &&
                   md_tag_attr(p->arena, tag.attrs, "open", &ignored);
    d.rest = md_skip_space_in(c, tag_end, c->len);
    if (md_starts_with_tag(c, d.rest, c->len, "<summary>")) {
        u32 close = md_find_ci(c, d.rest + 9, c->len, "</summary>");
        if (close == c->len) {
            return d;
        }
        d.title_begin = d.rest + 9;
        d.title_end = close;
        d.rest = close + 10;
    }
    d.close = md_find_ci(c, d.rest, c->len, "</details>");
    d.kind = d.close < c->len ? MD_DETAILS_WHOLE : MD_DETAILS_OPEN;
    return d;
}

// Monta a chamada de um <details>: com close_block, os irmãos entre os dois blocos vão para
// dentro. Devolve a chamada, ou nullptr se passaria do limite de aninhamento.
static Md_Node *md_details_build(Md_Parser *p, Md_Details *open, Md_Details *close)
{
    Md_Block *block = open->block;
    // O limite de aninhamento: a chamada é um contêiner, e o que entra fica um nível mais fundo.
    if (block->depth > MD_MAX_NESTING) {
        return nullptr;
    }
    if (close != nullptr) {
        for (Md_Node *sib = block->node.next; sib != &close->block->node; sib = sib->next) {
            if (md_subtree_depth(sib, 0) + 1 > MD_MAX_NESTING + 1) {
                return nullptr;
            }
        }
    }
    const Md_Content *c = &open->content;
    Md_Block *callout = PUSH_STRUCT(p->arena, Md_Block);
    callout->node.type = MD_CALLOUT;
    callout->node.callout.kind = MD_CALLOUT_DETALHES;
    callout->node.callout.fold = open->start_open ? MD_FOLD_OPEN : MD_FOLD_CLOSED;
    callout->node.begin = block->node.begin;
    // Até o fim do </details>: o que vem depois dele no mesmo bloco é um parágrafo irmão.
    callout->node.end =
        close == nullptr ? md_content_source(c, open->close + 9) + 1 : block->node.end;
    callout->depth = block->depth;
    md_node_insert_before(&block->node, &callout->node);
    md_node_unlink(&block->node);
    u32 tb = md_skip_space_in(c, open->title_begin, open->title_end);
    u32 te = md_trim_end_in(c, tb, open->title_end);
    if (te > tb) {
        Md_Content title = md_content_slice(p->arena, c, tb, te);
        Md_Block *t = md_leaf_new(p, MD_CALLOUT_TITLE, &title, callout->depth + 1);
        md_node_append(&callout->node, &t->node);
    }
    u32 body_end = close == nullptr ? open->close : c->len;
    Md_Block *body = md_paragraph_from(p, c, open->rest, body_end, callout->depth + 1);
    if (body != nullptr) {
        md_node_append(&callout->node, &body->node);
    }
    if (close == nullptr) {
        // Tudo num bloco só; o que vem depois do </details> é outro parágrafo.
        Md_Block *after = md_paragraph_from(p, c, open->close + 10, c->len, callout->depth);
        if (after != nullptr) {
            md_node_insert_after(&callout->node, &after->node);
        }
        return &callout->node;
    }
    Md_Node *close_node = &close->block->node;
    Md_Node *sib = callout->node.next;
    while (sib != close_node) {
        Md_Node *next = sib->next;
        md_node_unlink(sib);
        md_node_append(&callout->node, sib);
        md_subtree_depth(sib, 1);
        sib = next;
    }
    const Md_Content *cc = &close->content;
    u32 after_close = md_find_ci(cc, 0, cc->len, "</details>") + 10;
    callout->node.end = md_content_source(cc, after_close - 1) + 1;
    Md_Block *after = md_paragraph_from(p, cc, after_close, cc->len, callout->depth);
    if (after != nullptr) {
        md_node_insert_after(close_node, &after->node);
    }
    md_node_unlink(close_node);
    return &callout->node;
}

// Os <details> entre os filhos de `container`, numa passada: os blocos de abertura e de
// fechamento se casam como parênteses, e só os pares de fora são montados aqui (os de dentro
// são montados quando o percurso entra na chamada nova).
static void md_details_in(Md_Parser *p, Md_Node *container)
{
    u32 count = 0;
    for (Md_Node *child = container->first; child != nullptr; child = child->next) {
        count += child->type == MD_HTML_BLOCK;
    }
    if (count == 0) {
        return;
    }
    TempArena scratch = scratch_begin(&p->arena, 1);
    Md_Details *items = PUSH_ARRAY(scratch.arena, Md_Details, count);
    u32 *stack = PUSH_ARRAY(scratch.arena, u32, count);
    u32 *pair_open = PUSH_ARRAY(scratch.arena, u32, count);
    u32 *pair_close = PUSH_ARRAY(scratch.arena, u32, count);
    u32 items_count = 0;
    u32 depth = 0;
    u32 pair_count = 0;
    Md_Node *child = container->first;
    while (child != nullptr) {
        Md_Node *next = child->next;
        if (child->type == MD_HTML_BLOCK) {
            Md_Details d = md_details_classify(p, md_block(child));
            if (d.kind == MD_DETAILS_WHOLE && depth == 0) {
                Md_Node *callout = md_details_build(p, &d, nullptr);
                if (callout != nullptr) {
                    next = callout->next;
                }
            } else if (d.kind == MD_DETAILS_OPEN) {
                items[items_count] = d;
                stack[depth++] = items_count++;
            } else if (d.kind == MD_DETAILS_CLOSE && depth > 0) {
                items[items_count] = d;
                u32 open = stack[--depth];
                if (depth == 0) {
                    pair_open[pair_count] = open;
                    pair_close[pair_count] = items_count;
                    pair_count++;
                }
                items_count++;
            }
        }
        child = next;
    }
    for (u32 k = 0; k < pair_count; k++) {
        md_details_build(p, &items[pair_open[k]], &items[pair_close[k]]);
    }
    scratch_end(scratch);
}

// Um bloco HTML que sobrou vira parágrafo; o inline decide o que dele é seguro.
static void md_html_block_to_paragraph(Md_Parser *p, Md_Block *html)
{
    Md_Content c = md_content_from_lines(p->arena, html->line_first, p->src, true);
    html->node.type = MD_PARAGRAPH;
    html->node.text = (Str8) {0};
    html->content = c;
}

static void md_extensions_before_inline(Md_Parser *p)
{
    bool gfm = (p->options & MD_GFM) != 0;
    bool ext = (p->options & MD_EXTENSOES) != 0;
    if (!gfm && !ext) {
        return;
    }
    Md_Walk walk = md_walk_begin(&p->root->node);
    while (md_walk_next(&walk)) {
        if (!walk.entering) {
            continue;
        }
        Md_Node *node = walk.node;
        if (gfm && node->type == MD_ITEM) {
            md_task_item(p, md_block(node));
        }
        if (ext && node->type == MD_BLOCK_QUOTE) {
            md_try_callout(p, md_block(node));
        }
        if (ext &&
            (node->type == MD_DOCUMENT || node->type == MD_BLOCK_QUOTE ||
             node->type == MD_CALLOUT || node->type == MD_ITEM || node->type == MD_FOOTNOTE_DEF)) {
            // Os filhos de um contêiner: <details> primeiro (pode mover irmãos para dentro); os
            // contêineres criados aqui são visitados depois, pelo próprio percurso.
            md_details_in(p, node);
            for (Md_Node *child = node->first; child != nullptr; child = child->next) {
                if (child->type == MD_HTML_BLOCK) {
                    md_html_block_to_paragraph(p, md_block(child));
                }
            }
        }
    }
}

// ---- HTML seguro inline (MD_EXTENSOES) --------------------------------------------------------

static Md_Size md_html_size(Str8 value)
{
    value = str8_trim(value);
    u32 number = 0;
    u64 k = 0;
    while (k < value.len && md_is_digit(value.data[k]) && number < 100000) {
        number = number * 10 + (value.data[k] - '0');
        k++;
    }
    Str8 unit = str8_skip(value, k);
    if (k == 0 || number == 0 || number >= 100000) {
        return (Md_Size) {0};
    }
    if (str8_equal(unit, S8("%"))) {
        return number <= 100 ? (Md_Size) {number, MD_UNIT_PERCENT} : (Md_Size) {0};
    }
    if (unit.len == 0 || str8_equal(unit, S8("px"))) {
        return (Md_Size) {number, MD_UNIT_PX};
    }
    return (Md_Size) {0};
}

static Md_Node_Type md_safe_wrap_type(Str8 name)
{
    if (str8_equal(name, S8("sub"))) {
        return MD_SUBSCRIPT;
    }
    if (str8_equal(name, S8("sup"))) {
        return MD_SUPERSCRIPT;
    }
    if (str8_equal(name, S8("mark"))) {
        return MD_HIGHLIGHT;
    }
    if (str8_equal(name, S8("kbd"))) {
        return MD_KBD;
    }
    if (str8_equal(name, S8("u"))) {
        return MD_UNDERLINE;
    }
    return MD_NODE_NONE;
}

static void md_html_to_text(Md_Node *node)
{
    node->type = MD_TEXT; // o texto (a tag crua) já está em node->text
}

// Resolve o HTML inline dos filhos diretos de `container`.
static void md_safe_html_children(Md_Parser *p, Md_Node *container)
{
    typedef struct {
        Md_Node *node;
        Md_Node_Type type;
        u8 name_buf[16];
        u32 name_len;
    } Open_Tag;
    Open_Tag stack[MD_MAX_INLINE_NESTING];
    u32 depth = 0;
    Md_Node *node = container->first;
    while (node != nullptr) {
        Md_Node *next = node->next;
        if (node->type != MD_HTML_INLINE) {
            node = next;
            continue;
        }
        Md_Tag tag;
        if (!md_parse_tag(node->text, &tag)) {
            md_html_to_text(node);
            node = next;
            continue;
        }
        if (tag.comment) {
            md_node_unlink(node);
            node = next;
            continue;
        }
        Md_Node_Type wrap = md_safe_wrap_type(tag.name);
        if (str8_equal(tag.name, S8("br")) && !tag.closing) {
            node->type = MD_LINE_BREAK;
            node->text = (Str8) {0};
        } else if (str8_equal(tag.name, S8("img")) && !tag.closing) {
            Str8 src = {0};
            if (!md_tag_attr(p->arena, tag.attrs, "src", &src) || src.len == 0) {
                md_html_to_text(node);
            } else {
                Md_Node *image = &PUSH_STRUCT(p->arena, Md_Wrap)->node;
                image->type = MD_IMAGE;
                image->begin = node->begin;
                image->end = node->end;
                image->link.url = src;
                Str8 value = {0};
                if (md_tag_attr(p->arena, tag.attrs, "title", &value)) {
                    image->link.title = value;
                }
                if (md_tag_attr(p->arena, tag.attrs, "width", &value)) {
                    image->link.attrs.width = md_html_size(value);
                }
                if (md_tag_attr(p->arena, tag.attrs, "height", &value)) {
                    image->link.attrs.height = md_html_size(value);
                }
                if (md_tag_attr(p->arena, tag.attrs, "align", &value)) {
                    value = str8_trim(value);
                    image->link.attrs.align =
                        str8_equal(value, S8("left"))    ? MD_ALIGN_LEFT
                        : str8_equal(value, S8("right")) ? MD_ALIGN_RIGHT
                        : str8_equal(value, S8("center")) || str8_equal(value, S8("middle"))
                            ? MD_ALIGN_CENTER
                            : MD_ALIGN_NONE;
                }
                if (md_tag_attr(p->arena, tag.attrs, "alt", &value) && value.len > 0) {
                    Md_Node *alt = md_node_new(p->arena, MD_TEXT, node->begin, node->end);
                    alt->text = value;
                    md_node_append(image, alt);
                    ((Md_Wrap *) image)->height = 2;
                }
                md_node_insert_before(node, image);
                md_node_unlink(node);
            }
        } else if (wrap != MD_NODE_NONE && !tag.closing) {
            if (depth < ARRAY_COUNT(stack)) {
                stack[depth].node = node;
                stack[depth].type = wrap;
                stack[depth].name_len = (u32) tag.name.len;
                memcpy(stack[depth].name_buf, tag.name.data, tag.name.len);
                depth++;
            } else {
                md_html_to_text(node);
            }
        } else if (wrap != MD_NODE_NONE && tag.closing) {
            u32 k = depth;
            while (k > 0 &&
                   !str8_equal(str8(stack[k - 1].name_buf, stack[k - 1].name_len), tag.name)) {
                k--;
            }
            u32 height = 1;
            if (k > 0) {
                for (Md_Node *n = stack[k - 1].node->next; n != node; n = n->next) {
                    height = MAX(height, md_height(n) + 1);
                }
            }
            if (k == 0) {
                md_html_to_text(node);
            } else if (height > MD_WRAP_MAX_HEIGHT) {
                // Fundo demais: o par fica como texto e sai da pilha, com as aberturas acima
                // dele; se a abertura ficasse, cada fechamento seguinte percorreria de novo os
                // irmãos desde ela (quadrático).
                md_html_to_text(node);
                for (u32 j = k - 1; j < depth; j++) {
                    md_html_to_text(stack[j].node);
                }
                depth = k - 1;
            } else {
                Open_Tag *open = &stack[k - 1];
                // As aberturas acima dela ficam sem par: texto.
                for (u32 j = k; j < depth; j++) {
                    md_html_to_text(stack[j].node);
                }
                depth = k - 1;
                Md_Wrap *w = PUSH_STRUCT(p->arena, Md_Wrap);
                w->node.type = open->type;
                w->node.begin = open->node->begin;
                w->node.end = node->end;
                w->height = height;
                md_node_insert_before(open->node, &w->node);
                if (open->node->next != node) {
                    md_node_adopt_range(&w->node, open->node->next, node->prev);
                }
                md_node_unlink(open->node);
                md_node_unlink(node);
            }
        } else {
            md_html_to_text(node);
        }
        node = next;
    }
    for (u32 j = 0; j < depth; j++) {
        md_html_to_text(stack[j].node);
    }
}

// ---- Textos e e-mails -------------------------------------------------------------------------

// Funde os textos vizinhos entre os filhos de `container`.
static void md_merge_texts(Arena *arena, Md_Node *container)
{
    Md_Node *node = container->first;
    while (node != nullptr) {
        if (node->type != MD_TEXT || node->next == nullptr || node->next->type != MD_TEXT) {
            node = node->next;
            continue;
        }
        u64 total = 0;
        Md_Node *last = node;
        for (Md_Node *n = node; n != nullptr && n->type == MD_TEXT; n = n->next) {
            total += n->text.len;
            last = n;
        }
        u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, MAX(total, 1u));
        u64 len = 0;
        Md_Node *n = node;
        for (;;) {
            if (n->text.len > 0) {
                memcpy(data + len, n->text.data, n->text.len);
            }
            len += n->text.len;
            Md_Node *next = n->next;
            if (n != node) {
                md_node_unlink(n);
            }
            if (n == last) {
                break;
            }
            n = next;
        }
        node->text = str8(data, len);
        node->end = MAX(node->end, last->end);
        node = node->next;
    }
}

// A posição na origem do byte `offset` de um texto que ocupa [begin, end) na origem (exata se o
// texto é a cópia literal da origem; senão, aproximada dentro do intervalo).
// shortcut: com escapes ou entidades antes de um e-mail no mesmo texto, o intervalo do link sai
// deslocado (dentro do texto); resolver quando o editor ao vivo precisar mapear byte a byte
// (guardar as âncoras do inline junto do nó de texto).
static u32 md_text_source(u32 begin, u32 end, u64 offset)
{
    return begin + (u32) MIN(offset, (u64) (end - begin));
}

static bool md_validate_protocol(const u8 *d, u64 at, u64 rewind, u64 max_rewind,
                                 const char *protocol)
{
    u64 len = strlen(protocol);
    if (len > max_rewind - rewind) {
        return false;
    }
    if (memcmp(d + at - rewind - len, protocol, len) != 0) {
        return false;
    }
    if (len == max_rewind - rewind) {
        return true;
    }
    return !md_is_alnum(d[at - rewind - len - 1]);
}

// Autolinks de e-mail (e mailto:, xmpp:) dentro de um texto, como o cmark-gfm
// (postprocess_text). Divide o nó em texto, link, texto, ...
static void md_email_autolinks(Md_Parser *p, Md_Node *text)
{
    const u8 *d = text->text.data;
    u64 len = text->text.len;
    u32 src_begin = text->begin;
    u32 src_end = text->end;
    u64 start = 0;  // começo do que ainda é deste nó (o resto vira nós novos)
    u64 offset = 0; // a partir de start
    Md_Node *current = text;
    u64 base = 0; // onde current começa no texto original
    while (offset < len - start) {
        const u8 *at_ptr = memchr(d + start + offset, '@', len - start - offset);
        if (at_ptr == nullptr) {
            break;
        }
        u64 max_rewind = (u64) (at_ptr - (d + start + offset));
        // Como no cmark-gfm, estes não voltam ao início quando um segundo '@' recomeça a busca.
        bool auto_mailto = true;
        bool is_xmpp = false;
        u64 dots = 0;
        u64 rewind;
        u64 link_end;
    found_at:
        for (rewind = 0; rewind < max_rewind; rewind++) {
            u8 c = d[start + offset + max_rewind - rewind - 1];
            if (md_is_alnum(c) || c == '.' || c == '+' || c == '-' || c == '_') {
                continue;
            }
            if (c == ':') {
                u64 at = start + offset + max_rewind;
                if (md_validate_protocol(d, at, rewind, max_rewind, "mailto:")) {
                    auto_mailto = false;
                    continue;
                }
                if (md_validate_protocol(d, at, rewind, max_rewind, "xmpp:")) {
                    auto_mailto = false;
                    is_xmpp = true;
                    continue;
                }
            }
            break;
        }
        if (rewind == 0) {
            offset += max_rewind + 1;
            continue;
        }
        u64 remaining = len - start - offset - max_rewind;
        for (link_end = 1; link_end < remaining; link_end++) {
            u8 c = d[start + offset + max_rewind + link_end];
            if (md_is_alnum(c)) {
                continue;
            }
            if (c == '@') {
                offset += max_rewind + 1;
                max_rewind = link_end - 1;
                goto found_at;
            }
            if (c == '.' && link_end < remaining - 1 &&
                md_is_alnum(d[start + offset + max_rewind + link_end + 1])) {
                dots++;
            } else if (c == '/' && is_xmpp) {
                continue;
            } else if (c != '-' && c != '_') {
                break;
            }
        }
        u8 last = d[start + offset + max_rewind + link_end - 1];
        if (link_end < 2 || dots == 0 || (!md_is_alpha(last) && last != '.')) {
            offset += max_rewind + link_end;
            continue;
        }
        link_end = md_autolink_delim(d + start + offset + max_rewind, (u32) link_end);
        if (link_end == 0) {
            offset += max_rewind + 1;
            continue;
        }
        u64 link_begin = start + offset + max_rewind - rewind;
        u64 link_stop = start + offset + max_rewind + link_end;
        Md_Buf url = {.arena = p->arena};
        if (auto_mailto) {
            md_buf_put(&url, (const u8 *) "mailto:", 7);
        }
        md_buf_put(&url, d + link_begin, (u32) (link_stop - link_begin));
        Md_Wrap *link = PUSH_STRUCT(p->arena, Md_Wrap);
        link->node.type = MD_LINK;
        link->height = 2;
        link->node.begin = md_text_source(src_begin, src_end, link_begin);
        link->node.end = md_text_source(src_begin, src_end, link_stop);
        link->node.link.url = md_buf_str(&url);
        Md_Node *label = md_node_new(p->arena, MD_TEXT, link->node.begin, link->node.end);
        label->text = str8(d + link_begin, link_stop - link_begin);
        md_node_append(&link->node, label);
        Md_Node *post = md_node_new(p->arena, MD_TEXT, link->node.end, src_end);
        post->text = str8(d + link_stop, len - link_stop);
        // O nó atual fica com o que vem antes do link.
        current->text = str8(d + base, link_begin - base);
        current->end = link->node.begin;
        md_node_insert_after(current, &link->node);
        md_node_insert_after(&link->node, post);
        if (current->text.len == 0) {
            md_node_unlink(current);
        }
        current = post;
        base = link_stop;
        start = link_stop;
        offset = 0;
    }
    if (current != text && current->text.len == 0) {
        md_node_unlink(current);
    }
}

// Os passos depois do inline num bloco folha.
static void md_after_leaf_inline(Md_Parser *p, Md_Node *leaf)
{
    bool ext = (p->options & MD_EXTENSOES) != 0;
    bool gfm = (p->options & MD_GFM) != 0;
    Md_Walk walk = md_walk_begin(leaf);
    while (md_walk_next(&walk)) {
        if (walk.entering && walk.node->first != nullptr) {
            if (ext) {
                md_safe_html_children(p, walk.node);
            }
            md_merge_texts(p->arena, walk.node);
        }
    }
    if (!gfm) {
        return;
    }
    walk = md_walk_begin(leaf);
    while (md_walk_next(&walk)) {
        if (!walk.entering) {
            continue;
        }
        if (walk.node->type == MD_LINK || walk.node->type == MD_IMAGE) {
            md_walk_skip_children(&walk);
        } else if (walk.node->type == MD_TEXT && walk.node->text.len > 0 &&
                   memchr(walk.node->text.data, '@', walk.node->text.len) != nullptr) {
            Md_Node *next = walk.node->next;
            Md_Node *parent = walk.node->parent;
            md_email_autolinks(p, walk.node);
            // Continua depois dos nós que a divisão criou.
            walk.node = next != nullptr ? next->prev : parent->last;
            walk.entering = true;
            md_walk_skip_children(&walk);
        }
    }
}

static void md_parse_all_inlines(Md_Parser *p)
{
    bool ext = (p->options & MD_EXTENSOES) != 0;
    Md_Walk walk = md_walk_begin(&p->root->node);
    while (md_walk_next(&walk)) {
        Md_Node *node = walk.node;
        bool leaf = node->type == MD_PARAGRAPH || node->type == MD_HEADING ||
                    node->type == MD_TABLE_CELL || node->type == MD_CALLOUT_TITLE;
        if (walk.entering && leaf) {
            md_walk_skip_children(&walk);
            md_parse_inline(p, node, &md_block(node)->content);
            md_after_leaf_inline(p, node);
        } else if (!walk.entering && ext && node->type == MD_PARAGRAPH && node->first == nullptr) {
            // Parágrafo que ficou vazio (só um comentário HTML) sai; o percurso continua do
            // irmão anterior (já visto) ou do começo dos filhos do pai.
            Md_Node *prev = node->prev;
            Md_Node *parent = node->parent;
            md_node_unlink(node);
            walk.node = prev != nullptr ? prev : parent;
            walk.entering = prev == nullptr;
        }
    }
}

// ---- Notas de rodapé (MD_GFM) -----------------------------------------------------------------

static void md_extensions_after_inline(Md_Parser *p)
{
    if ((p->options & MD_GFM) == 0 || p->notes.count == 0) {
        return;
    }
    u32 number = 0;
    Md_Walk walk = md_walk_begin(&p->root->node);
    while (md_walk_next(&walk)) {
        if (walk.entering && walk.node->type == MD_FOOTNOTE_REF) {
            Md_Node *def = walk.node->footnote_ref.def;
            if (def->footnote.number == 0) {
                def->footnote.number = ++number;
            }
            walk.node->footnote_ref.number = def->footnote.number;
            walk.node->footnote_ref.ordinal = ++def->footnote.ref_count;
        }
    }
    // As usadas vão para o fim, na ordem dos números; as outras (e as repetidas, que nem estão no
    // mapa: a primeira definição vale) saem.
    TempArena scratch = scratch_begin(&p->arena, 1);
    Md_Node **ordered = PUSH_ARRAY(scratch.arena, Md_Node *, number + 1);
    for (u32 b = 0; b < p->notes.capacity; b++) {
        for (Md_Ref *ref = p->notes.buckets[b]; ref != nullptr; ref = ref->next) {
            Md_Node *def = ref->def;
            md_node_unlink(def);
            if (def->footnote.number != 0) {
                ordered[def->footnote.number] = def;
            }
        }
    }
    for (u32 k = 1; k <= number; k++) {
        md_node_append(&p->root->node, ordered[k]);
    }
    scratch_end(scratch);
}
