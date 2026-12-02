// db_load.c — o esqueleto das leituras para a tela das seções de questões, simulados e evolução
// (ver db.h): uma transação de leitura sobre um rascunho, o vetor de linhas de uma consulta e as
// colunas com limites.
//
// Toda leitura do módulo segue o mesmo desenho: db_load_begin abre a transação de leitura (as
// consultas veem o mesmo retrato do banco) e um rascunho para a mensagem de erro; as consultas
// leem para a arena do chamador; db_load_end encerra a transação e, em falha, devolve a arena ao
// ponto em que estava e escreve a mensagem em `error`. O banco é dado de fora (um agente pode
// editá-lo com o sqlite3): toda linha é conferida, e o que não bate vira "os dados estão
// inconsistentes", nunca leitura fora dos limites.

// Teto de linhas de uma consulta; nada legítimo chega perto (um banco adulterado não pede memória
// sem fim).
#define DB_LOAD_MAX_ROWS 1000000

typedef struct Db_Load {
    sqlite3 *conn;
    Arena *arena; // a do chamador: o resultado
    Arena *temp;  // o rascunho (mensagens e passagens intermediárias)
    TempArena scratch;
    u64 start; // arena_pos(arena) na abertura
    const char *context;
    Str8 message; // o motivo da falha, no rascunho
    Str8 *error;
    bool silent; // a falha "sem cargo ativo" não escreve erro
} Db_Load;

static bool db_load_begin(Db_Load *ld, Db *db, Arena *arena, const char *context, Str8 *error)
{
    db_call_begin(db, error);
    *ld = (Db_Load) {
        .conn = db->conn,
        .arena = arena,
        .start = arena_pos(arena),
        .scratch = scratch_begin(&arena, 1),
        .context = context,
        .error = error,
    };
    ld->temp = ld->scratch.arena;
    return db_exec(ld->conn, ld->temp, "BEGIN", context, &ld->message);
}

// Encerra a leitura: `ok` false devolve a arena ao ponto da abertura e escreve a mensagem.
static bool db_load_end(Db_Load *ld, bool ok)
{
    db_rollback(ld->conn); // encerra a transação de leitura
    if (!ok) {
        arena_pop_to(ld->arena, ld->start);
        if (!ld->silent) {
            *ld->error = ld->message.len > 0
                             ? str8_copy(ld->arena, ld->message)
                             : str8_fmt(ld->arena, "%s: falha desconhecida", ld->context);
        }
    }
    scratch_end(ld->scratch);
    return ok;
}

// O banco não bate com o esquema ou com as contagens (editado por fora).
static bool db_load_inconsistent(Db_Load *ld, const char *what)
{
    db_set_failure(ld->conn, DB_FAILURE_DATABASE);
    return db_fail(ld->temp, &ld->message, "%s: os dados estão inconsistentes no banco (%s)",
                   ld->context, what);
}

// A falha de uma consulta do próprio programa.
static bool db_load_fail_sqlite(Db_Load *ld, int rc)
{
    return db_fail_sqlite(ld->conn, ld->temp, rc, ld->context, &ld->message);
}

// Há cargo ativo? Sem ele, as telas mostram o estado vazio: `*has` false e nada de erro.
static bool db_load_has_cargo(Db_Load *ld, bool *has)
{
    i64 n = 0;
    bool ok = db_query_i64(ld->conn, ld->temp, "SELECT count(*) FROM v_escopo", ld->context, &n,
                           &ld->message);
    *has = n > 0;
    return ok;
}

// Compara dois textos pelos bytes (UTF-8 em ordem de código, a mesma ordem que o SQLite dá às datas
// e aos instantes): negativo, zero ou positivo.
static int db_text_compare(Str8 a, Str8 b)
{
    int c = memcmp(a.data != nullptr ? a.data : (const u8 *) "",
                   b.data != nullptr ? b.data : (const u8 *) "", (size_t) MIN(a.len, b.len));
    if (c != 0) {
        return c;
    }
    return a.len < b.len ? -1 : (a.len > b.len ? 1 : 0);
}

// Colunas com limite.
static bool db_col_u32(sqlite3_stmt *stmt, int column, u32 *out)
{
    i64 value = sqlite3_column_int64(stmt, column);
    if (value < 0 || value > 1000000000) {
        return false;
    }
    *out = (u32) value;
    return true;
}

static bool db_col_i32(sqlite3_stmt *stmt, int column, i32 *out)
{
    i64 value = sqlite3_column_int64(stmt, column);
    if (value < INT32_MIN || value > INT32_MAX) {
        return false;
    }
    *out = (i32) value;
    return true;
}

static bool db_col_i64(sqlite3_stmt *stmt, int column, i64 *out)
{
    i64 value = sqlite3_column_int64(stmt, column);
    if (value < 0) {
        return false;
    }
    *out = value;
    return true;
}

// Inteiro opcional: 0 quando NULL.
static bool db_col_u32_or_zero(sqlite3_stmt *stmt, int column, u32 *out)
{
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) {
        *out = 0;
        return true;
    }
    return db_col_u32(stmt, column, out);
}

// Texto da coluna copiado para a arena; false quando não é UTF-8 nem limpo de controle (as linhas
// de uma tela não têm quebra de linha). NULL vira vazio.
static bool db_col_line(sqlite3_stmt *stmt, int column, Arena *arena, Str8 *out)
{
    return db_column_utf8(stmt, column, arena, out) && !db_text_has_control(*out);
}

// Lê uma linha da consulta no `row` (um elemento do vetor, já zerado).
typedef bool (*Db_RowReader)(sqlite3_stmt *stmt, Arena *arena, void *row);

// Roda `sql` com os parâmetros de texto `args` e lê todas as linhas num vetor de `row_size` bytes
// em `arena`; a coluna `total_column` traz count(*) OVER (), o total de linhas (que dimensiona o
// vetor). `what` nomeia o conteúdo para a mensagem de inconsistência. Nenhuma linha: `*rows`
// nullptr e `*count` 0.
static bool db_load_rows(Db_Load *ld, const char *sql, const Str8 *args, u32 arg_count,
                         int total_column, u64 row_size, Db_RowReader reader, const char *what,
                         void **rows, u32 *count)
{
    *rows = nullptr;
    *count = 0;
    sqlite3_stmt *stmt = db_prepare(ld->conn, ld->temp, sql, ld->context, &ld->message);
    if (stmt == nullptr) {
        return false;
    }
    for (u32 i = 0; i < arg_count; i++) {
        db_bind_text(stmt, (int) i + 1, args[i]);
    }
    u32 total = 0;
    u8 *data = nullptr;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (*count == 0) {
            ok = db_col_u32(stmt, total_column, &total) && total > 0 && total <= DB_LOAD_MAX_ROWS;
            data = ok ? (u8 *) arena_push_array(ld->arena, row_size, total, 16) : nullptr;
        }
        ok = ok && *count < total && reader(stmt, ld->arena, data + (u64) *count * row_size);
        if (ok) {
            (*count)++;
        } else {
            db_load_inconsistent(ld, what);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_load_fail_sqlite(ld, rc);
    }
    sqlite3_finalize(stmt);
    if (ok && *count != total) {
        ok = db_load_inconsistent(ld, what);
    }
    *rows = ok ? data : nullptr;
    return ok;
}

// Uma linha só (a primeira) de `sql`; `*found` diz se veio.
static bool db_load_one(Db_Load *ld, const char *sql, const Str8 *args, u32 arg_count,
                        Db_RowReader reader, const char *what, void *row, bool *found)
{
    *found = false;
    sqlite3_stmt *stmt = db_prepare(ld->conn, ld->temp, sql, ld->context, &ld->message);
    if (stmt == nullptr) {
        return false;
    }
    for (u32 i = 0; i < arg_count; i++) {
        db_bind_text(stmt, (int) i + 1, args[i]);
    }
    int rc = sqlite3_step(stmt);
    bool ok = true;
    if (rc == SQLITE_ROW) {
        ok = reader(stmt, ld->arena, row) || db_load_inconsistent(ld, what);
        *found = ok;
    } else if (rc != SQLITE_DONE) {
        ok = db_load_fail_sqlite(ld, rc);
    }
    sqlite3_finalize(stmt);
    return ok;
}
