// agente_mcp.c — o adaptador MCP (Model Context Protocol) da ferramenta: um servidor por stdio,
// JSON-RPC 2.0 com uma mensagem por linha (initialize, ping, tools/list, tools/call). As
// ferramentas saem da mesma tabela de operações (agente_ops.c): o nome (com _ no lugar do espaço),
// o resumo, o inputSchema de agente_manutencao.c e as marcas de leitura e de destrutiva. Cada
// chamada roda a operação de sempre e devolve o envelope de sempre como texto do resultado; o erro
// da operação vira isError. Sem rede: só stdin e stdout (D6: nada de servidor HTTP).
//
// O JSON que chega é lido pelo próprio SQLite (json_valid, ->, json_each), na mesma conexão.

#define AG_MCP_PROTOCOL "2025-03-26"

// Um texto de SQL com a mensagem ligada (?1) que devolve uma linha.
static bool ag_mcp_query(Ag_Ctx *ctx, const char *sql, Str8 arg1, Str8 arg2, Db_Table *out)
{
    Db_Arg args[2] = {{.kind = DB_CELL_TEXT, .s = arg1}, {.kind = DB_CELL_TEXT, .s = arg2}};
    Str8 error = {};
    return ag_select(ctx, sql, args, arg2.len > 0 ? 2 : 1, out, &error);
}

static void ag_mcp_reply(Ag_Ctx *ctx, Str8 id, const char *body)
{
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"jsonrpc\":\"2.0\",\"id\":");
    ag_buf_str(&b, id.len > 0 ? id : S8("null"));
    ag_buf_cstr(&b, ",");
    ag_buf_cstr(&b, body);
    ag_buf_cstr(&b, "}\n");
    ctx->io->write_out(ctx->io->user, ag_buf_done(&b));
}

static void ag_mcp_error(Ag_Ctx *ctx, Str8 id, int code, const char *message)
{
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_str(&b, str8_fmt(ctx->arena, "\"error\":{\"code\":%d,\"message\":", code));
    ag_buf_json_string(&b, str8_cstr(message));
    ag_buf_cstr(&b, "}");
    ag_mcp_reply(ctx, id, ag_buf_cstring(&b));
}

static void ag_mcp_tools_list(Ag_Ctx *ctx, Str8 id)
{
    u32 count = 0;
    const Ag_Op *ops = ag_ops(&count);
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "\"result\":{\"tools\":[");
    bool first = true;
    for (u32 i = 0; i < count; i++) {
        if (strcmp(ops[i].name, "mcp") == 0 || (ctx->confined && ops[i].owner_only)) {
            continue;
        }
        ag_buf_cstr(&b, first ? "{\"name\":" : ",{\"name\":");
        first = false;
        Str8 name = str8_cstr(ops[i].name);
        u8 *under = PUSH_ARRAY(ctx->arena, u8, name.len + 1);
        for (u64 k = 0; k < name.len; k++) {
            under[k] = name.data[k] == ' ' ? (u8) '_' : name.data[k];
        }
        ag_buf_json_string(&b, str8(under, name.len));
        ag_buf_cstr(&b, ",\"description\":");
        ag_buf_json_string(
            &b, str8_fmt(ctx->arena, "%s (%s)", ops[i].summary, ag_class_name(ops[i].class)));
        ag_buf_cstr(&b, ",\"inputSchema\":");
        ag_op_schema(&b, &ops[i]);
        ag_buf_str(&b, str8_fmt(ctx->arena,
                                ",\"annotations\":{\"readOnlyHint\":%s,\"destructiveHint\":%s}}",
                                ops[i].class == AG_LEITURA ? "true" : "false",
                                ops[i].class == AG_DESTRUTIVA ? "true" : "false"));
    }
    ag_buf_cstr(&b, "]}");
    ag_mcp_reply(ctx, id, ag_buf_cstring(&b));
}

// No servidor, o stdin é o canal do protocolo: uma operação que lesse "-" no lugar de um arquivo
// engoliria as mensagens seguintes da sessão. As chamadas recebem esta leitura, que recusa.
static bool ag_mcp_no_stdin(void *user, Arena *arena, Str8 *text, Str8 *error)
{
    (void) user;
    (void) arena;
    *text = (Str8) {};
    *error =
        S8("no servidor MCP o stdin é o canal do protocolo: passe o caminho do arquivo, não \"-\"");
    return false;
}

// Uma chamada de ferramenta: monta o argv das opções e roda a operação com a saída capturada.
static void ag_mcp_tools_call(Ag_Ctx *ctx, Str8 id, Str8 params)
{
    Db_Table head = {};
    if (!ag_mcp_query(ctx, "SELECT ?1 ->> '$.name', ?1 -> '$.arguments'", params, (Str8) {},
                      &head) ||
        head.row_count == 0 || head.cells[0].kind != DB_CELL_TEXT) {
        ag_mcp_error(ctx, id, -32602, "tools/call: falta o nome da ferramenta");
        return;
    }
    Str8 tool = head.cells[0].text;
    Str8 arguments = head.cells[1].text;
    u8 *spaced = PUSH_ARRAY(ctx->arena, u8, tool.len + 1);
    for (u64 k = 0; k < tool.len; k++) {
        spaced[k] = tool.data[k] == '_' ? (u8) ' ' : tool.data[k];
    }
    const Ag_Op *op = ag_find_op(str8(spaced, tool.len));
    if (op == nullptr || strcmp(op->name, "mcp") == 0 || (ctx->confined && op->owner_only)) {
        ag_mcp_error(ctx, id, -32602, "tools/call: ferramenta desconhecida");
        return;
    }
    // O argv: o nome da operação, as opções e os posicionais.
    Str8List words = {};
    for (Str8 rest = str8(spaced, tool.len); rest.len > 0;) {
        u64 sp = ag_find(rest, S8(" "));
        str8_list_push(ctx->arena, &words, sp == UINT64_MAX ? rest : str8_prefix(rest, sp));
        rest = sp == UINT64_MAX ? (Str8) {} : str8_skip(rest, sp + 1);
    }
    char **argv = PUSH_ARRAY(ctx->arena, char *, 1024);
    int argc = 0;
    argv[argc++] = (char *) "mentoria-agente";
    for (Str8Node *n = words.first; n != nullptr; n = n->next) {
        argv[argc++] = (char *) str8_to_cstr(ctx->arena, n->string);
    }
    int first = argc;
    if (arguments.len > 0 && head.cells[1].kind != DB_CELL_NULL) {
        Db_Table items = {};
        if (!ag_mcp_query(ctx, "SELECT key, type, value FROM json_each(?1)", arguments, (Str8) {},
                          &items)) {
            ag_mcp_error(ctx, id, -32602, "tools/call: os argumentos precisam ser um objeto JSON");
            return;
        }
        for (u64 r = 0; r < items.row_count && argc < 1000; r++) {
            Str8 key = items.cells[r * 3].text;
            Str8 type = items.cells[r * 3 + 1].text;
            Str8 value = items.cells[r * 3 + 2].text;
            // O banco é o do servidor: um "banco" por chamada, que o agente tomaria por um ensaio,
            // seria ignorado e a operação gravaria no banco do servidor.
            if (str8_equal(key, S8("banco"))) {
                ag_mcp_error(ctx, id, -32602,
                             "tools/call: o banco é o do servidor (o --banco com que ele começou); "
                             "para outro banco, outro servidor");
                return;
            }
            if (str8_equal(key, S8("argumentos")) && str8_equal(type, S8("array"))) {
                Db_Table pos = {};
                (void) ag_mcp_query(ctx,
                                    "SELECT CAST(value AS TEXT) FROM json_each(?1, '$.argumentos')",
                                    arguments, (Str8) {}, &pos);
                for (u64 p = 0; p < pos.row_count && argc < 1000; p++) {
                    argv[argc++] = (char *) str8_to_cstr(ctx->arena, pos.cells[p].text);
                }
            } else if (str8_equal(type, S8("true"))) {
                argv[argc++] =
                    (char *) str8_to_cstr(ctx->arena, str8_fmt(ctx->arena, "--%.*s", (int) key.len,
                                                               (const char *) key.data));
            } else if (str8_equal(type, S8("integer")) || str8_equal(type, S8("text"))) {
                argv[argc++] =
                    (char *) str8_to_cstr(ctx->arena, str8_fmt(ctx->arena, "--%.*s", (int) key.len,
                                                               (const char *) key.data));
                argv[argc++] = (char *) str8_to_cstr(ctx->arena, value);
            } else if (!str8_equal(type, S8("false")) && !str8_equal(type, S8("null"))) {
                ag_mcp_error(ctx, id, -32602, "tools/call: argumento de tipo não aceito");
                return;
            }
        }
    }
    (void) first;
    Str8 captured = {};
    Ag_Io io = *ctx->io;
    io.read_all = ag_mcp_no_stdin;
    Ag_Ctx call = {.arena = ctx->arena,
                   .io = &io,
                   .db = ctx->db,
                   .db_path = ctx->db_path,
                   .out_text = &captured,
                   .confined = ctx->confined};
    // As opções de uso erradas voltam pelo stderr da operação; aqui só o envelope interessa.
    int code = ag_run_op(&call, op, argc, argv, first);
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "\"result\":{\"content\":[{\"type\":\"text\",\"text\":");
    ag_buf_json_string(&b, captured);
    ag_buf_cstr(&b, "}],\"isError\":");
    ag_buf_cstr(&b, code == AG_OK ? "false}" : "true}");
    ag_mcp_reply(ctx, id, ag_buf_cstring(&b));
}

// O teto de uma mensagem do cliente: um arquivo de importação inteiro num argumento, com o JSON
// escapado (o dobro, no pior caso).
#define AG_MCP_MESSAGE_MAX (2u * DB_IMPORT_MAX_BYTES)

int ag_run_mcp(Ag_Ctx *ctx)
{
    ctx->confined = ag_has(ctx, "restrito");
    int code = ag_open_db(ctx);
    if (code != AG_OK) {
        return code;
    }
    Str8 line = {};
    bool too_long = false;
    u64 mark = arena_pos(ctx->arena);
    while (arena_pop_to(ctx->arena, mark),
           ctx->io->read_line(ctx->io->user, ctx->arena, AG_MCP_MESSAGE_MAX, &line, &too_long)) {
        if (too_long) {
            ag_mcp_error(ctx, (Str8) {}, -32600,
                         "mensagem grande demais (o máximo é o dobro de um arquivo de importação)");
            continue;
        }
        line = str8_trim(line);
        if (line.len == 0) {
            continue;
        }
        if (memchr(line.data, 0, line.len) != nullptr) { // o SQLite leria só até o byte nulo
            ag_mcp_error(ctx, (Str8) {}, -32700, "JSON inválido");
            continue;
        }
        Db_Table msg = {};
        if (!ag_mcp_query(
                ctx,
                "SELECT json_valid(?1), CASE WHEN json_valid(?1) THEN ?1 ->> '$.method' END, "
                "CASE WHEN json_valid(?1) THEN ?1 -> '$.id' END, "
                "CASE WHEN json_valid(?1) THEN ?1 -> '$.params' END, "
                "CASE WHEN json_valid(?1) THEN ?1 ->> '$.params.protocolVersion' END",
                line, (Str8) {}, &msg) ||
            msg.row_count == 0) {
            ag_mcp_error(ctx, (Str8) {}, -32603, "erro interno");
            continue;
        }
        const Db_Cell *c = msg.cells;
        Str8 id = c[2].kind == DB_CELL_NULL ? (Str8) {} : c[2].text;
        bool notification = c[2].kind == DB_CELL_NULL;
        if (!str8_equal(c[0].text, S8("1"))) {
            ag_mcp_error(ctx, (Str8) {}, -32700, "JSON inválido");
        } else if (str8_equal(c[1].text, S8("initialize"))) {
            Str8 version = c[4].kind == DB_CELL_TEXT ? c[4].text : S8(AG_MCP_PROTOCOL);
            Ag_Buf b = {.arena = ctx->arena};
            ag_buf_cstr(&b, "\"result\":{\"protocolVersion\":");
            ag_buf_json_string(&b, version);
            ag_buf_cstr(&b, ",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"mentoria-"
                            "agente\",\"version\":");
            ag_buf_json_string(&b, S8(MENTORIA_VERSAO));
            ag_buf_cstr(&b, "}}");
            ag_mcp_reply(ctx, id, ag_buf_cstring(&b));
        } else if (notification) {
            // notificações (notifications/initialized...) não têm resposta
        } else if (str8_equal(c[1].text, S8("ping"))) {
            ag_mcp_reply(ctx, id, "\"result\":{}");
        } else if (str8_equal(c[1].text, S8("tools/list"))) {
            ag_mcp_tools_list(ctx, id);
        } else if (str8_equal(c[1].text, S8("tools/call"))) {
            ag_mcp_tools_call(ctx, id, c[3].text);
        } else {
            ag_mcp_error(ctx, id, -32601, "método desconhecido");
        }
    } // (a memória de cada mensagem volta à arena no topo do laço: o servidor roda por horas)
    db_close(ctx->db);
    ctx->db = nullptr;
    return AG_OK;
}
