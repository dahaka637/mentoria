// app_doc.c — o renderizador de documento (app_internal.h, "Documentos"), primeira parte: os tipos
// da composição, as medidas, as faces com a cadeia de reserva e o texto corrido (inline): estilos
// misturados, fórmulas e imagens em linha, quebra de linhas e as operações de desenho de cada
// linha. Os blocos ficam em app_doc_blocks.c, os gráficos em app_doc_chart.c e o quadro (medida,
// nós da UI, interação e desenho) em app_doc_view.c.
//
// Unidades: a composição é feita em pixels, na escala do quadro em que foi pedida (é ela que dá a
// quebra das linhas e os tamanhos dos glifos), com as medidas do design em dp. Tudo o que vai para
// uma folha fica em px a partir do canto dela; linhas de base em pixels inteiros (as máscaras dos
// glifos ficam nítidas e não tremem ao rolar).

// ---- Medidas (dp; docs/design-visual.md, "Notas: leitura") --------------------------------------

static constexpr f32 APP_DOC_BODY = 19.0f; // Literata de texto: o corpo
static constexpr f32 APP_DOC_BODY_LINE = 31.0f;
static constexpr f32 APP_DOC_INNER = 18.0f; // chamadas e citações
static constexpr f32 APP_DOC_INNER_LINE = 29.0f;
static constexpr f32 APP_DOC_QUESTION = 18.5f; // pergunta de recuperação ativa
static constexpr f32 APP_DOC_QUESTION_LINE = 30.0f;
static constexpr f32 APP_DOC_BASELINE = 0.70f;   // fração da linha acima da linha de base
static constexpr f32 APP_DOC_MATH_SCALE = 1.08f; // fórmula em linha: a altura-x da Literata
static constexpr f32 APP_DOC_MATH_DISPLAY = 21.0f;
static constexpr f32 APP_DOC_ATOM_PAD = 4.0f; // folga acima e abaixo de uma fórmula alta na linha
static constexpr f32 APP_DOC_CODE_SCALE = 0.84f; // código em linha / tamanho do texto
static constexpr f32 APP_DOC_CODE_PAD = 4.0f;    // folga do fundo do código, de cada lado
static constexpr f32 APP_DOC_KBD_SCALE = 0.70f;  // tecla / tamanho do texto (13,5 no corpo)
static constexpr f32 APP_DOC_KBD_PAD = 6.0f;
static constexpr f32 APP_DOC_TAG_SCALE = 0.68f; // etiqueta / tamanho do texto
static constexpr f32 APP_DOC_TAG_PAD = 8.0f;
static constexpr f32 APP_DOC_SCRIPT_SCALE = 0.75f; // sobrescrito e subscrito
static constexpr f32 APP_DOC_NOTE_SCALE = 0.64f;   // número da referência de rodapé
static constexpr f32 APP_DOC_UNDERLINE = 3.0f;     // do sublinhado à linha de base
static constexpr f32 APP_DOC_CLOZE_PAD = 7.0f;     // folga da lacuna, de cada lado do texto
static constexpr f32 APP_DOC_CLOZE_MIN = 2.5f;     // largura mínima da lacuna, em ems
static constexpr f32 APP_DOC_LINK_ALPHA = 0.45f;   // sublinhado de link em repouso

// ---- Operações de desenho -----------------------------------------------------------------------

typedef struct App_DocGlyph {
    u32 glyph;
    f32 x; // px a partir do canto da folha (origem do glifo)
} App_DocGlyph;

typedef enum : u8 {
    APP_DOC_OP_BOX,     // caixa (r_box): fundos, réguas, barras
    APP_DOC_OP_GLYPHS,  // glifos de uma face, num tamanho, numa cor e numa linha de base
    APP_DOC_OP_IMAGE,   // uma imagem do documento, no tamanho de `rect`
    APP_DOC_OP_MASK,    // máscara A8 pintada numa cor (as formas dos gráficos)
    APP_DOC_OP_CHEVRON, // o chevron de um recolhível: → fechado, ↓ aberto
    APP_DOC_OP_BITMAP,  // uma imagem pronta da composição (os desenhos), 1:1 no canto de `rect`
} App_DocOpKind;

enum : u32 {
    APP_DOC_OP_SCROLLS = 1u << 0u,   // anda com a rolagem horizontal da folha
    APP_DOC_OP_STRETCH = 1u << 1u,   // decoração de contêiner: rect.y1 conta a partir do fim dele
    APP_DOC_OP_IF_OPEN = 1u << 2u,   // só com o recolhível `ref` aberto (o alvo, sem esperar)
    APP_DOC_OP_IF_CLOSED = 1u << 3u, // só com ele fechado
    APP_DOC_OP_LINK = 1u << 4u,      // sublinhado do link `ref`: inteiro com o link em hover
    APP_DOC_OP_CLIP = 1u << 5u,      // GLYPHS: só pinta dentro de text.clip (peças montadas)
};

typedef struct App_DocOp {
    App_DocOpKind kind;
    u32 flags;
    u32 ref;     // recolhível (IF_OPEN, IF_CLOSED, CHEVRON) ou link (LINK)
    Rect rect;   // px na folha; GLYPHS e CHEVRON: a faixa da linha (só para pular o invisível)
    Color color; // BOX: o preenchimento; GLYPHS, MASK, CHEVRON: a tinta
    union {
        struct {
            Color border;
            f32 border_width;
            R_Corners radius;
        } box;
        struct {
            const Font_Face *face;
            f32 size;     // px
            f32 baseline; // px inteiros
            const App_DocGlyph *glyphs;
            u32 count;
            Rect clip; // px na folha, inteiros (APP_DOC_OP_CLIP)
        } text;
        struct {
            u32 index; // em App_Doc.images
            f32 radius;
        } image;
        struct {
            const u8 *coverage; // rect.x0, rect.y0 inteiros; largura × altura de rect
            i32 width;
            i32 height;
        } mask;
        struct {
            Bitmap bitmap; // na arena da composição, com id (o resumo do quadro)
        } drawing;
        struct {
            const Font_Face *face;
            f32 size;     // px inteiros
            f32 baseline; // px inteiros
            u32 closed;   // glifo e origem com o recolhível fechado
            f32 closed_x;
            u32 open;
            f32 open_x;
        } chevron;
    };
} App_DocOp;

typedef struct App_DocOps {
    App_DocOp *items;
    u32 count;
    u32 capacity;
} App_DocOps;

// Cresce um vetor da arena (o antigo fica para trás: no máximo o dobro do que sobrou).
static void *app_doc_grow(Arena *arena, void *items, u32 count, u32 *capacity, u64 size, u64 align)
{
    if (count < *capacity) {
        return items;
    }
    u32 grown = MAX(16u, *capacity * 2u);
    void *array = arena_push_array_no_zero(arena, size, grown, align);
    if (count > 0) {
        memcpy(array, items, (u64) count * size);
    }
    *capacity = grown;
    return array;
}

// Acrescenta um elemento zerado a `array` (com `count` e `capacity`) e devolve o endereço dele.
#define APP_DOC_PUSH(arena, array, count, capacity)                                   \
    ((array) = app_doc_grow((arena), (array), (count), &(capacity), sizeof(*(array)), \
                            alignof(typeof(*(array)))),                               \
     memset(&(array)[(count)], 0, sizeof(*(array))), &(array)[(count)++])

static App_DocOp *app_doc_op(Arena *arena, App_DocOps *ops, App_DocOpKind kind)
{
    App_DocOp *op = APP_DOC_PUSH(arena, ops->items, ops->count, ops->capacity);
    op->kind = kind;
    return op;
}

// ---- Caixas -------------------------------------------------------------------------------------
// A composição é uma árvore: folhas com as operações de desenho e altura fixa, e contêineres que
// empilham os filhos (um recolhível é um contêiner que mostra uma fração da altura natural). Cada
// quadro só soma as alturas (app_doc_view.c): abrir e fechar não compõe nada de novo.

typedef enum : u8 {
    APP_DOC_LEAF,  // operações e altura fixa
    APP_DOC_STACK, // filhos empilhados, com folga em cima e embaixo
    APP_DOC_FOLD,  // como STACK, mostrando a fração do recolhível `fold` (ou o resto, invert)
} App_DocBoxKind;

typedef struct App_DocBox App_DocBox;
struct App_DocBox {
    App_DocBox *first;
    App_DocBox *last;
    App_DocBox *next;
    App_DocBoxKind kind;
    bool invert;  // FOLD: aparece com o recolhível fechado (o gráfico ⇄ a tabela)
    u32 fold;     // FOLD: índice em App_DocLayout.folds
    u32 scroller; // LEAF: 1 + índice em App_DocLayout.scrollers; 0 = não rola
    f32 x;        // px a partir da esquerda do pai
    f32 space;    // px acima (desde o irmão anterior ou o topo do pai)
    f32 width;
    f32 height; // LEAF: a altura; contêineres: a do último quadro
    f32 pad_top;
    f32 pad_bottom;
    f32 first_baseline; // px do topo à primeira linha de base (os marcadores das listas)
    App_DocOp *ops;     // LEAF: o conteúdo; contêineres: decorações (fundo, régua, marcador)
    u32 op_count;
    u32 sel_first; // LEAF: as linhas selecionáveis dela, em App_DocLayout.sel_lines
    u32 sel_count;
    // Do quadro (app_doc_view.c).
    f32 left;   // px da esquerda do documento
    f32 top;    // px do topo do documento
    f32 shown;  // fração visível dos recolhíveis em volta (0 = escondida)
    f32 offset; // FOLD: px da altura natural que não aparecem (o recorte da revelação)
};

// O papel de um recolhível: o que ele mostra e o nome do botão dele na árvore semântica. Os do
// baralho e do teste são as peças do estado deles (App_DocDeck, App_DocQuiz): só o dono do estado
// os abre e fecha.
typedef enum : u8 {
    APP_DOC_FOLD_SECTION,  // recolhível (> [!tipo]±, <details>): o nome é o título
    APP_DOC_FOLD_QUESTION, // a resposta de uma pergunta de recuperação ativa (number)
    APP_DOC_FOLD_CHART,    // o gráfico ⇄ a tabela (aberto: a tabela)
    APP_DOC_FOLD_CLOZE,    // uma lacuna: aberta, a resposta à vista (name: a resposta; hint)
    APP_DOC_FOLD_PAGE,     // o cartão `slot` do baralho `owner` à vista
    APP_DOC_FOLD_BACK,     // o verso do cartão `slot` do baralho `owner`
    APP_DOC_FOLD_ANSWERED, // o teste `owner` respondido (o comentário, as cores da resposta)
    APP_DOC_FOLD_CHOSEN,   // a alternativa `slot` do teste `owner` é a escolhida
} App_DocFoldRole;

typedef struct App_DocFold {
    u32 node; // Md_Node.begin: a identidade na sessão (App_DocState)
    App_DocFoldRole role;
    bool open;    // o alvo
    bool instant; // sem animação (o gráfico ⇄ a tabela, as páginas do baralho, o teste)
    u32 number;   // QUESTION: a da pergunta (1, 2...), no nome do botão
    u32 owner;    // PAGE, BACK: o baralho; ANSWERED, CHOSEN: o teste
    u32 slot;     // PAGE, BACK: o cartão; CHOSEN: a alternativa
    Str8 name;    // SECTION: o título; CLOZE: a resposta (o nome do botão na árvore semântica)
    Str8 hint;    // CLOZE: a dica
    u32 text_begin, text_end; // CLOZE: a resposta em App_DocLayout.text (sai do texto à vista)
    f32 fraction;             // do quadro: a parte aberta, de 0 a 1
    App_DocBox *box;
} App_DocFold;

// Um baralho (os > [!cartao] seguidos): um cartão à vista por vez. Cada cartão tem dois
// recolhíveis seguidos a partir de `fold`: a página (instantâneo) e o verso (animado).
typedef struct App_DocDeck {
    u32 node;    // Md_Node.begin do primeiro cartão: a identidade na sessão
    u32 count;   // cartões
    u32 current; // o cartão à vista
    u32 fold; // a página do primeiro cartão; o verso dele em fold + 1, o 2º cartão em fold + 2...
} App_DocDeck;

// Um teste (> [!teste]): `fold` é o "respondido" e, depois dele, um por alternativa (a escolhida).
typedef struct App_DocQuiz {
    u32 node;          // Md_Node.begin da chamada: a identidade na sessão
    u32 number;        // "Teste N"
    u32 count;         // alternativas
    u32 fold;          // ANSWERED; a alternativa k em fold + 1 + k
    u32 chosen;        // 1 + a alternativa escolhida (0 = sem resposta)
    const bool *right; // por alternativa: é certa ([x])
    const Str8 *names; // por alternativa: "A. texto" (a árvore semântica)
} App_DocQuiz;

typedef enum : u8 {
    APP_DOC_TARGET_LINK,     // index: o link; part: o pedaço (um link pode quebrar a linha)
    APP_DOC_TARGET_FOLD,     // index: o recolhível
    APP_DOC_TARGET_NOTE_REF, // index: o número do rodapé; part: a referência (ordinal)
    APP_DOC_TARGET_NOTE,     // index: o número do rodapé (volta à referência)
    APP_DOC_TARGET_CHART,    // inspeção dos valores, por mouse e teclado
    APP_DOC_TARGET_SCROLL,   // index: a folha que rola na horizontal (foco: ← e →)
    APP_DOC_TARGET_DECK,     // index: o baralho; part: APP_DOC_DECK_* (foco: ← e → trocam)
    APP_DOC_TARGET_QUIZ,     // index: o teste; part: a alternativa ou APP_DOC_QUIZ_REDO
} App_DocTargetKind;

enum : u32 {
    APP_DOC_DECK_PREVIOUS = 0,
    APP_DOC_DECK_NEXT = 1,
    APP_DOC_DECK_FLIP = 2,
    APP_DOC_QUIZ_REDO = 0xFFFFu, // o Refazer de um teste respondido
};

typedef struct App_DocTarget {
    App_DocTargetKind kind;
    const App_Chart *chart; // somente APP_DOC_TARGET_CHART; vive na composição
    u32 selected;           // categoria inspecionada
    bool focusable;         // o primeiro pedaço de um link; os outros só recebem o clique
    bool veil;              // véu de hover (botões e cabeçalhos de recolhíveis)
    bool inside;            // anel de foco por dentro (cabeçalhos da largura toda)
    bool scrolls;           // anda com a rolagem horizontal da folha
    bool gate_open;         // com `gate`: o alvo vale com o recolhível aberto (senão, fechado)
    u32 gate;               // 1 + o recolhível de que o alvo depende (as alternativas e o Refazer)
    u32 index;
    u32 part;
    App_DocBox *leaf;
    Rect rect;  // px na folha
    f32 radius; // px: véu e anel
} App_DocTarget;

typedef struct App_DocScroller {
    App_DocBox *leaf;
    Rect view;   // px na folha: a janela que rola
    f32 content; // px de largura do que rola
    f32 offset;  // px rolados
    Rect screen; // do quadro: a janela na tela (a roda horizontal)
    u32 target;  // índice do alvo de foco dele
} App_DocScroller;

// O texto do documento para a seleção e a cópia. Cada glifo (ou espaço, ou fórmula) que aparece é
// um átomo com a faixa em x na linha e a faixa de bytes no fluxo `App_DocLayout.text`: o texto puro
// do documento na ordem da leitura (parágrafos separados por linha em branco, linhas de código e
// de tabela por quebra, células por tabulação; a quebra automática de linha não entra, então o
// fluxo não depende da largura e uma seleção sobrevive a recompor). Uma seleção são dois
// deslocamentos nesse fluxo.
typedef struct App_DocSelAtom {
    f32 x0, x1;     // px a partir da esquerda da folha (rolagem horizontal não incluída)
    u32 begin, end; // bytes em App_DocLayout.text
} App_DocSelAtom;

typedef struct App_DocSelLine {
    App_DocBox *leaf;
    f32 y0, y1; // px a partir do topo da folha
    u32 first;  // primeiro átomo em App_DocLayout.sel_atoms
    u32 count;
    bool scrolls; // anda com a rolagem horizontal da folha
} App_DocSelLine;

// Um link: o destino e o texto que aparece (o nome dele na árvore semântica: era a URL).
typedef struct App_DocLink {
    Str8 url;
    Str8 name;
} App_DocLink;

typedef struct App_DocLayout {
    App_DocBox *root;
    App_DocFold *folds;
    u32 fold_count;
    u32 fold_capacity;
    App_DocDeck *decks;
    u32 deck_count;
    u32 deck_capacity;
    App_DocQuiz *quizzes;
    u32 quiz_count;
    u32 quiz_capacity;
    App_DocTarget *targets;
    u32 target_count;
    u32 target_capacity;
    App_DocLink *links;
    u32 link_count;
    u32 link_capacity;
    App_DocScroller *scrollers;
    u32 scroller_count;
    u32 scroller_capacity;
    App_DocHeading *headings;
    App_DocBox **heading_boxes;
    u32 heading_count;
    u32 heading_capacity;
    u32 heading_box_capacity;
    App_DocBox **notes; // por número de rodapé - 1: a folha do número (a volta)
    u32 note_count;
    // Texto selecionável (App_DocSelAtom).
    App_DocSelLine *sel_lines;
    u32 sel_line_count;
    u32 sel_line_capacity;
    App_DocSelAtom *sel_atoms;
    u32 sel_atom_count;
    u32 sel_atom_capacity;
    u8 *text;
    u32 text_len;
    u32 text_capacity;
    const App_DocBox *sel_leaf; // a folha e o topo (px) da última corrida de texto registrada
    f32 sel_top;
} App_DocLayout;

struct App_Doc {
    App *app;
    Arena *arena;        // o documento: o texto analisado, as imagens, as cópias
    Arena *layout_arena; // a composição, zerada a cada composição
    u64 key;             // hash da chave (os recolhíveis lembrados na sessão)
    u32 flags;
    Md_Document md;
    Db_NoteImage *images;
    u32 image_count;
    u64 failed_images; // as que não decodificaram (bit do índice, até 64): viram o aviso
    Str8 title;
    // A composição e a chave do cache.
    bool composed;
    i32 width_px;
    f32 scale;
    bool dark;
    App_DocLayout layout;
    u32 compositions; // composições feitas (medida e testes)
    // Do quadro.
    f32 height; // px
    UI_Id id;
    UI_Id scroll;
    u32 hover;      // 1 + o alvo em hover (véu, sublinhado)
    u32 hover_link; // 1 + o link em hover
    u32 *note_back; // por rodapé: 1 + o alvo da referência de onde se veio
    // Seleção de texto (app_doc_view.c): deslocamentos em layout.text; iguais = nada selecionado.
    u32 sel_anchor;
    u32 sel_focus;
    u32 sel_from; // a faixa do clique (palavra, parágrafo) que o arrasto nunca solta
    u32 sel_to;
    bool selecting;   // o botão está apertado: o arrasto move `sel_focus`
    u32 sel_clicks;   // cliques seguidos (1, 2 = palavra, 3 = parágrafo)
    u64 sel_click_us; // o instante e o lugar do último clique (px)
    V2 sel_click_at;
};

// ---- Composição: contexto e estilos -------------------------------------------------------------

typedef struct App_DocBuild {
    App *app;
    App_Doc *doc;
    Arena *arena; // a da composição
    const App_Theme *theme;
    f32 scale;
    App_DocLayout *layout;
    u32 figures;   // figuras numeradas
    u32 questions; // perguntas de recuperação ativa numeradas
    u32 quizzes;   // testes numerados
    u32 last_link; // 1 + o último link com pedaço (para numerar os pedaços)
    u32 link_part;
    App_DocBox *sel_leaf; // com valor, app_doc_label registra o texto dele para a seleção
    // Dentro de uma tabela: o topo (px) da linha da célula em composição. A seleção separa as
    // células pela linha delas, não pelo topo do texto, que varia com a altura de cada uma (o
    // cabeçalho centra o texto: uma célula que quebra começaria mais acima).
    bool sel_in_row;
    f32 sel_row_top;
} App_DocBuild;

static f32 app_doc_px(const App_DocBuild *b, f32 dp) { return dp * b->scale; }

// px inteiros, no mínimo 1 (espessuras nítidas).
static f32 app_doc_crisp(const App_DocBuild *b, f32 dp)
{
    return MAX(1.0f, floorf(dp * b->scale + 0.5f));
}

static f32 app_doc_round(f32 px) { return floorf(px + 0.5f); }

// ---- Estado da sessão e recolhíveis -------------------------------------------------------------

// O que a sessão lembra de `node` no documento `doc` (App_DocState); nulo se nada.
static const App_DocState *app_doc_state(const App *app, u64 doc, App_DocStateKind kind, u32 node)
{
    for (const App_DocState *state = app->doc_states; state != nullptr; state = state->next) {
        if (state->doc == doc && state->kind == kind && state->node == node) {
            return state;
        }
    }
    return nullptr;
}

// Um recolhível novo. Os que o dono abre e fecha (seção, pergunta, gráfico, lacuna, verso) vêm
// como a sessão lembra, ou `open` sem lembrança; os do estado de um baralho ou de um teste (página,
// respondido, escolhida), como `open` manda.
static u32 app_doc_fold(App_DocBuild *b, App_DocFoldRole role, u32 node, bool open, bool instant)
{
    App_DocLayout *layout = b->layout;
    App_DocFold *fold =
        APP_DOC_PUSH(b->arena, layout->folds, layout->fold_count, layout->fold_capacity);
    bool owned =
        role == APP_DOC_FOLD_PAGE || role == APP_DOC_FOLD_ANSWERED || role == APP_DOC_FOLD_CHOSEN;
    const App_DocState *state =
        owned ? nullptr : app_doc_state(b->app, b->doc->key, APP_DOC_STATE_FOLD, node);
    fold->node = node;
    fold->role = role;
    fold->open = state != nullptr ? state->open : open;
    fold->instant = instant;
    fold->fraction = fold->open ? 1.0f : 0.0f;
    return layout->fold_count - 1;
}

// ---- Texto selecionável -------------------------------------------------------------------------
// O registro do que o dono pode selecionar e copiar (App_DocSelAtom): quem compõe texto chama
// app_doc_sel_line para cada linha e app_doc_sel_atom para cada glifo (ou fórmula) dela.

static u32 app_doc_text_push(App_DocBuild *b, const u8 *bytes, u32 count)
{
    App_DocLayout *layout = b->layout;
    if (layout->text_len + count > layout->text_capacity) {
        u32 capacity = MAX(layout->text_len + count, MAX(256u, layout->text_capacity * 2u));
        u8 *grown = PUSH_ARRAY_NO_ZERO(b->arena, u8, capacity);
        if (layout->text_len > 0) {
            memcpy(grown, layout->text, layout->text_len);
        }
        layout->text = grown;
        layout->text_capacity = capacity;
    }
    if (count > 0) {
        memcpy(layout->text + layout->text_len, bytes, count);
    }
    layout->text_len += count;
    return layout->text_len - count;
}

// Abre uma linha selecionável de `leaf` (px a partir do topo dela). `new_run`: a linha abre uma
// corrida de texto (parágrafo, célula, linha de código) e leva antes o separador: tabulação na
// mesma linha da corrida anterior da folha (células), quebra numa linha seguinte da folha (linhas
// de tabela e de código) e linha em branco entre folhas.
static App_DocSelLine *app_doc_sel_line(App_DocBuild *b, App_DocBox *leaf, f32 y0, f32 y1,
                                        bool scrolls, bool new_run)
{
    App_DocLayout *layout = b->layout;
    if (new_run) {
        f32 row = b->sel_in_row ? b->sel_row_top : y0;
        if (layout->text_len > 0) {
            Str8 sep = layout->sel_leaf != leaf              ? S8("\n\n")
                       : fabsf(row - layout->sel_top) < 1.0f ? S8("\t")
                                                             : S8("\n");
            (void) app_doc_text_push(b, sep.data, (u32) sep.len);
        }
        layout->sel_leaf = leaf;
        layout->sel_top = row;
    }
    App_DocSelLine *line = APP_DOC_PUSH(b->arena, layout->sel_lines, layout->sel_line_count,
                                        layout->sel_line_capacity);
    line->leaf = leaf;
    line->y0 = y0;
    line->y1 = y1;
    line->first = layout->sel_atom_count;
    line->scrolls = scrolls;
    // As linhas de uma folha são seguidas (a vista percorre `sel_first` e `sel_count`).
    ASSERT(leaf->sel_count == 0 ||
           leaf->sel_first + leaf->sel_count == layout->sel_line_count - 1u);
    if (leaf->sel_count == 0) {
        leaf->sel_first = layout->sel_line_count - 1u;
    }
    leaf->sel_count++;
    return line;
}

static void app_doc_sel_atom(App_DocBuild *b, App_DocSelLine *line, f32 x0, f32 x1, const u8 *bytes,
                             u32 count)
{
    App_DocLayout *layout = b->layout;
    App_DocSelAtom *atom = APP_DOC_PUSH(b->arena, layout->sel_atoms, layout->sel_atom_count,
                                        layout->sel_atom_capacity);
    atom->x0 = x0;
    atom->x1 = x1;
    atom->begin = app_doc_text_push(b, bytes, count);
    atom->end = atom->begin + count;
    line->count++;
}

static void app_doc_sel_codepoint(App_DocBuild *b, App_DocSelLine *line, f32 x0, f32 x1, u32 cp)
{
    u8 bytes[4];
    u32 count = utf8_encode(cp, bytes);
    app_doc_sel_atom(b, line, x0, x1, bytes, count);
}

typedef enum : u8 {
    APP_DOC_READ,  // Literata de texto: corpo, chamadas, citações, h3
    APP_DOC_TITLE, // Literata 36pt SemiBold: h1 e h2
    APP_DOC_UI,    // Inter: tabelas, legendas, rodapés, h4 a h6
} App_DocFamily;

typedef struct App_DocStyle {
    App_DocFamily family;
    u8 weight;    // 0 regular, 1 medium (só a Inter), 2 semibold
    f32 size;     // dp
    f32 line;     // dp
    f32 base;     // fração da linha acima da linha de base
    Color color;  // texto
    Color strong; // negrito
    Md_Align align;
    // O texto corrido (parágrafos, listas, citações, chamadas, perguntas e respostas) sai
    // justificado; títulos, células de tabela, legendas e rodapés, não.
    bool justify;
} App_DocStyle;

// A face de um estilo de texto.
static const Font_Face *app_doc_face(const App_Fonts *fonts, App_DocFamily family, u8 weight,
                                     bool italic)
{
    switch (family) {
    case APP_DOC_READ:
        if (weight >= 2) {
            return italic ? fonts->read_semibold_italic : fonts->read_semibold;
        }
        return italic ? fonts->read_italic : fonts->read;
    case APP_DOC_TITLE:
        return italic ? fonts->read_semibold_italic : fonts->serif;
    case APP_DOC_UI:
        if (weight >= 2) {
            return italic ? fonts->semibold_italic : fonts->semibold;
        }
        if (italic) {
            return fonts->italic; // não há Inter Medium Italic
        }
        return weight == 1 ? fonts->medium : fonts->regular;
    }
    UNREACHABLE();
}

// Ícone (glifo da fonte de ícones) centrado em (cx, cy) num quadrado de `size` dp, como ui_icon:
// tamanho em px inteiros, o avanço centrado na horizontal e a caixa do em na vertical.
static void app_doc_icon(App_DocBuild *b, App_DocOps *ops, App_Icon icon, f32 size, Color color,
                         f32 cx, f32 cy)
{
    const Font_Face *face =
        icon.style == APP_ICON_SOLID ? b->app->fonts.icons_solid : b->app->fonts.icons_regular;
    u32 glyph = font_glyph_index(face, icon.codepoint);
    if (glyph == 0) {
        return;
    }
    f32 side = app_doc_px(b, size);
    f32 size_px = MAX(1.0f, app_doc_round(side));
    Font_VMetrics metrics = font_vmetrics(face, size_px);
    f32 advance = font_glyph_advance(face, glyph, size_px);
    f32 x0 = app_doc_round(cx - side * 0.5f);
    f32 y0 = app_doc_round(cy - side * 0.5f);
    f32 pen = x0 + app_doc_round((side - advance) * 0.5f);
    f32 baseline =
        y0 + app_doc_round((side - (metrics.ascent + metrics.descent)) * 0.5f + metrics.ascent);
    App_DocGlyph *glyphs = PUSH_STRUCT(b->arena, App_DocGlyph);
    *glyphs = (App_DocGlyph) {glyph, pen};
    App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_GLYPHS);
    op->rect = (Rect) {x0, y0, x0 + side, y0 + side};
    op->color = color;
    op->text.face = face;
    op->text.size = size_px;
    op->text.baseline = baseline;
    op->text.glyphs = glyphs;
    op->text.count = 1;
}

// Caixa de `rect` (px) com cantos de `radius` dp.
static App_DocOp *app_doc_box(App_DocBuild *b, App_DocOps *ops, Rect rect, Color fill, f32 radius)
{
    App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_BOX);
    f32 r = app_doc_px(b, radius);
    op->rect = rect;
    op->color = fill;
    op->box.radius = (R_Corners) {r, r, r, r};
    return op;
}

// Texto de uma linha, sem quebra, com a cadeia de reserva e kerning, a partir de `x` (com
// `align`, `x` é o centro ou a direita) na linha de base `baseline` (px). Devolve a largura (px).
// Com `ops` nulo, só mede.
static f32 app_doc_label(App_DocBuild *b, App_DocOps *ops, Str8 text, const Font_Face *face,
                         f32 size, Color color, f32 x, f32 baseline, Md_Align align, u32 flags)
{
    f32 size_px = app_doc_px(b, size);
    TempArena scratch = scratch_begin(&b->arena, 1);
    u64 capacity = text.len;
    App_DocGlyph *glyphs = PUSH_ARRAY_NO_ZERO(scratch.arena, App_DocGlyph, capacity + 1u);
    u32 *cps = PUSH_ARRAY_NO_ZERO(scratch.arena, u32, capacity + 1u);
    Str8 *sources = PUSH_ARRAY_NO_ZERO(scratch.arena, Str8, capacity + 1u); // as sequências
    u32 count = 0;
    f32 pen = 0.0f;
    for (u64 at = 0; at < text.len;) {
        UTF8Decode decoded = utf8_decode(text.data + at, text.len - at);
        u32 codepoint = decoded.codepoint;
        if (codepoint == '\t') {
            codepoint = ' ';
        } else if (codepoint < 0x20u || (codepoint >= 0x7Fu && codepoint < 0xA0u) ||
                   font_is_ignorable(codepoint)) {
            at += decoded.size;
            continue;
        }
        u64 size_bytes = decoded.size;
        u32 glyph = codepoint == ' ' ? font_glyph_index(face, ' ')
                                     : font_glyph_at(face, str8_skip(text, at), &size_bytes);
        if (count > 0) {
            pen += font_kerning(face, glyphs[count - 1].glyph, glyph, size_px);
        }
        glyphs[count] = (App_DocGlyph) {glyph, pen};
        cps[count] = codepoint;
        sources[count] = size_bytes > decoded.size ? str8(text.data + at, size_bytes) : (Str8) {0};
        pen += font_glyph_advance(face, glyph, size_px);
        count++;
        at += size_bytes;
    }
    f32 width = pen;
    f32 left =
        align == MD_ALIGN_CENTER ? x - width * 0.5f : (align == MD_ALIGN_RIGHT ? x - width : x);
    if (ops != nullptr && b->sel_leaf != nullptr) {
        // Código: cada linha, vazia inclusive, é uma corrida selecionável (a cópia leva o texto
        // desenhado).
        App_DocSelLine *line =
            app_doc_sel_line(b, b->sel_leaf, baseline - size_px * 1.1f, baseline + size_px * 0.5f,
                             (flags & APP_DOC_OP_SCROLLS) != 0, true);
        for (u32 i = 0; i < count; i++) {
            f32 next = i + 1 < count ? glyphs[i + 1].x : width;
            if (sources[i].len > 0) {
                app_doc_sel_atom(b, line, left + glyphs[i].x, left + next, sources[i].data,
                                 (u32) sources[i].len);
            } else {
                app_doc_sel_codepoint(b, line, left + glyphs[i].x, left + next, cps[i]);
            }
        }
    }
    if (ops != nullptr && count > 0) {
        App_DocGlyph *run = PUSH_ARRAY_NO_ZERO(b->arena, App_DocGlyph, count);
        for (u32 i = 0; i < count; i++) {
            run[i] = (App_DocGlyph) {glyphs[i].glyph, left + glyphs[i].x};
        }
        App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_GLYPHS);
        op->flags = flags;
        op->rect =
            (Rect) {left, baseline - size_px * 1.2f, left + width, baseline + size_px * 0.5f};
        op->color = color;
        op->text.face = face;
        op->text.size = size_px;
        op->text.baseline = app_doc_round(baseline);
        op->text.glyphs = run;
        op->text.count = count;
    }
    scratch_end(scratch);
    return width;
}

// ---- Texto corrido: peças -----------------------------------------------------------------------
// Os nós inline de um bloco viram uma lista plana de peças, cada uma com os estilos em vigor.

enum : u32 {
    APP_DOC_EM = 1u << 0u,
    APP_DOC_STRONG = 1u << 1u,
    APP_DOC_CODE = 1u << 2u,
    APP_DOC_MARK = 1u << 3u,
    APP_DOC_STRIKE = 1u << 4u,
    APP_DOC_UNDER = 1u << 5u,
    APP_DOC_SUP = 1u << 6u,
    APP_DOC_SUB = 1u << 7u,
    APP_DOC_KBD = 1u << 8u,
    APP_DOC_LINKED = 1u << 9u,
    APP_DOC_ERROR = 1u << 10u, // fórmula que não compôs: o LaTeX cru
    APP_DOC_NOTE = 1u << 11u,  // número de uma referência de rodapé
    APP_DOC_MUTED = 1u << 12u, // texto apagado (tarefa feita)
    APP_DOC_TAG = 1u << 13u,   // etiqueta ([texto]{.etiqueta}): a pílula com o texto menor
    // O tom (Md_Tone) de uma marcação ([texto]{.erro}): o do texto e da etiqueta, e o do
    // marca-texto (com APP_DOC_MARK; nenhum: o amarelo do ==destaque==).
    APP_DOC_TONE_SHIFT = 16u,
    APP_DOC_TONE_BITS = 0xFu << 16u,
    APP_DOC_MARK_SHIFT = 20u,
    APP_DOC_MARK_BITS = 0xFu << 20u,
};

typedef enum : u8 {
    APP_DOC_PIECE_TEXT,
    APP_DOC_PIECE_BREAK, // quebra forçada
    APP_DOC_PIECE_MATH,  // text: o LaTeX
    APP_DOC_PIECE_IMAGE, // node: o MD_IMAGE
    APP_DOC_PIECE_CLOZE, // text: a resposta; node: o MD_CLOZE
} App_DocPieceKind;

typedef struct App_DocPiece {
    App_DocPieceKind kind;
    bool display; // MATH: $$…$$
    u32 flags;
    u32 link; // 1 + índice em App_DocLayout.links; 1 + número do rodapé com APP_DOC_NOTE
    Str8 text;
    const Md_Node *node;
} App_DocPiece;

typedef struct App_DocPieces {
    App_DocPiece *items;
    u32 count;
    u32 capacity;
} App_DocPieces;

static void app_doc_piece(Arena *arena, App_DocPieces *pieces, App_DocPieceKind kind, Str8 text,
                          u32 flags, u32 link)
{
    App_DocPiece *piece = APP_DOC_PUSH(arena, pieces->items, pieces->count, pieces->capacity);
    *piece = (App_DocPiece) {.kind = kind, .flags = flags, .link = link, .text = text};
}

static Str8 app_doc_plain(Arena *arena, const Md_Node *parent);

static u32 app_doc_link(App_DocBuild *b, const Md_Node *node)
{
    App_DocLayout *layout = b->layout;
    App_DocLink *slot =
        APP_DOC_PUSH(b->arena, layout->links, layout->link_count, layout->link_capacity);
    *slot = (App_DocLink) {.url = node->link.url, .name = app_doc_plain(b->arena, node)};
    return layout->link_count;
}

// Peças dos filhos inline de `parent`. A profundidade é limitada pelo markdown
// (MD_MAX_INLINE_NESTING): a recursão também.
static void app_doc_flatten(App_DocBuild *b, Arena *arena, App_DocPieces *pieces,
                            const Md_Node *parent, u32 flags, u32 link)
{
    for (const Md_Node *node = parent->first; node != nullptr; node = node->next) {
        u32 add = 0;
        switch (node->type) {
        case MD_TEXT:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_TEXT, node->text, flags, link);
            continue;
        case MD_SOFT_BREAK:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_TEXT, S8(" "), flags, link);
            continue;
        case MD_LINE_BREAK:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_BREAK, (Str8) {0}, flags, link);
            continue;
        case MD_CODE:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_TEXT, node->text, flags | APP_DOC_CODE,
                          link);
            continue;
        case MD_MATH:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_MATH, node->text, flags, link);
            pieces->items[pieces->count - 1].display = node->math.display;
            continue;
        case MD_IMAGE:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_IMAGE, (Str8) {0}, flags, link);
            pieces->items[pieces->count - 1].node = node;
            continue;
        case MD_CLOZE:
            app_doc_piece(arena, pieces, APP_DOC_PIECE_CLOZE, node->text, flags, link);
            pieces->items[pieces->count - 1].node = node;
            continue;
        case MD_FOOTNOTE_REF: {
            Str8 number = str8_fmt(b->arena, "%u", node->footnote_ref.number);
            app_doc_piece(arena, pieces, APP_DOC_PIECE_TEXT, number, flags | APP_DOC_NOTE,
                          node->footnote_ref.number * 1024u +
                              MIN(node->footnote_ref.ordinal, 1023u));
            continue;
        }
        case MD_LINK: {
            u32 index = app_doc_link(b, node);
            app_doc_flatten(b, arena, pieces, node, flags | APP_DOC_LINKED, index);
            continue;
        }
        case MD_EMPH:
            add = APP_DOC_EM;
            break;
        case MD_STRONG:
            add = APP_DOC_STRONG;
            break;
        case MD_STRIKE:
            add = APP_DOC_STRIKE;
            break;
        case MD_HIGHLIGHT: // o amarelo, mesmo dentro de um marca-texto de outro tom
            app_doc_flatten(b, arena, pieces, node, (flags & ~APP_DOC_MARK_BITS) | APP_DOC_MARK,
                            link);
            continue;
        case MD_SPAN: {
            u32 tone = node->span.tone;
            u32 inner = flags;
            if (node->span.mark) {
                inner = (inner & ~APP_DOC_MARK_BITS) | APP_DOC_MARK | tone << APP_DOC_MARK_SHIFT;
            } else {
                inner = (inner & ~APP_DOC_TONE_BITS) | tone << APP_DOC_TONE_SHIFT;
                inner |= node->span.tag ? APP_DOC_TAG : 0u;
            }
            app_doc_flatten(b, arena, pieces, node, inner, link);
            continue;
        }
        case MD_SUPERSCRIPT:
            add = APP_DOC_SUP;
            break;
        case MD_SUBSCRIPT:
            add = APP_DOC_SUB;
            break;
        case MD_UNDERLINE:
            add = APP_DOC_UNDER;
            break;
        case MD_KBD:
            add = APP_DOC_KBD;
            break;
        default:
            // Nós de bloco não aparecem dentro do inline; HTML cru não existe com MD_EXTENSOES.
            continue;
        }
        app_doc_flatten(b, arena, pieces, node, flags | add, link);
    }
}

// O texto dos filhos inline, sem formatação (títulos para o sumário, legendas, texto alternativo).
static void app_doc_plain_into(Arena *arena, Str8List *list, const Md_Node *parent)
{
    for (const Md_Node *node = parent->first; node != nullptr; node = node->next) {
        switch (node->type) {
        case MD_TEXT:
        case MD_CODE:
        case MD_MATH:
        case MD_CLOZE:
            str8_list_push(arena, list, node->text);
            break;
        case MD_SOFT_BREAK:
        case MD_LINE_BREAK:
            str8_list_push(arena, list, S8(" "));
            break;
        default:
            app_doc_plain_into(arena, list, node);
            break;
        }
    }
}

static Str8 app_doc_plain(Arena *arena, const Md_Node *parent)
{
    Str8List list = {0};
    app_doc_plain_into(arena, &list, parent);
    return str8_trim(str8_list_join(arena, &list, (Str8) {0}));
}

// ---- Texto corrido: itens -----------------------------------------------------------------------
// Cada peça vira itens (um glifo, um espaço, uma folga, uma fórmula), já com face, tamanho e
// avanço; a quebra de linhas e o desenho trabalham sobre eles.

typedef enum : u8 {
    APP_DOC_ITEM_GLYPH,
    APP_DOC_ITEM_SPACE,  // espaço que quebra (o avanço não conta no fim da linha)
    APP_DOC_ITEM_SPACER, // folga sem glifo (o fundo do código, da tecla)
    APP_DOC_ITEM_ATOM,   // fórmula ou imagem em linha: uma caixa inteira
    APP_DOC_ITEM_BREAK,  // quebra forçada
} App_DocItemKind;

typedef struct App_DocItem {
    App_DocItemKind kind;
    bool can_break; // dá para quebrar a linha depois deste item
    u32 flags;
    u32 link;
    const Font_Face *face;
    u32 glyph;
    u32 atom;    // ATOM: índice
    u32 cp;      // GLYPH e SPACE: o ponto de código (a cópia do texto)
    Str8 source; // GLYPH de uma sequência de emoji: os bytes dela (a cópia); vazio nos outros
    f32 size;    // px do glifo
    f32 shift;   // px somados à linha de base (negativo: sobe)
    f32 advance; // px
    Color color;
} App_DocItem;

typedef struct App_DocAtom {
    f32 width, ascent, descent; // px
    Math_Layout math;           // fórmula (glyph_count + rect_count > 0 ou nada)
    f32 math_size;              // px por em da fórmula
    u32 image;                  // 1 + índice em App_Doc.images; 0 = fórmula ou lacuna
    Str8 source;                // o que a cópia leva: o LaTeX da fórmula, a resposta da lacuna
    const Md_Node *cloze;       // lacuna: o MD_CLOZE
    const Font_Face *face;      // lacuna: a face da resposta (a do texto em volta)
    const Font_Face *hint_face; // lacuna: a da dica (a itálica do texto)
    f32 text_size;              // lacuna: dp do texto
    u32 text_begin, text_end;   // lacuna: a resposta em App_DocLayout.text
} App_DocAtom;

typedef struct App_DocShaped {
    App_DocItem *items;
    u32 count;
    u32 capacity;
    App_DocAtom *atoms;
    u32 atom_count;
    u32 atom_capacity;
} App_DocShaped;

static bool app_doc_is_letter(u32 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= 0xC0u && c <= 0x24Fu && c != 0xD7u && c != 0xF7u) || (c >= 0x370u && c <= 0x3FFu);
}

static bool app_doc_is_alnum(u32 c) { return app_doc_is_letter(c) || (c >= '0' && c <= '9'); }

// A cor de um tom das marcações (Md_Tone): o sálvia, o âmbar, o vermelho, o verde dos rótulos e o
// texto secundário.
static Color app_doc_tone_color(const App_Theme *theme, u32 tone)
{
    switch (tone) {
    case MD_TONE_INFO:
        return theme->info;
    case MD_TONE_ALERTA:
        return theme->warn;
    case MD_TONE_ERRO:
        return theme->danger;
    case MD_TONE_CERTO:
        return theme->success_text;
    default:
        return theme->text_muted;
    }
}

// A cor do texto de uma peça.
static Color app_doc_piece_color(const App_DocBuild *b, const App_DocStyle *style, u32 flags)
{
    if ((flags & APP_DOC_ERROR) != 0) {
        return b->theme->danger;
    }
    if ((flags & (APP_DOC_LINKED | APP_DOC_NOTE)) != 0) {
        return b->theme->link;
    }
    u32 tone = (flags & APP_DOC_TONE_BITS) >> APP_DOC_TONE_SHIFT;
    if (tone != MD_TONE_NONE) {
        return app_doc_tone_color(b->theme, tone);
    }
    if ((flags & (APP_DOC_STRIKE | APP_DOC_MUTED | APP_DOC_TAG)) != 0) {
        return b->theme->text_muted;
    }
    if ((flags & (APP_DOC_CODE | APP_DOC_KBD)) != 0) {
        return b->theme->text;
    }
    return (flags & APP_DOC_STRONG) != 0 ? style->strong : style->color;
}

static App_DocItem *app_doc_item(Arena *arena, App_DocShaped *shaped, App_DocItemKind kind)
{
    App_DocItem *item = APP_DOC_PUSH(arena, shaped->items, shaped->count, shaped->capacity);
    item->kind = kind;
    return item;
}

static void app_doc_spacer(Arena *arena, App_DocShaped *shaped, f32 width, u32 flags, u32 link)
{
    App_DocItem *item = app_doc_item(arena, shaped, APP_DOC_ITEM_SPACER);
    item->advance = width;
    item->flags = flags;
    item->link = link;
}

static const Db_NoteImage *app_doc_image_find(const App_Doc *doc, Str8 name, u32 *index)
{
    for (u32 i = 0; i < doc->image_count; i++) {
        if (str8_equal(doc->images[i].name, name)) {
            *index = i;
            return &doc->images[i];
        }
    }
    return nullptr;
}

// Largura e altura (px) de uma imagem: os atributos ({largura=…}, em dp ou % de `available`), a
// proporção da imagem para a medida que falta e, sem nenhuma, o tamanho em pixels como dp; nunca
// mais larga que `available`.
static V2 app_doc_image_size(const App_DocBuild *b, const Db_NoteImage *image,
                             const Md_Image_Attrs *attrs, f32 available)
{
    f32 iw = (f32) MAX(1, image->width);
    f32 ih = (f32) MAX(1, image->height);
    f32 width = 0.0f;
    f32 height = 0.0f;
    if (attrs->width.unit == MD_UNIT_PERCENT) {
        width = available * (f32) attrs->width.value / 100.0f;
    } else if (attrs->width.unit == MD_UNIT_PX) {
        width = app_doc_px(b, (f32) attrs->width.value);
    }
    if (attrs->height.unit == MD_UNIT_PERCENT) {
        height = available * (f32) attrs->height.value / 100.0f;
    } else if (attrs->height.unit == MD_UNIT_PX) {
        height = app_doc_px(b, (f32) attrs->height.value);
    }
    if (width <= 0.0f && height <= 0.0f) {
        width = app_doc_px(b, iw);
    }
    if (width <= 0.0f) {
        width = height * iw / ih;
    }
    if (height <= 0.0f) {
        height = width * ih / iw;
    }
    if (width > available) {
        height *= available / width; // encolhe inteira, na proporção que tinha
        width = available;
    }
    return v2(MAX(1.0f, app_doc_round(width)), MAX(1.0f, app_doc_round(height)));
}

// Os itens de um glifo de texto com a cadeia de reserva, o kerning com o anterior da mesma face e
// as oportunidades de quebra (docs/arquitetura.md, "Documentos": UAX #14 simplificado).
static void app_doc_shape_text(Arena *arena, App_DocShaped *shaped, Str8 text,
                               const Font_Face *face, f32 size, f32 shift, Color color, u32 flags,
                               u32 link)
{
    bool breakable = (flags & (APP_DOC_KBD | APP_DOC_NOTE | APP_DOC_TAG)) == 0;
    u32 previous = 0; // o ponto de código anterior nesta peça
    u32 prior = 0;    // o anterior ao último espaço
    u32 first = shaped->count;
    for (u64 at = 0; at < text.len;) {
        UTF8Decode decoded = utf8_decode(text.data + at, text.len - at);
        u64 begin = at;
        at += decoded.size;
        u32 c = decoded.codepoint;
        // Hífen, barra e travessão viram oportunidade quando o que vem depois é letra (ou dígito,
        // na barra): "pré-qualificação", "art./§", "2021—2023"; nunca antes de um número negativo.
        if (breakable && shaped->count > first) {
            App_DocItem *last = &shaped->items[shaped->count - 1];
            bool hyphen = previous == '-' || previous == 0x2010u;
            bool slash = previous == '/';
            bool dash = previous == 0x2013u || previous == 0x2014u;
            if ((hyphen && app_doc_is_letter(c)) || (slash && app_doc_is_alnum(c)) ||
                (dash && c != ' ' && c != ',' && c != '.' && c != ')' && c != ';' && c != ':')) {
                last->can_break = true;
            }
            // "R$ 100", "§ 1º", "nº 14.133": o símbolo não fica sozinho no fim da linha.
            if (previous == ' ' && c >= '0' && c <= '9' &&
                (prior == '$' || prior == 0xA7u || prior == 0xBAu)) {
                last->can_break = false;
            }
        }
        if (c == '\t' || c == '\n') {
            c = ' ';
        }
        if (c == 0xADu || c < 0x20u || (c >= 0x7Fu && c < 0xA0u)) {
            continue; // hífen condicional (não há hifenização) e caracteres de controle
        }
        if (c == 0x200Bu) { // espaço de largura zero: só a oportunidade
            if (breakable && shaped->count > first) {
                shaped->items[shaped->count - 1].can_break = true;
            }
            continue;
        }
        if (font_is_ignorable(c)) {
            continue; // seletores de variação, ZWJ fora de uma sequência, marcas de direção...
        }
        if (c == ' ') {
            App_DocItem *item = app_doc_item(arena, shaped, APP_DOC_ITEM_SPACE);
            u32 glyph = font_glyph_index(face, ' ');
            *item = (App_DocItem) {
                .kind = breakable ? APP_DOC_ITEM_SPACE : APP_DOC_ITEM_GLYPH,
                .can_break = breakable,
                .flags = flags,
                .link = link,
                .face = face,
                .glyph = glyph,
                .cp = c,
                .size = size,
                .shift = shift,
                .advance = font_glyph_advance(face, glyph, size),
                .color = color,
            };
            prior = previous;
            previous = c;
            continue;
        }
        // O glifo na face ou nas reservas dela; uma sequência de emoji é um glifo só.
        u64 bytes = 0;
        u32 glyph = font_glyph_at(face, str8_skip(text, begin), &bytes);
        at = begin + bytes;
        if (shaped->count > first) {
            App_DocItem *last = &shaped->items[shaped->count - 1];
            if (last->kind == APP_DOC_ITEM_GLYPH && last->face == face) {
                last->advance += font_kerning(face, last->glyph, glyph, size);
            }
        }
        App_DocItem *item = app_doc_item(arena, shaped, APP_DOC_ITEM_GLYPH);
        *item = (App_DocItem) {
            .kind = APP_DOC_ITEM_GLYPH,
            .flags = flags,
            .link = link,
            .face = face,
            .glyph = glyph,
            .cp = c,
            .source = bytes > decoded.size ? str8(text.data + begin, bytes) : (Str8) {0},
            .size = size,
            .shift = shift,
            .advance = font_glyph_advance(face, glyph, size),
            .color = color,
        };
        previous = c;
    }
}

// Os itens de todas as peças, no estilo `style`.
static App_DocShaped app_doc_shape(App_DocBuild *b, Arena *arena, const App_DocPieces *pieces,
                                   const App_DocStyle *style, f32 available)
{
    const App_Fonts *fonts = &b->app->fonts;
    App_DocShaped shaped = {0};
    f32 size = app_doc_px(b, style->size);
    for (u32 p = 0; p < pieces->count; p++) {
        const App_DocPiece *piece = &pieces->items[p];
        u32 flags = piece->flags;
        u32 link = piece->link;
        if (piece->kind == APP_DOC_PIECE_BREAK) {
            app_doc_item(arena, &shaped, APP_DOC_ITEM_BREAK);
            continue;
        }
        if (piece->kind == APP_DOC_PIECE_MATH) {
            f32 math_size =
                piece->display ? app_doc_px(b, APP_DOC_MATH_DISPLAY) : size * APP_DOC_MATH_SCALE;
            Math_Layout math = math_layout(arena, fonts->math, piece->text, piece->display);
            if (math.error.len > 0) {
                // O LaTeX cru, como código, na cor de erro (brain/API/conteudo/markdown.md,
                // "Erros").
                flags |= APP_DOC_CODE | APP_DOC_ERROR;
                f32 code_size = size * APP_DOC_CODE_SCALE;
                Color color = app_doc_piece_color(b, style, flags);
                app_doc_spacer(arena, &shaped, app_doc_px(b, APP_DOC_CODE_PAD), flags, link);
                app_doc_shape_text(arena, &shaped, piece->text, fonts->mono, code_size, 0.0f, color,
                                   flags, link);
                app_doc_spacer(arena, &shaped, app_doc_px(b, APP_DOC_CODE_PAD), flags, link);
                continue;
            }
            if (piece->display) {
                app_doc_item(arena, &shaped, APP_DOC_ITEM_BREAK); // ocupa a linha
            }
            App_DocAtom *atom =
                APP_DOC_PUSH(arena, shaped.atoms, shaped.atom_count, shaped.atom_capacity);
            *atom = (App_DocAtom) {
                .width = math.width * math_size,
                .ascent = math.height * math_size,
                .descent = math.depth * math_size,
                .math = math,
                .math_size = math_size,
                .source = piece->text,
            };
            App_DocItem *item = app_doc_item(arena, &shaped, APP_DOC_ITEM_ATOM);
            item->atom = shaped.atom_count - 1;
            item->advance = atom->width;
            item->flags = flags;
            item->link = link;
            item->color = (flags & APP_DOC_LINKED) != 0 ? b->theme->link : style->color;
            if (piece->display) {
                app_doc_item(arena, &shaped, APP_DOC_ITEM_BREAK);
            }
            continue;
        }
        if (piece->kind == APP_DOC_PIECE_CLOZE) {
            // A lacuna: uma caixa inteira na largura da resposta ou da dica, a maior (fechada ou
            // aberta, a linha não muda).
            bool italic = (flags & APP_DOC_EM) != 0;
            u8 weight = (flags & APP_DOC_STRONG) != 0 ? 2 : style->weight;
            const Font_Face *face = app_doc_face(fonts, style->family, weight, italic);
            const Font_Face *hint_face = app_doc_face(fonts, style->family, style->weight, true);
            f32 answer = app_doc_label(b, nullptr, piece->text, face, style->size, 0, 0.0f, 0.0f,
                                       MD_ALIGN_LEFT, 0);
            f32 hint = app_doc_label(b, nullptr, piece->node->cloze.hint, hint_face, style->size, 0,
                                     0.0f, 0.0f, MD_ALIGN_LEFT, 0);
            f32 width = app_doc_round(MAX(MAX(answer, hint), size * APP_DOC_CLOZE_MIN) +
                                      2.0f * app_doc_px(b, APP_DOC_CLOZE_PAD));
            App_DocAtom *atom =
                APP_DOC_PUSH(arena, shaped.atoms, shaped.atom_count, shaped.atom_capacity);
            *atom = (App_DocAtom) {
                .width = width,
                .source = piece->text,
                .cloze = piece->node,
                .face = face,
                .hint_face = hint_face,
                .text_size = style->size,
            };
            App_DocItem *item = app_doc_item(arena, &shaped, APP_DOC_ITEM_ATOM);
            item->atom = shaped.atom_count - 1;
            item->advance = width;
            item->flags = flags;
            item->link = link;
            item->color = style->color;
            continue;
        }
        if (piece->kind == APP_DOC_PIECE_IMAGE) {
            u32 index = 0;
            const Db_NoteImage *image = app_doc_image_find(b->doc, piece->node->link.url, &index);
            if (image == nullptr) {
                // Imagem que não veio com a nota (ou remota): o texto alternativo, apagado.
                Str8 alt = app_doc_plain(arena, piece->node);
                const Font_Face *face = app_doc_face(fonts, style->family, style->weight, true);
                app_doc_shape_text(arena, &shaped, alt.len > 0 ? alt : piece->node->link.url, face,
                                   size, 0.0f, b->theme->text_muted, flags | APP_DOC_MUTED, link);
                continue;
            }
            V2 dims = app_doc_image_size(b, image, &piece->node->link.attrs, available);
            App_DocAtom *atom =
                APP_DOC_PUSH(arena, shaped.atoms, shaped.atom_count, shaped.atom_capacity);
            *atom = (App_DocAtom) {.width = dims.x, .ascent = dims.y, .image = index + 1};
            App_DocItem *item = app_doc_item(arena, &shaped, APP_DOC_ITEM_ATOM);
            item->atom = shaped.atom_count - 1;
            item->advance = dims.x;
            item->flags = flags;
            item->link = link;
            continue;
        }
        Color color = app_doc_piece_color(b, style, flags);
        bool italic = (flags & APP_DOC_EM) != 0;
        u8 weight = (flags & APP_DOC_STRONG) != 0 ? 2 : style->weight;
        if ((flags & APP_DOC_NOTE) != 0) {
            // A referência de rodapé: o número pequeno, alto, na cor de link.
            const Font_Face *face = app_doc_face(fonts, style->family, style->weight, false);
            app_doc_spacer(arena, &shaped, app_doc_px(b, 1.0f), flags, link);
            app_doc_shape_text(arena, &shaped, piece->text, face, size * APP_DOC_NOTE_SCALE,
                               -app_doc_round(size * 0.40f), color, flags, link);
            continue;
        }
        if ((flags & APP_DOC_CODE) != 0) {
            f32 pad = app_doc_px(b, APP_DOC_CODE_PAD);
            app_doc_spacer(arena, &shaped, pad, flags, link);
            app_doc_shape_text(arena, &shaped, piece->text, fonts->mono, size * APP_DOC_CODE_SCALE,
                               0.0f, color, flags, link);
            app_doc_spacer(arena, &shaped, pad, flags, link);
            continue;
        }
        if ((flags & APP_DOC_KBD) != 0) {
            // Uma tecla por peça: as folgas só em volta do texto todo dela.
            f32 pad = app_doc_px(b, APP_DOC_KBD_PAD);
            app_doc_spacer(arena, &shaped, pad, flags, link);
            app_doc_shape_text(arena, &shaped, piece->text, fonts->medium, size * APP_DOC_KBD_SCALE,
                               -app_doc_round(size * 0.04f), color, flags, link);
            app_doc_spacer(arena, &shaped, pad, flags, link);
            continue;
        }
        if ((flags & APP_DOC_TAG) != 0) {
            // A etiqueta, como a tecla: as folgas em volta do texto da peça, que não quebra.
            f32 pad = app_doc_px(b, APP_DOC_TAG_PAD);
            app_doc_spacer(arena, &shaped, pad, flags, link);
            app_doc_shape_text(arena, &shaped, piece->text, fonts->semibold,
                               size * APP_DOC_TAG_SCALE, -app_doc_round(size * 0.05f), color, flags,
                               link);
            app_doc_spacer(arena, &shaped, pad, flags, link);
            continue;
        }
        const Font_Face *face = app_doc_face(fonts, style->family, weight, italic);
        f32 glyph_size = size;
        f32 shift = 0.0f;
        if ((flags & APP_DOC_SUP) != 0) {
            glyph_size = size * APP_DOC_SCRIPT_SCALE;
            shift = -app_doc_round(size * 0.33f);
        } else if ((flags & APP_DOC_SUB) != 0) {
            glyph_size = size * APP_DOC_SCRIPT_SCALE;
            shift = app_doc_round(size * 0.18f);
        }
        app_doc_shape_text(arena, &shaped, piece->text, face, glyph_size, shift, color, flags,
                           link);
    }
    return shaped;
}

// ---- Texto corrido: linhas ----------------------------------------------------------------------

typedef struct App_DocLine {
    u32 begin; // primeiro item
    u32 end;   // depois do último item que aparece (os espaços do fim ficam de fora)
    f32 width; // px
    f32 ascent;
    f32 descent;
} App_DocLine;

typedef struct App_DocInline {
    f32 height;         // px
    f32 first_baseline; // px do topo à primeira linha de base
    f32 width;          // px da linha mais larga
    f32 min_width;      // px do maior trecho sem oportunidade de quebra
    u32 line_count;
} App_DocInline;

// Quebra os itens em linhas de até `width` px (sem limite: INFINITY), na ordem do texto:
// quebras forçadas, depois a última oportunidade que cabe e, numa palavra maior que a linha, por
// caractere. Espaços no fim de uma linha não contam, e os do começo da seguinte somem.
static App_DocLine *app_doc_break(Arena *arena, const App_DocShaped *shaped, f32 width,
                                  u32 *line_count)
{
    App_DocLine *lines = nullptr;
    u32 count = 0;
    u32 capacity = 0;
    u32 i = 0;
    while (i < shaped->count) {
        u32 start = i;
        f32 used = 0.0f;
        u32 last_break = UINT32_MAX;
        u32 end = shaped->count;
        u32 next = shaped->count;
        for (u32 j = start; j < shaped->count; j++) {
            const App_DocItem *item = &shaped->items[j];
            if (item->kind == APP_DOC_ITEM_BREAK) {
                end = j;
                next = j + 1;
                break;
            }
            if (item->kind != APP_DOC_ITEM_SPACE && used + item->advance > width + 0.01f &&
                j > start) {
                end = last_break != UINT32_MAX ? last_break + 1 : j;
                next = end;
                break;
            }
            used += item->advance;
            if (item->can_break) {
                last_break = j;
            }
        }
        App_DocLine *line = APP_DOC_PUSH(arena, lines, count, capacity);
        u32 visible = end;
        while (visible > start && shaped->items[visible - 1].kind == APP_DOC_ITEM_SPACE) {
            visible--;
        }
        line->begin = start;
        line->end = visible;
        for (u32 j = start; j < visible; j++) {
            line->width += shaped->items[j].advance;
        }
        i = next;
        // Os espaços que sobraram no começo da próxima linha (depois de uma quebra automática).
        while (i < shaped->count && shaped->items[i].kind == APP_DOC_ITEM_SPACE &&
               (next == end && end != shaped->count)) {
            i++;
        }
    }
    *line_count = count;
    return lines;
}

// Acrescenta um alvo à composição.
static App_DocTarget *app_doc_target(App_DocBuild *b, App_DocTargetKind kind, u32 index,
                                     App_DocBox *leaf, Rect rect)
{
    App_DocLayout *layout = b->layout;
    App_DocTarget *target =
        APP_DOC_PUSH(b->arena, layout->targets, layout->target_count, layout->target_capacity);
    *target = (App_DocTarget) {
        .kind = kind, .focusable = true, .index = index, .leaf = leaf, .rect = rect};
    return target;
}

// Desenha o fundo (back) ou o traço (!back) de uma decoração de `flag` nos trechos da linha em
// que ela vale; `xs` é a posição de cada item da linha.
static void app_doc_decorate(App_DocBuild *b, App_DocOps *ops, App_DocBox *leaf,
                             const App_DocShaped *shaped, const App_DocLine *line, const f32 *xs,
                             u32 flag, f32 baseline, f32 top, f32 bottom, f32 size, u32 scrolls)
{
    const App_Theme *theme = b->theme;
    for (u32 i = line->begin; i < line->end;) {
        const App_DocItem *first = &shaped->items[i];
        if ((first->flags & flag) == 0) {
            i++;
            continue;
        }
        // O trecho: os itens seguidos com a decoração (do mesmo link, do mesmo tom; uma tecla ou
        // etiqueta acaba onde duas folgas se encontram).
        u32 tones = flag == APP_DOC_MARK  ? APP_DOC_MARK_BITS
                    : flag == APP_DOC_TAG ? APP_DOC_TONE_BITS
                                          : 0u;
        bool boxed = flag == APP_DOC_KBD || flag == APP_DOC_TAG;
        u32 j = i + 1;
        while (j < line->end && (shaped->items[j].flags & flag) != 0 &&
               ((flag != APP_DOC_LINKED && flag != APP_DOC_NOTE) ||
                shaped->items[j].link == first->link) &&
               (shaped->items[j].flags & tones) == (first->flags & tones) &&
               !(boxed && shaped->items[j].kind == APP_DOC_ITEM_SPACER &&
                 shaped->items[j - 1].kind == APP_DOC_ITEM_SPACER)) {
            j++;
        }
        f32 x0 = xs[i - line->begin];
        f32 x1 = xs[j - 1 - line->begin] + shaped->items[j - 1].advance;
        App_DocOp *op = nullptr;
        switch (flag) {
        case APP_DOC_MARK: {
            // O marca-texto: o amarelo do ==destaque== ou o tom do span, translúcido.
            u32 tone = (first->flags & APP_DOC_MARK_BITS) >> APP_DOC_MARK_SHIFT;
            Color fill = tone == MD_TONE_NONE ? theme->mark
                                              : app_alpha(app_doc_tone_color(theme, tone),
                                                          theme->dark ? 0.28f : 0.24f);
            op = app_doc_box(b, ops,
                             (Rect) {x0 - app_doc_px(b, 2.0f), baseline - size * 0.86f,
                                     x1 + app_doc_px(b, 2.0f), baseline + size * 0.32f},
                             fill, 3.0f);
            break;
        }
        case APP_DOC_TAG: {
            // A etiqueta: a pílula no tom (sem tom, o fundo do código), o texto na cor dele.
            u32 tone = (first->flags & APP_DOC_TONE_BITS) >> APP_DOC_TONE_SHIFT;
            Color fill = tone == MD_TONE_NONE ? theme->code_inline
                                              : app_alpha(app_doc_tone_color(theme, tone),
                                                          theme->dark ? 0.18f : 0.13f);
            f32 y0 = app_doc_round(baseline - size * 0.76f);
            f32 y1 = app_doc_round(baseline + size * 0.20f);
            op = app_doc_box(b, ops,
                             (Rect) {x0 + app_doc_px(b, 1.0f), y0, x1 - app_doc_px(b, 1.0f), y1},
                             fill, (y1 - y0) * 0.5f / b->scale);
            break;
        }
        case APP_DOC_CODE:
            op = app_doc_box(b, ops,
                             (Rect) {x0 + app_doc_px(b, 1.0f), baseline - size * 0.80f,
                                     x1 - app_doc_px(b, 1.0f), baseline + size * 0.30f},
                             (first->flags & APP_DOC_ERROR) != 0
                                 ? color_with_alpha(theme->danger, 0.10f)
                                 : theme->code_inline,
                             4.0f);
            break;
        case APP_DOC_KBD:
            op = app_doc_box(b, ops,
                             (Rect) {x0 + app_doc_px(b, 1.0f), baseline - size * 0.78f,
                                     x1 - app_doc_px(b, 1.0f), baseline + size * 0.22f},
                             theme->track, 5.0f);
            break;
        case APP_DOC_LINKED:
        case APP_DOC_UNDER: {
            f32 y = baseline + app_doc_round(app_doc_px(b, APP_DOC_UNDERLINE));
            bool link = flag == APP_DOC_LINKED;
            op = app_doc_box(
                b, ops, (Rect) {x0, y, x1, y + app_doc_crisp(b, 1.0f)},
                link ? color_with_alpha(theme->link, APP_DOC_LINK_ALPHA) : first->color, 0.0f);
            if (link) {
                op->flags |= APP_DOC_OP_LINK;
                op->ref = first->link;
                // Um alvo por pedaço do link; só o primeiro entra no Tab.
                if (b->last_link == first->link) {
                    b->link_part++;
                } else {
                    b->last_link = first->link;
                    b->link_part = 0;
                }
                App_DocTarget *target = app_doc_target(b, APP_DOC_TARGET_LINK, first->link - 1,
                                                       leaf, (Rect) {x0, top, x1, bottom});
                target->part = b->link_part;
                target->focusable = b->link_part == 0;
                target->radius = app_doc_px(b, 3.0f);
                target->scrolls = scrolls != 0;
            }
            break;
        }
        case APP_DOC_STRIKE: {
            f32 y = app_doc_round(baseline - size * 0.30f);
            op = app_doc_box(b, ops, (Rect) {x0, y, x1, y + app_doc_px(b, 1.2f)}, theme->text_muted,
                             0.0f);
            break;
        }
        case APP_DOC_NOTE: {
            App_DocTarget *target = app_doc_target(
                b, APP_DOC_TARGET_NOTE_REF, first->link / 1024u, leaf,
                (Rect) {x0 - app_doc_px(b, 2.0f), top, x1 + app_doc_px(b, 2.0f), bottom});
            target->part = first->link % 1024u;
            target->radius = app_doc_px(b, 3.0f);
            target->scrolls = scrolls != 0;
            break;
        }
        default:
            break;
        }
        if (op != nullptr) {
            op->flags |= scrolls;
        }
        i = j;
    }
}

// As operações de uma fórmula (glifos, recortes das peças montadas e retângulos) com a origem em
// (x, baseline).
static void app_doc_math_ops(App_DocBuild *b, App_DocOps *ops, const App_DocAtom *atom, f32 x,
                             f32 baseline, Color color, u32 scrolls)
{
    const Math_Layout *math = &atom->math;
    f32 s = atom->math_size;
    const Font_Face *face = b->app->fonts.math;
    for (u32 g = 0; g < math->glyph_count;) {
        const Math_Glyph *glyph = &math->glyphs[g];
        bool clip = glyph->clip_from != glyph->clip_to;
        f32 base = app_doc_round(baseline + glyph->y * s);
        // Glifos seguidos no mesmo tamanho e na mesma linha de base vão juntos.
        u32 end = g + 1;
        while (!clip && end < math->glyph_count &&
               math->glyphs[end].clip_from == math->glyphs[end].clip_to &&
               math->glyphs[end].size == glyph->size &&
               app_doc_round(baseline + math->glyphs[end].y * s) == base) {
            end++;
        }
        App_DocGlyph *glyphs = PUSH_ARRAY_NO_ZERO(b->arena, App_DocGlyph, end - g);
        for (u32 i = g; i < end; i++) {
            glyphs[i - g] = (App_DocGlyph) {math->glyphs[i].glyph, x + math->glyphs[i].x * s};
        }
        App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_GLYPHS);
        f32 size_px = glyph->size * s;
        op->flags = scrolls;
        op->rect = (Rect) {x, base - size_px * 3.0f, x + atom->width, base + size_px * 3.0f};
        op->color = color;
        op->text.face = face;
        op->text.size = size_px;
        op->text.baseline = base;
        op->text.glyphs = glyphs;
        op->text.count = end - g;
        if (clip) {
            // O corte arredondado para o pixel (o mesmo nas duas peças vizinhas): math.h.
            f32 origin = glyph->clip_vertical ? baseline : x;
            f32 from = app_doc_round(origin + glyph->clip_from * s);
            f32 to = app_doc_round(origin + glyph->clip_to * s);
            op->flags |= APP_DOC_OP_CLIP;
            op->text.clip = glyph->clip_vertical ? (Rect) {-1e7f, from, 1e7f, to}
                                                 : (Rect) {from, -1e7f, to, 1e7f};
        }
        g = end;
    }
    for (u32 r = 0; r < math->rect_count; r++) {
        const Math_Rect *rect = &math->rects[r];
        f32 x0 = x + rect->x * s;
        f32 y0 = baseline + rect->y * s;
        App_DocOp *op = app_doc_box(
            b, ops, (Rect) {x0, y0, x0 + rect->width * s, y0 + rect->height * s}, color, 0.0f);
        op->flags = scrolls;
    }
}

// Marca as operações de `first` em diante para aparecerem só com o recolhível `fold` aberto
// (APP_DOC_OP_IF_OPEN) ou só com ele fechado (APP_DOC_OP_IF_CLOSED).
static void app_doc_ops_when(App_DocOps *ops, u32 first, u32 fold, u32 flag)
{
    for (u32 k = first; k < ops->count; k++) {
        ops->items[k].flags |= flag;
        ops->items[k].ref = fold;
    }
}

// Uma lacuna ({{resposta::dica}}) com a origem em (x, baseline): a caixa sálvia na largura do
// átomo, fechada com a dica (ou vazia) e aberta com a resposta; o clique (ou Enter) troca. É um
// recolhível sem caixa: as operações dos dois estados ficam na folha, e a sessão lembra.
static void app_doc_cloze(App_DocBuild *b, App_DocOps *ops, App_DocBox *leaf,
                          const App_DocAtom *atom, f32 x, f32 baseline, f32 size, u32 scrolls)
{
    const App_Theme *theme = b->theme;
    const Md_Node *node = atom->cloze;
    u32 fold = app_doc_fold(b, APP_DOC_FOLD_CLOZE, node->begin, false, true);
    b->layout->folds[fold].name = node->text;
    b->layout->folds[fold].hint = node->cloze.hint;
    b->layout->folds[fold].text_begin = atom->text_begin;
    b->layout->folds[fold].text_end = atom->text_end;
    App_DocBox *sel_leaf = b->sel_leaf; // a cópia leva a resposta pelo átomo, não pelos rótulos
    b->sel_leaf = nullptr;
    Rect chip = {app_doc_round(x), app_doc_round(baseline - size * 0.86f),
                 app_doc_round(x + atom->width), app_doc_round(baseline + size * 0.32f)};
    f32 center = (chip.x0 + chip.x1) * 0.5f;
    u32 start = ops->count;
    app_doc_box(b, ops, chip, color_with_alpha(theme->info, theme->dark ? 0.20f : 0.16f), 4.0f);
    app_doc_label(b, ops, node->cloze.hint, atom->hint_face, atom->text_size, theme->text_muted,
                  center, baseline, MD_ALIGN_CENTER, 0);
    app_doc_ops_when(ops, start, fold, APP_DOC_OP_IF_CLOSED);
    u32 open = ops->count;
    app_doc_box(b, ops, chip, color_with_alpha(theme->info, theme->dark ? 0.10f : 0.09f), 4.0f);
    app_doc_label(b, ops, node->text, atom->face, atom->text_size, theme->text, center, baseline,
                  MD_ALIGN_CENTER, 0);
    app_doc_ops_when(ops, open, fold, APP_DOC_OP_IF_OPEN);
    for (u32 k = start; k < ops->count; k++) {
        ops->items[k].flags |= scrolls;
    }
    b->sel_leaf = sel_leaf;
    App_DocTarget *target = app_doc_target(b, APP_DOC_TARGET_FOLD, fold, leaf, chip);
    target->veil = true;
    target->radius = app_doc_px(b, 4.0f);
    target->scrolls = scrolls != 0;
}

// Compõe as peças em linhas de até `width` px a partir de (x, y) na folha `leaf` (as operações
// vão para `ops`; nulo: só mede). Devolve as medidas.
static App_DocInline app_doc_inline(App_DocBuild *b, App_DocOps *ops, App_DocBox *leaf,
                                    const App_DocPieces *pieces, const App_DocStyle *style, f32 x,
                                    f32 y, f32 width, u32 scrolls)
{
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocInline result = {0};
    App_DocShaped shaped = app_doc_shape(b, scratch.arena, pieces, style,
                                         isfinite(width) ? width : app_doc_px(b, 640.0f));
    u32 line_count = 0;
    App_DocLine *lines = app_doc_break(scratch.arena, &shaped, width, &line_count);
    f32 size = app_doc_px(b, style->size);
    f32 line_px = app_doc_px(b, style->line);
    f32 pad = app_doc_px(b, APP_DOC_ATOM_PAD);
    // O maior trecho sem oportunidade de quebra (a largura mínima de uma célula de tabela).
    f32 run = 0.0f;
    for (u32 i = 0; i < shaped.count; i++) {
        const App_DocItem *item = &shaped.items[i];
        if (item->kind == APP_DOC_ITEM_BREAK ||
            (item->kind == APP_DOC_ITEM_SPACE && item->can_break)) {
            run = 0.0f;
            continue;
        }
        run += item->advance;
        result.min_width = MAX(result.min_width, run);
        if (item->can_break) {
            run = 0.0f;
        }
    }
    f32 top = y;
    bool recorded = false; // a corrida já abriu a primeira linha selecionável
    for (u32 l = 0; l < line_count; l++) {
        App_DocLine *line = &lines[l];
        f32 ascent = line_px * style->base;
        f32 descent = line_px - ascent;
        for (u32 i = line->begin; i < line->end; i++) {
            const App_DocItem *item = &shaped.items[i];
            if (item->kind == APP_DOC_ITEM_ATOM) {
                const App_DocAtom *atom = &shaped.atoms[item->atom];
                ascent = MAX(ascent, atom->ascent + (atom->image != 0 ? 0.0f : pad));
                descent = MAX(descent, atom->descent + (atom->image != 0 ? 0.0f : pad));
            }
        }
        ascent = app_doc_round(ascent);
        descent = app_doc_round(descent);
        line->ascent = ascent;
        line->descent = descent;
        f32 baseline = top + ascent;
        if (l == 0) {
            result.first_baseline = ascent;
        }
        result.width = MAX(result.width, line->width);
        if (ops != nullptr && line->end > line->begin) {
            f32 free = width - line->width;
            f32 left = x;
            if (isfinite(width) && free > 0.0f) {
                left += style->align == MD_ALIGN_CENTER
                            ? free * 0.5f
                            : (style->align == MD_ALIGN_RIGHT ? free : 0.0f);
            }
            u32 n = line->end - line->begin;
            f32 *xs = PUSH_ARRAY_NO_ZERO(scratch.arena, f32, n);
            // Justificada: o que sobra vai para os espaços; a última linha e as que terminam
            // numa quebra forçada ficam como estão (e a de folga acima de um em por espaço, uma
            // palavra enorme que desceu, à esquerda, para não abrir buracos).
            f32 stretch = 0.0f;
            if (style->justify && isfinite(width) && free > 0.0f &&
                (style->align == MD_ALIGN_LEFT || style->align == MD_ALIGN_NONE) &&
                l + 1u < line_count) {
                bool forced = false;
                for (u32 k = line->end; k < lines[l + 1u].begin; k++) {
                    forced = forced || shaped.items[k].kind == APP_DOC_ITEM_BREAK;
                }
                u32 gaps = 0;
                for (u32 k = line->begin; k < line->end; k++) {
                    gaps += shaped.items[k].kind == APP_DOC_ITEM_SPACE ? 1u : 0u;
                }
                if (!forced && gaps > 0 && free / (f32) gaps <= size) {
                    stretch = free / (f32) gaps;
                }
            }
            f32 pen = left;
            for (u32 i = 0; i < n; i++) {
                xs[i] = pen;
                const App_DocItem *placed = &shaped.items[line->begin + i];
                pen += placed->advance + (placed->kind == APP_DOC_ITEM_SPACE ? stretch : 0.0f);
            }
            f32 bottom = top + ascent + descent;
            // O texto da linha para a seleção; os espaços de depois dela (a quebra automática) e
            // a quebra forçada entram sem largura: o fluxo não depende de onde a linha quebrou.
            App_DocSelLine *sel = app_doc_sel_line(b, leaf, top, bottom, scrolls != 0, !recorded);
            recorded = true;
            for (u32 i = line->begin; i < line->end; i++) {
                const App_DocItem *item = &shaped.items[i];
                f32 x0 = xs[i - line->begin];
                if (item->source.len > 0) {
                    app_doc_sel_atom(b, sel, x0, x0 + item->advance, item->source.data,
                                     (u32) item->source.len);
                } else if (item->kind == APP_DOC_ITEM_GLYPH || item->kind == APP_DOC_ITEM_SPACE) {
                    app_doc_sel_codepoint(b, sel, x0, x0 + item->advance, item->cp);
                } else if (item->kind == APP_DOC_ITEM_ATOM) {
                    App_DocAtom *atom = &shaped.atoms[item->atom];
                    atom->text_begin = b->layout->text_len;
                    app_doc_sel_atom(b, sel, x0, x0 + item->advance, atom->source.data,
                                     (u32) atom->source.len);
                    atom->text_end = b->layout->text_len;
                }
            }
            u32 gap_end = l + 1 < line_count ? lines[l + 1].begin : shaped.count;
            for (u32 i = line->end; i < gap_end; i++) {
                f32 end_x = left + line->width;
                if (shaped.items[i].kind == APP_DOC_ITEM_SPACE) {
                    app_doc_sel_codepoint(b, sel, end_x, end_x, ' ');
                } else if (shaped.items[i].kind == APP_DOC_ITEM_BREAK) {
                    app_doc_sel_codepoint(b, sel, end_x, end_x, '\n');
                }
            }
            // Fundos, glifos, traços: nesta ordem.
            static const u32 backs[] = {APP_DOC_MARK, APP_DOC_CODE, APP_DOC_KBD, APP_DOC_TAG};
            for (u32 d = 0; d < ARRAY_COUNT(backs); d++) {
                app_doc_decorate(b, ops, leaf, &shaped, line, xs, backs[d], baseline, top, bottom,
                                 size, scrolls);
            }
            for (u32 i = line->begin; i < line->end;) {
                const App_DocItem *item = &shaped.items[i];
                if (item->kind == APP_DOC_ITEM_ATOM) {
                    const App_DocAtom *atom = &shaped.atoms[item->atom];
                    f32 ax = xs[i - line->begin];
                    if (atom->image != 0) {
                        App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_IMAGE);
                        op->flags = scrolls;
                        op->rect = (Rect) {app_doc_round(ax), baseline - atom->ascent,
                                           app_doc_round(ax) + atom->width, baseline};
                        op->image.index = atom->image - 1;
                        op->image.radius = app_doc_px(b, 3.0f);
                    } else if (atom->cloze != nullptr) {
                        app_doc_cloze(b, ops, leaf, atom, ax, baseline, size, scrolls);
                    } else {
                        app_doc_math_ops(b, ops, atom, ax, baseline, item->color, scrolls);
                    }
                    i++;
                    continue;
                }
                if (item->kind != APP_DOC_ITEM_GLYPH) {
                    i++;
                    continue;
                }
                // Uma operação por trecho com a mesma face, tamanho, deslocamento e cor (os
                // espaços no meio não quebram o trecho).
                u32 j = i;
                u32 glyph_count = 0;
                u32 last = i;
                while (j < line->end) {
                    const App_DocItem *other = &shaped.items[j];
                    if (other->kind == APP_DOC_ITEM_GLYPH) {
                        if (other->face != item->face || other->size != item->size ||
                            other->shift != item->shift || other->color != item->color) {
                            break;
                        }
                        glyph_count++;
                        last = j;
                    } else if (other->kind != APP_DOC_ITEM_SPACE) {
                        break;
                    }
                    j++;
                }
                App_DocGlyph *glyphs = PUSH_ARRAY_NO_ZERO(b->arena, App_DocGlyph, glyph_count);
                u32 g = 0;
                for (u32 k = i; k <= last; k++) {
                    if (shaped.items[k].kind == APP_DOC_ITEM_GLYPH) {
                        glyphs[g++] = (App_DocGlyph) {shaped.items[k].glyph, xs[k - line->begin]};
                    }
                }
                App_DocOp *op = app_doc_op(b->arena, ops, APP_DOC_OP_GLYPHS);
                op->flags = scrolls;
                op->rect =
                    (Rect) {xs[i - line->begin], top - size,
                            xs[last - line->begin] + shaped.items[last].advance, bottom + size};
                op->color = item->color;
                op->text.face = item->face;
                op->text.size = item->size;
                op->text.baseline = baseline + item->shift;
                op->text.glyphs = glyphs;
                op->text.count = glyph_count;
                i = last + 1;
            }
            static const u32 fronts[] = {APP_DOC_LINKED, APP_DOC_UNDER, APP_DOC_STRIKE,
                                         APP_DOC_NOTE};
            for (u32 d = 0; d < ARRAY_COUNT(fronts); d++) {
                app_doc_decorate(b, ops, leaf, &shaped, line, xs, fronts[d], baseline, top, bottom,
                                 size, scrolls);
            }
        }
        top += ascent + descent;
    }
    result.height = top - y;
    result.line_count = line_count;
    scratch_end(scratch);
    return result;
}

// Peças de um texto simples (legendas, rótulos que quebram linha).
static App_DocPieces app_doc_text_pieces(Arena *arena, Str8 text, u32 flags)
{
    App_DocPieces pieces = {0};
    app_doc_piece(arena, &pieces, APP_DOC_PIECE_TEXT, text, flags, 0);
    return pieces;
}
