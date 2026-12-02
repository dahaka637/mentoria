// db_import.c — a conferência de um arquivo JSON de importação (comum ao edital e ao cronograma),
// o formato dele (db_json_format) e a importação de um edital (db_import_edital; o formato em
// brain/API/conteudo/edital.md).
//
// O C confere só o que vem antes do JSON: tamanho, bytes nulos, UTF-8 e a sintaxe (pelo próprio
// SQLite, com linha e coluna do erro). Validação do conteúdo e gravação são SQL, em
// db_importar.sql: o C roda o script numa transação; as falhas que ele aponta vão para o relatório
// (db_last_import_report) e a primeira, para `error`.

static const u8 DB_SQL_IMPORTAR[] = {
#embed "db_importar.sql"
};

// Linha (a partir de 1) do byte `offset` de `text`.
static u32 db_line_of(Str8 text, u64 offset)
{
    u32 line = 1;
    for (u64 i = 0; i < offset && i < text.len; i++) {
        if (text.data[i] == '\n') {
            line++;
        }
    }
    return line;
}

// Byte em que começa a primeira sequência que não é UTF-8 válido; text.len se não houver.
static u64 db_utf8_error_at(Str8 text)
{
    for (u64 i = 0; i < text.len;) {
        UTF8Decode decoded = utf8_decode(text.data + i, text.len - i);
        // U+FFFD sai tanto de uma sequência inválida quanto do próprio U+FFFD (EF BF BD).
        bool replacement = decoded.size == 3 && text.data[i] == 0xEFu &&
                           text.data[i + 1] == 0xBFu && text.data[i + 2] == 0xBDu;
        if (decoded.codepoint == UTF8_REPLACEMENT_CHAR && !replacement) {
            return i;
        }
        i += decoded.size;
    }
    return text.len;
}

// Linha e coluna (a partir de 1) do caractere `position` (a partir de 1, como em
// json_error_position) de `text`, que é UTF-8 válido. Devolve false quando `position` passa do
// último caractere.
static bool db_text_position(Str8 text, i64 position, u32 *line, u32 *column)
{
    *line = 1;
    *column = 1;
    i64 counted = 0;
    for (u64 i = 0; i < text.len; i++) {
        u8 byte = text.data[i];
        if ((byte & 0xC0u) == 0x80u) {
            continue; // continuação de um caractere já contado
        }
        if (++counted == position) {
            return true;
        }
        if (byte == '\n') {
            (*line)++;
            *column = 1;
        } else {
            (*column)++;
        }
    }
    return false;
}

// Confere a sintaxe com o SQLite (JSON padrão, RFC 8259) e descreve o primeiro erro com linha e
// coluna. json_error_position conta caracteres a partir de 1, mas quando o valor principal está
// certo e há texto depois dele o SQLite não sabe onde: a posição devolvida é lixo de antes do
// fim do valor. Por isso o texto é conferido também dentro de uma lista aberta ("[" + texto):
// lá dentro, o texto que sobra é um erro comum, com posição. Um erro dentro do valor principal
// sai na mesma posição nas duas conferências (deslocada de um caractere); o texto que sobra sai
// depois da posição sem a lista, ou some quando ele fecha a lista ("{}]").
static bool db_import_check_syntax(sqlite3 *conn, Arena *arena, Str8 json, Str8 *error)
{
    const char *context = "erro ao conferir o JSON";
    sqlite3_stmt *stmt =
        db_prepare(conn, arena,
                   "SELECT json_valid(?1), json_error_position(?1), json_error_position('[' || ?1)",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        db_fail_sqlite(conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
        return false;
    }
    bool valid = sqlite3_column_int(stmt, 0) == 1;
    i64 alone = sqlite3_column_int64(stmt, 1);
    i64 in_list = sqlite3_column_int64(stmt, 2) - 1; // 0 vira -1: válido dentro da lista
    sqlite3_finalize(stmt);
    if (valid) {
        return true;
    }
    if (alone <= 0) {
        // Válido só como JSON5: comentário, vírgula sobrando, aspas simples...
        return db_fail(arena, error,
                       "o arquivo usa recursos do JSON5 (comentário, vírgula sobrando, aspas "
                       "simples...); o formato é JSON padrão");
    }
    u32 line = 0;
    u32 column = 0;
    if (in_list < 0 || in_list > alone) {
        const char *message = "JSON inválido: há texto depois do fim do objeto principal";
        if (in_list > 0 && db_text_position(json, in_list, &line, &column)) {
            return db_fail(arena, error, "%s (linha %u, coluna %u)", message, line, column);
        }
        return db_fail(arena, error, "%s", message);
    }
    if (!db_text_position(json, alone, &line, &column)) {
        return db_fail(arena, error, "JSON inválido: o arquivo acaba no meio (linha %u)", line);
    }
    return db_fail(arena, error, "JSON inválido na linha %u, coluna %u", line, column);
}

// Confere o arquivo antes do SQL da importação: tamanho, byte nulo, UTF-8 e sintaxe. A marca de
// ordem de bytes do UTF-8 (editores do Windows) não faz parte do JSON: sai de `*json`.
static bool db_check_json_text(sqlite3 *conn, Arena *arena, Str8 *json, Str8 *error)
{
    ASSERT(json->data != nullptr || json->len == 0);
    if (str8_starts_with(*json, S8("\xEF\xBB\xBF"))) {
        *json = str8_skip(*json, 3);
    }
    // Sem dados (nulo) é o mesmo que vazio: daqui em diante, `json->data` existe.
    if (json->data == nullptr || str8_trim(*json).len == 0) {
        return db_fail(arena, error, "o arquivo está vazio");
    }
    if (json->len > DB_IMPORT_MAX_BYTES) {
        return db_fail(arena, error, "o arquivo tem %llu bytes (máximo %llu)",
                       (unsigned long long) json->len, (unsigned long long) DB_IMPORT_MAX_BYTES);
    }
    // Com um byte nulo no meio, o leitor de JSON do SQLite pararia nele e aceitaria só o começo.
    const u8 *nul = memchr(json->data, 0, json->len);
    if (nul != nullptr) {
        return db_fail(arena, error, "o arquivo tem um byte nulo na linha %u",
                       db_line_of(*json, (u64) (nul - json->data)));
    }
    u64 bad = db_utf8_error_at(*json);
    if (bad < json->len) {
        return db_fail(arena, error, "o arquivo não está em UTF-8 (linha %u)",
                       db_line_of(*json, bad));
    }
    return db_import_check_syntax(conn, arena, *json, error);
}

// db_check_json_text com a falha no relatório: o arquivo inteiro (código "arquivo", sem caminho).
static bool db_check_json(Db *db, Arena *arena, Str8 *json, Str8 *error)
{
    if (db_check_json_text(db->conn, arena, json, error)) {
        return true;
    }
    if (db->failure == DB_FAILURE_DATA) { // não uma falha do próprio SQLite
        db_report_failure(db, arena, (Str8) {}, S8("arquivo"), *error);
    }
    return false;
}

// ---- O cargo de um arquivo -------------------------------------------------------------------
// brain/API/banco-de-dados.md, "O cargo e o escopo": um arquivo trata de um cargo só. Ele diz qual
// em "cargo" (opcional); sem o campo, vale o da primeira chave citada que diz o cargo (um item do
// edital, um material, uma questão, uma bateria, um simulado, uma observação); sem nenhuma, o cargo
// em uso (o ativo). Estas consultas (?1 = o arquivo, já conferido) só acham o cargo: cada script
// confere que tudo o que o arquivo cita é dele, com o código "edital", e grava nele. Descem só por
// objetos e listas (um valor de outro tipo no lugar é falha da forma, que o script aponta).

// A raiz: o cargo do campo "cargo", se existe.
#define DB_SQL_CARGO_RAIZ                                                            \
    "SELECT c.chave AS cargo FROM a JOIN cargo AS c ON c.chave = a.j ->> '$.cargo' " \
    "WHERE json_type(a.j, '$.cargo') = 'text' "

// O cargo de uma chave do edital que talvez já não exista no edital (um material ou uma questão
// cujo item saiu numa reimportação): o cargo cuja chave começa a dela.
#define DB_SQL_CARGO_DA(item) \
    "JOIN cargo AS c ON " item " > c.chave || '/' AND " item " < c.chave || '0' "

static const char DB_SQL_CARGO_CRONOGRAMA[] =
    "WITH a (j) AS (SELECT jsonb(?1)), "
    "bloco (b) AS (SELECT b.value FROM a, jsonb_each(a.j, '$.dias') AS d, "
    "jsonb_each(iif(d.type = 'object', d.value, NULL), '$.blocos') AS b WHERE b.type = 'object') "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT i.cargo FROM bloco, jsonb_each(bloco.b, '$.edital') AS e "
    "JOIN item AS i ON i.chave = e.value WHERE e.type = 'text' "
    "UNION ALL SELECT c.chave FROM bloco, jsonb_each(bloco.b, '$.materiais') AS e "
    "JOIN material AS m ON m.chave = e.value " DB_SQL_CARGO_DA(
        "m.item") "WHERE e.type = 'text' "
                  "UNION ALL SELECT t.cargo FROM bloco, jsonb_each(bloco.b, '$.baterias') AS e "
                  "JOIN bateria_todos AS t ON t.chave = e.value WHERE e.type = 'text' "
                  "UNION ALL SELECT t.cargo FROM bloco JOIN bateria_todos AS t ON t.chave = "
                  "bloco.b ->> "
                  "'$.bateria' "
                  "UNION ALL SELECT t.cargo FROM bloco JOIN simulado_todos AS t ON t.chave = "
                  "bloco.b ->> "
                  "'$.simulado') LIMIT 1";

static const char DB_SQL_CARGO_MATERIAIS[] =
    "WITH a (j) AS (SELECT jsonb(?1)), "
    "m (o) AS (SELECT e.value FROM a, jsonb_each(a.j, '$.materiais') AS e WHERE e.type = 'object') "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT i.cargo FROM m JOIN item AS i ON i.chave = m.o ->> '$.item' "
    "UNION ALL SELECT c.chave FROM m JOIN material AS x ON x.chave = m.o ->> "
    "'$.chave' " DB_SQL_CARGO_DA("x.item") ") LIMIT 1";

static const char DB_SQL_CARGO_NOTAS[] =
    "WITH a (j) AS (SELECT jsonb(?1)) "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT i.cargo FROM a, jsonb_each(a.j, '$.notas') AS n, "
    "jsonb_each(iif(n.type = 'object', n.value, NULL), '$.itens') AS e "
    "JOIN item AS i ON i.chave = iif(e.type = 'object', e.value ->> '$.item', NULL) "
    "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, '$.notas') AS n "
    "JOIN nota_item AS p ON p.nota = iif(n.type = 'object', n.value ->> '$.chave', NULL) "
    "AND p.principal " DB_SQL_CARGO_DA(
        "p.item") "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, '$.apagar') AS e "
                  "JOIN nota_item AS p ON p.nota = e.value AND p.principal " DB_SQL_CARGO_DA(
                      "p.item") ") LIMIT 1";

// As questões citadas por chave (as das baterias, dos simulados e do apagar): o item principal.
#define DB_SQL_CARGO_QUESTOES_DE(lista)                                     \
    "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, '" lista "') AS o, "  \
    "jsonb_each(iif(o.type = 'object', o.value, NULL), '$.questoes') AS e " \
    "JOIN questao_item AS p ON p.questao = e.value AND p.principal " DB_SQL_CARGO_DA("p.item")

static const char DB_SQL_CARGO_QUESTOES[] =
    "WITH a (j) AS (SELECT jsonb(?1)) "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT i.cargo FROM a, jsonb_each(a.j, '$.questoes') AS q, "
    "jsonb_each(iif(q.type = 'object', q.value, NULL), '$.itens') AS e "
    "JOIN item AS i ON i.chave = e.value WHERE e.type = 'text' "
    "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, '$.questoes') AS q "
    "JOIN questao_item AS p ON p.questao = iif(q.type = 'object', q.value ->> '$.chave', NULL) "
    "AND p.principal " DB_SQL_CARGO_DA(
        "p.item") "UNION ALL SELECT t.cargo FROM a, jsonb_each(a.j, '$.baterias') AS o "
                  "JOIN bateria_todos AS t ON t.chave = iif(o.type = 'object', o.value ->> "
                  "'$.chave', NULL) "
                  "UNION ALL SELECT t.cargo FROM a, jsonb_each(a.j, '$.simulados') AS o "
                  "JOIN simulado_todos AS t ON t.chave = iif(o.type = 'object', o.value ->> "
                  "'$.chave', NULL) " DB_SQL_CARGO_QUESTOES_DE("$.baterias")
                      DB_SQL_CARGO_QUESTOES_DE(
                          "$.simulados") "UNION ALL SELECT c.chave FROM a, jsonb_each(a.j, "
                                         "'$.apagar.questoes') AS e "
                                         "JOIN questao_item AS p ON p.questao = e.value AND "
                                         "p.principal " DB_SQL_CARGO_DA("p.item") ") LIMIT 1";

static const char DB_SQL_CARGO_OBSERVACOES[] =
    "WITH a (j) AS (SELECT jsonb(?1)) "
    "SELECT cargo FROM (" DB_SQL_CARGO_RAIZ
    "UNION ALL SELECT t.cargo FROM a, jsonb_each(a.j, '$.observacoes') AS o "
    "JOIN observacao_todos AS t ON t.chave = iif(o.type = 'object', o.value ->> '$.chave', NULL)"
    ") LIMIT 1";

// O edital: o cargo que o arquivo acabou de gravar (consultado depois do script).
static const char DB_SQL_CARGO_EDITAL[] =
    "WITH a (j) AS (SELECT jsonb(?1)) SELECT c.chave AS cargo FROM a "
    "JOIN cargo AS c ON c.chave = (a.j ->> '$.edital.chave') || '/' || (a.j ->> '$.cargo.chave')";

static const char DB_SQL_CARGO_CONCLUSOES[] =
    "WITH a (j) AS (SELECT jsonb(?1)) SELECT cargo FROM (" DB_SQL_CARGO_RAIZ ")";

// Começo de uma importação, já com a trava de escrita: o cargo do arquivo (`sql`, uma das consultas
// acima, sobre `json`) passa a ser o cargo em uso da conexão quando não é o de agora (`*switched`).
// A volta é db_import_scope_end; numa falha, o ROLLBACK da importação desfaz a troca sozinho.
static bool db_import_scope_begin(Db *db, Arena *arena, const char *sql, Str8 json,
                                  const char *context, bool *switched, Str8 *error)
{
    *switched = false;
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        str8_to_cstr(arena, str8_fmt(arena,
                                     "SELECT cargo, cargo IS NOT (SELECT cargo FROM v_escopo) "
                                     "FROM (%s) WHERE cargo IS NOT NULL",
                                     sql)),
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    Str8 cargo = {};
    if (rc == SQLITE_ROW && sqlite3_column_int(stmt, 1) != 0) {
        cargo = str8_copy(arena, db_column_view(stmt, 0)); // uma chave de cargo do banco
    }
    bool ok = rc == SQLITE_ROW || rc == SQLITE_DONE ||
              db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && cargo.len > 0) {
        ok = db_scope_views(db, arena, cargo, context, error);
        *switched = ok;
    }
    return ok;
}

// O fim de uma importação que deu certo, antes do COMMIT: o cargo em uso de antes da importação.
static bool db_import_scope_end(Db *db, Arena *arena, bool switched, const char *context,
                                Str8 *error)
{
    return !switched || db_scope_views(db, arena, str8(db->scope, db->scope_len), context, error);
}

bool db_json_format(Db *db, Arena *arena, Str8 json, Str8 *format, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && format != nullptr && error != nullptr);
    db_call_begin(db, error);
    *format = (Str8) {};
    if (!db_check_json(db, arena, &json, error)) {
        return false;
    }
    // As mesmas mensagens da validação das importações.
    const char *context = "erro ao ler o formato do arquivo";
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "SELECT json_type(?1), json_type(?1, '$.formato'), "
                                    "?1 ->> '$.formato'",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    Str8 path = {};
    Str8 code = {};
    Str8 message = {};
    if (rc != SQLITE_ROW) {
        db_fail_sqlite(db->conn, arena, rc, context, error);
    } else if (!str8_equal(db_column_view(stmt, 0), S8("object"))) {
        code = S8("arquivo");
        message = S8("o arquivo precisa ser um objeto JSON ({ ... })");
    } else if (sqlite3_column_type(stmt, 1) == SQLITE_NULL) {
        path = S8("formato");
        code = S8("ausente");
        message = S8("campo obrigatório ausente");
    } else if (!str8_equal(db_column_view(stmt, 1), S8("text"))) {
        path = S8("formato");
        code = S8("tipo");
        message = S8("precisa ser um texto");
    } else {
        *format = str8_copy(arena, db_column_view(stmt, 2));
    }
    sqlite3_finalize(stmt);
    if (code.len > 0) {
        db_report_failure(db, arena, path, code, message);
        *error = path.len == 0
                     ? message
                     : str8_fmt(arena, "%.*s: %.*s", (int) path.len, (const char *) path.data,
                                (int) message.len, (const char *) message.data);
    }
    return rc == SQLITE_ROW && code.len == 0;
}

bool db_import_edital(Db *db, Arena *arena, Str8 json, Db_ImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (stats != nullptr) {
        *stats = (Db_ImportStats) {};
    }
    if (!db_check_json(db, arena, &json, error)) {
        return false;
    }

    const char *context = "erro ao importar o edital";
    // shortcut: a validação (passos 1 e 2 de db_importar.sql, que não leem o banco principal)
    // roda com a trava de escrita presa: o edital real leva ~13 ms ao todo, mas um de 5000 itens
    // com textos longos, ~1 s, mais que o busy_timeout do app aberto. Partir o script e validar
    // antes do BEGIN IMMEDIATE se editais desse tamanho aparecerem.
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Str8 script = str8(DB_SQL_IMPORTAR, sizeof(DB_SQL_IMPORTAR));
    // O diário do que mudou vai com o cargo do arquivo, que só existe depois do script.
    bool switched = false;
    if (!db_run_script(db->conn, arena, script, json, (Str8) {}, context, db, error) ||
        !db_import_scope_begin(db, arena, DB_SQL_CARGO_EDITAL, json, context, &switched, error) ||
        !db_import_objects(db, arena, context, error) ||
        !db_import_scope_end(db, arena, switched, context, error)) {
        db_rollback(db->conn); // desfaz também as tabelas temporárias do script
        return false;
    }

    if (stats != nullptr) {
        sqlite3_stmt *stmt = db_prepare(
            db->conn, arena,
            "SELECT c.chave, c.nome, "
            "(SELECT count(*) FROM item WHERE cargo = c.chave AND pai IS NULL), "
            "(SELECT count(*) FROM item WHERE cargo = c.chave), "
            "(SELECT count(*) FROM item AS i WHERE i.cargo = c.chave "
            "AND NOT EXISTS (SELECT 1 FROM item AS f WHERE f.pai = i.chave)) "
            "FROM cargo AS c "
            "WHERE c.chave = (?1 ->> '$.edital.chave') || '/' || (?1 ->> '$.cargo.chave')",
            context, error);
        if (stmt == nullptr) {
            db_rollback(db->conn);
            return false;
        }
        db_bind_text(stmt, 1, json);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            stats->cargo_key = str8_copy(arena, db_column_view(stmt, 0));
            stats->cargo_name = str8_copy(arena, db_column_view(stmt, 1));
            stats->materias = (u32) sqlite3_column_int64(stmt, 2);
            stats->itens = (u32) sqlite3_column_int64(stmt, 3);
            stats->folhas = (u32) sqlite3_column_int64(stmt, 4);
        } else {
            // O cargo acabou de ser gravado nesta transação; sem ele, algo está muito errado.
            db_fail_sqlite(db->conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
        }
        sqlite3_finalize(stmt);
        if (rc != SQLITE_ROW) {
            db_rollback(db->conn);
            return false;
        }
    }
    return db_commit(db->conn, arena, context, error);
}
