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

wchar_t *platform_win32_wide(Arena *arena, Str8 text)
{
    if (text.len > INT32_MAX) {
        return nullptr;
    }
    int count = text.len == 0
                    ? 0
                    : MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *) text.data,
                                          (int) text.len, nullptr, 0);
    if (text.len > 0 && count <= 0) {
        return nullptr;
    }
    wchar_t *wide = PUSH_ARRAY_NO_ZERO(arena, wchar_t, (u64) count + 1u);
    if (count > 0) {
        (void) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *) text.data,
                                   (int) text.len, wide, count);
    }
    wide[count] = L'\0';
    return wide;
}

Str8 platform_win32_utf8(Arena *arena, const wchar_t *text)
{
    int count =
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, nullptr, 0, nullptr, nullptr);
    if (count <= 1) {
        return (Str8) {0};
    }
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) count);
    (void) WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, (char *) data, count,
                               nullptr, nullptr);
    return str8(data, (u64) count - 1u);
}

// ---- A instalação registrada ------------------------------------------------------------------

#define PLATFORM_WIN32_UNINSTALL_KEY \
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\MentorIA"

// O valor de texto `name` da entrada (vazio se não há).
static Str8 platform_win32_install_value(Arena *arena, const wchar_t *name)
{
    wchar_t buffer[1024];
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER, PLATFORM_WIN32_UNINSTALL_KEY, name, RRF_RT_REG_SZ, nullptr,
                     buffer, &size) != ERROR_SUCCESS) {
        return (Str8) {0};
    }
    return platform_win32_utf8(arena, buffer);
}

bool platform_win32_install_read(Arena *arena, Win32_Install *out)
{
    *out = (Win32_Install) {.folder = platform_win32_install_value(arena, L"InstallLocation"),
                            .version = platform_win32_install_value(arena, L"DisplayVersion")};
    return out->folder.len > 0;
}

static Str8 platform_win32_reg_failure(Arena *arena, const char *what, LSTATUS status)
{
    return str8_fmt(arena, "%s (erro %ld do registro)", what, (long) status);
}

static LSTATUS platform_win32_reg_text(Arena *arena, HKEY key, const wchar_t *name, Str8 value)
{
    wchar_t *wide = platform_win32_wide(arena, value);
    if (wide == nullptr) {
        return ERROR_INVALID_DATA;
    }
    return RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *) wide,
                          (DWORD) ((wcslen(wide) + 1u) * sizeof(wchar_t)));
}

static LSTATUS platform_win32_reg_number(HKEY key, const wchar_t *name, DWORD value)
{
    return RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *) &value, sizeof(value));
}

bool platform_win32_install_write(Arena *arena, Str8 folder, Str8 version, u64 size_kb, Str8 *error)
{
    HKEY key = nullptr;
    LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER, PLATFORM_WIN32_UNINSTALL_KEY, 0, nullptr, 0,
                                     KEY_SET_VALUE, nullptr, &key, nullptr);
    if (status != ERROR_SUCCESS) {
        *error = platform_win32_reg_failure(arena,
                                            "a entrada de Aplicativos instalados não foi "
                                            "criada",
                                            status);
        return false;
    }
    Str8 uninstaller = str8_path_join(arena, folder, S8("desinstalar.exe"));
    Str8 app = str8_path_join(arena, folder, S8("mentoria.exe"));
    SYSTEMTIME today = {0};
    GetLocalTime(&today);
    struct {
        const wchar_t *name;
        Str8 value;
    } texts[] = {
        {L"DisplayName", S8("MentorIA")},
        {L"DisplayVersion", version},
        {L"Publisher", S8("dahaka637")},
        {L"DisplayIcon", str8_fmt(arena, "%.*s,0", (int) app.len, (const char *) app.data)},
        {L"InstallLocation", folder},
        {L"UninstallString",
         str8_fmt(arena, "\"%.*s\"", (int) uninstaller.len, (const char *) uninstaller.data)},
        {L"QuietUninstallString", str8_fmt(arena, "\"%.*s\" --silencioso", (int) uninstaller.len,
                                           (const char *) uninstaller.data)},
        {L"InstallDate", str8_fmt(arena, "%04u%02u%02u", (unsigned) today.wYear,
                                  (unsigned) today.wMonth, (unsigned) today.wDay)},
        {L"URLInfoAbout", S8("https://github.com/dahaka637/mentoria")},
    };
    for (u32 i = 0; i < ARRAY_COUNT(texts) && status == ERROR_SUCCESS; i++) {
        status = platform_win32_reg_text(arena, key, texts[i].name, texts[i].value);
    }
    if (status == ERROR_SUCCESS) {
        status = platform_win32_reg_number(key, L"NoModify", 1);
    }
    if (status == ERROR_SUCCESS) {
        status = platform_win32_reg_number(key, L"NoRepair", 1);
    }
    if (status == ERROR_SUCCESS) {
        status =
            platform_win32_reg_number(key, L"EstimatedSize", (DWORD) MIN(size_kb, 0xFFFFFFFFull));
    }
    RegCloseKey(key);
    if (status != ERROR_SUCCESS) {
        *error = platform_win32_reg_failure(arena,
                                            "a entrada de Aplicativos instalados não foi "
                                            "gravada",
                                            status);
        return false;
    }
    return true;
}

bool platform_win32_install_remove(Str8 *error)
{
    LSTATUS status = RegDeleteKeyW(HKEY_CURRENT_USER, PLATFORM_WIN32_UNINSTALL_KEY);
    if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND) {
        *error = S8("a entrada de Aplicativos instalados não foi apagada");
        return false;
    }
    return true;
}

// O caminho completo de `path`, sem a barra no fim; nullptr se não dá.
static wchar_t *platform_win32_full_path(Arena *arena, Str8 path)
{
    wchar_t *wide = platform_win32_wide(arena, path);
    if (wide == nullptr || wide[0] == L'\0') {
        return nullptr;
    }
    DWORD size = GetFullPathNameW(wide, 0, nullptr, nullptr);
    if (size == 0) {
        return nullptr;
    }
    wchar_t *full = PUSH_ARRAY_NO_ZERO(arena, wchar_t, size);
    DWORD len = GetFullPathNameW(wide, size, full, nullptr);
    if (len == 0 || len >= size) {
        return nullptr;
    }
    while (len > 3 && (full[len - 1] == L'\\' || full[len - 1] == L'/')) {
        full[--len] = L'\0';
    }
    return full;
}

bool platform_win32_same_folder(Arena *arena, Str8 a, Str8 b)
{
    wchar_t *x = platform_win32_full_path(arena, a);
    wchar_t *y = platform_win32_full_path(arena, b);
    return x != nullptr && y != nullptr && CompareStringOrdinal(x, -1, y, -1, TRUE) == CSTR_EQUAL;
}

void platform_win32_install_refresh(Arena *arena, Str8 folder, Str8 version)
{
    Win32_Install install = {0};
    if (!platform_win32_install_read(arena, &install) || str8_equal(install.version, version) ||
        !platform_win32_same_folder(arena, install.folder, folder)) {
        return;
    }
    HKEY key = nullptr;
    LSTATUS status =
        RegOpenKeyExW(HKEY_CURRENT_USER, PLATFORM_WIN32_UNINSTALL_KEY, 0, KEY_SET_VALUE, &key);
    if (status == ERROR_SUCCESS) {
        status = platform_win32_reg_text(arena, key, L"DisplayVersion", version);
        RegCloseKey(key);
    }
    if (status != ERROR_SUCCESS) {
        LOG_WARN("a versão em Aplicativos instalados não foi acertada (erro %ld do registro)",
                 (long) status);
        return;
    }
    LOG_INFO("Aplicativos instalados: a versão passou de %.*s para %.*s", (int) install.version.len,
             (const char *) install.version.data, (int) version.len, (const char *) version.data);
}
