// base_process.h — processos filhos, para o assistente de IA (docs/arquitetura.md, "Assistente de
// IA"): a ferramenta dos agentes roda a CLI da IA lendo a saída dela, e o app lança a ferramenta
// sem esperar. POSIX em base_process_posix.c (incluído por base.c); Windows em
// base_process_win32.c, na unidade separada base_win32.c (<windows.h> não entra na principal).
#ifndef BASE_PROCESS_H
#define BASE_PROCESS_H

typedef struct Process Process;

typedef struct ProcessOptions {
    const Str8 *argv; // argv[0]: o executável (caminho; sem barra, procurado no PATH)
    u32 argc;
    Str8 cwd; // a pasta de trabalho; vazio: a de agora
    // A entrada padrão (copiada; fechada depois de escrita); vazio: nada (fechada já). Ela vai aos
    // poucos enquanto quem chamou lê a saída (process_read): um filho que escreve muito antes de
    // ler tudo não trava ninguém.
    Str8 input;
    // Lança sem esperar nem ler: o processo segue sozinho (outra sessão no POSIX, sem console no
    // Windows), com a entrada e as saídas descartadas. process_start devolve nullptr com error
    // vazio quando deu certo (não há o que ler nem esperar).
    bool detach;
} ProcessOptions;

// Começa o processo, com a saída padrão e a de erro juntas num cano (process_read). No Windows, um
// .cmd ou .bat roda pelo cmd.exe (cada argumento entre aspas; um com %, !, aspa, quebra de linha ou
// byte nulo é recusado, porque o cmd o mudaria: o texto livre vai por `input`), e o processo e os
// filhos dele ficam num job que morre junto com quem o criou. nullptr com o motivo em `error`
// quando o sistema recusou (o executável não existe, sem permissão).
[[nodiscard]] Process *process_start(Arena *arena, const ProcessOptions *options, Str8 *error);
// O que process_read_timeout devolve quando o prazo acabou sem nada para ler.
#define PROCESS_READ_TIMEOUT (-2)
// Lê da saída até `capacity` bytes, esperando no máximo `timeout_ms` (negativo: sem prazo) e
// escrevendo a entrada enquanto espera. > 0: os bytes lidos; 0: o fim da saída;
// PROCESS_READ_TIMEOUT; −1: erro.
[[nodiscard]] i64 process_read_timeout(Process *process, u8 *buffer, u64 capacity, i32 timeout_ms);
// O mesmo, sem prazo (bloqueia até haver algo).
[[nodiscard]] i64 process_read(Process *process, u8 *buffer, u64 capacity);
// Espera o fim; `exit_code` recebe o código (128 + o sinal, quando morto por um sinal no POSIX). A
// entrada que ainda não foi escrita é fechada antes (quem não leu a saída até o fim abriu mão
// dela).
[[nodiscard]] bool process_wait(Process *process, i32 *exit_code);
[[nodiscard]] i64 process_pid(const Process *process);
// Fecha o que sobrou (o cano, os handles); não mata.
void process_close(Process *process);

// O processo de agora (o runner grava o dele no turno).
[[nodiscard]] i64 process_current_pid(void);
// A pasta do executável do processo de agora (sem a barra do fim); vazio se o sistema não disse.
[[nodiscard]] Str8 process_program_dir(Arena *arena);
// Faz do processo de agora o líder de um grupo próprio (POSIX), para quem o matar levar junto os
// filhos; no Windows, nada (o job faz isso).
void process_lead_group(void);
// Mata o processo `pid` e os filhos dele: o grupo no POSIX (o processo chamou process_lead_group),
// o próprio processo no Windows (os filhos morrem com o job dele). false se ele já não existia.
bool process_kill_tree(i64 pid);
[[nodiscard]] bool process_alive(i64 pid);
// O relógio monotônico, em µs (só as diferenças valem): os prazos de quem lê um processo.
[[nodiscard]] u64 process_clock_us(void);

#endif // BASE_PROCESS_H
