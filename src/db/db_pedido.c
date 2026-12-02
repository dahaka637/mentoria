// db_pedido.c — os pedidos ao agente (brain/API/banco-de-dados.md, "Os pedidos"; a tabela em
// db_esquema_34.sql; a seção "Pedidos" de db.h): a análise de um edital e o plano pré-edital. Criar
// (com o PDF já copiado por quem cria), ler e avançar os estados, com as regras de quem pode o quê.

static const char *const DB_REQUEST_KIND_NAMES[] = {"analise_edital", "plano_pre_edital"};
static_assert(ARRAY_COUNT(DB_REQUEST_KIND_NAMES) == DB_REQUEST_KIND_COUNT);

Str8 db_request_kind_name(Db_RequestKind kind)
{
    ASSERT(kind < DB_REQUEST_KIND_COUNT);
    return str8_cstr(DB_REQUEST_KIND_NAMES[kind]);
}

static const char *const DB_REQUEST_STATE_NAMES[] = {"recebido", "em_andamento", "concluido",
                                                     "erro", "cancelado"};
static_assert(ARRAY_COUNT(DB_REQUEST_STATE_NAMES) == DB_REQUEST_STATE_COUNT);

Str8 db_request_state_name(Db_RequestState state)
{
    ASSERT(state < DB_REQUEST_STATE_COUNT);
    return str8_cstr(DB_REQUEST_STATE_NAMES[state]);
}

// Um texto do pedido: UTF-8, sem caractere de controle, de 1 a `max` bytes.
static bool db_request_text_ok(Str8 text, u64 max)
{
    return text.len > 0 && text.len <= max && memchr(text.data, 0, text.len) == nullptr &&
           utf8_is_valid(text) && !db_text_has_control(text);
}

static bool db_request_sha_ok(Str8 sha)
{
    if (sha.len != SHA256_HEX_BYTES) {
        return false;
    }
    for (u64 i = 0; i < sha.len; i++) {
        u8 c = sha.data[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool db_request_create(Db *db, Arena *arena, const Db_RequestNew *request, Str8 now, i64 *id,
                       Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && request != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (id != nullptr) {
        *id = 0;
    }
    const char *context = "erro ao criar o pedido de análise";
    if (request->kind >= DB_REQUEST_KIND_COUNT) {
        return db_fail(arena, error, "%s: o tipo do pedido é desconhecido", context);
    }
    bool no_file =
        request->file.len == 0 && request->sha256.len == 0 && request->original_name.len == 0;
    if (no_file && request->kind == DB_REQUEST_ANALISE_EDITAL) {
        return db_fail(arena, error, "%s: a análise de um edital precisa do PDF dele", context);
    }
    if (no_file) {
        // Sem PDF (o pré-edital sem o edital anterior): nada do arquivo a conferir.
    } else if (!db_request_sha_ok(request->sha256)) {
        return db_fail(arena, error,
                       "%s: o resumo do arquivo precisa ser o SHA-256 em 64 dígitos hexadecimais "
                       "minúsculos",
                       context);
    }
    Str8 expected = str8_fmt(arena, "arquivos/editais/%.*s.pdf", (int) request->sha256.len,
                             (const char *) request->sha256.data);
    if (!no_file && !str8_equal(request->file, expected)) {
        return db_fail(arena, error,
                       "%s: o PDF de um pedido fica em \"%.*s\", relativo à pasta do banco",
                       context, (int) expected.len, (const char *) expected.data);
    }
    if (!no_file && !db_request_text_ok(request->original_name, 255)) {
        return db_fail(arena, error,
                       "%s: o nome original do arquivo precisa ter de 1 a 255 bytes de texto, sem "
                       "caractere de controle",
                       context);
    }
    if (request->params.len > 0 &&
        (memchr(request->params.data, 0, request->params.len) != nullptr ||
         !utf8_is_valid(request->params))) {
        return db_fail(arena, error, "%s: os parâmetros precisam ser um objeto JSON ({ ... })",
                       context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // Os parâmetros, compactos; o mesmo arquivo com um pedido aberto é recusado (o índice parcial
    // pedido_aberto garante; aqui, com a mensagem).
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "SELECT json_valid(?1) AND json_type(?1) = 'object', "
        "(SELECT id FROM pedido WHERE sha256 = ?2 AND estado IN ('recebido', 'em_andamento'))",
        context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, request->params);
        db_bind_text(stmt, 2, request->sha256);
        int rc = sqlite3_step(stmt);
        if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (sqlite3_column_int(stmt, 0) == 0) {
            ok = db_fail(arena, error, "%s: os parâmetros precisam ser um objeto JSON ({ ... })",
                         context);
        } else if (sqlite3_column_type(stmt, 1) != SQLITE_NULL) {
            ok = db_fail(arena, error, "%s: este arquivo já tem um pedido aberto (o %lld)", context,
                         (long long) sqlite3_column_int64(stmt, 1));
        }
        sqlite3_finalize(stmt);
    }
    stmt = ok ? db_prepare(db->conn, arena,
                           "INSERT INTO pedido (tipo, estado, arquivo, sha256, nome_original, "
                           "parametros, criado_em, atualizado_em) VALUES (?6, 'recebido', "
                           "nullif(?1, ''), nullif(?2, ''), nullif(?3, ''), json(?4), ?5, ?5) "
                           "RETURNING id",
                           context, error)
              : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, request->file);
        db_bind_text(stmt, 2, request->sha256);
        db_bind_text(stmt, 3, request->original_name);
        db_bind_text(stmt, 4, request->params);
        db_bind_text(stmt, 5, now);
        db_bind_text(stmt, 6, db_request_kind_name(request->kind));
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            if (id != nullptr) {
                *id = sqlite3_column_int64(stmt, 0);
            }
            rc = sqlite3_step(stmt);
        }
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    if (!ok && id != nullptr) {
        *id = 0;
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

static bool db_request_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_Request *r = row;
    Str8 state = {};
    u32 index = 0;
    i64 days = 0;
    i64 weekday = -1;
    i64 weekend = -1;
    bool ok =
        db_col_i64(stmt, 0, &r->id) && r->id > 0 && db_col_line(stmt, 1, arena, &r->kind) &&
        db_col_line(stmt, 2, arena, &state) &&
        db_name_index(state, DB_REQUEST_STATE_NAMES, DB_REQUEST_STATE_COUNT, &index) &&
        db_col_line(stmt, 3, arena, &r->file) && db_col_line(stmt, 4, arena, &r->sha256) &&
        db_col_line(stmt, 5, arena, &r->original_name) &&
        db_column_utf8(stmt, 6, arena, &r->params) && db_col_line(stmt, 7, arena, &r->message) &&
        db_col_line(stmt, 8, arena, &r->cargo) && db_col_line(stmt, 9, arena, &r->created_at) &&
        db_col_line(stmt, 10, arena, &r->updated_at) &&
        db_col_line(stmt, 11, arena, &r->want_cargo) && db_col_line(stmt, 12, arena, &r->start) &&
        db_col_i64(stmt, 13, &days) && db_column_utf8(stmt, 16, arena, &r->routine) &&
        db_col_line(stmt, 17, arena, &r->goal) && db_col_line(stmt, 18, arena, &r->exam_month);
    weekday = sqlite3_column_int64(stmt, 14); // -1: AUTO (db_col_i64 recusa negativo)
    weekend = sqlite3_column_int64(stmt, 15);
    r->days = ok && days >= 0 && days < 128 ? (u32) days : 0;
    r->weekday_minutes = (i32) CLAMP(weekday, -1, 1440);
    r->weekend_minutes = (i32) CLAMP(weekend, -1, 1440);
    r->state = (Db_RequestState) index;
    return ok;
}

bool db_load_requests(Db *db, Arena *arena, Db_Request **out, u32 *count, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && count != nullptr &&
           error != nullptr);
    *out = nullptr;
    *count = 0;
    Db_Load ld = {};
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler os pedidos", error) &&
              db_load_rows(&ld,
                           "SELECT id, tipo, estado, coalesce(arquivo, ''), coalesce(sha256, ''), "
                           "coalesce(nome_original, ''), parametros, "
                           "coalesce(mensagem, ''), coalesce(cargo, ''), criado_em, atualizado_em, "
                           // Os parâmetros do popup já em campos (o app não lê JSON): o cargo
                           // pedido, o início, os dias em bits (seg = 1 ... dom = 64), os minutos
                           // da semana e do fim de semana (-1: AUTO ou ausente) e a rotina.
                           "coalesce(json_extract(parametros, '$.cargo'), ''), "
                           "coalesce(json_extract(parametros, '$.inicio'), ''), "
                           "(SELECT coalesce(sum(CASE value WHEN 'seg' THEN 1 WHEN 'ter' THEN 2 "
                           "WHEN 'qua' THEN 4 WHEN 'qui' THEN 8 WHEN 'sex' THEN 16 "
                           "WHEN 'sab' THEN 32 WHEN 'dom' THEN 64 ELSE 0 END), 0) "
                           "FROM json_each(parametros, '$.dias')), "
                           "coalesce(json_extract(parametros, '$.tempo.semana_minutos'), -1), "
                           "coalesce(json_extract(parametros, '$.tempo.fim_de_semana_minutos'), "
                           "-1), coalesce(json_extract(parametros, '$.rotina'), ''), "
                           // O pré-edital: o objetivo e a previsão da prova ("AAAA-MM").
                           "coalesce(json_extract(parametros, '$.objetivo'), ''), "
                           "coalesce(json_extract(parametros, '$.previsao_prova'), ''), "
                           "count(*) OVER () FROM pedido ORDER BY id DESC",
                           nullptr, 0, 19, sizeof(Db_Request), db_request_row, "pedidos",
                           (void **) out, count);
    return db_load_end(&ld, ok);
}

// As passagens de estado permitidas (de → para) e quem as faz: o agente avança, o dono cancela.
static bool db_request_move_ok(Db_RequestState from, Db_RequestState to, Db_Actor actor)
{
    if (to == DB_REQUEST_CANCELADO) {
        return actor == DB_ACTOR_DONO &&
               (from == DB_REQUEST_RECEBIDO || from == DB_REQUEST_EM_ANDAMENTO ||
                from == DB_REQUEST_ERRO);
    }
    if (actor != DB_ACTOR_AGENTE) {
        return false;
    }
    switch (to) {
    case DB_REQUEST_EM_ANDAMENTO: // começar, dar notícia do andamento ou tentar de novo
        return from == DB_REQUEST_RECEBIDO || from == DB_REQUEST_EM_ANDAMENTO ||
               from == DB_REQUEST_ERRO;
    case DB_REQUEST_CONCLUIDO:
        return from == DB_REQUEST_EM_ANDAMENTO;
    case DB_REQUEST_ERRO:
        return from == DB_REQUEST_RECEBIDO || from == DB_REQUEST_EM_ANDAMENTO;
    case DB_REQUEST_RECEBIDO:
    case DB_REQUEST_CANCELADO:
    case DB_REQUEST_STATE_COUNT:
        break;
    }
    return false;
}

bool db_request_update(Db *db, Arena *arena, i64 id, Db_RequestState state, Str8 message,
                       Str8 cargo, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && state < DB_REQUEST_STATE_COUNT && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao atualizar o pedido de análise";
    if (message.len > 0 && !db_request_text_ok(message, 2000)) {
        return db_fail(arena, error,
                       "%s: a mensagem passa de 2000 bytes ou tem caractere de controle", context);
    }
    if (state == DB_REQUEST_ERRO && message.len == 0) {
        return db_fail(arena, error, "%s: um pedido com erro precisa dizer o motivo (a mensagem)",
                       context);
    }
    if ((state == DB_REQUEST_CONCLUIDO) != (cargo.len > 0)) {
        return db_fail(arena, error,
                       state == DB_REQUEST_CONCLUIDO
                           ? "%s: um pedido concluído diz o cargo que a análise importou"
                           : "%s: só um pedido concluído diz o cargo",
                       context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool exists = false;
    bool ok = cargo.len == 0 || db_cargo_exists(db, arena, cargo, context, &exists, error);
    if (ok && cargo.len > 0 && !exists) {
        ok = db_cargo_unknown(arena, cargo, context, error);
    }
    // Com o estado de antes, o outro pedido aberto do mesmo arquivo, se houver: o dono pode ter
    // reenviado o PDF depois de um erro, e um arquivo só tem um pedido aberto (pedido_aberto).
    sqlite3_stmt *stmt =
        ok ? db_prepare(db->conn, arena,
                        "SELECT estado, atualizado_em, (SELECT o.id FROM pedido AS o "
                        "WHERE o.sha256 = p.sha256 AND o.id <> p.id "
                        "AND o.estado IN ('recebido', 'em_andamento')) "
                        "FROM pedido AS p WHERE p.id = ?1",
                        context, error)
           : nullptr;
    u32 from = 0;
    if (stmt != nullptr) {
        db_bind_i64(stmt, 1, id);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok = db_fail(arena, error, "%s: não há pedido %lld", context, (long long) id);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (!db_name_index(db_column_view(stmt, 0), DB_REQUEST_STATE_NAMES,
                                  DB_REQUEST_STATE_COUNT, &from)) {
            db_set_failure(db->conn, DB_FAILURE_DATABASE);
            ok = db_fail(arena, error, "%s: o pedido %lld está inconsistente no banco", context,
                         (long long) id);
        } else if (!db_request_move_ok((Db_RequestState) from, state, db->actor)) {
            Str8 a = db_actor_name(db->actor);
            ok = db_fail(arena, error,
                         "%s: o pedido %lld está \"%s\" e não passa a \"%s\" pelo %.*s (o agente "
                         "avança os estados; o dono cancela)",
                         context, (long long) id, DB_REQUEST_STATE_NAMES[from],
                         DB_REQUEST_STATE_NAMES[state], (int) a.len, (const char *) a.data);
        } else if (db_text_compare(now, db_column_view(stmt, 1)) < 0) {
            ok = db_fail(arena, error, "%s: o instante vem antes da última mudança do pedido",
                         context);
        } else if (state == DB_REQUEST_EM_ANDAMENTO &&
                   sqlite3_column_type(stmt, 2) != SQLITE_NULL) {
            ok = db_fail(arena, error,
                         "%s: o arquivo do pedido %lld já tem outro pedido aberto (o %lld)",
                         context, (long long) id, (long long) sqlite3_column_int64(stmt, 2));
        }
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    // Tentar de novo depois de um erro tira o motivo dele (o pedido que volta ao andamento e
    // conclui não mostra a falha velha); o diário guarda o histórico.
    bool retry = from == DB_REQUEST_ERRO && state == DB_REQUEST_EM_ANDAMENTO;
    stmt = ok ? db_prepare(db->conn, arena,
                           "UPDATE pedido SET estado = ?2, "
                           "mensagem = coalesce(nullif(?3, ''), iif(?6, NULL, mensagem)), "
                           "cargo = nullif(?4, ''), atualizado_em = ?5 WHERE id = ?1",
                           context, error)
              : nullptr;
    if (stmt != nullptr) {
        db_bind_i64(stmt, 1, id);
        db_bind_text(stmt, 2, db_request_state_name(state));
        db_bind_text(stmt, 3, message);
        db_bind_text(stmt, 4, cargo);
        db_bind_text(stmt, 5, now);
        db_bind_i64(stmt, 6, retry ? 1 : 0);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}
