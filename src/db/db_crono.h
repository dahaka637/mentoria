// db_crono.h — o cronograma (os dias, os blocos, a importação dos planos) e o tempo de estudo
// (db_crono.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_CRONO_H
#define DB_CRONO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Cronograma ---------------------------------------------------------------------------------
// O plano de estudo de cada dia. Quem planeja são os agentes (e o dono): escrevem um arquivo no
// formato "concurseiro-cronograma" (brain/API/conteudo/plano.md) e o
// importam; o app só mostra os dias e grava o progresso. Um dia tem blocos (teoria, leitura,
// questões, revisão, simulado, correção ou outro: a tabela crono_tipo, que dá nome e ícone); um
// bloco aponta para itens do edital (matérias, assuntos ou tópicos, pela chave completa) e tem
// tarefas: primeiro as caixas de marcar, depois as metas com quantidade ("20 questões"). Blocos
// "adicionais" são opcionais, ficam fora do progresso do dia, não recebem foco e têm no máximo uma
// tarefa, que é uma meta.
//
// O progresso fica em tabelas próprias, preso às chaves (data, bloco, tarefa), e sobrevive à
// reimportação: a importação que tiraria do plano um bloco ou uma tarefa com progresso, ou mudaria
// o que eles medem, é recusada, e um dia que já passou não muda mais. Datas "AAAA-MM-DD";
// instantes "AAAA-MM-DD HH:MM:SS", em hora local.
//
// Regras que a tela e as visões dos agentes seguem iguais: o progresso do dia conta só os blocos
// que não são adicionais; as questões do dia e do bloco são as das baterias vivas ligadas a eles,
// pela primeira tentativa de cada uma (v_bateria_primeira, migração 23), sem a meta manual dos
// objetivos; o tempo estudado no dia é o de v_tempo_estudo nele (db_study_seconds_on), e o
// de um bloco, o de v_bloco_tempo.

typedef struct Db_CronoImportStats {
    Str8 plan_key;        // plano.chave do arquivo ("semana-2026-11-16")
    Str8 author;          // plano.autor: "claude", "codex" ou "dono"
    u32 new_days;         // dias que não tinham plano
    u32 changed_days;     // dias que tinham plano e foram reescritos
    u32 same_days;        // dias iguais ao que já estava (não mudam, nem o autor)
    u32 deleted_days;     // "apagar": true num dia que tinha plano
    u32 discarded_blocks; // blocos descartados (novos ou com outro motivo)
} Db_CronoImportStats;

// Importa um cronograma numa transação: ou tudo entra, ou nada. Cada dia do arquivo substitui a
// definição inteira daquele dia (blocos, tarefas, ligações ao edital e origens; o conteúdo
// anterior fica em crono_dia_versao); dias fora do arquivo não mudam; um dia com "apagar": true
// volta a não ter plano; "descartar" registra a decisão de não fazer um bloco de hoje ou de um dia
// passado. A importação que muda algo vira uma linha de crono_plano (chave, autor, quando foi
// escrita, quando entrou, a nota do planejador). Recusa o arquivo que mudaria um dia anterior ao
// dia de estudo de `now` (ou daria plano a um dia passado sem plano), que mudaria um dia reescrito
// por outra importação depois de plano.escrito_em, ou que tiraria do plano um bloco ou uma tarefa
// com progresso (ou mudaria o tipo, os itens, a unidade de uma tarefa feita). `now` é o instante
// da importação, em hora local. A falha vem como "caminho: motivo", com o caminho JSON
// ("dias[2].blocos[0].tipo: ..."), como na importação do edital. `stats` pode ser nullptr.
[[nodiscard]] bool db_import_cronograma(Db *db, Arena *arena, Str8 json, Str8 now,
                                        Db_CronoImportStats *stats, Str8 *error);

typedef struct Db_CronoTopic {
    Str8 key;       // chave completa do item do edital (matéria, assunto ou tópico)
    Str8 name;      // nome no edital; vazio quando a chave saiu do edital numa reimportação
    Str8 context;   // nome do pai quando ele não é a matéria ("Licitação"); vazio se não houver
    u32 leaf_count; // itens marcáveis sob o item (1 num tópico; 0 se a chave saiu do edital)
    u32 done_count; // quantos deles estão marcados, na hora da leitura
    u8 part;        // a parte do tópico que o bloco estuda (migração 55); 0 = o tópico inteiro
    u8 parts;       // o total de partes (2 a DB_MAX_PARTS); 0 com part 0
    u8 volta;       // a volta do estudo (migração 64): 1 = o primeiro estudo do tópico
} Db_CronoTopic;

// Uma tarefa do bloco: os objetivos que o agente desenha (migração 15). O do dono é a caixa de
// marcar (ou a meta) que ele marca na tela; o do agente, só o agente conclui
// (db_import_conclusoes).
typedef struct Db_CronoTask {
    Str8 key;
    Str8 text;        // uma linha, até 120 caracteres
    i32 target;       // meta; 0 = caixa de marcar (as caixas vêm antes das metas)
    Str8 unit;        // chave da unidade ("questoes"); vazia na caixa de marcar
    Str8 unit_one;    // "questão"
    Str8 unit_many;   // "questões"
    i32 amount;       // na caixa, 0 ou 1; na meta, quanto foi feito (pode passar da meta)
    Str8 updated_at;  // quando `amount` mudou pela última vez; vazio = nada feito
    Str8 description; // o detalhe, até 300 caracteres; vazio = nenhum
    Str8 icon;        // nome no índice de ícones; vazio = nenhum
    Str8 color;       // "verde", "azul"...; vazio = a cor do tipo do bloco
    bool agent;       // só o agente conclui (nunca tem meta)
    bool by_agent;    // feita pelo agente
    Str8 agent_note;  // o que o agente disse ao concluir; vazio = nada
    // O objetivo do agente (migração 57): o pedido que o app manda a ele quando o dono pede (até
    // 2000, com quebras de linha; vazio = o pedido genérico) e o nome do botão (até 32; vazio =
    // "Pedir ao agente").
    Str8 request;
    Str8 action;
} Db_CronoTask;

typedef struct Db_CronoBlock {
    Str8 key;
    Str8 type;      // chave do tipo: "teoria", "leitura", "questoes", "revisao"... (crono_tipo)
    Str8 type_name; // "Teoria"
    Str8 type_icon; // nome no índice brain/API/icones.txt (estilo solid)
    Str8 title;     // sempre presente: até 60 caracteres (48 numa atividade adicional)
    Str8 start;     // horário previsto, "HH:MM"; vazio = sem horário (sempre vazio na adicional)
    i32 minutes;    // tempo previsto
    bool main;      // o bloco principal do dia (no máximo um, nunca adicional)
    bool extra;     // atividade adicional: opcional, fora do progresso do dia, sem foco
    Str8 note;      // por que este bloco hoje, até 160 caracteres; vazio = nenhuma
    Str8 *goals;    // objetivo, uma linha cada (até 4)
    u32 goal_count;
    Str8 materia;          // matéria (chave) se todos os itens são de uma só; vazia senão
    Db_CronoTopic *topics; // na ordem do arquivo
    u32 topic_count;
    Db_CronoTask *tasks; // na ordem do arquivo: caixas, depois metas (adicional: até uma meta)
    u32 task_count;
    Str8 done_at; // conclusão; vazio = não concluído
    // Quem concluiu: "auto" (os itens terminaram), "agente" (um bloco sem itens, pela
    // ferramenta) ou "dono" (o clique de antes da migração 39); vazio = não concluído. A nota é a
    // do agente.
    Str8 done_by;
    Str8 done_note;
    // O andamento (crono_bloco_andamento, migrações 39 e 50): os itens do bloco (materiais,
    // baterias, discursivas, o simulado, as notas da revisão, os objetivos), os terminados, os que
    // esperam a correção (as discursivas enviadas) e os que esperam o agente (os objetivos dele por
    // fazer). items 0: o bloco não tem nada a concluir sozinho.
    u32 items;
    u32 items_done;
    u32 items_waiting;
    u32 items_agent;
    i64 study_seconds;   // o tempo de estudo do bloco (v_bloco_tempo)
    Str8 moved_to;       // data do primeiro bloco que retoma este (campo "origem" de outro
                         // bloco); vazio = nenhum. Com os dois preenchidos, vale moved_to
    Str8 discard_reason; // motivo do descarte ("descartar" no arquivo); vazio = não descartado
    // Superado: retomado noutro dia ou descartado, sem estudo registrado nele (study_seconds 0).
    // O plano mudou e o bloco vive no que o retoma (ou saiu do plano): a tela não o mostra nem o
    // conta no dia dele. O registro continua no banco (a origem, o descarte, v_atrasado). Só um
    // bloco de hoje ou de um dia que passou pode ser superado.
    bool superseded;
} Db_CronoBlock;

typedef struct Db_CronoDay {
    Str8 date;
    bool planned;          // false: nenhum plano para o dia (os campos abaixo ficam vazios)
    Str8 title;            // tema do dia, até 48 caracteres; vazio = nenhum (opcional)
    Str8 note;             // até 160 caracteres; vazia = nenhuma
    Db_CronoBlock *blocks; // na ordem do arquivo, adicionais incluídos
    u32 block_count;
} Db_CronoDay;

typedef struct Db_Crono {
    Db_CronoDay *days; // os dias pedidos, em ordem
    u32 day_count;
    // O primeiro dia com plano a mostrar depois do último da faixa: não conta o que teve todos os
    // blocos superados (os adicionais à parte); a folga conta. Vazio = nenhum.
    Str8 next_planned;
    bool has_plan; // algum dia do banco tem plano (antes, dentro ou depois da faixa)
} Db_Crono;

// Carrega `count` dias seguidos a partir de `first` (a faixa de 7 dias da tela, com o dia aberto
// entre eles), com a definição e o progresso, numa transação de leitura, tudo em `arena`. Dia sem
// plano vem com planned = false; o bloco superado vem marcado (Db_CronoBlock.superseded). Para o
// estado vazio: o próximo dia com plano depois de um dia D da faixa é o primeiro planejado da
// faixa depois de D que não teve todos os blocos superados, ou `next_planned`; `has_plan` false é
// "não há cronograma nenhum". Chame ao entrar no Cronograma, ao mudar de semana e quando
// db_changed_elsewhere disser que outro processo gravou, nunca durante o quadro. `count` de 1 a 62
// (fora disso é bug de quem chama).
[[nodiscard]] bool db_load_crono(Db *db, Arena *arena, Str8 first, u32 count, Db_Crono *out,
                                 Str8 *error);

// Grava quanto foi feito de uma tarefa: na caixa de marcar, 1 (feita) ou 0 (por fazer); na meta,
// a quantidade, de 0 a 9999 (pode passar da meta). `at` é o instante da mudança (para desfazer,
// passe o valor e o instante antigos, de Db_CronoTask.amount e updated_at); com 0, `at` é
// ignorado. Tarefa que não está no plano, ou quantidade fora da faixa, é recusada com erro. Quem
// chama atualiza a cópia em memória.
[[nodiscard]] bool db_set_crono_task(Db *db, Arena *arena, Str8 date, Str8 block_key, Str8 task_key,
                                     i32 amount, Str8 at, Str8 *error);

// O agente conclui (done = true) ou reabre um bloco **sem itens** (a conclusão dos outros é
// automática: a dos itens, migração 39). Ao concluir, `at` é o instante e `note` (até 300
// caracteres; vazia = nenhuma) o porquê; ao reabrir, os dois são ignorados. Bloco que não está no
// plano, ou que tem itens, é recusado com erro (o de itens diz o que falta para concluir).
[[nodiscard]] bool db_set_crono_block_done(Db *db, Arena *arena, Str8 date, Str8 block_key,
                                           bool done, Str8 at, Str8 note, Str8 *error);

// ---- Tempo de estudo e o histórico do foco ------------------------------------------------------
// O tempo estudado é estimado pelo que foi feito (migração 13, v_tempo_estudo): a duração dos
// materiais marcados como estudados, os segundos das respostas de treino (baterias e treino livre)
// e o tempo das sessões de simulado entregues. O cronômetro de foco saiu do app; a tabela
// sessao_foco fica como histórico (as visões antigas a leem), e db_add_focus_session grava nela um
// intervalo passado (os roteiros de teste e as capturas). Datas e horas locais no formato
// "AAAA-MM-DD HH:MM:SS".

// Uma sessão de foco contínua dura no máximo 7 dias (a mesma faixa do CHECK de sessao_foco).
#define DB_MAX_FOCUS_SECONDS 604800

// Grava um intervalo de foco. `block_date` e `block_key` são o bloco do cronograma ligado ao
// intervalo, o que dá o tempo real do bloco; os dois vazios = sessão sem bloco. O bloco pode ser
// de outro dia (um bloco atrasado feito hoje). Bloco que não está no plano, bloco adicional
// (atividades adicionais não recebem foco), ou só um dos dois preenchido, é recusado com erro.
// `id` (pode ser nullptr) recebe o id do registro.
[[nodiscard]] bool db_add_focus_session(Db *db, Arena *arena, Str8 start, Str8 end, i64 seconds,
                                        Str8 block_date, Str8 block_key, i64 *id, Str8 *error);

// O tempo de estudo, em segundos, de cada um dos `count` dias de estudo seguidos a partir de
// `first` ("AAAA-MM-DD"): seconds[i] é o do dia first + i, a soma de v_tempo_estudo nele
// (materiais estudados, respostas de treino e simulados entregues), lida de v_tempo_estudo_dia
// numa consulta só para a faixa inteira. `count` de 1 a 62 (fora disso é bug de quem chama).
[[nodiscard]] bool db_study_seconds_on(Db *db, Arena *arena, Str8 first, u32 count, i64 *seconds,
                                       Str8 *error);

#endif // DB_CRONO_H
