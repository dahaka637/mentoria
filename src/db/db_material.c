// db_material.c — os materiais de estudo (ver a seção "Materiais" de db.h; o formato e o
// guia dos agentes em brain/API/conteudo/materiais.md): as regras de link
// (db_youtube_id e db_material_link_problem), a importação (db_import_materiais), a leitura para a
// tela (db_load_material_overview, db_load_material_materia), o progresso
// (db_set_material_studied), o cadastro do dono (db_save_material, db_delete_material,
// db_restore_material) e o cache do YouTube (db_youtube_queue, db_youtube_store, db_youtube_get).
//
// As duas regras de link são C puro, para o popup conferir a cada tecla sem banco, e entram no SQL
// da importação e do cadastro como funções da conexão (youtube_id, link_problema): uma
// implementação só. Elas são SQLITE_DIRECTONLY (nunca no esquema): as visões e os CHECKs não
// dependem delas e abrem no sqlite3 dos agentes. A importação é SQL, em
// db_importar_materiais.sql, como a do cronograma. A leitura é pelas visões dos agentes
// (v_material_materia, v_material), numa transação de leitura, e confere o que vem do banco (um
// agente pode editá-lo com o sqlite3): banco inconsistente vira erro, nunca memória errada.

static const u8 DB_SQL_IMPORTAR_MATERIAIS[] = {
#embed "db_importar_materiais.sql"
};

// ---- Regras de link (C puro) -----------------------------------------------------------------

#define DB_LINK_SCHEME                                                                         \
    "o link precisa começar com http:// ou https://, ou ser o caminho completo de um arquivo " \
    "(/home/... ou C:\\...)"
#define DB_LINK_FILE "use o caminho do arquivo (/home/... ou C:\\...), não um endereço file://"
#define DB_LINK_ADDRESS                                                                       \
    "o endereço do site está incompleto ou inválido (depois de https:// vem o domínio, como " \
    "www.planalto.gov.br)"
#define DB_LINK_SPACE "o link tem espaço; num endereço da web, o espaço vira %20"
#define DB_LINK_PROGRAM \
    "o arquivo é um programa (.exe, .bat, .sh...): um material é para ler ou assistir"
#define DB_LINK_OWN                                                                              \
    "o material feito pelo agente é o PDF em brain/materiais: materiais/<nome>.pdf (o nome sem " \
    "pasta, terminado em .pdf)"
// O começo do link de um material feito pelo agente (db_material_own) e a origem dele na tela.
#define DB_LINK_OWN_PREFIX "materiais/"
#define DB_LINK_OWN_ORIGIN "Feito pelo agente"

// Extensões de programa (em minúsculas): um material nunca roda nada ao ser aberto. A plataforma
// confere de novo antes de abrir.
static const char *const DB_PROGRAM_EXTENSIONS[] = {
    "exe", "msi", "bat", "cmd", "com", "scr", "pif", "cpl", "ps1",     "vbs",      "vbe", "js",
    "jse", "wsf", "wsh", "hta", "lnk", "reg", "jar", "sh",  "desktop", "appimage", "run",
};

static u8 db_ascii_lower(u8 c) { return c >= 'A' && c <= 'Z' ? (u8) (c + ('a' - 'A')) : c; }

static bool db_is_ascii_alnum(u8 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// `text` começa por `lower` (ASCII minúsculo), sem diferença de maiúsculas.
static bool db_starts_with_nocase(Str8 text, Str8 lower)
{
    if (text.len < lower.len) {
        return false;
    }
    for (u64 i = 0; i < lower.len; i++) {
        if (db_ascii_lower(text.data[i]) != lower.data[i]) {
            return false;
        }
    }
    return true;
}

static bool db_equal_nocase(Str8 text, Str8 lower)
{
    return text.len == lower.len && db_starts_with_nocase(text, lower);
}

// Posição do primeiro byte de `text` que está em `set` (bytes ASCII); text.len se nenhum.
static u64 db_find_any(Str8 text, const char *set)
{
    for (u64 i = 0; i < text.len; i++) {
        for (const char *s = set; *s != '\0'; s++) {
            if (text.data[i] == (u8) *s) {
                return i;
            }
        }
    }
    return text.len;
}

// O que vem depois de "http://" ou "https://" (sem diferença de maiúsculas); false se o link não
// começa assim.
static bool db_http_rest(Str8 link, Str8 *rest)
{
    if (db_starts_with_nocase(link, S8("https://"))) {
        *rest = str8_skip(link, 8);
        return true;
    }
    if (db_starts_with_nocase(link, S8("http://"))) {
        *rest = str8_skip(link, 7);
        return true;
    }
    return false;
}

// De `min` a `max` caracteres de [A-Za-z0-9_-], o alfabeto dos ids do YouTube.
static bool db_is_youtube_text(Str8 s, u64 min, u64 max)
{
    if (s.len < min || s.len > max) {
        return false;
    }
    for (u64 i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        if (!db_is_ascii_alnum(c) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

static bool db_is_video_id(Str8 s) { return db_is_youtube_text(s, 11, 11); }

// As listas "mix" (RD...) mudam a cada visita: não servem de material.
static bool db_is_playlist_id(Str8 s)
{
    return db_is_youtube_text(s, 12, 64) && !str8_starts_with(s, S8("RD"));
}

// O valor do primeiro parâmetro `name` com "=" na consulta `query` ("a=1&b=2"), sem decodificar
// "%" (um id nunca tem "%").
static bool db_query_param(Str8 query, Str8 name, Str8 *value)
{
    for (u64 start = 0; start <= query.len;) {
        u64 end = start + db_find_any(str8_skip(query, start), "&");
        Str8 part = str8_substr(query, start, end);
        u64 equal = db_find_any(part, "=");
        if (equal < part.len && str8_equal(str8_prefix(part, equal), name)) {
            *value = str8_skip(part, equal + 1);
            return true;
        }
        start = end + 1;
    }
    return false;
}

// O primeiro segmento de `path` depois de `prefix` (até a próxima '/').
static Str8 db_path_segment(Str8 path, Str8 prefix)
{
    Str8 rest = str8_skip(path, prefix.len);
    return str8_prefix(rest, db_find_any(rest, "/"));
}

// O vídeo de /shorts/<id>, /embed/<id>, /live/<id> ou /v/<id>; vazio se o caminho é outro.
static Str8 db_youtube_video_path(Str8 path, bool embed_only)
{
    static const char *const prefixes[] = {"/embed/", "/shorts/", "/live/", "/v/"};
    for (u32 i = 0; i < (embed_only ? 1u : ARRAY_COUNT(prefixes)); i++) {
        Str8 prefix = str8_cstr(prefixes[i]);
        if (str8_starts_with(path, prefix)) {
            Str8 id = db_path_segment(path, prefix);
            return db_is_video_id(id) ? id : (Str8) {};
        }
    }
    return (Str8) {};
}

Str8 db_youtube_id(Str8 link, bool *playlist)
{
    if (playlist != nullptr) {
        *playlist = false;
    }
    Str8 rest = {};
    if (!db_http_rest(link, &rest)) {
        return (Str8) {};
    }
    // Autoridade até '/', '?' ou '#'; com usuário ou porta, não é do YouTube.
    u64 end = db_find_any(rest, "/?#");
    Str8 host = str8_prefix(rest, end);
    if (db_find_any(host, "@:") < host.len) {
        return (Str8) {};
    }
    Str8 tail = str8_skip(rest, end);
    tail = str8_prefix(tail, db_find_any(tail, "#"));
    u64 mark = db_find_any(tail, "?");
    Str8 path = str8_prefix(tail, mark);
    Str8 query = mark < tail.len ? str8_skip(tail, mark + 1) : (Str8) {};

    Str8 id = {};
    bool list = false;
    Str8 value = {};
    if (db_equal_nocase(host, S8("youtu.be"))) {
        id = str8_starts_with(path, S8("/")) ? db_path_segment(path, S8("/")) : (Str8) {};
        id = db_is_video_id(id) ? id : (Str8) {};
    } else if (db_equal_nocase(host, S8("youtube.com")) ||
               db_equal_nocase(host, S8("www.youtube.com")) ||
               db_equal_nocase(host, S8("m.youtube.com")) ||
               db_equal_nocase(host, S8("music.youtube.com"))) {
        bool watch = str8_equal(path, S8("/watch")) || str8_equal(path, S8("/watch/"));
        bool playlist_page =
            str8_equal(path, S8("/playlist")) || str8_equal(path, S8("/playlist/"));
        if (watch && db_query_param(query, S8("v"), &value)) {
            id = db_is_video_id(value) ? value : (Str8) {}; // com v, só ele decide
        } else if ((watch || playlist_page) && db_query_param(query, S8("list"), &value) &&
                   db_is_playlist_id(value)) {
            id = value;
            list = true;
        } else if (!watch && !playlist_page) {
            id = db_youtube_video_path(path, false);
        }
    } else if (db_equal_nocase(host, S8("youtube-nocookie.com")) ||
               db_equal_nocase(host, S8("www.youtube-nocookie.com"))) {
        id = db_youtube_video_path(path, true);
    }
    if (playlist != nullptr) {
        *playlist = list && id.len > 0;
    }
    return id;
}

// A autoridade de um endereço da web: domínio de letras, algarismos, '.' e '-' (começa e termina
// por letra ou algarismo), com porta opcional de 1 a 5 algarismos.
static bool db_is_web_authority(Str8 authority)
{
    u64 colon = db_find_any(authority, ":");
    Str8 host = str8_prefix(authority, colon);
    if (host.len == 0 || !db_is_ascii_alnum(host.data[0]) ||
        !db_is_ascii_alnum(host.data[host.len - 1])) {
        return false;
    }
    for (u64 i = 0; i < host.len; i++) {
        u8 c = host.data[i];
        if (!db_is_ascii_alnum(c) && c != '.' && c != '-') {
            return false;
        }
    }
    if (colon == authority.len) {
        return true;
    }
    Str8 port = str8_skip(authority, colon + 1);
    if (port.len < 1 || port.len > 5) {
        return false;
    }
    for (u64 i = 0; i < port.len; i++) {
        if (port.data[i] < '0' || port.data[i] > '9') {
            return false;
        }
    }
    return true;
}

bool db_material_own(Str8 link)
{
    Str8 prefix = S8(DB_LINK_OWN_PREFIX);
    if (!str8_starts_with(link, prefix)) {
        return false;
    }
    Str8 name = str8_skip(link, prefix.len);
    if (name.len <= 4 || name.data[0] == '.' || db_find_any(name, "/\\") < name.len) {
        return false;
    }
    return db_equal_nocase(str8_skip(name, name.len - 4), S8(".pdf"));
}

Str8 db_material_link_problem(Str8 link)
{
    if (str8_starts_with(link, S8(DB_LINK_OWN_PREFIX))) {
        return db_material_own(link) ? (Str8) {} : S8(DB_LINK_OWN);
    }
    Str8 rest = {};
    if (db_http_rest(link, &rest)) {
        if (db_find_any(link, " ") < link.len || str8_find(link, S8("\xC2\xA0"), 0) < link.len) {
            return S8(DB_LINK_SPACE);
        }
        Str8 authority = str8_prefix(rest, db_find_any(rest, "/?#"));
        return db_is_web_authority(authority) ? (Str8) {} : S8(DB_LINK_ADDRESS);
    }
    if (db_starts_with_nocase(link, S8("file:"))) {
        return S8(DB_LINK_FILE);
    }
    // Caminho completo: POSIX, letra de unidade do Windows ou rede do Windows (\\servidor).
    bool drive = link.len >= 3 &&
                 ((link.data[0] >= 'A' && link.data[0] <= 'Z') ||
                  (link.data[0] >= 'a' && link.data[0] <= 'z')) &&
                 link.data[1] == ':' && (link.data[2] == '\\' || link.data[2] == '/');
    if (!str8_starts_with(link, S8("/")) && !drive && !str8_starts_with(link, S8("\\\\"))) {
        return S8(DB_LINK_SCHEME);
    }
    u64 name_start = 0;
    for (u64 i = 0; i < link.len; i++) {
        if (link.data[i] == '/' || link.data[i] == '\\') {
            name_start = i + 1;
        }
    }
    // O nome como o Windows o resolve: cada parte separada por ':' (um fluxo do NTFS, como
    // "a.exe::$DATA", abre o programa) e sem os '.' e ' ' do fim ("a.exe." abre a.exe).
    Str8 name = str8_skip(link, name_start);
    for (u64 start = 0; start <= name.len;) {
        u64 end = start;
        while (end < name.len && name.data[end] != ':') {
            end++;
        }
        Str8 part = str8_substr(name, start, end);
        while (part.len > 0 && (part.data[part.len - 1] == '.' || part.data[part.len - 1] == ' ')) {
            part.len--;
        }
        u64 dot = part.len;
        for (u64 i = 0; i < part.len; i++) {
            dot = part.data[i] == '.' ? i : dot;
        }
        Str8 extension = dot < part.len ? str8_skip(part, dot + 1) : (Str8) {};
        for (u32 i = 0; i < ARRAY_COUNT(DB_PROGRAM_EXTENSIONS) && extension.len > 0; i++) {
            if (db_equal_nocase(extension, str8_cstr(DB_PROGRAM_EXTENSIONS[i]))) {
                return S8(DB_LINK_PROGRAM);
            }
        }
        start = end + 1;
    }
    return (Str8) {};
}

// ---- As regras como funções da conexão -------------------------------------------------------

// O texto do argumento. Fora de texto, o resultado é NULL e a função devolve false.
static bool db_sql_text_arg(sqlite3_context *context, sqlite3_value *value, Str8 *out)
{
    if (sqlite3_value_type(value) != SQLITE_TEXT) {
        sqlite3_result_null(context);
        return false;
    }
    const u8 *data = sqlite3_value_text(value);
    if (data == nullptr) {
        sqlite3_result_error_nomem(context);
        return false;
    }
    *out = str8(data, (u64) sqlite3_value_bytes(value));
    return true;
}

// youtube_id(link): o id do vídeo ou da lista (db_youtube_id); NULL se o link não é do YouTube.
static void db_sql_youtube_id(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    ASSERT(argc == 1);
    Str8 link = {};
    if (!db_sql_text_arg(context, argv[0], &link)) {
        return;
    }
    Str8 id = db_youtube_id(link, nullptr);
    if (id.len == 0) {
        sqlite3_result_null(context);
        return;
    }
    // O id é uma fatia do argumento, que o SQLite libera: ele copia (SQLITE_TRANSIENT).
    sqlite3_result_text(context, (const char *) id.data, (int) id.len, SQLITE_TRANSIENT);
}

// link_problema(link): por que o link não serve (db_material_link_problem); NULL se serve.
static void db_sql_link_problem(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    ASSERT(argc == 1);
    Str8 link = {};
    if (!db_sql_text_arg(context, argv[0], &link)) {
        return;
    }
    Str8 problem = db_material_link_problem(link);
    if (problem.len == 0) {
        sqlite3_result_null(context);
        return;
    }
    sqlite3_result_text(context, (const char *) problem.data, (int) problem.len, SQLITE_STATIC);
}

static bool db_material_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error)
{
    // DIRECTONLY: só em instrução direta. Uma visão ou um CHECK que as usasse não abriria no
    // sqlite3 dos agentes, que não as tem.
    int flags = SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_DIRECTONLY;
    int rc = sqlite3_create_function_v2(conn, "youtube_id", 1, flags, nullptr, db_sql_youtube_id,
                                        nullptr, nullptr, nullptr);
    if (rc == SQLITE_OK) {
        rc = sqlite3_create_function_v2(conn, "link_problema", 1, flags, nullptr,
                                        db_sql_link_problem, nullptr, nullptr, nullptr);
    }
    return rc == SQLITE_OK || db_fail_sqlite(conn, arena, rc, context, error);
}

// ---- Importação ------------------------------------------------------------------------------

// O resumo que o script deixa em temp.importacao_resumo (estado, n) e o lote do arquivo. A tabela é
// apagada aqui, antes do COMMIT, como na importação do cronograma.
static bool db_material_import_summary(sqlite3 *conn, Arena *arena, Str8 json,
                                       Db_MaterialImportStats *stats, const char *context,
                                       Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(
        conn, arena,
        "SELECT ?1 ->> '$.lote.chave', ?1 ->> '$.lote.autor', "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'novo'), 0) FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'alterado'), 0) "
        "FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'igual'), 0) FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'apagado'), 0) "
        "FROM temp.importacao_resumo)",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
    } else if (stats != nullptr) {
        // Os textos já passaram pela validação; contagens de no máximo 500 materiais.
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

bool db_import_materiais(Db *db, Arena *arena, Str8 json, Str8 now, Db_MaterialImportStats *stats,
                         Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (stats != nullptr) {
        *stats = (Db_MaterialImportStats) {};
    }
    const char *context = "erro ao importar os materiais";
    bool now_ok = false;
    if (!db_is_valid_time(db->conn, arena, now, true, context, &now_ok, error)) {
        return false;
    }
    if (!now_ok) {
        Str8 bad = db_excerpt(now);
        return db_fail(arena, error,
                       "%s: o instante da importação \"%.*s\" não é uma data e hora "
                       "(AAAA-MM-DD HH:MM:SS)",
                       context, (int) bad.len, (const char *) bad.data);
    }
    if (!db_check_json(db, arena, &json, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Str8 script = str8(DB_SQL_IMPORTAR_MATERIAIS, sizeof(DB_SQL_IMPORTAR_MATERIAIS));
    bool switched = false;
    bool ok =
        db_import_scope_begin(db, arena, DB_SQL_CARGO_MATERIAIS, json, context, &switched, error) &&
        db_run_script(db->conn, arena, script, json, now, context, db, error) &&
        db_material_import_summary(db->conn, arena, json, stats, context, error) &&
        db_import_objects(db, arena, context, error) &&
        db_import_scope_end(db, arena, switched, context, error);
    if (!ok) {
        db_rollback(db->conn); // desfaz também as tabelas temporárias do script
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

// ---- Leitura para a tela ---------------------------------------------------------------------

// Teto de linhas aceito numa leitura (tipos, matérias, materiais de uma matéria). Nada legítimo
// chega perto; o teto só impede que um banco adulterado peça memória sem fim.
#define DB_MATERIAL_MAX_ROWS 1000000

// Erro de um banco que não bate com o esquema ou com as contagens (editado por fora).
static bool db_material_inconsistent(sqlite3 *conn, Arena *arena, const char *context, Str8 key,
                                     Str8 *error)
{
    db_set_failure(conn, DB_FAILURE_DATABASE);
    Str8 shown = db_excerpt(key);
    return db_fail(arena, error, "%s: os materiais estão inconsistentes no banco (\"%.*s\")",
                   context, (int) shown.len, (const char *) shown.data);
}

// Contagem da coluna: false fora de [0, DB_MATERIAL_MAX_ROWS].
static bool db_material_column_count(sqlite3_stmt *stmt, int column, u32 *out)
{
    i64 value = sqlite3_column_int64(stmt, column);
    if (value < 0 || value > DB_MATERIAL_MAX_ROWS) {
        return false;
    }
    *out = (u32) value;
    return true;
}

// Soma de durações da coluna: false se negativa.
static bool db_material_column_seconds(sqlite3_stmt *stmt, int column, i64 *out)
{
    *out = sqlite3_column_int64(stmt, column);
    return *out >= 0;
}

// Os tipos, na ordem de material_tipo; a última coluna é o total de linhas.
static const char DB_SQL_MATERIAL_TIPOS[] =
    "SELECT chave, nome, icone, singular, plural, count(*) OVER () FROM material_tipo "
    "ORDER BY ordem";

// As matérias do cargo ativo, na ordem do edital (v_material_materia).
static const char DB_SQL_MATERIAL_MATERIAS[] =
    "SELECT materia, materiais, estudados, itens, segundos, segundos_estudados, sem_duracao, "
    "count(*) OVER () FROM v_material_materia ORDER BY ordem";

// Quantos materiais de cada tipo cada matéria tem (só os pares que existem), das contas prontas.
static const char DB_SQL_MATERIAL_POR_TIPO[] =
    "SELECT materia, tipo, sum(materiais) FROM v_material_grupo GROUP BY materia, tipo";

static bool db_material_load_types(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                                   Db_MaterialOverview *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_MATERIAL_TIPOS, context, error);
    if (stmt == nullptr) {
        return false;
    }
    u32 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->type_count == 0) {
            ok = db_material_column_count(stmt, 5, &total) && total > 0;
            out->types = ok ? PUSH_ARRAY(arena, Db_MaterialType, total) : nullptr;
        }
        Db_MaterialType *type =
            ok && out->type_count < total ? &out->types[out->type_count++] : nullptr;
        ok = type != nullptr && db_column_utf8(stmt, 0, arena, &type->key) &&
             db_column_utf8(stmt, 1, arena, &type->name) &&
             db_column_utf8(stmt, 2, arena, &type->icon) &&
             db_column_utf8(stmt, 3, arena, &type->one) &&
             db_column_utf8(stmt, 4, arena, &type->many) && type->key.len > 0;
        if (!ok) {
            db_material_inconsistent(conn, temp, context, db_column_view(stmt, 0), error);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (ok && out->type_count != total) {
        ok = db_material_inconsistent(conn, temp, context, S8("material_tipo"), error);
    }
    return ok;
}

static bool db_material_load_summaries(sqlite3 *conn, Arena *arena, Arena *temp,
                                       const char *context, Db_MaterialOverview *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_MATERIAL_MATERIAS, context, error);
    if (stmt == nullptr) {
        return false;
    }
    u32 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->materia_count == 0) {
            ok = db_material_column_count(stmt, 7, &total) && total > 0;
            out->materias = ok ? PUSH_ARRAY(arena, Db_MaterialSummary, total) : nullptr;
        }
        Db_MaterialSummary *row =
            ok && out->materia_count < total ? &out->materias[out->materia_count++] : nullptr;
        ok = row != nullptr && db_column_utf8(stmt, 0, arena, &row->materia) &&
             db_material_column_count(stmt, 1, &row->materials) &&
             db_material_column_count(stmt, 2, &row->studied) &&
             db_material_column_count(stmt, 3, &row->items) &&
             db_material_column_seconds(stmt, 4, &row->seconds) &&
             db_material_column_seconds(stmt, 5, &row->studied_seconds) &&
             db_material_column_count(stmt, 6, &row->without_duration) &&
             row->studied <= row->materials && row->studied_seconds <= row->seconds;
        if (ok) {
            row->type_counts = PUSH_ARRAY(arena, u32, out->type_count);
        } else {
            db_material_inconsistent(conn, temp, context, db_column_view(stmt, 0), error);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (ok && out->materia_count != total) {
        ok = db_material_inconsistent(conn, temp, context, S8("v_material_materia"), error);
    }
    return ok;
}

static bool db_material_load_type_counts(sqlite3 *conn, Arena *temp, const char *context,
                                         Db_MaterialOverview *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_MATERIAL_POR_TIPO, context, error);
    if (stmt == nullptr) {
        return false;
    }
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8 materia = db_column_view(stmt, 0);
        Str8 type = db_column_view(stmt, 1);
        u32 m = 0;
        while (m < out->materia_count && !str8_equal(out->materias[m].materia, materia)) {
            m++;
        }
        u32 t = 0;
        while (t < out->type_count && !str8_equal(out->types[t].key, type)) {
            t++;
        }
        u32 count = 0;
        ok = m < out->materia_count && t < out->type_count &&
             db_material_column_count(stmt, 2, &count);
        if (ok) {
            out->materias[m].type_counts[t] = count;
        } else {
            db_material_inconsistent(conn, temp, context, materia, error);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

bool db_load_material_overview(Db *db, Arena *arena, Db_MaterialOverview *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_MaterialOverview) {};
    const char *context = "erro ao ler os materiais do banco";
    // Em falha, a arena volta aonde estava e recebe só a mensagem (montada no rascunho).
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    // Uma transação de leitura: as três consultas veem o mesmo retrato do banco.
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message) &&
              db_material_load_types(db->conn, arena, scratch.arena, context, out, &message) &&
              db_material_load_summaries(db->conn, arena, scratch.arena, context, out, &message) &&
              db_material_load_type_counts(db->conn, scratch.arena, context, out, &message);
    db_rollback(db->conn); // encerra a transação de leitura
    // Sem matérias: não há cargo ativo (um cargo importado tem ao menos uma).
    bool found = ok && out->materia_count > 0;
    if (!found) {
        arena_pop_to(arena, start);
        *out = (Db_MaterialOverview) {};
        *error = ok ? (Str8) {} : str8_copy(arena, message);
    }
    scratch_end(scratch);
    return found;
}

// A matéria ?1 é do cargo ativo?
static const char DB_SQL_MATERIAL_E_MATERIA[] =
    "SELECT 1 FROM item WHERE chave = ?1 AND pai IS NULL "
    "AND cargo = (SELECT cargo FROM v_escopo)";

// As colunas de uma linha de material na tela: o grupo (0 a 2), o material (3 a 23, as que
// db_material_read lê; a 22 é o tamanho da miniatura, não os bytes) e a matéria (24). rotulo: o
// caminho do tópico abaixo do assunto (o rótulo de v_item começa pelo nome do assunto e " › ", 3
// caracteres). Sem count(*) OVER (): a janela obriga o SQLite a montar a visão inteira, com todas
// as colunas, antes da primeira linha.
//
// As listas de Materiais não passam por v_material: as mesmas linhas e colunas, de um caminho mais
// curto (na busca do volume fogo, 30 mil materiais, a leitura caiu de 374 para 199 ms). O grupo de
// cada material, que a visão acha material a material, sai uma vez por item com material vivo
// (`g`, a mesma regra: o próprio item ou, se ele saiu do edital, o item mais próximo acima dele que
// existe); a origem dos que não são vídeo vem nula e é calculada do link
// (db_material_link_origin), sem as operações de texto da visão em cada linha. test_load_oracle
// confere tudo contra a leitura pela visão. `faixa`: as chaves dos itens (de `r`) a ler.
#define DB_SQL_MATERIAL_GRUPOS(faixa)                                                         \
    "WITH esc (c) AS (SELECT cargo FROM v_escopo), "                                          \
    "g AS MATERIALIZED (SELECT x.item, coalesce(vi.assunto, vi.materia) AS gkey, "            \
    "coalesce(a.nome, vi.materia_nome) AS gnome, vi.nivel = 1 AS geral, vi.chave AS grupo, "  \
    "iif(vi.nivel = 1 OR vi.chave = vi.assunto, NULL, "                                       \
    "substr(vi.rotulo, length(a.nome) + 4)) AS topico, vi.materia, vi.materia_ordem, vi.pos " \
    "FROM (SELECT DISTINCT r.item FROM resumo_material_item AS r, esc WHERE " faixa ") AS x " \
    "JOIN v_item AS vi ON vi.chave = CASE "                                                   \
    "WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = x.item) THEN x.item "               \
    "ELSE (SELECT i.chave FROM item AS i, esc WHERE i.cargo = esc.c "                         \
    "AND x.item > i.chave || '/' AND x.item < i.chave || '0' "                                \
    "ORDER BY length(i.chave) DESC LIMIT 1) END "                                             \
    "LEFT JOIN item AS a ON a.chave = vi.assunto) "
// As colunas, com `y` o vídeo (a tabela youtube ou a cópia dela em `y`, abaixo).
#define DB_SQL_MATERIAL_COLUNAS                                                              \
    "SELECT g.gkey, g.gnome, g.geral, g.grupo, g.topico, m.chave, m.item, m.tipo, t.nome, "  \
    "t.icone, m.titulo, m.link, CASE WHEN m.youtube IS NOT NULL "                            \
    "THEN coalesce(y.canal, 'YouTube') END, m.segundos, m.descricao, m.autor, m.criado_em, " \
    "m.alterado_em, f.estudado_em, m.youtube, y.lista, y.titulo, "

// Os materiais vivos da matéria ?1 (os itens da faixa dela; a matéria decide), na ordem da tela: o
// grupo Geral (a matéria) primeiro, depois os assuntos na ordem do edital (a posição do item em
// pré-ordem deixa cada assunto contíguo); dentro do grupo, o tópico na ordem do edital e, no mesmo
// tópico, a ordem pedida pelo agente e depois a criação. Os poucos vídeos da matéria, pela chave.
static const char DB_SQL_MATERIAL_DA_MATERIA[] =
    DB_SQL_MATERIAL_GRUPOS("r.item >= ?1 AND r.item < ?1 || '0'") DB_SQL_MATERIAL_COLUNAS
    "length(y.miniatura), coalesce(m.youtube IS NOT NULL "
    "AND (y.dados = 'buscar' OR y.imagem = 'buscar'), 0), g.materia "
    "FROM g CROSS JOIN material AS m ON m.item = g.item "
    "JOIN material_tipo AS t ON t.chave = m.tipo "
    "LEFT JOIN youtube AS y ON y.id = m.youtube "
    "LEFT JOIN material_feito AS f ON f.material = m.chave "
    "WHERE m.excluido_em IS NULL AND g.materia = ?1 "
    "ORDER BY g.pos, m.ordem IS NULL, m.ordem, m.criado_em, m.chave";

// Os de todas as matérias do cargo ativo (a busca), matéria a matéria na ordem do edital. Os
// vídeos numa leitura só da tabela (`y`): pela chave, cada um era uma página com a miniatura.
static const char DB_SQL_MATERIAL_TODOS[] = DB_SQL_MATERIAL_GRUPOS(
    "r.item > esc.c || '/' AND r.item < esc.c || '0'") ", y AS MATERIALIZED (SELECT id, lista, "
                                                       "titulo, canal, "
                                                       "dados = 'buscar' OR imagem = 'buscar' AS "
                                                       "buscando, length(miniatura) AS mini FROM "
                                                       "youtube) " DB_SQL_MATERIAL_COLUNAS
                                                       "y.mini, coalesce(m.youtube IS NOT NULL AND "
                                                       "y.buscando, 0), g.materia "
                                                       "FROM material AS m JOIN g ON g.item = "
                                                       "m.item "
                                                       "JOIN material_tipo AS t ON t.chave = "
                                                       "m.tipo "
                                                       "LEFT JOIN y ON y.id = m.youtube "
                                                       "LEFT JOIN material_feito AS f ON "
                                                       "f.material = m.chave "
                                                       "WHERE m.excluido_em IS NULL "
                                                       "ORDER BY g.materia_ordem, g.materia, "
                                                       "g.pos, m.ordem IS NULL, m.ordem, "
                                                       "m.criado_em, m.chave";

// A origem de um material que não é vídeo, a mesma de v_material.origem (db_esquema_25.sql): num
// link http(s) (o esquema sem diferença de caixa), o domínio em minúsculas e sem "www." (os
// caracteres [A-Za-z0-9.-] logo depois do "://"); senão, o nome do arquivo (o que vem depois da
// última / ou
// \). As listas de Materiais a calculam aqui: no SQL eram 2,7 µs por material (na busca do volume
// fogo, 30 mil materiais, 80 ms). test_link_origin confere as duas sobre os casos difíceis.
static Str8 db_material_link_origin(Arena *arena, Str8 link)
{
    if (db_material_own(link)) {
        return S8(DB_LINK_OWN_ORIGIN);
    }
    static const char *const schemes[] = {"http://", "https://"};
    u64 start = 0;
    for (u32 s = 0; s < ARRAY_COUNT(schemes) && start == 0; s++) {
        Str8 scheme = str8_cstr(schemes[s]);
        bool same = link.len >= scheme.len;
        for (u64 i = 0; same && i < scheme.len; i++) {
            u8 c = link.data[i];
            same = (c >= 'A' && c <= 'Z' ? (u8) (c + 32) : c) == scheme.data[i];
        }
        start = same ? scheme.len : 0;
    }
    if (start > 0) {
        u64 end = start;
        while (end < link.len) {
            u8 c = link.data[end];
            bool host = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '-';
            if (!host) {
                break;
            }
            end++;
        }
        u8 *lower = PUSH_ARRAY_NO_ZERO(arena, u8, end - start + 1u);
        for (u64 i = start; i < end; i++) {
            u8 c = link.data[i];
            lower[i - start] = c >= 'A' && c <= 'Z' ? (u8) (c + 32) : c;
        }
        Str8 domain = str8(lower, end - start);
        return str8_starts_with(domain, S8("www.")) ? str8_skip(domain, 4) : domain;
    }
    u64 at = link.len;
    while (at > 0 && link.data[at - 1] != '/' && link.data[at - 1] != '\\') {
        at--;
    }
    return str8_skip(link, at);
}

// Preenche `material` com a linha atual de DB_SQL_MATERIAL_COLUNAS (as colunas 3 a 23). A coluna 22
// é a miniatura: os bytes (BLOB, as ligações do Cronograma) ou só o tamanho (INTEGER, as listas de
// Materiais: os bytes vêm depois, por db_youtube_get). A coluna 12 (a origem) nula é a de um
// material que não é vídeo, calculada do link (db_material_link_origin; as listas de Materiais).
static bool db_material_read(sqlite3_stmt *stmt, Arena *arena, Db_Material *material)
{
    i32 seconds = -1;
    bool blob = sqlite3_column_type(stmt, 22) == SQLITE_BLOB;
    const void *thumbnail = blob ? sqlite3_column_blob(stmt, 22) : nullptr;
    i64 thumbnail_bytes = blob ? sqlite3_column_bytes(stmt, 22) : sqlite3_column_int64(stmt, 22);
    bool ok = db_column_utf8(stmt, 3, arena, &material->topic) &&
              db_column_utf8(stmt, 4, arena, &material->topic_label) &&
              db_column_utf8(stmt, 5, arena, &material->key) &&
              db_column_utf8(stmt, 6, arena, &material->item) &&
              db_column_utf8(stmt, 7, arena, &material->type) &&
              db_column_utf8(stmt, 8, arena, &material->type_name) &&
              db_column_utf8(stmt, 9, arena, &material->type_icon) &&
              db_column_utf8(stmt, 10, arena, &material->title) &&
              db_column_utf8(stmt, 11, arena, &material->link) &&
              (sqlite3_column_type(stmt, 12) != SQLITE_NULL
                   ? db_column_utf8(stmt, 12, arena, &material->origin)
                   : (material->origin = db_material_link_origin(arena, material->link), true)) &&
              db_column_optional_i32(stmt, 13, &seconds) &&
              db_column_utf8(stmt, 14, arena, &material->description) &&
              db_column_utf8(stmt, 15, arena, &material->author) &&
              db_column_utf8(stmt, 16, arena, &material->created_at) &&
              db_column_utf8(stmt, 17, arena, &material->changed_at) &&
              db_column_utf8(stmt, 18, arena, &material->studied_at) &&
              db_column_utf8(stmt, 19, arena, &material->youtube) &&
              db_column_utf8(stmt, 21, arena, &material->youtube_title) &&
              seconds <= DB_MATERIAL_MAX_SECONDS && thumbnail_bytes >= 0 &&
              (u64) thumbnail_bytes <= DB_YOUTUBE_IMAGE_MAX && material->key.len > 0 &&
              material->topic.len > 0;
    if (!ok) {
        return false;
    }
    material->seconds = MAX(seconds, 0); // NULL (sem duração) vira 0
    material->own = db_material_own(material->link);
    material->playlist = sqlite3_column_int(stmt, 20) != 0;
    material->fetching = sqlite3_column_int(stmt, 23) != 0;
    material->thumbnail_size = (u32) thumbnail_bytes;
    if (thumbnail != nullptr && thumbnail_bytes > 0) {
        u8 *bytes = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) thumbnail_bytes);
        memcpy(bytes, thumbnail, (size_t) thumbnail_bytes);
        material->thumbnail = str8(bytes, (u64) thumbnail_bytes);
    }
    return true;
}

// Um vetor que cresce no rascunho, dobrando (as cópias velhas ficam nele até o fim da leitura): as
// leituras não sabem o total antes (sem count(*) OVER ()).
typedef struct Db_Grow {
    u8 *items;
    u32 count, capacity;
} Db_Grow;

// Um elemento novo (zerado) de `size` bytes no fim de `grow`; nullptr acima de
// DB_MATERIAL_MAX_ROWS.
static void *db_grow_push(Arena *temp, Db_Grow *grow, u64 size)
{
    if (grow->count == DB_MATERIAL_MAX_ROWS) {
        return nullptr;
    }
    if (grow->count == grow->capacity) {
        u32 capacity = MAX(64u, grow->capacity * 2u);
        u8 *items = arena_push_array(temp, size, capacity, alignof(max_align_t));
        if (grow->count > 0) {
            memcpy(items, grow->items, size * grow->count);
        }
        grow->items = items;
        grow->capacity = capacity;
    }
    return grow->items + size * grow->count++;
}

// Ordena ponteiros no rascunho; as linhas e seus textos não se movem, e nada aloca fora da arena.
static const void **db_sort_rows(Arena *temp, const Db_Grow *rows, u64 size,
                                 int (*compare)(const void *, const void *))
{
    const void **sorted = PUSH_ARRAY_NO_ZERO(temp, const void *, rows->count);
    const void **buffer = PUSH_ARRAY_NO_ZERO(temp, const void *, rows->count);
    for (u32 i = 0; i < rows->count; i++) {
        sorted[i] = rows->items + size * i;
    }
    for (u32 width = 1; width < rows->count; width *= 2u) {
        for (u32 begin = 0; begin < rows->count; begin += 2u * width) {
            u32 middle = MIN(begin + width, rows->count);
            u32 end = MIN(begin + 2u * width, rows->count);
            u32 left = begin;
            u32 right = middle;
            for (u32 i = begin; i < end; i++) {
                bool take_left =
                    left < middle && (right == end || compare(sorted[left], sorted[right]) <= 0);
                buffer[i] = take_left ? sorted[left++] : sorted[right++];
            }
        }
        const void **swap = sorted;
        sorted = buffer;
        buffer = swap;
    }
    return sorted;
}

static int db_compare_text(Str8 a, Str8 b)
{
    u64 length = MIN(a.len, b.len);
    int cmp = length > 0 ? memcmp(a.data, b.data, (size_t) length) : 0;
    return cmp != 0 ? cmp : (a.len > b.len) - (a.len < b.len);
}

// Um grupo em leitura: os materiais dele são os do índice `first` em diante, no vetor dos
// materiais (que se move ao crescer).
typedef struct Db_MaterialGroupRow {
    Db_MaterialGroup group;
    u32 first;
} Db_MaterialGroupRow;

// Uma matéria em leitura: os grupos dela são os do índice `first` em diante.
typedef struct Db_MaterialMateriaRow {
    Db_MaterialMateria materia;
    u32 first;
} Db_MaterialMateriaRow;

// Lê as linhas de `stmt` (DB_SQL_MATERIAL_COLUNAS) em matérias e grupos, em `arena`: os vetores
// crescem no rascunho e são copiados no fim, do tamanho certo. Cada matéria e cada grupo dentro
// dela são uma sequência contígua de linhas; um grupo ou uma matéria que reaparece depois de outro
// (só num banco adulterado) é inconsistência.
static bool db_material_read_rows(sqlite3 *conn, sqlite3_stmt *stmt, Arena *arena, Arena *temp,
                                  const char *context, Db_MaterialMateria **out_materias,
                                  u32 *out_count, Str8 *error)
{
    Db_Grow materials = {0};
    Db_Grow groups = {0};
    Db_Grow materias = {0};
    Db_MaterialMateriaRow *materia = nullptr;
    Db_MaterialGroupRow *group = nullptr;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8 materia_key = db_column_view(stmt, 24);
        Str8 group_key = db_column_view(stmt, 0);
        if (materia == nullptr || !str8_equal(materia->materia.materia, materia_key)) {
            Db_MaterialMateriaRow *rows = (Db_MaterialMateriaRow *) materias.items;
            for (u32 i = 0; ok && i < materias.count; i++) {
                ok = !str8_equal(rows[i].materia.materia, materia_key);
            }
            materia = ok ? db_grow_push(temp, &materias, sizeof(Db_MaterialMateriaRow)) : nullptr;
            ok = materia != nullptr && db_column_utf8(stmt, 24, arena, &materia->materia.materia) &&
                 materia->materia.materia.len > 0;
            if (ok) {
                materia->first = groups.count;
            }
            group = nullptr;
        }
        if (ok && (group == nullptr || !str8_equal(group->group.item, group_key))) {
            Db_MaterialGroupRow *rows = (Db_MaterialGroupRow *) groups.items;
            for (u32 i = materia->first; ok && i < groups.count; i++) {
                ok = !str8_equal(rows[i].group.item, group_key);
            }
            group = ok ? db_grow_push(temp, &groups, sizeof(Db_MaterialGroupRow)) : nullptr;
            ok = group != nullptr && db_column_utf8(stmt, 0, arena, &group->group.item) &&
                 db_column_utf8(stmt, 1, arena, &group->group.name) && group->group.item.len > 0;
            if (ok) {
                group->group.general = sqlite3_column_int(stmt, 2) != 0;
                group->first = materials.count;
                materia->materia.group_count++;
            }
        }
        Db_Material *material = ok ? db_grow_push(temp, &materials, sizeof(Db_Material)) : nullptr;
        ok = material != nullptr && db_material_read(stmt, arena, material);
        if (!ok) {
            db_material_inconsistent(conn, temp, context, db_column_view(stmt, 5), error);
            break;
        }
        Db_MaterialMateria *m = &materia->materia;
        Db_MaterialGroup *g = &group->group;
        m->material_count++;
        g->material_count++;
        m->seconds += material->seconds;
        if (material->studied_at.len > 0) {
            g->studied_count++;
            m->studied_count++;
            m->studied_seconds += material->seconds;
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    if (!ok) {
        return false;
    }
    // Os vetores definitivos, na arena, e os ponteiros de cada grupo e de cada matéria para eles.
    Db_Material *all = PUSH_ARRAY_NO_ZERO(arena, Db_Material, MAX(materials.count, 1u));
    if (materials.count > 0) {
        memcpy(all, materials.items, sizeof(Db_Material) * materials.count);
    }
    Db_MaterialGroup *all_groups =
        PUSH_ARRAY_NO_ZERO(arena, Db_MaterialGroup, MAX(groups.count, 1u));
    for (u32 i = 0; i < groups.count; i++) {
        const Db_MaterialGroupRow *row = &((const Db_MaterialGroupRow *) groups.items)[i];
        all_groups[i] = row->group;
        all_groups[i].materials = &all[row->first];
    }
    Db_MaterialMateria *result =
        PUSH_ARRAY_NO_ZERO(arena, Db_MaterialMateria, MAX(materias.count, 1u));
    for (u32 i = 0; i < materias.count; i++) {
        const Db_MaterialMateriaRow *row = &((const Db_MaterialMateriaRow *) materias.items)[i];
        result[i] = row->materia;
        result[i].groups = &all_groups[row->first];
    }
    *out_materias = result;
    *out_count = materias.count;
    return true;
}

bool db_load_material_materia(Db *db, Arena *arena, Str8 materia, Db_MaterialMateria *out,
                              Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_MaterialMateria) {};
    const char *context = "erro ao ler os materiais da matéria";
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message);
    // A chave é do cargo ativo? (Sem isso, uma matéria sem material e uma chave errada dariam o
    // mesmo resultado vazio.)
    int rc = SQLITE_DONE;
    sqlite3_stmt *stmt =
        ok && materia.len <= DB_MAX_KEY_BYTES
            ? db_prepare(db->conn, scratch.arena, DB_SQL_MATERIAL_E_MATERIA, context, &message)
            : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, materia);
        rc = sqlite3_step(stmt);
        if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
            ok = db_fail_sqlite(db->conn, scratch.arena, rc, context, &message);
        }
        sqlite3_finalize(stmt);
    } else if (message.len > 0) {
        ok = false;
    }
    if (ok && rc == SQLITE_DONE) {
        Str8 shown = str8_clip(materia, DB_KEY_MAX_BYTES);
        ok = db_fail(scratch.arena, &message, "%s: \"%.*s\" não é matéria do cargo ativo", context,
                     (int) shown.len, (const char *) shown.data);
    }
    stmt = ok ? db_prepare(db->conn, scratch.arena, DB_SQL_MATERIAL_DA_MATERIA, context, &message)
              : nullptr;
    ok = ok && stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, materia);
        Db_MaterialMateria *read = nullptr;
        u32 count = 0;
        ok = db_material_read_rows(db->conn, stmt, arena, scratch.arena, context, &read, &count,
                                   &message);
        // A consulta é de uma matéria: mais de uma (ou outra) só num banco adulterado.
        if (ok && (count > 1 || (count == 1 && !str8_equal(read[0].materia, materia)))) {
            ok = db_material_inconsistent(db->conn, scratch.arena, context, materia, &message);
        }
        if (ok) {
            *out =
                count == 1 ? read[0] : (Db_MaterialMateria) {.materia = str8_copy(arena, materia)};
        }
    }
    sqlite3_finalize(stmt);
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok) {
        arena_pop_to(arena, start);
        *out = (Db_MaterialMateria) {};
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

bool db_load_material_all(Db *db, Arena *arena, Db_MaterialMateria **materias, u32 *count,
                          Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && materias != nullptr && count != nullptr &&
           error != nullptr);
    db_call_begin(db, error);
    *materias = nullptr;
    *count = 0;
    const char *context = "erro ao ler os materiais do banco";
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message);
    sqlite3_stmt *stmt =
        ok ? db_prepare(db->conn, scratch.arena, DB_SQL_MATERIAL_TODOS, context, &message)
           : nullptr;
    ok = ok && stmt != nullptr &&
         db_material_read_rows(db->conn, stmt, arena, scratch.arena, context, materias, count,
                               &message);
    sqlite3_finalize(stmt);
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok) {
        arena_pop_to(arena, start);
        *materias = nullptr;
        *count = 0;
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

// Os índices cobrem só os campos da busca, sem as páginas das miniaturas.
typedef struct Db_MaterialSearchRow {
    Db_MaterialSearch entry;
    u32 group;
    i64 order;
    bool ordered;
    Str8 created;
} Db_MaterialSearchRow;

static int db_material_search_compare(const void *left, const void *right)
{
    const Db_MaterialSearchRow *a = left;
    const Db_MaterialSearchRow *b = right;
    if (a->group != b->group) {
        return a->group < b->group ? -1 : 1;
    }
    if (a->ordered != b->ordered) {
        return a->ordered ? -1 : 1;
    }
    if (a->order != b->order) {
        return a->order < b->order ? -1 : 1;
    }
    int cmp = db_compare_text(a->created, b->created);
    return cmp != 0 ? cmp : db_compare_text(a->entry.key, b->entry.key);
}

static const char DB_SQL_MATERIAL_BUSCA_GRUPOS[] = DB_SQL_MATERIAL_GRUPOS(
    "r.item > esc.c || '/' AND r.item < esc.c || '0'") "SELECT item, gnome, geral, topico, "
                                                       "materia, grupo "
                                                       "FROM g "
                                                       "ORDER BY materia_ordem, materia, pos";
static const char DB_SQL_MATERIAL_BUSCA[] =
    "SELECT m.chave, m.titulo, m.descricao, CASE WHEN m.youtube IS NOT NULL "
    "THEN coalesce(y.canal, 'YouTube') END, m.link, t.nome, m.ordem, m.criado_em "
    "FROM material AS m INDEXED BY material_busca "
    "JOIN material_tipo AS t ON t.chave = m.tipo "
    "LEFT JOIN youtube AS y INDEXED BY youtube_canal ON y.id = m.youtube "
    "WHERE m.item = ?1 AND m.excluido_em IS NULL "
    "ORDER BY m.ordem IS NULL, m.ordem, m.criado_em, m.chave";

bool db_load_material_search(Db *db, Arena *arena, Db_MaterialSearch **rows, u32 *count,
                             Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && rows != nullptr && count != nullptr &&
           error != nullptr);
    db_call_begin(db, error);
    *rows = nullptr;
    *count = 0;
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    const char *context = "erro ao ler o índice de materiais";
    Str8 message = {};
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message);
    sqlite3_stmt *groups =
        ok ? db_prepare(db->conn, scratch.arena, DB_SQL_MATERIAL_BUSCA_GRUPOS, context, &message)
           : nullptr;
    sqlite3_stmt *stmt = groups != nullptr ? db_prepare(db->conn, scratch.arena,
                                                        DB_SQL_MATERIAL_BUSCA, context, &message)
                                           : nullptr;
    Db_Grow grow = {};
    u32 order = 0;
    Str8 last = {};
    bool needs_sort = false;
    ok = ok && groups != nullptr && stmt != nullptr;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(groups)) == SQLITE_ROW) {
        Db_MaterialSearch group = {};
        Str8 item = {};
        ok = db_column_utf8(groups, 0, scratch.arena, &item) && item.len > 0 &&
             item.len <= DB_MAX_KEY_BYTES && db_column_utf8(groups, 1, arena, &group.group_name) &&
             db_column_utf8(groups, 3, arena, &group.topic_label) &&
             db_column_utf8(groups, 4, arena, &group.materia) && group.materia.len > 0;
        group.general = sqlite3_column_int(groups, 2) != 0;
        if (!ok) {
            db_material_inconsistent(db->conn, scratch.arena, context, item, &message);
            break;
        }
        Str8 resolved = db_column_view(groups, 5);
        bool same = str8_equal(last, resolved);
        needs_sort = needs_sort || same;
        order += same ? 0u : 1u;
        last = str8_copy(scratch.arena, resolved);
        db_bind_text(stmt, 1, item);
        int row_rc = SQLITE_ROW;
        while (ok && (row_rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            Db_MaterialSearchRow *row = db_grow_push(scratch.arena, &grow, sizeof(*row));
            Db_MaterialSearch *r = row != nullptr ? &row->entry : nullptr;
            if (r != nullptr) {
                *r = group;
            }
            ok = r != nullptr && db_column_utf8(stmt, 0, arena, &r->key) && r->key.len > 0 &&
                 db_column_utf8(stmt, 1, arena, &r->title) &&
                 db_column_utf8(stmt, 2, arena, &r->description) &&
                 db_column_utf8(stmt, 5, arena, &r->type_name) &&
                 db_column_utf8(stmt, 7, scratch.arena, &row->created);
            if (ok) {
                row->group = order;
                row->order = sqlite3_column_int64(stmt, 6);
                row->ordered = sqlite3_column_type(stmt, 6) != SQLITE_NULL;
            }
            if (ok && sqlite3_column_type(stmt, 3) == SQLITE_NULL) {
                Str8 link = {};
                ok = db_column_utf8(stmt, 4, scratch.arena, &link);
                r->origin = str8_copy(arena, db_material_link_origin(scratch.arena, link));
            } else if (ok) {
                ok = db_column_utf8(stmt, 3, arena, &r->origin);
            }
            if (!ok) {
                db_material_inconsistent(db->conn, scratch.arena, context, db_column_view(stmt, 0),
                                         &message);
            }
        }
        if (ok && row_rc != SQLITE_DONE) {
            ok = db_fail_sqlite(db->conn, scratch.arena, row_rc, context, &message);
        }
        sqlite3_reset(stmt);
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(db->conn, scratch.arena, rc, context, &message);
    }
    sqlite3_finalize(stmt);
    sqlite3_finalize(groups);
    db_rollback(db->conn);
    if (ok) {
        *count = grow.count;
        *rows = PUSH_ARRAY_NO_ZERO(arena, Db_MaterialSearch, MAX(grow.count, 1u));
        const void **sorted = needs_sort
                                  ? db_sort_rows(scratch.arena, &grow, sizeof(Db_MaterialSearchRow),
                                                 db_material_search_compare)
                                  : nullptr;
        for (u32 i = 0; i < grow.count; i++) {
            const Db_MaterialSearchRow *row =
                sorted != nullptr ? sorted[i] : &((const Db_MaterialSearchRow *) grow.items)[i];
            (*rows)[i] = row->entry;
        }
    } else {
        arena_pop_to(arena, start);
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

bool db_load_material_key(Db *db, Arena *arena, Str8 key, Db_Material *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_Material) {};
    if (key.len > DB_MAX_KEY_BYTES) {
        return db_fail(arena, error, "erro ao ler o material: chave grande demais");
    }
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    const char *context = "erro ao ler o material";
    Str8 message = {};
    static const char sql[] =
        DB_SQL_MATERIAL_GRUPOS("r.item = (SELECT item FROM material WHERE chave = ?1)")
            DB_SQL_MATERIAL_COLUNAS "length(y.miniatura), coalesce(m.youtube IS NOT NULL AND "
                                    "(y.dados = 'buscar' OR y.imagem = 'buscar'), 0), g.materia "
                                    "FROM g JOIN material AS m ON m.item = g.item "
                                    "JOIN material_tipo AS t ON t.chave = m.tipo "
                                    "LEFT JOIN youtube AS y ON y.id = m.youtube "
                                    "LEFT JOIN material_feito AS f ON f.material = m.chave "
                                    "WHERE m.chave = ?1 AND m.excluido_em IS NULL";
    sqlite3_stmt *stmt = db_prepare(db->conn, scratch.arena, sql, context, &message);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, key);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_ROW && db_material_read(stmt, arena, out);
        if (!ok) {
            if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
                db_fail_sqlite(db->conn, scratch.arena, rc, context, &message);
            } else {
                db_material_inconsistent(db->conn, scratch.arena, context, key, &message);
            }
        }
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        arena_pop_to(arena, start);
        *out = (Db_Material) {};
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

// ---- Progresso e cadastro do dono --------------------------------------------------------------

// Procura o material `key`, dentro da transação de quem grava: `found`, `alive` (sem lápide) e,
// se `changed_at` não é nullptr, o alterado_em dele (na arena).
static bool db_material_find(sqlite3 *conn, Arena *arena, Str8 key, const char *context,
                             bool *found, bool *alive, Str8 *changed_at, Str8 *error)
{
    *found = false;
    *alive = false;
    if (key.len == 0 || key.len > DB_MAX_KEY_BYTES) {
        return true;
    }
    sqlite3_stmt *stmt = db_prepare(
        conn, arena, "SELECT excluido_em IS NULL, alterado_em FROM material WHERE chave = ?1",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    int rc = sqlite3_step(stmt);
    bool ok =
        rc == SQLITE_ROW || rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    if (rc == SQLITE_ROW) {
        *found = true;
        *alive = sqlite3_column_int(stmt, 0) != 0;
        if (changed_at != nullptr) {
            *changed_at = str8_copy(arena, db_column_view(stmt, 1));
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_fail_material(Arena *arena, const char *context, Str8 key, const char *reason,
                             Str8 *error)
{
    Str8 shown = db_excerpt(key);
    return db_fail(arena, error, "%s: o material \"%.*s\" %s", context, (int) shown.len,
                   (const char *) shown.data, reason);
}

// Roda uma escrita de uma instrução com os textos em ?1, ?2... (vazios ficam NULL) e devolve em
// `changes` quantas linhas ela mudou.
static bool db_material_write(sqlite3 *conn, Arena *arena, const char *sql, const Str8 *texts,
                              u32 text_count, const char *context, i64 *changes, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    for (u32 i = 0; i < text_count; i++) {
        if (texts[i].len > 0) {
            db_bind_text(stmt, (int) i + 1, texts[i]);
        }
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (changes != nullptr) {
        *changes = ok ? sqlite3_changes64(conn) : 0;
    }
    return ok;
}

bool db_set_material_studied(Db *db, Arena *arena, Str8 key, bool studied, Str8 at, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = studied ? "erro ao marcar o material" : "erro ao desmarcar o material";
    if ((studied && !db_crono_check_at(db->conn, arena, at, context, error)) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool found = false;
    bool alive = false;
    bool ok = db_material_find(db->conn, arena, key, context, &found, &alive, nullptr, error);
    if (ok && !alive) {
        ok = db_fail_material(arena, context, key, "não existe ou foi excluído", error);
    }
    if (ok) {
        Str8 texts[] = {key, at};
        ok = studied ? db_material_write(db->conn, arena,
                                         "INSERT INTO material_feito (material, estudado_em) "
                                         "VALUES (?1, ?2) ON CONFLICT (material) "
                                         "DO UPDATE SET estudado_em = excluded.estudado_em",
                                         texts, 2, context, nullptr, error)
                     : db_material_write(db->conn, arena,
                                         "DELETE FROM material_feito WHERE material = ?1", texts, 1,
                                         context, nullptr, error);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

// Padrão GLOB de caractere de controle num texto de uma linha (C0, DEL, C1, os separadores de
// linha e parágrafo, metade de par UTF-16) e o mesmo aceitando a quebra de linha (LF), e os espaços
// que não podem sobrar nas pontas: as regras da importação (db_importar_materiais.sql).
#define DB_SQL_CONTROL \
    "('*[' || char(1, 45, 31, 127, 128, 45, 159, 8232, 8233, 55296, 45, 57343) || ']*')"
#define DB_SQL_CONTROL_LINES                                                                   \
    "('*[' || char(1, 45, 9, 11, 45, 31, 127, 128, 45, 159, 8232, 8233, 55296, 45, 57343) || " \
    "']*')"
#define DB_SQL_SPACES                                                                        \
    "char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202, " \
    "8239, 8287, 12288, 65279)"

// A defesa do cadastro do dono, com ?1 item, ?2 tipo, ?3 título, ?4 link, ?5 segundos e ?6
// descrição (NULL = sem): a primeira regra que o material quebra, "campo: motivo", ou nenhuma
// linha. O popup confere tudo antes (e mostra no campo); isto só pega o que mudou por fora (o
// edital reimportado com o popup aberto) ou um erro do app. As regras são as da importação.
static const char DB_SQL_MATERIAL_VALIDAR[] =
    "WITH falha (n, motivo) AS ("
    "SELECT 1, printf('item: \"%s\" não é item de edital importado', ?1) "
    "WHERE NOT EXISTS (SELECT 1 FROM item WHERE chave = ?1) "
    "UNION ALL "
    "SELECT 2, printf('tipo: \"%s\" não é um tipo de material', ?2) "
    "WHERE ?2 NOT IN (SELECT chave FROM material_tipo) "
    "UNION ALL "
    "SELECT 3, 'titulo: ' || CASE "
    "WHEN coalesce(?3, '') = '' THEN 'o texto está vazio' "
    "WHEN instr(?3, char(0)) > 0 OR ?3 GLOB " DB_SQL_CONTROL " THEN "
    "'o texto tem caractere de controle (quebra de linha, tabulação...)' "
    "WHEN ?3 <> trim(?3, " DB_SQL_SPACES ") THEN "
    "'o texto tem espaço sobrando no início ou no fim' "
    "WHEN length(?3) > 120 THEN printf('o texto tem %d caracteres (máximo 120)', length(?3)) "
    "END "
    "UNION ALL "
    "SELECT 4, 'link: ' || CASE "
    "WHEN coalesce(?4, '') = '' THEN 'o texto está vazio' "
    "WHEN instr(?4, char(0)) > 0 OR ?4 GLOB " DB_SQL_CONTROL " THEN "
    "'o texto tem caractere de controle (quebra de linha, tabulação...)' "
    "WHEN ?4 <> trim(?4, " DB_SQL_SPACES ") THEN "
    "'o texto tem espaço sobrando no início ou no fim' "
    "WHEN length(?4) > 2000 THEN printf('o texto tem %d caracteres (máximo 2000)', length(?4)) "
    "ELSE link_problema(?4) END "
    "UNION ALL "
    "SELECT 5, 'tipo: o link é do YouTube; o tipo é \"video\"' "
    "WHERE ?2 IS NOT 'video' AND youtube_id(?4) IS NOT NULL "
    "UNION ALL "
    "SELECT 6, printf('segundos: %d está fora da faixa (1 a 359999)', ?5) "
    "WHERE ?5 NOT BETWEEN 1 AND 359999 "
    "UNION ALL "
    "SELECT 7, 'descricao: ' || CASE "
    "WHEN ?6 = '' THEN 'o texto está vazio' "
    "WHEN instr(?6, char(0)) > 0 OR ?6 GLOB " DB_SQL_CONTROL_LINES " THEN "
    "'o texto tem caractere de controle (só a quebra de linha é aceita)' "
    "WHEN ?6 <> trim(?6, " DB_SQL_SPACES " || char(10)) THEN "
    "'o texto tem espaço sobrando no início ou no fim' "
    "WHEN length(?6) > 300 THEN printf('o texto tem %d caracteres (máximo 300)', length(?6)) "
    "END) "
    "SELECT motivo FROM falha WHERE motivo IS NOT NULL ORDER BY n LIMIT 1";

// O cache do vídeo ou da lista ?1 existe (nasce com tudo a buscar).
static const char DB_SQL_YOUTUBE_GARANTIR[] =
    "INSERT INTO youtube (id, lista, miniatura_de) "
    "VALUES (?1, length(?1) <> 11, iif(length(?1) = 11, ?1, NULL)) ON CONFLICT (id) DO NOTHING";

// Cadastro do dono (?1 item, ?2 tipo, ?3 título, ?4 link, ?5 youtube, ?6 segundos, ?7 descrição,
// ?8 agora): a chave é "dono-AAAAMMDD-HHMMSS" do instante; se já existe (outro cadastro no mesmo
// segundo), "-2", "-3"... até "-99". Devolve a chave; nenhuma linha se as 99 já existem.
static const char DB_SQL_MATERIAL_CRIAR[] =
    "INSERT INTO material (chave, item, tipo, titulo, link, youtube, segundos, descricao, ordem, "
    "autor, lote, criado_em, alterado_em) "
    "SELECT chave, ?1, ?2, ?3, ?4, ?5, ?6, ?7, NULL, 'dono', NULL, ?8, ?8 "
    "FROM (WITH RECURSIVE n (k) AS (SELECT 1 UNION ALL SELECT k + 1 FROM n WHERE k < 99) "
    "SELECT 'dono-' || strftime('%Y%m%d-%H%M%S', ?8) || iif(k = 1, '', '-' || k) AS chave "
    "FROM n WHERE NOT EXISTS (SELECT 1 FROM material AS m "
    "WHERE m.chave = 'dono-' || strftime('%Y%m%d-%H%M%S', ?8) || iif(k = 1, '', '-' || k)) "
    "ORDER BY k LIMIT 1) "
    "RETURNING chave";

// O dono edita o material vivo ?9 (os campos como em DB_SQL_MATERIAL_CRIAR): o conteúdo passa a ser
// dele. Salvar sem mudar nada não muda nada (nem o autor): nenhuma linha mudada.
static const char DB_SQL_MATERIAL_EDITAR[] =
    "UPDATE material SET item = ?1, tipo = ?2, titulo = ?3, link = ?4, youtube = ?5, "
    "segundos = ?6, descricao = ?7, autor = 'dono', lote = NULL, alterado_em = ?8 "
    "WHERE chave = ?9 AND excluido_em IS NULL "
    "AND (item IS NOT ?1 OR tipo IS NOT ?2 OR titulo IS NOT ?3 OR link IS NOT ?4 "
    "OR segundos IS NOT ?6 OR descricao IS NOT ?7)";

// Liga os campos do material a uma das instruções acima (?1 a ?8; ?9 é a chave na edição). Os
// vazios ficam NULL, e os textos vazios obrigatórios viram '' (a validação os recusa).
static void db_material_bind_input(sqlite3_stmt *stmt, const Db_MaterialInput *in, Str8 youtube,
                                   Str8 now)
{
    db_bind_text(stmt, 1, in->item);
    db_bind_text(stmt, 2, in->type);
    db_bind_text(stmt, 3, in->title);
    db_bind_text(stmt, 4, in->link);
    if (youtube.len > 0) {
        db_bind_text(stmt, 5, youtube);
    }
    if (in->seconds != 0) {
        db_bind_i64(stmt, 6, in->seconds);
    }
    if (in->description.len > 0) {
        db_bind_text(stmt, 7, in->description);
    }
    db_bind_text(stmt, 8, now);
}

// A validação do cadastro: `failure` recebe "campo: motivo", ou fica vazio.
static bool db_material_validate(sqlite3 *conn, Arena *arena, const Db_MaterialInput *in,
                                 const char *context, Str8 *failure, Str8 *error)
{
    *failure = (Str8) {};
    sqlite3_stmt *stmt = db_prepare(conn, arena, DB_SQL_MATERIAL_VALIDAR, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, in->item);
    db_bind_text(stmt, 2, in->type);
    db_bind_text(stmt, 3, in->title);
    db_bind_text(stmt, 4, in->link);
    if (in->seconds != 0) {
        db_bind_i64(stmt, 5, in->seconds);
    }
    if (in->description.len > 0) {
        db_bind_text(stmt, 6, in->description);
    }
    int rc = sqlite3_step(stmt);
    bool ok =
        rc == SQLITE_ROW || rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    if (rc == SQLITE_ROW) {
        *failure = str8_copy(arena, db_column_view(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return ok;
}

bool db_save_material(Db *db, Arena *arena, Str8 key, Str8 seen, const Db_MaterialInput *in,
                      Str8 now, Str8 *out_key, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && in != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (out_key != nullptr) {
        *out_key = (Str8) {};
    }
    bool create = key.len == 0;
    const char *context = create ? "erro ao cadastrar o material" : "erro ao salvar o material";
    if (!db_crono_check_at(db->conn, arena, now, context, error)) {
        return false;
    }
    // O que o popup manda vai para o banco e volta para a tela: só texto legível.
    if (!utf8_is_valid(in->item) || !utf8_is_valid(in->type) || !utf8_is_valid(in->title) ||
        !utf8_is_valid(in->link) || !utf8_is_valid(in->description)) {
        return db_fail(arena, error, "%s: o material tem texto que não é UTF-8", context);
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool ok = true;
    if (!create) {
        bool found = false;
        bool alive = false;
        Str8 changed_at = {};
        ok = db_material_find(db->conn, arena, key, context, &found, &alive, &changed_at, error);
        if (ok && !found) {
            ok = db_fail_material(arena, context, key, "não existe", error);
        } else if (ok && (!alive || !str8_equal(changed_at, seen))) {
            db_rollback(db->conn); // mudou por fora depois que o popup abriu: `error` vazio
            return false;
        }
    }
    Str8 failure = {};
    ok = ok && db_material_validate(db->conn, arena, in, context, &failure, error);
    if (ok && failure.len > 0) {
        *error = failure;
        ok = false;
    }
    Str8 youtube = db_youtube_id(in->link, nullptr);
    if (ok && youtube.len > 0) {
        Str8 texts[] = {youtube};
        ok = db_material_write(db->conn, arena, DB_SQL_YOUTUBE_GARANTIR, texts, 1, context, nullptr,
                               error);
    }
    sqlite3_stmt *stmt =
        ok ? db_prepare(db->conn, arena, create ? DB_SQL_MATERIAL_CRIAR : DB_SQL_MATERIAL_EDITAR,
                        context, error)
           : nullptr;
    if (stmt != nullptr) {
        db_material_bind_input(stmt, in, youtube, now);
        if (!create) {
            db_bind_text(stmt, 9, key);
        }
        int rc = sqlite3_step(stmt);
        if (create && rc == SQLITE_ROW) {
            if (out_key != nullptr) {
                *out_key = str8_copy(arena, db_column_view(stmt, 0));
            }
            rc = sqlite3_step(stmt);
        } else if (create && rc == SQLITE_DONE) {
            ok = db_fail(arena, error, "%s: as chaves deste segundo acabaram (99 cadastros)",
                         context);
        }
        if (ok && rc != SQLITE_DONE) {
            ok = db_fail_sqlite(db->conn, arena, rc, context, error);
        }
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_delete_material(Db *db, Arena *arena, Str8 key, Str8 seen, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao excluir o material";
    if (!db_crono_check_at(db->conn, arena, now, context, error)) {
        return false;
    }
    i64 changes = 0;
    Str8 texts[] = {key, now, seen};
    if (key.len > 0 && key.len <= DB_MAX_KEY_BYTES &&
        !db_material_write(db->conn, arena,
                           "UPDATE material SET excluido_em = ?2, excluido_lote = NULL "
                           "WHERE chave = ?1 AND excluido_em IS NULL "
                           "AND (coalesce(?3, '') = '' OR alterado_em = ?3)",
                           texts, 3, context, &changes, error)) {
        return false;
    }
    if (changes == 1) {
        return true;
    }
    bool found = false;
    bool alive = false;
    Str8 changed_at = {};
    if (!db_material_find(db->conn, arena, key, context, &found, &alive, &changed_at, error)) {
        return false;
    }
    return db_fail_material(arena, context, key,
                            alive ? "mudou depois que você o abriu (um agente o atualizou): ele "
                                    "não foi excluído; abra de novo para ver a versão nova"
                                  : "não existe ou já foi excluído",
                            error);
}

bool db_restore_material(Db *db, Arena *arena, Str8 key, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao restaurar o material";
    i64 changes = 0;
    Str8 texts[] = {key};
    if (key.len > 0 && key.len <= DB_MAX_KEY_BYTES &&
        !db_material_write(db->conn, arena,
                           "UPDATE material SET excluido_em = NULL "
                           "WHERE chave = ?1 AND excluido_em IS NOT NULL AND excluido_lote IS NULL",
                           texts, 1, context, &changes, error)) {
        return false;
    }
    return changes == 1 || db_fail_material(arena, context, key,
                                            "não foi excluído pelo app (nada a restaurar)", error);
}

// ---- Cache do YouTube ---------------------------------------------------------------------------

// Os vídeos e listas de materiais vivos: a fila só busca o que alguém vai ver. O IN monta o
// conjunto uma vez (o material não tem índice em youtube).
// O que falta buscar, de um vídeo citado por algum material vivo. O primeiro termo é o do índice
// parcial youtube_a_buscar (migração 30), igual, para o SQLite usá-lo: a fila lê só as pendentes,
// sem passar pelas linhas de todos os vídeos (cada uma com a miniatura).
#define DB_SQL_YOUTUBE_A_BUSCAR                                                     \
    "(y.dados = 'buscar' OR (y.imagem = 'buscar' AND y.miniatura_de IS NOT NULL)) " \
    "AND EXISTS (SELECT 1 FROM material AS m WHERE m.youtube = y.id AND m.excluido_em IS NULL)"

// O que buscar agora (?1): o oEmbed que falta e a miniatura que falta e já tem de qual vídeo vir
// (numa lista, só depois do oEmbed). Primeiro o que nunca falhou. Até ?2 linhas.
static const char DB_SQL_YOUTUBE_FILA[] =
    "SELECT y.id, y.lista, y.dados = 'buscar', iif(y.imagem = 'buscar', y.miniatura_de, NULL) "
    "FROM youtube AS y WHERE (y.proxima_em IS NULL OR y.proxima_em <= ?1) "
    "AND " DB_SQL_YOUTUBE_A_BUSCAR " ORDER BY y.tentativas, y.id LIMIT ?2";

// Quando a fila volta a ter algo (a próxima tentativa adiada depois de ?1); NULL = nada adiado.
static const char DB_SQL_YOUTUBE_PROXIMA[] =
    "SELECT min(y.proxima_em) FROM youtube AS y WHERE y.proxima_em > ?1 "
    "AND " DB_SQL_YOUTUBE_A_BUSCAR;

// Chegou o oEmbed (?1 id, ?2 JSON, ?3 agora). Título (até 300 caracteres) e canal (até 200) sem
// caractere de controle, e, numa lista, o vídeo da miniatura (de thumbnail_url
// "https://i.ytimg.com/vi/<id>/..."). JSON inválido (um portal de rede que responde HTML com 200)
// conta como falha passageira; JSON sem título aceitável, como "o YouTube não tem". A miniatura de
// uma lista sem vídeo reconhecível fica ausente. Vale também sobre "ausente".
static const char DB_SQL_YOUTUBE_DADOS_OK[] =
    "WITH r (j) AS (SELECT iif(json_valid(?2), ?2, NULL)), "
    "c (j, titulo, canal, mini) AS (SELECT j, "
    "CASE WHEN json_type(j, '$.title') = 'text' "
    "AND length(trim(j ->> '$.title')) BETWEEN 1 AND 300 "
    "AND instr(j ->> '$.title', char(0)) = 0 "
    "AND (j ->> '$.title') NOT GLOB " DB_SQL_CONTROL " THEN trim(j ->> '$.title') END, "
    "CASE WHEN json_type(j, '$.author_name') = 'text' "
    "AND length(trim(j ->> '$.author_name')) BETWEEN 1 AND 200 "
    "AND instr(j ->> '$.author_name', char(0)) = 0 "
    "AND (j ->> '$.author_name') NOT GLOB " DB_SQL_CONTROL " THEN trim(j ->> '$.author_name') "
    "END, "
    "CASE WHEN json_type(j, '$.thumbnail_url') = 'text' "
    "AND substr(j ->> '$.thumbnail_url', 1, 23) = 'https://i.ytimg.com/vi/' "
    "AND substr(j ->> '$.thumbnail_url', 35, 1) = '/' "
    "AND substr(j ->> '$.thumbnail_url', 24, 11) NOT GLOB '*[^A-Za-z0-9_-]*' "
    "THEN substr(j ->> '$.thumbnail_url', 24, 11) END "
    "FROM r) "
    "UPDATE youtube SET "
    "dados = CASE WHEN c.j IS NULL THEN 'buscar' WHEN c.titulo IS NULL THEN 'ausente' "
    "ELSE 'ok' END, "
    "titulo = iif(c.j IS NULL, NULL, c.titulo), "
    "canal = iif(c.j IS NULL, NULL, c.canal), "
    "miniatura_de = iif(lista AND c.j IS NOT NULL AND imagem <> 'ok', c.mini, miniatura_de), "
    "imagem = CASE WHEN NOT lista OR c.j IS NULL OR imagem = 'ok' THEN imagem "
    "WHEN c.mini IS NULL THEN 'ausente' ELSE 'buscar' END, "
    "tentativas = iif(c.j IS NULL, min(tentativas + 1, 1000000), 0), "
    "proxima_em = iif(c.j IS NULL, "
    "datetime(?3, printf('+%d minutes', min(1440, 1 << min(20, 2 * tentativas)))), proxima_em), "
    "buscado_em = iif(c.j IS NULL, buscado_em, ?3) "
    "FROM c WHERE youtube.id = ?1 AND youtube.dados <> 'ok'";

// O YouTube respondeu que não tem o oEmbed (?1 id, ?2 agora): não se busca de novo. Uma lista sem
// oEmbed não tem de onde tirar a miniatura.
static const char DB_SQL_YOUTUBE_DADOS_AUSENTE[] =
    "UPDATE youtube SET dados = 'ausente', "
    "imagem = iif(lista AND imagem = 'buscar', 'ausente', imagem), "
    "tentativas = 0, buscado_em = ?2 WHERE id = ?1 AND dados = 'buscar'";

// Chegou a miniatura (?1 id, ?2 bytes JPEG já conferidos em C, ?3 agora). Vale sobre "ausente".
static const char DB_SQL_YOUTUBE_IMAGEM_OK[] =
    "UPDATE youtube SET imagem = 'ok', miniatura = ?2, tentativas = 0, buscado_em = ?3 "
    "WHERE id = ?1 AND imagem <> 'ok' AND miniatura_de IS NOT NULL";

// Nem mqdefault.jpg nem hqdefault.jpg existem (?1 id, ?2 agora).
static const char DB_SQL_YOUTUBE_IMAGEM_AUSENTE[] =
    "UPDATE youtube SET imagem = 'ausente', tentativas = 0, buscado_em = ?2 "
    "WHERE id = ?1 AND imagem = 'buscar'";

// Falha passageira (?1 id, ?2 agora, ?3 1 se foi a miniatura): mais uma tentativa e a próxima
// adiada em 1, 4, 16, 64, 256, 1024 minutos e depois 1 dia (1440), sempre (4^tentativas, até 1
// dia). Na miniatura já guardada (o decodificador a recusou), descarta os bytes e volta a buscá-la.
static const char DB_SQL_YOUTUBE_FALHA[] =
    "UPDATE youtube SET tentativas = min(tentativas + 1, 1000000), "
    "proxima_em = datetime(?2, printf('+%d minutes', min(1440, 1 << min(20, 2 * tentativas)))), "
    "imagem = iif(?3 AND imagem = 'ok', 'buscar', imagem), "
    "miniatura = iif(?3 AND imagem = 'ok', NULL, miniatura) WHERE id = ?1";

bool db_youtube_queue(Db *db, Arena *arena, Str8 now, u32 max, Db_YoutubeQueue *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    ASSERT(max >= 1 && max <= 1000);
    db_call_begin(db, error);
    *out = (Db_YoutubeQueue) {};
    const char *context = "erro ao ler a fila do YouTube";
    if (!db_crono_check_at(db->conn, arena, now, context, error)) {
        return false;
    }
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message);
    sqlite3_stmt *stmt =
        ok ? db_prepare(db->conn, scratch.arena, DB_SQL_YOUTUBE_FILA, context, &message) : nullptr;
    ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, now);
        db_bind_i64(stmt, 2, max);
        out->items = PUSH_ARRAY(arena, Db_YoutubeFetch, max);
        int rc = SQLITE_ROW;
        while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            Db_YoutubeFetch *item = out->count < max ? &out->items[out->count++] : nullptr;
            ok = item != nullptr && db_column_utf8(stmt, 0, arena, &item->id) &&
                 db_column_utf8(stmt, 3, arena, &item->image_of) &&
                 (db_is_video_id(item->id) || db_is_youtube_text(item->id, 12, 64)) &&
                 (item->image_of.len == 0 || db_is_video_id(item->image_of));
            if (ok) {
                item->playlist = sqlite3_column_int(stmt, 1) != 0;
                item->need_data = sqlite3_column_int(stmt, 2) != 0;
            } else {
                db_material_inconsistent(db->conn, scratch.arena, context, db_column_view(stmt, 0),
                                         &message);
            }
        }
        if (ok && rc != SQLITE_DONE) {
            ok = db_fail_sqlite(db->conn, scratch.arena, rc, context, &message);
        }
        sqlite3_finalize(stmt);
    }
    stmt = ok ? db_prepare(db->conn, scratch.arena, DB_SQL_YOUTUBE_PROXIMA, context, &message)
              : nullptr;
    ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, now);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_ROW ||
             db_fail_sqlite(db->conn, scratch.arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context,
                            &message);
        ok = ok && db_column_utf8(stmt, 0, arena, &out->next_at);
        sqlite3_finalize(stmt);
    }
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok) {
        arena_pop_to(arena, start);
        *out = (Db_YoutubeQueue) {};
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

bool db_youtube_store(Db *db, Arena *arena, Str8 id, Db_YoutubePart part, Db_FetchOutcome outcome,
                      Str8 body, Str8 now, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    ASSERT(part == DB_YOUTUBE_DATA || part == DB_YOUTUBE_IMAGE);
    ASSERT(outcome == DB_FETCH_OK || outcome == DB_FETCH_MISSING || outcome == DB_FETCH_FAILED);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o cache do YouTube";
    if (!db_crono_check_at(db->conn, arena, now, context, error)) {
        return false;
    }
    if (!db_is_video_id(id) && !db_is_playlist_id(id)) {
        Str8 shown = db_excerpt(id);
        return db_fail(arena, error, "%s: \"%.*s\" não é id de vídeo ou lista do YouTube", context,
                       (int) shown.len, (const char *) shown.data);
    }
    // O corpo é dado de fora: o que não serve conta como falha passageira, nunca chega ao SQL.
    if (outcome == DB_FETCH_OK && part == DB_YOUTUBE_DATA &&
        (body.len > DB_YOUTUBE_JSON_MAX || !utf8_is_valid(body) ||
         (body.len > 0 && memchr(body.data, 0, body.len) != nullptr))) {
        outcome = DB_FETCH_FAILED;
    }
    if (outcome == DB_FETCH_OK && part == DB_YOUTUBE_IMAGE &&
        (body.len < 4 || body.len > DB_YOUTUBE_IMAGE_MAX ||
         !str8_starts_with(body, S8("\xFF\xD8\xFF")))) {
        outcome = DB_FETCH_FAILED;
    }
    const char *sql = DB_SQL_YOUTUBE_FALHA;
    if (outcome == DB_FETCH_OK) {
        sql = part == DB_YOUTUBE_DATA ? DB_SQL_YOUTUBE_DADOS_OK : DB_SQL_YOUTUBE_IMAGEM_OK;
    } else if (outcome == DB_FETCH_MISSING) {
        sql =
            part == DB_YOUTUBE_DATA ? DB_SQL_YOUTUBE_DADOS_AUSENTE : DB_SQL_YOUTUBE_IMAGEM_AUSENTE;
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Str8 texts[] = {id};
    bool ok = db_material_write(db->conn, arena, DB_SQL_YOUTUBE_GARANTIR, texts, 1, context,
                                nullptr, error);
    sqlite3_stmt *stmt = ok ? db_prepare(db->conn, arena, sql, context, error) : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, id);
        if (outcome == DB_FETCH_OK && part == DB_YOUTUBE_DATA) {
            db_bind_text(stmt, 2, body);
            db_bind_text(stmt, 3, now);
        } else if (outcome == DB_FETCH_OK) {
            int rc = sqlite3_bind_blob64(stmt, 2, body.data, body.len, SQLITE_STATIC);
            ASSERT(rc == SQLITE_OK);
            db_bind_text(stmt, 3, now);
        } else {
            db_bind_text(stmt, 2, now);
            if (outcome == DB_FETCH_FAILED) {
                db_bind_i64(stmt, 3, part == DB_YOUTUBE_IMAGE ? 1 : 0);
            }
        }
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

// O estado de uma parte do cache ('buscar', 'ok', 'ausente'); false para outro texto.
static bool db_youtube_state(Str8 text, Db_YoutubeState *out)
{
    if (str8_equal(text, S8("buscar"))) {
        *out = DB_YOUTUBE_PENDING;
    } else if (str8_equal(text, S8("ok"))) {
        *out = DB_YOUTUBE_OK;
    } else if (str8_equal(text, S8("ausente"))) {
        *out = DB_YOUTUBE_MISSING;
    } else {
        return false;
    }
    return true;
}

bool db_youtube_get(Db *db, Arena *arena, Str8 id, Db_YoutubeCache *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_YoutubeCache) {};
    const char *context = "erro ao ler o cache do YouTube";
    if (id.len == 0 || id.len > DB_MAX_KEY_BYTES) {
        return true; // nunca buscado
    }
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "SELECT lista, dados, imagem, titulo, canal, miniatura_de, "
                                    "miniatura FROM youtube WHERE id = ?1",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, id);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW || rc == SQLITE_DONE ||
              db_fail_sqlite(db->conn, arena, rc, context, error);
    if (rc == SQLITE_ROW) {
        const void *thumbnail = sqlite3_column_blob(stmt, 6);
        int bytes = sqlite3_column_bytes(stmt, 6);
        ok = db_youtube_state(db_column_view(stmt, 1), &out->data) &&
             db_youtube_state(db_column_view(stmt, 2), &out->image) &&
             db_column_utf8(stmt, 3, arena, &out->title) &&
             db_column_utf8(stmt, 4, arena, &out->channel) &&
             db_column_utf8(stmt, 5, arena, &out->image_of) && bytes >= 0 &&
             (u64) bytes <= DB_YOUTUBE_IMAGE_MAX;
        if (ok && thumbnail != nullptr && bytes > 0) {
            u8 *copy = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) bytes);
            memcpy(copy, thumbnail, (size_t) bytes);
            out->thumbnail = str8(copy, (u64) bytes);
        }
        if (ok) {
            out->found = true;
            out->playlist = sqlite3_column_int(stmt, 0) != 0;
        } else {
            *out = (Db_YoutubeCache) {};
            db_material_inconsistent(db->conn, arena, context, id, error);
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}
