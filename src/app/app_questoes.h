// app_questoes.h — o estado da aba Questões (screens/questoes*.c, app_questoes.c): a aba (acervo
// matéria → tópico → questões, histórico), o resolver (treino), o fim da bateria e a
// revisão dos erros. Incluído por app_internal.h; nada aqui é contrato com
// outros módulos (o contrato é app_open_battery em app.h).
#ifndef APP_QUESTOES_H
#define APP_QUESTOES_H

#define APP_QUEST_KEY_MAX 64u // chave de bateria ou de questão (brain/API/conteudo/README.md)
#define APP_QUEST_ALT_MAX 5u  // Db: DB_QUESTION_ALTERNATIVES_MAX

typedef enum : u8 {
    APP_QUEST_HOME,  // a aba: acervo, histórico
    APP_QUEST_SOLVE, // uma questão da bateria (ou da prática): resolver ou, respondida, a correção
    APP_QUEST_END,   // o fim da bateria
    APP_QUEST_DISC,  // uma discursiva aberta (screens/discursivas.c; o estado em App.disc)
} App_QuestView;

// As abas da capa.
typedef enum : u8 {
    APP_QUEST_TAB_STOCK,   // acervo: matérias → tópicos → questões
    APP_QUEST_TAB_HISTORY, // as baterias feitas: hoje e as anteriores
    APP_QUEST_TAB_COUNT,
} App_QuestTab;

// O que um clique pede (tratado no começo do quadro seguinte, antes da construção: a bateria
// não muda no meio dela). Escolher, riscar, trocar de aba e abrir o acervo são só da tela e
// valem na hora.
typedef enum : u8 {
    APP_QUEST_ACT_NONE,
    APP_QUEST_ACT_ANSWER,
    APP_QUEST_ACT_SKIP,
    APP_QUEST_ACT_MARK,
    APP_QUEST_ACT_NEXT,
    APP_QUEST_ACT_GOTO,       // act_arg: a questão
    APP_QUEST_ACT_DIFFICULTY, // act_arg: 1 a 3
    APP_QUEST_ACT_BACK,
    APP_QUEST_ACT_REVIEW,       // rever as erradas e as marcadas (o resolver, em `reviewing`)
    APP_QUEST_ACT_OPEN_TOPIC,   // abrir o item no Edital: a chave do tópico vai em topic
    APP_QUEST_ACT_HOME_TAB,     // act_arg: App_QuestTab
    APP_QUEST_ACT_HOME_MATERIA, // act_arg: a matéria (índice em Db_QuestionsHome.materias)
    APP_QUEST_ACT_HOME_TOPIC,   // act_arg: o tópico (índice em topics da matéria aberta)
    APP_QUEST_ACT_HOME_UP,      // sobe um nível no acervo
    APP_QUEST_ACT_PRACTICE,     // act_arg: a questão da lista do tópico em que começa
    APP_QUEST_ACT_RESET,        // responder de novo a questão mostrada (uma tentativa nova)
    APP_QUEST_ACT_RETRY,        // ler de novo a bateria ou o resultado que não abriu
} App_QuestAct;

// O que a tela guarda de cada questão da bateria aberta (a tentativa já feita vem do banco).
typedef struct App_QuestSlot {
    i32 chosen;     // índice da alternativa escolhida (certo/errado: 0 = certo, 1 = errado); -1 =
                    // nenhuma
    u8 struck;      // alternativas riscadas (um bit por índice)
    u64 spent_us;   // tempo já gasto na questão antes do intervalo em curso
    i32 difficulty; // dificuldade percebida escolhida nesta sessão (0 = nenhuma, 1..3)
} App_QuestSlot;

// Um grupo da lista de um assunto: o subtópico (a chave e o nome; `general`, as do assunto em
// geral) e as faixas dele nas duas listas.
typedef struct App_QuestGroup {
    Str8 key;
    Str8 name;
    bool general;
    u32 first, count;           // em topic_list
    u32 disc_first, disc_count; // em topic_discs
} App_QuestGroup;

typedef struct App_Quest {
    App_QuestView view;
    // De onde a bateria foi aberta (app_open_battery): o "voltar" e o "Voltar a ..." levam para lá;
    // `from_other` falso = aberta na própria aba (o voltar é a aba).
    App_Screen origin;
    bool from_other;
    // A aba (arenas: a carga da aba, a bateria aberta e o resumo do fim).
    Arena *home_arena;
    Arena *battery_arena;
    Arena *result_arena;
    Arena *list_arena; // a lista de questões do tópico aberto e a da revisão
    bool home_loaded;  // a carga da aba foi feita (com ou sem erro)
    bool stale;        // outro processo gravou, ou o app gravou: recarregar ao construir a aba
    Str8 home_error;
    Db_QuestionsHome home;
    u8 home_tab;     // App_QuestTab
    f32 seen_total;  // a fração respondida vista da última vez (a barra do cabeçalho)
    i32 nav_materia; // o acervo: a matéria aberta (índice em home.materias); -1 = a lista delas
    i32 nav_topic;   // o tópico aberto (índice em topics); -1 = a lista de tópicos
    // O item do Edital a abrir no acervo (o "Ver as questões" do menu do tópico): na carga da capa,
    // a matéria e o assunto que o contêm (0 = nenhum).
    u8 goto_item[255];
    u8 goto_item_len;
    Db_QuestionList topic_list;    // as questões do tópico aberto (em list_arena)
    Db_DiscursiveList topic_discs; // as discursivas dele, depois das objetivas (em list_arena)
    // Os subtópicos da lista do assunto aberto: as duas listas vêm reordenadas pelo grupo (as do
    // assunto em geral primeiro, sem separador; depois cada filho dele no edital, na ordem do
    // edital), e cada grupo diz onde começam as suas (em list_arena). `collapsed`: os grupos
    // recolhidos (o hash da chave; só na sessão).
    App_QuestGroup *groups;
    u32 group_count;
    u64 collapsed[64];
    u32 collapsed_count;
    Str8 list_error;
    // A rolagem da capa quando uma discursiva do tópico foi aberta: o voltar a devolve (< 0 =
    // nenhuma).
    f32 home_scroll;
    // A prática: as questões do tópico, fora de bateria, resolvidas como uma bateria sem chave (a
    // tentativa fica sem bateria; a já respondida aparece com a última tentativa). Termina
    // voltando à capa.
    bool practice;
    // A bateria pausada (o botão do rodapé ou P): o cronômetro para; continuar, responder ou ir a
    // outra questão o retoma. A prática não tem cronômetro.
    bool paused;
    // A bateria aberta.
    u8 key[APP_QUEST_KEY_MAX];
    u8 key_len;                    // 0 = nenhuma bateria aberta
    u8 request[APP_QUEST_KEY_MAX]; // app_open_battery: abrir esta no próximo quadro (0 = nenhum)
    u8 request_len;
    bool battery_ok;    // `battery` está carregada
    Str8 battery_error; // em battery_arena
    Db_Battery battery;
    // As discursivas da bateria (migração 42), depois das objetivas: o lugar `question_count + i`
    // da tira é a discursiva `i`, mostrada dentro do resolver pela página dela (App.disc, com
    // `embedded`). Relidas sozinhas (em discs_arena) quando uma delas muda (`discs_stale`).
    Arena *discs_arena;
    Db_DiscursiveList battery_discs;
    bool discs_stale;
    // A última leitura das discursivas falhou: a lista é a última boa (vazia, na primeira), a tela
    // avisa e a bateria não conclui até uma releitura dar certo.
    bool discs_error;
    App_QuestSlot *slots; // por questão, em battery_arena
    u32 current;          // a questão mostrada
    u64 since_us;         // início do intervalo em curso na questão mostrada
    u64 opened_us;        // quando a bateria foi aberta (o "Na bateria" soma ao já gasto)
    // O que a tela mostra do documento: enunciado, texto-base e explicação da questão `docs_for`.
    App_Doc *doc_statement;
    App_Doc *doc_text;
    App_Doc *doc_explain;
    u32 docs_for; // índice da questão dos documentos; UINT32_MAX = nenhum
    // A revisão (o fim pediu "Rever questões"): o resolver, na correção, anda só entre as erradas
    // e as marcadas, e sai (Esc, ou a Próxima depois da última) de volta ao fim.
    bool reviewing;
    // O fim.
    bool result_ok;
    Str8 result_error;
    Db_BatteryResult result;
    // O ciclo da tela: o que a tela anterior pediu de foco e de rolagem.
    App_QuestAct act;
    i32 act_arg;
    bool request_review; // o pedido de abrir a bateria já cai na revisão dos erros
    u8 topic[255];       // OPEN_TOPIC: a chave do item no edital
    u8 topic_len;
    UI_Id alt_ids[APP_QUEST_ALT_MAX]; // as alternativas construídas no quadro anterior (teclado e
                                      // clique direito)
    u32 alt_count;
    u64 built_us;    // o último quadro em que o resolver foi construído
    bool scroll_top; // voltar o contêiner rolável ao topo no próximo quadro
    // Respondida agora: a página rola até o enunciado (a explicação e as alternativas logo abaixo).
    bool scroll_answer;
} App_Quest;

#endif
