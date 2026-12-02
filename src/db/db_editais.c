// db_editais.c — os editais importados, para Configurações (ver a seção "Editais" de db.h): a lista
// dos cargos de todos os editais no banco, com os dados do edital e o que a análise estruturou; a
// troca do cargo ativo (db_set_active_cargo) e o cargo em uso de uma conexão (db_use_cargo, sobre o
// escopo de db.c).

static const char DB_SQL_CARGOS[] =
    "SELECT c.chave, c.nome, e.orgao, e.numero, e.banca, e.fonte, e.publicado_em, e.prova_em, "
    "e.prova_confirmada, coalesce(c.requisito, ''), coalesce(c.vagas, ''), "
    "coalesce(c.carga_horaria, ''), c.vencimento_centavos, "
    "coalesce(c.nota_minima_centesimos, -1), "
    "(SELECT count(*) FROM item AS m WHERE m.cargo = c.chave AND m.pai IS NULL), "
    "(SELECT count(*) FROM item AS f WHERE f.cargo = c.chave "
    "AND NOT EXISTS (SELECT 1 FROM item AS x WHERE x.pai = f.chave)), "
    "c.chave IS (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo'), count(*) OVER () "
    "FROM cargo AS c JOIN edital AS e ON e.chave = c.edital "
    "ORDER BY e.publicado_em DESC, e.orgao, c.nome";

// O vencimento é opcional no formato do edital: NULL vira -1 ("não diz"); um valor negativo no
// banco é dado inconsistente.
static bool db_col_salary(sqlite3_stmt *stmt, int column, i64 *out)
{
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) {
        *out = -1;
        return true;
    }
    return db_col_i64(stmt, column, out);
}

static bool db_cargo_summary_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_CargoSummary *c = row;
    i64 flag = 0;
    i64 active = 0;
    bool ok =
        db_col_line(stmt, 0, arena, &c->key) && db_col_line(stmt, 1, arena, &c->name) &&
        db_col_line(stmt, 2, arena, &c->orgao) && db_col_line(stmt, 3, arena, &c->edital_numero) &&
        db_col_line(stmt, 4, arena, &c->banca) && db_col_line(stmt, 5, arena, &c->fonte) &&
        db_col_line(stmt, 6, arena, &c->publicado_em) &&
        db_col_line(stmt, 7, arena, &c->prova_em) && db_col_i64(stmt, 8, &flag) &&
        db_col_line(stmt, 9, arena, &c->requisito) && db_col_line(stmt, 10, arena, &c->vagas) &&
        db_col_line(stmt, 11, arena, &c->carga_horaria) &&
        db_col_salary(stmt, 12, &c->salary_cents) && db_col_i32(stmt, 13, &c->min_score_cents) &&
        db_col_u32(stmt, 14, &c->materia_count) && db_col_u32(stmt, 15, &c->leaf_count) &&
        db_col_i64(stmt, 16, &active);
    c->prova_confirmada = flag != 0;
    c->active = active != 0;
    return ok && c->key.len > 0 && c->publicado_em.len == 10 && c->prova_em.len == 10;
}

bool db_list_cargos(Db *db, Arena *arena, Db_CargoSummary **out, u32 *count, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && count != nullptr &&
           error != nullptr);
    *out = nullptr;
    *count = 0;
    Db_Load ld = {};
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler os editais", error) &&
              db_load_rows(&ld, DB_SQL_CARGOS, nullptr, 0, 17, sizeof(Db_CargoSummary),
                           db_cargo_summary_row, "editais", (void **) out, count) &&
              db_load_sheets(db, arena, *out, *count, error);
    return db_load_end(&ld, ok);
}

// ---- Vários editais: o cargo ativo e o cargo em uso --------------------------------------------

// O cargo `cargo` existe? (`*exists`.) Chave longa demais nunca é de cargo: nem chega ao banco.
static bool db_cargo_exists(Db *db, Arena *arena, Str8 cargo, const char *context, bool *exists,
                            Str8 *error)
{
    *exists = false;
    if (cargo.len == 0 || cargo.len >= DB_SCOPE_BYTES) {
        return true;
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena, "SELECT 1 FROM cargo WHERE chave = ?1", context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, cargo);
    int rc = sqlite3_step(stmt);
    *exists = rc == SQLITE_ROW;
    bool ok = rc == SQLITE_ROW || rc == SQLITE_DONE ||
              db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_cargo_unknown(Arena *arena, Str8 cargo, const char *context, Str8 *error)
{
    Str8 shown = db_excerpt(cargo);
    return db_fail(arena, error, "%s: \"%.*s\" não é um cargo de edital importado", context,
                   (int) shown.len, (const char *) shown.data);
}

bool db_set_active_cargo(Db *db, Arena *arena, Str8 cargo, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao trocar o edital em estudo";
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool exists = false;
    bool ok = db_cargo_exists(db, arena, cargo, context, &exists, error);
    if (ok && !exists) {
        ok = db_cargo_unknown(arena, cargo, context, error);
    }
    // Igual ao que já estava: nada muda (nem o diário).
    sqlite3_stmt *stmt = ok ? db_prepare(db->conn, arena,
                                         "INSERT INTO configuracao (chave, valor) "
                                         "VALUES ('cargo_ativo', ?1) ON CONFLICT (chave) "
                                         "DO UPDATE SET valor = excluded.valor "
                                         "WHERE valor IS NOT excluded.valor",
                                         context, error)
                            : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, cargo);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

bool db_use_cargo(Db *db, Arena *arena, Str8 cargo, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao escolher o cargo da conexão";
    if (cargo.len > 0) {
        bool exists = false;
        if (!db_cargo_exists(db, arena, cargo, context, &exists, error)) {
            return false;
        }
        if (!exists) {
            return db_cargo_unknown(arena, cargo, context, error);
        }
    }
    if (!db_scope_views(db, arena, cargo, context, error)) {
        return false;
    }
    if (cargo.len > 0) { // o vazio pode vir sem dados (nullptr)
        memcpy(db->scope, cargo.data, cargo.len);
    }
    db->scope_len = (u32) cargo.len;
    return true;
}
