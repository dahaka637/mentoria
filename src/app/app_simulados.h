// app_simulados.h — o estado da aba Simulados (screens/simulados*.c): a lista, a prova em
// andamento (uma página com todas as questões e o gabarito preenchido no fim), o resultado (o
// gabarito final, os números e a revisão de todas). Separado de app_internal.h como
// app_evolucao.h.
#ifndef APP_SIMULADOS_H
#define APP_SIMULADOS_H

// Onde a aba está. A prova aberta continua existindo (e contando) fora da aba e fora da vista
// PROVA.
typedef enum : u8 {
    APP_SIM_LIST,
    APP_SIM_PROVA,
    APP_SIM_RESULT, // o resultado: os números, o gabarito final e a revisão de todas, embaixo
    APP_SIM_REVIEW, // a mesma página, rolada até a revisão de todas
} App_SimView;

// Uma ação pedida durante a construção do quadro (cliques): vale no começo do quadro seguinte
// (simulados_tick), porque troca a sessão, as arenas e os documentos que o quadro em curso ainda
// usa.
typedef enum : u8 {
    APP_SIM_PENDING_NONE,
    APP_SIM_PENDING_START,   // começar ou continuar o simulado `pending_key`
    APP_SIM_PENDING_RESULT,  // abrir o resultado da sessão `pending_session`
    APP_SIM_PENDING_RESET,   // resetar o simulado da sessão entregue `pending_session`
    APP_SIM_PENDING_DELIVER, // entregar a prova aberta
    APP_SIM_PENDING_VIEW,    // trocar para a vista `pending_view`
} App_SimPending;

// Os controles cujo id o app guarda do último quadro, para o foco e para os testes (um id só existe
// dentro do nó que o gerou, então não dá para recalculá-lo de fora).
enum : u32 {
    APP_SIM_ID_START,       // Começar ou Continuar do próximo simulado
    APP_SIM_ID_DELIVER,     // Revisar entrega, no gabarito preenchido
    APP_SIM_ID_DELIVER_NOW, // Entregar simulado, na confirmação
    APP_SIM_ID_KEEP,        // Voltar às questões, na confirmação
    APP_SIM_ID_RESET,       // o reset do realizado mais recente aberto
    APP_SIM_ID_HISTORY,     // o cartão do realizado mais recente
    APP_SIM_ID_NEXT,        // o cartão do próximo pendente (aberto, mostra Começar)
    APP_SIM_ID_ACCESS,      // Ver resultado, no realizado mais recente aberto
    APP_SIM_ID_NOTE,        // Abrir nota
    APP_SIM_ID_TEXT_FROM,   // "Texto-base da questão N", na questão do teclado (`current`)
    APP_SIM_ID_TEXT_BACK,   // "Voltar à questão N", no texto-base
    APP_SIM_ID_FINAL_LINK,  // "Gabarito final", no primeiro separador da revisão
    APP_SIM_ID_COUNT,
};

// Os documentos de uma questão na tela: o texto-base, o enunciado e a explicação.
enum : u32 {
    APP_SIM_DOC_TEXT,
    APP_SIM_DOC_STATEMENT,
    APP_SIM_DOC_EXPLANATION,
    APP_SIM_DOC_COUNT,
};

typedef struct App_Sim {
    Arena *arena;      // a lista (db_load_simulados), zerada a cada carga
    Arena *keep_arena; // vale a sessão inteira: a busca e o filtro da lista
    Arena *run_arena;  // a prova aberta, até a entrega
    Arena *view_arena; // resultado, correção e nota de revisão da sessão entregue em vista
    bool loaded;       // a lista foi carregada (com ou sem erro)
    bool dirty;        // o app gravou: recarregar a lista ao construir
    Str8 error;        // falha da última carga (na arena dela); vazio se não houve
    Db_SimuladoList list;
    // A meta do cargo (db_load_simulado_goal): 950 = 9,50 numa prova de 0 a 10, e a nota mínima do
    // edital na mesma escala (-1 = o edital não diz). Lidas com a lista.
    i32 goal_cents;
    i32 min_cents;
    bool goal_failed; // a meta não pôde ser lida: a tela não mostra nem ajusta
    App_SimView view;

    // A prova aberta (db_simulado_start ou db_load_simulado_session), em run_arena.
    bool has_prova;
    Db_SimuladoSession prova;
    u32 current;          // a questão do teclado: a última em que o dono mexeu (ou a que ele foi)
    i64 deadline_s;       // o limite, em segundos do calendário local (sim_wall_seconds)
    i64 paused_s;         // a prova pausada desde este instante (sim_wall_seconds); 0 = correndo
    i64 entered_s;        // a última marcação (o tempo até a próxima vai para a questão marcada)
    bool current_visible; // a questão do teclado aparece na janela (o quadro anterior)
    bool confirm;         // a confirmação de entrega está na tela
    u64 tick_anchor_us;   // o quadro em que o segundo local virou (os despertares seguem dele)
    // A entrega que achou o banco ocupado (um agente gravando): refeita neste instante (0 =
    // nenhuma), pelo tempo ou pelo dono (deliver_by_time).
    u64 deliver_retry_us;
    bool deliver_by_time;
    i32 tick_second;

    // A discursiva da prova aberta para escrever (simulados_discursivas.c): o índice + 1 em
    // prova.essays (0 = nenhuma; a página da prova), a revisão do texto da última gravação do
    // rascunho e quando ela foi, o pedido do clique (k + 1 abre a k; -1 volta à prova; 0 nada),
    // a rolagem ao topo dela e a volta à seção das discursivas.
    u32 essay_slot;
    u32 essay_revision;
    u64 essay_saved_us;
    bool essay_save_failed; // a última gravação do rascunho da folha aberta falhou (o texto ficou)
    i32 pending_essay;
    bool essay_scroll_top;
    bool scroll_essays;

    // O resultado e a correção da sessão entregue em vista (view_arena).
    bool has_result;
    Db_SimuladoResult result;
    Db_SimuladoSession review;
    i32 duration_minutes; // a duração do simulado (da correção)
    Str8 note_key;        // a nota de simulado ligada a este (vazia = nenhuma)
    bool focus_keep;      // "Continuar a prova" ganha o foco ao aparecer (a confirmação abriu)
    UI_Id ids[APP_SIM_ID_COUNT]; // os ids dos controles do último quadro (teclado e testes)
    // Rolagens pedidas para o próximo quadro (a página é uma só): até a questão `scroll_item`
    // (-1 = nenhuma), até o gabarito, até a revisão de todas, até o gabarito final.
    i32 scroll_item;
    bool scroll_gabarito;
    bool scroll_review;
    bool scroll_final;
    // A questão de onde o dono foi ao texto-base ("Texto-base da questão 2"), para a volta: 1 + o
    // índice dela (0 = nenhuma).
    u32 text_return;
    u8 scroll_tries; // quadros que o pedido esperou o conteúdo crescer (sim_scroll_anchor)

    // A lista: a busca, o filtro (0 todos, 1 realizados, 2 pendentes) e o cartão aberto
    // ("s:<sessão>" num realizado, "p:<chave>" num pendente; vazio = nenhum), com o resultado do
    // realizado aberto (em `arena`, relido depois de cada carga).
    App_Search search;
    bool filter_ready;
    App_Combo filter;
    u8 open_card[80];
    u8 open_card_len;
    // O cartão aberto no último quadro da lista e o que fechou depois dele: só esses dois podem
    // estar animando (a lista virtual os fixa enquanto animam; os outros, fechados e parados, nem
    // consultam as animações).
    u8 shown_card[80];
    u8 shown_card_len;
    u8 closing_card[80];
    u8 closing_card_len;
    u8 focus_card[80]; // o cartão cujo cabeçalho tinha o foco no último quadro
    u8 focus_card_len;
    bool card_loaded;
    Db_SimuladoResult card_result;
    Str8 card_error; // a leitura do cartão aberto falhou (em `arena`): o corpo diz e tenta de novo

    App_SimPending pending;
    u8 pending_key[64];
    u8 pending_key_len;
    i64 pending_session;
    App_SimView pending_view;

    // app_open_simulado (headless e testes): o pedido, executado no primeiro quadro com relógio.
    u8 open_request[64];
    u8 open_request_len; // 0 = nenhum
    App_SimuladoOpen open_what;
    bool open_from_crono; // o pedido veio do Cronograma: o voltar volta para lá (state.from_crono)
    bool scroll_card;     // o cartão aberto pelo pedido vai ao topo da vista (sim_scroll_anchor)

    // Os documentos de todas as questões da vista (3 por questão: APP_SIM_DOC_*), os da prova em
    // run_arena e os do resultado em view_arena (ver sim_docs_close).
    App_Doc **item_docs;
    u32 item_doc_count;
    i32 docs_view; // a vista para a qual estão abertos; -1 = nenhum aberto
} App_Sim;

#endif
