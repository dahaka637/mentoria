// svg.h — desenhos em SVG: o subconjunto que os agentes escrevem nas notas (o bloco ```svg, em
// brain/API/conteudo/markdown.md, "Desenhos"), lido e desenhado pelo próprio programa (a pintura
// do raster e o texto do font), sem rede, script nem arquivo de fora.
//
// O que é lido:
//   - XML: elementos, atributos entre aspas, texto, entidades (as cinco do XML, as numéricas e o
//     &nbsp;), CDATA, comentários, a declaração e o DOCTYPE (ignorados); os prefixos de nome
//     (xlink:href) valem pelo nome local;
//   - estrutura: svg (o de fora e os de dentro), g, a, switch, defs, use (com x e y), symbol;
//   - formas: path (todos os comandos, os arcos inclusive), rect (com rx e ry), circle, ellipse,
//     line, polyline, polygon;
//   - texto: text e tspan (x, y, dx, dy, text-anchor, dominant-baseline, font-family genérica,
//     font-size, font-weight, font-style), com as fontes do app; os emoji, coloridos;
//   - pintura: fill e stroke (cores do CSS, currentColor, none, url(#degradê) com cor de reserva,
//     as cores do tema por var(--nome)), as opacidades, fill-rule, stroke-width, stroke-linecap,
//     stroke-linejoin, stroke-miterlimit, stroke-dasharray, stroke-dashoffset, opacity (em
//     camada), display, visibility; linearGradient e radialGradient (gradientUnits,
//     gradientTransform, spreadMethod, href, as paradas); marker (marker-start, -mid e -end, com
//     orient, refX e refY, markerUnits, viewBox);
//   - estilo: os atributos de apresentação, o style e o <style> (seletores de tipo, classe, id e
//     *, compostos, com descendente e filho, a especificidade e o !important);
//   - geometria: transform (matrix, translate, scale, rotate, skewX, skewY), viewBox e
//     preserveAspectRatio, unidades (px, pt, pc, mm, cm, in, em, ex, %).
// O que fica de fora (ignorado: o resto do desenho sai): filter, mask, clipPath, pattern, image,
// foreignObject, textPath, script, animação.
//
// O tema: o desenho é escrito para o fundo claro. Com Svg_Theme.invert (o tema escuro), cada cor
// fixa tem a luminosidade invertida, com o mesmo matiz e a mesma saturação (HSL: o branco vira
// preto, o azul-claro vira azul-escuro, o vermelho fica vermelho). currentColor (que também é o
// preenchimento padrão, no lugar do preto do SVG) e as cores do tema (var(--texto), ...) já são as
// do tema e não se invertem.
//
// Entrada hostil: qualquer texto é aceito ou recusado com a mensagem (em português, com a linha);
// nada derruba o programa. Limites: 64 elementos uns dentro dos outros, 100 000 elementos, 64
// níveis de <use> e de marcadores, imagem de até 4096 px de lado e 8 milhões de pixels, e um teto
// de trabalho (os pontos das formas e os pixels pintados, somados forma a forma): passou, o resto
// do desenho não sai.

#ifndef SVG_H
#define SVG_H

#include "base/base.h"
#include "font/font.h"

#define SVG_MAX_SIDE   4096
#define SVG_MAX_PIXELS (8LL * 1024 * 1024)

typedef struct Svg_Document Svg_Document;

typedef struct Svg_ParseResult {
    Svg_Document *document; // nullptr com erro
    Str8 error;             // vazio sem erro; a mensagem ("linha 3: ...") com erro
} Svg_ParseResult;

// Lê o SVG `text` (UTF-8). Tudo vai para `arena`; o texto não precisa continuar vivo.
[[nodiscard]] Svg_ParseResult svg_parse(Arena *arena, Str8 text);

// O tamanho natural do desenho, em unidades de tela (dp): width e height do <svg> (uma medida;
// em %, de `available` na largura), ou, sem eles, o do viewBox (na proporção dele, quando só um
// lado é dado); sem nada, 300 × 150 (o padrão do SVG).
V2 svg_size(const Svg_Document *document, f32 available);

// O título do desenho (o <title> filho do <svg>, sem espaços sobrando), vazio sem ele.
Str8 svg_title(const Svg_Document *document);

// As faces do texto: font-family genérica (sans-serif, e qualquer outra; serif; monospace), nos
// pesos e inclinações que o app tem. Nenhuma pode faltar.
typedef struct Svg_Fonts {
    const Font_Face *sans;
    const Font_Face *sans_medium;
    const Font_Face *sans_bold;
    const Font_Face *sans_italic;
    const Font_Face *sans_bold_italic;
    const Font_Face *serif;
    const Font_Face *serif_bold;
    const Font_Face *serif_italic;
    const Font_Face *serif_bold_italic;
    const Font_Face *mono;
} Svg_Fonts;

// Uma cor do tema, usada como var(--nome) (o nome sem os dois hífens).
typedef struct Svg_Variable {
    Str8 name;
    Color color;
} Svg_Variable;

typedef struct Svg_Theme {
    Color current; // currentColor e o preenchimento padrão
    bool invert;   // inverte a luminosidade das cores fixas (o tema escuro)
    const Svg_Variable *variables;
    u32 variable_count;
} Svg_Theme;

// Desenha o documento em width × height px (o viewBox ajustado como o preserveAspectRatio manda;
// sem viewBox, o tamanho natural de svg_size com o mesmo `available` esticado até a imagem), numa
// imagem nova de `arena`, com os pixels não pré-multiplicados (o formato de r_image) e fundo
// transparente. Lados de 1 a SVG_MAX_SIDE e até SVG_MAX_PIXELS pixels (ASSERT).
[[nodiscard]] Bitmap svg_render(Arena *arena, const Svg_Document *document, f32 available,
                                i32 width, i32 height, const Svg_Fonts *fonts,
                                const Svg_Theme *theme);

#endif // SVG_H
