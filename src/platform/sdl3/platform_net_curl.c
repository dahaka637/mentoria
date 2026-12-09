// platform_net_curl.c — platform_net.h com a libcurl do sistema (Linux): uma thread de rede com
// um "multi" da libcurl, que conduz até NET_MAX_ACTIVE buscas ao mesmo tempo sem bloquear em
// nenhuma (nome, conexão e TLS são assíncronos dentro da libcurl). A thread dorme em
// curl_multi_poll sem prazo próprio (parada, nada acorda: só os prazos da libcurl, com busca em
// andamento); net_get e net_destroy a acordam com curl_multi_wakeup, então cancelar na saída é
// imediato. Só https (CURLOPT_PROTOCOLS_STR), sem redirecionamento, com verificação do
// certificado (o padrão) e corpo limitado na escrita e pelo tamanho anunciado. Um download grava o
// corpo no arquivo dele na mesma escrita, com o andamento em contadores atômicos.
//
// Sob demanda: o programa não é ligado à libcurl. A primeira busca carrega a libcurl.so.4 do
// sistema (dlopen), acha as funções (dlsym), inicia a libcurl e a thread; até lá, nem a libcurl nem
// as 20 bibliotecas que ela puxa (o TLS, o HTTP/2 e o HTTP/3, o Kerberos...) entram no processo, e
// a abertura do app não paga por elas (medido, com a divisão em bibliotecas junto: a janela abre
// com 60 bibliotecas em vez de 79, e com 205,2 ms de CPU e 125,3 MB de pico em vez de 222,8 ms e
// 129,5 MB; docs/arquitetura.md, "Rede").
// Sem a libcurl (ou com uma anterior à 8.0), a rede fica indisponível com o motivo no log, uma vez,
// e toda busca volta NET_OFFLINE: o app segue, como sem conexão. A biblioteca fica carregada até o
// processo sair (dlclose com o OpenSSL dentro é arriscado e não devolve nada que importe).
//
// Entra na unidade principal (usa as threads do SDL). Do <curl/curl.h> só vêm os tipos e as
// constantes; nenhuma função dele é chamada pelo nome.

#include "platform/sdl3/platform_net.h"

#include <curl/curl.h>
#include <dlfcn.h>
#include <stdatomic.h>
#include <stddef.h> // offsetof
#include <stdio.h>

#define NET_CURL_LIBRARY "libcurl.so.4" // o soname da libcurl 7 e 8
#define NET_CURL_MINIMUM 0x080000u      // 8.0: CURLOPT_PROTOCOLS_STR e curl_multi_poll/wakeup

// As funções da libcurl que a rede usa, achadas por nome na biblioteca carregada; os tipos são os
// das declarações do <curl/curl.h> (typeof não chama nem referencia a função).
typedef struct Net_Curl {
    typeof(curl_global_init) *global_init;
    typeof(curl_global_cleanup) *global_cleanup;
    typeof(curl_version_info) *version_info;
    typeof(curl_easy_init) *easy_init;
    typeof(curl_easy_setopt) *easy_setopt;
    typeof(curl_easy_getinfo) *easy_getinfo;
    typeof(curl_easy_cleanup) *easy_cleanup;
    typeof(curl_multi_init) *multi_init;
    typeof(curl_multi_setopt) *multi_setopt;
    typeof(curl_multi_add_handle) *multi_add_handle;
    typeof(curl_multi_remove_handle) *multi_remove_handle;
    typeof(curl_multi_perform) *multi_perform;
    typeof(curl_multi_info_read) *multi_info_read;
    typeof(curl_multi_poll) *multi_poll;
    typeof(curl_multi_wakeup) *multi_wakeup;
    typeof(curl_multi_cleanup) *multi_cleanup;
} Net_Curl;

// O dlsym devolve void *, que o POSIX garante ter a mesma representação de um ponteiro de função:
// a cópia é byte a byte (o C não converte um no outro).
static_assert(sizeof(void *) == sizeof(void (*)(void)));

static const struct {
    const char *name;
    size_t offset;
} NET_CURL_SYMBOLS[] = {
    {"curl_global_init", offsetof(Net_Curl, global_init)},
    {"curl_global_cleanup", offsetof(Net_Curl, global_cleanup)},
    {"curl_version_info", offsetof(Net_Curl, version_info)},
    {"curl_easy_init", offsetof(Net_Curl, easy_init)},
    {"curl_easy_setopt", offsetof(Net_Curl, easy_setopt)},
    {"curl_easy_getinfo", offsetof(Net_Curl, easy_getinfo)},
    {"curl_easy_cleanup", offsetof(Net_Curl, easy_cleanup)},
    {"curl_multi_init", offsetof(Net_Curl, multi_init)},
    {"curl_multi_setopt", offsetof(Net_Curl, multi_setopt)},
    {"curl_multi_add_handle", offsetof(Net_Curl, multi_add_handle)},
    {"curl_multi_remove_handle", offsetof(Net_Curl, multi_remove_handle)},
    {"curl_multi_perform", offsetof(Net_Curl, multi_perform)},
    {"curl_multi_info_read", offsetof(Net_Curl, multi_info_read)},
    {"curl_multi_poll", offsetof(Net_Curl, multi_poll)},
    {"curl_multi_wakeup", offsetof(Net_Curl, multi_wakeup)},
    {"curl_multi_cleanup", offsetof(Net_Curl, multi_cleanup)},
};

// A libcurl do processo: carregada uma vez, na primeira busca, e nunca descarregada.
static Net_Curl net_curl;

typedef struct Net_Job Net_Job;
struct Net_Job {
    Net_Job *next;
    Arena *arena; // a URL e o corpo; sai com o resultado
    u64 id;
    const char *url;
    u32 max_bytes;
    u8 *body;
    u32 body_len;
    u32 body_capacity;
    bool too_large;
    Net_Status status;
    i32 http_status;
    CURL *easy;
    // Um download: o arquivo (aberto na thread da rede), o teto e o andamento (lido pela
    // principal).
    bool download;
    bool disk_error;
    const char *file_path;
    FILE *file;
    u64 max_download;
    _Atomic u64 received;
    _Atomic u64 expected;
    Str8 location; // o destino de um 3xx, na arena da busca
};

struct Net {
    Arena *arena;    // a própria estrutura
    SDL_Mutex *lock; // protege as listas e `quit`
    Net_Wake *wake;
    void *user;
    // A partida da libcurl, na primeira busca (só a thread principal lê e escreve estes dois).
    bool started; // net_start já rodou
    bool failed;  // e falhou: toda busca volta NET_OFFLINE, sem thread
    SDL_Thread *thread;
    CURLM *multi;
    bool quit;
    bool abandoned; // havia busca em andamento na saída (talvez resolvendo o nome)
    Net_Job *queue; // esperando vaga, na ordem de chegada
    Net_Job *queue_last;
    Net_Job *done; // terminadas, para net_take (na ordem inversa; a ordem não importa)
    Net_Job *active[NET_MAX_ACTIVE];
};

static void net_job_free(Net_Job *job)
{
    if (job->easy != nullptr) {
        net_curl.easy_cleanup(job->easy);
    }
    if (job->file != nullptr) {
        (void) fclose(job->file);
    }
    arena_destroy(job->arena); // o próprio job mora nela
}

static void net_jobs_free(Net_Job *job)
{
    while (job != nullptr) {
        Net_Job *next = job->next;
        net_job_free(job);
        job = next;
    }
}

// Carrega a libcurl e acha as funções dela. false (com o motivo no log) se ela falta, não tem
// alguma das funções ou é anterior à 8.0. Uma vez por processo: depois da primeira, devolve o
// mesmo resultado.
static bool net_curl_load(void)
{
    static bool tried = false;
    static bool loaded = false;
    if (tried) {
        return loaded;
    }
    tried = true;
    void *library = dlopen(NET_CURL_LIBRARY, RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr) {
        const char *reason = dlerror();
        LOG_WARN("rede indisponível: a libcurl não foi encontrada (%s); sem ela, os títulos e as "
                 "miniaturas do YouTube não são buscados (instale a libcurl 8, no Arch: pacman -S "
                 "curl)",
                 reason != nullptr ? reason : NET_CURL_LIBRARY);
        return false;
    }
    Net_Curl curl = {0};
    for (u32 i = 0; i < ARRAY_COUNT(NET_CURL_SYMBOLS); i++) {
        void *symbol = dlsym(library, NET_CURL_SYMBOLS[i].name);
        if (symbol == nullptr) {
            LOG_WARN("rede indisponível: a " NET_CURL_LIBRARY
                     " do sistema não tem %s (o app precisa "
                     "da libcurl 8.0 ou mais nova)",
                     NET_CURL_SYMBOLS[i].name);
            return false;
        }
        memcpy((u8 *) &curl + NET_CURL_SYMBOLS[i].offset, &symbol, sizeof symbol);
    }
    curl_version_info_data *version = curl.version_info(CURLVERSION_NOW);
    if (version == nullptr || version->version_num < NET_CURL_MINIMUM) {
        LOG_WARN(
            "rede indisponível: a libcurl do sistema é a %s; o app precisa da 8.0 ou mais nova",
            version != nullptr ? version->version : "?");
        return false;
    }
    net_curl = curl;
    loaded = true;
    LOG_DEBUG("rede: libcurl %s (%s)", version->version,
              version->ssl_version != nullptr ? version->ssl_version : "sem TLS");
    return true;
}

// Corpo recebido em pedaços: cresce dobrando, na arena da busca, até max_bytes; passou disso, a
// busca é cortada (devolver menos do que veio aborta a transferência).
static size_t net_write(char *data, size_t size, size_t count, void *user)
{
    Net_Job *job = user;
    u64 bytes = (u64) size * (u64) count;
    if (job->download) {
        u64 received = atomic_load(&job->received);
        if (received + bytes > job->max_download) {
            job->too_large = true;
            return 0;
        }
        if (received == 0) {
            curl_off_t length = -1;
            (void) net_curl.easy_getinfo(job->easy, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length);
            atomic_store(&job->expected, length > 0 ? (u64) length : 0u);
        }
        if (fwrite(data, 1, bytes, job->file) != bytes) {
            job->disk_error = true;
            return 0;
        }
        atomic_store(&job->received, received + bytes);
        return bytes;
    }
    if ((u64) job->body_len + bytes > job->max_bytes) {
        job->too_large = true;
        return 0;
    }
    u32 needed = job->body_len + (u32) bytes;
    if (needed > job->body_capacity) {
        u32 capacity = MAX(needed, MIN(job->max_bytes, MAX(job->body_capacity * 2u, (u32) KB(16))));
        u8 *body = PUSH_ARRAY_NO_ZERO(job->arena, u8, capacity);
        if (job->body_len > 0) {
            memcpy(body, job->body, job->body_len);
        }
        job->body = body;
        job->body_capacity = capacity;
    }
    memcpy(job->body + job->body_len, data, bytes);
    job->body_len = needed;
    return bytes;
}

// Começa uma busca no multi. false se a libcurl recusou (vira NET_OFFLINE).
static bool net_job_start(Net *net, Net_Job *job)
{
    job->easy = net_curl.easy_init();
    if (job->easy == nullptr) {
        return false;
    }
    CURL *e = job->easy;
    typeof(curl_easy_setopt) *set = net_curl.easy_setopt;
    if (job->download) {
        job->file = fopen(job->file_path, "wbe"); // 'e': O_CLOEXEC, nenhum filho o herda
        if (job->file == nullptr) {
            job->disk_error = true;
            return false;
        }
    }
    // O download tem outro tempo: o total maior, e a conexão parada (menos de 1 byte/s por
    // NET_DOWNLOAD_STALL_MS) cai antes.
    long total_ms = (long) (job->download ? NET_DOWNLOAD_TIMEOUT_MS : NET_TIMEOUT_MS);
    curl_off_t max = (curl_off_t) (job->download ? job->max_download : job->max_bytes);
    bool ok = set(e, CURLOPT_URL, job->url) == CURLE_OK &&
              set(e, CURLOPT_PROTOCOLS_STR, "https") == CURLE_OK &&
              set(e, CURLOPT_FOLLOWLOCATION, 0L) == CURLE_OK &&
              set(e, CURLOPT_NOSIGNAL, 1L) == CURLE_OK &&
              set(e, CURLOPT_TIMEOUT_MS, total_ms) == CURLE_OK &&
              set(e, CURLOPT_CONNECTTIMEOUT_MS, (long) NET_TIMEOUT_MS) == CURLE_OK &&
              set(e, CURLOPT_USERAGENT, NET_USER_AGENT) == CURLE_OK &&
              set(e, CURLOPT_ACCEPT_ENCODING, "") == CURLE_OK &&
              set(e, CURLOPT_MAXFILESIZE_LARGE, max) == CURLE_OK &&
              set(e, CURLOPT_WRITEFUNCTION, net_write) == CURLE_OK &&
              set(e, CURLOPT_WRITEDATA, job) == CURLE_OK &&
              set(e, CURLOPT_PRIVATE, job) == CURLE_OK;
    if (ok && job->download) {
        ok = set(e, CURLOPT_LOW_SPEED_LIMIT, 1L) == CURLE_OK &&
             set(e, CURLOPT_LOW_SPEED_TIME, (long) (NET_DOWNLOAD_STALL_MS / 1000u)) == CURLE_OK;
    }
    return ok && net_curl.multi_add_handle(net->multi, e) == CURLM_OK;
}

static Net_Status net_status(CURLcode code, const Net_Job *job)
{
    switch (code) {
    case CURLE_OK:
        return NET_OK;
    case CURLE_OPERATION_TIMEDOUT:
        return NET_TIMEOUT;
    case CURLE_FILESIZE_EXCEEDED:
        return NET_TOO_LARGE;
    case CURLE_WRITE_ERROR:
        return job->disk_error ? NET_DISK : (job->too_large ? NET_TOO_LARGE : NET_OFFLINE);
    default:
        return NET_OFFLINE;
    }
}

// Pronta (com qualquer resultado): vai para a lista que net_take entrega, e o laço acorda.
static void net_job_deliver(Net *net, Net_Job *job)
{
    SDL_LockMutex(net->lock);
    job->next = net->done;
    net->done = job;
    SDL_UnlockMutex(net->lock);
    net->wake(net->user);
}

// Terminada (com qualquer resultado): sai do multi e vai para a lista das prontas.
static void net_job_finish(Net *net, Net_Job *job, Net_Status status)
{
    job->status = job->disk_error ? NET_DISK : status;
    if (job->easy != nullptr) {
        if (job->status == NET_OK) {
            long http = 0;
            (void) net_curl.easy_getinfo(job->easy, CURLINFO_RESPONSE_CODE, &http);
            job->http_status = (i32) http;
            char *location = nullptr;
            if (http >= 300 && http < 400 &&
                net_curl.easy_getinfo(job->easy, CURLINFO_REDIRECT_URL, &location) == CURLE_OK &&
                location != nullptr) {
                job->location = str8_copy(job->arena, str8_clip(str8_cstr(location), 8192));
            }
        }
        (void) net_curl.multi_remove_handle(net->multi, job->easy);
        net_curl.easy_cleanup(job->easy);
        job->easy = nullptr;
    }
    if (job->file != nullptr) {
        // O fclose descarrega o que restava: uma falha nele é do disco, como na escrita.
        if (fclose(job->file) != 0 && job->status == NET_OK) {
            job->status = NET_DISK;
        }
        job->file = nullptr;
    }
    SDL_LockMutex(net->lock);
    for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
        if (net->active[i] == job) {
            net->active[i] = nullptr;
        }
    }
    SDL_UnlockMutex(net->lock);
    net_job_deliver(net, job);
}

static int SDLCALL net_thread(void *user)
{
    Net *net = user;
    for (;;) {
        // As vagas livres recebem as próximas da fila.
        SDL_LockMutex(net->lock);
        bool quit = net->quit;
        Net_Job *starting[NET_MAX_ACTIVE] = {0};
        for (u32 i = 0; i < NET_MAX_ACTIVE && !quit; i++) {
            if (net->active[i] == nullptr && net->queue != nullptr) {
                starting[i] = net->queue;
                net->queue = net->queue->next;
                net->queue_last = net->queue != nullptr ? net->queue_last : nullptr;
                net->active[i] = starting[i];
            }
        }
        SDL_UnlockMutex(net->lock);
        if (quit) {
            break;
        }
        for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
            if (starting[i] != nullptr && !net_job_start(net, starting[i])) {
                net_job_finish(net, starting[i], NET_OFFLINE);
            }
        }
        int running = 0;
        (void) net_curl.multi_perform(net->multi, &running);
        CURLMsg *message = nullptr;
        int left = 0;
        while ((message = net_curl.multi_info_read(net->multi, &left)) != nullptr) {
            if (message->msg != CURLMSG_DONE) {
                continue;
            }
            char *private = nullptr;
            (void) net_curl.easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &private);
            if (private != nullptr) {
                Net_Job *job = (Net_Job *) private;
                net_job_finish(net, job, net_status(message->data.result, job));
            }
        }
        // Uma busca que terminou nesta passagem liberou a vaga de uma da fila: volta ao começo sem
        // dormir (ninguém mais acordaria a thread, e a fila ficaria parada até o teto).
        SDL_LockMutex(net->lock);
        bool waiting = false;
        for (u32 i = 0; i < NET_MAX_ACTIVE && net->queue != nullptr; i++) {
            waiting = waiting || net->active[i] == nullptr;
        }
        SDL_UnlockMutex(net->lock);
        if (waiting) {
            continue;
        }
        // Dorme até haver o que fazer na rede (a libcurl encurta a espera pelos próprios prazos
        // quando há busca), ou até net_get/net_destroy acordarem. Parada, não acorda: um dia de
        // espera é só o teto que a interface pede (0% de CPU parado).
        constexpr int idle_ms = 24 * 60 * 60 * 1000;
        (void) net_curl.multi_poll(net->multi, nullptr, 0, idle_ms, nullptr);
    }
    // Saída: o que estava em andamento é abortado (sem esperar resposta) e o que esperava, solto.
    for (u32 i = 0; i < NET_MAX_ACTIVE; i++) {
        Net_Job *job = net->active[i];
        if (job != nullptr) {
            (void) net_curl.multi_remove_handle(net->multi, job->easy);
            net_job_free(job);
            net->active[i] = nullptr;
            net->abandoned = true;
        }
    }
    return 0;
}

// A partida da rede, na primeira busca: a libcurl, o multi e a thread. Em falha (o motivo no
// log), `failed`, e as buscas voltam NET_OFFLINE.
static void net_start(Net *net)
{
    net->started = true;
    net->failed = true;
    if (!net_curl_load()) {
        return;
    }
    if (net_curl.global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        LOG_WARN("rede indisponível: a libcurl não iniciou");
        return;
    }
    net->multi = net_curl.multi_init();
    if (net->multi == nullptr) {
        LOG_WARN("rede indisponível: curl_multi_init falhou");
        net_curl.global_cleanup();
        return;
    }
    (void) net_curl.multi_setopt(net->multi, CURLMOPT_MAX_TOTAL_CONNECTIONS, (long) NET_MAX_ACTIVE);
    net->thread = SDL_CreateThread(net_thread, "rede", net);
    if (net->thread == nullptr) {
        LOG_WARN("rede indisponível: a thread não iniciou (%s)", SDL_GetError());
        net_curl.multi_cleanup(net->multi);
        net->multi = nullptr;
        net_curl.global_cleanup();
        return;
    }
    net->failed = false;
}

Net *net_create(Net_Wake *wake, void *user)
{
    ASSERT(wake != nullptr);
    Arena *arena = arena_create(KB(4));
    Net *net = PUSH_STRUCT(arena, Net);
    *net = (Net) {.arena = arena, .wake = wake, .user = user};
    net->lock = SDL_CreateMutex();
    if (net->lock == nullptr) {
        LOG_WARN("rede indisponível: %s", SDL_GetError());
        arena_destroy(arena);
        return nullptr;
    }
    return net;
}

void net_destroy(Net *net)
{
    if (net == nullptr) {
        return;
    }
    if (net->thread != nullptr) {
        SDL_LockMutex(net->lock);
        net->quit = true;
        SDL_UnlockMutex(net->lock);
        (void) net_curl.multi_wakeup(net->multi);
        SDL_WaitThread(net->thread, nullptr);
    }
    net_jobs_free(net->queue);
    net_jobs_free(net->done);
    // shortcut: com uma busca abortada na saída, o multi e o estado global da libcurl ficam para o
    // processo devolver: o curl_multi_cleanup da libcurl 8.22 (resolvedor por threads) espera a
    // getaddrinfo em curso, e um DNS que não responde prenderia a saída até o tempo-limite dele
    // (7,7 s medidos). Resolver se a libcurl ganhar um jeito de largar o resolvedor (ou c-ares).
    if (net->multi != nullptr && !net->abandoned) {
        net_curl.multi_cleanup(net->multi);
        net_curl.global_cleanup();
    }
    SDL_DestroyMutex(net->lock);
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
        .url = str8_to_cstr(arena, str8_fmt(arena, "https://%.*s%.*s", (int) host.len,
                                            (const char *) host.data, (int) path.len,
                                            (const char *) path.data)),
    };
    return job;
}

// Para a fila (ou, sem a libcurl, já respondida como sem rede).
static void net_enqueue(Net *net, Net_Job *job)
{
    if (net->failed) {
        job->status = NET_OFFLINE; // sem a libcurl: a resposta sai no próximo quadro
        net_job_deliver(net, job);
        return;
    }
    SDL_LockMutex(net->lock);
    if (net->queue_last != nullptr) {
        net->queue_last->next = job;
    } else {
        net->queue = job;
    }
    net->queue_last = job;
    SDL_UnlockMutex(net->lock);
    (void) net_curl.multi_wakeup(net->multi);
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
    job->file_path = str8_to_cstr(job->arena, file);
    job->max_download = max_bytes;
    net_enqueue(net, job);
}

bool net_progress(Net *net, u64 id, u64 *received, u64 *total)
{
    ASSERT(net != nullptr && received != nullptr && total != nullptr);
    bool found = false;
    SDL_LockMutex(net->lock);
    for (u32 i = 0; i < NET_MAX_ACTIVE && !found; i++) {
        Net_Job *job = net->active[i];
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
    SDL_UnlockMutex(net->lock);
    return found;
}

u32 net_take(Net *net, Arena *arena, Net_Result *out, u32 capacity)
{
    SDL_LockMutex(net->lock);
    Net_Job *done = net->done;
    u32 count = 0;
    Net_Job *keep = nullptr;
    while (done != nullptr) {
        Net_Job *job = done;
        done = done->next;
        if (count == capacity) {
            job->next = keep; // ficam para a próxima chamada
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
        net_job_free(job);
    }
    net->done = keep;
    SDL_UnlockMutex(net->lock);
    return count;
}
