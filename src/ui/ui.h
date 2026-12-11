// ui.h — interface imediata com layout automático e movimento.
//
// A cada quadro o app descreve a árvore inteira de nós:
//
//     ui_begin(ui, &params);
//     UI_NODE(ui, ui_id(ui, S8("menu")), 0, &(UI_Style) {.width = ui_fixed(232)}) {
//         UI_Id hoje = ui_id(ui, S8("hoje"));
//         UI_Signal s = ui_signal(ui, hoje);
//         UI_NODE(ui, hoje, UI_NODE_CLICKABLE, &estilo_item) { ui_text(ui, S8("Hoje"), &texto); }
//         if (s.clicked) { ... }
//     }
//     ui_end(ui, render_frame, &result);
//
// Não existe árvore guardada entre quadros: só um cache por id com o que precisa persistir
// (retângulo do quadro anterior, rolagem, foco, valores animados). A interação (hover, clique,
// foco, rolagem) é resolvida em ui_begin com os retângulos do quadro anterior; o layout do
// quadro atual é calculado em ui_end, que também emite os comandos de desenho.
//
// Unidades: estilos usam dp (pixels independentes de densidade); ui_begin recebe a escala
// (pixels por dp). Retângulos calculados, posições de entrada e rolagem estão em pixels. Todo
// retângulo final é alinhado a pixels inteiros (bordas nítidas em qualquer escala). Tempos em
// microssegundos (relógio) e milissegundos (durações).
//
// ---- Layout ------------------------------------------------------------------------
//
// Cada nó tem largura e altura (UI_Size), padding, gap e a direção em que os filhos se
// enfileiram (eixo principal). O cálculo segue a ordem:
//
//  1. Larguras de conteúdo, de baixo para cima. Texto: largura natural (uma linha) e mínima
//     (palavra mais longa, se quebra linhas; largura de "…" com reticências; senão a
//     natural). Contêiner FIT em linha: soma dos filhos + gaps + padding; em coluna: maior
//     filho + padding. FIXED: o valor. GROW e PERCENT contribuem com o próprio mínimo. REVEAL:
//     a fração dada do tamanho FIT, medido no próprio quadro. Contêiner com UI_NODE_CLIP (ou
//     SCROLL_Y) pode ficar menor que o conteúdo: o mínimo dele é o min do estilo. Nós
//     flutuantes e absolutos ficam fora das contas do pai.
//  2. Larguras finais, de cima para baixo. A raiz é uma linha (UI_DIRECTION_ROW) do
//     tamanho da janela, sem padding.
//     - Eixo principal: FIXED, FIT e REVEAL ficam com o próprio tamanho, PERCENT com a fração
//       do espaço interno do pai. O que sobra vai para os GROW, proporcional ao peso
//       (respeitando min/max e redistribuindo o excedente). Se faltar espaço, os filhos FIT,
//       REVEAL e GROW encolhem até o mínimo (os maiores primeiro); FIXED nunca encolhe.
//     - Eixo cruzado: GROW estica até o espaço interno do pai; FIT e REVEAL usam o próprio
//       tamanho limitado ao espaço interno (texto quebra linhas para caber); FIXED e PERCENT
//       como no eixo principal.
//  3. Quebra de linhas dos textos com as larguras finais → alturas dos textos.
//  4. Alturas: mesmos passos 1 e 2 no eixo vertical. Nós com UI_NODE_SCROLL_Y não encolhem
//     os filhos na vertical: o excesso vira conteúdo rolável. Um REVEAL abaixo de 1 arruma os
//     filhos no tamanho natural (o que terá inteiro): eles não encolhem nem mudam de lugar
//     enquanto o nó abre ou fecha, só aparecem pelo recorte.
//  5. Posições, de cima para baixo: alinhamento (align_x/align_y), gap, deslocamento da
//     rolagem, deslocamento do estilo (translate), arredondamento para pixels e recortes
//     acumulados (UI_NODE_CLIP/SCROLL_Y, REVEAL abaixo de 1). Filhos maiores que o espaço
//     interno ficam alinhados ao início. Flutuantes e absolutos: float_align + float_offset no
//     espaço interno do pai.
//
// ---- Interação ---------------------------------------------------------------------
//
// - Hover: o nó clicável mais acima (último desenhado) sob o mouse, respeitando recortes e
//   deslocamentos. Nós flutuantes (menos os UI_NODE_PASSTHROUGH), clicáveis desabilitados e a
//   barra de rolagem cobrem o que está embaixo; enquanto o polegar da barra é arrastado, nenhum
//   nó tem hover. A opacidade (fade) não muda a interação: um nó invisível continua clicável.
// - Clique: botão esquerdo pressionado e solto sobre o mesmo nó. Pressionar e soltar no mesmo
//   quadro também conta. Os eventos são processados em ordem. Os outros botões (inclusive os
//   laterais, MOUSE_BUTTON_BACK e FORWARD) ficam para o app.
// - Foco: Tab e Shift+Tab percorrem os nós UI_NODE_FOCUSABLE na ordem de construção do quadro
//   anterior; Enter ou Espaço com foco equivalem a um clique; Esc tira o foco. Clicar num nó
//   focável dá foco a ele sem mostrar o anel (clicar fora de um focável tira o foco). O foco
//   vindo do teclado (Tab, ou ui_focus_set com visible) mostra o anel, que entra por opacidade
//   em UI_DURATION_FAST sem deslizar entre controles, e traz o nó para a área visível de cada
//   contêiner rolável em volta dele (UI_DURATION_MEDIUM). Foco itinerante numa lista (uma só
//   parada de Tab; as setas andam): só o item corrente é UI_NODE_FOCUSABLE, e o app move o foco
//   com ui_focus_set.
// - Teclado e precedência: a UI só usa Tab, Shift+Tab, Enter, Espaço, Esc, PgUp, PgDn, Home e
//   End, e só sem Ctrl, Alt ou Super (com eles, a tecla é atalho do app). As setas ficam para o
//   app. As teclas que a UI não usa (setas, letras, as com Ctrl) ficam guardadas no quadro para o
//   nó que tinha o foco: um widget as pega na construção com ui_key_take (o segmentado com ←/→,
//   a lista de um combobox com ↑/↓). UI_NODE_HOME_END também entrega Home/End ao widget. Num campo
//   de texto com foco, todas as teclas menos Tab e Esc são do campo (Enter, Espaço, Home, End,
//   Ctrl+A/C/X/Z inclusive). Esc fecha o popover aberto; senão, com um modal aberto, é sinalizado
//   ao modal (UI_ModalSignal.escape) e o foco fica; senão, tira o foco. O app decide antes da UI:
//   quem dá outra função a uma dessas teclas tira o evento da entrada que passa a ui_begin, e a UI
//   nunca o vê. Precedência do Esc: na matéria aberta, Esc é sempre "voltar" — o app consome a
//   tecla antes de ui_begin (e, se o foco estava visível, leva-o com ui_focus_set ao cartão da
//   matéria, ou à linha do Cronograma que a abriu); no Cronograma, fora do dia de hoje, Esc volta a
//   hoje (o app consome); nas demais telas e em hoje, Esc chega à UI e tira o foco. Do mesmo jeito,
//   uma lista em que Home e End vão ao primeiro e ao último item consome essas teclas (a árvore da
//   matéria, a faixa de dias e o plano do Cronograma, que também consome PgUp e PgDn na faixa).
//   Teclas sem modificador que o app usa como atalho numa tela (F e +/− no plano do Cronograma)
//   também não chegam à UI.
// - Roda do mouse: rola o contêiner UI_NODE_SCROLL_Y mais interno sob o mouse que ainda tem
//   para onde rolar, UI_WHEEL_STEP_DP por linha. Linhas inteiras (roda com passos) animam até o
//   alvo em UI_DURATION_SHORT, recalculadas a partir da posição atual a cada passo (o alvo
//   acumula); frações de linha (touchpad, roda de alta resolução) rolam na hora.
// - Teclas de rolagem: PgUp e PgDn (7/8 da altura visível), Home e End (início e fim) rolam,
//   em UI_DURATION_MEDIUM, o contêiner que contém o nó com foco ou, sem foco, o maior rolável
//   que tem excesso.
// - Barra de rolagem: polegar de 5 dp a 4 dp da borda direita do contêiner, sem trilho,
//   sempre visível quando há excesso, na cor UI_FrameParams.scrollbar; ativo (rolando, sendo
//   arrastado ou com o mouse a até 12 dp da borda direita) passa a scrollbar_active em
//   UI_DURATION_FAST e volta ao repouso, em UI_DURATION_SHORT, 800 ms depois da última
//   atividade. Arrastar o polegar rola na hora; clicar acima ou abaixo dele rola uma página.
// - Se o layout novo puser outro nó sob o mouse parado, ui_end pede outro quadro
//   (UI_FrameResult.animating) para o hover não ficar defasado. Um clique (ou Enter/Espaço
//   num nó com foco) também pede: o clique é tratado durante a construção, depois que parte do
//   quadro já foi declarada, e o estado novo só aparece inteiro no quadro seguinte.
//
// ---- Movimento ---------------------------------------------------------------------
//
// Relógio: UI_FrameParams.time_us, monotônico; o quadro inteiro usa esse instante (layout,
// desenho e todas as animações). Uma curva só por padrão, a saída cúbica 1 − (1 − t)³
// (f32_ease_out_cubic), que nunca passa do valor final; as durações do design são
// UI_DURATION_*. Tudo é calculado em f32 com polinômios: o mesmo quadro dá os mesmos pixels
// em qualquer compilador e sistema.
//
// - Valores animados (ui_anim_f32, ui_anim_f32_from, ui_anim_color): presos a um id e a uma
//   propriedade, guardados no cache da UI. Trocar o alvo no meio continua do valor atual, com
//   a duração cheia, sem salto. Servem a qualquer coisa que o app desenha: cores de hover, x de
//   uma seta, y de um indicador, largura de uma barra ou de um botão, opacidade de uma dica,
//   a escala de um ícone (UI_IconStyle.scale)... O quadro em que o alvo muda ainda mostra o
//   valor de partida; o movimento aparece a partir do seguinte.
// - Subárvore (no estilo do nó, sem mudar o layout): fade (opacidade, via r_push_alpha),
//   translate (deslocamento em pixels inteiros, que vale também para o hover e o clique) e o
//   tamanho ui_reveal(f) (revelação: a fração f do tamanho natural, com recorte; o acordeão de
//   um grupo que abre, empurrando os irmãos de baixo, com os filhos parados no lugar). A
//   entrada nunca espera: cliques e teclas valem desde o primeiro quadro, sobre o que está
//   desenhado.
// - Fora do fluxo: UI_NODE_ABSOLUTE para o que desliza por trás do conteúdo (o indicador do
//   item selecionado anima o float_offset), UI_NODE_FLOATING (+ PASSTHROUGH) para o que passa
//   por cima (dicas).
// - Da própria UI: rolagem pela roda e pelas teclas, polegar da barra, anel de foco e a
//   rolagem que traz o foco para a tela. Uma rolagem pedida com ui_scroll_to na mesma duração
//   de um ui_reveal acompanha o grupo que abre.
// - Reduzir movimento (UI_FrameParams.reduce_motion): todas as durações viram 0 (inclusive as
//   das animações em curso e a rolagem suave); as esperas (UI_Motion.delay_ms, os 800 ms do
//   polegar) continuam, porque não são movimento.
//
// Ritmo de quadros: UI_FrameResult.animating pede o próximo quadro na próxima sincronização
// vertical (há animação em curso, o hover ficou defasado ou houve um clique); sem isso, wake_at_us
// é o instante mais próximo em que algo muda sozinho (fim da espera de uma animação, polegar
// voltando ao repouso), e sem nenhum dos dois a interface está parada: só um evento muda a tela.

#ifndef UI_H
#define UI_H

#include "base/base.h"
#include "font/font.h"
#include "render/render.h"

typedef u64 UI_Id; // 0 = nó anônimo: não interage e não guarda estado

typedef enum : u8 {
    UI_SIZE_FIT,     // tamanho do conteúdo (filhos ou texto) + padding
    UI_SIZE_FIXED,   // value em dp
    UI_SIZE_GROW,    // espaço que sobra no pai, proporcional a value (peso > 0)
    UI_SIZE_PERCENT, // value em [0, 1] do espaço interno do pai
    // value em [0, 1] do tamanho FIT (com min e max): revelação animada (acordeão). Abaixo de
    // 1, o nó recorta os filhos (desenho e mouse), que ficam no lugar e vão aparecendo.
    UI_SIZE_REVEAL,
} UI_SizeKind;

typedef struct UI_Size {
    UI_SizeKind kind;
    f32 value;
    f32 min; // dp; aplicado a FIT, GROW, PERCENT e REVEAL
    f32 max; // dp; 0 = sem limite
} UI_Size;

static inline UI_Size ui_fit(void) { return (UI_Size) {.kind = UI_SIZE_FIT}; }
static inline UI_Size ui_fixed(f32 dp) { return (UI_Size) {.kind = UI_SIZE_FIXED, .value = dp}; }
static inline UI_Size ui_grow(f32 weight)
{
    return (UI_Size) {.kind = UI_SIZE_GROW, .value = weight};
}
static inline UI_Size ui_percent(f32 fraction)
{
    return (UI_Size) {.kind = UI_SIZE_PERCENT, .value = fraction};
}
// Fração revelada do tamanho natural: 0 = fechado, 1 = igual a ui_fit() (e sem recorte).
static inline UI_Size ui_reveal(f32 fraction)
{
    return (UI_Size) {.kind = UI_SIZE_REVEAL, .value = fraction};
}

typedef enum : u8 {
    UI_DIRECTION_ROW,    // filhos da esquerda para a direita
    UI_DIRECTION_COLUMN, // filhos de cima para baixo
} UI_Direction;

typedef enum : u8 {
    UI_ALIGN_START,
    UI_ALIGN_CENTER,
    UI_ALIGN_END,
} UI_Align;

typedef struct UI_Edges {
    f32 left, top, right, bottom; // dp
} UI_Edges;

static inline UI_Edges ui_edges_all(f32 dp) { return (UI_Edges) {dp, dp, dp, dp}; }
static inline UI_Edges ui_edges_xy(f32 x, f32 y) { return (UI_Edges) {x, y, x, y}; }

typedef struct UI_Corners {
    f32 top_left, top_right, bottom_right, bottom_left; // dp
} UI_Corners;

static inline UI_Corners ui_corners_all(f32 dp) { return (UI_Corners) {dp, dp, dp, dp}; }

typedef enum : u8 {
    UI_CURSOR_DEFAULT,
    UI_CURSOR_POINTER,
    UI_CURSOR_TEXT,
    UI_CURSOR_MOVE, // o app põe sobre o que arrasta (o cabeçalho do balão do assistente)
    // O app põe sobre as bordas que redimensionam (as do balão do assistente): ↔, ↕ e as diagonais.
    UI_CURSOR_RESIZE_EW,
    UI_CURSOR_RESIZE_NS,
    UI_CURSOR_RESIZE_NWSE,
    UI_CURSOR_RESIZE_NESW,
} UI_Cursor;

// Flags de nó (máscara de bits em u32; constantes sem sinal, como a máscara).
enum : u32 {
    UI_NODE_CLICKABLE = 1u << 0u, // recebe hover e clique; cursor de mão
    UI_NODE_FOCUSABLE = 1u << 1u, // entra na ordem do Tab; Enter/Espaço clicam
    UI_NODE_SCROLL_Y = 1u << 2u,  // rola na vertical (implica UI_NODE_CLIP)
    UI_NODE_CLIP = 1u << 3u,      // recorta os filhos; até R_MAX_CLIP_DEPTH aninhados
    UI_NODE_DISABLED = 1u << 4u,  // não interage (nem hover, nem clique, nem foco)
    // Fora do fluxo: não afeta o tamanho do pai nem a posição dos irmãos. Posicionado no
    // espaço interno do pai (sem a rolagem do pai) por float_align_x/float_align_y +
    // float_offset; desenhado e testado (hover/clique) acima de todos os nós não flutuantes,
    // cobrindo os de baixo; ignora os recortes dos ancestrais (só a janela recorta), mas herda
    // o fade e o translate deles. Base para painéis sobrepostos, menus e dicas.
    UI_NODE_FLOATING = 1u << 5u,
    // O nó não é alvo do mouse: não recebe hover nem clique e não cobre o que está embaixo
    // (com UI_NODE_FLOATING, uma dica que aparece sobre o conteúdo sem roubar o hover dele).
    // Os filhos seguem as próprias flags. Não combina com CLICKABLE, FOCUSABLE nem SCROLL_Y.
    UI_NODE_PASSTHROUGH = 1u << 6u,
    // Fora do fluxo como UI_NODE_FLOATING (mesmo posicionamento e tamanho), mas no lugar dele
    // na árvore: anda com a rolagem do pai, é recortado pelos ancestrais e é desenhado e
    // testado na ordem de construção (por baixo dos irmãos criados depois dele). Para enfeites
    // que deslizam por trás do conteúdo: o indicador do item selecionado do menu, a guia
    // vertical de uma árvore. Não combina com UI_NODE_FLOATING.
    UI_NODE_ABSOLUTE = 1u << 7u,
    // Home/End pertencem ao widget com foco (ui_key_take), em vez de rolarem a página.
    UI_NODE_HOME_END = 1u << 8u,
    // Com UI_NODE_CLICKABLE: o nó recebe o mouse (hover, para uma dica) com a seta, não com a mão.
    // Para o que só responde ao ponteiro e não é um botão: um gráfico, uma ilustração.
    UI_NODE_ARROW = 1u << 9u,
    // Com UI_NODE_CLICKABLE: o clique não muda o foco (a barra de um editor: o campo continua com
    // o cursor e a seleção enquanto um botão dela aplica o negrito).
    UI_NODE_KEEP_FOCUS = 1u << 10u,
};

// Anel de foco (navegação pelo teclado), desenhado pela UI por cima do nó focado, com 2 dp de
// espessura e a cor UI_FrameParams.focus_ring. Zerado (o padrão), fica por fora: afastado 2 dp
// do nó, com os cantos do nó mais 4 dp (o anel de 2 dp a 2 dp de distância dos controles e
// cartões). Com `inside`, fica dentro do nó: o retângulo do nó recuado por `inset` é a borda de
// fora do anel, com cantos `radius` (linhas e cabeçalhos de grupo).
typedef struct UI_FocusRing {
    bool inside;
    UI_Edges inset; // dp; só com inside
    f32 radius;     // dp; só com inside
} UI_FocusRing;

typedef struct UI_Style {
    UI_Size width;
    UI_Size height;
    UI_Direction direction;
    UI_Align align_x; // posição dos filhos na horizontal dentro do espaço interno
    UI_Align align_y; // posição dos filhos na vertical dentro do espaço interno
    UI_Edges padding;
    f32 gap;            // dp entre filhos consecutivos no eixo principal
    Color background;   // alfa 0 = sem fundo
    Color border_color; // alfa 0 = sem borda
    f32 border_width;   // dp, para dentro; ocupa espaço como o padding; px inteiros (mín. 1)
    // A borda fica com a espessura exata (border_width × escala), sem arredondar para pixels
    // inteiros: as arestas ganham antisserrilhado. Para as poucas bordas finas desenhadas
    // fracionárias de propósito (a caixa de marcar, 1,5 dp); o resto fica nítido.
    bool border_fractional;
    UI_Corners radius;
    // Só para UI_NODE_FLOATING e UI_NODE_ABSOLUTE.
    UI_Align float_align_x;
    UI_Align float_align_y;
    V2 float_offset; // dp, somado depois do alinhamento
    // Movimento da subárvore (o nó e todos os descendentes), sem mudar o layout de ninguém.
    // fade em [0, 1]: 0 = opaca (o padrão), 1 = invisível; multiplica a opacidade de tudo o que
    // a subárvore desenha (fundos, bordas, textos, ícones, barra e anel de foco), e aninhados
    // multiplicam. É opacidade por primitiva, não camada: ver r_push_alpha em render.h.
    f32 fade;
    // dp: desloca o desenho, os retângulos (ui_rect), os alvos do mouse e os recortes da
    // subárvore, arredondado para pixels inteiros (a subárvore anda inteira, sem tremer).
    V2 translate;
    UI_FocusRing focus_ring; // só para UI_NODE_FOCUSABLE
    // Vidro: antes do fundo do nó, o trecho de UI_FrameParams.backdrop que fica atrás dele na
    // janela, nos cantos do nó (o fundo, translúcido, vira a tinta do vidro). Como a imagem é a da
    // janela, o painel que rola mostra o que está atrás dele, sem desfocar nada a cada quadro.
    bool backdrop;
} UI_Style;

typedef enum : u8 {
    UI_WRAP_NONE,  // uma linha (quebras '\n' ainda valem)
    UI_WRAP_WORDS, // quebra nos espaços; palavras maiores que a largura quebram por caractere
} UI_Wrap;

typedef struct UI_TextStyle {
    const Font_Face *font;
    f32 size; // dp (tamanho do em)
    Color color;
    UI_Align align; // alinhamento horizontal de cada linha
    UI_Wrap wrap;
    bool ellipsis;   // sem quebra: corta com "…" quando não cabe
    f32 line_height; // multiplicador da altura natural da linha; 0 = 1
    // Texto rico (ui_rich_text e os campos ricos, "Texto rico" abaixo): as faces das marcas
    // (nullptr = a de `font`; o negrito e itálico, sem a sua, usa a do negrito) e o recuo da
    // primeira linha de um parágrafo com UI_RICH_INDENT, em dp. A entrelinha é sempre a de `font`.
    const Font_Face *bold;
    const Font_Face *italic;
    const Font_Face *bold_italic;
    f32 indent;
} UI_TextStyle;

typedef struct UI_IconStyle {
    const Font_Face *font; // fonte de ícones (ConcurseiroIcones, o Font Awesome convertido)
    f32 size;              // dp: lado do nó, que é o quadrado do em
    Color color;
    f32 scale; // tamanho do glifo em relação ao nó, em (0, 1]; 0 = 1. O nó não muda de tamanho
} UI_IconStyle;

typedef struct UI_State UI_State;

typedef struct UI_FrameParams {
    Arena *arena;           // arena do quadro (o app a zera a cada quadro)
    Font_Cache *font_cache; // ui_begin chama font_cache_begin_frame
    i32 width, height;      // pixels da área de desenho
    f32 scale;              // pixels por dp
    const Input *input;
    // Relógio monotônico, em µs: o instante do quadro, o mesmo para o quadro inteiro. Só
    // diferenças têm sentido; um valor menor que o do quadro anterior é tratado como igual a ele.
    u64 time_us;
    bool reduce_motion;     // durações viram 0 (as esperas continuam): ver "Movimento"
    Color focus_ring;       // anel de foco (navegação por teclado)
    Color scrollbar;        // polegar da barra de rolagem em repouso
    Color scrollbar_active; // polegar ao rolar, ao arrastar ou com o mouse perto da borda
    // A imagem atrás dos nós de vidro (UI_Style.backdrop), do tamanho da área de desenho, 1:1
    // (opaca); vazia = sem vidro (o nó fica só com o fundo). Os pixels valem até ui_end.
    Bitmap backdrop;
    // Coleta a árvore semântica deste quadro (ui_semantic, ui_access): os testes, a ponte de
    // acessibilidade. Desligada, ui_semantic não faz nada e o quadro custa o mesmo.
    bool semantics;
} UI_FrameParams;

typedef struct UI_Signal {
    bool hovered;       // mouse sobre o nó e nenhum nó clicável por cima
    bool pressed;       // o botão esquerdo foi pressionado neste nó e continua pressionado
    bool clicked;       // clique completo, ou Enter/Espaço com foco, neste quadro
    bool focused;       // tem o foco do teclado
    bool focus_visible; // o foco veio do teclado e o anel deve aparecer
} UI_Signal;

typedef struct UI_FrameResult {
    UI_Cursor cursor; // cursor sugerido para o ponteiro (I sobre um campo de texto)
    // Desenhe o próximo quadro na próxima sincronização vertical: há animação em curso (valor
    // animado, rolagem, polegar, anel de foco), o hover mudou com o layout novo ou houve um
    // clique (quem o trata durante a construção muda o que já foi desenhado).
    bool animating;
    // Instante (relógio de time_us) em que a interface muda sozinha mesmo sem eventos: o fim
    // da espera de uma animação ou o polegar voltando ao repouso. 0 = nenhum. Vale quando
    // `animating` é false (com ele, o próximo quadro já vem).
    u64 wake_at_us;
    // Um campo de texto tem o foco: a plataforma liga a entrada de texto do sistema (teclado
    // virtual, IME) só enquanto isto vale, com a janela de candidatos junto do cursor
    // (`text_input_rect`, px).
    bool text_input;
    Rect text_input_rect;
    // Texto copiado ou recortado (Ctrl+C, Ctrl+X) neste quadro, para a área de transferência do
    // sistema; vazio = nada. Na arena do quadro.
    Str8 clipboard;
} UI_FrameResult;

[[nodiscard]] UI_State *ui_create(void);
void ui_destroy(UI_State *ui);

void ui_begin(UI_State *ui, const UI_FrameParams *params);
// Calcula o layout, emite os comandos de desenho em `render` e atualiza o cache.
// Termina com ASSERT se algum ui_node_begin ficou sem ui_node_end.
void ui_end(UI_State *ui, R_Frame *render, UI_FrameResult *result);

// Os alvos interativos do último layout (válidos entre ui_end e o próximo ui_begin), em pixels e
// já recortados pelos ancestrais: os nós clicáveis (com UI_NODE_FOCUSABLE se recebem o foco) e os
// roláveis (UI_NODE_SCROLL_Y). Copia até `capacity` em `out` e devolve quantos há; pode haver
// sobreposição (o último desenhado recebe o clique). Para quem dirige a UI de fora, como o passeio
// aleatório (tests/passeio.c): não custa nada a quem não chama.
typedef struct UI_Target {
    UI_Id id;
    Rect rect;
    u32 flags; // UI_NODE_CLICKABLE, UI_NODE_FOCUSABLE (só o que o Tab alcança), UI_NODE_SCROLL_Y
} UI_Target;
u32 ui_targets(const UI_State *ui, UI_Target *out, u32 capacity);

// Id derivado de `key` e do id do ancestral não anônimo mais próximo do nó atual: o mesmo
// texto em pais diferentes gera ids diferentes. Use ui_id_index para itens repetidos
// (listas). Ids precisam ser únicos no quadro: repetir um id é bug (ASSERT em ui_node_begin).
// Em listas que mudam (itens marcados, abertos, reimportados), derive o id de uma chave estável
// do item, não da posição: o estado (rolagem, foco, animações) acompanha o item.
UI_Id ui_id(const UI_State *ui, Str8 key);
// O mesmo id que ui_id daria dentro do nó nomeado `scope` (o de uma lista, por exemplo): para quem
// precisa do id de um item antes de abrir o nó dele (as alturas de ui_list_begin, as linhas dos
// itens que a lista não constrói).
UI_Id ui_id_in(UI_Id scope, Str8 key);
UI_Id ui_id_index(const UI_State *ui, Str8 key, u64 index);
// O mesmo de ui_id_index(ui, key, index) com `base` = ui_id(ui, key): para as tabelas de milhares
// de linhas, que tiram o id da chave uma vez por quadro em vez de uma vez por linha.
UI_Id ui_id_with(UI_Id base, u64 index);

// Estado de interação do nó `id`, já resolvido em ui_begin. Pode ser chamado antes de criar o
// nó, para escolher o estilo (ex.: cor de hover).
UI_Signal ui_signal(const UI_State *ui, UI_Id id);

// Estados forçados, para mostrar um controle em cada estado sem o mouse nem o teclado (a vitrine
// dos componentes, as capturas): o nó `id` responde a ui_signal, até o fim do quadro, também com
// os estados de `state` (hovered, pressed, focused, focus_visible; clicked não vale: forçar não
// age). O foco forçado desenha o anel inteiro, sem tirar o foco de verdade de ninguém. Pedido
// antes de o nó ser construído; até UI_FORCED_MAX por quadro (os seguintes são ignorados).
#define UI_FORCED_MAX 128u
void ui_force_signal(UI_State *ui, UI_Id id, UI_Signal state);

// Retângulo do nó `id` no último layout (px, com o translate em vigor naquele quadro): o do
// quadro anterior durante a construção, o deste depois de ui_end. Vazio se o nó não existia.
Rect ui_rect(const UI_State *ui, UI_Id id);
// O mouse (px) e se ele está na janela, pelos eventos deste quadro: para quem precisa saber se ele
// está sobre uma área inteira, com os filhos clicáveis dela (o hover é só do alvo mais acima).
bool ui_mouse(const UI_State *ui, V2 *at);

// Nós. Todo ui_node_begin precisa do ui_node_end correspondente; UI_NODE faz isso sozinho.
// O estilo é copiado: pode ser um temporário. O estilo é o último argumento de UI_NODE e pode
// ser um literal composto com vários campos (as vírgulas dele não separam argumentos).
// Nós com UI_NODE_CLICKABLE, FOCUSABLE ou SCROLL_Y precisam de id (ASSERT).
void ui_node_begin(UI_State *ui, UI_Id id, u32 flags, const UI_Style *style);
void ui_node_end(UI_State *ui);
// O nó atual fica inerte, com os filhos criados depois dele: desenhado, mas sem alvos do mouse,
// parada de Tab nem semântica (o que um modal com `closing` já é). Para um painel que sai animado
// fora das camadas (o balão do assistente fechando): o clique já passa para o que está embaixo.
void ui_node_inert(UI_State *ui);
// O nó atual (e os filhos criados depois) prende o teclado como um modal aberto: o Tab circula só
// nele, só ele rola pelas teclas, e ui_modal_active fica verdadeiro (o app deixa as teclas para
// ele). O mouse segue as flags dos nós (quem o chama cobre o resto com um véu clicável). Para um
// painel que vira modal sem ser uma camada (o balão expandido do assistente). Com um modal de
// camada aberto (uma confirmação por cima dele), não faz nada: o de cima é o único dono do Tab, da
// rolagem e do Esc.
void ui_node_modal(UI_State *ui);
#define UI_NODE(ui, id, flags, ...) \
    DEFER_LOOP(ui_node_begin((ui), (id), (flags), (__VA_ARGS__)), ui_node_end(ui))

// Folha de texto (o texto é processado na hora: pode ser um temporário). Tamanho FIT nos dois
// eixos: a largura acompanha o pai (quebrando linhas ou cortando com reticências, conforme o
// estilo).
void ui_text(UI_State *ui, Str8 text, const UI_TextStyle *style);

// Ícone: folha de size × size dp com o glifo `codepoint` da fonte de ícones, centralizado como
// os navegadores fazem com ícones de fonte — o avanço do glifo centrado na horizontal e a caixa
// do em (ascendente + descendente) na vertical —, o que preserva a posição óptica desenhada na
// fonte (o "play" do Font Awesome já vem um pouco à direita). O glifo tem tamanho em pixels
// inteiros (size × escala × scale, arredondado) e origem num pixel inteiro: é nítido, anda de
// pixel em pixel e, numa animação de escala (a ✓ que cresce), usa poucos tamanhos no cache de
// glifos. Para alinhar com um texto, ponha os dois num pai em linha com align_y centralizado.
// Um glifo que a fonte não tem é bug de quem chama (ASSERT): o app confere os seus ícones ao
// carregar.
void ui_icon(UI_State *ui, u32 codepoint, const UI_IconStyle *style);

// Ocupa o espaço que sobra no eixo principal do pai (GROW nos dois eixos).
void ui_spacer(UI_State *ui);

// ---- Movimento -------------------------------------------------------------------

// Durações do design (docs/arquitetura.md, "Movimento"), em ms.
enum : u32 {
    UI_DURATION_FAST = 100,     // rápido: hover entrando, anel de foco, esmaecimentos curtos
    UI_DURATION_SHORT = 160,    // curto: hover saindo, cores, passo da roda
    UI_DURATION_MEDIUM = 200,   // médio: troca de tela, indicador, acordeão, rolagem por tecla
    UI_DURATION_LONG = 240,     // longo: barras de progresso, acordeão alto
    UI_DURATION_CONCLUDE = 400, // concluir: a onda de um cartão concluído (Cronograma e Edital)
};

typedef enum : u8 {
    UI_CURVE_OUT_CUBIC, // 1 − (1 − t)³ (o padrão: começa rápido e assenta)
    UI_CURVE_LINEAR,    // t (progresso de tempo cru, para quem deriva vários valores de um só)
} UI_Curve;

typedef struct UI_Motion {
    u32 duration_ms; // 0 = salta para o alvo
    u32 delay_ms;    // espera, contada da troca do alvo, antes de começar (dicas: 400 ms)
    UI_Curve curve;
} UI_Motion;

static inline UI_Motion ui_motion(u32 duration_ms)
{
    return (UI_Motion) {.duration_ms = duration_ms};
}

// Valor animado da propriedade `prop` (número escolhido pelo app, distinto entre as
// propriedades do mesmo id) do id `id` (≠ 0; em geral, o do nó que a propriedade enfeita).
// Chamado entre ui_begin e ui_end; devolve o valor do quadro.
// - Na primeira consulta o valor nasce no alvo, sem animar (estado restaurado, tela que abre,
//   grupo aberto automaticamente). ui_anim_f32_from nasce em `initial` e anima até o alvo
//   (conteúdo que entra; barra cujo valor mudou desde a última vez que foi vista).
// - Quando o alvo muda, uma animação nova parte do valor atual (mesmo no meio de outra, sem
//   salto), espera motion.delay_ms e leva motion.duration_ms. O motion só é lido nessa hora:
//   para entrar rápido e sair devagar, escolha a duração conforme o alvo.
// - No quadro em que o tempo da animação acaba, o valor é exatamente o alvo; enquanto ela
//   corre, UI_FrameResult.animating fica ligado, e durante a espera, wake_at_us marca o fim.
// - Uma chave que não é consultada num quadro é descartada (como os nós): consulte-a em todo
//   quadro em que ela importa. Consultar a mesma chave de novo no mesmo quadro, com o mesmo
//   alvo, devolve o mesmo valor; com outro alvo, recomeça a animação.
// - Alvos não finitos, e a mesma chave como número e como cor, são bug (ASSERT).
f32 ui_anim_f32(UI_State *ui, UI_Id id, u32 prop, f32 target, UI_Motion motion);
f32 ui_anim_f32_from(UI_State *ui, UI_Id id, u32 prop, f32 initial, f32 target, UI_Motion motion);
// A chave que já existe segue viva neste quadro, com o alvo que tinha: `*value` recebe o valor e
// devolve true. A que não existe não é criada (false): o quadro em que o dado ainda não chegou (a
// miniatura lida no quadro seguinte) não decide de onde a animação parte.
bool ui_anim_f32_keep(UI_State *ui, UI_Id id, u32 prop, f32 *value);
// Cor animada canal a canal (alfa inclusive) em sRGB de 8 bits, com arredondamento.
Color ui_anim_color(UI_State *ui, UI_Id id, u32 prop, Color target, UI_Motion motion);

// ---- Rolagem ---------------------------------------------------------------------

typedef struct UI_Scroll {
    Rect view;  // área visível do contêiner no último layout (px)
    f32 offset; // deslocamento na tela no último layout (px)
    f32 target; // onde a rolagem vai parar (px); igual a offset quando não há animação
    f32 max;    // deslocamento máximo no último layout (px): conteúdo − área visível
    // Deslocamento no instante deste quadro (px, sem arredondar), com a roda e as teclas já
    // tratadas por ui_begin e os ui_scroll_to já pedidos: o que o layout deste quadro vai usar (a
    // não ser que o conteúdo encolha abaixo dele). Para o que acompanha a rolagem sem atraso de um
    // quadro (as colunas presas ao topo da leitura das notas).
    f32 now;
} UI_Scroll;

// A rolagem por "linha" da roda (dp): a da UI e a de quem trata a roda antes dela (o tutorial).
#define UI_WHEEL_STEP_DP 48.0f

// Rolagem do contêiner UI_NODE_SCROLL_Y `id` no último layout; tudo zero se ele não existia.
UI_Scroll ui_scroll(const UI_State *ui, UI_Id id);

// Rola o contêiner `id` até `offset` px (negativo vale 0), animando com `motion` a partir da
// posição atual (duração 0: na hora). O contêiner precisa existir: chame depois do
// ui_node_begin dele (no quadro em que ele aparece, é o jeito de restaurar uma rolagem
// guardada) ou em qualquer quadro em que ele já existia; senão, nada acontece. O alvo pode
// passar do fim do conteúdo atual (um grupo que ainda está abrindo): a tela para no fim do
// conteúdo de cada quadro, e o alvo é limitado quando a animação termina.
void ui_scroll_to(UI_State *ui, UI_Id id, f32 offset, UI_Motion motion);

// ---- Foco ------------------------------------------------------------------------

// Dá o foco a `id` (0 tira o foco). Com `visible`, como se viesse do teclado: o anel aparece e
// o nó é trazido para a área visível. O nó precisa ser UI_NODE_FOCUSABLE no quadro em que é
// construído; senão, o foco some no fim dele.
void ui_focus_set(UI_State *ui, UI_Id id, bool visible);
UI_Id ui_focus_id(const UI_State *ui); // nó com o foco; 0 = nenhum

// Tecla que chegou neste quadro com o foco em `id` e que a UI não usou (ver "Teclado e
// precedência"): devolve true e a consome (um campo de texto não a vê mais). `mods` são
// exatamente os modificadores da tecla (MOD_SHIFT, MOD_CTRL, MOD_ALT, MOD_SUPER). Chame na
// construção, antes do nó (num combobox, antes do ui_text_field dele); uma por chamada (repita
// para as repetições da tecla segurada).
bool ui_key_take(UI_State *ui, UI_Id id, Key key, u32 mods);

// ---- Campos de texto -----------------------------------------------------------
//
// O texto e o estado da edição (UI_TextEdit) são de quem chama e vivem entre quadros; a UI os
// muda na construção do campo (ui_text_field), com os eventos que chegaram para ele no quadro,
// na ordem. Edição: cursor e seleção por mouse (clique, arrastar, duplo clique = palavra,
// Shift+clique estende), Shift+setas, Ctrl+←/→ por palavra, Home/End (da linha visual; com
// Ctrl, do texto), ↑/↓ por linha visual nos de várias linhas, Backspace/Delete por ponto de
// código (nunca meio caractere UTF-8) ou, com Ctrl, por palavra, Ctrl+A, Ctrl+C e Ctrl+X
// (UI_FrameResult.clipboard), colar (INPUT_EVENT_PASTE), Ctrl+Z (um nível: o texto antes da
// última edição contínua), texto do sistema (INPUT_EVENT_TEXT) e a composição do IME
// (INPUT_EVENT_TEXT_EDITING), desenhada no cursor com sublinhado. Enter: no de uma linha, envia
// (submitted); no de várias, quebra a linha; Ctrl+Enter envia nos dois. O que entra passa pelo
// limite de caracteres (colar corta num caractere inteiro) e perde os caracteres de controle
// (num campo de uma linha, quebras de linha viram espaço). Foco pelo Tab seleciona o texto
// todo; pelo mouse, põe o cursor no clique. Texto maior que o campo: sem foco, reticências; com
// foco, rola na horizontal mantendo o cursor à vista (uma linha) ou na vertical, com a roda e
// a barra da UI (várias linhas). O cursor pisca (530 ms) enquanto há tecla nos últimos 5 s e
// depois fica aceso, sem pedir quadros; com reduce_motion, não pisca.

#define UI_TEXT_EDIT_MAX_CHARS 65536u

// ---- Texto rico ----------------------------------------------------------------------------
//
// Um byte de estilo para cada byte do texto: as marcas do caractere (negrito, itálico,
// sublinhado; os bytes de um caractere têm as mesmas) e, num '\n', o estilo do parágrafo que ele
// abre (o alinhamento e o recuo da primeira linha); o do primeiro parágrafo fica à parte. Num
// campo rico, editar leva os estilos junto com o texto (inserir, apagar, colar, desfazer): eles
// nunca se desencontram dele. Um parágrafo novo (Enter) herda o estilo do parágrafo em que nasceu;
// apagar a quebra entre dois deixa o do primeiro. O que se digita leva as marcas do caractere
// antes do cursor (ou as que a barra do editor ligou: ui_text_edit_toggle_marks).
enum : u8 {
    UI_RICH_BOLD = 1u << 0u,
    UI_RICH_ITALIC = 1u << 1u,
    UI_RICH_UNDERLINE = 1u << 2u,
    UI_RICH_MARKS = 0x07u,
    UI_RICH_ALIGN_CENTER = 1u << 4u, // o alinhamento (0 = no começo da linha)
    UI_RICH_ALIGN_END = 2u << 4u,
    UI_RICH_ALIGN_JUSTIFY = 3u << 4u, // justificado: a última linha do parágrafo fica no começo
    UI_RICH_ALIGN = 3u << 4u,         // a máscara do alinhamento
    UI_RICH_INDENT = 1u << 6u,        // o recuo da primeira linha (UI_TextStyle.indent)
    UI_RICH_PARAGRAPH = 0x70u,        // a máscara do estilo do parágrafo
};

// Um grifo sobre um texto rico: os bytes [begin, end), o fundo (0 = sem) e o sublinhado (`line`,
// 0 = sem, `line_width` dp), desenhados por baixo das letras, em cada linha que o trecho ocupa.
typedef struct UI_TextMark {
    u32 begin, end;
    Color fill;
    Color line;
    f32 line_width;
} UI_TextMark;

// Uma chamada sobre um texto rico (a referência a uma nota, como ¹ ² ³): o número `label`,
// sobrescrito, logo depois do último caractere antes do byte `at`, na cor `color`. As do mesmo
// lugar, na ordem dada, ficam juntas, separadas por vírgulas. A chamada ocupa espaço na linha sem
// mudar as quebras: na linha justificada, sai do espaço entre as palavras; nas outras, empurra o
// resto da linha. Ela não é texto: o cursor e a seleção a pulam, e o teste de caractere sobre ela
// dá o caractere antes dela.
typedef struct UI_TextRef {
    u32 at;
    Str8 label;
    Color color;
} UI_TextRef;

// O desenho das chamadas de um texto rico (em dp).
typedef struct UI_TextRefStyle {
    const Font_Face *font;
    f32 size;
    f32 raise;   // a linha de base da chamada acima da do texto
    f32 before;  // a folga entre o caractere e o número
    f32 after;   // a folga depois do último número do lugar
    Color comma; // a vírgula entre chamadas do mesmo lugar
} UI_TextRefStyle;

typedef struct UI_RichText {
    const u8 *style; // um byte por byte do texto (nullptr = tudo simples)
    u8 first_paragraph;
    // O byte em que cada linha começa, o primeiro 0 e crescentes (nullptr = a quebra pela
    // largura): a leitura mostra as linhas como foram escritas. Um '\n' sempre abre linha.
    const u32 *breaks;
    u32 break_count;
    const UI_TextMark *marks; // os grifos
    u32 mark_count;
    const UI_TextRef *refs; // as chamadas, em ordem de `at` (com `ref_style`)
    u32 ref_count;
    const UI_TextRefStyle *ref_style;
} UI_RichText;

// Texto rico de leitura (o nó `id`, da largura do pai: cresce na horizontal), com as faces das
// marcas, o alinhamento e o recuo de cada parágrafo, as quebras dadas e os grifos.
void ui_rich_text(UI_State *ui, UI_Id id, Str8 text, const UI_TextStyle *style,
                  const UI_RichText *rich);
// O byte do caractere sob `point` (px da janela) no texto rico `id` como o último quadro o
// desenhou (as mesmas entradas do ui_rich_text); -1 fora das letras.
i64 ui_rich_text_hit(UI_State *ui, UI_Id id, Str8 text, const UI_TextStyle *style,
                     const UI_RichText *rich, V2 point);
// O retângulo de cada chamada do texto rico quebrado em `width` dp, em dp a partir do canto de cima
// do texto, em `out` (rich->ref_count): a largura do número e a altura da linha; vazio para a que
// não aparece. Os alvos do clique das chamadas, no mesmo quadro em que o texto é construído.
void ui_rich_text_ref_rects(UI_State *ui, Str8 text, const UI_TextStyle *style,
                            const UI_RichText *rich, f32 width, Rect *out);
// O lugar do cursor mais perto de `point` (px da janela) no texto rico `id` como o último quadro o
// desenhou: a fronteira entre caracteres do lado da metade do glifo em que o ponto cai (com
// `inside`, o começo do glifo sob ele), com a linha presa ao texto (acima dele, a primeira; abaixo,
// a última). 0 se o texto nunca foi desenhado. Para selecionar arrastando sobre uma leitura.
u32 ui_rich_text_caret(UI_State *ui, UI_Id id, Str8 text, const UI_TextStyle *style,
                       const UI_RichText *rich, V2 point, bool inside);
// A palavra de `text` (o trecho de mesma classe: letras e algarismos, espaços ou pontuação) que
// contém o caractere em `pos`, sem atravessar quebras de linha: o duplo clique. [begin, end).
void ui_text_word_at(Str8 text, u32 pos, u32 *begin, u32 *end);

typedef struct UI_TextEdit {
    u8 *data; // UTF-8 válido, `len` bytes (sem '\0')
    u32 len;
    u32 capacity;   // bytes de `data` e de `undo`: max_chars × 4
    u32 max_chars;  // limite em pontos de código (o length() do SQLite)
    bool multiline; // aceita '\n'
    // Num de várias linhas: Enter envia (UI_TextFieldResult.submitted) e Shift+Enter quebra a
    // linha, como num chat. Sem ele, Enter quebra a linha e Ctrl+Enter envia.
    bool enter_submits;
    u32 cursor;   // byte do cursor, sempre no começo de um caractere
    u32 anchor;   // a outra ponta da seleção (igual ao cursor: nada selecionado)
    u32 revision; // muda a cada mudança do texto: quem chama compara para saber se mudou
    // Interno: o desfazer de um nível e a edição contínua em curso, e a coluna de ↑/↓.
    u8 *undo;
    u32 undo_len;
    u32 undo_cursor;
    u32 undo_anchor;
    bool undo_valid;
    u8 run;
    u32 run_end;
    f32 goal_x;
    // Texto rico (ui_text_edit_init_rich): o estilo de cada byte de `data` ("Texto rico", acima),
    // o do primeiro parágrafo, as marcas do que se digitar e o desfazer deles. nullptr = simples.
    u8 *style;
    u8 first_paragraph;
    u8 typing;
    u8 *undo_style;
    u8 undo_first;
    u8 undo_typing;
} UI_TextEdit;

// Prepara um texto vazio de até `max_chars` pontos de código (em [1, UI_TEXT_EDIT_MAX_CHARS]),
// com a memória (2 × max_chars × 4 bytes) em `arena`, que precisa viver tanto quanto o texto.
void ui_text_edit_init(UI_TextEdit *edit, Arena *arena, u32 max_chars, bool multiline);
// Troca o texto todo (com as mesmas regras de quem digita: limite e caracteres de controle),
// cursor no fim, sem desfazer.
void ui_text_edit_set(UI_TextEdit *edit, Str8 text);
Str8 ui_text_edit_text(const UI_TextEdit *edit); // fatia de edit->data: copie para guardar
u32 ui_text_edit_chars(const UI_TextEdit *edit); // pontos de código (o contador "n de 120")
// Um texto rico de várias linhas (o estilo de cada byte; "Texto rico"), com a memória (o dobro da
// do simples) em `arena`.
void ui_text_edit_init_rich(UI_TextEdit *edit, Arena *arena, u32 max_chars);
// Troca o texto todo de um campo rico, com o estilo de cada byte (nullptr = simples) e o do
// primeiro parágrafo. Um texto que o campo não aceita como está (UTF-8 inválido, controles) entra
// limpo e sem estilo.
void ui_text_edit_set_rich(UI_TextEdit *edit, Str8 text, const u8 *style, u8 first_paragraph);
// As marcas que valem agora: as que toda a seleção tem, ou, sem seleção, as do que se digitar.
u8 ui_text_edit_marks(const UI_TextEdit *edit);
// Liga as marcas `marks` na seleção (ou, se toda ela já as tem, desliga); sem seleção, no que se
// digitar a seguir. Muda o texto (o desfazer guarda o antes).
void ui_text_edit_toggle_marks(UI_TextEdit *edit, u8 marks);
// O estilo do parágrafo do cursor (UI_RICH_PARAGRAPH).
u8 ui_text_edit_paragraph(const UI_TextEdit *edit);
// Põe `value` (só os bits de `mask`, dentro de UI_RICH_PARAGRAPH) em cada parágrafo da seleção (ou
// no do cursor).
void ui_text_edit_set_paragraph(UI_TextEdit *edit, u8 value, u8 mask);

// Os tipos da semântica (o contrato está em "Semântica", abaixo).
typedef enum UI_Role : u8 {
    UI_ROLE_NONE,
    UI_ROLE_TEXT, // um texto solto (a coleta cria; não se anota)
    UI_ROLE_BUTTON,
    UI_ROLE_CHECKBOX,
    UI_ROLE_SWITCH,
    UI_ROLE_RADIO,
    UI_ROLE_TEXTBOX,
    UI_ROLE_COMBOBOX,
    UI_ROLE_OPTION,
    UI_ROLE_TAB,
    UI_ROLE_LINK,
    UI_ROLE_HEADING,
    UI_ROLE_DIALOG,
    UI_ROLE_MENU,
    UI_ROLE_MENUITEM,
    UI_ROLE_LIST,
    UI_ROLE_LISTITEM,
    UI_ROLE_GROUP,
    UI_ROLE_PROGRESS,
    UI_ROLE_IMAGE,
    UI_ROLE_DOCUMENT, // um texto de leitura desenhado por conta própria: o valor é o texto puro
    UI_ROLE_COUNT,
} UI_Role;

// Os estados (UI_Semantic.states).
enum : u16 {
    UI_SEM_CHECKED = 1u << 0u,
    UI_SEM_MIXED = 1u << 1u, // marcado em parte (o "Marcar todos" com alguns marcados)
    UI_SEM_EXPANDED = 1u << 2u,
    UI_SEM_COLLAPSED = 1u << 3u,
    UI_SEM_SELECTED = 1u << 4u,
    UI_SEM_DISABLED = 1u << 5u,
    UI_SEM_READONLY = 1u << 6u,
    UI_SEM_INVALID = 1u << 7u,
    UI_SEM_BUSY = 1u << 8u,
};

typedef struct UI_Semantic {
    UI_Role role;
    u16 states;
    u8 level;   // o nível de um título (1 a 6); 0 nos outros
    Str8 name;  // o que se lê; vazio num atômico: o texto de dentro
    Str8 value; // o texto de um campo, a escolha de um combobox, "42%" de uma barra
    // A dica, o erro do campo; vazia num atômico com nome: o resto do texto de dentro (sem o nome)
    Str8 description;
} UI_Semantic;

typedef struct UI_TextFieldStyle {
    // A caixa do campo: tamanho, fundo, borda, raio e padding (o texto fica no espaço interno;
    // num de várias linhas, o padding rola junto com o texto e a barra fica na borda da caixa).
    UI_Style box;
    UI_TextStyle text; // fonte, tamanho, cor e entrelinha (quebra e reticências são do campo)
    Str8 placeholder;  // a dica com o campo vazio
    Color placeholder_color;
    Color selection;  // fundo do texto selecionado (cantos de 2 dp), por baixo dos glifos
    Color caret;      // o cursor
    f32 caret_width;  // dp
    f32 caret_height; // dp; 0 = a altura da linha
    bool disabled;    // não interage: nem foco, nem mouse, nem teclas
    // Chamado quando os eventos do quadro mudaram o texto, antes de o campo ser desenhado: pode
    // reescrever o texto e o cursor (uma máscara, como a das datas), e o quadro já sai com o
    // reescrito. nullptr = nenhum.
    void (*filter)(UI_TextEdit *edit);
    // A semântica do campo ("Semântica", abaixo): o papel (UI_ROLE_NONE = um campo,
    // UI_ROLE_TEXTBOX), o nome (vazio = a dica), o valor (vazio = o texto) e os estados (o
    // desabilitado vem de `disabled`). O combobox usa o papel dele e a escolha como valor.
    UI_Semantic semantic;
} UI_TextFieldStyle;

typedef struct UI_TextFieldResult {
    UI_Signal signal;  // da caixa (hover, foco; focus_visible = foco vindo do teclado)
    bool changed;      // o texto mudou neste quadro (digitado, colado, apagado, desfeito)
    bool submitted;    // Enter num campo de uma linha (ou com enter_submits), ou Ctrl+Enter
    bool focus_gained; // o campo ganhou o foco neste quadro
    bool focus_lost;   // o campo perdeu o foco neste quadro (Tab, clique fora)
} UI_TextFieldResult;

// Campo de texto `id` (clicável e focável, cursor de texto, sem o anel de foco da UI: quem
// desenha a borda mostra o foco). Os eventos do quadro mudam `edit` antes de o campo ser
// declarado, então o quadro já sai com o texto novo.
UI_TextFieldResult ui_text_field(UI_State *ui, UI_Id id, UI_TextEdit *edit,
                                 const UI_TextFieldStyle *style);

// As linhas visuais do campo de várias linhas `id` (o mesmo `style.text` dado a ele), como ele as
// quebra na largura do último quadro: o byte do texto atual em que cada uma começa, a primeira no
// 0, crescentes (um parágrafo vazio é uma linha; o texto que termina em '\n' termina numa linha
// vazia, que começa no fim dele). `*starts` em `arena`; devolve quantas são (0 = o campo ainda não
// foi desenhado, ou é de uma linha). É a folha de prova das discursivas: o que o dono vê é o que se
// grava e o que se corrige.
u32 ui_text_field_lines(UI_State *ui, UI_Id id, const UI_TextEdit *edit, const UI_TextStyle *style,
                        Arena *arena, u32 **starts);

// Um campo de texto tem o foco (no último quadro): o app não usa as teclas como atalhos.
bool ui_text_focused(const UI_State *ui);

// ---- Camadas ---------------------------------------------------------------------
//
// Modal: véu sobre a janela inteira e uma caixa por cima, declarados de qualquer ponto da
// construção (são postos na raiz, por cima de tudo o que veio antes, sem herdar fade, deslocamento
// nem recortes de quem os declarou). Enquanto um modal aberto existe (do quadro em que é
// declarado até o último), o que está atrás não recebe mouse (o véu cobre; o hover de trás
// some), roda, Tab (o foco circula só dentro dele) nem Enter/Espaço. Clique no véu e Esc são
// sinalizados, e quem chama decide (fechar, pedir confirmação, nada). O foco não muda sozinho ao
// abrir nem ao fechar: quem chama dá o foco inicial e o devolve a quem abriu (ui_focus_set).
// Entrada e saída animadas por quem chama (opacity, offset_y); `closing` deixa a camada visível
// mas inerte enquanto some.
//
// Popover: uma caixa ancorada num retângulo (a lista de um combobox), embaixo dele se couber,
// senão em cima, por cima de tudo (inclusive do modal que a abriu). Um clique fora dela fecha só
// ela: o clique é consumido e sinalizado (dismissed); Esc também (escape), antes do modal. Um
// clique dentro dela não tira o foco de quem a abriu (o campo de um combobox fica com o foco, e a
// linha ativa da lista é só desenho: "descendente ativo").

typedef struct UI_ModalStyle {
    Color scrim;  // véu (com o alfa dele)
    UI_Style box; // a caixa: tamanho, fundo, borda, raio, padding e direção dos filhos
    f32 top;      // dp do topo da janela à caixa; < 0 = centrada na vertical
    f32 opacity;  // [0, 1]: véu e caixa juntos (entrada e saída)
    f32 offset_y; // dp somados à posição da caixa (o deslize da entrada)
    bool closing; // saindo: visível, mas não bloqueia nem prende nada
} UI_ModalStyle;

typedef struct UI_ModalSignal {
    bool scrim_clicked; // clique completo no véu, fora da caixa
    bool escape;        // Esc com o modal aberto e nenhum popover aberto
} UI_ModalSignal;

UI_ModalSignal ui_modal_begin(UI_State *ui, UI_Id id, const UI_ModalStyle *style);
void ui_modal_end(UI_State *ui);
// Há um modal aberto (do último quadro): o app deixa as teclas para ele (menos as globais).
bool ui_modal_active(const UI_State *ui);
// Há um modal de camada aberto (ui_modal_begin, do último quadro), não só um nó ui_node_modal.
bool ui_layer_modal_active(const UI_State *ui);

typedef struct UI_PopoverStyle {
    UI_Style box; // tamanho (FIXED nos dois eixos) e aparência
    Rect anchor;  // px: o dono (ui_rect do campo)
    f32 gap;      // dp entre o dono e o popover
    f32 margin;   // dp mínimos até as bordas da janela
    f32 opacity;  // [0, 1] (entrada e saída animadas por quem chama)
    f32 offset_y; // dp somados à posição (o deslize da entrada)
    bool closing; // saindo: visível, mas o mouse passa e o clique fora não é mais dele
} UI_PopoverStyle;

// Com dismissed ou escape, o popover já é desenhado inerte no próprio quadro (como `closing`):
// quem chama o fecha.
typedef struct UI_PopoverSignal {
    bool dismissed; // clique fora dele neste quadro (consumido: não chegou a mais nada)
    bool escape;    // Esc neste quadro
    bool above;     // posto em cima do dono (não cabia embaixo)
} UI_PopoverSignal;

UI_PopoverSignal ui_popover_begin(UI_State *ui, UI_Id id, const UI_PopoverStyle *style);
void ui_popover_end(UI_State *ui);

// ---- Imagens --------------------------------------------------------------------

typedef struct UI_ImageStyle {
    f32 width, height; // dp: o tamanho do nó
    f32 radius;        // dp, nos quatro cantos (antisserrilhados)
    bool opaque;       // todos os pixels com alfa 255 (JPEG): desenho mais rápido
} UI_ImageStyle;

// Folha com a imagem `image` desenhada 1:1 a partir do canto do nó (r_image): ela já precisa
// estar no tamanho de tela, ui_px_size(width) × ui_px_size(height), reduzida uma vez e guardada
// por quem chama (r_image_resample). Os pixels precisam valer até ui_end e r_end. O fade dos
// ancestrais esmaece a imagem (a miniatura que chega). Imagem vazia: só o espaço.
void ui_image(UI_State *ui, Bitmap image, const UI_ImageStyle *style);
// Pixels de um comprimento em dp na escala do quadro (arredondado, no mínimo 1).
i32 ui_px_size(const UI_State *ui, f32 dp);

// ---- Listas longas ---------------------------------------------------------------
//
// Uma lista vertical de muitos itens (centenas de materiais com miniatura, milhares de linhas)
// custa a cada quadro a construção, o layout e as imagens de todos eles, também dos que estão fora
// da tela. A lista virtual constrói só os que aparecem, com uma folga acima e abaixo, e os que
// quem chama fixar (`pinned`: o que tem o foco, a parada do Tab, o que vai ser trazido à tela, o
// que está animando). Os outros não viram nós: ocupam a altura declarada, e o layout soma essas
// alturas na mesma ordem e com as mesmas contas que somaria os nós; posições, rolagem e barra saem
// idênticas, bit a bit, às da lista construída inteira.
//
//     f32 *heights = ...; // dp: a altura de cada item assentado
//     UI_List list = ui_list_begin(ui, id, &(UI_ListParams) {
//         .scroll = rolavel, .heights = heights, .count = n}, &estilo);
//     for (u32 i = 0; i < n; i++) {
//         if (ui_list_item(ui, &list, i, fixado(i))) {
//             ... // o item i: um nó só, filho direto da lista
//         }
//     }
//     ui_list_end(ui);
//
// Regras (ASSERT): a lista é uma coluna sem gap (o espaço entre os itens fica dentro deles), de
// altura FIT e largura que não depende dos itens (GROW, FIXED ou PERCENT); cada item é no máximo
// um nó (zero, se ele não desenha nada), filho direto, na ordem crescente dos índices, nunca
// flutuante nem absoluto, nunca GROW na altura. A altura declarada é a que o nó do item teria
// assentado (um FIXED com aquele dp, ou um REVEAL inteiro dele): um item construído usa a dele, e
// o que está em transição (entrando, saindo) precisa ser fixado. A lista não encolhe: fica dentro
// do rolável `scroll` (um ancestral com UI_NODE_SCROLL_Y), numa coluna em que cabe.
//
// A faixa construída vem do retângulo da lista no último layout e da rolagem deste quadro
// (UI_Scroll.now). No primeiro quadro da lista (sem retângulo), constrói do topo dela até a área
// visível e a folga e pede outro quadro; no primeiro quadro do rolável (sem área visível), a área
// visível vale a altura da janela, com a rolagem no começo. Se no layout algum item não construído
// cai na área visível (um salto de rolagem maior que a folga, o conteúdo de cima que mudou de
// altura), ui_end pede outro quadro (UI_FrameResult.animating), que já constrói os certos.

typedef struct UI_ListParams {
    UI_Id scroll;       // o contêiner rolável em volta (um ancestral)
    const f32 *heights; // dp, um por item (valem durante a chamada de ui_list_begin)
    u32 count;
    f32 margin; // dp construídos além da área visível, acima e abaixo; 0 = meia altura dela
    // No primeiro quadro da lista (sem o retângulo anterior), só os itens até essa altura (dp) a
    // partir do topo dela; 0 = a área visível e a folga. Para a lista que nasce num corpo que se
    // revela de cima para baixo (recortado em zero no primeiro quadro): dezenas delas nascendo
    // juntas (a busca que abre todos os cartões) não constroem uma tela de itens cada uma.
    f32 first_frame;
} UI_ListParams;

typedef struct UI_List {
    u32 first, end; // a faixa visível com a folga: [first, end)
    u32 next;       // o menor índice que ainda pode ser construído (a ordem é crescente)
} UI_List;

UI_List ui_list_begin(UI_State *ui, UI_Id id, const UI_ListParams *params, const UI_Style *style);
// true: construa agora o item `index` (um nó). `pinned` o constrói mesmo fora da faixa.
bool ui_list_item(UI_State *ui, UI_List *list, u32 index, bool pinned);
void ui_list_end(UI_State *ui);

// ---- Desenho próprio -------------------------------------------------------------
//
// Para o conteúdo que a UI não compõe (o documento das notas, app_doc*.c): o nó aberto ganha uma
// função de desenho, chamada em ui_end na ordem do desenho (depois do fundo e da borda do nó,
// antes dos filhos), com o retângulo final do nó (px, deslocamentos inclusos) e a parte visível
// dele (o retângulo recortado pelos ancestrais; a chamada não acontece se ela é vazia). Quem
// desenha emite comandos r_* em `render`, com o recorte dos ancestrais e a opacidade de grupo já
// em vigor, push e pop equilibrados, e pode pular o que fica fora de `visible`. `user` e o que
// ele aponta precisam valer até ui_end; o tamanho do nó é o do estilo (a UI não mede o desenho).
typedef void UI_PaintFn(void *user, R_Frame *render, Rect rect, Rect visible);
void ui_node_paint(UI_State *ui, UI_PaintFn *paint, void *user);

// Um glifo do cache de fontes com o canto em (x, y) px: a máscara pintada na cor `color`, ou o
// glifo colorido (Font_GlyphBitmap.pixels) com o alfa de `color` como opacidade (o texto esmaecido
// esmaece os emoji junto). Para quem desenha texto por conta própria (o documento das notas).
void ui_draw_glyph(R_Frame *render, i32 x, i32 y, Font_GlyphBitmap glyph, Color color);

// ---- Semântica (acessibilidade) -----------------------------------------------------
//
// O papel, o nome, o valor e o estado dos controles, para quem não vê os pixels: os testes (que
// acham os controles pelo papel e pelo nome) e a ponte com os leitores de tela. Anota-se o nó
// aberto (ui_semantic, depois do ui_node_begin dele); a árvore é a dos nós: o pai semântico de um
// nó anotado é o ancestral anotado mais próximo. Os textos (ui_text) dentro de um nó que não é
// atômico (um grupo, uma lista, um diálogo) entram como nós UI_ROLE_TEXT; dentro de um atômico
// (um botão, uma caixa de marcar), viram o nome dele quando o nome não foi dado. Com um modal
// aberto, só o que está dentro dele (as camadas e os nós modais) entra, como no Tab. Só com
// UI_FrameParams.semantics; a árvore vale de ui_end ao próximo ui_begin.

// Anota o nó aberto (os textos são copiados). Um nó, uma anotação (a segunda é bug: ASSERT).
void ui_semantic(UI_State *ui, const UI_Semantic *semantic);
// Se este quadro coleta: quem monta um nome (um str8_fmt) só monta quando vale.
bool ui_semantic_active(const UI_State *ui);

typedef struct UI_AccessNode {
    UI_Id id;   // 0 num nó anônimo
    u32 parent; // índice do pai semântico; UINT32_MAX na raiz
    UI_Role role;
    u16 states;
    u8 level;
    bool focused;   // tem o foco do teclado
    bool focusable; // recebe o foco (Tab)
    Rect rect;      // px, recortado pelos ancestrais; vazio fora da vista (rolado, oculto)
    Str8 name;
    Str8 value;
    Str8 description;
} UI_AccessNode;

// A árvore do último quadro com a coleta ligada, em pré-ordem (o pai antes dos filhos). Fora
// dele, 0.
u32 ui_access(const UI_State *ui, const UI_AccessNode **nodes);
// O primeiro nó com o papel e o nome exato; nullptr se não há.
const UI_AccessNode *ui_access_find(const UI_State *ui, UI_Role role, Str8 name);
// O nome do papel ("botão", "caixa de marcar"...).
Str8 ui_role_name(UI_Role role);
// A árvore em texto, um nó por linha com o recuo da profundidade: "botão “Salvar” [foco]".
Str8 ui_access_dump(const UI_State *ui, Arena *arena);

#endif // UI_H
