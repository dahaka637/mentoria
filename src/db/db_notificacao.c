// db_notificacao.c — notificações persistentes e o histórico de encerramento (db.h).
static const char *const DB_NOTIF_KINDS[] = {"sucesso", "info", "alerta", "erro", "processamento"};
static const char *const DB_NOTIF_STATES[] = {"ativa",    "dispensada", "expirada",
                                              "acionada", "fechada",    "perdida"};
static_assert(ARRAY_COUNT(DB_NOTIF_KINDS) == DB_NOTIF_KIND_COUNT);
static_assert(ARRAY_COUNT(DB_NOTIF_STATES) == DB_NOTIF_STATE_COUNT);

Str8 db_notification_kind_name(Db_NotifKind kind)
{
    return kind < DB_NOTIF_KIND_COUNT ? str8_cstr(DB_NOTIF_KINDS[kind]) : (Str8) {};
}
Str8 db_notification_state_name(Db_NotifState state)
{
    return state < DB_NOTIF_STATE_COUNT ? str8_cstr(DB_NOTIF_STATES[state]) : (Str8) {};
}

static bool db_notif_text_ok(Str8 text, u32 min, u32 max)
{
    if (!utf8_is_valid(text) || db_text_has_control(text)) {
        return false;
    }
    u64 chars = 0;
    for (u64 i = 0; i < text.len; i++) {
        chars += (text.data[i] & 0xC0u) != 0x80u;
    }
    return chars >= min && chars <= max;
}

static bool db_notif_valid(const Db_Notification *n)
{
    bool key_ok = n->key.len <= 64;
    for (u64 i = 0; i < n->key.len && key_ok; i++) {
        u8 c = n->key.data[i];
        key_ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    }
    bool screen_ok = n->action_screen.len == 0;
    static const char *const screens[] = {"cronograma", "edital",    "notas",    "questoes",
                                          "materiais",  "simulados", "evolucao", "configuracoes"};
    for (u32 i = 0; i < ARRAY_COUNT(screens); i++) {
        screen_ok |= str8_equal(n->action_screen, str8_cstr(screens[i]));
    }
    bool step_ok =
        n->action_step.len == 0 ||
        (str8_equal(n->action_screen, S8("simulados")) && n->action_target.len > 0 &&
         (str8_equal(n->action_step, S8("cartao")) || str8_equal(n->action_step, S8("resultado")) ||
          str8_equal(n->action_step, S8("correcao"))));
    return key_ok && n->kind < DB_NOTIF_KIND_COUNT && db_notif_text_ok(n->title, 1, 80) &&
           db_notif_text_ok(n->text, 0, 240) && db_notif_text_ok(n->context, 0, 100) &&
           db_notif_text_ok(n->action_label, 0, 32) &&
           db_notif_text_ok(n->action_target, 0, 1000) && screen_ok && step_ok &&
           ((n->action_label.len == 0) == (n->action_screen.len == 0)) &&
           (n->action_screen.len > 0 || n->action_target.len == 0) && n->duration_s >= 0 &&
           n->duration_s <= 3600 && n->progress >= -1 && n->progress <= 100 && n->estimate_s >= 0 &&
           n->estimate_s <= 86400;
}

static bool db_notif_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_Notification *n = row;
    u32 kind = 0;
    bool ok = db_col_i64(stmt, 0, &n->id) && n->id > 0 && db_col_i64(stmt, 1, &n->version) &&
              n->version > 0 && db_col_line(stmt, 2, arena, &n->key) &&
              db_name_index(db_column_view(stmt, 3), DB_NOTIF_KINDS, DB_NOTIF_KIND_COUNT, &kind) &&
              db_col_line(stmt, 4, arena, &n->title) && db_col_line(stmt, 5, arena, &n->text) &&
              db_col_line(stmt, 6, arena, &n->context) &&
              db_col_line(stmt, 7, arena, &n->action_label) &&
              db_col_line(stmt, 8, arena, &n->action_screen) &&
              db_col_line(stmt, 9, arena, &n->action_target) &&
              db_col_line(stmt, 10, arena, &n->action_step) &&
              db_col_line(stmt, 14, arena, &n->created_at) &&
              db_col_line(stmt, 15, arena, &n->updated_at);
    n->kind = (Db_NotifKind) kind;
    i64 duration = sqlite3_column_int64(stmt, 11), progress = sqlite3_column_int64(stmt, 12),
        estimate = sqlite3_column_int64(stmt, 13);
    if (duration < 0 || duration > 3600 || progress < -1 || progress > 100 || estimate < 0 ||
        estimate > 86400) {
        return false;
    }
    n->duration_s = (i32) duration;
    n->progress = (i32) progress;
    n->estimate_s = (i32) estimate;
    return ok && db_notif_valid(n);
}

bool db_load_notifications(Db *db, Arena *arena, Db_Notification **out, u32 *count, Str8 *error)
{
    *out = nullptr;
    *count = 0;
    Db_Load ld = {};
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler as notificações", error) &&
              db_load_rows(&ld,
                           "SELECT id, versao, chave, tipo, titulo, texto, contexto, acao_rotulo, "
                           "acao_tela, acao_alvo, acao_etapa, duracao, progresso, estimativa, "
                           "criada_em, atualizada_em, count(*) OVER () "
                           "FROM v_notificacao WHERE estado = 'ativa' ORDER BY id",
                           nullptr, 0, 16, sizeof(Db_Notification), db_notif_row, "notificações",
                           (void **) out, count);
    return db_load_end(&ld, ok);
}

bool db_notification_finish(Db *db, Arena *arena, i64 id, i64 version, Db_NotifState state, Str8 at,
                            Str8 *error)
{
    db_call_begin(db, error);
    const char *context = "erro ao encerrar a notificação";
    if (id <= 0 || state == DB_NOTIF_ATIVA || state >= DB_NOTIF_STATE_COUNT) {
        return db_fail(arena, error, "%s: id ou estado final inválido", context);
    }
    if (!db_crono_check_at(db->conn, arena, at, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena,
                   "UPDATE notificacao SET estado = ?2, versao = versao + 1, "
                   "atualizada_em = ?3, encerrada_em = ?3 "
                   "WHERE id = ?1 AND estado = 'ativa' AND (?4 = 0 OR versao = ?4) "
                   "AND (cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo))",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, id);
    db_bind_text(stmt, 2, db_notification_state_name(state));
    db_bind_text(stmt, 3, at);
    db_bind_i64(stmt, 4, version);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

bool db_notifications_lose_old(Db *db, Arena *arena, Str8 at, Str8 *error)
{
    db_call_begin(db, error);
    const char *context = "erro ao encerrar as notificações anteriores à abertura";
    if (!db_crono_check_at(db->conn, arena, at, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "UPDATE notificacao SET estado = 'perdida', versao = versao + "
                                    "1, atualizada_em = ?1, encerrada_em = ?1 "
                                    "WHERE estado = 'ativa' AND atualizada_em <= ?1",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, at);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

bool db_notification_save(Db *db, Arena *arena, Db_Notification *n, Str8 at, Str8 *error)
{
    db_call_begin(db, error);
    const char *context = "erro ao gravar a notificação";
    if (!db_notif_valid(n) || n->id < 0 || (n->id > 0 && n->version < 1)) {
        return db_fail(
            arena, error,
            "%s: confira tipo, chave, textos em uma linha (título 1–80, texto até 240, contexto "
            "até 100, ação até 32), duração 0–3600, progresso -1–100 e estimativa 0–86400",
            context);
    }
    if (!db_crono_check_at(db->conn, arena, at, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    i64 id = n->id;
    bool ok = true;
    sqlite3_stmt *stmt = nullptr;
    if (id == 0 && n->key.len > 0) {
        stmt = db_prepare(db->conn, arena,
                          "SELECT id, cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo) "
                          "FROM notificacao WHERE estado = 'ativa' AND chave = ?1",
                          context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, n->key);
            int rc = sqlite3_step(stmt);
            if (rc == SQLITE_ROW && sqlite3_column_int(stmt, 1) == 0) {
                ok = db_fail(arena, error,
                             "%s: a chave já pertence a uma notificação ativa de outro edital",
                             context);
            } else if (rc == SQLITE_ROW) {
                id = sqlite3_column_int64(stmt, 0);
            } else if (rc != SQLITE_DONE) {
                ok = db_fail_sqlite(db->conn, arena, rc, context, error);
            }
            sqlite3_finalize(stmt);
        }
    }
    if (ok && id == 0) {
        stmt = db_prepare(
            db->conn, arena,
            "UPDATE notificacao SET estado = 'expirada', versao = versao + 1, atualizada_em = ?1, "
            "encerrada_em = ?1 "
            "WHERE id = (SELECT id FROM notificacao WHERE cargo IS (SELECT cargo FROM v_escopo) "
            "AND estado = 'ativa' AND tipo <> 'processamento' ORDER BY id LIMIT 1) "
            "AND (SELECT count(*) FROM notificacao WHERE cargo IS (SELECT cargo FROM v_escopo) AND "
            "estado = 'ativa') >= 20",
            context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, at);
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
        }
        i64 active = 0;
        ok = ok && db_query_i64(db->conn, arena,
                                "SELECT count(*) FROM notificacao WHERE cargo IS (SELECT cargo "
                                "FROM v_escopo) AND estado = 'ativa'",
                                context, &active, error);
        if (ok && active >= 20) {
            ok = db_fail(arena, error,
                         "%s: já há 20 notificações de processamento ativas; encerre uma antes",
                         context);
        }
    }
    const char *sql =
        id == 0
            ? "INSERT INTO notificacao (chave, tipo, titulo, texto, contexto, acao_rotulo, "
              "acao_tela, acao_alvo, acao_etapa, duracao, progresso, estimativa, criada_em, "
              "atualizada_em, cargo, ator, versao, estado) "
              "VALUES (nullif(?1, ''), ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?13, "
              "(SELECT cargo FROM v_escopo), ator_atual(), 1, 'ativa') RETURNING id, versao"
            : "UPDATE notificacao SET chave = nullif(?1, ''), tipo = ?2, titulo = ?3, texto = ?4, "
              "contexto = ?5, acao_rotulo = ?6, acao_tela = ?7, acao_alvo = ?8, acao_etapa = ?9, "
              "duracao = ?10, progresso = ?11, estimativa = ?12, atualizada_em = ?13, versao = "
              "versao + 1 "
              "WHERE id = ?14 AND estado = 'ativa' AND (cargo IS NULL OR cargo = (SELECT cargo "
              "FROM v_escopo)) AND (?15 = 0 OR versao = ?15) RETURNING id, versao";
    stmt = ok ? db_prepare(db->conn, arena, sql, context, error) : nullptr;
    i64 saved_id = 0, version = 0;
    if (stmt != nullptr) {
        Str8 texts[] = {n->key,           db_notification_kind_name(n->kind),
                        n->title,         n->text,
                        n->context,       n->action_label,
                        n->action_screen, n->action_target,
                        n->action_step};
        for (u32 i = 0; i < ARRAY_COUNT(texts); i++) {
            db_bind_text(stmt, (int) i + 1, texts[i]);
        }
        db_bind_i64(stmt, 10, n->duration_s);
        db_bind_i64(stmt, 11, n->progress);
        db_bind_i64(stmt, 12, n->estimate_s);
        db_bind_text(stmt, 13, at);
        if (id > 0) {
            db_bind_i64(stmt, 14, id);
            db_bind_i64(stmt, 15, n->id > 0 ? n->version : 0);
        }
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            saved_id = sqlite3_column_int64(stmt, 0);
            version = sqlite3_column_int64(stmt, 1);
            rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        } else if (rc == SQLITE_DONE) {
            ok = db_fail(arena, error,
                         "%s: a notificação não está ativa ou foi alterada; leia novamente",
                         context);
        } else {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        }
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    ok = db_crono_end_write(db->conn, arena, ok, context, error);
    if (ok) {
        n->id = saved_id;
        n->version = version;
    }
    return ok;
}
