// base_process_win32.c — base_process.h no Windows: CreateProcessW com a linha de comando montada
// pelas regras do CommandLineToArgvW (as aspas e as barras invertidas antes delas), a saída padrão
// e a de erro num cano só, a entrada num cano escrito e fechado, sem janela de console. O processo
// nasce suspenso, entra num job com JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE e só então roda: quando quem
// o criou morre (o runner, morto pelo app que cancela), o job fecha e leva a árvore inteira. Um
// .cmd ou .bat (as CLIs instaladas pelo npm) roda pelo cmd.exe /d /s /c "...".
//
// Incluído por base_win32.c (a unidade separada da base no Windows), depois de base_file_win32.c,
// de quem usa file_wide.
//
// A entrada vai por uma thread própria, que a escreve e fecha o cano: os canos anônimos do Windows
// não esperam com prazo nem sem bloqueio, e quem escrevesse tudo antes de ler travaria com um
// filho que ecoa o que lê. A leitura com prazo espera pelo PeekNamedPipe (de 1 em 1 ms no começo,
// até 10 ms), só no runner dos agentes, nunca no app.

typedef struct Process_Feed {
    HANDLE pipe; // o lado de escrita da entrada (a thread o fecha)
    Str8 input;
    volatile LONG stop; // pedido de parar (InterlockedExchange): nenhuma escrita começa depois dele
} Process_Feed;

struct Process {
    HANDLE process;
    HANDLE job;
    HANDLE out;    // o lado de leitura da saída; nullptr depois de fechado
    HANDLE feeder; // a thread que escreve a entrada; nullptr sem entrada ou depois de esperada
    Process_Feed *feed;
    DWORD pid;
};

static DWORD WINAPI process_feed_thread(void *param)
{
    Process_Feed *feed = param;
    u64 at = 0;
    while (at < feed->input.len && InterlockedCompareExchange(&feed->stop, 0, 0) == 0) {
        DWORD wrote = 0;
        DWORD chunk = (DWORD) MIN(feed->input.len - at, (u64) MB(1));
        if (!WriteFile(feed->pipe, feed->input.data + at, chunk, &wrote, nullptr) || wrote == 0) {
            break; // o filho fechou a entrada, ou a escrita foi cancelada (process_close)
        }
        at += wrote;
    }
    CloseHandle(feed->pipe);
    return 0;
}

// Espera a thread da entrada; com `cancel`, interrompe antes a escrita que ela faz. O
// CancelSynchronousIo só cancela a escrita em andamento: entre duas, ele não faz nada, e a seguinte
// travaria no cano cheio de um filho que não lê. Então o pedido de parar vem antes (nenhuma escrita
// começa depois dele), e o cancelamento se repete até a thread acabar (a escrita que começou entre
// o pedido e o primeiro cancelamento cai no seguinte).
static void process_join_feeder(Process *process, bool cancel)
{
    if (process->feeder == nullptr) {
        return;
    }
    if (cancel) {
        (void) InterlockedExchange(&process->feed->stop, 1);
        while (WaitForSingleObject(process->feeder, 0) == WAIT_TIMEOUT) {
            (void) CancelSynchronousIo(process->feeder);
            (void) WaitForSingleObject(process->feeder, 10);
        }
    }
    (void) WaitForSingleObject(process->feeder, INFINITE);
    CloseHandle(process->feeder);
    process->feeder = nullptr;
}

u64 process_clock_us(void)
{
    LARGE_INTEGER now = {};
    LARGE_INTEGER rate = {};
    (void) QueryPerformanceCounter(&now);
    (void) QueryPerformanceFrequency(&rate);
    u64 ticks = (u64) now.QuadPart;
    u64 hz = rate.QuadPart > 0 ? (u64) rate.QuadPart : 1u;
    return ticks / hz * 1000000u + ticks % hz * 1000000u / hz;
}

// Acrescenta `arg` à linha de comando com as aspas que o CommandLineToArgvW desfaz (com `force`,
// sempre entre aspas: o que passa pelo cmd.exe).
static void process_quote(Arena *arena, Str8List *line, Str8 arg, bool force)
{
    bool plain = arg.len > 0 && !force;
    for (u64 i = 0; i < arg.len && plain; i++) {
        u8 c = arg.data[i];
        plain = c != ' ' && c != '\t' && c != '"' && c != '\n' && c != '\v';
    }
    if (plain) {
        str8_list_push(arena, line, arg);
        return;
    }
    u8 *out = PUSH_ARRAY(arena, u8, arg.len * 2u + 3u);
    u64 n = 0;
    out[n++] = '"';
    u64 slashes = 0;
    for (u64 i = 0; i < arg.len; i++) {
        u8 c = arg.data[i];
        if (c == '\\') {
            slashes++;
            continue;
        }
        if (c == '"') {
            for (u64 k = 0; k < slashes * 2u + 1u; k++) {
                out[n++] = '\\';
            }
        } else {
            for (u64 k = 0; k < slashes; k++) {
                out[n++] = '\\';
            }
        }
        slashes = 0;
        out[n++] = c;
    }
    for (u64 k = 0; k < slashes * 2u; k++) {
        out[n++] = '\\'; // as barras antes da aspa que fecha valem dobradas
    }
    out[n++] = '"';
    str8_list_push(arena, line, str8(out, n));
}

static bool process_is_script(Str8 path)
{
    if (path.len < 4) {
        return false;
    }
    Str8 tail = str8_skip(path, path.len - 4u);
    u8 low[4];
    for (u32 i = 0; i < 4; i++) {
        u8 c = tail.data[i];
        low[i] = c >= 'A' && c <= 'Z' ? (u8) (c + 32) : c;
    }
    return memcmp(low, ".cmd", 4) == 0 || memcmp(low, ".bat", 4) == 0;
}

// A linha de comando inteira, em UTF-16; um .cmd/.bat vai pelo cmd.exe. Lá, cada argumento vai
// entre aspas (o & | < > ^ dentro delas é texto); o que o cmd mudaria mesmo assim não passa: o % (a
// expansão de variável vale dentro das aspas), o ! (a expansão atrasada, se o sistema a liga;
// /v:off a desliga, e ele fica de fora por garantia), a aspa (fecharia as aspas) e a quebra de
// linha (termina o comando). Um argumento com um deles é recusado com o motivo, em vez de chegar
// mudado ou de virar outro comando (o texto livre vai pela entrada padrão).
static wchar_t *process_command_line(Arena *arena, const ProcessOptions *options, Str8 *error)
{
    bool script = process_is_script(options->argv[0]);
    Str8List line = {};
    for (u32 i = 0; i < options->argc; i++) {
        Str8 arg = options->argv[i];
        for (u64 k = 0; script && k < arg.len; k++) {
            u8 c = arg.data[k];
            if (c == '%' || c == '!' || c == '"' || c == '\n' || c == '\r' || c == '\0') {
                *error = str8_fmt(arena,
                                  "o argumento %u não passa pelo cmd.exe sem mudar (tem o "
                                  "caractere %s)",
                                  i,
                                  c == '\n' || c == '\r' ? "de quebra de linha"
                                  : c == '\0'            ? "nulo"
                                  : c == '%'             ? "%"
                                  : c == '!'             ? "!"
                                                         : "\"");
                return nullptr;
            }
        }
        process_quote(arena, &line, arg, script);
    }
    Str8 joined = str8_list_join(arena, &line, S8(" "));
    if (script) {
        // /s: o cmd tira só as aspas de fora e roda o resto como está; /d: sem o AutoRun.
        joined = str8_fmt(arena, "cmd.exe /d /v:off /s /c \"%.*s\"", (int) joined.len,
                          (const char *) joined.data);
    }
    return file_wide(arena, joined, error);
}

static Str8 process_win_error(Arena *arena, const char *what, DWORD code)
{
    return str8_fmt(arena, "%s (%s)", what,
                    code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND
                        ? "o executável não existe"
                    : code == ERROR_ACCESS_DENIED ? "sem permissão para executar"
                                                  : "o sistema recusou");
}

Process *process_start(Arena *arena, const ProcessOptions *options, Str8 *error)
{
    ASSERT(arena != nullptr && options != nullptr && error != nullptr);
    *error = (Str8) {};
    if (options->argc == 0 || options->argv[0].len == 0) {
        *error = S8("sem o executável");
        return nullptr;
    }
    wchar_t *command = process_command_line(arena, options, error);
    wchar_t *cwd = options->cwd.len > 0 ? file_wide(arena, options->cwd, error) : nullptr;
    if (command == nullptr || (options->cwd.len > 0 && cwd == nullptr)) {
        return nullptr;
    }
    SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
    HANDLE null =
        CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    &inherit, OPEN_EXISTING, 0, nullptr);
    HANDLE out_read = nullptr;
    HANDLE out_write = null;
    HANDLE in_read = null;
    HANDLE in_write = nullptr;
    bool pipes = true;
    if (!options->detach) {
        pipes = CreatePipe(&out_read, &out_write, &inherit, 0) &&
                SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
        if (pipes && options->input.len > 0) {
            pipes = CreatePipe(&in_read, &in_write, &inherit, 0) &&
                    SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
        }
    }
    if (null == INVALID_HANDLE_VALUE || !pipes) {
        *error = S8("o sistema não deu os canos do processo");
        return nullptr;
    }
    STARTUPINFOW startup = {
        .cb = sizeof(startup),
        .dwFlags = STARTF_USESTDHANDLES,
        .hStdInput = in_read,
        .hStdOutput = out_write,
        .hStdError = out_write,
    };
    PROCESS_INFORMATION info = {};
    DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED;
    if (options->detach) {
        flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_NEW_PROCESS_GROUP |
                CREATE_BREAKAWAY_FROM_JOB;
    }
    BOOL created = CreateProcessW(nullptr, command, nullptr, nullptr, TRUE, flags, nullptr, cwd,
                                  &startup, &info);
    if (!created && options->detach) {
        // Sem permissão de sair do job de quem chama: lança dentro dele.
        flags &= ~(DWORD) CREATE_BREAKAWAY_FROM_JOB;
        created = CreateProcessW(nullptr, command, nullptr, nullptr, TRUE, flags, nullptr, cwd,
                                 &startup, &info);
    }
    DWORD code = created ? 0 : GetLastError();
    // Os lados do filho não ficam com o pai.
    if (out_write != null) {
        CloseHandle(out_write);
    }
    if (in_read != null) {
        CloseHandle(in_read);
    }
    CloseHandle(null);
    if (!created) {
        if (out_read != nullptr) {
            CloseHandle(out_read);
        }
        if (in_write != nullptr) {
            CloseHandle(in_write);
        }
        *error = process_win_error(arena, "não foi possível rodar o programa", code);
        return nullptr;
    }
    if (options->detach) {
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        return nullptr;
    }
    // O job (a árvore morre com quem a criou) e a thread que escreve a entrada, com o filho ainda
    // suspenso: sem um deles, ele nunca roda (rodando sem o job, o Parar mataria só ele e deixaria
    // a árvore órfã; sem a thread, ele receberia a entrada vazia), e o erro volta a quem chamou.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    bool held =
        job != nullptr &&
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) &&
        AssignProcessToJobObject(job, info.hProcess);
    code = held ? 0 : GetLastError();
    Process *process = PUSH_STRUCT(arena, Process);
    *process =
        (Process) {.process = info.hProcess, .job = job, .out = out_read, .pid = info.dwProcessId};
    if (held && in_write != nullptr) {
        Process_Feed *feed = PUSH_STRUCT(arena, Process_Feed);
        *feed = (Process_Feed) {.pipe = in_write, .input = str8_copy(arena, options->input)};
        process->feed = feed;
        process->feeder = CreateThread(nullptr, 0, process_feed_thread, feed, 0, nullptr);
        code = process->feeder != nullptr ? 0 : GetLastError();
    }
    if (!held || (in_write != nullptr && process->feeder == nullptr)) {
        TerminateProcess(info.hProcess, 1);
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        if (job != nullptr) {
            CloseHandle(job);
        }
        CloseHandle(out_read);
        if (in_write != nullptr) {
            CloseHandle(in_write);
        }
        *error = process_win_error(arena,
                                   held ? "não foi possível escrever a entrada do programa"
                                        : "não foi possível prender o programa num job",
                                   code);
        return nullptr;
    }
    ResumeThread(info.hThread);
    CloseHandle(info.hThread);
    return process;
}

i64 process_read_timeout(Process *process, u8 *buffer, u64 capacity, i32 timeout_ms)
{
    if (process == nullptr || process->out == nullptr) {
        return 0;
    }
    DWORD want = (DWORD) MIN(capacity, (u64) MB(1));
    if (timeout_ms >= 0) {
        u64 deadline = process_clock_us() + (u64) timeout_ms * 1000u;
        DWORD nap = 1;
        for (;;) {
            DWORD available = 0;
            if (!PeekNamedPipe(process->out, nullptr, 0, nullptr, &available, nullptr)) {
                return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
            }
            if (available > 0) {
                want = MIN(want, available);
                break;
            }
            if (process_clock_us() >= deadline) {
                return PROCESS_READ_TIMEOUT;
            }
            Sleep(nap);
            nap = MIN(nap * 2u, 10u);
        }
    }
    DWORD got = 0;
    if (!ReadFile(process->out, buffer, want, &got, nullptr)) {
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
    }
    return (i64) got;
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
    process_join_feeder(process, true);
    if (WaitForSingleObject(process->process, INFINITE) != WAIT_OBJECT_0) {
        return false;
    }
    DWORD code = 0;
    if (exit_code != nullptr) {
        *exit_code = GetExitCodeProcess(process->process, &code) ? (i32) code : -1;
    }
    return true;
}

i64 process_pid(const Process *process) { return process != nullptr ? (i64) process->pid : 0; }

void process_close(Process *process)
{
    if (process == nullptr) {
        return;
    }
    process_join_feeder(process, true);
    if (process->out != nullptr) {
        CloseHandle(process->out);
        process->out = nullptr;
    }
    if (process->process != nullptr) {
        CloseHandle(process->process);
        process->process = nullptr;
    }
    if (process->job != nullptr) {
        CloseHandle(process->job); // com o processo já no fim, só o handle
        process->job = nullptr;
    }
}

i64 process_current_pid(void) { return (i64) GetCurrentProcessId(); }

Str8 process_program_dir(Arena *arena)
{
    wchar_t path[32768];
    DWORD len = GetModuleFileNameW(nullptr, path, ARRAY_COUNT(path));
    if (len == 0 || len >= ARRAY_COUNT(path)) {
        return (Str8) {};
    }
    while (len > 0 && path[len - 1] != L'\\' && path[len - 1] != L'/') {
        len--;
    }
    if (len <= 1) {
        return (Str8) {};
    }
    path[len - 1] = L'\0';
    int size = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
    char *utf8 = size > 1 ? PUSH_ARRAY_NO_ZERO(arena, char, (u64) size) : nullptr;
    if (utf8 == nullptr ||
        WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8, size, nullptr, nullptr) != size) {
        return (Str8) {};
    }
    return str8((const u8 *) utf8, (u64) size - 1u);
}

void process_lead_group(void) {}

bool process_kill_tree(i64 pid)
{
    if (pid <= 0 || pid > (i64) UINT32_MAX) {
        return false;
    }
    HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, (DWORD) pid);
    if (process == nullptr) {
        return false;
    }
    BOOL ok = TerminateProcess(process, 1);
    CloseHandle(process);
    return ok != 0;
}

bool process_alive(i64 pid)
{
    if (pid <= 0 || pid > (i64) UINT32_MAX) {
        return false;
    }
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, (DWORD) pid);
    if (process == nullptr) {
        return GetLastError() == ERROR_ACCESS_DENIED; // existe, mas não é nosso
    }
    bool alive = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return alive;
}
