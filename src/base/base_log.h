// base_log.h — mensagens de log e erros fatais.
//
// Cada mensagem vira uma linha ("[nível] texto\n", até LOG_LINE_MAX bytes; a mais longa é cortada
// com "…") escrita de uma vez em stderr e no destino extra, se houver: linhas de threads diferentes
// não se misturam. O destino extra é da plataforma: o app com janela grava o log num arquivo, com
// rotação (docs/arquitetura.md, "Diagnóstico"), porque aberto pelo menu do sistema ele não tem
// terminal.

#ifndef BASE_LOG_H
#define BASE_LOG_H

typedef enum : u8 {
    LOG_LEVEL_DEBUG,
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARN,
    LOG_LEVEL_ERROR,
} LogLevel;

#define LOG_LINE_MAX 2048u // bytes de uma linha, com o nível e o '\n'

// Mensagens abaixo do nível mínimo são descartadas (padrão: INFO; DEBUG em BUILD_DEBUG).
void log_set_min_level(LogLevel level);

BASE_PRINTF_FORMAT(2, 3) void log_message(LogLevel level, const char *fmt, ...);

// O destino extra: recebe cada linha já formatada (`len` bytes, terminada em '\n', sem '\0'), da
// thread que registrou a mensagem (qualquer uma; quem implementa trava o que precisar e não chama
// o log de dentro). As mensagens fatais também passam por ele, antes do gancho fatal. Registre
// antes de criar as threads; nullptr desliga.
typedef void LogSink(void *user, LogLevel level, const char *line, u64 len);
void log_set_sink(LogSink *sink, void *user);

#define LOG_DEBUG(...) log_message(LOG_LEVEL_DEBUG, __VA_ARGS__)
#define LOG_INFO(...)  log_message(LOG_LEVEL_INFO, __VA_ARGS__)
#define LOG_WARN(...)  log_message(LOG_LEVEL_WARN, __VA_ARGS__)
#define LOG_ERROR(...) log_message(LOG_LEVEL_ERROR, __VA_ARGS__)

// Gancho chamado com a mensagem antes de um encerramento fatal (ex.: a plataforma mostra
// uma caixa de diálogo, já que no Windows não há terminal visível).
typedef void FatalHook(const char *message);
void base_set_fatal_hook(FatalHook *hook);

// Erro do qual o programa não tem como se recuperar (ex.: falta de memória).
// Registra, chama o gancho e encerra o processo com abort().
[[noreturn]] BASE_PRINTF_FORMAT(1, 2) void base_fatal(const char *fmt, ...);

#endif // BASE_LOG_H
