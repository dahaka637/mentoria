// db_simulado.c — os simulados (ver a seção "Simulados" de db.h): a lista da aba, a sessão
// (iniciar, retomar, responder, entregar) e a leitura do resultado e da correção.
//
// A regra que atravessa tudo: uma sessão aberta não deixa ver a correção. As leituras de sessão
// aberta nem trazem o gabarito nem as explicações do banco; as respostas ficam em simulado_resposta
// sem "certa"; a nota, as tentativas e a correção nascem na entrega (db_simulado_deliver), numa só
// transação. A nota é acertos × valor da matéria (gravado no simulado, na importação), sem
// penalidade, versão DB_SIMULADO_CALC_VERSION; a sessão guarda a nota, o máximo e o mínimo da
// época, então uma regra nova (ou um edital reimportado) não reescreve o passado.

// As discursivas da prova (migração 43), em db_discursiva.c.
static bool db_simulado_load_essays(Db_Load *ld, const Str8 *arg, bool open,
                                    Db_SimuladoSession *out);
static bool db_simulado_deliver_essays(Db *db, Arena *arena, i64 session, Str8 now,
                                       const char *context, Str8 *error);

// ---- A lista -----------------------------------------------------------------------------------

static const char DB_SQL_SIMULADOS_PROXIMOS[] =
    "SELECT chave, titulo, prevista_em, duracao_min, questoes, maximo_centesimos, "
    "coalesce(minimo_centesimos, -1), completo, coalesce(sessao_aberta, 0), entregues, "
    "count(*) OVER () FROM v_simulado WHERE entregues = 0 "
    "ORDER BY prevista_em IS NULL, prevista_em, chave";

static bool db_simulado_summary_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_SimuladoSummary *s = row;
    i32 minutes = 0;
    i32 max_cents = 0;
    i32 min_cents = 0;
    bool ok = db_col_line(stmt, 0, arena, &s->key) && db_col_line(stmt, 1, arena, &s->title) &&
              db_column_utf8(stmt, 2, arena, &s->planned_on) && db_col_i32(stmt, 3, &minutes) &&
              db_col_u32(stmt, 4, &s->question_count) && db_col_i32(stmt, 5, &max_cents) &&
              db_col_i32(stmt, 6, &min_cents) && db_col_i64(stmt, 8, &s->open_session) &&
              db_col_u32(stmt, 9, &s->delivered_count) && s->key.len > 0 && s->title.len > 0 &&
              minutes > 0 && s->question_count > 0 && min_cents >= -1;
    s->duration_minutes = minutes;
    s->max_cents = max_cents;
    s->min_cents = min_cents;
    s->complete = sqlite3_column_int(stmt, 7) != 0;
    return ok;
}

// As colunas de Db_SimuladoRun (0 a 15), de v_simulado_sessao.
#define DB_SQL_SIMULADO_RUN_COLUNAS                                                             \
    "sessao, simulado, titulo, iniciada_em, entregue_em, entregue_por, nota_centesimos, "       \
    "maximo_centesimos, coalesce(minimo_centesimos, -1), coalesce(passou_minimo, 0), acertos, " \
    "erros, brancas, questoes, segundos, discursivas_aguardando"

static bool db_simulado_run_read(sqlite3_stmt *stmt, Arena *arena, Db_SimuladoRun *r)
{
    i32 score = 0;
    i32 max_cents = 0;
    i32 min_cents = 0;
    bool ok = db_col_i64(stmt, 0, &r->session) && db_col_line(stmt, 1, arena, &r->simulado) &&
              db_col_line(stmt, 2, arena, &r->title) &&
              db_column_utf8(stmt, 3, arena, &r->started_at) &&
              db_column_utf8(stmt, 4, arena, &r->delivered_at) &&
              db_column_utf8(stmt, 5, arena, &r->delivered_by) && db_col_i32(stmt, 6, &score) &&
              db_col_i32(stmt, 7, &max_cents) && db_col_i32(stmt, 8, &min_cents) &&
              db_col_u32(stmt, 10, &r->correct) && db_col_u32(stmt, 11, &r->wrong) &&
              db_col_u32(stmt, 12, &r->blank) && db_col_u32(stmt, 13, &r->total) &&
              db_col_i64(stmt, 14, &r->seconds) && db_col_u32(stmt, 15, &r->essays_waiting) &&
              r->session > 0 && r->simulado.len > 0 && r->delivered_at.len > 0 && score >= 0 &&
              score <= max_cents && min_cents >= -1 && r->correct + r->wrong + r->blank == r->total;
    r->score_cents = score;
    r->max_cents = max_cents;
    r->min_cents = min_cents;
    r->approved = sqlite3_column_int(stmt, 9) != 0;
    return ok;
}

static bool db_simulado_run_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    return db_simulado_run_read(stmt, arena, row);
}

// As sessões entregues dos simulados do cargo ativo, da mais recente.
static const char DB_SQL_SIMULADOS_HISTORICO[] =
    "SELECT " DB_SQL_SIMULADO_RUN_COLUNAS ", count(*) OVER () FROM v_simulado_sessao "
    "WHERE simulado IN (SELECT chave FROM simulado "
    "WHERE cargo = (SELECT cargo FROM v_escopo)) "
    "ORDER BY entregue_em DESC, sessao DESC";

bool db_load_simulados(Db *db, Arena *arena, Db_SimuladoList *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_SimuladoList) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler os simulados do banco", error);
    bool has = false;
    ok = ok && db_load_has_cargo(&ld, &has);
    if (ok && !has) {
        ld.silent = true;
        return db_load_end(&ld, false);
    }
    ok = ok &&
         db_load_rows(&ld, DB_SQL_SIMULADOS_PROXIMOS, nullptr, 0, 10, sizeof(Db_SimuladoSummary),
                      db_simulado_summary_row, "simulados", (void **) &out->upcoming,
                      &out->upcoming_count) &&
         db_load_rows(&ld, DB_SQL_SIMULADOS_HISTORICO, nullptr, 0, 16, sizeof(Db_SimuladoRun),
                      db_simulado_run_row, "sessões de simulado", (void **) &out->history,
                      &out->history_count);
    if (!ok) {
        *out = (Db_SimuladoList) {};
    }
    return db_load_end(&ld, ok);
}

// ---- Ler uma sessão ----------------------------------------------------------------------------

static const char DB_SQL_SESSAO[] =
    "SELECT ss.id, ss.simulado, s.titulo, ss.iniciada_em, ss.limite_em, s.duracao_min, "
    "ss.entregue_em, ss.entregue_por, ss.pausada_em FROM simulado_sessao AS ss "
    "JOIN simulado AS s ON s.chave = ss.simulado WHERE ss.id = ?1";

static bool db_simulado_session_head(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_SimuladoSession *s = row;
    i32 minutes = 0;
    bool ok = db_col_i64(stmt, 0, &s->id) && db_col_line(stmt, 1, arena, &s->simulado) &&
              db_col_line(stmt, 2, arena, &s->title) &&
              db_column_utf8(stmt, 3, arena, &s->started_at) &&
              db_column_utf8(stmt, 4, arena, &s->deadline) && db_col_i32(stmt, 5, &minutes) &&
              db_column_utf8(stmt, 6, arena, &s->delivered_at) &&
              db_column_utf8(stmt, 7, arena, &s->delivered_by) &&
              db_column_utf8(stmt, 8, arena, &s->paused_at) && s->id > 0 && minutes > 0 &&
              s->started_at.len > 0;
    s->duration_minutes = minutes;
    s->open = s->delivered_at.len == 0;
    return ok;
}

// As questões da sessão ?1 na ordem da prova, com o que está marcado. Em sessão aberta o leitor
// ignora o gabarito e a explicação (a correção só existe depois da entrega).
static const char DB_SQL_SESSAO_ITENS[] =
    "SELECT " DB_SQL_QUESTAO_COLUNAS ", sq.ordem, sq.valor_centesimos, r.resposta, "
    "coalesce(r.marcada, 0), coalesce(r.segundos, 0), t.certa, r.dificuldade, count(*) OVER () "
    "FROM simulado_sessao AS ss JOIN simulado_questao AS sq ON sq.simulado = ss.simulado "
    "JOIN questao AS q ON q.chave = sq.questao " DB_SQL_QUESTAO_JUNCOES
    "LEFT JOIN simulado_resposta AS r ON r.sessao = ss.id AND r.questao = q.chave "
    "LEFT JOIN tentativa AS t ON t.sessao = ss.id AND t.questao = q.chave "
    "WHERE ss.id = ?1 ORDER BY sq.ordem";

static bool db_simulado_item_read(sqlite3_stmt *stmt, Arena *arena, Db_SimuladoItem *item,
                                  bool secret)
{
    i32 value = 0;
    i32 seconds = 0;
    bool ok = db_question_read(stmt, arena, &item->question, -1, secret) &&
              db_col_u32(stmt, 30, &item->ordinal) && db_col_i32(stmt, 31, &value) &&
              db_column_utf8(stmt, 32, arena, &item->answer) && db_col_i32(stmt, 34, &seconds) &&
              db_column_utf8(stmt, 36, arena, &item->perceived) && item->ordinal >= 1 &&
              value >= 1 && seconds >= 0;
    item->value_cents = value;
    item->seconds = seconds;
    item->flagged = sqlite3_column_int(stmt, 33) != 0;
    item->correct = !secret && sqlite3_column_type(stmt, 35) != SQLITE_NULL &&
                    sqlite3_column_int(stmt, 35) != 0;
    return ok;
}

static bool db_simulado_item_row_open(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    return db_simulado_item_read(stmt, arena, row, true);
}

static bool db_simulado_item_row_review(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    return db_simulado_item_read(stmt, arena, row, false);
}

// Lê a sessão `id`; `want_open` diz qual das duas leituras é (aberta, sem correção; ou entregue,
// com ela) e a outra é recusada.
static bool db_simulado_load_session(Db_Load *ld, i64 id, bool want_open, Db_SimuladoSession *out)
{
    Str8 arg = str8_fmt(ld->temp, "%lld", (long long) id);
    bool found = false;
    if (!db_load_one(ld, DB_SQL_SESSAO, &arg, 1, db_simulado_session_head, "sessão de simulado",
                     out, &found)) {
        return false;
    }
    if (!found) {
        return db_fail(ld->temp, &ld->message, "%s: a sessão %lld não existe", ld->context,
                       (long long) id);
    }
    if (out->open != want_open) {
        return db_fail(ld->temp, &ld->message,
                       want_open ? "%s: a sessão %lld já foi entregue (a correção está em "
                                   "db_load_simulado_review)"
                                 : "%s: a sessão %lld ainda está aberta: a correção só abre "
                                   "depois da entrega",
                       ld->context, (long long) id);
    }
    if (!db_load_rows(ld, DB_SQL_SESSAO_ITENS, &arg, 1, 37, sizeof(Db_SimuladoItem),
                      want_open ? db_simulado_item_row_open : db_simulado_item_row_review,
                      "questões do simulado", (void **) &out->items, &out->item_count)) {
        return false;
    }
    // As questões vivem dentro dos itens; as alternativas precisam de um vetor de Db_Question.
    Db_Question *questions = PUSH_ARRAY(ld->temp, Db_Question, out->item_count);
    for (u32 i = 0; i < out->item_count; i++) {
        questions[i] = out->items[i].question;
    }
    if (!db_question_load_alternatives(ld, questions, out->item_count, !want_open) ||
        !db_question_load_images(ld, questions, out->item_count)) {
        return false;
    }
    for (u32 i = 0; i < out->item_count; i++) {
        out->items[i].question = questions[i];
    }
    return db_simulado_load_essays(ld, &arg, want_open, out);
}

bool db_load_simulado_session(Db *db, Arena *arena, i64 id, Db_SimuladoSession *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_SimuladoSession) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler a sessão do simulado", error) &&
              db_simulado_load_session(&ld, id, true, out);
    if (!ok) {
        *out = (Db_SimuladoSession) {};
    }
    return db_load_end(&ld, ok);
}

bool db_load_simulado_review(Db *db, Arena *arena, i64 session, Db_SimuladoSession *out,
                             Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_SimuladoSession) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler a correção do simulado", error) &&
              db_simulado_load_session(&ld, session, false, out);
    if (!ok) {
        *out = (Db_SimuladoSession) {};
    }
    return db_load_end(&ld, ok);
}

// ---- Iniciar, responder, entregar ---------------------------------------------------------------

bool db_simulado_start(Db *db, Arena *arena, Str8 key, Str8 now, Db_SimuladoSession *out,
                       Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_SimuladoSession) {};
    const char *context = "erro ao iniciar o simulado";
    if (key.len > DB_MAX_KEY_BYTES) {
        return db_fail(arena, error, "%s: chave grande demais", context);
    }
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "SELECT s.duracao_min, (SELECT count(*) FROM simulado_questao WHERE simulado = s.chave), "
        "(SELECT id FROM simulado_sessao WHERE simulado = s.chave AND entregue_em IS NULL), "
        "EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = s.chave "
        "AND entregue_em IS NOT NULL AND descartada_em IS NULL) "
        "FROM simulado AS s WHERE s.chave = ?1 AND s.excluido_em IS NULL "
        "AND s.cargo = (SELECT cargo FROM v_escopo)",
        context, error);
    bool ok = stmt != nullptr;
    i64 session = 0;
    i64 minutes = 0;
    if (ok) {
        db_bind_text(stmt, 1, key);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            Str8 shown = db_excerpt(key);
            ok = db_fail(arena, error,
                         "%s: o simulado \"%.*s\" não existe, foi excluído ou é de outro cargo",
                         context, (int) shown.len, (const char *) shown.data);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (sqlite3_column_int(stmt, 1) == 0) {
            ok = db_fail(arena, error, "%s: o simulado não tem questões", context);
        } else {
            minutes = sqlite3_column_int64(stmt, 0);
            session = sqlite3_column_int64(stmt, 2); // 0 = não há sessão aberta
            // Entregue e não resetado: o resultado é o que vale; outra sessão só depois do reset.
            if (session == 0 && sqlite3_column_int(stmt, 3) != 0) {
                ok = db_fail(arena, error,
                             "%s: ele já foi entregue; para fazer de novo, resete o resultado",
                             context);
            }
        }
        sqlite3_finalize(stmt);
    }
    if (ok && session == 0) {
        stmt = db_prepare(db->conn, arena,
                          "INSERT INTO simulado_sessao (simulado, iniciada_em, limite_em) "
                          "VALUES (?1, ?2, datetime(?2, '+' || ?3 || ' minutes'))",
                          context, error);
        ok = stmt != nullptr;
        if (ok) {
            Str8 minutes_text = str8_fmt(arena, "%lld", (long long) minutes);
            db_bind_text(stmt, 1, key);
            db_bind_text(stmt, 2, now);
            db_bind_text(stmt, 3, minutes_text);
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
            session = sqlite3_last_insert_rowid(db->conn);
        }
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    if (!db_commit(db->conn, arena, context, error)) {
        return false;
    }
    return db_load_simulado_session(db, arena, session, out, error);
}

// A sessão `id` (aberta) para gravar: a questão `question` é dela, com o formato, as letras e a
// versão atual; `limit` é o limite de tempo. Falha com a mensagem pronta.
static const char DB_SQL_SESSAO_RESPONDER[] =
    "SELECT ss.entregue_em, ss.limite_em, q.formato, q.versao, "
    "(SELECT count(*) FROM alternativa WHERE questao = q.chave) "
    "FROM simulado_sessao AS ss LEFT JOIN simulado_questao AS sq ON sq.simulado = ss.simulado "
    "AND sq.questao = ?2 LEFT JOIN questao AS q ON q.chave = sq.questao WHERE ss.id = ?1";

bool db_simulado_answer(Db *db, Arena *arena, i64 session, Str8 question, Str8 answer, bool flagged,
                        Str8 perceived, i32 seconds, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a resposta do simulado";
    if (perceived.len > 0 && !str8_equal(perceived, S8("facil")) &&
        !str8_equal(perceived, S8("media")) && !str8_equal(perceived, S8("dificil"))) {
        Str8 shown = db_excerpt(perceived);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma dificuldade (facil, media, dificil)",
                       context, (int) shown.len, (const char *) shown.data);
    }
    if (seconds < 0 || seconds > DB_ATTEMPT_MAX_SECONDS) {
        return db_fail(arena, error, "%s: o tempo de %d s está fora da faixa (0 a %d)", context,
                       seconds, DB_ATTEMPT_MAX_SECONDS);
    }
    if (question.len > DB_MAX_KEY_BYTES || answer.len > DB_MAX_KEY_BYTES) {
        return db_fail(arena, error, "%s: chave grande demais", context);
    }
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(db->conn, arena, DB_SQL_SESSAO_RESPONDER, context, error);
    bool ok = stmt != nullptr;
    i32 version = 0;
    if (ok) {
        db_bind_i64(stmt, 1, session);
        db_bind_text(stmt, 2, question);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok =
                db_fail(arena, error, "%s: a sessão %lld não existe", context, (long long) session);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            ok = db_fail(arena, error, "%s: a sessão %lld já foi entregue", context,
                         (long long) session);
        } else if (sqlite3_column_type(stmt, 2) == SQLITE_NULL) {
            Str8 shown = db_excerpt(question);
            ok = db_fail(arena, error, "%s: a questão \"%.*s\" não é deste simulado", context,
                         (int) shown.len, (const char *) shown.data);
        } else if (db_text_compare(now, db_column_view(stmt, 1)) > 0) {
            ok = db_fail(arena, error,
                         "%s: o tempo da sessão acabou (%.*s): entregue-a (db_simulado_deliver)",
                         context, (int) db_column_view(stmt, 1).len,
                         (const char *) db_column_view(stmt, 1).data);
        } else if (answer.len > 0) {
            bool letter_ok = answer.len == 1 && answer.data[0] >= 'A' &&
                             answer.data[0] < 'A' + sqlite3_column_int64(stmt, 4);
            bool tf_ok = str8_equal(answer, S8("certo")) || str8_equal(answer, S8("errado"));
            bool tf = str8_equal(db_column_view(stmt, 2), S8("certo_errado"));
            if (tf ? !tf_ok : !letter_ok) {
                Str8 shown = db_excerpt(answer);
                ok = db_fail(arena, error, "%s: \"%.*s\" não é uma resposta desta questão (%s)",
                             context, (int) shown.len, (const char *) shown.data,
                             tf ? "certo ou errado" : "uma das alternativas");
            }
        }
        if (ok) {
            version = sqlite3_column_int(stmt, 3);
        }
        sqlite3_finalize(stmt);
    }
    if (ok) {
        stmt =
            db_prepare(db->conn, arena,
                       "INSERT INTO simulado_resposta (sessao, questao, resposta, versao, marcada, "
                       "segundos, atualizada_em, dificuldade) "
                       "VALUES (?1, ?2, nullif(?3, ''), ?4, ?5, ?6, ?7, nullif(?8, '')) "
                       "ON CONFLICT (sessao, questao) DO UPDATE SET resposta = excluded.resposta, "
                       "versao = excluded.versao, marcada = excluded.marcada, "
                       "segundos = excluded.segundos, atualizada_em = excluded.atualizada_em, "
                       "dificuldade = excluded.dificuldade",
                       context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_i64(stmt, 1, session);
            db_bind_text(stmt, 2, question);
            db_bind_text(stmt, 3, answer);
            db_bind_i64(stmt, 4, version);
            db_bind_i64(stmt, 5, flagged ? 1 : 0);
            db_bind_i64(stmt, 6, seconds);
            db_bind_text(stmt, 7, now);
            db_bind_text(stmt, 8, perceived);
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

// A entrega, em instruções: as tentativas (uma por questão respondida, com a versão que o dono viu
// e o gabarito dessa versão) e a sessão congelada com a nota. ?1 sessão, ?2 instante, ?3 "tempo" ou
// "entrega".
static const char DB_SQL_ENTREGA_TENTATIVAS[] =
    "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, dificuldade, "
    "contexto, sessao, respondida_em) "
    "SELECT r.questao, r.versao, "
    "(SELECT coalesce(max(t.numero), 0) + 1 FROM tentativa AS t WHERE t.questao = r.questao), "
    "r.resposta, r.resposta = v.gabarito, r.segundos, r.dificuldade, 'simulado', r.sessao, "
    "r.atualizada_em "
    "FROM simulado_resposta AS r JOIN simulado_sessao AS ss ON ss.id = r.sessao "
    "JOIN simulado_questao AS sq ON sq.simulado = ss.simulado AND sq.questao = r.questao "
    "JOIN questao_versao AS v ON v.questao = r.questao AND v.versao = r.versao "
    "WHERE r.sessao = ?1 AND r.resposta IS NOT NULL ORDER BY sq.ordem";

static_assert(DB_SIMULADO_CALC_VERSION == 1, "DB_SQL_ENTREGA_SESSAO grava a versão 1 do cálculo");

static const char DB_SQL_ENTREGA_SESSAO[] =
    "UPDATE simulado_sessao SET entregue_em = ?2, entregue_por = ?3, "
    "acertos = (SELECT count(*) FROM tentativa WHERE sessao = ?1 AND certa = 1), "
    "erros = (SELECT count(*) FROM tentativa WHERE sessao = ?1 AND certa = 0), "
    "brancas = (SELECT count(*) FROM simulado_questao AS sq WHERE sq.simulado = "
    "simulado_sessao.simulado) "
    "- (SELECT count(*) FROM tentativa WHERE sessao = ?1), "
    "nota_centesimos = coalesce((SELECT sum(sq.valor_centesimos) FROM tentativa AS t "
    "JOIN simulado_questao AS sq ON sq.simulado = simulado_sessao.simulado AND sq.questao = "
    "t.questao "
    "WHERE t.sessao = ?1 AND t.certa = 1), 0), "
    "maximo_centesimos = (SELECT sum(valor_centesimos) FROM simulado_questao "
    "WHERE simulado = simulado_sessao.simulado) "
    "+ coalesce((SELECT sum(valor_centesimos) FROM simulado_discursiva "
    "WHERE simulado = simulado_sessao.simulado), 0), "
    "minimo_centesimos = (SELECT minimo_centesimos FROM simulado WHERE chave = "
    "simulado_sessao.simulado), "
    "versao_calculo = 1, "
    "segundos = max(0, CAST(round((julianday(min(?2, limite_em)) - julianday(iniciada_em)) * "
    "86400) "
    "AS INTEGER) - pausa_segundos) "
    "WHERE id = ?1";

// Retoma a sessão ?1 pausada em ?2: o limite avança o tempo da pausa, que se soma às pausas.
static const char DB_SQL_SESSAO_RETOMA[] =
    "UPDATE simulado_sessao SET "
    "limite_em = datetime(limite_em, printf('+%d seconds', max(0, CAST(round((julianday(?2) - "
    "julianday(pausada_em)) * 86400) AS INTEGER)))), "
    "pausa_segundos = pausa_segundos + max(0, CAST(round((julianday(?2) - julianday(pausada_em)) "
    "* 86400) AS INTEGER)), "
    "pausada_em = NULL "
    "WHERE id = ?1 AND entregue_em IS NULL AND pausada_em IS NOT NULL";

static const char DB_SQL_SESSAO_ENTREGA_ESTADO[] =
    "SELECT entregue_em, limite_em FROM simulado_sessao WHERE id = ?1";

static const char DB_SQL_RUN[] =
    "SELECT " DB_SQL_SIMULADO_RUN_COLUNAS " FROM v_simulado_sessao WHERE sessao = ?1";

bool db_simulado_deliver(Db *db, Arena *arena, i64 session, bool by_time, Str8 now,
                         Db_SimuladoRun *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (out != nullptr) {
        *out = (Db_SimuladoRun) {};
    }
    const char *context = "erro ao entregar o simulado";
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // A pausada volta a correr antes: a entrega pelo tempo e o tempo da prova contam sem a pausa.
    sqlite3_stmt *stmt = db_prepare(db->conn, arena, DB_SQL_SESSAO_RETOMA, context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_i64(stmt, 1, session);
        db_bind_text(stmt, 2, now);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    }
    stmt = ok ? db_prepare(db->conn, arena, DB_SQL_SESSAO_ENTREGA_ESTADO, context, error) : nullptr;
    ok = stmt != nullptr;
    if (ok) {
        db_bind_i64(stmt, 1, session);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok =
                db_fail(arena, error, "%s: a sessão %lld não existe", context, (long long) session);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            ok = db_fail(arena, error, "%s: a sessão %lld já foi entregue", context,
                         (long long) session);
        } else if (by_time && db_text_compare(now, db_column_view(stmt, 1)) < 0) {
            ok = db_fail(arena, error, "%s: o tempo da sessão só acaba em %.*s", context,
                         (int) db_column_view(stmt, 1).len,
                         (const char *) db_column_view(stmt, 1).data);
        }
        sqlite3_finalize(stmt);
    }
    if (ok) {
        stmt = db_prepare(db->conn, arena, DB_SQL_ENTREGA_TENTATIVAS, context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_i64(stmt, 1, session);
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
        }
    }
    // As discursivas: cada rascunho com texto vira a resposta presa à sessão (migração 43).
    ok = ok && db_simulado_deliver_essays(db, arena, session, now, context, error);
    if (ok) {
        stmt = db_prepare(db->conn, arena, DB_SQL_ENTREGA_SESSAO, context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_i64(stmt, 1, session);
            db_bind_text(stmt, 2, now);
            db_bind_text(stmt, 3, by_time ? S8("tempo") : S8("entrega"));
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
        }
    }
    if (ok && out != nullptr) {
        stmt = db_prepare(db->conn, arena, DB_SQL_RUN, context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_i64(stmt, 1, session);
            int rc = sqlite3_step(stmt);
            ok = (rc == SQLITE_ROW && db_simulado_run_read(stmt, arena, out)) ||
                 db_fail(arena, error, "%s: a sessão %lld ficou inconsistente", context,
                         (long long) session);
            sqlite3_finalize(stmt);
        }
    }
    if (!ok) {
        db_rollback(db->conn);
        if (out != nullptr) {
            *out = (Db_SimuladoRun) {};
        }
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

// ---- Pausar ------------------------------------------------------------------------------------

bool db_load_simulado_goal(Db *db, Arena *arena, Db_SimuladoGoal *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_SimuladoGoal) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler a meta dos simulados", error);
    sqlite3_stmt *stmt =
        ok ? db_prepare(ld.conn, ld.temp,
                        "SELECT meta_centesimos, padrao, coalesce(minimo_centesimos, -1) "
                        "FROM v_meta_simulado",
                        ld.context, &ld.message)
           : nullptr;
    ok = stmt != nullptr;
    if (ok) {
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok = db_fail(ld.temp, &ld.message, "%s: não há edital em estudo", ld.context);
        } else if (rc != SQLITE_ROW) {
            ok = db_load_fail_sqlite(&ld, rc);
        } else {
            i64 goal = sqlite3_column_int64(stmt, 0);
            i64 min = sqlite3_column_int64(stmt, 2);
            out->goal_cents = (i32) goal;
            out->is_default = sqlite3_column_int(stmt, 1) != 0;
            out->min_cents = (i32) min;
            ok = (goal >= 1 && goal <= 1000 && min >= -1 && min <= 100000) ||
                 db_load_inconsistent(&ld, "meta dos simulados");
        }
        sqlite3_finalize(stmt);
    }
    if (!ok) {
        *out = (Db_SimuladoGoal) {};
    }
    return db_load_end(&ld, ok);
}

bool db_set_simulado_goal(Db *db, Arena *arena, i32 goal_cents, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a meta dos simulados";
    if (goal_cents < 0 || goal_cents > 1000) {
        return db_fail(arena, error, "%s: a meta %d está fora da faixa (1 a 1000 centésimos)",
                       context, goal_cents);
    }
    if (!db_begin_write(db->conn, arena, context, error) ||
        !db_scope_required(db, arena, context, error)) {
        db_rollback(db->conn);
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        // A camada do dono na personalização (migração 49): a escolha dele vence a do agente.
        goal_cents == 0
            ? "DELETE FROM personalizacao WHERE cargo = (SELECT cargo FROM v_escopo) "
              "AND chave = 'meta.simulado.centesimos' AND alvo = '' AND por = 'dono'"
            : "INSERT INTO personalizacao (cargo, chave, alvo, por, valor, autor, lote, motivo, "
              "alterado_em) "
              "SELECT cargo, 'meta.simulado.centesimos', '', 'dono', CAST(?1 AS TEXT), 'dono', "
              "NULL, NULL, strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime') FROM v_escopo "
              "WHERE true ON CONFLICT (cargo, chave, alvo, por) DO UPDATE SET "
              "valor = excluded.valor, alterado_em = excluded.alterado_em "
              "WHERE valor IS NOT excluded.valor",
        context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        if (goal_cents > 0) {
            db_bind_i64(stmt, 1, goal_cents);
        }
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

// As sessões vencidas do cargo em uso (até DB_OVERDUE_MAX por chamada; a seguinte pega o resto).
#define DB_OVERDUE_MAX 64

bool db_simulado_deliver_overdue(Db *db, Arena *arena, Str8 now, u32 *delivered, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (delivered != nullptr) {
        *delivered = 0;
    }
    const char *context = "erro ao entregar os simulados vencidos";
    if (!db_check_now(db->conn, arena, now, context, error)) {
        return false;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    i64 ids[DB_OVERDUE_MAX];
    Str8 limits[DB_OVERDUE_MAX];
    u32 count = 0;
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "SELECT ss.id, ss.limite_em FROM simulado_sessao AS ss "
                   "JOIN simulado AS s ON s.chave = ss.simulado "
                   "WHERE ss.entregue_em IS NULL AND ss.pausada_em IS NULL AND ss.limite_em <= ?1 "
                   "ORDER BY ss.id LIMIT ?2",
                   context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, now);
        db_bind_i64(stmt, 2, DB_OVERDUE_MAX);
        int rc = 0;
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW && count < DB_OVERDUE_MAX) {
            ids[count] = sqlite3_column_int64(stmt, 0);
            limits[count] = str8_copy(scratch.arena, db_column_view(stmt, 1));
            count++;
        }
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    }
    Db_Actor actor = db->actor;
    db->actor = DB_ACTOR_APP;
    for (u32 i = 0; ok && i < count; i++) {
        ok = db_simulado_deliver(db, arena, ids[i], true, limits[i], nullptr, error);
        if (ok && delivered != nullptr) {
            (*delivered)++;
        }
    }
    db->actor = actor;
    scratch_end(scratch);
    return ok;
}

bool db_simulado_pause(Db *db, Arena *arena, i64 session, bool paused, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = paused ? "erro ao pausar o simulado" : "erro ao continuar o simulado";
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "SELECT entregue_em IS NOT NULL OR descartada_em IS NOT NULL, ?2 >= limite_em, "
                   "pausada_em IS NOT NULL FROM simulado_sessao WHERE id = ?1",
                   context, error);
    bool ok = stmt != nullptr;
    bool already = false;
    if (ok) {
        db_bind_i64(stmt, 1, session);
        db_bind_text(stmt, 2, now);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok =
                db_fail(arena, error, "%s: a sessão %lld não existe", context, (long long) session);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (sqlite3_column_int(stmt, 0) != 0) {
            ok = db_fail(arena, error, "%s: a sessão %lld já foi entregue", context,
                         (long long) session);
        } else {
            bool is_paused = sqlite3_column_int(stmt, 2) != 0;
            already = is_paused == paused;
            if (paused && !already && sqlite3_column_int(stmt, 1) != 0) {
                ok = db_fail(arena, error, "%s: o tempo da sessão %lld já acabou", context,
                             (long long) session);
            }
        }
        sqlite3_finalize(stmt);
    }
    if (ok && !already) {
        stmt = db_prepare(db->conn, arena,
                          paused ? "UPDATE simulado_sessao SET pausada_em = ?2 WHERE id = ?1"
                                 : DB_SQL_SESSAO_RETOMA,
                          context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_i64(stmt, 1, session);
            db_bind_text(stmt, 2, now);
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

// ---- Resetar ------------------------------------------------------------------------------------

bool db_simulado_discard(Db *db, Arena *arena, i64 session, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao resetar o simulado";
    if (!db_check_now(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "SELECT entregue_em, descartada_em FROM simulado_sessao WHERE id = ?1",
        context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_i64(stmt, 1, session);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) {
            ok =
                db_fail(arena, error, "%s: a sessão %lld não existe", context, (long long) session);
        } else if (rc != SQLITE_ROW) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (sqlite3_column_type(stmt, 0) == SQLITE_NULL) {
            ok = db_fail(arena, error, "%s: a sessão %lld ainda não foi entregue", context,
                         (long long) session);
        } else if (sqlite3_column_type(stmt, 1) != SQLITE_NULL) {
            ok = db_fail(arena, error, "%s: a sessão %lld já foi resetada", context,
                         (long long) session);
        }
        sqlite3_finalize(stmt);
    }
    if (ok) {
        stmt = db_prepare(db->conn, arena,
                          "UPDATE simulado_sessao SET descartada_em = ?2 WHERE id = ?1", context,
                          error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_i64(stmt, 1, session);
            db_bind_text(stmt, 2, now);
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

// ---- O resultado -------------------------------------------------------------------------------

static const char DB_SQL_RESULTADO_MATERIAS[] =
    "SELECT materia, coalesce(materia_nome, materia), acertos + erros + brancas, acertos, erros, "
    "brancas, nota_centesimos, maximo_centesimos, segundos, count(*) OVER () "
    "FROM v_simulado_materia WHERE sessao = ?1 ORDER BY materia_ordem";

static bool db_simulado_materia_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_SimuladoMateriaResult *m = row;
    i32 score = 0;
    i32 max_cents = 0;
    bool ok = db_col_line(stmt, 0, arena, &m->materia) && db_col_line(stmt, 1, arena, &m->name) &&
              db_col_u32(stmt, 2, &m->total) && db_col_u32(stmt, 3, &m->correct) &&
              db_col_u32(stmt, 4, &m->wrong) && db_col_u32(stmt, 5, &m->blank) &&
              db_col_i32(stmt, 6, &score) && db_col_i32(stmt, 7, &max_cents) &&
              db_col_i64(stmt, 8, &m->seconds) && m->materia.len > 0 && score <= max_cents &&
              m->correct + m->wrong + m->blank == m->total;
    m->score_cents = score;
    m->max_cents = max_cents;
    return ok;
}

static const char DB_SQL_RESULTADO_TOPICOS[] =
    "SELECT loc.principal, loc.rotulo, r.materia, count(*), count(*) FILTER (WHERE r.certa = 1), "
    "count(*) OVER () FROM v_simulado_resposta AS r "
    "JOIN v_questao_local AS loc ON loc.chave = r.questao WHERE r.sessao = ?1 "
    "GROUP BY loc.principal ORDER BY min(loc.pos)";

static bool db_simulado_topic_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_SimuladoTopicResult *t = row;
    return db_column_utf8(stmt, 0, arena, &t->item) && db_col_line(stmt, 1, arena, &t->label) &&
           db_col_line(stmt, 2, arena, &t->materia) && db_col_u32(stmt, 3, &t->total) &&
           db_col_u32(stmt, 4, &t->correct) && t->item.len > 0 && t->correct <= t->total;
}

// A nota da sessão entregue antes de ?1 (a anterior de qualquer simulado do cargo), e os segundos
// médios por questão respondida.
static const char DB_SQL_RESULTADO_EXTRA[] =
    "SELECT (SELECT p.nota_centesimos FROM v_simulado_sessao AS p WHERE "
    "(p.entregue_em, p.sessao) < (SELECT entregue_em, sessao FROM v_simulado_sessao WHERE sessao = "
    "?1) "
    "AND p.simulado IN (SELECT chave FROM simulado WHERE cargo = (SELECT cargo FROM simulado "
    "WHERE chave = (SELECT simulado FROM simulado_sessao WHERE id = ?1))) "
    "ORDER BY p.entregue_em DESC, p.sessao DESC LIMIT 1), "
    "(SELECT coalesce(sum(segundos) FILTER (WHERE NOT em_branco), 0) / "
    "nullif(count(*) FILTER (WHERE NOT em_branco), 0) "
    "FROM v_simulado_resposta WHERE sessao = ?1)";

bool db_load_simulado_result(Db *db, Arena *arena, i64 session, Db_SimuladoResult *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_SimuladoResult) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler o resultado do simulado", error);
    Str8 arg = str8_fmt(ld.temp, "%lld", (long long) session);
    bool found = false;
    ok = ok && db_load_one(&ld, DB_SQL_RUN, &arg, 1, db_simulado_run_row, "sessão de simulado",
                           &out->run, &found);
    if (ok && !found) {
        i64 exists = 0;
        ok = db_query_i64(
            ld.conn, ld.temp,
            str8_to_cstr(ld.temp,
                         str8_fmt(ld.temp, "SELECT count(*) FROM simulado_sessao WHERE id = %lld",
                                  (long long) session)),
            ld.context, &exists, &ld.message);
        if (ok) {
            ok = db_fail(ld.temp, &ld.message,
                         exists > 0 ? "%s: a sessão %lld ainda está aberta: o resultado só existe "
                                      "depois da entrega"
                                    : "%s: a sessão %lld não existe",
                         ld.context, (long long) session);
        }
    }
    ok = ok &&
         db_load_rows(&ld, DB_SQL_RESULTADO_MATERIAS, &arg, 1, 9, sizeof(Db_SimuladoMateriaResult),
                      db_simulado_materia_row, "matérias do simulado", (void **) &out->materias,
                      &out->materia_count) &&
         db_load_rows(&ld, DB_SQL_RESULTADO_TOPICOS, &arg, 1, 5, sizeof(Db_SimuladoTopicResult),
                      db_simulado_topic_row, "tópicos do simulado", (void **) &out->topics,
                      &out->topic_count);
    if (ok) {
        sqlite3_stmt *stmt =
            db_prepare(ld.conn, ld.temp, DB_SQL_RESULTADO_EXTRA, ld.context, &ld.message);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, arg);
            int rc = sqlite3_step(stmt);
            if (rc == SQLITE_ROW) {
                out->has_previous = sqlite3_column_type(stmt, 0) != SQLITE_NULL;
                out->previous_score_cents = (i32) sqlite3_column_int64(stmt, 0);
                out->seconds_average = (i32) sqlite3_column_int64(stmt, 1);
            } else {
                ok = db_load_fail_sqlite(&ld, rc == SQLITE_DONE ? SQLITE_ERROR : rc);
            }
            sqlite3_finalize(stmt);
        }
    }
    if (!ok) {
        *out = (Db_SimuladoResult) {};
    }
    return db_load_end(&ld, ok);
}
