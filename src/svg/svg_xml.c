// svg_xml.c — o XML do desenho (svg.c): o texto vira a árvore de elementos.
//
// Um leitor sem validação, de uma passada, com a pilha dos elementos abertos na própria árvore (o
// pai de cada um): nada de recursão. A declaração (<?xml ... ?>), as instruções de processamento,
// os comentários e o DOCTYPE (com o subconjunto interno) são pulados; as entidades do DOCTYPE não
// valem. As entidades do XML (&lt; &gt; &amp; &quot; &apos;), as numéricas e o &nbsp; (que o XML
// não tem, mas o SVG dentro do HTML aceita, e os modelos escrevem) são resolvidas; uma desconhecida
// fica como está. O texto só é guardado dentro dos elementos que o leem (text, tspan, title, desc,
// style); o branco entre elementos some.
//
// Recusado, com a linha: o que não começa pelo <svg>, a tag que não fecha ou fecha com outro nome,
// o atributo sem valor, sem aspas ou repetido, o comentário sem fim, o texto fora do <svg> e o
// elemento depois dele, e os limites (SVG_MAX_DEPTH, SVG_MAX_NODES).

typedef struct Svg_Xml {
    Arena *arena;
    Str8 text; // a cópia na arena: os nomes e os valores sem entidade apontam para ela
    u64 at;
    Str8 error;
    u32 node_count;
} Svg_Xml;

static u32 svg_xml_line(Str8 text, u64 at)
{
    u32 line = 1;
    for (u64 i = 0; i < at && i < text.len; i++) {
        line += text.data[i] == '\n' ? 1u : 0u;
    }
    return line;
}

BASE_PRINTF_FORMAT(3, 4) static bool svg_xml_fail(Svg_Xml *x, u64 at, const char *fmt, ...)
{
    if (x->error.len == 0) {
        // Um nome enorme citado não estica a mensagem: ela é cortada (sem partir um caractere).
        char message[1024];
        va_list args;
        va_start(args, fmt);
        vsnprintf(message, sizeof(message), fmt, args);
        va_end(args);
        Str8 text = str8_clip(str8_cstr(message), 240);
        x->error = str8_fmt(x->arena, "linha %u: %.*s%s", svg_xml_line(x->text, at), (int) text.len,
                            (const char *) text.data, text.len < strlen(message) ? "…" : "");
    }
    return false;
}

static bool svg_xml_starts(const Svg_Xml *x, const char *prefix)
{
    u64 n = strlen(prefix);
    return x->text.len - x->at >= n && memcmp(x->text.data + x->at, prefix, n) == 0;
}

// Anda até depois de `end`; false se ele não aparece.
static bool svg_xml_skip_past(Svg_Xml *x, const char *end)
{
    u64 n = strlen(end);
    for (u64 i = x->at; i + n <= x->text.len; i++) {
        if (memcmp(x->text.data + i, end, n) == 0) {
            x->at = i + n;
            return true;
        }
    }
    return false;
}

static void svg_xml_skip_space(Svg_Xml *x)
{
    while (x->at < x->text.len && svg_is_space(x->text.data[x->at])) {
        x->at++;
    }
}

static bool svg_xml_name_char(u8 c)
{
    return !svg_is_space(c) && c != '=' && c != '/' && c != '>' && c != '<' && c != '"' &&
           c != '\'' && c != '!' && c != '?';
}

static Str8 svg_xml_name(Svg_Xml *x)
{
    u64 begin = x->at;
    while (x->at < x->text.len && svg_xml_name_char(x->text.data[x->at])) {
        x->at++;
    }
    return str8_substr(x->text, begin, x->at);
}

// O nome sem o prefixo (xlink:href → href).
static Str8 svg_xml_local(Str8 name)
{
    for (u64 i = name.len; i > 0; i--) {
        if (name.data[i - 1] == ':') {
            return str8_skip(name, i);
        }
    }
    return name;
}

// `raw` com as entidades resolvidas (e, nos atributos, as quebras e tabulações como espaço, como o
// XML manda); sem nada a trocar, a própria fatia.
static Str8 svg_xml_decode(Svg_Xml *x, Str8 raw, bool attribute)
{
    bool plain = true;
    for (u64 i = 0; i < raw.len && plain; i++) {
        u8 c = raw.data[i];
        plain = c != '&' && !(attribute && (c == '\n' || c == '\t' || c == '\r'));
    }
    if (plain) {
        return raw;
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(x->arena, u8, raw.len);
    u64 n = 0;
    for (u64 i = 0; i < raw.len;) {
        u8 c = raw.data[i];
        if (attribute && (c == '\n' || c == '\t' || c == '\r')) {
            out[n++] = ' ';
            i++;
            continue;
        }
        if (c != '&') {
            out[n++] = c;
            i++;
            continue;
        }
        u64 end = i + 1;
        while (end < raw.len && end - i <= 12 && raw.data[end] != ';') {
            end++;
        }
        if (end >= raw.len || raw.data[end] != ';') {
            out[n++] = c; // sem o ;: fica como está
            i++;
            continue;
        }
        Str8 name = str8_substr(raw, i + 1, end);
        u32 codepoint = 0;
        if (str8_equal(name, S8("lt"))) {
            codepoint = '<';
        } else if (str8_equal(name, S8("gt"))) {
            codepoint = '>';
        } else if (str8_equal(name, S8("amp"))) {
            codepoint = '&';
        } else if (str8_equal(name, S8("quot"))) {
            codepoint = '"';
        } else if (str8_equal(name, S8("apos"))) {
            codepoint = '\'';
        } else if (str8_equal(name, S8("nbsp"))) {
            codepoint = 0xA0u;
        } else if (name.len >= 2 && name.data[0] == '#') {
            bool hex = name.data[1] == 'x' || name.data[1] == 'X';
            u64 value = 0;
            bool digits = name.len > (hex ? 2u : 1u);
            for (u64 k = hex ? 2 : 1; k < name.len && digits; k++) {
                u8 d = name.data[k];
                u32 v = d >= '0' && d <= '9'          ? (u32) (d - '0')
                        : hex && d >= 'a' && d <= 'f' ? (u32) (d - 'a' + 10)
                        : hex && d >= 'A' && d <= 'F' ? (u32) (d - 'A' + 10)
                                                      : 16u;
                digits = v < (hex ? 16u : 10u);
                value = value * (hex ? 16u : 10u) + v;
                digits = digits && value <= UTF8_MAX_CODEPOINT;
            }
            // Os substitutos, o NUL e o fora do Unicode viram o U+FFFD.
            if (digits) {
                codepoint =
                    value == 0 || (value >= 0xD800u && value <= 0xDFFFu) ? 0xFFFDu : (u32) value;
            }
        }
        if (codepoint == 0) {
            out[n++] = c; // desconhecida: fica como está
            i++;
            continue;
        }
        u8 bytes[4];
        u32 size = utf8_encode(codepoint, bytes);
        // A entidade tem pelo menos 4 bytes (&lt;) e nenhum caractere passa de 4: cabe no lugar.
        memcpy(out + n, bytes, size);
        n += size;
        i = end + 1;
    }
    return str8(out, n);
}

static Svg_Tag svg_xml_tag(Str8 name)
{
    static const struct {
        const char *name;
        Svg_Tag tag;
    } tags[] = {
        {"svg", SVG_TAG_SVG},
        {"g", SVG_TAG_G},
        {"a", SVG_TAG_A},
        {"switch", SVG_TAG_SWITCH},
        {"defs", SVG_TAG_DEFS},
        {"use", SVG_TAG_USE},
        {"symbol", SVG_TAG_SYMBOL},
        {"path", SVG_TAG_PATH},
        {"rect", SVG_TAG_RECT},
        {"circle", SVG_TAG_CIRCLE},
        {"ellipse", SVG_TAG_ELLIPSE},
        {"line", SVG_TAG_LINE},
        {"polyline", SVG_TAG_POLYLINE},
        {"polygon", SVG_TAG_POLYGON},
        {"text", SVG_TAG_TEXT},
        {"tspan", SVG_TAG_TSPAN},
        {"title", SVG_TAG_TITLE},
        {"desc", SVG_TAG_DESC},
        {"style", SVG_TAG_STYLE},
        {"linearGradient", SVG_TAG_LINEAR_GRADIENT},
        {"radialGradient", SVG_TAG_RADIAL_GRADIENT},
        {"stop", SVG_TAG_STOP},
        {"marker", SVG_TAG_MARKER},
    };
    for (u32 i = 0; i < ARRAY_COUNT(tags); i++) {
        if (str8_equal(name, str8_cstr(tags[i].name))) {
            return tags[i].tag;
        }
    }
    return SVG_TAG_OTHER;
}

// Os elementos cujo texto é lido.
static bool svg_xml_keeps_text(const Svg_Node *node)
{
    return node->tag == SVG_TAG_TEXT || node->tag == SVG_TAG_TSPAN || node->tag == SVG_TAG_TITLE ||
           node->tag == SVG_TAG_DESC || node->tag == SVG_TAG_STYLE;
}

static Svg_Node *svg_xml_node(Svg_Xml *x, Svg_Node *parent, u64 at)
{
    if (x->node_count >= SVG_MAX_NODES) {
        svg_xml_fail(x, at, "o desenho passa de %u elementos", SVG_MAX_NODES);
        return nullptr;
    }
    x->node_count++;
    Svg_Node *node = PUSH_STRUCT(x->arena, Svg_Node);
    node->parent = parent;
    node->line = svg_xml_line(x->text, at);
    if (parent != nullptr) {
        if (parent->last != nullptr) {
            parent->last->next = node;
        } else {
            parent->first = node;
        }
        parent->last = node;
    }
    return node;
}

static void svg_xml_text(Svg_Xml *x, Svg_Node *parent, Str8 raw, u64 at)
{
    if (parent == nullptr || !svg_xml_keeps_text(parent) || raw.len == 0) {
        return;
    }
    Svg_Node *node = svg_xml_node(x, parent, at);
    if (node != nullptr) {
        node->is_text = true;
        node->text = svg_xml_decode(x, raw, false);
    }
}

// Os atributos da tag aberta, até o > (ou />: *closed); a tag começou em `start`.
static bool svg_xml_attributes(Svg_Xml *x, Svg_Node *node, u64 start, bool *closed)
{
    Svg_Attr attrs[64];
    u32 count = 0;
    Svg_Attr *more = nullptr; // além de 64: na arena
    u32 capacity = ARRAY_COUNT(attrs);
    for (;;) {
        svg_xml_skip_space(x);
        if (x->at >= x->text.len) {
            return svg_xml_fail(x, start, "a tag <%.*s> não fecha (falta o > ou o />)",
                                (int) node->qualified.len, (const char *) node->qualified.data);
        }
        u8 c = x->text.data[x->at];
        if (c == '>') {
            x->at++;
            break;
        }
        if (c == '/' && svg_xml_starts(x, "/>")) {
            x->at += 2;
            *closed = true;
            break;
        }
        u64 name_at = x->at;
        Str8 qualified = svg_xml_name(x);
        if (qualified.len == 0) {
            // O caractere inteiro (o texto é UTF-8 válido: svg_parse).
            UTF8Decode bad = utf8_decode(x->text.data + x->at, x->text.len - x->at);
            return svg_xml_fail(x, x->at, "caractere inesperado '%.*s' na tag <%.*s>",
                                (int) bad.size, (const char *) x->text.data + x->at,
                                (int) node->qualified.len, (const char *) node->qualified.data);
        }
        svg_xml_skip_space(x);
        if (x->at >= x->text.len || x->text.data[x->at] != '=') {
            return svg_xml_fail(x, name_at, "o atributo %.*s não tem valor (%.*s=\"...\")",
                                (int) qualified.len, (const char *) qualified.data,
                                (int) qualified.len, (const char *) qualified.data);
        }
        x->at++;
        svg_xml_skip_space(x);
        u8 quote = x->at < x->text.len ? x->text.data[x->at] : 0;
        if (quote != '"' && quote != '\'') {
            return svg_xml_fail(x, name_at, "o valor do atributo %.*s precisa de aspas",
                                (int) qualified.len, (const char *) qualified.data);
        }
        u64 value_begin = ++x->at;
        while (x->at < x->text.len && x->text.data[x->at] != quote) {
            x->at++;
        }
        if (x->at >= x->text.len) {
            return svg_xml_fail(x, name_at, "o valor do atributo %.*s não fecha as aspas",
                                (int) qualified.len, (const char *) qualified.data);
        }
        Str8 raw = str8_substr(x->text, value_begin, x->at);
        x->at++;
        Str8 local = svg_xml_local(qualified);
        // xmlns e xmlns:prefixo não são atributos do desenho.
        if (str8_equal(qualified, S8("xmlns")) || str8_starts_with(qualified, S8("xmlns:"))) {
            continue;
        }
        Svg_Attr *list = more != nullptr ? more : attrs;
        for (u32 i = 0; i < count; i++) {
            if (str8_equal(list[i].name, local)) {
                return svg_xml_fail(x, name_at, "o atributo %.*s aparece duas vezes",
                                    (int) local.len, (const char *) local.data);
            }
        }
        if (count == capacity) {
            capacity *= 2;
            Svg_Attr *grown = PUSH_ARRAY_NO_ZERO(x->arena, Svg_Attr, capacity);
            memcpy(grown, list, sizeof(Svg_Attr) * count);
            more = grown;
            list = grown;
        }
        list[count++] = (Svg_Attr) {local, svg_xml_decode(x, raw, true)};
    }
    if (count > 0) {
        node->attrs = PUSH_ARRAY_NO_ZERO(x->arena, Svg_Attr, count);
        memcpy(node->attrs, more != nullptr ? more : attrs, sizeof(Svg_Attr) * count);
        node->attr_count = count;
    }
    node->id = str8_trim(svg_attr(node, S8("id")));
    node->classes = svg_attr(node, S8("class"));
    return true;
}

// Guarda os ids na tabela do documento (o primeiro de cada id vale).
static void svg_xml_index(Svg_Xml *x, Svg_Document *doc)
{
    u32 capacity = 16;
    while (capacity < 2 * x->node_count) {
        capacity *= 2;
    }
    doc->ids = PUSH_ARRAY(x->arena, Svg_Node *, capacity);
    doc->id_mask = capacity - 1;
    Svg_Node *node = doc->root;
    while (node != nullptr) {
        if (!node->is_text && node->id.len > 0) {
            u32 i = (u32) svg_hash(node->id) & doc->id_mask;
            while (doc->ids[i] != nullptr && !str8_equal(doc->ids[i]->id, node->id)) {
                i = (i + 1) & doc->id_mask;
            }
            if (doc->ids[i] == nullptr) {
                doc->ids[i] = node;
            }
        }
        // Pré-ordem sem recursão: o filho, o irmão ou o irmão do primeiro ancestral que tenha.
        if (node->first != nullptr) {
            node = node->first;
            continue;
        }
        while (node != nullptr && node->next == nullptr) {
            node = node->parent;
        }
        if (node != nullptr) {
            node = node->next;
        }
    }
}

static bool svg_xml_parse(Svg_Xml *x, Svg_Document *doc)
{
    Svg_Node *current = nullptr;
    u32 depth = 0;
    bool done = false; // o </svg> de fora já passou
    while (x->at < x->text.len) {
        u64 start = x->at;
        if (x->text.data[x->at] != '<') {
            while (x->at < x->text.len && x->text.data[x->at] != '<') {
                x->at++;
            }
            Str8 raw = str8_substr(x->text, start, x->at);
            if (current != nullptr) {
                svg_xml_text(x, current, raw, start);
            } else if (str8_trim(raw).len > 0) {
                return svg_xml_fail(x, start, "texto fora do <svg>");
            }
            continue;
        }
        if (svg_xml_starts(x, "<!--")) {
            if (!svg_xml_skip_past(x, "-->")) {
                return svg_xml_fail(x, start, "o comentário não fecha (falta o -->)");
            }
            continue;
        }
        if (svg_xml_starts(x, "<![CDATA[")) {
            x->at += 9;
            u64 begin = x->at;
            if (!svg_xml_skip_past(x, "]]>")) {
                return svg_xml_fail(x, start, "o CDATA não fecha (falta o ]]>)");
            }
            if (current != nullptr && svg_xml_keeps_text(current) && x->at - 3 > begin) {
                Svg_Node *node = svg_xml_node(x, current, begin);
                if (node == nullptr) {
                    return false;
                }
                node->is_text = true;
                node->text = str8_substr(x->text, begin, x->at - 3);
            }
            continue;
        }
        if (svg_xml_starts(x, "<?")) {
            if (!svg_xml_skip_past(x, "?>")) {
                return svg_xml_fail(x, start, "a instrução <? não fecha (falta o ?>)");
            }
            continue;
        }
        if (svg_xml_starts(x, "<!")) {
            // DOCTYPE e afins: até o > de fora dos colchetes do subconjunto interno.
            u32 brackets = 0;
            x->at += 2;
            while (x->at < x->text.len) {
                u8 c = x->text.data[x->at++];
                if (c == '[') {
                    brackets++;
                } else if (c == ']' && brackets > 0) {
                    brackets--;
                } else if (c == '>' && brackets == 0) {
                    break;
                }
            }
            continue;
        }
        if (svg_xml_starts(x, "</")) {
            x->at += 2;
            Str8 name = svg_xml_name(x);
            svg_xml_skip_space(x);
            if (x->at >= x->text.len || x->text.data[x->at] != '>') {
                return svg_xml_fail(x, start, "a tag </%.*s> não fecha (falta o >)", (int) name.len,
                                    (const char *) name.data);
            }
            x->at++;
            if (current == nullptr) {
                return svg_xml_fail(x, start, "</%.*s> sem a tag que ele fecha", (int) name.len,
                                    (const char *) name.data);
            }
            if (!str8_equal(name, current->qualified)) {
                return svg_xml_fail(x, start, "</%.*s> fecha <%.*s>, aberta na linha %u",
                                    (int) name.len, (const char *) name.data,
                                    (int) current->qualified.len,
                                    (const char *) current->qualified.data, current->line);
            }
            current = current->parent;
            depth--;
            done = current == nullptr;
            continue;
        }
        // A tag que abre.
        x->at++;
        Str8 qualified = svg_xml_name(x);
        if (qualified.len == 0) {
            return svg_xml_fail(x, start, "'<' sem o nome de uma tag (para escrever <, use &lt;)");
        }
        if (done) {
            return svg_xml_fail(x, start, "<%.*s> depois do </svg>: o desenho é um <svg> só",
                                (int) qualified.len, (const char *) qualified.data);
        }
        Svg_Node *node = svg_xml_node(x, current, start);
        if (node == nullptr) {
            return false;
        }
        node->qualified = qualified;
        node->name = svg_xml_local(qualified);
        node->tag = svg_xml_tag(node->name);
        if (current == nullptr) {
            if (node->tag != SVG_TAG_SVG) {
                return svg_xml_fail(x, start, "o desenho começa por <%.*s>; precisa ser o <svg>",
                                    (int) qualified.len, (const char *) qualified.data);
            }
            doc->root = node;
        }
        bool closed = false;
        if (!svg_xml_attributes(x, node, start, &closed)) {
            return false;
        }
        if (closed) {
            done = current == nullptr;
            continue;
        }
        if (depth + 1 > SVG_MAX_DEPTH) {
            return svg_xml_fail(x, start, "mais de %u elementos uns dentro dos outros",
                                SVG_MAX_DEPTH);
        }
        current = node;
        depth++;
    }
    if (current != nullptr) {
        return svg_xml_fail(x, x->text.len, "o <%.*s> da linha %u não fecha (falta </%.*s>)",
                            (int) current->qualified.len, (const char *) current->qualified.data,
                            current->line, (int) current->qualified.len,
                            (const char *) current->qualified.data);
    }
    if (doc->root == nullptr) {
        return svg_xml_fail(x, x->text.len, "não há <svg>");
    }
    return true;
}
