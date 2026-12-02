// app_tutorial.c — os tutoriais: os passos de cada um, o banco de exemplo, o teclado, as transições
// e as bússolas (o desenho fica em app_tutorial_desenho.c; o estado, em app_tutorial.h).
//
// Um tutorial por módulo (App_TourChapter), sob demanda: a bússola no canto da tela oferece o dela
// até ele ser visto, e o painel Tutoriais, em Configurações, reabre qualquer um. Só o da primeira
// abertura aparece sozinho: as boas-vindas, os módulos e as Configurações inteiras, com ênfase em
// conectar o agente de IA; nada nele espera o agente nem o edital. Todos correm sobre um concurso
// de exemplo, um banco embutido (assets/tutorial/exemplo.db.z, feito por
// scripts/gerar_exemplo_tutorial.py) aberto só em memória: as telas leem dele, com o "hoje" dele,
// enquanto o tutorial dura. Nada do exemplo chega ao banco de quem usa; o que fica são as marcas de
// visto (configuracao.tutorial_visto e tutorial_visto.<módulo>).

static const u8 APP_TOUR_EXAMPLE[] = {
#embed "../../assets/tutorial/exemplo.db.z"
};

typedef enum : u8 {
    APP_TOUR_CARD,   // um cartão no meio da janela, sem destaque (as boas-vindas, o fim)
    APP_TOUR_SPOT,   // o destaque sobre uma âncora da tela, com o balão
    APP_TOUR_SCENE,  // a cena do terminal, sem destaque: o Claude Code recebendo as instruções, com
                     // os tópicos da parada como os passos ao lado (app_tutorial_terminal.c)
    APP_TOUR_AGENTS, // o cartão do meio com os três agentes, a marca de cada um e o site oficial
                     // para baixar (tour_agents, app_tutorial_desenho.c)
} App_TourKind;

typedef enum : u8 {
    APP_TOUR_SHOW, // sobre o exemplo
    APP_TOUR_REAL, // no banco de verdade (o fim do da primeira abertura)
} App_TourPart;

typedef enum : u8 {
    APP_TOUR_DO_NONE,
    APP_TOUR_DO_BLOCK,   // um bloco do dia aberto (App_TourStep.block)
    APP_TOUR_DO_BATTERY, // a bateria do primeiro bloco aberta no resolvedor (uma questão)
    APP_TOUR_DO_NOTE,    // a primeira nota da lista aberta na leitura
    APP_TOUR_DO_SIM,     // o resultado do simulado entregue
    APP_TOUR_DO_CHAT,    // o balão do assistente aberto, com a conversa
    APP_TOUR_DO_DISC,    // a discursiva dissertativa do bloco aberta, com a correção
    APP_TOUR_DO_CHOOSER, // a escolha do "Adicionar edital" aberta
    APP_TOUR_DO_FORM,    // o formulário do pré-edital aberto, com o que as paradas antes escreveram
    APP_TOUR_DO_QUEUED,  // o pedido de exemplo na fila do agente
    APP_TOUR_DO_ANALYZE, // o balão com o pedido de análise do edital
    APP_TOUR_DO_PREPARE, // o balão com o pedido de preparar o dia (o do Cronograma)
    APP_TOUR_DO_AGENT_OFF,   // o agente de exemplo desvinculado (as paradas que ensinam a conectar)
    APP_TOUR_DO_BATTERY_END, // uma bateria terminada, no fim dela (o resumo)
    APP_TOUR_DO_MAT_POPUP,   // o Cadastrar material aberto
    APP_TOUR_DO_SIM_CARD,    // o cartão de um simulado por fazer aberto na lista
} App_TourDo;

// O que o cursor simulado faz quando clica (as ações de verdade, no banco de exemplo).
typedef enum : u8 {
    APP_TOUR_ACT_NONE,     // só o clique (a parada seguinte abre o que ele abriria)
    APP_TOUR_ACT_STUDIED,  // marca como estudado o material que falta no bloco
    APP_TOUR_ACT_PICK,     // escolhe a alternativa certa da questão aberta
    APP_TOUR_ACT_ANSWER,   // responde
    APP_TOUR_ACT_NOTE,     // abre a primeira nota da lista
    APP_TOUR_ACT_REVIEWED, // marca a nota aberta como revisada
    APP_TOUR_ACT_CHAT,     // abre o balão do assistente
    APP_TOUR_ACT_PREPARE,  // "Pedir preparação" (o pedido pronto no assistente)
    APP_TOUR_ACT_ADD,      // "Adicionar edital": abre a escolha
    APP_TOUR_ACT_PRE,      // marca o pré-edital
    APP_TOUR_ACT_CONTINUE, // o Continuar: o formulário do pré-edital no lugar da escolha
    APP_TOUR_ACT_TYPE,     // escreve no campo o texto do passo (App_TourBeat.type)
    APP_TOUR_ACT_SATURDAY, // marca o sábado entre os dias de estudo
    APP_TOUR_ACT_SEND,     // "Enviar para a fila"
    APP_TOUR_ACT_FAVORITE, // a estrela da nota aberta
    APP_TOUR_ACT_MAT_ADD,  // "Cadastrar material": abre o popup
} App_TourAct;

// Um passo do cursor: ir até a âncora e clicar nela (e, nos campos, escrever `type`).
typedef struct App_TourBeat {
    App_Anchor target;
    App_TourAct act;
    Str8 type;
} App_TourBeat;

#define APP_TOUR_BEATS_MAX 3u

typedef struct App_TourPoint {
    App_IconId icon;
    Str8 title;
    Str8 text;
} App_TourPoint;

typedef struct App_TourStep {
    u16 chapters; // os tutoriais que passam por ela (um bit por App_TourChapter)
    App_TourKind kind;
    App_TourPart part;
    App_Screen screen;
    App_Anchor anchor;
    App_IconId icon;
    Str8 kicker; // o nome da parada, em cima do título
    Str8 title;
    Str8 text;
    App_TourPoint points[7];
    u32 point_count;
    App_TourDo action;                      // o que a parada abre na tela
    u8 block;                               // o bloco do dia que ela mostra (0 = o primeiro)
    i8 day;                                 // o dia do Cronograma que ela mostra, a partir de hoje
    App_TourBeat beats[APP_TOUR_BEATS_MAX]; // o que o cursor simulado faz, na ordem
    u32 beat_count;
    bool auto_next; // depois do último clique, a parada seguinte vem sozinha (ela explica o
                    // resultado)
    bool on_next;   // o cursor espera o "Entendi": clica (o clique que leva adiante) e a parada
                    // seguinte vem sozinha
    bool emphasis; // a parada em destaque (o agente de IA, na primeira abertura): o sálvia no balão
                   // e no destaque
    Str8 next; // o rótulo do botão que solta o cursor (on_next): o que ele vai fazer ("Adicionar
               // edital"); vazio, "Mostrar" (o "Entendi" escondia ações diferentes)
} App_TourStep;

// Os passos do cursor: um clique na âncora, ou um clique num campo e o texto escrito nele.
#define APP_TOUR_CLICK(anchor_id, act_id) {.target = (anchor_id), .act = (act_id)}
#define APP_TOUR_WRITE(anchor_id, text) \
    {.target = (anchor_id), .act = APP_TOUR_ACT_TYPE, .type = APP_STR8_INIT(text)}

#define APP_TOUR_POINT(icon_id, title_text, body) \
    {.icon = (icon_id), .title = APP_STR8_INIT(title_text), .text = APP_STR8_INIT(body)}

// Os tutoriais de uma parada: APP_TOUR_IN(CRONOGRAMA) | APP_TOUR_IN(QUESTOES).
#define APP_TOUR_IN(chapter) (1u << APP_TOUR_##chapter) // sem sinal: as máscaras dos tutoriais

// Uma parada de destaque: a tela, a âncora, o ícone, o nome, o título e o texto.
#define APP_TOUR_SPOT(screen_id, anchor_id, icon_id, kicker_text, title_text, body)              \
    .kind = APP_TOUR_SPOT, .part = APP_TOUR_SHOW, .screen = (screen_id), .anchor = (anchor_id),  \
    .icon = (icon_id), .kicker = APP_STR8_INIT(kicker_text), .title = APP_STR8_INIT(title_text), \
    .text = APP_STR8_INIT(body)

// Os passos da cena do terminal que mudam com o sistema: onde se abre o terminal e a tecla de colar
// (no terminal do Linux, Ctrl+Shift+V; a cena mostra as mesmas teclas).
#ifdef _WIN32
#    define APP_TOUR_TERM_OPEN  "Abra o Terminal pelo menu Iniciar, digite claude e tecle Enter."
#    define APP_TOUR_TERM_PASTE "Cole com Ctrl+V e tecle Enter. O texto colado aparece resumido."
#else
#    define APP_TOUR_TERM_OPEN "Abra o terminal do sistema, digite claude e tecle Enter."
#    define APP_TOUR_TERM_PASTE \
        "Cole com Ctrl+Shift+V e tecle Enter. O texto colado aparece resumido."
#endif

// Onde baixar o agente, logo no começo ("bem no início, logo após a tela de boas-vindas"): na
// primeira abertura, depois das boas-vindas, sobre o Cronograma; no tutorial de Configurações, a
// primeira parada.
#define APP_TOUR_AGENTS_STEP(chapter, screen_id)                                                \
    {                                                                                           \
        .chapters = APP_TOUR_IN(chapter),                                                       \
        .kind = APP_TOUR_AGENTS,                                                                \
        .part = APP_TOUR_SHOW,                                                                  \
        .screen = (screen_id),                                                                  \
        .icon = APP_ICON_EXTERNAL,                                                              \
        .kicker = APP_STR8_INIT("O mais importante"),                                           \
        .title = APP_STR8_INIT("Ainda não tem um agente?"),                                     \
        .text = APP_STR8_INIT("Escolha um dos três, baixe pelo site oficial e entre com a sua " \
                              "conta. Já tem um instalado? É só continuar."),                   \
        .emphasis = true,                                                                       \
    }

// As paradas, na ordem em que os tutoriais passam por elas (cada um pula as que não são dele).
static const App_TourStep APP_TOUR_STEPS[] = {
    // ---- A primeira abertura: as boas-vindas e os módulos (depois, as Configurações) ----
    {
        .chapters = APP_TOUR_IN(INICIO),
        .kind = APP_TOUR_CARD,
        .part = APP_TOUR_SHOW,
        .screen = APP_SCREEN_CRONOGRAMA,
        .title = APP_STR8_INIT("Bem-vindo ao MentorIA"),
        .text =
            APP_STR8_INIT("Um agente de IA monta o seu plano, prepara cada dia e corrige as suas "
                          "respostas. A seguir, com dados de exemplo: os módulos, como conectar o "
                          "agente e como adicionar um edital."),
        .points =
            {
                APP_TOUR_POINT(APP_ICON_CALENDAR_DAYS, "Cronograma", "O que estudar em cada dia."),
                APP_TOUR_POINT(APP_ICON_FILE_LINES, "Edital",
                               "Os tópicos da prova e o seu progresso em cada um."),
                APP_TOUR_POINT(APP_ICON_RECTANGLE_LIST, "Questões e simulados",
                               "Treino no estilo da banca."),
                APP_TOUR_POINT(APP_ICON_WAND, "Agente de IA",
                               "Monta o plano e corrige as suas respostas."),
            },
        .point_count = 4,
    },
    APP_TOUR_AGENTS_STEP(INICIO, APP_SCREEN_CRONOGRAMA),
    {
        .chapters = APP_TOUR_IN(INICIO),
        APP_TOUR_SPOT(
            APP_SCREEN_CRONOGRAMA, APP_ANCHOR_MENU, APP_ICON_LAYER_GROUP, "Menu", "Módulos",
            "Cada módulo fica a um clique no menu. A bússola no canto superior direito abre um "
            "tour completo por todos eles, com dados de exemplo."),
        .points =
            {
                APP_TOUR_POINT(APP_ICON_CALENDAR_DAYS, "Cronograma", "plano do dia"),
                APP_TOUR_POINT(APP_ICON_FILE_LINES, "Edital", "conteúdo da prova"),
                APP_TOUR_POINT(APP_ICON_PEN_TO_SQUARE, "Notas", "resumos"),
                APP_TOUR_POINT(APP_ICON_RECTANGLE_LIST, "Questões", "treino por tópico"),
                APP_TOUR_POINT(APP_ICON_FOLDER_OPEN, "Materiais", "PDFs, vídeos e links"),
                APP_TOUR_POINT(APP_ICON_CLIPBOARD, "Simulados", "provas com tempo"),
                APP_TOUR_POINT(APP_ICON_CHART_LINE, "Evolução", "desempenho"),
            },
        .point_count = 7,
    },

    // ---- Cronograma (e as questões, as discursivas e os simulados que ele abre) ----
    {.chapters = APP_TOUR_IN(CRONOGRAMA),
     APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_WEEK, APP_ICON_CALENDAR_DAYS,
                   "Cronograma", "Semana",
                   "Cada dia tem um plano. A barra embaixo da data mostra quanto do dia já foi "
                   "feito, e o visto, o dia completo. As setas nas pontas mudam de semana.")},
    {.chapters = APP_TOUR_IN(CRONOGRAMA),
     APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_DAY, APP_ICON_LIST_CHECK, "Cronograma",
                   "Blocos do dia",
                   "O agente divide o dia em blocos, cada um com um tema e o tempo previsto; a "
                   "etiqueta à direita mostra quanto de cada um já foi feito, e o alto da página, "
                   "quanto do dia.")},
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_BLOCK, APP_ICON_BOOK_OPEN,
                      "Cronograma", "Um bloco por dentro",
                      "Clique num bloco para abri-lo. Por dentro fica o que estudar, na ordem: os "
                      "tópicos do edital (um clique leva ao tópico no Edital), os materiais, as "
                      "questões e os objetivos."),
        .action = APP_TOUR_DO_BLOCK,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_MATERIALS, APP_ICON_FOLDER_OPEN,
                      "Bloco", "Materiais",
                      "O que ler ou assistir para esses tópicos, com o tempo de cada um. Abra o "
                      "material e, ao terminar, marque a caixa: o material fica estudado e o tempo "
                      "dele entra no seu total."),
        .action = APP_TOUR_DO_BLOCK,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_CRONO_MATERIAL_CHECK, APP_TOUR_ACT_STUDIED)},
        .beat_count = 1,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_QUESTIONS, APP_ICON_RECTANGLE_LIST,
                      "Bloco", "Questões",
                      "A bateria do bloco, com questões sobre os mesmos tópicos. O bloco termina "
                      "quando tudo o que ele pede está feito: os materiais, a bateria e os "
                      "objetivos."),
        .action = APP_TOUR_DO_BLOCK,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_CRONO_GO, APP_TOUR_ACT_NONE)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Abrir a bateria"),
    },
    {.chapters = APP_TOUR_IN(QUESTOES),
     APP_TOUR_SPOT(APP_SCREEN_QUESTOES, APP_ANCHOR_QUESTOES, APP_ICON_RECTANGLE_LIST, "Questões",
                   "O acervo",
                   "Todas as questões do agente, por matéria e por tópico, com quantas você já "
                   "respondeu e o seu acerto. Abra um tópico para treinar só ele. As discursivas "
                   "também ficam aqui.")},
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA) | APP_TOUR_IN(QUESTOES),
        APP_TOUR_SPOT(
            APP_SCREEN_QUESTOES, APP_ANCHOR_QUEST_SOLVE, APP_ICON_RECTANGLE_LIST, "Questões",
            "Resolvendo",
            "A bateria abre aqui, uma questão por vez. Escolha uma alternativa e confirme "
            "em Responder."),
        .action = APP_TOUR_DO_BATTERY,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_QUEST_ALT, APP_TOUR_ACT_PICK),
                  APP_TOUR_CLICK(APP_ANCHOR_QUEST_ANSWER, APP_TOUR_ACT_ANSWER)},
        .beat_count = 2,
        .auto_next = true,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA) | APP_TOUR_IN(QUESTOES),
        APP_TOUR_SPOT(APP_SCREEN_QUESTOES, APP_ANCHOR_QUEST_SOLVE, APP_ICON_CIRCLE_CHECK,
                      "Questões", "A correção",
                      "Depois de responder, a correção mostra a alternativa certa e o porquê de "
                      "cada uma. A dificuldade que você sentiu e a bandeira, para rever depois, "
                      "ficam no alto da questão."),
        .action = APP_TOUR_DO_BATTERY,
    },
    {
        .chapters = APP_TOUR_IN(QUESTOES),
        APP_TOUR_SPOT(APP_SCREEN_QUESTOES, APP_ANCHOR_QUEST_END, APP_ICON_FLAG_CHECKERED,
                      "Questões", "O fim da bateria",
                      "Respondidas todas, a bateria fecha com o resumo: o acerto, o tempo e como "
                      "foi em cada tópico, com os botões para rever as erradas e as marcadas."),
        .action = APP_TOUR_DO_BATTERY_END,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_NOTES, APP_ICON_ARROWS_ROTATE,
                      "Cronograma", "Revisão",
                      "Os blocos de revisão trazem as notas dos tópicos já estudados, no dia certo "
                      "de rever. Leia a nota e marque como revisada: a próxima revisão fica mais "
                      "espaçada."),
        .action = APP_TOUR_DO_BLOCK,
        .block = 2,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(
            APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_BLOCK, APP_ICON_PEN_NIB, "Cronograma",
            "Discursivas",
            "Nos blocos de discursiva você escreve na folha do app, com o limite de linhas "
            "da banca. A resposta curta é conferida na hora; a dissertativa, o agente "
            "corrige."),
        .action = APP_TOUR_DO_BLOCK,
        .block = 1,
        .day = -1,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_CRONO_GO, APP_TOUR_ACT_NONE)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Abrir a discursiva"),
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA) | APP_TOUR_IN(QUESTOES),
        APP_TOUR_SPOT(APP_SCREEN_QUESTOES, APP_ANCHOR_DISC_GRADE, APP_ICON_CHART_COLUMN,
                      "Discursivas", "A nota da correção",
                      "O agente corrige como a banca: a nota de cada critério, com o que valeu "
                      "ponto e o que faltou, e um resumo da resposta."),
        .action = APP_TOUR_DO_DISC,
        .block = 1,
        .day = -1,
    },
    {
        // Os apontamentos ficam no tutorial de Questões (o do Cronograma ensina o dia; o detalhe de
        // cada correção é do módulo dela).
        .chapters = APP_TOUR_IN(QUESTOES),
        APP_TOUR_SPOT(APP_SCREEN_QUESTOES, APP_ANCHOR_DISC_MARKS, APP_ICON_HIGHLIGHTER,
                      "Discursivas", "Os apontamentos",
                      "Cada trecho grifado na sua resposta tem um comentário do agente ao lado: o "
                      "que está certo, o que falta e como escrever melhor."),
        .action = APP_TOUR_DO_DISC,
        .block = 1,
        .day = -1,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_BLOCK, APP_ICON_CLIPBOARD,
                      "Cronograma", "Dia de simulado",
                      "No dia de simulado, o bloco é a prova inteira, no formato e no tempo da "
                      "banca: o botão dele abre a prova. Depois de entregue, ele mostra a nota e "
                      "leva ao resultado, que o tutorial de Simulados mostra por dentro."),
        .action = APP_TOUR_DO_BLOCK,
        .day = -3,
    },
    {.chapters = APP_TOUR_IN(SIMULADOS),
     APP_TOUR_SPOT(APP_SCREEN_SIMULADOS, APP_ANCHOR_SIMULADOS, APP_ICON_CLIPBOARD, "Simulados",
                   "Provas com tempo",
                   "Os simulados que o agente prepara, no formato da banca: os que você já fez, "
                   "com a nota, e os próximos. Ao lado, a sua meta, que você ajusta, e a nota "
                   "mínima do concurso.")},
    {
        .chapters = APP_TOUR_IN(SIMULADOS),
        APP_TOUR_SPOT(APP_SCREEN_SIMULADOS, APP_ANCHOR_SIM_CARD, APP_ICON_CLOCK, "Simulados",
                      "Um simulado por dentro",
                      "O cartão de um simulado por fazer mostra as questões, o tempo e a data "
                      "prevista. Ao começar, a prova corre no relógio, numa página só; dá para "
                      "pausar e continuar depois, e no fim você entrega."),
        .action = APP_TOUR_DO_SIM_CARD,
    },
    {
        .chapters = APP_TOUR_IN(SIMULADOS),
        APP_TOUR_SPOT(APP_SCREEN_SIMULADOS, APP_ANCHOR_SIM_RESULT, APP_ICON_TROPHY, "Simulados",
                      "O resultado",
                      "Ao entregar, a nota, o gabarito final e o acerto em cada matéria, com a "
                      "sua meta ao lado. Com discursivas por corrigir, a nota é parcial até o "
                      "agente corrigir."),
        .action = APP_TOUR_DO_SIM,
    },
    {
        .chapters = APP_TOUR_IN(SIMULADOS),
        APP_TOUR_SPOT(APP_SCREEN_SIMULADOS, APP_ANCHOR_SIM_REVIEW, APP_ICON_CIRCLE_CHECK,
                      "Simulados", "A correção",
                      "Embaixo do resultado, a revisão de todas as questões: a sua resposta, a "
                      "certa e a explicação de cada alternativa."),
        .action = APP_TOUR_DO_SIM,
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_CRONO_PREP, APP_ICON_WAND, "Cronograma",
                      "Pedir preparação",
                      "Os próximos dias já têm os blocos, mas o material e as questões o agente "
                      "prepara perto da hora. Enquanto faltar algo, o aviso diz o quê, e Pedir "
                      "preparação faz o pedido ao agente."),
        .day = 1,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_CRONO_PREPARE, APP_TOUR_ACT_PREPARE)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Pedir a preparação"),
    },
    {
        .chapters = APP_TOUR_IN(CRONOGRAMA),
        APP_TOUR_SPOT(APP_SCREEN_CRONOGRAMA, APP_ANCHOR_ASSISTANT, APP_ICON_WAND, "Cronograma",
                      "O pedido pronto",
                      "O pedido vem escrito: confira e envie, e o agente prepara o dia. Se você "
                      "terminar o dia antes, o seguinte mostra Antecipar o dia, que traz o plano "
                      "dele para hoje."),
        .action = APP_TOUR_DO_PREPARE,
        .day = 1,
    },

    // ---- Edital ----
    {.chapters = APP_TOUR_IN(EDITAL),
     APP_TOUR_SPOT(APP_SCREEN_EDITAL, APP_ANCHOR_EDITAL, APP_ICON_FILE_LINES, "Edital",
                   "Matérias e tópicos",
                   "Cada matéria é um cartão, com a barra do quanto já foi concluído. Aberto, ele "
                   "mostra os assuntos e, dentro deles, os tópicos do edital.")},
    {.chapters = APP_TOUR_IN(EDITAL),
     APP_TOUR_SPOT(APP_SCREEN_EDITAL, APP_ANCHOR_EDITAL_LEAF, APP_ICON_LIST_CHECK, "Edital",
                   "Um tópico",
                   "A linha do tópico mostra se você já o estudou e revisou, quantas questões fez "
                   "dele e o seu acerto. O botão direito abre as notas, os materiais e as questões "
                   "dele.")},
    {.chapters = APP_TOUR_IN(EDITAL),
     APP_TOUR_SPOT(APP_SCREEN_EDITAL, APP_ANCHOR_LIST_HEADER, APP_ICON_CHART_COLUMN, "Edital",
                   "O seu progresso",
                   "No alto, quantos tópicos do edital você já concluiu. A busca acha qualquer "
                   "tópico pelo nome.")},
    // O estudado é do agente: o passo diz quem marca e o que é o meio do caminho de um tópico em
    // partes.
    {.chapters = APP_TOUR_IN(EDITAL),
     APP_TOUR_SPOT(APP_SCREEN_EDITAL, APP_ANCHOR_EDITAL, APP_ICON_CIRCLE_HALF, "Edital",
                   "Quem marca o estudado",
                   "O agente marca os tópicos que você estudou. Um tópico longo pode ir em partes, "
                   "uma por bloco: no meio do caminho, ele aparece Em progresso, com as partes já "
                   "estudadas (2/5). Para corrigir uma marca, peça ao agente no assistente.")},
    {.chapters = APP_TOUR_IN(EDITAL),
     APP_TOUR_SPOT(
         APP_SCREEN_EDITAL, APP_ANCHOR_EDITAL_FOOTER, APP_ICON_TROPHY, "Edital", "O rodapé",
         "Embaixo, a data da prova, quantas questões ela tem e a nota mínima. A chave "
         "Mostrar desempenho mostra ou esconde as colunas das questões e do acerto.")}, // ----
                                                                                        // Notas
                                                                                        // ----
    {.chapters = APP_TOUR_IN(NOTAS),
     APP_TOUR_SPOT(APP_SCREEN_NOTAS, APP_ANCHOR_LIST_HEADER, APP_ICON_PEN_TO_SQUARE, "Notas",
                   "Busca e filtros",
                   "Busque uma nota pelo nome, filtre por matéria e veja só as favoritas, as que "
                   "faltam revisar ou as já revisadas. À direita, quanto das notas você já "
                   "revisou.")},
    {
        .chapters = APP_TOUR_IN(NOTAS),
        APP_TOUR_SPOT(APP_SCREEN_NOTAS, APP_ANCHOR_NOTAS, APP_ICON_PEN_TO_SQUARE, "Notas",
                      "Resumos",
                      "O agente escreve um resumo para cada assunto importante, separado por "
                      "matéria. A barra mostra quantas notas você já revisou."),
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_NOTE_ROW, APP_TOUR_ACT_NOTE)},
        .beat_count = 1,
        .on_next = true,
    },
    {
        .chapters = APP_TOUR_IN(NOTAS),
        APP_TOUR_SPOT(APP_SCREEN_NOTAS, APP_ANCHOR_NOTE_READING, APP_ICON_BOOK_OPEN, "Notas",
                      "A leitura",
                      "A nota abre para ler, com o sumário ao lado. Tabelas, esquemas e fórmulas "
                      "aparecem como no papel."),
        .action = APP_TOUR_DO_NOTE,
    },
    {
        .chapters = APP_TOUR_IN(NOTAS),
        APP_TOUR_SPOT(APP_SCREEN_NOTAS, APP_ANCHOR_NOTE_PANEL, APP_ICON_CIRCLE_CHECK, "Notas",
                      "Revisada",
                      "Ao terminar a leitura, marque a nota como revisada. O painel guarda as "
                      "revisões e as versões da nota."),
        .action = APP_TOUR_DO_NOTE,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_NOTE_REVIEWED, APP_TOUR_ACT_REVIEWED)},
        .beat_count = 1,
    },
    {
        .chapters = APP_TOUR_IN(NOTAS),
        APP_TOUR_SPOT(APP_SCREEN_NOTAS, APP_ANCHOR_NOTE_STAR, APP_ICON_BOOKMARK, "Notas",
                      "Favorita",
                      "A estrela guarda a nota entre as favoritas, para achar rápido pelo filtro."),
        .action = APP_TOUR_DO_NOTE,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_NOTE_STAR, APP_TOUR_ACT_FAVORITE)},
        .beat_count = 1,
    },

    // ---- Materiais ----
    {.chapters = APP_TOUR_IN(MATERIAIS),
     APP_TOUR_SPOT(APP_SCREEN_MATERIAIS, APP_ANCHOR_MATERIAIS, APP_ICON_FOLDER_OPEN, "Materiais",
                   "PDFs, vídeos e links",
                   "Todos os materiais de estudo, separados por matéria e por tópico do edital.")},
    {.chapters = APP_TOUR_IN(MATERIAIS),
     APP_TOUR_SPOT(APP_SCREEN_MATERIAIS, APP_ANCHOR_MAT_ROW, APP_ICON_FILE_LINES, "Materiais",
                   "Um material",
                   "Cada linha mostra o tipo, o tempo previsto e de onde ele vem. Acessar abre o "
                   "link ou o arquivo, e a caixa marca como estudado: o tempo dele entra no seu "
                   "total.")},
    {.chapters = APP_TOUR_IN(MATERIAIS),
     APP_TOUR_SPOT(APP_SCREEN_MATERIAIS, APP_ANCHOR_LIST_HEADER, APP_ICON_CHART_COLUMN, "Materiais",
                   "Busca e progresso",
                   "Busque um material pelo nome. À direita, quantos você já estudou.")},
    {
        .chapters = APP_TOUR_IN(MATERIAIS),
        APP_TOUR_SPOT(APP_SCREEN_MATERIAIS, APP_ANCHOR_MATERIAL_ADD, APP_ICON_PLUS, "Materiais",
                      "Os seus materiais",
                      "Os seus materiais entram por aqui e ficam junto dos que o agente indica."),
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_MATERIAL_ADD, APP_TOUR_ACT_MAT_ADD)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Abrir o cadastro"),
    },
    {
        .chapters = APP_TOUR_IN(MATERIAIS),
        APP_TOUR_SPOT(APP_SCREEN_MATERIAIS, APP_ANCHOR_MAT_POPUP, APP_ICON_PLUS, "Materiais",
                      "O cadastro",
                      "Escolha o tipo, cole o link ou escolha o arquivo, dê um nome e ligue a um "
                      "tópico do edital. A duração e a descrição são opcionais."),
        .action = APP_TOUR_DO_MAT_POPUP,
    },

    // ---- Evolução ----
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVOLUCAO, APP_ICON_CHART_LINE, "Evolução",
                   "Os números",
                   "O que você já fez (horas, questões, tópicos, notas revisadas e simulados), "
                   "cada número sobre a sua meta: a barra mostra quanto dela já foi.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_STAGES, APP_ICON_FLAG_CHECKERED, "Evolução",
                   "Etapas da preparação",
                   "A fase em que você está, destacada, entre o planejamento, o estudo teórico, a "
                   "revisão, os simulados e a revisão final. O agente a atualiza.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_RADARS, APP_ICON_BULLSEYE, "Evolução",
                   "Matéria por matéria",
                   "À esquerda, quanto de cada matéria você já estudou; à direita, o seu acerto "
                   "em cada uma no último simulado. Sem questões numa matéria, o acerto não "
                   "aparece: não é zero.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_CONSISTENCY, APP_ICON_FIRE, "Evolução",
                   "Consistência",
                   "Cada quadrado é um dia. Quanto mais forte, mais você estudou e mais do plano "
                   "cumpriu. Ao lado, a sequência de dias seguidos de estudo; mais abaixo, a "
                   "atividade mostra o volume de cada dia.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_ACCURACY, APP_ICON_TREND_UP, "Evolução",
                   "Acerto ao longo do tempo",
                   "Como o seu acerto nas questões muda de semana para semana, em cada matéria, "
                   "na primeira vez que você responde cada questão.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_SCORES, APP_ICON_TROPHY, "Evolução",
                   "Notas dos simulados",
                   "A nota de cada simulado entregue, de 0 a 10, com a melhor e a diferença para "
                   "o anterior. Uma nota parcial (discursivas por corrigir) é dita como parcial.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_PROGRESS, APP_ICON_LIST_CHECK, "Evolução",
                   "Progresso por matéria",
                   "Para cada matéria, quanto do edital já foi estudado, revisado e resolvido em "
                   "questões: a cobertura, que não é o acerto dos simulados lá de cima.")},
    {.chapters = APP_TOUR_IN(EVOLUCAO),
     APP_TOUR_SPOT(APP_SCREEN_EVOLUCAO, APP_ANCHOR_EVO_OBSERVATIONS, APP_ICON_ROBOT, "Evolução",
                   "Observações do agente",
                   "O que o agente percebeu no seu estudo: a situação, os avanços, os pontos de "
                   "atenção e o que ele recomenda, com a data da análise. Os números da página "
                   "mostram de onde veio cada observação.")},

    // ---- Configurações (também na primeira abertura) ----
    APP_TOUR_AGENTS_STEP(CONFIGURACOES, APP_SCREEN_CONFIGURACOES),
    {.chapters = APP_TOUR_IN(CONFIGURACOES),
     APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_APPEARANCE, APP_ICON_DISPLAY,
                   "Configurações", "Aparência",
                   "O tema claro ou escuro, o tamanho da interface e a opção de reduzir as "
                   "animações.")},
    {
        // A primeira abertura junta o agente e como conectar numa parada (as duas e o painel
        // embaixo diziam o mesmo três vezes); o tutorial de Configurações tem as duas.
        .chapters = APP_TOUR_IN(INICIO),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_AGENT, APP_ICON_WAND,
                      "O mais importante", "Conectar o agente",
                      "Para conversar com o agente pelo app, instale um destes programas no seu "
                      "computador e entre na sua conta: o Claude Code, o Codex ou o Gemini CLI. "
                      "Depois, copie as instruções de configuração e cole nele."),
        .points =
            {
                APP_TOUR_POINT(APP_ICON_CIRCLE_CHECK_REGULAR, "Instale um deles e faça o login",
                               ""),
                APP_TOUR_POINT(APP_ICON_COPY, "Copie as instruções de configuração", ""),
                APP_TOUR_POINT(APP_ICON_WAND, "Cole no agente e aguarde a configuração", ""),
            },
        .point_count = 3,
        .action = APP_TOUR_DO_AGENT_OFF,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_AGENT_COPY, APP_TOUR_ACT_NONE)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Copiar as instruções"),
        .emphasis = true,
    },
    {
        .chapters = APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_AGENT, APP_ICON_WAND,
                      "O mais importante", "O agente de IA",
                      "O MentorIA funciona com um agente de IA instalado no seu computador: o "
                      "Claude Code, o Codex ou o Gemini CLI, com o login feito. É ele quem monta o "
                      "plano, prepara cada dia e corrige as suas respostas. Sem ele, o assistente "
                      "fica bloqueado."),
        .action = APP_TOUR_DO_AGENT_OFF,
        .emphasis = true,
    },
    {
        .chapters = APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_AGENT, APP_ICON_COPY,
                      "O mais importante", "Como conectar",
                      "Copie as instruções de configuração e cole no agente. Depois da "
                      "configuração, ele aparece neste painel."),
        .points =
            {
                APP_TOUR_POINT(APP_ICON_CIRCLE_CHECK_REGULAR, "Instale um deles e faça o login",
                               ""),
                APP_TOUR_POINT(APP_ICON_COPY, "Copie as instruções de configuração", ""),
                APP_TOUR_POINT(APP_ICON_WAND, "Cole no agente e aguarde a configuração", ""),
            },
        .point_count = 3,
        .action = APP_TOUR_DO_AGENT_OFF,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_AGENT_COPY, APP_TOUR_ACT_NONE)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Copiar as instruções"),
        .emphasis = true,
    },
    {
        // O que fazer com as instruções copiadas, mostrado: a cena do terminal, do terminal aberto
        // ao agente registrado, e os quatro passos ao lado, acompanhando (o roteiro em
        // app_tutorial_terminal.c).
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        .kind = APP_TOUR_SCENE,
        .part = APP_TOUR_SHOW,
        .screen = APP_SCREEN_CONFIGURACOES,
        .icon = APP_ICON_WAND,
        .kicker = APP_STR8_INIT("No terminal"),
        .title = APP_STR8_INIT("Colar no Claude Code"),
        .text = APP_STR8_INIT("No Codex e no Gemini CLI, os passos são os mesmos."),
        .points =
            {
                APP_TOUR_POINT(APP_ICON_PLAY, "Abra o Claude Code", APP_TOUR_TERM_OPEN),
                APP_TOUR_POINT(APP_ICON_COPY, "Cole as instruções", APP_TOUR_TERM_PASTE),
                APP_TOUR_POINT(APP_ICON_CIRCLE_CHECK_REGULAR, "Permita os comandos",
                               "Antes de mexer no MentorIA, ele pede licença: escolha a opção 2 "
                               "e tecle Enter. Se pedir de novo, responda igual."),
                APP_TOUR_POINT(APP_ICON_CIRCLE_CHECK, "Pronto",
                               "Ele se registra no app e responde. Pode fechar o terminal: dali "
                               "em diante, o app chama o agente sozinho."),
            },
        .point_count = 4,
        .action = APP_TOUR_DO_AGENT_OFF,
        .emphasis = true,
    },
    {
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_AGENT, APP_ICON_CIRCLE_CHECK,
                      "O mais importante", "Depois de conectar",
                      "Assim fica o painel com o agente conectado (aqui, o do exemplo): o nome e o "
                      "estado, e, para quando precisar, o modelo, o esforço e quanto da cota de "
                      "uso já foi. Testar conexão confere se ele responde."),
        .emphasis = true,
    },
    {
        .chapters = APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_FAB, APP_ICON_WAND, "Assistente",
                      "O assistente",
                      "Este botão, no canto de qualquer tela, abre a conversa com o agente."),
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_FAB, APP_TOUR_ACT_CHAT)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Abrir a conversa"),
    },
    {
        // Na primeira abertura, o botão e a conversa numa parada só.
        .chapters = APP_TOUR_IN(INICIO),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_ASSISTANT, APP_ICON_WAND, "Assistente",
                      "Conversa com o agente",
                      "O botão no canto de qualquer tela abre esta conversa. Peça para preparar o "
                      "dia, explicar um tópico ou ajustar o plano: o agente roda no seu "
                      "computador, com a sua conta, e o app mostra o resultado na hora."),
        .action = APP_TOUR_DO_CHAT,
    },
    {
        .chapters = APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_ASSISTANT, APP_ICON_WAND, "Assistente",
                      "Conversa com o agente",
                      "Peça para preparar o dia, explicar um tópico, ajustar o plano ou corrigir "
                      "uma discursiva. O agente roda no seu computador, com a sua conta, e o app "
                      "mostra o resultado na hora."),
        .action = APP_TOUR_DO_CHAT,
    },
    {
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_EDITAIS, APP_ICON_BOOK_OPEN,
                      "Configurações", "Editais",
                      "Os editais que você estuda, com os dados de cada um e o que está em "
                      "estudo. Um plano novo começa em Adicionar edital."),
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_CONFIG_ADD, APP_TOUR_ACT_ADD)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Adicionar edital"),
    },
    {
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CHOOSER, APP_ICON_LAYER_GROUP,
                      "Adicionar edital", "Pré ou pós-edital",
                      "Já tem o edital publicado? O pós-edital: o agente lê o PDF e monta o plano "
                      "nele. Antes da publicação, o pré-edital monta um plano amplo, por temas. O "
                      "exemplo segue pelo pré-edital."),
        .action = APP_TOUR_DO_CHOOSER,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_CHOOSER_PRE, APP_TOUR_ACT_PRE),
                  APP_TOUR_CLICK(APP_ANCHOR_CHOOSER_GO, APP_TOUR_ACT_CONTINUE)},
        .beat_count = 2,
        // Do "Adicionar edital" ao envio, a demonstração segue sem pausa: a escolha, o concurso, os
        // dias e a rotina; só o envio espera (a parada "Enviar").
        .auto_next = true,
    },
    {
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_FORM_EXAM, APP_ICON_BULLSEYE,
                      "Adicionar edital", "O concurso",
                      "No pré-edital, o PDF do edital anterior é opcional: ele ajuda o agente a "
                      "prever os temas. Depois vêm o objetivo, o início dos estudos e, se você "
                      "souber, o mês da prova."),
        .action = APP_TOUR_DO_FORM,
        .beats = {APP_TOUR_WRITE(APP_ANCHOR_FORM_GOAL_FIELD,
                                 "Câmara Municipal de Vila Aurora, técnico legislativo"),
                  APP_TOUR_WRITE(APP_ANCHOR_FORM_DATE_FIELD, "09/2027")},
        .beat_count = 2,
        .auto_next = true,
    },
    {
        .chapters = APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_FORM_TIME, APP_ICON_CLOCK,
                      "Adicionar edital", "Dias e tempo",
                      "Marque os dias em que você estuda. Com a estimativa ligada, o agente "
                      "calcula o tempo de cada dia pela sua rotina; sem ela, você escolhe as horas "
                      "da semana e do fim de semana."),
        .action = APP_TOUR_DO_FORM,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_FORM_DAY_FIELD, APP_TOUR_ACT_SATURDAY)},
        .beat_count = 1,
        .auto_next = true,
    },
    {
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_FORM_ROUTINE, APP_ICON_PEN_TO_SQUARE,
                      "Adicionar edital", "A rotina",
                      "Conte o seu trabalho, os horários livres e o deslocamento: o agente monta o "
                      "plano dentro do tempo que sobra de verdade."),
        .action = APP_TOUR_DO_FORM,
        .beats = {APP_TOUR_WRITE(APP_ANCHOR_FORM_ROUTINE_FIELD,
                                 "Trabalho das 8h às 17h. Estudo à noite, das 19h30 às 22h, e no "
                                 "sábado de manhã.")},
        .beat_count = 1,
        .auto_next = true,
    },
    {
        // A pausa da demonstração: o formulário pronto, e o envio espera o "Enviar o pedido".
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_FORM_SEND, APP_ICON_UPLOAD,
                      "Adicionar edital", "Enviar",
                      "Pronto: com o formulário preenchido, o pedido vai para a fila do agente, "
                      "que monta o plano."),
        .action = APP_TOUR_DO_FORM,
        .beats = {APP_TOUR_CLICK(APP_ANCHOR_FORM_SEND, APP_TOUR_ACT_SEND)},
        .beat_count = 1,
        .on_next = true,
        .next = APP_STR8_INIT("Enviar o pedido"),
    },
    {
        .chapters = APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_QUEUE, APP_ICON_HOURGLASS,
                      "Configurações", "Na fila",
                      "Enviar ainda não faz o plano: o pedido espera o agente, e o selo mostra o "
                      "andamento (na fila, em análise, concluído). Enquanto ele não termina, o × "
                      "desiste do pedido."),
        .action = APP_TOUR_DO_QUEUED,
    },
    {
        .chapters = APP_TOUR_IN(INICIO) | APP_TOUR_IN(CONFIGURACOES),
        APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_ASSISTANT, APP_ICON_WAND, "Assistente",
                      "A análise",
                      "Enviado, o pedido espera o agente, e o assistente oferece a análise: o "
                      "agente estuda o pedido, monta as matérias e os tópicos, distribui o estudo "
                      "nos seus dias e cria o cronograma. Quando ele termina, o plano aparece no "
                      "Cronograma."),
        .action = APP_TOUR_DO_ANALYZE,
    },
    {.chapters = APP_TOUR_IN(CONFIGURACOES),
     APP_TOUR_SPOT(APP_SCREEN_CONFIGURACOES, APP_ANCHOR_CONFIG_TUTORIALS, APP_ICON_COMPASS,
                   "Configurações", "Tutoriais",
                   "A bússola no canto superior direito abre o tour completo, por todos os "
                   "módulos. Aqui fica o tutorial de cada tela, para rever quando quiser, mesmo "
                   "depois de a bússola sumir.")},
    {
        .chapters = APP_TOUR_IN(INICIO),
        .kind = APP_TOUR_CARD,
        .part = APP_TOUR_REAL,
        .screen = APP_SCREEN_CONFIGURACOES,
        .title = APP_STR8_INIT("Apresentação concluída"),
        .text = APP_STR8_INIT("Os dados de exemplo saíram: o que você vê agora é o seu MentorIA. "
                              "Conecte o agente no painel Agente de IA e adicione o seu edital em "
                              "Editais, quando quiser."),
        .points =
            {
                APP_TOUR_POINT(APP_ICON_WAND, "Agente de IA",
                               "Copie as instruções de configuração e cole no agente."),
                APP_TOUR_POINT(APP_ICON_FILE_PDF, "Edital", "Adicionar edital, em Editais."),
                APP_TOUR_POINT(APP_ICON_COMPASS, "Tutoriais", "A bússola no canto de cada tela."),
            },
        .point_count = 3,
    },
};

// Os pedidos do balão e do teclado, fora da construção (trocam de tela e de banco).
typedef enum : u8 {
    APP_TOUR_NONE,
    APP_TOUR_NEXT,
    APP_TOUR_BACK,
    APP_TOUR_SKIP, // sair do tutorial (os de cada módulo; o da primeira abertura vai até o fim)
} App_TourAction;

#define APP_TOUR_STEP_COUNT ((u32) ARRAY_COUNT(APP_TOUR_STEPS))
static_assert(APP_TOUR_CHAPTER_COUNT <= 16u, "um bit por tutorial em App_TourStep.chapters");

static const App_TourStep *app_tour_step(u32 step)
{
    return &APP_TOUR_STEPS[MIN(step, APP_TOUR_STEP_COUNT - 1u)];
}

// ---- Os tutoriais ------------------------------------------------------------------------------

// Cada tutorial: a tela da bússola dele (APP_SCREEN_COUNT: nenhuma), a marca de visto em
// configuracao e o cartão da bússola (o nome do módulo, o ícone e o que ele mostra).
typedef struct App_TourChapterInfo {
    App_Screen screen;
    const char *key;
    const char *name;
    App_IconId icon;
    const char *items[3][3]; // o ícone (nome), o título e o texto de cada item do cartão
} App_TourChapterInfo;

static const App_TourChapterInfo APP_TOUR_CHAPTERS[APP_TOUR_CHAPTER_COUNT] = {
    [APP_TOUR_INICIO] = {.screen = APP_SCREEN_COUNT,
                         .key = "tutorial_visto",
                         .name = "Primeira abertura",
                         .icon = APP_ICON_WAND},
    [APP_TOUR_COMPLETO] = {.screen = APP_SCREEN_COUNT,
                           .key = "tutorial_visto.completo",
                           .name = "Tour completo",
                           .icon = APP_ICON_COMPASS,
                           .items = {{"calendar-days", "O plano do dia",
                                      "Blocos, questões, discursivas e simulados."},
                                     {"file-lines", "Edital, notas e materiais",
                                      "O conteúdo da prova e o que estudar."},
                                     {"chart-line", "Questões, simulados e evolução",
                                      "O treino e o seu desempenho."}}},
    [APP_TOUR_CRONOGRAMA] = {APP_SCREEN_CRONOGRAMA,
                             "tutorial_visto.cronograma",
                             "Cronograma",
                             APP_ICON_CALENDAR_DAYS,
                             {{"list-check", "Os blocos do dia", "O que estudar em cada um."},
                              {"rectangle-list", "Questões, discursivas e simulados",
                               "Como resolver e como é a correção."},
                              {"wand-magic-sparkles", "O agente preparando o dia",
                               "Como pedir e o que ele entrega."}}},
    [APP_TOUR_EDITAL] = {APP_SCREEN_EDITAL,
                         "tutorial_visto.edital",
                         "Edital",
                         APP_ICON_FILE_LINES,
                         {{"file-lines", "Matérias e tópicos", "O conteúdo da prova."},
                          {"circle-check", "O seu progresso",
                           "Estudado, revisado, questões e acerto."},
                          {"pen", "Marcar o que estudou", "O modo de edição das marcações."}}},
    [APP_TOUR_NOTAS] = {APP_SCREEN_NOTAS,
                        "tutorial_visto.notas",
                        "Notas",
                        APP_ICON_PEN_TO_SQUARE,
                        {{"pen-to-square", "Os resumos", "Uma nota por assunto, por matéria."},
                         {"book-open", "A leitura", "Com o sumário, tabelas e fórmulas."},
                         {"arrows-rotate", "A revisão", "Marcar como revisada e o painel."}}},
    [APP_TOUR_QUESTOES] =
        {APP_SCREEN_QUESTOES,
         "tutorial_visto.questoes",
         "Questões",
         APP_ICON_RECTANGLE_LIST,
         {{"rectangle-list", "O acervo", "As questões por matéria e tópico."},
          {"circle-check", "Resolver e corrigir", "Uma questão do começo ao fim."},
          {"highlighter", "As discursivas", "A nota e os apontamentos do agente."}}},
    [APP_TOUR_MATERIAIS] = {APP_SCREEN_MATERIAIS,
                            "tutorial_visto.materiais",
                            "Materiais",
                            APP_ICON_FOLDER_OPEN,
                            {{"folder-open", "Os materiais", "PDFs, vídeos e links por tópico."},
                             {"clock", "O tempo e o estudado", "O que já foi e quanto leva."},
                             {"plus", "Os seus materiais", "Um link, um PDF ou um vídeo."}}},
    [APP_TOUR_SIMULADOS] = {APP_SCREEN_SIMULADOS,
                            "tutorial_visto.simulados",
                            "Simulados",
                            APP_ICON_CLIPBOARD,
                            {{"clipboard", "As provas", "No formato e no tempo da banca."},
                             {"trophy", "O resultado", "A nota, o gabarito e o acerto."},
                             {"circle-check", "A correção", "Cada questão com o porquê."}}},
    [APP_TOUR_EVOLUCAO] = {APP_SCREEN_EVOLUCAO,
                           "tutorial_visto.evolucao",
                           "Evolução",
                           APP_ICON_CHART_LINE,
                           {{"chart-line", "Os números", "Horas, questões, notas e simulados."},
                            {"bullseye", "Os gráficos", "Matérias, acerto, atividade e notas."},
                            {"robot", "As observações", "O que o agente percebeu."}}},
    [APP_TOUR_CONFIGURACOES] = {APP_SCREEN_CONFIGURACOES,
                                "tutorial_visto.configuracoes",
                                "Configurações",
                                APP_ICON_GEAR,
                                {{"wand-magic-sparkles", "O agente de IA",
                                  "Como conectar e o que ele faz."},
                                 {"file-pdf", "Os editais", "Como pedir um edital ao agente."},
                                 {"compass", "Os tutoriais", "Rever o de qualquer tela."}}},
};

// Os módulos do tour completo, na ordem do menu (Configurações fica no da primeira abertura).
#define APP_TOUR_MODULES                                                                          \
    (APP_TOUR_IN(CRONOGRAMA) | APP_TOUR_IN(EDITAL) | APP_TOUR_IN(NOTAS) | APP_TOUR_IN(QUESTOES) | \
     APP_TOUR_IN(MATERIAIS) | APP_TOUR_IN(SIMULADOS) | APP_TOUR_IN(EVOLUCAO))

// As paradas do tutorial `chapter`, na ordem, em `out` (índices de APP_TOUR_STEPS); devolve
// quantas. O de um módulo segue a lista; o tour completo passa pelos módulos na ordem do menu, cada
// parada uma vez só (a que dois módulos dividem fica no primeiro: o resolver vem pelo Cronograma).
static u32 app_tour_sequence(u32 chapter, u16 out[APP_TOUR_STEP_COUNT])
{
    u32 n = 0;
    if (chapter != APP_TOUR_COMPLETO) {
        for (u32 i = 0; i < APP_TOUR_STEP_COUNT; i++) {
            if ((APP_TOUR_STEPS[i].chapters & (1u << chapter)) != 0) {
                out[n++] = (u16) i;
            }
        }
        return n;
    }
    u32 before = 0;
    for (u32 c = APP_TOUR_CRONOGRAMA; c < APP_TOUR_CHAPTER_COUNT; c++) {
        if ((APP_TOUR_MODULES & (1u << c)) == 0) {
            continue;
        }
        for (u32 i = 0; i < APP_TOUR_STEP_COUNT; i++) {
            u32 bits = APP_TOUR_STEPS[i].chapters;
            if ((bits & (1u << c)) != 0 && (bits & before) == 0) {
                out[n++] = (u16) i;
            }
        }
        before |= 1u << c;
    }
    return n;
}

// Quantas paradas o tutorial `chapter` tem, e em qual delas está `step` (0 = a primeira; a conta
// toda se ela não é dele).
static u32 app_tour_count_in(u32 chapter, u32 step, u32 *at)
{
    u16 order[APP_TOUR_STEP_COUNT];
    u32 count = app_tour_sequence(chapter, order);
    for (u32 k = 0; at != nullptr && k < count; k++) {
        if (order[k] == step) {
            *at = k;
        }
    }
    return count;
}

// A parada do tutorial `chapter` depois de `step` (antes, com `dir` −1); APP_TOUR_STEP_COUNT se não
// há. `step` APP_TOUR_STEP_COUNT com `dir` +1: a primeira.
static u32 app_tour_next_in(u32 step, u32 chapter, i32 dir)
{
    u16 order[APP_TOUR_STEP_COUNT];
    u32 count = app_tour_sequence(chapter, order);
    i64 at = -1;
    for (u32 k = 0; k < count; k++) {
        if (order[k] == step) {
            at = (i64) k;
        }
    }
    if (at < 0) {
        return dir > 0 && count > 0 && step >= APP_TOUR_STEP_COUNT ? order[0] : APP_TOUR_STEP_COUNT;
    }
    i64 next = at + dir;
    return next >= 0 && next < (i64) count ? order[next] : APP_TOUR_STEP_COUNT;
}

// O tutorial do módulo da tela `screen`; APP_TOUR_CHAPTER_COUNT se ela não tem.
static u32 app_tour_chapter_of(App_Screen screen)
{
    for (u32 c = APP_TOUR_INICIO + 1u; c < APP_TOUR_CHAPTER_COUNT; c++) {
        if (APP_TOUR_CHAPTERS[c].screen == screen) {
            return c;
        }
    }
    return APP_TOUR_CHAPTER_COUNT;
}

// ---- O banco de exemplo --------------------------------------------------------------------

// Abre o exemplo embutido em memória (o tamanho em 8 bytes little-endian e o fluxo zlib) e lê o
// dia que ele trata como hoje. Uma falha (não deveria haver: o arquivo é nosso) fica no log, e o
// passeio segue sobre o banco de verdade.
static bool app_tour_demo_open(App *app)
{
    App_Tutorial *t = &app->tour;
    if (t->demo != nullptr) {
        return true;
    }
    Str8 blob = {APP_TOUR_EXAMPLE, sizeof(APP_TOUR_EXAMPLE)};
    u64 size = 0;
    for (u32 i = 0; i < 8 && i < blob.len; i++) {
        size |= (u64) blob.data[i] << (8u * i);
    }
    if (blob.len <= 8 || size == 0 || size > MB(64)) {
        LOG_ERROR("o exemplo do tutorial está corrompido (tamanho %llu)",
                  (unsigned long long) size);
        return false;
    }
    Arena *raw_arena = arena_create(size + KB(64));
    u8 *raw = PUSH_ARRAY_NO_ZERO(raw_arena, u8, size);
    Str8 error = png_zlib_inflate(str8_skip(blob, 8), raw, size);
    Db *db = nullptr;
    Arena *arena = arena_create(0);
    if (error.len == 0) {
        Db_OpenOptions options = {.role = DB_ROLE_APP, .image = {raw, size}};
        db = db_open_with(arena, S8(":memory:"), &options, nullptr, &error);
    }
    arena_destroy(raw_arena);
    if (db == nullptr) {
        LOG_ERROR("o exemplo do tutorial não abriu: %.*s", (int) error.len,
                  (const char *) error.data);
        arena_destroy(arena);
        return false;
    }
    Str8 today = {0};
    App_DateTime date = {0};
    if (db_get_setting(db, app->frame_arena, S8("tutorial_hoje"), &today, &error) &&
        app_date_parse_iso(today, &date)) {
        t->demo_today = app_date_days(date);
    }
    t->arena = arena;
    t->demo = db;
    return true;
}

static void app_tour_demo_close(App *app)
{
    App_Tutorial *t = &app->tour;
    if (t->demo == nullptr) {
        return;
    }
    db_close(t->demo);
    arena_destroy(t->arena);
    t->demo = nullptr;
    t->arena = nullptr;
}

// As telas passam a ler o exemplo (`demo`) ou o banco de verdade.
static void app_tour_use_demo(App *app, bool demo)
{
    App_Tutorial *t = &app->tour;
    if (demo == t->on_demo || (demo && t->demo == nullptr)) {
        return;
    }
    if (demo) {
        // O trabalho aberto (a folha de uma discursiva, a de um simulado) vai para o banco de
        // verdade antes da troca (a invalidação o guardava já no exemplo, e ele se perdia); a troca
        // descarrega a fila nele.
        disc_draft_keep(app);
        sim_essay_keep(app);
        t->real_seen = app->journal_seen;
        app_db_swap(app, t->demo, -1);
    } else {
        app_db_swap(app, t->real, t->real_seen);
        // A data do sistema volta já: o resto do quadro grava no banco de verdade (a entrega dos
        // simulados vencidos, a marca de visto) e não pode usar o dia do exemplo, que é outro (um
        // simulado de verdade era entregue "vencido" em 2027).
        app->local = app->local_system;
        app->local_valid = app_date_is_valid(app->local);
        if (app->local_valid) {
            app->today = app_date_study_day(app->local, app->day_turn);
        }
    }
    t->on_demo = demo;
}

// O "hoje" das telas durante a apresentação: o dia do exemplo, na hora de agora (o plano, as
// revisões e a Evolução do exemplo são desse dia). true quando o trocou: o dia de estudo é então o
// do exemplo, sem a virada configurada (às 02:00 com a virada às 04:00, ele mostraria a véspera).
static bool app_tour_date(App *app)
{
    const App_Tutorial *t = &app->tour;
    if (!t->active || !t->on_demo || t->demo_today <= 0 || !app_date_is_valid(app->local)) {
        return false;
    }
    App_DateTime date = app_date_from_days(t->demo_today);
    app->local.year = date.year;
    app->local.month = date.month;
    app->local.day = date.day;
    app->local.weekday = date.weekday;
    return true;
}

// ---- Os passos -----------------------------------------------------------------------------

// O banco de verdade tem um pedido de edital na fila do agente (nem cancelado, nem com erro) e
// nenhum edital em estudo: o que o fim do tutorial propõe analisar. Lido do banco, não da memória:
// o fim roda logo depois da volta do exemplo, quando o cargo (zerado por app_db_swap) e a fila das
// Configurações (a do exemplo, com o pedido que o passeio enviou) ainda não foram relidos; lidos
// dali, a análise abria em qualquer banco, com edital e sem pedido.
static bool app_tour_analysis_due(App *app)
{
    Arena *arena = app->frame_arena;
    Str8 cargo = {0};
    Str8 error = {0};
    if (app->db == nullptr ||
        (db_get_setting(app->db, arena, S8("cargo_ativo"), &cargo, &error) && cargo.len > 0)) {
        return false;
    }
    Db_Request *requests = nullptr;
    u32 count = 0;
    if (!db_load_requests(app->db, arena, &requests, &count, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        return false;
    }
    for (u32 i = 0; i < count; i++) {
        if (requests[i].state != DB_REQUEST_CANCELADO && requests[i].state != DB_REQUEST_ERRO) {
            return true;
        }
    }
    return false;
}

// O bloco `index` do dia `day`, se a semana dele está carregada; nulo senão.
static const Db_CronoBlock *app_tour_block_on(App *app, i64 day, u32 index)
{
    Db_CronoDay *loaded = app_crono_day(app, day);
    return loaded != nullptr && index < loaded->block_count ? &loaded->blocks[index] : nullptr;
}

// O bloco que a parada mostra: o `index` do dia dela (App_Tutorial.block_day).
static const Db_CronoBlock *app_tour_block(App *app, u32 index)
{
    return app_tour_block_on(app, app->tour.block_day, index);
}

static Db_CronoBlockLinks *app_tour_links(App *app, const Db_CronoBlock *block)
{
    Str8 date = app_date_format_iso(app->frame_arena, app_date_from_days(app->tour.block_day));
    return app_crono_links(app, date, block->key);
}

// A chave da primeira nota da lista de Notas (a que o cursor abre): a da primeira linha de nota, ou
// a primeira da lista quando a tela ainda não montou as linhas.
static Str8 app_tour_note_key(const App *app)
{
    const App_Notes *n = &app->notes;
    for (u32 r = 0; r < n->row_count; r++) {
        if (n->rows[r].kind == APP_NOTE_ROW_NOTE && n->rows[r].note >= 0) {
            return n->list.notes[n->rows[r].note].key;
        }
    }
    return n->list.note_count > 0 ? n->list.notes[0].key : (Str8) {0};
}

// Fecha o que o passeio abriu e a parada `to` não mostra mais (na troca de parada): o bloco, a
// bateria, a nota, o resultado do simulado, o balão do assistente.
static void app_tour_close_extras(App *app, const App_TourStep *to)
{
    App_Tutorial *t = &app->tour;
    bool block = to->action == APP_TOUR_DO_BLOCK || to->action == APP_TOUR_DO_BATTERY;
    u32 index = to->action == APP_TOUR_DO_BATTERY ? 0u : to->block;
    i64 day = app->today + to->day;
    if (t->block_open >= 0 &&
        (!block || (u32) t->block_open != index || t->block_open_day != day)) {
        const Db_CronoBlock *open = app_tour_block_on(app, t->block_open_day, (u32) t->block_open);
        if (open != nullptr) {
            crono_set_open(app, t->block_open_day, open, false);
        }
        t->block_open = -1;
    }
    // Cada tela fecha o que o passeio abriu nela, pelas funções dela (o passeio não mexe no estado
    // de uma tela): Questões volta ao começo (a bateria e a discursiva, com os pedidos que ainda
    // não abriram), Notas fecha a leitura, Simulados volta à lista e fecha o cartão, Materiais e
    // Configurações fecham os popups, o Edital desliga o modo de edição.
    bool disc_done = t->disc_open && to->action != APP_TOUR_DO_DISC;
    bool battery_done = t->battery_open && to->action != t->battery_kind;
    if (disc_done || battery_done) {
        quest_go_home(app);
        t->disc_open = t->disc_open && !disc_done;
        t->battery_open = t->battery_open && !battery_done;
    }
    if (t->note_open && to->action != APP_TOUR_DO_NOTE) {
        notes_close_reading(app);
        t->note_open = false;
    }
    if (t->sim_open && to->action != APP_TOUR_DO_SIM) {
        sim_show_list(app);
        t->sim_open = false;
    }
    if (t->sim_card_open && to->action != APP_TOUR_DO_SIM_CARD) {
        sim_close_card(app);
        t->sim_card_open = false;
    }
    if (t->mat_popup_open && to->action != APP_TOUR_DO_MAT_POPUP) {
        material_popup_dismiss(app);
        t->mat_popup_open = false;
    }
    if (t->chat_open && to->action != t->chat_kind) {
        app_assistant_set_open(app, false);
        t->chat_open = false;
    }
    App_Configuracoes *c = &app->configuracoes;
    if (t->chooser_open && to->action != APP_TOUR_DO_CHOOSER) {
        app_modal_close(app, &c->chooser);
        t->chooser_open = false;
    }
    if (t->form_open && to->action != APP_TOUR_DO_FORM) {
        config_popup_dismiss(app);
        t->form_open = false;
    }
}

// O pedido de análise do edital na fila, pronto no assistente (o dono envia): no fim do tutorial,
// com o edital de verdade, e na apresentação, com o de exemplo.
static void app_tour_propose_analysis(App *app)
{
    app_assistant_propose(
        app, &(App_AssistSuggestion) {
                 .title = S8("Analisar o pedido?"),
                 .text = S8("O agente estuda o pedido que você enviou (o edital, ou o concurso "
                            "antes do edital) e monta as matérias, os tópicos e o primeiro "
                            "cronograma."),
                 .action = S8("Analisar agora"),
                 .prompt = S8("Processe o pedido de edital que acabei de enviar em Configurações: "
                              "analise o edital, importe-o no app e monte o meu cronograma, "
                              "seguindo o método do brain."),
                 .icon = APP_ICON_WAND,
             });
}

// O campo do formulário que o cursor preenche na âncora `anchor`; nulo nas outras.
static UI_TextEdit *app_tour_field(App *app, App_Anchor anchor)
{
    App_ConfigPopup *p = &app->configuracoes.popup;
    switch (anchor) {
    case APP_ANCHOR_FORM_GOAL_FIELD:
        return &p->cargo;
    case APP_ANCHOR_FORM_DATE_FIELD:
        return p->kind == APP_CONFIG_PRE ? &p->exam : &p->start;
    case APP_ANCHOR_FORM_ROUTINE_FIELD:
        return &p->routine;
    default:
        return nullptr;
    }
}

// As letras (pontos de código) de um texto UTF-8.
static u32 app_tour_chars(Str8 text)
{
    u32 count = 0;
    for (u64 i = 0; i < text.len; i++) {
        count += (text.data[i] & 0xC0u) != 0x80u;
    }
    return count;
}

// O campo da âncora `anchor` com as `count` primeiras letras de `text` (o cursor escrevendo).
static void app_tour_type(App *app, App_Anchor anchor, Str8 text, u32 count)
{
    UI_TextEdit *edit = app_tour_field(app, anchor);
    if (edit == nullptr) {
        return;
    }
    u64 end = 0;
    for (u32 seen = 0; end < text.len; end++) {
        if ((text.data[end] & 0xC0u) != 0x80u && seen++ == count) {
            break;
        }
    }
    Str8 shown = str8_prefix(text, end);
    if (!str8_equal(ui_text_edit_text(edit), shown)) {
        ui_text_edit_set(edit, shown);
        app_request_frame(app);
    }
}

// O formulário aberto no meio do passeio (a parada chegou direto, ou voltou): o que as paradas
// antes de `step` escreveram e marcaram nele.
static void app_tour_form_replay(App *app, u32 step)
{
    for (u32 i = 0; i < step; i++) {
        const App_TourStep *before = app_tour_step(i);
        for (u32 b = 0; before->action == APP_TOUR_DO_FORM && b < before->beat_count; b++) {
            const App_TourBeat *beat = &before->beats[b];
            if (beat->act == APP_TOUR_ACT_TYPE) {
                app_tour_type(app, beat->target, beat->type, UINT32_MAX);
            } else if (beat->act == APP_TOUR_ACT_SATURDAY) {
                app->configuracoes.popup.days |= 1u << 5u;
            }
        }
    }
}

// O pedido de exemplo na fila do exemplo, uma vez no passeio: o do formulário que o cursor
// preencheu (os mesmos valores), também quando a parada da fila chega direto.
static void app_tour_queue_example(App *app)
{
    if (app->tour.queued || !app->tour.on_demo) {
        return;
    }
    App_ConfigRequest values = {
        .kind = APP_CONFIG_PRE,
        .cargo = S8("Câmara Municipal de Vila Aurora, técnico legislativo"),
        .start = app->today,
        .exam_month = 2027 * 12 + 8, // setembro de 2027
        .days = APP_CONFIG_DAYS_DEFAULT | 1u << 5u,
        .time_auto = true,
        .weekday_minutes = config_duration(CONFIG_WEEKDAY_TIME),
        .weekend_minutes = config_duration(CONFIG_WEEKEND_TIME),
        .routine = S8("Trabalho das 8h às 17h. Estudo à noite, das 19h30 às 22h, e no sábado de "
                      "manhã."),
    };
    Arena *frame = app->frame_arena;
    Str8 error = {0};
    if (!db_request_create(app->db, frame,
                           &(Db_RequestNew) {.kind = DB_REQUEST_PRE_EDITAL,
                                             .params = config_request_params(frame, &values)},
                           app_datetime_format_iso(frame, app->local), nullptr, &error)) {
        LOG_WARN("o pedido de exemplo do tutorial: %.*s", (int) error.len,
                 (const char *) error.data);
        return;
    }
    app->tour.queued = true;
    app_wrote(app, DB_DOMAIN_PEDIDO, -1);
}

// O agente de exemplo, registrado (`on`, como a CLI faz: o tipo, o teste e o uso da conta) ou
// desvinculado, no banco de exemplo.
static void app_tour_agent_example(App *app, bool on)
{
    App_Tutorial *t = &app->tour;
    if (!t->on_demo) {
        return;
    }
    Arena *frame = app->frame_arena;
    Str8 error = {0};
    Str8 now = app_datetime_format_iso(frame, app->local);
    bool ok = true;
    if (!on) {
        ok = db_agent_unregister(app->db, frame, &error);
    } else {
        App_DateTime later = app_date_from_days(app->today + 1);
        later.hour = 2;
        App_DateTime week = app_date_from_days(app->today + 5);
        week.hour = 9;
        Db_AgentWindow windows[] = {
            {.name = S8("Janela de 5 horas"),
             .used = 34.0f,
             .resets_at = app_datetime_format_iso(frame, later),
             .minutes = 300},
            {.name = S8("Semanal"),
             .used = 58.0f,
             .resets_at = app_datetime_format_iso(frame, week),
             .minutes = 10080},
        };
        Db_AgentNew agent = {.kind = DB_AGENT_CLAUDE,
                             .command = S8("claude"),
                             .version = S8("exemplo"),
                             .models = S8("[]"),
                             .efforts = S8("[]")};
        ok = db_agent_register(app->db, frame, &agent, now, &error) &&
             db_agent_set_test(app->db, frame, nullptr, true, S8("Conectado."), now, &error) &&
             db_agent_set_usage(app->db, frame, nullptr, windows, ARRAY_COUNT(windows), (Str8) {0},
                                now, &error);
    }
    if (!ok) {
        LOG_WARN("o agente de exemplo do tutorial: %.*s", (int) error.len,
                 (const char *) error.data);
    }
    app->assistant.due = true;
    app_request_frame(app);
}

// A tela acompanha a parada, a cada quadro (os dados podem chegar depois da troca de banco ou de
// tela): o bloco aberto, a bateria no resolvedor, a nota na leitura, o resultado do simulado, o
// balão do assistente; e o item do menu da tela, em destaque.
static void app_tour_sync(App *app)
{
    App_Tutorial *t = &app->tour;
    const App_TourStep *step = app_tour_step(t->step);
    bool global = step->anchor == APP_ANCHOR_MENU || step->anchor == APP_ANCHOR_FAB ||
                  step->anchor == APP_ANCHOR_ASSISTANT;
    t->menu_screen = step->kind == APP_TOUR_SPOT && !global ? step->screen : APP_SCREEN_COUNT;
    t->block_index = step->action == APP_TOUR_DO_BATTERY ? 0u : step->block;
    t->block_day = app->today + step->day;
    if (!t->on_demo || !app->crono_started) {
        return;
    }
    // O dia que a parada mostra (o Cronograma volta a hoje nas outras).
    if (app->state.screen == APP_SCREEN_CRONOGRAMA && app->crono_day != t->block_day) {
        crono_go_to(app, t->block_day, true);
    }
    bool want_block = step->action == APP_TOUR_DO_BLOCK || step->action == APP_TOUR_DO_BATTERY ||
                      step->action == APP_TOUR_DO_DISC;
    const Db_CronoBlock *block = want_block ? app_tour_block(app, t->block_index) : nullptr;
    if (block != nullptr && step->action != APP_TOUR_DO_DISC &&
        !crono_is_open(app, t->block_day, block)) {
        crono_set_open(app, t->block_day, block, true);
        t->block_open = (i32) t->block_index;
        t->block_open_day = t->block_day;
        app_request_frame(app);
    }
    // A bateria e a discursiva do bloco abrem quando o plano do dia já carregou; sem ele (o passeio
    // chegou direto), ele carrega no Cronograma, e elas abrem de lá.
    bool needs_plan = (step->action == APP_TOUR_DO_BATTERY && !t->battery_open) ||
                      (step->action == APP_TOUR_DO_DISC && !t->disc_open);
    if (needs_plan && block == nullptr && app->state.screen != APP_SCREEN_CRONOGRAMA) {
        app_navigate(app, APP_SCREEN_CRONOGRAMA, -1, APP_ENTER_MENU);
    }
    if (step->action == APP_TOUR_DO_BATTERY && !t->battery_open && block != nullptr) {
        Db_CronoBlockLinks *links = app_tour_links(app, block);
        if (links != nullptr && links->battery_count > 0) {
            app_open_battery(app, links->batteries[0].key);
            t->battery_open = true;
            t->battery_kind = APP_TOUR_DO_BATTERY;
        }
    }
    // A correção mostra sempre uma questão respondida: aberta de novo (a volta do fim da bateria,
    // ou o passeio que começou nela), a bateria cai na primeira sem resposta, e a parada explicaria
    // uma correção que não está na tela. Ela vai à última respondida.
    if (step->action == APP_TOUR_DO_BATTERY && step->beat_count == 0 &&
        app->state.screen == APP_SCREEN_QUESTOES) {
        App_Quest *q = &app->quest;
        if (q->battery_ok && q->current < q->battery.question_count &&
            !q->battery.questions[q->current].answered) {
            for (u32 i = q->battery.question_count; i-- > 0;) {
                if (q->battery.questions[i].answered) {
                    quest_goto(app, i);
                    break;
                }
            }
        }
    }
    // Uma bateria já respondida inteira abre no fim dela (a da arquivologia, no exemplo).
    if (step->action == APP_TOUR_DO_BATTERY_END && !t->battery_open) {
        app_open_battery(app, S8("bateria-ce"));
        t->battery_open = true;
        t->battery_kind = APP_TOUR_DO_BATTERY_END;
    }
    if (step->action == APP_TOUR_DO_MAT_POPUP && !t->mat_popup_open &&
        app->state.screen == APP_SCREEN_MATERIAIS && !app->mat.popup.modal.open) {
        material_popup_open_new(app, t->anchors[APP_ANCHOR_MATERIAL_ADD], nullptr);
        t->mat_popup_open = app->mat.popup.modal.open; // abre com os materiais lidos
    }
    // Um material à vista: a primeira matéria aberta em Materiais.
    if (step->anchor == APP_ANCHOR_MAT_ROW && app->state.screen == APP_SCREEN_MATERIAIS &&
        app->has_cargo && app->cargo.materia_count > 0 && !app->materias[0].mat_open) {
        mat_request(app, 0, true);
    }
    if (step->action == APP_TOUR_DO_SIM_CARD && !t->sim_card_open &&
        app->state.screen == APP_SCREEN_SIMULADOS) {
        app_open_simulado(app, S8("simulado-2"), APP_SIMULADO_CARTAO);
        t->sim_card_open = true;
    }
    if (step->action == APP_TOUR_DO_DISC && !t->disc_open && block != nullptr) {
        Db_CronoBlockLinks *links = app_tour_links(app, block);
        for (u32 i = 0; links != nullptr && i < links->discursive_count; i++) {
            if (links->discursives[i].kind != DB_DISC_CURTA) {
                app_open_discursive(app, links->discursives[i].key);
                t->disc_open = true;
                break;
            }
        }
    }
    if (step->action == APP_TOUR_DO_NOTE && !t->note_open) {
        Str8 key = app_tour_note_key(app);
        if (key.len > 0) {
            app_navigate(app, APP_SCREEN_NOTAS, notes_slot(app, key), APP_ENTER_OPEN);
            t->note_open = true;
        }
    }
    if (step->action == APP_TOUR_DO_SIM && !t->sim_open && app->sim.list.history_count > 0) {
        app_open_simulado(app, app->sim.list.history[0].simulado, APP_SIMULADO_RESULTADO);
        t->sim_open = true;
    }
    if (step->action == APP_TOUR_DO_CHAT && !app->assistant.open) {
        app_assistant_set_open(app, true);
        app->assistant.focus_input = false; // o teclado é do tutorial
        t->chat_open = true;
        t->chat_kind = APP_TOUR_DO_CHAT;
    }
    bool chat_shown = t->chat_open && t->chat_kind == step->action;
    if (step->action == APP_TOUR_DO_ANALYZE && !chat_shown) {
        app_tour_propose_analysis(app);
        t->chat_open = true;
        t->chat_kind = APP_TOUR_DO_ANALYZE;
    }
    if (step->action == APP_TOUR_DO_PREPARE && !chat_shown) {
        t->click_prepare = true; // o Cronograma faz o pedido do dia que ele mostra
        t->chat_open = true;
        t->chat_kind = APP_TOUR_DO_PREPARE;
    }
    // O "Adicionar edital": a escolha, o formulário (com o que as paradas antes escreveram, menos
    // depois do envio) e o pedido na fila.
    App_Configuracoes *c = &app->configuracoes;
    bool config = app->state.screen == APP_SCREEN_CONFIGURACOES;
    if (step->action == APP_TOUR_DO_CHOOSER && config && !c->chooser.open && !c->popup.modal.open) {
        config_chooser_open(app, t->anchors[APP_ANCHOR_CONFIG_ADD]);
        c->chooser_focus = false;
        t->chooser_open = true;
    }
    if (step->action == APP_TOUR_DO_FORM && config && !c->popup.modal.open && !t->form_open) {
        app_modal_close(app, &c->chooser);
        t->chooser_open = false;
        config_popup_open(app, APP_CONFIG_PRE, t->anchors[APP_ANCHOR_CONFIG_ADD]);
        c->popup.focus_field = 0; // o teclado é do tutorial
        app_tour_form_replay(app, t->step);
        t->form_open = true;
    }
    if (step->action == APP_TOUR_DO_QUEUED) {
        app_tour_queue_example(app);
    }
    // O agente de exemplo: desvinculado nas paradas que ensinam a conectar, registrado nas outras
    // (o exemplo vem com ele; a parada seguinte mostra o registro acontecendo).
    bool off = step->action == APP_TOUR_DO_AGENT_OFF;
    if (off != t->agent_off) {
        app_tour_agent_example(app, !off);
        t->agent_off = off;
    }
}

// ---- O cursor simulado -----------------------------------------------------------------------
// As paradas com passos (App_TourStep.beats) mostram o app em uso: um cursor desliza até cada
// âncora, clica, e a ação acontece de verdade no banco de exemplo. O roteiro é só do tempo: cada
// passo tem a ida, o clique e uma pausa; o desenho (tour_cursor) e as ações (app_tour_script) leem
// a mesma conta.

#define TOUR_SCRIPT_DELAY_US 900000u // o balão aparece antes do cursor
#define TOUR_MOVE_US         560000u
#define TOUR_PRESS_US        200000u
#define TOUR_REST_US         600000u
#define TOUR_TYPE_US         26000u  // uma letra escrita pelo cursor
#define TOUR_LEAVE_US        260000u // do último clique à parada seguinte, quando ela vem sozinha
#define TOUR_SCENE_DELAY_US  450000u // a cena do terminal começa depois de a janela dele entrar
#define TOUR_WANTS_NEXT      (1u << 29u) // em App_Tutorial.acted: "Entendi" com o roteiro no meio
#define TOUR_STARTED         (1u << 30u) // o "Entendi" soltou o cursor (on_next)
#define TOUR_ADVANCED        (1u << 31u) // a parada seguinte já foi pedida

// O tempo do passo `beat`: a ida, o clique e a pausa (ou a escrita, quando ela é mais longa).
static u64 app_tour_beat_len(const App_TourBeat *beat)
{
    u64 typing =
        beat->type.len > 0 ? (u64) app_tour_chars(beat->type) * TOUR_TYPE_US + 600000u : 0u;
    return TOUR_MOVE_US + TOUR_PRESS_US + MAX((u64) TOUR_REST_US, typing);
}

// Quando o passo `beat` começa, a partir do começo do roteiro (beat_count: quando ele acaba).
static u64 app_tour_beat_at(const App_TourStep *step, u32 beat)
{
    u64 at = 0;
    for (u32 b = 0; b < beat && b < step->beat_count; b++) {
        at += app_tour_beat_len(&step->beats[b]);
    }
    return at;
}

// Quando o roteiro termina: o último clique e o texto dele escrito (a parada seguinte pode vir).
static u64 app_tour_settled_at(const App_TourStep *step)
{
    const App_TourBeat *last = &step->beats[step->beat_count - 1u];
    return app_tour_beat_at(step, step->beat_count - 1u) + TOUR_MOVE_US + TOUR_PRESS_US +
           (u64) app_tour_chars(last->type) * TOUR_TYPE_US;
}

// O roteiro da parada atual já corre: as que esperam o "Entendi" só depois dele.
static bool app_tour_running(const App_Tutorial *t, const App_TourStep *step)
{
    return step->beat_count > 0 && t->on_demo && (!step->on_next || (t->acted & TOUR_STARTED) != 0);
}

// O clique do passo `act`, de verdade (cada um confere se ainda cabe: a questão já respondida, o
// material já estudado, a nota já aberta não repetem).
static void app_tour_act(App *app, App_TourAct act)
{
    App_Quest *q = &app->quest;
    App_Configuracoes *c = &app->configuracoes;
    switch (act) {
    case APP_TOUR_ACT_NONE:
        break;
    case APP_TOUR_ACT_STUDIED: {
        const Db_CronoBlock *block = app_tour_block(app, app->tour.block_index);
        Db_CronoBlockLinks *links = block != nullptr ? app_tour_links(app, block) : nullptr;
        for (u32 i = 0; links != nullptr && i < links->material_count; i++) {
            if (links->materials[i].studied_at.len == 0) {
                app_crono_set_material_studied(app, links, i, true);
                break;
            }
        }
        break;
    }
    case APP_TOUR_ACT_PICK:
        if (q->view == APP_QUEST_SOLVE && q->battery_ok && q->current < quest_slot_count(q)) {
            const Db_Question *question = &q->battery.questions[q->current];
            App_QuestSlot *slot = &q->slots[q->current];
            for (u32 i = 0; !question->answered && i < question->alternative_count; i++) {
                if (str8_equal(question->alternatives[i].letter, question->answer)) {
                    slot->chosen = (i32) i;
                }
            }
        }
        break;
    case APP_TOUR_ACT_ANSWER:
        if (q->view == APP_QUEST_SOLVE && q->battery_ok && q->current < quest_slot_count(q) &&
            q->slots[q->current].chosen >= 0 && !q->battery.questions[q->current].answered) {
            q->act = APP_QUEST_ACT_ANSWER;
        }
        break;
    case APP_TOUR_ACT_NOTE: {
        Str8 key = app_tour_note_key(app);
        if (key.len > 0 && app->state.note < 0) {
            app_navigate(app, APP_SCREEN_NOTAS, notes_slot(app, key), APP_ENTER_OPEN);
            app->tour.note_open = true;
        }
        break;
    }
    case APP_TOUR_ACT_REVIEWED:
        if (app->state.screen == APP_SCREEN_NOTAS && app->state.note >= 0) {
            notes_mark_reviewed(app);
        }
        break;
    case APP_TOUR_ACT_PREPARE:
        app->tour.click_prepare = true; // o Cronograma faz o pedido, como no clique de verdade
        app->tour.chat_open = true;
        app->tour.chat_kind = APP_TOUR_DO_PREPARE;
        break;
    case APP_TOUR_ACT_CHAT:
        if (!app->assistant.open) {
            app_assistant_set_open(app, true);
            app->assistant.focus_input = false;
            app->tour.chat_open = true;
            app->tour.chat_kind = APP_TOUR_DO_CHAT;
        }
        break;
    case APP_TOUR_ACT_ADD:
        if (!c->chooser.open && !c->popup.modal.open) {
            config_chooser_open(app, app->tour.anchors[APP_ANCHOR_CONFIG_ADD]);
            c->chooser_focus = false;
            app->tour.chooser_open = true;
        }
        break;
    case APP_TOUR_ACT_PRE:
        c->chooser_kind = APP_CONFIG_PRE;
        break;
    case APP_TOUR_ACT_CONTINUE:
        if (c->chooser.open) {
            app_modal_close(app, &c->chooser);
            config_popup_open(app, APP_CONFIG_PRE, app->tour.anchors[APP_ANCHOR_CONFIG_ADD]);
            c->popup.focus_field = 0;
            app->tour.form_open = true;
        }
        break;
    case APP_TOUR_ACT_TYPE:
        break; // a escrita vem aos poucos (app_tour_script)
    case APP_TOUR_ACT_SATURDAY:
        c->popup.days |= 1u << 5u;
        break;
    case APP_TOUR_ACT_FAVORITE: {
        const Db_NoteSummary *note = &app->notes.note.summary;
        if (app->state.screen == APP_SCREEN_NOTAS && app->state.note >= 0 &&
            note->favorite_at.len == 0) {
            notes_set_favorite(app, note->key, true);
        }
        break;
    }
    case APP_TOUR_ACT_MAT_ADD:
        if (!app->mat.popup.modal.open) {
            material_popup_open_new(app, app->tour.anchors[APP_ANCHOR_MATERIAL_ADD], nullptr);
            app->tour.mat_popup_open = app->mat.popup.modal.open;
        }
        break;
    case APP_TOUR_ACT_SEND:
        // O pedido entra uma vez só no passeio (voltar e enviar de novo só fecha o formulário).
        app_tour_queue_example(app);
        app_modal_close(app, &c->popup.modal);
        break;
    }
    app_request_frame(app);
}

// Os cliques do roteiro da parada que já chegaram (antes da construção, como os de verdade), e o
// passo seguinte sozinho no fim das paradas que levam a ele.
static Rect tour_anchor_rect(App *app, App_Anchor anchor); // app_tutorial_desenho.c

static void app_tour_script(App *app)
{
    App_Tutorial *t = &app->tour;
    const App_TourStep *step = app_tour_step(t->step);
    if (!app_tour_running(t, step)) {
        return;
    }
    if (app->time_us < t->script_at_us) {
        app_wake_at(app, t->script_at_us);
        return;
    }
    u64 elapsed = app->time_us - t->script_at_us;
    for (u32 b = 0; b < step->beat_count; b++) {
        const App_TourBeat *beat = &step->beats[b];
        u64 pressed = app_tour_beat_at(step, b) + TOUR_MOVE_US + TOUR_PRESS_US;
        if (elapsed + TOUR_PRESS_US / 2u >= pressed && (t->acted & (1u << b)) == 0) {
            // O gesto só age com o alvo na tela: um quadro atrasado (a janela minimizada, uma carga
            // lenta) agia antes de a vista dele existir. Até ele aparecer, o roteiro espera, e os
            // gestos de depois também.
            if (rect_is_empty(tour_anchor_rect(app, beat->target))) {
                app_request_frame(app);
                break;
            }
            t->acted |= 1u << b;
            app_tour_act(app, beat->act);
        }
        if (beat->type.len > 0 && (t->acted & (1u << b)) != 0) {
            // Letra a letra; com "Reduzir movimento", o texto inteiro de uma vez.
            u64 typed = app->state.reduce_motion ? (u64) UINT32_MAX
                        : elapsed > pressed      ? (elapsed - pressed) / TOUR_TYPE_US
                                                 : 0u;
            app_tour_type(app, beat->target, beat->type, (u32) MIN(typed, (u64) UINT32_MAX));
        }
    }
    // A parada seguinte vem logo depois do último clique (ela explica o que ele fez), nas que
    // seguem sozinhas e quando o "Entendi" chegou no meio do roteiro.
    bool follows = step->auto_next || step->on_next || (t->acted & TOUR_WANTS_NEXT) != 0;
    if (follows && elapsed >= app_tour_settled_at(step) + TOUR_LEAVE_US &&
        (t->acted & TOUR_ADVANCED) == 0) {
        t->acted |= TOUR_ADVANCED;
        t->pending = APP_TOUR_NEXT;
    }
    if (elapsed < app_tour_beat_at(step, step->beat_count) + 500000u) {
        app_request_frame(app); // o cursor anda
    }
}

// Vai ao passo `step`: fecha o que a parada anterior abriu, troca o banco e a tela, e o roteiro do
// cursor recomeça.
static void app_tour_go(App *app, u32 step)
{
    App_Tutorial *t = &app->tour;
    const App_TourStep *to = app_tour_step(step);
    app_tour_close_extras(app, to);
    t->step = MIN(step, APP_TOUR_STEP_COUNT - 1u);
    t->pending = APP_TOUR_NONE; // o que a parada de antes pediu (o fim do roteiro dela) não vale
                                // para esta (o clique e o roteiro no mesmo quadro pulavam a
                                // seguinte)
    t->step_at_us = app->time_us;
    t->script_at_us = app->time_us + TOUR_SCRIPT_DELAY_US; // as que esperam: no "Entendi"
    t->scene_at_us = app->time_us + TOUR_SCENE_DELAY_US;   // a cena, depois de a janela entrar
    t->acted = 0;
    app_tour_use_demo(app, to->part == APP_TOUR_SHOW);
    if (app->state.screen != to->screen) {
        app_navigate(app, to->screen, -1, APP_ENTER_MENU);
    }
    app_request_frame(app);
}

// A marca de visto do tutorial `chapter` no banco de verdade (e nas bússolas): o instante, ou
// "ignorado" (o "Ignorar" da bússola).
static void app_tour_mark_seen(App *app, u32 chapter, bool ignored)
{
    App_TourBeacons *b = &app->tour.beacons;
    b->seen |= (u16) (1u << chapter);
    Str8 when = ignored ? S8("ignorado") : app_datetime_format_iso(app->frame_arena, app->local);
    // Pela fila das preferências: com o banco ocupado, ela grava depois, em vez de a marca se
    // perder e a bússola voltar na próxima abertura; a recusa de vez avisa.
    if (app->db != nullptr) {
        app_setting_write(app, APP_TOUR_CHAPTERS[chapter].key, when);
    }
}

// O fim (`done`: até a última parada; senão, deixado no meio): o banco de verdade volta, o exemplo
// fecha, a camada some e a tela volta à de antes (o da primeira abertura acaba em Configurações).
// Visto, a bússola dele some; deixado no meio, ela some até o app fechar.
static void app_tour_finish(App *app, bool done)
{
    App_Tutorial *t = &app->tour;
    static const App_TourStep NONE = {0};
    app_tour_close_extras(app, &NONE);
    app_tour_use_demo(app, false);
    if (app->assistant.open) {
        app_assistant_set_open(app, false);
    }
    if (done) {
        app_tour_mark_seen(app, t->chapter, false);
        if (t->chapter == APP_TOUR_INICIO) {
            app_tour_mark_seen(app, APP_TOUR_CONFIGURACOES, false); // as Configurações vieram nele
        } else if (t->chapter == APP_TOUR_COMPLETO) {
            // O completo é feito das paradas dos módulos: visto inteiro, eles também (o painel
            // Tutoriais continuava dizendo "ainda não visto" em todos).
            for (u32 c = APP_TOUR_CRONOGRAMA; c < APP_TOUR_CHAPTER_COUNT; c++) {
                if ((APP_TOUR_MODULES & (1u << c)) != 0 &&
                    ((u32) t->beacons.seen & (1u << c)) == 0) {
                    app_tour_mark_seen(app, c, false);
                }
            }
        }
    } else {
        t->beacons.dismissed |= (u16) (1u << t->chapter);
    }
    App_Screen back = t->chapter == APP_TOUR_INICIO ? APP_SCREEN_CONFIGURACOES : t->real_screen;
    if (app->state.screen != back) {
        app_navigate(app, back, -1, APP_ENTER_MENU);
    }
    // O edital na fila e nenhum estudado ainda: o assistente abre com o pedido de análise pronto
    // (o dono envia; é o primeiro trabalho do agente).
    if (app_tour_analysis_due(app)) {
        app_tour_propose_analysis(app);
    }
    t->leaving = true;
    t->left_at_us = app->time_us;
    app_request_frame(app);
}

static void app_tour_apply(App *app)
{
    App_Tutorial *t = &app->tour;
    // O cartão de uma bússola ou o painel Tutoriais mandou começar um.
    if (t->beacons.start > 0 && !t->active) {
        u32 chapter = t->beacons.start - 1u;
        t->beacons.start = 0;
        t->beacons.card_open = false;
        (void) app_tutorial_start(app, (App_TourChapter) chapter, 0);
    }
    App_TourAction action = (App_TourAction) t->pending;
    t->pending = APP_TOUR_NONE;
    if (!t->active || t->leaving) {
        return;
    }
    app_tour_sync(app);
    app_tour_script(app);
    const App_TourStep *now = app_tour_step(t->step);
    switch (action) {
    case APP_TOUR_NONE:
        break;
    case APP_TOUR_NEXT: {
        // A demonstração não se pula: nas paradas que levam adiante com um clique, o "Entendi"
        // solta o cursor, que clica, e a seguinte vem sozinha; com o roteiro no meio, ela vem
        // quando ele termina.
        if (now->beat_count > 0 && t->on_demo && (t->acted & TOUR_ADVANCED) == 0) {
            if (now->on_next && (t->acted & TOUR_STARTED) == 0) {
                t->acted |= TOUR_STARTED;
                t->script_at_us = app->time_us + 100000u;
                app_request_frame(app);
                break;
            }
            bool started = app->time_us >= t->script_at_us;
            u64 elapsed = started ? app->time_us - t->script_at_us : 0u;
            if (!started || elapsed < app_tour_settled_at(now) + TOUR_LEAVE_US) {
                t->acted |= TOUR_WANTS_NEXT;
                app_request_frame(app);
                break;
            }
        }
        u32 next = app_tour_next_in(t->step, t->chapter, +1);
        if (next >= APP_TOUR_STEP_COUNT) {
            app_tour_finish(app, true);
        } else {
            app_tour_go(app, next);
        }
        break;
    }
    case APP_TOUR_BACK: {
        // Só dentro da mesma parte: o fim no banco de verdade não volta ao exemplo.
        u32 prev = app_tour_next_in(t->step, t->chapter, -1);
        if (prev < APP_TOUR_STEP_COUNT && app_tour_step(prev)->part == now->part) {
            app_tour_go(app, prev);
        }
        break;
    }
    case APP_TOUR_SKIP:
        if (t->chapter != APP_TOUR_INICIO) {
            app_tour_finish(app, false);
        }
        break;
    }
    // As âncoras do primeiro à vista: a tela marca de novo neste quadro (o primeiro que desenhar),
    // depois dos cliques do cursor, que usam as do quadro anterior.
    t->anchors[APP_ANCHOR_MAT_ROW] = 0;
    t->anchors[APP_ANCHOR_EDITAL_LEAF] = 0;
}

// O tutorial fica com o teclado e o texto digitado (as telas e os campos atrás não recebem).
static bool app_tour_holds(const App *app) { return app->tour.active && !app->tour.leaving; }

// As teclas do tutorial: Enter, Espaço e → seguem; ← volta; Esc sai (menos do da primeira
// abertura). As outras ficam com ele (as telas atrás não respondem), menos o Ctrl+Q (sair do app).
static i32 app_tour_key(App *app, const InputEvent *event)
{
    App_Tutorial *t = &app->tour;
    if (!app_tour_holds(app)) {
        return 0;
    }
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods == MOD_CTRL && event->key == KEY_Q) {
        return 0;
    }
    // O Tab anda pelos controles do tutorial (a camada é modal: o foco não sai dela), e Enter ou
    // Espaço num controle com o foco do teclado o acionam, em vez de avançar (o "Copiar instruções"
    // do fim não se alcançava pelo teclado).
    UI_Id focus = ui_focus_id(app->ui);
    bool on_control = focus != 0 && ui_signal(app->ui, focus).focus_visible;
    if (event->key == KEY_TAB && (mods == 0 || mods == MOD_SHIFT)) {
        return -1;
    }
    if ((event->key == KEY_ENTER || event->key == KEY_SPACE) && mods == 0 && on_control) {
        return -1;
    }
    if (mods != 0 || event->repeat) {
        return 1;
    }
    switch (event->key) {
    case KEY_ENTER:
    case KEY_SPACE:
    case KEY_RIGHT:
        t->pending = APP_TOUR_NEXT;
        break;
    case KEY_LEFT:
        t->pending = APP_TOUR_BACK;
        break;
    case KEY_ESCAPE:
        t->pending = APP_TOUR_SKIP;
        break;
    default:
        break;
    }
    return 1;
}

// ---- As bússolas --------------------------------------------------------------------------------
// Nas telas dos módulos, a bússola no canto de cima oferece o tour completo (depois do da primeira
// abertura, até ele ser visto ou ignorado): na primeira vez na tela, com a dica ao lado; o clique
// abre o cartão, com "Ignorar" (some de vez) e "Começar".

// As marcas de visto do banco de verdade, lidas uma vez.
static void app_tour_seen_load(App *app)
{
    App_TourBeacons *b = &app->tour.beacons;
    if (b->loaded || app->db == nullptr || app->tour.active) {
        return;
    }
    b->loaded = true;
    for (u32 c = 0; c < APP_TOUR_CHAPTER_COUNT; c++) {
        Str8 value = {0};
        Str8 error = {0};
        if (db_get_setting(app->db, app->frame_arena, str8_cstr(APP_TOUR_CHAPTERS[c].key), &value,
                           &error) &&
            value.len > 0) {
            b->seen |= (u16) (1u << c);
        }
    }
}

// O tutorial que a bússola da tela oferece agora; APP_TOUR_CHAPTER_COUNT se nenhum.
static u32 app_tour_beacon_chapter(App *app)
{
    App_Tutorial *t = &app->tour;
    if (t->active || app->db == nullptr || ui_modal_active(app->ui)) {
        return APP_TOUR_CHAPTER_COUNT;
    }
    app_tour_seen_load(
        app); // A do tour completo, nas telas dos módulos dele, até ele ser visto ou ignorado.
    const App_TourBeacons *b = &t->beacons;
    bool first_seen = ((u32) b->seen & (1u << APP_TOUR_INICIO)) != 0 || b->forced;
    u32 module = app_tour_chapter_of(app->state.screen);
    bool in_tour = module < APP_TOUR_CHAPTER_COUNT && (APP_TOUR_MODULES & (1u << module)) != 0;
    if (!first_seen || !in_tour ||
        (((u32) b->seen | (u32) b->dismissed) & (1u << APP_TOUR_COMPLETO)) != 0) {
        return APP_TOUR_CHAPTER_COUNT;
    }
    return APP_TOUR_COMPLETO;
}

void app_tutorial_beacons(App *app)
{
    ASSERT(app != nullptr);
    app->tour.beacons.forced = true;
}

// ---- Começo e fim ---------------------------------------------------------------------------

bool app_tutorial_seen(App *app)
{
    ASSERT(app != nullptr);
    if (app->db == nullptr) {
        return true; // sem banco não há o que mostrar: o app mostra o motivo
    }
    Str8 value = {0};
    Str8 error = {0};
    return db_get_setting(app->db, app->frame_arena, str8_cstr(APP_TOUR_CHAPTERS[0].key), &value,
                          &error) &&
           value.len > 0;
}

// O lugar de onde a pessoa saiu, guardado no começo (app_tutorial_start): a nota aberta em Notas e
// o dia escolhido no Cronograma, pela chave (o banco de verdade foi relido: os índices de antes não
// valem); senão, a rolagem da página. E o foco no controle que abriu o tutorial.
static void app_tour_save_return(App *app, App_Tutorial *t)
{
    Str8 target = {0};
    if (app->state.screen == APP_SCREEN_NOTAS && app->state.note >= 0 &&
        app->notes.open == app->state.note) {
        target = app->notes.note.summary.key;
    } else if (app->state.screen == APP_SCREEN_CRONOGRAMA && app->crono_started &&
               app->crono_day != app->today) {
        target = app_date_format_iso(app->frame_arena, app_date_from_days(app->crono_day));
    }
    if (target.len > 0 && target.len <= sizeof(t->return_target)) {
        memcpy(t->return_target, target.data, target.len);
        t->return_target_len = (u16) target.len;
    }
    t->return_scroll = ui_scroll(app->ui, app->content_id).offset;
    t->return_focus = ui_focus_id(app->ui);
    t->return_focus_visible =
        t->return_focus != 0 && ui_signal(app->ui, t->return_focus).focus_visible;
}

// Devolve o lugar guardado, se o tutorial volta à tela de onde saiu: o alvo pelo caminho do
// "mostrar" do agente (app_agent_show_apply abre a nota ou o dia como um clique), ou a rolagem
// (animada: o conteúdo de verdade acaba de chegar); e o foco.
static void app_tour_return(App *app)
{
    const App_Tutorial *t = &app->tour;
    if (app->state.screen != t->real_screen) {
        return; // a primeira abertura acaba nas Configurações
    }
    if (t->return_target_len > 0) {
        app->agent_show.pending = true;
        app->agent_show.screen = t->real_screen;
        app->agent_show.what = APP_SIMULADO_CARTAO;
        memcpy(app->agent_show.target, t->return_target, t->return_target_len);
        app->agent_show.target_len = t->return_target_len;
    } else if (t->return_scroll > 0.5f) {
        ui_scroll_to(app->ui, app->content_id, t->return_scroll, ui_motion(UI_DURATION_MEDIUM));
    }
    if (t->return_focus != 0) {
        ui_focus_set(app->ui, t->return_focus, t->return_focus_visible);
    }
    app_request_frame(app);
}

bool app_tutorial_start(App *app, App_TourChapter chapter, u32 step)
{
    ASSERT(app != nullptr && chapter < APP_TOUR_CHAPTER_COUNT);
    App_Tutorial *t = &app->tour;
    if (app->db == nullptr || t->active) {
        return false;
    }
    App_TourBeacons beacons = t->beacons; // as bússolas ficam de um tutorial para o outro
    beacons.card_open = false;
    App_Tutorial place = {0};
    app_tour_save_return(app, &place);
    *t = (App_Tutorial) {.active = true,
                         .chapter = chapter,
                         .real = app->db,
                         .real_screen = app->state.screen,
                         .block_open = -1,
                         .menu_screen = APP_SCREEN_COUNT,
                         .beacons = beacons};
    memcpy(t->return_target, place.return_target, place.return_target_len);
    t->return_target_len = place.return_target_len;
    t->return_scroll = place.return_scroll;
    t->return_focus = place.return_focus;
    t->return_focus_visible = place.return_focus_visible;
    if (!app_tour_demo_open(app)) {
        // Sem o exemplo, o passeio mostraria os textos de Vila Aurora sobre os dados do dono: não
        // começa, e nada fica marcado como visto.
        *t = (App_Tutorial) {.beacons = beacons};
        app_notice(app, S8("Não foi possível abrir o exemplo do tutorial. Tente de novo; o "
                           "motivo ficou no registro do app."));
        return false;
    }
    u32 first = app_tour_next_in(APP_TOUR_STEP_COUNT, chapter, +1);
    for (u32 i = 0; i < step && app_tour_next_in(first, chapter, +1) < APP_TOUR_STEP_COUNT; i++) {
        first = app_tour_next_in(first, chapter, +1);
    }
    app_tour_go(app, first);
    t->shown_step = t->step;
    LOG_INFO("tutorial %s: passo %u", APP_TOUR_CHAPTERS[chapter].key, (unsigned) step);
    return true;
}

// O app fecha no meio do tutorial: o banco de verdade volta (a marca de fechamento é dele) e o
// exemplo é fechado; o da primeira abertura aparece de novo na próxima.
static void app_tour_destroy(App *app)
{
    App_Tutorial *t = &app->tour;
    if (t->real != nullptr) {
        app->db = t->real;
    }
    app_tour_demo_close(app);
    t->active = false;
}

// Depois da camada sumir: o tutorial acaba.
static void app_tour_end_if_gone(App *app)
{
    App_Tutorial *t = &app->tour;
    if (t->active && t->leaving && app->time_us - t->left_at_us <= 400000u) {
        // A camada já saiu: o fim vem num despertar próprio, sem esperar outro evento (o exemplo
        // ficava aberto e o tutorial ativo até o mouse andar).
        app_wake_at(app, t->left_at_us + 400001u);
        return;
    }
    if (t->active && t->leaving) {
        app_tour_demo_close(app);
        app_tour_return(app);
        App_TourBeacons beacons = t->beacons;
        *t = (App_Tutorial) {.beacons = beacons};
        LOG_INFO("tutorial concluído");
    }
}
