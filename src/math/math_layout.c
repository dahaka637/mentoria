// math_layout.c — a composição: árvore de átomos → caixas → glifos e retângulos.
//
// Segue o apêndice G do TeXbook com as constantes da tabela MATH no lugar dos parâmetros das
// fontes do TeX (como fazem o LuaTeX, o XeTeX e o MathML Core): estilos D, T, S, SS e as
// versões comprimidas; espaçamento entre átomos pela tabela do capítulo 18 (em mu, 1/18 em);
// binário que vira Ord no começo da lista ou depois de outro operador (regras 5 e 6); índices
// (regra 18), limites de operadores (13a), frações (15), radicais (11), acentos (12),
// sobrelinhas e sublinhas (9 e 10), delimitadores pelo tamanho do conteúdo (19, com o
// \delimiterfactor 901 e o \delimitershortfall de 0,5 em do plain TeX) e matrizes centradas no
// eixo, como o \vcenter.
//
// Representação: toda caixa desenha numa lista única de itens (glifos e retângulos) e guarda o
// intervalo [begin, end) dos seus; montar uma caixa maior é deslocar os intervalos das menores.
// O que uma caixa desenha fica sempre contíguo, porque as caixas são montadas de baixo para cima
// e cada uma termina antes de a seguinte começar. Coordenadas em ems do tamanho do texto, y para
// cima (o resultado sai com y para baixo, como o resto do programa).

// Passos de montagem de um glifo extensível: segura o trabalho com tamanhos absurdos (uma
// matriz de 4096 linhas tem ~5000 em de altura; o delimitador fica no máximo com este número
// de peças e mais curto que ela).
#define MATH_MAX_ASSEMBLY_PARTS 1024u

// Do plain TeX: \nulldelimiterspace (1,2 pt), \delimiterfactor e \delimitershortfall (5 pt), e
// os tamanhos dos delimitadores das frações sem barra (\binom), em ems de 10 pt.
#define MATH_NULL_DELIMITER_SPACE 0.12f
#define MATH_DELIMITER_FACTOR     0.901f
#define MATH_DELIMITER_SHORTFALL  0.5f
#define MATH_DELIM1               2.39f // estilo de exibição
#define MATH_DELIM2               1.01f // os outros

typedef enum : u8 {
    MATH_ITEM_GLYPH,
    MATH_ITEM_RECT,
    MATH_ITEM_PART_H, // peça de montagem horizontal: glifo recortado em x ∈ [clip_from, clip_to)
    MATH_ITEM_PART_V, // e vertical, em y
} Math_ItemKind;

typedef struct Math_Item {
    f32 x, y; // glifo: a origem; retângulo: o canto inferior esquerdo
    f32 a, b; // glifo: a = tamanho; retângulo: largura e altura
    f32 clip_from, clip_to;
    u32 glyph;
    Math_ItemKind kind;
} Math_Item;

typedef struct Math_Box {
    f32 width, height, depth;
    f32 italic;     // correção itálica de um caractere sozinho
    u32 begin, end; // itens desenhados pela caixa
    u32 glyph;      // o glifo, se a caixa é um caractere sozinho (acentos, kerns de canto)
    bool is_char;   // o núcleo é um caractere: os índices não usam as quedas (regra 18a)
} Math_Box;

typedef struct Math_Context {
    const Font_Face *face;
    Arena *arena; // rascunho
    Math_Item *items;
    u32 item_count;
    u32 item_capacity;
    f32 constants[FONT_MATH_CONSTANT_COUNT]; // em ems (as porcentagens, como estão)
    f32 scales[4];                           // D, T, S, SS
    f32 min_overlap;
    u32 offset;    // o nó composto agora (Math_Node.offset): a posição do erro de tamanho
    bool overflow; // passou de MATH_MAX_ITEMS: os itens seguintes não entram
    u32 overflow_offset;
} Math_Context;

// ---- Estilos -------------------------------------------------------------------------------

static f32 math_scale(const Math_Context *ctx, u8 style) { return ctx->scales[style >> 1u]; }

static f32 math_k(const Math_Context *ctx, Font_MathConstant which, u8 style)
{
    return ctx->constants[which] * math_scale(ctx, style);
}

static bool math_display(u8 style) { return style < MATH_STYLE_T; }
static u8 math_cramp(u8 style) { return (u8) (style | 1u); }
static u8 math_style_sup(u8 style)
{
    return (u8) ((style < MATH_STYLE_S ? 4u : 6u) | (style & 1u));
}
static u8 math_style_sub(u8 style) { return math_cramp(math_style_sup(style)); }

static u8 math_style_num(u8 style)
{
    u8 base =
        style < MATH_STYLE_T ? MATH_STYLE_T : (style < MATH_STYLE_S ? MATH_STYLE_S : MATH_STYLE_SS);
    return (u8) (base | (style & 1u));
}

static u8 math_style_den(u8 style) { return math_cramp(math_style_num(style)); }

// ---- Itens -----------------------------------------------------------------------------------

static void math_emit(Math_Context *ctx, Math_Item item)
{
    if (ctx->item_count == MATH_MAX_ITEMS) {
        if (!ctx->overflow) {
            ctx->overflow = true;
            ctx->overflow_offset = ctx->offset;
        }
        return;
    }
    if (ctx->item_count == ctx->item_capacity) {
        u32 capacity = ctx->item_capacity * 2;
        Math_Item *grown = PUSH_ARRAY_NO_ZERO(ctx->arena, Math_Item, capacity);
        memcpy(grown, ctx->items, sizeof(Math_Item) * ctx->item_count);
        ctx->items = grown;
        ctx->item_capacity = capacity;
    }
    ctx->items[ctx->item_count++] = item;
}

static void math_emit_glyph(Math_Context *ctx, u32 glyph, f32 x, f32 y, f32 scale)
{
    math_emit(ctx,
              (Math_Item) {.x = x, .y = y, .a = scale, .glyph = glyph, .kind = MATH_ITEM_GLYPH});
}

static void math_emit_rect(Math_Context *ctx, f32 x, f32 y, f32 width, f32 height)
{
    math_emit(ctx, (Math_Item) {.x = x, .y = y, .a = width, .b = height, .kind = MATH_ITEM_RECT});
}

static void math_shift(Math_Context *ctx, const Math_Box *box, f32 dx, f32 dy)
{
    for (u32 i = box->begin; i < box->end; i++) {
        Math_Item *item = &ctx->items[i];
        item->x += dx;
        item->y += dy;
        f32 along =
            item->kind == MATH_ITEM_PART_H ? dx : (item->kind == MATH_ITEM_PART_V ? dy : 0.0f);
        item->clip_from += along;
        item->clip_to += along;
    }
}

// Caixa vazia na posição atual dos itens.
static Math_Box math_empty(const Math_Context *ctx)
{
    return (Math_Box) {.begin = ctx->item_count, .end = ctx->item_count};
}

// ---- Glifos ----------------------------------------------------------------------------------

// Um glifo na origem. A altura e a profundidade são as da tinta (podem ser negativas: a
// profundidade de um glifo todo acima da linha de base); quem empilha usa math_clamp.
static Math_Box math_glyph_raw(Math_Context *ctx, u32 glyph, f32 scale)
{
    Font_GlyphBox ink = font_glyph_box(ctx->face, glyph, scale);
    Math_Box box = math_empty(ctx);
    box.width = font_glyph_advance(ctx->face, glyph, scale);
    box.height = ink.y_max;
    box.depth = -ink.y_min;
    box.glyph = glyph;
    math_emit_glyph(ctx, glyph, 0.0f, 0.0f, scale);
    box.end = ctx->item_count;
    return box;
}

// Como o hpack do TeX: altura e profundidade de uma caixa nunca são negativas.
static Math_Box math_clamp(Math_Box box)
{
    box.height = MAX(box.height, 0.0f);
    box.depth = MAX(box.depth, 0.0f);
    return box;
}

typedef enum : u8 {
    MATH_FIT_COVER,   // a primeira variante que cobre o tamanho; senão a montagem; senão a maior
    MATH_FIT_VARIANT, // a primeira variante que cobre; senão a maior (operadores grandes)
    MATH_FIT_WITHIN,  // a maior variante que cabe no tamanho, no mínimo a primeira (\widehat)
} Math_Fit;

// Montagem por peças até `target` (OpenType MATH, "GlyphAssembly"): as extensoras se repetem o
// mínimo de vezes para alcançar o tamanho com a sobreposição mínima; a sobreposição é a mesma
// em todas as junções, entre a mínima da fonte e o menor conector (passar do tamanho é melhor
// que deixar buraco).
static Math_Box math_assembly(Math_Context *ctx, const Font_MathConstruction *construction,
                              f32 target, f32 scale, bool vertical)
{
    f32 overlap_min = ctx->min_overlap * scale;
    f32 fixed = 0.0f;
    f32 extend = 0.0f;
    u32 fixed_count = 0;
    u32 extend_count = 0;
    for (u32 i = 0; i < construction->part_count; i++) {
        const Font_MathPart *part = &construction->parts[i];
        if (part->extender) {
            extend += part->full_advance;
            extend_count++;
        } else {
            fixed += part->full_advance;
            fixed_count++;
        }
    }
    u32 repeats = 0;
    if (extend_count > 0) {
        f32 per_repeat = extend - (f32) extend_count * overlap_min;
        f32 base = fixed - (f32) fixed_count * overlap_min + overlap_min;
        repeats = 1;
        if (per_repeat > 0.0f && target > base + per_repeat) {
            f32 needed = ceilf((target - base) / per_repeat);
            u32 limit = (MATH_MAX_ASSEMBLY_PARTS - fixed_count) / extend_count;
            repeats = needed < (f32) limit ? (u32) needed : limit;
        }
    }
    u32 total = fixed_count + repeats * extend_count;

    // Sobreposição: a que acerta o tamanho, limitada pelo menor conector entre peças vizinhas.
    f32 overlap = total > 1 ? (fixed + (f32) repeats * extend - target) / (f32) (total - 1) : 0.0f;
    f32 overlap_max = 1e30f;
    const Font_MathPart *previous = nullptr;
    for (u32 i = 0; i < construction->part_count; i++) {
        const Font_MathPart *part = &construction->parts[i];
        for (u32 k = 0; k < (part->extender ? repeats : 1u); k++) {
            if (previous != nullptr) {
                overlap_max = MIN(overlap_max, MIN(previous->end_connector, part->start_connector));
            }
            previous = part;
        }
    }
    overlap = MAX(MIN(overlap, overlap_max), overlap_min);

    // As peças se empilham pela tinta (a de baixo, ou da esquerda, de cada uma onde a anterior
    // termina, menos a sobreposição), como no WebKit: a origem de algumas peças não fica no começo
    // da tinta (a do '|', que é o próprio glifo, desce abaixo da linha de base). Cada peça pinta
    // da metade da sobreposição com a anterior até a metade da sobreposição com a seguinte; as
    // pontas, até a tinta (com 1 em de folga).
    Math_Box box = math_empty(ctx);
    f32 extent = 0.0f;
    f32 position = 0.0f;
    u32 index = 0;
    for (u32 i = 0; i < construction->part_count; i++) {
        const Font_MathPart *part = &construction->parts[i];
        for (u32 k = 0; k < (part->extender ? repeats : 1u); k++, index++) {
            Font_GlyphBox ink = font_glyph_box(ctx->face, part->glyph, scale);
            f32 end = position + part->full_advance - overlap / 2.0f;
            Math_Item item = {
                .a = scale,
                .clip_from = index == 0 ? position - scale : position + overlap / 2.0f,
                .clip_to = index + 1 == total ? position + part->full_advance + scale : end,
                .glyph = part->glyph,
                .kind = vertical ? MATH_ITEM_PART_V : MATH_ITEM_PART_H,
            };
            if (vertical) {
                item.y = position - ink.y_min;
                box.width = MAX(box.width, font_glyph_advance(ctx->face, part->glyph, scale));
                extent = MAX(extent, position + ink.y_max - ink.y_min);
            } else {
                item.x = position - ink.x_min;
                box.height = MAX(box.height, ink.y_max);
                box.depth = MAX(box.depth, -ink.y_min);
                extent = MAX(extent, position + ink.x_max - ink.x_min);
            }
            math_emit(ctx, item);
            position += part->full_advance - overlap;
        }
    }
    if (vertical) {
        box.height = extent;
    } else {
        box.width = extent;
    }
    box.end = ctx->item_count;
    return box;
}

// O glifo esticado até `target` na vertical ou na horizontal (medidas da tinta, sem limitar).
static Math_Box math_stretch(Math_Context *ctx, u32 glyph, f32 target, f32 scale, bool vertical,
                             Math_Fit fit)
{
    TempArena temp = temp_begin(ctx->arena);
    Font_MathConstruction construction =
        font_math_construction(ctx->arena, ctx->face, glyph, vertical, scale);
    u32 chosen = glyph;
    bool covered = false;
    for (u32 i = 0; i < construction.variant_count; i++) {
        const Font_MathVariant *variant = &construction.variants[i];
        if (fit == MATH_FIT_WITHIN) {
            if (i > 0 && variant->advance > target) {
                break;
            }
            chosen = variant->glyph;
        } else {
            chosen = variant->glyph;
            if (variant->advance >= target) {
                covered = true;
                break;
            }
        }
    }
    Math_Box box;
    if (fit == MATH_FIT_COVER && !covered && construction.part_count > 0) {
        // A montagem é desenhada antes do fim do temp: os itens crescem na mesma arena e
        // precisam ficar. Copiar as peças para a pilha evita isso.
        Font_MathPart parts[FONT_MATH_MAX_PARTS];
        memcpy(parts, construction.parts, sizeof(Font_MathPart) * construction.part_count);
        construction.parts = parts;
        temp_end(temp);
        return math_assembly(ctx, &construction, target, scale, vertical);
    }
    temp_end(temp);
    box = math_glyph_raw(ctx, chosen, scale);
    return box;
}

// Delimitador vertical centrado no eixo, com pelo menos `target` de altura total (0: o vazio de
// \left. e \right., só o \nulldelimiterspace).
static Math_Box math_delimiter(Math_Context *ctx, u32 codepoint, f32 target, u8 style)
{
    if (codepoint == 0) {
        Math_Box box = math_empty(ctx);
        box.width = MATH_NULL_DELIMITER_SPACE;
        return box;
    }
    u32 glyph = font_glyph_index(ctx->face, codepoint);
    Math_Box box = math_stretch(ctx, glyph, target, math_scale(ctx, style), true, MATH_FIT_COVER);
    f32 shift = math_k(ctx, FONT_MATH_AXIS_HEIGHT, style) - (box.height - box.depth) / 2.0f;
    math_shift(ctx, &box, 0.0f, shift);
    box.height += shift;
    box.depth -= shift;
    box.glyph = 0;
    return math_clamp(box);
}

// Tamanho dos delimitadores em volta de um conteúdo (regra 19).
static f32 math_fence_target(const Math_Context *ctx, f32 height, f32 depth, u8 style)
{
    f32 axis = math_k(ctx, FONT_MATH_AXIS_HEIGHT, style);
    f32 delta = MAX(height - axis, depth + axis);
    return MAX(2.0f * delta * MATH_DELIMITER_FACTOR, 2.0f * delta - MATH_DELIMITER_SHORTFALL);
}

// O conteúdo (já desenhado, na origem, por último) entre dois delimitadores.
static Math_Box math_fence(Math_Context *ctx, Math_Box inner, u32 left, u32 right, f32 target,
                           u8 style)
{
    Math_Box open = math_delimiter(ctx, left, target, style);
    math_shift(ctx, &inner, open.width, 0.0f);
    Math_Box close = math_delimiter(ctx, right, target, style);
    math_shift(ctx, &close, open.width + inner.width, 0.0f);
    Math_Box box = {
        .width = open.width + inner.width + close.width,
        .height = MAX(inner.height, MAX(open.height, close.height)),
        .depth = MAX(inner.depth, MAX(open.depth, close.depth)),
        .begin = inner.begin,
        .end = ctx->item_count,
    };
    return box;
}

static Math_Box math_text(Math_Context *ctx, Str8 text, f32 scale)
{
    Math_Box box = math_empty(ctx);
    Font_Run run = font_shape(ctx->arena, ctx->face, scale, text);
    for (u32 i = 0; i < run.count; i++) {
        Font_GlyphBox ink = font_glyph_box(ctx->face, run.glyphs[i].glyph, scale);
        box.height = MAX(box.height, ink.y_max);
        box.depth = MAX(box.depth, -ink.y_min);
        math_emit_glyph(ctx, run.glyphs[i].glyph, run.glyphs[i].x, 0.0f, scale);
    }
    box.width = run.width;
    box.end = ctx->item_count;
    return box;
}

// ---- Listas ----------------------------------------------------------------------------------

// Espaço entre átomos (capítulo 18): 1, 2, 3 = fino, médio, grosso (3, 4, 5 mu); +4 = só nos
// estilos D e T. Os pares impossíveis (um binário onde ele viraria Ord) ficam 0.
static const u8 math_spacing[8][8] = {
    //         Ord Op Bin Rel Open Close Punct Inner
    /* Ord */ {0, 1, 6, 7, 0, 0, 0, 5},
    /* Op */ {1, 1, 0, 7, 0, 0, 0, 5},
    /* Bin */ {6, 6, 0, 0, 6, 0, 0, 6},
    /* Rel */ {7, 7, 0, 0, 7, 0, 0, 7},
    /* Open */ {0, 0, 0, 0, 0, 0, 0, 0},
    /* Close */ {0, 1, 6, 7, 0, 0, 0, 5},
    /* Punct */ {5, 5, 0, 5, 5, 5, 5, 5},
    /* Inner */ {5, 1, 6, 7, 5, 0, 5, 5},
};

static f32 math_space(const Math_Context *ctx, Math_Class left, Math_Class right, u8 style)
{
    if (left == MATH_CLASS_NONE) {
        return 0.0f;
    }
    u32 code = math_spacing[left][right];
    if (code >= 4) {
        if (style >= MATH_STYLE_S) {
            return 0.0f;
        }
        code -= 4;
    }
    static const f32 mu[] = {0.0f, 3.0f, 4.0f, 5.0f};
    return mu[code] * math_scale(ctx, style) / 18.0f;
}

static Math_Box math_list(Math_Context *ctx, const Math_List *list, u8 style, Math_Class leading);
static Math_Box math_atom(Math_Context *ctx, const Math_Node *node, u8 style);

typedef struct Math_Entry {
    Math_Box box;
    Math_Class left, right; // classes para o espaçamento (depois das regras 5 e 6)
    u8 style;
    bool atom;  // espaços e mudanças de estilo não são átomos
    bool fence; // delimitador automático (\left, \middle, \right): medido depois
} Math_Entry;

static bool math_bin_becomes_ord_after(Math_Class previous)
{
    return previous == MATH_CLASS_NONE || previous == MATH_BIN || previous == MATH_OP ||
           previous == MATH_REL || previous == MATH_OPEN || previous == MATH_PUNCT;
}

// Lista horizontal. `leading`: a classe de um átomo imaginário antes do primeiro (o {} que o
// amsmath põe nas colunas da direita do aligned, para o "=" ganhar espaço).
static Math_Box math_list(Math_Context *ctx, const Math_List *list, u8 style, Math_Class leading)
{
    u32 count = 0;
    for (const Math_Node *node = list->first; node != nullptr; node = node->next) {
        count++;
    }
    Math_Box result = math_empty(ctx);
    if (count == 0) {
        return result;
    }
    Math_Entry *entries = PUSH_ARRAY(ctx->arena, Math_Entry, count);

    // 1. As caixas, menos as dos delimitadores automáticos.
    u8 current = style;
    bool has_fence = false;
    u32 i = 0;
    for (const Math_Node *node = list->first; node != nullptr; node = node->next, i++) {
        Math_Entry *entry = &entries[i];
        entry->style = current;
        entry->box = math_empty(ctx);
        if (node->kind == MATH_NODE_STYLE) {
            current = node->variant;
        } else if (node->kind == MATH_NODE_SPACE) {
            // O espaço antes do (mod n) de \pmod é maior no estilo de exibição (o amsmath usa
            // 18 mu ali e 8 mu no texto).
            f32 amount = node->variant != 0 && math_display(current) ? 1.0f : node->amount;
            entry->box.width = amount * math_scale(ctx, current);
        } else {
            entry->atom = true;
            entry->left = node->cls;
            entry->right = node->cls_right;
            if (node->kind == MATH_NODE_DELIM && node->variant == 0) {
                entry->fence = true;
                has_fence = true;
            } else {
                entry->box = math_atom(ctx, node, current);
            }
        }
    }

    // 2. Os delimitadores de \left, \middle e \right, pelo tamanho do resto (regra 19).
    if (has_fence) {
        f32 height = 0.0f;
        f32 depth = 0.0f;
        for (i = 0; i < count; i++) {
            if (!entries[i].fence) {
                height = MAX(height, entries[i].box.height);
                depth = MAX(depth, entries[i].box.depth);
            }
        }
        i = 0;
        for (const Math_Node *node = list->first; node != nullptr; node = node->next, i++) {
            if (entries[i].fence) {
                u8 at = entries[i].style;
                ctx->offset = node->offset;
                entries[i].box = math_delimiter(ctx, node->codepoint,
                                                math_fence_target(ctx, height, depth, at), at);
            }
        }
    }

    // 3. Binário vira Ord no começo, depois de Bin/Op/Rel/Open/Punct e antes de Rel/Close/Punct.
    i32 previous = -1;
    Math_Class previous_class = leading;
    for (i = 0; i < count; i++) {
        Math_Entry *entry = &entries[i];
        if (!entry->atom) {
            continue;
        }
        if (entry->left == MATH_BIN && math_bin_becomes_ord_after(previous_class)) {
            entry->left = entry->right = MATH_ORD;
        }
        if ((entry->left == MATH_REL || entry->left == MATH_CLOSE || entry->left == MATH_PUNCT) &&
            previous >= 0 && entries[previous].right == MATH_BIN) {
            entries[previous].left = entries[previous].right = MATH_ORD;
        }
        previous = (i32) i;
        previous_class = entry->right;
    }
    if (previous >= 0 && entries[previous].right == MATH_BIN) {
        entries[previous].left = entries[previous].right = MATH_ORD;
    }

    // 4. Posições, com o espaço entre átomos.
    f32 x = 0.0f;
    previous_class = leading;
    u32 atoms = 0;
    for (i = 0; i < count; i++) {
        Math_Entry *entry = &entries[i];
        if (entry->atom) {
            x += math_space(ctx, previous_class, entry->left, entry->style);
            previous_class = entry->right;
            atoms++;
        }
        math_shift(ctx, &entry->box, x, 0.0f);
        x += entry->box.width;
        result.height = MAX(result.height, entry->box.height);
        result.depth = MAX(result.depth, entry->box.depth);
    }
    result.width = x;
    result.end = ctx->item_count;
    if (count == 1 && atoms == 1 && entries[0].box.is_char) {
        result.glyph = entries[0].box.glyph; // para acentos e kerns: x^{a} encosta como x^a
    }
    return result;
}

// ---- Átomos ----------------------------------------------------------------------------------

// Operador grande: no estilo de exibição, a variante de DisplayOperatorMinHeight; centrado no
// eixo (regra 13).
static Math_Box math_large_op(Math_Context *ctx, u32 glyph, u8 style)
{
    f32 scale = math_scale(ctx, style);
    Math_Box box =
        math_display(style)
            ? math_stretch(ctx, glyph, math_k(ctx, FONT_MATH_DISPLAY_OPERATOR_MIN_HEIGHT, style),
                           scale, true, MATH_FIT_VARIANT)
            : math_glyph_raw(ctx, glyph, scale);
    box.italic = font_math_italic_correction(ctx->face, box.glyph, scale);
    f32 shift = math_k(ctx, FONT_MATH_AXIS_HEIGHT, style) - (box.height - box.depth) / 2.0f;
    math_shift(ctx, &box, 0.0f, shift);
    box.height += shift;
    box.depth -= shift;
    return math_clamp(box);
}

// Kern de canto entre um núcleo de um caractere só e o índice (OpenType MathKernInfo), como o
// LuaTeX: soma os kerns dos dois cantos que se encostam em duas alturas (a borda do índice e a
// do núcleo) e fica com a menor soma. `shift`: deslocamento vertical do índice (y para cima).
static f32 math_corner_kern(const Math_Context *ctx, const Math_Box *base, f32 base_scale,
                            const Math_Box *script, f32 script_scale, f32 shift, bool sup)
{
    Font_MathCorner base_corner = sup ? FONT_MATH_TOP_RIGHT : FONT_MATH_BOTTOM_RIGHT;
    Font_MathCorner script_corner = sup ? FONT_MATH_BOTTOM_LEFT : FONT_MATH_TOP_LEFT;
    f32 heights[2] = {
        sup ? base->height : -base->depth,
        sup ? shift - script->depth : shift + script->height,
    };
    f32 best = 1e30f;
    for (u32 i = 0; i < 2; i++) {
        f32 kern = font_math_kern(ctx->face, base->glyph, base_corner, heights[i], base_scale);
        if (script->glyph != 0) {
            kern += font_math_kern(ctx->face, script->glyph, script_corner, heights[i] - shift,
                                   script_scale);
        }
        best = MIN(best, kern);
    }
    return best;
}

// Índices ao lado do núcleo (regra 18).
static Math_Box math_scripts(Math_Context *ctx, Math_Box base, const Math_Node *node, u8 style)
{
    bool op = node->cls == MATH_OP && node->kind == MATH_NODE_SYMBOL;
    u8 sup_style = math_style_sup(style);
    u8 sub_style = math_style_sub(style);
    Math_Box sup = math_empty(ctx);
    Math_Box sub = math_empty(ctx);
    if (node->sup != nullptr) {
        sup = math_list(ctx, node->sup, sup_style, MATH_CLASS_NONE);
    }
    if (node->sub != nullptr) {
        sub = math_list(ctx, node->sub, sub_style, MATH_CLASS_NONE);
    }
    f32 drop_sup = 0.0f;
    f32 drop_sub = 0.0f;
    if (!base.is_char) {
        // A queda do expoente na escala do núcleo (a da especificação OpenType e do MathML
        // Core); a do índice na escala do índice, como o TeX (que usa o sub_drop da fonte do
        // índice): os 0,16 em do STIX na escala do núcleo afundariam o índice de \log_a ou de
        // (x+y)_n bem mais que o LaTeX.
        drop_sup = base.height - math_k(ctx, FONT_MATH_SUPERSCRIPT_BASELINE_DROP_MAX, style);
        drop_sub = base.depth + math_k(ctx, FONT_MATH_SUBSCRIPT_BASELINE_DROP_MIN, sub_style);
    }
    f32 sup_shift = 0.0f;
    f32 sub_shift = 0.0f;
    if (node->sup != nullptr) {
        f32 standard = math_k(ctx,
                              (style & 1u) != 0 ? FONT_MATH_SUPERSCRIPT_SHIFT_UP_CRAMPED
                                                : FONT_MATH_SUPERSCRIPT_SHIFT_UP,
                              style);
        sup_shift = MAX(MAX(drop_sup, standard),
                        sup.depth + math_k(ctx, FONT_MATH_SUPERSCRIPT_BOTTOM_MIN, style));
    }
    if (node->sub != nullptr) {
        sub_shift = MAX(drop_sub, math_k(ctx, FONT_MATH_SUBSCRIPT_SHIFT_DOWN, style));
        if (node->sup == nullptr) {
            sub_shift =
                MAX(sub_shift, sub.height - math_k(ctx, FONT_MATH_SUBSCRIPT_TOP_MAX, style));
        } else {
            f32 gap = (sup_shift - sup.depth) - (sub.height - sub_shift);
            f32 gap_min = math_k(ctx, FONT_MATH_SUB_SUPERSCRIPT_GAP_MIN, style);
            if (gap < gap_min) {
                sub_shift += gap_min - gap;
                f32 psi = math_k(ctx, FONT_MATH_SUPERSCRIPT_BOTTOM_MAX_WITH_SUBSCRIPT, style) -
                          (sup_shift - sup.depth);
                if (psi > 0.0f) {
                    sup_shift += psi;
                    sub_shift -= psi;
                }
            }
        }
    }

    // Horizontal: o expoente depois da correção itálica; num operador grande (o avanço já a
    // inclui), o índice de baixo recua por ela.
    f32 sup_x = base.width + (op ? 0.0f : base.italic);
    f32 sub_x = base.width - (op ? base.italic : 0.0f);
    if (base.is_char && !op && base.glyph != 0) {
        f32 base_scale = math_scale(ctx, style);
        if (node->sup != nullptr) {
            sup_x += math_corner_kern(ctx, &base, base_scale, &sup, math_scale(ctx, sup_style),
                                      sup_shift, true);
        }
        if (node->sub != nullptr) {
            sub_x += math_corner_kern(ctx, &base, base_scale, &sub, math_scale(ctx, sub_style),
                                      -sub_shift, false);
        }
    }
    f32 width = base.width;
    if (node->sup != nullptr) {
        math_shift(ctx, &sup, sup_x, sup_shift);
        width = MAX(width, sup_x + sup.width);
    }
    if (node->sub != nullptr) {
        math_shift(ctx, &sub, sub_x, -sub_shift);
        width = MAX(width, sub_x + sub.width);
    }
    return (Math_Box) {
        .width = width + math_k(ctx, FONT_MATH_SPACE_AFTER_SCRIPT, style),
        .height = MAX(base.height, node->sup != nullptr ? sup_shift + sup.height : 0.0f),
        .depth = MAX(base.depth, node->sub != nullptr ? sub_shift + sub.depth : 0.0f),
        .begin = base.begin,
        .end = ctx->item_count,
    };
}

// Limites acima e abaixo do núcleo (regra 13a), deslocados pela metade da correção itálica.
static Math_Box math_limits(Math_Context *ctx, Math_Box base, const Math_Node *node, u8 style)
{
    Math_Box sup = math_empty(ctx);
    Math_Box sub = math_empty(ctx);
    if (node->sup != nullptr) {
        sup = math_list(ctx, node->sup, math_style_sup(style), MATH_CLASS_NONE);
    }
    if (node->sub != nullptr) {
        sub = math_list(ctx, node->sub, math_style_sub(style), MATH_CLASS_NONE);
    }
    f32 width = MAX(base.width, MAX(sup.width, sub.width));
    f32 half_italic = base.italic / 2.0f;
    math_shift(ctx, &base, (width - base.width) / 2.0f, 0.0f);
    Math_Box box = {.width = width, .height = base.height, .depth = base.depth};
    if (node->sup != nullptr) {
        f32 shift =
            base.height + MAX(math_k(ctx, FONT_MATH_UPPER_LIMIT_BASELINE_RISE_MIN, style),
                              math_k(ctx, FONT_MATH_UPPER_LIMIT_GAP_MIN, style) + sup.depth);
        math_shift(ctx, &sup, (width - sup.width) / 2.0f + half_italic, shift);
        box.height = shift + sup.height;
    }
    if (node->sub != nullptr) {
        f32 shift =
            base.depth + MAX(math_k(ctx, FONT_MATH_LOWER_LIMIT_BASELINE_DROP_MIN, style),
                             math_k(ctx, FONT_MATH_LOWER_LIMIT_GAP_MIN, style) + sub.height);
        math_shift(ctx, &sub, (width - sub.width) / 2.0f - half_italic, -shift);
        box.depth = shift + sub.depth;
    }
    box.begin = base.begin;
    box.end = ctx->item_count;
    return box;
}

// Fração (regra 15) e fração sem barra entre parênteses (\binom).
static Math_Box math_fraction(Math_Context *ctx, const Math_Node *node, u8 style)
{
    if (node->variant != 0) {
        style = (u8) (node->variant - 1);
    }
    bool display = math_display(style);
    Math_Box num = math_list(ctx, &node->body, math_style_num(style), MATH_CLASS_NONE);
    Math_Box den = math_list(ctx, &node->body2, math_style_den(style), MATH_CLASS_NONE);
    f32 axis = math_k(ctx, FONT_MATH_AXIS_HEIGHT, style);
    f32 thickness = node->binom ? 0.0f : math_k(ctx, FONT_MATH_FRACTION_RULE_THICKNESS, style);
    f32 shift_up = 0.0f;
    f32 shift_down = 0.0f;
    if (!node->binom) {
        shift_up = math_k(ctx,
                          display ? FONT_MATH_FRACTION_NUMERATOR_DISPLAY_STYLE_SHIFT_UP
                                  : FONT_MATH_FRACTION_NUMERATOR_SHIFT_UP,
                          style);
        shift_down = math_k(ctx,
                            display ? FONT_MATH_FRACTION_DENOMINATOR_DISPLAY_STYLE_SHIFT_DOWN
                                    : FONT_MATH_FRACTION_DENOMINATOR_SHIFT_DOWN,
                            style);
        f32 gap_num = math_k(ctx,
                             display ? FONT_MATH_FRACTION_NUM_DISPLAY_STYLE_GAP_MIN
                                     : FONT_MATH_FRACTION_NUMERATOR_GAP_MIN,
                             style);
        f32 gap_den = math_k(ctx,
                             display ? FONT_MATH_FRACTION_DENOM_DISPLAY_STYLE_GAP_MIN
                                     : FONT_MATH_FRACTION_DENOMINATOR_GAP_MIN,
                             style);
        shift_up = MAX(shift_up, axis + thickness / 2.0f + gap_num + num.depth);
        shift_down = MAX(shift_down, den.height + gap_den - axis + thickness / 2.0f);
    } else {
        shift_up = math_k(ctx,
                          display ? FONT_MATH_STACK_TOP_DISPLAY_STYLE_SHIFT_UP
                                  : FONT_MATH_STACK_TOP_SHIFT_UP,
                          style);
        shift_down = math_k(ctx,
                            display ? FONT_MATH_STACK_BOTTOM_DISPLAY_STYLE_SHIFT_DOWN
                                    : FONT_MATH_STACK_BOTTOM_SHIFT_DOWN,
                            style);
        f32 gap_min = math_k(
            ctx, display ? FONT_MATH_STACK_DISPLAY_STYLE_GAP_MIN : FONT_MATH_STACK_GAP_MIN, style);
        f32 gap = (shift_up - num.depth) - (den.height - shift_down);
        if (gap < gap_min) {
            shift_up += (gap_min - gap) / 2.0f;
            shift_down += (gap_min - gap) / 2.0f;
        }
    }
    f32 inner = MAX(num.width, den.width);
    f32 side = node->binom ? 0.0f : MATH_NULL_DELIMITER_SPACE;
    math_shift(ctx, &num, side + (inner - num.width) / 2.0f, shift_up);
    math_shift(ctx, &den, side + (inner - den.width) / 2.0f, -shift_down);
    if (!node->binom) {
        math_emit_rect(ctx, side, axis - thickness / 2.0f, inner, thickness);
    }
    Math_Box box = {
        .width = inner + 2.0f * side,
        .height = MAX(shift_up + num.height, axis + thickness / 2.0f),
        .depth = MAX(shift_down + den.depth, thickness / 2.0f - axis),
        .begin = num.begin,
        .end = ctx->item_count,
    };
    if (node->binom) {
        f32 target = (display ? MATH_DELIM1 : MATH_DELIM2) * math_scale(ctx, style);
        box = math_fence(ctx, box, '(', ')', target, style);
    }
    return box;
}

// Radical (regra 11), com o índice opcional (\sqrt[n]).
static Math_Box math_radical(Math_Context *ctx, const Math_Node *node, u8 style)
{
    f32 scale = math_scale(ctx, style);
    Math_Box body = math_list(ctx, &node->body, math_cramp(style), MATH_CLASS_NONE);
    f32 thickness = math_k(ctx, FONT_MATH_RADICAL_RULE_THICKNESS, style);
    f32 gap = math_k(ctx,
                     math_display(style) ? FONT_MATH_RADICAL_DISPLAY_STYLE_VERTICAL_GAP
                                         : FONT_MATH_RADICAL_VERTICAL_GAP,
                     style);
    f32 target = body.height + body.depth + gap + thickness;
    Math_Box sign =
        math_stretch(ctx, font_glyph_index(ctx->face, 0x221A), target, scale, true, MATH_FIT_COVER);
    f32 excess = sign.height + sign.depth - target;
    if (excess > 0.0f) {
        gap += excess / 2.0f; // o que sobra do sinal se divide acima e abaixo do radicando
    }
    f32 rule_bottom = body.height + gap;
    f32 sign_shift = rule_bottom + thickness - sign.height; // topo do sinal no topo do traço
    f32 height = rule_bottom + thickness + math_k(ctx, FONT_MATH_RADICAL_EXTRA_ASCENDER, style);

    f32 x = 0.0f;
    Math_Box degree = math_empty(ctx);
    if (node->body2.first != nullptr) {
        degree = math_list(ctx, &node->body2, MATH_STYLE_SS, MATH_CLASS_NONE);
        f32 before = math_k(ctx, FONT_MATH_RADICAL_KERN_BEFORE_DEGREE, style);
        f32 after = math_k(ctx, FONT_MATH_RADICAL_KERN_AFTER_DEGREE, style);
        f32 raise = ctx->constants[FONT_MATH_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT] / 100.0f *
                    (sign.height + sign.depth);
        f32 degree_shift = sign_shift - sign.depth + raise + degree.depth;
        math_shift(ctx, &degree, before, degree_shift);
        height = MAX(height, degree_shift + degree.height);
        x = MAX(before + degree.width + after, 0.0f);
    }
    math_shift(ctx, &sign, x, sign_shift);
    math_shift(ctx, &body, x + sign.width, 0.0f);
    math_emit_rect(ctx, x + sign.width, rule_bottom, body.width, thickness);
    return (Math_Box) {
        .width = x + sign.width + body.width,
        .height = height,
        .depth = MAX(body.depth, MAX(sign.depth - sign_shift, degree.depth)),
        .begin = body.begin,
        .end = ctx->item_count,
    };
}

// Acentos (regra 12), sobrelinha e sublinha (regras 9 e 10) e chaves horizontais.
static Math_Box math_accent(Math_Context *ctx, const Math_Node *node, u8 style)
{
    f32 scale = math_scale(ctx, style);
    Math_AccentKind kind = node->variant;
    bool over = kind != MATH_ACCENT_UNDERLINE && kind != MATH_ACCENT_UNDERBRACE;
    Math_Box body = math_list(ctx, &node->body, over ? math_cramp(style) : style, MATH_CLASS_NONE);
    Math_Box box = body;
    box.glyph = 0;
    box.is_char = false;
    box.italic = 0.0f;

    if (kind == MATH_ACCENT_OVERLINE || kind == MATH_ACCENT_UNDERLINE) {
        f32 gap = math_k(
            ctx, over ? FONT_MATH_OVERBAR_VERTICAL_GAP : FONT_MATH_UNDERBAR_VERTICAL_GAP, style);
        f32 thickness =
            math_k(ctx, over ? FONT_MATH_OVERBAR_RULE_THICKNESS : FONT_MATH_UNDERBAR_RULE_THICKNESS,
                   style);
        f32 extra = math_k(
            ctx, over ? FONT_MATH_OVERBAR_EXTRA_ASCENDER : FONT_MATH_UNDERBAR_EXTRA_DESCENDER,
            style);
        if (over) {
            math_emit_rect(ctx, 0.0f, body.height + gap, body.width, thickness);
            box.height = body.height + gap + thickness + extra;
        } else {
            math_emit_rect(ctx, 0.0f, -(body.depth + gap + thickness), body.width, thickness);
            box.depth = body.depth + gap + thickness + extra;
        }
        box.end = ctx->item_count;
        return box;
    }

    u32 glyph = font_glyph_index(ctx->face, node->codepoint);
    if (kind == MATH_ACCENT_OVERBRACE || kind == MATH_ACCENT_UNDERBRACE) {
        Math_Box brace = math_stretch(ctx, glyph, body.width, scale, false, MATH_FIT_COVER);
        // A folga dos limites (0,135 em no STIX): a StretchStackGap da fonte (0,068 em) deixa a
        // chave encostada na base, bem mais perto que no LaTeX (3 pt).
        f32 gap = math_k(ctx, over ? FONT_MATH_UPPER_LIMIT_GAP_MIN : FONT_MATH_LOWER_LIMIT_GAP_MIN,
                         style);
        f32 shift = over ? body.height + gap + brace.depth : -(body.depth + gap + brace.height);
        f32 width = MAX(body.width, brace.width);
        math_shift(ctx, &body, (width - body.width) / 2.0f, 0.0f);
        math_shift(ctx, &brace, (width - brace.width) / 2.0f, shift);
        box.width = width;
        if (over) {
            box.height = shift + brace.height;
        } else {
            box.depth = brace.depth - shift;
        }
        box.end = ctx->item_count;
        return box;
    }

    Math_Fit fit = kind == MATH_ACCENT_ARROW ? MATH_FIT_COVER : MATH_FIT_WITHIN;
    Math_Box accent = kind == MATH_ACCENT_ARROW || node->wide
                          ? math_stretch(ctx, glyph, body.width, scale, false, fit)
                          : math_glyph_raw(ctx, glyph, scale);
    // Encaixe: o ponto de acento da base (de um caractere sozinho) sobre o do acento; na falta
    // deles, os meios (do avanço da base e da tinta do acento, que nos combinantes fica à
    // esquerda da origem).
    f32 base_attach = body.width / 2.0f;
    if (body.glyph != 0) {
        f32 attach = 0.0f;
        if (font_math_top_accent(ctx->face, body.glyph, scale, &attach)) {
            base_attach = attach;
        }
    }
    f32 accent_attach = accent.width / 2.0f;
    if (accent.glyph != 0) {
        Font_GlyphBox ink = font_glyph_box(ctx->face, accent.glyph, scale);
        accent_attach = (ink.x_min + ink.x_max) / 2.0f;
        f32 attach = 0.0f;
        if (font_math_top_accent(ctx->face, accent.glyph, scale, &attach)) {
            accent_attach = attach;
        }
    }
    // Os acentos da fonte ficam na altura certa sobre uma letra minúscula; acima de
    // AccentBaseHeight, sobem o que a base passar dela.
    f32 rise = MAX(body.height - math_k(ctx, FONT_MATH_ACCENT_BASE_HEIGHT, style), 0.0f);
    math_shift(ctx, &accent, base_attach - accent_attach, rise);
    box.height = MAX(body.height, rise + accent.height);
    box.end = ctx->item_count;
    return box;
}

// Ambientes: células numa grade, linhas com altura mínima de um \strut, a grade centrada no eixo
// (o \vcenter do LaTeX) e os delimitadores do ambiente em volta.
static Math_Box math_array(Math_Context *ctx, const Math_Node *node, u8 style)
{
    const Math_Array *array = node->array;
    Math_ArrayKind kind = node->variant;
    bool align = kind == MATH_ARRAY_ALIGNED;
    bool gather = kind == MATH_ARRAY_GATHERED;
    u8 cell_style = align || gather ? MATH_STYLE_D : MATH_STYLE_T;
    // \arraystretch (1,2 no cases) × \baselineskip de 12 pt, 70 % acima e 30 % abaixo; o \jot de
    // 3 pt entre as linhas do aligned e do gathered; entre colunas, 2\arraycolsep (o cases usa
    // \quad, que dá o mesmo) e, no aligned, 2 em entre os pares de colunas.
    f32 stretch = kind == MATH_ARRAY_CASES ? 1.2f : 1.0f;
    f32 strut_height = 0.84f * stretch;
    f32 strut_depth = 0.36f * stretch;
    f32 jot = align || gather ? 0.3f : 0.0f;

    u32 rows = array->rows;
    u32 cols = array->cols;
    Math_Box *cells = PUSH_ARRAY(ctx->arena, Math_Box, (u64) rows * cols);
    f32 *widths = PUSH_ARRAY(ctx->arena, f32, cols);
    f32 *heights = PUSH_ARRAY(ctx->arena, f32, rows);
    f32 *depths = PUSH_ARRAY(ctx->arena, f32, rows);
    u32 begin = ctx->item_count;
    for (u32 r = 0; r < rows; r++) {
        heights[r] = strut_height;
        depths[r] = strut_depth;
        for (u32 c = 0; c < cols; c++) {
            Math_Class leading = align && c % 2 == 1 ? MATH_ORD : MATH_CLASS_NONE;
            Math_Box *cell = &cells[r * cols + c];
            *cell = math_list(ctx, &array->cells[r * cols + c], cell_style, leading);
            widths[c] = MAX(widths[c], cell->width);
            heights[r] = MAX(heights[r], cell->height);
            depths[r] = MAX(depths[r], cell->depth);
        }
    }
    f32 total = 0.0f;
    for (u32 r = 0; r < rows; r++) {
        total += heights[r] + depths[r] + (r + 1 < rows ? jot + array->row_gaps[r] : 0.0f);
    }
    f32 top = math_k(ctx, FONT_MATH_AXIS_HEIGHT, style) + total / 2.0f;
    f32 y = top;
    f32 width = 0.0f;
    for (u32 r = 0; r < rows; r++) {
        y -= heights[r];
        f32 x = 0.0f;
        for (u32 c = 0; c < cols; c++) {
            if (c > 0) {
                x += align ? (c % 2 == 0 ? 2.0f : 0.0f) : 1.0f;
            }
            Math_Box *cell = &cells[r * cols + c];
            f32 room = widths[c] - cell->width;
            bool left = kind == MATH_ARRAY_CASES || (align && c % 2 == 1);
            bool right = align && c % 2 == 0;
            math_shift(ctx, cell, x + (left ? 0.0f : (right ? room : room / 2.0f)), y);
            x += widths[c];
        }
        width = x;
        y -= depths[r] + (r + 1 < rows ? jot + array->row_gaps[r] : 0.0f);
    }
    Math_Box box = {
        .width = width,
        .height = top,
        .depth = total - top,
        .begin = begin,
        .end = ctx->item_count,
    };

    static const u32 fences[MATH_ARRAY_GATHERED + 1][2] = {
        [MATH_ARRAY_PMATRIX] = {'(', ')'},        [MATH_ARRAY_BMATRIX] = {'[', ']'},
        [MATH_ARRAY_BBMATRIX] = {'{', '}'},       [MATH_ARRAY_VMATRIX] = {'|', '|'},
        [MATH_ARRAY_VVMATRIX] = {0x2016, 0x2016}, [MATH_ARRAY_CASES] = {'{', 0},
    };
    if (fences[kind][0] != 0) {
        f32 target = math_fence_target(ctx, box.height, box.depth, style);
        box = math_fence(ctx, box, fences[kind][0], fences[kind][1], target, style);
    }
    return box;
}

// O núcleo de um átomo, sem os índices.
static Math_Box math_nucleus(Math_Context *ctx, const Math_Node *node, u8 style)
{
    f32 scale = math_scale(ctx, style);
    switch (node->kind) {
    case MATH_NODE_SYMBOL: {
        u32 glyph = font_glyph_index(ctx->face, node->codepoint);
        if (node->cls == MATH_OP) {
            return math_large_op(ctx, glyph, style);
        }
        Math_Box box = math_clamp(math_glyph_raw(ctx, glyph, scale));
        box.italic = font_math_italic_correction(ctx->face, glyph, scale);
        box.is_char = true;
        return box;
    }
    case MATH_NODE_GROUP:
    case MATH_NODE_LEFTRIGHT: {
        Math_Box box = math_list(ctx, &node->body, style, MATH_CLASS_NONE);
        box.glyph = 0;
        return box;
    }
    case MATH_NODE_TEXT:
        return math_text(ctx, node->text, scale);
    case MATH_NODE_FRAC:
        return math_fraction(ctx, node, style);
    case MATH_NODE_RADICAL:
        return math_radical(ctx, node, style);
    case MATH_NODE_ACCENT:
        return math_accent(ctx, node, style);
    case MATH_NODE_DELIM: {
        // \big..\Bigg: as alturas do KaTeX (1,2 a 3 em), com o \delimiterfactor.
        static const f32 sizes[] = {0.0f, 1.2f, 1.8f, 2.4f, 3.0f};
        f32 target = sizes[node->variant] * MATH_DELIMITER_FACTOR * scale;
        return math_delimiter(ctx, node->codepoint, target, style);
    }
    case MATH_NODE_ARRAY:
        return math_array(ctx, node, style);
    case MATH_NODE_SPACE:
    case MATH_NODE_STYLE:
        break;
    }
    return math_empty(ctx);
}

static Math_Box math_atom(Math_Context *ctx, const Math_Node *node, u8 style)
{
    ctx->offset = node->offset;
    Math_Box nucleus = math_nucleus(ctx, node, style);
    bool has_scripts = node->sup != nullptr || node->sub != nullptr;
    bool limits =
        node->limits == MATH_LIMITS_YES ||
        (node->cls == MATH_OP && node->limits == MATH_LIMITS_DEFAULT && math_display(style));
    if (has_scripts && limits) {
        return math_limits(ctx, nucleus, node, style);
    }
    if (has_scripts) {
        return math_scripts(ctx, nucleus, node, style);
    }
    if (nucleus.is_char && node->cls != MATH_OP) {
        nucleus.width += nucleus.italic; // a correção itálica depois de um caractere (regra 17)
    }
    return nucleus;
}

// ---- Entrada -------------------------------------------------------------------------------

Math_Layout math_layout(Arena *arena, const Font_Face *face, Str8 latex, bool display)
{
    ASSERT(arena != nullptr && face != nullptr);
    Math_Layout result = {0};
    if (!font_math_present(face)) {
        result.error = str8_copy(arena, S8("a fonte não tem a tabela MATH"));
        return result;
    }
    if (latex.len > MATH_MAX_INPUT) {
        result.error = str8_fmt(arena, "fórmula longa demais (mais de %u bytes)", MATH_MAX_INPUT);
        return result;
    }
    TempArena scratch = scratch_begin(&arena, 1);
    Math_Parser parser = {.arena = scratch.arena, .text = latex};
    Math_List list = math_parse(&parser);
    if (parser.failed) {
        result.error = str8_copy(arena, str8_cstr(parser.error));
        result.error_offset = parser.error_offset;
        scratch_end(scratch);
        return result;
    }

    Math_Context ctx = {
        .face = face,
        .arena = scratch.arena,
        .item_capacity = 256,
        .min_overlap = font_math_min_connector_overlap(face, 1.0f),
    };
    ctx.items = PUSH_ARRAY_NO_ZERO(scratch.arena, Math_Item, ctx.item_capacity);
    for (u32 i = 0; i < FONT_MATH_CONSTANT_COUNT; i++) {
        ctx.constants[i] = font_math_constant(face, (Font_MathConstant) i, 1.0f);
    }
    // Escalas dos índices: as porcentagens da fonte (70 e 55 % no STIX), com limites sãos
    // contra uma fonte malformada.
    f32 script = ctx.constants[FONT_MATH_SCRIPT_PERCENT_SCALE_DOWN] / 100.0f;
    f32 script_script = ctx.constants[FONT_MATH_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN] / 100.0f;
    script = script >= 0.2f && script <= 1.0f ? script : 0.7f;
    script_script = script_script >= 0.2f && script_script <= 1.0f ? script_script : 0.5f;
    // shortcut: os índices usam os glifos normais reduzidos, sem as variantes de índice da GSUB
    // (recurso ssty, traços mais grossos) nem os acentos achatados (flac); a fonte recortada nem
    // as leva. Resolver se os índices parecerem finos demais ao lado do texto das notas.
    ctx.scales[0] = ctx.scales[1] = 1.0f;
    ctx.scales[2] = script;
    ctx.scales[3] = script_script;

    Math_Box box = math_list(&ctx, &list, display ? MATH_STYLE_D : MATH_STYLE_T, MATH_CLASS_NONE);
    if (ctx.overflow) {
        result.error =
            str8_fmt(arena, "fórmula grande demais para desenhar (mais de %u glifos e traços)",
                     MATH_MAX_ITEMS);
        result.error_offset = MIN(ctx.overflow_offset, (u32) latex.len);
        scratch_end(scratch);
        return result;
    }

    u32 glyph_count = 0;
    for (u32 i = 0; i < ctx.item_count; i++) {
        glyph_count += ctx.items[i].kind != MATH_ITEM_RECT ? 1u : 0u;
    }
    result.width = box.width;
    result.height = box.height;
    result.depth = box.depth;
    result.glyphs = PUSH_ARRAY_NO_ZERO(arena, Math_Glyph, glyph_count);
    result.rects = PUSH_ARRAY_NO_ZERO(arena, Math_Rect, ctx.item_count - glyph_count);
    for (u32 i = 0; i < ctx.item_count; i++) {
        const Math_Item *item = &ctx.items[i];
        if (item->kind != MATH_ITEM_RECT) {
            bool vertical = item->kind == MATH_ITEM_PART_V;
            result.glyphs[result.glyph_count++] = (Math_Glyph) {
                .glyph = item->glyph,
                .x = item->x,
                .y = -item->y,
                .size = item->a,
                .clip_from = vertical ? -item->clip_to : item->clip_from,
                .clip_to = vertical ? -item->clip_from : item->clip_to,
                .clip_vertical = vertical,
            };
        } else {
            result.rects[result.rect_count++] = (Math_Rect) {
                .x = item->x,
                .y = -(item->y + item->b),
                .width = item->a,
                .height = item->b,
            };
        }
    }
    scratch_end(scratch);
    return result;
}
