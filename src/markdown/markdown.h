// markdown.h — leitura de Markdown: o dialeto das notas do Concurseiro.
//
// Parser próprio: um texto UTF-8 vira uma árvore de nós (blocos e inline) numa Arena, com o
// intervalo de cada nó no texto de origem. A sintaxe vem em três camadas, ligadas por opções:
//
//   - CommonMark 0.31.2, sempre e inteiro (blocos, ênfases pelo algoritmo de delimitadores do
//     spec, links e imagens inline e por referência, autolinks, HTML, entidades e escapes),
//     conferido pelos 652 exemplos oficiais em tests/test_markdown.c;
//   - MD_GFM: as extensões do GitHub (tabelas, listas de tarefa, tachado, autolinks estendidos e
//     notas de rodapé), conferidas pelos exemplos das extensões do spec do GFM e do cmark-gfm;
//   - MD_EXTENSOES: o dialeto do Concurseiro (brain/API/conteudo/markdown.md, a referência para
//     quem escreve notas): matemática ($…$, $$…$$, blocos $$ e ```math), ==destaque==,
//     ^sobrescrito^, ~subscrito~, marcações ([texto]{.erro}, {.marca .certo}, {.etiqueta}),
//     lacunas ({{resposta}}, {{resposta::dica}}), chamadas
//     (> [!tipo]± Título, com os cartões e os testes), front matter YAML, atributos de imagem
//     ({largura=60% alinhar=centro}) e o HTML seguro (br, sub, sup, mark, kbd, u, img,
//     details/summary viram nós próprios; comentários somem; o resto do HTML vira texto).
//
// Com MD_EXTENSOES a árvore nunca tem MD_HTML_BLOCK nem MD_HTML_INLINE: nada de HTML arbitrário
// chega a quem desenha. Sem ela (só nos testes do spec), o HTML cru fica nesses nós.
//
// Contratos:
//   - Memória: tudo (nós, textos, a cópia do texto) vem da arena recebida; o parser não usa
//     outra memória além das arenas de rascunho, devolvidas antes de voltar.
//   - Entrada hostil: qualquer sequência de bytes é aceita. UTF-8 inválido e NUL viram U+FFFD
//     (como o spec manda para o NUL); a cópia corrigida é Md_Document.source. Um BOM no início
//     é ignorado. A única falha é um texto maior que MD_MAX_SOURCE.
//   - Sem recursão ilimitada: contêineres de bloco (citação, chamada, lista, item, nota de
//     rodapé, details) aninham até MD_MAX_NESTING; o marcador que passaria disso vira texto do
//     parágrafo. Inline (ênfases, links, imagens, ...) aninham até MD_MAX_INLINE_NESTING; os
//     delimitadores que passariam disso ficam como texto. A árvore inteira tem, então,
//     profundidade limitada, e md_walk_next a percorre sem recursão.
//   - Tempo linear no tamanho da entrada, inclusive nos casos patológicos conhecidos (os do
//     spec e os do cmark: ênfases e colchetes aninhados ou sem par, crases, HTML sem fim, listas
//     e citações fundas); tests/test_markdown.c mede cada um.
//   - Intervalos: [begin, end) em bytes de Md_Document.source. Num bloco, da primeira coluna do
//     marcador (ou do texto) ao fim da última linha que é dele (sem o fim de linha); num inline,
//     exatamente os bytes que o produziram (delimitadores inclusive). Textos vizinhos são
//     fundidos num nó só, cujo intervalo cobre todos (com escapes e entidades, o texto do nó é
//     mais curto que o intervalo). Irmãos não se sobrepõem e vêm na ordem do texto, menos as
//     notas de rodapé, que vão para o fim.

#ifndef MARKDOWN_H
#define MARKDOWN_H

#include "base/base.h"

#define MD_MAX_SOURCE         MB(64) // maior texto aceito (os intervalos são u32)
#define MD_MAX_NESTING        32     // contêineres de bloco dentro de contêineres de bloco
#define MD_MAX_INLINE_NESTING 32     // nós inline dentro de nós inline, num bloco folha
#define MD_MAX_TABLE_COLUMNS  128    // tabela com mais colunas no cabeçalho é parágrafo

typedef u32 Md_Options;
enum : u32 {
    MD_GFM = 1u << 0u,       // tabelas, tarefas, ~~tachado~~, autolinks estendidos, rodapés
    MD_EXTENSOES = 1u << 1u, // o dialeto do Concurseiro (ver acima)
    MD_CONCURSEIRO = MD_GFM | MD_EXTENSOES, // o que o app usa
};

typedef enum Md_Node_Type : u8 {
    MD_NODE_NONE,
    // ---- Blocos ----
    MD_DOCUMENT,
    MD_FRONT_MATTER,   // text: o YAML cru (sem as linhas ---); só no início do documento
    MD_PARAGRAPH,      // filhos inline
    MD_HEADING,        // heading.level 1..6; filhos inline
    MD_THEMATIC_BREAK, // ---, ***, ___
    MD_CODE_BLOCK,     // text: o código (cada linha termina em \n); code.info: a info string
    MD_MATH_BLOCK,     // text: o TeX (de $$…$$ em linhas próprias ou de ```math)
    MD_HTML_BLOCK,     // text: o HTML cru (só sem MD_EXTENSOES)
    MD_BLOCK_QUOTE,    // filhos de bloco
    MD_CALLOUT,        // callout.kind/fold; filhos: MD_CALLOUT_TITLE (se há título) e blocos
    MD_CALLOUT_TITLE,  // o título escrito da chamada; filhos inline
    MD_LIST,           // list.*; filhos MD_ITEM
    MD_ITEM,           // item.task; filhos de bloco
    MD_TABLE,          // table.*; filhos MD_TABLE_ROW (o primeiro é o cabeçalho)
    MD_TABLE_ROW,      // row.header; filhos MD_TABLE_CELL (até table.columns; pode ter menos)
    MD_TABLE_CELL,     // cell.align; filhos inline
    MD_FOOTNOTE_DEF,   // footnote.*; filhos de bloco; as usadas vão para o fim do documento
    // ---- Inline ----
    MD_TEXT,         // text (escapes e entidades já resolvidos)
    MD_SOFT_BREAK,   // fim de linha dentro de um parágrafo
    MD_LINE_BREAK,   // quebra forçada (dois espaços ou \ no fim da linha; <br>)
    MD_CODE,         // text: o código
    MD_MATH,         // text: o TeX; math.display para $$…$$
    MD_EMPH,         // *x* ou _x_
    MD_STRONG,       // **x** ou __x__
    MD_STRIKE,       // ~~x~~ (com MD_GFM sem MD_EXTENSOES, também ~x~)
    MD_HIGHLIGHT,    // ==x== ou <mark>
    MD_SUPERSCRIPT,  // ^x^ ou <sup>
    MD_SUBSCRIPT,    // ~x~ ou <sub>
    MD_UNDERLINE,    // <u>
    MD_KBD,          // <kbd>
    MD_LINK,         // link.url/title; filhos: o texto do link
    MD_IMAGE,        // link.url/title/attrs; filhos: a descrição (o texto alternativo)
    MD_FOOTNOTE_REF, // footnote_ref.*
    MD_HTML_INLINE,  // text: a tag crua (só sem MD_EXTENSOES)
    MD_CLOZE,        // {{resposta::dica}}: text a resposta; cloze.hint a dica (texto cru, os dois)
    MD_SPAN,         // [texto]{.classe ...}: span.*; filhos: o texto marcado
} Md_Node_Type;

typedef enum Md_Align : u8 {
    MD_ALIGN_NONE,
    MD_ALIGN_LEFT,
    MD_ALIGN_CENTER,
    MD_ALIGN_RIGHT,
} Md_Align;

typedef enum Md_Task : u8 {
    MD_TASK_NONE, // item comum
    MD_TASK_OPEN, // - [ ]
    MD_TASK_DONE, // - [x]
} Md_Task;

typedef enum Md_Callout_Kind : u8 {
    MD_CALLOUT_NOTA,       // [!nota] / [!note]
    MD_CALLOUT_DICA,       // [!dica] / [!tip]
    MD_CALLOUT_IMPORTANTE, // [!importante] / [!important]
    MD_CALLOUT_ATENCAO,    // [!atencao] / [!atenção] / [!warning]
    MD_CALLOUT_CUIDADO,    // [!cuidado] / [!caution]
    MD_CALLOUT_EXEMPLO,    // [!exemplo] / [!example]
    MD_CALLOUT_PERGUNTA,   // [!pergunta] / [!question]
    MD_CALLOUT_RESPOSTA,   // [!resposta] / [!answer]
    MD_CALLOUT_DETALHES,   // <details>, com o <summary> como título
    MD_CALLOUT_CARTAO,     // [!cartao] / [!cartão] / [!flashcard]: a frente no título, o verso
    MD_CALLOUT_TESTE,      // [!teste] / [!quiz]: as alternativas numa lista de tarefas
    MD_CALLOUT_KIND_COUNT,
} Md_Callout_Kind;

// O tom de uma marcação ([texto]{.tom}): a cor do texto, a do marca-texto (com .marca) ou a da
// etiqueta (com .etiqueta).
typedef enum Md_Tone : u8 {
    MD_TONE_NONE,   // sem tom: o texto como está, o marca-texto amarelo, a etiqueta neutra
    MD_TONE_INFO,   // .info: o sálvia, a informação
    MD_TONE_ALERTA, // .alerta: o âmbar, a atenção (prazos, exceções)
    MD_TONE_ERRO,   // .erro: o vermelho, o vedado, o errado
    MD_TONE_CERTO,  // .certo: o verde, o permitido, o certo
    MD_TONE_SUAVE,  // .suave: o texto secundário
    MD_TONE_COUNT,
} Md_Tone;

// As classes de um span ([texto]{.marca .erro}).
typedef struct Md_Span_Attrs {
    Md_Tone tone; // no máximo um
    bool mark;    // .marca: o marca-texto (no tom; sem tom, o amarelo do ==destaque==)
    bool tag;     // .etiqueta: a etiqueta (no tom; sem tom, neutra); nunca com .marca
} Md_Span_Attrs;

typedef enum Md_Fold : u8 {
    MD_FOLD_NONE,   // não recolhe
    MD_FOLD_OPEN,   // recolhível, começa aberta ("+", <details open>)
    MD_FOLD_CLOSED, // recolhível, começa fechada ("-", <details>)
} Md_Fold;

typedef enum Md_Unit : u8 {
    MD_UNIT_NONE,    // sem medida
    MD_UNIT_PX,      // pixels lógicos (dp)
    MD_UNIT_PERCENT, // % da largura disponível
} Md_Unit;

typedef struct Md_Size {
    u32 value; // inteiro; com MD_UNIT_PERCENT, 1..100
    Md_Unit unit;
} Md_Size;

// Atributos de imagem: {largura=… altura=… alinhar=…} ou width/height/align de <img>.
typedef struct Md_Image_Attrs {
    Md_Size width;
    Md_Size height;
    Md_Align align; // MD_ALIGN_NONE: o padrão de quem desenha
} Md_Image_Attrs;

typedef struct Md_Node Md_Node;
struct Md_Node {
    Md_Node *parent;
    Md_Node *first; // primeiro filho
    Md_Node *last;  // último filho
    Md_Node *prev;
    Md_Node *next;
    Md_Node_Type type;
    u32 begin; // [begin, end) em bytes de Md_Document.source
    u32 end;
    Str8 text; // conteúdo literal (ver os tipos acima); vazio nos demais
    union {
        struct {
            u8 level;
        } heading;
        struct {
            Str8 info; // escapes e entidades resolvidos; vazio sem info string
            u8 fence;  // '`' ou '~'; 0 no bloco indentado
        } code;
        struct {
            bool ordered;
            bool tight; // itens sem linha em branco entre eles (sem <p> no HTML)
            u8 marker;  // '-', '+', '*' (marcadores) ou '.', ')' (numerada)
            u32 start;  // primeiro número (numerada)
        } list;
        struct {
            Md_Task task;
        } item;
        struct {
            u32 columns;           // células do cabeçalho
            const Md_Align *align; // columns alinhamentos
        } table;
        struct {
            bool header;
        } row;
        struct {
            Md_Align align;
        } cell;
        struct {
            Str8 url; // destino com escapes e entidades resolvidos (autolink de e-mail: "mailto:…")
            Str8 title;           // vazio sem título
            Md_Image_Attrs attrs; // só em MD_IMAGE
        } link;
        struct {
            Md_Callout_Kind kind;
            Md_Fold fold;
        } callout;
        struct {
            bool display; // $$…$$ dentro do texto
        } math;
        struct {
            Str8 hint; // vazio sem dica
        } cloze;
        Md_Span_Attrs span; // MD_SPAN
        struct {
            Str8 label;    // o rótulo como escrito, sem [^ ]
            u32 number;    // 1, 2, ... na ordem da primeira referência
            u32 ref_count; // quantas referências apontam para ela
        } footnote;
        struct {
            Md_Node *def; // a MD_FOOTNOTE_DEF
            u32 number;   // = def->footnote.number
            u32 ordinal;  // 1 na primeira referência a essa nota, 2 na segunda, ...
        } footnote_ref;
    };
};

typedef struct Md_Document {
    Md_Node *root; // MD_DOCUMENT; nullptr se error não é vazio
    Str8 source;   // o texto analisado (cópia na arena, com U+FFFD no lugar do inválido)
    Str8 error;    // vazio em caso de sucesso; mensagem em português caso contrário
} Md_Document;

// Analisa `text` (UTF-8, qualquer conteúdo) com as opções dadas. Tudo vai para `arena`.
[[nodiscard]] Md_Document md_parse(Arena *arena, Str8 text, Md_Options options);

// Percurso da árvore sem recursão, em pré-ordem, com um evento de entrada e um de saída por nó
// (folhas inclusive: a saída vem logo depois da entrada):
//
//   Md_Walk walk = md_walk_begin(doc.root);
//   while (md_walk_next(&walk)) { if (walk.entering) ... else ... }
//
// Para pular os filhos de um nó, chame md_walk_skip_children logo depois da entrada nele.
typedef struct Md_Walk {
    Md_Node *root;
    Md_Node *node;
    bool entering;
    bool skip; // interno: md_walk_skip_children
} Md_Walk;

static inline Md_Walk md_walk_begin(Md_Node *root)
{
    return (Md_Walk) {root, nullptr, false, false};
}
bool md_walk_next(Md_Walk *walk);
void md_walk_skip_children(Md_Walk *walk);

#endif // MARKDOWN_H
