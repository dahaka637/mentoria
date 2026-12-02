// app_assistente.h — o estado do assistente de IA integrado (app_assistente.c, o modelo;
// app_assistente_desenho.c, o botão, o balão e a conversa; docs/arquitetura.md e
// docs/design-visual.md, "Assistente de IA"): o agente registrado e a conversa lidos do banco, o
// balão (aberto, expandido, o lugar e o tamanho), o campo do pedido, os anexos, o pedido pronto de
// um botão da tela e os pedidos dos cliques para o quadro seguinte.
#ifndef APP_ASSISTENTE_H
#define APP_ASSISTENTE_H

#define APP_ASSIST_TURNS     40u   // os pedidos da conversa que o balão mostra (os mais novos)
#define APP_ASSIST_DOCS      96u   // os textos do agente em markdown, compostos e guardados
#define APP_ASSIST_INPUT_MAX 8000u // caracteres do pedido
#define APP_ASSIST_ATTACH    6u    // anexos de um pedido

// As bordas do balão que andam ao redimensionar (App_Assistant.resizing; os cantos, duas).
enum : u8 {
    APP_EDGE_LEFT = 1u << 0u,
    APP_EDGE_RIGHT = 1u << 1u,
    APP_EDGE_TOP = 1u << 2u,
    APP_EDGE_BOTTOM = 1u << 3u,
};

// Os cantos a que o balão compacto se prende (App_Assistant.dock).
enum : u8 {
    APP_DOCK_TOP_LEFT,
    APP_DOCK_TOP_RIGHT,
    APP_DOCK_BOTTOM_LEFT,
    APP_DOCK_BOTTOM_RIGHT,
};

// Um texto do agente composto pelo renderizador de documento (o markdown das notas).
typedef struct App_AssistDoc {
    i64 event;
    u64 len; // o tamanho do texto composto (o texto que chega aos pedaços recompõe)
    App_Doc *doc;
} App_AssistDoc;

// Um pedido pronto (app_assistant_propose): o balão mostra o cartão, e o dono envia ou desiste.
typedef struct App_AssistSuggestion {
    bool active;
    Str8 title;  // a pergunta: "Elaborar o plano de hoje?"
    Str8 text;   // o que o agente vai fazer
    Str8 action; // o botão de enviar: "Elaborar agora"
    Str8 prompt; // o pedido pronto
    App_IconId icon;
} App_AssistSuggestion;

// Um registro do agente que a tela viu (o tipo e o instante do registro, copiados): o que se pede
// sobre ele (desvincular, o modelo, o esforço, as permissões) não vale para outro agente que se
// registre antes de a gravação acontecer (Db_AgentSeen, conferido na transação).
typedef struct App_AgentSeen {
    Db_AgentKind kind;
    u8 at[32];
    u8 at_len;
} App_AgentSeen;

// Por que o teste pedido em Configurações não deu resultado (o painel diz e oferece repetir, sem
// reaproveitar o resultado de um teste anterior).
typedef enum : u8 {
    APP_TEST_ISSUE_NONE,
    APP_TEST_ISSUE_NOT_STARTED,  // o programa do agente não abriu
    APP_TEST_ISSUE_NOT_FINISHED, // não voltou em CONFIG_TEST_LIMIT_US
} App_TestIssue;

typedef struct App_Assistant {
    Arena *arena; // o registro e a conversa lidos (zerada a cada carga)
    bool loaded;
    // A falha da última leitura (vazia: leu bem). Antes da primeira leitura boa, o painel do agente
    // diz que não pôde ler, em vez de parecer que não há agente.
    u8 load_error[240];
    u8 load_error_len;
    bool due;      // reler no passo de dados
    bool peek_due; // conferir barato se a conversa mudou (outro processo gravou)
    Db_Agent agent;
    Db_AssistantView view;
    i64 seen;       // o retrato barato (db_assistant_peek) da última carga
    i64 spawned;    // o último turno que este app lançou (não lança duas vezes)
    u64 spawned_us; // quando: o que continua na fila 60 s depois não começou (vira erro)
    // O pedido de rodar a ferramenta à espera da plataforma (App_IO.agent_run.id) e o turno dele
    // (0: o teste do agente): se ele não começa, o turno vira erro (o teste, um aviso).
    u64 spawn_id;
    i64 spawn_turn;
    i64 watched; // o turno aberto que o app acompanha (para avisar quando terminar)
    // O maior pedido terminado que o app já viu, na conversa `announced_in`: os que terminam depois
    // disso avisam (os de outro processo também; os da história, ao abrir ou trocar de conversa,
    // não).
    i64 announced;
    i64 announced_in;
    bool unread;       // uma resposta chegou com o balão fechado
    i64 activity_turn; // o pedido com a atividade do agente aberta ("Ver atividade"); 0: nenhum
    // O botão chama atenção (app_assistant_call): um pedido pronto espera, e o clique no botão
    // abre o balão com ele. `calling_since_us` é o começo do chamado (os pulsos contam dele).
    bool calling;
    u64 calling_since_us;
    App_AssistDoc docs[APP_ASSIST_DOCS];
    bool docs_on; // os textos estão compostos (o balão à vista: app_assistant_docs)
    u32 doc_count;

    // O balão.
    bool open;
    bool expanded;
    bool card;         // o pedido pronto no balão (congelado enquanto ele fecha, para não trocar)
    bool focus_input;  // o foco vai ao campo no próximo quadro
    bool stick_bottom; // a conversa rola até o fim no próximo quadro
    f32 scroll_max;    // o fim da conversa no último quadro (px): ela acompanha quando ele anda
    bool news_below;   // chegou conteúdo com o dono lendo mais acima ("Resposta nova abaixo")
    // Em uso: o último clique foi no balão ou no botão. Usando o resto da tela, o balão fica mais
    // transparente; o ponteiro ou um clique de volta o trazem.
    bool engaged;
    bool revive;    // o botão apertado com o balão esmaecido: o clique o traz de volta, sem fechar
    bool had_focus; // o campo tinha o foco no quadro anterior (o arrasto o devolve)

    // O lugar do balão compacto: preso ao canto `dock` (APP_DOCK_*) da área à direita do menu e
    // acima do rodapé da tela, a `offset` dp das bordas desse canto. `moved` = false: o lugar
    // padrão, acima do botão. O dono arrasta pelo cabeçalho; solto perto de um canto, o balão vai
    // para ele numa mola (pos e vel em dp e dp/s, no espaço da janela).
    bool moved;
    bool dragging;
    bool settling;
    bool refocus; // o campo tinha o foco quando o arrasto começou
    u8 dock;
    V2 offset;
    bool drag_moved; // o arrasto andou (o clique no cabeçalho não conta como clique)
    V2 grab;         // o ponteiro dentro do balão quando o arrasto começou
    V2 press;        // o ponteiro quando o arrasto começou
    V2 pos;
    V2 vel;
    u64 step_us;       // o relógio do último passo do arrasto ou da mola
    u64 grip_click_us; // o último clique no cabeçalho (dois seguidos expandem ou reduzem)
    // O tamanho do balão compacto que o dono escolheu pelas bordas (dp; zero = o padrão) e o
    // redimensionar em curso: as bordas que andam (APP_EDGE_*), o retângulo e o ponteiro do começo.
    V2 size;
    u8 resizing;
    V2 resize_pos;
    V2 resize_size;
    V2 resize_mouse;
    UI_TextEdit input;
    Arena *attach_arena;
    Str8 attachments[APP_ASSIST_ATTACH];
    u32 attachment_count;
    u64 file_request; // o seletor de arquivo do anexo; 0 = nenhum

    // O pedido pronto de um botão da tela (app_assistant_propose).
    Arena *suggest_arena;
    App_AssistSuggestion suggestion;

    // Configurações: o teste em curso (a hora do pedido; o registro muda quando ele termina).
    bool testing;
    App_TestIssue test_issue; // o último pedido de teste que não deu resultado
    u64 tested_before;        // hash de agent.tested_at quando o teste foi pedido
    u64 testing_since_us;     // o teste que não volta desiste (configuracoes_agente.c)
    App_Combo model;
    App_Combo effort;
    App_Combo profile; // as permissões (restrito ou completo)

    // Os pedidos dos cliques, feitos antes do quadro seguinte (app_assistant_tick).
    Arena *pending_arena;
    Str8 send_text; // um pedido a enviar (em pending_arena); vazio: nenhum
    Str8 send_origin;
    bool send_draft; // o pedido é o do campo: gravado, o campo e os anexos esvaziam
    bool cancel;
    bool new_conversation;
    bool copy_prompt;
    bool test;
    bool unregister;
    // O registro que a confirmação do Desvincular mostrou: um agente que se registra de novo com
    // ela aberta não sai junto (db_agent_unregister_seen).
    App_AgentSeen unregister_seen;
    App_AgentSeen pick_seen; // o registro em que o modelo, o esforço ou o perfil foi escolhido
    bool set_defaults;
    Str8 pick_model; // em pending_arena
    Str8 pick_effort;
    bool set_profile;
    Db_AgentProfile pick_profile;
} App_Assistant;

#endif // APP_ASSISTENTE_H
