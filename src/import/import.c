// import.c — a importação dos arquivos dos agentes (ver import.h).

#include "import/import.h"

#include "jpeg/jpeg.h"
#include "png/png.h"

// ---- O disco -----------------------------------------------------------------------------------

// Import_FileSize sobre o disco: só arquivo comum (o tipo segue os links simbólicos).
static bool import_disk_size(Arena *arena, const char *path, u64 *size, Str8 *error)
{
    FileInfo info = {};
    if (!file_info(arena, str8_cstr(path), &info, error)) {
        return false;
    }
    switch (info.kind) {
    case FILE_KIND_MISSING:
        *error = S8(FILE_ERROR_NOT_FOUND);
        return false;
    case FILE_KIND_DIRECTORY:
        *error = S8(FILE_ERROR_DIRECTORY);
        return false;
    case FILE_KIND_OTHER:
        *error = S8(FILE_ERROR_NOT_REGULAR);
        return false;
    case FILE_KIND_REGULAR:
        *size = info.size;
        return true;
    }
    UNREACHABLE();
}

// Import_ReadUpTo sobre o disco.
static bool import_disk_read(Arena *arena, const char *path, u64 max, Str8 *out, Str8 *error)
{
    return file_read_upto(arena, str8_cstr(path), max, out, error);
}

bool import_read(Arena *arena, Str8 path, Str8 *json, Str8 *error)
{
    if (!file_read_upto(arena, path, DB_IMPORT_MAX_BYTES, json, error)) {
        return false;
    }
    if (json->len > DB_IMPORT_MAX_BYTES) {
        *json = (Str8) {};
        *error =
            str8_fmt(arena, "o arquivo passa de %llu MiB, o limite de um arquivo de importação",
                     (unsigned long long) (DB_IMPORT_MAX_BYTES >> 20u));
        return false;
    }
    return true;
}

// ---- Os arquivos citados -----------------------------------------------------------------------

// Por que o arquivo citado `path` (`rel`, relativo à pasta do JSON, `real_dir` resolvida por
// file_real_path) não serve como está no disco; vazio se serve, ou se ele ou a pasta não se
// resolvem (quem consulta o tamanho acusa). Com os links resolvidos, ele fica dentro da pasta (a
// regra dos caminhos, db_note_path_problem, já impede sair dela pelo nome; isto impede sair por um
// link), e o nome é o gravado, letra por letra: o Windows acha "Foto.png" pelo nome "foto.png", o
// Linux não, e a mesma pasta tem de dar o mesmo resultado nos dois sistemas.
static Str8 import_path_problem(Arena *arena, Str8 real_dir, Str8 rel, const char *path)
{
    Str8 ignored = {};
    if (real_dir.len == 0) {
        return (Str8) {};
    }
    // Confere os nomes citados, antes de resolver os links que podem trocar o nome da pasta.
    for (u64 part = 0, i = 0; i <= rel.len; i++) {
        if (i < rel.len && rel.data[i] != '/') {
            continue;
        }
        Str8 entry = {};
        Str8 prefix = str8_prefix(rel, i);
        Str8 cited = str8_fmt(arena, "%.*s/%.*s", (int) real_dir.len, (const char *) real_dir.data,
                              (int) prefix.len, (const char *) prefix.data);
        if (!file_entry_name(arena, cited, &entry, &ignored)) {
            return str8_equal(ignored, S8(FILE_ERROR_NOT_FOUND)) ? (Str8) {} : ignored;
        }
        if (!str8_equal(entry, str8_substr(rel, part, i))) {
            Str8 shown = str8_fmt(arena, "%.*s%.*s%.*s", (int) part, (const char *) rel.data,
                                  (int) entry.len, (const char *) entry.data, (int) (rel.len - i),
                                  (const char *) rel.data + i);
            return str8_fmt(arena,
                            "no disco o nome é \"%.*s\": as maiúsculas e as minúsculas contam "
                            "(o Linux não acha um pelo outro); escreva o nome como está gravado",
                            (int) shown.len, (const char *) shown.data);
        }
        part = i + 1;
    }
    Str8 real_path = {};
    if (!file_real_path(arena, str8_cstr(path), &real_path, &ignored)) {
        return (Str8) {};
    }
    if (!file_path_within(real_path, real_dir)) {
        return S8("o caminho passa por um link simbólico que sai da pasta do arquivo JSON; copie o "
                  "arquivo para dentro dela");
    }
    return (Str8) {};
}

// Confere a imagem: as dimensões do cabeçalho primeiro (acima do limite, ela não é decodificada:
// o banco a recusa pelo tamanho, com a mesma mensagem); depois decodificando-a (os pixels vão para
// um rascunho e são descartados). O tipo e o tamanho em `file`, ou o motivo em `file->problem`.
static void import_check_image(Arena *arena, Db_NoteFile *file)
{
    bool png_file = str8_starts_with(file->bytes, S8("\x89PNG\r\n\x1A\n"));
    bool jpeg_file = !png_file && str8_starts_with(file->bytes, S8("\xFF\xD8\xFF"));
    i32 width = 0;
    i32 height = 0;
    if ((png_file && png_peek_size(file->bytes, &width, &height)) ||
        (jpeg_file && jpeg_peek_size(file->bytes, &width, &height))) {
        if (width > DB_NOTE_IMAGE_SIDE_MAX || height > DB_NOTE_IMAGE_SIDE_MAX) {
            file->type = png_file ? S8("png") : S8("jpeg");
            file->width = width;
            file->height = height;
            return;
        }
    }
    TempArena scratch = scratch_begin(&arena, 1);
    Bitmap bitmap = {};
    Str8 error = {};
    if (png_file) {
        PNG_Decoded png = png_decode(scratch.arena, file->bytes);
        bitmap = png.bitmap;
        error = png.error;
        file->type = S8("png");
    } else if (jpeg_file) {
        JPEG_Decoded jpeg = jpeg_decode(scratch.arena, file->bytes, 0, 0);
        bitmap = jpeg.bitmap;
        error = jpeg.error;
        file->type = S8("jpeg");
    } else {
        error = S8("o arquivo não é uma imagem PNG nem JPEG");
    }
    if (error.len > 0) {
        file->problem = str8_fmt(arena, "a imagem não decodifica: %.*s", (int) error.len,
                                 (const char *) error.data);
        file->type = (Str8) {};
    } else {
        file->width = bitmap.width;
        file->height = bitmap.height;
    }
    scratch_end(scratch);
}

// O texto de um arquivo citado como o banco o guarda: o fim de linha do Windows (CRLF, o que o git
// e os editores de lá gravam) vira LF, e os acentos decompostos, a letra pronta (str8_compose). Um
// CR sozinho fica, e o banco o recusa.
static Str8 import_text(Arena *arena, Str8 text)
{
    if (str8_find(text, S8("\r\n"), 0) < text.len) {
        u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, text.len);
        u64 n = 0;
        for (u64 i = 0; i < text.len; i++) {
            if (text.data[i] != '\r' || i + 1 == text.len || text.data[i + 1] != '\n') {
                out[n++] = text.data[i];
            }
        }
        text = str8(out, n);
    }
    return str8_compose(arena, text);
}

// Lê os arquivos citados (`files`, caminhos relativos à pasta do JSON em `json_path`): o tamanho
// pelo sistema antes de ler, a soma deles, a pasta (um link não sai dela) e, numa imagem, a
// decodificação; num texto, o fim de linha e os acentos (import_text). O problema de cada um vai
// em Db_NoteFile.problem; nada aqui é erro.
static void import_read_cited(Arena *arena, Str8 json_path, Db_NoteFile *files, u32 count,
                              Import_FileSize *size, Import_ReadUpTo *read)
{
    u64 dir = json_path.len;
    while (dir > 0 && json_path.data[dir - 1] != '/' && json_path.data[dir - 1] != '\\') {
        dir--;
    }
    Str8 real_dir = {}; // vazia se a pasta não se resolve (import_path_problem não confere)
    Str8 ignored = {};
    if (!file_real_path(arena, dir > 0 ? str8_prefix(json_path, dir) : S8("."), &real_dir,
                        &ignored)) {
        real_dir = (Str8) {};
    }
    u64 total = 0; // os bytes lidos até agora: nunca passa de DB_NOTE_IMPORT_FILE_MAX
    for (u32 i = 0; i < count; i++) {
        Db_NoteFile *file = &files[i];
        const char *path = str8_to_cstr(
            arena, str8_fmt(arena, "%.*s%.*s", (int) dir, (const char *) json_path.data,
                            (int) file->path.len, (const char *) file->path.data));
        u64 file_size = 0;
        file->problem = import_path_problem(arena, real_dir, file->path, path);
        if (file->problem.len > 0 || !size(arena, path, &file_size, &file->problem)) {
            continue;
        }
        if (file_size > DB_NOTE_FILE_MAX) {
            file->problem =
                str8_fmt(arena, "o arquivo passa de %llu MiB, o limite de um arquivo citado",
                         (unsigned long long) (DB_NOTE_FILE_MAX >> 20u));
            continue;
        }
        if (file_size > DB_NOTE_IMPORT_FILE_MAX - total) {
            file->problem = str8_fmt(
                arena,
                "os arquivos citados passam de %llu MiB; divida a importação em mais arquivos",
                (unsigned long long) (DB_NOTE_IMPORT_FILE_MAX >> 20u));
            continue;
        }
        if (!read(arena, path, file_size, &file->bytes, &file->problem)) {
            continue;
        }
        if (file->bytes.len > file_size) {
            file->bytes = (Str8) {};
            file->problem = S8(FILE_ERROR_CHANGED "; importe de novo");
            continue;
        }
        total += file->bytes.len;
        if (file->image) {
            import_check_image(arena, file);
        } else {
            file->bytes = import_text(arena, file->bytes);
        }
    }
}

bool import_notas(Db *db, Arena *arena, Str8 json, Str8 json_path, Str8 now, Import_FileSize *size,
                  Import_ReadUpTo *read, Db_NoteImportStats *stats, Str8 *error)
{
    Db_NoteFile *files = nullptr;
    u32 count = 0;
    if (!db_note_files(db, arena, json, &files, &count, error)) {
        return false;
    }
    import_read_cited(arena, json_path, files, count, size, read);
    return db_import_notas(db, arena, json, files, count, now, stats, error);
}

// As imagens que os textos-base e as questões citam (migração 17), lidas e conferidas como as das
// notas.
bool import_questoes(Db *db, Arena *arena, Str8 json, Str8 json_path, Str8 now,
                     Import_FileSize *size, Import_ReadUpTo *read, Db_QuestionImportStats *stats,
                     Str8 *error)
{
    Db_NoteFile *files = nullptr;
    u32 count = 0;
    if (!db_question_files(db, arena, json, &files, &count, error)) {
        return false;
    }
    import_read_cited(arena, json_path, files, count, size, read);
    return db_import_questoes_files(db, arena, json, files, count, now, stats, error);
}

// ---- O formato e o resumo ----------------------------------------------------------------------

static const char *import_plural(u32 count, const char *one, const char *many)
{
    return count == 1 ? one : many;
}

// O JSON com os acentos decompostos compostos dentro das strings (a regra de str8_compose): uma
// letra do texto seguida de um acento combinante, cru ou escrito como escape ("a\u0303", o que o
// json.dumps do Python grava por padrão), vira a letra pronta, crua. A letra de um escape ("\n"
// antes do acento) não é do texto, e o acento depois dela fica.
static Str8 import_compose_json(Arena *arena, Str8 json)
{
    bool marks = str8_find(json, S8("\\u03"), 0) < json.len;
    for (u64 i = 0; i < json.len && !marks; i++) {
        marks = json.data[i] == 0xCCu || json.data[i] == 0xCDu; // U+0300–U+036F em UTF-8
    }
    if (!marks) {
        return json;
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, json.len);
    u64 n = 0;
    bool string = false;
    // Onde está em `out` a letra do texto escrita por último, se foi a última coisa escrita.
    u64 letter = UINT64_MAX;
    for (u64 i = 0; i < json.len;) {
        u8 c = json.data[i];
        u64 size = 1;
        u32 mark = 0;
        if (string && c == '\\') {
            size = MIN(json.len - i, 2u);
            if (size == 2 && json.data[i + 1] == 'u' && i + 6 <= json.len) {
                size = 6;
                for (u64 k = i + 2; k < i + 6 && mark != UINT32_MAX; k++) {
                    u8 h = json.data[k];
                    u8 lower = h | 0x20u;
                    u32 digit = h >= '0' && h <= '9'           ? (u32) (h - '0')
                                : lower >= 'a' && lower <= 'f' ? (u32) (lower - 'a') + 10u
                                                               : UINT32_MAX;
                    mark = digit == UINT32_MAX ? UINT32_MAX : mark * 16u + digit;
                }
            }
        } else if (string && c >= 0x80u) {
            UTF8Decode d = utf8_decode(json.data + i, json.len - i);
            size = d.size;
            mark = d.codepoint;
        }
        u32 composed = letter != UINT64_MAX ? utf8_compose(out[letter], mark) : 0;
        if (composed != 0) {
            u8 bytes[4];
            u32 bytes_len = utf8_encode(composed, bytes); // 2 bytes no lugar da letra
            memcpy(out + letter, bytes, bytes_len);
            n = letter + bytes_len;
            letter = UINT64_MAX;
        } else {
            memcpy(out + n, json.data + i, size);
            letter =
                string && size == 1 && ((c | 0x20u) >= 'a' && (c | 0x20u) <= 'z') ? n : UINT64_MAX;
            string = c == '"' ? !string : string;
            n += size;
        }
        i += size;
    }
    return str8(out, n);
}

bool import_json(Db *db, Arena *arena, Str8 json, Str8 path, Str8 now, Str8 *summary, Str8 *error)
{
    json = import_compose_json(arena, json);
    Str8 ignored = {};
    summary = summary != nullptr ? summary : &ignored;
    Str8 format = {};
    if (!db_json_format(db, arena, json, &format, error)) {
        return false;
    }
    if (str8_equal(format, S8("concurseiro-edital"))) {
        Db_ImportStats stats = {};
        if (!db_import_edital(db, arena, json, &stats, error)) {
            return false;
        }
        *summary = str8_fmt(arena, "Importado: %.*s (%.*s) — %u %s, %u %s, %u %s",
                            (int) stats.cargo_name.len, (const char *) stats.cargo_name.data,
                            (int) stats.cargo_key.len, (const char *) stats.cargo_key.data,
                            stats.materias, import_plural(stats.materias, "matéria", "matérias"),
                            stats.itens, import_plural(stats.itens, "item", "itens"), stats.folhas,
                            import_plural(stats.folhas, "marcável", "marcáveis"));
        return true;
    }
    bool cronograma = str8_equal(format, S8("concurseiro-cronograma"));
    bool materiais = str8_equal(format, S8("concurseiro-materiais"));
    bool notas = str8_equal(format, S8("concurseiro-notas"));
    bool questoes = str8_equal(format, S8("concurseiro-questoes"));
    bool observacoes = str8_equal(format, S8("concurseiro-observacoes"));
    bool conclusoes = str8_equal(format, S8("concurseiro-conclusoes"));
    bool ficha = str8_equal(format, S8("concurseiro-ficha"));
    bool discursivas = str8_equal(format, S8("concurseiro-discursivas"));
    bool correcoes = str8_equal(format, S8("concurseiro-correcoes"));
    bool personalizacao = str8_equal(format, S8("concurseiro-personalizacao"));
    if ((cronograma || materiais || notas || questoes || observacoes || conclusoes || ficha ||
         discursivas || correcoes || personalizacao) &&
        now.len == 0) {
        *error = S8("a data e a hora locais não estão disponíveis");
        return false;
    }
    if (materiais) {
        Db_MaterialImportStats stats = {};
        if (!db_import_materiais(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary =
            str8_fmt(arena, "Importado: materiais %.*s de %.*s — %u %s, %u %s, %u %s, %u %s",
                     (int) stats.batch_key.len, (const char *) stats.batch_key.data,
                     (int) stats.author.len, (const char *) stats.author.data, stats.new_count,
                     import_plural(stats.new_count, "novo", "novos"), stats.changed_count,
                     import_plural(stats.changed_count, "alterado", "alterados"), stats.same_count,
                     import_plural(stats.same_count, "igual", "iguais"), stats.deleted_count,
                     import_plural(stats.deleted_count, "apagado", "apagados"));
        return true;
    }
    if (questoes) {
        Db_QuestionImportStats stats = {};
        if (!import_questoes(db, arena, json, path, now, import_disk_size, import_disk_read, &stats,
                             error)) {
            return false;
        }
        *summary = str8_fmt(
            arena,
            "Importado: questões %.*s de %.*s — %u %s, %u %s, %u %s, %u %s (%u %s, %u %s, %u %s)",
            (int) stats.batch_key.len, (const char *) stats.batch_key.data, (int) stats.author.len,
            (const char *) stats.author.data, stats.new_count,
            import_plural(stats.new_count, "nova", "novas"), stats.changed_count,
            import_plural(stats.changed_count, "alterada", "alteradas"), stats.same_count,
            import_plural(stats.same_count, "igual", "iguais"), stats.deleted_count,
            import_plural(stats.deleted_count, "apagado", "apagados"), stats.texts,
            import_plural(stats.texts, "texto-base", "textos-base"), stats.batteries,
            import_plural(stats.batteries, "bateria", "baterias"), stats.simulados,
            import_plural(stats.simulados, "simulado", "simulados"));
        return true;
    }
    if (observacoes) {
        Db_ObservationImportStats stats = {};
        if (!db_import_observacoes(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary = str8_fmt(arena, "Importado: observações %.*s de %.*s — %u %s, %u %s",
                            (int) stats.batch_key.len, (const char *) stats.batch_key.data,
                            (int) stats.author.len, (const char *) stats.author.data,
                            stats.new_count, import_plural(stats.new_count, "nova", "novas"),
                            stats.same_count, import_plural(stats.same_count, "igual", "iguais"));
        return true;
    }
    if (conclusoes) {
        Db_ConclusionImportStats stats = {};
        if (!db_import_conclusoes(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary = str8_fmt(
            arena, "Importado: conclusões de %.*s — %u %s, %u %s, %u %s", (int) stats.author.len,
            (const char *) stats.author.data, stats.done_count,
            import_plural(stats.done_count, "concluída", "concluídas"), stats.reopened_count,
            import_plural(stats.reopened_count, "reaberta", "reabertas"), stats.same_count,
            import_plural(stats.same_count, "igual", "iguais"));
        return true;
    }
    if (discursivas) {
        Db_DiscursiveImportStats stats = {};
        if (!db_import_discursivas(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary =
            str8_fmt(arena, "Importado: discursivas %.*s de %.*s — %u %s, %u %s, %u %s, %u %s",
                     (int) stats.batch_key.len, (const char *) stats.batch_key.data,
                     (int) stats.author.len, (const char *) stats.author.data, stats.new_count,
                     import_plural(stats.new_count, "nova", "novas"), stats.changed_count,
                     import_plural(stats.changed_count, "alterada", "alteradas"), stats.same_count,
                     import_plural(stats.same_count, "igual", "iguais"), stats.deleted_count,
                     import_plural(stats.deleted_count, "apagada", "apagadas"));
        return true;
    }
    if (correcoes) {
        Db_CorrectionImportStats stats = {};
        if (!db_import_correcoes(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary =
            str8_fmt(arena, "Importado: correções de %.*s — %u %s, %u %s", (int) stats.author.len,
                     (const char *) stats.author.data, stats.new_count,
                     import_plural(stats.new_count, "nova", "novas"), stats.changed_count,
                     import_plural(stats.changed_count, "trocada", "trocadas"));
        return true;
    }
    if (personalizacao) {
        Db_PersonalizationImportStats stats = {};
        if (!db_import_personalizacao(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary = str8_fmt(
            arena, "Importado: personalização %.*s de %.*s — %u %s, %u %s, %u %s, %u %s",
            (int) stats.batch_key.len, (const char *) stats.batch_key.data, (int) stats.author.len,
            (const char *) stats.author.data, stats.new_count,
            import_plural(stats.new_count, "ajuste novo", "ajustes novos"), stats.changed_count,
            import_plural(stats.changed_count, "alterado", "alterados"), stats.same_count,
            import_plural(stats.same_count, "igual", "iguais"), stats.deleted_count,
            import_plural(stats.deleted_count, "removido", "removidos"));
        return true;
    }
    if (ficha) {
        Db_SheetImportStats stats = {};
        if (!db_import_ficha(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary = str8_fmt(arena, "Importado: a ficha do edital %.*s — %.*s",
                            (int) stats.cargo.len, (const char *) stats.cargo.data,
                            (int) stats.outcome.len, (const char *) stats.outcome.data);
        return true;
    }
    if (notas) {
        Db_NoteImportStats stats = {};
        if (!import_notas(db, arena, json, path, now, import_disk_size, import_disk_read, &stats,
                          error)) {
            return false;
        }
        *summary =
            str8_fmt(arena, "Importado: notas %.*s de %.*s — %u %s, %u %s, %u %s, %u %s",
                     (int) stats.batch_key.len, (const char *) stats.batch_key.data,
                     (int) stats.author.len, (const char *) stats.author.data, stats.new_count,
                     import_plural(stats.new_count, "nova", "novas"), stats.changed_count,
                     import_plural(stats.changed_count, "alterada", "alteradas"), stats.same_count,
                     import_plural(stats.same_count, "igual", "iguais"), stats.deleted_count,
                     import_plural(stats.deleted_count, "apagada", "apagadas"));
        return true;
    }
    if (cronograma) {
        Db_CronoImportStats stats = {};
        if (!db_import_cronograma(db, arena, json, now, &stats, error)) {
            return false;
        }
        *summary = str8_fmt(
            arena, "Importado: cronograma %.*s de %.*s — %u %s, %u %s, %u %s, %u %s, %u %s",
            (int) stats.plan_key.len, (const char *) stats.plan_key.data, (int) stats.author.len,
            (const char *) stats.author.data, stats.new_days,
            import_plural(stats.new_days, "dia novo", "dias novos"), stats.changed_days,
            import_plural(stats.changed_days, "alterado", "alterados"), stats.same_days,
            import_plural(stats.same_days, "igual", "iguais"), stats.deleted_days,
            import_plural(stats.deleted_days, "apagado", "apagados"), stats.discarded_blocks,
            import_plural(stats.discarded_blocks, "bloco descartado", "blocos descartados"));
        return true;
    }
    *error = str8_fmt(arena,
                      "formato: \"%.*s\" não é um formato que o programa importa (use "
                      "\"concurseiro-edital\", \"concurseiro-cronograma\", "
                      "\"concurseiro-materiais\", \"concurseiro-notas\", \"concurseiro-questoes\", "
                      "\"concurseiro-observacoes\", \"concurseiro-conclusoes\", "
                      "\"concurseiro-ficha\", \"concurseiro-discursivas\", "
                      "\"concurseiro-correcoes\" ou \"concurseiro-personalizacao\")",
                      (int) format.len, (const char *) format.data);
    return false;
}

// ---- Pedido de análise de um edital -------------------------------------------------------------

bool import_request_pdf(Db *db, Arena *arena, Str8 pdf_path, Import_Pdf *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Import_Pdf) {0};
    Str8 folder = db_folder(db, arena);
    if (folder.len == 0) {
        *error = S8("o banco é temporário (em memória): o PDF não tem pasta onde ficar");
        return false;
    }
    u64 slash = pdf_path.len;
    while (slash > 0 && pdf_path.data[slash - 1] != '/' && pdf_path.data[slash - 1] != '\\') {
        slash--;
    }
    Str8 name = str8_skip(pdf_path, slash);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 data = {};
    Str8 reason = {};
    bool ok = file_read_all(scratch.arena, pdf_path, IMPORT_PDF_MAX_BYTES, &data, &reason);
    if (!ok) {
        *error = str8_fmt(arena, "não foi possível ler o PDF \"%.*s\": %.*s", (int) name.len,
                          (const char *) name.data, (int) reason.len, (const char *) reason.data);
    }
    // O cabeçalho de um PDF ("%PDF-") vem no começo (a especificação aceita até o byte 1024).
    if (ok && str8_find(str8_prefix(data, MIN(data.len, 1024u)), S8("%PDF-"), 0) >=
                  MIN(data.len, 1024u)) {
        *error = str8_fmt(arena, "\"%.*s\" não é um PDF", (int) name.len, (const char *) name.data);
        ok = false;
    }
    Str8 hex = {};
    Str8 file = {};
    if (ok) {
        u8 digest[SHA256_DIGEST_BYTES];
        sha256_digest(data, digest);
        hex = sha256_hex(arena, digest);
        file = str8_fmt(arena, "arquivos/editais/%.*s.pdf", (int) hex.len, (const char *) hex.data);
        Str8 dir = str8_path_join(scratch.arena, folder, S8("arquivos/editais"));
        Str8 to = str8_path_join(scratch.arena, folder, file);
        // Gravado de novo mesmo se já existe: o nome é o resumo, e a cópia atômica deixa o certo.
        ok = file_make_dirs(scratch.arena, dir, &reason) &&
             file_write_atomic(scratch.arena, to, data, &reason);
        if (!ok) {
            *error = str8_fmt(arena, "não foi possível guardar o PDF com os dados do app: %.*s",
                              (int) reason.len, (const char *) reason.data);
        }
    }
    scratch_end(scratch);
    if (ok) {
        *out = (Import_Pdf) {.file = file, .sha256 = hex, .original_name = str8_copy(arena, name)};
    }
    return ok;
}

bool import_request(Db *db, Arena *arena, Db_RequestKind kind, Str8 pdf_path, Str8 params, Str8 now,
                    i64 *id, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    Import_Pdf pdf = {0};
    // Sem PDF: só o pedido (o banco recusa a análise de um edital sem o PDF dele).
    if (pdf_path.len > 0 && !import_request_pdf(db, arena, pdf_path, &pdf, error)) {
        return false;
    }
    Db_RequestNew request = {.kind = kind,
                             .file = pdf.file,
                             .sha256 = pdf.sha256,
                             .original_name = pdf.original_name,
                             .params = params};
    // shortcut: o PDF de um pedido recusado fica na pasta, sem pedido que o cite (o nome é o
    // resumo: um pedido futuro do mesmo PDF o reaproveita). Apagá-lo aqui apagava o de outro
    // processo que gravou e pediu o mesmo PDF entre a gravação e o pedido; quando o `verificar`
    // ganhar a varredura dos órfãos de arquivos/editais, ela os leva.
    return db_request_create(db, arena, &request, now, id, error);
}

// ---- O brain do banco ---------------------------------------------------------------------------

static bool import_is_dir(Arena *arena, Str8 path)
{
    FileInfo info = {};
    Str8 ignored = {};
    return file_info(arena, path, &info, &ignored) && info.kind == FILE_KIND_DIRECTORY;
}

Str8 import_brain_source(Arena *arena, Str8 program_dir)
{
    if (program_dir.len == 0) {
        return (Str8) {};
    }
    const char *const candidates[] = {"/../share/mentoria/brain", "/brain"};
    for (u32 i = 0; i < ARRAY_COUNT(candidates); i++) {
        Str8 path = str8_fmt(arena, "%.*s%s", (int) program_dir.len,
                             (const char *) program_dir.data, candidates[i]);
        if (import_is_dir(arena, str8_fmt(arena, "%.*s/API", (int) path.len, path.data))) {
            return path;
        }
    }
    return (Str8) {};
}

// Grava `data` em `path` se o que está lá é diferente (ou não existe e `only_missing` é falso, ou
// não existe). `changed` conta.
static bool import_brain_put(Arena *arena, Str8 path, Str8 data, bool only_missing, u32 *changed,
                             Str8 *error)
{
    FileInfo info = {};
    if (!file_info(arena, path, &info, error)) {
        return false;
    }
    if (info.kind == FILE_KIND_REGULAR) {
        if (only_missing) {
            return true;
        }
        Str8 now = {};
        Str8 ignored = {};
        if (info.size == data.len && file_read_all(arena, path, data.len + 1u, &now, &ignored) &&
            str8_equal(now, data)) {
            return true;
        }
    }
    if (!file_write_atomic(arena, path, data, error)) {
        return false;
    }
    *changed += 1;
    return true;
}

// Copia a pasta `rel` de `from` para `to` (recursiva), pelas regras de import_brain_sync. `real_to`
// é `to` resolvida: uma pasta de destino que, com os links seguidos, sai dela é recusada. O brain é
// a pasta onde o agente escreve, e um link plantado lá (brain/API apontando para fora) faria a
// preparação, que o app roda na abertura sem sandbox nenhum, gravar fora dela. Um arquivo de
// destino que é um link não leva a nada: a gravação atômica troca o próprio link.
//
// shortcut: a pasta é conferida antes de gravar nela, não aberta por descritor; um link trocado no
// meio da cópia passaria, e os descritores (openat) pedem as duas implementações de base_file.
static bool import_brain_copy(Arena *arena, Str8 from, Str8 to, Str8 real_to, Str8 rel,
                              u32 *changed, Str8 *error)
{
    Str8 source = rel.len > 0 ? str8_fmt(arena, "%.*s/%.*s", (int) from.len, from.data,
                                         (int) rel.len, rel.data)
                              : from;
    Str8 target = rel.len > 0
                      ? str8_fmt(arena, "%.*s/%.*s", (int) to.len, to.data, (int) rel.len, rel.data)
                      : to;
    Str8List names = {};
    if (!file_make_dirs(arena, target, error)) {
        return false;
    }
    Str8 real_target = {};
    if (rel.len > 0) {
        if (!file_real_path(arena, target, &real_target, error)) {
            return false;
        }
        if (!file_path_within(real_target, real_to)) {
            *error = str8_fmt(arena,
                              "a pasta %.*s do brain é um link que sai dele (para %.*s): apague o "
                              "link, e a preparação a cria de novo",
                              (int) target.len, (const char *) target.data, (int) real_target.len,
                              (const char *) real_target.data);
            return false;
        }
    }
    if (!file_list_dir(arena, source, &names, error)) {
        return false;
    }
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        Str8 name = node->string;
        if (name.len == 0 || name.data[0] == '.') {
            continue;
        }
        Str8 child = rel.len > 0 ? str8_fmt(arena, "%.*s/%.*s", (int) rel.len, rel.data,
                                            (int) name.len, name.data)
                                 : name;
        Str8 path =
            str8_fmt(arena, "%.*s/%.*s", (int) from.len, from.data, (int) child.len, child.data);
        FileInfo info = {};
        if (!file_info(arena, path, &info, error)) {
            return false;
        }
        if (info.kind == FILE_KIND_DIRECTORY) {
            if (!import_brain_copy(arena, from, to, real_to, child, changed, error)) {
                return false;
            }
            continue;
        }
        if (info.kind != FILE_KIND_REGULAR) {
            continue;
        }
        // A memória é do agente: só as regras vêm do programa; os modelos, só quando faltam.
        bool memory = str8_starts_with(child, S8("memoria/"));
        bool rules = str8_equal(child, S8("memoria/README.md")) ||
                     str8_equal(child, S8("memoria/diario/README.md"));
        Str8 data = {};
        if (!file_read_all(arena, path, MB(8), &data, error) ||
            !import_brain_put(
                arena,
                str8_fmt(arena, "%.*s/%.*s", (int) to.len, to.data, (int) child.len, child.data),
                data, memory && !rules, changed, error)) {
            return false;
        }
    }
    return true;
}

// As pastas do brain que são só do programa: o que nelas não existe mais no programa sai do brain
// do banco (a metodologia reescrita não pode conviver com os arquivos velhos, que o agente leria
// como método). A memória nunca entra aqui.
static const char *const IMPORT_BRAIN_PROGRAM_DIRS[] = {"API", "metodologias", "fichas"};

// Apaga de `to/rel` (recursiva) o que não existe em `from/rel`: arquivos (e links) com file_delete,
// pastas esvaziadas com file_remove_dir. Uma pasta de destino que, com os links seguidos, sai de
// `real_to` é recusada antes de qualquer coisa ser apagada nela (um link plantado no brain não leva
// a apagar fora dele). `changed` conta os apagados.
static bool import_brain_prune(Arena *arena, Str8 from, Str8 to, Str8 real_to, Str8 rel,
                               u32 *changed, Str8 *error)
{
    Str8 target = str8_fmt(arena, "%.*s/%.*s", (int) to.len, to.data, (int) rel.len, rel.data);
    FileInfo info = {};
    if (!file_info(arena, target, &info, error)) {
        return false;
    }
    if (info.kind != FILE_KIND_DIRECTORY) {
        return true;
    }
    Str8 real_target = {};
    if (!file_real_path(arena, target, &real_target, error)) {
        return false;
    }
    if (!file_path_within(real_target, real_to)) {
        *error = str8_fmt(arena,
                          "a pasta %.*s do brain é um link que sai dele (para %.*s): apague o "
                          "link, e a preparação a cria de novo",
                          (int) target.len, (const char *) target.data, (int) real_target.len,
                          (const char *) real_target.data);
        return false;
    }
    Str8List names = {};
    if (!file_list_dir(arena, target, &names, error)) {
        return false;
    }
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        Str8 name = node->string;
        if (name.len == 0 || name.data[0] == '.') {
            continue;
        }
        Str8 child =
            str8_fmt(arena, "%.*s/%.*s", (int) rel.len, rel.data, (int) name.len, name.data);
        Str8 source =
            str8_fmt(arena, "%.*s/%.*s", (int) from.len, from.data, (int) child.len, child.data);
        Str8 path =
            str8_fmt(arena, "%.*s/%.*s", (int) to.len, to.data, (int) child.len, child.data);
        FileInfo in_source = {};
        FileInfo in_target = {};
        if (!file_info(arena, source, &in_source, error) ||
            !file_info(arena, path, &in_target, error)) {
            return false;
        }
        if (in_target.kind == FILE_KIND_DIRECTORY) {
            if (!import_brain_prune(arena, from, to, real_to, child, changed, error)) {
                return false;
            }
            if (in_source.kind != FILE_KIND_DIRECTORY) {
                if (!file_remove_dir(arena, path, error)) {
                    return false;
                }
                *changed += 1;
            }
            continue;
        }
        if (in_source.kind == FILE_KIND_MISSING) {
            if (!file_delete(arena, path, error)) {
                return false;
            }
            *changed += 1;
        }
    }
    return true;
}

bool import_brain_sync(Arena *arena, Str8 from, Str8 to, u32 *changed, Str8 *error)
{
    ASSERT(arena != nullptr && error != nullptr);
    *error = (Str8) {};
    u32 local = 0;
    changed = changed != nullptr ? changed : &local;
    *changed = 0;
    if (from.len == 0 || to.len == 0) {
        *error = S8("o brain do programa não foi encontrado");
        return false;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 real_to = {};
    bool ok = file_make_dirs(scratch.arena, to, error) &&
              file_real_path(scratch.arena, to, &real_to, error) &&
              import_brain_copy(scratch.arena, from, to, real_to, (Str8) {}, changed, error);
    for (u32 i = 0; ok && i < ARRAY_COUNT(IMPORT_BRAIN_PROGRAM_DIRS); i++) {
        ok = import_brain_prune(scratch.arena, from, to, real_to,
                                str8_cstr(IMPORT_BRAIN_PROGRAM_DIRS[i]), changed, error);
    }
    ok = ok && file_make_dirs(scratch.arena,
                              str8_fmt(scratch.arena, "%.*s/memoria/diario", (int) to.len, to.data),
                              error);
    static const char *const pointers[] = {"AGENTS.md", "CLAUDE.md", "GEMINI.md"};
    Str8 pointer =
        S8("# O brain do MentorIA\n\nComece pelo [README.md](README.md). Em resumo:\n\n"
           "1. **A memória** (`memoria/`): leia no começo e atualize no fim. O diário é "
           "obrigatório: um arquivo por sessão em `memoria/editais/<chave do edital>/diario/` "
           "([as regras](memoria/diario/README.md)).\n"
           "2. **A ferramenta** `mentoria-agente` é como você lê e escreve tudo no app: o que ela "
           "faz está em [API/operacoes.md](API/operacoes.md) (ou `mentoria-agente operacoes`), e "
           "as regras, em [API/README.md](API/README.md). Leia um arquivo por vez: uma leitura "
           "grande volta cortada.\n"
           "3. **O método** de estudo, em [metodologias/](metodologias/README.md), é o norte: se o "
           "dono combinar outro jeito, vale o combinado, com o motivo em `memoria/decisoes.md`.\n"
           "4. **As fichas de conferência** ([fichas/](fichas/README.md)): as perguntas do que uma "
           "entrega completa tem, para reconferir o trabalho no fim, na fonte.\n");
    for (u32 i = 0; ok && i < ARRAY_COUNT(pointers); i++) {
        ok = import_brain_put(
            scratch.arena, str8_fmt(scratch.arena, "%.*s/%s", (int) to.len, to.data, pointers[i]),
            pointer, false, changed, error);
    }
    if (!ok) {
        *error = str8_copy(arena, *error);
    }
    scratch_end(scratch);
    return ok;
}
