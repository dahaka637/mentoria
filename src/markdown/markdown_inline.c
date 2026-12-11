// markdown_inline.c — o conteúdo inline (parte de markdown.c).
//
// Segue o algoritmo do spec ("Phase 2: inline structure") como o cmark o implementa: o texto é
// lido da esquerda para a direita; crases, autolinks, HTML, entidades, escapes e matemática são
// resolvidos na hora; sequências de delimitadores (* _ ~ = ^) e colchetes viram nós de texto
// guardados em duas pilhas, resolvidas por process_emphasis e pelo fechamento dos colchetes.
//
// Linearidade (os casos patológicos do cmark):
//   - ênfases: o piso de busca por tipo de delimitador (openers_bottom) impede rever aberturas
//     que já falharam;
//   - colchetes: abrir um link desativa as aberturas anteriores parando na primeira já inativa;
//     rótulos com mais de 999 caracteres nem são procurados;
//   - crases e $: a última posição de cada sequência vista guarda a resposta "não há fechamento";
//   - HTML sem fim (<!--, <?, <!X, <![CDATA[): depois da primeira busca que chega ao fim, as
//     seguintes do mesmo tipo nem começam;
//   - destino de link sem <>: no máximo MD_MAX_LINK_PARENS parênteses abertos.

// Nó inline que pode ter filhos: guarda a altura da subárvore (1 numa folha) para o limite de
// aninhamento (MD_MAX_INLINE_NESTING). Só existe durante a análise; a árvore vê só o Md_Node.
// A maior altura de um nó inline montado durante a análise: um nível fica para o que vem
// depois dela (o texto de um autolink de e-mail, o alt de um <img>), e a árvore não passa de
// MD_MAX_INLINE_NESTING níveis inline.
#define MD_WRAP_MAX_HEIGHT (MD_MAX_INLINE_NESTING - 1)

typedef struct Md_Wrap {
    Md_Node node;
    u32 height;
} Md_Wrap;

static u32 md_height(const Md_Node *node)
{
    return node->first != nullptr ? ((const Md_Wrap *) node)->height : 1;
}

typedef struct Md_Delim Md_Delim;
struct Md_Delim {
    Md_Delim *prev;
    Md_Delim *next;
    Md_Node *node;  // o texto com os caracteres da sequência (encurta conforme são usados)
    u32 pos;        // posição do primeiro caractere na cópia
    u32 length;     // tamanho original da sequência (a regra do múltiplo de 3 usa este)
    u32 last_space; // 1 + posição do último espaço antes dela (0: nenhum)
    u8 ch;
    bool can_open;
    bool can_close;
    bool tight; // ^…^ e ~…~ (subscrito): sem espaço dentro
};

typedef struct Md_Bracket Md_Bracket;
struct Md_Bracket {
    Md_Bracket *prev;
    Md_Node *node;  // o texto "[" ou "!["
    u32 pos;        // logo depois do colchete (onde começa o texto do link)
    u32 max_height; // a maior altura entre os nós que vieram depois dele
    bool image;
    bool active;
    bool bracket_after; // outro colchete abriu dentro dele (então não é rótulo)
};

enum : u32 {
    MD_SKIP_HTML_COMMENT = 1u << 0u,
    MD_SKIP_HTML_PI = 1u << 1u,
    MD_SKIP_HTML_DECL = 1u << 2u,
    MD_SKIP_HTML_CDATA = 1u << 3u,
    MD_SKIP_DISPLAY_MATH = 1u << 4u,
    MD_SKIP_CLOZE = 1u << 5u,
};

typedef struct Md_Inline {
    Md_Parser *p;
    Arena *arena;   // nós e textos (a do documento)
    Arena *scratch; // pilhas e tabelas desta análise
    const Md_Content *content;
    const u8 *data;
    u32 len;
    u32 pos;
    Md_Node *container;
    Md_Delim *last_delim;
    Md_Bracket *last_bracket;
    u32 *backticks; // backticks[n]: início da última sequência de n crases vista
    bool backticks_scanned;
    u32 flags;
    u32 space_scan;  // até onde o último espaço já foi procurado
    u32 last_space;  // 1 + posição do último espaço antes de space_scan (0: nenhum)
    u32 math_closer; // matemática $…$: o primeiro fechamento válido já achado (len: nenhum)
    bool math_known;
    u32 cloze_closer; // lacuna {{…}}: o primeiro "}}" já achado (cloze_known)
    bool cloze_known;
    bool special[256];
} Md_Inline;

// ---- Nós --------------------------------------------------------------------------------------

static Md_Node *md_inline_node(Md_Inline *in, Md_Node_Type type, u32 begin, u32 end)
{
    return md_node_new(in->arena, type, md_content_source(in->content, begin),
                       md_content_source(in->content, end));
}

static Md_Node *md_inline_wrap(Md_Inline *in, Md_Node_Type type, u32 src_begin, u32 src_end)
{
    Md_Wrap *wrap = PUSH_STRUCT(in->arena, Md_Wrap);
    wrap->node.type = type;
    wrap->node.begin = src_begin;
    wrap->node.end = src_end;
    wrap->height = 1;
    return &wrap->node;
}

static void md_note_height(Md_Inline *in, u32 height)
{
    if (in->last_bracket != nullptr && height > in->last_bracket->max_height) {
        in->last_bracket->max_height = height;
    }
}

static void md_inline_append(Md_Inline *in, Md_Node *node)
{
    md_node_append(in->container, node);
    md_note_height(in, md_height(node));
}

// Texto de [begin, end) da cópia, com o conteúdo `text` (a própria fatia, ou o resultado de um
// escape ou entidade).
static Md_Node *md_append_text(Md_Inline *in, u32 begin, u32 end, Str8 text)
{
    Md_Node *node = md_inline_node(in, MD_TEXT, begin, end);
    node->text = text;
    md_inline_append(in, node);
    return node;
}

static Md_Node *md_append_slice(Md_Inline *in, u32 begin, u32 end)
{
    return md_append_text(in, begin, end, str8(in->data + begin, end - begin));
}

// ---- Varreduras compartilhadas com os blocos --------------------------------------------------

// Espaço ASCII (com fins de linha) a partir de i; devolve a posição depois dele.
static u32 md_skip_spacechars(const u8 *d, u32 len, u32 i)
{
    while (i < len && md_is_space(d[i])) {
        i++;
    }
    return i;
}

// Rótulo de link "[...]" começando em i: até MD_MAX_LABEL caracteres, sem colchetes sem escape.
// Devolve a posição depois do ']' (0 se não há) e o conteúdo cru em *label.
static u32 md_scan_link_label(const u8 *d, u32 len, u32 i, Str8 *label)
{
    if (i >= len || d[i] != '[') {
        return 0;
    }
    u32 start = i + 1;
    u32 chars = 0;
    i = start;
    while (i < len && d[i] != '[' && d[i] != ']') {
        if (d[i] == '\\' && i + 1 < len && md_is_ascii_punct(d[i + 1])) {
            i += 2;
            chars += 2;
        } else {
            if ((d[i] & 0xC0u) != 0x80u) {
                chars++;
            }
            i++;
        }
        if (chars > MD_MAX_LABEL) {
            return 0;
        }
    }
    if (i >= len || d[i] != ']') {
        return 0;
    }
    *label = str8(d + start, i - start);
    return i + 1;
}

// Destino de link em i (spec, "link destination"). Devolve o tamanho consumido (−1 se não há)
// e o destino cru (sem os <>) em *dest. Um destino vazio sem <> é aceito (o "[a]()").
static i64 md_scan_link_destination(const u8 *d, u32 len, u32 i, Str8 *dest)
{
    u32 start = i;
    if (i < len && d[i] == '<') {
        i++;
        while (i < len) {
            u8 c = d[i];
            if (c == '>') {
                *dest = str8(d + start + 1, i - start - 1);
                return (i64) (i + 1 - start);
            }
            if (c == '\\' && i + 1 < len && md_is_ascii_punct(d[i + 1])) {
                i += 2;
            } else if (c == '\n' || c == '<') {
                return -1;
            } else {
                i++;
            }
        }
        return -1;
    }
    u32 parens = 0;
    while (i < len) {
        u8 c = d[i];
        if (c == '\\' && i + 1 < len && md_is_ascii_punct(d[i + 1])) {
            i += 2;
        } else if (c == '(') {
            parens++;
            if (parens > MD_MAX_LINK_PARENS) {
                return -1;
            }
            i++;
        } else if (c == ')') {
            if (parens == 0) {
                break;
            }
            parens--;
            i++;
        } else if (c <= 0x20 || c == 0x7F) {
            // Espaço ou controle ASCII termina o destino (vazio só se o que vem é ")").
            if (i == start) {
                return -1;
            }
            break;
        } else {
            i++;
        }
    }
    if (i >= len || parens != 0) {
        return -1;
    }
    *dest = str8(d + start, i - start);
    return (i64) (i - start);
}

// Título de link em i ("…", '…' ou (…)); devolve o tamanho (0 se não há).
static u32 md_scan_link_title(const u8 *d, u32 len, u32 i)
{
    if (i >= len) {
        return 0;
    }
    u8 open = d[i];
    u8 close = open == '(' ? ')' : open;
    if (open != '"' && open != '\'' && open != '(') {
        return 0;
    }
    u32 j = i + 1;
    while (j < len) {
        u8 c = d[j];
        if (c == '\\' && j + 1 < len && md_is_ascii_punct(d[j + 1])) {
            j += 2;
        } else if (c == close) {
            return j + 1 - i;
        } else if (open == '(' && c == '(') {
            return 0;
        } else {
            j++;
        }
    }
    return 0;
}

static bool md_label_is_blank(Str8 label)
{
    for (u64 i = 0; i < label.len; i++) {
        if (!md_is_label_space(label.data[i])) {
            return false;
        }
    }
    return true;
}

// Rótulo com no máximo MD_MAX_LABEL caracteres (os de colchetes vazios ou longos não podem ser
// referências: nem vale a pena normalizar).
static bool md_label_fits(Str8 label)
{
    u32 chars = 0;
    for (u64 i = 0; i < label.len && chars <= MD_MAX_LABEL; i++) {
        chars += (label.data[i] & 0xC0u) != 0x80u;
    }
    return chars <= MD_MAX_LABEL;
}

static Str8 md_clean_url(Arena *arena, Str8 dest) { return md_unescape(arena, str8_trim(dest)); }

static Str8 md_clean_title(Arena *arena, Str8 title)
{
    if (title.len < 2) {
        return (Str8) {0};
    }
    return md_unescape(arena, str8_substr(title, 1, title.len - 1));
}

// Uma definição de referência em d[i..len) (spec, "link reference definitions"), que começa em
// '['. Devolve a posição depois dela (0 se não há) e registra a definição em p->refs.
static u32 md_parse_reference(Md_Parser *p, const u8 *d, u32 len, u32 i)
{
    Str8 label;
    u32 j = md_scan_link_label(d, len, i, &label);
    if (j == 0 || j >= len || d[j] != ':' || md_label_is_blank(label)) {
        return 0;
    }
    j++;
    // Espaço com no máximo um fim de linha.
    while (j < len && md_is_space_or_tab(d[j])) {
        j++;
    }
    if (j < len && d[j] == '\n') {
        j++;
        while (j < len && md_is_space_or_tab(d[j])) {
            j++;
        }
    }
    Str8 dest;
    i64 n = md_scan_link_destination(d, len, j, &dest);
    if (n < 0 || (n == 0 && (j >= len || d[j] != '<'))) {
        return 0;
    }
    j += (u32) n;
    u32 before_title = j;
    u32 k = j;
    while (k < len && md_is_space_or_tab(d[k])) {
        k++;
    }
    if (k < len && d[k] == '\n') {
        k++;
        while (k < len && md_is_space_or_tab(d[k])) {
            k++;
        }
    }
    u32 title_len = k == before_title ? 0 : md_scan_link_title(d, len, k);
    Str8 title = {0};
    if (title_len > 0) {
        title = str8(d + k, title_len);
        j = k + title_len;
    }
    // Só espaço até o fim da linha; se não, tenta de novo sem o título.
    u32 e = j;
    while (e < len && md_is_space_or_tab(d[e])) {
        e++;
    }
    if (e < len && d[e] != '\n') {
        if (title_len == 0) {
            return 0;
        }
        title = (Str8) {0};
        e = before_title;
        while (e < len && md_is_space_or_tab(d[e])) {
            e++;
        }
        if (e < len && d[e] != '\n') {
            return 0;
        }
    }
    if (e < len) {
        e++; // o '\n'
    }
    Str8 key = md_normalize_label(p->arena, label);
    Md_Ref *ref = md_map_insert(p->arena, &p->refs, key);
    if (ref != nullptr) {
        ref->url = md_clean_url(p->arena, dest);
        ref->title = md_clean_title(p->arena, title);
    }
    return e;
}

// ---- HTML -------------------------------------------------------------------------------------

static u32 md_scan_tag_name(const u8 *d, u32 len, u32 i)
{
    if (i >= len || !md_is_alpha(d[i])) {
        return i;
    }
    i++;
    while (i < len && (md_is_alnum(d[i]) || d[i] == '-')) {
        i++;
    }
    return i;
}

// Tag de abertura ou de fechamento (spec, "open tag", "closing tag") com i logo depois do '<'.
// Devolve a posição depois do '>' (0 se não é tag).
static u32 md_scan_html_tag(const u8 *d, u32 len, u32 i)
{
    if (i < len && d[i] == '/') {
        u32 j = md_scan_tag_name(d, len, i + 1);
        if (j == i + 1) {
            return 0;
        }
        j = md_skip_spacechars(d, len, j);
        return j < len && d[j] == '>' ? j + 1 : 0;
    }
    u32 j = md_scan_tag_name(d, len, i);
    if (j == i) {
        return 0;
    }
    for (;;) {
        u32 k = md_skip_spacechars(d, len, j);
        if (k < len && d[k] == '>') {
            return k + 1;
        }
        if (k + 1 < len && d[k] == '/' && d[k + 1] == '>') {
            return k + 2;
        }
        // Atributo: precisa de espaço antes e começa com letra, '_' ou ':'.
        if (k == j || k >= len || !(md_is_alpha(d[k]) || d[k] == '_' || d[k] == ':')) {
            return 0;
        }
        k++;
        while (k < len &&
               (md_is_alnum(d[k]) || d[k] == '_' || d[k] == '.' || d[k] == ':' || d[k] == '-')) {
            k++;
        }
        j = k;
        u32 m = md_skip_spacechars(d, len, k);
        if (m < len && d[m] == '=') {
            m = md_skip_spacechars(d, len, m + 1);
            if (m >= len) {
                return 0;
            }
            if (d[m] == '"' || d[m] == '\'') {
                u8 quote = d[m];
                m++;
                while (m < len && d[m] != quote) {
                    m++;
                }
                if (m >= len) {
                    return 0;
                }
                m++;
            } else {
                u32 value = m;
                while (m < len && !md_is_space(d[m]) && d[m] != '"' && d[m] != '\'' &&
                       d[m] != '=' && d[m] != '<' && d[m] != '>' && d[m] != '`') {
                    m++;
                }
                if (m == value) {
                    return 0;
                }
            }
            j = m;
        }
    }
}

// Primeira ocorrência de `needle` em d[i..len); len se não há.
static u32 md_find(const u8 *d, u32 len, u32 i, const char *needle)
{
    u32 n = (u32) strlen(needle);
    while (i + n <= len) {
        const u8 *hit = memchr(d + i, needle[0], len - i - n + 1);
        if (hit == nullptr) {
            return len;
        }
        i = (u32) (hit - d);
        if (memcmp(d + i, needle, n) == 0) {
            return i;
        }
        i++;
    }
    return len;
}

// HTML inline em d[i] == '<' (comentário, instrução, declaração, CDATA, tag). Devolve a posição
// depois dele (0 se não é). As buscas que chegam ao fim do texto marcam `flags` para não se
// repetirem.
static u32 md_scan_inline_html(const u8 *d, u32 len, u32 i, u32 *flags)
{
    u32 j = i + 1;
    if (j >= len) {
        return 0;
    }
    if (d[j] == '!') {
        if (j + 2 < len && d[j + 1] == '-' && d[j + 2] == '-') {
            if ((*flags & MD_SKIP_HTML_COMMENT) != 0) {
                return 0;
            }
            // "<!-->", "<!--->" e "<!-- … -->": o primeiro "-->" depois de "<!".
            u32 end = md_find(d, len, j + 1, "-->");
            if (end == len) {
                *flags |= MD_SKIP_HTML_COMMENT;
                return 0;
            }
            return end + 3;
        }
        if (j + 7 < len && memcmp(d + j + 1, "[CDATA[", 7) == 0) {
            if ((*flags & MD_SKIP_HTML_CDATA) != 0) {
                return 0;
            }
            u32 end = md_find(d, len, j + 8, "]]>");
            if (end == len) {
                *flags |= MD_SKIP_HTML_CDATA;
                return 0;
            }
            return end + 3;
        }
        if (j + 1 < len && md_is_alpha(d[j + 1])) {
            if ((*flags & MD_SKIP_HTML_DECL) != 0) {
                return 0;
            }
            const u8 *end = memchr(d + j + 1, '>', len - j - 1);
            if (end == nullptr) {
                *flags |= MD_SKIP_HTML_DECL;
                return 0;
            }
            return (u32) (end - d) + 1;
        }
        return 0;
    }
    if (d[j] == '?') {
        if ((*flags & MD_SKIP_HTML_PI) != 0) {
            return 0;
        }
        u32 end = md_find(d, len, j + 1, "?>");
        if (end == len) {
            *flags |= MD_SKIP_HTML_PI;
            return 0;
        }
        return end + 2;
    }
    return md_scan_html_tag(d, len, j);
}

// ---- Delimitadores ----------------------------------------------------------------------------

static void md_remove_delim(Md_Inline *in, Md_Delim *delim)
{
    if (delim->next != nullptr) {
        delim->next->prev = delim->prev;
    } else {
        in->last_delim = delim->prev;
    }
    if (delim->prev != nullptr) {
        delim->prev->next = delim->next;
    }
}

// 1 + a posição do último espaço antes de `pos` (0 se nenhum), para ^…^ e ~…~.
static u32 md_last_space_before(Md_Inline *in, u32 pos)
{
    while (in->space_scan < pos) {
        if (md_is_space(in->data[in->space_scan])) {
            in->last_space = in->space_scan + 1;
        }
        in->space_scan++;
    }
    return in->last_space;
}

static void md_handle_delim(Md_Inline *in, u8 c)
{
    u32 start = in->pos;
    u32 n = 0;
    while (in->pos < in->len && in->data[in->pos] == c) {
        in->pos++;
        n++;
    }
    bool gfm = (in->p->options & MD_GFM) != 0;
    bool ext = (in->p->options & MD_EXTENSOES) != 0;
    bool delimiter = c == '*' || c == '_' || (c == '~' && ((ext && n == 1) || (gfm && n <= 2))) ||
                     (c == '=' && ext && n == 2) || (c == '^' && ext && n == 1);
    Md_Node *node = md_append_slice(in, start, in->pos);
    if (!delimiter) {
        return;
    }
    u32 before = md_codepoint_before(in->data, start);
    u32 after = md_codepoint_at(in->data, in->len, in->pos);
    bool before_space = md_is_unicode_space(before);
    bool after_space = md_is_unicode_space(after);
    bool before_punct = md_is_punct(before);
    bool after_punct = md_is_punct(after);
    bool left = !after_space && (!after_punct || before_space || before_punct);
    bool right = !before_space && (!before_punct || after_space || after_punct);
    bool can_open = left;
    bool can_close = right;
    // ^sobrescrito^ e ~subscrito~ seguem o pandoc: abrem antes de um não-espaço, fecham depois
    // de um não-espaço, e não podem ter espaço dentro (conferido em process_emphasis).
    bool tight = c == '^' || (c == '~' && ext && n == 1);
    if (tight) {
        can_open = !after_space;
        can_close = !before_space;
    } else if (c == '_') {
        can_open = left && (!right || before_punct);
        can_close = right && (!left || after_punct);
    }
    if (!can_open && !can_close) {
        return;
    }
    Md_Delim *delim = PUSH_STRUCT(in->scratch, Md_Delim);
    delim->node = node;
    delim->pos = start;
    delim->length = n;
    delim->ch = c;
    delim->can_open = can_open;
    delim->can_close = can_close;
    delim->tight = tight;
    if (tight) {
        delim->last_space = md_last_space_before(in, start);
    }
    delim->prev = in->last_delim;
    if (in->last_delim != nullptr) {
        in->last_delim->next = delim;
    }
    in->last_delim = delim;
}

static u32 md_bottom_index(const Md_Delim *delim)
{
    switch (delim->ch) {
    case '_':
        return 0 + (delim->can_open ? 3u : 0u) + delim->length % 3;
    case '*':
        return 6 + (delim->can_open ? 3u : 0u) + delim->length % 3;
    case '~':
        return delim->length == 2 ? 13u : 12u;
    case '=':
        return 14;
    default:
        return 15;
    }
}

// Junta opener e closer num nó (ênfase, forte, tachado, ...) com o que está entre eles e devolve
// o próximo closer a examinar.
static Md_Delim *md_insert_emph(Md_Inline *in, Md_Delim *opener, Md_Delim *closer)
{
    Md_Node *open_node = opener->node;
    Md_Node *close_node = closer->node;
    u32 open_chars = (u32) open_node->text.len;
    u32 close_chars = (u32) close_node->text.len;
    u32 use;
    Md_Node_Type type;
    switch (opener->ch) {
    case '*':
    case '_':
        use = open_chars >= 2 && close_chars >= 2 ? 2 : 1;
        type = use == 2 ? MD_STRONG : MD_EMPH;
        break;
    case '~':
        use = open_chars;
        type = open_chars == 2 || (in->p->options & MD_EXTENSOES) == 0 ? MD_STRIKE : MD_SUBSCRIPT;
        break;
    case '=':
        use = 2;
        type = MD_HIGHLIGHT;
        break;
    default:
        use = 1;
        type = MD_SUPERSCRIPT;
        break;
    }

    // Os delimitadores entre os dois já não servem.
    for (Md_Delim *delim = closer->prev; delim != nullptr && delim != opener;) {
        Md_Delim *prev = delim->prev;
        md_remove_delim(in, delim);
        delim = prev;
    }

    u32 height = 1;
    for (Md_Node *node = open_node->next; node != nullptr && node != close_node;
         node = node->next) {
        height = MAX(height, md_height(node) + 1);
    }
    u32 inner_begin = open_node->end - use;
    u32 inner_end = close_node->begin + use;
    open_node->text.len -= use;
    open_node->end -= use;
    close_node->text.data += use;
    close_node->text.len -= use;
    close_node->begin += use;
    if (height > MD_WRAP_MAX_HEIGHT) {
        // Fundo demais: os caracteres usados ficam como texto, no lugar.
        Md_Node *open_text = md_node_new(in->arena, MD_TEXT, inner_begin, open_node->end + use);
        open_text->text = str8(open_node->text.data + open_node->text.len, use);
        md_node_insert_after(open_node, open_text);
        Md_Node *close_text = md_node_new(in->arena, MD_TEXT, close_node->begin - use, inner_end);
        close_text->text = str8(close_node->text.data - use, use);
        md_node_insert_before(close_node, close_text);
    } else {
        Md_Node *wrap = md_inline_wrap(in, type, inner_begin, inner_end);
        ((Md_Wrap *) wrap)->height = height;
        if (open_node->next != close_node) {
            md_node_adopt_range(wrap, open_node->next, close_node->prev);
        }
        md_node_insert_after(open_node, wrap);
        md_note_height(in, height);
    }

    if (open_node->text.len == 0) {
        md_node_unlink(open_node);
        md_remove_delim(in, opener);
    }
    if (close_node->text.len == 0) {
        md_node_unlink(close_node);
        Md_Delim *next = closer->next;
        md_remove_delim(in, closer);
        return next;
    }
    return closer;
}

// Resolve as ênfases com delimitadores a partir da posição stack_bottom (spec, "process
// emphasis").
static void md_process_emphasis(Md_Inline *in, u32 stack_bottom)
{
    u32 openers_bottom[16];
    for (u32 i = 0; i < ARRAY_COUNT(openers_bottom); i++) {
        openers_bottom[i] = stack_bottom;
    }
    Md_Delim *closer = nullptr;
    for (Md_Delim *delim = in->last_delim; delim != nullptr && delim->pos >= stack_bottom;
         delim = delim->prev) {
        closer = delim;
    }
    while (closer != nullptr) {
        if (!closer->can_close) {
            closer = closer->next;
            continue;
        }
        u32 index = md_bottom_index(closer);
        Md_Delim *opener = closer->prev;
        bool found = false;
        while (opener != nullptr && opener->pos >= openers_bottom[index]) {
            if (opener->can_open && opener->ch == closer->ch) {
                if (closer->ch == '*' || closer->ch == '_') {
                    // A regra do múltiplo de 3 (spec, regras 9 e 10).
                    if (!(closer->can_open || opener->can_close) || closer->length % 3 == 0 ||
                        (opener->length + closer->length) % 3 != 0) {
                        found = true;
                        break;
                    }
                } else if (opener->length == closer->length) {
                    found = true;
                    break;
                }
            }
            opener = opener->prev;
        }
        if (found && closer->tight && closer->last_space > opener->pos + 1) {
            // Há espaço entre os dois: nem este nem um anterior servem para este closer.
            found = false;
        }
        Md_Delim *old_closer = closer;
        if (found) {
            closer = md_insert_emph(in, opener, closer);
        } else {
            closer = closer->next;
            openers_bottom[index] = old_closer->pos;
            if (!old_closer->can_open) {
                md_remove_delim(in, old_closer);
            }
        }
    }
    while (in->last_delim != nullptr && in->last_delim->pos >= stack_bottom) {
        md_remove_delim(in, in->last_delim);
    }
}

// ---- Colchetes, links e imagens ---------------------------------------------------------------

static void md_push_bracket(Md_Inline *in, bool image, Md_Node *node)
{
    Md_Bracket *bracket = PUSH_STRUCT(in->scratch, Md_Bracket);
    if (in->last_bracket != nullptr) {
        in->last_bracket->bracket_after = true;
    }
    bracket->image = image;
    bracket->active = true;
    bracket->node = node;
    bracket->pos = in->pos;
    bracket->prev = in->last_bracket;
    in->last_bracket = bracket;
}

static void md_pop_bracket(Md_Inline *in)
{
    Md_Bracket *bracket = in->last_bracket;
    in->last_bracket = bracket->prev;
    md_note_height(in, bracket->max_height);
}

// {.classe .classe} logo depois do ']' de um span (MD_EXTENSOES): `.marca` ou `.etiqueta` e um tom
// (`.info`, `.alerta`, `.erro`, `.certo`, `.suave`), no máximo um de cada, ao menos um. Devolve a
// posição depois do '}' (0 se o que vem não é uma lista válida, que fica texto).
static u32 md_scan_span_attrs(const u8 *d, u32 len, u32 i, Md_Span_Attrs *span)
{
    static const Str8 tones[MD_TONE_COUNT] = {
        {0}, MD_LIT("info"), MD_LIT("alerta"), MD_LIT("erro"), MD_LIT("certo"), MD_LIT("suave"),
    };
    if (i >= len || d[i] != '{') {
        return 0;
    }
    Md_Span_Attrs out = {0};
    bool any = false;
    i++;
    for (;;) {
        while (i < len && md_is_space_or_tab(d[i])) {
            i++;
        }
        if (i < len && d[i] == '}') {
            if (!any) {
                return 0;
            }
            *span = out;
            return i + 1;
        }
        if (i >= len || d[i] != '.') {
            return 0;
        }
        u32 start = ++i;
        while (i < len && (md_is_alpha(d[i]) || d[i] == '-')) {
            i++;
        }
        Str8 name = str8(d + start, i - start);
        if (str8_equal(name, S8("marca")) && !out.mark && !out.tag) {
            out.mark = true;
        } else if (str8_equal(name, S8("etiqueta")) && !out.mark && !out.tag) {
            out.tag = true;
        } else {
            Md_Tone tone = MD_TONE_NONE;
            for (u32 k = 1; k < MD_TONE_COUNT; k++) {
                if (str8_equal(name, tones[k])) {
                    tone = (Md_Tone) k;
                }
            }
            if (tone == MD_TONE_NONE || out.tone != MD_TONE_NONE) {
                return 0;
            }
            out.tone = tone;
        }
        any = true;
        if (i >= len || (d[i] != '}' && !md_is_space_or_tab(d[i]))) {
            return 0;
        }
    }
}

// {largura=60% altura=200 alinhar=centro} logo depois de uma imagem (MD_EXTENSOES). Devolve a
// posição depois do '}' (0 se o que vem não é uma lista de atributos válida, que fica texto).
static u32 md_scan_image_attrs(const u8 *d, u32 len, u32 i, Md_Image_Attrs *attrs)
{
    if (i >= len || d[i] != '{') {
        return 0;
    }
    Md_Image_Attrs out = {0};
    i++;
    for (;;) {
        while (i < len && md_is_space_or_tab(d[i])) {
            i++;
        }
        if (i < len && d[i] == '}') {
            *attrs = out;
            return i + 1;
        }
        u32 key = i;
        while (i < len && md_is_alpha(d[i])) {
            i++;
        }
        Str8 name = str8(d + key, i - key);
        if (i >= len || d[i] != '=') {
            return 0;
        }
        i++;
        u32 value = i;
        while (i < len && (md_is_alnum(d[i]) || d[i] == '%')) {
            i++;
        }
        Str8 v = str8(d + value, i - value);
        if (str8_equal(name, S8("alinhar"))) {
            if (str8_equal(v, S8("esquerda"))) {
                out.align = MD_ALIGN_LEFT;
            } else if (str8_equal(v, S8("centro"))) {
                out.align = MD_ALIGN_CENTER;
            } else if (str8_equal(v, S8("direita"))) {
                out.align = MD_ALIGN_RIGHT;
            } else {
                return 0;
            }
            continue;
        }
        Md_Size *size = str8_equal(name, S8("largura"))  ? &out.width
                        : str8_equal(name, S8("altura")) ? &out.height
                                                         : nullptr;
        if (size == nullptr) {
            return 0;
        }
        u32 k = 0;
        u32 number = 0;
        while (k < v.len && md_is_digit(v.data[k]) && number < 100000) {
            number = number * 10 + (v.data[k] - '0');
            k++;
        }
        Str8 unit = str8_skip(v, k);
        if (k == 0 || number == 0 || number >= 100000) {
            return 0;
        }
        if (str8_equal(unit, S8("%"))) {
            if (number > 100) {
                return 0;
            }
            *size = (Md_Size) {number, MD_UNIT_PERCENT};
        } else if (unit.len == 0 || str8_equal(unit, S8("px"))) {
            *size = (Md_Size) {number, MD_UNIT_PX};
        } else {
            return 0;
        }
        if (i >= len || (d[i] != '}' && !md_is_space_or_tab(d[i]))) {
            return 0;
        }
    }
}

static void md_handle_close_bracket(Md_Inline *in)
{
    u32 close_pos = in->pos;
    in->pos++;
    u32 initial_pos = in->pos;
    Md_Bracket *opener = in->last_bracket;
    if (opener == nullptr) {
        md_append_slice(in, close_pos, in->pos);
        return;
    }
    bool image = opener->image;
    const u8 *d = in->data;
    u32 len = in->len;
    // Span (dialeto): [texto]{.classe}, que pode ter links dentro (a abertura dele pode ter ficado
    // inativa por um link de dentro).
    Md_Span_Attrs span = {0};
    u32 span_end = !image && (in->p->options & MD_EXTENSOES) != 0
                       ? md_scan_span_attrs(d, len, in->pos, &span)
                       : 0;
    if (!opener->active && span_end == 0) {
        md_pop_bracket(in);
        md_append_slice(in, close_pos, in->pos);
        return;
    }
    Str8 url = {0};
    Str8 title = {0};
    bool matched = span_end != 0;
    if (matched) {
        in->pos = span_end;
    }

    // Link inline: [texto](destino "título")
    if (!matched && in->pos < len && d[in->pos] == '(') {
        u32 start = md_skip_spacechars(d, len, in->pos + 1);
        Str8 dest;
        i64 n = md_scan_link_destination(d, len, start, &dest);
        if (n >= 0) {
            u32 end_url = start + (u32) n;
            u32 start_title = md_skip_spacechars(d, len, end_url);
            u32 end_title = start_title == end_url
                                ? start_title
                                : start_title + md_scan_link_title(d, len, start_title);
            u32 end_all = md_skip_spacechars(d, len, end_title);
            if (end_all < len && d[end_all] == ')') {
                in->pos = end_all + 1;
                url = md_clean_url(in->arena, dest);
                title = md_clean_title(in->arena, str8(d + start_title, end_title - start_title));
                matched = true;
            }
        }
    }

    // Link por referência: [texto][rótulo], [texto][] ou [texto].
    if (!matched) {
        Str8 label = {0};
        u32 after = md_scan_link_label(d, len, initial_pos, &label);
        bool found_label = after != 0;
        if (found_label) {
            in->pos = after;
        }
        if ((!found_label || md_label_is_blank(label)) && !opener->bracket_after) {
            label = str8(d + opener->pos, close_pos - opener->pos);
            found_label = true;
            in->pos = after != 0 ? after : initial_pos;
        }
        Md_Ref *ref = nullptr;
        if (found_label && !md_label_is_blank(label) && md_label_fits(label)) {
            TempArena scratch = scratch_begin(&in->arena, 1);
            Str8 key = md_normalize_label(scratch.arena, label);
            ref = key.len > 0 ? md_map_find(&in->p->refs, key) : nullptr;
            scratch_end(scratch);
        }
        if (ref != nullptr) {
            url = ref->url;
            title = ref->title;
            matched = true;
        } else {
            in->pos = initial_pos;
        }
    }

    if (!matched) {
        // Nota de rodapé (GFM): [^rótulo] com uma definição.
        if ((in->p->options & MD_GFM) != 0 && !image && close_pos > opener->pos + 1 &&
            d[opener->pos] == '^' && in->p->notes.count > 0) {
            TempArena scratch = scratch_begin(&in->arena, 1);
            Str8 key = md_normalize_label(scratch.arena,
                                          str8(d + opener->pos + 1, close_pos - opener->pos - 1));
            Md_Ref *note = key.len > 0 ? md_map_find(&in->p->notes, key) : nullptr;
            scratch_end(scratch);
            if (note != nullptr) {
                // O que foi lido do rótulo some: nós e delimitadores.
                while (in->last_delim != nullptr && in->last_delim->pos >= opener->pos) {
                    md_remove_delim(in, in->last_delim);
                }
                while (opener->node->next != nullptr) {
                    md_node_unlink(opener->node->next);
                }
                Md_Node *ref_node = md_node_new(in->arena, MD_FOOTNOTE_REF, opener->node->begin,
                                                md_content_source(in->content, initial_pos));
                ref_node->footnote_ref.def = note->def;
                md_node_insert_before(opener->node, ref_node);
                md_node_unlink(opener->node);
                in->pos = initial_pos;
                in->last_bracket = opener->prev;
                md_note_height(in, 1);
                return;
            }
        }
        md_pop_bracket(in);
        in->pos = initial_pos;
        md_append_slice(in, close_pos, initial_pos);
        return;
    }

    // As ênfases de dentro primeiro (o cmark faz depois de mover os nós; o resultado é o mesmo),
    // para saber a altura do link.
    md_process_emphasis(in, opener->pos);
    u32 height = opener->max_height + 1;
    Md_Image_Attrs attrs = {0};
    if (image && (in->p->options & MD_EXTENSOES) != 0) {
        u32 after = md_scan_image_attrs(d, len, in->pos, &attrs);
        if (after != 0) {
            in->pos = after;
        }
    }
    if (height > MD_WRAP_MAX_HEIGHT) {
        md_pop_bracket(in);
        in->pos = initial_pos;
        md_append_slice(in, close_pos, initial_pos);
        return;
    }
    Md_Node_Type type = span_end != 0 ? MD_SPAN : (image ? MD_IMAGE : MD_LINK);
    Md_Node *link =
        md_inline_wrap(in, type, opener->node->begin, md_content_source(in->content, in->pos));
    ((Md_Wrap *) link)->height = height;
    if (type == MD_SPAN) {
        link->span = span;
    } else {
        link->link.url = url;
        link->link.title = title;
        link->link.attrs = attrs;
    }
    md_node_insert_before(opener->node, link);
    if (opener->node->next != nullptr) {
        md_node_adopt_range(link, opener->node->next, in->container->last);
    }
    md_node_unlink(opener->node);
    in->last_bracket = opener->prev;
    md_note_height(in, height);

    // Links não aninham: as aberturas de link anteriores ficam inativas (um span não é link).
    if (type == MD_LINK) {
        for (Md_Bracket *b = in->last_bracket; b != nullptr; b = b->prev) {
            if (!b->image) {
                if (!b->active) {
                    break;
                }
                b->active = false;
            }
        }
    }
}

// ---- Crases -----------------------------------------------------------------------------------

// Procura, a partir de in->pos, uma sequência de exatamente `n` crases; devolve a posição depois
// dela (0 se não há).
static u32 md_scan_closing_backticks(Md_Inline *in, u32 n)
{
    if (in->backticks == nullptr) {
        in->backticks = PUSH_ARRAY(in->scratch, u32, in->len + 1);
    }
    if (in->backticks_scanned && in->backticks[n] <= in->pos) {
        return 0;
    }
    u32 i = in->pos;
    while (i < in->len) {
        const u8 *tick = memchr(in->data + i, '`', in->len - i);
        if (tick == nullptr) {
            break;
        }
        i = (u32) (tick - in->data);
        u32 run = i;
        while (i < in->len && in->data[i] == '`') {
            i++;
        }
        u32 count = i - run;
        in->backticks[count] = run;
        if (count == n) {
            return i;
        }
    }
    in->backticks_scanned = true;
    return 0;
}

static void md_handle_backticks(Md_Inline *in)
{
    u32 start = in->pos;
    while (in->pos < in->len && in->data[in->pos] == '`') {
        in->pos++;
    }
    u32 n = in->pos - start;
    u32 end = md_scan_closing_backticks(in, n);
    if (end == 0) {
        md_append_slice(in, start, in->pos);
        return;
    }
    // Fins de linha viram espaço; um espaço de cada ponta sai se as duas têm e nem tudo é espaço.
    u32 content_begin = in->pos;
    u32 content_end = end - n;
    u32 size = content_end - content_begin;
    u8 *text = PUSH_ARRAY_NO_ZERO(in->arena, u8, MAX(size, 1u));
    bool nonspace = false;
    for (u32 i = 0; i < size; i++) {
        u8 c = in->data[content_begin + i];
        text[i] = c == '\n' ? ' ' : c;
        nonspace = nonspace || text[i] != ' ';
    }
    Str8 code = str8(text, size);
    if (nonspace && size >= 2 && text[0] == ' ' && text[size - 1] == ' ') {
        code = str8(text + 1, size - 2);
    }
    Md_Node *node = md_inline_node(in, MD_CODE, start, end);
    node->text = code;
    md_inline_append(in, node);
    in->pos = end;
}

// ---- Matemática (MD_EXTENSOES) ----------------------------------------------------------------
//
// Regras do pandoc (tex_math_dollars), que o KaTeX e o MarkText também seguem: $…$ abre com um
// não-espaço logo depois do '$' e fecha num '$' com um não-espaço logo antes e sem dígito logo
// depois ("R$ 5,00 e R$ 10,00" e "$20 e $30" ficam texto); \$ é um cifrão literal. $$…$$ é
// matemática "display" dentro do texto. O conteúdo é cru, como num code span.

// Dentro da fórmula a barra escapa o caractere seguinte (como no pandoc): o '$' depois de um número
// ímpar de barras está escapado; depois de um par ("\\$"), as barras é que se escapam e ele fecha.
// A sequência de barras para no '$' que abriu, então o fechamento não depende de onde ela começa.
static bool md_is_math_closer(const Md_Inline *in, u32 i)
{
    const u8 *d = in->data;
    u32 slashes = 0;
    while (slashes < i && d[i - 1 - slashes] == '\\') {
        slashes++;
    }
    return !md_is_space(d[i - 1]) && slashes % 2 == 0 &&
           (i + 1 >= in->len || !md_is_digit(d[i + 1]));
}

static bool md_handle_math(Md_Inline *in)
{
    const u8 *d = in->data;
    u32 start = in->pos;
    if (start + 1 < in->len && d[start + 1] == '$') {
        // $$…$$ (sem fechamento até o fim, os seguintes nem procuram).
        if ((in->flags & MD_SKIP_DISPLAY_MATH) != 0) {
            return false;
        }
        u32 end = md_find(d, in->len, start + 2, "$$");
        if (end == in->len) {
            in->flags |= MD_SKIP_DISPLAY_MATH;
            return false;
        }
        if (end == start + 2) {
            return false;
        }
        Md_Node *node = md_inline_node(in, MD_MATH, start, end + 2);
        node->text = str8_trim(str8(d + start + 2, end - start - 2));
        node->math.display = true;
        md_inline_append(in, node);
        in->pos = end + 2;
        return true;
    }
    if (start + 1 >= in->len || md_is_space(d[start + 1])) {
        return false;
    }
    // Se o fechamento válido não depende da abertura, o primeiro a partir de start + 2 já achado
    // (math_closer, procurado desde math_from) serve enquanto start + 2 não passa dele; as
    // aberturas só andam para a frente, então cada trecho é lido uma vez.
    u32 from = start + 2;
    if (!in->math_known || from > in->math_closer) {
        u32 i = MAX(from, in->math_known ? in->math_closer + 1 : from);
        while (i < in->len) {
            const u8 *dollar = memchr(d + i, '$', in->len - i);
            if (dollar == nullptr) {
                i = in->len;
                break;
            }
            i = (u32) (dollar - d);
            if (md_is_math_closer(in, i)) {
                break;
            }
            i++;
        }
        in->math_closer = i;
        in->math_known = true;
    }
    u32 closer = in->math_closer;
    if (closer >= in->len) {
        return false;
    }
    Md_Node *node = md_inline_node(in, MD_MATH, start, closer + 1);
    node->text = str8(d + start + 1, closer - start - 1);
    md_inline_append(in, node);
    in->pos = closer + 1;
    return true;
}

// ---- Lacunas (MD_EXTENSOES) -------------------------------------------------------------------
//
// {{resposta}} e {{resposta::dica}}: texto cru (sem ênfase, link nem escape, como num code span),
// partido no primeiro "::", sem os espaços das pontas e com os de dentro (fins de linha inclusive)
// juntos num só. Fecha no primeiro "}}" depois da abertura; sem resposta ("{{}}", "{{::dica}}")
// ou sem fechamento, é texto.

// `text` sem os espaços das pontas e com cada sequência de espaços virando um (na arena; o mesmo
// texto se não há o que juntar).
static Str8 md_cloze_text(Arena *arena, Str8 text)
{
    text = str8_trim(text);
    bool plain = true;
    for (u64 i = 0; i < text.len && plain; i++) {
        plain =
            !md_is_space(text.data[i]) || (text.data[i] == ' ' && !md_is_space(text.data[i + 1]));
    }
    if (plain) {
        return text;
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, text.len);
    u64 len = 0;
    for (u64 i = 0; i < text.len; i++) {
        if (!md_is_space(text.data[i])) {
            out[len++] = text.data[i];
        } else if (out[len - 1] != ' ') {
            out[len++] = ' ';
        }
    }
    return str8(out, len);
}

static bool md_handle_cloze(Md_Inline *in)
{
    const u8 *d = in->data;
    u32 start = in->pos;
    if (start + 1 >= in->len || d[start + 1] != '{' || (in->flags & MD_SKIP_CLOZE) != 0) {
        return false;
    }
    // O primeiro "}}" desde start + 2. As aberturas só andam para a frente: o já achado serve
    // enquanto não ficou para trás, e sem nenhum até o fim as seguintes nem procuram.
    u32 from = start + 2;
    if (!in->cloze_known || in->cloze_closer < from) {
        u32 end = md_find(d, in->len, from, "}}");
        if (end == in->len) {
            in->flags |= MD_SKIP_CLOZE;
            return false;
        }
        in->cloze_closer = end;
        in->cloze_known = true;
    }
    u32 closer = in->cloze_closer;
    Str8 content = str8(d + from, closer - from);
    Str8 answer = content;
    Str8 hint = {0};
    u32 split = md_find(content.data, (u32) content.len, 0, "::");
    if (split < content.len) {
        answer = str8_prefix(content, split);
        hint = str8_skip(content, split + 2u);
    }
    answer = md_cloze_text(in->arena, answer);
    if (answer.len == 0) {
        return false;
    }
    Md_Node *node = md_inline_node(in, MD_CLOZE, start, closer + 2);
    node->text = answer;
    node->cloze.hint = md_cloze_text(in->arena, hint);
    md_inline_append(in, node);
    in->pos = closer + 2;
    return true;
}

// ---- Autolinks estendidos do GFM (www., http://, https://, ftp://) ----------------------------
//
// Como o cmark-gfm (extensions/autolink.c), de quem vêm os exemplos de teste.

// O cmark-gfm usa a pontuação do Unicode sem os símbolos (só P*): "🍄" serve num domínio.
static bool md_is_host_char(const u8 *d, u32 len, u32 i)
{
    u32 cp = utf8_decode(d + i, len - i).codepoint;
    bool punct = cp < 0x80 ? md_is_ascii_punct(cp) && !md_is_ascii_symbol(cp)
                           : md_range_contains(md_punctuation_p_table,
                                               (u32) ARRAY_COUNT(md_punctuation_p_table), cp);
    return !md_is_unicode_space(cp) && !punct;
}

// Tamanho do domínio em d[0..size) (0 se não serve): sem '_' nos dois últimos segmentos e, se
// !allow_short, com pelo menos um ponto.
static u32 md_check_domain(const u8 *d, u32 size, bool allow_short)
{
    u32 i = 1;
    u32 dots = 0;
    u32 underscore_last = 0;
    u32 underscore_current = 0;
    for (; size >= 2 && i < size - 1; i++) {
        if (d[i] == '\\' && i < size - 2) {
            i++;
        }
        if (d[i] == '_') {
            underscore_current++;
        } else if (d[i] == '.') {
            underscore_last = underscore_current;
            underscore_current = 0;
            dots++;
        } else if (!md_is_host_char(d, size, i) && d[i] != '-') {
            break;
        }
    }
    if ((underscore_last > 0 || underscore_current > 0) && dots <= 10) {
        return 0;
    }
    if (allow_short) {
        return i;
    }
    return dots > 0 ? i : 0;
}

// Tira do fim do link a pontuação que não é dele (spec do GFM, "extended autolink path
// validation").
static u32 md_autolink_delim(const u8 *d, u32 link_end)
{
    u32 opening = 0;
    u32 closing = 0;
    for (u32 i = 0; i < link_end; i++) {
        if (d[i] == '<') {
            link_end = i;
            break;
        }
        opening += d[i] == '(';
        closing += d[i] == ')';
    }
    while (link_end > 0) {
        u8 c = d[link_end - 1];
        if (c == ')') {
            if (closing <= opening) {
                return link_end;
            }
            closing--;
            link_end--;
        } else if (c == '?' || c == '!' || c == '.' || c == ',' || c == ':' || c == '*' ||
                   c == '_' || c == '~' || c == '\'' || c == '"') {
            link_end--;
        } else if (c == ';') {
            u32 k = link_end >= 2 ? link_end - 2 : 0;
            while (k > 0 && md_is_alpha(d[k])) {
                k--;
            }
            if (link_end >= 2 && k < link_end - 2 && d[k] == '&') {
                link_end = k;
            } else {
                link_end--;
            }
        } else {
            return link_end;
        }
    }
    return link_end;
}

static void md_append_autolink(Md_Inline *in, u32 begin, u32 end, Str8 url)
{
    Md_Node *link = md_inline_wrap(in, MD_LINK, md_content_source(in->content, begin),
                                   md_content_source(in->content, end));
    ((Md_Wrap *) link)->height = 2;
    link->link.url = url;
    Md_Node *text = md_inline_node(in, MD_TEXT, begin, end);
    text->text = str8(in->data + begin, end - begin);
    md_node_append(link, text);
    md_inline_append(in, link);
}

// "www." com fronteira antes (começo, espaço ou *_~( ). Devolve se consumiu.
static bool md_www_candidate(const Md_Inline *in, u32 i)
{
    const u8 *d = in->data;
    if (i + 4 > in->len || memcmp(d + i, "www.", 4) != 0) {
        return false;
    }
    return i == 0 || md_is_space(d[i - 1]) || d[i - 1] == '*' || d[i - 1] == '_' ||
           d[i - 1] == '~' || d[i - 1] == '(';
}

static bool md_handle_www(Md_Inline *in)
{
    if (in->last_bracket != nullptr || !md_www_candidate(in, in->pos)) {
        return false;
    }
    const u8 *d = in->data + in->pos;
    u32 size = in->len - in->pos;
    u32 end = md_check_domain(d, size, false);
    if (end == 0) {
        return false;
    }
    while (end < size && !md_is_space(d[end]) && d[end] != '<') {
        end++;
    }
    end = md_autolink_delim(d, end);
    if (end == 0) {
        return false;
    }
    Md_Buf url = {.arena = in->arena};
    md_buf_put(&url, (const u8 *) "http://", 7);
    md_buf_put(&url, d, end);
    md_append_autolink(in, in->pos, in->pos + end, md_buf_str(&url));
    in->pos += end;
    return true;
}

// "://" com o esquema (http, https, ftp) logo antes, no texto que acabou de ser lido.
static bool md_handle_url(Md_Inline *in)
{
    const u8 *d = in->data;
    u32 colon = in->pos;
    if (in->last_bracket != nullptr || colon + 3 > in->len || d[colon + 1] != '/' ||
        d[colon + 2] != '/') {
        return false;
    }
    Md_Node *prev = in->container->last;
    if (prev == nullptr || prev->type != MD_TEXT || prev->text.data + prev->text.len != d + colon) {
        return false;
    }
    u32 rewind = 0;
    while (rewind < prev->text.len && md_is_alpha(d[colon - rewind - 1])) {
        rewind++;
    }
    u32 start = colon - rewind;
    bool safe = false;
    static const char *const schemes[] = {"http://", "https://", "ftp://"};
    for (u32 s = 0; s < ARRAY_COUNT(schemes); s++) {
        u32 n = (u32) strlen(schemes[s]);
        if (in->len - start > n && rewind == n - 3) {
            bool same = true;
            for (u32 k = 0; k < n && same; k++) {
                same = md_lower(d[start + k]) == (u8) schemes[s][k];
            }
            if (same && md_is_host_char(d, in->len, start + n)) {
                safe = true;
            }
        }
    }
    if (!safe) {
        return false;
    }
    u32 size = in->len - colon;
    u32 domain = md_check_domain(d + colon + 3, size - 3, true);
    if (domain == 0) {
        return false;
    }
    u32 end = 3 + domain;
    while (end < size && !md_is_space(d[colon + end]) && d[colon + end] != '<') {
        end++;
    }
    end = md_autolink_delim(d + colon, end);
    if (end == 0) {
        return false;
    }
    // O esquema sai do texto anterior.
    prev->text.len -= rewind;
    prev->end = md_content_source(in->content, start);
    if (prev->text.len == 0) {
        md_node_unlink(prev);
    }
    md_append_autolink(in, start, colon + end, str8(d + start, colon + end - start));
    in->pos = colon + end;
    return true;
}

// ---- Os demais casos --------------------------------------------------------------------------

static void md_handle_newline(Md_Inline *in)
{
    u32 nl = in->pos;
    in->pos++;
    while (in->pos < in->len && md_is_space_or_tab(in->data[in->pos])) {
        in->pos++;
    }
    bool hard = nl >= 2 && in->data[nl - 1] == ' ' && in->data[nl - 2] == ' ';
    u32 begin = nl;
    if (hard) {
        while (begin > 0 && in->data[begin - 1] == ' ') {
            begin--;
        }
    }
    Md_Node *node = md_inline_node(in, hard ? MD_LINE_BREAK : MD_SOFT_BREAK, begin, nl + 1);
    md_inline_append(in, node);
}

static void md_handle_backslash(Md_Inline *in)
{
    u32 start = in->pos;
    in->pos++;
    if (in->pos < in->len && md_is_ascii_punct(in->data[in->pos])) {
        in->pos++;
        md_append_text(in, start, in->pos, str8(in->data + start + 1, 1));
    } else if (in->pos < in->len && in->data[in->pos] == '\n') {
        in->pos++;
        md_inline_append(in, md_inline_node(in, MD_LINE_BREAK, start, in->pos));
    } else {
        md_append_slice(in, start, in->pos);
    }
}

static void md_handle_entity(Md_Inline *in)
{
    u32 cp[2];
    u32 n = md_scan_entity(in->data + in->pos, in->len - in->pos, cp);
    if (n == 0) {
        md_append_slice(in, in->pos, in->pos + 1);
        in->pos++;
        return;
    }
    Md_Buf buf = {.arena = in->arena};
    md_buf_put_codepoint(&buf, cp[0]);
    if (cp[1] != 0) {
        md_buf_put_codepoint(&buf, cp[1]);
    }
    md_append_text(in, in->pos, in->pos + n, md_buf_str(&buf));
    in->pos += n;
}

// Caractere da parte local de um e-mail (spec, "email address"): [a-zA-Z0-9.!#$%&'*+/=?^_`{|}~-]
static bool md_is_email_local_char(u8 c)
{
    return md_is_alnum(c) ||
           (md_is_ascii_punct(c) && c != '"' && c != '(' && c != ')' && c != ',' && c != ':' &&
            c != ';' && c != '<' && c != '>' && c != '@' && c != '[' && c != '\\' && c != ']');
}

// Autolink <esquema:…> ou <e-mail>, ou HTML inline.
static void md_handle_pointy(Md_Inline *in)
{
    const u8 *d = in->data;
    u32 start = in->pos;
    u32 i = start + 1;
    // URI: esquema de 2 a 32 caracteres, ':' e nada de espaço, controle, < ou >.
    if (i < in->len && md_is_alpha(d[i])) {
        u32 j = i + 1;
        while (j < in->len && j - i < 32 &&
               (md_is_alnum(d[j]) || d[j] == '+' || d[j] == '.' || d[j] == '-')) {
            j++;
        }
        if (j - i >= 2 && j < in->len && d[j] == ':') {
            u32 k = j + 1;
            while (k < in->len && d[k] > 0x20 && d[k] != '<' && d[k] != '>' && d[k] != 0x7F) {
                k++;
            }
            if (k < in->len && d[k] == '>') {
                Str8 raw = str8(d + i, k - i);
                Md_Node *link = md_inline_wrap(in, MD_LINK, md_content_source(in->content, start),
                                               md_content_source(in->content, k + 1));
                ((Md_Wrap *) link)->height = 2;
                // Escapes não valem em autolinks; entidades valem.
                link->link.url = md_decode(in->arena, raw, false);
                Md_Node *text = md_inline_node(in, MD_TEXT, i, k);
                text->text = link->link.url;
                md_node_append(link, text);
                md_inline_append(in, link);
                in->pos = k + 1;
                return;
            }
        }
    }
    // E-mail (a regra do spec, a mesma do HTML5).
    {
        u32 j = i;
        while (j < in->len && md_is_email_local_char(d[j])) {
            j++;
        }
        if (j > i && j < in->len && d[j] == '@') {
            u32 k = j + 1;
            bool ok = true;
            for (;;) {
                u32 label = k;
                while (k < in->len && (md_is_alnum(d[k]) || d[k] == '-') && k - label < 63) {
                    k++;
                }
                if (k == label || d[label] == '-' || d[k - 1] == '-') {
                    ok = false;
                    break;
                }
                if (k < in->len && d[k] == '.') {
                    k++;
                    continue;
                }
                break;
            }
            if (ok && k < in->len && d[k] == '>') {
                Md_Buf url = {.arena = in->arena};
                md_buf_put(&url, (const u8 *) "mailto:", 7);
                md_buf_put(&url, d + i, k - i);
                Md_Node *link = md_inline_wrap(in, MD_LINK, md_content_source(in->content, start),
                                               md_content_source(in->content, k + 1));
                ((Md_Wrap *) link)->height = 2;
                link->link.url = md_buf_str(&url);
                Md_Node *text = md_inline_node(in, MD_TEXT, i, k);
                text->text = str8(d + i, k - i);
                md_node_append(link, text);
                md_inline_append(in, link);
                in->pos = k + 1;
                return;
            }
        }
    }
    u32 end = md_scan_inline_html(d, in->len, start, &in->flags);
    if (end != 0) {
        Md_Node *node = md_inline_node(in, MD_HTML_INLINE, start, end);
        node->text = str8(d + start, end - start);
        md_inline_append(in, node);
        in->pos = end;
        return;
    }
    md_append_slice(in, start, start + 1);
    in->pos++;
}

// A próxima posição a partir de i que pede atenção (um caractere especial).
static u32 md_find_special(const Md_Inline *in, u32 i)
{
    const u8 *d = in->data;
    while (i < in->len) {
        u8 c = d[i];
        if (in->special[c]) {
            if (c == 'w') {
                if (in->last_bracket == nullptr && md_www_candidate(in, i)) {
                    return i;
                }
            } else if (c == ':') {
                if (in->last_bracket == nullptr && i + 2 < in->len && d[i + 1] == '/' &&
                    d[i + 2] == '/') {
                    return i;
                }
            } else {
                return i;
            }
        }
        i++;
    }
    return i;
}

static void md_handle_text(Md_Inline *in)
{
    u32 start = in->pos;
    u32 end = md_find_special(in, start + 1);
    in->pos = end;
    // Antes de um fim de linha, o espaço do fim sai (vira parte da quebra).
    if (end < in->len && in->data[end] == '\n') {
        while (end > start && md_is_space(in->data[end - 1])) {
            end--;
        }
    }
    if (end > start) {
        md_append_slice(in, start, end);
    }
}

static void md_inline_step(Md_Inline *in)
{
    u8 c = in->data[in->pos];
    Md_Options options = in->p->options;
    switch (c) {
    case '\n':
        md_handle_newline(in);
        return;
    case '`':
        md_handle_backticks(in);
        return;
    case '\\':
        md_handle_backslash(in);
        return;
    case '&':
        md_handle_entity(in);
        return;
    case '<':
        md_handle_pointy(in);
        return;
    case '*':
    case '_':
        md_handle_delim(in, c);
        return;
    case '~':
        if ((options & (MD_GFM | MD_EXTENSOES)) != 0) {
            md_handle_delim(in, c);
            return;
        }
        break;
    case '=':
    case '^':
        if ((options & MD_EXTENSOES) != 0) {
            md_handle_delim(in, c);
            return;
        }
        break;
    case '$':
        if ((options & MD_EXTENSOES) != 0 && md_handle_math(in)) {
            return;
        }
        break;
    case '{':
        if ((options & MD_EXTENSOES) != 0 && md_handle_cloze(in)) {
            return;
        }
        break;
    case '[':
        in->pos++;
        md_push_bracket(in, false, md_append_slice(in, in->pos - 1, in->pos));
        return;
    case ']':
        md_handle_close_bracket(in);
        return;
    case '!':
        // Com MD_GFM, "![^" não abre imagem (é "!" e uma nota de rodapé, como no cmark-gfm).
        if (in->pos + 1 < in->len && in->data[in->pos + 1] == '[' &&
            !((options & MD_GFM) != 0 && in->pos + 2 < in->len && in->data[in->pos + 2] == '^')) {
            in->pos += 2;
            md_push_bracket(in, true, md_append_slice(in, in->pos - 2, in->pos));
            return;
        }
        break;
    case 'w':
        if ((options & MD_GFM) != 0 && md_handle_www(in)) {
            return;
        }
        break;
    case ':':
        if ((options & MD_GFM) != 0 && md_handle_url(in)) {
            return;
        }
        break;
    default:
        break;
    }
    md_handle_text(in);
}

// Analisa o conteúdo inline `content` como filhos de `container`.
static void md_parse_inline(Md_Parser *p, Md_Node *container, const Md_Content *content)
{
    TempArena scratch = scratch_begin(&p->arena, 1);
    Md_Inline in = {
        .p = p,
        .arena = p->arena,
        .scratch = scratch.arena,
        .content = content,
        .data = content->data,
        .len = content->len,
        .container = container,
    };
    // O espaço do fim não conta (nem para uma quebra forçada no fim do parágrafo).
    while (in.len > 0 && md_is_space(in.data[in.len - 1])) {
        in.len--;
    }
    const char *specials = "\n`\\&<*_[]!";
    for (const char *s = specials; *s != 0; s++) {
        in.special[(u8) *s] = true;
    }
    if ((p->options & (MD_GFM | MD_EXTENSOES)) != 0) {
        in.special['~'] = true;
    }
    if ((p->options & MD_GFM) != 0) {
        in.special['w'] = true;
        in.special[':'] = true;
    }
    if ((p->options & MD_EXTENSOES) != 0) {
        in.special['='] = true;
        in.special['^'] = true;
        in.special['$'] = true;
        in.special['{'] = true;
    }
    while (in.pos < in.len) {
        md_inline_step(&in);
    }
    md_process_emphasis(&in, 0);
    scratch_end(scratch);
}
