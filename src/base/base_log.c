// base_log.c — implementação de log, erros fatais e falhas de ASSERT (ver base_log.h).

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

static LogLevel log_min_level = BUILD_DEBUG ? LOG_LEVEL_DEBUG : LOG_LEVEL_INFO;
static LogSink *log_sink = nullptr;
static void *log_sink_user = nullptr;
static FatalHook *fatal_hook = nullptr;
static atomic_flag fatal_in_progress = ATOMIC_FLAG_INIT;

static const char *log_level_label(LogLevel level)
{
    switch (level) {
    case LOG_LEVEL_DEBUG:
        return "depuração";
    case LOG_LEVEL_INFO:
        return "info";
    case LOG_LEVEL_WARN:
        return "aviso";
    case LOG_LEVEL_ERROR:
        return "erro";
    }
    return "?";
}

void log_set_min_level(LogLevel level) { log_min_level = level; }

void log_set_sink(LogSink *sink, void *user)
{
    log_sink = sink;
    log_sink_user = user;
}

// Monta "[rótulo] texto\n" em `line` (LOG_LINE_MAX bytes, na pilha: sem alocação, que o erro pode
// ser falta de memória) e devolve o tamanho. Um texto que não cabe é cortado numa fronteira de
// UTF-8 e termina em "…".
BASE_PRINTF_FORMAT(3, 0)
static u64 log_format(char *line, const char *label, const char *fmt, va_list args)
{
    static const char ellipsis[] = "…";
    int prefix = snprintf(line, LOG_LINE_MAX, "[%s] ", label);
    u64 len = prefix > 0 ? MIN((u64) prefix, (u64) LOG_LINE_MAX - 1u) : 0;
    // Sobra para o '\n' (o vsnprintf escreve o '\0' no lugar dele).
    u64 room = LOG_LINE_MAX - len;
    int body = vsnprintf(line + len, room, fmt, args);
    if (body < 0) {
        body = 0;
    }
    if ((u64) body < room) {
        len += (u64) body;
    } else {
        u64 end = LOG_LINE_MAX - 1u - (sizeof ellipsis - 1u);
        while (end > len && ((u8) line[end] & 0xC0u) == 0x80u) {
            end--; // não corta um caractere ao meio
        }
        memcpy(line + end, ellipsis, sizeof ellipsis - 1u);
        len = end + sizeof ellipsis - 1u;
    }
    line[len++] = '\n';
    return len;
}

static void log_emit(LogLevel level, const char *line, u64 len)
{
    (void) fwrite(line, 1, len, stderr); // uma chamada: o stdio trava o stderr durante ela
    (void) fflush(stderr);
    LogSink *sink = log_sink;
    if (sink != nullptr) {
        sink(log_sink_user, level, line, len);
    }
}

void log_message(LogLevel level, const char *fmt, ...)
{
    if (level < log_min_level) {
        return;
    }
    char line[LOG_LINE_MAX];
    va_list args;
    va_start(args, fmt);
    u64 len = log_format(line, log_level_label(level), fmt, args);
    va_end(args);
    log_emit(level, line, len);
}

void base_set_fatal_hook(FatalHook *hook) { fatal_hook = hook; }

[[noreturn]] static void base_die(const char *message)
{
    char line[LOG_LINE_MAX];
    u64 len = (u64) snprintf(line, sizeof line, "[fatal] %s\n", message);
    log_emit(LOG_LEVEL_ERROR, line, MIN(len, (u64) sizeof line - 1u));
    // Uma vez só: evita a recursão caso o próprio gancho falhe num ASSERT, e uma segunda thread
    // em erro fatal ao mesmo tempo não abre outra caixa.
    if (fatal_hook != nullptr && !atomic_flag_test_and_set(&fatal_in_progress)) {
        fatal_hook(message);
    }
    abort();
}

void base_fatal(const char *fmt, ...)
{
    // Sem alocação: o erro pode ser justamente falta de memória.
    // Até 1023 bytes, cortados sem partir um caractere (a caixa de erro do sistema mostra o texto):
    // os 4 de folga deixam o corte ver o caractere que passaria do limite.
    char message[1024 + 4];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);
    Str8 text = str8((const u8 *) message, n < 0 ? 0u : MIN((u64) n, sizeof(message) - 1u));
    message[str8_clip(text, 1023u).len] = '\0';
    base_die(message);
}

void base_assert_failed(const char *expression, const char *file, int line, const char *function)
{
    char message[1024];
    snprintf(message, sizeof(message), "ASSERT falhou: %s\n  em %s:%d (%s)", expression, file, line,
             function);
    base_die(message);
}
