// db_pedido.h — os pedidos de análise de um edital e o progresso do edital (marcar, abrir)
// (db_pedido.c, db_cargo.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_PEDIDO_H
#define DB_PEDIDO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Pedidos ------------------------------------------------------------------------------------
// brain/API/banco-de-dados.md, "Os pedidos". O dono pede ao agente (Configurações › Adicionar
// edital) a análise de um edital publicado (o PDF dele) ou um plano pré-edital (o objetivo e a
// previsão da prova, com o PDF de um edital anterior opcional); quem cria o pedido copia o PDF para
// <pasta do banco>/arquivos/editais/<sha256>.pdf (cópia atômica) e passa os metadados prontos.
// Estados: recebido → em_andamento → concluido | erro; o agente avança (em_andamento de novo dá
// notícia do andamento ou tenta de novo depois de um erro), o dono cancela (de recebido,
// em_andamento ou erro). O app só mostra o que está no banco. Cada mudança entra no diário (domínio
// pedido, chave = o id).

typedef enum Db_RequestState : u8 {
    DB_REQUEST_RECEBIDO,
    DB_REQUEST_EM_ANDAMENTO,
    DB_REQUEST_CONCLUIDO,
    DB_REQUEST_ERRO,
    DB_REQUEST_CANCELADO,
    DB_REQUEST_STATE_COUNT,
} Db_RequestState;

// O nome no banco ("recebido", "em_andamento"...).
[[nodiscard]] Str8 db_request_state_name(Db_RequestState state);

typedef enum Db_RequestKind : u8 {
    DB_REQUEST_ANALISE_EDITAL, // "analise_edital": o edital publicado, sempre com o PDF
    DB_REQUEST_PRE_EDITAL,     // "plano_pre_edital": o plano amplo; o PDF (anterior) é opcional
    DB_REQUEST_KIND_COUNT,
} Db_RequestKind;

// O nome no banco ("analise_edital", "plano_pre_edital").
[[nodiscard]] Str8 db_request_kind_name(Db_RequestKind kind);

typedef struct Db_RequestNew {
    Db_RequestKind kind;
    // O PDF (os três juntos; os três vazios = sem PDF, só no pré-edital):
    Str8 file;          // "arquivos/editais/<sha256>.pdf", relativo à pasta do banco (já copiado)
    Str8 sha256;        // o resumo do PDF: 64 dígitos hexadecimais minúsculos (sha256_hex)
    Str8 original_name; // o nome do arquivo que o dono escolheu (até 255 bytes)
    Str8 params;        // os parâmetros do popup: um objeto JSON (gravado compacto)
} Db_RequestNew;

typedef struct Db_Request {
    i64 id;
    Db_RequestState state;
    Str8 kind; // "analise_edital" ou "plano_pre_edital"
    Str8 file; // o PDF; os três vazios: sem PDF (um pré-edital sem o edital anterior)
    Str8 sha256;
    Str8 original_name;
    Str8 params;
    Str8 message;    // o que o agente disse (o motivo de um erro, o andamento); vazio: nada
    Str8 cargo;      // o cargo que a análise importou (só num concluído): a proveniência
    Str8 created_at; // "AAAA-MM-DD HH:MM:SS"
    Str8 updated_at;
    // Os parâmetros do pedido já em campos (lidos do JSON no SQL; ausente: vazio, 0 e -1).
    Str8 want_cargo;     // o cargo que o dono pediu (pós-edital)
    Str8 goal;           // o objetivo da preparação (pré-edital)
    Str8 exam_month;     // a previsão da prova, "AAAA-MM" (pré-edital); vazio: sem previsão
    Str8 start;          // o início do plano, "AAAA-MM-DD"
    u32 days;            // os dias de estudo em bits: seg = 1, ter = 2, ... dom = 64
    i32 weekday_minutes; // minutos por dia útil; -1: tempo AUTO (ou não informado)
    i32 weekend_minutes; // minutos por dia de fim de semana; -1: idem
    Str8 routine;        // a rotina escrita pelo dono
} Db_Request;

// Cria um pedido "recebido" em `now` e devolve o id (`id` pode ser nullptr). Recusa: a análise de
// edital sem PDF, o resumo fora do formato, `file` diferente de "arquivos/editais/<sha256>.pdf",
// o nome vazio ou com caractere de controle, parâmetros que não são um objeto JSON e o arquivo que
// já tem um pedido aberto (recebido ou em_andamento).
[[nodiscard]] bool db_request_create(Db *db, Arena *arena, const Db_RequestNew *request, Str8 now,
                                     i64 *id, Str8 *error);

// Todos os pedidos, do mais novo ao mais velho.
[[nodiscard]] bool db_load_requests(Db *db, Arena *arena, Db_Request **out, u32 *count,
                                    Str8 *error);

// Passa o pedido `id` a `state` em `now`, pelo ator da conexão (db_set_actor), com `message`
// (vazio: fica a que estava, menos ao tentar de novo um erro, que tira o motivo dele; obrigatória
// num erro) e, num concluído, o `cargo` importado (precisa existir). Passagem que o ator não pode
// fazer, pedido que não existe, `now` antes da última mudança ou tentar de novo um erro cujo
// arquivo já tem outro pedido aberto (o dono reenviou o PDF): erro.
[[nodiscard]] bool db_request_update(Db *db, Arena *arena, i64 id, Db_RequestState state,
                                     Str8 message, Str8 cargo, Str8 now, Str8 *error);

// Carrega o cargo ativo com toda a árvore e as marcações, tudo em `arena`. Devolve false com
// `error` vazio quando não há cargo ativo, e false com `error` preenchido em falha.
[[nodiscard]] bool db_load_cargo(Db *db, Arena *arena, Db_Cargo *out, Str8 *error);

// Marca (ou desmarca) os itens marcáveis `item_keys[0..count)` do cargo ativo numa transação:
// ou todos mudam, ou nenhum. Ao marcar, a volta em andamento de cada um (ou a 1ª, sem nenhuma)
// fica completa, com a data `date` ("AAAA-MM-DD") nas partes que faltavam; ao desmarcar, sai todo o
// estudo do tópico, e `date` é ignorada. Chave que não é de item marcável do cargo ativo é
// recusada com erro. Quem chama relê a árvore. A marca é do agente (migração 64): as do plano
// nesses itens passam a ser dele; desmarcar guarda a desmarcação, e o plano não os marca de novo
// pelos blocos concluídos até ela.
[[nodiscard]] bool db_set_done(Db *db, Arena *arena, const Str8 *item_keys, u32 count, bool done,
                               Str8 date, Str8 *error);

// O estudo em voltas e partes (migrações 55 e 64) que o agente marca no tópico `item_key` do cargo
// ativo. Ao marcar, com a data `date` ("AAAA-MM-DD"): a volta `volta` (0: a em andamento, ou a 1ª
// sem nenhuma) inteira (`part` 0: as partes que faltam dela) ou a parte `part` de `parts` (de 2 a
// DB_MAX_PARTS; uma volta refeita em outro número de partes leva as já marcadas para o total novo,
// e as que passam dele saem). Com `done` false, desmarca a volta `volta` (0: todas; com `part`, a
// mais recente que tem a parte) e a parte `part` dela (0: a volta inteira); `parts` e `date` são
// ignorados. Chave que não é de item marcável do cargo ativo é recusada com erro. Como em
// db_set_done, o tópico passa a ser do agente.
[[nodiscard]] bool db_set_topic_study(Db *db, Arena *arena, Str8 item_key, i32 volta, i32 part,
                                      i32 parts, bool done, Str8 date, Str8 *error);

// Lembra se um item com filhos do cargo ativo fica aberto ou fechado na tela da matéria. Como as
// marcações, o estado é preso à chave e sobrevive à reimportação. Chave que não é de item com
// filhos do cargo ativo é recusada com erro.
[[nodiscard]] bool db_set_open(Db *db, Arena *arena, Str8 item_key, bool open, Str8 *error);

#endif // DB_PEDIDO_H
