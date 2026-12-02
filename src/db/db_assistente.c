// db_assistente.c — o assistente de IA integrado (a seção "Assistente de IA" de db.h; as tabelas em
// db_esquema_35.sql; brain/API/banco-de-dados.md, "O assistente de IA"): o registro do agente, o
// padrão do dono, o teste e o uso; a conversa, os turnos e os eventos que quem roda um turno grava.

static const char *const DB_AGENT_KIND_NAMES[] = {"claude", "codex", "gemini"};
static const char *const DB_AGENT_KIND_LABELS[] = {"Claude Code", "Codex", "Gemini CLI"};
static const char *const DB_TURN_STATE_NAMES[] = {"fila", "rodando", "concluido", "erro",
                                                  "cancelado"};
static const char *const DB_EVENT_KIND_NAMES[] = {"texto", "ferramenta", "erro", "aviso"};
static const char *const DB_AGENT_PROFILE_NAMES[] = {"restrito", "completo"};
static_assert(ARRAY_COUNT(DB_AGENT_PROFILE_NAMES) == DB_AGENT_PROFILE_COUNT);
static_assert(ARRAY_COUNT(DB_AGENT_KIND_NAMES) == DB_AGENT_KIND_COUNT);
static_assert(ARRAY_COUNT(DB_AGENT_KIND_LABELS) == DB_AGENT_KIND_COUNT);
static_assert(ARRAY_COUNT(DB_TURN_STATE_NAMES) == DB_TURN_STATE_COUNT);
static_assert(ARRAY_COUNT(DB_EVENT_KIND_NAMES) == DB_EVENT_KIND_COUNT);

#define DB_AI_EVENT_MAX  100000u // caracteres de um evento (o CHECK da tabela)
#define DB_AI_EVENT_TEXT MB(64)  // o maior texto que uma gravação de evento aceita (repartido)

Str8 db_agent_kind_name(Db_AgentKind kind)
{
    ASSERT(kind < DB_AGENT_KIND_COUNT);
    return str8_cstr(DB_AGENT_KIND_NAMES[kind]);
}

Str8 db_agent_profile_name(Db_AgentProfile profile)
{
    ASSERT(profile < DB_AGENT_PROFILE_COUNT);
    return str8_cstr(DB_AGENT_PROFILE_NAMES[profile]);
}

bool db_agent_profile_parse(Str8 name, Db_AgentProfile *profile)
{
    for (u32 i = 0; i < DB_AGENT_PROFILE_COUNT; i++) {
        if (str8_equal(name, str8_cstr(DB_AGENT_PROFILE_NAMES[i]))) {
            *profile = (Db_AgentProfile) i;
            return true;
        }
    }
    return false;
}

bool db_agent_restricted_available(Db_AgentKind kind, const char **reason)
{
    ASSERT(reason != nullptr);
    *reason = "";
    switch (kind) {
    case DB_AGENT_CLAUDE:
        return true; // --restricted: a lista de ferramentas, igual em todo sistema
    case DB_AGENT_CODEX:
#ifdef _WIN32
        // shortcut: o sandbox do Codex no Windows é experimental e não teve o teste de fronteira;
        // liberar depois dele, num Windows de verdade.
        *reason = "o sandbox do Codex no Windows ainda não foi conferido";
        return false;
#else
        return true; // o sandbox dele (escrita e rede)
#endif
    case DB_AGENT_GEMINI:
    case DB_AGENT_KIND_COUNT:
        break;
    }
    *reason = "a Gemini CLI ainda não tem um perfil restrito conferido";
    return false;
}

Str8 db_agent_kind_label(Db_AgentKind kind)
{
    ASSERT(kind < DB_AGENT_KIND_COUNT);
    return str8_cstr(DB_AGENT_KIND_LABELS[kind]);
}

bool db_agent_kind_parse(Str8 name, Db_AgentKind *kind)
{
    for (u32 i = 0; i < DB_AGENT_KIND_COUNT; i++) {
        if (str8_equal(name, str8_cstr(DB_AGENT_KIND_NAMES[i]))) {
            *kind = (Db_AgentKind) i;
            return true;
        }
    }
    return false;
}

Str8 db_turn_state_name(Db_TurnState state)
{
    ASSERT(state < DB_TURN_STATE_COUNT);
    return str8_cstr(DB_TURN_STATE_NAMES[state]);
}

Str8 db_event_kind_name(Db_EventKind kind)
{
    ASSERT(kind < DB_EVENT_KIND_COUNT);
    return str8_cstr(DB_EVENT_KIND_NAMES[kind]);
}

// ---- Auxiliares ---------------------------------------------------------------------------------

// Um valor de uma instrução: texto (nulo quando `null`) ou número.
typedef struct Db_AiValue {
    bool number;
    bool null;
    Str8 text;
    i64 value;
} Db_AiValue;

#define DB_AI_TEXT(t) ((Db_AiValue) {.text = (t)})
#define DB_AI_INT(v)  ((Db_AiValue) {.number = true, .value = (v)})
#define DB_AI_NULL    ((Db_AiValue) {.null = true})

static sqlite3_stmt *db_ai_prepare(sqlite3 *conn, Arena *arena, const char *sql,
                                   const Db_AiValue *values, u32 count, const char *context,
                                   Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    for (u32 i = 0; stmt != nullptr && i < count; i++) {
        if (values[i].null) {
            (void) sqlite3_bind_null(stmt, (int) i + 1);
        } else if (values[i].number) {
            db_bind_i64(stmt, (int) i + 1, values[i].value);
        } else {
            db_bind_text(stmt, (int) i + 1, values[i].text);
        }
    }
    return stmt;
}

// Roda uma escrita (sem linhas de volta); `changes` recebe quantas linhas mudaram (pode ser
// nullptr).
static bool db_ai_write(sqlite3 *conn, Arena *arena, const char *sql, const Db_AiValue *values,
                        u32 count, i64 *changes, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_ai_prepare(conn, arena, sql, values, count, context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && changes != nullptr) {
        *changes = sqlite3_changes64(conn);
    }
    return ok;
}

// Um texto de uma linha: UTF-8, sem controle, até `max` bytes (`min` 0: pode ser vazio).
static bool db_ai_line_ok(Str8 text, u64 min, u64 max)
{
    return text.len >= min && text.len <= max &&
           (text.len == 0 || (memchr(text.data, 0, text.len) == nullptr && utf8_is_valid(text) &&
                              !db_text_has_control(text)));
}

// Um texto de várias linhas (o pedido, a resposta): UTF-8, sem NUL, até `max` bytes.
static bool db_ai_text_ok(Str8 text, u64 min, u64 max)
{
    return text.len >= min && text.len <= max &&
           (text.len == 0 || (memchr(text.data, 0, text.len) == nullptr && utf8_is_valid(text)));
}

// A lista "a, b ,c" como um array JSON (`["a","b","c"]`), cada item conferido; false com o motivo.
static bool db_ai_list_json(Arena *arena, Str8 csv, u64 item_max, Str8 *json, u32 *count,
                            const char *what, const char *context, Str8 *error)
{
    Str8List items = {};
    *count = 0;
    u64 start = 0;
    for (u64 i = 0; i <= csv.len; i++) {
        if (i < csv.len && csv.data[i] != ',') {
            continue;
        }
        Str8 item = str8_trim(str8_substr(csv, start, i));
        start = i + 1u;
        if (item.len == 0) {
            continue;
        }
        if (!db_ai_line_ok(item, 1, item_max) || str8_find(item, S8("\""), 0) < item.len ||
            str8_find(item, S8("\\"), 0) < item.len) {
            Str8 bad = db_excerpt(item);
            return db_fail(arena, error,
                           "%s: \"%.*s\" não é um nome de %s válido (até %llu bytes, "
                           "sem aspas, barra invertida nem controle)",
                           context, (int) bad.len, (const char *) bad.data, what,
                           (unsigned long long) item_max);
        }
        if (*count == DB_AGENT_LIST_MAX) {
            return db_fail(arena, error, "%s: mais de %u %ss", context, DB_AGENT_LIST_MAX, what);
        }
        str8_list_push(arena, &items, str8_fmt(arena, "\"%.*s\"", (int) item.len, item.data));
        *count += 1;
    }
    *json = str8_fmt(arena, "[%.*s]", (int) str8_list_join(arena, &items, S8(",")).len,
                     str8_list_join(arena, &items, S8(",")).data);
    return true;
}

// ---- O agente -----------------------------------------------------------------------------------

bool db_agent_load(Db *db, Arena *arena, Db_Agent *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_Agent) {};
    const char *context = "erro ao ler o agente de IA";
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "SELECT tipo, comando, versao, modelo, esforco, registrado_em, coalesce(teste_em, ''), "
        "coalesce(teste_ok, 0), coalesce(teste_mensagem, ''), coalesce(uso_em, ''), "
        "coalesce(uso_nota, ''), perfil FROM agente_ia WHERE id = 1",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW || rc == SQLITE_DONE;
    if (rc == SQLITE_ROW) {
        ok = db_agent_kind_parse(db_column_view(stmt, 0), &out->kind) &&
             db_col_line(stmt, 1, arena, &out->command) &&
             db_col_line(stmt, 2, arena, &out->version) &&
             db_col_line(stmt, 3, arena, &out->model) &&
             db_col_line(stmt, 4, arena, &out->effort) &&
             db_col_line(stmt, 5, arena, &out->registered_at) &&
             db_col_line(stmt, 6, arena, &out->tested_at) &&
             db_col_line(stmt, 8, arena, &out->test_message) &&
             db_col_line(stmt, 9, arena, &out->usage_at) &&
             db_col_line(stmt, 10, arena, &out->usage_note) &&
             db_agent_profile_parse(db_column_view(stmt, 11), &out->profile);
        out->test_ok = sqlite3_column_int(stmt, 7) != 0;
        out->present = ok;
        if (!ok) {
            db_set_failure(db->conn, DB_FAILURE_DATABASE);
            db_fail(arena, error, "%s: o registro está inconsistente no banco", context);
        }
    } else if (!ok) {
        db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (!ok || !out->present) {
        return ok;
    }
    // As listas e as janelas.
    static const char *const lists[] = {
        "SELECT 0, j.value FROM agente_ia AS a, json_each(a.modelos) AS j WHERE a.id = 1 "
        "ORDER BY j.key",
        "SELECT 1, j.value FROM agente_ia AS a, json_each(a.esforcos) AS j WHERE a.id = 1 "
        "ORDER BY j.key",
    };
    for (u32 l = 0; l < ARRAY_COUNT(lists) && ok; l++) {
        stmt = db_prepare(db->conn, arena, lists[l], context, error);
        if (stmt == nullptr) {
            return false;
        }
        while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            Str8 *list = l == 0 ? out->models : out->efforts;
            u32 *count = l == 0 ? &out->model_count : &out->effort_count;
            if (*count < DB_AGENT_LIST_MAX) {
                ok = db_col_line(stmt, 1, arena, &list[*count]);
                *count += ok;
            }
        }
        ok = ok && (rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error));
        sqlite3_finalize(stmt);
    }
    stmt = ok ? db_prepare(db->conn, arena,
                           "SELECT nome, usado, coalesce(volta_em, ''), minutos "
                           "FROM agente_ia_janela ORDER BY ordem",
                           context, error)
              : nullptr;
    if (stmt == nullptr) {
        return false;
    }
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW &&
           out->window_count < DB_AGENT_WINDOW_MAX) {
        Db_AgentWindow *w = &out->windows[out->window_count];
        ok = db_col_line(stmt, 0, arena, &w->name) && db_col_line(stmt, 2, arena, &w->resets_at);
        w->used = (f32) sqlite3_column_double(stmt, 1);
        w->minutes = sqlite3_column_int(stmt, 3);
        out->window_count += ok;
    }
    ok = ok && (rc == SQLITE_DONE || rc == SQLITE_ROW ||
                db_fail_sqlite(db->conn, arena, rc, context, error));
    sqlite3_finalize(stmt);
    return ok;
}

bool db_agent_register(Db *db, Arena *arena, const Db_AgentNew *agent, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && agent != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao registrar o agente de IA";
    if (agent->kind >= DB_AGENT_KIND_COUNT) {
        return db_fail(arena, error, "%s: o tipo do agente é desconhecido", context);
    }
    if (!db_ai_line_ok(agent->command, 1, 1000)) {
        return db_fail(arena, error,
                       "%s: o comando é o caminho do executável (de 1 a 1000 bytes, sem controle)",
                       context);
    }
    if (!db_ai_line_ok(agent->version, 0, 100)) {
        return db_fail(arena, error, "%s: a versão passa de 100 bytes ou tem controle", context);
    }
    Str8 models = {};
    Str8 efforts = {};
    u32 model_count = 0;
    u32 effort_count = 0;
    if (!db_ai_list_json(arena, agent->models, 100, &models, &model_count, "modelo", context,
                         error) ||
        !db_ai_list_json(arena, agent->efforts, 40, &efforts, &effort_count, "esforço", context,
                         error)) {
        return false;
    }
    if (!db_ai_line_ok(agent->model, 0, 100) || !db_ai_line_ok(agent->effort, 0, 40)) {
        return db_fail(arena, error, "%s: o modelo ou o esforço padrão é inválido", context);
    }
    const char *reason = "";
    if (agent->profile >= DB_AGENT_PROFILE_COUNT ||
        (agent->profile == DB_AGENT_RESTRITO &&
         !db_agent_restricted_available(agent->kind, &reason))) {
        return db_fail(arena, error, "%s: sem o perfil restrito (%s); registre com o completo",
                       context, agent->profile < DB_AGENT_PROFILE_COUNT ? reason : "inválido");
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // O padrão: o dado; sem ele, o de antes se o tipo é o mesmo e ele continua na lista nova.
    Db_AiValue values[] = {
        DB_AI_TEXT(db_agent_kind_name(agent->kind)),
        DB_AI_TEXT(agent->command),
        DB_AI_TEXT(agent->version),
        DB_AI_TEXT(models),
        DB_AI_TEXT(efforts),
        DB_AI_TEXT(agent->model),
        DB_AI_TEXT(agent->effort),
        DB_AI_TEXT(now),
        DB_AI_TEXT(db_agent_profile_name(agent->profile)),
    };
    bool ok =
        db_ai_write(db->conn, arena,
                    "WITH antes AS (SELECT tipo, modelo, esforco FROM agente_ia WHERE id = 1) "
                    "INSERT INTO agente_ia (id, tipo, comando, versao, modelos, esforcos, modelo, "
                    "esforco, registrado_em, perfil) "
                    "SELECT 1, ?1, ?2, ?3, ?4, ?5, "
                    "CASE WHEN ?6 <> '' THEN ?6 WHEN (SELECT tipo FROM antes) = ?1 AND "
                    "(SELECT modelo FROM antes) IN (SELECT value FROM json_each(?4)) THEN "
                    "(SELECT modelo FROM antes) ELSE '' END, "
                    "CASE WHEN ?7 <> '' THEN ?7 WHEN (SELECT tipo FROM antes) = ?1 AND "
                    "(SELECT esforco FROM antes) IN (SELECT value FROM json_each(?5)) THEN "
                    "(SELECT esforco FROM antes) ELSE '' END, ?8, ?9 "
                    "ON CONFLICT (id) DO UPDATE SET tipo = excluded.tipo, comando = "
                    "excluded.comando, versao = excluded.versao, modelos = excluded.modelos, "
                    "esforcos = excluded.esforcos, modelo = excluded.modelo, esforco = "
                    "excluded.esforco, registrado_em = excluded.registrado_em, perfil = "
                    "excluded.perfil, teste_em = NULL, "
                    "teste_ok = NULL, teste_mensagem = NULL, uso_em = NULL, uso_nota = NULL",
                    values, ARRAY_COUNT(values), nullptr, context, error) &&
        db_exec(db->conn, arena, "DELETE FROM agente_ia_janela", context, error);
    // Um padrão dado que não está na lista é recusado (a lista vazia aceita qualquer um).
    if (ok) {
        sqlite3_stmt *stmt = db_prepare(
            db->conn, arena,
            "SELECT (modelo = '' OR json_array_length(modelos) = 0 OR modelo IN (SELECT value "
            "FROM json_each(modelos))) AND (esforco = '' OR json_array_length(esforcos) = 0 OR "
            "esforco IN (SELECT value FROM json_each(esforcos))) FROM agente_ia WHERE id = 1",
            context, error);
        ok = stmt != nullptr && sqlite3_step(stmt) == SQLITE_ROW;
        if (ok && sqlite3_column_int(stmt, 0) == 0) {
            ok = db_fail(arena, error, "%s: o modelo ou o esforço padrão não está na lista",
                         context);
        }
        sqlite3_finalize(stmt);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

// Dentro da transação: o registro ainda é o que `seen` viu (nullptr: qualquer um). Recusa com o
// motivo quando outro agente se registrou depois.
static bool db_agent_seen_ok(Db *db, Arena *arena, const Db_AgentSeen *seen, const char *context,
                             Str8 *error)
{
    if (seen == nullptr) {
        return true;
    }
    Db_AiValue values[] = {DB_AI_TEXT(db_agent_kind_name(seen->kind)),
                           DB_AI_TEXT(seen->registered_at)};
    sqlite3_stmt *stmt =
        db_ai_prepare(db->conn, arena,
                      "SELECT 1 FROM agente_ia WHERE id = 1 AND tipo = ?1 AND registrado_em = ?2",
                      values, ARRAY_COUNT(values), context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE) {
        return db_fail(arena, error,
                       "%s: outro agente se registrou depois disso, e nada foi gravado para ele",
                       context);
    }
    return rc == SQLITE_ROW || db_fail_sqlite(db->conn, arena, rc, context, error);
}

// Desvincula; com `seen`, só o registro de `kind` feito em `registered_at` (conferido na
// transação).
static bool db_agent_remove(Db *db, Arena *arena, bool seen, Db_AgentKind kind, Str8 registered_at,
                            Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao desvincular o agente de IA";
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool ok = true;
    if (seen) {
        Db_AiValue values[] = {DB_AI_TEXT(db_agent_kind_name(kind)), DB_AI_TEXT(registered_at)};
        i64 removed = 0;
        ok = db_ai_write(db->conn, arena,
                         "DELETE FROM agente_ia WHERE tipo = ?1 AND registrado_em = ?2", values,
                         ARRAY_COUNT(values), &removed, context, error);
        if (ok && removed == 0) {
            ok = db_fail(arena, error,
                         "outro registro do agente chegou depois que a confirmação abriu: nada "
                         "foi desvinculado");
        }
    } else {
        ok = db_exec(db->conn, arena, "DELETE FROM agente_ia", context, error);
    }
    ok = ok && db_exec(db->conn, arena, "DELETE FROM agente_ia_janela", context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_agent_unregister(Db *db, Arena *arena, Str8 *error)
{
    return db_agent_remove(db, arena, false, 0, (Str8) {0}, error);
}

bool db_agent_unregister_seen(Db *db, Arena *arena, Db_AgentKind kind, Str8 registered_at,
                              Str8 *error)
{
    return db_agent_remove(db, arena, true, kind, registered_at, error);
}

bool db_agent_set_defaults(Db *db, Arena *arena, const Db_AgentSeen *seen, Str8 model, Str8 effort,
                           Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o padrão do agente de IA";
    if (!db_ai_line_ok(model, 0, 100) || !db_ai_line_ok(effort, 0, 40)) {
        return db_fail(arena, error, "%s: o modelo ou o esforço é inválido", context);
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue values[] = {DB_AI_TEXT(model), DB_AI_TEXT(effort)};
    i64 changes = 0;
    bool ok = db_agent_seen_ok(db, arena, seen, context, error) &&
              db_ai_write(db->conn, arena,
                          "UPDATE agente_ia SET modelo = ?1, esforco = ?2 WHERE id = 1 AND "
                          "(?1 = '' OR json_array_length(modelos) = 0 OR ?1 IN (SELECT value "
                          "FROM json_each(modelos))) AND (?2 = '' OR json_array_length(esforcos) "
                          "= 0 OR ?2 IN (SELECT value FROM json_each(esforcos)))",
                          values, 2, &changes, context, error);
    if (ok && changes == 0) {
        ok = db_fail(arena, error,
                     "%s: não há agente registrado, ou o modelo ou o esforço não está na lista",
                     context);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_agent_set_profile(Db *db, Arena *arena, const Db_AgentSeen *seen, Db_AgentProfile profile,
                          Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr &&
           profile < DB_AGENT_PROFILE_COUNT);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o perfil do agente de IA";
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    if (!db_agent_seen_ok(db, arena, seen, context, error)) {
        return db_crono_end_write(db->conn, arena, false, context, error);
    }
    sqlite3_stmt *stmt = db_ai_prepare(db->conn, arena, "SELECT tipo FROM agente_ia WHERE id = 1",
                                       nullptr, 0, context, error);
    bool ok = stmt != nullptr;
    int rc = ok ? sqlite3_step(stmt) : SQLITE_ERROR;
    Db_AgentKind kind = DB_AGENT_KIND_COUNT;
    const char *reason = "";
    if (ok && rc == SQLITE_DONE) {
        ok = db_fail(arena, error, "%s: não há agente registrado", context);
    } else if (ok && rc != SQLITE_ROW) {
        ok = db_fail_sqlite(db->conn, arena, rc, context, error);
    } else if (ok && !db_agent_kind_parse(db_column_view(stmt, 0), &kind)) {
        ok = db_fail(arena, error, "%s: o tipo do agente registrado é desconhecido", context);
    } else if (ok && profile == DB_AGENT_RESTRITO &&
               !db_agent_restricted_available(kind, &reason)) {
        ok = db_fail(arena, error, "%s: o %.*s não tem o perfil restrito (%s)", context,
                     (int) db_agent_kind_label(kind).len,
                     (const char *) db_agent_kind_label(kind).data, reason);
    }
    sqlite3_finalize(stmt);
    Db_AiValue values[] = {DB_AI_TEXT(db_agent_profile_name(profile))};
    ok = ok && db_ai_write(db->conn, arena, "UPDATE agente_ia SET perfil = ?1 WHERE id = 1", values,
                           1, nullptr, context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_agent_set_test(Db *db, Arena *arena, const Db_AgentSeen *seen, bool ok_test, Str8 message,
                       Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o teste do agente de IA";
    message = str8_clip(message, 2000);
    if (!db_ai_text_ok(message, 0, 2000)) {
        return db_fail(arena, error, "%s: a mensagem não é texto", context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue values[] = {DB_AI_TEXT(now), DB_AI_INT(ok_test ? 1 : 0),
                           message.len > 0 ? DB_AI_TEXT(message) : DB_AI_NULL};
    i64 changes = 0;
    bool ok = db_agent_seen_ok(db, arena, seen, context, error) &&
              db_ai_write(db->conn, arena,
                          "UPDATE agente_ia SET teste_em = ?1, teste_ok = ?2, teste_mensagem = ?3 "
                          "WHERE id = 1",
                          values, 3, &changes, context, error);
    if (ok && changes == 0) {
        ok = db_fail(arena, error, "%s: não há agente registrado", context);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_agent_set_usage(Db *db, Arena *arena, const Db_AgentSeen *seen,
                        const Db_AgentWindow *windows, u32 count, Str8 note, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o uso do agente de IA";
    if (count > DB_AGENT_WINDOW_MAX || !db_ai_line_ok(note, 0, 300)) {
        return db_fail(arena, error, "%s: janelas demais ou a nota é inválida", context);
    }
    for (u32 i = 0; i < count; i++) {
        if (!db_ai_line_ok(windows[i].name, 1, 60) || !(windows[i].used >= 0.0f) ||
            windows[i].used > 100.0f || windows[i].minutes < 0) {
            return db_fail(arena, error, "%s: a janela %u é inválida", context, i);
        }
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue head[] = {DB_AI_TEXT(now), note.len > 0 ? DB_AI_TEXT(note) : DB_AI_NULL};
    i64 changes = 0;
    bool ok =
        db_agent_seen_ok(db, arena, seen, context, error) &&
        db_ai_write(db->conn, arena, "UPDATE agente_ia SET uso_em = ?1, uso_nota = ?2 WHERE id = 1",
                    head, 2, &changes, context, error) &&
        db_exec(db->conn, arena, "DELETE FROM agente_ia_janela", context, error);
    if (ok && changes == 0) {
        ok = db_fail(arena, error, "%s: não há agente registrado", context);
    }
    for (u32 i = 0; ok && i < count; i++) {
        Db_AiValue row[] = {
            DB_AI_INT(i),
            DB_AI_TEXT(windows[i].name),
            DB_AI_INT(0),
            windows[i].resets_at.len > 0 ? DB_AI_TEXT(windows[i].resets_at) : DB_AI_NULL,
            DB_AI_INT(windows[i].minutes),
        };
        sqlite3_stmt *stmt =
            db_ai_prepare(db->conn, arena,
                          "INSERT INTO agente_ia_janela (ordem, nome, usado, volta_em, minutos) "
                          "VALUES (?1, ?2, ?3, ?4, ?5)",
                          row, ARRAY_COUNT(row), context, error);
        ok = stmt != nullptr;
        if (ok) {
            (void) sqlite3_bind_double(stmt, 3, (double) windows[i].used);
            int rc = sqlite3_step(stmt);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(stmt);
        }
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

// ---- A conversa ---------------------------------------------------------------------------------

// A conversa do cargo em uso (migração 44): a mais nova dele; sem nenhuma, a mais nova de todas,
// se ela é sem edital (a que montou o primeiro edital; uma sem edital mais velha não volta).
#define DB_SQL_AI_CONVERSATION                                                             \
    "coalesce((SELECT max(id) FROM assistente_conversa WHERE cargo IS (SELECT cargo FROM " \
    "v_escopo)), (SELECT id FROM assistente_conversa WHERE id = (SELECT max(id) FROM "     \
    "assistente_conversa) AND cargo IS NULL))"

bool db_assistant_peek(Db *db, Arena *arena, i64 *last_event, i64 *open_turn, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && last_event != nullptr && open_turn != nullptr &&
           error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao ler o assistente de IA";
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "WITH aberto (id) AS (SELECT max(id) FROM assistente_turno WHERE estado IN ('fila', "
        "'rodando')) "
        "SELECT coalesce((SELECT max(id) FROM assistente_evento), 0), coalesce((SELECT id FROM "
        "aberto), 0), coalesce((SELECT max(id) FROM assistente_turno), 0), coalesce((SELECT "
        "length(texto) FROM assistente_evento WHERE id = (SELECT max(id) FROM assistente_evento "
        "WHERE turno = (SELECT id FROM aberto))), 0)",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW || db_fail_sqlite(db->conn, arena, rc, context, error);
    if (ok) {
        // O maior evento, o maior turno e o tamanho do último evento do turno aberto, juntos: um
        // turno novo (sem evento ainda) muda, e o texto que continua no mesmo evento também.
        u64 mark = (u64) sqlite3_column_int64(stmt, 0);
        mark = mark * 1000003u + (u64) sqlite3_column_int64(stmt, 2);
        mark = mark * 1000003u + (u64) sqlite3_column_int64(stmt, 3);
        *last_event = (i64) (mark & (u64) INT64_MAX);
        *open_turn = sqlite3_column_int64(stmt, 1);
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_turn_row(sqlite3_stmt *stmt, Arena *arena, Db_AssistantTurn *t)
{
    u32 state = 0;
    bool ok =
        db_col_line(stmt, 1, arena, &t->origin) && db_column_utf8(stmt, 2, arena, &t->request) &&
        db_name_index(db_column_view(stmt, 3), DB_TURN_STATE_NAMES, DB_TURN_STATE_COUNT, &state) &&
        db_column_utf8(stmt, 5, arena, &t->answer) && db_column_utf8(stmt, 6, arena, &t->error) &&
        db_col_line(stmt, 7, arena, &t->created_at) &&
        db_col_line(stmt, 8, arena, &t->started_at) && db_col_line(stmt, 9, arena, &t->finished_at);
    t->id = sqlite3_column_int64(stmt, 0);
    t->state = (Db_TurnState) state;
    t->pid = sqlite3_column_int64(stmt, 4);
    return ok;
}

bool db_assistant_load(Db *db, Arena *arena, u32 max_turns, Db_AssistantView *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_AssistantView) {};
    const char *context = "erro ao ler a conversa com o agente";
    if (!db_exec(db->conn, arena, "BEGIN", context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "SELECT c.id, c.tipo, (SELECT count(*) FROM assistente_turno WHERE conversa = c.id) "
        "FROM assistente_conversa AS c WHERE c.id = coalesce((SELECT conversa FROM "
        "assistente_turno WHERE id = (SELECT max(id) FROM assistente_turno WHERE estado IN "
        "('fila', 'rodando'))), " DB_SQL_AI_CONVERSATION ")",
        context, error);
    bool ok = stmt != nullptr;
    int rc = ok ? sqlite3_step(stmt) : SQLITE_ERROR;
    if (ok && rc == SQLITE_ROW) {
        out->conversation = sqlite3_column_int64(stmt, 0);
        ok = db_agent_kind_parse(db_column_view(stmt, 1), &out->kind);
        out->turn_total = (u32) sqlite3_column_int64(stmt, 2);
    } else if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    ok = ok && db_assistant_peek(db, arena, &out->last_event, &out->open_turn, error);
    if (!ok || out->conversation == 0) {
        db_rollback(db->conn); // encerra a leitura
        return ok;
    }
    // Os últimos turnos, do mais velho ao mais novo.
    u32 take = MIN(max_turns, out->turn_total);
    out->turns = PUSH_ARRAY(arena, Db_AssistantTurn, MAX(take, 1u));
    Db_AiValue head[] = {DB_AI_INT(out->conversation), DB_AI_INT(take)};
    stmt = db_ai_prepare(db->conn, arena,
                         "SELECT * FROM (SELECT id, origem, pedido, estado, coalesce(pid, 0), "
                         "coalesce(resposta, ''), coalesce(erro, ''), criado_em, "
                         "coalesce(iniciado_em, ''), coalesce(terminado_em, '') "
                         "FROM assistente_turno WHERE conversa = ?1 ORDER BY id DESC LIMIT ?2) "
                         "ORDER BY id",
                         head, 2, context, error);
    ok = stmt != nullptr;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW && out->turn_count < take) {
        ok = db_turn_row(stmt, arena, &out->turns[out->turn_count]);
        out->turn_count += ok;
    }
    ok = ok && (rc == SQLITE_DONE || rc == SQLITE_ROW ||
                db_fail_sqlite(db->conn, arena, rc, context, error));
    sqlite3_finalize(stmt);
    // Os eventos desses turnos, em ordem.
    i64 first_turn = out->turn_count > 0 ? out->turns[0].id : 0;
    i64 event_count = 0;
    if (ok && out->turn_count > 0) {
        Db_AiValue range[] = {DB_AI_INT(out->conversation), DB_AI_INT(first_turn)};
        stmt = db_ai_prepare(db->conn, arena,
                             "SELECT count(*) FROM assistente_evento AS e JOIN assistente_turno "
                             "AS t ON t.id = e.turno WHERE t.conversa = ?1 AND t.id >= ?2",
                             range, 2, context, error);
        ok = stmt != nullptr && sqlite3_step(stmt) == SQLITE_ROW;
        event_count = ok ? sqlite3_column_int64(stmt, 0) : 0;
        sqlite3_finalize(stmt);
        out->events = PUSH_ARRAY(arena, Db_AssistantEvent, (u64) MAX(event_count, 1));
        stmt = ok ? db_ai_prepare(db->conn, arena,
                                  "SELECT e.id, e.turno, e.tipo, e.texto FROM assistente_evento AS "
                                  "e JOIN assistente_turno AS t ON t.id = e.turno WHERE "
                                  "t.conversa = ?1 AND t.id >= ?2 ORDER BY e.turno, e.id",
                                  range, 2, context, error)
                  : nullptr;
        ok = stmt != nullptr;
        while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW &&
               (i64) out->event_count < event_count) {
            Db_AssistantEvent *e = &out->events[out->event_count];
            u32 kind = 0;
            e->id = sqlite3_column_int64(stmt, 0);
            e->turn = sqlite3_column_int64(stmt, 1);
            ok = db_name_index(db_column_view(stmt, 2), DB_EVENT_KIND_NAMES, DB_EVENT_KIND_COUNT,
                               &kind) &&
                 db_column_utf8(stmt, 3, arena, &e->text);
            e->kind = (Db_EventKind) kind;
            out->event_count += ok;
        }
        ok = ok && (rc == SQLITE_DONE || rc == SQLITE_ROW ||
                    db_fail_sqlite(db->conn, arena, rc, context, error));
        sqlite3_finalize(stmt);
    }
    db_rollback(db->conn); // encerra a leitura
    if (!ok) {
        if (error->len == 0) {
            db_set_failure(db->conn, DB_FAILURE_DATABASE);
            db_fail(arena, error, "%s: a conversa está inconsistente no banco", context);
        }
        return false;
    }
    // Os eventos de cada turno (os dois em ordem).
    u32 e = 0;
    for (u32 t = 0; t < out->turn_count; t++) {
        Db_AssistantTurn *turn = &out->turns[t];
        while (e < out->event_count && out->events[e].turn < turn->id) {
            e++;
        }
        turn->first_event = e;
        while (e < out->event_count && out->events[e].turn == turn->id) {
            e++;
            turn->event_count++;
        }
    }
    return true;
}

// O turno aberto (na fila ou rodando); 0: nenhum.
static bool db_assistant_open(Db *db, Arena *arena, i64 *turn, const char *context, Str8 *error)
{
    return db_query_i64(db->conn, arena,
                        "SELECT coalesce((SELECT max(id) FROM assistente_turno WHERE estado IN "
                        "('fila', 'rodando')), 0)",
                        context, turn, error);
}

// A conversa atual do cargo em uso, nova se não há ou se o agente mudou de tipo. A sem edital que
// o cargo herdou (DB_SQL_AI_CONVERSATION) passa a ser dele.
static bool db_assistant_conversation(Db *db, Arena *arena, Str8 kind, Str8 now, bool fresh,
                                      i64 *conversation, const char *context, Str8 *error)
{
    Db_AiValue values[] = {DB_AI_TEXT(kind)};
    *conversation = 0;
    sqlite3_stmt *stmt = db_ai_prepare(
        db->conn, arena,
        "SELECT id FROM assistente_conversa WHERE id = " DB_SQL_AI_CONVERSATION " AND tipo = ?1",
        values, 1, context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW && !fresh) {
        *conversation = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    if (*conversation != 0) {
        Db_AiValue adopt[] = {DB_AI_INT(*conversation)};
        return db_ai_write(db->conn, arena,
                           "UPDATE assistente_conversa SET cargo = (SELECT cargo FROM v_escopo) "
                           "WHERE id = ?1 AND cargo IS NULL",
                           adopt, 1, nullptr, context, error);
    }
    Db_AiValue row[] = {DB_AI_TEXT(kind), DB_AI_TEXT(now)};
    return db_ai_write(db->conn, arena,
                       "INSERT INTO assistente_conversa (tipo, criada_em, atualizada_em, cargo) "
                       "VALUES (?1, ?2, ?2, (SELECT cargo FROM v_escopo))",
                       row, 2, nullptr, context, error) &&
           db_query_i64(db->conn, arena, "SELECT last_insert_rowid()", context, conversation,
                        error);
}

bool db_assistant_send(Db *db, Arena *arena, Str8 origin, Str8 request, Str8 context_line, Str8 now,
                       i64 *turn, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (turn != nullptr) {
        *turn = 0;
    }
    const char *context = "erro ao enviar o pedido ao agente";
    if (!str8_equal(origin, S8("chat")) && !str8_equal(origin, S8("sugestao")) &&
        !str8_equal(origin, S8("terminal"))) {
        return db_fail(arena, error, "%s: a origem é chat, sugestao ou terminal", context);
    }
    request = str8_trim(request);
    if (!db_ai_text_ok(request, 1, 20000)) {
        return db_fail(arena, error, "%s: o pedido precisa ter de 1 a 20000 bytes de texto",
                       context);
    }
    if (!db_ai_text_ok(context_line, 0, 2000)) {
        return db_fail(arena, error, "%s: o contexto passa de 2000 bytes", context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    i64 open = 0;
    Db_Agent agent = {};
    bool ok = db_assistant_open(db, arena, &open, context, error);
    if (ok && open != 0) {
        ok = db_fail(arena, error, "%s: o agente ainda está no pedido %lld", context,
                     (long long) open);
    }
    if (ok) {
        // O registro, lido dentro da escrita (db_agent_load não abre transação).
        sqlite3_stmt *stmt =
            db_prepare(db->conn, arena, "SELECT tipo, modelo, esforco FROM agente_ia WHERE id = 1",
                       context, error);
        ok = stmt != nullptr;
        if (ok && sqlite3_step(stmt) == SQLITE_ROW) {
            agent.present = db_agent_kind_parse(db_column_view(stmt, 0), &agent.kind);
            agent.model = str8_copy(arena, db_column_view(stmt, 1));
            agent.effort = str8_copy(arena, db_column_view(stmt, 2));
        }
        sqlite3_finalize(stmt);
        if (ok && !agent.present) {
            ok = db_fail(arena, error,
                         "%s: nenhum agente de IA registrado (Configurações › Agente de IA)",
                         context);
        }
    }
    i64 conversation = 0;
    ok = ok && db_assistant_conversation(db, arena, db_agent_kind_name(agent.kind), now, false,
                                         &conversation, context, error);
    Db_AiValue values[] = {DB_AI_INT(conversation), DB_AI_TEXT(origin),
                           DB_AI_TEXT(request),     DB_AI_TEXT(context_line),
                           DB_AI_TEXT(agent.model), DB_AI_TEXT(agent.effort),
                           DB_AI_TEXT(now)};
    ok = ok &&
         db_ai_write(db->conn, arena,
                     "INSERT INTO assistente_turno (conversa, origem, pedido, contexto, estado, "
                     "modelo, esforco, criado_em) VALUES (?1, ?2, ?3, ?4, 'fila', ?5, ?6, ?7)",
                     values, ARRAY_COUNT(values), nullptr, context, error);
    i64 id = 0;
    ok = ok && db_query_i64(db->conn, arena, "SELECT last_insert_rowid()", context, &id, error);
    if (ok && turn != nullptr) {
        *turn = id;
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_assistant_new_conversation(Db *db, Arena *arena, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao começar outra conversa com o agente";
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    i64 open = 0;
    Str8 kind = {};
    bool ok = db_assistant_open(db, arena, &open, context, error);
    if (ok && open != 0) {
        ok = db_fail(arena, error, "%s: o agente ainda está no pedido %lld", context,
                     (long long) open);
    }
    if (ok) {
        sqlite3_stmt *stmt =
            db_prepare(db->conn, arena, "SELECT tipo FROM agente_ia WHERE id = 1", context, error);
        ok = stmt != nullptr;
        if (ok && sqlite3_step(stmt) == SQLITE_ROW) {
            kind = str8_copy(arena, db_column_view(stmt, 0));
        }
        sqlite3_finalize(stmt);
        if (ok && kind.len == 0) {
            ok = db_fail(arena, error, "%s: nenhum agente de IA registrado", context);
        }
    }
    i64 conversation = 0;
    ok = ok && db_assistant_conversation(db, arena, kind, now, true, &conversation, context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_assistant_claim(Db *db, Arena *arena, i64 turn, i64 pid, Str8 now, Db_AssistantRun *out,
                        Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_AssistantRun) {};
    const char *context = "erro ao começar o pedido ao agente";
    if (pid <= 0) {
        return db_fail(arena, error, "%s: o processo é inválido", context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue values[] = {DB_AI_INT(turn)};
    sqlite3_stmt *stmt = db_ai_prepare(
        db->conn, arena,
        "SELECT t.estado, t.conversa, c.tipo, coalesce(c.sessao, ''), t.pedido, t.contexto, "
        "t.modelo, t.esforco, a.comando, a.tipo, a.perfil, a.registrado_em FROM "
        "assistente_turno AS t "
        "JOIN assistente_conversa AS c ON c.id = t.conversa "
        "LEFT JOIN agente_ia AS a ON a.id = 1 WHERE t.id = ?1",
        values, 1, context, error);
    bool ok = stmt != nullptr;
    int rc = ok ? sqlite3_step(stmt) : SQLITE_ERROR;
    // A recusa que nenhum outro processo vai resolver (sem agente, ou outro tipo registrado depois
    // do pedido): o turno sai da fila como erro, com o motivo, em vez de ficar "Começando" para
    // sempre.
    Str8 dead = {0};
    if (ok && rc == SQLITE_DONE) {
        ok = db_fail(arena, error, "%s: não há pedido %lld", context, (long long) turn);
    } else if (ok && rc != SQLITE_ROW) {
        ok = db_fail_sqlite(db->conn, arena, rc, context, error);
    } else if (ok && !str8_equal(db_column_view(stmt, 0), S8("fila"))) {
        Str8 state = db_column_view(stmt, 0);
        ok = db_fail(arena, error, "%s: o pedido %lld está \"%.*s\", não na fila", context,
                     (long long) turn, (int) state.len, (const char *) state.data);
    } else if (ok && sqlite3_column_type(stmt, 8) == SQLITE_NULL) {
        ok = db_fail(arena, error, "%s: nenhum agente de IA registrado", context);
        dead = S8("nenhum agente de IA está configurado agora");
    } else if (ok && !str8_equal(db_column_view(stmt, 2), db_column_view(stmt, 9))) {
        ok = db_fail(arena, error,
                     "%s: o agente registrado mudou de tipo depois do pedido; envie de novo",
                     context);
        dead = S8("outro agente foi configurado depois deste pedido; envie de novo");
    } else if (ok) {
        out->turn = turn;
        out->conversation = sqlite3_column_int64(stmt, 1);
        ok = db_agent_kind_parse(db_column_view(stmt, 2), &out->kind) &&
             db_col_line(stmt, 3, arena, &out->session) &&
             db_column_utf8(stmt, 4, arena, &out->request) &&
             db_column_utf8(stmt, 5, arena, &out->context) &&
             db_col_line(stmt, 6, arena, &out->model) &&
             db_col_line(stmt, 7, arena, &out->effort) &&
             db_col_line(stmt, 8, arena, &out->command) &&
             db_agent_profile_parse(db_column_view(stmt, 10), &out->profile) &&
             db_col_line(stmt, 11, arena, &out->registered_at);
        if (!ok) {
            db_fail(arena, error, "%s: o pedido está inconsistente no banco", context);
        }
    }
    sqlite3_finalize(stmt);
    if (dead.len > 0) {
        Str8 refused = str8_copy(arena, *error);
        Db_AiValue fail[] = {DB_AI_INT(turn), DB_AI_TEXT(dead), DB_AI_TEXT(now)};
        bool wrote = db_ai_write(db->conn, arena,
                                 "UPDATE assistente_turno SET estado = 'erro', erro = ?2, "
                                 "terminado_em = max(?3, criado_em) WHERE id = ?1 AND estado = "
                                 "'fila'",
                                 fail, ARRAY_COUNT(fail), nullptr, context, error);
        (void) db_crono_end_write(db->conn, arena, wrote, context, error);
        *error = refused;
        return false;
    }
    Db_AiValue start[] = {DB_AI_INT(turn), DB_AI_INT(pid), DB_AI_TEXT(now)};
    ok = ok && db_ai_write(db->conn, arena,
                           "UPDATE assistente_turno SET estado = 'rodando', pid = ?2, iniciado_em "
                           "= ?3 WHERE id = ?1",
                           start, 3, nullptr, context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

// O começo de `text` com até `chars` caracteres (pontos de código, como o length() do SQLite
// conta o texto); `text` é UTF-8 válido.
static Str8 db_ai_take_chars(Str8 text, u64 chars)
{
    u64 seen = 0;
    for (u64 i = 0; i < text.len; i++) {
        if ((text.data[i] & 0xC0u) != 0x80u && seen++ == chars) {
            return str8(text.data, i);
        }
    }
    return text;
}

bool db_assistant_event(Db *db, Arena *arena, i64 turn, Db_EventKind kind, Str8 text, bool append,
                        Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && kind < DB_EVENT_KIND_COUNT && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o que o agente fez";
    if (text.len == 0) {
        return true;
    }
    if (text.len > DB_AI_EVENT_TEXT) {
        return db_fail(arena, error, "%s: o texto passa de %llu MB", context,
                       (unsigned long long) (DB_AI_EVENT_TEXT / MB(1)));
    }
    if (!db_ai_text_ok(text, 1, DB_AI_EVENT_TEXT)) {
        return db_fail(arena, error, "%s: o texto não é UTF-8 (ou tem o caractere nulo)", context);
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Str8 kind_name = db_event_kind_name(kind);
    bool ok = true;
    // Junto do último, quando ele é do mesmo tipo, até o limite dele; o que não cabe vai em eventos
    // novos, cada um até o limite (contado em caracteres, nunca no meio de um).
    if (append) {
        sqlite3_stmt *stmt =
            db_prepare(db->conn, arena,
                       "SELECT id, length(texto) FROM assistente_evento WHERE id = (SELECT max(id) "
                       "FROM assistente_evento WHERE turno = ?1) AND tipo = ?2",
                       context, error);
        ok = stmt != nullptr;
        i64 last = 0;
        u64 used = 0;
        if (ok) {
            sqlite3_bind_int64(stmt, 1, turn);
            db_bind_text(stmt, 2, kind_name);
            int rc = sqlite3_step(stmt);
            if (rc == SQLITE_ROW) {
                last = sqlite3_column_int64(stmt, 0);
                used = (u64) MAX(sqlite3_column_int64(stmt, 1), 0);
            } else if (rc != SQLITE_DONE) {
                ok = db_fail_sqlite(db->conn, arena, rc, context, error);
            }
            sqlite3_finalize(stmt);
        }
        if (ok && last > 0 && used < DB_AI_EVENT_MAX) {
            Str8 head = db_ai_take_chars(text, DB_AI_EVENT_MAX - used);
            Db_AiValue values[] = {DB_AI_INT(last), DB_AI_TEXT(head)};
            ok = db_ai_write(db->conn, arena,
                             "UPDATE assistente_evento SET texto = texto || ?2 WHERE id = ?1",
                             values, ARRAY_COUNT(values), nullptr, context, error);
            text = str8_skip(text, head.len);
        }
    }
    while (ok && text.len > 0) {
        Str8 piece = db_ai_take_chars(text, DB_AI_EVENT_MAX);
        Db_AiValue values[] = {DB_AI_INT(turn), DB_AI_TEXT(kind_name), DB_AI_TEXT(piece),
                               DB_AI_TEXT(now)};
        ok = db_ai_write(db->conn, arena,
                         "INSERT INTO assistente_evento (turno, tipo, texto, criado_em) VALUES "
                         "(?1, ?2, ?3, ?4)",
                         values, ARRAY_COUNT(values), nullptr, context, error);
        text = str8_skip(text, piece.len);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_assistant_set_session(Db *db, Arena *arena, i64 conversation, Str8 session, Str8 now,
                              Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a sessão do agente";
    if (!db_ai_line_ok(session, 1, 200)) {
        return db_fail(arena, error, "%s: a sessão precisa ter de 1 a 200 bytes", context);
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue values[] = {DB_AI_INT(conversation), DB_AI_TEXT(session), DB_AI_TEXT(now)};
    bool ok = db_ai_write(db->conn, arena,
                          "UPDATE assistente_conversa SET sessao = ?2, atualizada_em = "
                          "max(atualizada_em, ?3) WHERE id = ?1",
                          values, 3, nullptr, context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_assistant_abandon(Db *db, Arena *arena, i64 turn, Str8 reason, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao desistir do pedido ao agente";
    reason = str8_clip(reason, 4000);
    if (reason.len == 0 || !db_ai_text_ok(reason, 1, 4000)) {
        return db_fail(arena, error, "%s: o motivo não é texto", context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue values[] = {DB_AI_INT(turn), DB_AI_TEXT(reason), DB_AI_TEXT(now)};
    bool ok = db_ai_write(db->conn, arena,
                          "UPDATE assistente_turno SET estado = 'erro', erro = ?2, terminado_em = "
                          "max(?3, criado_em) WHERE id = ?1 AND estado = 'fila'",
                          values, ARRAY_COUNT(values), nullptr, context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_assistant_finish(Db *db, Arena *arena, i64 turn, Db_TurnState state, Str8 answer,
                         Str8 reason, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao terminar o pedido ao agente";
    if (state != DB_TURN_CONCLUIDO && state != DB_TURN_ERRO && state != DB_TURN_CANCELADO) {
        return db_fail(arena, error, "%s: o fim é concluido, erro ou cancelado", context);
    }
    if (state == DB_TURN_ERRO && reason.len == 0) {
        reason = S8("o agente parou sem dizer por quê");
    }
    reason = str8_clip(reason, 4000);
    answer = str8_clip(answer, 200000);
    if (!db_ai_text_ok(answer, 0, 200000) || !db_ai_text_ok(reason, 0, 4000)) {
        return db_fail(arena, error, "%s: a resposta ou o motivo não é texto", context);
    }
    if (!db_crono_check_at(db->conn, arena, now, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Db_AiValue values[] = {
        DB_AI_INT(turn),
        DB_AI_TEXT(db_turn_state_name(state)),
        answer.len > 0 ? DB_AI_TEXT(answer) : DB_AI_NULL,
        state == DB_TURN_ERRO ? DB_AI_TEXT(reason) : DB_AI_NULL,
        DB_AI_TEXT(now),
    };
    bool ok = db_ai_write(db->conn, arena,
                          "UPDATE assistente_turno SET estado = ?2, resposta = substr(?3, 1, "
                          "200000), erro = substr(?4, 1, 4000), terminado_em = max(?5, criado_em) "
                          "WHERE id = ?1 AND estado IN ('fila', 'rodando')",
                          values, ARRAY_COUNT(values), nullptr, context, error);
    Db_AiValue touch[] = {DB_AI_INT(turn), DB_AI_TEXT(now)};
    ok = ok && db_ai_write(db->conn, arena,
                           "UPDATE assistente_conversa SET atualizada_em = max(atualizada_em, ?2) "
                           "WHERE id = (SELECT conversa FROM assistente_turno WHERE id = ?1)",
                           touch, 2, nullptr, context, error);
    return db_crono_end_write(db->conn, arena, ok, context, error);
}
