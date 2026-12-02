// math_parse.c — LaTeX de matemática → árvore de átomos.
//
// Descida recursiva sobre o texto: uma lista é uma sequência de átomos, cada um com índices
// opcionais (^, _, ' para primos); grupos, argumentos de comandos, \left...\right e ambientes
// abrem listas aninhadas. Espaços são ignorados (como no TeX em modo matemático) e % comenta até
// o fim da linha. O primeiro erro para tudo: fica a mensagem e o byte onde ele foi achado. A
// profundidade (listas e argumentos aninhados) é limitada por MATH_MAX_DEPTH, o que limita
// também a recursão da composição; as matrizes, por MATH_MAX_CELLS células.

#define MATH_MAX_CELLS 4096u

typedef struct Math_Parser {
    Arena *arena; // nós e listas
    Str8 text;
    u64 at;
    u32 depth;
    Math_Alphabet alphabet; // o das letras lidas agora (\mathbf{...} o troca no argumento)
    bool failed;
    u32 error_offset;
    char error[192];
} Math_Parser;

typedef enum : u8 {
    MATH_TOKEN_END,
    MATH_TOKEN_CHAR,
    MATH_TOKEN_COMMAND, // name: as letras depois da barra, ou o único caractere (\, \{ \\)
} Math_TokenKind;

typedef struct Math_Token {
    Math_TokenKind kind;
    u32 codepoint;
    Str8 name;
    u64 start;
    u64 end;
} Math_Token;

BASE_PRINTF_FORMAT(3, 4) static void math_fail(Math_Parser *p, u64 offset, const char *fmt, ...)
{
    if (p->failed) {
        return;
    }
    p->failed = true;
    p->error_offset = (u32) MIN(offset, p->text.len);
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(p->error, sizeof(p->error), fmt, args);
    va_end(args);
    if (written >= (int) sizeof(p->error)) {
        // Cortada (um nome de comando enorme): sem o pedaço de caractere que sobrou no fim, para
        // a mensagem continuar em UTF-8 válido.
        u64 end = sizeof(p->error) - 1;
        u64 lead = end;
        while (lead > 0 && ((u8) p->error[lead - 1] & 0xC0u) == 0x80u) {
            lead--;
        }
        if (lead > 0 && (u8) p->error[lead - 1] >= 0xC0u) {
            u8 c = (u8) p->error[lead - 1];
            u64 size = c >= 0xF0u ? 4u : (c >= 0xE0u ? 3u : 2u);
            if (end - (lead - 1) < size) {
                p->error[lead - 1] = '\0';
            }
        }
    }
}

static bool math_is_letter(u8 c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// Espaços e comentários (% até o fim da linha).
static void math_skip_space(Math_Parser *p)
{
    while (p->at < p->text.len) {
        u8 c = p->text.data[p->at];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            p->at++;
        } else if (c == '%') {
            while (p->at < p->text.len && p->text.data[p->at] != '\n') {
                p->at++;
            }
        } else {
            break;
        }
    }
}

static Math_Token math_peek(Math_Parser *p)
{
    math_skip_space(p);
    Math_Token token = {.start = p->at, .end = p->at};
    Str8 text = p->text;
    if (p->at >= text.len) {
        return token;
    }
    if (text.data[p->at] == '\\') {
        token.kind = MATH_TOKEN_COMMAND;
        u64 at = p->at + 1;
        if (at < text.len && math_is_letter(text.data[at])) {
            while (at < text.len && math_is_letter(text.data[at])) {
                at++;
            }
        } else if (at < text.len) {
            at += utf8_decode(text.data + at, text.len - at).size;
        }
        token.name = str8_substr(text, p->at + 1, at);
        token.end = at;
        return token;
    }
    UTF8Decode decoded = utf8_decode(text.data + p->at, text.len - p->at);
    token.kind = MATH_TOKEN_CHAR;
    token.codepoint = decoded.codepoint;
    token.end = p->at + decoded.size;
    return token;
}

static void math_take(Math_Parser *p, Math_Token token) { p->at = token.end; }

static bool math_token_is(Math_Token token, u32 codepoint)
{
    return token.kind == MATH_TOKEN_CHAR && token.codepoint == codepoint;
}

static bool math_token_command(Math_Token token, Str8 name)
{
    return token.kind == MATH_TOKEN_COMMAND && str8_equal(token.name, name);
}

// Fim de uma lista: o fim do texto, '}', '&', ']' (no índice de \sqrt[...]), \\, \right,
// \middle e \end. Quem abriu a lista confere se o terminador é o esperado.
static bool math_is_terminator(Math_Token token, bool in_bracket)
{
    if (token.kind == MATH_TOKEN_END) {
        return true;
    }
    if (token.kind == MATH_TOKEN_CHAR) {
        return token.codepoint == '}' || token.codepoint == '&' ||
               (in_bracket && token.codepoint == ']');
    }
    return math_token_command(token, S8("\\")) || math_token_command(token, S8("right")) ||
           math_token_command(token, S8("middle")) || math_token_command(token, S8("end"));
}

// Erro para um terminador que a lista atual não esperava.
static void math_fail_terminator(Math_Parser *p, Math_Token token)
{
    if (math_token_is(token, '}')) {
        math_fail(p, token.start, "'}' sem a '{' correspondente");
    } else if (math_token_is(token, '&')) {
        math_fail(p, token.start, "'&' fora de um ambiente (matrix, cases, aligned...)");
    } else if (math_token_command(token, S8("\\"))) {
        math_fail(p, token.start, "\\\\ fora de um ambiente (use aligned ou gathered)");
    } else if (math_token_command(token, S8("right"))) {
        math_fail(p, token.start, "\\right sem o \\left correspondente");
    } else if (math_token_command(token, S8("middle"))) {
        math_fail(p, token.start, "\\middle fora de \\left...\\right");
    } else if (math_token_command(token, S8("end"))) {
        math_fail(p, token.start, "\\end sem o \\begin correspondente");
    } else if (token.kind == MATH_TOKEN_END) {
        math_fail(p, token.start, "a fórmula acabou antes da hora");
    }
}

static Math_Node *math_node(Math_Parser *p, Math_NodeKind kind, Math_Class cls)
{
    Math_Node *node = PUSH_STRUCT(p->arena, Math_Node);
    node->kind = kind;
    node->cls = cls;
    node->cls_right = cls;
    node->offset = (u32) p->at; // aproximado: quem cria o nó já pode ter lido o comando
    return node;
}

static void math_push(Math_List *list, Math_Node *node)
{
    if (list->last != nullptr) {
        list->last->next = node;
    } else {
        list->first = node;
    }
    list->last = node;
}

static void math_append(Math_List *list, Math_List tail)
{
    if (tail.first == nullptr) {
        return;
    }
    if (list->last != nullptr) {
        list->last->next = tail.first;
    } else {
        list->first = tail.first;
    }
    list->last = tail.last;
}

static Math_Node *math_push_symbol(Math_Parser *p, Math_List *list, u32 codepoint, Math_Class cls)
{
    Math_Node *node = math_node(p, MATH_NODE_SYMBOL, cls);
    node->codepoint = codepoint;
    math_push(list, node);
    return node;
}

static Math_Node *math_push_space(Math_Parser *p, Math_List *list, f32 mu)
{
    Math_Node *node = math_node(p, MATH_NODE_SPACE, MATH_ORD);
    node->amount = mu / 18.0f;
    math_push(list, node);
    return node;
}

static bool math_enter(Math_Parser *p, u64 offset)
{
    if (++p->depth > MATH_MAX_DEPTH) {
        math_fail(p, offset, "fórmula aninhada demais (mais de %u níveis)", MATH_MAX_DEPTH);
        return false;
    }
    return true;
}

static Math_List math_parse_list(Math_Parser *p, bool in_bracket);
static Math_Node *math_parse_atom(Math_Parser *p, Math_List *list, Math_Token token);

// Depois de uma '{' já consumida: a lista até a '}'.
static Math_List math_parse_group(Math_Parser *p, u64 open_offset)
{
    Math_List list = math_parse_list(p, false);
    Math_Token token = math_peek(p);
    if (math_token_is(token, '}')) {
        math_take(p, token);
    } else {
        math_fail(p, open_offset, "falta a '}' que fecha esta '{'");
    }
    return list;
}

// Argumento de um comando: um grupo entre chaves ou um átomo só (\frac12, x^\alpha).
static Math_List math_parse_arg(Math_Parser *p, Math_Token command)
{
    Math_List list = {0};
    Math_Token token = math_peek(p);
    if (!math_enter(p, token.start)) {
        return list;
    }
    if (math_token_is(token, '{')) {
        math_take(p, token);
        list = math_parse_group(p, token.start);
    } else if (math_is_terminator(token, false) || math_token_is(token, '^') ||
               math_token_is(token, '_')) {
        if (command.kind == MATH_TOKEN_COMMAND) {
            math_fail(p, command.start, "falta o argumento de \\%.*s", (int) command.name.len,
                      (const char *) command.name.data);
        } else {
            math_fail(p, command.start, "falta o índice depois de '%c'", (char) command.codepoint);
        }
    } else {
        math_parse_atom(p, &list, token);
    }
    p->depth--;
    return list;
}

// Delimitador depois de \left, \right, \middle, \big...: devolve o caractere (0 para '.', o
// delimitador vazio).
static bool math_parse_delimiter(Math_Parser *p, Math_Token command, u32 *codepoint)
{
    Math_Token token = math_peek(p);
    bool ok = false;
    if (token.kind == MATH_TOKEN_CHAR) {
        u32 c = token.codepoint;
        ok = c == '(' || c == ')' || c == '[' || c == ']' || c == '|' || c == '/' || c == '.' ||
             c == '<' || c == '>';
        *codepoint = c == '.' ? 0 : (c == '<' ? 0x27E8 : (c == '>' ? 0x27E9 : c));
    } else if (token.kind == MATH_TOKEN_COMMAND) {
        const Math_Command *found = math_command_find(token.name);
        if (found != nullptr && found->kind == MATH_CMD_SYMBOL) {
            u32 c = found->value;
            ok = found->cls == MATH_OPEN || found->cls == MATH_CLOSE || c == 0x7C || c == 0x2016 ||
                 c == 0x5C || c == 0x2191 || c == 0x2193 || c == 0x2195 || c == 0x21D1 ||
                 c == 0x21D3 || c == 0x21D5;
            *codepoint = c;
        }
    }
    if (!ok) {
        math_fail(p, token.start, "delimitador inválido depois de \\%.*s", (int) command.name.len,
                  (const char *) command.name.data);
        return false;
    }
    math_take(p, token);
    return true;
}

static Math_Node *math_push_delimiter(Math_Parser *p, Math_List *list, Math_Token command,
                                      u32 codepoint, Math_Class left, Math_Class right, u8 size)
{
    Math_Node *node = math_node(p, MATH_NODE_DELIM, left);
    node->offset = (u32) command.start;
    node->cls_right = right;
    node->codepoint = codepoint;
    node->variant = size;
    math_push(list, node);
    return node;
}

// \left já consumido: a lista com os delimitadores automáticos nas pontas e nos \middle.
static Math_Node *math_parse_left(Math_Parser *p, Math_List *list, Math_Token left)
{
    Math_Node *node = math_node(p, MATH_NODE_LEFTRIGHT, MATH_INNER);
    u32 codepoint = 0;
    if (!math_parse_delimiter(p, left, &codepoint)) {
        return nullptr;
    }
    math_push_delimiter(p, &node->body, left, codepoint, MATH_OPEN, MATH_OPEN, 0);
    for (;;) {
        if (!math_enter(p, left.start)) {
            return nullptr;
        }
        math_append(&node->body, math_parse_list(p, false));
        p->depth--;
        if (p->failed) {
            return nullptr;
        }
        Math_Token token = math_peek(p);
        bool middle = math_token_command(token, S8("middle"));
        if (!middle && !math_token_command(token, S8("right"))) {
            math_fail(p, left.start, "\\left sem o \\right correspondente");
            return nullptr;
        }
        math_take(p, token);
        if (!math_parse_delimiter(p, token, &codepoint)) {
            return nullptr;
        }
        if (!middle) {
            math_push_delimiter(p, &node->body, token, codepoint, MATH_CLOSE, MATH_CLOSE, 0);
            break;
        }
        math_push_delimiter(p, &node->body, token, codepoint, MATH_CLOSE, MATH_OPEN, 0);
    }
    math_push(list, node);
    return node;
}

// Texto de \text{...}: as chaves internas agrupam (não aparecem), \{ \} \% \$ \& \# \_ viram o
// caractere, ~ vira espaço sem quebra e espaços seguidos viram um.
static bool math_parse_text(Math_Parser *p, Math_Token command, Str8 *out)
{
    Math_Token token = math_peek(p);
    if (!math_token_is(token, '{')) {
        math_fail(p, token.start, "\\%.*s precisa do texto entre chaves", (int) command.name.len,
                  (const char *) command.name.data);
        return false;
    }
    Str8 text = p->text;
    // Cada byte vira no máximo dois (o '~' vira U+00A0).
    u8 *buffer = PUSH_ARRAY_NO_ZERO(p->arena, u8, 2 * (text.len - token.end) + 1);
    u64 len = 0;
    u32 nesting = 0;
    bool space = false;
    for (u64 at = token.end; at < text.len;) {
        u8 c = text.data[at];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!space) {
                buffer[len++] = ' ';
            }
            space = true;
            at++;
            continue;
        }
        space = false;
        if (c == '{') {
            nesting++;
            at++;
        } else if (c == '}') {
            if (nesting == 0) {
                p->at = at + 1;
                *out = str8(buffer, len);
                return true;
            }
            nesting--;
            at++;
        } else if (c == '$') {
            math_fail(p, at, "fórmula dentro de \\text não é suportada");
            return false;
        } else if (c == '~') {
            buffer[len++] = 0xC2;
            buffer[len++] = 0xA0;
            at++;
        } else if (c == '\\') {
            u8 next = at + 1 < text.len ? text.data[at + 1] : 0;
            if (next == '{' || next == '}' || next == '%' || next == '$' || next == '&' ||
                next == '#' || next == '_' || next == ' ') {
                buffer[len++] = next;
                at += 2;
            } else {
                u64 end = at + 1;
                while (end < text.len && math_is_letter(text.data[end])) {
                    end++;
                }
                if (end == at + 1 && end < text.len) {
                    // Um caractere só depois da barra, inteiro (como em math_peek): a mensagem
                    // fica em UTF-8 válido também com \é.
                    end += utf8_decode(text.data + end, text.len - end).size;
                }
                Str8 name = str8_substr(text, at + 1, end);
                math_fail(p, at, "\\%.*s não é suportado dentro de \\text", (int) name.len,
                          (const char *) name.data);
                return false;
            }
        } else {
            buffer[len++] = c;
            at++;
        }
    }
    math_fail(p, token.start, "falta a '}' que fecha esta '{'");
    return false;
}

// Nome de ambiente entre chaves (\begin{pmatrix}).
static bool math_parse_env_name(Math_Parser *p, Math_Token command, Str8 *name)
{
    Math_Token token = math_peek(p);
    u64 at = token.end;
    u64 start = at;
    while (at < p->text.len && (math_is_letter(p->text.data[at]) || p->text.data[at] == '*')) {
        at++;
    }
    if (!math_token_is(token, '{') || at >= p->text.len || p->text.data[at] != '}') {
        math_fail(p, command.start, "\\%.*s precisa do nome do ambiente entre chaves",
                  (int) command.name.len, (const char *) command.name.data);
        return false;
    }
    *name = str8_substr(p->text, start, at);
    p->at = at + 1;
    return true;
}

// Espaço extra de \\[2pt], em ems. Unidades: pt, em, ex, mu, mm, cm.
static bool math_parse_row_gap(Math_Parser *p, f32 *gap)
{
    Math_Token token = math_peek(p);
    if (!math_token_is(token, '[')) {
        return true;
    }
    u64 close = str8_find(p->text, S8("]"), token.end);
    Str8 inside = str8_trim(str8_substr(p->text, token.end, close));
    static const struct {
        const char *unit;
        f32 em;
    } units[] = {{"pt", 0.1f},         {"em", 1.0f},    {"ex", 0.45f},
                 {"mu", 1.0f / 18.0f}, {"mm", 0.2845f}, {"cm", 2.845f}};
    for (u32 i = 0; i < ARRAY_COUNT(units) && close < p->text.len; i++) {
        f64 number = 0;
        if (str8_ends_with(inside, str8_cstr(units[i].unit)) &&
            str8_to_f64(str8_trim(str8_chop(inside, 2)), &number) && number >= -100.0 &&
            number <= 100.0) {
            *gap = (f32) number * units[i].em;
            p->at = close + 1;
            return true;
        }
    }
    math_fail(p, token.start, "espaçamento inválido depois de \\\\ (use, por exemplo, \\\\[4pt])");
    return false;
}

static Math_Node *math_parse_environment(Math_Parser *p, Math_List *list, Math_Token begin)
{
    static const struct {
        const char *name;
        Math_ArrayKind kind;
    } environments[] = {
        {"matrix", MATH_ARRAY_MATRIX},     {"pmatrix", MATH_ARRAY_PMATRIX},
        {"bmatrix", MATH_ARRAY_BMATRIX},   {"Bmatrix", MATH_ARRAY_BBMATRIX},
        {"vmatrix", MATH_ARRAY_VMATRIX},   {"Vmatrix", MATH_ARRAY_VVMATRIX},
        {"cases", MATH_ARRAY_CASES},       {"aligned", MATH_ARRAY_ALIGNED},
        {"gathered", MATH_ARRAY_GATHERED},
    };
    Str8 name = {0};
    if (!math_parse_env_name(p, begin, &name)) {
        return nullptr;
    }
    u32 found = ARRAY_COUNT(environments);
    for (u32 i = 0; i < ARRAY_COUNT(environments); i++) {
        if (str8_equal(name, str8_cstr(environments[i].name))) {
            found = i;
        }
    }
    if (found == ARRAY_COUNT(environments)) {
        math_fail(p, begin.start, "ambiente desconhecido: %.*s", (int) name.len,
                  (const char *) name.data);
        return nullptr;
    }
    if (!math_enter(p, begin.start)) {
        return nullptr;
    }

    // Células em ordem de leitura; row_ends[r] é o fim (exclusivo) da linha r em cells.
    u32 capacity = 16;
    Math_List *cells = PUSH_ARRAY(p->arena, Math_List, capacity);
    u32 *row_ends = PUSH_ARRAY(p->arena, u32, capacity);
    f32 *row_gaps = PUSH_ARRAY(p->arena, f32, capacity);
    u32 cell_count = 0;
    u32 row_count = 0;
    u32 cols = 0;
    for (;;) {
        Math_List cell = math_parse_list(p, false);
        if (p->failed) {
            return nullptr;
        }
        if (cell_count == capacity) {
            if (capacity >= MATH_MAX_CELLS) {
                math_fail(p, begin.start, "matriz grande demais (mais de %u células)",
                          MATH_MAX_CELLS);
                return nullptr;
            }
            Math_List *grown = PUSH_ARRAY(p->arena, Math_List, 2 * capacity);
            u32 *grown_ends = PUSH_ARRAY(p->arena, u32, 2 * capacity);
            f32 *grown_gaps = PUSH_ARRAY(p->arena, f32, 2 * capacity);
            memcpy(grown, cells, sizeof(*cells) * capacity);
            memcpy(grown_ends, row_ends, sizeof(*row_ends) * capacity);
            memcpy(grown_gaps, row_gaps, sizeof(*row_gaps) * capacity);
            cells = grown;
            row_ends = grown_ends;
            row_gaps = grown_gaps;
            capacity *= 2;
        }
        cells[cell_count++] = cell;
        Math_Token token = math_peek(p);
        if (math_token_is(token, '&')) {
            math_take(p, token);
            continue;
        }
        bool newline = math_token_command(token, S8("\\"));
        if (!newline && !math_token_command(token, S8("end"))) {
            if (token.kind == MATH_TOKEN_END) {
                math_fail(p, begin.start, "falta \\end{%.*s}", (int) name.len,
                          (const char *) name.data);
            } else {
                math_fail_terminator(p, token);
            }
            return nullptr;
        }
        math_take(p, token);
        u32 row_start = row_count > 0 ? row_ends[row_count - 1] : 0;
        cols = MAX(cols, cell_count - row_start);
        row_ends[row_count++] = cell_count;
        if (newline) {
            if (!math_parse_row_gap(p, &row_gaps[row_count - 1])) {
                return nullptr;
            }
            continue;
        }
        Str8 end_name = {0};
        if (!math_parse_env_name(p, token, &end_name)) {
            return nullptr;
        }
        if (!str8_equal(end_name, name)) {
            math_fail(p, token.start, "\\end{%.*s} fecha \\begin{%.*s}", (int) end_name.len,
                      (const char *) end_name.data, (int) name.len, (const char *) name.data);
            return nullptr;
        }
        break;
    }
    p->depth--;
    // Um \\ antes do \end não abre linha nova (como no LaTeX).
    if (row_count > 1 && row_ends[row_count - 1] - row_ends[row_count - 2] == 1 &&
        cells[cell_count - 1].first == nullptr) {
        row_count--;
        cell_count--;
    }
    if ((u64) row_count * cols > MATH_MAX_CELLS) {
        math_fail(p, begin.start, "matriz grande demais (mais de %u células)", MATH_MAX_CELLS);
        return nullptr;
    }

    Math_Array *array = PUSH_STRUCT(p->arena, Math_Array);
    array->rows = row_count;
    array->cols = cols;
    array->cells = PUSH_ARRAY(p->arena, Math_List, (u64) row_count * cols);
    array->row_gaps = row_gaps;
    for (u32 r = 0; r < row_count; r++) {
        u32 start = r > 0 ? row_ends[r - 1] : 0;
        for (u32 c = 0; start + c < row_ends[r]; c++) {
            array->cells[r * cols + c] = cells[start + c];
        }
    }
    Math_ArrayKind kind = environments[found].kind;
    bool delimited =
        kind != MATH_ARRAY_MATRIX && kind != MATH_ARRAY_ALIGNED && kind != MATH_ARRAY_GATHERED;
    Math_Node *node = math_node(p, MATH_NODE_ARRAY, delimited ? MATH_INNER : MATH_ORD);
    node->variant = kind;
    node->array = array;
    math_push(list, node);
    return node;
}

// O argumento como nó: um símbolo sozinho fica como está (\mathbf{x}^2 põe o índice como em
// x^2, como o KaTeX); o resto vira um grupo Ord.
static Math_Node *math_group_or_single(Math_Parser *p, Math_List *list, Math_List body)
{
    if (body.first != nullptr && body.first == body.last && body.first->kind == MATH_NODE_SYMBOL &&
        body.first->sup == nullptr && body.first->sub == nullptr) {
        math_push(list, body.first);
        return body.first;
    }
    Math_Node *node = math_node(p, MATH_NODE_GROUP, MATH_ORD);
    node->body = body;
    math_push(list, node);
    return node;
}

// \overset{acima}{base}, \underset{abaixo}{base}, \stackrel{acima}{relação}: a base com o outro
// argumento como limite; a classe é a da base quando ela é uma relação ou um binário sozinho.
static Math_Node *math_parse_stack(Math_Parser *p, Math_List *list, Math_Token token,
                                   const Math_Command *command)
{
    Math_List script = math_parse_arg(p, token);
    Math_List body = math_parse_arg(p, token);
    Math_Node *node = math_node(p, MATH_NODE_GROUP, command->cls);
    if (command->flags == 0 && body.first != nullptr && body.first == body.last &&
        (body.first->cls == MATH_REL || body.first->cls == MATH_BIN)) {
        node->cls = node->cls_right = body.first->cls;
    }
    node->body = body;
    node->limits = MATH_LIMITS_YES;
    Math_List *copy = PUSH_STRUCT(p->arena, Math_List);
    *copy = script;
    if (command->kind == MATH_CMD_UNDERSET) {
        node->sub = copy;
    } else {
        node->sup = copy;
    }
    math_push(list, node);
    return node;
}

// Um comando já consumido. Devolve o nó que recebe índices (nullptr para espaços e estilos).
static Math_Node *math_parse_command(Math_Parser *p, Math_List *list, Math_Token token)
{
    if (token.name.len == 0) {
        math_fail(p, token.start, "barra invertida sozinha no fim da fórmula");
        return nullptr;
    }
    const Math_Command *command = math_command_find(token.name);
    if (command == nullptr) {
        math_fail(p, token.start, "comando desconhecido: \\%.*s", (int) token.name.len,
                  (const char *) token.name.data);
        return nullptr;
    }
    Math_Node *node = nullptr;
    switch (command->kind) {
    case MATH_CMD_SYMBOL:
        return math_push_symbol(p, list, math_alphabet_map(p->alphabet, command->value),
                                command->cls);
    case MATH_CMD_BIGOP:
        node = math_push_symbol(p, list, command->value, MATH_OP);
        node->limits =
            (command->flags & MATH_FLAG_NOLIMITS) != 0 ? MATH_LIMITS_NO : MATH_LIMITS_DEFAULT;
        return node;
    case MATH_CMD_OPNAME:
        node =
            math_node(p, MATH_NODE_TEXT, str8_equal(token.name, S8("bmod")) ? MATH_BIN : MATH_OP);
        node->text = str8_cstr(command->text);
        node->limits =
            (command->flags & MATH_FLAG_LIMITS) != 0 ? MATH_LIMITS_DEFAULT : MATH_LIMITS_NO;
        math_push(list, node);
        return node;
    case MATH_CMD_FONT: {
        Math_Alphabet saved = p->alphabet;
        p->alphabet = (Math_Alphabet) command->value;
        Math_List body = math_parse_arg(p, token);
        p->alphabet = saved;
        return math_group_or_single(p, list, body);
    }
    case MATH_CMD_TEXT:
        node = math_node(p, MATH_NODE_TEXT, MATH_ORD);
        if (!math_parse_text(p, token, &node->text)) {
            return nullptr;
        }
        math_push(list, node);
        return node;
    case MATH_CMD_FRAC:
        node = math_node(p, MATH_NODE_FRAC, MATH_ORD);
        node->variant = (u8) command->value;
        node->binom = (command->flags & MATH_FLAG_BINOM) != 0;
        node->body = math_parse_arg(p, token);
        node->body2 = math_parse_arg(p, token);
        math_push(list, node);
        return node;
    case MATH_CMD_SQRT: {
        node = math_node(p, MATH_NODE_RADICAL, MATH_ORD);
        Math_Token open = math_peek(p);
        if (math_token_is(open, '[')) {
            math_take(p, open);
            if (!math_enter(p, open.start)) {
                return nullptr;
            }
            node->body2 = math_parse_list(p, true);
            p->depth--;
            Math_Token close = math_peek(p);
            if (!math_token_is(close, ']')) {
                math_fail(p, open.start, "falta a ']' que fecha o índice da raiz");
                return nullptr;
            }
            math_take(p, close);
        }
        node->body = math_parse_arg(p, token);
        math_push(list, node);
        return node;
    }
    case MATH_CMD_ACCENT:
        node = math_node(p, MATH_NODE_ACCENT, MATH_ORD);
        node->variant =
            (command->flags & MATH_FLAG_ARROW) != 0 ? MATH_ACCENT_ARROW : MATH_ACCENT_GLYPH;
        node->wide = (command->flags & MATH_FLAG_WIDE) != 0;
        node->codepoint = command->value;
        node->body = math_parse_arg(p, token);
        // i e j sem o pingo debaixo do acento (\vec{i}).
        if (node->body.first != nullptr && node->body.first == node->body.last &&
            node->body.first->kind == MATH_NODE_SYMBOL) {
            u32 *base = &node->body.first->codepoint;
            *base = *base == 0x1D456 ? 0x1D6A4 : (*base == 0x1D457 ? 0x1D6A5 : *base);
        }
        math_push(list, node);
        return node;
    case MATH_CMD_LINE: {
        bool brace =
            command->value == MATH_ACCENT_OVERBRACE || command->value == MATH_ACCENT_UNDERBRACE;
        node = math_node(p, MATH_NODE_ACCENT, brace ? MATH_OP : MATH_ORD);
        node->variant = (u8) command->value;
        node->codepoint = command->value == MATH_ACCENT_OVERBRACE ? 0x23DE : 0x23DF;
        node->limits = MATH_LIMITS_YES;
        node->body = math_parse_arg(p, token);
        math_push(list, node);
        return node;
    }
    case MATH_CMD_CLASS:
        node = math_node(p, MATH_NODE_GROUP, command->cls);
        node->body = math_parse_arg(p, token);
        math_push(list, node);
        return node;
    case MATH_CMD_OPERATORNAME: {
        node = math_node(p, MATH_NODE_GROUP, MATH_OP);
        node->limits = MATH_LIMITS_NO;
        Math_Token star = math_peek(p);
        if (math_token_is(star, '*')) {
            math_take(p, star);
            node->limits = MATH_LIMITS_DEFAULT;
        }
        Math_Alphabet saved = p->alphabet;
        p->alphabet = MATH_ALPHA_RM;
        node->body = math_parse_arg(p, token);
        p->alphabet = saved;
        math_push(list, node);
        return node;
    }
    case MATH_CMD_SPACE: {
        f32 mu = (f32) command->value;
        math_push_space(p, list, (command->flags & MATH_FLAG_NEGATIVE) != 0 ? -mu : mu);
        return nullptr;
    }
    case MATH_CMD_STYLE:
        node = math_node(p, MATH_NODE_STYLE, MATH_ORD);
        node->variant = (u8) command->value;
        math_push(list, node);
        return nullptr;
    case MATH_CMD_BIG: {
        u32 codepoint = 0;
        if (!math_parse_delimiter(p, token, &codepoint)) {
            return nullptr;
        }
        return math_push_delimiter(p, list, token, codepoint, command->cls, command->cls,
                                   (u8) command->value);
    }
    case MATH_CMD_LEFT:
        return math_parse_left(p, list, token);
    case MATH_CMD_BEGIN:
        return math_parse_environment(p, list, token);
    case MATH_CMD_OVERSET:
    case MATH_CMD_UNDERSET:
        return math_parse_stack(p, list, token, command);
    case MATH_CMD_NOT: {
        Math_Token next = math_peek(p);
        u32 codepoint = next.kind == MATH_TOKEN_CHAR ? next.codepoint : 0;
        if (next.kind == MATH_TOKEN_COMMAND) {
            const Math_Command *found = math_command_find(next.name);
            codepoint = found != nullptr && found->kind == MATH_CMD_SYMBOL ? found->value : 0;
        }
        u32 negated = math_negated(codepoint);
        if (negated == 0) {
            math_fail(p, token.start,
                      "\\not só funciona com relações conhecidas (=, \\in, "
                      "\\equiv, \\subset...)");
            return nullptr;
        }
        math_take(p, next);
        return math_push_symbol(p, list, negated, negated == 0x2204 ? MATH_ORD : MATH_REL);
    }
    case MATH_CMD_PMOD: {
        // Como o amsmath: espaço, "(mod n)" com o "mod" reto e um espaço fino depois.
        Math_List body = math_parse_arg(p, token);
        math_push_space(p, list, 8.0f)->variant = 1; // 18 mu no estilo de exibição
        math_push_symbol(p, list, '(', MATH_OPEN);
        node = math_node(p, MATH_NODE_TEXT, MATH_ORD);
        node->text = S8("mod");
        math_push(list, node);
        math_push_space(p, list, 6.0f);
        node = math_node(p, MATH_NODE_GROUP, MATH_ORD);
        node->body = body;
        math_push(list, node);
        return math_push_symbol(p, list, ')', MATH_CLOSE);
    }
    case MATH_CMD_LIMITS:
    case MATH_CMD_NOLIMITS:
        math_fail(p, token.start, "\\%.*s só vale logo depois de um operador", (int) token.name.len,
                  (const char *) token.name.data);
        return nullptr;
    case MATH_CMD_RIGHT:
    case MATH_CMD_MIDDLE:
    case MATH_CMD_END:
    case MATH_CMD_NEWLINE:
        math_fail_terminator(p, token);
        return nullptr;
    }
    UNREACHABLE();
}

// Um átomo (o token já espiado e ainda não consumido); devolve o nó que recebe índices.
static Math_Node *math_parse_atom(Math_Parser *p, Math_List *list, Math_Token token)
{
    math_take(p, token);
    if (token.kind == MATH_TOKEN_COMMAND) {
        return math_parse_command(p, list, token);
    }
    u32 codepoint = token.codepoint;
    switch (codepoint) {
    case '{': {
        Math_Node *node = math_node(p, MATH_NODE_GROUP, MATH_ORD);
        node->body = math_parse_group(p, token.start);
        math_push(list, node);
        return node;
    }
    case '~':
        math_push_space(p, list, 6.0f);
        return nullptr;
    case '\'':
        return math_push_symbol(p, list, 0x2032, MATH_ORD);
    case '#':
    case '$':
        math_fail(p, token.start, "o caractere '%c' não é permitido numa fórmula",
                  (char) codepoint);
        return nullptr;
    case '^':
    case '_':
    case '}':
    case '&':
        math_fail(p, token.start, "'%c' fora do lugar", (char) codepoint);
        return nullptr;
    default:
        break;
    }
    Math_Class cls = math_char_class(&codepoint);
    Math_Node *node = math_push_symbol(p, list, math_alphabet_map(p->alphabet, codepoint), cls);
    if (cls == MATH_OP && math_char_is_integral(codepoint)) {
        node->limits = MATH_LIMITS_NO;
    }
    return node;
}

// Índices depois de um átomo: ^, _, primos (' '' ''') e \limits/\nolimits.
static void math_parse_scripts(Math_Parser *p, Math_List *list, Math_Node *base)
{
    while (!p->failed) {
        Math_Token token = math_peek(p);
        bool sup = math_token_is(token, '^');
        if (sup || math_token_is(token, '_')) {
            math_take(p, token);
            if (base == nullptr) { // ^ sem átomo antes: índice de um núcleo vazio, como no TeX
                base = math_node(p, MATH_NODE_GROUP, MATH_ORD);
                math_push(list, base);
            }
            Math_List **slot = sup ? &base->sup : &base->sub;
            if (*slot != nullptr) {
                math_fail(p, token.start, "%s duplo: use chaves, como em x^{a^b}",
                          sup ? "expoente" : "índice");
                return;
            }
            *slot = PUSH_STRUCT(p->arena, Math_List);
            **slot = math_parse_arg(p, token);
        } else if (math_token_is(token, '\'')) {
            // Primos seguidos viram um caractere só: ′ ″ ‴ ⁗ (a fonte os desenha já altos).
            u32 count = 0;
            do {
                math_take(p, token);
                count++;
                token = math_peek(p);
            } while (math_token_is(token, '\'') && count < 4);
            static const u32 primes[] = {0x2032, 0x2033, 0x2034, 0x2057};
            base = math_push_symbol(p, list, primes[count - 1], MATH_ORD);
        } else if (math_token_command(token, S8("limits")) ||
                   math_token_command(token, S8("nolimits"))) {
            if (base == nullptr || base->cls != MATH_OP) {
                math_fail(p, token.start, "\\%.*s só vale logo depois de um operador",
                          (int) token.name.len, (const char *) token.name.data);
                return;
            }
            math_take(p, token);
            base->limits = token.name.len == 6 ? MATH_LIMITS_YES : MATH_LIMITS_NO;
        } else {
            return;
        }
    }
}

static Math_List math_parse_list(Math_Parser *p, bool in_bracket)
{
    Math_List list = {0};
    if (!math_enter(p, p->at)) {
        return list;
    }
    while (!p->failed) {
        Math_Token token = math_peek(p);
        if (math_is_terminator(token, in_bracket)) {
            break;
        }
        Math_Node *base = nullptr;
        if (!math_token_is(token, '^') && !math_token_is(token, '_') &&
            !math_token_is(token, '\'')) {
            base = math_parse_atom(p, &list, token);
        }
        math_parse_scripts(p, &list, base);
    }
    p->depth--;
    return list;
}

// A fórmula inteira.
static Math_List math_parse(Math_Parser *p)
{
    Math_List list = math_parse_list(p, false);
    Math_Token token = math_peek(p);
    if (!p->failed && token.kind != MATH_TOKEN_END) {
        math_fail_terminator(p, token);
    }
    return list;
}
