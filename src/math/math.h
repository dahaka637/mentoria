// math.h — composição de fórmulas matemáticas: um subconjunto do LaTeX de matemática (o de uso
// comum que o KaTeX cobre; a lista está em brain/API/conteudo/markdown.md, "Fórmulas") vira glifos
// posicionados e retângulos, pelas regras do TeXbook (apêndice G) com as constantes da tabela MATH
// da fonte (OpenType; lidas pelo módulo font).
//
// Entrada: o LaTeX de dentro de $…$ ou $$…$$ (sem os cifrões) e o modo: em linha (estilo de
// texto) ou destacado (estilo de exibição: frações maiores, limites acima e abaixo de somatórios).
// Saída: a caixa da fórmula e uma lista plana de glifos e de retângulos (barras de fração, traço
// dos radicais, sobrelinhas), em ems do tamanho do texto, com x a partir do começo da fórmula e
// y PARA BAIXO a partir da linha de base (acima dela, y negativo). Quem desenha multiplica tudo
// pelo tamanho do texto em pixels e desenha cada glifo, da mesma face, no tamanho
// `size` × tamanho do texto (índices e limites são menores), pelo cache de glifos do módulo font.
//
// Erros: LaTeX inválido, comando fora do subconjunto, ambiente não fechado etc. viram erro com a
// mensagem em português e a posição (byte) no texto, nunca crash nem ASSERT; o app mostra então
// o LaTeX cru. Limites contra entradas patológicas: MATH_MAX_INPUT bytes, MATH_MAX_DEPTH
// níveis de aninhamento (grupos, argumentos, índices, ambientes) e, na saída, MATH_MAX_ITEMS
// glifos e retângulos somados (delimitadores esticados até um conteúdo alto viram montagens de
// muitas peças: sem o teto, 16 KiB de \middle davam 1,5 milhão de glifos).
//
// Determinístico: f32 sem funções transcendentais; a mesma entrada dá os mesmos números em
// qualquer sistema. O resultado vai na arena recebida; o trabalho, numa arena de rascunho.

#ifndef MATH_H
#define MATH_H

#include "base/base.h"
#include "font/font.h"

#define MATH_MAX_INPUT 16384u
#define MATH_MAX_DEPTH 40u
#define MATH_MAX_ITEMS 65536u // glifos + retângulos de uma fórmula

typedef struct Math_Glyph {
    u32 glyph; // índice do glifo na face
    f32 x;     // origem do glifo (na linha de base dele), em ems
    f32 y;
    f32 size; // tamanho do glifo em ems do texto (1 = tamanho do texto; 0,7 nos índices...)
    // Peça de um glifo montado (delimitador, radical ou chave grandes): as peças vizinhas se
    // sobrepõem, e pintar a sobreposição duas vezes deixa emendas mais escuras nas bordas. Cada
    // peça só pinta em [clip_from, clip_to), em ems, na direção da montagem (y se clip_vertical,
    // senão x); quem desenha arredonda os cortes para o pixel inteiro mais próximo (o mesmo
    // corte nas duas peças vizinhas) e recorta. clip_from == clip_to: sem recorte.
    f32 clip_from;
    f32 clip_to;
    bool clip_vertical;
} Math_Glyph;

typedef struct Math_Rect {
    f32 x, y; // canto superior esquerdo, em ems
    f32 width, height;
} Math_Rect;

typedef struct Math_Layout {
    f32 width;  // avanço da fórmula
    f32 height; // acima da linha de base
    f32 depth;  // abaixo dela (positivo)
    Math_Glyph *glyphs;
    u32 glyph_count;
    Math_Rect *rects;
    u32 rect_count;
    Str8 error;       // vazia em caso de sucesso; senão, o motivo (e a caixa fica zerada)
    u32 error_offset; // byte do texto onde o erro foi encontrado
} Math_Layout;

// `face` precisa ter a tabela MATH (font_math_present); sem ela, o resultado é um erro.
[[nodiscard]] Math_Layout math_layout(Arena *arena, const Font_Face *face, Str8 latex,
                                      bool display);

#endif // MATH_H
