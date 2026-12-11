// app_documentos.h — os documentos (o markdown das notas composto e desenhado: a API para as telas)
// (app_doc*.c). Incluído por app_internal.h; nada aqui é contrato com outros módulos (o contrato é
// app.h).
#ifndef APP_DOCUMENTOS_H
#define APP_DOCUMENTOS_H

// ---- Documentos ------------------------------------------------------------------------------ O
// renderizador de documento (app_doc.c, app_doc_chart.c, app_doc_blocks.c, app_doc_view.c): um
// markdown (o dialeto de brain/API/conteudo/markdown.md) e as imagens dele viram uma composição em
// caixas, guardada até a largura, a escala ou o tema mudarem; a cada quadro, a vista só soma as
// alturas (os recolhíveis animam), declara os alvos interativos como nós da UI e desenha, por
// ui_node_paint, o que está visível. docs/arquitetura.md, "Documentos".
//
// API para as telas (as funções ficam em app_doc_view.c):
//
//   App_Doc *app_doc_open(App *app, Str8 key, Str8 markdown, const Db_NoteImage *images,
//                         u32 image_count, u32 flags)
//       Analisa o markdown e copia tudo (texto e imagens) para a arena do documento. `key`
//       identifica o documento na sessão ("nota/versão": o aberto ou fechado de cada recolhível
//       fica guardado por ela e pelo nó). flags: APP_DOC_SKIP_TITLE (o primeiro bloco, se é um
//       título de nível 1, não é desenhado: a tela já mostra o título no cabeçalho dela),
//       APP_DOC_SANS, APP_DOC_SMALL e APP_DOC_ANCHORS_OUT (abaixo). O texto corrido (parágrafos,
//       listas, citações, chamadas, perguntas e respostas) sai sempre justificado, na largura
//       inteira que a tela der: o espaço que sobra de uma linha, menos a última do parágrafo e as
//       de quebra forçada, vai para os espaços entre as palavras (até um em; mais que isso, a
//       linha de uma palavra enorme fica à esquerda).
//   void app_doc_close(App_Doc *doc)
//   App_DocEvents app_doc_view(App *app, App_Doc *doc, UI_Id id, f32 width, UI_Id scroll)
//       Declara o documento no nó aberto: um nó `id` de `width` dp de largura e a altura do
//       conteúdo, com os alvos (links, recolhíveis, rodapés, rolagens horizontais) como filhos.
//       `scroll` é o contêiner UI_NODE_SCROLL_Y que o contém (âncoras e rodapés rolam nele; 0 =
//       não rola). Compõe de novo só quando a largura em px, a escala ou o tema mudam.
//   u32 app_doc_headings(const App_Doc *doc, const App_DocHeading **headings)
//       Os títulos (h1 a h6) na ordem, com a posição do último quadro: o sumário lateral.
//   void app_doc_scroll_to(App *app, App_Doc *doc, u32 heading)
//       Rola `scroll` até o título (animado; abre os recolhíveis em volta dele).
//   Str8 app_doc_title(const App_Doc *doc)
//       O texto do primeiro título de nível 1, se o documento começa com ele.
//
// Seleção e cópia de texto (app_doc_view.c): arrastar, duplo e triplo clique, Shift + clique,
// Ctrl+A e Ctrl+C valem em todo documento desenhado por app_doc_view, sem nada a pedir às telas:
// o app trata o mouse e as teclas (app.c) e o cursor de texto. Um documento por vez tem a
// seleção (App.doc_sel); app_doc_close a solta.

typedef struct App_Doc App_Doc;

enum : u32 {
    APP_DOC_SKIP_TITLE = 1u << 0u, // o título de nível 1 do começo não é desenhado
    // O texto corrido sai na Inter (a família da interface) em 17 dp, à esquerda: o enunciado, o
    // texto-base e a explicação das questões.
    APP_DOC_SANS = 1u << 2u,
    // Com APP_DOC_SANS, o texto corrido em 14,5 dp: as observações da Evolução, que dividem a
    // página com os gráficos.
    APP_DOC_SMALL = 1u << 3u,
    // Um link interno ("#apontamento-3") que não é um título do documento vai para a tela
    // (App_DocEvents.anchor), em vez do aviso de seção que não existe: a correção de uma
    // discursiva cita os apontamentos, que ficam fora dela.
    APP_DOC_ANCHORS_OUT = 1u << 4u,
};

typedef struct App_DocHeading {
    u8 level;    // 1..6
    Str8 text;   // o texto do título, sem formatação
    Str8 anchor; // o identificador dos links internos ("#prazos-da-lei")
    f32 y;       // dp do topo do documento ao do título, no último quadro
    bool hidden; // dentro de um recolhível fechado (y é o do recolhível)
} App_DocHeading;

typedef struct App_DocEvents {
    Str8 opened;       // link http(s) pedido ao sistema neste quadro (app_open); vazio = nenhum
    bool fold_toggled; // um recolhível abriu ou fechou neste quadro
    bool jumped;       // um link interno ou um rodapé rolou o documento neste quadro
    // Com APP_DOC_ANCHORS_OUT: o link interno pedido neste quadro que não é um título dele (sem o
    // "#"; arena do quadro); vazio = nenhum.
    Str8 anchor;
} App_DocEvents;

// O que o dono mexeu num documento, lembrado durante a sessão (nunca gravado), pela chave do
// documento, pelo começo do nó no texto e pelo tipo: o aberto de um recolhível (de uma lacuna, do
// verso de um cartão), o cartão à vista de um baralho, a alternativa escolhida num teste.
typedef enum : u8 {
    APP_DOC_STATE_FOLD, // open
    APP_DOC_STATE_DECK, // value: o cartão à vista
    APP_DOC_STATE_QUIZ, // value: 1 + a alternativa escolhida (0 = sem resposta)
} App_DocStateKind;

typedef struct App_DocState App_DocState;
struct App_DocState {
    App_DocState *next;
    u64 doc;  // hash da chave do documento
    u32 node; // Md_Node.begin do recolhível, do primeiro cartão ou do teste
    App_DocStateKind kind;
    bool open;
    u32 value;
};

#define APP_DOC_VIEWS 4u // documentos na tela num quadro (a roda horizontal procura neles)

#endif // APP_DOCUMENTOS_H
