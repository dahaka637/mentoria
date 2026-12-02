// app_discursivas.h — o estado das discursivas na aba Questões (app_discursivas.c,
// screens/discursivas*.c): a lista da aba Discursivas, a questão aberta (a folha em que o dono
// escreve, a resposta enviada e a correção do agente) e os rascunhos da sessão. Incluído por
// app_internal.h; o contrato com o banco é db.h, "Questões discursivas".
#ifndef APP_DISCURSIVAS_H
#define APP_DISCURSIVAS_H

#define APP_DISC_TEXT_MAX  40000u   // caracteres de uma resposta (o CHECK do esquema 36)
#define APP_DISC_DRAFT_US  2000000u // o rascunho grava 2 s depois da última mudança da folha
#define APP_DISC_MARKS_MAX 60u      // apontamentos de uma correção (o formato das correções)

// O que um clique pede (tratado no começo do quadro seguinte, antes da construção).
typedef enum : u8 {
    APP_DISC_ACT_NONE,
    APP_DISC_ACT_OPEN,       // abrir a discursiva `act_key` (a lista ou outra tela)
    APP_DISC_ACT_BACK,       // voltar à lista, ou à tela que a abriu (o rascunho fica guardado)
    APP_DISC_ACT_SEND,       // enviar a folha (ou a curta)
    APP_DISC_ACT_REWRITE,    // escrever de novo, a partir do texto da resposta mostrada
    APP_DISC_ACT_RETRY,      // a curta: responder de novo, com o campo vazio
    APP_DISC_ACT_ASK,        // "Pedir correção": o pedido pronto ao assistente
    APP_DISC_ACT_DISCARD,    // largar a escrita e voltar à resposta mostrada
    APP_DISC_ACT_VERDICT,    // a curta: marcar a resposta mostrada como certa (act_arg 1) ou errada
    APP_DISC_ACT_MARK,       // marcar ou desmarcar a discursiva para revisão
    APP_DISC_ACT_DIFFICULTY, // a dificuldade sentida `act_arg` (1 a 3; a mesma desfaz)
    APP_DISC_ACT_REOPEN, // ler de novo a aberta que não abriu (a questão, a resposta, o rascunho)
} App_DiscAct;

// O rascunho de uma discursiva que o dono deixou sem enviar (na sessão; nunca gravado).
// A seleção na leitura da folha, em bytes de answer.text (como a dos documentos, app_doc_view.c):
// a ponta fixa e a móvel (iguais: nada selecionado) e a faixa do clique (`from`..`to`: a palavra
// do duplo clique, o parágrafo do triplo), que o arrasto nunca solta; os cliques seguidos.
typedef struct App_DiscSel {
    u32 anchor, focus;
    u32 from, to;
    bool dragging;
    u32 clicks;
    u64 click_us;
    V2 click_at;
    // O botão apertado sobre as letras (o evento, antes da construção): a construção o aplica se a
    // UI confirma que ele caiu na leitura (nada por cima dela).
    bool pending;
    V2 pending_at;
    u32 pending_mods;
} App_DiscSel;

typedef enum : u8 {
    APP_DISC_DRAFT_NONE,
    APP_DISC_DRAFT_SAVED,
    APP_DISC_DRAFT_QUEUED,
    APP_DISC_DRAFT_FAILED,
} App_DiscDraftState;

typedef struct App_Disc {
    // A discursiva aberta (key_len 0 = nenhuma).
    Arena *open_arena; // a questão e os documentos dela (zerada a cada abertura)
    u8 key[64];
    u8 key_len;
    bool open_ok;
    Str8 open_error;
    Db_Discursive d;
    App_Doc *doc_statement; // o enunciado
    App_Doc *doc_base;      // o texto-base
    App_Doc *doc_standard;  // o padrão de resposta
    bool standard_open;     // o padrão aberto (recolhido por padrão nas longas)
    // O enunciado e os critérios abertos com uma resposta mostrada (recolhidos por padrão a cada
    // abertura; escrevendo e na curta, sempre abertos).
    bool statement_open;

    // A resposta mostrada (answer_id 0 = nenhuma: a folha em branco).
    Arena *answer_arena; // a resposta, a correção e os documentos dela
    i64 answer_id;
    bool answer_ok;
    Str8 answer_error;
    Db_DiscursiveAnswer answer;
    App_Doc *doc_correction;                // o documento livre da correção
    App_Doc *doc_marks[APP_DISC_MARKS_MAX]; // o comentário de cada apontamento (ou nulo)

    // A escrita: a folha (ou o campo da curta) e o tempo gasto nela.
    bool writing;
    Arena *edit_arena; // o texto da folha (vive enquanto a discursiva está aberta)
    UI_TextEdit edit;
    bool edit_ready;
    u64 spent_us;      // o tempo de escrita antes do intervalo em curso
    u64 since_us;      // o começo do intervalo em curso (0 = parado)
    u32 sheet_lines;   // as linhas da folha no último quadro (ui_text_field_lines)
    bool focus_sheet;  // dar o foco à folha no próximo quadro
    Str8 send_error;   // a recusa do último envio (em answer_arena)
    bool send_warning; // send_error é o aviso do mínimo (âmbar), não um erro (vermelho)
    u8 perceived;      // a dificuldade escolhida para a próxima resposta (1 a 3; 0 = nenhuma)
    // A resposta abaixo do mínimo de linhas: o primeiro Enviar avisa (send_error em âmbar), o
    // segundo manda assim mesmo, se o texto ainda é o avisado (`under_revision`: mudou, avisa de
    // novo).
    bool under_warned;
    u32 under_revision;

    // A correção na tela: o apontamento aceso (o mouse num grifo ou num cartão) e o escolhido (o
    // clique: a página rola até o outro lado). -1 = nenhum.
    i32 mark_hot;
    i32 mark_pick;
    bool scroll_to_mark; // rolar até o cartão do escolhido (o clique foi no grifo)
    bool scroll_to_text; // rolar até o grifo do escolhido (o clique foi no cartão ou num link)
    // O olho dos apontamentos: as marcações (os grifos e as chamadas) ocultas na folha, para ler o
    // texto limpo. Só da correção aberta: outra resposta começa com elas à mostra.
    bool marks_hidden;

    // A seleção do texto na leitura da folha (copiar da resposta corrigida).
    App_DiscSel sel;
    // A leitura desenhada no quadro anterior (`sheet_shown`) e neste (`sheet_next`): o clique, o
    // Ctrl+C, o Ctrl+A e o menu de contexto só valem com ela na tela. `sheet_cursor`: o do ponteiro
    // sobre ela neste quadro (o I nas letras, a mão num grifo).
    bool sheet_shown;
    bool sheet_next;
    UI_Cursor sheet_cursor;

    // O rascunho da folha aberta (no banco, migração 47; disc_draft_keep): a revisão do texto que
    // ele guarda, o tempo que guarda (segundos) e o momento da última mudança (grava 2 s depois
    // dela). `draft_error`: o rascunho não pôde ser lido (a folha não abre por cima dele).
    bool draft_kept;
    u32 draft_revision;
    u32 draft_seen;
    u64 draft_seconds;
    u64 draft_changed_us;
    Str8 draft_error;
    // O que a página diz do rascunho embaixo da folha: nada (a folha vazia, ou o texto ainda não
    // mudou), salvo, na fila (o banco ocupado: grava quando puder) ou recusado. "Salvo" só quando o
    // banco tem: nunca porque a gravação entrou na fila.
    App_DiscDraftState draft_state;

    // O ciclo da tela: o que o quadro anterior pediu.
    App_DiscAct act;
    i64 act_arg;
    u8 act_key[64];
    u8 act_key_len;
    i64 act_answer; // APP_DISC_ACT_OPEN: a resposta a mostrar (a de uma sessão); 0 = a última
    bool scroll_top;
    bool stale; // a resposta enviada ou outro processo gravou: reler a aberta
    // De onde a discursiva foi aberta (app_open_discursive de outra tela: o bloco do Cronograma):
    // o "voltar" leva para lá.
    bool from_other;
    App_Screen origin;
    // Mostrada dentro do resolver de uma bateria (o lugar dela na tira) ou da prova de um simulado:
    // a página sem o voltar e o cabeçalho, que são os de quem a mostra.
    bool embedded;
    // Na prova de um simulado (migração 43): só a escrita, sem Enviar nem conferência; o texto é o
    // rascunho da sessão, que o simulado grava (no lugar do Enviar, "Rascunho salvo").
    bool exam;
} App_Disc;

#endif
