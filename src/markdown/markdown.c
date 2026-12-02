// markdown.c — implementação do módulo markdown (ver markdown.h).
//
// Organização:
//   - este arquivo: o texto de entrada (U+FFFD no inválido), caracteres e Unicode, entidades,
//     escapes, rótulos e o mapa de referências, nós da árvore, md_parse e o percurso;
//   - markdown_tabelas.c: tabelas geradas (pontuação e espaço Unicode, dobra de caixa,
//     entidades do HTML) por scripts/gerar_tabelas_markdown.py;
//   - markdown_inline.c: o conteúdo inline (ênfases pelo algoritmo de delimitadores do spec,
//     colchetes, crases, autolinks, HTML, entidades) e os autolinks estendidos do GFM;
//   - markdown_blocos.c: a estrutura de blocos, linha a linha, como no cmark (contêineres
//     abertos, continuação, blocos novos, linhas preguiçosas), com tabelas, rodapés e $$;
//   - markdown_extensoes.c: o que vem depois dos blocos e antes do inline (front matter,
//     chamadas, details, HTML seguro) e depois do inline (rodapés numerados, e-mails do GFM).
//
// A ordem é a do cmark: primeiro todas as linhas viram blocos (as definições de link são
// colhidas ao fechar cada parágrafo), depois o conteúdo inline de cada bloco folha é analisado,
// já com todas as definições conhecidas.

#include "markdown/markdown.h"

#include "markdown/markdown_tabelas.c"

#define MD_TAB_STOP    4
#define MD_CODE_INDENT 4
// Rótulo de link: até 999 caracteres (spec, "link label").
#define MD_MAX_LABEL 999
// Parênteses abertos num destino de link sem <>: o cmark limita a 32 para não ficar quadrático
// com "[a](b" repetido; o spec pede "pelo menos três níveis".
#define MD_MAX_LINK_PARENS 32

// Str8 de um literal para inicializar tabelas estáticas (S8 é um literal composto, que o GCC
// não aceita como constante).
#define MD_LIT(literal) {(const u8 *) ("" literal ""), sizeof(literal) - 1}

// ---- Caracteres ASCII -------------------------------------------------------------------------

static inline bool md_is_space_or_tab(u32 c) { return c == ' ' || c == '\t'; }
static inline bool md_is_line_end(u32 c) { return c == '\n' || c == '\r'; }
// Espaço ASCII do cmark (cmark_isspace): espaço, \t, \n, \v, \f, \r.
static inline bool md_is_space(u32 c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static inline bool md_is_digit(u32 c) { return c >= '0' && c <= '9'; }
static inline bool md_is_alpha(u32 c) { return (c | 0x20u) >= 'a' && (c | 0x20u) <= 'z'; }
static inline bool md_is_alnum(u32 c) { return md_is_alpha(c) || md_is_digit(c); }
static inline bool md_is_hex(u32 c)
{
    return md_is_digit(c) || ((c | 0x20u) >= 'a' && (c | 0x20u) <= 'f');
}
static inline u8 md_lower(u8 c) { return md_is_alpha(c) ? (u8) (c | 0x20u) : c; }

// Pontuação ASCII do spec: !"#$%&'()*+,-./:;<=>?@[\]^_`{|}~
static inline bool md_is_ascii_punct(u32 c)
{
    return (c >= '!' && c <= '/') || (c >= ':' && c <= '@') || (c >= '[' && c <= '`') ||
           (c >= '{' && c <= '~');
}

// Os símbolos ASCII (categoria S do Unicode): $+<=>^`|~
static inline bool md_is_ascii_symbol(u32 c)
{
    return c == '$' || c == '+' || c == '<' || c == '=' || c == '>' || c == '^' || c == '`' ||
           c == '|' || c == '~';
}

// ---- Unicode ----------------------------------------------------------------------------------

static bool md_range_contains(const Md_Range *table, u32 count, u32 cp)
{
    u32 lo = 0;
    u32 hi = count;
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        if (cp < table[mid].lo) {
            hi = mid;
        } else if (cp > table[mid].hi) {
            lo = mid + 1;
        } else {
            return true;
        }
    }
    return false;
}

// Pontuação Unicode do spec 0.31.2: categorias P* e S*.
static bool md_is_punct(u32 cp)
{
    if (cp < 0x80) {
        return md_is_ascii_punct(cp);
    }
    return md_range_contains(md_punctuation_table, (u32) ARRAY_COUNT(md_punctuation_table), cp);
}

// Espaço Unicode do spec: Zs, \t, \n, \f, \r.
static bool md_is_unicode_space(u32 cp)
{
    if (cp < 0x80) {
        return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\f' || cp == '\r';
    }
    return md_range_contains(md_space_table, (u32) ARRAY_COUNT(md_space_table), cp);
}

// O ponto de código que termina em data[pos - 1] (U+000A antes do começo: o início do texto conta
// como espaço nas regras de flanco).
static u32 md_codepoint_before(const u8 *data, u32 pos)
{
    if (pos == 0) {
        return '\n';
    }
    u32 start = pos - 1;
    while (start > 0 && pos - start < 4 && (data[start] & 0xC0u) == 0x80u) {
        start--;
    }
    UTF8Decode d = utf8_decode(data + start, pos - start);
    return start + d.size == pos ? d.codepoint : 0xFFFDu;
}

static u32 md_codepoint_at(const u8 *data, u32 len, u32 pos)
{
    if (pos >= len) {
        return '\n';
    }
    return utf8_decode(data + pos, len - pos).codepoint;
}

// ---- Texto em construção (na arena) -----------------------------------------------------------

typedef struct Md_Buf {
    Arena *arena;
    u8 *data;
    u32 len;
    u32 cap;
} Md_Buf;

static void md_buf_reserve(Md_Buf *buf, u32 extra)
{
    if (buf->len + extra <= buf->cap) {
        return;
    }
    u32 cap = MAX(buf->cap * 2, 64u);
    while (cap < buf->len + extra) {
        cap *= 2;
    }
    u8 *data = PUSH_ARRAY_NO_ZERO(buf->arena, u8, cap);
    if (buf->len > 0) {
        memcpy(data, buf->data, buf->len);
    }
    buf->data = data;
    buf->cap = cap;
}

static void md_buf_put(Md_Buf *buf, const u8 *data, u32 len)
{
    if (len == 0) {
        return;
    }
    md_buf_reserve(buf, len);
    memcpy(buf->data + buf->len, data, len);
    buf->len += len;
}

static void md_buf_putc(Md_Buf *buf, u8 c)
{
    md_buf_reserve(buf, 1);
    buf->data[buf->len++] = c;
}

static void md_buf_put_codepoint(Md_Buf *buf, u32 cp)
{
    u8 tmp[4];
    md_buf_put(buf, tmp, utf8_encode(cp, tmp));
}

static Str8 md_buf_str(const Md_Buf *buf) { return str8(buf->data, buf->len); }

// ---- Entidades e escapes ----------------------------------------------------------------------

// Referência de entidade ou numérica em data[0..len), que começa em '&'. Devolve os bytes
// consumidos (0 se não é uma referência válida) e os pontos de código em cp (cp[1] pode ser 0).
static u32 md_scan_entity(const u8 *data, u32 len, u32 cp[2])
{
    if (len < 3 || data[0] != '&') {
        return 0;
    }
    cp[1] = 0;
    if (data[1] == '#') {
        u32 i = 2;
        u32 value = 0;
        u32 digits = 0;
        if (i < len && (data[i] == 'x' || data[i] == 'X')) {
            i++;
            while (i < len && md_is_hex(data[i]) && digits < 6) {
                u32 c = data[i];
                value = value * 16 + (md_is_digit(c) ? c - '0' : (c | 0x20u) - 'a' + 10);
                i++;
                digits++;
            }
        } else {
            while (i < len && md_is_digit(data[i]) && digits < 7) {
                value = value * 10 + (data[i] - '0');
                i++;
                digits++;
            }
        }
        if (digits == 0 || i >= len || data[i] != ';') {
            return 0;
        }
        // O spec: 0 e os inválidos viram U+FFFD.
        bool invalid =
            value == 0 || value > UTF8_MAX_CODEPOINT || (value >= 0xD800 && value <= 0xDFFF);
        cp[0] = invalid ? UTF8_REPLACEMENT_CHAR : value;
        return i + 1;
    }
    u32 i = 1;
    while (i < len && md_is_alnum(data[i]) && i <= 32) {
        i++;
    }
    if (i == 1 || i >= len || data[i] != ';') {
        return 0;
    }
    Str8 name = str8(data + 1, i - 1);
    u32 lo = 0;
    u32 hi = (u32) ARRAY_COUNT(md_entity_table);
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        const Md_Entity *entity = &md_entity_table[mid];
        Str8 key = str8((const u8 *) md_entity_names[entity->block] + entity->start, entity->len);
        u64 common = MIN(key.len, name.len);
        int order = memcmp(name.data, key.data, common);
        if (order == 0) {
            order = name.len < key.len ? -1 : (name.len > key.len ? 1 : 0);
        }
        if (order < 0) {
            hi = mid;
        } else if (order > 0) {
            lo = mid + 1;
        } else {
            cp[0] = md_entity_table[mid].cp[0];
            cp[1] = md_entity_table[mid].cp[1];
            return i + 1;
        }
    }
    return 0;
}

// Resolve referências de entidade e, com `escapes`, os escapes de pontuação ASCII. Sem nada a
// resolver, devolve a própria fatia (sem copiar).
static Str8 md_decode(Arena *arena, Str8 s, bool escapes)
{
    u32 len = (u32) s.len;
    u32 i = 0;
    while (i < len && !(escapes && s.data[i] == '\\') && s.data[i] != '&') {
        i++;
    }
    if (i == len) {
        return s;
    }
    Md_Buf buf = {.arena = arena};
    md_buf_reserve(&buf, len);
    md_buf_put(&buf, s.data, i);
    while (i < len) {
        u8 c = s.data[i];
        if (escapes && c == '\\' && i + 1 < len && md_is_ascii_punct(s.data[i + 1])) {
            md_buf_putc(&buf, s.data[i + 1]);
            i += 2;
        } else if (c == '&') {
            u32 cp[2];
            u32 n = md_scan_entity(s.data + i, len - i, cp);
            if (n > 0) {
                md_buf_put_codepoint(&buf, cp[0]);
                if (cp[1] != 0) {
                    md_buf_put_codepoint(&buf, cp[1]);
                }
                i += n;
            } else {
                md_buf_putc(&buf, c);
                i++;
            }
        } else {
            md_buf_putc(&buf, c);
            i++;
        }
    }
    return md_buf_str(&buf);
}

static Str8 md_unescape(Arena *arena, Str8 s) { return md_decode(arena, s, true); }

// ---- Rótulos e o mapa de referências ----------------------------------------------------------

static const Md_Case_Fold *md_fold_lookup(u32 cp)
{
    u32 lo = 0;
    u32 hi = (u32) ARRAY_COUNT(md_fold_table);
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        if (cp < md_fold_table[mid].code) {
            hi = mid;
        } else if (cp > md_fold_table[mid].code) {
            lo = mid + 1;
        } else {
            return &md_fold_table[mid];
        }
    }
    return nullptr;
}

// Espaço de rótulo (spec, "matches"): espaço, tab e fim de linha; o Unicode (NBSP) não conta.
static inline bool md_is_label_space(u32 c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// A forma de comparar rótulos (spec, "matches"): dobra de caixa Unicode, espaço nas pontas
// removido e cada sequência de espaços internos trocada por um espaço só.
static Str8 md_normalize_label(Arena *arena, Str8 s)
{
    Md_Buf buf = {.arena = arena};
    md_buf_reserve(&buf, (u32) s.len + 8);
    bool pending_space = false;
    u32 i = 0;
    u32 len = (u32) s.len;
    while (i < len) {
        u8 c = s.data[i];
        if (c < 0x80) {
            i++;
            if (md_is_label_space(c)) {
                pending_space = buf.len > 0;
                continue;
            }
            if (pending_space) {
                md_buf_putc(&buf, ' ');
                pending_space = false;
            }
            md_buf_putc(&buf, md_lower(c));
            continue;
        }
        UTF8Decode d = utf8_decode(s.data + i, len - i);
        i += d.size;
        if (pending_space) {
            md_buf_putc(&buf, ' ');
            pending_space = false;
        }
        const Md_Case_Fold *fold = md_fold_lookup(d.codepoint);
        if (fold == nullptr) {
            md_buf_put_codepoint(&buf, d.codepoint);
        } else {
            for (u32 k = 0; k < 3 && fold->to[k] != 0; k++) {
                md_buf_put_codepoint(&buf, fold->to[k]);
            }
        }
    }
    return md_buf_str(&buf);
}

typedef struct Md_Ref Md_Ref;
struct Md_Ref {
    Md_Ref *next; // no mesmo balde
    Str8 key;     // rótulo normalizado
    u64 hash;
    Str8 url;
    Str8 title;
    Md_Node *def; // nos rodapés: a MD_FOOTNOTE_DEF
};

typedef struct Md_Map {
    Md_Ref **buckets;
    u32 capacity; // potência de 2
    u32 count;
} Md_Map;

static Md_Ref *md_map_find(const Md_Map *map, Str8 key)
{
    if (map->count == 0) {
        return nullptr;
    }
    u64 hash = hash_str8(key, 0x6D61726Bu);
    for (Md_Ref *ref = map->buckets[hash & (map->capacity - 1)]; ref != nullptr; ref = ref->next) {
        if (ref->hash == hash && str8_equal(ref->key, key)) {
            return ref;
        }
    }
    return nullptr;
}

// Insere o rótulo (já normalizado) se ele ainda não existe: a primeira definição vale (spec).
// Devolve a entrada nova, ou nullptr se o rótulo já estava lá.
static Md_Ref *md_map_insert(Arena *arena, Md_Map *map, Str8 key)
{
    if (md_map_find(map, key) != nullptr) {
        return nullptr;
    }
    if (map->count * 2 >= map->capacity) {
        u32 capacity = map->capacity == 0 ? 16 : map->capacity * 2;
        Md_Ref **buckets = PUSH_ARRAY(arena, Md_Ref *, capacity);
        for (u32 b = 0; b < map->capacity; b++) {
            Md_Ref *ref = map->buckets[b];
            while (ref != nullptr) {
                Md_Ref *next = ref->next;
                u64 slot = ref->hash & (capacity - 1);
                ref->next = buckets[slot];
                buckets[slot] = ref;
                ref = next;
            }
        }
        map->buckets = buckets;
        map->capacity = capacity;
    }
    Md_Ref *ref = PUSH_STRUCT(arena, Md_Ref);
    ref->key = key;
    ref->hash = hash_str8(key, 0x6D61726Bu);
    u64 slot = ref->hash & (map->capacity - 1);
    ref->next = map->buckets[slot];
    map->buckets[slot] = ref;
    map->count++;
    return ref;
}

// ---- Nós --------------------------------------------------------------------------------------

static Md_Node *md_node_new(Arena *arena, Md_Node_Type type, u32 begin, u32 end)
{
    Md_Node *node = PUSH_STRUCT(arena, Md_Node);
    node->type = type;
    node->begin = begin;
    node->end = end;
    return node;
}

static void md_node_append(Md_Node *parent, Md_Node *child)
{
    child->parent = parent;
    child->next = nullptr;
    child->prev = parent->last;
    if (parent->last != nullptr) {
        parent->last->next = child;
    } else {
        parent->first = child;
    }
    parent->last = child;
}

static void md_node_unlink(Md_Node *node)
{
    Md_Node *parent = node->parent;
    if (node->prev != nullptr) {
        node->prev->next = node->next;
    } else if (parent != nullptr) {
        parent->first = node->next;
    }
    if (node->next != nullptr) {
        node->next->prev = node->prev;
    } else if (parent != nullptr) {
        parent->last = node->prev;
    }
    node->parent = nullptr;
    node->prev = nullptr;
    node->next = nullptr;
}

static void md_node_insert_after(Md_Node *sibling, Md_Node *node)
{
    Md_Node *parent = sibling->parent;
    node->parent = parent;
    node->prev = sibling;
    node->next = sibling->next;
    if (sibling->next != nullptr) {
        sibling->next->prev = node;
    } else if (parent != nullptr) {
        parent->last = node;
    }
    sibling->next = node;
}

static void md_node_insert_before(Md_Node *sibling, Md_Node *node)
{
    Md_Node *parent = sibling->parent;
    node->parent = parent;
    node->next = sibling;
    node->prev = sibling->prev;
    if (sibling->prev != nullptr) {
        sibling->prev->next = node;
    } else if (parent != nullptr) {
        parent->first = node;
    }
    sibling->prev = node;
}

// Move os irmãos de `first` até `last` (inclusive) para dentro de `parent` (que ainda não está
// na árvore ou está antes de `first`), no fim dos filhos dele.
static void md_node_adopt_range(Md_Node *parent, Md_Node *first, Md_Node *last)
{
    Md_Node *node = first;
    while (node != nullptr) {
        Md_Node *next = node->next;
        bool done = node == last;
        md_node_unlink(node);
        md_node_append(parent, node);
        if (done) {
            break;
        }
        node = next;
    }
}

// ---- Conteúdo de um bloco folha para o inline -------------------------------------------------
//
// O texto de um bloco folha não é contíguo na origem (as linhas de uma citação têm "> " entre
// elas), então o inline trabalha numa cópia contígua, com âncoras que levam cada pedaço de volta
// à origem: o byte b da cópia vem de src + (b − anchor.buf), onde anchor é a última âncora com
// anchor.buf ≤ b.

typedef struct Md_Anchor {
    u32 buf;
    u32 src;
} Md_Anchor;

typedef struct Md_Content {
    const u8 *data;
    u32 len;
    Md_Anchor *anchors;
    u32 anchor_count;
} Md_Content;

static u32 md_content_source(const Md_Content *content, u32 b)
{
    u32 lo = 0;
    u32 hi = content->anchor_count;
    // A última âncora com buf ≤ b (a primeira sempre tem buf 0).
    while (hi - lo > 1) {
        u32 mid = lo + (hi - lo) / 2;
        if (content->anchors[mid].buf <= b) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    const Md_Anchor *anchor = &content->anchors[lo];
    return anchor->src + (b - anchor->buf);
}

// ---- Estado do parser -------------------------------------------------------------------------

// Uma linha (ou o pedaço dela) que pertence a um bloco folha.
typedef struct Md_Line Md_Line;
struct Md_Line {
    Md_Line *next;
    u32 begin; // [begin, end) na origem, sem o fim de linha
    u32 end;
    u8 pad; // espaços antes (o resto de um tab consumido pela metade)
};

// Um bloco durante a análise. O nó público é o primeiro membro: Md_Block * e Md_Node * são o
// mesmo endereço para os nós de bloco (e só para eles: os inline são Md_Node puros).
typedef struct Md_Block {
    Md_Node node;
    Md_Line *line_first;
    Md_Line *line_last;
    Md_Content content; // parágrafos e títulos: o texto para o inline (ao fechar)
    u32 depth;          // blocos acima dele (o documento tem 0)
    u32 marker_offset;  // item: coluna do marcador
    u32 padding;        // item: colunas do marcador até o conteúdo
    u32 fence_length;   // código cercado e bloco $$: tamanho da cerca
    u32 fence_offset;   // indentação da cerca
    u8 html_type;       // 1..7 (spec, "HTML blocks")
    bool open;
    bool last_line_blank;
    bool setext;
} Md_Block;

typedef struct Md_Parser {
    Arena *arena;
    Md_Options options;
    const u8 *src;
    u32 src_len;
    Md_Block *root;
    Md_Block *current; // o bloco aberto mais fundo

    // A linha atual: [line_begin, line_end) na origem, sem o fim de linha. As posições abaixo
    // também são da origem; as colunas contam a partir do começo da linha (tabs de 4).
    u32 line_begin;
    u32 line_end;
    u32 offset;
    u32 column;
    u32 first_nonspace;
    u32 first_nonspace_column;
    u32 indent;
    u32 thematic_break_kill_pos;
    bool blank;
    bool partially_consumed_tab;
    bool line_consumed;    // uma linha de tabela já foi usada inteira
    bool line_has_content; // a linha tem algo além de espaço (antes dos prefixos)

    Md_Map refs;  // definições de link
    Md_Map notes; // definições de nota de rodapé (Md_Ref.def)
    u32 note_count;
} Md_Parser;

static Md_Content md_content_from_lines(Arena *arena, const Md_Line *first, const u8 *src,
                                        bool strip_leading);

#include "markdown/markdown_inline.c"
#include "markdown/markdown_blocos.c"
#include "markdown/markdown_extensoes.c"

// Copia as linhas como um texto só: cada linha termina em '\n'; strip_leading tira o espaço do
// começo de cada linha (o do parágrafo já vem sem ele).
static Md_Content md_content_from_lines(Arena *arena, const Md_Line *first, const u8 *src,
                                        bool strip_leading)
{
    u32 total = 0;
    u32 count = 0;
    for (const Md_Line *line = first; line != nullptr; line = line->next) {
        total += line->pad + (line->end - line->begin) + 1;
        count++;
    }
    Md_Content content = {0};
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, MAX(total, 1u));
    content.anchors = PUSH_ARRAY_NO_ZERO(arena, Md_Anchor, MAX(count * 2, 1u));
    u32 len = 0;
    for (const Md_Line *line = first; line != nullptr; line = line->next) {
        u32 begin = line->begin;
        u32 pad = line->pad;
        if (strip_leading) {
            pad = 0;
            while (begin < line->end && md_is_space_or_tab(src[begin])) {
                begin++;
            }
        }
        // Os espaços de pad são o resto de um tab consumido pela metade, que está logo antes
        // de begin na origem (md_add_line pulou ele): apontam para o tab.
        if (pad > 0) {
            content.anchors[content.anchor_count++] = (Md_Anchor) {len, begin - 1};
            memset(data + len, ' ', pad);
            len += pad;
        }
        content.anchors[content.anchor_count++] = (Md_Anchor) {len, begin};
        memcpy(data + len, src + begin, line->end - begin);
        len += line->end - begin;
        data[len++] = '\n';
    }
    if (content.anchor_count == 0) {
        content.anchors[content.anchor_count++] = (Md_Anchor) {0, 0};
    }
    content.data = data;
    content.len = len;
    return content;
}

// ---- O texto de entrada -----------------------------------------------------------------------

// Copia o texto para a arena trocando NUL e cada subparte maximal de UTF-8 inválido por U+FFFD.
static Str8 md_clean_source(Arena *arena, Str8 text)
{
    u64 bad = 0; // bytes a mais que a cópia precisa (U+FFFD tem 3)
    bool clean = true;
    for (u64 i = 0; i < text.len;) {
        u8 c = text.data[i];
        if (c >= 0x01 && c < 0x80) {
            i++;
            continue;
        }
        if (c == 0) {
            clean = false;
            bad += 2;
            i++;
            continue;
        }
        UTF8Decode d = utf8_decode(text.data + i, text.len - i);
        if (d.codepoint == UTF8_REPLACEMENT_CHAR &&
            !(d.size == 3 && text.data[i] == 0xEF && text.data[i + 1] == 0xBF &&
              text.data[i + 2] == 0xBD)) {
            clean = false;
            bad += 3;
        }
        i += d.size;
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, text.len + bad + 1);
    if (clean) {
        if (text.len > 0) {
            memcpy(out, text.data, text.len);
        }
        return str8(out, text.len);
    }
    u64 len = 0;
    for (u64 i = 0; i < text.len;) {
        u8 c = text.data[i];
        if (c >= 0x01 && c < 0x80) {
            out[len++] = c;
            i++;
            continue;
        }
        if (c == 0) {
            len += utf8_encode(UTF8_REPLACEMENT_CHAR, out + len);
            i++;
            continue;
        }
        UTF8Decode d = utf8_decode(text.data + i, text.len - i);
        if (d.codepoint == UTF8_REPLACEMENT_CHAR) {
            len += utf8_encode(UTF8_REPLACEMENT_CHAR, out + len);
        } else {
            memcpy(out + len, text.data + i, d.size);
            len += d.size;
        }
        i += d.size;
    }
    return str8(out, len);
}

Md_Document md_parse(Arena *arena, Str8 text, Md_Options options)
{
    Md_Document doc = {0};
    if (text.len > MD_MAX_SOURCE) {
        doc.error =
            str8_fmt(arena, "texto grande demais para uma nota (%llu bytes; o limite é %llu)",
                     (unsigned long long) text.len, (unsigned long long) MD_MAX_SOURCE);
        return doc;
    }
    doc.source = md_clean_source(arena, text);
    if (doc.source.len > MD_MAX_SOURCE) {
        doc.error = S8("texto grande demais para uma nota depois de trocar os bytes inválidos");
        return doc;
    }
    Md_Parser p = {
        .arena = arena,
        .options = options,
        .src = doc.source.data,
        .src_len = (u32) doc.source.len,
    };
    md_parse_blocks(&p);
    md_extensions_before_inline(&p);
    md_parse_all_inlines(&p);
    md_extensions_after_inline(&p);
    doc.root = &p.root->node;
    return doc;
}

// ---- Percurso ---------------------------------------------------------------------------------

bool md_walk_next(Md_Walk *walk)
{
    if (walk->node == nullptr) {
        if (walk->root == nullptr) {
            return false;
        }
        walk->node = walk->root;
        walk->entering = true;
        return true;
    }
    if (walk->entering) {
        if (walk->node->first != nullptr && !walk->skip) {
            walk->node = walk->node->first;
            return true;
        }
        walk->skip = false;
        walk->entering = false;
        return true;
    }
    if (walk->node == walk->root) {
        walk->root = nullptr;
        walk->node = nullptr;
        return false;
    }
    if (walk->node->next != nullptr) {
        walk->node = walk->node->next;
        walk->entering = true;
        return true;
    }
    walk->node = walk->node->parent;
    return true;
}

void md_walk_skip_children(Md_Walk *walk) { walk->skip = true; }
