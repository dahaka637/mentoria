// agente_escrita.c — as operações que gravam: importar e validar (o despacho único import_json),
// trocar o edital, o cronograma por dia e por bloco, os objetivos, os pedidos e os avisos ao app
// aberto. Toda escrita passa pelos caminhos validados da biblioteca de dados (as importações e as
// funções db_* transacionais), com o ator "agente" que a abertura da ferramenta já definiu (D3,
// D4): nada grava tabela direto, e nada aqui monta SQL de escrita.

// ---- entrada ------------------------------------------------------------------------------------

// No MCP restrito, o arquivo fica dentro da pasta do banco (o brain e os arquivos, onde o agente
// escreve), com os links resolvidos: é o caminho resolvido que se lê, e é a pasta dele que a
// importação usa para os arquivos que ele cita (notas, imagens). Fora dela, recusado.
static bool ag_confine_path(Ag_Ctx *ctx, Str8 path, Str8 *real, Str8 *error)
{
    Str8 folder = db_folder(ctx->db, ctx->arena);
    Str8 real_folder = {};
    Str8 ignored = {};
    if (folder.len == 0 || !file_real_path(ctx->arena, folder, &real_folder, &ignored)) {
        *error = S8("o servidor restrito não lê arquivos: o banco não tem pasta");
        return false;
    }
    if (!file_real_path(ctx->arena, path, real, error)) {
        return false;
    }
    if (!file_path_within(*real, real_folder)) {
        *error = str8_fmt(ctx->arena,
                          "o servidor restrito só lê arquivos da pasta do banco (%.*s): escreva o "
                          "arquivo no brain e passe o caminho dele",
                          (int) folder.len, (const char *) folder.data);
        return false;
    }
    return true;
}

// Lê o arquivo `path` (ou a entrada padrão, com "-"); `base` recebe o caminho cuja pasta a
// importação usa para os arquivos citados: o resolvido no MCP restrito, "./-" na entrada padrão.
static bool ag_read_input(Ag_Ctx *ctx, Str8 path, Str8 *json, Str8 *base, Str8 *error)
{
    if (str8_equal(path, S8("-"))) {
        *base = S8("./-");
        return ctx->io->read_all(ctx->io->user, ctx->arena, json, error);
    }
    if (ctx->confined) {
        return ag_confine_path(ctx, path, base, error) &&
               import_read(ctx->arena, *base, json, error);
    }
    *base = path;
    return import_read(ctx->arena, path, json, error);
}

// Quantas chaves cada lista do resultado mostra (o resto vira só a contagem).
#define AG_RESULT_KEYS 100u

// "novos": {"n": N, "chaves": [...]}, com os objetos do relatório cujo desfecho é `outcome`.
static void ag_report_outcome(Ag_Ctx *ctx, Ag_Buf *b, const Db_ImportReport *report,
                              const char *label, const char *outcome)
{
    u32 n = 0;
    for (u32 i = 0; i < report->object_count; i++) {
        n += str8_equal(report->objects[i].outcome, str8_cstr(outcome));
    }
    ag_buf_str(b, str8_fmt(ctx->arena, ",\"%s\":{\"n\":%u,\"chaves\":[", label, n));
    u32 shown = 0;
    for (u32 i = 0; i < report->object_count && shown < AG_RESULT_KEYS; i++) {
        const Db_ImportObject *o = &report->objects[i];
        if (!str8_equal(o->outcome, str8_cstr(outcome))) {
            continue;
        }
        ag_buf_cstr(b, shown > 0 ? ",{\"tipo\":" : "{\"tipo\":");
        ag_buf_json_string(b, o->kind);
        ag_buf_cstr(b, ",\"chave\":");
        ag_buf_json_string(b, o->key);
        ag_buf_cstr(b, "}");
        shown++;
    }
    ag_buf_cstr(b, "]}");
}

// As falhas do relatório como uma lista JSON; `file` (vazio: sem o campo) diz de que arquivo.
static void ag_report_failures(Ag_Buf *b, const Db_ImportReport *report, Str8 file)
{
    ag_buf_cstr(b, "[");
    for (u32 i = 0; i < report->failure_count; i++) {
        const Db_ImportFailure *f = &report->failures[i];
        ag_buf_cstr(b, i > 0 ? ",{" : "{");
        if (file.len > 0) {
            ag_buf_cstr(b, "\"arquivo\":");
            ag_buf_json_string(b, file);
            ag_buf_cstr(b, ",");
        }
        ag_buf_cstr(b, "\"caminho\":");
        ag_buf_json_string(b, f->path);
        ag_buf_cstr(b, ",\"codigo\":");
        ag_buf_json_string(b, f->code);
        ag_buf_cstr(b, ",\"mensagem\":");
        ag_buf_json_string(b, f->message);
        ag_buf_cstr(b, "}");
    }
    ag_buf_cstr(b, "]");
}

// Importa um arquivo (ou stdin) e acrescenta o resultado dele. Devolve o código de saída do
// arquivo: 0 aceito, 1 recusado (dado), 3 ocupado ou 6 banco (os dois acabam a chamada).
static int ag_import_file(Ag_Ctx *ctx, Str8 path, Ag_Buf *files, Ag_Buf *failures, u32 *failed,
                          bool first)
{
    Str8 json = {};
    Str8 error = {};
    Str8 shown = str8_equal(path, S8("-")) ? S8("(stdin)") : path;
    ag_buf_cstr(files, first ? "{\"arquivo\":" : ",{\"arquivo\":");
    ag_buf_json_string(files, shown);
    Str8 base = {};
    if (!ag_read_input(ctx, path, &json, &base, &error)) {
        ag_buf_cstr(files, ",\"ok\":false,\"mensagem\":");
        ag_buf_json_string(files, error);
        ag_buf_cstr(files, "}");
        ag_buf_cstr(failures, *failed > 0 ? "," : "");
        ag_buf_cstr(failures, "{\"arquivo\":");
        ag_buf_json_string(failures, shown);
        ag_buf_cstr(failures, ",\"caminho\":\"\",\"codigo\":\"arquivo\",\"mensagem\":");
        ag_buf_json_string(failures, error);
        ag_buf_cstr(failures, "}");
        (*failed)++;
        return AG_DADO_INVALIDO;
    }
    Str8 summary = {};
    bool ok = import_json(ctx->db, ctx->arena, json, base, ctx->now, &summary, &error);
    Db_ImportReport report = db_last_import_report(ctx->db);
    if (ok) {
        ag_buf_cstr(files, ",\"ok\":true,\"resumo\":");
        ag_buf_json_string(files, summary);
        ag_report_outcome(ctx, files, &report, "novos", "novo");
        ag_report_outcome(ctx, files, &report, "alterados", "alterado");
        ag_report_outcome(ctx, files, &report, "iguais", "igual");
        ag_report_outcome(ctx, files, &report, "apagados", "apagado");
        ag_report_outcome(ctx, files, &report, "concluidos", "concluido");
        ag_report_outcome(ctx, files, &report, "reabertos", "reaberto");
        ag_buf_cstr(files, "}");
        return AG_OK;
    }
    Ag_Code cause = ag_failure_code(ctx);
    ag_buf_cstr(files, ",\"ok\":false,\"mensagem\":");
    ag_buf_json_string(files, error);
    ag_buf_cstr(files, "}"); // as falhas vão uma vez só, em erro.falhas
    if (cause != AG_DADO_INVALIDO) {
        return cause; // o banco ocupado, a falha dele, o conflito com a revisão
    }
    // Todas as falhas do arquivo, cada uma com o nome dele (a primeira, em `error`, se o relatório
    // veio vazio: o arquivo não é JSON, o formato é desconhecido).
    if (report.failure_count > 0) {
        Ag_Buf one = {.arena = ctx->arena};
        ag_report_failures(&one, &report, shown);
        Str8 list = ag_buf_done(&one);
        ag_buf_cstr(failures, *failed > 0 ? "," : "");
        ag_buf_str(failures, str8_substr(list, 1, list.len - 1));
    } else {
        ag_buf_cstr(failures, *failed > 0 ? "," : "");
        ag_buf_cstr(failures, "{\"arquivo\":");
        ag_buf_json_string(failures, shown);
        ag_buf_cstr(failures, ",\"caminho\":\"\",\"codigo\":\"arquivo\",\"mensagem\":");
        ag_buf_json_string(failures, error);
        ag_buf_cstr(failures, "}");
    }
    (*failed)++;
    return AG_DADO_INVALIDO;
}

// importar e validar: `commit` falso confere tudo e desfaz no fim (cada arquivo enxerga os
// anteriores: o edital, depois as questões que o citam).
static int ag_import_files(Ag_Ctx *ctx, bool commit, bool batch)
{
    Ag_Buf files = {.arena = ctx->arena};
    Ag_Buf failures = {.arena = ctx->arena};
    Str8 error = {};
    u32 failed = 0;
    int worst = AG_OK;
    bool in_batch = batch || !commit;
    if (in_batch && !db_batch_begin(ctx->db, ctx->arena, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    u32 done = 0;
    for (u32 i = 0; i < ctx->args.positional_count; i++) {
        int code = ag_import_file(ctx, ctx->args.positional[i], &files, &failures, &failed, i == 0);
        done++;
        if (code != AG_OK) {
            worst = code;
            // Importar para na primeira recusa (os arquivos seguintes costumam depender do que
            // falhou); validar segue, para mostrar todas as falhas de uma vez.
            if (commit || code != AG_DADO_INVALIDO) {
                break;
            }
        }
    }
    bool ok = worst == AG_OK;
    if (in_batch && !db_batch_end(ctx->db, ctx->arena, commit && ok, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 files_text = ag_buf_done(&files);
    if (ok) {
        Ag_Buf r = {.arena = ctx->arena};
        ag_buf_str(&r, str8_fmt(ctx->arena, "{\"gravado\":%s,\"lote\":%s,\"arquivos\":[",
                                commit ? "true" : "false", batch ? "true" : "false"));
        ag_buf_str(&r, files_text);
        ag_buf_cstr(&r, "]}");
        // A revisão do envelope é a de agora (a escrita acabou de entrar no diário).
        Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
        i64 id = 0;
        ctx->revision = ag_parse_i64(rev, &id) ? id : ctx->revision;
        return ag_emit_write(ctx, ag_buf_done(&r));
    }
    Ag_Buf extra = {.arena = ctx->arena};
    ag_buf_cstr(&extra, ",\"gravado\":false,\"arquivos\":[");
    ag_buf_str(&extra, files_text);
    ag_buf_cstr(&extra, "],\"falhas\":[");
    ag_buf_str(&extra, ag_buf_done(&failures));
    ag_buf_cstr(&extra, "]");
    Str8 message = str8_fmt(ctx->arena, "%u de %u arquivo(s) recusado(s); %s", failed, done,
                            !commit         ? "nada foi gravado (validação)"
                            : batch         ? "nada foi gravado (lote)"
                            : done > failed ? "os arquivos anteriores ficaram gravados"
                                            : "nada foi gravado");
    if (worst != AG_DADO_INVALIDO) {
        message = str8_fmt(ctx->arena, "a gravação falhou: %s",
                           worst == AG_OCUPADO ? "o banco está em uso por outro processo (repita)"
                                               : "erro do banco");
    }
    return ag_emit_error(ctx, (Ag_Code) worst, message, ag_buf_done(&extra));
}

static int ag_op_importar(Ag_Ctx *ctx) { return ag_import_files(ctx, true, ag_has(ctx, "lote")); }
static int ag_op_validar(Ag_Ctx *ctx) { return ag_import_files(ctx, false, false); }

// ---- edital ativo -------------------------------------------------------------------------------

static int ag_op_edital_ativar(Ag_Ctx *ctx)
{
    Str8 cargo = ctx->args.positional[0];
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = cargo};
    if (!str8_equal(ag_scalar(ctx, "SELECT count(*) FROM cargo WHERE chave = ?1", &arg, 1),
                    S8("1"))) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             str8_fmt(ctx->arena,
                                      "o edital \"%.*s\" não foi importado (veja: editais)",
                                      (int) cargo.len, (const char *) cargo.data),
                             (Str8) {});
    }
    Str8 error = {};
    if (!db_set_active_cargo(ctx->db, ctx->arena, cargo, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    ctx->cargo = cargo;
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_cstr(&r, "{\"edital_ativo\":");
    ag_buf_json_string(&r, cargo);
    ag_buf_cstr(&r, "}");
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 id = 0;
    ctx->revision = ag_parse_i64(rev, &id) ? id : ctx->revision;
    return ag_emit_write(ctx, ag_buf_done(&r));
}

// ---- cronograma ---------------------------------------------------------------------------------

// Importa um documento (a mesma importação de sempre) e devolve o envelope de escrita ou o de erro.
// `base` é o caminho cuja pasta vale para os arquivos citados (um documento montado aqui não cita
// nenhum: "./agente.json"); `what` diz o que foi feito; `more`, membros a mais do resultado, já
// escritos (",\"renomeados\":[...]"), ou nada.
static int ag_import_document_with(Ag_Ctx *ctx, Str8 document, Str8 base, const char *what,
                                   Str8 more)
{
    Str8 error = {};
    Str8 summary = {};
    bool ok = import_json(ctx->db, ctx->arena, document, base, ctx->now, &summary, &error);
    Db_ImportReport report = db_last_import_report(ctx->db);
    if (!ok) {
        Ag_Buf extra = {.arena = ctx->arena};
        ag_buf_cstr(&extra, ",\"falhas\":");
        ag_report_failures(&extra, &report, (Str8) {});
        return ag_emit_error(ctx, ag_failure_code(ctx), error, ag_buf_done(&extra));
    }
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_cstr(&r, "{\"feito\":");
    ag_buf_json_string(&r, str8_cstr(what));
    ag_buf_cstr(&r, ",\"resumo\":");
    ag_buf_json_string(&r, summary);
    ag_report_outcome(ctx, &r, &report, "novos", "novo");
    ag_report_outcome(ctx, &r, &report, "alterados", "alterado");
    ag_report_outcome(ctx, &r, &report, "iguais", "igual");
    ag_report_outcome(ctx, &r, &report, "apagados", "apagado");
    ag_report_outcome(ctx, &r, &report, "concluidos", "concluido");
    ag_report_outcome(ctx, &r, &report, "reabertos", "reaberto");
    ag_buf_str(&r, more);
    ag_buf_cstr(&r, "}");
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 id = 0;
    ctx->revision = ag_parse_i64(rev, &id) ? id : ctx->revision;
    return ag_emit_write(ctx, ag_buf_done(&r));
}

static int ag_import_document(Ag_Ctx *ctx, Str8 document, Str8 base, const char *what)
{
    return ag_import_document_with(ctx, document, base, what, (Str8) {});
}

// dia definir: o arquivo precisa ser um cronograma, pelo campo "formato" dele (a importação confere
// o resto). Achar o nome em qualquer lugar do texto não bastava: um arquivo de notas com ele num
// título passava, e a importação, que reconhece o formato de verdade, lia os arquivos citados.
static int ag_op_dia_definir(Ag_Ctx *ctx)
{
    Str8 json = {};
    Str8 base = {};
    Str8 error = {};
    if (!ag_read_input(ctx, ctx->args.positional[0], &json, &base, &error)) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO, error, (Str8) {});
    }
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = json};
    if (!str8_equal(ag_scalar(ctx, "SELECT iif(json_valid(?1), json_extract(?1, '$.formato'), '')",
                              &arg, 1),
                    S8("concurseiro-cronograma"))) {
        return ag_emit_error(
            ctx, AG_DADO_INVALIDO,
            S8("dia definir só grava arquivos do formato \"concurseiro-cronograma\" "
               "(para os outros, use importar)"),
            (Str8) {});
    }
    return ag_import_document(ctx, json, base, "dias definidos");
}

// ---- personalização
// ------------------------------------------------------------------------------

// Um arquivo "concurseiro-personalizacao" escrito agora pela ferramenta, com a lista `remover`
// (JSON), importado como os outros (a validação, o arquivo velho e o diário são os da importação).
static int ag_personalization_remove(Ag_Ctx *ctx, Str8 remover, const char *what)
{
    Str8 author = ag_has(ctx, "autor") ? ag_arg(ctx, "autor") : S8("claude");
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = remover},
        {.kind = DB_CELL_TEXT, .s = author},
        {.kind = DB_CELL_TEXT, .s = ctx->now},
    };
    Str8 doc = ag_scalar(
        ctx,
        "SELECT json_object('formato', 'concurseiro-personalizacao', 'versao', 1, 'lote', "
        "json_object('chave', 'agente-' || replace(replace(replace(?3, '-', ''), ':', ''), ' ', "
        "'-'), 'autor', ?2, 'escrito_em', ?3), 'remover', json(?1))",
        args, ARRAY_COUNT(args));
    return ag_import_document(ctx, doc, S8("./agente.json"), what);
}

// personalizacao remover: tira um ajuste do agente (a chave, o alvo e o escopo).
static int ag_op_personalizacao_remover(Ag_Ctx *ctx)
{
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = ag_arg(ctx, "chave")},
        {.kind = DB_CELL_TEXT, .s = ag_has(ctx, "alvo") ? ag_arg(ctx, "alvo") : (Str8) {}},
        {.kind = DB_CELL_TEXT, .s = ag_has(ctx, "escopo") ? ag_arg(ctx, "escopo") : S8("edital")},
    };
    Str8 remover = ag_scalar(ctx,
                             "SELECT json_array(json_object('chave', ?1, 'escopo', ?3, "
                             "'alvo', nullif(?2, '')))",
                             args, ARRAY_COUNT(args));
    return ag_personalization_remove(ctx, remover, "ajuste removido");
}

// personalizacao voltar: tira tudo o que o agente ajustou no cargo em uso (ou no global): o que
// vale volta a ser a escolha do dono ou o padrão.
static int ag_op_personalizacao_voltar(Ag_Ctx *ctx)
{
    bool global = ag_has(ctx, "escopo") && str8_equal(ag_arg(ctx, "escopo"), S8("global"));
    Db_Arg arg = {.kind = DB_CELL_INT, .i = global ? 1 : 0};
    Str8 remover =
        ag_scalar(ctx,
                  "SELECT coalesce(json_group_array(json_object('chave', chave, 'escopo', "
                  "iif(?1, 'global', 'edital'), 'alvo', nullif(alvo, ''))), '[]') "
                  "FROM (SELECT chave, alvo FROM personalizacao WHERE por = 'agente' "
                  "AND cargo = iif(?1, '', (SELECT cargo FROM v_escopo)) ORDER BY chave, alvo)",
                  &arg, 1);
    if (str8_equal(remover, S8("[]"))) {
        Ag_Buf r = {.arena = ctx->arena};
        ag_buf_cstr(&r, "{\"feito\":\"nada a voltar\",\"resumo\":");
        ag_buf_json_string(&r, global ? S8("o agente não tem ajustes no global")
                                      : S8("o agente não tem ajustes neste edital"));
        ag_buf_cstr(&r, "}");
        return ag_emit_write(ctx, ag_buf_done(&r));
    }
    return ag_personalization_remove(ctx, remover, "personalização de volta");
}

// O cabeçalho de um documento de cronograma escrito agora pela ferramenta.
static void ag_plan_header(Ag_Ctx *ctx, Ag_Buf *b)
{
    Str8 author = ag_has(ctx, "autor") ? ag_arg(ctx, "autor") : S8("claude");
    Str8 stamp = str8_fmt(ctx->arena, "agente-%.4s%.2s%.2s-%.2s%.2s%.2s",
                          (const char *) ctx->now.data, (const char *) ctx->now.data + 5,
                          (const char *) ctx->now.data + 8, (const char *) ctx->now.data + 11,
                          (const char *) ctx->now.data + 14, (const char *) ctx->now.data + 17);
    ag_buf_cstr(b, "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":");
    ag_buf_json_string(b, stamp);
    ag_buf_cstr(b, ",\"autor\":");
    ag_buf_json_string(b, author);
    ag_buf_cstr(b, ",\"escrito_em\":");
    ag_buf_json_string(b, ctx->now);
    ag_buf_cstr(b, "},\"dias\":[");
}

static int ag_resume_block(Ag_Ctx *ctx, Str8 from, Str8 block, Str8 to, i64 position);

// O JSON novo do dia de origem e (se for outro dia) do de destino, com o bloco movido ou removido.
// O bloco de um dia que passou não sai dele: é retomado no destino (agente_realocar.c).
static int ag_move_block(Ag_Ctx *ctx, bool remove)
{
    if (ctx->now.len < 19) {
        return ag_emit_error(ctx, AG_BANCO, S8("o relógio do sistema não está disponível"),
                             (Str8) {});
    }
    Str8 from = ag_arg(ctx, "data");
    Str8 block = ag_arg(ctx, "bloco");
    Str8 to = remove ? from : ag_arg(ctx, "para");
    i64 position = 1000000;
    if (ag_has(ctx, "posicao")) {
        (void) ag_parse_i64(ag_arg(ctx, "posicao"), &position);
        if (position < 1 || position > 1000000) {
            return ag_emit_error(ctx, AG_USO, S8("--posicao: de 1 em diante"), (Str8) {});
        }
    }
    Db_Arg when[] = {
        {.kind = DB_CELL_TEXT, .s = from},
        {.kind = DB_CELL_TEXT, .s = ctx->now},
    };
    if (!remove && str8_equal(ag_scalar(ctx, "SELECT ?1 < date(?2, (SELECT desvio FROM v_virada))",
                                        when, ARRAY_COUNT(when)),
                              S8("1"))) {
        return ag_resume_block(ctx, from, block, to, position);
    }
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = from},
        {.kind = DB_CELL_TEXT, .s = block},
        {.kind = DB_CELL_TEXT, .s = to},
        {.kind = DB_CELL_INT, .i = position},
    };
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(
            ctx,
            "WITH s AS (SELECT json AS d FROM v_crono_dia_json WHERE data = ?1), "
            "t AS (SELECT json AS d FROM v_crono_dia_json WHERE data = ?3), "
            "b AS (SELECT j.value AS v FROM s, json_each(s.d, '$.blocos') AS j "
            "WHERE j.value ->> '$.chave' = ?2), "
            "s2 AS (SELECT json_set(s.d, '$.blocos', json((SELECT json_group_array(json(j.value) "
            "ORDER "
            "BY j.key) "
            "FROM json_each(s.d, '$.blocos') AS j WHERE j.value ->> '$.chave' <> ?2))) AS d FROM "
            "s), "
            "base AS (SELECT iif(?1 = ?3, (SELECT d FROM s2), (SELECT d FROM t)) AS d), "
            "t2 AS (SELECT json_set(base.d, '$.blocos', json((SELECT json_group_array(json(x.v) "
            "ORDER "
            "BY x.o) "
            "FROM (SELECT j.value AS v, j.key * 2 + 2 AS o FROM json_each(base.d, '$.blocos') AS j "
            "UNION ALL SELECT (SELECT v FROM b), ?4 * 2 - 1) AS x))) AS d FROM base WHERE base.d "
            "IS "
            "NOT NULL) "
            "SELECT (SELECT d FROM s2), (SELECT d FROM t2), (SELECT count(*) FROM b), "
            "(SELECT count(*) FROM s), (SELECT count(*) FROM t)",
            args, 4, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    const Db_Cell *c = table.cells;
    if (!str8_equal(c[3].text, S8("1"))) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             str8_fmt(ctx->arena, "não há plano para %.*s (veja: cronograma)",
                                      (int) from.len, (const char *) from.data),
                             (Str8) {});
    }
    if (!str8_equal(c[2].text, S8("1"))) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(ctx->arena, "o bloco \"%.*s\" não está no dia %.*s (veja: dia %.*s)",
                     (int) block.len, (const char *) block.data, (int) from.len,
                     (const char *) from.data, (int) from.len, (const char *) from.data),
            (Str8) {});
    }
    if (!remove && !str8_equal(c[4].text, S8("1"))) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(ctx->arena, "o dia de destino %.*s não tem plano (crie-o com dia definir)",
                     (int) to.len, (const char *) to.data),
            (Str8) {});
    }
    Ag_Buf doc = {.arena = ctx->arena};
    ag_plan_header(ctx, &doc);
    if (remove) {
        ag_buf_str(&doc, c[0].text);
    } else if (str8_equal(from, to)) {
        ag_buf_str(&doc, c[1].text);
    } else {
        ag_buf_str(&doc, c[0].text);
        ag_buf_cstr(&doc, ",");
        ag_buf_str(&doc, c[1].text);
    }
    ag_buf_cstr(&doc, "]}");
    return ag_import_document(ctx, ag_buf_done(&doc), S8("./agente.json"),
                              remove ? "bloco removido" : "bloco movido");
}

static int ag_op_bloco_mover(Ag_Ctx *ctx) { return ag_move_block(ctx, false); }
static int ag_op_bloco_remover(Ag_Ctx *ctx) { return ag_move_block(ctx, true); }

// dia antecipar: os blocos de um dia futuro vão para o fim de hoje (o dia de estudo de agora, pela
// virada), na ordem, sem o horário (o dono estuda agora) e sem disputar o principal de hoje. O
// bloco com progresso (concluído adiantado, tarefa feita, sessão de foco) fica no dia dele, como a
// importação exige; sem nenhum, o dia antecipado fica sem plano, para o agente replanejar dali em
// diante. A chave que hoje já tem (a revisão de cada dia, "rev-ce") chega com um sufixo
// ("rev-ce-2", o primeiro livre), como na realocação, e o resultado lista as trocadas. Uma
// transação só.
static int ag_op_dia_antecipar(Ag_Ctx *ctx)
{
    if (ctx->now.len < 19) {
        return ag_emit_error(ctx, AG_BANCO, S8("o relógio do sistema não está disponível"),
                             (Str8) {});
    }
    Str8 day = ag_arg(ctx, "data");
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = day},
        {.kind = DB_CELL_TEXT, .s = ctx->now},
    };
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(
            ctx,
            "WITH h AS (SELECT date(?2, desvio) AS d FROM v_virada), "
            "s AS (SELECT json AS d FROM v_crono_dia_json WHERE data = ?1), "
            "t AS (SELECT v.json AS d FROM v_crono_dia_json AS v, h WHERE v.data = h.d), "
            "tb AS (SELECT j.value AS v, j.key AS o FROM t, json_each(t.d, '$.blocos') AS j), "
            "sb AS (SELECT j.value AS v, j.key AS o, j.value ->> '$.chave' AS k FROM s, "
            "json_each(s.d, '$.blocos') AS j), "
            "sf AS (SELECT sb.*, (EXISTS (SELECT 1 FROM crono_bloco_feito WHERE data = ?1 AND "
            "bloco = sb.k) OR EXISTS (SELECT 1 FROM crono_tarefa_feito WHERE data = ?1 AND "
            "bloco = sb.k) OR EXISTS (SELECT 1 FROM sessao_foco WHERE bloco_data = ?1 AND "
            "bloco = sb.k)) AS fica FROM sb), "
            "ren AS (SELECT sf.k, iif(EXISTS (SELECT 1 FROM tb WHERE tb.v ->> '$.chave' = sf.k), "
            "sf.k || '-' || (1 + (SELECT count(*) FROM tb WHERE tb.v ->> '$.chave' = sf.k "
            "OR tb.v ->> '$.chave' GLOB sf.k || '-[0-9]*')), sf.k) AS nova FROM sf), "
            "vai AS (SELECT json_set(iif(EXISTS (SELECT 1 FROM tb WHERE tb.v ->> '$.principal'), "
            "json_remove(sf.v, '$.inicio', '$.principal'), json_remove(sf.v, '$.inicio')), "
            "'$.chave', ren.nova) AS v, 1000 + sf.o AS o, sf.k, ren.nova FROM sf "
            "JOIN ren ON ren.k = sf.k WHERE NOT sf.fica), "
            "base AS (SELECT coalesce((SELECT d FROM t), "
            "json_object('data', (SELECT d FROM h), 'blocos', json_array())) AS d), "
            "t2 AS (SELECT json_set(base.d, '$.blocos', json((SELECT json_group_array(json(x.v) "
            "ORDER BY x.o) FROM (SELECT v, o FROM tb UNION ALL SELECT v, o FROM vai) AS x))) "
            "AS d FROM base), "
            "s2 AS (SELECT iif(EXISTS (SELECT 1 FROM sf WHERE sf.fica), "
            "json_set(s.d, '$.blocos', json((SELECT json_group_array(json(sf.v) ORDER BY sf.o) "
            "FROM sf WHERE sf.fica))), json_object('data', ?1, 'apagar', json('true'))) AS d "
            "FROM s) "
            "SELECT (SELECT d FROM h), (SELECT count(*) FROM s), (SELECT count(*) FROM sb), "
            "(SELECT count(*) FROM vai), (SELECT json_group_array(json_object('chave', vai.nova, "
            "'era', vai.k)) FROM vai WHERE vai.nova <> vai.k), ?1 > (SELECT d FROM h), "
            "(SELECT d FROM t2), "
            "(SELECT d FROM s2)",
            args, 2, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    const Db_Cell *c = table.cells;
    Str8 today = c[0].text;
    if (!str8_equal(c[1].text, S8("1"))) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             str8_fmt(ctx->arena, "não há plano para %.*s (veja: cronograma)",
                                      (int) day.len, (const char *) day.data),
                             (Str8) {});
    }
    if (!str8_equal(c[5].text, S8("1"))) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             str8_fmt(ctx->arena, "só um dia depois de hoje (%.*s) se antecipa",
                                      (int) today.len, (const char *) today.data),
                             (Str8) {});
    }
    if (str8_equal(c[2].text, S8("0"))) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             str8_fmt(ctx->arena, "o dia %.*s não tem blocos (é folga)",
                                      (int) day.len, (const char *) day.data),
                             (Str8) {});
    }
    if (str8_equal(c[3].text, S8("0"))) {
        return ag_emit_error(
            ctx, AG_DADO_INVALIDO,
            str8_fmt(ctx->arena,
                     "os blocos de %.*s já têm progresso (concluídos adiantados): nada a antecipar",
                     (int) day.len, (const char *) day.data),
            (Str8) {});
    }
    Ag_Buf doc = {.arena = ctx->arena};
    ag_plan_header(ctx, &doc);
    ag_buf_str(&doc, c[6].text);
    ag_buf_cstr(&doc, ",");
    ag_buf_str(&doc, c[7].text);
    ag_buf_cstr(&doc, "]}");
    Ag_Buf extra = {.arena = ctx->arena};
    ag_buf_cstr(&extra, ",\"renomeados\":");
    ag_buf_str(&extra, c[4].text);
    return ag_import_document_with(ctx, ag_buf_done(&doc), S8("./agente.json"), "dia antecipado",
                                   ag_buf_done(&extra));
}

// bloco concluir / reabrir: só o bloco sem itens. O com itens (materiais, baterias, discursivas, o
// simulado, as notas da revisão) conclui sozinho quando eles terminam (migração 39), e a recusa diz
// quantos faltam.
static int ag_block_done(Ag_Ctx *ctx, bool done)
{
    if (done && ctx->now.len < 19) {
        return ag_emit_error(ctx, AG_BANCO, S8("o relógio do sistema não está disponível"),
                             (Str8) {});
    }
    Str8 date = ag_arg(ctx, "data");
    Str8 block = ag_arg(ctx, "bloco");
    Str8 error = {};
    if (!db_set_crono_block_done(ctx->db, ctx->arena, date, block, done, ctx->now,
                                 done ? ag_arg(ctx, "nota") : (Str8) {}, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_cstr(&r, "{\"data\":");
    ag_buf_json_string(&r, date);
    ag_buf_cstr(&r, ",\"bloco\":");
    ag_buf_json_string(&r, block);
    ag_buf_cstr(&r, done ? ",\"concluido\":true}" : ",\"concluido\":false}");
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 rid = 0;
    ctx->revision = ag_parse_i64(rev, &rid) ? rid : ctx->revision;
    return ag_emit_write(ctx, ag_buf_done(&r));
}

static int ag_op_bloco_concluir(Ag_Ctx *ctx) { return ag_block_done(ctx, true); }
static int ag_op_bloco_reabrir(Ag_Ctx *ctx) { return ag_block_done(ctx, false); }

static int ag_op_objetivo_concluir(Ag_Ctx *ctx)
{
    if (ctx->now.len < 19) {
        return ag_emit_error(ctx, AG_BANCO, S8("o relógio do sistema não está disponível"),
                             (Str8) {});
    }
    Str8 author = ag_has(ctx, "autor") ? ag_arg(ctx, "autor") : S8("claude");
    Ag_Buf doc = {.arena = ctx->arena};
    ag_buf_cstr(&doc, "{\"formato\":\"concurseiro-conclusoes\",\"versao\":1,\"autor\":");
    ag_buf_json_string(&doc, author);
    ag_buf_cstr(&doc, ",\"conclusoes\":[{\"data\":");
    ag_buf_json_string(&doc, ag_arg(ctx, "data"));
    ag_buf_cstr(&doc, ",\"bloco\":");
    ag_buf_json_string(&doc, ag_arg(ctx, "bloco"));
    ag_buf_cstr(&doc, ",\"tarefa\":");
    ag_buf_json_string(&doc, ag_arg(ctx, "tarefa"));
    ag_buf_cstr(&doc, ",\"concluida\":true,\"em\":");
    ag_buf_json_string(&doc, ctx->now);
    if (ag_has(ctx, "nota")) {
        ag_buf_cstr(&doc, ",\"nota\":");
        ag_buf_json_string(&doc, ag_arg(ctx, "nota"));
    }
    ag_buf_cstr(&doc, "}]}");
    return ag_import_document(ctx, ag_buf_done(&doc), S8("./agente.json"), "objetivo concluído");
}

// topico marcar / desmarcar: o estudo que o plano não deu (o bloco de estudo concluído já marca os
// tópicos dele, migração 64). --volta diz qual estudo inteiro do tópico (padrão: o em andamento,
// ou o 1º); sem --parte, a volta inteira; com --parte e --de, uma parte dela.
static int ag_topic_mark(Ag_Ctx *ctx, bool done)
{
    Str8 key = ctx->args.positional[0];
    bool has_part = ag_has(ctx, "parte");
    i64 volta = 0;
    i64 part = 0;
    i64 parts = 0;
    if (ag_has(ctx, "volta") &&
        (!ag_parse_i64(ag_arg(ctx, "volta"), &volta) || volta < 1 || volta > 20)) {
        return ag_emit_error(ctx, AG_USO, S8("--volta: de 1 a 20"), (Str8) {});
    }
    if (has_part && (!ag_parse_i64(ag_arg(ctx, "parte"), &part) || part < 1 || part > 20)) {
        return ag_emit_error(ctx, AG_USO, S8("--parte: de 1 a 20"), (Str8) {});
    }
    if (done && has_part != ag_has(ctx, "de")) {
        return ag_emit_error(ctx, AG_USO,
                             S8("--parte e --de vêm juntas (sem as duas, o tópico inteiro)"),
                             (Str8) {});
    }
    if (done && has_part &&
        (!ag_parse_i64(ag_arg(ctx, "de"), &parts) || parts < 2 || parts > 20 || part > parts)) {
        return ag_emit_error(ctx, AG_USO, S8("--de: de 2 a 20 partes, e a parte não passa dele"),
                             (Str8) {});
    }
    Str8 date = ag_has(ctx, "em") ? ag_arg(ctx, "em")
                                  : ag_scalar(ctx, "SELECT hoje FROM v_virada", nullptr, 0);
    Str8 error = {};
    bool ok = db_set_topic_study(ctx->db, ctx->arena, key, (i32) volta, (i32) part, (i32) parts,
                                 done, date, &error);
    if (!ok) {
        return ag_emit_db_error(ctx, error);
    }
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = key};
    Str8 state = ag_scalar(
        ctx,
        "SELECT json_object('topico', ?1, 'estudado_em', "
        "(SELECT concluido_em FROM marcacao WHERE item = ?1), 'voltas', "
        "coalesce((SELECT voltas FROM marcacao WHERE item = ?1), 0), 'partes', "
        "json((SELECT json_object('feitas', p.feitas, 'de', p.partes, 'ultima', p.ultima, "
        "'volta', p.volta) FROM v_topico_partes AS p WHERE p.chave = ?1)))",
        &arg, 1);
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 rid = 0;
    ctx->revision = ag_parse_i64(rev, &rid) ? rid : ctx->revision;
    return ag_emit_write(ctx, state);
}

static int ag_op_topico_marcar(Ag_Ctx *ctx) { return ag_topic_mark(ctx, true); }
static int ag_op_topico_desmarcar(Ag_Ctx *ctx) { return ag_topic_mark(ctx, false); }

// ---- pedidos ------------------------------------------------------------------------------------

// Muda o estado do pedido. `extra` (vazio, ou ",\"campo\":valor") entra no objeto do resultado.
static int ag_request_update(Ag_Ctx *ctx, Db_RequestState state, Str8 message, Str8 cargo,
                             Str8 extra)
{
    i64 id = 0;
    if (!ag_parse_i64(ctx->args.positional[0], &id)) {
        return ag_emit_error(ctx, AG_USO, S8("pedido: o id é um número"), (Str8) {});
    }
    Db_Arg arg = {.kind = DB_CELL_INT, .i = id};
    if (!str8_equal(ag_scalar(ctx, "SELECT count(*) FROM pedido WHERE id = ?1", &arg, 1),
                    S8("1"))) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(ctx->arena, "o pedido %lld não existe (veja: pedidos)", (long long) id),
            (Str8) {});
    }
    Str8 error = {};
    if (!db_request_update(ctx->db, ctx->arena, id, state, message, cargo, ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_str(&r, str8_fmt(ctx->arena, "{\"pedido\":%lld,\"estado\":", (long long) id));
    ag_buf_json_string(&r, db_request_state_name(state));
    ag_buf_str(&r, extra);
    ag_buf_cstr(&r, "}");
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 rid = 0;
    ctx->revision = ag_parse_i64(rev, &rid) ? rid : ctx->revision;
    return ag_emit_write(ctx, ag_buf_done(&r));
}

static int ag_op_pedido_assumir(Ag_Ctx *ctx)
{
    return ag_request_update(ctx, DB_REQUEST_EM_ANDAMENTO, ag_arg(ctx, "mensagem"), (Str8) {},
                             (Str8) {});
}

// Conclui o pedido, ligado ao edital importado. A conferência da entrega (o conferir do pedido, no
// edital dele) vai junto no resultado, só para o agente ver o que ficou faltando: concluir não
// depende dela (brain/fichas/README.md: a conferência é do agente, não uma trava).
static int ag_op_pedido_concluir(Ag_Ctx *ctx)
{
    Str8 cargo = ag_arg(ctx, "edital");
    i64 id = 0;
    bool parsed = ag_parse_i64(ctx->args.positional[0], &id);
    Db_Arg args[] = {{.kind = DB_CELL_TEXT, .s = cargo}, {.kind = DB_CELL_INT, .i = id}};
    Str8 extra = {};
    if (parsed && str8_equal(ag_scalar(ctx,
                                       "SELECT (SELECT count(*) FROM cargo WHERE chave = ?1) + "
                                       "(SELECT count(*) FROM pedido WHERE id = ?2)",
                                       args, 2),
                             S8("2"))) {
        Str8 error = {};
        bool other = !str8_equal(cargo, ctx->cargo);
        if (!other || db_use_cargo(ctx->db, ctx->arena, cargo, &error)) {
            Str8 report = {};
            Str8 pending = {};
            bool complete = false;
            if (ag_plan_check(ctx, id, &report, &complete, &pending, &error)) {
                extra = str8_fmt(ctx->arena, ",\"conferencia\":%.*s", (int) report.len,
                                 (const char *) report.data);
            }
            if (other) {
                Str8 ignored = {};
                (void) db_use_cargo(ctx->db, ctx->arena, (Str8) {}, &ignored); // volta ao ativo
            }
        }
    }
    return ag_request_update(ctx, DB_REQUEST_CONCLUIDO, ag_arg(ctx, "mensagem"), cargo, extra);
}

static int ag_op_pedido_falhar(Ag_Ctx *ctx)
{
    return ag_request_update(ctx, DB_REQUEST_ERRO, ag_arg(ctx, "mensagem"), (Str8) {}, (Str8) {});
}

// ---- o app aberto -------------------------------------------------------------------------------

// atualizar: uma linha "atualizar" no diário por domínio (o app aberto recarrega os que mudaram).
static int ag_op_atualizar(Ag_Ctx *ctx)
{
    Str8 only = ag_arg(ctx, "dominio");
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_cstr(&r, "{\"dominios\":[");
    bool first = true;
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        Str8 name = db_domain_name((Db_Domain) d);
        if (only.len > 0 && !str8_equal(only, S8("tudo")) && !str8_equal(only, name)) {
            continue;
        }
        Str8 error = {};
        if (!db_journal_add(ctx->db, ctx->arena, (Db_Domain) d, S8("tudo"), S8("atualizar"),
                            (Str8) {}, nullptr, &error)) {
            return ag_emit_db_error(ctx, error);
        }
        ag_buf_cstr(&r, first ? "" : ",");
        ag_buf_json_string(&r, name);
        first = false;
    }
    ag_buf_cstr(&r, "]}");
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 id = 0;
    ctx->revision = ag_parse_i64(rev, &id) ? id : ctx->revision;
    return ag_emit_write(ctx, ag_buf_done(&r));
}

#define AG_AVISO_MAX_CHARS 200u

// O texto de um aviso (do avisar e do mostrar): uma linha de 1 a AG_AVISO_MAX_CHARS caracteres,
// sem caractere de controle. Vazio se está bom; senão, o motivo (`op`: o nome da operação).
static Str8 ag_notice_text_error(Ag_Ctx *ctx, const char *op, Str8 text)
{
    u32 chars = 0;
    for (u64 i = 0; i < text.len; i++) {
        chars += ((unsigned) text.data[i] & 0xC0u) != 0x80u;
        if (text.data[i] < 0x20 || text.data[i] == 0x7F) {
            return str8_fmt(ctx->arena,
                            "%s: o texto não pode ter quebra de linha nem caractere de controle",
                            op);
        }
    }
    if (text.len == 0 || chars > AG_AVISO_MAX_CHARS || !utf8_is_valid(text)) {
        return str8_fmt(ctx->arena, "%s: o texto tem de 1 a %u caracteres", op, AG_AVISO_MAX_CHARS);
    }
    return (Str8) {};
}

// avisar: o texto vai no detalhe da linha "avisar" (domínio configuracao, chave "aviso").
static int ag_op_avisar(Ag_Ctx *ctx)
{
    Str8 text = str8_trim(ctx->args.positional[0]);
    Str8 bad = ag_notice_text_error(ctx, "avisar", text);
    if (bad.len > 0) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO, bad, (Str8) {});
    }
    Str8 kind = ag_has(ctx, "tipo") ? ag_arg(ctx, "tipo") : S8("info");
    Ag_Buf detail = {.arena = ctx->arena};
    ag_buf_cstr(&detail, "{\"texto\":");
    ag_buf_json_string(&detail, text);
    ag_buf_cstr(&detail, ",\"tipo\":");
    ag_buf_json_string(&detail, kind);
    ag_buf_cstr(&detail, "}");
    Str8 error = {};
    i64 id = 0;
    if (!db_journal_add(ctx->db, ctx->arena, DB_DOMAIN_CONFIGURACAO, S8("aviso"), S8("avisar"),
                        ag_buf_done(&detail), &id, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    ctx->revision = id;
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_str(&r, str8_fmt(ctx->arena, "{\"aviso\":%lld}", (long long) id));
    return ag_emit_write(ctx, ag_buf_done(&r));
}

// O alvo que cada tela do mostrar aceita: o parâmetro, a conferência (uma linha no cargo em uso) e
// o nome dele nas mensagens. Sem parâmetro: só a tela.
typedef struct Ag_ShowTarget {
    const char *screen;
    const char *param;
    const char *sql;
    const char *what;
} Ag_ShowTarget;

static const Ag_ShowTarget AG_SHOW_TARGETS[] = {
    {"cronograma", "dia", nullptr, "o dia"},
    {"edital", "item", "SELECT count(*) FROM v_item WHERE chave = ?1", "o item do edital"},
    {"notas", "nota", "SELECT count(*) FROM v_nota WHERE chave = ?1", "a nota"},
    {"questoes", "bateria", "SELECT count(*) FROM v_bateria WHERE chave = ?1", "a bateria"},
    {"materiais", "materia", "SELECT count(*) FROM v_item WHERE chave = ?1 AND nivel = 1",
     "a matéria"},
    {"simulados", "simulado", "SELECT count(*) FROM v_simulado WHERE chave = ?1", "o simulado"},
    {"evolucao", nullptr, nullptr, nullptr},
    {"configuracoes", nullptr, nullptr, nullptr},
};

// mostrar: o app aberto vai à tela e abre nela o alvo (uma linha "mostrar" no diário, domínio
// configuracao, chave "tela", com {"tela", "alvo", "etapa", "texto", "tipo"}); o app aplica como um
// clique do dono, quando ele não está num popup nem resolvendo (app_agent_show_apply).
static int ag_op_mostrar(Ag_Ctx *ctx)
{
    Str8 screen = ctx->args.positional[0];
    const Ag_ShowTarget *show = nullptr;
    for (u32 i = 0; i < ARRAY_COUNT(AG_SHOW_TARGETS) && show == nullptr; i++) {
        show = str8_equal(screen, str8_cstr(AG_SHOW_TARGETS[i].screen)) ? &AG_SHOW_TARGETS[i]
                                                                        : nullptr;
    }
    if (show == nullptr) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             S8("mostrar: a tela é cronograma, edital, notas, questoes, materiais, "
                                "simulados, evolucao ou configuracoes"),
                             (Str8) {});
    }
    // Cada alvo é de uma tela só; o etapa, só com o simulado.
    for (u32 i = 0; i < ARRAY_COUNT(AG_SHOW_TARGETS); i++) {
        const char *param = AG_SHOW_TARGETS[i].param;
        if (param != nullptr && &AG_SHOW_TARGETS[i] != show && ag_has(ctx, param)) {
            return ag_emit_error(ctx, AG_DADO_INVALIDO,
                                 str8_fmt(ctx->arena, "mostrar: --%s é da tela %s", param,
                                          AG_SHOW_TARGETS[i].screen),
                                 (Str8) {});
        }
    }
    Str8 target = show->param != nullptr ? ag_arg(ctx, show->param) : (Str8) {};
    if (ag_has(ctx, "etapa") && target.len == 0) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             S8("mostrar: --etapa vai com --simulado (a tela simulados)"),
                             (Str8) {});
    }
    if (target.len > 0 && show->sql != nullptr) {
        Db_Arg arg = {.kind = DB_CELL_TEXT, .s = target};
        if (!str8_equal(ag_scalar(ctx, show->sql, &arg, 1), S8("1"))) {
            return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                                 str8_fmt(ctx->arena,
                                          "mostrar: %s \"%.*s\" não existe no edital em estudo",
                                          show->what, (int) target.len, (const char *) target.data),
                                 (Str8) {});
        }
    }
    Str8 text = ag_has(ctx, "texto") ? str8_trim(ag_arg(ctx, "texto")) : (Str8) {};
    Str8 bad = ag_has(ctx, "texto") ? ag_notice_text_error(ctx, "mostrar", text) : (Str8) {};
    if (bad.len > 0) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO, bad, (Str8) {});
    }
    Ag_Buf detail = {.arena = ctx->arena};
    ag_buf_cstr(&detail, "{\"tela\":");
    ag_buf_json_string(&detail, screen);
    if (target.len > 0) {
        ag_buf_cstr(&detail, ",\"alvo\":");
        ag_buf_json_string(&detail, target);
    }
    if (ag_has(ctx, "etapa")) {
        ag_buf_cstr(&detail, ",\"etapa\":");
        ag_buf_json_string(&detail, ag_arg(ctx, "etapa"));
    }
    if (text.len > 0) {
        ag_buf_cstr(&detail, ",\"texto\":");
        ag_buf_json_string(&detail, text);
        ag_buf_cstr(&detail, ",\"tipo\":");
        ag_buf_json_string(&detail, ag_has(ctx, "tipo") ? ag_arg(ctx, "tipo") : S8("info"));
    }
    ag_buf_cstr(&detail, "}");
    Str8 detail_json = ag_buf_done(&detail);
    Str8 error = {};
    i64 id = 0;
    if (!db_journal_add(ctx->db, ctx->arena, DB_DOMAIN_CONFIGURACAO, S8("tela"), S8("mostrar"),
                        detail_json, &id, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    ctx->revision = id;
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_str(&r, str8_fmt(ctx->arena, "{\"mostrar\":%lld,\"pedido\":", (long long) id));
    ag_buf_str(&r, detail_json);
    ag_buf_cstr(&r, "}");
    return ag_emit_write(ctx, ag_buf_done(&r));
}
