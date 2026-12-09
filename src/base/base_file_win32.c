// base_file_win32.c — base_file.h no Windows: os caminhos UTF-8 viram UTF-16 e vão para as APIs
// largas (CreateFileW, MoveFileExW...), então um nome com acento funciona com qualquer página de
// código. Ler: o tipo do arquivo aberto (GetFileType, os atributos do próprio handle), nunca o de
// um nome que pode ter mudado. Gravar: um temporário criado com CREATE_NEW ao lado do destino,
// FlushFileBuffers e MoveFileExW com MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH.
//
// Incluído pela base_win32.c, a unidade separada que o build.sh junta a todo alvo do Windows:
// <windows.h> não entra na principal (docs/convencoes.md). Só usa a base (arenas, strings), que a
// unidade principal define.

#include "base/base.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <wchar.h> // wcsncmp

#define FILE_COPY_CHUNK    KB(64)
#define FILE_PRELOAD_CHUNK MB(1)

static volatile LONG file_temp_counter;

static Str8 file_reason(Arena *arena, DWORD error)
{
    switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return S8("o caminho não existe");
    case ERROR_ACCESS_DENIED:
        return S8("sem permissão");
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        return S8("o arquivo está em uso por outro programa");
    case ERROR_WRITE_PROTECT:
        return S8("o disco é somente leitura");
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        return S8("sem espaço no disco");
    case ERROR_FILENAME_EXCED_RANGE:
        return S8("o caminho é longo demais");
    case ERROR_INVALID_NAME:
        return S8("o nome não é válido no Windows");
    case ERROR_TOO_MANY_OPEN_FILES:
        return S8("arquivos abertos demais");
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
        return S8("já existe");
    case ERROR_NOT_SAME_DEVICE:
        return S8("os dois caminhos estão em volumes diferentes");
    case ERROR_DIR_NOT_EMPTY:
        return S8("a pasta não está vazia");
    case ERROR_DIRECTORY:
        return S8("o caminho não é de uma pasta");
    default:
        return str8_fmt(arena, "erro %lu do sistema", (unsigned long) error);
    }
}

static Str8 file_failure(Arena *arena, const char *what, DWORD error)
{
    Str8 reason = file_reason(arena, error);
    return str8_fmt(arena, "%s (%.*s)", what, (int) reason.len, (const char *) reason.data);
}

// UTF-8 → UTF-16 terminado em zero, na arena; nullptr (com o motivo) se não é UTF-8 válido.
static wchar_t *file_wide(Arena *arena, Str8 path, Str8 *error)
{
    if (path.len == 0 || path.len > INT32_MAX) {
        *error = S8("o caminho está vazio ou é longo demais");
        return nullptr;
    }
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *) path.data,
                                    (int) path.len, nullptr, 0);
    if (count <= 0) {
        *error = S8("o caminho não é UTF-8 válido");
        return nullptr;
    }
    wchar_t *wide = PUSH_ARRAY_NO_ZERO(arena, wchar_t, (u64) count + 1u);
    (void) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *) path.data,
                               (int) path.len, wide, count);
    wide[count] = L'\0';
    return wide;
}

static bool file_missing_error(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ||
           error == ERROR_INVALID_NAME || error == ERROR_BAD_NETPATH ||
           error == ERROR_BAD_NET_NAME || error == ERROR_INVALID_DRIVE;
}

// ReadFile até encher `size` ou o fim; false em erro (GetLastError).
static bool file_read_handle(HANDLE handle, u8 *data, u64 size, u64 *got)
{
    *got = 0;
    while (*got < size) {
        DWORD chunk = (DWORD) MIN(size - *got, (u64) GB(1));
        DWORD read = 0;
        if (!ReadFile(handle, data + *got, chunk, &read, nullptr)) {
            return false;
        }
        if (read == 0) {
            break;
        }
        *got += read;
    }
    return true;
}

static bool file_write_handle(HANDLE handle, const u8 *data, u64 size)
{
    u64 done = 0;
    while (done < size) {
        DWORD chunk = (DWORD) MIN(size - done, (u64) GB(1));
        DWORD written = 0;
        if (!WriteFile(handle, data + done, chunk, &written, nullptr) || written == 0) {
            return false;
        }
        done += written;
    }
    return true;
}

// Abre `path` para ler, só se for arquivo comum (em disco, não pasta); o tamanho em `size`.
static HANDLE file_open_regular(Arena *arena, Str8 path, u64 *size, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return INVALID_HANDLE_VALUE;
    }
    // FILE_FLAG_BACKUP_SEMANTICS abre também uma pasta, que então é recusada pelo que é (sem
    // ele, a pasta seria "sem permissão").
    HANDLE handle = CreateFileW(
        wide, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD open_error = GetLastError();
        *error = file_missing_error(open_error)
                     ? S8(FILE_ERROR_NOT_FOUND)
                     : file_failure(arena, "não foi possível abrir o arquivo", open_error);
        return INVALID_HANDLE_VALUE;
    }
    BY_HANDLE_FILE_INFORMATION info = {0};
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info)) {
        *error = S8(FILE_ERROR_NOT_REGULAR);
        CloseHandle(handle);
        return INVALID_HANDLE_VALUE;
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        *error = S8(FILE_ERROR_DIRECTORY);
        CloseHandle(handle);
        return INVALID_HANDLE_VALUE;
    }
    *size = ((u64) info.nFileSizeHigh << 32u) | info.nFileSizeLow;
    return handle;
}

bool file_info(Arena *arena, Str8 path, FileInfo *info, Str8 *error)
{
    *info = (FileInfo) {0};
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    // Pelo handle (sem pedir leitura): segue os links simbólicos e as junções, como o stat.
    HANDLE handle = CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD open_error = GetLastError();
        if (file_missing_error(open_error)) {
            return true; // FILE_KIND_MISSING
        }
        *error = file_failure(arena, "não foi possível consultar o caminho", open_error);
        return false;
    }
    BY_HANDLE_FILE_INFORMATION data = {0};
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &data)) {
        info->kind = FILE_KIND_OTHER;
    } else if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        info->kind = FILE_KIND_DIRECTORY;
    } else {
        *info = (FileInfo) {
            .kind = FILE_KIND_REGULAR,
            .size = ((u64) data.nFileSizeHigh << 32u) | data.nFileSizeLow,
        };
    }
    CloseHandle(handle);
    return true;
}

bool file_real_path(Arena *arena, Str8 path, Str8 *out, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    // Sem acesso nenhum, só para consultar; FILE_FLAG_BACKUP_SEMANTICS abre uma pasta também.
    HANDLE handle = CreateFileW(wide, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD failure = GetLastError();
        *error = file_missing_error(failure)
                     ? S8(FILE_ERROR_NOT_FOUND)
                     : file_failure(arena, "não foi possível abrir o caminho", failure);
        return false;
    }
    DWORD flags = FILE_NAME_NORMALIZED | VOLUME_NAME_DOS;
    DWORD count = GetFinalPathNameByHandleW(handle, nullptr, 0, flags);
    wchar_t *real = count > 0 ? PUSH_ARRAY_NO_ZERO(arena, wchar_t, count) : nullptr;
    DWORD got = real != nullptr ? GetFinalPathNameByHandleW(handle, real, count, flags) : 0;
    DWORD failure = GetLastError();
    CloseHandle(handle);
    if (got == 0 || got >= count) {
        *error = file_failure(arena, "não foi possível resolver o caminho", failure);
        return false;
    }
    // Sem o prefixo de caminho longo: "\\?\C:\pasta" vira "C:\pasta", e "\\?\UNC\srv\pasta",
    // "\\srv\pasta".
    if (wcsncmp(real, L"\\\\?\\UNC\\", 8) == 0) {
        real += 6;
        real[0] = L'\\';
    } else if (wcsncmp(real, L"\\\\?\\", 4) == 0) {
        real += 4;
    }
    // O nome gravado de cada parte depois da raiz ("C:\", "\\srv\pasta\"): o Windows já o dá
    // (FILE_NAME_NORMALIZED), o Wine devolve a caixa pedida, e o FindFirstFileW de cada parte
    // acerta nos dois.
    u64 len = wcslen(real);
    u64 part = 3;           // "C:\"
    if (real[0] == L'\\') { // "\\srv\pasta\": depois da quarta barra
        u32 slashes = 0;
        for (part = 0; part < len && slashes < 4; part++) {
            slashes += real[part] == L'\\';
        }
    }
    for (u64 i = part; i <= len; i++) {
        if (i < len && real[i] != L'\\') {
            continue;
        }
        wchar_t end = real[i];
        real[i] = L'\0';
        WIN32_FIND_DATAW found;
        HANDLE find = i > part ? FindFirstFileW(real, &found) : INVALID_HANDLE_VALUE;
        real[i] = end;
        if (find != INVALID_HANDLE_VALUE) {
            FindClose(find);
            if (wcslen(found.cFileName) == i - part) {
                memcpy(real + part, found.cFileName, (i - part) * sizeof(wchar_t));
            }
        }
        part = i + 1;
    }
    int size = WideCharToMultiByte(CP_UTF8, 0, real, -1, nullptr, 0, nullptr, nullptr);
    char *utf8 = size > 1 ? PUSH_ARRAY_NO_ZERO(arena, char, (u64) size) : nullptr;
    if (utf8 == nullptr ||
        WideCharToMultiByte(CP_UTF8, 0, real, -1, utf8, size, nullptr, nullptr) != size) {
        *error = S8("o caminho resolvido não converte para UTF-8");
        return false;
    }
    *out = str8((const u8 *) utf8, (u64) size - 1u);
    return true;
}

bool file_entry_name(Arena *arena, Str8 path, Str8 *out, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW(wide, &found);
    if (find == INVALID_HANDLE_VALUE) {
        DWORD failure = GetLastError();
        *error = file_missing_error(failure)
                     ? S8(FILE_ERROR_NOT_FOUND)
                     : file_failure(arena, "não foi possível consultar o nome", failure);
        return false;
    }
    FindClose(find);
    int size = WideCharToMultiByte(CP_UTF8, 0, found.cFileName, -1, nullptr, 0, nullptr, nullptr);
    char *utf8 = size > 0 ? PUSH_ARRAY_NO_ZERO(arena, char, (u64) size) : nullptr;
    if (utf8 == nullptr || WideCharToMultiByte(CP_UTF8, 0, found.cFileName, -1, utf8, size, nullptr,
                                               nullptr) != size) {
        *error = S8("o nome do arquivo não converte para UTF-8");
        return false;
    }
    *out = str8((const u8 *) utf8, (u64) size - 1u);
    return true;
}

bool file_read_upto(Arena *arena, Str8 path, u64 max, Str8 *out, Str8 *error)
{
    u64 size = 0;
    HANDLE handle = file_open_regular(arena, path, &size, error);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    // Como no POSIX: inteiro, com um byte a mais que precisa não existir; ou os max + 1 primeiros.
    bool whole = size <= max;
    u64 capacity = whole ? size + 1 : max + 1;
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, capacity);
    u64 got = 0;
    bool ok = file_read_handle(handle, data, capacity, &got);
    DWORD read_error = GetLastError();
    CloseHandle(handle);
    if (!ok) {
        *error = file_failure(arena, "erro ao ler o arquivo", read_error);
        return false;
    }
    if (got != (whole ? size : capacity)) {
        *error = S8(FILE_ERROR_CHANGED);
        return false;
    }
    *out = str8(data, got);
    return true;
}

bool file_read_all(Arena *arena, Str8 path, u64 max, Str8 *out, Str8 *error)
{
    if (!file_read_upto(arena, path, max, out, error)) {
        return false;
    }
    if (out->len > max) {
        *out = (Str8) {0};
        *error =
            max % MB(1) == 0
                ? str8_fmt(arena, "o arquivo passa de %llu MiB", (unsigned long long) (max >> 20u))
                : str8_fmt(arena, "o arquivo passa de %llu bytes", (unsigned long long) max);
        return false;
    }
    return true;
}

// Um temporário novo ao lado de `path` (CREATE_NEW: nunca um que já existe), aberto para gravar.
static HANDLE file_create_temp(Arena *arena, Str8 path, wchar_t **temp, Str8 *error)
{
    for (u32 attempt = 0; attempt < 16; attempt++) {
        u32 n = (u32) InterlockedIncrement(&file_temp_counter);
        Str8 name = str8_fmt(arena, "%.*s.tmp-%lu-%u", (int) path.len, (const char *) path.data,
                             (unsigned long) GetCurrentProcessId(), n);
        *temp = file_wide(arena, name, error);
        if (*temp == nullptr) {
            return INVALID_HANDLE_VALUE;
        }
        HANDLE handle = CreateFileW(*temp, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            return handle;
        }
        DWORD create_error = GetLastError();
        if (create_error != ERROR_FILE_EXISTS && create_error != ERROR_ALREADY_EXISTS) {
            *error =
                file_failure(arena, "não foi possível criar o arquivo temporário", create_error);
            return INVALID_HANDLE_VALUE;
        }
    }
    *error = S8("não foi possível criar o arquivo temporário (os nomes já existem)");
    return INVALID_HANDLE_VALUE;
}

// Termina um temporário gravado: grava no disco, fecha e troca por cima de `path` (MoveFileExW
// com WRITE_THROUGH volta só depois de a troca estar no disco). Em falha, apaga o temporário.
// Fecha `handle` em todos os casos.
static bool file_commit_temp(Arena *arena, HANDLE handle, wchar_t *temp, Str8 path, Str8 *error)
{
    bool flushed = FlushFileBuffers(handle) != 0;
    DWORD flush_error = GetLastError();
    CloseHandle(handle);
    if (!flushed) {
        *error = file_failure(arena, "falha ao gravar no disco", flush_error);
        (void) DeleteFileW(temp);
        return false;
    }
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr ||
        !MoveFileExW(temp, wide, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (wide != nullptr) {
            *error =
                file_failure(arena, "não foi possível trocar o arquivo pelo novo", GetLastError());
        }
        (void) DeleteFileW(temp);
        return false;
    }
    return true;
}

bool file_write_atomic(Arena *arena, Str8 path, Str8 data, Str8 *error)
{
    wchar_t *temp = nullptr;
    HANDLE handle = file_create_temp(arena, path, &temp, error);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    if (!file_write_handle(handle, data.data, data.len)) {
        *error = file_failure(arena, "falha ao gravar o arquivo", GetLastError());
        CloseHandle(handle);
        (void) DeleteFileW(temp);
        return false;
    }
    return file_commit_temp(arena, handle, temp, path, error);
}

bool file_copy(Arena *arena, Str8 from, Str8 to, Str8 *error)
{
    u64 size = 0;
    HANDLE source = file_open_regular(arena, from, &size, error);
    if (source == INVALID_HANDLE_VALUE) {
        return false;
    }
    wchar_t *temp = nullptr;
    HANDLE handle = file_create_temp(arena, to, &temp, error);
    if (handle == INVALID_HANDLE_VALUE) {
        CloseHandle(source);
        return false;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    u8 *chunk = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, FILE_COPY_CHUNK);
    bool ok = true;
    for (;;) {
        u64 got = 0;
        if (!file_read_handle(source, chunk, FILE_COPY_CHUNK, &got)) {
            *error = file_failure(arena, "erro ao ler o arquivo de origem", GetLastError());
            ok = false;
            break;
        }
        if (got == 0) {
            break;
        }
        if (!file_write_handle(handle, chunk, got)) {
            *error = file_failure(arena, "falha ao gravar a cópia", GetLastError());
            ok = false;
            break;
        }
    }
    scratch_end(scratch);
    CloseHandle(source);
    if (!ok) {
        CloseHandle(handle);
        (void) DeleteFileW(temp);
        return false;
    }
    return file_commit_temp(arena, handle, temp, to, error);
}

void file_preload(Arena *arena, Str8 path)
{
    u64 size = 0;
    Str8 ignored = {};
    HANDLE handle = file_open_regular(arena, path, &size, &ignored);
    if (handle == INVALID_HANDLE_VALUE) {
        return;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    u8 *chunk = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, FILE_PRELOAD_CHUNK);
    u64 got = 0;
    while (file_read_handle(handle, chunk, FILE_PRELOAD_CHUNK, &got) && got > 0) {
    }
    scratch_end(scratch);
    CloseHandle(handle);
}

bool file_append(Arena *arena, Str8 path, Str8 data, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    // Só FILE_APPEND_DATA (sem FILE_WRITE_DATA): toda escrita vai para o fim, também com outro
    // processo acrescentando. O compartilhamento deixa outro abrir, ler e trocar o nome enquanto
    // isso (o log de uma segunda janela do app, um editor aberto nele).
    HANDLE handle =
        CreateFileW(wide, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        *error = file_failure(arena, "não foi possível abrir o arquivo", GetLastError());
        return false;
    }
    bool written = file_write_handle(handle, data.data, data.len);
    DWORD write_error = GetLastError();
    CloseHandle(handle);
    if (!written) {
        *error = file_failure(arena, "falha ao gravar o arquivo", write_error);
        return false;
    }
    return true;
}

bool file_rename(Arena *arena, Str8 from, Str8 to, Str8 *error)
{
    wchar_t *wide_from = file_wide(arena, from, error);
    wchar_t *wide_to = wide_from != nullptr ? file_wide(arena, to, error) : nullptr;
    if (wide_to == nullptr) {
        return false;
    }
    if (!MoveFileExW(wide_from, wide_to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        *error = file_failure(arena, "não foi possível trocar o nome do arquivo", GetLastError());
        return false;
    }
    return true;
}

bool file_delete(Arena *arena, Str8 path, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    if (!DeleteFileW(wide)) {
        DWORD delete_error = GetLastError();
        if (delete_error != ERROR_FILE_NOT_FOUND && delete_error != ERROR_PATH_NOT_FOUND) {
            *error = file_failure(arena, "não foi possível apagar o arquivo", delete_error);
            return false;
        }
    }
    return true;
}

static bool file_is_separator(u8 c) { return c == '/' || c == '\\'; }

bool file_path_within(Str8 path, Str8 dir)
{
    if (dir.len == 0 || path.len <= dir.len || !str8_starts_with(path, dir)) {
        return false;
    }
    return file_is_separator(dir.data[dir.len - 1]) ||
           (file_is_separator(path.data[dir.len]) && path.len > dir.len + 1);
}

bool file_make_dirs(Arena *arena, Str8 path, Str8 *error)
{
    // A raiz não se cria: "C:\", ou "\\servidor\pasta\" num caminho de rede.
    u64 start = 0;
    if (path.len >= 2 && path.data[1] == ':') {
        start = 2;
    } else if (path.len >= 2 && file_is_separator(path.data[0]) &&
               file_is_separator(path.data[1])) {
        u32 parts = 0;
        for (start = 2; start < path.len && parts < 2; start++) {
            parts += file_is_separator(path.data[start]) ? 1u : 0u;
        }
    }
    for (u64 end = start + 1; end <= path.len; end++) {
        if (end < path.len && !file_is_separator(path.data[end])) {
            continue;
        }
        if (file_is_separator(path.data[end - 1])) {
            continue;
        }
        wchar_t *prefix = file_wide(arena, str8_prefix(path, end), error);
        if (prefix == nullptr) {
            return false;
        }
        if (CreateDirectoryW(prefix, nullptr)) {
            continue;
        }
        DWORD make_error = GetLastError();
        DWORD attributes = GetFileAttributesW(prefix);
        if (attributes != INVALID_FILE_ATTRIBUTES) {
            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                continue;
            }
            Str8 name = str8_prefix(path, end);
            *error = str8_fmt(arena, "%.*s já existe e não é uma pasta", (int) name.len,
                              (const char *) name.data);
            return false;
        }
        *error = file_failure(arena, "não foi possível criar a pasta", make_error);
        return false;
    }
    return true;
}

bool file_set_executable(Arena *arena, Str8 path, Str8 *error)
{
    (void) arena, (void) path, (void) error;
    return true;
}

bool file_remove_dir(Arena *arena, Str8 path, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    if (!RemoveDirectoryW(wide)) {
        DWORD remove_error = GetLastError();
        if (remove_error != ERROR_FILE_NOT_FOUND && remove_error != ERROR_PATH_NOT_FOUND) {
            *error = file_failure(arena, "não foi possível apagar a pasta", remove_error);
            return false;
        }
    }
    return true;
}

bool file_disk_free(Arena *arena, Str8 path, u64 *bytes, Str8 *error)
{
    wchar_t *wide = file_wide(arena, path, error);
    if (wide == nullptr) {
        return false;
    }
    ULARGE_INTEGER available = {};
    if (!GetDiskFreeSpaceExW(wide, &available, nullptr, nullptr)) {
        *error =
            file_failure(arena, "não foi possível ler o espaço livre do disco", GetLastError());
        return false;
    }
    *bytes = (u64) available.QuadPart;
    return true;
}

// Os caminhos longos valem para este processo: o registro (LongPathsEnabled) e o manifesto juntos,
// como o Windows os leu na partida (RtlAreLongPathsEnabled, do Windows 10 1607).
static bool file_long_paths_enabled(void)
{
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    FARPROC symbol = ntdll != nullptr ? GetProcAddress(ntdll, "RtlAreLongPathsEnabled") : nullptr;
    if (symbol == nullptr) {
        return false;
    }
    BOOLEAN(WINAPI * enabled)(void) = nullptr;
    // Um ponteiro de função para outro de outro tipo, byte a byte (como as funções do WinHTTP).
    memcpy(&enabled, &symbol, sizeof enabled);
    return enabled() != 0;
}

bool file_path_too_long(Arena *arena, Str8 path, u64 *length)
{
    *length = 0;
    Str8 ignored = {};
    wchar_t *wide = file_wide(arena, path, &ignored);
    if (wide == nullptr) {
        return false;
    }
    DWORD full = GetFullPathNameW(wide, 0, nullptr, nullptr); // com o nulo do fim
    *length = full > 0 ? (u64) full - 1u : (u64) wcslen(wide);
    return *length + 4u >= MAX_PATH && !file_long_paths_enabled();
}

bool file_list_dir(Arena *arena, Str8 path, Str8List *names, Str8 *error)
{
    // "<pasta>\*": todas as entradas (a busca devolve também "." e "..", que ficam de fora).
    bool separated = path.len > 0 && file_is_separator(path.data[path.len - 1]);
    Str8 pattern =
        str8_fmt(arena, "%.*s%s*", (int) path.len, (const char *) path.data, separated ? "" : "\\");
    wchar_t *wide = file_wide(arena, pattern, error);
    if (wide == nullptr) {
        return false;
    }
    WIN32_FIND_DATAW found = {0};
    HANDLE find = FindFirstFileExW(wide, FindExInfoBasic, &found, FindExSearchNameMatch, nullptr,
                                   FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        *error = file_failure(arena, "não foi possível abrir a pasta", GetLastError());
        return false;
    }
    bool ok = true;
    do {
        const wchar_t *name = found.cFileName;
        if ((name[0] == L'.' && name[1] == L'\0') ||
            (name[0] == L'.' && name[1] == L'.' && name[2] == L'\0')) {
            continue;
        }
        // Sem WC_ERR_INVALID_CHARS: um UTF-16 inválido vira U+FFFD em vez de sumir da lista.
        int size = WideCharToMultiByte(CP_UTF8, 0, name, -1, nullptr, 0, nullptr, nullptr);
        if (size <= 1) {
            continue; // o nome vazio não existe; só o zero do fim
        }
        char *utf8 = PUSH_ARRAY_NO_ZERO(arena, char, (u64) size);
        (void) WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, size, nullptr, nullptr);
        str8_list_push(arena, names, str8((const u8 *) utf8, (u64) size - 1u));
    } while (FindNextFileW(find, &found));
    DWORD next_error = GetLastError();
    FindClose(find);
    if (next_error != ERROR_NO_MORE_FILES) {
        *error = file_failure(arena, "erro ao ler a pasta", next_error);
        ok = false;
    }
    return ok;
}

// ---- Vigia --------------------------------------------------------------------------------------
// ReadDirectoryChangesW assíncrono (OVERLAPPED) na pasta do arquivo, com o nome conferido em cada
// aviso, e um evento para encerrar: file_watch_wait espera nos dois. O primeiro pedido sai já na
// abertura, porque o Windows só conta as mudanças a partir de um pedido em curso.
//
// No NTFS, o tamanho e a data de um arquivo que outro processo mantém aberto (o -wal do SQLite)
// chegam à pasta mais tarde, às vezes só na gravação seguinte, e com eles o aviso: num Windows 11
// de verdade, várias gravações seguidas ficam sem aviso por mais de 15 s. Quem vigia um
// arquivo assim espera com prazo e confere por conta própria quando ele vence (o app:
// PLATFORM_WATCH_RECHECK_MS, platform_sdl3.c).

#define FILE_WATCH_BUFFER KB(16)
#define FILE_WATCH_NAME   260u

struct FileWatch {
    HANDLE dir;
    HANDLE cancel; // manual: encerrada uma vez, fica
    OVERLAPPED overlapped;
    bool pending; // um ReadDirectoryChangesW em curso
    wchar_t name[FILE_WATCH_NAME];
    DWORD name_len; // em wchar_t
    alignas(DWORD) u8 buffer[FILE_WATCH_BUFFER];
};

static bool file_watch_request(FileWatch *watch)
{
    (void) ResetEvent(watch->overlapped.hEvent);
    watch->pending = ReadDirectoryChangesW(watch->dir, watch->buffer, sizeof(watch->buffer), FALSE,
                                           FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE |
                                               FILE_NOTIFY_CHANGE_LAST_WRITE,
                                           nullptr, &watch->overlapped, nullptr) != 0;
    return watch->pending;
}

FileWatch *file_watch_open(Arena *arena, Str8 path, Str8 *error)
{
    u64 slash = path.len;
    while (slash > 0 && !file_is_separator(path.data[slash - 1])) {
        slash--;
    }
    // A pasta sem a barra do fim, menos na raiz de um disco ou na barra sozinha, que a mantêm.
    bool root = slash == 1 || (slash >= 2 && path.data[slash - 2] == ':');
    Str8 dir = slash == 0 ? S8(".") : str8_prefix(path, root ? slash : slash - 1);
    wchar_t *wide_dir = file_wide(arena, dir, error);
    wchar_t *wide_name =
        wide_dir != nullptr ? file_wide(arena, str8_skip(path, slash), error) : nullptr;
    if (wide_name == nullptr) {
        return nullptr;
    }
    u64 name_len = wcslen(wide_name);
    if (name_len >= FILE_WATCH_NAME) {
        *error = S8("o nome do arquivo vigiado é longo demais");
        return nullptr;
    }
    FileWatch *watch = PUSH_STRUCT(arena, FileWatch);
    watch->dir = CreateFileW(
        wide_dir, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (watch->dir == INVALID_HANDLE_VALUE) {
        *error = file_failure(arena, "não foi possível vigiar a pasta do arquivo", GetLastError());
        return nullptr;
    }
    watch->cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    watch->overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    memcpy(watch->name, wide_name, name_len * sizeof(wchar_t));
    watch->name_len = (DWORD) name_len;
    if (watch->cancel == nullptr || watch->overlapped.hEvent == nullptr ||
        !file_watch_request(watch)) {
        *error = file_failure(arena, "não foi possível vigiar o arquivo", GetLastError());
        file_watch_close(watch);
        return nullptr;
    }
    return watch;
}

FileWatchEvent file_watch_wait(FileWatch *watch, i32 timeout_ms)
{
    ASSERT(watch != nullptr);
    // O prazo é um instante: o aviso de outro arquivo da pasta não o recomeça.
    u64 deadline = timeout_ms < 0 ? 0 : process_clock_us() + (u64) timeout_ms * 1000u;
    for (;;) {
        if (!watch->pending && !file_watch_request(watch)) {
            return FILE_WATCH_CLOSED;
        }
        DWORD wait = INFINITE;
        if (timeout_ms >= 0) {
            u64 now = process_clock_us();
            wait = now >= deadline ? 0 : (DWORD) ((deadline - now + 999u) / 1000u);
        }
        HANDLE handles[2] = {watch->overlapped.hEvent, watch->cancel};
        DWORD woke = WaitForMultipleObjects(2, handles, FALSE, wait);
        if (woke == WAIT_TIMEOUT) {
            return FILE_WATCH_TIMEOUT;
        }
        if (woke != WAIT_OBJECT_0) {
            return FILE_WATCH_CLOSED; // encerrada (ou a espera falhou)
        }
        DWORD bytes = 0;
        bool ok = GetOverlappedResult(watch->dir, &watch->overlapped, &bytes, FALSE) != 0;
        watch->pending = false;
        if (!ok) {
            return FILE_WATCH_CLOSED;
        }
        if (bytes == 0) {
            return FILE_WATCH_CHANGED; // os avisos não couberam: algo mudou, sem dizer o quê
        }
        bool hit = false;
        for (DWORD at = 0;;) {
            const FILE_NOTIFY_INFORMATION *info =
                (const FILE_NOTIFY_INFORMATION *) (watch->buffer + at);
            DWORD len = info->FileNameLength / (DWORD) sizeof(wchar_t);
            hit = hit || (len == watch->name_len &&
                          CompareStringOrdinal(info->FileName, (int) len, watch->name,
                                               (int) watch->name_len, TRUE) == CSTR_EQUAL);
            if (info->NextEntryOffset == 0) {
                break;
            }
            at += info->NextEntryOffset;
        }
        if (hit) {
            return FILE_WATCH_CHANGED;
        }
    }
}

void file_watch_cancel(FileWatch *watch)
{
    ASSERT(watch != nullptr);
    (void) SetEvent(watch->cancel);
}

void file_watch_close(FileWatch *watch)
{
    if (watch == nullptr) {
        return;
    }
    if (watch->pending) {
        DWORD bytes = 0;
        (void) CancelIoEx(watch->dir, &watch->overlapped);
        (void) GetOverlappedResult(watch->dir, &watch->overlapped, &bytes, TRUE);
    }
    if (watch->dir != INVALID_HANDLE_VALUE && watch->dir != nullptr) {
        (void) CloseHandle(watch->dir);
    }
    if (watch->cancel != nullptr) {
        (void) CloseHandle(watch->cancel);
    }
    if (watch->overlapped.hEvent != nullptr) {
        (void) CloseHandle(watch->overlapped.hEvent);
    }
}
