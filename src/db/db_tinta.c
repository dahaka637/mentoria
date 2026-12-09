// db_tinta.c — as marcações do dono nas questões (db_tinta.h; a migração 62): ler os traços de um
// escopo, gravar um traço, apagar alguns (a borracha) e o escopo inteiro (o "Limpar tudo"). O
// conteúdo dos pontos é do app: aqui só se confere o tamanho.

static bool db_ink_text_ok(Str8 text)
{
    return text.len >= 1 && text.len <= DB_INK_SCOPE_MAX && utf8_is_valid(text);
}

bool db_ink_load(Db *db, Arena *arena, Str8 scope, Db_InkStrokes *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_InkStrokes) {0};
    const char *context = "erro ao ler as marcações";
    if (!db_ink_text_ok(scope)) {
        return db_fail(arena, error, "%s: o escopo não é uma chave válida", context);
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "SELECT id, questao, ferramenta = 'marca', cor, espessura, pontos, criado_em, "
                   "count(*) OVER () FROM tinta_traco WHERE escopo = ?1 ORDER BY id",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, scope);
    bool ok = true;
    for (;;) {
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            break;
        }
        if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
            break;
        }
        if (out->items == nullptr) {
            i64 total = sqlite3_column_int64(stmt, 7);
            out->items = PUSH_ARRAY(arena, Db_InkStroke, (u64) MAX(total, 1));
        }
        Db_InkStroke *s = &out->items[out->count++];
        s->id = sqlite3_column_int64(stmt, 0);
        s->question = str8_copy(arena, db_column_view(stmt, 1));
        s->marker = sqlite3_column_int(stmt, 2) != 0;
        s->color = (u32) sqlite3_column_int64(stmt, 3) & 0x00FFFFFFu;
        s->size = (f32) sqlite3_column_double(stmt, 4);
        const void *bytes = sqlite3_column_blob(stmt, 5);
        s->points = str8_copy(arena, str8((const u8 *) bytes, (u64) sqlite3_column_bytes(stmt, 5)));
        s->created = str8_copy(arena, db_column_view(stmt, 6));
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        *out = (Db_InkStrokes) {0};
    }
    return ok;
}

bool db_ink_add(Db *db, Arena *arena, Str8 scope, const Db_InkStroke *stroke, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && stroke != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a marcação";
    if (!db_ink_text_ok(scope) || !db_ink_text_ok(stroke->question)) {
        return db_fail(arena, error, "%s: o escopo ou a questão não é uma chave válida", context);
    }
    if (stroke->id <= 0 || stroke->points.len == 0 || stroke->points.len > DB_INK_POINTS_MAX ||
        !(stroke->size >= 0.5f && stroke->size <= 200.0f)) {
        return db_fail(arena, error, "%s: traço fora dos limites", context);
    }
    if (!db_check_now(db->conn, arena, stroke->created, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "INSERT OR IGNORE INTO tinta_traco "
                   "(id, escopo, questao, ferramenta, cor, espessura, pontos, criado_em) "
                   "VALUES (?1, ?2, ?3, iif(?4, 'marca', 'lapis'), ?5, ?6, ?7, ?8)",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    sqlite3_bind_int64(stmt, 1, stroke->id);
    db_bind_text(stmt, 2, scope);
    db_bind_text(stmt, 3, stroke->question);
    sqlite3_bind_int(stmt, 4, stroke->marker ? 1 : 0);
    sqlite3_bind_int64(stmt, 5, (i64) (stroke->color & 0x00FFFFFFu));
    sqlite3_bind_double(stmt, 6, (double) stroke->size);
    sqlite3_bind_blob64(stmt, 7, stroke->points.data, stroke->points.len, SQLITE_STATIC);
    db_bind_text(stmt, 8, stroke->created);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

bool db_ink_delete(Db *db, Arena *arena, const i64 *ids, u32 count, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    ASSERT(count == 0 || ids != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao apagar a marcação";
    if (count == 0) {
        return true;
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena, "DELETE FROM tinta_traco WHERE id = ?1", context, error);
    bool ok = stmt != nullptr;
    for (u32 i = 0; ok && i < count; i++) {
        sqlite3_reset(stmt);
        sqlite3_bind_int64(stmt, 1, ids[i]);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

bool db_ink_clear(Db *db, Arena *arena, Str8 scope, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao limpar as marcações";
    if (!db_ink_text_ok(scope)) {
        return db_fail(arena, error, "%s: o escopo não é uma chave válida", context);
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena, "DELETE FROM tinta_traco WHERE escopo = ?1", context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, scope);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}
