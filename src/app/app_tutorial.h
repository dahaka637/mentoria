// app_tutorial.h — o estado dos tutoriais (app_tutorial.c, app_tutorial_desenho.c).
//
// Os passeios pelas telas de verdade, com um concurso de exemplo (um banco embutido, aberto só em
// memória: nada vai para o banco de quem usa; docs/arquitetura.md e docs/design-visual.md,
// "Tutoriais"): o da primeira abertura (as boas-vindas, os módulos e as Configurações) e um por
// módulo (App_TourChapter, app.h), aberto pela bússola no canto da tela ou pelo painel Tutoriais.

#ifndef APP_TUTORIAL_H
#define APP_TUTORIAL_H

// O que cada tela marca para o destaque do passeio (app_anchor_here): o retângulo do último
// quadro em que ela desenhou a âncora.
typedef enum : u8 {
    APP_ANCHOR_NONE,
    APP_ANCHOR_MENU,                 // os itens do menu
    APP_ANCHOR_CRONO_WEEK,           // a faixa da semana
    APP_ANCHOR_CRONO_DAY,            // os blocos do dia
    APP_ANCHOR_CRONO_BLOCK,          // o primeiro bloco do dia (o que o passeio abre)
    APP_ANCHOR_CRONO_TOPICS,         // as seções dele: os tópicos,
    APP_ANCHOR_CRONO_MATERIALS,      // os materiais
    APP_ANCHOR_CRONO_QUESTIONS,      // e as questões
    APP_ANCHOR_QUEST_SOLVE,          // a questão aberta no resolvedor
    APP_ANCHOR_MENU_ITEM,            // o item do menu da tela que a parada mostra
    APP_ANCHOR_CRONO_NOTES,          // as notas de revisão do bloco aberto
    APP_ANCHOR_CRONO_MATERIAL_CHECK, // a caixa de um material ainda não estudado do bloco
    APP_ANCHOR_QUEST_ALT,            // a alternativa certa da questão aberta (o cursor a escolhe)
    APP_ANCHOR_QUEST_ANSWER,         // o "Responder"
    APP_ANCHOR_NOTE_ROW,             // a primeira nota da lista
    APP_ANCHOR_NOTE_READING,         // a leitura de uma nota
    APP_ANCHOR_NOTE_PANEL,           // o painel da leitura (a revisão)
    APP_ANCHOR_NOTE_REVIEWED,        // o "Marcar como revisada"
    APP_ANCHOR_SIM_RESULT,           // o resultado de um simulado
    APP_ANCHOR_EVO_STAGES,           // as seções da Evolução (as metas: APP_ANCHOR_EVOLUCAO)
    APP_ANCHOR_EVO_RADARS,
    APP_ANCHOR_EVO_CONSISTENCY,
    APP_ANCHOR_EVO_ACCURACY,
    APP_ANCHOR_EVO_ACTIVITY,
    APP_ANCHOR_EVO_SCORES,
    APP_ANCHOR_EVO_PROGRESS,
    APP_ANCHOR_EVO_OBSERVATIONS,
    APP_ANCHOR_CONFIG_APPEARANCE, // o painel da aparência em Configurações
    APP_ANCHOR_FAB,               // a estrela do assistente
    APP_ANCHOR_CRONO_PREP,        // o aviso do dia por preparar
    APP_ANCHOR_CRONO_PREPARE,     // o botão "Preparar o dia" (id fixo)
    APP_ANCHOR_DISC_GRADE,        // a faixa da nota da discursiva corrigida
    APP_ANCHOR_DISC_MARKS,        // a resposta dela com os apontamentos
    APP_ANCHOR_CRONO_GO,          // o botão da bateria, da discursiva ou do simulado do bloco
    APP_ANCHOR_SIM_REVIEW,        // a revisão completa do simulado, embaixo do resultado
    APP_ANCHOR_CONFIG_ADD,        // o "Adicionar edital"
    APP_ANCHOR_CONFIG_QUEUE,      // os pedidos ao agente
    APP_ANCHOR_CHOOSER,           // a escolha entre o pré-edital e o pós-edital
    APP_ANCHOR_CHOOSER_PRE,       // o cartão do pré-edital
    APP_ANCHOR_CHOOSER_GO,        // o Continuar
    APP_ANCHOR_FORM_BODY,         // o corpo rolável do formulário do pedido
    APP_ANCHOR_FORM_EXAM,         // as partes dele: o PDF, o objetivo e as datas;
    APP_ANCHOR_FORM_TIME,         // os dias e o tempo;
    APP_ANCHOR_FORM_ROUTINE,      // a rotina
    APP_ANCHOR_FORM_GOAL_FIELD,   // os campos que o cursor preenche
    APP_ANCHOR_FORM_DATE_FIELD,
    APP_ANCHOR_FORM_DAY_FIELD,
    APP_ANCHOR_FORM_ROUTINE_FIELD,
    APP_ANCHOR_FORM_SEND,        // o "Enviar para a fila"
    APP_ANCHOR_EDITAL,           // o primeiro cartão de matéria
    APP_ANCHOR_NOTAS,            // a lista das notas
    APP_ANCHOR_QUESTOES,         // o começo da aba Questões
    APP_ANCHOR_MATERIAIS,        // a lista dos materiais
    APP_ANCHOR_SIMULADOS,        // a lista dos simulados
    APP_ANCHOR_EVOLUCAO,         // o topo da Evolução
    APP_ANCHOR_ASSISTANT,        // o balão do assistente
    APP_ANCHOR_CONFIG_AGENT,     // o painel do agente de IA em Configurações
    APP_ANCHOR_CONFIG_EDITAIS,   // o painel dos editais em Configurações
    APP_ANCHOR_CONFIG_TUTORIALS, // o painel dos tutoriais em Configurações
    APP_ANCHOR_AGENT_COPY,       // o "Copiar instruções de configuração" do painel do agente
    APP_ANCHOR_MATERIAL_ADD,     // o "Cadastrar material"
    APP_ANCHOR_CRONO_PROGRESS,   // o progresso do dia, no alto do Cronograma
    APP_ANCHOR_LIST_HEADER,      // o cabeçalho das listas (a busca e o progresso)
    APP_ANCHOR_EDITAL_FOOTER,    // o rodapé do Edital
    APP_ANCHOR_EDITAL_LEAF,      // o primeiro tópico à vista no Edital
    APP_ANCHOR_NOTE_STAR,        // a estrela da nota aberta
    APP_ANCHOR_QUEST_END,        // o fim de uma bateria
    APP_ANCHOR_MAT_ROW,          // o primeiro material à vista
    APP_ANCHOR_MAT_POPUP,        // o popup Cadastrar material
    APP_ANCHOR_SIM_CARD,         // o cartão aberto de um simulado por fazer
    APP_ANCHOR_COUNT
} App_Anchor;

// As bússolas (o tutorial de cada módulo, sob demanda) e o cartão de cada uma: o estado que fica de
// um tutorial para o outro.
typedef struct App_TourBeacons {
    bool loaded;     // as marcas de visto já lidas do banco de verdade
    bool forced;     // o headless: as bússolas aparecem sem o da primeira abertura visto
    u16 seen;        // um bit por tutorial (App_TourChapter): visto (configuracao.tutorial_visto*)
    u16 dismissed;   // "Agora não" (ou o tutorial deixado no meio): some até o app fechar
    u16 hinted;      // a dica ao lado da bússola já apareceu nesta abertura
    u8 hint_chapter; // a dica que aparece agora e desde quando
    u64 hint_at_us;
    bool card_open; // o cartão da bússola aberto
    u8 card_chapter;
    u8 shown_screen; // a tela em que ela aparece desde shown_at_us (a visita; APP_SCREEN_COUNT =
    u64 shown_at_us; // nenhuma): o brilho e o ponto de luz andam só no começo dela (app_attention)
    u8 start;        // 1 + o tutorial que o cartão ou o painel mandou começar; 0 = nenhum
} App_TourBeacons;

typedef struct App_Tutorial {
    bool active;
    u8 chapter;     // o tutorial em curso (App_TourChapter)
    u32 step;       // o passo atual (APP_TOUR_STEPS em app_tutorial.c)
    u32 shown_step; // o passo que o desenho mostra (troca junto do conteúdo)
    u8 pending;     // o pedido do balão ou do teclado (App_TourAction), aplicado fora do desenho
    bool leaving;   // o fim: a camada some e o tutorial acaba
    u64 left_at_us;
    u64 step_at_us; // quando o passo atual começou (o anel pulsa um pouco no começo)

    // O banco de exemplo (a apresentação) e o de verdade, que volta na configuração.
    Arena *arena; // a do banco de exemplo (o Db e as cópias); nula sem exemplo
    Db *demo;
    Db *real;
    bool on_demo;           // as telas leem o exemplo
    i64 demo_today;         // o dia que o exemplo trata como hoje (configuracao.tutorial_hoje)
    i64 real_seen;          // o diário do banco de verdade lido até aqui (volta na configuração)
    u32 block_index;        // o bloco do dia que a parada mostra (as âncoras dele se marcam)
    i64 block_day;          // o dia desse bloco (hoje, ou o que a parada mostra)
    i32 block_open;         // o bloco que o passeio abriu (e fecha ao sair dele); −1 = nenhum
    i64 block_open_day;     // o dia dele
    bool battery_open;      // o passeio abriu a bateria desse bloco no resolvedor
    bool note_open;         // o passeio abriu uma nota para a leitura
    bool sim_open;          // o passeio abriu o resultado de um simulado
    bool chat_open;         // o passeio abriu o balão do assistente
    bool disc_open;         // o passeio abriu uma discursiva
    bool click_prepare;     // o cursor clicou em "Preparar o dia" (o Cronograma consome no desenho)
    u8 chat_kind;           // o que o balão aberto mostra (App_TourDo: a conversa ou um pedido)
    bool chooser_open;      // o passeio abriu a escolha do "Adicionar edital"
    bool form_open;         // e o formulário do pedido
    bool queued;            // o pedido de exemplo já está na fila (do banco de exemplo)
    bool agent_off;         // o agente de exemplo desvinculado (a parada que ensina a conectar)
    u8 battery_kind;        // a bateria aberta: a do bloco (App_TourDo) ou a terminada
    bool mat_popup_open;    // o passeio abriu o Cadastrar material
    bool sim_card_open;     // e o cartão de um simulado por fazer
    App_Screen menu_screen; // a tela cujo item do menu fica em destaque; APP_SCREEN_COUNT = nenhuma

    // O cursor simulado (as paradas que mostram um clique): quando o roteiro da parada começou, os
    // cliques já feitos (um bit por passo) e onde o cursor está (dp).
    u64 script_at_us;
    u32 acted;
    V2 cursor;
    App_Screen real_screen;
    // O lugar de onde a pessoa saiu: o que estava aberto pela chave (a nota lida, o dia do
    // Cronograma), a rolagem da página (px) e o controle que tinha o foco (o botão do painel
    // Tutoriais), devolvidos quando o tutorial acaba e o banco de verdade voltou.
    u8 return_target[96];
    u16 return_target_len;
    f32 return_scroll;
    UI_Id return_focus;
    bool return_focus_visible;

    // O desenho: o último destaque achado (dp), o passo cuja âncora já foi trazida à vista e a
    // altura do balão no último quadro (dp; 0 = ainda não medido).
    Rect hole;
    bool dock_top; // o trilho em cima neste quadro (o destaque ocupa a parte de baixo)
    u32 scrolled;  // passo + 1
    f32 balloon_h;
    u32 balloon_step; // a parada (+ 1) em que balloon_h foi medida
    f32 card_h;       // o mesmo do cartão do meio
    u32 card_step;
    // O cartão numa janela baixa (os botões saíam da janela): 0 inteiro, 1 compacto (a marca menor
    // e os vãos menores, os pilares em duas colunas), 2 sem os pilares. Recomeça em 0 numa parada
    // nova ou num tamanho de janela novo.
    u8 card_level;
    f32 card_room_w, card_room_h;
    // A onda de chegada só quando o destaque muda de assunto (três paradas seguidas no mesmo painel
    // repetiam a onda): a parada que a decidiu (+1; 0 = nenhuma), se ela vem, e a âncora de antes.
    u32 pulse_step;
    bool pulse_on;
    App_Anchor pulse_anchor;

    // A cena do terminal (APP_TOUR_SCENE, app_tutorial_terminal.c): quando ela começa (o "Rever"
    // recomeça), a altura do painel no último quadro (dp; 0 = ainda não medido) e o nível dele
    // numa janela baixa (0 inteiro; 1 sem a introdução, só o passo atual explicado; 2 só o passo
    // atual), que recomeça em 0 numa parada nova ou num tamanho de janela novo.
    u64 scene_at_us;
    f32 scene_h;
    u32 scene_step;
    u8 scene_level;
    f32 scene_room_w, scene_room_h;

    // Os retângulos das âncoras: o id do nó de cada uma, marcado pela tela no quadro.
    UI_Id anchors[APP_ANCHOR_COUNT];
    f32 anchor_outset[APP_ANCHOR_COUNT]; // dp que o destaque soma em volta (o padding do nó)

    App_TourBeacons beacons;
} App_Tutorial;

#endif // APP_TUTORIAL_H
