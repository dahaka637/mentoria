// app_tinta.h — as marcações do dono nas questões (app_tinta.c, app_tinta_painel.c): o marca-texto,
// o lápis e a borracha nas baterias (o resolver de Questões) e nos simulados (a prova e o
// resultado). docs/design-visual.md, "Marcações".
//
// Cada traço é uma lista de pontos, e cada ponto fica preso ao conteúdo em que foi feito: à letra
// mais perto do texto-base, do enunciado ou da alternativa (o byte dela no texto, que não depende
// da largura), com o deslocamento até ela; fora dos textos, ao texto mais perto, e sem texto por
// perto, ao canto da questão. Assim o traço
// continua sobre as mesmas palavras depois de responder (o veredito e o porquê entram no meio), na
// revisão do simulado entregue e com o texto quebrado de outro jeito (o menu recolhido, a escala):
// cada pedaço acompanha a palavra dele, e o traço se parte onde o texto mudou de linha.
//
// As telas registram, a cada quadro, os lugares que prendem traços (app_ink_doc, app_ink_lines,
// app_ink_block) e o escopo dos traços (app_ink_scope); a camada (app_ink_layer) os desenha por
// cima do conteúdo, e a entrada (app_ink_mouse, app_ink_key) os cria e apaga sobre o que o último
// quadro desenhou: o arrasto desenha, e o toque sem arrasto continua sendo o clique da UI. Os
// traços ficam no banco (tinta_traco, db_tinta.h), um a um, gravados ao soltar o botão. Os da mesma
// ferramenta e cor que se tocam são um item só para quem vê: pintados numa camada (a tinta não
// dobra) e apagados juntos pela borracha.

#ifndef APP_TINTA_H
#define APP_TINTA_H

typedef enum : u8 {
    APP_INK_NONE,   // o mouse de sempre
    APP_INK_MARKER, // o marca-texto
    APP_INK_PENCIL, // o lápis
    APP_INK_ERASER, // a borracha
} App_InkTool;

// O que prende um ponto ao conteúdo (o byte "tipo" do formato gravado).
typedef enum : u8 {
    APP_INK_AT_BLOCK,     // a questão: o canto do bloco dela (dp)
    APP_INK_AT_TEXT,      // o texto-base (a chave dele): a letra mais perto
    APP_INK_AT_STATEMENT, // o enunciado (a chave da questão): a letra mais perto
    APP_INK_AT_OPTION,    // uma alternativa ("<questão>#<índice>"): a palavra mais perto
    APP_INK_AT_COUNT,
} App_InkAt;

typedef struct App_InkAnchor {
    App_InkAt kind;
    Str8 key;
} App_InkAnchor;

// Um ponto gravado: a âncora (o índice na lista do traço), o byte da letra (ou da palavra) no texto
// dela (0 no bloco) e o deslocamento até o canto de cima e da esquerda dela, em 1/8 dp.
typedef struct App_InkPoint {
    u8 anchor;
    u32 offset;
    i16 dx, dy;
} App_InkPoint;

// Um traço na memória: o do banco, ou o que está sendo feito.
typedef struct App_InkStroke {
    i64 id;
    Str8 question;
    bool marker; // o marca-texto; senão, o lápis
    u32 color;   // 0xRRGGBB
    f32 size;    // dp: a espessura do lápis, a altura do marca-texto (o diâmetro da ponta redonda)
    App_InkAnchor *anchors;
    u32 anchor_count;
    App_InkPoint *points;
    u32 point_count;
    bool erased; // apagado (fica na memória para o desfazer)
    // A máscara rasterizada (em App_Ink.mask_arena; a do traço em curso, em live_mask_arena) e a
    // forma de que ela saiu: os pontos relativos ao primeiro (px), as quebras e a escala. Refeita
    // só quando a forma muda (APP_INK_SHAPE_EPS); a rolagem, que desloca tudo em pixels inteiros,
    // só a muda de lugar.
    u8 *mask;
    u64 mask_id;
    i32 mask_x, mask_y; // px: o canto da máscara com o primeiro ponto em mask_ref
    i32 mask_w, mask_h;
    V2 mask_ref;
    V2 *mask_shape; // mask_count pontos, relativos ao primeiro
    u8 *mask_breaks;
    u32 mask_count;
    f32 mask_scale;
    // Do último quadro desenhado: os pontos na tela (px), com as quebras, e o retângulo deles (a
    // borracha acerta o que o dono vê). Na arena do quadro do registro (App_InkFrame).
    V2 *shown;
    u8 *shown_break; // 1: o ponto começa um pedaço novo
    u32 shown_count;
    Rect shown_box;
} App_InkStroke;

// Um lugar que prende traços, construído no quadro: a geometria em dp a partir do canto do nó `id`
// (as linhas e, nelas, as letras ou as palavras, com o byte do começo no texto).
typedef struct App_InkAtom {
    f32 x0, x1;
    u32 begin;
    u32 line;
} App_InkAtom;

typedef struct App_InkLine {
    f32 y0, y1;
} App_InkLine;

typedef struct App_InkSpot {
    App_InkAt kind;
    Str8 key;
    Str8 question;   // a questão do lugar (o traço novo que começa nele é dela)
    UI_Id id;        // o nó cujo canto é a origem (o documento, a caixa das linhas, o bloco)
    const void *doc; // App_Doc do texto-base e do enunciado (lido na pintura)
    App_InkLine *lines;
    u32 line_count;
    App_InkAtom *atoms;
    u32 atom_count;
    Rect rect; // px: da pintura deste quadro
} App_InkSpot;

// A camada de um conjunto de traços feitos (os da mesma ferramenta e cor que se tocam): o máximo
// das máscaras deles, misturado uma vez (a tinta não dobra onde eles se sobrepõem). A chave diz os
// membros (os ids das máscaras e as posições relativas); o canto (dx, dy) é relativo ao da máscara
// do primeiro, então a rolagem só a desloca. Em App_Ink.mask_arena.
typedef struct App_InkLayer {
    u64 key;
    u8 *coverage;
    i32 w, h;
    i32 dx, dy;
    u64 id;
} App_InkLayer;

typedef struct App_InkFrame {
    Arena *arena;
    App_InkSpot *spots;
    u32 count, capacity;
    u32 *index; // os lugares por tipo e chave (endereçamento aberto; 0 vazio, i + 1 o lugar i)
    u32 index_mask;
    Rect canvas;  // px: a área que desenha (a vista rolável sem o rodapé), da pintura
    f32 bar;      // px: a faixa da barra de rolagem na borda direita dela (0 sem barra)
    f32 scale;    // px por dp na pintura
    bool painted; // a pintura aconteceu (a entrada só usa um quadro desenhado)
} App_InkFrame;

// Uma ação desfazível: o traço feito, os apagados (borracha, "Limpar tudo").
typedef enum : u8 {
    APP_INK_DID_ADD,
    APP_INK_DID_ERASE,
} App_InkDid;

typedef struct App_InkAction {
    App_InkDid did;
    i64 *ids;
    u32 count;
} App_InkAction;

#define APP_INK_UNDO_MAX 200u

typedef struct App_InkPrefs {
    u32 pencil_color; // 0xRRGGBB
    f32 pencil_size;  // dp
    u32 marker_color;
    f32 marker_size;
    f32 eraser_size;
} App_InkPrefs;

typedef struct App_Ink {
    App_InkTool tool;
    App_InkPrefs prefs;
    // O escopo dos traços carregados ("bateria:<chave>"...), em `arena` com os traços.
    Arena *arena;
    Str8 scope;
    bool loaded;
    Str8 load_error;
    App_InkStroke *strokes;
    u32 count, capacity;
    // O registro do quadro em construção e o do anterior (o que o dono viu: a entrada usa este).
    App_InkFrame frames[2];
    u32 current;     // índice do registro em construção
    bool active;     // a tela deste quadro mostra questões que aceitam marcações
    bool was_active; // e a do anterior
    // O botão apertado sobre a folha, antes de andar 5 px: se soltar antes, é um clique (vai para a
    // UI, com o aperto guardado); se andar, vira traço (ou borrachada) a partir dele.
    bool pending;
    InputEvent pending_down;
    // O traço em curso (o botão apertado) ou a borracha arrastando.
    bool drawing;
    bool erasing;
    bool right_button; // a borracha do botão direito (com o lápis ou o marca-texto)
    App_InkStroke live;
    // O traço em curso é rasterizado aos pedaços (app_ink_live_prepare): a suavização dos últimos
    // pontos ainda muda com o ponto seguinte, então só os pontos suavizados prontos
    // (live_smooth_done) passam pelo guloso da simplificação, que guarda o último vértice
    // (live_from), e os trechos fechados entram, pelo máximo, na máscara dos prontos (live.mask, em
    // live_mask_arena, que cresce com folga; live.mask_count pontos conferidos nela). A ponta, do
    // último vértice ao fim, vai direto na camada do quadro. Um traço partido (raro: o texto mudou
    // de linha no meio do traço) volta a ser rasterizado inteiro (live_full).
    u32 live_smooth_done;
    u32 live_from;
    u32 live_shape_capacity;
    // A entrada (app_ink_live_point): os pontos que não mudam mais (os primeiros live_settled), os
    // dois últimos nós deles (os índices; UINT32_MAX nenhum) e o último cru, se o trecho até o
    // último nó do mouse está provisório no fim da lista e se ela é a reta do Shift.
    u32 live_settled;
    u32 live_key[2];
    App_InkPoint live_raw; // o último nó assentado como o mouse o deu (antes de suavizar)
    bool live_pending;
    bool live_straight;
    bool live_full;
    Arena *live_arena;
    u32 live_capacity_points;
    u32 live_capacity_anchors;
    V2 live_start;   // px: o primeiro ponto (o Shift faz a reta a partir dele)
    V2 live_last;    // px: o último ponto que entrou
    u32 mods;        // os modificadores do quadro (o Shift do traço reto)
    i64 *erased_now; // os apagados nesta arrastada (em live_arena)
    u32 erased_now_count, erased_now_capacity;
    // O desfazer e o refazer (em undo_arena; o escopo novo os zera).
    Arena *undo_arena;
    App_InkAction undo[APP_INK_UNDO_MAX];
    u32 undo_count;
    App_InkAction redo[APP_INK_UNDO_MAX];
    u32 redo_count;
    // As máscaras dos traços feitos e as camadas dos conjuntos, até mask_budget bytes (passou,
    // todas saem no começo da pintura seguinte, e as à vista são refeitas), e a do traço em curso,
    // à parte (não deixa lixo nas outras).
    Arena *mask_arena;
    App_InkLayer *layers;
    u32 layer_count, layer_capacity;
    u64 mask_bytes;
    u64 mask_budget;
    u64 mask_serial;
    Arena *live_mask_arena;
    i64 last_id;
    // O painel dos ajustes e o seletor de cor aberto nele (0 nenhum, 1 lápis, 2 marca-texto).
    bool panel_open;
    u8 picker;
    f32 picker_h, picker_s, picker_v; // o HSV em edição (h em [0, 1))
    u8 dragging;                      // o controle arrastado no painel (0 nenhum)
    Bitmap picker_square;             // o quadrado S×V da cor em edição (em `arena`)
    f32 picker_square_hue;
    i32 picker_square_px;
    Bitmap picker_hue; // a faixa das cores
    i32 picker_hue_px;
    Arena *picker_arena;  // as duas imagens (refeitas quando o matiz ou o tamanho mudam)
    UI_Id gear_id;        // o botão dos ajustes do último quadro (o painel abre sobre ele)
    UI_Id toolbar_ids[4]; // os botões das ferramentas do último quadro (testes)
    // O cursor da ferramenta (a plataforma o põe no lugar da seta), em cursor_arena.
    Arena *cursor_arena;
    Bitmap cursor;
    i32 cursor_hot_x, cursor_hot_y;
    u64 cursor_key;
} App_Ink;

#endif // APP_TINTA_H
