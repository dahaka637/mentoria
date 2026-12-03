// db_evolucao.h — o que cada bloco do cronograma leva, as revisões e questões por item do Edital e
// a Evolução (db_evolucao.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_EVOLUCAO_H
#define DB_EVOLUCAO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Cronograma: o que cada bloco leva ----
// Um bloco cita materiais (chaves de material) e baterias (campos opcionais do formato do
// cronograma: "materiais" e "baterias", ou "bateria", a lista de uma); a tela do Cronograma lê os
// dois aqui, sem mexer em db_load_crono.

typedef struct Db_CronoBlockLinks {
    Str8 date;
    Str8 block;
    Db_Material *materials; // na ordem do arquivo; vivos e do cargo ativo (os que saíram não vêm)
    u32 material_count;
    u32 studied_count;
    i64 seconds; // soma das durações conhecidas
    i64 studied_seconds;
    Db_BatterySummary *batteries; // na ordem do arquivo; as vivas (as que saíram não vêm)
    u32 battery_count;
    // O simulado que o bloco cita (campo "simulado" do formato; crono_bloco.simulado), vivo e do
    // cargo ativo, e a última sessão entregue dele (a correção abre por ela; 0 = nenhuma).
    bool has_simulado;
    Db_SimuladoSummary simulado;
    i64 simulado_session;
    // As notas vivas ligadas aos tópicos do bloco (algum item da nota é um tópico do bloco ou fica
    // abaixo dele), sem repetir, na ordem do edital e depois o título: as "Notas de revisão".
    Db_NoteSummary *notes;
    u32 note_count;
    // As discursivas que o bloco cita (vivas, validadas, do cargo ativo), na ordem do arquivo, com
    // o estado da última resposta (o mesmo resumo da aba Discursivas).
    struct Db_DiscursiveSummary *discursives;
    u32 discursive_count;
} Db_CronoBlockLinks;

typedef struct Db_CronoLinks {
    Db_CronoBlockLinks *blocks; // só os blocos com material, bateria, simulado ou nota, por data e
                                // ordem do bloco
    u32 count;
} Db_CronoLinks;

// Os materiais e as baterias dos blocos de `count` dias (1 a 62) a partir de `first`, como
// db_load_crono, tudo em `arena`.
[[nodiscard]] bool db_load_crono_links(Db *db, Arena *arena, Str8 first, u32 count,
                                       Db_CronoLinks *out, Str8 *error);

// ---- Edital: revisões e questões por item ----

typedef struct Db_ItemStudy {
    Str8 item;     // chave completa (qualquer nível)
    u32 notes;     // notas vivas que tratam do item (v_revisao_item: a cobertura, com a dos pais)
    u32 own_notes; // as ligadas ao próprio item (a principal ou outra ligação; `proprias`)
    u32 materials; // materiais vivos ligados ao próprio item (material.item)
    u32 reviews;   // revisões do dono nelas
    u32 notes_reviewed;
    Str8 first_review; // vazio = nunca revisado
    Str8 last_review;
    u32 questions;     // questões do acervo no item e abaixo dele
    u32 done;          // com tentativa
    u32 correct_first; // certas na primeira tentativa
    u32 attempts;      // todas as tentativas
    Str8 last_attempt;
} Db_ItemStudy;

typedef struct Db_ItemStudyList {
    Db_ItemStudy *items; // só os itens com nota, revisão, questão ou material, pela chave
    u32 count;
} Db_ItemStudyList;

// As revisões (v_revisao_item) e as questões (v_questao_item) de cada item do cargo ativo, para os
// selos do Edital. O acerto é o das primeiras tentativas.
[[nodiscard]] bool db_load_item_study(Db *db, Arena *arena, Db_ItemStudyList *out, Str8 *error);

// As notas vivas ligadas ao próprio item `item` (a principal ou outra ligação:
// nota_cobertura.propria), as chaves em `out` (`count`), em ordem: o filtro "Notas sobre" da aba
// Notas, que o ícone de nota do Edital abre. Item sem nota: true com `count` 0.
[[nodiscard]] bool db_load_item_notes(Db *db, Arena *arena, Str8 item, Str8 **out, u32 *count,
                                      Str8 *error);

// ---- Evolução ----

typedef struct Db_Observation {
    Str8 key;
    // A classe da observação, que dá o título, o ícone e a cor quando o arquivo não diz:
    // "situacao" (Situação atual), "atencao" (Pontos críticos), "avanco" (Evolução e pontos
    // positivos), "recomendacao" (Planejamento e próximos passos), "conclusao" ou "outro".
    Str8 kind;
    Str8 date; // o dia da análise
    Str8 author;
    Str8 batch;      // lote: as observações de um mesmo relatório têm o mesmo
    Str8 text;       // markdown
    Str8 base;       // o que foi analisado ("412 questões, 5 simulados e 70 blocos")
    Str8 action;     // o que o plano já fez a respeito; vazio = nenhuma
    Str8 action_day; // o dia do Cronograma da ação; vazio = nenhum
    Str8 written_at; // quando o agente leu o banco para escrever o relatório (o lote)
    // O desenho da caixa (migração 14); vazio = o do tipo.
    Str8 title; // o título da seção que a caixa abre
    Str8 icon;  // o nome no índice de ícones
    Str8 color; // "verde", "azul", "violeta", "ambar", "laranja", "ciano", "vermelho", "neutro"
    Str8 width; // "inteira", "metade", "terco" ou "dois-tercos" (nunca vazia)
} Db_Observation;

typedef struct Db_EvoMateria {
    Str8 key;
    Str8 name;
    u32 topics; // tópicos marcáveis
    u32 done;   // concluídos
    // O último simulado entregue (zeros sem simulado).
    u32 sim_total;
    u32 sim_correct;
    u32 reviewed;  // tópicos com ao menos uma revisão de nota (v_revisao_item)
    u32 bank;      // questões do acervo na matéria (validadas e vivas; v_questao_item)
    u32 bank_done; // dessas, as já respondidas ao menos uma vez (as "questões feitas")
} Db_EvoMateria;

typedef struct Db_EvoWeekPoint {
    Str8 week;   // a segunda-feira
    u32 materia; // índice em Db_Evolution.materias
    u32 n;       // questões
    u32 correct;
    bool enough; // n >= DB_EVO_MIN_WEEK_SAMPLE: só estes se desenham
} Db_EvoWeekPoint;

// Um dia da preparação (v_consistencia).
typedef struct Db_EvoDay {
    Str8 date;
    u32 blocks; // blocos do plano (sem os adicionais); 0 = sem meta
    u32 blocks_done;
    i32 planned_minutes;
    i64 study_seconds;     // o tempo de estudo do dia (v_tempo_estudo)
    u32 questions_planned; // as questões das baterias dos blocos do dia
    u32 questions_done;    // delas, as feitas (a primeira tentativa na bateria)
    u32 answers;           // respostas dadas no dia (tentativas, no treino e nos simulados)
    u32 topics;            // tópicos do edital concluídos no dia
    u8 level;              // o nível do calendário: 0 sem estudo; 1 a 4, do pouco ao dia cheio
} Db_EvoDay;

// Uma etapa do plano de etapas em vigor (v_etapa_plano), que o agente define ao analisar o edital:
// a etapa real do estudo ("teoria", "revisao", "simulados" ou "reta-final") e as datas.
typedef struct Db_EvoStage {
    Str8 key;   // a chave da etapa
    Str8 start; // o primeiro dia, AAAA-MM-DD
    Str8 end;   // o último dia, AAAA-MM-DD (o mesmo ou depois de start)
    u32 days;   // os dias da etapa, contando os dois
} Db_EvoStage;

// Uma sessão de simulado entregue (e não descartada), para a evolução da nota.
typedef struct Db_EvoScore {
    Str8 title;
    Str8 date; // o dia da entrega
    i32 score_cents;
    i32 max_cents;
    u32 waiting; // discursivas ainda sem correção: a nota é parcial
} Db_EvoScore;

// As notas definitivas (sem discursiva esperando a correção) da preparação inteira, de 0 a 10 em
// milésimos (a nota sobre o máximo da prova): a melhor, a primeira e a última; -1 sem nenhuma. O
// gráfico só desenha as 64 últimas sessões; estas contam todas.
typedef struct Db_EvoScoreSummary {
    u32 count;
    i32 best;
    i32 first;
    i32 last;
} Db_EvoScoreSummary;

typedef struct Db_Evolution {
    Str8 today;
    i32 period_days;        // pedido (0 = tudo)
    Str8 from;              // o primeiro dia do período; vazio = tudo
    Str8 exam_date;         // a prova; vazio = sem
    Str8 preparation_first; // o primeiro dia da preparação: o do primeiro plano, estudo,
                            // tentativa ou marcação no edital; vazio = nada ainda
    struct {
        u32 topics, done; // tópicos marcáveis do edital e os concluídos
    } coverage;
    struct {
        i64 seconds; // o tempo de estudo do período (v_tempo_estudo)
    } time;
    u32 bank;      // questões do acervo do edital, cada uma uma vez (v_item_questao)
    u32 bank_done; // dessas, as já respondidas ao menos uma vez (as "questões feitas")
    struct {
        bool has;
        Str8 simulado, title, date;
        i32 score_cents, max_cents, min_cents; // min -1 = sem
        u32 correct, total;
    } simulado;              // o último entregue
    Db_EvoMateria *materias; // na ordem do edital (os eixos dos radares)
    u32 materia_count;
    Db_EvoWeekPoint *weeks; // o acerto das primeiras tentativas por semana e matéria, na ordem
    u32 week_count;         // da semana
    Db_EvoDay *days; // v_consistencia: do primeiro dia da preparação ao último com plano, a prova,
    u32 day_count;   // hoje ou o último estudo, o que vier depois
    // A consistência no dia `today` (a linha dele em v_consistencia; zeros fora da faixa).
    u32 streak;       // dias seguidos com estudo até hoje (hoje sem estudo ainda não quebra)
    u32 best_streak;  // a maior sequência até hoje
    u32 done_days;    // dias com o plano cumprido inteiro, até hoje
    u32 planned_days; // dias com plano, até hoje
    i64 full_seconds; // o estudo do dia cheio da consistência (meta.consistencia.segundos_cheio,
                      // a personalização: 3 horas sem ajuste)
    struct {
        u32 notes_reviewed; // notas do cargo revisadas ao menos uma vez (v_nota)
        u32 simulados;      // sessões de simulado entregues, sem as descartadas (todas, não as 64)
    } totals;
    Db_Observation *observations; // as do relatório (lote) mais recente, na ordem do arquivo
    u32 observation_count;
    Str8 stage; // a etapa que o relatório mais recente declarou (v_etapa: "teoria"...); vazia
                // = não declarada
    Db_EvoStage *plan; // o plano de etapas em vigor (v_etapa_plano), de 0 a 4, na ordem
    u32 plan_count;
    Db_EvoScore *scores; // os simulados entregues do cargo (os 64 últimos), do mais antigo
    u32 score_count;
    Db_EvoScoreSummary score_summary; // as definitivas de todas as sessões entregues
    Str8 sections; // as seções da página abaixo das metas, na ordem, separadas por vírgula
                   // (organizacao.evolucao.secoes, a personalização: as oito sem ajuste)
} Db_Evolution;

// Tudo o que a Evolução mostra, de uma vez, para o dia de estudo `today` e o período de
// `period_days` dias (28, 84...; 0 = a preparação inteira, o que a tela pede). Sem cargo ativo:
// false com `error` vazio. Cada número sai das visões que os agentes também leem
// (brain/API/banco-de-dados.md, "As visões e os indicadores"); o que só os agentes usam (pontos
// críticos, marcos, cumprimento do plano, o acerto de todas as tentativas) fica nelas, fora do
// retrato. Nada aqui inventa amostra: quem tem n abaixo do mínimo vem com `enough` false. A leitura
// copia v_consistencia numa tabela temporária (temp.evolucao_dia, desfeita no fim da leitura): a
// conexão não pode estar em `query_only`.
[[nodiscard]] bool db_load_evolution(Db *db, Arena *arena, Str8 today, i32 period_days,
                                     Db_Evolution *out, Str8 *error);

#endif // DB_EVOLUCAO_H
