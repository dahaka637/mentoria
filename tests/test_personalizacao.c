// test_personalizacao.c — testes da personalização pelo agente no módulo db (src/db/
// db_personalizacao.c e a migração 49): o catálogo e os padrões, a importação do formato
// "concurseiro-personalizacao" (as camadas, o igual, o remover), cada recusa com o caminho e o
// motivo (e nada gravado), o arquivo velho, a precedência (o dono vence o agente; o edital vence o
// global), a meta do simulado que passou para a camada do dono, e a consistência mudando de nível
// pelo limiar ajustado.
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

static const u8 test_edital_data[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const u8 test_materiais_data[] = {
#embed "dados/materiais-exemplo.json"
};

#define TEST_EMBED(data) ((Str8) {data, sizeof(data)})
#define CARGO            "concordia-2026/analista-gestao-administrativa"
#define LP               CARGO "/lingua-portuguesa"
#define NOW              "2026-11-20 08:00:00"

// ---- Utilitários -----------------------------------------------------------------------------

// Todas as linhas de `sql`: colunas juntadas por '|' (NULL vira vazio), linhas por '\n'.
static Str8 test_rows(Db *db, Arena *arena, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(db->conn, sql, -1, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    SQL: %s\n    %s\n", sqlite3_errmsg(db->conn), sql);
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

// Um banco com o edital de Concórdia.
static Db *test_open(Arena *arena)
{
    Str8 error = {};
    Db *db = db_open(arena, S8(":memory:"), &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        return nullptr;
    }
    bool ok = db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error);
    CHECK(ok);
    return ok ? db : nullptr;
}

// Um arquivo de personalização com o lote `batch` escrito em `written` e os `ajustes` e `remover`
// dados (JSON; vazio = sem a lista).
static Str8 test_file(Arena *arena, const char *batch, const char *written, const char *ajustes,
                      const char *remover)
{
    return str8_fmt(arena,
                    "{\"formato\": \"concurseiro-personalizacao\", \"versao\": 1, "
                    "\"lote\": {\"chave\": \"%s\", \"autor\": \"claude\", \"escrito_em\": \"%s\"}"
                    "%s%s%s%s}",
                    batch, written, ajustes[0] != '\0' ? ", \"ajustes\": " : "", ajustes,
                    remover[0] != '\0' ? ", \"remover\": " : "", remover);
}

// Importa e devolve "novos alterados iguais removidos", ou a falha.
static Str8 test_import(Db *db, Arena *arena, Str8 json, const char *now)
{
    Db_PersonalizationImportStats stats = {};
    Str8 error = {};
    if (!db_import_personalizacao(db, arena, json, str8_cstr(now), &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    test_report_agrees(db, "personalizacao", stats.new_count, stats.changed_count, stats.same_count,
                       stats.deleted_count);
    return str8_fmt(arena, "%u %u %u %u", stats.new_count, stats.changed_count, stats.same_count,
                    stats.deleted_count);
}

// O que vale de `key` (com o alvo `target`): "valor|origem".
static Str8 test_value(Db *db, Arena *arena, const char *key, const char *target)
{
    return test_rows(db, arena,
                     str8_to_cstr(arena, str8_fmt(arena,
                                                  "SELECT valor, origem FROM v_personalizacao "
                                                  "WHERE chave = '%s' AND alvo = '%s'",
                                                  key, target)));
}

// A importação recusa o arquivo com `expected` e nada muda.
static void test_refused(Db *db, Arena *arena, Str8 json, const char *expected)
{
    Str8 before = test_rows(db, arena, "SELECT * FROM personalizacao ORDER BY 1, 2, 3, 4");
    Str8 error = {};
    CHECK(!db_import_personalizacao(db, arena, json, S8(NOW), nullptr, &error));
    CHECK_STR8(error, str8_cstr(expected));
    test_report_refused(db, error);
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM personalizacao ORDER BY 1, 2, 3, 4"), before);
}

// ---- O catálogo e as camadas -------------------------------------------------------------------

TEST(test_catalogo_e_camadas)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    // Sem ajuste, os padrões de antes.
    CHECK_STR8(test_value(db, arena, "meta.consistencia.segundos_cheio", ""), S8("10800|padrao"));
    CHECK_STR8(test_value(db, arena, "meta.consistencia.segundos_meio", ""), S8("5400|padrao"));
    CHECK_STR8(test_value(db, arena, "meta.simulado.centesimos", ""), S8("950|padrao"));
    CHECK_STR8(test_value(db, arena, "meta.acerto", LP), S8("")); // sem padrão: sem linha

    // Um arquivo do agente: o dia cheio no edital, o meio dia no global, a meta de uma matéria.
    Str8 file =
        test_file(arena, "rotina", "2026-11-20 07:00:00",
                  "[{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": 7200, "
                  "\"motivo\": \"O dono estuda duas horas por dia.\"}, "
                  "{\"chave\": \"meta.consistencia.segundos_meio\", \"escopo\": \"global\", "
                  "\"valor\": 3600}, "
                  "{\"chave\": \"meta.acerto\", \"alvo\": \"" LP "\", \"valor\": 80}]",
                  "");
    CHECK_STR8(test_import(db, arena, file, NOW), S8("3 0 0 0"));
    CHECK_STR8(test_value(db, arena, "meta.consistencia.segundos_cheio", ""), S8("7200|agente"));
    CHECK_STR8(test_value(db, arena, "meta.consistencia.segundos_meio", ""), S8("3600|agente"));
    CHECK_STR8(test_value(db, arena, "meta.acerto", LP), S8("80|agente"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT cargo = '', motivo FROM personalizacao "
                         "WHERE chave LIKE 'meta.consistencia.%' ORDER BY chave"),
               S8("0|O dono estuda duas horas por dia.\n1|"));
    // O diário: uma linha por ajuste, no domínio das configurações.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM mudanca WHERE dominio = 'configuracao' "
                         "AND detalhe ->> '$.tipo' = 'personalizacao'"),
               S8("3"));
    // O mesmo arquivo de novo: igual; um valor mudado: alterado.
    CHECK_STR8(test_import(db, arena, file, NOW), S8("0 0 3 0"));
    Str8 changed =
        test_file(arena, "rotina", "2026-11-20 07:00:00",
                  "[{\"chave\": \"meta.acerto\", \"alvo\": \"" LP "\", \"valor\": 85}]", "");
    CHECK_STR8(test_import(db, arena, changed, NOW), S8("0 1 0 0"));

    // O edital vence o global: um meio dia do edital passa por cima do global.
    Str8 local =
        test_file(arena, "rotina", "2026-11-20 07:00:00",
                  "[{\"chave\": \"meta.consistencia.segundos_meio\", \"valor\": 1800}]", "");
    CHECK_STR8(test_import(db, arena, local, NOW), S8("1 0 0 0"));
    CHECK_STR8(test_value(db, arena, "meta.consistencia.segundos_meio", ""), S8("1800|agente"));

    // O dono vence o agente: a meta do simulado do agente fica guardada, a do dono vale; sem a do
    // dono, a do agente volta.
    Str8 goal = test_file(arena, "rotina", "2026-11-20 07:00:00",
                          "[{\"chave\": \"meta.simulado.centesimos\", \"valor\": 900}]", "");
    CHECK_STR8(test_import(db, arena, goal, NOW), S8("1 0 0 0"));
    Str8 error = {};
    CHECK(db_set_simulado_goal(db, arena, 800, &error));
    CHECK_STR8(test_value(db, arena, "meta.simulado.centesimos", ""), S8("800|dono"));
    CHECK_STR8(test_rows(db, arena, "SELECT meta_centesimos, padrao FROM v_meta_simulado"),
               S8("800|0"));
    CHECK(db_set_simulado_goal(db, arena, 0, &error));
    CHECK_STR8(test_value(db, arena, "meta.simulado.centesimos", ""), S8("900|agente"));

    // Remover: o que o agente ajustou sai (o padrão volta); o que ele não tinha, ausente.
    Str8 gone = test_file(arena, "rotina", "2026-11-20 07:00:00", "",
                          "[{\"chave\": \"meta.consistencia.segundos_cheio\"}, "
                          "{\"chave\": \"meta.consistencia.plano_meio\"}]");
    CHECK_STR8(test_import(db, arena, gone, NOW), S8("0 0 0 1"));
    CHECK_STR8(test_value(db, arena, "meta.consistencia.segundos_cheio", ""), S8("10800|padrao"));

    // Um ajuste numa matéria que saiu do edital (a reimportação a tirou) ainda sai pelo remover.
    CHECK(sqlite3_exec(db->conn,
                       "INSERT INTO personalizacao (cargo, chave, alvo, por, valor, autor, lote, "
                       "alterado_em) VALUES ('" CARGO "', 'meta.acerto', '" CARGO "/sumiu', "
                       "'agente', '70', 'claude', 'rotina', '2026-11-19 10:00:00')",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK_STR8(
        test_import(db, arena,
                    test_file(arena, "rotina", "2026-11-20 07:00:00", "",
                              "[{\"chave\": \"meta.acerto\", \"alvo\": \"" CARGO "/sumiu\"}]"),
                    NOW),
        S8("0 0 0 1"));

    // A leitura do app: o que vale, com o padrão onde não há ajuste.
    Db_Personalization p = {};
    CHECK(db_load_personalization(db, arena, &p, &error));
    CHECK_EQ_INT(db_personalization_int(&p, S8("meta.consistencia.segundos_meio"), (Str8) {}, 0),
                 1800);
    CHECK_EQ_INT(db_personalization_int(&p, S8("meta.acerto"), S8(LP), -1), 85);
    CHECK_EQ_INT(db_personalization_int(&p, S8("meta.acerto"), S8(CARGO "/x"), -1), -1);
    db_close(db);
    arena_destroy(arena);
}

// ---- As recusas -------------------------------------------------------------------------------

TEST(test_recusas)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    struct {
        const char *ajustes, *remover, *expected;
    } cases[] = {
        {"", "", "o arquivo não traz nada: use ajustes ou remover"},
        {"[{\"chave\": \"meta.inventada\", \"valor\": 1}]", "",
         "ajustes[0].chave: \"meta.inventada\" não é uma chave da personalização (as que existem: "
         "aparencia.materia.cor, meta.acerto, meta.consistencia.plano_meio, "
         "meta.consistencia.segundos_cheio, meta.consistencia.segundos_meio, "
         "meta.simulado.centesimos, organizacao.evolucao.secoes)"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": 100}]", "",
         "ajustes[0].valor: 100 está fora da faixa (1800 a 43200 segundos)"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": \"duas horas\"}]", "",
         "ajustes[0].valor: precisa ser um número inteiro"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\"}]", "",
         "ajustes[0].valor: campo obrigatório ausente"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\", \"alvo\": \"" LP
         "\", \"valor\": 7200}]",
         "",
         "ajustes[0].alvo: a chave \"meta.consistencia.segundos_cheio\" não tem alvo: tire o "
         "campo"},
        {"[{\"chave\": \"meta.acerto\", \"valor\": 80}]", "",
         "ajustes[0].alvo: a chave \"meta.acerto\" pede o alvo (a chave de uma matéria do edital)"},
        {"[{\"chave\": \"meta.acerto\", \"alvo\": \"" LP
         "\", \"escopo\": \"global\", \"valor\": 80}]",
         "", "ajustes[0].escopo: a chave \"meta.acerto\" vale só no escopo edital"},
        {"[{\"chave\": \"aparencia.materia.cor\", \"alvo\": \"" LP "\", \"valor\": \"verde\"}]", "",
         "ajustes[0].valor: não é um valor válido (use rosa, azul, ambar, violeta, coral, ciano)"},
        {"[{\"chave\": \"aparencia.materia.cor\", \"alvo\": \"" LP "\", \"valor\": 2}]", "",
         "ajustes[0].valor: não é um valor válido (use rosa, azul, ambar, violeta, coral, ciano)"},
        {"[{\"chave\": \"organizacao.evolucao.secoes\", \"valor\": \"etapas\"}]", "",
         "ajustes[0].valor: precisa ser uma lista ([ ... ])"},
        {"[{\"chave\": \"organizacao.evolucao.secoes\", \"valor\": []}]", "",
         "ajustes[0].valor: a lista tem 0 elementos (de 1 a 8)"},
        {"[{\"chave\": \"organizacao.evolucao.secoes\", \"valor\": [\"etapas\", \"graficos\"]}]",
         "",
         "ajustes[0].valor: a lista só leva etapas, radares, consistencia, acerto, atividade, "
         "notas, progresso, observacoes"},
        {"[{\"chave\": \"organizacao.evolucao.secoes\", \"valor\": [\"etapas\", \"etapas\"]}]", "",
         "ajustes[0].valor: a lista repete um valor"},
        {"[{\"chave\": \"meta.acerto\", \"alvo\": \"" CARGO "/nao-existe\", \"valor\": 80}]", "",
         "ajustes[0].alvo: \"" CARGO "/nao-existe\" não é uma matéria do edital \"" CARGO
         "\" (use a chave completa: edital/cargo/matéria)"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\", \"escopo\": \"tudo\", \"valor\": "
         "7200}]",
         "", "ajustes[0].escopo: \"tudo\" não é um escopo (use edital ou global)"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": 7200}]",
         "[{\"chave\": \"meta.consistencia.segundos_cheio\"}]",
         "remover[0]: \"meta.consistencia.segundos_cheio\" aparece também em ajustes[0]: um alvo "
         "vai uma vez só no arquivo"},
        {"[{\"chave\": \"meta.consistencia.segundos_meio\", \"valor\": 20000}]", "",
         "ajustes: com este arquivo, o meio dia da consistência (20000 s) passaria do dia cheio "
         "(10800 s): ajuste os dois juntos"},
        {"[{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": 7200, \"extra\": 1}]", "",
         "ajustes[0].extra: campo desconhecido"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        test_refused(
            db, arena,
            test_file(arena, "recusas", "2026-11-20 07:00:00", cases[i].ajustes, cases[i].remover),
            cases[i].expected);
    }
    // O autor é um agente: o dono escolhe pelo app.
    test_refused(
        db, arena,
        S8("{\"formato\": \"concurseiro-personalizacao\", \"versao\": 1, \"lote\": "
           "{\"chave\": \"x\", \"autor\": \"dono\", \"escrito_em\": \"2026-11-20 07:00:00\"}, "
           "\"ajustes\": [{\"chave\": \"meta.consistencia.segundos_cheio\", \"valor\": 7200}]}"),
        "lote.autor: \"dono\" não é um agente (use claude, codex ou gemini: o dono escolhe "
        "pelo app)");

    // A regra entre chaves vale em todo edital: um meio dia global que passaria do dia cheio de
    // outro edital (os 7200 s que o agente ajustou nele) é recusado, com o edital dito.
    CHECK(
        sqlite3_exec(db->conn,
                     "INSERT INTO personalizacao (cargo, chave, alvo, por, valor, autor, lote, "
                     "alterado_em) VALUES ('outro/cargo', 'meta.consistencia.segundos_cheio', '', "
                     "'agente', '7200', 'claude', 'rotina', '2026-11-19 10:00:00')",
                     nullptr, nullptr, nullptr) == SQLITE_OK);
    test_refused(db, arena,
                 test_file(arena, "global", "2026-11-20 07:00:00",
                           "[{\"chave\": \"meta.consistencia.segundos_meio\", \"escopo\": "
                           "\"global\", \"valor\": 9000}]",
                           ""),
                 "ajustes: com este arquivo, o meio dia da consistência (9000 s) passaria do dia "
                 "cheio (7200 s) no edital \"outro/cargo\": ajuste os dois juntos");
    CHECK(sqlite3_exec(db->conn, "DELETE FROM personalizacao WHERE cargo = 'outro/cargo'", nullptr,
                       nullptr, nullptr) == SQLITE_OK);

    // Arquivo velho: o ajuste que outro lote gravou depois que este foi escrito.
    CHECK_STR8(test_import(db, arena,
                           test_file(arena, "outro", "2026-11-20 07:30:00",
                                     "[{\"chave\": \"meta.consistencia.segundos_cheio\", "
                                     "\"valor\": 9000}]",
                                     ""),
                           NOW),
               S8("1 0 0 0"));
    test_refused(db, arena,
                 test_file(arena, "velho", "2026-11-20 07:00:00", "",
                           "[{\"chave\": \"meta.consistencia.segundos_cheio\"}]"),
                 "remover[0]: o ajuste \"meta.consistencia.segundos_cheio\" mudou depois que este "
                 "arquivo foi escrito (2026-11-20 07:00:00): claude o gravou com \"outro\" em " NOW
                 "; leia a personalização de novo (personalizacao) e refaça o arquivo");
    db_close(db);
    arena_destroy(arena);
}

// ---- A aparência e a organização --------------------------------------------------------------

// A cor de uma matéria e as seções da Evolução: o que o app lê (a escolha como texto, a lista na
// ordem do arquivo) e o padrão sem ajuste (as oito seções na ordem do programa).
TEST(test_aparencia_e_organizacao)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_Evolution evo = {};
    CHECK(db_load_evolution(db, arena, S8("2026-11-20"), 0, &evo, &error));
    CHECK_STR8(evo.sections,
               S8("etapas,radares,consistencia,acerto,atividade,notas,progresso,observacoes"));
    CHECK_STR8(test_import(db, arena,
                           test_file(arena, "fase", "2026-11-20 07:00:00",
                                     "[{\"chave\": \"aparencia.materia.cor\", \"alvo\": \"" LP
                                     "\", \"valor\": \"azul\"}, "
                                     "{\"chave\": \"organizacao.evolucao.secoes\", \"valor\": "
                                     "[\"observacoes\", \"consistencia\"]}]",
                                     ""),
                           NOW),
               S8("2 0 0 0"));
    CHECK_STR8(test_value(db, arena, "aparencia.materia.cor", LP), S8("\"azul\"|agente"));
    Db_Personalization p = {};
    CHECK(db_load_personalization(db, arena, &p, &error));
    CHECK_STR8(db_personalization_text(&p, S8("aparencia.materia.cor"), S8(LP)), S8("azul"));
    CHECK_STR8(db_personalization_text(&p, S8("aparencia.materia.cor"), S8(CARGO "/x")), S8(""));
    CHECK(db_load_evolution(db, arena, S8("2026-11-20"), 0, &evo, &error));
    CHECK_STR8(evo.sections, S8("observacoes,consistencia"));
    db_close(db);
    arena_destroy(arena);
}

// ---- A consistência pelo limiar ----------------------------------------------------------------

// Um material de 35:59 estudado no dia, sem plano: abaixo do meio dia padrão (1 h 30), o nível 1;
// com o meio dia ajustado para meia hora, o 2.
TEST(test_consistencia_pelo_limiar)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Db_MaterialImportStats stats = {};
    CHECK(db_import_materiais(db, arena, TEST_EMBED(test_materiais_data), S8("2026-11-19 20:00:00"),
                              &stats, &error));
    CHECK(db_set_material_studied(db, arena, S8("lp-crase-video"), true, S8("2026-11-19 20:30:00"),
                                  &error));
    const char *level = "SELECT nivel FROM v_consistencia WHERE data = '2026-11-19'";
    CHECK_STR8(test_rows(db, arena, level), S8("1"));
    CHECK_STR8(test_import(db, arena,
                           test_file(arena, "meio", "2026-11-20 07:00:00",
                                     "[{\"chave\": \"meta.consistencia.segundos_meio\", "
                                     "\"valor\": 1800}]",
                                     ""),
                           NOW),
               S8("1 0 0 0"));
    CHECK_STR8(test_rows(db, arena, level), S8("2"));
    db_close(db);
    arena_destroy(arena);
}

int main(void)
{
    RUN_TEST(test_catalogo_e_camadas);
    RUN_TEST(test_recusas);
    RUN_TEST(test_aparencia_e_organizacao);
    RUN_TEST(test_consistencia_pelo_limiar);
    return test_finish("personalizacao");
}
