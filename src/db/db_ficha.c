// db_ficha.c — a ficha do edital (brain/API/conteudo/ficha.md; a tabela em db_esquema_34.sql;
// a seção "Ficha do edital" de db.h): a importação do formato "concurseiro-ficha"
// (db_importar_ficha.sql, pelo executor das importações dos agentes) e a leitura das colunas, das
// linhas e dos blocos de cada cargo, que db_list_cargos entrega junto do resumo do cargo.

static const u8 DB_SQL_IMPORTAR_FICHA[] = {
#embed "db_importar_ficha.sql"
};

static bool db_sheet_import_summary(sqlite3 *conn, Arena *arena, Str8 json, void *stats_any,
                                    const char *context, Str8 *error)
{
    (void) json;
    Db_SheetImportStats *stats = stats_any;
    sqlite3_stmt *stmt = db_prepare(conn, arena,
                                    "SELECT (SELECT cargo FROM v_escopo), "
                                    "(SELECT estado FROM temp.importacao_resumo LIMIT 1)",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
    } else {
        stats->cargo = str8_copy(arena, db_column_view(stmt, 0));
        stats->outcome = str8_copy(arena, db_column_view(stmt, 1));
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

// O cargo de uma ficha: o de "cargo", ou o cargo em uso.
static const char DB_SQL_CARGO_FICHA[] =
    "WITH a (j) AS (SELECT jsonb(?1)) SELECT cargo FROM (" DB_SQL_CARGO_RAIZ ")";

bool db_import_ficha(Db *db, Arena *arena, Str8 json, Str8 now, Db_SheetImportStats *stats,
                     Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    Db_SheetImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_SheetImportStats) {};
    return db_run_import(db, arena, str8(DB_SQL_IMPORTAR_FICHA, sizeof(DB_SQL_IMPORTAR_FICHA)),
                         DB_SQL_CARGO_FICHA, json, now, db_sheet_import_summary, stats,
                         "erro ao importar a ficha do edital", error);
}

// ---- Leitura ------------------------------------------------------------------------------------

// O resumo do cargo `key` entre os `count` de `cargos`; nullptr se não está.
static Db_CargoSummary *db_sheet_owner(Db_CargoSummary *cargos, u32 count, Str8 key)
{
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(cargos[i].key, key)) {
            return &cargos[i];
        }
    }
    return nullptr;
}

// As fichas dos `count` cargos de `cargos` (a de cada um em Db_CargoSummary.sheet; sem ficha,
// present fica falso), em três leituras: as colunas, as linhas e os blocos. O que passa dos limites
// (a importação já recusa) fica de fora.
static bool db_load_sheets(Db *db, Arena *arena, Db_CargoSummary *cargos, u32 count, Str8 *error)
{
    static const char *const queries[3] = {
        "SELECT f.cargo, c.key, 0, c.value ->> '$.titulo', coalesce(c.value ->> '$.icone', ''), "
        "coalesce(c.value ->> '$.cor', ''), '', 0 "
        "FROM cargo_ficha AS f, json_each(f.ficha, '$.colunas') AS c ORDER BY f.cargo, c.key",
        "SELECT f.cargo, c.key, l.key, l.value ->> '$.rotulo', coalesce(l.value ->> '$.valor', "
        "''), "
        "coalesce(l.value ->> '$.contagem', ''), '', coalesce(l.value ->> '$.destaque', 0) "
        "FROM cargo_ficha AS f, json_each(f.ficha, '$.colunas') AS c, "
        "json_each(c.value, '$.linhas') AS l ORDER BY f.cargo, c.key, l.key",
        "SELECT f.cargo, b.key, 0, b.value ->> '$.titulo', coalesce(b.value ->> '$.icone', ''), "
        "coalesce(b.value ->> '$.cor', ''), coalesce(b.value ->> '$.texto', ''), 0 "
        "FROM cargo_ficha AS f, json_each(f.ficha, '$.blocos') AS b ORDER BY f.cargo, b.key",
    };
    const char *context = "erro ao ler a ficha do edital";
    for (u32 q = 0; q < 3; q++) {
        sqlite3_stmt *stmt = db_prepare(db->conn, arena, queries[q], context, error);
        if (stmt == nullptr) {
            return false;
        }
        int rc = SQLITE_ROW;
        bool ok = true;
        while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            Db_CargoSummary *s = db_sheet_owner(cargos, count, db_column_view(stmt, 0));
            i64 a = sqlite3_column_int64(stmt, 1);
            i64 b = sqlite3_column_int64(stmt, 2);
            if (s == nullptr || a < 0 || b < 0) {
                continue;
            }
            Db_Sheet *sheet = &s->sheet;
            sheet->present = true;
            Str8 t1 = {};
            Str8 t2 = {};
            Str8 t3 = {};
            Str8 t4 = {};
            ok = db_col_line(stmt, 3, arena, &t1) && db_col_line(stmt, 4, arena, &t2) &&
                 db_col_line(stmt, 5, arena, &t3) && db_col_line(stmt, 6, arena, &t4);
            if (!ok) {
                break;
            }
            if (q == 0 && a < DB_SHEET_COLUMNS) {
                Db_SheetColumn *c = &sheet->columns[a];
                c->title = t1;
                c->icon = t2;
                c->color = t3;
                sheet->column_count = MAX(sheet->column_count, (u32) a + 1u);
            } else if (q == 1 && a < DB_SHEET_COLUMNS && b < DB_SHEET_ROWS) {
                Db_SheetColumn *c = &sheet->columns[a];
                c->rows[b] = (Db_SheetRow) {.label = t1,
                                            .value = t2,
                                            .countdown = t3,
                                            .highlight = sqlite3_column_int(stmt, 7) != 0};
                c->row_count = MAX(c->row_count, (u32) b + 1u);
            } else if (q == 2 && a < DB_SHEET_BLOCKS) {
                sheet->blocks[a] =
                    (Db_SheetBlock) {.title = t1, .icon = t2, .color = t3, .text = t4};
                sheet->block_count = MAX(sheet->block_count, (u32) a + 1u);
            }
        }
        if (ok && rc != SQLITE_DONE) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (!ok) {
            db_set_failure(db->conn, DB_FAILURE_DATABASE);
            ok =
                db_fail(arena, error, "%s: um texto da ficha está inconsistente no banco", context);
        }
        sqlite3_finalize(stmt);
        if (!ok) {
            return false;
        }
    }
    return true;
}
