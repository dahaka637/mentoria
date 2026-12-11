// test_agente.c — testes da ferramenta dos agentes (src/agente/), em processo: cada chamada é um
// agente_run com argv e um terminal falso, e o teste confere o JSON do stdout e o código de saída.
// Cobrem a descoberta (operacoes, ajuda, esquema: geradas da tabela de operações), o uso errado
// (código 2), o banco novo, a importação (vários arquivos, lote, validar, três erros que voltam
// todos, nada gravado), a paginação (mais de duas páginas, sem repetir nem pular), os filtros e os
// campos, os indicadores (acerto na primeira tentativa, erros, desempenho), outro edital sem
// trocar o ativo, o sql somente leitura (cada tentativa de escrita recusada), o banco ocupado
// (código 3), as mudanças de dois atores, atualizar e avisar vistos pelo lado do app, os pedidos,
// o cronograma por bloco e o servidor MCP. O executável real roda no `./build.sh check`.
//
// Nunca toca o banco do dono: a chamada sempre passa --banco com um arquivo temporário, e o
// terminal falso derruba o teste se a ferramenta pedir o banco padrão.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c"
#include "png/png.c"
#include "jpeg/jpeg.c"
#define DB_BUSY_TIMEOUT_TOOL_MS 300   // o `ocupado` do teste não espera 10 s
#define DB_SANDBOX_MAX_CALLS    20000 // a consulta sem fim do teste para logo
#include "db/db.c"
#include "import/import.c"

#include "agente/agente.c"

#include "test.h"
#include "volume_gerar.h"
#include "fuzz_corpus.inc"
#include "fuzz_importar.inc"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h> // getpid (o mingw-w64 também tem)

#define C           "concordia-2026/analista-gestao-administrativa"
#define LP          C "/lingua-portuguesa"
#define CRASE       LP "/concordancia-regencia-crase/crase"
#define TIPOLOGIA   LP "/leitura-interpretacao/tipologia-textual"
#define FIGURAS     LP "/semantica/figuras-linguagem"
#define EDITAL_PATH "dados/editais/concordia-2026-analista-gestao-administrativa.json"
#define NOW         "2026-11-22 10:00:00"

// ---- O terminal falso -------------------------------------------------------------------------

typedef struct TestIo {
    Arena *arena;
    Str8List out;
    Str8List err;
    Str8 stdin_text;
    Str8List lines; // as linhas do stdin do MCP
    Str8Node *next_line;
    bool default_db_asked;
    const char *now; // o relógio da ferramenta (nulo: NOW)
} TestIo;

static void test_io_out(void *user, Str8 text)
{
    TestIo *io = user;
    str8_list_push(io->arena, &io->out, str8_copy(io->arena, text));
}

static void test_io_err(void *user, Str8 text)
{
    TestIo *io = user;
    str8_list_push(io->arena, &io->err, str8_copy(io->arena, text));
}

static bool test_io_read_all(void *user, Arena *arena, Str8 *text, Str8 *error)
{
    TestIo *io = user;
    (void) error;
    *text = str8_copy(arena, io->stdin_text);
    return true;
}

static bool test_io_read_line(void *user, Arena *arena, u64 max, Str8 *line, bool *too_long)
{
    TestIo *io = user;
    if (io->next_line == nullptr) {
        return false;
    }
    *too_long = io->next_line->string.len > max;
    *line = *too_long ? (Str8) {} : str8_copy(arena, io->next_line->string);
    io->next_line = io->next_line->next;
    return true;
}

static Str8 test_io_now(void *user, Arena *arena)
{
    const TestIo *io = user;
    return str8_copy(arena, str8_cstr(io->now != nullptr ? io->now : NOW));
}

static Str8 test_io_default_db(void *user, Arena *arena)
{
    TestIo *io = user;
    io->default_db_asked = true; // o teste falha: o banco do dono não se toca
    (void) arena;
    return (Str8) {};
}

static Ag_Io test_ag_io(TestIo *io)
{
    return (Ag_Io) {.user = io,
                    .read_all = test_io_read_all,
                    .read_line = test_io_read_line,
                    .write_out = test_io_out,
                    .write_err = test_io_err,
                    .now = test_io_now,
                    .default_db = test_io_default_db};
}

typedef struct Test {
    Arena *arena;
    TestIo io;
    Str8 db;  // o banco temporário
    Str8 out; // o stdout da última chamada
    Str8 err;
} Test;

static sqlite3 *test_sql; // só para ler JSON (json_extract...) e montar arquivos

// Um valor do JSON: o texto de `SELECT json_extract(?1, ?2)` (vazio se NULL).
static Str8 jq(Arena *arena, Str8 json, const char *path)
{
    sqlite3_stmt *stmt = nullptr;
    Str8 result = {};
    if (sqlite3_prepare_v2(test_sql, "SELECT json_extract(?1, ?2)", -1, &stmt, nullptr) ==
        SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, (const char *) json.data, (int) json.len, SQLITE_STATIC);
        sqlite3_bind_text(stmt, 2, path, -1, SQLITE_STATIC);
        if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            result = str8_copy(arena, str8((const u8 *) sqlite3_column_text(stmt, 0),
                                           (u64) sqlite3_column_bytes(stmt, 0)));
        }
    }
    sqlite3_finalize(stmt);
    return result;
}

static i64 jq_int(Arena *arena, Str8 json, const char *path)
{
    return strtoll(str8_to_cstr(arena, jq(arena, json, path)), nullptr, 10);
}

// `SELECT <sql>` sobre o JSON (?1), um texto.
static Str8 jsql(Arena *arena, const char *sql, Str8 json)
{
    sqlite3_stmt *stmt = nullptr;
    Str8 result = {};
    if (sqlite3_prepare_v2(test_sql, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, (const char *) json.data, (int) json.len, SQLITE_STATIC);
        if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            result = str8_copy(arena, str8((const u8 *) sqlite3_column_text(stmt, 0),
                                           (u64) sqlite3_column_bytes(stmt, 0)));
        }
    }
    sqlite3_finalize(stmt);
    return result;
}

static Str8 test_temp_dir(Arena *arena)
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
    return str8_fmt(arena, "%.*s/mentoria-test-agente-%d", (int) dir.len, (const char *) dir.data,
                    (int) getpid());
}

static void test_remove_tree(Arena *arena, Str8 dir)
{
    Str8List names = {};
    Str8 error = {};
    if (!file_list_dir(arena, dir, &names, &error)) {
        return;
    }
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 path = str8_fmt(arena, "%.*s/%.*s", (int) dir.len, (const char *) dir.data,
                             (int) n->string.len, (const char *) n->string.data);
        if (!file_delete(arena, path, &error)) {
            test_remove_tree(arena, path);
            (void) file_remove_dir(arena, path, &error);
        }
    }
    (void) file_remove_dir(arena, dir, &error);
}

// Um banco novo e vazio, num arquivo temporário (cada teste o seu).
static Test test_begin(Arena *arena, const char *name)
{
    Test t = {.arena = arena};
    t.io.arena =
        arena_create(MB(8)); // à parte: o servidor MCP devolve a memória da arena da ferramenta
    Str8 dir = test_temp_dir(arena);
    Str8 error = {};
    (void) file_make_dirs(arena, dir, &error);
    t.db = str8_fmt(arena, "%.*s/%s.db", (int) dir.len, (const char *) dir.data, name);
    return t;
}

// Roda `mentoria-agente <args...>` (terminado por nullptr) com --banco no banco do teste.
static int test_run_with(Test *t, bool with_db, const char *first, ...)
{
    const char *argv[64];
    int argc = 0;
    argv[argc++] = "mentoria-agente";
    va_list args;
    va_start(args, first);
    for (const char *a = first; a != nullptr; a = va_arg(args, const char *)) {
        argv[argc++] = a;
    }
    va_end(args);
    if (with_db) {
        argv[argc++] = "--banco";
        argv[argc++] = str8_to_cstr(t->arena, t->db);
    }
    t->io.out = (Str8List) {};
    t->io.err = (Str8List) {};
    Ag_Io io = test_ag_io(&t->io);
    int code = agente_run(t->arena, &io, argc, (char **) argv);
    t->out = str8_list_join(t->arena, &t->io.out, (Str8) {});
    t->err = str8_list_join(t->arena, &t->io.err, (Str8) {});
    return code;
}

#define RUN(t, ...)      test_run_with((t), true, __VA_ARGS__, nullptr)
#define RUN_NODB(t, ...) test_run_with((t), false, __VA_ARGS__, nullptr)

static bool test_ok(Test *t) { return str8_equal(jq(t->arena, t->out, "$.ok"), S8("1")); }
static Str8 test_error_code(Test *t) { return jq(t->arena, t->out, "$.erro.codigo"); }

static bool test_json_valid(Arena *arena, Str8 text)
{
    return str8_equal(jsql(arena, "SELECT json_valid(?1)", text), S8("1"));
}

// A saída da última chamada é uma única linha de JSON válido, terminada em \n.
static void test_check_envelope(Test *t)
{
    CHECK(t->out.len > 1 && t->out.data[t->out.len - 1] == '\n');
    CHECK(test_json_valid(t->arena, t->out));
}

static void test_import_all(Test *t)
{
    int code = RUN(t, "importar", EDITAL_PATH, "tests/dados/materiais-exemplo.json",
                   "tests/dados/notas-exemplo.json", "tests/dados/questoes-exemplo.json",
                   "tests/dados/baterias-ligacoes.json", "tests/dados/simulados-exemplo.json",
                   "tests/dados/observacoes-exemplo.json");
    if (code != 0) {
        fprintf(stderr, "importar falhou: %.*s\n", (int) t->out.len, (const char *) t->out.data);
    }
    CHECK_EQ_INT(code, 0);
}

static Db *test_open_app(Test *t)
{
    Str8 error = {};
    Db *db =
        db_open_with(t->arena, t->db, &(Db_OpenOptions) {.role = DB_ROLE_APP}, nullptr, &error);
    CHECK(db != nullptr);
    return db;
}

// ---- Descoberta e uso errado -----------------------------------------------------------------

TEST(test_discovery)
{
    Arena *arena = arena_create(MB(4));
    Test t = test_begin(arena, "descoberta");
    // Sem banco nenhum: a descoberta não abre o banco.
    CHECK_EQ_INT(RUN_NODB(&t, "operacoes"), 0);
    test_check_envelope(&t);
    u32 op_count = 0;
    const Ag_Op *ops = ag_ops(&op_count);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), op_count);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados')", t.out),
               str8_fmt(arena, "%u", op_count));
    CHECK(!t.io.default_db_asked);
    // Cada operação traz nome, classe, resumo, parâmetros em JSON Schema e um exemplo real.
    for (u32 i = 0; i < op_count; i++) {
        char path[64];
        snprintf(path, sizeof path, "$.dados[%u].nome", i);
        CHECK_STR8(jq(arena, t.out, path), str8_cstr(ops[i].name));
        snprintf(path, sizeof path, "$.dados[%u].parametros.type", i);
        CHECK_STR8(jq(arena, t.out, path), S8("object"));
        snprintf(path, sizeof path, "$.dados[%u].exemplo", i);
        Str8 example = jq(arena, t.out, path);
        CHECK(str8_starts_with(example, S8("mentoria-agente ")));
        CHECK(ag_find(example, str8_cstr(ops[i].name)) != UINT64_MAX);
        snprintf(path, sizeof path, "$.dados[%u].classe", i);
        Str8 class = jq(arena, t.out, path);
        CHECK(str8_equal(class, S8("leitura")) || str8_equal(class, S8("escrita")) ||
              str8_equal(class, S8("destrutiva")));
    }
    // Os nomes são únicos e cada parâmetro obrigatório está em "required".
    for (u32 i = 0; i < op_count; i++) {
        for (u32 j = 0; j < i; j++) {
            CHECK(strcmp(ops[i].name, ops[j].name) != 0);
        }
        CHECK(ops[i].run != nullptr && ops[i].summary != nullptr && ops[i].example != nullptr);
        CHECK(ops[i].list == nullptr || ops[i].detail == nullptr);
    }
    // ajuda: o guia, a ajuda de uma operação (uma e duas palavras) e a que não existe.
    CHECK_EQ_INT(RUN_NODB(&t, "ajuda"), 0);
    test_check_envelope(&t);
    CHECK(ag_find(t.out, S8("uso: mentoria-agente")) != UINT64_MAX);
    CHECK_EQ_INT(RUN_NODB(&t, "ajuda", "questoes"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.nome"), S8("questoes"));
    CHECK_STR8(jq(arena, t.out, "$.dados.parametros[0].nome"), S8("materia"));
    CHECK_EQ_INT(RUN_NODB(&t, "ajuda", "edital", "ativar"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.classe"), S8("escrita"));
    CHECK_EQ_INT(RUN_NODB(&t, "ajuda", "nao-existe"), 5);
    CHECK_STR8(test_error_code(&t), S8("nao_encontrado"));
    // esquema: o modelo (JSON válido, com o glossário) sem banco.
    CHECK_EQ_INT(RUN_NODB(&t, "esquema"), 0);
    test_check_envelope(&t);
    CHECK(ag_find(t.out, S8("questoes_feitas")) != UINT64_MAX);
    CHECK(!t.io.default_db_asked);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

TEST(test_usage_errors)
{
    Arena *arena = arena_create(MB(4));
    Test t = test_begin(arena, "uso");
    int code = test_run_with(&t, false, nullptr);
    CHECK_EQ_INT(code, 2); // sem operação
    CHECK(ag_find(t.err, S8("falta o que fazer")) != UINT64_MAX);
    test_check_envelope(&t);
    CHECK_STR8(test_error_code(&t), S8("uso"));
    CHECK_EQ_INT(RUN_NODB(&t, "ação"), 2);
    CHECK(ag_find(t.err, S8("comando desconhecido: \"ação\"")) != UINT64_MAX);
    CHECK_EQ_INT(RUN(&t, "topicos", "--nao-existe", "1"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "x"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "0"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "1001"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "meio"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite"), 2); // falta o valor
    CHECK_EQ_INT(RUN(&t, "desempenho"), 2);          // falta --por
    CHECK_EQ_INT(RUN(&t, "questao"), 2);             // falta a chave
    CHECK_EQ_INT(RUN(&t, "questao", "a", "b"), 2);   // argumentos demais
    CHECK_EQ_INT(RUN(&t, "cronograma", "--de", "2026-13-40"), 2);
    CHECK_EQ_INT(RUN(&t, "mudancas"), 2); // falta --desde
    CHECK_EQ_INT(RUN(&t, "estado", "--formato", "xml"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--depois", "zz"), 2); // cursor que não é de uma página
    CHECK(!t.io.default_db_asked);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Banco novo -----------------------------------------------------------------------------

TEST(test_new_database)
{
    Arena *arena = arena_create(MB(8));
    Test t = test_begin(arena, "novo");
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    test_check_envelope(&t);
    CHECK_STR8(jq(arena, t.out, "$.operacao"), S8("estado"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.revisao"), 0);
    CHECK(jq_int(arena, t.out, "$.dados.esquema") >= 20);
    CHECK_STR8(jq(arena, t.out, "$.dados.programa"), S8(MENTORIA_VERSAO));
    CHECK_STR8(jq(arena, t.out, "$.dados.banco"), t.db);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.pedidos_pendentes"), 0);
    // Sem edital, cada leitura responde (listas vazias, panorama com nulos), nunca falha.
    const char *reads[] = {"resumo",    "editais", "edital",      "topicos",    "cronograma",
                           "materiais", "notas",   "questoes",    "tentativas", "baterias",
                           "simulados", "erros",   "observacoes", "pedidos",    "evolucao",
                           "verificar", "esquema"};
    for (u32 i = 0; i < ARRAY_COUNT(reads); i++) {
        int code = RUN(&t, reads[i]);
        if (code != 0) {
            fprintf(stderr, "%s: %.*s\n", reads[i], (int) t.out.len, (const char *) t.out.data);
        }
        CHECK_EQ_INT(code, 0);
        test_check_envelope(&t);
    }
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "materia"), 0);
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0"), 0);
    CHECK_EQ_INT(RUN(&t, "questao", "nao-existe"), 5);
    CHECK_EQ_INT(RUN(&t, "topico", "nao-existe"), 5);
    CHECK_EQ_INT(RUN(&t, "dia", "2030-01-01"), 5);
    CHECK_EQ_INT(RUN(&t, "nota", "nao-existe"), 5);
    CHECK_EQ_INT(RUN(&t, "material", "nao-existe"), 5);
    CHECK_EQ_INT(RUN(&t, "simulado", "nao-existe"), 5);
    CHECK_EQ_INT(RUN(&t, "bateria", "nao-existe"), 5);
    CHECK_EQ_INT(RUN(&t, "pedido", "9"), 5);
    CHECK_EQ_INT(RUN(&t, "edital", "ativar", "nao/existe"), 5);
    CHECK_EQ_INT(RUN(&t, "topicos", "--edital", "nao/existe"), 5);
    CHECK(!t.io.default_db_asked);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Importação -----------------------------------------------------------------------------

TEST(test_import)
{
    Arena *arena = arena_create(MB(16));
    Test t = test_begin(arena, "importar");
    // validar: confere sem gravar, e o segundo arquivo enxerga o primeiro (edital, depois
    // materiais).
    CHECK_EQ_INT(RUN(&t, "validar", EDITAL_PATH, "tests/dados/materiais-exemplo.json"), 0);
    test_check_envelope(&t);
    CHECK_STR8(jq(arena, t.out, "$.resultado.gravado"), S8("0"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.arquivos[1].novos.n"), 19);
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    // importar: todos os formatos, cada arquivo na sua transação.
    test_import_all(&t);
    CHECK_STR8(jq(arena, t.out, "$.resultado.gravado"), S8("1"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.resultado.arquivos')", t.out), S8("7"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.arquivos[1].novos.n"), 19);
    CHECK(jq_int(arena, t.out, "$.revisao") > 0);
    // Reimportar: tudo igual, nada novo.
    test_import_all(&t);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.arquivos[1].novos.n"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.arquivos[1].iguais.n"), 19);
    // O estado agora mostra o edital.
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.edital_ativo"), S8(C));
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].ativo"), S8("1"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].materias"), 4);
    // stdin: `-` lê do stdin.
    t.io.stdin_text = S8("{\"formato\":\"concurseiro-observacoes\",\"versao\":1}");
    CHECK_EQ_INT(RUN(&t, "importar", "-"), 1); // recusado (faltam campos), mas lido
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[0].arquivo"), S8("(stdin)"));
    // Arquivo que não existe.
    CHECK_EQ_INT(RUN(&t, "importar", "tests/dados/nao-existe.json"), 1);
    CHECK_STR8(test_error_code(&t), S8("dado_invalido"));
    // Formato desconhecido.
    t.io.stdin_text = S8("{\"formato\":\"outra-coisa\",\"versao\":1}");
    CHECK_EQ_INT(RUN(&t, "importar", "-"), 1);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// Um edital com três erros, em lugares diferentes (as três falhas voltam, na ordem do arquivo).
TEST(test_import_three_errors)
{
    Arena *arena = arena_create(MB(16));
    Test t = test_begin(arena, "tres-erros");
    Str8 error = {};
    Str8 base = {};
    CHECK(file_read_all(arena, S8(EDITAL_PATH), MB(8), &base, &error));
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(
              test_sql,
              "SELECT json_set(?1, '$.materias[1].extra', 1, '$.materias[0].itens[1].nome', 5, "
              "'$.edital.orgao', '')",
              -1, &stmt, nullptr) == SQLITE_OK);
    sqlite3_bind_text(stmt, 1, (const char *) base.data, (int) base.len, SQLITE_STATIC);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    Str8 bad = str8_copy(arena, str8((const u8 *) sqlite3_column_text(stmt, 0),
                                     (u64) sqlite3_column_bytes(stmt, 0)));
    sqlite3_finalize(stmt);
    Str8 path = str8_fmt(arena, "%.*s/ruim.json", (int) test_temp_dir(arena).len,
                         (const char *) test_temp_dir(arena).data);
    CHECK(file_write_atomic(arena, path, bad, &error));
    CHECK_EQ_INT(RUN(&t, "importar", str8_to_cstr(arena, path)), 1);
    test_check_envelope(&t);
    CHECK_STR8(test_error_code(&t), S8("dado_invalido"));
    CHECK_EQ_INT(
        strtoll(str8_to_cstr(arena,
                             jsql(arena, "SELECT json_array_length(?1, '$.erro.falhas')", t.out)),
                nullptr, 10),
        3);
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[0].caminho"), S8("edital.orgao"));
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[0].codigo"), S8("vazio"));
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[1].caminho"), S8("materias[0].itens[1].nome"));
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[2].caminho"), S8("materias[1].extra"));
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[2].codigo"), S8("desconhecido"));
    CHECK_STR8(jq(arena, t.out, "$.erro.gravado"), S8("0"));
    // Nada foi gravado.
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    // --lote: o bom entra junto com o ruim e tudo volta atrás.
    CHECK_EQ_INT(RUN(&t, "importar", "--lote", EDITAL_PATH, str8_to_cstr(arena, path)), 1);
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    // Sem --lote o bom (primeiro) fica, e para na recusa.
    CHECK_EQ_INT(RUN(&t, "importar", EDITAL_PATH, str8_to_cstr(arena, path)), 1);
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    // E o lote bom grava tudo.
    CHECK_EQ_INT(RUN(&t, "importar", "--lote", EDITAL_PATH, "tests/dados/materiais-exemplo.json"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.lote"), S8("1"));
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Leituras: paginação, filtros, campos, formatos ------------------------------------------

TEST(test_pagination)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "paginas");
    test_import_all(&t);
    // 164 tópicos em páginas de 50: quatro páginas, nenhum repetido nem pulado, na ordem.
    const char *orders[] = {"chave", "acerto", "estudo", "revisao"};
    for (u32 o = 0; o < ARRAY_COUNT(orders); o++) {
        Str8List keys = {};
        Str8 cursor = {};
        u32 pages = 0;
        i64 total = -1;
        do {
            int code = cursor.len > 0
                           ? RUN(&t, "topicos", "--limite", "50", "--ordenar", orders[o],
                                 "--depois", str8_to_cstr(arena, cursor))
                           : RUN(&t, "topicos", "--limite", "50", "--ordenar", orders[o]);
            CHECK_EQ_INT(code, 0);
            if (code != 0) {
                break;
            }
            pages++;
            if (total < 0) {
                total = jq_int(arena, t.out, "$.total");
            }
            CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), total);
            Str8 page = jsql(
                arena,
                "SELECT group_concat(value ->> '$.chave', char(10)) FROM json_each(?1, '$.dados')",
                t.out);
            str8_list_push(arena, &keys, page);
            cursor = jq(arena, t.out, "$.proximo");
        } while (cursor.len > 0 && pages < 10);
        CHECK_EQ_INT(pages, 4);
        CHECK_EQ_INT(total, 164);
        Str8 all = str8_list_join(arena, &keys, S8("\n"));
        // Linhas distintas = 164: nenhuma repetida.
        u64 lines = 1;
        for (u64 i = 0; i < all.len; i++) {
            lines += all.data[i] == '\n';
        }
        CHECK_EQ_INT(lines, 164);
        Str8 distinct = jsql(arena,
                             "SELECT count(DISTINCT value) FROM json_each('[\"' || replace(?1, "
                             "char(10), '\",\"') || '\"]')",
                             all);
        CHECK_STR8(distinct, S8("164"));
    }
    // A última página: proximo nulo; uma página que cabe tudo também.
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "1000"), 0);
    CHECK_STR8(jq(arena, t.out, "$.proximo"), (Str8) {});
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados')", t.out), S8("164"));
    // O cursor de uma ordem não vale em outra, nem com outro filtro de ordem.
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "2"), 0);
    Str8 cursor = jq(arena, t.out, "$.proximo");
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "2", "--ordenar", "acerto", "--depois",
                     str8_to_cstr(arena, cursor)),
                 2);
    // Questões: seis páginas de 7 (40 questões).
    Str8List qkeys = {};
    Str8 qcursor = {};
    u32 qpages = 0;
    do {
        int code = qcursor.len > 0 ? RUN(&t, "questoes", "--limite", "7", "--depois",
                                         str8_to_cstr(arena, qcursor))
                                   : RUN(&t, "questoes", "--limite", "7");
        CHECK_EQ_INT(code, 0);
        if (code != 0) {
            break;
        }
        qpages++;
        str8_list_push(
            arena, &qkeys,
            jsql(arena,
                 "SELECT group_concat(value ->> '$.chave', char(10)) FROM json_each(?1, '$.dados')",
                 t.out));
        qcursor = jq(arena, t.out, "$.proximo");
    } while (qcursor.len > 0 && qpages < 20);
    CHECK_EQ_INT(qpages, 6);
    Str8 qall = str8_list_join(arena, &qkeys, S8("\n"));
    CHECK_STR8(jsql(arena,
                    "SELECT count(DISTINCT value) FROM json_each('[\"' || replace(?1, char(10), "
                    "'\",\"') || '\"]')",
                    qall),
               S8("40"));
    // Uma página nova não muda a revisão de uma leitura sem escrita.
    i64 revision = jq_int(arena, t.out, "$.revisao");
    CHECK_EQ_INT(RUN(&t, "questoes", "--limite", "1"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.revisao"), revision);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// Os simulados sem data prevista (ela é opcional) vêm primeiro, e as páginas de um em um passam por
// todos, sem repetir nem pular: a chave da ordem nunca é nula.
TEST(test_pagination_undated_simulados)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "simulados-sem-data");
    CHECK_EQ_INT(RUN(&t, "importar", EDITAL_PATH), 0);
    Str8 error = {};
    Str8 base = {};
    CHECK(file_read_all(arena, S8("tests/dados/simulados-exemplo.json"), MB(8), &base, &error));
    Str8 undated = jsql(arena,
                        "SELECT json_remove(?1, '$.simulados[0].prevista_em', "
                        "'$.simulados[1].prevista_em', '$.simulados[2].prevista_em')",
                        base);
    Str8 dir = test_temp_dir(arena);
    Str8 path = str8_fmt(arena, "%.*s/sem-data.json", (int) dir.len, (const char *) dir.data);
    CHECK(file_write_atomic(arena, path, undated, &error));
    CHECK_EQ_INT(RUN(&t, "importar", str8_to_cstr(arena, path)), 0);
    Str8List keys = {};
    Str8 cursor = {};
    u32 pages = 0;
    do {
        int code = cursor.len > 0 ? RUN(&t, "simulados", "--limite", "1", "--depois",
                                        str8_to_cstr(arena, cursor))
                                  : RUN(&t, "simulados", "--limite", "1");
        CHECK_EQ_INT(code, 0);
        if (code != 0) {
            break;
        }
        pages++;
        str8_list_push(arena, &keys, jq(arena, t.out, "$.dados[0].chave"));
        cursor = jq(arena, t.out, "$.proximo");
    } while (cursor.len > 0 && pages < 10);
    CHECK_EQ_INT(pages, 4);
    CHECK_STR8(jsql(arena,
                    "SELECT count(DISTINCT value) FROM json_each('[\"' || replace(?1, char(10), "
                    "'\",\"') || '\"]')",
                    str8_list_join(arena, &keys, S8("\n"))),
               S8("4"));
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

TEST(test_filters_and_fields)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "filtros");
    test_import_all(&t);
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "nao_estudado"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 164);
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "estudado"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    CHECK_EQ_INT(RUN(&t, "topicos", "--materia", LP), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 31);
    CHECK_EQ_INT(
        RUN(&t, "topicos", "--materia", LP, "--sem", "questoes", "--estado", "nao_estudado"), 0);
    CHECK(jq_int(arena, t.out, "$.total") > 0 && jq_int(arena, t.out, "$.total") < 31);
    // --campos: só os pedidos; o completo traz mais; um nome que não existe é erro de uso.
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "1", "--campos", "chave,acerto"), 0);
    CHECK_STR8(jsql(arena, "SELECT count(*) FROM json_each(?1, '$.dados[0]')", t.out), S8("2"));
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "1", "--campos", "completo"), 0);
    CHECK(jq(arena, t.out, "$.dados[0].nome").len > 0);
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "1", "--campos", "chave,naoexiste"), 2);
    // Filtros dos outros domínios.
    CHECK_EQ_INT(RUN(&t, "materiais", "--estudado", "nao"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 19);
    CHECK_EQ_INT(RUN(&t, "materiais", "--materia", LP), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 3);
    CHECK_EQ_INT(RUN(&t, "materiais", "--busca", "CRASE"), 0); // sem acento: ASCII sem caixa
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK_EQ_INT(RUN(&t, "materiais", "--topico", CRASE), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK_EQ_INT(RUN(&t, "notas", "--revisada", "nao"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 6);
    CHECK_EQ_INT(RUN(&t, "notas", "--favorita"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    CHECK_EQ_INT(RUN(&t, "notas", "--mudou-desde-revisao"), 0);
    CHECK_EQ_INT(RUN(&t, "questoes", "--respondida", "nao"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 40);
    CHECK_EQ_INT(RUN(&t, "questoes", "--origem", "gerada", "--dificuldade", "facil"), 0);
    CHECK_EQ_INT(RUN(&t, "questoes", "--bateria", "bateria-lp-crase-reforco"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 6);
    CHECK_EQ_INT(RUN(&t, "questoes", "--topico", CRASE), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK_EQ_INT(RUN(&t, "questoes", "--busca", "crase"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    // Sem caixa nem acento: "CONTRATACAO" acha "contratação"; "%" vale por si.
    CHECK_EQ_INT(RUN(&t, "questoes", "--busca", "contratação"), 0);
    i64 accented = jq_int(arena, t.out, "$.total");
    CHECK(accented >= 1);
    CHECK_EQ_INT(RUN(&t, "questoes", "--busca", "CONTRATACAO"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), accented);
    CHECK_EQ_INT(RUN(&t, "questoes", "--busca", "%"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    CHECK_EQ_INT(RUN(&t, "baterias", "--estado", "pendente"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 3);
    CHECK_EQ_INT(RUN(&t, "baterias", "--estado", "concluida"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    CHECK_EQ_INT(RUN(&t, "observacoes", "--tipo", "atencao"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    // A árvore do edital: níveis e números sob demanda.
    CHECK_EQ_INT(RUN(&t, "edital", "--ate-nivel", "1"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 4);
    CHECK_EQ_INT(RUN(&t, "edital", "--ate-nivel", "1", "--com", "estudo,questoes,notas,materiais"),
                 0);
    CHECK(jq(arena, t.out, "$.dados[0].questoes").len > 0);
    CHECK(jq(arena, t.out, "$.dados[0].materiais").len > 0);
    CHECK_EQ_INT(RUN(&t, "edital", "--com", "nada"), 2);
    // Detalhes.
    CHECK_EQ_INT(RUN(&t, "topico", CRASE), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.chave"), S8(CRASE));
    CHECK_STR8(jq(arena, t.out, "$.dados.materia_nome"), S8("Língua Portuguesa"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.ancestrais')", t.out), S8("2"));
    CHECK_EQ_INT(RUN(&t, "questao", "lp-crase-01"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.questao.gabarito"), S8("C"));
    CHECK_EQ_INT(RUN(&t, "material", "ce-lrf-lei"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.chave"), S8("ce-lrf-lei"));
    CHECK_EQ_INT(RUN(&t, "nota", "ce-principios-vespera"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.markdown"), (Str8) {}); // só com --conteudo
    CHECK_EQ_INT(RUN(&t, "nota", "ce-principios-vespera", "--conteudo", "--versoes"), 0);
    CHECK(str8_starts_with(jq(arena, t.out, "$.dados.markdown"), S8("# Véspera")));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.versoes')", t.out), S8("1"));
    CHECK_EQ_INT(RUN(&t, "bateria", "bateria-lp-crase-reforco"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.questao_lista')", t.out),
               S8("6"));
    CHECK_EQ_INT(RUN(&t, "simulado", "simulado-exemplo-1"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.titulo"), S8("Simulado 1"));
    // jsonl: um registro por linha e, na última, o envelope sem "dados".
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "3", "--formato", "jsonl"), 0);
    u32 lines = 0;
    for (u64 i = 0; i < t.out.len; i++) {
        lines += t.out.data[i] == '\n';
    }
    CHECK_EQ_INT(lines, 4);
    Str8 last = str8_substr(t.out, 0, t.out.len - 1);
    for (u64 i = last.len; i > 0; i--) {
        if (last.data[i - 1] == '\n') {
            last = str8_skip(last, i);
            break;
        }
    }
    CHECK(test_json_valid(arena, last));
    CHECK_STR8(jq(arena, last, "$.total"), S8("164"));
    CHECK_STR8(jq(arena, last, "$.dados"), (Str8) {});
    CHECK(!t.io.default_db_asked);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Indicadores: respostas, erros, desempenho, simulados --------------------------------------

TEST(test_indicators)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "indicadores");
    test_import_all(&t);
    Db *db = test_open_app(&t);
    Str8 error = {};
    Db_Attempt attempt = {};
    // lp-crase-01 (gabarito C): erra na primeira e acerta na segunda; lp-concordancia-02 (certo):
    // acerta.
    CHECK(db_add_attempt(db, arena,
                         &(Db_AttemptNew) {.question = S8("lp-crase-01"),
                                           .answer = S8("A"),
                                           .seconds = 30,
                                           .now = S8("2026-11-20 10:00:00")},
                         &attempt, &error));
    CHECK(db_add_attempt(db, arena,
                         &(Db_AttemptNew) {.question = S8("lp-crase-01"),
                                           .answer = S8("C"),
                                           .seconds = 20,
                                           .now = S8("2026-11-20 10:05:00")},
                         &attempt, &error));
    CHECK(db_add_attempt(db, arena,
                         &(Db_AttemptNew) {.question = S8("lp-concordancia-02"),
                                           .answer = S8("certo"),
                                           .seconds = 25,
                                           .now = S8("2026-11-21 10:00:00")},
                         &attempt, &error));
    // Um simulado: uma resposta errada e o resto em branco.
    Db_SimuladoSession session = {};
    CHECK(db_simulado_start(db, arena, S8("simulado-exemplo-1"), S8("2026-11-21 09:00:00"),
                            &session, &error));
    CHECK(session.item_count > 0);
    for (u32 i = 0; i < session.item_count; i++) {
        if (str8_equal(session.items[i].question.key, S8("lp-crase-01")) ||
            str8_equal(session.items[i].question.key, S8("lp-concordancia-02"))) {
            continue; // as duas do treino ficam só com as respostas de treino
        }
        Str8 answer =
            str8_equal(session.items[i].question.format, S8("multipla")) ? S8("A") : S8("certo");
        CHECK(db_simulado_answer(db, arena, session.id, session.items[i].question.key, answer,
                                 false, (Str8) {}, 60, S8("2026-11-21 09:05:00"), &error));
    }
    Db_SimuladoRun run = {};
    CHECK(
        db_simulado_deliver(db, arena, session.id, false, S8("2026-11-21 10:00:00"), &run, &error));
    db_close(db);

    CHECK_EQ_INT(RUN(&t, "tentativas"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 3);
    CHECK_EQ_INT(RUN(&t, "tentativas", "--certa", "nao"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK_EQ_INT(
        RUN(&t, "tentativas", "--de", "2026-11-21", "--ate", "2026-11-21", "--materia", LP), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    // acerto = primeira tentativa: lp-crase-01 errou a primeira (mesmo tendo acertado depois).
    CHECK_EQ_INT(RUN(&t, "questoes", "--acertou", "nao", "--topico", CRASE), 0);
    CHECK_STR8(
        jsql(
            arena,
            "SELECT count(*) FROM json_each(?1, '$.dados') WHERE value ->> '$.chave' = "
            "'lp-crase-01' AND value ->> '$.primeira_certa' = 0 AND value ->> '$.ultima_certa' = 1",
            t.out),
        S8("1"));
    CHECK_EQ_INT(RUN(&t, "questoes", "--acertou", "sim", "--topico", CRASE), 0);
    CHECK_STR8(jsql(arena,
                    "SELECT count(*) FROM json_each(?1, '$.dados') WHERE value ->> '$.chave' = "
                    "'lp-crase-01'",
                    t.out),
               S8("0"));
    CHECK_EQ_INT(RUN(&t, "questao", "lp-crase-01"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.tentativas')", t.out), S8("2"));
    CHECK_STR8(jq(arena, t.out, "$.dados.tentativas[0].certa"), S8("0"));
    CHECK_STR8(jq(arena, t.out, "$.dados.tentativas[1].certa"), S8("1"));
    // desempenho por matéria bate com a conta feita à mão no SQL (questões feitas, respostas,
    // acerto).
    CHECK_EQ_INT(
        RUN(&t, "sql",
            "SELECT count(DISTINCT t.questao), count(*), "
            "printf('%.4f', sum(t.certa) FILTER (WHERE t.numero = 1) * 1.0 / count(DISTINCT "
            "t.questao)), "
            "printf('%.4f', (SELECT sum(x.certa) * 1.0 FROM v_tentativa AS x WHERE x.conta AND "
            "x.materia = t.materia "
            "AND x.numero = (SELECT max(y.numero) FROM v_tentativa AS y WHERE y.questao = "
            "x.questao)) / count(DISTINCT t.questao)) "
            "FROM v_tentativa AS t WHERE t.conta AND t.materia LIKE '%/lingua-portuguesa'"),
        0);
    Str8 expected = jq(arena, t.out, "$.dados.linhas[0]");
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "materia"), 0);
    Str8 lp = jsql(arena,
                   "SELECT value FROM json_each(?1, '$.dados') WHERE value ->> '$.grupo' LIKE "
                   "'%/lingua-portuguesa'",
                   t.out);
    CHECK_STR8(jq(arena, lp, "$.questoes_feitas"), jq(arena, expected, "$[0]"));
    CHECK_STR8(jq(arena, lp, "$.respostas"), jq(arena, expected, "$[1]"));
    CHECK(strtod(str8_to_cstr(arena, jq(arena, lp, "$.acerto")), nullptr) -
              strtod(str8_to_cstr(arena, jq(arena, expected, "$[2]")), nullptr) <
          0.0001);
    CHECK(strtod(str8_to_cstr(arena, jq(arena, lp, "$.acerto_ultima")), nullptr) -
              strtod(str8_to_cstr(arena, jq(arena, expected, "$[3]")), nullptr) <
          0.0001);
    CHECK(jq_int(arena, lp, "$.respostas") >
          jq_int(arena, lp, "$.questoes_feitas")); // lp-crase-01 respondida duas vezes
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "semana"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "dificuldade"), 0);
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "topico", "--de", "2026-11-21", "--ate",
                     "2026-11-21", "--materia", LP),
                 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    // o resumo conta o mesmo (questões feitas e respostas por matéria).
    CHECK_EQ_INT(RUN(&t, "resumo"), 0);
    Str8 lp_summary = jsql(arena,
                           "SELECT value FROM json_each(?1, '$.dados.materias') WHERE value ->> "
                           "'$.nome' = 'Língua Portuguesa'",
                           t.out);
    CHECK_STR8(jq(arena, lp_summary, "$.questoes_feitas"), jq(arena, lp, "$.questoes_feitas"));
    CHECK_STR8(jq(arena, lp_summary, "$.respostas"), jq(arena, lp, "$.respostas"));
    // topicos: o acerto do tópico vem das questões ligadas a ele.
    CHECK_EQ_INT(RUN(&t, "topico", CRASE), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.questoes.acerto"), S8("0.0"));
    // erros: o último simulado entregue.
    CHECK_EQ_INT(RUN(&t, "erros", "--simulado", "ultimo"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK(jq(arena, t.out, "$.dados[0].gabarito").len > 0);
    CHECK(jq(arena, t.out, "$.dados[0].topico").len > 0);
    CHECK_EQ_INT(RUN(&t, "erros", "--simulado", "simulado-exemplo-1"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    CHECK_EQ_INT(RUN(&t, "erros", "--desde", "2026-11-22"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    CHECK_EQ_INT(RUN(&t, "simulado", "simulado-exemplo-1", "--resultado"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.resultado.sessao"),
               str8_fmt(arena, "%lld", (long long) session.id));
    CHECK(jq(arena, t.out, "$.dados.resultado.por_materia").len > 0);
    CHECK_EQ_INT(RUN(&t, "simulados"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].entregues"), 1);
    CHECK_EQ_INT(RUN(&t, "resumo"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.ultimo_simulado.simulado"), S8("simulado-exemplo-1"));
    CHECK_EQ_INT(RUN(&t, "evolucao"), 0);
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "simulados"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.simulados')", t.out), S8("1"));
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "acerto"), 0);
    // A ferramenta e o app dão o mesmo número: as questões da semana e a sequência vêm de
    // v_consistencia e v_sequencia.
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "consistencia"), 0);
    CHECK_EQ_INT(
        RUN(&t, "sql",
            "SELECT coalesce(sum(questoes_bateria_feitas), 0), coalesce(sum(respostas), 0) "
            "FROM v_consistencia"),
        0);
    Str8 view_sums = jq(arena, t.out, "$.dados.linhas[0]");
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "consistencia"), 0);
    Str8 weeks = jsql(arena,
                      "SELECT json_array(sum(value ->> '$.questoes_feitas'), "
                      "sum(value ->> '$.respostas')) FROM json_each(?1, '$.dados.consistencia')",
                      t.out);
    CHECK_STR8(weeks, view_sums);
    // O tempo da semana é o tempo de estudo de v_consistencia (as respostas de treino e o simulado
    // entregue), em minutos_estudo; nenhum campo de foco.
    CHECK_EQ_INT(
        RUN(&t, "sql",
            "SELECT sum(m) FROM (SELECT sum(segundos_estudo) / 60 AS m FROM v_consistencia "
            "GROUP BY date(data, '-6 days', 'weekday 1'))"),
        0);
    Str8 study_minutes = jq(arena, t.out, "$.dados.linhas[0][0]");
    CHECK(study_minutes.len > 0 && !str8_equal(study_minutes, S8("0")));
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "consistencia"), 0);
    CHECK_STR8(jsql(arena,
                    "SELECT sum(value ->> '$.minutos_estudo') FROM json_each(?1, "
                    "'$.dados.consistencia')",
                    t.out),
               study_minutes);
    CHECK_STR8(jsql(arena,
                    "SELECT count(*) FROM json_each(?1, '$.dados.consistencia') "
                    "WHERE json_type(value, '$.minutos_foco') IS NOT NULL",
                    t.out),
               S8("0"));
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "sequencia"), 0);
    CHECK(jq(arena, t.out, "$.dados.sequencia.atual").len > 0);
    // As contas prontas da ferramenta (migração 27) dão o número das respostas da janela: sem
    // período, o desempenho lê as contas; com um período que cobre tudo, percorre as respostas.
    const char *bys[] = {"materia", "topico", "semana", "dificuldade"};
    for (u32 i = 0; i < ARRAY_COUNT(bys); i++) {
        CHECK_EQ_INT(RUN(&t, "desempenho", "--por", bys[i]), 0);
        Str8 ready = jq(arena, t.out, "$.dados");
        CHECK(jq_int(arena, t.out, "$.total") >= 1);
        CHECK_EQ_INT(
            RUN(&t, "desempenho", "--por", bys[i], "--de", "2000-01-01", "--ate", "2100-12-31"), 0);
        CHECK_STR8(jq(arena, t.out, "$.dados"), ready);
    }
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "topico", "--materia", LP), 0);
    Str8 ready = jq(arena, t.out, "$.dados");
    CHECK_EQ_INT(RUN(&t, "desempenho", "--por", "topico", "--materia", LP, "--de", "2000-01-01"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.dados"), ready);
    // O total de erros e de tentativas sem filtro vem das contas; com um filtro que deixa todas,
    // da contagem: o mesmo número. As páginas seguem o id pelo cursor.
    CHECK_EQ_INT(RUN(&t, "erros"), 0);
    i64 errors = jq_int(arena, t.out, "$.total");
    CHECK(errors >= 2);
    CHECK_EQ_INT(RUN(&t, "erros", "--desde", "2000-01-01"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), errors);
    CHECK_EQ_INT(RUN(&t, "tentativas"), 0);
    i64 answers = jq_int(arena, t.out, "$.total");
    CHECK_EQ_INT(RUN(&t, "tentativas", "--de", "2000-01-01"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), answers);
    // O resumo lê cada visão uma vez por matéria: os revisados são os tópicos com revisão de
    // v_topico, e os tópicos e estudados, os de v_andamento_materia.
    CHECK_EQ_INT(
        RUN(&t, "sql",
            "SELECT json_group_array(json_array(a.materia, a.topicos, a.marcados, (SELECT count(*) "
            "FROM v_topico AS t WHERE t.materia = a.materia AND t.revisoes > 0))) FROM (SELECT * "
            "FROM v_andamento_materia ORDER BY ordem) AS a"),
        0);
    Str8 by_view = jq(arena, t.out, "$.dados.linhas[0][0]");
    CHECK_EQ_INT(RUN(&t, "resumo"), 0);
    CHECK_STR8(jsql(arena,
                    "SELECT json_group_array(json_array(value ->> '$.materia', value ->> "
                    "'$.topicos', value ->> '$.estudados', value ->> '$.revisados')) FROM "
                    "json_each(?1, '$.dados.materias')",
                    t.out),
               by_view);
    CHECK_EQ_INT(RUN(&t, "erros", "--limite", "1"), 0);
    i64 first = jq_int(arena, t.out, "$.dados[0].tentativa");
    Str8 next = jq(arena, t.out, "$.proximo");
    CHECK_EQ_INT(RUN(&t, "erros", "--limite", "1", "--depois", str8_to_cstr(arena, next)), 0);
    CHECK(jq_int(arena, t.out, "$.dados[0].tentativa") > first);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), errors);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Outro edital sem trocar o ativo ---------------------------------------------------------

// A ferramenta no banco do gerador do volume (escala mínima: 12 matérias, 600 tópicos, respostas
// em muitas semanas, outro edital ao lado): o desempenho dá o mesmo pelas contas prontas e pelas
// respostas de um período que cobre tudo, o total dos erros é o da contagem, e as leituras que o
// volume massivo mede ficam dentro de tetos (as metas do massivo no release, com folga de 3 vezes
// no debug, onde o ASan pesa em cada malloc do SQLite; docs/arquitetura.md, "Volume massivo").
TEST(test_volume_agente)
{
    Arena *arena = arena_create(MB(64));
    Test t = test_begin(arena, "volume");
    Db *db = test_open_app(&t);
    Str8 error = {};
    bool generated =
        db != nullptr && vol_generate(db, arena, vol_scale("minima"), nullptr, nullptr, &error);
    CHECK(generated);
    if (db != nullptr) {
        db_close(db);
    }
    if (generated) {
        const char *bys[] = {"materia", "topico", "semana", "dificuldade"};
        for (u32 i = 0; i < ARRAY_COUNT(bys); i++) {
            CHECK_EQ_INT(RUN(&t, "desempenho", "--por", bys[i], "--limite", "1000"), 0);
            Str8 ready = jq(arena, t.out, "$.dados");
            CHECK(jq_int(arena, t.out, "$.total") >= 3); // as 3 dificuldades
            CHECK_EQ_INT(RUN(&t, "desempenho", "--por", bys[i], "--limite", "1000", "--de",
                             "2000-01-01", "--ate", "2100-12-31"),
                         0);
            CHECK_STR8(jq(arena, t.out, "$.dados"), ready);
        }
        CHECK_EQ_INT(RUN(&t, "erros"), 0);
        i64 errors = jq_int(arena, t.out, "$.total");
        CHECK(errors > 0);
        CHECK_EQ_INT(RUN(&t, "erros", "--desde", "2000-01-01"), 0);
        CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), errors);
        const char *calls[][5] = {
            {"resumo"},
            {"topicos", "--limite", "50"},
            {"evolucao"},
            {"desempenho", "--por", "topico"},
            {"desempenho", "--por", "semana"},
            {"desempenho", "--por", "dificuldade"},
            {"erros"},
            {"mudancas", "--desde", "0", "--limite", "1000"},
            {"questoes", "--busca", "lei"},
        };
        const f64 slack = BUILD_DEBUG ? 3.0 : 1.0;
        for (u32 i = 0; i < ARRAY_COUNT(calls); i++) {
            f64 best = 1e9;
            for (u32 round = 0; round < 3; round++) {
                // O relógio monotônico da base (o timespec_get com TIME_UTC não existe no mingw).
                u64 start = process_clock_us();
                int code = RUN(&t, calls[i][0], calls[i][1], calls[i][2], calls[i][3], calls[i][4]);
                u64 end = process_clock_us();
                CHECK_EQ_INT(code, 0);
                f64 s = (f64) (end - start) / 1e6;
                best = s < best ? s : best;
            }
            if (getenv("TEST_TIMES") != nullptr) {
                fprintf(stderr, "    volume: %s %s %.1f ms\n", calls[i][0],
                        calls[i][1] != nullptr ? calls[i][1] : "", best * 1e3);
            }
            CHECK(best < 0.2 * slack);
        }
    } else {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

TEST(test_other_cargo)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "outro");
    test_import_all(&t);
    // Um segundo edital: o mesmo arquivo com outro código de edital.
    Str8 error = {};
    Str8 base = {};
    CHECK(file_read_all(arena, S8(EDITAL_PATH), MB(8), &base, &error));
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(test_sql, "SELECT json_set(?1, '$.edital.chave', 'outro-2027')", -1,
                             &stmt, nullptr) == SQLITE_OK);
    sqlite3_bind_text(stmt, 1, (const char *) base.data, (int) base.len, SQLITE_STATIC);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    Str8 other = str8_copy(arena, str8((const u8 *) sqlite3_column_text(stmt, 0),
                                       (u64) sqlite3_column_bytes(stmt, 0)));
    sqlite3_finalize(stmt);
    Str8 dir = test_temp_dir(arena);
    Str8 path = str8_fmt(arena, "%.*s/outro.json", (int) dir.len, (const char *) dir.data);
    CHECK(file_write_atomic(arena, path, other, &error));
    CHECK_EQ_INT(RUN(&t, "importar", str8_to_cstr(arena, path)), 0);
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 2);
    // O ativo continua o primeiro (o segundo importado a partir do arquivo não o troca).
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    // Ler o outro sem trocar o ativo.
    CHECK_EQ_INT(RUN(&t, "topicos", "--edital", "outro-2027/analista-gestao-administrativa",
                     "--limite", "1"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.edital"), S8("outro-2027/analista-gestao-administrativa"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 164);
    CHECK(str8_starts_with(jq(arena, t.out, "$.dados[0].chave"), S8("outro-2027/")));
    CHECK_EQ_INT(RUN(&t, "questoes", "--edital", "outro-2027/analista-gestao-administrativa"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0); // as questões são do primeiro
    CHECK_EQ_INT(RUN(&t, "questoes"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 40);
    // O total de `mudancas --desde` é o do diário inteiro depois dele (sem percorrê-lo): conta
    // também as do outro edital, que a lista não traz; com --dominio, a contagem da lista.
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0", "--limite", "1000"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), jq_int(arena, t.out, "$.revisao"));
    CHECK(jsql(arena, "SELECT json_array_length(?1, '$.dados')", t.out).len > 0);
    CHECK(
        jq_int(arena, t.out, "$.total") >
        strtoll(str8_to_cstr(arena, jsql(arena, "SELECT json_array_length(?1, '$.dados')", t.out)),
                nullptr, 10));
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0", "--dominio", "edital", "--limite", "1000"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados') = ?1 ->> '$.total'", t.out),
               S8("1"));
    // Trocar: edital ativar muda o ativo (e vai ao diário).
    Str8 before = jq(arena, t.out, "$.revisao");
    CHECK_EQ_INT(RUN(&t, "edital", "ativar", "outro-2027/analista-gestao-administrativa"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.edital_ativo"),
               S8("outro-2027/analista-gestao-administrativa"));
    CHECK(jq_int(arena, t.out, "$.revisao") > strtoll(str8_to_cstr(arena, before), nullptr, 10));
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.edital_ativo"),
               S8("outro-2027/analista-gestao-administrativa"));
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados[1].ativo"), S8("1"));
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0", "--dominio", "configuracao"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 1);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- sql somente leitura ---------------------------------------------------------------------

TEST(test_sql_readonly)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "sql");
    test_import_all(&t);
    CHECK_EQ_INT(
        RUN(&t, "sql", "SELECT materia_nome, count(*) AS n FROM v_item GROUP BY 1 ORDER BY 1"), 0);
    test_check_envelope(&t);
    CHECK_STR8(jq(arena, t.out, "$.dados.colunas[1]"), S8("n"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.linhas')", t.out), S8("4"));
    CHECK_STR8(jq(arena, t.out, "$.dados.truncado"), S8("0"));
    // Os tipos saem como JSON: inteiro, texto, nulo.
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT 7, 'a\"b', NULL, 1.5"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.linhas[0]"), S8("[7,\"a\\\"b\",null,1.5]"));
    // O teto de linhas.
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT chave FROM v_item", "--maximo", "5"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.linhas')", t.out), S8("5"));
    CHECK_STR8(jq(arena, t.out, "$.dados.truncado"), S8("1"));
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT 1", "--maximo", "9999"), 2);
    // O teto de bytes (4 MiB) conferido antes de copiar: uma célula de 8 MiB não é copiada, e a
    // leitura sai truncada (antes, a linha inteira entrava e o truncado ficava falso).
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT printf('%.*c', 8388608, 'x') AS grande"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.linhas')", t.out), S8("0"));
    CHECK_STR8(jq(arena, t.out, "$.dados.truncado"), S8("1"));
    // O pragma de leitura funciona; a visão das tabelas também.
    CHECK_EQ_INT(RUN(&t, "sql", "PRAGMA user_version"), 0);
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT name FROM pragma_table_info('item')"), 0);

    // Tudo o que escreve (ou toca arquivo) é recusado, e o banco fica igual.
    CHECK_EQ_INT(RUN(&t, "sql",
                     "SELECT (SELECT count(*) FROM item) || '/' || (SELECT count(*) FROM mudanca) "
                     "|| '/' || (SELECT user_version FROM pragma_user_version)"),
                 0);
    Str8 before = jq(arena, t.out, "$.dados.linhas[0][0]");
    const char *forbidden[] = {
        "INSERT INTO configuracao (chave, valor) VALUES ('x', 'y')",
        "UPDATE item SET nome = 'x'",
        "DELETE FROM item",
        "DROP TABLE item",
        "DROP VIEW v_item",
        "CREATE TABLE x (a)",
        "CREATE TEMP TABLE x (a)",
        "CREATE VIEW x AS SELECT 1",
        "ATTACH DATABASE ':memory:' AS outro",
        "ATTACH DATABASE '/tmp/mentoria-test-anexo.db' AS outro",
        "DETACH DATABASE main",
        "PRAGMA user_version = 99",
        "PRAGMA journal_mode = DELETE",
        "PRAGMA foreign_keys = OFF",
        "PRAGMA writable_schema = ON",
        "PRAGMA wal_checkpoint(TRUNCATE)",
        "PRAGMA query_only = OFF",
        "VACUUM",
        "VACUUM INTO '/tmp/mentoria-test-copia.db'",
        "REINDEX",
        "ANALYZE",
        "BEGIN IMMEDIATE",
        "COMMIT",
        "SAVEPOINT a",
        "SELECT load_extension('/lib/x86_64-linux-gnu/libm.so.6')",
        "SELECT writefile('/tmp/mentoria-test-w', 'x')",
        "SELECT readfile('/etc/passwd')",
        "SELECT fts3_tokenizer('simple')",
        "SELECT 1; SELECT 2",
        "SELECT 1; DELETE FROM item",
        "WITH x AS (SELECT 1) DELETE FROM item",
        "WITH x AS (SELECT 1) INSERT INTO configuracao (chave, valor) VALUES ('x', 'y')",
        "REPLACE INTO configuracao (chave, valor) VALUES ('x', 'y')",
        "",
        "   ",
        "isto não é SQL",
        "SELECT * FROM tabela_que_nao_existe",
    };
    for (u32 i = 0; i < ARRAY_COUNT(forbidden); i++) {
        int code = RUN(&t, "sql", forbidden[i]);
        if (code == 0) {
            fprintf(stderr, "o sql deixou passar: %s\n", forbidden[i]);
        }
        CHECK(code != 0);
        CHECK(!test_ok(&t));
        test_check_envelope(&t);
    }
    CHECK_EQ_INT(RUN(&t, "sql",
                     "SELECT (SELECT count(*) FROM item) || '/' || (SELECT count(*) FROM mudanca) "
                     "|| '/' || (SELECT user_version FROM pragma_user_version)"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.linhas[0][0]"), before);
    CHECK(access("/tmp/mentoria-test-anexo.db", F_OK) != 0);
    CHECK(access("/tmp/mentoria-test-copia.db", F_OK) != 0);
    CHECK(access("/tmp/mentoria-test-w", F_OK) != 0);
    // Depois das recusas a conexão volta ao normal: uma escrita da própria ferramenta funciona.
    CHECK_EQ_INT(RUN(&t, "atualizar", "--dominio", "nota"), 0);
    // Uma consulta que não acaba é interrompida pelo teto de trabalho.
    CHECK_EQ_INT(RUN(&t, "sql",
                     "WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM c) SELECT "
                     "count(*) FROM c"),
                 1);
    CHECK(ag_find(t.out, S8("teto de trabalho")) != UINT64_MAX);
    CHECK_EQ_INT(
        RUN(&t, "sql", "SELECT count(*) FROM v_item AS a, v_item AS b, v_item AS c, v_item AS d"),
        1);
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT length(zeroblob(1000000000))"),
                 1); // passa do limite de tamanho
    // E ainda responde.
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT 1"), 0);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Concorrência: ocupado, mudanças de dois atores, atualizar e avisar -------------------------

// Uma expressão funda demais na operação sql (o SQL de fora, até 64 KB; o build tira o limite de
// profundidade do SQLite: SQLITE_MAX_EXPR_DEPTH=0) para na pilha do analisador, com um erro, sem
// estourar a pilha do processo.
TEST(test_sql_deep)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "sql-funda");
    test_import_all(&t);
    for (u32 depth = 1000; depth <= 30000; depth *= 3) {
        Str8List parts = {};
        str8_list_push(arena, &parts, S8("SELECT "));
        for (u32 i = 0; i < depth; i++) {
            str8_list_push(arena, &parts, S8("("));
        }
        str8_list_push(arena, &parts, S8("1"));
        for (u32 i = 0; i < depth; i++) {
            str8_list_push(arena, &parts, S8(")"));
        }
        Str8 sql = str8_list_join(arena, &parts, (Str8) {});
        int code = RUN(&t, "sql", str8_to_cstr(arena, sql));
        CHECK(code == 0 || code == 1);
        CHECK(code == 0 || ag_find(t.out, S8("Recursion limit")) != UINT64_MAX ||
              ag_find(t.out, S8("65536 bytes")) != UINT64_MAX);
    }
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

TEST(test_busy)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "ocupado");
    test_import_all(&t);
    // Outra conexão segura a trava de escrita: a ferramenta espera (a espera do teste é curta) e
    // sai com 3.
    Db *holder = test_open_app(&t);
    Str8 error = {};
    CHECK(db_batch_begin(holder, arena, &error));
    CHECK_EQ_INT(RUN(&t, "atualizar"), 3);
    test_check_envelope(&t);
    CHECK_STR8(test_error_code(&t), S8("ocupado"));
    CHECK_EQ_INT(RUN(&t, "importar", "tests/dados/materiais-exemplo.json"), 3);
    CHECK_EQ_INT(RUN(&t, "avisar", "oi"), 3);
    // Leituras continuam (o WAL deixa ler com um escritor).
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    CHECK_EQ_INT(RUN(&t, "topicos", "--limite", "1"), 0);
    CHECK(db_batch_end(holder, arena, false, &error));
    // Liberada a trava, a mesma chamada passa.
    CHECK_EQ_INT(RUN(&t, "atualizar"), 0);
    db_close(holder);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

TEST(test_changes_actors)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "mudancas");
    test_import_all(&t);
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    i64 cursor = jq_int(arena, t.out, "$.revisao");
    // O app (o dono) marca um material como estudado; o agente avisa.
    Db *db = test_open_app(&t);
    Str8 error = {};
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2026-11-22 10:00:00"),
                                  &error));
    db_close(db);
    CHECK_EQ_INT(RUN(&t, "avisar", "Plano pronto", "--tipo", "sucesso"), 0);
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde",
                     str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) cursor))),
                 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 2);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].ator"), S8("dono"));
    CHECK_STR8(jq(arena, t.out, "$.dados[0].dominio"), S8("material"));
    CHECK_STR8(jq(arena, t.out, "$.dados[0].acao"), S8("estudou"));
    CHECK_STR8(jq(arena, t.out, "$.dados[0].chave"), S8("lp-crase-video"));
    CHECK_STR8(jq(arena, t.out, "$.dados[1].ator"), S8("agente"));
    CHECK_STR8(jq(arena, t.out, "$.dados[1].acao"), S8("avisar"));
    CHECK_STR8(jq(arena, t.out, "$.dados[1].detalhe.texto"), S8("Plano pronto"));
    CHECK_STR8(jq(arena, t.out, "$.dados[1].detalhe.tipo"), S8("sucesso"));
    // --ator filtra; o cursor "revisao" do retrato avança com a escrita.
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0", "--ator", "dono"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    // atualizar: uma linha por domínio, vista pelo lado do app (db_changed_domains).
    db = test_open_app(&t);
    i64 last = 0;
    CHECK(db_last_change_id(db, arena, &last, &error));
    CHECK_EQ_INT(RUN(&t, "atualizar", "--dominio", "questao"), 0);
    u32 domains = 0;
    i64 newest = 0;
    CHECK(db_changed_domains(db, arena, last, &domains, &newest, &error));
    CHECK_EQ_INT(domains, 1u << DB_DOMAIN_QUESTAO);
    CHECK(newest > last);
    CHECK_EQ_INT(RUN(&t, "atualizar"), 0); // tudo
    CHECK(db_changed_domains(db, arena, newest, &domains, &newest, &error));
    CHECK_EQ_INT(domains, (1u << DB_DOMAIN_COUNT) - 1u);
    // avisar: o texto chega ao app pelo diário, e textos inválidos são recusados.
    Db_ChangeList list = {};
    CHECK_EQ_INT(RUN(&t, "avisar", "Olá, dono"), 0);
    CHECK(db_load_changes(db, arena, newest, 10, &list, &error));
    CHECK_EQ_INT(list.count, 1);
    if (list.count != 1) {
        return;
    }
    CHECK_STR8(list.changes[0].action, S8("avisar"));
    CHECK_STR8(list.changes[0].domain == DB_DOMAIN_CONFIGURACAO ? S8("ok") : S8("nao"), S8("ok"));
    CHECK(ag_find(list.changes[0].detail, S8("Olá, dono")) != UINT64_MAX);
    CHECK_EQ_INT(list.changes[0].actor, DB_ACTOR_AGENTE);
    db_close(db);
    CHECK_EQ_INT(RUN(&t, "avisar", ""), 1);
    CHECK_EQ_INT(RUN(&t, "avisar", "linha\nquebrada"), 1);
    char big[400];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = 0;
    CHECK_EQ_INT(RUN(&t, "avisar", big), 1);
    // --revisao: a escrita condicional falha (4) se o dono mudou algo depois.
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    i64 now_rev = jq_int(arena, t.out, "$.revisao");
    CHECK_EQ_INT(RUN(&t, "atualizar", "--revisao",
                     str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) now_rev))),
                 0);
    db = test_open_app(&t);
    CHECK(db_set_material_studied(db, arena, S8("ce-lei-14133"), true, S8("2026-11-22 11:00:00"),
                                  &error));
    db_close(db);
    CHECK_EQ_INT(RUN(&t, "atualizar", "--revisao",
                     str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) now_rev))),
                 4);
    CHECK_STR8(test_error_code(&t), S8("conflito"));
    // O que o dono estudou aparece nos números.
    CHECK_EQ_INT(RUN(&t, "materiais", "--estudado", "sim"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 2);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// topico marcar / desmarcar: só o agente marca o estudado, o tópico inteiro ou uma parte dele
// (migração 55); as leituras e o diário mostram as partes.
TEST(test_topic_marks)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "topico-marcar");
    test_import_all(&t);
#define VERBAL LP "/concordancia-regencia-crase/concordancia/verbal"
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    i64 cursor = jq_int(arena, t.out, "$.revisao");
    CHECK_EQ_INT(
        RUN(&t, "topico", "marcar", VERBAL, "--parte", "1", "--de", "3", "--em", "2026-11-20"), 0);
    test_check_envelope(&t);
    CHECK_STR8(jq(arena, t.out, "$.resultado.topico"), S8(VERBAL));
    CHECK_STR8(jsql(arena, "SELECT json_type(?1, '$.resultado.estudado_em')", t.out), S8("null"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.partes.feitas"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.partes.de"), 3);
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "em_progresso"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].chave"), S8(VERBAL));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].partes.feitas"), 1);
    CHECK_EQ_INT(RUN(&t, "topico", VERBAL), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.estudo.partes.de"), 3);
    CHECK_STR8(jq(arena, t.out, "$.dados.estudo.partes.ultima"), S8("2026-11-20"));
    // As outras duas: o tópico fica estudado, com a data da última.
    CHECK_EQ_INT(
        RUN(&t, "topico", "marcar", VERBAL, "--parte", "2", "--de", "3", "--em", "2026-11-20"), 0);
    CHECK_EQ_INT(
        RUN(&t, "topico", "marcar", VERBAL, "--parte", "3", "--de", "3", "--em", "2026-11-21"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estudado_em"), S8("2026-11-21"));
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "em_progresso"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    // Desmarcar uma parte tira o estudado; sem --parte, sai tudo.
    CHECK_EQ_INT(RUN(&t, "topico", "desmarcar", VERBAL, "--parte", "2"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_type(?1, '$.resultado.estudado_em')", t.out), S8("null"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.partes.feitas"), 2);
    CHECK_EQ_INT(RUN(&t, "topico", "desmarcar", VERBAL), 0);
    CHECK_STR8(jsql(arena, "SELECT json_type(?1, '$.resultado.partes')", t.out), S8("null"));
    // O tópico inteiro, sem partes, no dia de estudo de hoje.
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", CRASE), 0);
    CHECK(jq(arena, t.out, "$.resultado.estudado_em").len == 10);
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "estudado"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    // Recusas: --parte sem --de e a parte acima do total (uso), o item com subitens e a chave que
    // não existe (dado inválido).
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", VERBAL, "--parte", "2"), 2);
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", VERBAL, "--parte", "4", "--de", "3"), 2);
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", VERBAL, "--parte", "1", "--de", "21"), 2);
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", LP "/concordancia-regencia-crase"), 1);
    CHECK_STR8(test_error_code(&t), S8("dado_invalido"));
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", LP "/nada"), 1);
    // O diário: as marcas são do agente, parte a parte.
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde",
                     str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) cursor))),
                 0);
    CHECK_STR8(jsql(arena,
                    "SELECT group_concat(json_extract(value, '$.acao'), ',') FROM "
                    "json_each(?1, '$.dados')",
                    t.out),
               S8("marcou_parte,marcou_parte,marcou_parte,desmarcou_parte,"
                  "desmarcou_parte,desmarcou_parte,marcou"));
    CHECK_STR8(jq(arena, t.out, "$.dados[0].ator"), S8("agente"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].detalhe.partes"), 3);
    // A segunda volta tem seu próprio progresso e desmarcá-la preserva a primeira.
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", CRASE, "--volta", "2", "--parte", "1", "--de", "3"),
                 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.voltas"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.partes.volta"), 2);
    CHECK_EQ_INT(RUN(&t, "topicos", "--estado", "em_progresso", "--campos", "completo"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].voltas"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].partes.volta"), 2);

    CHECK_EQ_INT(RUN(&t, "topico", CRASE), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.estudo.historico[1].volta"), 2);
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", CRASE, "--volta", "2"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.voltas"), 2);
    CHECK_EQ_INT(RUN(&t, "topico", "desmarcar", CRASE, "--volta", "2"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.voltas"), 1);
    CHECK_EQ_INT(RUN(&t, "topico", "marcar", CRASE, "--volta", "21"), 2);

#undef VERBAL
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// mostrar: o pedido vai ao diário (domínio configuracao, chave "tela") e chega ao app pela leitura
// dele (db_load_show, o último); alvos que não existem, de outra tela ou sem a tela, recusados.
TEST(test_show)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "mostrar");
    test_import_all(&t);
    Db *db = test_open_app(&t);
    i64 last = 0;
    Str8 error = {};
    CHECK(db_last_change_id(db, arena, &last, &error));
    CHECK_EQ_INT(RUN(&t, "mostrar", "notas", "--nota", "lp-crase", "--texto", "Revise esta nota",
                     "--tipo", "sucesso"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.pedido.alvo"), S8("lp-crase"));
    Db_Show show = {};
    CHECK(db_load_show(db, arena, last, &show, &error));
    CHECK_STR8(show.screen, S8("notas"));
    CHECK_STR8(show.target, S8("lp-crase"));
    CHECK_STR8(show.text, S8("Revise esta nota"));
    CHECK_STR8(show.kind, S8("sucesso"));
    // O último vale; cada tela com o alvo dela.
    CHECK_EQ_INT(
        RUN(&t, "mostrar", "simulados", "--simulado", "simulado-exemplo-1", "--etapa", "correcao"),
        0);
    CHECK_EQ_INT(RUN(&t, "mostrar", "edital", "--item", CRASE), 0);
    CHECK_EQ_INT(RUN(&t, "mostrar", "materiais", "--materia", LP), 0);
    CHECK_EQ_INT(RUN(&t, "mostrar", "questoes", "--bateria", "bateria-lp-crase-reforco"), 0);
    CHECK_EQ_INT(RUN(&t, "mostrar", "cronograma", "--dia", "2026-11-30"), 0);
    CHECK(db_load_show(db, arena, last, &show, &error));
    CHECK_STR8(show.screen, S8("cronograma"));
    CHECK_STR8(show.target, S8("2026-11-30"));
    CHECK_EQ_INT(show.text.len, 0);
    CHECK_EQ_INT(RUN(&t, "mostrar", "evolucao"), 0);
    CHECK(db_load_show(db, arena, last, &show, &error));
    CHECK_STR8(show.screen, S8("evolucao"));
    CHECK_EQ_INT(show.target.len, 0);
    i64 newest = 0;
    CHECK(db_last_change_id(db, arena, &newest, &error));
    CHECK(!db_load_show(db, arena, newest, &show, &error) && error.len == 0); // nada depois
    db_close(db);
    // Recusados: a tela, o alvo de outra tela, a chave que não existe, a matéria que é tópico, o
    // texto inválido, a etapa sem simulado.
    CHECK_EQ_INT(RUN(&t, "mostrar", "inicio"), 1);
    CHECK_STR8(test_error_code(&t), S8("dado_invalido"));
    CHECK_EQ_INT(RUN(&t, "mostrar", "questoes", "--nota", "lp-crase"), 1);
    CHECK_EQ_INT(RUN(&t, "mostrar", "notas", "--nota", "nao-existe"), 5);
    CHECK_STR8(test_error_code(&t), S8("nao_encontrado"));
    CHECK_EQ_INT(RUN(&t, "mostrar", "materiais", "--materia", CRASE), 5);
    CHECK_EQ_INT(RUN(&t, "mostrar", "evolucao", "--texto", "linha\nquebrada"), 1);
    CHECK_EQ_INT(RUN(&t, "mostrar", "edital", "--etapa", "cartao"), 1);
    CHECK_EQ_INT(RUN(&t, "mostrar", "cronograma", "--dia", "30/11"), 2); // uso: a data
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Pedidos ----------------------------------------------------------------------------------

TEST(test_requests)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "pedidos");
    test_import_all(&t);
    Db *db = test_open_app(&t);
    Str8 error = {};
    i64 id = 0;
    Db_RequestNew request = {
        .file = S8("arquivos/editais/"
                   "0000000000000000000000000000000000000000000000000000000000000001.pdf"),
        .sha256 = S8("0000000000000000000000000000000000000000000000000000000000000001"),
        .original_name = S8("edital-novo.pdf"),
        .params = S8("{\"cargo\":\"Analista\",\"dias\":[1,2,3]}"),
    };
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 09:00:00"), &id, &error));
    db_close(db);
    CHECK_EQ_INT(RUN(&t, "pedidos"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].estado"), S8("recebido"));
    CHECK_EQ_INT(RUN(&t, "pedidos", "--estado", "concluido"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.pedidos_pendentes"), 1);
    const char *sid = str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) id));
    CHECK_EQ_INT(RUN(&t, "pedido", sid), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.nome_original"), S8("edital-novo.pdf"));
    CHECK_STR8(jq(arena, t.out, "$.dados.parametros.cargo"), S8("Analista"));
    Str8 dir = test_temp_dir(arena);
    CHECK(str8_starts_with(jq(arena, t.out, "$.dados.arquivo_absoluto"), dir));
    CHECK(str8_ends_with(jq(arena, t.out, "$.dados.arquivo_absoluto"), S8(".pdf")));
    // Concluir antes de assumir não vale (a passagem recebido → concluido não existe).
    CHECK_EQ_INT(RUN(&t, "pedido", "concluir", sid, "--edital", C), 1);
    CHECK_EQ_INT(RUN(&t, "pedido", "assumir", sid, "--mensagem", "lendo o PDF"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("em_andamento"));
    CHECK_EQ_INT(RUN(&t, "pedido", sid), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.mensagem"), S8("lendo o PDF"));
    CHECK_EQ_INT(RUN(&t, "pedido", "falhar", sid), 2); // falta --mensagem
    CHECK_EQ_INT(
        RUN(&t, "pedido", "falhar", sid, "--mensagem", "o PDF não tem o conteúdo programático"), 0);
    CHECK_EQ_INT(RUN(&t, "pedido", sid), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.estado"), S8("erro"));
    CHECK_EQ_INT(RUN(&t, "pedido", "assumir", sid), 0); // tenta de novo
    CHECK_EQ_INT(RUN(&t, "pedido", "concluir", sid, "--edital", "nao/existe"), 1);
    // Concluído com a entrega pela metade: a conferência dela vem junto, só para o agente ver
    // (test_conferir).
    CHECK_EQ_INT(RUN(&t, "pedido", "concluir", sid, "--edital", C, "--mensagem", "feito"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.conferencia.completo"), S8("0"));
    CHECK_EQ_INT(RUN(&t, "pedido", sid), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.estado"), S8("concluido"));
    CHECK_STR8(jq(arena, t.out, "$.dados.cargo"), S8(C));
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].origem"), S8("pedido"));
    CHECK_EQ_INT(RUN(&t, "pedido", "assumir", "999"), 5);
    CHECK_EQ_INT(RUN(&t, "pedido", "concluir", "999", "--edital", C), 5);
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0", "--dominio", "pedido"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 4);
    CHECK_STR8(jq(arena, t.out, "$.dados[1].ator"), S8("agente"));
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// Grava `text` em <pasta do teste>/<name> e devolve o caminho.
static const char *test_file(Arena *arena, const char *name, Str8 text)
{
    Str8 dir = test_temp_dir(arena);
    Str8 path = str8_fmt(arena, "%.*s/%s", (int) dir.len, (const char *) dir.data, name);
    Str8 error = {};
    CHECK(file_write_atomic(arena, path, text, &error));
    return str8_to_cstr(arena, path);
}

// Os códigos das pendências (ou dos avisos) no caminho `path` da última saída, em ordem, separados
// por vírgula.
static Str8 test_pending_codes(Test *t, const char *path)
{
    return jsql(
        t->arena,
        str8_to_cstr(t->arena, str8_fmt(t->arena,
                                        "SELECT group_concat(json_extract(value, '$.codigo'), ',') "
                                        "FROM json_each(?1, '%s')",
                                        path)),
        t->out);
}

// Um arquivo de observações com o plano de etapas `etapas` (o JSON da lista) e uma observação de
// chave `key`, escrito em <pasta do teste>/<name>.
static const char *test_stage_plan(Arena *arena, const char *name, const char *key, Str8 etapas)
{
    return test_file(
        arena, name,
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-observacoes\",\"versao\":1,\"etapa\":\"teoria\","
                 "\"etapas\":%.*s,\"lote\":{\"chave\":\"%s\",\"autor\":\"claude\","
                 "\"escrito_em\":\"2026-11-01 00:00:00\"},\"observacoes\":[{\"chave\":\"%s\","
                 "\"tipo\":\"situacao\",\"data\":\"2026-11-01\",\"texto\":\"O plano das etapas.\","
                 "\"base\":\"o edital e a rotina\"}]}",
                 (int) etapas.len, (const char *) etapas.data, key, key));
}

// O que falta no planejamento (conferir) e o pedido concluir, com as datas contadas do dia de hoje
// (o do banco) e a prova daqui a 4 dias: o edital sem nada; a análise do edital (o Edital, a ficha
// e o plano de etapas, primeiro com um buraco, depois inteiro), que conclui sem cronograma; a etapa
// montada pela metade, inteira e com um buraco; a preparação de um dia; e o pré-edital. A
// conferência só informa: o pedido conclui com ela no resultado.
TEST(test_conferir)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "conferir");
    Str8 day[5];
    for (u32 i = 0; i < ARRAY_COUNT(day); i++) {
        day[i] = jsql(arena, "SELECT date('now', 'localtime', ?1)", str8_fmt(arena, "+%u days", i));
    }
    CHECK_EQ_INT(RUN(&t, "conferir"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.completo"), S8("0"));
    CHECK_STR8(test_pending_codes(&t, "$.dados.pendencias"), S8("sem_edital"));

    // O edital: Raciocínio sem tópicos (a matéria inteira como um item só), sem a ficha nem o plano
    // de etapas. O cronograma que falta é aviso: ele é o pedido seguinte.
    const char *edital = test_file(
        arena, "edital-conferir.json",
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-edital\",\"versao\":1,\"edital\":{\"chave\":"
                 "\"conferir-2026\",\"orgao\":\"Órgão\",\"numero\":\"1/2026\",\"banca\":\"Banca\","
                 "\"publicado_em\":\"2026-01-02\",\"prova_em\":\"%.*s\",\"fonte\":\"e.pdf\"},"
                 "\"cargo\":{\"chave\":\"cargo\",\"nome\":\"Cargo\"},\"materias\":["
                 "{\"chave\":\"pt\",\"nome\":\"Português\",\"questoes\":10,\"valor_centesimos\":"
                 "100,\"itens\":[{\"chave\":\"crase\",\"nome\":\"Crase\"},{\"chave\":\"virgula\","
                 "\"nome\":\"Vírgula\"},{\"chave\":\"regencia\",\"nome\":\"Regência\"}]},"
                 "{\"chave\":\"rl\",\"nome\":\"Raciocínio\",\"questoes\":10,"
                 "\"valor_centesimos\":100}]}",
                 (int) day[4].len, (const char *) day[4].data));
    CHECK_EQ_INT(RUN(&t, "importar", edital), 0);
    CHECK_EQ_INT(RUN(&t, "conferir"), 0);
    CHECK_STR8(test_pending_codes(&t, "$.dados.pendencias"),
               S8("materia_sem_topicos,sem_ficha,sem_plano_de_etapas"));
    CHECK_STR8(test_pending_codes(&t, "$.dados.avisos"), S8("sem_cronograma,sem_nota_minima"));
    CHECK_STR8(jq(arena, t.out, "$.dados.cronograma.ate"), day[3]); // a véspera da prova
    CHECK_STR8(jq(arena, t.out, "$.dados.cronograma.dias_sem_plano"), S8("0"));

    // A análise do edital: o edital dividido, com a nota mínima, a ficha e o plano de etapas com
    // um dia sem etapa entre a teoria e a revisão final.
    const char *divided = test_file(
        arena, "edital-conferir-2.json",
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-edital\",\"versao\":1,\"edital\":{\"chave\":"
                 "\"conferir-2026\",\"orgao\":\"Órgão\",\"numero\":\"1/2026\",\"banca\":\"Banca\","
                 "\"publicado_em\":\"2026-01-02\",\"prova_em\":\"%.*s\",\"fonte\":\"e.pdf\"},"
                 "\"cargo\":{\"chave\":\"cargo\",\"nome\":\"Cargo\",\"nota_minima_centesimos\":"
                 "1000},\"materias\":["
                 "{\"chave\":\"pt\",\"nome\":\"Português\",\"questoes\":10,\"valor_centesimos\":"
                 "100,\"itens\":[{\"chave\":\"crase\",\"nome\":\"Crase\"},{\"chave\":\"virgula\","
                 "\"nome\":\"Vírgula\"},{\"chave\":\"regencia\",\"nome\":\"Regência\"}]},"
                 "{\"chave\":\"rl\",\"nome\":\"Raciocínio\",\"questoes\":10,"
                 "\"valor_centesimos\":100,\"itens\":[{\"chave\":\"logica\",\"nome\":"
                 "\"Lógica\"}]}]}",
                 (int) day[4].len, (const char *) day[4].data));
    const char *sheet = test_file(
        arena, "ficha-conferir.json",
        S8("{\"formato\":\"concurseiro-ficha\",\"versao\":1,\"cargo\":\"conferir-2026/cargo\","
           "\"autor\":\"claude\",\"colunas\":[{\"titulo\":\"Dados\",\"linhas\":[{\"rotulo\":"
           "\"Cargo\",\"valor\":\"Cargo\"}]}]}"));
    const char *gap = test_stage_plan(
        arena, "etapas-buraco.json", "etapas-buraco",
        str8_fmt(arena,
                 "[{\"etapa\":\"teoria\",\"inicio\":\"%.*s\",\"fim\":\"%.*s\"},"
                 "{\"etapa\":\"reta-final\",\"inicio\":\"%.*s\",\"fim\":\"%.*s\"}]",
                 (int) day[0].len, (const char *) day[0].data, (int) day[1].len,
                 (const char *) day[1].data, (int) day[3].len, (const char *) day[3].data,
                 (int) day[3].len, (const char *) day[3].data));
    CHECK_EQ_INT(RUN(&t, "importar", divided, sheet, gap), 0);
    Db *db = test_open_app(&t);
    Str8 error = {};
    i64 id = 0;
    Db_RequestNew request = {
        .file = S8("arquivos/editais/"
                   "0000000000000000000000000000000000000000000000000000000000000002.pdf"),
        .sha256 = S8("0000000000000000000000000000000000000000000000000000000000000002"),
        .original_name = S8("edital.pdf"),
        .params = S8("{\"cargo\":\"Cargo\"}"),
    };
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 09:00:00"), &id, &error));
    db_close(db);
    const char *sid = str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) id));
    CHECK_EQ_INT(RUN(&t, "pedido", "assumir", sid), 0);
    CHECK_EQ_INT(RUN(&t, "conferir", "--pedido", sid), 0);
    CHECK_STR8(test_pending_codes(&t, "$.dados.pendencias"), S8("plano_de_etapas_com_buraco"));
    CHECK_STR8(test_pending_codes(&t, "$.dados.avisos"),
               S8("sem_cronograma,materia_com_poucos_topicos"));
    CHECK_STR8(jq(arena, t.out, "$.dados.etapa_atual.etapa"), S8("teoria"));
    // O plano de etapas inteiro: a teoria até amanhã e a revisão até a véspera. A análise do edital
    // está completa sem cronograma, e o pedido conclui com a conferência no resultado.
    const char *whole = test_stage_plan(
        arena, "etapas-inteiro.json", "etapas-inteiro",
        str8_fmt(arena,
                 "[{\"etapa\":\"teoria\",\"inicio\":\"%.*s\",\"fim\":\"%.*s\"},"
                 "{\"etapa\":\"revisao\",\"inicio\":\"%.*s\",\"fim\":\"%.*s\"}]",
                 (int) day[0].len, (const char *) day[0].data, (int) day[1].len,
                 (const char *) day[1].data, (int) day[2].len, (const char *) day[2].data,
                 (int) day[3].len, (const char *) day[3].data));
    CHECK_EQ_INT(RUN(&t, "importar", whole), 0);
    CHECK_EQ_INT(RUN(&t, "conferir", "--pedido", sid), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.completo"), S8("1"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.plano_etapas[1].dias"), 2);
    CHECK_EQ_INT(RUN(&t, "evolucao", "--secao", "plano_etapas"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.plano_etapas[0].etapa"), S8("teoria"));
    CHECK_EQ_INT(RUN(&t, "pedido", "concluir", sid, "--edital", "conferir-2026/cargo"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.conferencia.completo"), S8("1"));
    CHECK_EQ_INT(RUN(&t, "pedido", sid), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.cargo"), S8("conferir-2026/cargo"));
    CHECK_EQ_INT(RUN(&t, "editais"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].origem"), S8("pedido"));
    // Um plano de etapas fora de ordem, ou com uma etapa que acaba antes de começar, é recusado.
    const char *backwards = test_stage_plan(
        arena, "etapas-ao-contrario.json", "etapas-ao-contrario",
        str8_fmt(arena,
                 "[{\"etapa\":\"revisao\",\"inicio\":\"%.*s\",\"fim\":\"%.*s\"},"
                 "{\"etapa\":\"teoria\",\"inicio\":\"%.*s\",\"fim\":\"%.*s\"}]",
                 (int) day[0].len, (const char *) day[0].data, (int) day[1].len,
                 (const char *) day[1].data, (int) day[3].len, (const char *) day[3].data,
                 (int) day[2].len, (const char *) day[2].data));
    CHECK_EQ_INT(RUN(&t, "validar", backwards), 1);
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[0].caminho"), S8("etapas[1].fim"));
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[1].caminho"), S8("etapas[1]"));

    // Montar a etapa: o cronograma só de hoje deixa a teoria pela metade (ela vai até amanhã); com
    // amanhã, a etapa está inteira, e a revisão é o pedido seguinte. Um dia pulado dentro do que
    // foi montado é buraco.
    const char *today_only = test_file(
        arena, "plano-hoje.json",
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":"
                 "\"conferir\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-01 00:00:00\"},"
                 "\"dias\":[{\"data\":\"%.*s\",\"blocos\":[{\"chave\":\"b1\",\"tipo\":\"teoria\","
                 "\"titulo\":\"Crase\",\"minutos\":60,\"edital\":[\"conferir-2026/cargo/pt/"
                 "crase\"]}]}]}",
                 (int) day[0].len, (const char *) day[0].data));
    CHECK_EQ_INT(RUN(&t, "importar", today_only), 0);
    CHECK_EQ_INT(RUN(&t, "conferir"), 0);
    CHECK_STR8(test_pending_codes(&t, "$.dados.pendencias"), S8("etapa_incompleta"));
    CHECK_STR8(test_pending_codes(&t, "$.dados.avisos"),
               S8("materia_com_poucos_topicos,topicos_fora_do_plano"));
    const char *tomorrow = test_file(
        arena, "plano-amanha.json",
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":"
                 "\"conferir\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-01 00:00:00\"},"
                 "\"dias\":[{\"data\":\"%.*s\",\"blocos\":[{\"chave\":\"b2\",\"tipo\":\"teoria\","
                 "\"titulo\":\"Vírgula e regência\",\"minutos\":60,\"edital\":["
                 "\"conferir-2026/cargo/pt/virgula\",\"conferir-2026/cargo/pt/regencia\"]}]}]}",
                 (int) day[1].len, (const char *) day[1].data));
    CHECK_EQ_INT(RUN(&t, "importar", tomorrow), 0);
    CHECK_EQ_INT(RUN(&t, "conferir"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.completo"), S8("1"));
    CHECK_STR8(jq(arena, t.out, "$.dados.cronograma.planejado_ate"), day[1]);
    const char *skip = test_file(
        arena, "plano-pula.json",
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":"
                 "\"conferir\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-01 00:00:00\"},"
                 "\"dias\":[{\"data\":\"%.*s\",\"blocos\":[{\"chave\":\"b3\",\"tipo\":\"teoria\","
                 "\"titulo\":\"Lógica\",\"minutos\":60,\"edital\":[\"conferir-2026/cargo/rl/"
                 "logica\"]}]}]}",
                 (int) day[3].len, (const char *) day[3].data));
    CHECK_EQ_INT(RUN(&t, "importar", skip), 0);
    CHECK_EQ_INT(RUN(&t, "conferir"), 0);
    CHECK_STR8(test_pending_codes(&t, "$.dados.pendencias"), S8("dias_sem_plano"));
    CHECK_STR8(jq(arena, t.out, "$.dados.cronograma.primeiros_sem_plano[0]"), day[2]);

    // A preparação de um dia: o bloco de teoria de hoje ainda sem os materiais e a bateria.
    CHECK_EQ_INT(RUN(&t, "conferir", "--dia", str8_to_cstr(arena, day[0])), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.pendencias[0].codigo"), S8("bloco_aguarda"));
    CHECK(ag_find(jq(arena, t.out, "$.dados.pendencias[0].mensagem"),
                  S8("aguarda: os materiais e a bateria de questões")) != UINT64_MAX);
    CHECK_EQ_INT(RUN(&t, "conferir", "--dia", str8_to_cstr(arena, day[0]), "--pedido", sid), 2);

    // O pré-edital com a prova longe: a janela para em hoje + 167 dias, sem a ficha nem o plano de
    // etapas ainda, e sem o aviso da nota mínima (o edital ainda não saiu).
    Str8 far = jsql(arena, "SELECT date('now', 'localtime', ?1)", S8("+400 days"));
    const char *pre = test_file(
        arena, "edital-pre.json",
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-edital\",\"versao\":1,\"edital\":{\"chave\":"
                 "\"pre-2027\",\"orgao\":\"Órgão\",\"numero\":\"previsto\",\"banca\":\"Banca\","
                 "\"publicado_em\":\"2026-01-02\",\"prova_em\":\"%.*s\",\"fonte\":\"e.pdf\"},"
                 "\"cargo\":{\"chave\":\"cargo\",\"nome\":\"Cargo\"},\"materias\":["
                 "{\"chave\":\"pt\",\"nome\":\"Português\",\"questoes\":10,\"valor_centesimos\":"
                 "100,\"itens\":[{\"chave\":\"crase\",\"nome\":\"Crase\"}]}]}",
                 (int) far.len, (const char *) far.data));
    CHECK_EQ_INT(RUN(&t, "importar", pre), 0);
    db = test_open_app(&t);
    request = (Db_RequestNew) {.kind = DB_REQUEST_PRE_EDITAL,
                               .params = S8("{\"objetivo\":\"Cargo\",\"previsao_prova\":null}")};
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 09:00:00"), &id, &error));
    db_close(db);
    sid = str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) id));
    CHECK_EQ_INT(RUN(&t, "conferir", "--pedido", sid, "--edital", "pre-2027/cargo"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.cronograma.tipo"), S8("plano_pre_edital"));
    CHECK_STR8(jq(arena, t.out, "$.dados.cronograma.ate"),
               jsql(arena, "SELECT date('now', 'localtime', ?1)", S8("+167 days")));
    CHECK_STR8(test_pending_codes(&t, "$.dados.pendencias"), S8("sem_ficha,sem_plano_de_etapas"));
    CHECK_STR8(test_pending_codes(&t, "$.dados.avisos"),
               S8("sem_cronograma,materia_com_poucos_topicos"));
    CHECK_EQ_INT(RUN(&t, "conferir", "--pedido", "x"), 2); // uso: o número
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- Cronograma por dia e por bloco, objetivos ---------------------------------------------

static const char TEST_PLANO[] =
    "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":\"agente-teste\","
    "\"autor\":\"claude\",\"escrito_em\":\"2026-11-01 00:00:00\"},\"dias\":["
    "{\"data\":\"2999-12-28\",\"titulo\":\"Um\",\"blocos\":["
    "{\"chave\":\"b1\",\"tipo\":\"teoria\",\"titulo\":\"Crase\",\"minutos\":30,\"principal\":true,"
    "\"edital\":[\"" CRASE
    "\"],\"tarefas\":[{\"chave\":\"conversar\",\"texto\":\"Conversar com o dono\","
    "\"conclui\":\"agente\",\"acao\":\"Começar a conversa\",\"pedido\":\"Pergunte ao dono o que "
    "ficou difícil.\\nAnote na memória.\"},{\"chave\":\"questoes\",\"texto\":\"Questões\","
    "\"meta\":10,"
    "\"unidade\":\"questoes\"}]},"
    "{\"chave\":\"b2\",\"tipo\":\"revisao\",\"titulo\":\"Revisar\",\"minutos\":20,\"edital\":["
    "\"" CRASE "\"]}]},"
    "{\"data\":\"2999-12-29\",\"titulo\":\"Dois\",\"blocos\":["
    "{\"chave\":\"b3\",\"tipo\":\"teoria\",\"titulo\":\"Regência\",\"minutos\":25,"
    "\"edital\":[\"" LP "/concordancia-regencia-crase/regencia/verbal\"]}]}]}";

TEST(test_schedule)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "plano");
    test_import_all(&t);
    // dia definir: o arquivo pelo stdin; só aceita o formato de cronograma.
    t.io.stdin_text = S8("{\"formato\":\"concurseiro-notas\",\"versao\":1}");
    CHECK_EQ_INT(RUN(&t, "dia", "definir", "-"), 1);
    t.io.stdin_text = str8_cstr(TEST_PLANO);
    CHECK_EQ_INT(RUN(&t, "dia", "definir", "-"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.novos.n"), 2);
    CHECK_EQ_INT(RUN(&t, "cronograma", "--de", "2999-12-01"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 2);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].data"), S8("2999-12-28"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados[0].lista')", t.out), S8("2"));
    // O tempo de cada dia do cronograma é o tempo de estudo (v_tempo_estudo), o mesmo do `dia`, e
    // não o cronômetro que saiu em 21/11: o vídeo de crase (35:59) estudado no dia.
    Str8 error = {};
    Db *db = test_open_app(&t);
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2999-12-28 10:00:00"),
                                  &error));
    db_close(db);
    CHECK_EQ_INT(RUN(&t, "cronograma", "--de", "2999-12-28", "--ate", "2999-12-28"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].tempo_estudado_segundos"), 2159);
    CHECK_STR8(jsql(arena, "SELECT json_type(?1, '$.dados[0].minutos_foco') IS NULL", t.out),
               S8("1"));
    CHECK_EQ_INT(RUN(&t, "dia", "2999-12-28"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.tempo_estudado_segundos"), 2159);
    CHECK_STR8(jq(arena, t.out, "$.dados.titulo"), S8("Um"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"), S8("b1"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista[0].topicos')", t.out),
               S8("1"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista[0].objetivos')", t.out),
               S8("2"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].objetivos[0].conclui"), S8("agente"));
    // O pedido sob medida e o nome do botão (migração 57); o objetivo do dono sem os dois.
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].objetivos[0].acao"), S8("Começar a conversa"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].objetivos[0].pedido"),
               S8("Pergunte ao dono o que ficou difícil.\nAnote na memória."));
    CHECK_STR8(jsql(arena, "SELECT json_type(?1, '$.dados.lista[0].objetivos[1].pedido')", t.out),
               S8("null"));
    // objetivo concluir: só os do agente; a nota fica.
    CHECK_EQ_INT(RUN(&t, "objetivo", "concluir", "--data", "2999-12-28", "--bloco", "b1",
                     "--tarefa", "conversar", "--nota", "combinado"),
                 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2999-12-28"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].objetivos[0].nota"), S8("combinado"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].objetivos[0].por"), S8("agente"));
    CHECK_EQ_INT(RUN(&t, "objetivo", "concluir", "--data", "2999-12-28", "--bloco", "b1",
                     "--tarefa", "questoes"),
                 1); // é do dono
    CHECK_EQ_INT(RUN(&t, "objetivo", "concluir", "--data", "2999-12-28", "--bloco", "b1"),
                 2); // falta --tarefa
    // bloco mover: para outro dia, na primeira posição.
    CHECK_EQ_INT(RUN(&t, "bloco", "mover", "--data", "2999-12-28", "--bloco", "b2", "--para",
                     "2999-12-29", "--posicao", "1"),
                 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2999-12-29"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"), S8("b2"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[1].bloco"), S8("b3"));
    CHECK_EQ_INT(RUN(&t, "dia", "2999-12-28"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista')", t.out), S8("1"));
    // O dia que perdeu o bloco foi reimportado pelo arquivo dele: o pedido do b1 ficou.
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].objetivos[0].pedido"),
               S8("Pergunte ao dono o que ficou difícil.\nAnote na memória."));
    // Reordenar no mesmo dia.
    CHECK_EQ_INT(RUN(&t, "bloco", "mover", "--data", "2999-12-29", "--bloco", "b3", "--para",
                     "2999-12-29", "--posicao", "1"),
                 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2999-12-29"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"), S8("b3"));
    // Blocos e dias que não existem.
    CHECK_EQ_INT(
        RUN(&t, "bloco", "mover", "--data", "2999-12-28", "--bloco", "zzz", "--para", "2999-12-29"),
        5);
    CHECK_EQ_INT(
        RUN(&t, "bloco", "mover", "--data", "2999-12-28", "--bloco", "b1", "--para", "2999-12-30"),
        5);
    CHECK_EQ_INT(RUN(&t, "bloco", "remover", "--data", "2999-01-01", "--bloco", "b1"), 5);
    // O passado é registro: o dia que já passou não muda.
    // bloco remover (destrutiva): o dia perde o bloco.
    CHECK_EQ_INT(RUN(&t, "bloco", "remover", "--data", "2999-12-29", "--bloco", "b2"), 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2999-12-29"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista')", t.out), S8("1"));
    CHECK_EQ_INT(RUN(&t, "mudancas", "--desde", "0", "--dominio", "cronograma"), 0);
    CHECK(jq_int(arena, t.out, "$.total") >= 4);
    CHECK_EQ_INT(RUN(&t, "resumo"), 0);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// dia antecipar: o dia seguinte vem para o fim de hoje (NOW é 22/11), sem horário e sem disputar o
// principal; o dia antecipado fica sem plano, e o bloco com progresso fica nele.
static const char TEST_ANTECIPAR[] =
    "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":\"antecipar\","
    "\"autor\":\"claude\",\"escrito_em\":\"2026-11-01 00:00:00\"},\"dias\":["
    "{\"data\":\"2026-11-22\",\"blocos\":[{\"chave\":\"h1\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Crase\",\"inicio\":\"19:00\",\"minutos\":30,\"principal\":true,\"edital\":[\"" CRASE
    "\"]}]},"
    "{\"data\":\"2026-11-23\",\"blocos\":[{\"chave\":\"a1\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Revisar\",\"inicio\":\"19:00\",\"minutos\":20,\"principal\":true,\"edital\":[\"" CRASE
    "\"]},"
    "{\"chave\":\"a2\",\"tipo\":\"revisao\",\"titulo\":\"De novo\",\"inicio\":\"19:30\","
    "\"minutos\":15,\"edital\":[\"" CRASE "\"]}]},"
    "{\"data\":\"2026-11-24\",\"blocos\":[{\"chave\":\"h1\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Outra\",\"minutos\":20,\"edital\":[\"" CRASE "\"]},{\"chave\":\"c2\",\"tipo\":\"teoria\","
    "\"titulo\":\"Feito\",\"minutos\":20,\"edital\":[\"" CRASE "\"]}]},"
    "{\"data\":\"2026-11-25\",\"blocos\":[]}]}";

TEST(test_antecipar)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "antecipar");
    test_import_all(&t);
    t.io.stdin_text = str8_cstr(TEST_ANTECIPAR);
    CHECK_EQ_INT(RUN(&t, "dia", "definir", "-"), 0);
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-23"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.feito"), S8("dia antecipado"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-22"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista')", t.out), S8("3"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[1].bloco"), S8("a1"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[2].bloco"), S8("a2"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[1].inicio"), S8(""));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.lista[0].principal"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.lista[1].principal"), 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-23"), 5); // sem plano: o agente replaneja dali em diante
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-23"), 5);
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-22"), 1); // hoje não se antecipa
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-25"), 1); // folga
    // A chave que hoje já tem chega com um sufixo: o h1 de amanhã vira h1-2.
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-24"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.renomeados[0].chave"), S8("h1-2"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.renomeados[0].era"), S8("h1"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-22"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[3].bloco"), S8("h1-2"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[4].bloco"), S8("c2"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-24"), 5);
    // O bloco com progresso fica no dia dele; os outros vêm.
    t.io.stdin_text =
        S8("{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{"
           "\"chave\":\"mais\",\"autor\":\"claude\",\"escrito_em\":"
           "\"2026-11-22 10:00:00\"},\"dias\":[{\"data\":\"2026-11-24\",\"blocos\":["
           "{\"chave\":\"c2\",\"tipo\":\"teoria\",\"titulo\":\"Feito\",\"minutos\":20,"
           "\"edital\":[\"" CRASE "\"]},{\"chave\":\"c3\",\"tipo\":\"teoria\",\"titulo\":"
           "\"Vem\",\"minutos\":20,\"edital\":[\"" CRASE "\"]}]}]}");
    CHECK_EQ_INT(RUN(&t, "dia", "definir", "-"), 0);
    CHECK_EQ_INT(RUN(&t, "bloco", "concluir", "--data", "2026-11-24", "--bloco", "c2"), 0);
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-24"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.renomeados"), S8("[]"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-24"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista')", t.out), S8("1"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"), S8("c2"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-22"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[5].bloco"), S8("c3"));
    CHECK_EQ_INT(RUN(&t, "dia", "antecipar", "--data", "2026-11-24"), 1); // só o feito ficou
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// cronograma deslocar, cronograma realocar e o bloco mover de um atrasado (agente_realocar.c). O
// plano é gravado com o relógio em 18/11, e de 18 a 21/11 vira passado em NOW (22/11): o estudo de
// crase de 18/11 foi feito; 19 e 20/11 ficaram atrasados; 21/11 é folga; 23/11 tem o simulado.
static const char TEST_REALOCAR[] =
    "{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":\"realocar\","
    "\"autor\":\"claude\",\"escrito_em\":\"2026-11-18 08:00:00\"},\"dias\":["
    "{\"data\":\"2026-11-18\",\"blocos\":[{\"chave\":\"b18\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Crase\",\"minutos\":60,\"edital\":[\"" CRASE "\"]}]},"
    "{\"data\":\"2026-11-19\",\"blocos\":[{\"chave\":\"t19\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Tipologia\",\"minutos\":90,\"edital\":[\"" TIPOLOGIA "\"]},{\"chave\":\"r19\",\"tipo\":"
    "\"revisao\",\"titulo\":\"Revisar crase\",\"minutos\":15,\"edital\":[\"" CRASE "\"]}]},"
    "{\"data\":\"2026-11-20\",\"blocos\":[{\"chave\":\"t20\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Figuras\",\"minutos\":80,\"edital\":[\"" FIGURAS "\"]},{\"chave\":\"q20\",\"tipo\":"
    "\"questoes\",\"titulo\":\"Questões de figuras\",\"minutos\":30,\"edital\":[\"" FIGURAS "\"]},"
    "{\"chave\":\"x20\",\"tipo\":\"outro\",\"titulo\":\"Conversa\",\"minutos\":15}]},"
    "{\"data\":\"2026-11-21\",\"blocos\":[]},"
    "{\"data\":\"2026-11-22\",\"titulo\":\"Domingo\",\"blocos\":[{\"chave\":\"rv\",\"tipo\":"
    "\"revisao\",\"titulo\":\"Revisar tipologia\",\"minutos\":15,\"edital\":[\"" TIPOLOGIA "\"]},"
    "{\"chave\":\"t22\",\"tipo\":\"teoria\",\"titulo\":\"Crase de novo\",\"minutos\":60,"
    "\"edital\":[\"" CRASE "\"]}]},"
    "{\"data\":\"2026-11-23\",\"blocos\":[{\"chave\":\"sim\",\"tipo\":\"simulado\",\"titulo\":"
    "\"Simulado\",\"minutos\":180}]},"
    "{\"data\":\"2026-11-24\",\"blocos\":[{\"chave\":\"o24\",\"tipo\":\"outro\",\"titulo\":"
    "\"Análise\",\"minutos\":15},{\"chave\":\"t24\",\"tipo\":\"teoria\",\"titulo\":\"Figuras 2\","
    "\"minutos\":60,\"edital\":[\"" FIGURAS "\"]}]},"
    "{\"data\":\"2026-11-25\",\"blocos\":[{\"chave\":\"t25\",\"tipo\":\"teoria\",\"titulo\":"
    "\"Tipologia 2\",\"minutos\":60,\"edital\":[\"" TIPOLOGIA "\"]}]}]}";

TEST(test_realocar)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "realocar");
    test_import_all(&t);
    t.io.now = "2026-11-18 08:00:00";
    t.io.stdin_text = str8_cstr(TEST_REALOCAR);
    CHECK_EQ_INT(RUN(&t, "dia", "definir", "-"), 0);
    CHECK_EQ_INT(RUN(&t, "bloco", "concluir", "--data", "2026-11-18", "--bloco", "b18"), 0);
    t.io.now = nullptr;
    // O ensaio mostra e não grava: a fila de 19/11 em diante recomeça em 22/11. O simulado de 23/11
    // fica (o padrão de --manter), e 20/11 vai para 24/11; a fila termina em dois dias novos.
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-19", "--para", "2026-11-22",
                     "--simular"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.gravado"), S8("0"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.mapa[0].de"), S8("2026-11-19"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.mapa[0].para"), S8("2026-11-22"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.mapa[1].para"), S8("2026-11-24"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.mantidos[0]"), S8("2026-11-23/sim"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.relatorio.novos"),
               S8("[\"2026-11-26\",\"2026-11-27\"]"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-22"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"), S8("rv"));
    // --manter nada: tudo anda, até o simulado.
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-22", "--para", "2026-11-23",
                     "--manter", "nada", "--simular"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.mapa[1].de"), S8("2026-11-23"));
    // Gravado: os atrasados ficam como registro, e os blocos novos de 22/11 os retomam. A conversa
    // de 20/11 (outro) é segurada pelo padrão e continua atrasada; a revisão de crase (r19) fica a
    // 4 dias do estudo feito em 18/11.
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-19", "--para", "2026-11-22",
                     "--nota", "Dias perdidos"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.gravado"), S8("1"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.feito"), S8("fila deslocada"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.relatorio.atrasados.blocos"), 1);
    CHECK_STR8(jq(arena, t.out, "$.resultado.relatorio.atrasados.lista[0]"), S8("2026-11-20/x20"));
    CHECK_STR8(jsql(arena,
                    "SELECT count(*) FROM json_each(?1, '$.resultado.relatorio.avisos') "
                    "WHERE value ->> '$.tipo' = 'revisao_longe' AND value ->> '$.data' = "
                    "'2026-11-18'",
                    t.out),
               S8("1"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-19"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].situacao"), S8("replanejado"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].destino"), S8("2026-11-22/t19"));
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT json FROM v_crono_dia_json WHERE data = '2026-11-22'"), 0);
    Str8 day = jq(arena, t.out, "$.dados.linhas[0][0]");
    CHECK_STR8(jq(arena, day, "$.blocos[0].chave"), S8("t19"));
    CHECK_STR8(jq(arena, day, "$.blocos[0].origem[0]"), S8("2026-11-19/t19"));
    CHECK_STR8(jq(arena, day, "$.titulo"), S8("Domingo")); // o título fica com a data
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-24"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"),
               S8("o24")); // a data certa fica, na frente
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[1].bloco"), S8("t20"));
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT nota FROM crono_plano ORDER BY id DESC LIMIT 1"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.linhas[0][0]"), S8("Dias perdidos"));
    // bloco mover de um atrasado: retomado no destino, na posição pedida; o feito não se retoma.
    CHECK_EQ_INT(RUN(&t, "bloco", "mover", "--data", "2026-11-20", "--bloco", "x20", "--para",
                     "2026-11-23", "--posicao", "1"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.feito"), S8("bloco retomado"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.relatorio.atrasados.blocos"), 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-23"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].bloco"), S8("x20"));
    CHECK_EQ_INT(
        RUN(&t, "bloco", "mover", "--data", "2026-11-18", "--bloco", "b18", "--para", "2026-11-23"),
        1);
    // cronograma realocar: dois estudos juntos num bloco só; o dia que fica vazio vira folga.
    Str8 juntar = S8("{\"nota\":\"Juntar\",\"dias\":[{\"data\":\"2026-11-26\",\"blocos\":["
                     "{\"juntar\":[\"2026-11-26/t24\",\"2026-11-27/t25\"],\"titulo\":"
                     "\"Figuras e tipologia\"}]}]}");
    t.io.stdin_text = juntar;
    CHECK_EQ_INT(RUN(&t, "cronograma", "realocar", "-", "--simular"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.gravado"), S8("0"));
    t.io.stdin_text = juntar;
    CHECK_EQ_INT(RUN(&t, "cronograma", "realocar", "-"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.feito"), S8("plano realocado"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.relatorio.vagos[0]"), S8("2026-11-27"));
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-26"), 0);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista')", t.out), S8("1"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.lista[0].minutos"), 120);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].titulo"), S8("Figuras e tipologia"));
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.lista[0].topicos')", t.out),
               S8("2"));
    // A chave que o dia já tem ganha um sufixo; o bloco novo entra como veio.
    t.io.stdin_text = S8("{\"dias\":[{\"data\":\"2026-11-25\",\"blocos\":[\"2026-11-25/rv\","
                         "\"2026-11-25/t22\",{\"chave\":\"rv\",\"tipo\":\"revisao\",\"titulo\":"
                         "\"Outra revisão\",\"minutos\":10,\"edital\":[\"" CRASE "\"]}]}]}");
    CHECK_EQ_INT(RUN(&t, "cronograma", "realocar", "-"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.relatorio.renomeados[0].chave"), S8("rv-2"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.relatorio.renomeados[0].de"), S8("novo"));
    // As recusas, todas de uma vez: a referência repetida, o bloco feito, os blocos que ficariam
    // sem lugar e o dia que passou.
    t.io.stdin_text = S8("{\"dias\":[{\"data\":\"2026-11-25\",\"blocos\":[\"2026-11-25/rv\","
                         "\"2026-11-25/rv\",\"2026-11-18/b18\"]},{\"data\":\"2026-11-20\","
                         "\"blocos\":[]}]}");
    CHECK_EQ_INT(RUN(&t, "cronograma", "realocar", "-"), 1);
    CHECK_STR8(jsql(arena,
                    "SELECT group_concat(value ->> '$.codigo', ',') "
                    "FROM json_each(?1, '$.erro.falhas')",
                    t.out),
               S8("regra,regra,regra,regra,passado"));
    // Puxar a fila: o dia sem plano recebe o seguinte, e o que sobra vira folga.
    t.io.stdin_text = S8("{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{"
                         "\"chave\":\"buraco\",\"autor\":\"claude\",\"escrito_em\":\"" NOW
                         "\"},\"dias\":[{\"data\":\"2026-11-25\",\"apagar\":true}]}");
    CHECK_EQ_INT(RUN(&t, "dia", "definir", "-"), 0);
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-26", "--para", "2026-11-25"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.mapa[0].para"), S8("2026-11-25"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.relatorio.vagos[0]"), S8("2026-11-26"));
    // Sem um dia livre nada muda; o destino que passou e o --manter errado são recusados.
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-25", "--para", "2026-11-24",
                     "--simular"),
                 1);
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-19", "--para", "2026-11-20"),
                 1);
    CHECK_EQ_INT(RUN(&t, "cronograma", "deslocar", "--de", "2026-11-22", "--para", "2026-11-23",
                     "--manter", "simulado,xyz"),
                 1);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// ---- verificar e copia -------------------------------------------------------------------------

TEST(test_maintenance)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "manutencao");
    test_import_all(&t);
    CHECK_EQ_INT(RUN(&t, "verificar"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.integridade"), S8("ok"));
    CHECK_EQ_INT(RUN(&t, "copia"), 0);
    Str8 path = jq(arena, t.out, "$.resultado.caminho");
    CHECK(path.len > 0);
    CHECK(ag_find(path, S8("/backup/")) != UINT64_MAX);
    Str8 data = {};
    Str8 error = {};
    CHECK(file_read_all(arena, path, MB(64), &data, &error));
    CHECK(data.len > 4096 && str8_starts_with(data, S8("SQLite format 3")));
    // Duas cópias no mesmo segundo: a segunda diz que o destino existe (nada de "erro do SQLite"),
    // não toca a primeira e não deixa o .tmp.
    Str8 again = {};
    if (RUN(&t, "copia") != 0) {
        CHECK(ag_find(t.out, S8("já existe")) != UINT64_MAX);
        CHECK(ag_find(t.out, S8("SQLite")) == UINT64_MAX);
    }
    FileInfo leftover = {};
    CHECK(file_info(arena, str8_fmt(arena, "%.*s.tmp", (int) path.len, (const char *) path.data),
                    &leftover, &error));
    CHECK(leftover.kind == FILE_KIND_MISSING);
    CHECK(file_read_all(arena, path, MB(64), &again, &error));
    CHECK_STR8(again, data);
    // A cópia manual não é tocada pelo rodízio das automáticas, e a próxima também chega.
    CHECK_EQ_INT(RUN(&t, "estado"), 0);
    // O conjunto (--tudo): o banco, o brain e os arquivos numa pasta, com a forma da pasta de
    // dados.
    Str8 dir = test_temp_dir(arena);
    Str8 memory = str8_fmt(arena, "%.*s/brain/memoria", (int) dir.len, (const char *) dir.data);
    Str8 pdfs = str8_fmt(arena, "%.*s/arquivos/editais", (int) dir.len, (const char *) dir.data);
    CHECK(file_make_dirs(arena, memory, &error) && file_make_dirs(arena, pdfs, &error));
    CHECK(file_write_atomic(
        arena, str8_fmt(arena, "%.*s/estudante.md", (int) memory.len, (const char *) memory.data),
        S8("# Estudante\n"), &error));
    CHECK(file_write_atomic(
        arena, str8_fmt(arena, "%.*s/abc.pdf", (int) pdfs.len, (const char *) pdfs.data),
        S8("%PDF-1.7 edital"), &error));
    CHECK_EQ_INT(RUN(&t, "copia", "--tudo"), 0);
    Str8 set = jq(arena, t.out, "$.resultado.caminho");
    CHECK(ag_find(set, S8("-conjunto-")) != UINT64_MAX);
    CHECK_STR8(jq(arena, t.out, "$.resultado.arquivos_copiados"), S8("2"));
    Str8 copied = {};
    CHECK(file_read_all(
        arena,
        str8_fmt(arena, "%.*s/brain/memoria/estudante.md", (int) set.len, (const char *) set.data),
        KB(4), &copied, &error));
    CHECK_STR8(copied, S8("# Estudante\n"));
    CHECK(file_read_all(
        arena,
        str8_fmt(arena, "%.*s/arquivos/editais/abc.pdf", (int) set.len, (const char *) set.data),
        KB(4), &copied, &error));
    CHECK_STR8(copied, S8("%PDF-1.7 edital"));
    CHECK(file_read_all(arena, jq(arena, t.out, "$.resultado.banco"), MB(64), &copied, &error));
    CHECK(str8_starts_with(copied, S8("SQLite format 3")));
    // Um "arquivos" que não é pasta derruba a cópia: o conjunto incompleto nunca sai como
    // restaurável (antes, a pasta era pulada e a cópia dizia ok). O conjunto de antes sai (o
    // relógio dos testes é fixo, e a cópia não sobrescreve).
    test_remove_tree(arena, set);
    test_remove_tree(arena,
                     str8_fmt(arena, "%.*s/arquivos", (int) dir.len, (const char *) dir.data));
    CHECK(file_write_atomic(
        arena, str8_fmt(arena, "%.*s/arquivos", (int) dir.len, (const char *) dir.data),
        S8("não sou pasta"), &error));
    CHECK_EQ_INT(RUN(&t, "copia", "--tudo"), 6);
    CHECK(ag_find(t.out, S8("não é uma pasta")) != UINT64_MAX);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// A falha do banco vira o código de saída por uma regra só (ag_failure_code): o conflito com a
// revisão informada é 4 também quando o dono grava entre a conferência e a trava da escrita (a
// importação e o dia definir o diziam 6 e 1: a rodada 10 do Codex).
TEST(test_failure_codes)
{
    Arena *arena = arena_create(MB(8));
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        Ag_Ctx ctx = {.db = db};
        struct {
            Db_Failure failure;
            Ag_Code code;
        } cases[] = {
            {DB_FAILURE_CONFLICT, AG_CONFLITO},
            {DB_FAILURE_BUSY, AG_OCUPADO},
            {DB_FAILURE_DATABASE, AG_BANCO},
            {DB_FAILURE_DATA, AG_DADO_INVALIDO},
        };
        for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
            db->failure = cases[i].failure;
            CHECK_EQ_INT(ag_failure_code(&ctx), cases[i].code);
        }
        db_close(db);
    }
    Ag_Ctx none = {0};
    CHECK_EQ_INT(ag_failure_code(&none), AG_DADO_INVALIDO);
    arena_destroy(arena);
}

// ---- MCP --------------------------------------------------------------------------------------

TEST(test_mcp)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "mcp");
    test_import_all(&t);
    const char *requests[] = {
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":"
        "\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"t\",\"version\":\"1\"}}}",
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}",
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}",
        "{\"jsonrpc\":\"2.0\",\"id\":\"abc\",\"method\":\"ping\"}",
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/"
        "call\",\"params\":{\"name\":\"topicos\",\"arguments\":{\"limite\":2,\"estado\":\"nao_"
        "estudado\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/"
        "call\",\"params\":{\"name\":\"questao\",\"arguments\":{\"argumentos\":[\"lp-crase-01\"]}}"
        "}",
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/"
        "call\",\"params\":{\"name\":\"questao\",\"arguments\":{\"argumentos\":[\"nao-existe\"]}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/"
        "call\",\"params\":{\"name\":\"edital_ativar\",\"arguments\":{\"argumentos\":[\"nao/"
        "existe\"]}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/"
        "call\",\"params\":{\"name\":\"nao_existe\"}}",
        "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"metodo/novo\"}",
        "isto nao e json",
        "",
    };
    for (u32 i = 0; i < ARRAY_COUNT(requests); i++) {
        str8_list_push(arena, &t.io.lines, str8_cstr(requests[i]));
    }
    // Um byte nulo no meio: o SQLite leria só até ele e aceitaria o resto como se não existisse.
    str8_list_push(arena, &t.io.lines,
                   str8((const u8 *) "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"ping\"}\0x", 42));
    // Uma mensagem maior que o teto (o dobro de um arquivo de importação): o erro de protocolo, sem
    // guardá-la, e a seguinte é atendida.
    u64 huge = 2u * DB_IMPORT_MAX_BYTES + 1u;
    u8 *big = PUSH_ARRAY_NO_ZERO(arena, u8, huge);
    memset(big, 'x', huge);
    str8_list_push(arena, &t.io.lines, str8(big, huge));
    str8_list_push(arena, &t.io.lines, S8("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"ping\"}"));
    t.io.next_line = t.io.lines.first;
    CHECK_EQ_INT(RUN(&t, "mcp"), 0);
    // Uma resposta por pedido com id (e uma de JSON inválido), cada uma numa linha de JSON válido.
    Str8List lines = {};
    for (Str8 rest = t.out; rest.len > 0;) {
        u64 nl = ag_find(rest, S8("\n"));
        if (nl == UINT64_MAX) {
            break;
        }
        str8_list_push(arena, &lines, str8_prefix(rest, nl));
        rest = str8_skip(rest, nl + 1);
    }
    CHECK_EQ_INT(lines.count, 13);
    if (lines.count == 13) {
        Str8Node *tail = lines.first;
        for (u32 i = 0; i < 11; i++) {
            tail = tail->next;
        }
        CHECK_STR8(jq(arena, tail->string, "$.error.code"), S8("-32600"));
        CHECK_STR8(jq(arena, tail->next->string, "$.id"), S8("10"));
    }
    Str8Node *n = lines.first;
    CHECK_STR8(jq(arena, n->string, "$.result.protocolVersion"), S8("2024-11-05"));
    CHECK_STR8(jq(arena, n->string, "$.result.serverInfo.name"), S8("mentoria-agente"));
    n = n->next;
    u32 op_count = 0;
    (void) ag_ops(&op_count);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.result.tools')", n->string),
               str8_fmt(arena, "%u", op_count - 1));
    CHECK_STR8(jsql(arena,
                    "SELECT count(*) FROM json_each(?1, '$.result.tools') WHERE value ->> '$.name' "
                    "= 'edital_ativar' AND value -> '$.annotations.readOnlyHint' = 'false'",
                    n->string),
               S8("1"));
    CHECK_STR8(jsql(arena,
                    "SELECT count(*) FROM json_each(?1, '$.result.tools') WHERE value ->> "
                    "'$.inputSchema.type' = 'object'",
                    n->string),
               str8_fmt(arena, "%u", op_count - 1));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.id"), S8("abc"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.result.isError"), S8("0"));
    Str8 envelope = jq(arena, n->string, "$.result.content[0].text");
    CHECK(test_json_valid(arena, envelope));
    CHECK_STR8(jq(arena, envelope, "$.operacao"), S8("topicos"));
    CHECK_STR8(jq(arena, envelope, "$.total"), S8("164"));
    n = n->next;
    envelope = jq(arena, n->string, "$.result.content[0].text");
    CHECK_STR8(jq(arena, envelope, "$.dados.questao.gabarito"), S8("C"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.result.isError"), S8("1"));
    envelope = jq(arena, n->string, "$.result.content[0].text");
    CHECK_STR8(jq(arena, envelope, "$.erro.codigo"), S8("nao_encontrado"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.result.isError"), S8("1"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.error.code"), S8("-32602"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.error.code"), S8("-32601"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.error.code"), S8("-32700"));
    n = n->next;
    CHECK_STR8(jq(arena, n->string, "$.error.code"), S8("-32700")); // o byte nulo
    CHECK(!t.io.default_db_asked);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// O catálogo dos agentes (brain/API/operacoes.md) cobre a ferramenta: cada operação tem a sua seção
// e cada parâmetro dela aparece na seção. Uma operação ou um parâmetro novo sem documentação falha
// aqui (a tabela de agente_ops.c é a fonte; o catálogo explica).
// O caminho absoluto de `rel` (relativo à raiz do repositório, onde os testes rodam).
static Str8 test_abs(Arena *arena, const char *rel)
{
    Str8 out = {};
    Str8 error = {};
    return file_real_path(arena, str8_cstr(rel), &out, &error) ? out : str8_cstr(rel);
}

// A linha `n` (0 = a primeira) do arquivo `path`; vazia se não há.
static Str8 test_line(Arena *arena, Str8 path, u32 n)
{
    Str8 data = {};
    Str8 error = {};
    if (!file_read_all(arena, path, MB(1), &data, &error)) {
        return (Str8) {};
    }
    u64 start = 0;
    for (u64 i = 0; i < data.len; i++) {
        if (data.data[i] == '\n') {
            if (n-- == 0) {
                return str8_substr(data, start, i);
            }
            start = i + 1u;
        }
    }
    return (Str8) {};
}

static bool test_contains(Str8 text, const char *needle)
{
    return str8_find(text, str8_cstr(needle), 0) < text.len;
}

// A saída da ferramenta só em ASCII (ag_json_ascii, a do Windows num pipe): os acentos, o que passa
// de U+FFFF (o par de surrogates), o byte inválido e o caractere cortado entre duas escritas.
TEST(test_json_ascii)
{
    Arena *arena = arena_create(MB(1));
    Ag_AsciiCarry carry = {};
    CHECK_STR8(ag_json_ascii(arena, S8("{\"a\":\"interpretação › 🔴\"}"), &carry),
               S8("{\"a\":\"interpreta\\u00e7\\u00e3o \\u203a \\ud83d\\udd34\"}"));
    CHECK_EQ_INT(carry.len, 0);
    CHECK_STR8(ag_json_ascii(arena, S8("x\xFFy"), &carry), S8("x\\ufffdy"));
    // "ç" (C3 A7) cortado: o C3 espera a escrita seguinte.
    CHECK_STR8(ag_json_ascii(arena, S8("a\xC3"), &carry), S8("a"));
    CHECK_EQ_INT(carry.len, 1);
    CHECK_STR8(ag_json_ascii(arena, S8("\xA7\x62"), &carry), S8("\\u00e7b")); // \x62 é o "b"
    CHECK_EQ_INT(carry.len, 0);
    // O emoji (F0 9F 94 B4) cortado depois de três bytes.
    CHECK_STR8(ag_json_ascii(arena, S8("\xF0\x9F\x94"), &carry), S8(""));
    CHECK_EQ_INT(carry.len, 3);
    CHECK_STR8(ag_json_ascii(arena, S8("\xB4"), &carry), S8("\\ud83d\\udd34"));
    CHECK_STR8(ag_json_ascii(arena, S8(""), &carry), S8(""));
    arena_destroy(arena);
}

#ifndef _WIN32
// O assistente de IA com CLIs de mentira (tests/dados/assistente/): o registro (o arquivo precisa
// existir; o brain vai para a pasta do banco), o teste (o /usage do Claude em janelas), um pedido
// (a linha de comando, o pedido com o contexto, o texto aos pedaços, a ferramenta, o aviso, o uso,
// a resposta), a sessão retomada, a falha com o motivo da saída de erro, o Codex (a sessão e o uso
// do arquivo dele) e o Gemini. E os perfis (D3): o registro nasce restrito onde a CLI o tem, com os
// limites dela na linha de comando (o servidor MCP restrito, nada que libere tudo); o completo é
// escolhido; o Gemini não tem o restrito (recusado no registro e na troca), e um restrito gravado
// numa CLI sem ele não roda (nunca vira completo).
TEST(test_assistente)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "assistente");
    Str8 dir = test_temp_dir(arena);
    Str8 log = str8_fmt(arena, "%.*s/falso.log", (int) dir.len, (const char *) dir.data);
    setenv("MENTORIA_BRAIN", str8_to_cstr(arena, test_abs(arena, "brain")), 1);
    setenv("FALSO_LOG", str8_to_cstr(arena, log), 1);
    setenv(
        "CODEX_HOME",
        str8_to_cstr(arena, str8_fmt(arena, "%.*s/codex", (int) dir.len, (const char *) dir.data)),
        1);
    unsetenv("FALSO_FALHA");
    const char *claude =
        str8_to_cstr(arena, test_abs(arena, "tests/dados/assistente/claude-falso.sh"));
    const char *codex =
        str8_to_cstr(arena, test_abs(arena, "tests/dados/assistente/codex-falso.sh"));
    const char *gemini =
        str8_to_cstr(arena, test_abs(arena, "tests/dados/assistente/gemini-falso.sh"));

    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi"), 1);
    CHECK(test_contains(t.out, "nenhum agente de IA registrado"));
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "claude", "--comando", "/nao/existe"), 1);
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "claude", "--comando", claude, "--versao",
                     "2.1.325", "--modelos", "opus,sonnet", "--esforcos", "low,high", "--modelo",
                     "opus"),
                 0);
    Str8 brain = jq(arena, t.out, "$.resultado.brain");
    CHECK(str8_ends_with(brain, S8("/brain")));
    FileInfo info = {};
    Str8 error = {};
    CHECK(file_info(arena, str8_fmt(arena, "%.*s/AGENTS.md", (int) brain.len, brain.data), &info,
                    &error) &&
          info.kind == FILE_KIND_REGULAR);
    CHECK(file_info(arena,
                    str8_fmt(arena, "%.*s/memoria/diario/README.md", (int) brain.len, brain.data),
                    &info, &error) &&
          info.kind == FILE_KIND_REGULAR);

    // O teste: o /usage, sem turno, em janelas (o ano do relógio da ferramenta).
    CHECK_STR8(jq(arena, t.out, "$.resultado.perfil"), S8("restrito"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.aviso"), S8(""));
    CHECK_EQ_INT(RUN(&t, "agente", "testar"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.ok"), S8("1"));
    CHECK_EQ_INT(RUN(&t, "agente"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.teste.ok"), S8("1"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[0].nome"), S8("Janela de 5 horas"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[0].usado"), S8("23.0"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[0].volta_em"), S8("2026-11-24 07:00:00"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[1].volta_em"), S8("2026-11-30 13:30:00"));
    CHECK_STR8(jq(arena, t.out, "$.dados.modelo"), S8("opus"));
    CHECK_STR8(jq(arena, t.out, "$.dados.perfil"), S8("restrito"));
    CHECK_STR8(jq(arena, t.out, "$.dados.restrito.disponivel"), S8("1"));

    // Um pedido, no perfil restrito.
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Monte o plano", "--contexto", "Tela: Cronograma"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.resposta"),
               S8("Vou olhar o plano.\n\nPronto: **3 blocos**."));
    Str8 first = test_line(arena, log, 1);            // a linha 0 é a do /usage
    Str8 folder = str8_prefix(brain, brain.len - 6u); // a pasta do banco
    CHECK(test_contains(first, "-p --output-format stream-json"));
    CHECK(test_contains(first, "--restricted --tools Read,Write,Edit,Glob,Grep,WebSearch,WebFetch "
                               "--permission-mode dontAsk --permission-prompts none --allowedTools "
                               "mcp__mentoria Read,Write,Edit,Glob,Grep,WebSearch,WebFetch "
                               "--strict-mcp-config --mcp-config {\"mcpServers\":{\"mentoria\":"));
    CHECK(test_contains(first, "\"args\":[\"mcp\",\"--restrito\",\"--banco\","));
    CHECK(test_contains(first, str8_to_cstr(arena, str8_fmt(arena, "--add-dir %.*s/arquivos",
                                                            (int) folder.len, folder.data))));
    CHECK(test_contains(first, "Você roda no perfil restrito"));
    CHECK(!test_contains(first, "--dangerously-skip-permissions"));
    CHECK(!test_contains(first, "--setting-sources"));
    CHECK(test_contains(first, "--session-id "));
    CHECK(test_contains(first, "--model opus"));
    Str8 input = {};
    CHECK(file_read_all(arena, str8_fmt(arena, "%.*s.entrada", (int) log.len, log.data), KB(64),
                        &input, &error));
    CHECK_STR8(input, S8("Contexto do app: Tela: Cronograma\n\nPedido do dono:\nMonte o plano"));
    CHECK_EQ_INT(RUN(&t, "assistente", "historico"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[0].texto"), S8("Vou olhar o plano."));
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[1].texto"),
               S8("Rodou: mentoria-agente resumo"));
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[2].tipo"), S8("aviso"));
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[3].texto"), S8("Pronto: **3 blocos**."));
    CHECK_EQ_INT(RUN(&t, "agente"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[0].usado"), S8("25.0"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[1].usado"), S8("50.0"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[1].volta_em"),
               jsql(arena, "SELECT datetime(1795660105, 'unixepoch', 'localtime')", S8("")));
    // A janela que o turno não mandou (a semanal do Fable, só do /usage) fica com o valor do teste.
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[2].nome"), S8("Semanal (Fable)"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[2].usado"), S8("3.0"));

    // O segundo, no perfil completo (escolhido), retoma a sessão; a falha diz o motivo da saída de
    // erro.
    u64 at = str8_find(first, S8("--session-id "), 0);
    Str8 session = str8_substr(first, at + 13u, at + 13u + 36u);
    CHECK_EQ_INT(RUN(&t, "agente", "perfil", "--perfil", "completo"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.perfil"), S8("completo"));
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "E amanhã?"), 0);
    Str8 second = test_line(arena, log, 2);
    CHECK(test_contains(second, str8_to_cstr(arena, str8_fmt(arena, "--resume %.*s",
                                                             (int) session.len, session.data))));
    CHECK(test_contains(second, "--dangerously-skip-permissions"));
    CHECK(test_contains(second, "--setting-sources project,local"));
    CHECK(test_contains(second, "Você tem acesso livre ao computador"));
    CHECK(!test_contains(second, "--restricted"));
    setenv("FALSO_FALHA", "1", 1);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "De novo"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("erro"));
    CHECK(test_contains(jq(arena, t.out, "$.resultado.erro"), "Invalid API key"));
    unsetenv("FALSO_FALHA");

    // O streaming fragmentado: 4000 pedaços de 2 caracteres chegam inteiros, num evento de texto
    // só (gravado aos lotes), e a resposta é a junção deles (a CLI não deu a inteira).
    setenv("FALSO_PEDACOS", "4000", 1);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Escreva bastante"), 0);
    unsetenv("FALSO_PEDACOS");
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    Str8 pieces = jq(arena, t.out, "$.resultado.resposta");
    CHECK_EQ_INT(pieces.len, 8000u);
    CHECK(str8_starts_with(pieces, S8("abab")) && str8_ends_with(pieces, S8("abab")));
    CHECK_EQ_INT(RUN(&t, "assistente", "historico", "--turnos", "1"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[0].tipo"), S8("texto"));
    CHECK_EQ_INT(jq(arena, t.out, "$.dados.turnos[0].eventos[0].texto").len, 8000u);
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[1].tipo"), S8(""));

    // Uma CLI que escreve texto inválido (um byte de Latin-1 cru, um surrogate por escape): o turno
    // termina, com U+FFFD no lugar (antes, o banco recusava a resposta e o turno se perdia).
    setenv("FALSO_LATIN1", "1", 1);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Escreva com acento"), 0);
    unsetenv("FALSO_LATIN1");
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    Str8 latin = jq(arena, t.out, "$.resultado.resposta");
    CHECK(utf8_is_valid(latin));
    CHECK(str8_starts_with(latin, S8("caf\xEF\xBF\xBD x")) && str8_ends_with(latin, S8("y")));

    // O Codex: outro tipo, outra conversa; a sessão e o uso do arquivo dele.
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "codex", "--comando", codex, "--modelos",
                     "gpt-6", "--esforcos", "low,high", "--esforco", "high"),
                 0);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.resposta"), S8("Li o banco.\n\nPlano pronto."));
    CHECK_EQ_INT(RUN(&t, "agente"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.perfil"), S8("restrito"));
    Str8 codex_line = test_line(arena, log, 5);
    CHECK(test_contains(codex_line,
                        "exec --json --skip-git-repo-check --ignore-user-config --ignore-rules -c "
                        "sandbox_mode=\"workspace-write\" -c approval_policy=\"never\" -c "
                        "sandbox_workspace_write.writable_roots=[\""));
    CHECK(test_contains(codex_line, "sandbox_workspace_write.exclude_slash_tmp=true"));
    CHECK(test_contains(codex_line, "mcp_servers.mentoria.args=[\"mcp\",\"--restrito\""));
    CHECK(
        test_contains(codex_line, "mcp_servers.mentoria.default_tools_approval_mode=\"approve\""));
    CHECK(!test_contains(codex_line, "--dangerously-bypass-approvals-and-sandbox"));
    CHECK(test_contains(codex_line, "model_reasoning_effort=\"high\" -"));
    CHECK_EQ_INT(RUN(&t, "agente"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[0].usado"), S8("84.0"));
    CHECK_STR8(jq(arena, t.out, "$.dados.uso.janelas[1].nome"), S8("Semanal"));
    CHECK_EQ_INT(RUN(&t, "agente", "perfil", "--perfil", "completo"), 0);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "E agora?"), 0);
    CHECK(test_contains(test_line(arena, log, 6),
                        "exec resume --json --skip-git-repo-check "
                        "--dangerously-bypass-approvals-and-sandbox -c "
                        "model_reasoning_effort=\"high\" 0199a213-81c0-7800-8aa1-bbab2a035a53 -"));
    CHECK_EQ_INT(RUN(&t, "assistente", "historico", "--turnos", "1"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.tipo"), S8("codex"));
    CHECK_STR8(jq(arena, t.out, "$.dados.turnos[0].eventos[0].texto"), S8("Rodou: bash -lc ls"));
    // Uma CLI que escreve sem parar no teste: o teto a mata, e o teste termina com o motivo (antes,
    // ele juntava a saída sem limite e esperava sem prazo).
    setenv("FALSO_TAGARELA", "1", 1);
    CHECK_EQ_INT(RUN(&t, "agente", "testar"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.ok"), S8("0"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.mensagem"),
               S8("a CLI escreveu mais de 4 MB no teste sem terminar"));
    unsetenv("FALSO_TAGARELA");

    // O Gemini: sem o restrito, nasce completo com o aviso; pedir o restrito é recusado.
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "gemini", "--comando", gemini, "--perfil",
                     "restrito"),
                 1);
    CHECK(test_contains(t.out, "sem o perfil restrito"));
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "gemini", "--comando", gemini), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.perfil"), S8("completo"));
    CHECK(test_contains(jq(arena, t.out, "$.resultado.aviso"), "roda comandos no computador"));
    CHECK_EQ_INT(RUN(&t, "agente"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.restrito.disponivel"), S8("0"));
    CHECK(test_contains(jq(arena, t.out, "$.dados.restrito.motivo"), "Gemini"));
    CHECK_EQ_INT(RUN(&t, "agente", "perfil", "--perfil", "restrito"), 1);
    CHECK(test_contains(t.out, "não tem o perfil restrito"));
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.resposta"), S8("Olá, \n\ntudo certo."));
    CHECK(test_contains(test_line(arena, log, 7), "--output-format stream-json --yolo"));
    // Um restrito gravado numa CLI sem ele (um banco de outro sistema): o pedido falha, sem rodar.
    Db *raw = db_open(arena, t.db, &error); // com as funções do diário, que os gatilhos chamam
    CHECK(raw != nullptr && sqlite3_exec(raw->conn, "UPDATE agente_ia SET perfil = 'restrito'",
                                         nullptr, nullptr, nullptr) == SQLITE_OK);
    db_close(raw);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("erro"));
    CHECK(test_contains(jq(arena, t.out, "$.resultado.erro"), "perfil restrito"));
    CHECK_STR8(test_line(arena, log, 8), S8(""));

    CHECK_EQ_INT(RUN(&t, "assistente", "cancelar"), 5);
    CHECK_EQ_INT(RUN(&t, "assistente", "nova"), 0);
    // O brain preparar tira de API/ e metodologias/ o que o programa não traz mais (o método
    // reescrito em 01/12 não convive com os documentos velhos), e nunca toca a memória.
    Str8 stale = str8_fmt(arena, "%.*s/metodologias/99-velho.md", (int) brain.len, brain.data);
    Str8 stale_dir = str8_fmt(arena, "%.*s/API/velha", (int) brain.len, brain.data);
    Str8 stale_deep = str8_fmt(arena, "%.*s/nota.md", (int) stale_dir.len, stale_dir.data);
    Str8 kept = str8_fmt(arena, "%.*s/memoria/editais/x/boletins/2026-12-01-mensal.md",
                         (int) brain.len, brain.data);
    CHECK(file_make_dirs(arena, stale_dir, &error));
    CHECK(file_make_dirs(arena, str8_prefix(kept, kept.len - 21u), &error));
    CHECK(file_write_atomic(arena, stale, S8("velho\n"), &error));
    CHECK(file_write_atomic(arena, stale_deep, S8("velha\n"), &error));
    CHECK(file_write_atomic(arena, kept, S8("boletim\n"), &error));
    CHECK_EQ_INT(RUN(&t, "brain", "preparar"), 0);
    CHECK(file_info(arena, stale, &info, &error) && info.kind == FILE_KIND_MISSING);
    CHECK(file_info(arena, stale_dir, &info, &error) && info.kind == FILE_KIND_MISSING);
    CHECK(file_info(arena, kept, &info, &error) && info.kind == FILE_KIND_REGULAR);
    CHECK(file_info(arena,
                    str8_fmt(arena, "%.*s/metodologias/README.md", (int) brain.len, brain.data),
                    &info, &error) &&
          info.kind == FILE_KIND_REGULAR);
    CHECK_EQ_INT(RUN(&t, "agente", "remover"), 0);
    CHECK_EQ_INT(RUN(&t, "agente"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados"), S8(""));
    unsetenv("MENTORIA_BRAIN");
    unsetenv("FALSO_LOG");
    unsetenv("CODEX_HOME");
    test_remove_tree(arena, dir);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}
#endif

#ifdef _WIN32
// Uma variável do ambiente do processo (vazia: tirada), para as CLIs de mentira que o runner lança.
static void test_env(const char *name, const char *value)
{
    Arena *arena = arena_create(KB(64));
    CHECK(_putenv(str8_to_cstr(arena, str8_fmt(arena, "%s=%s", name, value))) == 0);
    arena_destroy(arena);
}

// A linha `n` do registro de uma CLI de mentira em .cmd, sem as aspas com que o runner passa cada
// argumento ao cmd.exe (o %* as mantém): "--resume" "x" vira --resume x, como no Linux.
static Str8 test_cmd_line(Arena *arena, Str8 path, u32 n)
{
    Str8 line = test_line(arena, path, n);
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, line.len + 1);
    u64 len = 0;
    for (u64 i = 0; i < line.len; i++) {
        if (line.data[i] != '"' && line.data[i] != '\r') {
            out[len++] = line.data[i];
        }
    }
    return str8(out, len);
}

// O assistente com CLIs que são scripts do cmd.exe (o claude.cmd e o codex.cmd do npm; as de
// mentira em tests/dados/assistente/*.cmd), achados nos testes num Windows de verdade: pelo
// cmd.exe não passa argumento com aspas nem quebra de linha, e o JSON do servidor MCP e o preâmbulo
// do Claude vão em arquivos do turno (apagados no fim), e as strings TOML do Codex entre aspas
// simples. E a sessão: gravada só quando a CLI começa (uma que falhou antes não deixa a conversa
// presa), e a retomada que o Claude não tem recomeça o pedido numa sessão nova.
TEST(test_assistente_cmd)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "assistente-cmd");
    Str8 dir = test_temp_dir(arena);
    Str8 error = {};
    CHECK(file_make_dirs(arena, dir, &error));
    Str8 log = str8_fmt(arena, "%.*s\\falso.log", (int) dir.len, (const char *) dir.data);
    test_env("MENTORIA_BRAIN", str8_to_cstr(arena, test_abs(arena, "brain")));
    test_env("FALSO_LOG", str8_to_cstr(arena, log));
    test_env("FALSO_FALHA", "");
    test_env("FALSO_SEM_SESSAO", "");
    const char *claude =
        str8_to_cstr(arena, test_abs(arena, "tests/dados/assistente/claude-falso.cmd"));
    const char *codex =
        str8_to_cstr(arena, test_abs(arena, "tests/dados/assistente/codex-falso.cmd"));

    // Um pedido no perfil restrito: nada com aspas na linha, os dois arquivos com o conteúdo.
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "claude", "--comando", claude, "--versao",
                     "2.1.325"),
                 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.perfil"), S8("restrito"));
    Str8 brain = jq(arena, t.out, "$.resultado.brain");
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Monte o plano"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.resposta"), S8("Pronto."));
    Str8 first = test_cmd_line(arena, log, 0);
    CHECK(test_contains(first, "--mcp-config "));
    CHECK(test_contains(first, "--append-system-prompt-file "));
    CHECK(!test_contains(first, "mcpServers"));
    CHECK(!test_contains(first, "Você roda no perfil restrito"));
    Str8 mcp = {};
    CHECK(file_read_all(arena, str8_fmt(arena, "%.*s.mcp.json", (int) log.len, log.data), KB(64),
                        &mcp, &error));
    CHECK(test_contains(mcp, "{\"mcpServers\":{\"mentoria\":"));
    CHECK(test_contains(mcp, "\"args\":[\"mcp\",\"--restrito\",\"--banco\","));
    Str8 system = {};
    CHECK(file_read_all(arena, str8_fmt(arena, "%.*s.sistema.md", (int) log.len, log.data), KB(64),
                        &system, &error));
    CHECK(test_contains(system, "Você roda no perfil restrito"));
    // Os arquivos do turno saem no fim.
    Str8 runs = str8_path_join(arena, str8_prefix(brain, brain.len - 6u), S8("assistente"));
    Str8List left = {};
    CHECK(file_list_dir(arena, runs, &left, &error));
    CHECK_EQ_INT(left.count, 0);

    // A sessão: a do --session-id, retomada no pedido seguinte.
    u64 at = str8_find(first, S8("--session-id "), 0);
    CHECK(at < first.len);
    Str8 session = str8_substr(first, at + 13u, at + 13u + 36u);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "E amanhã?"), 0);
    CHECK(test_contains(
        test_cmd_line(arena, log, 1),
        str8_to_cstr(arena, str8_fmt(arena, "--resume %.*s", (int) session.len, session.data))));

    // A retomada que o Claude não tem: o mesmo pedido recomeça numa sessão nova, com o aviso.
    test_env("FALSO_SEM_SESSAO", "1");
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "De novo"), 0);
    test_env("FALSO_SEM_SESSAO", "");
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    CHECK(test_contains(test_cmd_line(arena, log, 2), "--resume "));
    Str8 fresh = test_cmd_line(arena, log, 3);
    CHECK(test_contains(fresh, "--session-id "));
    CHECK(!test_contains(fresh, str8_to_cstr(arena, session)));
    CHECK_EQ_INT(RUN(&t, "assistente", "historico", "--turnos", "1"), 0);
    CHECK(test_contains(jq(arena, t.out, "$.dados.turnos[0].eventos[0].texto"),
                        "A conversa anterior não existe mais"));

    // A CLI que falha antes de começar não grava a sessão: o pedido seguinte de uma conversa nova
    // começa outra (--session-id), em vez de retomar uma que nunca existiu.
    CHECK_EQ_INT(RUN(&t, "assistente", "nova"), 0);
    test_env("FALSO_FALHA", "1");
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi"), 0);
    test_env("FALSO_FALHA", "");
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("erro"));
    CHECK(test_contains(jq(arena, t.out, "$.resultado.erro"), "Invalid API key"));
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi de novo"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    Str8 after = test_cmd_line(arena, log, 5);
    CHECK(test_contains(after, "--session-id "));
    CHECK(!test_contains(after, "--resume "));

    // O Codex por um .cmd: as strings TOML entre aspas simples, nenhuma aspa dupla na linha.
    CHECK_EQ_INT(RUN(&t, "agente", "registrar", "--tipo", "codex", "--comando", codex, "--modelos",
                     "gpt-6", "--esforcos", "low,high", "--esforco", "high", "--versao", "0.162.1"),
                 0);
    CHECK_EQ_INT(RUN(&t, "assistente", "enviar", "Oi"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.estado"), S8("concluido"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.resposta"), S8("Li o banco."));
    Str8 codex_line = test_cmd_line(arena, log, 6);
    CHECK(test_contains(codex_line, "model_reasoning_effort='high'"));
    CHECK(!test_contains(test_line(arena, log, 6), "=\""));

    test_env("MENTORIA_BRAIN", "");
    test_env("FALSO_LOG", "");
    test_remove_tree(arena, dir);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}
#endif

// A personalização pela ferramenta (D4): o arquivo pelo importar, o catálogo com o que vale e o
// porquê, o remover e o voltar (que montam um arquivo e passam pela mesma importação).
TEST(test_personalizacao_ops)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "personalizacao");
    test_import_all(&t);
    t.io.stdin_text = S8(
        "{\"formato\": \"concurseiro-personalizacao\", \"versao\": 1, \"lote\": "
        "{\"chave\": \"rotina\", \"autor\": \"claude\", \"escrito_em\": \"2026-01-01 00:00:00\"}, "
        "\"ajustes\": [{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": 7200, "
        "\"motivo\": \"Duas horas por dia.\"}, {\"chave\": \"meta.acerto\", \"alvo\": "
        "\"concordia-2026/analista-gestao-administrativa/lingua-portuguesa\", \"valor\": 80}]}");
    CHECK_EQ_INT(RUN(&t, "importar", "-"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.arquivos[0].novos.n"), 2);
    CHECK_EQ_INT(RUN(&t, "personalizacao"), 0);
    // Na ordem da chave: aparencia.materia.cor, meta.acerto, ..., organizacao.evolucao.secoes.
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 7);
    CHECK_STR8(jq(arena, t.out, "$.dados[3].chave"), S8("meta.consistencia.segundos_cheio"));
    CHECK_STR8(jq(arena, t.out, "$.dados[3].vale"), S8("7200"));
    CHECK_STR8(jq(arena, t.out, "$.dados[3].ajustes[0].motivo"), S8("Duas horas por dia."));
    CHECK_STR8(jq(arena, t.out, "$.dados[1].ajustes[0].valor"), S8("80"));
    CHECK_STR8(jq(arena, t.out, "$.dados[0].opcoes[1]"), S8("azul"));
    CHECK_STR8(jq(arena, t.out, "$.dados[6].vale[0]"), S8("etapas"));
    CHECK_EQ_INT(
        RUN(&t, "personalizacao", "remover", "--chave", "meta.consistencia.segundos_cheio"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.apagados.n"), 1);
    CHECK_EQ_INT(RUN(&t, "personalizacao"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados[3].vale"), S8("10800"));
    // Uma chave fora do catálogo: a recusa da importação, com o caminho.
    CHECK_EQ_INT(RUN(&t, "personalizacao", "remover", "--chave", "meta.nada"), 1);
    CHECK(test_contains(t.out, "não é uma chave da personalização"));
    CHECK_EQ_INT(RUN(&t, "personalizacao", "voltar"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.apagados.n"), 1);
    CHECK_EQ_INT(RUN(&t, "personalizacao", "voltar"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.feito"), S8("nada a voltar"));
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

TEST(test_notifications_ops)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "notificacoes");
    test_import_all(&t);
    CHECK_EQ_INT(RUN(&t, "notificar", "processamento", "Preparando plano", "--chave", "plano",
                     "--progresso", "20", "--estimativa", "60"),
                 0);
    i64 id = jq_int(arena, t.out, "$.resultado.id");
    CHECK(id > 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.versao"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.app_aberto"), 0);
    CHECK_EQ_INT(RUN(&t, "notificacoes", "--estado", "ativa", "--limite", "1"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].contexto"), S8("")); // sem contexto por padrão
    CHECK_STR8(jq(arena, t.out, "$.dados[0].duracao"), S8("0"));
    CHECK_EQ_INT(RUN(&t, "notificacao", "atualizar", "plano", "--tipo", "sucesso", "--titulo",
                     "Plano pronto", "--progresso", "100", "--duracao", "6", "--acao", "Ver plano",
                     "--acao-tela", "cronograma", "--acao-alvo", "2026-11-24"),
                 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.versao"), 2);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Atualizado", "--chave", "plano", "--sem-contexto"),
                 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.id"), id);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.versao"), 3);
    Str8 error = {};
    Db *db = db_open(arena, t.db, &error);
    CHECK(db != nullptr);
    CHECK(db_mark_open(db, arena, &error));
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Outro"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.app_aberto"), 1);
    i64 other = jq_int(arena, t.out, "$.resultado.id");
    CHECK(db_mark_closed(db, arena, &error));
    db_close(db);
    CHECK_EQ_INT(RUN(&t, "notificacao", "fechar",
                     str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) id))),
                 0);
    CHECK_EQ_INT(RUN(&t, "notificacoes", "--estado", "fechada"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].encerrada_em"), S8(NOW));
    CHECK_EQ_INT(RUN(&t, "notificacao", "atualizar", "plano", "--texto", "Fechado"), 5);
    CHECK_EQ_INT(RUN(&t, "notificacao", "fechar", "ausente"), 5);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "linha\nquebrada"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "outro", "Título"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--chave", "MAIUSCULA"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--duracao", "3601"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--progresso", "101"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--estimativa", "86401"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--contexto", "a", "--sem-contexto"), 1);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--acao", "Ler", "--acao-tela", "notas",
                     "--acao-alvo", "ausente"),
                 5);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--acao", "Ler", "--acao-tela", "notas",
                     "--acao-alvo", "lp-crase"),
                 0);
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Título", "--acao", "Ir", "--acao-tela", "evolucao",
                     "--acao-alvo", "x"),
                 1);
    // Uma chave só de algarismos: sem ativa com esse id, vale como chave.
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Numérica", "--chave", "9077"), 0);
    CHECK_EQ_INT(RUN(&t, "notificacao", "atualizar", "9077", "--texto", "Pela chave"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.resultado.versao"), 2);
    CHECK_EQ_INT(RUN(&t, "notificacao", "fechar", "9077"), 0);
    // O id de uma e a chave de outra: recusa, sem fechar nenhuma das duas.
    const char *clash = str8_to_cstr(arena, str8_fmt(arena, "%lld", (long long) other));
    CHECK_EQ_INT(RUN(&t, "notificar", "info", "Ambígua", "--chave", clash), 0);
    i64 clash_id = jq_int(arena, t.out, "$.resultado.id");
    CHECK(clash_id != other);
    CHECK_EQ_INT(RUN(&t, "notificacao", "fechar", clash), 2);
    CHECK_STR8(jq(arena, t.out, "$.erro.codigo"), S8("uso"));
    Str8 both = str8_fmt(arena,
                         "SELECT count(*) FROM v_notificacao WHERE estado = 'ativa' AND id IN "
                         "(%lld, %lld)",
                         (long long) other, (long long) clash_id);
    CHECK_EQ_INT(RUN(&t, "sql", str8_to_cstr(arena, both)), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.linhas[0][0]"), S8("2"));
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// As discursivas pelo lado do agente: a lista, a questão, as respostas do dono que esperam a
// correção, a resposta com a folha numerada como ele a viu, a correção importada (validar antes,
// nada gravado) e lida de volta com a linha de cada apontamento.
TEST(test_discursivas)
{
    Arena *arena = arena_create(MB(16));
    Test t = test_begin(arena, "discursivas");
    CHECK_EQ_INT(RUN(&t, "importar", EDITAL_PATH, "tests/dados/discursivas-exemplo.json"), 0);
    CHECK_EQ_INT(RUN(&t, "discursivas"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 4);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].chave"), S8("ce-eficiencia-discursiva"));
    CHECK_EQ_INT(RUN(&t, "discursivas", "--tipo", "curta"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_EQ_INT(RUN(&t, "discursivas", "--tipo", "oral"), 2);
    CHECK_EQ_INT(RUN(&t, "discursiva", "red-eficiencia-servicos"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.criterios[1].nome"), S8("Argumentação"));
    CHECK_STR8(jq(arena, t.out, "$.dados.criterios[1].pontos"), S8("3.0"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.linhas_max"), 30);
    CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.dados.respostas')", t.out), S8("0"));
    CHECK_EQ_INT(RUN(&t, "discursiva", "nao-existe"), 5);

    // O dono responde (pelo app): a curta errada e a redação, numa folha de três linhas.
    Str8 text = S8("A eficiência é dever do Estado.\nEla exige resultado e o uso certo dos "
                   "recursos públicos.");
    u32 lines[] = {0, (u32) str8_find(text, S8("Ela"), 0), (u32) str8_find(text, S8("uso"), 0)};
    i64 essay = 0;
    i64 short_id = 0;
    Db_Verdict checked = DB_VERDICT_NONE;
    Str8 error = {};
    Db *db = test_open_app(&t);
    CHECK(db_discursive_answer_add(db, arena, S8("cg-bioma-sc"), 0, S8("Pampa"), nullptr, 0, lines,
                                   1, 20, S8(NOW), &short_id, &checked, &error));
    CHECK_EQ_INT(checked, DB_VERDICT_WRONG);
    CHECK(db_discursive_answer_add(db, arena, S8("red-eficiencia-servicos"), 0, text, nullptr, 0,
                                   lines, 3, 1800, S8(NOW), &essay, &checked, &error));
    db_close(db);

    // A curta errada não espera o agente: o app confere e o dono marca (migração 40).
    CHECK_EQ_INT(RUN(&t, "discursivas", "--pendentes"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_EQ_INT(RUN(&t, "respostas", "--pendentes", "--tipo", "redacao"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].id"), essay);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].estado"), S8("pendente"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].linhas"), 3);

    Str8 id = str8_fmt(arena, "%lld", (long long) essay);
    CHECK_EQ_INT(RUN(&t, "resposta", str8_to_cstr(arena, id)), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.texto"), text);
    CHECK_STR8(jq(arena, t.out, "$.dados.folha[0].texto"), S8("A eficiência é dever do Estado."));
    CHECK_STR8(jq(arena, t.out, "$.dados.folha[1].texto"), S8("Ela exige resultado e o"));
    CHECK_STR8(jq(arena, t.out, "$.dados.folha[2].texto"), S8("uso certo dos recursos públicos."));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.folha[2].linha"), 3);
    CHECK_STR8(jq(arena, t.out, "$.dados.questao.criterios[0].nome"), S8("Tema e tese"));
    CHECK(jq(arena, t.out, "$.dados.correcao").len == 0);
    CHECK_EQ_INT(RUN(&t, "resposta", "12abc"), 5);
    CHECK_EQ_INT(RUN(&t, "resposta", "999"), 5);

    // A correção: validar não grava; importar grava, e a resposta sai das pendentes.
    Str8 correction = str8_fmt(
        arena,
        "{\"formato\":\"concurseiro-correcoes\",\"versao\":1,\"autor\":\"claude\","
        "\"correcoes\":[{\"resposta\":%lld,\"veredito\":\"parcial\",\"nota\":5.5,\"nota_max\":10,"
        "\"resumo\":\"Tese clara, sem proposta.\",\"criterios\":[{\"nome\":\"Tema e tese\","
        "\"nota\":2,\"max\":2}],\"apontamentos\":[{\"numero\":1,\"tipo\":\"atencao\","
        "\"trecho\":\"uso certo\",\"linha\":3,\"titulo\":\"Vago\",\"sugestao\":\"a boa gestão\"}],"
        "\"documento\":\"Veja o [1](#apontamento-1).\"}]}",
        (long long) essay);
    Str8 dir = test_temp_dir(arena);
    Str8 path = str8_fmt(arena, "%.*s/correcoes.json", (int) dir.len, (const char *) dir.data);
    CHECK(file_write_atomic(arena, path, correction, &error));
    CHECK_EQ_INT(RUN(&t, "validar", str8_to_cstr(arena, path)), 0);
    CHECK_EQ_INT(RUN(&t, "respostas", "--pendentes"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 1);
    CHECK_EQ_INT(RUN(&t, "importar", str8_to_cstr(arena, path)), 0);
    CHECK_EQ_INT(RUN(&t, "respostas", "--pendentes"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    Str8 short_text = str8_fmt(arena, "%lld", (long long) short_id);
    CHECK_EQ_INT(RUN(&t, "resposta", str8_to_cstr(arena, short_text)), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.estado"), S8("conferida"));
    CHECK_STR8(jq(arena, t.out, "$.dados.conferida"), S8("errada"));
    CHECK_EQ_INT(RUN(&t, "resposta", str8_to_cstr(arena, id)), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.estado"), S8("corrigida"));
    CHECK_STR8(jq(arena, t.out, "$.dados.correcao.nota"), S8("5.5"));
    CHECK_STR8(jq(arena, t.out, "$.dados.correcao.apontamentos[0].trecho"), S8("uso certo"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.correcao.apontamentos[0].linha"), 3);
    CHECK_STR8(jq(arena, t.out, "$.dados.correcao.criterios[0].max"), S8("2.0"));
    CHECK_EQ_INT(RUN(&t, "respostas", "--discursiva", "red-eficiencia-servicos"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados[0].veredito"), S8("parcial"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados[0].apontamentos"), 1);
    // O trecho que não está no texto volta com o caminho e o motivo.
    Str8 wrong =
        str8_fmt(arena,
                 "{\"formato\":\"concurseiro-correcoes\",\"versao\":1,\"autor\":\"claude\","
                 "\"correcoes\":[{\"resposta\":%lld,\"apontamentos\":[{\"numero\":1,"
                 "\"tipo\":\"erro\",\"trecho\":\"nada disso\",\"titulo\":\"x\"}],"
                 "\"documento\":\"x\"}]}",
                 (long long) essay);
    CHECK(file_write_atomic(arena, path, wrong, &error));
    CHECK_EQ_INT(RUN(&t, "validar", str8_to_cstr(arena, path)), 1);
    CHECK_STR8(jq(arena, t.out, "$.erro.falhas[0].caminho"),
               S8("correcoes[0].apontamentos[0].trecho"));

    // A formatação da resposta (o título em negrito) sai no detalhe; sem ela, null.
    CHECK(jq(arena, t.out, "$.dados.formatacao").len == 0);
    db = test_open_app(&t);
    u8 bold[] = {DB_DISC_BOLD, DB_DISC_BOLD, DB_DISC_BOLD, 0, 0, 0}; // "Tese\nX": 6 bytes
    i64 formatted = 0;
    CHECK(db_discursive_answer_add(db, arena, S8("ce-eficiencia-discursiva"), 0, S8("Tese\nX"),
                                   bold, DB_DISC_ALIGN_CENTER, lines, 1, 60, S8(NOW), &formatted,
                                   &checked, &error));
    db_close(db);
    id = str8_fmt(arena, "%lld", (long long) formatted);
    CHECK_EQ_INT(RUN(&t, "resposta", str8_to_cstr(arena, id)), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.formatacao.marcas[0].estilos[0]"), S8("negrito"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.formatacao.marcas[0].fim"), 3);
    CHECK_STR8(jq(arena, t.out, "$.dados.formatacao.paragrafos[0].alinhamento"), S8("centro"));

    // O bloco de escrita cita as discursivas; o dia as lista com a última resposta.
    Str8 plan = S8("{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":"
                   "\"escrita\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-22 09:00:00\"},"
                   "\"dias\":[{\"data\":\"2026-11-23\",\"blocos\":[{\"chave\":\"escrita\","
                   "\"tipo\":\"discursiva\",\"titulo\":\"Escrita\",\"minutos\":60,"
                   "\"discursivas\":[\"red-eficiencia-servicos\",\"peca-parecer-dispensa\"]}]}]}");
    Str8 plan_path = str8_fmt(arena, "%.*s/escrita.json", (int) dir.len, (const char *) dir.data);
    CHECK(file_write_atomic(arena, plan_path, plan, &error));
    CHECK_EQ_INT(RUN(&t, "importar", str8_to_cstr(arena, plan_path)), 0);
    CHECK_EQ_INT(RUN(&t, "dia", "2026-11-23"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].tipo"), S8("discursiva"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].discursivas[0].chave"),
               S8("red-eficiencia-servicos"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].discursivas[0].ultima.estado"), S8("corrigida"));
    CHECK_STR8(jq(arena, t.out, "$.dados.lista[0].discursivas[0].ultima.nota"), S8("5.5"));
    CHECK_EQ_INT(jq_int(arena, t.out, "$.dados.lista[0].discursivas[1].respostas"), 0);
    CHECK(jq(arena, t.out, "$.dados.lista[0].discursivas[1].ultima").len == 0);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

static const u8 test_catalogo_data[] = {
#embed "../brain/API/operacoes.md"
};

TEST(test_catalogo)
{
    Arena *arena = arena_create(MB(1));
    // Sem os \r: numa cópia do Windows (o git com autocrlf) o arquivo vem com CRLF, e nenhum
    // "\n### `nome`\n" casava.
    u8 *lf = PUSH_ARRAY_NO_ZERO(arena, u8, sizeof(test_catalogo_data));
    u64 lf_len = 0;
    for (u64 i = 0; i < sizeof(test_catalogo_data); i++) {
        if (test_catalogo_data[i] != '\r') {
            lf[lf_len++] = test_catalogo_data[i];
        }
    }
    Str8 doc = {lf, lf_len};
    u32 count = 0;
    const Ag_Op *ops = ag_ops(&count);
    CHECK(count > 40);
    for (u32 i = 0; i < count; i++) {
        Str8 head = str8_fmt(arena, "\n### `%s`\n", ops[i].name);
        u64 at = ag_find(doc, head);
        if (at == UINT64_MAX) {
            fprintf(stderr, "brain/API/operacoes.md: falta a seção de \"%s\"\n", ops[i].name);
            CHECK(at != UINT64_MAX);
            continue;
        }
        Str8 section = str8_skip(doc, at + head.len);
        u64 group = ag_find(section, S8("\n## "));
        u64 next = ag_find(section, S8("\n### "));
        section = str8_prefix(section, MIN(group, next));
        for (u32 p = 0; p < ops[i].param_count; p++) {
            Str8 param = str8_fmt(arena, "`--%s`", ops[i].params[p].name);
            if (ag_find(section, param) == UINT64_MAX) {
                fprintf(stderr, "brain/API/operacoes.md: \"%s\" sem o parâmetro --%s\n",
                        ops[i].name, ops[i].params[p].name);
                CHECK(ag_find(section, param) != UINT64_MAX);
            }
        }
    }
    arena_destroy(arena);
}

// No servidor MCP o stdin é o canal do protocolo: o "-" no lugar de um arquivo é recusado (lido,
// engoliria as mensagens seguintes da sessão). E o banco é o do servidor: um "banco" por chamada,
// que o agente tomaria por um ensaio, é recusado em vez de gravar no banco do servidor. Nada é
// gravado e a sessão segue.
TEST(test_mcp_refusals)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "mcp-stdin");
    test_import_all(&t);
    t.io.stdin_text = str8_cstr(TEST_PLANO);
    const char *requests[] = {
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":"
        "\"dia_definir\",\"arguments\":{\"argumentos\":[\"-\"]}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":"
        "\"importar\",\"arguments\":{\"argumentos\":[\"-\"]}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":"
        "\"dia_definir\",\"arguments\":{\"banco\":\"ensaio.db\",\"argumentos\":[\"plano.json\"]}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"ping\"}",
    };
    for (u32 i = 0; i < ARRAY_COUNT(requests); i++) {
        str8_list_push(arena, &t.io.lines, str8_cstr(requests[i]));
    }
    t.io.next_line = t.io.lines.first;
    CHECK_EQ_INT(RUN(&t, "mcp"), 0);
    Str8List lines = {};
    for (Str8 rest = t.out; rest.len > 0;) {
        u64 nl = ag_find(rest, S8("\n"));
        if (nl == UINT64_MAX) {
            break;
        }
        str8_list_push(arena, &lines, str8_prefix(rest, nl));
        rest = str8_skip(rest, nl + 1);
    }
    CHECK_EQ_INT(lines.count, 4);
    if (lines.count == 4) {
        Str8Node *n = lines.first;
        for (u32 i = 0; i < 2; i++, n = n->next) {
            CHECK_STR8(jq(arena, n->string, "$.result.isError"), S8("1"));
            Str8 envelope = jq(arena, n->string, "$.result.content[0].text");
            CHECK_STR8(jq(arena, envelope, "$.erro.codigo"), S8("dado_invalido"));
            CHECK(ag_find(envelope, S8("o stdin é o canal do protocolo")) != UINT64_MAX);
        }
        CHECK_STR8(jq(arena, n->string, "$.error.code"), S8("-32602"));
        CHECK(ag_find(jq(arena, n->string, "$.error.message"), S8("banco")) != UINT64_MAX);
        n = n->next;
        CHECK_STR8(jq(arena, n->string, "$.id"), S8("4"));
    }
    CHECK_EQ_INT(RUN(&t, "cronograma", "--de", "2999-12-01"), 0);
    CHECK_EQ_INT(jq_int(arena, t.out, "$.total"), 0);
    test_remove_tree(arena, test_temp_dir(arena));
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// O servidor MCP restrito (o do perfil restrito do assistente): sem as operações só do dono (nem na
// lista, nem chamadas), e os arquivos lidos só da pasta do banco, com os links resolvidos.
TEST(test_mcp_restrito)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "mcp-restrito");
    test_import_all(&t);
    Str8 dir = test_temp_dir(arena);
    Str8 outside = str8_fmt(arena, "%.*s-fora", (int) dir.len, (const char *) dir.data);
    Str8 error = {};
    Str8 inside = str8_fmt(arena, "%.*s/brain/plano.json", (int) dir.len, (const char *) dir.data);
    Str8 away = str8_fmt(arena, "%.*s/plano.json", (int) outside.len, (const char *) outside.data);
    CHECK(file_make_dirs(arena, str8_fmt(arena, "%.*s/brain", (int) dir.len, dir.data), &error));
    CHECK(file_make_dirs(arena, outside, &error));
    CHECK(file_write_atomic(arena, inside, str8_cstr(TEST_PLANO), &error));
    CHECK(file_write_atomic(arena, away, str8_cstr(TEST_PLANO), &error));
    Str8 calls[3] = {inside, away, {}};
#ifndef _WIN32
    // Um link dentro da pasta que aponta para fora: vale o caminho resolvido.
    Str8 link = str8_fmt(arena, "%.*s/brain/link.json", (int) dir.len, (const char *) dir.data);
    CHECK(symlink(str8_to_cstr(arena, away), str8_to_cstr(arena, link)) == 0);
    calls[2] = link;
#else
    calls[2] = away;
#endif
    str8_list_push(arena, &t.io.lines,
                   S8("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}"));
    str8_list_push(
        arena, &t.io.lines,
        S8("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":"
           "\"agente_perfil\",\"arguments\":{\"perfil\":\"completo\"}}}"));
    str8_list_push(
        arena, &t.io.lines,
        S8("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":"
           "\"copia\"}}"));
    for (u32 i = 0; i < ARRAY_COUNT(calls); i++) {
        str8_list_push(
            arena, &t.io.lines,
            str8_fmt(
                arena,
                "{\"jsonrpc\":\"2.0\",\"id\":%u,\"method\":\"tools/call\",\"params\":{\"name\":"
                "\"dia_definir\",\"arguments\":{\"argumentos\":[%.*s]}}}",
                4u + i, (int) jsql(arena, "SELECT json_quote(?1)", calls[i]).len,
                jsql(arena, "SELECT json_quote(?1)", calls[i]).data));
    }
    t.io.next_line = t.io.lines.first;
    CHECK_EQ_INT(RUN(&t, "mcp", "--restrito"), 0);
    Str8List lines = {};
    for (Str8 rest = t.out; rest.len > 0;) {
        u64 nl = ag_find(rest, S8("\n"));
        if (nl == UINT64_MAX) {
            break;
        }
        str8_list_push(arena, &lines, str8_prefix(rest, nl));
        rest = str8_skip(rest, nl + 1);
    }
    CHECK_EQ_INT(lines.count, 6);
    if (lines.count == 6) {
        Str8Node *n = lines.first;
        u32 op_count = 0;
        const Ag_Op *ops = ag_ops(&op_count);
        u32 shown = 0;
        for (u32 i = 0; i < op_count; i++) {
            shown += !ops[i].owner_only && strcmp(ops[i].name, "mcp") != 0;
        }
        CHECK_STR8(jsql(arena, "SELECT json_array_length(?1, '$.result.tools')", n->string),
                   str8_fmt(arena, "%u", shown));
        CHECK_STR8(jsql(arena,
                        "SELECT count(*) FROM json_each(?1, '$.result.tools') WHERE value ->> "
                        "'$.name' IN ('agente_registrar', 'agente_perfil', 'agente_testar', "
                        "'assistente_rodar', 'assistente_enviar', 'copia')",
                        n->string),
                   S8("0"));
        n = n->next;
        for (u32 i = 0; i < 2; i++, n = n->next) {
            CHECK_STR8(jq(arena, n->string, "$.error.code"), S8("-32602"));
        }
        CHECK_STR8(jq(arena, n->string, "$.result.isError"), S8("0"));
        n = n->next;
        for (u32 i = 0; i < 2; i++, n = n->next) {
            CHECK_STR8(jq(arena, n->string, "$.result.isError"), S8("1"));
            CHECK(test_contains(jq(arena, n->string, "$.result.content[0].text"),
                                "só lê arquivos da pasta do banco"));
        }
    }
    // O servidor completo lê o de fora (o restrito é uma escolha de quem o inicia).
    t.io.lines = (Str8List) {};
    str8_list_push(
        arena, &t.io.lines,
        str8_fmt(arena,
                 "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":"
                 "\"validar\",\"arguments\":{\"argumentos\":[%.*s]}}}",
                 (int) jsql(arena, "SELECT json_quote(?1)", away).len,
                 jsql(arena, "SELECT json_quote(?1)", away).data));
    t.io.next_line = t.io.lines.first;
    CHECK_EQ_INT(RUN(&t, "mcp"), 0);
    CHECK(!test_contains(t.out, "só lê arquivos da pasta do banco"));
    test_remove_tree(arena, outside);
    test_remove_tree(arena, dir);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}

// As fronteiras do MCP restrito que estavam abertas, cada uma pela chamada de um agente: o `dia
// definir` com um arquivo de notas que só cita o nome do formato do cronograma num título (a
// importação, que reconhece o formato de verdade, lia os arquivos citados a partir da pasta do
// servidor); um link de fora apontando para dentro (os arquivos citados vinham da pasta do link: no
// código de antes, a nota entrava com o segredo de fora); a pasta irmã cujo nome continua com uma
// barra invertida (no POSIX, um caractere do nome: passava como dentro); e o `brain preparar` com
// uma pasta do brain que é um link para fora (a cópia gravava lá).
#ifndef _WIN32
static Str8 test_mcp_call(Arena *arena, u32 id, const char *name, Str8 argument)
{
    Str8 quoted = jsql(arena, "SELECT json_quote(?1)", argument);
    return str8_fmt(arena,
                    "{\"jsonrpc\":\"2.0\",\"id\":%u,\"method\":\"tools/call\",\"params\":{\"name\":"
                    "\"%s\",\"arguments\":{\"argumentos\":[%.*s]}}}",
                    id, name, (int) quoted.len, (const char *) quoted.data);
}

TEST(test_mcp_fronteiras)
{
    Arena *arena = arena_create(MB(32));
    Test t = test_begin(arena, "mcp-fronteiras");
    test_import_all(&t);
    setenv("MENTORIA_BRAIN", str8_to_cstr(arena, test_abs(arena, "brain")), 1);
    Str8 dir = test_temp_dir(arena);
    Str8 outside = str8_fmt(arena, "%.*s-fronteira", (int) dir.len, (const char *) dir.data);
    Str8 sibling = str8_fmt(arena, "%.*s\\fora", (int) dir.len, (const char *) dir.data);
    Str8 error = {};
    CHECK(file_make_dirs(arena, str8_fmt(arena, "%.*s/brain", (int) dir.len, dir.data), &error));
    CHECK(file_make_dirs(arena, str8_fmt(arena, "%.*s/api", (int) outside.len, outside.data),
                         &error));
    CHECK(file_make_dirs(arena, sibling, &error));
    // Uma nota que cita segredo.md, que só existe fora (e na pasta irmã).
    Str8 notes = S8("{\"formato\":\"concurseiro-notas\",\"versao\":1,\"lote\":{\"chave\":"
                    "\"fronteira\",\"autor\":\"codex\",\"escrito_em\":\"2026-11-20 08:00:00\"},"
                    "\"notas\":[{\"chave\":\"fronteira\",\"tipo\":\"base\",\"titulo\":"
                    "\"concurseiro-cronograma\",\"itens\":[{\"item\":\"concordia-2026/"
                    "analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/"
                    "crase\",\"principal\":true}],\"arquivo\":\"segredo.md\"}]}");
    Str8 inside = str8_fmt(arena, "%.*s/brain/notas.json", (int) dir.len, (const char *) dir.data);
    Str8 link = str8_fmt(arena, "%.*s/notas.json", (int) outside.len, (const char *) outside.data);
    Str8 beside =
        str8_fmt(arena, "%.*s/notas.json", (int) sibling.len, (const char *) sibling.data);
    CHECK(file_write_atomic(arena, inside, notes, &error));
    CHECK(file_write_atomic(arena, beside, notes, &error));
    CHECK(file_write_atomic(arena,
                            str8_fmt(arena, "%.*s/segredo.md", (int) outside.len, outside.data),
                            S8("SEGREDO de fora\n"), &error));
    CHECK(file_write_atomic(arena,
                            str8_fmt(arena, "%.*s/segredo.md", (int) sibling.len, sibling.data),
                            S8("SEGREDO da irmã\n"), &error));
    CHECK(symlink(str8_to_cstr(arena, inside), str8_to_cstr(arena, link)) == 0);
    Str8 api = str8_fmt(arena, "%.*s/brain/API", (int) dir.len, (const char *) dir.data);
    CHECK(symlink(str8_to_cstr(arena, str8_fmt(arena, "%.*s/api", (int) outside.len, outside.data)),
                  str8_to_cstr(arena, api)) == 0);
    str8_list_push(arena, &t.io.lines, test_mcp_call(arena, 1, "dia_definir", inside));
    str8_list_push(arena, &t.io.lines, test_mcp_call(arena, 2, "importar", link));
    str8_list_push(arena, &t.io.lines, test_mcp_call(arena, 3, "importar", beside));
    str8_list_push(arena, &t.io.lines,
                   S8("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{"
                      "\"name\":\"brain_preparar\"}}"));
    t.io.next_line = t.io.lines.first;
    CHECK_EQ_INT(RUN(&t, "mcp", "--restrito"), 0);
    Str8 answers[4] = {};
    u32 count = 0;
    for (Str8 rest = t.out; rest.len > 0 && count < ARRAY_COUNT(answers);) {
        u64 nl = ag_find(rest, S8("\n"));
        if (nl == UINT64_MAX) {
            break;
        }
        answers[count++] = jq(arena, str8_prefix(rest, nl), "$.result.content[0].text");
        rest = str8_skip(rest, nl + 1);
    }
    CHECK_EQ_INT(count, 4);
    CHECK(test_contains(answers[0], "dia definir só grava arquivos do formato"));
    CHECK(test_contains(answers[1], "segredo.md") && !test_contains(answers[1], "\"ok\":true"));
    CHECK(test_contains(answers[2], "só lê arquivos da pasta do banco"));
    CHECK(test_contains(answers[3], "é um link que sai dele"));
    // Nada de fora entrou no banco, e nada foi gravado fora.
    CHECK_EQ_INT(RUN(&t, "sql", "SELECT count(*) FROM v_nota WHERE chave = 'fronteira'"), 0);
    CHECK_STR8(jq(arena, t.out, "$.dados.linhas[0][0]"), S8("0"));
    Str8List names = {};
    CHECK(file_list_dir(arena, str8_fmt(arena, "%.*s/api", (int) outside.len, outside.data), &names,
                        &error));
    CHECK_EQ_INT(names.count, 0);
    unsetenv("MENTORIA_BRAIN");
    test_remove_tree(arena, outside);
    test_remove_tree(arena, sibling);
    test_remove_tree(arena, dir);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}
#endif

// Os marcadores do PDF (ag_pdf_fix_outline): o título que o Chromium repete num marcador (inteiro,
// ou o texto depois do número) volta a ser um, com espaços no lugar da repetição (o tamanho não
// muda), também em UTF-16 e com escapes; o título do documento, um texto sem repetição e uma
// repetição curta ou no meio de uma palavra ficam como estão.
TEST(test_material_pdf_marcadores)
{
    char pdf[] =
        "1 0 obj\n<</Title (TituloTitulo)\n/Creator (x)>>\nendobj\n"
        "2 0 obj\n<</Title (As tabelasAs tabelas)\n/Dest [3 0 R]\n/Parent 9 0 R>>\nendobj\n"
        "4 0 obj\n<</Title <FEFF004F0073002000ED0063006F006E00650073004F0073002000ED"
        "0063006F006E00650073>\n/Parent 9 0 R>>\nendobj\n"
        "5 0 obj\n<</Title (Os blocos)\n/Parent 9 0 R>>\nendobj\n"
        "6 0 obj\n<</Title (a\\\\a\\\\)\n/Parent 9 0 R>>\nendobj\n"
        "7 0 obj\n<</Title (\\(x\\)\\(x\\))\n/Parent 9 0 R>>\nendobj\n"
        "8 0 obj\n<</Title (1.3 RecupereRecupere)\n/Parent 9 0 R>>\nendobj\n"
        "10 0 obj\n<</Title (Saara)\n/Parent 9 0 R>>\nendobj\n"
        "11 0 obj\n<</Title (Ana anana)\n/Parent 9 0 R>>\nendobj\n";
    u64 len = strlen(pdf);
    CHECK_EQ_INT((int) ag_pdf_fix_outline((u8 *) pdf, len), 5);
    CHECK_EQ_INT((int) strlen(pdf), (int) len);
    CHECK(strstr(pdf, "(TituloTitulo)") != nullptr);
    CHECK(strstr(pdf, "(As tabelas          )") != nullptr);
    CHECK(
        strstr(pdf,
               "<FEFF004F0073002000ED0063006F006E00650073002000200020002000200020002000200020>") !=
        nullptr);
    CHECK(strstr(pdf, "(Os blocos)") != nullptr);
    CHECK(strstr(pdf, "(a\\\\   )") != nullptr);
    CHECK(strstr(pdf, "(\\(x\\)     )") != nullptr);
    CHECK(strstr(pdf, "(1.3 Recupere        )") != nullptr);
    CHECK(strstr(pdf, "(Saara)") != nullptr);     // a repetição curta, no meio da palavra, fica
    CHECK(strstr(pdf, "(Ana anana)") != nullptr); // "anana" não começa num espaço repetido
}

// material pdf (agente_material.c): o material.html do brain vira os PDFs em brain/materiais pelo
// navegador (aqui um falso, que guarda o HTML que recebeu e grava um PDF mínimo), nas versões clara
// (<chave>.pdf, o link do cadastro) e escura (<chave>.escuro.pdf), ou só na de --tema; o HTML
// impresso começa pelo tema, pela política de segurança e pelo desenho, o título vai escapado no
// cabeçalho e os .css da pasta do material entram (o com o nome de um módulo ou de um tema no lugar
// dele). Os erros: a chave inválida, o HTML que falta, o navegador que falha e o que não existe.
#ifndef _WIN32
TEST(test_material_pdf)
{
    Arena *arena = arena_create(MB(64));
    Test t = test_begin(arena, "material-pdf");
    test_import_all(&t);
    setenv("MENTORIA_BRAIN", str8_to_cstr(arena, test_abs(arena, "brain")), 1);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "Chave_Ruim"), AG_USO);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-sem-html"), AG_NAO_ENCONTRADO);
    CHECK(test_contains(t.out, "materiais/ce-sem-html/material.html"));
    CHECK_EQ_INT(RUN(&t, "brain", "preparar"), 0);
    Str8 brain = jq(arena, t.out, "$.resultado.brain");
    Str8 error = {};
    Str8 folder = str8_fmt(arena, "%.*s/materiais/ce-teste", (int) brain.len, brain.data);
    CHECK(file_make_dirs(arena, folder, &error));
    CHECK(file_write_atomic(
        arena, str8_fmt(arena, "%.*s/material.html", (int) folder.len, folder.data),
        S8("\xEF\xBB\xBF <!DOCTYPE html>\n<html lang=\"pt-BR\"><head><title>Prazo \"curto\" "
           "</style> a\\b</title></head><body><p>CONTEUDO-DO-MATERIAL</p></body></html>\n"),
        &error));
    // Os estilos do agente: um a mais, um no lugar de um módulo e um no lugar do tema escuro.
    CHECK(file_write_atomic(arena, str8_fmt(arena, "%.*s/meu.css", (int) folder.len, folder.data),
                            S8(".ESTILO-A-MAIS{}"), &error));
    CHECK(file_write_atomic(arena,
                            str8_fmt(arena, "%.*s/05-marcacoes.css", (int) folder.len, folder.data),
                            S8(".MODULO-TROCADO{}"), &error));
    CHECK(file_write_atomic(arena,
                            str8_fmt(arena, "%.*s/escuro.css", (int) folder.len, folder.data),
                            S8(".TEMA-TROCADO{}"), &error));
    // O navegador falso: guarda o HTML que recebeu (o endereço file:// decodificado), com o nome
    // dele, e grava o PDF.
    Str8 dir = test_temp_dir(arena);
    Str8 fake = str8_fmt(arena, "%.*s/navegador.sh", (int) dir.len, dir.data);
    CHECK(file_write_atomic(
        arena, fake,
        str8_fmt(
            arena,
            "#!/bin/bash\n"
            "for a in \"$@\"; do case \"$a\" in --print-to-pdf=*) out=\"${a#--print-to-pdf=}\";; "
            "file://*) url=\"${a#file://}\";; esac; done\n"
            "html=\"$(printf '%%b' \"${url//%%/\\\\x}\")\"\n"
            "cp \"$html\" '%.*s/'\"$(basename \"$html\")\"\n"
            "[ -n \"$FALHAR\" ] && { echo 'quebrou' >&2; exit 3; }\n"
            "printf '%%%%PDF-1.4\\n1 0 obj\\n<< /Type /Page >>\\nendobj\\n' > \"$out\"\n",
            (int) dir.len, dir.data),
        &error));
    CHECK(file_set_executable(arena, fake, &error));
    setenv("MENTORIA_NAVEGADOR", str8_to_cstr(arena, fake), 1);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-teste"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.link"), S8("materiais/ce-teste.pdf"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.versoes[0].tema"), S8("claro"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.versoes[0].paginas"), S8("1"));
    CHECK_STR8(jq(arena, t.out, "$.resultado.versoes[1].tema"), S8("escuro"));
    CHECK(test_contains(jq(arena, t.out, "$.resultado.versoes[1].pdf"), "ce-teste.escuro.pdf"));
    CHECK(test_contains(jq(arena, t.out, "$.resultado.aviso"), "faltam fontes do modelo"));
    Str8 pdf = {};
    Str8 light_pdf = str8_fmt(arena, "%.*s/materiais/ce-teste.pdf", (int) brain.len, brain.data);
    Str8 dark_pdf =
        str8_fmt(arena, "%.*s/materiais/ce-teste.escuro.pdf", (int) brain.len, brain.data);
    CHECK(file_read_all(arena, light_pdf, MB(1), &pdf, &error) &&
          str8_starts_with(pdf, S8("%PDF-")));
    CHECK(file_read_all(arena, dark_pdf, MB(1), &pdf, &error) &&
          str8_starts_with(pdf, S8("%PDF-")));
    Str8 light = {};
    Str8 dark = {};
    CHECK(file_read_all(arena, str8_fmt(arena, "%.*s/ce-teste.claro.html", (int) dir.len, dir.data),
                        MB(8), &light, &error));
    CHECK(file_read_all(arena,
                        str8_fmt(arena, "%.*s/ce-teste.escuro.html", (int) dir.len, dir.data),
                        MB(8), &dark, &error));
    CHECK(str8_starts_with(light, S8("<!DOCTYPE html><html data-tema=\"claro\"><meta "
                                     "charset=\"utf-8\"><meta http-equiv=\"Content-Security-"
                                     "Policy\" content=\"default-src 'none';")));
    CHECK(str8_starts_with(dark, S8("<!DOCTYPE html><html data-tema=\"escuro\">")));
    CHECK(test_contains(light, "content:\"Prazo \\\"curto\\\" \\3c /style\\3e  a\\\\b\""));
    CHECK(test_contains(light, "CONTEUDO-DO-MATERIAL"));
    CHECK(str8_find(light, S8("<!DOCTYPE"), 1) >= light.len); // o doctype do material saiu
    // O tema de cada versão (o escuro, trocado pelo do agente), os módulos (o 05, trocado) e o
    // estilo a mais nas duas.
    CHECK(test_contains(light, "color-scheme: light"));
    CHECK(!test_contains(light, ".TEMA-TROCADO"));
    CHECK(test_contains(dark, ".TEMA-TROCADO") && !test_contains(dark, "color-scheme: dark"));
    CHECK(test_contains(light, "01-base.css") && test_contains(dark, "10-impressao.css"));
    CHECK(test_contains(light, ".MODULO-TROCADO") && !test_contains(light, "05-marcacoes.css —"));
    CHECK(test_contains(light, ".ESTILO-A-MAIS") && test_contains(dark, ".ESTILO-A-MAIS"));
    // O HTML impresso não fica.
    FileInfo info = {};
    CHECK(file_info(arena,
                    str8_fmt(arena, "%.*s/materiais/.impressao/ce-teste.claro.html",
                             (int) brain.len, brain.data),
                    &info, &error) &&
          info.kind == FILE_KIND_MISSING);
    // Só a escura: a clara, de antes, sai (ficaria velha).
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-teste", "--tema", "escuro"), 0);
    CHECK_STR8(jq(arena, t.out, "$.resultado.versoes[0].tema"), S8("escuro"));
    CHECK(file_info(arena, light_pdf, &info, &error) && info.kind == FILE_KIND_MISSING);
    CHECK(file_info(arena, dark_pdf, &info, &error) && info.kind == FILE_KIND_REGULAR);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-teste", "--tema", "cinza"), AG_USO);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-teste"), 0);
    // O navegador que falha: o erro com o que ele disse, e os PDFs de antes ficam.
    setenv("FALHAR", "1", 1);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-teste"), AG_BANCO);
    CHECK(test_contains(t.out, "quebrou") && test_contains(t.out, "a versão claro"));
    unsetenv("FALHAR");
    CHECK(file_read_all(arena, light_pdf, MB(1), &pdf, &error) &&
          str8_starts_with(pdf, S8("%PDF-")));
    CHECK(file_read_all(arena, dark_pdf, MB(1), &pdf, &error) &&
          str8_starts_with(pdf, S8("%PDF-")));
    // Nenhum navegador: nem a variável, nem um Chromium no PATH.
    unsetenv("MENTORIA_NAVEGADOR");
    const char *path = getenv("PATH");
    Str8 saved = str8_copy(arena, str8_cstr(path != nullptr ? path : ""));
    setenv("PATH", str8_to_cstr(arena, dir), 1);
    CHECK_EQ_INT(RUN(&t, "material", "pdf", "ce-teste"), AG_NAO_ENCONTRADO);
    CHECK(test_contains(t.out, "MENTORIA_NAVEGADOR"));
    setenv("PATH", str8_to_cstr(arena, saved), 1);
    unsetenv("MENTORIA_BRAIN");
    test_remove_tree(arena, dir);
    arena_destroy(t.io.arena);
    arena_destroy(arena);
}
#endif

// O corpus mínimo do fuzzer das importações (tests/fuzz/importar/), repassado pelo alvo dele num
// banco com o edital de verdade: cada entrada que o fuzzer guardou vira teste de regressão.
typedef struct TestFuzzImport {
    Db *db;
    Arena *arena;
} TestFuzzImport;

static void test_fuzz_importar_one(void *user, const u8 *data, u64 size)
{
    TestFuzzImport *f = user;
    fuzz_importar_input(f->db, f->arena, data, size);
}

TEST(test_fuzz_corpus_importar)
{
    TestFuzzImport f = {.arena = arena_create(MB(8))};
    Str8 error = {0};
    Str8 edital = {0};
    f.db = db_open(f.arena, S8(":memory:"), &error);
    ASSERT(f.db != nullptr);
    CHECK(file_read_all(f.arena, S8(EDITAL_PATH), MB(8), &edital, &error));
    CHECK(db_import_edital(f.db, f.arena, edital, nullptr, &error));
    CHECK(fuzz_corpus_replay(f.arena, "tests/fuzz/importar", test_fuzz_importar_one, &f) >= 10);
    db_close(f.db);
    arena_destroy(f.arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a inicialização vem antes de tudo.
    if (sqlite3_initialize() != SQLITE_OK || sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_agente: não foi possível preparar o SQLite\n");
        return 1;
    }
    RUN_TEST(test_discovery);
    RUN_TEST(test_usage_errors);
    RUN_TEST(test_new_database);
    RUN_TEST(test_import);
    RUN_TEST(test_import_three_errors);
    RUN_TEST(test_pagination);
    RUN_TEST(test_pagination_undated_simulados);
    RUN_TEST(test_filters_and_fields);
    RUN_TEST(test_indicators);
    RUN_TEST(test_volume_agente);
    RUN_TEST(test_other_cargo);
    RUN_TEST(test_sql_readonly);
    RUN_TEST(test_sql_deep);
    RUN_TEST(test_busy);
    RUN_TEST(test_changes_actors);
    RUN_TEST(test_topic_marks);
    RUN_TEST(test_show);
    RUN_TEST(test_requests);
    RUN_TEST(test_conferir);
    RUN_TEST(test_schedule);
    RUN_TEST(test_antecipar);
    RUN_TEST(test_realocar);
    RUN_TEST(test_maintenance);
    RUN_TEST(test_discursivas);
    RUN_TEST(test_catalogo);
    RUN_TEST(test_personalizacao_ops);
    RUN_TEST(test_notifications_ops);
#ifndef _WIN32
    RUN_TEST(test_assistente);
#else
    RUN_TEST(test_assistente_cmd);
#endif
    RUN_TEST(test_json_ascii);
    RUN_TEST(test_failure_codes);
    RUN_TEST(test_mcp);
    RUN_TEST(test_mcp_refusals);
    RUN_TEST(test_mcp_restrito);
#ifndef _WIN32
    RUN_TEST(test_mcp_fronteiras);
    RUN_TEST(test_material_pdf);
#endif
    RUN_TEST(test_material_pdf_marcadores);
    RUN_TEST(test_fuzz_corpus_importar);
    sqlite3_close(test_sql);
    Arena *cleanup = arena_create(MB(1));
    test_remove_tree(cleanup, test_temp_dir(cleanup));
    arena_destroy(cleanup);
    fprintf(stderr, "test_agente: %d verificações, %d falhas\n", test_check_count,
            test_failure_count);
    return test_failure_count == 0 ? 0 : 1;
}
