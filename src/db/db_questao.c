// db_questao.c — as questões (ver a seção "Questões, baterias, simulados e evolução" de db.h; o
// formato e o guia dos agentes em brain/API/conteudo/questoes.md): a importação de
// questões, baterias e simulados (db_import_questoes) e das observações do agente
// (db_import_observacoes), a leitura da aba Questões e de uma bateria, e o que o dono grava ao
// resolver (tentativas, dificuldade percebida, marcar para revisão). Os simulados ficam em
// db_simulado.c e a Evolução em db_evolucao.c.
//
// As importações são SQL, em db_importar_questoes.sql e db_importar_observacoes.sql, como as
// anteriores: o C confere o arquivo (db_check_json), roda o script numa transação com :json e
// :agora e lê o resumo que ele deixa. A leitura segue o esqueleto de db_load.c.

static const u8 DB_SQL_IMPORTAR_QUESTOES[] = {
#embed "db_importar_questoes.sql"
};

static const u8 DB_SQL_IMPORTAR_OBSERVACOES[] = {
#embed "db_importar_observacoes.sql"
};

static const u8 DB_SQL_IMPORTAR_CONCLUSOES[] = {
#embed "db_importar_conclusoes.sql"
};

// ---- Importação ------------------------------------------------------------------------------

// Instante da importação válido ("AAAA-MM-DD HH:MM:SS"), conferido antes de qualquer escrita.
static bool db_check_now(sqlite3 *conn, Arena *arena, Str8 now, const char *context, Str8 *error)
{
    bool now_ok = false;
    if (!db_is_valid_time(conn, arena, now, true, context, &now_ok, error)) {
        return false;
    }
    if (!now_ok) {
        Str8 bad = db_excerpt(now);
        return db_fail(arena, error,
                       "%s: o instante da importação \"%.*s\" não é uma data e hora "
                       "(AAAA-MM-DD HH:MM:SS)",
                       context, (int) bad.len, (const char *) bad.data);
    }
    return true;
}

// O resumo que o script deixa em temp.importacao_resumo (tipo, estado, n) e o lote do arquivo. A
// tabela é apagada aqui, antes do COMMIT.
static bool db_question_import_summary(sqlite3 *conn, Arena *arena, Str8 json,
                                       Db_QuestionImportStats *stats, const char *context,
                                       Str8 *error)
{
    // As contagens do resumo, por tipo e estado de temp.importacao_resumo (sum de nada é NULL).
    static const char sql[] =
        "WITH r AS (SELECT tipo, estado, n FROM temp.importacao_resumo) "
        "SELECT ?1 ->> '$.lote.chave', ?1 ->> '$.lote.autor', "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE tipo = 'questao' AND estado = 'novo'), "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE tipo = 'questao' AND estado = 'alterado'), "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE tipo = 'questao' AND estado = 'igual'), "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE estado = 'apagado'), "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE tipo = 'texto' AND estado IN ('novo', "
        "'alterado')), "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE tipo = 'bateria' AND estado IN ('novo', "
        "'alterado')), "
        "(SELECT coalesce(sum(n), 0) FROM r WHERE tipo = 'simulado' AND estado IN ('novo', "
        "'alterado'))";
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
    } else if (stats != nullptr) {
        // Os textos já passaram pela validação; contagens de poucas centenas de objetos.
        stats->batch_key = str8_copy(arena, db_column_view(stmt, 0));
        stats->author = str8_copy(arena, db_column_view(stmt, 1));
        stats->new_count = (u32) sqlite3_column_int(stmt, 2);
        stats->changed_count = (u32) sqlite3_column_int(stmt, 3);
        stats->same_count = (u32) sqlite3_column_int(stmt, 4);
        stats->deleted_count = (u32) sqlite3_column_int(stmt, 5);
        stats->texts = (u32) sqlite3_column_int(stmt, 6);
        stats->batteries = (u32) sqlite3_column_int(stmt, 7);
        stats->simulados = (u32) sqlite3_column_int(stmt, 8);
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

// Roda `script` numa transação de escrita sobre `json` e `now`, no cargo do arquivo (`cargo_sql`,
// db_import_scope_begin); `summary` lê o resumo antes do COMMIT. Em falha, tudo (as tabelas
// temporárias e a troca do cargo também) é desfeito.
typedef bool (*Db_ImportSummary)(sqlite3 *conn, Arena *arena, Str8 json, void *stats,
                                 const char *context, Str8 *error);

static bool db_run_import(Db *db, Arena *arena, Str8 script, const char *cargo_sql, Str8 json,
                          Str8 now, Db_ImportSummary summary, void *stats, const char *context,
                          Str8 *error)
{
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_check_json(db, arena, &json, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool switched = false;
    bool ok = db_import_scope_begin(db, arena, cargo_sql, json, context, &switched, error) &&
              db_run_script(db->conn, arena, script, json, now, context, db, error) &&
              summary(db->conn, arena, json, stats, context, error) &&
              db_import_objects(db, arena, context, error) &&
              db_import_scope_end(db, arena, switched, context, error);
    if (!ok) {
        db_rollback(db->conn); // desfaz também as tabelas temporárias do script
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

bool db_import_questoes(Db *db, Arena *arena, Str8 json, Str8 now, Db_QuestionImportStats *stats,
                        Str8 *error)
{
    return db_import_questoes_files(db, arena, json, nullptr, 0, now, stats, error);
}

// As imagens de cada texto-base e de cada questão, na ordem do arquivo, dentro dos limites das
// listas (50 textos-base e 200 questões, 10 imagens em cada): o mesmo recorte do script.
static const char DB_SQL_QUESTAO_ARQUIVOS[] =
    "WITH a (j) AS (SELECT jsonb(?1)), "
    "dono AS (SELECT 0 AS lista, e.key AS i, e.value AS obj FROM a, "
    "jsonb_each(a.j, '$.textos_base') AS e "
    "WHERE json_type(a.j, '$.textos_base') = 'array' AND e.type = 'object' AND e.key < 50 "
    "UNION ALL SELECT 1, e.key, e.value FROM a, jsonb_each(a.j, '$.questoes') AS e "
    "WHERE json_type(a.j, '$.questoes') = 'array' AND e.type = 'object' AND e.key < 200) "
    "SELECT e.value ->> '$.arquivo' FROM dono AS d, jsonb_each(d.obj, '$.imagens') AS e "
    "WHERE json_type(d.obj, '$.imagens') = 'array' AND e.type = 'object' AND e.key < 10 "
    "AND json_type(e.value, '$.arquivo') = 'text' "
    "ORDER BY d.lista, d.i, e.key";

bool db_question_files(Db *db, Arena *arena, Str8 json, Db_NoteFile **files, u32 *count,
                       Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && files != nullptr && count != nullptr &&
           error != nullptr);
    db_call_begin(db, error);
    *files = nullptr;
    *count = 0;
    if (!db_check_json(db, arena, &json, error)) {
        return false;
    }
    const char *context = "erro ao ler as imagens das questões";
    TempArena scratch = scratch_begin(&arena, 1);
    sqlite3_stmt *stmt =
        db_prepare(db->conn, scratch.arena, DB_SQL_QUESTAO_ARQUIVOS, context, error);
    if (stmt == nullptr) {
        *error = str8_copy(arena, *error);
        scratch_end(scratch);
        return false;
    }
    db_bind_text(stmt, 1, json);
    u32 capacity = (50u + 200u) * 10u; // a lista cabe numa alocação só
    Db_NoteFile *list = PUSH_ARRAY(scratch.arena, Db_NoteFile, capacity);
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW && *count < capacity) {
        Str8 path = db_column_view(stmt, 0);
        bool seen = path.len > DB_NOTE_PATH_MAX || db_note_path_problem(path, true).len > 0;
        for (u32 i = 0; i < *count && !seen; i++) {
            seen = str8_equal(list[i].path, path);
        }
        if (!seen) {
            list[(*count)++] = (Db_NoteFile) {.path = str8_copy(arena, path), .image = true};
        }
    }
    bool ok = rc == SQLITE_DONE || rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (ok && *count > 0) {
        *files = PUSH_ARRAY_NO_ZERO(arena, Db_NoteFile, *count);
        memcpy(*files, list, sizeof(Db_NoteFile) * *count);
    } else {
        *count = 0;
    }
    scratch_end(scratch);
    return ok;
}

bool db_import_questoes_files(Db *db, Arena *arena, Str8 json, const Db_NoteFile *files,
                              u32 file_count, Str8 now, Db_QuestionImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    ASSERT(files != nullptr || file_count == 0);
    db_call_begin(db, error);
    Db_QuestionImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_QuestionImportStats) {};
    const char *context = "erro ao importar as questões";
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_check_json(db, arena, &json, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // As imagens lidas vão para temp.importacao_arquivo, que o script lê e apaga no fim.
    bool switched = false;
    bool ok =
        db_import_scope_begin(db, arena, DB_SQL_CARGO_QUESTOES, json, context, &switched, error) &&
        db_note_store_files(db->conn, arena, files, file_count, context, error) &&
        db_run_script(db->conn, arena,
                      str8(DB_SQL_IMPORTAR_QUESTOES, sizeof(DB_SQL_IMPORTAR_QUESTOES)), json, now,
                      context, db, error) &&
        db_question_import_summary(db->conn, arena, json, stats, context, error) &&
        db_import_objects(db, arena, context, error) &&
        db_import_scope_end(db, arena, switched, context, error);
    if (!ok) {
        db_rollback(db->conn); // desfaz também as tabelas temporárias do script
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

static bool db_observation_import_summary(sqlite3 *conn, Arena *arena, Str8 json, void *stats_any,
                                          const char *context, Str8 *error)
{
    Db_ObservationImportStats *stats = stats_any;
    sqlite3_stmt *stmt = db_prepare(
        conn, arena,
        "SELECT ?1 ->> '$.lote.chave', ?1 ->> '$.lote.autor', "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'novo'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'igual')",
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
        stats->same_count = (u32) sqlite3_column_int(stmt, 3);
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

bool db_import_observacoes(Db *db, Arena *arena, Str8 json, Str8 now,
                           Db_ObservationImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    Db_ObservationImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_ObservationImportStats) {};
    return db_run_import(db, arena,
                         str8(DB_SQL_IMPORTAR_OBSERVACOES, sizeof(DB_SQL_IMPORTAR_OBSERVACOES)),
                         DB_SQL_CARGO_OBSERVACOES, json, now, db_observation_import_summary, stats,
                         "erro ao importar as observações", error);
}

// As conclusões do agente (os objetivos do Cronograma que só ele conclui) usam o mesmo executor das
// importações dos agentes.
static bool db_conclusion_import_summary(sqlite3 *conn, Arena *arena, Str8 json, void *stats_any,
                                         const char *context, Str8 *error)
{
    Db_ConclusionImportStats *stats = stats_any;
    sqlite3_stmt *stmt = db_prepare(
        conn, arena,
        "SELECT ?1 ->> '$.autor', "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'concluido'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'reaberto'), "
        "(SELECT coalesce(sum(n), 0) FROM temp.importacao_resumo WHERE estado = 'igual')",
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
        stats->done_count = (u32) sqlite3_column_int(stmt, 1);
        stats->reopened_count = (u32) sqlite3_column_int(stmt, 2);
        stats->same_count = (u32) sqlite3_column_int(stmt, 3);
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

bool db_import_conclusoes(Db *db, Arena *arena, Str8 json, Str8 now,
                          Db_ConclusionImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    Db_ConclusionImportStats local = {};
    if (stats == nullptr) {
        stats = &local;
    }
    *stats = (Db_ConclusionImportStats) {};
    return db_run_import(db, arena,
                         str8(DB_SQL_IMPORTAR_CONCLUSOES, sizeof(DB_SQL_IMPORTAR_CONCLUSOES)),
                         DB_SQL_CARGO_CONCLUSOES, json, now, db_conclusion_import_summary, stats,
                         "erro ao importar as conclusões", error);
}

// ---- Leitura de uma questão -------------------------------------------------------------------

// As colunas de Db_Question (0 a 29), a partir de `q` (questao), `loc` (a linha de item_arvore do
// item principal, como em v_questao_local; pode vir sem linha), `lm` (a matéria), `tb`
// (texto_base) e `mk` (questao_marcada). As da tentativa vêm depois (db_attempt_read). A
// localização vem das tabelas, não de v_questao_local: numa junção externa a visão seria
// materializada inteira (todas as questões) para ler as de uma bateria.
#define DB_SQL_QUESTAO_COLUNAS                                                                   \
    "q.chave, q.versao, q.formato, q.enunciado, q.gabarito, q.explicacao, q.texto_base, "        \
    "tb.titulo, tb.markdown, q.dificuldade, d.nome, q.origem, o.nome, q.banca, q.ano, q.orgao, " \
    "q.cargo, q.prova, q.numero, q.fonte, q.estado, q.validacao, q.validada_em, q.autor, "       \
    "loc.materia, lm.nome, loc.item, loc.rotulo, mk.marcada_em, "                                \
    "(SELECT count(*) FROM tentativa AS t WHERE t.questao = q.chave)"

#define DB_SQL_QUESTAO_JUNCOES                                                               \
    "JOIN questao_dificuldade AS d ON d.chave = q.dificuldade "                              \
    "JOIN questao_origem AS o ON o.chave = q.origem "                                        \
    "LEFT JOIN questao_item AS lp ON lp.questao = q.chave AND lp.principal "                 \
    "AND q.excluido_em IS NULL "                                                             \
    "LEFT JOIN item_arvore AS loc ON loc.item = lp.item AND loc.cargo = (SELECT cargo FROM " \
    "v_escopo) "                                                                             \
    "LEFT JOIN item AS lm ON lm.chave = loc.materia "                                        \
    "LEFT JOIN texto_base AS tb ON tb.chave = q.texto_base "                                 \
    "LEFT JOIN questao_marcada AS mk ON mk.questao = q.chave "

// As colunas de uma tentativa `at` (id, versao, numero, resposta, certa, segundos, dificuldade,
// contexto, bateria, sessao, respondida_em), a partir de `first`.
#define DB_SQL_TENTATIVA_COLUNAS                                                        \
    "at.id, at.versao, at.numero, at.resposta, at.certa, at.segundos, at.dificuldade, " \
    "at.contexto, at.bateria, at.sessao, at.respondida_em"
#define DB_ATTEMPT_COLUMNS 11

static bool db_attempt_read(sqlite3_stmt *stmt, int first, Arena *arena, Db_Attempt *attempt)
{
    if (sqlite3_column_type(stmt, first) == SQLITE_NULL) {
        return true; // sem tentativa
    }
    i32 version = 0;
    i32 number = 0;
    i32 seconds = 0;
    i64 session = 0;
    bool ok = db_col_i64(stmt, first, &attempt->id) && db_col_i32(stmt, first + 1, &version) &&
              db_col_i32(stmt, first + 2, &number) &&
              db_column_utf8(stmt, first + 3, arena, &attempt->answer) &&
              db_col_i32(stmt, first + 5, &seconds) &&
              db_column_utf8(stmt, first + 6, arena, &attempt->perceived) &&
              db_column_utf8(stmt, first + 7, arena, &attempt->context) &&
              db_column_utf8(stmt, first + 8, arena, &attempt->battery) &&
              db_col_i64(stmt, first + 9, &session) &&
              db_column_utf8(stmt, first + 10, arena, &attempt->at) && attempt->id > 0 &&
              version >= 1 && number >= 1 && seconds >= 0 && seconds <= DB_ATTEMPT_MAX_SECONDS &&
              attempt->answer.len > 0 && attempt->context.len > 0 && attempt->at.len > 0;
    attempt->version = version;
    attempt->number = number;
    attempt->seconds = seconds;
    attempt->session = session;
    attempt->correct = sqlite3_column_int(stmt, first + 4) != 0;
    return ok;
}

// Preenche `q` com as colunas de DB_SQL_QUESTAO_COLUNAS; `attempt_column` é a primeira coluna de
// uma tentativa (-1 = a consulta não traz). `secret`: sessão de simulado aberta, sem o gabarito
// nem as explicações.
static bool db_question_read(sqlite3_stmt *stmt, Arena *arena, Db_Question *q, int attempt_column,
                             bool secret)
{
    i32 version = 0;
    i32 year = 0;
    i32 number = 0;
    u32 attempts = 0;
    bool ok =
        db_column_utf8(stmt, 0, arena, &q->key) && db_col_i32(stmt, 1, &version) &&
        db_column_utf8(stmt, 2, arena, &q->format) &&
        db_column_utf8(stmt, 3, arena, &q->statement) &&
        db_column_utf8(stmt, 6, arena, &q->text_key) &&
        db_column_utf8(stmt, 7, arena, &q->text_title) &&
        db_column_utf8(stmt, 8, arena, &q->text_markdown) &&
        db_column_utf8(stmt, 9, arena, &q->difficulty) &&
        db_column_utf8(stmt, 10, arena, &q->difficulty_name) &&
        db_column_utf8(stmt, 11, arena, &q->origin) &&
        db_column_utf8(stmt, 12, arena, &q->origin_name) &&
        db_column_utf8(stmt, 13, arena, &q->banca) && db_col_i32(stmt, 14, &year) &&
        db_column_utf8(stmt, 15, arena, &q->orgao) && db_column_utf8(stmt, 16, arena, &q->cargo) &&
        db_column_utf8(stmt, 17, arena, &q->prova) && db_col_i32(stmt, 18, &number) &&
        db_column_utf8(stmt, 19, arena, &q->source) && db_column_utf8(stmt, 20, arena, &q->state) &&
        db_column_utf8(stmt, 21, arena, &q->validation) &&
        db_column_utf8(stmt, 22, arena, &q->validated_on) &&
        db_column_utf8(stmt, 23, arena, &q->author) && db_col_line(stmt, 24, arena, &q->materia) &&
        db_col_line(stmt, 25, arena, &q->materia_name) && db_col_line(stmt, 26, arena, &q->topic) &&
        db_col_line(stmt, 27, arena, &q->topic_label) &&
        db_column_utf8(stmt, 28, arena, &q->marked_at) && db_col_u32(stmt, 29, &attempts) &&
        q->key.len > 0 && version >= 1 && q->statement.len > 0 && q->state.len > 0;
    if (!ok) {
        return false;
    }
    q->version = version;
    q->year = year;
    q->number = number;
    q->attempt_count = attempts;
    if (!secret) {
        ok = db_column_utf8(stmt, 4, arena, &q->answer) &&
             db_column_utf8(stmt, 5, arena, &q->explanation) && q->answer.len > 0;
    }
    if (ok && attempt_column >= 0) {
        ok = db_attempt_read(stmt, attempt_column, arena, &q->attempt);
        q->answered = q->attempt.id > 0;
    }
    return ok;
}

static bool db_question_row_open(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    return db_question_read(stmt, arena, row, 30, false);
}

// Carrega as alternativas de cada questão de `questions` (uma consulta por questão, pela chave
// primária). `explanations` false deixa a explicação de cada alternativa vazia (simulado aberto).
// Múltipla escolha tem de 2 a 5; certo/errado, nenhuma.
static bool db_question_load_alternatives(Db_Load *ld, Db_Question *questions, u32 count,
                                          bool explanations)
{
    sqlite3_stmt *stmt = db_prepare(
        ld->conn, ld->temp,
        "SELECT letra, texto, explicacao, count(*) OVER () FROM alternativa WHERE questao = ?1 "
        "ORDER BY letra",
        ld->context, &ld->message);
    if (stmt == nullptr) {
        return false;
    }
    bool ok = true;
    for (u32 i = 0; ok && i < count; i++) {
        Db_Question *q = &questions[i];
        sqlite3_reset(stmt);
        db_bind_text(stmt, 1, q->key);
        u32 total = 0;
        int rc = SQLITE_ROW;
        while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            if (q->alternative_count == 0) {
                ok = db_col_u32(stmt, 3, &total) && total >= 1 &&
                     total <= DB_QUESTION_ALTERNATIVES_MAX;
                q->alternatives =
                    ok ? PUSH_ARRAY(ld->arena, Db_QuestionAlternative, total) : nullptr;
            }
            Db_QuestionAlternative *a = ok && q->alternative_count < total
                                            ? &q->alternatives[q->alternative_count++]
                                            : nullptr;
            ok = a != nullptr && db_column_utf8(stmt, 0, ld->arena, &a->letter) &&
                 db_column_utf8(stmt, 1, ld->arena, &a->text) && a->letter.len == 1 &&
                 (!explanations || db_column_utf8(stmt, 2, ld->arena, &a->explanation));
        }
        if (ok && rc != SQLITE_DONE) {
            ok = db_load_fail_sqlite(ld, rc);
        } else if (!ok || q->alternative_count != total ||
                   (str8_equal(q->format, S8("certo_errado")) && total != 0)) {
            ok = db_load_inconsistent(ld, "alternativas");
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}

// As imagens de `count` questões (as do enunciado e da explicação) e dos textos-base delas
// (migração 17), na ordem do nome: as que o markdown cita, para o documento da tela.
static bool db_question_images_of(Db_Load *ld, sqlite3_stmt *stmt, Str8 key, Db_NoteImage **out,
                                  u32 *count)
{
    sqlite3_reset(stmt);
    db_bind_text(stmt, 1, key);
    u32 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (*count == 0) {
            ok = db_col_u32(stmt, 5, &total) && total >= 1 && total <= 10;
            *out = ok ? PUSH_ARRAY(ld->arena, Db_NoteImage, total) : nullptr;
        }
        Db_NoteImage *image = ok && *count < total ? &(*out)[(*count)++] : nullptr;
        i32 width = 0;
        i32 height = 0;
        ok = image != nullptr && db_column_utf8(stmt, 0, ld->arena, &image->name) &&
             db_column_utf8(stmt, 1, ld->arena, &image->type) && db_col_i32(stmt, 2, &width) &&
             db_col_i32(stmt, 3, &height) && width >= 1 && height >= 1 &&
             width <= DB_NOTE_IMAGE_SIDE_MAX && height <= DB_NOTE_IMAGE_SIDE_MAX;
        if (ok) {
            image->width = width;
            image->height = height;
            image->bytes = str8_copy(ld->arena, str8((const u8 *) sqlite3_column_blob(stmt, 4),
                                                     (u64) sqlite3_column_bytes(stmt, 4)));
        }
    }
    if (ok && rc != SQLITE_DONE) {
        return db_load_fail_sqlite(ld, rc);
    }
    return ok && *count == total ? true : db_load_inconsistent(ld, "imagens");
}

static bool db_question_load_images(Db_Load *ld, Db_Question *questions, u32 count)
{
    sqlite3_stmt *own = db_prepare(ld->conn, ld->temp,
                                   "SELECT nome, tipo, largura, altura, bytes, count(*) OVER () "
                                   "FROM questao_imagem WHERE questao = ?1 ORDER BY nome",
                                   ld->context, &ld->message);
    sqlite3_stmt *text = own == nullptr ? nullptr
                                        : db_prepare(ld->conn, ld->temp,
                                                     "SELECT nome, tipo, largura, altura, bytes, "
                                                     "count(*) OVER () FROM texto_base_imagem "
                                                     "WHERE texto_base = ?1 ORDER BY nome",
                                                     ld->context, &ld->message);
    bool ok = own != nullptr && text != nullptr;
    for (u32 i = 0; ok && i < count; i++) {
        Db_Question *q = &questions[i];
        ok = db_question_images_of(ld, own, q->key, &q->images, &q->image_count) &&
             (q->text_key.len == 0 ||
              db_question_images_of(ld, text, q->text_key, &q->text_images, &q->text_image_count));
    }
    sqlite3_finalize(own);
    sqlite3_finalize(text);
    return ok;
}

// ---- Baterias: o resumo -----------------------------------------------------------------------

// As colunas de Db_BatterySummary (0 a 21), a partir de `b` (v_bateria) e `blo` (crono_bloco, o
// bloco escolhido, pode vir sem linha).
// A parte discursiva da bateria b (migração 42), pela última resposta de cada uma: quantas, as
// respondidas, as feitas (a curta respondida, a longa corrigida), as curtas respondidas e as
// certas, os pontos obtidos nela e a soma dos valores (centésimos de ponto; a objetiva vale 100). A
// longa corrigida vale valor × nota / máxima (sem nota, o veredito: certa inteira, parcial metade).
#define DB_SQL_BATERIA_ULTIMA                                             \
    "FROM bateria_discursiva AS bd JOIN v_discursiva_resposta AS u "      \
    "ON u.discursiva = bd.discursiva AND u.numero = (SELECT max(numero) " \
    "FROM discursiva_resposta WHERE discursiva = bd.discursiva) WHERE bd.bateria = b.chave"
#define DB_SQL_BATERIA_DISCURSIVAS                                                          \
    "(SELECT count(*) FROM bateria_discursiva AS bd JOIN v_discursiva AS x "                \
    "ON x.chave = bd.discursiva WHERE bd.bateria = b.chave), "                              \
    "(SELECT count(*) FROM bateria_discursiva AS bd JOIN v_discursiva_feita AS f "          \
    "ON f.discursiva = bd.discursiva JOIN v_discursiva AS x ON x.chave = bd.discursiva "    \
    "WHERE bd.bateria = b.chave AND f.respondida), "                                        \
    "(SELECT count(*) FROM bateria_discursiva AS bd JOIN v_discursiva_feita AS f "          \
    "ON f.discursiva = bd.discursiva JOIN v_discursiva AS x ON x.chave = bd.discursiva "    \
    "WHERE bd.bateria = b.chave AND f.feito_em IS NOT NULL), "                              \
    "(SELECT count(*) " DB_SQL_BATERIA_ULTIMA " AND u.estado = 'conferida'), "              \
    "(SELECT count(*) " DB_SQL_BATERIA_ULTIMA " AND u.estado = 'conferida' "                \
    "AND u.veredito = 'certa'), "                                                           \
    "(SELECT coalesce(sum(CASE WHEN u.estado = 'conferida' THEN iif(u.veredito = 'certa', " \
    "bd.valor_centesimos, 0) WHEN u.estado <> 'corrigida' THEN 0 "                          \
    "WHEN u.nota_max > 0 THEN bd.valor_centesimos * u.nota / u.nota_max "                   \
    "WHEN u.veredito = 'certa' THEN bd.valor_centesimos "                                   \
    "WHEN u.veredito = 'parcial' THEN bd.valor_centesimos / 2 ELSE 0 END), "                \
    "0) " DB_SQL_BATERIA_ULTIMA "), "                                                       \
    "(SELECT coalesce(sum(bd.valor_centesimos), 0) FROM bateria_discursiva AS bd "          \
    "JOIN v_discursiva AS x ON x.chave = bd.discursiva WHERE bd.bateria = b.chave), "       \
    "(SELECT coalesce(sum(u.segundos), 0) " DB_SQL_BATERIA_ULTIMA ")"

#define DB_SQL_BATERIA_COLUNAS                                                                 \
    "b.chave, b.titulo, b.objetivo, blo.data, blo.chave, blo.minutos, "                        \
    "(SELECT iif(count(DISTINCT loc.materia) = 1, min(loc.materia), NULL) "                    \
    "FROM bateria_questao AS bq JOIN v_questao_local AS loc ON loc.chave = bq.questao "        \
    "WHERE bq.bateria = b.chave), "                                                            \
    "b.questoes, b.feitas, b.certas, "                                                         \
    "(SELECT count(*) FROM bateria_questao AS bq "                                             \
    "JOIN questao_marcada AS mk ON mk.questao = bq.questao WHERE bq.bateria = b.chave), "      \
    "b.segundos, b.primeira_em, b.ultima_em, b.terminada_em, "                                 \
    "(SELECT count(*) FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao "   \
    "WHERE bq.bateria = b.chave AND q.origem = 'real'), "                                      \
    "(SELECT count(*) FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao "   \
    "WHERE bq.bateria = b.chave AND q.origem = 'adaptada'), "                                  \
    "(SELECT count(*) FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao "   \
    "WHERE bq.bateria = b.chave AND q.origem = 'gerada'), "                                    \
    "(SELECT count(*) FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao "   \
    "WHERE bq.bateria = b.chave AND q.origem = 'usuario'), "                                   \
    "(SELECT q.banca FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao "    \
    "WHERE bq.bateria = b.chave AND q.origem = 'real' GROUP BY q.banca "                       \
    "ORDER BY count(*) DESC, q.banca LIMIT 1), "                                               \
    "(SELECT min(q.ano) FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao " \
    "WHERE bq.bateria = b.chave AND q.origem = 'real'), "                                      \
    "(SELECT max(q.ano) FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao " \
    "WHERE bq.bateria = b.chave AND q.origem = 'real'), " DB_SQL_BATERIA_DISCURSIVAS
#define DB_BATTERY_COLUMNS 30

static bool db_battery_read(sqlite3_stmt *stmt, Arena *arena, Db_BatterySummary *b)
{
    u32 minutes = 0;
    u32 year_min = 0;
    u32 year_max = 0;
    bool ok =
        db_column_utf8(stmt, 0, arena, &b->key) && db_col_line(stmt, 1, arena, &b->title) &&
        db_column_utf8(stmt, 2, arena, &b->objective) &&
        db_column_utf8(stmt, 3, arena, &b->block_date) &&
        db_column_utf8(stmt, 4, arena, &b->block_key) && db_col_u32_or_zero(stmt, 5, &minutes) &&
        db_col_line(stmt, 6, arena, &b->materia) && db_col_u32(stmt, 7, &b->total) &&
        db_col_u32(stmt, 8, &b->done) && db_col_u32(stmt, 9, &b->correct) &&
        db_col_u32(stmt, 10, &b->marked) && db_col_i64(stmt, 11, &b->seconds) &&
        db_column_utf8(stmt, 12, arena, &b->started_at) &&
        db_column_utf8(stmt, 13, arena, &b->last_at) &&
        db_column_utf8(stmt, 14, arena, &b->finished_at) &&
        db_col_u32(stmt, 15, &b->origin_counts[0]) && db_col_u32(stmt, 16, &b->origin_counts[1]) &&
        db_col_u32(stmt, 17, &b->origin_counts[2]) && db_col_u32(stmt, 18, &b->origin_counts[3]) &&
        db_col_line(stmt, 19, arena, &b->banca) && db_col_u32_or_zero(stmt, 20, &year_min) &&
        db_col_u32_or_zero(stmt, 21, &year_max) && db_col_u32(stmt, 22, &b->discursives) &&
        db_col_u32(stmt, 23, &b->discursives_answered) &&
        db_col_u32(stmt, 24, &b->discursives_done) && db_col_u32(stmt, 25, &b->short_graded) &&
        db_col_u32(stmt, 26, &b->short_correct) && db_col_i64(stmt, 27, &b->points) &&
        db_col_i64(stmt, 28, &b->points_max) && db_col_i64(stmt, 29, &b->discursive_seconds) &&
        b->key.len > 0 && b->title.len > 0 && b->done <= b->total && b->correct <= b->done &&
        b->discursives_done <= b->discursives && b->discursives_answered <= b->discursives &&
        b->short_correct <= b->short_graded;
    b->points_max += (i64) b->total * 100; // cada objetiva vale um ponto
    b->points += (i64) b->correct * 100;
    b->planned_minutes = (i32) minutes;
    b->year_min = (i32) year_min;
    b->year_max = (i32) year_max;
    return ok;
}

static bool db_battery_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    return db_battery_read(stmt, arena, row);
}

// Uma bateria pela chave, com o primeiro bloco do cronograma que a cita (a mesma consulta serve ao
// cartão do bloco, à bateria aberta e ao resumo do fim).
static const char DB_SQL_BATERIA[] =
    "SELECT " DB_SQL_BATERIA_COLUNAS " FROM v_bateria AS b "
    "LEFT JOIN crono_bloco AS blo ON blo.data = b.bloco_data AND blo.chave = b.bloco "
    "WHERE b.chave = ?1";

static bool db_battery_load_summary(Db_Load *ld, Str8 key, Db_BatterySummary *out, bool *found)
{
    return db_load_one(ld, DB_SQL_BATERIA, &key, 1, db_battery_row, "baterias", out, found);
}

// ---- A aba Questões ---------------------------------------------------------------------------

static bool db_origin_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_QuestionOrigin *o = row;
    return db_column_utf8(stmt, 0, arena, &o->key) && db_col_line(stmt, 1, arena, &o->name) &&
           o->key.len > 0 && o->name.len > 0;
}

// As baterias dos blocos do dia ?1, na ordem do dia e, num bloco, na do arquivo.
static const char DB_SQL_BATERIAS_HOJE[] =
    "SELECT " DB_SQL_BATERIA_COLUNAS ", count(*) OVER () FROM crono_bloco AS blo "
    "JOIN crono_bloco_bateria AS cb ON cb.data = blo.data AND cb.bloco = blo.chave "
    "JOIN v_bateria AS b ON b.chave = cb.bateria WHERE blo.data = ?1 ORDER BY blo.ordem, cb.ordem";

// As 20 baterias com tentativa mais recentes que não são de blocos do dia ?1.
static const char DB_SQL_BATERIAS_HISTORICO[] =
    "SELECT " DB_SQL_BATERIA_COLUNAS ", count(*) OVER () FROM "
    "(SELECT * FROM v_bateria WHERE ultima_em IS NOT NULL AND chave NOT IN "
    "(SELECT bateria FROM crono_bloco_bateria WHERE data = ?1) "
    "ORDER BY ultima_em DESC, chave LIMIT 20) AS b "
    "LEFT JOIN crono_bloco AS blo ON blo.data = b.bloco_data AND blo.chave = b.bloco "
    "ORDER BY b.ultima_em DESC, b.chave";

static const char DB_SQL_ORIGENS[] =
    "SELECT chave, nome, count(*) OVER () FROM questao_origem ORDER BY ordem";

// Um assunto (ou o Geral) de uma matéria, com o acervo e as primeiras tentativas. A matéria vem à
// frente, para montar a árvore.
typedef struct Db_StockRow {
    Str8 materia;
    Db_QuestionTopicRow topic;
} Db_StockRow;

// O acervo por grupo, na mesma definição da página do tópico e do Edital (D9): o assunto conta as
// questões ligadas a ele ou abaixo dele por qualquer ligação; o Geral, as presas à própria matéria
// (ligação principal). O acerto é o da primeira tentativa de cada questão. As contas das objetivas
// vêm prontas, por item e origem (resumo_item e resumo_principal, migração 26, mantidas pelos
// gatilhos); as das discursivas (poucas) saem aqui, de DB_SQL_DISC_ACERVO, e somam no mesmo grupo.
// As colunas, nas duas: o total, as quatro origens, as feitas, as certas, as avaliadas (as que
// contam no acerto), as longas, as longas corrigidas e a soma das notas delas em milésimos da
// máxima.
#define DB_SQL_ACERVO_COLUNAS                                         \
    "sum(x.questoes) AS total, "                                      \
    "sum(iif(x.origem = 'real', x.questoes, 0)) AS r, "               \
    "sum(iif(x.origem = 'adaptada', x.questoes, 0)) AS a, "           \
    "sum(iif(x.origem = 'gerada', x.questoes, 0)) AS g, "             \
    "sum(iif(x.origem = 'usuario', x.questoes, 0)) AS u, "            \
    "sum(x.primeiras) AS feitas, sum(x.primeiras_certas) AS certas, " \
    "sum(x.primeiras) AS avaliadas, 0 AS longas, 0 AS corrigidas, 0 AS milesimos"

// As discursivas validadas do cargo em uso (dl), cada uma pela última resposta: feita, a curta que
// conta no acerto (e a certa), a longa e a nota dela, corrigida, em milésimos da máxima (sem nota,
// o veredito: certa 1000, parcial 500, errada 0); dli, cada discursiva com a matéria e o assunto
// (os níveis 1 e 2, os únicos que as contas usam) de cada item ligado a ela, sem repetir: tirados
// das colunas de item_arvore, não de todos os ancestrais em item_ancestral, que davam três vezes as
// linhas para o filtro do nível jogar fora (10 → 7,5 ms no acervo, num banco de 600 discursivas). A
// resposta e a correção saem das tabelas, não de v_discursiva_resposta (que junta v_discursiva de
// novo, conta os apontamentos e lê o JSON das linhas de cada resposta): as mesmas contas que ela
// daria (o veredito é o conferido ou o da correção; corrigida é a com correção e sem conferência),
// três vezes mais baratas.
#define DB_SQL_DISC_ACERVO                                                                     \
    "WITH dl AS (SELECT d.chave, d.principal, d.origem, r.id IS NOT NULL AS feita, "           \
    "(d.tipo = 'curta' AND r.id IS NOT NULL) AS avaliada, "                                    \
    "(d.tipo = 'curta' AND coalesce(r.conferida, c.veredito) IS 'certa') AS certa, "           \
    "d.tipo <> 'curta' AS longa, "                                                             \
    "CASE WHEN d.tipo = 'curta' OR r.conferida IS NOT NULL OR c.resposta IS NULL THEN NULL "   \
    "WHEN c.nota_max > 0 THEN c.nota * 1000 / c.nota_max WHEN c.veredito = 'certa' THEN 1000 " \
    "WHEN c.veredito = 'parcial' THEN 500 WHEN c.veredito = 'errada' THEN 0 END AS milesimos " \
    "FROM v_discursiva AS d LEFT JOIN discursiva_resposta AS r ON r.discursiva = d.chave "     \
    "AND r.numero = (SELECT max(numero) FROM discursiva_resposta WHERE discursiva = d.chave) " \
    "LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id "                                 \
    "WHERE d.estado = 'validada'), "                                                           \
    "dli AS (SELECT materia AS item, discursiva FROM discursiva_item JOIN item_arvore "        \
    "USING (item) UNION SELECT assunto, discursiva FROM discursiva_item JOIN item_arvore "     \
    "USING (item) WHERE assunto NOT NULL) "

#define DB_SQL_DISC_COLUNAS                                                              \
    "count(*) AS total, count(*) FILTER (WHERE dl.origem = 'real') AS r, "               \
    "count(*) FILTER (WHERE dl.origem = 'adaptada') AS a, "                              \
    "count(*) FILTER (WHERE dl.origem = 'gerada') AS g, "                                \
    "count(*) FILTER (WHERE dl.origem = 'usuario') AS u, "                               \
    "coalesce(sum(dl.feita), 0) AS feitas, coalesce(sum(dl.certa), 0) AS certas, "       \
    "coalesce(sum(dl.avaliada), 0) AS avaliadas, coalesce(sum(dl.longa), 0) AS longas, " \
    "count(dl.milesimos) AS corrigidas, coalesce(sum(dl.milesimos), 0) AS milesimos"

// A soma das colunas de cada lado (s.*), por grupo.
#define DB_SQL_ACERVO_SOMAS                                                                \
    "sum(s.total), sum(s.r), sum(s.a), sum(s.g), sum(s.u), sum(s.feitas), sum(s.certas), " \
    "sum(s.avaliadas), sum(s.longas), sum(s.corrigidas), sum(s.milesimos)"

static const char DB_SQL_ACERVO[] = DB_SQL_DISC_ACERVO
    "SELECT s.materia, s.item, max(s.nome), max(s.geral), " DB_SQL_ACERVO_SOMAS
    ", count(*) OVER () FROM ("
    "SELECT t.materia AS materia, t.materia AS item, m.nome AS nome, 1 AS "
    "geral, " DB_SQL_ACERVO_COLUNAS ", m.ordem AS mo, '' AS pos "
    "FROM resumo_principal AS x JOIN item_arvore AS t ON t.item = x.item AND t.nivel = 1 "
    "AND t.cargo = (SELECT cargo FROM v_escopo) JOIN item AS m ON m.chave = t.materia "
    "GROUP BY t.materia "
    "UNION ALL "
    "SELECT t.materia, t.item, t.rotulo, 0, " DB_SQL_ACERVO_COLUNAS ", m.ordem, t.pos "
    "FROM resumo_item AS x JOIN item_arvore AS t ON t.item = x.item AND t.nivel = 2 "
    "AND t.cargo = (SELECT cargo FROM v_escopo) "
    "JOIN item AS m ON m.chave = t.materia AND m.cargo = t.cargo GROUP BY t.item "
    "UNION ALL "
    "SELECT t.materia, t.materia, m.nome, 1, " DB_SQL_DISC_COLUNAS ", m.ordem, '' "
    "FROM dl JOIN item_arvore AS t ON t.item = dl.principal AND t.nivel = 1 "
    "AND t.cargo = (SELECT cargo FROM v_escopo) JOIN item AS m ON m.chave = t.materia "
    "GROUP BY t.materia "
    "UNION ALL "
    "SELECT t.materia, t.item, t.rotulo, 0, " DB_SQL_DISC_COLUNAS ", m.ordem, t.pos "
    "FROM dli JOIN dl ON dl.chave = dli.discursiva "
    "JOIN item_arvore AS t ON t.item = dli.item AND t.nivel = 2 "
    "AND t.cargo = (SELECT cargo FROM v_escopo) "
    "JOIN item AS m ON m.chave = t.materia AND m.cargo = t.cargo GROUP BY t.item"
    ") AS s GROUP BY s.materia, s.item ORDER BY min(s.mo), max(s.geral) DESC, max(s.pos)";

// O acervo de cada matéria: as questões distintas ligadas a ela ou abaixo dela (uma questão em dois
// assuntos conta uma vez), com a primeira tentativa; as discursivas, do mesmo jeito.
static const char DB_SQL_ACERVO_MATERIA[] = DB_SQL_DISC_ACERVO
    "SELECT s.materia, " DB_SQL_ACERVO_SOMAS ", count(*) OVER () FROM ("
    "SELECT t.materia AS materia, " DB_SQL_ACERVO_COLUNAS " "
    "FROM resumo_item AS x JOIN item_arvore AS t ON t.item = x.item AND t.nivel = 1 "
    "AND t.cargo = (SELECT cargo FROM v_escopo) GROUP BY t.materia "
    "UNION ALL "
    "SELECT t.materia, " DB_SQL_DISC_COLUNAS " FROM dli JOIN dl ON dl.chave = dli.discursiva "
    "JOIN item_arvore AS t ON t.item = dli.item AND t.nivel = 1 "
    "AND t.cargo = (SELECT cargo FROM v_escopo) GROUP BY t.materia"
    ") AS s GROUP BY s.materia";

// As colunas das discursivas a partir de `column`: as avaliadas, as longas, as corrigidas e os
// milésimos (cada nota vale no máximo 1000).
static bool db_stock_counts(sqlite3_stmt *stmt, int column, u32 *graded, Db_EssayStats *essays)
{
    return db_col_u32(stmt, column, graded) && db_col_u32(stmt, column + 1, &essays->total) &&
           db_col_u32(stmt, column + 2, &essays->graded) &&
           db_col_u32(stmt, column + 3, &essays->points) && essays->graded <= essays->total &&
           (u64) essays->points <= 1000u * (u64) essays->graded;
}

typedef struct Db_StockMateriaRow {
    Str8 materia;
    Db_QuestionMateriaRow totals;
} Db_StockMateriaRow;

static bool db_stock_materia_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_StockMateriaRow *r = row;
    Db_QuestionMateriaRow *m = &r->totals;
    return db_col_line(stmt, 0, arena, &r->materia) && db_col_u32(stmt, 1, &m->total) &&
           db_col_u32(stmt, 2, &m->origin_counts[0]) && db_col_u32(stmt, 3, &m->origin_counts[1]) &&
           db_col_u32(stmt, 4, &m->origin_counts[2]) && db_col_u32(stmt, 5, &m->origin_counts[3]) &&
           db_col_u32(stmt, 6, &m->done) && db_col_u32(stmt, 7, &m->correct) &&
           db_stock_counts(stmt, 8, &m->graded, &m->essays) && r->materia.len > 0 &&
           m->done <= m->total && m->correct <= m->graded && m->graded <= m->done &&
           m->essays.total <= m->total;
}

static bool db_stock_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_StockRow *r = row;
    Db_QuestionTopicRow *t = &r->topic;
    bool ok =
        db_col_line(stmt, 0, arena, &r->materia) && db_col_line(stmt, 1, arena, &t->item) &&
        db_col_line(stmt, 2, arena, &t->name) && db_col_u32(stmt, 4, &t->total) &&
        db_col_u32(stmt, 5, &t->origin_counts[0]) && db_col_u32(stmt, 6, &t->origin_counts[1]) &&
        db_col_u32(stmt, 7, &t->origin_counts[2]) && db_col_u32(stmt, 8, &t->origin_counts[3]) &&
        db_col_u32(stmt, 9, &t->done) && db_col_u32(stmt, 10, &t->correct) &&
        db_stock_counts(stmt, 11, &t->graded, &t->essays) && t->done <= t->total &&
        t->correct <= t->graded && t->graded <= t->done && t->essays.total <= t->total &&
        r->materia.len > 0;
    t->general = sqlite3_column_int(stmt, 3) != 0;
    return ok;
}

static const char DB_SQL_MATERIAS_CARGO[] =
    "SELECT chave, nome, count(*) OVER () FROM item WHERE pai IS NULL "
    "AND cargo = (SELECT cargo FROM v_escopo) ORDER BY ordem";

static bool db_materia_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_QuestionMateriaRow *m = row;
    return db_col_line(stmt, 0, arena, &m->materia) && db_col_line(stmt, 1, arena, &m->name) &&
           m->materia.len > 0;
}

// O acervo por matéria: as matérias do cargo (as sem questão também) e, em cada uma, os grupos que
// a consulta de acervo trouxe, já na ordem da tela.
static bool db_questions_load_stock(Db_Load *ld, Db_QuestionsHome *out)
{
    void *rows = nullptr;
    if (!db_load_rows(ld, DB_SQL_MATERIAS_CARGO, nullptr, 0, 2, sizeof(Db_QuestionMateriaRow),
                      db_materia_row, "matérias", &rows, &out->materia_count)) {
        return false;
    }
    out->materias = rows;
    Db_StockRow *stock = nullptr;
    u32 stock_count = 0;
    if (!db_load_rows(ld, DB_SQL_ACERVO, nullptr, 0, 15, sizeof(Db_StockRow), db_stock_row,
                      "acervo", (void **) &stock, &stock_count)) {
        return false;
    }
    Db_StockMateriaRow *totals = nullptr;
    u32 totals_count = 0;
    if (!db_load_rows(ld, DB_SQL_ACERVO_MATERIA, nullptr, 0, 12, sizeof(Db_StockMateriaRow),
                      db_stock_materia_row, "acervo por matéria", (void **) &totals,
                      &totals_count)) {
        return false;
    }
    // Cada grupo cai na matéria dele; as linhas vêm agrupadas por matéria, na ordem do edital.
    u32 at = 0;
    for (u32 m = 0; m < out->materia_count; m++) {
        Db_QuestionMateriaRow *materia = &out->materias[m];
        u32 first = at;
        while (at < stock_count && str8_equal(stock[at].materia, materia->materia)) {
            at++;
        }
        materia->topic_count = at - first;
        if (materia->topic_count > 0) {
            materia->topics = PUSH_ARRAY(ld->arena, Db_QuestionTopicRow, materia->topic_count);
        }
        for (u32 i = 0; i < materia->topic_count; i++) {
            Db_QuestionTopicRow *t = &materia->topics[i];
            *t = stock[first + i].topic;
        }
        for (u32 i = 0; i < totals_count; i++) { // a matéria: questões distintas (não a soma)
            if (str8_equal(totals[i].materia, materia->materia)) {
                Db_QuestionMateriaRow *t = &totals[i].totals;
                materia->total = t->total;
                materia->done = t->done;
                materia->graded = t->graded;
                materia->correct = t->correct;
                materia->essays = t->essays;
                memcpy(materia->origin_counts, t->origin_counts, sizeof materia->origin_counts);
            }
        }
    }
    return at == stock_count ||
           db_load_inconsistent(ld, "acervo"); // um grupo de matéria desconhecida
}

// Os totais da aba, as mesmas contas sobre v_questao (as questões validadas e vivas com o item
// principal no cargo em uso): por origem, as feitas, as certas na primeira tentativa e as erradas
// na última, prontas em resumo_principal; as marcadas (poucas), contadas aqui, a partir delas
// (CROSS JOIN fixa a ordem: sem estatísticas, o planejador começava pelas questões, todas).
// As discursivas somam no total, nas origens, nas feitas e nas certas, e trazem as avaliadas e as
// longas (DB_SQL_DISC_ACERVO); as erradas para rever e as marcadas são as das objetivas (as que o
// resolver abre).
static const char DB_SQL_TOTAIS[] = DB_SQL_DISC_ACERVO
    "SELECT o.total + d.total, o.r + d.r, o.a + d.a, o.g + d.g, o.u + d.u, "
    "o.feitas + d.feitas, o.certas + d.certas, o.erradas, o.marcadas, "
    "o.feitas + d.avaliadas, d.longas, d.corrigidas, d.milesimos FROM ("
    "SELECT coalesce(sum(x.questoes), 0) AS total, "
    "coalesce(sum(x.questoes) FILTER (WHERE x.origem = 'real'), 0) AS r, "
    "coalesce(sum(x.questoes) FILTER (WHERE x.origem = 'adaptada'), 0) AS a, "
    "coalesce(sum(x.questoes) FILTER (WHERE x.origem = 'gerada'), 0) AS g, "
    "coalesce(sum(x.questoes) FILTER (WHERE x.origem = 'usuario'), 0) AS u, "
    "coalesce(sum(x.feitas), 0) AS feitas, coalesce(sum(x.primeiras_certas), 0) AS certas, "
    "coalesce(sum(x.erradas), 0) AS erradas, "
    "(SELECT count(*) FROM questao_marcada AS mk "
    "CROSS JOIN questao AS q ON q.chave = mk.questao AND q.estado = 'validada' "
    "AND q.excluido_em IS NULL "
    "JOIN questao_item AS p ON p.questao = mk.questao AND p.principal "
    "JOIN item_arvore AS pt ON pt.item = p.item AND pt.cargo = (SELECT cargo FROM v_escopo)) "
    "AS marcadas FROM resumo_principal AS x "
    "JOIN item_arvore AS t ON t.item = x.item AND t.cargo = (SELECT cargo FROM v_escopo)) AS o, "
    "(SELECT " DB_SQL_DISC_COLUNAS " FROM dl) AS d";

static bool db_questions_load_totals(Db_Load *ld, Db_QuestionsHome *out)
{
    sqlite3_stmt *stmt = db_prepare(ld->conn, ld->temp, DB_SQL_TOTAIS, ld->context, &ld->message);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_load_fail_sqlite(ld, rc == SQLITE_DONE ? SQLITE_ERROR : rc);
    } else {
        ok = db_col_u32(stmt, 0, &out->stock_total) && db_col_u32(stmt, 1, &out->stock_origin[0]) &&
             db_col_u32(stmt, 2, &out->stock_origin[1]) &&
             db_col_u32(stmt, 3, &out->stock_origin[2]) &&
             db_col_u32(stmt, 4, &out->stock_origin[3]) && db_col_u32(stmt, 5, &out->done) &&
             db_col_u32(stmt, 6, &out->correct) && db_col_u32(stmt, 7, &out->wrong_to_review) &&
             db_col_u32(stmt, 8, &out->marked_count) &&
             db_stock_counts(stmt, 9, &out->graded, &out->essays) && out->correct <= out->graded &&
             out->graded <= out->done && out->done <= out->stock_total &&
             out->essays.total <= out->stock_total;
        if (!ok) {
            db_load_inconsistent(ld, "totais");
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}

bool db_load_questions_home(Db *db, Arena *arena, Str8 today, Db_QuestionsHome *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_QuestionsHome) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler as questões do banco", error);
    bool has = false;
    ok = ok && db_load_has_cargo(&ld, &has);
    if (ok && !has) {
        ld.silent = true;
        return db_load_end(&ld, false);
    }
    bool valid = false;
    ok = ok && db_is_valid_time(db->conn, ld.temp, today, false, ld.context, &valid, &ld.message);
    if (ok && !valid) {
        ok = db_fail(ld.temp, &ld.message, "%s: \"%.*s\" não é um dia (AAAA-MM-DD)", ld.context,
                     (int) db_excerpt(today).len, (const char *) db_excerpt(today).data);
    }
    Db_QuestionOrigin *origins = nullptr;
    u32 origin_count = 0;
    ok = ok && db_load_rows(&ld, DB_SQL_ORIGENS, nullptr, 0, 2, sizeof(Db_QuestionOrigin),
                            db_origin_row, "origens", (void **) &origins, &origin_count);
    if (ok && origin_count != DB_QUESTION_ORIGINS) {
        ok = db_load_inconsistent(&ld, "origens");
    }
    for (u32 i = 0; ok && i < origin_count; i++) {
        out->origins[i] = origins[i];
    }
    ok = ok &&
         db_load_rows(&ld, DB_SQL_BATERIAS_HOJE, &today, 1, DB_BATTERY_COLUMNS,
                      sizeof(Db_BatterySummary), db_battery_row, "baterias", (void **) &out->today,
                      &out->today_count) &&
         db_questions_load_stock(&ld, out) && db_questions_load_totals(&ld, out) &&
         db_load_rows(&ld, DB_SQL_BATERIAS_HISTORICO, &today, 1, DB_BATTERY_COLUMNS,
                      sizeof(Db_BatterySummary), db_battery_row, "baterias",
                      (void **) &out->history, &out->history_count);
    if (!ok) {
        *out = (Db_QuestionsHome) {};
    }
    return db_load_end(&ld, ok);
}

// ---- Uma bateria aberta -----------------------------------------------------------------------

// As questões da bateria ?1 em ordem, cada uma com a primeira tentativa dela nesta bateria.
static const char DB_SQL_BATERIA_QUESTOES[] =
    "WITH at AS (SELECT t.*, row_number() OVER (PARTITION BY t.questao ORDER BY t.id) AS rn "
    "FROM tentativa AS t WHERE t.bateria = ?1) "
    "SELECT " DB_SQL_QUESTAO_COLUNAS ", " DB_SQL_TENTATIVA_COLUNAS ", count(*) OVER () "
    "FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao " DB_SQL_QUESTAO_JUNCOES
    "LEFT JOIN at ON at.questao = q.chave AND at.rn = 1 WHERE bq.bateria = ?1 ORDER BY bq.ordem";

bool db_load_battery(Db *db, Arena *arena, Str8 key, Db_Battery *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_Battery) {};
    Db_Load ld;
    bool found = false;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler a bateria", error);
    ok = ok && key.len <= DB_MAX_KEY_BYTES &&
         db_battery_load_summary(&ld, key, &out->summary, &found);
    if (ok && !found) {
        Str8 shown = db_excerpt(key);
        ok = db_fail(ld.temp, &ld.message, "%s: a bateria \"%.*s\" não existe ou foi excluída",
                     ld.context, (int) shown.len, (const char *) shown.data);
    }
    ok = ok &&
         db_load_rows(&ld, DB_SQL_BATERIA_QUESTOES, &key, 1, 30 + DB_ATTEMPT_COLUMNS,
                      sizeof(Db_Question), db_question_row_open, "questões da bateria",
                      (void **) &out->questions, &out->question_count) &&
         db_question_load_alternatives(&ld, out->questions, out->question_count, true) &&
         db_question_load_images(&ld, out->questions, out->question_count);
    if (ok && out->question_count != out->summary.total) {
        ok = db_load_inconsistent(&ld, "questões da bateria");
    }
    if (!ok) {
        *out = (Db_Battery) {};
    }
    return db_load_end(&ld, ok);
}

// As questões validadas do item ?1 e abaixo dele (ligadas a ele ou a um item do ramo), com a última
// tentativa de cada uma.
static const char DB_SQL_QUESTOES_DO_ITEM[] =
    "SELECT " DB_SQL_QUESTAO_COLUNAS ", " DB_SQL_TENTATIVA_COLUNAS ", count(*) OVER () "
    "FROM questao AS q " DB_SQL_QUESTAO_JUNCOES
    "LEFT JOIN tentativa AS at ON at.questao = q.chave AND at.numero = "
    "(SELECT max(x.numero) FROM tentativa AS x WHERE x.questao = q.chave) "
    "WHERE q.estado = 'validada' AND q.excluido_em IS NULL AND loc.materia IS NOT NULL "
    "AND q.chave IN (SELECT qi.questao FROM item_ancestral AS a "
    "JOIN questao_item AS qi ON qi.item = a.item WHERE a.ancestral = ?1) "
    "ORDER BY loc.pos, q.chave";

bool db_load_questions_of_item(Db *db, Arena *arena, Str8 item, Db_QuestionList *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_QuestionList) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler as questões do item", error);
    ok = ok && item.len <= DB_MAX_KEY_BYTES &&
         db_load_rows(&ld, DB_SQL_QUESTOES_DO_ITEM, &item, 1, 30 + DB_ATTEMPT_COLUMNS,
                      sizeof(Db_Question), db_question_row_open, "questões do item",
                      (void **) &out->questions, &out->count) &&
         db_question_load_alternatives(&ld, out->questions, out->count, true) &&
         db_question_load_images(&ld, out->questions, out->count);
    if (!ok) {
        *out = (Db_QuestionList) {};
    }
    return db_load_end(&ld, ok);
}

// ---- O que o dono grava ao resolver ------------------------------------------------------------

// A mensagem de "a questão não serve" (não existe, está suspensa...), sem tocar no banco.
static bool db_fail_question(Arena *arena, const char *context, Str8 key, const char *reason,
                             Str8 *error)
{
    Str8 shown = db_excerpt(key);
    return db_fail(arena, error, "%s: a questão \"%.*s\" %s", context, (int) shown.len,
                   (const char *) shown.data, reason);
}

static const char DB_SQL_QUESTAO_PARA_RESPONDER[] =
    "SELECT q.formato, q.versao, v.gabarito, q.estado, q.excluido_em IS NOT NULL, "
    "(SELECT count(*) FROM alternativa WHERE questao = q.chave), "
    "(SELECT coalesce(max(numero), 0) + 1 FROM tentativa WHERE questao = q.chave) "
    "FROM questao AS q JOIN questao_versao AS v ON v.questao = q.chave AND v.versao = q.versao "
    "WHERE q.chave = ?1";

bool db_add_attempt(Db *db, Arena *arena, const Db_AttemptNew *in, Db_Attempt *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && in != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (out != nullptr) {
        *out = (Db_Attempt) {};
    }
    const char *context = "erro ao gravar a resposta";
    Str8 question = in->question;
    Str8 answer = in->answer;
    Str8 battery = in->battery;
    Str8 now = in->now;
    Str8 perceived = in->perceived;
    i32 seconds = in->seconds;
    if (!db_check_now(db->conn, arena, now, context, error)) {
        return false;
    }
    if (seconds < 0 || seconds > DB_ATTEMPT_MAX_SECONDS) {
        return db_fail(arena, error, "%s: o tempo de %d s está fora da faixa (0 a %d)", context,
                       seconds, DB_ATTEMPT_MAX_SECONDS);
    }
    if (question.len > DB_MAX_KEY_BYTES || battery.len > DB_MAX_KEY_BYTES ||
        answer.len > DB_MAX_KEY_BYTES) {
        return db_fail(arena, error, "%s: chave grande demais", context);
    }
    if (in->version < 0) {
        return db_fail(arena, error, "%s: a versão %d não existe", context, in->version);
    }
    if (perceived.len > 0 && !str8_equal(perceived, S8("facil")) &&
        !str8_equal(perceived, S8("media")) && !str8_equal(perceived, S8("dificil"))) {
        Str8 shown = db_excerpt(perceived);
        return db_fail(arena, error,
                       "%s: \"%.*s\" não é uma dificuldade (use facil, media ou dificil)", context,
                       (int) shown.len, (const char *) shown.data);
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool ok = false;
    bool correct = false;
    i32 version = 0;
    i32 number = 0;
    sqlite3_stmt *stmt = db_prepare(db->conn, arena, DB_SQL_QUESTAO_PARA_RESPONDER, context, error);
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, question);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            db_fail_question(arena, context, question, "não existe", error);
        } else if (rc != SQLITE_ROW) {
            db_fail_sqlite(db->conn, arena, rc, context, error);
        } else {
            Str8 format = db_column_view(stmt, 0);
            Str8 key_answer = db_column_view(stmt, 2);
            Str8 state = db_column_view(stmt, 3);
            i64 letters = sqlite3_column_int64(stmt, 5);
            version = sqlite3_column_int(stmt, 1);
            number = sqlite3_column_int(stmt, 6);
            bool valid_answer =
                str8_equal(format, S8("certo_errado"))
                    ? (str8_equal(answer, S8("certo")) || str8_equal(answer, S8("errado")))
                    : (answer.len == 1 && answer.data[0] >= 'A' && answer.data[0] < 'A' + letters);
            if (sqlite3_column_int(stmt, 4) != 0) {
                db_fail_question(arena, context, question, "foi excluída", error);
            } else if (!str8_equal(state, S8("validada"))) {
                db_fail_question(arena, context, question,
                                 str8_equal(state, S8("candidata"))
                                     ? "ainda é candidata, não validada"
                                 : str8_equal(state, S8("suspensa")) ? "está suspensa"
                                                                     : "foi anulada",
                                 error);
            } else if (in->version > 0 && in->version != version) {
                db_fail(arena, error,
                        "%s: a questão mudou desde que foi aberta (era a versão %d, agora é a %d); "
                        "abra de novo para responder",
                        context, in->version, version);
            } else if (!valid_answer) {
                Str8 shown = db_excerpt(answer);
                db_fail(arena, error, "%s: \"%.*s\" não é uma resposta desta questão (%s)", context,
                        (int) shown.len, (const char *) shown.data,
                        str8_equal(format, S8("certo_errado")) ? "certo ou errado"
                                                               : "uma das alternativas");
            } else {
                correct = str8_equal(answer, key_answer);
                ok = true;
            }
        }
        sqlite3_finalize(stmt);
    }
    if (ok && battery.len > 0) {
        stmt = db_prepare(
            db->conn, arena,
            "SELECT 1 FROM bateria AS b JOIN bateria_questao AS bq ON bq.bateria = b.chave "
            "WHERE b.chave = ?1 AND bq.questao = ?2 AND b.excluido_em IS NULL",
            context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, battery);
            db_bind_text(stmt, 2, question);
            int rc = sqlite3_step(stmt);
            if (rc == SQLITE_DONE) {
                Str8 shown = db_excerpt(battery);
                ok = db_fail(arena, error,
                             "%s: a questão não está na bateria \"%.*s\" (ou ela não existe)",
                             context, (int) shown.len, (const char *) shown.data);
            } else if (rc != SQLITE_ROW) {
                ok = db_fail_sqlite(db->conn, arena, rc, context, error);
            }
            sqlite3_finalize(stmt);
        }
    }
    i64 id = 0;
    if (ok) {
        stmt = db_prepare(
            db->conn, arena,
            "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, "
            "dificuldade, contexto, bateria, respondida_em) VALUES (?1, ?2, ?3, ?4, ?5, ?6, "
            "nullif(?9, ''), 'treino', nullif(?7, ''), ?8)",
            context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, question);
            db_bind_i64(stmt, 2, version);
            db_bind_i64(stmt, 3, number);
            db_bind_text(stmt, 4, answer);
            db_bind_i64(stmt, 5, correct ? 1 : 0);
            db_bind_i64(stmt, 6, seconds);
            db_bind_text(stmt, 7, battery);
            db_bind_text(stmt, 8, now);
            db_bind_text(stmt, 9, perceived);
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
            id = sqlite3_last_insert_rowid(db->conn);
        }
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    if (!db_commit(db->conn, arena, context, error)) {
        return false;
    }
    if (out != nullptr) {
        *out = (Db_Attempt) {
            .id = id,
            .question = str8_copy(arena, question),
            .version = version,
            .number = number,
            .answer = str8_copy(arena, answer),
            .correct = correct,
            .seconds = seconds,
            .context = S8("treino"),
            .battery = str8_copy(arena, battery),
            .perceived = str8_copy(arena, perceived),
            .at = str8_copy(arena, now),
        };
    }
    return true;
}

bool db_set_attempt_difficulty(Db *db, Arena *arena, i64 id, Str8 perceived, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a dificuldade percebida";
    if (perceived.len > 0 && !str8_equal(perceived, S8("facil")) &&
        !str8_equal(perceived, S8("media")) && !str8_equal(perceived, S8("dificil"))) {
        Str8 shown = db_excerpt(perceived);
        return db_fail(arena, error,
                       "%s: \"%.*s\" não é uma dificuldade (use facil, media ou dificil)", context,
                       (int) shown.len, (const char *) shown.data);
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "UPDATE tentativa SET dificuldade = nullif(?2, '') WHERE id = ?1", context,
        error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, id);
    db_bind_text(stmt, 2, perceived);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && sqlite3_changes(db->conn) == 0) {
        ok = db_fail(arena, error, "%s: a tentativa %lld não existe", context, (long long) id);
    }
    return ok;
}

bool db_set_question_marked(Db *db, Arena *arena, Str8 question, bool marked, Str8 at, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao marcar a questão para revisão";
    if (question.len > DB_MAX_KEY_BYTES) {
        return db_fail(arena, error, "%s: chave grande demais", context);
    }
    if (marked && !db_check_now(db->conn, arena, at, context, error)) {
        return false;
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "SELECT 1 FROM questao WHERE chave = ?1 AND excluido_em IS NULL", context,
        error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, question);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok = db_fail_question(arena, context, question, "não existe ou foi excluída", error);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        }
        sqlite3_finalize(stmt);
    }
    if (ok) {
        stmt = db_prepare(
            db->conn, arena,
            marked ? "INSERT INTO questao_marcada (questao, marcada_em) VALUES (?1, ?2) "
                     "ON CONFLICT (questao) DO UPDATE SET marcada_em = excluded.marcada_em"
                   : "DELETE FROM questao_marcada WHERE questao = ?1",
            context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, question);
            if (marked) {
                db_bind_text(stmt, 2, at);
            }
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
        }
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

// ---- O fim da bateria --------------------------------------------------------------------------

// As questões da bateria ?1 com a primeira tentativa de cada uma: a ordem, o começo do enunciado,
// o tópico, o que o dono marcou, o gabarito da versão que ele viu, o tempo, a dificuldade percebida
// e a marcação.
static const char DB_SQL_BATERIA_RESPOSTAS[] =
    "WITH at AS (SELECT t.*, row_number() OVER (PARTITION BY t.questao ORDER BY t.id) AS rn "
    "FROM tentativa AS t WHERE t.bateria = ?1) "
    "SELECT bq.ordem, q.chave, substr(q.enunciado, 1, 160), coalesce(loc.rotulo, ''), "
    "at.id IS NOT NULL, at.certa, at.resposta, coalesce(v.gabarito, q.gabarito), at.segundos, "
    "at.dificuldade, mk.questao IS NOT NULL, count(*) OVER () "
    "FROM bateria_questao AS bq JOIN questao AS q ON q.chave = bq.questao "
    "LEFT JOIN questao_item AS lp ON lp.questao = q.chave AND lp.principal "
    "AND q.excluido_em IS NULL "
    "LEFT JOIN item_arvore AS loc ON loc.item = lp.item AND loc.cargo = (SELECT cargo FROM "
    "v_escopo) "
    "LEFT JOIN at ON at.questao = q.chave AND at.rn = 1 "
    "LEFT JOIN questao_versao AS v ON v.questao = q.chave AND v.versao = at.versao "
    "LEFT JOIN questao_marcada AS mk ON mk.questao = q.chave "
    "WHERE bq.bateria = ?1 ORDER BY bq.ordem";

static bool db_battery_answer_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_BatteryAnswer *a = row;
    bool ok = db_col_u32(stmt, 0, &a->ordinal) && db_column_utf8(stmt, 1, arena, &a->question) &&
              db_column_utf8(stmt, 2, arena, &a->excerpt) &&
              db_col_line(stmt, 3, arena, &a->topic_label) &&
              db_column_utf8(stmt, 6, arena, &a->answer) &&
              db_column_utf8(stmt, 7, arena, &a->key_answer) &&
              db_column_utf8(stmt, 9, arena, &a->perceived) && a->question.len > 0 &&
              a->key_answer.len > 0;
    i32 seconds = 0;
    ok = ok && db_col_i32(stmt, 8, &seconds) && seconds >= 0;
    a->seconds = seconds;
    a->answered = sqlite3_column_int(stmt, 4) != 0;
    a->correct = a->answered && sqlite3_column_int(stmt, 5) != 0;
    a->marked = sqlite3_column_int(stmt, 10) != 0;
    return ok && (a->answered == (a->answer.len > 0));
}

// Os tópicos (item principal) das questões da bateria ?1, na ordem do edital, com o acerto nela e
// nas primeiras tentativas de outras questões do mesmo tópico, anteriores a esta bateria (`antes`:
// a partir das questões validadas e vivas de cada tópico, como em v_questao_local, com a primeira
// tentativa de cada uma em resumo_questao; uma passada para os tópicos todos, sem varrer as
// tentativas do banco; CROSS JOIN fixa a ordem: a primeira tentativa, que poucas têm antes da
// bateria, antes da linha da questão).
static const char DB_SQL_BATERIA_TOPICOS[] =
    "WITH at AS (SELECT t.questao, t.certa, row_number() OVER (PARTITION BY t.questao "
    "ORDER BY t.id) AS rn FROM tentativa AS t WHERE t.bateria = ?1), "
    "ini AS (SELECT coalesce(min(respondida_em), '9999-12-31 00:00:00') AS em FROM tentativa "
    "WHERE bateria = ?1), "
    "topico AS (SELECT loc.principal, loc.rotulo, loc.pos, bq.questao FROM bateria_questao AS bq "
    "JOIN v_questao_local AS loc ON loc.chave = bq.questao WHERE bq.bateria = ?1), "
    "antes AS (SELECT p2.item AS principal, count(*) AS n, sum(r.primeira_certa) AS certas "
    "FROM (SELECT DISTINCT principal FROM topico) AS tp "
    "JOIN questao_item AS p2 ON p2.item = tp.principal AND p2.principal "
    "CROSS JOIN resumo_questao AS r ON r.questao = p2.questao "
    "AND r.primeira_em < (SELECT em FROM ini) "
    "CROSS JOIN questao AS q2 ON q2.chave = p2.questao AND q2.estado = 'validada' "
    "AND q2.excluido_em IS NULL "
    "WHERE p2.questao NOT IN (SELECT questao FROM bateria_questao WHERE bateria = ?1) "
    "GROUP BY p2.item) "
    "SELECT loc.principal, loc.rotulo, count(*), coalesce(sum(at.certa), 0), "
    "coalesce(antes.n, 0), coalesce(antes.certas, 0), count(*) OVER () "
    "FROM topico AS loc LEFT JOIN at ON at.questao = loc.questao AND at.rn = 1 "
    "LEFT JOIN antes ON antes.principal = loc.principal "
    "GROUP BY loc.principal ORDER BY min(loc.pos)";

static bool db_battery_topic_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_BatteryTopicResult *t = row;
    return db_column_utf8(stmt, 0, arena, &t->item) && db_col_line(stmt, 1, arena, &t->label) &&
           db_col_u32(stmt, 2, &t->total) && db_col_u32(stmt, 3, &t->correct) &&
           db_col_u32(stmt, 4, &t->before_total) && db_col_u32(stmt, 5, &t->before_correct) &&
           t->item.len > 0 && t->correct <= t->total && t->before_correct <= t->before_total;
}

bool db_load_battery_result(Db *db, Arena *arena, Str8 key, Db_BatteryResult *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_BatteryResult) {};
    Db_Load ld;
    bool found = false;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler o resumo da bateria", error);
    ok = ok && key.len <= DB_MAX_KEY_BYTES &&
         db_battery_load_summary(&ld, key, &out->summary, &found);
    if (ok && !found) {
        Str8 shown = db_excerpt(key);
        ok = db_fail(ld.temp, &ld.message, "%s: a bateria \"%.*s\" não existe ou foi excluída",
                     ld.context, (int) shown.len, (const char *) shown.data);
    }
    ok = ok &&
         db_load_rows(&ld, DB_SQL_BATERIA_RESPOSTAS, &key, 1, 11, sizeof(Db_BatteryAnswer),
                      db_battery_answer_row, "respostas da bateria", (void **) &out->answers,
                      &out->answer_count) &&
         db_load_rows(&ld, DB_SQL_BATERIA_TOPICOS, &key, 1, 6, sizeof(Db_BatteryTopicResult),
                      db_battery_topic_row, "tópicos da bateria", (void **) &out->topics,
                      &out->topic_count);
    if (ok && out->answer_count != out->summary.total) {
        ok = db_load_inconsistent(&ld, "respostas da bateria");
    }
    if (ok) {
        u32 streak = 0;
        i64 seconds_sum = 0;
        for (u32 i = 0; i < out->answer_count; i++) {
            const Db_BatteryAnswer *a = &out->answers[i];
            out->marked += a->marked ? 1u : 0u;
            if (!a->answered) {
                out->unanswered++;
                streak = 0;
                continue;
            }
            out->answered++;
            seconds_sum += a->seconds;
            if (a->correct) {
                out->correct++;
                streak++;
                out->best_streak = MAX(out->best_streak, streak);
            } else {
                out->wrong++;
                streak = 0;
            }
            if (str8_equal(a->perceived, S8("facil"))) {
                out->perceived_counts[0]++;
            } else if (str8_equal(a->perceived, S8("media"))) {
                out->perceived_counts[1]++;
            } else if (str8_equal(a->perceived, S8("dificil"))) {
                out->perceived_counts[2]++;
            } else {
                out->perceived_unset++;
            }
        }
        out->seconds = seconds_sum;
        out->seconds_average = out->answered > 0 ? (i32) (seconds_sum / out->answered) : 0;
    } else {
        *out = (Db_BatteryResult) {};
    }
    return db_load_end(&ld, ok);
}
