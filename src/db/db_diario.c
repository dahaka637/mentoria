// db_diario.c — o diário de mudanças (brain/API/banco-de-dados.md, "O diário de mudanças"; a tabela
// e os gatilhos em db_esquema_19.sql; a seção "Diário de mudanças" de db.h): o ator das escritas da
// conexão, as duas funções SQL que os gatilhos chamam, a leitura pelos agentes e pelo app aberto e
// a linha avulsa.

// Os nomes no banco, na ordem dos enums.
static const char *const DB_ACTOR_NAMES[] = {"dono", "agente", "app"};
static const char *const DB_DOMAIN_NAMES[] = {
    "edital",  "cronograma", "material",   "nota",         "questao",
    "bateria", "simulado",   "observacao", "configuracao", "pedido",
};
static_assert(ARRAY_COUNT(DB_ACTOR_NAMES) == DB_ACTOR_APP + 1);
static_assert(ARRAY_COUNT(DB_DOMAIN_NAMES) == DB_DOMAIN_COUNT);
static_assert(DB_DOMAIN_COUNT <= 32); // a máscara de db_changed_domains

Str8 db_actor_name(Db_Actor actor)
{
    ASSERT(actor <= DB_ACTOR_APP);
    return str8_cstr(DB_ACTOR_NAMES[actor]);
}

Str8 db_domain_name(Db_Domain domain)
{
    ASSERT(domain < DB_DOMAIN_COUNT);
    return str8_cstr(DB_DOMAIN_NAMES[domain]);
}

void db_set_actor(Db *db, Db_Actor actor)
{
    ASSERT(db != nullptr && actor <= DB_ACTOR_APP);
    db->actor = actor;
}

// ---- As funções dos gatilhos ------------------------------------------------------------------
// Lidas do Db da conexão (clientdata: o Db muda de lugar na abertura, a conexão não).

static const Db *db_sql_owner(sqlite3_context *context)
{
    return sqlite3_get_clientdata(sqlite3_context_db_handle(context), DB_CLIENT_DATA);
}

// ator_atual(): "dono", "agente" ou "app".
static void db_sql_actor(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    (void) argc;
    (void) argv;
    const Db *db = db_sql_owner(context);
    if (db == nullptr) {
        sqlite3_result_error(context, "ator_atual: conexão sem banco do MentorIA", -1);
        return;
    }
    sqlite3_result_text(context, DB_ACTOR_NAMES[db->actor], -1, SQLITE_STATIC);
}

// diario_quieto(): 1 enquanto uma importação ou uma migração roda (os gatilhos não gravam).
static void db_sql_quiet(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    (void) argc;
    (void) argv;
    const Db *db = db_sql_owner(context);
    if (db == nullptr) {
        sqlite3_result_error(context, "diario_quieto: conexão sem banco do MentorIA", -1);
        return;
    }
    sqlite3_result_int(context, db->quiet > 0);
}

static bool db_journal_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error)
{
    // INNOCUOUS: os gatilhos do esquema as chamam, e com trusted_schema desligado só uma função
    // inócua roda dentro de um gatilho (ler o ator não tem efeito nenhum). Nem DETERMINISTIC nem
    // DIRECTONLY: o valor muda entre as instruções, e o uso é justamente nos gatilhos.
    int flags = SQLITE_UTF8 | SQLITE_INNOCUOUS;
    int rc = sqlite3_create_function_v2(conn, "ator_atual", 0, flags, nullptr, db_sql_actor,
                                        nullptr, nullptr, nullptr);
    if (rc == SQLITE_OK) {
        rc = sqlite3_create_function_v2(conn, "diario_quieto", 0, flags, nullptr, db_sql_quiet,
                                        nullptr, nullptr, nullptr);
    }
    return rc == SQLITE_OK || db_fail_sqlite(conn, arena, rc, context, error);
}

// ---- As linhas das importações ----------------------------------------------------------------
// Dentro da transação da importação, antes do COMMIT, com o cargo do arquivo em uso
// (db_import_scope_begin): uma linha por objeto novo, alterado ou apagado do relatório
// (temp.importacao_objeto), na ordem dele. Um tipo que não está aqui não tem domínio e a
// importação falha (NOT NULL): todo tipo novo de objeto precisa dizer o dele.
static const char DB_SQL_DIARIO_IMPORTACAO[] =
    "INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe) "
    "SELECT strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), "
    "(SELECT cargo FROM v_escopo), "
    "CASE tipo WHEN 'edital' THEN 'edital' WHEN 'cargo' THEN 'edital' WHEN 'item' THEN 'edital' "
    "WHEN 'dia' THEN 'cronograma' WHEN 'descarte' THEN 'cronograma' "
    "WHEN 'objetivo' THEN 'cronograma' WHEN 'material' THEN 'material' WHEN 'nota' THEN 'nota' "
    "WHEN 'texto_base' THEN 'questao' WHEN 'questao' THEN 'questao' "
    "WHEN 'discursiva' THEN 'questao' WHEN 'correcao' THEN 'questao' "
    "WHEN 'bateria' THEN 'bateria' WHEN 'simulado' THEN 'simulado' "
    "WHEN 'observacao' THEN 'observacao' WHEN 'ficha' THEN 'configuracao' "
    "WHEN 'personalizacao' THEN 'configuracao' END, "
    "chave, "
    "CASE estado WHEN 'novo' THEN 'criou' WHEN 'alterado' THEN 'alterou' "
    "WHEN 'apagado' THEN 'apagou' WHEN 'concluido' THEN 'concluiu' "
    "WHEN 'reaberto' THEN 'reabriu' END, "
    "json_object('tipo', tipo) "
    "FROM temp.importacao_objeto "
    "WHERE estado IN ('novo', 'alterado', 'apagado', 'concluido', 'reaberto') "
    "ORDER BY ordem, rowid";

static bool db_journal_import(Db *db, Arena *arena, const char *context, Str8 *error)
{
    return db_exec(db->conn, arena, DB_SQL_DIARIO_IMPORTACAO, context, error);
}

// ---- Leitura ------------------------------------------------------------------------------------

static bool db_name_index(Str8 name, const char *const *names, u32 count, u32 *index)
{
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(name, str8_cstr(names[i]))) {
            *index = i;
            return true;
        }
    }
    return false;
}

bool db_last_change_id(Db *db, Arena *arena, i64 *id, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && id != nullptr && error != nullptr);
    db_call_begin(db, error);
    *id = 0;
    return db_query_i64(db->conn, arena, "SELECT coalesce(max(id), 0) FROM mudanca",
                        "erro ao ler o diário de mudanças", id, error);
}

bool db_agent_changed_since(Db *db, Arena *arena, i64 after, bool *changed, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && changed != nullptr && error != nullptr);
    db_call_begin(db, error);
    *changed = false;
    const char *context = "erro ao ler o diário de mudanças";
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "SELECT EXISTS (SELECT 1 FROM mudanca WHERE id > ?1 AND ator = 'agente')",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, after);
    int rc = sqlite3_step(stmt);
    *changed = rc == SQLITE_ROW && sqlite3_column_int64(stmt, 0) != 0;
    bool ok = rc == SQLITE_ROW || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_change_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_Change *c = row;
    Str8 actor = {};
    Str8 domain = {};
    u32 actor_index = 0;
    u32 domain_index = 0;
    bool ok = db_col_i64(stmt, 0, &c->id) && c->id > 0 &&
              db_col_line(stmt, 1, arena, &c->instant) && c->instant.len == 19 &&
              db_col_line(stmt, 2, arena, &actor) &&
              db_name_index(actor, DB_ACTOR_NAMES, ARRAY_COUNT(DB_ACTOR_NAMES), &actor_index) &&
              db_col_line(stmt, 3, arena, &c->cargo) && db_col_line(stmt, 4, arena, &domain) &&
              db_name_index(domain, DB_DOMAIN_NAMES, DB_DOMAIN_COUNT, &domain_index) &&
              db_col_line(stmt, 5, arena, &c->key) && c->key.len > 0 &&
              db_col_line(stmt, 6, arena, &c->action) && c->action.len > 0 &&
              db_column_utf8(stmt, 7, arena, &c->detail);
    c->actor = (Db_Actor) actor_index;
    c->domain = (Db_Domain) domain_index;
    return ok;
}

bool db_load_changes(Db *db, Arena *arena, i64 after, u32 limit, Db_ChangeList *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_ChangeList) {};
    const char *context = "erro ao ler o diário de mudanças";
    if (limit == 0 || limit > DB_CHANGES_MAX) {
        db_call_begin(db, error);
        return db_fail(arena, error, "%s: o limite vai de 1 a %u linhas (pedido: %u)", context,
                       DB_CHANGES_MAX, limit);
    }
    Db_Load ld = {};
    if (!db_load_begin(&ld, db, arena, context, error)) {
        return db_load_end(&ld, false);
    }
    // Uma linha além do limite diz se há mais; a contagem (que dimensiona o vetor) é só da página.
    Str8 args[] = {str8_fmt(ld.temp, "%lld", (long long) MAX(after, 0)),
                   str8_fmt(ld.temp, "%u", limit + 1)};
    u32 count = 0;
    bool ok = db_load_rows(&ld,
                           "SELECT id, instante, ator, coalesce(cargo, ''), dominio, chave, acao, "
                           "coalesce(detalhe, ''), count(*) OVER () FROM (SELECT * FROM v_mudanca "
                           "WHERE id > CAST(?1 AS INTEGER) ORDER BY id "
                           "LIMIT CAST(?2 AS INTEGER)) ORDER BY id",
                           args, ARRAY_COUNT(args), 8, sizeof(Db_Change), db_change_row,
                           "diário de mudanças", (void **) &out->changes, &count);
    if (ok) {
        out->more = count > limit;
        out->count = MIN(count, limit);
    }
    return db_load_end(&ld, ok);
}

bool db_changed_domains(Db *db, Arena *arena, i64 after, u32 *domains, i64 *last, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && domains != nullptr && last != nullptr &&
           error != nullptr);
    *domains = 0;
    *last = 0;
    Db_Load ld = {};
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler o diário de mudanças", error) &&
              db_query_i64(ld.conn, ld.temp, "SELECT coalesce(max(id), 0) FROM mudanca", ld.context,
                           last, &ld.message);
    if (ok && after > *last) {
        // O diário voltou para trás (outro banco, uma cópia restaurada): tudo pode ter mudado.
        *domains = (1u << DB_DOMAIN_COUNT) - 1u;
        return db_load_end(&ld, true);
    }
    sqlite3_stmt *stmt =
        ok ? db_prepare(ld.conn, ld.temp,
                        "SELECT DISTINCT dominio FROM mudanca WHERE id > ?1 AND id <= ?2 "
                        "AND (cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo))",
                        ld.context, &ld.message)
           : nullptr;
    if (stmt != nullptr) {
        db_bind_i64(stmt, 1, after);
        db_bind_i64(stmt, 2, *last);
        int rc = SQLITE_ROW;
        while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            u32 index = 0;
            ok = db_name_index(db_column_view(stmt, 0), DB_DOMAIN_NAMES, DB_DOMAIN_COUNT, &index) ||
                 db_load_inconsistent(&ld, "diário de mudanças");
            *domains |= ok ? 1u << index : 0u;
        }
        if (ok && rc != SQLITE_DONE) {
            ok = db_load_fail_sqlite(&ld, rc);
        }
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    if (!ok) {
        *domains = 0;
        *last = 0;
    }
    return db_load_end(&ld, ok);
}

typedef struct Db_NoticeRow {
    Str8 text;
    Str8 kind;
} Db_NoticeRow;

static bool db_notice_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_NoticeRow *n = row;
    return db_column_utf8(stmt, 0, arena, &n->text) && db_column_utf8(stmt, 1, arena, &n->kind);
}

bool db_load_notice(Db *db, Arena *arena, i64 after, Str8 *text, Str8 *kind, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && text != nullptr && kind != nullptr &&
           error != nullptr);
    *text = (Str8) {};
    *kind = (Str8) {};
    Db_Load ld = {};
    if (!db_load_begin(&ld, db, arena, "erro ao ler o diário de mudanças", error)) {
        return db_load_end(&ld, false);
    }
    Str8 args[] = {str8_fmt(ld.temp, "%lld", (long long) MAX(after, 0))};
    Db_NoticeRow *rows = nullptr;
    u32 count = 0;
    // O detalhe que não é JSON (uma linha gravada por fora) não vira aviso.
    bool ok = db_load_rows(&ld,
                           "SELECT coalesce(detalhe ->> '$.texto', ''), "
                           "coalesce(detalhe ->> '$.tipo', ''), count(*) OVER () FROM ("
                           "SELECT detalhe FROM mudanca WHERE id > CAST(?1 AS INTEGER) "
                           "AND acao = 'avisar' AND json_valid(detalhe) "
                           "AND (cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo)) "
                           "ORDER BY id DESC LIMIT 1)",
                           args, ARRAY_COUNT(args), 2, sizeof(Db_NoticeRow), db_notice_row,
                           "diário de mudanças", (void **) &rows, &count);
    if (ok && count == 1) {
        *text = rows[0].text;
        *kind = rows[0].kind;
    }
    return db_load_end(&ld, ok) && count == 1;
}

static bool db_show_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_Show *s = row;
    return db_column_utf8(stmt, 0, arena, &s->screen) &&
           db_column_utf8(stmt, 1, arena, &s->target) && db_column_utf8(stmt, 2, arena, &s->step) &&
           db_column_utf8(stmt, 3, arena, &s->text) && db_column_utf8(stmt, 4, arena, &s->kind);
}

bool db_load_show(Db *db, Arena *arena, i64 after, Db_Show *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_Show) {};
    Db_Load ld = {};
    if (!db_load_begin(&ld, db, arena, "erro ao ler o diário de mudanças", error)) {
        return db_load_end(&ld, false);
    }
    Str8 args[] = {str8_fmt(ld.temp, "%lld", (long long) MAX(after, 0))};
    Db_Show *rows = nullptr;
    u32 count = 0;
    bool ok =
        db_load_rows(&ld,
                     "SELECT coalesce(detalhe ->> '$.tela', ''), "
                     "coalesce(detalhe ->> '$.alvo', ''), coalesce(detalhe ->> '$.etapa', ''), "
                     "coalesce(detalhe ->> '$.texto', ''), coalesce(detalhe ->> '$.tipo', ''), "
                     "count(*) OVER () FROM ("
                     "SELECT detalhe FROM mudanca WHERE id > CAST(?1 AS INTEGER) "
                     "AND acao = 'mostrar' AND json_valid(detalhe) "
                     "AND (cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo)) "
                     "ORDER BY id DESC LIMIT 1)",
                     args, ARRAY_COUNT(args), 5, sizeof(Db_Show), db_show_row, "diário de mudanças",
                     (void **) &rows, &count);
    if (ok && count == 1) {
        *out = rows[0];
    }
    return db_load_end(&ld, ok) && count == 1;
}

// ---- A linha avulsa -----------------------------------------------------------------------------

static bool db_journal_action_ok(Str8 action)
{
    if (action.len == 0 || action.len > 32) {
        return false;
    }
    for (u64 i = 0; i < action.len; i++) {
        u8 c = action.data[i];
        if (!((c >= 'a' && c <= 'z') || c == '_')) {
            return false;
        }
    }
    return true;
}

bool db_journal_add(Db *db, Arena *arena, Db_Domain domain, Str8 key, Str8 action, Str8 detail,
                    i64 *id, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && domain < DB_DOMAIN_COUNT && error != nullptr);
    db_call_begin(db, error);
    if (id != nullptr) {
        *id = 0;
    }
    const char *context = "erro ao gravar no diário de mudanças";
    if (key.len == 0 || key.len > 1000 || memchr(key.data, 0, key.len) != nullptr ||
        !utf8_is_valid(key) || db_text_has_control(key)) {
        return db_fail(arena, error,
                       "%s: a chave precisa ter de 1 a 1000 caracteres, sem "
                       "caractere de controle",
                       context);
    }
    if (!db_journal_action_ok(action)) {
        Str8 shown = db_excerpt(action);
        return db_fail(arena, error,
                       "%s: \"%.*s\" não é uma ação (de 1 a 32 letras minúsculas e _, como "
                       "\"atualizar\" ou \"avisar\")",
                       context, (int) shown.len, (const char *) shown.data);
    }
    if (detail.len > 0 &&
        (detail.len > DB_JOURNAL_DETAIL_MAX || memchr(detail.data, 0, detail.len) != nullptr ||
         !utf8_is_valid(detail))) {
        return db_fail(arena, error, "%s: o detalhe passa de %u bytes ou não é texto UTF-8",
                       context, DB_JOURNAL_DETAIL_MAX);
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // O detalhe é um objeto JSON (gravado compacto) ou nada; o cargo é o em uso, menos nas
    // preferências e nos pedidos, que valem para o banco inteiro.
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe) "
        "SELECT strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), "
        "iif(?1 IN ('configuracao', 'pedido'), NULL, (SELECT cargo FROM v_escopo)), ?1, ?2, ?3, "
        "iif(?4 = '', NULL, json(?4)) "
        "WHERE ?4 = '' OR (json_valid(?4) AND json_type(?4) = 'object') RETURNING id",
        context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, db_domain_name(domain));
        db_bind_text(stmt, 2, key);
        db_bind_text(stmt, 3, action);
        db_bind_text(stmt, 4, detail);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            if (id != nullptr) {
                *id = sqlite3_column_int64(stmt, 0);
            }
            rc = sqlite3_step(stmt);
        } else if (rc == SQLITE_DONE) {
            ok = db_fail(arena, error, "%s: o detalhe precisa ser um objeto JSON ({ ... })",
                         context);
        }
        ok = ok && (rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error));
        sqlite3_finalize(stmt);
    }
    if (!ok) {
        db_rollback(db->conn);
        if (id != nullptr) {
            *id = 0;
        }
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}
