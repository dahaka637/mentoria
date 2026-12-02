// db_discursiva.c — as questões discursivas (ver db.h, "Questões discursivas"; migração 36): as
// importações das questões ("concurseiro-discursivas") e das correções do agente
// ("concurseiro-correcoes"), as leituras da aba Questões e a resposta do dono, com a conferência
// da curta.

static const u8 DB_SQL_IMPORTAR_DISCURSIVAS[] = {
#embed "db_importar_discursivas.sql"
};

static const u8 DB_SQL_IMPORTAR_CORRECOES[] = {
#embed "db_importar_correcoes.sql"
};

// O cargo de um arquivo de discursivas: o de "cargo", o dos itens citados ou o das discursivas que
// ele muda ou apaga (o item principal).
static const char DB_SQL_CARGO_DISCURSIVAS[] =
    "WITH a (j) AS (SELECT jsonb(?1)) "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT i.cargo FROM a, jsonb_each(a.j, '$.discursivas') AS d, "
    "jsonb_each(iif(d.type = 'object', d.value, NULL), '$.itens') AS e "
    "JOIN item AS i ON i.chave = e.value WHERE e.type = 'text' "
    "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, '$.apagar') AS e "
    "JOIN discursiva_item AS p ON p.discursiva = e.value AND p.principal " DB_SQL_CARGO_DA(
        "p.item") ") LIMIT 1";

// O cargo de um arquivo de correções: o de "cargo" ou o da discursiva da primeira resposta.
static const char DB_SQL_CARGO_CORRECOES[] =
    "WITH a (j) AS (SELECT jsonb(?1)) "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, '$.correcoes') AS e "
    "JOIN discursiva_resposta AS r ON r.id = iif(e.type = 'object', e.value ->> '$.resposta', "
    "NULL) "
    "JOIN discursiva_item AS p ON p.discursiva = r.discursiva AND p.principal " DB_SQL_CARGO_DA(
        "p.item") ") LIMIT 1";

// ---- Os nomes ---------------------------------------------------------------------------------

static const char *const DB_DISC_KIND_KEYS[DB_DISC_KIND_COUNT] = {"curta", "discursiva", "redacao",
                                                                  "peca"};
static const char *const DB_DISC_KIND_LABELS[DB_DISC_KIND_COUNT] = {"Resposta curta", "Discursiva",
                                                                    "Redação", "Peça"};

Str8 db_discursive_kind_label(Db_DiscursiveKind kind)
{
    return kind < DB_DISC_KIND_COUNT ? str8_cstr(DB_DISC_KIND_LABELS[kind]) : (Str8) {0};
}

static bool db_disc_kind_parse(Str8 text, Db_DiscursiveKind *kind)
{
    for (u32 i = 0; i < DB_DISC_KIND_COUNT; i++) {
        if (str8_equal(text, str8_cstr(DB_DISC_KIND_KEYS[i]))) {
            *kind = (Db_DiscursiveKind) i;
            return true;
        }
    }
    return false;
}

static bool db_verdict_parse(Str8 text, Db_Verdict *verdict)
{
    *verdict = text.len == 0                     ? DB_VERDICT_NONE
               : str8_equal(text, S8("certa"))   ? DB_VERDICT_RIGHT
               : str8_equal(text, S8("parcial")) ? DB_VERDICT_PARTIAL
               : str8_equal(text, S8("errada"))  ? DB_VERDICT_WRONG
                                                 : DB_VERDICT_NONE;
    return text.len == 0 || *verdict != DB_VERDICT_NONE;
}

static bool db_disc_state_parse(Str8 text, Db_DiscursiveState *state)
{
    *state = text.len == 0                       ? DB_DISC_NONE
             : str8_equal(text, S8("pendente"))  ? DB_DISC_PENDING
             : str8_equal(text, S8("conferida")) ? DB_DISC_CHECKED
             : str8_equal(text, S8("corrigida")) ? DB_DISC_CORRECTED
                                                 : DB_DISC_NONE;
    return text.len == 0 || *state != DB_DISC_NONE;
}

static bool db_mark_kind_parse(Str8 text, Db_MarkKind *kind)
{
    static const char *const names[] = {"erro", "atencao", "acerto", "sugestao"};
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        if (str8_equal(text, str8_cstr(names[i]))) {
            *kind = (Db_MarkKind) i;
            return true;
        }
    }
    return false;
}

// ---- A conferência da curta ---------------------------------------------------------------------

// A letra sem acento e minúscula (Latim-1 e o básico); outro ponto de código fica como está.
static u32 db_disc_fold(u32 c)
{
    if (c >= 'A' && c <= 'Z') {
        return c + 32u;
    }
    static const char LATIN[] = "aaaaaaaceeeeiiiidnooooo/ouuuuyty"; // U+00E0 a U+00FF
    if (c >= 0xC0u && c <= 0xDEu && c != 0xD7u) {
        c += 0x20u; // a maiúscula com acento vira a minúscula
    }
    if (c >= 0xE0u && c <= 0xFFu && c != 0xF7u) {
        return (u32) (u8) LATIN[c - 0xE0u];
    }
    return c;
}

// O texto como a conferência o vê: sem acento, minúsculo, os espaços juntos num só, sem espaço nas
// pontas nem pontuação no fim (. , ; : ! ?) nem aspas em volta.
static Str8 db_disc_normalize(Arena *arena, Str8 text)
{
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, text.len + 1u);
    u64 n = 0;
    bool space = false;
    for (u64 i = 0; i < text.len;) {
        UTF8Decode d = utf8_decode(text.data + i, text.len - i);
        i += d.size;
        u32 c = db_disc_fold(d.codepoint);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xA0u) {
            space = n > 0;
            continue;
        }
        if (c == '"' || c == 0x201Cu || c == 0x201Du || c == 0x2018u || c == 0x2019u) {
            continue; // as aspas não contam
        }
        if (space) {
            out[n++] = ' ';
            space = false;
        }
        u8 bytes[4];
        u32 size = utf8_encode(c, bytes);
        memcpy(out + n, bytes, size);
        n += size;
    }
    while (n > 0 &&
           (out[n - 1] == '.' || out[n - 1] == ',' || out[n - 1] == ';' || out[n - 1] == ':' ||
            out[n - 1] == '!' || out[n - 1] == '?' || out[n - 1] == ' ')) {
        n--;
    }
    return str8(out, n);
}

bool db_discursive_matches(Str8 answer, const Str8 *accepted, u32 count)
{
    TempArena scratch = scratch_begin(nullptr, 0);
    Str8 mine = db_disc_normalize(scratch.arena, answer);
    bool match = false;
    for (u32 i = 0; i < count && !match && mine.len > 0; i++) {
        match = str8_equal(mine, db_disc_normalize(scratch.arena, accepted[i]));
    }
    scratch_end(scratch);
    return match;
}

// ---- Importação --------------------------------------------------------------------------------

static bool db_discursive_import_summary(sqlite3 *conn, Arena *arena, Str8 json, void *stats_any,
                                         const char *context, Str8 *error)
{
    Db_DiscursiveImportStats *stats = stats_any;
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

bool db_import_discursivas(Db *db, Arena *arena, Str8 json, Str8 now,
                           Db_DiscursiveImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    Db_DiscursiveImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_DiscursiveImportStats) {};
    return db_run_import(db, arena,
                         str8(DB_SQL_IMPORTAR_DISCURSIVAS, sizeof(DB_SQL_IMPORTAR_DISCURSIVAS)),
                         DB_SQL_CARGO_DISCURSIVAS, json, now, db_discursive_import_summary, stats,
                         "erro ao importar as discursivas", error);
}

static bool db_correction_import_summary(sqlite3 *conn, Arena *arena, Str8 json, void *stats_any,
                                         const char *context, Str8 *error)
{
    Db_CorrectionImportStats *stats = stats_any;
    sqlite3_stmt *stmt = db_prepare(
        conn, arena,
        "SELECT ?1 ->> '$.autor', "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'novo'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'alterado')",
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
        stats->author = str8_copy(arena, db_column_view(stmt, 0));
        stats->new_count = (u32) sqlite3_column_int(stmt, 1);
        stats->changed_count = (u32) sqlite3_column_int(stmt, 2);
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

bool db_import_correcoes(Db *db, Arena *arena, Str8 json, Str8 now, Db_CorrectionImportStats *stats,
                         Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    Db_CorrectionImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_CorrectionImportStats) {};
    return db_run_import(db, arena,
                         str8(DB_SQL_IMPORTAR_CORRECOES, sizeof(DB_SQL_IMPORTAR_CORRECOES)),
                         DB_SQL_CARGO_CORRECOES, json, now, db_correction_import_summary, stats,
                         "erro ao importar as correções", error);
}

// ---- Leitura: a lista ---------------------------------------------------------------------------

static bool db_disc_summary_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscursiveSummary *d = row;
    Str8 kind = {};
    Str8 state = {};
    Str8 verdict = {};
    return db_col_line(stmt, 0, arena, &d->key) && db_col_line(stmt, 1, arena, &kind) &&
           db_disc_kind_parse(kind, &d->kind) && db_col_line(stmt, 2, arena, &d->title) &&
           db_col_line(stmt, 3, arena, &d->materia_name) &&
           db_col_line(stmt, 4, arena, &d->rotulo) && db_col_i32(stmt, 5, &d->lines_min) &&
           db_col_i32(stmt, 6, &d->lines_max) && db_col_i32(stmt, 7, &d->minutes) &&
           db_col_u32(stmt, 8, &d->answers) && db_col_line(stmt, 9, arena, &state) &&
           db_disc_state_parse(state, &d->state) && db_col_line(stmt, 10, arena, &verdict) &&
           db_verdict_parse(verdict, &d->verdict) && db_col_i32(stmt, 11, &d->grade) &&
           db_col_i32(stmt, 12, &d->grade_max) && db_col_line(stmt, 13, arena, &d->origin_name) &&
           db_col_line(stmt, 14, arena, &d->origin) && db_col_line(stmt, 15, arena, &d->item) &&
           db_col_i32(stmt, 16, &d->value) && db_col_line(stmt, 17, arena, &d->materia) &&
           db_col_line(stmt, 18, arena, &d->marked_at) && db_col_i32(stmt, 19, &d->seconds);
}

// As colunas de uma linha da lista (db_disc_summary_row), de v_discursiva d com a última resposta
// u e a origem o; o valor vem de fora (?3 na consulta).
#define DB_SQL_DISC_RESUMO                                                                       \
    "d.chave, d.tipo, d.titulo, d.materia_nome, d.rotulo, coalesce(d.linhas_min, 0), "           \
    "coalesce(d.linhas_max, 0), coalesce(d.tempo_min, 0), d.respostas, coalesce(u.estado, ''), " \
    "coalesce(u.veredito, ''), coalesce(u.nota, 0), coalesce(u.nota_max, 0), o.nome, d.origem, " \
    "d.principal"
#define DB_SQL_DISC_JUNCOES                                                          \
    "LEFT JOIN v_discursiva_resposta AS u ON u.discursiva = d.chave AND u.numero = " \
    "(SELECT max(numero) FROM discursiva_resposta WHERE discursiva = d.chave) "      \
    "JOIN questao_origem AS o ON o.chave = d.origem "

bool db_load_discursives(Db *db, Arena *arena, Str8 item, bool general, Db_DiscursiveList *out,
                         Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_DiscursiveList) {};
    Db_Load ld;
    if (!db_load_begin(&ld, db, arena, "erro ao ler as discursivas", error)) {
        return db_load_end(&ld, false);
    }
    // ?1 vazio: todas; o Geral: as presas à matéria (a ligação principal); um assunto: as ligadas a
    // ele ou abaixo dele por qualquer ligação (a mesma definição do acervo das objetivas).
    Str8 args[2] = {item, general ? S8("1") : S8("0")};
    void *rows = nullptr;
    bool ok = db_load_rows(
        &ld,
        "SELECT " DB_SQL_DISC_RESUMO ", 0, d.materia, coalesce(d.marcada_em, ''), "
        "coalesce(u.segundos, 0), count(*) OVER () FROM v_discursiva AS d " DB_SQL_DISC_JUNCOES
        "JOIN item_arvore AS loc ON loc.item = d.principal AND loc.cargo = (SELECT cargo FROM "
        "v_escopo) "
        "WHERE d.estado = 'validada' AND (?1 = '' OR (?2 = '1' AND d.principal = ?1) "
        "OR (?2 = '0' AND EXISTS (SELECT 1 FROM discursiva_item AS di "
        "JOIN item_ancestral AS a ON a.item = di.item "
        "WHERE di.discursiva = d.chave AND a.ancestral = ?1))) "
        "ORDER BY d.tipo <> 'curta', loc.pos, d.titulo, d.chave",
        args, 2, 20, sizeof(Db_DiscursiveSummary), db_disc_summary_row, "discursivas", &rows,
        &out->count);
    out->items = rows;
    return db_load_end(&ld, ok);
}

bool db_load_battery_discursives(Db *db, Arena *arena, Str8 battery, Db_DiscursiveList *out,
                                 Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_DiscursiveList) {};
    Db_Load ld;
    if (!db_load_begin(&ld, db, arena, "erro ao ler as discursivas da bateria", error)) {
        return db_load_end(&ld, false);
    }
    void *rows = nullptr;
    bool ok = db_load_rows(&ld,
                           "SELECT " DB_SQL_DISC_RESUMO ", bd.valor_centesimos, d.materia, "
                           "coalesce(d.marcada_em, ''), coalesce(u.segundos, 0), count(*) OVER () "
                           "FROM bateria_discursiva AS bd "
                           "JOIN v_discursiva AS d ON d.chave = bd.discursiva " DB_SQL_DISC_JUNCOES
                           "WHERE bd.bateria = ?1 ORDER BY bd.ordem",
                           &battery, 1, 20, sizeof(Db_DiscursiveSummary), db_disc_summary_row,
                           "discursivas da bateria", &rows, &out->count);
    out->items = rows;
    return db_load_end(&ld, ok);
}

// ---- Leitura: uma questão -----------------------------------------------------------------------

static bool db_disc_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_Discursive *d = row;
    Str8 kind = {};
    return db_col_line(stmt, 0, arena, &d->key) && db_col_line(stmt, 1, arena, &kind) &&
           db_disc_kind_parse(kind, &d->kind) && db_col_u32(stmt, 2, &d->version) &&
           db_col_line(stmt, 3, arena, &d->title) && db_col_line(stmt, 4, arena, &d->theme) &&
           db_column_utf8(stmt, 5, arena, &d->statement) &&
           db_col_line(stmt, 6, arena, &d->base_title) &&
           db_column_utf8(stmt, 7, arena, &d->base_markdown) &&
           db_column_utf8(stmt, 8, arena, &d->standard) && db_col_i32(stmt, 9, &d->lines_min) &&
           db_col_i32(stmt, 10, &d->lines_max) && db_col_i32(stmt, 11, &d->minutes) &&
           db_col_line(stmt, 12, arena, &d->difficulty) &&
           db_col_line(stmt, 13, arena, &d->origin) && db_col_line(stmt, 14, arena, &d->banca) &&
           db_col_i32(stmt, 15, &d->year) && db_col_line(stmt, 16, arena, &d->orgao) &&
           db_col_line(stmt, 17, arena, &d->prova) &&
           db_col_line(stmt, 18, arena, &d->materia_name) &&
           db_col_line(stmt, 19, arena, &d->rotulo) &&
           db_col_line(stmt, 20, arena, &d->marked_at) && db_col_line(stmt, 21, arena, &d->materia);
}

static bool db_disc_text_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    return db_col_line(stmt, 0, arena, (Str8 *) row);
}

static bool db_disc_criterion_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscursiveCriterion *c = row;
    return db_col_line(stmt, 0, arena, &c->name) && db_col_i32(stmt, 1, &c->points) &&
           db_col_line(stmt, 2, arena, &c->description);
}

static bool db_disc_attempt_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscursiveAttempt *a = row;
    Str8 state = {};
    Str8 verdict = {};
    return db_col_i64(stmt, 0, &a->id) && db_col_u32(stmt, 1, &a->number) &&
           db_col_line(stmt, 2, arena, &a->sent_at) && db_col_i32(stmt, 3, &a->seconds) &&
           db_col_u32(stmt, 4, &a->chars) && db_col_u32(stmt, 5, &a->lines) &&
           db_col_line(stmt, 6, arena, &state) && db_disc_state_parse(state, &a->state) &&
           db_col_line(stmt, 7, arena, &verdict) && db_verdict_parse(verdict, &a->verdict) &&
           db_col_i32(stmt, 8, &a->grade) && db_col_i32(stmt, 9, &a->grade_max);
}

bool db_load_discursive(Db *db, Arena *arena, Str8 key, Db_Discursive *out, bool *found,
                        Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && found != nullptr &&
           error != nullptr);
    *out = (Db_Discursive) {};
    *found = false;
    Db_Load ld;
    if (!db_load_begin(&ld, db, arena, "erro ao ler a discursiva", error)) {
        return db_load_end(&ld, false);
    }
    bool ok = db_load_one(
        &ld,
        "SELECT x.chave, x.tipo, x.versao, x.titulo, coalesce(x.tema, ''), x.enunciado, "
        "coalesce(tb.titulo, ''), coalesce(tb.markdown, ''), coalesce(x.padrao, ''), "
        "coalesce(x.linhas_min, 0), coalesce(x.linhas_max, 0), coalesce(x.tempo_min, 0), dif.nome, "
        "ori.nome, coalesce(x.banca, ''), coalesce(x.ano, 0), coalesce(x.orgao, ''), "
        "coalesce(x.prova, ''), d.materia_nome, d.rotulo, coalesce(d.marcada_em, ''), "
        "d.materia "
        "FROM v_discursiva AS d JOIN discursiva AS x ON x.chave = d.chave "
        "JOIN questao_dificuldade AS dif ON dif.chave = x.dificuldade "
        "JOIN questao_origem AS ori ON ori.chave = x.origem "
        "LEFT JOIN texto_base AS tb ON tb.chave = x.texto_base "
        "WHERE d.chave = ?1",
        &key, 1, db_disc_row, "discursiva", out, found);
    void *rows = nullptr;
    if (ok && *found) {
        ok = db_load_rows(&ld,
                          "SELECT e.value, count(*) OVER () FROM discursiva AS x, "
                          "json_each(x.respostas) AS e WHERE x.chave = ?1 ORDER BY e.key",
                          &key, 1, 1, sizeof(Str8), db_disc_text_row, "respostas aceitas", &rows,
                          &out->accepted_count);
        out->accepted = rows;
    }
    if (ok && *found) {
        ok = db_load_rows(&ld,
                          "SELECT nome, pontos, coalesce(descricao, ''), count(*) OVER () "
                          "FROM discursiva_criterio WHERE discursiva = ?1 ORDER BY ordem",
                          &key, 1, 3, sizeof(Db_DiscursiveCriterion), db_disc_criterion_row,
                          "critérios", &rows, &out->criterion_count);
        out->criteria = rows;
    }
    if (ok && *found) {
        ok = db_load_rows(&ld,
                          "SELECT id, numero, enviada_em, segundos, caracteres, linhas, estado, "
                          "coalesce(veredito, ''), coalesce(nota, 0), coalesce(nota_max, 0), "
                          "count(*) OVER () FROM v_discursiva_resposta WHERE discursiva = ?1 "
                          "ORDER BY numero",
                          &key, 1, 10, sizeof(Db_DiscursiveAttempt), db_disc_attempt_row,
                          "respostas", &rows, &out->attempt_count);
        out->attempts = rows;
    }
    return db_load_end(&ld, ok);
}

// ---- Leitura: uma resposta ----------------------------------------------------------------------

static bool db_disc_answer_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscursiveAnswer *a = row;
    Str8 state = {};
    Str8 verdict = {};
    a->adjusted = sqlite3_column_int(stmt, 15) != 0;
    return db_col_i64(stmt, 0, &a->id) && db_col_line(stmt, 1, arena, &a->key) &&
           db_col_u32(stmt, 2, &a->number) && db_col_u32(stmt, 3, &a->version) &&
           db_column_utf8(stmt, 4, arena, &a->text) && db_col_i32(stmt, 5, &a->seconds) &&
           db_col_line(stmt, 6, arena, &a->sent_at) && db_col_line(stmt, 7, arena, &state) &&
           db_disc_state_parse(state, &a->state) && db_col_line(stmt, 8, arena, &verdict) &&
           db_verdict_parse(verdict, &a->verdict) && db_col_i32(stmt, 9, &a->grade) &&
           db_col_i32(stmt, 10, &a->grade_max) && db_col_line(stmt, 11, arena, &a->summary) &&
           db_column_utf8(stmt, 12, arena, &a->document) &&
           db_col_line(stmt, 13, arena, &a->author) &&
           db_col_line(stmt, 14, arena, &a->corrected_at) &&
           db_col_line(stmt, 16, arena, &a->perceived);
}

static bool db_disc_line_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    (void) arena;
    return db_col_u32(stmt, 0, (u32 *) row);
}

static bool db_disc_score_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscursiveScore *s = row;
    return db_col_line(stmt, 0, arena, &s->name) && db_col_i32(stmt, 1, &s->grade) &&
           db_col_i32(stmt, 2, &s->max) && db_col_line(stmt, 3, arena, &s->comment);
}

static bool db_disc_mark_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscursiveMark *m = row;
    Str8 kind = {};
    return db_col_u32(stmt, 0, &m->number) && db_col_line(stmt, 1, arena, &kind) &&
           db_mark_kind_parse(kind, &m->kind) && db_col_u32(stmt, 2, &m->begin) &&
           db_col_u32(stmt, 3, &m->end) && m->end > m->begin &&
           db_col_line(stmt, 4, arena, &m->category) && db_col_line(stmt, 5, arena, &m->title) &&
           db_column_utf8(stmt, 6, arena, &m->comment) &&
           db_col_line(stmt, 7, arena, &m->suggestion);
}

// Os nomes das marcas no JSON da formatação, na ordem dos bits (DB_DISC_BOLD, _ITALIC, _UNDERLINE).
static const char *const DB_DISC_MARK_NAMES[] = {"negrito", "italico", "sublinhado"};

typedef struct Db_DiscFormatRow {
    i64 begin, end;
    Str8 text; // as marcas ("negrito,sublinhado") ou o alinhamento
    i64 indent;
} Db_DiscFormatRow;

static bool db_disc_format_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscFormatRow *r = row;
    return db_col_i64(stmt, 0, &r->begin) && db_col_i64(stmt, 1, &r->end) &&
           db_col_line(stmt, 2, arena, &r->text) && db_col_i64(stmt, 3, &r->indent);
}

// A formatação `json` (a forma de discursiva_resposta.formatacao) sobre `text`: um byte por byte
// do texto em `*style` (na arena da leitura) e o estilo do primeiro parágrafo em `*first`; sem
// marcas nem parágrafos, `*style` fica nulo (o texto simples).
static bool db_disc_parse_format(Db_Load *ld, Str8 json, Str8 text, u8 **style, u8 *first)
{
    void *rows = nullptr;
    u32 mark_count = 0;
    u32 paragraph_count = 0;
    bool ok = db_load_rows(
        ld,
        "SELECT CAST(m.value ->> '$.inicio' AS INTEGER), CAST(m.value ->> '$.fim' AS INTEGER), "
        "coalesce((SELECT group_concat(e.value, ',') FROM json_each(m.value, '$.estilos') AS e), "
        "''), 0, count(*) OVER () FROM json_each(?1, '$.marcas') AS m ORDER BY m.key",
        &json, 1, 4, sizeof(Db_DiscFormatRow), db_disc_format_row, "formatação", &rows,
        &mark_count);
    Db_DiscFormatRow *marks = rows;
    rows = nullptr;
    ok = ok && db_load_rows(ld,
                            "SELECT CAST(p.value ->> '$.inicio' AS INTEGER), 0, "
                            "coalesce(p.value ->> '$.alinhamento', ''), "
                            "coalesce(p.value ->> '$.recuo', 0), count(*) OVER () "
                            "FROM json_each(?1, '$.paragrafos') AS p ORDER BY p.key",
                            &json, 1, 4, sizeof(Db_DiscFormatRow), db_disc_format_row, "formatação",
                            &rows, &paragraph_count);
    Db_DiscFormatRow *paragraphs = rows;
    if (!ok || (mark_count == 0 && paragraph_count == 0)) {
        return ok;
    }
    u64 len = text.len;
    *style = PUSH_ARRAY(ld->arena, u8, MAX(len, 1u));
    for (u32 i = 0; i < mark_count && ok; i++) {
        const Db_DiscFormatRow *m = &marks[i];
        if (m->begin < 0 || m->end <= m->begin || (u64) m->end > len) {
            ok = db_load_inconsistent(ld, "formatação");
            break;
        }
        u8 bits = 0;
        for (u32 bit = 0; bit < ARRAY_COUNT(DB_DISC_MARK_NAMES); bit++) {
            Str8 name = str8_cstr(DB_DISC_MARK_NAMES[bit]);
            bits = (u8) (bits | (str8_find(m->text, name, 0) < m->text.len ? 1u << bit : 0u));
        }
        for (i64 b = m->begin; b < m->end; b++) {
            if (text.data[b] != '\n') {
                (*style)[b] |= bits;
            }
        }
    }
    for (u32 i = 0; i < paragraph_count && ok; i++) {
        const Db_DiscFormatRow *p = &paragraphs[i];
        bool start = p->begin == 0 ||
                     (p->begin > 0 && (u64) p->begin <= len && text.data[p->begin - 1] == '\n');
        if (!start) {
            ok = db_load_inconsistent(ld, "formatação");
            break;
        }
        u8 bits = p->indent != 0 ? DB_DISC_INDENT : 0;
        u8 align = str8_equal(p->text, S8("centro"))        ? DB_DISC_ALIGN_CENTER
                   : str8_equal(p->text, S8("direita"))     ? DB_DISC_ALIGN_END
                   : str8_equal(p->text, S8("justificado")) ? DB_DISC_ALIGN_JUSTIFY
                                                            : 0;
        bits |= align;
        if (p->begin == 0) {
            *first = bits;
        } else {
            (*style)[p->begin - 1] = bits;
        }
    }
    return ok;
}

// A formatação da resposta ?1 (o id em texto), sobre o texto dela.
static bool db_disc_load_format(Db_Load *ld, const Str8 *arg, Db_DiscursiveAnswer *out)
{
    Str8 json = {0};
    bool found = false;
    bool ok = db_load_one(ld,
                          "SELECT coalesce(formatacao, '') FROM discursiva_resposta "
                          "WHERE id = CAST(?1 AS INTEGER)",
                          arg, 1, db_disc_text_row, "formatação", &json, &found);
    return ok && (json.len == 0 ||
                  db_disc_parse_format(ld, json, out->text, &out->style, &out->first_paragraph));
}

bool db_load_discursive_answer(Db *db, Arena *arena, i64 id, Db_DiscursiveAnswer *out, bool *found,
                               Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && found != nullptr &&
           error != nullptr);
    *out = (Db_DiscursiveAnswer) {};
    *found = false;
    Db_Load ld;
    if (!db_load_begin(&ld, db, arena, "erro ao ler a resposta discursiva", error)) {
        return db_load_end(&ld, false);
    }
    Str8 arg = str8_fmt(ld.temp, "%lld", (long long) id);
    bool ok = db_load_one(
        &ld,
        "SELECT r.id, r.discursiva, r.numero, r.versao, x.texto, r.segundos, r.enviada_em, "
        "r.estado, coalesce(r.veredito, ''), coalesce(r.nota, 0), coalesce(r.nota_max, 0), "
        "coalesce(r.resumo, ''), coalesce(c.documento, ''), coalesce(c.autor, ''), "
        "coalesce(c.corrigida_em, ''), r.ajustada_em IS NOT NULL, coalesce(r.percebida, '') "
        "FROM v_discursiva_resposta AS r JOIN discursiva_resposta AS x ON x.id = r.id "
        "LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id WHERE r.id = CAST(?1 AS INTEGER)",
        &arg, 1, db_disc_answer_row, "resposta", out, found);
    void *rows = nullptr;
    if (ok && *found) {
        ok = db_load_rows(&ld,
                          "SELECT e.value, count(*) OVER () FROM discursiva_resposta AS r, "
                          "json_each(r.linhas) AS e WHERE r.id = CAST(?1 AS INTEGER) "
                          "ORDER BY e.key",
                          &arg, 1, 1, sizeof(u32), db_disc_line_row, "linhas", &rows,
                          &out->line_count);
        out->lines = rows;
        // As linhas valem dentro do texto, crescentes, a primeira no 0.
        for (u32 i = 0; ok && i < out->line_count; i++) {
            if (out->lines[i] > out->text.len || (i == 0 && out->lines[0] != 0) ||
                (i > 0 && out->lines[i] <= out->lines[i - 1])) {
                ok = db_load_inconsistent(&ld, "linhas");
            }
        }
    }
    if (ok && *found) {
        ok = db_disc_load_format(&ld, &arg, out);
    }
    if (ok && *found && out->state == DB_DISC_CORRECTED) {
        ok = db_load_rows(&ld,
                          "SELECT nome, nota, nota_max, coalesce(comentario, ''), count(*) OVER () "
                          "FROM discursiva_correcao_criterio WHERE resposta = CAST(?1 AS INTEGER) "
                          "ORDER BY ordem",
                          &arg, 1, 4, sizeof(Db_DiscursiveScore), db_disc_score_row, "critérios",
                          &rows, &out->score_count);
        out->scores = rows;
    }
    if (ok && *found && out->state == DB_DISC_CORRECTED) {
        ok = db_load_rows(
            &ld,
            "SELECT numero, tipo, inicio, fim, coalesce(categoria, ''), titulo, "
            "coalesce(comentario, ''), coalesce(sugestao, ''), count(*) OVER () "
            "FROM discursiva_apontamento WHERE resposta = CAST(?1 AS INTEGER) ORDER BY numero",
            &arg, 1, 8, sizeof(Db_DiscursiveMark), db_disc_mark_row, "apontamentos", &rows,
            &out->mark_count);
        out->marks = rows;
        for (u32 i = 0; ok && i < out->mark_count; i++) {
            if (out->marks[i].end > out->text.len) {
                ok = db_load_inconsistent(&ld, "apontamentos");
            }
        }
    }
    return db_load_end(&ld, ok);
}

// ---- A resposta do dono ------------------------------------------------------------------------

// ---- A formatação da resposta ---------------------------------------------------------------
// brain/API/conteudo/discursivas.md, "A formatação da resposta":
// {"marcas":[{"inicio","fim","estilos":[...]}], "paragrafos":[{"inicio","alinhamento","recuo"}]},
// em bytes do texto. Só o que não é simples.

// A formatação de `text` em JSON; vazio quando tudo é simples (a coluna fica NULL).
// O teto da formatação (o CHECK de discursiva_resposta e dos rascunhos, em caracteres; o JSON é
// ASCII) menos a folga do envelope. Um texto de 40 mil caracteres com o estilo trocando a cada um
// passaria de 2 MB: a formatação é cosmética e nunca impede o texto de ser gravado ou entregue,
// então os trechos que passariam do teto ficam de fora (os do fim do texto).
#define DB_DISC_FORMAT_MAX (400000u - 64u)

static Str8 db_disc_format_json(Arena *arena, Str8 text, const u8 *style, u8 first)
{
    if (style == nullptr) {
        return (Str8) {0};
    }
    u64 budget = DB_DISC_FORMAT_MAX - 32u; // o envelope {"marcas":[],"paragrafos":[]}
    Str8List marks = {0};
    for (u64 i = 0; i < text.len;) {
        u8 m = style[i] & DB_DISC_MARKS;
        if (text.data[i] == '\n' || m == 0) {
            i++;
            continue;
        }
        u64 begin = i;
        while (i < text.len && text.data[i] != '\n' && (style[i] & DB_DISC_MARKS) == m) {
            i++;
        }
        Str8List names = {0};
        for (u32 bit = 0; bit < ARRAY_COUNT(DB_DISC_MARK_NAMES); bit++) {
            if ((m & (1u << bit)) != 0) {
                str8_list_push(arena, &names, str8_fmt(arena, "\"%s\"", DB_DISC_MARK_NAMES[bit]));
            }
        }
        Str8 joined = str8_list_join(arena, &names, S8(","));
        Str8 piece = str8_fmt(arena, "{\"inicio\":%llu,\"fim\":%llu,\"estilos\":[%.*s]}",
                              (unsigned long long) begin, (unsigned long long) i, (int) joined.len,
                              (const char *) joined.data);
        if (piece.len + 1u > budget) {
            break; // o teto: o resto do texto sem estilo
        }
        budget -= piece.len + 1u;
        str8_list_push(arena, &marks, piece);
    }
    Str8List paragraphs = {0};
    for (u64 i = 0; i <= text.len; i++) {
        bool start = i == 0 || text.data[i - 1] == '\n';
        if (!start) {
            continue;
        }
        u8 prev = i == 0 ? first : style[i - 1];
        u8 ps = prev & DB_DISC_PARAGRAPH;
        if (ps == 0) {
            continue;
        }
        static const char *const aligns[] = {"", "centro", "direita", "justificado"};
        u32 align = ((u32) ps & DB_DISC_ALIGN) >> 4u;
        Str8 entry = str8_fmt(arena, "{\"inicio\":%llu", (unsigned long long) i);
        if (align != 0) {
            entry = str8_fmt(arena, "%.*s,\"alinhamento\":\"%s\"", (int) entry.len,
                             (const char *) entry.data, aligns[align]);
        }
        if ((ps & DB_DISC_INDENT) != 0) {
            entry =
                str8_fmt(arena, "%.*s,\"recuo\":true", (int) entry.len, (const char *) entry.data);
        }
        Str8 piece = str8_fmt(arena, "%.*s}", (int) entry.len, (const char *) entry.data);
        if (piece.len + 1u > budget) {
            break;
        }
        budget -= piece.len + 1u;
        str8_list_push(arena, &paragraphs, piece);
    }
    if (marks.count == 0 && paragraphs.count == 0) {
        return (Str8) {0};
    }
    Str8 m = str8_list_join(arena, &marks, S8(","));
    Str8 p = str8_list_join(arena, &paragraphs, S8(","));
    return str8_fmt(arena, "{\"marcas\":[%.*s],\"paragrafos\":[%.*s]}", (int) m.len,
                    (const char *) m.data, (int) p.len, (const char *) p.data);
}

// O que impede o texto de ser gravado (vazio = nada): vazio, fora do UTF-8, longo demais (o CHECK
// do esquema, em caracteres) ou com um caractere de controle além da quebra de linha e da
// tabulação.
static Str8 db_disc_text_problem(Str8 text)
{
    if (str8_trim(text).len == 0) {
        return S8("a resposta está vazia");
    }
    if (db_utf8_error_at(text) < text.len) {
        return S8("a resposta não está em UTF-8");
    }
    u64 chars = 0;
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        chars += (c & 0xC0u) != 0x80u;
        if ((c < 0x20u && c != '\n' && c != '\t') || c == 0x7Fu) {
            return S8("a resposta tem um caractere de controle");
        }
    }
    return chars > 40000u ? S8("a resposta passa de 40 000 caracteres") : (Str8) {0};
}

// O tipo e as respostas aceitas (lista JSON) da discursiva `key` viva e validada, no rascunho.
static bool db_disc_answerable(sqlite3 *conn, Arena *temp, Str8 key, u32 version, Str8 *kind,
                               Str8 *accepted, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt =
        db_prepare(conn, temp,
                   "SELECT tipo, coalesce(respostas, '[]'), versao FROM discursiva "
                   "WHERE chave = ?1 AND excluido_em IS NULL AND estado = 'validada'",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (ok) {
        *kind = str8_copy(temp, db_column_view(stmt, 0));
        *accepted = str8_copy(temp, db_column_view(stmt, 1));
        if (version != 0 && sqlite3_column_int64(stmt, 2) != (i64) version) {
            *error = S8("a questão mudou enquanto você escrevia (o agente a reescreveu): leia o "
                        "enunciado de novo antes de enviar; o seu texto continua na folha");
            ok = false;
        }
    } else if (rc == SQLITE_DONE) {
        *error = str8_fmt(temp, "a discursiva \"%.*s\" não existe ou não está validada",
                          (int) key.len, (const char *) key.data);
    } else {
        db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// A conferência da curta contra a lista JSON das respostas aceitas (até 10: a importação limita).
// Uma falha do SQLite no meio da lista é falha, nunca uma lista menor (que daria a certa por
// errada).
static bool db_disc_check(sqlite3 *conn, Arena *temp, Str8 text, Str8 accepted_json, bool *right,
                          const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, "SELECT value FROM json_each(?1)", context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, accepted_json);
    Str8 accepted[16];
    u32 count = 0;
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (count == ARRAY_COUNT(accepted)) {
            rc = SQLITE_ERROR; // mais que a importação aceita: o banco foi mexido por fora
            break;
        }
        accepted[count++] = str8_copy(temp, db_column_view(stmt, 0));
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        return db_fail_sqlite(conn, temp, rc, context, error);
    }
    *right = db_discursive_matches(text, accepted, count);
    return true;
}

bool db_discursive_answer_add(Db *db, Arena *arena, Str8 key, u32 version, Str8 text,
                              const u8 *style, u8 first_paragraph, const u32 *lines, u32 line_count,
                              i32 seconds, Str8 now, i64 *id, Db_Verdict *checked, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && id != nullptr && checked != nullptr &&
           error != nullptr);
    db_call_begin(db, error);
    *id = 0;
    *checked = DB_VERDICT_NONE;
    const char *context = "erro ao gravar a resposta discursiva";
    Str8 problem = db_disc_text_problem(text);
    if (problem.len > 0) {
        *error = problem;
        return false;
    }
    if (line_count == 0 || lines == nullptr || lines[0] != 0) {
        *error = S8("as linhas da resposta precisam começar no 0");
        return false;
    }
    for (u32 i = 1; i < line_count; i++) {
        // Cada linha começa num caractere: no meio de um, o recorte da folha (AG_RESPOSTA_FOLHA)
        // daria pedaços de UTF-8 inválido.
        if (lines[i] <= lines[i - 1] || lines[i] >= text.len ||
            (text.data[lines[i]] & 0xC0u) == 0x80u) {
            *error = S8("as linhas da resposta não batem com o texto");
            return false;
        }
    }
    if (!db_check_now(db->conn, arena, now, context, error)) {
        return false;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    Arena *temp = scratch.arena;
    Str8 kind = {};
    Str8 accepted = {};
    bool right = false;
    // A leitura do tipo e do gabarito, a conferência e a gravação numa transação só: uma versão
    // nova importada no meio não faz a resposta ser conferida pelo gabarito velho e gravada na
    // nova.
    bool began = db_begin_write(db->conn, temp, context, error);
    bool ok =
        began && db_disc_answerable(db->conn, temp, key, version, &kind, &accepted, context, error);
    if (ok && str8_equal(kind, S8("curta"))) {
        ok = db_disc_check(db->conn, temp, text, accepted, &right, context, error);
        *checked = right ? DB_VERDICT_RIGHT : DB_VERDICT_WRONG;
    }
    Str8List parts = {};
    for (u32 i = 0; i < line_count; i++) {
        str8_list_push(temp, &parts, str8_fmt(temp, "%u", lines[i]));
    }
    Str8 joined = str8_list_join(temp, &parts, S8(","));
    Str8 lines_json = str8_fmt(temp, "[%.*s]", (int) joined.len, (const char *) joined.data);
    Str8 format = db_disc_format_json(temp, text, style, first_paragraph);
    Str8 conferida = *checked == DB_VERDICT_RIGHT   ? S8("certa")
                     : *checked == DB_VERDICT_WRONG ? S8("errada")
                                                    : (Str8) {0};
    if (ok) {
        Db_AiValue values[] = {
            DB_AI_TEXT(key),        DB_AI_TEXT(text),
            DB_AI_TEXT(lines_json), DB_AI_INT(seconds < 0 ? 0 : MIN(seconds, 86400)),
            DB_AI_TEXT(conferida),  DB_AI_TEXT(now),
            DB_AI_TEXT(format),
        };
        sqlite3_stmt *stmt = db_ai_prepare(
            db->conn, temp,
            "INSERT INTO discursiva_resposta (discursiva, versao, numero, texto, linhas, segundos, "
            "conferida, enviada_em, formatacao) "
            "SELECT ?1, d.versao, coalesce((SELECT max(numero) FROM discursiva_resposta "
            "WHERE discursiva = ?1), 0) + 1, ?2, ?3, ?4, nullif(?5, ''), ?6, nullif(?7, '') "
            "FROM discursiva AS d WHERE d.chave = ?1 RETURNING id",
            values, ARRAY_COUNT(values), context, error);
        ok = stmt != nullptr;
        if (ok) {
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_ROW || db_fail_sqlite(db->conn, temp, rc, context, error);
            *id = ok ? sqlite3_column_int64(stmt, 0) : 0;
            sqlite3_finalize(stmt);
        }
        Db_AiValue draft[] = {DB_AI_TEXT(key)};
        ok = ok &&
             db_ai_write(db->conn, temp, "DELETE FROM discursiva_rascunho WHERE discursiva = ?1",
                         draft, 1, nullptr, context, error); // enviada: a folha sai
    }
    if (began) {
        if (ok) {
            ok = db_commit(db->conn, temp, context, error);
        } else {
            db_rollback(db->conn);
        }
    }
    if (!ok) {
        *error = str8_copy(arena, *error); // a mensagem sai do rascunho
        *id = 0;
    }
    scratch_end(scratch);
    return ok;
}

bool db_disc_draft_save(Db *db, Arena *arena, Str8 key, Str8 text, const u8 *style,
                        u8 first_paragraph, i32 seconds, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao guardar o rascunho da discursiva";
    if (!db_check_now(db->conn, arena, now, context, error)) {
        return false;
    }
    bool empty = str8_trim(text).len == 0;
    Str8 problem = empty ? (Str8) {} : db_disc_text_problem(text);
    if (problem.len > 0) {
        return db_fail(arena, error, "%s: %.*s", context, (int) problem.len,
                       (const char *) problem.data);
    }
    TempArena scratch = scratch_begin(&arena, 1);
    Arena *temp = scratch.arena;
    Str8 format = empty ? (Str8) {} : db_disc_format_json(temp, text, style, first_paragraph);
    Db_AiValue values[] = {
        DB_AI_TEXT(key),    DB_AI_TEXT(text),
        DB_AI_TEXT(format), DB_AI_INT(seconds < 0 ? 0 : MIN(seconds, 86400)),
        DB_AI_TEXT(now),
    };
    bool ok = db_begin_write(db->conn, temp, context, error);
    ok =
        ok && db_ai_write(db->conn, temp,
                          empty ? "DELETE FROM discursiva_rascunho WHERE discursiva = ?1"
                                : "INSERT INTO discursiva_rascunho (discursiva, texto, formatacao, "
                                  "segundos, alterado_em) VALUES (?1, ?2, nullif(?3, ''), ?4, ?5) "
                                  "ON CONFLICT (discursiva) DO UPDATE SET texto = excluded.texto, "
                                  "formatacao = excluded.formatacao, segundos = excluded.segundos, "
                                  "alterado_em = excluded.alterado_em",
                          values, empty ? 1u : ARRAY_COUNT(values), nullptr, context, error);
    if (ok) {
        ok = db_commit(db->conn, temp, context, error);
    } else {
        db_rollback(db->conn);
    }
    if (!ok) {
        *error = str8_copy(arena, *error);
    }
    scratch_end(scratch);
    return ok;
}

// Uma linha de discursiva_rascunho: o texto (com as quebras de linha), a formatação e os segundos.
typedef struct Db_DiscDraftRow {
    Str8 text;
    Str8 json;
    i32 seconds;
} Db_DiscDraftRow;

static bool db_disc_draft_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_DiscDraftRow *r = row;
    r->seconds = sqlite3_column_int(stmt, 2);
    return db_column_utf8(stmt, 0, arena, &r->text) && db_col_line(stmt, 1, arena, &r->json);
}

bool db_disc_draft_load(Db *db, Arena *arena, Str8 key, Db_DiscDraft *out, bool *found, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && found != nullptr &&
           error != nullptr);
    *out = (Db_DiscDraft) {};
    *found = false;
    Db_Load ld;
    if (!db_load_begin(&ld, db, arena, "erro ao ler o rascunho da discursiva", error)) {
        return db_load_end(&ld, false);
    }
    Db_DiscDraftRow row = {};
    bool ok = db_load_one(&ld,
                          "SELECT texto, coalesce(formatacao, ''), segundos FROM "
                          "discursiva_rascunho WHERE discursiva = ?1",
                          &key, 1, db_disc_draft_row, "rascunho", &row, found);
    if (ok && *found) {
        out->text = row.text;
        out->seconds = row.seconds;
        ok = row.json.len == 0 ||
             db_disc_parse_format(&ld, row.json, out->text, &out->style, &out->first_paragraph);
    }
    return db_load_end(&ld, ok);
}

bool db_discursive_set_checked(Db *db, Arena *arena, i64 id, bool right, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao marcar a conferência da curta";
    if (!db_check_now(db->conn, arena, now, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "UPDATE discursiva_resposta SET conferida = ?2, ajustada_em = ?3 "
                   "WHERE id = ?1 AND conferida IS NOT NULL",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, id);
    db_bind_text(stmt, 2, right ? S8("certa") : S8("errada"));
    db_bind_text(stmt, 3, now);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && sqlite3_changes(db->conn) == 0) {
        ok = db_fail(arena, error, "%s: a resposta %lld não é de uma curta", context,
                     (long long) id);
    }
    return ok;
}

bool db_discursive_set_perceived(Db *db, Arena *arena, i64 id, Str8 perceived, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a dificuldade da resposta";
    if (perceived.len > 0 && !str8_equal(perceived, S8("facil")) &&
        !str8_equal(perceived, S8("media")) && !str8_equal(perceived, S8("dificil"))) {
        return db_fail(arena, error, "%s: \"%.*s\" não é uma dificuldade (facil, media ou dificil)",
                       context, (int) perceived.len, (const char *) perceived.data);
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "UPDATE discursiva_resposta SET percebida = nullif(?2, '') WHERE id = ?1",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, id);
    db_bind_text(stmt, 2, perceived);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && sqlite3_changes(db->conn) == 0) {
        ok = db_fail(arena, error, "%s: a resposta %lld não existe", context, (long long) id);
    }
    return ok;
}

bool db_discursive_set_marked(Db *db, Arena *arena, Str8 key, bool marked, Str8 at, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao marcar a discursiva para revisão";
    if (marked && !db_check_now(db->conn, arena, at, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        marked ? "INSERT INTO discursiva_marcada (discursiva, marcada_em) "
                 "SELECT chave, ?2 FROM discursiva WHERE chave = ?1 AND excluido_em IS NULL "
                 "ON CONFLICT (discursiva) DO UPDATE SET marcada_em = excluded.marcada_em"
               : "DELETE FROM discursiva_marcada WHERE discursiva = ?1 "
                 "AND EXISTS (SELECT 1 FROM discursiva WHERE chave = ?1 AND excluido_em IS NULL)",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    if (marked) {
        db_bind_text(stmt, 2, at);
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && marked && sqlite3_changes(db->conn) == 0) {
        ok = db_fail(arena, error, "%s: a discursiva \"%.*s\" não existe ou foi excluída", context,
                     (int) key.len, (const char *) key.data);
    }
    return ok;
}

// ---- As discursivas na prova do simulado (migração 43) -----------------------------------------

static bool db_simulado_essay_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_SimuladoEssay *e = row;
    Str8 kind = {};
    Str8 state = {};
    Str8 verdict = {};
    i32 points = 0;
    bool ok = db_col_u32(stmt, 0, &e->ordinal) && db_col_line(stmt, 1, arena, &e->key) &&
              db_col_line(stmt, 2, arena, &kind) && db_disc_kind_parse(kind, &e->kind) &&
              db_col_line(stmt, 3, arena, &e->title) && db_col_i32(stmt, 4, &e->value_cents) &&
              db_col_i32(stmt, 5, &e->lines_min) && db_col_i32(stmt, 6, &e->lines_max) &&
              db_col_i32(stmt, 7, &e->minutes) && db_column_utf8(stmt, 8, arena, &e->text) &&
              db_col_u32(stmt, 9, &e->lines) && db_col_i32(stmt, 10, &e->seconds) &&
              db_col_i64(stmt, 11, &e->answer) && db_col_line(stmt, 12, arena, &state) &&
              db_col_line(stmt, 13, arena, &verdict) && db_verdict_parse(verdict, &e->verdict) &&
              db_col_i32(stmt, 14, &points) && e->value_cents >= 1;
    e->state = str8_equal(state, S8("conferida"))   ? DB_DISC_CHECKED
               : str8_equal(state, S8("corrigida")) ? DB_DISC_CORRECTED
               : str8_equal(state, S8("pendente"))  ? DB_DISC_PENDING
                                                    : DB_DISC_NONE;
    e->points = points;
    return ok;
}

// As discursivas da sessão ?1 (o id em texto) depois das `item_count` objetivas: na aberta, com o
// rascunho e a formatação dele; na entregue, a resposta presa à sessão e os pontos.
static bool db_simulado_load_essays(Db_Load *ld, const Str8 *arg, bool open,
                                    Db_SimuladoSession *out)
{
    void *rows = nullptr;
    const char *sql =
        open ? "SELECT sd.ordem, d.chave, d.tipo, d.titulo, sd.valor_centesimos, "
               "coalesce(d.linhas_min, 0), coalesce(d.linhas_max, 0), coalesce(d.tempo_min, 0), "
               "coalesce(r.texto, ''), coalesce(json_array_length(r.linhas), 0), "
               "coalesce(r.segundos, 0), 0, "
               "'', '', 0, count(*) OVER () FROM simulado_sessao AS ss "
               "JOIN simulado_discursiva AS sd ON sd.simulado = ss.simulado "
               "JOIN discursiva AS d ON d.chave = sd.discursiva "
               "LEFT JOIN simulado_rascunho AS r ON r.sessao = ss.id AND r.discursiva = d.chave "
               "WHERE ss.id = CAST(?1 AS INTEGER) ORDER BY sd.ordem"
             : "SELECT v.ordem, d.chave, d.tipo, d.titulo, v.valor_centesimos, "
               "coalesce(d.linhas_min, 0), coalesce(d.linhas_max, 0), coalesce(d.tempo_min, 0), "
               "'', 0, 0, coalesce(v.resposta, 0), v.estado, "
               "coalesce(r.conferida, c.veredito, ''), coalesce(v.pontos, -1), count(*) OVER () "
               "FROM v_simulado_sessao_discursiva AS v "
               "JOIN discursiva AS d ON d.chave = v.discursiva "
               "LEFT JOIN discursiva_resposta AS r ON r.id = v.resposta "
               "LEFT JOIN discursiva_correcao AS c ON c.resposta = v.resposta "
               "WHERE v.sessao = CAST(?1 AS INTEGER) ORDER BY v.ordem";
    if (!db_load_rows(ld, sql, arg, 1, 15, sizeof(Db_SimuladoEssay), db_simulado_essay_row,
                      "discursivas do simulado", &rows, &out->essay_count)) {
        return false;
    }
    out->essays = rows;
    for (u32 i = 0; i < out->essay_count; i++) {
        Db_SimuladoEssay *e = &out->essays[i];
        e->ordinal += out->item_count; // as objetivas vêm antes
        if (!open || e->text.len == 0) {
            continue;
        }
        Str8 args[2] = {*arg, e->key};
        Str8 json = {0};
        bool found = false;
        if (!db_load_one(ld,
                         "SELECT coalesce(formatacao, '') FROM simulado_rascunho "
                         "WHERE sessao = CAST(?1 AS INTEGER) AND discursiva = ?2",
                         args, 2, db_disc_text_row, "rascunho", &json, &found) ||
            (json.len > 0 &&
             !db_disc_parse_format(ld, json, e->text, &e->style, &e->first_paragraph))) {
            return false;
        }
    }
    return true;
}

bool db_simulado_save_draft(Db *db, Arena *arena, i64 session, Str8 discursiva, Str8 text,
                            const u8 *style, u8 first_paragraph, const u32 *lines, u32 line_count,
                            i32 seconds, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao guardar o rascunho da discursiva";
    // Sem os espaços e as quebras do fim, como a resposta (a formatação e as linhas, sobre ele).
    while (text.len > 0 && (text.data[text.len - 1] == ' ' || text.data[text.len - 1] == '\n')) {
        text.len--;
    }
    if (text.len > 0) {
        Str8 problem = db_disc_text_problem(text);
        if (problem.len > 0) {
            return db_fail(arena, error, "%s: %.*s", context, (int) problem.len,
                           (const char *) problem.data);
        }
    }
    if (line_count == 0 || lines == nullptr || lines[0] != 0) {
        return db_fail(arena, error, "%s: as linhas precisam começar no 0", context);
    }
    if (!db_check_now(db->conn, arena, now, context, error)) {
        return false;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    Arena *temp = scratch.arena;
    Str8List parts = {};
    for (u32 i = 0; i < line_count; i++) {
        if (i > 0 && (lines[i] <= lines[i - 1] || lines[i] >= text.len ||
                      (text.data[lines[i]] & 0xC0u) == 0x80u)) {
            break; // as linhas do fim que o texto não tem mais (ou que partiriam um caractere)
        }
        str8_list_push(temp, &parts, str8_fmt(temp, "%u", lines[i]));
    }
    Str8 joined = str8_list_join(temp, &parts, S8(","));
    Str8 lines_json = str8_fmt(temp, "[%.*s]", (int) joined.len, (const char *) joined.data);
    Str8 format = db_disc_format_json(temp, text, style, first_paragraph);
    Db_AiValue values[] = {
        DB_AI_INT(session),     DB_AI_TEXT(discursiva),
        DB_AI_TEXT(text),       DB_AI_TEXT(format),
        DB_AI_TEXT(lines_json), DB_AI_INT(seconds < 0 ? 0 : MIN(seconds, 86400)),
        DB_AI_TEXT(now),
    };
    // Só a sessão aberta, antes do limite, de um simulado que tem a discursiva.
    sqlite3_stmt *stmt = db_ai_prepare(
        db->conn, temp,
        "INSERT INTO simulado_rascunho (sessao, discursiva, texto, formatacao, linhas, segundos, "
        "atualizada_em) SELECT ss.id, ?2, ?3, nullif(?4, ''), ?5, ?6, ?7 "
        "FROM simulado_sessao AS ss JOIN simulado_discursiva AS sd "
        "ON sd.simulado = ss.simulado AND sd.discursiva = ?2 "
        "WHERE ss.id = ?1 AND ss.entregue_em IS NULL AND ?7 <= ss.limite_em "
        "ON CONFLICT (sessao, discursiva) DO UPDATE SET texto = excluded.texto, "
        "formatacao = excluded.formatacao, linhas = excluded.linhas, "
        "segundos = excluded.segundos, atualizada_em = excluded.atualizada_em",
        values, ARRAY_COUNT(values), context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, temp, rc, context, error);
        sqlite3_finalize(stmt);
    }
    if (ok && sqlite3_changes(db->conn) == 0) {
        ok = db_fail(temp, error,
                     "%s: a sessão %lld não está aberta (ou o tempo acabou), ou a discursiva não "
                     "é do simulado",
                     context, (long long) session);
    }
    if (!ok) {
        *error = str8_copy(arena, *error);
    }
    scratch_end(scratch);
    return ok;
}

// Na entrega da sessão `session` (dentro da transação dela): cada rascunho com texto vira a
// resposta presa à sessão, enviada em `now`; a curta é conferida aqui. A em branco não vira nada
// (vale zero).
static bool db_simulado_deliver_essays(Db *db, Arena *arena, i64 session, Str8 now,
                                       const char *context, Str8 *error)
{
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "SELECT r.discursiva, d.tipo, coalesce(d.respostas, '[]'), r.texto, "
                   "CASE WHEN length(r.formatacao) <= 400000 THEN r.formatacao ELSE '' END, "
                   "r.linhas, r.segundos "
                   "FROM simulado_rascunho AS r JOIN discursiva AS d ON d.chave = r.discursiva "
                   "JOIN simulado_sessao AS ss ON ss.id = r.sessao "
                   "JOIN simulado_discursiva AS sd ON sd.simulado = ss.simulado "
                   "AND sd.discursiva = r.discursiva "
                   "WHERE r.sessao = ?1 ORDER BY sd.ordem",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, session);
    typedef struct Draft {
        Str8 key, kind, accepted, text, format, lines;
        i64 seconds;
    } Draft;
    Draft drafts[10];
    u32 count = 0;
    int rc = 0;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW && count < ARRAY_COUNT(drafts)) {
        Draft *d = &drafts[count++];
        d->key = str8_copy(arena, db_column_view(stmt, 0));
        d->kind = str8_copy(arena, db_column_view(stmt, 1));
        d->accepted = str8_copy(arena, db_column_view(stmt, 2));
        d->text = str8_copy(arena, db_column_view(stmt, 3));
        d->format = str8_copy(arena, db_column_view(stmt, 4));
        d->lines = str8_copy(arena, db_column_view(stmt, 5));
        d->seconds = sqlite3_column_int64(stmt, 6);
    }
    bool ok = rc == SQLITE_DONE || rc == SQLITE_ROW ||
              db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    for (u32 i = 0; ok && i < count; i++) {
        Draft *d = &drafts[i];
        // O texto como vai para o banco: sem os espaços e as quebras do fim (como o envio do app).
        Str8 text = d->text;
        while (text.len > 0 &&
               (text.data[text.len - 1] == ' ' || text.data[text.len - 1] == '\n')) {
            text.len--;
        }
        if (str8_trim(text).len == 0) {
            continue; // em branco: vale zero
        }
        Str8 conferida = {0};
        if (str8_equal(d->kind, S8("curta"))) {
            bool right = false;
            ok = db_disc_check(db->conn, arena, text, d->accepted, &right, context, error);
            conferida = right ? S8("certa") : S8("errada");
        }
        Db_AiValue values[] = {
            DB_AI_TEXT(d->key),    DB_AI_TEXT(text),      DB_AI_TEXT(d->lines),
            DB_AI_INT(d->seconds), DB_AI_TEXT(conferida), DB_AI_TEXT(now),
            DB_AI_TEXT(d->format), DB_AI_INT(session),    DB_AI_INT((i64) text.len),
        };
        // As linhas do rascunho que passam do texto cortado saem (a primeira, o 0, fica).
        sqlite3_stmt *insert =
            ok ? db_ai_prepare(db->conn, arena,
                               "INSERT INTO discursiva_resposta (discursiva, versao, numero, "
                               "texto, linhas, segundos, conferida, enviada_em, formatacao, "
                               "sessao) SELECT ?1, d.versao, coalesce((SELECT max(numero) "
                               "FROM discursiva_resposta WHERE discursiva = ?1), 0) + 1, ?2, "
                               "(SELECT json_group_array(e.value) FROM json_each(?3) AS e "
                               "WHERE e.key = 0 OR e.value < ?9), ?4, nullif(?5, ''), ?6, "
                               "nullif(?7, ''), ?8 FROM discursiva AS d WHERE d.chave = ?1",
                               values, ARRAY_COUNT(values), context, error)
               : nullptr;
        ok = insert != nullptr;
        if (ok) {
            rc = sqlite3_step(insert);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(insert);
        }
    }
    return ok;
}
