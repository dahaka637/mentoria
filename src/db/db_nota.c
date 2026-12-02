// db_nota.c — as notas de revisão (ver a seção "Notas" de db.h; o formato e o guia
// dos agentes em brain/API/conteudo/notas.md): a regra dos caminhos de arquivo
// (db_note_path_problem), as imagens que um markdown mostra, os arquivos que um arquivo de notas
// cita (db_note_files), a importação (db_import_notas), a leitura para a tela (db_load_notes,
// db_load_note) e o progresso do dono (db_mark_note_reviewed, db_unmark_note_reviewed,
// db_set_note_favorite).
//
// A importação é SQL, em db_importar_notas.sql, como a dos materiais; a regra dos caminhos e as
// imagens do markdown (pelo parser de src/markdown, o mesmo da tela) entram nela como funções da
// conexão (arquivo_problema, markdown_imagens), em SQLITE_DIRECTONLY como as dos materiais:
// nenhum objeto do esquema depende delas. Os arquivos citados chegam lidos e conferidos por quem
// importa (Db_NoteFile) e vão para uma tabela temporária que o script consulta. A leitura é pelas
// visões dos agentes (v_nota, v_nota_item), numa transação de leitura, e confere o que vem do
// banco: banco inconsistente vira erro.

static const u8 DB_SQL_IMPORTAR_NOTAS[] = {
#embed "db_importar_notas.sql"
};

// ---- Caminhos de arquivo (C puro) ---------------------------------------------------------------

#define DB_NOTE_PATH_SHAPE                                                                        \
    "use um caminho relativo à pasta do arquivo JSON, com as pastas separadas por / e só letras " \
    "sem acento, algarismos, ponto, _ e - (como notas/lp-crase.md)"
#define DB_NOTE_PATH_MARKDOWN "o texto de uma nota vem num arquivo .md"
#define DB_NOTE_PATH_IMAGE    "a imagem é um arquivo .png, .jpg ou .jpeg"
#define DB_NOTE_PATH_RESERVED                                                                    \
    "CON, PRN, AUX, NUL, COM0 a COM9 e LPT0 a LPT9 são nomes de dispositivo no Windows (também " \
    "com extensão, como con.md): use outro nome"

// A parte de um caminho é um nome de dispositivo do Windows: CON, PRN, AUX, NUL, COM0–COM9 ou
// LPT0–LPT9, em qualquer caixa, sozinho ou antes do primeiro ponto (até o Windows 10, "nul.png"
// e "con.md" são o dispositivo, e abrir "con.md" espera o console).
static bool db_note_reserved_part(Str8 part)
{
    Str8 base = str8_prefix(part, str8_find(part, S8("."), 0));
    if (base.len != 3 && base.len != 4) {
        return false;
    }
    static const char *const names[] = {"con", "prn", "aux", "nul", "com", "lpt"};
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        if (db_equal_nocase(str8_prefix(base, 3), str8_cstr(names[i])) &&
            (base.len == 3 ? i < 4 : i >= 4 && base.data[3] >= '0' && base.data[3] <= '9')) {
            return true;
        }
    }
    return false;
}

Str8 db_note_path_problem(Str8 path, bool image)
{
    // Uma parte não começa por '.': nem ".." (sair da pasta), nem "." nem arquivo oculto.
    bool part_start = true;
    u64 part_begin = 0;
    for (u64 i = 0; i < path.len; i++) {
        u8 c = path.data[i];
        if (c == '/') {
            if (part_start) {
                return S8(DB_NOTE_PATH_SHAPE); // '/' no começo ou "//"
            }
            if (db_note_reserved_part(str8_substr(path, part_begin, i))) {
                return S8(DB_NOTE_PATH_RESERVED);
            }
            part_start = true;
            part_begin = i + 1;
            continue;
        }
        if (!db_is_ascii_alnum(c) && c != '_' && c != '-' && (c != '.' || part_start)) {
            return S8(DB_NOTE_PATH_SHAPE);
        }
        part_start = false;
    }
    if (part_start) {
        return S8(DB_NOTE_PATH_SHAPE); // vazio ou '/' no fim
    }
    if (db_note_reserved_part(str8_skip(path, part_begin))) {
        return S8(DB_NOTE_PATH_RESERVED);
    }
    if (image) {
        bool ok = str8_ends_with(path, S8(".png")) || str8_ends_with(path, S8(".jpg")) ||
                  str8_ends_with(path, S8(".jpeg"));
        return ok ? (Str8) {} : S8(DB_NOTE_PATH_IMAGE);
    }
    return str8_ends_with(path, S8(".md")) ? (Str8) {} : S8(DB_NOTE_PATH_MARKDOWN);
}

// ---- As imagens que um markdown mostra ----------------------------------------------------------
// Para a importação conferir que o markdown mostra só as imagens que vieram com a nota, e cada uma
// delas. Quem decide o que o markdown mostra é o mesmo parser da tela (src/markdown,
// MD_CONCURSEIRO): as imagens em linha, por referência e por <img src>, fora do código, das
// fórmulas e dos comentários. A descrição de uma imagem é o texto alternativo dela: o que está
// dentro não conta.

// Uma imagem achada: {"alvo": ..., "linha": ...} em `out`, depois de uma vírgula se não é a
// primeira. O alvo vai como texto JSON (aspas, barra invertida e controle escapados).
static void db_note_emit_image(sqlite3_str *out, Str8 target, u32 line, bool *first)
{
    sqlite3_str_appendall(out, *first ? "{\"alvo\":\"" : ",{\"alvo\":\"");
    *first = false;
    for (u64 i = 0; i < target.len; i++) {
        u8 c = target.data[i];
        if (c == '"' || c == '\\') {
            sqlite3_str_appendchar(out, 1, '\\');
            sqlite3_str_appendchar(out, 1, (char) c);
        } else if (c < 0x20) {
            sqlite3_str_appendf(out, "\\u%04x", c);
        } else {
            sqlite3_str_appendchar(out, 1, (char) c);
        }
    }
    sqlite3_str_appendf(out, "\",\"linha\":%u}", line);
}

// Toda imagem do dialeto nasce de um "![" ou de uma tag <img (em qualquer caixa) no texto: sem
// nenhum dos dois, o markdown não mostra imagem e a análise inteira (a importação de questões faz
// uma por enunciado, explicação e alternativa) é dispensada.
static bool db_note_may_show_images(Str8 markdown)
{
    for (u64 i = 0; i + 1 < markdown.len; i++) {
        const u8 *c = markdown.data + i;
        if ((c[0] == '!' && c[1] == '[') ||
            (c[0] == '<' && i + 3 < markdown.len && (c[1] | 0x20u) == 'i' &&
             (c[2] | 0x20u) == 'm' && (c[3] | 0x20u) == 'g')) {
            return true;
        }
    }
    return false;
}

// As imagens de `markdown`, na ordem da árvore (as das notas de rodapé no fim), como uma lista JSON
// em `out` (sem os colchetes). A linha de cada uma é a do começo dela, contada no texto analisado
// (o parser só troca bytes inválidos por U+FFFD: os fins de linha são os de `markdown`).
static void db_note_scan_images(Str8 markdown, sqlite3_str *out)
{
    if (!db_note_may_show_images(markdown)) {
        return;
    }
    TempArena scratch = scratch_begin(nullptr, 0);
    Md_Document doc = md_parse(scratch.arena, markdown, MD_CONCURSEIRO);
    if (doc.root != nullptr) {
        // O começo de cada linha, para achar a de uma imagem por busca binária (as imagens das
        // notas de rodapé vêm fora da ordem do texto).
        u32 line_count = 1;
        for (u64 i = 0; i < doc.source.len; i++) {
            line_count += doc.source.data[i] == '\n' ? 1u : 0u;
        }
        u32 *line_start = PUSH_ARRAY_NO_ZERO(scratch.arena, u32, line_count);
        line_start[0] = 0;
        for (u32 i = 0, k = 1; i < doc.source.len; i++) {
            if (doc.source.data[i] == '\n') {
                line_start[k++] = i + 1;
            }
        }
        bool first = true;
        Md_Walk walk = md_walk_begin(doc.root);
        while (md_walk_next(&walk)) {
            if (!walk.entering || walk.node->type != MD_IMAGE) {
                continue;
            }
            md_walk_skip_children(&walk);
            u32 lo = 0;
            u32 hi = line_count;
            while (hi - lo > 1) {
                u32 mid = lo + (hi - lo) / 2;
                if (line_start[mid] <= walk.node->begin) {
                    lo = mid;
                } else {
                    hi = mid;
                }
            }
            db_note_emit_image(out, walk.node->link.url, lo + 1, &first);
        }
    }
    scratch_end(scratch);
}

// ---- As regras como funções da conexão --------------------------------------------------------

// arquivo_problema(caminho, imagem): por que o caminho não serve (db_note_path_problem); NULL se
// serve.
static void db_sql_path_problem(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    ASSERT(argc == 2);
    Str8 path = {};
    if (!db_sql_text_arg(context, argv[0], &path)) {
        return;
    }
    Str8 problem = db_note_path_problem(path, sqlite3_value_int(argv[1]) != 0);
    if (problem.len == 0) {
        sqlite3_result_null(context);
        return;
    }
    sqlite3_result_text(context, (const char *) problem.data, (int) problem.len, SQLITE_STATIC);
}

// markdown_imagens(markdown): as imagens que o markdown mostra, [{"alvo": ..., "linha": ...}].
static void db_sql_markdown_images(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    ASSERT(argc == 1);
    Str8 text = {};
    if (!db_sql_text_arg(context, argv[0], &text)) {
        return;
    }
    while (text.len > 0 && (text.data[text.len - 1] == ' ' || text.data[text.len - 1] == '\t' ||
                            text.data[text.len - 1] == '\n')) {
        text.len--;
    }
    sqlite3_str *out = sqlite3_str_new(sqlite3_context_db_handle(context));
    sqlite3_str_appendchar(out, 1, '[');
    // Mais bytes que 4 por caractere do limite: o texto é recusado pelo tamanho, e analisá-lo
    // seria trabalho (e memória) perdido.
    if (text.len <= 4ull * DB_NOTE_MARKDOWN_MAX) {
        db_note_scan_images(text, out);
    }
    sqlite3_str_appendchar(out, 1, ']');
    int length = sqlite3_str_length(out);
    char *json = sqlite3_str_finish(out);
    if (json == nullptr) {
        sqlite3_result_error_nomem(context);
        return;
    }
    sqlite3_result_text(context, json, length, sqlite3_free);
}

// O byte `i` começa uma letra ou um algarismo: ASCII, ou um caractere a partir de U+00C0 (as letras
// acentuadas), menos × e ÷ e o bloco U+2000–U+2FFF (pontuação, setas e símbolos: — “ ” …).
static bool db_note_letter_at(Str8 text, u64 i)
{
    u8 c = text.data[i];
    u32 lower = (u32) c | 0x20u;
    if ((c >= '0' && c <= '9') || (lower >= 'a' && lower <= 'z')) {
        return true;
    }
    if (c < 0xC3u || c == 0xE2u || c >= 0xF5u) {
        return false; // ASCII que não é letra, continuação, símbolos do Latin-1 (· § º), U+2xxx
    }
    u8 next = i + 1 < text.len ? text.data[i + 1] : 0;
    return c != 0xC3u || (next != 0x97u && next != 0xB7u); // × e ÷
}

// Palavras do markdown (Db_NoteSummary.words): sequências sem espaço com ao menos uma letra ou um
// algarismo; "##", "-", "|", "·", "×" e "—" sozinhos não contam.
static u32 db_note_count_words(Str8 text)
{
    u32 words = 0;
    bool counted = false; // a sequência atual já contou
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            counted = false;
        } else if (!counted && db_note_letter_at(text, i)) {
            words++;
            counted = true;
        }
    }
    return words;
}

// palavras(markdown): o número de palavras. Só em instrução direta (a importação das notas grava o
// número em nota.palavras; a migração 21 o calculou para as que já estavam).
static void db_sql_note_words(sqlite3_context *context, int argc, sqlite3_value **argv)
{
    ASSERT(argc == 1);
    Str8 text = {};
    if (!db_sql_text_arg(context, argv[0], &text)) {
        return;
    }
    sqlite3_result_int64(context, (sqlite3_int64) db_note_count_words(text));
}

static bool db_note_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error)
{
    // DIRECTONLY, como as dos materiais: o esquema não pode depender delas.
    int flags = SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_DIRECTONLY;
    int rc = sqlite3_create_function_v2(conn, "arquivo_problema", 2, flags, nullptr,
                                        db_sql_path_problem, nullptr, nullptr, nullptr);
    if (rc == SQLITE_OK) {
        rc = sqlite3_create_function_v2(conn, "markdown_imagens", 1, flags, nullptr,
                                        db_sql_markdown_images, nullptr, nullptr, nullptr);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_create_function_v2(conn, "palavras", 1, flags, nullptr, db_sql_note_words,
                                        nullptr, nullptr, nullptr);
    }
    return rc == SQLITE_OK || db_fail_sqlite(conn, arena, rc, context, error);
}

// ---- Os arquivos citados ----------------------------------------------------------------------

// O "arquivo" de cada nota e de cada imagem, na ordem do arquivo, dentro dos limites das listas
// (100 notas, 20 imagens): o mesmo recorte do script da importação.
static const char DB_SQL_NOTA_ARQUIVOS[] =
    "WITH a (j) AS (SELECT jsonb(?1)), "
    "n AS (SELECT e.key AS i, e.value AS obj FROM a, jsonb_each(a.j, '$.notas') AS e "
    "WHERE json_type(a.j, '$.notas') = 'array' AND e.type = 'object' AND e.key < 100) "
    "SELECT caminho, imagem FROM ("
    "SELECT n.i, -1 AS k, n.obj ->> '$.arquivo' AS caminho, 0 AS imagem FROM n "
    "WHERE json_type(n.obj, '$.arquivo') = 'text' "
    "UNION ALL "
    "SELECT n.i, e.key, e.value ->> '$.arquivo', 1 FROM n, jsonb_each(n.obj, '$.imagens') AS e "
    "WHERE json_type(n.obj, '$.imagens') = 'array' AND e.type = 'object' AND e.key < 20 "
    "AND json_type(e.value, '$.arquivo') = 'text') "
    "ORDER BY i, k";

// O maior caminho aceito (caracteres; os aceitos são ASCII, então bytes também).
#define DB_NOTE_PATH_MAX 200

bool db_note_files(Db *db, Arena *arena, Str8 json, Db_NoteFile **files, u32 *count, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && files != nullptr && count != nullptr &&
           error != nullptr);
    db_call_begin(db, error);
    *files = nullptr;
    *count = 0;
    if (!db_check_json(db, arena, &json, error)) {
        return false;
    }
    const char *context = "erro ao ler os arquivos das notas";
    TempArena scratch = scratch_begin(&arena, 1);
    sqlite3_stmt *stmt = db_prepare(db->conn, scratch.arena, DB_SQL_NOTA_ARQUIVOS, context, error);
    if (stmt == nullptr) {
        *error = str8_copy(arena, *error);
        scratch_end(scratch);
        return false;
    }
    db_bind_text(stmt, 1, json);
    // No máximo 100 notas × (1 + 20 imagens): a lista cabe numa alocação só.
    u32 capacity = 100u * 21u;
    Db_NoteFile *list = PUSH_ARRAY(scratch.arena, Db_NoteFile, capacity);
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW && *count < capacity) {
        Str8 path = db_column_view(stmt, 0);
        bool image = sqlite3_column_int(stmt, 1) != 0;
        bool seen = path.len > DB_NOTE_PATH_MAX || db_note_path_problem(path, image).len > 0;
        for (u32 i = 0; i < *count && !seen; i++) {
            seen = list[i].image == image && str8_equal(list[i].path, path);
        }
        if (!seen) {
            list[(*count)++] = (Db_NoteFile) {.path = str8_copy(arena, path), .image = image};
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

// ---- Importação --------------------------------------------------------------------------------

// Por que um arquivo citado não serve, do que só o banco confere: o tamanho, o texto (sem marca de
// ordem de bytes, sem byte nulo, UTF-8) e, numa imagem, se quem importa a conferiu e a assinatura
// bate com o tipo. `text` recebe o markdown sem a marca de ordem de bytes. Vazio = serve.
static Str8 db_note_file_problem(Arena *arena, const Db_NoteFile *file, Str8 *text)
{
    if (file->problem.len > 0) {
        return file->problem;
    }
    if (file->bytes.len > DB_NOTE_FILE_MAX) {
        return str8_fmt(arena, "o arquivo passa de %llu MiB",
                        (unsigned long long) (DB_NOTE_FILE_MAX >> 20u));
    }
    if (!file->image) {
        *text = file->bytes;
        if (str8_starts_with(*text, S8("\xEF\xBB\xBF"))) {
            *text = str8_skip(*text, 3);
        }
        const u8 *nul = text->len > 0 ? memchr(text->data, 0, text->len) : nullptr;
        if (nul != nullptr) {
            return str8_fmt(arena, "o arquivo tem um byte nulo na linha %u",
                            db_line_of(*text, (u64) (nul - text->data)));
        }
        u64 bad = db_utf8_error_at(*text);
        if (bad < text->len) {
            return str8_fmt(arena, "o arquivo não está em UTF-8 (linha %u)",
                            db_line_of(*text, bad));
        }
        return (Str8) {};
    }
    bool png = str8_equal(file->type, S8("png"));
    bool jpeg = str8_equal(file->type, S8("jpeg"));
    if ((!png && !jpeg) || file->width <= 0 || file->height <= 0) {
        return S8("a imagem não foi conferida (quem importa decodifica cada imagem)");
    }
    bool signature = png ? str8_starts_with(file->bytes, S8("\x89PNG\r\n\x1A\n"))
                         : str8_starts_with(file->bytes, S8("\xFF\xD8\xFF"));
    return signature ? (Str8) {} : S8("o arquivo não é a imagem que foi conferida");
}

// Grava os arquivos citados em temp.importacao_arquivo (o script a lê e a apaga no fim), dentro da
// transação da importação.
static bool db_note_store_files(sqlite3 *conn, Arena *arena, const Db_NoteFile *files, u32 count,
                                const char *context, Str8 *error)
{
    if (!db_exec(conn, arena,
                 "CREATE TEMP TABLE importacao_arquivo (caminho TEXT NOT NULL, "
                 "imagem INTEGER NOT NULL, texto TEXT, bytes BLOB, problema TEXT, tipo TEXT, "
                 "largura INTEGER, altura INTEGER, PRIMARY KEY (caminho, imagem))",
                 context, error)) {
        return false;
    }
    sqlite3_stmt *stmt =
        db_prepare(conn, arena,
                   "INSERT OR IGNORE INTO importacao_arquivo (caminho, imagem, texto, bytes, "
                   "problema, tipo, largura, altura) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    bool ok = true;
    for (u32 i = 0; ok && i < count; i++) {
        const Db_NoteFile *file = &files[i];
        if (file->path.len > DB_MAX_KEY_BYTES || !utf8_is_valid(file->path)) {
            continue; // não é caminho que o JSON cita: o script acusa o citado como não lido
        }
        Str8 text = {};
        Str8 problem = db_note_file_problem(arena, file, &text);
        if (!utf8_is_valid(problem)) {
            problem = S8("o arquivo não serve (o motivo não é texto UTF-8)");
        }
        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);
        db_bind_text(stmt, 1, file->path);
        db_bind_i64(stmt, 2, file->image ? 1 : 0);
        if (problem.len > 0) {
            db_bind_text(stmt, 5, str8_clip(problem, 1000));
        } else if (!file->image) {
            db_bind_text(stmt, 3, text);
        } else {
            int rc = sqlite3_bind_blob64(stmt, 4, file->bytes.data, file->bytes.len, SQLITE_STATIC);
            ASSERT(rc == SQLITE_OK);
            db_bind_text(stmt, 6, file->type);
            db_bind_i64(stmt, 7, file->width);
            db_bind_i64(stmt, 8, file->height);
        }
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// O resumo que o script deixa em temp.importacao_resumo (estado, n) e o lote do arquivo; a tabela é
// apagada aqui, antes do COMMIT.
static bool db_note_import_summary(sqlite3 *conn, Arena *arena, Str8 json,
                                   Db_NoteImportStats *stats, const char *context, Str8 *error)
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
        // Os textos já passaram pela validação; contagens de no máximo 200 notas.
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

bool db_import_notas(Db *db, Arena *arena, Str8 json, const Db_NoteFile *files, u32 file_count,
                     Str8 now, Db_NoteImportStats *stats, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    ASSERT(files != nullptr || file_count == 0);
    db_call_begin(db, error);
    if (stats != nullptr) {
        *stats = (Db_NoteImportStats) {};
    }
    const char *context = "erro ao importar as notas";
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
    Str8 script = str8(DB_SQL_IMPORTAR_NOTAS, sizeof(DB_SQL_IMPORTAR_NOTAS));
    bool switched = false;
    bool ok =
        db_import_scope_begin(db, arena, DB_SQL_CARGO_NOTAS, json, context, &switched, error) &&
        db_note_store_files(db->conn, arena, files, file_count, context, error) &&
        db_run_script(db->conn, arena, script, json, now, context, db, error) &&
        db_note_import_summary(db->conn, arena, json, stats, context, error) &&
        db_import_objects(db, arena, context, error) &&
        db_import_scope_end(db, arena, switched, context, error);
    if (!ok) {
        db_rollback(db->conn); // desfaz também as tabelas temporárias
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

// ---- Leitura para a tela -----------------------------------------------------------------------

// Teto de linhas aceito numa leitura; nada legítimo chega perto (um banco adulterado não pede
// memória sem fim).
#define DB_NOTE_MAX_ROWS 1000000

static bool db_note_inconsistent(sqlite3 *conn, Arena *arena, const char *context, Str8 key,
                                 Str8 *error)
{
    db_set_failure(conn, DB_FAILURE_DATABASE);
    Str8 shown = db_excerpt(key);
    return db_fail(arena, error, "%s: as notas estão inconsistentes no banco (\"%.*s\")", context,
                   (int) shown.len, (const char *) shown.data);
}

// Inteiro da coluna em [min, max] (NULL vale 0, se 0 está na faixa).
static bool db_note_column_int(sqlite3_stmt *stmt, int column, i64 min, i64 max, i64 *out)
{
    *out = sqlite3_column_int64(stmt, column);
    return *out >= min && *out <= max;
}

static const char DB_SQL_NOTA_TIPOS[] =
    "SELECT chave, nome, icone, count(*) OVER () FROM nota_tipo ORDER BY ordem";

// As colunas de Db_NoteSummary, de v_nota. Só as notas com matéria (a do item principal, ou de um
// item acima dele que existe). Sem count(*) OVER (): a janela obriga o SQLite a montar a visão
// inteira, com todas as colunas (o json com o markdown de cada nota), antes da primeira linha. Nada
// que leia o markdown (caracteres, json): ele é a última coluna da nota e ocupa páginas de
// transbordo, e a lista das 10 mil notas do volume fogo lia 66 MB para contá-lo.
#define DB_SQL_NOTA_RESUMO                                                                  \
    "SELECT chave, tipo, titulo, materia, grupo, grupo_nome, grupo_rotulo, itens, versao, " \
    "imagens, autor, criado_em, alterado_em, revisoes, ultima_revisao, "                    \
    "coalesce(versao_revisada, 0), favoritada_em, palavras "                                \
    "FROM v_nota WHERE materia IS NOT NULL "
#define DB_NOTE_SUMMARY_COLUMNS 18 // as colunas de DB_SQL_NOTA_RESUMO

// O caminho de cada item principal é compartilhado pelas notas dele, sem refazer v_item por nota.
static const char DB_SQL_NOTAS_GRUPOS[] =
    "WITH g AS MATERIALIZED (SELECT p.item, vi.chave, vi.nome, vi.rotulo, vi.pos, "
    "vi.materia, vi.materia_ordem FROM (SELECT DISTINCT p.item FROM nota_item AS p "
    "WHERE p.principal AND p.item > (SELECT cargo FROM v_escopo) || '/' "
    "AND p.item < (SELECT cargo FROM v_escopo) || '0') AS p "
    "JOIN v_item AS vi ON vi.chave = coalesce("
    "(SELECT i.chave FROM item AS i WHERE i.chave = p.item), "
    "(SELECT i.chave FROM item AS i WHERE i.cargo = (SELECT cargo FROM v_escopo) "
    "AND p.item > i.chave || '/' AND p.item < i.chave || '0' "
    "ORDER BY length(i.chave) DESC LIMIT 1))) "
    "SELECT item, materia, chave, nome, rotulo FROM g ORDER BY materia_ordem, pos";
static const char DB_SQL_NOTAS[] =
    "SELECT n.chave, n.tipo, n.titulo, NULL, NULL, NULL, NULL, "
    "p.itens, n.versao, p.imagens, "
    "n.autor, n.criado_em, n.alterado_em, coalesce(r.revisoes, 0), r.ultima_em, "
    "coalesce(r.versao, 0), f.favoritada_em, n.palavras, p.principal "
    "FROM nota AS n INDEXED BY nota_lista CROSS JOIN resumo_nota_lista AS p ON p.nota = n.chave "
    "LEFT JOIN resumo_nota AS r ON r.nota = n.chave "
    "LEFT JOIN nota_favorita AS f ON f.nota = n.chave "
    "WHERE n.excluido_em IS NULL AND p.principal > (SELECT cargo FROM v_escopo) || '/' "
    "AND p.principal < (SELECT cargo FROM v_escopo) || '0'";
static const char DB_SQL_NOTA[] = DB_SQL_NOTA_RESUMO "AND chave = ?1";

// Preenche `note` com a linha atual de DB_SQL_NOTA_RESUMO.
static bool db_note_read_summary(sqlite3_stmt *stmt, Arena *arena, Db_NoteSummary *note,
                                 const Db_NoteSummary *group)
{
    i64 items = 0;
    i64 version = 0;
    i64 images = 0;
    i64 reviews = 0;
    i64 reviewed = 0;
    i64 words = 0;
    if (group != nullptr) {
        note->materia = group->materia;
        note->topic = group->topic;
        note->topic_name = group->topic_name;
        note->topic_label = group->topic_label;
    }
    bool ok = db_column_utf8(stmt, 0, arena, &note->key) &&
              db_column_utf8(stmt, 1, arena, &note->type) &&
              db_column_utf8(stmt, 2, arena, &note->title) &&
              (group != nullptr || (db_column_utf8(stmt, 3, arena, &note->materia) &&
                                    db_column_utf8(stmt, 4, arena, &note->topic) &&
                                    db_column_utf8(stmt, 5, arena, &note->topic_name) &&
                                    db_column_utf8(stmt, 6, arena, &note->topic_label))) &&
              db_note_column_int(stmt, 7, 1, 30, &items) &&
              db_note_column_int(stmt, 8, 1, 1000000, &version) &&
              db_note_column_int(stmt, 9, 0, DB_NOTE_MAX_ROWS, &images) &&
              db_column_utf8(stmt, 10, arena, &note->author) &&
              db_column_utf8(stmt, 11, arena, &note->created_at) &&
              db_column_utf8(stmt, 12, arena, &note->changed_at) &&
              db_note_column_int(stmt, 13, 0, DB_NOTE_MAX_ROWS, &reviews) &&
              db_column_utf8(stmt, 14, arena, &note->last_review_at) &&
              db_note_column_int(stmt, 15, 0, version, &reviewed) &&
              db_column_utf8(stmt, 16, arena, &note->favorite_at) &&
              db_note_column_int(stmt, 17, 0, DB_NOTE_MARKDOWN_MAX, &words) && note->key.len > 0 &&
              note->title.len > 0 && note->materia.len > 0 && note->topic.len > 0 &&
              !db_text_has_control(note->title) &&
              (group != nullptr || !db_text_has_control(note->topic_label));
    note->item_count = (u32) items;
    note->version = (i32) version;
    note->image_count = (u32) images;
    note->review_count = (u32) reviews;
    note->reviewed_version = (i32) reviewed;
    note->words = (u32) words;
    return ok;
}

static bool db_note_load_types(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                               Db_NoteList *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_NOTA_TIPOS, context, error);
    if (stmt == nullptr) {
        return false;
    }
    i64 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->type_count == 0) {
            ok = db_note_column_int(stmt, 3, 1, 1000, &total);
            out->types = ok ? PUSH_ARRAY(arena, Db_NoteType, (u64) total) : nullptr;
        }
        Db_NoteType *type =
            ok && out->type_count < total ? &out->types[out->type_count++] : nullptr;
        ok = type != nullptr && db_column_utf8(stmt, 0, arena, &type->key) &&
             db_column_utf8(stmt, 1, arena, &type->name) &&
             db_column_utf8(stmt, 2, arena, &type->icon) && type->key.len > 0;
        if (!ok) {
            db_note_inconsistent(conn, temp, context, db_column_view(stmt, 0), error);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (ok && out->type_count != total) {
        ok = db_note_inconsistent(conn, temp, context, S8("nota_tipo"), error);
    }
    return ok;
}

typedef struct Db_NoteListRow {
    Db_NoteSummary note;
    u32 group;
} Db_NoteListRow;

static int db_note_list_compare(const void *left, const void *right)
{
    const Db_NoteListRow *a = left;
    const Db_NoteListRow *b = right;
    if (a->group != b->group) {
        return a->group < b->group ? -1 : 1;
    }
    int cmp = db_compare_text(a->note.title, b->note.title);
    return cmp != 0 ? cmp : db_compare_text(a->note.key, b->note.key);
}

typedef struct Db_NoteListGroup {
    Str8 item;
    Db_NoteSummary note;
    u32 order;
} Db_NoteListGroup;

static bool db_note_load_list(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                              Db_NoteList *out, Str8 *error)
{
    sqlite3_stmt *groups = db_prepare(conn, temp, DB_SQL_NOTAS_GRUPOS, context, error);
    sqlite3_stmt *stmt =
        groups != nullptr ? db_prepare(conn, temp, DB_SQL_NOTAS, context, error) : nullptr;
    bool ok = groups != nullptr && stmt != nullptr;
    Db_Grow group_rows = {};
    Db_Grow rows = {};
    Str8 last = {};
    u32 order = 0;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(groups)) == SQLITE_ROW) {
        Db_NoteListGroup *g = db_grow_push(temp, &group_rows, sizeof(*g));
        Db_NoteSummary *group = g != nullptr ? &g->note : nullptr;
        ok = g != nullptr && db_column_utf8(groups, 0, temp, &g->item) && g->item.len > 0 &&
             db_column_utf8(groups, 1, arena, &group->materia) && group->materia.len > 0 &&
             db_column_utf8(groups, 2, arena, &group->topic) && group->topic.len > 0 &&
             db_column_utf8(groups, 3, arena, &group->topic_name) &&
             db_column_utf8(groups, 4, arena, &group->topic_label) &&
             !db_text_has_control(group->topic_label);
        if (!ok) {
            db_note_inconsistent(conn, temp, context, db_column_view(groups, 0), error);
            break;
        }
        order += str8_equal(last, group->topic) ? 0u : 1u;
        last = group->topic;
        g->order = order;
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(groups);
    if (!ok) {
        sqlite3_finalize(stmt);
        return false;
    }
    u32 capacity = 1;
    while (capacity < group_rows.count * 2u) {
        capacity *= 2u;
    }
    Db_NoteListGroup **map = PUSH_ARRAY(temp, Db_NoteListGroup *, capacity);
    for (u32 i = 0; i < group_rows.count; i++) {
        Db_NoteListGroup *g = &((Db_NoteListGroup *) group_rows.items)[i];
        u32 at = (u32) hash_str8(g->item, 0) & (capacity - 1u);
        while (map[at] != nullptr) {
            at = (at + 1u) & (capacity - 1u);
        }
        map[at] = g;
    }
    // A varredura pelo índice mantém próximas as páginas de cada nota e de seus itens.
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8 item = db_column_view(stmt, DB_NOTE_SUMMARY_COLUMNS);
        u32 at = (u32) hash_str8(item, 0) & (capacity - 1u);
        while (map[at] != nullptr && !str8_equal(map[at]->item, item)) {
            at = (at + 1u) & (capacity - 1u);
        }
        if (map[at] == nullptr) {
            continue; // o item e todos os ancestrais saíram do edital
        }
        Db_NoteListRow *row = db_grow_push(temp, &rows, sizeof(*row));
        ok = row != nullptr && db_note_read_summary(stmt, arena, &row->note, &map[at]->note);
        if (ok) {
            row->group = map[at]->order;
        } else {
            db_note_inconsistent(conn, temp, context, db_column_view(stmt, 0), error);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (ok && rows.count > 0) {
        // Itens removidos podem cair no mesmo ancestral: os títulos deles devem se intercalar.
        const void **sorted =
            db_sort_rows(temp, &rows, sizeof(Db_NoteListRow), db_note_list_compare);
        out->note_count = rows.count;
        out->notes = PUSH_ARRAY_NO_ZERO(arena, Db_NoteSummary, rows.count);
        for (u32 i = 0; i < rows.count; i++) {
            out->notes[i] = ((const Db_NoteListRow *) sorted[i])->note;
        }
    }
    return ok;
}

bool db_load_notes(Db *db, Arena *arena, Db_NoteList *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_NoteList) {};
    const char *context = "erro ao ler as notas do banco";
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    i64 active = 0;
    // Uma transação de leitura: as consultas veem o mesmo retrato do banco.
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message) &&
              db_query_i64(db->conn, scratch.arena, "SELECT count(*) FROM v_escopo", context,
                           &active, &message);
    bool found = ok && active > 0;
    ok = ok &&
         (!found || (db_note_load_types(db->conn, arena, scratch.arena, context, out, &message) &&
                     db_note_load_list(db->conn, arena, scratch.arena, context, out, &message)));
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok || !found) {
        arena_pop_to(arena, start);
        *out = (Db_NoteList) {};
        *error = ok ? (Str8) {} : str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok && found;
}

static const char DB_SQL_NOTA_TEXTO[] = "SELECT markdown FROM nota WHERE chave = ?1";
static const char DB_SQL_NOTA_ITENS[] =
    "SELECT item, item_nome, item_rotulo, principal, count(*) OVER () FROM v_nota_item "
    "WHERE nota = ?1 ORDER BY ordem";
static const char DB_SQL_NOTA_IMAGENS[] =
    "SELECT nome, tipo, largura, altura, bytes, count(*) OVER () FROM nota_imagem "
    "WHERE nota = ?1 AND ate IS NULL ORDER BY nome";

// O resumo e o markdown da nota `key` (sem linha: `found` false).
static bool db_note_load_head(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                              Str8 key, Db_Note *out, bool *found, Str8 *error)
{
    *found = false;
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_NOTA, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    int rc = sqlite3_step(stmt);
    bool ok =
        rc == SQLITE_ROW || rc == SQLITE_DONE || db_fail_sqlite(conn, temp, rc, context, error);
    if (rc == SQLITE_ROW) {
        *found = true;
        ok = db_note_read_summary(stmt, arena, &out->summary, nullptr) ||
             db_note_inconsistent(conn, temp, context, key, error);
    }
    sqlite3_finalize(stmt);
    if (!ok || !*found) {
        return ok;
    }
    stmt = db_prepare(conn, temp, DB_SQL_NOTA_TEXTO, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    rc = sqlite3_step(stmt);
    ok =
        rc == SQLITE_ROW && db_column_utf8(stmt, 0, arena, &out->markdown) && out->markdown.len > 0;
    if (!ok) {
        db_note_inconsistent(conn, temp, context, key, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_note_load_items(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                               Str8 key, Db_Note *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_NOTA_ITENS, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    i64 total = 0;
    u32 mains = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->item_count == 0) {
            ok = db_note_column_int(stmt, 4, 1, 30, &total);
            out->items = ok ? PUSH_ARRAY(arena, Db_NoteItem, (u64) total) : nullptr;
        }
        Db_NoteItem *item =
            ok && out->item_count < total ? &out->items[out->item_count++] : nullptr;
        ok = item != nullptr && db_column_utf8(stmt, 0, arena, &item->key) &&
             db_column_utf8(stmt, 1, arena, &item->name) &&
             db_column_utf8(stmt, 2, arena, &item->label) && item->key.len > 0 &&
             !db_text_has_control(item->label);
        if (ok) {
            item->main = sqlite3_column_int(stmt, 3) != 0;
            mains += item->main ? 1u : 0u;
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    } else if (!ok || out->item_count != total || mains != 1) {
        ok = db_note_inconsistent(conn, temp, context, key, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_note_load_images(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                                Str8 key, Db_Note *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_NOTA_IMAGENS, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    i64 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->image_count == 0) {
            ok = db_note_column_int(stmt, 5, 1, DB_NOTE_MAX_ROWS, &total);
            out->images = ok ? PUSH_ARRAY(arena, Db_NoteImage, (u64) total) : nullptr;
        }
        Db_NoteImage *image =
            ok && out->image_count < total ? &out->images[out->image_count++] : nullptr;
        i64 width = 0;
        i64 height = 0;
        const void *bytes = sqlite3_column_blob(stmt, 4);
        int size = sqlite3_column_bytes(stmt, 4);
        ok = image != nullptr && db_column_utf8(stmt, 0, arena, &image->name) &&
             db_column_utf8(stmt, 1, arena, &image->type) &&
             db_note_column_int(stmt, 2, 1, DB_NOTE_IMAGE_SIDE_MAX, &width) &&
             db_note_column_int(stmt, 3, 1, DB_NOTE_IMAGE_SIDE_MAX, &height) && bytes != nullptr &&
             size > 0 && (u64) size <= DB_NOTE_FILE_MAX && image->name.len > 0;
        if (ok) {
            image->width = (i32) width;
            image->height = (i32) height;
            u8 *copy = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) size);
            memcpy(copy, bytes, (size_t) size);
            image->bytes = str8(copy, (u64) size);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    } else if (!ok || out->image_count != total) {
        ok = db_note_inconsistent(conn, temp, context, key, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// As versões da nota ?1, da mais nova (a atual) para a mais antiga: quem escreveu cada uma, quando
// e em que lote (com a nota dele).
static const char DB_SQL_NOTA_VERSOES[] =
    "SELECT versao, alterado_em, autor, coalesce(lote_chave, ''), coalesce(lote_nota, ''), "
    "count(*) OVER () FROM ("
    "SELECT n.versao, n.alterado_em, n.autor, l.chave AS lote_chave, l.nota AS lote_nota "
    "FROM nota AS n LEFT JOIN nota_lote AS l ON l.id = n.lote WHERE n.chave = ?1 "
    "UNION ALL SELECT v.versao, v.alterado_em, v.autor, l.chave, l.nota FROM nota_versao AS v "
    "LEFT JOIN nota_lote AS l ON l.id = v.lote WHERE v.nota = ?1) ORDER BY versao DESC";

static bool db_note_load_versions(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                                  Str8 key, Db_Note *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_NOTA_VERSOES, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    i64 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->version_count == 0) {
            ok = db_note_column_int(stmt, 5, 1, 1000001, &total);
            out->versions = ok ? PUSH_ARRAY(arena, Db_NoteVersion, (u64) total) : nullptr;
        }
        i64 version = 0;
        Db_NoteVersion *v =
            ok && out->version_count < total ? &out->versions[out->version_count++] : nullptr;
        ok = v != nullptr && db_note_column_int(stmt, 0, 1, 1000000, &version) &&
             db_column_utf8(stmt, 1, arena, &v->changed_at) &&
             db_column_utf8(stmt, 2, arena, &v->author) &&
             db_column_utf8(stmt, 3, arena, &v->batch) &&
             db_column_utf8(stmt, 4, arena, &v->batch_note) && v->changed_at.len > 0;
        if (ok) {
            v->version = (i32) version;
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    } else if (!ok || out->version_count == 0 || out->version_count != total ||
               out->versions[0].version != out->summary.version) {
        ok = db_note_inconsistent(conn, temp, context, key, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// As revisões do dono da nota ?1 (nota_revisao), da mais nova para a mais antiga.
static const char DB_SQL_NOTA_REVISOES[] =
    "SELECT versao, revisada_em, count(*) OVER () FROM nota_revisao WHERE nota = ?1 "
    "ORDER BY revisada_em DESC, id DESC";

static bool db_note_load_reviews(sqlite3 *conn, Arena *arena, Arena *temp, const char *context,
                                 Str8 key, Db_Note *out, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_NOTA_REVISOES, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    i64 total = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if (out->review_count == 0) {
            ok = db_note_column_int(stmt, 2, 1, 1000001, &total);
            out->reviews = ok ? PUSH_ARRAY(arena, Db_NoteReview, (u64) total) : nullptr;
        }
        i64 version = 0;
        Db_NoteReview *r =
            ok && out->review_count < total ? &out->reviews[out->review_count++] : nullptr;
        ok = r != nullptr && db_note_column_int(stmt, 0, 1, 1000000, &version) &&
             db_column_utf8(stmt, 1, arena, &r->at) && r->at.len > 0;
        if (ok) {
            r->version = (i32) version;
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    } else if (!ok || out->review_count != out->summary.review_count) {
        ok = db_note_inconsistent(conn, temp, context, key, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

bool db_load_note(Db *db, Arena *arena, Str8 key, Db_Note *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_Note) {};
    const char *context = "erro ao ler a nota";
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    bool found = false;
    bool ok =
        key.len <= DB_MAX_KEY_BYTES &&
        db_exec(db->conn, scratch.arena, "BEGIN", context, &message) &&
        db_note_load_head(db->conn, arena, scratch.arena, context, key, out, &found, &message);
    if (ok && !found) {
        Str8 shown = db_excerpt(key);
        ok = db_fail(scratch.arena, &message, "%s: a nota \"%.*s\" não existe ou foi excluída",
                     context, (int) shown.len, (const char *) shown.data);
    }
    ok = ok && db_note_load_items(db->conn, arena, scratch.arena, context, key, out, &message) &&
         db_note_load_images(db->conn, arena, scratch.arena, context, key, out, &message) &&
         db_note_load_versions(db->conn, arena, scratch.arena, context, key, out, &message) &&
         db_note_load_reviews(db->conn, arena, scratch.arena, context, key, out, &message);
    if (ok && (out->item_count != out->summary.item_count ||
               out->image_count != out->summary.image_count)) {
        ok = db_note_inconsistent(db->conn, scratch.arena, context, key, &message);
    }
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok) {
        arena_pop_to(arena, start);
        *out = (Db_Note) {};
        *error = message.len > 0 ? str8_copy(arena, message)
                                 : str8_fmt(arena, "%s: chave grande demais", context);
    }
    scratch_end(scratch);
    return ok;
}

// A nota de simulado de db_find_simulado_note: a primeira na ordem da lista das notas.
static const char DB_SQL_NOTA_DO_SIMULADO[] =
    "SELECT chave FROM v_nota WHERE materia IS NOT NULL AND tipo = 'simulado' "
    "AND (instr(chave, ?1) > 0 OR (length(?2) > 0 AND instr(titulo, ?2) > 0)) "
    "ORDER BY materia_ordem, grupo_pos, titulo, chave LIMIT 1";

bool db_find_simulado_note(Db *db, Arena *arena, Str8 simulado, Str8 title, Str8 *key, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && key != nullptr && error != nullptr);
    db_call_begin(db, error);
    *key = (Str8) {};
    const char *context = "erro ao procurar a nota do simulado";
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    sqlite3_stmt *stmt =
        db_prepare(db->conn, scratch.arena, DB_SQL_NOTA_DO_SIMULADO, context, &message);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, simulado);
        db_bind_text(stmt, 2, title);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) {
            ok = db_column_utf8(stmt, 0, arena, key) && key->len > 0;
            if (!ok) {
                *key = (Str8) {};
                db_note_inconsistent(db->conn, scratch.arena, context, simulado, &message);
            }
        } else if (rc != SQLITE_DONE) {
            ok = db_fail_sqlite(db->conn, scratch.arena, rc, context, &message);
        }
        sqlite3_finalize(stmt);
    }
    if (!ok) {
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

// ---- Progresso do dono ------------------------------------------------------------------------

// A nota `key` está viva? E a versão atual dela (dentro da transação de quem grava).
static bool db_note_find(sqlite3 *conn, Arena *arena, Str8 key, const char *context, bool *alive,
                         i32 *version, Str8 *error)
{
    *alive = false;
    *version = 0;
    if (key.len == 0 || key.len > DB_MAX_KEY_BYTES) {
        return true;
    }
    sqlite3_stmt *stmt =
        db_prepare(conn, arena, "SELECT versao FROM nota WHERE chave = ?1 AND excluido_em IS NULL",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    int rc = sqlite3_step(stmt);
    bool ok =
        rc == SQLITE_ROW || rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    if (rc == SQLITE_ROW) {
        *alive = true;
        *version = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_fail_note(Arena *arena, const char *context, Str8 key, const char *reason,
                         Str8 *error)
{
    Str8 shown = db_excerpt(key);
    return db_fail(arena, error, "%s: a nota \"%.*s\" %s", context, (int) shown.len,
                   (const char *) shown.data, reason);
}

// db_mark_note_reviewed e db_replace_note_review: `since` vazio = só acrescenta.
static bool db_note_review_write(Db *db, Arena *arena, Str8 key, i32 version, Str8 at, Str8 since,
                                 i64 *id, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (id != nullptr) {
        *id = 0;
    }
    const char *context = "erro ao marcar a nota como revisada";
    if (!db_crono_check_at(db->conn, arena, at, context, error) ||
        (since.len > 0 && !db_crono_check_at(db->conn, arena, since, context, error)) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool alive = false;
    i32 current = 0;
    bool ok = db_note_find(db->conn, arena, key, context, &alive, &current, error);
    if (ok && !alive) {
        ok = db_fail_note(arena, context, key, "não existe ou foi excluída", error);
    } else if (ok && (version < 1 || version > current)) {
        ok = db_fail_note(arena, context, key,
                          str8_to_cstr(arena, str8_fmt(arena, "não tem a versão %d (a atual é %d)",
                                                       (int) version, (int) current)),
                          error);
    }
    if (ok && since.len > 0) {
        sqlite3_stmt *drop = db_prepare(
            db->conn, arena, "DELETE FROM nota_revisao WHERE nota = ?1 AND revisada_em >= ?2",
            context, error);
        ok = drop != nullptr;
        if (ok) {
            db_bind_text(drop, 1, key);
            db_bind_text(drop, 2, since);
            int rc = sqlite3_step(drop);
            ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
            sqlite3_finalize(drop);
        }
    }
    sqlite3_stmt *stmt =
        ok ? db_prepare(db->conn, arena,
                        "INSERT INTO nota_revisao (nota, versao, revisada_em) VALUES (?1, ?2, ?3)",
                        context, error)
           : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, key);
        db_bind_i64(stmt, 2, version);
        db_bind_text(stmt, 3, at);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    i64 inserted = sqlite3_last_insert_rowid(db->conn);
    if (!db_crono_end_write(db->conn, arena, ok, context, error)) {
        return false;
    }
    if (id != nullptr) {
        *id = inserted;
    }
    return true;
}

bool db_mark_note_reviewed(Db *db, Arena *arena, Str8 key, i32 version, Str8 at, i64 *id,
                           Str8 *error)
{
    return db_note_review_write(db, arena, key, version, at, (Str8) {0}, id, error);
}

bool db_replace_note_review(Db *db, Arena *arena, Str8 key, i32 version, Str8 at, Str8 since,
                            i64 *id, Str8 *error)
{
    return db_note_review_write(db, arena, key, version, at, since, id, error);
}

bool db_unmark_note_reviewed(Db *db, Arena *arena, i64 id, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao desfazer a revisão da nota";
    sqlite3_stmt *stmt =
        db_prepare(db->conn, arena, "DELETE FROM nota_revisao WHERE id = ?1", context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_i64(stmt, 1, id);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && sqlite3_changes(db->conn) == 0) {
        ok = db_fail(arena, error, "%s: a revisão %lld não existe", context, (long long) id);
    }
    return ok;
}

bool db_unmark_note_reviewed_since(Db *db, Arena *arena, Str8 key, Str8 since, u32 *removed,
                                   Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (removed != nullptr) {
        *removed = 0;
    }
    const char *context = "erro ao desmarcar a revisão da nota";
    if (!db_crono_check_at(db->conn, arena, since, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "DELETE FROM nota_revisao WHERE nota = ?1 AND revisada_em >= ?2", context,
        error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    db_bind_text(stmt, 2, since);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    if (ok && removed != nullptr) {
        *removed = (u32) sqlite3_changes(db->conn);
    }
    return ok;
}

bool db_set_note_favorite(Db *db, Arena *arena, Str8 key, bool favorite, Str8 at, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = favorite ? "erro ao favoritar a nota" : "erro ao desfavoritar a nota";
    if ((favorite && !db_crono_check_at(db->conn, arena, at, context, error)) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool alive = false;
    i32 version = 0;
    bool ok = db_note_find(db->conn, arena, key, context, &alive, &version, error);
    if (ok && !alive) {
        ok = db_fail_note(arena, context, key, "não existe ou foi excluída", error);
    }
    if (ok) {
        Str8 texts[] = {key, at};
        ok = favorite
                 ? db_material_write(db->conn, arena,
                                     "INSERT INTO nota_favorita (nota, favoritada_em) "
                                     "VALUES (?1, ?2) ON CONFLICT (nota) "
                                     "DO UPDATE SET favoritada_em = excluded.favoritada_em",
                                     texts, 2, context, nullptr, error)
                 : db_material_write(db->conn, arena, "DELETE FROM nota_favorita WHERE nota = ?1",
                                     texts, 1, context, nullptr, error);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_mark_note_opened(Db *db, Arena *arena, Str8 key, Str8 at, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao registrar a leitura da nota";
    if (!db_crono_check_at(db->conn, arena, at, context, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool alive = false;
    i32 version = 0;
    bool ok = db_note_find(db->conn, arena, key, context, &alive, &version, error);
    if (ok && !alive) {
        ok = db_fail_note(arena, context, key, "não existe ou foi excluída", error);
    }
    if (ok) {
        // A primeira fica; a última só anda para a frente (um relógio que voltou não a apaga).
        Str8 texts[] = {key, at};
        ok = db_material_write(db->conn, arena,
                               "INSERT INTO nota_leitura (nota, primeira, ultima) "
                               "VALUES (?1, ?2, ?2) ON CONFLICT (nota) DO UPDATE SET "
                               "primeira = min(primeira, excluded.primeira), "
                               "ultima = max(ultima, excluded.ultima)",
                               texts, 2, context, nullptr, error);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}
