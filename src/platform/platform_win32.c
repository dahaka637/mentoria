// platform_win32.c — platform_win32.h (unidade de compilação separada: inclui <windows.h>).

// O Windows mínimo do programa (o 10: docs/arquitetura.md, "Compatibilidade"), antes do primeiro
// cabeçalho: as APIs dele (GetDpiForWindow) só são declaradas com ele, e o padrão do mingw-w64 muda
// (0x0A00 no do Arch, 0x0601 no do MSYS2).
#define _WIN32_WINNT 0x0A00

#include "base/base.h"
#include "platform/platform_win32.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>  // freopen
#include <stdlib.h> // atexit, getenv, _putenv
#include <time.h>   // _tzset

// A página de código do console antes do programa; 0 = nenhuma.
static UINT platform_win32_console_cp;

static void platform_win32_restore_console(void)
{
    (void) SetConsoleOutputCP(platform_win32_console_cp);
}

// A saída do console em UTF-8 enquanto o programa roda, e a de antes na saída. Sem console (a
// saída num arquivo ou num pipe, sem janela de console), não há o que trocar.
static void platform_win32_console_utf8(void)
{
    UINT current = GetConsoleOutputCP();
    if (current != 0 && current != CP_UTF8 && SetConsoleOutputCP(CP_UTF8)) {
        platform_win32_console_cp = current;
        (void) atexit(platform_win32_restore_console);
    }
}

// Um handle padrão que o programa recebeu de quem o lançou (um pipe, um arquivo, um console).
static bool platform_win32_has_std(DWORD which)
{
    HANDLE handle = GetStdHandle(which);
    return handle != nullptr && handle != INVALID_HANDLE_VALUE &&
           GetFileType(handle) != FILE_TYPE_UNKNOWN;
}

bool platform_win32_stdout_console(void)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    return out != nullptr && out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &mode) != 0;
}

void platform_win32_attach_console(void)
{
    bool out = platform_win32_has_std(STD_OUTPUT_HANDLE);
    bool err = platform_win32_has_std(STD_ERROR_HANDLE);
    if ((out && err) || !AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;
    }
    if (!out) {
        (void) freopen("CONOUT$", "w", stdout);
    }
    if (!err) {
        (void) freopen("CONOUT$", "w", stderr);
    }
    platform_win32_console_utf8();
}

void platform_win32_startup(bool console)
{
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        LOG_WARN("SetDefaultDllDirectories falhou (erro %lu): as DLLs carregadas depois seguem a "
                 "busca padrão do Windows",
                 (unsigned long) GetLastError());
    }
    // O fuso é o do Windows, o mesmo do relógio da janela (o SDL lê a API do sistema). O CRT
    // leria um TZ do ambiente no formato dele ("EST5EDT"), e um nome do Unix ("America/Sao_Paulo",
    // que o MSYS2, o Cygwin e o Wine repassam) ele não entende e trata como UTC: o 'localtime' do
    // SQLite e o relógio da ferramenta ficariam horas fora do da janela.
    if (getenv("TZ") != nullptr) {
        (void) _putenv("TZ=");
        _tzset();
    }
    if (console) {
        platform_win32_console_utf8();
    }
}
