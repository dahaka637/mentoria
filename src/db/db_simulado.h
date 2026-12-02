// db_simulado.h — os simulados (a lista, a sessão, a entrega, o resultado) (db_simulado.c). Parte
// de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_SIMULADO_H
#define DB_SIMULADO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Simulados ----
// Um simulado é uma prova com tempo: as questões por matéria e o valor de cada questão vêm do
// edital (item.questoes e item.valor_centesimos da matéria), a nota mínima do cargo
// (cargo.nota_minima_centesimos). Uma sessão (db_simulado_start) guarda as respostas e as marcações
// "voltar aqui" sem corrigir nada; a entrega (db_simulado_deliver, a pedido ou pelo tempo) congela
// as respostas, grava as tentativas e calcula a nota (acertos × valor da matéria, sem penalidade;
// DB_SIMULADO_CALC_VERSION, guardada na sessão para que uma regra futura não reescreva a
// história). Só depois disso a correção abre.

typedef struct Db_SimuladoSummary {
    Str8 key;
    Str8 title;
    Str8 planned_on; // vazio = sem data
    i32 duration_minutes;
    u32 question_count;
    i32 max_cents;       // a nota máxima (soma dos valores)
    i32 min_cents;       // a nota mínima do cargo; -1 = sem
    bool complete;       // cobre todas as questões do edital (a prova inteira)
    i64 open_session;    // sessão aberta; 0 = nenhuma
    u32 delivered_count; // sessões entregues
} Db_SimuladoSummary;

typedef struct Db_SimuladoRun {
    i64 session;
    Str8 simulado;
    Str8 title;
    Str8 started_at;
    Str8 delivered_at;
    Str8 delivered_by; // "entrega" ou "tempo"
    i32 score_cents;
    i32 max_cents;
    i32 min_cents; // -1 = sem
    bool approved; // nota >= mínimo (false sem mínimo, e enquanto a nota é parcial)
    // As discursivas longas que esperam a correção (migração 43): a nota (score_cents, já com os
    // pontos das corrigidas) é parcial enquanto houver alguma.
    u32 essays_waiting;
    u32 correct;
    u32 wrong;
    u32 blank;
    u32 total;
    i64 seconds;
} Db_SimuladoRun;

typedef struct Db_SimuladoList {
    Db_SimuladoSummary *upcoming; // os que ainda não têm sessão entregue, o próximo primeiro
    u32 upcoming_count;           // (por data prevista, depois pela chave)
    Db_SimuladoRun *history;      // as sessões entregues, da mais recente
    u32 history_count;
} Db_SimuladoList;

// A aba Simulados (cargo ativo). Sem cargo ativo: false com `error` vazio.
[[nodiscard]] bool db_load_simulados(Db *db, Arena *arena, Db_SimuladoList *out, Str8 *error);

typedef struct Db_SimuladoItem {
    u32 ordinal;
    Db_Question question; // sem gabarito nem explicações enquanto a sessão está aberta
    i32 value_cents;      // o valor da questão (o da matéria)
    Str8 answer;          // o que está marcado; vazio = em branco
    bool flagged;         // marcada para voltar
    Str8 perceived;       // a dificuldade que o dono sentiu ("facil", "media", "dificil"; vazia)
    i32 seconds;          // tempo gasto nela até agora
    bool correct;         // só na correção
} Db_SimuladoItem;

// Uma discursiva da prova (migrações 42 e 43), depois das objetivas, com o valor dela. Na sessão
// aberta, o rascunho (nada é conferido nem corrigido antes da entrega); na entregue, a resposta
// presa à sessão e os pontos.
typedef struct Db_SimuladoEssay {
    u32 ordinal; // o número dela na prova (as objetivas vêm antes)
    Str8 key;
    Db_DiscursiveKind kind;
    Str8 title;
    i32 value_cents;
    i32 lines_min, lines_max, minutes;
    // A sessão aberta: o rascunho (o texto vazio = nenhum) e as linhas da folha dele.
    Str8 text;
    u32 lines;
    u8 *style; // a formatação (nullptr = o texto simples)
    u8 first_paragraph;
    i32 seconds;
    // A sessão entregue: a resposta (0 = em branco, vale zero), o estado dela (NONE em branco;
    // CHECKED a curta; PENDING a longa esperando a correção; CORRECTED), o veredito e os pontos
    // (centésimos; -1 = esperando a correção).
    i64 answer;
    Db_DiscursiveState state;
    Db_Verdict verdict;
    i32 points;
} Db_SimuladoEssay;

typedef struct Db_SimuladoSession {
    i64 id;
    Str8 simulado;
    Str8 title;
    Str8 started_at;
    Str8 deadline; // quando acaba o tempo (avança o tempo de cada pausa, ao continuar)
    i32 duration_minutes;
    bool open;
    Str8 paused_at; // a sessão aberta pausada desde então; vazio = correndo (migração 16)
    Str8 delivered_at;
    Str8 delivered_by;
    Db_SimuladoItem *items; // na ordem da prova
    u32 item_count;
    Db_SimuladoEssay *essays; // as discursivas, depois das objetivas (migração 43)
    u32 essay_count;
} Db_SimuladoSession;

// Inicia uma sessão do simulado `key` em `now`, ou retoma a aberta (as respostas voltam). Simulado
// sem questões, excluído ou de outro cargo: erro. Simulado já entregue (e não resetado,
// db_simulado_discard): erro, o resultado entregue é o que vale. `out` recebe a sessão com as
// questões sem correção.
[[nodiscard]] bool db_simulado_start(Db *db, Arena *arena, Str8 key, Str8 now,
                                     Db_SimuladoSession *out, Str8 *error);

// Lê a sessão `id` aberta (retomar depois de fechar o app). Sessão entregue: erro ("use
// db_load_simulado_review").
[[nodiscard]] bool db_load_simulado_session(Db *db, Arena *arena, i64 id, Db_SimuladoSession *out,
                                            Str8 *error);

// Grava a resposta (ou a marcação) de uma questão da sessão aberta: `answer` vazia deixa em
// branco ou limpa; `perceived` é a dificuldade sentida ("facil", "media", "dificil"; vazia =
// nenhuma), que a entrega copia para a tentativa; `seconds` é o tempo total gasto na questão até
// agora (0 a DB_ATTEMPT_MAX_SECONDS). Depois do tempo (`now` > limite) a gravação é recusada:
// entregue.
[[nodiscard]] bool db_simulado_answer(Db *db, Arena *arena, i64 session, Str8 question, Str8 answer,
                                      bool flagged, Str8 perceived, i32 seconds, Str8 now,
                                      Str8 *error);

// Entrega a sessão: `by_time` true só vale com `now` >= limite ("tempo"); false é a entrega
// pedida ("entrega"). Grava as tentativas, calcula a nota e congela a sessão. Já entregue: erro.
// `out` (pode ser nullptr) recebe o resultado.
[[nodiscard]] bool db_simulado_deliver(Db *db, Arena *arena, i64 session, bool by_time, Str8 now,
                                       Db_SimuladoRun *out, Str8 *error);

// Grava o rascunho da discursiva `discursiva` na sessão aberta `session` (migração 43): o texto
// como está (vazio limpa), a formatação (`style`, um byte por byte; nullptr = o texto simples), as
// linhas da folha (o byte em que cada uma começa; a curta, só o 0) e o tempo gasto nela. Nada é
// conferido: a entrega faz dele a resposta. Sessão entregue, depois do tempo, ou discursiva que
// não é do simulado: erro.
[[nodiscard]] bool db_simulado_save_draft(Db *db, Arena *arena, i64 session, Str8 discursiva,
                                          Str8 text, const u8 *style, u8 first_paragraph,
                                          const u32 *lines, u32 line_count, i32 seconds, Str8 now,
                                          Str8 *error);

// A meta do dono nos simulados do cargo em uso (v_meta_simulado), em centésimos de uma prova de 0
// a 10 (950 = 9,50: 95% da nota máxima de cada simulado; a padrão, sem preferência gravada), e a
// nota mínima do edital na mesma escala (-1 = o edital não diz). Sem cargo em uso: erro.
typedef struct Db_SimuladoGoal {
    i32 goal_cents;
    bool is_default; // nenhuma preferência gravada: a padrão
    i32 min_cents;
} Db_SimuladoGoal;
[[nodiscard]] bool db_load_simulado_goal(Db *db, Arena *arena, Db_SimuladoGoal *out, Str8 *error);

// Grava a meta do cargo em uso, a escolha do dono (a camada dele de meta.simulado.centesimos na
// personalização, que vence a do agente): `goal_cents` de 1 a 1000 (centésimos de 0 a 10); 0 tira a
// escolha (vale a do agente, ou a padrão). Entra no diário como
// configuracao/meta.simulado.centesimos/personalizou.
[[nodiscard]] bool db_set_simulado_goal(Db *db, Arena *arena, i32 goal_cents, Str8 *error);

// Entrega pelo tempo as sessões abertas do cargo em uso cujo limite já passou em `now` (o app
// estava fechado quando o tempo acabou; uma pausada não vence), cada uma na sua transação, como
// entregue no próprio limite (o dia e o tempo de prova são os da prova, não os da abertura). Grava
// como o ator "app" (o diário). Para chamar ao anexar o banco e ao trocar o edital em estudo.
// `delivered` (pode ser nullptr) recebe quantas foram entregues; numa falha, as anteriores ficam.
[[nodiscard]] bool db_simulado_deliver_overdue(Db *db, Arena *arena, Str8 now, u32 *delivered,
                                               Str8 *error);

// Reseta um simulado entregue: descarta a sessão `session` (descartada_em = `now`), que sai da
// lista, das notas e da Evolução (as visões ignoram as descartadas); sem outra entrega, o simulado
// volta a pendente e se faz de novo numa sessão nova. Nada se apaga: as respostas e as tentativas
// ficam (continuam no histórico das questões). Sessão inexistente, aberta ou já descartada: erro.
[[nodiscard]] bool db_simulado_discard(Db *db, Arena *arena, i64 session, Str8 now, Str8 *error);

// Pausa a sessão aberta `session` em `now` (o relógio da prova para: o limite deixa de correr) ou,
// com `paused` false, a retoma: o limite avança o tempo pausado, que se soma às pausas e sai do
// tempo da prova na entrega. Pausar a pausada ou retomar a que corre não muda nada; pausar depois
// do limite, ou uma sessão entregue, é erro. A entrega retoma a pausada antes.
[[nodiscard]] bool db_simulado_pause(Db *db, Arena *arena, i64 session, bool paused, Str8 now,
                                     Str8 *error);

typedef struct Db_SimuladoMateriaResult {
    Str8 materia;
    Str8 name;
    u32 total;
    u32 correct;
    u32 wrong;
    u32 blank;
    i32 score_cents;
    i32 max_cents;
    i64 seconds;
} Db_SimuladoMateriaResult;

typedef struct Db_SimuladoTopicResult {
    Str8 item; // o item principal
    Str8 label;
    Str8 materia;
    u32 total;
    u32 correct;
} Db_SimuladoTopicResult;

typedef struct Db_SimuladoResult {
    Db_SimuladoRun run;
    bool has_previous; // há sessão entregue anterior (de qualquer simulado do cargo)
    i32 previous_score_cents;
    Db_SimuladoMateriaResult *materias; // na ordem do edital
    u32 materia_count;
    Db_SimuladoTopicResult *topics; // na ordem do edital
    u32 topic_count;
    i32 seconds_average; // por questão respondida
} Db_SimuladoResult;

// O resultado de uma sessão entregue (nota, por matéria e por tópico, tempo). Aberta: erro.
[[nodiscard]] bool db_load_simulado_result(Db *db, Arena *arena, i64 session,
                                           Db_SimuladoResult *out, Str8 *error);

// A correção questão a questão de uma sessão entregue (gabarito, explicações, o que foi marcado).
// Aberta: erro ("a correção só abre depois da entrega").
[[nodiscard]] bool db_load_simulado_review(Db *db, Arena *arena, i64 session,
                                           Db_SimuladoSession *out, Str8 *error);

#endif // DB_SIMULADO_H
