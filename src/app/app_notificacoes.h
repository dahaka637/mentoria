// app_notificacoes.h — o estado das notificações (app_notificacoes*.c; docs/arquitetura.md,
// "Notificações"): as vivas, de onde vêm (o sistema, como o aviso com "Desfazer", e os agentes,
// pelo banco), o tempo de cada uma, o lugar (a pilha de dentro, embaixo da janela, ou a de fora,
// sobre a área de trabalho) e a animação. Separado de app_internal.h como app_simulados.h.
#ifndef APP_NOTIFICACOES_H
#define APP_NOTIFICACOES_H

// Vivas ao mesmo tempo: as do banco são até 20 ativas por cargo e 20 sem cargo, que aparecem em
// todo cargo; mais o aviso do app e os do assistente (24 descartava alguma calada).
#define APP_NOTIF_MAX     64u
#define APP_NOTIF_VISIBLE 4u // cartões à vista por pilha; as outras esperam a vez, sem tempo correr

// O tipo: a cor, o ícone e a duração padrão (app_notificacoes.c, APP_NOTIF_KINDS).
typedef enum : u8 {
    APP_NOTIF_SUCCESS,
    APP_NOTIF_INFO,
    APP_NOTIF_WARNING,
    APP_NOTIF_ERROR,
    APP_NOTIF_PROCESSING, // o anel girando; a barra é o progresso ou o tempo estimado
    APP_NOTIF_KIND_COUNT
} App_NotifKind;

// Onde ela está: na pilha de dentro (a janela em foco) ou na de fora (a janela sem foco ou
// minimizada, com a plataforma sabendo mostrar a pilha de fora).
typedef enum : u8 {
    APP_NOTIF_INSIDE,
    APP_NOTIF_OUTSIDE,
} App_NotifPlace;

typedef enum : u8 {
    APP_NOTIF_WAITING,  // na fila (a pilha cheia): fora da vista, o tempo parado
    APP_NOTIF_ENTERING, // aparecendo (vis sobe até 1)
    APP_NOTIF_SHOWN,
    APP_NOTIF_MOVING,  // saindo de um lugar para aparecer no outro (vis desce até 0)
    APP_NOTIF_LEAVING, // saindo de vez (vis desce até 0; então sai da lista)
} App_NotifPhase;

// Por que ela saiu (o banco guarda: o agente lê o que o dono fez).
typedef enum : u8 {
    APP_NOTIF_END_NONE,
    APP_NOTIF_END_DISMISSED, // o dono fechou (o × ou o "Dispensar")
    APP_NOTIF_END_EXPIRED,   // o tempo dela acabou
    APP_NOTIF_END_ACTED,     // o dono clicou na ação
    APP_NOTIF_END_CLOSED, // quem criou fechou (o agente, ou o aviso do sistema trocado por outro)
} App_NotifEnd;

#define APP_NOTIF_TITLE_BYTES   320u  // 80 caracteres de até 4 bytes
#define APP_NOTIF_TEXT_BYTES    960u  // 240
#define APP_NOTIF_CONTEXT_BYTES 400u  // 100
#define APP_NOTIF_LABEL_BYTES   128u  // 32
#define APP_NOTIF_TARGET_BYTES  1000u // a chave do alvo da ação (o tamanho da chave do diário)

typedef struct App_Notif {
    i64 id;      // do banco (> 0) ou do sistema (< 0)
    i64 version; // do banco: muda quando o agente atualiza
    App_NotifKind kind;
    u16 title_len, text_len, context_len, label_len, target_len;
    u8 title[APP_NOTIF_TITLE_BYTES];
    u8 text[APP_NOTIF_TEXT_BYTES];
    u8 context[APP_NOTIF_CONTEXT_BYTES];
    u8 label[APP_NOTIF_LABEL_BYTES]; // o rótulo da ação; vazio = sem ação
    u8 target[APP_NOTIF_TARGET_BYTES];
    App_Screen screen;     // o destino da ação (como o "mostrar")
    App_SimuladoOpen what; // simulados: o cartão, o resultado ou a correção
    bool undo;             // a ação é o "Desfazer" da tela notice_undo_screen (o aviso do app)
    bool assistant;        // a ação abre o chat do assistente de IA (um pedido terminou longe)
    bool update;           // a ação abre a página da versão nova (app_atualizacao.c)
    i64 conversation;      // a conversa da resposta (o chat aberto pode ser outro: diz)
    App_IconId icon;       // o ícone do aviso do app (APP_ICON_COUNT: o do tipo)
    u32 duration_ms;       // 0 = fixa (até fechar)
    i32 progress;          // processamento: −1 = sem, 0 a 100
    u32 estimate_ms;       // processamento: 0 = sem estimativa
    u64 born_us;           // quando nasceu (relógio do app): o "Há 12 s"
    u64 updated_us;        // a última atualização: a estimativa conta daí
    u64 shown_us;          // o tempo à vista de verdade (pausa com o mouse, na fila, sem vista)
    u64 paused_us;         // o aviso do app: o tempo parado, que o prazo dele (e o do "Desfazer")
                           // também anda; o nascimento fica, e a idade continua certa
    App_NotifPhase phase;
    App_NotifPlace place;
    App_NotifEnd end;
    bool hovered;   // o mouse está no cartão (o tempo para)
    f32 vis;        // 0 a 1: a presença no lugar dela (entrada, saída, troca)
    f32 y;          // a posição na pilha (dp a partir da borda da pilha), animada
    f32 height;     // a altura do cartão no último desenho (dp; 0 = ainda não)
    bool placed;    // y já tem um valor (o primeiro quadro na pilha não anima de longe)
    bool settling;  // y ainda não chegou ao lugar dela na pilha
    u64 settled_us; // o último desenho dela (a posição anda o tempo desde então)
} App_Notif;

typedef struct App_Notifs {
    App_Notif items[APP_NOTIF_MAX]; // em ordem de chegada
    u32 count;
    i64 next_system; // o último id dado a um aviso do app (−1, −2, …)
    i64 system_id;   // o aviso do app à vista (0 = nenhum)
    u32 system_seq;  // o App.notice_seq que ele mostra
    u64 last_us;     // o último passo (o tempo de cada uma anda a diferença)
    f32 frame_ms;    // o tempo desde o passo anterior (ms; as posições das pilhas andam com ele)
    // O lugar: `away` é o que a plataforma disse no último quadro; a troca vale depois de uma folga
    // (um Alt+Tab rápido não faz os cartões pularem).
    bool away;
    u64 away_since_us;
    App_NotifPlace place;   // o lugar das que estão à vista agora
    bool overlay_available; // a plataforma sabe mostrar a pilha de fora
    bool attention;         // há notificação esperando o foco sem pilha de fora: peça atenção
    UI_State *overlay_ui;   // a interface da pilha de fora (a de dentro usa App.ui)
    f32 overlay_scale;      // px por dp na pilha de fora (a escala do monitor dela)
    f32 overlay_height;     // a altura útil da folha de fora (dp), que a plataforma informa
    bool activate;          // um clique na pilha de fora pediu o app na frente
    bool db_loaded;         // as do banco já foram lidas (as de antes da abertura, perdidas)
    bool db_due;            // o diário viu uma notificação nova ou mudada: reler as ativas
    u64 db_retry_us;        // a leitura que falhou tenta de novo a partir daqui
    // O instante da abertura (ISO), o mesmo em cada tentativa de perder as de antes: uma criada
    // durante uma trava do banco não vira "perdida".
    u8 opened[32];
    u32 opened_len;
    // As que saíram e cujo fim ainda espera a fila das gravações: a releitura não as traz de volta
    // (versão 0 = qualquer versão; o fim por tempo vale só para a versão vista). Cada uma sai da
    // lista quando o banco não a mostra mais ativa naquela versão.
    struct {
        i64 id, version;
    } ended[APP_NOTIF_MAX];
    u32 ended_count;
} App_Notifs;

#endif // APP_NOTIFICACOES_H
