// platform_agente.c — o main do mentoria-agente, a ferramenta de console dos agentes de IA sobre a
// libmentoria-dados (sem SDL, sem fontes, sem rede). Só liga o terminal à lógica (src/agente/): os
// argumentos, o stdin, o stdout, o stderr, o relógio local e a pasta de dados do usuário. As
// operações, o JSON e os códigos de saída estão em src/agente/ e em brain/API/.
//
// Uso:
//   mentoria-agente --versao                 a versão do programa e a de ABI da biblioteca de dados
//   mentoria-agente ajuda [operação]         o guia e a ajuda de cada operação
//   mentoria-agente operacoes                todas as operações, com os parâmetros em JSON Schema
//   mentoria-agente <operação> [opções]      uma operação (brain/API/operacoes.md)
//
// Saída: JSON no stdout (o envelope de brain/API/ferramenta.md); o stderr leva só mensagens para
// gente. Código: 0 ok, 1 dado inválido, 2 uso errado, 3 banco ocupado, 4 conflito de revisão, 5 não
// encontrado, 6 erro do banco. Uma biblioteca que falta, ou sem uma função que a ferramenta usa, o
// carregador do sistema recusa antes do main (no Linux, 127; mentoria_bibliotecas.h). No Windows é
// um programa de console: no console, o texto sai em UTF-8, com a página de código do console
// trocada enquanto ele roda; num pipe ou arquivo, o JSON sai em ASCII, com os acentos em \uXXXX
// (ag_json_ascii), o mesmo JSON que qualquer leitor decodifica certo.
//
// Sem --banco, abre o banco do dono na pasta de dados do usuário ($XDG_DATA_HOME/concurseiro/ ou
// ~/.local/share/concurseiro/ no Linux; %APPDATA%\concurseiro\ no Windows). Testes e ensaios
// passam sempre --banco com um arquivo temporário.

#include "base/base.h"
#include "targets/mentoria_bibliotecas.h"
#include "agente/agente.c"

#ifdef _WIN32
#    include "platform/platform_win32.h"
#endif

#include <stdio.h>
#include <stdlib.h>

#define AGENTE_NAME "mentoria-agente"

typedef struct Agente_Terminal {
    bool write_failed;
    // No Windows com o stdout num pipe ou arquivo: o JSON sai só em ASCII (ag_json_ascii), porque
    // quem lê (o Windows PowerShell 5.1, um script) o decodificaria na página de código do console.
    bool ascii;
    Ag_AsciiCarry carry;
} Agente_Terminal;

static void agente_write(Agente_Terminal *t, Str8 text)
{
    if (text.len > 0 && fwrite(text.data, 1, text.len, stdout) != text.len) {
        t->write_failed = true;
    }
    if (fflush(stdout) != 0 || ferror(stdout) != 0) {
        t->write_failed = true;
    }
}

static void agente_out(void *user, Str8 text)
{
    Agente_Terminal *t = user;
    if (!t->ascii) {
        agente_write(t, text);
        return;
    }
    TempArena tmp = scratch_begin(nullptr, 0);
    agente_write(t, ag_json_ascii(tmp.arena, text, &t->carry));
    scratch_end(tmp);
}

static void agente_err(void *user, Str8 text)
{
    (void) user;
    if (text.len > 0) {
        (void) fwrite(text.data, 1, text.len, stderr);
    }
}

// Todo o stdin, até o teto de um arquivo de importação (um byte a mais revela o que passou).
static bool agente_read_all(void *user, Arena *arena, Str8 *text, Str8 *error)
{
    (void) user;
    u64 cap = KB(64);
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, cap);
    u64 len = 0;
    while (true) {
        if (len == cap) {
            if (cap > DB_IMPORT_MAX_BYTES) {
                *error =
                    S8("a entrada passa do tamanho máximo de um arquivo de importação (8 MiB)");
                return false;
            }
            u8 *bigger = PUSH_ARRAY_NO_ZERO(arena, u8, cap * 2);
            memcpy(bigger, data, len);
            data = bigger;
            cap *= 2;
        }
        u64 n = fread(data + len, 1, cap - len, stdin);
        len += n;
        if (n == 0) {
            break;
        }
    }
    if (ferror(stdin) != 0) {
        *error = S8("não consegui ler a entrada padrão");
        return false;
    }
    if (len > DB_IMPORT_MAX_BYTES) {
        *error = S8("a entrada passa do tamanho máximo de um arquivo de importação (8 MiB)");
        return false;
    }
    *text = str8(data, len);
    return true;
}

// Uma linha do stdin (sem o \n e o \r), de até `max` bytes; o resto de uma maior é consumido sem
// ser guardado (a memória não cresce com ela). false no fim da entrada.
static bool agente_read_line(void *user, Arena *arena, u64 max, Str8 *line, bool *too_long)
{
    (void) user;
    *too_long = false;
    u64 total = 0;
    // Caractere a caractere: um byte nulo no meio da linha não pode esconder o \n que vem depois
    // (fgets + strlen juntaria esta linha com a seguinte).
    Str8List parts = {};
    char chunk[4096];
    u64 n = 0;
    bool any = false;
    int c = 0;
    while ((c = getc(stdin)) != EOF) {
        any = true;
        if (c == '\n') {
            break;
        }
        if (total++ >= max) {
            *too_long = true; // até o fim da linha, sem guardar
            continue;
        }
        chunk[n++] = (char) c;
        if (n == sizeof chunk) {
            str8_list_push(arena, &parts, str8_copy(arena, str8((const u8 *) chunk, n)));
            n = 0;
        }
    }
    str8_list_push(arena, &parts, str8_copy(arena, str8((const u8 *) chunk, n)));
    *line = *too_long ? (Str8) {} : str8_list_join(arena, &parts, (Str8) {});
    while (line->len > 0 && line->data[line->len - 1] == '\r') {
        line->len--;
    }
    return any;
}

static Str8 agente_now(void *user, Arena *arena)
{
    (void) user;
    return ag_system_now(arena);
}

// O banco do dono: a pasta de dados do usuário (a mesma do app).
static Str8 agente_default_db(void *user, Arena *arena)
{
    (void) user;
#ifdef _WIN32
    const char *appdata = getenv("APPDATA");
    return appdata != nullptr && appdata[0] != '\0'
               ? str8_fmt(arena, "%s\\concurseiro\\concurseiro.db", appdata)
               : (Str8) {};
#else
    const char *data = getenv("XDG_DATA_HOME");
    if (data != nullptr && data[0] == '/') {
        return str8_fmt(arena, "%s/concurseiro/concurseiro.db", data);
    }
    const char *home = getenv("HOME");
    return home != nullptr && home[0] == '/'
               ? str8_fmt(arena, "%s/.local/share/concurseiro/concurseiro.db", home)
               : (Str8) {};
#endif
}

int main(int argc, char *argv[])
{
#ifdef _WIN32
    platform_win32_startup(true);
#endif
    char message[512];
    if (!mentoria_dados_abi_check(message, sizeof message)) {
        fprintf(stderr, AGENTE_NAME ": %s\n", message);
        return 1;
    }
    if (argc == 2 && strcmp(argv[1], "--versao") == 0) {
        printf(AGENTE_NAME " %s (MentorIA; %s com ABI %s)\n", MENTORIA_VERSAO,
               MENTORIA_DADOS_ARQUIVO, mentoria_dados_abi());
        if (fflush(stdout) != 0 || ferror(stdout) != 0) {
            fputs(AGENTE_NAME ": falha ao escrever a saída\n", stderr);
            return 1;
        }
        return 0;
    }
    Arena *arena = arena_create(MB(1));
    Agente_Terminal terminal = {};
#ifdef _WIN32
    terminal.ascii = !platform_win32_stdout_console();
#endif
    Ag_Io io = {
        .user = &terminal,
        .read_all = agente_read_all,
        .read_line = agente_read_line,
        .write_out = agente_out,
        .write_err = agente_err,
        .now = agente_now,
        .default_db = agente_default_db,
    };
    int code = agente_run(arena, &io, argc, argv);
    if (terminal.carry.len > 0) {
        agente_write(&terminal, S8("\\ufffd")); // um caractere cortado no fim da saída
    }
    arena_destroy(arena);
    if (terminal.write_failed) {
        fputs(AGENTE_NAME ": falha ao escrever a saída\n", stderr);
        return 1;
    }
    return code;
}
