// platform_net.h — GET HTTPS fora da thread principal, para a plataforma SDL3 (docs/arquitetura.md,
// "Rede"). Interface C estreita, sem tipos do SDL, da libcurl nem do Windows: no Linux a
// implementação (platform_net_curl.c, libcurl do sistema) entra na unidade principal; no Windows
// (platform_net_winhttp.c, WinHTTP) é uma unidade de compilação separada, porque <windows.h> não
// entra na principal (docs/convencoes.md).
//
// Quem chama confere a URL antes (platform_fetch_allowed: só https e só os hosts permitidos) e
// passa o host e o caminho já separados. As buscas correm em paralelo até NET_MAX_ACTIVE, as
// demais esperam na fila; cada uma tem tempo-limite total de NET_TIMEOUT_MS e corpo de até
// max_bytes (passou disso, é cortada e falha); redirecionamentos não são seguidos (3xx chega como
// status). Quando uma termina, `wake` é chamada da thread de trabalho (precisa ser segura entre
// threads: a plataforma posta um evento que acorda o laço). Parada, a rede não acorda nada.
// net_destroy (só na saída do processo) cancela o que estiver em andamento e espera as threads,
// sem travar a saída: a busca em curso é abortada na hora, e um nome que o sistema ainda está
// resolvendo não é esperado (no Linux, a libcurl fica sem limpar até o processo sair).
//
// Memória: cada busca tem a própria arena (URL e corpo), devolvida quando o resultado é
// entregue por net_take. As bibliotecas do sistema alocam por conta própria (como o SQLite).
//
// Download (a atualização automática): o corpo vai direto para um arquivo, em pedaços, com o
// andamento consultável (net_progress) e outro tempo-limite (a conexão parada por
// NET_DOWNLOAD_STALL_MS, ou NET_DOWNLOAD_TIMEOUT_MS no total). Também sem seguir
// redirecionamentos: com um 3xx, Net_Result.location traz o destino, que quem chama confere
// (platform_fetch_allowed) e pede de novo.

#ifndef PLATFORM_NET_H
#define PLATFORM_NET_H

#include "base/base.h"

#define NET_MAX_ACTIVE          3u      // buscas ao mesmo tempo
#define NET_TIMEOUT_MS          10000u  // por busca, do começo ao fim
#define NET_DOWNLOAD_STALL_MS   30000u  // download: sem chegar nada por isso, cai
#define NET_DOWNLOAD_TIMEOUT_MS 900000u // download: do começo ao fim (15 min)
#define NET_USER_AGENT          "MentorIA (app de estudo)"

typedef enum : u8 {
    NET_OK,        // houve resposta HTTP: http_status e o corpo
    NET_OFFLINE,   // sem rede: nome, conexão ou TLS falharam
    NET_TIMEOUT,   // passou de NET_TIMEOUT_MS
    NET_TOO_LARGE, // o corpo passou de max_bytes
    NET_CANCELLED, // net_destroy
    NET_DISK,      // download: o arquivo não abriu ou não gravou
} Net_Status;

typedef struct Net_Result {
    u64 id;
    Net_Status status;
    i32 http_status; // com NET_OK
    Str8 body;       // com NET_OK, na arena de net_take (num download, vazio: está no arquivo)
    Str8 location;   // com NET_OK e um 3xx: o destino do redirecionamento (não seguido)
    u64 received;    // download: os bytes gravados no arquivo
} Net_Result;

typedef struct Net Net;
typedef void Net_Wake(void *user);

// nullptr (motivo no log) se a rede não pode ser iniciada: a plataforma responde então como sem
// rede, e o app segue.
[[nodiscard]] Net *net_create(Net_Wake *wake, void *user);
void net_destroy(Net *net);

// Enfileira a busca `id` de https://host/path (ASCII, já conferidos; copiados). Corpo de até
// `max_bytes`.
void net_get(Net *net, u64 id, Str8 host, Str8 path, u32 max_bytes);

// Baixa https://host/path (já conferidos; copiados) para o arquivo `file` (criado, ou zerado, na
// thread da rede; UTF-8), até `max_bytes`. O resultado chega por net_take, como o das buscas.
void net_download(Net *net, u64 id, Str8 host, Str8 path, Str8 file, u64 max_bytes);

// O andamento do download `id`: os bytes já gravados e o total que o servidor anunciou (0 se não
// anunciou). false se ele não está na rede (já terminou, ou nunca foi pedido).
[[nodiscard]] bool net_progress(Net *net, u64 id, u64 *received, u64 *total);

// As buscas terminadas desde a chamada anterior, até `capacity`, com os corpos copiados para
// `arena`. Devolve quantas.
u32 net_take(Net *net, Arena *arena, Net_Result *out, u32 capacity);

#endif // PLATFORM_NET_H
