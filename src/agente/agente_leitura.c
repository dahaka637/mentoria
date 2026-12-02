// agente_leitura.c — as duas formas genéricas de leitura da ferramenta: a lista paginada
// (ag_run_list: filtros, ordem, campos, cursor opaco e total, tudo montado a partir da tabela
// Ag_List) e o detalhe de um registro (ag_run_detail).
//
// O JSON de cada registro sai do próprio SQLite (json_object sobre as visões v_*); o C monta só o
// envelope. A paginação é por chave: `WHERE chave > ? ORDER BY chave LIMIT n + 1`, com a ordem
// estável, então a página seguinte não repete nem pula registro se nada mudou. O cursor (`proximo`)
// é opaco: o hexadecimal de "<índice da ordem>:<chave do último registro>".

#define AG_OP_MAX_FILTERS 8
#define AG_OP_MAX_BIND    (AG_OP_MAX_FILTERS + 32 + 2)

static const char *ag_buf_cstring(Ag_Buf *b) { return str8_to_cstr(b->arena, ag_buf_done(b)); }

// O texto de `sql` com cada ?1 trocado por ?<n> (o parâmetro que o filtro ganhou).
static void ag_buf_rebind(Ag_Buf *b, const char *sql, u32 n)
{
    for (const char *p = sql; *p != '\0'; p++) {
        if (p[0] == '?' && p[1] == '1' && !(p[2] >= '0' && p[2] <= '9')) {
            ag_buf_str(b, str8_fmt(b->arena, "?%u", n));
            p++;
        } else {
            ag_buf_str(b, str8((const u8 *) p, 1));
        }
    }
}

static Str8 ag_hex_encode(Arena *arena, Str8 text)
{
    static const char digits[] = "0123456789abcdef";
    u8 *out = PUSH_ARRAY(arena, u8, text.len * 2 + 1);
    for (u64 i = 0; i < text.len; i++) {
        out[i * 2] = (u8) digits[(unsigned) text.data[i] >> 4u];
        out[i * 2 + 1] = (u8) digits[(unsigned) text.data[i] & 15u];
    }
    return str8(out, text.len * 2);
}

static bool ag_hex_decode(Arena *arena, Str8 hex, Str8 *out)
{
    if (hex.len == 0 || hex.len % 2 != 0 || hex.len > 4096) {
        return false;
    }
    u8 *data = PUSH_ARRAY(arena, u8, hex.len / 2 + 1);
    for (u64 i = 0; i < hex.len; i += 2) {
        i32 v[2];
        for (u32 j = 0; j < 2; j++) {
            u8 c = hex.data[i + j];
            v[j] = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (v[j] < 0) {
                return false;
            }
        }
        data[i / 2] = (u8) (v[0] * 16 + v[1]);
    }
    *out = str8(data, hex.len / 2);
    return true;
}

// Os campos pedidos por --campos (vírgulas), um a um, no máximo 32.
static u32 ag_split_fields(Str8 fields, Str8 *out, u32 max)
{
    u32 n = 0;
    Str8 rest = fields;
    while (rest.len > 0 && n < max) {
        u64 comma = ag_find(rest, S8(","));
        Str8 one = str8_trim(comma == UINT64_MAX ? rest : str8_prefix(rest, comma));
        if (one.len > 0) {
            out[n++] = one;
        }
        rest = comma == UINT64_MAX ? (Str8) {} : str8_skip(rest, comma + 1);
    }
    return n;
}

int ag_run_list(Ag_Ctx *ctx)
{
    const Ag_List *list = ctx->list_override != nullptr ? ctx->list_override : ctx->op->list;
    Arena *arena = ctx->arena;
    Db_Arg binds[AG_OP_MAX_BIND];
    u32 nbind = 0;

    // A condição: a base e os filtros presentes, cada um com o seu parâmetro numerado.
    Ag_Buf where = {.arena = arena};
    Ag_Buf count_where = {.arena = arena}; // a mesma condição, com as formas de contar
    ag_buf_cstr(&where, "1 = 1");
    ag_buf_cstr(&count_where, "1 = 1");
    bool total_ready = true; // todos os filtros pedidos cabem na conta pronta do total
    bool scan_ready = true;  // ... e no percurso pela ordem do índice
    bool count_ready = true; // ... e no FROM da contagem
    if (list->base != nullptr) {
        ag_buf_cstr(&where, " AND (");
        ag_buf_cstr(&where, list->base);
        ag_buf_cstr(&where, ")");
        ag_buf_cstr(&count_where, " AND (");
        ag_buf_cstr(&count_where, list->base);
        ag_buf_cstr(&count_where, ")");
    }
    for (u32 i = 0; i < list->filter_count; i++) {
        const Ag_Filter *f = &list->filters[i];
        i32 index = ag_param_index(ctx->op, str8_cstr(f->param));
        if (index < 0 || !ctx->args.has[index]) {
            continue;
        }
        const Ag_Param *p = &ctx->op->params[index];
        Str8 name = str8_fmt(arena, ",%s,", f->param);
        Str8 total_with = str8_fmt(arena, ",%s,", list->total_with ? list->total_with : "");
        Str8 scan_with = str8_fmt(arena, ",%s,", list->scan_with ? list->scan_with : "");
        total_ready = total_ready && ag_find(total_with, name) != UINT64_MAX;
        scan_ready = scan_ready && ag_find(scan_with, name) != UINT64_MAX;
        Str8 count_with = str8_fmt(arena, ",%s,", list->count_with ? list->count_with : "");
        count_ready = count_ready && ag_find(count_with, name) != UINT64_MAX;
        const char *counted = f->where;
        for (u32 c = 0; c < list->count_filter_count; c++) {
            if (strcmp(list->count_filters[c].param, f->param) == 0) {
                counted = list->count_filters[c].where;
            }
        }
        ag_buf_cstr(&where, " AND (");
        ag_buf_cstr(&count_where, " AND (");
        if (p->kind == AG_P_FLAG) {
            ag_buf_cstr(&where, f->where);
            ag_buf_cstr(&count_where, counted);
        } else {
            if (nbind >= AG_OP_MAX_FILTERS) {
                return ag_emit_error(ctx, AG_USO, S8("filtros demais"), (Str8) {});
            }
            Str8 v = ctx->args.values[index];
            if (p->kind == AG_P_SIMNAO) {
                binds[nbind] =
                    (Db_Arg) {.kind = DB_CELL_INT, .i = str8_equal(v, S8("sim")) ? 1 : 0};
            } else if (p->kind == AG_P_INT) {
                i64 n = 0;
                (void) ag_parse_i64(v, &n);
                binds[nbind] = (Db_Arg) {.kind = DB_CELL_INT, .i = n};
            } else {
                binds[nbind] = (Db_Arg) {.kind = DB_CELL_TEXT, .s = v};
            }
            nbind++;
            ag_buf_rebind(&where, f->where, nbind);
            ag_buf_rebind(&count_where, counted, nbind);
        }
        ag_buf_cstr(&where, ")");
        ag_buf_cstr(&count_where, ")");
    }
    Str8 where_text = ag_buf_done(&where);
    u32 filter_binds = nbind;

    // A ordem (a primeira da lista é a padrão).
    u32 order = 0;
    i32 order_param = ag_param_index(ctx->op, S8("ordenar"));
    if (order_param >= 0 && ctx->args.has[order_param]) {
        for (u32 i = 0; i < list->order_count; i++) {
            if (str8_equal(ctx->args.values[order_param], str8_cstr(list->orders[i].name))) {
                order = i;
            }
        }
    }
    const char *key = list->orders[order].key;
    bool numeric = list->orders[order].numeric;
    const char *from = list->from;
    if (scan_ready && list->scan != nullptr && order == 0) {
        from = list->scan;
        key = list->scan_key;
    }

    // O cursor.
    Str8 after_key = {};
    if (ctx->args.after.len > 0) {
        Str8 raw = {};
        Str8 prefix = str8_fmt(arena, "%u:", order);
        if (!ag_hex_decode(arena, ctx->args.after, &raw) || !str8_starts_with(raw, prefix)) {
            return ag_emit_error(ctx, AG_USO,
                                 S8("--depois: o cursor não é de uma página desta lista (use o "
                                    "\"proximo\" da última resposta, com os mesmos filtros e a "
                                    "mesma ordem)"),
                                 (Str8) {});
        }
        after_key = str8_skip(raw, prefix.len);
    }

    // Os campos.
    Str8 fields = ctx->args.fields;
    const char *record = list->resumo;
    Ag_Buf record_buf = {.arena = arena};
    if (fields.len > 0 && !str8_equal(fields, S8("resumo"))) {
        const char *complete = list->completo != nullptr ? list->completo : list->resumo;
        if (str8_equal(fields, S8("completo"))) {
            record = complete;
        } else {
            Str8 names[32];
            u32 count = ag_split_fields(fields, names, 32);
            if (count == 0) {
                return ag_emit_error(ctx, AG_USO, S8("--campos: lista vazia"), (Str8) {});
            }
            // Confere os nomes contra os campos do registro completo (a primeira linha da lista).
            Ag_Buf check = {.arena = arena};
            ag_buf_cstr(&check, "SELECT group_concat(je.key, ',') FROM (SELECT ");
            ag_buf_cstr(&check, complete);
            ag_buf_cstr(&check, " AS j FROM ");
            ag_buf_cstr(&check, list->from);
            ag_buf_cstr(&check, " LIMIT 1), json_each(j) AS je");
            Str8 known = ag_scalar(ctx, ag_buf_cstring(&check), nullptr, 0);
            Str8 padded = str8_fmt(arena, ",%.*s,", (int) known.len, (const char *) known.data);
            for (u32 i = 0; known.len > 0 && i < count; i++) {
                Str8 needle =
                    str8_fmt(arena, ",%.*s,", (int) names[i].len, (const char *) names[i].data);
                if (ag_find(padded, needle) == UINT64_MAX) {
                    return ag_emit_error(
                        ctx, AG_USO,
                        str8_fmt(arena, "--campos: \"%.*s\" não é um campo (os campos: %.*s)",
                                 (int) names[i].len, (const char *) names[i].data, (int) known.len,
                                 (const char *) known.data),
                        (Str8) {});
                }
            }
            ag_buf_cstr(&record_buf,
                        "(SELECT json_group_object(je.key, CASE WHEN je.type IN ('object','array') "
                        "THEN json(je.value) ELSE je.value END) FROM json_each(");
            ag_buf_cstr(&record_buf, complete);
            ag_buf_cstr(&record_buf, ") AS je WHERE je.key IN (");
            for (u32 i = 0; i < count; i++) {
                binds[nbind++] = (Db_Arg) {.kind = DB_CELL_TEXT, .s = names[i]};
                ag_buf_str(&record_buf, str8_fmt(arena, "%s?%u", i > 0 ? "," : "", nbind));
            }
            ag_buf_cstr(&record_buf, "))");
            record = ag_buf_cstring(&record_buf);
        }
    }
    // (os parâmetros dos campos vêm depois dos dos filtros: a ordem de ligação é a numeração)

    // O total (sem o cursor): a conta pronta da lista sem filtro, ou a contagem.
    Ag_Buf total_sql = {.arena = arena};
    if (total_ready && list->total != nullptr) {
        ag_buf_cstr(&total_sql, list->total);
    } else {
        ag_buf_cstr(&total_sql, "SELECT count(*) FROM ");
        ag_buf_cstr(&total_sql,
                    count_ready && list->count_from != nullptr ? list->count_from : list->from);
        ag_buf_cstr(&total_sql, " WHERE ");
        ag_buf_str(&total_sql, ag_buf_done(&count_where));
    }
    Str8 total_text = ag_scalar(ctx, ag_buf_cstring(&total_sql), binds, filter_binds);
    i64 total = 0;
    (void) ag_parse_i64(total_text, &total);

    // A página: a condição do cursor vai junto das outras, para a ordem do índice parar nela.
    Ag_Buf sql = {.arena = arena};
    ag_buf_cstr(&sql, "SELECT ");
    ag_buf_cstr(&sql, key);
    ag_buf_cstr(&sql, " AS k, ");
    ag_buf_cstr(&sql, record);
    ag_buf_cstr(&sql, " AS j FROM ");
    ag_buf_cstr(&sql, from);
    ag_buf_cstr(&sql, " WHERE ");
    ag_buf_str(&sql, where_text);
    if (after_key.len > 0) {
        i64 after = 0;
        if (numeric && !ag_parse_i64(after_key, &after)) {
            return ag_emit_error(
                ctx, AG_USO, S8("--depois: o cursor não é de uma página desta lista"), (Str8) {});
        }
        ag_buf_cstr(&sql, " AND (");
        ag_buf_cstr(&sql, key);
        ag_buf_str(&sql, str8_fmt(arena, ") > ?%u", nbind + 1));
        binds[nbind++] = numeric ? (Db_Arg) {.kind = DB_CELL_INT, .i = after}
                                 : (Db_Arg) {.kind = DB_CELL_TEXT, .s = after_key};
    }
    ag_buf_str(&sql, str8_fmt(arena, " ORDER BY k LIMIT ?%u", nbind + 1));
    binds[nbind++] = (Db_Arg) {.kind = DB_CELL_INT, .i = (i64) ctx->args.limit + 1};
    Db_Table table = {};
    Str8 error = {};
    Str8 sql_text = ag_buf_done(&sql);
    if (!db_select(ctx->db, arena, sql_text, binds, nbind, ctx->args.limit + 1u, MB(64), &table,
                   &error)) {
        return ag_emit_db_error(ctx, error);
    }
    u64 count = MIN((u64) ctx->args.limit, table.row_count);
    Str8 *records = PUSH_ARRAY(arena, Str8, count + 1);
    for (u64 i = 0; i < count; i++) {
        records[i] = table.cells[i * 2 + 1].text;
    }
    Str8 next = {};
    if (table.row_count > count && count > 0) {
        Str8 last = table.cells[(count - 1) * 2].text;
        i64 id = 0;
        next = ag_hex_encode(arena, numeric && ag_parse_i64(last, &id)
                                        ? str8_fmt(arena, "%u:%012lld", order, (long long) id)
                                        : str8_fmt(arena, "%u:%.*s", order, (int) last.len,
                                                   (const char *) last.data));
    }
    return ag_emit_read(ctx, records, count, true, total, next);
}

int ag_run_detail(Ag_Ctx *ctx)
{
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = ctx->args.positional[0]};
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(ctx, ctx->op->detail, &arg, 1, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (table.row_count == 0 || table.cells[0].kind == DB_CELL_NULL) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             str8_fmt(ctx->arena, "não achei \"%.*s\" (veja: ajuda %s)",
                                      (int) arg.s.len, (const char *) arg.s.data, ctx->op->name),
                             (Str8) {});
    }
    return ag_emit_read(ctx, &table.cells[0].text, 1, false, -1, (Str8) {});
}
