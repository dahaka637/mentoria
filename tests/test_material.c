// test_material.c — testes dos Materiais no módulo db: as regras de link (db_youtube_id e
// db_material_link_problem, contra as tabelas de brain/API/conteudo/materiais.md) e as mesmas
// regras como funções da conexão (que nunca entram no esquema), a migração 3 sobre um banco v2 com
// dados (nada do v1 e do v2 muda, e as visões abrem num sqlite3 sem as funções do programa), o
// formato do arquivo, a importação do exemplo real e a reimportação igual, a ida e volta pelo json
// de v_material, as durações, o catálogo de mensagens (cada recusa com o caminho, o motivo e nada
// gravado), o arquivo velho, o progresso que não sai, a lápide, o cadastro do dono (chaves, edição,
// conflito com o popup aberto, exclusão e desfazer), o item que sai do edital, as visões de
// cobertura, a leitura para a tela (db_load_material_overview, db_load_material_materia), o cache
// do YouTube (fila, respostas reais do oEmbed e uma miniatura real de tests/dados/rede/, listas,
// falhas e intervalos, mutações sob ASan) e um arquivo de 500 materiais.
//
// O módulo entra inteiro (build em unidade única): o teste alcança a conexão por dentro (Db.conn)
// para ler as visões como um agente.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c" // o db confere as imagens das notas
#include "db/db.c"

#include "test.h"
#include "test_relatorio.inc"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h> // getpid (o mingw-w64 também tem)

static const u8 test_edital_data[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const u8 test_exemplo_data[] = {
#embed "dados/materiais-exemplo.json"
};
// O importador de cronograma do esquema 4, congelado: os bancos antigos dos testes de migração são
// montados com ele (o de hoje fala de tabelas que eles não têm).
static const u8 test_importar_cronograma_v4[] = {
#embed "dados/legado/db_importar_cronograma_v4.sql"
};
static const u8 test_cronograma_data[] = {
#embed "dados/check-cronograma.json"
};
static const u8 test_guia_data[] = {
#embed "../brain/API/conteudo/materiais.md"
};
static const u8 test_jpeg_data[] = {
#embed "dados/rede/mq-5uMooAjtVis.jpg"
};
static const u8 test_oembed_5uMoo[] = {
#embed "dados/rede/oembed-5uMooAjtVis.json"
};
static const u8 test_oembed_jdqhn[] = {
#embed "dados/rede/oembed-jdqhnVUvqOc.json"
};
static const u8 test_oembed_KlWY[] = {
#embed "dados/rede/oembed-KlWYfDPJpGQ.json"
};
static const u8 test_oembed_lista[] = {
#embed "dados/rede/oembed-lista-PLjy4a2nOjAEbCt3ta2oWgTMYuySt1Y--B.json"
};
static const u8 test_oembed_4pmx[] = {
#embed "dados/rede/oembed-4pmxaESSBKw.json"
};
static const u8 test_oembed_6Ixb[] = {
#embed "dados/rede/oembed-6IxBMhpOm20.json"
};
static const u8 test_oembed_6V80[] = {
#embed "dados/rede/oembed-6V80zKVejHU.json"
};
static const u8 test_oembed_DwEV[] = {
#embed "dados/rede/oembed-DwEVDNltS_g.json"
};
static const u8 test_oembed_f9q7[] = {
#embed "dados/rede/oembed-f9q7yTBLDWY.json"
};
static const u8 test_oembed_FIgh[] = {
#embed "dados/rede/oembed-FIghHQZw9MQ.json"
};
static const u8 test_oembed_VISN[] = {
#embed "dados/rede/oembed-VISNlsOGdxU.json"
};
static const u8 test_oembed_vKU8[] = {
#embed "dados/rede/oembed-vKU-85u6yJw.json"
};

#define TEST_EMBED(data) ((Str8) {data, sizeof(data)})

static const Str8 test_edital = {test_edital_data, sizeof(test_edital_data)};
static const Str8 test_exemplo = {test_exemplo_data, sizeof(test_exemplo_data)};
static const Str8 test_jpeg = {test_jpeg_data, sizeof(test_jpeg_data)};

#define C     "concordia-2026/analista-gestao-administrativa"
#define CRASE C "/lingua-portuguesa/concordancia-regencia-crase/crase"
#define LP    C "/lingua-portuguesa"
#define CE    C "/conhecimentos-especificos"
#define LRF   CE "/administracao-financeira/responsabilidade-fiscal"
#define LISTA "PLjy4a2nOjAEbCt3ta2oWgTMYuySt1Y--B"

// Conexão do SQLite à parte, só para montar arquivos (json_set...) e fazer contas.
static sqlite3 *test_sql;

// ---- Utilitários -----------------------------------------------------------------------------

static double test_now_ms(void)
{
    struct timespec ts = {};
    (void) timespec_get(&ts, TIME_UTC);
    return (double) ts.tv_sec * 1000.0 + (double) ts.tv_nsec / 1e6;
}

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

// Texto da primeira coluna de `sql` na conexão `conn`, com ?1 = `a` e ?2 = `b` (os que o SQL usa).
static Str8 test_text_conn(sqlite3 *conn, Arena *arena, const char *sql, Str8 a, Str8 b)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(conn, sql, -1, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    SQL de apoio: %s\n    %s\n", sqlite3_errmsg(conn), sql);
    }
    ASSERT(rc == SQLITE_OK);
    int params = sqlite3_bind_parameter_count(stmt);
    if (params >= 1) {
        db_bind_text(stmt, 1, a);
    }
    if (params >= 2) {
        db_bind_text(stmt, 2, b);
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

static Str8 test_sql_text(Arena *arena, const char *sql, Str8 a, Str8 b)
{
    return test_text_conn(test_sql, arena, sql, a, b);
}

// `edit` é uma expressão SQL sobre ?1 (o arquivo): json_set(?1, '$.versao', 2)...
static Str8 test_edit(Arena *arena, Str8 json, const char *edit)
{
    return test_sql_text(arena, str8_to_cstr(arena, str8_fmt(arena, "SELECT %s", edit)), json,
                         (Str8) {});
}

// Todas as linhas de `sql` na conexão: colunas juntadas por '|' (NULL vira vazio), linhas por
// '\n'.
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

// Tudo o que os materiais têm no banco: muda se a importação gravou algo.
static Str8 test_snapshot(Db *db, Arena *arena)
{
    Str8List list = {};
    str8_list_push(arena, &list, test_rows(db, arena, "SELECT * FROM material ORDER BY chave"));
    str8_list_push(arena, &list,
                   test_rows(db, arena, "SELECT * FROM material_feito ORDER BY material"));
    str8_list_push(arena, &list,
                   test_rows(db, arena,
                             "SELECT id, lista, dados, imagem, tentativas, proxima_em, buscado_em, "
                             "titulo, canal, miniatura_de, length(miniatura) FROM youtube "
                             "ORDER BY id"));
    str8_list_push(arena, &list, test_rows(db, arena, "SELECT * FROM material_lote ORDER BY id"));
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
    bool ok = db_import_edital(db, arena, test_edital, nullptr, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_import_edital: %.*s\n", (int) error.len, (const char *) error.data);
        db_close(db);
        return nullptr;
    }
    return db;
}

// Importa e devolve o resumo "novos alterados iguais apagados" ("falhou" na falha).
static Str8 test_import(Db *db, Arena *arena, Str8 json, const char *now)
{
    Db_MaterialImportStats stats = {};
    Str8 error = {};
    bool ok = db_import_materiais(db, arena, json, str8_cstr(now), &stats, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_import_materiais: %.*s\n", (int) error.len,
                (const char *) error.data);
        return S8("falhou");
    }
    test_report_agrees(db, "material", stats.new_count, stats.changed_count, stats.same_count,
                       stats.deleted_count);
    return str8_fmt(arena, "%u %u %u %u", stats.new_count, stats.changed_count, stats.same_count,
                    stats.deleted_count);
}

// A importação recusa o arquivo com `expected` e nada muda no banco.
static void test_refused(Db *db, Arena *arena, Str8 json, const char *now, Str8 expected)
{
    Str8 before = test_snapshot(db, arena);
    Str8 error = {};
    Db_MaterialImportStats stats = {};
    CHECK(!db_import_materiais(db, arena, json, str8_cstr(now), &stats, &error));
    CHECK_STR8(error, expected);
    test_report_refused(db, error);
    CHECK_STR8(test_snapshot(db, arena), before);
    CHECK_EQ_INT(stats.new_count + stats.changed_count + stats.same_count + stats.deleted_count, 0);
}

// Um arquivo válido de um material (o "base" da prova), com `edit` (expressão SQL sobre ?1).
static const char TEST_BASE[] =
    "{'formato':'concurseiro-materiais','versao':1,"
    "'lote':{'chave':'teste','autor':'claude','escrito_em':'2026-11-19 13:00:00'},"
    "'materiais':[{'chave':'teste','item':'" CRASE "','tipo':'video','titulo':'Teste',"
    "'link':'https://www.youtube.com/watch?v=5uMooAjtVis','duracao':'35:59'}]}";

static Str8 test_base(Arena *arena, const char *edit)
{
    Str8 base = test_json(arena, TEST_BASE);
    return edit != nullptr ? test_edit(arena, base, edit) : base;
}

// O índice de um material (pela chave) na lista de um arquivo.
static Str8 test_index(Arena *arena, Str8 json, const char *key)
{
    return test_sql_text(arena,
                         "SELECT key FROM json_each(?1, '$.materiais') "
                         "WHERE value ->> '$.chave' = ?2",
                         json, str8_cstr(key));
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
    return str8_fmt(arena, "%.*s/concurseiro-test-material-%d-%s.db", (int) dir.len,
                    (const char *) dir.data, (int) getpid(), name);
}

// Apaga o banco e os arquivos que o SQLite cria ao lado dele.
static void test_remove_db(Arena *arena, Str8 path)
{
    const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        (void) remove(str8_to_cstr(arena, str8_fmt(arena, "%.*s%s", (int) path.len,
                                                   (const char *) path.data, suffixes[i])));
    }
    test_remove_backups(arena, path);
}

// ---- Regras de link --------------------------------------------------------------------------

typedef struct TestCase {
    const char *input;
    const char *expected; // nullptr = vazio
} TestCase;

TEST(test_youtube_id)
{
    // As tabelas de brain/API/conteudo/materiais.md.
    static const TestCase cases[] = {
        {"https://www.youtube.com/watch?v=5uMooAjtVis", "5uMooAjtVis"},
        {"https://youtube.com/watch?v=5uMooAjtVis", "5uMooAjtVis"},
        {"http://www.youtube.com/watch?v=5uMooAjtVis", "5uMooAjtVis"},
        {"HTTPS://WWW.YOUTUBE.COM/watch?v=5uMooAjtVis", "5uMooAjtVis"},
        {"https://m.youtube.com/watch?v=5uMooAjtVis&feature=share", "5uMooAjtVis"},
        {"https://music.youtube.com/watch?v=5uMooAjtVis&si=AbC123", "5uMooAjtVis"},
        {"https://www.youtube.com/watch?feature=youtu.be&v=5uMooAjtVis", "5uMooAjtVis"},
        {"https://www.youtube.com/watch?v=5uMooAjtVis&t=120s", "5uMooAjtVis"},
        {"https://www.youtube.com/watch?v=5uMooAjtVis#t=2m", "5uMooAjtVis"},
        {"https://www.youtube.com/watch/?v=5uMooAjtVis", "5uMooAjtVis"},
        {"https://www.youtube.com/watch?v&v=5uMooAjtVis", "5uMooAjtVis"},
        {"https://youtu.be/jdqhnVUvqOc", "jdqhnVUvqOc"},
        {"https://youtu.be/jdqhnVUvqOc?si=XyZ&t=42", "jdqhnVUvqOc"},
        {"https://www.youtube.com/shorts/aS-ZDEQTK5M", "aS-ZDEQTK5M"},
        {"https://www.youtube.com/shorts/aS-ZDEQTK5M/", "aS-ZDEQTK5M"},
        {"https://www.youtube.com/embed/5uMooAjtVis?start=30", "5uMooAjtVis"},
        {"https://www.youtube-nocookie.com/embed/5uMooAjtVis", "5uMooAjtVis"},
        {"https://www.youtube.com/live/5uMooAjtVis?feature=share", "5uMooAjtVis"},
        {"https://www.youtube.com/v/5uMooAjtVis", "5uMooAjtVis"},
        {"https://www.youtube.com/watch?v=6V80zKVejHU&list=" LISTA, "6V80zKVejHU"},
        {"https://www.youtube.com/playlist?list=" LISTA, LISTA},
        {"https://m.youtube.com/playlist?list=" LISTA "&si=x", LISTA},
        {"https://www.youtube.com/watch?list=" LISTA, LISTA},
        {"https://www.youtube.com/playlist/?list=" LISTA, LISTA},
        {"https://www.youtube.com/playlist?list=RDdQw4w9WgXcQ", nullptr},
        {"https://www.youtube.com/playlist?list=WL", nullptr},
        {"https://www.youtube.com/watch?v=5uMooAjtVi", nullptr},
        {"https://www.youtube.com/watch?v=5uMooAjtVis1", nullptr},
        {"https://www.youtube.com/watch?v=5uMoo%41jtVis", nullptr},
        {"https://www.youtube.com/watch?vv=5uMooAjtVis", nullptr},
        {"https://www.youtube.com/watch?v=bad&list=" LISTA, nullptr},
        {"https://www.youtube.com/@ProfAlvaroFerreira", nullptr},
        {"https://www.youtube.com/results?search_query=crase", nullptr},
        {"https://www.youtube.com/Watch?v=5uMooAjtVis", nullptr},
        {"https://www.youtube.com.evil.com/watch?v=5uMooAjtVis", nullptr},
        {"https://evilyoutube.com/watch?v=5uMooAjtVis", nullptr},
        {"https://user@www.youtube.com/watch?v=5uMooAjtVis", nullptr},
        {"https://www.youtube.com:443/watch?v=5uMooAjtVis", nullptr},
        {"youtube.com/watch?v=5uMooAjtVis", nullptr},
        {"ftp://youtube.com/watch?v=5uMooAjtVis", nullptr},
        {"https://youtu.be/", nullptr},
        {"https://youtu.be", nullptr},
        {"https://www.youtube.com/shorts/", nullptr},
        {"https://www.youtube-nocookie.com/watch?v=5uMooAjtVis", nullptr},
        {"https://www.youtube-nocookie.com/shorts/5uMooAjtVis", nullptr},
        {"", nullptr},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        bool playlist = true;
        Str8 id = db_youtube_id(str8_cstr(cases[i].input), &playlist);
        CHECK_STR8(id, str8_cstr(cases[i].expected));
        CHECK(playlist == (id.len > 11));
        if (!str8_equal(id, str8_cstr(cases[i].expected))) {
            fprintf(stderr, "    entrada: %s\n", cases[i].input);
        }
    }
    // O id é uma fatia do próprio link, e o ponteiro de "lista" pode faltar.
    Str8 link = S8("https://youtu.be/jdqhnVUvqOc?t=1");
    Str8 id = db_youtube_id(link, nullptr);
    CHECK(id.data == link.data + 17 && id.len == 11);
}

TEST(test_link_problem)
{
    static const TestCase cases[] = {
        {"https://www.planalto.gov.br/ccivil_03/leis/lcp/lcp101.htm", nullptr},
        {"https://www.planalto.gov.br/ccivil_03/constituicao/constituicao.htm#art37", nullptr},
        {"http://exemplo.com", nullptr},
        {"HTTPS://exemplo.com/a", nullptr},
        {"https://exemplo.com:8080/x?y=1", nullptr},
        {"https://servidor/arquivo.pdf", nullptr},
        {"https://exemplo.com.br/caminho/ação.pdf", nullptr},
        {"https://exemplo.com/baixar.exe", nullptr},
        {"https://exemplo.com/a b.pdf", DB_LINK_SPACE},
        {"https://exem plo.com", DB_LINK_SPACE},
        {"https://exemplo.com/a\xC2\xA0"
         "b.pdf",
         DB_LINK_SPACE},
        {"https://", DB_LINK_ADDRESS},
        {"https:///caminho", DB_LINK_ADDRESS},
        {"https://usuario:senha@exemplo.com/", DB_LINK_ADDRESS},
        {"https://-exemplo.com", DB_LINK_ADDRESS},
        {"https://[::1]/x", DB_LINK_ADDRESS},
        {"https://exemplo.com:", DB_LINK_ADDRESS},
        {"https://exemplo.com:123456/", DB_LINK_ADDRESS},
        {"https://exemplo.com.", DB_LINK_ADDRESS},
        {"https:/exemplo.com", DB_LINK_SCHEME},
        {"ftp://exemplo.com/a.pdf", DB_LINK_SCHEME},
        {"javascript:alert(1)", DB_LINK_SCHEME},
        {"mailto:alguem@exemplo.com", DB_LINK_SCHEME},
        {"www.planalto.gov.br", DB_LINK_SCHEME},
        {"Documentos/apostila.pdf", DB_LINK_SCHEME},
        {"~/apostila.pdf", DB_LINK_SCHEME},
        {"C:", DB_LINK_SCHEME},
        {"C:apostila.pdf", DB_LINK_SCHEME},
        {"file:///home/dahaka/apostila.pdf", DB_LINK_FILE},
        {"FILE:///C:/apostila.pdf", DB_LINK_FILE},
        {"/home/dahaka/Documentos/Lei 90 compilada.pdf", nullptr},
        {"/home/dahaka/Vídeos/aula.mp4", nullptr},
        {"C:\\Users\\dahaka\\Documents\\apostila.pdf", nullptr},
        {"C:/Users/dahaka/apostila.pdf", nullptr},
        {"\\\\servidor\\pasta\\apostila.pdf", nullptr},
        {"/home/dahaka/sem-extensao", nullptr},
        {"/home/dahaka/instalar.exe", DB_LINK_PROGRAM},
        {"C:\\x\\atalho.LNK", DB_LINK_PROGRAM},
        {"/home/dahaka/script.sh", DB_LINK_PROGRAM},
        {"/home/dahaka/app.AppImage", DB_LINK_PROGRAM},
        {"/home/dahaka/.sh", DB_LINK_PROGRAM},
        {"\\\\servidor\\pasta\\lista.bat", DB_LINK_PROGRAM},
        {"/home/dahaka/pasta.exe/apostila.pdf", nullptr},
        {"/home/dahaka/apostila.pdf.exe", DB_LINK_PROGRAM},
        {"/home/dahaka/apostila.exe.pdf", nullptr},
        // O nome como o Windows o resolve: sem os '.' e ' ' do fim ("a.exe." abre a.exe), e cada
        // fluxo do NTFS (depois de ':') conta.
        {"C:\\x\\a.exe.", DB_LINK_PROGRAM},
        {"C:\\x\\a.exe . .", DB_LINK_PROGRAM},
        {"/home/dahaka/a.sh ", DB_LINK_PROGRAM},
        {"C:\\x\\a.exe::$DATA", DB_LINK_PROGRAM},
        {"C:\\x\\a.exe:fluxo", DB_LINK_PROGRAM},
        {"C:\\x\\a.pdf:b.exe:$DATA", DB_LINK_PROGRAM},
        {"C:\\x\\a.pdf.", nullptr},
        {"/home/dahaka/Aula 1: Crase.pdf", nullptr},
        // O PDF feito pelo agente, no brain da pasta do banco (db_material_own).
        {"materiais/ce-recurso-administrativo.pdf", nullptr},
        {"materiais/Resumo LRF.PDF", nullptr},
        {"materiais/a/b.pdf", DB_LINK_OWN},
        {"materiais/../x.pdf", DB_LINK_OWN},
        {"materiais/a\\b.pdf", DB_LINK_OWN},
        {"materiais/.oculto.pdf", DB_LINK_OWN},
        {"materiais/x.html", DB_LINK_OWN},
        {"materiais/.pdf", DB_LINK_OWN},
        {"materiais/", DB_LINK_OWN},
        {"Materiais/x.pdf", DB_LINK_SCHEME},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 problem = db_material_link_problem(str8_cstr(cases[i].input));
        CHECK_STR8(problem, str8_cstr(cases[i].expected));
        if (!str8_equal(problem, str8_cstr(cases[i].expected))) {
            fprintf(stderr, "    entrada: %s\n", cases[i].input);
        }
    }
}

// As duas regras como funções da conexão: as mesmas respostas, e nunca no esquema (DIRECTONLY).
TEST(test_functions_in_sql)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_id('https://youtu.be/jdqhnVUvqOc'), "
                         "youtube_id('https://www.youtube.com/playlist?list=" LISTA "'), "
                         "youtube_id('https://exemplo.com') IS NULL, youtube_id(NULL) IS NULL, "
                         "youtube_id(42) IS NULL"),
               S8("jdqhnVUvqOc|" LISTA "|1|1|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT link_problema('https://exemplo.com') IS NULL, "
                         "link_problema('/home/x/a.sh'), link_problema(NULL) IS NULL"),
               S8("1|" DB_LINK_PROGRAM "|1"));
    // Numa visão, a função não roda: uma visão assim não abriria no sqlite3 dos agentes.
    CHECK(sqlite3_exec(db->conn, "CREATE VIEW t AS SELECT youtube_id('https://youtu.be/x')",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(db->conn, "SELECT * FROM t", -1, 0, &stmt, nullptr);
    CHECK(rc != SQLITE_OK);
    CHECK_CONTAINS(str8_cstr(sqlite3_errmsg(db->conn)), "unsafe use of youtube_id()");
    sqlite3_finalize(stmt);
    CHECK(sqlite3_exec(db->conn, "DROP VIEW t", nullptr, nullptr, nullptr) == SQLITE_OK);
    // Nenhum objeto do esquema usa as funções.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM sqlite_schema WHERE sql GLOB '*youtube_id(*' "
                         "OR sql GLOB '*link_problema(*'"),
               S8("0"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Migração ----------------------------------------------------------------------------------

// As tabelas da migração 3 (as do esquema 2 são as outras) e os objetos da 4 (as notas), que
// também nascem na abertura.
#define TEST_TABELAS_3 "('material_tipo', 'material_lote', 'youtube', 'material', 'material_feito')"
#define TEST_OBJETOS_4                                                            \
    " AND tbl_name NOT GLOB 'nota*' AND name NOT GLOB 'v_nota*' AND name NOT IN " \
    "('v_revisao_item', 'v_cobertura_notas')"

// Os objetos da migração 5 (questões, simulados, observações) e os dois que ela muda: crono_bloco
// ganha a coluna `bateria` (e a 7, `simulado`; o dump a lê pelas colunas antigas) e
// v_crono_dia_json passa a falar de materiais e bateria; e as visões do tempo de estudo (13).
#define TEST_OBJETOS_5                                                                            \
    " AND tbl_name NOT IN ('ia_lote', 'texto_base', 'questao', 'alternativa', 'questao_item', "   \
    "'questao_versao', 'bateria', 'bateria_questao', 'simulado', 'simulado_questao', "            \
    "'observacao', 'tentativa', 'questao_marcada', 'simulado_sessao', 'simulado_resposta', "      \
    "'crono_bloco_material', 'questao_origem', 'questao_dificuldade', "                           \
    "'crono_bloco_item_feito', 'observacao_etapa', 'questao_imagem', 'texto_base_imagem') "       \
    "AND NOT (type = 'table' AND name IN ('crono_bloco', 'crono_tarefa', 'crono_tarefa_feito')) " \
    "AND name NOT IN ('crono_bloco_bateria', 'crono_bloco_bateria_bateria') "                     \
    "AND name NOT IN ('crono_bloco_simulado', 'v_bloco_revisao') "                                \
    "AND name NOT IN ('v_crono_dia_json', 'v_tentativa', 'v_bateria', 'v_acerto_semana', "        \
    "'v_ponto_critico', 'v_observacao', 'v_etapa', 'v_tempo_estudo', 'v_bloco_tempo') "           \
    "AND name NOT GLOB 'v_questao*' "                                                             \
    "AND name NOT GLOB 'v_simulado*'"

// Tudo do esquema 2: os objetos (com o SQL de cada um), as linhas de cada tabela, na ordem em que
// estão gravadas, e as visões que não dependem do relógio.
static Str8 test_v2_dump(sqlite3 *conn, Arena *arena, Str8List *tables)
{
    Str8List list = {};
    str8_list_push(arena, &list,
                   test_rows_conn(conn, arena,
                                  "SELECT type, name, tbl_name, sql FROM sqlite_schema "
                                  "WHERE tbl_name NOT IN " TEST_TABELAS_3
                                  " AND name NOT GLOB 'v_material*'" TEST_OBJETOS_4 TEST_OBJETOS_5
                                  " ORDER BY type, name"));
    str8_list_push(
        arena, &list,
        test_rows_conn(conn, arena, "SELECT (SELECT application_id FROM pragma_application_id)"));
    for (Str8Node *node = tables->first; node != nullptr; node = node->next) {
        // A migração 8 troca o ícone de dois tipos de bloco: o resto de crono_tipo se compara.
        // A 15 acrescenta colunas às tarefas (os objetivos): as de antes se comparam.
        Str8 sql = str8_equal(node->string, S8("crono_bloco"))
                       ? S8("SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal, "
                            "adicional, nota, objetivo FROM crono_bloco")
                   : str8_equal(node->string, S8("crono_tarefa"))
                       ? S8("SELECT data, bloco, chave, ordem, texto, meta, unidade, item "
                            "FROM crono_tarefa")
                   : str8_equal(node->string, S8("crono_tarefa_feito"))
                       ? S8("SELECT data, bloco, tarefa, quantidade, atualizado_em "
                            "FROM crono_tarefa_feito")
                   : str8_equal(node->string, S8("crono_tipo"))
                       ? S8("SELECT chave, ordem, nome, descricao FROM crono_tipo")
                       : str8_fmt(arena, "SELECT * FROM \"%.*s\"", (int) node->string.len,
                                  (const char *) node->string.data);
        str8_list_push(arena, &list, test_rows_conn(conn, arena, str8_to_cstr(arena, sql)));
    }
    static const char *const views[] = {"v_item", "v_crono_dia_json", "v_bloco_materia",
                                        "v_bloco_topico"};
    for (u32 i = 0; i < ARRAY_COUNT(views); i++) {
        Str8 sql = str8_fmt(arena, "SELECT * FROM %s", views[i]);
        str8_list_push(arena, &list, test_rows_conn(conn, arena, str8_to_cstr(arena, sql)));
    }
    return str8_list_join(arena, &list, S8("\n--\n"));
}

// O banco do dono antes dos Materiais (versão 2, com o edital, um cronograma e progresso em todas
// as tabelas), aberto pelo programa novo: as migrações 3 e 4 rodam, nada do que havia muda (nem o
// esquema, nem as linhas) e os materiais nascem vazios. Depois de importar o exemplo, as visões
// abrem numa conexão sem as funções do programa, como no sqlite3 dos agentes.
TEST(test_migration_from_v2)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "v2");
    test_remove_db(arena, path);
    static const char progress[] =
        "INSERT INTO marcacao (item, concluido_em) VALUES ('" CRASE "', '2026-11-10'), "
        "('" C "/sumiu', '2026-11-11');"
        "INSERT INTO abertura (item, aberto) VALUES ('" LP
        "/concordancia-regencia-crase/concordancia', 1);"
        "INSERT INTO crono_bloco_feito (data, bloco, concluido_em) "
        "VALUES ('2999-12-29', 'lp-crase', '2026-11-19 10:00:00');"
        "INSERT INTO crono_tarefa_feito (data, bloco, tarefa, quantidade, atualizado_em) "
        "VALUES ('2999-12-29', 'lp-crase', 'questoes', 12, '2026-11-19 10:30:00');"
        "INSERT INTO sessao_foco (inicio, fim, segundos, bloco_data, bloco) VALUES "
        "('2026-11-19 09:00:00', '2026-11-19 09:50:00', 3000, '2999-12-29', 'lp-crase'), "
        "('2026-11-19 23:50:00', '2026-11-20 00:20:00', 1800, NULL, NULL);"
        "INSERT INTO configuracao (chave, valor) VALUES ('tema', 'escuro'), "
        "('dia_vira_as', '03:30');";
    sqlite3 *raw = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &raw,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    Str8 error = {};
    // Os scripts de importação de hoje recusam um arquivo pelo relatório de um Db (só a conexão).
    Db refusals = {.conn = raw};
    Str8 edital_script = str8(DB_SQL_IMPORTAR, sizeof(DB_SQL_IMPORTAR));
    Str8 crono_script = TEST_EMBED(test_importar_cronograma_v4);
    bool ok =
        rc == SQLITE_OK && db_exec(raw, arena, "PRAGMA foreign_keys = ON", "v2", &error) &&
        db_exec(raw, arena, "BEGIN", "v2", &error) &&
        db_run_script(raw, arena, DB_MIGRATIONS[0], (Str8) {}, (Str8) {}, "v2", nullptr, &error) &&
        db_run_script(raw, arena, DB_MIGRATIONS[1], (Str8) {}, (Str8) {}, "v2", nullptr, &error) &&
        db_run_script(raw, arena, edital_script, test_edital, (Str8) {}, "v2", &refusals, &error) &&
        db_exec(raw, arena, "DROP TABLE temp.importacao_objeto", "v2", &error) &&
        db_run_script(raw, arena, crono_script, TEST_EMBED(test_cronograma_data),
                      S8("2026-11-19 14:00:00"), "v2", &refusals, &error) &&
        db_exec(raw, arena, "DROP TABLE temp.importacao_resumo", "v2", &error) &&
        db_run_script(raw, arena, str8_cstr(progress), (Str8) {}, (Str8) {}, "v2", nullptr,
                      &error) &&
        db_exec(raw, arena, "COMMIT", "v2", &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    v2: %.*s\n", (int) error.len, (const char *) error.data);
    }
    CHECK_STR8(test_rows_conn(raw, arena, "PRAGMA user_version"), S8("2"));
    Str8List tables = {};
    sqlite3_stmt *stmt = nullptr;
    rc = sqlite3_prepare_v3(raw,
                            "SELECT name FROM sqlite_schema WHERE type = 'table' "
                            "AND name NOT GLOB 'sqlite_*' ORDER BY name",
                            -1, 0, &stmt, nullptr);
    ASSERT(rc == SQLITE_OK);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        str8_list_push(arena, &tables, str8_copy(arena, db_column_view(stmt, 0)));
    }
    sqlite3_finalize(stmt);
    CHECK_EQ_INT(tables.count, 19);
    Str8 before = test_v2_dump(raw, arena, &tables);
    CHECK(before.len > 20000);
    CHECK_CONTAINS(before, "2999-12-29|lp-crase|questoes|12|2026-11-19 10:30:00");
    sqlite3_close(raw);

    Db *db = test_open_at(arena, path, 17, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("17"));
        CHECK_STR8(test_v2_dump(db->conn, arena, &tables), before);
        db_close(db);
    }
    // As migrações de depois da 17 (o cargo nos dados) e o resto da conferência.
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena,
                             "SELECT group_concat(chave || ':' || nome || ':' || icone || ':' || "
                             "singular || ':' || plural, ' ' ORDER BY ordem) FROM material_tipo"),
                   S8("video:Vídeo:circle-play:vídeo:vídeos pdf:PDF:file-pdf:PDF:PDFs "
                      "legislacao:Legislação:scale-balanced:lei:leis "
                      "outro:Outro:paperclip:outro:outros"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT (SELECT count(*) FROM material), (SELECT count(*) FROM "
                             "material_lote), (SELECT count(*) FROM material_feito), "
                             "(SELECT count(*) FROM youtube)"),
                   S8("0|0|0|0"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT group_concat(nome || ':' || materiais, ' ' ORDER BY ordem) "
                             "FROM v_material_materia"),
                   S8("Língua Portuguesa:0 Conhecimentos Gerais:0 Raciocínio Lógico:0 "
                      "Conhecimentos Específicos:0"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
        // O progresso de antes segue legível pelo programa novo.
        Db_Cargo cargo = {};
        CHECK(db_load_cargo(db, arena, &cargo, &error));
        CHECK_EQ_INT(cargo.done_count, 1);
        Db_Crono crono = {};
        CHECK(db_load_crono(db, arena, S8("2999-12-29"), 1, &crono, &error));
        // A conclusão à mão de antes não fica: desde a migração 50, os objetivos contam, e os dois
        // da crase estão por fazer (a teoria; 12 de 20 questões, o progresso que segue gravado).
        CHECK(crono.day_count == 1 && crono.days[0].block_count > 0 &&
              crono.days[0].blocks[0].done_at.len == 0 && crono.days[0].blocks[0].items == 2 &&
              crono.days[0].blocks[0].items_done == 0);
        CHECK(crono.day_count == 1 && crono.days[0].block_count > 0 &&
              crono.days[0].blocks[0].task_count == 2 &&
              crono.days[0].blocks[0].tasks[1].amount == 12);
        CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
        db_close(db);
    }
    // Reaberto, não migra de novo.
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
        db_close(db);
    }
    // O sqlite3 de um agente: sem youtube_id nem link_problema, as quatro visões abrem.
    raw = nullptr;
    rc = sqlite3_open_v2(str8_to_cstr(arena, path), &raw, SQLITE_OPEN_READONLY, nullptr);
    CHECK(rc == SQLITE_OK);
    CHECK_STR8(test_rows_conn(raw, arena,
                              "SELECT (SELECT count(*) FROM v_material), "
                              "(SELECT count(*) FROM v_material_materia), "
                              "(SELECT count(*) FROM v_material_topico) > 100, "
                              "(SELECT count(*) FROM v_material_por_estudar)"),
               S8("19|4|1|19"));
    rc = sqlite3_prepare_v3(raw, "SELECT youtube_id('https://youtu.be/jdqhnVUvqOc')", -1, 0, &stmt,
                            nullptr);
    CHECK(rc != SQLITE_OK);
    sqlite3_finalize(stmt);
    sqlite3_close(raw);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// ---- Formato e importação ----------------------------------------------------------------------

// A migração 6 (v5 → v6): o tipo "artigo" some, os materiais dele viram "outro" (com o progresso
// de estudo intacto) e a importação recusa "artigo" com a mensagem nova.
TEST(test_migration_v5_to_v6)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "v5");
    test_remove_db(arena, path);
    sqlite3 *raw = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &raw,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    Str8 error = {};
    bool ok = rc == SQLITE_OK && db_material_register(raw, arena, "v5", &error) &&
              db_exec(raw, arena, "PRAGMA foreign_keys = ON", "v5", &error) &&
              db_exec(raw, arena, "BEGIN", "v5", &error);
    for (u32 i = 0; ok && i < 5; i++) {
        ok = db_run_script(raw, arena, DB_MIGRATIONS[i], (Str8) {}, (Str8) {}, "v5", nullptr,
                           &error);
    }
    ok = ok &&
         db_run_script(
             raw, arena,
             str8_cstr("INSERT INTO material (chave, item, tipo, titulo, link, autor, criado_em, "
                       "alterado_em) VALUES "
                       "('lei', 'e/c/m/a', 'artigo', 'Lei', 'https://exemplo.gov.br/lei', 'dono', "
                       "'2026-11-01 10:00:00', '2026-11-01 10:00:00'), "
                       "('apostila', 'e/c/m/a', 'pdf', 'Apostila', 'https://exemplo.gov.br/a.pdf', "
                       "'dono', '2026-11-01 10:00:00', '2026-11-01 10:00:00');"
                       "INSERT INTO material_feito (material, estudado_em) VALUES "
                       "('lei', '2026-11-02 10:00:00');"),
             (Str8) {}, (Str8) {}, "v5", nullptr, &error) &&
         db_exec(raw, arena, "COMMIT", "v5", &error);
    CHECK(ok);
    CHECK_STR8(test_rows_conn(raw, arena, "PRAGMA user_version"), S8("5"));
    sqlite3_close(raw);

    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT group_concat(chave || ':' || ordem, ' ' ORDER BY ordem) "
                             "FROM material_tipo"),
                   S8("video:1 pdf:2 legislacao:3 outro:4"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT group_concat(chave || ':' || tipo, ' ' ORDER BY chave) "
                             "FROM material"),
                   S8("apostila:pdf lei:outro"));
        CHECK_STR8(test_rows(db, arena, "SELECT material FROM material_feito"), S8("lei"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

TEST(test_json_format)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 format = {};
    Str8 error = {};
    CHECK(db_json_format(db, arena, test_exemplo, &format, &error));
    CHECK_STR8(format, S8("concurseiro-materiais"));
    // A marca de ordem de bytes do Windows é aceita, como nas outras importações.
    Str8 bom = str8_fmt(arena, "\xEF\xBB\xBF%.*s", (int) test_exemplo.len,
                        (const char *) test_exemplo.data);
    CHECK_STR8(test_import(db, arena, bom, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    // Antes do SQL, a conferência de sempre (com linha e coluna) e o instante da importação.
    Db_MaterialImportStats stats = {};
    CHECK(!db_import_materiais(db, arena, S8("{\"formato\": }"), S8("2026-11-19 14:00:00"), &stats,
                               &error));
    CHECK_CONTAINS(error, "JSON inválido na linha 1, coluna");
    CHECK(!db_import_materiais(db, arena, test_exemplo, S8("2026-11-19"), &stats, &error));
    CHECK_CONTAINS(error, "o instante da importação \"2026-11-19\" não é uma data e hora");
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
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), min(chave), min(autor), min(escrito_em), "
                         "min(importado_em) FROM material_lote"),
               S8("1|exemplo-2026-11-19|claude|2026-11-19 13:00:00|2026-11-19 14:00:00"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), count(*) FILTER (WHERE lista), "
                         "count(*) FILTER (WHERE dados = 'buscar' AND imagem = 'buscar'), "
                         "count(*) FILTER (WHERE miniatura_de = id) FROM youtube"),
               S8("12|1|12|11"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), count(DISTINCT lote), min(autor), min(criado_em), "
                         "max(alterado_em) FROM material"),
               S8("19|1|claude|2026-11-19 14:00:00|2026-11-19 14:00:00"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM v_material"), S8("19"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube FROM v_material "
                         "WHERE chave = 'lp-concordancia-verbal-video'"),
               S8("jdqhnVUvqOc"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT duracao, segundos, youtube FROM v_material "
                         "WHERE chave = 'ce-licitacoes-serie-herbert'"),
               S8("4:35:48|16548|" LISTA));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave || ':' || origem, ' ' ORDER BY chave) "
                         "FROM v_material WHERE chave IN ('ce-lei-14133', "
                         "'ce-licitacoes-manual-tcu', 'cg-concordia-historia', 'lp-crase-video')"),
               S8("ce-lei-14133:planalto.gov.br ce-licitacoes-manual-tcu:portal.tcu.gov.br "
                  "cg-concordia-historia:concordia.atende.net lp-crase-video:YouTube"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao, youtube_titulo IS NULL FROM v_material "
                         "WHERE chave = 'lp-crase-video'"),
               S8("buscando|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao IS NULL FROM v_material "
                         "WHERE chave = 'ce-lei-14133'"),
               S8("1"));
    // O grupo, o assunto e o caminho: ligado ao assunto, ou a um tópico mais fundo.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT item_existe, grupo = item, geral, assunto, assunto_nome, "
                         "grupo_rotulo, materia_nome FROM v_material "
                         "WHERE chave IN ('ce-lei-14133', 'ce-modalidades-video') ORDER BY chave"),
               S8("1|1|0|" CE "/licitacoes-contratos|Licitações e contratos administrativos|"
                  "Licitações e contratos administrativos|Conhecimentos Específicos\n"
                  "1|1|0|" CE "/licitacoes-contratos|Licitações e contratos administrativos|"
                  "Licitações e contratos administrativos › Licitação › Modalidades|"
                  "Conhecimentos Específicos"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT json FROM v_material WHERE chave IN ('ce-cf-art-37', "
                         "'lp-crase-video') ORDER BY chave"),
               test_json(arena,
                         "{'chave':'ce-cf-art-37','item':'" CE
                         "/administracao-publica/principios-constitucionais','tipo':'outro',"
                         "'titulo':'Constituição Federal, art. 37','link':'https://"
                         "www.planalto.gov.br/ccivil_03/constituicao/constituicao.htm#art37',"
                         "'descricao':'Texto oficial no Planalto. O caput traz os princípios: "
                         "legalidade, impessoalidade, moralidade, publicidade e eficiência.',"
                         "'ordem':1}\n"
                         "{'chave':'lp-crase-video','item':'" CRASE "','tipo':'video',"
                         "'titulo':'Crase: as 6 regras mais cobradas','link':'https://"
                         "www.youtube.com/watch?v=5uMooAjtVis','duracao':'35:59',"
                         "'descricao':'Prof. Álvaro Ferreira. Teoria das seis regras de crase "
                         "que mais caem e questões de concurso.'}"));

    // Reimportar o mesmo arquivo: tudo igual, nenhum lote novo.
    Str8 before = test_snapshot(db, arena);
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:05:00"), S8("0 0 19 0"));
    CHECK_STR8(test_snapshot(db, arena), before);

    // Ida e volta: o json de v_material, num arquivo de outro autor, importa como igual (e igual
    // não muda o autor).
    Str8 round = test_text_conn(
        db->conn, arena,
        "SELECT json_object('formato', 'concurseiro-materiais', 'versao', 1, 'lote', "
        "json_object('chave', 'ida-volta', 'autor', 'codex', 'escrito_em', "
        "'2026-11-19 14:06:00'), 'materiais', "
        "json((SELECT json_group_array(json(json) ORDER BY chave) FROM v_material)))",
        (Str8) {}, (Str8) {});
    CHECK_STR8(test_import(db, arena, round, "2026-11-19 14:07:00"), S8("0 0 19 0"));
    CHECK_STR8(test_snapshot(db, arena), before);
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

TEST(test_durations)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    // brain/API/conteudo/materiais.md, "Duração": a forma do YouTube entra em segundos e volta na
    // forma curta.
    static const char *const cases[][3] = {
        {"35:59", "2159", "35:59"},      {"0:42", "42", "0:42"},
        {"75:00", "4500", "1:15:00"},    {"01:05:30", "3930", "1:05:30"},
        {"100:00", "6000", "1:40:00"},   {"4:35:48", "16548", "4:35:48"},
        {"999:59", "59999", "16:39:59"}, {"99:59:59", "359999", "99:59:59"},
        {"0:01", "1", "0:01"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 edit =
            str8_fmt(arena,
                     "json_set(?1, '$.materiais[0].chave', 'd%u', '$.materiais[0].duracao', "
                     "'%s')",
                     i, cases[i][0]);
        CHECK_STR8(test_import(db, arena, test_base(arena, str8_to_cstr(arena, edit)),
                               "2026-11-19 14:00:00"),
                   S8("1 0 0 0"));
        Str8 sql = str8_fmt(arena,
                            "SELECT segundos || ' ' || duracao FROM v_material "
                            "WHERE chave = 'd%u'",
                            i);
        CHECK_STR8(test_rows(db, arena, str8_to_cstr(arena, sql)),
                   str8_fmt(arena, "%s %s", cases[i][1], cases[i][2]));
    }
    db_close(db);
    arena_destroy(arena);
}

// O primeiro bloco ```json depois do título `heading` de um documento.
static Str8 test_doc_json(Str8 doc, const char *heading)
{
    u64 at = str8_find(doc, str8_cstr(heading), 0);
    u64 begin = str8_find(doc, S8("```json\n"), at);
    if (at >= doc.len || begin >= doc.len) {
        return (Str8) {};
    }
    begin += 8;
    u64 end = str8_find(doc, S8("\n```"), begin);
    return str8_substr(doc, begin, end + 1);
}

// Os dois exemplos de brain/API/conteudo/materiais.md (o do guia e o do formato) importam (no
// edital real).
TEST(test_doc_examples)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 guide = test_doc_json(TEST_EMBED(test_guia_data), "# Materiais\n");
    CHECK(guide.len > 200);
    CHECK_STR8(test_import(db, arena, guide, "2026-11-22 21:05:00"), S8("1 0 0 0"));
    Str8 format = test_doc_json(TEST_EMBED(test_guia_data), "\n## O formato\n");
    CHECK(format.len > 200);
    CHECK_STR8(test_import(db, arena, format, "2026-11-22 21:05:00"), S8("2 0 0 0"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Catálogo de mensagens ---------------------------------------------------------------------

typedef struct TestRefusal {
    const char *edit; // expressão SQL sobre ?1 (o arquivo base)
    const char *expected;
} TestRefusal;

#define LINK_INVALIDO(m) "materiais[0].link: " m

TEST(test_messages)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    static const TestRefusal cases[] = {
        {"'[]'", "o arquivo precisa ser um objeto JSON ({ ... })"},
        {"json_set(?1, '$.formato', 'concurseiro-material')",
         "formato: precisa ser \"concurseiro-materiais\""},
        {"json_set(?1, '$.versao', 2)",
         "versao: a versão 2 não é lida por este programa (ele lê a versão 1)"},
        {"json_set(?1, '$.versao', '1')", "versao: precisa ser um número inteiro"},
        {"json_remove(?1, '$.lote')", "lote: campo obrigatório ausente"},
        {"json_set(?1, '$.lote', 'x')", "lote: precisa ser um objeto ({ ... })"},
        {"json_set(?1, '$.plano', json('{}'))", "plano: campo desconhecido"},
        {"json_remove(?1, '$.lote.chave')", "lote.chave: campo obrigatório ausente"},
        {"json_set(?1, '$.lote.autor', 'gpt')",
         "lote.autor: \"gpt\" não é um autor conhecido (use claude, codex, gemini ou dono)"},
        {"json_set(?1, '$.lote.escrito_em', '2026-11-19')",
         "lote.escrito_em: \"2026-11-19\" não é uma data e hora válida (use AAAA-MM-DD "
         "HH:MM:SS)"},
        {"json_set(?1, '$.lote.escrito_em', '2027-01-01 00:00:00')",
         "lote.escrito_em: \"2027-01-01 00:00:00\" vem depois da importação (2026-11-19 "
         "14:00:00): escrito_em é quando você leu o banco para escrever o arquivo"},
        {"json_set(?1, '$.lote.nota', '')", "lote.nota: o texto está vazio"},
        {"json_set(?1, '$.materiais', json('[]'))", "materiais: a lista está vazia"},
        {"json_set(?1, '$.materiais', json((WITH RECURSIVE n (i) AS (SELECT 0 UNION ALL "
         "SELECT i + 1 FROM n WHERE i < 500) SELECT json_group_array(json_object('chave', "
         "'m' || i, 'apagar', json('true'))) FROM n)))",
         "materiais: a lista tem 501 elementos (máximo 500)"},
        {"json_set(?1, '$.materiais', json_object())",
         "materiais: precisa ser uma lista ([ ... ])"},
        {"json_set(?1, '$.materiais', json_array('x'))",
         "materiais[0]: precisa ser um objeto ({ ... })"},
        {"json_set(?1, '$.materiais[0].chave', 'LP_Crase')",
         "materiais[0].chave: \"LP_Crase\" não é uma chave válida (use a-z, 0-9 e hífen)"},
        {"json_set(?1, '$.materiais[0].chave', 'crase-')",
         "materiais[0].chave: \"crase-\" não é uma chave válida (use a-z, 0-9 e hífen)"},
        {"json_set(?1, '$.materiais[0].chave', replace(hex(zeroblob(65)), '00', 'a'))",
         "materiais[0].chave: a chave tem 65 caracteres (máximo 64)"},
        {"json_remove(?1, '$.materiais[0].chave')",
         "materiais[0].chave: campo obrigatório ausente"},
        {"json_set(?1, '$.materiais[0].url', 'https://x.com')",
         "materiais[0].url: campo desconhecido"},
        {"replace(?1, '\"titulo\":\"Teste\"', '\"titulo\":\"Teste\",\"titulo\":\"Outro\"')",
         "materiais[0].titulo: o campo aparece mais de uma vez"},
        {"json_remove(?1, '$.materiais[0].item')", "materiais[0].item: campo obrigatório ausente"},
        {"json_set(?1, '$.materiais[0].item', json('null'))",
         "materiais[0].item: campo obrigatório ausente"},
        {"json_set(?1, '$.materiais[0].item', '" LP "/crases')",
         "materiais[0].item: \"" LP
         "/crases\" não é chave de item de edital importado (use a chave "
         "completa: edital/cargo/matéria/...)"},
        {"json_set(?1, '$.materiais[0].item', "
         "'lingua-portuguesa/concordancia-regencia-crase/crase')",
         "materiais[0].item: \"lingua-portuguesa/concordancia-regencia-crase/crase\" não é chave "
         "de item de edital importado "
         "(use a chave completa: edital/cargo/matéria/...)"},
        {"json_set(?1, '$.materiais[0].item', 3)", "materiais[0].item: precisa ser um texto"},
        {"json_set(?1, '$.materiais[0].tipo', 'aula')",
         "materiais[0].tipo: \"aula\" não é um tipo de material (use video, pdf, legislacao, "
         "outro)"},
        {"json_set(?1, '$.materiais[0].titulo', '')", "materiais[0].titulo: o texto está vazio"},
        {"json_set(?1, '$.materiais[0].titulo', replace(hex(zeroblob(121)), '00', 'x'))",
         "materiais[0].titulo: o texto tem 121 caracteres (máximo 120)"},
        {"json_set(?1, '$.materiais[0].titulo', 'a' || char(10) || 'b')",
         "materiais[0].titulo: o texto tem caractere de controle (quebra de linha, tabulação...)"},
        {"json_set(?1, '$.materiais[0].titulo', 'a' || char(8232) || 'b')",
         "materiais[0].titulo: o texto tem caractere de controle (quebra de linha, tabulação...)"},
        {"replace(?1, '\"titulo\":\"Teste\"', '\"titulo\":\"Te\\u0000ste\"')",
         "materiais[0].titulo: o texto tem caractere de controle (quebra de linha, tabulação...)"},
        {"replace(?1, '\"titulo\":\"Teste\"', '\"titulo\":\"Te\\ud800ste\"')",
         "materiais[0].titulo: o texto tem um \\u sem par (metade de um caractere UTF-16)"},
        {"json_set(?1, '$.materiais[0].titulo', 'Crase ')",
         "materiais[0].titulo: o texto tem espaço sobrando no início ou no fim"},
        {"json_set(?1, '$.materiais[0].titulo', char(160) || 'Crase')",
         "materiais[0].titulo: o texto tem espaço sobrando no início ou no fim"},
        {"json_set(?1, '$.materiais[0].titulo', 'Crase' || char(65279))",
         "materiais[0].titulo: o texto tem espaço sobrando no início ou no fim"},
        {"json_remove(?1, '$.materiais[0].link')", "materiais[0].link: campo obrigatório ausente"},
        {"json_set(?1, '$.materiais[0].tipo', 'pdf', '$.materiais[0].link', "
         "'ftp://exemplo.com/a.pdf')",
         LINK_INVALIDO(DB_LINK_SCHEME)},
        {"json_set(?1, '$.materiais[0].tipo', 'pdf', '$.materiais[0].link', "
         "'Documentos/apostila.pdf')",
         LINK_INVALIDO(DB_LINK_SCHEME)},
        {"json_set(?1, '$.materiais[0].tipo', 'pdf', '$.materiais[0].link', "
         "'file:///home/dahaka/a.pdf')",
         LINK_INVALIDO(DB_LINK_FILE)},
        {"json_set(?1, '$.materiais[0].tipo', 'outro', '$.materiais[0].link', 'https://')",
         LINK_INVALIDO(DB_LINK_ADDRESS)},
        {"json_set(?1, '$.materiais[0].tipo', 'pdf', '$.materiais[0].link', "
         "'https://exemplo.com/a b.pdf')",
         LINK_INVALIDO(DB_LINK_SPACE)},
        {"json_set(?1, '$.materiais[0].tipo', 'outro', '$.materiais[0].link', "
         "'C:\\Downloads\\instalar.exe')",
         LINK_INVALIDO(DB_LINK_PROGRAM)},
        {"json_set(?1, '$.materiais[0].tipo', 'outro', '$.materiais[0].link', "
         "'https://exemplo.com/' || replace(hex(zeroblob(1981)), '00', 'a'))",
         "materiais[0].link: o texto tem 2001 caracteres (máximo 2000)"},
        {"json_set(?1, '$.materiais[0].tipo', 'outro')",
         "materiais[0].tipo: o link é do YouTube; o tipo é \"video\", não \"outro\""},
        {"json_set(?1, '$.materiais[0].tipo', 'artigo')",
         "materiais[0].tipo: tipo 'artigo' não existe mais: use 'outro'"},
        {"json_set(?1, '$.materiais[0].duracao', '1h20')",
         "materiais[0].duracao: \"1h20\" não é uma duração válida (use M:SS ou H:MM:SS, como o "
         "YouTube mostra: \"42:18\", \"1:05:30\")"},
        {"json_set(?1, '$.materiais[0].duracao', 2538)",
         "materiais[0].duracao: precisa ser um texto (M:SS ou H:MM:SS, como o YouTube mostra)"},
        {"json_set(?1, '$.materiais[0].duracao', '0:00')",
         "materiais[0].duracao: a duração é zero"},
        {"json_set(?1, '$.materiais[0].duracao', '00:00:00')",
         "materiais[0].duracao: a duração é zero"},
        {"json_set(?1, '$.materiais[0].duracao', '1:60')",
         "materiais[0].duracao: \"1:60\" não é uma duração válida (use M:SS ou H:MM:SS, como o "
         "YouTube mostra: \"42:18\", \"1:05:30\")"},
        {"json_set(?1, '$.materiais[0].duracao', '100:00:00')",
         "materiais[0].duracao: \"100:00:00\" não é uma duração válida (use M:SS ou H:MM:SS, como "
         "o YouTube mostra: \"42:18\", \"1:05:30\")"},
        {"json_set(?1, '$.materiais[0].duracao', '35')",
         "materiais[0].duracao: \"35\" não é uma duração válida (use M:SS ou H:MM:SS, como o "
         "YouTube mostra: \"42:18\", \"1:05:30\")"},
        {"json_set(?1, '$.materiais[0].duracao', '1:5')",
         "materiais[0].duracao: \"1:5\" não é uma duração válida (use M:SS ou H:MM:SS, como o "
         "YouTube mostra: \"42:18\", \"1:05:30\")"},
        {"json_set(?1, '$.materiais[0].descricao', 'a' || char(9) || 'b')",
         "materiais[0].descricao: o texto tem caractere de controle (só a quebra de linha é "
         "aceita)"},
        {"json_set(?1, '$.materiais[0].descricao', 'Resumo.' || char(10))",
         "materiais[0].descricao: o texto tem espaço sobrando no início ou no fim"},
        {"json_set(?1, '$.materiais[0].descricao', replace(hex(zeroblob(301)), '00', 'x'))",
         "materiais[0].descricao: o texto tem 301 caracteres (máximo 300)"},
        {"json_set(?1, '$.materiais[0].ordem', 0)",
         "materiais[0].ordem: 0 está fora da faixa (1 a 999)"},
        {"json_set(?1, '$.materiais[0].ordem', 1000)",
         "materiais[0].ordem: 1000 está fora da faixa (1 a 999)"},
        {"json_set(?1, '$.materiais[0].ordem', '1')",
         "materiais[0].ordem: precisa ser um número inteiro"},
        {"json_set(?1, '$.materiais[0].ordem', 1.5)",
         "materiais[0].ordem: precisa ser um número inteiro"},
        {"json_set(?1, '$.materiais', json_array(json_object('chave', 'x', 'apagar', "
         "json('false'))))",
         "materiais[0].apagar: só aceita true (para manter o material, tire o campo)"},
        {"json_set(?1, '$.materiais', json_array(json_object('chave', 'x', 'apagar', "
         "json('true'), 'titulo', 'X')))",
         "materiais[0].apagar: um material com \"apagar\" leva só a chave"},
        {"json_insert(?1, '$.materiais[#]', json_object('chave', 'teste', 'apagar', "
         "json('true')))",
         "materiais[1].chave: \"teste\" repete a chave de materiais[0]"},
        {"json_set(?1, '$.materiais[0].chave', 'dono-teste')",
         "materiais[0].chave: \"dono-teste\" é uma chave do app (os materiais que o dono cadastra "
         "começam com dono-); use outra chave"},
        // A primeira falha na ordem do arquivo; dentro do material, na ordem dos campos.
        {"json_set(?1, '$.materiais', json_array(json_set(?1 -> '$.materiais[0]', '$.chave', 'a', "
         "'$.titulo', ''), json_set(?1 -> '$.materiais[0]', '$.chave', 'b', '$.tipo', 'aula')))",
         "materiais[0].titulo: o texto está vazio"},
        {"json_set(?1, '$.materiais[0].tipo', 'aula', '$.materiais[0].titulo', '')",
         "materiais[0].tipo: \"aula\" não é um tipo de material (use video, pdf, legislacao, "
         "outro)"},
        {"json_set(?1, '$.versao', 2, '$.materiais[0].titulo', '')",
         "versao: a versão 2 não é lida por este programa (ele lê a versão 1)"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 json = test_base(arena, cases[i].edit);
        test_refused(db, arena, json, "2026-11-19 14:00:00", str8_cstr(cases[i].expected));
    }
    // Várias falhas num arquivo: todas no relatório, na ordem do arquivo (o lote antes dos
    // materiais; num material, na ordem dos campos).
    Str8 several =
        test_base(arena, "json_set(?1, '$.materiais[0].ordem', 0, '$.materiais[0].tipo', "
                         "'aula', '$.lote.autor', 'gpt')");
    test_refused(
        db, arena, several, "2026-11-19 14:00:00",
        S8("lote.autor: \"gpt\" não é um autor conhecido (use claude, codex, gemini ou dono)"));
    Db_ImportReport several_report = db_last_import_report(db);
    CHECK_EQ_INT(several_report.failure_count, 3);
    if (several_report.failure_count == 3) {
        CHECK_STR8(several_report.failures[1].path, S8("materiais[0].tipo"));
        CHECK_STR8(several_report.failures[1].code, S8("valor"));
        CHECK_STR8(several_report.failures[2].path, S8("materiais[0].ordem"));
        CHECK_STR8(several_report.failures[2].code, S8("faixa"));
    }

    // Os válidos: null é ausente, quebra de linha no meio da descrição, arquivo local (a origem é
    // o nome do arquivo), "apagar" de quem não existe (nada muda, nenhum lote).
    CHECK_STR8(
        test_import(db, arena,
                    test_base(arena, "json_set(?1, '$.materiais[0].descricao', json('null'), "
                                     "'$.materiais[0].ordem', json('null'))"),
                    "2026-11-19 14:00:00"),
        S8("1 0 0 0"));
    CHECK_STR8(test_import(db, arena,
                           test_base(arena, "json_set(?1, '$.materiais[0].chave', 'd1', "
                                            "'$.materiais[0].descricao', 'Linha um.' || char(10) "
                                            "|| 'Linha dois.')"),
                           "2026-11-19 14:00:00"),
               S8("1 0 0 0"));
    CHECK_STR8(test_import(db, arena,
                           test_base(arena, "json_remove(json_set(?1, '$.materiais[0].chave', "
                                            "'d5', '$.materiais[0].tipo', 'pdf', "
                                            "'$.materiais[0].link', "
                                            "'C:\\Users\\dahaka\\Documents\\apostila.pdf'), "
                                            "'$.materiais[0].duracao')"),
                           "2026-11-19 14:00:00"),
               S8("1 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT origem, segundos IS NULL, duracao IS NULL, youtube IS NULL "
                         "FROM v_material WHERE chave = 'd5'"),
               S8("apostila.pdf|1|1|1"));
    CHECK_STR8(test_rows(db, arena, "SELECT descricao FROM v_material WHERE chave = 'd1'"),
               S8("Linha um.\nLinha dois."));
    Str8 lotes = test_rows(db, arena, "SELECT count(*) FROM material_lote");
    CHECK_STR8(test_import(db, arena,
                           test_base(arena, "json_set(?1, '$.materiais', json_array(json_object("
                                            "'chave', 'nunca-existiu', 'apagar', json('true'))))"),
                           "2026-11-19 14:00:00"),
               S8("0 0 0 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM material_lote"), lotes);
    db_close(db);
    arena_destroy(arena);
}

// ---- Concorrência, progresso e o dono ----------------------------------------------------------

// O cadastro pelo popup, com os campos que importam no teste.
static Db_MaterialInput test_input(const char *item, const char *type, const char *title,
                                   const char *link, i32 seconds, const char *description)
{
    return (Db_MaterialInput) {.item = str8_cstr(item),
                               .type = str8_cstr(type),
                               .title = str8_cstr(title),
                               .link = str8_cstr(link),
                               .seconds = seconds,
                               .description = str8_cstr(description)};
}

// O alterado_em de um material (o `seen` do popup).
static Str8 test_changed_at(Db *db, Arena *arena, const char *key)
{
    return test_text_conn(db->conn, arena, "SELECT alterado_em FROM material WHERE chave = ?1",
                          str8_cstr(key), (Str8) {});
}

// A linha do tempo da prova: o exemplo importado, o dono edita, outro agente importa, arquivos
// velhos recusados com quem mudou e quando, o progresso que não sai, a lápide, o arquivo novo que
// recria, o cadastro do dono, a exclusão e o desfazer.
TEST(test_timeline)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));

    // O dono edita um material do agente: passa a ser dele. Salvar de novo sem mudar nada não
    // muda nada.
    Db_MaterialInput lrf =
        test_input(LRF, "video", "LRF em 45 minutos", "https://www.youtube.com/watch?v=f9q7yTBLDWY",
                   2671, "Resumo da LRF.");
    CHECK(db_save_material(db, arena, S8("ce-lrf-video"),
                           test_changed_at(db, arena, "ce-lrf-video"), &lrf,
                           S8("2026-11-19 15:00:00"), nullptr, &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT autor, lote IS NULL, alterado_em, titulo, segundos, descricao, "
                         "ordem FROM material WHERE chave = 'ce-lrf-video'"),
               S8("dono|1|2026-11-19 15:00:00|LRF em 45 minutos|2671|Resumo da LRF.|2"));
    CHECK(db_save_material(db, arena, S8("ce-lrf-video"), S8("2026-11-19 15:00:00"), &lrf,
                           S8("2026-11-19 15:30:00"), nullptr, &error));
    CHECK_STR8(test_changed_at(db, arena, "ce-lrf-video"), S8("2026-11-19 15:00:00"));

    // O arquivo escrito antes da edição é recusado; o lido depois muda o material.
    Str8 index = test_index(arena, test_exemplo, "ce-lrf-video");
    test_refused(db, arena, test_exemplo, "2026-11-19 15:10:00",
                 str8_fmt(arena,
                          "materiais[%.*s]: o material \"ce-lrf-video\" mudou depois que este "
                          "arquivo foi escrito (2026-11-19 13:00:00): o dono o editou no app em "
                          "2026-11-19 15:00:00; leia o material de novo (v_material) e refaça o "
                          "arquivo",
                          (int) index.len, (const char *) index.data));
    Str8 novo = test_edit(arena, test_exemplo,
                          "json_set(?1, '$.lote.escrito_em', "
                          "'2026-11-19 15:20:00')");
    CHECK_STR8(test_import(db, arena, novo, "2026-11-19 15:25:00"), S8("0 1 18 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT autor, titulo, alterado_em FROM material "
                         "WHERE chave = 'ce-lrf-video'"),
               S8("claude|LRF em 40 minutos|2026-11-19 15:25:00"));
    // Outro agente importou depois: o arquivo do primeiro é recusado, com o nome do lote.
    Str8 outro = test_base(arena, "json_set(?1, '$.materiais[0].chave', 'ce-lrf-video', "
                                  "'$.materiais[0].item', '" LRF "', '$.materiais[0].titulo', "
                                  "'LRF: resumo', '$.materiais[0].link', "
                                  "'https://www.youtube.com/watch?v=f9q7yTBLDWY', "
                                  "'$.materiais[0].duracao', '44:31', '$.lote.chave', "
                                  "'revisao-lrf', '$.lote.autor', 'codex', '$.lote.escrito_em', "
                                  "'2026-11-19 15:40:00')");
    CHECK_STR8(test_import(db, arena, outro, "2026-11-19 15:45:00"), S8("0 1 0 0"));
    test_refused(db, arena, novo, "2026-11-19 15:50:00",
                 str8_fmt(arena,
                          "materiais[%.*s]: o material \"ce-lrf-video\" mudou depois que este "
                          "arquivo foi escrito (2026-11-19 15:20:00): codex importou "
                          "\"revisao-lrf\" em 2026-11-19 15:45:00; leia o material de novo "
                          "(v_material) e refaça o arquivo",
                          (int) index.len, (const char *) index.data));

    // O progresso é do dono: um material estudado não sai por arquivo.
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2026-11-19 16:00:00"),
                                  &error));
    CHECK(!db_set_material_studied(db, arena, S8("nao-existe"), true, S8("2026-11-19 16:00:00"),
                                   &error));
    CHECK_CONTAINS(error, "o material \"nao-existe\" não existe ou foi excluído");
    CHECK(!db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("ontem"), &error));
    Str8 limpeza = test_base(arena, "json_set(?1, '$.lote.chave', 'limpeza', '$.lote.escrito_em', "
                                    "'2026-11-19 16:10:00', '$.materiais', json_array("
                                    "json_object('chave', 'lp-crase-video', 'apagar', "
                                    "json('true'))))");
    test_refused(db, arena, limpeza, "2026-11-19 16:15:00",
                 S8("materiais[0].apagar: o material \"lp-crase-video\" foi estudado (2026-11-19 "
                    "16:00:00) e não sai: o progresso é do dono"));
    // Sem progresso, vira lápide; apagar o que não existe não faz nada.
    limpeza = test_edit(arena, limpeza,
                        "json_set(?1, '$.materiais', json_array(json_object('chave', "
                        "'rl-probabilidade-aula-1', 'apagar', json('true')), json_object('chave', "
                        "'nao-existe', 'apagar', json('true'))))");
    CHECK_STR8(test_import(db, arena, limpeza, "2026-11-19 16:15:00"), S8("0 0 0 1"));
    CHECK_STR8(test_report_outcome(db, "material", "rl-probabilidade-aula-1"), S8("apagado"));
    CHECK_STR8(test_report_outcome(db, "material", "nao-existe"), S8("ausente"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM v_material WHERE chave = 'rl-probabilidade-aula-1'"),
               S8("0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT m.excluido_em, l.chave, m.titulo FROM material AS m JOIN "
                         "material_lote AS l ON l.id = m.excluido_lote "
                         "WHERE m.chave = 'rl-probabilidade-aula-1'"),
               S8("2026-11-19 16:15:00|limpeza|Probabilidade para concursos, aula 1"));
    CHECK(!db_set_material_studied(db, arena, S8("rl-probabilidade-aula-1"), true,
                                   S8("2026-11-19 16:16:00"), &error));
    // O arquivo escrito antes da exclusão não traz o material de volta; o escrito depois, sim.
    Str8 sem_lrf = test_edit(arena, novo,
                             "json_set(?1, '$.materiais', json((SELECT json_group_array("
                             "json(value)) FROM json_each(?1, '$.materiais') "
                             "WHERE value ->> '$.chave' <> 'ce-lrf-video')))");
    Str8 index_p = test_index(arena, sem_lrf, "rl-probabilidade-aula-1");
    test_refused(db, arena, sem_lrf, "2026-11-19 16:20:00",
                 str8_fmt(arena,
                          "materiais[%.*s]: o material \"rl-probabilidade-aula-1\" foi excluído "
                          "depois que este arquivo foi escrito (2026-11-19 15:20:00): claude o "
                          "apagou com \"limpeza\" em 2026-11-19 16:15:00; tire-o do arquivo, ou "
                          "leia o banco de novo (v_material) se ele deve voltar",
                          (int) index_p.len, (const char *) index_p.data));
    sem_lrf = test_edit(arena, sem_lrf, "json_set(?1, '$.lote.escrito_em', '2026-11-19 16:30:00')");
    CHECK_STR8(test_import(db, arena, sem_lrf, "2026-11-19 16:31:00"), S8("1 0 17 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT criado_em, alterado_em, excluido_em IS NULL, excluido_lote IS "
                         "NULL FROM material WHERE chave = 'rl-probabilidade-aula-1'"),
               S8("2026-11-19 14:00:00|2026-11-19 16:31:00|1|1"));

    // O cadastro do dono: chaves pela hora, "-2" no mesmo segundo; no grupo, depois dos do
    // agente, pela criação.
    Str8 c1 = {};
    Str8 c2 = {};
    i64 journal = test_journal_last(db, arena);
    Db_MaterialInput apostila =
        test_input(CRASE, "pdf", "Apostila de crase", "/home/dahaka/Documentos/Crase.pdf", 0,
                   "Resumo\ncom exemplos");
    Db_MaterialInput shorts = test_input(CRASE, "video", "Crase em 4 minutos",
                                         "https://www.youtube.com/shorts/aS-ZDEQTK5M", 240, "");
    CHECK(db_save_material(db, arena, (Str8) {}, (Str8) {}, &apostila, S8("2026-11-19 17:00:00"),
                           &c1, &error));
    CHECK(db_save_material(db, arena, (Str8) {}, (Str8) {}, &shorts, S8("2026-11-19 17:00:00"), &c2,
                           &error));
    CHECK_STR8(c1, S8("dono-20261119-170000"));
    CHECK_STR8(c2, S8("dono-20261119-170000-2"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave, ' ' ORDER BY grupo_pos, ordem IS NULL, ordem, "
                         "criado_em, chave) FROM v_material WHERE grupo = '" CRASE "'"),
               S8("lp-crase-video dono-20261119-170000 dono-20261119-170000-2"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT autor, lote IS NULL, ordem IS NULL, youtube IS NULL, "
                         "segundos IS NULL, descricao FROM material "
                         "WHERE chave = 'dono-20261119-170000'"),
               S8("dono|1|1|1|1|Resumo\ncom exemplos"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT m.youtube, m.descricao IS NULL, y.lista, y.dados, y.imagem "
                         "FROM material AS m JOIN youtube AS y ON y.id = m.youtube "
                         "WHERE m.chave = 'dono-20261119-170000-2'"),
               S8("aS-ZDEQTK5M|1|0|buscar|buscar"));
    // Um arquivo não cria chave do app, mas muda um material do dono se foi escrito depois.
    test_refused(db, arena, test_base(arena, "json_set(?1, '$.materiais[0].chave', 'dono-meu')"),
                 "2026-11-19 17:05:00",
                 S8("materiais[0].chave: \"dono-meu\" é uma chave do app (os materiais que o dono "
                    "cadastra começam com dono-); use outra chave"));
    Str8 revista = test_base(arena, "json_remove(json_set(?1, '$.materiais[0].chave', "
                                    "'dono-20261119-170000', '$.materiais[0].tipo', 'pdf', "
                                    "'$.materiais[0].link', '/home/dahaka/Documentos/Crase.pdf', "
                                    "'$.materiais[0].titulo', 'Apostila de crase (revista)', "
                                    "'$.lote.escrito_em', '2026-11-19 17:06:00'), "
                                    "'$.materiais[0].duracao')");
    CHECK_STR8(test_import(db, arena, revista, "2026-11-19 17:07:00"), S8("0 1 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT autor, titulo FROM material WHERE chave = 'dono-20261119-170000'"),
               S8("claude|Apostila de crase (revista)"));

    // A exclusão pelo popup confere o material como o dono o viu: mudado depois (um agente o
    // reescreveu), ele não é excluído.
    Str8 seen =
        test_rows(db, arena, "SELECT alterado_em FROM material WHERE chave = 'ce-atos-video'");
    CHECK(!db_delete_material(db, arena, S8("ce-atos-video"), S8("2026-11-19 00:00:00"),
                              S8("2026-11-19 17:09:00"), &error));
    CHECK_CONTAINS(error, "mudou depois que você o abriu");
    CHECK_STR8(
        test_rows(db, arena, "SELECT count(*) FROM v_material WHERE chave = 'ce-atos-video'"),
        S8("1"));

    // Exclusão e desfazer pelo dono: o material volta exatamente como era, com o progresso.
    Str8 row = test_rows(db, arena, "SELECT * FROM material WHERE chave = 'ce-atos-video'");
    CHECK(db_set_material_studied(db, arena, S8("ce-atos-video"), true, S8("2026-11-19 17:10:00"),
                                  &error));
    CHECK(db_delete_material(db, arena, S8("ce-atos-video"), seen, S8("2026-11-19 17:11:00"),
                             &error));
    CHECK_STR8(
        test_rows(db, arena, "SELECT count(*) FROM v_material WHERE chave = 'ce-atos-video'"),
        S8("0"));
    CHECK(!db_delete_material(db, arena, S8("ce-atos-video"), (Str8) {}, S8("2026-11-19 17:11:30"),
                              &error));
    CHECK_CONTAINS(error, "não existe ou já foi excluído");
    CHECK(db_restore_material(db, arena, S8("ce-atos-video"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM material WHERE chave = 'ce-atos-video'"), row);
    CHECK_STR8(
        test_rows(db, arena, "SELECT estudado_em FROM v_material WHERE chave = 'ce-atos-video'"),
        S8("2026-11-19 17:10:00"));
    CHECK(!db_restore_material(db, arena, S8("ce-atos-video"), &error));
    CHECK_CONTAINS(error, "não foi excluído pelo app (nada a restaurar)");
    // No diário: o cadastro, o estudado, a exclusão e o desfazer pelos gatilhos, o arquivo pelo
    // relatório (com o ator da conexão, aqui o padrão: o dono); as recusas não entram.
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("dono|material|dono-20261119-170000|criou\n"
                  "dono|material|dono-20261119-170000-2|criou\n"
                  "dono|material|dono-20261119-170000|alterou\n"
                  "dono|material|ce-atos-video|estudou\ndono|material|ce-atos-video|apagou\n"
                  "dono|material|ce-atos-video|restaurou"));
    CHECK_STR8(test_rows(db, arena,
                         str8_to_cstr(arena, str8_fmt(arena,
                                                      "SELECT group_concat(DISTINCT cargo) FROM "
                                                      "mudanca WHERE id > %lld",
                                                      (long long) journal))),
               S8(C));
    // A exclusão feita por um arquivo não se desfaz pelo app.
    CHECK(!db_restore_material(db, arena, S8("nao-existe"), &error));
    CHECK(db_delete_material(db, arena, S8("ce-atos-video"), (Str8) {}, S8("2026-11-19 17:12:00"),
                             &error));
    Str8 velho = test_base(arena, "json_set(?1, '$.materiais[0].chave', 'ce-atos-video', "
                                  "'$.materiais[0].item', '" CE
                                  "/administracao-publica/atos-administrativos', "
                                  "'$.materiais[0].link', "
                                  "'https://www.youtube.com/watch?v=KlWYfDPJpGQ', "
                                  "'$.materiais[0].titulo', 'Atos')");
    test_refused(db, arena, velho, "2026-11-19 17:13:00",
                 S8("materiais[0]: o material \"ce-atos-video\" foi excluído depois que este "
                    "arquivo foi escrito (2026-11-19 13:00:00): o dono o excluiu no app em "
                    "2026-11-19 17:12:00; tire-o do arquivo, ou leia o banco de novo (v_material) "
                    "se ele deve voltar"));
    CHECK(db_restore_material(db, arena, S8("ce-atos-video"), &error));
    // Desmarcar e marcar de novo com o instante antigo (o desfazer da tela).
    CHECK(db_set_material_studied(db, arena, S8("ce-atos-video"), false, (Str8) {}, &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM material_feito WHERE material = 'ce-atos-video'"),
               S8("0"));
    CHECK(db_set_material_studied(db, arena, S8("ce-atos-video"), false, (Str8) {}, &error));
    CHECK(db_set_material_studied(db, arena, S8("ce-atos-video"), true, S8("2026-11-19 17:10:00"),
                                  &error));

    // Cobertura: o material do assunto cobre os tópicos dele; os do tópico, o próprio tópico.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT materiais, proprios, estudados, videos, textos FROM "
                         "v_material_topico WHERE chave = '" CRASE "'"),
               S8("3|3|1|2|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT materiais, proprios, estudados, segundos FROM v_material_topico "
                         "WHERE chave = '" CE "/licitacoes-contratos/contratos/alteracao'"),
               S8("3|0|0|16548"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT count(*) > 100 FROM v_material_topico WHERE materiais = 0"),
        S8("1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT (SELECT sum(materiais) || ' ' || sum(estudados) FROM "
                         "v_material_materia) = (SELECT count(*) || ' ' || count(estudado_em) "
                         "FROM v_material), (SELECT count(*) FROM v_material_por_estudar) = "
                         "(SELECT count(*) - count(estudado_em) FROM v_material)"),
               S8("1|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT topicos > 1, topicos_marcados FROM v_material_por_estudar "
                         "WHERE chave = 'ce-lei-14133'"),
               S8("1|0"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
    db_close(db);
    arena_destroy(arena);
}

#define X10 "xxxxxxxxxx"

// O popup aberto enquanto um agente importa: a edição confere o alterado_em de quando abriu.
TEST(test_save_conflicts)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    Str8 seen = test_changed_at(db, arena, "lp-crase-video");
    Db_MaterialInput crase = test_input(CRASE, "video", "Crase",
                                        "https://www.youtube.com/watch?v=5uMooAjtVis", 2159, "");
    // Um agente muda o material com o popup aberto: nada é gravado, e o erro vem vazio.
    Str8 file = test_edit(arena, test_exemplo,
                          "json_set(?1, '$.lote.escrito_em', '2026-11-19 14:30:00', "
                          "'$.materiais[0].titulo', 'Crase: regras')");
    CHECK_STR8(test_import(db, arena, file, "2026-11-19 14:31:00"), S8("0 1 18 0"));
    Str8 before = test_snapshot(db, arena);
    CHECK(!db_save_material(db, arena, S8("lp-crase-video"), seen, &crase,
                            S8("2026-11-19 14:40:00"), nullptr, &error));
    CHECK_EQ_INT(error.len, 0);
    CHECK_STR8(test_snapshot(db, arena), before);
    // Reaberto o popup (o alterado_em novo), grava.
    seen = test_changed_at(db, arena, "lp-crase-video");
    CHECK(db_save_material(db, arena, S8("lp-crase-video"), seen, &crase, S8("2026-11-19 14:41:00"),
                           nullptr, &error));
    // Excluído depois que o popup abriu: o mesmo aviso.
    seen = test_changed_at(db, arena, "lp-crase-video");
    CHECK(db_delete_material(db, arena, S8("lp-crase-video"), (Str8) {}, S8("2026-11-19 14:42:00"),
                             &error));
    CHECK(!db_save_material(db, arena, S8("lp-crase-video"), seen, &crase,
                            S8("2026-11-19 14:43:00"), nullptr, &error));
    CHECK_EQ_INT(error.len, 0);
    CHECK(!db_save_material(db, arena, S8("nunca-existiu"), seen, &crase, S8("2026-11-19 14:43:00"),
                            nullptr, &error));
    CHECK_CONTAINS(error, "o material \"nunca-existiu\" não existe");

    // As regras da importação, campo a campo, como "campo: motivo".
    typedef struct {
        Db_MaterialInput in;
        const char *expected;
    } Case;
    Case cases[] = {
        {test_input(CRASE "s", "pdf", "Apostila", "/home/x.pdf", 0, ""),
         "item: \"" CRASE "s\" não é item de edital importado"},
        {test_input(CRASE, "aula", "Apostila", "/home/x.pdf", 0, ""),
         "tipo: \"aula\" não é um tipo de material"},
        {test_input(CRASE, "pdf", "", "/home/x.pdf", 0, ""), "titulo: o texto está vazio"},
        {test_input(CRASE, "pdf", X10 X10 X10 X10 X10 X10 X10 X10 X10 X10 X10 X10 "x",
                    "/home/x.pdf", 0, ""),
         "titulo: o texto tem 121 caracteres (máximo 120)"},
        {test_input(CRASE, "pdf", "Apos\ttila", "/home/x.pdf", 0, ""),
         "titulo: o texto tem caractere de controle (quebra de linha, tabulação...)"},
        {test_input(CRASE, "pdf", " Apostila", "/home/x.pdf", 0, ""),
         "titulo: o texto tem espaço sobrando no início ou no fim"},
        {test_input(CRASE, "pdf", "Apostila", "", 0, ""), "link: o texto está vazio"},
        {test_input(CRASE, "pdf", "Apostila", "Documentos/x.pdf", 0, ""), "link: " DB_LINK_SCHEME},
        {test_input(CRASE, "pdf", "Apostila", "/home/x.pdf ", 0, ""),
         "link: o texto tem espaço sobrando no início ou no fim"},
        {test_input(CRASE, "pdf", "Apostila", "https://www.youtube.com/watch?v=5uMooAjtVis", 0, ""),
         "tipo: o link é do YouTube; o tipo é \"video\""},
        {test_input(CRASE, "pdf", "Apostila", "/home/x.pdf", -5, ""),
         "segundos: -5 está fora da faixa (1 a 359999)"},
        {test_input(CRASE, "pdf", "Apostila", "/home/x.pdf", 360000, ""),
         "segundos: 360000 está fora da faixa (1 a 359999)"},
        {test_input(CRASE, "pdf", "Apostila", "/home/x.pdf", 0, "a\tb"),
         "descricao: o texto tem caractere de controle (só a quebra de linha é aceita)"},
        {test_input(CRASE, "pdf", "Apostila", "/home/x.pdf", 0, "a\n"),
         "descricao: o texto tem espaço sobrando no início ou no fim"},
    };
    before = test_snapshot(db, arena);
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 key = {};
        CHECK(!db_save_material(db, arena, (Str8) {}, (Str8) {}, &cases[i].in,
                                S8("2026-11-19 15:00:00"), &key, &error));
        CHECK_STR8(error, str8_cstr(cases[i].expected));
        CHECK_EQ_INT(key.len, 0);
    }
    Db_MaterialInput bad_utf8 = test_input(CRASE, "pdf", "Apostila \xC3", "/home/x.pdf", 0, "");
    CHECK(!db_save_material(db, arena, (Str8) {}, (Str8) {}, &bad_utf8, S8("2026-11-19 15:00:00"),
                            nullptr, &error));
    CHECK_CONTAINS(error, "não é UTF-8");
    CHECK(!db_save_material(db, arena, (Str8) {}, (Str8) {}, &crase, S8("19/11/2026"), nullptr,
                            &error));
    CHECK_CONTAINS(error, "não é uma data e hora");
    CHECK_STR8(test_snapshot(db, arena), before);
    db_close(db);
    arena_destroy(arena);
}

// O item de um material sai do edital numa reimportação: o material aparece no item acima, e
// volta ao lugar quando o item volta.
TEST(test_item_leaves_edital)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    Str8 path = test_sql_text(arena,
                              "SELECT group_concat(substr(fullkey, 1, length(fullkey) - 6)) FROM "
                              "json_tree(?1) WHERE key = 'chave' AND atom = 'modalidades'",
                              test_edital, (Str8) {});
    CHECK(path.len > 10 && str8_find(path, S8(","), 0) == path.len);
    Str8 sql = str8_fmt(arena, "json_remove(?1, '%.*s')", (int) path.len, (const char *) path.data);
    Str8 smaller = test_edit(arena, test_edital, str8_to_cstr(arena, sql));
    CHECK(db_import_edital(db, arena, smaller, nullptr, &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT item_existe, grupo, grupo_rotulo, assunto FROM v_material "
                         "WHERE chave = 'ce-modalidades-video'"),
               S8("0|" CE "/licitacoes-contratos/licitacao|Licitações e contratos administrativos "
                  "› Licitação|" CE "/licitacoes-contratos"));
    Db_MaterialMateria materia = {};
    CHECK(db_load_material_materia(db, arena, S8(CE), &materia, &error));
    bool seen = false;
    for (u32 g = 0; g < materia.group_count; g++) {
        for (u32 i = 0; i < materia.groups[g].material_count; i++) {
            const Db_Material *m = &materia.groups[g].materials[i];
            if (str8_equal(m->key, S8("ce-modalidades-video"))) {
                seen = true;
                CHECK_STR8(m->item, S8(CE "/licitacoes-contratos/licitacao/modalidades"));
                CHECK_STR8(m->topic, S8(CE "/licitacoes-contratos/licitacao"));
                CHECK_STR8(m->topic_label, S8("Licitação"));
            }
        }
    }
    CHECK(seen);
    // Com o popup, o item que sumiu é recusado.
    Db_MaterialInput in =
        test_input(CE "/licitacoes-contratos/licitacao/modalidades", "video", "Modalidades",
                   "https://www.youtube.com/watch?v=6V80zKVejHU", 0, "");
    CHECK(!db_save_material(db, arena, (Str8) {}, (Str8) {}, &in, S8("2026-11-19 15:00:00"),
                            nullptr, &error));
    CHECK_STR8(error, S8("item: \"" CE "/licitacoes-contratos/licitacao/modalidades\" não é item "
                         "de edital importado"));
    CHECK(db_import_edital(db, arena, test_edital, nullptr, &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT item_existe, grupo = item FROM v_material "
                         "WHERE chave = 'ce-modalidades-video'"),
               S8("1|1"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Leitura para a tela -----------------------------------------------------------------------

// Grupos lidos, em texto: o grupo ("# item|geral|nome|n|estudados") e os materiais
// ("  chave|caminho|segundos|estudado|youtube|lista|miniatura|buscando").
static Str8 test_groups_text(Arena *arena, const Db_MaterialGroup *groups, u32 count)
{
    Str8List list = {};
    for (u32 g = 0; g < count; g++) {
        const Db_MaterialGroup *group = &groups[g];
        str8_list_push(arena, &list,
                       str8_fmt(arena, "# %.*s|%d|%.*s|%u|%u", (int) group->item.len,
                                (const char *) group->item.data, group->general ? 1 : 0,
                                (int) group->name.len, (const char *) group->name.data,
                                group->material_count, group->studied_count));
        for (u32 i = 0; i < group->material_count; i++) {
            const Db_Material *m = &group->materials[i];
            str8_list_push(arena, &list,
                           str8_fmt(arena, "  %.*s|%.*s|%d|%d|%.*s|%d|%llu|%d", (int) m->key.len,
                                    (const char *) m->key.data, (int) m->topic_label.len,
                                    (const char *) m->topic_label.data, (int) m->seconds,
                                    m->studied_at.len > 0 ? 1 : 0, (int) m->youtube.len,
                                    (const char *) m->youtube.data, m->playlist ? 1 : 0,
                                    (unsigned long long) m->thumbnail_size, m->fetching ? 1 : 0));
        }
    }
    return str8_list_join(arena, &list, S8("\n"));
}

TEST(test_load)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    // Sem material: as matérias aparecem, com zero; a matéria vem sem grupos.
    Db_MaterialOverview overview = {};
    CHECK(db_load_material_overview(db, arena, &overview, &error));
    CHECK_EQ_INT(overview.type_count, 4);
    CHECK_EQ_INT(overview.materia_count, 4);
    Db_MaterialMateria materia = {};
    CHECK(db_load_material_materia(db, arena, S8(LP), &materia, &error));
    CHECK_EQ_INT(materia.group_count, 0);
    CHECK_EQ_INT(materia.material_count, 0);
    CHECK_STR8(materia.materia, S8(LP));

    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    CHECK(db_set_material_studied(db, arena, S8("ce-lei-14133"), true, S8("2026-11-19 15:00:00"),
                                  &error));
    CHECK(db_set_material_studied(db, arena, S8("ce-licitacoes-serie-herbert"), true,
                                  S8("2026-11-19 15:00:00"), &error));
    // Um material do dono ligado à matéria inteira: o grupo Geral, primeiro.
    Db_MaterialInput geral =
        test_input(LP, "pdf", "Provas anteriores da FEPESE", "/home/dahaka/provas.pdf", 0, "");
    CHECK(db_save_material(db, arena, (Str8) {}, (Str8) {}, &geral, S8("2026-11-19 15:01:00"),
                           nullptr, &error));
    CHECK(db_youtube_store(db, arena, S8("5uMooAjtVis"), DB_YOUTUBE_IMAGE, DB_FETCH_OK, test_jpeg,
                           S8("2026-11-19 15:02:00"), &error));
    CHECK(db_youtube_store(db, arena, S8("5uMooAjtVis"), DB_YOUTUBE_DATA, DB_FETCH_OK,
                           TEST_EMBED(test_oembed_5uMoo), S8("2026-11-19 15:02:00"), &error));

    CHECK(db_load_material_overview(db, arena, &overview, &error));
    Str8List types = {};
    for (u32 i = 0; i < overview.type_count; i++) {
        const Db_MaterialType *t = &overview.types[i];
        str8_list_push(
            arena, &types,
            str8_fmt(arena, "%.*s:%.*s:%.*s:%.*s:%.*s", (int) t->key.len,
                     (const char *) t->key.data, (int) t->name.len, (const char *) t->name.data,
                     (int) t->icon.len, (const char *) t->icon.data, (int) t->one.len,
                     (const char *) t->one.data, (int) t->many.len, (const char *) t->many.data));
    }
    CHECK_STR8(str8_list_join(arena, &types, S8(" ")),
               S8("video:Vídeo:circle-play:vídeo:vídeos pdf:PDF:file-pdf:PDF:PDFs "
                  "legislacao:Legislação:scale-balanced:lei:leis "
                  "outro:Outro:paperclip:outro:outros"));
    Str8List rows = {};
    for (u32 i = 0; i < overview.materia_count; i++) {
        const Db_MaterialSummary *s = &overview.materias[i];
        str8_list_push(
            arena, &rows,
            str8_fmt(arena, "%.*s|%u|%u|%u|%lld|%lld|%u|%u,%u,%u,%u", (int) s->materia.len,
                     (const char *) s->materia.data, s->materials, s->studied, s->items,
                     (long long) s->seconds, (long long) s->studied_seconds, s->without_duration,
                     s->type_counts[0], s->type_counts[1], s->type_counts[2], s->type_counts[3]));
    }
    CHECK_STR8(str8_list_join(arena, &rows, S8("\n")),
               S8(LP "|4|0|3|8141|0|1|3,1,0,0\n" C "/conhecimentos-gerais|1|0|1|0|0|1|0,0,0,1\n" C
                     "/raciocinio-logico|2|0|2|1739|0|0|2,0,0,0\n" CE
                     "|13|2|8|25461|16548|6|7,1,0,5"));
    // A mesma conta pelas visões dos agentes.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT materia, materiais, estudados, itens, segundos, "
                         "segundos_estudados, sem_duracao, (SELECT group_concat((SELECT count(*) "
                         "FROM v_material AS v WHERE v.materia = mm.materia AND v.tipo = t.chave), "
                         "',' ORDER BY t.ordem) FROM material_tipo AS t) "
                         "FROM v_material_materia AS mm ORDER BY ordem"),
               str8_list_join(arena, &rows, S8("\n")));

    // A matéria aberta: Geral primeiro, assuntos na ordem do edital, tópicos como caminho.
    CHECK(db_load_material_materia(db, arena, S8(LP), &materia, &error));
    CHECK_STR8(test_groups_text(arena, materia.groups, materia.group_count),
               S8("# " LP "|1|Língua Portuguesa|1|0\n"
                  "  dono-20261119-150100||0|0||0|0|0\n"
                  "# " LP "/concordancia-regencia-crase|0|Concordância, regência e crase|2|0\n"
                  "  lp-concordancia-verbal-video|Concordância › Verbal|2975|0|jdqhnVUvqOc|0|0|1\n"
                  "  lp-crase-video|Crase|2159|0|5uMooAjtVis|0|21133|0\n"
                  "# " LP "/redacao-oficial|0|Redação oficial|1|0\n"
                  "  lp-redacao-oficial-aula-1||3007|0|VISNlsOGdxU|0|0|1"));
    CHECK_EQ_INT(materia.material_count, 4);
    CHECK_EQ_INT(materia.seconds, 8141);
    CHECK_EQ_INT(materia.group_count, 3);
    if (materia.group_count < 3 || materia.groups[1].material_count < 2) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    const Db_Material *crase = &materia.groups[1].materials[1];
    CHECK_STR8(crase->origin, S8("Prof. Álvaro Ferreira"));
    CHECK_STR8(crase->youtube_title,
               S8("CRASE - As 6 regras mais cobradas em CONCURSO (Teoria + Questões)"));
    CHECK_STR8(crase->type_name, S8("Vídeo"));
    CHECK_STR8(crase->type_icon, S8("circle-play"));
    CHECK_STR8(crase->author, S8("claude"));
    CHECK_STR8(crase->created_at, S8("2026-11-19 14:00:00"));
    // A lista traz só o tamanho da miniatura; os bytes vêm sob demanda, do cache do YouTube.
    CHECK(crase->thumbnail.len == 0 && crase->thumbnail_size == test_jpeg.len);
    Db_YoutubeCache crase_cache = {};
    CHECK(db_youtube_get(db, arena, crase->youtube, &crase_cache, &error));
    CHECK(crase_cache.thumbnail.len == test_jpeg.len &&
          memcmp(crase_cache.thumbnail.data, test_jpeg.data, test_jpeg.len) == 0);
    CHECK_STR8(materia.groups[0].materials[0].origin, S8("provas.pdf"));
    CHECK_STR8(materia.groups[0].materials[0].author, S8("dono"));

    CHECK(db_load_material_materia(db, arena, S8(CE), &materia, &error));
    CHECK_EQ_INT(materia.material_count, 13);
    CHECK_EQ_INT(materia.studied_count, 2);
    CHECK_EQ_INT(materia.studied_seconds, 16548);
    // A ordem da tela é a das visões: grupo pelo assunto, tópico, ordem pedida, criação.
    Str8List keys = {};
    for (u32 g = 0; g < materia.group_count; g++) {
        for (u32 i = 0; i < materia.groups[g].material_count; i++) {
            str8_list_push(arena, &keys, materia.groups[g].materials[i].key);
        }
    }
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave, ' ' ORDER BY grupo_pos, ordem IS NULL, ordem, "
                         "criado_em, chave) FROM v_material WHERE materia = '" CE "'"),
               str8_list_join(arena, &keys, S8(" ")));
    bool found = false;
    for (u32 g = 0; g < materia.group_count; g++) {
        const Db_MaterialGroup *group = &materia.groups[g];
        if (!str8_equal(group->item, S8(CE "/licitacoes-contratos"))) {
            continue;
        }
        found = true;
        CHECK_STR8(test_groups_text(arena, group, 1),
                   S8("# " CE "/licitacoes-contratos|0|Licitações e contratos administrativos|4|2\n"
                      "  ce-lei-14133||0|1||0|0|0\n"
                      "  ce-licitacoes-serie-herbert||16548|1|" LISTA "|1|0|1\n"
                      "  ce-licitacoes-manual-tcu||0|0||0|0|0\n"
                      "  ce-modalidades-video|Licitação › Modalidades|1386|0|6V80zKVejHU|0|0|1"));
    }
    CHECK(found);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(DISTINCT assunto) FROM v_material WHERE materia = '" CE "'"),
               str8_fmt(arena, "%u", materia.group_count));

    // A busca lê todas as matérias de uma vez (db_load_material_all): cada uma igual à leitura
    // dela sozinha, na ordem do edital, só as que têm material.
    Db_MaterialMateria *all = nullptr;
    u32 all_count = 0;
    CHECK(db_load_material_all(db, arena, &all, &all_count, &error));
    CHECK_EQ_INT(all_count, overview.materia_count);
    for (u32 i = 0; i < all_count && i < overview.materia_count; i++) {
        CHECK_STR8(all[i].materia, overview.materias[i].materia);
        Db_MaterialMateria alone = {};
        CHECK(db_load_material_materia(db, arena, all[i].materia, &alone, &error));
        CHECK_STR8(test_groups_text(arena, all[i].groups, all[i].group_count),
                   test_groups_text(arena, alone.groups, alone.group_count));
        CHECK(all[i].material_count == alone.material_count &&
              all[i].studied_count == alone.studied_count && all[i].seconds == alone.seconds &&
              all[i].studied_seconds == alone.studied_seconds);
    }

    // Chave que não é matéria do cargo ativo: erro, e a arena volta.
    u64 mark = arena_pos(arena);
    CHECK(!db_load_material_materia(db, arena, S8(CRASE), &materia, &error));
    CHECK_CONTAINS(error, "\"" CRASE "\" não é matéria do cargo ativo");
    CHECK_EQ_INT(materia.group_count, 0);
    CHECK(arena_pos(arena) <= mark + error.len + 64);
    CHECK(!db_load_material_materia(db, arena, S8("nada"), &materia, &error));
    db_close(db);

    // Sem cargo ativo: false com o erro vazio.
    db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK(!db_load_material_overview(db, arena, &overview, &error));
        CHECK_EQ_INT(error.len, 0);
        CHECK_EQ_INT(overview.materia_count, 0);
        db_close(db);
    }
    arena_destroy(arena);
}

// A leitura de antes, pela visão (v_material): o oráculo das listas de Materiais, que leem as
// tabelas por um caminho mais curto (db_material.c, DB_SQL_MATERIAL_GRUPOS).
#define TEST_PELA_VISAO                                                                          \
    "SELECT coalesce(v.assunto, v.materia), coalesce(v.assunto_nome, v.materia_nome), v.geral, " \
    "v.grupo, iif(v.geral OR v.grupo = v.assunto, NULL, "                                        \
    "substr(v.grupo_rotulo, length(v.assunto_nome) + 4)), v.chave, v.item, v.tipo, t.nome, "     \
    "t.icone, v.titulo, v.link, v.origem, v.segundos, v.descricao, v.autor, v.criado_em, "       \
    "v.alterado_em, v.estudado_em, v.youtube, y.lista, v.youtube_titulo, length(y.miniatura), "  \
    "v.youtube_situacao IS 'buscando', v.materia FROM v_material AS v "                          \
    "JOIN material_tipo AS t ON t.chave = v.tipo LEFT JOIN youtube AS y ON y.id = v.youtube "

// Cada campo de cada material das matérias lidas, os grupos e as contas, em texto.
static Str8 test_materias_text(Arena *arena, const Db_MaterialMateria *materias, u32 count)
{
    Str8List list = {};
    for (u32 i = 0; i < count; i++) {
        const Db_MaterialMateria *m = &materias[i];
        str8_list_push(arena, &list,
                       str8_fmt(arena, "## %.*s|%u|%u|%lld|%lld", (int) m->materia.len,
                                (const char *) m->materia.data, m->material_count, m->studied_count,
                                (long long) m->seconds, (long long) m->studied_seconds));
        str8_list_push(arena, &list, test_groups_text(arena, m->groups, m->group_count));
        for (u32 g = 0; g < m->group_count; g++) {
            for (u32 k = 0; k < m->groups[g].material_count; k++) {
                const Db_Material *x = &m->groups[g].materials[k];
                const Str8 fields[] = {
                    x->item,       x->type,       x->type_name,     x->type_icon, x->title,
                    x->link,       x->origin,     x->description,   x->author,    x->created_at,
                    x->changed_at, x->studied_at, x->youtube_title, x->topic};
                Str8List row = {};
                str8_list_push(arena, &row, x->key);
                for (u32 f = 0; f < ARRAY_COUNT(fields); f++) {
                    str8_list_push(arena, &row, fields[f]);
                }
                str8_list_push(arena, &list, str8_list_join(arena, &row, S8("|")));
            }
        }
    }
    return str8_list_join(arena, &list, S8("\n"));
}

// As matérias de `sql` (TEST_PELA_VISAO e o resto), lidas pelo mesmo leitor das listas.
static Str8 test_oracle_text(Db *db, Arena *arena, const char *sql, Str8 materia)
{
    Str8 error = {};
    sqlite3_stmt *stmt = db_prepare(db->conn, arena, sql, "oráculo", &error);
    CHECK(stmt != nullptr);
    if (stmt == nullptr) {
        return error;
    }
    if (materia.len > 0) {
        db_bind_text(stmt, 1, materia);
    }
    Db_MaterialMateria *read = nullptr;
    u32 count = 0;
    CHECK(db_material_read_rows(db->conn, stmt, arena, arena, "oráculo", &read, &count, &error));
    sqlite3_finalize(stmt);
    return test_materias_text(arena, read, count);
}

// As duas listas de Materiais (a busca, todas as matérias; e cada matéria aberta) dão, campo a
// campo, o que a leitura pela visão dava: com os links difíceis para a origem calculada em C
// (db_material_link_origin), o item que saiu do edital (o grupo é o item acima dele) e o
// material excluído.
static void test_oracle_compare(Db *db, Arena *arena, const char *when)
{
    Str8 error = {};
    Db_MaterialMateria *all = nullptr;
    u32 all_count = 0;
    CHECK(db_load_material_all(db, arena, &all, &all_count, &error));
    Db_MaterialSearch *search = nullptr;
    u32 search_count = 0;
    CHECK(db_load_material_search(db, arena, &search, &search_count, &error));
    u32 at = 0;
    for (u32 i = 0; i < all_count; i++) {
        for (u32 g = 0; g < all[i].group_count; g++) {
            const Db_MaterialGroup *group = &all[i].groups[g];
            for (u32 k = 0; k < group->material_count; k++, at++) {
                const Db_Material *m = &group->materials[k];
                CHECK(at < search_count);
                if (at >= search_count) {
                    continue;
                }
                const Db_MaterialSearch *r = &search[at];
                CHECK_STR8(r->key, m->key);
                CHECK_STR8(r->title, m->title);
                CHECK_STR8(r->description, m->description);
                CHECK_STR8(r->origin, m->origin);
                CHECK_STR8(r->type_name, m->type_name);
                CHECK_STR8(r->topic_label, m->topic_label);
                CHECK_STR8(r->materia, all[i].materia);
                CHECK_STR8(r->group_name, group->name);
                CHECK_EQ_INT(r->general, group->general);
                Db_Material full = {};
                CHECK(db_load_material_key(db, arena, m->key, &full, &error));
                Db_MaterialGroup one = *group;
                one.material_count = 1;
                Db_MaterialMateria materia = all[i];
                materia.group_count = 1;
                materia.groups = &one;
                one.materials = &full;
                Str8 actual = test_materias_text(arena, &materia, 1);
                one.materials = (Db_Material *) m;
                CHECK_STR8(actual, test_materias_text(arena, &materia, 1));
            }
        }
    }
    CHECK_EQ_INT(at, search_count);
    Str8 now = test_materias_text(arena, all, all_count);
    Str8 before = test_oracle_text(db, arena,
                                   TEST_PELA_VISAO "WHERE v.materia IS NOT NULL ORDER BY "
                                                   "v.materia_ordem, v.materia, v.grupo_pos, "
                                                   "v.ordem IS NULL, v.ordem, v.criado_em, v.chave",
                                   (Str8) {});
    CHECK_STR8(now, before);
    CHECK(all_count > 0);
    for (u32 i = 0; i < all_count; i++) {
        Db_MaterialMateria alone = {};
        CHECK(db_load_material_materia(db, arena, all[i].materia, &alone, &error));
        Str8 one = test_materias_text(arena, &alone, 1);
        Str8 seen = test_oracle_text(db, arena,
                                     TEST_PELA_VISAO
                                     "WHERE v.materia = ?1 AND v.item >= ?1 AND v.item < ?1 || '0' "
                                     "ORDER BY v.grupo_pos, v.ordem IS NULL, v.ordem, v.criado_em, "
                                     "v.chave",
                                     all[i].materia);
        CHECK_STR8(one, seen);
        if (!str8_equal(one, seen)) {
            fprintf(stderr, "    %s, matéria %.*s\n", when, (int) all[i].materia.len,
                    (const char *) all[i].materia.data);
        }
    }
}

TEST(test_load_oracle)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    // Links que a importação recusaria (um agente com o sqlite3 grava qualquer um): a origem em C
    // tem de ser a da visão também neles.
    static const char *const links[] = {
        "HTTPS://WWW.Planalto.GOV.br:8080/x?y#z",
        "http://www.",
        "Http://127.0.0.1/a",
        "https://sub-domínio.com.br/",
        "https://exemplo.com.br",
        "hTtPs://www.Wikipedia.org/wiki/Lei_8666",
        "http:/sem-barra",
        "https://",
        "ftp://exemplo.com/a.pdf",
        "/home/dono/Estudo/Lei 14.133.pdf",
        "C:\\Users\\dono\\Livro.PDF",
        "\\\\servidor\\pasta\\",
        "relativo/sem-raiz.txt",
        "arquivo",
        "materiais/ce-x.pdf",
        "materiais/Resumo.PDF",
        "materiais/a/b.pdf",
        "materiais/.x.pdf",
        "materiais/x.txt",
        "materiais/a\\b.pdf",
    };
    for (u32 i = 0; i < ARRAY_COUNT(links); i++) {
        Str8 sql = str8_fmt(arena,
                            "INSERT INTO material (chave, item, tipo, titulo, link, autor, "
                            "criado_em, alterado_em) VALUES ('origem-%u', '%s', 'outro', "
                            "'Origem %u', ?1, 'dono', '2026-11-19 15:00:00', "
                            "'2026-11-19 15:00:00')",
                            i, i % 2 == 0 ? LP : CE "/licitacoes-contratos/licitacao", i);
        sqlite3_stmt *stmt = db_prepare(db->conn, arena, str8_to_cstr(arena, sql), "links", &error);
        CHECK(stmt != nullptr);
        if (stmt != nullptr) {
            db_bind_text(stmt, 1, str8_cstr(links[i]));
            CHECK_EQ_INT(sqlite3_step(stmt), SQLITE_DONE);
            sqlite3_finalize(stmt);
        }
    }
    CHECK(db_set_material_studied(db, arena, S8("origem-3"), true, S8("2026-11-19 16:00:00"),
                                  &error));
    test_oracle_compare(db, arena, "com os links difíceis");
    // O item de alguns materiais sai do edital: o grupo deles passa a ser o item acima.
    Str8 path = test_sql_text(arena,
                              "SELECT group_concat(substr(fullkey, 1, length(fullkey) - 6)) FROM "
                              "json_tree(?1) WHERE key = 'chave' AND atom = 'modalidades'",
                              test_edital, (Str8) {});
    Str8 edit =
        str8_fmt(arena, "json_remove(?1, '%.*s')", (int) path.len, (const char *) path.data);
    CHECK(db_import_edital(db, arena, test_edit(arena, test_edital, str8_to_cstr(arena, edit)),
                           nullptr, &error));
    test_oracle_compare(db, arena, "com o item que saiu do edital");
    CHECK(db_delete_material(db, arena, S8("origem-0"), (Str8) {}, S8("2026-11-19 17:00:00"),
                             &error));
    test_oracle_compare(db, arena, "com um material excluído");
    db_close(db);
    arena_destroy(arena);
}

// Um banco editado por fora (sqlite3 sem as chaves estrangeiras, sem os CHECKs da importação):
// a leitura recusa com erro, nunca memória errada.
TEST(test_load_inconsistent)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE material SET titulo = CAST(x'4372C3' AS TEXT) "
                       "WHERE chave = 'lp-crase-video'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    Db_MaterialMateria materia = {};
    CHECK(!db_load_material_materia(db, arena, S8(LP), &materia, &error));
    CHECK_CONTAINS(error, "os materiais estão inconsistentes no banco (\"lp-crase-video\")");
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATABASE);
    CHECK_EQ_INT(materia.material_count, 0);
    db_close(db);
    arena_destroy(arena);
}

// ---- Cache do YouTube --------------------------------------------------------------------------

// A fila em texto: "id|lista|oEmbed|miniatura de" por linha, e o próximo despertar.
static Str8 test_queue(Db *db, Arena *arena, const char *now, u32 max)
{
    Db_YoutubeQueue queue = {};
    Str8 error = {};
    bool ok = db_youtube_queue(db, arena, str8_cstr(now), max, &queue, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_youtube_queue: %.*s\n", (int) error.len, (const char *) error.data);
    }
    Str8List list = {};
    for (u32 i = 0; i < queue.count; i++) {
        const Db_YoutubeFetch *f = &queue.items[i];
        str8_list_push(arena, &list,
                       str8_fmt(arena, "%.*s|%d|%d|%.*s", (int) f->id.len,
                                (const char *) f->id.data, f->playlist ? 1 : 0,
                                f->need_data ? 1 : 0, (int) f->image_of.len,
                                (const char *) f->image_of.data));
    }
    str8_list_push(arena, &list,
                   str8_fmt(arena, "próxima: %.*s", (int) queue.next_at.len,
                            (const char *) queue.next_at.data));
    return str8_list_join(arena, &list, S8("\n"));
}

static void test_store(Db *db, Arena *arena, const char *id, Db_YoutubePart part,
                       Db_FetchOutcome outcome, Str8 body, const char *now)
{
    Str8 error = {};
    bool ok =
        db_youtube_store(db, arena, str8_cstr(id), part, outcome, body, str8_cstr(now), &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_youtube_store(%s): %.*s\n", id, (int) error.len,
                (const char *) error.data);
    }
}

static Str8 test_cache_row(Db *db, Arena *arena, const char *id)
{
    return test_text_conn(db->conn, arena,
                          "SELECT concat_ws('|', dados, imagem, tentativas, proxima_em, "
                          "buscado_em, titulo, canal, miniatura_de, length(miniatura)) "
                          "FROM youtube WHERE id = ?1",
                          str8_cstr(id), (Str8) {});
}

TEST(test_youtube_cache)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    Db_MaterialInput shorts = test_input(CRASE, "video", "Crase em 4 minutos",
                                         "https://www.youtube.com/shorts/aS-ZDEQTK5M", 240, "");
    CHECK(db_save_material(db, arena, (Str8) {}, (Str8) {}, &shorts, S8("2026-11-19 17:00:00"),
                           nullptr, &error));

    // A fila: os 13 vídeos e listas, primeiro o oEmbed (a lista ainda não sabe a miniatura).
    Str8 queue = test_queue(db, arena, "2026-11-19 18:00:00", 50);
    CHECK_STR8(test_sql_text(arena,
                             "SELECT (length(?1) - length(replace(?1, char(10), ''))) || ' ' || "
                             "instr(?1, '" LISTA "|1|1|' || char(10))",
                             queue, (Str8) {}),
               test_sql_text(arena, "SELECT '13 ' || instr(?1, '" LISTA "|1|1|' || char(10))",
                             queue, (Str8) {}));
    CHECK_CONTAINS(queue, "5uMooAjtVis|0|1|5uMooAjtVis\n");
    CHECK_CONTAINS(queue, "aS-ZDEQTK5M|0|1|aS-ZDEQTK5M\n");
    CHECK_CONTAINS(queue, "próxima: ");
    CHECK_STR8(test_queue(db, arena, "2026-11-19 18:00:00", 2),
               S8("4pmxaESSBKw|0|1|4pmxaESSBKw\n5uMooAjtVis|0|1|5uMooAjtVis\npróxima: "));

    // Respostas reais: o oEmbed (lido pelas funções JSON do SQLite) e a miniatura.
    test_store(db, arena, "5uMooAjtVis", DB_YOUTUBE_DATA, DB_FETCH_OK,
               TEST_EMBED(test_oembed_5uMoo), "2026-11-19 18:00:01");
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, titulo, canal FROM youtube WHERE id = '5uMooAjtVis'"),
        S8("ok|CRASE - As 6 regras mais cobradas em CONCURSO (Teoria + Questões)|Prof. "
           "Álvaro Ferreira"));
    test_store(db, arena, "5uMooAjtVis", DB_YOUTUBE_IMAGE, DB_FETCH_OK, test_jpeg,
               "2026-11-19 18:00:02");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao, origem, youtube_titulo IS NOT NULL FROM "
                         "v_material WHERE chave = 'lp-crase-video'"),
               S8("pronto|Prof. Álvaro Ferreira|1"));
    CHECK_STR8(test_cache_row(db, arena, "5uMooAjtVis"),
               S8("ok|ok|0|2026-11-19 18:00:02|CRASE - As 6 regras mais cobradas em CONCURSO "
                  "(Teoria + Questões)|Prof. Álvaro Ferreira|5uMooAjtVis|21133"));
    CHECK(!test_contains(test_queue(db, arena, "2026-11-19 18:00:03", 50), "5uMooAjtVis"));
    // Todas as respostas reais de tests/dados/rede/ dão título e canal.
    static const struct {
        const char *id;
        const u8 *data;
        u64 len;
    } fixtures[] = {
        {"jdqhnVUvqOc", test_oembed_jdqhn, sizeof(test_oembed_jdqhn)},
        {"KlWYfDPJpGQ", test_oembed_KlWY, sizeof(test_oembed_KlWY)},
        {"4pmxaESSBKw", test_oembed_4pmx, sizeof(test_oembed_4pmx)},
        {"6IxBMhpOm20", test_oembed_6Ixb, sizeof(test_oembed_6Ixb)},
        {"6V80zKVejHU", test_oembed_6V80, sizeof(test_oembed_6V80)},
        {"DwEVDNltS_g", test_oembed_DwEV, sizeof(test_oembed_DwEV)},
        {"f9q7yTBLDWY", test_oembed_f9q7, sizeof(test_oembed_f9q7)},
        {"FIghHQZw9MQ", test_oembed_FIgh, sizeof(test_oembed_FIgh)},
        {"VISNlsOGdxU", test_oembed_VISN, sizeof(test_oembed_VISN)},
        {"vKU-85u6yJw", test_oembed_vKU8, sizeof(test_oembed_vKU8)},
    };
    {
        // Num banco à parte, para não mudar a linha do tempo abaixo.
        Db *other = test_open(arena);
        if (other != nullptr) {
            CHECK_STR8(test_import(other, arena, test_exemplo, "2026-11-19 14:00:00"),
                       S8("19 0 0 0"));
            for (u32 i = 0; i < ARRAY_COUNT(fixtures); i++) {
                Str8 body = str8(fixtures[i].data, fixtures[i].len);
                test_store(other, arena, fixtures[i].id, DB_YOUTUBE_DATA, DB_FETCH_OK, body,
                           "2026-11-19 18:00:00");
                Str8 expected = test_sql_text(arena,
                                              "SELECT concat_ws('|', 'ok', trim(?1 ->> '$.title'), "
                                              "trim(?1 ->> '$.author_name'))",
                                              body, (Str8) {});
                CHECK_STR8(
                    test_text_conn(other->conn, arena,
                                   "SELECT concat_ws('|', dados, titulo, canal) FROM youtube "
                                   "WHERE id = ?1",
                                   str8_cstr(fixtures[i].id), (Str8) {}),
                    expected);
            }
            db_close(other);
        }
    }

    // A lista: o oEmbed diz o primeiro vídeo, e a fila passa a pedir a miniatura dele.
    test_store(db, arena, LISTA, DB_YOUTUBE_DATA, DB_FETCH_OK, TEST_EMBED(test_oembed_lista),
               "2026-11-19 18:01:00");
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT dados, titulo, canal, miniatura_de, imagem FROM youtube "
                  "WHERE id = '" LISTA "'"),
        S8("ok|Nova Lei de Licitações - Lei 14133|Prof. Herbert Almeida|4bG83AaK7bo|buscar"));
    CHECK_CONTAINS(test_queue(db, arena, "2026-11-19 18:01:01", 50), LISTA "|1|0|4bG83AaK7bo\n");

    // Falhas passageiras: 1, 4, 16, 64, 256, 1024 minutos e depois 1 dia, sempre.
    Str8 now = S8("2026-11-19 18:00:00");
    Str8List gaps = {};
    for (u32 i = 0; i < 8; i++) {
        test_store(db, arena, "jdqhnVUvqOc", DB_YOUTUBE_DATA, DB_FETCH_FAILED, (Str8) {},
                   str8_to_cstr(arena, now));
        Str8 next = test_rows(db, arena, "SELECT proxima_em FROM youtube WHERE id = 'jdqhnVUvqOc'");
        str8_list_push(
            arena, &gaps,
            test_sql_text(arena, "SELECT (unixepoch(?1) - unixepoch(?2)) / 60", next, now));
        now = next;
    }
    CHECK_STR8(str8_list_join(arena, &gaps, S8(" ")), S8("1 4 16 64 256 1024 1440 1440"));
    Str8 later = test_queue(db, arena, "2026-11-19 18:00:30", 50);
    CHECK(!test_contains(later, "jdqhnVUvqOc"));
    CHECK_CONTAINS(later, str8_to_cstr(arena, str8_fmt(arena, "próxima: %.*s", (int) now.len,
                                                       (const char *) now.data)));
    // Um portal de rede que responde HTML com 200: falha passageira. O sucesso zera as tentativas.
    test_store(db, arena, "jdqhnVUvqOc", DB_YOUTUBE_DATA, DB_FETCH_OK, S8("<html>portal</html>"),
               str8_to_cstr(arena, now));
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, tentativas FROM youtube WHERE id = 'jdqhnVUvqOc'"),
        S8("buscar|9"));
    test_store(db, arena, "jdqhnVUvqOc", DB_YOUTUBE_DATA, DB_FETCH_OK,
               TEST_EMBED(test_oembed_jdqhn), str8_to_cstr(arena, now));
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, tentativas FROM youtube WHERE id = 'jdqhnVUvqOc'"),
        S8("ok|0"));

    // Bytes que não são JPEG: falha passageira pela API; o CHECK do esquema recusa por fora.
    test_store(db, arena, "FIghHQZw9MQ", DB_YOUTUBE_IMAGE, DB_FETCH_OK, S8("<html>"),
               "2026-11-19 18:00:04");
    CHECK_STR8(test_cache_row(db, arena, "FIghHQZw9MQ"),
               S8("buscar|buscar|1|2026-11-19 18:01:04|FIghHQZw9MQ"));
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE youtube SET imagem = 'ok', miniatura = CAST('<html>' AS BLOB) "
                       "WHERE id = 'FIghHQZw9MQ'",
                       nullptr, nullptr, nullptr) == SQLITE_CONSTRAINT_CHECK);

    // JSON sem título e miniatura que não existe: indisponível. oEmbed ausente com miniatura:
    // parcial, sem canal.
    test_store(db, arena, "KlWYfDPJpGQ", DB_YOUTUBE_DATA, DB_FETCH_OK, S8("{\"type\":\"video\"}"),
               "2026-11-19 18:02:00");
    test_store(db, arena, "KlWYfDPJpGQ", DB_YOUTUBE_IMAGE, DB_FETCH_MISSING, (Str8) {},
               "2026-11-19 18:02:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao, origem FROM v_material "
                         "WHERE chave = 'ce-atos-video'"),
               S8("indisponivel|YouTube"));
    test_store(db, arena, "DwEVDNltS_g", DB_YOUTUBE_DATA, DB_FETCH_MISSING, (Str8) {},
               "2026-11-19 18:03:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao FROM v_material "
                         "WHERE chave = 'ce-poderes-video'"),
               S8("buscando"));
    test_store(db, arena, "DwEVDNltS_g", DB_YOUTUBE_IMAGE, DB_FETCH_OK, test_jpeg,
               "2026-11-19 18:03:01");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao, origem FROM v_material "
                         "WHERE chave = 'ce-poderes-video'"),
               S8("parcial|YouTube"));
    // A miniatura guardada que o decodificador recusou: descartada e buscada de novo, adiada.
    test_store(db, arena, "5uMooAjtVis", DB_YOUTUBE_IMAGE, DB_FETCH_FAILED, (Str8) {},
               "2026-11-19 18:04:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT imagem, miniatura IS NULL, proxima_em FROM youtube "
                         "WHERE id = '5uMooAjtVis'"),
               S8("buscar|1|2026-11-19 18:05:00"));
    // A busca do popup cria a linha; uma lista sem oEmbed não tem miniatura.
    test_store(db, arena, "PLaaaaaaaaaaaaaaaaaaaa", DB_YOUTUBE_DATA, DB_FETCH_MISSING, (Str8) {},
               "2026-11-19 18:06:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT lista, dados, imagem FROM youtube "
                         "WHERE id = 'PLaaaaaaaaaaaaaaaaaaaa'"),
               S8("1|ausente|ausente"));
    // O dono cola de novo o link de um vídeo que tinha sumido: a resposta boa vale.
    test_store(db, arena, "KlWYfDPJpGQ", DB_YOUTUBE_DATA, DB_FETCH_OK, TEST_EMBED(test_oembed_KlWY),
               "2026-11-19 18:07:00");
    test_store(db, arena, "KlWYfDPJpGQ", DB_YOUTUBE_IMAGE, DB_FETCH_OK, test_jpeg,
               "2026-11-19 18:07:01");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT youtube_situacao FROM v_material "
                         "WHERE chave = 'ce-atos-video'"),
               S8("pronto"));
    // "Ausente" não desfaz o que está guardado.
    test_store(db, arena, "KlWYfDPJpGQ", DB_YOUTUBE_DATA, DB_FETCH_MISSING, (Str8) {},
               "2026-11-19 18:08:00");
    test_store(db, arena, "KlWYfDPJpGQ", DB_YOUTUBE_IMAGE, DB_FETCH_MISSING, (Str8) {},
               "2026-11-19 18:08:00");
    CHECK_STR8(test_rows(db, arena, "SELECT dados, imagem FROM youtube WHERE id = 'KlWYfDPJpGQ'"),
               S8("ok|ok"));
    // A lista que volta: a miniatura volta a ser buscada.
    test_store(db, arena, "PLaaaaaaaaaaaaaaaaaaaa", DB_YOUTUBE_DATA, DB_FETCH_OK,
               TEST_EMBED(test_oembed_lista), "2026-11-19 18:09:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT dados, imagem, miniatura_de FROM youtube "
                         "WHERE id = 'PLaaaaaaaaaaaaaaaaaaaa'"),
               S8("ok|buscar|4bG83AaK7bo"));
    // A fila só traz vídeos de materiais vivos e nunca o que está pronto.
    Str8 far = test_queue(db, arena, "2027-01-01 00:00:00", 50);
    CHECK(!test_contains(far, "KlWYfDPJpGQ") && !test_contains(far, "PLaaaaaaaaaaaaaaaaaaaa"));
    CHECK(db_delete_material(db, arena, S8("lp-concordancia-verbal-video"), (Str8) {},
                             S8("2026-11-19 18:10:00"), &error));
    CHECK(!test_contains(test_queue(db, arena, "2027-01-01 00:00:00", 50), "jdqhnVUvqOc"));

    // O popup lê o cache.
    Db_YoutubeCache cache = {};
    CHECK(db_youtube_get(db, arena, S8("5uMooAjtVis"), &cache, &error));
    CHECK(cache.found && !cache.playlist && cache.data == DB_YOUTUBE_OK &&
          cache.image == DB_YOUTUBE_PENDING && cache.thumbnail.len == 0);
    CHECK_STR8(cache.title,
               S8("CRASE - As 6 regras mais cobradas em CONCURSO (Teoria + Questões)"));
    CHECK_STR8(cache.channel, S8("Prof. Álvaro Ferreira"));
    CHECK_STR8(cache.image_of, S8("5uMooAjtVis"));
    CHECK(db_youtube_get(db, arena, S8("DwEVDNltS_g"), &cache, &error));
    CHECK(cache.found && cache.data == DB_YOUTUBE_MISSING && cache.image == DB_YOUTUBE_OK &&
          cache.thumbnail.len == test_jpeg.len && cache.title.len == 0);
    CHECK(db_youtube_get(db, arena, S8(LISTA), &cache, &error));
    CHECK(cache.found && cache.playlist);
    CHECK(db_youtube_get(db, arena, S8("zzzzzzzzzzz"), &cache, &error));
    CHECK(!cache.found);
    CHECK(!db_youtube_store(db, arena, S8("curto"), DB_YOUTUBE_DATA, DB_FETCH_MISSING, (Str8) {},
                            S8("2026-11-19 18:00:00"), &error));
    CHECK_CONTAINS(error, "\"curto\" não é id de vídeo ou lista do YouTube");
    CHECK(!db_youtube_store(db, arena, S8("5uMooAjtVis"), DB_YOUTUBE_DATA, DB_FETCH_MISSING,
                            (Str8) {}, S8("agora"), &error));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
    db_close(db);
    arena_destroy(arena);
}

// Respostas estragadas do YouTube (sob ASan): nada estoura, nada ilegível chega ao banco, e a
// leitura da tela continua boa.
// O cache sem órfãs (migração 45): o link que muda leva embora a linha do vídeo antigo que ficou
// sem material; o material excluído (a lápide) continua com a dele, para voltar com a miniatura.
TEST(test_youtube_orphans)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    const char *count = "SELECT count(*) FROM youtube WHERE id = 'f9q7yTBLDWY'";
    CHECK_STR8(test_rows(db, arena, count), S8("1"));
    Db_MaterialInput other = test_input(LRF, "video", "LRF em 45 minutos",
                                        "https://www.youtube.com/watch?v=Zz9xYw8vUt7", 2671, "");
    CHECK(db_save_material(db, arena, S8("ce-lrf-video"),
                           test_changed_at(db, arena, "ce-lrf-video"), &other,
                           S8("2026-11-19 15:00:00"), nullptr, &error));
    CHECK_STR8(test_rows(db, arena, count), S8("0"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM youtube WHERE id = 'Zz9xYw8vUt7'"),
               S8("1"));
    Db_MaterialInput page =
        test_input(LRF, "video", "LRF em 45 minutos",
                   "https://www.planalto.gov.br/ccivil_03/leis/lcp/lcp101.htm", 2671, "");
    CHECK(db_save_material(db, arena, S8("ce-lrf-video"), S8("2026-11-19 15:00:00"), &page,
                           S8("2026-11-19 16:00:00"), nullptr, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM youtube WHERE id = 'Zz9xYw8vUt7'"),
               S8("0"));
    // A lápide guarda o vídeo dela.
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM youtube WHERE id = '5uMooAjtVis'"),
               S8("1"));
    CHECK(db_delete_material(db, arena, S8("lp-crase-video"), (Str8) {}, S8("2026-11-19 17:00:00"),
                             &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM youtube WHERE id = '5uMooAjtVis'"),
               S8("1"));
    db_close(db);
    arena_destroy(arena);
}

TEST(test_youtube_mutations)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK_STR8(test_import(db, arena, test_exemplo, "2026-11-19 14:00:00"), S8("19 0 0 0"));
    const char *id = "5uMooAjtVis";
    Str8 oembed = TEST_EMBED(test_oembed_5uMoo);
    // Truncado, título que não é texto, sem título: falha passageira ou "não tem".
    test_store(db, arena, id, DB_YOUTUBE_DATA, DB_FETCH_OK, str8_prefix(oembed, 100),
               "2026-11-19 18:00:00");
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, tentativas FROM youtube WHERE id = '5uMooAjtVis'"),
        S8("buscar|1"));
    static const char *const no_title[] = {
        "json_set(?1, '$.title', 42)",
        "json_set(?1, '$.title', replace(hex(zeroblob(301)), '00', 'x'))",
        "json_set(?1, '$.title', '  ')",
        "json_set(?1, '$.title', 'a' || char(7) || 'b')",
        "json_set(?1, '$.title', 'a' || char(133) || 'b')",
        "replace(?1, 'CRASE - ', 'CRASE\\u0000 - ')",
        "replace(?1, 'CRASE - ', 'CRASE\\udc00 - ')",
    };
    for (u32 i = 0; i < ARRAY_COUNT(no_title); i++) {
        sqlite3_exec(db->conn,
                     "UPDATE youtube SET dados = 'buscar', titulo = NULL, canal = NULL "
                     "WHERE id = '5uMooAjtVis'",
                     nullptr, nullptr, nullptr);
        test_store(db, arena, id, DB_YOUTUBE_DATA, DB_FETCH_OK,
                   test_edit(arena, oembed, no_title[i]), "2026-11-19 18:00:00");
        CHECK_STR8(test_rows(db, arena,
                             "SELECT dados, titulo IS NULL FROM youtube "
                             "WHERE id = '5uMooAjtVis'"),
                   S8("ausente|1"));
        if (!str8_equal(test_rows(db, arena, "SELECT dados FROM youtube WHERE id = '5uMooAjtVis'"),
                        S8("ausente"))) {
            fprintf(stderr, "    caso: %s\n", no_title[i]);
        }
    }
    // Um canal estragado não leva o título junto.
    sqlite3_exec(db->conn,
                 "UPDATE youtube SET dados = 'buscar', titulo = NULL WHERE id = '5uMooAjtVis'",
                 nullptr, nullptr, nullptr);
    test_store(db, arena, id, DB_YOUTUBE_DATA, DB_FETCH_OK,
               test_edit(arena, oembed, "json_set(?1, '$.author_name', json_array())"),
               "2026-11-19 18:00:00");
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, canal IS NULL FROM youtube WHERE id = '5uMooAjtVis'"),
        S8("ok|1"));
    // Corpo grande demais, UTF-8 inválido, byte nulo ou vazio: falha passageira, nada lido.
    sqlite3_exec(db->conn,
                 "UPDATE youtube SET dados = 'buscar', titulo = NULL, tentativas = 0 "
                 "WHERE id = '5uMooAjtVis'",
                 nullptr, nullptr, nullptr);
    u64 pad = DB_YOUTUBE_JSON_MAX - test_edit(arena, oembed, "json_set(?1, '$.x', '')").len;
#define PAD_SQL "json_set(?1, '$.x', replace(hex(zeroblob(%llu)), '00', 'x'))"
    Str8 at_limit = test_edit(
        arena, oembed, str8_to_cstr(arena, str8_fmt(arena, PAD_SQL, (unsigned long long) pad)));
    Str8 over = test_edit(
        arena, oembed, str8_to_cstr(arena, str8_fmt(arena, PAD_SQL, (unsigned long long) pad + 1)));
#undef PAD_SQL
    CHECK_EQ_INT(at_limit.len, DB_YOUTUBE_JSON_MAX);
    CHECK_EQ_INT(over.len, DB_YOUTUBE_JSON_MAX + 1);
    u8 *bad = PUSH_ARRAY(arena, u8, oembed.len);
    memcpy(bad, oembed.data, oembed.len);
    bad[20] = 0xFF;
    u8 *nul = PUSH_ARRAY(arena, u8, oembed.len);
    memcpy(nul, oembed.data, oembed.len);
    nul[20] = 0;
    Str8 broken[] = {over, str8(bad, oembed.len), str8(nul, oembed.len), (Str8) {}};
    for (u32 i = 0; i < ARRAY_COUNT(broken); i++) {
        test_store(db, arena, id, DB_YOUTUBE_DATA, DB_FETCH_OK, broken[i], "2026-11-19 18:00:00");
    }
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, tentativas FROM youtube WHERE id = '5uMooAjtVis'"),
        S8("buscar|4"));
    // No limite, entra.
    test_store(db, arena, id, DB_YOUTUBE_DATA, DB_FETCH_OK, at_limit, "2026-11-19 18:00:00");
    CHECK_STR8(
        test_rows(db, arena, "SELECT dados, tentativas FROM youtube WHERE id = '5uMooAjtVis'"),
        S8("ok|0"));
    // Imagem: 0, 3 e 1 MiB + 1 bytes, e o que não começa por FF D8 FF; 1 MiB exato entra.
    u8 *huge = PUSH_ARRAY(arena, u8, DB_YOUTUBE_IMAGE_MAX + 1);
    memcpy(huge, test_jpeg.data, test_jpeg.len);
    Str8 images[] = {(Str8) {}, str8_prefix(test_jpeg, 3), str8(huge, DB_YOUTUBE_IMAGE_MAX + 1),
                     str8_skip(test_jpeg, 1)};
    for (u32 i = 0; i < ARRAY_COUNT(images); i++) {
        test_store(db, arena, id, DB_YOUTUBE_IMAGE, DB_FETCH_OK, images[i], "2026-11-19 18:00:00");
        CHECK_STR8(test_rows(db, arena,
                             "SELECT imagem, miniatura IS NULL FROM youtube "
                             "WHERE id = '5uMooAjtVis'"),
                   S8("buscar|1"));
    }
    test_store(db, arena, id, DB_YOUTUBE_IMAGE, DB_FETCH_OK, str8(huge, DB_YOUTUBE_IMAGE_MAX),
               "2026-11-19 18:00:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT imagem, length(miniatura) FROM youtube "
                         "WHERE id = '5uMooAjtVis'"),
               S8("ok|1048576"));
    // A leitura da tela continua boa (o tamanho da miniatura grande, sem os bytes).
    Db_MaterialMateria materia = {};
    CHECK(db_load_material_materia(db, arena, S8(LP), &materia, &error));
    u64 thumbnail = 0;
    for (u32 g = 0; g < materia.group_count; g++) {
        for (u32 i = 0; i < materia.groups[g].material_count; i++) {
            if (str8_equal(materia.groups[g].materials[i].key, S8("lp-crase-video"))) {
                thumbnail = materia.groups[g].materials[i].thumbnail_size;
                CHECK_EQ_INT(materia.groups[g].materials[i].thumbnail.len, 0);
            }
        }
    }
    CHECK_EQ_INT(thumbnail, DB_YOUTUBE_IMAGE_MAX);
    CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Um arquivo grande -------------------------------------------------------------------------

// 500 materiais (o máximo de um arquivo) espalhados por todos os tópicos, metade vídeos do
// YouTube: a importação, a reimportação igual e as leituras da tela, com os tempos.
TEST(test_big_file)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 big = test_text_conn(
        db->conn, arena,
        "WITH RECURSIVE n (i) AS (SELECT 0 UNION ALL SELECT i + 1 FROM n WHERE i < 499), "
        "t AS (SELECT chave, row_number() OVER (ORDER BY pos) - 1 AS k, count(*) OVER () AS total "
        "FROM v_item WHERE topico) "
        "SELECT json_object('formato', 'concurseiro-materiais', 'versao', 1, 'lote', "
        "json_object('chave', 'grande', 'autor', 'codex', 'escrito_em', '2026-11-19 13:00:00'), "
        "'materiais', json((SELECT json_group_array(json_object('chave', 'm-' || i, 'item', "
        "t.chave, "
        "'tipo', iif(i % 2 = 0, 'video', 'outro'), 'titulo', 'Material ' || i, 'link', "
        "iif(i % 2 = 0, 'https://www.youtube.com/watch?v=' || substr('v' || printf('%010d', i), "
        "1, 11), 'https://www.planalto.gov.br/lei-' || i || '.htm'), 'duracao', "
        "iif(i % 2 = 0, (i % 50 + 1) || ':07', NULL), 'descricao', 'Descrição do material ' || "
        "i || '.', 'ordem', iif(i % 3 = 0, i % 7 + 1, NULL)) ORDER BY i) "
        "FROM n JOIN t ON t.k = i % t.total)))",
        (Str8) {}, (Str8) {});
    double t0 = test_now_ms();
    CHECK_STR8(test_import(db, arena, big, "2026-11-19 14:00:00"), S8("500 0 0 0"));
    double t1 = test_now_ms();
    CHECK_STR8(test_import(db, arena, big, "2026-11-19 14:01:00"), S8("0 0 500 0"));
    double t2 = test_now_ms();
    CHECK_STR8(test_rows(db, arena, "SELECT count(*), count(youtube) FROM v_material"),
               S8("500|250"));
    double t3 = test_now_ms();
    Db_MaterialOverview overview = {};
    u64 mark = arena_pos(arena);
    u32 runs = 10;
    bool ok = true;
    for (u32 i = 0; ok && i < runs; i++) {
        arena_pop_to(arena, mark);
        ok = db_load_material_overview(db, arena, &overview, &error);
    }
    double t4 = test_now_ms();
    CHECK(ok);
    Db_MaterialMateria materia = {};
    for (u32 i = 0; ok && i < runs; i++) {
        arena_pop_to(arena, mark);
        ok = db_load_material_materia(db, arena, S8(CE), &materia, &error);
    }
    double t5 = test_now_ms();
    CHECK(ok);
    CHECK(materia.material_count > 100);
    Db_YoutubeQueue queue = {};
    CHECK(db_youtube_queue(db, arena, S8("2026-11-19 14:02:00"), 8, &queue, &error));
    double t6 = test_now_ms();
    CHECK_EQ_INT(queue.count, 8);
    fprintf(stderr,
            "    500 materiais (%llu KB): importação %.0f ms, reimportação igual %.0f ms, "
            "v_material %.1f ms, db_load_material_overview %.2f ms, db_load_material_materia "
            "(%u materiais) %.2f ms, fila %.2f ms\n",
            (unsigned long long) (big.len / 1024), t1 - t0, t2 - t1, t3 - t2,
            (t4 - t3) / (double) runs, materia.material_count, (t5 - t4) / (double) runs, t6 - t5);
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a inicialização vem antes de tudo.
    if (sqlite3_initialize() != SQLITE_OK || sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_material: não foi possível preparar o SQLite\n");
        return 1;
    }
    RUN_TEST(test_youtube_id);
    RUN_TEST(test_link_problem);
    RUN_TEST(test_functions_in_sql);
    RUN_TEST(test_migration_from_v2);
    RUN_TEST(test_migration_v5_to_v6);
    RUN_TEST(test_json_format);
    RUN_TEST(test_import_example);
    RUN_TEST(test_durations);
    RUN_TEST(test_doc_examples);
    RUN_TEST(test_messages);
    RUN_TEST(test_timeline);
    RUN_TEST(test_save_conflicts);
    RUN_TEST(test_item_leaves_edital);
    RUN_TEST(test_load);
    RUN_TEST(test_load_oracle);
    RUN_TEST(test_load_inconsistent);
    RUN_TEST(test_youtube_cache);
    RUN_TEST(test_youtube_orphans);
    RUN_TEST(test_youtube_mutations);
    RUN_TEST(test_big_file);
    sqlite3_close(test_sql);
    scratch_release_thread();
    return test_finish("material");
}
