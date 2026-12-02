// db_personalizacao.c — a personalização pelo agente (db_personalizacao.h; a migração 49): a
// importação do formato "concurseiro-personalizacao" (db_importar_personalizacao.sql, pelo executor
// das importações dos agentes) e a leitura do que vale no cargo em uso (v_personalizacao).

static const u8 DB_SQL_IMPORTAR_PERSONALIZACAO[] = {
#embed "db_importar_personalizacao.sql"
};

static bool db_personalization_summary(sqlite3 *conn, Arena *arena, Str8 json, void *stats_any,
                                       const char *context, Str8 *error)
{
    Db_PersonalizationImportStats *stats = stats_any;
    sqlite3_stmt *stmt = db_prepare(
        conn, arena,
        "SELECT ?1 ->> '$.lote.chave', ?1 ->> '$.lote.autor', "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'novo'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'alterado'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'igual'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'apagado')",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
    } else {
        stats->batch_key = str8_copy(arena, db_column_view(stmt, 0));
        stats->author = str8_copy(arena, db_column_view(stmt, 1));
        stats->new_count = (u32) sqlite3_column_int(stmt, 2);
        stats->changed_count = (u32) sqlite3_column_int(stmt, 3);
        stats->same_count = (u32) sqlite3_column_int(stmt, 4);
        stats->deleted_count = (u32) sqlite3_column_int(stmt, 5);
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

// O cargo de um arquivo de personalização: o de "cargo", o da primeira matéria citada como alvo ou
// o cargo em uso.
static const char DB_SQL_CARGO_PERSONALIZACAO[] =
    "WITH a (j) AS (SELECT jsonb(?1)) "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT i.cargo FROM a, jsonb_each(a.j, '$.ajustes') AS e "
    "JOIN item AS i ON i.chave = iif(e.type = 'object', e.value ->> '$.alvo', NULL) "
    "AND i.pai IS NULL "
    "UNION ALL SELECT i.cargo FROM a, jsonb_each(a.j, '$.remover') AS e "
    "JOIN item AS i ON i.chave = iif(e.type = 'object', e.value ->> '$.alvo', NULL) "
    "AND i.pai IS NULL) LIMIT 1";

bool db_import_personalizacao(Db *db, Arena *arena, Str8 json, Str8 now,
                              Db_PersonalizationImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    Db_PersonalizationImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_PersonalizationImportStats) {};
    return db_run_import(
        db, arena, str8(DB_SQL_IMPORTAR_PERSONALIZACAO, sizeof(DB_SQL_IMPORTAR_PERSONALIZACAO)),
        DB_SQL_CARGO_PERSONALIZACAO, json, now, db_personalization_summary, stats,
        "erro ao importar a personalização", error);
}

// ---- Leitura ------------------------------------------------------------------------------------

static bool db_personalization_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_PersonalizationValue *v = row;
    return db_col_line(stmt, 0, arena, &v->key) && db_col_line(stmt, 1, arena, &v->target) &&
           db_col_line(stmt, 2, arena, &v->value) && db_col_line(stmt, 3, arena, &v->origin) &&
           v->key.len > 0 && v->value.len > 0 &&
           (str8_equal(v->origin, S8("dono")) || str8_equal(v->origin, S8("agente")) ||
            str8_equal(v->origin, S8("padrao")));
}

bool db_load_personalization(Db *db, Arena *arena, Db_Personalization *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_Personalization) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler a personalização", error);
    void *rows = nullptr;
    ok = ok && db_load_rows(&ld,
                            "SELECT chave, alvo, iif(json_type(valor) = 'text', valor ->> '$', "
                            "valor), origem, count(*) OVER () "
                            "FROM v_personalizacao WHERE valor IS NOT NULL ORDER BY chave, alvo",
                            nullptr, 0, 4, sizeof(Db_PersonalizationValue), db_personalization_row,
                            "personalização", &rows, &out->count);
    out->values = rows;
    if (!ok) {
        *out = (Db_Personalization) {};
    }
    return db_load_end(&ld, ok);
}

static const Db_PersonalizationValue *db_personalization_find(const Db_Personalization *p, Str8 key,
                                                              Str8 target)
{
    for (u32 i = 0; p != nullptr && i < p->count; i++) {
        if (str8_equal(p->values[i].key, key) && str8_equal(p->values[i].target, target)) {
            return &p->values[i];
        }
    }
    return nullptr;
}

i64 db_personalization_int(const Db_Personalization *p, Str8 key, Str8 target, i64 fallback)
{
    const Db_PersonalizationValue *v = db_personalization_find(p, key, target);
    i64 n = 0;
    return v != nullptr && str8_to_i64(v->value, &n) ? n : fallback;
}

Str8 db_personalization_text(const Db_Personalization *p, Str8 key, Str8 target)
{
    const Db_PersonalizationValue *v = db_personalization_find(p, key, target);
    return v != nullptr ? v->value : (Str8) {};
}
