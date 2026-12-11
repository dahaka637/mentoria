// font.h — fontes TrueType: leitura das tabelas, métricas, mapeamento de caracteres,
// kerning e rasterização de glifos com cache.
//
// Escopo: fontes TrueType estáticas (contornos 'glyf' quadráticos, como o Inter embutido).
// Lê as tabelas head, hhea, maxp, OS/2, cmap (formatos 4 e 12), loca, glyf (glifos simples
// e compostos), hmtx e GPOS (kerning de pares do recurso 'kern': lookups tipo 2, formatos 1
// e 2, inclusive dentro de lookups de extensão tipo 9) e MATH (o que a composição de fórmulas
// do módulo math usa: constantes, correção itálica, acento superior, kerns de canto, variantes
// de tamanho e montagens de glifos extensíveis) e, da GSUB, as ligaduras (lookups tipo 4) dos
// recursos 'ccmp', 'liga' e 'rlig', que formam as sequências de emoji, e os glifos coloridos da
// COLR (versões 0 e 1, com a paleta 0 da CPAL: abaixo, "Glifos coloridos"). Instruções de hinting
// são ignoradas; a suavização vem do antisserrilhado analítico com posicionamento subpixel
// horizontal. Uma face pode ter faces de reserva para os caracteres que ela não tem (abaixo,
// "Reserva"). Fora do escopo: CFF/OTF, fontes variáveis, shaping complexo (scripts não latinos,
// as outras substituições da GSUB, inclusive as contextuais), os glifos coloridos em bitmap (CBDT,
// sbix) ou em SVG.
//
// O arquivo é entrada não confiável: toda leitura é verificada contra os limites do
// arquivo e das tabelas. Uma fonte inválida faz font_face_load falhar com mensagem; um glifo
// inválido dentro de uma fonte válida vira glifo vazio. Nunca há ASSERT ou leitura fora dos
// limites por causa do conteúdo do arquivo.
//
// Tamanhos (size_px) são o tamanho do em em pixels, como o font-size do CSS.

#ifndef FONT_H
#define FONT_H

#include "base/base.h"
#include "raster/raster.h"

typedef struct Font_Face Font_Face;

typedef struct Font_LoadResult {
    Font_Face *face; // nullptr em caso de erro
    Str8 error;      // mensagem em português quando face == nullptr
} Font_LoadResult;

// A face referencia `file` sem copiar: os bytes precisam viver tanto quanto a face (ex.:
// dados embutidos no executável com #embed). As estruturas da face vão para `arena`.
[[nodiscard]] Font_LoadResult font_face_load(Arena *arena, Str8 file, Str8 name);

Str8 font_face_name(const Font_Face *face);

// Métricas verticais em pixels para o tamanho dado. descent é positivo (distância abaixo
// da linha de base). line_height = ascent + descent + line_gap. Usa as métricas tipográficas
// da OS/2 quando o bit USE_TYPO_METRICS está ligado; caso contrário, as da hhea.
typedef struct Font_VMetrics {
    f32 ascent;
    f32 descent;
    f32 line_gap;
    f32 line_height;
} Font_VMetrics;

Font_VMetrics font_vmetrics(const Font_Face *face, f32 size_px);

// ---- Reserva -------------------------------------------------------------------------
// Uma face pode ter faces de reserva, consultadas em ordem quando ela não tem o caractere (como a
// lista de famílias do font-family do CSS). O índice de um glifo de reserva leva o número dela
// (1 = a primeira) a partir do bit FONT_GLYPH_FALLBACK_SHIFT: quem compõe texto guarda a face
// principal e o índice, como sempre, e as funções que recebem um glifo com a face
// (font_glyph_advance, font_kerning, font_glyph_box e font_cache_glyph) o resolvem na reserva.
// As reservas de uma reserva não são consultadas, e as métricas da linha (font_vmetrics) são as
// da face principal. Não há kerning entre glifos de faces diferentes.

#define FONT_FALLBACK_MAX         8u
#define FONT_GLYPH_FALLBACK_SHIFT 16u

// Troca as reservas de `face` pelas `count` de `fallbacks` (até FONT_FALLBACK_MAX, nenhuma igual
// a `face`), que precisam viver tanto quanto ela. Feito na preparação, antes de a face ser usada.
void font_face_set_fallbacks(Font_Face *face, const Font_Face *const *fallbacks, u32 count);

// O glifo do caractere na face ou, se ela não o tem, na primeira reserva que o tem (com o número
// dela nos bits altos). 0 = .notdef: nenhuma das faces tem o caractere.
u32 font_glyph_index(const Font_Face *face, u32 codepoint);
f32 font_glyph_advance(const Font_Face *face, u32 glyph, f32 size_px);
f32 font_kerning(const Font_Face *face, u32 left_glyph, u32 right_glyph, f32 size_px);

// true para o que não se desenha nem ocupa lugar: os Default_Ignorable_Code_Point do Unicode (o
// hífen condicional, os seletores de variação, o ZWJ e o ZWNJ, as marcas de direção, as tags...).
bool font_is_ignorable(u32 codepoint);

// O glifo do começo de `text` (UTF-8; inválido = U+FFFD) na face e nas reservas, e em *size os
// bytes que ele representa. A apresentação segue o Unicode (UTS #51): o caractere que é emoji por
// padrão (Emoji_Presentation: ✅ 💡 ⭐) e a sequência de emoji que começa ali (a figura com o
// seletor U+FE0F, com o tom de pele ou com o keycap U+20E3, as figuras unidas por ZWJ, o par de
// indicadores regionais da bandeira e a bandeira de região com as tags) saem da primeira face da
// cadeia que os desenha em cor (font_glyph_is_color), a sequência inteira num glifo quando as
// ligaduras dela a formam (*size cobre a sequência); senão, só o primeiro caractere colorido. O
// resto (✔ ❤ ™ sem o seletor, e todo caractere com o seletor de texto U+FE0E) é texto: o glifo
// do primeiro caractere, como font_glyph_index (a fonte colorida, no fim da cadeia, só desenha o
// que nenhuma outra tem). Fora a sequência formada, *size são os bytes do primeiro caractere: o
// resto fica para as chamadas seguintes (os invisíveis dela, para quem chama pular). `text` não
// vazio; um controle ou um invisível no começo dele é responsabilidade de quem chama (font_shape
// os pula).
u32 font_glyph_at(const Font_Face *face, Str8 text, u64 *size);

// ---- Texto em uma linha ------------------------------------------------------------
// Shaping simples: cada caractere vira um glifo (uma sequência de emoji, um só: font_glyph_at),
// da face ou das reservas, com kerning entre pares consecutivos da mesma face. Caracteres de
// controle (< U+0020 e U+007F..U+009F) e os invisíveis (font_is_ignorable) não geram glifo nem
// avanço; quebras de linha são responsabilidade de quem chama. UTF-8 inválido vira U+FFFD.

typedef struct Font_Glyph {
    u32 glyph;       // índice do glifo na fonte (de uma reserva: ver "Reserva")
    u32 codepoint;   // o caractere (de uma sequência de emoji, o primeiro)
    u32 byte_offset; // posição do caractere na string original
    f32 x;           // origem do glifo relativa ao início da linha, em pixels (kerning incluso)
    f32 advance;     // avanço deste glifo, em pixels
} Font_Glyph;

typedef struct Font_Run {
    Font_Glyph *glyphs;
    u32 count;
    f32 width; // largura total da linha (fim do avanço do último glifo)
} Font_Run;

[[nodiscard]] Font_Run font_shape(Arena *arena, const Font_Face *face, f32 size_px, Str8 text);

// Mesma largura que font_shape(...).width, sem alocar.
f32 font_measure(const Font_Face *face, f32 size_px, Str8 text);

// ---- Rasterização com cache ------------------------------------------------------

// Posições horizontais fracionárias são quantizadas em passos de 1/FONT_SUBPIXEL_STEPS px.
#define FONT_SUBPIXEL_STEPS 4u

typedef struct Font_Cache Font_Cache;

typedef struct Font_GlyphBitmap {
    const u8 *coverage; // A8 (0 = vazio, 255 = cheio); nullptr sem contorno ou no glifo colorido
    // O glifo colorido: 0xAARRGGBB não pré-multiplicados (o formato de r_image), com o id do
    // conteúdo (Bitmap.id); nullptr nos outros.
    const u32 *pixels;
    u64 id;
    i32 width;
    i32 height;
    i32 stride; // por linha: bytes (coverage) ou pixels (pixels)
    // Canto superior esquerdo da máscara relativo à origem do glifo na linha de base
    // (pixels, y para baixo): desenhe em (round_down(pen_x) + offset_x, baseline + offset_y).
    i32 offset_x;
    i32 offset_y;
} Font_GlyphBitmap;

// budget_bytes: memória máxima das máscaras antes de o cache se esvaziar (0 = 32 MiB).
// As faces usadas precisam viver tanto quanto o cache (a chave guarda o endereço da face).
[[nodiscard]] Font_Cache *font_cache_create(u64 budget_bytes);
void font_cache_destroy(Font_Cache *cache);

// Chame no início de cada quadro. Se o orçamento foi ultrapassado, o cache é esvaziado e as
// máscaras devolvidas em quadros anteriores deixam de ser válidas. Dentro de um quadro, toda
// máscara devolvida continua válida até a próxima chamada desta função.
void font_cache_begin_frame(Font_Cache *cache);

// subpixel_x em [0, FONT_SUBPIXEL_STEPS): deslocamento horizontal de subpixel_x/STEPS px
// aplicado ao contorno antes de rasterizar. O tamanho é quantizado em 1/64 px. Glifo
// inexistente ou inválido, tamanho fora de (0, 2048] px e máscara com mais de 2048 px de
// lado devolvem máscara vazia (coverage e pixels nullptr). O glifo colorido vem em `pixels`
// (font_glyph_is_color), desenhado com `foreground` onde a fonte pede a cor do texto (só esses
// ficam no cache por cor; os outros ignoram `foreground`, como as máscaras).
Font_GlyphBitmap font_cache_glyph(Font_Cache *cache, const Font_Face *face, u32 glyph, f32 size_px,
                                  u32 subpixel_x, Color foreground);

// ---- Glifos coloridos --------------------------------------------------------------------
// Um glifo com desenho na COLR da face dele é colorido: as camadas de cor chapada da versão 0 ou o
// grafo da versão 1 (camadas, cores, degradês linear, radial e cônico, transformações e os 28
// modos de composição), na paleta 0 da CPAL, desenhados pela pintura do raster na caixa do glifo
// (a ClipBox; sem ela, a dos contornos). A entrada 0xFFFF da paleta é a cor do texto. As variações
// (os formatos Var) valem pelo valor base. Quem desenha texto usa r_image com os pixels de
// font_cache_glyph (com o alfa da cor do texto como opacidade, para o texto esmaecido esmaecer
// junto).

// true se o glifo (da face ou de uma reserva, ver "Reserva") é colorido.
bool font_glyph_is_color(const Font_Face *face, u32 glyph);

// ---- Glifos em qualquer transformação ------------------------------------------------------
// Para quem desenha texto fora da linha de base em pixels (o texto dos desenhos SVG, girado ou
// esticado): o glifo no tamanho `size` (unidades de quem desenha por em), com a origem dele em
// (0, 0) e y para baixo, como numa linha de texto, levado por `m` ao espaço de quem desenha.

// Acrescenta a `path` o contorno do glifo (da face ou de uma reserva), em contornos fechados para
// preencher pela regra não-zero. false (nada acrescentado) se o glifo não tem contorno, é
// inválido ou o tamanho não é positivo.
bool font_glyph_outline(const Font_Face *face, u32 glyph, f32 size, Raster_Path *path,
                        Raster_Affine m);

// Pinta o glifo colorido em `image` (pixels pré-multiplicados, a pintura do raster), por cima do
// que há, com `foreground` na cor do texto. false (nada pintado) se ele não é colorido.
bool font_glyph_paint(const Font_Face *face, u32 glyph, f32 size, Bitmap image, Raster_Affine m,
                      Color foreground);

// ---- Matemática (tabela MATH do OpenType) ------------------------------------------------
// O que a composição de fórmulas (módulo math) lê da fonte. Medidas em pixels para o tamanho
// dado, como no resto do módulo (com size_px = 1, em ems), y para cima a partir da linha de
// base. Uma face sem tabela MATH, ou com uma subtabela inválida, responde como se ela não
// existisse: constantes e correções zeradas, nenhuma variante; a face continua valendo para
// texto.

// Caixa do contorno do glifo, a declarada no cabeçalho dele na glyf (zeros sem contorno).
typedef struct Font_GlyphBox {
    f32 x_min, y_min, x_max, y_max;
} Font_GlyphBox;

Font_GlyphBox font_glyph_box(const Font_Face *face, u32 glyph, f32 size_px);

// true se a face tem a tabela MATH com as constantes.
bool font_math_present(const Font_Face *face);

// As constantes da MathConstants, na ordem da especificação. As três "PERCENT" são
// porcentagens (não escalam com o tamanho); as outras, medidas.
typedef enum : u8 {
    FONT_MATH_SCRIPT_PERCENT_SCALE_DOWN,
    FONT_MATH_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN,
    FONT_MATH_DELIMITED_SUB_FORMULA_MIN_HEIGHT,
    FONT_MATH_DISPLAY_OPERATOR_MIN_HEIGHT,
    FONT_MATH_MATH_LEADING,
    FONT_MATH_AXIS_HEIGHT,
    FONT_MATH_ACCENT_BASE_HEIGHT,
    FONT_MATH_FLATTENED_ACCENT_BASE_HEIGHT,
    FONT_MATH_SUBSCRIPT_SHIFT_DOWN,
    FONT_MATH_SUBSCRIPT_TOP_MAX,
    FONT_MATH_SUBSCRIPT_BASELINE_DROP_MIN,
    FONT_MATH_SUPERSCRIPT_SHIFT_UP,
    FONT_MATH_SUPERSCRIPT_SHIFT_UP_CRAMPED,
    FONT_MATH_SUPERSCRIPT_BOTTOM_MIN,
    FONT_MATH_SUPERSCRIPT_BASELINE_DROP_MAX,
    FONT_MATH_SUB_SUPERSCRIPT_GAP_MIN,
    FONT_MATH_SUPERSCRIPT_BOTTOM_MAX_WITH_SUBSCRIPT,
    FONT_MATH_SPACE_AFTER_SCRIPT,
    FONT_MATH_UPPER_LIMIT_GAP_MIN,
    FONT_MATH_UPPER_LIMIT_BASELINE_RISE_MIN,
    FONT_MATH_LOWER_LIMIT_GAP_MIN,
    FONT_MATH_LOWER_LIMIT_BASELINE_DROP_MIN,
    FONT_MATH_STACK_TOP_SHIFT_UP,
    FONT_MATH_STACK_TOP_DISPLAY_STYLE_SHIFT_UP,
    FONT_MATH_STACK_BOTTOM_SHIFT_DOWN,
    FONT_MATH_STACK_BOTTOM_DISPLAY_STYLE_SHIFT_DOWN,
    FONT_MATH_STACK_GAP_MIN,
    FONT_MATH_STACK_DISPLAY_STYLE_GAP_MIN,
    FONT_MATH_STRETCH_STACK_TOP_SHIFT_UP,
    FONT_MATH_STRETCH_STACK_BOTTOM_SHIFT_DOWN,
    FONT_MATH_STRETCH_STACK_GAP_ABOVE_MIN,
    FONT_MATH_STRETCH_STACK_GAP_BELOW_MIN,
    FONT_MATH_FRACTION_NUMERATOR_SHIFT_UP,
    FONT_MATH_FRACTION_NUMERATOR_DISPLAY_STYLE_SHIFT_UP,
    FONT_MATH_FRACTION_DENOMINATOR_SHIFT_DOWN,
    FONT_MATH_FRACTION_DENOMINATOR_DISPLAY_STYLE_SHIFT_DOWN,
    FONT_MATH_FRACTION_NUMERATOR_GAP_MIN,
    FONT_MATH_FRACTION_NUM_DISPLAY_STYLE_GAP_MIN,
    FONT_MATH_FRACTION_RULE_THICKNESS,
    FONT_MATH_FRACTION_DENOMINATOR_GAP_MIN,
    FONT_MATH_FRACTION_DENOM_DISPLAY_STYLE_GAP_MIN,
    FONT_MATH_SKEWED_FRACTION_HORIZONTAL_GAP,
    FONT_MATH_SKEWED_FRACTION_VERTICAL_GAP,
    FONT_MATH_OVERBAR_VERTICAL_GAP,
    FONT_MATH_OVERBAR_RULE_THICKNESS,
    FONT_MATH_OVERBAR_EXTRA_ASCENDER,
    FONT_MATH_UNDERBAR_VERTICAL_GAP,
    FONT_MATH_UNDERBAR_RULE_THICKNESS,
    FONT_MATH_UNDERBAR_EXTRA_DESCENDER,
    FONT_MATH_RADICAL_VERTICAL_GAP,
    FONT_MATH_RADICAL_DISPLAY_STYLE_VERTICAL_GAP,
    FONT_MATH_RADICAL_RULE_THICKNESS,
    FONT_MATH_RADICAL_EXTRA_ASCENDER,
    FONT_MATH_RADICAL_KERN_BEFORE_DEGREE,
    FONT_MATH_RADICAL_KERN_AFTER_DEGREE,
    FONT_MATH_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT,
    FONT_MATH_CONSTANT_COUNT
} Font_MathConstant;

f32 font_math_constant(const Font_Face *face, Font_MathConstant which, f32 size_px);

// Correção itálica do glifo (0 se a fonte não define).
f32 font_math_italic_correction(const Font_Face *face, u32 glyph, f32 size_px);

// Ponto de encaixe de acentos acima do glifo, em x a partir da origem. false se a fonte não o
// define (quem chama usa o meio do glifo).
bool font_math_top_accent(const Font_Face *face, u32 glyph, f32 size_px, f32 *x);

// Kern de canto (MathKern) do glifo na altura `height` (pixels, a partir da linha de base):
// quanto um índice encostado naquele canto anda na horizontal (negativo: entra). 0 se não há.
typedef enum : u8 {
    FONT_MATH_TOP_RIGHT,
    FONT_MATH_TOP_LEFT,
    FONT_MATH_BOTTOM_RIGHT,
    FONT_MATH_BOTTOM_LEFT,
} Font_MathCorner;

f32 font_math_kern(const Font_Face *face, u32 glyph, Font_MathCorner corner, f32 height,
                   f32 size_px);

// Sobreposição mínima entre peças consecutivas de uma montagem.
f32 font_math_min_connector_overlap(const Font_Face *face, f32 size_px);

// Construção de um glifo extensível na vertical (delimitadores, radical, operadores grandes)
// ou na horizontal (acentos largos, chaves, setas): as variantes prontas, da menor para a
// maior (advance: o tamanho na direção pedida), e a montagem por peças (de baixo para cima ou
// da esquerda para a direita; extender: a peça que se repete), se houver. `full_advance` é o
// comprimento da peça na direção da montagem; os conectores, o trecho das pontas que pode ficar
// por baixo da peça vizinha.
// Variantes e peças vêm na arena. Fontes reais têm até ~15 variantes e ~5 peças; os limites
// seguram a memória pedida por uma fonte malformada, que tem as variantes cortadas e a montagem
// descartada.
#define FONT_MATH_MAX_VARIANTS 64u
#define FONT_MATH_MAX_PARTS    32u

typedef struct Font_MathVariant {
    u32 glyph;
    f32 advance;
} Font_MathVariant;

typedef struct Font_MathPart {
    u32 glyph;
    f32 start_connector; // comprimento do conector no começo (embaixo ou à esquerda)
    f32 end_connector;   // e no fim
    f32 full_advance;
    bool extender;
} Font_MathPart;

typedef struct Font_MathConstruction {
    Font_MathVariant *variants;
    u32 variant_count;
    Font_MathPart *parts; // nullptr sem montagem
    u32 part_count;
    f32 assembly_italic_correction;
} Font_MathConstruction;

Font_MathConstruction font_math_construction(Arena *arena, const Font_Face *face, u32 glyph,
                                             bool vertical, f32 size_px);

#endif // FONT_H
