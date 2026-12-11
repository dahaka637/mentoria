// test_crono.c — testes do Cronograma no módulo db: a migração 2 sobre um banco v1 com dados, o
// formato do arquivo (db_json_format), a importação do exemplo real (a semana de 16 a 22/11 e o
// replanejamento do Codex), a reimportação igual, as recusas pela forma e pelo banco (cada uma com
// o caminho JSON e a mensagem), o arquivo velho (concorrência otimista), o progresso que
// sobrevive, o dia passado, a origem e o descarte com a situação do bloco, db_load_crono com os
// números que a tela mostra, a virada do dia de estudo, as sessões ligadas a blocos (e a adicional
// sem foco), db_changed_elsewhere com duas conexões, as visões dos agentes, um arquivo de 400 dias
// e a linha do tempo dos 6 cenários do agente planejador.
//
// É o porte para C das verificações do protótipo em Python (prova.py e cenarios.py, que rodaram o
// mesmo SQL sobre o mesmo edital): os números das visões são os da prova, com as sessões das
// atividades adicionais sem bloco (elas não recebem foco). Os arquivos ficam em tests/dados/.
//
// As visões contam "hoje" pelo relógio. O teste troca o relógio do SQLite por um fixo: uma VFS
// que repassa tudo à padrão e só responde a hora (test_clock_set, em UTC). 15:00 em UTC cai no
// mesmo dia de estudo (virada às 04:00) em qualquer fuso de UTC−11 a UTC+12, e test_clock_set
// confere o dia que as visões veem. O módulo entra inteiro (build em unidade única): o teste
// alcança a conexão por dentro (Db.conn) para ler as visões como um agente.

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
static const u8 test_semana_data[] = {
#embed "dados/semana-2026-11-16.json"
};
static const u8 test_replano_data[] = {
#embed "dados/replanejamento-2026-11-19.json"
};
static const u8 test_guia_data[] = {
#embed "dados/ia-exemplo.json"
};
static const u8 test_cenario_1[] = {
#embed "dados/cenarios/1-rodizio-2026-11-09.json"
};
static const u8 test_cenario_2[] = {
#embed "dados/cenarios/2-simulado-2026-11-21.json"
};
static const u8 test_cenario_3[] = {
#embed "dados/cenarios/3-revisao-espacada-2026-11-15.json"
};
static const u8 test_cenario_4[] = {
#embed "dados/cenarios/4-reta-final-2027-01-17.json"
};
static const u8 test_cenario_5[] = {
#embed "dados/cenarios/5-dia-leve-2026-11-15.json"
};
static const u8 test_cenario_6[] = {
#embed "dados/cenarios/6-replanejamento-2026-11-19.json"
};

#define TEST_EMBED(data) ((Str8) {data, sizeof(data)})

static const Str8 test_edital = {test_edital_data, sizeof(test_edital_data)};
static const Str8 test_semana = {test_semana_data, sizeof(test_semana_data)};
static const Str8 test_replano = {test_replano_data, sizeof(test_replano_data)};
static const Str8 test_guia = {test_guia_data, sizeof(test_guia_data)};

#define C "concordia-2026/analista-gestao-administrativa"

// Conexão do SQLite à parte, só para montar arquivos (json_set...) e fazer contas de data.
static sqlite3 *test_sql;

// ---- Relógio de teste ---------------------------------------------------------------------------

static sqlite3_vfs test_clock_vfs;
static sqlite3_int64 test_clock_ms; // dia juliano × 86400000, como xCurrentTimeInt64

static int test_clock_now_ms(sqlite3_vfs *vfs, sqlite3_int64 *now)
{
    (void) vfs;
    *now = test_clock_ms;
    return SQLITE_OK;
}

static int test_clock_now(sqlite3_vfs *vfs, double *now)
{
    (void) vfs;
    *now = (double) test_clock_ms / 86400000.0;
    return SQLITE_OK;
}

// A VFS padrão com outro nome e outro relógio, registrada como padrão: os bancos abertos depois
// dela (db_open usa a padrão) veem a hora de test_clock_set. O resto (arquivos, travas) é o da
// VFS do sistema, que recebe a cópia da estrutura com os mesmos dados (pAppData).
static bool test_clock_install(void)
{
    sqlite3_vfs *system = sqlite3_vfs_find(nullptr);
    if (system == nullptr || system->iVersion < 2) {
        return false;
    }
    test_clock_vfs = *system;
    test_clock_vfs.zName = "relogio-de-teste";
    test_clock_vfs.pNext = nullptr;
    test_clock_vfs.xCurrentTime = test_clock_now;
    test_clock_vfs.xCurrentTimeInt64 = test_clock_now_ms;
    return sqlite3_vfs_register(&test_clock_vfs, 1) == SQLITE_OK;
}

// Texto da primeira coluna de `sql` na conexão de apoio, com ?1 = `a` e ?2 = `b`.
static Str8 test_sql_text(Arena *arena, const char *sql, Str8 a, Str8 b)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(test_sql, sql, -1, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        fprintf(stderr, "    SQL de apoio: %s\n    %s\n", sqlite3_errmsg(test_sql), sql);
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
    ASSERT(rc == SQLITE_ROW);
    Str8 out = str8_copy(arena, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    return out;
}

// O relógio passa a `utc` ("AAAA-MM-DD HH:MM:SS", em UTC). `today` é o dia de estudo que as
// visões precisam ver (o fuso da máquina entra na conta).
static void test_clock_set(Db *db, Arena *arena, const char *utc, const char *today)
{
    Str8 ms = test_sql_text(arena, "SELECT CAST(round(julianday(?1) * 86400000.0) AS INTEGER)",
                            str8_cstr(utc), (Str8) {});
    i64 value = 0;
    bool ok = str8_to_i64(ms, &value);
    ASSERT(ok);
    test_clock_ms = value;
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(db->conn, "SELECT hoje FROM v_virada", -1, 0, &stmt, nullptr);
    ASSERT(rc == SQLITE_OK);
    rc = sqlite3_step(stmt);
    ASSERT(rc == SQLITE_ROW);
    Str8 seen = str8_copy(arena, db_column_view(stmt, 0));
    sqlite3_finalize(stmt);
    CHECK_STR8(seen, str8_cstr(today));
}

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

// `edit` é uma expressão SQL sobre ?1 (o arquivo): json_set(?1, '$.versao', 2)...
static Str8 test_edit(Arena *arena, Str8 json, const char *edit)
{
    return test_sql_text(arena, str8_to_cstr(arena, str8_fmt(arena, "SELECT %s", edit)), json,
                         (Str8) {});
}

// Um arquivo de cronograma com o plano dado e os dias `days` (expressão SQL de uma lista, sobre
// ?1 = a semana do exemplo); `discard`, se não for nullptr, é a lista "descartar".
static Str8 test_file(Arena *arena, const char *key, const char *author, const char *written,
                      const char *days, const char *discard)
{
    Str8 sql = str8_fmt(arena,
                        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, "
                        "'plano', json_object('chave', '%s', 'autor', '%s', 'escrito_em', '%s'), "
                        "'dias', %s%s%s)",
                        key, author, written, days, discard != nullptr ? ", 'descartar', " : "",
                        discard != nullptr ? discard : "");
    return test_sql_text(arena, str8_to_cstr(arena, sql), test_semana, (Str8) {});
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

// As linhas de cada tabela do cronograma e das sessões: muda se a importação gravou algo.
static Str8 test_counts(Db *db, Arena *arena)
{
    return test_rows(
        db, arena,
        "SELECT (SELECT count(*) FROM crono_plano), (SELECT count(*) FROM crono_dia), "
        "(SELECT count(*) FROM crono_bloco), (SELECT count(*) FROM crono_tarefa), "
        "(SELECT count(*) FROM crono_bloco_item), "
        "(SELECT count(*) FROM crono_bloco_origem), "
        "(SELECT count(*) FROM crono_bloco_descarte), "
        "(SELECT count(*) FROM crono_dia_versao), "
        "(SELECT count(*) FROM crono_bloco_feito), "
        "(SELECT count(*) FROM crono_tarefa_feito), (SELECT count(*) FROM sessao_foco)");
}

// "novos alterados iguais apagados descartados"
static Str8 test_stats(Arena *arena, const Db_CronoImportStats *stats)
{
    return str8_fmt(arena, "%u %u %u %u %u", stats->new_days, stats->changed_days, stats->same_days,
                    stats->deleted_days, stats->discarded_blocks);
}

static bool test_import(Db *db, Arena *arena, Str8 json, const char *now,
                        Db_CronoImportStats *stats)
{
    Str8 error = {};
    Db_CronoImportStats local = {};
    bool ok = db_import_cronograma(db, arena, json, str8_cstr(now),
                                   stats != nullptr ? stats : &local, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_import_cronograma: %.*s\n", (int) error.len,
                (const char *) error.data);
    } else {
        const Db_CronoImportStats *s = stats != nullptr ? stats : &local;
        test_report_agrees(db, "dia", s->new_days, s->changed_days, s->same_days, s->deleted_days);
        CHECK_EQ_INT(test_report_count(db, "descarte", "novo") +
                         test_report_count(db, "descarte", "alterado"),
                     s->discarded_blocks);
    }
    return ok;
}

// Importa o que deve ser recusado; devolve a mensagem (vazia se foi aceito).
static Str8 test_refused(Db *db, Arena *arena, Str8 json, const char *now)
{
    Str8 error = {};
    bool ok = db_import_cronograma(db, arena, json, str8_cstr(now), nullptr, &error);
    CHECK(!ok);
    CHECK(error.len > 0);
    test_report_refused(db, error);
    return ok ? (Str8) {} : error;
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

// Um banco em memória com o edital real.
static Db *test_base(Arena *arena)
{
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        return nullptr;
    }
    Str8 error = {};
    bool ok = db_import_edital(db, arena, test_edital, nullptr, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_import_edital: %.*s\n", (int) error.len, (const char *) error.data);
        db_close(db);
        return nullptr;
    }
    return db;
}

// Uma cópia do banco em memória (para experimentar sem mexer no original).
static Db *test_copy(Db *db, Arena *arena)
{
    Db *copy = test_open_memory(arena);
    if (copy == nullptr) {
        return nullptr;
    }
    sqlite3_backup *backup = sqlite3_backup_init(copy->conn, "main", db->conn, "main");
    ASSERT(backup != nullptr);
    int rc = sqlite3_backup_step(backup, -1);
    CHECK_EQ_INT(rc, SQLITE_DONE);
    CHECK_EQ_INT(sqlite3_backup_finish(backup), SQLITE_OK);
    return copy;
}

// ---- Progresso de teste ------------------------------------------------------------------------

static void test_mark(Db *db, Arena *arena, const char *key, const char *date)
{
    Str8 keys[] = {str8_fmt(arena, C "/%s", key)};
    Str8 error = {};
    bool ok = db_set_done(db, arena, keys, 1, true, str8_cstr(date), &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_set_done: %.*s\n", (int) error.len, (const char *) error.data);
    }
}

// Uma sessão de `minutes` a partir de `start`; `date` e `block` nullptr = sem bloco.
static Str8 test_session(Db *db, Arena *arena, const char *start, i64 minutes, const char *date,
                         const char *block)
{
    Str8 end = test_sql_text(arena, "SELECT datetime(?1, ?2)", str8_cstr(start),
                             str8_fmt(arena, "+%lld minutes", (long long) minutes));
    Str8 error = {};
    bool ok = db_add_focus_session(db, arena, str8_cstr(start), end, minutes * 60, str8_cstr(date),
                                   str8_cstr(block), nullptr, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_add_focus_session: %.*s\n", (int) error.len,
                (const char *) error.data);
    }
    return error;
}

static void test_task(Db *db, Arena *arena, const char *date, const char *block, const char *task,
                      i32 amount, const char *at)
{
    Str8 error = {};
    bool ok = db_set_crono_task(db, arena, str8_cstr(date), str8_cstr(block), str8_cstr(task),
                                amount, str8_cstr(at), &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_set_crono_task: %.*s\n", (int) error.len,
                (const char *) error.data);
    }
}

static void test_done(Db *db, Arena *arena, const char *date, const char *block, const char *at)
{
    Str8 error = {};
    bool ok = db_set_crono_block_done(db, arena, str8_cstr(date), str8_cstr(block), true,
                                      str8_cstr(at), (Str8) {}, &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_set_crono_block_done: %.*s\n", (int) error.len,
                (const char *) error.data);
    }
}

typedef struct TestTask {
    const char *date;
    const char *block;
    const char *task;
    i32 amount;
    const char *at;
} TestTask;

typedef struct TestSession {
    const char *start;
    i64 minutes;
    const char *date; // nullptr: sem bloco
    const char *block;
} TestSession;

// O que o dono fez (prova.py, progresso_de_teste): semanas anteriores só com edital e foco, e de
// 16 a 19/11 pelo cronograma, até a quinta às 20:42 (Específicos concluído às 20:12; crase
// começada). As revisões adicionais de 16 e 18/11 não recebem foco: as sessões delas são sem bloco.
static void test_progress(Db *db, Arena *arena)
{
    static const char *const marks[][2] = {
        {"lingua-portuguesa/leitura-interpretacao/compreensao-interpretacao", "2026-11-03"},
        {"lingua-portuguesa/leitura-interpretacao/tipologia-textual", "2026-11-03"},
        {"raciocinio-logico/aritmetica/numeros-reais/quatro-operacoes", "2026-11-05"},
        {"lingua-portuguesa/morfologia/classes-palavras", "2026-11-06"},
        {"conhecimentos-gerais/brasil-santa-catarina/aspectos-historicos", "2026-11-07"},
        {"conhecimentos-especificos/administracao-publica/organizacao-administrativa",
         "2026-11-09"},
        {"conhecimentos-especificos/administracao-publica/direta-indireta", "2026-11-09"},
        {"raciocinio-logico/aritmetica/numeros-reais/potenciacao-radiciacao", "2026-11-09"},
        {"lingua-portuguesa/morfologia/flexao/nominal", "2026-11-10"},
        {"lingua-portuguesa/morfologia/flexao/verbal", "2026-11-10"},
        {"conhecimentos-especificos/administracao-publica/centralizacao-descentralizacao",
         "2026-11-10"},
        {"conhecimentos-especificos/administracao-publica/principios-constitucionais",
         "2026-11-11"},
        {"raciocinio-logico/aritmetica/razoes-proporcoes", "2026-11-12"},
        {"conhecimentos-especificos/administracao-publica/atos-administrativos", "2026-11-13"},
        {"conhecimentos-especificos/licitacoes-contratos/planejamento-contratacoes", "2026-11-16"},
        {"conhecimentos-especificos/licitacoes-contratos/licitacao/principios", "2026-11-16"},
        {"lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal", "2026-11-16"},
        {"raciocinio-logico/aritmetica/porcentagem", "2026-11-16"},
        {"conhecimentos-especificos/licitacoes-contratos/licitacao/modalidades", "2026-11-17"},
        {"lingua-portuguesa/concordancia-regencia-crase/concordancia/nominal", "2026-11-17"},
        {"lingua-portuguesa/concordancia-regencia-crase/regencia/verbal", "2026-11-18"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(marks); i++) {
        test_mark(db, arena, marks[i][0], marks[i][1]);
    }
    static const TestSession sessions[] = {
        {"2026-11-03 19:10:00", 95, nullptr, nullptr},
        {"2026-11-05 19:30:00", 80, nullptr, nullptr},
        {"2026-11-09 19:00:00", 150, nullptr, nullptr},
        {"2026-11-10 19:05:00", 130, nullptr, nullptr},
        {"2026-11-11 19:20:00", 110, nullptr, nullptr},
        {"2026-11-12 19:00:00", 75, nullptr, nullptr},
        {"2026-11-13 18:50:00", 120, nullptr, nullptr},
        {"2026-11-16 18:40:00", 62, "2026-11-16", "ce-licitacao"},
        {"2026-11-16 19:50:00", 40, "2026-11-16", "ce-licitacao"},
        {"2026-11-16 20:40:00", 55, "2026-11-16", "lp-concordancia"},
        {"2026-11-16 21:40:00", 40, "2026-11-16", "rl-porcentagem"},
        {"2026-11-16 22:25:00", 12, nullptr, nullptr}, // rev-organizacao, adicional
        {"2026-11-17 19:00:00", 80, "2026-11-17", "ce-modalidades"},
        {"2026-11-17 20:30:00", 45, "2026-11-17", "lp-concordancia-nominal"},
        {"2026-11-18 19:00:00", 70, "2026-11-18", "ce-lc-90"},
        {"2026-11-18 20:20:00", 58, "2026-11-18", "lp-regencia"},
        {"2026-11-18 21:25:00", 18, nullptr, nullptr}, // rev-principios, adicional
        {"2026-11-19 18:30:00", 20, nullptr, nullptr}, // organizando material
        {"2026-11-19 19:00:00", 48, "2026-11-19", "ce-contratacao-direta"},
        {"2026-11-19 19:55:00", 17, "2026-11-19", "ce-contratacao-direta"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(sessions); i++) {
        test_session(db, arena, sessions[i].start, sessions[i].minutes, sessions[i].date,
                     sessions[i].block);
    }
    static const TestTask tasks[] = {
        {"2026-11-16", "ce-licitacao", "lei", 1, "2026-11-16 19:10:00"},
        {"2026-11-16", "ce-licitacao", "resumo", 1, "2026-11-16 19:55:00"},
        {"2026-11-16", "ce-licitacao", "questoes", 15, "2026-11-16 20:30:00"},
        {"2026-11-16", "lp-concordancia", "teoria", 1, "2026-11-16 21:05:00"},
        {"2026-11-16", "lp-concordancia", "questoes", 20, "2026-11-16 21:36:00"},
        {"2026-11-16", "rl-porcentagem", "questoes", 15, "2026-11-16 22:21:00"},
        {"2026-11-17", "ce-modalidades", "lei", 1, "2026-11-17 19:30:00"},
        {"2026-11-17", "ce-modalidades", "quadro", 1, "2026-11-17 19:58:00"},
        {"2026-11-17", "ce-modalidades", "questoes", 15, "2026-11-17 20:21:00"},
        {"2026-11-17", "lp-concordancia-nominal", "teoria", 1, "2026-11-17 20:55:00"},
        {"2026-11-17", "lp-concordancia-nominal", "questoes", 15, "2026-11-17 21:16:00"},
        {"2026-11-18", "ce-lc-90", "leitura", 14, "2026-11-18 20:10:00"},
        {"2026-11-18", "lp-regencia", "teoria", 1, "2026-11-18 20:50:00"},
        {"2026-11-18", "lp-regencia", "questoes", 20, "2026-11-18 21:19:00"},
        {"2026-11-19", "ce-contratacao-direta", "lei", 1, "2026-11-19 19:20:00"},
        {"2026-11-19", "ce-contratacao-direta", "tabela", 1, "2026-11-19 19:46:00"},
        {"2026-11-19", "ce-contratacao-direta", "questoes", 12, "2026-11-19 19:48:00"},
        {"2026-11-19", "ce-contratacao-direta", "questoes", 20, "2026-11-19 20:12:00"},
        {"2026-11-19", "lp-crase", "teoria", 1, "2026-11-19 20:35:00"},
        {"2026-11-19", "lp-crase", "questoes", 8, "2026-11-19 20:42:00"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(tasks); i++) {
        test_task(db, arena, tasks[i].date, tasks[i].block, tasks[i].task, tasks[i].amount,
                  tasks[i].at);
    }
    // Os blocos com objetivos concluem sozinhos no último deles (migração 50); as revisões
    // adicionais, sem itens, só pelo agente.
    static const char *const done[][3] = {
        {"2026-11-16", "rev-organizacao", "2026-11-16 22:38:00"},
        {"2026-11-18", "rev-principios", "2026-11-18 21:44:00"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(done); i++) {
        test_done(db, arena, done[i][0], done[i][1], done[i][2]);
    }
}

// O banco da prova: o edital real, a semana importada "em 15/11" e o progresso até a quinta, 19/11,
// às 20:42. O relógio das visões fica em 19/11.
static Db *test_week(Arena *arena)
{
    Db *db = test_base(arena);
    if (db == nullptr) {
        return nullptr;
    }
    Db_CronoImportStats stats = {};
    if (!test_import(db, arena, test_semana, "2026-11-15 20:41:00", &stats)) {
        db_close(db);
        return nullptr;
    }
    CHECK_STR8(test_stats(arena, &stats), S8("7 0 0 0 0"));
    test_progress(db, arena);
    test_clock_set(db, arena, "2026-11-19 15:00:00", "2026-11-19");
    return db;
}

// ---- Migração ---------------------------------------------------------------------------------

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
    return str8_fmt(arena, "%.*s/concurseiro-test-crono-%d-%s.db", (int) dir.len,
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

// Os dados de um banco da versão 1, tabela a tabela, só com as colunas da versão 1.
static Str8 test_v1_dump(sqlite3 *conn, Arena *arena)
{
    static const char *const tables[] = {
        "SELECT chave, orgao, numero, banca, publicado_em, prova_em, fonte, nota FROM edital",
        "SELECT * FROM cargo ORDER BY chave",
        "SELECT * FROM item ORDER BY chave",
        "SELECT * FROM marcacao ORDER BY item",
        "SELECT * FROM abertura ORDER BY item",
        "SELECT id, inicio, fim, segundos FROM sessao_foco ORDER BY id",
        "SELECT * FROM configuracao ORDER BY chave",
    };
    Str8List list = {};
    for (u32 i = 0; i < ARRAY_COUNT(tables); i++) {
        str8_list_push(arena, &list, test_rows_conn(conn, arena, tables[i]));
    }
    return str8_list_join(arena, &list, S8("\n--\n"));
}

// O banco do dono antes do Cronograma (versão 1, com dados em todas as tabelas), aberto pelo
// programa novo: as migrações 2, 3 e 4 rodam, nada do que havia se perde e o cronograma nasce
// vazio.
TEST(test_migration_from_v1)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "v1");
    test_remove_db(arena, path);
    static const char v1_data[] =
        "INSERT INTO edital VALUES ('e1', 'Prefeitura de Teste', '1/2026', 'Banca', '2026-01-10', "
        "'2026-03-01', 'edital.pdf', 'Nota do edital');"
        "INSERT INTO cargo (chave, edital, nome, vagas, nota_minima_centesimos) "
        "VALUES ('e1/c1', 'e1', 'Cargo Um', '2', 500);"
        "INSERT INTO item (chave, cargo, pai, ordem, nome, nota, icone, questoes, "
        "valor_centesimos) VALUES "
        "('e1/c1/m1', 'e1/c1', NULL, 0, 'Matéria Um', NULL, 'book', 10, 50),"
        "('e1/c1/m1/g1', 'e1/c1', 'e1/c1/m1', 0, 'Grupo', 'Nota', NULL, NULL, NULL),"
        "('e1/c1/m1/g1/a', 'e1/c1', 'e1/c1/m1/g1', 0, 'A', NULL, NULL, NULL, NULL),"
        "('e1/c1/m1/b', 'e1/c1', 'e1/c1/m1', 1, 'B', NULL, NULL, NULL, NULL);"
        "INSERT INTO marcacao (item, concluido_em) VALUES ('e1/c1/m1/g1/a', '2026-11-10'), "
        "('e1/c1/sumiu', "
        "'2026-11-11');"
        "INSERT INTO abertura VALUES ('e1/c1/m1/g1', 1);"
        "INSERT INTO sessao_foco (inicio, fim, segundos) VALUES "
        "('2026-11-18 23:50:00', '2026-11-19 00:20:00', 1800),"
        "('2026-11-19 08:00:00', '2026-11-19 08:50:00', 3000);"
        "INSERT INTO configuracao VALUES ('cargo_ativo', 'e1/c1'), ('tema', 'escuro');";
    sqlite3 *raw = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &raw,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    Str8 error = {};
    bool ok =
        rc == SQLITE_OK && db_exec(raw, arena, "BEGIN", "v1", &error) &&
        db_run_script(raw, arena, DB_MIGRATIONS[0], (Str8) {}, (Str8) {}, "v1", nullptr, &error) &&
        db_run_script(raw, arena, str8_cstr(v1_data), (Str8) {}, (Str8) {}, "v1", nullptr,
                      &error) &&
        db_exec(raw, arena, "COMMIT", "v1", &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    v1: %.*s\n", (int) error.len, (const char *) error.data);
    }
    Str8 before = test_v1_dump(raw, arena);
    CHECK(before.len > 200);
    sqlite3_close(raw);

    Db *db = test_open_at(arena, path, 17, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("17"));
        CHECK_STR8(test_v1_dump(db->conn, arena), before);
        db_close(db);
    }
    // As migrações de depois da 17 (o cargo nos dados) e o resto da conferência.
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
        CHECK_STR8(test_rows(db, arena, "SELECT prova_confirmada FROM edital"), S8("0"));
        CHECK_STR8(test_rows(db, arena, "SELECT count(bloco_data), count(bloco) FROM sessao_foco"),
                   S8("0|0"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT (SELECT group_concat(chave, ' ' ORDER BY ordem) FROM "
                             "crono_tipo), (SELECT count(*) FROM crono_unidade)"),
                   S8("teoria leitura questoes revisao simulado correcao discursiva outro|5"));
        CHECK_STR8(test_counts(db, arena), S8("0|0|0|0|0|0|0|0|0|0|2"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
        Db_Cargo cargo = {};
        CHECK(db_load_cargo(db, arena, &cargo, &error));
        CHECK_EQ_INT(cargo.leaf_count, 2);
        CHECK_EQ_INT(cargo.done_count, 1);
        CHECK(!cargo.prova_confirmada);
        // As sessões antigas contam pelo dia de estudo (a das 23h50 e a meia hora depois, no 18).
        CHECK_STR8(test_rows(db, arena,
                             "SELECT date(inicio, (SELECT desvio FROM v_virada)), sum(segundos) "
                             "FROM sessao_foco GROUP BY 1 ORDER BY 1"),
                   S8("2026-11-18|1800\n2026-11-19|3000"));
        db_close(db);
    }
    // Reaberto, não migra de novo.
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), test_schema_text(arena));
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// A migração 7 (v6 → v7): o bloco ganha "simulado" (vazio nos planos que já existem), o progresso
// de tópicos revisados nasce vazio e o que já estava no banco continua igual.
TEST(test_migration_v6_to_v7)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "v6");
    test_remove_db(arena, path);
    sqlite3 *raw = nullptr;
    int rc = sqlite3_open_v2(str8_to_cstr(arena, path), &raw,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    Str8 error = {};
    bool ok = rc == SQLITE_OK && db_material_register(raw, arena, "v6", &error) &&
              db_exec(raw, arena, "PRAGMA foreign_keys = ON", "v6", &error) &&
              db_exec(raw, arena, "BEGIN", "v6", &error);
    for (u32 i = 0; ok && i < 6; i++) {
        ok = db_run_script(raw, arena, DB_MIGRATIONS[i], (Str8) {}, (Str8) {}, "v6", nullptr,
                           &error);
    }
    ok =
        ok &&
        db_run_script(
            raw, arena,
            str8_cstr("INSERT INTO crono_plano (chave, autor, escrito_em, importado_em) VALUES "
                      "('p', 'claude', '2026-11-19 10:00:00', '2026-11-19 11:00:00');"
                      "INSERT INTO crono_dia (data, plano, titulo) VALUES ('2026-11-20', 1, 'Dia');"
                      "INSERT INTO crono_bloco (data, chave, ordem, tipo, titulo, minutos, "
                      "principal, adicional, bateria) VALUES ('2026-11-20', 'b1', 0, 'revisao', "
                      "'Revisão', 30, 1, 0, 'bat');"
                      "INSERT INTO crono_bloco_item (data, bloco, item, ordem) VALUES "
                      "('2026-11-20', 'b1', 'e/c/m/a', 0);"
                      "INSERT INTO crono_bloco_feito VALUES ('2026-11-20', 'b1', "
                      "'2026-11-20 10:00:00');"),
            (Str8) {}, (Str8) {}, "v6", nullptr, &error) &&
        db_exec(raw, arena, "COMMIT", "v6", &error);
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    v6: %.*s\n", (int) error.len, (const char *) error.data);
    }
    CHECK_STR8(test_rows_conn(raw, arena, "PRAGMA user_version"), S8("6"));
    sqlite3_close(raw);

    Db *db = test_open_at(arena, path, 17, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("17"));
        CHECK_STR8(test_rows(db, arena, "SELECT chave, simulado FROM crono_bloco"), S8("b1|"));
        // A bateria do bloco passou para a lista (migração 11).
        CHECK_STR8(test_rows(db, arena, "SELECT bloco, bateria, ordem FROM crono_bloco_bateria"),
                   S8("b1|bat|0"));
        CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM crono_bloco_feito"), S8("1"));
        CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM crono_bloco_item_feito"), S8("0"));
        CHECK_STR8(test_rows(db, arena, "SELECT item, revisado_em FROM v_bloco_revisao"),
                   S8("e/c/m/a|"));
        CHECK_CONTAINS(test_rows(db, arena, "SELECT json FROM v_crono_dia_json"),
                       "\"baterias\":[\"bat\"]");
        CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
        CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
        db_close(db);
    }
    // Sem edital nenhum no banco, a 18 guarda o plano num cargo de reserva, que nenhuma tela
    // mostra: nada se perde.
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena,
                             "SELECT cargo, chave FROM crono_bloco_todos UNION ALL "
                             "SELECT cargo, bateria FROM crono_bloco_bateria_todos UNION ALL "
                             "SELECT cargo, bloco FROM crono_bloco_feito_todos"),
                   S8("sem-edital/sem-cargo|b1\nsem-edital/sem-cargo|bat\n"
                      "sem-edital/sem-cargo|b1"));
        CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM crono_bloco"), S8("0"));
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// ---- Formato do arquivo ----------------------------------------------------------------------

TEST(test_json_format)
{
    Arena *arena = arena_create(0);
    Db *db = test_open_memory(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 format = {};
    Str8 error = {};
    CHECK(db_json_format(db, arena, test_edital, &format, &error));
    CHECK_STR8(format, S8("concurseiro-edital"));
    CHECK(db_json_format(db, arena, test_semana, &format, &error));
    CHECK_STR8(format, S8("concurseiro-cronograma"));
    // A marca de ordem de bytes dos editores do Windows não atrapalha.
    Str8 bom =
        str8_fmt(arena, "\xEF\xBB\xBF%.*s", (int) test_guia.len, (const char *) test_guia.data);
    CHECK(db_json_format(db, arena, bom, &format, &error));
    CHECK_STR8(format, S8("concurseiro-cronograma"));
    // Um formato que o programa não conhece volta como está: quem chama recusa.
    CHECK(db_json_format(db, arena, S8("{\"formato\": \"concurseiro-notas\"}"), &format, &error));
    CHECK_STR8(format, S8("concurseiro-notas"));

    static const char *const bad[][2] = {
        {"{\"versao\": 1}", "formato: campo obrigatório ausente"},
        {"{\"formato\": 1}", "formato: precisa ser um texto"},
        {"{\"formato\": null}", "formato: precisa ser um texto"},
        {"[]", "o arquivo precisa ser um objeto JSON ({ ... })"},
        {"{\"formato\": ", "JSON inválido na linha 1, coluna 12"},
        {"   ", "o arquivo está vazio"},
        {"{\"formato\": \"\xC3\"}", "o arquivo não está em UTF-8 (linha 1)"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(bad); i++) {
        CHECK(!db_json_format(db, arena, str8_cstr(bad[i][0]), &format, &error));
        CHECK_STR8(error, str8_cstr(bad[i][1]));
        CHECK_EQ_INT(format.len, 0);
    }
    db_close(db);
    arena_destroy(arena);
}

// ---- Importação --------------------------------------------------------------------------------

// A semana importada "em 15/11", o progresso de 16 a 19/11 e a mesma semana de novo em 19/11:
// três dias já passaram, mas iguais passam; nada muda, nem o histórico.
TEST(test_import_and_reimport)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, test_semana, "2026-11-15 20:41:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("7 0 0 0 0"));
    // O relatório: os sete dias novos, na ordem do arquivo.
    Db_ImportReport report = db_last_import_report(db);
    CHECK_EQ_INT(report.failure_count, 0);
    CHECK_EQ_INT(test_report_count(db, "dia", "novo"), 7);
    if (report.object_count == 7) {
        CHECK_STR8(report.objects[0].key, S8("2026-11-16"));
        CHECK_STR8(report.objects[6].key, S8("2026-11-22"));
    }
    CHECK_STR8(stats.plan_key, S8("semana-2026-11-16"));
    CHECK_STR8(stats.author, S8("claude"));
    CHECK_STR8(test_counts(db, arena), S8("1|7|24|39|30|0|0|0|0|0|0"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT chave, autor, escrito_em, importado_em FROM crono_plano"),
        S8("semana-2026-11-16|claude|2026-11-15 20:40:00|2026-11-15 20:41:00"));

    test_progress(db, arena);
    Str8 counts = test_counts(db, arena);
    CHECK_STR8(counts, S8("1|7|24|39|30|0|0|0|9|19|20"));
    CHECK(test_import(db, arena, test_semana, "2026-11-19 21:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 7 0 0"));
    CHECK_EQ_INT(test_report_count(db, "dia", "igual"), 7);
    CHECK_STR8(test_counts(db, arena), counts);
    // A temporária do resumo foi apagada: nada fica para a próxima importação na conexão.
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM temp.sqlite_schema"), S8("0"));

    // O instante da importação é conferido.
    Str8 error = {};
    CHECK(!db_import_cronograma(db, arena, test_semana, S8("19/11/2026 21:00"), nullptr, &error));
    CHECK_STR8(error, S8("erro ao importar o cronograma: o instante da importação \"19/11/2026 "
                         "21:00\" não é uma data e hora (AAAA-MM-DD HH:MM:SS)"));
    db_close(db);
    arena_destroy(arena);
}

// Hoje alterado (crase com mais tempo e uma tarefa nova): o dia é reescrito, o progresso fica, o
// conteúdo anterior vai para crono_dia_versao e v_dia guarda o que valia quando o dia começou.
TEST(test_today_changed)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 changed = test_edit(
        arena, test_semana,
        "json_set(?1, '$.plano.escrito_em', '2026-11-19 21:00:00', "
        "'$.dias[3].blocos[1].minutos', 60, '$.dias[3].blocos[1].tarefas', json_array("
        "json(json_extract(?1, '$.dias[3].blocos[1].tarefas[0]')), "
        "json('{\"chave\": \"lista\", \"texto\": \"Lista de palavras que pedem crase\"}'), "
        "json(json_extract(?1, '$.dias[3].blocos[1].tarefas[1]'))))");
    const char *progress19 = "SELECT bloco, tarefa, quantidade, atualizado_em FROM "
                             "crono_tarefa_feito WHERE data = '2026-11-19' ORDER BY 1, 2";
    Str8 before = test_rows(db, arena, progress19);
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, changed, "2026-11-19 21:05:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 6 0 0"));
    CHECK_STR8(test_report_outcome(db, "dia", "2026-11-19"), S8("alterado"));
    CHECK_EQ_INT(test_report_count(db, "dia", "igual"), 6);
    CHECK_STR8(test_rows(db, arena, progress19), before);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT plano FROM crono_dia WHERE data IN ('2026-11-18', '2026-11-19') "
                         "ORDER BY data"),
               S8("1\n2"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT plano, substituida_por, json_extract(conteudo, "
                         "'$.blocos[1].minutos') FROM crono_dia_versao WHERE data = '2026-11-19'"),
               S8("1|2|50"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT blocos, minutos_previstos, blocos_inicio, minutos_inicio FROM v_dia "
                  "WHERE data = '2026-11-19'"),
        S8("3|175|3|165"));
    db_close(db);
    arena_destroy(arena);
}

typedef struct TestCase {
    const char *edit; // expressão SQL sobre ?1
    const char *expected;
} TestCase;

// Recusas pelo que está no banco (agora = 19/11 21:30); nada é gravado. Cada caso é a lista de
// dias de um arquivo escrito às 21:20, sobre ?1 = a semana do exemplo.
TEST(test_refused_by_database)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    static const TestCase cases[] = {
        {"json_array(json_remove(json_extract(?1, '$.dias[1]'), '$.blocos[3]', '$.blocos[2]'))",
         "dias[0]: o dia 2026-11-17 já passou e o plano dele fica como registro; replaneje o que "
         "ficou para hoje ou depois"},
        {"json_array(json('{\"data\": \"2026-11-18\", \"apagar\": true}'))",
         "dias[0]: o dia 2026-11-18 já passou e o plano dele fica como registro"},
        {"json_array(json_object('data', '2026-11-05', 'blocos', "
         "json_array(json_set(json_extract(?1, "
         "'$.dias[3].blocos[0]'), '$.chave', 'ce-x', '$.principal', json('false')))))",
         "dias[0]: o dia 2026-11-05 já passou e não tinha plano; um plano novo vale de hoje em "
         "diante"},
        {"json_array(json_remove(json_extract(?1, '$.dias[3]'), '$.blocos[0]'))",
         "dias[0].blocos: o bloco \"ce-contratacao-direta\" tem progresso (concluído, tarefa feita "
         "ou sessão de foco) e precisa continuar no dia, com a mesma chave"},
        {"json_array(json_set(json_extract(?1, '$.dias[3]'), '$.blocos[1].tipo', 'revisao'))",
         "dias[0].blocos[1].tipo: o bloco \"lp-crase\" tem progresso e o tipo dele não muda (é "
         "teoria); para outro tipo de trabalho, use outra chave"},
        {"json_array(json_set(json_extract(?1, '$.dias[3]'), '$.blocos[0].edital', "
         "json_array('" C "/lingua-portuguesa/concordancia-regencia-crase/crase')))",
         "dias[0].blocos[0].edital: o bloco \"ce-contratacao-direta\" tem progresso e os itens do "
         "edital dele não mudam; para outro assunto, use outra chave"},
        {"json_array(json_remove(json_extract(?1, '$.dias[3]'), '$.blocos[0].tarefas[1]'))",
         "dias[0].blocos[0].tarefas: a tarefa \"tabela\" tem progresso e precisa continuar no "
         "bloco, com a mesma chave"},
        {"json_array(json_set(json_extract(?1, '$.dias[3]'), '$.blocos[1].tarefas[1].unidade', "
         "'paginas'))",
         "dias[0].blocos[1].tarefas[1]: a tarefa \"questoes\" tem progresso e continua medindo o "
         "mesmo (meta em questoes); para medir outra coisa, use outra chave"},
        {"json_array(json('{\"data\": \"2026-11-19\", \"apagar\": true}'))",
         "dias[0].apagar: o bloco \"ce-contratacao-direta\" tem progresso"},
        {"json_array(json_set(json_extract(?1, '$.dias[5]'), '$.blocos[0].origem', "
         "json_array('2026-11-20/ce-contratos')))",
         "dias[0].blocos[0].origem[0]: \"2026-11-20/ce-contratos\" ainda não chegou: a origem é "
         "um bloco de hoje ou de um dia que passou"},
        {"json_array(json_set(json_extract(?1, '$.dias[5]'), '$.blocos[0].origem', "
         "json_array('2026-11-18/ce-lc-91')))",
         "dias[0].blocos[0].origem[0]: \"2026-11-18/ce-lc-91\" não é um bloco do plano"},
        {"json_array(json_set(json_extract(?1, '$.dias[3]'), '$.blocos[2].origem', "
         "json_array('2026-11-19/lp-crase')))",
         "dias[0].blocos[2].origem[0]: \"2026-11-19/lp-crase\" não é de um dia anterior ao deste "
         "bloco (2026-11-19)"},
    };
    Str8 counts = test_counts(db, arena);
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 file =
            test_file(arena, "teste", "claude", "2026-11-19 21:20:00", cases[i].edit, nullptr);
        CHECK_CONTAINS(test_refused(db, arena, file, "2026-11-19 21:30:00"), cases[i].expected);
        CHECK_STR8(test_counts(db, arena), counts);
    }
    static const TestCase discards[] = {
        {"json('[{\"data\": \"2026-11-20\", \"bloco\": \"ce-contratos\", \"motivo\": \"x\"}]')",
         "descartar[0]: o bloco é de 2026-11-20, que ainda não chegou: só se descarta um bloco de "
         "hoje ou de um dia que passou"},
        {"json('[{\"data\": \"2026-11-17\", \"bloco\": \"cg-concordiaa\", \"motivo\": \"x\"}]')",
         "descartar[0]: \"2026-11-17/cg-concordiaa\" não é um bloco do plano"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(discards); i++) {
        Str8 file = test_file(arena, "teste", "claude", "2026-11-19 21:20:00",
                              "json_array(json(json_extract(?1, '$.dias[3]')))", discards[i].edit);
        CHECK_CONTAINS(test_refused(db, arena, file, "2026-11-19 21:30:00"), discards[i].expected);
        CHECK_STR8(test_counts(db, arena), counts);
    }
    // Várias recusas pelo banco de uma vez, na ordem do arquivo: dois dias passados que mudariam e
    // um descarte de um bloco que ainda não chegou.
    Str8 file =
        test_file(arena, "teste", "claude", "2026-11-19 21:20:00",
                  "json_array(json_set(json_extract(?1, '$.dias[0]'), '$.titulo', 'Outro'), "
                  "json_set(json_extract(?1, '$.dias[1]'), '$.titulo', 'Outro'))",
                  discards[0].edit);
    Str8 error = test_refused(db, arena, file, "2026-11-19 21:30:00");
    CHECK_STR8(error, S8("dias[0]: o dia 2026-11-16 já passou e o plano dele fica como registro; "
                         "replaneje o que ficou para hoje ou depois"));
    Db_ImportReport report = db_last_import_report(db);
    CHECK_EQ_INT(report.failure_count, 3);
    if (report.failure_count == 3) {
        CHECK_STR8(report.failures[0].code, S8("passado"));
        CHECK_STR8(report.failures[1].path, S8("dias[1]"));
        CHECK_STR8(report.failures[1].code, S8("passado"));
        CHECK_STR8(report.failures[2].path, S8("descartar[0]"));
        CHECK_STR8(report.failures[2].code, S8("regra"));
    }
    CHECK_STR8(test_counts(db, arena), counts);
    db_close(db);
    arena_destroy(arena);
}

// O que ficou para trás recebe uma decisão: descartar (com o motivo; o passado não muda) ou
// replanejar com origem, que vale mais que o descarte. A tela recebe a situação no bloco.
TEST(test_discard_and_origin)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *motive = "O município entra na revisão de Gerais, em dezembro.";
    const char *discard =
        "json('[{\"data\": \"2026-11-17\", \"bloco\": \"cg-concordia\", "
        "\"motivo\": \"O município entra na revisão de Gerais, em dezembro.\"}]')";
    const char *today = "json_array(json(json_extract(?1, '$.dias[3]')))";
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena,
                      test_file(arena, "descarte", "codex", "2026-11-19 21:40:00", today, discard),
                      "2026-11-19 21:41:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 1 0 1"));
    CHECK_STR8(test_report_outcome(db, "descarte", "2026-11-17/cg-concordia"), S8("novo"));
    CHECK_STR8(test_report_outcome(db, "dia", "2026-11-19"), S8("igual"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT situacao, motivo FROM v_atrasado WHERE bloco = 'cg-concordia'"),
               str8_fmt(arena, "descartado|%s", motive));
    Db_Crono crono = {};
    Str8 error = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-17"), 1, &crono, &error));
    if (crono.day_count == 1 && crono.days[0].block_count == 4) {
        CHECK_STR8(crono.days[0].blocks[2].key, S8("cg-concordia"));
        CHECK_STR8(crono.days[0].blocks[2].discard_reason, str8_cstr(motive));
        CHECK_EQ_INT(crono.days[0].blocks[2].moved_to.len, 0);
    }
    // O mesmo descarte de novo não muda nada nem entra no histórico.
    Str8 plans = test_rows(db, arena, "SELECT count(*) FROM crono_plano");
    CHECK(test_import(db, arena,
                      test_file(arena, "descarte", "codex", "2026-11-19 21:42:00", today, discard),
                      "2026-11-19 21:43:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 1 0 0"));
    CHECK_STR8(test_report_outcome(db, "descarte", "2026-11-17/cg-concordia"), S8("igual"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM crono_plano"), plans);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT blocos_atrasados FROM v_andamento_materia "
                         "WHERE nome = 'Conhecimentos Gerais'"),
               S8("0"));

    // O replanejamento do Codex (sexta e domingo, com origem): a origem vale mais que o descarte.
    CHECK(test_import(db, arena, test_replano, "2026-11-19 22:15:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 2 0 0 0"));
    CHECK_STR8(stats.author, S8("codex"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT data, bloco, situacao, destino FROM v_atrasado ORDER BY data, bloco"),
        S8("2026-11-17|cg-concordia|replanejado|2026-11-22/cg-concordia\n"
           "2026-11-18|ce-lc-90|replanejado|2026-11-20/ce-lc-90-fim\n"
           "2026-11-18|rl-regra-de-tres|replanejado|2026-11-20/rl-regra-de-tres"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM crono_dia_versao"), S8("2"));
    CHECK(db_load_crono(db, arena, S8("2026-11-17"), 2, &crono, &error));
    if (crono.day_count == 2 && crono.days[0].block_count == 4 && crono.days[1].block_count == 4) {
        // Com os dois, vale a origem; o motivo continua lá.
        CHECK_STR8(crono.days[0].blocks[2].moved_to, S8("2026-11-22"));
        CHECK_STR8(crono.days[0].blocks[2].discard_reason, str8_cstr(motive));
        CHECK_STR8(crono.days[1].blocks[0].key, S8("ce-lc-90"));
        CHECK_STR8(crono.days[1].blocks[0].moved_to, S8("2026-11-20"));
        CHECK_STR8(crono.days[1].blocks[1].moved_to, S8(""));
        CHECK_STR8(crono.days[1].blocks[2].moved_to, S8("2026-11-20"));
    }
    db_close(db);
    arena_destroy(arena);
}

// O recomeço de quinta: a licitação de segunda (estudada em parte) e a concordância vão para a
// segunda seguinte, e o resto de segunda e de terça é descartado.
static const char TEST_RECOMECO[] =
    "{\"formato\": \"concurseiro-cronograma\", \"versao\": 1, "
    "\"plano\": {\"chave\": \"recomeco\", \"autor\": \"claude\", "
    "\"escrito_em\": \"2026-11-19 22:29:00\"}, "
    "\"dias\": [{\"data\": \"2026-11-23\", \"blocos\": ["
    "{\"chave\": \"ce-licitacao-fim\", \"tipo\": \"teoria\", "
    "\"titulo\": \"Licitação: o que faltou\", \"minutos\": 60, "
    "\"origem\": [\"2026-11-16/ce-licitacao\"]}, "
    "{\"chave\": \"lp-concordancia\", \"tipo\": \"teoria\", "
    "\"titulo\": \"Concordância\", \"minutos\": 60, "
    "\"origem\": [\"2026-11-16/lp-concordancia\"]}]}], "
    "\"descartar\": ["
    "{\"data\": \"2026-11-16\", \"bloco\": \"rl-porcentagem\", "
    "\"motivo\": \"Porcentagem volta na revisão.\"}, "
    "{\"data\": \"2026-11-17\", \"bloco\": \"ce-modalidades\", "
    "\"motivo\": \"As modalidades entram com a licitação.\"}, "
    "{\"data\": \"2026-11-17\", \"bloco\": \"lp-concordancia-nominal\", "
    "\"motivo\": \"A nominal vai junto da concordância.\"}, "
    "{\"data\": \"2026-11-17\", \"bloco\": \"cg-concordia\", "
    "\"motivo\": \"O município entra na revisão de Gerais.\"}]}";

// O bloco superado (retomado noutro dia ou descartado, sem estudo registrado nele) vem marcado da
// carga, que a tela não mostra; o retomado com estudo registrado no dia dele continua (é registro
// do dia); e o próximo dia com plano pula o dia que teve todos os blocos superados (a revisão
// adicional dele não conta).
TEST(test_superseded)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, test_semana, "2026-11-15 20:41:00", &stats));
    // Dois materiais na licitação de segunda; um deles estudado na própria segunda.
    Str8 error = {};
    Str8 keys[2] = {};
    for (u32 i = 0; i < 2; i++) {
        Db_MaterialInput in = {.item = S8(C "/conhecimentos-especificos"),
                               .type = S8("pdf"),
                               .title = i == 0 ? S8("Lei 14.133") : S8("Apostila de licitações"),
                               .link = S8("https://exemplo.com/licitacoes.pdf"),
                               .seconds = 1800};
        CHECK(db_save_material(db, arena, (Str8) {}, (Str8) {}, &in, S8("2026-11-15 20:45:00"),
                               &keys[i], &error));
    }
    Str8 days = str8_fmt(arena,
                         "json_array(json_set(json_extract(?1, '$.dias[0]'), "
                         "'$.blocos[0].materiais', json_array('%.*s', '%.*s')))",
                         (int) keys[0].len, (const char *) keys[0].data, (int) keys[1].len,
                         (const char *) keys[1].data);
    CHECK(test_import(db, arena,
                      test_file(arena, "materiais", "claude", "2026-11-15 20:50:00",
                                str8_to_cstr(arena, days), nullptr),
                      "2026-11-15 20:51:00", &stats));
    CHECK(db_set_material_studied(db, arena, keys[0], true, S8("2026-11-16 10:00:00"), &error));
    test_clock_set(db, arena, "2026-11-19 15:00:00", "2026-11-19");
    CHECK(test_import(db, arena, str8_cstr(TEST_RECOMECO), "2026-11-19 22:30:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("1 0 0 0 4"));

    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-16"), 2, &crono, &error));
    CHECK_EQ_INT(crono.day_count, 2);
    if (crono.day_count == 2 && crono.days[0].block_count == 4 && crono.days[1].block_count == 4) {
        const Db_CronoBlock *monday = crono.days[0].blocks;
        CHECK_STR8(monday[0].key, S8("ce-licitacao"));
        CHECK_STR8(monday[0].moved_to, S8("2026-11-23"));
        CHECK_EQ_INT(monday[0].study_seconds, 1800);
        CHECK(!monday[0].superseded); // estudado em parte na segunda: é registro do dia
        CHECK_STR8(monday[1].moved_to, S8("2026-11-23"));
        CHECK(monday[1].superseded);
        CHECK(monday[2].discard_reason.len > 0);
        CHECK(monday[2].superseded);
        CHECK(monday[3].extra && !monday[3].superseded); // nem retomada nem descartada
        const Db_CronoBlock *tuesday = crono.days[1].blocks;
        CHECK(tuesday[0].superseded && tuesday[1].superseded && tuesday[2].superseded);
        CHECK(tuesday[3].extra && !tuesday[3].superseded);
    }
    // O próximo dia com plano depois de segunda pula a terça; depois de domingo, é a segunda.
    CHECK(db_load_crono(db, arena, S8("2026-11-16"), 1, &crono, &error));
    CHECK_STR8(crono.next_planned, S8("2026-11-18"));
    CHECK(db_load_crono(db, arena, S8("2026-11-15"), 1, &crono, &error));
    CHECK_STR8(crono.next_planned, S8("2026-11-16"));
    // Os blocos que retomam não são superados.
    CHECK(db_load_crono(db, arena, S8("2026-11-23"), 1, &crono, &error));
    if (crono.day_count == 1 && crono.days[0].block_count == 2) {
        CHECK(!crono.days[0].blocks[0].superseded && !crono.days[0].blocks[1].superseded);
    }
    db_close(db);
    arena_destroy(arena);
}

// Um arquivo velho (escrito antes de outra importação mexer no dia) não desfaz o trabalho de outro
// agente; o dia que ninguém mexeu passa; acrescentar lendo o dia por v_crono_dia_json mantém o que
// o outro pôs.
TEST(test_stale_file)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, test_replano, "2026-11-19 22:15:00", &stats));
    Str8 counts = test_counts(db, arena);
    CHECK_STR8(test_refused(db, arena, test_semana, "2026-11-19 22:30:00"),
               S8("dias[4]: o dia 2026-11-20 mudou depois que este arquivo foi escrito "
                  "(2026-11-15 20:40:00): codex importou \"replanejamento-2026-11-19\" em "
                  "2026-11-19 22:15:00; leia o dia de novo (v_crono_dia_json) e refaça o arquivo"));
    CHECK_STR8(test_counts(db, arena), counts);
    CHECK(test_import(db, arena,
                      test_file(arena, "semana-2026-11-16", "claude", "2026-11-15 20:40:00",
                                "json_array(json(json_extract(?1, '$.dias[5]')))", nullptr),
                      "2026-11-19 22:31:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 1 0 0"));

    Str8 sunday =
        test_rows(db, arena, "SELECT json FROM v_crono_dia_json WHERE data = '2026-11-22'");
    Str8 file = test_sql_text(
        arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'cartoes', 'autor', 'claude', 'escrito_em', '2026-11-19 22:32:00'), "
        "'dias', json_array(json_insert(json(?1), '$.blocos[#]', json('{\"chave\": \"cartoes\", "
        "\"tipo\": \"revisao\", \"titulo\": \"Cartões de Português\", \"minutos\": 15, "
        "\"adicional\": true, \"tarefas\": [{\"chave\": \"cartoes\", \"texto\": \"Cartões\", "
        "\"meta\": 40, \"unidade\": \"cartoes\"}]}'))))",
        sunday, (Str8) {});
    CHECK(test_import(db, arena, file, "2026-11-19 22:33:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(chave, ' ' ORDER BY ordem) FROM crono_bloco "
                         "WHERE data = '2026-11-22'"),
               S8("rev-erros rev-licitacoes cg-concordia cartoes"));
    db_close(db);
    arena_destroy(arena);
}

// Vários editais (brain/API/banco-de-dados.md, "O cargo e o escopo"): dois cargos com um plano
// cada, na mesma semana e com as mesmas chaves de bloco. As visões só mostram o do cargo em uso; o
// plano e o progresso de um nunca tocam os do outro; o arquivo de outro cargo grava no cargo dele;
// trocar o edital em estudo (ou só o cargo da conexão) mostra o outro.
#define C2 "concordia-2026/outro-cargo"

// As contagens de test_counts menos a de crono_plano, o registro das importações (como ia_lote),
// que é do banco inteiro: os dias de cada cargo apontam para ele.
static Str8 test_scoped_counts(Db *db, Arena *arena)
{
    Str8 counts = test_counts(db, arena);
    return str8_skip(counts, str8_find(counts, S8("|"), 0) + 1);
}

TEST(test_two_cargos_isolated)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 other = test_sql_text(arena, "SELECT json_set(?1, '$.cargo.chave', 'outro-cargo')",
                               test_edital, (Str8) {});
    CHECK(db_import_edital(db, arena, other, nullptr, &error));
    Str8 counts = test_scoped_counts(db, arena);
    Str8 days = test_rows(db, arena, "SELECT count(*), sum(blocos_feitos) FROM v_dia");
    CHECK_STR8(test_rows(db, arena, "SELECT cargo FROM v_escopo"), S8(C));

    // O plano do outro cargo: a mesma semana, com os itens dele (o cargo vem das chaves citadas).
    Str8 week = test_rows(
        db, arena, "SELECT json_group_array(json(json) ORDER BY data) FROM v_crono_dia_json");
    Str8 file = test_sql_text(
        arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'outro', 'autor', 'claude', 'escrito_em', '2026-11-15 20:00:00'), "
        "'dias', json(replace(?1, '\"" C "/', '\"" C2 "/')))",
        week, (Str8) {});
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, file, "2026-11-15 20:42:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("7 0 0 0 0"));
    // O cargo ativo não mudou: as visões e a tela mostram o mesmo de antes.
    CHECK_STR8(test_scoped_counts(db, arena), counts);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*), sum(blocos_feitos) FROM v_dia"), days);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT cargo, count(*) FROM crono_dia_todos GROUP BY cargo ORDER BY 1"),
               S8(C "|7\n" C2 "|7"));

    // Um arquivo não mistura cargos: um bloco do outro cargo num plano deste é recusado.
    Str8 mixed = test_sql_text(arena, "SELECT json_set(?1, '$.cargo', '" C "')", file, (Str8) {});
    CHECK_CONTAINS(test_refused(db, arena, mixed, "2026-11-15 20:43:00"),
                   "é de outro cargo: este arquivo é do cargo \"" C "\"");
    CHECK_STR8(test_report_first_code(db), S8("edital"));

    // O progresso cai no cargo em uso e não aparece no outro: o primeiro bloco de 20/11 conclui
    // pelos objetivos dele (migração 50).
    Str8 block = test_rows(db, arena,
                           "SELECT chave FROM crono_bloco WHERE data = '2026-11-20' ORDER BY ordem "
                           "LIMIT 1");
    CHECK_STR8(block, S8("ce-contratos"));
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-19 15:50:00");
    test_task(db, arena, "2026-11-20", "ce-contratos", "questoes", 15, "2026-11-19 16:00:00");
    CHECK_STR8(
        test_rows(db, arena, "SELECT cargo FROM crono_bloco_feito_todos WHERE data = '2026-11-20'"),
        S8(C));
    counts = test_scoped_counts(db, arena);
    days = test_rows(db, arena, "SELECT count(*), sum(blocos_feitos) FROM v_dia");

    // Trocar o edital em estudo mostra o outro plano, sem progresso nenhum.
    CHECK(db_set_active_cargo(db, arena, S8(C2), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT cargo FROM v_escopo"), S8(C2));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*), sum(blocos_feitos) FROM v_dia"), S8("7|0"));
    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-16"), 7, &crono, &error));
    CHECK_EQ_INT(crono.day_count, 7);
    for (u32 i = 0; i < crono.day_count; i++) {
        for (u32 j = 0; j < crono.days[i].block_count; j++) {
            CHECK_EQ_INT(crono.days[i].blocks[j].done_at.len, 0);
        }
    }
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-19 15:55:00");
    test_task(db, arena, "2026-11-20", "ce-contratos", "questoes", 15, "2026-11-19 16:05:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT cargo, concluido_em FROM crono_bloco_feito_todos "
                         "WHERE data = '2026-11-20' ORDER BY cargo"),
               S8(C "|2026-11-19 16:00:00\n" C2 "|2026-11-19 16:05:00"));
    // No diário, cada plano e cada conclusão com o cargo dele. Desmarcar um objetivo reabre o
    // bloco (a conclusão é a dos itens; no diário, o gatilho da fila, o mais novo, roda antes do
    // que anota o objetivo), e o bloco de teoria reaberto tira o estudado que o plano deu aos
    // tópicos dele (migração 64; o gatilho dela, mais novo ainda, roda antes da reabertura).
    i64 journal = test_journal_last(db, arena);
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 0, "");
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("dono|edital|" C2 "/conhecimentos-especificos/licitacoes-contratos/contratos/"
                  "execucao|desmarcou\n"
                  "dono|edital|" C2 "/conhecimentos-especificos/licitacoes-contratos/contratos/"
                  "formalizacao|desmarcou\n"
                  "dono|cronograma|2026-11-20/ce-contratos|reabriu\n"
                  "dono|cronograma|2026-11-20/ce-contratos/lei|desmarcou"));
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-19 16:05:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT cargo, count(*) FROM mudanca WHERE dominio = 'cronograma' "
                         "AND acao = 'criou' GROUP BY cargo ORDER BY 1"),
               S8(C "|7\n" C2 "|7"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT group_concat(DISTINCT cargo) FROM mudanca "
                         "WHERE id > (SELECT max(id) - 4 FROM mudanca)"),
               S8(C2));

    // De volta: tudo como estava, e o do outro cargo fica nele.
    CHECK(db_set_active_cargo(db, arena, S8(C), &error));
    CHECK_STR8(test_scoped_counts(db, arena), counts);
    CHECK_STR8(test_rows(db, arena, "SELECT count(*), sum(blocos_feitos) FROM v_dia"), days);

    // Só a conexão lê o outro cargo, sem trocar o ativo; as gravações dela caem nele. O custo é a
    // cópia das visões (medido e impresso, como os outros números do módulo).
    struct timespec start = {};
    struct timespec end = {};
    (void) timespec_get(&start, TIME_UTC);
    CHECK(db_use_cargo(db, arena, S8(C2), &error));
    (void) timespec_get(&end, TIME_UTC);
    printf("    db_use_cargo (cópia TEMP de %.*s visões): %.2f ms\n",
           (int) test_rows(db, arena, "SELECT count(*) FROM temp.sqlite_schema WHERE type = 'view'")
               .len,
           (const char *) test_rows(db, arena,
                                    "SELECT count(*) FROM temp.sqlite_schema WHERE type = 'view'")
               .data,
           (f64) (end.tv_sec - start.tv_sec) * 1000.0 + (f64) (end.tv_nsec - start.tv_nsec) / 1e6);
    CHECK_STR8(test_rows(db, arena, "SELECT cargo FROM v_escopo"), S8(C2));
    CHECK_STR8(test_rows(db, arena, "SELECT sum(blocos_feitos) FROM v_dia"), S8("1"));
    CHECK_STR8(test_rows(db, arena, "SELECT valor FROM configuracao WHERE chave = 'cargo_ativo'"),
               S8(C));
    CHECK(db_use_cargo(db, arena, (Str8) {}, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT cargo FROM v_escopo"), S8(C));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM temp.sqlite_schema"), S8("0"));

    // O que não é cargo importado é recusado, e nada muda.
    CHECK(!db_set_active_cargo(db, arena, S8("concordia-2026/nao-existe"), &error));
    CHECK_STR8(error, S8("erro ao trocar o edital em estudo: \"concordia-2026/nao-existe\" não é "
                         "um cargo de edital importado"));
    CHECK(!db_use_cargo(db, arena, S8("x/y"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT cargo FROM v_escopo"), S8(C));
    db_close(db);
    arena_destroy(arena);
}

// Ida e volta (todos os dias lidos de v_crono_dia_json e importados de volta dão "igual"), mover
// um dia (apagar e escrever no outro, no mesmo arquivo) e o exemplo de brain/API/conteudo/plano.md.
TEST(test_round_trip_and_move)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, test_replano, "2026-11-19 22:15:00", &stats));
    Str8 counts = test_counts(db, arena);
    Str8 days = test_rows(
        db, arena, "SELECT json_group_array(json(json) ORDER BY data) FROM v_crono_dia_json");
    Str8 file = test_sql_text(
        arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'volta', 'autor', 'codex', 'escrito_em', '2026-11-19 22:40:00'), "
        "'dias', json(?1))",
        days, (Str8) {});
    CHECK(test_import(db, arena, file, "2026-11-19 22:41:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 7 0 0"));
    CHECK_STR8(test_counts(db, arena), counts);

    // O simulado de sábado vai para domingo; apagar um dia sem plano não faz nada.
    Db *moved = test_copy(db, arena);
    if (moved != nullptr) {
        CHECK(test_import(
            moved, arena,
            test_file(arena, "simulado-para-domingo", "claude", "2026-11-19 22:45:00",
                      "json_array(json('{\"data\": \"2026-11-21\", \"apagar\": true}'), "
                      "json_set(json_extract(?1, '$.dias[5]'), '$.data', '2026-11-22'), "
                      "json('{\"data\": \"2026-11-30\", \"apagar\": true}'))",
                      nullptr),
            "2026-11-19 22:46:00", &stats));
        CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 1 0"));
        CHECK_STR8(test_rows(moved, arena,
                             "SELECT (SELECT count(*) FROM crono_bloco WHERE data = '2026-11-21'), "
                             "(SELECT count(*) FROM crono_tarefa WHERE data = '2026-11-21'), "
                             "(SELECT group_concat(chave, ',' ORDER BY ordem) FROM crono_bloco "
                             "WHERE data = '2026-11-22')"),
                   S8("0|0|simulado,correcao"));
        db_close(moved);
    }

    // O exemplo do guia dos agentes, como se fosse em 22/11.
    Db *guide = test_copy(db, arena);
    if (guide != nullptr) {
        CHECK(test_import(guide, arena, test_guia, "2026-11-22 21:05:00", &stats));
        CHECK_STR8(test_stats(arena, &stats), S8("2 0 0 0 1"));
        CHECK_STR8(
            test_rows(guide, arena, "SELECT count(*) FROM crono_tarefa WHERE item IS NOT NULL"),
            S8("2"));
        db_close(guide);
    }
    db_close(db);
    arena_destroy(arena);
}

// O estudo em partes (migração 55): a parte de um tópico do bloco entra, sai igual pela visão do
// dia (reimportar dá "igual"), mudar só a parte muda o dia, e o Cronograma a lê.
TEST(test_crono_parts)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *first = "json_array(json_set(json_extract(?1, '$.dias[4]'), '$.blocos[0].partes', "
                        "json_array(json_object('item', json_extract(?1, "
                        "'$.dias[4].blocos[0].edital[1]'), 'parte', 1, 'de', 2))))";
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena,
                      test_file(arena, "partes", "claude", "2026-11-19 20:59:00", first, nullptr),
                      "2026-11-19 21:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT bloco, ordem, parte, partes FROM crono_bloco_item "
                         "WHERE data = '2026-11-20' AND parte IS NOT NULL"),
               S8("ce-contratos|1|1|2"));
    Str8 day = test_rows(db, arena, "SELECT json FROM v_crono_dia_json WHERE data = '2026-11-20'");
    // Num bloco de estudo, todo tópico diz a parte (o inteiro, 1 de 1: migração 64).
    CHECK_CONTAINS(day, "\"partes\":[{\"item\":\"" C
                        "/conhecimentos-especificos/licitacoes-contratos/contratos/formalizacao\","
                        "\"parte\":1,\"de\":1},{\"item\":\"" C
                        "/conhecimentos-especificos/licitacoes-contratos/contratos/execucao\","
                        "\"parte\":1,\"de\":2}]");
    // O dia lido da visão e importado de volta: igual.
    Str8 back = test_sql_text(
        arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'volta', 'autor', 'claude', 'escrito_em', '2026-11-19 21:05:00'), "
        "'dias', json_array(json(?1)))",
        day, (Str8) {});
    CHECK(test_import(db, arena, back, "2026-11-19 21:06:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 1 0 0"));
    // Só a parte muda: o dia muda.
    const char *second = "json_array(json_set(json_extract(?1, '$.dias[4]'), '$.blocos[0].partes', "
                         "json_array(json_object('item', json_extract(?1, "
                         "'$.dias[4].blocos[0].edital[1]'), 'parte', 2, 'de', 2))))";
    CHECK(test_import(db, arena,
                      test_file(arena, "partes", "claude", "2026-11-19 21:07:00", second, nullptr),
                      "2026-11-19 21:08:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
    // O Cronograma lê a parte de cada tópico do bloco (0 e 0: o tópico inteiro).
    Db_Crono crono = {};
    Str8 error = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-20"), 1, &crono, &error));
    bool shaped = crono.day_count == 1 && crono.days[0].block_count > 0 &&
                  crono.days[0].blocks[0].topic_count == 2;
    CHECK(shaped);
    if (shaped) {
        const Db_CronoTopic *topics = crono.days[0].blocks[0].topics;
        CHECK(topics[0].part == 0 && topics[0].parts == 0);
        CHECK(topics[1].part == 2 && topics[1].parts == 2);
    }
    db_close(db);
    arena_destroy(arena);
}

// O estudado que o plano dá (migração 64): os tópicos estudados do cargo, sem o prefixo dele, com
// a data e 1 quando todo o estudo dele veio do plano; e as partes.
#define TEST_MARKS                                                                           \
    "SELECT substr(m.item, length('" C "') + 2), m.concluido_em, (SELECT min(e.plano) FROM " \
    "estudo AS e WHERE e.item = m.item) FROM marcacao AS m ORDER BY m.item"
#define TEST_PARTS                                                                  \
    "SELECT substr(item, length('" C "') + 2), parte, partes, concluido_em, plano " \
    "FROM estudo WHERE partes > 1 ORDER BY item, volta, parte"

// Um bloco de estudo (teoria ou leitura) concluído marca os tópicos dele; o de questões, não. A
// marca do plano acompanha o bloco, e a do agente fica.
TEST(test_studied_by_plan)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_semana, "2026-11-15 20:41:00", nullptr));
    test_task(db, arena, "2026-11-16", "ce-licitacao", "lei", 1, "2026-11-16 09:00:00");
    test_task(db, arena, "2026-11-16", "ce-licitacao", "resumo", 1, "2026-11-16 09:30:00");
    CHECK_STR8(test_rows(db, arena, TEST_MARKS), S8(""));
    test_task(db, arena, "2026-11-16", "ce-licitacao", "questoes", 15, "2026-11-16 10:00:00");
    CHECK_STR8(
        test_rows(db, arena, TEST_MARKS),
        S8("conhecimentos-especificos/licitacoes-contratos/licitacao/principios|2026-11-16|1\n"
           "conhecimentos-especificos/licitacoes-contratos/planejamento-contratacoes|"
           "2026-11-16|1"));
    // No diário, quem concluiu (o dono) e que a marca veio do plano.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT ator, acao, detalhe FROM mudanca WHERE dominio = 'edital' "
                         "ORDER BY id DESC LIMIT 1"),
               S8("dono|marcou|{\"em\":\"2026-11-16\",\"plano\":true}"));
    // O bloco de questões concluído não marca; o de leitura, sim.
    test_task(db, arena, "2026-11-16", "rl-porcentagem", "questoes", 15, "2026-11-16 11:00:00");
    test_task(db, arena, "2026-11-17", "cg-concordia", "leitura", 1, "2026-11-17 09:00:00");
    test_task(db, arena, "2026-11-17", "cg-concordia", "fichas", 1, "2026-11-17 09:40:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT bloco FROM crono_bloco_feito WHERE bloco IN ('rl-porcentagem', "
                         "'cg-concordia') ORDER BY bloco"),
               S8("cg-concordia\nrl-porcentagem"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*), sum(plano) FROM estudo"), S8("4|4"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT count(*) FROM marcacao WHERE item LIKE '%/porcentagem'"),
        S8("0"));
    // O agente marca um dos tópicos: a marca vira dele. O dono desmarca um objetivo, o bloco
    // reabre, e só a marca do plano sai; concluído de novo, ela volta, com a data nova.
    test_mark(db, arena, "conhecimentos-especificos/licitacoes-contratos/licitacao/principios",
              "2026-11-16");
    test_task(db, arena, "2026-11-16", "ce-licitacao", "lei", 0, "");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT substr(item, length('" C "') + 2), plano FROM estudo "
                         "WHERE item LIKE '%licitacoes-contratos%' ORDER BY item"),
               S8("conhecimentos-especificos/licitacoes-contratos/licitacao/principios|0"));
    test_task(db, arena, "2026-11-16", "ce-licitacao", "lei", 1, "2026-11-18 08:00:00");
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT substr(item, length('" C "') + 2), concluido_em, plano "
                  "FROM estudo WHERE item LIKE '%licitacoes-contratos%' ORDER BY item"),
        S8("conhecimentos-especificos/licitacoes-contratos/licitacao/principios|2026-11-16|0\n"
           "conhecimentos-especificos/licitacoes-contratos/planejamento-contratacoes|"
           "2026-11-18|1"));
    // A fila sempre vazia fora de uma escrita.
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM estudo_sujo"), S8("0"));
    db_close(db);
    arena_destroy(arena);
}

// O estudo em partes pelo plano: cada parte concluída entra, com todas o tópico fica estudado, e o
// plano refeito em outro número de partes leva as feitas ao total novo. A desmarcação do agente
// vale contra as conclusões até ela.
TEST(test_studied_by_plan_parts)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    // A contratação direta em duas partes: a 1 no dia 19, a 2 no bloco de contratos do dia 20.
    // (`total`: o de partes do plano.)
#define TEST_DIRECT_PARTS(total)                                                         \
    "json_array(json_set(json_extract(?1, '$.dias[3]'), '$.blocos[0].partes', "          \
    "json_array(json_object('item', json_extract(?1, '$.dias[3].blocos[0].edital[0]'), " \
    "'parte', 1, 'de', 2))), "                                                           \
    "json_set(json_extract(?1, '$.dias[4]'), '$.blocos[0].edital[#]', "                  \
    "json_extract(?1, '$.dias[3].blocos[0].edital[0]'), '$.blocos[0].partes', "          \
    "json_array(json_object('item', json_extract(?1, '$.dias[3].blocos[0].edital[0]'), " \
    "'parte', 2, 'de', " #total "))))"
    CHECK(test_import(
        db, arena,
        test_file(arena, "partes", "claude", "2026-11-15 19:00:00", TEST_DIRECT_PARTS(2), nullptr),
        "2026-11-15 20:00:00", nullptr));
    test_task(db, arena, "2026-11-19", "ce-contratacao-direta", "lei", 1, "2026-11-19 09:00:00");
    test_task(db, arena, "2026-11-19", "ce-contratacao-direta", "tabela", 1, "2026-11-19 09:10:00");
    test_task(db, arena, "2026-11-19", "ce-contratacao-direta", "questoes", 20,
              "2026-11-19 09:50:00");
    CHECK_STR8(test_rows(db, arena, TEST_PARTS),
               S8("conhecimentos-especificos/licitacoes-contratos/contratacao-direta|1|2|"
                  "2026-11-19|1"));
    CHECK_STR8(test_rows(db, arena, TEST_MARKS), S8(""));
    // Prática e revisão futuras não podem transformar a primeira parte em uma volta inteira.
    Db *practice = test_copy(db, arena);
    Str8 questions = test_sql_text(
        arena,
        "SELECT json_array(json_object('data', '2026-11-21', 'blocos', json_array(json_object("
        "'chave', 'pratica', 'tipo', 'questoes', 'titulo', 'Prática', 'minutos', 30, "
        "'edital', json_array(json_extract(?1, '$.dias[3].blocos[0].edital[0]'))))))",
        test_semana, (Str8) {});
    Str8 practice_file = test_sql_text(
        arena, "SELECT json_set(?1, '$.dias', json(?2))",
        test_file(arena, "pratica", "claude", "2026-11-19 10:00:00", "json_array()", nullptr),
        questions);
    CHECK(test_import(practice, arena, practice_file, "2026-11-19 10:01:00", nullptr));
    CHECK_STR8(test_rows(practice, arena, TEST_MARKS), S8(""));
    CHECK_STR8(
        test_rows(practice, arena, TEST_PARTS),
        S8("conhecimentos-especificos/licitacoes-contratos/contratacao-direta|1|2|2026-11-19|1"));
    Str8 review = test_sql_text(arena,
                                "SELECT json_set(?1, '$.dias[0].blocos[0].tipo', 'revisao', "
                                "'$.plano.escrito_em', '2026-11-19 10:02:00')",
                                practice_file, (Str8) {});
    CHECK(test_import(practice, arena, review, "2026-11-19 10:03:00", nullptr));
    CHECK_STR8(test_rows(practice, arena, TEST_MARKS), S8(""));
    // A conclusão seguinte também precisa ignorar o bloco de revisão ao buscar o total.
    test_task(practice, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-20 09:00:00");
    test_task(practice, arena, "2026-11-20", "ce-contratos", "questoes", 15, "2026-11-20 09:40:00");
    CHECK_STR8(test_rows(practice, arena,
                         "SELECT partes, count(*) FROM estudo WHERE item LIKE "
                         "'%/contratacao-direta' GROUP BY partes"),
               S8("2|2"));
    db_close(practice);
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-20 09:00:00");
    test_task(db, arena, "2026-11-20", "ce-contratos", "questoes", 15, "2026-11-20 09:40:00");
    CHECK_STR8(test_rows(db, arena, TEST_MARKS),
               S8("conhecimentos-especificos/licitacoes-contratos/contratacao-direta|2026-11-20|1\n"
                  "conhecimentos-especificos/licitacoes-contratos/contratos/execucao|2026-11-20|1\n"
                  "conhecimentos-especificos/licitacoes-contratos/contratos/formalizacao|"
                  "2026-11-20|1"));
    // O plano refeito em três partes: as duas feitas passam a ser de 3, e o tópico deixa de estar
    // estudado.
    CHECK(test_import(db, arena,
                      test_file(arena, "tres-partes", "claude", "2026-11-20 22:00:00",
                                TEST_DIRECT_PARTS(3), nullptr),
                      "2026-11-20 22:01:00", nullptr));
    CHECK_STR8(test_rows(db, arena, TEST_PARTS),
               S8("conhecimentos-especificos/licitacoes-contratos/contratacao-direta|1|3|"
                  "2026-11-19|1\n"
                  "conhecimentos-especificos/licitacoes-contratos/contratacao-direta|2|3|"
                  "2026-11-20|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM marcacao WHERE item LIKE "
                         "'%/contratacao-direta'"),
               S8("0"));
    // O agente desmarca a execução no dia 21: o bloco reaberto e concluído de novo com a hora do
    // dia 20 (antes da desmarcação) não a marca de novo, e a formalização volta; concluído depois
    // dela, a execução volta também. Marcada pelo agente, ela passa a ser dele.
    test_clock_set(db, arena, "2026-11-21 15:00:00", "2026-11-21");
    Str8 execucao = S8(C "/conhecimentos-especificos/licitacoes-contratos/contratos/execucao");
    Str8 error = {};
    CHECK(db_set_topic_study(db, arena, execucao, 0, 0, 0, false, (Str8) {}, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM estudo_desmarcado"), S8("1"));
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 0, "");
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-20 23:00:00");
    CHECK_STR8(test_rows(db, arena,
                         "SELECT substr(m.item, length('" C "') + 2), (SELECT min(e.plano) "
                         "FROM estudo AS e WHERE e.item = m.item) FROM marcacao AS m ORDER BY "
                         "m.item"),
               S8("conhecimentos-especificos/licitacoes-contratos/contratos/formalizacao|1"));
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 0, "");
    test_task(db, arena, "2026-11-20", "ce-contratos", "lei", 1, "2026-11-22 10:00:00");
    CHECK_STR8(test_rows(db, arena, TEST_MARKS),
               S8("conhecimentos-especificos/licitacoes-contratos/contratos/execucao|2026-11-22|1\n"
                  "conhecimentos-especificos/licitacoes-contratos/contratos/formalizacao|"
                  "2026-11-22|1"));
    CHECK(db_set_done(db, arena, &execucao, 1, true, S8("2026-11-21"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM estudo_desmarcado"), S8("0"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT plano FROM estudo WHERE item LIKE '%/contratos/execucao'"),
        S8("0"));
    db_close(db);
    arena_destroy(arena);
}

// Um assunto citado por um bloco de estudo concluído marca os tópicos dele.
TEST(test_studied_by_plan_group)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *days = "json_array(json_set(json_extract(?1, '$.dias[1]'), '$.blocos[0].edital', "
                       "json_array('" C "/conhecimentos-especificos/licitacoes-contratos/"
                       "licitacao')))";
    CHECK(test_import(db, arena,
                      test_file(arena, "assunto", "claude", "2026-11-15 19:00:00", days, nullptr),
                      "2026-11-15 20:00:00", nullptr));
    test_task(db, arena, "2026-11-17", "ce-modalidades", "lei", 1, "2026-11-17 09:00:00");
    test_task(db, arena, "2026-11-17", "ce-modalidades", "quadro", 1, "2026-11-17 09:10:00");
    test_task(db, arena, "2026-11-17", "ce-modalidades", "questoes", 15, "2026-11-17 09:50:00");
    const char *group = C "/conhecimentos-especificos/licitacoes-contratos/licitacao";
    Str8 leaves = test_rows(
        db, arena,
        str8_to_cstr(arena, str8_fmt(arena,
                                     "SELECT count(*) FROM item AS t WHERE t.chave > '%s/' AND "
                                     "t.chave < '%s0' AND NOT EXISTS (SELECT 1 FROM item AS c "
                                     "WHERE c.pai = t.chave)",
                                     group, group)));
    CHECK(!str8_equal(leaves, S8("0")) && !str8_equal(leaves, S8("1")));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM estudo WHERE plano = 1"), leaves);
    db_close(db);
    arena_destroy(arena);
}

// A migração 64 converte o estudo de antes e marca o passado: a marcação inteira e as partes viram
// a 1ª volta, do agente, e o bloco de teoria já concluído (sem marca: o agente não a deu) dá o
// estudado ao tópico dele. Nada disso entra no diário.
TEST(test_studied_by_plan_migration)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "v63");
    test_remove_db(arena, path);
    Db_Schema before = {.migrations = DB_MIGRATIONS,
                        .count = 63,
                        .base = {DB_SQL_ESQUEMA_BASE, sizeof(DB_SQL_ESQUEMA_BASE)},
                        .base_version = DB_BASE_VERSION};
    Db_Failure failure = {};
    Str8 error = {};
    Db *db = db_open_schema(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP}, &before, &failure,
                            &error);
    CHECK(db != nullptr);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(db_import_edital(db, arena, test_edital, nullptr, &error));
    // O banco como a versão 63 o gravava.
    const char *older =
        "INSERT INTO crono_plano (id, chave, autor, escrito_em, importado_em) VALUES "
        "(1, 'p', 'claude', '2026-11-15 20:00:00', '2026-11-15 20:01:00');"
        "INSERT INTO crono_dia_todos (cargo, data, plano) VALUES ('" C "', '2026-11-16', 1);"
        "INSERT INTO crono_bloco_todos (cargo, data, chave, ordem, tipo, titulo, minutos, "
        "principal, adicional) VALUES ('" C "', '2026-11-16', 'ce', 0, 'teoria', 'Licitação', "
        "60, 0, 0);"
        "INSERT INTO crono_bloco_item_todos (cargo, data, bloco, item, ordem) VALUES ('" C
        "', '2026-11-16', 'ce', '" C
        "/conhecimentos-especificos/licitacoes-contratos/planejamento-contratacoes', 0);"
        "INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, concluido_em, por) VALUES ('" C
        "', '2026-11-16', 'ce', '2026-11-16 10:00:00', 'agente');"
        "INSERT INTO marcacao (item, concluido_em) VALUES ('" C
        "/lingua-portuguesa/concordancia-regencia-crase/crase', '2026-11-10');"
        "INSERT INTO estudo_parte (item, parte, partes, concluido_em) VALUES ('" C
        "/lingua-portuguesa/sintaxe/pontuacao', 1, 3, '2026-11-11'), ('" C
        "/lingua-portuguesa/sintaxe/pontuacao', 2, 3, '2026-11-12');";
    char *message = nullptr;
    CHECK(sqlite3_exec(db->conn, older, nullptr, nullptr, &message) == SQLITE_OK);
    if (message != nullptr) {
        fprintf(stderr, "    %s\n", message);
        sqlite3_free(message);
    }
    CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("63"));
    i64 journal = test_journal_last(db, arena);
    db_close(db);
    db = db_open(arena, path, &error);
    CHECK(db != nullptr);
    if (db != nullptr) {
        CHECK_STR8(test_rows(db, arena, "PRAGMA user_version"), S8("64"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT substr(item, length('" C "') + 2), volta, parte, partes, "
                             "concluido_em, plano FROM estudo ORDER BY item, volta, parte"),
                   S8("conhecimentos-especificos/licitacoes-contratos/planejamento-contratacoes|"
                      "1|1|1|2026-11-16|1\n"
                      "lingua-portuguesa/concordancia-regencia-crase/crase|1|1|1|2026-11-10|0\n"
                      "lingua-portuguesa/sintaxe/pontuacao|1|1|3|2026-11-11|0\n"
                      "lingua-portuguesa/sintaxe/pontuacao|1|2|3|2026-11-12|0"));
        CHECK_STR8(test_rows(db, arena,
                             "SELECT substr(item, length('" C "') + 2), concluido_em, voltas "
                             "FROM marcacao ORDER BY item"),
                   S8("conhecimentos-especificos/licitacoes-contratos/planejamento-contratacoes|"
                      "2026-11-16|1\n"
                      "lingua-portuguesa/concordancia-regencia-crase/crase|2026-11-10|1"));
        CHECK_EQ_INT(test_journal_last(db, arena), journal);
        db_close(db);
    }
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// Um arquivo da versão 2 com um dia de um bloco de teoria sobre Crase: `estudo` é a entrada dele
// em "partes" (a parte, o total e a volta), `extra` o resto do bloco (", \"origem\": [...]").
#define TEST_CRASE C "/lingua-portuguesa/concordancia-regencia-crase/crase"
static Str8 test_v2_day(Arena *arena, i32 version, const char *key, const char *date,
                        const char *block, const char *estudo, const char *extra)
{
    return str8_fmt(arena,
                    "{\"formato\": \"concurseiro-cronograma\", \"versao\": %d, \"plano\": "
                    "{\"chave\": \"%s\", \"autor\": \"claude\", \"escrito_em\": "
                    "\"2026-11-16 19:00:00\"}, \"dias\": [{\"data\": \"%s\", \"blocos\": "
                    "[{\"chave\": \"%s\", \"tipo\": \"teoria\", \"titulo\": \"Crase\", "
                    "\"minutos\": 40, \"edital\": [\"" TEST_CRASE "\"]%s%s%s%s}]}]}",
                    (int) version, key, date, block, estudo != nullptr ? ", \"partes\": [" : "",
                    estudo != nullptr ? estudo : "", estudo != nullptr ? "]" : "",
                    extra != nullptr ? extra : "");
}

// A versão 2 do plano (migração 64): o estudo não se repete sem dizer o que é. A mesma volta e
// parte de um tópico em dois blocos de estudo é recusada, com a saída: partes (o mesmo estudo em
// sessões), "origem" (a retomada) ou "volta" (um novo estudo). A versão 1 continua aceitando.
TEST(test_plan_v2_study)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *whole = "{\"item\": \"" TEST_CRASE "\", \"parte\": 1, \"de\": 1}";
    CHECK(test_import(db, arena, test_v2_day(arena, 2, "a", "2026-11-16", "a", whole, nullptr),
                      "2026-11-16 20:00:00", nullptr));
    // O "1 de 1" fica nulo no banco (o tópico inteiro, como antes) e volta na visão do dia.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT coalesce(parte, '-'), coalesce(volta, '-') FROM crono_bloco_item"),
               S8("-|-"));
    CHECK_CONTAINS(test_rows(db, arena, "SELECT json FROM v_crono_dia_json"),
                   "\"partes\":[{\"item\":\"" TEST_CRASE "\",\"parte\":1,\"de\":1}]");
    // O mesmo estudo em outro bloco: recusado, com as três saídas.
    Db *copy = test_copy(db, arena);
    Str8 error =
        test_refused(copy, arena, test_v2_day(arena, 2, "b", "2026-11-17", "b", whole, nullptr),
                     "2026-11-16 20:30:00");
    CHECK_CONTAINS(error, "dias[0].blocos[0].partes: \"" TEST_CRASE
                          "\" já tem a 1ª volta inteira no bloco 2026-11-16/a");
    CHECK_CONTAINS(error, "use \"volta\": 2");
    // A parte é obrigatória na versão 2, e a versão 1 aceita o mesmo arquivo (o tópico inteiro).
    error =
        test_refused(copy, arena, test_v2_day(arena, 2, "b", "2026-11-17", "b", nullptr, nullptr),
                     "2026-11-16 20:30:00");
    CHECK_CONTAINS(error, "precisa dizer a parte em \"partes\"");
    CHECK(test_import(copy, arena, test_v2_day(arena, 1, "b", "2026-11-17", "b", nullptr, nullptr),
                      "2026-11-16 20:30:00", nullptr));
    db_close(copy);
    // Um novo estudo (a 2ª volta) entra, e a retomada (origem) também.
    copy = test_copy(db, arena);
    CHECK(test_import(copy, arena,
                      test_v2_day(arena, 2, "b", "2026-11-17", "b",
                                  "{\"item\": \"" TEST_CRASE
                                  "\", \"parte\": 1, \"de\": 1, \"volta\": 2}",
                                  nullptr),
                      "2026-11-16 20:30:00", nullptr));
    CHECK_STR8(test_rows(copy, arena, "SELECT volta FROM crono_bloco_item WHERE bloco = 'b'"),
               S8("2"));
    CHECK_CONTAINS(
        test_rows(copy, arena, "SELECT json FROM v_crono_dia_json WHERE data = '2026-11-17'"),
        "\"parte\":1,\"de\":1,\"volta\":2}");
    db_close(copy);
    copy = test_copy(db, arena);
    CHECK(test_import(
        copy, arena,
        test_v2_day(arena, 2, "b", "2026-11-17", "b", whole, ", \"origem\": [\"2026-11-16/a\"]"),
        "2026-11-16 20:30:00", nullptr));
    db_close(copy);
    // Retomadas em cadeia não duplicam o estudo original.
    copy = test_copy(db, arena);
    CHECK(test_import(
        copy, arena,
        test_v2_day(arena, 2, "b", "2026-11-17", "b", whole, ", \"origem\": [\"2026-11-16/a\"]"),
        "2026-11-16 20:30:00", nullptr));
    CHECK(test_import(
        copy, arena,
        test_v2_day(arena, 2, "c", "2026-11-18", "c", whole, ", \"origem\": [\"2026-11-17/b\"]"),
        "2026-11-17 20:40:00", nullptr));
    db_close(copy);
    // Descartar o estudo anterior permite planejá-lo de novo sem declarar outra volta.
    copy = test_copy(db, arena);
    Str8 discarded = test_sql_text(
        arena,
        "SELECT json_set(?1, '$.descartar', json_array(json_object('data', '2026-11-16', "
        "'bloco', 'a', 'motivo', 'Não estudado; replanejado')))",
        test_v2_day(arena, 2, "b", "2026-11-17", "b", whole, nullptr), (Str8) {});
    CHECK(test_import(copy, arena, discarded, "2026-11-17 20:30:00", nullptr));
    db_close(copy);
    // O mesmo tópico em duas partes, em dois blocos: entra; a mesma parte duas vezes, não.
    copy = test_copy(db, arena);
    // (a parte do bloco do dia 17)
#define TEST_TWO_PARTS(part)                                                                   \
    "{\"formato\": \"concurseiro-cronograma\", \"versao\": 2, \"plano\": {\"chave\": \"c\", "  \
    "\"autor\": \"claude\", \"escrito_em\": \"2026-11-16 20:10:00\"}, \"dias\": [{\"data\": "  \
    "\"2026-11-16\", \"blocos\": [{\"chave\": \"a\", \"tipo\": \"teoria\", \"titulo\": "       \
    "\"Crase\", \"minutos\": 40, \"edital\": [\"" TEST_CRASE "\"], \"partes\": [{\"item\": "   \
    "\"" TEST_CRASE "\", \"parte\": 1, \"de\": 2}]}]}, {\"data\": \"2026-11-17\", "            \
    "\"blocos\": [{\"chave\": \"b\", \"tipo\": \"leitura\", \"titulo\": \"Crase\", "           \
    "\"minutos\": 40, \"edital\": [\"" TEST_CRASE "\"], \"partes\": [{\"item\": \"" TEST_CRASE \
    "\", \"parte\": " #part ", \"de\": 2}]}]}]}"
    Str8 two = S8(TEST_TWO_PARTS(2));
    CHECK(test_import(copy, arena, two, "2026-11-16 20:30:00", nullptr));
    db_close(copy);
    copy = test_copy(db, arena);
    error = test_refused(copy, arena, S8(TEST_TWO_PARTS(1)), "2026-11-16 20:30:00");
    CHECK_CONTAINS(error, "já tem a parte 1 de 2 da 1ª volta no bloco 2026-11-16/a");
    db_close(copy);
    db_close(db);
    arena_destroy(arena);
}

// O estudo em voltas pelo plano: cada volta concluída conta no tópico (estudado duas vezes, a
// visão marcacao diz 2), e a 2ª volta em partes fica em andamento até a última.
TEST(test_studied_by_plan_voltas)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 file =
        S8("{\"formato\": \"concurseiro-cronograma\", \"versao\": 2, \"plano\": {\"chave\": \"v\", "
           "\"autor\": \"claude\", \"escrito_em\": \"2026-11-16 19:00:00\"}, \"dias\": ["
           "{\"data\": \"2026-11-16\", \"blocos\": [{\"chave\": \"a\", \"tipo\": \"teoria\", "
           "\"titulo\": \"Crase\", \"minutos\": 40, \"edital\": [\"" TEST_CRASE "\"], \"partes\": "
           "[{\"item\": \"" TEST_CRASE "\", \"parte\": 1, \"de\": 1}], \"tarefas\": [{\"chave\": "
           "\"t\", \"texto\": \"Estudar\"}]}]},"
           "{\"data\": \"2026-11-17\", \"blocos\": [{\"chave\": \"b\", \"tipo\": \"teoria\", "
           "\"titulo\": \"Crase de novo\", \"minutos\": 40, \"edital\": [\"" TEST_CRASE "\"], "
           "\"partes\": [{\"item\": \"" TEST_CRASE "\", \"parte\": 1, \"de\": 2, \"volta\": 2}], "
           "\"tarefas\": [{\"chave\": \"t\", \"texto\": \"Estudar\"}]}]},"
           "{\"data\": \"2026-11-18\", \"blocos\": [{\"chave\": \"c\", \"tipo\": \"teoria\", "
           "\"titulo\": \"Crase de novo\", \"minutos\": 40, \"edital\": [\"" TEST_CRASE "\"], "
           "\"partes\": [{\"item\": \"" TEST_CRASE "\", \"parte\": 2, \"de\": 2, \"volta\": 2}], "
           "\"tarefas\": [{\"chave\": \"t\", \"texto\": \"Estudar\"}]}]}]}");
    CHECK(test_import(db, arena, file, "2026-11-16 20:00:00", nullptr));
    test_task(db, arena, "2026-11-16", "a", "t", 1, "2026-11-16 21:00:00");
    test_task(db, arena, "2026-11-17", "b", "t", 1, "2026-11-17 21:00:00");
    Db_Cargo cargo = {};
    Str8 error = {};
    CHECK(db_load_cargo(db, arena, &cargo, &error));
    const Db_Item *crase = nullptr;
    for (u32 m = 0; m < cargo.materia_count && crase == nullptr; m++) {
        const Db_Item *stack[16] = {&cargo.materias[m]};
        u32 top = 1;
        while (top > 0 && crase == nullptr) {
            const Db_Item *it = stack[--top];
            if (str8_equal(it->key, S8(TEST_CRASE))) {
                crase = it;
            }
            for (u32 i = 0; i < it->child_count && top < 16; i++) {
                stack[top++] = &it->children[i];
            }
        }
    }
    CHECK(crase != nullptr);
    if (crase != nullptr) {
        CHECK(crase->done && crase->voltas == 1 && crase->volta_now == 2);
        CHECK(crase->parts_done == 1 && crase->parts_total == 2);
    }
    test_task(db, arena, "2026-11-18", "c", "t", 1, "2026-11-18 21:00:00");
    CHECK_STR8(test_rows(db, arena, "SELECT concluido_em, voltas FROM marcacao"),
               S8("2026-11-16|2"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT volta, parte, partes, concluido_em, plano FROM estudo "
                         "ORDER BY volta, parte"),
               S8("1|1|1|2026-11-16|1\n2|1|2|2026-11-17|1\n2|2|2|2026-11-18|1"));
    db_close(db);
    arena_destroy(arena);
}

// O Gemini planeja como ele mesmo (migração 56): o plano dele entra, e o histórico guarda o autor.
TEST(test_crono_gemini)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena,
                      test_file(arena, "plano-gemini", "gemini", "2026-11-19 20:59:00",
                                "json_array(json_set(json_extract(?1, '$.dias[4]'), "
                                "'$.blocos[0].minutos', 80))",
                                nullptr),
                      "2026-11-19 21:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
    CHECK_STR8(test_rows(db, arena, "SELECT autor FROM crono_plano WHERE chave = 'plano-gemini'"),
               S8("gemini"));
    db_close(db);
    arena_destroy(arena);
}

// Arquivos recusados pela forma, cada um com a primeira falha (caminho JSON e motivo), sobre a
// semana do exemplo num banco sem cronograma ("agora" = 15/11 20:41). Nada é gravado.
static const TestCase TEST_BAD_SHAPE[] = {
    {"json_set(?1, '$.formato', 'concurseiro-edital')",
     "formato: precisa ser \"concurseiro-cronograma\""},
    {"json_set(?1, '$.versao', 3)",
     "versao: a versão 3 não é lida por este programa (ele lê as versões 1 e 2)"},
    // A versão 2 (migração 64): todo item de um bloco de estudo diz a parte e a volta.
    {"json_set(?1, '$.versao', 2)",
     "dias[0].blocos[0].edital[0]: o item \"" C
     "/conhecimentos-especificos/licitaco…\" de um bloco de estudo precisa dizer a parte em "
     "\"partes\""},
    {"json_remove(?1, '$.plano.autor')", "plano.autor: campo obrigatório ausente"},
    {"json_set(?1, '$.plano.autor', 'gpt')",
     "plano.autor: \"gpt\" não é um autor conhecido (use claude, codex, gemini ou dono)"},
    {"json_set(?1, '$.plano.escrito_em', '2026-11-15')",
     "plano.escrito_em: \"2026-11-15\" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)"},
    {"json_set(?1, '$.plano.escrito_em', '2031-01-01 10:00:00')",
     "plano.escrito_em: \"2031-01-01 10:00:00\" vem depois da importação (2026-11-15 20:41:00): "
     "escrito_em é quando você leu o banco para escrever o arquivo"},
    {"json_set(?1, '$.plano.chave', 'Semana 47')",
     "plano.chave: \"Semana 47\" não é uma chave válida (use a-z, 0-9 e hífen)"},
    {"json_set(?1, '$.observacao', 'x')", "observacao: campo desconhecido"},
    {"json_set(?1, '$.dias[0].blocos[0].duracao', 90)",
     "dias[0].blocos[0].duracao: campo desconhecido"},
    {"json_set(?1, '$.dias[0].blocos[1].tipo', 'estudo')",
     "dias[0].blocos[1].tipo: \"estudo\" não é um tipo de bloco (use teoria, leitura, questoes, "
     "revisao, simulado, correcao, discursiva, outro)"},
    {"json_set(?1, '$.dias[0].blocos[0].minutos', 3)",
     "dias[0].blocos[0].minutos: 3 está fora da faixa (5 a 600)"},
    {"json_set(?1, '$.dias[0].blocos[0].minutos', '90')",
     "dias[0].blocos[0].minutos: precisa ser um número inteiro"},
    {"json_set(?1, '$.dias[0].blocos[0].minutos', 90.5)",
     "dias[0].blocos[0].minutos: precisa ser um número inteiro"},
    {"json_remove(?1, '$.dias[0].blocos[0].minutos')",
     "dias[0].blocos[0].minutos: campo obrigatório ausente"},
    {"json_remove(?1, '$.dias[0].blocos[1].titulo')",
     "dias[0].blocos[1].titulo: campo obrigatório ausente"},
    {"json_set(?1, '$.dias[0].blocos[1].chave', 'LP_Crase')",
     "dias[0].blocos[1].chave: \"LP_Crase\" não é uma chave válida (use a-z, 0-9 e hífen)"},
    {"json_set(?1, '$.dias[0].blocos[2].chave', 'lp-concordancia')",
     "dias[0].blocos[2].chave: \"lp-concordancia\" repete a chave de dias[0].blocos[1]"},
    {"json_set(?1, '$.dias[1].data', '2026-11-16')",
     "dias[1].data: \"2026-11-16\" repete a data de dias[0]"},
    {"json_set(?1, '$.dias[0].data', '2026-11-31')",
     "dias[0].data: \"2026-11-31\" não é uma data válida (use AAAA-MM-DD)"},
    {"json_set(?1, '$.dias[0].blocos[1].edital', "
     "json_array('lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal'))",
     "dias[0].blocos[1].edital[0]: "
     "\"lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal\" não é chave de item "
     "de edital importado (use a chave completa: edital/cargo/matéria/...)"},
    {"json_insert(?1, '$.dias[0].blocos[0].edital[#]', json_extract(?1, "
     "'$.dias[0].blocos[0].edital[0]'))",
     "dias[0].blocos[0].edital[2]: \"" C "/conhecimentos-especificos/licitacoes-contratos/"
     "planejamento-contratacoes\" repete dias[0].blocos[0].edital[0]"},
    {"json_remove(?1, '$.dias[0].blocos[0].tarefas[2].unidade')",
     "dias[0].blocos[0].tarefas[2].unidade: campo obrigatório quando há meta"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas[2].unidade', 'minutos')",
     "dias[0].blocos[0].tarefas[2].unidade: \"minutos\" não é uma unidade de meta (use artigos, "
     "aulas, cartoes, paginas, questoes)"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas[2].meta', 0)",
     "dias[0].blocos[0].tarefas[2].meta: 0 está fora da faixa (1 a 1000)"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas[1].chave', 'lei')",
     "dias[0].blocos[0].tarefas[1].chave: \"lei\" repete a chave de dias[0].blocos[0].tarefas[0]"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas[0].texto', 'Ler o art. 5º e os arts. 18 a 27 da "
     "Lei 14.133, com marcação a lápis, um resumo das hipóteses de dispensa e um quadro "
     "comparativo')",
     "dias[0].blocos[0].tarefas[0].texto: o texto tem 129 caracteres (máximo 120)"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas', json_array(json(json_extract(?1, "
     "'$.dias[0].blocos[0].tarefas[2]')), json(json_extract(?1, "
     "'$.dias[0].blocos[0].tarefas[1]')), "
     "json(json_extract(?1, '$.dias[0].blocos[0].tarefas[0]'))))",
     "dias[0].blocos[0].tarefas[1]: as caixas de marcar vêm antes das metas (a tela mostra nessa "
     "ordem)"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas[0].item', '" C
     "/lingua-portuguesa/concordancia-regencia-crase/crase')",
     // A chave longa sai cortada na mensagem.
     "dias[0].blocos[0].tarefas[0].item: \"" C
     "/lingua-portuguesa/concordancia-reg…\" não está na lista edital do bloco"},
    // As partes (migração 55): de um tópico da lista edital do bloco, uma vez só, dentro do total.
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', '" C
     "/lingua-portuguesa/concordancia-regencia-crase/crase', 'parte', 1, 'de', 2)))",
     "dias[0].blocos[1].partes[0].item: \"" C
     "/lingua-portuguesa/concordancia-reg…\" não está na lista edital do bloco"},
    {"json_set(?1, '$.dias[0].blocos[1].edital', json_array('" C
     "/lingua-portuguesa/concordancia-regencia-crase/concordancia'), '$.dias[0].blocos[1].partes', "
     "json_array(json_object('item', '" C
     "/lingua-portuguesa/concordancia-regencia-crase/concordancia', 'parte', 1, 'de', 2)))",
     "dias[0].blocos[1].partes[0].item: \"" C
     "/lingua-portuguesa/concordancia-reg…\" tem subitens: as partes são de um tópico (divida "
     "os tópicos dele; o assunto inteiro é a parte 1 de 1)"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', json_extract(?1, "
     "'$.dias[0].blocos[1].edital[0]'), 'parte', 3, 'de', 2)))",
     "dias[0].blocos[1].partes[0].parte: a parte 3 passa do total (de 2)"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', json_extract(?1, "
     "'$.dias[0].blocos[1].edital[0]'), 'parte', 1, 'de', 21)))",
     "dias[0].blocos[1].partes[0].de: 21 está fora da faixa (1 a 20)"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', json_extract(?1, "
     "'$.dias[0].blocos[1].edital[0]'), 'parte', 1, 'de', 1, 'volta', 21)))",
     "dias[0].blocos[1].partes[0].volta: 21 está fora da faixa (1 a 20)"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', json_extract(?1, "
     "'$.dias[0].blocos[1].edital[0]'), 'parte', 1)))",
     "dias[0].blocos[1].partes[0].de: campo obrigatório ausente"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', json_extract(?1, "
     "'$.dias[0].blocos[1].edital[0]'), 'parte', 1, 'de', 2, 'total', 2)))",
     "dias[0].blocos[1].partes[0].total: campo desconhecido"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array(json_object('item', json_extract(?1, "
     "'$.dias[0].blocos[1].edital[0]'), 'parte', 1, 'de', 2), json_object('item', "
     "json_extract(?1, '$.dias[0].blocos[1].edital[0]'), 'parte', 2, 'de', 2)))",
     "dias[0].blocos[1].partes[1].item: \"" C
     "/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal\" repete "
     "dias[0].blocos[1].partes[0]"},
    {"json_set(?1, '$.dias[0].blocos[1].partes', json_array('" C
     "/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal'))",
     "dias[0].blocos[1].partes[0]: precisa ser um objeto ({ ... })"},
    {"json_set(?1, '$.dias[0].blocos[1].principal', json('true'))",
     "dias[0].blocos[1].principal: o dia já tem um bloco principal (dias[0].blocos[0])"},
    {"json_set(?1, '$.dias[0].blocos[3].principal', json('true'))",
     "dias[0].blocos[3].principal: uma atividade adicional não pode ser principal"},
    {"json_set(?1, '$.dias[0].blocos[3].nota', 'Uma semana depois do estudo.')",
     "dias[0].blocos[3].nota: uma atividade adicional não leva nota (o cartão dela mostra só "
     "título, tópico e meta)"},
    {"json_set(?1, '$.dias[0].blocos[3].inicio', '22:00')",
     "dias[0].blocos[3].inicio: uma atividade adicional não leva horário"},
    {"json_set(?1, '$.dias[0].blocos[3].objetivo', json_array('Lembrar'))",
     "dias[0].blocos[3].objetivo: uma atividade adicional não leva objetivo"},
    {"json_set(?1, '$.dias[0].blocos[3].titulo', 'Revisão de uma semana: organização "
     "administrativa')",
     "dias[0].blocos[3].titulo: o texto tem 49 caracteres (máximo 48 numa atividade adicional)"},
    {"json_set(?1, '$.dias[0].blocos[3].tarefas', json('[{\"chave\": \"erros\", \"texto\": "
     "\"Refazer as questões que errou\"}]'))",
     "dias[0].blocos[3].tarefas[0]: a tarefa de uma atividade adicional precisa de meta e unidade "
     "(o cartão já é a caixa de marcar)"},
    {"json_set(?1, '$.dias[0].blocos[3].tarefas', json('[{\"chave\": \"a\", \"texto\": "
     "\"Questões\", \"meta\": 5, \"unidade\": \"questoes\"}, {\"chave\": \"b\", \"texto\": "
     "\"Cartões\", \"meta\": 20, \"unidade\": \"cartoes\"}]'))",
     "dias[0].blocos[3].tarefas: uma atividade adicional tem no máximo uma tarefa (a meta que o "
     "cartão mostra)"},
    {"json_set(?1, '$.dias[0].blocos[0].inicio', '19:00', '$.dias[0].blocos[1].inicio', '19:30')",
     "dias[0].blocos[1].inicio: \"19:30\" começa antes de dias[0].blocos[0] terminar (19:00 + 90 "
     "min = 20:30)"},
    {"json_set(?1, '$.dias[0].blocos[0].inicio', '19:00', '$.dias[0].blocos[1].inicio', '18:30')",
     "dias[0].blocos[1].inicio: \"18:30\" começa antes de dias[0].blocos[0] terminar (19:00 + 90 "
     "min = 20:30)"},
    {"json_set(?1, '$.dias[0].blocos[0].inicio', '23:00')",
     "dias[0].blocos[0].inicio: o bloco começa às 23:00 e passa da meia-noite (90 min)"},
    {"json_set(?1, '$.dias[0].blocos[0].inicio', '25:00')",
     "dias[0].blocos[0].inicio: \"25:00\" não é um horário válido (use HH:MM, de 00:00 a 23:59)"},
    {"json_set(?1, '$.dias[0].blocos[0].principal', 'sim')",
     "dias[0].blocos[0].principal: precisa ser true ou false"},
    {"json_set(?1, '$.dias[0].blocos[0].minutos', 300, '$.dias[0].blocos[1].minutos', 300, "
     "'$.dias[0].blocos[2].minutos', 300, '$.dias[0].blocos[3].minutos', 300)",
     "dias[0].blocos: os blocos somam 1200 minutos (máximo 960, 16 horas)"},
    {"json_set(?1, '$.dias[0].apagar', json('true'))",
     "dias[0].apagar: um dia com \"apagar\" leva só a data"},
    {"json_set(?1, '$.dias[0].apagar', json('false'))",
     "dias[0].apagar: só aceita true (para manter o dia, tire o campo)"},
    {"json_remove(?1, '$.dias[0].blocos')",
     "dias[0].blocos: campo obrigatório ausente ([] num dia de folga; \"apagar\": true tira o dia "
     "do plano)"},
    {"json_set(?1, '$.dias[0].titulo', 'Licitação, concordância verbal e porcentagem hoje')",
     "dias[0].titulo: o texto tem 49 caracteres (máximo 48)"},
    // As notas do dia e do bloco são markdown (a quebra de linha vale): até 1500 caracteres, sem
    // os outros caracteres de controle.
    {"json_set(?1, '$.dias[0].nota', replace(hex(zeroblob(1501)), '00', 'x'))",
     "dias[0].nota: o texto tem 1501 caracteres (máximo 1500)"},
    {"json_set(?1, '$.dias[0].blocos[0].nota', replace(hex(zeroblob(1501)), '00', 'x'))",
     "dias[0].blocos[0].nota: o texto tem 1501 caracteres (máximo 1500)"},
    {"json_set(?1, '$.dias[0].blocos[0].nota', 'Duas linhas' || char(10) || 'e um' || char(7))",
     "dias[0].blocos[0].nota: o texto tem caractere de controle (só a quebra de linha e a "
     "tabulação são aceitas)"},
    {"json_set(?1, '$.dias[0].nota', 'Uma linha' || char(10))",
     "dias[0].nota: o texto tem espaço ou quebra de linha sobrando no início ou no fim"},
    {"json_set(?1, '$.dias[0].blocos[0].titulo', 'Licitação' || char(10) || 'parte 1')",
     "dias[0].blocos[0].titulo: o texto tem caractere de controle"},
    {"json_set(?1, '$.dias[0].blocos[0].titulo', 'Licitação' || char(8232) || 'parte 1')",
     "dias[0].blocos[0].titulo: o texto tem caractere de controle"},
    {"replace(?1, '\"Planejamento e princípios da licitação\"', '\"Licitação\\u0000\"')",
     "dias[0].blocos[0].titulo: o texto tem caractere de controle"},
    {"replace(?1, '\"Planejamento e princípios da licitação\"', '\"\\ud800 Licitação\"')",
     "dias[0].blocos[0].titulo: o texto tem um \\u sem par (metade de um caractere UTF-16)"},
    {"json_set(?1, '$.dias[0].blocos[0].titulo', ' Licitação')",
     "dias[0].blocos[0].titulo: o texto tem espaço sobrando no início ou no fim"},
    {"json_set(?1, '$.dias[0].blocos[0].titulo', 'Licitação' || char(160))",
     "dias[0].blocos[0].titulo: o texto tem espaço sobrando no início ou no fim"},
    {"json_set(?1, '$.dias[0].blocos[0].titulo', '')",
     "dias[0].blocos[0].titulo: o texto está vazio"},
    {"json_set(?1, '$.dias[0].blocos[0].titulo', replace(hex(zeroblob(61)), '00', 'x'))",
     "dias[0].blocos[0].titulo: o texto tem 61 caracteres (máximo 60)"},
    {"json_set(?1, '$.dias[0].blocos[0].objetivo', json((WITH RECURSIVE n (i) AS (SELECT 1 "
     "UNION ALL SELECT i + 1 FROM n WHERE i < 101) SELECT json_group_array('a' || i) FROM n)))",
     "dias[0].blocos[0].objetivo: a lista tem 101 elementos (máximo 100)"},
    {"json_set(?1, '$.dias[0].blocos[0].objetivo', json_array('ok', 3))",
     "dias[0].blocos[0].objetivo[1]: precisa ser um texto"},
    {"json_set(?1, '$.dias[0].blocos[0].tarefas', json_object())",
     "dias[0].blocos[0].tarefas: precisa ser uma lista ([ ... ])"},
    {"json_set(?1, '$.dias[0].blocos[0].chave', replace(hex(zeroblob(70)), '00', 'a'))",
     "dias[0].blocos[0].chave: a chave tem 70 caracteres (máximo 64)"},
    {"json_set(?1, '$.dias[0].blocos[0].origem', json_array('18/11/rl-regra-de-tres'))",
     "dias[0].blocos[0].origem[0]: \"18/11/rl-regra-de-tres\" não é uma origem válida (use "
     "AAAA-MM-DD/chave-do-bloco)"},
    {"json_set(?1, '$.dias[0].blocos[0].origem', json_array('2026-11-09/x', '2026-11-09/x'))",
     "dias[0].blocos[0].origem[1]: \"2026-11-09/x\" repete dias[0].blocos[0].origem[0]"},
    {"json_set(?1, '$.dias[0]', '2026-11-16')", "dias[0]: precisa ser um objeto ({ ... })"},
    {"json_set(?1, '$.dias', json((WITH RECURSIVE n (i) AS (SELECT 1 UNION ALL SELECT i + 1 "
     "FROM n WHERE i < 401) SELECT json_group_array(json('{\"data\": \"2027-01-01\", "
     "\"blocos\": []}')) FROM n)))",
     "dias: a lista tem 401 elementos (máximo 400)"},
    {"json_set(?1, '$.dias', json_array())", "dias: a lista está vazia"},
    {"json_set(?1, '$.descartar', json_object())", "descartar: precisa ser uma lista ([ ... ])"},
    {"json_set(?1, '$.descartar', json('[{\"data\": \"2026-11-10\", \"bloco\": \"x\"}]'))",
     "descartar[0].motivo: campo obrigatório ausente"},
    {"json_set(?1, '$.descartar', json('[{\"data\": \"2026-11-10\", \"bloco\": \"x\", \"motivo\": "
     "\"a\"}, {\"data\": \"2026-11-10\", \"bloco\": \"x\", \"motivo\": \"b\"}]'))",
     "descartar[1]: \"2026-11-10/x\" repete descartar[0]"},
    {"'[]'", "o arquivo precisa ser um objeto JSON ({ ... })"},
    {"replace(?1, '\"tipo\": \"teoria\",', '\"tipo\": \"teoria\", \"tipo\": \"leitura\",')",
     "dias[0].blocos[0].tipo: o campo aparece mais de uma vez"},
    // A conferência do JSON antes do SQL, a mesma do edital.
    {"'{\"formato\": \"concurseiro-cronograma\",'", "JSON inválido: o arquivo acaba no meio"},
    {"'{\"formato\": \"concurseiro-cronograma\", // comentário' || char(10) || '}'",
     "o arquivo usa recursos do JSON5"},
};

TEST(test_refused_by_shape)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 counts = test_counts(db, arena);
    for (u32 i = 0; i < ARRAY_COUNT(TEST_BAD_SHAPE); i++) {
        Str8 file = test_edit(arena, test_semana, TEST_BAD_SHAPE[i].edit);
        Str8 error = test_refused(db, arena, file, "2026-11-15 20:41:00");
        CHECK_CONTAINS(error, TEST_BAD_SHAPE[i].expected);
        CHECK_STR8(test_counts(db, arena), counts);
    }
    // Uma recusa não deixa nada para trás: a mesma conexão importa o arquivo bom em seguida.
    CHECK(test_import(db, arena, test_semana, "2026-11-15 20:41:00", nullptr));
    db_close(db);
    arena_destroy(arena);
}

// null e [] num campo opcional são o mesmo que ausente: o arquivo cheio deles dá o mesmo banco que
// o arquivo limpo (reimportar o limpo dá "igual"). E a unidade "cartoes" existe.
TEST(test_null_and_empty)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *extra_day =
        "json('{\"data\": \"2026-11-23\", \"blocos\": [{\"chave\": \"cartoes\", "
        "\"tipo\": \"revisao\", \"titulo\": \"Cartões de Português\", "
        "\"minutos\": 20, \"adicional\": true, \"tarefas\": [{\"chave\": "
        "\"cartoes\", \"texto\": \"Cartões\", \"meta\": 50, \"unidade\": "
        "\"cartoes\"}]}]}')";
    Str8 nulls = test_edit(
        arena, test_semana,
        str8_to_cstr(arena,
                     str8_fmt(arena,
                              "json_insert(json_set(?1, "
                              "'$.dias[0].blocos[1].inicio', json('null'), "
                              "'$.dias[0].blocos[1].principal', json('null'), "
                              "'$.dias[0].blocos[1].adicional', json('null'), "
                              "'$.dias[0].blocos[1].nota', json('null'), "
                              "'$.dias[0].blocos[1].objetivo', json('null'), "
                              "'$.dias[0].blocos[1].origem', json('[]'), "
                              "'$.dias[0].blocos[1].tarefas[0].meta', json('null'), "
                              "'$.dias[0].blocos[1].tarefas[0].unidade', json('null'), "
                              "'$.dias[0].blocos[1].tarefas[0].item', json('null'), "
                              "'$.dias[0].blocos[2].edital', json('null'), "
                              "'$.dias[0].blocos[2].objetivo', json('[]'), "
                              "'$.dias[0].blocos[3].tarefas', json('[]'), "
                              "'$.dias[0].titulo', json('null'), '$.dias[0].nota', json('null'), "
                              "'$.descartar', json('[]')), '$.dias[#]', %s)",
                              extra_day)));
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, nulls, "2026-11-15 20:41:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("8 0 0 0 0"));
    Str8 clean = test_edit(arena, test_semana,
                           str8_to_cstr(arena, str8_fmt(arena,
                                                        "json_insert(json_set(json_remove(?1, "
                                                        "'$.dias[0].blocos[2].edital'), "
                                                        "'$.plano.escrito_em', "
                                                        "'2026-11-15 20:45:00'), '$.dias[#]', %s)",
                                                        extra_day)));
    CHECK(test_import(db, arena, clean, "2026-11-15 20:46:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 8 0 0"));
    db_close(db);
    arena_destroy(arena);
}

// ---- A tela ------------------------------------------------------------------------------------

// db_load_crono de 16 a 22/11, depois do replanejamento, com os números que a tela mostra; o
// resumo de quinta, montado como a tela monta, é o mesmo de v_dia.
TEST(test_load_crono)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, test_replano, "2026-11-19 22:15:00", &stats));
    Db_Crono crono = {};
    Str8 error = {};
    u64 mark = arena_pos(arena);
    double start = test_now_ms();
    u32 runs = 50;
    bool ok = true;
    for (u32 i = 0; ok && i < runs; i++) {
        arena_pop_to(arena, mark);
        ok = db_load_crono(db, arena, S8("2026-11-16"), 7, &crono, &error);
    }
    double per_load = (test_now_ms() - start) / (double) runs;
    CHECK(ok);
    if (!ok) {
        fprintf(stderr, "    db_load_crono: %.*s\n", (int) error.len, (const char *) error.data);
        db_close(db);
        arena_destroy(arena);
        return;
    }
    u32 blocks = 0;
    u32 tasks = 0;
    u32 topics = 0;
    for (u32 d = 0; d < crono.day_count; d++) {
        blocks += crono.days[d].block_count;
        for (u32 b = 0; b < crono.days[d].block_count; b++) {
            tasks += crono.days[d].blocks[b].task_count;
            topics += crono.days[d].blocks[b].topic_count;
        }
    }
    fprintf(stderr, "    db_load_crono de 7 dias (%u blocos, %u tarefas, %u itens): %.3f ms\n",
            blocks, tasks, topics, per_load);
    CHECK_EQ_INT(crono.day_count, 7);
    CHECK_EQ_INT(blocks, 26);
    CHECK_EQ_INT(tasks, 42);
    CHECK_EQ_INT(topics, 33);
    CHECK_EQ_INT(crono.next_planned.len, 0);
    CHECK(crono.has_plan);
    CHECK_STR8(crono.days[0].date, S8("2026-11-16"));
    CHECK_STR8(crono.days[6].date, S8("2026-11-22"));

    Db_CronoDay *thursday = &crono.days[3];
    CHECK(thursday->planned);
    CHECK_STR8(thursday->title, S8("Reta final da licitação"));
    CHECK_STR8(thursday->note, S8("Contratação direta fecha a parte de licitação da Lei 14.133; "
                                  "contratos ficam para sexta, antes do simulado."));
    CHECK_EQ_INT(thursday->block_count, 4);
    if (thursday->block_count == 4) {
        Db_CronoBlock *ce = &thursday->blocks[0];
        CHECK_STR8(ce->key, S8("ce-contratacao-direta"));
        CHECK_STR8(ce->type, S8("teoria"));
        CHECK_STR8(ce->type_name, S8("Teoria"));
        CHECK_STR8(ce->type_icon, S8("book-bookmark"));
        CHECK_STR8(ce->title, S8("Dispensa e inexigibilidade"));
        CHECK_EQ_INT(ce->start.len, 0);
        CHECK_EQ_INT(ce->minutes, 75);
        CHECK(ce->main && !ce->extra);
        CHECK_EQ_INT(ce->note.len, 0);
        CHECK_EQ_INT(ce->goal_count, 2);
        if (ce->goal_count == 2) {
            CHECK_STR8(ce->goals[0],
                       S8("Separar dispensa de inexigibilidade pelo motivo, sem decorar a lista"));
            CHECK_STR8(ce->goals[1], S8("Saber os limites de valor da dispensa (art. 75, I e II)"));
        }
        CHECK_STR8(ce->materia, S8(C "/conhecimentos-especificos"));
        CHECK_STR8(ce->done_at, S8("2026-11-19 20:12:00"));
        CHECK_EQ_INT(ce->study_seconds, 0); // o foco antigo não conta: só materiais e baterias
        CHECK_EQ_INT(ce->moved_to.len + ce->discard_reason.len, 0);
        CHECK_EQ_INT(ce->topic_count, 1);
        if (ce->topic_count == 1) {
            CHECK_STR8(ce->topics[0].key,
                       S8(C "/conhecimentos-especificos/licitacoes-contratos/contratacao-direta"));
            CHECK_STR8(ce->topics[0].name, S8("Contratação direta"));
            CHECK_STR8(ce->topics[0].context, S8("Licitações e contratos administrativos"));
            CHECK_EQ_INT(ce->topics[0].leaf_count, 1);
            CHECK_EQ_INT(ce->topics[0].done_count, 1); // o bloco de teoria concluído a marca
        }
        CHECK_EQ_INT(ce->task_count, 3);
        if (ce->task_count == 3) {
            CHECK_STR8(ce->tasks[0].key, S8("lei"));
            CHECK_EQ_INT(ce->tasks[0].target, 0);
            CHECK_EQ_INT(ce->tasks[0].amount, 1);
            CHECK_EQ_INT(ce->tasks[0].unit.len, 0);
            CHECK_STR8(ce->tasks[1].updated_at, S8("2026-11-19 19:46:00"));
            CHECK_STR8(ce->tasks[2].text, S8("Questões da FEPESE"));
            CHECK_EQ_INT(ce->tasks[2].target, 20);
            CHECK_EQ_INT(ce->tasks[2].amount, 20);
            CHECK_STR8(ce->tasks[2].unit, S8("questoes"));
            CHECK_STR8(ce->tasks[2].unit_one, S8("questão"));
            CHECK_STR8(ce->tasks[2].unit_many, S8("questões"));
            CHECK_STR8(ce->tasks[2].updated_at, S8("2026-11-19 20:12:00"));
        }
        Db_CronoBlock *crase = &thursday->blocks[1];
        CHECK_STR8(crase->title, S8("Crase: regra e exceções"));
        CHECK(!crase->main && !crase->extra);
        CHECK_EQ_INT(crase->done_at.len, 0);
        CHECK_EQ_INT(crase->study_seconds, 0);
        CHECK_STR8(crase->materia, S8(C "/lingua-portuguesa"));
        if (crase->topic_count == 1) {
            CHECK_STR8(crase->topics[0].name, S8("Crase"));
            CHECK_STR8(crase->topics[0].context, S8("Concordância, regência e crase"));
        }
        if (crase->task_count == 2) {
            CHECK_EQ_INT(crase->tasks[0].amount, 1);
            CHECK_EQ_INT(crase->tasks[1].amount, 8);
            CHECK_EQ_INT(crase->tasks[1].target, 20);
        }
        Db_CronoBlock *news = &thursday->blocks[2];
        CHECK_STR8(news->type_name, S8("Leitura"));
        CHECK_STR8(news->type_icon, S8("scroll"));
        CHECK_STR8(news->note, S8("O edital cobra os fatos de 27/10/2025 a 26/10/2026."));
        CHECK_EQ_INT(news->goal_count, 0);
        if (news->topic_count == 1) {
            CHECK_STR8(news->topics[0].name, S8("Atualidades"));
            CHECK_EQ_INT(news->topics[0].context.len, 0); // o pai é a matéria
        }
        Db_CronoBlock *review = &thursday->blocks[3];
        CHECK(review->extra && !review->main);
        CHECK_STR8(review->title, S8("Refazer os erros de ontem"));
        CHECK_EQ_INT(review->task_count, 0);
        if (review->topic_count == 1) {
            CHECK_STR8(review->topics[0].name, S8("Verbal"));
            CHECK_STR8(review->topics[0].context, S8("Regência"));
            CHECK_EQ_INT(review->topics[0].done_count, 1);
        }
    }

    // O resumo de quinta como a tela o monta (só os blocos que não são adicionais; questões
    // feitas limitadas pela meta) e o tempo estudado no dia, iguais a v_dia: 1 de 3 blocos, 28 de
    // 50 questões, 85 min.
    u32 done = 0;
    u32 counted = 0;
    i64 questions = 0;
    i64 planned_questions = 0;
    for (u32 b = 0; b < thursday->block_count; b++) {
        const Db_CronoBlock *block = &thursday->blocks[b];
        if (block->extra) {
            continue;
        }
        counted++;
        done += block->done_at.len > 0 ? 1u : 0u;
        for (u32 t = 0; t < block->task_count; t++) {
            if (str8_equal(block->tasks[t].unit, S8("questoes"))) {
                questions += MIN(block->tasks[t].amount, block->tasks[t].target);
                planned_questions += block->tasks[t].target;
            }
        }
    }
    // O foco do dia em v_dia é o histórico (sessao_foco), somado pelo dia de estudo.
    i64 seconds = 0;
    CHECK(str8_to_i64(test_rows(db, arena,
                                "SELECT coalesce(sum(segundos), 0) FROM sessao_foco "
                                "WHERE date(inicio, (SELECT desvio FROM v_virada)) = '2026-11-19'"),
                      &seconds));
    Str8 screen = str8_fmt(arena, "%lld|%lld|%lld|%u|%u", (long long) (seconds / 60),
                           (long long) questions, (long long) planned_questions, done, counted);
    CHECK_STR8(screen, S8("85|28|50|1|3")); // as metas dos objetivos, à parte de v_dia
    CHECK_STR8(test_rows(db, arena,
                         "SELECT minutos_foco_dia, 28, 50, blocos_feitos, blocos FROM v_dia "
                         "WHERE data = '2026-11-19'"),
               screen);
    // As questões de v_dia são as das baterias (como a tela); este plano não tem bateria, e a meta
    // dos objetivos (28 de 50) não entra nelas.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT questoes_feitas, questoes_previstas FROM v_dia "
                         "WHERE data = '2026-11-19'"),
               S8("0|0"));

    // Sexta, replanejada pelo Codex: a adicional com a meta do que faltou da LC 90.
    Db_CronoDay *friday = &crono.days[4];
    CHECK_EQ_INT(friday->block_count, 5);
    if (friday->block_count == 5) {
        CHECK_STR8(friday->blocks[4].key, S8("ce-lc-90-fim"));
        CHECK(friday->blocks[4].extra);
        CHECK_EQ_INT(friday->blocks[4].task_count, 1);
    }

    // A semana anterior não tem plano: o próximo dia com plano é 16/11.
    CHECK(db_load_crono(db, arena, S8("2026-11-09"), 7, &crono, &error));
    CHECK_STR8(crono.next_planned, S8("2026-11-16"));
    CHECK(crono.has_plan);
    for (u32 d = 0; d < crono.day_count; d++) {
        CHECK(!crono.days[d].planned);
        CHECK_EQ_INT(crono.days[d].block_count, 0);
    }
    // Um banco editado por fora (chaves estrangeiras desligadas, texto que não é UTF-8) vira erro,
    // e a arena volta aonde estava.
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_keys = OFF"), S8(""));
    CHECK_STR8(test_rows(db, arena,
                         "INSERT INTO crono_bloco_todos (cargo, data, chave, ordem, tipo, titulo, "
                         "minutos, principal, adicional) VALUES ((SELECT cargo FROM v_escopo), "
                         "'2026-11-25', 'x', 0, 'teoria', 'X', 30, 0, 0) RETURNING chave"),
               S8("x"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_keys = ON"), S8(""));
    u64 before = arena_pos(arena);
    CHECK(!db_load_crono(db, arena, S8("2026-11-23"), 7, &crono, &error));
    CHECK_STR8(error, S8("erro ao ler o cronograma do banco: o cronograma está inconsistente no "
                         "banco (dia \"2026-11-25\")"));
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATABASE);
    CHECK_EQ_INT(crono.day_count, 0);
    CHECK_EQ_INT(arena_pos(arena), before + error.len + 1); // só a mensagem (com o '\0')
    CHECK_STR8(test_rows(db, arena,
                         "UPDATE crono_bloco_todos SET titulo = CAST(x'C328' AS TEXT) "
                         "WHERE data = '2026-11-19' AND chave = 'lp-crase' RETURNING 1"),
               S8("1"));
    CHECK(!db_load_crono(db, arena, S8("2026-11-16"), 7, &crono, &error));
    CHECK_STR8(error, S8("erro ao ler o cronograma do banco: o cronograma está inconsistente no "
                         "banco (bloco \"2026-11-19/lp-crase\")"));

    // Uma faixa que vira o mês e o ano, num banco sem plano nenhum.
    Db *empty = test_open_memory(arena);
    if (empty != nullptr) {
        CHECK(db_load_crono(empty, arena, S8("2026-12-29"), 5, &crono, &error));
        CHECK_EQ_INT(crono.day_count, 5);
        if (crono.day_count == 5) {
            CHECK_STR8(crono.days[3].date, S8("2027-01-01"));
        }
        CHECK(!crono.has_plan);
        CHECK(!db_load_crono(empty, arena, S8("2026-02-30"), 7, &crono, &error));
        CHECK_STR8(error, S8("erro ao ler o cronograma do banco: \"2026-02-30\" não é uma data "
                             "(AAAA-MM-DD)"));
        db_close(empty);
    }
    db_close(db);
    arena_destroy(arena);
}

// ---- Visões dos agentes ----------------------------------------------------------------------

// As visões em 19/11, depois do replanejamento, com os números da prova em Python.
TEST(test_views)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, test_replano, "2026-11-19 22:15:00", &stats));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM v_virada"), S8("00:00|-00:00|2026-11-19"));
    // Sem estudo na semana: o cronômetro antigo (as sessões de foco do roteiro) não conta mais. O
    // bloco de teoria concluído de Contratação direta a dá como estudada (migração 64): 22.
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM v_ritmo"),
               S8(C "|2027-01-31|0|2026-11-19|73|164|22|142|1.95|1.36|0.0|9|6|2026-11-22|"
                    "2026-11-23|70"));
    // O tempo de estudo da semana (migração 24): os 7 dias de estudo antes de hoje. Uma apostila de
    // 1 h estudada anteontem conta; uma de 30 min estudada hoje, não.
    Str8 error = {};
    Str8 keys[2] = {};
    const i32 seconds[2] = {3600, 1800};
    const char *studied[2] = {"2026-11-17 10:00:00", "2026-11-19 10:00:00"};
    for (u32 i = 0; i < 2; i++) {
        Db_MaterialInput in = {.item = S8(C "/lingua-portuguesa"),
                               .type = S8("pdf"),
                               .title = S8("Apostila"),
                               .link = S8("https://exemplo.com/apostila.pdf"),
                               .seconds = seconds[i]};
        CHECK(db_save_material(db, arena, (Str8) {}, (Str8) {}, &in, S8("2026-11-16 09:00:00"),
                               &keys[i], &error));
        CHECK(db_set_material_studied(db, arena, keys[i], true, str8_cstr(studied[i]), &error));
    }
    CHECK_STR8(test_rows(db, arena, "SELECT horas_estudo_7d FROM v_ritmo"), S8("1.0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT nome, pct_peso, topicos, marcados, faltam, blocos_ate_ontem, "
                         "blocos_feitos, blocos_atrasados, blocos_planejados, "
                         "minutos_previstos_ate_ontem, minutos_foco, pct_tempo, questoes_feitas, "
                         "ultimo_concluido, proximo FROM v_andamento_materia ORDER BY ordem"),
               S8("Língua Portuguesa|30.0|31|8|23|3|3|0|2|170|158|30.7|0|2026-11-18|2026-11-19\n"
                  "Conhecimentos Gerais|12.5|45|1|44|1|0|0|2|45|0|0.0|0||2026-11-19\n"
                  "Raciocínio Lógico|12.5|12|4|8|2|1|0|1|90|40|7.8|0|2026-11-16|2026-11-20\n"
                  "Conhecimentos Específicos|45.0|76|9|67|3|3|0|2|240|317|61.6|0|2026-11-19|"
                  "2026-11-20"));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM v_andamento_semana ORDER BY inicio"),
               S8("2026-11-02|2026-11-08|0|0|0|175|0|0|5\n"
                  "2026-11-09|2026-11-15|0|0|0|585|0|0|9\n"
                  "2026-11-16|2026-11-22|20|7|1255|565|0|0|8"));
    CHECK_STR8(
        test_rows(db, arena, "SELECT * FROM v_dia ORDER BY data"),
        S8("2026-11-16|seg||semana-2026-11-16|claude|3|3|195|6|6|0|0|197|209|1|1|15|3|195\n"
           "2026-11-17|ter||semana-2026-11-16|claude|3|2|170|7|5|0|0|125|125|1|0|15|3|170\n"
           "2026-11-18|qua||semana-2026-11-16|claude|3|1|180|5|2|0|0|128|146|1|1|20|3|180\n"
           "2026-11-19|qui|Reta final da licitação|semana-2026-11-16|claude|3|1|165|7|4|0|0|65|"
           "85|1|0|15|3|165\n"
           "2026-11-20|sex||replanejamento-2026-11-19|codex|3|0|170|5|0|0|0|0|0|2|0|45|3|170\n"
           "2026-11-21|sáb|Simulado|semana-2026-11-16|claude|2|0|240|5|0|0|0|0|0|0|0|0|2|240\n"
           "2026-11-22|dom|Dia leve|replanejamento-2026-11-19|codex|3|0|135|6|0|0|0|0|0|0|0|0|3|"
           "135"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT ligado, materia_nome, tipo, blocos, sessoes, minutos_foco, "
                         "previsto_concluidos, real_concluidos FROM v_tempo "
                         "ORDER BY ligado DESC, materia_nome, tipo"),
               S8("1|Conhecimentos Específicos|leitura|1|1|70||\n"
                  "1|Conhecimentos Específicos|teoria|3|5|247|240|247\n"
                  "1|Língua Portuguesa|teoria|3|3|158|170|158\n"
                  "1|Raciocínio Lógico|questoes|1|1|40|45|40\n"
                  "0|||0|10|810||"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT data, bloco, situacao, destino, dias FROM v_atrasado "
                         "ORDER BY data, bloco"),
               S8("2026-11-17|cg-concordia|replanejado|2026-11-22/cg-concordia|2\n"
                  "2026-11-18|ce-lc-90|replanejado|2026-11-20/ce-lc-90-fim|1\n"
                  "2026-11-18|rl-regra-de-tres|replanejado|2026-11-20/rl-regra-de-tres|1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT data, bloco, situacao FROM v_bloco WHERE data < '2026-11-19' "
                         "AND situacao NOT IN ('concluido', 'replanejado') ORDER BY data, bloco"),
               S8("2026-11-17|rev-concordancia|nao_feito"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT materia_nome, count(*) FROM v_nunca_planejado GROUP BY materia "
                         "ORDER BY min(pos)"),
               S8("Língua Portuguesa|26\nConhecimentos Gerais|42\nRaciocínio Lógico|10\n"
                  "Conhecimentos Específicos|65"));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM v_falta_estudar"), S8("142"));
    CHECK_STR8(
        test_rows(
            db, arena,
            "SELECT substr(chave, 47), blocos, blocos_feitos, estudos, revisoes, baterias, "
            "segundos_foco, atrasos, primeiro_estudo, ultima_revisao, ultimo_contato, "
            "proximo, dias_sem_contato FROM v_topico WHERE chave LIKE '%licitacao/principios' "
            "OR chave LIKE '%organizacao-administrativa' OR chave LIKE "
            "'%lingua-portuguesa/concordancia-regencia-crase/crase' "
            "ORDER BY pos"),
        S8("lingua-portuguesa/concordancia-regencia-crase/crase|1|0|0|0|0|0|0||||2026-11-19|\n"
           "conhecimentos-especificos/administracao-publica/organizacao-administrativa|1|1|0|1|0|"
           "0|0|2026-11-09|2026-11-16|2026-11-16||3\n"
           "conhecimentos-especificos/licitacoes-contratos/licitacao/principios|2|1|1|0|0|6120|0|"
           "2026-11-16||2026-11-16|2026-11-22|3"));
    CHECK_STR8(test_counts(db, arena), S8("2|7|26|42|33|3|0|2|9|19|20"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

// ---- Progresso ---------------------------------------------------------------------------------

// Gravar o contador de um objetivo refaz o andamento do bloco uma vez: o gatilho de UPDATE punha o
// mesmo bloco duas vezes na fila (o de antes e o de depois), e cada entrada é refeita na hora
// (migração 51). Um gatilho temporário conta as entradas.
TEST(test_progress_once)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_task(db, arena, "2026-11-20", "ce-contratos", "questoes", 5, "2026-11-19 16:00:00");
    CHECK(sqlite3_exec(db->conn,
                       "CREATE TEMP TABLE fila_conta (n INTEGER); "
                       "CREATE TEMP TRIGGER fila_conta_entra AFTER INSERT ON main.crono_bloco_sujo "
                       "BEGIN INSERT INTO fila_conta VALUES (1); END;",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    test_task(db, arena, "2026-11-20", "ce-contratos", "questoes", 6, "2026-11-19 16:05:00");
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM fila_conta"), S8("1"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT quantidade FROM crono_tarefa_feito WHERE bloco = 'ce-contratos' "
                         "AND tarefa = 'questoes'"),
               S8("6"));
    db_close(db);
    arena_destroy(arena);
}

TEST(test_progress_api)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 d = S8("2026-11-19");
    CHECK(!db_set_crono_task(db, arena, d, S8("lp-crase"), S8("x"), 1, S8("2026-11-19 20:50:00"),
                             &error));
    CHECK_STR8(error, S8("erro ao gravar a tarefa: a tarefa \"x\" do bloco \"2026-11-19/lp-crase\" "
                         "não está no plano"));
    CHECK(!db_set_crono_task(db, arena, d, S8("lp-crase"), S8("teoria"), 2,
                             S8("2026-11-19 20:50:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a tarefa: a tarefa \"teoria\" é uma caixa de marcar (0 ou "
                         "1, não 2)"));
    CHECK(!db_set_crono_task(db, arena, d, S8("lp-crase"), S8("questoes"), 10000,
                             S8("2026-11-19 20:50:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a tarefa: quantidade 10000 fora da faixa (0 a 9999)"));
    CHECK(!db_set_crono_task(db, arena, d, S8("lp-crase"), S8("questoes"), -1,
                             S8("2026-11-19 20:50:00"), &error));
    CHECK(!db_set_crono_task(db, arena, d, S8("lp-crase"), S8("questoes"), 9, S8("19/11 20:50"),
                             &error));
    CHECK_STR8(error, S8("erro ao gravar a tarefa: \"19/11 20:50\" não é uma data e hora "
                         "(AAAA-MM-DD HH:MM:SS)"));
    const char *crase = "SELECT tarefa, quantidade, atualizado_em FROM crono_tarefa_feito "
                        "WHERE data = '2026-11-19' AND bloco = 'lp-crase' ORDER BY tarefa";
    CHECK_STR8(test_rows(db, arena, crase), S8("questoes|8|2026-11-19 20:42:00\n"
                                               "teoria|1|2026-11-19 20:35:00"));
    // Passar da meta vale; o desfazer grava o valor e o instante antigos.
    test_task(db, arena, "2026-11-19", "lp-crase", "questoes", 25, "2026-11-19 21:10:00");
    test_task(db, arena, "2026-11-19", "lp-crase", "questoes", 8, "2026-11-19 20:42:00");
    // 0 apaga (o instante é ignorado).
    CHECK(db_set_crono_task(db, arena, d, S8("lp-crase"), S8("teoria"), 0, (Str8) {}, &error));
    CHECK_STR8(test_rows(db, arena, crase), S8("questoes|8|2026-11-19 20:42:00"));
    test_task(db, arena, "2026-11-19", "lp-crase", "teoria", 1, "2026-11-19 20:35:00");

    // Concluir e reabrir; o desfazer de uma reabertura volta o instante antigo.
    CHECK(!db_set_crono_block_done(db, arena, d, S8("lp-crasee"), true, S8("2026-11-19 21:00:00"),
                                   (Str8) {}, &error));
    CHECK_STR8(error, S8("erro ao concluir o bloco: o bloco \"2026-11-19/lp-crasee\" não está no "
                         "plano"));
    CHECK(!db_set_crono_block_done(db, arena, d, S8("lp-crase"), true, S8("amanhã"), (Str8) {},
                                   &error));
    CHECK_CONTAINS(error, "\"amanhã\" não é uma data e hora");
    CHECK(!db_set_crono_block_done(db, arena, d, S8("x"), false, (Str8) {}, (Str8) {}, &error));
    CHECK_STR8(error, S8("erro ao reabrir o bloco: o bloco \"2026-11-19/x\" não está no plano"));
    // Um bloco com objetivos conclui por eles (migração 50): o agente não o conclui nem reabre, e
    // desmarcar um objetivo o reabre.
    CHECK(!db_set_crono_block_done(db, arena, d, S8("ce-contratacao-direta"), false, (Str8) {},
                                   (Str8) {}, &error));
    CHECK_CONTAINS(error, "conclui sozinho quando todos terminam");
    CHECK_CONTAINS(error, "o objetivo feito");
    test_task(db, arena, "2026-11-19", "ce-contratacao-direta", "tabela", 0, "");
    CHECK_STR8(
        test_rows(db, arena, "SELECT count(*) FROM crono_bloco_feito WHERE data = '2026-11-19'"),
        S8("0"));
    test_task(db, arena, "2026-11-19", "ce-contratacao-direta", "tabela", 1, "2026-11-19 19:46:00");
    // Uma atividade adicional se conclui (o cartão é a caixa de marcar).
    test_done(db, arena, "2026-11-19", "rev-regencia", "2026-11-19 21:30:00");
    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, d, 1, &crono, &error));
    if (crono.day_count == 1 && crono.days[0].block_count == 4) {
        CHECK_STR8(crono.days[0].blocks[0].done_at, S8("2026-11-19 20:12:00"));
        CHECK_STR8(crono.days[0].blocks[3].done_at, S8("2026-11-19 21:30:00"));
        CHECK_STR8(crono.days[0].blocks[1].tasks[0].updated_at, S8("2026-11-19 20:35:00"));
    }
    db_close(db);
    arena_destroy(arena);
}

// O pedido sob medida do objetivo do agente (migração 57): o pedido e o nome do botão vão no plano,
// no dia como arquivo e na leitura do app; o objetivo sem eles fica genérico; mudar só o pedido
// muda o dia (não é "igual"), também com o objetivo concluído; e só o objetivo do agente os leva,
// nos tamanhos e sem as pontas.
TEST(test_objective_request)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *block =
        "json('{\"chave\": \"semana\", \"tipo\": \"outro\", \"titulo\": \"Fechamento da semana\", "
        "\"minutos\": 30, \"tarefas\": [{\"chave\": \"duvidas\", \"texto\": \"Tirar as dúvidas "
        "da semana\", \"conclui\": \"agente\"}, {\"chave\": \"analise\", \"texto\": \"Analisar a "
        "semana com você\", \"descricao\": \"O que melhorou e o que preocupa.\", \"conclui\": "
        "\"agente\", \"acao\": \"Pedir a análise da semana\", \"pedido\": \"Analise a semana: "
        "desempenho --por materia.\\nCombine um ajuste com o dono.\"}]}')";
    Str8 days = str8_fmt(arena,
                         "json_array(json_set(json_extract(?1, '$.dias[3]'), "
                         "'$.blocos[#]', %s))",
                         block);
    Str8 plan = test_file(arena, "plano-pedido", "claude", "2026-11-19 15:30:00",
                          str8_to_cstr(arena, days), nullptr);
    CHECK(test_import(db, arena, plan, "2026-11-19 16:00:00", nullptr));
    // No dia como arquivo: o genérico sem os dois; o sob medida com eles (a quebra de linha fica).
    CHECK_STR8(test_rows(db, arena,
                         "SELECT json_type(json, '$.blocos[4].tarefas[0].pedido'), "
                         "json_type(json, '$.blocos[4].tarefas[0].acao'), "
                         "json ->> '$.blocos[4].tarefas[1].acao', "
                         "instr(json ->> '$.blocos[4].tarefas[1].pedido', char(10)) > 0 "
                         "FROM v_crono_dia_json WHERE data = '2026-11-19'"),
               S8("||Pedir a análise da semana|1"));
    // Na leitura do app.
    Str8 error = {};
    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-19"), 1, &crono, &error));
    if (crono.day_count == 1 && crono.days[0].block_count == 5 &&
        crono.days[0].blocks[4].task_count == 2) {
        const Db_CronoTask *tasks = crono.days[0].blocks[4].tasks;
        CHECK(tasks[0].agent && tasks[0].request.len == 0 && tasks[0].action.len == 0);
        CHECK_STR8(tasks[1].action, S8("Pedir a análise da semana"));
        CHECK_STR8(
            tasks[1].request,
            S8("Analise a semana: desempenho --por materia.\nCombine um ajuste com o dono."));
    }
    // O mesmo arquivo: igual. Só o pedido mudado: o dia muda; e o pedido de um objetivo já
    // concluído também (ele não mede nada).
    Db_CronoImportStats stats = {};
    Str8 again =
        test_edit(arena, plan, "json_set(?1, '$.plano.escrito_em', '2026-11-19 16:05:00')");
    CHECK(test_import(db, arena, again, "2026-11-19 16:06:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 1 0 0"));
    db_set_actor(db, DB_ACTOR_AGENTE);
    const char *done =
        "{\"formato\": \"concurseiro-conclusoes\", \"versao\": 1, \"autor\": \"claude\", "
        "\"conclusoes\": [{\"data\": \"2026-11-19\", \"bloco\": \"semana\", \"tarefa\": "
        "\"analise\", \"concluida\": true, \"em\": \"2026-11-19 16:30:00\", \"nota\": "
        "\"Combinamos mais questões de raciocínio.\"}]}";
    Db_ConclusionImportStats concluded = {};
    CHECK(db_import_conclusoes(db, arena, str8_cstr(done), S8("2026-11-19 16:40:00"), &concluded,
                               &error));
    db_set_actor(db, DB_ACTOR_DONO);
    Str8 changed = test_edit(arena, again,
                             "json_set(?1, '$.plano.escrito_em', '2026-11-19 16:45:00', "
                             "'$.dias[0].blocos[4].tarefas[1].pedido', 'Outra análise.')");
    CHECK(test_import(db, arena, changed, "2026-11-19 16:50:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT pedido FROM crono_tarefa WHERE data = '2026-11-19' AND "
                         "bloco = 'semana' AND chave = 'analise'"),
               S8("Outra análise."));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FROM crono_tarefa_feito WHERE data = '2026-11-19' AND "
                         "bloco = 'semana' AND tarefa = 'analise'"),
               S8("1"));
    // As recusas: o pedido e o botão só no objetivo do agente, nos tamanhos e sem as pontas.
    Str8 long_request =
        test_sql_text(arena, "SELECT substr(replace(hex(zeroblob(1001)), '0', 'x'), 1, 2001)",
                      (Str8) {}, (Str8) {});
    struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"json_remove(?1, '$.dias[0].blocos[4].tarefas[1].conclui')",
         "dias[0].blocos[4].tarefas[1].acao: só um objetivo que o agente conclui (\"conclui\": "
         "\"agente\") leva acao"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[1].conclui', 'dono', "
         "'$.dias[0].blocos[4].tarefas[1].acao', NULL)",
         "dias[0].blocos[4].tarefas[1].pedido: só um objetivo que o agente conclui (\"conclui\": "
         "\"agente\") leva pedido"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[1].acao', 'Pedir a análise da semana inteira "
         "agora')",
         "dias[0].blocos[4].tarefas[1].acao: o texto tem 39 caracteres (máximo 32)"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[1].acao', 'Pedir' || char(10) || 'agora')",
         "dias[0].blocos[4].tarefas[1].acao: o texto tem caractere de controle (quebra de linha, "
         "tabulação...)"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[1].pedido', char(10) || 'Analise.')",
         "dias[0].blocos[4].tarefas[1].pedido: o texto tem espaço ou quebra de linha sobrando no "
         "início ou no fim"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[1].pedido', ?2)",
         "dias[0].blocos[4].tarefas[1].pedido: o texto tem 2001 caracteres (máximo 2000)"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 file =
            test_sql_text(arena, str8_to_cstr(arena, str8_fmt(arena, "SELECT %s", cases[i].edit)),
                          plan, long_request);
        file = test_edit(arena, file, "json_set(?1, '$.plano.escrito_em', '2026-11-19 16:55:00')");
        CHECK_STR8(test_refused(db, arena, file, "2026-11-19 17:00:00"),
                   str8_cstr(cases[i].expected));
    }
    db_close(db);
    arena_destroy(arena);
}

// Os objetivos do bloco (migração 15): o desenho e quem conclui vão no plano (e no histórico do
// dia); o dono não marca o objetivo do agente; o agente conclui e reabre o dele com um arquivo
// "concurseiro-conclusoes", nunca o do dono; um objetivo concluído continua do mesmo jeito.
TEST(test_objectives_and_conclusions)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    const char *block =
        "json('{\"chave\": \"conversa\", \"tipo\": \"outro\", \"titulo\": \"Conversa sobre a "
        "evolução\", \"minutos\": 20, \"tarefas\": [{\"chave\": \"ler\", \"texto\": \"Ler o "
        "relatório da Evolução\", \"descricao\": \"As observações do agente, no fim da aba.\", "
        "\"icone\": \"chart-line\", \"cor\": \"azul\"}, {\"chave\": \"discutir\", \"texto\": "
        "\"Discutir a análise com o agente\", \"conclui\": \"agente\", \"icone\": \"comments\", "
        "\"cor\": \"violeta\"}]}')";
    Str8 days = str8_fmt(arena,
                         "json_array(json_set(json_extract(?1, '$.dias[3]'), "
                         "'$.blocos[#]', %s))",
                         block);
    Str8 plan = test_file(arena, "plano-objetivos", "claude", "2026-11-19 15:30:00",
                          str8_to_cstr(arena, days), nullptr);
    CHECK(test_import(db, arena, plan, "2026-11-19 16:00:00", nullptr));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT json ->> '$.blocos[4].tarefas[0].cor', "
                         "json ->> '$.blocos[4].tarefas[0].conclui', "
                         "json ->> '$.blocos[4].tarefas[1].conclui' "
                         "FROM v_crono_dia_json WHERE data = '2026-11-19'"),
               S8("azul||agente"));
    Str8 error = {};
    Str8 d = S8("2026-11-19");
    // O dono marca o dele; o do agente, não.
    CHECK(!db_set_crono_task(db, arena, d, S8("conversa"), S8("discutir"), 1,
                             S8("2026-11-19 16:10:00"), &error));
    CHECK_STR8(error, S8("erro ao gravar a tarefa: a tarefa \"discutir\" é do agente: só ele a "
                         "conclui (concurseiro-conclusoes)"));
    i64 journal = test_journal_last(db, arena);
    CHECK(db_set_crono_task(db, arena, d, S8("conversa"), S8("ler"), 1, S8("2026-11-19 16:10:00"),
                            &error));
    // Os objetivos contam na conclusão (migração 50): com o do dono feito, falta só o do agente, e
    // o bloco espera por ele.
    const char *progress = "SELECT itens, feitos, aguardando, agente FROM crono_bloco_andamento "
                           "WHERE data = '2026-11-19' AND bloco = 'conversa'";
    const char *concluded = "SELECT concluido_em, por FROM crono_bloco_feito "
                            "WHERE data = '2026-11-19' AND bloco = 'conversa'";
    CHECK_STR8(test_rows(db, arena, progress), S8("2|1|0|1"));
    CHECK_STR8(test_rows(db, arena, concluded), S8(""));
    // O agente conclui o dele, com a nota; o mesmo arquivo de novo não muda nada.
    db_set_actor(db, DB_ACTOR_AGENTE);
    const char *done =
        "{\"formato\": \"concurseiro-conclusoes\", \"versao\": 1, \"autor\": \"claude\", "
        "\"conclusoes\": [{\"data\": \"2026-11-19\", \"bloco\": \"conversa\", \"tarefa\": "
        "\"discutir\", \"concluida\": true, \"em\": \"2026-11-19 16:30:00\", \"nota\": "
        "\"Discutimos o ritmo das revisões.\"}]}";
    Db_ConclusionImportStats stats = {};
    CHECK(db_import_conclusoes(db, arena, str8_cstr(done), S8("2026-11-19 16:40:00"), &stats,
                               &error));
    CHECK(stats.done_count == 1 && stats.reopened_count == 0 && stats.same_count == 0);
    CHECK_STR8(test_report_outcome(db, "objetivo", "2026-11-19/conversa/discutir"),
               S8("concluido"));
    CHECK_STR8(stats.author, S8("claude"));
    CHECK(db_import_conclusoes(db, arena, str8_cstr(done), S8("2026-11-19 16:41:00"), &stats,
                               &error));
    CHECK(stats.done_count == 0 && stats.same_count == 1);
    // Com os dois feitos, o bloco conclui sozinho, no instante do último.
    CHECK_STR8(test_rows(db, arena, progress), S8("2|2|0|0"));
    CHECK_STR8(test_rows(db, arena, concluded), S8("2026-11-19 16:30:00|auto"));
    // No diário: a caixa do dono pelo gatilho; a conclusão do agente pelo relatório, uma vez.
    db_set_actor(db, DB_ACTOR_DONO);
    CHECK_STR8(test_journal_since(db, arena, journal),
               S8("dono|cronograma|2026-11-19/conversa/ler|marcou\n"
                  "agente|cronograma|2026-11-19/conversa/discutir|concluiu"));
    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, d, 1, &crono, &error));
    if (crono.day_count == 1 && crono.days[0].block_count == 5) {
        const Db_CronoBlock *b = &crono.days[0].blocks[4];
        CHECK(b->task_count == 2);
        if (b->task_count == 2) {
            CHECK(!b->tasks[0].agent && b->tasks[0].amount == 1 && !b->tasks[0].by_agent);
            CHECK_STR8(b->tasks[0].description, S8("As observações do agente, no fim da aba."));
            CHECK_STR8(b->tasks[0].icon, S8("chart-line"));
            CHECK_STR8(b->tasks[0].color, S8("azul"));
            CHECK(b->tasks[1].agent && b->tasks[1].by_agent && b->tasks[1].amount == 1);
            CHECK_STR8(b->tasks[1].agent_note, S8("Discutimos o ritmo das revisões."));
            CHECK_STR8(b->tasks[1].updated_at, S8("2026-11-19 16:30:00"));
        }
    }
    // Concluído, o objetivo continua sendo do agente.
    Str8 owner =
        test_edit(arena, plan, "json_remove(?1, '$.dias[0].blocos[4].tarefas[1].conclui')");
    owner = test_edit(arena, owner, "json_set(?1, '$.plano.escrito_em', '2026-11-19 16:45:00')");
    CHECK_STR8(test_refused(db, arena, owner, "2026-11-19 16:50:00"),
               S8("dias[0].blocos[4].tarefas[1]: a tarefa \"discutir\" tem progresso e continua "
                  "medindo o mesmo (concluída pelo agente); para medir outra coisa, use outra "
                  "chave"));
    // As recusas do arquivo de conclusões (nada muda).
    struct {
        const char *edit;
        const char *expected;
    } cases[] = {
        {"json_set(?1, '$.conclusoes[0].tarefa', 'ler')",
         "conclusoes[0]: o objetivo \"ler\" é do dono (ele marca na tela); o agente conclui só os "
         "objetivos com \"conclui\": \"agente\""},
        {"json_set(?1, '$.conclusoes[0].bloco', 'lp-crasee')",
         "conclusoes[0]: o objetivo \"discutir\" do bloco \"2026-11-19/lp-crasee\" não está no "
         "plano (v_crono_dia_json mostra os objetivos de cada dia)"},
        {"json_set(?1, '$.conclusoes[0].em', '2026-11-19 18:00:00')",
         "conclusoes[0].em: \"2026-11-19 18:00:00\" vem depois da importação (2026-11-19 "
         "17:00:00): a conclusão é do que já aconteceu"},
        {"json_set(?1, '$.conclusoes[0].concluida', json('false'))",
         "conclusoes[0].em: reabrir (concluida false) não leva em"},
        {"json_remove(?1, '$.conclusoes[0].em')",
         "conclusoes[0].em: campo obrigatório quando concluida é true"},
        {"json_set(?1, '$.autor', 'dono')", "autor: \"dono\" não é um agente (use claude, codex ou "
                                            "gemini: o dono marca os objetivos dele na "
                                            "tela)"},
        {"json_set(?1, '$.conclusoes[1]', json_extract(?1, '$.conclusoes[0]'))",
         "conclusoes[1]: repete o objetivo \"2026-11-19/conversa/discutir\" de conclusoes[0]"},
        // O aviso (migração 58): markdown até 1000, sem controle além da quebra e da tabulação.
        {"json_set(?1, '$.conclusoes[0].nota', printf('%.1001c', 'a'))",
         "conclusoes[0].nota: o texto tem 1001 caracteres (máximo 1000)"},
        {"json_set(?1, '$.conclusoes[0].nota', 'a' || char(7) || 'b')",
         "conclusoes[0].nota: o texto tem caractere de controle (só a quebra de linha e a "
         "tabulação são aceitas)"},
        {"json_set(?1, '$.conclusoes[0].nota', 'Feito.' || char(10))",
         "conclusoes[0].nota: o texto tem espaço ou quebra de linha sobrando no início ou no fim"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 file = test_edit(arena, str8_cstr(done), cases[i].edit);
        CHECK(!db_import_conclusoes(db, arena, file, S8("2026-11-19 17:00:00"), &stats, &error));
        CHECK_STR8(error, str8_cstr(cases[i].expected));
        test_report_refused(db, error);
    }
    // O aviso em markdown, com as quebras de linha, até 1000 caracteres (migração 58).
    Str8 notice = test_edit(arena, str8_cstr(done),
                            "json_set(?1, '$.conclusoes[0].nota', 'Analisamos a semana.' || "
                            "char(10, 10) || '- **Crase**: 6 erros' || char(10) || '- ' || "
                            "printf('%.955c', 'a'))");
    CHECK(db_import_conclusoes(db, arena, notice, S8("2026-11-19 17:00:00"), &stats, &error));
    CHECK_STR8(test_rows(db, arena,
                         "SELECT length(nota), instr(nota, char(10)) FROM crono_tarefa_feito "
                         "WHERE bloco = 'conversa' AND tarefa = 'discutir'"),
               S8("1000|21"));
    // Reabrir apaga a conclusão.
    Str8 reopen = test_edit(arena, str8_cstr(done),
                            "json_set(json_remove(json_remove(?1, '$.conclusoes[0].em'), "
                            "'$.conclusoes[0].nota'), '$.conclusoes[0].concluida', json('false'))");
    CHECK(db_import_conclusoes(db, arena, reopen, S8("2026-11-19 17:00:00"), &stats, &error));
    CHECK(stats.reopened_count == 1);
    CHECK_STR8(test_report_outcome(db, "objetivo", "2026-11-19/conversa/discutir"), S8("reaberto"));
    CHECK_STR8(test_rows(db, arena, progress), S8("2|1|0|1"));
    CHECK_STR8(test_rows(db, arena, concluded), S8(""));
    CHECK_STR8(
        test_rows(db, arena, "SELECT count(*) FROM crono_tarefa_feito WHERE bloco = 'conversa'"),
        S8("1"));
    // O desenho no plano: as recusas dos campos novos.
    struct {
        const char *edit;
        const char *expected;
    } shape[] = {
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[0].cor', 'rosa')",
         "dias[0].blocos[4].tarefas[0].cor: \"rosa\" não é uma cor (use verde, azul, violeta, "
         "ambar, laranja, ciano, vermelho ou neutro)"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[0].conclui', 'ambos')",
         "dias[0].blocos[4].tarefas[0].conclui: \"ambos\" não é quem conclui (use dono ou agente)"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[1].meta', 2, "
         "'$.dias[0].blocos[4].tarefas[1].unidade', 'questoes')",
         "dias[0].blocos[4].tarefas[1].meta: um objetivo que o agente conclui não leva meta (ele "
         "só marca concluído)"},
        {"json_set(?1, '$.dias[0].blocos[4].tarefas[0].icone', 'Gráfico')",
         "dias[0].blocos[4].tarefas[0].icone: \"Gráfico\" não é um nome de ícone (use o nome do "
         "índice: a-z, 0-9 e hífen, até 64 caracteres)"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(shape); i++) {
        CHECK_STR8(
            test_refused(db, arena, test_edit(arena, plan, shape[i].edit), "2026-11-19 17:00:00"),
            str8_cstr(shape[i].expected));
    }
    db_close(db);
    arena_destroy(arena);
}

// Sessões de foco ligadas a blocos: o tempo real do bloco, um bloco de outro dia, a adicional sem
// foco e as recusas (nada é gravado).
TEST(test_focus_blocks)
{
    Arena *arena = arena_create(0);
    Db *db = test_week(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    Str8 error = {};
    Str8 start = S8("2026-11-19 21:00:00");
    Str8 end = S8("2026-11-19 21:20:00");
    Str8 sessions = test_rows(db, arena, "SELECT count(*) FROM sessao_foco");
    CHECK(!db_add_focus_session(db, arena, start, end, 1200, S8("2026-11-19"), S8("rev-regencia"),
                                nullptr, &error));
    CHECK_STR8(error, S8("erro ao gravar a sessão de foco: o bloco \"2026-11-19/rev-regencia\" é "
                         "uma atividade adicional, que não recebe foco"));
    CHECK(!db_add_focus_session(db, arena, start, end, 1200, S8("2026-11-19"), S8("lp-crasee"),
                                nullptr, &error));
    CHECK_STR8(error, S8("erro ao gravar a sessão de foco: o bloco \"2026-11-19/lp-crasee\" não "
                         "está no plano"));
    CHECK(!db_add_focus_session(db, arena, start, end, 1200, (Str8) {}, S8("lp-crase"), nullptr,
                                &error));
    CHECK_STR8(error, S8("erro ao gravar a sessão de foco: o bloco precisa da data e da chave (ou "
                         "de nenhuma das duas)"));
    CHECK(!db_add_focus_session(db, arena, start, end, 1200, S8("2026-11-19"), (Str8) {}, nullptr,
                                &error));
    CHECK(!db_add_focus_session(db, arena, start, end, 1200, S8("2026-11-20"), S8("lp-crase"),
                                nullptr, &error));
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM sessao_foco"), sessions);

    // A crase em foco das 20:20 às 20:42 e, depois, o bloco atrasado de quarta feito hoje.
    test_session(db, arena, "2026-11-19 20:20:00", 22, "2026-11-19", "lp-crase");
    test_session(db, arena, "2026-11-19 21:00:00", 20, "2026-11-18", "rl-regra-de-tres");
    Db_Crono crono = {};
    CHECK(db_load_crono(db, arena, S8("2026-11-18"), 2, &crono, &error));
    if (crono.day_count == 2 && crono.days[0].block_count == 4 && crono.days[1].block_count == 4) {
        // O histórico do foco não é o tempo de estudo do bloco (v_bloco_tempo).
        CHECK_EQ_INT(crono.days[0].blocks[2].study_seconds, 0);
        CHECK_EQ_INT(crono.days[1].blocks[1].study_seconds, 0);
    }
    CHECK_STR8(test_rows(db, arena, "SELECT minutos_foco_dia FROM v_dia WHERE data = '2026-11-19'"),
               S8("127")); // o dia conta as duas (85 + 22 + 20 min)
    CHECK_STR8(test_rows(db, arena,
                         "SELECT sessoes, segundos_foco, situacao FROM v_bloco "
                         "WHERE data = '2026-11-18' AND bloco = 'rl-regra-de-tres'"),
               S8("1|1200|atrasado"));
    // Um bloco com foco ligado tem progresso: não sai do dia (nem o de amanhã, adiantado).
    test_session(db, arena, "2026-11-19 21:30:00", 10, "2026-11-20", "rl-sequencias");
    CHECK_CONTAINS(test_refused(db, arena,
                                test_file(arena, "teste", "claude", "2026-11-19 21:50:00",
                                          "json_array(json_remove(json_extract(?1, '$.dias[4]'), "
                                          "'$.blocos[2]'))",
                                          nullptr),
                                "2026-11-19 22:00:00"),
                   "dias[0].blocos: o bloco \"rl-sequencias\" tem progresso");
    db_close(db);
    arena_destroy(arena);
}

// ---- Dia de estudo --------------------------------------------------------------------------

// A virada do dia de estudo (dia_vira_as, padrão 04:00) vale na regra de dia passado da
// importação, no dia de uma sessão e no "hoje" das visões.
TEST(test_rollover)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    CHECK(test_import(db, arena, test_semana, "2026-11-15 20:41:00", nullptr));
    // A virada às 04:00 (a de quem estuda de madrugada; o padrão, desde a migração 37, é a
    // meia-noite).
    Str8 error = {};
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("04:00"), &error));
    // Quinta com 5 minutos a mais na crase, mudada à 01:30 de sexta: ainda é quinta.
    const char *thursday = "json_array(json_set(json_extract(?1, '$.dias[3]'), "
                           "'$.blocos[1].minutos', 55))";
    Str8 file = test_file(arena, "virada", "dono", "2026-11-20 01:20:00", thursday, nullptr);
    Db_CronoImportStats stats = {};
    Db *copy = test_copy(db, arena);
    if (copy != nullptr) {
        CHECK(test_import(copy, arena, file, "2026-11-20 01:30:00", &stats));
        CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
        db_close(copy);
    }
    // Às 04:00 a quinta passou.
    CHECK_CONTAINS(test_refused(db, arena, file, "2026-11-20 04:00:00"),
                   "dias[0]: o dia 2026-11-19 já passou");
    // Com a virada à meia-noite, à 01:30 de sexta a quinta já passou.
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("00:00"), &error));
    CHECK_CONTAINS(test_refused(db, arena, file, "2026-11-20 01:30:00"),
                   "dias[0]: o dia 2026-11-19 já passou");
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("04:00"), &error));

    // A sessão da 00:30 de sexta é de quinta: no tempo do dia e em v_dia.
    test_session(db, arena, "2026-11-20 00:30:00", 30, nullptr, nullptr);
    test_session(db, arena, "2026-11-20 04:10:00", 15, nullptr, nullptr);
    CHECK_STR8(test_rows(db, arena,
                         "SELECT data, minutos_foco_dia FROM v_dia "
                         "WHERE data IN ('2026-11-19', '2026-11-20') ORDER BY data"),
               S8("2026-11-19|30\n2026-11-20|15"));

    // O "hoje" das visões: 02:00 de sexta no relógio local ainda é quinta; com a virada à
    // meia-noite, já é sexta. O fuso da máquina sai do próprio SQLite.
    test_clock_set(db, arena, "2026-11-19 15:00:00", "2026-11-19");
    Str8 offset =
        test_rows(db, arena, "SELECT unixepoch(datetime('now', 'localtime')) - unixepoch('now')");
    i64 offset_seconds = 0;
    CHECK(str8_to_i64(offset, &offset_seconds));
    Str8 utc =
        test_sql_text(arena, "SELECT datetime('2026-11-20 02:00:00', ?1)",
                      str8_fmt(arena, "%+lld seconds", (long long) -offset_seconds), (Str8) {});
    test_clock_set(db, arena, str8_to_cstr(arena, utc), "2026-11-19");
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("00:00"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM v_virada"), S8("00:00|-00:00|2026-11-20"));
    CHECK(db_set_setting(db, arena, S8("dia_vira_as"), S8("05:30"), &error));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM v_virada"), S8("05:30|-05:30|2026-11-19"));
    // Um valor fora do formato (escrito à mão por fora) vale como o padrão: a meia-noite.
    CHECK_STR8(test_rows(db, arena,
                         "UPDATE configuracao SET valor = '25:00' WHERE chave = 'dia_vira_as' "
                         "RETURNING valor"),
               S8("25:00"));
    CHECK_STR8(test_rows(db, arena, "SELECT * FROM v_virada"), S8("00:00|-00:00|2026-11-20"));
    test_clock_set(db, arena, "2026-11-19 15:00:00", "2026-11-19");
    db_close(db);
    arena_destroy(arena);
}

// ---- Outro processo -----------------------------------------------------------------------------

// db_changed_elsewhere vê as escritas de outra conexão (um agente com --importar ou o sqlite3),
// não as da própria.
TEST(test_changed_elsewhere)
{
    Arena *arena = arena_create(0);
    Str8 path = test_temp_path(arena, "outro");
    test_remove_db(arena, path);
    Str8 error = {};
    Db *app = db_open(arena, path, &error);
    Db *agent = db_open(arena, path, &error);
    CHECK(app != nullptr && agent != nullptr);
    if (app != nullptr && agent != nullptr) {
        CHECK(!db_changed_elsewhere(app)); // a primeira chamada
        CHECK(!db_changed_elsewhere(app));
        CHECK(db_import_edital(agent, arena, test_edital, nullptr, &error));
        CHECK(db_changed_elsewhere(app));
        CHECK(!db_changed_elsewhere(app));
        CHECK(db_set_setting(app, arena, S8("tema"), S8("escuro"), &error));
        CHECK(!db_changed_elsewhere(app)); // a própria escrita não conta
        CHECK(db_import_cronograma(agent, arena, test_semana, S8("2026-11-15 20:41:00"), nullptr,
                                   &error));
        CHECK(db_changed_elsewhere(app));
        // Uma importação recusada não grava nada.
        CHECK(!db_import_cronograma(agent, arena, S8("{}"), S8("2026-11-15 20:41:00"), nullptr,
                                    &error));
        CHECK(!db_changed_elsewhere(app));
        // O sqlite3 de um agente, por fora: nas tabelas com gatilho do diário ele não escreve (não
        // tem ator_atual); numa sem gatilho, sim, e o app percebe.
        sqlite3 *raw = nullptr;
        CHECK(sqlite3_open_v2(str8_to_cstr(arena, path), &raw, SQLITE_OPEN_READWRITE, nullptr) ==
              SQLITE_OK);
        CHECK(sqlite3_exec(raw, "INSERT INTO configuracao VALUES ('x', 'y')", nullptr, nullptr,
                           nullptr) != SQLITE_OK);
        CHECK(!db_changed_elsewhere(app));
        CHECK(sqlite3_exec(raw, "INSERT INTO abertura VALUES ('x', 1)", nullptr, nullptr,
                           nullptr) == SQLITE_OK);
        sqlite3_close(raw);
        CHECK(db_changed_elsewhere(app));
    }
    db_close(agent);
    db_close(app);
    test_remove_db(arena, path);
    arena_destroy(arena);
}

// ---- Arquivo grande ----------------------------------------------------------------------------

// 400 dias × 6 blocos × 3 tarefas (cerca de 1 MB): importar, reimportar igual, mudar todos os
// dias (com as versões guardadas) e ler 7 dias no meio. Os tempos saem no relatório do teste.
TEST(test_big_file)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    // ?2: os minutos a mais no segundo bloco de cada dia.
    const char *sql =
        "WITH RECURSIVE n (i) AS (SELECT 0 UNION ALL SELECT i + 1 FROM n WHERE i < 399), "
        "m (j) AS (SELECT 0 UNION ALL SELECT j + 1 FROM m WHERE j < 5) "
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'grande', 'autor', 'claude', 'escrito_em', "
        "iif(?2 = '0', '2026-11-19 23:00:00', '2026-11-19 23:32:00')), 'dias', "
        "json((SELECT json_group_array(json(dia) ORDER BY i) FROM (SELECT i, json_object('data', "
        "date('2027-02-01', '+' || i || ' days'), 'titulo', 'Rodízio', 'blocos', "
        "json((SELECT json_group_array(json(json_set(json_extract(?1, '$.dias[0].blocos[' || (j % "
        "3) "
        "|| ']'), '$.chave', json_extract(?1, '$.dias[0].blocos[' || (j % 3) || '].chave') || '-' "
        "|| j, '$.principal', json(iif(j = 0, 'true', 'false')), '$.minutos', json_extract(?1, "
        "'$.dias[0].blocos[' || (j % 3) || '].minutos') + iif(j = 1, CAST(?2 AS INTEGER), 0))) "
        "ORDER BY j) FROM m))) AS dia FROM n))))";
    Str8 big = test_sql_text(arena, sql, test_semana, S8("0"));
    Str8 changed = test_sql_text(arena, sql, test_semana, S8("6"));
    Db_CronoImportStats stats = {};
    double t0 = test_now_ms();
    CHECK(test_import(db, arena, big, "2026-11-19 23:30:00", &stats));
    double t1 = test_now_ms();
    CHECK_STR8(test_stats(arena, &stats), S8("400 0 0 0 0"));
    CHECK(test_import(db, arena, big, "2026-11-19 23:31:00", &stats));
    double t2 = test_now_ms();
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 400 0 0"));
    CHECK(test_import(db, arena, changed, "2026-11-19 23:33:00", &stats));
    double t3 = test_now_ms();
    CHECK_STR8(test_stats(arena, &stats), S8("0 400 0 0 0"));
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT count(*), (SELECT count(*) FROM crono_dia_versao) FROM crono_bloco"),
        S8("2400|400"));
    Db_Crono crono = {};
    Str8 error = {};
    u64 mark = arena_pos(arena);
    double t4 = test_now_ms();
    u32 runs = 20;
    bool ok = true;
    for (u32 i = 0; ok && i < runs; i++) {
        arena_pop_to(arena, mark);
        ok = db_load_crono(db, arena, S8("2027-06-07"), 7, &crono, &error);
    }
    double t5 = test_now_ms();
    CHECK(ok);
    CHECK_EQ_INT(crono.day_count, 7);
    fprintf(stderr,
            "    arquivo de %llu KB: importação %.0f ms, reimportação igual %.0f ms, 400 dias "
            "alterados %.0f ms; db_load_crono de 7 dias em 2400 blocos: %.3f ms\n",
            (unsigned long long) (big.len / 1024), t1 - t0, t2 - t1, t3 - t2,
            (t5 - t4) / (double) runs);
    CHECK_STR8(test_rows(db, arena, "PRAGMA integrity_check"), S8("ok"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

// ---- Os cenários do agente planejador --------------------------------------------------------

typedef struct TestDid {
    const char *date;
    const char *prefix; // as duas primeiras letras da chave do bloco ("ce", "lp", "re"...)
    bool done;          // false: feito pela metade, com as quantidades abaixo
    const char *task1;
    i32 amount1;
    const char *task2;
    i32 amount2;
} TestDid;

// O que o dono fez de 09 a 14/11 no rodízio (cenarios.py, FAZ): feito, pela metade ou pulado (o
// que não está na lista). Como lá, cada bloco começa 5 min depois do anterior, a partir das 19:00,
// leva 10 min a mais (Específicos) ou 5 a menos, e um feito marca no edital os tópicos que cobre
// (menos as revisões). As sessões das adicionais são sem bloco.
static void test_planner_week(Db *db, Arena *arena)
{
    static const TestDid did[] = {
        {"2026-11-09", "ce", true, nullptr, 0, nullptr, 0},
        {"2026-11-09", "lp", true, nullptr, 0, nullptr, 0},
        {"2026-11-09", "rl", true, nullptr, 0, nullptr, 0},
        {"2026-11-10", "ce", true, nullptr, 0, nullptr, 0},
        {"2026-11-10", "lp", true, nullptr, 0, nullptr, 0},
        {"2026-11-10", "cg", true, nullptr, 0, nullptr, 0},
        {"2026-11-11", "ce", true, nullptr, 0, nullptr, 0},
        {"2026-11-11", "lp", true, nullptr, 0, nullptr, 0},
        {"2026-11-11", "rl", false, "questoes", 9, nullptr, 0},
        {"2026-11-11", "re", true, nullptr, 0, nullptr, 0},
        {"2026-11-12", "ce", true, nullptr, 0, nullptr, 0},
        {"2026-11-12", "lp", false, "teoria", 1, "questoes", 8},
        {"2026-11-12", "re", true, nullptr, 0, nullptr, 0},
        {"2026-11-13", "ce", true, nullptr, 0, nullptr, 0},
        {"2026-11-13", "rl", true, nullptr, 0, nullptr, 0},
        {"2026-11-14", "ce", true, nullptr, 0, nullptr, 0},
        {"2026-11-14", "lp", true, nullptr, 0, nullptr, 0},
        {"2026-11-14", "cg", true, nullptr, 0, nullptr, 0},
        {"2026-11-14", "re", true, nullptr, 0, nullptr, 0},
    };
    static const char *const days[] = {"2026-11-09", "2026-11-10", "2026-11-11",
                                       "2026-11-12", "2026-11-13", "2026-11-14"};
    for (u32 d = 0; d < ARRAY_COUNT(days); d++) {
        Str8 date = str8_cstr(days[d]);
        Str8 blocks = test_rows(db, arena,
                                str8_to_cstr(arena, str8_fmt(arena,
                                                             "SELECT chave, minutos, adicional "
                                                             "FROM crono_bloco WHERE data = '%s' "
                                                             "ORDER BY ordem",
                                                             days[d])));
        i64 clock = (i64) 19 * 60;
        for (u64 at = 0; at < blocks.len;) {
            u64 line_end = str8_find(blocks, S8("\n"), at);
            Str8 line = str8_substr(blocks, at, line_end);
            at = line_end + 1;
            u64 bar1 = str8_find(line, S8("|"), 0);
            u64 bar2 = str8_find(line, S8("|"), bar1 + 1);
            Str8 key = str8_substr(line, 0, bar1);
            i64 minutes = 0;
            CHECK(str8_to_i64(str8_substr(line, bar1 + 1, bar2), &minutes));
            bool extra = str8_equal(str8_skip(line, bar2 + 1), S8("1"));
            const TestDid *entry = nullptr;
            for (u32 i = 0; i < ARRAY_COUNT(did); i++) {
                if (str8_equal(str8_cstr(did[i].date), date) &&
                    str8_equal(str8_cstr(did[i].prefix), str8_prefix(key, 2))) {
                    entry = &did[i];
                }
            }
            if (entry == nullptr) {
                continue; // pulou
            }
            const char *key_c = str8_to_cstr(arena, key);
            i64 real = minutes + (str8_starts_with(key, S8("ce")) ? 10 : -5);
            const char *start =
                str8_to_cstr(arena, str8_fmt(arena, "%s %02lld:%02lld:00", days[d],
                                             (long long) (clock / 60), (long long) (clock % 60)));
            test_session(db, arena, start, entry->done ? real : minutes / 2,
                         extra ? nullptr : days[d], extra ? nullptr : key_c);
            clock += real + 5;
            const char *when =
                str8_to_cstr(arena, str8_fmt(arena, "%s %02lld:%02lld:00", days[d],
                                             (long long) (clock / 60), (long long) (clock % 60)));
            if (!entry->done) {
                test_task(db, arena, days[d], key_c, entry->task1, entry->amount1, when);
                if (entry->task2 != nullptr) {
                    test_task(db, arena, days[d], key_c, entry->task2, entry->amount2, when);
                }
                continue;
            }
            Str8 tasks = test_rows(db, arena,
                                   str8_to_cstr(arena, str8_fmt(arena,
                                                                "SELECT chave || '=' || "
                                                                "coalesce(meta, 1) FROM "
                                                                "crono_tarefa WHERE data = '%s' "
                                                                "AND bloco = '%s'",
                                                                days[d], key_c)));
            for (u64 t = 0; t < tasks.len;) {
                u64 end = str8_find(tasks, S8("\n"), t);
                Str8 pair = str8_substr(tasks, t, end);
                t = end + 1;
                u64 eq = str8_find(pair, S8("="), 0);
                i64 amount = 0;
                CHECK(str8_to_i64(str8_skip(pair, eq + 1), &amount));
                test_task(db, arena, days[d], key_c, str8_to_cstr(arena, str8_prefix(pair, eq)),
                          (i32) amount, when);
            }
            if (tasks.len == 0) { // com objetivos, o bloco conclui por eles (migração 50)
                test_done(db, arena, days[d], key_c, when);
            }
            if (!str8_starts_with(key, S8("rev"))) {
                Str8 leaves = test_rows(
                    db, arena,
                    str8_to_cstr(arena, str8_fmt(arena,
                                                 "SELECT substr(bi.item, length('" C "') + 2) "
                                                 "FROM crono_bloco_item AS bi JOIN item AS i ON "
                                                 "i.chave = bi.item WHERE bi.data = '%s' AND "
                                                 "bi.bloco = '%s' AND NOT EXISTS (SELECT 1 FROM "
                                                 "item AS f WHERE f.pai = bi.item)",
                                                 days[d], key_c)));
                for (u64 l = 0; l < leaves.len;) {
                    u64 end = str8_find(leaves, S8("\n"), l);
                    test_mark(db, arena, str8_to_cstr(arena, str8_substr(leaves, l, end)), days[d]);
                    l = end + 1;
                }
            }
        }
        test_session(db, arena, str8_to_cstr(arena, str8_fmt(arena, "%s 07:30:00", days[d])), 20,
                     nullptr, nullptr); // organizar material, sem bloco
    }
}

// A linha do tempo do planejador (cenarios.py): rodízio de 09 a 22/11, domingo leve só de
// adicionais, revisões de 7 e 30 dias, sábado de simulado, o replanejamento do Codex depois de
// três dias perdidos e a reta final de janeiro; as mesmas importações, nos mesmos instantes.
TEST(test_planner_scenarios)
{
    Arena *arena = arena_create(0);
    Db *db = test_base(arena);
    if (db == nullptr) {
        arena_destroy(arena);
        return;
    }
    test_mark(db, arena, "lingua-portuguesa/leitura-interpretacao/compreensao-interpretacao",
              "2026-11-03");
    test_mark(db, arena, "lingua-portuguesa/leitura-interpretacao/tipologia-textual", "2026-11-04");
    test_mark(db, arena, "raciocinio-logico/aritmetica/numeros-reais/quatro-operacoes",
              "2026-11-05");
    test_mark(db, arena,
              "conhecimentos-especificos/administracao-publica/principios-constitucionais",
              "2026-11-06");
    test_session(db, arena, "2026-11-03 19:00:00", 90, nullptr, nullptr);
    test_session(db, arena, "2026-11-04 19:10:00", 60, nullptr, nullptr);
    test_session(db, arena, "2026-11-05 19:00:00", 45, nullptr, nullptr);
    test_session(db, arena, "2026-11-06 19:00:00", 80, nullptr, nullptr);

    Db_CronoImportStats stats = {};
    CHECK(test_import(db, arena, TEST_EMBED(test_cenario_1), "2026-11-08 21:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("14 0 0 0 0"));
    test_planner_week(db, arena);
    CHECK(test_import(db, arena, TEST_EMBED(test_cenario_5), "2026-11-14 22:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 0 0 0"));
    test_session(db, arena, "2026-11-15 10:00:00", 25, nullptr, nullptr); // caderno de erros
    test_done(db, arena, "2026-11-15", "caderno-erros", "2026-11-15 10:25:00");
    // O dia leve, só de adicionais, não se confunde com folga.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT blocos, adicionais, adicionais_feitos, minutos_adicionais "
                         "FROM v_dia WHERE data = '2026-11-15'"),
               S8("0|3|1|70"));
    CHECK(test_import(db, arena, TEST_EMBED(test_cenario_3), "2026-11-15 21:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("6 6 0 0 0"));
    CHECK(test_import(db, arena, TEST_EMBED(test_cenario_2), "2026-11-15 21:30:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 1 1 0 0"));
    Str8 main_block = test_rows(
        db, arena, "SELECT chave FROM crono_bloco WHERE data = '2026-11-19' AND principal");
    const char *ce19 = str8_to_cstr(arena, main_block);
    test_session(db, arena, "2026-11-19 06:30:00", 40, "2026-11-19", ce19);
    test_task(db, arena, "2026-11-19", ce19, "teoria", 1, "2026-11-19 06:55:00");
    test_task(db, arena, "2026-11-19", ce19, "questoes", 8, "2026-11-19 07:10:00");
    test_clock_set(db, arena, "2026-11-19 15:00:00", "2026-11-19");
    CHECK_STR8(test_rows(db, arena, "SELECT count(*) FROM v_atrasado WHERE situacao = 'atrasado'"),
               S8("13"));
    CHECK(test_import(db, arena, TEST_EMBED(test_cenario_6), "2026-11-19 21:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("6 3 0 0 0"));
    CHECK(test_import(db, arena, TEST_EMBED(test_cenario_4), "2026-11-19 22:00:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("15 0 0 0 0"));

    // Os 13 blocos perdidos têm destino exato; nenhum ficou sem decisão.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT count(*) FILTER (WHERE situacao = 'replanejado' AND destino IS "
                         "NOT NULL), count(*) FROM v_atrasado"),
               S8("13|13"));
    // Ligar a matéria inteira (reta final) não esconde tópicos nunca planejados: a visão bate com
    // a consulta corrigida do planejador.
    CHECK_STR8(
        test_rows(db, arena,
                  "SELECT (SELECT count(*) FROM v_nunca_planejado), (SELECT count(*) FROM "
                  "v_item AS vi WHERE vi.topico AND NOT EXISTS (SELECT 1 FROM "
                  "crono_bloco_item AS bi JOIN v_item AS li ON li.chave = bi.item AND "
                  "li.nivel > 1 WHERE bi.item = vi.chave OR vi.chave LIKE bi.item || '/%'))"),
        S8("107|107"));
    // Hoje, depois do replanejamento das 21h: 1 bloco e 75 min; quando o dia começou, 3 e 180.
    CHECK_STR8(test_rows(db, arena,
                         "SELECT blocos, minutos_previstos, blocos_inicio, minutos_inicio "
                         "FROM v_dia WHERE data = '2026-11-19'"),
               S8("1|75|3|180"));

    // E1: o arquivo do simulado (escrito em 15/11) de novo, depois do Codex.
    CHECK_CONTAINS(test_refused(db, arena, TEST_EMBED(test_cenario_2), "2026-11-19 23:00:00"),
                   "mudou depois que este arquivo foi escrito");
    // E4: ida e volta de todos os dias.
    Str8 days = test_rows(
        db, arena, "SELECT json_group_array(json(json) ORDER BY data) FROM v_crono_dia_json");
    Str8 file = test_sql_text(
        arena,
        "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
        "json_object('chave', 'volta', 'autor', 'claude', 'escrito_em', '2026-11-19 22:30:00'), "
        "'dias', json(?1))",
        days, (Str8) {});
    CHECK(test_import(db, arena, file, "2026-11-19 22:31:00", &stats));
    CHECK_STR8(test_stats(arena, &stats), S8("0 0 41 0 0"));
    CHECK_STR8(test_rows(db, arena, "PRAGMA foreign_key_check"), S8(""));
    db_close(db);
    arena_destroy(arena);
}

int main(void)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT: a inicialização vem antes de tudo, e o
    // relógio de teste é a VFS padrão de todo banco aberto depois dele.
    if (sqlite3_initialize() != SQLITE_OK || !test_clock_install()) {
        fprintf(stderr, "test_crono: não foi possível preparar o SQLite\n");
        return 1;
    }
    // 2026-11-19 15:00 em UTC: o dia juliano 2461364 começa ao meio-dia.
    test_clock_ms = (sqlite3_int64) 2461364 * 86400000 + (sqlite3_int64) 3 * 3600000;
    if (sqlite3_open(":memory:", &test_sql) != SQLITE_OK) {
        fprintf(stderr, "test_crono: não foi possível abrir o SQLite\n");
        return 1;
    }
    RUN_TEST(test_migration_from_v1);
    RUN_TEST(test_migration_v6_to_v7);
    RUN_TEST(test_json_format);
    RUN_TEST(test_import_and_reimport);
    RUN_TEST(test_today_changed);
    RUN_TEST(test_refused_by_database);
    RUN_TEST(test_discard_and_origin);
    RUN_TEST(test_superseded);
    RUN_TEST(test_stale_file);
    RUN_TEST(test_two_cargos_isolated);
    RUN_TEST(test_round_trip_and_move);
    RUN_TEST(test_crono_parts);
    RUN_TEST(test_studied_by_plan);
    RUN_TEST(test_studied_by_plan_parts);
    RUN_TEST(test_studied_by_plan_group);
    RUN_TEST(test_studied_by_plan_migration);
    RUN_TEST(test_plan_v2_study);
    RUN_TEST(test_studied_by_plan_voltas);
    RUN_TEST(test_crono_gemini);
    RUN_TEST(test_refused_by_shape);
    RUN_TEST(test_null_and_empty);
    RUN_TEST(test_load_crono);
    RUN_TEST(test_views);
    RUN_TEST(test_progress_once);
    RUN_TEST(test_progress_api);
    RUN_TEST(test_objectives_and_conclusions);
    RUN_TEST(test_objective_request);
    RUN_TEST(test_focus_blocks);
    RUN_TEST(test_rollover);
    RUN_TEST(test_changed_elsewhere);
    RUN_TEST(test_big_file);
    RUN_TEST(test_planner_scenarios);
    sqlite3_close(test_sql);
    scratch_release_thread();
    return test_finish("crono");
}
