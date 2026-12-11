// svg.c — implementação do módulo de desenhos (ver svg.h): os tipos internos e as partes, na ordem
// em que entram na unidade de compilação:
//
//   svg_xml.c     o XML: o texto vira a árvore de elementos (e os ids, numa tabela)
//   svg_css.c     os valores (números, medidas, cores, pinturas, transformações), o <style> e a
//                 cascata (o estilo calculado de cada elemento)
//   svg_path.c    a geometria: os dados de caminho (com os arcos) e as formas viram Raster_Path,
//                 com os vértices dos marcadores
//   svg_render.c  o desenho: a árvore percorrida com as transformações, o preenchimento, o traço,
//                 os degradês, os marcadores, o texto, o <use> e as camadas de opacidade

#include "svg/svg.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h> // qsort

#define SVG_MAX_DEPTH    64u     // elementos uns dentro dos outros
#define SVG_MAX_NODES    100000u // elementos e trechos de texto
#define SVG_MAX_REFS     64u     // <use>, marcadores e <svg> uns dentro dos outros no desenho
#define SVG_MAX_LAYERS   4u      // camadas de opacidade umas dentro das outras (depois: na tinta)
#define SVG_MAX_RULES    1024u   // regras do <style>
#define SVG_MAX_SELECTOR 6u      // seletores simples num seletor (a b > c ...)
#define SVG_MAX_DASHES   16u     // valores do stroke-dasharray
#define SVG_MAX_STOPS    64u     // paradas de um degradê
#define SVG_TOLERANCE    0.025f  // erro do achatamento das curvas, em pixels (o das fontes)
// O trabalho de um desenho, no máximo (um texto enorme não segura a tela nem a memória): os pontos
// de uma forma, os de todas e os pixels pintados (somados por forma). Passou, o resto não sai.
#define SVG_MAX_SHAPE_POINTS (1u << 20u)
#define SVG_MAX_POINTS       (16u << 20u)
#define SVG_MAX_FILLED       (128ull << 20u)

typedef enum : u8 {
    SVG_TAG_OTHER, // desconhecido: ignorado, com o que tem dentro
    SVG_TAG_SVG,
    SVG_TAG_G,
    SVG_TAG_A,
    SVG_TAG_SWITCH,
    SVG_TAG_DEFS,
    SVG_TAG_USE,
    SVG_TAG_SYMBOL,
    SVG_TAG_PATH,
    SVG_TAG_RECT,
    SVG_TAG_CIRCLE,
    SVG_TAG_ELLIPSE,
    SVG_TAG_LINE,
    SVG_TAG_POLYLINE,
    SVG_TAG_POLYGON,
    SVG_TAG_TEXT,
    SVG_TAG_TSPAN,
    SVG_TAG_TITLE,
    SVG_TAG_DESC,
    SVG_TAG_STYLE,
    SVG_TAG_LINEAR_GRADIENT,
    SVG_TAG_RADIAL_GRADIENT,
    SVG_TAG_STOP,
    SVG_TAG_MARKER,
} Svg_Tag;

typedef struct Svg_Attr {
    Str8 name; // o nome local (sem o prefixo)
    Str8 value;
} Svg_Attr;

typedef struct Svg_Node Svg_Node;
struct Svg_Node {
    Svg_Node *parent;
    Svg_Node *first; // primeiro filho
    Svg_Node *last;
    Svg_Node *next;
    Svg_Tag tag;
    bool is_text;   // trecho de texto (o conteúdo em `text`), filho de um elemento
    Str8 name;      // o nome local do elemento
    Str8 qualified; // o nome como escrito (com o prefixo): o da tag que fecha
    Str8 text;      // trecho de texto: o conteúdo, com as entidades resolvidas
    Svg_Attr *attrs;
    u32 attr_count;
    Str8 id;      // o atributo id (vazio sem ele)
    Str8 classes; // o atributo class
    u32 line;     // a linha da tag no texto
};

// ---- CSS ---------------------------------------------------------------------------------------

// Um seletor simples composto: o tipo, o id e as classes, e o combinador que o liga ao anterior.
typedef struct Svg_Compound {
    Str8 type; // vazio ou "*": qualquer
    Str8 id;   // vazio: nenhum
    Str8 classes[8];
    u32 class_count;
    u8 combinator; // ' ' descendente, '>' filho; 0 no primeiro
    bool never;    // tem o que nunca casa aqui (pseudo-classe, atributo, irmão): a regra não vale
} Svg_Compound;

typedef struct Svg_Declaration {
    Str8 property; // em minúsculas
    Str8 value;
    bool important;
} Svg_Declaration;

typedef struct Svg_Rule {
    Svg_Compound parts[SVG_MAX_SELECTOR];
    u32 part_count;
    u32 specificity; // ids·10000 + classes·100 + tipos
    u32 order;       // a ordem no texto (a última vence no empate)
    const Svg_Declaration *declarations;
    u32 declaration_count;
} Svg_Rule;

struct Svg_Document {
    Svg_Node *root; // o <svg>
    Svg_Rule *rules;
    u32 rule_count;
    Svg_Node **ids; // tabela de hash pelo id (o primeiro elemento de cada id)
    u32 id_mask;    // capacidade − 1
    u32 node_count;
};

// O valor de um atributo (vazio sem ele).
static Str8 svg_attr(const Svg_Node *node, Str8 name)
{
    for (u32 i = 0; i < node->attr_count; i++) {
        if (str8_equal(node->attrs[i].name, name)) {
            return node->attrs[i].value;
        }
    }
    return (Str8) {nullptr, 0};
}

static bool svg_has_attr(const Svg_Node *node, Str8 name)
{
    for (u32 i = 0; i < node->attr_count; i++) {
        if (str8_equal(node->attrs[i].name, name)) {
            return true;
        }
    }
    return false;
}

static u64 svg_hash(Str8 s)
{
    u64 h = 1469598103934665603ull;
    for (u64 i = 0; i < s.len; i++) {
        h = (h ^ s.data[i]) * 1099511628211ull;
    }
    return h;
}

// O elemento do id (sem o #), ou nullptr.
static Svg_Node *svg_by_id(const Svg_Document *doc, Str8 id)
{
    if (id.len == 0 || doc->ids == nullptr) {
        return nullptr;
    }
    u32 i = (u32) svg_hash(id) & doc->id_mask;
    for (;;) {
        Svg_Node *node = doc->ids[i];
        if (node == nullptr) {
            return nullptr;
        }
        if (str8_equal(node->id, id)) {
            return node;
        }
        i = (i + 1) & doc->id_mask;
    }
}

static bool svg_is_space(u8 c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

// Comparação sem diferença de caixa (ASCII).
static bool svg_equal_nocase(Str8 a, const char *b)
{
    u64 n = strlen(b);
    if (a.len != n) {
        return false;
    }
    for (u64 i = 0; i < n; i++) {
        u8 x = a.data[i];
        u8 y = (u8) b[i];
        if (x >= 'A' && x <= 'Z') {
            x = (u8) (x - 'A' + 'a');
        }
        if (y >= 'A' && y <= 'Z') {
            y = (u8) (y - 'A' + 'a');
        }
        if (x != y) {
            return false;
        }
    }
    return true;
}

#include "svg/svg_xml.c"
#include "svg/svg_css.c"
#include "svg/svg_path.c"
#include "svg/svg_render.c"
