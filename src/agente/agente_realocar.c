// agente_realocar.c — a realocação do cronograma: cronograma realocar (o agente diz quais blocos
// vão em cada dia, pela referência "AAAA-MM-DD/chave"), cronograma deslocar (a fila do plano anda
// de um dia para outro) e o bloco mover de um bloco atrasado (agente_escrita.c). A realocação vira
// os dias inteiros no formato do cronograma (agente_realocar.sql) e entra pela importação de
// sempre, que protege o passado e o progresso, num lote: a conferência
// (agente_realocar_relatorio.sql) lê o plano como ficou ainda dentro dele, e com --simular o lote é
// desfeito no fim. Como nas outras escritas, nada aqui monta SQL de escrita.

static const u8 AG_REALOCAR_SQL[] = {
#embed "agente_realocar.sql"
    , 0};
static const u8 AG_REALOCAR_RELATORIO_SQL[] = {
#embed "agente_realocar_relatorio.sql"
    , 0};
static const u8 AG_DESLOCAR_SQL[] = {
#embed "agente_deslocar.sql"
    , 0};

// Roda `sql` (uma linha com um objeto JSON) e devolve em `parts` os membros `erros` (a contagem, a
// lista e a primeira mensagem) e os de `members` (o caminho de cada um, até 3), nessa ordem.
static bool ag_realocate_parts(Ag_Ctx *ctx, const u8 *sql, const Db_Arg *args, u32 arg_count,
                               const char *members, Db_Table *parts, Str8 *error)
{
    Db_Table t = {};
    if (!ag_select(ctx, (const char *) sql, args, arg_count, &t, error)) {
        return false;
    }
    Db_Arg out = {.kind = DB_CELL_TEXT, .s = t.row_count > 0 ? t.cells[0].text : S8("{}")};
    Str8 query = str8_fmt(ctx->arena,
                          "SELECT json_array_length(?1, '$.erros'), ?1 -> '$.erros', "
                          "?1 ->> '$.erros[0].mensagem', %s",
                          members);
    return ag_select(ctx, str8_to_cstr(ctx->arena, query), &out, 1, parts, error);
}

// A recusa com as falhas (a lista JSON `failures`) e a primeira delas na mensagem.
static int ag_realocate_refuse(Ag_Ctx *ctx, Str8 first, Str8 failures)
{
    Ag_Buf more = {.arena = ctx->arena};
    ag_buf_cstr(&more, ",\"falhas\":");
    ag_buf_str(&more, failures);
    return ag_emit_error(ctx, AG_DADO_INVALIDO,
                         str8_fmt(ctx->arena, "realocação recusada, nada foi gravado: %.*s",
                                  (int) first.len, (const char *) first.data),
                         ag_buf_done(&more));
}

// Grava a realocação `spec` (o texto JSON dela) ou, com `simulate`, ensaia e desfaz. `extra`:
// membros a mais do resultado, já escritos (",\"mapa\":[...]"), ou nada; `what`: o que foi feito.
static int ag_realocate(Ag_Ctx *ctx, Str8 spec, Str8 extra, const char *what, bool simulate)
{
    if (ctx->now.len < 19) {
        return ag_emit_error(ctx, AG_BANCO, S8("o relógio do sistema não está disponível"),
                             (Str8) {});
    }
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = spec},
        {.kind = DB_CELL_TEXT, .s = ctx->now},
        {.kind = DB_CELL_TEXT, .s = ag_has(ctx, "autor") ? ag_arg(ctx, "autor") : S8("claude")},
    };
    Db_Table parts = {};
    Str8 error = {};
    if (!ag_realocate_parts(ctx, AG_REALOCAR_SQL, args, ARRAY_COUNT(args),
                            "?1 -> '$.documento', ?1 -> '$.relatorio'", &parts, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    const Db_Cell *c = parts.cells;
    if (!str8_equal(c[0].text, S8("0"))) {
        return ag_realocate_refuse(ctx, c[2].text, c[1].text);
    }
    Str8 document = c[3].text;
    Db_Arg check_args[] = {
        {.kind = DB_CELL_TEXT, .s = c[4].text},
        {.kind = DB_CELL_TEXT, .s = ctx->now},
    };
    // A importação e a conferência num lote só: a conferência vê o plano novo, e o ensaio desfaz
    // os dois.
    if (!db_batch_begin(ctx->db, ctx->arena, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 summary = {};
    bool imported =
        import_json(ctx->db, ctx->arena, document, S8("./agente.json"), ctx->now, &summary, &error);
    Db_ImportReport report = db_last_import_report(ctx->db);
    Ag_Code cause = imported ? AG_OK : ag_failure_code(ctx);
    Db_Table check = {};
    bool checked = imported && ag_select(ctx, (const char *) AG_REALOCAR_RELATORIO_SQL, check_args,
                                         ARRAY_COUNT(check_args), &check, &error);
    if (imported && !checked) {
        cause = ag_failure_code(ctx);
    }
    Str8 end_error = {};
    bool ended = db_batch_end(ctx->db, ctx->arena, checked && !simulate, &end_error);
    if (!imported) {
        // As falhas apontam o documento gerado (os dias reescritos, em ordem): ele vai junto.
        Ag_Buf more = {.arena = ctx->arena};
        ag_buf_cstr(&more, ",\"falhas\":");
        ag_report_failures(&more, &report, (Str8) {});
        ag_buf_cstr(&more, ",\"documento\":");
        ag_buf_str(&more, document);
        return ag_emit_error(ctx, cause,
                             str8_fmt(ctx->arena,
                                      "a importação recusou os dias, nada foi gravado: %.*s",
                                      (int) error.len, (const char *) error.data),
                             ag_buf_done(&more));
    }
    if (!checked) {
        return ag_emit_error(ctx, cause, error, (Str8) {});
    }
    if (!ended) {
        return ag_emit_db_error(ctx, end_error);
    }
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_cstr(&r, "{\"feito\":");
    ag_buf_json_string(&r, simulate ? S8("ensaio: nada foi gravado") : str8_cstr(what));
    ag_buf_cstr(&r, simulate ? ",\"gravado\":false,\"resumo\":" : ",\"gravado\":true,\"resumo\":");
    ag_buf_json_string(&r, summary);
    ag_report_outcome(ctx, &r, &report, "novos", "novo");
    ag_report_outcome(ctx, &r, &report, "alterados", "alterado");
    ag_report_outcome(ctx, &r, &report, "iguais", "igual");
    ag_report_outcome(ctx, &r, &report, "apagados", "apagado");
    ag_report_outcome(ctx, &r, &report, "concluidos", "concluido");
    ag_report_outcome(ctx, &r, &report, "reabertos", "reaberto");
    ag_buf_str(&r, extra);
    ag_buf_cstr(&r, ",\"relatorio\":");
    ag_buf_str(&r, check.row_count > 0 ? check.cells[0].text : S8("{}"));
    ag_buf_cstr(&r, "}");
    if (!simulate) {
        Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
        i64 id = 0;
        ctx->revision = ag_parse_i64(rev, &id) ? id : ctx->revision;
    }
    return ag_emit_write(ctx, ag_buf_done(&r));
}

// cronograma realocar: a realocação vem de um arquivo (ou do stdin).
static int ag_op_cronograma_realocar(Ag_Ctx *ctx)
{
    Str8 json = {};
    Str8 base = {};
    Str8 error = {};
    if (!ag_read_input(ctx, ctx->args.positional[0], &json, &base, &error)) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO, error, (Str8) {});
    }
    return ag_realocate(ctx, json, (Str8) {}, "plano realocado", ag_has(ctx, "simular"));
}

// cronograma deslocar: a realocação sai da fila do plano (agente_deslocar.sql).
static int ag_op_cronograma_deslocar(Ag_Ctx *ctx)
{
    if (ctx->now.len < 19) {
        return ag_emit_error(ctx, AG_BANCO, S8("o relógio do sistema não está disponível"),
                             (Str8) {});
    }
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = ag_arg(ctx, "de")},
        {.kind = DB_CELL_TEXT, .s = ag_arg(ctx, "para")},
        {.kind = DB_CELL_TEXT,
         .s = ag_has(ctx, "manter") ? ag_arg(ctx, "manter") : S8("simulado,correcao,outro")},
        {.kind = DB_CELL_TEXT, .s = ctx->now},
        ag_has(ctx, "nota") ? (Db_Arg) {.kind = DB_CELL_TEXT, .s = ag_arg(ctx, "nota")}
                            : (Db_Arg) {.kind = DB_CELL_NULL},
    };
    Db_Table parts = {};
    Str8 error = {};
    if (!ag_realocate_parts(ctx, AG_DESLOCAR_SQL, args, ARRAY_COUNT(args),
                            "?1 -> '$.realocacao', ?1 -> '$.mapa', ?1 -> '$.mantidos'", &parts,
                            &error)) {
        return ag_emit_db_error(ctx, error);
    }
    const Db_Cell *c = parts.cells;
    if (!str8_equal(c[0].text, S8("0"))) {
        return ag_realocate_refuse(ctx, c[2].text, c[1].text);
    }
    Ag_Buf extra = {.arena = ctx->arena};
    ag_buf_cstr(&extra, ",\"mapa\":");
    ag_buf_str(&extra, c[4].text);
    ag_buf_cstr(&extra, ",\"mantidos\":");
    ag_buf_str(&extra, c[5].text);
    return ag_realocate(ctx, c[3].text, ag_buf_done(&extra), "fila deslocada",
                        ag_has(ctx, "simular"));
}

// bloco mover de um bloco atrasado de um dia que passou: o passado é registro, e o bloco é retomado
// no destino (um bloco igual, com a origem nele), na posição pedida (1 = primeiro).
static int ag_resume_block(Ag_Ctx *ctx, Str8 from, Str8 block, Str8 to, i64 position)
{
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = from},
        {.kind = DB_CELL_TEXT, .s = block},
        {.kind = DB_CELL_TEXT, .s = to},
        {.kind = DB_CELL_INT, .i = position},
    };
    Str8 spec = ag_scalar(
        ctx,
        "SELECT json_object('dias', json_array(json_object('data', ?3, 'blocos', json(("
        "SELECT json_group_array(x.r ORDER BY x.o) FROM ("
        "SELECT ?3 || '/' || (j.value ->> '$.chave') AS r, j.key * 2 + 2 AS o "
        "FROM v_crono_dia_json AS d, json_each(d.json, '$.blocos') AS j WHERE d.data = ?3 "
        "UNION ALL SELECT ?1 || '/' || ?2, ?4 * 2 - 1) AS x)))))",
        args, ARRAY_COUNT(args));
    return ag_realocate(ctx, spec, (Str8) {}, "bloco retomado", false);
}
