// platform_net_winhttp.c — platform_net.h com o WinHTTP do Windows (nenhuma DLL nova): até
// NET_MAX_ACTIVE threads de trabalho, cada uma fazendo uma busca síncrona de cada vez, com o
// proxy do sistema (WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY), TLS verificado (o padrão), sem
// redirecionamento e com gzip/deflate quando o sistema descompacta. Um download grava o corpo no
// arquivo dele em pedaços de 64 KiB, com o andamento em contadores atômicos. Para cancelar na
// saída, net_destroy fecha os pedidos em andamento de outra thread (o jeito documentado de
// interromper uma chamada síncrona do WinHTTP), e a busca volta na hora com
// ERROR_WINHTTP_OPERATION_CANCELLED.
//
// Sob demanda e só do sistema: o .exe não importa a winhttp.dll (que não é uma KnownDLL: importada,
// o carregador a procuraria primeiro na pasta do .exe, onde alguém poderia plantar outra). A
// primeira busca a carrega com LoadLibraryExW(LOAD_LIBRARY_SEARCH_SYSTEM32), só do System32, acha
// as funções e abre a sessão e as threads; até lá, nada disso existe no processo. Sem ela, a rede
// fica indisponível com o motivo no log, e toda busca volta NET_OFFLINE. A DLL fica carregada até o
// processo sair.
//
// Unidade de compilação separada (build.sh, alvo windows): <windows.h> não entra na principal.
// Só usa a base (arenas, strings, log), que vem da libmentoria-dados.

// O Windows mínimo do programa (o 10: docs/arquitetura.md, "Compatibilidade"), antes do primeiro
// cabeçalho: as APIs dele (GetDpiForWindow) só são declaradas com ele, e o padrão do mingw-w64 muda
// (0x0A00 no do Arch, 0x0601 no do MSYS2).
#define _WIN32_WINNT 0x0A00

#include "platform/sdl3/platform_net.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <stdatomic.h>
#include <stddef.h> // offsetof

// As funções do WinHTTP que a rede usa, achadas por nome na DLL do sistema; os tipos são os das
// declarações do <winhttp.h> (typeof não chama nem referencia a função).
typedef struct Net_WinHttp {
    typeof(WinHttpOpen) *open;
    typeof(WinHttpSetTimeouts) *set_timeouts;
    typeof(WinHttpSetOption) *set_option;
    typeof(WinHttpConnect) *connect;
    typeof(WinHttpOpenRequest) *open_request;
    typeof(WinHttpSendRequest) *send_request;
    typeof(WinHttpReceiveResponse) *receive_response;
    typeof(WinHttpQueryHeaders) *query_headers;
    typeof(WinHttpQueryDataAvailable) *query_data_available;
    typeof(WinHttpReadData) *read_data;
    typeof(WinHttpCloseHandle) *close_handle;
} Net_WinHttp;

static_assert(sizeof(FARPROC) == sizeof(void (*)(void)));

static const struct {
    const char *name;
    size_t offset;
} NET_WINHTTP_SYMBOLS[] = {
    {"WinHttpOpen", offsetof(Net_WinHttp, open)},
    {"WinHttpSetTimeouts", offsetof(Net_WinHttp, set_timeouts)},
    {"WinHttpSetOption", offsetof(Net_WinHttp, set_option)},
    {"WinHttpConnect", offsetof(Net_WinHttp, connect)},
    {"WinHttpOpenRequest", offsetof(Net_WinHttp, open_request)},
    {"WinHttpSendRequest", offsetof(Net_WinHttp, send_request)},
    {"WinHttpReceiveResponse", offsetof(Net_WinHttp, receive_response)},
    {"WinHttpQueryHeaders", offsetof(Net_WinHttp, query_headers)},
    {"WinHttpQueryDataAvailable", offsetof(Net_WinHttp, query_data_available)},
    {"WinHttpReadData", offsetof(Net_WinHttp, read_data)},
    {"WinHttpCloseHandle", offsetof(Net_WinHttp, close_handle)},
};

// O WinHTTP do processo: carregado uma vez, na primeira busca, e nunca descarregado.
static Net_WinHttp net_http;

typedef struct Net_Job Net_Job;
struct Net_Job {
    Net_Job *next;
    Arena *arena; // o host, o caminho e o corpo; sai com o resultado
    u64 id;
    wchar_t *host;
    wchar_t *path;
    u32 max_bytes;
    u8 *body;
    u32 body_len;
    u32 body_capacity;
    Net_Status status;
    i32 http_status;
    // Um download: o arquivo (criado na thread de trabalho), o teto e o andamento.
    bool download;
    wchar_t *file_path;
    u64 max_download;
    _Atomic u64 received;
    _Atomic u64 expected;
    Str8 location; // o destino de um 3xx, na arena da busca
};

typedef struct Net_Worker {
    struct Net *net;
    HANDLE thread;
    HINTERNET request; // o pedido em andamento (para net_destroy o fechar); nullptr = nenhum
    bool closed;       // net_destroy fechou o pedido: a thread não o fecha de novo
} Net_Worker;

struct Net {
    Arena *arena; // a própria estrutura
    SRWLOCK lock; // protege as listas, `quit` e os pedidos das threads
    CONDITION_VARIABLE more;
    Net_Wake *wake;
    void *user;
    // A partida do WinHTTP, na primeira busca (só a thread principal lê e escreve estes dois).
    bool started; // net_start já rodou
    bool failed;  // e falhou: toda busca volta NET_OFFLINE, sem threads
    HINTERNET session;
    bool quit;
    Net_Job *queue;
    Net_Job *queue_last;
    Net_Job *done;
    Net_Worker workers[NET_MAX_ACTIVE];
    Net_Job *running[NET_MAX_ACTIVE]; // a busca de cada thread (net_progress)
};

// Carrega a winhttp.dll do System32 e acha as funções. false (com o motivo no log) se falhar. Uma
// vez por processo.
static bool net_http_load(void)
{
    static bool tried = false;
    static bool loaded = false;
    if (tried) {
        return loaded;
    }
    tried = true;
    HMODULE library = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (library == nullptr) {
        LOG_WARN("rede indisponível: a winhttp.dll do sistema não carregou (erro %lu)",
                 (unsigned long) GetLastError());
        return false;
    }
    Net_WinHttp http = {0};
    for (u32 i = 0; i < ARRAY_COUNT(NET_WINHTTP_SYMBOLS); i++) {
        FARPROC symbol = GetProcAddress(library, NET_WINHTTP_SYMBOLS[i].name);
        if (symbol == nullptr) {
            LOG_WARN("rede indisponível: a winhttp.dll do sistema não tem %s",
                     NET_WINHTTP_SYMBOLS[i].name);
            return false;
        }
        // Um ponteiro de função para outro de outro tipo, byte a byte: o tipo certo é o do campo.
        memcpy((u8 *) &http + NET_WINHTTP_SYMBOLS[i].offset, &symbol, sizeof symbol);
    }
    net_http = http;
    loaded = true;
    return true;
}

// UTF-8 → UTF-16 na arena (o host e o caminho já são ASCII, conferidos por quem chama).
static wchar_t *net_wide(Arena *arena, Str8 text)
{
    wchar_t *out = PUSH_ARRAY(arena, wchar_t, text.len + 1u);
    int count = MultiByteToWideChar(CP_UTF8, 0, (const char *) text.data, (int) text.len, out,
                                    (int) text.len);
    out[count > 0 ? count : 0] = L'\0';
    return out;
}

static bool net_body_reserve(Net_Job *job, u32 needed)
{
    if (needed <= job->body_capacity) {
        return true;
    }
    u32 capacity = MAX(needed, MIN(job->max_bytes, MAX(job->body_capacity * 2u, (u32) KB(16))));
    u8 *body = PUSH_ARRAY_NO_ZERO(job->arena, u8, capacity);
    if (job->body_len > 0) {
        memcpy(body, job->body, job->body_len);
    }
    job->body = body;
    job->body_capacity = capacity;
    return true;
}

// O cabeçalho `query` (WINHTTP_QUERY_LOCATION) do pedido em UTF-8, na arena; vazio se não há.
static Str8 net_header_text(Arena *arena, HINTERNET request, DWORD query)
{
    wchar_t buffer[2048];
    DWORD size = sizeof buffer;
    if (!net_http.query_headers(request, query, WINHTTP_HEADER_NAME_BY_INDEX, buffer, &size,
                                WINHTTP_NO_HEADER_INDEX)) {
        return (Str8) {0};
    }
    int chars = (int) (size / sizeof(wchar_t));
    int bytes = WideCharToMultiByte(CP_UTF8, 0, buffer, chars, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) {
        return (Str8) {0};
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) bytes);
    (void) WideCharToMultiByte(CP_UTF8, 0, buffer, chars, (char *) out, bytes, nullptr, nullptr);
    return str8(out, (u64) bytes);
}

// O corpo de um download, do pedido para o arquivo, em pedaços. false (com o status em `job`) se a
// rede, o disco, o teto ou o tempo pararem no meio.
static bool net_download_body(Net_Job *job, HINTERNET request, HANDLE file, ULONGLONG deadline)
{
    u64 length = 0;
    DWORD size = sizeof length;
    if (net_http.query_headers(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64,
                               WINHTTP_HEADER_NAME_BY_INDEX, &length, &size,
                               WINHTTP_NO_HEADER_INDEX)) {
        atomic_store(&job->expected, length);
    }
    u8 *chunk = PUSH_ARRAY_NO_ZERO(job->arena, u8, 64u * 1024u);
    for (;;) {
        if (GetTickCount64() > deadline) {
            job->status = NET_TIMEOUT;
            return false;
        }
        DWORD got = 0;
        if (!net_http.read_data(request, chunk, 64u * 1024u, &got)) {
            return false; // o motivo fica no GetLastError
        }
        if (got == 0) {
            return true; // fim do corpo
        }
        u64 received = atomic_load(&job->received);
        if (received + got > job->max_download) {
            job->status = NET_TOO_LARGE;
            return false;
        }
        DWORD written = 0;
        if (!WriteFile(file, chunk, got, &written, nullptr) || written != got) {
            job->status = NET_DISK;
            return false;
        }
        atomic_store(&job->received, received + got);
    }
}

// Uma busca do começo ao fim, na thread `worker`.
static void net_run(Net_Worker *worker, Net_Job *job)
{
    Net *net = worker->net;
    // shortcut: no Windows o tempo-limite vale por fase (nome, conexão, envio, resposta: 10 s
    // cada) e é conferido de novo entre as leituras do corpo; um servidor que trava no meio de
    // uma fase pode levar mais que 10 s no total. Resolver com WinHTTP assíncrono se incomodar.
    ULONGLONG deadline =
        GetTickCount64() + (job->download ? NET_DOWNLOAD_TIMEOUT_MS : NET_TIMEOUT_MS);
    job->status = NET_OK;
    HINTERNET connect = net_http.connect(net->session, job->host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (connect == nullptr) {
        job->status = NET_OFFLINE;
        return;
    }
    HINTERNET request =
        net_http.open_request(connect, L"GET", job->path, nullptr, WINHTTP_NO_REFERER,
                              WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (request == nullptr) {
        net_http.close_handle(connect);
        job->status = NET_OFFLINE;
        return;
    }
    AcquireSRWLockExclusive(&net->lock);
    bool quit = net->quit;
    worker->request = quit ? nullptr : request;
    worker->closed = false;
    ReleaseSRWLockExclusive(&net->lock);
    bool ok = !quit;
    if (ok) {
        DWORD disable = WINHTTP_DISABLE_REDIRECTS;
        (void) net_http.set_option(request, WINHTTP_OPTION_DISABLE_FEATURE, &disable,
                                   sizeof disable);
        if (job->download) {
            // A leitura parada por NET_DOWNLOAD_STALL_MS cai (o total vai por `deadline`).
            int stall = (int) NET_DOWNLOAD_STALL_MS;
            int phase = (int) NET_TIMEOUT_MS;
            (void) net_http.set_timeouts(request, phase, phase, phase, stall);
        }
        ok = net_http.send_request(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
             net_http.receive_response(request, nullptr);
    }
    if (ok) {
        DWORD status = 0;
        DWORD size = sizeof status;
        ok = net_http.query_headers(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                    WINHTTP_NO_HEADER_INDEX);
        job->http_status = (i32) status;
        if (status >= 300 && status < 400) {
            job->location = net_header_text(job->arena, request, WINHTTP_QUERY_LOCATION);
        }
    }
    if (ok && job->download) {
        HANDLE file = CreateFileW(job->file_path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            job->status = NET_DISK;
        } else {
            ok = net_download_body(job, request, file, deadline) || job->status != NET_OK;
            if (!CloseHandle(file) && job->status == NET_OK) {
                job->status = NET_DISK;
            }
        }
    }
    while (ok && !job->download) {
        if (GetTickCount64() > deadline) {
            job->status = NET_TIMEOUT;
            break;
        }
        DWORD available = 0;
        if (!net_http.query_data_available(request, &available)) {
            ok = false;
            break;
        }
        if (available == 0) {
            break; // fim do corpo
        }
        if ((u64) job->body_len + available > job->max_bytes) {
            job->status = NET_TOO_LARGE;
            break;
        }
        net_body_reserve(job, job->body_len + (u32) available);
        DWORD got = 0;
        if (!net_http.read_data(request, job->body + job->body_len, available, &got)) {
            ok = false;
            break;
        }
        if (got == 0) {
            break;
        }
        job->body_len += (u32) got;
    }
    DWORD error = ok ? 0 : GetLastError();
    AcquireSRWLockExclusive(&net->lock);
    bool closed = worker->closed;
    worker->request = nullptr;
    ReleaseSRWLockExclusive(&net->lock);
    if (!closed) {
        net_http.close_handle(request);
    }
    net_http.close_handle(connect);
    if (quit || closed || error == ERROR_WINHTTP_OPERATION_CANCELLED) {
        job->status = NET_CANCELLED;
    } else if (!ok && job->status == NET_OK) {
        job->status = error == ERROR_WINHTTP_TIMEOUT ? NET_TIMEOUT : NET_OFFLINE;
    }
}

// Pronta (com qualquer resultado): vai para a lista que net_take entrega, e o laço acorda.
static void net_job_deliver(Net *net, Net_Job *job)
{
    AcquireSRWLockExclusive(&net->lock);
    job->next = net->done;
    net->done = job;
    ReleaseSRWLockExclusive(&net->lock);
    net->wake(net->user);
}

static DWORD WINAPI net_worker(LPVOID param)
{
    Net_Worker *worker = param;
    Net *net = worker->net;
    for (;;) {
        AcquireSRWLockExclusive(&net->lock);
        while (!net->quit && net->queue == nullptr) {
            SleepConditionVariableSRW(&net->more, &net->lock, INFINITE, 0);
        }
        if (net->quit) {
            ReleaseSRWLockExclusive(&net->lock);
            break;
        }
        Net_Job *job = net->queue;
        net->queue = job->next;
        net->queue_last = net->queue != nullptr ? net->queue_last : nullptr;
        job->next = nullptr;
        for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
            if (&net->workers[i] == worker) {
                net->running[i] = job;
            }
        }
        ReleaseSRWLockExclusive(&net->lock);

        net_run(worker, job);
        AcquireSRWLockExclusive(&net->lock);
        for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
            if (net->running[i] == job) {
                net->running[i] = nullptr;
            }
        }
        ReleaseSRWLockExclusive(&net->lock);
        net_job_deliver(net, job);
    }
    scratch_release_thread();
    return 0;
}

static void net_jobs_free(Net_Job *job)
{
    while (job != nullptr) {
        Net_Job *next = job->next;
        arena_destroy(job->arena); // o próprio job mora nela
        job = next;
    }
}

// A partida da rede, na primeira busca: a DLL, a sessão e as threads. Em falha (o motivo no log),
// `failed`, e as buscas voltam NET_OFFLINE.
static void net_start(Net *net)
{
    net->started = true;
    net->failed = true;
    if (!net_http_load()) {
        return;
    }
    HINTERNET session = net_http.open(L"" NET_USER_AGENT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr) {
        // Windows antes do 8.1 não tem o proxy automático: o proxy padrão do WinHTTP.
        session = net_http.open(L"" NET_USER_AGENT, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (session == nullptr) {
        LOG_WARN("rede indisponível: o WinHTTP não abriu (erro %lu)",
                 (unsigned long) GetLastError());
        return;
    }
    int timeout = (int) NET_TIMEOUT_MS;
    (void) net_http.set_timeouts(session, timeout, timeout, timeout, timeout);
    DWORD decompression = WINHTTP_DECOMPRESSION_FLAG_ALL;
    (void) net_http.set_option(session, WINHTTP_OPTION_DECOMPRESSION, &decompression,
                               sizeof decompression); // falha antes do Windows 8.1: sem compressão
    net->session = session;
    u32 started = 0;
    for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
        Net_Worker *worker = &net->workers[i];
        worker->net = net;
        worker->thread = CreateThread(nullptr, 0, net_worker, worker, 0, nullptr);
        if (worker->thread == nullptr) {
            LOG_WARN("rede: thread de trabalho %u não iniciou (erro %lu)", i,
                     (unsigned long) GetLastError());
        } else {
            started++;
        }
    }
    // Sem nenhuma thread, nada atenderia a fila.
    net->failed = started == 0;
}

Net *net_create(Net_Wake *wake, void *user)
{
    ASSERT(wake != nullptr);
    Arena *arena = arena_create(KB(4));
    Net *net = PUSH_STRUCT(arena, Net);
    *net = (Net) {.arena = arena, .wake = wake, .user = user};
    InitializeSRWLock(&net->lock);
    InitializeConditionVariable(&net->more);
    return net;
}

void net_destroy(Net *net)
{
    if (net == nullptr) {
        return;
    }
    // Os pedidos em andamento passam a ser desta thread (a de trabalho não os fecha mais) e são
    // fechados fora da trava: a chamada síncrona de cada thread volta na hora, cancelada.
    HINTERNET running[NET_MAX_ACTIVE] = {0};
    AcquireSRWLockExclusive(&net->lock);
    net->quit = true;
    for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
        Net_Worker *worker = &net->workers[i];
        running[i] = worker->request;
        worker->closed = worker->request != nullptr;
        worker->request = nullptr;
    }
    WakeAllConditionVariable(&net->more);
    ReleaseSRWLockExclusive(&net->lock);
    for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
        if (running[i] != nullptr) {
            net_http.close_handle(running[i]);
        }
    }
    bool stuck = false;
    for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
        HANDLE thread = net->workers[i].thread;
        if (thread != nullptr) {
            // Cancelada, a busca volta em milissegundos; o limite só protege a saída de um
            // sistema que não cancele.
            stuck = stuck || WaitForSingleObject(thread, 2000) != WAIT_OBJECT_0;
            CloseHandle(thread); // não para a thread: só solta o handle
        }
    }
    if (stuck) {
        // Uma thread ainda roda e usa a trava, a sessão e as listas, que moram em net->arena:
        // liberá-las seria uso após liberação. O processo está saindo e devolve tudo.
        LOG_WARN("rede: uma thread não terminou a tempo; o processo sai sem esperar por ela");
        return;
    }
    net_jobs_free(net->queue);
    net_jobs_free(net->done);
    if (net->session != nullptr) {
        net_http.close_handle(net->session);
    }
    arena_destroy(net->arena);
}

// Uma busca nova (de net_get ou net_download) na arena dela.
static Net_Job *net_job_new(u64 id, Str8 host, Str8 path)
{
    Arena *arena = arena_create(KB(64));
    Net_Job *job = PUSH_STRUCT(arena, Net_Job);
    *job = (Net_Job) {
        .arena = arena,
        .id = id,
        .host = net_wide(arena, host),
        .path = net_wide(arena, path),
    };
    return job;
}

// Para a fila (ou, sem o WinHTTP, já respondida como sem rede).
static void net_enqueue(Net *net, Net_Job *job)
{
    if (net->failed) {
        job->status = NET_OFFLINE; // sem o WinHTTP: a resposta sai no próximo quadro
        net_job_deliver(net, job);
        return;
    }
    AcquireSRWLockExclusive(&net->lock);
    if (net->queue_last != nullptr) {
        net->queue_last->next = job;
    } else {
        net->queue = job;
    }
    net->queue_last = job;
    WakeConditionVariable(&net->more);
    ReleaseSRWLockExclusive(&net->lock);
}

void net_get(Net *net, u64 id, Str8 host, Str8 path, u32 max_bytes)
{
    ASSERT(net != nullptr && max_bytes > 0);
    if (!net->started) {
        net_start(net);
    }
    Net_Job *job = net_job_new(id, host, path);
    job->max_bytes = max_bytes;
    net_enqueue(net, job);
}

void net_download(Net *net, u64 id, Str8 host, Str8 path, Str8 file, u64 max_bytes)
{
    ASSERT(net != nullptr && max_bytes > 0 && file.len > 0);
    if (!net->started) {
        net_start(net);
    }
    Net_Job *job = net_job_new(id, host, path);
    job->download = true;
    job->file_path = net_wide(job->arena, file);
    job->max_download = max_bytes;
    net_enqueue(net, job);
}

bool net_progress(Net *net, u64 id, u64 *received, u64 *total)
{
    ASSERT(net != nullptr && received != nullptr && total != nullptr);
    bool found = false;
    AcquireSRWLockExclusive(&net->lock);
    for (u32 i = 0; i < NET_MAX_ACTIVE && !found; i++) {
        Net_Job *job = net->running[i];
        if (job != nullptr && job->id == id) {
            *received = atomic_load(&job->received);
            *total = atomic_load(&job->expected);
            found = true;
        }
    }
    for (Net_Job *job = net->queue; job != nullptr && !found; job = job->next) {
        if (job->id == id) {
            *received = 0;
            *total = 0;
            found = true;
        }
    }
    ReleaseSRWLockExclusive(&net->lock);
    return found;
}

u32 net_take(Net *net, Arena *arena, Net_Result *out, u32 capacity)
{
    AcquireSRWLockExclusive(&net->lock);
    Net_Job *done = net->done;
    u32 count = 0;
    Net_Job *keep = nullptr;
    while (done != nullptr) {
        Net_Job *job = done;
        done = done->next;
        if (count == capacity) {
            job->next = keep;
            keep = job;
            continue;
        }
        // Só uma resposta completa leva status e corpo (o contrato de Net_Result).
        bool ok = job->status == NET_OK;
        out[count++] = (Net_Result) {
            .id = job->id,
            .status = job->status,
            .http_status = ok ? job->http_status : 0,
            .body = ok && !job->download ? str8_copy(arena, str8(job->body, job->body_len))
                                         : (Str8) {0},
            .location = ok ? str8_copy(arena, job->location) : (Str8) {0},
            .received = atomic_load(&job->received),
        };
        arena_destroy(job->arena);
    }
    net->done = keep;
    ReleaseSRWLockExclusive(&net->lock);
    return count;
}
