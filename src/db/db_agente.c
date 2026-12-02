// db_agente.c — a leitura genérica que a ferramenta dos agentes usa (ver db.h, "Leitura para a
// ferramenta dos agentes"): uma transação de leitura, a consulta com parâmetros que devolve as
// células em texto e a consulta do próprio agente (a operação `sql`), sem poder escrever.
//
// O SQL das operações de leitura mora na ferramenta (src/agente/), sobre as visões; aqui só há o
// que precisa do SQLite: executar, ler e proteger. O agente escreve SQL de fora: só entra por
// db_select_sandbox, que combina três travas (brain/API/operacoes.md, "sql"): query_only da
// conexão, o autorizador (só SELECT, leitura e as funções que não tocam arquivo) e um teto de
// trabalho.

// contem(texto, busca): 1 se `busca` aparece em `texto` sem caixa nem acento ("Licitação" contém
// "LICITACAO"; str8_find_folded, a mesma busca do app), 0 se não; a busca vazia casa com tudo, e
// NULL em qualquer um dá NULL. A busca das operações de lista da ferramenta e o `sql` usam.
static void db_sql_contains(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    (void) argc;
    if (sqlite3_value_type(argv[0]) == SQLITE_NULL || sqlite3_value_type(argv[1]) == SQLITE_NULL) {
        sqlite3_result_null(context);
        return;
    }
    const u8 *text = sqlite3_value_text(argv[0]);
    u64 text_len = (u64) sqlite3_value_bytes(argv[0]);
    const u8 *needle = sqlite3_value_text(argv[1]);
    u64 needle_len = (u64) sqlite3_value_bytes(argv[1]);
    if (needle_len == 0) {
        sqlite3_result_int(context, 1);
        return;
    }
    if (text == nullptr || needle == nullptr) {
        sqlite3_result_error_nomem(context);
        return;
    }
    u64 begin = 0;
    u64 end = 0;
    sqlite3_result_int(
        context,
        str8_find_folded(str8(text, text_len), str8(needle, needle_len), &begin, &end) ? 1 : 0);
}

static bool db_reading_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error)
{
    // DIRECTONLY, como as outras: o esquema não pode depender dela.
    int flags = SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_DIRECTONLY;
    int rc = sqlite3_create_function_v2(conn, "contem", 2, flags, nullptr, db_sql_contains, nullptr,
                                        nullptr, nullptr);
    return rc == SQLITE_OK || db_fail_sqlite(conn, arena, rc, context, error);
}

// Cada célula e cada nome ficam na arena; o teto de bytes conta o texto das células.
typedef struct Db_TableBuilder {
    Arena *arena;
    Db_Table *table;
    u64 cap_rows;
    u64 bytes;
} Db_TableBuilder;

static void db_table_columns(sqlite3_stmt *stmt, Arena *arena, Db_Table *out)
{
    *out = (Db_Table) {.column_count = (u32) sqlite3_column_count(stmt)};
    out->columns = PUSH_ARRAY(arena, Str8, out->column_count > 0 ? out->column_count : 1u);
    for (u32 c = 0; c < out->column_count; c++) {
        const char *name = sqlite3_column_name(stmt, (int) c);
        out->columns[c] = str8_copy(arena, str8_cstr(name != nullptr ? name : ""));
    }
}

// Os bytes do texto que a linha atual de `stmt` daria (os números, uns poucos; um blob, a descrição
// dele): conferidos contra o teto antes de copiar.
static u64 db_table_row_bytes(sqlite3_stmt *stmt, u32 column_count)
{
    u64 bytes = 0;
    for (u32 c = 0; c < column_count; c++) {
        int type = sqlite3_column_type(stmt, (int) c);
        bytes += type == SQLITE_TEXT   ? (u64) sqlite3_column_bytes(stmt, (int) c)
                 : type == SQLITE_NULL ? 0u
                                       : 32u;
    }
    return bytes;
}

// Lê as linhas de `stmt` (já preparada e ligada) até os tetos: uma linha que passaria do teto de
// bytes não é copiada (nem a primeira), e a leitura sai truncada. `rc` fica com o último passo.
static int db_table_read(sqlite3_stmt *stmt, Arena *arena, u64 max_rows, u64 max_bytes,
                         Db_Table *out)
{
    db_table_columns(stmt, arena, out);
    u64 cap = 0;
    u64 bytes = 0;
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->row_count >= max_rows ||
            db_table_row_bytes(stmt, out->column_count) > max_bytes - MIN(bytes, max_bytes)) {
            out->truncated = true;
            rc = SQLITE_DONE;
            break;
        }
        if (out->row_count == cap) {
            u64 grown = cap == 0 ? 64u : cap * 2u;
            Db_Cell *cells = PUSH_ARRAY(arena, Db_Cell, grown * (out->column_count + 1u));
            if (out->row_count > 0) {
                memcpy(cells, out->cells, sizeof(Db_Cell) * out->row_count * out->column_count);
            }
            out->cells = cells;
            cap = grown;
        }
        Db_Cell *row = out->cells + out->row_count * out->column_count;
        for (u32 c = 0; c < out->column_count; c++) {
            int type = sqlite3_column_type(stmt, (int) c);
            Db_Cell *cell = &row[c];
            switch (type) {
            case SQLITE_INTEGER:
                cell->kind = DB_CELL_INT;
                break;
            case SQLITE_FLOAT:
                cell->kind = DB_CELL_REAL;
                break;
            case SQLITE_BLOB:
                cell->kind = DB_CELL_BLOB;
                break;
            case SQLITE_NULL:
                cell->kind = DB_CELL_NULL;
                break;
            default:
                cell->kind = DB_CELL_TEXT;
                break;
            }
            if (type == SQLITE_BLOB) {
                cell->text =
                    str8_fmt(arena, "blob de %d bytes", sqlite3_column_bytes(stmt, (int) c));
            } else if (type != SQLITE_NULL) {
                cell->text = str8_copy(arena, db_column_view(stmt, (int) c));
            }
            bytes += cell->text.len;
        }
        out->row_count++;
    }
    return rc;
}

bool db_batch_begin(Db *db, Arena *arena, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr && !db->batch);
    db_call_begin(db, error);
    // O cache maior vale para o lote inteiro: uma transação só, que cresce a cada arquivo.
    if (!db_cache_raise(db->conn, arena, "erro ao abrir o lote", &db->batch_cache, error)) {
        return false;
    }
    if (!db_begin_write(db->conn, arena, "erro ao abrir o lote", error)) {
        db_cache_restore(db->conn, arena, db->batch_cache);
        return false;
    }
    db->batch = true;
    return true;
}

bool db_batch_end(Db *db, Arena *arena, bool commit, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr && db->batch);
    db_call_begin(db, error);
    db->batch = false;
    bool ok = true;
    if (!commit) {
        db_rollback(db->conn);
    } else {
        ok = db_commit(db->conn, arena, "erro ao confirmar o lote", error);
    }
    db_cache_restore(db->conn, arena, db->batch_cache);
    return ok;
}

bool db_copy_to(Db *db, Arena *arena, Str8 file, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao copiar o banco";
    if (file.len == 0 || memchr(file.data, 0, file.len) != nullptr || !utf8_is_valid(file)) {
        return db_fail(arena, error, "%s: o caminho de destino não serve", context);
    }
    // Como a cópia de antes de migrar: o destino aparece completo ou não aparece (o VACUUM INTO vai
    // para um .tmp, gravado até o disco, e só então troca de nome).
    FileInfo info = {};
    Str8 reason = {};
    if (!file_info(arena, file, &info, &reason)) {
        return db_fail(arena, error, "%s: %.*s", context, (int) reason.len,
                       (const char *) reason.data);
    }
    if (info.kind != FILE_KIND_MISSING) {
        return db_fail(arena, error, "%s: \"%.*s\" já existe (a cópia não sobrescreve)", context,
                       (int) file.len, (const char *) file.data);
    }
    Str8 temporary = str8_fmt(arena, "%.*s.tmp", (int) file.len, (const char *) file.data);
    if (!file_delete(arena, temporary, &reason)) {
        return db_fail(arena, error,
                       "%s: a cópia interrompida \"%.*s\" não pôde ser apagada (%.*s)", context,
                       (int) temporary.len, (const char *) temporary.data, (int) reason.len,
                       (const char *) reason.data);
    }
    i64 synchronous = 1; // NORMAL, o da conexão do app (db_open)
    bool ok = db_query_i64(db->conn, arena, "PRAGMA synchronous", context, &synchronous, error) &&
              db_exec(db->conn, arena, "PRAGMA synchronous = FULL", context, error);
    if (ok) {
        db_preload(db->conn, arena);
        sqlite3_stmt *stmt = db_prepare(db->conn, arena, "VACUUM INTO ?1", context, error);
        if (stmt != nullptr) {
            db_bind_text(stmt, 1, temporary);
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
        } else {
            ok = false;
        }
        Str8 ignored = {};
        (void) db_exec(db->conn, arena,
                       str8_to_cstr(arena, str8_fmt(arena, "PRAGMA synchronous = %lld",
                                                    (long long) synchronous)),
                       context, &ignored);
    }
    if (ok && !file_rename(arena, temporary, file, &reason)) {
        ok = db_fail(arena, error, "%s: a cópia não pôde ser gravada (%.*s)", context,
                     (int) reason.len, (const char *) reason.data);
    }
    if (!ok) {
        (void) file_delete(arena, temporary, &reason);
    }
    return ok;
}

bool db_read_begin(Db *db, Arena *arena, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    return db_exec(db->conn, arena, "BEGIN", "erro ao abrir a leitura", error);
}

void db_read_end(Db *db)
{
    ASSERT(db != nullptr);
    db_rollback(db->conn);
}

bool db_select(Db *db, Arena *arena, Str8 sql, const Db_Arg *args, u32 arg_count, u64 max_rows,
               u64 max_bytes, Db_Table *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_Table) {};
    const char *context = "erro ao ler o banco";
    if (sql.len == 0 || sql.len > (u64) INT32_MAX) {
        return db_fail(arena, error, "%s: SQL vazio ou grande demais", context);
    }
    sqlite3_stmt *stmt = nullptr;
    int rc =
        sqlite3_prepare_v3(db->conn, (const char *) sql.data, (int) sql.len, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        sqlite3_finalize(stmt);
        return db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    for (u32 i = 0; i < arg_count; i++) {
        switch (args[i].kind) {
        case DB_CELL_INT:
            db_bind_i64(stmt, (int) i + 1, args[i].i);
            break;
        case DB_CELL_TEXT:
            db_bind_text(stmt, (int) i + 1, args[i].s);
            break;
        default:
            sqlite3_bind_null(stmt, (int) i + 1);
            break;
        }
    }
    rc = db_table_read(stmt, arena, max_rows, max_bytes, out);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

// ---- O SQL do agente ----------------------------------------------------------------------------

// Funções que tocam arquivo, carregam código ou mexem no analisador de texto do SQLite.
static bool db_sandbox_function_ok(const char *name)
{
    static const char *const denied[] = {"load_extension", "fts3_tokenizer", "readfile",
                                         "writefile",      "edit",           "zipfile"};
    if (name == nullptr) {
        return false;
    }
    for (u32 i = 0; i < ARRAY_COUNT(denied); i++) {
        if (sqlite3_stricmp(name, denied[i]) == 0) {
            return false;
        }
    }
    return true;
}

// PRAGMA que só lê (a lista inteira) ou que só lê quando não tem argumento (`PRAGMA user_version`
// lê; `PRAGMA user_version = 5` escreve).
static bool db_sandbox_pragma_ok(const char *name, const char *arg)
{
    static const char *const always[] = {
        "table_info",  "table_xinfo",      "table_list",    "index_list",      "index_info",
        "index_xinfo", "foreign_key_list", "database_list", "compile_options", "function_list"};
    static const char *const bare[] = {"user_version", "schema_version", "data_version",
                                       "page_count",   "freelist_count", "page_size",
                                       "encoding"};
    if (name == nullptr) {
        return false;
    }
    for (u32 i = 0; i < ARRAY_COUNT(always); i++) {
        if (sqlite3_stricmp(name, always[i]) == 0) {
            return true;
        }
    }
    for (u32 i = 0; i < ARRAY_COUNT(bare); i++) {
        if (sqlite3_stricmp(name, bare[i]) == 0) {
            return arg == nullptr;
        }
    }
    return false;
}

static int db_sandbox_authorize(void *user, int action, const char *a, const char *b, const char *c,
                                const char *d)
{
    (void) user;
    (void) c;
    (void) d;
    switch (action) {
    case SQLITE_SELECT:
    case SQLITE_READ:
    case SQLITE_RECURSIVE:
        return SQLITE_OK;
    case SQLITE_FUNCTION:
        return db_sandbox_function_ok(b) ? SQLITE_OK : SQLITE_DENY;
    case SQLITE_PRAGMA:
        return db_sandbox_pragma_ok(a, b) ? SQLITE_OK : SQLITE_DENY;
    default:
        return SQLITE_DENY; // ATTACH, INSERT, UPDATE, DELETE, CREATE, DROP, transação...
    }
}

// O teto de trabalho: o SQLite chama de 1000 em 1000 instruções da sua máquina; passado o limite,
// a consulta é interrompida. Cerca de 1 s de trabalho no pior caso (100 milhões de instruções).
#ifndef DB_SANDBOX_MAX_CALLS // os testes encurtam o teto
#    define DB_SANDBOX_MAX_CALLS 100000
#endif
#define DB_SANDBOX_MAX_LENGTH (16 * 1024 * 1024) // uma string ou blob só

static int db_sandbox_progress(void *user)
{
    i64 *calls = user;
    return ++*calls > DB_SANDBOX_MAX_CALLS ? 1 : 0;
}

bool db_select_sandbox(Db *db, Arena *arena, Str8 sql, u64 max_rows, u64 max_bytes, Db_Table *out,
                       Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_Table) {};
    const char *context = "sql";
    if (sql.len == 0 || sql.len > 65536 || memchr(sql.data, 0, sql.len) != nullptr ||
        !utf8_is_valid(sql)) {
        return db_fail(arena, error, "%s: o SQL precisa ter de 1 a 65536 bytes de texto UTF-8",
                       context);
    }
    sqlite3 *conn = db->conn;
    bool ok = db_exec(conn, arena, "PRAGMA query_only = ON", context, error);
    if (!ok) {
        return false;
    }
    i64 calls = 0;
    int old_length = sqlite3_limit(conn, SQLITE_LIMIT_LENGTH, DB_SANDBOX_MAX_LENGTH);
    sqlite3_set_authorizer(conn, db_sandbox_authorize, nullptr);
    sqlite3_progress_handler(conn, 1000, db_sandbox_progress, &calls);
    sqlite3_stmt *stmt = nullptr;
    const char *tail = nullptr;
    int rc = sqlite3_prepare_v3(conn, (const char *) sql.data, (int) sql.len, 0, &stmt, &tail);
    if (rc == SQLITE_AUTH) {
        sqlite3_finalize(stmt);
        stmt = nullptr;
        db->failure = DB_FAILURE_DATA;
        ok = db_fail(arena, error,
                     "%s: o SQL não é permitido: só consulta (SELECT) sobre as tabelas e visões, "
                     "sem ATTACH, sem PRAGMA que escreve e sem funções que tocam arquivo",
                     context);
    } else if (rc != SQLITE_OK) {
        sqlite3_finalize(stmt);
        stmt = nullptr;
        db_fail_sqlite(conn, arena, rc, context, error);
        db->failure = DB_FAILURE_DATA; // o SQL é do agente: um erro de sintaxe é dado
        ok = false;
    } else {
        Str8 rest =
            str8_trim(str8((const u8 *) tail, (u64) ((const char *) sql.data + sql.len - tail)));
        while (rest.len > 0 && rest.data[0] == ';') {
            rest = str8_trim(str8_skip(rest, 1));
        }
        if (stmt == nullptr) {
            ok = db_fail(arena, error, "%s: o SQL está vazio", context);
        } else if (rest.len > 0) {
            ok = db_fail(arena, error, "%s: só uma instrução por chamada", context);
        } else if (!sqlite3_stmt_readonly(stmt)) {
            ok = db_fail(arena, error, "%s: o SQL escreveria no banco: só leitura", context);
        }
    }
    if (ok) {
        rc = db_table_read(stmt, arena, max_rows, max_bytes, out);
        if (rc == SQLITE_INTERRUPT) {
            ok = db_fail(arena, error,
                         "%s: a consulta passou do teto de trabalho e foi interrompida", context);
        } else if (rc != SQLITE_DONE) {
            ok = db_fail_sqlite(conn, arena, rc, context, error);
            db->failure = DB_FAILURE_DATA;
        }
    }
    sqlite3_finalize(stmt);
    sqlite3_progress_handler(conn, 0, nullptr, nullptr);
    sqlite3_set_authorizer(conn, nullptr, nullptr);
    sqlite3_limit(conn, SQLITE_LIMIT_LENGTH, old_length);
    (void) db_exec(conn, arena, "PRAGMA query_only = OFF", context, &(Str8) {});
    if (!ok) {
        *out = (Db_Table) {};
    }
    return ok;
}
