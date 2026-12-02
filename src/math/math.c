// math.c — implementação do módulo de matemática (ver math.h): os tipos internos e as partes,
// na ordem em que entram na unidade de compilação:
//
//   math_symbols.c  comandos do LaTeX (símbolos, operadores, acentos, fontes...), classes dos
//                   caracteres e os alfabetos matemáticos do Unicode (\mathbf, \mathbb...)
//   math_parse.c    LaTeX → árvore de átomos (as "noads" do TeXbook), com erros e posição
//   math_layout.c   árvore → caixas, pelo apêndice G do TeXbook com as constantes MATH

#include "math/math.h"

#include <stdio.h>

// ---- Classes dos átomos ------------------------------------------------------------------
// As oito do TeXbook (capítulo 17), na ordem da tabela de espaçamento.
typedef enum : u8 {
    MATH_ORD,
    MATH_OP,
    MATH_BIN,
    MATH_REL,
    MATH_OPEN,
    MATH_CLOSE,
    MATH_PUNCT,
    MATH_INNER,
    MATH_CLASS_NONE, // nenhum átomo antes (começo da lista)
} Math_Class;

// ---- Estilos ---------------------------------------------------------------------------
// D, D', T, T', S, S', SS, SS' (o bit 0 é "comprimido", cramped).
enum : u8 {
    MATH_STYLE_D = 0,
    MATH_STYLE_T = 2,
    MATH_STYLE_S = 4,
    MATH_STYLE_SS = 6,
};

// ---- Árvore ----------------------------------------------------------------------------

typedef enum : u8 {
    MATH_NODE_SYMBOL,  // um caractere (codepoint final, já no alfabeto certo)
    MATH_NODE_GROUP,   // sublista: { }, \mathop{ }, \operatorname{ }
    MATH_NODE_TEXT,    // texto reto: \text{ }, \sin
    MATH_NODE_FRAC,    // \frac, \binom e variantes
    MATH_NODE_RADICAL, // \sqrt, \sqrt[n]
    MATH_NODE_ACCENT,  // acentos e linhas acima ou abaixo, chaves horizontais
    MATH_NODE_DELIM,   // delimitador de tamanho fixo (\big) ou automático (\left, \middle, \right)
    MATH_NODE_LEFTRIGHT, // \left ... \right: a lista com os delimitadores automáticos dentro
    MATH_NODE_ARRAY,     // ambientes: matrix, pmatrix, cases, aligned...
    MATH_NODE_SPACE,     // espaço explícito (\, \quad...)
    MATH_NODE_STYLE,     // \displaystyle e companhia: vale para o resto da lista
} Math_NodeKind;

typedef enum : u8 {
    MATH_LIMITS_DEFAULT, // acima e abaixo só no estilo de exibição (\displaylimits)
    MATH_LIMITS_YES,     // \limits (e os que sempre têm: \overset, \overbrace)
    MATH_LIMITS_NO,      // \nolimits (e as integrais)
} Math_Limits;

typedef enum : u8 {
    MATH_ACCENT_GLYPH, // glifo acima, tamanho fixo (\hat) ou o maior que cabe (\widehat)
    MATH_ACCENT_ARROW, // glifo acima, esticado para cobrir a base (\overrightarrow)
    MATH_ACCENT_OVERLINE,
    MATH_ACCENT_UNDERLINE,
    MATH_ACCENT_OVERBRACE,
    MATH_ACCENT_UNDERBRACE,
} Math_AccentKind;

typedef struct Math_Node Math_Node;

typedef struct Math_List {
    Math_Node *first;
    Math_Node *last;
} Math_List;

typedef struct Math_Array Math_Array;

struct Math_Node {
    Math_Node *next;
    Math_NodeKind kind;
    Math_Class cls; // classe para o espaçamento com o átomo anterior
    Math_Class
        cls_right; // e com o seguinte (difere só no \middle: Close à esquerda, Open à direita)
    Math_Limits limits;
    u8 variant; // FRAC: estilo forçado + 1 (0 = nenhum); DELIM: 1..4 (\big..\Bigg), 0 = automático;
                // ACCENT: Math_AccentKind; STYLE: o estilo; ARRAY: Math_ArrayKind
    bool wide;  // ACCENT: \widehat (a maior variante que cabe na base)
    bool binom; // FRAC: sem barra, entre parênteses
    u32 codepoint;   // SYMBOL, DELIM, ACCENT
    f32 amount;      // SPACE: largura em ems (escala com o estilo)
    Str8 text;       // TEXT
    Math_List body;  // GROUP, FRAC (numerador), RADICAL (radicando), ACCENT (base), LEFTRIGHT
    Math_List body2; // FRAC (denominador), RADICAL (índice)
    Math_List *sup;  // índices; nullptr quando ausentes (x^{} tem um índice vazio)
    Math_List *sub;
    Math_Array *array; // ARRAY
    u32 offset;        // byte do texto onde o nó começa (o comando, o delimitador...)
};

typedef enum : u8 {
    MATH_ARRAY_MATRIX,
    MATH_ARRAY_PMATRIX,
    MATH_ARRAY_BMATRIX,
    MATH_ARRAY_BBMATRIX, // Bmatrix: { }
    MATH_ARRAY_VMATRIX,
    MATH_ARRAY_VVMATRIX, // Vmatrix: ‖ ‖
    MATH_ARRAY_CASES,
    MATH_ARRAY_ALIGNED,
    MATH_ARRAY_GATHERED,
} Math_ArrayKind;

struct Math_Array {
    Math_List *cells; // rows × cols, linha por linha (células que faltam ficam vazias)
    f32 *row_gaps;    // [rows] espaço extra depois de cada linha (\\[2pt]), em ems
    u32 rows;
    u32 cols;
};

#include "math/math_symbols.c"
#include "math/math_parse.c"
#include "math/math_layout.c"
