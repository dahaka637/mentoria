// test_markdown.c — testes do módulo markdown: os 652 exemplos do spec do CommonMark 0.31.2, os
// exemplos das extensões do GFM (spec do GitHub e os testes de extensões do cmark-gfm), o dialeto
// do Concurseiro (matemática, destaque, sobrescrito e subscrito, chamadas, front matter,
// atributos de imagem, HTML seguro), os intervalos na origem, a entrada hostil (UTF-8 quebrado,
// NUL, aninhamento fundo), os casos patológicos do cmark com tempo limitado e uma varredura
// determinística de mutações (rodada sob ASan/UBSan pelo build.sh).
//
// Os exemplos oficiais são lidos em tempo de execução de tests/dados/markdown/ (origem e SHA-256
// em docs/dependencias.md e no README de lá), com o caminho relativo à raiz do repositório, de
// onde o build.sh roda os testes. A saída é comparada com o HTML esperado como a ferramenta
// oficial faz (test/normalize.py do spec): primeiro byte a byte e, se diferir, depois de
// normalizar os dois lados (espaço em volta de tags de bloco, ordem dos atributos, tags que se
// fecham sozinhas, entidades).
//
// O renderizador HTML abaixo existe só para os testes: é o do cmark e do cmark-gfm (as saídas
// esperadas vêm deles), mais uma forma HTML para os nós do dialeto. O app desenha a árvore direto.
//
// Opções: --exemplo N mostra o exemplo N do CommonMark (entrada, esperado, obtido);
// --falhas lista todos os que falham; --mutacoes N muda o tamanho da varredura.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c"

#include "test.h"

#include <stdlib.h>
#include <time.h>

#define TEST_DIR "tests/dados/markdown/"

static u32 test_mutations = 20000;
static i32 test_show_example = -1;
static bool test_list_failures = false;

// ---- Arquivos e tempo -------------------------------------------------------------------------

static Str8 test_read_file(Arena *arena, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == nullptr) {
        fprintf(stderr, "não abriu %s (rode da raiz do repositório)\n", path);
        return (Str8) {0};
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) size + 1);
    size_t got = fread(data, 1, (size_t) size, file);
    fclose(file);
    return str8(data, got);
}

static f64 test_now(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (f64) ts.tv_sec + (f64) ts.tv_nsec * 1e-9;
}

// ---- Renderizador HTML (como o cmark e o cmark-gfm) -------------------------------------------

static void html_put(Md_Buf *out, const char *s)
{
    md_buf_put(out, (const u8 *) s, (u32) strlen(s));
}

static void html_escape(Md_Buf *out, Str8 s)
{
    for (u64 i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        switch (c) {
        case '&':
            html_put(out, "&amp;");
            break;
        case '<':
            html_put(out, "&lt;");
            break;
        case '>':
            html_put(out, "&gt;");
            break;
        case '"':
            html_put(out, "&quot;");
            break;
        default:
            md_buf_putc(out, c);
            break;
        }
    }
}

// houdini_escape_href do cmark: deixa alfanuméricos e -_.+!*(),%#@?=;:/,+$~ como estão.
static void html_href(Md_Buf *out, Str8 s)
{
    static const char safe[] = "-_.+!*(),%#@?=;:/,+$~";
    for (u64 i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        bool keep = md_is_alnum(c);
        for (u32 k = 0; k + 1 < sizeof(safe) && !keep; k++) {
            keep = c == (u8) safe[k];
        }
        if (keep) {
            md_buf_putc(out, c);
        } else if (c == '&') {
            html_put(out, "&amp;");
        } else if (c == '\'') {
            html_put(out, "&#x27;");
        } else {
            char hex[4];
            snprintf(hex, sizeof(hex), "%%%02X", c);
            html_put(out, hex);
        }
    }
}

static void html_cr(Md_Buf *out)
{
    if (out->len > 0 && out->data[out->len - 1] != '\n') {
        md_buf_putc(out, '\n');
    }
}

// O filtro de tags do GFM (tagfilter): "<" vira "&lt;" antes destas tags no HTML cru.
static void html_raw(Md_Buf *out, Str8 s, bool tagfilter)
{
    static const char *const blocked[] = {"title",   "textarea", "style",  "xmp",      "iframe",
                                          "noembed", "noframes", "script", "plaintext"};
    for (u64 i = 0; i < s.len; i++) {
        bool filtered = false;
        if (tagfilter && s.data[i] == '<') {
            u64 j = i + 1;
            if (j < s.len && s.data[j] == '/') {
                j++;
            }
            for (u32 k = 0; k < ARRAY_COUNT(blocked) && !filtered; k++) {
                u64 n = strlen(blocked[k]);
                bool same = j + n < s.len;
                for (u64 m = 0; m < n && same; m++) {
                    same = md_lower(s.data[j + m]) == (u8) blocked[k][m];
                }
                if (same) {
                    u8 after = s.data[j + n];
                    filtered = md_is_space(after) || after == '>' ||
                               (after == '/' && j + n + 1 < s.len && s.data[j + n + 1] == '>');
                }
            }
        }
        if (filtered) {
            html_put(out, "&lt;");
        } else {
            md_buf_putc(out, s.data[i]);
        }
    }
}

static void html_size(Md_Buf *out, const char *name, Md_Size size)
{
    if (size.unit == MD_UNIT_NONE) {
        return;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), " %s=\"%u%s\"", name, size.value,
             size.unit == MD_UNIT_PERCENT ? "%" : "");
    html_put(out, buf);
}

static const char *const html_align_names[] = {"", "left", "center", "right"};
static const char *const html_callout_names[] = {
    "nota",     "dica",     "importante", "atencao", "cuidado", "exemplo",
    "pergunta", "resposta", "detalhes",   "cartao",  "teste",
};

static void html_footnote_backref(Md_Buf *out, const Md_Node *def)
{
    char m[32];
    snprintf(m, sizeof(m), "%u", def->footnote.number);
    html_put(out, "<a href=\"#fnref-");
    html_href(out, def->footnote.label);
    html_put(out,
             "\" class=\"footnote-backref\" data-footnote-backref data-footnote-backref-idx=\"");
    html_put(out, m);
    html_put(out, "\" aria-label=\"Back to reference ");
    html_put(out, m);
    html_put(out, "\">↩</a>");
    for (u32 i = 2; i <= def->footnote.ref_count; i++) {
        char n[32];
        snprintf(n, sizeof(n), "%u", i);
        html_put(out, " <a href=\"#fnref-");
        html_href(out, def->footnote.label);
        html_put(out, "-");
        html_put(out, n);
        html_put(
            out,
            "\" class=\"footnote-backref\" data-footnote-backref data-footnote-backref-idx=\"");
        html_put(out, m);
        html_put(out, "-");
        html_put(out, n);
        html_put(out, "\" aria-label=\"Back to reference ");
        html_put(out, m);
        html_put(out, "-");
        html_put(out, n);
        html_put(out, "\">↩<sup class=\"footnote-ref\">");
        html_put(out, n);
        html_put(out, "</sup></a>");
    }
}

static bool html_tight(const Md_Node *paragraph)
{
    const Md_Node *item = paragraph->parent;
    return item != nullptr && item->type == MD_ITEM && item->parent != nullptr &&
           item->parent->type == MD_LIST && item->parent->list.tight;
}

static Str8 render_html(Arena *arena, Md_Node *root, bool tagfilter)
{
    Md_Buf out = {.arena = arena};
    md_buf_reserve(&out, 256);
    Md_Node *plain = nullptr; // dentro do texto alternativo de uma imagem
    bool footnotes_open = false;
    Md_Node *backref_written = nullptr;
    bool table_header = false;
    bool tbody_open = false;
    Md_Walk walk = md_walk_begin(root);
    while (md_walk_next(&walk)) {
        Md_Node *n = walk.node;
        bool entering = walk.entering;
        char buf[64];
        if (plain != nullptr) {
            if (n == plain && !entering) {
                if (n->link.title.len > 0) {
                    html_put(&out, "\" title=\"");
                    html_escape(&out, n->link.title);
                }
                html_put(&out, "\"");
                html_size(&out, "width", n->link.attrs.width);
                html_size(&out, "height", n->link.attrs.height);
                if (n->link.attrs.align != MD_ALIGN_NONE) {
                    snprintf(buf, sizeof(buf), " align=\"%s\"",
                             html_align_names[n->link.attrs.align]);
                    html_put(&out, buf);
                }
                html_put(&out, " />");
                plain = nullptr;
            } else if (entering) {
                switch (n->type) {
                case MD_TEXT:
                case MD_CODE:
                case MD_HTML_INLINE:
                case MD_MATH:
                case MD_CLOZE:
                    html_escape(&out, n->text);
                    break;
                case MD_SOFT_BREAK:
                case MD_LINE_BREAK:
                    md_buf_putc(&out, ' ');
                    break;
                default:
                    break;
                }
            }
            continue;
        }
        switch (n->type) {
        case MD_DOCUMENT:
            if (!entering && footnotes_open) {
                html_put(&out, "</ol>\n</section>\n");
            }
            break;
        case MD_FRONT_MATTER:
            if (entering) {
                html_cr(&out);
                html_put(&out, "<pre class=\"front-matter\">");
                html_escape(&out, n->text);
                html_put(&out, "</pre>\n");
            }
            break;
        case MD_BLOCK_QUOTE:
            html_cr(&out);
            html_put(&out, entering ? "<blockquote>\n" : "</blockquote>\n");
            break;
        case MD_CALLOUT:
            html_cr(&out);
            if (entering) {
                snprintf(buf, sizeof(buf), "<div class=\"chamada %s%s\">\n",
                         html_callout_names[n->callout.kind],
                         n->callout.fold == MD_FOLD_OPEN     ? " aberta"
                         : n->callout.fold == MD_FOLD_CLOSED ? " fechada"
                                                             : "");
                html_put(&out, buf);
            } else {
                html_put(&out, "</div>\n");
            }
            break;
        case MD_CALLOUT_TITLE:
            if (entering) {
                html_cr(&out);
                html_put(&out, "<p class=\"titulo\">");
            } else {
                html_put(&out, "</p>\n");
            }
            break;
        case MD_LIST:
            if (entering) {
                html_cr(&out);
                if (!n->list.ordered) {
                    html_put(&out, "<ul>\n");
                } else if (n->list.start == 1) {
                    html_put(&out, "<ol>\n");
                } else {
                    snprintf(buf, sizeof(buf), "<ol start=\"%u\">\n", n->list.start);
                    html_put(&out, buf);
                }
            } else {
                html_put(&out, n->list.ordered ? "</ol>\n" : "</ul>\n");
            }
            break;
        case MD_ITEM:
            if (entering) {
                html_cr(&out);
                html_put(&out, "<li>");
                if (n->item.task == MD_TASK_OPEN) {
                    html_put(&out, "<input type=\"checkbox\" disabled=\"\" /> ");
                } else if (n->item.task == MD_TASK_DONE) {
                    html_put(&out, "<input type=\"checkbox\" checked=\"\" disabled=\"\" /> ");
                }
            } else {
                html_put(&out, "</li>\n");
            }
            break;
        case MD_HEADING:
            if (entering) {
                html_cr(&out);
                snprintf(buf, sizeof(buf), "<h%u>", n->heading.level);
            } else {
                snprintf(buf, sizeof(buf), "</h%u>\n", n->heading.level);
            }
            html_put(&out, buf);
            break;
        case MD_CODE_BLOCK:
            if (entering) {
                html_cr(&out);
                if (n->code.info.len == 0) {
                    html_put(&out, "<pre><code>");
                } else {
                    u64 word = 0;
                    while (word < n->code.info.len && !md_is_space(n->code.info.data[word])) {
                        word++;
                    }
                    html_put(&out, "<pre><code class=\"language-");
                    html_escape(&out, str8_prefix(n->code.info, word));
                    html_put(&out, "\">");
                }
                html_escape(&out, n->text);
                html_put(&out, "</code></pre>\n");
            }
            break;
        case MD_MATH_BLOCK:
            if (entering) {
                html_cr(&out);
                html_put(&out, "<div class=\"math\">");
                html_escape(&out, n->text);
                html_put(&out, "</div>\n");
            }
            break;
        case MD_HTML_BLOCK:
            if (entering) {
                html_cr(&out);
                html_raw(&out, n->text, tagfilter);
                html_cr(&out);
            }
            break;
        case MD_THEMATIC_BREAK:
            if (entering) {
                html_cr(&out);
                html_put(&out, "<hr />\n");
            }
            break;
        case MD_PARAGRAPH:
            if (!html_tight(n)) {
                if (entering) {
                    html_cr(&out);
                    html_put(&out, "<p>");
                } else {
                    if (n->parent->type == MD_FOOTNOTE_DEF && n->next == nullptr) {
                        md_buf_putc(&out, ' ');
                        html_footnote_backref(&out, n->parent);
                        backref_written = n->parent;
                    }
                    html_put(&out, "</p>\n");
                }
            }
            break;
        case MD_TABLE:
            if (entering) {
                html_cr(&out);
                html_put(&out, "<table>");
                tbody_open = false;
            } else {
                if (tbody_open) {
                    html_cr(&out);
                    html_put(&out, "</tbody>");
                    html_cr(&out);
                }
                tbody_open = false;
                html_cr(&out);
                html_put(&out, "</table>");
                html_cr(&out);
            }
            break;
        case MD_TABLE_ROW:
            if (entering) {
                html_cr(&out);
                if (n->row.header) {
                    table_header = true;
                    html_put(&out, "<thead>");
                    html_cr(&out);
                } else if (!tbody_open) {
                    html_put(&out, "<tbody>");
                    html_cr(&out);
                    tbody_open = true;
                }
                html_put(&out, "<tr>");
            } else {
                // As células que faltam (até as colunas do cabeçalho) saem vazias.
                u32 cells = 0;
                for (Md_Node *c = n->first; c != nullptr; c = c->next) {
                    cells++;
                }
                const Md_Node *table = n->parent;
                for (u32 k = cells; k < table->table.columns; k++) {
                    html_cr(&out);
                    html_put(&out, table_header ? "<th" : "<td");
                    if (table->table.align[k] != MD_ALIGN_NONE) {
                        snprintf(buf, sizeof(buf), " align=\"%s\"",
                                 html_align_names[table->table.align[k]]);
                        html_put(&out, buf);
                    }
                    html_put(&out, table_header ? "></th>" : "></td>");
                }
                html_cr(&out);
                html_put(&out, "</tr>");
                if (n->row.header) {
                    html_cr(&out);
                    html_put(&out, "</thead>");
                    table_header = false;
                }
            }
            break;
        case MD_TABLE_CELL:
            if (entering) {
                html_cr(&out);
                html_put(&out, table_header ? "<th" : "<td");
                if (n->cell.align != MD_ALIGN_NONE) {
                    snprintf(buf, sizeof(buf), " align=\"%s\"", html_align_names[n->cell.align]);
                    html_put(&out, buf);
                }
                html_put(&out, ">");
            } else {
                html_put(&out, table_header ? "</th>" : "</td>");
            }
            break;
        case MD_FOOTNOTE_DEF:
            if (entering) {
                if (!footnotes_open) {
                    html_put(&out, "<section class=\"footnotes\" data-footnotes>\n<ol>\n");
                    footnotes_open = true;
                }
                html_put(&out, "<li id=\"fn-");
                html_href(&out, n->footnote.label);
                html_put(&out, "\">\n");
            } else {
                if (backref_written != n) {
                    html_footnote_backref(&out, n);
                    md_buf_putc(&out, '\n');
                }
                html_put(&out, "</li>\n");
            }
            break;
        case MD_TEXT:
            if (entering) {
                html_escape(&out, n->text);
            }
            break;
        case MD_SOFT_BREAK:
            if (entering) {
                md_buf_putc(&out, '\n');
            }
            break;
        case MD_LINE_BREAK:
            if (entering) {
                html_put(&out, "<br />\n");
            }
            break;
        case MD_CODE:
            if (entering) {
                html_put(&out, "<code>");
                html_escape(&out, n->text);
                html_put(&out, "</code>");
            }
            break;
        case MD_MATH:
            if (entering) {
                html_put(&out, n->math.display ? "<span class=\"math display\">"
                                               : "<span class=\"math\">");
                html_escape(&out, n->text);
                html_put(&out, "</span>");
            }
            break;
        case MD_HTML_INLINE:
            if (entering) {
                html_raw(&out, n->text, tagfilter);
            }
            break;
        case MD_SPAN:
            if (entering) {
                static const char *const tones[MD_TONE_COUNT] = {"",     "info",  "alerta",
                                                                 "erro", "certo", "suave"};
                const char *kind = n->span.mark ? "marca" : (n->span.tag ? "etiqueta" : "");
                snprintf(buf, sizeof(buf), "<span class=\"%s%s%s\">", kind,
                         kind[0] != 0 && n->span.tone != MD_TONE_NONE ? " " : "",
                         tones[n->span.tone]);
                html_put(&out, buf);
            } else {
                html_put(&out, "</span>");
            }
            break;
        case MD_CLOZE:
            if (entering) {
                html_put(&out, "<span class=\"lacuna\"");
                if (n->cloze.hint.len > 0) {
                    html_put(&out, " title=\"");
                    html_escape(&out, n->cloze.hint);
                    html_put(&out, "\"");
                }
                html_put(&out, ">");
                html_escape(&out, n->text);
                html_put(&out, "</span>");
            }
            break;
        case MD_EMPH:
            html_put(&out, entering ? "<em>" : "</em>");
            break;
        case MD_STRONG:
            html_put(&out, entering ? "<strong>" : "</strong>");
            break;
        case MD_STRIKE:
            html_put(&out, entering ? "<del>" : "</del>");
            break;
        case MD_HIGHLIGHT:
            html_put(&out, entering ? "<mark>" : "</mark>");
            break;
        case MD_SUPERSCRIPT:
            html_put(&out, entering ? "<sup>" : "</sup>");
            break;
        case MD_SUBSCRIPT:
            html_put(&out, entering ? "<sub>" : "</sub>");
            break;
        case MD_UNDERLINE:
            html_put(&out, entering ? "<u>" : "</u>");
            break;
        case MD_KBD:
            html_put(&out, entering ? "<kbd>" : "</kbd>");
            break;
        case MD_LINK:
            if (entering) {
                html_put(&out, "<a href=\"");
                html_href(&out, n->link.url);
                if (n->link.title.len > 0) {
                    html_put(&out, "\" title=\"");
                    html_escape(&out, n->link.title);
                }
                html_put(&out, "\">");
            } else {
                html_put(&out, "</a>");
            }
            break;
        case MD_IMAGE:
            if (entering) {
                html_put(&out, "<img src=\"");
                html_href(&out, n->link.url);
                html_put(&out, "\" alt=\"");
                plain = n;
                if (n->first == nullptr) {
                    // Sem filhos, a saída vem logo: o próximo evento é a saída da imagem.
                }
            }
            break;
        case MD_FOOTNOTE_REF:
            if (entering) {
                const Md_Node *def = n->footnote_ref.def;
                html_put(&out, "<sup class=\"footnote-ref\"><a href=\"#fn-");
                html_href(&out, def->footnote.label);
                html_put(&out, "\" id=\"fnref-");
                html_href(&out, def->footnote.label);
                if (n->footnote_ref.ordinal > 1) {
                    snprintf(buf, sizeof(buf), "-%u", n->footnote_ref.ordinal);
                    html_put(&out, buf);
                }
                snprintf(buf, sizeof(buf), "\" data-footnote-ref>%u</a></sup>",
                         n->footnote_ref.number);
                html_put(&out, buf);
            }
            break;
        default:
            break;
        }
    }
    return md_buf_str(&out);
}

static Str8 md_to_html(Arena *arena, Str8 markdown, Md_Options options)
{
    Md_Document doc = md_parse(arena, markdown, options);
    if (doc.root == nullptr) {
        return doc.error;
    }
    return render_html(arena, doc.root, (options & MD_GFM) != 0);
}

// ---- Normalização do HTML (test/normalize.py do spec) -----------------------------------------

static bool norm_is_block_tag(Str8 tag)
{
    static const char *const blocks[] = {
        "article",  "header", "aside",    "hgroup",   "blockquote", "hr",         "iframe",
        "body",     "li",     "map",      "button",   "object",     "canvas",     "ol",
        "caption",  "output", "col",      "p",        "colgroup",   "pre",        "dd",
        "progress", "div",    "section",  "dl",       "table",      "td",         "dt",
        "tbody",    "embed",  "textarea", "fieldset", "tfoot",      "figcaption", "th",
        "figure",   "thead",  "footer",   "tr",       "form",       "ul",         "h1",
        "h2",       "h3",     "h4",       "h5",       "h6",         "video",      "script",
        "style",
    };
    for (u32 i = 0; i < ARRAY_COUNT(blocks); i++) {
        if (str8_equal(tag, str8_cstr(blocks[i]))) {
            return true;
        }
    }
    return false;
}

typedef struct Norm {
    Md_Buf out;
    bool in_pre;
    int last; // 0 starttag, 1 endtag, 2 data, 3 outro
    u8 last_tag[32];
    u32 last_tag_len;
} Norm;

static void norm_rstrip(Norm *n)
{
    while (n->out.len > 0 && md_is_space(n->out.data[n->out.len - 1])) {
        n->out.len--;
    }
}

static void norm_data(Norm *n, Str8 data)
{
    Md_Buf *out = &n->out;
    bool after_tag = n->last == 0 || n->last == 1;
    Str8 last_tag = str8(n->last_tag, n->last_tag_len);
    bool after_block = after_tag && norm_is_block_tag(last_tag);
    if (after_tag && str8_equal(last_tag, S8("br"))) {
        while (data.len > 0 && data.data[0] == '\n') {
            data = str8_skip(data, 1);
        }
    }
    // Entidades viram caracteres (< > & " ficam como entidades).
    Md_Buf text = {.arena = out->arena};
    for (u64 i = 0; i < data.len;) {
        if (data.data[i] == '&') {
            u32 cp[2];
            u32 used = md_scan_entity(data.data + i, (u32) (data.len - i), cp);
            if (used > 0) {
                for (u32 k = 0; k < 2 && (k == 0 || cp[1] != 0); k++) {
                    switch (cp[k]) {
                    case '<':
                        html_put(&text, "&lt;");
                        break;
                    case '>':
                        html_put(&text, "&gt;");
                        break;
                    case '&':
                        html_put(&text, "&amp;");
                        break;
                    case '"':
                        html_put(&text, "&quot;");
                        break;
                    default:
                        md_buf_put_codepoint(&text, cp[k]);
                        break;
                    }
                }
                i += used;
                continue;
            }
        }
        md_buf_putc(&text, data.data[i]);
        i++;
    }
    Str8 s = md_buf_str(&text);
    Md_Buf collapsed = {.arena = out->arena};
    if (!n->in_pre) {
        bool space = false;
        for (u64 i = 0; i < s.len; i++) {
            if (md_is_space(s.data[i])) {
                if (!space) {
                    md_buf_putc(&collapsed, ' ');
                }
                space = true;
            } else {
                md_buf_putc(&collapsed, s.data[i]);
                space = false;
            }
        }
        s = md_buf_str(&collapsed);
        if (after_block) {
            while (s.len > 0 && s.data[0] == ' ') {
                s = str8_skip(s, 1);
            }
            if (n->last == 1) {
                while (s.len > 0 && s.data[s.len - 1] == ' ') {
                    s.len--;
                }
            }
        }
    }
    md_buf_put(out, s.data, (u32) s.len);
    n->last = 2;
}

typedef struct Norm_Attr {
    Str8 name;
    Str8 value;
    bool has_value;
} Norm_Attr;

static int norm_attr_order(const void *a, const void *b)
{
    const Norm_Attr *x = a;
    const Norm_Attr *y = b;
    u64 n = MIN(x->name.len, y->name.len);
    int c = memcmp(x->name.data, y->name.data, n);
    if (c != 0) {
        return c;
    }
    if (x->name.len != y->name.len) {
        return x->name.len < y->name.len ? -1 : 1;
    }
    n = MIN(x->value.len, y->value.len);
    c = n > 0 ? memcmp(x->value.data, y->value.data, n) : 0;
    if (c != 0) {
        return c;
    }
    return x->value.len < y->value.len ? -1 : (x->value.len > y->value.len ? 1 : 0);
}

// Uma tag "<...>"; false se não é uma tag que o HTMLParser do Python reconheceria (vira dado).
static bool norm_tag(Norm *n, Str8 tag)
{
    Md_Buf *out = &n->out;
    u64 i = 1;
    bool closing = false;
    if (i < tag.len && tag.data[i] == '/') {
        closing = true;
        i++;
    }
    u64 name = i;
    while (i < tag.len && (md_is_alnum(tag.data[i]) || tag.data[i] == '-')) {
        i++;
    }
    if (i == name || !md_is_alpha(tag.data[name])) {
        return false;
    }
    u8 lowered[32];
    u32 name_len = (u32) MIN(i - name, sizeof(lowered));
    for (u32 k = 0; k < name_len; k++) {
        lowered[k] = md_lower(tag.data[name + k]);
    }
    Str8 tag_name = str8(lowered, name_len);
    if (closing) {
        if (str8_equal(tag_name, S8("pre"))) {
            n->in_pre = false;
        } else if (norm_is_block_tag(tag_name)) {
            norm_rstrip(n);
        }
        html_put(out, "</");
        md_buf_put(out, lowered, name_len);
        html_put(out, ">");
        memcpy(n->last_tag, lowered, name_len);
        n->last_tag_len = name_len;
        n->last = 1;
        return true;
    }
    Norm_Attr attrs[32];
    u32 count = 0;
    bool self_closing = false;
    u64 end = tag.len - 1;
    while (i < end) {
        while (i < end && md_is_space(tag.data[i])) {
            i++;
        }
        if (i < end && tag.data[i] == '/') {
            self_closing = true;
            i++;
            continue;
        }
        u64 key = i;
        while (i < end && !md_is_space(tag.data[i]) && tag.data[i] != '=' && tag.data[i] != '/') {
            i++;
        }
        if (i == key) {
            break;
        }
        Norm_Attr attr = {str8(tag.data + key, i - key), {0}, false};
        u64 j = i;
        while (j < end && md_is_space(tag.data[j])) {
            j++;
        }
        if (j < end && tag.data[j] == '=') {
            j++;
            while (j < end && md_is_space(tag.data[j])) {
                j++;
            }
            if (j < end && (tag.data[j] == '"' || tag.data[j] == '\'')) {
                u8 q = tag.data[j++];
                u64 v = j;
                while (j < end && tag.data[j] != q) {
                    j++;
                }
                attr.value = str8(tag.data + v, j - v);
                j++;
            } else {
                u64 v = j;
                while (j < end && !md_is_space(tag.data[j])) {
                    j++;
                }
                attr.value = str8(tag.data + v, j - v);
            }
            attr.has_value = true;
            i = j;
        }
        if (count < ARRAY_COUNT(attrs)) {
            attrs[count++] = attr;
        }
    }
    if (str8_equal(tag_name, S8("pre"))) {
        n->in_pre = true;
    }
    if (norm_is_block_tag(tag_name)) {
        norm_rstrip(n);
    }
    qsort(attrs, count, sizeof(attrs[0]), norm_attr_order);
    html_put(out, "<");
    md_buf_put(out, lowered, name_len);
    for (u32 k = 0; k < count; k++) {
        md_buf_putc(out, ' ');
        for (u64 m = 0; m < attrs[k].name.len; m++) {
            md_buf_putc(out, md_lower(attrs[k].name.data[m]));
        }
        if (attrs[k].has_value) {
            html_put(out, "=\"");
            Str8 v = md_decode(out->arena, attrs[k].value, false);
            html_escape(out, v);
            html_put(out, "\"");
        }
    }
    html_put(out, ">");
    memcpy(n->last_tag, lowered, name_len);
    n->last_tag_len = name_len;
    n->last = self_closing ? 1 : 0;
    return true;
}

static Str8 normalize_html(Arena *arena, Str8 html)
{
    Norm n = {.out = {.arena = arena}};
    md_buf_reserve(&n.out, (u32) html.len + 16);
    u64 i = 0;
    while (i < html.len) {
        if (html.data[i] == '<') {
            if (html.len - i >= 9 && memcmp(html.data + i, "<![CDATA[", 9) == 0) {
                u32 end = md_find(html.data, (u32) html.len, (u32) i, "]]>");
                end = end == html.len ? (u32) html.len : end + 3;
                md_buf_put(&n.out, html.data + i, end - (u32) i);
                i = end;
                n.last = 3;
                continue;
            }
            const u8 *close = memchr(html.data + i, '>', html.len - i);
            if (close != nullptr) {
                Str8 chunk = str8(html.data + i, (u64) (close - html.data) - i + 1);
                bool special = chunk.len >= 2 && (chunk.data[1] == '!' || chunk.data[1] == '?');
                if (special) {
                    md_buf_put(&n.out, chunk.data, (u32) chunk.len);
                    n.last = 3;
                    i += chunk.len;
                    continue;
                }
                if (norm_tag(&n, chunk)) {
                    i += chunk.len;
                    continue;
                }
            }
        }
        u64 start = i;
        i++;
        while (i < html.len && html.data[i] != '<') {
            i++;
        }
        norm_data(&n, str8(html.data + start, i - start));
    }
    return md_buf_str(&n.out);
}

// ---- Exemplos do spec do CommonMark (spec.json) -----------------------------------------------

typedef struct Example {
    Str8 markdown;
    Str8 html;
    Str8 section;
    i64 number;
    Str8 kind; // GFM: "table", "autolink", ... ("" nos do CommonMark)
} Example;

static u32 test_hex_value(u8 h)
{
    return md_is_digit(h) ? (u32) (h - '0') : ((u32) h | 0x20u) - 'a' + 10;
}

// Uma string JSON em d[*i] == '"'; devolve o valor decodificado.
static Str8 json_string(Arena *arena, Str8 d, u64 *i)
{
    Md_Buf out = {.arena = arena};
    (*i)++;
    while (*i < d.len && d.data[*i] != '"') {
        u8 c = d.data[(*i)++];
        if (c != '\\') {
            md_buf_putc(&out, c);
            continue;
        }
        u8 e = d.data[(*i)++];
        switch (e) {
        case 'n':
            md_buf_putc(&out, '\n');
            break;
        case 't':
            md_buf_putc(&out, '\t');
            break;
        case 'r':
            md_buf_putc(&out, '\r');
            break;
        case 'b':
            md_buf_putc(&out, '\b');
            break;
        case 'f':
            md_buf_putc(&out, '\f');
            break;
        case 'u': {
            u32 cp = 0;
            for (u32 k = 0; k < 4; k++) {
                u8 h = d.data[(*i)++];
                cp = cp * 16 + test_hex_value(h);
            }
            if (cp >= 0xD800 && cp < 0xDC00 && *i + 6 <= d.len && d.data[*i] == '\\') {
                u32 lo = 0;
                *i += 2;
                for (u32 k = 0; k < 4; k++) {
                    u8 h = d.data[(*i)++];
                    lo = lo * 16 + test_hex_value(h);
                }
                cp = 0x10000 + ((cp - 0xD800) << 10u) + (lo - 0xDC00);
            }
            if (cp == 0) {
                md_buf_putc(&out, 0); // o NUL de verdade (o exemplo do spec que o testa)
            } else {
                md_buf_put_codepoint(&out, cp);
            }
            break;
        }
        default:
            md_buf_putc(&out, e);
            break;
        }
    }
    (*i)++;
    return md_buf_str(&out);
}

static Example *load_commonmark(Arena *arena, u32 *count)
{
    Str8 d = test_read_file(arena, TEST_DIR "commonmark-0.31.2/spec.json");
    Example *examples = PUSH_ARRAY(arena, Example, 1024);
    *count = 0;
    Example current = {0};
    u64 i = 0;
    while (i < d.len) {
        u8 c = d.data[i];
        if (c == '}') {
            if (*count < 1024) {
                examples[(*count)++] = current;
            }
            current = (Example) {0};
            i++;
            continue;
        }
        if (c != '"') {
            i++;
            continue;
        }
        Str8 key = json_string(arena, d, &i);
        while (i < d.len && (d.data[i] == ':' || md_is_space(d.data[i]))) {
            i++;
        }
        if (i < d.len && d.data[i] == '"') {
            Str8 value = json_string(arena, d, &i);
            if (str8_equal(key, S8("markdown"))) {
                current.markdown = value;
            } else if (str8_equal(key, S8("html"))) {
                current.html = value;
            } else if (str8_equal(key, S8("section"))) {
                current.section = value;
            }
        } else {
            i64 number = 0;
            while (i < d.len && md_is_digit(d.data[i])) {
                number = number * 10 + (d.data[i] - '0');
                i++;
            }
            if (str8_equal(key, S8("example"))) {
                current.number = number;
            }
        }
    }
    return examples;
}

// ---- Exemplos no formato spec.txt (os do GFM) -------------------------------------------------

static Str8 spec_txt_unarrow(Arena *arena, Str8 s)
{
    // "→" no arquivo é um tab.
    Md_Buf out = {.arena = arena};
    for (u64 i = 0; i < s.len; i++) {
        if (i + 3 <= s.len && memcmp(s.data + i, "\xE2\x86\x92", 3) == 0) {
            md_buf_putc(&out, '\t');
            i += 2;
        } else {
            md_buf_putc(&out, s.data[i]);
        }
    }
    return md_buf_str(&out);
}

static Example *load_spec_txt(Arena *arena, const char *path, u32 *count)
{
    Str8 d = test_read_file(arena, path);
    Example *examples = PUSH_ARRAY(arena, Example, 1024);
    *count = 0;
    Str8 fence = S8("````````````````````````````````");
    u64 i = 0;
    u32 number = 0;
    Str8 section = {0};
    while (i < d.len) {
        u64 line_end = i;
        while (line_end < d.len && d.data[line_end] != '\n') {
            line_end++;
        }
        Str8 line = str8(d.data + i, line_end - i);
        i = line_end + 1;
        if (str8_starts_with(line, S8("#"))) {
            section = line;
        }
        if (!str8_starts_with(line, fence) ||
            !str8_starts_with(str8_skip(line, fence.len), S8(" example"))) {
            continue;
        }
        Str8 kind = str8_trim(str8_skip(line, fence.len + 8));
        number++;
        // Markdown até a linha ".", HTML até a cerca.
        u64 md_begin = i;
        u64 md_end = i;
        while (i < d.len) {
            u64 e = i;
            while (e < d.len && d.data[e] != '\n') {
                e++;
            }
            Str8 l = str8(d.data + i, e - i);
            if (str8_equal(l, S8("."))) {
                md_end = i;
                i = e + 1;
                break;
            }
            i = e + 1;
        }
        u64 html_begin = i;
        u64 html_end = i;
        while (i < d.len) {
            u64 e = i;
            while (e < d.len && d.data[e] != '\n') {
                e++;
            }
            Str8 l = str8(d.data + i, e - i);
            if (str8_equal(l, fence)) {
                html_end = i;
                i = e + 1;
                break;
            }
            i = e + 1;
        }
        if (*count < 1024) {
            examples[(*count)++] = (Example) {
                .markdown = spec_txt_unarrow(arena, str8(d.data + md_begin, md_end - md_begin)),
                .html = spec_txt_unarrow(arena, str8(d.data + html_begin, html_end - html_begin)),
                .section = section,
                .number = number,
                .kind = kind,
            };
        }
    }
    return examples;
}

static bool html_matches(Arena *arena, Str8 got, Str8 want)
{
    if (str8_equal(got, want)) {
        return true;
    }
    return str8_equal(normalize_html(arena, got), normalize_html(arena, want));
}

static void show_example(const char *suite, const Example *e, Str8 got)
{
    fprintf(stderr,
            "---- %s, exemplo %lld (%.*s) ----\n%.*s\n---- esperado ----\n%.*s\n---- obtido "
            "----\n%.*s\n",
            suite, (long long) e->number, (int) e->section.len, (const char *) e->section.data,
            (int) e->markdown.len, (const char *) e->markdown.data, (int) e->html.len,
            (const char *) e->html.data, (int) got.len, (const char *) got.data);
}

TEST(test_commonmark_spec)
{
    Arena *arena = arena_create(0);
    u32 count = 0;
    Example *examples = load_commonmark(arena, &count);
    CHECK_EQ_INT(count, 652);
    u32 passed = 0;
    u32 identical = 0;
    for (u32 k = 0; k < count; k++) {
        TempArena temp = temp_begin(arena);
        Str8 got = md_to_html(temp.arena, examples[k].markdown, 0);
        bool ok = html_matches(temp.arena, got, examples[k].html);
        passed += ok;
        identical += str8_equal(got, examples[k].html);
        if ((!ok && test_list_failures) || examples[k].number == test_show_example) {
            show_example("CommonMark", &examples[k], got);
        }
        temp_end(temp);
    }
    fprintf(stderr, "  CommonMark 0.31.2: %u/%u exemplos (%u idênticos byte a byte)\n", passed,
            count, identical);
    CHECK_EQ_INT(passed, count);
    arena_destroy(arena);
}

TEST(test_gfm_spec)
{
    Arena *arena = arena_create(0);
    u32 count = 0;
    Example *examples = load_spec_txt(arena, TEST_DIR "gfm-0.29.0.gfm.14/spec.txt", &count);
    u32 total = 0;
    u32 passed = 0;
    u32 identical = 0;
    for (u32 k = 0; k < count; k++) {
        // Só os das extensões (os demais são do CommonMark 0.29, superados pelo 0.31.2).
        // "disabled" são os das listas de tarefa (o cmark-gfm não os roda porque a saída dele
        // difere na ordem dos atributos; a normalização resolve).
        if (examples[k].kind.len == 0) {
            continue;
        }
        total++;
        TempArena temp = temp_begin(arena);
        Str8 got = md_to_html(temp.arena, examples[k].markdown, MD_GFM);
        bool ok = html_matches(temp.arena, got, examples[k].html);
        passed += ok;
        identical += str8_equal(got, examples[k].html);
        if (!ok) {
            show_example("GFM", &examples[k], got);
        }
        temp_end(temp);
    }
    fprintf(stderr, "  GFM (extensões do spec): %u/%u exemplos (%u idênticos byte a byte)\n",
            passed, total, identical);
    CHECK_EQ_INT(total, 24);
    CHECK_EQ_INT(passed, total);
    arena_destroy(arena);
}

TEST(test_gfm_extensions)
{
    Arena *arena = arena_create(0);
    u32 count = 0;
    Example *examples = load_spec_txt(arena, TEST_DIR "gfm-0.29.0.gfm.14/extensions.txt", &count);
    u32 passed = 0;
    u32 total = 0;
    for (u32 k = 0; k < count; k++) {
        TempArena temp = temp_begin(arena);
        Str8 got = md_to_html(temp.arena, examples[k].markdown, MD_GFM);
        // "<IGNORE>": basta não quebrar.
        bool ok = str8_equal(examples[k].html, S8("<IGNORE>\n")) ||
                  html_matches(temp.arena, got, examples[k].html);
        total++;
        passed += ok;
        if (!ok) {
            show_example("GFM (cmark-gfm)", &examples[k], got);
        }
        temp_end(temp);
    }
    fprintf(stderr, "  GFM (testes de extensões do cmark-gfm): %u/%u exemplos\n", passed, total);
    CHECK_EQ_INT(total, 30);
    CHECK_EQ_INT(passed, total);
    arena_destroy(arena);
}

// ---- O dialeto do Concurseiro -----------------------------------------------------------------

static void check_html(Arena *arena, const char *markdown, Md_Options options, const char *want,
                       int line)
{
    TempArena temp = temp_begin(arena);
    Str8 got = md_to_html(temp.arena, str8_cstr(markdown), options);
    test_check_count++;
    if (!str8_equal(got, str8_cstr(want))) {
        test_failure_count++;
        fprintf(stderr,
                "%s:%d: HTML diferente\n---- entrada ----\n%s\n---- esperado ----\n%s---- obtido "
                "----\n%.*s\n",
                __FILE__, line, markdown, want, (int) got.len, (const char *) got.data);
    }
    temp_end(temp);
}

#define CHECK_HTML(markdown, want) check_html(arena, markdown, MD_CONCURSEIRO, want, __LINE__)

TEST(test_dialect_math)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("A área é $\\pi r^2$.", "<p>A área é <span class=\"math\">\\pi r^2</span>.</p>\n");
    // Reais e cifrões soltos não são matemática.
    CHECK_HTML("Custa R$ 5,00 e R$ 10,00.", "<p>Custa R$ 5,00 e R$ 10,00.</p>\n");
    CHECK_HTML("De $20 a $30.", "<p>De $20 a $30.</p>\n");
    CHECK_HTML("R$5 e R$10", "<p>R$5 e R$10</p>\n");
    CHECK_HTML("$ x$ e $x $", "<p>$ x$ e $x $</p>\n");
    CHECK_HTML("\\$x$", "<p>$x$</p>\n");
    CHECK_HTML("$a\\$b$", "<p><span class=\"math\">a\\$b</span></p>\n");
    // A barra escapa o caractere seguinte: depois de duas barras o '$' fecha; depois de três, não.
    CHECK_HTML("$a\\\\$ e $b$",
               "<p><span class=\"math\">a\\\\</span> e <span class=\"math\">b</span></p>\n");
    CHECK_HTML("$a\\\\\\$b$", "<p><span class=\"math\">a\\\\\\$b</span></p>\n");
    CHECK_HTML("$x$2", "<p>$x$2</p>\n");
    // O conteúdo é cru, como um code span: nada de ênfase dentro.
    CHECK_HTML("$a_1 * b_2$", "<p><span class=\"math\">a_1 * b_2</span></p>\n");
    CHECK_HTML("$$\\sum_{i=1}^n i$$",
               "<p><span class=\"math display\">\\sum_{i=1}^n i</span></p>\n");
    CHECK_HTML("$$\n\\int_0^1 x\\,dx\n\n= 1/2\n$$\n",
               "<div class=\"math\">\\int_0^1 x\\,dx\n\n= 1/2\n</div>\n");
    CHECK_HTML("```math\nE = mc^2\n```\n", "<div class=\"math\">E = mc^2\n</div>\n");
    CHECK_HTML("> $$\n> x\n> $$\n", "<blockquote>\n<div class=\"math\">x\n</div>\n</blockquote>\n");
    CHECK_HTML("`$x$`", "<p><code>$x$</code></p>\n");
    // Sem MD_EXTENSOES, é texto.
    check_html(arena, "$x$", MD_GFM, "<p>$x$</p>\n", __LINE__);
    arena_destroy(arena);
}

TEST(test_dialect_inline)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("Um ==destaque== aqui.", "<p>Um <mark>destaque</mark> aqui.</p>\n");
    CHECK_HTML("a == b e c==d", "<p>a == b e c==d</p>\n");
    CHECK_HTML("===x===", "<p>===x===</p>\n");
    CHECK_HTML("2^10^ e x^2^", "<p>2<sup>10</sup> e x<sup>2</sup></p>\n");
    CHECK_HTML("H~2~O e CO~2~", "<p>H<sub>2</sub>O e CO<sub>2</sub></p>\n");
    CHECK_HTML("~~riscado~~ e ~sub~", "<p><del>riscado</del> e <sub>sub</sub></p>\n");
    // Espaço dentro não vale (regras do pandoc): fica texto.
    CHECK_HTML("a ^b c^ d", "<p>a ^b c^ d</p>\n");
    CHECK_HTML("cerca de ~5 km~ daqui", "<p>cerca de ~5 km~ daqui</p>\n");
    CHECK_HTML("a ~~~não~~~ b", "<p>a ~~~não~~~ b</p>\n");
    CHECK_HTML("**negrito ==e destaque==**",
               "<p><strong>negrito <mark>e destaque</mark></strong></p>\n");
    CHECK_HTML("x^*y*^", "<p>x<sup><em>y</em></sup></p>\n");
    // Só com MD_GFM, ~x~ é tachado (como no GitHub).
    check_html(arena, "~a~", MD_GFM, "<p><del>a</del></p>\n", __LINE__);
    arena_destroy(arena);
}

TEST(test_dialect_cloze)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("O prazo é de {{10 dias}}.",
               "<p>O prazo é de <span class=\"lacuna\">10 dias</span>.</p>\n");
    CHECK_HTML("{{Montesquieu::autor}} escreveu",
               "<p><span class=\"lacuna\" title=\"autor\">Montesquieu</span> escreveu</p>\n");
    // Texto cru, como um code span; os espaços das pontas saem e os de dentro viram um.
    CHECK_HTML("{{ *a*  b\nc :: dica  longa }}",
               "<p><span class=\"lacuna\" title=\"dica longa\">*a* b c</span></p>\n");
    CHECK_HTML("{{a::b::c}}", "<p><span class=\"lacuna\" title=\"b::c\">a</span></p>\n");
    // Fecha no primeiro }}.
    CHECK_HTML("{{a}}}", "<p><span class=\"lacuna\">a</span>}</p>\n");
    CHECK_HTML("{{a {{b}} c}}", "<p><span class=\"lacuna\">a {{b</span> c}}</p>\n");
    // Sem resposta ou sem fechamento: texto.
    CHECK_HTML("{{}} e {{ }} e {{::dica}}", "<p>{{}} e {{ }} e {{::dica}}</p>\n");
    CHECK_HTML("{{a} e {b}", "<p>{{a} e {b}</p>\n");
    CHECK_HTML("{{a} e {b}}", "<p><span class=\"lacuna\">a} e {b</span></p>\n");
    // A barra antes da abertura a desfaz.
    CHECK_HTML("\\{{a}}", "<p>{{a}}</p>\n");
    CHECK_HTML("`{{a}}` e $\\{x\\}$",
               "<p><code>{{a}}</code> e <span class=\"math\">\\{x\\}</span></p>\n");
    CHECK_HTML("**{{a}}** e [{{b}}](c)",
               "<p><strong><span class=\"lacuna\">a</span></strong> e <a href=\"c\"><span "
               "class=\"lacuna\">b</span></a></p>\n");
    // O intervalo cobre as chaves.
    Md_Document doc = md_parse(arena, S8("x {{a::b}} y"), MD_CONCURSEIRO);
    const Md_Node *cloze =
        doc.root != nullptr && doc.root->first != nullptr && doc.root->first->first != nullptr
            ? doc.root->first->first->next
            : nullptr;
    CHECK(cloze != nullptr && cloze->type == MD_CLOZE && cloze->begin == 2 && cloze->end == 10);
    // Sem MD_EXTENSOES, é texto.
    check_html(arena, "{{a}}", MD_GFM, "<p>{{a}}</p>\n", __LINE__);
    arena_destroy(arena);
}

TEST(test_dialect_spans)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("o [vedado]{.erro} e o [permitido]{.certo}",
               "<p>o <span class=\"erro\">vedado</span> e o <span class=\"certo\">permitido</span>"
               "</p>\n");
    CHECK_HTML("[a]{.marca} [b]{ .marca  .info } [STF]{.etiqueta .alerta} [c]{.etiqueta}",
               "<p><span class=\"marca\">a</span> <span class=\"marca info\">b</span> <span "
               "class=\"etiqueta alerta\">STF</span> <span class=\"etiqueta\">c</span></p>\n");
    CHECK_HTML("[**a** e *b*]{.suave}",
               "<p><span class=\"suave\"><strong>a</strong> e <em>b</em></span></p>\n");
    // Links dentro e fora.
    CHECK_HTML("[[a](u) b]{.erro}", "<p><span class=\"erro\"><a href=\"u\">a</a> b</span></p>\n");
    CHECK_HTML("[[a]{.erro} b](u)", "<p><a href=\"u\"><span class=\"erro\">a</span> b</a></p>\n");
    CHECK_HTML("[a]{.info}\n\n[a]: /x", "<p><span class=\"info\">a</span></p>\n");
    // Classe desconhecida, repetida, combinação inválida, vazio, espaço antes: tudo texto.
    CHECK_HTML("[a]{.azul} [b]{.erro .certo} [c]{.marca .etiqueta} [d]{} [e] {.erro} [f]{.erro",
               "<p>[a]{.azul} [b]{.erro .certo} [c]{.marca .etiqueta} [d]{} [e] {.erro} "
               "[f]{.erro</p>\n");
    CHECK_HTML("![a](b.png){.erro}", "<p><img src=\"b.png\" alt=\"a\" />{.erro}</p>\n");
    // Sem MD_EXTENSOES, é texto.
    check_html(arena, "[a]{.erro}", MD_GFM, "<p>[a]{.erro}</p>\n", __LINE__);
    arena_destroy(arena);
}

TEST(test_dialect_callouts)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("> [!nota]\n> Texto.", "<div class=\"chamada nota\">\n<p>Texto.</p>\n</div>\n");
    CHECK_HTML("> [!DICA] Use *isto*\n> Texto.",
               "<div class=\"chamada dica\">\n<p class=\"titulo\">Use "
               "<em>isto</em></p>\n<p>Texto.</p>\n</div>\n");
    CHECK_HTML("> [!pergunta]- Quanto é 2+2?\n> > [!resposta]+\n> > Quatro.\n",
               "<div class=\"chamada pergunta fechada\">\n<p class=\"titulo\">Quanto é 2+2?</p>\n"
               "<div class=\"chamada resposta aberta\">\n<p>Quatro.</p>\n</div>\n</div>\n");
    CHECK_HTML("> [!Atenção] Prazo\n",
               "<div class=\"chamada atencao\">\n<p class=\"titulo\">Prazo</p>\n</div>\n");
    CHECK_HTML("> [!WARNING]\n> Cuidado.",
               "<div class=\"chamada atencao\">\n<p>Cuidado.</p>\n</div>\n");
    CHECK_HTML(
        "> [!caution]\n> - um\n> - dois\n",
        "<div class=\"chamada cuidado\">\n<ul>\n<li>um</li>\n<li>dois</li>\n</ul>\n</div>\n");
    // Cartões e testes: os nomes, sem caixa nem acento.
    CHECK_HTML("> [!Cartão] Frente\n> Verso.",
               "<div class=\"chamada cartao\">\n<p class=\"titulo\">Frente</p>\n<p>Verso.</p>\n"
               "</div>\n");
    CHECK_HTML("> [!flashcard] F\n",
               "<div class=\"chamada cartao\">\n<p class=\"titulo\">F</p>\n</div>\n");
    CHECK_HTML("> [!quiz] Q\n> - [ ] a\n> - [x] b\n",
               "<div class=\"chamada teste\">\n<p class=\"titulo\">Q</p>\n<ul>\n<li><input "
               "type=\"checkbox\" disabled=\"\" /> a</li>\n<li><input type=\"checkbox\" "
               "checked=\"\" disabled=\"\" /> b</li>\n</ul>\n</div>\n");
    // Tipo desconhecido: continua uma citação comum.
    CHECK_HTML("> [!foo] x\n", "<blockquote>\n<p>[!foo] x</p>\n</blockquote>\n");
    CHECK_HTML("> [!nota]x\n", "<blockquote>\n<p>[!nota]x</p>\n</blockquote>\n");
    // Sem MD_EXTENSOES, também.
    check_html(arena, "> [!nota]\n> a", MD_GFM, "<blockquote>\n<p>[!nota]\na</p>\n</blockquote>\n",
               __LINE__);
    arena_destroy(arena);
}

TEST(test_dialect_front_matter)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("---\ntitulo: Crase\ntags: [lp]\n---\n# Crase\n",
               "<pre class=\"front-matter\">titulo: Crase\ntags: [lp]\n</pre>\n<h1>Crase</h1>\n");
    CHECK_HTML("---\na: 1\n...\ntexto", "<pre class=\"front-matter\">a: 1\n</pre>\n<p>texto</p>\n");
    // Sem fechamento: não é front matter.
    CHECK_HTML("---\na: 1\n", "<hr />\n<p>a: 1</p>\n");
    // Só no começo.
    CHECK_HTML("x\n\n---\na\n---\n", "<p>x</p>\n<hr />\n<h2>a</h2>\n");
    // Só um mapa de chave: valor (a regra do pandoc): uma nota que começa com uma linha horizontal
    // não some até a próxima.
    CHECK_HTML("---\n\n# Título\n\nTexto importante.\n\n---\n\nFim.\n",
               "<hr />\n<h1>Título</h1>\n<p>Texto importante.</p>\n<hr />\n<p>Fim.</p>\n");
    CHECK_HTML("---\n# Título\n---\n", "<hr />\n<h1>Título</h1>\n<hr />\n");
    CHECK_HTML("---\nTexto\n---\n", "<hr />\n<h2>Texto</h2>\n");
    CHECK_HTML("---\n---\n", "<hr />\n<hr />\n");
    CHECK_HTML("---\nchave:valor\n---\n", "<hr />\n<h2>chave:valor</h2>\n");
    CHECK_HTML("---\n  a: 1\n---\n", "<hr />\n<h2>a: 1</h2>\n");
    // Continuações (recuo, listas), comentários e linhas em branco dentro do mapa.
    CHECK_HTML("---\n# os dados\ntags:\n- lp\n- crase\n\nfonte: https://a.b\nobs: |\n  linha\n"
               "...\nok",
               "<pre class=\"front-matter\"># os dados\ntags:\n- lp\n- crase\n\nfonte: "
               "https://a.b\nobs: |\n  linha\n</pre>\n<p>ok</p>\n");
    arena_destroy(arena);
}

TEST(test_dialect_images)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("![mapa](mapa.png){largura=60% alinhar=centro}",
               "<p><img src=\"mapa.png\" alt=\"mapa\" width=\"60%\" align=\"center\" /></p>\n");
    CHECK_HTML("![a](b.png \"t\"){largura=320px altura=200}",
               "<p><img src=\"b.png\" alt=\"a\" title=\"t\" width=\"320\" height=\"200\" /></p>\n");
    // Atributo inválido: tudo fica texto.
    CHECK_HTML("![a](b.png){largura=60 cor=azul}",
               "<p><img src=\"b.png\" alt=\"a\" />{largura=60 cor=azul}</p>\n");
    CHECK_HTML("![a](b.png){largura=150%}",
               "<p><img src=\"b.png\" alt=\"a\" />{largura=150%}</p>\n");
    CHECK_HTML("![a](b.png) {largura=60%}",
               "<p><img src=\"b.png\" alt=\"a\" /> {largura=60%}</p>\n");
    CHECK_HTML("[link](x){largura=60%}", "<p><a href=\"x\">link</a>{largura=60%}</p>\n");
    arena_destroy(arena);
}

TEST(test_dialect_html)
{
    Arena *arena = arena_create(0);
    CHECK_HTML("H<sub>2</sub>O, x<sup>2</sup>, <mark>m</mark>, <kbd>Ctrl</kbd>, <u>u</u>",
               "<p>H<sub>2</sub>O, x<sup>2</sup>, <mark>m</mark>, <kbd>Ctrl</kbd>, <u>u</u></p>\n");
    CHECK_HTML("um<br>dois<br/>três", "<p>um<br />\ndois<br />\ntrês</p>\n");
    CHECK_HTML("<img src=\"a.png\" width=\"50%\" alt=\"A\" align=\"right\">",
               "<p><img src=\"a.png\" alt=\"A\" width=\"50%\" align=\"right\" /></p>\n");
    // O resto vira texto.
    CHECK_HTML("<script>alert(1)</script>", "<p>&lt;script&gt;alert(1)&lt;/script&gt;</p>\n");
    CHECK_HTML("a <span style=\"x\">b</span>",
               "<p>a &lt;span style=&quot;x&quot;&gt;b&lt;/span&gt;</p>\n");
    CHECK_HTML("<div>\n*oi*\n</div>", "<p>&lt;div&gt;\n<em>oi</em>\n&lt;/div&gt;</p>\n");
    // Comentários somem.
    CHECK_HTML("a <!-- oculto --> b", "<p>a  b</p>\n");
    CHECK_HTML("<!-- só isto -->\n\ntexto", "<p>texto</p>\n");
    // Sem par: texto.
    CHECK_HTML("<sub>a", "<p>&lt;sub&gt;a</p>\n");
    CHECK_HTML("a</sup>", "<p>a&lt;/sup&gt;</p>\n");
    CHECK_HTML("<sub>a<sup>b</sub>", "<p><sub>a&lt;sup&gt;b</sub></p>\n");
    // <details> com <summary> vira uma chamada recolhível.
    CHECK_HTML("<details>\n<summary>Resposta</summary>\n\nÉ **42**.\n\n</details>\n",
               "<div class=\"chamada detalhes fechada\">\n<p class=\"titulo\">Resposta</p>\n<p>É "
               "<strong>42</strong>.</p>\n</div>\n");
    CHECK_HTML("<details open><summary>T</summary>corpo</details>",
               "<div class=\"chamada detalhes aberta\">\n<p "
               "class=\"titulo\">T</p>\n<p>corpo</p>\n</div>\n");
    CHECK_HTML("<details>\n<summary>A</summary>\n\n<details>\n<summary>B</summary>\n\nx\n\n</"
               "details>\n\n</details>\n",
               "<div class=\"chamada detalhes fechada\">\n<p class=\"titulo\">A</p>\n"
               "<div class=\"chamada detalhes fechada\">\n<p "
               "class=\"titulo\">B</p>\n<p>x</p>\n</div>\n</div>\n");
    CHECK_HTML("<details>\n\nsem fim\n", "<p>&lt;details&gt;</p>\n<p>sem fim</p>\n");
    arena_destroy(arena);
}

TEST(test_dialect_misc)
{
    Arena *arena = arena_create(0);
    // Gráfico: só um bloco de código com info "grafico".
    CHECK_HTML("```grafico\n{\"tipo\": \"barras\"}\n```\n",
               "<pre><code class=\"language-grafico\">{&quot;tipo&quot;: "
               "&quot;barras&quot;}\n</code></pre>\n");
    // Tarefas e rodapés (GFM) no dialeto.
    CHECK_HTML("- [ ] estudar\n- [x] revisar\n",
               "<ul>\n<li><input type=\"checkbox\" disabled=\"\" /> estudar</li>\n"
               "<li><input type=\"checkbox\" checked=\"\" disabled=\"\" /> revisar</li>\n</ul>\n");
    CHECK_HTML(
        "Lei[^1].\n\n[^1]: Lei 8.112/90.\n",
        "<p>Lei<sup class=\"footnote-ref\"><a href=\"#fn-1\" id=\"fnref-1\" "
        "data-footnote-ref>1</a></sup>.</p>\n"
        "<section class=\"footnotes\" data-footnotes>\n<ol>\n<li id=\"fn-1\">\n"
        "<p>Lei 8.112/90. <a href=\"#fnref-1\" class=\"footnote-backref\" data-footnote-backref "
        "data-footnote-backref-idx=\"1\" aria-label=\"Back to reference 1\">↩</a></p>\n"
        "</li>\n</ol>\n</section>\n");
    CHECK_HTML("| a | b |\n|:-|-:|\n| $x|y$ | 2 |\n",
               "<table>\n<thead>\n<tr>\n<th align=\"left\">a</th>\n<th "
               "align=\"right\">b</th>\n</tr>\n</thead>\n"
               "<tbody>\n<tr>\n<td align=\"left\">$x</td>\n<td "
               "align=\"right\">y$</td>\n</tr>\n</tbody>\n</table>\n");
    arena_destroy(arena);
}

// ---- A árvore: tipos, campos e intervalos -----------------------------------------------------

static Md_Node *find_node(Md_Node *root, Md_Node_Type type, u32 nth)
{
    Md_Walk walk = md_walk_begin(root);
    while (md_walk_next(&walk)) {
        if (walk.entering && walk.node->type == type) {
            if (nth == 0) {
                return walk.node;
            }
            nth--;
        }
    }
    return nullptr;
}

// A raiz de um documento que tem de ter dado certo (os textos dos testes são pequenos).
static Md_Node *must_root(Md_Document doc)
{
    if (doc.root == nullptr) {
        fprintf(stderr, "md_parse falhou: %.*s\n", (int) doc.error.len,
                (const char *) doc.error.data);
        exit(1);
    }
    return doc.root;
}

static Str8 node_source(Md_Document doc, const Md_Node *node)
{
    return str8_substr(doc.source, node->begin, node->end);
}

// Todo intervalo cabe na origem e no do pai (as notas de rodapé, movidas para o fim, estão dentro
// do documento, que cobre tudo), e irmãos não se sobrepõem (cada byte é de um nó só, menos as
// notas de rodapé, que saem da ordem do texto).
static bool check_ranges(Md_Document doc)
{
    bool ok = true;
    Md_Walk walk = md_walk_begin(doc.root);
    while (md_walk_next(&walk)) {
        Md_Node *n = walk.node;
        if (!walk.entering) {
            continue;
        }
        if (n->begin > n->end || n->end > doc.source.len) {
            ok = false;
        }
        if (n->parent != nullptr && (n->begin < n->parent->begin || n->end > n->parent->end)) {
            ok = false;
        }
        if (n->prev != nullptr && n->type != MD_FOOTNOTE_DEF && n->prev->end > n->begin) {
            ok = false;
        }
    }
    return ok;
}

TEST(test_tree)
{
    Arena *arena = arena_create(0);
    Str8 text = S8("# Título *x*\n\n> - item **forte** [link](http://a.b \"t\")\n> - `code`\n\n"
                   "| a | b |\n|---|:-:|\n| 1 | 2 |\n");
    Md_Document doc = md_parse(arena, text, MD_CONCURSEIRO);
    CHECK(doc.root != nullptr && doc.error.len == 0);
    if (doc.root == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(check_ranges(doc));
    Md_Node *heading = find_node(doc.root, MD_HEADING, 0);
    CHECK(heading != nullptr && heading->heading.level == 1);
    CHECK_STR8(node_source(doc, heading), S8("# Título *x*"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_EMPH, 0)), S8("*x*"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_STRONG, 0)), S8("**forte**"));
    Md_Node *link = find_node(doc.root, MD_LINK, 0);
    CHECK_STR8(node_source(doc, link), S8("[link](http://a.b \"t\")"));
    CHECK_STR8(link->link.url, S8("http://a.b"));
    CHECK_STR8(link->link.title, S8("t"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_CODE, 0)), S8("`code`"));
    Md_Node *list = find_node(doc.root, MD_LIST, 0);
    CHECK(list != nullptr && list->list.tight && !list->list.ordered && list->list.marker == '-');
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_ITEM, 1)), S8("- `code`"));
    Md_Node *quote = find_node(doc.root, MD_BLOCK_QUOTE, 0);
    CHECK_STR8(node_source(doc, quote),
               S8("> - item **forte** [link](http://a.b \"t\")\n> - `code`"));
    Md_Node *table = find_node(doc.root, MD_TABLE, 0);
    CHECK(table != nullptr && table->table.columns == 2 &&
          table->table.align[1] == MD_ALIGN_CENTER);
    CHECK_STR8(node_source(doc, table), S8("| a | b |\n|---|:-:|\n| 1 | 2 |"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_TABLE_CELL, 3)), S8("2"));
    CHECK_STR8(find_node(doc.root, MD_TABLE_CELL, 3)->first->text, S8("2"));

    // Textos vizinhos se fundem; o intervalo cobre o escape.
    doc = md_parse(arena, S8("a\\*b &amp; c"), 0);
    Md_Node *paragraph = find_node(doc.root, MD_PARAGRAPH, 0);
    CHECK(paragraph->first == paragraph->last && paragraph->first->type == MD_TEXT);
    CHECK_STR8(paragraph->first->text, S8("a*b & c"));
    CHECK_STR8(node_source(doc, paragraph->first), S8("a\\*b &amp; c"));

    // Chamada: tipo, recolhimento e título.
    doc = md_parse(arena, S8("> [!exemplo]+ Título\n> corpo"), MD_CONCURSEIRO);
    Md_Node *callout = find_node(doc.root, MD_CALLOUT, 0);
    CHECK(callout != nullptr && callout->callout.kind == MD_CALLOUT_EXEMPLO &&
          callout->callout.fold == MD_FOLD_OPEN);
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_CALLOUT_TITLE, 0)), S8("Título"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_PARAGRAPH, 0)), S8("corpo"));
    CHECK(check_ranges(doc));

    // Matemática e imagem com atributos.
    doc = md_parse(arena, S8("$x^2$ ![i](a.png){largura=40%}"), MD_CONCURSEIRO);
    Md_Node *math = find_node(doc.root, MD_MATH, 0);
    CHECK_STR8(math->text, S8("x^2"));
    CHECK_STR8(node_source(doc, math), S8("$x^2$"));
    Md_Node *image = find_node(doc.root, MD_IMAGE, 0);
    CHECK(image->link.attrs.width.value == 40 && image->link.attrs.width.unit == MD_UNIT_PERCENT);
    CHECK_STR8(node_source(doc, image), S8("![i](a.png){largura=40%}"));

    // Rodapé: número, contagem e a definição no fim.
    doc = md_parse(arena, S8("[^b] [^a] [^b]\n\n[^a]: A\n[^b]: B\n"), MD_GFM);
    Md_Node *last = must_root(doc)->last;
    CHECK(last->type == MD_FOOTNOTE_DEF && str8_equal(last->footnote.label, S8("a")) &&
          last->footnote.number == 2 && last->footnote.ref_count == 1);
    CHECK(last->prev->type == MD_FOOTNOTE_DEF && last->prev->footnote.ref_count == 2);
    Md_Node *ref = find_node(doc.root, MD_FOOTNOTE_REF, 2);
    CHECK(ref->footnote_ref.number == 1 && ref->footnote_ref.ordinal == 2);
    CHECK(check_ranges(doc));

    // Front matter.
    doc = md_parse(arena, S8("---\r\nx: 1\r\n---\r\ntexto"), MD_CONCURSEIRO);
    CHECK(must_root(doc)->first->type == MD_FRONT_MATTER);
    CHECK_STR8(must_root(doc)->first->text, S8("x: 1\n"));
    CHECK(check_ranges(doc));

    // Percurso: pular os filhos.
    doc = md_parse(arena, S8("*a* b"), 0);
    Md_Walk walk = md_walk_begin(doc.root);
    u32 events = 0;
    while (md_walk_next(&walk)) {
        events++;
        if (walk.entering && walk.node->type == MD_EMPH) {
            md_walk_skip_children(&walk);
        }
    }
    CHECK_EQ_INT(events, 8); // documento, parágrafo, ênfase, texto: entrada e saída
    arena_destroy(arena);
}

// ---- Entrada hostil ---------------------------------------------------------------------------

TEST(test_hostile)
{
    Arena *arena = arena_create(0);
    // UTF-8 quebrado e NUL viram U+FFFD.
    const u8 bad[] = {'a',  0xFF, 'b',  0x00, 'c',  0xE2, 0x82,
                      '\n', 0xF0, 0x9F, 0x92, 0xA9, 0xC0, 0x80};
    Md_Document doc = md_parse(arena, str8(bad, sizeof(bad)), MD_CONCURSEIRO);
    CHECK(utf8_is_valid(doc.source));
    CHECK_STR8(doc.source, S8("a\xEF\xBF\xBD"
                              "b\xEF\xBF\xBD"
                              "c\xEF\xBF\xBD\n\xF0\x9F\x92\xA9\xEF\xBF\xBD\xEF\xBF\xBD"));
    CHECK(check_ranges(doc));
    CHECK_STR8(md_to_html(arena, S8("&#0; &#xD800; &#1114112;"), 0),
               S8("<p>\xEF\xBF\xBD \xEF\xBF\xBD \xEF\xBF\xBD</p>\n"));
    // BOM no começo.
    CHECK_STR8(md_to_html(arena, S8("\xEF\xBB\xBF# t"), 0), S8("<h1>t</h1>\n"));
    // Vazio e só espaço.
    CHECK_STR8(md_to_html(arena, S8(""), MD_CONCURSEIRO), S8(""));
    CHECK_STR8(md_to_html(arena, S8("\n\n  \n\t"), MD_CONCURSEIRO), S8(""));
    // Fins de linha \r e \r\n.
    CHECK_STR8(md_to_html(arena, S8("a\r\nb\rc\r\n\r\n- d"), 0),
               S8("<p>a\nb\nc</p>\n<ul>\n<li>d</li>\n</ul>\n"));

    // Aninhamento fundo: contêineres até MD_MAX_NESTING; o resto vira texto.
    Md_Buf deep = {.arena = arena};
    for (u32 i = 0; i < 1000; i++) {
        md_buf_put(&deep, (const u8 *) "> ", 2);
    }
    md_buf_put(&deep, (const u8 *) "fim", 3);
    doc = md_parse(arena, md_buf_str(&deep), MD_CONCURSEIRO);
    u32 depth = 0;
    u32 max_depth = 0;
    Md_Walk walk = md_walk_begin(doc.root);
    while (md_walk_next(&walk)) {
        depth += walk.entering ? 1 : 0;
        max_depth = MAX(max_depth, depth);
        depth -= walk.entering ? 0 : 1;
    }
    CHECK(max_depth <= MD_MAX_NESTING + 3);
    CHECK(max_depth >= MD_MAX_NESTING);
    CHECK(check_ranges(doc));

    // Listas fundas.
    deep = (Md_Buf) {.arena = arena};
    for (u32 i = 0; i < 300; i++) {
        for (u32 k = 0; k < i * 2; k++) {
            md_buf_putc(&deep, ' ');
        }
        md_buf_put(&deep, (const u8 *) "- a\n", 4);
    }
    doc = md_parse(arena, md_buf_str(&deep), MD_CONCURSEIRO);
    max_depth = 0;
    depth = 0;
    walk = md_walk_begin(doc.root);
    while (md_walk_next(&walk)) {
        depth += walk.entering ? 1 : 0;
        max_depth = MAX(max_depth, depth);
        depth -= walk.entering ? 0 : 1;
    }
    CHECK(max_depth <= MD_MAX_NESTING + 3);

    // Ênfases e imagens fundas: até MD_MAX_INLINE_NESTING; o resto fica texto.
    deep = (Md_Buf) {.arena = arena};
    for (u32 i = 0; i < 500; i++) {
        md_buf_put(&deep, (const u8 *) "*a ", 3);
    }
    for (u32 i = 0; i < 500; i++) {
        md_buf_put(&deep, (const u8 *) " b*", 3);
    }
    for (u32 i = 0; i < 300; i++) {
        md_buf_put(&deep, (const u8 *) "![", 2);
    }
    for (u32 i = 0; i < 300; i++) {
        md_buf_put(&deep, (const u8 *) "](u)", 4);
    }
    doc = md_parse(arena, md_buf_str(&deep), MD_CONCURSEIRO);
    max_depth = 0;
    depth = 0;
    walk = md_walk_begin(doc.root);
    while (md_walk_next(&walk)) {
        depth += walk.entering ? 1 : 0;
        max_depth = MAX(max_depth, depth);
        depth -= walk.entering ? 0 : 1;
    }
    CHECK(max_depth <= MD_MAX_INLINE_NESTING + 3);
    CHECK(check_ranges(doc));

    // Achados do fuzzer e da varredura de mutações: intervalos que saíam da origem.
    static const char *const found[] = {
        "1. [ ]  \n\niiiiii+*",    "- [x]", "- [ ] \t", "-\n\t<details></details>~",
        "-\n\t\tcode\n\n\t\tmore",
    };
    for (u32 k = 0; k < ARRAY_COUNT(found); k++) {
        for (Md_Options options = 0; options < 4; options++) {
            CHECK(check_ranges(md_parse(arena, str8_cstr(found[k]), options)));
        }
    }

    // A chamada de <details> acaba no </details>; o que vem depois no mesmo bloco é outro nó.
    doc = md_parse(arena, S8("<details open><summary>R</summary>corpo</details> depois\n"),
                   MD_CONCURSEIRO);
    CHECK(check_ranges(doc));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_CALLOUT, 0)),
               S8("<details open><summary>R</summary>corpo</details>"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_PARAGRAPH, 1)), S8("depois"));
    doc = md_parse(arena, S8("<details>\n\ncorpo\n\n</details> depois\n"), MD_CONCURSEIRO);
    CHECK(check_ranges(doc));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_CALLOUT, 0)),
               S8("<details>\n\ncorpo\n\n</details>"));
    CHECK_STR8(node_source(doc, find_node(doc.root, MD_PARAGRAPH, 1)), S8("depois"));
    // Grande demais.
    Md_Document big = md_parse(arena, str8(bad, MD_MAX_SOURCE + 1), 0);
    CHECK(big.root == nullptr && big.error.len > 0);
    arena_destroy(arena);
}

// ---- Desempenho: os casos patológicos do cmark (test/pathological_tests.py) -------------------
//
// Cada caso é medido com n e com 4n repetições: linear dá 4 vezes o tempo, quadrático dá 16. Um
// tamanho só não separa os dois (o quadrático pequeno cabe em qualquer limite de tempo).

typedef struct Pathological {
    const char *name;
    const char *prefix;
    const char *repeat;
    const char *suffix;
    u32 count; // o 4n; o n é count / 4
} Pathological;

#define TEST_SUB_40                                                                              \
    "<sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub>" \
    "<sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub>" \
    "<sub><sub><sub><sub>"

static const Pathological test_pathological[] = {
    {"ênfases aninhadas", "", "*a **a ", "", 30000},
    {"ênfases sem abertura", "", "a_ ", "", 30000},
    {"ênfases sem fechamento", "", "_a ", "", 30000},
    {"fechamentos de link sem abertura", "", "a]", "", 30000},
    {"aberturas de link sem fechamento", "", "[a", "", 30000},
    {"aberturas e fechamentos trocados", "", "*a_ ", "", 30000},
    {"aberturas e fechamentos múltiplos de 3", "a**b", "c* ", "", 30000},
    {"links e ênfases", "", "[ a_", "", 30000},
    {"[ (](", "", "[ (](", "", 30000},
    {"colchetes aninhados", "", "[", "a", 30000},
    {"colchetes aninhados (fecho)", "a", "]", "", 30000},
    {"citações aninhadas", "", "> ", "a", 30000},
    {"crases", "", "e`", "", 30000},
    {"links sem fim A", "", "[a](<b", "", 30000},
    {"links sem fim B", "", "[a](b", "", 30000},
    {"links sem fim C", "", "[a](b \"", "", 30000},
    {"<!-- sem fim", "</", "<!--", "", 30000},
    {"<? sem fim", "", "<?", "", 30000},
    {"<!A sem fim", "", "<!A ", "", 30000},
    {"<![CDATA[ sem fim", "", "<![CDATA[", "", 30000},
    {"autolinks sem fim", "", "<a", "", 30000},
    {"$ sem fechamento", "", "$a ", "", 30000},
    {"$$ sem fechamento", "", "$$a", "", 30000},
    {"^ e ~ com espaço", "", "^a ~b ", "", 30000},
    {"== sem par", "", "==a ", "", 30000},
    {"{{ sem fechamento", "", "{{a ", "", 30000},
    {"{{ com o fechamento no fim", "", "{{a ", "}}", 30000},
    {"}} sem abertura", "", "a}} ", "", 30000},
    {"spans sem fechamento", "", "[a]{.erro ", "", 30000},
    {"spans aninhados", "", "[", "a]{.info}", 30000},
    {"tabela larga", "| a |\n|---|\n", "| x ", "|\n", 30000},
    {"linhas de tabela", "| a | b |\n|---|---|\n", "|x|\n", "", 30000},
    {"e-mails", "", "a@b@c.", "", 30000},
    {"www", "", "www.a_b.c ", "", 30000},
    {"rodapés", "[^1]: a\n\n", "[^1]", "", 30000},
    {"referências", "", "[a]: b\n", "", 30000},
    {"itens de lista", "", "- a\n", "", 30000},
    {"<details> sem fim", "", "<details>\n\n", "", 30000},
    {"<details> aninhados", "<details>\n\n<details>\n\n<details>\n\n", "</details>\n\n", "", 30000},
    {"</sub> além da altura máxima", TEST_SUB_40 "x", "</sub>", "", 30000},
    {"aberturas de imagem sem fecho", "", "![", "", 30000},
};

static Str8 test_pathological_input(Arena *arena, const Pathological *t, u32 count)
{
    Md_Buf in = {.arena = arena};
    html_put(&in, t->prefix);
    for (u32 i = 0; i < count; i++) {
        html_put(&in, t->repeat);
    }
    html_put(&in, t->suffix);
    return md_buf_str(&in);
}

// O tempo de md_parse sobre `text`, numa arena temporária.
static f64 test_parse_time(Arena *arena, Str8 text)
{
    TempArena temp = temp_begin(arena);
    f64 start = test_now();
    Md_Document doc = md_parse(temp.arena, text, MD_CONCURSEIRO);
    f64 elapsed = test_now() - start;
    CHECK(doc.root != nullptr);
    temp_end(temp);
    return elapsed;
}

TEST(test_performance)
{
    Arena *arena = arena_create(0);
    // Sanitizers, -O0 e outros processos na máquina: o limite é folgado (cada caso leva menos de
    // 0,3 s); o crescimento é o que separa o quadrático, que com 30 000 repetições ainda pode
    // caber em segundos. Medido em debug, todos os casos lineares ficam entre 3,6 e 4,4 vezes;
    // a folga de 5 ms cobre os que levam menos de 1 ms.
    const f64 limit = 5.0;
    const f64 growth = 8.0;
    const f64 slack = 0.005;
    f64 slowest = 0;
    const char *slowest_name = "";
    f64 steepest = 0;
    const char *steepest_name = "";
    for (u32 k = 0; k < ARRAY_COUNT(test_pathological); k++) {
        const Pathological *t = &test_pathological[k];
        TempArena temp = temp_begin(arena);
        Str8 small = test_pathological_input(temp.arena, t, t->count / 4);
        Str8 large = test_pathological_input(temp.arena, t, t->count);
        f64 small_time = test_parse_time(temp.arena, small);
        f64 large_time = test_parse_time(temp.arena, large);
        // Uma pausa do sistema numa das medidas não pode reprovar: antes de acusar, o menor de
        // mais duas rodadas de cada.
        for (u32 retry = 0; retry < 2 && large_time > growth * small_time + slack; retry++) {
            small_time = MIN(small_time, test_parse_time(temp.arena, small));
            large_time = MIN(large_time, test_parse_time(temp.arena, large));
        }
        f64 ratio = large_time / MAX(small_time, 1e-6);
        if (large_time > limit || large_time > growth * small_time + slack) {
            fprintf(stderr, "  lento: %s (%llu e %llu bytes): %.3f e %.3f s (%.1f vezes)\n",
                    t->name, (unsigned long long) small.len, (unsigned long long) large.len,
                    small_time, large_time, ratio);
        }
        CHECK(large_time <= limit);
        CHECK(large_time <= growth * small_time + slack);
        if (large_time > slowest) {
            slowest = large_time;
            slowest_name = t->name;
        }
        if (large_time > 0.02 && ratio > steepest) {
            steepest = ratio;
            steepest_name = t->name;
        }
        temp_end(temp);
    }

    fprintf(stderr,
            "  %u casos patológicos (n e 4n); o mais lento: %s, %.0f ms; o maior crescimento: %s, "
            "%.1f vezes\n",
            (u32) ARRAY_COUNT(test_pathological), slowest_name, slowest * 1000.0, steepest_name,
            steepest);

    // Uma nota de 1 MB "normal" (o texto de exemplo repetido).
    TempArena temp = temp_begin(arena);
    Str8 sample = S8("# Crase\n\nA crase é a fusão da preposição **a** com o artigo *a*. Veja a "
                     "[regra](https://exemplo.com \"regra\") e o `código` $x^2$ ==destaque==.\n\n"
                     "> [!dica] Macete\n> Troque por **ao**.\n\n- [ ] item um\n- [x] item dois\n"
                     "  1. sub\n\n| a | b |\n|:-|-:|\n| 1 | 2 |\n\n```c\nint x = 0;\n```\n\n"
                     "Nota[^1] e www.exemplo.com e fulano@exemplo.com.\n\n[^1]: Rodapé.\n\n");
    Md_Buf big = {.arena = temp.arena};
    while (big.len < MB(1)) {
        md_buf_put(&big, sample.data, (u32) sample.len);
    }
    f64 start = test_now();
    Md_Document doc = md_parse(temp.arena, md_buf_str(&big), MD_CONCURSEIRO);
    f64 elapsed = test_now() - start;
    CHECK(doc.root != nullptr);
    fprintf(stderr, "  nota de %.1f MB: %.0f ms (debug com sanitizers)\n",
            (f64) big.len / (f64) MB(1), elapsed * 1000.0);
    CHECK(elapsed <= limit);
    temp_end(temp);
    arena_destroy(arena);
}

// ---- Mutações ---------------------------------------------------------------------------------

static u64 test_rng = 0x9E3779B97F4A7C15ull;

static u64 test_random(void)
{
    test_rng = test_rng * 6364136223846793005ull + 1442695040888963407ull;
    return hash_u64(test_rng);
}

TEST(test_mutations_sweep)
{
    Arena *arena = arena_create(0);
    static const char *const pieces[] = {
        "*",      "_",           "**",          "~",         "~~",         "==",        "^",
        "$",      "$$",          "`",           "```",       "[",          "]",         "(",
        ")",      "![",          "<",           ">",         "&amp;",      "&#x41;",    "\\",
        "\n",     "\n\n",        " ",           "  ",        "\t",         "#",         "- ",
        "1. ",    "> ",          "|",           "---",       ":",          "www.",      "http://",
        "@",      "[^1]",        "[^1]: ",      "<details>", "</details>", "<summary>", "<sub>",
        "</sub>", "<br>",        "<img src=a>", "<!--",      "-->",        "[!nota]",   "{",
        "}",      "largura=50%", "a",           "b",         "é",          "\xFF",      "\xE2\x82",
        "[x]",    "[ ]",         "    ",        "\r\n",      "<a",         "\"",        "'",
        "=",      "+",           "---\n",
    };
    u32 sizes[] = {8, 32, 200};
    for (u32 m = 0; m < test_mutations; m++) {
        TempArena temp = temp_begin(arena);
        Md_Buf in = {.arena = temp.arena};
        u32 n = sizes[test_random() % ARRAY_COUNT(sizes)];
        for (u32 i = 0; i < n; i++) {
            html_put(&in, pieces[test_random() % ARRAY_COUNT(pieces)]);
        }
        Md_Options options = (Md_Options) (test_random() % 4);
        Md_Document doc = md_parse(temp.arena, md_buf_str(&in), options);
        CHECK(doc.root != nullptr);
        if (!check_ranges(doc)) {
            CHECK(false);
            fprintf(stderr, "intervalo fora (opções %u): \"", options);
            for (u32 i = 0; i < in.len; i++) {
                u8 c = in.data[i];
                if (c == '\\' || c == '"') {
                    fprintf(stderr, "\\%c", c);
                } else if (c >= 0x20 && c < 0x7F) {
                    fputc(c, stderr);
                } else {
                    fprintf(stderr, "\\x%02X\"\"", c);
                }
            }
            fprintf(stderr, "\"\n");
        }
        Str8 html = render_html(temp.arena, doc.root, false);
        CHECK(utf8_is_valid(html));
        temp_end(temp);
    }
    arena_destroy(arena);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--exemplo") == 0 && i + 1 < argc) {
            test_show_example = (i32) strtol(argv[++i], nullptr, 10);
        } else if (strcmp(argv[i], "--falhas") == 0) {
            test_list_failures = true;
        } else if (strcmp(argv[i], "--mutacoes") == 0 && i + 1 < argc) {
            test_mutations = (u32) strtoul(argv[++i], nullptr, 10);
        }
    }
    RUN_TEST(test_commonmark_spec);
    RUN_TEST(test_gfm_spec);
    RUN_TEST(test_gfm_extensions);
    RUN_TEST(test_dialect_math);
    RUN_TEST(test_dialect_inline);
    RUN_TEST(test_dialect_cloze);
    RUN_TEST(test_dialect_spans);
    RUN_TEST(test_dialect_callouts);
    RUN_TEST(test_dialect_front_matter);
    RUN_TEST(test_dialect_images);
    RUN_TEST(test_dialect_html);
    RUN_TEST(test_dialect_misc);
    RUN_TEST(test_tree);
    RUN_TEST(test_hostile);
    RUN_TEST(test_performance);
    RUN_TEST(test_mutations_sweep);
    scratch_release_thread();
    return test_finish("markdown");
}
