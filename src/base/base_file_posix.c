// base_file_posix.c — base_file.h no POSIX (Linux). Incluído por base.c fora do Windows (lá,
// base_file_win32.c, uma unidade separada).
//
// Ler: open com O_NONBLOCK (abrir um FIFO sem escritor não trava) e fstat no próprio descritor (o
// tipo e o tamanho são os do arquivo aberto, não os de um nome que pode ter mudado). Gravar: um
// temporário criado com O_EXCL ao lado do destino, fsync, rename por cima e fsync da pasta.

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#ifdef __linux__
#    include <poll.h>
#    include <sys/eventfd.h>
#    include <sys/inotify.h>
#endif

#define FILE_COPY_CHUNK    KB(64)
#define FILE_PRELOAD_CHUNK MB(1)

// Os temporários de um processo não se repetem (o nome leva o pid e este contador).
static atomic_uint file_temp_counter;

// O motivo de uma falha do sistema em português (o strerror responde em inglês no locale "C").
static Str8 file_reason(Arena *arena, int error)
{
    switch (error) {
    case ENOENT:
        return S8("o caminho não existe");
    case ENOTDIR:
        return S8("uma parte do caminho não é uma pasta");
    case EACCES:
    case EPERM:
        return S8("sem permissão");
    case EROFS:
        return S8("o sistema de arquivos é somente leitura");
    case ENOSPC:
    case EDQUOT:
        return S8("sem espaço no disco");
    case EISDIR:
        return S8("o caminho é de uma pasta");
    case ELOOP:
        return S8("links simbólicos demais no caminho");
    case ENAMETOOLONG:
        return S8("o caminho é longo demais");
    case EMFILE:
    case ENFILE:
        return S8("arquivos abertos demais");
    case EEXIST:
        return S8("já existe");
    case ENOTEMPTY:
        return S8("a pasta não está vazia");
    case EXDEV:
        return S8("os dois caminhos estão em sistemas de arquivos diferentes");
    case EBUSY:
    case ETXTBSY:
        return S8("o arquivo está em uso");
    case EIO:
        return S8("erro de entrada e saída no disco");
    default:
        return str8_fmt(arena, "erro %d do sistema", error);
    }
}

static Str8 file_failure(Arena *arena, const char *what, int error)
{
    Str8 reason = file_reason(arena, error);
    return str8_fmt(arena, "%s (%.*s)", what, (int) reason.len, (const char *) reason.data);
}

// read() até encher `size` ou o fim do arquivo; -1 em erro (errno). Repete o que o sinal cortou.
static i64 file_read_fd(int fd, u8 *data, u64 size)
{
    u64 done = 0;
    while (done < size) {
        ssize_t got = read(fd, data + done, (size_t) MIN(size - done, (u64) GB(1)));
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0) {
            return -1;
        }
        if (got == 0) {
            break;
        }
        done += (u64) got;
    }
    return (i64) done;
}

static bool file_write_fd(int fd, const u8 *data, u64 size)
{
    u64 done = 0;
    while (done < size) {
        ssize_t put = write(fd, data + done, (size_t) MIN(size - done, (u64) GB(1)));
        if (put < 0 && errno == EINTR) {
            continue;
        }
        if (put <= 0) {
            if (put == 0) {
                errno = EIO;
            }
            return false;
        }
        done += (u64) put;
    }
    return true;
}

// Abre `path` para ler, só se for arquivo comum; o tamanho em `size`. -1 com a mensagem em `error`.
static int file_open_regular(Arena *arena, const char *path, u64 *size, Str8 *error)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        *error = errno == ENOENT ? S8(FILE_ERROR_NOT_FOUND)
                                 : file_failure(arena, "não foi possível abrir o arquivo", errno);
        return -1;
    }
    struct stat info = {0};
    if (fstat(fd, &info) != 0) {
        *error = file_failure(arena, "não foi possível consultar o arquivo", errno);
        close(fd);
        return -1;
    }
    if (!S_ISREG(info.st_mode)) {
        *error = S_ISDIR(info.st_mode) ? S8(FILE_ERROR_DIRECTORY) : S8(FILE_ERROR_NOT_REGULAR);
        close(fd);
        return -1;
    }
    *size = (u64) info.st_size;
    return fd;
}

bool file_info(Arena *arena, Str8 path, FileInfo *info, Str8 *error)
{
    *info = (FileInfo) {0};
    struct stat st = {0};
    if (stat(str8_to_cstr(arena, path), &st) != 0) {
        if (errno == ENOENT || errno == ENOTDIR) {
            return true; // FILE_KIND_MISSING
        }
        *error = file_failure(arena, "não foi possível consultar o caminho", errno);
        return false;
    }
    if (S_ISREG(st.st_mode)) {
        *info = (FileInfo) {.kind = FILE_KIND_REGULAR, .size = (u64) st.st_size};
    } else {
        info->kind = S_ISDIR(st.st_mode) ? FILE_KIND_DIRECTORY : FILE_KIND_OTHER;
    }
    return true;
}

bool file_real_path(Arena *arena, Str8 path, Str8 *out, Str8 *error)
{
    char *real = realpath(str8_to_cstr(arena, path), nullptr);
    if (real == nullptr) {
        *error = errno == ENOENT || errno == ENOTDIR
                     ? S8(FILE_ERROR_NOT_FOUND)
                     : file_failure(arena, "não foi possível resolver o caminho", errno);
        return false;
    }
    *out = str8_copy(arena, str8_cstr(real));
    free(real);
    return true;
}

bool file_path_within(Str8 path, Str8 dir)
{
    if (dir.len == 0 || path.len <= dir.len || !str8_starts_with(path, dir)) {
        return false;
    }
    return dir.data[dir.len - 1] == '/' || (path.data[dir.len] == '/' && path.len > dir.len + 1);
}

bool file_entry_name(Arena *arena, Str8 path, Str8 *out, Str8 *error)
{
    u64 part = path.len;
    while (part > 0 && path.data[part - 1] != '/') {
        part--;
    }
    Str8 wanted = str8_skip(path, part);
    TempArena scratch = scratch_begin(&arena, 1);
    // Onde a caixa conta (o normal no Linux), o nome exato existe ou não existe: a pasta só é lida
    // quando ele falta, para achar o nome com outra caixa. Sem isso, uma pasta com mil imagens
    // citadas seria lida mil vezes.
    struct stat st;
    if (lstat(str8_to_cstr(scratch.arena, path), &st) == 0) {
        scratch_end(scratch);
        *out = str8_copy(arena, wanted);
        return true;
    }
    Str8List names = {};
    bool ok =
        file_list_dir(scratch.arena, part > 0 ? str8_prefix(path, part) : S8("."), &names, error);
    Str8 found = {};
    for (Str8Node *node = names.first; ok && node != nullptr; node = node->next) {
        Str8 name = node->string;
        if (str8_equal(name, wanted)) {
            found = name;
            break;
        }
        bool same = name.len == wanted.len;
        for (u64 i = 0; same && i < name.len; i++) {
            u8 a = name.data[i], b = wanted.data[i];
            same = (a >= 'A' && a <= 'Z' ? a + 32u : a) == (b >= 'A' && b <= 'Z' ? b + 32u : b);
        }
        if (same) {
            found = name;
        }
    }
    if (ok && found.len == 0) {
        *error = S8(FILE_ERROR_NOT_FOUND);
        ok = false;
    }
    if (ok) {
        *out = str8_copy(arena, found);
    } else {
        *error = str8_copy(arena, *error);
    }
    scratch_end(scratch);
    return ok;
}

bool file_read_upto(Arena *arena, Str8 path, u64 max, Str8 *out, Str8 *error)
{
    u64 size = 0;
    int fd = file_open_regular(arena, str8_to_cstr(arena, path), &size, error);
    if (fd < 0) {
        return false;
    }
    // Inteiro: o tamanho e mais um byte, que precisa não existir (senão o arquivo cresceu).
    // Grande demais: só os max + 1 primeiros. Os tamanhos de arquivo cabem em 63 bits.
    bool whole = size <= max;
    u64 capacity = whole ? size + 1 : max + 1;
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, capacity);
    i64 got = file_read_fd(fd, data, capacity);
    int read_error = errno;
    close(fd);
    if (got < 0) {
        *error = file_failure(arena, "erro ao ler o arquivo", read_error);
        return false;
    }
    if ((u64) got != (whole ? size : capacity)) {
        *error = S8(FILE_ERROR_CHANGED);
        return false;
    }
    *out = str8(data, (u64) got);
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

// A pasta de `path` ("." se ele não tem nenhuma), para o fsync depois da troca de nome.
static const char *file_parent(Arena *arena, Str8 path)
{
    u64 slash = path.len;
    while (slash > 0 && path.data[slash - 1] != '/') {
        slash--;
    }
    return slash == 0 ? "." : str8_to_cstr(arena, str8_prefix(path, slash == 1 ? 1 : slash - 1));
}

// Um temporário novo ao lado de `path` (O_EXCL: nunca um que já existe), aberto para gravar.
static int file_create_temp(Arena *arena, Str8 path, const char **temp, Str8 *error)
{
    for (u32 attempt = 0; attempt < 16; attempt++) {
        u32 n = atomic_fetch_add(&file_temp_counter, 1u);
        *temp = str8_to_cstr(arena, str8_fmt(arena, "%.*s.tmp-%ld-%u", (int) path.len,
                                             (const char *) path.data, (long) getpid(), n));
        int fd = open(*temp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOCTTY, 0666);
        if (fd >= 0) {
            return fd;
        }
        if (errno != EEXIST) {
            *error = file_failure(arena, "não foi possível criar o arquivo temporário", errno);
            return -1;
        }
    }
    *error = S8("não foi possível criar o arquivo temporário (os nomes já existem)");
    return -1;
}

// Grava no disco a pasta de `path`: uma troca de nome só sobrevive a uma queda de energia com ela.
// Um sistema de arquivos que não faz fsync de pasta (EINVAL) já garante isso de outro jeito; uma
// pasta que não se abre para leitura não deixa conferir (nada a fazer).
static bool file_sync_parent(Arena *arena, Str8 path, Str8 *error)
{
    int dir = open(file_parent(arena, path), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) {
        return true;
    }
    bool synced = fsync(dir) == 0 || errno == EINVAL;
    int dir_error = errno;
    close(dir);
    if (!synced) {
        *error = file_failure(arena,
                              "o arquivo foi trocado, mas a pasta não foi gravada no disco (a "
                              "troca pode não sobreviver a uma queda de energia)",
                              dir_error);
    }
    return synced;
}

// Termina um temporário gravado: fsync, fecha, troca o nome por cima de `path` e grava a pasta.
// Em falha, apaga o temporário. Fecha `fd` em todos os casos.
static bool file_commit_temp(Arena *arena, int fd, const char *temp, Str8 path, Str8 *error)
{
    int sync_error = fsync(fd) == 0 ? 0 : errno;
    int close_error = close(fd) == 0 ? 0 : errno;
    if (sync_error != 0 || close_error != 0) {
        *error = file_failure(arena, "falha ao gravar no disco",
                              sync_error != 0 ? sync_error : close_error);
        (void) unlink(temp);
        return false;
    }
    if (rename(temp, str8_to_cstr(arena, path)) != 0) {
        *error = file_failure(arena, "não foi possível trocar o arquivo pelo novo", errno);
        (void) unlink(temp);
        return false;
    }
    return file_sync_parent(arena, path, error);
}

bool file_write_atomic(Arena *arena, Str8 path, Str8 data, Str8 *error)
{
    const char *temp = nullptr;
    int fd = file_create_temp(arena, path, &temp, error);
    if (fd < 0) {
        return false;
    }
    if (!file_write_fd(fd, data.data, data.len)) {
        *error = file_failure(arena, "falha ao gravar o arquivo", errno);
        close(fd);
        (void) unlink(temp);
        return false;
    }
    return file_commit_temp(arena, fd, temp, path, error);
}

bool file_copy(Arena *arena, Str8 from, Str8 to, Str8 *error)
{
    u64 size = 0;
    int source = file_open_regular(arena, str8_to_cstr(arena, from), &size, error);
    if (source < 0) {
        return false;
    }
    const char *temp = nullptr;
    int fd = file_create_temp(arena, to, &temp, error);
    if (fd < 0) {
        close(source);
        return false;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    u8 *chunk = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, FILE_COPY_CHUNK);
    bool ok = true;
    for (;;) {
        i64 got = file_read_fd(source, chunk, FILE_COPY_CHUNK);
        if (got < 0) {
            *error = file_failure(arena, "erro ao ler o arquivo de origem", errno);
            ok = false;
            break;
        }
        if (got == 0) {
            break;
        }
        if (!file_write_fd(fd, chunk, (u64) got)) {
            *error = file_failure(arena, "falha ao gravar a cópia", errno);
            ok = false;
            break;
        }
    }
    scratch_end(scratch);
    close(source);
    if (!ok) {
        close(fd);
        (void) unlink(temp);
        return false;
    }
    return file_commit_temp(arena, fd, temp, to, error);
}

void file_preload(Arena *arena, Str8 path)
{
    u64 size = 0;
    Str8 ignored = {};
    int fd = file_open_regular(arena, str8_to_cstr(arena, path), &size, &ignored);
    if (fd < 0) {
        return;
    }
    (void) posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL); // a leitura antecipada maior
    TempArena scratch = scratch_begin(&arena, 1);
    u8 *chunk = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, FILE_PRELOAD_CHUNK);
    while (file_read_fd(fd, chunk, FILE_PRELOAD_CHUNK) > 0) {
    }
    scratch_end(scratch);
    close(fd);
}

bool file_append(Arena *arena, Str8 path, Str8 data, Str8 *error)
{
    // O_NONBLOCK: um FIFO sem leitor dá ENXIO em vez de travar (num arquivo comum, nada muda).
    int fd = open(str8_to_cstr(arena, path),
                  O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOCTTY | O_NONBLOCK, 0600);
    if (fd < 0) {
        *error = file_failure(arena, "não foi possível abrir o arquivo", errno);
        return false;
    }
    int write_error = file_write_fd(fd, data.data, data.len) ? 0 : errno;
    if (close(fd) != 0 && write_error == 0) {
        write_error = errno;
    }
    if (write_error != 0) {
        *error = file_failure(arena, "falha ao gravar o arquivo", write_error);
        return false;
    }
    return true;
}

bool file_rename(Arena *arena, Str8 from, Str8 to, Str8 *error)
{
    if (rename(str8_to_cstr(arena, from), str8_to_cstr(arena, to)) != 0) {
        *error = file_failure(arena, "não foi possível trocar o nome do arquivo", errno);
        return false;
    }
    // A pasta do nome novo (e a do velho, se é outra) no disco, como o MOVEFILE_WRITE_THROUGH faz
    // no Windows.
    bool same = str8_equal(str8_cstr(file_parent(arena, from)), str8_cstr(file_parent(arena, to)));
    return file_sync_parent(arena, to, error) && (same || file_sync_parent(arena, from, error));
}

bool file_delete(Arena *arena, Str8 path, Str8 *error)
{
    if (unlink(str8_to_cstr(arena, path)) != 0 && errno != ENOENT) {
        *error = file_failure(arena, "não foi possível apagar o arquivo", errno);
        return false;
    }
    return true;
}

bool file_make_dirs(Arena *arena, Str8 path, Str8 *error)
{
    // Cada prefixo que termina antes de uma '/' (e o caminho inteiro), do começo para o fim.
    for (u64 end = 1; end <= path.len; end++) {
        if (end < path.len && path.data[end] != '/') {
            continue;
        }
        if (path.data[end - 1] == '/') {
            continue; // "//" ou a '/' do fim
        }
        const char *prefix = str8_to_cstr(arena, str8_prefix(path, end));
        if (mkdir(prefix, 0700) == 0) {
            continue;
        }
        // Uma pasta que já existe pode responder EEXIST ou, numa pasta-mãe sem permissão de
        // escrita, EACCES: vale o que ela é.
        int make_error = errno;
        struct stat st = {0};
        if (stat(prefix, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                continue;
            }
            *error = str8_fmt(arena, "%s já existe e não é uma pasta", prefix);
            return false;
        }
        *error = file_failure(arena, "não foi possível criar a pasta", make_error);
        return false;
    }
    return true;
}

bool file_disk_free(Arena *arena, Str8 path, u64 *bytes, Str8 *error)
{
    struct statvfs fs = {};
    if (statvfs(str8_to_cstr(arena, path), &fs) != 0) {
        *error = file_failure(arena, "não foi possível ler o espaço livre do disco", errno);
        return false;
    }
    *bytes = (u64) fs.f_bavail * (u64) fs.f_frsize;
    return true;
}

bool file_path_too_long(Arena *arena, Str8 path, u64 *length)
{
    (void) arena;
    *length = path.len;
    return false; // o PATH_MAX de 4096 do Linux é o do caminho relativo a cada chamada
}

bool file_remove_dir(Arena *arena, Str8 path, Str8 *error)
{
    if (rmdir(str8_to_cstr(arena, path)) != 0 && errno != ENOENT) {
        *error = file_failure(arena, "não foi possível apagar a pasta", errno);
        return false;
    }
    return true;
}

bool file_set_executable(Arena *arena, Str8 path, Str8 *error)
{
    if (chmod(str8_to_cstr(arena, path), 0755) != 0) {
        *error = file_failure(arena, "não foi possível tornar o arquivo executável", errno);
        return false;
    }
    return true;
}

bool file_list_dir(Arena *arena, Str8 path, Str8List *names, Str8 *error)
{
    DIR *dir = opendir(str8_to_cstr(arena, path));
    if (dir == nullptr) {
        *error = file_failure(arena, "não foi possível abrir a pasta", errno);
        return false;
    }
    for (;;) {
        errno = 0; // readdir só muda errno em erro: nullptr com 0 é o fim
        struct dirent *entry = readdir(dir);
        if (entry == nullptr) {
            int read_error = errno;
            closedir(dir);
            if (read_error != 0) {
                *error = file_failure(arena, "erro ao ler a pasta", read_error);
                return false;
            }
            return true;
        }
        Str8 name = str8_cstr(entry->d_name);
        if (!str8_equal(name, S8(".")) && !str8_equal(name, S8(".."))) {
            str8_list_push(arena, names, str8_copy(arena, name));
        }
    }
}

// ---- Vigia --------------------------------------------------------------------------------------
// O inotify na pasta do arquivo (o nome conferido em cada evento) e um eventfd para encerrar:
// file_watch_wait espera nos dois com poll.

#ifdef __linux__

struct FileWatch {
    int inotify;
    int cancel;     // eventfd: escrito por file_watch_cancel
    char name[256]; // o nome do arquivo na pasta (NAME_MAX + 1)
};

FileWatch *file_watch_open(Arena *arena, Str8 path, Str8 *error)
{
    u64 slash = path.len;
    while (slash > 0 && path.data[slash - 1] != '/') {
        slash--;
    }
    Str8 name = str8_skip(path, slash);
    if (name.len == 0 || name.len >= sizeof(((FileWatch *) nullptr)->name)) {
        *error = S8("o nome do arquivo vigiado é vazio ou longo demais");
        return nullptr;
    }
    int notify = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (notify < 0) {
        *error = file_failure(arena, "não foi possível vigiar o arquivo", errno);
        return nullptr;
    }
    const char *dir = file_parent(arena, path);
    if (inotify_add_watch(notify, dir, IN_MODIFY | IN_CREATE | IN_MOVED_TO | IN_CLOSE_WRITE) < 0) {
        *error = file_failure(arena, "não foi possível vigiar a pasta do arquivo", errno);
        (void) close(notify);
        return nullptr;
    }
    int cancel = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (cancel < 0) {
        *error = file_failure(arena, "não foi possível vigiar o arquivo", errno);
        (void) close(notify);
        return nullptr;
    }
    FileWatch *watch = PUSH_STRUCT(arena, FileWatch);
    watch->inotify = notify;
    watch->cancel = cancel;
    memcpy(watch->name, name.data, name.len);
    return watch;
}

FileWatchEvent file_watch_wait(FileWatch *watch, i32 timeout_ms)
{
    ASSERT(watch != nullptr);
    // O prazo é um instante: um sinal (EINTR) ou o aviso de outro arquivo da pasta não o recomeçam.
    u64 deadline = timeout_ms < 0 ? 0 : process_clock_us() + (u64) timeout_ms * 1000u;
    for (;;) {
        int wait = -1;
        if (timeout_ms >= 0) {
            u64 now = process_clock_us();
            wait = now >= deadline ? 0 : (int) ((deadline - now + 999u) / 1000u);
        }
        struct pollfd fds[2] = {{.fd = watch->inotify, .events = POLLIN},
                                {.fd = watch->cancel, .events = POLLIN}};
        int ready = poll(fds, 2, wait);
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        u32 bad = (u32) POLLERR | (u32) POLLHUP | (u32) POLLNVAL;
        if (ready < 0 || fds[1].revents != 0 || ((u32) fds[0].revents & bad) != 0) {
            return FILE_WATCH_CLOSED;
        }
        if (ready == 0) {
            return FILE_WATCH_TIMEOUT;
        }
        // Lê todos os eventos que já chegaram: uma gravação grande gera muitos, e contam como um.
        bool hit = false;
        alignas(struct inotify_event) char buffer[4096];
        for (;;) {
            ssize_t got = read(watch->inotify, buffer, sizeof(buffer));
            if (got <= 0) {
                break;
            }
            for (ssize_t at = 0; at + (ssize_t) sizeof(struct inotify_event) <= got;) {
                const struct inotify_event *event = (const struct inotify_event *) (buffer + at);
                hit = hit || (event->len > 0 && strcmp(event->name, watch->name) == 0) ||
                      (event->mask & (u32) IN_Q_OVERFLOW) != 0;
                at += (ssize_t) sizeof(struct inotify_event) + (ssize_t) event->len;
            }
        }
        if (hit) {
            return FILE_WATCH_CHANGED;
        }
    }
}

void file_watch_cancel(FileWatch *watch)
{
    ASSERT(watch != nullptr);
    u64 one = 1;
    (void) !write(watch->cancel, &one, sizeof(one)); // cheio (impossível com um só): já encerrada
}

void file_watch_close(FileWatch *watch)
{
    if (watch != nullptr) {
        (void) close(watch->inotify);
        (void) close(watch->cancel);
    }
}

#else

FileWatch *file_watch_open(Arena *arena, Str8 path, Str8 *error)
{
    (void) arena;
    (void) path;
    *error = S8("este sistema não tem vigia de arquivo");
    return nullptr;
}

FileWatchEvent file_watch_wait(FileWatch *watch, i32 timeout_ms)
{
    (void) watch;
    (void) timeout_ms;
    return FILE_WATCH_CLOSED;
}

void file_watch_cancel(FileWatch *watch) { (void) watch; }

void file_watch_close(FileWatch *watch) { (void) watch; }

#endif
