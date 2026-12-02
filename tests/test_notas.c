// test_notas.c — testes das Notas no módulo db e da leitura dos arquivos citados na plataforma
// (import.c, com um sistema de arquivos falso): a regra dos caminhos (db_note_path_problem)
// e as imagens do markdown (pelo parser), como funções da conexão que nunca entram no esquema; a
// migração 4 sobre bancos v1, v2 e v3 com dados (nada do que havia muda, e as visões abrem num
// sqlite3 sem as funções do programa); a importação do exemplo real
// (tests/dados/notas-exemplo.json, com os .md e as imagens ao lado) e a reimportação igual; a ida e
// volta pelo json de v_nota; o catálogo de mensagens (cada recusa com o caminho, o motivo e nada
// gravado); os limites dos arquivos citados, conferidos antes de ler, e os links simbólicos; as
// versões (o histórico, as imagens que mudam e as que ficam), a lápide, a recriação e o arquivo
// velho; as revisões e as favoritas do dono e as visões de cobertura; a leitura para a tela.
//
// O módulo entra inteiro (build em unidade única): o teste alcança a conexão por dentro (Db.conn)
// para ler as tabelas e as visões como um agente.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c" // o db confere as imagens das notas
#include "db/db.c"
#include "png/png.c"
#include "jpeg/jpeg.c"
#include "import/import.c"

#include "test.h"
#include "test_relatorio.inc"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h> // mkdir (a pasta dos links simbólicos)
#include <unistd.h>   // getpid (o mingw-w64 também tem), symlink

static const u8 test_edital_data[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
// O importador de cronograma do esquema 4, congelado: os bancos antigos dos testes de migração são
// montados com ele (o de hoje fala de tabelas que eles não têm).
static const u8 test_importar_cronograma_v4[] = {
#embed "dados/legado/db_importar_cronograma_v4.sql"
};
// O de materiais do esquema 17, congelado pelo mesmo motivo (o de hoje grava no cargo em uso, que
// os bancos antigos não têm: a migração 18).
static const u8 test_importar_materiais_v17[] = {
#embed "dados/legado/db_importar_materiais_v17.sql"
};
static const u8 test_cronograma_data[] = {
#embed "dados/check-cronograma.json"
};
static const u8 test_materiais_data[] = {
#embed "dados/materiais-exemplo.json"
};
static const u8 test_exemplo_data[] = {
#embed "dados/notas-exemplo.json"
};
static const u8 test_md_crase[] = {
#embed "dados/notas/lp-crase.md"
};
static const u8 test_md_concordancia[] = {
#embed "dados/notas/lp-concordancia-verbal.md"
};
static const u8 test_md_regra[] = {
#embed "dados/notas/rl-regra-de-tres-porcentagem.md"
};
static const u8 test_md_modalidades[] = {
#embed "dados/notas/ce-modalidades-licitacao.md"
};
static const u8 test_png_setas[] = {
#embed "dados/notas/rl-regra-de-tres-setas.png"
};
static const u8 test_jpeg_fases[] = {
#embed "dados/notas/ce-fases-licitacao.jpg"
};

#define TEST_EMBED(data) ((Str8) {data, sizeof(data)})

#define C     "concordia-2026/analista-gestao-administrativa"
#define LP    C "/lingua-portuguesa"
#define CRASE LP "/concordancia-regencia-crase/crase"
#define CONC  LP "/concordancia-regencia-crase/concordancia"
#define AGORA "2026-11-19 14:00:00"

// Conexão do SQLite à parte, só para montar arquivos (json_set...) e fazer contas.
static sqlite3 *test_sql;

// ---- Utilitários -----------------------------------------------------------------------------

static bool test_contains(Str8 text, const char *needle)
{
    Str8 n = str8_cstr(needle);
    return str8_find(text, n, 0) < text.len;
}

#define CHECK_CONTAINS(text, needle)                                    \
    do {                                                                \
        Str8 check_t = (text);                                          \
        CHECK(test_contains(check_t, needle));                          \
        if (!test_contains(check_t, needle)) {                          \
            fprintf(stderr, "    texto: \"%.*s\"\n", (int) check_t.len, \
                    (const char *) check_t.data);                       \
        }                                                               \
    } while (0)

// JSON escrito com aspas simples (para caber numa string C) → JSON de verdade.
static Str8 test_json(Arena *arena, const char *text)
{
    Str8 source = str8_cstr(text);
    u8 *out = PUSH_ARRAY(arena, u8, source.len);
    for (u64 i = 0; i < source.len; i++) {
        out[i] = source.data[i] == '\'' ? (u8) '"' : source.data[i];
    }
    return str8(out, source.len);
}

// Texto da primeira coluna de `sql` em `conn`, com ?1 = `a` (se o SQL o usa).
static Str8 test_text_conn(sqlite3 *conn, Arena *arena, const char *sql, Str8 a)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(conn, sql, -1, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    SQL de apoio: %s\n    %s\n", sqlite3_errmsg(conn), sql);
    }
    ASSERT(rc == SQLITE_OK);
    if (sqlite3_bind_parameter_count(stmt) >= 1) {
        db_bind_text(stmt, 1, a);
    }
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        fprintf(stderr, "    SQL de apoio sem linha: %s\n    %s\n", sqlite3_errmsg(conn), sql);
    }
    ASSERT(rc == SQLITE_ROW);
    Str8 out = str8_copy(arena, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    return out;
}

// `edit` é uma expressão SQL sobre ?1 (o arquivo): json_set(?1, '$.versao', 2)...
static Str8 test_edit(Arena *arena, Str8 json, const char *edit)
{
    return test_text_conn(test_sql, arena, str8_to_cstr(arena, str8_fmt(arena, "SELECT %s", edit)),
                          json);
}

// Todas as linhas de `sql`: colunas juntadas por '|' (NULL vira vazio), linhas por '\n'.
static Str8 test_rows_conn(sqlite3 *conn, Arena *arena, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(conn, sql, -1, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    SQL: %s\n    %s\n", sqlite3_errmsg(conn), sql);
        CHECK(rc == SQLITE_OK);
        return (Str8) {};
    }
    Str8List list = {};
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8List row = {};
        for (int i = 0; i < sqlite3_column_count(stmt); i++) {
            str8_list_push(arena, &row, str8_copy(arena, db_column_view(stmt, i)));
        }
        str8_list_push(arena, &list, str8_list_join(arena, &row, S8("|")));
    }
    CHECK(rc == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return str8_list_join(arena, &list, S8("\n"));
}

static Str8 test_rows(Db *db, Arena *arena, const char *sql)
{
    return test_rows_conn(db->conn, arena, sql);
}

// ---- Sistema de arquivos falso (o que a plataforma lê) ------------------------------------------

typedef struct TestFile {
    const char *path;
    Str8 data;
    u64 size;            // o que o sistema diz (data.len, menos nos casos de borda)
    const char *problem; // não nulo: a consulta do tamanho falha com ele (FIFO, pasta...)
} TestFile;

static TestFile test_files[32];
static u32 test_file_count;
// Os arquivos de "dir/grande/" (quantos forem) são todos este, com o tamanho dele.
static Str8 test_big_file;
// As leituras feitas e se cada uma pediu o tamanho que o sistema deu (a memória vai pelo tamanho
// real) e nunca passou do que a consulta autorizou.
static u32 test_reads;
static bool test_reads_sized;

static void test_fs_reset(void)
{
    test_file_count = 0;
    test_reads = 0;
    test_reads_sized = true;
}

static void test_fs_add_special(const char *path, Str8 data, u64 size, const char *problem)
{
    ASSERT(test_file_count < ARRAY_COUNT(test_files));
    test_files[test_file_count++] = (TestFile) {path, data, size, problem};
}

static void test_fs_add(const char *path, Str8 data)
{
    test_fs_add_special(path, data, data.len, nullptr);
}

static const TestFile *test_fs_find(const char *path)
{
    static TestFile big;
    if (strncmp(path, "dir/grande/", 11) == 0) {
        big = (TestFile) {path, test_big_file, test_big_file.len, nullptr};
        return &big;
    }
    for (u32 i = 0; i < test_file_count; i++) {
        if (strcmp(path, test_files[i].path) == 0) {
            return &test_files[i];
        }
    }
    return nullptr;
}

// Import_FileSize sobre os arquivos de test_files (o caminho já vem com a pasta do JSON).
static bool test_file_size(Arena *arena, const char *path, u64 *size, Str8 *error)
{
    (void) arena;
    const TestFile *file = test_fs_find(path);
    if (file == nullptr || file->problem != nullptr) {
        *error = file == nullptr ? S8("o arquivo não foi encontrado") : str8_cstr(file->problem);
        return false;
    }
    *size = file->size;
    return true;
}

// Import_ReadUpTo sobre os mesmos arquivos.
static bool test_read_upto(Arena *arena, const char *path, u64 max, Str8 *out, Str8 *error)
{
    (void) arena;
    const TestFile *file = test_fs_find(path);
    if (file == nullptr) {
        *error = S8("o arquivo não foi encontrado");
        return false;
    }
    test_reads++;
    test_reads_sized = test_reads_sized && max == file->size && max <= DB_NOTE_FILE_MAX;
    *out = str8_prefix(file->data, MIN(file->data.len, max + 1));
    return true;
}

// Os arquivos do exemplo real, ao lado de tests/dados/notas-exemplo.json.
static void test_fs_example(void)
{
    test_fs_reset();
    test_fs_add("tests/dados/notas/lp-crase.md", TEST_EMBED(test_md_crase));
    test_fs_add("tests/dados/notas/lp-concordancia-verbal.md", TEST_EMBED(test_md_concordancia));
    test_fs_add("tests/dados/notas/rl-regra-de-tres-porcentagem.md", TEST_EMBED(test_md_regra));
    test_fs_add("tests/dados/notas/ce-modalidades-licitacao.md", TEST_EMBED(test_md_modalidades));
    test_fs_add("tests/dados/notas/rl-regra-de-tres-setas.png", TEST_EMBED(test_png_setas));
    test_fs_add("tests/dados/notas/ce-fases-licitacao.jpg", TEST_EMBED(test_jpeg_fases));
}

// Um PNG de verdade de `width` × `height`, com pixels de `seed` (0: liso; outro: ruído, que não
// comprime).
static Str8 test_png(Arena *arena, i32 width, i32 height, u32 seed)
{
    u32 *pixels = PUSH_ARRAY(arena, u32, (u64) width * (u64) height);
    u32 state = seed;
    for (u64 i = 0; i < (u64) width * (u64) height; i++) {
        state = state * 1664525u + 1013904223u;
        pixels[i] = seed == 0 ? 0xFF336699u : (0xFF000000u | (state >> 8u));
    }
    return png_encode(
        arena, (Bitmap) {.pixels = pixels, .width = width, .height = height, .stride = width});
}

// ---- Banco e importação -----------------------------------------------------------------------

// Tudo o que as notas têm no banco: muda se a importação gravou algo.
static Str8 test_snapshot(Db *db, Arena *arena)
{
    static const char *const tables[] = {
        "SELECT * FROM nota ORDER BY chave",
        "SELECT * FROM nota_item ORDER BY nota, item",
        "SELECT * FROM nota_versao ORDER BY nota, versao",
        ("SELECT nota, nome, desde, ate, tipo, largura, altura, length(bytes) FROM nota_imagem "
         "ORDER BY nota, nome, desde"),
        "SELECT * FROM nota_lote ORDER BY id",
        "SELECT * FROM nota_revisao ORDER BY id",
        "SELECT * FROM nota_favorita ORDER BY nota",
    };
    Str8List list = {};
    for (u32 i = 0; i < ARRAY_COUNT(tables); i++) {
        str8_list_push(arena, &list, test_rows(db, arena, tables[i]));
    }
    return str8_list_join(arena, &list, S8("\n--\n"));
}

// Um banco em memória com o edital real importado.
static Db *test_open(Arena *arena)
{
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        fprintf(stderr, "    db_open: %.*s\n", (int) error.len, (const char *) error.data);
        return nullptr;
    }
    bool ok = db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error);
    CHECK(ok);
    if (!ok) {
        db_close(db);
        return nullptr;
    }
    return db;
}

// Importa pela plataforma (os arquivos de test_files, ao lado de `path`) e devolve o resumo
// "novas alteradas iguais apagadas", ou a falha.
static Str8 test_import_at(Db *db, Arena *arena, Str8 json, const char *path, const char *now)
{
    Db_NoteImportStats stats = {};
    Str8 error = {};
    if (!import_notas(db, arena, json, str8_cstr(path), str8_cstr(now), test_file_size,
                      test_read_upto, &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    test_report_agrees(db, "nota", stats.new_count, stats.changed_count, stats.same_count,
                       stats.deleted_count);
    return str8_fmt(arena, "%u %u %u %u", stats.new_count, stats.changed_count, stats.same_count,
                    stats.deleted_count);
}

// A importação recusa o arquivo com `expected` e nada muda no banco.
static void test_refused_at(Db *db, Arena *arena, Str8 json, const char *path, const char *now,
                            const char *expected)
{
    Str8 before = test_snapshot(db, arena);
    Str8 error = {};
    Db_NoteImportStats stats = {};
    CHECK(!import_notas(db, arena, json, str8_cstr(path), str8_cstr(now), test_file_size,
                        test_read_upto, &stats, &error));
    CHECK_STR8(error, str8_cstr(expected));
    test_report_refused(db, error);
    CHECK_STR8(test_snapshot(db, arena), before);
    CHECK_EQ_INT(stats.new_count + stats.changed_count + stats.same_count + stats.deleted_count, 0);
}

// Um arquivo válido de uma nota com uma imagem (img/ponto.png, ao lado de dir/notas.json).
static const char TEST_BASE[] =
    "{'formato':'concurseiro-notas','versao':1,"
    "'lote':{'chave':'teste','autor':'claude','escrito_em':'2026-11-19 13:00:00'},"
    "'notas':[{'chave':'teste','tipo':'base','titulo':'Teste','itens':[{'item':'" CRASE "'}],"
    "'markdown':'# Teste\\n\\nTexto.\\n\\n![Um ponto](ponto.png)\\n',"
    "'imagens':[{'nome':'ponto.png','arquivo':'img/ponto.png'}]}]}";

#define TEST_PATH "dir/notas.json"

static Str8 test_base(Arena *arena, const char *edit)
{
    Str8 base = test_json(arena, TEST_BASE);
    return edit != nullptr ? test_edit(arena, base, edit) : base;
}

static void test_fs_base(Arena *arena)
{
    test_fs_reset();
    test_fs_add("dir/img/ponto.png", test_png(arena, 2, 2, 0));
}

static Str8 test_import(Db *db, Arena *arena, Str8 json, const char *now)
{
    return test_import_at(db, arena, json, TEST_PATH, now);
}

static void test_refused(Db *db, Arena *arena, Str8 json, const char *now, const char *expected)
{
    test_refused_at(db, arena, json, TEST_PATH, now, expected);
}

static Str8 test_temp_path(Arena *arena, const char *name)
{
    const char *names[] = {"TMPDIR", "TEMP", "TMP"};
    Str8 dir = S8("/tmp");
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        const char *value = getenv(names[i]);
        if (value != nullptr && value[0] != '\0') {
            dir = str8_cstr(value);
            break;
        }
    }
    return str8_fmt(arena, "%.*s/concurseiro-test-notas-%d-%s.db", (int) dir.len,
                    (const char *) dir.data, (int) getpid(), name);
}

static void test_remove_db(Arena *arena, Str8 path)
{
    const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        (void) remove(str8_to_cstr(arena, str8_fmt(arena, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    test_remove_backups(arena, path);
}

// ---- Imagens das questões (o mesmo caminho da plataforma) -------------------------------------

// As imagens das questões (migração 17) passam pelo caminho das notas (import_questoes):
// lidas ao lado do JSON e decodificadas pelo programa; a que não decodifica é recusada no caminho
// dela, e nada entra.
TEST(test_question_images_platform)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_fs_reset();
    test_fs_add("dir/img/fig.png", test_png(arena, 3, 2, 0));
    test_fs_add("dir/img/ruim.png", S8("não é uma imagem"));
    Str8 json = test_json(
        arena, "{'formato':'concurseiro-questoes','versao':1,"
               "'lote':{'chave':'q-img','autor':'claude','escrito_em':'2026-11-19 13:00:00'},"
               "'questoes':[{'chave':'q-img','formato':'certo_errado',"
               "'enunciado':'Veja a figura.\\n\\n![Figura](fig.png)','gabarito':'certo',"
               "'explicacao':'Porque sim.','dificuldade':'facil','itens':['" CRASE "'],"
               "'origem':'gerada','imagens':[{'nome':'fig.png','arquivo':'img/fig.png'}]}]}");
    Db_QuestionImportStats stats = {};
    Str8 error = {};
    bool ok = import_questoes(db, arena, json, S8("dir/questoes.json"), S8(AGORA), test_file_size,
                              test_read_upto, &stats, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
    CHECK_STR8(
        test_rows(db, arena, "SELECT questao, nome, tipo, largura, altura FROM questao_imagem"),
        S8("q-img|fig.png|png|3|2"));
    Str8 bad = test_edit(arena, json,
                         "json_set(json_set(?1, '$.questoes[0].imagens[0].arquivo', "
                         "'img/ruim.png'), '$.lote.escrito_em', '2026-11-19 13:30:00')");
    CHECK(!import_questoes(db, arena, bad, S8("dir/questoes.json"), S8(AGORA), test_file_size,
                           test_read_upto, &stats, &error));
    CHECK_CONTAINS(error, "questoes[0].imagens[0].arquivo: \"img/ruim.png\": ");
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM questao_imagem"), S8("1"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Regras (C puro e funções da conexão) ------------------------------------------------------

TEST(test_path_problem)
{
    static const struct {
        const char *path;
        bool image;
        const char *expected; // nullptr = serve
    } cases[] = {
        {"notas/lp-crase.md", false, nullptr},
        {"lp-crase.md", false, nullptr},
        {"a/b/C_d-1.2.md", false, nullptr},
        {"notas/grafico.png", true, nullptr},
        {"foto.jpg", true, nullptr},
        {"foto.jpeg", true, nullptr},
        {"../notas/x.md", false, DB_NOTE_PATH_SHAPE},
        {"notas/../x.md", false, DB_NOTE_PATH_SHAPE},
        {"./x.md", false, DB_NOTE_PATH_SHAPE},
        {".oculto.md", false, DB_NOTE_PATH_SHAPE},
        {"/home/dahaka/x.md", false, DB_NOTE_PATH_SHAPE},
        {"notas//x.md", false, DB_NOTE_PATH_SHAPE},
        {"notas/", false, DB_NOTE_PATH_SHAPE},
        {"", false, DB_NOTE_PATH_SHAPE},
        {"C:\\notas\\x.md", false, DB_NOTE_PATH_SHAPE},
        {"C:/notas/x.md", false, DB_NOTE_PATH_SHAPE},
        {"notas\\x.md", false, DB_NOTE_PATH_SHAPE},
        {"nota com espaço.md", false, DB_NOTE_PATH_SHAPE},
        {"ação.md", false, DB_NOTE_PATH_SHAPE},
        {"notas/x.txt", false, DB_NOTE_PATH_MARKDOWN},
        {"notas/x.MD", false, DB_NOTE_PATH_MARKDOWN},
        {"notas/x.png", false, DB_NOTE_PATH_MARKDOWN},
        {"notas/x.md", true, DB_NOTE_PATH_IMAGE},
        {"notas/x.gif", true, DB_NOTE_PATH_IMAGE},
        {"notas/x.PNG", true, DB_NOTE_PATH_IMAGE},
        // Nomes de dispositivo do Windows, em qualquer parte, com ou sem extensão.
        {"con.md", false, DB_NOTE_PATH_RESERVED},
        {"notas/NUL.png", true, DB_NOTE_PATH_RESERVED},
        {"aux/x.md", false, DB_NOTE_PATH_RESERVED},
        {"notas/com1.jpg", true, DB_NOTE_PATH_RESERVED},
        {"Lpt9.tar.md", false, DB_NOTE_PATH_RESERVED},
        {"prn", false, DB_NOTE_PATH_RESERVED},
        {"com.md", false, nullptr},
        {"console.md", false, nullptr},
        {"con-crase.md", false, nullptr},
        {"comx.md", false, nullptr},
        {"lpt10.md", false, nullptr},
        {"notas/nul-x/a.md", false, nullptr},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 problem = db_note_path_problem(str8_cstr(cases[i].path), cases[i].image);
        CHECK_STR8(problem, str8_cstr(cases[i].expected));
        if (!str8_equal(problem, str8_cstr(cases[i].expected))) {
            fprintf(stderr, "    entrada: %s\n", cases[i].path);
        }
    }
}

// As imagens que o markdown mostra (pelo parser da tela): em linha, por referência e <img>, fora do
// código, das fórmulas e dos comentários, com a linha.
TEST(test_markdown_images)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    static const struct {
        const char *markdown;
        const char *expected; // o que markdown_imagens devolve
    } cases[] = {
        {"![Legenda](a.png)", "[{\"alvo\":\"a.png\",\"linha\":1}]"},
        {"Texto\n\n![x](a.png \"Título\") e ![y](<b c.png>)",
         "[{\"alvo\":\"a.png\",\"linha\":3},{\"alvo\":\"b c.png\",\"linha\":3}]"},
        {"![Gráfico [1]](g.png){largura=60%}", "[{\"alvo\":\"g.png\",\"linha\":1}]"},
        {"![](https://exemplo.com/a.png)",
         "[{\"alvo\":\"https://exemplo.com/a.png\",\"linha\":1}]"},
        {"\\![não](a.png)", "[]"},
        {"`![não](a.png)` e ``![também não](b.png)``", "[]"},
        {"`aberto ![sim](a.png)", "[{\"alvo\":\"a.png\",\"linha\":1}]"},
        {"```\n![não](a.png)\n```\n![sim](b.png)", "[{\"alvo\":\"b.png\",\"linha\":4}]"},
        {"~~~~ grafico\n![não](a.png)\n~~~\n![não](b.png)\n~~~~\n![sim](c.png)",
         "[{\"alvo\":\"c.png\",\"linha\":6}]"},
        {"> [!atencao]\n> ```\n> ![não](a.png)\n> ```\n> ![sim](b.png)",
         "[{\"alvo\":\"b.png\",\"linha\":5}]"},
        {"```x``` ![sim](a.png)", "[{\"alvo\":\"a.png\",\"linha\":1}]"},
        {"<img src=\"a.png\" alt=\"x\"> <IMG width=3 SRC='b.png'> <img src=c.png/>",
         "[{\"alvo\":\"a.png\",\"linha\":1},{\"alvo\":\"b.png\",\"linha\":1},"
         "{\"alvo\":\"c.png\",\"linha\":1}]"},
        {"<imgx src=\"a.png\"> <img alt=\"sem src\">", "[]"},
        {"![ref][r]\n\n[r]: a.png", "[{\"alvo\":\"a.png\",\"linha\":1}]"},
        {"[link](a.png) ! [x](b.png)", "[]"},
        {"![sem fim](a.png", "[]"},
        {"![aspas](a\"b.png)", "[{\"alvo\":\"a\\\"b.png\",\"linha\":1}]"},
        {"", "[]"},
        // Onde o leitor próprio que o db tinha divergia da tela (revisão da onda 1, N1): a cerca
        // sem fim acaba com a citação; ``` com 4 espaços é código por recuo; comentário HTML e
        // fórmula não mostram imagem.
        {"# T\n\n> ```\n> codigo\n\n![a](x.png)\n", "[{\"alvo\":\"x.png\",\"linha\":6}]"},
        {"# T\n\ntexto\n\n    ```\n\n![a](x.png)\n", "[{\"alvo\":\"x.png\",\"linha\":7}]"},
        {"# T\n\n<!-- ![a](x.png) -->\n", "[]"},
        {"# T\n\n$![a](x.png)$\n", "[]"},
        {"Linha\ncom ![a](x.png)\n\n[^1]\n\n[^1]: Rodapé ![b](y.png)\n",
         "[{\"alvo\":\"x.png\",\"linha\":2},{\"alvo\":\"y.png\",\"linha\":6}]"},
        // A descrição de uma imagem é texto: a de dentro não aparece; dentro de um link, sim.
        {"![![a](x.png)](y.png) [![b](z.png)](http://u)",
         "[{\"alvo\":\"y.png\",\"linha\":1},{\"alvo\":\"z.png\",\"linha\":1}]"},
        // Escapes e entidades resolvidos, como a tela procura a imagem.
        {"![a](x\\_y.png) ![b](a&amp;b.png)",
         "[{\"alvo\":\"x_y.png\",\"linha\":1},{\"alvo\":\"a&b.png\",\"linha\":1}]"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 got = test_text_conn(db->conn, arena, "SELECT markdown_imagens(?1)",
                                  str8_cstr(cases[i].markdown));
        CHECK_STR8(got, str8_cstr(cases[i].expected));
        if (!str8_equal(got, str8_cstr(cases[i].expected))) {
            fprintf(stderr, "    entrada: %s\n", cases[i].markdown);
        }
    }
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT markdown_imagens(NULL) IS NULL, arquivo_problema('a.md', 0) IS NULL, "
                  "arquivo_problema('a.md', 1), arquivo_problema(NULL, 0) IS NULL"),
        S8("1|1|" DB_NOTE_PATH_IMAGE "|1"));
    // Numa visão, as funções não rodam (DIRECTONLY), e nenhum objeto do esquema as usa.
    CHECK(sqlite3_exec(db->conn, "CREATE VIEW t AS SELECT markdown_imagens('x')", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v3(db->conn, "SELECT * FROM t", -1, 0, &stmt, nullptr) != SQLITE_OK);
    CHECK_CONTAINS(str8_cstr(sqlite3_errmsg(db->conn)), "unsafe use of markdown_imagens()");
    sqlite3_finalize(stmt);
    CHECK(sqlite3_exec(db->conn, "DROP VIEW t", nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM sqlite_schema WHERE sql GLOB '*markdown_imagens(*' "
                         "OR sql GLOB '*arquivo_problema(*'"),
               S8("0"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Migração ----------------------------------------------------------------------------------

// Os objetos do esquema de um banco (os nomes, numa lista JSON).
static Str8 test_names(sqlite3 *conn, Arena *arena)
{
    return test_rows_conn(conn, arena, "SELECT json_group_array(name) FROM sqlite_schema");
}

// Linhas de `sql` com ?1 = `a`, como test_rows_conn.
static Str8 test_rows_with(sqlite3 *conn, Arena *arena, const char *sql, Str8 a)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(conn, sql, -1, 0, &stmt, nullptr);
    ASSERT(rc == SQLITE_OK);
    db_bind_text(stmt, 1, a);
    Str8List list = {};
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8List row = {};
        for (int i = 0; i < sqlite3_column_count(stmt); i++) {
            str8_list_push(arena, &row, str8_copy(arena, db_column_view(stmt, i)));
        }
        str8_list_push(arena, &list, str8_list_join(arena, &row, S8("|")));
    }
    CHECK(rc == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return str8_list_join(arena, &list, S8("\n"));
}

// Os objetos `names` (de test_names, no banco antigo) como estão em `conn`: o SQL de cada um e as
// linhas de cada tabela, na ordem em que estão gravadas. Num banco v1, que a migração 2 muda (ela
// acrescenta colunas a edital e a sessao_foco), as linhas das colunas da versão 1.
static Str8 test_dump(sqlite3 *conn, Arena *arena, Str8 names, i64 version)
{
    Str8List list = {};
    if (version == 1) {
        static const char *const tables[] = {
            "SELECT chave, orgao, numero, banca, publicado_em, prova_em, fonte, nota FROM edital",
            "SELECT * FROM cargo",
            "SELECT * FROM item",
            "SELECT * FROM marcacao",
            "SELECT * FROM abertura",
            "SELECT id, inicio, fim, segundos FROM sessao_foco",
            "SELECT * FROM configuracao",
        };
        for (u32 i = 0; i < ARRAY_COUNT(tables); i++) {
            str8_list_push(arena, &list, test_rows_conn(conn, arena, tables[i]));
        }
        return str8_list_join(arena, &list, S8("\n--\n"));
    }
    str8_list_push(arena, &list,
                   test_rows_with(conn, arena,
                                  "SELECT type, name, tbl_name, sql FROM sqlite_schema "
                                  "WHERE name IN (SELECT value FROM json_each(?1)) "
                                  // A migração 5 acrescenta a coluna `bateria` a crono_bloco e
                                  // recria v_crono_dia_json (materiais e bateria), e a 8 recria
                                  // v_material_topico (textos com a legislação): o SQL deles muda.
                                  // A 15 acrescenta colunas às tarefas (os objetivos).
                                  "AND NOT (type = 'table' AND name IN ('crono_bloco', "
                                  "'crono_tarefa', 'crono_tarefa_feito')) "
                                  "AND name NOT IN ('v_crono_dia_json', 'v_material_topico') "
                                  "ORDER BY type, name",
                                  names));
    str8_list_push(
        arena, &list,
        test_rows_conn(conn, arena, "SELECT (SELECT application_id FROM pragma_application_id)"));
    Str8 tables = test_rows_with(conn, arena,
                                 "SELECT name FROM sqlite_schema WHERE type = 'table' "
                                 "AND name NOT GLOB 'sqlite_*' "
                                 "AND name IN (SELECT value FROM json_each(?1)) ORDER BY name",
                                 names);
    for (u64 start = 0; start < tables.len;) {
        u64 end = str8_find(tables, S8("\n"), start);
        Str8 table = str8_substr(tables, start, end);
        start = end + 1;
        // A migração 6 converte o tipo "artigo" em "outro" (e tira a linha dele de material_tipo)
        // e a 8 acrescenta "legislacao": o resto dessas duas tabelas é o que se compara.
        Str8 sql =
            str8_equal(table, S8("crono_bloco"))
                ? S8("SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal, "
                     "adicional, nota, objetivo FROM crono_bloco")
            : str8_equal(table, S8("crono_tarefa")) ? S8("SELECT data, bloco, chave, ordem, texto, "
                                                         "meta, unidade, item FROM crono_tarefa")
            : str8_equal(table, S8("crono_tarefa_feito"))
                ? S8("SELECT data, bloco, tarefa, quantidade, atualizado_em FROM "
                     "crono_tarefa_feito")
            : str8_equal(table, S8("crono_tipo")) // a 8 troca dois ícones
                ? S8("SELECT chave, ordem, nome, descricao FROM crono_tipo")
                : str8_equal(table, S8("material_tipo"))
                      ? S8("SELECT chave, nome, icone FROM material_tipo "
                           "WHERE chave NOT IN ('artigo', 'legislacao')")
                  : str8_equal(table, S8("material"))
                      ? S8("SELECT chave, item, titulo, link, youtube, segundos, descricao, ordem "
                           "FROM material")
                      : str8_fmt(arena, "SELECT * FROM \"%.*s\"", (int) table.len,
                                 (const char *) table.data);
        str8_list_push(arena, &list, test_rows_conn(conn, arena, str8_to_cstr(arena, sql)));
    }
    return str8_list_join(arena, &list, S8("\n--\n"));
}

// Um banco na versão `version` (1 a 4), com dados em todas as tabelas até ela, como o do dono
// estaria: o v1 com um edital pequeno em SQL (o importador de hoje grava colunas da migração 2) e
// o progresso; o v2 com o edital real e um cronograma importados pelos scripts e o progresso
// deles; o v3 com os materiais de exemplo também; o v4, com as tabelas das notas (vazias).
static bool test_make_old(Arena *arena, Str8 path, i64 version, Str8 *error)
{
    static const char edital_1[] =
        "INSERT INTO edital VALUES ('e1', 'Prefeitura de Teste', '1/2026', 'Banca', '2026-01-10', "
        "'2026-03-01', 'edital.pdf', 'Nota do edital');"
        "INSERT INTO cargo (chave, edital, nome, vagas, nota_minima_centesimos) "
        "VALUES ('e1/c1', 'e1', 'Cargo Um', '2', 500);"
        "INSERT INTO item (chave, cargo, pai, ordem, nome, nota, icone, questoes, "
        "valor_centesimos) VALUES "
        "('e1/c1/m1', 'e1/c1', NULL, 0, 'Matéria Um', NULL, 'book', 10, 50),"
        "('e1/c1/m1/a', 'e1/c1', 'e1/c1/m1', 0, 'A', NULL, NULL, NULL, NULL);";
    static const char progress_1[] =
        "INSERT INTO marcacao (item, concluido_em) VALUES ('" CRASE "', '2026-11-10'), "
        "('" C "/sumiu', '2026-11-11');"
        "INSERT INTO abertura (item, aberto) VALUES ('" CONC "', 1);"
        "INSERT INTO sessao_foco (inicio, fim, segundos) VALUES "
        "('2026-11-18 23:50:00', '2026-11-19 00:20:00', 1800);"
        "INSERT INTO configuracao (chave, valor) VALUES ('tema', 'escuro');";
    static const char progress_2[] =
        "INSERT INTO crono_bloco_feito (data, bloco, concluido_em) "
        "VALUES ('2999-12-29', 'lp-crase', '2026-11-19 10:00:00');"
        "INSERT INTO crono_tarefa_feito (data, bloco, tarefa, quantidade, atualizado_em) "
        "VALUES ('2999-12-29', 'lp-crase', 'questoes', 12, '2026-11-19 10:30:00');"
        "INSERT INTO sessao_foco (inicio, fim, segundos, bloco_data, bloco) VALUES "
        "('2026-11-19 09:00:00', '2026-11-19 09:50:00', 3000, '2999-12-29', 'lp-crase');"
        "INSERT INTO configuracao (chave, valor) VALUES ('dia_vira_as', '03:30');";
    static const char progress_3[] = "INSERT INTO material_feito (material, estudado_em) VALUES "
                                     "('lp-crase-video', '2026-11-19 16:00:00');";
    sqlite3 *raw = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &raw,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    // Os scripts de importação de hoje recusam um arquivo pelo relatório de um Db (só a conexão).
    Db refusals = {.conn = raw};
    bool ok =
        rc == SQLITE_OK && db_material_register(raw, arena, "velho", error) &&
        db_exec(raw, arena, "PRAGMA foreign_keys = ON", "velho", error) &&
        db_exec(raw, arena, "BEGIN", "velho", error) &&
        db_run_script(raw, arena, DB_MIGRATIONS[0], (Str8) {}, (Str8) {}, "velho", nullptr, error);
    if (ok && version == 1) {
        ok = db_run_script(raw, arena, str8_cstr(edital_1), (Str8) {}, (Str8) {}, "velho", nullptr,
                           error) &&
             db_run_script(raw, arena, str8_cstr(progress_1), (Str8) {}, (Str8) {}, "velho",
                           nullptr, error);
    }
    if (ok && version >= 2) {
        Str8 script = TEST_EMBED(test_importar_cronograma_v4);
        ok = db_run_script(raw, arena, DB_MIGRATIONS[1], (Str8) {}, (Str8) {}, "velho", nullptr,
                           error) &&
             db_run_script(raw, arena, str8(DB_SQL_IMPORTAR, sizeof(DB_SQL_IMPORTAR)),
                           TEST_EMBED(test_edital_data), (Str8) {}, "velho", &refusals, error) &&
             db_exec(raw, arena, "DROP TABLE temp.importacao_objeto", "velho", error) &&
             db_run_script(raw, arena, str8_cstr(progress_1), (Str8) {}, (Str8) {}, "velho",
                           nullptr, error) &&
             db_run_script(raw, arena, script, TEST_EMBED(test_cronograma_data), S8(AGORA), "velho",
                           &refusals, error) &&
             db_exec(raw, arena, "DROP TABLE temp.importacao_resumo", "velho", error) &&
             db_run_script(raw, arena, str8_cstr(progress_2), (Str8) {}, (Str8) {}, "velho",
                           nullptr, error);
    }
    if (ok && version >= 3) {
        Str8 script = TEST_EMBED(test_importar_materiais_v17);
        ok = db_run_script(raw, arena, DB_MIGRATIONS[2], (Str8) {}, (Str8) {}, "velho", nullptr,
                           error) &&
             db_run_script(raw, arena, script, TEST_EMBED(test_materiais_data), S8(AGORA), "velho",
                           &refusals, error) &&
             db_exec(raw, arena, "DROP TABLE temp.importacao_resumo", "velho", error) &&
             db_exec(raw, arena, "DROP TABLE temp.importacao_objeto", "velho", error) &&
             db_run_script(raw, arena, str8_cstr(progress_3), (Str8) {}, (Str8) {}, "velho",
                           nullptr, error);
    }
    if (ok && version >= 4) {
        ok = db_run_script(raw, arena, DB_MIGRATIONS[3], (Str8) {}, (Str8) {}, "velho", nullptr,
                           error);
    }
    ok = ok && db_exec(raw, arena, "COMMIT", "velho", error);
    ok = ok && str8_equal(test_rows_conn(raw, arena, "PRAGMA user_version"),
                          str8_fmt(arena, "%lld", (long long) version));
    sqlite3_close(raw);
    return ok;
}

// Os bancos do dono das versões 1 a 4, com dados em todas as tabelas, abertos pelo programa
// novo: as migrações pendentes rodam, nada do que havia muda (nem o esquema, nem as linhas), as
// notas nascem vazias e o exemplo entra. Depois, as quatro visões abrem numa conexão sem as funções
// do programa, como no sqlite3 dos agentes.
static void test_note_list_oracle(Db *db);

TEST(test_migration)
{
    Arena *arena = arena_create(0);
    for (i64 version = 1; version <= 4; version++) {
        Str8 path = test_temp_path(
            arena, str8_to_cstr(arena, str8_fmt(arena, "v%lld", (long long) version)));
        test_remove_db(arena, path);
        Str8 error = {};
        bool made = test_make_old(arena, path, version, &error);
        CHECK(made);
        if (!made) {
            fprintf(stderr, "    v%lld: %.*s\n", (long long) version, (int) error.len,
                    (const char *) error.data);
            continue;
        }
        sqlite3 *raw = nullptr;
        CHECK(sqlite3_open_v2(str8_to_cstr(arena, path), &raw, SQLITE_OPEN_READONLY, nullptr) ==
              SQLITE_OK);
        Str8 names = test_names(raw, arena);
        Str8 before = test_dump(raw, arena, names, version);
        sqlite3_close(raw);
        CHECK(before.len > (version == 1 ? 400u : 20000u));

        Db *db = test_open_at(arena, path, 17, &error);
        CHECK(db != nullptr);
        if (db == nullptr) {
            continue;
        }
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("17"));
        CHECK_STR8(test_dump(db->conn, arena, names, version), before);
        db_close(db);
        // As migrações de depois da 17 (o cargo nos dados) e o resto da conferência.
        db = db_open(arena, path, &error);
        CHECK(db != nullptr);
        if (db == nullptr) {
            continue;
        }
        CHECK_STR8(test_rows(db, arena,
                             "SELECT count(*) FROM sqlite_schema WHERE type = 'index' AND name IN "
                             "('material_busca','youtube_canal','nota_lista')"),
                   S8("3"));
        test_note_list_oracle(db);
        CHECK_STR8(test_rows(db, arena,
                             "SELECT group_concat(chave || ':' || nome || ':' || icone, ' ' "
                             "ORDER BY ordem) FROM nota_tipo"),
                   S8("base:Nota-base:book-open resumo:Resumo de revisão:list-check "
                      "dificuldade:Nota de dificuldade:triangle-exclamation "
                      "comparacao:Comparação:right-left legislacao:Legislação:gavel "
                      "simulado:Nota de simulado:clipboard-check "
                      "vespera:Revisão de véspera:hourglass-end"));
        CHECK_STR8(
            test_rows(db, arena,
                      "SELECT (SELECT count(*) FROM nota), (SELECT count(*) FROM nota_lote), "
                      "(SELECT count(*) FROM nota_revisao), (SELECT count(*) FROM v_nota), "
                      "(SELECT count(*) FROM v_cobertura_notas)"),
            version == 1 ? S8("0|0|0|0|0") : S8("0|0|0|0|164"));
        CHECK_STR8(
            test_rows(db, arena,
                      "SELECT (SELECT count(*) FROM questao), (SELECT count(*) FROM tentativa), "
                      "(SELECT count(*) FROM bateria), (SELECT count(*) FROM simulado), "
                      "(SELECT count(*) FROM observacao), (SELECT count(*) FROM questao_origem), "
                      "(SELECT count(*) FROM crono_bloco_material), "
                      "(SELECT count(*) FROM crono_bloco_bateria)"),
            S8("0|0|0|0|0|4|0|0"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
        // No v1, o edital real entra agora (o pequeno não tem cargo ativo; o real passa a ser).
        CHECK(version > 1 ||
              db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
        test_fs_example();
        CHECK_STR8(test_import_at(db, arena, TEST_EMBED(test_exemplo_data),
                                  "tests/dados/notas-exemplo.json", AGORA),
                   S8("6 0 0 0"));
        // O progresso de antes segue legível pelo programa novo.
        Db_Cargo cargo = {};
        CHECK(db_load_cargo(db, arena, &cargo, &error));
        CHECK_EQ_INT(cargo.done_count, 1);
        db_close(db);

        // Reaberto, não migra de novo; o sqlite3 de um agente abre as visões.
        db = db_open(arena, path, &error);
        CHECK(db != nullptr);
        if (db != nullptr) {
            CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
            db_close(db);
        }
        raw = nullptr;
        CHECK(sqlite3_open_v2(str8_to_cstr(arena, path), &raw, SQLITE_OPEN_READONLY, nullptr) ==
              SQLITE_OK);
        CHECK_STR8(test_rows_conn(raw, arena,
                                  "SELECT (SELECT count(*) FROM v_nota), "
                                  "(SELECT count(*) FROM v_nota_item), "
                                  "(SELECT count(*) FROM v_revisao_item WHERE notas > 0), "
                                  "(SELECT count(*) FROM v_cobertura_notas)"),
                   S8("6|10|21|151"));
        sqlite3_close(raw);
        test_remove_db(arena, path);
    }
    arena_destroy(arena);
}

// ---- Importação do exemplo ----------------------------------------------------------------------

// O Gemini escreve como ele mesmo (migração 56): o lote dele entra, com o autor guardado.
TEST(test_gemini_author)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_fs_base(arena);
    Str8 result =
        test_import(db, arena, test_base(arena, "json_set(?1, '$.lote.autor', 'gemini')"), AGORA);
    CHECK(!str8_starts_with(result, S8("falhou")));
    if (str8_starts_with(result, S8("falhou"))) {
        fprintf(stderr, "    %.*s\n", (int) result.len, (const char *) result.data);
    }
    db_close(db);
    arena_destroy(arena);
}

TEST(test_import_example)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 format = {};
    Str8 error = {};
    CHECK(db_json_format(db, arena, TEST_EMBED(test_exemplo_data), &format, &error));
    CHECK_STR8(format, S8("concurseiro-notas"));
    // Os arquivos citados, na ordem do arquivo: o .md de cada nota, depois as imagens dela.
    Db_NoteFile *files = nullptr;
    u32 count = 0;
    CHECK(db_note_files(db, arena, TEST_EMBED(test_exemplo_data), &files, &count, &error));
    Str8List paths = {};
    for (u32 i = 0; i < count; i++) {
        str8_list_push(arena, &paths,
                       str8_fmt(arena, "%s%.*s", files[i].image ? "img:" : "",
                                (int) files[i].path.len, (const char *) files[i].path.data));
    }
    CHECK_STR8(str8_list_join(arena, &paths, S8(" ")),
               S8("notas/lp-crase.md notas/lp-concordancia-verbal.md "
                  "notas/rl-regra-de-tres-porcentagem.md img:notas/rl-regra-de-tres-setas.png "
                  "notas/ce-modalidades-licitacao.md img:notas/ce-fases-licitacao.jpg"));

    test_fs_example();
    CHECK_STR8(test_import_at(db, arena, TEST_EMBED(test_exemplo_data),
                              "tests/dados/notas-exemplo.json", AGORA),
               S8("6 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), min(chave), min(autor), min(escrito_em), "
                         "min(importado_em) FROM nota_lote"),
               S8("1|notas-exemplo-2026-11-19|claude|2026-11-19 13:00:00|" AGORA));
    // Na ordem do edital (a matéria, o item principal), com o tipo, a versão e o tamanho.
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT chave, tipo, versao, itens, imagens, substr(grupo, 47) FROM v_nota "
                  "ORDER BY materia_ordem, grupo_pos"),
        S8("lp-concordancia-verbal|dificuldade|1|1|0|"
           "lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal\n"
           "lp-crase|base|1|1|0|lingua-portuguesa/concordancia-regencia-crase/crase\n"
           "rl-regra-de-tres-porcentagem|resumo|1|3|1|raciocinio-logico/aritmetica/"
           "regra-de-tres\n"
           "ce-principios-vespera|vespera|1|2|0|conhecimentos-especificos/"
           "administracao-publica\n"
           "ce-modalidades-licitacao|legislacao|1|2|1|conhecimentos-especificos/"
           "licitacoes-contratos/licitacao/modalidades\n"
           "ce-dispensa-inexigibilidade|comparacao|1|1|0|conhecimentos-especificos/"
           "licitacoes-contratos/contratacao-direta"));
    // O markdown do arquivo, sem as quebras de linha do fim; as imagens como vieram, com o tamanho
    // que o decodificador leu.
    Str8 crase =
        str8_cstr("SELECT markdown = rtrim(?1, char(10)) FROM nota WHERE chave = 'lp-crase'");
    CHECK_STR8(
        test_text_conn(db->conn, arena, str8_to_cstr(arena, crase), TEST_EMBED(test_md_crase)),
        S8("1"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT nota, nome, desde, ate, tipo, largura, altura, length(bytes) "
                  "FROM nota_imagem ORDER BY nome"),
        str8_fmt(arena,
                 "ce-modalidades-licitacao|ce-fases-licitacao.jpg|1||jpeg|800|270|%zu\n"
                 "rl-regra-de-tres-porcentagem|rl-regra-de-tres-setas.png|1||png|640|260|%zu",
                 sizeof(test_jpeg_fases), sizeof(test_png_setas)));
    // Reimportar o mesmo arquivo não muda nada, nem deixa rastro.
    Str8 before = test_snapshot(db, arena);
    CHECK_STR8(test_import_at(db, arena, TEST_EMBED(test_exemplo_data),
                              "tests/dados/notas-exemplo.json", "2026-11-19 15:00:00"),
               S8("0 0 6 0"));
    CHECK_STR8(test_snapshot(db, arena), before);
    // A marca de ordem de bytes do Windows é aceita no JSON e no .md.
    Str8 bom = str8_fmt(arena, "\xEF\xBB\xBF%.*s", (int) sizeof(test_md_crase),
                        (const char *) test_md_crase);
    test_files[0].data = bom;
    test_files[0].size = bom.len;
    CHECK_STR8(test_import_at(db, arena,
                              str8_fmt(arena, "\xEF\xBB\xBF%.*s", (int) sizeof(test_exemplo_data),
                                       (const char *) test_exemplo_data),
                              "tests/dados/notas-exemplo.json", "2026-11-19 15:00:00"),
               S8("0 0 6 0"));
    db_close(db);
    arena_destroy(arena);
}

// v_nota.json devolve cada nota no formato do arquivo, com cada imagem num arquivo de mesmo nome:
// gravadas as imagens, importar o que ela devolve dá "igual".
TEST(test_roundtrip)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_fs_example();
    CHECK_STR8(test_import_at(db, arena, TEST_EMBED(test_exemplo_data),
                              "tests/dados/notas-exemplo.json", AGORA),
               S8("6 0 0 0"));
    Str8 json = test_rows(db, arena,
                          "SELECT json_object('formato', 'concurseiro-notas', 'versao', 1, "
                          "'lote', json_object('chave', 'volta', 'autor', 'codex', "
                          "'escrito_em', '2026-11-19 14:30:00'), "
                          "'notas', json((SELECT json_group_array(json(json)) FROM v_nota)))");
    test_fs_reset();
    test_fs_add("volta/rl-regra-de-tres-setas.png", TEST_EMBED(test_png_setas));
    test_fs_add("volta/ce-fases-licitacao.jpg", TEST_EMBED(test_jpeg_fases));
    Str8 before = test_snapshot(db, arena);
    CHECK_STR8(test_import_at(db, arena, json, "volta/notas.json", "2026-11-19 15:00:00"),
               S8("0 0 6 0"));
    CHECK_STR8(test_snapshot(db, arena), before);
    db_close(db);
    arena_destroy(arena);
}

// ---- Mensagens ---------------------------------------------------------------------------------

// Cada recusa: o caminho, o motivo e nada gravado. A primeira falha na ordem do arquivo.
TEST(test_messages)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_fs_base(arena);
    static const struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"'[1]'", "o arquivo precisa ser um objeto JSON ({ ... })"},
        {"json_set(?1, '$.formato', 'concurseiro-materiais')",
         "formato: precisa ser \"concurseiro-notas\""},
        {"json_set(?1, '$.versao', 2)",
         "versao: a versão 2 não é lida por este programa (ele lê a versão 1)"},
        {"json_remove(?1, '$.lote')", "lote: campo obrigatório ausente"},
        {"json_set(?1, '$.lote.autor', 'gpt')",
         "lote.autor: \"gpt\" não é um autor conhecido (use claude, codex, gemini ou dono)"},
        {"json_set(?1, '$.lote.escrito_em', '2026-11-19')",
         "lote.escrito_em: \"2026-11-19\" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)"},
        {"json_set(?1, '$.lote.escrito_em', '2027-01-01 00:00:00')",
         "lote.escrito_em: \"2027-01-01 00:00:00\" vem depois da importação (" AGORA
         "): escrito_em é quando você leu o banco para escrever o arquivo"},
        {"json_set(?1, '$.x', 1)", "x: campo desconhecido"},
        {"json_remove(?1, '$.notas')",
         "notas: campo obrigatório ausente (ou \"apagar\", para só apagar notas)"},
        {"json_set(?1, '$.notas', json('[]'))", "notas: a lista está vazia"},
        {"json_set(?1, '$.notas', json('[]'), '$.apagar', json('[]'))",
         "notas: a lista está vazia"},
        {"json_set(?1, '$.notas', json((WITH RECURSIVE n (k) AS (SELECT 1 UNION ALL SELECT k + 1 "
         "FROM n WHERE k < 101) SELECT json_group_array(json('{}')) FROM n)))",
         "notas: a lista tem 101 elementos (máximo 100)"},
        {"json_set(?1, '$.notas[0]', 1)", "notas[0]: precisa ser um objeto ({ ... })"},
        {"json_set(?1, '$.notas[0].chave', 'LP_Crase')",
         "notas[0].chave: \"LP_Crase\" não é uma chave válida (use a-z, 0-9 e hífen)"},
        {"json_set(?1, '$.notas[0].chave', printf('%.65c', 'a'))",
         "notas[0].chave: a chave tem 65 caracteres (máximo 64)"},
        {"json_set(?1, '$.notas[0].tipo', 'aula')",
         "notas[0].tipo: \"aula\" não é um tipo de nota (use base, resumo, dificuldade, "
         "comparacao, legislacao, simulado, vespera)"},
        {"json_set(?1, '$.notas[0].titulo', NULL)", "notas[0].titulo: campo obrigatório ausente"},
        {"json_set(?1, '$.notas[0].titulo', '')", "notas[0].titulo: o texto está vazio"},
        {"json_set(?1, '$.notas[0].titulo', printf('%.121c', 'a'))",
         "notas[0].titulo: o texto tem 121 caracteres (máximo 120)"},
        {"json_set(?1, '$.notas[0].titulo', 'A' || char(10) || 'B')",
         "notas[0].titulo: o texto tem caractere de controle (quebra de linha, tabulação...)"},
        {"json_set(?1, '$.notas[0].titulo', ' Teste')",
         "notas[0].titulo: o texto tem espaço sobrando no início ou no fim"},
        {"replace(?1, '\"titulo\":', '\"titulo\":\"A\",\"titulo\":')",
         "notas[0].titulo: o campo aparece mais de uma vez"},
        {"json_set(?1, '$.notas[0].url', 'x')", "notas[0].url: campo desconhecido"},
        {"json_set(?1, '$.notas[0].itens', json('[]'))", "notas[0].itens: a lista está vazia"},
        {"json_set(?1, '$.notas[0].itens', 'x')",
         "notas[0].itens: precisa ser uma lista ([ ... ])"},
        {"json_set(?1, '$.notas[0].itens', json((WITH RECURSIVE n (k) AS (SELECT 1 UNION ALL "
         "SELECT k + 1 FROM n WHERE k < 31) SELECT json_group_array(json_object('item', "
         "'" CRASE "')) FROM n)))",
         "notas[0].itens: a lista tem 31 elementos (máximo 30)"},
        {"json_set(?1, '$.notas[0].itens[0]', '" CRASE "')",
         "notas[0].itens[0]: precisa ser um objeto ({ ... })"},
        {"json_remove(?1, '$.notas[0].itens[0].item')",
         "notas[0].itens[0].item: campo obrigatório ausente"},
        {"json_set(?1, '$.notas[0].itens[0].item', 'lingua-portuguesa/crase')",
         "notas[0].itens[0].item: \"lingua-portuguesa/crase\" não é chave de item de edital "
         "importado (use a chave completa: edital/cargo/matéria/...)"},
        {"json_set(?1, '$.notas[0].itens[0].principal', 'sim')",
         "notas[0].itens[0].principal: precisa ser true ou false"},
        {"json_set(?1, '$.notas[0].itens[0].principal', json('false'))",
         "notas[0].itens: nenhum item é principal: marque um com \"principal\": true (o lugar da "
         "nota na lista)"},
        {"json_set(?1, '$.notas[0].itens[1]', json_object('item', '" CONC "/verbal'))",
         "notas[0].itens: nenhum item é principal: marque um com \"principal\": true (o lugar da "
         "nota na lista)"},
        {"json_set(?1, '$.notas[0].itens', json('[{\"item\": \"" CRASE "\", \"principal\": true}, "
         "{\"item\": \"" CONC "/verbal\", \"principal\": true}]'))",
         "notas[0].itens[1].principal: a nota já tem um item principal (notas[0].itens[0])"},
        {"json_set(?1, '$.notas[0].itens[1]', json_object('item', '" CRASE "'))",
         "notas[0].itens[1].item: \"" CRASE "\" repete notas[0].itens[0]"},
        {"json_remove(?1, '$.notas[0].markdown')",
         "notas[0].markdown: campo obrigatório ausente (ou \"arquivo\", com o caminho do .md)"},
        {"json_set(?1, '$.notas[0].arquivo', 'x.md')",
         "notas[0].arquivo: a nota tem markdown e arquivo; o texto vem de um dos dois"},
        {"json_set(?1, '$.notas[0].markdown', 3)", "notas[0].markdown: precisa ser um texto"},
        {"json_set(?1, '$.notas[0].markdown', char(10, 32, 10))",
         "notas[0].markdown: o texto está vazio"},
        {"json_set(?1, '$.notas[0].markdown', 'a' || char(13, 10) || 'b')",
         "notas[0].markdown: o texto tem CR (o fim de linha do Windows); use só LF"},
        {"json_set(?1, '$.notas[0].markdown', 'a' || char(7) || 'b')",
         "notas[0].markdown: o texto tem caractere de controle (só a quebra de linha e a "
         "tabulação são aceitas)"},
        {"replace(?1, '# Teste', '# \\ud800')",
         "notas[0].markdown: o texto tem um \\u sem par (metade de um caractere UTF-16)"},
        {"json_set(?1, '$.notas[0].markdown', printf('%.500001c', 'a'))",
         "notas[0].markdown: o texto tem 500001 caracteres (máximo 500000)"},
        {"json_set(json_remove(?1, '$.notas[0].markdown'), '$.notas[0].arquivo', '../x.md')",
         "notas[0].arquivo: " DB_NOTE_PATH_SHAPE},
        {"json_set(json_remove(?1, '$.notas[0].markdown'), '$.notas[0].arquivo', 'x.txt')",
         "notas[0].arquivo: " DB_NOTE_PATH_MARKDOWN},
        {"json_set(json_remove(?1, '$.notas[0].markdown'), '$.notas[0].arquivo', 'nao.md')",
         "notas[0].arquivo: \"nao.md\": o arquivo não foi encontrado"},
        {"json_set(?1, '$.notas[0].imagens', 'x')",
         "notas[0].imagens: precisa ser uma lista ([ ... ])"},
        {"json_set(?1, '$.notas[0].imagens', json((WITH RECURSIVE n (k) AS (SELECT 1 UNION ALL "
         "SELECT k + 1 FROM n WHERE k < 21) SELECT json_group_array(json('{}')) FROM n)))",
         "notas[0].imagens: a lista tem 21 elementos (máximo 20)"},
        {"json_set(?1, '$.notas[0].imagens[0].nome', 'Ponto.PNG')",
         "notas[0].imagens[0].nome: \"Ponto.PNG\" não é um nome de imagem válido (use a-z, 0-9 "
         "e hífen, até 64, e .png, .jpg ou .jpeg no fim: \"regra-de-tres.png\")"},
        {"json_set(?1, '$.notas[0].imagens[0].nome', 'ponto.gif')",
         "notas[0].imagens[0].nome: \"ponto.gif\" não é um nome de imagem válido (use a-z, 0-9 "
         "e hífen, até 64, e .png, .jpg ou .jpeg no fim: \"regra-de-tres.png\")"},
        {"json_remove(?1, '$.notas[0].imagens[0].arquivo')",
         "notas[0].imagens[0].arquivo: campo obrigatório ausente"},
        {"json_set(?1, '$.notas[0].imagens[1]', json_object('nome', 'ponto.png', 'arquivo', "
         "'img/ponto.png'))",
         "notas[0].imagens[1].nome: \"ponto.png\" repete o nome de notas[0].imagens[0]"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/ponto.svg')",
         "notas[0].imagens[0].arquivo: " DB_NOTE_PATH_IMAGE},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/nao.png')",
         "notas[0].imagens[0].arquivo: \"img/nao.png\": o arquivo não foi encontrado"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/texto.png')",
         "notas[0].imagens[0].arquivo: \"img/texto.png\": a imagem não decodifica: o arquivo não "
         "é uma imagem PNG nem JPEG"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/foto.png')",
         "notas[0].imagens[0].arquivo: \"img/foto.png\" é uma imagem JPEG, e o nome "
         "\"ponto.png\" diz outro tipo (use .jpg ou .jpeg)"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/largo.png')",
         "notas[0].imagens[0].arquivo: \"img/largo.png\": a imagem tem 4097 × 1 px (máximo 4096 em "
         "cada lado)"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/grande.png')",
         "notas[0].imagens[0].arquivo: \"img/grande.png\": o arquivo passa de 2 MiB, o limite de "
         "um "
         "arquivo citado"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/con.png')",
         "notas[0].imagens[0].arquivo: " DB_NOTE_PATH_RESERVED},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/fifo.png')",
         "notas[0].imagens[0].arquivo: \"img/fifo.png\": " FILE_ERROR_NOT_REGULAR},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/pasta.png')",
         "notas[0].imagens[0].arquivo: \"img/pasta.png\": o caminho é de uma pasta, não de um "
         "arquivo"},
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/cresceu.png')",
         "notas[0].imagens[0].arquivo: \"img/cresceu.png\": o arquivo mudou enquanto era lido; "
         "importe de novo"},
        // O cabeçalho anuncia 16384 × 4096 e o resto não é PNG: recusada pelo tamanho, sem
        // decodificar (decodificando, seria "não decodifica").
        {"json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/bomba.png')",
         "notas[0].imagens[0].arquivo: \"img/bomba.png\": a imagem tem 16384 × 4096 px (máximo "
         "4096 em cada lado)"},
        {"json_set(?1, '$.notas[0].imagens', json('[{\"nome\": \"a.png\", \"arquivo\": "
         "\"img/ruido.png\"}, {\"nome\": \"b.png\", \"arquivo\": \"img/ruido.png\"}, "
         "{\"nome\": \"c.png\", \"arquivo\": \"img/ruido.png\"}, {\"nome\": \"d.png\", "
         "\"arquivo\": \"img/ruido.png\"}, {\"nome\": \"e.png\", \"arquivo\": "
         "\"img/ruido.png\"}]'))",
         "notas[0].imagens: as imagens somam 9,2 MiB (máximo 8 MiB por nota)"},
        {"json_set(?1, '$.notas[0].markdown', '# Teste' || char(10, 10) || '![Um ponto](ponto.png)'"
         " || char(10) || 'E ![outra](outra.png).')",
         "notas[0].markdown: a imagem \"outra.png\" (linha 4) não veio em \"imagens\": a nota "
         "mostra só as imagens que vêm com ela"},
        {"json_set(?1, '$.notas[0].markdown', '![remota](https://exemplo.com/a.png) "
         "![Um ponto](ponto.png)')",
         "notas[0].markdown: a imagem \"https://exemplo.com/a.png\" (linha 1) não veio em "
         "\"imagens\": a nota mostra só as imagens que vêm com ela"},
        {"json_set(?1, '$.notas[0].markdown', '`![Um ponto](ponto.png)`')",
         "notas[0].imagens[0].nome: \"ponto.png\" não aparece no markdown (mostre-a com "
         "![legenda](ponto.png))"},
        {"json_set(?1, '$.notas[1]', json_extract(?1, '$.notas[0]'))",
         "notas[1].chave: \"teste\" repete a chave de notas[0]"},
        {"json_set(?1, '$.apagar', 'x')", "apagar: precisa ser uma lista ([ ... ])"},
        {"json_set(?1, '$.apagar', json('[1]'))",
         "apagar[0]: precisa ser um texto (a chave de uma nota)"},
        {"json_set(?1, '$.apagar', json('[\"X\"]'))",
         "apagar[0]: \"X\" não é uma chave válida (use a-z, 0-9 e hífen)"},
        {"json_set(?1, '$.apagar', json('[\"a\", \"a\"]'))", "apagar[1]: \"a\" repete apagar[0]"},
        {"json_set(?1, '$.apagar', json('[\"teste\"]'))",
         "apagar[0]: \"teste\" também está em notas[0]: uma nota do arquivo é escrita ou apagada"},
    };
    // Os arquivos que os casos citam (ao lado de dir/notas.json).
    test_fs_add("dir/img/texto.png", S8("não é imagem"));
    test_fs_add("dir/img/foto.png", TEST_EMBED(test_jpeg_fases));
    test_fs_add("dir/img/largo.png", test_png(arena, 4097, 1, 0));
    Str8 big = str8_fmt(arena, "\x89PNG\r\n\x1A\n%*s", (int) DB_NOTE_FILE_MAX, "");
    test_fs_add("dir/img/grande.png", big);
    Str8 noise = test_png(arena, 780, 780, 7);
    CHECK(noise.len > MB(1) + KB(800) && noise.len < DB_NOTE_FILE_MAX);
    test_fs_add("dir/img/ruido.png", noise);
    test_fs_add_special("dir/img/fifo.png", (Str8) {}, 0, FILE_ERROR_NOT_REGULAR);
    test_fs_add_special("dir/img/pasta.png", (Str8) {}, 0,
                        "o caminho é de uma pasta, não de um arquivo");
    Str8 ponto_png = test_png(arena, 2, 2, 0);
    test_fs_add_special("dir/img/cresceu.png", ponto_png, ponto_png.len - 1, nullptr);
    u8 *bomb = PUSH_ARRAY(arena, u8, 64);
    memcpy(bomb, ponto_png.data, 33); // a assinatura e o IHDR (com o CRC de 2 × 2)
    bomb[16] = 0x00, bomb[17] = 0x00, bomb[18] = 0x40, bomb[19] = 0x00; // 16384
    bomb[20] = 0x00, bomb[21] = 0x00, bomb[22] = 0x10, bomb[23] = 0x00; // 4096
    test_fs_add("dir/img/bomba.png", str8(bomb, 64));
    // Várias falhas num arquivo: todas no relatório, na ordem do arquivo.
    Str8 several = test_base(arena, "json_set(?1, '$.notas[0].titulo', '', '$.notas[0].tipo', "
                                    "'aula', '$.lote.autor', 'gpt')");
    test_refused(
        db, arena, several, AGORA,
        "lote.autor: \"gpt\" não é um autor conhecido (use claude, codex, gemini ou dono)");
    Db_ImportReport several_report = db_last_import_report(db);
    CHECK_EQ_INT(several_report.failure_count, 3);
    if (several_report.failure_count == 3) {
        CHECK_STR8(several_report.failures[1].path, S8("notas[0].tipo"));
        CHECK_STR8(several_report.failures[1].code, S8("valor"));
        CHECK_STR8(several_report.failures[2].path, S8("notas[0].titulo"));
        CHECK_STR8(several_report.failures[2].code, S8("vazio"));
    }
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 json = test_base(arena, cases[i].edit);
        u64 failures = (u64) test_failure_count;
        test_refused(db, arena, json, AGORA, cases[i].expected);
        if ((u64) test_failure_count != failures) {
            fprintf(stderr, "    caso %u: %s\n", i, cases[i].edit);
        }
    }
    // O que passa do limite (pelo tamanho que o sistema dá) não chega a ser lido, e cada leitura
    // reserva só o tamanho do arquivo.
    CHECK(test_reads_sized);
    u32 reads = test_reads;
    test_refused(
        db, arena,
        test_base(arena, "json_set(?1, '$.notas[0].imagens[0].arquivo', 'img/grande.png')"), AGORA,
        "notas[0].imagens[0].arquivo: \"img/grande.png\": o arquivo passa de 2 MiB, "
        "o limite de um arquivo citado");
    CHECK_EQ_INT(test_reads, reads);

    // Antes do SQL, a conferência de sempre e o instante da importação.
    Str8 error = {};
    CHECK(
        !db_import_notas(db, arena, S8("{\"formato\": }"), nullptr, 0, S8(AGORA), nullptr, &error));
    CHECK_CONTAINS(error, "JSON inválido na linha 1, coluna");
    CHECK(!db_import_notas(db, arena, test_base(arena, nullptr), nullptr, 0, S8("2026-11-19"),
                           nullptr, &error));
    CHECK_CONTAINS(error, "o instante da importação \"2026-11-19\" não é uma data e hora");
    // Uma imagem que quem importa não leu (a lista vazia) é acusada, não aceita.
    CHECK(!db_import_notas(db, arena, test_base(arena, nullptr), nullptr, 0, S8(AGORA), nullptr,
                           &error));
    CHECK_STR8(error, S8("notas[0].imagens[0].arquivo: \"img/ponto.png\": o arquivo não foi lido "
                         "(quem importa lê os arquivos que o JSON cita)"));
    // Uma imagem corrompida: a mensagem do decodificador vem depois do caminho.
    Str8 ponto = test_png(arena, 2, 2, 0);
    Str8 broken = str8_copy(arena, ponto);
    ((u8 *) broken.data)[broken.len - 20] ^= 0xFFu;
    test_fs_add("dir/img/quebrada.png", broken);
    Str8 before = test_snapshot(db, arena);
    Str8 got = test_import(db, arena,
                           test_base(arena, "json_set(?1, '$.notas[0].imagens[0].arquivo', "
                                            "'img/quebrada.png')"),
                           AGORA);
    CHECK_CONTAINS(got, "falhou: notas[0].imagens[0].arquivo: \"img/quebrada.png\": a imagem não "
                        "decodifica: ");
    CHECK_STR8(test_snapshot(db, arena), before);

    // O texto num arquivo .md: as mesmas regras, com o arquivo na mensagem.
    test_fs_add("dir/notas/utf.md", S8("ok\n\xC3("));
    test_fs_add("dir/notas/nulo.md", str8((const u8 *) "a\0b", 3));
    test_fs_add("dir/notas/cr.md", S8("# A\r![Um ponto](ponto.png)\n")); // o CR sozinho
    test_fs_add("dir/notas/outra.md", S8("# A\n![Um ponto](ponto.png) ![x](y.png)\n"));
    static const struct {
        const char *path;
        const char *expected;
    } files[] = {
        {"notas/utf.md",
         "notas[0].arquivo: \"notas/utf.md\": o arquivo não está em UTF-8 (linha 2)"},
        {"notas/nulo.md",
         "notas[0].arquivo: \"notas/nulo.md\": o arquivo tem um byte nulo na linha 1"},
        {"notas/cr.md", "notas[0].arquivo: \"notas/cr.md\": o texto tem CR (o fim de linha do "
                        "Windows); use só LF"},
        {"notas/outra.md",
         "notas[0].arquivo: \"notas/outra.md\": a imagem \"y.png\" (linha 2) não veio em "
         "\"imagens\": a nota mostra só as imagens que vêm com ela"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(files); i++) {
        Str8 json = test_base(arena, str8_to_cstr(arena, str8_fmt(arena,
                                                                  "json_set(json_remove(?1, "
                                                                  "'$.notas[0].markdown'), "
                                                                  "'$.notas[0].arquivo', '%s')",
                                                                  files[i].path)));
        test_refused(db, arena, json, AGORA, files[i].expected);
    }
    // 500 000 caracteres passam; as quebras de linha e os espaços do fim não contam nem ficam.
    Str8 longest = test_base(arena, "json_set(?1, '$.notas[0].markdown', '![Um ponto](ponto.png)' "
                                    "|| printf('%.499978c', 'a') || char(10, 32, 10, 9))");
    CHECK_STR8(test_import(db, arena, longest, AGORA), S8("1 0 0 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT length(markdown), substr(markdown, -1) FROM nota"),
               S8("500000|a"));
    // O .md gravado no Windows (CRLF) e com os acentos decompostos (NFD) chega como LF e a letra
    // pronta (import_text).
    test_fs_add("dir/notas/windows.md", S8("# Ac\xCC\xA7"
                                           "a\xCC\x83o\r\n\r\n![Um ponto](ponto.png)\r\n"));
    Str8 windows = test_base(arena, "json_set(json_remove(?1, '$.notas[0].markdown'), "
                                    "'$.notas[0].arquivo', 'notas/windows.md', "
                                    "'$.lote.escrito_em', '2026-11-19 14:30:00')");
    CHECK_STR8(test_import(db, arena, windows, "2026-11-19 15:00:00"), S8("0 1 0 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT markdown FROM nota"),
               S8("# Ação\n\n![Um ponto](ponto.png)"));
    db_close(db);
    arena_destroy(arena);
}

// O JSON com os acentos decompostos (NFD), crus ou em escape (o json.dumps do Python), chega ao
// banco com a letra pronta (import_json); o acento depois de um escape ("\n") fica.
TEST(test_decomposed_json)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json =
        test_base(arena, "json_set(json_remove(?1, '$.notas[0].imagens'), "
                         "'$.notas[0].titulo', 'Licitac' || char(0x327, 0x61, 0x303) || 'o', "
                         "'$.notas[0].markdown', 'MARCA')");
    u64 at = str8_find(json, S8("MARCA"), 0);
    CHECK(at < json.len);
    json = str8_fmt(arena, "%.*sAte\\u0301 A\\u0303 \\n\\u0301 \\\\u0301%.*s", (int) at,
                    (const char *) json.data, (int) (json.len - at - 5),
                    (const char *) json.data + at + 5);
    Str8 summary = {};
    Str8 error = {};
    CHECK(import_json(db, arena, json, S8(TEST_PATH), S8(AGORA), &summary, &error));
    CHECK_STR8(error, S8(""));
    CHECK_STR8(test_rows(db, arena, "SELECT titulo, markdown FROM nota"),
               S8("Licitação|Até Ã \n\xCC\x81 \\u0301"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Versões, lápide e arquivo velho ----------------------------------------------------------

// Os arquivos citados somam até 64 MiB: o tamanho de cada um é conferido antes de lê-lo, e o que
// não cabe no que falta nem é lido (antes, 600 imagens citadas ocupavam 1,7 GB só para a importação
// ser recusada). 32 notas de 2 MiB (o texto e quebras de linha no fim, que não contam) cabem
// exatas; a 33ª passa.
TEST(test_file_limits)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    u8 *big = PUSH_ARRAY_NO_ZERO(arena, u8, DB_NOTE_FILE_MAX);
    memset(big, '\n', DB_NOTE_FILE_MAX);
    Str8 head = S8("# T\n\nTexto.");
    memcpy(big, head.data, head.len);
    test_big_file = str8(big, DB_NOTE_FILE_MAX);
    Str8List notes = {0};
    u32 count = (u32) (DB_NOTE_IMPORT_FILE_MAX / DB_NOTE_FILE_MAX) + 1;
    for (u32 i = 0; i < count; i++) {
        str8_list_push(arena, &notes,
                       str8_fmt(arena,
                                "{'chave':'n%u','tipo':'base','titulo':'N','itens':[{'item':'" CRASE
                                "'}],'arquivo':'grande/n%u.md'}",
                                i, i));
    }
    Str8 list = str8_list_join(arena, &notes, S8(","));
    Str8 json = test_json(
        arena, str8_to_cstr(arena, str8_fmt(arena,
                                            "{'formato':'concurseiro-notas','versao':1,'lote':{"
                                            "'chave':'grande','autor':'claude','escrito_em':'2026-"
                                            "11-19 13:00:00'},'notas':[%.*s]}",
                                            (int) list.len, (const char *) list.data)));
    test_fs_reset();
    test_refused(db, arena, json, AGORA,
                 str8_to_cstr(arena, str8_fmt(arena,
                                              "notas[%u].arquivo: \"grande/n%u.md\": os arquivos "
                                              "citados passam de 64 MiB; divida a importação em "
                                              "mais arquivos",
                                              count - 1, count - 1)));
    CHECK_EQ_INT(test_reads, count - 1);
    CHECK(test_reads_sized);
    test_big_file = (Str8) {};
    db_close(db);
    arena_destroy(arena);
}

// Um link simbólico não leva para fora da pasta do JSON (a regra dos caminhos impede sair pelo
// nome); dentro dela, vale se cada componente citado tem o nome exato da entrada no disco. Com
// arquivos de verdade, numa pasta temporária.
TEST(test_outside_folder)
{
#ifndef _WIN32
    Arena *arena = arena_create(0);
    Str8 base = test_temp_path(arena, "links");
    const char *root = str8_to_cstr(arena, base);
    const char *dir = str8_to_cstr(arena, str8_fmt(arena, "%s/", root));
    const char *notes = str8_to_cstr(arena, str8_fmt(arena, "%s/notas", root));
    const char *outside = str8_to_cstr(arena, str8_fmt(arena, "%s-fora.md", root));
    const char *inside = str8_to_cstr(arena, str8_fmt(arena, "%s/notas/dentro.md", root));
    const char *link_out = str8_to_cstr(arena, str8_fmt(arena, "%s/notas/fora.md", root));
    const char *link_in = str8_to_cstr(arena, str8_fmt(arena, "%s/notas/link.md", root));
    const char *link_dir = str8_to_cstr(arena, str8_fmt(arena, "%s/fora", root));
    const char *through = str8_to_cstr(arena, str8_fmt(arena, "%s/fora/x.md", root));
    const char *missing = str8_to_cstr(arena, str8_fmt(arena, "%s/notas/nao.md", root));
    const char *outside_dir = str8_to_cstr(arena, str8_fmt(arena, "%s-pasta", root));
    const char *outside_dir_file = str8_to_cstr(arena, str8_fmt(arena, "%s-pasta/x.md", root));
    const char *upper = str8_to_cstr(arena, str8_fmt(arena, "%s/notas/Caixa.md", root));
    const char *alias = str8_to_cstr(arena, str8_fmt(arena, "%s/atalho", root));
    const char *lower = str8_to_cstr(arena, str8_fmt(arena, "%s/notas/caixa.md", root));
    bool made = mkdir(root, 0700) == 0 && mkdir(notes, 0700) == 0 && mkdir(outside_dir, 0700) == 0;
    FILE *files[] = {fopen(outside, "wb"), fopen(inside, "wb"), fopen(outside_dir_file, "wb"),
                     fopen(upper, "wb")};
    for (u32 i = 0; i < ARRAY_COUNT(files); i++) {
        made = made && files[i] != nullptr;
        if (files[i] != nullptr) {
            fclose(files[i]);
        }
    }
    // caixa.md leva a Caixa.md: no Windows, os dois nomes são o mesmo arquivo.
    made = made && symlink(outside, link_out) == 0 && symlink("dentro.md", link_in) == 0 &&
           symlink(outside_dir, link_dir) == 0 && symlink("Caixa.md", lower) == 0 &&
           symlink("notas", alias) == 0;
    CHECK(made);
    if (made) {
        Str8 message = S8("o caminho passa por um link simbólico que sai da pasta do arquivo "
                          "JSON; copie o arquivo para dentro dela");
        Str8 folder = {};
        Str8 error = {};
        CHECK(file_real_path(arena, str8_cstr(dir), &folder, &error));
        CHECK_STR8(import_path_problem(arena, folder, S8("notas/fora.md"), link_out), message);
        CHECK_STR8(import_path_problem(arena, folder, S8("fora/x.md"), through), message);
        CHECK_STR8(import_path_problem(arena, folder, S8("notas/dentro.md"), inside), S8(""));
        CHECK_STR8(import_path_problem(arena, folder, S8("notas/link.md"), link_in), S8(""));
        CHECK_STR8(import_path_problem(arena, folder, S8("notas/nao.md"), missing), S8(""));
        CHECK_STR8(import_path_problem(arena, folder, S8("notas/caixa.md"), lower), S8(""));
        const char *wrong = str8_to_cstr(arena, str8_fmt(arena, "%s/atalho/dentro.MD", root));
        CHECK_STR8(
            import_path_problem(arena, folder, S8("atalho/dentro.MD"), wrong),
            S8("no disco o nome é \"atalho/dentro.md\": as maiúsculas e as minúsculas contam "
               "(o Linux não acha um pelo outro); escreva o nome como está gravado"));
        const char *right = str8_to_cstr(arena, str8_fmt(arena, "%s/atalho/dentro.md", root));
        CHECK_STR8(import_path_problem(arena, folder, S8("atalho/dentro.md"), right), S8(""));
    }
    const char *removed[] = {alias,   lower,    upper,       link_dir,
                             link_in, link_out, inside,      outside_dir_file,
                             outside, notes,    outside_dir, root};
    for (u32 i = 0; i < ARRAY_COUNT(removed); i++) {
        (void) remove(removed[i]);
    }
    arena_destroy(arena);
#endif
}

// As palavras do resumo: a mesma regra do tempo de leitura (sequências com letra ou algarismo).
TEST(test_words)
{
    CHECK_EQ_INT(db_note_count_words(S8("")), 0);
    CHECK_EQ_INT(db_note_count_words(S8("## Título\n\n- um | dois\n\n$$x^2$$ --- **três** ·")), 5);
    CHECK_EQ_INT(db_note_count_words(S8("ação é\tà  vista")), 4);
    CHECK_EQ_INT(db_note_count_words(S8("Dispensa × inexigibilidade — “sim” … 2ª")), 4);
}

TEST(test_versions)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_fs_base(arena);
    test_fs_add("dir/img/ponto-azul.png", test_png(arena, 3, 2, 0));
    Str8 base = test_base(arena, nullptr);
    CHECK_STR8(test_import(db, arena, base, AGORA), S8("1 0 0 0"));
    CHECK_STR8(test_import(db, arena, base, "2026-11-19 14:10:00"), S8("0 0 1 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM nota_lote"), S8("1"));

    // O texto muda: versão 2, e a 1 vai inteira para o histórico; a imagem igual segue valendo.
    Str8 v2 = test_edit(arena, base,
                        "json_set(?1, '$.lote.escrito_em', '2026-11-19 14:30:00', "
                        "'$.notas[0].titulo', 'Teste 2', '$.notas[0].itens', "
                        "json('[{\"item\": \"" CONC "/verbal\"}, {\"item\": \"" CRASE "\", "
                        "\"principal\": true}]'))");
    CHECK_STR8(test_import(db, arena, v2, "2026-11-19 15:00:00"), S8("0 1 0 0"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT versao, titulo, criado_em, alterado_em, autor FROM nota"),
        S8("2|Teste 2|" AGORA "|2026-11-19 15:00:00|claude"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT nota, versao, tipo, titulo, itens, autor, lote, alterado_em, "
                         "markdown = (SELECT markdown FROM nota) FROM nota_versao"),
               S8("teste|1|base|Teste|[{\"item\":\"" CRASE "\",\"principal\":true}]|claude|1|" AGORA
                  "|1"));
    CHECK_STR8(test_rows(db, arena, "SELECT item, ordem, principal FROM nota_item ORDER BY ordem"),
               S8(CONC "/verbal|0|0\n" CRASE "|1|1"));
    CHECK_STR8(test_rows(db, arena, "SELECT nome, desde, ate FROM nota_imagem"),
               S8("ponto.png|1|"));

    // A imagem muda (outros bytes): a antiga vale até a 2, a nova desde a 3.
    Str8 v3 = test_edit(arena, v2,
                        "json_set(?1, '$.lote.escrito_em', '2026-11-19 15:30:00', "
                        "'$.notas[0].imagens[0].arquivo', 'img/ponto-azul.png')");
    CHECK_STR8(test_import(db, arena, v3, "2026-11-19 16:00:00"), S8("0 1 0 0"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT nome, desde, ate, largura FROM nota_imagem ORDER BY desde"),
        S8("ponto.png|1|2|2\nponto.png|3||3"));
    // A imagem sai (e a referência a ela): vale até a 3; o markdown e os itens das versões ficam.
    Str8 v4 = test_edit(arena, v3,
                        "json_remove(json_set(?1, '$.lote.escrito_em', '2026-11-19 16:30:00', "
                        "'$.notas[0].markdown', '# Teste' || char(10, 10) || 'Sem imagem.'), "
                        "'$.notas[0].imagens')");
    CHECK_STR8(test_import(db, arena, v4, "2026-11-19 17:00:00"), S8("0 1 0 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT nome, desde, ate FROM nota_imagem ORDER BY desde"),
               S8("ponto.png|1|2\nponto.png|3|3"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(versao || ':' || titulo || ':' || "
                         "(markdown GLOB '*ponto.png*'), ' ' ORDER BY versao) FROM nota_versao"),
               S8("1:Teste:1 2:Teste 2:1 3:Teste 2:1"));
    CHECK_STR8(test_rows(db, arena, "SELECT versao, imagens FROM v_nota"), S8("4|0"));

    // Arquivo velho: escrito antes da mudança das 17:00, não muda a nota.
    Str8 old = test_edit(arena, v4, "json_set(?1, '$.notas[0].titulo', 'Velho')");
    test_refused(db, arena, old, "2026-11-19 17:30:00",
                 "notas[0]: a nota \"teste\" mudou depois que este arquivo foi escrito "
                 "(2026-11-19 16:30:00): claude importou \"teste\" em 2026-11-19 17:00:00; leia a "
                 "nota de novo (v_nota) e refaça o arquivo");
    // ...mas "igual" passa.
    CHECK_STR8(test_import(db, arena, v4, "2026-11-19 17:30:00"), S8("0 0 1 0"));

    // Apagar: a lápide; a nota sai das visões, e o conteúdo, as versões e os itens ficam.
    Str8 erase = test_json(arena, "{'formato':'concurseiro-notas','versao':1,"
                                  "'lote':{'chave':'limpeza','autor':'codex','escrito_em':"
                                  "'2026-11-19 17:40:00'},'apagar':['teste','nunca-existiu']}");
    CHECK_STR8(test_import(db, arena, erase, "2026-11-19 18:00:00"), S8("0 0 0 1"));
    CHECK_STR8(test_report_outcome(db, "nota", "teste"), S8("apagado"));
    CHECK_STR8(test_report_outcome(db, "nota", "nunca-existiu"), S8("ausente"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT excluido_em, (SELECT chave FROM nota_lote WHERE id = excluido_lote), "
                  "(SELECT count(*) FROM nota_item), (SELECT count(*) FROM nota_versao), "
                  "(SELECT count(*) FROM v_nota) FROM nota"),
        S8("2026-11-19 18:00:00|limpeza|2|3|0"));
    CHECK_STR8(test_import(db, arena, erase, "2026-11-19 18:10:00"), S8("0 0 0 0"));
    // Um arquivo escrito antes da exclusão não a traz de volta.
    test_refused(db, arena,
                 test_edit(arena, v4,
                           "json_set(?1, '$.lote.escrito_em', "
                           "'2026-11-19 17:50:00')"),
                 "2026-11-19 18:20:00",
                 "notas[0]: a nota \"teste\" foi excluída depois que este arquivo foi escrito "
                 "(2026-11-19 17:50:00): codex a apagou com \"limpeza\" em 2026-11-19 18:00:00; "
                 "tire-a do arquivo, ou leia o banco de novo (v_nota) se ela deve voltar");
    // Um escrito depois traz: igual à lápide, sem versão nova; diferente, com.
    Str8 back = test_edit(arena, v4, "json_set(?1, '$.lote.escrito_em', '2026-11-19 18:30:00')");
    CHECK_STR8(test_import(db, arena, back, "2026-11-19 19:00:00"), S8("1 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT versao, excluido_em IS NULL, alterado_em, "
                         "(SELECT count(*) FROM nota_versao) FROM nota"),
               S8("4|1|2026-11-19 19:00:00|3"));
    Str8 erase2 =
        test_edit(arena, erase, "json_set(?1, '$.lote.escrito_em', '2026-11-19 19:05:00')");
    CHECK_STR8(test_import(db, arena, erase2, "2026-11-19 19:10:00"), S8("0 0 0 1"));
    Str8 back2 = test_edit(arena, back,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-19 19:20:00', "
                           "'$.notas[0].tipo', 'resumo')");
    CHECK_STR8(test_import(db, arena, back2, "2026-11-19 19:30:00"), S8("1 0 0 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT versao, tipo FROM nota"), S8("5|resumo"));
    CHECK_STR8(test_rows(db, arena, "SELECT max(versao), count(*) FROM nota_versao"), S8("4|4"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    // O painel "Versões": a atual e as antigas, da mais nova, com autor, lote e quando; e as
    // palavras do resumo ("# Teste" e "Sem imagem.": 3).
    Db_NoteList list = {};
    Db_Note note = {};
    Str8 load_error = {};
    CHECK(db_load_notes(db, arena, &list, &load_error) && list.note_count == 1);
    CHECK(list.note_count == 1 && list.notes[0].words == 3);
    CHECK(db_load_note(db, arena, S8("teste"), &note, &load_error));
    CHECK_EQ_INT(note.version_count, 5);
    if (note.version_count == 5) {
        for (u32 i = 0; i < 5; i++) {
            CHECK_EQ_INT(note.versions[i].version, 5 - (i32) i);
        }
        CHECK_STR8(note.versions[0].changed_at, S8("2026-11-19 19:30:00"));
        CHECK_STR8(note.versions[0].author, S8("claude"));
        CHECK_STR8(note.versions[0].batch, S8("teste"));
        CHECK_STR8(note.versions[4].changed_at, S8(AGORA));
        CHECK_STR8(note.versions[4].batch_note, S8(""));
    }
    CHECK_EQ_INT(note.summary.words, 3);
    db_close(db);
    arena_destroy(arena);
}

// ---- Revisões, favoritas e cobertura ----------------------------------------------------------

TEST(test_reviews)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_fs_example();
    CHECK_STR8(test_import_at(db, arena, TEST_EMBED(test_exemplo_data),
                              "tests/dados/notas-exemplo.json", AGORA),
               S8("6 0 0 0"));
    // A importação entra no diário: uma linha por nota nova (o ator padrão do app é o dono).
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), group_concat(DISTINCT ator || ' ' || dominio || ' ' || "
                         "acao) FROM mudanca WHERE dominio = 'nota'"),
               S8("6|dono nota criou"));
    i64 journal = test_journal_last(db, arena);
    Str8 error = {};
    i64 first = 0;
    i64 second = 0;
    CHECK(db_mark_note_reviewed(db, arena, S8("lp-crase"), 1, S8("2026-11-19 20:00:00"), &first,
                                &error));
    CHECK(db_mark_note_reviewed(db, arena, S8("lp-crase"), 1, S8("2026-11-20 20:00:00"), &second,
                                &error));
    CHECK(first > 0 && second == first + 1);
    // Revisar é estudar (migração 53): sem nenhum outro estudo, as revisões começam a preparação e
    // os dias delas não ficam sem estudo no calendário.
    CHECK_STR8(test_rows(db, arena, "SELECT primeiro_dia FROM v_preparacao"), S8("2026-11-19"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT data, nivel FROM v_consistencia "
                         "WHERE data BETWEEN '2026-11-19' AND '2026-11-21'"),
               S8("2026-11-19|1\n2026-11-20|1\n2026-11-21|0"));
    // Recusas: versão que a nota não teve, nota que não existe, instante inválido; nada gravado.
    i64 none = -1;
    CHECK(!db_mark_note_reviewed(db, arena, S8("lp-crase"), 2, S8("2026-11-19 20:00:00"), &none,
                                 &error));
    CHECK_STR8(error, S8("erro ao marcar a nota como revisada: a nota \"lp-crase\" não tem a "
                         "versão 2 (a atual é 1)"));
    CHECK_EQ_INT(none, 0);
    CHECK(!db_mark_note_reviewed(db, arena, S8("lp-crase"), 0, S8("2026-11-19 20:00:00"), nullptr,
                                 &error));
    CHECK(!db_mark_note_reviewed(db, arena, S8("nao-existe"), 1, S8("2026-11-19 20:00:00"), nullptr,
                                 &error));
    CHECK_STR8(error, S8("erro ao marcar a nota como revisada: a nota \"nao-existe\" não existe ou "
                         "foi excluída"));
    CHECK(!db_mark_note_reviewed(db, arena, S8("lp-crase"), 1, S8("ontem"), nullptr, &error));
    CHECK_CONTAINS(error, "\"ontem\" não é uma data e hora");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT revisoes, primeira_revisao, ultima_revisao, versao_revisada "
                         "FROM v_nota WHERE chave = 'lp-crase'"),
               S8("2|2026-11-19 20:00:00|2026-11-20 20:00:00|1"));
    // Desfazer: a revisão sai; de novo, erro.
    CHECK(db_unmark_note_reviewed(db, arena, second, &error));
    CHECK(!db_unmark_note_reviewed(db, arena, second, &error));
    CHECK_STR8(error,
               str8_fmt(arena, "erro ao desfazer a revisão da nota: a revisão %lld não existe",
                        (long long) second));
    CHECK_STR8(test_rows(db, arena, "SELECT revisoes FROM v_nota WHERE chave = 'lp-crase'"),
               S8("1"));
    // Desmarcar a revisão do dia: saem as do dia (três cliques), fica a de antes; de novo, nada.
    for (u32 i = 0; i < 3; i++) {
        CHECK(db_mark_note_reviewed(db, arena, S8("lp-crase"), 1, S8("2026-11-21 09:00:00"),
                                    nullptr, &error));
    }
    u32 removed = 0;
    CHECK(db_unmark_note_reviewed_since(db, arena, S8("lp-crase"), S8("2026-11-21 04:00:00"),
                                        &removed, &error));
    CHECK_EQ_INT(removed, 3);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT revisoes, ultima_revisao FROM v_nota WHERE chave = 'lp-crase'"),
               S8("1|2026-11-19 20:00:00"));
    CHECK(db_unmark_note_reviewed_since(db, arena, S8("lp-crase"), S8("2026-11-21 04:00:00"),
                                        &removed, &error));
    CHECK_EQ_INT(removed, 0);
    CHECK(!db_unmark_note_reviewed_since(db, arena, S8("lp-crase"), S8("hoje"), nullptr, &error));

    // Favoritas.
    CHECK(db_set_note_favorite(db, arena, S8("ce-dispensa-inexigibilidade"), true,
                               S8("2026-11-19 21:00:00"), &error));
    CHECK(db_set_note_favorite(db, arena, S8("lp-crase"), true, S8("2026-11-19 21:05:00"), &error));
    CHECK(db_set_note_favorite(db, arena, S8("lp-crase"), false, (Str8) {}, &error));
    CHECK(!db_set_note_favorite(db, arena, S8("nao-existe"), true, S8("2026-11-19 21:00:00"),
                                &error));
    CHECK_STR8(error, S8("erro ao favoritar a nota: a nota \"nao-existe\" não existe ou foi "
                         "excluída"));
    CHECK_STR8(test_rows(db, arena, "SELECT nota, favoritada_em FROM nota_favorita"),
               S8("ce-dispensa-inexigibilidade|2026-11-19 21:00:00"));
    // Cada revisão, o desfazer e a favorita no diário, na ordem; as recusas não entram.
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("dono|nota|lp-crase|revisou\ndono|nota|lp-crase|revisou\n"
                  "dono|nota|lp-crase|desmarcou\ndono|nota|lp-crase|revisou\n"
                  "dono|nota|lp-crase|revisou\ndono|nota|lp-crase|revisou\n"
                  "dono|nota|lp-crase|desmarcou\ndono|nota|lp-crase|desmarcou\n"
                  "dono|nota|lp-crase|desmarcou\n"
                  "dono|nota|ce-dispensa-inexigibilidade|favoritou\n"
                  "dono|nota|lp-crase|favoritou\ndono|nota|lp-crase|desfavoritou"));
    CHECK_STR8(test_rows(db, arena, "SELECT DISTINCT cargo FROM mudanca WHERE dominio = 'nota'"),
               S8("concordia-2026/analista-gestao-administrativa"));
    journal = test_journal_last(db, arena);

    // A leitura (migração 20): a primeira abertura fica, a última anda para a frente; não é
    // revisão e não entra no diário.
    CHECK(db_mark_note_opened(db, arena, S8("lp-crase"), S8("2026-11-21 10:00:00"), &error));
    CHECK(db_mark_note_opened(db, arena, S8("lp-crase"), S8("2026-11-22 08:00:00"), &error));
    CHECK(db_mark_note_opened(db, arena, S8("lp-crase"), S8("2026-11-21 09:00:00"), &error));
    CHECK(!db_mark_note_opened(db, arena, S8("nao-existe"), S8("2026-11-21 10:00:00"), &error));
    CHECK_STR8(error, S8("erro ao registrar a leitura da nota: a nota \"nao-existe\" não existe ou "
                         "foi excluída"));
    CHECK(!db_mark_note_opened(db, arena, S8("lp-crase"), S8("amanhã"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT nota, primeira, ultima FROM v_nota_leitura"),
               S8("lp-crase|2026-11-21 09:00:00|2026-11-22 08:00:00"));
    CHECK_EQ_INT(test_journal_last(db, arena), journal);
    // Uma favorita não sai por arquivo.
    Str8 erase = test_json(arena, "{'formato':'concurseiro-notas','versao':1,"
                                  "'lote':{'chave':'limpeza','autor':'codex','escrito_em':"
                                  "'2026-11-19 21:30:00'},'apagar':['lp-crase', "
                                  "'ce-dispensa-inexigibilidade']}");
    test_refused_at(db, arena, erase, "x.json", "2026-11-19 22:00:00",
                    "apagar[1]: a nota \"ce-dispensa-inexigibilidade\" é favorita do dono (desde "
                    "2026-11-19 21:00:00) e não sai: o que o dono marca é dele");

    // Por item: a nota cobre o próprio item e o que está abaixo de um assunto (não da matéria); as
    // revisões contam.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT notas, proprias, revisoes, ultima_revisao FROM v_revisao_item "
                         "WHERE chave = '" CRASE "'"),
               S8("1|1|1|2026-11-19 20:00:00"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT notas, proprias FROM v_revisao_item WHERE chave = '" C
                         "/conhecimentos-especificos/administracao-publica/atos-administrativos'"),
               S8("1|0"));
    // A cobertura: a crase, revisada, sai de "nunca revisada"; um tópico marcado no edital sem
    // nota é "estudado sem nota".
    Str8 marked = S8(LP "/sintaxe/pontuacao");
    CHECK(db_set_done(db, arena, &marked, 1, true, S8("2026-11-18"), &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT lacuna, count(*) FROM v_cobertura_notas GROUP BY lacuna "
                         "ORDER BY lacuna"),
               S8("estudado_sem_nota|1\nnunca_revisada|5\nsem_nota|144"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT chave, nome, desde FROM v_cobertura_notas "
                         "WHERE lacuna = 'estudado_sem_nota'"),
               S8(LP "/sintaxe/pontuacao|Sintaxe › Pontuação|2026-11-18"));

    // A nota apagada sai da conta de notas, mas a revisão dela segue contando para o tópico.
    Str8 erase_crase = test_edit(arena, erase, "json_set(?1, '$.apagar', json('[\"lp-crase\"]'))");
    CHECK_STR8(test_import_at(db, arena, erase_crase, "x.json", "2026-11-19 22:00:00"),
               S8("0 0 0 1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT notas, revisoes FROM v_revisao_item WHERE chave = '" CRASE "'"),
               S8("0|1"));
    CHECK(!db_mark_note_reviewed(db, arena, S8("lp-crase"), 1, S8("2026-11-19 23:00:00"), nullptr,
                                 &error));
    CHECK(
        !db_set_note_favorite(db, arena, S8("lp-crase"), true, S8("2026-11-19 23:00:00"), &error));
    db_close(db);
    arena_destroy(arena);
}

// ---- Leitura para a tela ------------------------------------------------------------------------

// A consulta direta preserva todas as colunas e a ordem da visão pública.
static void test_note_list_oracle(Db *db)
{
    Arena *arena = arena_create(0);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT nota, coalesce(principal,''), itens, imagens FROM "
                         "resumo_nota_lista ORDER BY nota"),
               test_rows(db, arena,
                         "SELECT n.chave, coalesce((SELECT item FROM nota_item WHERE nota=n.chave "
                         "AND principal),''), "
                         "(SELECT count(*) FROM nota_item WHERE nota=n.chave), "
                         "(SELECT count(*) FROM nota_imagem WHERE nota=n.chave AND ate IS NULL) "
                         "FROM nota n ORDER BY n.chave"));
    Db_NoteList list = {};
    Str8 error = {};
    bool loaded = db_load_notes(db, arena, &list, &error);
    CHECK(loaded || (error.len == 0 && list.note_count == 0)); // sem cargo ativo
    sqlite3_stmt *before = nullptr;
    CHECK(sqlite3_prepare_v2(db->conn,
                             DB_SQL_NOTA_RESUMO "ORDER BY materia_ordem, grupo_pos, titulo, chave",
                             -1, &before, nullptr) == SQLITE_OK);
    u32 i = 0;
    if (before != nullptr) {
        int rc = SQLITE_ROW;
        while ((rc = sqlite3_step(before)) == SQLITE_ROW) {
            Db_NoteSummary expected = {};
            CHECK(db_note_read_summary(before, arena, &expected, nullptr));
            CHECK(i < list.note_count);
            if (i < list.note_count) {
                const Db_NoteSummary *n = &list.notes[i];
                Str8 actual[] = {n->key,        n->type,       n->title,          n->materia,
                                 n->topic,      n->topic_name, n->topic_label,    n->author,
                                 n->created_at, n->changed_at, n->last_review_at, n->favorite_at};
                Str8 wanted[] = {
                    expected.key,         expected.type,           expected.title,
                    expected.materia,     expected.topic,          expected.topic_name,
                    expected.topic_label, expected.author,         expected.created_at,
                    expected.changed_at,  expected.last_review_at, expected.favorite_at};
                for (u32 k = 0; k < ARRAY_COUNT(actual); k++) {
                    CHECK_STR8(actual[k], wanted[k]);
                }
                CHECK_EQ_INT(n->version, expected.version);
                CHECK_EQ_INT(n->item_count, expected.item_count);
                CHECK_EQ_INT(n->image_count, expected.image_count);
                CHECK_EQ_INT(n->review_count, expected.review_count);
                CHECK_EQ_INT(n->reviewed_version, expected.reviewed_version);
                CHECK_EQ_INT(n->words, expected.words);
            }
            i++;
        }
        CHECK_EQ_INT(rc, SQLITE_DONE);
    }
    CHECK_EQ_INT(i, list.note_count);
    sqlite3_finalize(before);
    arena_destroy(arena);
}

TEST(test_load)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    // Sem cargo ativo: nada, sem erro.
    Db *empty = db_open(arena, S8(":memory:"), &error);
    CHECK(empty != nullptr);
    if (empty != nullptr) {
        Db_NoteList list = {};
        CHECK(!db_load_notes(empty, arena, &list, &error));
        CHECK(error.len == 0 && list.note_count == 0);
        db_close(empty);
    }
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_NoteList list = {};
    CHECK(db_load_notes(db, arena, &list, &error)); // cargo sem notas
    CHECK(list.type_count == 7 && list.note_count == 0);
    test_fs_example();
    CHECK_STR8(test_import_at(db, arena, TEST_EMBED(test_exemplo_data),
                              "tests/dados/notas-exemplo.json", AGORA),
               S8("6 0 0 0"));
    CHECK(db_mark_note_reviewed(db, arena, S8("rl-regra-de-tres-porcentagem"), 1,
                                S8("2026-11-19 20:00:00"), nullptr, &error));
    CHECK(db_set_note_favorite(db, arena, S8("rl-regra-de-tres-porcentagem"), true,
                               S8("2026-11-19 20:05:00"), &error));
    test_note_list_oracle(db);
    bool loaded = db_load_notes(db, arena, &list, &error);
    CHECK(loaded && list.type_count == 7 && list.note_count == 6);
    if (!loaded || list.type_count != 7 || list.note_count != 6) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(list.types[3].key, S8("comparacao"));
    CHECK_STR8(list.types[3].name, S8("Comparação"));
    CHECK_STR8(list.types[3].icon, S8("right-left"));
    Str8List keys = {};
    for (u32 i = 0; i < list.note_count; i++) {
        str8_list_push(arena, &keys, list.notes[i].key);
    }
    CHECK_STR8(str8_list_join(arena, &keys, S8(" ")),
               S8("lp-concordancia-verbal lp-crase rl-regra-de-tres-porcentagem "
                  "ce-principios-vespera ce-modalidades-licitacao ce-dispensa-inexigibilidade"));
    Db_NoteSummary *rl = &list.notes[2];
    CHECK_STR8(rl->type, S8("resumo"));
    CHECK_STR8(rl->title, S8("Regra de três e porcentagem"));
    CHECK_STR8(rl->materia, S8(C "/raciocinio-logico"));
    CHECK_STR8(rl->topic, S8(C "/raciocinio-logico/aritmetica/regra-de-tres"));
    CHECK_STR8(rl->topic_name, S8("Regra de três simples e composta"));
    CHECK_STR8(rl->topic_label, S8("Aritmética › Regra de três simples e composta"));
    CHECK(rl->item_count == 3 && rl->version == 1 && rl->image_count == 1 &&
          rl->review_count == 1 && rl->reviewed_version == 1);
    CHECK(rl->words > 300 && rl->words < 700);
    CHECK_STR8(rl->author, S8("claude"));
    CHECK_STR8(rl->created_at, S8(AGORA));
    CHECK_STR8(rl->last_review_at, S8("2026-11-19 20:00:00"));
    CHECK_STR8(rl->favorite_at, S8("2026-11-19 20:05:00"));
    CHECK(list.notes[0].review_count == 0 && list.notes[0].reviewed_version == 0 &&
          list.notes[0].last_review_at.len == 0 && list.notes[0].favorite_at.len == 0);

    // As notas ligadas ao próprio item, a principal ou outra ligação (o filtro "Notas sobre" do
    // menu do tópico no Edital, 26/11): a de regra de três também trata da porcentagem; a
    // cobertura de um pai não é ligação própria.
    Str8 *about = nullptr;
    u32 about_count = 0;
    CHECK(db_load_item_notes(db, arena, S8(C "/raciocinio-logico/aritmetica/porcentagem"), &about,
                             &about_count, &error));
    CHECK(about_count == 1 && str8_equal(about[0], S8("rl-regra-de-tres-porcentagem")));
    CHECK(db_load_item_notes(db, arena, S8(C "/raciocinio-logico/aritmetica"), &about, &about_count,
                             &error));
    CHECK_EQ_INT(about_count, 0);
    Db_ItemStudyList study = {};
    CHECK(db_load_item_study(db, arena, &study, &error));
    bool found = false;
    for (u32 i = 0; i < study.count; i++) {
        if (str8_equal(study.items[i].item, S8(C "/raciocinio-logico/aritmetica/porcentagem"))) {
            found = true;
            CHECK(study.items[i].own_notes == 1 && study.items[i].notes == 1 &&
                  study.items[i].materials == 0);
        }
    }
    CHECK(found);

    Db_Note note = {};
    loaded = db_load_note(db, arena, S8("rl-regra-de-tres-porcentagem"), &note, &error);
    CHECK(loaded && note.item_count == 3 && note.image_count == 1);
    if (!loaded || note.item_count != 3 || note.image_count != 1) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(note.summary.key, S8("rl-regra-de-tres-porcentagem"));
    Str8 file = TEST_EMBED(test_md_regra);
    CHECK_STR8(note.markdown, str8_prefix(file, file.len - 1)); // sem a quebra de linha do fim
    CHECK(note.items[0].main && !note.items[1].main && !note.items[2].main);
    CHECK_STR8(note.items[1].name, S8("Porcentagem e noções de proporcionalidade"));
    CHECK_STR8(note.items[2].label, S8("Aritmética › Razões e proporções"));
    CHECK_STR8(note.images[0].name, S8("rl-regra-de-tres-setas.png"));
    CHECK_STR8(note.images[0].type, S8("png"));
    CHECK(note.images[0].width == 640 && note.images[0].height == 260);
    CHECK_STR8(note.images[0].bytes, TEST_EMBED(test_png_setas));
    CHECK(!db_load_note(db, arena, S8("nao-existe"), &note, &error));
    CHECK_STR8(error, S8("erro ao ler a nota: a nota \"nao-existe\" não existe ou foi excluída"));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA);
    CHECK(note.item_count == 0 && note.markdown.len == 0);

    // Banco editado por fora (um agente com o sqlite3): texto que a importação recusa é
    // inconsistência, nunca memória errada; a nota sem item principal sai de v_nota.
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE nota SET titulo = 'Crase' || char(10) || 'x' "
                       "WHERE chave = 'lp-crase'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(!db_load_note(db, arena, S8("lp-crase"), &note, &error));
    CHECK_STR8(error,
               S8("erro ao ler a nota: as notas estão inconsistentes no banco (\"lp-crase\")"));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATABASE); // o banco, não o pedido
    CHECK(!db_load_notes(db, arena, &list, &error));
    CHECK_STR8(error, S8("erro ao ler as notas do banco: as notas estão inconsistentes no banco "
                         "(\"lp-crase\")"));
    CHECK(list.note_count == 0 && list.type_count == 0);
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE nota SET titulo = 'Crase' WHERE chave = 'lp-crase'; "
                       "UPDATE nota_item SET principal = 0 WHERE nota = 'lp-crase'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(db_load_notes(db, arena, &list, &error));
    CHECK_EQ_INT(list.note_count, 5);
    test_note_list_oracle(db);
    // Notas de um item removido e do próprio ancestral se intercalam pelo título.
    CHECK(sqlite3_exec(
              db->conn,
              "INSERT INTO "
              "nota(chave,tipo,titulo,markdown,versao,autor,criado_em,alterado_em,palavras) "
              "SELECT 'nota-ancestral',tipo,'A nota no "
              "ancestral',markdown,versao,'dono',criado_em,alterado_em,palavras "
              "FROM nota WHERE chave='rl-regra-de-tres-porcentagem'; "
              "INSERT INTO nota_item(nota,item,ordem,principal) VALUES "
              "('nota-ancestral','" C "/raciocinio-logico/aritmetica',0,1); "
              "DELETE FROM item WHERE chave='" C "/raciocinio-logico/aritmetica/regra-de-tres'",
              nullptr, nullptr, nullptr) == SQLITE_OK);
    test_note_list_oracle(db);
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE nota_imagem SET nota='nota-ancestral' WHERE "
                       "nota='rl-regra-de-tres-porcentagem'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    test_note_list_oracle(db);
    CHECK(sqlite3_exec(db->conn, "UPDATE nota_imagem SET ate=desde WHERE nota='nota-ancestral'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    test_note_list_oracle(db);
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE nota_imagem SET ate=NULL WHERE nota='nota-ancestral'; "
                       "DELETE FROM nota_imagem WHERE nota='nota-ancestral'; "
                       "DELETE FROM nota_item WHERE nota='nota-ancestral'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    test_note_list_oracle(db);
    CHECK(sqlite3_exec(db->conn, "DELETE FROM nota WHERE chave='nota-ancestral'", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    test_note_list_oracle(db);

    // Um caminho adulterado é erro de leitura antes de montar o mapa.
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE item SET nome=CAST(x'80' AS TEXT) WHERE chave='" C
                       "/raciocinio-logico/aritmetica'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(!db_load_notes(db, arena, &list, &error));
    CHECK(list.note_count == 0 && error.len > 0);

    db_close(db);
    arena_destroy(arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a inicialização vem antes de tudo.
    if (sqlite3_initialize() != SQLITE_OK || sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_notas: não foi possível preparar o SQLite\n");
        return 1;
    }
    RUN_TEST(test_path_problem);
    RUN_TEST(test_markdown_images);
    RUN_TEST(test_migration);
    RUN_TEST(test_import_example);
    RUN_TEST(test_gemini_author);
    RUN_TEST(test_roundtrip);
    RUN_TEST(test_messages);
    RUN_TEST(test_decomposed_json);
    RUN_TEST(test_file_limits);
    RUN_TEST(test_outside_folder);
    RUN_TEST(test_words);
    RUN_TEST(test_versions);
    RUN_TEST(test_reviews);
    RUN_TEST(test_load);
    RUN_TEST(test_question_images_platform);
    sqlite3_close(test_sql);
    return test_finish("notas");
}
