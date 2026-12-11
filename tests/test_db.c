// test_db.c — testes do módulo db: o edital real, a reimportação, as marcações em lote, os
// grupos abertos, o banco em arquivo (reaberto, de versão mais nova, de outro programa, lixo,
// truncado e corrompido), uma tabela de JSON inválidos (um caso por regra, com o caminho e a
// mensagem), os limites, as sessões de foco e as preferências.
//
// O módulo entra inteiro (build em unidade única), então os testes também alcançam a conexão
// por dentro (Db.conn) para simular um banco editado à mão. Os JSON pequenos são escritos com
// aspas simples, trocadas por aspas duplas em test_json, para caberem legíveis numa string C.
// Arquivos temporários ficam na pasta temporária do sistema, com o número do processo no nome
// (agentes rodam os testes em paralelo), e são apagados no fim de cada teste.

// A espera da abertura por um banco travado (DB_BUSY_TIMEOUT_OPEN_MS), encurtada: o teste dela
// não espera segundos.
#define DB_BUSY_TIMEOUT_OPEN_MS 900

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c" // o db confere as imagens das notas
#include "db/db.c"

#include "test.h"
#include "test_relatorio.inc"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>   // clock
#include <unistd.h> // getpid (o mingw-w64 também tem), geteuid
#ifdef _WIN32
#    include <direct.h> // _wrmdir (test_remove_dir)
#else
#    include <sys/stat.h> // chmod (o arquivo só de leitura)
#endif

static const u8 test_edital_real_data[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const Str8 test_edital_real = {test_edital_real_data, sizeof(test_edital_real_data)};

#define TEST_CARGO_REAL "concordia-2026/analista-gestao-administrativa"

// Conexão do SQLite à parte, só para montar entradas (json_set) e mexer em arquivos de fora.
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

// Um edital pequeno: e1/c1 com m1 (grupo g1 com a e b; folha c) e m2 (matéria marcável direto).
#define TEST_EDITAL_TOPO                                                                      \
    "{'formato':'concurseiro-edital','versao':1,"                                             \
    "'edital':{'chave':'e1','orgao':'Prefeitura de Teste','numero':'1/2026','banca':'Banca'," \
    "'publicado_em':'2026-01-10','prova_em':'2026-03-01','fonte':'edital.pdf'},"              \
    "'cargo':{'chave':'c1','nome':'Cargo Um'},"

static const char TEST_EDITAL_PEQUENO[] = TEST_EDITAL_TOPO
    "'materias':["
    "{'chave':'m1','nome':'Matéria Um','questoes':10,'valor_centesimos':50,'itens':["
    "{'chave':'g1','nome':'Grupo','itens':[{'chave':'a','nome':'A'},{'chave':'b','nome':'B'}]},"
    "{'chave':'c','nome':'C'}]},"
    "{'chave':'m2','nome':'Matéria Dois'}]}";

// Troca (json_set) ou apaga (value nullptr: json_remove) um valor de `json` pelo SQLite.
static Str8 test_json_edit(Arena *arena, Str8 json, const char *path, const char *value)
{
    const char *sql =
        value != nullptr ? "SELECT json_set(?1, ?2, json(?3))" : "SELECT json_remove(?1, ?2)";
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(test_sql, sql, -1, 0, &stmt, nullptr);
    ASSERT(rc == SQLITE_OK);
    db_bind_text(stmt, 1, json);
    db_bind_text(stmt, 2, str8_cstr(path));
    if (value != nullptr) {
        db_bind_text(stmt, 3, str8_cstr(value));
    }
    rc = sqlite3_step(stmt);
    ASSERT(rc == SQLITE_ROW);
    Str8 out = str8_copy(arena, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    return out;
}

static Db *test_open_memory(Arena *arena)
{
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        fprintf(stderr, "    db_open: %.*s\n", (int) error.len, (const char *) error.data);
    }
    return db;
}

static bool test_import(Db *db, Arena *arena, Str8 json, Db_ImportStats *stats)
{
    Str8 error = {};
    bool ok = db_import_edital(db, arena, json, stats, &error);
    CHECK(ok);
    CHECK_EQ_INT(error.len, 0);
    if (!ok) {
        fprintf(stderr, "    db_import_edital: %.*s\n", (int) error.len, (const char *) error.data);
    }
    return ok;
}

static Db_Cargo test_load(Db *db, Arena *arena)
{
    Db_Cargo cargo = {};
    Str8 error = {};
    bool ok = db_load_cargo(db, arena, &cargo, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_load_cargo: %.*s\n", (int) error.len, (const char *) error.data);
    }
    return cargo;
}

static Db_Item *test_find_in(Db_Item *items, u32 count, Str8 key)
{
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(items[i].key, key)) {
            return &items[i];
        }
        Db_Item *found = test_find_in(items[i].children, items[i].child_count, key);
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

static Db_Item *test_find(Db_Cargo *cargo, const char *key)
{
    Db_Item *item = test_find_in(cargo->materias, cargo->materia_count, str8_cstr(key));
    CHECK(item != nullptr);
    if (item == nullptr) {
        fprintf(stderr, "    item não encontrado: %s\n", key);
    }
    return item;
}

static bool test_set_done(Db *db, Arena *arena, const char *key, bool done, const char *date)
{
    Str8 keys[] = {str8_cstr(key)};
    Str8 error = {};
    bool ok = db_set_done(db, arena, keys, 1, done, str8_cstr(date), &error);
    if (!ok) {
        fprintf(stderr, "    db_set_done: %.*s\n", (int) error.len, (const char *) error.data);
    }
    return ok;
}

// Confere, recursivamente, as contagens da subárvore e que nenhum item foi tocado: tudo
// pendente, grupos sem estado de aberto. Devolve a maior profundidade.
static u32 test_check_fresh(const Db_Item *item, u32 depth)
{
    if (item->child_count == 0) {
        CHECK(!item->done);
        CHECK_EQ_INT(item->done_on.len, 0);
        CHECK_EQ_INT(item->leaf_count, 1);
        CHECK_EQ_INT(item->done_count, 0);
        return depth;
    }
    CHECK_EQ_INT(item->open, -1);
    u32 leaves = 0;
    u32 deepest = depth;
    for (u32 i = 0; i < item->child_count; i++) {
        const Db_Item *child = &item->children[i];
        CHECK(str8_starts_with(child->key, item->key));
        leaves += child->leaf_count;
        deepest = MAX(deepest, test_check_fresh(child, depth + 1));
    }
    CHECK_EQ_INT(item->leaf_count, leaves);
    CHECK_EQ_INT(item->done_count, 0);
    return deepest;
}

// As chaves da árvore em pré-ordem, numa lista.
static void test_collect_keys(Arena *arena, const Db_Item *items, u32 count, Str8List *out)
{
    for (u32 i = 0; i < count; i++) {
        str8_list_push(arena, out, items[i].key);
        test_collect_keys(arena, items[i].children, items[i].child_count, out);
    }
}

// ---- Arquivos temporários ---------------------------------------------------------------------

static Str8 test_temp_dir(void)
{
    const char *names[] = {"TMPDIR", "TEMP", "TMP"};
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        const char *dir = getenv(names[i]);
        if (dir != nullptr && dir[0] != '\0') {
            return str8_cstr(dir);
        }
    }
    return S8("/tmp");
}

// "<pasta temporária>/concurseiro-test-db-<pid>-<nome>.db"
static Str8 test_temp_path(Arena *arena, const char *name)
{
    Str8 dir = test_temp_dir();
    return str8_fmt(arena, "%.*s/concurseiro-test-db-%d-%s.db", (int) dir.len,
                    (const char *) dir.data, (int) getpid(), name);
}

// Apaga o banco e os arquivos que o SQLite cria ao lado dele.
static void test_remove_db(Arena *arena, Str8 path)
{
    const char *suffixes[] = {"", "-wal", "-shm", "-journal"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        Str8 error = {};
        CHECK(file_delete(
            arena, str8_fmt(arena, "%.*s%s", (int) path.len, (const char *) path.data, suffixes[i]),
            &error));
    }
}

// O arquivo inteiro, pelo caminho UTF-8 (base_file: no Windows, pelas APIs largas).
static Str8 test_read_file(Arena *arena, Str8 path)
{
    Str8 data = {};
    Str8 error = {};
    bool ok = file_read_all(arena, path, MB(64), &data, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    file_read_all: %.*s\n", (int) error.len, (const char *) error.data);
    }
    return data;
}

static void test_write_file(Arena *arena, Str8 path, Str8 data)
{
    Str8 error = {};
    bool ok = file_write_atomic(arena, path, data, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    file_write_atomic: %.*s\n", (int) error.len,
                (const char *) error.data);
    }
}

// Apaga a pasta vazia `path` (base_file não apaga pastas: só os testes precisam).
static bool test_remove_dir(Arena *arena, Str8 path)
{
#ifdef _WIN32
    // As APIs largas, como base_file: UTF-8 → UTF-16 (nunca mais unidades que bytes).
    wchar_t *wide = PUSH_ARRAY(arena, wchar_t, path.len + 1u);
    u64 n = 0;
    for (u64 i = 0; i < path.len;) {
        UTF8Decode decoded = utf8_decode(path.data + i, path.len - i);
        u32 c = decoded.codepoint;
        if (c >= 0x10000u) {
            wide[n++] = (wchar_t) (0xD800u + ((c - 0x10000u) >> 10));
            wide[n++] = (wchar_t) (0xDC00u + ((c - 0x10000u) & 0x3FFu));
        } else {
            wide[n++] = (wchar_t) c;
        }
        i += decoded.size;
    }
    return _wrmdir(wide) == 0;
#else
    return rmdir(str8_to_cstr(arena, path)) == 0;
#endif
}

// Roda SQL fixo direto no arquivo, sem passar pelo módulo (um agente com o sqlite3).
static void test_raw_exec(Arena *arena, Str8 path, const char *sql)
{
    sqlite3 *conn = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &conn,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    CHECK_EQ_INT(rc, SQLITE_OK);
    if (rc == SQLITE_OK) {
        rc = sqlite3_exec(conn, sql, nullptr, nullptr, nullptr);
        CHECK_EQ_INT(rc, SQLITE_OK);
        if (rc != SQLITE_OK) {
            fprintf(stderr, "    %s\n", sqlite3_errmsg(conn));
        }
    }
    CHECK_EQ_INT(sqlite3_close(conn), SQLITE_OK);
}

// ---- O edital real ---------------------------------------------------------------------------

TEST(test_real_edital)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_ImportStats stats = {};
    if (test_import(db, arena, test_edital_real, &stats)) {
        CHECK_STR8(stats.cargo_key, S8(TEST_CARGO_REAL));
        CHECK_STR8(stats.cargo_name, S8("Analista de Gestão Administrativa"));
        CHECK_EQ_INT(stats.materias, 4);
        CHECK_EQ_INT(stats.itens, 210);
        CHECK_EQ_INT(stats.folhas, 164);
    }

    Db_Cargo cargo = test_load(db, arena);
    CHECK_STR8(cargo.key, S8(TEST_CARGO_REAL));
    CHECK_STR8(cargo.name, S8("Analista de Gestão Administrativa"));
    CHECK_STR8(cargo.orgao, S8("Município de Concórdia (SC)"));
    CHECK_STR8(cargo.edital_numero, S8("001/2026"));
    CHECK_STR8(cargo.banca, S8("FEPESE"));
    CHECK_STR8(cargo.prova_em, S8("2027-01-31"));
    CHECK(!cargo.prova_confirmada); // o arquivo não diz: data provável
    CHECK_EQ_INT(cargo.min_score_cents, 500);
    CHECK_EQ_INT(cargo.leaf_count, 164);
    CHECK_EQ_INT(cargo.done_count, 0);
    CHECK_EQ_INT(cargo.materia_count, 4);
    if (cargo.materia_count != 4) {
        db_close(db);
        arena_destroy(arena);
        return;
    }

    // As matérias na ordem do edital, com ícone, questões e valor; somam 10,00 pontos.
    struct {
        const char *key, *name, *icon;
        i32 questions, value_cents;
        u32 children, direct_leaves;
    } expected[] = {
        {TEST_CARGO_REAL "/lingua-portuguesa", "Língua Portuguesa", "feather-pointed", 10, 30, 7,
         0},
        {TEST_CARGO_REAL "/conhecimentos-gerais", "Conhecimentos Gerais", "earth-americas", 5, 25,
         7, 1},
        {TEST_CARGO_REAL "/raciocinio-logico", "Raciocínio Lógico", "calculator", 5, 25, 4, 0},
        {TEST_CARGO_REAL "/conhecimentos-especificos", "Conhecimentos Específicos",
         "scale-balanced", 15, 30, 10, 0},
    };
    i64 points = 0;
    u32 items = 0;
    u32 deepest = 0;
    for (u32 i = 0; i < 4; i++) {
        Db_Item *m = &cargo.materias[i];
        CHECK_STR8(m->key, str8_cstr(expected[i].key));
        CHECK_STR8(m->name, str8_cstr(expected[i].name));
        CHECK_STR8(m->icon, str8_cstr(expected[i].icon));
        CHECK_EQ_INT(m->questions, expected[i].questions);
        CHECK_EQ_INT(m->value_cents, expected[i].value_cents);
        CHECK_EQ_INT(m->child_count, expected[i].children);
        u32 direct = 0;
        for (u32 c = 0; c < m->child_count; c++) {
            direct += m->children[c].child_count == 0 ? 1u : 0u;
            CHECK_EQ_INT(m->children[c].questions, -1);
            CHECK_EQ_INT(m->children[c].value_cents, -1);
            CHECK_EQ_INT(m->children[c].icon.len, 0);
        }
        CHECK_EQ_INT(direct, expected[i].direct_leaves);
        points += (i64) m->questions * m->value_cents;
        deepest = MAX(deepest, test_check_fresh(m, 1));
        Str8List keys = {};
        test_collect_keys(arena, m, 1, &keys);
        items += (u32) keys.count;
    }
    CHECK_EQ_INT(points, 1000);
    CHECK_EQ_INT(items, 210);
    CHECK_EQ_INT(deepest, 4);

    // Ordem do arquivo, notas e a árvore de Conhecimentos Específicos.
    // Os assuntos de estudo que agrupam a lista corrida do edital levam a nota que diz isso.
    Db_Item *lp = &cargo.materias[0];
    Db_Item *leitura = lp->child_count > 0 ? &lp->children[0] : nullptr;
    if (leitura != nullptr && leitura->child_count >= 2) {
        CHECK_STR8(leitura->key, S8(TEST_CARGO_REAL "/lingua-portuguesa/leitura-interpretacao"));
        CHECK_STR8(leitura->name, S8("Leitura e interpretação"));
        CHECK_STR8(leitura->note,
                   S8("Itens agrupados para estudo; no edital, aparecem sem subdivisão."));
        CHECK_STR8(leitura->children[0].key,
                   S8(TEST_CARGO_REAL
                      "/lingua-portuguesa/leitura-interpretacao/compreensao-interpretacao"));
        CHECK_STR8(leitura->children[1].name, S8("Tipologia textual"));
    }
    Db_Item *redacao = test_find(&cargo, TEST_CARGO_REAL "/lingua-portuguesa/redacao-oficial");
    if (redacao != nullptr) {
        CHECK_STR8(redacao->note,
                   S8("Conforme o Manual de Redação da Presidência da República vigente."));
    }
    CHECK_EQ_INT(lp->note.len, 0);
    Db_Item *leis = test_find(&cargo, TEST_CARGO_REAL "/conhecimentos-especificos/leis-municipais");
    CHECK(cargo.materias[3].child_count > 0 && leis == &cargo.materias[3].children[0]);
    if (leis != nullptr && leis->child_count == 2) {
        CHECK_STR8(
            leis->children[0].key,
            S8(TEST_CARGO_REAL "/conhecimentos-especificos/leis-municipais/regime-juridico"));
        CHECK_STR8(leis->children[0].note,
                   S8("Lei Complementar nº 90, de 27 de junho de 1994, na íntegra."));
        CHECK_STR8(leis->children[1].key,
                   S8(TEST_CARGO_REAL "/conhecimentos-especificos/leis-municipais/plano-cargos"));
    }

    // A pré-ordem da árvore carregada é a ordem do arquivo (json_tree percorre o documento de
    // cima para baixo), e duas leituras dão a mesma árvore.
    Str8List loaded = {};
    test_collect_keys(arena, cargo.materias, cargo.materia_count, &loaded);
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(test_sql,
                                "SELECT value FROM json_tree(?1, '$.materias') "
                                "WHERE key = 'chave' ORDER BY id",
                                -1, 0, &stmt, nullptr);
    CHECK_EQ_INT(rc, SQLITE_OK);
    db_bind_text(stmt, 1, test_edital_real);
    u32 position = 0;
    for (Str8Node *node = loaded.first; node != nullptr; node = node->next) {
        CHECK_EQ_INT(sqlite3_step(stmt), SQLITE_ROW);
        Str8 short_key = db_column_view(stmt, 0);
        CHECK(str8_ends_with(node->string, short_key));
        position++;
    }
    CHECK_EQ_INT(sqlite3_step(stmt), SQLITE_DONE);
    sqlite3_finalize(stmt);
    CHECK_EQ_INT(position, 210);

    Db_Cargo again = test_load(db, arena);
    Str8List reloaded = {};
    test_collect_keys(arena, again.materias, again.materia_count, &reloaded);
    CHECK_EQ_INT(reloaded.count, loaded.count);
    for (Str8Node *a = loaded.first, *b = reloaded.first; a != nullptr && b != nullptr;
         a = a->next, b = b->next) {
        CHECK_STR8(a->string, b->string);
    }

    // Reimportar o mesmo arquivo dá a mesma árvore.
    Db_ImportStats again_stats = {};
    if (test_import(db, arena, test_edital_real, &again_stats)) {
        CHECK_EQ_INT(again_stats.itens, 210);
        CHECK_EQ_INT(again_stats.folhas, 164);
    }

    db_close(db);
    arena_destroy(arena);
}

// ---- Reimportação ----------------------------------------------------------------------------

TEST(test_reimport_keeps_progress)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    if (!test_import(db, arena, base, nullptr)) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    CHECK(test_set_done(db, arena, "e1/c1/m1/g1/a", true, "2026-11-10"));
    CHECK(test_set_done(db, arena, "e1/c1/m1/c", true, "2026-11-12"));
    Str8 error = {};
    CHECK(db_set_open(db, arena, S8("e1/c1/m1/g1"), false, &error));

    // Sem "a": a marcação dela fica guardada, mas não aparece; as outras continuam, com a data.
    Str8 without_a = test_json_edit(arena, base, "$.materias[0].itens[0].itens",
                                    "[{\"chave\":\"b\",\"nome\":\"B\"}]");
    // E o órgão mudou: o edital é atualizado.
    without_a = test_json_edit(arena, without_a, "$.edital.orgao", "\"Prefeitura Nova\"");
    Db_ImportStats stats = {};
    if (test_import(db, arena, without_a, &stats)) {
        CHECK_EQ_INT(stats.itens, 5);
        CHECK_EQ_INT(stats.folhas, 3);
    }
    Db_Cargo cargo = test_load(db, arena);
    CHECK_STR8(cargo.orgao, S8("Prefeitura Nova"));
    CHECK(!cargo.prova_confirmada);
    CHECK_EQ_INT(cargo.leaf_count, 3);
    CHECK_EQ_INT(cargo.done_count, 1);
    Db_Item *g1 = test_find(&cargo, "e1/c1/m1/g1");
    Db_Item *c = test_find(&cargo, "e1/c1/m1/c");
    if (g1 != nullptr && c != nullptr) {
        CHECK_EQ_INT(g1->open, 0);
        CHECK_EQ_INT(g1->child_count, 1);
        CHECK_EQ_INT(g1->done_count, 0);
        CHECK(c->done);
        CHECK_STR8(c->done_on, S8("2026-11-12"));
    }

    // "a" de volta: a marcação guardada volta junto, com a data original.
    CHECK(test_import(db, arena, base, nullptr));
    cargo = test_load(db, arena);
    CHECK_EQ_INT(cargo.done_count, 2);
    Db_Item *a = test_find(&cargo, "e1/c1/m1/g1/a");
    if (a != nullptr) {
        CHECK(a->done);
        CHECK_STR8(a->done_on, S8("2026-11-10"));
    }

    // "c" ganhou subitens: deixa de ser marcável, e a marcação antiga não conta nela.
    Str8 c_group = test_json_edit(arena, base, "$.materias[0].itens[1].itens",
                                  "[{\"chave\":\"c1\",\"nome\":\"C1\"}]");
    CHECK(test_import(db, arena, c_group, nullptr));
    cargo = test_load(db, arena);
    c = test_find(&cargo, "e1/c1/m1/c");
    if (c != nullptr) {
        CHECK(!c->done);
        CHECK_EQ_INT(c->done_on.len, 0);
        CHECK_EQ_INT(c->done_count, 0);
        CHECK_EQ_INT(c->open, -1);
    }
    CHECK_EQ_INT(cargo.done_count, 1);

    // Uma importação recusada não muda nada (nem deixa a tabela temporária para trás).
    Str8 bad = test_json_edit(arena, base, "$.materias[1].nome", "\"\"");
    CHECK(!db_import_edital(db, arena, bad, nullptr, &error));
    Db_Cargo same = test_load(db, arena);
    CHECK_EQ_INT(same.leaf_count, cargo.leaf_count);
    CHECK_EQ_INT(same.done_count, cargo.done_count);
    CHECK(test_find(&same, "e1/c1/m1/c/c1") != nullptr);
    CHECK(test_import(db, arena, base, nullptr));

    // A banca confirmou a data: o arquivo diz, e as marcações ficam. Sem o campo, volta a
    // provável.
    Str8 confirmed = test_json_edit(arena, base, "$.edital.prova_confirmada", "true");
    CHECK(test_import(db, arena, confirmed, nullptr));
    cargo = test_load(db, arena);
    CHECK(cargo.prova_confirmada);
    CHECK_EQ_INT(cargo.done_count, 2);
    CHECK(test_import(db, arena, base, nullptr));
    cargo = test_load(db, arena);
    CHECK(!cargo.prova_confirmada);

    db_close(db);
    arena_destroy(arena);
}

// Dois cargos do mesmo edital: o primeiro importado é o ativo; os itens do outro são recusados.
TEST(test_two_cargos)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_Cargo none = {};
    Str8 error = {};
    CHECK(!db_load_cargo(db, arena, &none, &error));
    CHECK_EQ_INT(error.len, 0); // nenhum cargo ativo ainda não é erro
    CHECK_EQ_INT(none.materia_count, 0);

    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    Str8 other =
        test_json_edit(arena, base, "$.cargo", "{\"chave\":\"c2\",\"nome\":\"Cargo Dois\"}");
    CHECK(test_import(db, arena, base, nullptr));
    Db_ImportStats stats = {};
    CHECK(test_import(db, arena, other, &stats));
    CHECK_STR8(stats.cargo_key, S8("e1/c2"));

    Db_Cargo cargo = test_load(db, arena);
    CHECK_STR8(cargo.key, S8("e1/c1"));

    // A lista de Configurações, com os dois (nenhum diz o vencimento, que é opcional).
    Db_CargoSummary *cargos = nullptr;
    u32 cargo_count = 0;
    CHECK(db_list_cargos(db, arena, &cargos, &cargo_count, &error));
    CHECK_EQ_INT(cargo_count, 2);
    for (u32 i = 0; i < cargo_count; i++) {
        CHECK_EQ_INT(cargos[i].salary_cents, -1);
        CHECK_EQ_INT(cargos[i].active, str8_equal(cargos[i].key, S8("e1/c1")));
    }
    Str8 paid = test_json_edit(arena, other, "$.cargo.vencimento_centavos", "512345");
    CHECK(test_import(db, arena, paid, nullptr));
    CHECK(db_list_cargos(db, arena, &cargos, &cargo_count, &error));
    for (u32 i = 0; i < cargo_count; i++) {
        CHECK_EQ_INT(cargos[i].salary_cents, str8_equal(cargos[i].key, S8("e1/c2")) ? 512345 : -1);
    }

    Str8 keys[] = {S8("e1/c2/m1/c")};
    CHECK(!db_set_done(db, arena, keys, 1, true, S8("2026-11-19"), &error));
    CHECK_STR8(error, S8("erro ao marcar como concluído: o item não é do cargo ativo (item "
                         "\"e1/c2/m1/c\")"));
    CHECK(!db_set_open(db, arena, S8("e1/c2/m1/g1"), true, &error));
    CHECK_STR8(error, S8("erro ao gravar o grupo aberto: o item não é do cargo ativo (item "
                         "\"e1/c2/m1/g1\")"));

    // Banco editado à mão com caractere de controle num nome (a importação o recusa): erro,
    // como o texto que não é UTF-8, em vez de uma linha da tela que vaza do cartão.
    const char *control[] = {
        "UPDATE item SET nome = nome || char(10) || 'x' WHERE pai IS NOT NULL",
        "UPDATE item SET nome = replace(nome, char(10) || 'x', '')",
        "UPDATE item SET nota = char(194, 133) WHERE pai IS NOT NULL", // U+0085 (C1)
        "UPDATE item SET nota = NULL",
    };
    for (u32 i = 0; i < ARRAY_COUNT(control); i += 2) {
        CHECK_EQ_INT(sqlite3_exec(db->conn, control[i], nullptr, nullptr, nullptr), SQLITE_OK);
        CHECK(!db_load_cargo(db, arena, &cargo, &error));
        CHECK_CONTAINS(error, "erro ao ler o edital do banco: texto com caractere de controle");
        CHECK_EQ_INT(sqlite3_exec(db->conn, control[i + 1], nullptr, nullptr, nullptr), SQLITE_OK);
        CHECK(db_load_cargo(db, arena, &cargo, &error));
    }

    // Banco editado à mão com um cargo ativo que não existe: erro, nunca memória errada.
    int rc = sqlite3_exec(db->conn,
                          "UPDATE configuracao SET valor = 'e1/sumiu' "
                          "WHERE chave = 'cargo_ativo'",
                          nullptr, nullptr, nullptr);
    CHECK_EQ_INT(rc, SQLITE_OK);
    u64 before = arena_pos(arena);
    CHECK(!db_load_cargo(db, arena, &cargo, &error));
    CHECK_STR8(error,
               S8("erro ao ler o edital do banco: o cargo ativo \"e1/sumiu\" não existe no banco"));
    CHECK_EQ_INT(cargo.materia_count, 0);
    CHECK(arena_pos(arena) - before < 256); // só a mensagem ficou na arena

    db_close(db);
    arena_destroy(arena);
}

// As contas acompanham cada subárvore e avançam só depois da primeira volta inteira.
TEST(test_cargo_rounds)
{
    Db_Item leaves[] = {{.voltas = 1}, {.voltas = 1}};
    Db_Item subjects[] = {{.children = leaves, .child_count = 2}};
    Db_Item materias[] = {{.children = subjects, .child_count = 1}, {.voltas = 0}};
    Db_Cargo cargo = {.materias = materias, .materia_count = 2};
    db_cargo_count(&cargo);
    CHECK_EQ_INT(cargo.round, 1);
    CHECK_EQ_INT(cargo.done_count, 2);
    CHECK_EQ_INT(cargo.leaf_count, 3);
    CHECK_EQ_INT(subjects[0].times, 1);
    leaves[0].voltas = 2;
    leaves[1].volta_now = 2;
    leaves[1].parts_done = 1;
    leaves[1].parts_total = 3;
    db_cargo_count(&cargo);
    CHECK_EQ_INT(subjects[0].round, 2);
    CHECK_EQ_INT(subjects[0].done_count, 1);
    CHECK_EQ_INT(subjects[0].started_count, 1);
    CHECK_EQ_INT(materias[0].times, 1);
    CHECK_EQ_INT(cargo.round, 1);
    materias[1].voltas = 1;
    db_cargo_count(&cargo);
    CHECK_EQ_INT(cargo.round, 2);
    CHECK_EQ_INT(cargo.times, 1);
    CHECK_EQ_INT(cargo.done_count, 1);
    leaves[1].voltas = 2;
    leaves[1].volta_now = 0;
    materias[1].voltas = 2;
    db_cargo_count(&cargo);
    CHECK_EQ_INT(subjects[0].times, 2);
    CHECK_EQ_INT(materias[0].times, 2);
    CHECK_EQ_INT(cargo.times, 2);
    CHECK_EQ_INT(cargo.round, 2);
    CHECK_EQ_INT(cargo.done_count, 3);
    Db_Cargo empty = {};
    db_cargo_count(&empty);
    CHECK_EQ_INT(empty.leaf_count, 0);
    CHECK_EQ_INT(empty.times, 0);
}

// ---- Marcações e grupos abertos --------------------------------------------------------------

// A primeira coluna da primeira linha de `sql` no banco, como texto ("" sem linha).
static Str8 test_scalar(Db *db, Arena *arena, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    ASSERT(sqlite3_prepare_v2(db->conn, sql, -1, &stmt, nullptr) == SQLITE_OK);
    Str8 out = {};
    if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_text(stmt, 0) != nullptr) {
        out = str8_copy(arena, str8_cstr((const char *) sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
    return out;
}

// O estudo em partes (migração 55): as partes que o agente marca, o tópico que fica estudado com a
// última, o plano refeito em outro número de partes, o desmarcar e as recusas.
TEST(test_topic_parts)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr || !test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr)) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 a = S8("e1/c1/m1/g1/a");
    db_set_actor(db, DB_ACTOR_AGENTE);
    CHECK(db_set_topic_study(db, arena, a, 0, 1, 3, true, S8("2026-11-15"), &error));
    CHECK(db_set_topic_study(db, arena, a, 0, 2, 3, true, S8("2026-11-16"), &error));
    Db_Cargo cargo = test_load(db, arena);
    Db_Item *item = test_find(&cargo, "e1/c1/m1/g1/a");
    Db_Item *g1 = test_find(&cargo, "e1/c1/m1/g1");
    if (item != nullptr && g1 != nullptr) {
        CHECK(!item->done && item->parts_done == 2 && item->parts_total == 3);
        CHECK_EQ_INT(g1->done_count, 0);
        CHECK_EQ_INT(g1->started_count, 1);
        CHECK_EQ_INT(cargo.done_count, 0);
    }
    // A mesma parte de novo só troca a data; a última completa a volta (com a data dela), e não há
    // mais volta em andamento.
    CHECK(db_set_topic_study(db, arena, a, 0, 2, 3, true, S8("2026-11-17"), &error));
    CHECK(db_set_topic_study(db, arena, a, 0, 3, 3, true, S8("2026-11-18"), &error));
    cargo = test_load(db, arena);
    item = test_find(&cargo, "e1/c1/m1/g1/a");
    g1 = test_find(&cargo, "e1/c1/m1/g1");
    if (item != nullptr && g1 != nullptr) {
        CHECK(item->done && item->voltas == 1 && item->volta_now == 0 && item->parts_done == 0);
        CHECK_STR8(item->done_on, S8("2026-11-18"));
        CHECK_EQ_INT(g1->started_count, 0);
    }
    // Desmarcar uma parte tira o estudado do tópico; o plano refeito em 2 partes leva as que
    // ficaram (a 1) para o total novo, e a 3 sai.
    CHECK(db_set_topic_study(db, arena, a, 0, 2, 0, false, (Str8) {}, &error));
    CHECK(db_set_topic_study(db, arena, a, 0, 2, 2, true, S8("2026-11-19"), &error));
    cargo = test_load(db, arena);
    item = test_find(&cargo, "e1/c1/m1/g1/a");
    if (item != nullptr) {
        CHECK(item->done && item->voltas == 1 && item->volta_now == 0);
        CHECK_STR8(item->done_on, S8("2026-11-19"));
    }
    // A volta completa tem a data da parte mais recente: uma parte marcada de novo depois a move.
    CHECK(db_set_topic_study(db, arena, a, 0, 1, 2, true, S8("2026-11-20"), &error));
    cargo = test_load(db, arena);
    item = test_find(&cargo, "e1/c1/m1/g1/a");
    if (item != nullptr) {
        CHECK_STR8(item->done_on, S8("2026-11-20"));
    }
    // O diário conta as partes, pelo agente: cada uma marcada (de novo, com outra data, ou levada
    // ao total novo) e desmarcada (a 2, e a 3, que saiu com o plano refeito). A volta completa é a
    // conta das partes (a visão marcacao): ela não tem linha própria (migração 64).
    CHECK_STR8(test_scalar(db, arena,
                           "SELECT group_concat(acao || ':' || ator, ',') FROM (SELECT acao, ator "
                           "FROM mudanca WHERE chave = 'e1/c1/m1/g1/a' ORDER BY id)"),
               S8("criou:dono,marcou_parte:agente,marcou_parte:agente,marcou_parte:agente,"
                  "marcou_parte:agente,desmarcou_parte:agente,desmarcou_parte:agente,"
                  "marcou_parte:agente,marcou_parte:agente,marcou_parte:agente"));
    // Desmarcar tudo (a parte 0): sem partes e sem o estudado.
    CHECK(db_set_topic_study(db, arena, a, 0, 0, 0, false, (Str8) {}, &error));
    cargo = test_load(db, arena);
    item = test_find(&cargo, "e1/c1/m1/g1/a");
    if (item != nullptr) {
        CHECK(!item->done && item->parts_done == 0 && item->parts_total == 0);
    }
    // Recusas: um item com subitens, uma chave que não existe, a parte fora do total, o total
    // fora da faixa e a data que não é data; nada muda.
    CHECK(
        !db_set_topic_study(db, arena, S8("e1/c1/m1/g1"), 0, 1, 2, true, S8("2026-11-15"), &error));
    CHECK_CONTAINS(error, "o item tem subitens e não é marcável");
    CHECK(!db_set_topic_study(db, arena, S8("e1/c1/m1/nada"), 0, 1, 2, true, S8("2026-11-15"),
                              &error));
    CHECK_CONTAINS(error, "a chave não existe no banco");
    CHECK(!db_set_topic_study(db, arena, a, 0, 3, 2, true, S8("2026-11-15"), &error));
    CHECK_CONTAINS(error, "fora da faixa");
    CHECK(!db_set_topic_study(db, arena, a, 0, 1, 21, true, S8("2026-11-15"), &error));
    CHECK(!db_set_topic_study(db, arena, a, 0, 1, 1, true, S8("2026-11-15"), &error));
    CHECK(!db_set_topic_study(db, arena, a, 0, 1, 2, true, S8("2026-02-30"), &error));
    CHECK_CONTAINS(error, "não é uma data");
    CHECK_STR8(test_scalar(db, arena, "SELECT count(*) FROM estudo"), S8("0"));
    // O total é um só por volta: uma linha escrita por fora com outro total é recusada.
    CHECK(db_set_topic_study(db, arena, a, 0, 1, 2, true, S8("2026-11-15"), &error));
    CHECK(sqlite3_exec(db->conn,
                       "INSERT INTO estudo (item, volta, parte, partes, concluido_em) VALUES "
                       "('e1/c1/m1/g1/a', 1, 2, 3, '2026-11-15')",
                       nullptr, nullptr, nullptr) != SQLITE_OK);
    db_close(db);
    arena_destroy(arena);
}

TEST(test_set_done_batch)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr || !test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr)) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    Str8 error = {};

    // Uma chave ruim no meio recusa o lote inteiro, com o motivo dela.
    Str8 with_group[] = {S8("e1/c1/m1/g1/a"), S8("e1/c1/m1/g1"), S8("e1/c1/m1/g1/b")};
    CHECK(!db_set_done(db, arena, with_group, 3, true, S8("2026-11-15"), &error));
    CHECK_STR8(error, S8("erro ao marcar como concluído: o item tem subitens e não é marcável "
                         "(item \"e1/c1/m1/g1\")"));
    Str8 with_missing[] = {S8("e1/c1/m1/g1/a"), S8("e1/c1/m1/nao-existe"), S8("e1/c1/m1/g1/b")};
    CHECK(!db_set_done(db, arena, with_missing, 3, true, S8("2026-11-15"), &error));
    CHECK_STR8(error, S8("erro ao marcar como concluído: a chave não existe no banco (item "
                         "\"e1/c1/m1/nao-existe\")"));
    Str8 with_empty[] = {S8("e1/c1/m1/g1/a"), S8("")};
    CHECK(!db_set_done(db, arena, with_empty, 2, false, S8(""), &error));
    CHECK_STR8(error, S8("erro ao desmarcar: a chave não existe no banco (item \"\")"));
    Db_Cargo cargo = test_load(db, arena);
    CHECK_EQ_INT(cargo.done_count, 0);

    // Data inválida ao marcar: recusada antes de tudo.
    Str8 pair[] = {S8("e1/c1/m1/g1/a"), S8("e1/c1/m1/g1/b")};
    const char *bad_dates[] = {"2026-02-30", "19/11/2026", "2026-11-19 10:00:00", "", "1899-12-31"};
    for (u32 i = 0; i < ARRAY_COUNT(bad_dates); i++) {
        CHECK(!db_set_done(db, arena, pair, 2, true, str8_cstr(bad_dates[i]), &error));
        CHECK_CONTAINS(error, "não é uma data (AAAA-MM-DD)");
    }

    // Marcar todos (um lote só) e conferir as contagens em todos os níveis.
    CHECK(db_set_done(db, arena, pair, 2, true, S8("2026-11-15"), &error));
    cargo = test_load(db, arena);
    CHECK_EQ_INT(cargo.done_count, 2);
    Db_Item *g1 = test_find(&cargo, "e1/c1/m1/g1");
    if (g1 != nullptr) {
        CHECK_EQ_INT(g1->done_count, 2);
        CHECK_EQ_INT(g1->leaf_count, 2);
        CHECK_STR8(g1->children[0].done_on, S8("2026-11-15"));
        CHECK_STR8(g1->children[1].done_on, S8("2026-11-15"));
    }
    Db_Item *m1 = test_find(&cargo, "e1/c1/m1");
    if (m1 != nullptr) {
        CHECK_EQ_INT(m1->done_count, 2);
        CHECK_EQ_INT(m1->leaf_count, 3);
    }

    // Desfazer: desmarcar o lote (a data é ignorada), depois marcar de novo com a data antiga.
    CHECK(db_set_done(db, arena, pair, 2, false, S8("lixo"), &error));
    cargo = test_load(db, arena);
    CHECK_EQ_INT(cargo.done_count, 0);
    CHECK(test_set_done(db, arena, "e1/c1/m1/g1/a", true, "2026-11-01"));
    cargo = test_load(db, arena);
    Db_Item *a = test_find(&cargo, "e1/c1/m1/g1/a");
    if (a != nullptr) {
        CHECK(a->done);
        CHECK_STR8(a->done_on, S8("2026-11-01"));
    }

    // Marcar de novo troca a data; a matéria sem subitens é marcável direto.
    CHECK(test_set_done(db, arena, "e1/c1/m1/g1/a", true, "2026-11-19"));
    CHECK(test_set_done(db, arena, "e1/c1/m2", true, "2026-11-19"));
    cargo = test_load(db, arena);
    a = test_find(&cargo, "e1/c1/m1/g1/a");
    if (a != nullptr) {
        CHECK_STR8(a->done_on, S8("2026-11-19"));
    }
    Db_Item *m2 = test_find(&cargo, "e1/c1/m2");
    if (m2 != nullptr) {
        CHECK(m2->done);
    }
    CHECK_EQ_INT(cargo.done_count, 2);

    // Lote vazio não faz nada; chave enorme é só uma chave que não existe.
    CHECK(db_set_done(db, arena, nullptr, 0, true, S8(""), &error));
    u8 *huge = PUSH_ARRAY(arena, u8, 5000);
    memset(huge, 'a', 5000);
    Str8 huge_key[] = {str8(huge, 5000)};
    CHECK(!db_set_done(db, arena, huge_key, 1, true, S8("2026-11-19"), &error));
    CHECK_CONTAINS(error, "a chave não existe no banco");

    db_close(db);
    arena_destroy(arena);
}

TEST(test_set_open)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr || !test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr)) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    CHECK(!db_set_open(db, arena, S8("e1/c1/m1/c"), true, &error));
    CHECK_STR8(error, S8("erro ao gravar o grupo aberto: o item não tem subitens (item "
                         "\"e1/c1/m1/c\")"));
    CHECK(!db_set_open(db, arena, S8("e1/c1/m9"), true, &error));
    CHECK_CONTAINS(error, "a chave não existe no banco");

    CHECK(db_set_open(db, arena, S8("e1/c1/m1/g1"), true, &error));
    CHECK(db_set_open(db, arena, S8("e1/c1/m1"), false, &error));
    Db_Cargo cargo = test_load(db, arena);
    Db_Item *m1 = test_find(&cargo, "e1/c1/m1");
    Db_Item *g1 = test_find(&cargo, "e1/c1/m1/g1");
    Db_Item *m2 = test_find(&cargo, "e1/c1/m2");
    if (m1 != nullptr && g1 != nullptr && m2 != nullptr) {
        CHECK_EQ_INT(m1->open, 0);
        CHECK_EQ_INT(g1->open, 1);
        CHECK_EQ_INT(m2->open, -1); // folha: nunca tem estado de aberto
    }

    CHECK(db_set_open(db, arena, S8("e1/c1/m1/g1"), false, &error));
    cargo = test_load(db, arena);
    g1 = test_find(&cargo, "e1/c1/m1/g1");
    if (g1 != nullptr) {
        CHECK_EQ_INT(g1->open, 0);
    }

    db_close(db);
    arena_destroy(arena);
}

// ---- Banco em arquivo ------------------------------------------------------------------------

TEST(test_file_reopen)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "reabrir");
    test_remove_db(arena, path);
    Str8 error = {};

    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        fprintf(stderr, "    db_open: %.*s\n", (int) error.len, (const char *) error.data);
        arena_destroy(arena);
        return;
    }
    // Em arquivo: WAL, synchronous=FULL (a transação confirmada já está no disco) e chaves
    // estrangeiras ligadas.
    i64 value = 0;
    CHECK(db_query_i64(db->conn, arena, "PRAGMA synchronous", "", &value, &error));
    CHECK_EQ_INT(value, 2);
    CHECK(db_query_i64(db->conn, arena, "PRAGMA foreign_keys", "", &value, &error));
    CHECK_EQ_INT(value, 1);
    CHECK(db_query_i64(db->conn, arena, "SELECT journal_mode = 'wal' FROM pragma_journal_mode", "",
                       &value, &error));
    CHECK_EQ_INT(value, 1);

    CHECK(test_import(db, arena, test_edital_real, nullptr));
    CHECK(test_set_done(db, arena, TEST_CARGO_REAL "/raciocinio-logico/aritmetica/porcentagem",
                        true, "2026-11-19"));
    CHECK(db_set_open(db, arena, S8(TEST_CARGO_REAL "/lingua-portuguesa/morfologia/flexao"), true,
                      &error));
    CHECK(db_set_setting(db, arena, S8("tema"), S8("escuro"), &error));
    CHECK(db_add_focus_session(db, arena, S8("2026-11-19 08:00:00"), S8("2026-11-19 08:50:00"),
                               3000, (Str8) {}, (Str8) {}, nullptr, &error));
    db_close(db);

    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        Db_Cargo cargo = test_load(db, arena);
        CHECK_EQ_INT(cargo.leaf_count, 164);
        CHECK_EQ_INT(cargo.done_count, 1);
        Db_Item *done =
            test_find(&cargo, TEST_CARGO_REAL "/raciocinio-logico/aritmetica/porcentagem");
        Db_Item *open = test_find(&cargo, TEST_CARGO_REAL "/lingua-portuguesa/morfologia/flexao");
        if (done != nullptr && open != nullptr) {
            CHECK_STR8(done->done_on, S8("2026-11-19"));
            CHECK_EQ_INT(open->open, 1);
        }
        Str8 theme = {};
        CHECK(db_get_setting(db, arena, S8("tema"), &theme, &error));
        CHECK_STR8(theme, S8("escuro"));
        i64 seconds = 0;
        CHECK(db_query_i64(db->conn, arena, "SELECT sum(segundos) FROM sessao_foco", "", &seconds,
                           &error));
        CHECK_EQ_INT(seconds, 3000);
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// Banco de versão mais nova e banco de outro programa: recusados, e o arquivo fica intacto.
TEST(test_file_refused_untouched)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "versao");
    test_remove_db(arena, path);
    Str8 error = {};

    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    db_close(db);
    test_raw_exec(arena, path,
                  (const char *) str8_fmt(arena, "PRAGMA user_version = %lld",
                                          (long long) DB_SCHEMA_VERSION + 1)
                      .data);
    Str8 before = test_read_file(arena, path);
    CHECK(db_open(arena, path, &error) == nullptr);
    CHECK_CONTAINS(error, (const char *) str8_fmt(arena,
                                                  "o banco é de uma versão mais nova do MentorIA "
                                                  "(esquema %lld; este programa lê até o %lld)",
                                                  (long long) DB_SCHEMA_VERSION + 1,
                                                  (long long) DB_SCHEMA_VERSION)
                              .data);
    CHECK_STR8(test_read_file(arena, path), before);
    test_remove_db(arena, path);

    // Versão negativa (PRAGMA user_version é um inteiro com sinal, do arquivo): recusada sem
    // tocar no arquivo, num banco com tabelas e num vazio, nunca índice fora das migrações.
    const char *negative[] = {
        "CREATE TABLE edital (x); PRAGMA user_version = -1",
        "PRAGMA user_version = -1",
    };
    for (u32 i = 0; i < ARRAY_COUNT(negative); i++) {
        test_raw_exec(arena, path,
                      str8_to_cstr(arena, str8_fmt(arena, "PRAGMA application_id = %d; %s",
                                                   DB_APPLICATION_ID, negative[i])));
        before = test_read_file(arena, path);
        CHECK(db_open(arena, path, &error) == nullptr);
        CHECK_CONTAINS(error, "o banco tem uma versão de esquema inválida (-1)");
        CHECK_STR8(test_read_file(arena, path), before);
        test_remove_db(arena, path);
    }

    // Um banco SQLite qualquer, de outro programa.
    test_raw_exec(arena, path,
                  "CREATE TABLE contatos (nome TEXT); INSERT INTO contatos VALUES ('x')");
    before = test_read_file(arena, path);
    CHECK(db_open(arena, path, &error) == nullptr);
    CHECK_CONTAINS(error, "o arquivo é um banco SQLite de outro programa");
    CHECK_STR8(test_read_file(arena, path), before);
    test_remove_db(arena, path);

    // Um arquivo vazio vira um banco novo.
    test_write_file(arena, path, (Str8) {});
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    db_close(db);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// Abrir um banco já em dia não pede a trava de escrita: o app abre enquanto outro processo grava
// (uma importação longa, um sqlite3 com a transação aberta).
TEST(test_open_while_other_writes)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "trava");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    db_close(db);
    sqlite3 *other = nullptr;
    CHECK_EQ_INT(sqlite3_open_v2(str8_to_cstr(arena, path), &other, SQLITE_OPEN_READWRITE, nullptr),
                 SQLITE_OK);
    CHECK_EQ_INT(sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        Db_Cargo cargo = {};
        CHECK(db_load_cargo(db, arena, &cargo, &error));
        db_close(db);
    }
    CHECK_EQ_INT(sqlite3_exec(other, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
    CHECK_EQ_INT(sqlite3_close(other), SQLITE_OK);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

static f64 test_seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (f64) now.tv_sec + (f64) now.tv_nsec * 1e-9;
}

// Outro processo com o banco travado por inteiro na abertura (o app anterior fechando: a última
// conexão copia o -wal para o banco com a trava exclusiva, e o fsync pode levar mais que um
// quadro): a abertura do app espera DB_BUSY_TIMEOUT_OPEN_MS antes de desistir, não os 250 ms de um
// quadro. Aberto, o app volta à espera curta (a interface espera junto de cada gravação).
TEST(test_open_waits_for_exclusive_lock)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "exclusiva");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    db_close(db);
    sqlite3 *other = nullptr;
    CHECK_EQ_INT(sqlite3_open_v2(str8_to_cstr(arena, path), &other, SQLITE_OPEN_READWRITE, nullptr),
                 SQLITE_OK);
    CHECK_EQ_INT(sqlite3_exec(other, "PRAGMA locking_mode = EXCLUSIVE; BEGIN EXCLUSIVE; COMMIT",
                              nullptr, nullptr, nullptr),
                 SQLITE_OK);
    f64 start = test_seconds();
    Db_Failure failure = DB_FAILURE_DATA;
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP}, &failure, &error);
    f64 waited = test_seconds() - start;
    CHECK(db == nullptr);
    CHECK_EQ_INT((i64) failure, DB_FAILURE_BUSY);
    CHECK(waited >= 0.8 * DB_BUSY_TIMEOUT_OPEN_MS / 1000.0);
    CHECK_EQ_INT(sqlite3_close(other), SQLITE_OK);

    // Aberto, a gravação que acha o banco ocupado desiste na espera curta do app.
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    CHECK_EQ_INT(sqlite3_open_v2(str8_to_cstr(arena, path), &other, SQLITE_OPEN_READWRITE, nullptr),
                 SQLITE_OK);
    CHECK_EQ_INT(sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);
    if (db != nullptr) {
        start = test_seconds();
        CHECK(!db_set_setting(db, arena, S8("tema"), S8("escuro"), &error));
        CHECK_EQ_INT((i64) db_last_failure(db), DB_FAILURE_BUSY);
        CHECK(test_seconds() - start < 0.8 * DB_BUSY_TIMEOUT_OPEN_MS / 1000.0);
        db_close(db);
    }
    CHECK_EQ_INT(sqlite3_exec(other, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
    CHECK_EQ_INT(sqlite3_close(other), SQLITE_OK);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// Arquivo que não é banco, truncado, corrompido no meio, caminho impossível: erro claro.
TEST(test_file_bad)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "ruim");
    test_remove_db(arena, path);
    Str8 error = {};

    Str8List junk = {};
    for (u32 i = 0; i < 400; i++) {
        str8_list_push(arena, &junk, S8("isto não é um banco de dados\n"));
    }
    test_write_file(arena, path, str8_list_join(arena, &junk, (Str8) {}));
    CHECK(db_open(arena, path, &error) == nullptr);
    CHECK_CONTAINS(error, "erro ao abrir o banco \"");
    CHECK_CONTAINS(error, "o arquivo não é um banco SQLite (SQLite 26");
    test_remove_db(arena, path);

    // Um banco bom, para estragar; e o mesmo com a marca de fechamento sujo (o app caiu: gravou a
    // marca e não chegou a apagá-la).
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_edital_real, nullptr));
    db_close(db);
    Str8 good = test_read_file(arena, path);
    CHECK(good.len >= KB(32));
    db = db_open(arena, path, &error);
    CHECK(db != nullptr && db_mark_open(db, arena, &error));
    db_close(db);
    Str8 crashed = test_read_file(arena, path);

    // Truncado em vários pontos: dentro do cabeçalho, na primeira página, no meio. A abertura comum
    // não lê o arquivo inteiro: ou ela tropeça no que falta, ou a conferência completa acusa.
    u64 cuts[] = {50, 100, 4096, good.len / 2, good.len - 4096};
    for (u32 i = 0; i < ARRAY_COUNT(cuts); i++) {
        test_remove_db(arena, path);
        test_write_file(arena, path, str8_prefix(good, cuts[i]));
        db = db_open(arena, path, &error);
        if (db != nullptr) {
            CHECK(!db_verify(db, arena, &error));
            CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATABASE);
        }
        CHECK(error.len > 0);
        db_close(db);
    }

    // O cabeçalho de uma página de dados estragado: a última, que a importação do edital gravou (o
    // esquema, que toda abertura lê, ocupa as primeiras). (Um texto trocado dentro de um registro
    // não quebra a estrutura e passa pela conferência; a leitura do edital confere o UTF-8 e a
    // forma da árvore.)
    u64 page = good.len / 4096 - 1;
    u8 *broken = PUSH_ARRAY(arena, u8, good.len);
    memcpy(broken, good.data, good.len);
    memset(broken + page * 4096, 0xFF, 8);
    u8 *broken_crashed = PUSH_ARRAY(arena, u8, crashed.len);
    memcpy(broken_crashed, crashed.data, crashed.len);
    memset(broken_crashed + page * 4096, 0xFF, 8);

    // Fechado direito: a abertura não lê a página estragada; db_verify, a pedido, acusa.
    test_remove_db(arena, path);
    test_write_file(arena, path, str8(broken, good.len));
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK(!db_verify(db, arena, &error));
        CHECK_CONTAINS(error, "erro ao conferir o banco: o arquivo do banco está corrompido");
        CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATABASE);
    }
    db_close(db);

    // Com a marca (o app não fechou direito): a abertura do app confere tudo antes de escrever e
    // recusa; a da ferramenta dos agentes não confere (com o app aberto, a marca está lá sempre).
    Db_Failure failure = DB_FAILURE_DATA;
    test_remove_db(arena, path);
    test_write_file(arena, path, str8(broken_crashed, crashed.len));
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP}, &failure, &error);
    CHECK(db == nullptr);
    CHECK_CONTAINS(error, "o arquivo do banco está corrompido");
    CHECK_EQ_INT(failure, DB_FAILURE_DATABASE);
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, &failure, &error);
    CHECK(db != nullptr);
    db_close(db);
    test_remove_db(arena, path);

    // A marca num banco íntegro: a abertura do app confere e segue; fechar direito a apaga.
    test_write_file(arena, path, crashed);
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        Str8 mark = {};
        CHECK(db_get_setting(db, arena, S8("app_aberto"), &mark, &error));
        CHECK_EQ_INT(mark.len, 28);
        CHECK(db_mark_open(db, arena, &error));
        CHECK(db_mark_closed(db, arena, &error));
        CHECK(!db_get_setting(db, arena, S8("app_aberto"), &mark, &error) && error.len == 0);
        CHECK(db_mark_closed(db, arena, &error)); // nada a apagar
    }
    db_close(db);
    test_remove_db(arena, path);

    // Caminhos impossíveis.
    Str8 dir = test_temp_dir();
    Str8 missing_dir = str8_fmt(arena, "%.*s/concurseiro-nao-existe-%d/banco.db", (int) dir.len,
                                (const char *) dir.data, (int) getpid());
    CHECK(db_open(arena, missing_dir, &error) == nullptr);
    CHECK_CONTAINS(error, "não foi possível abrir o arquivo");
    CHECK(db_open(arena, dir, &error) == nullptr); // uma pasta
    CHECK(error.len > 0);
    CHECK(db_open(arena, (Str8) {}, &error) == nullptr);
    CHECK_STR8(error, S8("o caminho do banco está vazio"));
    CHECK(db_open(arena, S8("banco\xFF.db"), &error) == nullptr);
    CHECK_STR8(error, S8("o caminho do banco não é um texto UTF-8 válido"));
    CHECK(db_open(arena, str8((const u8 *) "a\0b", 3), &error) == nullptr);
    CHECK_STR8(error, S8("o caminho do banco não é um texto UTF-8 válido"));

    arena_destroy(arena);
}

// ---- Migrações, cópias de segurança, a trava e o arquivo só de leitura -------------------------

// Uma pasta só do teste, com acento (o caminho é UTF-8 até o sistema, também no Windows):
// "<pasta temporária>/concurseiro-test-db-<pid>-<nome>".
static Str8 test_temp_folder(Arena *arena, const char *name)
{
    Str8 dir = test_temp_dir();
    Str8 folder = str8_fmt(arena, "%.*s/concurseiro-test-db-%d-%s", (int) dir.len,
                           (const char *) dir.data, (int) getpid(), name);
    Str8 error = {};
    CHECK(file_make_dirs(arena, folder, &error));
    return folder;
}

static Str8 test_join(Arena *arena, Str8 dir, const char *name)
{
    return str8_fmt(arena, "%.*s/%s", (int) dir.len, (const char *) dir.data, name);
}

// Os nomes da pasta `dir` (vazia se ela não existe).
static Str8List test_list(Arena *arena, Str8 dir)
{
    Str8List names = {};
    Str8 error = {};
    if (!file_list_dir(arena, dir, &names, &error)) {
        names = (Str8List) {};
    }
    return names;
}

// Apaga a pasta do teste com tudo o que tem dentro (arquivos e pastas, um nível de cada vez).
static void test_remove_folder(Arena *arena, Str8 folder)
{
    Str8List names = test_list(arena, folder);
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 path = str8_fmt(arena, "%.*s/%.*s", (int) folder.len, (const char *) folder.data,
                             (int) n->string.len, (const char *) n->string.data);
        FileInfo info = {};
        Str8 error = {};
        CHECK(file_info(arena, path, &info, &error));
        if (info.kind == FILE_KIND_DIRECTORY) {
            test_remove_folder(arena, path);
        } else {
            CHECK(file_delete(arena, path, &error));
        }
    }
    CHECK(test_remove_dir(arena, folder));
}

// O primeiro valor de `sql` num arquivo de banco, por uma conexão de fora do módulo (como um
// agente com o sqlite3): o inteiro em `value` e o texto em `text` (podem ser nulos).
static void test_raw_query(Arena *arena, Str8 path, const char *sql, i64 *value, Str8 *text)
{
    sqlite3 *conn = nullptr;
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &conn, SQLITE_OPEN_READONLY, nullptr);
    CHECK_EQ_INT(rc, SQLITE_OK);
    if (rc == SQLITE_OK) {
        rc = sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr);
        CHECK_EQ_INT(rc, SQLITE_OK);
    }
    if (rc == SQLITE_OK) {
        rc = sqlite3_step(stmt);
        CHECK_EQ_INT(rc, SQLITE_ROW);
    }
    if (value != nullptr) {
        *value = rc == SQLITE_ROW ? sqlite3_column_int64(stmt, 0) : -1;
    }
    if (text != nullptr) {
        *text = rc == SQLITE_ROW ? str8_copy(arena, db_column_view(stmt, 0)) : (Str8) {};
    }
    sqlite3_finalize(stmt);
    CHECK_EQ_INT(sqlite3_close(conn), SQLITE_OK);
}

static i64 test_raw_i64(Arena *arena, Str8 path, const char *sql)
{
    i64 value = -1;
    test_raw_query(arena, path, sql, &value, nullptr);
    return value;
}

// O esquema de hoje com uma migração de ensaio depois da última: `body` e a versão nova
// (DB_SCHEMA_VERSION + 1) em user_version. O banco novo nasce do base e recebe a de ensaio depois,
// como receberá a próxima migração de verdade.
static Db_Schema test_schema_plus(Arena *arena, const char *body)
{
    Str8 *list = PUSH_ARRAY(arena, Str8, ARRAY_COUNT(DB_MIGRATIONS) + 1u);
    memcpy(list, DB_MIGRATIONS, sizeof(DB_MIGRATIONS));
    list[ARRAY_COUNT(DB_MIGRATIONS)] =
        str8_fmt(arena, "%s PRAGMA user_version = %lld;", body, (long long) DB_SCHEMA_VERSION + 1);
    return (Db_Schema) {.migrations = list,
                        .count = DB_SCHEMA_VERSION + 1,
                        .base = {DB_SQL_ESQUEMA_BASE, sizeof(DB_SQL_ESQUEMA_BASE)},
                        .base_version = DB_BASE_VERSION};
}

static Db *test_open_schema(Arena *arena, Str8 path, const Db_Schema *schema, Db_Failure *failure,
                            Str8 *error)
{
    return db_open_schema(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP}, schema, failure,
                          error);
}

// As cópias automáticas de "concurseiro" em `backup` (db_backup_stamp), e se `name` está lá.
static u32 test_backup_count(Arena *arena, Str8 backup, const char *name, bool *has)
{
    u32 count = 0;
    *has = false;
    Str8List names = test_list(arena, backup);
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 stamp = {};
        count += db_backup_stamp(n->string, S8("concurseiro"), &stamp) ? 1u : 0u;
        *has = *has || (name != nullptr && str8_equal(n->string, str8_cstr(name)));
    }
    return count;
}

// A cópia automática da versão `version` em `backup` (a única: "concurseiro-v<versão>-...db").
static Str8 test_backup_of(Arena *arena, Str8 backup, i64 version)
{
    Str8 found = {};
    Str8 prefix = str8_fmt(arena, "concurseiro-v%lld-", (long long) version);
    Str8List names = test_list(arena, backup);
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 stamp = {};
        if (str8_starts_with(n->string, prefix) &&
            db_backup_stamp(n->string, S8("concurseiro"), &stamp)) {
            CHECK(found.len == 0); // uma só
            found = test_join(arena, backup, str8_to_cstr(arena, n->string));
        }
    }
    return found;
}

// A rotação também por bytes: as cópias velhas maiores que a nova saem quando, somadas, passam de
// DB_BACKUP_BUDGET vezes a mais nova (que fica sempre), mesmo abaixo de DB_BACKUP_KEEP.
TEST(test_backup_rotation_budget)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "rotação");
    Str8 error = {};
    u8 *bytes = PUSH_ARRAY(arena, u8, 1200);
    memset(bytes, 'x', 1200);
    test_write_file(arena, test_join(arena, folder, "concurseiro-v20-20200110-000000.db"),
                    str8(bytes, 1000)); // a nova
    for (u32 day = 1; day <= 5; day++) {
        test_write_file(
            arena,
            test_join(
                arena, folder,
                str8_to_cstr(arena, str8_fmt(arena, "concurseiro-v19-202001%02u-000000.db", day))),
            str8(bytes, 1200));
    }
    db_backup_rotate(arena, folder, '/', S8("concurseiro"));
    bool has = false;
    // 1000 + 1200 cabem em 3000; mais 1200, não.
    CHECK_EQ_INT(test_backup_count(arena, folder, "concurseiro-v20-20200110-000000.db", &has), 2);
    CHECK(has);
    CHECK_EQ_INT(test_backup_count(arena, folder, "concurseiro-v19-20200105-000000.db", &has), 2);
    CHECK(has); // a velha mais nova
    Str8List left = test_list(arena, folder);
    for (Str8Node *n = left.first; n != nullptr; n = n->next) {
        CHECK(file_delete(arena, test_join(arena, folder, str8_to_cstr(arena, n->string)), &error));
    }
    CHECK(file_remove_dir(arena, folder, &error));
    arena_destroy(arena);
}

// Uma migração que reconstrói uma tabela-pai (cargo, de onde item desce em cascata), o jeito do
// SQLite de mudar uma restrição: as filhas ficam. Antes dela, a cópia do banco inteiro na versão de
// partida, e a rotação deixa as 10 automáticas mais novas sem tocar nas outras.
TEST(test_migration_rebuilds_parent)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "migração");
    Str8 path = test_join(arena, folder, "concurseiro.db");
    Str8 backup = test_join(arena, folder, "backup");
    Str8 error = {};

    // O banco de partida: o esquema de hoje, com o edital real e progresso. Banco novo não tem o
    // que perder: nenhuma cópia.
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        test_remove_folder(arena, folder);
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_edital_real, nullptr));
    CHECK(test_set_done(db, arena, TEST_CARGO_REAL "/raciocinio-logico/aritmetica/porcentagem",
                        true, "2026-11-19"));
    db_close(db);
    FileInfo info = {};
    CHECK(file_info(arena, backup, &info, &error) && info.kind == FILE_KIND_MISSING);
    i64 items = test_raw_i64(arena, path, "SELECT count(*) FROM item");
    CHECK_EQ_INT(items, 210);

    // Cópias que já estavam lá: 12 automáticas mais velhas (uma aberta, com o -wal ao lado), uma
    // interrompida pela metade (o .tmp), uma feita à mão e uma automática de outro banco da pasta.
    CHECK(file_make_dirs(arena, backup, &error));
    for (u32 day = 1; day <= 12; day++) {
        Str8 name = str8_fmt(arena, "%.*s/concurseiro-v16-202001%02u-000000.db", (int) backup.len,
                             (const char *) backup.data, day);
        test_write_file(arena, name, S8("cópia velha"));
    }
    test_write_file(arena, test_join(arena, backup, "concurseiro-v16-20200101-000000.db-wal"),
                    S8("wal"));
    test_write_file(arena, test_join(arena, backup, "concurseiro-v16-20200105-000000.db.tmp"),
                    S8("pela metade"));
    test_write_file(arena, test_join(arena, backup, "concurseiro-antes-de-tudo.db"), S8("à mão"));
    test_write_file(arena, test_join(arena, backup, "demonstracao-v16-20200101-000000.db"),
                    S8("outro"));

    // A migração de ensaio: cargo reconstruída com o texto que o próprio banco guarda dela e do
    // índice.
    Str8 table = {};
    Str8 index = {};
    test_raw_query(arena, path, "SELECT sql FROM sqlite_schema WHERE name = 'cargo'", nullptr,
                   &table);
    test_raw_query(arena, path,
                   "SELECT group_concat(sql, '; ') FROM sqlite_schema WHERE tbl_name = 'cargo' "
                   "AND type = 'index' AND sql IS NOT NULL",
                   nullptr, &index);
    CHECK(table.len > 0 && index.len > 0);
    Str8 rebuild = str8_fmt(arena,
                            "CREATE TABLE teste_cargo AS SELECT * FROM cargo; DROP TABLE cargo; "
                            "%.*s; %.*s; INSERT INTO cargo SELECT * FROM teste_cargo; "
                            "DROP TABLE teste_cargo;",
                            (int) table.len, (const char *) table.data, (int) index.len,
                            (const char *) index.data);
    Db_Schema schema = test_schema_plus(arena, str8_to_cstr(arena, rebuild));
    Db_Failure failure = DB_FAILURE_DATABASE;
    db = test_open_schema(arena, path, &schema, &failure, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        fprintf(stderr, "    db_open: %.*s\n", (int) error.len, (const char *) error.data);
    } else {
        i64 value = 0;
        CHECK(db_query_i64(db->conn, arena, "PRAGMA user_version", "", &value, &error));
        CHECK_EQ_INT(value, DB_SCHEMA_VERSION + 1);
        CHECK(db_query_i64(db->conn, arena, "PRAGMA foreign_keys", "", &value, &error));
        CHECK_EQ_INT(value, 1); // religadas depois de migrar
        Db_Cargo cargo = test_load(db, arena);
        CHECK_EQ_INT(cargo.leaf_count, 164);
        CHECK_EQ_INT(cargo.done_count, 1);
        CHECK(db_verify(db, arena, &error));
        db_close(db);
    }
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT count(*) FROM item"), items);

    // A cópia: o banco inteiro na versão de partida, completo; a rotação deixou 10 automáticas (a
    // nova e as 9 velhas mais novas), apagou o .tmp e não tocou no resto.
    Str8 copy = test_backup_of(arena, backup, DB_SCHEMA_VERSION);
    CHECK(copy.len > 0);
    if (copy.len > 0) {
        CHECK_EQ_INT(test_raw_i64(arena, copy, "PRAGMA user_version"), DB_SCHEMA_VERSION);
        CHECK_EQ_INT(test_raw_i64(arena, copy, "SELECT count(*) FROM item"), items);
        CHECK_EQ_INT(test_raw_i64(arena, copy, "SELECT count(*) FROM marcacao"), 1);
        CHECK_EQ_INT(test_raw_i64(arena, copy, "PRAGMA application_id"), DB_APPLICATION_ID);
        CHECK_EQ_INT(
            test_raw_i64(arena, copy,
                         "SELECT count(*) FROM pragma_quick_check WHERE quick_check <> 'ok'"),
            0);
    }
    Str8List left = test_list(arena, backup);
    for (Str8Node *n = left.first; n != nullptr; n = n->next) {
        CHECK(!str8_ends_with(n->string, S8(".tmp")));
    }
    bool has = false;
    CHECK_EQ_INT(test_backup_count(arena, backup, nullptr, &has), 10);
    const char *gone[] = {
        "concurseiro-v16-20200101-000000.db", "concurseiro-v16-20200101-000000.db-wal",
        "concurseiro-v16-20200102-000000.db", "concurseiro-v16-20200103-000000.db",
        "concurseiro-v16-20200105-000000.db.tmp"};
    for (u32 i = 0; i < ARRAY_COUNT(gone); i++) {
        test_backup_count(arena, backup, gone[i], &has);
        CHECK(!has);
    }
    const char *kept[] = {"concurseiro-v16-20200104-000000.db",
                          "concurseiro-v16-20200112-000000.db", "concurseiro-antes-de-tudo.db",
                          "demonstracao-v16-20200101-000000.db"};
    for (u32 i = 0; i < ARRAY_COUNT(kept); i++) {
        test_backup_count(arena, backup, kept[i], &has);
        CHECK(has);
    }

    // Em dia: abrir de novo não copia nem migra.
    db = test_open_schema(arena, path, &schema, &failure, &error);
    CHECK(db != nullptr);
    db_close(db);
    CHECK_EQ_INT(test_backup_count(arena, backup, nullptr, &has), 10);

    test_remove_folder(arena, folder);
    arena_destroy(arena);
}

// Um banco da versão 17 (a do banco do dono em 21/11), com um pouco de tudo: edital e marcação,
// um dia de plano com blocos, tarefas e progresso, sessão de foco, questão, bateria, tentativa,
// simulado, observação e etapa. Montado por SQL cru sobre as 17 primeiras migrações (o código de
// hoje não escreve num esquema velho), para valer também quando vierem migrações depois.
static const char TEST_V17_FIXTURE[] =
    "INSERT INTO edital (chave, orgao, numero, banca, publicado_em, prova_em, fonte) VALUES "
    "('e1', 'Órgão', '001/2026', 'Banca', '2026-01-10', '2026-12-20', 'https://e.org/a.pdf');"
    "INSERT INTO cargo (chave, edital, nome) VALUES ('e1/c1', 'e1', 'Analista');"
    "INSERT INTO item (chave, cargo, pai, ordem, nome, questoes, valor_centesimos) VALUES "
    "('e1/c1/m1', 'e1/c1', NULL, 0, 'Matéria', 10, 100);"
    "INSERT INTO item (chave, cargo, pai, ordem, nome) VALUES "
    "('e1/c1/m1/t1', 'e1/c1', 'e1/c1/m1', 0, 'Tópico 1'), "
    "('e1/c1/m1/t2', 'e1/c1', 'e1/c1/m1', 1, 'Tópico 2');"
    "INSERT INTO marcacao (item, concluido_em) VALUES ('e1/c1/m1/t1', '2026-11-18');"
    "INSERT INTO configuracao VALUES ('cargo_ativo', 'e1/c1'), ('tema', 'escuro');"
    "INSERT INTO crono_plano (id, chave, autor, escrito_em, importado_em) VALUES "
    "(1, 'semana', 'claude', '2026-11-16 08:00:00', '2026-11-16 08:01:00');"
    "INSERT INTO crono_dia VALUES ('2026-11-18', 1, 'Dia', NULL);"
    "INSERT INTO crono_bloco (data, chave, ordem, tipo, titulo, inicio, minutos, principal, "
    "adicional) VALUES ('2026-11-18', 'manha', 0, 'teoria', 'Teoria', '08:00', 60, 1, 0), "
    "('2026-11-18', 'tarde', 1, 'questoes', 'Questões', NULL, 30, 0, 0);"
    "INSERT INTO crono_bloco_item VALUES ('2026-11-18', 'manha', 'e1/c1/m1/t1', 0);"
    "INSERT INTO crono_tarefa (data, bloco, chave, ordem, texto, meta, unidade) VALUES "
    "('2026-11-18', 'manha', 'ler', 0, 'Ler', NULL, NULL), "
    "('2026-11-18', 'tarde', 'q', 0, 'Questões', 10, 'questoes');"
    "INSERT INTO crono_tarefa_feito (data, bloco, tarefa, quantidade, atualizado_em) VALUES "
    "('2026-11-18', 'manha', 'ler', 1, '2026-11-18 09:00:00');"
    "INSERT INTO crono_bloco_feito VALUES ('2026-11-18', 'manha', '2026-11-18 09:05:00');"
    "INSERT INTO sessao_foco (inicio, fim, segundos, bloco_data, bloco) VALUES "
    "('2026-11-18 08:00:00', '2026-11-18 09:00:00', 3600, '2026-11-18', 'manha');"
    "INSERT INTO ia_lote (id, formato, chave, autor, escrito_em, importado_em) VALUES "
    "(1, 'questoes', 'lote-q', 'claude', '2026-11-15 10:00:00', '2026-11-15 10:01:00'), "
    "(2, 'observacoes', 'lote-o', 'claude', '2026-11-18 20:00:00', '2026-11-18 20:01:00');"
    "INSERT INTO questao (chave, formato, enunciado, gabarito, explicacao, dificuldade, origem, "
    "estado, validacao, validada_em, versao, autor, lote, criado_em, alterado_em) VALUES "
    "('q1', 'certo_errado', 'Enunciado.', 'certo', 'Porque sim.', 'media', 'gerada', 'validada', "
    "'conferida', '2026-11-15', 1, 'claude', 1, '2026-11-15 10:01:00', '2026-11-15 10:01:00');"
    "INSERT INTO questao_item VALUES ('q1', 'e1/c1/m1/t1', 0, 1);"
    "INSERT INTO questao_versao (questao, versao, formato, gabarito, conteudo, autor, lote, "
    "alterado_em) VALUES ('q1', 1, 'certo_errado', 'certo', '{}', 'claude', 1, "
    "'2026-11-15 10:01:00');"
    "INSERT INTO bateria (chave, titulo, autor, lote, criado_em, alterado_em) VALUES "
    "('bat1', 'Bateria', 'claude', 1, '2026-11-15 10:01:00', '2026-11-15 10:01:00');"
    "INSERT INTO bateria_questao VALUES ('bat1', 'q1', 1);"
    "INSERT INTO crono_bloco_bateria VALUES ('2026-11-18', 'tarde', 'bat1', 0);"
    "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, bateria, "
    "respondida_em) VALUES ('q1', 1, 1, 'certo', 1, 40, 'treino', 'bat1', '2026-11-18 14:00:00');"
    "INSERT INTO simulado (chave, titulo, cargo, duracao_min, autor, lote, criado_em, alterado_em) "
    "VALUES ('sim1', 'Simulado', 'e1/c1', 60, 'claude', 1, '2026-11-15 10:01:00', "
    "'2026-11-15 10:01:00');"
    "INSERT INTO simulado_questao VALUES ('sim1', 'q1', 1, 'e1/c1/m1', 100);"
    "INSERT INTO observacao (chave, tipo, data, texto, base, autor, lote, importado_em) VALUES "
    "('obs1', 'situacao', '2026-11-18', 'Tudo certo.', 'v_dia', 'claude', 2, "
    "'2026-11-18 20:01:00');"
    "INSERT INTO observacao_etapa VALUES (2, 'teoria');";

// As linhas de cada tabela da fixture, pelo nome de antes (depois da migração 18, as do cronograma,
// das baterias, dos simulados e das observações são visões do cargo ativo, com as mesmas linhas).
static const char *const TEST_V17_COUNTS[] = {
    "SELECT count(*) FROM item",
    "SELECT count(*) FROM marcacao",
    "SELECT count(*) FROM configuracao",
    "SELECT count(*) FROM crono_dia",
    "SELECT count(*) FROM crono_bloco",
    "SELECT count(*) FROM crono_bloco_item",
    "SELECT count(*) FROM crono_tarefa",
    "SELECT count(*) FROM crono_tarefa_feito",
    "SELECT count(*) FROM crono_bloco_feito",
    "SELECT count(*) FROM crono_bloco_bateria",
    "SELECT count(*) FROM sessao_foco",
    "SELECT count(*) FROM questao",
    "SELECT count(*) FROM tentativa",
    "SELECT count(*) FROM bateria",
    "SELECT count(*) FROM bateria_questao",
    "SELECT count(*) FROM simulado",
    "SELECT count(*) FROM simulado_questao",
    "SELECT count(*) FROM observacao",
    "SELECT count(*) FROM observacao_etapa",
};

// Aberto pelo programa de hoje: as migrações novas rodam depois da cópia v17, e nada se perde (as
// contagens, as visões de análise e a cópia).
// Uma consulta do teste, todas as linhas da primeira coluna em `lines`.
static void test_select_lines(Arena *arena, Db *db, Str8 sql, Str8List *lines)
{
    Db_Table table = {0};
    Str8 error = {0};
    bool ok = db_select(db, arena, sql, nullptr, 0, 1u << 20u, MB(64), &table, &error);
    if (!ok) {
        fprintf(stderr, "%.*s\n", (int) error.len, (const char *) error.data);
    }
    CHECK(ok && !table.truncated);
    for (u64 r = 0; ok && r < table.row_count; r++) {
        str8_list_push(arena, lines, table.cells[r * table.column_count].text);
    }
}

// O retrato de um banco, uma linha por fato, em ordem: cada objeto do sqlite_schema (o tipo, o
// nome, a tabela e o texto inteiro), as colunas, os índices e as chaves estrangeiras de cada
// tabela, as versões e as linhas de todas as tabelas (com o rowid, nas que o têm), menos as de
// `skip` (o diário, cujo instante é o do relógio).
static Str8List test_schema_portrait(Arena *arena, Db *db, const char *skip)
{
    Str8List lines = {0};
    static const char *const facts[] = {
        "SELECT 'obj|' || type || '|' || name || '|' || tbl_name || '|' || coalesce(sql, '') "
        "FROM sqlite_schema ORDER BY type, name",
        "SELECT 'col|' || m.name || '|' || p.cid || '|' || p.name || '|' || p.type || '|' || "
        "p.\"notnull\" || '|' || coalesce(p.dflt_value, '') || '|' || p.pk || '|' || p.hidden "
        "FROM sqlite_schema AS m, pragma_table_xinfo(m.name) AS p WHERE m.type = 'table' "
        "ORDER BY m.name, p.cid",
        "SELECT 'idx|' || m.name || '|' || l.name || '|' || l.\"unique\" || '|' || l.origin || "
        "'|' || l.partial || '|' || x.seqno || '|' || coalesce(x.name, '') || '|' || x.\"desc\" "
        "|| '|' || x.coll || '|' || x.key FROM sqlite_schema AS m, pragma_index_list(m.name) AS l, "
        "pragma_index_xinfo(l.name) AS x WHERE m.type = 'table' ORDER BY m.name, l.name, x.seqno",
        "SELECT 'fk|' || m.name || '|' || f.id || '|' || f.seq || '|' || f.\"table\" || '|' || "
        "f.\"from\" || '|' || coalesce(f.\"to\", '') || '|' || f.on_update || '|' || f.on_delete "
        "FROM sqlite_schema AS m, pragma_foreign_key_list(m.name) AS f WHERE m.type = 'table' "
        "ORDER BY m.name, f.id, f.seq",
        "SELECT 'versao|' || (SELECT user_version FROM pragma_user_version) || '|' || "
        "(SELECT application_id FROM pragma_application_id)",
    };
    for (u32 i = 0; i < ARRAY_COUNT(facts); i++) {
        test_select_lines(arena, db, str8_cstr(facts[i]), &lines);
    }
    // Cada tabela com a lista das colunas dela: "+nome|"a", "b"" (o + é a que tem rowid).
    Str8List tables = {0};
    test_select_lines(arena, db,
                      S8("SELECT iif(m.sql LIKE '%WITHOUT ROWID%', '-', '+') || m.name || '|' || "
                         "(SELECT group_concat('\"' || p.name || '\"', ', ') FROM "
                         "(SELECT name FROM pragma_table_xinfo(m.name) WHERE hidden <> 1 "
                         "ORDER BY cid) AS p) FROM sqlite_schema AS m WHERE m.type = 'table' "
                         "ORDER BY m.name"),
                      &tables);
    for (const Str8Node *t = tables.first; t != nullptr; t = t->next) {
        bool rowid = t->string.data[0] == '+';
        u64 bar = str8_find(t->string, S8("|"), 0);
        Str8 name = str8_substr(t->string, 1, bar);
        Str8 columns = str8_skip(t->string, bar + 1);
        if (skip != nullptr && str8_equal(name, str8_cstr(skip))) {
            continue;
        }
        test_select_lines(arena, db,
                          str8_fmt(arena,
                                   "SELECT 'linha|%.*s|' || json_array(%s%.*s) FROM \"%.*s\"",
                                   (int) name.len, (const char *) name.data, rowid ? "rowid, " : "",
                                   (int) columns.len, (const char *) columns.data, (int) name.len,
                                   (const char *) name.data),
                          &lines);
    }
    return lines;
}

// Os dois retratos iguais; senão, a primeira linha que difere (os retratos têm milhares).
static void test_portraits_equal(Str8List a, Str8List b)
{
    const Str8Node *x = a.first;
    const Str8Node *y = b.first;
    u64 line = 1;
    while (x != nullptr && y != nullptr && str8_equal(x->string, y->string)) {
        x = x->next;
        y = y->next;
        line++;
    }
    if (x != nullptr || y != nullptr) {
        Str8 left = x != nullptr ? x->string : S8("(fim)");
        Str8 right = y != nullptr ? y->string : S8("(fim)");
        fprintf(stderr, "  linha %llu:\n    cadeia: %.*s\n    base:   %.*s\n",
                (unsigned long long) line, (int) MIN(left.len, 400u), (const char *) left.data,
                (int) MIN(right.len, 400u), (const char *) right.data);
    }
    CHECK(x == nullptr && y == nullptr);
    CHECK_EQ_INT((i64) a.count, (i64) b.count);
}

// O esquema base (D5) é o banco da cadeia inteira: o mesmo sqlite_schema byte a byte, as mesmas
// colunas, índices, chaves estrangeiras e linhas de partida, as mesmas versões; e a mesma
// importação dá as mesmas linhas nos dois. O base em arquivo roda o script (o banco em memória
// viria da imagem guardada); a cadeia, num esquema sem base. Falha quando a cadeia mudou e o base
// não foi gerado de novo (scripts/consolidar_esquema.py).
TEST(test_esquema_base)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "base");
    test_remove_db(arena, path);
    Str8 error = {0};
    Db_Schema chain_schema = {.migrations = DB_MIGRATIONS, .count = DB_SCHEMA_VERSION};
    Db *chain = test_open_schema(arena, S8(":memory:"), &chain_schema, nullptr, &error);
    Db *base = db_open(arena, path, &error);
    ASSERT(chain != nullptr && base != nullptr);
    test_portraits_equal(test_schema_portrait(arena, chain, nullptr),
                         test_schema_portrait(arena, base, nullptr));
    Str8List problems = {0};
    test_select_lines(arena, base,
                      S8("SELECT integrity_check FROM pragma_integrity_check "
                         "WHERE integrity_check <> 'ok'"),
                      &problems);
    CHECK_EQ_INT((i64) problems.count, 0);
    // A mesma importação: os gatilhos dos dois fazem o mesmo.
    CHECK(db_import_edital(chain, arena, test_edital_real, nullptr, &error));
    CHECK(db_import_edital(base, arena, test_edital_real, nullptr, &error));
    test_portraits_equal(test_schema_portrait(arena, chain, "mudanca"),
                         test_schema_portrait(arena, base, "mudanca"));
    db_close(chain);
    db_close(base);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

TEST(test_open_v17_database)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "v17");
    Str8 path = test_join(arena, folder, "concurseiro.db");
    Str8 backup = test_join(arena, folder, "backup");
    Str8 error = {};

    Db_Schema v17 = {.migrations = DB_MIGRATIONS, .count = 17};
    Db *db = test_open_schema(arena, path, &v17, nullptr, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        test_remove_folder(arena, folder);
        arena_destroy(arena);
        return;
    }
    db_close(db);
    test_raw_exec(arena, path, TEST_V17_FIXTURE);
    CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), 17);
    i64 before[ARRAY_COUNT(TEST_V17_COUNTS)] = {};
    for (u32 i = 0; i < ARRAY_COUNT(TEST_V17_COUNTS); i++) {
        before[i] = test_raw_i64(arena, path, TEST_V17_COUNTS[i]);
        CHECK(before[i] > 0);
    }

    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        Db_Cargo cargo = test_load(db, arena);
        CHECK_EQ_INT(cargo.leaf_count, 2);
        CHECK_EQ_INT(cargo.done_count, 1);
        Str8 theme = {};
        CHECK(db_get_setting(db, arena, S8("tema"), &theme, &error));
        CHECK_STR8(theme, S8("escuro"));
        CHECK(db_verify(db, arena, &error));
        db_close(db);
    }
    CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), DB_SCHEMA_VERSION);
    // Nada se perde, e as conclusões seguem os itens: desde a migração 50 os objetivos contam. A
    // manhã (o objetivo "Ler" feito às 09:00) conclui sozinha nele, no lugar da marca à mão; a
    // tarde (a bateria respondida, mas 0 de 10 questões no contador) fica por concluir.
    for (u32 i = 0; i < ARRAY_COUNT(TEST_V17_COUNTS); i++) {
        CHECK_EQ_INT(test_raw_i64(arena, path, TEST_V17_COUNTS[i]), before[i]);
    }
    CHECK_EQ_INT(test_raw_i64(arena, path,
                              "SELECT count(*) FROM crono_bloco_feito_todos "
                              "WHERE bloco = 'manha' AND por = 'auto' "
                              "AND concluido_em = '2026-11-18 09:00:00'"),
                 1);
    // Tudo ficou com o cargo ativo de antes, e as visões de análise contam o mesmo.
    CHECK_EQ_INT(
        test_raw_i64(arena, path,
                     "SELECT (SELECT count(*) FROM crono_bloco_todos WHERE cargo = 'e1/c1')"
                     " + (SELECT count(*) FROM bateria_todos WHERE cargo = 'e1/c1')"
                     " + (SELECT count(*) FROM observacao_todos WHERE cargo = 'e1/c1')"
                     " + (SELECT count(*) FROM sessao_foco_todos WHERE cargo = 'e1/c1')"),
        5);
    CHECK_EQ_INT(test_raw_i64(arena, path,
                              "SELECT blocos * 10 + blocos_feitos FROM v_dia "
                              "WHERE data = '2026-11-18'"),
                 21); // dois blocos, a manhã feita
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT feitas FROM v_bateria WHERE chave = 'bat1'"), 1);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT count(*) FROM v_simulado"), 1);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT id FROM v_observacao WHERE chave = 'obs1'"), 1);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT etapa = 'teoria' FROM v_etapa"), 1);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT count(*) FROM v_tentativa"), 1);
    CHECK_EQ_INT(test_raw_i64(arena, path,
                              "SELECT sum(segundos) FROM v_tempo_estudo WHERE dia = '2026-11-18'"),
                 40);
    bool has = false;
    CHECK_EQ_INT(test_backup_count(arena, backup, nullptr, &has), 1);
    Str8 copy = test_backup_of(arena, backup, 17);
    CHECK(copy.len > 0);
    if (copy.len > 0) {
        CHECK_EQ_INT(test_raw_i64(arena, copy, "PRAGMA user_version"), 17);
        for (u32 i = 0; i < ARRAY_COUNT(TEST_V17_COUNTS); i++) {
            CHECK_EQ_INT(test_raw_i64(arena, copy, TEST_V17_COUNTS[i]), before[i]);
        }
    }
    test_remove_folder(arena, folder);
    arena_destroy(arena);
}

// Um processo derrubado no meio de uma escrita longa. O filho (fork) morre por _exit, sem fechar
// nada, depois de `test_kill_after` chamadas do progress handler, que sqlite3_auto_extension liga
// em toda conexão que ele abre; com 0, só conta (o pai mede quantas há no caminho inteiro e mata em
// cada quarto dele). Só no POSIX: o que se prova é o arranjo das transações (cada migração é uma, a
// cópia de segurança vem dentro da primeira, a importação inteira é outra), o mesmo no Windows.
#ifndef _WIN32
#    include <sys/wait.h>

static u64 test_kill_after;
static u64 test_kill_seen;

static int test_kill_progress(void *unused)
{
    (void) unused;
    test_kill_seen++;
    if (test_kill_after > 0 && test_kill_seen >= test_kill_after) {
        _exit(9);
    }
    return 0;
}

static int test_kill_entry(sqlite3 *conn, char **error, const sqlite3_api_routines *api)
{
    (void) error;
    (void) api;
    sqlite3_progress_handler(conn, 50, test_kill_progress, nullptr);
    return SQLITE_OK;
}

typedef void Test_KillRun(Arena *arena, Str8 path);

// Quantas chamadas `run` faz sobre o banco que `fresh` prepara, sem morrer.
static u64 test_kill_count(Arena *arena, Str8 path, Test_KillRun *fresh, Test_KillRun *run)
{
    fresh(arena, path);
    test_kill_after = 0;
    test_kill_seen = 0;
    CHECK(sqlite3_auto_extension((void (*)(void)) test_kill_entry) == SQLITE_OK);
    run(arena, path);
    sqlite3_reset_auto_extension();
    return test_kill_seen;
}

// `run` num filho que morre na chamada `after`; true se ele morreu ali (e não antes, por outro
// motivo, nem depois, inteiro).
static bool test_kill_at(Arena *arena, Str8 path, Test_KillRun *run, u64 after)
{
    fflush(nullptr); // o filho herda os buffers: sem isto, o que estava neles sairia duas vezes
    pid_t pid = fork();
    if (pid == 0) {
        test_kill_after = after;
        test_kill_seen = 0;
        (void) sqlite3_auto_extension((void (*)(void)) test_kill_entry);
        run(arena, path);
        _exit(0);
    }
    int status = 0;
    CHECK(pid > 0 && waitpid(pid, &status, 0) == pid);
    return WIFEXITED(status) && WEXITSTATUS(status) == 9;
}

static void test_kill_fresh_v17(Arena *arena, Str8 path)
{
    Str8 error = {};
    Db_Schema v17 = {.migrations = DB_MIGRATIONS, .count = 17};
    Db *db = test_open_schema(arena, path, &v17, nullptr, &error);
    ASSERT(db != nullptr);
    db_close(db);
    test_raw_exec(arena, path, TEST_V17_FIXTURE);
}

static void test_kill_open(Arena *arena, Str8 path)
{
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    if (db != nullptr) {
        db_close(db);
    }
}

static void test_kill_fresh_empty(Arena *arena, Str8 path)
{
    test_kill_open(arena, path); // o esquema atual, sem nada
}

static void test_kill_import(Arena *arena, Str8 path)
{
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    ASSERT(db != nullptr);
    (void) db_import_edital(db, arena, test_edital_real, nullptr, &error);
    db_close(db);
}

// A pasta do banco, vazia de novo (o banco, o -wal e as cópias de segurança de antes saem).
static Str8 test_kill_reset(Arena *arena, Str8 folder)
{
    test_remove_folder(arena, folder);
    Str8 error = {};
    CHECK(file_make_dirs(arena, folder, &error));
    return test_join(arena, folder, "concurseiro.db");
}

// O estado do WAL da conexão: "ocupado|quadros no log|quadros copiados para o banco" (PRAGMA
// wal_checkpoint(PASSIVE), que copia o que pode sem esperar ninguém).
static void test_wal_state(sqlite3 *conn, i64 out[3])
{
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(conn, "PRAGMA wal_checkpoint(PASSIVE)", -1, &stmt, nullptr) ==
          SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    for (int i = 0; i < 3; i++) {
        out[i] = sqlite3_column_int64(stmt, i);
    }
    sqlite3_finalize(stmt);
}

// Um leitor que segura uma transação longa (a tabela de falhas do Codex): enquanto ele lê o retrato
// antigo, as gravações seguem e o WAL só cresce (o checkpoint não passa dele); solto o leitor, o
// checkpoint alcança o fim e o WAL recomeça do início, sem crescer mais.
TEST(test_long_reader)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "leitor-longo");
    Str8 path = test_kill_reset(arena, folder);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    sqlite3 *reader = nullptr;
    if (db == nullptr || sqlite3_open_v2(str8_to_cstr(arena, path), &reader, SQLITE_OPEN_READONLY,
                                         nullptr) != SQLITE_OK) {
        CHECK(false);
        sqlite3_close(reader);
        db_close(db);
        arena_destroy(arena);
        return;
    }
    CHECK(db_set_setting(db, arena, S8("teste"), S8("antes"), &error));
    CHECK(sqlite3_exec(reader, "BEGIN; SELECT count(*) FROM configuracao;", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    constexpr u32 WRITES = 1500;
    for (u32 i = 0; i < WRITES; i++) {
        CHECK(db_set_setting(db, arena, S8("teste"), str8_fmt(arena, "%u", i), &error));
    }
    i64 held[3] = {};
    test_wal_state(db->conn, held);
    CHECK(held[1] > 1000);    // passou do ponto do checkpoint automático e continuou crescendo
    CHECK(held[2] < held[1]); // o checkpoint não passa do retrato do leitor
    // O leitor continua no retrato dele.
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(reader, "SELECT valor FROM configuracao WHERE chave = 'teste'", -1,
                             &stmt, nullptr) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    CHECK_STR8(str8_cstr((const char *) sqlite3_column_text(stmt, 0)), S8("antes"));
    sqlite3_finalize(stmt);
    // Solto, o checkpoint copia tudo, e as gravações seguintes recomeçam o WAL do início.
    CHECK(sqlite3_exec(reader, "COMMIT;", nullptr, nullptr, nullptr) == SQLITE_OK);
    sqlite3_close(reader);
    i64 freed[3] = {};
    test_wal_state(db->conn, freed);
    CHECK(freed[0] == 0 && freed[2] == freed[1]);
    for (u32 i = 0; i < WRITES; i++) {
        CHECK(db_set_setting(db, arena, S8("teste"), str8_fmt(arena, "depois %u", i), &error));
    }
    i64 after[3] = {};
    test_wal_state(db->conn, after);
    CHECK(after[1] <= 1000 + 16 && after[1] < held[1]); // reaproveitado, sem crescer mais
    db_close(db);
    test_remove_folder(arena, folder);
    arena_destroy(arena);
}

// A migração derrubada recomeça de onde a última transação terminou e chega ao mesmo banco, sem
// perder nada, com a cópia da v17 inteira; a importação derrubada não deixa nada pela metade e a
// seguinte grava tudo.
TEST(test_killed_midway)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "morto");
    Str8 path = test_kill_reset(arena, folder);
    Str8 backup = test_join(arena, folder, "backup");
    Str8 error = {};

    test_kill_fresh_v17(arena, path);
    i64 before[ARRAY_COUNT(TEST_V17_COUNTS)] = {};
    for (u32 i = 0; i < ARRAY_COUNT(TEST_V17_COUNTS); i++) {
        before[i] = test_raw_i64(arena, path, TEST_V17_COUNTS[i]);
    }
    path = test_kill_reset(arena, folder);
    u64 total = test_kill_count(arena, path, test_kill_fresh_v17, test_kill_open);
    CHECK(total > 100);
    u32 between = 0; // as mortes que deixaram o banco entre duas migrações
    for (u64 k = 1; k <= 3; k++) {
        path = test_kill_reset(arena, folder);
        test_kill_fresh_v17(arena, path);
        CHECK(test_kill_at(arena, path, test_kill_open, total * k / 4));
        i64 halfway = test_raw_i64(arena, path, "PRAGMA user_version");
        CHECK(halfway >= 17 && halfway <= DB_SCHEMA_VERSION);
        between += halfway > 17 && halfway < DB_SCHEMA_VERSION ? 1u : 0u;
        Db *db = db_open(arena, path, &error);
        CHECK(db != nullptr);
        if (db != nullptr) {
            CHECK(db_verify(db, arena, &error));
            db_close(db);
        }
        CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), DB_SCHEMA_VERSION);
        for (u32 i = 0; i < ARRAY_COUNT(TEST_V17_COUNTS); i++) {
            // As conclusões pelos itens (test_open_v17_database): a mesma contagem.
            CHECK_EQ_INT(test_raw_i64(arena, path, TEST_V17_COUNTS[i]), before[i]);
        }
        Str8 copy = test_backup_of(arena, backup, 17);
        CHECK(copy.len > 0);
        if (copy.len > 0) {
            for (u32 i = 0; i < ARRAY_COUNT(TEST_V17_COUNTS); i++) {
                CHECK_EQ_INT(test_raw_i64(arena, copy, TEST_V17_COUNTS[i]), before[i]);
            }
        }
    }
    CHECK(between >= 2);

    path = test_kill_reset(arena, folder);
    total = test_kill_count(arena, path, test_kill_fresh_empty, test_kill_import);
    CHECK(total > 100);
    const char *items = "SELECT count(*) FROM item";
    i64 full = test_raw_i64(arena, path, items);
    CHECK(full > 0);
    // A abertura dentro do filho também conta: as mortes caem na importação.
    u64 opening = test_kill_count(arena, test_join(arena, folder, "abrir.db"),
                                  test_kill_fresh_empty, test_kill_open);
    CHECK(opening < total);
    for (u64 k = 1; k <= 3; k++) {
        path = test_kill_reset(arena, folder);
        test_kill_fresh_empty(arena, path);
        CHECK(test_kill_at(arena, path, test_kill_import, opening + (total - opening) * k / 4));
        CHECK_EQ_INT(test_raw_i64(arena, path, items), 0);
        Db *db = db_open(arena, path, &error);
        CHECK(db != nullptr);
        if (db != nullptr) {
            CHECK(db_verify(db, arena, &error));
            CHECK(db_import_edital(db, arena, test_edital_real, nullptr, &error));
            db_close(db);
        }
        CHECK_EQ_INT(test_raw_i64(arena, path, items), full);
    }
    test_remove_folder(arena, folder);
    arena_destroy(arena);
}
#endif

// O cargo dos dados de antes (migração 18) com um cargo ativo que não serve: um que não existe (ou
// nem tem a forma de uma chave de cargo) e nenhum, com dois cargos. Tudo vai para o de menor chave,
// nunca para um cargo que nenhuma tela mostra, e a migração não é desfeita.
TEST(test_v17_cargo_fallback)
{
    Arena *arena = arena_create(0);
    const char *changes[] = {
        "UPDATE configuracao SET valor = 'sem-barra' WHERE chave = 'cargo_ativo';",
        "UPDATE configuracao SET valor = 'e9/c9' WHERE chave = 'cargo_ativo';",
        "DELETE FROM configuracao WHERE chave = 'cargo_ativo';",
    };
    for (u32 i = 0; i < ARRAY_COUNT(changes); i++) {
        Str8 folder = test_temp_folder(arena, "v17-cargo");
        Str8 path = test_join(arena, folder, "concurseiro.db");
        Str8 error = {};
        Db_Schema v17 = {.migrations = DB_MIGRATIONS, .count = 17};
        Db *db = test_open_schema(arena, path, &v17, nullptr, &error);
        CHECK(db != nullptr);
        db_close(db);
        test_raw_exec(arena, path, TEST_V17_FIXTURE);
        test_raw_exec(arena, path,
                      "INSERT INTO cargo (chave, edital, nome) VALUES "
                      "('e1/c2', 'e1', 'Técnico');");
        test_raw_exec(arena, path, changes[i]);
        db = db_open(arena, path, &error);
        CHECK(db != nullptr);
        if (db == nullptr) {
            fprintf(stderr, "    caso %u: %.*s\n", i, (int) error.len, (const char *) error.data);
        }
        db_close(db);
        CHECK_EQ_INT(test_raw_i64(arena, path,
                                  "SELECT count(*) FROM crono_bloco_todos WHERE cargo = 'e1/c1'"),
                     2);
        CHECK_EQ_INT(test_raw_i64(arena, path,
                                  "SELECT count(*) FROM crono_bloco_todos WHERE cargo <> 'e1/c1'"),
                     0);
        test_remove_folder(arena, folder);
    }
    arena_destroy(arena);
}

// Uma migração que deixa linhas apontando para um registro que não existe é desfeita inteira; um
// banco que já chegou assim (mexido por fora, com as chaves desligadas) não migra, com o motivo.
TEST(test_migration_orphan_refused)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "órfã");
    Str8 path = test_join(arena, folder, "concurseiro.db");
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        test_remove_folder(arena, folder);
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_edital_real, nullptr));
    db_close(db);

    Db_Schema orphan = test_schema_plus(arena, "DELETE FROM cargo;");
    Db_Failure failure = DB_FAILURE_DATA;
    CHECK(test_open_schema(arena, path, &orphan, &failure, &error) == nullptr);
    CHECK_CONTAINS(error, str8_to_cstr(arena, str8_fmt(arena,
                                                       "a migração %lld deixaria uma linha "
                                                       "apontando para um registro que não existe "
                                                       "(item → cargo) e foi desfeita",
                                                       (long long) DB_SCHEMA_VERSION + 1)));
    CHECK_EQ_INT(failure, DB_FAILURE_DATABASE);
    CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), DB_SCHEMA_VERSION);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT count(*) FROM cargo"), 1);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT count(*) FROM item"), 210);
    Str8 backup = test_join(arena, folder, "backup");
    bool has = false;
    CHECK_EQ_INT(test_backup_count(arena, backup, nullptr, &has), 1); // a cópia veio antes

    // Mexido por fora (o sqlite3 deixa as chaves estrangeiras desligadas): o cargo sumiu, os itens
    // ficaram. A abertura comum não lê tudo; db_verify acusa; a migração não é aplicada.
    test_raw_exec(arena, path, "DELETE FROM cargo");
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK(!db_verify(db, arena, &error));
        CHECK_CONTAINS(error, "erro ao conferir o banco: há uma linha que aponta para um registro "
                              "que não existe (item → cargo)");
        CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATABASE);
        db_close(db);
    }
    Db_Schema harmless = test_schema_plus(arena, "");
    CHECK(test_open_schema(arena, path, &harmless, &failure, &error) == nullptr);
    CHECK_CONTAINS(error, str8_to_cstr(arena, str8_fmt(arena,
                                                       "o banco já tem uma linha que aponta para "
                                                       "um registro que não existe (item → cargo); "
                                                       "a migração %lld não foi aplicada",
                                                       (long long) DB_SCHEMA_VERSION + 1)));
    CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), DB_SCHEMA_VERSION);
    CHECK_EQ_INT(test_backup_count(arena, backup, nullptr, &has), 1); // sem cópia de banco ruim

    test_remove_folder(arena, folder);
    arena_destroy(arena);
}

// "Ocupado" distinguível: com outra conexão (como outro processo) segurando a trava de escrita, a
// gravação desiste depois da espera do papel com a causa DB_FAILURE_BUSY, e nada muda; a falha
// seguinte, do dado, não herda essa causa; leituras não esperam; a abertura que precisaria migrar
// também desiste.
TEST(test_busy)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "ocupado");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 small = test_json(arena, TEST_EDITAL_PEQUENO);
    CHECK(test_import(db, arena, small, nullptr));

    sqlite3 *other = nullptr;
    CHECK_EQ_INT(sqlite3_open_v2(str8_to_cstr(arena, path), &other, SQLITE_OPEN_READWRITE, nullptr),
                 SQLITE_OK);
    CHECK_EQ_INT(sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), SQLITE_OK);

    CHECK(!db_set_setting(db, arena, S8("tema"), S8("escuro"), &error));
    CHECK_CONTAINS(error, "o banco está em uso por outro programa");
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_BUSY);
    CHECK(!db_import_edital(db, arena, small, nullptr, &error));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_BUSY);
    test_report_refused(db, error); // a falha não é do arquivo: o relatório vazio
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 0);
    CHECK(!db_set_setting(db, arena, S8("chave inválida"), S8("x"), &error));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA);
    Str8 bad_key[] = {S8("e1/c1/m1/g1")}; // tem subitens: não é marcável
    CHECK(!db_set_done(db, arena, bad_key, 1, true, S8("2026-11-19"), &error));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_BUSY); // a trava vem antes da conferência
    Db_Cargo cargo = {};
    CHECK(db_load_cargo(db, arena, &cargo, &error));    // WAL: a leitura não espera
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA); // e esquece a causa anterior

    Db_Schema pending = test_schema_plus(arena, "");
    Db_Failure failure = DB_FAILURE_DATA;
    CHECK(test_open_schema(arena, path, &pending, &failure, &error) == nullptr);
    CHECK_CONTAINS(error, "o banco está em uso por outro programa");
    CHECK_EQ_INT(failure, DB_FAILURE_BUSY);

    CHECK_EQ_INT(sqlite3_exec(other, "ROLLBACK", nullptr, nullptr, nullptr), SQLITE_OK);
    CHECK_EQ_INT(sqlite3_close(other), SQLITE_OK);
    CHECK(db_set_setting(db, arena, S8("tema"), S8("escuro"), &error)); // livre: passa
    CHECK(!db_set_done(db, arena, bad_key, 1, true, S8("2026-11-19"), &error));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA); // agora, sim, o dado

    // A espera de cada papel: o app 250 ms, a ferramenta dos agentes 10 s.
    i64 timeout = 0;
    CHECK(db_query_i64(db->conn, arena, "PRAGMA busy_timeout", "", &timeout, &error));
    CHECK_EQ_INT(timeout, 250);
    db_close(db);
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK(db_query_i64(db->conn, arena, "PRAGMA busy_timeout", "", &timeout, &error));
        CHECK_EQ_INT(timeout, 10000);
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// Um arquivo sem permissão de escrita: recusado na abertura, com o motivo (o SQLite o abriria só
// para leitura, calado, e a primeira gravação do dono falharia longe dali).
TEST(test_readonly_file)
{
#ifndef _WIN32
    if (geteuid() == 0) {
        return; // o root grava em qualquer arquivo
    }
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "leitura");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    CHECK(db != nullptr && test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    db_close(db);
    const char *file = str8_to_cstr(arena, path);
    CHECK_EQ_INT(chmod(file, 0444), 0);
    Db_Failure failure = DB_FAILURE_DATA;
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP}, &failure, &error);
    CHECK(db == nullptr);
    CHECK_CONTAINS(error, "o arquivo só pode ser lido, não gravado");
    CHECK_EQ_INT(failure, DB_FAILURE_DATABASE);
    db_close(db);
    CHECK_EQ_INT(chmod(file, 0644), 0);
    test_remove_db(arena, path);
    arena_destroy(arena);
#endif
}

// ---- Relatório de importação -------------------------------------------------------------------

// A falha `i` do relatório da última chamada: caminho, código e motivo.
static void test_report_failure_is(Db *db, u32 i, const char *path, const char *code,
                                   const char *message)
{
    Db_ImportReport report = db_last_import_report(db);
    CHECK(i < report.failure_count);
    if (i >= report.failure_count) {
        return;
    }
    CHECK_STR8(report.failures[i].path, str8_cstr(path));
    CHECK_STR8(report.failures[i].code, str8_cstr(code));
    CHECK_STR8(report.failures[i].message, str8_cstr(message));
}

// O objeto `i` do relatório da última chamada.
static void test_report_object_is(Db *db, u32 i, const char *kind, const char *key,
                                  const char *outcome)
{
    Db_ImportReport report = db_last_import_report(db);
    CHECK(i < report.object_count);
    if (i >= report.object_count) {
        return;
    }
    CHECK_STR8(report.objects[i].kind, str8_cstr(kind));
    CHECK_STR8(report.objects[i].key, str8_cstr(key));
    CHECK_STR8(report.objects[i].outcome, str8_cstr(outcome));
}

// O relatório da importação do edital: todas as falhas (até 50) na ordem do arquivo, com o caminho
// JSON e o código; a falha do arquivo inteiro e a do formato; e, aceito, o resultado de cada objeto
// (o edital, o cargo e cada item: novo, alterado, igual ou apagado), na ordem do arquivo.
TEST(test_import_report_edital)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    Str8 error = {};

    // A lista de códigos: cada um uma vez, com o que quer dizer.
    u32 code_count = 0;
    const Db_ImportCode *codes = db_import_codes(&code_count);
    CHECK_EQ_INT(code_count, 18);
    for (u32 i = 0; i < code_count; i++) {
        CHECK(codes[i].code != nullptr && codes[i].meaning != nullptr && codes[i].meaning[0] != 0);
        for (u32 j = 0; j < i; j++) {
            CHECK(strcmp(codes[i].code, codes[j].code) != 0);
        }
    }

    // Três falhas em lugares diferentes: todas, na ordem do arquivo; a primeira é a de `error`.
    Str8 three = test_json_edit(arena, base, "$.materias[1].extra", "1");
    three = test_json_edit(arena, three, "$.materias[0].itens[1].nome", "5");
    three = test_json_edit(arena, three, "$.edital.orgao", "\"\"");
    CHECK(!db_import_edital(db, arena, three, nullptr, &error));
    CHECK_STR8(error, S8("edital.orgao: o texto está vazio"));
    test_report_refused(db, error);
    Db_ImportReport report = db_last_import_report(db);
    CHECK_EQ_INT(report.failure_count, 3);
    CHECK(!report.more_failures);
    test_report_failure_is(db, 0, "edital.orgao", "vazio", "o texto está vazio");
    test_report_failure_is(db, 1, "materias[0].itens[1].nome", "tipo", "precisa ser um texto");
    test_report_failure_is(db, 2, "materias[1].extra", "desconhecido", "campo desconhecido");

    // A próxima chamada esquece o relatório.
    Str8 value = {};
    CHECK(!db_get_setting(db, arena, S8("tema"), &value, &error));
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 0);

    // Sessenta matérias com a chave errada: as 50 primeiras, e a marca de que há mais.
    Str8List many = {};
    str8_list_push(arena, &many, test_json(arena, TEST_EDITAL_TOPO "'materias':["));
    for (u32 i = 0; i < 60; i++) {
        str8_list_push(
            arena, &many,
            str8_fmt(arena, "%s{\"chave\":\"M%02u\",\"nome\":\"Matéria\"}", i > 0 ? "," : "", i));
    }
    str8_list_push(arena, &many, S8("]}"));
    CHECK(!db_import_edital(db, arena, str8_list_join(arena, &many, (Str8) {}), nullptr, &error));
    test_report_refused(db, error);
    report = db_last_import_report(db);
    CHECK_EQ_INT(report.failure_count, DB_IMPORT_MAX_FAILURES);
    CHECK(report.more_failures);
    test_report_failure_is(db, 0, "materias[0].chave", "valor",
                           "\"M00\" não é uma chave válida (use a-z, 0-9 e hífen)");
    test_report_failure_is(db, 49, "materias[49].chave", "valor",
                           "\"M49\" não é uma chave válida (use a-z, 0-9 e hífen)");

    // O arquivo inteiro: sem caminho, com o código "arquivo"; o formato, pelo caminho dele.
    CHECK(!db_import_edital(db, arena, S8("[1, 2]"), nullptr, &error));
    test_report_refused(db, error);
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 1);
    test_report_failure_is(db, 0, "", "arquivo", "o arquivo precisa ser um objeto JSON ({ ... })");
    CHECK(!db_import_edital(db, arena, S8("{\"a\": 1,}"), nullptr, &error));
    test_report_refused(db, error);
    CHECK_STR8(test_report_first_code(db), S8("arquivo"));
    Str8 format = {};
    CHECK(!db_json_format(db, arena, test_json(arena, "{'versao':1}"), &format, &error));
    CHECK_STR8(error, S8("formato: campo obrigatório ausente"));
    test_report_refused(db, error);
    test_report_failure_is(db, 0, "formato", "ausente", "campo obrigatório ausente");
    CHECK(!db_json_format(db, arena, test_json(arena, "{'formato':1}"), &format, &error));
    test_report_failure_is(db, 0, "formato", "tipo", "precisa ser um texto");
    CHECK(!db_json_format(db, arena, S8("7"), &format, &error));
    test_report_failure_is(db, 0, "", "arquivo", "o arquivo precisa ser um objeto JSON ({ ... })");
    CHECK(db_json_format(db, arena, base, &format, &error));
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 0);

    // Aceito: o edital, o cargo e os itens, todos novos, na ordem do arquivo.
    CHECK(test_import(db, arena, base, nullptr));
    report = db_last_import_report(db);
    CHECK_EQ_INT(report.failure_count, 0);
    CHECK_EQ_INT(report.object_count, 8);
    test_report_object_is(db, 0, "edital", "e1", "novo");
    test_report_object_is(db, 1, "cargo", "e1/c1", "novo");
    test_report_object_is(db, 2, "item", "e1/c1/m1", "novo");
    test_report_object_is(db, 3, "item", "e1/c1/m1/g1", "novo");
    test_report_object_is(db, 4, "item", "e1/c1/m1/g1/a", "novo");
    test_report_object_is(db, 5, "item", "e1/c1/m1/g1/b", "novo");
    test_report_object_is(db, 6, "item", "e1/c1/m1/c", "novo");
    test_report_object_is(db, 7, "item", "e1/c1/m2", "novo");

    // O mesmo arquivo de novo: tudo igual.
    CHECK(test_import(db, arena, base, nullptr));
    CHECK_EQ_INT(test_report_count(db, "item", "igual"), 6);
    CHECK_STR8(test_report_outcome(db, "edital", "e1"), S8("igual"));
    CHECK_STR8(test_report_outcome(db, "cargo", "e1/c1"), S8("igual"));

    // Um item renomeado, um que sai, um que entra e o órgão do edital mudado; o cargo, igual. O
    // apagado vem no fim.
    Str8 changed = test_json_edit(arena, base, "$.materias[0].itens[1].nome", "\"C renomeado\"");
    changed = test_json_edit(arena, changed, "$.materias[0].itens[0].itens[1]", nullptr);
    changed =
        test_json_edit(arena, changed, "$.materias[1].itens", "[{\"chave\":\"d\",\"nome\":\"D\"}]");
    changed = test_json_edit(arena, changed, "$.edital.orgao", "\"Outra Prefeitura\"");
    CHECK(test_import(db, arena, changed, nullptr));
    report = db_last_import_report(db);
    CHECK_EQ_INT(report.object_count, 9); // o edital, o cargo, 6 itens e o apagado
    CHECK_STR8(test_report_outcome(db, "edital", "e1"), S8("alterado"));
    CHECK_STR8(test_report_outcome(db, "cargo", "e1/c1"), S8("igual"));
    CHECK_STR8(test_report_outcome(db, "item", "e1/c1/m1/c"), S8("alterado"));
    CHECK_STR8(test_report_outcome(db, "item", "e1/c1/m2/d"), S8("novo"));
    CHECK_STR8(test_report_outcome(db, "item", "e1/c1/m2"), S8("igual"));
    CHECK_EQ_INT(test_report_count(db, "item", "igual"), 4);
    test_report_object_is(db, 8, "item", "e1/c1/m1/g1/b", "apagado");
    // O cargo mudado também aparece.
    Str8 renamed = test_json_edit(arena, changed, "$.cargo.nome", "\"Cargo Dois\"");
    CHECK(test_import(db, arena, renamed, nullptr));
    CHECK_STR8(test_report_outcome(db, "cargo", "e1/c1"), S8("alterado"));
    CHECK_STR8(test_report_outcome(db, "edital", "e1"), S8("igual"));

    db_close(db);
    arena_destroy(arena);
}

// ---- JSON inválido ---------------------------------------------------------------------------

typedef struct TestBadJson {
    const char *path;     // caminho para json_set/json_remove no edital pequeno
    const char *value;    // JSON do novo valor; nullptr apaga o campo
    const char *expected; // mensagem inteira
    const char *code;     // o código da falha no relatório (brain/API/conteudo/README.md)
} TestBadJson;

static const TestBadJson TEST_BAD_JSON[] = {
    // Raiz, formato e versão.
    {"$.formato", "\"outro\"", "formato: precisa ser \"concurseiro-edital\"", "formato"},
    {"$.formato", nullptr, "formato: campo obrigatório ausente", "ausente"},
    {"$.versao", "2", "versao: a versão 2 não é lida por este programa (ele lê a versão 1)",
     "formato"},
    {"$.versao", "\"1\"", "versao: precisa ser um número inteiro", "tipo"},
    {"$.versao", "1.0", "versao: precisa ser um número inteiro", "tipo"},
    {"$.extra", "1", "extra: campo desconhecido", "desconhecido"},
    {"$.edital.campo_com_um_nome_comprido_demais_para_a_mensagem", "1",
     "edital.campo_com_um_nome_comprido_demais_para_a…: campo desconhecido", "desconhecido"},
    {"$.edital", nullptr, "edital: campo obrigatório ausente", "ausente"},
    {"$.edital", "[]", "edital: precisa ser um objeto ({ ... })", "tipo"},
    {"$.cargo", "\"c1\"", "cargo: precisa ser um objeto ({ ... })", "tipo"},
    {"$.materias", "{}", "materias: precisa ser uma lista ([ ... ])", "tipo"},
    {"$.materias", "[]", "materias: a lista está vazia", "vazio"},
    // Chaves.
    {"$.edital.chave", "\"Concórdia\"",
     "edital.chave: \"Concórdia\" não é uma chave válida (use a-z, 0-9 e hífen)", "valor"},
    {"$.edital.chave", "\"\"", "edital.chave: \"\" não é uma chave válida (use a-z, 0-9 e hífen)",
     "valor"},
    {"$.cargo.chave", "\"a--b\"",
     "cargo.chave: \"a--b\" não é uma chave válida (use a-z, 0-9 e hífen)", "valor"},
    {"$.cargo.chave", "\"-a\"", "cargo.chave: \"-a\" não é uma chave válida (use a-z, 0-9 e hífen)",
     "valor"},
    {"$.cargo.chave", "\"a-\"", "cargo.chave: \"a-\" não é uma chave válida (use a-z, 0-9 e hífen)",
     "valor"},
    {"$.cargo.chave", "\"a/b\"",
     "cargo.chave: \"a/b\" não é uma chave válida (use a-z, 0-9 e hífen)", "valor"},
    {"$.cargo.chave", "\"a b\"",
     "cargo.chave: \"a b\" não é uma chave válida (use a-z, 0-9 e hífen)", "valor"},
    {"$.cargo.chave", "12", "cargo.chave: precisa ser um texto", "tipo"},
    {"$.materias[0].chave", "\"a123456789-123456789-123456789-123456789-123456789-123456789-1234\"",
     "materias[0].chave: a chave tem 65 caracteres (máximo 64)", "tamanho"},
    {"$.materias[1].chave", "\"m1\"", "materias[1].chave: \"m1\" repete a chave de materias[0]",
     "repetido"},
    {"$.materias[0].itens[0].itens[1].chave", "\"a\"",
     "materias[0].itens[0].itens[1].chave: \"a\" repete a chave de materias[0].itens[0].itens[0]",
     "repetido"},
    {"$.materias[0].itens[0].chave", nullptr,
     "materias[0].itens[0].chave: campo obrigatório ausente", "ausente"},
    // Textos.
    {"$.edital.orgao", "\"\"", "edital.orgao: o texto está vazio", "vazio"},
    {"$.edital.orgao", "\" Prefeitura\"",
     "edital.orgao: o texto tem espaço sobrando no início ou no fim", "texto"},
    {"$.edital.orgao", "\"Prefeitura\\nde Teste\"",
     "edital.orgao: o texto tem caractere de controle (quebra de linha, tabulação...)", "texto"},
    {"$.edital.orgao", "\"a\\u0000b\"",
     "edital.orgao: o texto tem caractere de controle (quebra de linha, tabulação...)", "texto"},
    {"$.edital.orgao", "\"a\\u0085b\"",
     "edital.orgao: o texto tem caractere de controle (quebra de linha, tabulação...)", "texto"},
    {"$.cargo.nome", "\"Analista \\ud800\"",
     "cargo.nome: o texto tem um \\u sem par (metade de um caractere UTF-16)", "texto"},
    {"$.materias[0].itens[1].nota", "\"\\udc00 nota\"",
     "materias[0].itens[1].nota: o texto tem um \\u sem par (metade de um caractere UTF-16)",
     "texto"},
    {"$.edital.orgao", "5", "edital.orgao: precisa ser um texto", "tipo"},
    {"$.edital.orgao", "null", "edital.orgao: precisa ser um texto", "tipo"},
    {"$.edital.numero", "\"0123456789012345678901234567890123456789012345678901234567890\"",
     "edital.numero: o texto tem 61 caracteres (máximo 60)", "tamanho"},
    {"$.cargo.nome", nullptr, "cargo.nome: campo obrigatório ausente", "ausente"},
    {"$.cargo.vagas", "1", "cargo.vagas: precisa ser um texto", "tipo"},
    {"$.materias[0].itens[1].nome", nullptr, "materias[0].itens[1].nome: campo obrigatório ausente",
     "ausente"},
    {"$.materias[0].itens[1].nota", "\"\"", "materias[0].itens[1].nota: o texto está vazio",
     "vazio"},
    {"$.materias[0].itens[1].outro", "1", "materias[0].itens[1].outro: campo desconhecido",
     "desconhecido"},
    // Datas.
    {"$.edital.publicado_em", "\"2026-02-30\"",
     "edital.publicado_em: \"2026-02-30\" não é uma data válida (use AAAA-MM-DD)", "valor"},
    {"$.edital.publicado_em", "\"10/01/2026\"",
     "edital.publicado_em: \"10/01/2026\" não é uma data válida (use AAAA-MM-DD)", "valor"},
    {"$.edital.publicado_em", "\"2026-1-10\"",
     "edital.publicado_em: \"2026-1-10\" não é uma data válida (use AAAA-MM-DD)", "valor"},
    {"$.edital.publicado_em", "\"2026-01-10 08:00:00\"",
     "edital.publicado_em: \"2026-01-10 08:00:00\" não é uma data válida (use AAAA-MM-DD)",
     "valor"},
    {"$.edital.prova_em", "\"1800-01-01\"",
     "edital.prova_em: \"1800-01-01\" não é uma data válida (use AAAA-MM-DD)", "valor"},
    {"$.edital.publicado_em", "20260110",
     "edital.publicado_em: precisa ser um texto com a data (AAAA-MM-DD)", "tipo"},
    {"$.edital.prova_em", "\"2025-12-01\"",
     "edital.prova_em: a prova (2025-12-01) está antes da publicação do edital (2026-01-10)",
     "regra"},
    {"$.edital.prova_confirmada", "\"sim\"", "edital.prova_confirmada: precisa ser true ou false",
     "tipo"},
    {"$.edital.prova_confirmada", "1", "edital.prova_confirmada: precisa ser true ou false",
     "tipo"},
    // Inteiros.
    {"$.cargo.vencimento_centavos", "1.5",
     "cargo.vencimento_centavos: precisa ser um número inteiro", "tipo"},
    {"$.cargo.vencimento_centavos", "-1",
     "cargo.vencimento_centavos: -1 está fora da faixa (0 a 1000000000)", "faixa"},
    {"$.cargo.nota_minima_centesimos", "\"500\"",
     "cargo.nota_minima_centesimos: precisa ser um número inteiro", "tipo"},
    {"$.materias[0].questoes", "0", "materias[0].questoes: 0 está fora da faixa (1 a 1000)",
     "faixa"},
    {"$.materias[0].valor_centesimos", "100001",
     "materias[0].valor_centesimos: 100001 está fora da faixa (1 a 100000)", "faixa"},
    {"$.materias[0].valor_centesimos", nullptr,
     "materias[0].valor_centesimos: campo obrigatório quando há questoes", "ausente"},
    {"$.materias[1].valor_centesimos", "25",
     "materias[1].questoes: campo obrigatório quando há valor_centesimos", "ausente"},
    // Itens e listas.
    {"$.materias[0].itens[0]", "\"Grupo\"", "materias[0].itens[0]: precisa ser um objeto ({ ... })",
     "tipo"},
    {"$.materias[0].itens", "{}", "materias[0].itens: precisa ser uma lista ([ ... ])", "tipo"},
    {"$.materias[0].icone", "\"Livro\"",
     "materias[0].icone: \"Livro\" não é um nome de ícone válido (use a-z, 0-9 e hífen)", "valor"},
    {"$.materias[0].icone", "\"a123456789-123456789-123456789-123456789-123456789-123456789-1234\"",
     "materias[0].icone: o nome tem 65 caracteres (máximo 64)", "tamanho"},
};

// Entradas que não dá para montar com json_set: texto cru.
typedef struct TestBadText {
    Str8 text;
    const char *expected;
    const char *code;
} TestBadText;

#define T8(literal) {(const u8 *) (literal), sizeof(literal) - 1}

static const TestBadText TEST_BAD_TEXT[] = {
    {T8(""), "o arquivo está vazio", "arquivo"},
    {T8(" \n\t"), "o arquivo está vazio", "arquivo"},
    {T8("\xEF\xBB\xBF"), "o arquivo está vazio", "arquivo"},
    {T8("{\"a\": 1,}"),
     "o arquivo usa recursos do JSON5 (comentário, vírgula sobrando, aspas simples...); o formato "
     "é JSON padrão",
     "arquivo"},
    {T8("// comentário\n{}"),
     "o arquivo usa recursos do JSON5 (comentário, vírgula sobrando, aspas simples...); o formato "
     "é JSON padrão",
     "arquivo"},
    // O SQLite aponta o erro onde o valor que falta deveria começar (depois dos dois-pontos).
    {T8("{\n  \"formato\": \"concurseiro-edital\",\n  \"versao\": \n}"),
     "JSON inválido na linha 3, coluna 12", "arquivo"},
    {T8("{\"nome\": \"Ação\" \"x\"}"), "JSON inválido na linha 1, coluna 17", "arquivo"},
    {T8("{\"nome\": \"Ação\",\n \"x\": tru}"), "JSON inválido na linha 2, coluna 7", "arquivo"},
    {T8("{\"nome\": \"Ação"), "JSON inválido: o arquivo acaba no meio (linha 1)", "arquivo"},
    {T8("{\n\"a\": [1, 2"), "JSON inválido: o arquivo acaba no meio (linha 2)", "arquivo"},
    {T8("{} {}"), "JSON inválido: há texto depois do fim do objeto principal (linha 1, coluna 4)",
     "arquivo"},
    {T8("{\"a\": 1}\n\n  x"),
     "JSON inválido: há texto depois do fim do objeto principal (linha 3, coluna 3)", "arquivo"},
    {T8("{}}"), "JSON inválido: há texto depois do fim do objeto principal (linha 1, coluna 3)",
     "arquivo"},
    {T8("{}]"), "JSON inválido: há texto depois do fim do objeto principal", "arquivo"},
    {T8("{}, {}"), "JSON inválido: há texto depois do fim do objeto principal", "arquivo"},
    {T8("[1, 2]"), "o arquivo precisa ser um objeto JSON ({ ... })", "arquivo"},
    {T8("\"edital\""), "o arquivo precisa ser um objeto JSON ({ ... })", "arquivo"},
    {T8("{\"a\": \"x\0y\"}"), "o arquivo tem um byte nulo na linha 1", "arquivo"},
    {T8("{\n\"a\": \"\xC3\x28\"}"), "o arquivo não está em UTF-8 (linha 2)", "arquivo"},
};

TEST(test_bad_json)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    // O edital pequeno é válido, e cada caso abaixo quebra exatamente uma regra.
    CHECK(test_import(db, arena, base, nullptr));
    Db_Cargo before = test_load(db, arena);

    Str8 error = {};
    for (u32 i = 0; i < ARRAY_COUNT(TEST_BAD_JSON); i++) {
        const TestBadJson *c = &TEST_BAD_JSON[i];
        TempArena temp = temp_begin(arena);
        Str8 json = test_json_edit(arena, base, c->path, c->value);
        bool ok = db_import_edital(db, arena, json, nullptr, &error);
        CHECK(!ok);
        if (!str8_equal(error, str8_cstr(c->expected))) {
            CHECK_STR8(error, str8_cstr(c->expected));
            fprintf(stderr, "    caso %u: %s\n", i, c->path);
        }
        test_report_refused(db, error);
        CHECK_STR8(test_report_first_code(db), str8_cstr(c->code));
        temp_end(temp);
    }
    for (u32 i = 0; i < ARRAY_COUNT(TEST_BAD_TEXT); i++) {
        const TestBadText *c = &TEST_BAD_TEXT[i];
        bool ok = db_import_edital(db, arena, c->text, nullptr, &error);
        CHECK(!ok);
        if (!str8_equal(error, str8_cstr(c->expected))) {
            CHECK_STR8(error, str8_cstr(c->expected));
            fprintf(stderr, "    texto %u\n", i);
        }
        test_report_refused(db, error);
        CHECK_STR8(test_report_first_code(db), str8_cstr(c->code));
    }

    // O exemplo do formato: a primeira falha do edital real, com o caminho JSON.
    Str8 real =
        test_json_edit(arena, test_edital_real, "$.materias[3].itens[1].chave", "\"Sintaxe\"");
    CHECK(!db_import_edital(db, arena, real, nullptr, &error));
    CHECK_STR8(error,
               S8("materias[3].itens[1].chave: \"Sintaxe\" não é uma chave válida (use a-z, 0-9 e "
                  "hífen)"));
    // Campo repetido no mesmo objeto (o SQLite guarda os dois; o primeiro valeria).
    Str8 repeated =
        test_json(arena, TEST_EDITAL_TOPO "'materias':[{'chave':'m','nome':'M','nome':'N'}]}");
    CHECK(!db_import_edital(db, arena, repeated, nullptr, &error));
    CHECK_STR8(error, S8("materias[0].nome: o campo aparece mais de uma vez"));
    // Dois campos desconhecidos com o mesmo começo não são o mesmo campo.
    Str8 similar = test_json_edit(
        arena, base, "$.cargo.campo_com_um_nome_comprido_demais_para_a_mensagem_1", "1");
    similar = test_json_edit(arena, similar,
                             "$.cargo.campo_com_um_nome_comprido_demais_para_a_mensagem_2", "2");
    CHECK(!db_import_edital(db, arena, similar, nullptr, &error));
    CHECK_STR8(error, S8("cargo.campo_com_um_nome_comprido_demais_para_a…: campo desconhecido"));
    // Duas falhas: sai a primeira na ordem do arquivo.
    Str8 two = test_json_edit(arena, base, "$.materias[1].chave", "\"M2\"");
    two = test_json_edit(arena, two, "$.materias[0].itens[1].nome", "\"\"");
    CHECK(!db_import_edital(db, arena, two, nullptr, &error));
    CHECK_STR8(error, S8("materias[0].itens[1].nome: o texto está vazio"));

    // Opcionais com null são o mesmo que ausentes; BOM no início é aceito.
    Str8 nulls = test_json_edit(arena, base, "$.edital.nota", "null");
    nulls = test_json_edit(arena, nulls, "$.materias[0].itens[1].itens", "null");
    nulls = test_json_edit(arena, nulls, "$.materias[1].questoes", "null");
    nulls = test_json_edit(arena, nulls, "$.materias[1].valor_centesimos", "null");
    nulls = test_json_edit(arena, nulls, "$.materias[1].itens", "[]");
    nulls = test_json_edit(arena, nulls, "$.cargo.nome", "\"Cargo \\ud83d\\ude00 \\u00e9\"");
    CHECK(test_import(db, arena, nulls, nullptr));
    Str8 bom = str8_fmt(arena, "\xEF\xBB\xBF%.*s", (int) base.len, (const char *) base.data);
    CHECK(test_import(db, arena, bom, nullptr));

    // Nada do que foi recusado entrou.
    Db_Cargo after = test_load(db, arena);
    CHECK_EQ_INT(after.leaf_count, before.leaf_count);
    CHECK_STR8(after.orgao, before.orgao);
    CHECK_STR8(after.key, S8("e1/c1"));
    CHECK_STR8(after.name, S8("Cargo Um")); // o último importado foi o com BOM

    db_close(db);
    arena_destroy(arena);
}

// ---- Limites ---------------------------------------------------------------------------------

// Um edital com uma matéria e uma cadeia de `levels` níveis (contando a matéria).
static Str8 test_deep_edital(Arena *arena, u32 levels)
{
    Str8List parts = {};
    str8_list_push(arena, &parts, test_json(arena, TEST_EDITAL_TOPO "'materias':["));
    for (u32 i = 0; i < levels; i++) {
        str8_list_push(arena, &parts, str8_fmt(arena, "{\"chave\":\"n%u\",\"nome\":\"N%u\"", i, i));
        if (i + 1 < levels) {
            str8_list_push(arena, &parts, S8(",\"itens\":["));
        }
    }
    for (u32 i = 0; i < levels; i++) {
        str8_list_push(arena, &parts, i == 0 ? S8("}") : S8("]}"));
    }
    str8_list_push(arena, &parts, S8("]}"));
    return str8_list_join(arena, &parts, (Str8) {});
}

// Um edital com `count` itens: uma matéria com count - 1 folhas.
static Str8 test_wide_edital(Arena *arena, u32 count)
{
    Str8List parts = {};
    str8_list_push(
        arena, &parts,
        test_json(arena, TEST_EDITAL_TOPO "'materias':[{'chave':'m','nome':'M','itens':["));
    for (u32 i = 1; i < count; i++) {
        str8_list_push(
            arena, &parts,
            str8_fmt(arena, "%s{\"chave\":\"i%u\",\"nome\":\"Item %u\"}", i > 1 ? "," : "", i, i));
    }
    str8_list_push(arena, &parts, S8("]}]}"));
    return str8_list_join(arena, &parts, (Str8) {});
}

TEST(test_limits)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_ImportStats stats = {};

    // 8 níveis entram; 9 não.
    if (test_import(db, arena, test_deep_edital(arena, 8), &stats)) {
        CHECK_EQ_INT(stats.itens, 8);
        CHECK_EQ_INT(stats.folhas, 1);
        Db_Cargo cargo = test_load(db, arena);
        Db_Item *top = test_find(&cargo, "e1/c1/n0");
        if (top != nullptr) {
            CHECK_EQ_INT(test_check_fresh(top, 1), 8);
        }
        CHECK(test_find(&cargo, "e1/c1/n0/n1/n2/n3/n4/n5/n6/n7") != nullptr);
    }
    CHECK(!db_import_edital(db, arena, test_deep_edital(arena, 9), nullptr, &error));
    CHECK_STR8(error, S8("materias[0].itens[0].itens[0].itens[0].itens[0].itens[0].itens[0]."
                         "itens[0].itens[0]: passa do limite de 8 níveis (contando a matéria)"));
    // Muito mais fundo que o limite: a descida para no nível 9.
    CHECK(!db_import_edital(db, arena, test_deep_edital(arena, 200), nullptr, &error));
    CHECK_CONTAINS(error, "passa do limite de 8 níveis");

    // 5000 itens entram; 5001 não.
    if (test_import(db, arena, test_wide_edital(arena, 5000), &stats)) {
        CHECK_EQ_INT(stats.itens, 5000);
        CHECK_EQ_INT(stats.folhas, 4999);
        Db_Cargo cargo = test_load(db, arena);
        CHECK_EQ_INT(cargo.leaf_count, 4999);
        Db_Item *m = test_find(&cargo, "e1/c1/m");
        if (m != nullptr && m->child_count == 4999) {
            CHECK_STR8(m->children[4998].key, S8("e1/c1/m/i4999"));
        }
        // De novo: o relatório compara cada item com o do banco pela chave (o edital, o cargo e os
        // 5000 itens, iguais).
        CHECK(test_import(db, arena, test_wide_edital(arena, 5000), &stats));
        CHECK_EQ_INT(db_last_import_report(db).object_count, 5002);
        CHECK_EQ_INT(test_report_count(db, "item", "igual"), 5000);
    }
    CHECK(!db_import_edital(db, arena, test_wide_edital(arena, 5001), nullptr, &error));
    CHECK_STR8(error, S8("materias: o edital passa do limite de 5000 itens"));

    // Uma lista enorme dentro do teto de bytes é recusada em tempo linear: o custo não cresce
    // com itens × tamanho do arquivo (eram 8 s para 400 mil; db_importar.sql, passo 1). Como no
    // teste de desempenho do markdown, medido com n e com 4n: linear dá 4 vezes o tempo,
    // quadrático 16. Um teto absoluto não separa os dois (sob ASan, 400 mil levam 1,5 s sozinhos, e
    // a carga do check, com os núcleos irmãos ocupados, encarece o próprio tempo de CPU); o teto
    // folgado só pega o desastre. Cada tamanho vale o menor de cinco: no Windows o clock() é o
    // relógio, e um soluço do agendador sob a carga do check vira dezenas de milissegundos (com
    // três, o Wine sob o check falhou uma vez em 27/11).
    Str8 head = test_json(arena, TEST_EDITAL_TOPO "'materias':[");
    f64 elapsed_ms[2] = {1e30, 1e30};
    for (u32 round = 0; round < 10; round++) {
        u32 size = round % 2;
        u64 count = size == 0 ? 50000 : 200000;
        TempArena temp = temp_begin(arena);
        u64 wide_len = head.len + 3 * count + 1;
        u8 *wide = PUSH_ARRAY(temp.arena, u8, wide_len);
        memcpy(wide, head.data, head.len);
        for (u64 i = 0; i < count; i++) {
            u8 *at = wide + head.len + 3 * i;
            at[0] = '{';
            at[1] = '}';
            at[2] = i + 1 < count ? ',' : ']';
        }
        wide[wide_len - 1] = '}';
        clock_t start = clock();
        CHECK(!db_import_edital(db, temp.arena, str8(wide, wide_len), nullptr, &error));
        f64 elapsed = (f64) (clock() - start) * 1000.0 / (f64) CLOCKS_PER_SEC;
        elapsed_ms[size] = MIN(elapsed_ms[size], elapsed);
        CHECK_STR8(error, S8("materias: o edital passa do limite de 5000 itens"));
        temp_end(temp);
    }
    // A folga absoluta (250 ms) cobre o soluço do agendador sob a carga do check no Wine; o
    // desastre quadrático (~2 s para 200 mil) continua bem acima dela.
    if (!(elapsed_ms[1] < 8.0 * elapsed_ms[0] + 250.0)) {
        fprintf(stderr, "    50 mil: %.1f ms; 200 mil: %.1f ms\n", elapsed_ms[0], elapsed_ms[1]);
    }
    CHECK(elapsed_ms[1] < 8.0 * elapsed_ms[0] + 250.0);
    CHECK(elapsed_ms[1] < 20000.0);

    // Chave de 64 caracteres e texto no máximo exato entram.
    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    Str8 max =
        test_json_edit(arena, base, "$.materias[1].chave",
                       "\"a123456789-123456789-123456789-123456789-123456789-123456789-123\"");
    max = test_json_edit(arena, max, "$.edital.numero",
                         "\"012345678901234567890123456789012345678901234567890123456789\"");
    CHECK(test_import(db, arena, max, nullptr));

    // Arquivo grande demais: recusado sem ser lido.
    u64 huge_len = DB_IMPORT_MAX_BYTES + 1;
    u8 *huge = PUSH_ARRAY(arena, u8, huge_len);
    memset(huge, ' ', huge_len);
    huge[0] = '{';
    huge[huge_len - 1] = '}';
    CHECK(!db_import_edital(db, arena, str8(huge, huge_len), nullptr, &error));
    CHECK_STR8(error, S8("o arquivo tem 8388609 bytes (máximo 8388608)"));

    db_close(db);
    arena_destroy(arena);
}

// ---- Sessões de foco (o histórico) e preferências -------------------------------------------

// O foco de um dia de estudo no histórico (sessao_foco), pela virada de "dia_vira_as".
static i64 test_focus_day(Db *db, Arena *arena, const char *day)
{
    Str8 sql = str8_fmt(arena,
                        "SELECT coalesce(sum(segundos), 0) FROM sessao_foco "
                        "WHERE date(inicio, (SELECT desvio FROM v_virada)) = '%s'",
                        day);
    i64 seconds = -1;
    Str8 error = {};
    CHECK(db_query_i64(db->conn, arena, (const char *) sql.data, "", &seconds, &error));
    return seconds;
}

TEST(test_focus_sessions)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    // Sem edital em estudo não há sessão (ela é de um cargo, como todo dado de estudo).
    CHECK(!db_add_focus_session(db, arena, S8("2026-11-18 23:50:00"), S8("2026-11-19 00:20:00"),
                                1800, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK_STR8(error, S8("erro ao gravar a sessão de foco: não há edital em estudo"));
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    // Uma sessão conta no dia de estudo em que começou: com a virada às 04:00 (a de quem estuda de
    // madrugada; o padrão de "dia_vira_as", desde a migração 37, é a meia-noite), a das 23h50 e a
    // da meia-noite são do dia 18.
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("04:00"), &error));
    CHECK(db_add_focus_session(db, arena, S8("2026-11-18 23:50:00"), S8("2026-11-19 00:20:00"),
                               1800, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK(db_add_focus_session(db, arena, S8("2026-11-19 00:00:00"), S8("2026-11-19 00:25:00"),
                               1500, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK(db_add_focus_session(db, arena, S8("2026-11-19 23:59:59"), S8("2026-11-20 00:10:00"), 601,
                               (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK(db_add_focus_session(db, arena, S8("2026-11-20 00:00:00"), S8("2026-11-20 00:00:00"), 0,
                               (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK_EQ_INT(test_focus_day(db, arena, "2026-11-18"), 3300);
    CHECK_EQ_INT(test_focus_day(db, arena, "2026-11-19"), 601);
    CHECK_EQ_INT(test_focus_day(db, arena, "2026-11-20"), 0);
    // Com a virada à meia-noite, o dia de estudo é o do calendário.
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("00:00"), &error));
    CHECK_EQ_INT(test_focus_day(db, arena, "2026-11-18"), 1800);
    CHECK_EQ_INT(test_focus_day(db, arena, "2026-11-19"), 2101);
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("04:00"), &error));
    // O histórico não é tempo de estudo (v_tempo_estudo: materiais, respostas e simulados).
    i64 seconds = -1;
    CHECK(db_study_seconds_on(db, arena, S8("2026-11-18"), 1, &seconds, &error));
    CHECK_EQ_INT(seconds, 0);

    // Valores recusados.
    CHECK(!db_add_focus_session(db, arena, S8("2026-11-19T08:00:00"), S8("2026-11-19 08:10:00"),
                                600, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK_STR8(error, S8("erro ao gravar a sessão de foco: \"2026-11-19T08:00:00\" não é uma data "
                         "e hora (AAAA-MM-DD HH:MM:SS)"));
    CHECK(!db_add_focus_session(db, arena, S8("2026-11-19 08:00:00"), S8("2026-02-30 08:10:00"),
                                600, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK_CONTAINS(error, "\"2026-02-30 08:10:00\" não é uma data e hora");
    CHECK(!db_add_focus_session(db, arena, S8("2026-11-19 08:00:00"), S8("2026-11-19 24:00:00"),
                                600, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK_CONTAINS(error, "\"2026-11-19 24:00:00\" não é uma data e hora");
    CHECK(!db_add_focus_session(db, arena, S8("2026-11-19 08:00:00"), S8("2026-11-19 08:10:00"), -1,
                                (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK_STR8(error, S8("erro ao gravar a sessão de foco: duração de -1 s fora da faixa (0 a "
                         "604800)"));
    CHECK(!db_add_focus_session(db, arena, S8("2026-11-19 08:00:00"), S8("2026-11-26 08:00:01"),
                                604801, (Str8) {}, (Str8) {}, nullptr, &error));
    CHECK(!db_study_seconds_on(db, arena, S8("2026-13-01"), 1, &seconds, &error));
    CHECK_STR8(error, S8("erro ao somar o tempo de estudo: \"2026-13-01\" não é uma data "
                         "(AAAA-MM-DD)"));
    CHECK_EQ_INT(test_focus_day(db, arena, "2026-11-19"), 601); // nada do que foi recusado entrou

    db_close(db);
    arena_destroy(arena);
}

// O diário de mudanças (migração 19): a importação grava uma linha por objeto que mudou, os
// gatilhos uma por escrita do dono, com o ator da conexão; a leitura em páginas, a máscara de
// domínios, a linha avulsa; o diário não muda; e o sqlite3 de fora não escreve nas tabelas dele.
// A escrita condicional (db_guard_revision, o --revisao da ferramenta) confere o diário já com a
// trava presa: o dono que gravou depois da revisão lida faz a escrita desistir, sem gravar nada,
// com DB_FAILURE_CONFLICT; com a revisão de agora, ela passa. A guarda vale uma vez.
TEST(test_guard_revision)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    i64 read = 0;
    CHECK(db_last_change_id(db, arena, &read, &error));
    db_set_actor(db, DB_ACTOR_DONO);
    CHECK(db_set_setting(db, arena, S8("tema"), S8("escuro"), &error)); // depois da leitura
    db_set_actor(db, DB_ACTOR_AGENTE);
    db_guard_revision(db, read);
    CHECK(!db_set_setting(db, arena, S8("zoom"), S8("125"), &error));
    CHECK(db_last_failure(db) == DB_FAILURE_CONFLICT);
    CHECK_CONTAINS(error, "o banco mudou depois da revisão informada");
    i64 written = -1;
    CHECK(db_query_i64(db->conn, arena, "SELECT count(*) FROM configuracao WHERE chave = 'zoom'",
                       "", &written, &error));
    CHECK_EQ_INT(written, 0); // nada gravado
    // A guarda já foi gasta: a escrita seguinte passa sem conferir.
    CHECK(db_set_setting(db, arena, S8("zoom"), S8("125"), &error));
    // Com a revisão de agora (nada de outro ator depois dela), passa.
    i64 now = 0;
    CHECK(db_last_change_id(db, arena, &now, &error));
    db_guard_revision(db, now);
    CHECK(db_set_setting(db, arena, S8("zoom"), S8("150"), &error));
    // As linhas do próprio agente depois da revisão não contam.
    db_guard_revision(db, now);
    CHECK(db_set_setting(db, arena, S8("zoom"), S8("175"), &error));
    db_guard_clear(db);
    db_close(db);
    arena_destroy(arena);
}

TEST(test_journal)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "diario");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_EQ_INT(test_journal_last(db, arena), 0);
    db_set_actor(db, DB_ACTOR_AGENTE); // a importação pela linha de comando é de um agente
    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    CHECK(test_import(db, arena, base, nullptr));
    Str8 first = test_journal_since(db, arena, 0);
    CHECK(str8_starts_with(first, S8("agente|configuracao|cargo_ativo|ativou\n"
                                     "agente|edital|e1|criou\nagente|edital|e1/c1|criou\n")));
    CHECK_CONTAINS(first, "agente|edital|e1/c1/m1/g1/a|criou");
    i64 imported = test_journal_last(db, arena);
    CHECK_EQ_INT(imported, 9); // o cargo ativo, o edital, o cargo e os 6 itens
    // A mesma importação de novo: nada mudou, nada entra.
    CHECK(test_import(db, arena, base, nullptr));
    CHECK_EQ_INT(test_journal_last(db, arena), imported);
    // Um item a menos: só ele, apagado.
    CHECK(test_import(db, arena, test_json_edit(arena, base, "$.materias[0].itens[1]", nullptr),
                      nullptr));
    CHECK_STR8(test_journal_since(db, arena, imported), S8("agente|edital|e1/c1/m1/c|apagou"));
    CHECK(test_import(db, arena, base, nullptr));
    imported = test_journal_last(db, arena);

    // As escritas do dono, cada uma com a sua linha (o cargo, pela chave do item).
    db_set_actor(db, DB_ACTOR_DONO);
    CHECK(test_set_done(db, arena, "e1/c1/m1/c", true, "2026-11-19"));
    CHECK(test_set_done(db, arena, "e1/c1/m1/c", true, "2026-11-20"));
    CHECK(test_set_done(db, arena, "e1/c1/m1/c", true, "2026-11-20")); // igual: nada
    CHECK(test_set_done(db, arena, "e1/c1/m1/c", false, "2026-11-20"));
    CHECK(db_set_setting(db, arena, S8("tema"), S8("escuro"), &error));
    CHECK(db_set_setting(db, arena, S8("tema"), S8("escuro"), &error)); // igual: nada
    CHECK(db_mark_open(db, arena, &error)); // a marca do app não é do dono
    CHECK(db_mark_closed(db, arena, &error));
    CHECK_STR8(test_journal_since(db, arena, imported),
               S8("dono|edital|e1/c1/m1/c|marcou\ndono|edital|e1/c1/m1/c|marcou\n"
                  "dono|edital|e1/c1/m1/c|desmarcou\ndono|configuracao|tema|alterou"));
    Db_ChangeList page = {};
    CHECK(db_load_changes(db, arena, imported, 2, &page, &error));
    CHECK(page.count == 2 && page.more);
    if (page.count == 2) {
        CHECK_STR8(page.changes[0].cargo, S8("e1/c1"));
        CHECK_STR8(page.changes[0].detail, S8("{\"em\":\"2026-11-19\"}"));
        CHECK_EQ_INT(page.changes[0].instant.len, 19);
        CHECK(page.changes[1].id > page.changes[0].id);
        CHECK(db_load_changes(db, arena, page.changes[1].id, 2, &page, &error));
        CHECK(page.count == 2 && !page.more);
        if (page.count == 2 && page.changes != nullptr) {
            CHECK_EQ_INT(page.changes[1].cargo.len, 0); // a preferência vale para o banco inteiro
        }
    }
    CHECK(!db_load_changes(db, arena, 0, 0, &page, &error));
    CHECK_STR8(error, S8("erro ao ler o diário de mudanças: o limite vai de 1 a 1000 linhas "
                         "(pedido: 0)"));

    // A máscara dos domínios, sem carregar as linhas.
    u32 domains = 0;
    i64 last = 0;
    CHECK(db_changed_domains(db, arena, imported, &domains, &last, &error));
    CHECK_EQ_INT(domains, (1u << DB_DOMAIN_EDITAL) | (1u << DB_DOMAIN_CONFIGURACAO));
    CHECK_EQ_INT(last, imported + 4);
    CHECK(db_changed_domains(db, arena, last, &domains, &last, &error));
    CHECK_EQ_INT(domains, 0);
    CHECK(db_changed_domains(db, arena, last + 100, &domains, &last, &error));
    CHECK_EQ_INT(domains, (1u << DB_DOMAIN_COUNT) - 1u); // o diário voltou: tudo pode ter mudado

    // A linha avulsa ("atualizar", "avisar").
    i64 id = 0;
    CHECK(db_journal_add(db, arena, DB_DOMAIN_EDITAL, S8("e1/c1"), S8("atualizar"), (Str8) {}, &id,
                         &error));
    CHECK_EQ_INT(id, last + 1);
    CHECK(db_journal_add(db, arena, DB_DOMAIN_CONFIGURACAO, S8("aviso"), S8("avisar"),
                         S8("{ \"texto\": \"Plano novo\" }"), &id, &error));
    CHECK(db_load_changes(db, arena, id - 1, 10, &page, &error));
    if (page.count == 1) {
        CHECK_STR8(page.changes[0].detail, S8("{\"texto\":\"Plano novo\"}"));
        CHECK_EQ_INT(page.changes[0].actor, DB_ACTOR_DONO);
    }
    CHECK(!db_journal_add(db, arena, DB_DOMAIN_EDITAL, S8("e1"), S8("Atualizar"), (Str8) {},
                          nullptr, &error));
    CHECK_CONTAINS(error, "\"Atualizar\" não é uma ação");
    CHECK(!db_journal_add(db, arena, DB_DOMAIN_EDITAL, S8("e1"), S8("avisar"), S8("[1]"), nullptr,
                          &error));
    CHECK_STR8(error, S8("erro ao gravar no diário de mudanças: o detalhe precisa ser um objeto "
                         "JSON ({ ... })"));
    CHECK(!db_journal_add(db, arena, DB_DOMAIN_EDITAL, (Str8) {}, S8("avisar"), (Str8) {}, nullptr,
                          &error));
    CHECK_EQ_INT(test_journal_last(db, arena), id);

    // Trocar o edital em estudo é uma linha; e com trusted_schema desligado os gatilhos rodam
    // (as funções são inócuas).
    CHECK(test_import(
        db, arena, test_json_edit(arena, base, "$.cargo", "{\"chave\":\"c2\",\"nome\":\"Dois\"}"),
        nullptr));
    id = test_journal_last(db, arena);
    CHECK_EQ_INT(sqlite3_exec(db->conn, "PRAGMA trusted_schema = OFF", nullptr, nullptr, nullptr),
                 SQLITE_OK);
    CHECK(db_set_active_cargo(db, arena, S8("e1/c2"), &error));
    CHECK(test_set_done(db, arena, "e1/c2/m2", true, "2026-11-21"));
    CHECK_STR8(test_journal_since(db, arena, id),
               S8("dono|configuracao|cargo_ativo|ativou\ndono|edital|e1/c2/m2|marcou"));
    CHECK(db_changed_domains(db, arena, id, &domains, &last, &error));
    CHECK_EQ_INT(domains, (1u << DB_DOMAIN_EDITAL) | (1u << DB_DOMAIN_CONFIGURACAO));
    // A marca do outro cargo não interessa a quem mostra este: a máscara fica no cargo em uso.
    CHECK(db_use_cargo(db, arena, S8("e1/c1"), &error));
    CHECK(db_changed_domains(db, arena, id, &domains, &last, &error));
    CHECK_EQ_INT(domains, 1u << DB_DOMAIN_CONFIGURACAO);
    CHECK(db_use_cargo(db, arena, (Str8) {}, &error));

    // Um cargo ativo que não aponta para cargo nenhum (o banco mexido por fora): a importação do
    // edital o conserta, e a troca entra no diário mesmo com os gatilhos quietos.
    CHECK_EQ_INT(sqlite3_exec(db->conn,
                              "UPDATE configuracao SET valor = 'e9/c9' WHERE chave = 'cargo_ativo'",
                              nullptr, nullptr, nullptr),
                 SQLITE_OK);
    id = test_journal_last(db, arena);
    CHECK(test_import(db, arena, base, nullptr));
    CHECK_STR8(test_journal_since(db, arena, id), S8("dono|configuracao|cargo_ativo|ativou"));
    Str8 active = {};
    CHECK(db_get_setting(db, arena, S8("cargo_ativo"), &active, &error));
    CHECK_STR8(active, S8("e1/c1"));

    // O diário não muda nem perde linhas.
    CHECK(sqlite3_exec(db->conn, "UPDATE mudanca SET acao = 'x'", nullptr, nullptr, nullptr) !=
          SQLITE_OK);
    CHECK(sqlite3_exec(db->conn, "DELETE FROM mudanca", nullptr, nullptr, nullptr) != SQLITE_OK);
    i64 total = test_journal_last(db, arena);
    db_close(db);

    // O sqlite3 de fora (sem ator_atual) não escreve nas tabelas com gatilho; lê o diário.
    sqlite3 *raw = nullptr;
    CHECK_EQ_INT(sqlite3_open_v2(str8_to_cstr(arena, path), &raw, SQLITE_OPEN_READWRITE, nullptr),
                 SQLITE_OK);
    char *message = nullptr;
    CHECK(sqlite3_exec(
              raw, "INSERT INTO marcacao (item, concluido_em) VALUES ('e1/c2/m1/c', '2026-11-21')",
              nullptr, nullptr, &message) != SQLITE_OK);
    CHECK(message != nullptr && strstr(message, "diario_quieto") != nullptr);
    sqlite3_free(message);
    sqlite3_close(raw);
    CHECK_EQ_INT(test_raw_i64(arena, path, "SELECT count(*) FROM v_mudanca"), total);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// Os pedidos de análise (migração 20): criar com os metadados prontos, as recusas, a fila em ordem,
// os estados que cada ator pode dar e as linhas do diário.
TEST(test_requests)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    Str8 error = {};
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(S8("%PDF-1.7 um edital"), digest);
    Str8 sha = sha256_hex(arena, digest);
    Db_RequestNew request = {
        .file =
            str8_fmt(arena, "arquivos/editais/%.*s.pdf", (int) sha.len, (const char *) sha.data),
        .sha256 = sha,
        .original_name = S8("Edital nº 1-2026.pdf"),
        .params = S8("{\"cargo\": \"Analista\", \"inicio\": \"2026-11-23\", \"tempo\": \"auto\"}"),
    };
    i64 last = test_journal_last(db, arena);

    // As recusas: nada é gravado.
    Db_RequestNew bad = request;
    bad.sha256 = S8("ABC");
    CHECK(!db_request_create(db, arena, &bad, S8("2026-11-22 10:00:00"), nullptr, &error));
    CHECK_CONTAINS(error, "o resumo do arquivo precisa ser o SHA-256");
    bad = request;
    bad.file = S8("../fora.pdf");
    CHECK(!db_request_create(db, arena, &bad, S8("2026-11-22 10:00:00"), nullptr, &error));
    CHECK_CONTAINS(error, "o PDF de um pedido fica em \"arquivos/editais/");
    bad = request;
    bad.params = S8("[1]");
    CHECK(!db_request_create(db, arena, &bad, S8("2026-11-22 10:00:00"), nullptr, &error));
    CHECK_STR8(error, S8("erro ao criar o pedido de análise: os parâmetros precisam ser um objeto "
                         "JSON ({ ... })"));
    bad = request;
    bad.original_name = S8("a\nb.pdf");
    CHECK(!db_request_create(db, arena, &bad, S8("2026-11-22 10:00:00"), nullptr, &error));
    CHECK(!db_request_create(db, arena, &request, S8("ontem"), nullptr, &error));
    CHECK_EQ_INT(test_journal_last(db, arena), last);

    i64 id = 0;
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 10:00:00"), &id, &error));
    CHECK_EQ_INT(id, 1);
    CHECK(!db_request_create(db, arena, &request, S8("2026-11-22 10:01:00"), nullptr, &error));
    CHECK_STR8(error, S8("erro ao criar o pedido de análise: este arquivo já tem um pedido aberto "
                         "(o 1)"));
    Db_Request *requests = nullptr;
    u32 count = 0;
    CHECK(db_load_requests(db, arena, &requests, &count, &error));
    CHECK_EQ_INT(count, 1);
    if (count == 1) {
        CHECK_EQ_INT(requests[0].state, DB_REQUEST_RECEBIDO);
        CHECK_STR8(requests[0].kind, S8("analise_edital"));
        CHECK_STR8(requests[0].file, request.file);
        CHECK_STR8(requests[0].original_name, S8("Edital nº 1-2026.pdf"));
        CHECK_STR8(requests[0].params,
                   S8("{\"cargo\":\"Analista\",\"inicio\":\"2026-11-23\",\"tempo\":\"auto\"}"));
        CHECK_EQ_INT(requests[0].message.len + requests[0].cargo.len, 0);
        // Os parâmetros já em campos; tempo AUTO e sem dias: -1 e 0.
        CHECK_STR8(requests[0].want_cargo, S8("Analista"));
        CHECK_STR8(requests[0].start, S8("2026-11-23"));
        CHECK_EQ_INT(requests[0].days, 0);
        CHECK_EQ_INT(requests[0].weekday_minutes, -1);
        CHECK_EQ_INT(requests[0].weekend_minutes, -1);
        CHECK_EQ_INT(requests[0].routine.len, 0);
        CHECK_STR8(requests[0].created_at, S8("2026-11-22 10:00:00"));
    }

    // O dono não avança os estados; o agente sim, e o concluído diz o cargo importado.
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_EM_ANDAMENTO, (Str8) {}, (Str8) {},
                             S8("2026-11-22 10:05:00"), &error));
    CHECK_CONTAINS(error, "o pedido 1 está \"recebido\" e não passa a \"em_andamento\" pelo dono");
    db_set_actor(db, DB_ACTOR_AGENTE);
    CHECK(db_request_update(db, arena, id, DB_REQUEST_EM_ANDAMENTO, S8("Lendo o PDF."), (Str8) {},
                            S8("2026-11-22 10:05:00"), &error));
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_CONCLUIDO, (Str8) {}, (Str8) {},
                             S8("2026-11-22 11:00:00"), &error));
    CHECK_CONTAINS(error, "um pedido concluído diz o cargo que a análise importou");
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_CONCLUIDO, (Str8) {}, S8("e1/c9"),
                             S8("2026-11-22 11:00:00"), &error));
    CHECK_CONTAINS(error, "\"e1/c9\" não é um cargo de edital importado");
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_CONCLUIDO, (Str8) {}, S8("e1/c1"),
                             S8("2026-11-22 10:04:00"), &error));
    CHECK_CONTAINS(error, "o instante vem antes da última mudança do pedido");
    CHECK(db_request_update(db, arena, id, DB_REQUEST_CONCLUIDO, (Str8) {}, S8("e1/c1"),
                            S8("2026-11-22 11:00:00"), &error));
    CHECK(!db_request_update(db, arena, 99, DB_REQUEST_ERRO, S8("x"), (Str8) {},
                             S8("2026-11-22 11:00:00"), &error));
    CHECK_STR8(error, S8("erro ao atualizar o pedido de análise: não há pedido 99"));

    // Concluído é final; o mesmo arquivo pode pedir de novo; um erro diz o motivo; o dono cancela.
    db_set_actor(db, DB_ACTOR_DONO);
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_CANCELADO, (Str8) {}, (Str8) {},
                             S8("2026-11-22 12:00:00"), &error));
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 12:00:00"), &id, &error));
    CHECK_EQ_INT(id, 2);
    db_set_actor(db, DB_ACTOR_AGENTE);
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_ERRO, (Str8) {}, (Str8) {},
                             S8("2026-11-22 12:01:00"), &error));
    CHECK_CONTAINS(error, "um pedido com erro precisa dizer o motivo");
    CHECK(db_request_update(db, arena, id, DB_REQUEST_ERRO, S8("O PDF não abre."), (Str8) {},
                            S8("2026-11-22 12:01:00"), &error));
    CHECK(!db_request_update(db, arena, id, DB_REQUEST_CANCELADO, (Str8) {}, (Str8) {},
                             S8("2026-11-22 12:02:00"), &error));
    db_set_actor(db, DB_ACTOR_DONO);
    CHECK(db_request_update(db, arena, id, DB_REQUEST_CANCELADO, (Str8) {}, (Str8) {},
                            S8("2026-11-22 12:02:00"), &error));
    CHECK(db_load_requests(db, arena, &requests, &count, &error));
    CHECK(count == 2 && requests[0].id == 2 && requests[0].state == DB_REQUEST_CANCELADO &&
          requests[1].state == DB_REQUEST_CONCLUIDO);
    if (count == 2) {
        CHECK_STR8(requests[0].message, S8("O PDF não abre."));
        CHECK_STR8(requests[1].cargo, S8("e1/c1"));
    }
    CHECK_STR8(test_journal_since(db, arena, last),
               S8("dono|pedido|1|criou\nagente|pedido|1|alterou\nagente|pedido|1|alterou\n"
                  "dono|pedido|2|criou\nagente|pedido|2|alterou\ndono|pedido|2|alterou"));
    CHECK(sqlite3_exec(db->conn, "DELETE FROM pedido", nullptr, nullptr, nullptr) != SQLITE_OK);
    db_close(db);
    arena_destroy(arena);
}

// Tentar de novo um pedido com erro: recusado com o motivo se o dono já reenviou o mesmo PDF (outro
// pedido aberto do arquivo); aceito, o motivo do erro sai (o concluído não mostra a falha velha).
// Os parâmetros do popup (dias, tempo em minutos, rotina com quebra de linha) saem do banco em
// campos prontos: o app não lê JSON.
TEST(test_request_params)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(S8("%PDF-1.7 outro"), digest);
    Str8 sha = sha256_hex(arena, digest);
    Db_RequestNew request = {
        .file =
            str8_fmt(arena, "arquivos/editais/%.*s.pdf", (int) sha.len, (const char *) sha.data),
        .sha256 = sha,
        .original_name = S8("a.pdf"),
        .params =
            S8("{\"cargo\":\"X\",\"inicio\":\"2026-11-24\",\"dias\":[\"seg\",\"qua\",\"dom\"],"
               "\"tempo\":{\"semana_minutos\":90,\"fim_de_semana_minutos\":300},"
               "\"rotina\":\"Trabalho\\nde dia\"}"),
    };
    Str8 error = {};
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 10:00:00"), nullptr, &error));
    Db_Request *requests = nullptr;
    u32 count = 0;
    CHECK(db_load_requests(db, arena, &requests, &count, &error));
    CHECK_EQ_INT(count, 1);
    if (count == 1) {
        CHECK_EQ_INT(requests[0].days, 1 + 4 + 64);
        CHECK_EQ_INT(requests[0].weekday_minutes, 90);
        CHECK_EQ_INT(requests[0].weekend_minutes, 300);
        CHECK_STR8(requests[0].routine, S8("Trabalho\nde dia"));
    }
    db_close(db);
    arena_destroy(arena);
}

TEST(test_request_retry)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    Str8 error = {};
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(S8("%PDF-1.7 outro edital"), digest);
    Str8 sha = sha256_hex(arena, digest);
    Db_RequestNew request = {
        .file =
            str8_fmt(arena, "arquivos/editais/%.*s.pdf", (int) sha.len, (const char *) sha.data),
        .sha256 = sha,
        .original_name = S8("edital.pdf"),
        .params = S8("{}"),
    };
    i64 first = 0;
    i64 second = 0;
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 10:00:00"), &first, &error));
    db_set_actor(db, DB_ACTOR_AGENTE);
    CHECK(db_request_update(db, arena, first, DB_REQUEST_ERRO, S8("O PDF não abre."), (Str8) {},
                            S8("2026-11-22 10:01:00"), &error));
    db_set_actor(db, DB_ACTOR_DONO);
    CHECK(db_request_create(db, arena, &request, S8("2026-11-22 10:02:00"), &second, &error));

    db_set_actor(db, DB_ACTOR_AGENTE);
    CHECK(!db_request_update(db, arena, first, DB_REQUEST_EM_ANDAMENTO, (Str8) {}, (Str8) {},
                             S8("2026-11-22 10:03:00"), &error));
    CHECK_STR8(error, str8_fmt(arena,
                               "erro ao atualizar o pedido de análise: o arquivo do pedido %lld "
                               "já tem outro pedido aberto (o %lld)",
                               (long long) first, (long long) second));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA);

    db_set_actor(db, DB_ACTOR_DONO);
    CHECK(db_request_update(db, arena, second, DB_REQUEST_CANCELADO, (Str8) {}, (Str8) {},
                            S8("2026-11-22 10:04:00"), &error));
    db_set_actor(db, DB_ACTOR_AGENTE);
    CHECK(db_request_update(db, arena, first, DB_REQUEST_EM_ANDAMENTO, (Str8) {}, (Str8) {},
                            S8("2026-11-22 10:05:00"), &error));
    CHECK(db_request_update(db, arena, first, DB_REQUEST_CONCLUIDO, (Str8) {}, S8("e1/c1"),
                            S8("2026-11-22 10:06:00"), &error));
    Db_Request *requests = nullptr;
    u32 count = 0;
    CHECK(db_load_requests(db, arena, &requests, &count, &error));
    CHECK(count == 2 && requests[1].id == first && requests[1].state == DB_REQUEST_CONCLUIDO);
    if (count == 2) {
        CHECK_EQ_INT(requests[1].message.len, 0);
    }
    db_close(db);
    arena_destroy(arena);
}

// O pedido de plano pré-edital (migração 34): sem PDF (os três campos do arquivo nulos), com o
// objetivo e a previsão da prova em campos prontos; vários sem PDF ao mesmo tempo. A análise de um
// edital continua exigindo o PDF.
TEST(test_request_pre_edital)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_RequestNew analysis = {.kind = DB_REQUEST_ANALISE_EDITAL, .params = S8("{}")};
    CHECK(!db_request_create(db, arena, &analysis, S8("2026-11-22 10:00:00"), nullptr, &error));
    CHECK_STR8(error, S8("erro ao criar o pedido de análise: a análise de um edital precisa do PDF "
                         "dele"));
    Db_RequestNew pre = {
        .kind = DB_REQUEST_PRE_EDITAL,
        .params = S8("{\"objetivo\":\"Polícia Federal\",\"previsao_prova\":\"2027-08\","
                     "\"inicio\":\"2026-11-24\",\"dias\":[\"seg\"],\"tempo\":\"auto\","
                     "\"rotina\":\"À noite\"}"),
    };
    i64 first = 0;
    i64 second = 0;
    CHECK(db_request_create(db, arena, &pre, S8("2026-11-22 10:00:00"), &first, &error));
    CHECK(db_request_create(db, arena, &pre, S8("2026-11-22 10:01:00"), &second, &error));
    CHECK(first > 0 && second == first + 1);
    Db_Request *requests = nullptr;
    u32 count = 0;
    CHECK(db_load_requests(db, arena, &requests, &count, &error));
    CHECK_EQ_INT(count, 2);
    if (count == 2) {
        CHECK_STR8(requests[0].kind, S8("plano_pre_edital"));
        CHECK_EQ_INT(requests[0].file.len + requests[0].sha256.len + requests[0].original_name.len,
                     0);
        CHECK_STR8(requests[0].goal, S8("Polícia Federal"));
        CHECK_STR8(requests[0].exam_month, S8("2027-08"));
        CHECK_STR8(requests[0].start, S8("2026-11-24"));
        CHECK_EQ_INT(requests[0].days, 1);
        CHECK_STR8(requests[0].routine, S8("À noite"));
        CHECK_EQ_INT(requests[0].want_cargo.len, 0);
    }
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v2(db->conn,
                             "SELECT count(*) FROM pedido WHERE arquivo IS NULL AND sha256 IS NULL "
                             "AND nome_original IS NULL",
                             -1, &stmt, nullptr) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0) == 2);
    sqlite3_finalize(stmt);
    db_close(db);
    arena_destroy(arena);
}

// O assistente de IA (migração 35): o registro do agente com as listas e o padrão (mantido ao
// registrar de novo o mesmo tipo), o teste e o uso; um pedido sem agente é recusado; o ciclo de
// um turno (fila → rodando → concluído) com os eventos que se juntam e a sessão; um só turno
// aberto; o cancelado que o runner não sobrescreve; outra conversa; o diário só dos turnos.
TEST(test_assistant)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 now = S8("2026-11-24 08:00:00");
    i64 turn = 0;
    CHECK(!db_assistant_send(db, arena, S8("chat"), S8("Oi"), (Str8) {}, now, &turn, &error));
    CHECK_CONTAINS(error, "nenhum agente de IA registrado");
    Db_Agent agent = {};
    CHECK(db_agent_load(db, arena, &agent, &error) && !agent.present);

    Db_AgentNew reg = {
        .kind = DB_AGENT_CLAUDE,
        .command = S8("/opt/claude/claude"),
        .version = S8("2.1.325"),
        .models = S8("opus, sonnet,haiku"),
        .efforts = S8("low,medium,high"),
        .model = S8("opus"),
    };
    Db_AgentNew bad = reg;
    bad.model = S8("gpt");
    CHECK(!db_agent_register(db, arena, &bad, now, &error));
    CHECK_CONTAINS(error, "não está na lista");
    bad = reg;
    bad.models = S8("op\"us");
    CHECK(!db_agent_register(db, arena, &bad, now, &error));
    i64 last = test_journal_last(db, arena);
    CHECK(db_agent_register(db, arena, &reg, now, &error));
    CHECK(db_agent_set_defaults(db, arena, nullptr, S8("sonnet"), S8("high"), &error));
    CHECK(!db_agent_set_defaults(db, arena, nullptr, S8("gpt"), S8(""), &error));
    reg.model = (Str8) {};
    CHECK(db_agent_register(db, arena, &reg, now, &error)); // o mesmo tipo: o padrão fica
    CHECK(db_agent_set_test(db, arena, nullptr, true, S8("Conectado"), now, &error));
    Db_AgentWindow windows[] = {
        {.name = S8("Janela de 5 horas"),
         .used = 23.0f,
         .resets_at = S8("2026-11-24 07:00:00"),
         .minutes = 300},
        {.name = S8("Semanal"), .used = 15.0f, .minutes = 10080},
    };
    CHECK(db_agent_set_usage(db, arena, nullptr, windows, 2, (Str8) {}, now, &error));
    CHECK(db_agent_load(db, arena, &agent, &error));
    CHECK(agent.present && agent.kind == DB_AGENT_CLAUDE);
    CHECK_STR8(agent.command, S8("/opt/claude/claude"));
    CHECK_EQ_INT(agent.model_count, 3);
    CHECK_STR8(agent.models[1], S8("sonnet"));
    CHECK_EQ_INT(agent.effort_count, 3);
    CHECK_STR8(agent.model, S8("sonnet"));
    CHECK_STR8(agent.effort, S8("high"));
    CHECK(agent.test_ok);
    CHECK_STR8(agent.test_message, S8("Conectado"));
    CHECK_EQ_INT(agent.window_count, 2);
    CHECK_STR8(agent.windows[0].resets_at, S8("2026-11-24 07:00:00"));
    CHECK(agent.windows[0].used > 22.9f && agent.windows[1].minutes == 10080);
    // O perfil (migração 48): o restrito por padrão; o completo escolhido; uma CLI sem o restrito
    // recusa pedi-lo, no registro e na troca.
    CHECK(agent.profile == DB_AGENT_RESTRITO);
    CHECK(db_agent_set_profile(db, arena, nullptr, DB_AGENT_COMPLETO, &error));
    CHECK(db_agent_load(db, arena, &agent, &error) && agent.profile == DB_AGENT_COMPLETO);
    const char *reason = "";
    CHECK(db_agent_restricted_available(DB_AGENT_CLAUDE, &reason));
    CHECK(!db_agent_restricted_available(DB_AGENT_GEMINI, &reason) && reason[0] != '\0');
    Db_AgentNew gemini = {.kind = DB_AGENT_GEMINI, .command = S8("/opt/gemini/gemini")};
    CHECK(!db_agent_register(db, arena, &gemini, now, &error));
    CHECK_CONTAINS(error, "sem o perfil restrito");
    CHECK(db_agent_load(db, arena, &agent, &error) && agent.kind == DB_AGENT_CLAUDE);
    gemini.profile = DB_AGENT_COMPLETO;
    CHECK(db_agent_register(db, arena, &gemini, now, &error));
    CHECK(!db_agent_set_profile(db, arena, nullptr, DB_AGENT_RESTRITO, &error));
    CHECK_CONTAINS(error, "não tem o perfil restrito");
    CHECK(db_agent_register(db, arena, &reg, now, &error)); // de volta ao Claude, restrito
    CHECK(db_agent_set_test(db, arena, nullptr, true, S8("Conectado"), now, &error));
    CHECK(db_agent_set_defaults(db, arena, nullptr, S8("sonnet"), S8("high"), &error));
    // O registro visto: o resultado, o uso e as escolhas feitos sobre um registro que outro
    // substituiu no meio não chegam ao novo; sobre o atual, gravam.
    CHECK(db_agent_load(db, arena, &agent, &error));
    Db_AgentSeen seen = {.kind = agent.kind, .registered_at = agent.registered_at};
    Db_AgentSeen stale = {.kind = DB_AGENT_CLAUDE, .registered_at = S8("2026-01-01 00:00:00")};
    CHECK(!db_agent_set_test(db, arena, &stale, false, S8("Falhou"), now, &error));
    CHECK_CONTAINS(error, "outro agente se registrou");
    CHECK(!db_agent_set_usage(db, arena, &stale, windows, 1, (Str8) {}, now, &error));
    CHECK(!db_agent_set_defaults(db, arena, &stale, S8("opus"), S8(""), &error));
    CHECK(!db_agent_set_profile(db, arena, &stale, DB_AGENT_COMPLETO, &error));
    CHECK(db_agent_load(db, arena, &agent, &error));
    CHECK(agent.test_ok && agent.window_count == 0 && agent.profile == DB_AGENT_RESTRITO);
    CHECK_STR8(agent.model, S8("sonnet"));
    CHECK(db_agent_set_test(db, arena, &seen, true, S8("Conectado"), now, &error));
    CHECK(db_agent_set_defaults(db, arena, &seen, S8("sonnet"), S8("high"), &error));

    // Um turno: na fila, rodando, os eventos (o texto que chega aos pedaços), a sessão, o fim.
    CHECK(!db_assistant_send(db, arena, S8("outra"), S8("Oi"), (Str8) {}, now, &turn, &error));
    CHECK(db_assistant_send(db, arena, S8("chat"), S8("  Monte o plano de hoje  "),
                            S8("Tela: Cronograma; dia 2026-11-24"), now, &turn, &error));
    CHECK(turn > 0);
    i64 second = 0;
    CHECK(!db_assistant_send(db, arena, S8("chat"), S8("Mais"), (Str8) {}, now, &second, &error));
    CHECK_CONTAINS(error, "ainda está no pedido");
    Db_AssistantRun run = {};
    CHECK(!db_assistant_claim(db, arena, turn + 9, 1234, now, &run, &error));
    CHECK(db_assistant_claim(db, arena, turn, 1234, now, &run, &error));
    CHECK_STR8(run.request, S8("Monte o plano de hoje"));
    CHECK_STR8(run.model, S8("sonnet"));
    CHECK_STR8(run.command, S8("/opt/claude/claude"));
    CHECK(run.profile == DB_AGENT_RESTRITO);
    CHECK_EQ_INT(run.session.len, 0);
    i64 first_conversation = run.conversation;
    Db_AssistantRun again = {};
    CHECK(!db_assistant_claim(db, arena, turn, 1234, now, &again, &error)); // já rodando
    CHECK(db_assistant_event(db, arena, turn, DB_EVENT_TEXTO, S8("Vou "), true, now, &error));
    // A marca da conversa muda também com o texto que continua no mesmo evento (o app relê).
    i64 mark = 0;
    i64 open = 0;
    CHECK(db_assistant_peek(db, arena, &mark, &open, &error) && open == turn);
    CHECK(db_assistant_event(db, arena, turn, DB_EVENT_TEXTO, S8("olhar."), true, now, &error));
    i64 grown = 0;
    CHECK(db_assistant_peek(db, arena, &grown, &open, &error) && grown != mark);
    CHECK(db_assistant_event(db, arena, turn, DB_EVENT_FERRAMENTA, S8("mentoria-agente resumo"),
                             true, now, &error));
    CHECK(db_assistant_event(db, arena, turn, DB_EVENT_TEXTO, S8("Pronto."), true, now, &error));
    CHECK(db_assistant_set_session(db, arena, first_conversation, S8("sessao-1"), now, &error));
    CHECK(db_assistant_finish(db, arena, turn, DB_TURN_CONCLUIDO, S8("Pronto."), (Str8) {}, now,
                              &error));
    Db_AssistantView view = {};
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK_EQ_INT(view.turn_count, 1);
    CHECK_EQ_INT(view.open_turn, 0);
    CHECK_EQ_INT(view.event_count, 3);
    if (view.turn_count == 1 && view.event_count == 3) {
        CHECK(view.turns[0].state == DB_TURN_CONCLUIDO && view.turns[0].event_count == 3);
        CHECK_STR8(view.turns[0].request, S8("Monte o plano de hoje"));
        CHECK_STR8(view.events[0].text, S8("Vou olhar."));
        CHECK(view.events[1].kind == DB_EVENT_FERRAMENTA);
        CHECK_STR8(view.events[2].text, S8("Pronto."));
    }

    // O segundo turno retoma a sessão; o dono cancela, e o fim do runner não muda nada.
    CHECK(db_assistant_send(db, arena, S8("sugestao"), S8("E amanhã?"), (Str8) {}, now, &second,
                            &error));
    CHECK(db_assistant_claim(db, arena, second, 99, now, &run, &error));
    CHECK_STR8(run.session, S8("sessao-1"));
    // Um texto maior que o limite de um evento (100 mil caracteres) segue nos seguintes, inteiro, e
    // o que continua um evento quase cheio passa ao próximo sem perder nada.
    {
        constexpr u64 BIG = 250000u;
        u8 *cedilhas = PUSH_ARRAY_NO_ZERO(arena, u8, BIG * 2u); // "ç": 2 bytes, 1 caractere
        for (u64 i = 0; i < BIG; i++) {
            cedilhas[2u * i] = 0xC3u;
            cedilhas[2u * i + 1u] = 0xA7u;
        }
        CHECK(db_assistant_event(db, arena, second, DB_EVENT_TEXTO, str8(cedilhas, BIG * 2u), false,
                                 now, &error));
        CHECK(db_assistant_event(db, arena, second, DB_EVENT_TEXTO, str8(cedilhas, 120000u), true,
                                 now, &error));
        CHECK(db_assistant_load(db, arena, 10, &view, &error));
        CHECK_EQ_INT(view.turn_count, 2);
        if (view.turn_count == 2) {
            const Db_AssistantTurn *two = &view.turns[1];
            CHECK_EQ_INT(two->event_count, 4); // 100 mil, 100 mil, 100 mil, 10 mil
            u64 total = 0;
            for (u32 e = 0; e < two->event_count; e++) {
                Str8 text = view.events[two->first_event + e].text;
                CHECK(text.len <= 200000u && text.len % 2u == 0u && utf8_is_valid(text));
                total += text.len;
            }
            CHECK_EQ_INT(total, BIG * 2u + 120000u);
            if (two->event_count == 4) {
                CHECK_EQ_INT(view.events[two->first_event + 2].text.len, 200000u);
                CHECK_EQ_INT(view.events[two->first_event + 3].text.len, 20000u);
            }
        }
    }
    CHECK(db_assistant_finish(db, arena, second, DB_TURN_CANCELADO, (Str8) {}, (Str8) {}, now,
                              &error));
    CHECK(db_assistant_finish(db, arena, second, DB_TURN_CONCLUIDO, S8("tarde"), (Str8) {}, now,
                              &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK(view.turn_count == 2 && view.turns[1].state == DB_TURN_CANCELADO);
    i64 conversation = view.conversation;
    CHECK(db_assistant_new_conversation(db, arena, now, &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK(view.conversation > conversation && view.turn_count == 0);
    CHECK_STR8(test_journal_since(db, arena, last),
               S8("dono|configuracao|agente|criou\ndono|configuracao|agente|alterou\n"
                  "dono|configuracao|agente|alterou\ndono|configuracao|agente|alterou\n"
                  "dono|configuracao|agente|alterou\n"
                  // o perfil, o Gemini, o Claude de volta, o teste e o padrão
                  "dono|configuracao|agente|alterou\ndono|configuracao|agente|alterou\n"
                  "dono|configuracao|agente|alterou\ndono|configuracao|agente|alterou\n"
                  // o teste e o padrão de novo, pelo registro visto (as recusas não gravam)
                  "dono|configuracao|agente|alterou\ndono|configuracao|agente|alterou\n"
                  "dono|configuracao|agente|alterou\ndono|configuracao|assistente/1|criou\n"
                  "dono|configuracao|assistente/1|alterou\ndono|configuracao|assistente/1|alterou\n"
                  "dono|configuracao|assistente/2|criou\ndono|configuracao|assistente/2|alterou\n"
                  "dono|configuracao|assistente/2|alterou"));

    // Cada edital tem a sua conversa (migração 44). A sem edital passa ao primeiro edital que
    // recebe um pedido nela; outro edital começa a dele, e voltar volta à de antes; a conversa nova
    // é do edital em uso; o turno aberto fica à vista com o edital trocado no meio.
    i64 loose = view.conversation;
    Str8 base = test_json(arena, TEST_EDITAL_PEQUENO);
    CHECK(test_import(db, arena, base, nullptr)); // e1/c1, o primeiro: o ativo
    CHECK(test_import(
        db, arena, test_json_edit(arena, base, "$.cargo", "{\"chave\":\"c2\",\"nome\":\"Dois\"}"),
        nullptr));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK_EQ_INT(view.conversation, loose);
    CHECK(db_assistant_send(db, arena, S8("chat"), S8("Oi, c1"), (Str8) {}, now, &turn, &error));
    CHECK(
        db_assistant_finish(db, arena, turn, DB_TURN_CONCLUIDO, S8("Ok"), (Str8) {}, now, &error));
    CHECK(db_set_active_cargo(db, arena, S8("e1/c2"), &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK_EQ_INT(view.conversation, 0); // a sem edital virou do c1
    CHECK(db_assistant_send(db, arena, S8("chat"), S8("Oi, c2"), (Str8) {}, now, &turn, &error));
    CHECK(
        db_assistant_finish(db, arena, turn, DB_TURN_CONCLUIDO, S8("Ok"), (Str8) {}, now, &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    i64 c2_conversation = view.conversation;
    CHECK(c2_conversation > loose && view.turn_count == 1);
    CHECK(db_set_active_cargo(db, arena, S8("e1/c1"), &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK(view.conversation == loose && view.turn_count == 1);
    if (view.turn_count == 1) {
        CHECK_STR8(view.turns[0].request, S8("Oi, c1"));
    }
    CHECK(db_assistant_new_conversation(db, arena, now, &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    i64 c1_fresh = view.conversation;
    CHECK(c1_fresh > c2_conversation && view.turn_count == 0);
    CHECK(db_set_active_cargo(db, arena, S8("e1/c2"), &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK_EQ_INT(view.conversation, c2_conversation);
    CHECK(db_assistant_send(db, arena, S8("chat"), S8("E agora?"), (Str8) {}, now, &turn, &error));
    CHECK(db_set_active_cargo(db, arena, S8("e1/c1"), &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK(view.conversation == c2_conversation && view.open_turn == turn);
    CHECK(
        db_assistant_finish(db, arena, turn, DB_TURN_CONCLUIDO, S8("Ok"), (Str8) {}, now, &error));
    CHECK(db_assistant_load(db, arena, 10, &view, &error));
    CHECK(view.conversation == c1_fresh && view.open_turn == 0);
    CHECK(db_agent_unregister(db, arena, &error));
    CHECK(db_agent_load(db, arena, &agent, &error) && !agent.present);
    db_close(db);
    arena_destroy(arena);
}

// A ficha do edital (formato "concurseiro-ficha", migração 34): importada para o cargo em uso, a
// mesma de novo é igual, outra troca a inteira; db_list_cargos a entrega com as colunas, as linhas
// (o valor ou a contagem, o destaque) e os blocos; as falhas da forma saem no relatório.
TEST(test_ficha)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    Str8 json = test_json(
        arena, "{'formato':'concurseiro-ficha','versao':1,'autor':'claude','colunas':[{'titulo':"
               "'Datas','icone':'calendar-days','cor':'azul','linhas':[{'rotulo':'Prova','valor':"
               "'31/01/2027','destaque':true},{'rotulo':'Faltam','contagem':'2027-01-31'}]}],"
               "'blocos':[{'titulo':'Conteúdo','texto':'Duas matérias.'}]}");
    Str8 now = S8("2026-11-22 10:00:00");
    Str8 error = {};
    Db_SheetImportStats stats = {};
    i64 last = test_journal_last(db, arena);
    CHECK(db_import_ficha(db, arena, json, now, &stats, &error));
    CHECK_STR8(stats.cargo, S8("e1/c1"));
    CHECK_STR8(stats.outcome, S8("novo"));
    test_report_object_is(db, 0, "ficha", "ficha/e1/c1", "novo");
    CHECK(db_import_ficha(db, arena, json, now, &stats, &error));
    CHECK_STR8(stats.outcome, S8("igual"));
    Str8 other = test_json_edit(arena, json, "$.colunas[0].titulo", "\"As datas\"");
    CHECK(db_import_ficha(db, arena, other, now, &stats, &error));
    CHECK_STR8(stats.outcome, S8("alterado"));
    CHECK_STR8(test_journal_since(db, arena, last),
               S8("dono|configuracao|ficha/e1/c1|criou\ndono|configuracao|ficha/e1/c1|alterou"));

    Db_CargoSummary *cargos = nullptr;
    u32 count = 0;
    CHECK(db_list_cargos(db, arena, &cargos, &count, &error));
    CHECK_EQ_INT(count, 1);
    if (count == 1) {
        const Db_Sheet *sheet = &cargos[0].sheet;
        CHECK(sheet->present);
        CHECK_EQ_INT(sheet->column_count, 1);
        CHECK_STR8(sheet->columns[0].title, S8("As datas"));
        CHECK_STR8(sheet->columns[0].icon, S8("calendar-days"));
        CHECK_STR8(sheet->columns[0].color, S8("azul"));
        CHECK_EQ_INT(sheet->columns[0].row_count, 2);
        CHECK(sheet->columns[0].rows[0].highlight && !sheet->columns[0].rows[1].highlight);
        CHECK_STR8(sheet->columns[0].rows[0].value, S8("31/01/2027"));
        CHECK_STR8(sheet->columns[0].rows[1].countdown, S8("2027-01-31"));
        CHECK_EQ_INT(sheet->block_count, 1);
        CHECK_STR8(sheet->blocks[0].text, S8("Duas matérias."));
    }

    // As falhas da forma: nada é gravado.
    CHECK(!db_import_ficha(
        db, arena, test_json_edit(arena, json, "$.colunas[0].linhas[0].contagem", "\"2027-01-31\""),
        now, nullptr, &error));
    test_report_failure_is(db, 0, "colunas[0].linhas[0]", "regra",
                           "a linha traz \"valor\" e \"contagem\": use um dos dois");
    CHECK(!db_import_ficha(db, arena, test_json_edit(arena, json, "$.colunas[0].cor", "\"roxo\""),
                           now, nullptr, &error));
    test_report_failure_is(db, 0, "colunas[0].cor", "valor",
                           "\"roxo\" não é um valor válido (use verde, azul, violeta, ambar, "
                           "laranja, ciano, vermelho, neutro)");
    CHECK(!db_import_ficha(db, arena, test_json_edit(arena, json, "$.autor", nullptr), now, nullptr,
                           &error));
    test_report_failure_is(db, 0, "autor", "ausente", "campo obrigatório ausente");
    Str8 five = json;
    for (u32 k = 1; k < 5; k++) {
        five = test_json_edit(arena, five,
                              k == 1   ? "$.colunas[1]"
                              : k == 2 ? "$.colunas[2]"
                              : k == 3 ? "$.colunas[3]"
                                       : "$.colunas[4]",
                              "{\"titulo\":\"X\",\"linhas\":[{\"rotulo\":\"a\",\"valor\":\"b\"}]}");
    }
    CHECK(!db_import_ficha(db, arena, five, now, nullptr, &error));
    test_report_failure_is(db, 0, "colunas", "tamanho", "a lista tem 5 elementos (máximo 4)");
    CHECK(db_list_cargos(db, arena, &cargos, &count, &error));
    CHECK(count == 1 && str8_equal(cargos[0].sheet.columns[0].title, S8("As datas")));
    db_close(db);
    arena_destroy(arena);
}

TEST(test_settings)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 value = S8("x");
    CHECK(!db_get_setting(db, arena, S8("tema"), &value, &error));
    CHECK_EQ_INT(error.len, 0); // ausente não é erro
    CHECK_EQ_INT(value.len, 0);

    CHECK(db_set_setting(db, arena, S8("tema"), S8("claro"), &error));
    CHECK(db_set_setting(db, arena, S8("tema"), S8("escuro"), &error));
    CHECK(db_set_setting(db, arena, S8("escala"), S8("1.25"), &error));
    CHECK(db_set_setting(db, arena, S8("nome_do_estudante"), S8("Ângela"), &error));
    CHECK(db_set_setting(db, arena, S8("vazio"), S8(""), &error));
    CHECK(db_get_setting(db, arena, S8("tema"), &value, &error));
    CHECK_STR8(value, S8("escuro"));
    CHECK(db_get_setting(db, arena, S8("nome_do_estudante"), &value, &error));
    CHECK_STR8(value, S8("Ângela"));
    CHECK(db_get_setting(db, arena, S8("vazio"), &value, &error));
    CHECK_EQ_INT(value.len, 0);

    // "cargo_ativo" é do banco: só a importação e db_set_active_cargo escrevem; ler pode.
    CHECK(!db_set_setting(db, arena, S8("cargo_ativo"), S8("e1/c2"), &error));
    CHECK_STR8(error, S8("erro ao gravar a preferência: \"cargo_ativo\" muda só pela troca do "
                         "edital em estudo (db_set_active_cargo)"));
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    CHECK(db_get_setting(db, arena, S8("cargo_ativo"), &value, &error));
    CHECK_STR8(value, S8("e1/c1"));

    // Chaves e valores recusados.
    CHECK(!db_set_setting(db, arena, S8("Tema"), S8("x"), &error));
    CHECK_STR8(error, S8("erro ao gravar a preferência: \"Tema\" não é uma chave de preferência "
                         "válida"));
    CHECK(!db_get_setting(db, arena, S8(""), &value, &error));
    CHECK(error.len > 0);
    CHECK(!db_set_setting(db, arena, S8("tema"), S8("\xC3"), &error));
    CHECK_STR8(error, S8("erro ao gravar a preferência: o valor precisa ser texto UTF-8 de até "
                         "4096 bytes"));
    // "dia_vira_as" só aceita a virada do dia de estudo, "HH:MM" de 00:00 a 11:59.
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("11:59"), &error));
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("00:00"), &error));
    static const char *const bad_rollover[] = {"12:00", "4:00",  "04:60", "24:00", "04:00:00",
                                               "",      "0a:00", "-1:00", "04h00"};
    for (u32 i = 0; i < ARRAY_COUNT(bad_rollover); i++) {
        CHECK(!db_set_setting(db, arena, S8("dia_vira_as"), str8_cstr(bad_rollover[i]), &error));
    }
    CHECK_STR8(error, S8("erro ao gravar a preferência: \"04h00\" não é uma virada do dia válida "
                         "(use HH:MM, de 00:00 a 11:59)"));
    CHECK(db_get_setting(db, arena, S8("dia_vira_as"), &value, &error));
    CHECK_STR8(value, S8("00:00"));

    u8 *big = PUSH_ARRAY(arena, u8, 4097);
    memset(big, 'x', 4097);
    CHECK(!db_set_setting(db, arena, S8("tema"), str8(big, 4097), &error));
    CHECK(db_set_setting(db, arena, S8("tema"), str8(big, 4096), &error));

    db_close(db);
    arena_destroy(arena);
}

// O andamento da abertura (Db_OpenOptions.progress): num banco novo, a etapa do arquivo e uma por
// migração, em ordem, até o total.
typedef struct TestOpenSteps {
    u32 calls;
    u32 last_done;
    u32 total;
    bool ordered;
} TestOpenSteps;

static void test_open_step(void *user, u32 done, u32 total)
{
    TestOpenSteps *steps = user;
    steps->ordered = steps->ordered && done == steps->last_done + 1 && done <= total &&
                     (steps->total == 0 || total == steps->total);
    steps->calls++;
    steps->last_done = done;
    steps->total = total;
}

TEST(test_open_progress)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    TestOpenSteps steps = {.ordered = true};
    Db_OpenOptions options = {.role = DB_ROLE_APP, .progress = test_open_step, .user = &steps};
    Db *db = db_open_with(arena, S8(":memory:"), &options, nullptr, &error);
    CHECK(db != nullptr);
    CHECK(steps.ordered);
    CHECK_EQ_INT(steps.total, 1 + DB_SCHEMA_VERSION); // o arquivo e todas as migrações
    CHECK_EQ_INT(steps.calls, steps.total);
    CHECK_EQ_INT(steps.last_done, steps.total);
    db_close(db);
    arena_destroy(arena);
}

TEST(test_notifications_migration)
{
    Arena *arena = arena_create(0);
    Str8 folder = test_temp_folder(arena, "v32-notificacoes");
    Str8 path = test_join(arena, folder, "teste.db");
    Str8 error = {};
    Db_Schema v32 = {.migrations = DB_MIGRATIONS, .count = 32};
    Db *db = test_open_schema(arena, path, &v32, nullptr, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK(db_import_edital(db, arena, test_edital_real, nullptr, &error));
        db_close(db);
        CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), 32);
        db = db_open(arena, path, &error);
        CHECK(db != nullptr);
        if (db != nullptr) {
            Db_Notification n = {.title = S8("Migrado"), .progress = -1};
            CHECK(db_notification_save(db, arena, &n, S8("2026-11-24 10:00:00"), &error));
            Db_Cargo cargo = {};
            CHECK(db_load_cargo(db, arena, &cargo, &error));
            CHECK_STR8(cargo.key, S8(TEST_CARGO_REAL));
            db_close(db);
        }
        CHECK_EQ_INT(test_raw_i64(arena, path, "PRAGMA user_version"), DB_SCHEMA_VERSION);
    }
    test_remove_folder(arena, folder);
    arena_destroy(arena);
}

TEST(test_notifications)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 now = S8("2026-11-24 10:00:00");
    db_set_actor(db, DB_ACTOR_AGENTE);
    Db_Notification n = {.kind = DB_NOTIF_INFO,
                         .title = S8("Olá"),
                         .key = S8("plano"),
                         .duration_s = 8,
                         .progress = -1};
    CHECK(db_notification_save(db, arena, &n, now, &error));
    CHECK_EQ_INT(n.version, 1);
    i64 first = n.id;
    Db_Notification other = {
        .kind = DB_NOTIF_SUCESSO, .title = S8("Pronto"), .key = S8("plano"), .progress = 100};
    CHECK(db_notification_save(db, arena, &other, now, &error));
    CHECK_EQ_INT(other.id, first);
    CHECK_EQ_INT(other.version, 2);
    CHECK(!db_notification_save(db, arena, &n, now, &error)); // versão antiga
    Db_Notification *list = nullptr;
    u32 count = 0;
    CHECK(db_load_notifications(db, arena, &list, &count, &error));
    CHECK_EQ_INT(count, 1);
    if (count == 1 && list != nullptr) {
        CHECK_STR8(list[0].title, S8("Pronto"));
    }
    Db_ChangeList changes = {};
    CHECK(db_load_changes(db, arena, 0, 100, &changes, &error));
    CHECK_EQ_INT(changes.count, 2);
    if (changes.count == 2 && changes.changes != nullptr) {
        CHECK_STR8(changes.changes[0].key, str8_fmt(arena, "notificacao/%lld", (long long) first));
        CHECK_EQ_INT(changes.changes[0].actor, DB_ACTOR_AGENTE);
        CHECK_EQ_INT(changes.changes[0].domain, DB_DOMAIN_CONFIGURACAO);
        CHECK_STR8(changes.changes[1].action, S8("alterou"));
    }
    const char *bad[] = {"titulo = ''",
                         "titulo = printf('%081d', 0)",
                         "texto = printf('%0241d', 0)",
                         "contexto = printf('%0101d', 0)",
                         "acao_rotulo = printf('%033d', 0)",
                         "chave = ''",
                         "chave = 'A'",
                         "chave = printf('%065d', 0)",
                         "tipo = 'outro'",
                         "progresso = -2",
                         "progresso = 101",
                         "duracao = -1",
                         "duracao = 3601",
                         "estimativa = -1",
                         "estimativa = 86401",
                         "estado = 'outro'",
                         "versao = 0",
                         "ator = 'outro'",
                         "criada_em = 'ontem'",
                         "atualizada_em = 'ontem'"};
    for (u32 i = 0; i < ARRAY_COUNT(bad); i++) {
        Str8 sql =
            str8_fmt(arena, "UPDATE notificacao SET %s WHERE id = %lld", bad[i], (long long) first);
        CHECK_EQ_INT(sqlite3_exec(db->conn, str8_to_cstr(arena, sql), nullptr, nullptr, nullptr) %
                         256,
                     SQLITE_CONSTRAINT);
    }
    int duplicate = sqlite3_exec(
        db->conn,
        "INSERT INTO notificacao SELECT id + 1, versao, chave, tipo, titulo, texto, contexto, "
        "acao_rotulo, acao_tela, acao_alvo, acao_etapa, duracao, progresso, estimativa, "
        "estado, 'outro/cargo', ator, criada_em, atualizada_em, encerrada_em FROM notificacao",
        nullptr, nullptr, nullptr);
    CHECK_EQ_INT(duplicate % 256, SQLITE_CONSTRAINT);
    Db_Notification invalid = other;
    invalid.title = S8("linha\nquebrada");
    CHECK(!db_notification_save(db, arena, &invalid, now, &error));
    invalid.title = S8("controle\xc2\x80");
    CHECK(!db_notification_save(db, arena, &invalid, now, &error));
    u8 *accented = PUSH_ARRAY(arena, u8, 160);
    for (u64 i = 0; i < 80; i++) {
        accented[2 * i] = 0xc3;
        accented[2 * i + 1] = 0xa1;
    }
    Db_Notification boundary = {
        .title = str8(accented, 160),
        .text = str8_fmt(arena, "%0240d", 0),
        .context = str8_fmt(arena, "%0100d", 0),
        .key = str8_fmt(arena, "%064d", 0),
        .action_label = str8_fmt(arena, "%032d", 0),
        .action_screen = S8("evolucao"),
        .duration_s = 3600,
        .estimate_s = 86400,
        .progress = 100,
    };
    CHECK(db_notification_save(db, arena, &boundary, now, &error)); // 80 caracteres, 160 bytes
    CHECK(db_notification_finish(db, arena, boundary.id, 0, DB_NOTIF_ACIONADA, now, &error));
    for (u32 i = 0; i < 20; i++) {
        Db_Notification next = {.kind = DB_NOTIF_INFO, .title = S8("Nova"), .progress = -1};
        CHECK(db_notification_save(db, arena, &next, now, &error));
    }
    CHECK(db_load_notifications(db, arena, &list, &count, &error));
    CHECK_EQ_INT(count, 20);
    if (count > 0 && list != nullptr) {
        CHECK(list[0].id != first); // a primeira expirou
        CHECK(db_notification_finish(db, arena, list[0].id, 0, DB_NOTIF_DISPENSADA, now, &error));
        CHECK(db_notification_finish(db, arena, list[0].id, 0, DB_NOTIF_ACIONADA, now,
                                     &error)); // idempotente
    }
    CHECK(db_notifications_lose_old(db, arena, now, &error));
    CHECK(db_load_notifications(db, arena, &list, &count, &error));
    CHECK_EQ_INT(count, 0);
    for (u32 i = 0; i < 20; i++) {
        Db_Notification next = {
            .kind = DB_NOTIF_PROCESSAMENTO, .title = S8("Processando"), .progress = -1};
        CHECK(db_notification_save(db, arena, &next, now, &error));
    }
    Db_Notification next = {.kind = DB_NOTIF_INFO, .title = S8("Sem vaga"), .progress = -1};
    CHECK(!db_notification_save(db, arena, &next, now, &error));
    CHECK(db_load_notifications(db, arena, &list, &count, &error));
    CHECK_EQ_INT(count, 20);
    CHECK(db_import_edital(db, arena, test_edital_real, nullptr, &error));
    CHECK(db_load_notifications(db, arena, &list, &count, &error));
    CHECK_EQ_INT(count, 20); // sem cargo também aparece no cargo ativo
    next.key = S8("cargo-unico");
    CHECK(db_notification_save(db, arena, &next, now, &error)); // outro limite por cargo
    CHECK(test_import(db, arena, test_json(arena, TEST_EDITAL_PEQUENO), nullptr));
    CHECK(db_use_cargo(db, arena, S8("e1/c1"), &error));
    next.id = 0;
    next.version = 0;
    CHECK(!db_notification_save(db, arena, &next, now, &error));
    CHECK_CONTAINS(error, "outro edital");
    CHECK(db_notifications_lose_old(db, arena, now, &error));
    db_close(db);
    arena_destroy(arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a conexão de apoio vem antes de db_open.
    if (sqlite3_initialize() != SQLITE_OK || sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_db: não foi possível abrir o SQLite\n");
        return 1;
    }
    RUN_TEST(test_real_edital);
    RUN_TEST(test_reimport_keeps_progress);
    RUN_TEST(test_two_cargos);
    RUN_TEST(test_cargo_rounds);
    RUN_TEST(test_topic_parts);
    RUN_TEST(test_set_done_batch);
    RUN_TEST(test_set_open);
    RUN_TEST(test_file_reopen);
    RUN_TEST(test_file_refused_untouched);
    RUN_TEST(test_open_while_other_writes);
    RUN_TEST(test_open_waits_for_exclusive_lock);
    RUN_TEST(test_open_progress);
    RUN_TEST(test_file_bad);
    RUN_TEST(test_migration_rebuilds_parent);
    RUN_TEST(test_backup_rotation_budget);
    RUN_TEST(test_esquema_base);
    RUN_TEST(test_open_v17_database);
#ifndef _WIN32
    RUN_TEST(test_killed_midway);
    RUN_TEST(test_long_reader);
#endif
    RUN_TEST(test_v17_cargo_fallback);
    RUN_TEST(test_migration_orphan_refused);
    RUN_TEST(test_busy);
    RUN_TEST(test_readonly_file);
    RUN_TEST(test_bad_json);
    RUN_TEST(test_import_report_edital);
    RUN_TEST(test_limits);
    RUN_TEST(test_focus_sessions);
    RUN_TEST(test_guard_revision);
    RUN_TEST(test_journal);
    RUN_TEST(test_requests);
    RUN_TEST(test_notifications);
    RUN_TEST(test_notifications_migration);
    RUN_TEST(test_request_params);
    RUN_TEST(test_request_retry);
    RUN_TEST(test_request_pre_edital);
    RUN_TEST(test_ficha);
    RUN_TEST(test_assistant);
    RUN_TEST(test_settings);
    sqlite3_close(test_sql);
    scratch_release_thread();
    return test_finish("db");
}
