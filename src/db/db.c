// db.c — implementação do módulo db (ver db.h) sobre o SQLite: a conexão, os erros, os utilitários
// de consulta, o esquema e as migrações, a detecção de escrita de outro processo, as sessões de
// foco e as preferências. As partes entram na unidade de compilação nesta ordem:
//
//   db_import.c   conferência do JSON (comum às importações), formato e importação do edital
//   db_cargo.c    leitura do cargo ativo, marcações de concluído e grupos abertos
//   db_crono.c    cronograma: importação, leitura dos dias e progresso dos blocos e tarefas
//   db_material.c materiais: regras de link, importação, leitura, progresso, cadastro do dono e
//                 cache do YouTube
//   db_nota.c     notas: caminhos dos arquivos citados, imagens do markdown (pelo parser de
//                 src/markdown), importação, leitura, revisões e favoritas do dono
//   db_load.c     o esqueleto das leituras para a tela das três partes seguintes
//   db_questao.c  questões: importação (questões, baterias, simulados e observações), a aba, a
//                 bateria aberta, tentativas, dificuldade percebida e marcar para revisão
//   db_simulado.c simulados: a lista, a sessão (iniciar, responder, entregar), o resultado e a
//                 correção
//   db_evolucao.c materiais e bateria de cada bloco, revisões e questões por item do edital e a
//                 Evolução
//   db_tinta.c    as marcações do dono nas questões (o marca-texto e o lápis)
//
// O SQL longo mora em arquivos .sql ao lado, embutidos com #embed: db_esquema_<n>.sql (uma
// migração cada), db_importar.sql, db_importar_cronograma.sql, db_importar_materiais.sql,
// db_importar_notas.sql, db_importar_questoes.sql e db_importar_observacoes.sql. Nenhum valor é
// concatenado no SQL: tudo passa por bind.
//
// O SQLite é compilado à parte pelo build.sh (out/third_party/sqlite, com as opções justificadas
// lá) e o cabeçalho entra por -isystem. Ele aloca com o malloc do sistema, fora das nossas arenas:
// é a única exceção à regra de memória, e fica contida na conexão (db_close devolve tudo).

#include "db/db.h"
#include "markdown/markdown.h" // as imagens que uma nota mostra (db_nota.c)

#include <sqlite3.h>
#include <stdatomic.h>

static_assert(SQLITE_VERSION_NUMBER >= 3045000,
              "a importação usa JSONB (SQLite 3.45 ou mais novo)");

// A marca de aberto (db_mark_open): "AAAA-MM-DD HH:MM:SS" e 8 dígitos hexadecimais.
#define DB_MARK_BYTES 28u

// A chave de um cargo ("<edital>/<cargo>", cada parte com até 64 caracteres) cabe aqui.
#define DB_SCOPE_BYTES 160u

struct Db {
    sqlite3 *conn;
    i64 data_version;        // PRAGMA data_version da última chamada a db_changed_elsewhere
    bool data_version_known; // false até a primeira chamada
    Db_Role role;
    Db_Failure failure;       // a causa da falha da última chamada (db_last_failure)
    Db_ImportReport report;   // o relatório da última chamada (db_last_import_report)
    u8 mark[DB_MARK_BYTES];   // a marca de aberto que esta conexão gravou (db_mark_open)
    bool marked;              // ... e que ainda não apagou
    u8 scope[DB_SCOPE_BYTES]; // o cargo em uso escolhido por db_use_cargo; vazio = o ativo
    u32 scope_len;
    Db_Actor actor;  // quem escreve por esta conexão (ator_atual(), o diário)
    u32 quiet;       // > 0: uma importação ou migração roda, e os gatilhos do diário calam
    bool batch;      // db_batch_begin: uma transação de fora, e cada importação vira um SAVEPOINT
    i64 batch_cache; // o cache de antes do lote (db_cache_raise), que db_batch_end devolve
    bool guard; // db_guard_revision: a próxima escrita confere o diário depois de guard_revision
    i64 guard_revision;
};

// "Conc" em ASCII; o mesmo valor que db_esquema_1.sql grava em PRAGMA application_id.
#define DB_APPLICATION_ID 0x436F6E63

// Espera por outro processo que esteja escrevendo no banco antes de desistir com "o banco está em
// uso" (Db_Role): curta no app, porque a interface espera junto (a gravação que desistiu é
// repetida depois: db_last_failure); longa na ferramenta, que não tem ninguém esperando por ela.
#define DB_BUSY_TIMEOUT_APP_MS 250
#ifndef DB_BUSY_TIMEOUT_TOOL_MS // os testes encurtam a espera
#    define DB_BUSY_TIMEOUT_TOOL_MS 10000
#endif
// A abertura do app espera mais: ela roda fora da linha principal, com a abertura na tela, e o
// banco travado nela costuma ser o app anterior fechando (a última conexão copia o -wal para o
// banco com a trava exclusiva, e o fsync passa fácil de um quadro). Pedido do dono, 27/11: fechar e
// abrir o app logo em seguida deu "o banco está em uso".
#ifndef DB_BUSY_TIMEOUT_OPEN_MS // os testes encurtam a espera
#    define DB_BUSY_TIMEOUT_OPEN_MS 5000
#endif

// A conexão aponta para o Db (sqlite3_set_clientdata): db_fail_sqlite grava nele a causa da falha.
#define DB_CLIENT_DATA "mentoria.db"

// A marca de fechamento sujo em configuracao (db_mark_open).
#define DB_MARK_KEY "app_aberto"

// Cópias automáticas que ficam na pasta backup/ ao lado do banco: as mais novas, no máximo
// DB_BACKUP_KEEP e, juntas, no máximo DB_BACKUP_BUDGET vezes o tamanho da mais nova (que fica
// sempre). Antes de copiar, o disco precisa ter o tamanho da cópia mais a folga.
#define DB_BACKUP_KEEP   10u
#define DB_BACKUP_BUDGET 3u
#define DB_BACKUP_SPARE  MB(16)

// Níveis da árvore do edital, contando a matéria (o mesmo limite de db_importar.sql).
#define DB_MAX_LEVELS 8

// Tamanho máximo, em bytes, das chaves e textos recebidos pela API. Nenhum dado legítimo chega
// perto; o limite só impede que lixo vá parar no banco.
#define DB_MAX_KEY_BYTES     1024u
#define DB_MAX_SETTING_KEY   64u
#define DB_MAX_SETTING_VALUE 4096u

// ---- Erros -----------------------------------------------------------------------------------

// Escreve a mensagem em `error` (na arena) e devolve false, para encadear em `return`.
BASE_PRINTF_FORMAT(3, 4) static bool db_fail(Arena *arena, Str8 *error, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    *error = str8_fmtv(arena, fmt, args);
    va_end(args);
    return false;
}

// O código primário do SQLite em português. O código estendido guarda o primário no byte baixo.
static const char *db_code_text(int code)
{
    switch ((int) ((unsigned) code & 0xFFu)) {
    case SQLITE_BUSY:
        return "o banco está em uso por outro programa";
    case SQLITE_LOCKED:
        return "o banco está travado por outra operação";
    case SQLITE_NOMEM:
        return "falta de memória";
    case SQLITE_READONLY:
        return "o banco não pode ser gravado (sem permissão de escrita)";
    case SQLITE_IOERR:
        return "erro de leitura ou escrita no disco";
    case SQLITE_CORRUPT:
        return "o arquivo do banco está corrompido";
    case SQLITE_FULL:
        return "o disco está cheio";
    case SQLITE_CANTOPEN:
        return "não foi possível abrir o arquivo (confira se a pasta existe e se pode ser gravada)";
    case SQLITE_PROTOCOL:
        return "falha ao travar o arquivo";
    case SQLITE_CONSTRAINT:
        return "os dados violam uma regra do esquema";
    case SQLITE_TOOBIG:
        return "valor grande demais";
    case SQLITE_NOTADB:
        return "o arquivo não é um banco SQLite";
    case SQLITE_PERM:
    case SQLITE_AUTH:
        return "acesso negado";
    case SQLITE_SCHEMA:
        return "o esquema mudou durante a operação";
    case SQLITE_MISMATCH:
        return "tipo de dado incompatível";
    default:
        return "erro do SQLite";
    }
}

// A causa de uma falha do SQLite (Db_Failure): o banco ocupado se resolve repetindo; dado que viola
// uma regra do esquema não; o resto é do próprio banco (disco, permissão, arquivo, esquema).
static Db_Failure db_failure_of(int code)
{
    switch ((int) ((unsigned) code & 0xFFu)) {
    case SQLITE_BUSY:
        return DB_FAILURE_BUSY;
    case SQLITE_CONSTRAINT:
    case SQLITE_TOOBIG:
    case SQLITE_MISMATCH:
        return DB_FAILURE_DATA;
    default:
        return DB_FAILURE_DATABASE;
    }
}

// A causa da falha da chamada em curso, no Db da conexão (db_last_failure). Uma conexão que ainda
// não aponta para um Db (no meio da abertura) não guarda nada.
static void db_set_failure(sqlite3 *conn, Db_Failure failure)
{
    Db *db = conn != nullptr ? sqlite3_get_clientdata(conn, DB_CLIENT_DATA) : nullptr;
    if (db != nullptr) {
        db->failure = failure;
    }
}

// Erro de uma chamada ao SQLite: "<contexto>: <descrição> (SQLite <código estendido>: <mensagem
// original>)". Chame logo depois da chamada que falhou, antes de qualquer outra na conexão. A causa
// fica no Db da conexão, para db_last_failure.
static bool db_fail_sqlite(sqlite3 *conn, Arena *arena, int code, const char *context, Str8 *error)
{
    const char *detail = conn != nullptr ? sqlite3_errmsg(conn) : sqlite3_errstr(code);
    db_set_failure(conn, db_failure_of(code));
    return db_fail(arena, error, "%s: %s (SQLite %d: %s)", context, db_code_text(code), code,
                   detail);
}

// O começo de toda função pública que recebe o banco: o erro vazio e a causa da falha e o
// relatório da chamada anterior esquecidos (db_last_failure e db_last_import_report falam só da
// chamada que acabou de terminar; uma falha que não vem do SQLite é do dado).
static void db_call_begin(Db *db, Str8 *error)
{
    *error = (Str8) {};
    db->failure = DB_FAILURE_DATA;
    db->report = (Db_ImportReport) {};
}

void db_guard_revision(Db *db, i64 revision)
{
    ASSERT(db != nullptr);
    db->guard = true;
    db->guard_revision = revision;
}

void db_guard_clear(Db *db)
{
    ASSERT(db != nullptr);
    db->guard = false;
}

Db_Failure db_last_failure(const Db *db)
{
    ASSERT(db != nullptr);
    return db->failure;
}

void db_set_busy_wait(Db *db, bool wait)
{
    ASSERT(db != nullptr);
    int ms = !wait                      ? 0
             : db->role == DB_ROLE_TOOL ? DB_BUSY_TIMEOUT_TOOL_MS
                                        : DB_BUSY_TIMEOUT_APP_MS;
    // Só falha com conexão nula (não é o caso): sem retorno a conferir.
    (void) sqlite3_busy_timeout(db->conn, ms);
}

Db_ImportReport db_last_import_report(const Db *db)
{
    ASSERT(db != nullptr);
    return db->report;
}

// Os códigos que os scripts de importação (e o C, antes deles) dão às falhas:
// brain/API/conteudo/README.md, "O que a importação devolve", na mesma ordem.
static const Db_ImportCode DB_IMPORT_CODES[] = {
    {"arquivo", "o arquivo inteiro não serve: vazio, grande demais, com byte nulo, fora do UTF-8, "
                "JSON inválido ou sem um objeto na raiz"},
    {"formato", "o campo formato não é o desta importação, ou a versão não é lida por este "
                "programa"},
    {"ausente", "falta um campo obrigatório (ou um que vem junto de outro)"},
    {"desconhecido", "um campo que o formato não tem"},
    {"repetido", "um campo, uma chave, uma data ou um valor repetido onde precisa ser único"},
    {"tipo", "o valor é do tipo JSON errado (texto, número inteiro, objeto, lista, true ou false)"},
    {"valor", "o valor não é aceito: chave, data, horário, link, ícone, caminho ou palavra fora "
              "das permitidas"},
    {"faixa", "um número fora da faixa permitida"},
    {"tamanho", "um texto, uma chave ou uma lista além do limite, ou o arquivo além dos limites de "
                "contagem"},
    {"vazio", "um texto ou uma lista vazios"},
    {"texto", "um texto com caractere de controle, \\u sem par ou espaço sobrando nas pontas"},
    {"regra", "uma regra entre campos do formato (a ordem dos horários, as caixas antes das "
              "metas...)"},
    {"referencia", "aponta para o que não existe no banco ou no arquivo: item do edital, material, "
                   "bateria, simulado, questão, texto-base, imagem"},
    {"arquivo_citado", "um arquivo que o JSON cita não foi lido ou não serve (não existe, passa "
                       "do limite, imagem que não decodifica)"},
    {"passado", "mudaria um dia que já passou: o passado é registro"},
    {"conflito", "o registro mudou no banco depois que o arquivo foi escrito (escrito_em): leia de "
                 "novo e refaça o arquivo"},
    {"protegido", "tiraria ou mudaria o que tem progresso do dono, ou reescreveria um registro que "
                  "não se reescreve"},
    {"edital", "cita o que é de outro cargo: um arquivo trata de um cargo só (o do campo cargo, "
               "o das chaves que cita ou o edital em estudo)"},
};

const Db_ImportCode *db_import_codes(u32 *count)
{
    ASSERT(count != nullptr);
    *count = ARRAY_COUNT(DB_IMPORT_CODES);
    return DB_IMPORT_CODES;
}

// Uma falha do arquivo no relatório da chamada, com `path` e `message` já na arena dela (os textos
// que o C acusa antes do SQL, como o arquivo inteiro e o formato, ou as linhas de uma validação).
// Além de DB_IMPORT_MAX_FAILURES, só marca que há mais.
static void db_report_failure(Db *db, Arena *arena, Str8 path, Str8 code, Str8 message)
{
    Db_ImportReport *report = &db->report;
    if (report->failure_count == DB_IMPORT_MAX_FAILURES) {
        report->more_failures = true;
        return;
    }
    if (report->failures == nullptr) {
        report->failures = PUSH_ARRAY(arena, Db_ImportFailure, DB_IMPORT_MAX_FAILURES);
    }
    report->failures[report->failure_count++] =
        (Db_ImportFailure) {.path = path, .code = code, .message = message};
}

// ---- Consultas -------------------------------------------------------------------------------

// Prepara uma instrução do próprio programa. Falha quando o banco não tem o esquema esperado (um
// agente apagou uma tabela, por exemplo): escreve o erro e devolve nullptr.
static sqlite3_stmt *db_prepare(sqlite3 *conn, Arena *arena, const char *sql, const char *context,
                                Str8 *error)
{
    sqlite3_stmt *stmt = nullptr;
    int rc = sqlite3_prepare_v3(conn, sql, -1, 0, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        db_fail_sqlite(conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
        return nullptr;
    }
    return stmt;
}

// Liga um texto a um parâmetro sem copiar: `text` precisa viver até a instrução ser finalizada.
// Quem chama já limitou o tamanho, e o índice vem do próprio SQL: falha aqui é bug.
static void db_bind_text(sqlite3_stmt *stmt, int index, Str8 text)
{
    ASSERT(text.len <= (u64) INT32_MAX);
    // O SQLite lê um ponteiro nulo como NULL; texto vazio precisa de um ponteiro de verdade.
    const char *data = text.len > 0 ? (const char *) text.data : "";
    int rc = sqlite3_bind_text(stmt, index, data, (int) text.len, SQLITE_STATIC);
    ASSERT(rc == SQLITE_OK);
}

static void db_bind_i64(sqlite3_stmt *stmt, int index, i64 value)
{
    int rc = sqlite3_bind_int64(stmt, index, value);
    ASSERT(rc == SQLITE_OK);
}

// Texto da coluna sem copiar (válido até o próximo passo da instrução); vazio quando NULL.
static Str8 db_column_view(sqlite3_stmt *stmt, int column)
{
    const u8 *data = sqlite3_column_text(stmt, column);
    if (data == nullptr) {
        return (Str8) {};
    }
    return str8(data, (u64) sqlite3_column_bytes(stmt, column));
}

// Roda uma instrução sem parâmetros até o fim, descartando as linhas.
static bool db_exec(sqlite3 *conn, Arena *arena, const char *sql, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    while (rc == SQLITE_ROW) {
        rc = sqlite3_step(stmt);
    }
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

// Lê o inteiro da primeira coluna da primeira linha de uma instrução sem parâmetros.
static bool db_query_i64(sqlite3 *conn, Arena *arena, const char *sql, const char *context,
                         i64 *value, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (ok) {
        *value = sqlite3_column_int64(stmt, 0);
    } else {
        db_fail_sqlite(conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// As falhas de uma validação que recusou o arquivo: a instrução `stmt`, já na primeira linha, dá
// (caminho, código, motivo) por linha, na ordem do arquivo; até DB_IMPORT_MAX_FAILURES vão para o
// relatório de `db` (a seguinte só diz que há mais) e a primeira vai para `error` ("caminho:
// motivo", ou só o motivo, sem caminho). false sempre: o arquivo foi recusado (a causa é do dado)
// ou a leitura das linhas falhou.
static bool db_collect_failures(Db *db, sqlite3_stmt *stmt, Arena *arena, const char *context,
                                Str8 *error)
{
    ASSERT(sqlite3_column_count(stmt) == 3); // o SQL do programa: (caminho, código, motivo)
    int rc = SQLITE_ROW;
    while (rc == SQLITE_ROW && !db->report.more_failures) {
        Str8 path = str8_copy(arena, db_column_view(stmt, 0));
        Str8 code = str8_copy(arena, db_column_view(stmt, 1));
        Str8 message = str8_copy(arena, db_column_view(stmt, 2));
        ASSERT(code.len > 0 && message.len > 0); // o SQL do programa sempre diz o código e o motivo
        db_report_failure(db, arena, path, code, message);
        rc = sqlite3_step(stmt);
    }
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        return db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    Db_ImportFailure first = db->report.failures[0];
    *error = first.path.len == 0 ? first.message
                                 : str8_fmt(arena, "%.*s: %.*s", (int) first.path.len,
                                            (const char *) first.path.data, (int) first.message.len,
                                            (const char *) first.message.data);
    db->failure = DB_FAILURE_DATA;
    return false;
}

// Roda as instruções de `script` em ordem, com `json` ligado ao parâmetro :json e `now` ao
// parâmetro :agora de quem os usa (vazios para quem não os usa). Com `refusals` (um script de
// importação), a primeira instrução que devolve linhas é uma validação que recusou o arquivo: as
// linhas são as falhas dele (db_collect_failures), o script para aí e a função devolve false. Sem
// `refusals` (uma migração), as linhas são descartadas.
static bool db_run_statements(sqlite3 *conn, Arena *arena, Str8 script, Str8 json, Str8 now,
                              const char *context, Db *refusals, Str8 *error)
{
    ASSERT(script.len <= (u64) INT32_MAX);
    const char *tail = (const char *) script.data;
    const char *end = tail + script.len;
    while (tail < end) {
        sqlite3_stmt *stmt = nullptr;
        int rc = sqlite3_prepare_v3(conn, tail, (int) (end - tail), 0, &stmt, &tail);
        if (rc != SQLITE_OK) {
            sqlite3_finalize(stmt);
            return db_fail_sqlite(conn, arena, rc, context, error);
        }
        if (stmt == nullptr) {
            break; // só comentários e espaços até o fim
        }
        int param = sqlite3_bind_parameter_index(stmt, ":json");
        if (param > 0) {
            db_bind_text(stmt, param, json);
        }
        param = sqlite3_bind_parameter_index(stmt, ":agora");
        if (param > 0) {
            db_bind_text(stmt, param, now);
        }
        rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW && refusals != nullptr) {
            bool ok = db_collect_failures(refusals, stmt, arena, context, error);
            sqlite3_finalize(stmt);
            return ok;
        }
        while (rc == SQLITE_ROW) {
            rc = sqlite3_step(stmt);
        }
        bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
        if (!ok) {
            return false;
        }
    }
    return true;
}

// O cache de páginas da conexão enquanto um script roda (e durante um lote inteiro,
// db_batch_begin), em KiB. Uma importação ou migração muda mais páginas que os 2 MB de sempre (os
// gatilhos dos resumos de cada questão nova): com o cache cheio, o SQLite despeja as páginas sujas
// no WAL no meio da transação. Com 16 MB, ligar 1000 questões aos itens do edital caiu de 130 a
// 350 ms para 57 ms num banco de 330 MB em btrfs (64 MB não ganhou mais nada). Depois o cache volta
// ao tamanho de antes, e o SQLite devolve na hora a memória que passou dele.
#define DB_SCRIPT_CACHE_KIB 16384

// Sobe o cache para DB_SCRIPT_CACHE_KIB; o tamanho de antes (o valor do PRAGMA) vai em `previous`,
// para db_cache_restore. Se já estava nele (um script dentro de um lote), nada muda.
static bool db_cache_raise(sqlite3 *conn, Arena *arena, const char *context, i64 *previous,
                           Str8 *error)
{
    *previous = -DB_SCRIPT_CACHE_KIB;
    if (!db_query_i64(conn, arena, "PRAGMA cache_size", context, previous, error)) {
        return false;
    }
    return *previous == -DB_SCRIPT_CACHE_KIB ||
           db_exec(
               conn, arena,
               str8_to_cstr(arena, str8_fmt(arena, "PRAGMA cache_size = -%d", DB_SCRIPT_CACHE_KIB)),
               context, error);
}

// Volta o cache ao tamanho que db_cache_raise guardou. Uma falha aqui só deixa o cache maior.
static void db_cache_restore(sqlite3 *conn, Arena *arena, i64 previous)
{
    if (previous != -DB_SCRIPT_CACHE_KIB) {
        Str8 ignored = {};
        (void) db_exec(
            conn, arena,
            str8_to_cstr(arena, str8_fmt(arena, "PRAGMA cache_size = %lld", (long long) previous)),
            "erro ao voltar o cache", &ignored);
    }
}

// Numa importação (com `refusals`), os gatilhos do diário calam enquanto o script roda: ela grava o
// diário por objeto, no fim (db_import_objects).
static bool db_run_script(sqlite3 *conn, Arena *arena, Str8 script, Str8 json, Str8 now,
                          const char *context, Db *refusals, Str8 *error)
{
    i64 cache = 0;
    if (!db_cache_raise(conn, arena, context, &cache, error)) {
        return false;
    }
    if (refusals != nullptr) {
        refusals->quiet++;
    }
    bool ok = db_run_statements(conn, arena, script, json, now, context, refusals, error);
    if (refusals != nullptr) {
        refusals->quiet--;
    }
    db_cache_restore(conn, arena, cache);
    return ok;
}

static bool db_journal_import(Db *db, Arena *arena, const char *context, Str8 *error);

// O resultado de cada objeto do arquivo, que o script de importação deixa em
// temp.importacao_objeto (tipo, chave, estado, ordem), no relatório de `db`, na ordem do arquivo,
// e no diário de mudanças (o que mudou, com o cargo em uso: o do arquivo). A tabela é apagada aqui,
// antes do COMMIT: se ficasse, a importação seguinte na mesma conexão falharia ao criá-la de novo.
static bool db_import_objects(Db *db, Arena *arena, const char *context, Str8 *error)
{
    i64 count = 0;
    if (!db_query_i64(db->conn, arena, "SELECT count(*) FROM temp.importacao_objeto", context,
                      &count, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "SELECT tipo, chave, estado FROM temp.importacao_objeto "
                                    "ORDER BY ordem, rowid",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    Db_ImportReport *report = &db->report;
    report->objects = PUSH_ARRAY(arena, Db_ImportObject, (u64) MAX(count, 0)); // uma alocação só
    int rc = SQLITE_ROW;
    while ((i64) report->object_count < count && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        // Textos do próprio script: o tipo e o estado são palavras dele, a chave veio do arquivo
        // (UTF-8 conferido).
        report->objects[report->object_count++] = (Db_ImportObject) {
            .kind = str8_copy(arena, db_column_view(stmt, 0)),
            .key = str8_copy(arena, db_column_view(stmt, 1)),
            .outcome = str8_copy(arena, db_column_view(stmt, 2)),
        };
    }
    bool ok = rc == SQLITE_ROW || rc == SQLITE_DONE ||
              db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok && db_journal_import(db, arena, context, error) &&
           db_exec(db->conn, arena, "DROP TABLE temp.importacao_objeto", context, error);
}
// ---- Transações ------------------------------------------------------------------------------
// Escritas usam BEGIN IMMEDIATE: a trava de escrita vem no início (esperando até o busy_timeout
// por outro processo), e nunca no meio da transação, onde um conflito obrigaria a refazer tudo.

static void db_rollback(sqlite3 *conn);

static bool db_begin_write(sqlite3 *conn, Arena *arena, const char *context, Str8 *error)
{
    Db *db = sqlite3_get_clientdata(conn, DB_CLIENT_DATA);
    if (!db_exec(conn, arena, db != nullptr && db->batch ? "SAVEPOINT lote" : "BEGIN IMMEDIATE",
                 context, error)) {
        return false;
    }
    if (db == nullptr || !db->guard) {
        return true;
    }
    // A escrita condicional, com a trava já presa: nada de outro ator entrou no diário depois da
    // revisão lida (entre a leitura e a trava, o dono pode ter gravado).
    db->guard = false;
    i64 later = 0;
    const char *sql = str8_to_cstr(
        arena, str8_fmt(arena, "SELECT count(*) FROM mudanca WHERE id > %lld AND ator <> 'agente'",
                        (long long) db->guard_revision));
    bool ok = db_query_i64(conn, arena, sql, context, &later, error);
    if (ok && later > 0) {
        ok = db_fail(arena, error,
                     "%s: o banco mudou depois da revisão informada (%lld): leia de novo e refaça "
                     "a escrita",
                     context, (long long) db->guard_revision);
        db->failure = DB_FAILURE_CONFLICT;
    }
    if (!ok) {
        db_rollback(conn);
    }
    return ok;
}

// Desfaz a transação aberta, se houver (algumas falhas do SQLite já a desfazem sozinhas).
static void db_rollback(sqlite3 *conn)
{
    if (sqlite3_get_autocommit(conn)) {
        return;
    }
    // Num lote (db_batch_begin), desfaz só a importação em curso: a transação de fora continua.
    Db *db = sqlite3_get_clientdata(conn, DB_CLIENT_DATA);
    const char *const undo[] = {"ROLLBACK TO lote", "RELEASE lote"};
    for (u32 i = 0; i < (db != nullptr && db->batch ? 2u : 0u); i++) {
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v3(conn, undo[i], -1, 0, &stmt, nullptr) == SQLITE_OK) {
            (void) sqlite3_step(stmt);
        }
        sqlite3_finalize(stmt);
    }
    if (db != nullptr && db->batch) {
        return;
    }
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v3(conn, "ROLLBACK", -1, 0, &stmt, nullptr) == SQLITE_OK) {
        (void) sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);
}

// Confirma a transação; se a confirmação falhar, desfaz.
static bool db_commit(sqlite3 *conn, Arena *arena, const char *context, Str8 *error)
{
    Db *db = sqlite3_get_clientdata(conn, DB_CLIENT_DATA);
    if (db != nullptr && db->batch) {
        return db_exec(conn, arena, "RELEASE lote", context, error); // a de fora confirma
    }
    if (db_exec(conn, arena, "COMMIT", context, error)) {
        return true;
    }
    db_rollback(conn);
    return false;
}

// ---- Validação de valores --------------------------------------------------------------------

// A data "AAAA-MM-DD" (`with_time` false) ou a data e hora "AAAA-MM-DD HH:MM:SS" (true) existe
// no calendário, entre os anos 1900 e 2999. A regra é a mesma da importação: o SQLite normaliza
// o valor, e só o que já estava normalizado passa.
static bool db_is_valid_time(sqlite3 *conn, Arena *arena, Str8 value, bool with_time,
                             const char *context, bool *valid, Str8 *error)
{
    *valid = false;
    if (value.len != (with_time ? 19u : 10u)) {
        return true;
    }
    const char *sql = with_time
                          ? "SELECT datetime(?1) IS ?1 AND ?1 BETWEEN '1900-01-01' AND '3000-01-01'"
                          : "SELECT date(?1) IS ?1 AND ?1 BETWEEN '1900-01-01' AND '2999-12-31'";
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, value);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (ok) {
        *valid = sqlite3_column_int(stmt, 0) == 1;
    } else {
        db_fail_sqlite(conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// O mesmo com 80 bytes: o bastante para reconhecer um valor de fora sem despejá-lo inteiro.
static Str8 db_excerpt(Str8 text) { return str8_clip(text, 80); }

// ---- Abertura e esquema ----------------------------------------------------------------------

static const u8 DB_SQL_ESQUEMA_1[] = {
#embed "db_esquema_1.sql"
};

static const u8 DB_SQL_ESQUEMA_2[] = {
#embed "db_esquema_2.sql"
};

static const u8 DB_SQL_ESQUEMA_3[] = {
#embed "db_esquema_3.sql"
};

static const u8 DB_SQL_ESQUEMA_4[] = {
#embed "db_esquema_4.sql"
};

static const u8 DB_SQL_ESQUEMA_5[] = {
#embed "db_esquema_5.sql"
};

static const u8 DB_SQL_ESQUEMA_6[] = {
#embed "db_esquema_6.sql"
};

static const u8 DB_SQL_ESQUEMA_7[] = {
#embed "db_esquema_7.sql"
};

static const u8 DB_SQL_ESQUEMA_8[] = {
#embed "db_esquema_8.sql"
};

static const u8 DB_SQL_ESQUEMA_9[] = {
#embed "db_esquema_9.sql"
};

static const u8 DB_SQL_ESQUEMA_10[] = {
#embed "db_esquema_10.sql"
};

static const u8 DB_SQL_ESQUEMA_11[] = {
#embed "db_esquema_11.sql"
};

static const u8 DB_SQL_ESQUEMA_12[] = {
#embed "db_esquema_12.sql"
};

static const u8 DB_SQL_ESQUEMA_13[] = {
#embed "db_esquema_13.sql"
};

static const u8 DB_SQL_ESQUEMA_14[] = {
#embed "db_esquema_14.sql"
};

static const u8 DB_SQL_ESQUEMA_15[] = {
#embed "db_esquema_15.sql"
};

static const u8 DB_SQL_ESQUEMA_16[] = {
#embed "db_esquema_16.sql"
};

static const u8 DB_SQL_ESQUEMA_17[] = {
#embed "db_esquema_17.sql"
};

static const u8 DB_SQL_ESQUEMA_18[] = {
#embed "db_esquema_18.sql"
};

static const u8 DB_SQL_ESQUEMA_19[] = {
#embed "db_esquema_19.sql"
};

static const u8 DB_SQL_ESQUEMA_20[] = {
#embed "db_esquema_20.sql"
};

static const u8 DB_SQL_ESQUEMA_21[] = {
#embed "db_esquema_21.sql"
};

static const u8 DB_SQL_ESQUEMA_22[] = {
#embed "db_esquema_22.sql"
};

static const u8 DB_SQL_ESQUEMA_23[] = {
#embed "db_esquema_23.sql"
};

static const u8 DB_SQL_ESQUEMA_24[] = {
#embed "db_esquema_24.sql"
};

static const u8 DB_SQL_ESQUEMA_25[] = {
#embed "db_esquema_25.sql"
};

static const u8 DB_SQL_ESQUEMA_26[] = {
#embed "db_esquema_26.sql"
};

static const u8 DB_SQL_ESQUEMA_27[] = {
#embed "db_esquema_27.sql"
};

static const u8 DB_SQL_ESQUEMA_28[] = {
#embed "db_esquema_28.sql"
};

static const u8 DB_SQL_ESQUEMA_29[] = {
#embed "db_esquema_29.sql"
};

static const u8 DB_SQL_ESQUEMA_30[] = {
#embed "db_esquema_30.sql"
};

static const u8 DB_SQL_ESQUEMA_31[] = {
#embed "db_esquema_31.sql"
};

static const u8 DB_SQL_ESQUEMA_32[] = {
#embed "db_esquema_32.sql"
};

static const u8 DB_SQL_ESQUEMA_33[] = {
#embed "db_esquema_33.sql"
};

static const u8 DB_SQL_ESQUEMA_34[] = {
#embed "db_esquema_34.sql"
};

static const u8 DB_SQL_ESQUEMA_35[] = {
#embed "db_esquema_35.sql"
};

static const u8 DB_SQL_ESQUEMA_36[] = {
#embed "db_esquema_36.sql"
};
static const u8 DB_SQL_ESQUEMA_37[] = {
#embed "db_esquema_37.sql"
};
static const u8 DB_SQL_ESQUEMA_38[] = {
#embed "db_esquema_38.sql"
};
static const u8 DB_SQL_ESQUEMA_39[] = {
#embed "db_esquema_39.sql"
};
static const u8 DB_SQL_ESQUEMA_40[] = {
#embed "db_esquema_40.sql"
};
static const u8 DB_SQL_ESQUEMA_41[] = {
#embed "db_esquema_41.sql"
};
static const u8 DB_SQL_ESQUEMA_42[] = {
#embed "db_esquema_42.sql"
};
static const u8 DB_SQL_ESQUEMA_43[] = {
#embed "db_esquema_43.sql"
};
static const u8 DB_SQL_ESQUEMA_44[] = {
#embed "db_esquema_44.sql"
};
static const u8 DB_SQL_ESQUEMA_45[] = {
#embed "db_esquema_45.sql"
};
static const u8 DB_SQL_ESQUEMA_46[] = {
#embed "db_esquema_46.sql"
};
static const u8 DB_SQL_ESQUEMA_47[] = {
#embed "db_esquema_47.sql"
};
static const u8 DB_SQL_ESQUEMA_48[] = {
#embed "db_esquema_48.sql"
};
static const u8 DB_SQL_ESQUEMA_49[] = {
#embed "db_esquema_49.sql"
};
static const u8 DB_SQL_ESQUEMA_50[] = {
#embed "db_esquema_50.sql"
};
static const u8 DB_SQL_ESQUEMA_51[] = {
#embed "db_esquema_51.sql"
};
static const u8 DB_SQL_ESQUEMA_52[] = {
#embed "db_esquema_52.sql"
};
static const u8 DB_SQL_ESQUEMA_53[] = {
#embed "db_esquema_53.sql"
};
static const u8 DB_SQL_ESQUEMA_54[] = {
#embed "db_esquema_54.sql"
};
static const u8 DB_SQL_ESQUEMA_55[] = {
#embed "db_esquema_55.sql"
};
static const u8 DB_SQL_ESQUEMA_56[] = {
#embed "db_esquema_56.sql"
};
static const u8 DB_SQL_ESQUEMA_57[] = {
#embed "db_esquema_57.sql"
};
static const u8 DB_SQL_ESQUEMA_58[] = {
#embed "db_esquema_58.sql"
};
static const u8 DB_SQL_ESQUEMA_59[] = {
#embed "db_esquema_59.sql"
};
static const u8 DB_SQL_ESQUEMA_60[] = {
#embed "db_esquema_60.sql"
};
static const u8 DB_SQL_ESQUEMA_61[] = {
#embed "db_esquema_61.sql"
};
static const u8 DB_SQL_ESQUEMA_62[] = {
#embed "db_esquema_62.sql"
};
static const u8 DB_SQL_ESQUEMA_63[] = {
#embed "db_esquema_63.sql"
};
static const u8 DB_SQL_ESQUEMA_64[] = {
#embed "db_esquema_64.sql"
};
// O esquema base (D5): o banco novo na versão DB_BASE_VERSION numa transação, gerado da cadeia por
// scripts/consolidar_esquema.py (test_esquema_base confere que os dois bancos são o mesmo).
static const u8 DB_SQL_ESQUEMA_BASE[] = {
#embed "db_esquema_base.sql"
};
#define DB_BASE_VERSION 50

// Migrações: a de índice i leva o banco da versão i para a i + 1, e cada arquivo termina gravando
// a versão nova em PRAGMA user_version. Uma migração publicada nunca muda; mudança de esquema
// entra como arquivo novo no fim do vetor.
static const Str8 DB_MIGRATIONS[] = {
    {DB_SQL_ESQUEMA_1, sizeof(DB_SQL_ESQUEMA_1)},   {DB_SQL_ESQUEMA_2, sizeof(DB_SQL_ESQUEMA_2)},
    {DB_SQL_ESQUEMA_3, sizeof(DB_SQL_ESQUEMA_3)},   {DB_SQL_ESQUEMA_4, sizeof(DB_SQL_ESQUEMA_4)},
    {DB_SQL_ESQUEMA_5, sizeof(DB_SQL_ESQUEMA_5)},   {DB_SQL_ESQUEMA_6, sizeof(DB_SQL_ESQUEMA_6)},
    {DB_SQL_ESQUEMA_7, sizeof(DB_SQL_ESQUEMA_7)},   {DB_SQL_ESQUEMA_8, sizeof(DB_SQL_ESQUEMA_8)},
    {DB_SQL_ESQUEMA_9, sizeof(DB_SQL_ESQUEMA_9)},   {DB_SQL_ESQUEMA_10, sizeof(DB_SQL_ESQUEMA_10)},
    {DB_SQL_ESQUEMA_11, sizeof(DB_SQL_ESQUEMA_11)}, {DB_SQL_ESQUEMA_12, sizeof(DB_SQL_ESQUEMA_12)},
    {DB_SQL_ESQUEMA_13, sizeof(DB_SQL_ESQUEMA_13)}, {DB_SQL_ESQUEMA_14, sizeof(DB_SQL_ESQUEMA_14)},
    {DB_SQL_ESQUEMA_15, sizeof(DB_SQL_ESQUEMA_15)}, {DB_SQL_ESQUEMA_16, sizeof(DB_SQL_ESQUEMA_16)},
    {DB_SQL_ESQUEMA_17, sizeof(DB_SQL_ESQUEMA_17)}, {DB_SQL_ESQUEMA_18, sizeof(DB_SQL_ESQUEMA_18)},
    {DB_SQL_ESQUEMA_19, sizeof(DB_SQL_ESQUEMA_19)}, {DB_SQL_ESQUEMA_20, sizeof(DB_SQL_ESQUEMA_20)},
    {DB_SQL_ESQUEMA_21, sizeof(DB_SQL_ESQUEMA_21)}, {DB_SQL_ESQUEMA_22, sizeof(DB_SQL_ESQUEMA_22)},
    {DB_SQL_ESQUEMA_23, sizeof(DB_SQL_ESQUEMA_23)}, {DB_SQL_ESQUEMA_24, sizeof(DB_SQL_ESQUEMA_24)},
    {DB_SQL_ESQUEMA_25, sizeof(DB_SQL_ESQUEMA_25)}, {DB_SQL_ESQUEMA_26, sizeof(DB_SQL_ESQUEMA_26)},
    {DB_SQL_ESQUEMA_27, sizeof(DB_SQL_ESQUEMA_27)}, {DB_SQL_ESQUEMA_28, sizeof(DB_SQL_ESQUEMA_28)},
    {DB_SQL_ESQUEMA_29, sizeof(DB_SQL_ESQUEMA_29)}, {DB_SQL_ESQUEMA_30, sizeof(DB_SQL_ESQUEMA_30)},
    {DB_SQL_ESQUEMA_31, sizeof(DB_SQL_ESQUEMA_31)}, {DB_SQL_ESQUEMA_32, sizeof(DB_SQL_ESQUEMA_32)},
    {DB_SQL_ESQUEMA_33, sizeof(DB_SQL_ESQUEMA_33)}, {DB_SQL_ESQUEMA_34, sizeof(DB_SQL_ESQUEMA_34)},
    {DB_SQL_ESQUEMA_35, sizeof(DB_SQL_ESQUEMA_35)}, {DB_SQL_ESQUEMA_36, sizeof(DB_SQL_ESQUEMA_36)},
    {DB_SQL_ESQUEMA_37, sizeof(DB_SQL_ESQUEMA_37)}, {DB_SQL_ESQUEMA_38, sizeof(DB_SQL_ESQUEMA_38)},
    {DB_SQL_ESQUEMA_39, sizeof(DB_SQL_ESQUEMA_39)}, {DB_SQL_ESQUEMA_40, sizeof(DB_SQL_ESQUEMA_40)},
    {DB_SQL_ESQUEMA_41, sizeof(DB_SQL_ESQUEMA_41)}, {DB_SQL_ESQUEMA_42, sizeof(DB_SQL_ESQUEMA_42)},
    {DB_SQL_ESQUEMA_43, sizeof(DB_SQL_ESQUEMA_43)}, {DB_SQL_ESQUEMA_44, sizeof(DB_SQL_ESQUEMA_44)},
    {DB_SQL_ESQUEMA_45, sizeof(DB_SQL_ESQUEMA_45)}, {DB_SQL_ESQUEMA_46, sizeof(DB_SQL_ESQUEMA_46)},
    {DB_SQL_ESQUEMA_47, sizeof(DB_SQL_ESQUEMA_47)}, {DB_SQL_ESQUEMA_48, sizeof(DB_SQL_ESQUEMA_48)},
    {DB_SQL_ESQUEMA_49, sizeof(DB_SQL_ESQUEMA_49)}, {DB_SQL_ESQUEMA_50, sizeof(DB_SQL_ESQUEMA_50)},
    {DB_SQL_ESQUEMA_51, sizeof(DB_SQL_ESQUEMA_51)}, {DB_SQL_ESQUEMA_52, sizeof(DB_SQL_ESQUEMA_52)},
    {DB_SQL_ESQUEMA_53, sizeof(DB_SQL_ESQUEMA_53)}, {DB_SQL_ESQUEMA_54, sizeof(DB_SQL_ESQUEMA_54)},
    {DB_SQL_ESQUEMA_55, sizeof(DB_SQL_ESQUEMA_55)}, {DB_SQL_ESQUEMA_56, sizeof(DB_SQL_ESQUEMA_56)},
    {DB_SQL_ESQUEMA_57, sizeof(DB_SQL_ESQUEMA_57)}, {DB_SQL_ESQUEMA_58, sizeof(DB_SQL_ESQUEMA_58)},
    {DB_SQL_ESQUEMA_59, sizeof(DB_SQL_ESQUEMA_59)}, {DB_SQL_ESQUEMA_60, sizeof(DB_SQL_ESQUEMA_60)},
    {DB_SQL_ESQUEMA_61, sizeof(DB_SQL_ESQUEMA_61)}, {DB_SQL_ESQUEMA_62, sizeof(DB_SQL_ESQUEMA_62)},
    {DB_SQL_ESQUEMA_63, sizeof(DB_SQL_ESQUEMA_63)}, {DB_SQL_ESQUEMA_64, sizeof(DB_SQL_ESQUEMA_64)},
};

#define DB_SCHEMA_VERSION ((i64) ARRAY_COUNT(DB_MIGRATIONS))
static_assert(DB_BASE_VERSION <= ARRAY_COUNT(DB_MIGRATIONS), "o base é de uma versão da cadeia");

// O esquema que uma abertura aplica: DB_MIGRATIONS, com o base para um banco novo. Os testes
// acrescentam migrações de ensaio depois da última, para exercitar o executor, e montam bancos de
// versões antigas só pela cadeia (tests/test_db.c).
typedef struct Db_Schema {
    const Str8 *migrations;
    i64 count; // a versão do esquema em dia
    // O banco novo (versão 0) nasce do base, que o leva direto à `base_version`, e recebe só as
    // migrações depois dela. Vazio, ou um base além de `count`: a cadeia inteira.
    Str8 base;
    i64 base_version;
} Db_Schema;

// O aviso de andamento da abertura (Db_OpenOptions.progress; nulo = nenhum).
typedef struct Db_OpenWatch {
    Db_OpenProgress *progress;
    void *user;
} Db_OpenWatch;

static void db_open_report(const Db_OpenWatch *watch, u32 done, u32 total)
{
    if (watch != nullptr && watch->progress != nullptr) {
        watch->progress(watch->user, done, total);
    }
}

// ---- Integridade -----------------------------------------------------------------------------

// O arquivo do banco de `conn` lido antes em sequência (file_preload): quem lê o banco inteiro
// (quick_check, VACUUM INTO) vai página a página, fora de ordem, e a frio isso espera o disco a
// cada página. Um banco em memória não tem arquivo.
static void db_preload(sqlite3 *conn, Arena *arena)
{
    const char *name = sqlite3_db_filename(conn, "main");
    if (name != nullptr && name[0] != 0) {
        file_preload(arena, str8_cstr(name));
    }
}

// PRAGMA quick_check: lê o arquivo inteiro (cerca de 0,5 s num banco de 130 MB) e confere a
// estrutura das páginas, a ordem das chaves e as restrições NOT NULL e CHECK. Um banco corrompido
// é recusado antes de qualquer escrita, que poderia piorar o estrago.
static bool db_quick_check(Db *db, Arena *arena, const char *context, Str8 *error)
{
    db_preload(db->conn, arena);
    sqlite3_stmt *stmt = db_prepare(db->conn, arena, "PRAGMA quick_check(1)", context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(db->conn, arena, rc, context, error);
    } else {
        Str8 result = db_excerpt(db_column_view(stmt, 0));
        if (!str8_equal(result, S8("ok"))) {
            db->failure = DB_FAILURE_DATABASE;
            ok = db_fail(arena, error, "%s: o arquivo do banco está corrompido (%.*s)", context,
                         (int) result.len, (const char *) result.data);
        }
    }
    sqlite3_finalize(stmt);
    return ok;
}

// PRAGMA foreign_key_check: a primeira linha que aponta para um registro que não existe, descrita
// em `orphan` ("crono_bloco_item → crono_bloco"); vazio quando não há nenhuma.
static bool db_foreign_key_orphan(sqlite3 *conn, Arena *arena, const char *context, Str8 *orphan,
                                  Str8 *error)
{
    *orphan = (Str8) {};
    sqlite3_stmt *stmt =
        db_prepare(conn, arena, "SELECT \"table\", parent FROM pragma_foreign_key_check LIMIT 1",
                   context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        Str8 table = db_excerpt(db_column_view(stmt, 0));
        Str8 parent = db_excerpt(db_column_view(stmt, 1));
        *orphan = str8_fmt(arena, "%.*s → %.*s", (int) table.len, (const char *) table.data,
                           (int) parent.len, (const char *) parent.data);
    }
    bool ok =
        rc == SQLITE_ROW || rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

bool db_verify(Db *db, Arena *arena, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao conferir o banco";
    // Uma transação de leitura: as duas conferências veem o mesmo retrato do banco.
    if (!db_exec(db->conn, arena, "BEGIN", context, error)) {
        return false;
    }
    Str8 orphan = {};
    bool ok = db_quick_check(db, arena, context, error) &&
              db_foreign_key_orphan(db->conn, arena, context, &orphan, error);
    db_rollback(db->conn);
    if (ok && orphan.len > 0) {
        db->failure = DB_FAILURE_DATABASE;
        ok = db_fail(arena, error,
                     "%s: há uma linha que aponta para um registro que não existe (%.*s)", context,
                     (int) orphan.len, (const char *) orphan.data);
    }
    return ok;
}

// ---- Cópia de segurança antes de migrar ------------------------------------------------------ D2
// (brain/API/banco-de-dados.md, "O arquivo"): antes da primeira migração pendente, com a trava de
// escrita presa, o banco vira uma cópia em <pasta do banco>/backup/<nome>-v<versão>-<instante>.db
// (<nome>: o do arquivo, sem o .db), e só as cópias automáticas mais novas do mesmo banco ficam
// (DB_BACKUP_KEEP, DB_BACKUP_BUDGET). Qualquer outro nome na pasta (as cópias feitas à mão) nunca é
// tocado. Sem espaço no disco para a cópia, ela não começa (nem a migração).

// A pasta (sem o separador do fim), o nome do arquivo e o separador de `path`, um caminho absoluto
// (o do SQLite; no Windows, com '\').
static void db_path_split(Str8 path, Str8 *dir, Str8 *name, u8 *separator)
{
    u64 cut = path.len;
    for (u64 i = path.len; i > 0; i--) {
        if (path.data[i - 1] == '/' || path.data[i - 1] == '\\') {
            cut = i - 1;
            break;
        }
    }
    bool found = cut < path.len;
    *separator = found ? path.data[cut] : (u8) '/';
    *dir = found ? str8_prefix(path, cut) : S8(".");
    *name = found ? str8_skip(path, cut + 1) : path;
}

// Só dígitos ASCII, entre 1 e `max` deles.
static bool db_digits(Str8 text, u64 max)
{
    if (text.len == 0 || text.len > max) {
        return false;
    }
    for (u64 i = 0; i < text.len; i++) {
        if (text.data[i] < '0' || text.data[i] > '9') {
            return false;
        }
    }
    return true;
}

// `name` é uma cópia automática de `stem` ("<stem>-v<versão>-<AAAAMMDD>-<HHMMSS>.db")? Se é, o
// instante ("AAAAMMDD-HHMMSS", que ordena como texto) vai para `stamp`.
static bool db_backup_stamp(Str8 name, Str8 stem, Str8 *stamp)
{
    const u64 stamp_len = 15; // "AAAAMMDD-HHMMSS"
    if (!str8_starts_with(name, stem) || !str8_ends_with(name, S8(".db"))) {
        return false;
    }
    Str8 rest = str8_chop(str8_skip(name, stem.len), 3); // "-v17-20261122-013000"
    if (rest.len < 2 + 1 + 1 + stamp_len || !str8_starts_with(rest, S8("-v")) ||
        rest.data[rest.len - stamp_len - 1] != '-') {
        return false;
    }
    Str8 version = str8_substr(rest, 2, rest.len - stamp_len - 1);
    *stamp = str8_skip(rest, rest.len - stamp_len);
    return db_digits(version, 9) && db_digits(str8_prefix(*stamp, 8), 8) && stamp->data[8] == '-' &&
           db_digits(str8_skip(*stamp, 9), 6);
}

// Apaga as cópias automáticas de `stem` em `dir` além das que ficam (as mais novas: no máximo
// DB_BACKUP_KEEP e, somadas, DB_BACKUP_BUDGET vezes a mais nova, que fica sempre), com o -wal, o
// -shm e o -journal de cada uma (se alguém a abriu), e o .tmp de uma cópia interrompida pela metade
// (com a trava de escrita presa, nenhuma outra cópia deste banco está em andamento). Uma falha aqui
// não desfaz a cópia nova: fica no log.
static void db_backup_rotate(Arena *arena, Str8 dir, u8 separator, Str8 stem)
{
    TempArena scratch = scratch_begin(&arena, 1);
    Str8List names = {};
    Str8 reason = {};
    if (!file_list_dir(scratch.arena, dir, &names, &reason)) {
        LOG_WARN("banco: não foi possível listar as cópias em \"%.*s\" (%.*s)", (int) dir.len,
                 (const char *) dir.data, (int) reason.len, (const char *) reason.data);
        scratch_end(scratch);
        return;
    }
    // As cópias de `stem` com o instante, da mais nova para a mais velha (inserção: são poucas), e
    // os nomes a apagar.
    Str8 *found = PUSH_ARRAY(scratch.arena, Str8, names.count);
    Str8 *stamps = PUSH_ARRAY(scratch.arena, Str8, names.count);
    u64 count = 0;
    Str8List doomed = {};
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 stamp = {};
        if (str8_ends_with(n->string, S8(".tmp")) &&
            db_backup_stamp(str8_chop(n->string, 4), stem, &stamp)) {
            str8_list_push(scratch.arena, &doomed, n->string);
            continue;
        }
        if (!db_backup_stamp(n->string, stem, &stamp)) {
            continue;
        }
        u64 at = count++;
        while (at > 0 && memcmp(stamps[at - 1].data, stamp.data, stamp.len) < 0) {
            stamps[at] = stamps[at - 1];
            found[at] = found[at - 1];
            at--;
        }
        stamps[at] = stamp;
        found[at] = n->string;
    }
    static const char *const suffixes[] = {"", "-wal", "-shm", "-journal"};
    u64 budget = 0;
    u64 total = 0;
    for (u64 i = 0; i < count; i++) {
        FileInfo info = {};
        Str8 path = str8_fmt(scratch.arena, "%.*s%c%.*s", (int) dir.len, (const char *) dir.data,
                             separator, (int) found[i].len, (const char *) found[i].data);
        u64 size = file_info(scratch.arena, path, &info, &reason) ? info.size : 0;
        if (i == 0) {
            budget = size * DB_BACKUP_BUDGET;
        }
        total += size;
        if (i == 0 || (i < DB_BACKUP_KEEP && total <= budget)) {
            continue; // fica
        }
        for (u32 s = 0; s < ARRAY_COUNT(suffixes); s++) {
            str8_list_push(scratch.arena, &doomed,
                           str8_fmt(scratch.arena, "%.*s%s", (int) found[i].len,
                                    (const char *) found[i].data, suffixes[s]));
        }
    }
    for (Str8Node *n = doomed.first; n != nullptr; n = n->next) {
        Str8 path = str8_fmt(scratch.arena, "%.*s%c%.*s", (int) dir.len, (const char *) dir.data,
                             separator, (int) n->string.len, (const char *) n->string.data);
        if (!file_delete(scratch.arena, path, &reason)) {
            LOG_WARN("banco: não foi possível apagar a cópia velha \"%.*s\" (%.*s)", (int) path.len,
                     (const char *) path.data, (int) reason.len, (const char *) reason.data);
        }
    }
    scratch_end(scratch);
}

// A cópia do banco `file` (o caminho do SQLite) na versão `version`, feita com a trava de escrita
// presa pela conexão principal: uma segunda conexão, só de leitura, faz o VACUUM INTO (que não roda
// dentro de uma transação) num arquivo .tmp, gravado até o disco (synchronous=FULL na conexão da
// cópia, que o VACUUM INTO herda) e renomeado para o nome final só depois de completo (a troca de
// nome também vai ao disco: file_rename).
static bool db_backup(Db *db, Arena *arena, Str8 file, i64 version, const char *outer, Str8 *error)
{
    TempArena scratch = scratch_begin(&arena, 1);
    // "erro ao abrir o banco "...": não foi possível copiar o banco antes de atualizá-lo: <motivo>"
    const char *context = str8_to_cstr(
        scratch.arena,
        str8_fmt(scratch.arena, "%s: não foi possível copiar o banco antes de atualizá-lo", outer));
    Str8 dir = {};
    Str8 name = {};
    u8 separator = '/';
    db_path_split(file, &dir, &name, &separator);
    Str8 stem = str8_ends_with(name, S8(".db")) ? str8_chop(name, 3) : name;
    Str8 backup_dir =
        str8_fmt(scratch.arena, "%.*s%cbackup", (int) dir.len, (const char *) dir.data, separator);
    Str8 reason = {};
    bool ok = file_make_dirs(scratch.arena, backup_dir, &reason);
    if (!ok) {
        db->failure = DB_FAILURE_DATABASE;
        db_fail(arena, error, "%s: a pasta \"%.*s\" não pôde ser criada (%.*s)", context,
                (int) backup_dir.len, (const char *) backup_dir.data, (int) reason.len,
                (const char *) reason.data);
    }
    // O instante do nome, em hora local (como todos os instantes do banco).
    Str8 stamp = {};
    sqlite3_stmt *stmt =
        ok ? db_prepare(db->conn, arena, "SELECT strftime('%Y%m%d-%H%M%S', 'now', 'localtime')",
                        context, error)
           : nullptr;
    ok = stmt != nullptr;
    if (ok) {
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_ROW || db_fail_sqlite(db->conn, arena, rc, context, error);
        stamp = ok ? str8_copy(scratch.arena, db_column_view(stmt, 0)) : (Str8) {};
        sqlite3_finalize(stmt);
    }
    if (ok && stamp.len != 15) { // um relógio fora dos anos 0 a 9999
        db->failure = DB_FAILURE_DATABASE;
        ok = db_fail(arena, error, "%s: o relógio do sistema não dá um instante válido", context);
    }
    Str8 final = str8_fmt(scratch.arena, "%.*s%c%.*s-v%lld-%.*s.db", (int) backup_dir.len,
                          (const char *) backup_dir.data, separator, (int) stem.len,
                          (const char *) stem.data, (long long) version, (int) stamp.len,
                          (const char *) stamp.data);
    Str8 temporary =
        str8_fmt(scratch.arena, "%.*s.tmp", (int) final.len, (const char *) final.data);

    // O espaço: a cópia tem o tamanho das páginas em uso (o VACUUM INTO deixa as livres de fora).
    // Um disco que não diz quanto tem livre não impede a cópia (o VACUUM INTO falha sozinho se
    // faltar).
    if (ok) {
        sqlite3_stmt *size = db_prepare(
            db->conn, arena,
            "SELECT (p.page_count - f.freelist_count) * s.page_size FROM pragma_page_count AS p, "
            "pragma_freelist_count AS f, pragma_page_size AS s",
            context, error);
        ok = size != nullptr;
        u64 need = 0;
        if (ok) {
            int rc = sqlite3_step(size);
            ok = rc == SQLITE_ROW || db_fail_sqlite(db->conn, arena, rc, context, error);
            need = ok ? (u64) MAX(sqlite3_column_int64(size, 0), 0) : 0;
            sqlite3_finalize(size);
        }
        u64 free = 0;
        need += need / 10u + DB_BACKUP_SPARE;
        if (ok && file_disk_free(scratch.arena, backup_dir, &free, &reason) && free < need) {
            db->failure = DB_FAILURE_DATABASE;
            ok = db_fail(arena, error,
                         "%s: o disco tem %llu MB livres e a cópia precisa de %llu MB; libere "
                         "espaço e abra de novo",
                         context, (unsigned long long) (free / MB(1)),
                         (unsigned long long) ((need + MB(1) - 1u) / MB(1)));
        }
    }

    // O VACUUM INTO recusa um destino que já existe: o .tmp de uma cópia interrompida no mesmo
    // segundo sai antes.
    if (ok && !file_delete(scratch.arena, temporary, &reason)) {
        db->failure = DB_FAILURE_DATABASE;
        ok = db_fail(arena, error, "%s: a cópia interrompida \"%.*s\" não pôde ser apagada (%.*s)",
                     context, (int) temporary.len, (const char *) temporary.data, (int) reason.len,
                     (const char *) reason.data);
    }
    sqlite3 *reader = nullptr;
    if (ok) {
        int rc = sqlite3_open_v2(str8_to_cstr(scratch.arena, file), &reader,
                                 SQLITE_OPEN_READONLY | SQLITE_OPEN_EXRESCODE, nullptr);
        if (rc == SQLITE_OK) {
            // Os erros desta conexão também contam como do banco (db_last_failure).
            rc = sqlite3_set_clientdata(reader, DB_CLIENT_DATA, db, nullptr);
        }
        if (rc == SQLITE_OK) {
            rc = sqlite3_busy_timeout(reader, db->role == DB_ROLE_TOOL ? DB_BUSY_TIMEOUT_TOOL_MS
                                                                       : DB_BUSY_TIMEOUT_APP_MS);
        }
        ok = rc == SQLITE_OK || db_fail_sqlite(reader, arena, rc, context, error);
    }
    ok = ok && db_exec(reader, arena, "PRAGMA synchronous = FULL", context, error);
    if (ok) {
        db_preload(reader, arena);
        sqlite3_stmt *vacuum = db_prepare(reader, arena, "VACUUM INTO ?1", context, error);
        ok = vacuum != nullptr;
        if (ok) {
            db_bind_text(vacuum, 1, temporary);
            int rc = sqlite3_step(vacuum);
            ok = rc == SQLITE_DONE || db_fail_sqlite(reader, arena, rc, context, error);
            sqlite3_finalize(vacuum);
        }
    }
    (void) sqlite3_close(reader); // aceita nullptr; nenhuma instrução fica aberta
    if (ok && !file_rename(scratch.arena, temporary, final, &reason)) {
        db->failure = DB_FAILURE_DATABASE;
        ok = db_fail(arena, error, "%s: a cópia \"%.*s\" não pôde ser gravada (%.*s)", context,
                     (int) final.len, (const char *) final.data, (int) reason.len,
                     (const char *) reason.data);
    }
    if (!ok) {
        Str8 ignored = {};
        (void) file_delete(scratch.arena, temporary, &ignored);
    } else {
        LOG_INFO("banco: cópia de segurança antes de migrar: %.*s", (int) final.len,
                 (const char *) final.data);
        db_backup_rotate(scratch.arena, backup_dir, separator, stem);
    }
    scratch_end(scratch);
    return ok;
}

// ---- Migrações -------------------------------------------------------------------------------

// Antes da primeira migração pendente de um banco em arquivo que já tinha esquema, com a trava de
// escrita presa: o arquivo inteiro conferido (se a abertura ainda não conferiu: `checked`), nenhuma
// linha apontando para um registro que não existe (um banco mexido por fora, com as chaves
// desligadas, não migra; e a conferência depois de cada migração só acusa o que ela fez) e a cópia.
static bool db_migrate_prepare(Db *db, Arena *arena, Str8 file, i64 version, bool checked,
                               const char *context, Str8 *error)
{
    Str8 orphan = {};
    if ((!checked && !db_quick_check(db, arena, context, error)) ||
        !db_foreign_key_orphan(db->conn, arena, context, &orphan, error)) {
        return false;
    }
    if (orphan.len > 0) {
        db->failure = DB_FAILURE_DATABASE;
        return db_fail(arena, error,
                       "%s: o banco já tem uma linha que aponta para um registro que não existe "
                       "(%.*s); a migração %lld não foi aplicada",
                       context, (int) orphan.len, (const char *) orphan.data,
                       (long long) version + 1);
    }
    return db_backup(db, arena, file, version, context, error);
}

// As migrações pendentes, com as chaves estrangeiras já desligadas: uma transação cada, com a
// versão relida dentro dela (outro processo pode ter migrado o mesmo arquivo nesse meio-tempo; ele
// espera a trava, e o segundo a chegar não acha mais nada a fazer). Antes da primeira,
// db_migrate_prepare (num banco em arquivo que já tinha esquema). No fim de cada uma, nenhuma linha
// pode apontar para um registro que não existe: senão ela é desfeita inteira. A versão vem do
// arquivo: fora da faixa é erro, nunca índice fora do vetor.
static bool db_migrate_pending(Db *db, Arena *arena, const Db_Schema *schema, Str8 file,
                               bool checked, const char *context, Str8 *error,
                               const Db_OpenWatch *watch, u32 total, i64 start)
{
    sqlite3 *conn = db->conn;
    bool first = true;
    for (;;) {
        i64 version = 0;
        if (!db_begin_write(conn, arena, context, error)) {
            return false;
        }
        if (!db_query_i64(conn, arena, "PRAGMA user_version", context, &version, error)) {
            db_rollback(conn);
            return false;
        }
        if (version < 0 || version > schema->count) {
            db_rollback(conn);
            db->failure = DB_FAILURE_DATABASE;
            return version < 0
                       ? db_fail(arena, error,
                                 "%s: o banco tem uma versão de esquema inválida (%lld)", context,
                                 (long long) version)
                       : db_fail(arena, error,
                                 "%s: o banco foi atualizado por uma versão mais nova do MentorIA "
                                 "(esquema %lld; este programa lê até o %lld)",
                                 context, (long long) version, (long long) schema->count);
        }
        if (version == schema->count) { // em dia (ou outro processo migrou primeiro)
            db_rollback(conn);
            return true;
        }
        if (first && file.len > 0 && version > 0 &&
            !db_migrate_prepare(db, arena, file, version, checked, context, error)) {
            db_rollback(conn);
            return false;
        }
        first = false;
        bool base = version == 0 && schema->base.len > 0 && schema->base_version <= schema->count;
        i64 expected = base ? schema->base_version : version + 1;
        i64 migrated = 0;
        Str8 orphan = {};
        if (!db_run_script(conn, arena, base ? schema->base : schema->migrations[version],
                           (Str8) {}, (Str8) {}, context, nullptr, error) ||
            !db_query_i64(conn, arena, "PRAGMA user_version", context, &migrated, error) ||
            !db_foreign_key_orphan(conn, arena, context, &orphan, error)) {
            db_rollback(conn);
            return false;
        }
        // Toda migração (e o base) termina gravando a versão nova; o contrário é arquivo
        // adulterado.
        if (migrated != expected) {
            db_rollback(conn);
            db->failure = DB_FAILURE_DATABASE;
            return base ? db_fail(arena, error,
                                  "%s: o esquema base não gravou a versão dele (%lld, e não %lld)",
                                  context, (long long) migrated, (long long) expected)
                        : db_fail(arena, error,
                                  "%s: a migração %lld não gravou a versão nova (%lld)", context,
                                  (long long) expected, (long long) migrated);
        }
        if (orphan.len > 0) {
            db_rollback(conn);
            db->failure = DB_FAILURE_DATABASE;
            return db_fail(arena, error,
                           "%s: a migração %lld deixaria uma linha apontando para um registro que "
                           "não existe (%.*s) e foi desfeita",
                           context, (long long) expected, (int) orphan.len,
                           (const char *) orphan.data);
        }
        if (!db_commit(conn, arena, context, error)) {
            return false;
        }
        db_open_report(watch, MIN(total, 1u + (u32) (migrated - start)), total);
    }
}

// O banco novo em memória já migrado, guardado na primeira vez em que um é criado: os seguintes o
// recebem pronto (sqlite3_deserialize) em vez de refazer as migrações, que custam 0,2 s no release
// e 0,7 s com os sanitizers a cada banco (os testes e o headless criam centenas). Só para o esquema
// do programa (os testes de migração usam outros). A imagem vem do SQLite e fica até o fim do
// processo: é memória do SQLite, a exceção às arenas. O trinco guarda só o ponteiro, nunca uma
// migração inteira.
static unsigned char *db_template_image;
static sqlite3_int64 db_template_size;
static atomic_flag db_template_lock = ATOMIC_FLAG_INIT;

static void db_template_acquire(void)
{
    while (atomic_flag_test_and_set_explicit(&db_template_lock, memory_order_acquire)) {
    }
}

static void db_template_release(void)
{
    atomic_flag_clear_explicit(&db_template_lock, memory_order_release);
}

static bool db_template_schema(const Db_Schema *schema)
{
    return schema->migrations == DB_MIGRATIONS && schema->count == DB_SCHEMA_VERSION &&
           schema->base.data == DB_SQL_ESQUEMA_BASE;
}

// Põe a imagem guardada no banco novo em memória; false se ainda não há imagem (ou o SQLite
// recusou: quem chama migra do jeito de sempre).
static bool db_template_load(Db *db)
{
    db_template_acquire();
    sqlite3_int64 size = db_template_size;
    unsigned char *copy =
        db_template_image != nullptr ? sqlite3_malloc64((sqlite3_uint64) size) : nullptr;
    if (copy != nullptr) {
        memcpy(copy, db_template_image, (size_t) size);
    }
    db_template_release();
    if (copy == nullptr) {
        return false;
    }
    return sqlite3_deserialize(db->conn, "main", copy, size, size,
                               SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE) ==
           SQLITE_OK;
}

// Guarda o banco recém-migrado em memória como a imagem dos próximos (a primeira vez basta).
static void db_template_save(Db *db)
{
    sqlite3_int64 size = 0;
    unsigned char *image = sqlite3_serialize(db->conn, "main", &size, 0);
    if (image == nullptr) {
        return;
    }
    db_template_acquire();
    if (db_template_image == nullptr) {
        db_template_image = image;
        db_template_size = size;
        image = nullptr;
    }
    db_template_release();
    sqlite3_free(image);
}

// Aplica as migrações pendentes. `version` é a que db_check_file leu: com o esquema em dia, nada é
// escrito e a trava de escrita nem é pedida (abrir o banco não espera outro processo que esteja
// gravando, como uma importação). `file` é o caminho do banco em arquivo (vazio: em memória).
static bool db_migrate(Db *db, Arena *arena, const Db_Schema *schema, i64 version, Str8 file,
                       bool checked, const char *context, Str8 *error, const Db_OpenWatch *watch)
{
    // As etapas: o arquivo conferido e uma por migração pendente.
    u32 total =
        1u + (version >= 0 && version < schema->count ? (u32) (schema->count - version) : 0u);
    db_open_report(watch, 1, total);
    if (version == schema->count) {
        return true;
    }
    bool fresh = file.len == 0 && version == 0 && db_template_schema(schema);
    if (fresh && db_template_load(db)) {
        // O andamento é o mesmo de migrar, passo a passo (a barra da abertura).
        for (u32 step = 2; step <= total; step++) {
            db_open_report(watch, step, total);
        }
        return true;
    }
    // Com as chaves estrangeiras desligadas (o PRAGMA não faz nada dentro de uma transação, por
    // isso vem antes do BEGIN), reconstruir uma tabela-pai, o jeito do SQLite de mudar uma
    // restrição, não apaga as filhas em cascata. A conferência no fim de cada migração devolve a
    // regra.
    if (!db_exec(db->conn, arena, "PRAGMA foreign_keys = OFF", context, error)) {
        return false;
    }
    // Uma migração não é mudança de ninguém: os gatilhos do diário calam.
    db->quiet++;
    bool ok =
        db_migrate_pending(db, arena, schema, file, checked, context, error, watch, total, version);
    db->quiet--;
    // Religadas também depois de uma falha (a transação já foi desfeita), sem perder o motivo dela.
    Str8 ignored = {};
    if (!db_exec(db->conn, arena, "PRAGMA foreign_keys = ON", context, ok ? error : &ignored)) {
        ok = false;
    }
    if (ok && fresh) {
        db_template_save(db);
    }
    return ok;
}

// Confere, sem escrever nada, que o arquivo é um banco do Concurseiro (ou um arquivo vazio, que
// vira um) de versão que este programa entende. A versão do esquema vai para `version`. O arquivo
// inteiro só é lido (db_quick_check) antes de migrar, depois de um fechamento sujo do app ou a
// pedido (db_verify): a abertura comum não paga por isso.
static bool db_check_file(Db *db, Arena *arena, const char *context, i64 schema_version,
                          i64 *version, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "SELECT (SELECT application_id FROM pragma_application_id), "
                                    "(SELECT user_version FROM pragma_user_version), "
                                    "(SELECT count(*) FROM sqlite_schema)",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
        return false;
    }
    i64 application_id = sqlite3_column_int64(stmt, 0);
    *version = sqlite3_column_int64(stmt, 1);
    i64 objects = sqlite3_column_int64(stmt, 2);
    sqlite3_finalize(stmt);

    bool empty = application_id == 0 && *version == 0 && objects == 0;
    if (!empty && application_id != DB_APPLICATION_ID) {
        return db_fail(arena, error, "%s: o arquivo é um banco SQLite de outro programa", context);
    }
    if (*version < 0) { // PRAGMA user_version é um inteiro de 32 bits com sinal, do arquivo
        return db_fail(arena, error, "%s: o banco tem uma versão de esquema inválida (%lld)",
                       context, (long long) *version);
    }
    if (*version > schema_version) {
        return db_fail(arena, error,
                       "%s: o banco é de uma versão mais nova do MentorIA (esquema %lld; este "
                       "programa lê até o %lld)",
                       context, (long long) *version, (long long) schema_version);
    }
    return true;
}

// A marca de fechamento sujo (db_mark_open) está no banco?
static bool db_mark_present(Db *db, Arena *arena, const char *context, bool *present, Str8 *error)
{
    i64 count = 0;
    bool ok = db_query_i64(db->conn, arena,
                           "SELECT count(*) FROM configuracao WHERE chave = '" DB_MARK_KEY "'",
                           context, &count, error);
    *present = ok && count > 0;
    return ok;
}

// Registram youtube_id e link_problema (em db_material.c) e arquivo_problema e markdown_imagens (em
// db_nota.c) na conexão.
static bool db_material_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error);
static bool db_note_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error);
static bool db_journal_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error);
static bool db_reading_register(sqlite3 *conn, Arena *arena, const char *context, Str8 *error);

// Configura a conexão e prepara o arquivo. Nada é escrito antes de db_check_file aprovar e, depois
// de um fechamento sujo do app, de o arquivo inteiro ser conferido.
static bool db_setup(Db *db, Arena *arena, const char *context, const Db_Schema *schema,
                     Str8 *error, const Db_OpenWatch *watch)
{
    sqlite3 *conn = db->conn;
    int rc = sqlite3_set_clientdata(conn, DB_CLIENT_DATA, db, nullptr);
    if (rc == SQLITE_OK) {
        // A espera da abertura; o app volta à dele no fim (db_open_schema).
        rc = sqlite3_busy_timeout(conn, db->role == DB_ROLE_TOOL ? DB_BUSY_TIMEOUT_TOOL_MS
                                                                 : DB_BUSY_TIMEOUT_OPEN_MS);
    }
    if (rc != SQLITE_OK) {
        return db_fail_sqlite(conn, arena, rc, context, error);
    }
    if (!db_material_register(conn, arena, context, error) ||
        !db_note_register(conn, arena, context, error) ||
        !db_journal_register(conn, arena, context, error) ||
        !db_reading_register(conn, arena, context, error)) {
        return false;
    }
    // Por conexão: chaves estrangeiras (desligadas por padrão no SQLite) e a tabela temporária
    // da importação em memória.
    i64 version = 0;
    if (!db_exec(conn, arena, "PRAGMA foreign_keys = ON", context, error) ||
        !db_exec(conn, arena, "PRAGMA temp_store = MEMORY", context, error) ||
        !db_check_file(db, arena, context, schema->count, &version, error)) {
        return false;
    }

    // O nome vazio é o de um banco em memória (ou temporário).
    const char *name = sqlite3_db_filename(conn, "main");
    Str8 file = name != nullptr ? str8_cstr(name) : (Str8) {};
    // Sem permissão de escrita no arquivo, o SQLite o abre só para leitura, calado: a primeira
    // gravação do dono falharia longe daqui. Melhor dizer na abertura.
    if (file.len > 0 && sqlite3_db_readonly(conn, "main") == 1) {
        return db_fail(arena, error,
                       "%s: o arquivo só pode ser lido, não gravado (confira as permissões dele e "
                       "da pasta)",
                       context);
    }
    // A abertura do app seguinte a um fechamento sujo (a marca de db_mark_open ficou: o app caiu
    // ou o computador desligou) confere o arquivo inteiro antes de escrever. A ferramenta dos
    // agentes não confere: com o app aberto, a marca está lá, e cada chamada pagaria por isso.
    bool checked = false;
    if (db->role == DB_ROLE_APP && file.len > 0 && version > 0) {
        bool marked = false;
        if (!db_mark_present(db, arena, context, &marked, error)) {
            return false;
        }
        if (marked) {
            LOG_INFO("banco: o app não foi fechado direito da última vez; conferindo o arquivo");
            if (!db_quick_check(db, arena, context, error)) {
                return false;
            }
            checked = true;
        }
    }

    // Em arquivo: WAL (leitores não esperam a escrita; o arquivo nunca fica pela metade) com
    // synchronous=FULL: cada transação confirmada (uma resposta do dono, uma operação inteira da
    // ferramenta) está no disco quando a chamada volta, e uma queda de energia não a leva. Custa um
    // fsync do WAL por transação (~1 ms num NVMe, medido em 27/11; as gravações são de cliques e de
    // operações, nunca de laços). Sem o WAL, o diário tradicional pede EXTRA para a mesma garantia
    // (o fsync da pasta depois de apagar o diário).
    if (file.len > 0) {
        sqlite3_stmt *stmt = db_prepare(conn, arena, "PRAGMA journal_mode = WAL", context, error);
        if (stmt == nullptr) {
            return false;
        }
        rc = sqlite3_step(stmt);
        bool ok = rc == SQLITE_ROW || db_fail_sqlite(conn, arena, rc, context, error);
        bool wal = ok && str8_equal(db_column_view(stmt, 0), S8("wal"));
        // Sistemas de arquivos sem memória compartilhada (alguns de rede) recusam o WAL: o banco
        // segue no diário tradicional, mais lento, mas igualmente seguro.
        if (ok && !wal) {
            LOG_WARN("banco: o modo WAL não está disponível neste arquivo; seguindo sem ele");
        }
        sqlite3_finalize(stmt);
        if (!ok ||
            !db_exec(conn, arena, wal ? "PRAGMA synchronous = FULL" : "PRAGMA synchronous = EXTRA",
                     context, error)) {
            return false;
        }
    }
    return db_migrate(db, arena, schema, version, file, checked, context, error, watch);
}

// A abertura com o esquema `schema` (db_open_with usa DB_MIGRATIONS).
static Db *db_open_schema(Arena *arena, Str8 path, const Db_OpenOptions *options,
                          const Db_Schema *schema, Db_Failure *failure, Str8 *error)
{
    ASSERT(arena != nullptr && options != nullptr && error != nullptr);
    Db_OpenWatch watch = {.progress = options->progress, .user = options->user};
    *error = (Str8) {};
    if (failure != nullptr) {
        *failure = DB_FAILURE_DATA;
    }
    if (path.len == 0) {
        db_fail(arena, error, "o caminho do banco está vazio");
        return nullptr;
    }
    if (memchr(path.data, 0, path.len) != nullptr || !utf8_is_valid(path)) {
        db_fail(arena, error, "o caminho do banco não é um texto UTF-8 válido");
        return nullptr;
    }
    int rc = sqlite3_initialize();
    if (rc != SQLITE_OK) {
        db_fail_sqlite(nullptr, arena, rc, "erro ao iniciar o SQLite", error);
        if (failure != nullptr) {
            *failure = DB_FAILURE_DATABASE;
        }
        return nullptr;
    }

    // Até dar certo, o Db mora aqui (a conexão aponta para ele): só o que abriu vai para a arena.
    // Daqui em diante, uma falha que não vem do SQLite é do arquivo (de outro programa, de versão
    // mais nova, corrompido, sem permissão).
    // O ator padrão do papel: o app escreve pelo dono, a ferramenta pelos agentes (db_set_actor).
    Db local = {
        .role = options->role,
        .failure = DB_FAILURE_DATABASE,
        .actor = options->role == DB_ROLE_TOOL ? DB_ACTOR_AGENTE : DB_ACTOR_DONO,
    };
    TempArena scratch = scratch_begin(&arena, 1);
    const char *context =
        str8_to_cstr(scratch.arena, str8_fmt(scratch.arena, "erro ao abrir o banco \"%.*s\"",
                                             (int) path.len, (const char *) path.data));
    rc = sqlite3_open_v2(str8_to_cstr(scratch.arena, path), &local.conn,
                         SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_EXRESCODE,
                         nullptr);
    if (rc == SQLITE_OK && options->image.len > 0) {
        // A cópia é do SQLite (ele a solta ao fechar e a aumenta com as gravações).
        u8 *copy =
            str8_equal(path, S8(":memory:")) ? sqlite3_malloc64(options->image.len) : nullptr;
        if (copy == nullptr) {
            rc = str8_equal(path, S8(":memory:")) ? SQLITE_NOMEM : SQLITE_MISUSE;
        } else {
            memcpy(copy, options->image.data, options->image.len);
            rc =
                sqlite3_deserialize(local.conn, "main", copy, (sqlite3_int64) options->image.len,
                                    (sqlite3_int64) options->image.len,
                                    SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE);
        }
    }
    if (rc != SQLITE_OK) {
        local.failure = db_failure_of(rc);
    }
    bool ok = rc == SQLITE_OK || db_fail_sqlite(local.conn, arena, rc, context, error);
    if (ok && !db_setup(&local, arena, context, schema, error, &watch)) {
        // Recusado: fechar sem o checkpoint automático deixa um WAL que já existia como estava.
        (void) sqlite3_db_config(local.conn, SQLITE_DBCONFIG_NO_CKPT_ON_CLOSE, 1, (int *) nullptr);
        ok = false;
    }
    // O caminho além do limite do Windows sem os caminhos longos: o sistema só diz que não achou o
    // arquivo, e a mensagem mandaria conferir a pasta, que existe.
    u64 length = 0;
    if (!ok && local.failure == DB_FAILURE_DATABASE && !str8_equal(path, S8(":memory:")) &&
        file_path_too_long(scratch.arena, path, &length)) {
        db_fail(arena, error,
                "%s: o caminho tem %llu caracteres, e o Windows, sem os caminhos longos ligados, "
                "aceita até 259 (contando o \"-wal\" que o banco cria ao lado): ligue os caminhos "
                "longos (a política \"Habilitar caminhos longos do Win32\", ou "
                "LongPathsEnabled = 1 em HKLM\\SYSTEM\\CurrentControlSet\\Control\\FileSystem) ou "
                "use uma pasta com um caminho mais curto",
                context, (unsigned long long) length);
    }
    scratch_end(scratch);
    if (!ok) {
        if (failure != nullptr) {
            *failure = local.failure;
        }
        (void) sqlite3_close(local.conn); // aceita nullptr; nenhuma instrução fica aberta
        return nullptr;
    }
    Db *db = PUSH_STRUCT(arena, Db);
    *db = local;
    db->failure = DB_FAILURE_DATA;
    db_set_busy_wait(db, true); // aberto: a espera do papel (a do app é a de um quadro)
    // O Db mudou de lugar: a conexão passa a apontar para o da arena.
    rc = sqlite3_set_clientdata(db->conn, DB_CLIENT_DATA, db, nullptr);
    ASSERT(rc == SQLITE_OK); // só falha sem memória para o nome, que já foi alocado acima
    return db;
}

Db *db_open_with(Arena *arena, Str8 path, const Db_OpenOptions *options, Db_Failure *failure,
                 Str8 *error)
{
    Db_Schema schema = {.migrations = DB_MIGRATIONS,
                        .count = DB_SCHEMA_VERSION,
                        .base = {DB_SQL_ESQUEMA_BASE, sizeof(DB_SQL_ESQUEMA_BASE)},
                        .base_version = DB_BASE_VERSION};
    return db_open_schema(arena, path, options, &schema, failure, error);
}

Db *db_open(Arena *arena, Str8 path, Str8 *error)
{
    return db_open_with(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP}, nullptr, error);
}

Str8 db_file(Db *db, Arena *arena)
{
    ASSERT(db != nullptr && arena != nullptr);
    const char *name = sqlite3_db_filename(db->conn, "main");
    return name != nullptr && name[0] != '\0' ? str8_copy(arena, str8_cstr(name)) : (Str8) {};
}

Str8 db_folder(Db *db, Arena *arena)
{
    ASSERT(db != nullptr && arena != nullptr);
    Str8 unused = {};
    db_call_begin(db, &unused); // como toda chamada: a causa da anterior não vale mais
    const char *name = sqlite3_db_filename(db->conn, "main");
    Str8 file = name != nullptr ? str8_cstr(name) : (Str8) {};
    u64 slash = file.len;
    while (slash > 0 && file.data[slash - 1] != '/' && file.data[slash - 1] != '\\') {
        slash--;
    }
    if (slash == 0) {
        return (Str8) {}; // em memória (o nome vazio) ou sem pasta
    }
    return str8_copy(arena, str8_prefix(file, slash > 1 ? slash - 1 : slash));
}

void db_close(Db *db)
{
    if (db == nullptr) {
        return;
    }
    int rc = sqlite3_close(db->conn);
    ASSERT(rc == SQLITE_OK); // toda instrução é finalizada pela função que a criou
    db->conn = nullptr;
}

// ---- Marca de fechamento sujo ----------------------------------------------------------------

bool db_mark_open(Db *db, Arena *arena, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao marcar o banco como aberto";
    // O instante e uma ficha aleatória: duas instâncias do app abertas no mesmo segundo não
    // confundem as marcas (db_mark_closed apaga só a sua).
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena,
        "INSERT INTO configuracao (chave, valor) VALUES ('" DB_MARK_KEY "', "
        "strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime') || ' ' || lower(hex(randomblob(4)))) "
        "ON CONFLICT (chave) DO UPDATE SET valor = excluded.valor RETURNING valor",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    Str8 mark = rc == SQLITE_ROW ? db_column_view(stmt, 0) : (Str8) {};
    bool ok = rc == SQLITE_ROW && mark.len == DB_MARK_BYTES;
    if (ok) {
        memcpy(db->mark, mark.data, DB_MARK_BYTES);
        rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE;
    }
    if (!ok) {
        db_fail_sqlite(db->conn, arena, rc == SQLITE_ROW ? SQLITE_ERROR : rc, context, error);
    }
    sqlite3_finalize(stmt);
    db->marked = ok;
    return ok;
}

bool db_mark_closed(Db *db, Arena *arena, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (!db->marked) {
        return true;
    }
    const char *context = "erro ao marcar o banco como fechado";
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "DELETE FROM configuracao WHERE chave = '" DB_MARK_KEY "' AND valor = ?1",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, str8(db->mark, DB_MARK_BYTES));
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    db->marked = !ok;
    return ok;
}

// ---- Detecção de escrita de outro processo ---------------------------------------------------

bool db_changed_elsewhere(Db *db)
{
    ASSERT(db != nullptr);
    // PRAGMA data_version muda quando outra conexão confirma uma escrita; as desta, não.
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v3(db->conn, "PRAGMA data_version", -1, 0, &stmt, nullptr) != SQLITE_OK ||
        sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return false;
    }
    i64 version = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    bool changed = db->data_version_known && version != db->data_version;
    db->data_version = version;
    db->data_version_known = true;
    return changed;
}

// ---- Escopo: o cargo que as visões mostram ---------------------------------------------------
// v_escopo (db_esquema_18.sql) diz o cargo que as visões mostram e em que o app grava: o ativo.
// Para outro cargo, sem gravar nada no banco, a conexão faz cópias TEMP de todas as visões do main
// (uma visão TEMP com o mesmo nome esconde a do main nas consultas desta conexão, e as cópias se
// citam entre si) e um v_escopo TEMP que lê temp.escopo_em_uso. As do main nunca mudam.

// Um nome de visão do próprio esquema: minúsculas, dígitos e sublinhado (o arquivo do banco é dado
// de fora; o nome entra no SQL de DROP VIEW).
static bool db_scope_name_ok(Str8 name)
{
    if (name.len == 0 || name.len > 64) {
        return false;
    }
    for (u64 i = 0; i < name.len; i++) {
        u8 c = name.data[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

// Os nomes (e, com `with_sql`, o texto) das visões do esquema `schema` ("main" ou "temp"), na
// arena.
typedef struct Db_ViewDef {
    Str8 name;
    Str8 sql;
} Db_ViewDef;

static bool db_scope_list(sqlite3 *conn, Arena *arena, const char *sql, const char *context,
                          Db_ViewDef **out, u32 *count, Str8 *error)
{
    *out = nullptr;
    *count = 0;
    i64 total = 0;
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    // Duas passadas pela mesma instrução: o tamanho, depois as linhas (uma alocação só).
    int rc = SQLITE_ROW;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        total++;
    }
    if (rc == SQLITE_DONE && total > 0) {
        sqlite3_reset(stmt);
        *out = PUSH_ARRAY(arena, Db_ViewDef, (u64) total);
        while (*count < (u32) total && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            (*out)[(*count)++] = (Db_ViewDef) {
                .name = str8_copy(arena, db_column_view(stmt, 0)),
                .sql = str8_copy(arena, db_column_view(stmt, 1)),
            };
        }
        if (rc == SQLITE_ROW) {
            rc = SQLITE_DONE; // o esquema não muda entre as passadas (a conexão é desta thread)
        }
    }
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    for (u32 i = 0; ok && i < *count; i++) {
        if (!db_scope_name_ok((*out)[i].name)) {
            db_set_failure(conn, DB_FAILURE_DATABASE);
            ok = db_fail(arena, error,
                         "%s: o esquema do banco foi mexido por fora (visão \"%.*s\")", context,
                         (int) MIN((*out)[i].name.len, 64u), (const char *) (*out)[i].name.data);
        }
    }
    return ok;
}

// Roda um texto de SQL que precisa ser uma instrução só (o texto de uma visão do esquema).
static bool db_exec_one(sqlite3 *conn, Arena *arena, Str8 sql, const char *context, Str8 *error)
{
    ASSERT(sql.len <= (u64) INT32_MAX);
    sqlite3_stmt *stmt = nullptr;
    const char *tail = nullptr;
    int rc = sqlite3_prepare_v3(conn, (const char *) sql.data, (int) sql.len, 0, &stmt, &tail);
    if (rc != SQLITE_OK) {
        sqlite3_finalize(stmt);
        return db_fail_sqlite(conn, arena, rc, context, error);
    }
    Str8 rest =
        str8_trim(str8((const u8 *) tail, (u64) ((const char *) sql.data + sql.len - tail)));
    if (stmt == nullptr || (rest.len > 0 && !str8_equal(rest, S8(";")))) {
        sqlite3_finalize(stmt);
        db_set_failure(conn, DB_FAILURE_DATABASE);
        return db_fail(arena, error, "%s: o esquema do banco foi mexido por fora", context);
    }
    rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

// As visões desta conexão passam a mostrar o cargo `cargo` (vazio: voltam a ser as do main, o
// cargo ativo). As cópias são feitas na primeira troca e ficam até a volta ao ativo; trocar de um
// cargo para outro só muda temp.escopo_em_uso. Dentro de uma transação, tudo isso é desfeito com
// ela.
static bool db_scope_views(Db *db, Arena *arena, Str8 cargo, const char *context, Str8 *error)
{
    sqlite3 *conn = db->conn;
    TempArena scratch = scratch_begin(&arena, 1);
    Db_ViewDef *copies = nullptr;
    u32 copy_count = 0;
    bool ok = db_scope_list(conn, scratch.arena,
                            "SELECT name, '' FROM temp.sqlite_schema WHERE type = 'view'", context,
                            &copies, &copy_count, error);
    if (ok && cargo.len == 0) {
        for (u32 i = 0; ok && i < copy_count; i++) {
            Str8 drop = str8_fmt(scratch.arena, "DROP VIEW temp.%.*s", (int) copies[i].name.len,
                                 (const char *) copies[i].name.data);
            ok = db_exec_one(conn, arena, drop, context, error);
        }
        ok = ok && db_exec(conn, arena, "DROP TABLE IF EXISTS temp.escopo_em_uso", context, error);
        scratch_end(scratch);
        return ok;
    }
    ok = ok &&
         db_exec(conn, arena, "CREATE TEMP TABLE IF NOT EXISTS escopo_em_uso (cargo TEXT NOT NULL)",
                 context, error) &&
         db_exec(conn, arena, "DELETE FROM temp.escopo_em_uso", context, error);
    sqlite3_stmt *stmt =
        ok ? db_prepare(conn, arena, "INSERT INTO temp.escopo_em_uso (cargo) VALUES (?1)", context,
                        error)
           : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, cargo);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    if (ok && copy_count == 0) {
        Db_ViewDef *views = nullptr;
        u32 view_count = 0;
        ok = db_scope_list(conn, scratch.arena,
                           "SELECT name, sql FROM main.sqlite_schema WHERE type = 'view' "
                           "AND name <> 'v_escopo' ORDER BY name",
                           context, &views, &view_count, error) &&
             db_exec(conn, arena,
                     "CREATE TEMP VIEW v_escopo AS SELECT cargo FROM temp.escopo_em_uso", context,
                     error);
        Str8 prefix = S8("CREATE VIEW ");
        for (u32 i = 0; ok && i < view_count; i++) {
            if (!str8_starts_with(views[i].sql, prefix)) {
                db_set_failure(conn, DB_FAILURE_DATABASE);
                ok = db_fail(arena, error, "%s: o esquema do banco foi mexido por fora", context);
                break;
            }
            Str8 body = str8_skip(views[i].sql, prefix.len);
            Str8 copy = str8_fmt(scratch.arena, "CREATE TEMP VIEW %.*s", (int) body.len,
                                 (const char *) body.data);
            ok = db_exec_one(conn, arena, copy, context, error);
        }
    }
    scratch_end(scratch);
    return ok;
}

// O cargo em uso existe (há edital em estudo)? Sem ele, false com "<contexto>: não há edital em
// estudo": todo dado de estudo é de um cargo.
static bool db_scope_required(Db *db, Arena *arena, const char *context, Str8 *error)
{
    i64 present = 0;
    if (!db_query_i64(db->conn, arena,
                      "SELECT count(*) FROM v_escopo AS e JOIN cargo AS c ON c.chave = e.cargo",
                      context, &present, error)) {
        return false;
    }
    return present > 0 || db_fail(arena, error, "%s: não há edital em estudo", context);
}

// ---- Sessões de foco -------------------------------------------------------------------------

// Procura o bloco (`date`, `key`) do cronograma, dentro da transação de quem grava: sem ele,
// devolve false com "o bloco ... não está no plano". `extra` diz se é uma atividade adicional.
static bool db_find_crono_block(sqlite3 *conn, Arena *arena, Str8 date, Str8 key,
                                const char *context, bool *extra, Str8 *error)
{
    *extra = false;
    int rc = SQLITE_DONE;
    if (date.len <= DB_MAX_KEY_BYTES && key.len <= DB_MAX_KEY_BYTES) {
        sqlite3_stmt *stmt = db_prepare(
            conn, arena, "SELECT adicional FROM crono_bloco WHERE data = ?1 AND chave = ?2",
            context, error);
        if (stmt == nullptr) {
            return false;
        }
        db_bind_text(stmt, 1, date);
        db_bind_text(stmt, 2, key);
        rc = sqlite3_step(stmt);
        *extra = rc == SQLITE_ROW && sqlite3_column_int(stmt, 0) != 0;
        if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
            db_fail_sqlite(conn, arena, rc, context, error);
        }
        sqlite3_finalize(stmt);
    }
    if (rc == SQLITE_DONE) {
        Str8 shown_date = db_excerpt(date);
        Str8 shown_key = db_excerpt(key);
        return db_fail(arena, error, "%s: o bloco \"%.*s/%.*s\" não está no plano", context,
                       (int) shown_date.len, (const char *) shown_date.data, (int) shown_key.len,
                       (const char *) shown_key.data);
    }
    return rc == SQLITE_ROW;
}

bool db_add_focus_session(Db *db, Arena *arena, Str8 start, Str8 end, i64 seconds, Str8 block_date,
                          Str8 block_key, i64 *id, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (id != nullptr) {
        *id = 0;
    }
    const char *context = "erro ao gravar a sessão de foco";
    bool start_ok = false;
    bool end_ok = false;
    if (!db_is_valid_time(db->conn, arena, start, true, context, &start_ok, error) ||
        !db_is_valid_time(db->conn, arena, end, true, context, &end_ok, error)) {
        return false;
    }
    if (!start_ok || !end_ok) {
        Str8 bad = db_excerpt(start_ok ? end : start);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma data e hora (AAAA-MM-DD HH:MM:SS)",
                       context, (int) bad.len, (const char *) bad.data);
    }
    if (seconds < 0 || seconds > DB_MAX_FOCUS_SECONDS) {
        return db_fail(arena, error, "%s: duração de %lld s fora da faixa (0 a %d)", context,
                       (long long) seconds, DB_MAX_FOCUS_SECONDS);
    }
    bool linked = block_date.len > 0 || block_key.len > 0;
    if (linked && (block_date.len == 0 || block_key.len == 0)) {
        return db_fail(arena, error,
                       "%s: o bloco precisa da data e da chave (ou de nenhuma das duas)", context);
    }
    // A conferência do bloco e a gravação numa transação: uma importação no meio não deixa a
    // sessão ligada a um bloco que acabou de sair.
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool ok = db_scope_required(db, arena, context, error);
    if (ok && linked) {
        bool extra = false;
        ok = db_find_crono_block(db->conn, arena, block_date, block_key, context, &extra, error);
        if (ok && extra) {
            Str8 shown_date = db_excerpt(block_date);
            Str8 shown_key = db_excerpt(block_key);
            ok = db_fail(arena, error,
                         "%s: o bloco \"%.*s/%.*s\" é uma atividade adicional, que não recebe foco",
                         context, (int) shown_date.len, (const char *) shown_date.data,
                         (int) shown_key.len, (const char *) shown_key.data);
        }
    }
    sqlite3_stmt *stmt = ok ? db_prepare(db->conn, arena,
                                         "INSERT INTO sessao_foco_todos (cargo, inicio, fim, "
                                         "segundos, bloco_data, bloco) VALUES ((SELECT cargo "
                                         "FROM v_escopo), ?1, ?2, ?3, ?4, ?5)",
                                         context, error)
                            : nullptr;
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, start);
        db_bind_text(stmt, 2, end);
        db_bind_i64(stmt, 3, seconds);
        if (linked) { // sem bloco, ?4 e ?5 ficam NULL
            db_bind_text(stmt, 4, block_date);
            db_bind_text(stmt, 5, block_key);
        }
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    } else {
        ok = false;
    }
    i64 inserted = sqlite3_last_insert_rowid(db->conn);
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    if (!db_commit(db->conn, arena, context, error)) {
        return false;
    }
    if (id != nullptr) {
        *id = inserted;
    }
    return true;
}

bool db_study_seconds_on(Db *db, Arena *arena, Str8 first, u32 count, i64 *seconds, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && seconds != nullptr && error != nullptr);
    ASSERT(count >= 1 && count <= 62);
    db_call_begin(db, error);
    for (u32 i = 0; i < count; i++) {
        seconds[i] = 0;
    }
    const char *context = "erro ao somar o tempo de estudo";
    bool valid = false;
    if (!db_is_valid_time(db->conn, arena, first, false, context, &valid, error)) {
        return false;
    }
    if (!valid) {
        Str8 bad = db_excerpt(first);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma data (AAAA-MM-DD)", context,
                       (int) bad.len, (const char *) bad.data);
    }
    // Os dias sem estudo não têm linha (ficam em 0). O dia vem como distância a `first`, em dias.
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "SELECT CAST(julianday(dia) - julianday(?1) AS INTEGER), "
                                    "coalesce(segundos, 0) FROM v_tempo_estudo_dia "
                                    "WHERE dia BETWEEN ?1 AND date(?1, '+' || ?2 || ' days')",
                                    context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, first);
    sqlite3_bind_int64(stmt, 2, (i64) count - 1);
    int rc = SQLITE_ROW;
    bool ok = true;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        i64 day = sqlite3_column_int64(stmt, 0);
        ok = day >= 0 && day < (i64) count;
        if (ok) {
            seconds[day] = sqlite3_column_int64(stmt, 1);
        } else {
            db_set_failure(db->conn, DB_FAILURE_DATABASE);
            db_fail(arena, error, "%s: os dados estão inconsistentes no banco (dia fora da faixa)",
                    context);
        }
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        for (u32 i = 0; i < count; i++) {
            seconds[i] = 0;
        }
    }
    return ok;
}

// ---- Preferências ----------------------------------------------------------------------------

// A virada do dia de estudo ("dia_vira_as"): "HH:MM" de "00:00" a "11:59", a mesma regra de
// v_virada (que trata qualquer outro valor como "00:00", a meia-noite; até a migração 37, "04:00").
static bool db_is_rollover_time(Str8 value)
{
    if (value.len != 5 || value.data[2] != ':') {
        return false;
    }
    u8 h0 = value.data[0];
    u8 h1 = value.data[1];
    u8 m0 = value.data[3];
    u8 m1 = value.data[4];
    return (h0 == '0' || h0 == '1') && h1 >= '0' && h1 <= '9' && (h0 == '0' || h1 <= '1') &&
           m0 >= '0' && m0 <= '5' && m1 >= '0' && m1 <= '9';
}

// Chaves de preferência: 1 a 64 bytes de a-z, 0-9, '_', '-' e '.'.
static bool db_setting_key_ok(Str8 key)
{
    if (key.len == 0 || key.len > DB_MAX_SETTING_KEY) {
        return false;
    }
    for (u64 i = 0; i < key.len; i++) {
        u8 c = key.data[i];
        bool ok =
            (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool db_get_setting(Db *db, Arena *arena, Str8 key, Str8 *value, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && value != nullptr && error != nullptr);
    db_call_begin(db, error);
    *value = (Str8) {};
    const char *context = "erro ao ler a preferência";
    if (!db_setting_key_ok(key)) {
        Str8 bad = db_excerpt(key);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma chave de preferência válida", context,
                       (int) bad.len, (const char *) bad.data);
    }
    sqlite3_stmt *stmt = db_prepare(
        db->conn, arena, "SELECT valor FROM configuracao WHERE chave = ?1", context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    int rc = sqlite3_step(stmt);
    bool found = false;
    if (rc == SQLITE_ROW) {
        Str8 text = db_column_view(stmt, 0);
        if (utf8_is_valid(text)) {
            *value = str8_copy(arena, text);
            found = true;
        } else {
            db->failure = DB_FAILURE_DATABASE;
            db_fail(arena, error, "%s: o valor de \"%.*s\" no banco não é texto UTF-8", context,
                    (int) key.len, (const char *) key.data);
        }
    } else if (rc != SQLITE_DONE) {
        db_fail_sqlite(db->conn, arena, rc, context, error);
    }
    sqlite3_finalize(stmt);
    return found;
}

bool db_set_setting(Db *db, Arena *arena, Str8 key, Str8 value, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a preferência";
    if (!db_setting_key_ok(key)) {
        Str8 bad = db_excerpt(key);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma chave de preferência válida", context,
                       (int) bad.len, (const char *) bad.data);
    }
    if (str8_equal(key, S8("cargo_ativo"))) {
        return db_fail(arena, error,
                       "%s: \"cargo_ativo\" muda só pela troca do edital em estudo "
                       "(db_set_active_cargo)",
                       context);
    }
    if (str8_equal(key, S8(DB_MARK_KEY))) {
        return db_fail(arena, error,
                       "%s: \"" DB_MARK_KEY "\" é do banco (db_mark_open e db_mark_closed)",
                       context);
    }
    if (value.len > DB_MAX_SETTING_VALUE || !utf8_is_valid(value)) {
        return db_fail(arena, error, "%s: o valor precisa ser texto UTF-8 de até %u bytes", context,
                       DB_MAX_SETTING_VALUE);
    }
    if (str8_equal(key, S8("dia_vira_as")) && !db_is_rollover_time(value)) {
        Str8 bad = db_excerpt(value);
        return db_fail(arena, error,
                       "%s: \"%.*s\" não é uma virada do dia válida (use HH:MM, de 00:00 a 11:59)",
                       context, (int) bad.len, (const char *) bad.data);
    }
    // Numa transação de escrita como as outras gravações (a escrita condicional confere nela).
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                    "INSERT INTO configuracao (chave, valor) VALUES (?1, ?2) "
                                    "ON CONFLICT (chave) DO UPDATE SET valor = excluded.valor",
                                    context, error);
    bool ok = stmt != nullptr;
    if (ok) {
        db_bind_text(stmt, 1, key);
        db_bind_text(stmt, 2, value);
        int rc = sqlite3_step(stmt);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(stmt);
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

#include "db/db_import.c"
#include "db/db_cargo.c"
#include "db/db_crono.c"
#include "db/db_material.c"
#include "db/db_nota.c"
#include "db/db_load.c"
#include "db/db_questao.c"
#include "db/db_simulado.c"
#include "db/db_evolucao.c"
#include "db/db_ficha.c"
#include "db/db_editais.c"
#include "db/db_diario.c"
#include "db/db_pedido.c"
#include "db/db_agente.c"

#include "db/db_notificacao.c"
#include "db/db_assistente.c"
#include "db/db_discursiva.c"
#include "db/db_personalizacao.c"
#include "db/db_tinta.c"
