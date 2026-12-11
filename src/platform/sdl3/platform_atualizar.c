// platform_atualizar.c — a atualização automática na abertura (docs/versoes.md, "A atualização
// automática"). Incluído por platform_sdl3.c, depois do log e do banco.
//
// O caminho: com o banco aberto (as preferências estão nele), a abertura pergunta ao GitHub pelo
// último release, por até UPD_CHECK_WAIT_NS. Mais novo, e com tudo permitindo (a instalação veio de
// um pacote, a pasta dela aceita escrita, o programa confia numa chave, a preferência está ligada,
// a versão não foi recusada nem falhou demais, o disco tem espaço), baixa o SHA256SUMS, a
// assinatura dele e o pacote, numa pasta de trabalho só da atualização. A abertura espera os
// downloads por até UPD_SPLASH_WAIT_NS (com a velocidade medida, ela sabe antes se não dá): numa
// rede lenta, o app abre como sempre e o download continua em segundo plano
// (platform_update_background); pronto, os arquivos vão para a pasta UPD_READY_DIR, e a próxima
// abertura instala dali, sem rede. Uma thread confere (a assinatura pelas chaves do
// programa, o resumo do pacote, cada arquivo de dentro), extrai numa pasta de preparo, roda o
// programa novo de lá (--versao), guarda uma cópia do que está instalado e instala por cima: no
// Linux, pelo instalar.sh do próprio pacote novo; no Windows, trocando os nomes dos arquivos (o
// .exe e as DLLs em uso podem ser renomeados) e copiando os novos. Então esta versão fecha o banco,
// abre a nova (--depois-de-atualizar AVISO) e espera o aviso dela: "pronta" no primeiro quadro, e
// esta sai; a nova caiu antes disso, e esta desfaz tudo (os arquivos de antes de volta e, se a nova
// já tinha migrado o banco, a cópia que a migração fez), marca a versão como recusada e abre
// normal.
//
// Quem desfaz é sempre a versão de antes (o código que já funcionava), não a nova. O diário da
// transação (UPD_JOURNAL) deixa a próxima abertura terminar ou desfazer o que uma queda no meio
// deixou. A confiança não vem do GitHub, nem do host do download: vem da assinatura.

#include "atualizacao/atualizacao.h"

#include <stdlib.h> // _Exit (o teste de ponta a ponta)

#define UPD_CHECK_WAIT_NS  (2500ull * 1000000ull)  // a resposta do GitHub, na abertura
#define UPD_SPLASH_WAIT_NS (15ull * 1000000000ull) // os downloads, na abertura, até aqui
#define UPD_MEASURE_NS     (1500ull * 1000000ull)  // a velocidade do pacote, medida depois disto
#define UPD_FREE_MIN       (128ull << 20u)         // o espaço livre que a atualização pede
#define UPD_START_WAIT_NS  (30ull * 1000000000ull) // a nova diz que começou, até aqui
#define UPD_RUN_TIMEOUT_MS 120000                  // o instalar.sh e o --versao
#define UPD_SMALL_MAX      (256u << 10u)           // o release, o SHA256SUMS, a assinatura
#define UPD_FAILURES_MAX   3u                      // falhas da mesma versão antes de parar
#define UPD_SETTING_SEARCH "procurar_atualizacoes" // "0": nenhuma busca (app_data.c)
#define UPD_HOST_API       "api.github.com"
#define UPD_PATH_LATEST    "/repos/dahaka637/mentoria/releases/latest"
#define UPD_HOST_DOWNLOAD  "github.com"
#define UPD_JOURNAL        ATU_DIARIO
#define UPD_STATE          "estado.txt"
#define UPD_HANDOVER_FILE  "passagem.txt"
#define UPD_READY_DIR      "baixada" // a versão baixada em segundo plano, que instala na abertura
#define UPD_ENV_SOURCE     "MENTORIA_ATUALIZACAO_FONTE" // uma pasta no lugar do GitHub (o check)

#ifdef SDL_PLATFORM_WINDOWS
#    define UPD_SYSTEM ATU_WINDOWS
#    define UPD_AGENT  "mentoria-agente.exe"
#    define UPD_APP    "mentoria.exe"
#else
#    define UPD_SYSTEM ATU_LINUX
#    define UPD_AGENT  "bin/mentoria-agente"
#    define UPD_APP    "bin/mentoria"
#    include <unistd.h> // access
#endif

// ---- Utilidades -------------------------------------------------------------------------------

// O valor de `key` num arquivo de linhas "chave valor" (o diário, o estado, o aviso).
static Str8 upd_kv(Str8 text, Str8 key)
{
    u64 at = 0;
    while (at < text.len) {
        u64 end = at;
        while (end < text.len && text.data[end] != '\n') {
            end++;
        }
        Str8 line = str8_substr(text, at, end);
        if (line.len > key.len && str8_starts_with(line, key) && line.data[key.len] == ' ') {
            return str8_skip(line, key.len + 1);
        }
        at = end + 1;
    }
    return (Str8) {0};
}

static Str8 upd_read_small(Arena *arena, Str8 path)
{
    Str8 data = {0};
    Str8 error = {0};
    FileInfo info = {0};
    if (!file_info(arena, path, &info, &error) || info.kind != FILE_KIND_REGULAR ||
        !file_read_all(arena, path, UPD_SMALL_MAX, &data, &error)) {
        return (Str8) {0};
    }
    return data;
}

static bool upd_exists(Arena *arena, Str8 path, FileKind kind)
{
    FileInfo info = {0};
    Str8 error = {0};
    return file_info(arena, path, &info, &error) && info.kind == kind;
}

// As linhas não vazias de `text`.
static Str8List upd_lines(Arena *arena, Str8 text)
{
    Str8List list = {0};
    u64 at = 0;
    while (at < text.len) {
        u64 end = at;
        while (end < text.len && text.data[end] != '\n') {
            end++;
        }
        Str8 line = str8_substr(text, at, end);
        if (line.len > 0 && line.data[line.len - 1] == '\r') {
            line.len--;
        }
        if (line.len > 0) {
            str8_list_push(arena, &list, line);
        }
        at = end + 1;
    }
    return list;
}

static bool upd_list_has(const Str8List *list, Str8 s)
{
    for (const Str8Node *n = list->first; n != nullptr; n = n->next) {
        if (str8_equal(n->string, s)) {
            return true;
        }
    }
    return false;
}

// Roda `argv` (sem janela) até o fim, com prazo, e devolve a saída (até 64 KiB) e o código. false
// se não rodou ou passou do prazo (então ele é morto).
static bool upd_run(Arena *arena, const Str8 *argv, u32 argc, Str8 *output, i32 *code, Str8 *error)
{
    ProcessOptions options = {.argv = argv, .argc = argc};
    Process *process = process_start(arena, &options, error);
    if (process == nullptr) {
        return false;
    }
    u64 capacity = KB(64);
    u8 *buffer = PUSH_ARRAY_NO_ZERO(arena, u8, capacity);
    u64 used = 0;
    u64 deadline = process_clock_us() + (u64) UPD_RUN_TIMEOUT_MS * 1000u;
    bool ok = true;
    for (;;) {
        u64 now = process_clock_us();
        if (now >= deadline) {
            (void) process_kill_tree(process_pid(process));
            *error = S8("passou do prazo");
            ok = false;
            break;
        }
        u8 scratch[4096];
        i64 got = process_read_timeout(process, scratch, sizeof scratch,
                                       (i32) MIN((deadline - now) / 1000u, 1000u));
        if (got == PROCESS_READ_TIMEOUT) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        u64 take = MIN((u64) got, capacity - used);
        memcpy(buffer + used, scratch, take);
        used += take;
    }
    ok = process_wait(process, code) && ok;
    process_close(process);
    *output = str8(buffer, used);
    return ok;
}

// O programa novo diz a versão dele (o agente: as mesmas bibliotecas, sem janela)?
static bool upd_program_version(Arena *arena, Str8 dir, Atu_Versao want, Str8 *error)
{
    Str8 agent = str8_path_join(arena, dir, S8(UPD_AGENT));
    Str8 argv[2] = {agent, S8("--versao")};
    Str8 output = {0};
    i32 code = -1;
    if (!upd_run(arena, argv, 2, &output, &code, error)) {
        *error = str8_fmt(arena, "o programa novo não rodou: %.*s", (int) error->len,
                          (const char *) error->data);
        return false;
    }
    Str8 expected =
        str8_fmt(arena, "mentoria-agente %.*s ", (int) atu_versao_texto(arena, want).len,
                 (const char *) atu_versao_texto(arena, want).data);
    if (code != 0 || !str8_starts_with(output, expected)) {
        *error = str8_fmt(arena, "o programa novo não abre (saída %d: %.*s)", code,
                          (int) MIN(output.len, 300u), (const char *) output.data);
        return false;
    }
    return true;
}

// ---- Os caminhos da instalação ----------------------------------------------------------------

#ifndef SDL_PLATFORM_WINDOWS
// O caminho relativo é do MentorIA no prefixo (o mesmo `dono` do instalar.sh): só esses entram na
// cópia de antes e só esses o desfazer apaga. Nunca a pasta de dados.
static bool upd_owned(Str8 rel)
{
    if (rel.len == 0 || rel.data[0] == '/' || str8_find(rel, S8(".."), 0) < rel.len ||
        str8_starts_with(rel, S8("share/concurseiro"))) {
        return false;
    }
    return str8_equal(rel, S8("bin/mentoria")) || str8_starts_with(rel, S8("bin/mentoria-")) ||
           str8_equal(rel, S8("bin/.debug/mentoria.debug")) ||
           (str8_starts_with(rel, S8("bin/.debug/mentoria-")) &&
            str8_ends_with(rel, S8(".debug"))) ||
           str8_starts_with(rel, S8("lib/mentoria/")) ||
           str8_equal(rel, S8("share/applications/mentoria.desktop")) ||
           (str8_starts_with(rel, S8("share/icons/hicolor/")) &&
            str8_ends_with(rel, S8("/apps/mentoria.png"))) ||
           str8_starts_with(rel, S8("share/licenses/mentoria/")) ||
           str8_starts_with(rel, S8("share/mentoria/brain/"));
}
#endif

// A lista dos arquivos da instalação de agora: no Linux, o instalados.txt do instalar.sh; no
// Windows, o SHA256SUMS da pasta (mais ele mesmo).
static Str8List upd_installed(Arena *arena, Str8 install)
{
#ifdef SDL_PLATFORM_WINDOWS
    return atu_instalados(arena, install);
#else
    Str8List list = {0};
    Str8 text =
        upd_read_small(arena, str8_path_join(arena, install, S8("lib/mentoria/instalados.txt")));
    Str8List lines = upd_lines(arena, text);
    for (Str8Node *n = lines.first; n != nullptr; n = n->next) {
        if (upd_owned(n->string)) {
            str8_list_push(arena, &list, n->string);
        }
    }
    return list;
#endif
}

// Os caminhos que o pacote novo põe na instalação (no Linux, o que o instalar.sh copia).
static Str8List upd_package_targets(Arena *arena, const Atu_Pacote *pacote)
{
#ifdef SDL_PLATFORM_WINDOWS
    return atu_pacote_arquivos(arena, pacote);
#else
    Str8List list = {0};
    for (u32 i = 0; i < pacote->total; i++) {
        const Atu_Entrada *e = &pacote->entradas[i];
        // O SHA256SUMS, o instalar.sh e a licença da raiz ficam no pacote.
        if (!e->pasta && upd_owned(e->caminho)) {
            str8_list_push(arena, &list, e->caminho);
        }
    }
    str8_list_push(arena, &list, S8("lib/mentoria/instalados.txt"));
    return list;
#endif
}

// ---- Instalar e desfazer ----------------------------------------------------------------------

// Grava o diário da transação (de forma atômica: a próxima abertura lê o de antes ou este).
static bool upd_journal_write(Arena *arena, Str8 dir, Str8 phase, Str8 previous, Str8 next,
                              Str8 install, Str8 *error)
{
    Str8 text = str8_fmt(arena, "fase %.*s\nanterior %.*s\nnova %.*s\npasta %.*s\n",
                         (int) phase.len, (const char *) phase.data, (int) previous.len,
                         (const char *) previous.data, (int) next.len, (const char *) next.data,
                         (int) install.len, (const char *) install.data);
    return file_write_atomic(arena, str8_path_join(arena, dir, S8(UPD_JOURNAL)), text, error);
}

// A cópia do que está instalado, antes de tocar em qualquer coisa: no Linux, cada arquivo da lista
// para <dir>/anterior/; no Windows, nada ainda (a troca de nome é a cópia).
static bool upd_backup(Arena *arena, Str8 dir, Str8 install, const Str8List *old, Str8 *error)
{
#ifdef SDL_PLATFORM_WINDOWS
    (void) arena, (void) dir, (void) install, (void) old, (void) error;
    return true;
#else
    Str8 backup = str8_path_join(arena, dir, S8("anterior"));
    if (!atu_apagar_pasta(arena, backup) || !file_make_dirs(arena, backup, error)) {
        return false;
    }
    for (const Str8Node *n = old->first; n != nullptr; n = n->next) {
        Str8 from = str8_path_join(arena, install, n->string);
        if (!upd_exists(arena, from, FILE_KIND_REGULAR)) {
            continue;
        }
        Str8 to = str8_path_join(arena, backup, n->string);
        u64 slash = to.len;
        while (slash > 0 && to.data[slash - 1] != '/') {
            slash--;
        }
        if (!file_make_dirs(arena, str8_prefix(to, slash - 1), error) ||
            !file_copy(arena, from, to, error)) {
            return false;
        }
        if (access(str8_to_cstr(arena, from), X_OK) == 0 &&
            !file_set_executable(arena, to, error)) {
            return false;
        }
    }
    return true;
#endif
}

// Põe a instalação de antes de volta: os arquivos que só a nova trouxe saem, e os de antes voltam
// (Linux: da cópia; Windows: dos nomes trocados). Segue até o fim mesmo com uma falha no meio, para
// desfazer o máximo possível; false se alguma ficou.
static bool upd_restore(Arena *arena, Str8 dir, Str8 install, const Str8List *old,
                        const Str8List *next, Str8 *error)
{
#ifdef SDL_PLATFORM_WINDOWS
    (void) dir;
    return atu_destrocar(arena, install, old, next, error);
#else
    bool ok = true;
    Str8 backup = str8_path_join(arena, dir, S8("anterior"));
    for (const Str8Node *n = next->first; n != nullptr; n = n->next) {
        if (!upd_list_has(old, n->string) && upd_owned(n->string)) {
            ok = file_delete(arena, str8_path_join(arena, install, n->string), error) && ok;
        }
    }
    for (const Str8Node *n = old->first; n != nullptr; n = n->next) {
        Str8 from = str8_path_join(arena, backup, n->string);
        if (!upd_exists(arena, from, FILE_KIND_REGULAR)) {
            continue;
        }
        Str8 to = str8_path_join(arena, install, n->string);
        u64 slash = to.len;
        while (slash > 0 && to.data[slash - 1] != '/') {
            slash--;
        }
        bool copied = file_make_dirs(arena, str8_prefix(to, slash - 1), error) &&
                      file_copy(arena, from, to, error);
        if (copied && access(str8_to_cstr(arena, from), X_OK) == 0) {
            copied = file_set_executable(arena, to, error);
        }
        ok = copied && ok;
    }
    return ok;
#endif
}

// Instala o preparo `stage` por cima da instalação. No Linux, o instalar.sh do pacote novo (sem o
// gerenciador de pacotes: faltando algo do sistema, ele recusa antes de copiar); no Windows, cada
// arquivo da nova e da de antes ganha o nome .anterior, e os novos entram.
static bool upd_apply(Arena *arena, Str8 stage, Str8 install, const Str8List *old,
                      const Str8List *next, Str8 *error)
{
#ifdef SDL_PLATFORM_WINDOWS
    return atu_trocar(arena, stage, install, old, next, error);
#else
    (void) old, (void) next;
    Str8 argv[5] = {S8("/bin/bash"), str8_path_join(arena, stage, S8("instalar.sh")),
                    S8("--sem-pacotes"), S8("--prefixo"), install};
    Str8 output = {0};
    i32 code = -1;
    bool ran = upd_run(arena, argv, ARRAY_COUNT(argv), &output, &code, error);
    LOG_INFO("atualização: o instalar.sh do pacote novo saiu com %d:\n%.*s", code,
             (int) MIN(output.len, 4000u), (const char *) output.data);
    if (!ran || code != 0) {
        *error =
            ran ? str8_fmt(arena, "o instalador do pacote novo recusou (saída %d)", code) : *error;
        return false;
    }
    return true;
#endif
}

// Depois de confirmada a versão nova: o que guardava a de antes sai (best effort: o que sobrar sai
// na próxima abertura).
static void upd_cleanup(Arena *arena, Str8 dir, Str8 install, const Str8List *paths)
{
#ifdef SDL_PLATFORM_WINDOWS
    atu_troca_limpar(arena, install, paths);
    (void) dir;
#else
    (void) install, (void) paths;
    (void) atu_apagar_pasta(arena, str8_path_join(arena, dir, S8("anterior")));
#endif
}

// ---- A máquina da abertura --------------------------------------------------------------------

typedef enum : u8 {
    UPD_OFF,       // nada a fazer: a abertura segue
    UPD_WAIT_DB,   // as preferências estão no banco, que ainda abre
    UPD_CHECK,     // o último release, com prazo
    UPD_SUMS,      // baixando o SHA256SUMS
    UPD_SIGNATURE, // e a assinatura dele
    UPD_PACKAGE,   // e o pacote
    UPD_WORK,      // a thread confere, prepara e instala
    UPD_HANDOVER,  // a versão nova abrindo; esta espera o aviso
    UPD_UNDO,      // a thread desfaz
    UPD_DONE,      // passou a vez: este processo sai
} Upd_State;

// O que a abertura faz depois de um passo da atualização.
typedef enum : u8 {
    UPD_GO,        // segue
    UPD_WAIT,      // espera (a etapa do edital não começa)
    UPD_REOPEN_DB, // o banco foi fechado e precisa abrir de novo (a atualização foi desfeita)
    UPD_EXIT,      // a versão nova está aberta: este processo sai sem abrir a janela
} Upd_Step;

typedef struct Platform_Update {
    Arena *arena;
    Upd_State state;
    Str8 dir;     // a pasta da atualização (o diário, o estado, os downloads, o preparo)
    Str8 install; // Linux: o prefixo; Windows: a pasta do .exe
    Atu_Versao current, next;
    Str8 source; // a pasta que faz as vezes do GitHub (UPD_ENV_SOURCE), ou vazio
    Net *net;
    u64 request;
    u64 deadline_ns;
    Str8 url;  // o pedido de agora (o redirecionamento o troca)
    Str8 file; // o arquivo dele
    u32 hops;
    u64 received, expected;
    Str8 sums;
    u64 downloads_ns; // quando os downloads começaram
    u64 package_ns;   // quando o do pacote começou
    bool background;  // passou do prazo da abertura: o download segue com o app aberto
    // A thread de trabalho.
    SDL_Thread *worker;
    SDL_AtomicInt worker_done;
    Arena *worker_arena;
    bool undo; // a thread desfaz, em vez de instalar
    bool worker_ok;
    bool installed; // a thread chegou a instalar (uma falha depois disso desfaz)
    Str8 worker_error;
    // A passagem de vez.
    Str8 handover;
    u64 handover_ns;
    Str8 db_path;
    Str8List db_backups; // os nomes de <pasta do banco>/backup antes da passagem
    // Para o app: a atualização que não deu certo (vazio: nenhuma).
    Str8 failure;
    Str8 failed_version;
    // Esta é a versão nova, aberta por uma antiga (--depois-de-atualizar), ou o diário diz que ela
    // acabou de ser instalada: confirma no primeiro quadro.
    Str8 target;
    bool confirm;
    Str8 previous_text; // a versão de antes (as novidades desde ela)
    // A instalação veio de um pacote, mas numa pasta que só o administrador altera: as versões
    // novas só são avisadas, com a pasta do usuário sugerida (app_update_protected).
    bool protected_install;
    Str8 suggestion;
    int argc;
    char *const *argv;
} Platform_Update;

// O fim de um download acorda o laço (o da abertura e, em segundo plano, o do app, que dorme em
// SDL_WaitEvent).
static void upd_wake(void *user)
{
    (void) user;
    SDL_Event event = {.type = SDL_EVENT_USER};
    (void) SDL_PushEvent(&event); // seguro de qualquer thread
}

static Str8 upd_path(Platform_Update *up, const char *name)
{
    return str8_path_join(up->arena, up->dir, str8_cstr(name));
}

// "comecou", "pronta" ou "fechada", com o processo, no aviso da passagem.
static void upd_signal(Platform_Update *up, const char *word)
{
    if (up->target.len == 0) {
        return;
    }
    Str8 error = {0};
    Str8 text = str8_fmt(up->arena, "%s %lld\n", word, (long long) process_current_pid());
    // No Wine, a troca do aviso pode ser recusada transitoriamente enquanto a antiga o lê.
    // Ele precisa chegar antes da confirmação: uma falha isolada não pode desfazer a versão nova.
    for (u32 attempt = 0; attempt < 10; attempt++) {
        if (file_write_atomic(up->arena, up->target, text, &error)) {
            return;
        }
        SDL_Delay(10);
    }
    LOG_WARN("atualização: o aviso \"%s\" não foi gravado: %.*s", word, (int) error.len,
             (const char *) error.data);
}

// O estado guardado: as versões recusadas e as falhas de cada uma (com o instante da última).
static Str8 upd_state_read(Platform_Update *up)
{
    return upd_read_small(up->arena, upd_path(up, UPD_STATE));
}

// Acrescenta `line` ao estado. As linhas de versões iguais ou mais velhas que esta saem (não
// servem mais: o arquivo não cresce para sempre).
static void upd_state_note(Platform_Update *up, Str8 line)
{
    Str8List lines = upd_lines(up->arena, upd_state_read(up));
    Str8List keep = {0};
    for (Str8Node *n = lines.first; n != nullptr; n = n->next) {
        // "recusada X.Y.Z" ou "falhou X.Y.Z <instante>".
        Str8 rest = str8_skip(n->string, str8_find(n->string, S8(" "), 0) + 1u);
        Str8 version = str8_prefix(rest, str8_find(rest, S8(" "), 0));
        Atu_Versao v = {0};
        if (atu_versao_ler(version, &v) && atu_versao_comparar(v, up->current) > 0) {
            str8_list_push(up->arena, &keep, n->string);
        }
    }
    str8_list_push(up->arena, &keep, line);
    str8_list_push(up->arena, &keep, (Str8) {0}); // o '\n' do fim
    Str8 error = {0};
    Str8 next = str8_list_join(up->arena, &keep, S8("\n"));
    if (!file_write_atomic(up->arena, upd_path(up, UPD_STATE), next, &error)) {
        LOG_WARN("atualização: o estado não foi gravado: %.*s", (int) error.len,
                 (const char *) error.data);
    }
}

static u64 upd_now_s(void)
{
    SDL_Time now = 0;
    return SDL_GetCurrentTime(&now) && now > 0 ? (u64) now / 1000000000ull : 0u;
}

// A versão pode ser tentada agora? Não, se foi recusada (desfeita uma vez), se falhou
// UPD_FAILURES_MAX vezes, ou se a última falha foi há menos de 1 h, 2 h, 4 h...
static bool upd_allowed_now(Platform_Update *up, Str8 version)
{
    Str8List lines = upd_lines(up->arena, upd_state_read(up));
    u32 failures = 0;
    u64 last = 0;
    for (Str8Node *n = lines.first; n != nullptr; n = n->next) {
        Str8 line = n->string;
        Str8 refused =
            str8_fmt(up->arena, "recusada %.*s", (int) version.len, (const char *) version.data);
        if (str8_equal(line, refused)) {
            return false;
        }
        Str8 prefix =
            str8_fmt(up->arena, "falhou %.*s ", (int) version.len, (const char *) version.data);
        if (str8_starts_with(line, prefix)) {
            i64 when = 0;
            failures++;
            if (str8_to_i64(str8_skip(line, prefix.len), &when) && when > 0) {
                last = MAX(last, (u64) when);
            }
        }
    }
    if (failures >= UPD_FAILURES_MAX) {
        return false;
    }
    u64 wait = failures == 0 ? 0u : 3600ull << (failures - 1u);
    return failures == 0 || upd_now_s() >= last + wait;
}

// Desiste desta vez (o motivo no log; `count` conta uma falha da versão).
static Upd_Step upd_give_up(Platform_Update *up, Str8 reason, bool count)
{
    Str8 version = atu_versao_texto(up->arena, up->next);
    LOG_WARN("atualização para a %.*s: %.*s", (int) version.len, (const char *) version.data,
             (int) reason.len, (const char *) reason.data);
    if (count) {
        upd_state_note(up, str8_fmt(up->arena, "falhou %.*s %llu", (int) version.len,
                                    (const char *) version.data, (unsigned long long) upd_now_s()));
    }
    up->state = UPD_OFF;
    return UPD_GO;
}

// Começa a baixar `name` do release (ou a copiar da pasta de UPD_ENV_SOURCE) para o arquivo dele.
static bool upd_download_start(Platform_Update *up, Str8 name)
{
    up->file = str8_path_join(up->arena, up->dir, name);
    up->hops = 0;
    up->received = up->expected = 0;
    Str8 error = {0};
    (void) file_delete(up->arena, up->file, &error);
    if (up->source.len > 0) {
        up->request = 0;
        return file_copy(up->arena, str8_path_join(up->arena, up->source, name), up->file, &error);
    }
    up->url = str8_fmt(up->arena, "https://" UPD_HOST_DOWNLOAD "%.*s",
                       (int) atu_release_caminho(up->arena, up->next, name).len,
                       (const char *) atu_release_caminho(up->arena, up->next, name).data);
    Str8 host = {0};
    Str8 path = {0};
    if (!platform_update_allowed(up->url, &host, &path)) {
        return false;
    }
    net_download(up->net, ++up->request, host, path, up->file, ATU_PACOTE_MAX);
    return true;
}

// O download em curso: 1 pronto, 0 esperando, −1 falhou (com o motivo).
static i32 upd_download_poll(Platform_Update *up, Str8 *reason)
{
    if (up->request == 0) {
        return 1; // a cópia da pasta local já terminou
    }
    u64 got = 0;
    u64 total = 0;
    if (net_progress(up->net, up->request, &got, &total)) {
        up->received = got;
        up->expected = total;
    }
    Net_Result result = {0};
    if (net_take(up->net, up->arena, &result, 1) == 0) {
        return 0;
    }
    if (result.status != NET_OK) {
        *reason = str8_fmt(up->arena, "o download não terminou (rede: %d)", (int) result.status);
        return -1;
    }
    if (result.http_status >= 300 && result.http_status < 400 && up->hops < 2) {
        Str8 host = {0};
        Str8 path = {0};
        if (!platform_update_allowed(result.location, &host, &path)) {
            *reason = S8("o GitHub redirecionou o download para um destino fora da lista");
            return -1;
        }
        up->hops++;
        up->url = str8_copy(up->arena, result.location);
        net_download(up->net, ++up->request, host, path, up->file, ATU_PACOTE_MAX);
        return 0;
    }
    if (result.http_status != 200) {
        *reason = str8_fmt(up->arena, "o GitHub respondeu %d", result.http_status);
        return -1;
    }
    up->received = result.received;
    return 1;
}

// A abertura já esperou o bastante pelos downloads: passou de UPD_SPLASH_WAIT_NS ou, com o pacote
// baixando há UPD_MEASURE_NS, a velocidade dele diz que não termina até lá.
static bool upd_splash_too_long(const Platform_Update *up)
{
    u64 now = SDL_GetTicksNS();
    u64 deadline = up->downloads_ns + UPD_SPLASH_WAIT_NS;
    if (now >= deadline) {
        return true;
    }
    if (up->state != UPD_PACKAGE || up->expected == 0 || now < up->package_ns + UPD_MEASURE_NS) {
        return false;
    }
    f64 seconds = (f64) (now - up->package_ns) / 1e9;
    f64 rate = (f64) up->received / seconds; // bytes por segundo
    f64 left = (f64) (up->expected - MIN(up->received, up->expected));
    return rate <= 0.0 || (f64) now + left / rate * 1e9 > (f64) deadline;
}

// Os três arquivos da versão baixada (o SHA256SUMS, a assinatura e o pacote).
static Str8 upd_ready_name(Platform_Update *up, u32 which)
{
    return which == 0   ? S8(ATU_SOMAS_NOME)
           : which == 1 ? S8(ATU_ASSINATURA_NOME)
                        : atu_pacote_nome(up->arena, up->next, UPD_SYSTEM);
}

// O download em segundo plano terminou: os arquivos vão para a pasta da versão baixada, com a
// versão anotada por último (sem ela, a pasta é lixo de uma vez interrompida).
static void upd_ready_keep(Platform_Update *up)
{
    Str8 dir = upd_path(up, UPD_READY_DIR);
    Str8 error = {0};
    bool ok = atu_apagar_pasta(up->arena, dir) && file_make_dirs(up->arena, dir, &error);
    for (u32 k = 0; ok && k < 3; k++) {
        Str8 name = upd_ready_name(up, k);
        ok = file_rename(up->arena, str8_path_join(up->arena, up->dir, name),
                         str8_path_join(up->arena, dir, name), &error);
    }
    Str8 version = atu_versao_texto(up->arena, up->next);
    ok = ok && file_write_atomic(up->arena, str8_path_join(up->arena, dir, S8("versao.txt")),
                                 str8_fmt(up->arena, "versao %.*s\n", (int) version.len,
                                          (const char *) version.data),
                                 &error);
    if (!ok) {
        LOG_WARN("atualização: a %.*s baixada não foi guardada: %.*s", (int) version.len,
                 (const char *) version.data, (int) error.len, (const char *) error.data);
        (void) atu_apagar_pasta(up->arena, dir);
        return;
    }
    LOG_INFO("atualização: a %.*s foi baixada e instala na próxima abertura", (int) version.len,
             (const char *) version.data);
}

// A versão baixada numa sessão anterior, se ela ainda vale: mais nova que esta, da mesma MAJOR,
// permitida, com os três arquivos e a assinatura conferindo. Então os arquivos voltam para a pasta
// de trabalho (o caminho de sempre a instala dali); senão, a pasta dela sai.
static bool upd_ready_take(Platform_Update *up)
{
    Str8 dir = upd_path(up, UPD_READY_DIR);
    Str8 version = upd_kv(
        upd_read_small(up->arena, str8_path_join(up->arena, dir, S8("versao.txt"))), S8("versao"));
    if (version.len == 0) {
        (void) atu_apagar_pasta(up->arena, dir); // sem a versão: interrompida, ou nenhuma
        return false;
    }
    Atu_Versao v = {0};
    bool ok = atu_versao_ler(version, &v) && atu_versao_comparar(v, up->current) > 0 &&
              v.parte[0] == up->current.parte[0] && upd_allowed_now(up, version);
    if (ok) {
        up->next = v;
        up->sums = upd_read_small(up->arena, str8_path_join(up->arena, dir, S8(ATU_SOMAS_NOME)));
        Str8 signature =
            upd_read_small(up->arena, str8_path_join(up->arena, dir, S8(ATU_ASSINATURA_NOME)));
        u32 total = 0;
        const Atu_Chave *keys = atu_chaves(&total);
        u8 digest[SHA256_DIGEST_BYTES];
        ok = up->sums.len > 0 && atu_assinatura_confere(up->sums, signature, keys, total) &&
             atu_somas_resumo(up->sums, atu_pacote_nome(up->arena, v, UPD_SYSTEM), digest);
    }
    Str8 error = {0};
    for (u32 k = 0; ok && k < 3; k++) {
        Str8 name = upd_ready_name(up, k);
        ok = file_rename(up->arena, str8_path_join(up->arena, dir, name),
                         str8_path_join(up->arena, up->dir, name), &error);
    }
    (void) atu_apagar_pasta(up->arena, dir);
    if (!ok) {
        LOG_INFO("atualização: a versão baixada antes (%.*s) não vale mais", (int) version.len,
                 (const char *) version.data);
        return false;
    }
    LOG_INFO("atualização: a %.*s, baixada antes, instala agora", (int) version.len,
             (const char *) version.data);
    return true;
}

// ---- A thread de trabalho ---------------------------------------------------------------------

static Str8 upd_worker_fail(Platform_Update *up, Arena *arena, Str8 reason)
{
    up->worker_ok = false;
    up->worker_error = str8_copy(arena, reason);
    return up->worker_error;
}

// Confere o pacote baixado, prepara, guarda a instalação de agora e instala. Desfaz sozinha uma
// instalação que não se confirmou.
static void upd_work_install(Platform_Update *up, Arena *a)
{
    Str8 error = {0};
    Str8 name = atu_pacote_nome(a, up->next, UPD_SYSTEM);
    Str8 bytes = {0};
    if (!file_read_all(a, str8_path_join(a, up->dir, name), ATU_PACOTE_MAX, &bytes, &error)) {
        (void) upd_worker_fail(up, a,
                               str8_fmt(a, "o pacote baixado não abre: %.*s", (int) error.len,
                                        (const char *) error.data));
        return;
    }
    u8 want[SHA256_DIGEST_BYTES];
    u8 got[SHA256_DIGEST_BYTES];
    sha256_digest(bytes, got);
    if (!atu_somas_resumo(up->sums, name, want) || memcmp(want, got, sizeof want) != 0) {
        (void) upd_worker_fail(up, a, S8("o pacote baixado não confere com o SHA256SUMS assinado"));
        return;
    }
    Atu_Pacote pacote = {0};
    if (!atu_pacote_ler(a, bytes, atu_pacote_pasta(a, up->next, UPD_SYSTEM), &pacote, &error) ||
        !atu_pacote_confere(a, &pacote, &error)) {
        (void) upd_worker_fail(up, a, error);
        return;
    }
    Str8 stage = str8_path_join(a, up->dir, S8("preparo"));
    if (!atu_apagar_pasta(a, stage) || !atu_pacote_gravar(a, &pacote, stage, &error)) {
        (void) upd_worker_fail(up, a,
                               str8_fmt(a, "o preparo não foi gravado: %.*s", (int) error.len,
                                        (const char *) error.data));
        return;
    }
    if (!upd_program_version(a, stage, up->next, &error)) {
        (void) upd_worker_fail(up, a, error);
        return;
    }
    // A lista da instalação de agora e a da nova (o desfazer, mesmo depois de uma queda, as lê).
    Str8List old = upd_installed(a, up->install);
    Str8List next = upd_package_targets(a, &pacote);
    Str8 separator = S8("\n");
    if (!file_write_atomic(a, str8_path_join(a, up->dir, S8("lista-anterior.txt")),
                           str8_list_join(a, &old, separator), &error) ||
        !file_write_atomic(a, str8_path_join(a, up->dir, S8("lista-nova.txt")),
                           str8_list_join(a, &next, separator), &error) ||
        !upd_backup(a, up->dir, up->install, &old, &error)) {
        (void) upd_worker_fail(up, a,
                               str8_fmt(a, "a cópia da instalação de agora falhou: %.*s",
                                        (int) error.len, (const char *) error.data));
        return;
    }
    Str8 previous = atu_versao_texto(a, up->current);
    Str8 version = atu_versao_texto(a, up->next);
    if (!upd_journal_write(a, up->dir, S8("instalando"), previous, version, up->install, &error)) {
        (void) upd_worker_fail(up, a, error);
        return;
    }
    up->installed = true;
    Str8 reason = {0};
    bool ok = upd_apply(a, stage, up->install, &old, &next, &reason);
    if (ok) {
        ok = upd_program_version(a, up->install, up->next, &reason);
    }
    if (!ok) {
        // Desfaz já: a instalação de antes volta, e esta versão abre normal.
        Str8 undo = {0};
        bool restored = upd_restore(a, up->dir, up->install, &old, &next, &undo);
        if (!restored) {
            LOG_WARN("atualização: o desfazer não voltou tudo: %.*s", (int) undo.len,
                     (const char *) undo.data);
        }
        (void) file_delete(a, str8_path_join(a, up->dir, S8(UPD_JOURNAL)), &undo);
        (void) upd_worker_fail(up, a, reason);
        return;
    }
    if (!upd_journal_write(a, up->dir, S8("passando"), previous, version, up->install, &error)) {
        LOG_WARN("atualização: o diário não foi gravado: %.*s", (int) error.len,
                 (const char *) error.data);
    }
    up->worker_ok = true;
}

// O banco foi migrado pela versão nova que caiu? Então a cópia que a migração fez (a única nova em
// backup/ desde a passagem) volta para o lugar dele, e o migrado fica guardado ao lado.
static void upd_restore_db(Platform_Update *up, Arena *a)
{
    if (up->db_path.len == 0) {
        return;
    }
    u64 slash = up->db_path.len;
    while (slash > 0 && up->db_path.data[slash - 1] != '/' && up->db_path.data[slash - 1] != '\\') {
        slash--;
    }
    if (slash == 0) {
        return;
    }
    Str8 backup_dir = str8_path_join(a, str8_prefix(up->db_path, slash - 1), S8("backup"));
    Str8List now = {0};
    Str8 error = {0};
    if (!file_list_dir(a, backup_dir, &now, &error)) {
        return;
    }
    Str8 newest = {0};
    for (Str8Node *n = now.first; n != nullptr; n = n->next) {
        // A mais nova pelo nome (o instante vem nele, AAAAMMDD-HHMMSS); só a versão nova as criou.
        if (!upd_list_has(&up->db_backups, n->string) && str8_ends_with(n->string, S8(".db")) &&
            (newest.len == 0 ||
             memcmp(n->string.data, newest.data, MIN(n->string.len, newest.len)) > 0)) {
            newest = n->string;
        }
    }
    if (newest.len == 0) {
        return; // a versão nova não chegou a migrar
    }
    Str8 copy = str8_path_join(a, backup_dir, newest);
    LOG_WARN("atualização: a versão nova migrou o banco e não abriu; o banco volta à cópia %.*s",
             (int) copy.len, (const char *) copy.data);
    static const char *const suffixes[] = {"", "-wal", "-shm"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        Str8 from = str8_fmt(a, "%.*s%s", (int) up->db_path.len, (const char *) up->db_path.data,
                             suffixes[i]);
        Str8 to = str8_fmt(a, "%.*s.atualizacao-desfeita%s", (int) up->db_path.len,
                           (const char *) up->db_path.data, suffixes[i]);
        if (upd_exists(a, from, FILE_KIND_REGULAR) && !file_rename(a, from, to, &error)) {
            LOG_WARN("atualização: o banco migrado não saiu do lugar: %.*s", (int) error.len,
                     (const char *) error.data);
            return;
        }
    }
    if (!file_copy(a, copy, up->db_path, &error)) {
        LOG_WARN("atualização: a cópia do banco não voltou: %.*s (ela continua em %.*s)",
                 (int) error.len, (const char *) error.data, (int) copy.len,
                 (const char *) copy.data);
    }
}

// Desfaz a instalação depois de uma passagem que não deu certo.
static void upd_work_undo(Platform_Update *up, Arena *a)
{
    Str8 error = {0};
    Str8List old =
        upd_lines(a, upd_read_small(a, str8_path_join(a, up->dir, S8("lista-anterior.txt"))));
    Str8List next =
        upd_lines(a, upd_read_small(a, str8_path_join(a, up->dir, S8("lista-nova.txt"))));
    bool restored = upd_restore(a, up->dir, up->install, &old, &next, &error);
    if (!restored) {
        LOG_WARN("atualização: o desfazer não voltou tudo: %.*s", (int) error.len,
                 (const char *) error.data);
    }
    upd_restore_db(up, a);
    (void) file_delete(a, str8_path_join(a, up->dir, S8(UPD_JOURNAL)), &error);
    if (restored) {
        // Com algo que não voltou, a cópia fica: a próxima abertura não a acha pelo diário, mas
        // ela está ali para quem precisar.
        (void) atu_apagar_pasta(a, str8_path_join(a, up->dir, S8("anterior")));
    }
    up->worker_ok = restored;
}

static int SDLCALL upd_worker(void *data)
{
    Platform_Update *up = data;
    if (up->undo) {
        upd_work_undo(up, up->worker_arena);
    } else {
        upd_work_install(up, up->worker_arena);
    }
    scratch_release_thread();
    SDL_SetAtomicInt(&up->worker_done, 1);
    return 0;
}

static bool upd_worker_start(Platform_Update *up, bool undo)
{
    up->undo = undo;
    up->worker_ok = false;
    up->worker_error = (Str8) {0};
    SDL_SetAtomicInt(&up->worker_done, 0);
    up->worker = SDL_CreateThread(upd_worker, "atualização", up);
    if (up->worker == nullptr) {
        (void) upd_worker(up); // sem thread, aqui mesmo (a abertura para enquanto isso)
    }
    return true;
}

// ---- A passagem de vez ------------------------------------------------------------------------

// Fecha o banco desta versão, abre a nova com os mesmos argumentos e --depois-de-atualizar.
static bool upd_handover_start(Platform_Update *up, Platform_DbJob *job, Str8 *error)
{
    up->db_path = job->path;
    up->db_backups = (Str8List) {0};
    u64 slash = job->path.len;
    while (slash > 0 && job->path.data[slash - 1] != '/' && job->path.data[slash - 1] != '\\') {
        slash--;
    }
    if (slash > 0) {
        Str8 ignore = {0};
        (void) file_list_dir(
            up->arena, str8_path_join(up->arena, str8_prefix(job->path, slash - 1), S8("backup")),
            &up->db_backups, &ignore);
    }
    db_close(job->db);
    job->db = nullptr;
    up->handover = upd_path(up, UPD_HANDOVER_FILE);
    (void) file_delete(up->arena, up->handover, error);
    Str8 *argv = PUSH_ARRAY(up->arena, Str8, (u64) up->argc + 3u);
    u32 argc = 0;
    argv[argc++] = str8_path_join(up->arena, up->install, S8(UPD_APP));
    for (int i = 1; i < up->argc; i++) {
        if (strcmp(up->argv[i], "--depois-de-atualizar") == 0) {
            i++;
            continue;
        }
        argv[argc++] = str8_cstr(up->argv[i]);
    }
    argv[argc++] = S8("--depois-de-atualizar");
    argv[argc++] = up->handover;
    ProcessOptions options = {.argv = argv, .argc = argc, .detach = true};
    *error = (Str8) {0};
    Process *process = process_start(up->arena, &options, error);
    if (process != nullptr) {
        process_close(process); // solto não devolve processo; por garantia
    }
    if (error->len > 0) {
        return false;
    }
    up->handover_ns = SDL_GetTicksNS();
    LOG_INFO("atualização: a versão nova abre (%.*s)", (int) argv[0].len,
             (const char *) argv[0].data);
    return true;
}

// O aviso da versão nova: 1 pronta (ou fechada pelo dono), 0 ainda abrindo, −1 não abriu.
static i32 upd_handover_poll(Platform_Update *up)
{
    Str8 text = upd_read_small(up->arena, up->handover);
    if (str8_starts_with(text, S8("pronta ")) || str8_starts_with(text, S8("fechada "))) {
        return 1;
    }
    if (str8_starts_with(text, S8("comecou "))) {
        i64 pid = 0;
        Str8 rest = str8_trim(str8_skip(text, 8));
        if (str8_to_i64(rest, &pid) && pid > 0 && !process_alive(pid)) {
            // Pode ter escrito "pronta" logo antes de sair: lê de novo.
            Str8 again = upd_read_small(up->arena, up->handover);
            return str8_starts_with(again, S8("pronta ")) || str8_starts_with(again, S8("fechada "))
                       ? 1
                       : -1;
        }
        return 0;
    }
    return SDL_GetTicksNS() - up->handover_ns > UPD_START_WAIT_NS ? -1 : 0;
}

// ---- O começo, a abertura e o fim -------------------------------------------------------------

// O que uma atualização terminada (confirmada ou desfeita) deixou na pasta dela: os downloads, as
// listas, o aviso da passagem e o preparo. O estado (as recusadas, as falhas) fica.
static void upd_clear_work(Platform_Update *up)
{
    Str8List names = {0};
    Str8 error = {0};
    if (!file_list_dir(up->arena, up->dir, &names, &error)) {
        return;
    }
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 name = n->string;
        if (str8_starts_with(name, S8("MentorIA-")) || str8_starts_with(name, S8(ATU_SOMAS_NOME)) ||
            str8_starts_with(name, S8("lista-")) || str8_equal(name, S8(UPD_HANDOVER_FILE))) {
            (void) file_delete(up->arena, str8_path_join(up->arena, up->dir, name), &error);
        }
    }
    (void) atu_apagar_pasta(up->arena, upd_path(up, "preparo"));
}

// Uma transação que uma queda (ou o fechamento no meio) deixou pela metade: termina ou desfaz
// antes de tudo. "instalando": a instalação parou no meio, desfaz. "passando": a nova foi aberta e
// a antiga não viu o fim; se esta é a nova, ela confirma no primeiro quadro. "confirmada": só
// limpa o que guardava a de antes.
static void upd_recover(Platform_Update *up)
{
    Str8 journal = upd_read_small(up->arena, upd_path(up, UPD_JOURNAL));
    if (journal.len == 0) {
        return;
    }
    Str8 phase = upd_kv(journal, S8("fase"));
    Str8 folder = upd_kv(journal, S8("pasta"));
    Str8 next = upd_kv(journal, S8("nova"));
    Str8 error = {0};
    Str8List old =
        upd_lines(up->arena, upd_read_small(up->arena, upd_path(up, "lista-anterior.txt")));
    Str8List all = upd_lines(up->arena, upd_read_small(up->arena, upd_path(up, "lista-nova.txt")));
    if (!str8_equal(folder, up->install)) {
        return; // de outra instalação (outro prefixo): não é desta
    }
    Str8 current = atu_versao_texto(up->arena, up->current);
    if (str8_equal(phase, S8("instalando"))) {
        LOG_WARN("atualização: uma instalação ficou pela metade; a de antes volta");
        if (!upd_restore(up->arena, up->dir, up->install, &old, &all, &error)) {
            LOG_WARN("atualização: o desfazer não voltou tudo: %.*s", (int) error.len,
                     (const char *) error.data);
        }
        (void) file_delete(up->arena, upd_path(up, UPD_JOURNAL), &error);
        return;
    }
    if (str8_equal(phase, S8("passando")) && str8_equal(next, current)) {
        up->confirm = true; // esta é a nova: confirma quando abrir
        up->previous_text = str8_copy(up->arena, upd_kv(journal, S8("anterior")));
        return;
    }
    if (str8_equal(phase, S8("confirmada"))) {
        for (Str8Node *n = old.first; n != nullptr; n = n->next) {
            if (!upd_list_has(&all, n->string)) {
                str8_list_push(up->arena, &all, n->string);
            }
        }
        upd_cleanup(up->arena, up->dir, up->install, &all);
    }
    // "confirmada", ou um diário de outra versão: some com o que sobrou.
    (void) file_delete(up->arena, upd_path(up, UPD_JOURNAL), &error);
    upd_clear_work(up);
}

// Onde esta versão está instalada, e se ela pode ser atualizada por cima: veio de um pacote (o
// instalados.txt do instalar.sh; no Windows, o SHA256SUMS da pasta) e a pasta aceita escrita.
static bool upd_find_install(Platform_Update *up)
{
    Str8 program = process_program_dir(up->arena);
    if (program.len == 0) {
        return false;
    }
#ifdef SDL_PLATFORM_WINDOWS
    up->install = program;
    Str8 marker = str8_path_join(up->arena, program, S8(ATU_SOMAS_NOME));
#else
    if (!str8_ends_with(program, S8("/bin"))) {
        return false;
    }
    up->install = str8_chop(program, 4);
    Str8 marker = str8_path_join(up->arena, up->install, S8("lib/mentoria/instalados.txt"));
#endif
    if (!upd_exists(up->arena, marker, FILE_KIND_REGULAR)) {
        return false; // o build de desenvolvimento, ou uma cópia que não veio do pacote
    }
    Str8 probe = str8_fmt(up->arena, "%.*s.teste-%lld", (int) marker.len,
                          (const char *) marker.data, (long long) process_current_pid());
    Str8 error = {0};
    if (!file_write_atomic(up->arena, probe, S8("x"), &error)) {
        LOG_INFO("atualização: a pasta da instalação não aceita escrita; as versões novas só são "
                 "avisadas");
        up->protected_install = true;
#ifdef SDL_PLATFORM_WINDOWS
        const char *local = SDL_getenv("LOCALAPPDATA");
        up->suggestion = local != nullptr && local[0] != '\0'
                             ? str8_fmt(up->arena, "%s\\Programs\\MentorIA", local)
                             : S8("a pasta do seu usuário");
#else
        const char *home = SDL_getenv("HOME");
        up->suggestion = home != nullptr && home[0] == '/' ? str8_fmt(up->arena, "%s/.local", home)
                                                           : S8("~/.local");
#endif
        return false;
    }
    (void) file_delete(up->arena, probe, &error);
    return true;
}

// Antes da abertura: a pasta da atualização, a recuperação de uma transação pela metade e o que
// decide se esta abertura pode procurar e instalar.
static void platform_update_init(Platform_Update *up, Str8 log_dir, Str8 target, bool tooling,
                                 int argc, char *const argv[])
{
    *up = (Platform_Update) {.arena = arena_create(0), .argc = argc, .argv = argv};
    up->worker_arena = arena_create(0);
    if (!atu_versao_ler(S8(APP_VERSION), &up->current) || log_dir.len == 0) {
        return;
    }
    up->dir = str8_path_join(up->arena, log_dir, S8(ATU_PASTA_TRABALHO));
    Str8 error = {0};
    if (!file_make_dirs(up->arena, up->dir, &error)) {
        LOG_WARN("atualização: a pasta dela não foi criada: %.*s", (int) error.len,
                 (const char *) error.data);
        return;
    }
    up->target = str8_copy(up->arena, target);
    upd_signal(up, "comecou");
    bool installed = upd_find_install(up);
    if (installed) {
        upd_recover(up);
    }
    if (up->target.len > 0) {
        up->confirm = true; // aberta pela antiga: só confirma, sem procurar outra
        return;
    }
    u32 keys = 0;
    (void) atu_chaves(&keys);
    const char *source = SDL_getenv(UPD_ENV_SOURCE);
    up->source = source != nullptr ? str8_copy(up->arena, str8_cstr(source)) : (Str8) {0};
    // Os quadros contados (o check) não atualizam, a não ser no teste de ponta a ponta, que usa a
    // pasta no lugar do GitHub. Fora de um pacote, ou sem chave, só o aviso.
    if ((tooling && up->source.len == 0) || !installed || keys == 0) {
        return;
    }
    up->state = UPD_WAIT_DB;
}

// O texto da abertura enquanto a atualização trabalha (vazio: o de sempre).
static Str8 platform_update_label(Platform_Update *up)
{
    if (up->background) {
        return (Str8) {0};
    }
    Str8 v = atu_versao_texto(up->arena, up->next);
    switch (up->state) {
    case UPD_SUMS:
    case UPD_SIGNATURE:
        return str8_fmt(up->arena, "Baixando o MentorIA %.*s…", (int) v.len, (const char *) v.data);
    case UPD_PACKAGE: {
        // Em MB (a barra é a da abertura inteira: duas porcentagens diferentes confundiriam).
        f64 got = (f64) up->received / 1048576.0;
        f64 total = (f64) up->expected / 1048576.0;
        if (up->expected == 0) {
            return str8_fmt(up->arena, "Baixando o MentorIA %.*s… %.1f MB", (int) v.len,
                            (const char *) v.data, got);
        }
        Str8 text = str8_fmt(up->arena, "Baixando o MentorIA %.*s… %.1f de %.1f MB", (int) v.len,
                             (const char *) v.data, got, total);
        for (u64 i = 0; i < text.len; i++) {
            if (text.data[i] == '.' && i > 0 && text.data[i - 1] >= '0' &&
                text.data[i - 1] <= '9') {
                ((u8 *) text.data)[i] = ','; // a vírgula decimal
            }
        }
        return text;
    }
    case UPD_WORK:
        return S8("Conferindo e instalando a versão nova…");
    case UPD_UNDO:
        return S8("A versão nova não abriu: voltando à de antes…");
    default:
        return (Str8) {0};
    }
}

#ifdef ATU_CHAVE_DE_TESTE
// Só nas builds do teste de ponta a ponta: a versão nova que não abre
// (MENTORIA_ATUALIZACAO_FALHAR): "cair" sai antes de avisar "pronta"; "migrar" faz antes o que uma
// migração faria (a cópia em backup/ e o banco mudado), para o desfazer pôr a cópia de volta.
static void upd_test_failure(Platform_Update *up, Platform_DbJob *job)
{
    const char *mode = SDL_getenv("MENTORIA_ATUALIZACAO_FALHAR");
    if (!up->confirm || mode == nullptr || mode[0] == '\0') {
        return;
    }
    if (strcmp(mode, "migrar") == 0 && job != nullptr && job->db != nullptr) {
        u64 slash = job->path.len;
        while (slash > 0 && job->path.data[slash - 1] != '/') {
            slash--;
        }
        Str8 dir = str8_path_join(up->arena, str8_prefix(job->path, slash - 1), S8("backup"));
        Str8 error = {0};
        (void) file_make_dirs(up->arena, dir, &error);
        (void) file_copy(up->arena, job->path,
                         str8_path_join(up->arena, dir, S8("teste-v999-20990101-000000.db")),
                         &error);
        (void) db_set_setting(job->db, up->arena, S8("teste_migrado"), S8("1"), &error);
        db_close(job->db);
        job->db = nullptr;
    }
    LOG_WARN("atualização (teste): esta versão cai antes de abrir (%s)", mode);
    _Exit(70);
}
#endif

// Um passo da atualização, a cada quadro da abertura, com o banco já aberto (`job` pronto).
static Upd_Step platform_update_step(Platform_Update *up, Platform_DbJob *job)
{
    Str8 reason = {0};
#ifdef ATU_CHAVE_DE_TESTE
    upd_test_failure(up, job);
#endif
    switch (up->state) {
    case UPD_OFF:
    case UPD_DONE:
        return up->state == UPD_DONE ? UPD_EXIT : UPD_GO;
    case UPD_WAIT_DB: {
        // A preferência: "procurar_atualizacoes" desligada, nenhum pedido sai e nada se instala.
        // Sem banco, nada.
        Str8 value = {0};
        Str8 error = {0};
        if (job->db == nullptr ||
            (db_get_setting(job->db, up->arena, S8(UPD_SETTING_SEARCH), &value, &error) &&
             str8_equal(value, S8("0")))) {
            up->state = UPD_OFF;
            return UPD_GO;
        }
        if (upd_ready_take(up)) {
            arena_clear(up->worker_arena);
            up->installed = false;
            (void) upd_worker_start(up, false);
            up->state = UPD_WORK;
            return UPD_WAIT;
        }
        up->net = net_create(upd_wake, nullptr);
        if (up->source.len == 0 && up->net == nullptr) {
            up->state = UPD_OFF;
            return UPD_GO;
        }
        if (up->source.len == 0) {
            net_get(up->net, ++up->request, S8(UPD_HOST_API), S8(UPD_PATH_LATEST), UPD_SMALL_MAX);
        }
        up->deadline_ns = SDL_GetTicksNS() + UPD_CHECK_WAIT_NS;
        up->state = UPD_CHECK;
        return UPD_WAIT;
    }
    case UPD_CHECK: {
        Str8 body = {0};
        if (up->source.len > 0) {
            body =
                upd_read_small(up->arena, str8_path_join(up->arena, up->source, S8("latest.json")));
        } else {
            Net_Result result = {0};
            if (net_take(up->net, up->arena, &result, 1) == 0) {
                if (SDL_GetTicksNS() < up->deadline_ns) {
                    return UPD_WAIT;
                }
                LOG_INFO("atualização: o GitHub não respondeu a tempo; a abertura segue");
                up->state = UPD_OFF;
                return UPD_GO;
            }
            if (result.status == NET_OK && result.http_status == 200) {
                body = result.body;
            }
        }
        if (!atu_release_versao(body, &up->next) ||
            atu_versao_comparar(up->next, up->current) <= 0) {
            up->state = UPD_OFF;
            return UPD_GO;
        }
        Str8 version = atu_versao_texto(up->arena, up->next);
        if (!upd_allowed_now(up, version)) {
            LOG_INFO("atualização: a %.*s fica só no aviso (recusada ou falhou há pouco)",
                     (int) version.len, (const char *) version.data);
            up->state = UPD_OFF;
            return UPD_GO;
        }
        if (up->next.parte[0] != up->current.parte[0]) {
            // shortcut: a versão MAJOR (que quebra o contrato com os agentes) só é avisada; a
            // pergunta na abertura ("Atualizar agora / Depois") vem com a primeira MAJOR.
            LOG_INFO("atualização: a %.*s é MAJOR e fica só no aviso", (int) version.len,
                     (const char *) version.data);
            up->state = UPD_OFF;
            return UPD_GO;
        }
        u64 free_bytes = 0;
        Str8 free_error = {0};
        if (file_disk_free(up->arena, up->dir, &free_bytes, &free_error) &&
            free_bytes < UPD_FREE_MIN) {
            // Não é culpa da versão: não conta falha, e a próxima abertura tenta de novo.
            LOG_WARN("atualização: a %.*s espera: %llu MB livres no disco (pede %llu)",
                     (int) version.len, (const char *) version.data,
                     (unsigned long long) (free_bytes >> 20u),
                     (unsigned long long) (UPD_FREE_MIN >> 20u));
            up->state = UPD_OFF;
            return UPD_GO;
        }
        LOG_INFO("atualização: a %.*s saiu; baixando", (int) version.len,
                 (const char *) version.data);
        up->downloads_ns = SDL_GetTicksNS();
        if (!upd_download_start(up, S8(ATU_SOMAS_NOME))) {
            return upd_give_up(up, S8("o download não começou"), true);
        }
        up->state = UPD_SUMS;
#ifdef ATU_CHAVE_DE_TESTE
        // O teste de ponta a ponta: a rede "lenta" (os downloads da pasta local são instantâneos),
        // para o caminho em segundo plano.
        const char *slow = SDL_getenv("MENTORIA_ATUALIZACAO_DEVAGAR");
        if (slow != nullptr && slow[0] != '\0') {
            up->background = true;
            LOG_INFO("atualização (teste): a rede lenta; o download segue com o app aberto");
            return UPD_GO;
        }
#endif
        return UPD_WAIT;
    }
    case UPD_SUMS:
    case UPD_SIGNATURE:
    case UPD_PACKAGE: {
        i32 poll = upd_download_poll(up, &reason);
        if (poll < 0) {
            return upd_give_up(up, reason, true);
        }
        if (poll == 0) {
            if (!up->background && upd_splash_too_long(up)) {
                // A rede é lenta: o app abre como sempre, e o download segue com ele aberto.
                up->background = true;
                Str8 version = atu_versao_texto(up->arena, up->next);
                LOG_INFO("atualização: o download da %.*s vai demorar; ele segue com o app aberto "
                         "e a versão instala na próxima abertura",
                         (int) version.len, (const char *) version.data);
                return UPD_GO;
            }
            return UPD_WAIT;
        }
        if (up->state == UPD_SUMS) {
            up->sums = upd_read_small(up->arena, up->file);
            if (up->sums.len == 0 || !upd_download_start(up, S8(ATU_ASSINATURA_NOME))) {
                return upd_give_up(up, S8("o SHA256SUMS do release não veio"), true);
            }
            up->state = UPD_SIGNATURE;
            return UPD_WAIT;
        }
        if (up->state == UPD_SIGNATURE) {
            u32 total = 0;
            const Atu_Chave *keys = atu_chaves(&total);
            Str8 signature = upd_read_small(up->arena, up->file);
            if (!atu_assinatura_confere(up->sums, signature, keys, total)) {
                return upd_give_up(up,
                                   S8("a assinatura do release não confere com as chaves do "
                                      "programa: nada foi instalado"),
                                   true);
            }
            Str8 name = atu_pacote_nome(up->arena, up->next, UPD_SYSTEM);
            u8 digest[SHA256_DIGEST_BYTES];
            if (!atu_somas_resumo(up->sums, name, digest) || !upd_download_start(up, name)) {
                return upd_give_up(up, S8("o release não traz o pacote deste sistema"), true);
            }
            up->package_ns = SDL_GetTicksNS();
            up->state = UPD_PACKAGE;
            return UPD_WAIT;
        }
        if (up->background) {
            // Baixado com o app aberto: nada se instala agora; a próxima abertura instala.
            upd_ready_keep(up);
            up->state = UPD_OFF;
            return UPD_GO;
        }
        arena_clear(up->worker_arena);
        up->installed = false;
        (void) upd_worker_start(up, false);
        up->state = UPD_WORK;
        return UPD_WAIT;
    }
    case UPD_WORK:
    case UPD_UNDO: {
        if (SDL_GetAtomicInt(&up->worker_done) == 0) {
            return UPD_WAIT;
        }
        if (up->worker != nullptr) {
            SDL_WaitThread(up->worker, nullptr);
            up->worker = nullptr;
        }
        if (up->state == UPD_UNDO) {
            upd_clear_work(up);
            Str8 version = atu_versao_texto(up->arena, up->next);
            upd_state_note(up, str8_fmt(up->arena, "recusada %.*s", (int) version.len,
                                        (const char *) version.data));
            up->failed_version = version;
            up->failure = S8("A versão nova não abriu neste computador e foi desfeita.");
            up->state = UPD_OFF;
            return UPD_REOPEN_DB;
        }
        if (!up->worker_ok) {
            Str8 error = str8_copy(up->arena, up->worker_error);
            if (up->installed) {
                // Instalou e não se confirmou (já desfeita pela thread): não tenta de novo.
                Str8 version = atu_versao_texto(up->arena, up->next);
                upd_state_note(up, str8_fmt(up->arena, "recusada %.*s", (int) version.len,
                                            (const char *) version.data));
                up->failed_version = version;
                up->failure = S8("A versão nova não instalou neste computador e foi desfeita.");
            }
            return upd_give_up(up, error, !up->installed);
        }
        Str8 error = {0};
        if (!upd_handover_start(up, job, &error)) {
            LOG_WARN("atualização: a versão nova não abriu (%.*s); desfazendo", (int) error.len,
                     (const char *) error.data);
            arena_clear(up->worker_arena);
            (void) upd_worker_start(up, true);
            up->state = UPD_UNDO;
            return UPD_WAIT;
        }
        up->state = UPD_HANDOVER;
        return UPD_WAIT;
    }
    case UPD_HANDOVER: {
        i32 poll = upd_handover_poll(up);
        if (poll == 0) {
            return UPD_WAIT;
        }
        if (poll > 0) {
            up->state = UPD_DONE;
            return UPD_EXIT;
        }
        LOG_WARN("atualização: a versão nova não abriu; desfazendo");
        arena_clear(up->worker_arena);
        (void) upd_worker_start(up, true);
        up->state = UPD_UNDO;
        return UPD_WAIT;
    }
    }
    return UPD_GO;
}

// Quanto da atualização já foi feito, de 0 a 1 (a barra da abertura anda com o download).
static f32 platform_update_fraction(const Platform_Update *up)
{
    if (up->background) {
        return 0.0f;
    }
    switch (up->state) {
    case UPD_PACKAGE:
        return up->expected > 0 ? 0.9f * (f32) MIN(up->received, up->expected) / (f32) up->expected
                                : 0.0f;
    case UPD_WORK:
    case UPD_HANDOVER:
    case UPD_UNDO:
        return 1.0f;
    default:
        return 0.0f;
    }
}

// Com o app aberto, a cada volta do laço: o download que passou do prazo da abertura segue pelo
// mesmo caminho dela (platform_update_step nos estados dos downloads, que não usam o banco); no
// fim, em vez de instalar, os arquivos ficam para a próxima abertura.
static void platform_update_background(Platform_Update *up)
{
    if (up->background &&
        (up->state == UPD_SUMS || up->state == UPD_SIGNATURE || up->state == UPD_PACKAGE)) {
        (void) platform_update_step(up, nullptr);
    }
}

// A versão que segue baixando em segundo plano ("X.Y.Z"; vazio, nenhuma): o app diz que ela entra
// na próxima abertura (app_update_pending).
static Str8 platform_update_pending(Platform_Update *up)
{
    return up->background ? atu_versao_texto(up->arena, up->next) : (Str8) {0};
}

// A abertura esconde a janela dela enquanto a nova abre (a da nova é que aparece).
static bool platform_update_handing_over(const Platform_Update *up)
{
    return up->state == UPD_HANDOVER;
}

// No primeiro quadro desta versão, se ela é a nova: o aviso "pronta" para a antiga, o diário
// confirmado e a limpeza do que guardava a de antes.
static void platform_update_shown(Platform_Update *up)
{
    if (!up->confirm || up->dir.len == 0) {
        return;
    }
    upd_signal(up, "pronta");
    Str8 journal = upd_read_small(up->arena, upd_path(up, UPD_JOURNAL));
    if (journal.len > 0) {
        if (up->previous_text.len == 0) {
            up->previous_text = str8_copy(up->arena, upd_kv(journal, S8("anterior")));
        }
        Str8 error = {0};
        (void) upd_journal_write(up->arena, up->dir, S8("confirmada"),
                                 upd_kv(journal, S8("anterior")), upd_kv(journal, S8("nova")),
                                 upd_kv(journal, S8("pasta")), &error);
    }
    LOG_INFO("atualização: esta versão (%s) abriu e ficou", APP_VERSION);
}

// Fechada pelo dono durante a abertura: a antiga não desfaz.
static void platform_update_closed(Platform_Update *up) { upd_signal(up, "fechada"); }

static void platform_update_end(Platform_Update *up)
{
    if (up->worker != nullptr) {
        SDL_WaitThread(up->worker, nullptr);
    }
    net_destroy(up->net);
    arena_destroy(up->worker_arena);
    arena_destroy(up->arena);
    *up = (Platform_Update) {0};
}
