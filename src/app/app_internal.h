// app_internal.h — tipos internos do app, compartilhados pelas partes da implementação.
//
// Incluído só por app.c, antes das partes (build em unidade única). Nada aqui é contrato com
// outros módulos: o contrato é app.h.

#ifndef APP_INTERNAL_H
#define APP_INTERNAL_H

#include "app/app.h"

// Str8 de um literal em inicializadores estáticos (S8 é um literal composto, que não é
// expressão constante).
#define APP_STR8_INIT(literal) {(const u8 *) ("" literal ""), sizeof(literal) - 1}

#include "app_tema.h"

// ---- Geometria do quadro (dp) ----------------------------------------------------------
// Pontos de quebra de docs/design-visual.md ("Janela, coluna e pontos de quebra").

typedef struct App_Layout {
    f32 width, height; // janela
    bool narrow;       // janela estreita ou baixa: o trilho é obrigatório (sem o botão de expandir)
    bool rail;         // menu em trilho de 64 dp (janela estreita ou baixa, ou recolhido pelo dono)
    bool compact;      // cabeçalho, cartões e faixa compactos (coluna estreita)
    // A troca entre o menu largo (0) e o trilho (1), animada (app_layout_fold): a largura do menu e
    // a da coluna seguem este valor; `rail` é o destino.
    f32 fold;
    f32 menu;   // largura do menu, com a linha da borda
    f32 margin; // margem lateral da coluna
    f32 column; // largura da coluna de conteúdo
    f32 top;    // topo do cabeçalho das telas do menu
} App_Layout;

// ---- Edital carregado ------------------------------------------------------------------

typedef struct App_Materia {
    Db_Item *item;
    App_Icon icon;     // do banco (campo icone) ou o de reserva
    u32 color;         // índice em App_Theme.subjects
    u32 accuracy_goal; // a meta de acerto da matéria (meta.acerto, a personalização); 0 = nenhuma
    u32 complete;      // assuntos (filhos diretos) com todas as folhas concluídas
    Db_Item *focus;    // linha que é a parada do Tab da árvore; nullptr = o primeiro assunto
    f32 seen_bar;      // fração da barra do cartão na última vez que a lista foi vista
    bool first_visit;  // nenhum grupo da matéria foi aberto nem fechado ainda
    // A mesma matéria na aba Materiais, lembrada durante a sessão.
    u64 lines_key; // a largura, a escala e as colunas em que Db_Item.lines da árvore foram medidas
    u64 mat_focus; // UI_Id da linha (ou do controle) que é a parada do Tab da lista; 0 = a 1ª
    u64 mat_focus_group; // UI_Id do cabeçalho do grupo dela (a parada quando o grupo fecha)
    u8 mat_focus_part;   // App_MatPart
    f32 mat_seen_bar;    // fração da barra do cartão na última vez que a lista foi vista
    bool mat_open;       // aberta na aba Materiais (várias ao mesmo tempo; só na sessão)
    bool quest_open;     // aberta no acervo da aba Questões (só na sessão)
} App_Materia;

// Uma linha construída da árvore da matéria (cabeçalho de assunto ou tópico), na ordem da tela.
// Os cliques e o teclado do quadro seguinte são resolvidos com esta tabela, antes de a matéria
// ser construída de novo: o quadro inteiro já sai com o estado novo.
typedef struct App_TreeRow {
    UI_Id id;
    Db_Item *item;
    Db_Item *parent; // nullptr nos assuntos (1º nível)
    i32 materia;     // a matéria da linha (App.materias): várias abertas ao mesmo tempo
    bool navigable;  // visível de fato (fora de grupos e matérias fechando): entra nas setas
} App_TreeRow;

// ---- Navegação ---------------------------------------------------------------------------

// Como a tela atual foi aberta: decide a entrada animada dela (docs/design-visual.md,
// "Movimento").
typedef enum : u8 {
    APP_ENTER_NONE, // abertura do app, troca de tema ou escala: entra pronta
    APP_ENTER_MENU, // pelo menu ou Ctrl+N: alfa e y +8 → 0
    APP_ENTER_OPEN, // matéria aberta: alfa e x +16 → 0
    APP_ENTER_BACK, // volta à lista: alfa e x −16 → 0
} App_Enter;

// Faixa do zoom (app_set_zoom, atalhos e a preferência "escala" lida do banco).
#define APP_ZOOM_MIN 0.5f
#define APP_ZOOM_MAX 3.0f

// O que o usuário escolhe; muda por atalho, por clique ou pelas funções app_set_*.
typedef struct App_State {
    App_Screen screen;
    // A tela foi aberta pelo Cronograma (o Edital por uma linha "No edital", a leitura de uma nota,
    // um simulado): o voltar diz "Cronograma" e volta para lá (app_go_back), e o menu continua em
    // Cronograma.
    bool from_crono;
    // O Edital veio do "No edital" de uma nota: o voltar diz "Notas" e volta à leitura, e o menu
    // continua em Notas.
    bool from_note;
    // Aba Notas: a nota aberta na leitura (App_NoteOpen.index, a ordem em que as notas foram
    // abertas na sessão); -1 = a lista.
    i32 note;
    App_ThemeChoice theme;
    f32 zoom;           // multiplica a escala do sistema; em [APP_ZOOM_MIN, APP_ZOOM_MAX]
    bool perf_panel;    // painel de desempenho (F12)
    bool reduce_motion; // "Reduzir movimento": as animações assentam na hora
    // Edital: as colunas das questões feitas e do acerto escondidas (a opção do rodapé).
    bool hide_questions;
    bool menu_collapsed; // o dono recolheu o menu no botão do canto (ou Ctrl+B): o trilho
    bool skip_updates;   // "Procurar atualizações" desligado: nem busca nem instalação sozinha
} App_State;

// ---- Ações desfazíveis --------------------------------------------------------------------

typedef enum : u8 {
    APP_UNDO_NONE,
    APP_UNDO_DELETE_MATERIAL, // "Excluir" no popup de um material
    APP_UNDO_REVIEW_NOTE,     // "Marcar como revisada" numa nota
} App_UndoKind;

typedef struct App_Showcase App_Showcase;

typedef struct App_Undo {
    App_UndoKind kind;
    u64 expires_us; // o "Desfazer" some neste instante
    // APP_UNDO_DELETE_MATERIAL: a chave do material excluído (em App.undo_arena).
    Str8 material;
    // APP_UNDO_REVIEW_NOTE: a nota (em App.undo_arena), o registro da revisão e o que a nota
    // mostrava antes dela (a última revisão e a versão lida).
    Str8 note;
    i64 review_id;
    Str8 last_review_at;
    i32 reviewed_version;
} App_Undo;

// ---- Gravações adiadas ---------------------------------------------------------------------
// Uma gravação do dono que achou o banco ocupado por outro processo (DB_FAILURE_BUSY: um agente
// importando) não se perde: vai para a fila, com tudo copiado por valor (chaves, não ponteiros), e
// é refeita fora da construção do quadro, na ordem, até o banco aceitar (app_writes_run). Enquanto
// a fila não esvazia, as gravações novas entram atrás dela (a ordem do dono vale). A tela não
// mostra o que não foi gravado: quando a gravação passa, a geração do domínio sobe e as telas
// relêem.

typedef enum : u8 {
    // O 0 era a marcação do dono no Edital (db_set_done), que saiu (só o agente marca o estudado):
    // uma fila guardada por uma versão anterior com ela a descarta (app_writes_load).
    APP_WRITE_OPEN = 1,         // db_set_open: text[0] (o item), flag (aberto)
    APP_WRITE_CRONO_TASK,       // db_set_crono_task: text[0..2] (data, bloco, tarefa), number,
                                // text[3] (o instante)
    APP_WRITE_MATERIAL_STUDIED, // db_set_material_studied: text[0] (material), flag, text[1]
    APP_WRITE_SETTING,          // db_set_setting: text[0] (chave), text[1] (valor)
    APP_WRITE_NOTE_FAVORITE,    // db_set_note_favorite: text[0] (nota), flag, text[1] (agora)
    APP_WRITE_QUESTION_MARKED,  // db_set_question_marked: text[0] (questão), flag, text[1]
    APP_WRITE_ATTEMPT,          // db_add_attempt: attempt (os textos dele em text[0..4])
    APP_WRITE_NOTE_OPENED,      // db_mark_note_opened: text[0] (nota), text[1] (o instante)
    APP_WRITE_NOTE_REVIEWED,    // db_mark_note_reviewed: text[0] (nota), number (versão), text[1]
                                // (agora); com text[2] (desde), db_replace_note_review
    APP_WRITE_NOTE_UNREVIEWED,  // db_unmark_note_reviewed_since: text[0] (nota), text[1] (desde)
    APP_WRITE_NOTE_UNDO_REVIEW, // db_unmark_note_reviewed: number (a revisão)
    APP_WRITE_ACTIVE_CARGO,     // db_set_active_cargo: text[0] (o cargo); o edital é relido
    APP_WRITE_REQUEST_CREATE,   // import_request: number (o tipo), text[0] (o PDF; vazio: nenhum),
                                // text[1] (parâmetros), text[2] (agora)
    APP_WRITE_REQUEST_CANCEL,   // db_request_update para cancelado: number (o pedido), text[0]
    APP_WRITE_MATERIAL_SAVE,    // db_save_material: text[0..7] (chave, visto, agora, item, tipo,
                                // título, link, descrição), number (os segundos)
    APP_WRITE_MATERIAL_DELETE,  // db_delete_material: text[0] (material), text[1] (agora), text[2]
                                // (o visto)
    APP_WRITE_MATERIAL_RESTORE, // db_restore_material: text[0] (material)
    APP_WRITE_DISC_CHECKED,     // db_discursive_set_checked: number (a resposta), flag (certa),
                                // text[0] (agora)
    APP_WRITE_DISC_PERCEIVED,   // db_discursive_set_perceived: number (a resposta), text[0]
    APP_WRITE_DISC_MARKED,      // db_discursive_set_marked: text[0] (discursiva), flag, text[1]
    APP_WRITE_DISC_DRAFT,       // db_disc_draft_save: text[0..3] (discursiva, texto, os estilos
                                // (um byte por byte; vazio: simples), agora), number (segundos),
                                // paragraph
    APP_WRITE_SIM_DRAFT,        // db_simulado_save_draft: number (a sessão), text[0..5]
                                // (discursiva, texto, os estilos, o instante, as linhas da folha
                                // em u32, os segundos em decimal), paragraph
    APP_WRITE_REQUEST_STORED,   // db_request_create com o PDF já guardado (import_request_pdf):
                              // number (o tipo), text[0..4] (o arquivo, o sha256, o nome original,
                              // os parâmetros, agora); o REQUEST_CREATE de antes fica para o
                              // arquivo de recuperação antigo e o pedido sem PDF
    APP_WRITE_NOTIF_END,  // db_notification_finish: number (a notificação), text[0] (o
                          // Db_NotifState em decimal), text[1] (agora), text[2] (a versão
                          // em decimal; "0": qualquer)
    APP_WRITE_INK_ADD,    // db_ink_add: number (o id), flag (o marca-texto), text[0..5] (o escopo,
                          // a questão, os pontos, o instante, a cor "#rrggbb", a espessura)
    APP_WRITE_INK_DELETE, // db_ink_delete: text[0] (os ids, 8 bytes cada, little-endian)
    APP_WRITE_INK_CLEAR,  // db_ink_clear: text[0] (o escopo)
    APP_WRITE_KIND_COUNT,
} App_WriteKind;

#define APP_WRITE_TEXTS 8u

// O aviso de um Salvar de material que o banco recusou sem motivo de campo: o conteúdo mudou.
#define MAT_CHANGED_TEXT                                                                          \
    "Os materiais mudaram no banco (uma importação com o app aberto). Reabra o popup para ver a " \
    "versão nova."

typedef struct App_Write App_Write;
struct App_Write {
    App_Write *next;
    App_WriteKind kind;
    // O que a gravação muda: a geração que sobe quando ela passa (DB_DOMAIN_COUNT: nada que as
    // telas mostram).
    Db_Domain domain;
    Str8 text[APP_WRITE_TEXTS];
    i64 number;
    bool flag;
    u8 paragraph;          // APP_WRITE_DISC_DRAFT: o estilo do primeiro parágrafo
    Db_AttemptNew attempt; // APP_WRITE_ATTEMPT (os textos apontam para `text`)
};

typedef struct App_Writes {
    Arena *arena; // as cópias (zerada quando a fila esvazia)
    App_Write *first;
    App_Write *last;
    u32 count;
    u64 since_us;    // a primeira da fila ficou pendente neste instante
    u64 retry_at_us; // a próxima tentativa
    bool noticed;    // o aviso de que o banco está ocupado já apareceu
    bool refused;    // alguma saiu recusada (com o aviso dela) desde que a fila começou
} App_Writes;

// ---- Cronograma ----------------------------------------------------------------------------

// Uma linha do plano construída no quadro anterior, na ordem do teclado (cabeçalho → "No edital" →
// próximo cabeçalho …): as setas do quadro seguinte são resolvidas com esta tabela, como a árvore
// da matéria.
typedef enum : u8 {
    APP_CRONO_ROW_HEAD,  // cabeçalho de um bloco
    APP_CRONO_ROW_TOPIC, // linha "No edital" (`index` em Db_CronoBlock.topics)
} App_CronoRowKind;

typedef struct App_CronoRow {
    UI_Id id;
    App_CronoRowKind kind;
    u32 block; // índice em Db_CronoDay.blocks
    u32 index;
} App_CronoRow;

// O aberto ou recolhido de um bloco, lembrado durante a sessão (nunca gravado); sem registro, o
// bloco está recolhido.
typedef struct App_CronoOpen App_CronoOpen;
struct App_CronoOpen {
    App_CronoOpen *next;
    i64 day;
    Str8 key;
    bool open;
};

// ---- Menu de contexto --------------------------------------------------------------------------
// O clique direito sobre o texto de um documento (app_menu.c).

typedef enum : u8 {
    APP_MENU_COPY,           // Copiar (a seleção)
    APP_MENU_SELECT_ALL,     // Selecionar tudo
    APP_MENU_COPY_MARKDOWN,  // Copiar a nota em Markdown (leitura de uma nota)
    APP_MENU_REVIEW,         // Marcar como revisada (idem)
    APP_MENU_FAVORITE,       // Favoritar ou tirar das favoritas (idem)
    APP_MENU_ITEM_NOTES,     // um tópico do Edital: as notas dele (o filtro "Notas sobre")
    APP_MENU_ITEM_MATERIALS, // os materiais (a matéria dele aberta em Materiais)
    APP_MENU_ITEM_QUESTIONS, // as questões (o assunto dele no acervo de Questões)
} App_MenuAction;

typedef struct App_Menu {
    bool open;
    V2 at;      // px: o ponto do clique direito (o canto de cima do menu)
    UI_Id doc;  // o documento sob o clique (App_Doc.id); some da tela = o menu fecha
    u64 view;   // a tela em que abriu (app_view_code); trocar de tela fecha
    i32 active; // a linha ativa (teclado ou ponteiro); -1 = nenhuma
    u32 serial; // muda a cada abertura: a entrada anima de novo
    // Sobre um tópico do Edital: a chave do item (0 = o menu não é de um tópico); ele sai da tela =
    // o menu fecha.
    u8 item[256];
    u16 item_len;
    // A linha escolhida do menu de um tópico (ir às notas, aos materiais, às questões), feita no
    // começo do quadro seguinte (app_menu_go): a navegação muda a tela direto, antes da entrada.
    App_MenuAction go;
    u8 go_item[256];
    u16 go_len;
} App_Menu;

// ---- Pedidos ao sistema e imagens -------------------------------------------------------------

#define APP_FETCH_MAX_PENDING 16u // pedidos de rede sem resposta ao mesmo tempo

// Os pedidos ao sistema (app_io.c): os deste quadro, os de rede ainda sem resposta e as
// respostas que chegaram neste quadro.
typedef struct App_IO {
    u64 next_id;
    u64 pending[APP_FETCH_MAX_PENDING]; // ids dos pedidos de rede sem resposta
    u32 pending_count;
    App_FetchRequest *fetches; // deste quadro (arena do quadro)
    u32 fetch_count;
    App_OpenRequest open;
    App_FileRequest choose_file;
    const App_FetchResult *fetched; // chegaram neste quadro (válidos só nele)
    u32 fetched_count;
    App_OpenResult opened;
    App_FileResult chosen; // a última resposta do seletor, até chegar outra (o caminho na arena)
    Arena *chosen_arena;
    u64 link_open;          // o link de um documento (notas) aberto, sem resposta ainda
    App_AgentRun agent_run; // a ferramenta dos agentes a lançar neste quadro (o assistente)
    i64 agent_kill;         // o processo de um pedido cancelado; 0 = nenhum
    u64 agent_failed;       // o pedido que não começou (App_FrameInput.agent_failed)
} App_IO;

// A busca de atualizações (app_atualizacao.c): a versão mais nova publicada no GitHub, consultada
// pouco depois de abrir e uma vez por dia com o app aberto, enquanto a preferência deixar.
typedef struct App_Update {
    bool enabled;   // a plataforma consulta a rede de verdade (App_Config.updates)
    bool available; // `latest` é mais nova que esta versão
    u32 latest[3];  // a mais nova publicada (X.Y.Z), com `available`
    u64 fetch;      // o pedido em andamento (0: nenhum)
    u64 next_us;    // a próxima consulta (0: ainda por marcar, na primeira)
    // A instalação está numa pasta que só o administrador altera (app_update_protected): as
    // versões novas não vêm sozinhas, e o aviso diz para onde mover.
    bool protected_install;
    bool installer; // pelo instalador (Windows); senão, instalar de novo só para o usuário (Linux)
    // A versão que a abertura segue baixando em segundo plano (app_update_pending): entra na
    // próxima abertura.
    bool pending;
    u32 pending_version[3];
    u8 folder[512];
    u16 folder_len;
    u8 hint[512];
    u16 hint_len;
} App_Update;

#define APP_IMAGE_SLOTS  96u    // imagens no cache, no máximo
#define APP_IMAGE_BUDGET MB(24) // pixels guardados antes de o cache soltar as mais antigas

// Uma imagem decodificada e já no tamanho de tela (app_images.c), com a arena dela: sai inteira
// do cache quando ele precisa de espaço.
typedef struct App_Image {
    u64 key; // hash da chave de quem pediu e do tamanho
    Arena *arena;
    Bitmap bitmap; // vazio: os bytes não decodificaram (guardado para não tentar de novo)
    u64 bytes;
    u64 used_frame; // último quadro em que foi pedida (LRU; nunca sai no próprio quadro)
} App_Image;

typedef struct App_Images {
    App_Image slots[APP_IMAGE_SLOTS];
    u32 count;
    u64 bytes;
    u64 frame;
    u32 decoded; // decodificações feitas (medida e testes)
} App_Images;

// ---- Componentes com estado (app_widgets.c) -----------------------------------------------

// Uma camada modal do app (popup): aberta ou saindo, com quem a abriu para devolver o foco.
typedef struct App_Modal {
    bool open;    // aberto (ou entrando)
    bool visible; // na tela: aberto, ou saindo até o fim da animação
    u32 serial;   // muda a cada abertura: a entrada anima de novo
    f32 top;      // dp do topo da janela à caixa, fixado ao abrir
    UI_Id opener; // recebe o foco de volta ao fechar (0 = ninguém)
    bool opener_visible;
    f32 width; // dp da caixa (a janela estreita encolhe); 0 = APP_MODAL_WIDTH
} App_Modal;

// ---- Confirmação -------------------------------------------------------------------------------
// O popup que pede confirmação antes de uma ação que não se desfaz com um clique (app_confirm.c).

typedef enum : u8 {
    APP_CONFIRM_SIM_RESET,        // resetar o simulado entregue (a sessão `target`)
    APP_CONFIRM_REQUEST_CANCEL,   // desistir do pedido de análise `target` (Configurações)
    APP_CONFIRM_AGENT_UNREGISTER, // desvincular o agente de IA (Configurações)
    APP_CONFIRM_INK_CLEAR,        // apagar as marcações do escopo (`target` é quantas)
} App_ConfirmAction;

typedef struct App_Confirm {
    App_Modal modal;
    App_ConfirmAction action;
    i64 target;        // o alvo da ação (a sessão do simulado)
    u8 subject[480];   // o nome do alvo, citado na mensagem (um título de até 120 caracteres)
    u16 subject_len;   // cortado numa fronteira de caractere
    bool focus_cancel; // o foco vai a Cancelar no primeiro quadro (Enter não confirma por engano)
    UI_Id cancel_id;   // Cancelar e o botão da ação, do último quadro (testes)
    UI_Id confirm_id;
} App_Confirm;

// Um item da lista de um combobox, na ordem em que aparece sem busca (a árvore do edital).
typedef struct App_ComboItem {
    Str8 label;    // o nome do item
    Str8 *parents; // os pais (dentro da matéria), do de fora para o de dentro
    u32 parent_count;
    u32 color; // índice em App_Theme.subjects (a lombadinha); UINT32_MAX = nenhuma
    u8 level;  // 0 = raiz (a matéria, em SemiBold), 1, 2...: recuo de 20 dp por nível
} App_ComboItem;

// Combobox com busca: um campo de texto (a busca) e a lista num popover.
typedef struct App_Combo {
    UI_TextEdit query; // o que se digita; vazio = mostra o escolhido (ou a dica)
    i32 selected;      // índice do item escolhido; -1 = nenhum
    bool open;
    i32 active;  // linha ativa na lista mostrada (teclado ou mouse); -1 = nenhuma
    bool reveal; // trazer a linha ativa para a área visível no próximo quadro
    u32 serial;  // muda a cada abertura: a entrada da lista anima de novo
} App_Combo;

#include "app_materiais.h"

#include "app/app_chart.h"
typedef struct App_ChartCache App_ChartCache;

#include "app_documentos.h"

#include "app_notas.h"

#include "app_evolucao.h"
#include "app_simulados.h"
#include "app_notificacoes.h"
#include "app_assistente.h"
#include "app_configuracoes.h"
#include "app_questoes.h"
#include "app_discursivas.h"
#include "app_tutorial.h"
#include "app_tinta.h"

// ---- App ----------------------------------------------------------------------------------

// O fundo da janela (app_fundo.c): a imagem do tema, com os brilhos e as ondas, e a versão fosca
// que os painéis de vidro mostram atrás de si (UI_Style.backdrop). Só a do tema em uso: as duas são
// pintadas em resolução reduzida para um tamanho de janela (`small_*`, em paint_arena) e ampliadas
// para a janela (`sharp` e `soft`, em arena). Ao redimensionar, as pinturas só são ampliadas de
// novo para cada tamanho (o arraste fica leve), e repintadas quando o tamanho assenta ou se afasta
// demais do pintado; trocar de tema repinta.
typedef struct App_Backdrop {
    Arena *paint_arena; // as pinturas reduzidas
    u64 paint_capacity; // bytes do primeiro bloco dela (refeita maior quando não cabe)
    Arena *arena;       // as ampliadas
    u64 capacity;       // idem
    Bitmap small_sharp; // a nítida, a 1/2
    Bitmap small_soft;  // a fosca, a 1/8
    i32 painted_width, painted_height; // a janela para a qual foram pintadas
    const App_Theme *painted_theme;    // e o tema
    u64 resized_us; // relógio do quadro da última ampliação sem repintar; 0 = pintado no tamanho
    Bitmap sharp;   // ampliadas para a janela: desenhada atrás de tudo
    Bitmap soft;    // e a fosca, UI_FrameParams.backdrop
    Arena *splash_arena;
    Bitmap splash; // o fundo da abertura (app_abertura.c), desenhado uma vez por tamanho
} App_Backdrop;

// As notas do agente no Cronograma (a do dia e a de cada bloco) em markdown, analisadas e compostas
// uma vez por texto (cronograma_nota.c): uma vaga por nota à vista; uma nota nova toma a vaga livre
// ou a usada há mais tempo, nunca uma usada no quadro atual (o documento dela ainda vai ser
// pintado).
#define APP_CRONO_NOTES 16u

typedef struct App_CronoNote {
    u64 id;          // a chave da nota e o texto, juntos; 0 = vaga livre
    u64 used;        // o quadro (App.frame_serial) em que foi pedida pela última vez
    App_Doc *doc;    // o documento (o "Ler tudo" e a nota curta)
    Arena *arena;    // o texto corrido de `blocks`
    Str8List blocks; // o texto sem a marcação de cada parágrafo e de cada item de lista
    bool rich;       // tem o que não é texto corrido (tabela, gráfico, imagem, código, título...)
} App_CronoNote;

struct App {
    Arena *arena;       // permanente: o próprio App, as faces e o índice de ícones
    Arena *frame_arena; // zerada no começo de cada app_frame
    Arena *cargo_arena; // o edital carregado (vive tanto quanto o App)
    Arena *rows_arena;  // linhas das árvores do Edital do quadro anterior (cliques e teclado)
    Arena *undo_arena;  // dados da ação desfazível
    Arena *notice_arena;
    UI_State *ui;
    Font_Cache *font_cache;
    App_Fonts fonts;
    App_IconIndex icon_index;
    App_Icon icons[APP_ICON_COUNT];
    App_State state;
    App_State saved; // preferências como estão no banco (tema, escala, reduzir movimento)

    // Banco e edital.
    Db *db;           // da plataforma; nullptr sem banco
    Str8 db_error;    // por que o banco não abriu (em `arena`); vazio se abriu
    Str8 cargo_error; // por que o edital em estudo não foi lido (em `arena`); a releitura boa limpa
    bool has_cargo;
    Db_Cargo cargo;
    // O que mudou no banco (app_db_poll, app_wrote): uma geração por domínio do diário, que só
    // cresce; cada tela guarda a que viu de cada domínio na última carga.
    u32 gens[DB_DOMAIN_COUNT];
    u32 seen[APP_SCREEN_COUNT][DB_DOMAIN_COUNT];
    u32 loaded_screens; // bits (1 << App_Screen) das telas com dados na memória (o app parado as
                        // relê)
    i64 gens_today;     // o dia de estudo das gerações: a virada do dia deixa todas as telas velhas
    u64 input_at_us;  // a última entrada (teclas, mouse): o app parado prepara as telas depois dela
    i64 journal_seen; // o último id do diário já lido (db_changed_domains)
    i64 journal_own;  // o último id que uma gravação do próprio app conferiu (app_wrote_edital)
    bool journal_pending; // a leitura do diário falhou (ou ainda não houve): ler de novo
    bool poll_due;        // conferir o banco neste quadro (vigia, foco, tela nova)
    bool db_watched;      // a plataforma vigia o -wal (App_FrameInput.db_watched)
    u64 poll_at_us;       // sem vigia: a próxima conferência periódica
    u64 poll_deep_at_us;  // a próxima conferência pelo banco mesmo (app_db_poll), sem o PRAGMA
    bool settings_due; // reler as preferências (outro processo gravou; adiado: fila de gravações)
    bool cargo_due;    // reler o edital assim que der (adiado: popup aberto, banco ocupado)
    bool deliver_due;  // entregar os simulados vencidos com o app fechado (o banco, outro edital)
    App_Writes writes; // as gravações do dono que acharam o banco ocupado (app_data.c)
    App_Materia *materias;     // cargo.materia_count entradas
    f32 seen_total_bar;        // barra geral na última vez que a lista foi vista
    f32 list_scroll_dp;        // rolagem da lista de matérias
    f32 crono_scroll_dp;       // rolagem do Cronograma
    i32 forward_materia;       // "avançar" reabre esta matéria; -1 = nada a avançar
    App_Screen forward_screen; // a aba (Edital ou Materiais) em que o "avançar" vale
    UI_Id *card_ids;           // cartões da lista no último quadro em que ela foi construída

    // Navegação.
    App_Enter enter;      // como a tela atual foi aberta
    App_Enter next_enter; // como a próxima será aberta (cliques do quadro)
    u32 view_built;       // tela construída no quadro anterior (app_view_code)
    UI_Id content_id;     // contêiner rolável da tela construída no quadro anterior
    f32 footer_h;    // dp: o rodapé preso ao pé da tela neste quadro (o botão do assistente sobe)
    bool focus_card; // na volta à lista, o foco (visível) vai ao cartão da matéria
    i32 focus_card_index;
    bool crono_focus_back;    // na volta do Edital ao Cronograma, o foco (visível) vai à parada
    UI_Id crono_empty_action; // o botão "Próximo plano" do estado vazio no quadro (0 = nenhum)
    // O pedido de preparação que abre sozinho (cronograma.c, crono_preparation): o dia à vista e
    // desde quando, e os dias já oferecidos nesta abertura do app (Cancelar não os traz de volta).
    i64 crono_prep_day;
    u64 crono_prep_since_us;
    i64 crono_prep_card; // o dia cujo pedido de preparar está no balão (0 = nenhum)
    i64 crono_prep_offered[16];
    u32 crono_prep_offered_count;
    // Recebe o foco no fim do quadro (app_focus_after): quem abriu um popup que fechou nele.
    UI_Id focus_after;
    bool focus_after_visible;

    // Árvore da matéria aberta, como foi construída no quadro anterior.
    App_TreeRow *rows; // as linhas das matérias abertas do Edital, na ordem da tela
    u32 row_count;
    u32 row_capacity;
    Db_Item *reveal_item;     // linha da matéria que ganha o foco visível ao ser construída
    UI_Id materia_scope;      // o id da lista de assuntos em construção: a base dos ids das linhas
    App_Search edital_search; // a busca do Edital (vazia = a lista das matérias)

    // O estudo por item do edital (db_load_item_study): as colunas de revisão e questões da
    // matéria.
    Arena *study_arena;     // a leitura que vale
    Arena *study_spare;     // a próxima leitura entra aqui e troca de lugar com a de cima se der
    Db_ItemStudyList study; // ordenado pela chave do item (em study_arena)
    bool study_stale;       // outro processo gravou: reler ao construir a matéria
    bool study_loaded;      // a primeira leitura já houve (o Edital relê pelas gerações)
    bool study_good;        // `study` é uma leitura que deu certo (a última boa fica numa falha)
    u64 study_ctx;          // de qual edital e banco ela é (a boa de outro não vale numa falha)
    bool study_failed;      // a última leitura falhou: as colunas dizem, com "Tentar de novo"
    u32 study_loads;        // leituras feitas (os indicadores depois dos nomes mudam com elas)

    // Cronograma (screens/cronograma.c e app_data.c).
    Arena *crono_arena;      // a semana carregada (db_load_crono), zerada a cada carga
    Arena *crono_keep_arena; // vale a sessão inteira: o aberto ou recolhido de cada bloco
    Arena *crono_rows_arena; // linhas do plano do quadro anterior
    i32 day_turn;            // virada do dia de estudo, em minutos depois da meia-noite
    i64 today;               // dia de estudo do quadro (dias desde 1970-01-01), com local_valid
    bool crono_started;      // crono_day já foi posto (no primeiro quadro com relógio)
    i64 crono_day;           // o dia escolhido; nunca muda sozinho
    bool crono_loaded;       // a carga de crono_week foi feita (com ou sem erro)
    i64 crono_week;          // segunda-feira da semana carregada
    Db_Crono crono;          // a semana (em crono_arena)
    // Hoje, lido junto quando a semana carregada começa amanhã (o domingo antes dela), para o
    // "Antecipar o dia" da segunda saber se hoje terminou; day_count 0 sem ele (em crono_arena).
    Db_Crono crono_eve;
    Db_CronoLinks crono_links; // os materiais e a bateria dos blocos dela (em crono_arena)
    i64 crono_study[7];        // o tempo de estudo de cada dia da semana carregada (segundos)
    Str8 crono_error;          // falha da última carga (em crono_arena); vazio se não houve
    App_CronoOpen *crono_open;
    App_CronoNote crono_notes[APP_CRONO_NOTES];
    u64 frame_serial; // o número do quadro: cresce a cada app_frame
    App_CronoRow *crono_rows;
    u32 crono_row_count;
    i64 crono_built_week; // semana da faixa construída no quadro anterior
    i32 crono_slide;      // o dia escolhido entrou da direita (+1), da esquerda (−1) ou pronto (0)
    App_CronoRow crono_stop; // a parada do Tab do plano (id 0 = a padrão)
    bool crono_stop_set;
    UI_Id crono_strip_id; // a parada do Tab da faixa

    App_Undo undo;
    u64 ctrl_since_us; // Ctrl segurado sozinho desde este instante; 0 = não

    Str8 notice; // aviso discreto (falha do banco), em notice_arena
    u64 notice_until_us;
    App_IconId notice_icon;        // o ícone do aviso (o padrão é o triângulo de alerta)
    bool notice_undo;              // o aviso tem o botão "Desfazer" (enquanto o desfazer vale)
    App_Screen notice_undo_screen; // a tela dele (App_ScreenInfo.undo)
    u32 notice_seq;                // sobe a cada aviso novo (a notificação do sistema o segue)
    App_Notifs notifs;             // as notificações (app_notificacoes.c)
    App_Assistant assistant;       // o assistente de IA (app_assistente.c)
    App_Tutorial tour;             // o tutorial de primeiro uso (app_tutorial.c)

    // O último "mostrar" de um agente ainda não aplicado (app_db_poll o lê do diário;
    // app_agent_show_apply o aplica como um clique do dono, quando ele não está num popup nem
    // resolvendo uma bateria ou um simulado).
    struct {
        bool pending;
        App_Screen screen;
        App_SimuladoOpen what; // simulados: o cartão, o resultado ou a correção
        u16 target_len;
        u8 target[1000]; // a chave do que abrir (o tamanho máximo da chave do diário), ou o dia
    } agent_show;

    App_Mat mat;                     // a aba Materiais
    App_Notes notes;                 // a aba Notas
    App_Evolucao evolucao;           // a aba Evolução
    App_Sim sim;                     // a aba Simulados
    App_Configuracoes configuracoes; // a aba Configurações (os editais e o envio de um novo)
    App_Backdrop backdrop;           // o fundo da janela e a versão fosca (app_fundo.c)
    App_Quest quest;                 // a aba Questões
    App_Disc disc;                   // as discursivas da aba Questões
    App_Ink ink;                     // as marcações nas questões (app_tinta.c)

    // Documentos (app_doc*.c).
    Arena *doc_keep_arena;    // vale a sessão inteira: os recolhíveis, os cartões, os testes
    App_DocState *doc_states; // em doc_keep_arena
    App_Doc *doc_views[APP_DOC_VIEWS]; // desenhados no quadro anterior (a roda horizontal)
    u32 doc_view_count;
    App_Doc *doc_views_next[APP_DOC_VIEWS]; // os deste quadro
    u32 doc_view_next_count;
    bool doc_views_inert;   // os documentos desenhados agora estão num painel que sai: não entram
    App_Doc *doc_sel;       // o documento com a seleção de texto (nunca dois ao mesmo tempo)
    Str8 doc_clip;          // o que Ctrl+C copiou neste quadro (arena do quadro); vazio = nada
    App_Menu menu;          // o menu de contexto (clique direito sobre um texto)
    App_Confirm confirm;    // o popup de confirmação (app_confirm.c)
    App_ChartCache *charts; // gráficos das telas, com cache de composição por id
    bool escape_pressed;    // Esc sem modificador neste quadro (o app não o consome por isso)
    UI_Id chart_tip_off;    // gráfico cuja dica o Esc escondeu (até o ponteiro se mexer)
    V2 chart_tip_off_mouse; // onde o ponteiro estava quando o Esc escondeu a dica
    App_Doc *preview;       // documento de app_show_document / app_show_note (capturas e testes)
    // A vitrine dos componentes (app_show_showcase, só nas capturas): o conteúdo no lugar da tela;
    // nullptr fora dela. Os campos de texto dela vivem aqui (uma edição por célula).
    struct App_Showcase {
        bool ready;
        UI_TextEdit fields[5]; // o campo vazio, um por estado (Vit_State)
        UI_TextEdit filled[2]; // o preenchido e o com erro
    } *showcase;

    App_IO io;         // pedidos ao sistema (rede, abrir, seletor de arquivo)
    App_Update update; // a versão nova publicada (app_atualizacao.c)
    App_Images images; // imagens decodificadas no tamanho de tela (miniaturas)

    // Contexto do quadro: preenchido no começo de app_frame, vale só durante ele.
    App_State next;  // pedidos dos cliques deste quadro; viram `state` no fim dele
    V2 mouse;        // posição do ponteiro (px) no fim dos eventos do quadro
    bool mouse_down; // botão esquerdo apertado no fim dos eventos do quadro
    f32 zoom_wheel;  // o que a roda com Ctrl girou e ainda não deu um passo de zoom (o touchpad)
    bool pasted;     // houve um INPUT_EVENT_PASTE no quadro (o link colado é reconhecido na hora)
    const App_Theme *theme;
    App_TextStyles text;
    App_Layout layout;
    f32 scale;          // pixels por dp: escala do sistema × zoom × `fit`
    f32 fit;            // ajuste da janela (app_window_fit)
    i32 width, height;  // pixels do alvo
    u64 time_us;        // relógio monotônico do quadro (App_FrameInput.time_us)
    App_DateTime local; // data e hora locais
    // As do sistema neste quadro: na apresentação do tutorial, `local` tem o dia do exemplo, e a
    // volta ao banco de verdade a devolve na hora (app_tour_use_demo).
    App_DateTime local_system;
    bool local_valid; // `local` é uma data e hora que existem
    App_FrameStats stats;
    // Pedidos do quadro à plataforma, além dos da UI: app_request_frame e app_wake_at.
    bool animating;
    u64 wake_at_us;
    bool building; // entre ui_begin e ui_end: a construção, que só lê memória (os testes conferem)
};

// ---- Estados vazios (app_vazio.c) -------------------------------------------------------------

// O que a cena do módulo sem conteúdo oferece (cada ausência com a saída dela): o pedido ao agente
// (`ask`, o rótulo; `ask_key`, a chave do id; `suggest`, o pedido pronto que o clique propõe no
// assistente) e uma ação (`action`, com a seta; o clique sai no retorno).
typedef struct App_EmptyOffer {
    Str8 ask;
    Str8 ask_key;
    App_AssistSuggestion suggest;
    Str8 action;
} App_EmptyOffer;

// O módulo sem conteúdo: o desenho comum, o título, o texto, o que ele oferece (`offer`, nullptr =
// nada) e o ícone da tela atual na régua. true no clique da ação.
static bool app_empty_module(App *app, Str8 title, Str8 text, const App_EmptyOffer *offer);
static void app_assistant_propose(App *app, const App_AssistSuggestion *p);
// Os pedidos prontos de planejamento (app_assistente.c), com a conferência antes de terminar
// (brain/API/fluxos.md, "Um pedido de edital" e "Montar a etapa"): a análise do pedido de edital
// `request` (0: o mais novo na fila), de Configurações e do fim do tutorial, sem o cronograma; e a
// etapa do cronograma que falta (`complete`: os dias sem plano no meio dela), do Cronograma.
static void app_assistant_propose_analysis(App *app, i64 request);
static Str8 app_assistant_plan_prompt(App *app, bool complete);
// O botão "Pedir ao agente" das telas (app_assistente_desenho.c): a estrela e o rótulo, no fluxo, o
// id fixo pela chave ("pedir-agente/<key>"). Quem chama abre o pedido pronto no clique
// (app_assistant_propose).
static UI_Signal app_assistant_ask_button(App *app, Str8 key, Str8 label);
// A confirmação de `action` sobre `target` (app_confirm.c): `subject` é o nome citado na mensagem e
// `opener` recebe o foco de volta ao fechar.
static void app_confirm_open(App *app, App_ConfirmAction action, i64 target, Str8 subject,
                             UI_Id opener);

// ---- Telas ---------------------------------------------------------------------------

// O contrato de tela (docs/arquitetura.md, "Telas"): o que o núcleo (app.c, app_shell.c) chama de
// cada uma, pela tabela APP_SCREENS (app_screens.c). Só `build` é obrigatório; um gancho nulo não
// faz nada. Ordem de um quadro: `tick` de todas as telas; o teclado (os atalhos do app, depois o
// `input` da tela atual); a conferência do banco (app_db_poll, a fila de gravações); o `load` da
// tela atual; `build` e `overlay`; `schedule` de todas. Nada de banco em `build` nem em `overlay`:
// as leituras ficam no `load`, as gravações em ações (cliques e teclas), que o app guarda e roda
// fora da construção quando o banco está ocupado (App_Writes, app_data.c).
typedef void App_ScreenBuild(App *app);

typedef struct App_ScreenInfo {
    Str8 slug;  // nome de arquivo e de linha de comando (ASCII)
    Str8 title; // título da página e rótulo no menu
    App_IconId icon;
    f32 icon_size; // dp, no menu
    // Os domínios do diário (bits 1 << Db_Domain) que a tela mostra: uma gravação num deles (do
    // app, App.gens, ou de outro processo, pelo diário) deixa a carga dela velha.
    u32 domains;
    // O passo de dados, antes de ui_begin, na tela atual (e fora de vista, para a deixar pronta:
    // a abertura, o app parado; app_screen_prepare, com `entering` falso): `entering` = a tela
    // começa a ser mostrada neste quadro (a entrada: o que ela zera ao entrar; entrar não relê o
    // banco, as gerações dizem quando ele mudou); `stale` = um domínio dela mudou desde a última
    // carga. Lê do banco para a memória da tela; depois dele a tela fica em dia.
    void (*load)(App *app, bool entering, bool stale);
    // O que a tela ainda leria do banco, além do `load`, na visita seguinte (a cópia da busca de
    // Materiais): há o que preparar? com `apply`, prepara. Fora do passo de dados da tela atual,
    // na abertura e com o app parado, em qualquer tela já carregada (a atual também).
    bool (*warm)(App *app, bool apply);
    Str8 preparing;         // o que a abertura diz enquanto prepara a tela ("Preparando as notas…")
    App_ScreenBuild *build; // o conteúdo da coluna (largura App.layout.column): só lê memória
    void (*overlay)(App *app); // por cima da coluna (rodapés presos), depois de `build`
    // As teclas (INPUT_EVENT_KEY_DOWN) que os atalhos do app não usaram e o clique direito
    // (INPUT_EVENT_MOUSE_DOWN), antes da construção; true = usou (a UI não vê o evento).
    bool (*input)(App *app, const InputEvent *event);
    void (*tick)(App *app);     // todo quadro, em qualquer tela: ações adiadas, relógios
    void (*schedule)(App *app); // todo quadro, em qualquer tela: os despertares (app_wake_at)
    // Ctrl+Z e o "Desfazer" do aviso: há o que desfazer agora? Com `apply`, desfaz.
    bool (*undo)(App *app, bool apply);
    // O edital foi relido (app_cargo_reload): os índices de matéria da tela passam pelo mapa
    // (velho → novo, -1 = a matéria saiu) e nada pode apontar para a árvore velha. `switched`: é
    // outro cargo (o edital em estudo trocou), não o mesmo relido.
    void (*invalidate)(App *app, const i32 *materia_map, u32 old_count, bool switched);
    void (*destroy)(App *app); // app_destroy
} App_ScreenInfo;

// ---- Pedidos de quadro ---------------------------------------------------------------------
// Para o que o app anima ou temporiza fora da UI (cronômetro, "Desfazer" que expira, virada do
// dia). Valem para o quadro em curso; o app pede de novo a cada quadro enquanto precisar.

// Desenhe o próximo quadro na próxima sincronização vertical.
static inline void app_request_frame(App *app) { app->animating = true; }

// Desenhe um quadro no instante `time_us` (relógio de App_FrameInput.time_us) mesmo sem
// eventos. Vale o pedido mais próximo; um instante que já passou pede o próximo quadro.
static inline void app_wake_at(App *app, u64 time_us)
{
    if (time_us <= app->time_us) {
        app->animating = true;
    } else if (app->wake_at_us == 0 || time_us < app->wake_at_us) {
        app->wake_at_us = time_us;
    }
}

// Uma animação que chama atenção enquanto um estado dura (a bússola do tutorial, o pulso do
// assistente) pode andar agora? Só com a janela em foco, sem "reduzir movimento", e por
// APP_ATTENTION_US contados do começo do estado (`since_us`) ou da volta do foco, o mais recente.
// Depois disso ela assenta e o app parado volta a não desenhar nada (docs/design-visual.md,
// "Movimento").
#define APP_ATTENTION_US 30000000u
static inline bool app_attention(const App *app, u64 since_us)
{
    if (app->state.reduce_motion || app->notifs.away) {
        return false;
    }
    u64 from = MAX(since_us, app->notifs.away_since_us);
    return app->time_us >= from && app->time_us - from < APP_ATTENTION_US;
}

// Os quadros de um indicador que gira enquanto algo trabalha (o anel de pontos, a estrela do
// assistente): com "reduzir movimento", ele fica parado e o app não desenha por ele; o que mostra
// o fim do trabalho chega pelo banco ou pelo processo, que acordam o app.
static inline void app_request_spin(App *app)
{
    if (!app->state.reduce_motion) {
        app_request_frame(app);
    }
}

#endif // APP_INTERNAL_H
