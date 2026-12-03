// test_discursivas.c — testes das questões discursivas no módulo db (src/db/db_discursiva.c e a
// migração 36): a importação do exemplo (tests/dados/discursivas-exemplo.json) e a reimportação
// igual, as versões (o conteúdo muda a versão; a validação, não), o apagar, as recusas com o
// caminho e o motivo (e nada gravado), a lista e a questão como a aba as lê, a resposta do dono
// (a conferência da curta, as linhas da folha, os textos recusados) e as correções do agente: os
// apontamentos ancorados nos trechos (pela ocorrência ou pela linha, em bytes do texto), os
// critérios, a nota, a troca da correção e as recusas contra o banco.
//
// O módulo entra inteiro (build em unidade única): o teste alcança a conexão por dentro (Db.conn)
// para ler as tabelas e as visões como um agente.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c" // o db confere as imagens das notas
#include "db/db.c"

#include "test.h"
#include "test_relatorio.inc"

#include <stdio.h>
#include <string.h>

static const u8 test_edital_data[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};
static const u8 test_discursivas_data[] = {
#embed "dados/discursivas-exemplo.json"
};
static const u8 test_treino_data[] = {
#embed "dados/questoes-treino.json"
};

#define TEST_EMBED(data) ((Str8) {data, sizeof(data)})

#define NOW   "2026-11-20 08:00:00"
#define LATER "2026-11-21 09:30:00"

// Conexão do SQLite à parte, só para montar arquivos (json_set...).
static sqlite3 *test_sql;

// ---- Utilitários -----------------------------------------------------------------------------

// JSON escrito com aspas simples (para caber numa string C) → JSON de verdade.
static Str8 test_json(Arena *arena, Str8 source)
{
    u8 *out = PUSH_ARRAY(arena, u8, source.len);
    for (u64 i = 0; i < source.len; i++) {
        out[i] = source.data[i] == '\'' ? (u8) '"' : source.data[i];
    }
    return str8(out, source.len);
}

// `edit` é uma expressão SQL sobre ?1 (o arquivo): json_set(?1, '$.versao', 2)...
static Str8 test_edit(Arena *arena, Str8 json, const char *edit)
{
    sqlite3_stmt *stmt = nullptr;
    Str8 sql = str8_fmt(arena, "SELECT %s", edit);
    int rc =
        sqlite3_prepare_v3(test_sql, (const char *) sql.data, (int) sql.len, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    SQL de apoio: %s\n    %s\n", sqlite3_errmsg(test_sql), edit);
    }
    ASSERT(rc == SQLITE_OK);
    db_bind_text(stmt, 1, json);
    rc = sqlite3_step(stmt);
    ASSERT(rc == SQLITE_ROW);
    Str8 out = str8_copy(arena, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    return out;
}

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

// Importa discursivas e devolve "novas alteradas iguais apagadas", ou a falha.
static Str8 test_import(Db *db, Arena *arena, Str8 json, const char *now)
{
    Db_DiscursiveImportStats stats = {};
    Str8 error = {};
    if (!db_import_discursivas(db, arena, json, str8_cstr(now), &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    CHECK_EQ_INT(test_report_count(db, "discursiva", "novo"), stats.new_count);
    CHECK_EQ_INT(test_report_count(db, "discursiva", "alterado"), stats.changed_count);
    CHECK_EQ_INT(test_report_count(db, "discursiva", "igual"), stats.same_count);
    CHECK_EQ_INT(test_report_count(db, "discursiva", "apagado"), stats.deleted_count);
    return str8_fmt(arena, "%u %u %u %u", stats.new_count, stats.changed_count, stats.same_count,
                    stats.deleted_count);
}

// Importa correções e devolve "novas trocadas", ou a falha.
static Str8 test_correct(Db *db, Arena *arena, Str8 json, const char *now)
{
    Db_CorrectionImportStats stats = {};
    Str8 error = {};
    if (!db_import_correcoes(db, arena, json, str8_cstr(now), &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    CHECK_EQ_INT(test_report_count(db, "correcao", "novo"), stats.new_count);
    CHECK_EQ_INT(test_report_count(db, "correcao", "alterado"), stats.changed_count);
    CHECK_STR8(stats.author, S8("claude"));
    return str8_fmt(arena, "%u %u", stats.new_count, stats.changed_count);
}

// Um retrato das tabelas das discursivas, para provar que uma importação recusada não muda nada.
static Str8 test_snapshot(Db *db, Arena *arena)
{
    return test_rows(db, arena,
                     "SELECT (SELECT count(*) FROM discursiva), "
                     "(SELECT coalesce(sum(versao), 0) FROM discursiva), "
                     "(SELECT count(*) FROM discursiva WHERE excluido_em IS NOT NULL), "
                     "(SELECT count(*) FROM discursiva_criterio), "
                     "(SELECT count(*) FROM discursiva_item), "
                     "(SELECT count(*) FROM discursiva_resposta), "
                     "(SELECT count(*) FROM discursiva_correcao), "
                     "(SELECT count(*) FROM discursiva_correcao_criterio), "
                     "(SELECT count(*) FROM discursiva_apontamento), "
                     "(SELECT count(*) FROM mudanca), (SELECT count(*) FROM temp.sqlite_schema)");
}

// A importação (de discursivas ou, com `correction`, de correções) recusa o arquivo com `expected`
// e nada muda no banco.
static void test_refused_any(Db *db, Arena *arena, Str8 json, bool correction, const char *expected)
{
    Str8 before = test_snapshot(db, arena);
    Str8 error = {};
    bool ok = correction ? db_import_correcoes(db, arena, json, S8(NOW), nullptr, &error)
                         : db_import_discursivas(db, arena, json, S8(NOW), nullptr, &error);
    CHECK(!ok);
    CHECK_STR8(error, str8_cstr(expected));
    test_report_refused(db, error);
    CHECK_STR8(test_snapshot(db, arena), before);
}

static void test_refused(Db *db, Arena *arena, Str8 json, const char *expected)
{
    test_refused_any(db, arena, json, false, expected);
}

static void test_refused_correction(Db *db, Arena *arena, Str8 json, const char *expected)
{
    test_refused_any(db, arena, json, true, expected);
}

// Uma resposta do dono, com as linhas da folha; devolve o id (0 em falha, com a mensagem impressa).
static i64 test_answer(Db *db, Arena *arena, const char *key, Str8 text, const u32 *lines,
                       u32 line_count, Db_Verdict *checked)
{
    i64 id = 0;
    Db_Verdict verdict = DB_VERDICT_NONE;
    Str8 error = {};
    bool ok = db_discursive_answer_add(db, arena, str8_cstr(key), 0, text, nullptr, 0, lines,
                                       line_count, 600, S8(NOW), &id, &verdict, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
    if (checked != nullptr) {
        *checked = verdict;
    }
    return id;
}

// A mensagem de uma resposta recusada (e nada gravado).
static Str8 test_answer_error(Db *db, Arena *arena, const char *key, Str8 text, const u32 *lines,
                              u32 line_count)
{
    Str8 before = test_snapshot(db, arena);
    i64 id = 0;
    Db_Verdict verdict = DB_VERDICT_NONE;
    Str8 error = {};
    CHECK(!db_discursive_answer_add(db, arena, str8_cstr(key), 0, text, nullptr, 0, lines,
                                    line_count, 60, S8(NOW), &id, &verdict, &error));
    CHECK_EQ_INT(id, 0);
    CHECK_STR8(test_snapshot(db, arena), before);
    return error;
}

static const u32 TEST_ONE_LINE[] = {0};

// ---- A conferência da curta ------------------------------------------------------------------

TEST(test_matches)
{
    const Str8 accepted[] = {S8("Mata Atlântica"), S8("Floresta Atlântica")};
    CHECK(db_discursive_matches(S8("Mata Atlântica"), accepted, 2));
    CHECK(db_discursive_matches(S8("  mata   atlantica. "), accepted, 2));
    CHECK(db_discursive_matches(S8("MATA ATLÂNTICA!"), accepted, 2));
    CHECK(db_discursive_matches(S8("\"Floresta Atlântica\""), accepted, 2));
    CHECK(db_discursive_matches(S8("“floresta\tatlântica”;"), accepted, 2));
    CHECK(!db_discursive_matches(S8("Mata"), accepted, 2));
    CHECK(!db_discursive_matches(S8("Mata Atlântica do Sul"), accepted, 2));
    CHECK(!db_discursive_matches(S8("Cerrado"), accepted, 2));
    CHECK(!db_discursive_matches(S8(" . "), accepted, 2));
    CHECK(!db_discursive_matches(S8(""), accepted, 2));
    CHECK(!db_discursive_matches(S8("Mata Atlântica"), accepted, 0));
    const Str8 other[] = {S8("Ação"), S8("ÉPOCA")};
    CHECK(db_discursive_matches(S8("acao"), other, 2));
    CHECK(db_discursive_matches(S8("época"), other, 2));
}

// ---- Importação --------------------------------------------------------------------------------

TEST(test_import_example)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_discursivas_data);
    CHECK_STR8(test_import(db, arena, json, NOW), S8("4 0 0 0"));
    test_report_agrees(db, "discursiva", 4, 0, 0, 0);
    CHECK_STR8(test_import(db, arena, json, NOW), S8("0 0 4 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT chave, tipo, versao, autor, lote, coalesce(linhas_max, '-'), "
                         "(SELECT count(*) FROM discursiva_criterio WHERE discursiva = chave) "
                         "FROM discursiva ORDER BY chave"),
               S8("ce-eficiencia-discursiva|discursiva|1|claude|discursivas-exemplo|15|4\n"
                  "cg-bioma-sc|curta|1|claude|discursivas-exemplo|-|0\n"
                  "peca-parecer-dispensa|peca|1|claude|discursivas-exemplo|60|4\n"
                  "red-eficiencia-servicos|redacao|1|claude|discursivas-exemplo|30|4"));
    // Os pontos em centésimos; a curta guarda as aceitas como lista.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(pontos, ',') FROM discursiva_criterio "
                         "WHERE discursiva = 'red-eficiencia-servicos'"),
               S8("200,300,200,300"));
    CHECK_STR8(test_rows(db, arena, "SELECT respostas FROM discursiva WHERE tipo = 'curta'"),
               S8("[\"Mata Atlântica\",\"Floresta Atlântica\"]"));
    // O diário: quatro criadas, no domínio das questões.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT dominio, acao, count(*) FROM mudanca "
                         "WHERE detalhe ->> '$.tipo' = 'discursiva' GROUP BY 1, 2"),
               S8("questao|criou|4"));

    // A lista da aba: na ordem do edital (a curta, de Conhecimentos Gerais, depois as de
    // Conhecimentos Específicos), sem resposta.
    Db_DiscursiveList list = {};
    Str8 error = {};
    CHECK(db_load_discursives(db, arena, (Str8) {}, false, &list, &error));
    CHECK_EQ_INT(list.count, 4);
    if (list.count == 4) {
        CHECK_STR8(list.items[0].key, S8("cg-bioma-sc"));
        CHECK_EQ_INT(list.items[0].kind, DB_DISC_CURTA);
        CHECK_EQ_INT(list.items[0].lines_max, 0);
        CHECK_STR8(list.items[0].materia_name, S8("Conhecimentos Gerais"));
        CHECK_EQ_INT(list.items[0].state, DB_DISC_NONE);
        CHECK_EQ_INT(list.items[0].answers, 0);
        CHECK_EQ_INT(list.items[3].kind, DB_DISC_PECA);
        CHECK_EQ_INT(list.items[3].lines_min, 40);
        CHECK_EQ_INT(list.items[3].lines_max, 60);
        CHECK_EQ_INT(list.items[3].minutes, 90);
    }

    // A questão inteira.
    Db_Discursive d = {};
    bool found = false;
    CHECK(db_load_discursive(db, arena, S8("red-eficiencia-servicos"), &d, &found, &error));
    CHECK(found);
    CHECK_EQ_INT(d.kind, DB_DISC_REDACAO);
    CHECK_STR8(d.title, S8("Eficiência e serviços ao cidadão"));
    CHECK(str8_starts_with(d.theme, S8("A importância da eficiência")));
    CHECK(str8_starts_with(d.statement, S8("Redija um texto")));
    CHECK(d.standard.len > 0);
    CHECK_EQ_INT(d.criterion_count, 4);
    if (d.criterion_count == 4) {
        CHECK_STR8(d.criteria[1].name, S8("Argumentação"));
        CHECK_EQ_INT(d.criteria[1].points, 300);
    }
    CHECK_EQ_INT(d.accepted_count, 0);
    CHECK_EQ_INT(d.attempt_count, 0);
    CHECK_STR8(d.difficulty, S8("Média"));
    CHECK(db_load_discursive(db, arena, S8("cg-bioma-sc"), &d, &found, &error));
    CHECK(found);
    CHECK_EQ_INT(d.accepted_count, 2);
    if (d.accepted_count == 2) {
        CHECK_STR8(d.accepted[1], S8("Floresta Atlântica"));
    }
    CHECK(db_load_discursive(db, arena, S8("nao-existe"), &d, &found, &error));
    CHECK(!found);

    // As visões abrem para o agente.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), sum(criterios), sum(respostas), sum(pendentes) "
                         "FROM v_discursiva"),
               S8("4|12|0|0"));

    db_close(db);
    arena_destroy(arena);
}

// O conteúdo muda a versão; a validação (o estado e o texto dela) só reescreve a questão; o
// apagar deixa a lápide, e reimportar a revive numa versão nova.
TEST(test_versions)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_discursivas_data);
    CHECK_STR8(test_import(db, arena, json, NOW), S8("4 0 0 0"));
    const char *version_sql = "SELECT versao FROM discursiva WHERE chave = 'cg-bioma-sc'";

    Str8 edited = test_edit(arena, json,
                            "json_set(?1, '$.discursivas[0].respostas[2]', 'Domínio da Mata "
                            "Atlântica', '$.lote.escrito_em', '2026-11-21 08:00:00')");
    CHECK_STR8(test_import(db, arena, edited, LATER), S8("0 1 3 0"));
    CHECK_STR8(test_rows(db, arena, version_sql), S8("2"));

    Str8 meta = test_edit(arena, edited,
                          "json_set(?1, '$.discursivas[0].validacao', 'Conferida de novo.', "
                          "'$.lote.escrito_em', '2026-11-21 09:00:00')");
    CHECK_STR8(test_import(db, arena, meta, LATER), S8("0 1 3 0"));
    CHECK_STR8(test_rows(db, arena, version_sql), S8("2"));
    CHECK_STR8(test_rows(db, arena, "SELECT validacao FROM discursiva WHERE chave = 'cg-bioma-sc'"),
               S8("Conferida de novo."));

    // Os critérios contam no conteúdo: trocar um ponto sobe a versão.
    Str8 points =
        test_edit(arena, meta, "json_set(?1, '$.discursivas[1].criterios[0].pontos', 2.5)");
    CHECK_STR8(test_import(db, arena, points, LATER), S8("0 1 3 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT versao, (SELECT pontos FROM discursiva_criterio WHERE "
                         "discursiva = chave AND ordem = 1) FROM discursiva "
                         "WHERE chave = 'ce-eficiencia-discursiva'"),
               S8("2|250"));

    // Apagar: some da lista e das visões, e as outras ficam.
    Str8 gone = test_edit(arena, points,
                          "json_set(json_remove(?1, '$.discursivas'), '$.discursivas', "
                          "json('[]'), '$.apagar', json('[\"peca-parecer-dispensa\", \"nada\"]'))");
    gone = test_edit(arena, gone, "json_remove(?1, '$.discursivas')");
    CHECK_STR8(test_import(db, arena, gone, LATER), S8("0 0 0 1"));
    CHECK_EQ_INT(test_report_count(db, "discursiva", "ausente"), 1);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM v_discursiva"), S8("3"));
    Db_DiscursiveList list = {};
    Str8 error = {};
    CHECK(db_load_discursives(db, arena, (Str8) {}, false, &list, &error));
    CHECK_EQ_INT(list.count, 3);
    // Reimportar revive a apagada, na versão seguinte.
    CHECK_STR8(test_import(db, arena, points, LATER), S8("1 0 3 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT versao, excluido_em IS NULL FROM discursiva "
                         "WHERE chave = 'peca-parecer-dispensa'"),
               S8("2|1"));

    // Só as validadas entram na aba; a candidata fica no banco para o agente.
    Str8 candidate = test_edit(arena, points,
                               "json_remove(json_set(?1, '$.discursivas[0].estado', 'candidata'), "
                               "'$.discursivas[0].validacao', '$.discursivas[0].validada_em')");
    CHECK_STR8(test_import(db, arena, candidate, LATER), S8("0 1 3 0"));
    CHECK(db_load_discursives(db, arena, (Str8) {}, false, &list, &error));
    CHECK_EQ_INT(list.count, 3);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM v_discursiva"), S8("4"));

    db_close(db);
    arena_destroy(arena);
}

// Cada recusa com o caminho e o motivo, e nada gravado.
TEST(test_messages)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 json = TEST_EMBED(test_discursivas_data);
    CHECK_STR8(test_import(db, arena, json, NOW), S8("4 0 0 0"));

    struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"json_set(?1, '$.formato', 'concurseiro-questoes')",
         "formato: precisa ser \"concurseiro-discursivas\""},
        {"json_set(?1, '$.versao', 2)",
         "versao: a versão 2 não é lida por este programa (ele lê a versão 1)"},
        {"json_set(?1, '$.discursivas[0].linhas_max', 10)",
         "discursivas[0].linhas_max: uma questão \"curta\" não leva linhas_max (a curta é uma "
         "resposta de uma linha)"},
        {"json_remove(?1, '$.discursivas[1].linhas_max')",
         "discursivas[1].linhas_max: campo obrigatório numa questão \"discursiva\" (as linhas da "
         "folha da prova)"},
        {"json_set(?1, '$.discursivas[1].linhas_min', 20)",
         "discursivas[1].linhas_min: o mínimo (20 linhas) passa do máximo (15)"},
        {"json_remove(?1, '$.discursivas[0].respostas')",
         "discursivas[0].respostas: campo obrigatório numa questão \"curta\" (as respostas "
         "aceitas, que o app confere na hora)"},
        {"json_set(?1, '$.discursivas[1].respostas', json('[\"x\"]'))",
         "discursivas[1].respostas: uma questão \"discursiva\" não leva respostas aceitas (o "
         "agente corrige; o padrão de resposta vai em padrao)"},
        {"json_set(?1, '$.discursivas[2].banca', 'FGV')",
         "discursivas[2].banca: uma questão \"gerada\" não leva banca: isso é de prova real, e é "
         "proibido inventar"},
        {"json_set(?1, '$.discursivas[2].itens[0]', 'concordia-2026/nao-existe')",
         "discursivas[2].itens[0]: \"concordia-2026/nao-existe\" não é chave de item de edital "
         "importado (use a chave completa: edital/cargo/matéria/...)"},
        {"json_set(?1, '$.discursivas[3].chave', 'cg-bioma-sc')",
         "discursivas[3].chave: \"cg-bioma-sc\" repete a chave de discursivas[0]"},
        {"json_remove(?1, '$.discursivas[0].validacao')",
         "discursivas[0].validacao: campo obrigatório ausente numa questão \"validada\" (como e "
         "quando ela foi conferida)"},
        {"json_set(?1, '$.discursivas[0].tipo', 'oral')",
         "discursivas[0].tipo: \"oral\" não é um valor válido (use curta, discursiva, redacao "
         "ou peca)"},
        {"json_set(?1, '$.discursivas[1].criterios[0].pontos', 2.125)",
         "discursivas[1].criterios[0].pontos: 2.125 tem mais de duas casas decimais"},
        {"json_set(?1, '$.discursivas[0].enunciado', '')",
         "discursivas[0].enunciado: o texto está vazio"},
        {"json_set(?1, '$.discursivas[0].extra', 1)", "discursivas[0].extra: campo desconhecido"},
        {"json_set(?1, '$.apagar', json('[\"cg-bioma-sc\"]'))",
         "apagar: \"cg-bioma-sc\" também está em discursivas: ou se grava, ou se apaga"},
        {"json_set(?1, '$.lote.escrito_em', '2026-11-19 08:00:00', '$.lote.chave', 'outro')",
         "discursivas[0]: a questão \"cg-bioma-sc\" mudou depois que este arquivo foi escrito "
         "(2026-11-19 08:00:00): claude a gravou em 2026-11-20 08:00:00; leia a questão de novo "
         "(discursiva cg-bioma-sc) e refaça o arquivo"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        test_refused(db, arena, test_edit(arena, json, cases[i].edit), cases[i].expected);
    }
    test_refused(db, arena, S8("[]"), "o arquivo precisa ser um objeto JSON ({ ... })");

    db_close(db);
    arena_destroy(arena);
}

// Um arquivo trata de um cargo só (brain/API/banco-de-dados.md, "O cargo e o escopo"), e o dono de
// uma discursiva é o cargo do item principal dela: o arquivo não cita item de outro cargo, não traz
// para o cargo dele a discursiva de outro, nem a apaga. E um arquivo velho não apaga o que outro
// agente mudou depois.
#define DISC_A "concordia-2026/analista-gestao-administrativa"
#define DISC_B "concordia-2026/outro-cargo"

TEST(test_cargos_discursivas)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 other = test_edit(arena, TEST_EMBED(test_edital_data),
                           "json_set(?1, '$.cargo.chave', 'outro-cargo')");
    CHECK(db_import_edital(db, arena, other, nullptr, &error));
    Str8 json = TEST_EMBED(test_discursivas_data);
    CHECK_STR8(test_import(db, arena, json, NOW), S8("4 0 0 0"));

    // Um item do outro cargo num arquivo deste.
    test_refused(db, arena,
                 test_edit(arena, json,
                           "json_set(?1, '$.cargo', '" DISC_A "', '$.discursivas[1].itens[0]', "
                           "replace(?1 ->> '$.discursivas[1].itens[0]', '" DISC_A "', '" DISC_B
                           "'))"),
                 "discursivas[1].itens[0]: o item \"" DISC_B
                 "/conhecimentos-especificos/administracao-publica/principios-constitucionais\" é "
                 "de outro cargo: este arquivo é do cargo \"" DISC_A
                 "\" (um arquivo trata de um cargo só; diga qual em \"cargo\")");
    // Todas as discursivas levadas para o outro cargo: o arquivo é do outro, e elas são deste.
    Str8 moved = test_edit(arena, json, "replace(?1, '\"" DISC_A "/', '\"" DISC_B "/')");
    test_refused(db, arena, moved,
                 "discursivas[0].chave: a questão \"cg-bioma-sc\" é de outro cargo: este arquivo é "
                 "do cargo \"" DISC_B
                 "\" (um arquivo trata de um cargo só; diga qual em \"cargo\")");
    // Apagar a discursiva de outro cargo.
    Str8 gone = test_edit(arena, json,
                          "json_set(json_remove(?1, '$.discursivas'), '$.cargo', '" DISC_B
                          "', '$.apagar', json('[\"cg-bioma-sc\"]'))");
    test_refused(db, arena, gone,
                 "apagar[0]: a questão \"cg-bioma-sc\" é de outro cargo: este arquivo é do cargo "
                 "\"" DISC_B "\" (um arquivo trata de um cargo só; diga qual em \"cargo\")");

    // Um arquivo velho não apaga a discursiva que outro agente mudou depois que ele foi escrito.
    Str8 edited = test_edit(arena, json,
                            "json_set(?1, '$.lote.chave', 'outro-lote', '$.lote.autor', 'codex', "
                            "'$.lote.escrito_em', '2026-11-21 08:00:00', "
                            "'$.discursivas[0].titulo', 'Bioma de SC, revisto')");
    CHECK_STR8(test_import(db, arena, edited, LATER), S8("0 1 3 0"));
    Str8 stale = test_edit(arena, json,
                           "json_set(json_remove(?1, '$.discursivas'), '$.apagar', "
                           "json('[\"cg-bioma-sc\"]'))");
    test_refused(db, arena, stale,
                 "apagar[0]: a questão \"cg-bioma-sc\" mudou depois que este arquivo foi escrito "
                 "(2026-11-19 08:00:00): codex a gravou em " LATER
                 "; leia a questão de novo (discursiva cg-bioma-sc) e refaça o arquivo");
    // Escrito depois da mudança, o mesmo apagar passa.
    CHECK_STR8(test_import(db, arena,
                           test_edit(arena, stale,
                                     "json_set(?1, '$.lote.escrito_em', '2026-11-21 09:40:00')"),
                           "2026-11-21 09:45:00"),
               S8("0 0 0 1"));

    db_close(db);
    arena_destroy(arena);
}

// ---- A resposta do dono ------------------------------------------------------------------------

TEST(test_answers)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));

    // A curta: conferida na hora, certa ou errada (o agente não a corrige; o dono a marca).
    Db_Verdict checked = DB_VERDICT_NONE;
    i64 wrong = test_answer(db, arena, "cg-bioma-sc", S8("Cerrado"), TEST_ONE_LINE, 1, &checked);
    CHECK_EQ_INT(checked, DB_VERDICT_WRONG);
    i64 right =
        test_answer(db, arena, "cg-bioma-sc", S8("mata atlantica."), TEST_ONE_LINE, 1, &checked);
    CHECK_EQ_INT(checked, DB_VERDICT_RIGHT);
    CHECK(right > wrong && wrong > 0);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT numero, conferida, estado FROM v_discursiva_resposta "
                         "ORDER BY numero"),
               S8("1|errada|conferida\n2|certa|conferida"));

    // A discursiva: o texto com as linhas da folha, sem conferência.
    Str8 text = S8("A eficiência entrou no art. 37 pela EC 19/1998.\nEla exige o melhor "
                   "resultado com os recursos públicos.");
    u32 second = (u32) str8_find(text, S8("pela"), 0);
    u32 third = (u32) str8_find(text, S8("Ela"), 0);
    const u32 lines[] = {0, second, third};
    i64 essay = test_answer(db, arena, "ce-eficiencia-discursiva", text, lines, 3, &checked);
    CHECK_EQ_INT(checked, DB_VERDICT_NONE);
    CHECK(essay > right);

    Db_DiscursiveList list = {};
    Str8 error = {};
    CHECK(db_load_discursives(db, arena, (Str8) {}, false, &list, &error));
    for (u32 i = 0; i < list.count; i++) {
        if (str8_equal(list.items[i].key, S8("cg-bioma-sc"))) {
            CHECK_EQ_INT(list.items[i].answers, 2);
            CHECK_EQ_INT(list.items[i].state, DB_DISC_CHECKED); // a última
        } else if (str8_equal(list.items[i].key, S8("ce-eficiencia-discursiva"))) {
            CHECK_EQ_INT(list.items[i].answers, 1);
            CHECK_EQ_INT(list.items[i].state, DB_DISC_PENDING);
        } else {
            CHECK_EQ_INT(list.items[i].state, DB_DISC_NONE);
        }
    }
    CHECK_STR8(test_rows(db, arena, "SELECT sum(pendentes) FROM v_discursiva"), S8("1"));

    Db_Discursive d = {};
    bool found = false;
    CHECK(db_load_discursive(db, arena, S8("cg-bioma-sc"), &d, &found, &error));
    CHECK_EQ_INT(d.attempt_count, 2);
    if (d.attempt_count == 2) {
        CHECK_EQ_INT(d.attempts[0].id, wrong);
        CHECK_EQ_INT(d.attempts[0].state, DB_DISC_CHECKED);
        CHECK_EQ_INT(d.attempts[0].verdict, DB_VERDICT_WRONG);
        CHECK_EQ_INT(d.attempts[0].chars, 7);
        CHECK_EQ_INT(d.attempts[1].state, DB_DISC_CHECKED);
    }

    Db_DiscursiveAnswer a = {};
    CHECK(db_load_discursive_answer(db, arena, essay, &a, &found, &error));
    CHECK(found);
    CHECK_STR8(a.text, text);
    CHECK_STR8(a.key, S8("ce-eficiencia-discursiva"));
    CHECK_EQ_INT(a.line_count, 3);
    if (a.line_count == 3) {
        CHECK_EQ_INT(a.lines[1], second);
        CHECK_EQ_INT(a.lines[2], third);
    }
    CHECK_EQ_INT(a.state, DB_DISC_PENDING);
    CHECK_EQ_INT(a.seconds, 600);
    CHECK_EQ_INT(a.mark_count, 0);
    CHECK(db_load_discursive_answer(db, arena, 9999, &a, &found, &error));
    CHECK(!found);

    // O dono marca a curta à mão (a conferência errou): a certa vira errada e volta; o ajuste
    // fica em ajustada_em e no diário. Só a curta tem conferência.
    CHECK(db_load_discursive_answer(db, arena, wrong, &a, &found, &error));
    CHECK_EQ_INT(a.state, DB_DISC_CHECKED);
    CHECK_EQ_INT(a.verdict, DB_VERDICT_WRONG);
    CHECK(!a.adjusted);
    CHECK(db_discursive_set_checked(db, arena, wrong, true, S8(LATER), &error));
    CHECK(db_load_discursive_answer(db, arena, wrong, &a, &found, &error));
    CHECK_EQ_INT(a.verdict, DB_VERDICT_RIGHT);
    CHECK(a.adjusted);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT conferida, ajustada_em, estado, veredito FROM "
                         "v_discursiva_resposta WHERE id = (SELECT min(id) FROM "
                         "discursiva_resposta)"),
               S8("certa|" LATER "|conferida|certa"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT acao, detalhe ->> '$.conferida' FROM mudanca WHERE chave = "
                         "'discursiva-resposta/' || (SELECT min(id) FROM discursiva_resposta) "
                         "ORDER BY id"),
               S8("criou|\nalterou|certa"));
    CHECK(db_discursive_set_checked(db, arena, wrong, false, S8(LATER), &error));
    CHECK(db_load_discursive_answer(db, arena, wrong, &a, &found, &error));
    CHECK_EQ_INT(a.verdict, DB_VERDICT_WRONG);
    CHECK(a.adjusted);
    CHECK(!db_discursive_set_checked(db, arena, essay, true, S8(LATER), &error));
    CHECK_STR8(error, str8_fmt(arena,
                               "erro ao marcar a conferência da curta: a resposta %lld não é de "
                               "uma curta",
                               (long long) essay));
    CHECK(!db_discursive_set_checked(db, arena, wrong, true, S8("ontem"), &error));

    // A marca para revisão e a dificuldade sentida (migração 41), como nas objetivas.
    CHECK(db_discursive_set_marked(db, arena, S8("cg-bioma-sc"), true, S8(LATER), &error));
    CHECK(db_load_discursive(db, arena, S8("cg-bioma-sc"), &d, &found, &error));
    CHECK_STR8(d.marked_at, S8(LATER));
    CHECK_STR8(d.materia, S8("concordia-2026/analista-gestao-administrativa/conhecimentos-gerais"));
    CHECK(db_discursive_set_marked(db, arena, S8("cg-bioma-sc"), false, (Str8) {}, &error));
    CHECK(db_load_discursive(db, arena, S8("cg-bioma-sc"), &d, &found, &error));
    CHECK_EQ_INT(d.marked_at.len, 0);
    CHECK(!db_discursive_set_marked(db, arena, S8("nao-existe"), true, S8(LATER), &error));
    CHECK(db_discursive_set_perceived(db, arena, wrong, S8("dificil"), &error));
    CHECK(db_load_discursive_answer(db, arena, wrong, &a, &found, &error));
    CHECK_STR8(a.perceived, S8("dificil"));
    CHECK(db_discursive_set_perceived(db, arena, wrong, (Str8) {}, &error));
    CHECK(db_load_discursive_answer(db, arena, wrong, &a, &found, &error));
    CHECK_EQ_INT(a.perceived.len, 0);
    CHECK(!db_discursive_set_perceived(db, arena, wrong, S8("facilima"), &error));
    CHECK(!db_discursive_set_perceived(db, arena, 9999, S8("facil"), &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT chave, acao FROM mudanca WHERE chave = 'discursiva/cg-bioma-sc' "
                         "ORDER BY id"),
               S8("discursiva/cg-bioma-sc|marcou\ndiscursiva/cg-bioma-sc|desmarcou"));
    CHECK_STR8(test_rows(db, arena, "SELECT sum(pendentes) FROM v_discursiva"), S8("1"));

    // O diário: a resposta entra no domínio das questões.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM mudanca WHERE dominio = 'questao' AND "
                         "chave LIKE 'discursiva-resposta/%' AND acao = 'criou'"),
               S8("3"));

    // As recusas.
    const u32 late[] = {0, 4}; // a segunda linha começa num caractere (o 3º "é")
    const u32 bad_first[] = {1};
    const u32 out_of_text[] = {0, 200};
    const u32 repeated[] = {0, 5, 5};
    CHECK_STR8(test_answer_error(db, arena, "cg-bioma-sc", S8("  \n "), TEST_ONE_LINE, 1),
               S8("a resposta está vazia"));
    CHECK_STR8(test_answer_error(db, arena, "cg-bioma-sc", S8("um\x01dois"), TEST_ONE_LINE, 1),
               S8("a resposta tem um caractere de controle"));
    CHECK_STR8(test_answer_error(db, arena, "cg-bioma-sc", S8("\xC3("), TEST_ONE_LINE, 1),
               S8("a resposta não está em UTF-8"));
    CHECK_STR8(test_answer_error(db, arena, "cg-bioma-sc", S8("Cerrado"), bad_first, 1),
               S8("as linhas da resposta precisam começar no 0"));
    CHECK_STR8(test_answer_error(db, arena, "cg-bioma-sc", S8("Cerrado"), nullptr, 0),
               S8("as linhas da resposta precisam começar no 0"));
    CHECK_STR8(test_answer_error(db, arena, "ce-eficiencia-discursiva", text, out_of_text, 2),
               S8("as linhas da resposta não batem com o texto"));
    CHECK_STR8(test_answer_error(db, arena, "ce-eficiencia-discursiva", text, repeated, 3),
               S8("as linhas da resposta não batem com o texto"));
    // A resposta escrita sobre uma versão que o agente já trocou: recusada com o motivo (seria
    // gravada, e a curta conferida, pela versão nova).
    {
        u32 one[] = {0};
        i64 stale_id = 0;
        Db_Verdict verdict = DB_VERDICT_NONE;
        Str8 stale_error = {};
        CHECK(!db_discursive_answer_add(db, arena, S8("cg-bioma-sc"), 999, S8("Pampa"), nullptr, 0,
                                        one, 1, 10, S8(LATER), &stale_id, &verdict, &stale_error));
        CHECK(str8_starts_with(stale_error, S8("a questão mudou enquanto você escrevia")));
    }
    // Uma linha no meio de um caractere: o recorte da folha daria pedaços de UTF-8 inválido.
    static const u32 inside_char[] = {0, 2};
    CHECK_STR8(test_answer_error(db, arena, "ce-eficiencia-discursiva", S8("Ação pública"),
                                 inside_char, 2),
               S8("as linhas da resposta não batem com o texto"));
    CHECK_STR8(test_answer_error(db, arena, "nao-existe", S8("x"), TEST_ONE_LINE, 1),
               S8("a discursiva \"nao-existe\" não existe ou não está validada"));
    u8 *long_text = PUSH_ARRAY(arena, u8, 40001);
    memset(long_text, 'a', 40001);
    CHECK_STR8(
        test_answer_error(db, arena, "cg-bioma-sc", str8(long_text, 40001), TEST_ONE_LINE, 1),
        S8("a resposta passa de 40 000 caracteres"));
    // 40 000 caracteres de dois bytes ainda cabem.
    u8 *wide = PUSH_ARRAY(arena, u8, 80000);
    for (u32 i = 0; i < 80000; i += 2) {
        wide[i] = 0xC3u;
        wide[i + 1] = 0xA9u; // é
    }
    CHECK(test_answer(db, arena, "red-eficiencia-servicos", str8(wide, 80000), late, 2, nullptr) >
          0);

    db_close(db);
    arena_destroy(arena);
}

// ---- As correções do agente --------------------------------------------------------------------

// A redação de teste: três parágrafos, com acentos antes dos trechos (os bytes não são os
// caracteres), "eficiência" duas vezes e as linhas da folha quebradas no meio dos parágrafos.
static const char TEST_ESSAY[] =
    "A eficiência é um dever da Administração Pública e um direito do cidadão.\n"
    "Com a EC 19/1998, a eficiência passou a constar no art. 37 da Constituição, ao lado da "
    "legalidade.\n"
    "Portanto, gestão por resultados melhora os serviços.";

typedef struct TestEssay {
    i64 id;
    Str8 text;
    u32 lines[6];
    u32 line_count;
} TestEssay;

static TestEssay test_essay(Db *db, Arena *arena)
{
    TestEssay e = {.text = str8_cstr(TEST_ESSAY)};
    const char *starts[] = {"Administração", "Com a", "passou", "legalidade", "Portanto"};
    e.lines[e.line_count++] = 0;
    for (u32 i = 0; i < ARRAY_COUNT(starts); i++) {
        e.lines[e.line_count++] = (u32) str8_find(e.text, str8_cstr(starts[i]), 0);
    }
    e.id =
        test_answer(db, arena, "red-eficiencia-servicos", e.text, e.lines, e.line_count, nullptr);
    return e;
}

static Str8 test_correction(Arena *arena, i64 id, const char *marks)
{
    return test_json(
        arena,
        str8_fmt(
            arena,
            "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': 'claude', "
            "'correcoes': [{'resposta': %lld, 'veredito': 'parcial', 'nota': 6.5, "
            "'nota_max': 10, 'resumo': 'Tese clara, argumentação curta.', "
            "'criterios': [{'nome': 'Tema e tese', 'nota': 2, 'max': 2}, "
            "{'nome': 'Argumentação', 'nota': 1.5, 'max': 3, 'comentario': 'Um argumento só.'}], "
            "'apontamentos': [%s], "
            "'documento': '## Visão geral\\n\\nVeja [1](#apontamento-1).'}]}",
            (long long) id, marks));
}

TEST(test_corrections)
{
    Arena *arena = arena_create(0);
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    TestEssay e = test_essay(db, arena);
    CHECK(e.id > 0);

    // Três apontamentos: a primeira vez (sem dizer), a segunda pela ocorrência e um pela linha.
    const char *marks =
        "{'numero': 1, 'tipo': 'acerto', 'trecho': 'um dever da Administração Pública', "
        "'categoria': 'Tese', 'titulo': 'Tese clara', 'comentario': 'A tese aparece logo.'}, "
        "{'numero': 2, 'tipo': 'atencao', 'trecho': 'eficiência', 'ocorrencia': 2, "
        "'titulo': 'Repetição', 'sugestao': 'o princípio'}, "
        "{'numero': 3, 'tipo': 'erro', 'trecho': 'Portanto', 'linha': 6, "
        "'titulo': 'Conclusão abrupta', 'comentario': 'Falta a proposta.'}";
    CHECK_STR8(test_correct(db, arena, test_correction(arena, e.id, marks), LATER), S8("1 0"));

    Db_DiscursiveAnswer a = {};
    bool found = false;
    Str8 error = {};
    CHECK(db_load_discursive_answer(db, arena, e.id, &a, &found, &error));
    CHECK(found);
    CHECK_EQ_INT(a.state, DB_DISC_CORRECTED);
    CHECK_EQ_INT(a.verdict, DB_VERDICT_PARTIAL);
    CHECK_EQ_INT(a.grade, 650);
    CHECK_EQ_INT(a.grade_max, 1000);
    CHECK_STR8(a.summary, S8("Tese clara, argumentação curta."));
    CHECK_STR8(a.author, S8("claude"));
    CHECK_STR8(a.corrected_at, S8(LATER));
    CHECK(str8_starts_with(a.document, S8("## Visão geral")));
    CHECK_EQ_INT(a.score_count, 2);
    if (a.score_count == 2) {
        CHECK_STR8(a.scores[1].name, S8("Argumentação"));
        CHECK_EQ_INT(a.scores[1].grade, 150);
        CHECK_EQ_INT(a.scores[1].max, 300);
        CHECK_STR8(a.scores[1].comment, S8("Um argumento só."));
        CHECK_EQ_INT(a.scores[0].comment.len, 0);
    }
    CHECK_EQ_INT(a.mark_count, 3);
    if (a.mark_count == 3) {
        // Os trechos em bytes do texto: o recorte é o citado.
        const char *quoted[] = {"um dever da Administração Pública", "eficiência", "Portanto"};
        for (u32 i = 0; i < 3; i++) {
            CHECK_EQ_INT(a.marks[i].number, i + 1);
            CHECK_STR8(str8_substr(a.text, a.marks[i].begin, a.marks[i].end), str8_cstr(quoted[i]));
        }
        CHECK_EQ_INT(a.marks[0].kind, DB_MARK_GOOD);
        CHECK_STR8(a.marks[0].category, S8("Tese"));
        CHECK_EQ_INT(a.marks[1].kind, DB_MARK_ATTENTION);
        CHECK_EQ_INT(a.marks[1].begin, str8_find(a.text, S8("eficiência"), 3));
        CHECK_STR8(a.marks[1].suggestion, S8("o princípio"));
        CHECK_EQ_INT(a.marks[2].kind, DB_MARK_ERROR);
        CHECK_EQ_INT(a.marks[2].begin, e.lines[5]);
    }
    CHECK_STR8(test_rows(db, arena,
                         "SELECT estado, veredito, nota, apontamentos FROM v_discursiva_resposta "
                         "WHERE id IN (SELECT max(id) FROM discursiva_resposta)"),
               S8("corrigida|parcial|650|3"));
    CHECK_STR8(test_rows(db, arena, "SELECT sum(pendentes) FROM v_discursiva"), S8("0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT dominio, acao FROM mudanca WHERE chave = "
                         "'discursiva-resposta/' || (SELECT max(id) FROM discursiva_resposta) "
                         "ORDER BY id"),
               S8("questao|criou\nquestao|criou"));

    // Corrigir de novo troca a correção inteira.
    CHECK_STR8(test_correct(db, arena,
                            test_correction(arena, e.id,
                                            "{'numero': 1, 'tipo': 'sugestao', 'trecho': "
                                            "'gestão por resultados', 'titulo': 'Detalhe'}"),
                            LATER),
               S8("0 1"));
    CHECK(db_load_discursive_answer(db, arena, e.id, &a, &found, &error));
    CHECK_EQ_INT(a.mark_count, 1);
    CHECK_EQ_INT(a.score_count, 2);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM discursiva_apontamento"), S8("1"));

    // Uma correção só de veredito, sem nota nem apontamentos.
    i64 brief = test_answer(db, arena, "ce-eficiencia-discursiva",
                            S8("A eficiência entrou no art. 37 pela EC 19/1998."), TEST_ONE_LINE, 1,
                            nullptr);
    Str8 verdict_only = test_json(
        arena, str8_fmt(arena,
                        "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': 'claude', "
                        "'correcoes': [{'resposta': %lld, 'veredito': 'parcial', "
                        "'documento': 'Só a origem: falta o conteúdo e o exemplo.'}]}",
                        (long long) brief));
    CHECK_STR8(test_correct(db, arena, verdict_only, LATER), S8("1 0"));
    CHECK(db_load_discursive_answer(db, arena, brief, &a, &found, &error));
    CHECK_EQ_INT(a.state, DB_DISC_CORRECTED);
    CHECK_EQ_INT(a.verdict, DB_VERDICT_PARTIAL);
    CHECK_EQ_INT(a.grade_max, 0);
    CHECK_EQ_INT(a.mark_count, 0);

    // As recusas contra o banco e as da forma.
    i64 short_wrong = test_answer(db, arena, "cg-bioma-sc", S8("Pampa"), TEST_ONE_LINE, 1, nullptr);
    struct {
        Str8 json;
        const char *expected;
    } cases[] = {
        {test_correction(arena, 9999,
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'x', 'titulo': 'x'}"),
         "correcoes[0].resposta: a resposta 9999 não existe (a ferramenta lista as respostas: "
         "respostas --pendentes)"},
        {test_correction(arena, e.id,
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'Constituição Federal', "
                         "'titulo': 'x'}"),
         str8_to_cstr(arena,
                      str8_fmt(arena,
                               "correcoes[0].apontamentos[0].trecho: o trecho \"Constituição "
                               "Federal\" não está na resposta %lld (copie do texto corrido que "
                               "a ferramenta mostra, exatamente, sem as quebras das linhas da "
                               "folha)",
                               (long long) e.id))},
        {test_correction(arena, e.id,
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'Portanto', 'linha': 2, "
                         "'titulo': 'x'}"),
         "correcoes[0].apontamentos[0].trecho: o trecho \"Portanto\" não começa na linha 2 (ele "
         "está na linha 6)"},
        {test_correction(arena, e.id,
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'eficiência', 'ocorrencia': 3, "
                         "'titulo': 'x'}"),
         "correcoes[0].apontamentos[0].trecho: o trecho \"eficiência\" aparece 2 vez(es) na "
         "resposta (ocorrencia 3)"},
        {test_correction(arena, e.id,
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'eficiência', 'ocorrencia': 1, "
                         "'linha': 1, 'titulo': 'x'}"),
         "correcoes[0].apontamentos[0].linha: diga a vez do trecho pela ocorrencia ou pela "
         "linha, não pelas duas"},
        {test_correction(arena, e.id,
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'Portanto', 'titulo': 'x'}, "
                         "{'numero': 1, 'tipo': 'erro', 'trecho': 'Portanto', 'titulo': 'y'}"),
         "correcoes[0].apontamentos[1].numero: o apontamento 1 já existe em "
         "correcoes[0].apontamentos[0]"},
        {test_correction(arena, e.id,
                         "{'numero': 1, 'tipo': 'nota', 'trecho': 'Portanto', 'titulo': 'x'}"),
         "correcoes[0].apontamentos[0].tipo: \"nota\" não é um valor válido (use erro, atencao, "
         "acerto ou sugestao)"},
        {test_json(arena, str8_fmt(arena,
                                   "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': "
                                   "'claude', 'correcoes': [{'resposta': %lld, 'veredito': "
                                   "'certa', 'documento': 'Vale.'}]}",
                                   (long long) short_wrong)),
         str8_to_cstr(arena, str8_fmt(arena,
                                      "correcoes[0].resposta: a resposta %lld é de uma questão "
                                      "\"curta\": o app a confere e o dono marca certa ou errada "
                                      "(a curta não tem correção do agente)",
                                      (long long) short_wrong))},
        {test_json(arena, str8_fmt(arena,
                                   "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': "
                                   "'claude', 'correcoes': [{'resposta': %lld, 'nota': 11, "
                                   "'nota_max': 10, 'documento': 'x'}]}",
                                   (long long) e.id)),
         "correcoes[0].nota: a nota 11 passa da máxima 10"},
        {test_json(arena, str8_fmt(arena,
                                   "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': "
                                   "'claude', 'correcoes': [{'resposta': %lld, 'nota': 5, "
                                   "'documento': 'x'}]}",
                                   (long long) e.id)),
         "correcoes[0].nota_max: nota e nota_max andam juntas (a nota sobre a máxima: 8.5 de 10)"},
        {test_json(arena, str8_fmt(arena,
                                   "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': "
                                   "'dono', 'correcoes': [{'resposta': %lld, 'documento': 'x'}]}",
                                   (long long) e.id)),
         "autor: \"dono\" não é um agente (use claude, codex ou gemini)"},
        {test_json(arena, str8_fmt(arena,
                                   "{'formato': 'concurseiro-correcoes', 'versao': 1, 'autor': "
                                   "'claude', 'correcoes': [{'resposta': %lld}]}",
                                   (long long) e.id)),
         "correcoes[0].documento: campo obrigatório ausente"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        test_refused_correction(db, arena, cases[i].json, cases[i].expected);
    }

    db_close(db);
    arena_destroy(arena);
}

// ---- O Cronograma e a formatação -------------------------------------------------------------

// Um plano de 21/11 em que o bloco de escrita cita as discursivas `list` (JSON de uma lista, com
// aspas simples) e a teoria cita a peça.
static Str8 test_plan(Arena *arena, const char *list)
{
    return test_json(
        arena,
        str8_fmt(arena,
                 "{'formato':'concurseiro-cronograma','versao':1,'plano':{'chave':'plano-escrita',"
                 "'autor':'claude','escrito_em':'2026-11-20 07:00:00'},'dias':[{'data':"
                 "'2026-11-21','blocos':[{'chave':'teoria','tipo':'teoria','titulo':'Contratação "
                 "direta','minutos':60,'discursivas':['peca-parecer-dispensa']},{'chave':'escrita',"
                 "'tipo':'discursiva','titulo':'Escrita','minutos':90,'discursivas':%s}]}]}",
                 list));
}

static Str8 test_plan_import(Db *db, Arena *arena, Str8 json)
{
    Db_CronoImportStats stats = {};
    Str8 error = {};
    if (!db_import_cronograma(db, arena, json, S8(NOW), &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    return str8_fmt(arena, "%u %u %u", stats.new_days, stats.changed_days, stats.same_days);
}

// O bloco cita discursivas (até 6, vivas, do cargo e validadas, sem repetir), na ordem do arquivo;
// a reimportação igual não muda o dia; o dia em JSON as devolve; a leitura do bloco traz cada uma
// com o estado da última resposta; o tipo de bloco "discursiva" existe.
TEST(test_crono_discursivas)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    Str8 plan = test_plan(arena, "['red-eficiencia-servicos','cg-bioma-sc']");
    CHECK_STR8(test_plan_import(db, arena, plan), S8("1 0 0"));
    CHECK_STR8(test_plan_import(db, arena, plan), S8("0 0 1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT bloco, discursiva, ordem FROM crono_bloco_discursiva "
                         "ORDER BY bloco, ordem"),
               S8("escrita|red-eficiencia-servicos|0\nescrita|cg-bioma-sc|1\n"
                  "teoria|peca-parecer-dispensa|0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT json_extract(json, '$.blocos[1].tipo'), "
                         "json_extract(json, '$.blocos[1].discursivas') FROM v_crono_dia_json"),
               S8("discursiva|[\"red-eficiencia-servicos\",\"cg-bioma-sc\"]"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT nome, icone FROM crono_tipo WHERE chave = 'discursiva'"),
        S8("Discursiva|pen-nib"));
    // A leitura do bloco: a ordem do arquivo e o estado; a curta respondida certa aparece
    // conferida.
    (void) test_answer(db, arena, "cg-bioma-sc", S8("Mata Atlântica"), TEST_ONE_LINE, 1, nullptr);
    Db_CronoLinks links = {};
    Str8 error = {};
    CHECK(db_load_crono_links(db, arena, S8("2026-11-21"), 1, &links, &error));
    const Db_CronoBlockLinks *writing = nullptr;
    for (u32 i = 0; i < links.count; i++) {
        if (str8_equal(links.blocks[i].block, S8("escrita"))) {
            writing = &links.blocks[i];
        }
    }
    CHECK(writing != nullptr);
    if (writing != nullptr) {
        CHECK_EQ_INT(writing->discursive_count, 2);
        if (writing->discursive_count == 2) {
            CHECK_STR8(writing->discursives[0].key, S8("red-eficiencia-servicos"));
            CHECK(writing->discursives[0].kind == DB_DISC_REDACAO);
            CHECK(writing->discursives[0].state == DB_DISC_NONE);
            CHECK_EQ_INT(writing->discursives[0].lines_max, 30);
            CHECK_STR8(writing->discursives[1].key, S8("cg-bioma-sc"));
            CHECK(writing->discursives[1].state == DB_DISC_CHECKED);
        }
    }
    // As recusas: nada muda no dia.
    Str8 before = test_rows(db, arena, "SELECT * FROM crono_bloco_discursiva ORDER BY 1, 2, 3");
    CHECK_STR8(test_plan_import(db, arena, test_plan(arena, "['nao-existe']")),
               S8("falhou: dias[0].blocos[1].discursivas[0]: \"nao-existe\" não é a chave de uma "
                  "discursiva viva (importe as discursivas antes do cronograma; a ferramenta lista "
                  "as chaves: discursivas)"));
    CHECK_STR8(test_plan_import(db, arena, test_plan(arena, "['cg-bioma-sc','cg-bioma-sc']")),
               S8("falhou: dias[0].blocos[1].discursivas[1]: \"cg-bioma-sc\" repete "
                  "dias[0].blocos[1].discursivas[0]"));
    // Sem limite de planejamento: a lista só para no teto técnico de 100.
    char many[1024] = "[";
    for (u32 i = 0; i < 101; i++) {
        u64 at = strlen(many);
        snprintf(many + at, sizeof many - at, "%s'd%u'%s", i > 0 ? "," : "", i,
                 i == 100 ? "]" : "");
    }
    CHECK_STR8(test_plan_import(db, arena, test_plan(arena, many)),
               S8("falhou: dias[0].blocos[1].discursivas: a lista tem 101 elementos (máximo 100)"));
    Str8 candidate = test_edit(arena, TEST_EMBED(test_discursivas_data),
                               "json_remove(json_set(?1, '$.discursivas[0].estado', 'candidata'), "
                               "'$.discursivas[0].validacao', '$.discursivas[0].validada_em')");
    CHECK_STR8(test_import(db, arena, candidate, LATER), S8("0 1 3 0"));
    CHECK_STR8(test_plan_import(db, arena, test_plan(arena, "['cg-bioma-sc']")),
               S8("falhou: dias[0].blocos[1].discursivas[0]: a discursiva \"cg-bioma-sc\" está "
                  "\"candidata\": o bloco só leva discursivas validadas"));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM crono_bloco_discursiva ORDER BY 1, 2, 3"),
               before);
    db_close(db);
    arena_destroy(arena);
}

// A conclusão do bloco (migrações 39 e 40): a curta respondida conta como feita, mesmo errada (a
// conferência é a correção dela); a redação enviada espera a correção ("aguardando_correcao", não
// atraso) e o bloco conclui sozinho com ela; o agente não conclui um bloco com itens.
TEST(test_crono_conclusao)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    CHECK_STR8(
        test_plan_import(db, arena, test_plan(arena, "['red-eficiencia-servicos','cg-bioma-sc']")),
        S8("1 0 0"));
    const char *state = "SELECT b.bloco, b.situacao, b.itens, b.itens_feitos, b.itens_aguardando, "
                        "coalesce(b.concluido_por, '-'), coalesce(b.concluido_em, '-') "
                        "FROM v_bloco AS b WHERE b.data = '2026-11-21' ORDER BY b.ordem";
    CHECK_STR8(test_rows(db, arena, state),
               S8("teoria|atrasado|1|0|0|-|-\nescrita|atrasado|2|0|0|-|-"));
    Db_Verdict verdict = DB_VERDICT_NONE;
    i64 curta = test_answer(db, arena, "cg-bioma-sc", S8("Cerrado"), TEST_ONE_LINE, 1, &verdict);
    CHECK(verdict == DB_VERDICT_WRONG);
    CHECK_STR8(test_rows(db, arena, state),
               S8("teoria|atrasado|1|0|0|-|-\nescrita|atrasado|2|1|0|-|-"));
    Str8 error = {};
    CHECK(db_discursive_set_checked(db, arena, curta, true, S8(LATER), &error));
    TestEssay e = test_essay(db, arena);
    CHECK(e.id > 0);
    CHECK_STR8(test_rows(db, arena, state),
               S8("teoria|atrasado|1|0|0|-|-\nescrita|aguardando_correcao|2|1|1|-|-"));
    CHECK(!db_set_crono_block_done(db, arena, S8("2026-11-21"), S8("escrita"), true, S8(LATER),
                                   (Str8) {}, &error));
    CHECK(str8_starts_with(error, S8("o bloco \"escrita\" de 2026-11-21 tem 2 itens (1 feito)")));
    const char *marks =
        "{'numero': 1, 'tipo': 'acerto', 'trecho': 'um dever da Administração Pública', "
        "'categoria': 'Tese', 'titulo': 'Tese clara', 'comentario': 'A tese aparece logo.'}";
    CHECK_STR8(test_correct(db, arena, test_correction(arena, e.id, marks), LATER), S8("1 0"));
    CHECK_STR8(test_rows(db, arena, state),
               S8("teoria|atrasado|1|0|0|-|-\nescrita|concluido|2|2|0|auto|" LATER));
    db_close(db);
    arena_destroy(arena);
}

// Um objetivo do agente no bloco (migração 50): ele conta como item e, por fazer com o resto feito
// ou esperando a correção, deixa o bloco "aguardando_agente" (não é atraso); concluído pelo agente,
// o bloco conclui sozinho.
TEST(test_crono_objetivo_agente)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    Str8 plan = test_json(
        arena, S8("{'formato':'concurseiro-cronograma','versao':1,'plano':{'chave':'plano-escrita',"
                  "'autor':'claude','escrito_em':'2026-11-20 07:00:00'},'dias':[{'data':"
                  "'2026-11-21','blocos':[{'chave':'escrita','tipo':'discursiva','titulo':"
                  "'Escrita','minutos':90,'discursivas':['red-eficiencia-servicos'],'tarefas':"
                  "[{'chave':'conversa','texto':'Conversar sobre a redação com o agente',"
                  "'conclui':'agente'}]}]}]}"));
    CHECK_STR8(test_plan_import(db, arena, plan), S8("1 0 0"));
    const char *state = "SELECT situacao, itens, itens_feitos, itens_aguardando, itens_agente, "
                        "coalesce(concluido_por, '-') FROM v_bloco WHERE data = '2026-11-21'";
    CHECK_STR8(test_rows(db, arena, state), S8("atrasado|2|0|0|1|-"));
    TestEssay e = test_essay(db, arena);
    CHECK(e.id > 0);
    // A redação espera a correção e o objetivo, o agente: um estado só.
    CHECK_STR8(test_rows(db, arena, state), S8("aguardando_agente|2|0|1|1|-"));
    const char *marks =
        "{'numero': 1, 'tipo': 'acerto', 'trecho': 'um dever da Administração Pública', "
        "'categoria': 'Tese', 'titulo': 'Tese clara', 'comentario': 'A tese aparece logo.'}";
    CHECK_STR8(test_correct(db, arena, test_correction(arena, e.id, marks), LATER), S8("1 0"));
    CHECK_STR8(test_rows(db, arena, state), S8("aguardando_agente|2|1|0|1|-"));
    Str8 error = {};
    Db_ConclusionImportStats stats = {};
    CHECK(db_import_conclusoes(
        db, arena,
        S8("{\"formato\": \"concurseiro-conclusoes\", \"versao\": 1, \"autor\": \"claude\", "
           "\"conclusoes\": [{\"data\": \"2026-11-21\", \"bloco\": \"escrita\", \"tarefa\": "
           "\"conversa\", \"concluida\": true, \"em\": \"2026-11-21 10:00:00\"}]}"),
        S8("2026-11-21 10:05:00"), &stats, &error));
    CHECK_STR8(test_rows(db, arena, state), S8("concluido|2|2|0|0|auto"));
    db_close(db);
    arena_destroy(arena);
}

// O acervo da aba Questões com as discursivas: elas contam como questões no total e nas
// respondidas; a curta, no acerto; as longas corrigidas, na nota média (milésimos da máxima). Os
// grupos: o assunto conta as ligadas a ele ou abaixo dele.
TEST(test_acervo_discursivas)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    (void) test_answer(db, arena, "cg-bioma-sc", S8("Mata Atlântica"), TEST_ONE_LINE, 1, nullptr);
    TestEssay e = test_essay(db, arena);
    const char *marks = "{'numero': 1, 'tipo': 'acerto', 'trecho': 'Portanto', 'titulo': 'x'}";
    CHECK_STR8(test_correct(db, arena, test_correction(arena, e.id, marks), LATER), S8("1 0"));
    Db_QuestionsHome home = {};
    Str8 error = {};
    CHECK(db_load_questions_home(db, arena, S8("2026-11-21"), &home, &error));
    CHECK_EQ_INT(home.stock_total, 4);
    CHECK_EQ_INT(home.done, 2);
    CHECK_EQ_INT(home.graded, 1);
    CHECK_EQ_INT(home.correct, 1);
    CHECK_EQ_INT(home.essays.total, 3);
    CHECK_EQ_INT(home.essays.graded, 1);
    CHECK_EQ_INT(home.essays.points, 650);
    CHECK_EQ_INT(home.stock_origin[2], 4); // geradas
    // A Evolução conta o mesmo acervo e as mesmas feitas (só as objetivas), no total e por matéria;
    // a primeira resposta discursiva começa a preparação (migração 53).
    Db_Evolution evo = {};
    CHECK(db_load_evolution(db, arena, S8("2026-11-21"), 0, &evo, &error));
    CHECK_EQ_INT(evo.bank, home.stock_total);
    CHECK_EQ_INT(evo.bank_done, home.done);
    for (u32 m = 0; m < evo.materia_count && m < home.materia_count; m++) {
        CHECK_EQ_INT(evo.materias[m].bank, home.materias[m].total);
        CHECK_EQ_INT(evo.materias[m].bank_done, home.materias[m].done);
    }
    CHECK(evo.preparation_first.len == 10);
    // O tempo de escrita das discursivas avulsas é tempo de estudo (migração 54): as duas
    // respostas (600 s cada) no dia da entrega, nas duas visões e nas horas da Evolução.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*), sum(segundos) FROM v_tempo_estudo "
                         "WHERE origem = 'discursiva'"),
               S8("2|1200"));
    CHECK_STR8(test_rows(db, arena, "SELECT sum(segundos) FROM v_tempo_estudo_dia"),
               test_rows(db, arena, "SELECT sum(segundos) FROM v_tempo_estudo"));
    CHECK(evo.time.seconds >= 1200);
    Str8List rows = {};
    for (u32 m = 0; m < home.materia_count; m++) {
        const Db_QuestionMateriaRow *materia = &home.materias[m];
        if (materia->total == 0) {
            continue;
        }
        str8_list_push(arena, &rows,
                       str8_fmt(arena, "%.*s %u/%u/%u/%u %u/%u/%u", (int) materia->name.len,
                                (const char *) materia->name.data, materia->total, materia->done,
                                materia->graded, materia->correct, materia->essays.total,
                                materia->essays.graded, materia->essays.points));
        for (u32 k = 0; k < materia->topic_count; k++) {
            const Db_QuestionTopicRow *t = &materia->topics[k];
            str8_list_push(arena, &rows,
                           str8_fmt(arena, "  %.*s %u/%u/%u/%u %u/%u/%u", (int) t->name.len,
                                    (const char *) t->name.data, t->total, t->done, t->graded,
                                    t->correct, t->essays.total, t->essays.graded,
                                    t->essays.points));
        }
    }
    CHECK_STR8(str8_list_join(arena, &rows, S8("\n")),
               S8("Conhecimentos Gerais 1/1/1/1 0/0/0\n"
                  "  Brasil e Estado de Santa Catarina 1/1/1/1 0/0/0\n"
                  "Conhecimentos Específicos 3/1/0/0 3/1/650\n"
                  "  Administração Pública 2/1/0/0 2/1/650\n"
                  "  Licitações e contratos administrativos 1/0/0/0 1/0/0"));
    // A lista do assunto: as discursivas ligadas a ele ou abaixo; a do Geral, as presas à matéria.
    Db_DiscursiveList list = {};
    CHECK(db_load_discursives(
        db, arena, S8("concordia-2026/analista-gestao-administrativa/conhecimentos-especificos"),
        false, &list, &error));
    CHECK_EQ_INT(list.count, 3);
    CHECK(db_load_discursives(
        db, arena, S8("concordia-2026/analista-gestao-administrativa/conhecimentos-especificos"),
        true, &list, &error));
    CHECK_EQ_INT(list.count, 0);
    CHECK(db_load_discursives(db, arena,
                              S8("concordia-2026/analista-gestao-administrativa/"
                                 "conhecimentos-especificos/administracao-publica"),
                              false, &list, &error));
    CHECK_EQ_INT(list.count, 2);
    if (list.count == 2) {
        CHECK_STR8(list.items[0].origin_name, S8("Gerada por IA"));
    }
    db_close(db);
    arena_destroy(arena);
}

// Importa um arquivo de questões (as baterias): "novas alteradas iguais" das baterias, ou a falha.
static Str8 test_battery_import(Db *db, Arena *arena, const char *baterias)
{
    Str8 json = test_json(
        arena, str8_fmt(arena,
                        "{'formato':'concurseiro-questoes','versao':1,'lote':{'chave':'b-1',"
                        "'autor':'claude','escrito_em':'2026-11-20 07:00:00'},'baterias':%s}",
                        baterias));
    Db_QuestionImportStats stats = {};
    Str8 error = {};
    if (!db_import_questoes(db, arena, json, S8(NOW), &stats, &error)) {
        return str8_fmt(arena, "falhou: %.*s", (int) error.len, (const char *) error.data);
    }
    return test_rows(db, arena,
                     "SELECT group_concat(bateria || ':' || discursiva || ':' || ordem || ':' || "
                     "valor_centesimos, ',') FROM bateria_discursiva");
}

// As discursivas nas baterias (migração 42): a lista "discursivas" (chave e valor em pontos, depois
// das objetivas), as recusas, e a bateria do bloco que só conclui com as discursivas feitas (a
// curta respondida, a longa corrigida), esperando a correção como a discursiva do bloco.
TEST(test_bateria_discursivas)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    CHECK_STR8(test_battery_import(db, arena,
                                   "[{'chave':'b-escrita','titulo':'Escrita','discursivas':["
                                   "{'chave':'cg-bioma-sc','valor':1},"
                                   "{'chave':'red-eficiencia-servicos','valor':4.5}]}]"),
               S8("b-escrita:cg-bioma-sc:1:100,b-escrita:red-eficiencia-servicos:2:450"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT discursiva, tipo, valor FROM v_bateria_discursiva ORDER BY ordem"),
               S8("cg-bioma-sc|curta|1.0\nred-eficiencia-servicos|redacao|4.5"));
    // As recusas: sem nada; o valor; a chave que não está no banco; repetida.
    struct {
        const char *baterias;
        const char *expected;
    } cases[] = {
        {"[{'chave':'b-x','titulo':'X'}]",
         "falhou: baterias[0]: a bateria precisa de questoes, de discursivas ou das duas"},
        {"[{'chave':'b-x','titulo':'X','discursivas':[{'chave':'cg-bioma-sc'}]}]",
         "falhou: baterias[0].discursivas[0].valor: campo obrigatório ausente (quanto a discursiva "
         "vale na nota, em pontos)"},
        {"[{'chave':'b-x','titulo':'X','discursivas':[{'chave':'cg-bioma-sc','valor':1.255}]}]",
         "falhou: baterias[0].discursivas[0].valor: tem mais de duas casas decimais"},
        {"[{'chave':'b-x','titulo':'X','discursivas':[{'chave':'cg-bioma-sc','valor':0}]}]",
         "falhou: baterias[0].discursivas[0].valor: precisa ser um número de 0.01 a 1000"},
        {"[{'chave':'b-x','titulo':'X','discursivas':['cg-bioma-sc']}]",
         "falhou: baterias[0].discursivas[0]: precisa ser um objeto ({ \"chave\": ..., \"valor\": "
         "... })"},
        {"[{'chave':'b-x','titulo':'X','discursivas':[{'chave':'nao-existe','valor':1}]}]",
         "falhou: baterias[0].discursivas[0].chave: a discursiva \"nao-existe\" não existe no "
         "banco "
         "(importe as discursivas antes: a bateria só leva discursivas que já estão no banco, do "
         "edital deste arquivo)"},
        {"[{'chave':'b-x','titulo':'X','discursivas':[{'chave':'cg-bioma-sc','valor':1},"
         "{'chave':'cg-bioma-sc','valor':2}]}]",
         "falhou: baterias[0].discursivas[1].chave: \"cg-bioma-sc\" repete "
         "baterias[0].discursivas[0]"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 got = test_battery_import(db, arena, cases[i].baterias);
        CHECK(str8_starts_with(got, str8_cstr(cases[i].expected)));
        if (!str8_starts_with(got, str8_cstr(cases[i].expected))) {
            fprintf(stderr, "    caso %u: %.*s\n", i, (int) got.len, (const char *) got.data);
        }
    }
    // O bloco que cita a bateria: conclui com a curta respondida e a redação corrigida.
    Str8 plan = test_json(
        arena, S8("{'formato':'concurseiro-cronograma','versao':1,'plano':{'chave':'plano-b',"
                  "'autor':'claude','escrito_em':'2026-11-20 07:00:00'},'dias':[{'data':"
                  "'2026-11-21','blocos':[{'chave':'treino','tipo':'questoes','titulo':'Treino',"
                  "'minutos':60,'baterias':['b-escrita']}]}]}"));
    CHECK_STR8(test_plan_import(db, arena, plan), S8("1 0 0"));
    const char *state = "SELECT situacao, itens, itens_feitos, itens_aguardando FROM v_bloco "
                        "WHERE data = '2026-11-21' AND bloco = 'treino'";
    CHECK_STR8(test_rows(db, arena, state), S8("atrasado|1|0|0"));
    (void) test_answer(db, arena, "cg-bioma-sc", S8("Cerrado"), TEST_ONE_LINE, 1, nullptr);
    CHECK_STR8(test_rows(db, arena, state), S8("atrasado|1|0|0"));
    TestEssay e = test_essay(db, arena);
    CHECK_STR8(test_rows(db, arena, state), S8("aguardando_correcao|1|0|1"));
    const char *marks = "{'numero': 1, 'tipo': 'acerto', 'trecho': 'Portanto', 'titulo': 'x'}";
    CHECK_STR8(test_correct(db, arena, test_correction(arena, e.id, marks), LATER), S8("1 0"));
    CHECK_STR8(test_rows(db, arena, state), S8("concluido|1|1|0"));
    db_close(db);
    arena_destroy(arena);
}

// As discursivas na prova do simulado (migração 43): depois das objetivas, com o valor de cada
// uma; o rascunho da sessão aberta volta ao retomar; a entrega faz do rascunho com texto a resposta
// presa à sessão (a curta, conferida ali; a em branco vale zero), e o máximo soma os valores. A
// nota é parcial enquanto a longa espera a correção, e soma os pontos dela quando o agente corrige.
TEST(test_simulado_discursivas)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    Db_QuestionImportStats stats = {};
    Str8 error = {};
    CHECK(db_import_questoes(db, arena, TEST_EMBED(test_treino_data), S8(NOW), &stats, &error));
    Str8 json = test_json(
        arena, S8("{'formato':'concurseiro-questoes','versao':1,'lote':{'chave':'s-1','autor':"
                  "'claude','escrito_em':'2026-11-20 07:00:00'},'simulados':[{'chave':'sim-misto',"
                  "'titulo':'Simulado misto','duracao_min':60,'questoes':['ce-modalidades-01',"
                  "'ce-modalidades-02'],'discursivas':[{'chave':'cg-bioma-sc','valor':1},"
                  "{'chave':'peca-parecer-dispensa','valor':6},"
                  "{'chave':'ce-eficiencia-discursiva','valor':2}]}]}"));
    CHECK(db_import_questoes(db, arena, json, S8(NOW), &stats, &error));
    Db_SimuladoSession s = {};
    CHECK(db_simulado_start(db, arena, S8("sim-misto"), S8("2026-11-21 08:00:00"), &s, &error));
    CHECK_EQ_INT(s.item_count, 2);
    CHECK_EQ_INT(s.essay_count, 3);
    if (s.essay_count != 3) {
        db_close(db);
        arena_destroy(arena);
        return;
    }
    CHECK_EQ_INT(s.essays[0].ordinal, 3);
    CHECK_STR8(s.essays[1].key, S8("peca-parecer-dispensa"));
    CHECK_EQ_INT(s.essays[1].value_cents, 600);
    // O rascunho: a curta, a peça (com o título em negrito) e a discursiva em branco.
    const u32 one[] = {0};
    CHECK(db_simulado_save_draft(db, arena, s.id, S8("cg-bioma-sc"), S8("Mata Atlântica"), nullptr,
                                 0, one, 1, 30, S8("2026-11-21 08:10:00"), &error));
    Str8 peca = S8("PARECER\nTrata-se de dispensa emergencial.\n");
    u8 style[64] = {0};
    for (u32 i = 0; i < 7; i++) {
        style[i] = DB_DISC_BOLD;
    }
    const u32 lines[] = {0, 8, 200};
    CHECK(db_simulado_save_draft(db, arena, s.id, S8("peca-parecer-dispensa"), peca, style, 0,
                                 lines, 3, 600, S8("2026-11-21 08:20:00"), &error));
    CHECK(!db_simulado_save_draft(db, arena, s.id, S8("red-eficiencia-servicos"), S8("x"), nullptr,
                                  0, one, 1, 1, S8("2026-11-21 08:20:00"), &error));
    CHECK(!db_simulado_save_draft(db, arena, s.id, S8("cg-bioma-sc"), S8("tarde"), nullptr, 0, one,
                                  1, 1, S8("2026-11-21 09:01:00"), &error));
    CHECK(db_load_simulado_session(db, arena, s.id, &s, &error));
    CHECK_STR8(s.essays[0].text, S8("Mata Atlântica"));
    CHECK_STR8(s.essays[1].text, S8("PARECER\nTrata-se de dispensa emergencial."));
    CHECK(s.essays[1].style != nullptr && s.essays[1].style[0] == DB_DISC_BOLD);
    CHECK_EQ_INT(s.essays[1].seconds, 600);
    CHECK_EQ_INT(s.essays[2].text.len, 0);
    // A entrega: a objetiva certa (C) e a errada; a curta conferida certa; a peça espera.
    CHECK(db_simulado_answer(db, arena, s.id, S8("ce-modalidades-01"), S8("C"), false, (Str8) {},
                             40, S8("2026-11-21 08:30:00"), &error));
    CHECK(db_simulado_answer(db, arena, s.id, S8("ce-modalidades-02"), S8("errado"), false,
                             (Str8) {}, 40, S8("2026-11-21 08:31:00"), &error));
    Db_SimuladoRun run = {};
    CHECK(db_simulado_deliver(db, arena, s.id, false, S8("2026-11-21 08:40:00"), &run, &error));
    i32 objective = 0;
    for (u32 i = 0; i < s.item_count; i++) {
        objective += s.items[i].value_cents;
    }
    CHECK_EQ_INT(run.max_cents, objective + 100 + 600 + 200);
    CHECK_EQ_INT(run.score_cents, s.items[0].value_cents + 100);
    CHECK_EQ_INT(run.essays_waiting, 1);
    CHECK(!run.approved);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT discursiva, estado, coalesce(pontos, '-') FROM "
                         "v_simulado_sessao_discursiva ORDER BY ordem"),
               S8("cg-bioma-sc|conferida|100\npeca-parecer-dispensa|pendente|-\n"
                  "ce-eficiencia-discursiva|branco|0"));
    Db_SimuladoSession review = {};
    CHECK(db_load_simulado_review(db, arena, s.id, &review, &error));
    CHECK_EQ_INT(review.essay_count, 3);
    if (review.essay_count == 3) {
        CHECK_EQ_INT(review.essays[0].state, DB_DISC_CHECKED);
        CHECK_EQ_INT(review.essays[0].points, 100);
        CHECK_EQ_INT(review.essays[1].state, DB_DISC_PENDING);
        CHECK_EQ_INT(review.essays[1].points, -1);
        CHECK(review.essays[1].answer > 0);
        CHECK_EQ_INT(review.essays[2].state, DB_DISC_NONE);
        CHECK_EQ_INT(review.essays[2].answer, 0);
    }
    // A peça corrigida (6,5 de 10): a nota soma 600 × 0,65 = 390 e deixa de ser parcial.
    i64 answer = review.essay_count == 3 ? review.essays[1].answer : 0;
    const char *marks = "{'numero': 1, 'tipo': 'acerto', 'trecho': 'Trata-se', 'titulo': 'x'}";
    CHECK_STR8(test_correct(db, arena, test_correction(arena, answer, marks), LATER), S8("1 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT nota_centesimos - objetivas_centesimos, discursivas_aguardando "
                         "FROM v_simulado_sessao"),
               S8("490|0"));
    db_close(db);
    arena_destroy(arena);
}

// A migração 40: a correção que o agente gravou numa curta vira a conferência (um ajuste) e sai.
TEST(test_migracao_curta)
{
    Arena *arena = arena_create(MB(64));
    Str8 error = {};
    Db_Schema v39 = {.migrations = DB_MIGRATIONS, .count = 39};
    Db *db = db_open_schema(arena, S8(":memory:"), &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, &v39,
                            nullptr, &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(db_import_edital(db, arena, TEST_EMBED(test_edital_data), nullptr, &error));
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    // A resposta como a da versão 39 (a gravação de hoje já conhece o rascunho, migração 47): a
    // curta que não bate com as aceitas, conferida errada.
    CHECK(
        sqlite3_exec(db->conn,
                     "INSERT INTO discursiva_resposta (discursiva, versao, numero, texto, linhas, "
                     "segundos, conferida, enviada_em) SELECT chave, versao, 1, "
                     "'Floresta Ombrófila', '[0]', 600, 'errada', '" NOW "' FROM discursiva "
                     "WHERE chave = 'cg-bioma-sc'",
                     nullptr, nullptr, nullptr) == SQLITE_OK);
    i64 id = sqlite3_last_insert_rowid(db->conn);
    Str8 insert = str8_fmt(arena,
                           "INSERT INTO discursiva_correcao (resposta, veredito, documento, autor, "
                           "corrigida_em) VALUES (%lld, 'certa', 'Vale.', 'claude', '" LATER "');",
                           (long long) id);
    CHECK(sqlite3_exec(db->conn, (const char *) insert.data, nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    Str8 migration =
        str8_fmt(arena, "%.*s", (int) DB_MIGRATIONS[39].len, (const char *) DB_MIGRATIONS[39].data);
    int rc = sqlite3_exec(db->conn, (const char *) migration.data, nullptr, nullptr, nullptr);
    CHECK(rc == SQLITE_OK);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    %s\n", sqlite3_errmsg(db->conn));
    }
    CHECK_STR8(test_rows(db, arena,
                         "SELECT conferida, ajustada_em, estado, veredito FROM "
                         "v_discursiva_resposta"),
               S8("certa|" LATER "|conferida|certa"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM discursiva_correcao"), S8("0"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("40"));
    db_close(db);
    arena_destroy(arena);
}

// A formatação da resposta: só o que não é simples vai para o JSON (marcas por trecho, parágrafos
// que não são os simples), e a leitura devolve os estilos byte a byte; sem formatação, NULL.
TEST(test_answer_format)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    // "Título\nTexto em itálico." — o título em negrito e centralizado, o segundo parágrafo com
    // recuo e justificado, "itálico" em itálico e sublinhado.
    Str8 text = S8("Título\nTexto em itálico.");
    u8 style[32] = {};
    ASSERT(text.len < sizeof style);
    u64 newline = str8_find(text, S8("\n"), 0);
    u64 italic = str8_find(text, S8("itálico"), 0);
    for (u64 i = 0; i < newline; i++) {
        style[i] = DB_DISC_BOLD;
    }
    style[newline] = DB_DISC_ALIGN_JUSTIFY | DB_DISC_INDENT;
    for (u64 i = italic; i < italic + S8("itálico").len; i++) {
        style[i] = DB_DISC_ITALIC | DB_DISC_UNDERLINE;
    }
    static const u32 lines[] = {0, 8};
    i64 id = 0;
    Db_Verdict verdict = DB_VERDICT_NONE;
    Str8 error = {};
    CHECK(db_discursive_answer_add(db, arena, S8("red-eficiencia-servicos"), 0, text, style,
                                   DB_DISC_ALIGN_CENTER, lines, 2, 600, S8(NOW), &id, &verdict,
                                   &error));
    Str8 sql = str8_fmt(arena, "SELECT formatacao FROM discursiva_resposta WHERE id = %lld",
                        (long long) id);
    CHECK_STR8(test_rows(db, arena, (const char *) sql.data),
               str8_fmt(arena,
                        "{\"marcas\":[{\"inicio\":0,\"fim\":%llu,\"estilos\":[\"negrito\"]},"
                        "{\"inicio\":%llu,\"fim\":%llu,\"estilos\":[\"italico\",\"sublinhado\"]}],"
                        "\"paragrafos\":[{\"inicio\":0,\"alinhamento\":\"centro\"},"
                        "{\"inicio\":%llu,\"alinhamento\":\"justificado\",\"recuo\":true}]}",
                        (unsigned long long) newline, (unsigned long long) italic,
                        (unsigned long long) (italic + S8("itálico").len),
                        (unsigned long long) (newline + 1)));
    Db_DiscursiveAnswer a = {};
    bool found = false;
    CHECK(db_load_discursive_answer(db, arena, id, &a, &found, &error) && found);
    CHECK_EQ_INT(a.first_paragraph, DB_DISC_ALIGN_CENTER);
    CHECK(a.style != nullptr);
    for (u64 i = 0; a.style != nullptr && i < text.len; i++) {
        CHECK_EQ_INT(a.style[i], style[i]);
    }
    // Sem formatação: a coluna fica NULL e a leitura não traz estilos.
    i64 plain = test_answer(db, arena, "red-eficiencia-servicos", S8("Texto simples."),
                            TEST_ONE_LINE, 1, nullptr);
    sql = str8_fmt(arena, "SELECT formatacao IS NULL FROM discursiva_resposta WHERE id = %lld",
                   (long long) plain);
    CHECK_STR8(test_rows(db, arena, (const char *) sql.data), S8("1"));
    CHECK(db_load_discursive_answer(db, arena, plain, &a, &found, &error) && found);
    CHECK(a.style == nullptr);
    CHECK_EQ_INT(a.first_paragraph, 0);
    // O pior caso: 40 mil caracteres com o estilo trocando a cada um (o JSON passaria de 2 MB). A
    // formatação é cosmética: a resposta grava, com a formatação no teto e o texto inteiro.
    u64 huge_len = 40000;
    u8 *huge = PUSH_ARRAY_NO_ZERO(arena, u8, huge_len);
    u8 *huge_style = PUSH_ARRAY_NO_ZERO(arena, u8, huge_len);
    for (u64 i = 0; i < huge_len; i++) {
        huge[i] = (u8) ('a' + i % 26u);
        huge_style[i] = i % 2u == 0 ? DB_DISC_BOLD : DB_DISC_ITALIC;
    }
    i64 big = 0;
    CHECK(db_discursive_answer_add(db, arena, S8("red-eficiencia-servicos"), 0,
                                   str8(huge, huge_len), huge_style, 0, TEST_ONE_LINE, 1, 600,
                                   S8(NOW), &big, &verdict, &error));
    sql = str8_fmt(arena,
                   "SELECT length(texto) || '|' || (length(formatacao) <= 400000) || '|' || "
                   "json_valid(formatacao) FROM discursiva_resposta WHERE id = %lld",
                   (long long) big);
    CHECK_STR8(test_rows(db, arena, (const char *) sql.data), S8("40000|1|1"));
    db_close(db);
    arena_destroy(arena);
}

// O rascunho de uma discursiva (migração 47): grava e volta com a formatação e o tempo; regravado,
// troca; a folha vazia o apaga; a resposta enviada o apaga na mesma transação.
TEST(test_disc_draft)
{
    Arena *arena = arena_create(MB(64));
    Db *db = test_open(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK_STR8(test_import(db, arena, TEST_EMBED(test_discursivas_data), NOW), S8("4 0 0 0"));
    Str8 key = S8("red-eficiencia-servicos");
    Str8 text = S8("Introdução\nO serviço público deve ser eficiente.");
    u8 style[64] = {};
    ASSERT(text.len < sizeof style);
    u64 newline = str8_find(text, S8("\n"), 0);
    for (u64 i = 0; i < newline; i++) {
        style[i] = DB_DISC_BOLD;
    }
    Str8 error = {};
    Db_DiscDraft draft = {};
    bool found = true;
    CHECK(db_disc_draft_load(db, arena, key, &draft, &found, &error) && !found);
    CHECK(
        db_disc_draft_save(db, arena, key, text, style, DB_DISC_ALIGN_CENTER, 95, S8(NOW), &error));
    CHECK(db_disc_draft_load(db, arena, key, &draft, &found, &error) && found);
    CHECK_STR8(draft.text, text);
    CHECK_EQ_INT(draft.seconds, 95);
    CHECK_EQ_INT(draft.first_paragraph, DB_DISC_ALIGN_CENTER);
    CHECK(draft.style != nullptr);
    for (u64 i = 0; draft.style != nullptr && i < text.len; i++) {
        CHECK_EQ_INT(draft.style[i], style[i]);
    }
    // Regravado sem formatação: o texto novo, o simples.
    CHECK(
        db_disc_draft_save(db, arena, key, S8("Outro começo."), nullptr, 0, 120, S8(NOW), &error));
    CHECK(db_disc_draft_load(db, arena, key, &draft, &found, &error) && found);
    CHECK_STR8(draft.text, S8("Outro começo."));
    CHECK(draft.style == nullptr && draft.seconds == 120);
    // A folha vazia apaga.
    CHECK(db_disc_draft_save(db, arena, key, S8("   "), nullptr, 0, 130, S8(NOW), &error));
    CHECK(db_disc_draft_load(db, arena, key, &draft, &found, &error) && !found);
    // O texto que a resposta recusaria, o rascunho também recusa.
    CHECK(!db_disc_draft_save(db, arena, key, S8("a\x01b"), nullptr, 0, 1, S8(NOW), &error));
    // Enviada a resposta, o rascunho sai junto.
    CHECK(db_disc_draft_save(db, arena, key, text, nullptr, 0, 10, S8(NOW), &error));
    (void) test_answer(db, arena, "red-eficiencia-servicos", S8("A resposta enviada."),
                       TEST_ONE_LINE, 1, nullptr);
    CHECK(db_disc_draft_load(db, arena, key, &draft, &found, &error) && !found);
    db_close(db);
    arena_destroy(arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a inicialização vem antes de tudo.
    if (sqlite3_initialize() != SQLITE_OK || sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_discursivas: não foi possível preparar o SQLite\n");
        return 1;
    }
    RUN_TEST(test_matches);
    RUN_TEST(test_import_example);
    RUN_TEST(test_versions);
    RUN_TEST(test_messages);
    RUN_TEST(test_cargos_discursivas);
    RUN_TEST(test_answers);
    RUN_TEST(test_corrections);
    RUN_TEST(test_crono_discursivas);
    RUN_TEST(test_crono_conclusao);
    RUN_TEST(test_crono_objetivo_agente);
    RUN_TEST(test_migracao_curta);
    RUN_TEST(test_acervo_discursivas);
    RUN_TEST(test_bateria_discursivas);
    RUN_TEST(test_simulado_discursivas);
    RUN_TEST(test_answer_format);
    RUN_TEST(test_disc_draft);
    sqlite3_close(test_sql);
    return test_finish("discursivas");
}
