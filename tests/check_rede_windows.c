// check_rede_windows.c — a rede do Windows vem do System32 (docs/arquitetura.md, "Rede"). O check o
// roda no Wine numa pasta com uma winhttp.dll falsa plantada ao lado do programa (uma cópia de
// outra DLL, sem as funções do WinHTTP). Primeiro, o controle: procurada na pasta do programa, a
// falsa é a que carrega (a armadilha existe; sem proteção, o Wine e o Windows a levariam). Depois,
// o programa faz o começo de todo .exe (platform_win32_startup), e a primeira busca (para o
// localhost, que recusa a conexão: nada sai do computador) carrega a winhttp.dll: tem de ser a do
// System32, e a busca tem de voltar. Sai com 0 e o caminho da DLL que carregou; com 1 e o que
// falhou.
//
// Só Windows (inclui <windows.h>), ligado à libmentoria-dados (a base) com as unidades da rede e do
// começo dos .exe, como o mentoria.exe.

// O Windows mínimo do programa (o 10: docs/arquitetura.md, "Compatibilidade"), antes do primeiro
// cabeçalho: as APIs dele (GetDpiForWindow) só são declaradas com ele, e o padrão do mingw-w64 muda
// (0x0A00 no do Arch, 0x0601 no do MSYS2).
#define _WIN32_WINNT 0x0A00

#include "base/base.h"
#include "platform/platform_win32.h"
#include "platform/sdl3/platform_net.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <wchar.h>

static void check_wake(void *user) { (void) user; }

int main(void)
{
    HMODULE planted = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    bool fake = planted != nullptr && GetProcAddress(planted, "WinHttpOpen") == nullptr;
    if (planted != nullptr) {
        (void) FreeLibrary(planted);
    }
    if (!fake) {
        fputs("check_rede_windows: a winhttp.dll falsa não está ao lado do programa (o controle "
              "não vale)\n",
              stderr);
        return 1;
    }
    platform_win32_startup(true);
    Net *net = net_create(check_wake, nullptr);
    if (net == nullptr) {
        fputs("check_rede_windows: a rede não iniciou\n", stderr);
        return 1;
    }
    net_get(net, 1, S8("localhost"), S8("/"), 1024);
    wchar_t path[MAX_PATH] = {0};
    wchar_t system[MAX_PATH] = {0};
    HMODULE module = GetModuleHandleW(L"winhttp.dll");
    DWORD path_len = module != nullptr ? GetModuleFileNameW(module, path, MAX_PATH) : 0;
    UINT system_len = GetSystemDirectoryW(system, MAX_PATH);
    bool from_system = path_len > 0 && system_len > 0 && system_len < path_len &&
                       _wcsnicmp(path, system, system_len) == 0 && path[system_len] == L'\\';
    // A busca volta (o localhost recusa a conexão: sem conexão), em até 15 s.
    Arena *arena = arena_create(0);
    Net_Result result = {0};
    u32 got = 0;
    for (u32 i = 0; i < 300 && got == 0; i++) {
        Sleep(50);
        got = net_take(net, arena, &result, 1);
    }
    net_destroy(net);
    arena_destroy(arena);
    char utf8[MAX_PATH * 4] = {0};
    (void) WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8, (int) sizeof utf8, nullptr, nullptr);
    if (!from_system) {
        fprintf(stderr, "check_rede_windows: a winhttp.dll veio de fora do System32: \"%s\"\n",
                utf8);
        return 1;
    }
    if (got == 0) {
        fputs("check_rede_windows: a busca não voltou em 15 s\n", stderr);
        return 1;
    }
    printf("rede do Windows: %s (a falsa ao lado do programa ficou de fora)\n", utf8);
    return 0;
}
