// platform_links.c — o que as plataformas conferem antes de mandar algo para fora do programa,
// sem falar com o sistema (funções puras, testadas em tests/test_platform.c):
//
//  - abrir com o programa padrão: link http(s) vai como está; caminho completo de arquivo vai
//    como caminho do Windows (unidade ou rede, com barras invertidas) ou como URI file:// com
//    percent-encoding (POSIX), e um arquivo que é programa (.exe, .sh, .lnk...) é recusado
//    (brain/API/conteudo/materiais.md, "O link serve?": a mesma lista, conferida de novo aqui,
//    onde está o perigo);
//  - buscar na rede: só https, só os hosts e caminhos permitidos (docs/arquitetura.md, "Rede"),
//    sem usuário nem porta na URL.
//
// Incluído pela plataforma SDL3 e pela headless (build em unidade única).

#include "app/app.h"

// ---- Caminhos ---------------------------------------------------------------------------------

static bool platform_is_ascii_letter(u8 c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// Caminho do Windows com unidade: "C:\..." ou "C:/...".
static bool platform_path_has_drive(Str8 path)
{
    return path.len >= 3 && platform_is_ascii_letter(path.data[0]) && path.data[1] == ':' &&
           (path.data[2] == '\\' || path.data[2] == '/');
}

// Caminho de rede do Windows: "\\servidor\pasta\...".
static bool platform_path_is_unc(Str8 path)
{
    return path.len >= 3 && path.data[0] == '\\' && path.data[1] == '\\' && path.data[2] != '\\';
}

// Caminho completo de arquivo, em qualquer sistema: POSIX ("/..."), Windows com unidade ou rede.
static bool platform_path_is_absolute(Str8 path)
{
    return (path.len >= 2 && path.data[0] == '/') || platform_path_has_drive(path) ||
           platform_path_is_unc(path);
}

// A extensão (sem o ponto) é de programa (a lista de "programa"), sem diferença de maiúsculas.
static bool platform_extension_is_program(Str8 extension)
{
    static const char *const extensions[] = {
        "exe", "msi", "bat", "cmd", "com", "scr", "pif", "cpl", "ps1",     "vbs",      "vbe", "js",
        "jse", "wsf", "wsh", "hta", "lnk", "reg", "jar", "sh",  "desktop", "appimage", "run",
    };
    for (u32 i = 0; i < ARRAY_COUNT(extensions); i++) {
        Str8 candidate = str8_cstr(extensions[i]);
        bool same = candidate.len == extension.len;
        for (u64 c = 0; same && c < extension.len; c++) {
            u8 ch = extension.data[c];
            same = (ch >= 'A' && ch <= 'Z' ? (u8) (ch + 32) : ch) == candidate.data[c];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

// O arquivo é um programa ou atalho para um (brain/API/conteudo/materiais.md, a lista de
// "programa"): a extensão do nome (depois da última '/' ou '\') como o Windows o resolve, em cada
// parte separada por ':' (um fluxo do NTFS, como "a.exe::$DATA", abre o programa) e sem os '.' e '
// ' do fim ("a.exe." abre a.exe).
static bool platform_path_is_program(Str8 path)
{
    u64 name = path.len;
    while (name > 0 && path.data[name - 1] != '/' && path.data[name - 1] != '\\') {
        name--;
    }
    for (u64 start = name; start <= path.len;) {
        u64 end = start;
        while (end < path.len && path.data[end] != ':') {
            end++;
        }
        Str8 part = str8_substr(path, start, end);
        while (part.len > 0 && (part.data[part.len - 1] == '.' || part.data[part.len - 1] == ' ')) {
            part.len--;
        }
        u64 dot = part.len;
        while (dot > 0 && part.data[dot - 1] != '.') {
            dot--;
        }
        // Sem ponto não há extensão; no nome do arquivo, o ponto do começo marca um arquivo
        // oculto (".bashrc"), não uma extensão.
        bool hidden = dot == 1 && start == name;
        if (dot > 0 && !hidden && platform_extension_is_program(str8_skip(part, dot))) {
            return true;
        }
        start = end + 1;
    }
    return false;
}

// O que o sistema abre para o caminho completo `path` (brain/API/banco-de-dados.md, "No app e na
// plataforma"). Windows (com unidade ou de rede): o próprio caminho, com as '/' trocadas por '\' (o
// ShellExecuteW, que o SDL_OpenURL usa, abre caminhos, mas não acha o arquivo pela URI file:// com
// o UTF-8 em %XX: "Ação.pdf" daria "não encontrado"). POSIX: a URI "file://" + o caminho, com todo
// byte UTF-8 fora de A-Z a-z 0-9 - . _ ~ / em %XX (maiúsculas; a '\' é um caractere do nome, %5C).
// Vazio se `path` não é um caminho completo.
static Str8 platform_file_target(Arena *arena, Str8 path)
{
    static const char hex[] = "0123456789ABCDEF";
    if (!platform_path_is_absolute(path)) {
        return (Str8) {0};
    }
    if (platform_path_has_drive(path) || platform_path_is_unc(path)) {
        u8 *native = PUSH_ARRAY_NO_ZERO(arena, u8, path.len);
        for (u64 i = 0; i < path.len; i++) {
            native[i] = path.data[i] == '/' ? (u8) '\\' : path.data[i];
        }
        return str8(native, path.len);
    }
    Str8 prefix = S8("file://");
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, prefix.len + path.len * 3u);
    memcpy(out, prefix.data, prefix.len);
    u64 len = prefix.len;
    for (u64 i = 0; i < path.len; i++) {
        u8 byte = path.data[i];
        bool plain = platform_is_ascii_letter(byte) || (byte >= '0' && byte <= '9') ||
                     byte == '-' || byte == '.' || byte == '_' || byte == '~' || byte == '/';
        if (plain) {
            out[len++] = byte;
        } else {
            out[len++] = '%';
            out[len++] = (u8) hex[byte >> 4u];
            out[len++] = (u8) hex[byte & 0x0Fu];
        }
    }
    return str8(out, len);
}

// http:// ou https://, sem diferença de maiúsculas.
static bool platform_is_web_link(Str8 target)
{
    Str8 prefixes[] = {S8("http://"), S8("https://")};
    for (u32 p = 0; p < ARRAY_COUNT(prefixes); p++) {
        Str8 prefix = prefixes[p];
        bool same = target.len > prefix.len;
        for (u64 i = 0; same && i < prefix.len; i++) {
            u8 c = target.data[i];
            same = (c >= 'A' && c <= 'Z' ? (u8) (c + 32) : c) == prefix.data[i];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

// O que abrir para `target` (pedido do app): o link como está, ou o alvo (platform_file_target)
// de um arquivo que não é programa. Não confere se o arquivo existe (é a plataforma, que fala com
// o sistema). `uri` vazio quando o status não é APP_OPEN_OK.
static App_OpenStatus platform_open_target(Arena *arena, Str8 target, Str8 *uri)
{
    *uri = (Str8) {0};
    if (platform_is_web_link(target)) {
        for (u64 i = 0; i < target.len; i++) {
            if (target.data[i] < 0x21u || target.data[i] == 0x7Fu) {
                return APP_OPEN_INVALID; // espaço ou controle: o sistema poderia partir o link
            }
        }
        *uri = str8_copy(arena, target);
        return APP_OPEN_OK;
    }
    if (!platform_path_is_absolute(target)) {
        return APP_OPEN_INVALID;
    }
    if (platform_path_is_program(target)) {
        return APP_OPEN_PROGRAM;
    }
    *uri = platform_file_target(arena, target);
    return APP_OPEN_OK;
}

// ---- Rede -------------------------------------------------------------------------------------

typedef struct Platform_Destination {
    const char *host;
    const char *path;
} Platform_Destination;

// Os únicos destinos da rede que o app pede: host e começo do caminho (o oEmbed do YouTube, as
// miniaturas e o último release do MentorIA, a busca de atualizações).
static const Platform_Destination PLATFORM_FETCH_ALLOWED[] = {
    {"www.youtube.com", "/oembed?"},
    {"i.ytimg.com", "/vi/"},
    {"api.github.com", "/repos/dahaka637/mentoria/releases/latest"},
};

// Os da atualização automática, só da plataforma (o app não os pede): o último release, os arquivos
// dos releases e os dois hosts para onde o GitHub os redireciona (a URL assinada e temporária do
// armazenamento dele; a confiança não vem do host, e sim da assinatura do SHA256SUMS).
static const Platform_Destination PLATFORM_UPDATE_ALLOWED[] = {
    {"api.github.com", "/repos/dahaka637/mentoria/releases/latest"},
    {"github.com", "/dahaka637/mentoria/releases/download/"},
    {"release-assets.githubusercontent.com", "/github-production-release-asset/"},
    {"objects.githubusercontent.com", "/github-production-release-asset-"},
};

// Confere `url` contra a lista `allowed`: "https://" + host da lista (exato, em minúsculas, sem
// usuário nem porta) + caminho começando pelo dela, sem espaço nem caractere de controle. true com
// o host e o caminho (fatias de `url`).
static bool platform_destination_allowed(Str8 url, const Platform_Destination *allowed, u32 count,
                                         Str8 *host, Str8 *path)
{
    Str8 scheme = S8("https://");
    if (!str8_starts_with(url, scheme) || url.len > 4096) {
        return false;
    }
    for (u64 i = 0; i < url.len; i++) {
        if (url.data[i] < 0x21u || url.data[i] >= 0x7Fu) {
            return false; // a URL vai como está, em ASCII: o app já codifica o que precisa
        }
    }
    Str8 rest = str8_skip(url, scheme.len);
    u64 slash = str8_find(rest, S8("/"), 0);
    *host = str8_prefix(rest, slash);
    *path = str8_skip(rest, slash);
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(*host, str8_cstr(allowed[i].host)) &&
            str8_starts_with(*path, str8_cstr(allowed[i].path))) {
            return true;
        }
    }
    return false;
}

// Um GET que o app pede (PLATFORM_FETCH_ALLOWED).
static bool platform_fetch_allowed(Str8 url, Str8 *host, Str8 *path)
{
    return platform_destination_allowed(url, PLATFORM_FETCH_ALLOWED,
                                        ARRAY_COUNT(PLATFORM_FETCH_ALLOWED), host, path);
}

// Um pedido da atualização automática, inclusive o destino de um redirecionamento
// (PLATFORM_UPDATE_ALLOWED). Só o app com janela atualiza; o headless inclui este arquivo pelos
// links e não a usa.
[[maybe_unused]] static bool platform_update_allowed(Str8 url, Str8 *host, Str8 *path)
{
    return platform_destination_allowed(url, PLATFORM_UPDATE_ALLOWED,
                                        ARRAY_COUNT(PLATFORM_UPDATE_ALLOWED), host, path);
}
