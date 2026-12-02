// base_process_posix.c — base_process.h no POSIX (Linux). Incluído por base.c fora do Windows.
//
// fork + exec: tudo o que o filho usa (os argv em C, a pasta) é preparado antes do fork, e entre o
// fork e o exec o filho só chama funções seguras depois de um fork (dup2, chdir, setsid, open,
// write, _exit): o app tem várias threads. Uma falha do exec volta ao pai por um cano com
// FD_CLOEXEC (fechado sozinho quando o exec dá certo). Lançar solto é um fork duplo com setsid: o
// neto, numa sessão própria, é adotado pelo init e nunca vira zumbi do app.
//
// A entrada vai por um cano sem bloqueio, escrita aos poucos dentro da espera de quem lê a saída
// (process_read_timeout: um poll nos dois canos), nunca toda de uma vez antes: o filho que ecoa o
// que lê enche a saída, e quem escrevesse tudo antes de ler travaria com ele.

#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>

struct Process {
    pid_t pid;
    int out; // a saída padrão e a de erro; −1 depois de fechada
    int in;  // a entrada ainda por escrever (sem bloqueio); −1 depois de escrita ou fechada
    Str8 input;
    u64 input_at;
    bool waited;
};

// argv em C, terminado em nullptr, na arena.
static char **process_c_argv(Arena *arena, const ProcessOptions *options)
{
    char **argv = PUSH_ARRAY(arena, char *, (u64) options->argc + 1u);
    for (u32 i = 0; i < options->argc; i++) {
        argv[i] = (char *) str8_to_cstr(arena, options->argv[i]);
    }
    return argv;
}

static bool process_cloexec_pipe(int fds[2])
{
    if (pipe(fds) != 0) {
        return false;
    }
    (void) fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    (void) fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    return true;
}

// No filho: avisa o pai do errno pelo cano de falha e sai.
[[noreturn]] static void process_child_fail(int fail)
{
    int code = errno;
    ssize_t ignored = write(fail, &code, sizeof(code));
    (void) ignored;
    _exit(127);
}

// No pai: o errno que o filho mandou (0: o exec deu certo e o cano fechou sozinho).
static int process_child_errno(int fail)
{
    int code = 0;
    ssize_t got = 0;
    do {
        got = read(fail, &code, sizeof(code));
    } while (got < 0 && errno == EINTR);
    close(fail);
    return got == (ssize_t) sizeof(code) ? code : 0;
}

static Str8 process_errno_text(Arena *arena, const char *what, int code)
{
    return str8_fmt(arena, "%s (%s)", what,
                    code == ENOENT   ? "o executável não existe"
                    : code == EACCES ? "sem permissão para executar"
                                     : "o sistema recusou");
}

static void process_close_input(Process *process)
{
    if (process->in >= 0) {
        close(process->in);
        process->in = -1;
    }
}

// Escreve da entrada o que o cano aceita agora (sem bloquear); fecha-a no fim ou quando o filho
// fechou o lado dele.
static void process_feed(Process *process)
{
    // Um filho que fecha a entrada antes de ler tudo não derruba quem escreve (SIGPIPE).
    struct sigaction ignore = {.sa_handler = SIG_IGN};
    struct sigaction old = {};
    (void) sigaction(SIGPIPE, &ignore, &old);
    while (process->in >= 0 && process->input_at < process->input.len) {
        ssize_t wrote = write(process->in, process->input.data + process->input_at,
                              process->input.len - process->input_at);
        if (wrote > 0) {
            process->input_at += (u64) wrote;
        } else if (wrote < 0 && errno == EINTR) {
            continue;
        } else if (wrote < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break; // o cano está cheio: o resto na próxima espera
        } else {
            process_close_input(process); // o filho não quer mais (EPIPE)
        }
    }
    (void) sigaction(SIGPIPE, &old, nullptr);
    if (process->input_at >= process->input.len) {
        process_close_input(process);
    }
}

u64 process_clock_us(void)
{
    struct timespec now = {};
    (void) clock_gettime(CLOCK_MONOTONIC, &now);
    return (u64) now.tv_sec * 1000000u + (u64) now.tv_nsec / 1000u;
}

Process *process_start(Arena *arena, const ProcessOptions *options, Str8 *error)
{
    ASSERT(arena != nullptr && options != nullptr && error != nullptr);
    *error = (Str8) {};
    if (options->argc == 0 || options->argv[0].len == 0) {
        *error = S8("sem o executável");
        return nullptr;
    }
    char **argv = process_c_argv(arena, options);
    const char *cwd = options->cwd.len > 0 ? str8_to_cstr(arena, options->cwd) : nullptr;
    bool search = memchr(options->argv[0].data, '/', options->argv[0].len) == nullptr;
    int fail[2] = {-1, -1};
    if (!process_cloexec_pipe(fail)) {
        *error = S8("o sistema não deu o cano do processo");
        return nullptr;
    }

    if (options->detach) {
        if (search) {
            close(fail[0]);
            close(fail[1]);
            *error = S8("para lançar solto, o executável precisa do caminho");
            return nullptr;
        }
        pid_t child = fork();
        if (child == 0) {
            close(fail[0]);
            (void) setsid();
            pid_t grand = fork();
            if (grand != 0) {
                _exit(grand < 0 ? 1 : 0);
            }
            int null = open("/dev/null", O_RDWR);
            if (null >= 0) {
                (void) dup2(null, 0);
                (void) dup2(null, 1);
                (void) dup2(null, 2);
            }
            if (cwd != nullptr && chdir(cwd) != 0) {
                process_child_fail(fail[1]);
            }
            execv(argv[0], argv);
            process_child_fail(fail[1]);
        }
        close(fail[1]);
        if (child < 0) {
            close(fail[0]);
            *error = S8("o sistema não criou o processo");
            return nullptr;
        }
        int status = 0;
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
        }
        int code = process_child_errno(fail[0]);
        if (code != 0) {
            *error = process_errno_text(arena, "não foi possível lançar o processo", code);
        }
        return nullptr;
    }

    int out[2] = {-1, -1};
    int in[2] = {-1, -1};
    if (!process_cloexec_pipe(out) || (options->input.len > 0 && !process_cloexec_pipe(in))) {
        close(fail[0]);
        close(fail[1]);
        for (u32 i = 0; i < 2; i++) {
            if (out[i] >= 0) {
                close(out[i]);
            }
        }
        *error = S8("o sistema não deu os canos do processo");
        return nullptr;
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(fail[0]);
        (void) dup2(out[1], 1);
        (void) dup2(out[1], 2);
        if (in[0] >= 0) {
            (void) dup2(in[0], 0);
        } else {
            int null = open("/dev/null", O_RDONLY);
            if (null >= 0) {
                (void) dup2(null, 0);
            }
        }
        if (cwd != nullptr && chdir(cwd) != 0) {
            process_child_fail(fail[1]);
        }
        if (search) {
            execvp(argv[0], argv);
        } else {
            execv(argv[0], argv);
        }
        process_child_fail(fail[1]);
    }
    close(fail[1]);
    close(out[1]);
    if (in[0] >= 0) {
        close(in[0]);
    }
    if (pid < 0) {
        close(fail[0]);
        close(out[0]);
        if (in[1] >= 0) {
            close(in[1]);
        }
        *error = S8("o sistema não criou o processo");
        return nullptr;
    }
    int code = process_child_errno(fail[0]);
    if (code != 0) {
        close(out[0]);
        if (in[1] >= 0) {
            close(in[1]);
        }
        while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
        }
        *error = process_errno_text(arena, "não foi possível rodar o programa", code);
        return nullptr;
    }
    Process *process = PUSH_STRUCT(arena, Process);
    *process = (Process) {.pid = pid, .out = out[0], .in = -1};
    if (in[1] >= 0) {
        int status = fcntl(in[1], F_GETFL);
        (void) fcntl(in[1], F_SETFL, (int) ((unsigned) status | (unsigned) O_NONBLOCK));
        process->in = in[1];
        process->input = str8_copy(arena, options->input);
        process_feed(process); // o que já cabe no cano
    }
    return process;
}

i64 process_read_timeout(Process *process, u8 *buffer, u64 capacity, i32 timeout_ms)
{
    if (process == nullptr || process->out < 0) {
        return 0;
    }
    u64 deadline = timeout_ms >= 0 ? process_clock_us() + (u64) timeout_ms * 1000u : 0;
    for (;;) {
        struct pollfd fds[2] = {
            {.fd = process->out, .events = POLLIN},
            {.fd = process->in, .events = POLLOUT},
        };
        nfds_t count = process->in >= 0 ? 2u : 1u;
        int wait = -1;
        if (timeout_ms >= 0) {
            u64 now = process_clock_us();
            wait = now >= deadline ? 0 : (int) ((deadline - now + 999u) / 1000u);
        }
        int ready = poll(fds, count, wait);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (ready == 0) {
            return PROCESS_READ_TIMEOUT;
        }
        if (count == 2u && fds[1].revents != 0) {
            process_feed(process); // POLLOUT, ou POLLERR/POLLHUP (o filho fechou a entrada)
        }
        if (fds[0].revents != 0) {
            ssize_t got = read(process->out, buffer, capacity);
            if (got >= 0) {
                return (i64) got;
            }
            if (errno != EINTR && errno != EAGAIN) {
                return -1;
            }
        }
    }
}

i64 process_read(Process *process, u8 *buffer, u64 capacity)
{
    return process_read_timeout(process, buffer, capacity, -1);
}

bool process_wait(Process *process, i32 *exit_code)
{
    if (process == nullptr) {
        return false;
    }
    process_close_input(process);
    int status = 0;
    pid_t got = 0;
    do {
        got = waitpid(process->pid, &status, 0);
    } while (got < 0 && errno == EINTR);
    process->waited = got == process->pid;
    if (exit_code != nullptr) {
        *exit_code = WIFEXITED(status)     ? WEXITSTATUS(status)
                     : WIFSIGNALED(status) ? 128 + WTERMSIG(status)
                                           : -1;
    }
    return process->waited;
}

i64 process_pid(const Process *process) { return process != nullptr ? (i64) process->pid : 0; }

void process_close(Process *process)
{
    if (process == nullptr) {
        return;
    }
    process_close_input(process);
    if (process->out >= 0) {
        close(process->out);
        process->out = -1;
    }
}

i64 process_current_pid(void) { return (i64) getpid(); }

Str8 process_program_dir(Arena *arena)
{
    char path[4096];
    ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1u);
    if (len <= 0 || (size_t) len >= sizeof(path) - 1u) {
        return (Str8) {}; // falhou, ou o caminho encheu o espaço e pode ter sido cortado
    }
    while (len > 0 && path[len - 1] != '/') {
        len--;
    }
    return len > 1 ? str8_copy(arena, str8((const u8 *) path, (u64) len - 1u)) : (Str8) {};
}

void process_lead_group(void) { (void) setpgid(0, 0); }

bool process_kill_tree(i64 pid)
{
    if (pid <= 1) {
        return false;
    }
    if (kill((pid_t) -pid, SIGTERM) == 0) {
        return true;
    }
    return kill((pid_t) pid, SIGTERM) == 0; // não é líder de grupo: só ele
}

bool process_alive(i64 pid) { return pid > 1 && (kill((pid_t) pid, 0) == 0 || errno == EPERM); }
