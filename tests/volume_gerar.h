// volume_gerar.h — o gerador do teste de volume (./build.sh volume, tests/volume.c; a escala mínima
// também em tests/test_questoes.c, que pega um gerador quebrado por uma mudança de esquema).
//
// Monta, num banco aberto com o papel do app (as migrações e as funções SQL do programa), anos de
// uso intenso de um cargo: importa um edital sintético grande (12 matérias, 5 assuntos cada, 10
// tópicos por assunto: 600 tópicos) como cargo ativo, pelo db_import_edital do --importar, e o
// edital real de Concórdia como segundo cargo; depois, numa transação, preenche o cargo ativo com o
// SQL de tests/volume_gerar.sql (CTE recursiva e tabelas temporárias), que respeita as restrições
// do esquema e escreve o diário de mudanças que tudo isso gera, na ordem do tempo.
//
// Precisa do módulo db inteiro (unidade única): usa a conexão e o silêncio do diário por dentro
// (Db.conn, Db.quiet), como uma importação.

#ifndef TEST_VOLUME_GERAR_H
#define TEST_VOLUME_GERAR_H

#include <stdio.h>
#include <string.h>
#include <time.h>

// O que muda o banco gerado: o SQL, o edital sintético e as escalas. Suba a versão a cada mudança
// deles; o carimbo de um banco gerado (tests/volume.c) leva também a versão do esquema, e um banco
// de outro carimbo é gerado de novo.
#define VOL_GERADOR_VERSAO 4

// O dia de estudo de "agora" nos bancos gerados: as respostas e o progresso vão até ele, às 12:00,
// e o plano segue `future_days` dias depois. Fixo, para que duas rodadas meçam o mesmo banco.
#define VOL_HOJE  "2026-11-19"
#define VOL_CARGO "volume-2026/analista-volume"

typedef struct Vol_Scale {
    const char *name;
    i32 days;        // o passado coberto (dias até hoje)
    i32 future_days; // o plano depois de hoje
    i32 questions;   // = 20 × batteries
    i32 attempts;    // treino e simulado juntos
    i32 batteries;
    i32 simulados;
    i32 sessions; // entregues (as que não são a última de cada simulado foram resetadas)
    i32 notes;
    i32 materials;
    i32 blocks; // por dia
    i32 observations;
    bool fire; // reaproveita questões e inclui as 24 notas gigantes
} Vol_Scale;

static const Vol_Scale VOL_SCALES[] = {
    // A do teste (tests/test_questoes.c): todas as fases, em menos de um segundo.
    {"minima", 40, 14, 400, 1200, 20, 2, 3, 30, 60, 5, 30, false},
    // Anos de uso intenso: três anos de estudo diário.
    {"grande", 1096, 400, 30000, 150000, 1500, 60, 150, 3000, 8000, 5, 600, false},
    // Estresse: dez vezes um usuário pesado, em cinco anos.
    {"massiva", 1826, 400, 100000, 1000000, 5000, 200, 500, 10000, 30000, 6, 2000, false},
    {"fogo", 4600, 400, 100000, 1000000, 5000, 5000, 5250, 10000, 30000, 6, 2000, true},
};

static const Vol_Scale *vol_scale(const char *name)
{
    for (u32 i = 0; i < ARRAY_COUNT(VOL_SCALES); i++) {
        if (strcmp(VOL_SCALES[i].name, name) == 0) {
            return &VOL_SCALES[i];
        }
    }
    return nullptr;
}

static const u8 VOL_SQL[] = {
#embed "volume_gerar.sql"
};
// Os domínios mais novos que o esquema 24 (volume_gerar_recentes.sql), só num banco que os tem.
static const u8 VOL_SQL_RECENTES[] = {
#embed "volume_gerar_recentes.sql"
};

static const u8 VOL_EDITAL_REAL[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};

// As imagens de verdade: a figura das notas (o PNG do exemplo) e as miniaturas do cache do YouTube
// (as respostas gravadas de tests/dados/rede/).
static const u8 VOL_FIGURA[] = {
#embed "dados/notas/rl-regra-de-tres-setas.png"
};
static const u8 VOL_MINIATURA_1[] = {
#embed "dados/rede/mq-4bG83AaK7bo.jpg"
};
static const u8 VOL_MINIATURA_2[] = {
#embed "dados/rede/mq-5uMooAjtVis.jpg"
};
static const u8 VOL_MINIATURA_3[] = {
#embed "dados/rede/mq-6V80zKVejHU.jpg"
};
static const u8 VOL_MINIATURA_4[] = {
#embed "dados/rede/mq-jdqhnVUvqOc.jpg"
};

// ---- O edital sintético ------------------------------------------------------------------------

typedef struct Vol_Materia {
    const char *key, *name, *icon;
    i32 questions, value; // na prova: 35 questões, 10,00 pontos
} Vol_Materia;

static const Vol_Materia VOL_MATERIAS[] = {
    {"lingua-portuguesa", "Língua Portuguesa", "feather-pointed", 3, 20},
    {"raciocinio-logico", "Raciocínio Lógico", "calculator", 3, 20},
    {"informatica", "Informática", "laptop", 3, 20},
    {"direito-constitucional", "Direito Constitucional", "landmark", 3, 20},
    {"direito-administrativo", "Direito Administrativo", "gavel", 3, 20},
    {"administracao-publica", "Administração Pública", "building-columns", 3, 35},
    {"legislacao-municipal", "Legislação Municipal", "scale-balanced", 3, 35},
    {"contabilidade-publica", "Contabilidade Pública", "coins", 3, 35},
    {"afo", "Administração Financeira e Orçamentária", "chart-line", 3, 35},
    {"gestao-de-pessoas", "Gestão de Pessoas", "users", 3, 35},
    {"arquivologia", "Arquivologia", "folder-open", 3, 35},
    {"conhecimentos-gerais", "Conhecimentos Gerais", "earth-americas", 2, 35},
};

static const char *const VOL_ASSUNTOS[][2] = {
    {"fundamentos", "Fundamentos e conceitos"},
    {"regras-gerais", "Regras gerais"},
    {"excecoes", "Exceções e casos especiais"},
    {"prazos-procedimentos", "Prazos e procedimentos"},
    {"jurisprudencia", "Jurisprudência e aplicação"},
};

static const char *const VOL_TOPICOS[][2] = {
    {"conceito", "Conceito e natureza"},      {"principios", "Princípios aplicáveis"},
    {"requisitos", "Requisitos e elementos"}, {"classificacao", "Classificação"},
    {"competencia", "Competência"},           {"prazos", "Prazos"},
    {"procedimento", "Procedimento"},         {"efeitos", "Efeitos"},
    {"controle", "Controle e revisão"},       {"casos-praticos", "Casos práticos"},
};

// O arquivo do edital sintético, no formato concurseiro-edital (brain/API/conteudo/edital.md).
static Str8 vol_edital_json(Arena *arena)
{
    Str8List out = {0};
    str8_list_push(
        arena, &out,
        S8("{\"formato\": \"concurseiro-edital\", \"versao\": 1, \"edital\": {\"chave\": "
           "\"volume-2026\", \"orgao\": \"Prefeitura Municipal de Volume (SC)\", \"numero\": "
           "\"001/2026\", \"banca\": \"FEPESE\", \"publicado_em\": \"2023-10-02\", \"prova_em\": "
           "\"2027-03-14\", \"fonte\": \"edital-volume-2026.pdf\", \"nota\": \"Edital sintético do "
           "teste de volume.\"}, \"cargo\": {\"chave\": \"analista-volume\", \"nome\": \"Analista "
           "de "
           "Gestão (teste de volume)\", \"requisito\": \"Curso superior completo.\", \"vagas\": "
           "\"3\", \"carga_horaria\": \"40h\", \"vencimento_centavos\": 612000, "
           "\"nota_minima_centesimos\": 500}, \"materias\": ["));
    for (u32 m = 0; m < ARRAY_COUNT(VOL_MATERIAS); m++) {
        const Vol_Materia *mat = &VOL_MATERIAS[m];
        str8_list_push(arena, &out,
                       str8_fmt(arena,
                                "%s{\"chave\": \"%s\", \"nome\": \"%s\", \"icone\": \"%s\", "
                                "\"questoes\": %d, \"valor_centesimos\": %d, \"itens\": [",
                                m > 0 ? ", " : "", mat->key, mat->name, mat->icon, mat->questions,
                                mat->value));
        for (u32 a = 0; a < ARRAY_COUNT(VOL_ASSUNTOS); a++) {
            str8_list_push(arena, &out,
                           str8_fmt(arena, "%s{\"chave\": \"%s\", \"nome\": \"%s\", \"itens\": [",
                                    a > 0 ? ", " : "", VOL_ASSUNTOS[a][0], VOL_ASSUNTOS[a][1]));
            for (u32 t = 0; t < ARRAY_COUNT(VOL_TOPICOS); t++) {
                str8_list_push(arena, &out,
                               str8_fmt(arena, "%s{\"chave\": \"%s\", \"nome\": \"%s (%u.%u)\"}",
                                        t > 0 ? ", " : "", VOL_TOPICOS[t][0], VOL_TOPICOS[t][1],
                                        a + 1, t + 1));
            }
            str8_list_push(arena, &out, S8("]}"));
        }
        str8_list_push(arena, &out, S8("]}"));
    }
    str8_list_push(arena, &out, S8("]}"));
    return str8_list_join(arena, &out, S8(""));
}

// ---- O preenchimento ---------------------------------------------------------------------------

// Uma fase do SQL acabou (o nome, os segundos dela): o gerador mostra e o volume.c grava.
typedef void Vol_PhaseFn(void *user, Str8 phase, f64 seconds);

static f64 vol_seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (f64) now.tv_sec + (f64) now.tv_nsec * 1e-9;
}

// A falha do SQLite com o começo da instrução (`sql`, até `len` bytes), numa linha.
static bool vol_fail_sql(Arena *arena, sqlite3 *conn, const char *sql, u64 len, Str8 *error)
{
    char excerpt[161];
    u32 used = 0;
    for (u64 i = 0; i < len && sql[i] != '\0' && used + 1 < sizeof(excerpt); i++) {
        excerpt[used++] = sql[i] == '\n' ? ' ' : sql[i];
    }
    excerpt[used] = '\0';
    *error = str8_fmt(arena, "volume: %s\n    na instrução: %s", sqlite3_errmsg(conn), excerpt);
    return false;
}

static bool vol_exec(Arena *arena, sqlite3 *conn, const char *sql, Str8 *error)
{
    char *message = nullptr;
    if (sqlite3_exec(conn, sql, nullptr, nullptr, &message) != SQLITE_OK) {
        *error = str8_fmt(arena, "volume: %s (%s)", message != nullptr ? message : "?", sql);
        sqlite3_free(message);
        return false;
    }
    return true;
}

static i64 vol_be32(const u8 *p)
{
    return (i64) ((u32) p[0] << 24u | (u32) p[1] << 16u | (u32) p[2] << 8u | (u32) p[3]);
}

// As imagens que o SQL copia (temp.vol_imagem: o tipo, o índice no tipo, as dimensões e os bytes).
static bool vol_load_images(Arena *arena, sqlite3 *conn, Str8 *error)
{
    if (!vol_exec(arena, conn,
                  "CREATE TEMP TABLE vol_imagem (tipo TEXT, i INTEGER, largura INTEGER, "
                  "altura INTEGER, bytes BLOB)",
                  error)) {
        return false;
    }
    struct {
        const u8 *data;
        u64 size;
        const char *type;
        i32 index;
    } images[] = {
        {VOL_FIGURA, sizeof(VOL_FIGURA), "png", 0},
        {VOL_MINIATURA_1, sizeof(VOL_MINIATURA_1), "jpeg", 0},
        {VOL_MINIATURA_2, sizeof(VOL_MINIATURA_2), "jpeg", 1},
        {VOL_MINIATURA_3, sizeof(VOL_MINIATURA_3), "jpeg", 2},
        {VOL_MINIATURA_4, sizeof(VOL_MINIATURA_4), "jpeg", 3},
    };
    sqlite3_stmt *stmt = nullptr;
    const char *sql = "INSERT INTO vol_imagem VALUES (?1, ?2, ?3, ?4, ?5)";
    if (sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return vol_fail_sql(arena, conn, sql, strlen(sql), error);
    }
    bool ok = true;
    for (u32 i = 0; ok && i < ARRAY_COUNT(images); i++) {
        // As dimensões do PNG vêm do IHDR (bytes 16 a 23, big-endian); a miniatura não as guarda.
        i64 width = 0;
        i64 height = 0;
        if (strcmp(images[i].type, "png") == 0) {
            width = vol_be32(images[i].data + 16);
            height = vol_be32(images[i].data + 20);
        }
        sqlite3_bind_text(stmt, 1, images[i].type, -1, SQLITE_STATIC);
        sqlite3_bind_int64(stmt, 2, images[i].index);
        sqlite3_bind_int64(stmt, 3, width);
        sqlite3_bind_int64(stmt, 4, height);
        sqlite3_bind_blob64(stmt, 5, images[i].data, images[i].size, SQLITE_STATIC);
        ok = sqlite3_step(stmt) == SQLITE_DONE && sqlite3_reset(stmt) == SQLITE_OK;
    }
    if (!ok) {
        vol_fail_sql(arena, conn, sql, strlen(sql), error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// Liga os parâmetros da escala que a instrução usa (pelo nome).
static void vol_bind(sqlite3_stmt *stmt, const Vol_Scale *scale)
{
    const struct {
        const char *name;
        i64 value;
    } numbers[] = {
        {":fogo", scale->fire},           {":dias", scale->days},
        {":futuro", scale->future_days},  {":questoes", scale->questions},
        {":tentativas", scale->attempts}, {":baterias", scale->batteries},
        {":simulados", scale->simulados}, {":sessoes", scale->sessions},
        {":notas", scale->notes},         {":materiais", scale->materials},
        {":blocos", scale->blocks},       {":observacoes", scale->observations},
    };
    for (u32 i = 0; i < ARRAY_COUNT(numbers); i++) {
        int index = sqlite3_bind_parameter_index(stmt, numbers[i].name);
        if (index > 0) {
            sqlite3_bind_int64(stmt, index, numbers[i].value);
        }
    }
    int index = sqlite3_bind_parameter_index(stmt, ":cargo");
    if (index > 0) {
        sqlite3_bind_text(stmt, index, VOL_CARGO, -1, SQLITE_STATIC);
    }
    index = sqlite3_bind_parameter_index(stmt, ":hoje");
    if (index > 0) {
        sqlite3_bind_text(stmt, index, VOL_HOJE, -1, SQLITE_STATIC);
    }
}

// Roda as instruções de `script` (volume_gerar.sql, volume_gerar_recentes.sql) em ordem; cada linha
// ('fase', nome) fecha a fase anterior.
static bool vol_fill(Db *db, Arena *arena, const u8 *script, u64 size, const Vol_Scale *scale,
                     Vol_PhaseFn *phase, void *user, Str8 *error)
{
    sqlite3 *conn = db->conn;
    const char *tail = (const char *) script;
    const char *end = tail + size;
    Str8 current = {0};
    f64 started = vol_seconds();
    while (tail < end) {
        const char *sql = tail;
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v3(conn, tail, (int) (end - tail), 0, &stmt, &tail) != SQLITE_OK) {
            return vol_fail_sql(arena, conn, sql, (u64) (end - sql), error);
        }
        if (stmt == nullptr) {
            break; // só comentários até o fim
        }
        vol_bind(stmt, scale);
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW && sqlite3_column_count(stmt) == 2 &&
            sqlite3_column_type(stmt, 0) == SQLITE_TEXT &&
            strcmp((const char *) sqlite3_column_text(stmt, 0), "fase") == 0) {
            f64 now = vol_seconds();
            if (current.len > 0 && phase != nullptr) {
                phase(user, current, now - started);
            }
            current = str8_copy(arena, str8_cstr((const char *) sqlite3_column_text(stmt, 1)));
            started = now;
        }
        while (rc == SQLITE_ROW) {
            rc = sqlite3_step(stmt);
        }
        if (rc != SQLITE_DONE) {
            // A mensagem do SQLite antes de finalizar (que a limparia).
            const char *text = sqlite3_sql(stmt);
            vol_fail_sql(arena, conn, text, strlen(text), error);
            sqlite3_finalize(stmt);
            return false;
        }
        sqlite3_finalize(stmt);
    }
    if (current.len > 0 && phase != nullptr) {
        phase(user, current, vol_seconds() - started);
    }
    return true;
}

// Gera a escala em `db` (um banco novo, aberto com db_open_with no papel do app). Em falha, o banco
// fica pela metade (as importações dos editais) e quem chama o apaga.
static bool vol_generate(Db *db, Arena *arena, const Vol_Scale *scale, Vol_PhaseFn *phase,
                         void *user, Str8 *error)
{
    ASSERT(scale->questions == 20 * scale->batteries);
    // Os editais entram como no --importar (o ator é o agente): o sintético primeiro, que vira o
    // cargo ativo; o real depois, como o segundo cargo.
    f64 started = vol_seconds();
    db_set_actor(db, DB_ACTOR_AGENTE);
    Db_ImportStats stats = {0};
    if (!db_import_edital(db, arena, vol_edital_json(arena), &stats, error) ||
        !db_import_edital(db, arena, (Str8) {VOL_EDITAL_REAL, sizeof(VOL_EDITAL_REAL)}, &stats,
                          error)) {
        return false;
    }
    db_set_actor(db, DB_ACTOR_DONO);
    if (phase != nullptr) {
        phase(user, S8("editais"), vol_seconds() - started);
    }
    // Um banco descartável enquanto é gerado: o diário de reversão na memória e nada de fsync; a
    // cache grande monta os índices sem reler o disco. A abertura seguinte volta ao WAL.
    sqlite3 *conn = db->conn;
    if (!vol_exec(arena, conn,
                  "PRAGMA journal_mode = MEMORY; PRAGMA synchronous = OFF; "
                  "PRAGMA cache_size = -262144",
                  error) ||
        !vol_load_images(arena, conn, error) || !vol_exec(arena, conn, "BEGIN IMMEDIATE", error)) {
        return false;
    }
    db->quiet++; // o diário é escrito pelo próprio SQL, na ordem do tempo
    bool ok = vol_fill(db, arena, VOL_SQL, sizeof(VOL_SQL), scale, phase, user, error);
    // As discursivas, a conversa com o agente e as notificações, num esquema que já as tem.
    sqlite3_stmt *recent = nullptr;
    if (ok &&
        sqlite3_prepare_v2(conn,
                           "SELECT count(*) = 3 FROM sqlite_schema WHERE name IN ('discursiva', "
                           "'assistente_turno', 'notificacao')",
                           -1, &recent, nullptr) == SQLITE_OK &&
        sqlite3_step(recent) == SQLITE_ROW && sqlite3_column_int(recent, 0) == 1) {
        ok = vol_fill(db, arena, VOL_SQL_RECENTES, sizeof(VOL_SQL_RECENTES), scale, phase, user,
                      error);
    }
    sqlite3_finalize(recent);
    // Com a conclusão automática (migração 39), todo bloco é refeito pela regra no fim: o com itens
    // conclui pelos itens (a conclusão gerada de um que não terminou sai); o sem itens fica com a
    // gerada. Num esquema anterior (o teste das contas parte da v24), a tabela não existe.
    sqlite3_stmt *has = nullptr;
    if (ok &&
        sqlite3_prepare_v2(conn, "SELECT 1 FROM sqlite_schema WHERE name = 'crono_bloco_sujo'", -1,
                           &has, nullptr) == SQLITE_OK &&
        sqlite3_step(has) == SQLITE_ROW) {
        ok = vol_exec(
            arena, conn,
            "INSERT INTO crono_bloco_sujo SELECT cargo, data, chave FROM crono_bloco_todos", error);
    }
    sqlite3_finalize(has);
    db->quiet--;
    if (!ok) {
        (void) vol_exec(arena, conn, "ROLLBACK", &(Str8) {0});
        return false;
    }
    return vol_exec(arena, conn, "COMMIT", error) &&
           vol_exec(
               arena, conn,
               "PRAGMA journal_mode = WAL; PRAGMA synchronous = NORMAL; PRAGMA cache_size = -2000",
               error);
}

#endif // TEST_VOLUME_GERAR_H
