// test_questoes.c — testes das questões, baterias, simulados, observações e da Evolução no módulo
// db (src/db/db_questao.c, db_simulado.c, db_evolucao.c e a migração 5): o esquema (as regras como
// CHECK e gatilhos, e as visões abrindo num sqlite3 sem as funções do programa), a importação do
// exemplo real (tests/dados/questoes-exemplo.json) e a reimportação igual, o catálogo de mensagens
// (cada recusa com o caminho e o motivo, e nada gravado), as versões e as guardas (arquivo velho,
// gabarito de questão respondida, texto-base, bateria e simulado com histórico), as tentativas
// (imutáveis, primeira distinguível), a aba Questões, a bateria aberta e o resumo dela, o simulado
// inteiro (sessão aberta sem correção, entrega, nota pela regra do edital, resultado e correção),
// as ligações do Cronograma (materiais e bateria de cada bloco), o Edital (questões e revisões por
// item) e a Evolução (cartões, radares, semanas, calendário, marcos, pontos críticos e
// observações).
//
// O módulo entra inteiro (build em unidade única): o teste alcança a conexão por dentro (Db.conn)
// para ler as tabelas e as visões como um agente. As importações vêm do `now` fixo NOW (sexta,
// 20/11).

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c" // o db confere as imagens das notas
#include "db/db.c"

#include "test.h"
#include "vfs_falha.h"
#include "test_relatorio.inc"
#include "volume_gerar.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h> // getpid

static const u8 test_edital_data[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const u8 test_materiais_data[] = {
#embed "dados/materiais-exemplo.json"
};
static const u8 test_questoes_data[] = {
#embed "dados/questoes-exemplo.json"
};
static const u8 test_cronograma_data[] = {
#embed "dados/cronograma-questoes.json"
};
static const u8 test_observacoes_data[] = {
#embed "dados/observacoes-exemplo.json"
};

#define TEST_EMBED(data) ((Str8) {data, sizeof(data)})

#define C     "concordia-2026/analista-gestao-administrativa"
#define LP    C "/lingua-portuguesa"
#define CRASE LP "/concordancia-regencia-crase/crase"
#define CE    C "/conhecimentos-especificos"
#define NOW   "2026-11-20 08:00:00"
#define TODAY "2026-11-20"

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

// Roda `sql` (uma instrução que muda o banco) e devolve a mensagem do SQLite ("" se deu certo).
static Str8 test_exec(Db *db, Arena *arena, const char *sql)
{
    char *message = nullptr;
    int rc = sqlite3_exec(db->conn, sql, nullptr, nullptr, &message);
    Str8 out = rc == SQLITE_OK ? (Str8) {} : str8_copy(arena, str8_cstr(message));
    sqlite3_free(message);
    return out;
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
    return str8_fmt(arena, "%.*s/concurseiro-test-questoes-%d-%s.db", (int) dir.len,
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

// Importa questões e devolve "novas alteradas iguais apagadas textos baterias simulados", ou a
// falha.
static Str8 test_import(Db *db, Arena *arena, Str8 json, const char *now)
{
    Db_QuestionImportStats stats = {};
    Str8 error = {};
    if (!db_import_questoes(db, arena, json, str8_cstr(now), &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    // O relatório e o resumo contam igual: as questões; os apagados de todo tipo; os textos-base,
    // as baterias e os simulados novos ou alterados.
    CHECK_EQ_INT(test_report_count(db, "questao", "novo"), stats.new_count);
    CHECK_EQ_INT(test_report_count(db, "questao", "alterado"), stats.changed_count);
    CHECK_EQ_INT(test_report_count(db, "questao", "igual"), stats.same_count);
    CHECK_EQ_INT(test_report_count(db, "questao", "apagado") +
                     test_report_count(db, "bateria", "apagado") +
                     test_report_count(db, "simulado", "apagado"),
                 stats.deleted_count);
    CHECK_EQ_INT(test_report_count(db, "texto_base", "novo") +
                     test_report_count(db, "texto_base", "alterado"),
                 stats.texts);
    CHECK_EQ_INT(test_report_count(db, "bateria", "novo") +
                     test_report_count(db, "bateria", "alterado"),
                 stats.batteries);
    CHECK_EQ_INT(test_report_count(db, "simulado", "novo") +
                     test_report_count(db, "simulado", "alterado"),
                 stats.simulados);
    return str8_fmt(arena, "%u %u %u %u %u %u %u", stats.new_count, stats.changed_count,
                    stats.same_count, stats.deleted_count, stats.texts, stats.batteries,
                    stats.simulados);
}

// O banco de teste pode ser lido como um todo: um retrato das tabelas das questões, para provar que
// uma importação recusada não muda nada.
static Str8 test_snapshot(Db *db, Arena *arena)
{
    return test_rows(
        db, arena,
        "SELECT (SELECT count(*) FROM questao), (SELECT count(*) FROM questao_versao), "
        "(SELECT count(*) FROM alternativa), (SELECT count(*) FROM questao_item), "
        "(SELECT count(*) FROM texto_base), (SELECT count(*) FROM bateria), "
        "(SELECT count(*) FROM bateria_questao), (SELECT count(*) FROM simulado), "
        "(SELECT count(*) FROM simulado_questao), (SELECT count(*) FROM ia_lote), "
        "(SELECT count(*) FROM tentativa), (SELECT coalesce(sum(versao), 0) FROM questao), "
        "(SELECT count(*) FROM questao WHERE excluido_em IS NOT NULL), "
        "(SELECT count(*) FROM temp.sqlite_schema)");
}

// A importação recusa o arquivo com `expected` e nada muda no banco.
static void test_refused(Db *db, Arena *arena, Str8 json, const char *now, const char *expected)
{
    Str8 before = test_snapshot(db, arena);
    Str8 error = {};
    Db_QuestionImportStats stats = {};
    CHECK(!db_import_questoes(db, arena, json, str8_cstr(now), &stats, &error));
    CHECK_STR8(error, str8_cstr(expected));
    test_report_refused(db, error);
    CHECK_STR8(test_snapshot(db, arena), before);
    CHECK_EQ_INT(stats.new_count + stats.changed_count + stats.same_count + stats.deleted_count, 0);
}

// Um banco com o edital de Concórdia.
static Db *test_open(Arena *arena)
{
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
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

// O banco completo: edital, materiais, questões (baterias e simulado), cronograma e observações.
static Db *test_open_full(Arena *arena)
{
    Db *db = test_open(arena);
    if (db == nullptr) {
        return nullptr;
    }
    Str8 error = {};
    CHECK(
        db_import_materiais(db, arena, TEST_EMBED(test_materiais_data), S8(NOW), nullptr, &error));
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_questoes_data), NOW), S8("6 0 0 0 1 1 1"));
    CHECK(db_import_cronograma(db, arena, TEST_EMBED(test_cronograma_data), S8(NOW), nullptr,
                               &error));
    CHECK(db_import_observacoes(db, arena, TEST_EMBED(test_observacoes_data), S8(NOW), nullptr,
                                &error));
    return db;
}

// Uma tentativa de treino, no banco.
static Db_Attempt test_answer(Db *db, Arena *arena, const char *question, const char *answer,
                              i32 seconds, const char *battery, const char *now)
{
    Db_Attempt attempt = {};
    Str8 error = {};
    Db_AttemptNew in = {.question = str8_cstr(question),
                        .answer = str8_cstr(answer),
                        .seconds = seconds,
                        .battery = str8_cstr(battery),
                        .now = str8_cstr(now)};
    bool ok = db_add_attempt(db, arena, &in, &attempt, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
    return attempt;
}

// A mensagem de falha de db_add_attempt.
static Str8 test_answer_error(Db *db, Arena *arena, const char *question, const char *answer,
                              i32 seconds, const char *battery, const char *now)
{
    Db_Attempt attempt = {};
    Str8 error = {};
    Db_AttemptNew in = {.question = str8_cstr(question),
                        .answer = str8_cstr(answer),
                        .seconds = seconds,
                        .battery = str8_cstr(battery),
                        .now = str8_cstr(now)};
    CHECK(!db_add_attempt(db, arena, &in, &attempt, &error));
    CHECK_EQ_INT(attempt.id, 0);
    return error;
}

// ---- Esquema ----------------------------------------------------------------------------------

// As regras do esquema como CHECK e gatilhos, e as visões abrindo num sqlite3 sem as funções do
// programa, como o dos agentes.
TEST(test_schema)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "esquema");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave || ':' || nome, ' ' ORDER BY ordem) "
                         "FROM questao_origem"),
               S8("real:Prova real adaptada:Adaptada gerada:Gerada por IA usuario:Do dono"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave || ':' || nome, ' ' ORDER BY ordem) "
                         "FROM questao_dificuldade"),
               S8("facil:Fácil media:Média dificil:Difícil"));
    db_close(db);
    arena_destroy(arena);

    // O esquema recusa o que a especificação proíbe, mesmo escrito por fora da importação.
    arena = arena_create(0);
    db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    static const char base[] =
        "INSERT INTO questao (chave, formato, enunciado, gabarito, explicacao, dificuldade, "
        "origem, "
        "%s estado, versao, autor, lote, criado_em, alterado_em) "
        "VALUES ('t1', 'certo_errado', 'Afirmação.', 'certo', 'Porque sim.', 'media', '%s', %s "
        "'candidata', 1, 'claude', 1, '2026-11-20 08:00:00', '2026-11-20 08:00:00')";
    // gerada com banca, ano e órgão: recusada (inventar prova real)
    CHECK_CONTAINS(
        test_exec(db, arena,
                  str8_to_cstr(arena, str8_fmt(arena, base, "banca, ano, orgao,", "gerada",
                                               "'FEPESE', 2023, 'Prefeitura',"))),
        "CHECK constraint failed");
    // real sem ano: recusada
    CHECK_CONTAINS(test_exec(db, arena,
                             str8_to_cstr(arena, str8_fmt(arena, base, "banca, orgao,", "real",
                                                          "'FEPESE', 'Prefeitura',"))),
                   "CHECK constraint failed");
    // adaptada sem fonte: recusada
    CHECK_CONTAINS(
        test_exec(db, arena, str8_to_cstr(arena, str8_fmt(arena, base, "", "adaptada", ""))),
        "CHECK constraint failed");
    // validada sem validação: recusada
    CHECK_CONTAINS(
        test_exec(
            db, arena,
            "INSERT INTO questao (chave, formato, enunciado, gabarito, explicacao, dificuldade, "
            "origem, estado, versao, autor, lote, criado_em, alterado_em) VALUES ('t2', "
            "'certo_errado', 'x', 'certo', 'y', 'media', 'gerada', 'validada', 1, 'claude', 1, "
            "'2026-11-20 08:00:00', '2026-11-20 08:00:00')"),
        "CHECK constraint failed");
    // gabarito de múltipla escolha que não é letra: recusado
    CHECK_CONTAINS(
        test_exec(
            db, arena,
            "INSERT INTO questao (chave, formato, enunciado, gabarito, explicacao, dificuldade, "
            "origem, estado, versao, autor, lote, criado_em, alterado_em) VALUES ('t3', "
            "'multipla', 'x', 'certo', 'y', 'media', 'gerada', 'candidata', 1, 'claude', 1, "
            "'2026-11-20 08:00:00', '2026-11-20 08:00:00')"),
        "CHECK constraint failed");
    // Uma tentativa nunca muda (exceto a dificuldade percebida) nem se apaga.
    test_answer(db, arena, "lp-crase-01", "C", 30, "", "2026-11-20 09:00:00");
    CHECK_CONTAINS(test_exec(db, arena, "UPDATE tentativa SET certa = 0"),
                   "uma tentativa não muda: só a dificuldade percebida se grava depois");
    CHECK_CONTAINS(test_exec(db, arena, "UPDATE tentativa SET resposta = 'A'"),
                   "uma tentativa não muda");
    CHECK_CONTAINS(test_exec(db, arena, "DELETE FROM tentativa"),
                   "uma tentativa não se apaga: o histórico é permanente");
    CHECK_STR8(test_exec(db, arena, "UPDATE tentativa SET dificuldade = 'dificil'"), S8(""));
    // Só uma sessão aberta por simulado.
    CHECK_STR8(test_exec(db, arena,
                         "INSERT INTO simulado_sessao (simulado, iniciada_em, limite_em) VALUES "
                         "('simulado-curto', '2026-11-22 09:00:00', '2026-11-22 10:00:00')"),
               S8(""));
    CHECK_CONTAINS(
        test_exec(db, arena,
                  "INSERT INTO simulado_sessao (simulado, iniciada_em, limite_em) VALUES "
                  "('simulado-curto', '2026-11-22 09:30:00', '2026-11-22 10:30:00')"),
        "UNIQUE constraint failed");
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);

    // Um sqlite3 de agente (sem as funções do programa) abre todas as visões.
    arena = arena_create(0);
    path = test_temp_path(arena, "visoes");
    test_remove_db(arena, path);
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
        CHECK_STR8(test_import(db, arena, TEST_EMBED(test_questoes_data), NOW),
                   S8("6 0 0 0 1 1 1"));
        test_answer(db, arena, "lp-crase-01", "C", 30, "bateria-lp-crase-concordancia",
                    "2026-11-20 09:00:00");
        db_close(db);
    }
    sqlite3 *raw = nullptr;
    CHECK(sqlite3_open_v2(str8_to_cstr(arena, path), &raw, SQLITE_OPEN_READONLY, nullptr) ==
          SQLITE_OK);
    static const char *const views[] = {
        "v_questao_local",      "v_questao_sem_item",  "v_questao",          "v_tentativa",
        "v_questao_para_rever", "v_questao_item",      "v_bateria",          "v_simulado",
        "v_simulado_sessao",    "v_simulado_resposta", "v_simulado_materia", "v_acerto_semana",
        "v_ponto_critico",      "v_observacao",        "v_crono_dia_json",   "v_dia"};
    for (u32 i = 0; i < ARRAY_COUNT(views); i++) {
        Str8 sql = str8_fmt(arena, "SELECT count(*) FROM %s", views[i]);
        sqlite3_stmt *stmt = nullptr;
        int rc = sqlite3_prepare_v3(raw, str8_to_cstr(arena, sql), -1, 0, &stmt, nullptr);
        CHECK(rc == SQLITE_OK);
        if (rc == SQLITE_OK) {
            CHECK(sqlite3_step(stmt) == SQLITE_ROW);
        } else {
            fprintf(stderr, "    %s: %s\n", views[i], sqlite3_errmsg(raw));
        }
        sqlite3_finalize(stmt);
    }
    CHECK_STR8(test_rows_conn(raw, arena,
                              "SELECT (SELECT count(*) FROM v_questao), (SELECT count(*) FROM "
                              "v_tentativa), (SELECT count(*) FROM v_bateria), (SELECT count(*) "
                              "FROM v_simulado), (SELECT feitas FROM v_bateria)"),
               S8("6|1|1|1|1"));
    sqlite3_close(raw);
    arena_destroy(arena);
}

// ---- Importação -------------------------------------------------------------------------------

// As marcações do dono (db_tinta.c, migração 62): gravar no escopo, ler na ordem, apagar alguns
// (a borracha), regravar com o mesmo id (o desfazer) e limpar o escopo inteiro; as recusas não
// gravam nada.
TEST(test_ink_strokes)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_InkStroke a = {.id = 10,
                      .question = S8("lp-crase-01"),
                      .marker = true,
                      .color = 0xFFD43B,
                      .size = 22.0f,
                      .points = S8("\x01\x02\x00\x03"),
                      .created = S8(NOW)};
    Db_InkStroke b = {.id = 11,
                      .question = S8("lp-crase-02"),
                      .color = 0x4C8DF6,
                      .size = 3.0f,
                      .points = S8("\x01"),
                      .created = S8(NOW)};
    CHECK(db_ink_add(db, arena, S8("bateria:b1"), &a, &error));
    CHECK(db_ink_add(db, arena, S8("bateria:b1"), &b, &error));
    CHECK(db_ink_add(db, arena, S8("bateria:b1"), &a, &error)); // o mesmo id: nada muda
    Db_InkStroke other = b;
    other.id = 12;
    CHECK(db_ink_add(db, arena, S8("simulado:3"), &other, &error));
    Db_InkStrokes got = {0};
    CHECK(db_ink_load(db, arena, S8("bateria:b1"), &got, &error));
    CHECK_EQ_INT(got.count, 2);
    if (got.count == 2) {
        CHECK_EQ_INT(got.items[0].id, 10);
        CHECK(got.items[0].marker && !got.items[1].marker);
        CHECK_EQ_INT(got.items[0].color, 0xFFD43B);
        CHECK(str8_equal(got.items[0].points, S8("\x01\x02\x00\x03")));
        CHECK(str8_equal(got.items[1].question, S8("lp-crase-02")));
    }
    // A borracha e o desfazer dela (o mesmo id de volta).
    i64 ids[] = {10, 99};
    CHECK(db_ink_delete(db, arena, ids, 2, &error));
    CHECK(db_ink_load(db, arena, S8("bateria:b1"), &got, &error));
    CHECK_EQ_INT(got.count, 1);
    CHECK(db_ink_add(db, arena, S8("bateria:b1"), &a, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT group_concat(id) FROM tinta_traco"), S8("10,11,12"));
    // Recusas: o traço vazio, a espessura fora dos limites, o instante e o escopo inválidos.
    Db_InkStroke bad = b;
    bad.id = 20;
    bad.points = (Str8) {0};
    CHECK(!db_ink_add(db, arena, S8("bateria:b1"), &bad, &error));
    bad.points = S8("\x01");
    bad.size = 0.0f;
    CHECK(!db_ink_add(db, arena, S8("bateria:b1"), &bad, &error));
    bad.size = 3.0f;
    bad.created = S8("ontem");
    CHECK(!db_ink_add(db, arena, S8("bateria:b1"), &bad, &error));
    CHECK(!db_ink_load(db, arena, S8(""), &got, &error));
    // O "Limpar tudo" apaga o escopo e deixa os outros.
    CHECK(db_ink_clear(db, arena, S8("bateria:b1"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT group_concat(escopo) FROM tinta_traco"),
               S8("simulado:3"));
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
    Str8 json = TEST_EMBED(test_questoes_data);
    Db_QuestionImportStats stats = {};
    Str8 error = {};
    CHECK(db_import_questoes(db, arena, json, S8(NOW), &stats, &error));
    CHECK_STR8(stats.batch_key, S8("questoes-exemplo-2026-11-20"));
    CHECK_STR8(stats.author, S8("claude"));
    CHECK_EQ_INT(stats.new_count, 6);
    CHECK(stats.texts == 1 && stats.batteries == 1 && stats.simulados == 1);
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT (SELECT count(*) FROM questao), (SELECT count(*) FROM alternativa), "
                  "(SELECT count(*) FROM questao_item WHERE principal), "
                  "(SELECT count(*) FROM questao_versao), (SELECT count(*) FROM texto_base), "
                  "(SELECT count(*) FROM bateria_questao), (SELECT count(*) FROM "
                  "simulado_questao), (SELECT count(*) FROM ia_lote)"),
        S8("6|15|6|6|1|2|5|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave || ':' || estado || ':' || origem, ' ' "
                         "ORDER BY chave) FROM questao"),
               S8("ce-candidata-06:candidata:gerada ce-inexigibilidade-04:validada:gerada "
                  "ce-principios-05:validada:gerada lp-concordancia-02:validada:gerada "
                  "lp-crase-01:validada:gerada rl-regra-de-tres-03:validada:gerada"));
    // O simulado leva a regra do edital: valor da matéria por questão, máximo 1,45, mínimo 5,00.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT questoes, maximo_centesimos, minimo_centesimos, completo, "
                         "prevista_em, duracao_min FROM v_simulado"),
               S8("5|145|500|0|2026-11-22|60"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT group_concat(ordem || ':' || valor_centesimos, ' ' ORDER BY ordem) "
                  "FROM simulado_questao"),
        S8("1:30 2:30 3:25 4:30 5:30"));
    // O texto-base fica ligado à questão certo/errado.
    CHECK_STR8(
        test_rows(db, arena, "SELECT texto_base FROM questao WHERE chave = 'lp-concordancia-02'"),
        S8("tb-comunicado-recesso"));

    // Reimportar o mesmo arquivo não muda nada: iguais, sem lote novo nem versão nova.
    Str8 before = test_snapshot(db, arena);
    CHECK_STR8(test_import(db, arena, json, "2026-11-20 08:10:00"), S8("0 0 6 0 0 0 0"));
    CHECK_STR8(test_snapshot(db, arena), before);

    // Ida e volta: a questão como a visão a devolve (json) importa "igual".
    sqlite3_stmt *stmt = nullptr;
    int rc =
        sqlite3_prepare_v3(db->conn,
                           "SELECT json_object('formato', 'concurseiro-questoes', 'versao', 1, "
                           "'lote', json(?1), 'questoes', json_group_array(json(json))) "
                           "FROM v_questao",
                           -1, 0, &stmt, nullptr);
    CHECK(rc == SQLITE_OK);
    if (rc == SQLITE_OK) {
        Str8 lote =
            S8("{\"chave\":\"volta\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-20 08:00:00\"}");
        db_bind_text(stmt, 1, lote);
        CHECK(sqlite3_step(stmt) == SQLITE_ROW);
        Str8 file = str8_copy(arena, db_column_view(stmt, 0));
        sqlite3_finalize(stmt);
        CHECK_STR8(test_import(db, arena, file, "2026-11-20 08:20:00"), S8("0 0 6 0 0 0 0"));
    }
    db_close(db);
    arena_destroy(arena);
}

// O catálogo de recusas: cada uma com o caminho no JSON e o motivo, e nada gravado.
TEST(test_messages)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_questoes_data);
    struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"json_remove(?1, '$.lote')", "lote: campo obrigatório ausente"},
        {"json_set(?1, '$.formato', 'concurseiro-notas')",
         "formato: precisa ser \"concurseiro-questoes\""},
        {"json_set(?1, '$.versao', 2)",
         "versao: a versão 2 não é lida por este programa (ele lê a versão 1)"},
        {"json_remove(?1, '$.textos_base', '$.questoes', '$.baterias', '$.simulados')",
         "o arquivo não traz nada: use textos_base, questoes, baterias, simulados ou apagar"},
        {"json_set(?1, '$.questoes[0].xyz', 1)", "questoes[0].xyz: campo desconhecido"},
        {"json_set(?1, '$.questoes[0].enunciado', '')",
         "questoes[0].enunciado: o texto está vazio"},
        {"json_set(?1, '$.questoes[0].estado', 'pronta')",
         "questoes[0].estado: \"pronta\" não é um valor válido (use candidata, validada, suspensa, "
         "anulada)"},
        {"json_set(?1, '$.questoes[0].itens', json('[]'))",
         "questoes[0].itens: a lista está vazia"},
        {"json_set(?1, '$.questoes[0].itens[0]', '" LP "/nao-existe')",
         "questoes[0].itens[0]: \"" LP "/nao-existe\" não é chave de item de edital importado (use "
         "a chave completa: edital/cargo/matéria/...)"},
        {"json_set(json_remove(?1, '$.questoes[0].alternativas[4]'), '$.questoes[0].gabarito', "
         "'E')",
         "questoes[0].gabarito: o gabarito \"E\" não é uma das alternativas (A a D)"},
        {"json_remove(?1, '$.questoes[0].alternativas[4]', '$.questoes[0].alternativas[3]', "
         "'$.questoes[0].alternativas[2]', '$.questoes[0].alternativas[1]')",
         "questoes[0].alternativas: uma questão \"multipla\" precisa de 2 a 5 alternativas (tem "
         "1)"},
        {"json_set(?1, '$.questoes[1].alternativas', json('[{\"letra\":\"A\",\"texto\":\"x\","
         "\"explicacao\":\"y\"}]'))",
         "questoes[1].alternativas: uma questão \"certo_errado\" não leva alternativas (o "
         "enunciado "
         "é a afirmação; o gabarito é \"certo\" ou \"errado\")"},
        {"json_set(?1, '$.questoes[0].alternativas[1].letra', 'C')",
         "questoes[0].alternativas[1].letra: precisa ser \"B\" (as alternativas vão de A a E, em "
         "ordem, sem lacuna)"},
        {"json_remove(?1, '$.questoes[0].alternativas[2].explicacao')",
         "questoes[0].alternativas[2].explicacao: campo obrigatório ausente"},
        {"json_set(?1, '$.questoes[1].gabarito', 'C')",
         "questoes[1].gabarito: o gabarito de uma questão \"certo_errado\" é \"certo\" ou "
         "\"errado\""},
        {"json_set(?1, '$.questoes[0].origem', 'real', '$.questoes[0].banca', 'FEPESE', "
         "'$.questoes[0].orgao', 'Prefeitura de Teste')",
         "questoes[0].ano: campo obrigatório ausente numa questão \"real\" (banca, ano e orgao "
         "identificam a prova)"},
        {"json_set(?1, '$.questoes[0].banca', 'FEPESE')",
         "questoes[0].banca: uma questão \"gerada\" não leva banca: isso é de prova real, e é "
         "proibido inventar (cite a base normativa na explicação)"},
        {"json_set(?1, '$.questoes[0].numero', 3)",
         "questoes[0].numero: uma questão \"gerada\" não leva numero: isso é de prova real, e é "
         "proibido inventar (cite a base normativa na explicação)"},
        {"json_set(?1, '$.questoes[0].origem', 'adaptada')",
         "questoes[0].fonte: campo obrigatório ausente numa questão \"adaptada\" (diga de que "
         "prova ou texto ela foi adaptada)"},
        {"json_remove(?1, '$.questoes[0].validacao')",
         "questoes[0].validacao: campo obrigatório ausente numa questão \"validada\" (como e "
         "quando ela foi conferida)"},
        {"json_set(?1, '$.questoes[0].validada_em', '2026-11-21')",
         "questoes[0].validada_em: \"2026-11-21\" vem depois da importação (2026-11-20)"},
        {"json_set(?1, '$.questoes[1].texto_base', 'tb-nao-existe')",
         "questoes[1].texto_base: o texto-base \"tb-nao-existe\" não existe (nem neste arquivo, em "
         "textos_base, nem no banco)"},
        {"json_set(?1, '$.questoes[1].chave', 'lp-crase-01')",
         "questoes[1].chave: \"lp-crase-01\" repete a chave de questoes[0]"},
        {"json_set(?1, '$.questoes[0].itens', json('[\"" CRASE "\",\"" CRASE "\"]'))",
         "questoes[0].itens[1]: \"" CRASE "\" repete questoes[0].itens[0]"},
        {"json_set(?1, '$.baterias[0].questoes[1]', 'ce-candidata-06')",
         "baterias[0].questoes[1]: a questão \"ce-candidata-06\" está \"candidata\": a bateria só "
         "leva questões validadas"},
        {"json_set(?1, '$.baterias[0].questoes[0]', 'nao-existe')",
         "baterias[0].questoes[0]: a questão \"nao-existe\" não existe (nem neste arquivo nem no "
         "banco); a bateria só leva questões que existem"},
        {"json_set(?1, '$.simulados[0].questoes[4]', 'ce-candidata-06')",
         "simulados[0].questoes[4]: a questão \"ce-candidata-06\" está \"candidata\": o simulado "
         "só "
         "leva questões validadas"},
        {"json_set(?1, '$.simulados[0].duracao_min', 5)",
         "simulados[0].duracao_min: 5 está fora da faixa (10 a 600)"},
        {"json_set(?1, '$.simulados[0].prevista_em', '2026-02-30')",
         "simulados[0].prevista_em: \"2026-02-30\" não é uma data válida (use AAAA-MM-DD)"},
        {"json_set(?1, '$.apagar', json('{\"baterias\":[\"bateria-lp-crase-concordancia\"]}'))",
         "apagar.baterias[0]: \"bateria-lp-crase-concordancia\" também está no arquivo: ou se "
         "grava, "
         "ou se apaga"},
        {"json_set(?1, '$.apagar', json('{\"questoes\":[]}'))",
         "apagar.questoes: a lista está vazia"},
        {"json_set(?1, '$.lote.escrito_em', '2026-11-21 08:00:00')",
         "lote.escrito_em: \"2026-11-21 08:00:00\" vem depois da importação (2026-11-20 08:00:00): "
         "escrito_em é quando você leu o banco para escrever o arquivo"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 file = test_edit(arena, json, cases[i].edit);
        test_refused(db, arena, file, NOW, cases[i].expected);
    }
    // Arquivos que nem são JSON, ou não são deste formato.
    Str8 error = {};
    Db_QuestionImportStats stats = {};
    CHECK(!db_import_questoes(db, arena, S8("{"), S8(NOW), &stats, &error));
    CHECK_CONTAINS(error, "JSON inválido");
    CHECK(!db_import_questoes(db, arena, json, S8("ontem"), &stats, &error));
    CHECK_CONTAINS(error, "o instante da importação \"ontem\" não é uma data e hora");
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM questao"), S8("0"));

    // O simulado respeita o edital: matéria com menos questões previstas que as do simulado, e
    // matéria sem questões no edital.
    CHECK_STR8(test_exec(db, arena, "UPDATE item SET questoes = 1 WHERE chave = '" CE "'"), S8(""));
    test_refused(db, arena, json, NOW,
                 "simulados[0].questoes[3]: o simulado passa do que o edital prevê em \"" CE
                 "\": 2 questões (o edital tem 1)");
    CHECK_STR8(
        test_exec(db, arena,
                  "UPDATE item SET questoes = NULL, valor_centesimos = NULL WHERE chave = '" CE
                  "'"),
        S8(""));
    test_refused(db, arena, json, NOW,
                 "simulados[0].questoes[3]: a matéria \"" CE "\" não tem questões no edital "
                 "(item.questoes): o simulado só leva questões de matérias com número de questões "
                 "e valor");
    CHECK_STR8(test_exec(db, arena,
                         "UPDATE item SET questoes = 15, valor_centesimos = 30 WHERE chave = '" CE
                         "'"),
               S8(""));
    // Sem cargo ativo, o arquivo é do cargo das chaves que cita (brain/API/banco-de-dados.md, "O
    // cargo e o escopo"): as regras da prova vêm do edital dele, e tudo grava nele.
    CHECK_STR8(test_exec(db, arena, "DELETE FROM configuracao WHERE chave = 'cargo_ativo'"),
               S8(""));
    CHECK(db_import_questoes(db, arena, json, S8(NOW), &stats, &error));
    CHECK_STR8(error, S8(""));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT (SELECT group_concat(DISTINCT cargo) FROM simulado_todos), "
                         "(SELECT group_concat(DISTINCT cargo) FROM bateria_todos), "
                         "(SELECT count(*) FROM v_escopo)"),
               S8(C "|" C "|0"));
    db_close(db);
    arena_destroy(arena);
}

// Baterias e simulados que citam questões que já estão no banco (o uso comum: as questões num
// arquivo, as baterias e os simulados em outros). A validação procura no banco só as questões que
// as baterias e os simulados do arquivo citam (db_importar_questoes.sql, final_questao).
TEST(test_questions_from_db)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_questoes_data);
    CHECK_STR8(test_import(db, arena, json, NOW), S8("6 0 0 0 1 1 1"));
    // Só as baterias, e depois só os simulados: as questões que eles citam vêm todas do banco.
    Str8 batteries =
        test_edit(arena, json, "json_remove(?1, '$.textos_base', '$.questoes', '$.simulados')");
    CHECK_STR8(test_import(db, arena, batteries, NOW), S8("0 0 0 0 0 0 0"));
    Str8 simulados =
        test_edit(arena, json, "json_remove(?1, '$.textos_base', '$.questoes', '$.baterias')");
    CHECK_STR8(test_import(db, arena, simulados, NOW), S8("0 0 0 0 0 0 0"));
    // A do banco que não está validada não entra; a que não existe em lugar nenhum, também não.
    test_refused(db, arena,
                 test_edit(arena, batteries,
                           "json_set(?1, '$.baterias[0].questoes[1]', "
                           "'ce-candidata-06')"),
                 NOW,
                 "baterias[0].questoes[1]: a questão \"ce-candidata-06\" está \"candidata\": a "
                 "bateria só leva questões validadas");
    test_refused(db, arena,
                 test_edit(arena, simulados,
                           "json_set(?1, '$.simulados[0].questoes[4]', "
                           "'ce-candidata-06')"),
                 NOW,
                 "simulados[0].questoes[4]: a questão \"ce-candidata-06\" está \"candidata\": o "
                 "simulado só leva questões validadas");
    test_refused(
        db, arena,
        test_edit(arena, batteries, "json_set(?1, '$.baterias[0].questoes[0]', 'nao-existe')"), NOW,
        "baterias[0].questoes[0]: a questão \"nao-existe\" não existe (nem neste arquivo "
        "nem no banco); a bateria só leva questões que existem");
    db_close(db);
    arena_destroy(arena);
}

// A falha `i` do relatório da última chamada: caminho e código.
static void test_report_failure_at(Db *db, u32 i, const char *path, const char *code)
{
    Db_ImportReport report = db_last_import_report(db);
    CHECK(i < report.failure_count);
    if (i < report.failure_count) {
        CHECK_STR8(report.failures[i].path, str8_cstr(path));
        CHECK_STR8(report.failures[i].code, str8_cstr(code));
    }
}

// O relatório das questões: as falhas da forma saem todas de uma vez, na ordem do arquivo
// (textos-base, questões, baterias, simulados, apagar); as que dependem do banco, também; e,
// aceito, o resultado de cada texto-base, questão, bateria e simulado e do que "apagar" pede, com
// as contagens do resumo iguais às do relatório.
TEST(test_import_report_questoes)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_questoes_data);
    Str8 error = {};
    Db_QuestionImportStats stats = {};

    // A forma: três falhas, em lugares diferentes. A bateria vem depois das questões.
    Str8 form = test_edit(arena, json,
                          "json_set(json_remove(?1, '$.baterias[0].titulo'), "
                          "'$.questoes[2].estado', 'pronta', '$.questoes[0].enunciado', '')");
    CHECK(!db_import_questoes(db, arena, form, S8(NOW), &stats, &error));
    test_report_refused(db, error);
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 3);
    test_report_failure_at(db, 0, "questoes[0].enunciado", "vazio");
    test_report_failure_at(db, 1, "questoes[2].estado", "valor");
    test_report_failure_at(db, 2, "baterias[0].titulo", "ausente");

    // Contra o banco: um texto-base que não existe, uma bateria e um simulado com a questão errada.
    Str8 refs = test_edit(arena, json,
                          "json_set(?1, '$.simulados[0].questoes[4]', 'ce-candidata-06', "
                          "'$.baterias[0].questoes[0]', 'nao-existe', "
                          "'$.questoes[1].texto_base', 'tb-nao-existe')");
    CHECK(!db_import_questoes(db, arena, refs, S8(NOW), &stats, &error));
    test_report_refused(db, error);
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 3);
    test_report_failure_at(db, 0, "questoes[1].texto_base", "referencia");
    test_report_failure_at(db, 1, "baterias[0].questoes[0]", "referencia");
    test_report_failure_at(db, 2, "simulados[0].questoes[4]", "regra");

    // Aceito: o texto-base, as seis questões, a bateria e o simulado, novos, nessa ordem.
    CHECK(db_import_questoes(db, arena, json, S8(NOW), &stats, &error));
    Db_ImportReport report = db_last_import_report(db);
    CHECK_EQ_INT(report.failure_count, 0);
    CHECK_EQ_INT(report.object_count, 9);
    if (report.object_count == 9) {
        CHECK_STR8(report.objects[0].kind, S8("texto_base"));
        CHECK_STR8(report.objects[0].key, S8("tb-comunicado-recesso"));
        CHECK_STR8(report.objects[1].key, S8("lp-crase-01"));
        CHECK_STR8(report.objects[7].kind, S8("bateria"));
        CHECK_STR8(report.objects[8].kind, S8("simulado"));
    }
    CHECK_EQ_INT(test_report_count(db, "questao", "novo"), stats.new_count);
    CHECK_EQ_INT(test_report_count(db, "questao", nullptr), 6);

    // De novo: tudo igual; uma questão com outro estado (sem versão nova) conta como alterada.
    CHECK(db_import_questoes(db, arena, json, S8("2026-11-20 08:05:00"), &stats, &error));
    CHECK_EQ_INT(test_report_count(db, "questao", "igual"), 6);
    CHECK_STR8(test_report_outcome(db, "bateria", "bateria-lp-crase-concordancia"), S8("igual"));
    Str8 meta = test_edit(arena, json,
                          "json_set(?1, '$.lote.escrito_em', '2026-11-20 08:05:00', "
                          "'$.questoes[5].validacao', 'Conferida de novo.')");
    CHECK(db_import_questoes(db, arena, meta, S8("2026-11-20 08:06:00"), &stats, &error));
    CHECK_STR8(test_report_outcome(db, "questao", "ce-candidata-06"), S8("alterado"));
    CHECK_EQ_INT(test_report_count(db, "questao", "alterado"), stats.changed_count);

    // Apagar: uma questão viva (apagada) e uma que não existe (ausente: nada muda), no fim.
    Str8 erase = test_json(arena, "{'formato':'concurseiro-questoes','versao':1,"
                                  "'lote':{'chave':'apaga','autor':'claude',"
                                  "'escrito_em':'2026-11-20 08:20:00'},"
                                  "'apagar':{'questoes':['ce-candidata-06','nao-existe']}}");
    CHECK(db_import_questoes(db, arena, erase, S8("2026-11-20 08:30:00"), &stats, &error));
    report = db_last_import_report(db);
    CHECK_EQ_INT(report.object_count, 2);
    CHECK_STR8(test_report_outcome(db, "questao", "ce-candidata-06"), S8("apagado"));
    CHECK_STR8(test_report_outcome(db, "questao", "nao-existe"), S8("ausente"));
    CHECK_EQ_INT(stats.deleted_count, 1);

    // As observações: novas, depois iguais.
    Str8 obs = TEST_EMBED(test_observacoes_data);
    Db_ObservationImportStats obs_stats = {};
    CHECK(db_import_observacoes(db, arena, obs, S8(NOW), &obs_stats, &error));
    CHECK_EQ_INT(test_report_count(db, "observacao", "novo"), 2);
    CHECK_STR8(test_report_outcome(db, "observacao", "obs-amostra-lp"), S8("novo"));
    CHECK(db_import_observacoes(db, arena, obs, S8("2026-11-20 08:10:00"), &obs_stats, &error));
    CHECK_EQ_INT(test_report_count(db, "observacao", "igual"), 2);
    CHECK_EQ_INT(obs_stats.same_count, 2);
    db_close(db);
    arena_destroy(arena);
}

// Versões, guardas e a lápide.
TEST(test_versions)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_questoes_data);
    // O estado muda sem versão nova (a questão candidata vira validada).
    Str8 validate =
        test_edit(arena, json,
                  "json_set(?1, '$.lote.escrito_em', '2026-11-20 08:30:00', "
                  "'$.questoes[5].estado', 'validada', '$.questoes[5].validacao', "
                  "'Conferida pelo autor.', '$.questoes[5].validada_em', '2026-11-20')");
    CHECK_STR8(test_import(db, arena, validate, "2026-11-20 09:00:00"), S8("0 1 5 0 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT versao, estado, validacao, alterado_em, "
                         "(SELECT count(*) FROM questao_versao WHERE questao = 'ce-candidata-06') "
                         "FROM questao WHERE chave = 'ce-candidata-06'"),
               S8("1|validada|Conferida pelo autor.|2026-11-20 09:00:00|1"));
    // O conteúdo muda (enunciado): versão 2, e a 1 fica no histórico com o conteúdo antigo.
    Str8 v2 =
        test_edit(arena, validate,
                  "json_set(?1, '$.lote.escrito_em', '2026-11-20 09:30:00', "
                  "'$.questoes[2].enunciado', 'Seis servidores digitalizam quantos processos, "
                  "se quatro digitalizam 120 em um dia?')");
    CHECK_STR8(test_import(db, arena, v2, "2026-11-20 10:00:00"), S8("0 1 5 0 0 0 0"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT q.versao, (SELECT count(*) FROM questao_versao WHERE questao = q.chave), "
                  "(SELECT json_extract(conteudo, '$.enunciado') GLOB 'Quatro*' FROM "
                  "questao_versao WHERE questao = q.chave AND versao = 1) FROM questao AS q "
                  "WHERE chave = 'rl-regra-de-tres-03'"),
        S8("2|2|1"));
    // Arquivo velho: escrito antes da mudança das 10:00, não muda a questão.
    test_refused(
        db, arena,
        test_edit(arena, v2,
                  "json_set(?1, '$.lote.escrito_em', '2026-11-20 09:30:00', "
                  "'$.questoes[2].dificuldade', 'media')"),
        "2026-11-20 10:30:00",
        "questoes[2]: a questão \"rl-regra-de-tres-03\" mudou depois que este arquivo foi "
        "escrito (2026-11-20 09:30:00): claude importou \"questoes-exemplo-2026-11-20\" em "
        "2026-11-20 10:00:00; leia a questão de novo (v_questao) e refaça o arquivo");
    // ...mas o igual passa.
    CHECK_STR8(test_import(db, arena, v2, "2026-11-20 10:30:00"), S8("0 0 6 0 0 0 0"));
    // Nem apaga a questão que mudou depois (o simulado que a cita sai no mesmo arquivo).
    test_refused(db, arena,
                 test_json(arena, "{'formato':'concurseiro-questoes','versao':1,'lote':{'chave':"
                                  "'apagar-velho','autor':'codex','escrito_em':"
                                  "'2026-11-20 09:30:00'},'apagar':{'questoes':"
                                  "['rl-regra-de-tres-03'],'simulados':['simulado-curto']}}"),
                 "2026-11-20 10:30:00",
                 "apagar.questoes[0]: a questão \"rl-regra-de-tres-03\" mudou depois que este "
                 "arquivo foi escrito (2026-11-20 09:30:00): claude importou "
                 "\"questoes-exemplo-2026-11-20\" em 2026-11-20 10:00:00; leia a questão de novo "
                 "(v_questao) e refaça o arquivo");

    // Questão com tentativas: mudar o gabarito pede o motivo; a tentativa antiga guarda a versão 1.
    Db_Attempt old = test_answer(db, arena, "lp-crase-01", "C", 30, "bateria-lp-crase-concordancia",
                                 "2026-11-20 11:00:00");
    CHECK(old.correct && old.version == 1 && old.number == 1);
    Str8 regab = test_edit(arena, v2,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-20 11:30:00', "
                           "'$.questoes[0].gabarito', 'B')");
    test_refused(
        db, arena, regab, "2026-11-20 12:00:00",
        "questoes[0].motivo_versao: a questão \"lp-crase-01\" tem 1 tentativa e o gabarito "
        "mudou (era \"C\"): explique em motivo_versao por que (a versão antiga fica no "
        "histórico e as tentativas dela mantêm a correção que valeu)");
    Str8 regab2 = test_edit(arena, regab,
                            "json_set(?1, '$.questoes[0].motivo_versao', 'Gabarito corrigido: a "
                            "alternativa B é a que respeita a norma.')");
    CHECK_STR8(test_import(db, arena, regab2, "2026-11-20 12:00:00"), S8("0 1 5 0 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT q.versao, q.gabarito, (SELECT group_concat(gabarito || ':' || "
                         "coalesce(motivo, '-'), ' ' ORDER BY versao) FROM questao_versao "
                         "WHERE questao = q.chave) FROM questao AS q WHERE chave = 'lp-crase-01'"),
               S8("2|B|C:- B:Gabarito corrigido: a alternativa B é a que respeita a norma."));
    // A tentativa nova pega a versão 2; a antiga continua certa, na versão 1.
    Db_Attempt fresh = test_answer(db, arena, "lp-crase-01", "C", 25, "", "2026-11-20 12:30:00");
    CHECK(!fresh.correct && fresh.version == 2 && fresh.number == 2);
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT group_concat(numero || ':' || versao || ':' || certa, ' ' ORDER BY "
                  "numero) FROM tentativa"),
        S8("1:1:1 2:2:0"));

    // O texto-base de uma questão respondida não muda.
    test_answer(db, arena, "lp-concordancia-02", "certo", 20, "", "2026-11-20 12:40:00");
    test_refused(db, arena,
                 test_edit(arena, regab2,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-20 12:50:00', "
                           "'$.textos_base[0].markdown', 'Outro texto.')"),
                 "2026-11-20 13:00:00",
                 "textos_base[0].markdown: o texto-base \"tb-comunicado-recesso\" é citado por "
                 "questões com tentativas (lp-concordancia-02) e não muda; crie outro texto-base "
                 "com outra chave");
    // O conjunto de uma bateria com tentativas não muda; o título muda.
    test_refused(db, arena,
                 test_edit(arena, regab2,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-20 12:50:00', "
                           "'$.baterias[0].questoes', json('[\"lp-crase-01\"]'))"),
                 "2026-11-20 13:00:00",
                 "baterias[0].questoes: a bateria \"bateria-lp-crase-concordancia\" já tem "
                 "tentativas e as questões dela não mudam; crie outra bateria com outra chave");
    CHECK_STR8(test_import(db, arena,
                           test_edit(arena, regab2,
                                     "json_set(?1, '$.lote.escrito_em', '2026-11-20 12:50:00', "
                                     "'$.baterias[0].titulo', 'Crase e concordância, de novo')"),
                           "2026-11-20 13:00:00"),
               S8("0 0 6 0 0 1 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT titulo FROM bateria"),
               S8("Crase e concordância, de novo"));
    // Arquivo velho: a bateria mudou depois que ele foi escrito.
    test_refused(db, arena,
                 test_edit(arena, regab2,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-20 12:55:00', "
                           "'$.baterias[0].titulo', 'Crase, outra vez')"),
                 "2026-11-20 13:05:00",
                 "baterias[0]: a bateria \"bateria-lp-crase-concordancia\" mudou depois que este "
                 "arquivo foi escrito (2026-11-20 12:55:00): claude importou "
                 "\"questoes-exemplo-2026-11-20\" em 2026-11-20 13:00:00; leia a bateria de novo "
                 "(v_bateria) e refaça o arquivo");

    // Apagar: a questão que está numa bateria não sai; a bateria e o simulado saem junto.
    Str8 erase_q =
        test_json(arena, "{'formato':'concurseiro-questoes','versao':1,'lote':{'chave':"
                         "'apagar-teste','autor':'codex','escrito_em':"
                         "'2026-11-20 13:00:00'},'apagar':{'questoes':['lp-crase-01']}}");
    test_refused(db, arena, erase_q, "2026-11-20 13:10:00",
                 "apagar.questoes[0]: a questão \"lp-crase-01\" está na bateria "
                 "\"bateria-lp-crase-concordancia\": tire-a de lá (ou apague a bateria no mesmo "
                 "arquivo)");
    Str8 erase_all =
        test_json(arena, "{'formato':'concurseiro-questoes','versao':1,'lote':{'chave':"
                         "'apagar-teste','autor':'codex','escrito_em':'2026-11-20 13:00:00'},"
                         "'apagar':{'questoes':['lp-crase-01','nunca-existiu'],"
                         "'baterias':['bateria-lp-crase-concordancia'],"
                         "'simulados':['simulado-curto']}}");
    // O simulado cita a questão: a bateria e o simulado saem no mesmo arquivo.
    CHECK_STR8(test_import(db, arena, erase_all, "2026-11-20 13:10:00"), S8("0 0 0 3 0 0 0"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT (SELECT count(*) FROM v_questao), (SELECT count(*) FROM v_bateria), "
                  "(SELECT count(*) FROM v_simulado), (SELECT count(*) FROM tentativa), "
                  "(SELECT count(*) FROM questao_versao WHERE questao = 'lp-crase-01'), "
                  "(SELECT count(*) FROM alternativa WHERE questao = 'lp-crase-01')"),
        S8("5|0|0|3|2|5"));
    CHECK_STR8(test_import(db, arena, erase_all, "2026-11-20 13:20:00"), S8("0 0 0 0 0 0 0"));
    // O arquivo escrito antes da exclusão não traz a questão de volta.
    test_refused(
        db, arena,
        test_edit(arena, regab2, "json_set(?1, '$.lote.escrito_em', '2026-11-20 12:55:00')"),
        "2026-11-20 13:30:00",
        "questoes[0]: a questão \"lp-crase-01\" foi excluída depois que este arquivo foi "
        "escrito (2026-11-20 12:55:00): codex a apagou com \"apagar-teste\" em 2026-11-20 "
        "13:10:00; tire-a do arquivo, ou leia o banco de novo (v_questao) se ela deve "
        "voltar");
    // Escrito depois, traz de volta (versão 3, continuando a numeração), com a bateria e o
    // simulado.
    Str8 back = test_edit(arena, regab2,
                          "json_set(?1, '$.lote.escrito_em', '2026-11-20 13:25:00', "
                          "'$.questoes[0].motivo_versao', 'Voltou.')");
    CHECK_STR8(test_import(db, arena, back, "2026-11-20 13:30:00"), S8("1 0 5 0 0 1 1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT versao, excluido_em IS NULL, alterado_em, "
                         "(SELECT count(*) FROM questao_versao WHERE questao = 'lp-crase-01'), "
                         "(SELECT count(*) FROM v_bateria), (SELECT count(*) FROM v_simulado) "
                         "FROM questao WHERE chave = 'lp-crase-01'"),
               S8("3|1|2026-11-20 13:30:00|3|1|1"));
    // A bateria também: o arquivo velho não apaga a que mudou depois, nem traz de volta a que foi
    // apagada depois.
    Str8 erase_b =
        test_json(arena, "{'formato':'concurseiro-questoes','versao':1,'lote':{'chave':"
                         "'apagar-bateria','autor':'codex','escrito_em':'2026-11-20 13:20:00'},"
                         "'apagar':{'baterias':['bateria-lp-crase-concordancia']}}");
    test_refused(db, arena, erase_b, "2026-11-20 13:40:00",
                 "apagar.baterias[0]: a bateria \"bateria-lp-crase-concordancia\" mudou depois "
                 "que este arquivo foi escrito (2026-11-20 13:20:00): claude importou "
                 "\"questoes-exemplo-2026-11-20\" em 2026-11-20 13:30:00; leia a bateria de novo "
                 "(v_bateria) e refaça o arquivo");
    CHECK_STR8(test_import(db, arena,
                           test_edit(arena, erase_b,
                                     "json_set(?1, '$.lote.escrito_em', '2026-11-20 13:35:00')"),
                           "2026-11-20 13:40:00"),
               S8("0 0 0 1 0 0 0"));
    test_refused(db, arena,
                 test_edit(arena, back, "json_set(?1, '$.lote.escrito_em', '2026-11-20 13:32:00')"),
                 "2026-11-20 13:50:00",
                 "baterias[0]: a bateria \"bateria-lp-crase-concordancia\" foi excluída depois "
                 "que este arquivo foi escrito (2026-11-20 13:32:00): codex a apagou com "
                 "\"apagar-bateria\" em 2026-11-20 13:40:00; tire-a do arquivo, ou leia o banco "
                 "de novo (v_bateria) se ela deve voltar");
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

// Um simulado que já tem sessão não muda de questões nem de duração.
TEST(test_simulado_frozen)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_SimuladoSession session = {};
    Str8 error = {};
    CHECK(db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &session,
                            &error));
    Str8 json = TEST_EMBED(test_questoes_data);
    test_refused(db, arena,
                 test_edit(arena, json,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-21 08:00:00', "
                           "'$.simulados[0].duracao_min', 90)"),
                 "2026-11-22 09:30:00",
                 "simulados[0].questoes: o simulado \"simulado-curto\" já tem sessões e as "
                 "questões e a duração dele não mudam; crie outro simulado com outra chave");
    CHECK_STR8(test_import(db, arena,
                           test_edit(arena, json,
                                     "json_set(?1, '$.lote.escrito_em', '2026-11-21 08:00:00', "
                                     "'$.simulados[0].titulo', 'Simulado 1')"),
                           "2026-11-22 09:30:00"),
               S8("0 0 6 0 0 0 1"));
    db_close(db);
    arena_destroy(arena);
}

// O simulado apagado e recriado com a mesma chave continua com as sessões dele: as questões e a
// duração não mudam (antes, a proteção só olhava o "alterado", e a recriação passava, com a sessão
// mostrando questões que não eram as da prova feita). O mesmo para a bateria com tentativas.
TEST(test_simulado_recreated_frozen)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_SimuladoSession session = {};
    Str8 error = {};
    CHECK(db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &session,
                            &error));
    Str8 json = TEST_EMBED(test_questoes_data);
    Str8 removed = test_edit(arena, json,
                             "json_set(json_remove(?1, '$.simulados'), '$.apagar', "
                             "json('{\"simulados\":[\"simulado-curto\"]}'), "
                             "'$.lote.escrito_em', '2026-11-22 09:40:00')");
    Str8 counts = test_import(db, arena, removed, "2026-11-22 09:45:00");
    CHECK(!str8_starts_with(counts, S8("falhou")));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT excluido_em IS NOT NULL FROM simulado "
                         "WHERE chave = 'simulado-curto'"),
               S8("1"));
    test_refused(db, arena,
                 test_edit(arena, json,
                           "json_set(?1, '$.lote.escrito_em', '2026-11-22 09:50:00', "
                           "'$.simulados[0].duracao_min', 90)"),
                 "2026-11-22 09:55:00",
                 "simulados[0].questoes: o simulado \"simulado-curto\" já tem sessões e as "
                 "questões e a duração dele não mudam; crie outro simulado com outra chave");
    db_close(db);
    arena_destroy(arena);
}

// Mudar só o título de um simulado com sessões não mexe nos pesos das questões dele, mesmo com o
// edital valendo outra coisa agora: a prova feita é a de antes (antes, a reimportação refazia as
// questões com o valor do edital atual).
TEST(test_simulado_weights_frozen)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_SimuladoSession session = {};
    Str8 error = {};
    CHECK(db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &session,
                            &error));
    const char *weights = "SELECT group_concat(valor_centesimos, ',' ORDER BY ordem) "
                          "FROM simulado_questao WHERE simulado = 'simulado-curto'";
    Str8 before = test_rows(db, arena, weights);
    CHECK(before.len > 0);
    // O edital passa a valer o dobro em todas as matérias.
    CHECK(sqlite3_exec(db->conn,
                       "UPDATE item SET valor_centesimos = valor_centesimos * 2 "
                       "WHERE pai IS NULL AND valor_centesimos IS NOT NULL",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    Str8 json = TEST_EMBED(test_questoes_data);
    Str8 counts = test_import(db, arena,
                              test_edit(arena, json,
                                        "json_set(?1, '$.lote.escrito_em', '2026-11-22 09:40:00', "
                                        "'$.simulados[0].titulo', 'Simulado 1, novo título')"),
                              "2026-11-22 09:45:00");
    CHECK(!str8_starts_with(counts, S8("falhou")));
    CHECK_STR8(test_rows(db, arena, "SELECT titulo FROM simulado WHERE chave = 'simulado-curto'"),
               S8("Simulado 1, novo título"));
    CHECK_STR8(test_rows(db, arena, weights), before);
    db_close(db);
    arena_destroy(arena);
}

// ---- Imagens ------------------------------------------------------------------------------------

// Uma imagem "lida": a plataforma confere a decodificação; o banco, a assinatura e os nomes.
static Db_NoteFile test_png(Arena *arena, const char *path, u8 last)
{
    u8 *bytes = PUSH_ARRAY(arena, u8, 16);
    static const u8 signature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    memcpy(bytes, signature, 8);
    bytes[15] = last;
    return (Db_NoteFile) {.path = str8_cstr(path),
                          .image = true,
                          .bytes = str8(bytes, 16),
                          .type = S8("png"),
                          .width = 40,
                          .height = 30};
}

// As imagens das questões e dos textos-base (migração 17): o markdown mostra só as que vieram, e
// cada uma aparece; a questão que troca a imagem ganha versão nova; a tela as recebe com a questão.
TEST(test_question_images)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = test_edit(arena, TEST_EMBED(test_questoes_data),
                          "json_set(json_set(json_set(?1, '$.questoes[0].enunciado', "
                          "'Observe a figura.\n\n![Figura 1](fig.png)'), '$.questoes[0].imagens', "
                          "json('[{\"nome\": \"fig.png\", \"arquivo\": \"img/fig.png\"}]')), "
                          "'$.textos_base[0].markdown', 'O comunicado.\n\n![Aviso](aviso.png)', "
                          "'$.textos_base[0].imagens', "
                          "json('[{\"nome\": \"aviso.png\", \"arquivo\": \"img/aviso.png\"}]'))");
    Db_NoteFile files[2] = {test_png(arena, "img/fig.png", 1), test_png(arena, "img/aviso.png", 2)};
    Db_NoteFile *cited = nullptr;
    u32 cited_count = 0;
    Str8 error = {};
    CHECK(db_question_files(db, arena, json, &cited, &cited_count, &error));
    CHECK(cited_count == 2 && str8_equal(cited[0].path, S8("img/aviso.png")) &&
          str8_equal(cited[1].path, S8("img/fig.png")));
    Db_QuestionImportStats stats = {};
    CHECK(db_import_questoes_files(db, arena, json, files, 2, S8(NOW), &stats, &error));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT questao, nome, tipo, largura, altura, length(bytes) FROM "
                  "questao_imagem UNION ALL SELECT texto_base, nome, tipo, largura, altura, "
                  "length(bytes) FROM texto_base_imagem"),
        S8("lp-crase-01|fig.png|png|40|30|16\ntb-comunicado-recesso|aviso.png|png|40|30|16"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT v.versao, v.conteudo ->> '$.imagens' FROM questao_versao AS v "
                         "WHERE v.questao = 'lp-crase-01'"),
               S8("1|[\"fig.png\"]"));
    // O json de v_questao (o formato do arquivo, para ler, mudar e importar de volta) traz as
    // imagens, como o de v_nota: o arquivo com o nome dela.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT json -> '$.imagens' FROM v_questao WHERE chave = 'lp-crase-01'"),
               S8("[{\"nome\":\"fig.png\",\"arquivo\":\"fig.png\"}]"));
    // O mesmo arquivo de novo: igual. A imagem trocada (outros bytes): versão nova.
    CHECK(db_import_questoes_files(db, arena, json, files, 2, S8(NOW), &stats, &error));
    CHECK(stats.new_count == 0 && stats.changed_count == 0);
    files[1] = test_png(arena, "img/fig.png", 9);
    files[0] = test_png(arena, "img/aviso.png", 2);
    Db_NoteFile swapped[2] = {files[0], files[1]};
    Str8 later = test_edit(arena, json, "json_set(?1, '$.lote.escrito_em', '2026-11-20 08:30:00')");
    bool swapped_ok = db_import_questoes_files(db, arena, later, swapped, 2,
                                               S8("2026-11-20 09:00:00"), &stats, &error);
    CHECK(swapped_ok);
    if (!swapped_ok) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
    CHECK_EQ_INT(stats.changed_count, 1);
    CHECK_STR8(test_rows(db, arena, "SELECT versao FROM questao WHERE chave = 'lp-crase-01'"),
               S8("2"));
    // A bateria chega à tela com as imagens de cada questão e as do texto-base dela.
    Db_Battery battery = {};
    CHECK(db_load_battery(db, arena, S8("bateria-lp-crase-concordancia"), &battery, &error));
    if (battery.question_count == 2) {
        const Db_Question *crase = &battery.questions[0];
        const Db_Question *based = &battery.questions[1];
        CHECK(crase->image_count == 1 && crase->text_image_count == 0);
        CHECK(crase->image_count == 1 && str8_equal(crase->images[0].name, S8("fig.png")) &&
              crase->images[0].bytes.len == 16 && crase->images[0].bytes.data[15] == 9);
        CHECK(based->image_count == 0 && based->text_image_count == 1);
        CHECK(based->text_image_count == 1 &&
              str8_equal(based->text_images[0].name, S8("aviso.png")));
    }
    // As recusas (nada muda).
    struct {
        const char *edit;
        u32 file_count;
        const char *expected;
    } cases[] = {
        {"json_set(?1, '$.questoes[0].enunciado', 'Sem figura.')", 2,
         "questoes[0].imagens[0].nome: \"fig.png\" não aparece no enunciado nem na explicação "
         "(mostre-a com ![legenda](fig.png))"},
        {"json_set(?1, '$.questoes[0].enunciado', 'A figura.\n\n![Outra](outra.png)\n\n"
         "![Figura](fig.png)')",
         2,
         "questoes[0].enunciado: a imagem \"outra.png\" (linha 3) não veio em \"imagens\": a "
         "questão mostra só as imagens que vêm com ela"},
        // Nenhum arquivo lido: a falha da imagem do texto-base vem antes da da questão (a ordem do
        // arquivo); as duas estão no relatório.
        {"?1", 0,
         "textos_base[0].imagens[0].arquivo: \"img/aviso.png\": o arquivo não foi lido (quem "
         "importa lê os arquivos que o JSON cita)"},
        {"json_set(?1, '$.questoes[0].alternativas[0].texto', '![X](fig.png)')", 2,
         "questoes[0].alternativas[0].texto: a imagem \"fig.png\" (linha 1) está numa "
         "alternativa: as alternativas não mostram imagens (ponha-a no enunciado)"},
        {"json_set(?1, '$.questoes[0].imagens[0].nome', 'Fig.PNG')", 2,
         "questoes[0].imagens[0].nome: \"Fig.PNG\" não é um nome de imagem válido (use a-z, 0-9 "
         "e hífen, até 64, e .png, .jpg ou .jpeg no fim: \"grafico-1.png\")"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 file = test_edit(arena, json, cases[i].edit);
        CHECK(!db_import_questoes_files(db, arena, file, swapped, cases[i].file_count, S8(NOW),
                                        &stats, &error));
        CHECK_STR8(error, str8_cstr(cases[i].expected));
        test_report_refused(db, error);
        if (cases[i].file_count == 0) {
            CHECK_EQ_INT(db_last_import_report(db).failure_count, 2);
            CHECK_STR8(test_report_first_code(db), S8("arquivo_citado"));
        }
    }
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM questao_imagem"), S8("1"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Observações ------------------------------------------------------------------------------

TEST(test_observations)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_observacoes_data);
    Db_ObservationImportStats stats = {};
    Str8 error = {};
    CHECK(db_import_observacoes(db, arena, json, S8(NOW), &stats, &error));
    CHECK_STR8(stats.batch_key, S8("observacoes-exemplo-2026-11-20"));
    CHECK(stats.new_count == 2 && stats.same_count == 0);
    CHECK(db_import_observacoes(db, arena, json, S8("2026-11-20 08:10:00"), &stats, &error));
    CHECK(stats.new_count == 0 && stats.same_count == 2);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM observacao"), S8("2"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM ia_lote"), S8("1"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT chave, tipo, data, base, acao, dia, autor, lote FROM v_observacao "
                  "ORDER BY id"),
        S8("obs-amostra-lp|atencao|2026-11-19|2 questões respondidas e 0 simulados entregues|"
           "||claude|observacoes-exemplo-2026-11-20\n"
           "obs-bateria-lp|recomendacao|2026-11-19|2 questões respondidas|Bateria de crase "
           "no plano de sexta-feira|2026-11-20|claude|observacoes-exemplo-2026-11-20"));

    struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"json_remove(?1, '$.lote')", "lote: campo obrigatório ausente"},
        {"json_set(?1, '$.formato', 'concurseiro-questoes')",
         "formato: precisa ser \"concurseiro-observacoes\""},
        {"json_set(?1, '$.observacoes[0].tipo', 'elogio')",
         "observacoes[0].tipo: \"elogio\" não é um valor válido (use situacao, atencao, avanco, "
         "recomendacao, conclusao, outro)"},
        {"json_set(?1, '$.etapa', 'prova')",
         "etapa: \"prova\" não é um valor válido (use edital, planejamento, teoria, revisao, "
         "simulados, reta-final)"},
        {"json_set(?1, '$.observacoes[0].data', '2026-11-21')",
         "observacoes[0].data: \"2026-11-21\" vem depois da importação (2026-11-20): a observação "
         "é "
         "sobre o que já aconteceu"},
        {"json_set(?1, '$.observacoes[1].chave', 'obs-amostra-lp')",
         "observacoes[1].chave: \"obs-amostra-lp\" repete a chave de observacoes[0]"},
        {"json_remove(?1, '$.observacoes[0].base')",
         "observacoes[0].base: campo obrigatório ausente"},
        {"json_set(?1, '$.observacoes[1].dia', '2026-11-18')",
         "observacoes[1].dia: \"2026-11-18\" vem antes da data da observação (2026-11-19)"},
        {"json_set(?1, '$.observacoes[0].texto', 'Outro texto.')",
         "observacoes[0].chave: a observação \"obs-amostra-lp\" já existe com outro conteúdo; "
         "observação é registro do que o agente disse naquele dia: use outra chave para dizer "
         "outra "
         "coisa"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 file = test_edit(arena, json, cases[i].edit);
        CHECK(!db_import_observacoes(db, arena, file, S8(NOW), &stats, &error));
        CHECK_STR8(error, str8_cstr(cases[i].expected));
        test_report_refused(db, error);
        CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM observacao"), S8("2"));
    }
    // Um relatório novo com as seções novas e a etapa (migração 12): a etapa vai com o lote; o
    // mesmo relatório de novo não cria lote nem muda a etapa.
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM v_etapa"), S8("0"));
    Str8 report = test_edit(
        arena, json,
        "json_set(json_set(json_set(json_set(json_set(?1, '$.etapa', 'teoria'), "
        "'$.lote.chave', 'relatorio-2'), '$.observacoes[0].chave', 'obs-situacao'), "
        "'$.observacoes[0].tipo', 'situacao'), '$.observacoes[1]', json_object('chave', "
        "'obs-conclusao', 'tipo', 'conclusao', 'data', '2026-11-19', 'texto', 'Siga o plano.', "
        "'base', '2 questões'))");
    CHECK(db_import_observacoes(db, arena, report, S8(NOW), &stats, &error));
    CHECK(stats.new_count == 2);
    CHECK_STR8(test_rows(db, arena, "SELECT etapa, lote, escrito_em FROM v_etapa"),
               S8("teoria|relatorio-2|2026-11-19 18:10:00"));
    CHECK(db_import_observacoes(db, arena, report, S8(NOW), &stats, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM observacao_etapa"), S8("1"));
    CHECK_STR8(test_rows(db, arena, "SELECT tipo FROM observacao ORDER BY id"),
               S8("atencao\nrecomendacao\nsituacao\nconclusao"));
    // O desenho livre de cada caixa (migração 14): título, ícone, cor e largura opcionais; sem
    // eles, a largura inteira; o texto vai até 8000 caracteres.
    CHECK_STR8(test_rows(db, arena, "SELECT DISTINCT largura FROM v_observacao"), S8("inteira"));
    Str8 free = test_edit(
        arena, json,
        "json_set(json_set(json_set(json_set(json_set(json_set(?1, '$.lote.chave', "
        "'relatorio-3'), '$.observacoes[0].chave', 'obs-livre'), '$.observacoes[0].titulo', "
        "'Raio-x por matéria'), '$.observacoes[0].icone', 'table-list'), '$.observacoes[0].cor', "
        "'ciano'), '$.observacoes[0].largura', 'metade')");
    free = test_edit(arena, free,
                     "json_set(json_set(?1, '$.observacoes[1].chave', 'obs-longa'), "
                     "'$.observacoes[1].texto', printf('%.*c', 7000, 'x'))");
    CHECK(db_import_observacoes(db, arena, free, S8(NOW), &stats, &error));
    CHECK(stats.new_count == 2);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT chave, titulo, icone, cor, largura, length(texto) FROM "
                         "v_observacao WHERE lote = 'relatorio-3' ORDER BY id"),
               S8("obs-livre|Raio-x por matéria|table-list|ciano|metade|124\n"
                  "obs-longa||||inteira|7000"));
    CHECK(db_import_observacoes(db, arena, free, S8(NOW), &stats, &error));
    CHECK(stats.new_count == 0 && stats.same_count == 2);
    struct {
        const char *edit;
        const char *expected;
    } drawing[] = {
        {"json_set(?1, '$.observacoes[0].cor', 'rosa')",
         "observacoes[0].cor: \"rosa\" não é um valor válido (use verde, azul, violeta, ambar, "
         "laranja, ciano, vermelho, neutro)"},
        {"json_set(?1, '$.observacoes[0].largura', 'quarto')",
         "observacoes[0].largura: \"quarto\" não é um valor válido (use inteira, metade, terco, "
         "dois-tercos)"},
        {"json_set(?1, '$.observacoes[0].icone', 'Seta Para Cima')",
         "observacoes[0].icone: \"Seta Para Cima\" não é um nome de ícone (use o nome do índice: "
         "a-z, 0-9 e hífen, até 64 caracteres)"},
        {"json_set(?1, '$.observacoes[0].titulo', printf('%.*c', 121, 't'))",
         "observacoes[0].titulo: o texto tem 121 caracteres (máximo 120)"},
        {"json_set(?1, '$.observacoes[1].texto', printf('%.*c', 8001, 'x'))",
         "observacoes[1].texto: o texto tem 8001 caracteres (máximo 8000)"},
        {"json_set(?1, '$.observacoes[0].cor', 'azul')",
         "observacoes[0].chave: a observação \"obs-livre\" já existe com outro conteúdo; "
         "observação é registro do que o agente disse naquele dia: use outra chave para dizer "
         "outra coisa"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(drawing); i++) {
        CHECK(!db_import_observacoes(db, arena, test_edit(arena, free, drawing[i].edit), S8(NOW),
                                     &stats, &error));
        CHECK_STR8(error, str8_cstr(drawing[i].expected));
        test_report_refused(db, error);
    }
    db_close(db);
    arena_destroy(arena);
}

// ---- Tentativas e marcação --------------------------------------------------------------------

// A migração 46 (o diário mais leve): um banco na versão 45, com respostas de treino e de bateria,
// migra; v_mudanca dá, linha por linha, o mesmo que dava antes, e o diário guarda menos.
TEST(test_diario_leve)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "diario-leve");
    test_remove_db(arena, path);
    Str8 error = {};
    Db_Schema v45 = {.migrations = DB_MIGRATIONS, .count = 45};
    Db *db = db_open_schema(arena, path, &(Db_OpenOptions) {}, &v45, nullptr, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_questoes_data), NOW), S8("6 0 0 0 1 1 1"));
    test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 09:00:00");
    test_answer(db, arena, "lp-concordancia-02", "errado", 30, "", "2026-11-20 09:05:00");
    const char *dump = "SELECT group_concat(id || '|' || acao || '|' || coalesce(detalhe, ''), "
                       "char(10) ORDER BY id) FROM v_mudanca";
    const char *bytes = "SELECT sum(length(detalhe)) FROM mudanca WHERE acao = 'respondeu'";
    Str8 before = test_rows(db, arena, dump);
    Str8 stored_before = test_rows(db, arena, bytes);
    CHECK(str8_find(before, S8("\"certa\":1"), 0) < before.len);
    db_close(db);
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
        CHECK_STR8(test_rows(db, arena, dump), before);
        CHECK_STR8(test_rows(db, arena,
                             "SELECT group_concat(detalhe, ' ' ORDER BY id) FROM mudanca "
                             "WHERE acao = 'respondeu'"),
                   S8("{\"tentativa\":1} {\"tentativa\":2}"));
        i64 now_bytes = 0;
        CHECK(db_query_i64(db->conn, arena, bytes, "", &now_bytes, &error));
        CHECK(now_bytes * 3 < (i64) strtoll(str8_to_cstr(arena, stored_before), nullptr, 10));
        // Uma resposta nova depois da migração: o mesmo detalhe pela visão.
        test_answer(db, arena, "rl-regra-de-tres-03", "B", 90, "", "2026-11-21 10:00:00");
        CHECK_STR8(test_rows(db, arena,
                             "SELECT detalhe FROM v_mudanca WHERE acao = 'respondeu' ORDER BY id "
                             "DESC LIMIT 1"),
                   S8("{\"tentativa\":3,\"certa\":0,\"contexto\":\"treino\","
                      "\"bateria\":null,\"sessao\":null}"));
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// O disco que enche (ou falha) no meio de uma importação: nada dela fica, o banco continua íntegro
// e o erro diz o motivo; com o disco de volta, a mesma importação passa.
TEST(test_disk_failure)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "disco");
    test_remove_db(arena, path);
    vfs_falha_instalar();
    Str8 error = {};
    Db *db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        vfs_falha_remover();
        arena_destroy(arena);
        return;
    }
    CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
    static const struct {
        int code;
        const char *says;
    } failures[] = {{SQLITE_FULL, "o disco está cheio"},
                    {SQLITE_IOERR_WRITE, "erro de leitura ou escrita no disco"}};
    for (u32 i = 0; i < ARRAY_COUNT(failures); i++) {
        vfs_falha_armar(KB(8), failures[i].code);
        CHECK(!db_import_questoes(db, arena, TEST_EMBED(test_questoes_data), S8(NOW), nullptr,
                                  &error));
        vfs_falha_desarmar();
        CHECK(vfs_falha.refusals > 0);
        CHECK_CONTAINS(error, failures[i].says);
        CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM questao"), S8("0"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA quick_check"), S8("ok"));
    }
    CHECK(db_import_questoes(db, arena, TEST_EMBED(test_questoes_data), S8(NOW), nullptr, &error));
    CHECK(test_rows(db, arena, "SELECT count(*) FROM questao").len > 0);
    CHECK(!str8_equal(test_rows(db, arena, "SELECT count(*) FROM questao"), S8("0")));
    db_close(db);
    vfs_falha_remover();
    test_remove_db(arena, path);
    arena_destroy(arena);
}

TEST(test_attempts)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    i64 journal = test_journal_last(db, arena);
    Db_Attempt a = test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                               "2026-11-20 09:00:00");
    CHECK(a.id > 0 && a.correct && a.number == 1 && a.version == 1 && a.seconds == 40);
    CHECK_STR8(a.context, S8("treino"));
    CHECK_STR8(a.battery, S8("bateria-lp-crase-concordancia"));
    // Repetir é um evento novo, não sobrescreve: a primeira continua distinguível.
    Db_Attempt b = test_answer(db, arena, "lp-crase-01", "A", 25, "", "2026-11-20 09:30:00");
    CHECK(b.id > a.id && !b.correct && b.number == 2);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT id, numero, primeira, resposta, certa, bateria, dia, conta FROM "
                         "v_tentativa ORDER BY id"),
               S8("1|1|1|C|1|bateria-lp-crase-concordancia|2026-11-20|1\n2|2|0|A|0||2026-11-20|1"));

    // Dificuldade percebida: gravável depois, trocável, desfazível.
    CHECK(db_set_attempt_difficulty(db, arena, a.id, S8("dificil"), &(Str8) {}));
    CHECK_STR8(test_rows(db, arena, "SELECT dificuldade FROM tentativa WHERE id = 1"),
               S8("dificil"));
    CHECK(db_set_attempt_difficulty(db, arena, a.id, S8("facil"), &(Str8) {}));
    CHECK(db_set_attempt_difficulty(db, arena, a.id, S8(""), &(Str8) {}));
    CHECK_STR8(test_rows(db, arena, "SELECT dificuldade IS NULL FROM tentativa WHERE id = 1"),
               S8("1"));
    Str8 error = {};
    CHECK(!db_set_attempt_difficulty(db, arena, a.id, S8("x"), &error));
    CHECK_STR8(error, S8("erro ao gravar a dificuldade percebida: \"x\" não é uma dificuldade (use "
                         "facil, media ou dificil)"));
    CHECK(!db_set_attempt_difficulty(db, arena, 999, S8("media"), &error));
    CHECK_STR8(error, S8("erro ao gravar a dificuldade percebida: a tentativa 999 não existe"));

    // As recusas: nada é gravado.
    CHECK_STR8(test_answer_error(db, arena, "ce-candidata-06", "certo", 10, "", NOW),
               S8("erro ao gravar a resposta: a questão \"ce-candidata-06\" ainda é candidata, não "
                  "validada"));
    CHECK_STR8(test_answer_error(db, arena, "nao-existe", "A", 10, "", NOW),
               S8("erro ao gravar a resposta: a questão \"nao-existe\" não existe"));
    CHECK_STR8(test_answer_error(db, arena, "lp-crase-01", "F", 10, "", NOW),
               S8("erro ao gravar a resposta: \"F\" não é uma resposta desta questão (uma das "
                  "alternativas)"));
    CHECK_STR8(test_answer_error(db, arena, "lp-concordancia-02", "A", 10, "", NOW),
               S8("erro ao gravar a resposta: \"A\" não é uma resposta desta questão (certo ou "
                  "errado)"));
    CHECK_STR8(test_answer_error(db, arena, "lp-crase-01", "A", -1, "", NOW),
               S8("erro ao gravar a resposta: o tempo de -1 s está fora da faixa (0 a 86400)"));
    CHECK_STR8(test_answer_error(db, arena, "rl-regra-de-tres-03", "A", 10,
                                 "bateria-lp-crase-concordancia", NOW),
               S8("erro ao gravar a resposta: a questão não está na bateria "
                  "\"bateria-lp-crase-concordancia\" (ou ela não existe)"));
    CHECK_CONTAINS(test_answer_error(db, arena, "lp-crase-01", "A", 10, "", "ontem"),
                   "o instante da importação \"ontem\" não é uma data e hora");
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM tentativa"), S8("2"));
    // Suspensa ou anulada não se responde (e deixa de contar nas visões, com as tentativas
    // guardadas).
    CHECK_STR8(
        test_exec(db, arena,
                  "UPDATE questao SET estado = 'suspensa' WHERE chave = 'rl-regra-de-tres-03'"),
        S8(""));
    CHECK_STR8(test_answer_error(db, arena, "rl-regra-de-tres-03", "D", 10, "", NOW),
               S8("erro ao gravar a resposta: a questão \"rl-regra-de-tres-03\" está suspensa"));
    CHECK_STR8(
        test_exec(db, arena,
                  "UPDATE questao SET estado = 'anulada' WHERE chave = 'rl-regra-de-tres-03'"),
        S8(""));
    CHECK_STR8(test_answer_error(db, arena, "rl-regra-de-tres-03", "D", 10, "", NOW),
               S8("erro ao gravar a resposta: a questão \"rl-regra-de-tres-03\" foi anulada"));
    CHECK_STR8(
        test_exec(db, arena,
                  "UPDATE questao SET estado = 'validada' WHERE chave = 'rl-regra-de-tres-03'"),
        S8(""));

    // Marcar para revisão, com a data; desfazer passando a data antiga.
    CHECK(db_set_question_marked(db, arena, S8("lp-crase-01"), true, S8("2026-11-20 09:40:00"),
                                 &error));
    CHECK_STR8(test_rows(db, arena, "SELECT marcada_em FROM v_questao WHERE chave = 'lp-crase-01'"),
               S8("2026-11-20 09:40:00"));
    CHECK(db_set_question_marked(db, arena, S8("lp-crase-01"), false, S8(""), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM questao_marcada"), S8("0"));
    CHECK(db_set_question_marked(db, arena, S8("lp-crase-01"), true, S8("2026-11-20 09:40:00"),
                                 &error));
    CHECK(!db_set_question_marked(db, arena, S8("nao-existe"), true, S8(NOW), &error));
    CHECK_STR8(error,
               S8("erro ao marcar a questão para revisão: a questão \"nao-existe\" não existe "
                  "ou foi excluída"));
    // No diário, cada resposta, cada troca da dificuldade e cada marca, com o cargo da questão
    // (pela bateria ou pelo item principal); as recusas não entram.
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("dono|questao|lp-crase-01|respondeu\ndono|questao|lp-crase-01|respondeu\n"
                  "dono|questao|lp-crase-01|alterou\ndono|questao|lp-crase-01|alterou\n"
                  "dono|questao|lp-crase-01|alterou\ndono|questao|lp-crase-01|marcou\n"
                  "dono|questao|lp-crase-01|desmarcou\ndono|questao|lp-crase-01|marcou"));
    CHECK_STR8(test_rows(db, arena,
                         str8_to_cstr(arena, str8_fmt(arena,
                                                      "SELECT group_concat(DISTINCT cargo) FROM "
                                                      "mudanca WHERE id > %lld",
                                                      (long long) journal))),
               S8(C));
    // O diário guarda só o número da tentativa; a visão dos agentes monta o detalhe dela
    // (migração 46).
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT detalhe FROM v_mudanca WHERE acao = 'respondeu' ORDER BY id LIMIT 1"),
        S8("{\"tentativa\":1,\"certa\":1,\"contexto\":\"treino\","
           "\"bateria\":\"bateria-lp-crase-concordancia\",\"sessao\":null}"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT detalhe FROM mudanca WHERE acao = 'respondeu' ORDER BY id LIMIT 1"),
        S8("{\"tentativa\":1}"));
    CHECK_STR8(test_rows(db, arena, "SELECT chave, errada, marcada FROM v_questao_para_rever"),
               S8("lp-crase-01|1|1"));
    db_close(db);
    arena_destroy(arena);
}

// ---- A aba Questões, a bateria aberta e o fim ------------------------------------------------

// A dificuldade escolhida antes de responder e a versão vista vão na mesma transação da resposta:
// a de versão velha (um agente mudou a questão com a tela aberta) ou de dificuldade inválida é
// recusada sem gravar nada.
TEST(test_attempt_version)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_Attempt c = {};
    Db_AttemptNew in = {.question = S8("lp-crase-01"),
                        .version = 1,
                        .answer = S8("C"),
                        .seconds = 30,
                        .perceived = S8("media"),
                        .now = S8("2026-11-20 09:40:00")};
    CHECK(db_add_attempt(db, arena, &in, &c, &error));
    CHECK_STR8(c.perceived, S8("media"));
    CHECK_STR8(test_rows(db, arena, "SELECT versao, dificuldade FROM tentativa WHERE id = 1"),
               S8("1|media"));
    Str8 before = test_rows(db, arena, "SELECT count(*) FROM tentativa");
    in.version = 2;
    CHECK(!db_add_attempt(db, arena, &in, &c, &error));
    CHECK_STR8(error, S8("erro ao gravar a resposta: a questão mudou desde que foi aberta (era a "
                         "versão 2, agora é a 1); abra de novo para responder"));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA);
    in.version = 0;
    in.perceived = S8("x");
    CHECK(!db_add_attempt(db, arena, &in, &c, &error));
    CHECK_STR8(error, S8("erro ao gravar a resposta: \"x\" não é uma dificuldade (use facil, media "
                         "ou dificil)"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM tentativa"), before);
    db_close(db);
    arena_destroy(arena);
}

TEST(test_home_and_battery)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    // Sem cargo ativo: nada, sem erro.
    Db *empty = db_open(arena, S8(":memory:"), &error);
    CHECK(empty != nullptr);
    if (empty != nullptr) {
        Db_QuestionsHome home = {};
        CHECK(!db_load_questions_home(empty, arena, S8(TODAY), &home, &error));
        CHECK(error.len == 0 && home.materia_count == 0);
        Db_SimuladoList list = {};
        CHECK(!db_load_simulados(empty, arena, &list, &error) && error.len == 0);
        Db_ItemStudyList study = {};
        CHECK(!db_load_item_study(empty, arena, &study, &error) && error.len == 0);
        Db_Evolution evo = {};
        CHECK(!db_load_evolution(empty, arena, S8(TODAY), 28, &evo, &error) && error.len == 0);
        db_close(empty);
    }
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_QuestionsHome home = {};
    CHECK(db_load_questions_home(db, arena, S8(TODAY), &home, &error));
    CHECK_EQ_INT(home.today_count, 1);
    CHECK(home.stock_total == 5 && home.done == 0 && home.history_count == 0);
    CHECK(home.today_count == 1 && home.materia_count == 4);
    if (home.today_count != 1 || home.materia_count != 4) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    const Db_BatterySummary *bat = &home.today[0];
    CHECK_STR8(bat->key, S8("bateria-lp-crase-concordancia"));
    CHECK_STR8(bat->block_date, S8("2026-11-20"));
    CHECK_STR8(bat->block_key, S8("lp-crase-questoes"));
    CHECK(bat->planned_minutes == 30 && bat->total == 2 && bat->done == 0 &&
          bat->finished_at.len == 0);
    CHECK_STR8(bat->materia, S8(LP));
    CHECK(bat->origin_counts[2] == 2 && bat->origin_counts[0] == 0 && bat->banca.len == 0 &&
          bat->year_min == 0);
    CHECK_STR8(home.origins[0].key, S8("real"));
    CHECK_STR8(home.origins[2].name, S8("Gerada por IA"));
    // O acervo: as quatro matérias na ordem do edital, com os assuntos que têm questão.
    CHECK(home.materias[0].total == 2 && home.materias[0].topic_count == 1);
    CHECK_STR8(home.materias[0].topics[0].item, S8(LP "/concordancia-regencia-crase"));
    CHECK(home.materias[1].total == 0 && home.materias[1].topic_count == 0);
    CHECK(home.materias[2].total == 1 && home.materias[2].topic_count == 1);
    CHECK(home.materias[3].total == 2 && home.materias[3].topic_count == 2);
    CHECK_EQ_INT(home.materias[3].origin_counts[2], 2);
    // D9: uma questão ligada também a um assunto de outra matéria conta nos dois assuntos e uma vez
    // só em cada matéria.
    u32 topic0 = home.materias[3].topics[0].total;
    char link[512];
    snprintf(link, sizeof link, "INSERT INTO questao_item VALUES ('lp-crase-01', '%.*s', 1, 0)",
             (int) home.materias[3].topics[0].item.len,
             (const char *) home.materias[3].topics[0].item.data);
    CHECK_EQ_INT(test_exec(db, arena, link).len, 0);
    Db_QuestionsHome again = {};
    CHECK(db_load_questions_home(db, arena, S8(TODAY), &again, &error));
    CHECK_EQ_INT(again.materias[3].topics[0].total, topic0 + 1u);
    CHECK_EQ_INT(again.materias[3].total, home.materias[3].total + 1u);
    CHECK_EQ_INT(again.materias[0].total, 2); // a de origem continua sendo uma
    CHECK_EQ_INT(test_exec(db, arena,
                           "DELETE FROM questao_item WHERE questao = 'lp-crase-01' "
                           "AND NOT principal")
                     .len,
                 0);

    // A bateria aberta: as questões em ordem, o texto-base, as alternativas e a correção.
    Db_Battery battery = {};
    CHECK(db_load_battery(db, arena, S8("bateria-lp-crase-concordancia"), &battery, &error));
    CHECK_EQ_INT(battery.question_count, 2);
    if (battery.question_count == 2) {
        const Db_Question *q1 = &battery.questions[0];
        const Db_Question *q2 = &battery.questions[1];
        CHECK_STR8(q1->key, S8("lp-crase-01"));
        CHECK_STR8(q1->format, S8("multipla"));
        CHECK_STR8(q1->answer, S8("C"));
        CHECK(q1->alternative_count == 5 && q1->alternatives[2].explanation.len > 20);
        CHECK_STR8(q1->alternatives[2].letter, S8("C"));
        CHECK(q1->explanation.len > 50 && q1->text_key.len == 0 && !q1->answered);
        CHECK_STR8(q1->origin_name, S8("Gerada por IA"));
        CHECK(q1->banca.len == 0 && q1->year == 0 && q1->number == 0);
        CHECK_STR8(q1->difficulty_name, S8("Fácil"));
        CHECK_CONTAINS(q1->topic_label, "Crase");
        CHECK_STR8(q2->format, S8("certo_errado"));
        CHECK(q2->alternative_count == 0);
        CHECK_STR8(q2->text_key, S8("tb-comunicado-recesso"));
        CHECK_STR8(q2->text_title, S8("Comunicado interno sobre o recesso"));
        CHECK_CONTAINS(q2->text_markdown, "Comunicado nº 12/2026");
        CHECK_STR8(q2->answer, S8("certo"));
    }
    CHECK(!db_load_battery(db, arena, S8("nao-existe"), &battery, &error));
    CHECK_STR8(error,
               S8("erro ao ler a bateria: a bateria \"nao-existe\" não existe ou foi excluída"));
    CHECK(battery.question_count == 0);

    // Resolvendo: a primeira certa, a segunda errada (e um erro de percepção na bateria).
    Db_Attempt a1 = test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                                "2026-11-20 09:00:00");
    Db_Attempt a2 = test_answer(db, arena, "lp-concordancia-02", "errado", 80,
                                "bateria-lp-crase-concordancia", "2026-11-20 09:02:00");
    CHECK(a1.correct && !a2.correct);
    CHECK(db_set_attempt_difficulty(db, arena, a2.id, S8("media"), &error));
    CHECK(db_set_question_marked(db, arena, S8("lp-concordancia-02"), true,
                                 S8("2026-11-20 09:03:00"), &error));
    CHECK(db_load_battery(db, arena, S8("bateria-lp-crase-concordancia"), &battery, &error));
    CHECK(battery.question_count == 2 && battery.questions[0].answered &&
          battery.questions[1].answered);
    if (battery.question_count == 2) {
        CHECK_STR8(battery.questions[0].attempt.answer, S8("C"));
        CHECK(battery.questions[0].attempt.correct);
        CHECK_STR8(battery.questions[1].attempt.perceived, S8("media"));
        CHECK_STR8(battery.questions[1].marked_at, S8("2026-11-20 09:03:00"));
        CHECK_EQ_INT(battery.questions[1].attempt_count, 1);
    }
    CHECK(db_load_questions_home(db, arena, S8(TODAY), &home, &error));
    CHECK_EQ_INT(home.today_count, 1);
    if (home.today_count == 1) {
        bat = &home.today[0];
        CHECK(bat->done == 2 && bat->correct == 1 && bat->marked == 1 && bat->seconds == 120);
        CHECK_STR8(bat->started_at, S8("2026-11-20 09:00:00"));
        CHECK_STR8(bat->finished_at, S8("2026-11-20 09:02:00"));
    }
    CHECK(home.done == 2 && home.correct == 1 && home.wrong_to_review == 1 &&
          home.marked_count == 1);
    CHECK(home.materias[0].done == 2 && home.materias[0].correct == 1 &&
          home.materias[0].topics[0].done == 2);
    // Em outro dia, a bateria com tentativa vai para o histórico (nada duas vezes).
    CHECK(db_load_questions_home(db, arena, S8("2026-11-25"), &home, &error));
    CHECK(home.today_count == 0 && home.history_count == 1);
    if (home.history_count == 1) {
        CHECK_STR8(home.history[0].key, S8("bateria-lp-crase-concordancia"));
        CHECK_STR8(home.history[0].block_date, S8("2026-11-20"));
    }
    CHECK(!db_load_questions_home(db, arena, S8("hoje"), &home, &error));
    CHECK_CONTAINS(error, "\"hoje\" não é um dia (AAAA-MM-DD)");

    // O fim da bateria.
    Db_BatteryResult result = {};
    CHECK(db_load_battery_result(db, arena, S8("bateria-lp-crase-concordancia"), &result, &error));
    CHECK(result.answered == 2 && result.correct == 1 && result.wrong == 1 &&
          result.unanswered == 0);
    CHECK(result.marked == 1 && result.best_streak == 1 && result.seconds == 120 &&
          result.seconds_average == 60);
    CHECK(result.perceived_counts[1] == 1 && result.perceived_unset == 1);
    CHECK(result.topic_count == 2 && result.answer_count == 2);
    if (result.topic_count == 2 && result.answer_count == 2) {
        // Na ordem do edital (a concordância vem antes da crase), cada tópico com a sua questão.
        for (u32 i = 0; i < 2; i++) {
            bool crase = str8_equal(result.topics[i].item, S8(CRASE));
            CHECK(result.topics[i].total == 1 && result.topics[i].before_total == 0);
            CHECK_EQ_INT(result.topics[i].correct, crase ? 1 : 0);
        }
        CHECK(result.answers[1].answered && !result.answers[1].correct && result.answers[1].marked);
        CHECK_STR8(result.answers[1].answer, S8("errado"));
        CHECK_STR8(result.answers[1].key_answer, S8("certo"));
        CHECK_STR8(result.answers[1].perceived, S8("media"));
        CHECK(result.answers[0].excerpt.len > 20 && result.answers[0].excerpt.len <= 640u);
        CHECK_EQ_INT(result.answers[0].ordinal, 1);
    }
    // Uma bateria só começada: as faltantes como não respondidas.
    CHECK_STR8(test_exec(db, arena,
                         "INSERT INTO bateria_todos (chave, cargo, titulo, autor, lote, "
                         "criado_em, alterado_em) VALUES ('b2', (SELECT cargo FROM v_escopo), "
                         "'Outra', 'claude', 1, '2026-11-20 08:00:00', "
                         "'2026-11-20 08:00:00'); "
                         "INSERT INTO bateria_questao VALUES ('b2', 'rl-regra-de-tres-03', 1), "
                         "('b2', 'ce-principios-05', 2)"),
               S8(""));
    Db_Attempt c =
        test_answer(db, arena, "rl-regra-de-tres-03", "D", 50, "b2", "2026-11-20 10:00:00");
    CHECK(c.correct);
    CHECK(db_load_battery_result(db, arena, S8("b2"), &result, &error));
    CHECK(result.answered == 1 && result.unanswered == 1 && result.summary.finished_at.len == 0);
    CHECK(result.answer_count == 2 && !result.answers[1].answered &&
          result.answers[1].answer.len == 0);

    // As questões de um item (a lista do acervo): as duas de Língua Portuguesa, com a última
    // tentativa.
    Db_QuestionList list = {};
    CHECK(
        db_load_questions_of_item(db, arena, S8(LP "/concordancia-regencia-crase"), &list, &error));
    CHECK_EQ_INT(list.count, 2);
    if (list.count == 2) {
        for (u32 i = 0; i < 2; i++) {
            const Db_Question *q = &list.questions[i];
            bool crase = str8_equal(q->key, S8("lp-crase-01"));
            CHECK(crase || str8_equal(q->key, S8("lp-concordancia-02")));
            CHECK(q->answered && q->attempt.correct == crase);
            CHECK_EQ_INT(q->alternative_count, crase ? 5 : 0);
        }
    }
    CHECK(db_load_questions_of_item(db, arena, S8(CE), &list, &error));
    CHECK_EQ_INT(list.count, 2); // a candidata fica fora do acervo
    db_close(db);
    arena_destroy(arena);
}

// ---- Simulado ---------------------------------------------------------------------------------

TEST(test_simulado)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_SimuladoList list = {};
    CHECK(db_load_simulados(db, arena, &list, &error));
    CHECK(list.upcoming_count == 1 && list.history_count == 0);
    if (list.upcoming_count != 1) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    const Db_SimuladoSummary *sim = &list.upcoming[0];
    CHECK_STR8(sim->key, S8("simulado-curto"));
    CHECK_STR8(sim->planned_on, S8("2026-11-22"));
    CHECK(sim->duration_minutes == 60 && sim->question_count == 5 && sim->max_cents == 145 &&
          sim->min_cents == 500 && !sim->complete && sim->open_session == 0);

    // Iniciar: as questões sem gabarito nem explicação; retomar devolve a mesma sessão.
    Db_SimuladoSession s = {};
    CHECK(!db_simulado_start(db, arena, S8("nao-existe"), S8("2026-11-22 09:00:00"), &s, &error));
    CHECK_STR8(error, S8("erro ao iniciar o simulado: o simulado \"nao-existe\" não existe, foi "
                         "excluído ou é de outro cargo"));
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &s, &error));
    CHECK(s.id > 0 && s.open && s.item_count == 5 && s.duration_minutes == 60);
    CHECK_STR8(s.deadline, S8("2026-11-22 10:00:00"));
    CHECK_STR8(s.title, S8("Simulado de exemplo 1"));
    if (s.item_count != 5) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    for (u32 i = 0; i < 5; i++) {
        const Db_SimuladoItem *item = &s.items[i];
        CHECK_EQ_INT(item->ordinal, i + 1);
        CHECK(item->question.answer.len == 0 && item->question.explanation.len == 0);
        CHECK(item->answer.len == 0 && !item->flagged && !item->correct);
        for (u32 k = 0; k < item->question.alternative_count; k++) {
            CHECK(item->question.alternatives[k].explanation.len == 0);
            CHECK(item->question.alternatives[k].text.len > 0);
        }
    }
    CHECK_STR8(s.items[0].question.key, S8("lp-crase-01"));
    CHECK_EQ_INT(s.items[2].value_cents, 25);
    CHECK_STR8(s.items[1].question.text_key, S8("tb-comunicado-recesso"));
    i64 session = s.id;
    // Responder, marcar para voltar, trocar.
    CHECK(db_simulado_answer(db, arena, session, S8("lp-crase-01"), S8("C"), true, S8("media"), 50,
                             S8("2026-11-22 09:10:00"), &error));
    CHECK(db_simulado_answer(db, arena, session, S8("lp-concordancia-02"), S8("certo"), false,
                             (Str8) {}, 30, S8("2026-11-22 09:12:00"), &error));
    CHECK(db_simulado_answer(db, arena, session, S8("rl-regra-de-tres-03"), S8("B"), false,
                             (Str8) {}, 40, S8("2026-11-22 09:14:00"), &error));
    CHECK(db_simulado_answer(db, arena, session, S8("rl-regra-de-tres-03"), S8("A"), false,
                             (Str8) {}, 45, S8("2026-11-22 09:16:00"), &error));
    CHECK(db_simulado_answer(db, arena, session, S8("ce-inexigibilidade-04"), S8("errado"), false,
                             (Str8) {}, 20, S8("2026-11-22 09:20:00"), &error));
    CHECK(db_simulado_answer(db, arena, session, S8("ce-principios-05"), S8(""), true, (Str8) {},
                             10, S8("2026-11-22 09:22:00"), &error));
    // As recusas.
    CHECK(!db_simulado_answer(db, arena, session, S8("lp-crase-01"), S8("F"), false, (Str8) {}, 1,
                              S8("2026-11-22 09:23:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a resposta do simulado: \"F\" não é uma resposta desta "
                         "questão (uma das alternativas)"));
    CHECK(!db_simulado_answer(db, arena, session, S8("lp-crase-01"), S8("C"), false, S8("dura"), 1,
                              S8("2026-11-22 09:23:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a resposta do simulado: \"dura\" não é uma dificuldade "
                         "(facil, media, dificil)"));
    CHECK(!db_simulado_answer(db, arena, session, S8("ce-candidata-06"), S8("certo"), false,
                              (Str8) {}, 1, S8("2026-11-22 09:23:00"), &error));
    CHECK_STR8(error,
               S8("erro ao gravar a resposta do simulado: a questão \"ce-candidata-06\" não é "
                  "deste simulado"));
    CHECK(!db_simulado_answer(db, arena, 99, S8("lp-crase-01"), S8("A"), false, (Str8) {}, 1,
                              S8("2026-11-22 09:23:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a resposta do simulado: a sessão 99 não existe"));
    CHECK(!db_simulado_answer(db, arena, session, S8("lp-crase-01"), S8("A"), false, (Str8) {}, 1,
                              S8("2026-11-22 10:00:01"), &error));
    CHECK_STR8(error,
               S8("erro ao gravar a resposta do simulado: o tempo da sessão acabou (2026-11-22 "
                  "10:00:00): entregue-a (db_simulado_deliver)"));
    // Fechou o app e voltou: a sessão aberta retoma com as respostas.
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:30:00"), &s, &error));
    CHECK(s.id == session && s.item_count == 5);
    CHECK_STR8(s.items[0].answer, S8("C"));
    CHECK(s.items[0].flagged && s.items[0].seconds == 50);
    CHECK_STR8(s.items[0].perceived, S8("media"));
    CHECK_STR8(s.items[2].answer, S8("A"));
    CHECK(s.items[4].answer.len == 0 && s.items[4].flagged);
    // Nada da correção existe enquanto aberta: nem nas tabelas, nem nas leituras, nem na lista.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT (SELECT count(*) FROM tentativa), (SELECT count(*) FROM "
                         "v_simulado_sessao), (SELECT count(*) FROM v_simulado_resposta), "
                         "(SELECT count(*) FROM v_simulado_materia), (SELECT count(*) FROM "
                         "v_tentativa)"),
               S8("0|0|0|0|0"));
    Db_SimuladoSession review = {};
    CHECK(!db_load_simulado_review(db, arena, session, &review, &error));
    CHECK_STR8(error, S8("erro ao ler a correção do simulado: a sessão 1 ainda está aberta: a "
                         "correção só abre depois da entrega"));
    Db_SimuladoResult result = {};
    CHECK(!db_load_simulado_result(db, arena, session, &result, &error));
    CHECK_STR8(error, S8("erro ao ler o resultado do simulado: a sessão 1 ainda está aberta: o "
                         "resultado só existe depois da entrega"));
    CHECK(db_load_simulado_session(db, arena, session, &s, &error));
    CHECK(db_load_simulados(db, arena, &list, &error));
    CHECK(list.upcoming_count == 1 && list.upcoming[0].open_session == session);
    // Entregar pelo tempo antes da hora não vale; a pedido vale.
    CHECK(
        !db_simulado_deliver(db, arena, session, true, S8("2026-11-22 09:40:00"), nullptr, &error));
    CHECK_STR8(error, S8("erro ao entregar o simulado: o tempo da sessão só acaba em 2026-11-22 "
                         "10:00:00"));
    Db_SimuladoRun run = {};
    CHECK(db_simulado_deliver(db, arena, session, false, S8("2026-11-22 09:45:00"), &run, &error));
    CHECK(run.session == session && run.correct == 2 && run.wrong == 2 && run.blank == 1 &&
          run.total == 5);
    CHECK(run.score_cents == 60 && run.max_cents == 145 && run.min_cents == 500 && !run.approved);
    CHECK_STR8(run.delivered_by, S8("entrega"));
    CHECK_EQ_INT(run.seconds, 45 * 60);
    // No diário: o simulado criado pela importação, a sessão que começa e é entregue (o rascunho
    // das respostas não entra; a entrega grava uma tentativa por questão respondida), no cargo
    // do simulado.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(acao, ' ' ORDER BY id), group_concat(DISTINCT cargo) "
                         "FROM mudanca WHERE dominio = 'simulado'"),
               S8("criou iniciou concluiu|" C));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT json_extract(detalhe, '$.contexto'), count(*) FROM v_mudanca "
                         "WHERE acao = 'respondeu' GROUP BY 1"),
               S8("simulado|4"));
    // A dificuldade sentida vai para a tentativa da entrega.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT dificuldade FROM tentativa WHERE sessao = 1 AND "
                         "questao = 'lp-crase-01'"),
               S8("media"));
    CHECK(!db_simulado_deliver(db, arena, session, false, S8("2026-11-22 09:50:00"), nullptr,
                               &error));
    CHECK_STR8(error, S8("erro ao entregar o simulado: a sessão 1 já foi entregue"));
    CHECK(!db_simulado_answer(db, arena, session, S8("lp-crase-01"), S8("A"), false, (Str8) {}, 1,
                              S8("2026-11-22 09:50:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a resposta do simulado: a sessão 1 já foi entregue"));
    CHECK(!db_load_simulado_session(db, arena, session, &s, &error));
    CHECK_CONTAINS(error, "já foi entregue");
    // As tentativas nasceram na entrega: uma por questão respondida, no contexto simulado.
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT group_concat(questao || ':' || resposta || ':' || certa || ':' || "
                  "segundos || ':' || contexto || ':' || sessao || ':' || numero, ' ' ORDER BY id) "
                  "FROM tentativa"),
        S8("lp-crase-01:C:1:50:simulado:1:1 lp-concordancia-02:certo:1:30:simulado:1:1 "
           "rl-regra-de-tres-03:A:0:45:simulado:1:1 "
           "ce-inexigibilidade-04:errado:0:20:simulado:1:1"));
    CHECK_STR8(
        test_rows(
            db, arena,
            "SELECT sessao, acertos, erros, brancas, nota_centesimos, maximo_centesimos, "
            "minimo_centesimos, versao_calculo, pct_nota, passou_minimo FROM v_simulado_sessao"),
        S8("1|2|2|1|60|145|500|1|41.4|0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(replace(materia, '" C
                         "/', '') || ':' || questoes || ':' || acertos "
                         "|| ':' || erros || ':' || brancas || ':' || nota_centesimos || '/' || "
                         "maximo_centesimos, ' ' ORDER BY materia) FROM v_simulado_materia"),
               S8("conhecimentos-especificos:2:0:1:1:0/60 lingua-portuguesa:2:2:0:0:60/60 "
                  "raciocinio-logico:1:0:1:0:0/25"));
    // O resultado: por matéria, por tópico e o tempo.
    CHECK(db_load_simulado_result(db, arena, session, &result, &error));
    CHECK(result.run.score_cents == 60 && !result.has_previous && result.seconds_average == 36);
    CHECK_EQ_INT(result.materia_count, 3);
    CHECK_EQ_INT(result.topic_count, 5);
    if (result.materia_count == 3) {
        CHECK_STR8(result.materias[0].name, S8("Língua Portuguesa"));
        CHECK(result.materias[0].total == 2 && result.materias[0].correct == 2 &&
              result.materias[0].score_cents == 60 && result.materias[0].max_cents == 60);
        CHECK(result.materias[1].total == 1 && result.materias[1].wrong == 1 &&
              result.materias[1].max_cents == 25);
        CHECK(result.materias[2].blank == 1 && result.materias[2].wrong == 1);
    }
    // A correção, questão a questão.
    CHECK(db_load_simulado_review(db, arena, session, &review, &error));
    CHECK(!review.open && review.item_count == 5);
    if (review.item_count == 5) {
        CHECK(review.items[0].correct && review.items[0].answer.len == 1);
        CHECK_STR8(review.items[0].question.answer, S8("C"));
        CHECK(review.items[0].question.explanation.len > 50);
        CHECK(review.items[0].question.alternatives[0].explanation.len > 10);
        CHECK(!review.items[2].correct);
        CHECK_STR8(review.items[2].answer, S8("A"));
        CHECK_STR8(review.items[2].question.answer, S8("D"));
        CHECK(review.items[4].answer.len == 0 && review.items[4].flagged &&
              !review.items[4].correct);
    }
    // O simulado entregue sai de "próximos" e entra no histórico.
    CHECK(db_load_simulados(db, arena, &list, &error));
    CHECK(list.upcoming_count == 0 && list.history_count == 1);
    if (list.history_count == 1) {
        CHECK(list.history[0].session == session && list.history[0].score_cents == 60);
    }
    // Fazer de novo sem resetar é recusado: o resultado entregue é o que vale
    // (brain/API/banco-de-dados.md, "As visões e os indicadores").
    CHECK(
        !db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-23 08:00:00"), &s, &error));
    CHECK_STR8(error, S8("erro ao iniciar o simulado: ele já foi entregue; para fazer de novo, "
                         "resete o resultado"));
    // Resetar: a sessão descartada sai da lista e das notas, e o simulado volta a pendente. As
    // tentativas ficam.
    CHECK(!db_simulado_discard(db, arena, 99, S8("2026-11-23 08:30:00"), &error));
    CHECK_STR8(error, S8("erro ao resetar o simulado: a sessão 99 não existe"));
    i64 journal = test_journal_last(db, arena);
    CHECK(db_simulado_discard(db, arena, session, S8("2026-11-23 08:30:00"), &error));
    CHECK(!db_simulado_discard(db, arena, session, S8("2026-11-23 08:31:00"), &error));
    CHECK_STR8(error, S8("erro ao resetar o simulado: a sessão 1 já foi resetada"));
    CHECK_STR8(test_journal_since(db, arena, journal), S8("dono|simulado|simulado-curto|reabriu"));
    CHECK(db_load_simulados(db, arena, &list, &error));
    CHECK(list.history_count == 0 && list.upcoming_count == 1);
    if (list.upcoming_count == 1) {
        CHECK(list.upcoming[0].delivered_count == 0 && list.upcoming[0].open_session == 0);
    }
    CHECK_STR8(test_rows(db, arena,
                         "SELECT (SELECT count(*) FROM v_simulado_sessao), (SELECT count(*) FROM "
                         "v_simulado_materia), (SELECT count(*) FROM tentativa)"),
               S8("0|0|4"));
    // Refazer depois do reset: uma sessão nova; entregue pelo tempo, sem resposta, vale zero, e as
    // questões já respondidas não são mais "primeiras".
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-23 09:00:00"), &s, &error));
    CHECK(s.id == session + 1);
    CHECK(db_simulado_answer(db, arena, s.id, S8("lp-crase-01"), S8("B"), false, (Str8) {}, 15,
                             S8("2026-11-23 09:05:00"), &error));
    CHECK(db_simulado_deliver(db, arena, s.id, true, S8("2026-11-23 10:00:00"), &run, &error));
    CHECK(run.correct == 0 && run.wrong == 1 && run.blank == 4 && run.score_cents == 0);
    CHECK_STR8(run.delivered_by, S8("tempo"));
    CHECK_EQ_INT(run.seconds, 3600);
    CHECK(db_load_simulado_result(db, arena, s.id, &result, &error));
    CHECK(!result.has_previous); // a resetada não conta
    CHECK_STR8(test_rows(db, arena, "SELECT numero, primeira FROM v_tentativa WHERE sessao = 2"),
               S8("2|0"));
    CHECK(db_load_simulados(db, arena, &list, &error));
    CHECK(list.history_count == 1 && list.history[0].session == s.id);
    // A aberta não se reseta.
    CHECK(db_simulado_discard(db, arena, s.id, S8("2026-11-24 08:00:00"), &error));
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-24 09:00:00"), &s, &error));
    CHECK(!db_simulado_discard(db, arena, s.id, S8("2026-11-24 09:01:00"), &error));
    CHECK_STR8(error, S8("erro ao resetar o simulado: a sessão 3 ainda não foi entregue"));
    // A pausa (migração 16): o limite para de correr; ao continuar, ele avança o tempo pausado, e a
    // entrega (que retoma a pausada) tira as pausas do tempo da prova.
    CHECK(db_simulado_pause(db, arena, s.id, true, S8("2026-11-24 09:10:00"), &error));
    CHECK(db_simulado_pause(db, arena, s.id, true, S8("2026-11-24 09:12:00"), &error)); // já está
    Db_SimuladoSession open = {};
    CHECK(db_load_simulado_session(db, arena, s.id, &open, &error));
    CHECK_STR8(open.paused_at, S8("2026-11-24 09:10:00"));
    CHECK(db_simulado_pause(db, arena, s.id, false, S8("2026-11-24 09:30:00"), &error));
    CHECK(db_load_simulado_session(db, arena, s.id, &open, &error));
    CHECK(open.paused_at.len == 0);
    CHECK_STR8(open.deadline, S8("2026-11-24 10:20:00"));
    CHECK(db_simulado_pause(db, arena, s.id, true, S8("2026-11-24 09:40:00"), &error));
    CHECK(db_simulado_deliver(db, arena, s.id, false, S8("2026-11-24 09:50:00"), &run, &error));
    CHECK_EQ_INT(run.seconds, 1200); // 50 minutos menos 30 de pausa
    CHECK_STR8(test_rows(db, arena,
                         "SELECT limite_em, pausa_segundos, pausada_em FROM simulado_sessao "
                         "WHERE id = 3"),
               S8("2026-11-24 10:30:00|1800|"));
    CHECK(!db_simulado_pause(db, arena, s.id, true, S8("2026-11-24 09:55:00"), &error));
    CHECK_STR8(error, S8("erro ao pausar o simulado: a sessão 3 já foi entregue"));
    CHECK(db_simulado_discard(db, arena, s.id, S8("2026-11-25 08:00:00"), &error));
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-25 09:00:00"), &s, &error));
    CHECK(!db_simulado_pause(db, arena, s.id, true, S8("2026-11-25 10:30:00"), &error));
    CHECK_STR8(error, S8("erro ao pausar o simulado: o tempo da sessão 4 já acabou"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

// A meta dos simulados: a padrão (9,50), a do dono por cargo, a volta à padrão; a nota mínima do
// edital ao lado; a preferência fica numa reimportação do edital.
TEST(test_simulado_goal)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_SimuladoGoal goal = {};
    CHECK(db_load_simulado_goal(db, arena, &goal, &error));
    CHECK(goal.goal_cents == 950 && goal.is_default && goal.min_cents == 500);
    i64 journal = test_journal_last(db, arena);
    CHECK(db_set_simulado_goal(db, arena, 800, &error));
    CHECK(db_load_simulado_goal(db, arena, &goal, &error));
    CHECK(goal.goal_cents == 800 && !goal.is_default);
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("dono|configuracao|meta.simulado.centesimos|personalizou"));
    CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
    CHECK(db_load_simulado_goal(db, arena, &goal, &error));
    CHECK_EQ_INT(goal.goal_cents, 800);
    CHECK(!db_set_simulado_goal(db, arena, 1001, &error));
    CHECK_STR8(error, S8("erro ao gravar a meta dos simulados: a meta 1001 está fora da faixa (1 a "
                         "1000 centésimos)"));
    CHECK(db_set_simulado_goal(db, arena, 0, &error));
    CHECK(db_load_simulado_goal(db, arena, &goal, &error));
    CHECK(goal.goal_cents == 950 && goal.is_default);
    CHECK_STR8(
        test_rows(db, arena, "SELECT meta_centesimos, minimo_centesimos FROM v_meta_simulado"),
        S8("950|500"));
    db_close(db);
    arena_destroy(arena);
}

// A prova que venceu com o app fechado: entregue na abertura, no próprio limite (o dia e o tempo
// de prova são os da prova), pelo ator "app"; a pausada não vence.
TEST(test_simulado_overdue)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_SimuladoSession s = {};
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &s, &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("lp-crase-01"), S8("C"), false, (Str8) {}, 50,
                             S8("2026-11-22 09:10:00"), &error));
    u32 delivered = 9;
    CHECK(db_simulado_deliver_overdue(db, arena, S8("2026-11-22 09:30:00"), &delivered, &error));
    CHECK_EQ_INT(delivered, 0); // ainda no tempo
    i64 journal = test_journal_last(db, arena);
    CHECK(db_simulado_deliver_overdue(db, arena, S8("2026-11-24 07:00:00"), &delivered, &error));
    CHECK_EQ_INT(delivered, 1);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT entregue_em, entregue_por, acertos, segundos FROM simulado_sessao "
                         "WHERE id = 1"),
               S8("2026-11-22 10:00:00|tempo|1|3600"));
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("app|questao|lp-crase-01|respondeu\napp|simulado|simulado-curto|concluiu"));
    CHECK_EQ_INT(db->actor, DB_ACTOR_DONO); // o ator da conexão volta ao de antes
    // A pausada não vence enquanto estiver pausada.
    CHECK(db_simulado_discard(db, arena, 1, S8("2026-11-24 08:00:00"), &error));
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-24 09:00:00"), &s, &error));
    CHECK(db_simulado_pause(db, arena, s.id, true, S8("2026-11-24 09:20:00"), &error));
    CHECK(db_simulado_deliver_overdue(db, arena, S8("2026-11-25 09:00:00"), &delivered, &error));
    CHECK_EQ_INT(delivered, 0);
    CHECK(!db_simulado_deliver_overdue(db, arena, S8("ontem"), &delivered, &error));
    db_close(db);
    arena_destroy(arena);
}

// ---- Cronograma, Edital e Evolução ------------------------------------------------------------

TEST(test_crono_links)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_CronoLinks links = {};
    CHECK(db_load_crono_links(db, arena, S8(TODAY), 3, &links, &error));
    CHECK_EQ_INT(links.count, 2);
    if (links.count == 2) {
        const Db_CronoBlockLinks *teoria = &links.blocks[0];
        const Db_CronoBlockLinks *questoes = &links.blocks[1];
        CHECK_STR8(teoria->date, S8("2026-11-20"));
        CHECK_STR8(teoria->block, S8("lp-crase-teoria"));
        CHECK(teoria->material_count == 1 && teoria->battery_count == 0 &&
              teoria->studied_count == 0);
        CHECK_STR8(teoria->materials[0].key, S8("lp-crase-video"));
        CHECK(teoria->materials[0].title.len > 0 && teoria->materials[0].seconds > 0);
        CHECK_STR8(teoria->materials[0].type, S8("video"));
        CHECK_EQ_INT(teoria->seconds, teoria->materials[0].seconds);
        CHECK_STR8(questoes->block, S8("lp-crase-questoes"));
        CHECK(questoes->material_count == 2 && questoes->battery_count == 1);
        CHECK_STR8(questoes->materials[0].key, S8("lp-concordancia-verbal-video"));
        CHECK_STR8(questoes->materials[1].key, S8("lp-crase-video"));
        CHECK_STR8(questoes->batteries[0].key, S8("bateria-lp-crase-concordancia"));
        CHECK(questoes->batteries[0].total == 2 && questoes->batteries[0].done == 0);
        CHECK_STR8(questoes->batteries[0].block_key, S8("lp-crase-questoes"));
    }
    // O andamento aparece no cartão do bloco; "estudado" acompanha a tela de Materiais.
    test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 09:00:00");
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2026-11-20 09:30:00"),
                                  &error));
    CHECK(db_load_crono_links(db, arena, S8(TODAY), 1, &links, &error));
    if (links.count == 2) {
        CHECK(links.blocks[1].batteries[0].done == 1 && links.blocks[1].batteries[0].correct == 1);
        // v_bloco e v_dia contam as questões como a tela: as das baterias do bloco e as com
        // resposta (a meta manual dos objetivos não entra).
        CHECK_STR8(test_rows(db, arena,
                             "SELECT questoes_previstas, questoes_feitas FROM v_bloco "
                             "WHERE data = '2026-11-20' AND bloco = 'lp-crase-questoes'"),
                   S8("2|1"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT questoes_previstas, questoes_feitas FROM v_dia "
                             "WHERE data = '2026-11-20'"),
                   S8("2|1"));
        CHECK(links.blocks[0].studied_count == 1 && links.blocks[1].studied_count == 1);
        CHECK_EQ_INT(links.blocks[0].studied_seconds, links.blocks[0].materials[0].seconds);
    }
    CHECK(db_load_crono_links(db, arena, S8("2026-11-21"), 2, &links, &error));
    CHECK_EQ_INT(links.count, 0);
    CHECK(!db_load_crono_links(db, arena, S8("amanhã"), 1, &links, &error));
    CHECK_CONTAINS(error, "\"amanhã\" não é um dia");

    // O formato do cronograma: refaz a importação com as chaves erradas.
    Str8 file = TEST_EMBED(test_cronograma_data);
    struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"json_set(?1, '$.dias[0].blocos[0].materiais[0]', 'nao-existe')",
         "dias[0].blocos[0].materiais[0]: \"nao-existe\" não é a chave de um material vivo "
         "(importe os materiais antes do cronograma; v_material mostra as chaves)"},
        {"json_set(?1, '$.dias[0].blocos[1].bateria', 'bateria-x')",
         "dias[0].blocos[1].bateria: \"bateria-x\" não é a chave de uma bateria viva (importe as "
         "baterias antes do cronograma; v_bateria mostra as chaves)"},
        {"json_set(?1, '$.dias[0].blocos[1].materiais[1]', 'lp-concordancia-verbal-video')",
         "dias[0].blocos[1].materiais[1]: \"lp-concordancia-verbal-video\" repete "
         "dias[0].blocos[1].materiais[0]"},
        {"json_set(?1, '$.dias[0].blocos[0].materiais', json((WITH RECURSIVE n (i) AS (SELECT 1 "
         "UNION ALL SELECT i + 1 FROM n WHERE i < 101) SELECT json_group_array('m' || i) FROM n)))",
         "dias[0].blocos[0].materiais: a lista tem 101 elementos (máximo 100)"},
        {"json_set(?1, '$.dias[0].blocos[0].bateria', 3)",
         "dias[0].blocos[0].bateria: precisa ser um texto"},
        {"json_set(?1, '$.dias[0].blocos[0].baterias', json('[\"bateria-x\"]'))",
         "dias[0].blocos[0].baterias[0]: \"bateria-x\" não é a chave de uma bateria viva (importe "
         "as baterias antes do cronograma; v_bateria mostra as chaves)"},
        {"json_set(?1, '$.dias[0].blocos[0].baterias', json('[\"bateria-lp-crase-concordancia\","
         "\"bateria-lp-crase-concordancia\"]'))",
         "dias[0].blocos[0].baterias[1]: \"bateria-lp-crase-concordancia\" repete "
         "dias[0].blocos[0].baterias[0]"},
        {"json_set(?1, '$.dias[0].blocos[1].baterias', "
         "json('[\"bateria-lp-crase-concordancia\"]'))",
         "dias[0].blocos[1].baterias: use \"bateria\" (uma) ou \"baterias\" (a lista), não os "
         "dois"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 edited = test_edit(arena, file, cases[i].edit);
        CHECK(!db_import_cronograma(db, arena, edited, S8(NOW), nullptr, &error));
        CHECK_STR8(error, str8_cstr(cases[i].expected));
    }
    // Ida e volta: o dia como v_crono_dia_json o devolve (com materiais e baterias, a lista)
    // importa "igual", e tirar a bateria do bloco muda o dia.
    Str8 back = test_text_conn(
        db->conn, arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'volta', 'autor', 'claude', 'escrito_em', '2026-11-20 08:00:00'), "
        "'dias', json_group_array(json(json))) FROM (SELECT json FROM v_crono_dia_json "
        "ORDER BY data)",
        S8(""));
    CHECK_CONTAINS(back, "\"materiais\":[\"lp-concordancia-verbal-video\",\"lp-crase-video\"]");
    CHECK_CONTAINS(back, "\"baterias\":[\"bateria-lp-crase-concordancia\"]");
    Db_CronoImportStats stats = {};
    CHECK(db_import_cronograma(db, arena, back, S8(NOW), &stats, &error));
    CHECK(stats.same_days == 3 && stats.changed_days == 0 && stats.new_days == 0);
    // Duas baterias no bloco (uma segunda, só a crase): a lista, na ordem do arquivo.
    Str8 more = test_edit(arena, TEST_EMBED(test_questoes_data),
                          "json_set(?1, '$.baterias[1]', json_object('chave', 'bateria-lp-crase', "
                          "'titulo', 'Só a crase', 'questoes', json_array('lp-crase-01')))");
    CHECK_STR8(test_import(db, arena, more, NOW), S8("0 0 6 0 0 1 0"));
    Str8 two = test_edit(arena, back,
                         "json_set(?1, '$.dias[0].blocos[1].baterias', "
                         "json('[\"bateria-lp-crase\",\"bateria-lp-crase-concordancia\"]'))");
    CHECK(db_import_cronograma(db, arena, two, S8(NOW), &stats, &error));
    CHECK(stats.changed_days == 1 && stats.same_days == 2);
    CHECK(db_load_crono_links(db, arena, S8(TODAY), 1, &links, &error));
    if (links.count == 2 && links.blocks[1].battery_count == 2) {
        CHECK_STR8(links.blocks[1].batteries[0].key, S8("bateria-lp-crase"));
        CHECK_STR8(links.blocks[1].batteries[1].key, S8("bateria-lp-crase-concordancia"));
        CHECK(links.blocks[1].batteries[0].total == 1 && links.blocks[1].batteries[1].total == 2);
    } else {
        CHECK(false);
    }
    Db_QuestionsHome home = {};
    CHECK(db_load_questions_home(db, arena, S8(TODAY), &home, &error));
    CHECK_EQ_INT(home.today_count, 2);
    Str8 changed = test_edit(arena, back, "json_remove(?1, '$.dias[0].blocos[1].baterias')");
    CHECK(db_import_cronograma(db, arena, changed, S8(NOW), &stats, &error));
    CHECK(stats.changed_days == 1 && stats.same_days == 2);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM crono_bloco_bateria"), S8("0"));
    db_close(db);
    arena_destroy(arena);
}

// O bloco que cita um simulado, as notas dos tópicos do bloco e o tópico marcado como revisado
// (migração 7): importação válida e inválida, db_load_crono_links, db_load_crono, a marcação e a
// recusa de reimportar tirando um tópico marcado.
TEST(test_crono_simulado_notas)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    static const char notes[] =
        "{\"formato\":\"concurseiro-notas\",\"versao\":1,\"lote\":{\"chave\":\"notas-crono\","
        "\"autor\":\"claude\",\"escrito_em\":\"2026-11-19 13:00:00\"},\"notas\":["
        "{\"chave\":\"nota-crase\",\"tipo\":\"base\",\"titulo\":\"Crase\",\"itens\":["
        "{\"item\":\"" CRASE "\",\"principal\":true}],\"markdown\":\"# Crase\\n\\nTexto.\"},"
        "{\"chave\":\"nota-lp\",\"tipo\":\"resumo\",\"titulo\":\"Língua Portuguesa\",\"itens\":["
        "{\"item\":\"" LP "/concordancia-regencia-crase/concordancia/verbal\",\"principal\":true}],"
        "\"markdown\":\"# Concordância\\n\\nTexto.\"}]}";
    CHECK(db_import_notas(db, arena, str8_cstr(notes), nullptr, 0, S8(NOW), nullptr, &error));
    Str8 file = TEST_EMBED(test_cronograma_data);

    // O simulado precisa existir (vivo).
    Str8 bad = test_edit(arena, file, "json_set(?1, '$.dias[0].blocos[1].simulado', 'nao-existe')");
    CHECK(!db_import_cronograma(db, arena, bad, S8(NOW), nullptr, &error));
    CHECK_STR8(error, S8("dias[0].blocos[1].simulado: \"nao-existe\" não é a chave de um simulado "
                         "vivo (importe os simulados antes do cronograma; v_simulado mostra as "
                         "chaves)"));
    bad = test_edit(arena, file, "json_set(?1, '$.dias[0].blocos[1].simulado', 3)");
    CHECK(!db_import_cronograma(db, arena, bad, S8(NOW), nullptr, &error));
    CHECK_STR8(error, S8("dias[0].blocos[1].simulado: precisa ser um texto"));

    // Um bloco de simulado no dia 20 e um de revisão com dois tópicos no dia 21.
    Str8 plan = test_edit(
        arena, file,
        "json_set(json_set(json_set(json_set(?1, '$.plano.escrito_em', '" NOW "'), "
        "'$.dias[0].blocos[1].simulado', 'simulado-curto'), "
        "'$.dias[1].blocos[0].edital[1]', '" LP "/concordancia-regencia-crase/concordancia'), "
        "'$.dias[1].blocos[0].tipo', 'revisao')");
    CHECK(db_import_cronograma(db, arena, plan, S8(NOW), nullptr, &error));
    Db_CronoLinks links = {};
    CHECK(db_load_crono_links(db, arena, S8(TODAY), 2, &links, &error));
    CHECK_EQ_INT(links.count, 3);
    if (links.count == 3) {
        // lp-crase-teoria: só a nota da crase. lp-crase-questoes: bateria, simulado e notas.
        CHECK(!links.blocks[0].has_simulado && links.blocks[0].note_count == 1);
        CHECK(links.blocks[1].has_simulado && links.blocks[1].battery_count == 1);
        CHECK_STR8(links.blocks[1].simulado.key, S8("simulado-curto"));
        CHECK(links.blocks[1].simulado.question_count > 0 && links.blocks[1].simulado_session == 0);
        // rev-crase (dia 21): a crase e o assunto de concordância, que cobre o tópico "verbal".
        CHECK_STR8(links.blocks[2].block, S8("rev-crase"));
        CHECK(!links.blocks[2].has_simulado && links.blocks[2].note_count == 2);
        if (links.blocks[2].note_count == 2) {
            // Na ordem do edital: a concordância vem antes da crase.
            CHECK_STR8(links.blocks[2].notes[0].key, S8("nota-lp"));
            CHECK_STR8(links.blocks[2].notes[1].key, S8("nota-crase"));
            CHECK_STR8(links.blocks[2].notes[1].title, S8("Crase"));
            // O resumo é o da lista das notas, coluna por coluna (DB_SQL_NOTA_RESUMO).
            Db_NoteList list = {};
            CHECK(db_load_notes(db, arena, &list, &error));
            const Db_NoteSummary *b = &links.blocks[2].notes[1];
            u32 found = 0;
            for (u32 i = 0; i < list.note_count; i++) {
                const Db_NoteSummary *a = &list.notes[i];
                if (str8_equal(a->key, b->key)) {
                    found++;
                    CHECK(a->words == b->words && a->words > 0 && a->item_count == b->item_count &&
                          a->image_count == b->image_count && a->version == b->version &&
                          a->review_count == b->review_count);
                    CHECK_STR8(a->author, b->author);
                    CHECK_STR8(a->created_at, b->created_at);
                    CHECK_STR8(a->changed_at, b->changed_at);
                }
            }
            CHECK_EQ_INT(found, 1);
        }
    }
    // A última sessão entregue: a correção abre por ela.
    Db_SimuladoSession session = {};
    CHECK(db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-20 09:00:00"), &session,
                            &error));
    Db_SimuladoRun run = {};
    CHECK(
        db_simulado_deliver(db, arena, session.id, false, S8("2026-11-20 09:30:00"), &run, &error));
    CHECK(db_load_crono_links(db, arena, S8(TODAY), 1, &links, &error));
    if (links.count == 2) {
        CHECK_EQ_INT(links.blocks[1].simulado_session, run.session);
        CHECK_EQ_INT(links.blocks[1].simulado.delivered_count, 1);
    }

    // Tirar um tópico de um dia de revisão é uma reimportação comum (a revisão por tópico saiu na
    // migração 52: nada a proteger).
    Str8 without = test_edit(arena, plan, "json_remove(?1, '$.dias[1].blocos[0].edital[0]')");
    CHECK(db_import_cronograma(db, arena, without, S8(NOW), nullptr, &error));
    // Ida e volta: o dia como v_crono_dia_json o devolve importa "igual", com o simulado.
    Str8 back = test_text_conn(
        db->conn, arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'volta', 'autor', 'claude', 'escrito_em', '2026-11-20 08:00:00'), "
        "'dias', json_group_array(json(json))) FROM (SELECT json FROM v_crono_dia_json "
        "WHERE data >= '2026-11-20' ORDER BY data)",
        S8(""));
    CHECK_CONTAINS(back, "\"simulado\":\"simulado-curto\"");
    Db_CronoImportStats stats = {};
    CHECK(db_import_cronograma(db, arena, back, S8(NOW), &stats, &error));
    CHECK(stats.same_days == 3 && stats.changed_days == 0);
    db_close(db);
    arena_destroy(arena);
}

TEST(test_item_study)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    test_answer(db, arena, "lp-crase-01", "C", 40, "", "2026-11-20 09:00:00");
    test_answer(db, arena, "lp-concordancia-02", "errado", 40, "", "2026-11-20 09:01:00");
    test_answer(db, arena, "lp-concordancia-02", "certo", 40, "", "2026-11-20 09:02:00");
    Db_ItemStudyList study = {};
    CHECK(db_load_item_study(db, arena, &study, &error));
    // Itens com questão (matéria, assunto e tópico de cada caminho: LP 5, CE 5, RL 3) e os itens
    // com material ligado (o menu do tópico no Edital, 26/11): 22.
    CHECK_EQ_INT(study.count, 22);
    u32 with_materials = 0;
    for (u32 i = 0; i < study.count; i++) {
        with_materials += study.items[i].materials > 0 ? 1u : 0u;
        CHECK(study.items[i].own_notes <= study.items[i].notes);
    }
    CHECK(with_materials > 0);
    const Db_ItemStudy *crase = nullptr;
    const Db_ItemStudy *lp = nullptr;
    const Db_ItemStudy *verbal = nullptr;
    for (u32 i = 0; i < study.count; i++) {
        if (i > 0) {
            CHECK(db_text_compare(study.items[i - 1].item, study.items[i].item) < 0); // ordenado
        }
        if (str8_equal(study.items[i].item, S8(CRASE))) {
            crase = &study.items[i];
        } else if (str8_equal(study.items[i].item, S8(LP))) {
            lp = &study.items[i];
        } else if (str8_equal(study.items[i].item,
                              S8(LP "/concordancia-regencia-crase/concordancia/verbal"))) {
            verbal = &study.items[i];
        }
    }
    CHECK(crase != nullptr && lp != nullptr && verbal != nullptr);
    if (crase != nullptr && lp != nullptr && verbal != nullptr) {
        CHECK(crase->questions == 1 && crase->done == 1 && crase->correct_first == 1 &&
              crase->attempts == 1);
        CHECK(lp->questions == 2 && lp->done == 2 && lp->correct_first == 1 && lp->attempts == 3);
        CHECK(verbal->questions == 1 && verbal->correct_first == 0 && verbal->attempts == 2);
        CHECK_STR8(verbal->last_attempt, S8("2026-11-20 09:02:00"));
        CHECK(crase->notes == 0 && crase->reviews == 0 && crase->first_review.len == 0);
    }
    db_close(db);
    arena_destroy(arena);
}

// Pontos críticos com amostra: cinco questões do mesmo item, uma certa e quatro erradas na
// primeira.
static void test_add_critical(Db *db, Arena *arena)
{
    Str8 error = {};
    for (u32 i = 1; i <= 5; i++) {
        Str8 sql = str8_fmt(
            arena,
            "INSERT INTO questao (chave, formato, enunciado, gabarito, explicacao, dificuldade, "
            "origem, estado, validacao, validada_em, versao, autor, lote, criado_em, alterado_em) "
            "VALUES ('x%u', 'certo_errado', 'Afirmação %u.', 'certo', 'Porque sim.', 'media', "
            "'gerada', "
            "'validada', 'Teste.', '2026-11-19', 1, 'claude', 1, '2026-11-20 08:00:00', "
            "'2026-11-20 08:00:00'); "
            "INSERT INTO questao_item VALUES ('x%u', '" LP
            "/concordancia-regencia-crase/crase', 0, 1); "
            "INSERT INTO questao_versao VALUES ('x%u', 1, 'certo_errado', 'certo', '{}', NULL, "
            "'claude', 1, '2026-11-20 08:00:00')",
            i, i, i, i);
        CHECK_STR8(test_exec(db, arena, str8_to_cstr(arena, sql)), S8(""));
        Db_Attempt attempt = {};
        Str8 key = str8_fmt(arena, "x%u", i);
        Db_AttemptNew in = {.question = key,
                            .answer = i == 1 ? S8("certo") : S8("errado"),
                            .seconds = 20,
                            .now = S8("2026-11-21 10:00:00")};
        CHECK(db_add_attempt(db, arena, &in, &attempt, &error));
    }
}

TEST(test_evolution)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    // Dados: duas tentativas na bateria (sexta), uma sessão de foco antiga (o histórico, que não
    // conta no tempo de estudo), marcações no edital, um bloco concluído e uma sessão de simulado
    // no domingo.
    test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 09:00:00");
    test_answer(db, arena, "lp-concordancia-02", "errado", 80, "bateria-lp-crase-concordancia",
                "2026-11-20 09:02:00");
    CHECK(db_add_focus_session(db, arena, S8("2026-11-21 10:00:00"), S8("2026-11-21 11:00:00"),
                               3600, S8(""), S8(""), nullptr, &error));
    Str8 items[2] = {S8(LP "/concordancia-regencia-crase/crase"),
                     S8(LP "/concordancia-regencia-crase/concordancia/verbal")};
    CHECK(db_set_done(db, arena, &items[0], 1, true, S8("2026-11-15"), &error));
    CHECK(db_set_done(db, arena, &items[1], 1, true, S8("2026-11-21"), &error));
    // O bloco de teoria sem o material (sem itens: estudar o material mudaria o tempo de estudo
    // das contas abaixo): o agente o conclui.
    Str8 plan = test_edit(arena, TEST_EMBED(test_cronograma_data),
                          "json_remove(json_set(?1, '$.plano.escrito_em', '" NOW "'), "
                          "'$.dias[0].blocos[0].materiais')");
    CHECK(db_import_cronograma(db, arena, plan, S8(NOW), nullptr, &error));
    CHECK(db_set_crono_block_done(db, arena, S8("2026-11-20"), S8("lp-crase-teoria"), true,
                                  S8("2026-11-20 10:00:00"), (Str8) {}, &error));
    Db_SimuladoSession s = {};
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &s, &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("lp-crase-01"), S8("C"), false, (Str8) {}, 50,
                             S8("2026-11-22 09:10:00"), &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("lp-concordancia-02"), S8("certo"), false,
                             (Str8) {}, 30, S8("2026-11-22 09:12:00"), &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("rl-regra-de-tres-03"), S8("A"), false, (Str8) {},
                             45, S8("2026-11-22 09:16:00"), &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("ce-inexigibilidade-04"), S8("errado"), false,
                             (Str8) {}, 20, S8("2026-11-22 09:20:00"), &error));
    Db_SimuladoRun run = {};
    CHECK(db_simulado_deliver(db, arena, s.id, false, S8("2026-11-22 09:45:00"), &run, &error));

    Db_Evolution evo = {};
    CHECK(db_load_evolution(db, arena, S8("2026-11-22"), 28, &evo, &error));
    CHECK_STR8(evo.today, S8("2026-11-22"));
    CHECK_STR8(evo.from, S8("2026-10-26"));
    CHECK_STR8(evo.exam_date, S8("2027-01-31"));
    CHECK_STR8(evo.preparation_first, S8("2026-11-15")); // a primeira marcação no edital
    // Cobertura: 164 tópicos, 2 concluídos (1 há uma semana).
    CHECK(evo.coverage.topics == 164 && evo.coverage.done == 2);
    // O acerto (só os agentes leem, em v_tentativa): 4 primeiras no período (a bateria e as duas
    // do simulado sem histórico), 1 certa; repetições 2 de 2.
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT count(*) FILTER (WHERE primeira), "
                  "sum(certa) FILTER (WHERE primeira), count(*) FILTER (WHERE NOT primeira), "
                  "sum(certa) FILTER (WHERE NOT primeira) FROM v_tentativa "
                  "WHERE conta AND materia IS NOT NULL AND dia BETWEEN '2026-10-26' AND "
                  "'2026-11-22'"),
        S8("4|1|2|2"));
    // Tempo de estudo (v_tempo_estudo): as respostas da bateria (40 + 80 s) e o simulado (09:00 a
    // 09:45), sem o foco antigo.
    CHECK(evo.time.seconds == 2820);
    // O acervo do edital: as 5 questões validadas; 4 já respondidas.
    CHECK_EQ_INT(evo.bank, 5);
    CHECK_EQ_INT(evo.bank_done, 4);
    // O último simulado.
    CHECK(evo.simulado.has);
    CHECK_STR8(evo.simulado.simulado, S8("simulado-curto"));
    CHECK_STR8(evo.simulado.date, S8("2026-11-22"));
    CHECK(evo.simulado.score_cents == 60 && evo.simulado.max_cents == 145 &&
          evo.simulado.min_cents == 500 && evo.simulado.correct == 2 && evo.simulado.total == 5);
    // Os eixos dos radares, na ordem do edital.
    CHECK_EQ_INT(evo.materia_count, 4);
    if (evo.materia_count == 4) {
        CHECK_STR8(evo.materias[0].name, S8("Língua Portuguesa"));
        CHECK(evo.materias[0].topics > 0 && evo.materias[0].done == 2);
        CHECK(evo.materias[0].sim_total == 2 && evo.materias[0].sim_correct == 2);
        CHECK(evo.materias[1].sim_total == 0);
        CHECK(evo.materias[2].sim_total == 1 && evo.materias[2].sim_correct == 0);
        CHECK(evo.materias[3].sim_total == 2);
        // O acervo de questões e as revisões por matéria (o progresso por disciplina).
        CHECK(evo.materias[0].bank == 2 && evo.materias[0].bank_done == 2);
        CHECK(evo.materias[0].reviewed == 0);
    }
    // Os dias trazem a atividade que a Evolução soma na escala dela (dia, semana ou mês): os
    // tópicos concluídos e, na semana de 16/11, as respostas (2 na bateria + 4 do simulado) e a
    // hora de foco.
    u32 topics_15 = 0;
    u32 topics_21 = 0;
    u32 answers = 0;
    i64 seconds = 0;
    for (u32 i = 0; i < evo.day_count; i++) {
        const Db_EvoDay *d = &evo.days[i];
        topics_15 += str8_equal(d->date, S8("2026-11-15")) ? d->topics : 0u;
        topics_21 += str8_equal(d->date, S8("2026-11-21")) ? d->topics : 0u;
        if (db_text_compare(d->date, S8("2026-11-16")) >= 0 &&
            db_text_compare(d->date, S8("2026-11-22")) <= 0) {
            answers += d->answers;
            seconds += d->study_seconds;
        }
    }
    CHECK(topics_15 == 1 && topics_21 == 1);
    CHECK(answers == 6 && seconds == 2820);
    // As notas dos simulados entregues, do mais antigo; a etapa, nenhuma declarada.
    CHECK_EQ_INT(evo.score_count, 1);
    if (evo.score_count == 1) {
        CHECK(evo.scores[0].score_cents == 60 && evo.scores[0].max_cents == 145);
        CHECK_STR8(evo.scores[0].date, S8("2026-11-22"));
    }
    CHECK_EQ_INT(evo.stage.len, 0);
    // As semanas das primeiras tentativas: a segunda-feira, a matéria e a amostra; nenhuma tem 8
    // questões. Os outros modos de v_acerto_semana ficam para os agentes.
    CHECK_EQ_INT(evo.week_count, 3);
    if (evo.week_count == 3) {
        CHECK_STR8(evo.weeks[0].week, S8("2026-11-16"));
        CHECK(evo.weeks[0].materia == 0 && evo.weeks[0].n == 2 && evo.weeks[0].correct == 1 &&
              !evo.weeks[0].enough);
        CHECK(evo.weeks[1].materia == 2 && evo.weeks[2].materia == 3);
    }
    CHECK_STR8(test_rows(db, arena,
                         "SELECT modo, n, certas FROM v_acerto_semana WHERE semana = '2026-11-16' "
                         "AND materia = '" LP "' ORDER BY modo"),
               S8("primeiras|2|1\nsimulados|2|2\ntodas|4|3"));
    // O calendário (v_consistencia): do primeiro dia da preparação (a marcação de 15/11) até a
    // prova, 78 dias; os sem plano vêm sem meta.
    CHECK_EQ_INT(evo.day_count, 78);
    if (evo.day_count == 78) {
        CHECK_STR8(evo.days[0].date, S8("2026-11-15"));
        CHECK(evo.days[0].blocks == 0 && evo.days[0].level == 0); // marcar não é estudar
        CHECK_STR8(evo.days[5].date, S8("2026-11-20"));
        CHECK(evo.days[5].blocks == 2 && evo.days[5].blocks_done == 1 &&
              evo.days[5].planned_minutes == 70);
        // O tempo de estudo de cada dia: a bateria na sexta (2 respostas, metade do plano: nível
        // 2); o foco antigo de sábado não conta (nível 0); a prova no domingo (nível 1).
        CHECK(evo.days[5].study_seconds == 120 && evo.days[5].answers == 2 &&
              evo.days[5].level == 2);
        CHECK(evo.days[6].blocks == 1 && evo.days[6].study_seconds == 0 && evo.days[6].level == 0);
        CHECK(evo.days[7].study_seconds == 2700 && evo.days[7].answers == 4 &&
              evo.days[7].level == 1);
        CHECK(evo.days[8].blocks == 0 && evo.days[8].blocks_done == 0);
        CHECK_STR8(evo.days[77].date, S8("2027-01-31"));
    }
    // As questões das baterias do dia (as que a tela do Cronograma conta), não as metas.
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT questoes_bateria, questoes_bateria_feitas, questoes_bateria_certas "
                  "FROM v_consistencia WHERE data = '2026-11-20'"),
        test_rows(db, arena,
                  "SELECT sum(b.questoes), sum(b.feitas), sum(b.certas) FROM v_bateria AS b "
                  "JOIN crono_bloco_bateria AS cb ON cb.bateria = b.chave "
                  "WHERE cb.data = '2026-11-20'"));
    // A consistência de hoje: a sequência é 1 (sábado quebrou a de sexta), a maior 1; nenhum dos 3
    // dias com plano foi cumprido inteiro.
    CHECK(evo.streak == 1 && evo.best_streak == 1 && evo.done_days == 0 && evo.planned_days == 3);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT data, sequencia, sequencia_atual, melhor_sequencia FROM "
                         "v_consistencia WHERE data BETWEEN '2026-11-20' AND '2026-11-23'"),
               S8("2026-11-20|1|1|1\n2026-11-21|0|1|1\n2026-11-22|1|1|1\n2026-11-23|0|1|1"));
    // Tudo, até 20/11: sem período; o tempo de estudo é só o da bateria.
    Db_Evolution early = {};
    CHECK(db_load_evolution(db, arena, S8("2026-11-20"), 0, &early, &error));
    CHECK(early.from.len == 0 && early.period_days == 0 && early.time.seconds == 120);
    // Observações: as duas do exemplo, na ordem do arquivo.
    CHECK_EQ_INT(evo.observation_count, 2);
    if (evo.observation_count == 2) {
        CHECK_STR8(evo.observations[0].key, S8("obs-amostra-lp"));
        CHECK_STR8(evo.observations[0].kind, S8("atencao"));
        CHECK_STR8(evo.observations[1].action_day, S8("2026-11-20"));
        CHECK_STR8(evo.observations[1].batch, S8("observacoes-exemplo-2026-11-20"));
        CHECK_STR8(evo.observations[1].written_at, S8("2026-11-19 18:10:00"));
        CHECK_CONTAINS(evo.observations[0].text, "Língua Portuguesa");
    }
    // Pontos críticos (v_ponto_critico, dos agentes): só com amostra (5 primeiras no item). O
    // impacto: (1 − acerto) × o valor da matéria × as questões dela × a fração dos tópicos dela
    // que ficam sob o item (a crase é 1 tópico).
    const char *critical = "SELECT chave, n, certas, pct_acerto < 60, impacto_centesimos = "
                           "CAST(round((1.0 - 2.0 / 6) * 30 * 10 * 1 / (SELECT count(*) FROM "
                           "v_item WHERE topico AND materia = '" LP "')) AS INTEGER) "
                           "FROM v_ponto_critico WHERE amostra_suficiente";
    CHECK_STR8(test_rows(db, arena, critical), S8(""));
    test_add_critical(db, arena);
    CHECK_STR8(test_rows(db, arena, critical), S8(CRASE "|6|2|1|1"));
    db_close(db);
    arena_destroy(arena);
}

// ---- A árvore gravada -------------------------------------------------------------------------

// A árvore como a v20 a recalculava a cada leitura (a CTE recursiva) e os pares item × questão
// pela junção "descendente de" (a chave igual ou entre 'K/' e 'K0').
#define TEST_TREE_OLD                                                                              \
    "WITH RECURSIVE arvore (chave, materia, nivel, pos, rotulo) AS ("                              \
    "SELECT chave, chave, 1, printf('%05d', ordem), nome FROM item WHERE pai IS NULL AND cargo = " \
    "(SELECT cargo FROM v_escopo) UNION ALL SELECT i.chave, a.materia, a.nivel + 1, "              \
    "a.pos || printf('.%05d', i.ordem), iif(a.nivel = 1, i.nome, a.rotulo || ' › ' || i.nome) "    \
    "FROM item AS i JOIN arvore AS a ON i.pai = a.chave), "                                        \
    "velho AS (SELECT a.chave, i.nome, a.rotulo, i.pai, a.nivel, a.pos, a.materia, "               \
    "NOT EXISTS (SELECT 1 FROM item AS f WHERE f.pai = a.chave) AS topico "                        \
    "FROM arvore AS a JOIN item AS i ON i.chave = a.chave), "                                      \
    "novo AS (SELECT chave, nome, rotulo, pai, nivel, pos, materia, topico FROM v_item), "         \
    "par AS (SELECT DISTINCT vi.chave AS item, q.chave AS questao FROM velho AS vi "               \
    "JOIN questao_item AS qi ON qi.item = vi.chave OR (qi.item > vi.chave || '/' AND "             \
    "qi.item < vi.chave || '0') JOIN questao AS q ON q.chave = qi.questao "                        \
    "WHERE q.estado = 'validada' AND q.excluido_em IS NULL), "                                     \
    "qvelho AS (SELECT p.item, count(*) AS n, count(t.questao) AS feitas, "                        \
    "coalesce(sum(t.certa), 0) AS certas FROM par AS p LEFT JOIN tentativa AS t "                  \
    "ON t.questao = p.questao AND t.numero = 1 GROUP BY p.item), "                                 \
    "qnovo AS (SELECT chave, questoes, feitas, primeiras_certas FROM v_questao_item) "

TEST(test_tree)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    // Uma questão ligada também a um segundo tópico do mesmo assunto (conta uma vez nele e na
    // matéria) e respostas.
    CHECK_STR8(test_exec(db, arena,
                         "INSERT INTO questao_item (questao, item, ordem, principal) VALUES "
                         "('lp-crase-01', '" LP "/concordancia-regencia-crase/regencia', 1, 0)"),
               S8(""));
    test_answer(db, arena, "lp-crase-01", "C", 40, "", "2026-11-20 09:00:00");
    test_answer(db, arena, "lp-concordancia-02", "certo", 40, "", "2026-11-20 09:01:00");
    const char *diff = TEST_TREE_OLD
        "SELECT 'item', * FROM (SELECT * FROM velho EXCEPT SELECT * FROM novo) "
        "UNION ALL SELECT 'item', * FROM (SELECT * FROM novo EXCEPT SELECT * FROM velho) "
        "UNION ALL SELECT 'questao', *, 0, 0, 0, 0 FROM (SELECT * FROM qvelho EXCEPT "
        "SELECT * FROM qnovo) UNION ALL SELECT 'questao', *, 0, 0, 0, 0 FROM (SELECT * FROM qnovo "
        "EXCEPT SELECT * FROM qvelho)";
    CHECK_STR8(test_rows(db, arena, diff), S8(""));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT questoes, feitas FROM v_questao_item WHERE chave IN ('" LP
                         "', '" LP "/concordancia-regencia-crase') ORDER BY chave"),
               S8("2|2\n2|2"));
    // Os ancestrais de cada item: ele mesmo e os de cima, um por nível.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(distancia || ':' || substr(ancestral, length('" C
                         "') + 2), ' ' ORDER BY distancia) FROM item_ancestral WHERE item = '" CRASE
                         "'"),
               S8("0:lingua-portuguesa/concordancia-regencia-crase/crase "
                  "1:lingua-portuguesa/concordancia-regencia-crase 2:lingua-portuguesa"));
    // Renomear um assunto refaz o rótulo do ramo; mover um item é recusado.
    CHECK_STR8(test_exec(db, arena,
                         "UPDATE item SET nome = 'Concordância e crase' WHERE chave = '" LP
                         "/concordancia-regencia-crase'"),
               S8(""));
    CHECK_STR8(test_rows(db, arena, "SELECT rotulo FROM v_item WHERE chave = '" CRASE "'"),
               S8("Concordância e crase › Crase"));
    CHECK_STR8(test_rows(db, arena, diff), S8(""));
    CHECK_STR8(test_exec(db, arena, "UPDATE item SET ordem = ordem + 1 WHERE chave = '" CRASE "'"),
               S8("a árvore do edital só muda pela importação, que reescreve o cargo"));
    // Reimportar o edital reescreve o cargo inteiro: a árvore volta à do arquivo.
    Str8 error = {};
    CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
    CHECK_STR8(test_rows(db, arena, diff), S8(""));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT (SELECT count(*) FROM item_arvore), (SELECT count(*) FROM item), "
                         "(SELECT count(*) FROM item_arvore WHERE topico)"),
               S8("210|210|164"));
    db_close(db);
    arena_destroy(arena);
}

// ---- Volume -----------------------------------------------------------------------------------

// O acervo de um ano de estudo, montado por SQL sobre o banco completo: 5 mil questões validadas
// (uma em cada quatro ligada também a um segundo tópico; o conteúdo de cada versão com cerca de
// 1,2 KB, como o das reais), 250 baterias de 20 e 15 mil tentativas, a primeira de cada questão
// na bateria dela.
static const char TEST_VOLUME_SQL[] =
    "BEGIN;"
    "CREATE TEMP TABLE vol_n (n INTEGER PRIMARY KEY);"
    "WITH RECURSIVE s (n) AS (SELECT 1 UNION ALL SELECT n + 1 FROM s WHERE n < 15000) "
    "INSERT INTO vol_n SELECT n FROM s;"
    "CREATE TEMP TABLE vol_topico AS SELECT row_number() OVER (ORDER BY chave) - 1 AS i, chave "
    "FROM item AS f WHERE NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = f.chave);"
    "INSERT INTO questao (chave, formato, enunciado, gabarito, explicacao, dificuldade, origem, "
    "estado, validacao, validada_em, versao, autor, lote, criado_em, alterado_em) "
    "SELECT 'vol-q' || n, 'multipla', 'Enunciado ' || n || ' ' || printf('%.400c', 'e'), "
    "char(65 + n % 5), printf('%.300c', 'x'), 'media', 'gerada', 'validada', 'volume', "
    "'2026-11-01', 1, 'claude', (SELECT min(id) FROM ia_lote), '2026-11-01 08:00:00', "
    "'2026-11-01 08:00:00' FROM vol_n WHERE n <= 5000;"
    "INSERT INTO questao_versao (questao, versao, formato, gabarito, conteudo, autor, lote, "
    "alterado_em) SELECT chave, 1, formato, gabarito, json_object('enunciado', enunciado, "
    "'explicacao', explicacao, 'alternativas', printf('%.400c', 'a')), autor, lote, alterado_em "
    "FROM questao WHERE chave GLOB 'vol-q*';"
    "INSERT INTO alternativa (questao, letra, texto, explicacao) "
    "SELECT q.chave, char(64 + l.n), 'Alternativa ' || l.n, 'Porque ' || l.n "
    "FROM questao AS q, vol_n AS l WHERE q.chave GLOB 'vol-q*' AND l.n <= 5;"
    "INSERT INTO questao_item (questao, item, ordem, principal) "
    "SELECT 'vol-q' || n, (SELECT chave FROM vol_topico WHERE i = n % (SELECT count(*) FROM "
    "vol_topico)), 0, 1 FROM vol_n WHERE n <= 5000;"
    "INSERT INTO questao_item (questao, item, ordem, principal) "
    "SELECT 'vol-q' || n, (SELECT chave FROM vol_topico WHERE i = (n * 7 + 3) % (SELECT count(*) "
    "FROM vol_topico)), 1, 0 FROM vol_n WHERE n <= 5000 AND n % 4 = 0 "
    "AND (n * 7 + 3) % (SELECT count(*) FROM vol_topico) <> n % (SELECT count(*) FROM vol_topico);"
    "INSERT INTO bateria_todos (chave, cargo, titulo, autor, lote, criado_em, alterado_em) "
    "SELECT 'vol-b' || n, (SELECT cargo FROM v_escopo), 'Bateria ' || n, 'claude', "
    "(SELECT min(id) FROM ia_lote), '2026-11-01 08:00:00', '2026-11-01 08:00:00' "
    "FROM vol_n WHERE n <= 250;"
    "INSERT INTO bateria_questao (bateria, questao, ordem) "
    "SELECT 'vol-b' || ((n - 1) / 20 + 1), 'vol-q' || n, (n - 1) % 20 + 1 FROM vol_n "
    "WHERE n <= 5000;"
    "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, bateria, "
    "respondida_em) "
    "SELECT q, 1, row_number() OVER (PARTITION BY q ORDER BY n), r, r = char(65 + k % 5), "
    "20 + n % 300, 'treino', iif(n <= 5000, 'vol-b' || ((k - 1) / 20 + 1), NULL), "
    "datetime('2026-01-01 08:00:00', '+' || (n * 300 / 15000) || ' days', '+' || (n % 3600) || "
    "' seconds') FROM (SELECT n, (n * 7919 - 1) % 5000 + 1 AS k, "
    "'vol-q' || ((n * 7919 - 1) % 5000 + 1) AS q, char(65 + (n * 31) % 5) AS r FROM vol_n) "
    "ORDER BY n;"
    "COMMIT;";

static f64 test_seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (f64) now.tv_sec + (f64) now.tv_nsec * 1e-9;
}

TEST(test_volume)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_exec(db, arena, TEST_VOLUME_SQL), S8(""));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT (SELECT count(*) FROM questao WHERE chave GLOB 'vol-q*'), "
                         "(SELECT count(*) FROM tentativa WHERE questao GLOB 'vol-q*')"),
               S8("5000|15000"));
    // Com TEST_VOLUME_DB, o banco gerado fica num arquivo, para medir as consultas por fora.
    const char *keep = getenv("TEST_VOLUME_DB");
    if (keep != nullptr && keep[0] != '\0') {
        sqlite3_stmt *stmt = nullptr;
        CHECK(sqlite3_prepare_v2(db->conn, "VACUUM INTO ?1", -1, &stmt, nullptr) == SQLITE_OK);
        sqlite3_bind_text(stmt, 1, keep, -1, SQLITE_STATIC);
        CHECK(sqlite3_step(stmt) == SQLITE_DONE);
        sqlite3_finalize(stmt);
    }
    // O melhor de cinco de cada leitura (a primeira esquenta o cache das páginas).
    f64 best[6] = {1e9, 1e9, 1e9, 1e9, 1e9, 1e9};
    Str8 error = {};
    for (u32 round = 0; round < 5; round++) {
        TempArena scratch = scratch_begin(&arena, 1);
        f64 t0 = test_seconds();
        Db_Evolution evo = {};
        CHECK(db_load_evolution(db, scratch.arena, S8("2026-11-20"), 0, &evo, &error));
        f64 t1 = test_seconds();
        Db_ItemStudyList study = {};
        CHECK(db_load_item_study(db, scratch.arena, &study, &error));
        f64 t2 = test_seconds();
        Db_Battery battery = {};
        CHECK(db_load_battery(db, scratch.arena, S8("vol-b17"), &battery, &error));
        CHECK_EQ_INT(battery.question_count, 20);
        f64 t3 = test_seconds();
        CHECK(test_rows(db, scratch.arena, "SELECT json FROM v_questao WHERE chave = 'vol-q4321'")
                  .len > 0);
        f64 t4 = test_seconds();
        // A semana do Cronograma (a tela em que o app abre) e a aba Questões.
        Db_Crono crono = {};
        Db_CronoLinks links = {};
        i64 seconds[7] = {};
        CHECK(db_load_crono(db, scratch.arena, S8("2026-11-16"), 7, &crono, &error) &&
              db_load_crono_links(db, scratch.arena, S8("2026-11-16"), 7, &links, &error) &&
              db_study_seconds_on(db, scratch.arena, S8("2026-11-16"), 7, seconds, &error));
        f64 t5 = test_seconds();
        Db_QuestionsHome home = {};
        CHECK(db_load_questions_home(db, scratch.arena, S8("2026-11-20"), &home, &error));
        f64 t6 = test_seconds();
        best[0] = MIN(best[0], t1 - t0);
        best[1] = MIN(best[1], t2 - t1);
        best[2] = MIN(best[2], t3 - t2);
        best[3] = MIN(best[3], t4 - t3);
        best[4] = MIN(best[4], t5 - t4);
        best[5] = MIN(best[5], t6 - t5);
        scratch_end(scratch);
    }
    if (getenv("TEST_TIMES") != nullptr) {
        fprintf(stderr,
                "    volume: evolução %.1f ms, edital %.1f ms, bateria %.2f ms, questão %.2f ms, "
                "semana %.2f ms, aba Questões %.2f ms\n",
                best[0] * 1e3, best[1] * 1e3, best[2] * 1e3, best[3] * 1e3, best[4] * 1e3,
                best[5] * 1e3);
    }
    // Os tetos (brain/API/banco-de-dados.md, "A árvore do edital" e "As contas prontas"): as metas
    // do release (a carga da Evolução e a do Edital abaixo de 100 ms, a bateria de 20 questões
    // abaixo de 5 ms, uma questão pela chave abaixo de 2 ms, a semana do Cronograma e a aba
    // Questões abaixo de 50 ms), com folga de 3 vezes no debug, onde o ASan intercepta cada malloc
    // do SQLite. Medido no debug em 23/11, com as contas prontas da migração 26: 38 / 32 / 4,3 /
    // 1,1 / 19 / 8,8 ms (em 22/11, antes delas: 215 / 81 / 4,8 / 0,9 ms; antes da migração 21, 36 s
    // / 4,4 s / 140 ms / 19 ms).
    const f64 slack = BUILD_DEBUG ? 3.0 : 1.0;
    CHECK(best[0] < 0.100 * slack);
    CHECK(best[1] < 0.100 * slack);
    CHECK(best[2] < 0.005 * slack);
    CHECK(best[3] < 0.002 * slack);
    CHECK(best[4] < 0.050 * slack);
    CHECK(best[5] < 0.050 * slack);
    db_close(db);
    arena_destroy(arena);
}

// O gerador do teste de volume (./build.sh volume, tests/volume_gerar.h) na escala mínima: o banco
// passa na conferência inteira (as restrições e as chaves estrangeiras) e as cargas das telas o
// leem sem erro. Uma mudança de esquema que quebre o gerador aparece aqui, e não só na próxima
// rodada do volume.
TEST(test_volume_generator)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    bool generated = vol_generate(db, arena, vol_scale("minima"), nullptr, nullptr, &error);
    CHECK(generated);
    if (!generated) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
        db_close(db);
        arena_destroy(arena);
        return;
    }
    CHECK(db_verify(db, arena, &error));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT (SELECT count(*) FROM questao), (SELECT count(*) FROM tentativa), "
                  "(SELECT count(*) FROM bateria), (SELECT count(*) FROM v_simulado_sessao), "
                  "(SELECT count(*) FROM nota), (SELECT count(*) FROM material), "
                  "(SELECT count(*) FROM marcacao), (SELECT cargo FROM v_escopo)"),
        S8("400|1200|20|2|30|60|600|" VOL_CARGO));
    // O diário: uma linha por objeto importado e por gesto do dono, na ordem do tempo (fora as da
    // importação dos editais, as primeiras, que levam o relógio de quando o banco foi gerado).
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) > 3000, sum(instante < lag) FROM (SELECT instante, "
                         "lag(instante) OVER (ORDER BY id) AS lag FROM mudanca WHERE instante < "
                         "'2026-11-20')"),
               S8("1|0"));
    // O treino: 55% de acerto na primeira volta, 10 pontos a mais a cada uma (o simulado, 70%).
    CHECK_STR8(test_rows(db, arena,
                         "SELECT contexto, avg(certa) BETWEEN 0.5 AND 0.8 FROM tentativa "
                         "GROUP BY contexto ORDER BY contexto"),
               S8("simulado|1\ntreino|1"));
    Db_QuestionsHome home = {};
    CHECK(db_load_questions_home(db, arena, S8(VOL_HOJE), &home, &error));
    Db_Evolution evolution = {};
    CHECK(db_load_evolution(db, arena, S8(VOL_HOJE), 0, &evolution, &error));
    Db_ItemStudyList study = {};
    CHECK(db_load_item_study(db, arena, &study, &error));
    Db_NoteList notes = {};
    CHECK(db_load_notes(db, arena, &notes, &error));
    Db_MaterialOverview materials = {};
    CHECK(db_load_material_overview(db, arena, &materials, &error));
    Db_SimuladoList simulados = {};
    CHECK(db_load_simulados(db, arena, &simulados, &error));
    CHECK_EQ_INT(simulados.history_count, 2);
    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-16"), 7, &crono, &error));
    CHECK(crono.day_count == 7 && crono.days[3].planned && crono.days[3].block_count == 5);
    Db_Battery battery = {};
    CHECK(db_load_battery(db, arena, S8("bateria-1"), &battery, &error));
    CHECK_EQ_INT(battery.question_count, 20);
    db_close(db);
    arena_destroy(arena);
}

// Os caminhos exclusivos de fogo também passam pelos gatilhos num banco pequeno.
TEST(test_volume_fire_generator)
{
    Arena *arena = arena_create(0);
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        Vol_Scale scale = *vol_scale("minima");
        scale.fire = true;
        scale.notes = 480;
        scale.questions = 600;
        scale.batteries = 30;
        bool generated = vol_generate(db, arena, &scale, nullptr, nullptr, &error);
        CHECK(generated);
        if (!generated) {
            fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
        } else {
            CHECK(db_verify(db, arena, &error));
            CHECK_STR8(test_rows(db, arena,
                                 "SELECT count(*), min(palavras) >= 50000, "
                                 "min(length(CAST(markdown AS BLOB))) >= 350000, "
                                 "max(length(CAST(markdown AS BLOB))) <= 500000 FROM nota "
                                 "WHERE length(CAST(markdown AS BLOB)) >= 350000"),
                       S8("24|1|1|1"));
            CHECK_STR8(
                test_rows(
                    db, arena,
                    "SELECT count(*) FROM (SELECT a.materia FROM nota n JOIN nota_item i "
                    "ON i.nota = n.chave AND i.principal JOIN item_arvore a ON a.item = i.item "
                    "WHERE length(n.markdown) > 300000 GROUP BY a.materia HAVING count(*) = 2)"),
                S8("12"));
            CHECK_STR8(
                test_rows(db, arena,
                          "SELECT (SELECT count(*) FROM simulado_questao), "
                          "(SELECT count(*) FROM simulado_resposta), "
                          "(SELECT count(*) FROM crono_dia), (SELECT count(*) FROM tentativa)"),
                S8("70|105|54|1200"));
        }
        db_close(db);
    }
    arena_destroy(arena);
}

// ---- As contas prontas (migração 26) ----------------------------------------------------------

// Cada tabela resumo_* refeita do zero por um caminho independente do dos gatilhos (as contas como
// as visões da v24 as faziam, a faixa de chaves de cada cargo do banco no lugar do cargo pela
// chave) e comparada com a guardada: uma linha por tabela, com o número de linhas que só uma das
// duas tem. Mais as visões que somam por dia lidas contra a soma das linhas.
#define TEST_DIFERENCA(tabela, conta)                                                     \
    ("SELECT '" tabela "', (SELECT count(*) FROM (" conta " EXCEPT SELECT * FROM " tabela \
     ")) + (SELECT count(*) FROM (SELECT * FROM " tabela " EXCEPT " conta "))")
#define TEST_POR_QUESTAO                                                                     \
    "(SELECT questao, count(*) AS n, sum(certa) AS c, max(respondida_em) AS ultima, "        \
    "sum(certa) FILTER (WHERE numero = 1) AS pc, (SELECT u.certa FROM tentativa AS u "       \
    "WHERE u.questao = t.questao ORDER BY u.numero DESC LIMIT 1) AS uc FROM tentativa AS t " \
    "GROUP BY questao)"
#define TEST_CONTADA "q.estado = 'validada' AND q.excluido_em IS NULL"
static const char *const TEST_CONTAS[] = {
    TEST_DIFERENCA(
        "resumo_questao",
        "SELECT q.questao, (SELECT count(*) FROM tentativa AS x WHERE x.questao = q.questao), "
        "(SELECT sum(x.certa) FROM tentativa AS x WHERE x.questao = q.questao), "
        "(SELECT max(x.respondida_em) FROM tentativa AS x WHERE x.questao = q.questao), "
        "(SELECT max(x.numero) FROM tentativa AS x WHERE x.questao = q.questao), "
        "(SELECT x.certa FROM tentativa AS x WHERE x.questao = q.questao "
        "ORDER BY x.numero DESC LIMIT 1), "
        "(SELECT x.certa FROM tentativa AS x WHERE x.questao = q.questao AND x.numero = 1), "
        "(SELECT x.respondida_em FROM tentativa AS x WHERE x.questao = q.questao AND x.numero = 1) "
        "FROM (SELECT DISTINCT questao FROM tentativa) AS q"),
    TEST_DIFERENCA("resumo_item",
                   "SELECT qa.ancestral, q.origem, count(*), count(r.questao), count(r.pc), "
                   "coalesce(sum(r.pc), 0), coalesce(sum(r.n), 0), coalesce(sum(r.c), 0), "
                   "max(r.ultima) FROM questao_ancestral AS qa JOIN questao AS q "
                   "ON q.chave = qa.questao AND " TEST_CONTADA " LEFT JOIN " TEST_POR_QUESTAO
                   " AS r ON r.questao = qa.questao GROUP BY qa.ancestral, q.origem"),
    TEST_DIFERENCA(
        "resumo_principal",
        "SELECT p.item, q.origem, count(*), count(r.questao), count(r.pc), "
        "coalesce(sum(r.pc), 0), count(*) FILTER (WHERE r.uc = 0) FROM questao_item AS p "
        "JOIN questao AS q ON q.chave = p.questao AND " TEST_CONTADA " LEFT JOIN " TEST_POR_QUESTAO
        " AS r ON r.questao = p.questao WHERE p.principal "
        "GROUP BY p.item, q.origem"),
    TEST_DIFERENCA("resumo_cargo",
                   "SELECT c.chave, count(*), count(r.pc), coalesce(sum(r.pc), 0), "
                   "coalesce(sum(r.n), 0) FROM cargo AS c JOIN questao AS q ON " TEST_CONTADA
                   " AND EXISTS (SELECT 1 FROM questao_ancestral AS qa JOIN item_arvore AS t "
                   "ON t.item = qa.ancestral AND t.cargo = c.chave WHERE qa.questao = q.chave) "
                   "LEFT JOIN " TEST_POR_QUESTAO " AS r ON r.questao = q.chave GROUP BY c.chave"),
    TEST_DIFERENCA("resumo_bateria",
                   "SELECT bq.bateria, count(*), count(p.questao), coalesce(sum(p.certa), 0), "
                   "coalesce(sum(p.segundos), 0), min(p.respondida_em), max(p.respondida_em) "
                   "FROM bateria_questao AS bq LEFT JOIN v_bateria_primeira AS p "
                   "ON p.bateria = bq.bateria AND p.questao = bq.questao GROUP BY bq.bateria"),
    TEST_DIFERENCA("resumo_dia",
                   "SELECT c.chave, x.dia, sum(x.r), sum(x.t), sum(x.st), sum(x.m), sum(x.sm) "
                   "FROM cargo AS c JOIN (SELECT p.item, date(t.respondida_em, (SELECT desvio "
                   "FROM v_virada)) AS dia, 1 AS r, t.contexto = 'treino' AS t, "
                   "iif(t.contexto = 'treino', min(t.segundos, 600), 0) AS st, 0 AS m, 0 AS sm "
                   "FROM tentativa AS t JOIN questao_item AS p ON p.questao = t.questao "
                   "AND p.principal UNION ALL SELECT m.item, date(f.estudado_em, (SELECT desvio "
                   "FROM v_virada)), 0, 0, 0, 1, m.segundos FROM material_feito AS f "
                   "JOIN material AS m ON m.chave = f.material WHERE m.segundos IS NOT NULL) AS x "
                   "ON x.item > c.chave || '/' AND x.item < c.chave || '0' "
                   "GROUP BY c.chave, x.dia"),
    TEST_DIFERENCA("resumo_semana",
                   "SELECT qa.ancestral, date(t.respondida_em, (SELECT desvio FROM v_virada), "
                   "'-6 days', 'weekday 1'), count(*), sum(t.certa), "
                   "count(*) FILTER (WHERE t.numero = 1), "
                   "coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0), "
                   "count(*) FILTER (WHERE t.contexto = 'simulado'), "
                   "coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0) "
                   "FROM tentativa AS t JOIN questao AS q ON q.chave = t.questao AND " TEST_CONTADA
                   " JOIN questao_ancestral AS qa ON qa.questao = t.questao JOIN item_arvore AS a "
                   "ON a.item = qa.ancestral AND a.nivel = 1 GROUP BY 1, 2"),
    TEST_DIFERENCA("resumo_virada", "SELECT vira_as FROM v_virada"),
    // A cobertura pela faixa de chaves (o item e, abaixo de uma ligação que não é a uma matéria,
    // cada item dele) e as revisões de cada nota.
    TEST_DIFERENCA("nota_cobertura",
                   "SELECT x.chave, ni.nota, max(x.chave = ni.item) FROM nota_item AS ni "
                   "JOIN item AS i ON i.chave = ni.item JOIN item AS x ON x.chave = i.chave "
                   "OR (i.pai IS NOT NULL AND x.chave > i.chave || '/' "
                   "AND x.chave < i.chave || '0') GROUP BY x.chave, ni.nota"),
    // A matéria de cada item dos blocos pela faixa de chaves, como a v25 achava (o item que saiu
    // do edital, na reimportação sem a crase, inclusive).
    TEST_DIFERENCA("v_bloco_materia",
                   "SELECT bi.data, bi.bloco, m.chave, count(*) * 1.0 / sum(count(*)) "
                   "OVER (PARTITION BY bi.data, bi.bloco) FROM crono_bloco_item AS bi "
                   "JOIN item AS m ON m.pai IS NULL AND (bi.item = m.chave OR "
                   "(bi.item > m.chave || '/' AND bi.item < m.chave || '0')) "
                   "GROUP BY bi.data, bi.bloco, m.chave"),
    TEST_DIFERENCA("resumo_nota",
                   "SELECT nota, count(*), min(revisada_em), max(revisada_em), "
                   "max(versao) FILTER (WHERE id = (SELECT u.id FROM nota_revisao AS u "
                   "WHERE u.nota = r.nota ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)) "
                   "FROM nota_revisao AS r GROUP BY nota"),
    TEST_DIFERENCA("v_tempo_estudo_dia",
                   "SELECT dia, sum(segundos) FROM v_tempo_estudo GROUP BY dia"),
    // As contas da ferramenta (migração 27): o tempo de cada questão; por item, as questões
    // contadas com resposta, a última certa e o tempo; por cargo do item principal e semana, as
    // respostas das questões contadas, cada uma uma vez.
    TEST_DIFERENCA("resumo_questao_tempo",
                   "SELECT questao, sum(segundos) FROM tentativa GROUP BY questao"),
    TEST_DIFERENCA(
        "resumo_item_resposta",
        "SELECT qa.ancestral, count(*), sum(r.uc), sum(r.s) FROM questao_ancestral AS qa "
        "JOIN questao AS q ON q.chave = qa.questao AND " TEST_CONTADA " JOIN (SELECT "
        "questao, sum(segundos) AS s, (SELECT u.certa FROM tentativa AS u WHERE "
        "u.questao = t.questao ORDER BY u.numero DESC LIMIT 1) AS uc FROM tentativa AS t "
        "GROUP BY questao) AS r ON r.questao = qa.questao GROUP BY qa.ancestral"),
    TEST_DIFERENCA(
        "resumo_resposta",
        "SELECT c.chave, date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days', "
        "'weekday 1'), count(DISTINCT t.questao), count(*), sum(t.certa), "
        "count(*) FILTER (WHERE t.numero = 1), "
        "coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0), "
        "coalesce(sum(t.certa) FILTER (WHERE t.numero = (SELECT max(u.numero) FROM "
        "tentativa AS u WHERE u.questao = t.questao)), 0), sum(t.segundos) "
        "FROM cargo AS c JOIN questao_item AS p ON p.principal AND p.item > c.chave || "
        "'/' AND p.item < c.chave || '0' JOIN questao AS q ON q.chave = p.questao AND " TEST_CONTADA
        " JOIN tentativa AS t ON t.questao = p.questao GROUP BY 1, 2"),
    TEST_DIFERENCA("resumo_simulado_dia",
                   "SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), "
                   "count(*), sum(ss.segundos) FROM simulado_sessao AS ss "
                   "JOIN simulado_todos AS s ON s.chave = ss.simulado "
                   "WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL GROUP BY 1, 2"),
    TEST_DIFERENCA("resumo_plano_dia",
                   "SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos) "
                   "FROM crono_bloco_todos AS b LEFT JOIN crono_bloco_feito_todos AS f "
                   "ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave "
                   "WHERE NOT b.adicional GROUP BY b.cargo, b.data"),
    TEST_DIFERENCA("resumo_plano_bateria_dia",
                   "SELECT b.cargo, b.data, sum(coalesce(r.n, 0)), "
                   "sum(coalesce(r.f, 0)), sum(coalesce(r.c, 0)) "
                   "FROM crono_bloco_todos AS b JOIN crono_bloco_bateria_todos AS cb "
                   "ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave "
                   "JOIN bateria_todos AS bt ON bt.chave = cb.bateria "
                   "AND bt.cargo = b.cargo AND bt.excluido_em IS NULL "
                   "LEFT JOIN (SELECT bq.bateria, count(*) AS n, count(p.questao) AS f, "
                   "coalesce(sum(p.certa), 0) AS c FROM bateria_questao AS bq "
                   "LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria "
                   "AND p.questao = bq.questao GROUP BY bq.bateria) AS r "
                   "ON r.bateria = cb.bateria WHERE NOT b.adicional GROUP BY b.cargo, b.data"),
    TEST_DIFERENCA("resumo_revisao_item",
                   "SELECT c.item, count(*) FILTER (WHERE n.excluido_em IS NULL), "
                   "count(*) FILTER (WHERE c.propria AND n.excluido_em IS NULL), "
                   "coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), "
                   "max(r.ultima_em) FROM nota_cobertura AS c LEFT JOIN nota AS n "
                   "ON n.chave = c.nota LEFT JOIN (SELECT nota, count(*) AS revisoes, "
                   "min(revisada_em) AS primeira_em, max(revisada_em) AS ultima_em "
                   "FROM nota_revisao GROUP BY nota) AS r ON r.nota = c.nota GROUP BY c.item"),
    // Os materiais vivos por item e tipo (migração 30).
    TEST_DIFERENCA("resumo_material_item",
                   "SELECT m.item, m.tipo, count(*), count(f.material), "
                   "coalesce(sum(m.segundos), 0), "
                   "coalesce(sum(m.segundos) FILTER (WHERE f.material IS NOT NULL), 0), "
                   "count(*) FILTER (WHERE m.segundos IS NULL) FROM material AS m "
                   "LEFT JOIN material_feito AS f ON f.material = m.chave "
                   "WHERE m.excluido_em IS NULL GROUP BY m.item, m.tipo"),
    ("SELECT 'v_consistencia', (SELECT count(*) FROM v_consistencia AS c WHERE c.respostas IS NOT "
     "coalesce((SELECT count(*) FROM v_tentativa AS t WHERE t.dia = c.data), 0))"),
    // O andamento dos blocos e a conclusão automática (migrações 39 e 50): a conta refeita dos
    // itens (com os objetivos e os que esperam o agente), e
    // a conclusão 'auto' exatamente nos blocos com todos os itens feitos, no instante do último.
    TEST_DIFERENCA("crono_bloco_andamento_todos",
                   "SELECT cargo, data, bloco, count(*), count(feito_em), "
                   "count(*) FILTER (WHERE feito_em IS NULL AND aguardando), max(feito_em), "
                   "count(*) FILTER (WHERE feito_em IS NULL AND tipo = 'objetivo_agente') "
                   "FROM v_bloco_item_todos GROUP BY cargo, data, bloco"),
    ("SELECT 'crono_bloco_feito', (SELECT count(*) FROM crono_bloco_andamento_todos AS a "
     "WHERE (a.feitos = a.itens) IS NOT EXISTS (SELECT 1 FROM crono_bloco_feito_todos AS f "
     "WHERE f.cargo = a.cargo AND f.data = a.data AND f.bloco = a.bloco AND f.por = 'auto' "
     "AND f.concluido_em IS a.ultimo_em)) + (SELECT count(*) FROM crono_bloco_feito_todos AS f "
     "WHERE f.por = 'auto' AND NOT EXISTS (SELECT 1 FROM crono_bloco_andamento_todos AS a "
     "WHERE a.cargo = f.cargo AND a.data = f.data AND a.bloco = f.bloco))"),
};
#define TEST_CONTAS_CERTAS                                                                      \
    "resumo_questao|0\nresumo_item|0\nresumo_principal|0\nresumo_cargo|0\nresumo_bateria|0\n"   \
    "resumo_dia|0\nresumo_semana|0\nresumo_virada|0\nnota_cobertura|0\n"                        \
    "v_bloco_materia|0\nresumo_nota|0\n"                                                        \
    "v_tempo_estudo_dia|0\nresumo_questao_tempo|0\nresumo_item_resposta|0\nresumo_resposta|0\n" \
    "resumo_simulado_dia|0\nresumo_plano_dia|0\nresumo_plano_bateria_dia|0\n"                   \
    "resumo_revisao_item|0\nresumo_material_item|0\nv_consistencia|0\n"                         \
    "crono_bloco_andamento_todos|0\ncrono_bloco_feito|0"

// As linhas de TEST_CONTAS, juntadas.
static Str8 test_contas(Db *db, Arena *arena)
{
    Str8List list = {};
    for (u32 i = 0; i < ARRAY_COUNT(TEST_CONTAS); i++) {
        str8_list_push(arena, &list, test_rows(db, arena, TEST_CONTAS[i]));
    }
    return str8_list_join(arena, &list, S8("\n"));
}

// O plano substitui dias inteiros; as conclusões sobrevivem à troca e podem ficar órfãs.
// Cada passo confere as contas; no oráculo, confere também todas as visões antigas.
static Str8 test_old_views_diff(Db *db, Arena *arena, const Str8List *old);

static void test_plan_accounts(Db *db, Arena *arena, const Str8List *old)
{
    Str8 error = {};
    // O bloco de teoria conclui e reabre pelo material dele (a conclusão é automática).
    for (u32 i = 0; i < 2; i++) {
        CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), i != 1,
                                      S8("2026-11-20 10:00:00"), &error));
        CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
        if (old != nullptr) {
            CHECK_STR8(test_old_views_diff(db, arena, old), S8(""));
        }
    }
    const char *edits[] = {
        "json_set(?1, '$.dias[0].blocos[0].minutos', 55)",
        "json_remove(?1, '$.dias[0].blocos[0]')",
        "json_set(?1, '$.dias[0].blocos', json('[]'))",
        "?1",
    };
    for (u32 i = 0; i < ARRAY_COUNT(edits); i++) {
        Str8 base = test_edit(arena, TEST_EMBED(test_cronograma_data),
                              "json_set(?1, '$.plano.escrito_em', '" NOW "')");
        Str8 plan = test_edit(arena, base, edits[i]);
        CHECK(db_import_cronograma(db, arena, plan, S8(NOW), nullptr, &error));
        if (error.len > 0) {
            fprintf(stderr, "    plano: %.*s\n", (int) error.len, (const char *) error.data);
        }
        CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
        if (old != nullptr) {
            CHECK_STR8(test_old_views_diff(db, arena, old), S8(""));
        }
    }
    const char *writes[] = {
        "INSERT INTO crono_bloco_todos (cargo, data, chave, ordem, tipo, titulo, minutos, "
        "principal, adicional) VALUES ('" C "', '" TODAY "', 'contas', 99, 'teoria', "
        "'Contas', 10, 0, 1)",
        "UPDATE crono_bloco_todos SET adicional = 0 WHERE chave = 'contas'",
        "INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, concluido_em) VALUES ('" C
        "', '" TODAY "', 'contas', '2026-11-20 11:00:00')",
        "UPDATE crono_bloco_todos SET data = '2026-11-21', chave = 'contas-2', minutos = 25 "
        "WHERE chave = 'contas'",
        "UPDATE crono_bloco_feito_todos SET data = '2026-11-21', bloco = 'contas-2' "
        "WHERE bloco = 'contas'",
        "UPDATE crono_bloco_todos SET adicional = 1 WHERE chave = 'contas-2'",
        "DELETE FROM crono_bloco_todos WHERE chave = 'contas-2'",
        "DELETE FROM crono_bloco_feito_todos WHERE bloco = 'contas-2'",
        "UPDATE bateria_todos SET excluido_em = '2026-11-20 12:00:00' "
        "WHERE chave = 'bateria-lp-crase-concordancia'",
        "UPDATE bateria_todos SET excluido_em = NULL WHERE chave = 'bateria-lp-crase-concordancia'",
    };
    for (u32 i = 0; i < ARRAY_COUNT(writes); i++) {
        CHECK_STR8(test_exec(db, arena, writes[i]), S8(""));
        CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
        if (old != nullptr) {
            CHECK_STR8(test_old_views_diff(db, arena, old), S8(""));
        }
    }
}

// O que se escreve no banco por todos os caminhos que mexem nas contas: respostas de treino, numa
// bateria e fora, e de simulado; a questão que deixa de contar, volta, muda de origem e de ligações
// (a principal inclusive); a bateria que muda de questões; o material estudado, desmarcado, com a
// duração e o item mudados; a virada do dia; o edital reimportado sem um assunto e com ele de novo.
// Depois de cada passo, as contas guardadas são as refeitas do zero. Responder uma questão da
// bateria de um bloco com os materiais estudados não conclui o bloco nem por um instante: o resumo
// da bateria é refeito no lugar, e o andamento não o vê sumir no meio (o diário ganhava "concluiu"
// e "reabriu" a cada primeira resposta).
TEST(test_bloco_sem_conclusao_falsa)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    ASSERT(db != nullptr);
    Str8 error = {};
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2026-11-20 09:30:00"),
                                  &error));
    CHECK(db_set_material_studied(db, arena, S8("lp-concordancia-verbal-video"), true,
                                  S8("2026-11-20 09:40:00"), &error));
    i64 before = 0;
    CHECK(db_query_i64(db->conn, arena, "SELECT coalesce(max(id), 0) FROM mudanca", "", &before,
                       &error));
    test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 10:00:00");
    i64 flips = -1;
    CHECK(db_query_i64(db->conn, arena,
                       str8_to_cstr(arena, str8_fmt(arena,
                                                    "SELECT count(*) FROM mudanca WHERE id > %lld "
                                                    "AND dominio = 'cronograma' AND acao IN "
                                                    "('concluiu', 'reabriu')",
                                                    (long long) before)),
                       "", &flips, &error));
    CHECK_EQ_INT(flips, 0);
    i64 done = -1;
    CHECK(db_query_i64(db->conn, arena,
                       "SELECT count(*) FROM crono_bloco_feito WHERE bloco = 'lp-crase-questoes'",
                       "", &done, &error));
    CHECK_EQ_INT(done, 0);
    // A segunda (a última) conclui, uma vez.
    test_answer(db, arena, "lp-concordancia-02", "certo", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 10:01:00");
    CHECK(db_query_i64(db->conn, arena,
                       str8_to_cstr(arena, str8_fmt(arena,
                                                    "SELECT count(*) FROM mudanca WHERE id > %lld "
                                                    "AND dominio = 'cronograma' AND acao = "
                                                    "'concluiu'",
                                                    (long long) before)),
                       "", &flips, &error));
    CHECK_EQ_INT(flips, 1);
    db_close(db);
    arena_destroy(arena);
}

TEST(test_contas_prontas)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    test_plan_accounts(db, arena, nullptr);
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    // Respostas: na bateria (a primeira e a repetição), no treino livre, de madrugada (o dia de
    // estudo anterior), e de simulado (a sessão sem chave estrangeira, como a entrega grava).
    test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 09:00:00");
    test_answer(db, arena, "lp-crase-01", "A", 700, "bateria-lp-crase-concordancia",
                "2026-11-21 02:30:00");
    test_answer(db, arena, "lp-concordancia-02", "certo", 15, "", "2026-11-21 03:59:59");
    test_answer(db, arena, "rl-regra-de-tres-03", "B", 90, "", "2026-11-22 04:00:00");
    test_answer(db, arena, "ce-principios-05", "A", 30, "", "2026-11-23 20:00:00");
    CHECK_STR8(
        test_exec(db, arena,
                  "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, "
                  "contexto, sessao, respondida_em) SELECT 'ce-inexigibilidade-04', 1, "
                  "(SELECT coalesce(max(numero), 0) + 1 FROM tentativa "
                  "WHERE questao = 'ce-inexigibilidade-04'), 'A', 1, 50, 'simulado', 77, "
                  "'2026-11-23 10:00:00'"),
        S8(""));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    // A questão sai das contas (suspensa, excluída), volta, a candidata passa a contar, e uma muda
    // de origem.
    const char *passos[] = {
        "UPDATE questao SET estado = 'suspensa' WHERE chave = 'lp-crase-01'",
        "UPDATE questao SET estado = 'validada' WHERE chave = 'lp-crase-01'",
        "UPDATE questao SET excluido_em = '2026-11-23 11:00:00' WHERE chave = "
        "'rl-regra-de-tres-03'",
        "UPDATE questao SET estado = 'validada', validacao = 'conferida', validada_em = "
        "'2026-11-23' WHERE chave = 'ce-candidata-06'",
        "UPDATE questao SET origem = 'adaptada', fonte = 'prova de 2024' "
        "WHERE chave = 'lp-concordancia-02'",
        // As ligações: uma a mais (outra matéria), e a principal trocada de item.
        "INSERT INTO questao_item (questao, item, ordem, principal) VALUES ('lp-crase-01', '" C
        "/raciocinio-logico/aritmetica/regra-de-tres', 1, 0)",
        "UPDATE questao_item SET principal = 0 WHERE questao = 'lp-crase-01' AND item = '" CRASE
        "'",
        "UPDATE questao_item SET principal = 1 WHERE questao = 'lp-crase-01' AND item = '" C
        "/raciocinio-logico/aritmetica/regra-de-tres'",
        "DELETE FROM questao_item WHERE questao = 'lp-crase-01' AND item = '" CRASE "'",
        // A bateria muda de questões.
        "INSERT INTO bateria_questao (bateria, questao, ordem) VALUES "
        "('bateria-lp-crase-concordancia', 'ce-principios-05', 3)",
        "DELETE FROM bateria_questao WHERE bateria = 'bateria-lp-crase-concordancia' "
        "AND questao = 'lp-concordancia-02'",
    };
    for (u32 i = 0; i < ARRAY_COUNT(passos); i++) {
        CHECK_STR8(test_exec(db, arena, passos[i]), S8(""));
        Str8 contas = test_contas(db, arena);
        CHECK_STR8(contas, S8(TEST_CONTAS_CERTAS));
        if (!str8_equal(contas, S8(TEST_CONTAS_CERTAS))) {
            fprintf(stderr, "    passo %u: %s\n", i, passos[i]);
        }
    }
    test_answer(db, arena, "ce-principios-05", "B", 20, "bateria-lp-crase-concordancia",
                "2026-11-23 21:00:00");
    test_answer(db, arena, "ce-candidata-06", "errado", 25, "", "2026-11-23 21:05:00");
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    // As notas: a cobertura (uma nota ligada a um assunto e a um tópico dele, que se sobrepõem;
    // uma ligada à matéria, que cobre só ela), as revisões marcadas e desfeitas pelo dono e as
    // ligações que mudam.
    static const char notes[] =
        "{\"formato\":\"concurseiro-notas\",\"versao\":1,\"lote\":{\"chave\":\"notas-contas\","
        "\"autor\":\"claude\",\"escrito_em\":\"2026-11-19 13:00:00\"},\"notas\":["
        "{\"chave\":\"nota-assunto\",\"tipo\":\"base\",\"titulo\":\"Concordância\",\"itens\":["
        "{\"item\":\"" LP "/concordancia-regencia-crase\",\"principal\":true},"
        "{\"item\":\"" CRASE "\"}],\"markdown\":\"# Concordância\\n\\nTexto.\"},"
        "{\"chave\":\"nota-crase\",\"tipo\":\"base\",\"titulo\":\"Crase\",\"itens\":["
        "{\"item\":\"" CRASE "\",\"principal\":true}],\"markdown\":\"# Crase\\n\\nTexto.\"},"
        "{\"chave\":\"nota-materia\",\"tipo\":\"resumo\",\"titulo\":\"Português\",\"itens\":["
        "{\"item\":\"" LP "\",\"principal\":true}],\"markdown\":\"# Português\\n\\nTexto.\"}]}";
    CHECK(db_import_notas(db, arena, str8_cstr(notes), nullptr, 0, S8(NOW), nullptr, &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), sum(propria) FROM nota_cobertura "
                         "WHERE nota = 'nota-assunto' AND item = '" CRASE "'"),
               S8("1|1"));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    i64 review = 0;
    CHECK(db_mark_note_reviewed(db, arena, S8("nota-assunto"), 1, S8("2026-11-20 10:00:00"),
                                &review, &error));
    CHECK(db_mark_note_reviewed(db, arena, S8("nota-crase"), 1, S8("2026-11-21 11:00:00"), &review,
                                &error));
    CHECK(db_mark_note_reviewed(db, arena, S8("nota-assunto"), 1, S8("2026-11-21 10:00:00"),
                                &review, &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    CHECK(db_unmark_note_reviewed(db, arena, review, &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT notas, proprias, revisoes, notas_revisadas FROM v_revisao_item "
                         "WHERE chave = '" CRASE "'"),
               S8("2|2|2|2"));
    const char *ligacoes[] = {
        "DELETE FROM nota_item WHERE nota = 'nota-assunto' AND item = '" CRASE "'",
        "UPDATE nota_item SET item = '" LP
        "/concordancia-regencia-crase' WHERE nota = 'nota-crase'",
        "INSERT INTO nota_item (nota, item, ordem, principal) VALUES ('nota-materia', '" CRASE
        "', 1, 0)",
        "UPDATE nota_revisao SET nota = 'nota-materia' WHERE nota = 'nota-crase'",
        "UPDATE nota_revisao SET revisada_em = '2026-11-22 12:00:00' WHERE nota = 'nota-materia'",
        "UPDATE nota SET excluido_em = '2026-11-23 12:00:00' WHERE chave = 'nota-assunto'",
        "UPDATE nota SET excluido_em = NULL WHERE chave = 'nota-assunto'",
    };
    for (u32 i = 0; i < ARRAY_COUNT(ligacoes); i++) {
        CHECK_STR8(test_exec(db, arena, ligacoes[i]), S8(""));
        Str8 contas = test_contas(db, arena);
        CHECK_STR8(contas, S8(TEST_CONTAS_CERTAS));
        if (!str8_equal(contas, S8(TEST_CONTAS_CERTAS))) {
            fprintf(stderr, "    ligação %u: %s\n", i, ligacoes[i]);
        }
    }
    // Os materiais: estudado, desmarcado, estudado de novo, e o estudado muda de duração e de item.
    Str8 material = test_rows(db, arena,
                              "SELECT chave FROM material WHERE segundos IS NOT NULL "
                              "AND excluido_em IS NULL ORDER BY chave LIMIT 1");
    CHECK(material.len > 0);
    CHECK(db_set_material_studied(db, arena, material, true, S8("2026-11-22 01:00:00"), &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    CHECK(db_set_material_studied(db, arena, material, false, S8("2026-11-22 01:10:00"), &error));
    CHECK(db_set_material_studied(db, arena, material, true, S8("2026-11-22 18:00:00"), &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    Str8 move = str8_fmt(arena,
                         "UPDATE material SET segundos = segundos + 60, item = '" C
                         "/raciocinio-logico/aritmetica' WHERE chave = '%.*s'",
                         (int) material.len, (const char *) material.data);
    CHECK_STR8(test_exec(db, arena, str8_to_cstr(arena, move)), S8(""));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    // O estudado excluído pelo dono e de volta, com outro tipo, sem duração, e apagado de vez.
    CHECK(db_delete_material(db, arena, material, (Str8) {}, S8("2026-11-22 19:00:00"), &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    CHECK(db_restore_material(db, arena, material, &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    Str8 alvo = str8_fmt(arena, "CREATE TEMP TABLE alvo AS SELECT '%.*s' AS chave",
                         (int) material.len, (const char *) material.data);
    CHECK_STR8(test_exec(db, arena, str8_to_cstr(arena, alvo)), S8(""));
    const char *mudancas[] = {
        "UPDATE material SET tipo = 'outro', youtube = NULL WHERE chave = (SELECT chave FROM alvo)",
        "UPDATE material SET segundos = NULL WHERE chave = (SELECT chave FROM alvo)",
        ("UPDATE material_feito SET material = material || '-x' "
         "WHERE material = (SELECT chave FROM alvo)"),
        "UPDATE material_feito SET material = (SELECT chave FROM alvo) WHERE material GLOB '*-x'",
        "DELETE FROM material WHERE chave = (SELECT chave FROM alvo)",
        "DROP TABLE alvo",
    };
    for (u32 i = 0; i < ARRAY_COUNT(mudancas); i++) {
        CHECK_STR8(test_exec(db, arena, mudancas[i]), S8(""));
        Str8 contas = test_contas(db, arena);
        CHECK_STR8(contas, S8(TEST_CONTAS_CERTAS));
        if (!str8_equal(contas, S8(TEST_CONTAS_CERTAS))) {
            fprintf(stderr, "    material %u: %s\n", i, mudancas[i]);
        }
    }
    // A virada do dia: o dia e a semana de estudo de tudo mudam (as respostas das 02:30 e 03:59 são
    // do dia anterior com a virada às 04:00, e passam para o dia do calendário à meia-noite), e
    // voltam.
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("04:00"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT vira_as FROM resumo_virada"), S8("04:00"));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    i64 before = 0;
    CHECK(db_query_i64(db->conn, arena,
                       "SELECT segundos FROM v_tempo_estudo_dia WHERE dia = '2026-11-20'", "contas",
                       &before, &error));
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("00:00"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT vira_as FROM resumo_virada"), S8("00:00"));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    i64 after = 0;
    CHECK(db_query_i64(db->conn, arena,
                       "SELECT segundos FROM v_tempo_estudo_dia WHERE dia = '2026-11-20'", "contas",
                       &after, &error));
    CHECK(after < before);
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("11:59"), &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    CHECK_STR8(test_exec(db, arena, "DELETE FROM configuracao WHERE chave = 'dia_vira_as'"),
               S8(""));
    CHECK_STR8(test_rows(db, arena, "SELECT vira_as FROM resumo_virada"), S8("00:00"));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    // O edital reimportado sem o assunto da crase (os itens saem, as ligações ficam guardadas e
    // deixam de contar) e de novo com ele.
    Str8 without = test_edit(arena, TEST_EMBED(test_edital_data),
                             "json_remove(?1, '$.materias[0].itens[4].itens[2]')");
    CHECK(db_import_edital(db, arena, without, nullptr, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM item WHERE chave = '" CRASE "'"),
               S8("0"));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    // As visões que leem as contas, sobre o resultado: o acerto da crase conta a resposta certa das
    // 09:00 (a primeira) e a errada das 02:30 (a repetição, só em "todas").
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT questoes, feitas, primeiras_certas, tentativas FROM v_questao_item "
                  "WHERE chave = '" C "/raciocinio-logico/aritmetica/regra-de-tres'"),
        S8("1|1|1|2"));
    db_close(db);
    arena_destroy(arena);
}

// As colunas da visão `name`, pelo nome e na ordem dela, entre aspas e separadas por vírgula.
static Str8 test_view_columns(Db *db, Arena *arena, Str8 name)
{
    return test_rows(
        db, arena,
        str8_to_cstr(arena, str8_fmt(arena,
                                     "SELECT group_concat('\"' || name || '\"', ',' ORDER BY cid) "
                                     "FROM pragma_table_info('%.*s')",
                                     (int) name.len, (const char *) name.data)));
}

// A visão `name` inteira nas colunas `columns` (test_view_columns), ordenada por todas elas: uma
// visão de hoje com colunas novas no fim se compara com a antiga nas colunas que a antiga tinha.
static Str8 test_view_dump(Db *db, Arena *arena, Str8 name, Str8 columns)
{
    Str8List order = {};
    u64 count = 1;
    for (u64 i = 0; i < columns.len; i++) {
        count += columns.data[i] == ',';
    }
    for (u64 c = 1; c <= count; c++) {
        str8_list_push(arena, &order, str8_fmt(arena, "%llu", (unsigned long long) c));
    }
    Str8 by = str8_list_join(arena, &order, S8(","));
    return test_rows(db, arena,
                     str8_to_cstr(arena, str8_fmt(arena, "SELECT %.*s FROM %.*s ORDER BY %.*s",
                                                  (int) columns.len, (const char *) columns.data,
                                                  (int) name.len, (const char *) name.data,
                                                  (int) by.len, (const char *) by.data)));
}

// O preenchimento da migração 26 num banco com respostas: o gerador do volume (a escala mínima,
// 1200 respostas) num banco na versão 24; aberto pelo programa, ele migra (com a cópia antes), as
// contas guardadas são as refeitas do zero e cada visão que a migração reescreveu dá o mesmo
// resultado de antes, linha por linha (ordenada por todas as colunas).
TEST(test_contas_migracao)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "contas-migracao");
    test_remove_db(arena, path);
    Str8 error = {};
    Db_Schema v24 = {.migrations = DB_MIGRATIONS, .count = 24};
    Db *db = db_open_schema(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, &v24, nullptr,
                            &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(vol_generate(db, arena, vol_scale("minima"), nullptr, nullptr, &error));
    // A virada declarada: a migração 37 muda só o padrão dela (04:00 → meia-noite), e as visões
    // comparadas dependem do dia de estudo.
    CHECK_STR8(test_exec(db, arena,
                         "INSERT INTO configuracao (chave, valor) VALUES ('dia_vira_as', '04:00')"),
               S8(""));
    static const char *const views[] = {
        "v_tempo_estudo",
        "v_questao",
        "v_questao_item",
        "v_acervo",
        "v_bateria",
        "v_bloco",
        "v_acerto_semana",
        "v_tentativa",
        "v_consistencia",
        "v_ritmo",
        "v_preparacao",
        "v_ponto_critico",
        "v_nota",
        "v_material",
        "v_material_topico",
        "v_revisao_item",
        "v_dia",
        "v_topico",
        "v_sequencia",
        "v_questao_para_rever",
        "v_bloco_materia",
        "v_cobertura_notas",
        "v_nota_item",
        "v_andamento_materia",
        "v_simulado",
        "v_material_materia",
    };
    // As colunas de cada visão na v24: as de hoje podem ter colunas novas no fim (v_nota.palavras).
    Str8 columns[ARRAY_COUNT(views)] = {};
    Str8 before[ARRAY_COUNT(views)] = {};
    for (u32 i = 0; i < ARRAY_COUNT(views); i++) {
        columns[i] = test_view_columns(db, arena, str8_cstr(views[i]));
        before[i] = test_view_dump(db, arena, str8_cstr(views[i]), columns[i]);
        CHECK(before[i].len > 0 || strcmp(views[i], "v_ponto_critico") == 0);
    }
    db_close(db);
    // Até a 38: as contas prontas (migrações 26 a 31) dão o resultado das visões de antes. A 39
    // muda a regra da conclusão de propósito (automática, pelos itens), com testes próprios
    // (test_contas_prontas, test_crono_auto_done).
    Db_Schema v38 = {.migrations = DB_MIGRATIONS, .count = 38};
    db = db_open_schema(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, &v38, nullptr,
                        &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        test_remove_db(arena, path);
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("38"));
    CHECK_STR8(test_rows(db, arena, "SELECT sum(tentativas) FROM resumo_questao"), S8("1200"));
    for (u32 i = 0; i < ARRAY_COUNT(views); i++) {
        Str8 after = test_view_dump(db, arena, str8_cstr(views[i]), columns[i]);
        CHECK_STR8(after, before[i]);
        if (!str8_equal(after, before[i])) {
            fprintf(stderr, "    visão diferente: %s\n", views[i]);
        }
    }
    db_close(db);
    // Até a última: as contas prontas, a conclusão automática inclusa, batem com as refeitas.
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        test_remove_db(arena, path);
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_contas(db, arena), S8(TEST_CONTAS_CERTAS));
    db_close(db);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// ---- As visões antigas como oráculo ------------------------------------------------------------

// As visões v_* do esquema 24, o último antes das contas prontas (as migrações 25, 26 e 27
// reescreveram as visões sobre elas), como instruções CREATE TEMP VIEW o_v_* (as referências entre
// elas também com o_): a definição de cada indicador como era, refeita das tabelas a cada leitura.
static Str8List test_old_views(Arena *arena)
{
    Str8List out = {};
    Str8 error = {};
    Db_Schema v24 = {.migrations = DB_MIGRATIONS, .count = 24};
    Db *db = db_open_schema(arena, S8(":memory:"), &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, &v24,
                            nullptr, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        return out;
    }
    sqlite3_stmt *stmt = nullptr;
    CHECK(sqlite3_prepare_v3(
              db->conn, "SELECT sql FROM sqlite_schema WHERE type = 'view' AND name GLOB 'v_*'", -1,
              0, &stmt, nullptr) == SQLITE_OK);
    Str8 prefix = S8("CREATE VIEW ");
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Str8 body = str8_skip(db_column_view(stmt, 0), prefix.len);
        if (str8_starts_with(body, S8("v_mudanca "))) {
            // A migração 46 tirou do diário o detalhe das respostas, que a visão monta da
            // tentativa: a antiga lê o diário cru. A prova dessa troca é test_diario_leve.
            continue;
        }
        if (str8_starts_with(body, S8("v_meta_simulado "))) {
            // A migração 49 passou a meta do dono para a personalização (a tabela meta_simulado
            // saiu): a antiga não tem o que ler. A prova da passagem é test_personalizacao_meta.
            continue;
        }
        Str8List parts = {};
        str8_list_push(arena, &parts, S8("CREATE TEMP VIEW "));
        u64 start = 0;
        for (u64 i = 0; i < body.len; i++) {
            u8 c = body.data[i];
            if (c == '\'') { // um literal ('' dentro dele são duas aspas seguidas: o mesmo laço)
                for (i++; i < body.len && body.data[i] != '\''; i++) {
                }
                continue;
            }
            u8 before = i > 0 ? body.data[i - 1] : ' ';
            bool word = (before >= 'a' && before <= 'z') || (before >= 'A' && before <= 'Z') ||
                        (before >= '0' && before <= '9') || before == '_';
            if (c == 'v' && i + 1 < body.len && body.data[i + 1] == '_' && !word) {
                str8_list_push(arena, &parts, str8_substr(body, start, i));
                str8_list_push(arena, &parts, S8("o_"));
                start = i;
            }
        }
        str8_list_push(arena, &parts, str8_substr(body, start, body.len));
        Str8 view = str8_list_join(arena, &parts, S8(""));
        // A virada sem a preferência: a migração 37 trocou o padrão (04:00 → meia-noite), uma
        // mudança da regra e não das contas; o oráculo segue o padrão de hoje.
        Str8 turn = S8("'04:00') AS vira_as");
        u64 at = str8_find(view, turn, 0);
        if (at < view.len) {
            view = str8_fmt(arena, "%.*s'00:00') AS vira_as%.*s", (int) at,
                            (const char *) view.data, (int) (view.len - at - turn.len),
                            (const char *) view.data + at + turn.len);
        }
        str8_list_push(arena, &out, view);
    }
    sqlite3_finalize(stmt);
    db_close(db);
    return out;
}

// As visões v_* de hoje que não dão, linha por linha, o mesmo que as antigas (test_old_views) sobre
// as tabelas do banco, separadas por espaço ("" quando todas dão o mesmo). As antigas existem só
// durante a conta (a importação de outro cargo copia as visões para TEMP e as apaga na volta).
static Str8 test_old_views_diff(Db *db, Arena *arena, const Str8List *old)
{
    for (Str8Node *n = old->first; n != nullptr; n = n->next) {
        CHECK_STR8(test_exec(db, arena, str8_to_cstr(arena, n->string)), S8(""));
    }
    Str8 names = test_rows(db, arena,
                           "SELECT substr(t.name, 3) FROM temp.sqlite_schema AS t "
                           "JOIN main.sqlite_schema AS m ON m.name = substr(t.name, 3) "
                           "AND m.type = 'view' WHERE t.type = 'view' AND t.name GLOB 'o_v_*' "
                           "ORDER BY 1");
    Str8List diff = {};
    u32 compared = 0;
    for (u64 at = 0; at < names.len; compared++) {
        u64 end = str8_find(names, S8("\n"), at);
        end = end < names.len ? end : names.len;
        Str8 name = str8_substr(names, at, end);
        at = end + 1;
        Str8 old_name = str8_fmt(arena, "o_%.*s", (int) name.len, (const char *) name.data);
        Str8 columns = test_view_columns(db, arena, old_name);
        if (str8_equal(name, S8("v_crono_dia_json"))) {
            // A migração 64 acrescenta partes explícitas ao JSON. Os metadados continuam iguais;
            // test_plan_v2_study confere o conteúdo exportado com as partes e a volta.
            // Cada valor que o JSON antigo tinha permanece no mesmo caminho; só campos novos
            // (as partes) podem aparecer. A comparação dos metadados abaixo confere os dias.
            CHECK_STR8(test_rows(db, arena,
                                 "SELECT count(*) FROM o_v_crono_dia_json AS o "
                                 "JOIN v_crono_dia_json AS n ON n.data = o.data "
                                 "WHERE EXISTS (SELECT 1 FROM json_tree(o.json) AS j "
                                 "WHERE j.type NOT IN ('object', 'array') "
                                 "AND json_extract(n.json, j.fullkey) IS NOT j.atom)"),
                       S8("0"));
            columns = S8("\"data\",\"plano\",\"autor\",\"importado_em\"");
        }

        Str8 now = test_view_dump(db, arena, name, columns);
        Str8 before = test_view_dump(db, arena, old_name, columns);
        if (!str8_equal(now, before)) {
            str8_list_push(arena, &diff, name);
            fprintf(stderr, "    %.*s hoje:\n%.*s\n    antes:\n%.*s\n", (int) name.len,
                    (const char *) name.data, (int) MIN(now.len, 1500u), (const char *) now.data,
                    (int) MIN(before.len, 1500u), (const char *) before.data);
        }
    }
    CHECK(compared >= 50);
    // As contagens diretas da carga também preservam as definições antigas.
    Db_Evolution evolution = {};
    Str8 error = {};
    CHECK(db_load_evolution(db, arena, S8("2026-11-23"), 0, &evolution, &error));
    CHECK_STR8(
        str8_fmt(arena, "%u|%u", evolution.totals.notes_reviewed, evolution.totals.simulados),
        test_rows(db, arena,
                  "SELECT (SELECT count(*) FROM o_v_nota WHERE revisoes > 0), "
                  "(SELECT count(*) FROM o_v_simulado_sessao)"));
    Str8 drops = test_rows(db, arena,
                           "SELECT group_concat('DROP VIEW temp.' || name, ';') "
                           "FROM temp.sqlite_schema WHERE type = 'view' AND name GLOB 'o_v_*'");
    CHECK_STR8(test_exec(db, arena, str8_to_cstr(arena, drops)), S8(""));
    return str8_list_join(arena, &diff, S8(" "));
}

// Depois de um passo: as contas guardadas são as refeitas do zero e as visões são as antigas.
#define TEST_ORACULO(passo)                                                                  \
    do {                                                                                     \
        Str8 oraculo_contas = test_contas(db, arena);                                        \
        Str8 oraculo_visoes = test_old_views_diff(db, arena, &old);                          \
        CHECK_STR8(oraculo_contas, S8(TEST_CONTAS_CERTAS));                                  \
        CHECK_STR8(oraculo_visoes, S8(""));                                                  \
        if (!str8_equal(oraculo_contas, S8(TEST_CONTAS_CERTAS)) || oraculo_visoes.len > 0) { \
            fprintf(stderr, "    passo: %s\n", passo);                                       \
        }                                                                                    \
    } while (0)

// Os caminhos de escrita pelo programa, cada um seguido do oráculo: as respostas de treino e de
// simulado (pelo app: iniciar, responder, entregar, resetar e refazer), a reimportação das
// questões (estado, versão nova com as ligações mudadas, a que sai e a que volta), as notas
// (importação, revisões, versão nova com outra ligação, a que sai), os materiais (estudado,
// duração e item mudados pela reimportação, o que sai), a virada do dia, o edital reimportado sem
// um assunto e sem uma matéria (e de volta), um segundo cargo com uma questão ligada aos dois e as
// visões lidas com ele em uso; e os dados estranhos: questão sem item, ligada a um item que não
// existe, e a tentativa de uma versão antiga.
TEST(test_contas_oraculo)
{
    Arena *arena = arena_create(0);
    Str8List old = test_old_views(arena);
    CHECK(old.count >= 50);
    Db *db = test_open_full(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    test_plan_accounts(db, arena, &old);
    TEST_ORACULO("o banco de exemplo");
    test_answer(db, arena, "lp-crase-01", "C", 40, "bateria-lp-crase-concordancia",
                "2026-11-20 09:00:00");
    test_answer(db, arena, "lp-concordancia-02", "errado", 30, "bateria-lp-crase-concordancia",
                "2026-11-20 09:05:00");
    test_answer(db, arena, "lp-crase-01", "A", 700, "", "2026-11-21 02:30:00");
    test_answer(db, arena, "rl-regra-de-tres-03", "B", 90, "", "2026-11-21 10:00:00");
    TEST_ORACULO("respostas de treino");
    Db_SimuladoSession s = {};
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-22 09:00:00"), &s, &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("lp-crase-01"), S8("C"), true, S8("media"), 50,
                             S8("2026-11-22 09:10:00"), &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("rl-regra-de-tres-03"), S8("A"), false, (Str8) {},
                             45, S8("2026-11-22 09:16:00"), &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("ce-principios-05"), S8("B"), false, (Str8) {}, 20,
                             S8("2026-11-22 09:20:00"), &error));
    TEST_ORACULO("simulado em andamento");
    Db_SimuladoRun run = {};
    CHECK(db_simulado_deliver(db, arena, s.id, false, S8("2026-11-22 09:45:00"), &run, &error));
    TEST_ORACULO("simulado entregue");
    CHECK(db_simulado_discard(db, arena, s.id, S8("2026-11-23 08:30:00"), &error));
    TEST_ORACULO("simulado resetado");
    CHECK(
        db_simulado_start(db, arena, S8("simulado-curto"), S8("2026-11-23 09:00:00"), &s, &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("lp-concordancia-02"), S8("certo"), false,
                             (Str8) {}, 30, S8("2026-11-23 09:12:00"), &error));
    CHECK(db_simulado_deliver(db, arena, s.id, true, S8("2026-11-23 10:30:00"), &run, &error));
    TEST_ORACULO("simulado refeito, entregue pelo tempo");

    // As questões reimportadas: a candidata validada (só o estado), uma com versão nova e o item
    // principal trocado (mais uma ligação), e a candidata que sai e depois volta.
    Str8 json = TEST_EMBED(test_questoes_data);
    Str8 v2 = test_edit(arena, json,
                        "json_set(?1, '$.lote.escrito_em', '2026-11-23 11:00:00', "
                        "'$.questoes[5].estado', 'validada', '$.questoes[5].validacao', "
                        "'Conferida.', '$.questoes[5].validada_em', '2026-11-23', "
                        "'$.questoes[0].enunciado', 'Assinale a frase com a crase correta.', "
                        "'$.questoes[0].itens', json_array('" C
                        "/raciocinio-logico/aritmetica/regra-de-tres', '" CRASE "'))");
    CHECK_STR8(test_import(db, arena, v2, "2026-11-23 11:30:00"), S8("0 2 4 0 0 0 0"));
    TEST_ORACULO("questões: estado e versão nova");
    test_answer(db, arena, "ce-candidata-06", "certo", 25, "", "2026-11-23 12:00:00");
    test_answer(db, arena, "lp-crase-01", "C", 35, "", "2026-11-23 12:05:00");
    TEST_ORACULO("respostas depois da versão nova");
    Str8 sem = test_edit(arena, v2,
                         "json_set(json_remove(?1, '$.questoes[5]'), '$.lote.escrito_em', "
                         "'2026-11-23 12:30:00', '$.apagar', "
                         "json('{\"questoes\":[\"ce-candidata-06\"]}'))");
    CHECK_STR8(test_import(db, arena, sem, "2026-11-23 13:00:00"), S8("0 0 5 1 0 0 0"));
    TEST_ORACULO("questão apagada");
    Str8 volta = test_edit(arena, v2, "json_set(?1, '$.lote.escrito_em', '2026-11-23 13:30:00')");
    CHECK_STR8(test_import(db, arena, volta, "2026-11-23 14:00:00"), S8("1 0 5 0 0 0 0"));
    TEST_ORACULO("questão recriada");

    // As notas: a cobertura e as revisões, a versão nova com outra ligação, a nota que sai.
    static const char notes[] =
        "{\"formato\":\"concurseiro-notas\",\"versao\":1,\"lote\":{\"chave\":\"notas-oraculo\","
        "\"autor\":\"claude\",\"escrito_em\":\"2026-11-19 13:00:00\"},\"notas\":["
        "{\"chave\":\"nota-assunto\",\"tipo\":\"base\",\"titulo\":\"Concordância\",\"itens\":["
        "{\"item\":\"" LP "/concordancia-regencia-crase\",\"principal\":true},"
        "{\"item\":\"" CRASE "\"}],\"markdown\":\"# Concordância\\n\\nTexto.\"},"
        "{\"chave\":\"nota-crase\",\"tipo\":\"base\",\"titulo\":\"Crase\",\"itens\":["
        "{\"item\":\"" CRASE "\",\"principal\":true}],\"markdown\":\"# Crase\\n\\nTexto.\"},"
        "{\"chave\":\"nota-materia\",\"tipo\":\"resumo\",\"titulo\":\"Português\",\"itens\":["
        "{\"item\":\"" LP "\",\"principal\":true}],\"markdown\":\"# Português\\n\\nTexto.\"}]}";
    CHECK(db_import_notas(db, arena, str8_cstr(notes), nullptr, 0, S8("2026-11-23 14:30:00"),
                          nullptr, &error));
    i64 review = 0;
    CHECK(db_mark_note_reviewed(db, arena, S8("nota-assunto"), 1, S8("2026-11-23 15:00:00"),
                                &review, &error));
    CHECK(db_mark_note_reviewed(db, arena, S8("nota-crase"), 1, S8("2026-11-23 15:05:00"), &review,
                                &error));
    TEST_ORACULO("notas e revisões");
    Str8 notes2 = test_edit(arena, str8_cstr(notes),
                            "json_set(json_remove(?1, '$.notas[2]'), '$.lote.escrito_em', "
                            "'2026-11-23 15:30:00', '$.notas[1].itens[0].item', '" C
                            "/raciocinio-logico/aritmetica', '$.apagar', "
                            "json('[\"nota-materia\"]'))");
    CHECK(
        db_import_notas(db, arena, notes2, nullptr, 0, S8("2026-11-23 16:00:00"), nullptr, &error));
    TEST_ORACULO("notas: versão nova e a que sai");

    // Os materiais: estudados, a duração e o item mudados pela reimportação, o que sai.
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2026-11-23 02:00:00"),
                                  &error));
    CHECK(db_set_material_studied(db, arena, S8("ce-principios-video"), true,
                                  S8("2026-11-23 16:30:00"), &error));
    TEST_ORACULO("materiais estudados");
    Str8 materials = test_edit(arena, TEST_EMBED(test_materiais_data),
                               "json_set(?1, '$.lote.escrito_em', '2026-11-23 16:40:00', "
                               "'$.materiais[0].duracao', '40:00', '$.materiais[0].item', '" LP
                               "/concordancia-regencia-crase', '$.materiais[5]', "
                               "json('{\"chave\":\"ce-atos-video\",\"apagar\":true}'))");
    CHECK(db_import_materiais(db, arena, materials, S8("2026-11-23 17:00:00"), nullptr, &error));
    TEST_ORACULO("materiais reimportados");
    CHECK(db_delete_material(db, arena, S8("ce-principios-video"), (Str8) {},
                             S8("2026-11-23 17:10:00"), &error));
    TEST_ORACULO("material estudado excluído pelo dono");

    // A virada do dia.
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("00:00"), &error));
    TEST_ORACULO("virada à meia-noite");
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("05:30"), &error));
    TEST_ORACULO("virada às 05:30");

    // O edital reimportado sem um assunto e sem uma matéria, e de volta.
    Str8 edital = TEST_EMBED(test_edital_data);
    Str8 menos =
        test_edit(arena, edital, "json_remove(?1, '$.materias[2]', '$.materias[0].itens[4]')");
    CHECK(db_import_edital(db, arena, menos, nullptr, &error));
    TEST_ORACULO("edital sem um assunto e sem uma matéria");
    CHECK(db_import_edital(db, arena, edital, nullptr, &error));
    TEST_ORACULO("edital de volta");

    // Um segundo cargo, com uma questão ligada aos dois; as visões com ele em uso, e de volta.
    Str8 outro = test_edit(arena, edital, "json_set(?1, '$.cargo.chave', 'outro-cargo')");
    CHECK(db_import_edital(db, arena, outro, nullptr, &error));
    CHECK_STR8(test_exec(db, arena,
                         "INSERT INTO questao_item (questao, item, ordem, principal) VALUES "
                         "('lp-concordancia-02', 'concordia-2026/outro-cargo/lingua-portuguesa/"
                         "concordancia-regencia-crase/crase', 5, 0)"),
               S8(""));
    TEST_ORACULO("dois cargos");
    CHECK(db_set_active_cargo(db, arena, S8("concordia-2026/outro-cargo"), &error));
    TEST_ORACULO("o outro cargo em uso");
    CHECK(db_set_active_cargo(db, arena, S8(C), &error));

    // Os dados estranhos: a questão que perde todas as ligações, a ligada (principal) a um item que
    // não existe, e a tentativa de uma versão antiga.
    const char *estranhos[] = {
        "DELETE FROM questao_item WHERE questao = 'ce-principios-05'",
        "UPDATE questao_item SET item = '" C "/nao-existe/topico' WHERE questao = "
        "'ce-inexigibilidade-04' AND principal",
        "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, "
        "respondida_em) SELECT 'lp-crase-01', 1, max(numero) + 1, 'B', 0, 15, 'treino', "
        "'2026-11-23 18:00:00' FROM tentativa WHERE questao = 'lp-crase-01'",
        "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, "
        "respondida_em) SELECT 'ce-principios-05', 1, max(numero) + 1, 'A', 1, 15, 'treino', "
        "'2026-11-23 18:05:00' FROM tentativa WHERE questao = 'ce-principios-05'",
        "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, "
        "respondida_em) VALUES ('ce-inexigibilidade-04', 1, 1, 'certo', 1, 15, 'treino', "
        "'2026-11-23 18:10:00')",
    };
    for (u32 i = 0; i < ARRAY_COUNT(estranhos); i++) {
        CHECK_STR8(test_exec(db, arena, estranhos[i]), S8(""));
        TEST_ORACULO(estranhos[i]);
    }
    db_close(db);
    arena_destroy(arena);
}

// A migração de um banco da v24 com dados estranhos (o gerador do volume e, por cima, o que só um
// banco mexido por fora ou muito antigo tem): o preenchimento das contas é o das contas refeitas
// do zero, e as visões são as antigas; depois, respostas novas sobre esses dados.
TEST(test_contas_migracao_estranha)
{
    Arena *arena = arena_create(0);
    Str8List old = test_old_views(arena);
    Str8 path = test_temp_path(arena, "contas-estranhas");
    test_remove_db(arena, path);
    Str8 error = {};
    Db_Schema v24 = {.migrations = DB_MIGRATIONS, .count = 24};
    Db *db = db_open_schema(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, &v24, nullptr,
                            &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(vol_generate(db, arena, vol_scale("minima"), nullptr, nullptr, &error));
#define TEST_RESPONDIDA(n) "(SELECT questao FROM tentativa ORDER BY id LIMIT 1 OFFSET " #n ")"
    static const char *const estranhos[] = {
        // A questão respondida sem nenhuma ligação; a ligada (principal) a um item que não existe;
        // a ligada também a um item de um cargo que não foi importado.
        "DELETE FROM questao_item WHERE questao = " TEST_RESPONDIDA(0),
        "UPDATE questao_item SET item = (SELECT cargo FROM v_escopo) || '/nao-existe/topico' "
        "WHERE principal AND questao = " TEST_RESPONDIDA(40),
        "INSERT INTO questao_item (questao, item, ordem, principal) SELECT " TEST_RESPONDIDA(
            50) ", 'outro-edital/outro-cargo/materia/topico', 7, 0",
        // A tentativa de uma versão antiga; a suspensa e a excluída com respostas.
        "UPDATE questao SET versao = versao + 1 WHERE chave = " TEST_RESPONDIDA(60),
        "UPDATE questao SET estado = 'suspensa' WHERE chave = " TEST_RESPONDIDA(70),
        "UPDATE questao SET excluido_em = '2026-11-19 10:00:00' WHERE chave = " TEST_RESPONDIDA(80),
        // A tentativa de uma questão que não existe, e a de número 2 sem a de número 1.
        "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, "
        "respondida_em) VALUES ('fantasma', 1, 1, 'A', 1, 10, 'treino', '2026-11-18 10:00:00')",
        "INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, contexto, "
        "respondida_em) SELECT chave, 1, 2, 'A', 0, 10, 'treino', '2026-11-18 11:00:00' "
        "FROM questao WHERE estado = 'validada' AND excluido_em IS NULL "
        "AND chave NOT IN (SELECT questao FROM tentativa) ORDER BY chave LIMIT 1",
        // Os materiais estudados: um ligado a um item que não existe, um que não existe (o de um
        // cargo que não foi importado conta no dia desse cargo, que nenhuma visão mostra); a nota
        // ligada a um item que não existe; a revisão de uma nota que não existe.
        "INSERT INTO material_feito (material, estudado_em) SELECT chave, '2026-11-19 03:00:00' "
        "FROM material WHERE segundos IS NOT NULL AND chave NOT IN (SELECT material FROM "
        "material_feito) ORDER BY chave LIMIT 1",
        "UPDATE material SET item = (SELECT cargo FROM v_escopo) || '/nao-existe' WHERE chave = "
        "(SELECT min(material) FROM material_feito)",
        "INSERT INTO material_feito (material, estudado_em) VALUES ('fantasma', "
        "'2026-11-19 04:00:00')",
        "UPDATE nota_item SET item = (SELECT cargo FROM v_escopo) || '/nao-existe' "
        "WHERE nota = (SELECT min(nota) FROM nota_item) AND principal",
        "INSERT INTO nota_revisao (nota, versao, revisada_em) VALUES ('fantasma', 1, "
        "'2026-11-19 12:00:00')",
        // A virada fora do formato (vale o padrão).
        "INSERT INTO configuracao (chave, valor) VALUES ('dia_vira_as', '25:00')",
    };
    for (u32 i = 0; i < ARRAY_COUNT(estranhos); i++) {
        Str8 failed = test_exec(db, arena, estranhos[i]);
        CHECK_STR8(failed, S8(""));
        if (failed.len > 0) {
            fprintf(stderr, "    %s\n", estranhos[i]);
        }
    }
    db_close(db);
    db = db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"),
                   str8_fmt(arena, "%lld", (long long) DB_SCHEMA_VERSION));
        TEST_ORACULO("a migração com dados estranhos");
        // Respostas novas às questões estranhas (pela tabela: o app recusa as que não contam).
        for (u32 n = 0; n <= 80; n += 10) {
            Str8 answer =
                str8_fmt(arena,
                         "INSERT INTO tentativa (questao, versao, numero, resposta, "
                         "certa, segundos, contexto, respondida_em) SELECT q.chave, 1, "
                         "(SELECT max(numero) + 1 FROM tentativa WHERE questao = q.chave), "
                         "'A', %u, 30, 'treino', '2026-11-21 03:00:00' FROM questao AS q "
                         "WHERE q.chave = (SELECT questao FROM tentativa ORDER BY id "
                         "LIMIT 1 OFFSET %u)",
                         n % 20 == 0 ? 1u : 0u, n);
            CHECK_STR8(test_exec(db, arena, str8_to_cstr(arena, answer)), S8(""));
        }
        TEST_ORACULO("respostas novas sobre os dados estranhos");
        CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("02:00"), &error));
        TEST_ORACULO("a virada válida");
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a inicialização vem antes de tudo.
    if (sqlite3_initialize() != SQLITE_OK || sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_questoes: não foi possível preparar o SQLite\n");
        return 1;
    }
    RUN_TEST(test_schema);
    RUN_TEST(test_import_example);
    RUN_TEST(test_messages);
    RUN_TEST(test_questions_from_db);
    RUN_TEST(test_import_report_questoes);
    RUN_TEST(test_versions);
    RUN_TEST(test_simulado_frozen);
    RUN_TEST(test_simulado_recreated_frozen);
    RUN_TEST(test_simulado_weights_frozen);
    RUN_TEST(test_question_images);
    RUN_TEST(test_observations);
    RUN_TEST(test_diario_leve);
    RUN_TEST(test_disk_failure);
    RUN_TEST(test_attempts);
    RUN_TEST(test_attempt_version);
    RUN_TEST(test_home_and_battery);
    RUN_TEST(test_simulado);
    RUN_TEST(test_simulado_overdue);
    RUN_TEST(test_simulado_goal);
    RUN_TEST(test_crono_links);
    RUN_TEST(test_crono_simulado_notas);
    RUN_TEST(test_item_study);
    RUN_TEST(test_evolution);
    RUN_TEST(test_tree);
    RUN_TEST(test_volume);
    RUN_TEST(test_volume_generator);
    RUN_TEST(test_volume_fire_generator);
    RUN_TEST(test_bloco_sem_conclusao_falsa);
    RUN_TEST(test_contas_prontas);
    RUN_TEST(test_contas_migracao);
    RUN_TEST(test_ink_strokes);
    RUN_TEST(test_contas_oraculo);
    RUN_TEST(test_contas_migracao_estranha);
    sqlite3_close(test_sql);
    return test_finish("questoes");
}
