// render.h — rasterizador de interface em CPU.
//
// Durante o quadro, quem desenha grava comandos (caixas com cantos arredondados e borda,
// máscaras de cobertura como glifos, recortes); r_end executa tudo num Bitmap XRGB8888.
// Gravar e executar separados é o que permite pintar só o que mudou desde o último quadro
// (r_end_canvas, "Quadro igual") e pintar em várias threads ("Trabalho em paralelo") sem mudar
// quem chama.
//
// Mistura: "source over" no espaço sRGB (como os navegadores), com cores não
// pré-multiplicadas. O resultado é determinístico: as mesmas entradas produzem os mesmos
// pixels em qualquer compilador e sistema (sem funções transcendentais, -ffp-contract=off).
//
// Coordenadas em pixels do alvo, origem no canto superior esquerdo, y para baixo.
// Retângulos podem ter coordenadas fracionárias: as bordas recebem antisserrilhado pela área
// coberta de cada pixel (cantos arredondados, pela distância ao contorno). Retângulos com NaN,
// vazios ou invertidos não desenham nada; infinitos e coordenadas além de ±2^24 são saturados.

#ifndef RENDER_H
#define RENDER_H

#include "base/base.h"

// ---- Trabalho em paralelo -------------------------------------------------------
//
// O render não cria threads: quem as tem (a plataforma) empresta um executor. `run` chama
// task(data, i) uma vez para cada i em [0, count), em qualquer ordem e em até `threads` threads ao
// mesmo tempo (a que chamou pode ser uma delas), e só volta quando todas terminaram. As tarefas
// do render não dependem umas das outras nem da ordem: cada uma pinta a própria área do alvo
// (r_end_canvas, r_image_enlarge), e o resultado é bit a bit o de uma thread só. Elas não alocam:
// o que cada uma precisa vem pronto nos dados (a janela de linhas da ampliação, no rascunho de
// quem chamou), e as threads emprestadas ficam sem rascunho e sem arena do malloc (com as páginas
// enormes transparentes do Linux, a primeira escrita num bloco de rascunho custava 2 MiB por
// thread). Sem executor (nullptr) ou com threads = 1, tudo roda na thread que chamou.
typedef void R_TaskFn(void *data, u32 index);

typedef struct R_Executor {
    void (*run)(void *user, R_TaskFn *task, void *data, u32 count);
    void *user;
    // Por quantas threads o render divide o trabalho (≥ 1). Um executor sem threads pode declarar
    // mais de uma e rodar as tarefas em ordem (o headless: as faixas de 4 threads, em sequência).
    u32 threads;
} R_Executor;

typedef struct R_Corners {
    f32 top_left;
    f32 top_right;
    f32 bottom_right;
    f32 bottom_left;
} R_Corners;

typedef struct R_Box {
    Rect rect;
    Color fill;         // alfa 0 = sem preenchimento
    Color border_color; // alfa 0 = sem borda
    f32 border_width;   // pixels, desenhada para dentro de `rect`
    R_Corners radius;   // pixels; cada raio é limitado a metade do menor lado
} R_Box;

typedef struct R_Frame R_Frame;

// Começa um quadro. O R_Frame e todos os comandos vivem em `arena` (a arena do quadro).
// O alvo é inteiro pintado com `clear` (o alfa de `clear` é ignorado). Se o primeiro comando cobre
// o alvo inteiro com pixels opacos (uma imagem opaca sem cantos nem opacidade de grupo, como o
// fundo da janela), o `clear` não chega a ser pintado: o resultado é o mesmo, com uma escrita a
// menos por pixel.
[[nodiscard]] R_Frame *r_begin(Arena *arena, Bitmap target, Color clear);

// Recorte: a área desenhável passa a ser a interseção do recorte atual com `clip`,
// arredondada para pixels inteiros (x0 e y0 para baixo, x1 e y1 para cima). Profundidade
// máxima: R_MAX_CLIP_DEPTH; push e pop desequilibrados são bug (ASSERT: pop sem push, na hora;
// push sem pop, em r_end).
#define R_MAX_CLIP_DEPTH 64
void r_push_clip(R_Frame *frame, Rect clip);
void r_pop_clip(R_Frame *frame);

// Opacidade de grupo (esmaecer uma tela ou um trecho da interface): o alfa de toda cor gravada
// até o r_pop_alpha correspondente — preenchimento, borda e máscara — é multiplicado por
// `alpha` (saturado em [0, 1]; NaN vale 0). Aninhados multiplicam. O fator é guardado em 8 bits
// (passos de 1/255) e aplicado na gravação, com aritmética inteira exata: não custa nada na
// execução, e o que fica transparente é descartado já ali.
//
// É a multiplicação por primitiva, não a composição de uma camada: onde duas primitivas do
// grupo se sobrepõem, a de baixo aparece um pouco através da de cima durante o esmaecimento (um
// texto sobre um cartão, a ✓ sobre a caixa marcada). Com a opacidade de grupo α, um pixel com
// a primitiva A (cor a) sobre B (cor b) sobre o fundo f vale α·a + (1 − α)·(α·b + (1 − α)·f),
// onde a camada daria α·a + (1 − α)·f: a diferença é α·(1 − α)·(b − f), no máximo 1/4 de
// (b − f). Com os tons da interface (cartões, trilhos e véus a poucos níveis do fundo), fica
// abaixo de 10 níveis de 255 e dura só o esmaecimento; a exceção visível é marca escura sobre
// preenchimento forte (a ✓ sobre a caixa verde), que esmaece um pouco mais clara. Compor uma
// camada exigiria limpar e misturar a área do grupo a cada quadro: 1,5 ms a mais em
// 1920 × 1080 e 8,6 ms em 3840 × 2160, contra 0,2 e 0,7 ms do esmaecimento por primitiva
// (docs/arquitetura.md, "Movimento").
#define R_MAX_ALPHA_DEPTH 64
void r_push_alpha(R_Frame *frame, f32 alpha);
void r_pop_alpha(R_Frame *frame);

void r_box(R_Frame *frame, const R_Box *box);
void r_rect(R_Frame *frame, Rect rect, Color color); // caixa sólida, sem borda nem cantos

// Pinta `color` com a opacidade da máscara A8 (cobertura 0..255 multiplicada pelo alfa da
// cor), com o canto superior esquerdo em (x, y). Os bytes da máscara precisam continuar
// válidos até r_end (o cache de glifos garante isso durante o quadro).
void r_mask(R_Frame *frame, i32 x, i32 y, const u8 *coverage, i32 width, i32 height, i32 stride,
            Color color);

// Como a tinta mistura com o que já está pintado (r_mask_blend). OVER é a de sempre ("source
// over"). As outras pintam, onde a máscara cobre, a cor que a fonte e o fundo dão juntos, canal a
// canal (em 0..255, a conta inteira arredondada), e a misturam pela cobertura × alfa como a OVER:
// SCREEN (255 − (255 − f)(255 − s)/255) só clareia, e o claro debaixo continua claro (o
// marca-texto do tema escuro: o fundo pega a cor e a letra clara fica acesa); MULTIPLY (f·s/255)
// só escurece, e o escuro debaixo continua escuro (o do tema claro: a tinta no papel).
typedef enum : u8 {
    R_BLEND_OVER,
    R_BLEND_SCREEN,
    R_BLEND_MULTIPLY,
} R_Blend;

// Uma máscara A8 guardada entre quadros (os traços das marcações, rasterizados uma vez e
// desenhados de novo a cada quadro). Com `id` ≠ 0, o resumo do quadro usa o id, o endereço e o
// tamanho no lugar dos bytes, como numa imagem com id: quem guarda a máscara troca o id quando
// troca os bytes.
typedef struct R_Mask {
    const u8 *coverage;
    i32 width, height, stride;
    u64 id;
} R_Mask;

// r_mask com a mistura `blend` e a máscara `source` (com o id dela).
void r_mask_blend(R_Frame *frame, i32 x, i32 y, R_Mask source, Color color, R_Blend blend);

// Imagem: os pixels de `image` (0xAARRGGBB não pré-multiplicados, o formato de png_decode e
// jpeg_decode) desenhados 1:1 com o canto superior esquerdo em (x, y), com os cantos
// arredondados de `radius` (px; antisserrilhados pela mesma conta das caixas, a partir do
// retângulo da imagem) e a opacidade de grupo em vigor. O alfa de cada pixel vale; `opaque`
// promete que todos são 255 (as linhas longe dos cantos viram cópia, sem mistura). Para mudar o
// tamanho, reduza antes, uma vez (r_image_resample): desenhar não reamostra. Os pixels precisam
// continuar válidos até r_end. Com image.id ≠ 0, o resumo do quadro usa o id no lugar dos
// pixels (ver "Quadro igual").
void r_image(R_Frame *frame, i32 x, i32 y, Bitmap image, R_Corners radius, bool opaque);

// A imagem com a tinta `tint` por cima, numa passada só: os mesmos pixels de r_image seguida de
// r_box com o retângulo da imagem, os mesmos cantos e o preenchimento `tint` (o vidro: o trecho
// do fundo fosco atrás de um painel e a cor translúcida dele). Tinta transparente: r_image.
void r_image_tint(R_Frame *frame, i32 x, i32 y, Bitmap image, R_Corners radius, bool opaque,
                  Color tint);

// Reamostra o trecho `crop` (px de `source`, frações valem; limitado à imagem) para width ×
// height, em `arena`: redução por área (cada pixel novo é a média ponderada dos pixels de origem
// que ele cobre, sem serrilhado) e ampliação bilinear, eixo a eixo, com o alfa pré-multiplicado
// durante o filtro. Determinística (só + − × ÷ em f32). Recortar e reduzir juntos dão a
// miniatura 16:9 de uma imagem 4:3 com tarjas. Tamanhos ≤ 0, trecho vazio ou uma origem de mais
// de 2^24 pixels num lado (o f32 não a mede exata; os decodificadores param antes) são bug
// (ASSERT).
[[nodiscard]] Bitmap r_image_resample(Arena *arena, Bitmap source, Rect crop, i32 width,
                                      i32 height);

// Amplia a imagem opaca `source` (alfa 255 em todo pixel) para o tamanho de `dest`, nos pixels de
// `dest` (que não pode ser menor que `source` em nenhum dos eixos: ASSERT): a interpolação
// bilinear da ampliação de r_image_resample, em ponto fixo (pesos de 1/256, no máximo 1 nível de
// diferença por canal da conta exata), muitas vezes mais rápida. Para imagens grandes e suaves
// refeitas a cada tamanho da janela (o fundo); o tamanho igual copia. Com `executor`, em faixas
// de linhas paralelas (os mesmos pixels).
void r_image_enlarge(Bitmap dest, Bitmap source, const R_Executor *executor);

typedef struct R_Stats {
    u32 command_count; // comandos gravados (o que não desenharia nada é descartado ao gravar)
    bool drawn;        // algum pixel do alvo pode ter mudado
    RectI dirty;       // com `drawn`: o retângulo que contém o que foi pintado (fora dele, o alvo
                       // ficou como estava)
} R_Stats;

// Executa os comandos no alvo inteiro, numa thread só, e encerra o quadro (o R_Frame não pode
// mais ser usado).
R_Stats r_end(R_Frame *frame);

// Executa os comandos num alvo transparente (uma janela que o sistema compõe sobre o que está
// atrás, como os cartões das notificações fora do app): pinta tudo duas vezes, sobre preto (no
// alvo) e sobre branco (em `scratch`, do mesmo tamanho, que quem chama empresta), e tira da
// diferença a opacidade de cada pixel. A mistura é linear no fundo, então a diferença é exata: o
// alvo sai em ARGB pré-multiplicado (0xAARRGGBB, cada canal de cor ≤ o alfa), o que o Wayland
// (WL_SHM_FORMAT_ARGB8888) e o Windows (UpdateLayeredWindow) recebem. O `clear` do r_begin é
// ignorado (o fundo é transparente). Encerra o quadro, como o r_end.
R_Stats r_end_transparent(R_Frame *frame, Bitmap scratch);

// ---- Quadro igual -----------------------------------------------------------------------
//
// Um quadro que pintaria no alvo exatamente os pixels que ele já tem não precisa ser pintado (nem
// apresentado): é o caso de quase todo evento que não muda nada visível, como o mouse andando
// dentro de um mesmo botão. E o quadro que muda pouco (um hover, o cursor do texto piscando) só
// precisa pintar o pedaço que mudou. Quem é dono dos pixels do alvo (a plataforma) guarda entre os
// quadros um R_Canvas, que diz o que está pintado neles, e termina o quadro com r_end_canvas.
//
// O que está pintado é dito por resumos (64 bits, não criptográficos, válidos só dentro do
// processo) do que decide os pixels: o tamanho do alvo, a cor de fundo e cada comando gravado com o
// recorte dele, inclusive as coberturas das máscaras e os pixels das imagens. De uma imagem com id
// (Bitmap.id ≠ 0, base_math.h) entram o id, o endereço e o tamanho, não os pixels: é assim que o
// fundo da janela e as miniaturas guardadas em cache custam o mesmo que uma caixa.
//
// O alvo é dividido numa grade de ladrilhos (de 128 × 32 pixels, maiores num alvo de mais de
// 4096 × 2048, para caberem R_CANVAS_COLUMNS × R_CANVAS_ROWS), e cada ladrilho tem o próprio
// resumo: o do tamanho e do fundo seguido do de cada comando que pode tocá-lo, na ordem. O pixel só
// depende dos comandos que o tocam, então um ladrilho com o mesmo resumo tem os mesmos pixels. Dois
// quadros diferentes só são confundidos se os resumos coincidem (1 em 2^64).

#define R_CANVAS_COLUMNS 32
#define R_CANVAS_ROWS    64

// O que já está pintado num alvo. Zerado = nada conhecido: o próximo r_end_canvas pinta tudo. Quem
// escreve nos pixels por fora do render (ou troca o alvo de lugar) zera o R_Canvas; um alvo de
// outro endereço ou tamanho também conta como desconhecido. Os campos são do render. São 16 KB:
// guarde-o com o alvo, não na pilha de cada quadro.
typedef struct R_Canvas {
    const u32 *pixels; // o alvo em que os resumos valem
    i32 width, height, stride;
    u64 digest;                                  // o do quadro inteiro; 0 = nenhum
    u64 tiles[R_CANVAS_COLUMNS * R_CANVAS_ROWS]; // o de cada ladrilho, linha a linha
} R_Canvas;

// Como r_end, mas pinta só os ladrilhos cujo resumo mudou desde o quadro que `canvas` diz estar no
// alvo (em cada linha de ladrilhos, do primeiro ao último que mudou): nenhum, se o quadro é o
// mesmo (drawn = false); o alvo inteiro, se o canvas não o conhece. Os pixels saem os de r_end.
// `dirty` é o retângulo que contém tudo o que foi pintado: é o que a plataforma precisa mandar
// para a tela. Pintando, guarda em `canvas` os resumos do quadro novo. Os resumos custam uma
// passada pelos comandos e pelos bytes das máscaras e das imagens sem id (bem menos que pintá-los).
// Com `executor` e muito a pintar (um quarto de megapixel ou mais), cada linha de ladrilhos é uma
// tarefa; pouco a pintar fica na thread que chamou, sem acordar as outras.
R_Stats r_end_canvas(R_Frame *frame, R_Canvas *canvas, const R_Executor *executor);

// O retângulo em que o alvo descrito por `a` pode diferir do descrito por `b` (dois alvos do mesmo
// tamanho, como os buffers que a plataforma alterna): os ladrilhos de resumos diferentes, de cada
// linha do primeiro ao último. O alvo inteiro de `a` se um dos dois não conhece nada ou os tamanhos
// diferem; vazio se são o mesmo quadro.
RectI r_canvas_difference(const R_Canvas *a, const R_Canvas *b);

#endif // RENDER_H
