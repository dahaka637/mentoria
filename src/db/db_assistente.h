// db_assistente.h — o assistente de IA integrado (o registro do agente, a conversa, os turnos e os
// eventos) (db_assistente.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_ASSISTENTE_H
#define DB_ASSISTENTE_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Assistente de IA ---------------------------------------------------------------------------
// brain/API/banco-de-dados.md, "O assistente de IA" (migração 35). O agente se registra com o
// software pela ferramenta (agente registrar): o tipo, o executável, a versão, os modelos e os
// esforços; o dono escolhe o padrão em Configurações. Cada pedido do chat é um turno de uma
// conversa (a sessão da CLI, retomada a cada pedido); quem roda o turno (mentoria-agente assistente
// rodar) grava os eventos (o texto, as ferramentas, os erros) e o fim. O app só lê e escreve aqui.

typedef enum Db_AgentKind : u8 {
    DB_AGENT_CLAUDE, // Claude Code
    DB_AGENT_CODEX,  // Codex
    DB_AGENT_GEMINI, // Gemini CLI
    DB_AGENT_KIND_COUNT,
} Db_AgentKind;

[[nodiscard]] Str8 db_agent_kind_name(Db_AgentKind kind);  // "claude", "codex", "gemini"
[[nodiscard]] Str8 db_agent_kind_label(Db_AgentKind kind); // "Claude Code", "Codex", "Gemini CLI"
[[nodiscard]] bool db_agent_kind_parse(Str8 name, Db_AgentKind *kind);

#define DB_AGENT_LIST_MAX   24u // modelos (e esforços) registrados
#define DB_AGENT_WINDOW_MAX 8u  // janelas de uso

typedef struct Db_AgentWindow {
    Str8 name;      // "Janela de 5 horas", "Semanal"
    f32 used;       // 0 a 100 (%)
    Str8 resets_at; // "AAAA-MM-DD HH:MM:SS" na hora local; vazio: não se sabe
    i32 minutes;    // o tamanho da janela; 0: não se sabe
} Db_AgentWindow;

// O perfil de permissões da CLI (migração 48): `restrito`, só o brain e o banco pelo MCP da
// ferramenta, sem terminal; `completo`, a CLI roda sem pedir aprovação.
typedef enum Db_AgentProfile : u8 {
    DB_AGENT_RESTRITO,
    DB_AGENT_COMPLETO,
    DB_AGENT_PROFILE_COUNT,
} Db_AgentProfile;
[[nodiscard]] Str8 db_agent_profile_name(Db_AgentProfile profile);
[[nodiscard]] bool db_agent_profile_parse(Str8 name, Db_AgentProfile *profile);
// Se a CLI `kind` tem o perfil restrito neste sistema: só as combinações com o teste de fronteira
// feito (o restrito tenta rodar um comando e escrever fora do brain, e não consegue). Sem ele,
// `reason` diz por quê. Um registro restrito numa combinação sem ele não roda (nunca vira
// completo).
[[nodiscard]] bool db_agent_restricted_available(Db_AgentKind kind, const char **reason);

typedef struct Db_Agent {
    bool present; // há agente registrado
    Db_AgentKind kind;
    Db_AgentProfile profile;
    Str8 command; // o caminho do executável
    Str8 version;
    Str8 models[DB_AGENT_LIST_MAX];
    u32 model_count;
    Str8 efforts[DB_AGENT_LIST_MAX];
    u32 effort_count;
    Str8 model;  // o padrão escolhido; vazio: o da CLI
    Str8 effort; // idem
    Str8 registered_at;
    Str8 tested_at; // vazio: nunca testado
    bool test_ok;
    Str8 test_message;
    Db_AgentWindow windows[DB_AGENT_WINDOW_MAX];
    u32 window_count;
    Str8 usage_at;   // quando o uso foi lido; vazio: nunca
    Str8 usage_note; // o que se sabe do uso quando não há janelas
} Db_Agent;

[[nodiscard]] bool db_agent_load(Db *db, Arena *arena, Db_Agent *out, Str8 *error);

typedef struct Db_AgentNew {
    Db_AgentKind kind;
    Str8 command; // o caminho absoluto do executável (1 a 1000 bytes)
    Str8 version; // até 100
    Str8 models;  // separados por vírgula (cada um até 100; até DB_AGENT_LIST_MAX)
    Str8 efforts; // idem (até 40)
    Str8 model;   // o padrão; vazio: o de antes, se o tipo é o mesmo e ele continua na lista
    Str8 effort;
    Db_AgentProfile profile;
} Db_AgentNew;

// Registra o agente (troca o de antes): o teste e o uso recomeçam. Recusa um campo fora dos limites
// ou com caractere de controle, um padrão fora da lista e o perfil restrito numa CLI sem ele.
[[nodiscard]] bool db_agent_register(Db *db, Arena *arena, const Db_AgentNew *agent, Str8 now,
                                     Str8 *error);
[[nodiscard]] bool db_agent_unregister(Db *db, Arena *arena, Str8 *error);
// O mesmo, só se o registro ainda é o que o dono viu (o tipo e o instante do registro): um agente
// que se registrou de novo depois disso não sai, e a recusa diz o motivo.
[[nodiscard]] bool db_agent_unregister_seen(Db *db, Arena *arena, Db_AgentKind kind,
                                            Str8 registered_at, Str8 *error);
// O registro que quem grava viu (o tipo e o instante do registro): as gravações abaixo que o
// recebem só valem se ele ainda é o registrado, conferido na transação. Um agente que se
// registrou de novo no meio (um teste longo, um seletor aberto) não herda o resultado nem a
// escolha feita sobre o anterior; a recusa diz o motivo. nullptr: o registro que houver.
typedef struct Db_AgentSeen {
    Db_AgentKind kind;
    Str8 registered_at;
} Db_AgentSeen;

// O modelo e o esforço padrão (vazios: o da CLI); fora das listas do registro, recusados.
[[nodiscard]] bool db_agent_set_defaults(Db *db, Arena *arena, const Db_AgentSeen *seen, Str8 model,
                                         Str8 effort, Str8 *error);
// O perfil de permissões (o agente registrado); sem registro, ou o restrito numa CLI sem ele
// (db_agent_restricted_available), recusa.
[[nodiscard]] bool db_agent_set_profile(Db *db, Arena *arena, const Db_AgentSeen *seen,
                                        Db_AgentProfile profile, Str8 *error);
[[nodiscard]] bool db_agent_set_test(Db *db, Arena *arena, const Db_AgentSeen *seen, bool ok,
                                     Str8 message, Str8 now, Str8 *error);
// Troca as janelas de uso (count 0: nenhuma, com `note` dizendo por quê).
[[nodiscard]] bool db_agent_set_usage(Db *db, Arena *arena, const Db_AgentSeen *seen,
                                      const Db_AgentWindow *windows, u32 count, Str8 note, Str8 now,
                                      Str8 *error);

typedef enum Db_TurnState : u8 {
    DB_TURN_FILA,
    DB_TURN_RODANDO,
    DB_TURN_CONCLUIDO,
    DB_TURN_ERRO,
    DB_TURN_CANCELADO,
    DB_TURN_STATE_COUNT,
} Db_TurnState;

typedef enum Db_EventKind : u8 {
    DB_EVENT_TEXTO,      // o que o agente disse (markdown)
    DB_EVENT_FERRAMENTA, // o que ele fez (um comando, um arquivo, uma busca), numa linha
    DB_EVENT_ERRO,
    DB_EVENT_AVISO,
    DB_EVENT_KIND_COUNT,
} Db_EventKind;

[[nodiscard]] Str8 db_turn_state_name(Db_TurnState state);
[[nodiscard]] Str8 db_event_kind_name(Db_EventKind kind);

typedef struct Db_AssistantEvent {
    i64 id;
    i64 turn;
    Db_EventKind kind;
    Str8 text;
} Db_AssistantEvent;

typedef struct Db_AssistantTurn {
    i64 id;
    Str8 origin; // "chat", "sugestao", "terminal"
    Str8 request;
    Db_TurnState state;
    i64 pid; // o processo que roda o turno; 0: nenhum
    Str8 answer;
    Str8 error;
    Str8 created_at;
    Str8 started_at;
    Str8 finished_at;
    u32 first_event; // os eventos dele em Db_AssistantView.events[first_event, + event_count)
    u32 event_count;
} Db_AssistantTurn;

typedef struct Db_AssistantView {
    i64 conversation; // 0: nenhuma ainda
    Db_AgentKind kind;
    Db_AssistantTurn *turns; // os últimos, do mais velho ao mais novo
    u32 turn_count;
    u32 turn_total; // na conversa
    Db_AssistantEvent *events;
    u32 event_count;
    i64 last_event; // o maior id de evento do banco (o app relê quando muda)
    i64 open_turn;  // o turno na fila ou rodando; 0: nenhum
} Db_AssistantView;

// A conversa atual com os `max_turns` últimos turnos e os eventos deles. Cada edital tem a sua
// (migração 44): a atual é a do turno aberto (ele fica à vista até o fim, mesmo que o cargo mude no
// meio); sem turno aberto, a mais nova do cargo em uso, ou, quando o cargo ainda não tem nenhuma,
// a mais nova de todas se ela é sem edital.
[[nodiscard]] bool db_assistant_load(Db *db, Arena *arena, u32 max_turns, Db_AssistantView *out,
                                     Str8 *error);
// Uma marca da conversa (muda com um evento novo, um turno novo ou o texto que continua no último
// evento do turno aberto) e o turno aberto (0: nenhum), baratos: o app confere a cada mudança do
// banco.
[[nodiscard]] bool db_assistant_peek(Db *db, Arena *arena, i64 *last_event, i64 *open_turn,
                                     Str8 *error);

// Um pedido novo na fila (`origin`: "chat", "sugestao" ou "terminal"; `context`: a linha do que o
// dono vê no app), na conversa do cargo em uso (uma nova se não há ou se o agente mudou de tipo; a
// sem edital que ele herdou passa a ser dele), com o modelo e o esforço padrão. Recusa sem agente
// registrado e com outro turno aberto.
[[nodiscard]] bool db_assistant_send(Db *db, Arena *arena, Str8 origin, Str8 request, Str8 context,
                                     Str8 now, i64 *turn, Str8 *error);
// Começa outra conversa no cargo em uso (a CLI começa uma sessão nova); recusa com um turno aberto.
[[nodiscard]] bool db_assistant_new_conversation(Db *db, Arena *arena, Str8 now, Str8 *error);

// O que quem roda um turno precisa.
typedef struct Db_AssistantRun {
    i64 turn;
    i64 conversation;
    Db_AgentKind kind;
    Str8 command;
    Str8 session; // vazio: a conversa ainda não tem sessão (a primeira mensagem)
    Str8 request;
    Str8 context;
    Str8 model;
    Str8 effort;
    Db_AgentProfile profile;
    Str8 registered_at; // o registro que atende (o uso lido no fim só vale para ele)
} Db_AssistantRun;

// Passa o turno da fila a rodando, com o processo `pid` (recusa um que não está na fila).
[[nodiscard]] bool db_assistant_claim(Db *db, Arena *arena, i64 turn, i64 pid, Str8 now,
                                      Db_AssistantRun *out, Str8 *error);
// Um evento do turno; com `append`, o texto continua o último evento do turno se ele é do mesmo
// tipo (o texto que chega aos pedaços). Um texto maior que o limite de um evento (100 mil
// caracteres) segue nos eventos seguintes, inteiro.
[[nodiscard]] bool db_assistant_event(Db *db, Arena *arena, i64 turn, Db_EventKind kind, Str8 text,
                                      bool append, Str8 now, Str8 *error);
[[nodiscard]] bool db_assistant_set_session(Db *db, Arena *arena, i64 conversation, Str8 session,
                                            Str8 now, Str8 *error);
// O turno que ficou na fila sem começar (o runner abriu e saiu antes de reivindicá-lo): vira erro
// com `reason`, só se ainda está na fila (um runner que o reivindicou no meio tempo segue).
[[nodiscard]] bool db_assistant_abandon(Db *db, Arena *arena, i64 turn, Str8 reason, Str8 now,
                                        Str8 *error);
// O fim de um turno na fila ou rodando (concluído com a resposta, erro com o motivo, cancelado); um
// turno que já terminou fica como está (o dono cancelou antes).
[[nodiscard]] bool db_assistant_finish(Db *db, Arena *arena, i64 turn, Db_TurnState state,
                                       Str8 answer, Str8 reason, Str8 now, Str8 *error);

#endif // DB_ASSISTENTE_H
