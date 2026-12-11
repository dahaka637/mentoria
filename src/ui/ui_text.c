// ui_text.c — texto e ícones. Cada ui_text vira uma folha cujo texto é "shapeado" uma única vez por
// quadro (font_shape na arena do quadro); o mesmo Font_Run serve à medição (passo 1), à quebra
// de linhas (passo 3) e ao desenho.
//
// Quebra: '\n' sempre quebra (parágrafos). Com UI_WRAP_WORDS, as oportunidades de quebra ficam
// depois dos espaços (U+0020); os espaços do fim da linha não contam na largura nem são
// desenhados; palavra maior que a linha quebra entre glifos. Sem quebra automática, a linha que
// não cabe é cortada com "…" se o estilo pedir.
//
// Larguras de trechos são sempre medidas da mesma forma (fim do último glifo visível menos a
// origem do primeiro), para que um texto posto na própria largura natural nunca quebre.

#define UI_ELLIPSIS_CODEPOINT 0x2026u // "…"

static bool ui_glyph_is_space(const Font_Glyph *glyph) { return glyph->codepoint == 0x20u; }

static f32 ui_glyph_right(const Font_Glyph *glyph) { return glyph->x + glyph->advance; }

// Fim de [begin, end) sem os espaços do fim.
static u32 ui_text_visible_end(const Font_Run *run, u32 begin, u32 end)
{
    while (end > begin && ui_glyph_is_space(&run->glyphs[end - 1])) {
        end--;
    }
    return end;
}

// Largura de [begin, end) contada da origem do primeiro glifo ao fim do último (0 se vazio).
static f32 ui_text_span(const Font_Run *run, u32 begin, u32 end)
{
    return end > begin ? ui_glyph_right(&run->glyphs[end - 1]) - run->glyphs[begin].x : 0.0f;
}

// Maior trecho do parágrafo [begin, end) que a quebra por palavras não divide: cada palavra; a
// primeira inclui os espaços do começo do parágrafo, que não oferecem quebra.
static f32 ui_text_longest_word(const Font_Run *run, u32 begin, u32 end)
{
    f32 longest = 0.0f;
    u32 i = begin;
    bool first = true;
    for (;;) {
        while (i < end && ui_glyph_is_space(&run->glyphs[i])) {
            i++;
        }
        if (i == end) {
            return longest;
        }
        u32 word_begin = first ? begin : i;
        while (i < end && !ui_glyph_is_space(&run->glyphs[i])) {
            i++;
        }
        longest = MAX(longest, ui_text_span(run, word_begin, i));
        first = false;
    }
}

// Parágrafos (trechos separados por '\n'), largura natural e largura mínima.
static void ui_text_measure(Arena *arena, UI_TextBlock *block, Str8 text)
{
    const Font_Run *run = &block->run;
    u32 newline_count = 0;
    for (u64 i = 0; i < text.len; i++) {
        if (text.data[i] == '\n') {
            newline_count++;
        }
    }
    ASSERT(newline_count < UINT32_MAX);
    block->paragraph_count = newline_count + 1;
    block->paragraph_end = PUSH_ARRAY_NO_ZERO(arena, u32, block->paragraph_count);

    // Os controles não geram glifo: um '\n' entre os bytes de dois glifos termina o parágrafo
    // no segundo. ('\n' nunca faz parte da sequência UTF-8 de um glifo.)
    u32 paragraph = 0;
    if (newline_count > 0) {
        u64 scanned = 0;
        for (u32 g = 0; g <= run->count; g++) {
            u64 limit = g < run->count ? run->glyphs[g].byte_offset : text.len;
            for (; scanned < limit; scanned++) {
                if (text.data[scanned] == '\n') {
                    block->paragraph_end[paragraph++] = g;
                }
            }
        }
    }
    block->paragraph_end[paragraph++] = run->count;
    ASSERT(paragraph == block->paragraph_count);
    if (block->style != nullptr) {
        // O texto rico: o byte em que cada parágrafo começa e o estilo dele (o do primeiro à
        // parte; o de cada outro no '\n' que o abre).
        block->paragraph_byte = PUSH_ARRAY_NO_ZERO(arena, u32, block->paragraph_count);
        block->paragraph_style = PUSH_ARRAY_NO_ZERO(arena, u8, block->paragraph_count);
        block->paragraph_byte[0] = 0;
        block->paragraph_style[0] = block->first_paragraph;
        u32 p = 1;
        for (u64 i = 0; i < text.len && p < block->paragraph_count; i++) {
            if (text.data[i] == '\n') {
                block->paragraph_byte[p] = (u32) i + 1;
                block->paragraph_style[p] = block->style[i] & UI_RICH_PARAGRAPH;
                p++;
            }
        }
    }

    f32 natural = 0.0f;
    f32 longest_word = 0.0f;
    u32 begin = 0;
    for (u32 p = 0; p < block->paragraph_count; p++) {
        u32 end = block->paragraph_end[p];
        f32 indent = block->style != nullptr && (block->paragraph_style[p] & UI_RICH_INDENT) != 0
                         ? block->indent_px
                         : 0.0f;
        natural =
            MAX(natural, indent + ui_text_span(run, begin, ui_text_visible_end(run, begin, end)));
        if (block->wrap == UI_WRAP_WORDS) {
            longest_word = MAX(longest_word, ui_text_longest_word(run, begin, end));
        }
        begin = end;
    }
    block->natural_width = natural;
    if (block->wrap == UI_WRAP_WORDS) {
        block->min_width = longest_word;
    } else if (block->ellipsis) {
        block->min_width = MIN(natural, block->ellipsis_width);
    } else {
        block->min_width = natural;
    }
}

// ---- Texto moldado entre quadros ---------------------------------------------------------------
//
// font_shape (com o kerning da GPOS) é o que mais pesa na construção de uma tela de texto, e o
// mesmo texto, na mesma face e no mesmo tamanho, sai igual a cada quadro (a moldagem é uma função
// só deles). O cache guarda os runs em duas gerações: a deste quadro e a do anterior. O texto
// pedido agora que estava no quadro anterior é copiado para a geração nova (os glifos, sem moldar
// de novo); o que nenhum quadro pediu some quando a geração dele é zerada, dois quadros depois (a
// mesma regra das tabelas por id). A memória fica em duas vezes o texto de um quadro, e o run
// devolvido vale até o fim do quadro seguinte (o desenho e o layout só o usam no próprio).

#define UI_SHAPE_MIN_BUCKETS 256u

// Começa a geração do quadro: a de dois quadros atrás vira a nova (zerada), com a tabela
// dimensionada pelo que o quadro anterior guardou.
static void ui_shape_begin(UI_State *ui)
{
    u32 previous = ui->shapes[ui->shape_now].count;
    ui->shape_now ^= 1u;
    UI_ShapeGeneration *now = &ui->shapes[ui->shape_now];
    if (now->arena == nullptr) {
        now->arena = arena_create(MB(1));
    }
    arena_clear(now->arena);
    u32 buckets = UI_SHAPE_MIN_BUCKETS;
    while (buckets < 2u * previous && buckets < (1u << 24u)) {
        buckets *= 2u;
    }
    now->buckets = PUSH_ARRAY(now->arena, UI_ShapeEntry *, buckets);
    now->bucket_count = buckets;
    now->count = 0;
    ui->shape_hits = 0;
    ui->shape_misses = 0;
}

static u64 ui_shape_hash(const Font_Face *font, f32 size_px, Str8 text)
{
    u32 bits;
    memcpy(&bits, &size_px, sizeof(bits));
    return hash_str8(text, hash_u64((u64) (uintptr_t) font ^ ((u64) bits << 32u)));
}

static UI_ShapeEntry *ui_shape_find(const UI_ShapeGeneration *generation, u64 hash,
                                    const Font_Face *font, f32 size_px, Str8 text)
{
    if (generation->buckets == nullptr) {
        return nullptr;
    }
    UI_ShapeEntry *entry = generation->buckets[hash & (generation->bucket_count - 1u)];
    for (; entry != nullptr; entry = entry->next) {
        if (entry->hash == hash && entry->font == font && entry->size_px == size_px &&
            str8_equal(entry->text, text)) {
            return entry;
        }
    }
    return nullptr;
}

// O run de `text` em `font` e `size_px` px: o mesmo que font_shape devolveria, guardado.
static Font_Run ui_text_shape(UI_State *ui, const Font_Face *font, f32 size_px, Str8 text)
{
    u64 hash = ui_shape_hash(font, size_px, text);
    UI_ShapeGeneration *now = &ui->shapes[ui->shape_now];
    UI_ShapeEntry *found = ui_shape_find(now, hash, font, size_px, text);
    if (found != nullptr) {
        ui->shape_hits++;
        return found->run;
    }
    const UI_ShapeEntry *old =
        ui_shape_find(&ui->shapes[ui->shape_now ^ 1u], hash, font, size_px, text);
    Font_Run run = {0};
    if (old != nullptr) {
        ui->shape_hits++;
        run = old->run;
        if (run.count > 0) { // o texto vazio não tem glifos (nem ponteiro)
            run.glyphs = PUSH_ARRAY_NO_ZERO(now->arena, Font_Glyph, run.count);
            memcpy(run.glyphs, old->run.glyphs, sizeof(Font_Glyph) * run.count);
        }
    } else {
        ui->shape_misses++;
        run = font_shape(now->arena, font, size_px, text);
    }
    UI_ShapeEntry *entry = PUSH_STRUCT(now->arena, UI_ShapeEntry);
    *entry = (UI_ShapeEntry) {
        .hash = hash,
        .font = font,
        .size_px = size_px,
        .text = str8_copy(now->arena, text),
        .run = run,
    };
    UI_ShapeEntry **bucket = &now->buckets[hash & (now->bucket_count - 1u)];
    entry->next = *bucket;
    *bucket = entry;
    now->count++;
    return run;
}

// O bloco de um texto no estilo `style`, ainda sem os glifos: as métricas da linha e as
// reticências.
static UI_TextBlock *ui_text_block_new(UI_State *ui, const UI_TextStyle *style)
{
    ASSERT(ui != nullptr && style != nullptr && style->font != nullptr);
    ASSERT(style->size > 0.0f && isfinite(style->size));
    ASSERT(style->line_height >= 0.0f && isfinite(style->line_height));
    ASSERT(style->align <= UI_ALIGN_END && style->wrap <= UI_WRAP_WORDS);
    UI_TextBlock *block = PUSH_STRUCT(ui->frame_arena, UI_TextBlock);
    block->font = style->font;
    block->size_px = style->size * ui->scale;
    block->color = style->color;
    block->align = style->align;
    block->wrap = style->wrap;
    block->ellipsis = style->ellipsis && style->wrap == UI_WRAP_NONE;

    // Entrelinha como no CSS: a sobra (line_gap e o multiplicador) se divide acima e abaixo.
    Font_VMetrics metrics = font_vmetrics(style->font, block->size_px);
    f32 multiplier = style->line_height > 0.0f ? style->line_height : 1.0f;
    block->line_height = metrics.line_height * multiplier;
    block->baseline =
        (block->line_height - (metrics.ascent + metrics.descent)) * 0.5f + metrics.ascent;

    if (block->ellipsis) {
        // shortcut: fonte sem U+2026 mostra o .notdef no corte; resolver (trocando por "...")
        // se o app passar a usar uma fonte além do Inter, que tem o glifo.
        block->ellipsis_glyph = font_glyph_index(style->font, UI_ELLIPSIS_CODEPOINT);
        block->ellipsis_width =
            font_glyph_advance(style->font, block->ellipsis_glyph, block->size_px);
    }
    return block;
}

// Texto shapeado e medido (sem nó): o de ui_text e o que um campo usa para mapear o mouse.
static UI_TextBlock *ui_text_block(UI_State *ui, Str8 text, const UI_TextStyle *style)
{
    UI_TextBlock *block = ui_text_block_new(ui, style);
    block->run = ui_text_shape(ui, style->font, block->size_px, text);
    ui_text_measure(ui->frame_arena, block, text);
    ui_semantic_text(ui, block, text);
    return block;
}

// A face de um caractere com as marcas `marks` (o índice das faces é o par negrito e itálico).
static const Font_Face *ui_text_face(const UI_TextBlock *block, u8 marks)
{
    return block->faces[marks & (u8) (UI_RICH_BOLD | UI_RICH_ITALIC)];
}

// As chamadas de `rich` no bloco: cada uma no glifo antes do byte dela, e a largura delas (as
// folgas, os números, as vírgulas) somada ao avanço desse glifo; os glifos seguintes andam junto.
// Devolve quanto o texto cresceu (px).
static f32 ui_text_refs_place(UI_State *ui, UI_TextBlock *block, Font_Glyph *glyphs, u32 total,
                              const UI_RichText *rich)
{
    const UI_TextRefStyle *rs = rich->ref_style;
    ASSERT(rs != nullptr && rs->font != nullptr && rs->size > 0.0f && isfinite(rs->size));
    Arena *arena = ui->frame_arena;
    u32 n = rich->ref_count;
    block->refs = rich->refs;
    block->ref_count = n;
    block->ref_glyph = PUSH_ARRAY_NO_ZERO(arena, u32, n);
    block->ref_runs = PUSH_ARRAY_NO_ZERO(arena, Font_Run, n);
    block->glyph_slot = PUSH_ARRAY(arena, f32, MAX(total, 1u));
    block->ref_font = rs->font;
    block->ref_size_px = rs->size * ui->scale;
    block->ref_raise_px = ui_round(rs->raise * ui->scale);
    block->ref_before_px = MAX(0.0f, rs->before) * ui->scale;
    block->ref_comma_color = rs->comma;
    block->ref_comma = ui_text_shape(ui, rs->font, block->ref_size_px, S8(","));
    f32 after = MAX(0.0f, rs->after) * ui->scale;
    u32 g = 0;
    for (u32 r = 0; r < n; r++) {
        ASSERT((r == 0 || rich->refs[r].at >= rich->refs[r - 1].at) && "chamadas fora de ordem");
        block->ref_runs[r] = ui_text_shape(ui, rs->font, block->ref_size_px, rich->refs[r].label);
        while (g < total && glyphs[g].byte_offset < rich->refs[r].at) {
            g++;
        }
        u32 owner = g > 0 ? g - 1 : UINT32_MAX;
        block->ref_glyph[r] = owner;
        if (owner == UINT32_MAX) {
            continue;
        }
        bool first = r == 0 || block->ref_glyph[r - 1] != owner;
        block->glyph_slot[owner] += block->ref_runs[r].width +
                                    (first ? block->ref_before_px + after : block->ref_comma.width);
    }
    f32 shift = 0.0f;
    for (u32 i = 0; i < total; i++) {
        glyphs[i].x += shift;
        glyphs[i].advance += block->glyph_slot[i];
        shift += block->glyph_slot[i];
    }
    return shift;
}

// O avanço do glifo `g` sem a largura das chamadas depois dele (o trecho que o grifo e o
// sublinhado cobrem).
static f32 ui_text_glyph_ink_advance(const UI_TextBlock *block, u32 g)
{
    const Font_Glyph *glyph = &block->run.glyphs[g];
    return block->glyph_slot != nullptr ? glyph->advance - block->glyph_slot[g] : glyph->advance;
}

// O texto rico moldado e medido ("Texto rico", ui.h): cada trecho na face das marcas dele (o
// kerning não atravessa a troca de face), os glifos juntos num run só, com os bytes e as posições
// do texto inteiro, e as chamadas de `rich` (nullptr: nenhuma; os campos não as têm). `bytes`
// nullptr: tudo simples. Sempre quebra por palavras, sem reticências.
static UI_TextBlock *ui_text_block_rich(UI_State *ui, Str8 text, const UI_TextStyle *style,
                                        const u8 *bytes, u8 first_paragraph,
                                        const UI_RichText *rich)
{
    UI_TextBlock *block = ui_text_block_new(ui, style);
    block->wrap = UI_WRAP_WORDS;
    block->ellipsis = false;
    ui_semantic_text(ui, block, text);
    const Font_Face *bold = style->bold != nullptr ? style->bold : style->font;
    block->faces[0] = style->font;
    block->faces[UI_RICH_BOLD] = bold;
    block->faces[UI_RICH_ITALIC] = style->italic != nullptr ? style->italic : style->font;
    block->faces[UI_RICH_BOLD | UI_RICH_ITALIC] =
        style->bold_italic != nullptr ? style->bold_italic : bold;
    block->indent_px = MAX(0.0f, style->indent) * ui->scale;
    block->first_paragraph = first_paragraph & UI_RICH_PARAGRAPH;
    if (bytes == nullptr) {
        u8 *zero = PUSH_ARRAY(ui->frame_arena, u8, MAX(text.len, 1u));
        bytes = zero;
    }
    block->style = bytes;
    // Os trechos de uma face só: um caractere (não um '\n', não a continuação de outro) com outra
    // face começa um trecho novo.
    const u8 face_bits = UI_RICH_BOLD | UI_RICH_ITALIC;
    u32 segments = 0;
    u8 face = 0xFFu;
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == '\n' || (c & 0xC0u) == 0x80u) {
            continue;
        }
        if ((bytes[i] & face_bits) != face || segments == 0) {
            face = bytes[i] & face_bits;
            segments++;
        }
    }
    segments = MAX(segments, 1u);
    Font_Run *runs = PUSH_ARRAY(ui->frame_arena, Font_Run, segments);
    u32 *starts = PUSH_ARRAY(ui->frame_arena, u32, segments + 1u);
    u8 *faces = PUSH_ARRAY(ui->frame_arena, u8, segments);
    u32 n = 0;
    face = 0xFFu;
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == '\n' || (c & 0xC0u) == 0x80u) {
            continue;
        }
        if ((bytes[i] & face_bits) != face || n == 0) {
            face = bytes[i] & face_bits;
            starts[n] = n == 0 ? 0 : (u32) i; // o primeiro leva os '\n' do começo
            faces[n++] = face;
        }
    }
    if (n == 0) {
        starts[0] = 0;
        faces[0] = 0;
        n = 1;
    }
    starts[n] = (u32) text.len;
    u32 total = 0;
    for (u32 k = 0; k < n; k++) {
        Str8 part = str8_substr(text, starts[k], starts[k + 1]);
        runs[k] = ui_text_shape(ui, block->faces[faces[k]], block->size_px, part);
        total += runs[k].count;
    }
    Font_Glyph *glyphs = PUSH_ARRAY_NO_ZERO(ui->frame_arena, Font_Glyph, MAX(total, 1u));
    block->glyph_marks = PUSH_ARRAY_NO_ZERO(ui->frame_arena, u8, MAX(total, 1u));
    u32 g = 0;
    f32 pen = 0.0f;
    for (u32 k = 0; k < n; k++) {
        for (u32 j = 0; j < runs[k].count; j++) {
            Font_Glyph glyph = runs[k].glyphs[j];
            glyph.byte_offset += starts[k];
            glyph.x += pen;
            block->glyph_marks[g] = bytes[glyph.byte_offset] & UI_RICH_MARKS;
            glyphs[g++] = glyph;
        }
        pen += runs[k].width;
    }
    if (rich != nullptr && rich->refs != nullptr && rich->ref_count > 0 && total > 0) {
        pen += ui_text_refs_place(ui, block, glyphs, total, rich);
    }
    block->run = (Font_Run) {.glyphs = total > 0 ? glyphs : nullptr, .count = total, .width = pen};
    ui_text_measure(ui->frame_arena, block, text);
    return block;
}

// Folha de texto com o bloco já pronto, na lista dos textos que o passo 3 quebra.
static UI_Node *ui_text_node(UI_State *ui, UI_Id id, UI_TextBlock *block)
{
    UI_Node *node = ui_node_push(ui, id, 0);
    node->text = block;
    block->node = node;
    if (ui->last_text != nullptr) {
        ui->last_text->next = block;
    } else {
        ui->first_text = block;
    }
    ui->last_text = block;
    return node;
}

void ui_text(UI_State *ui, Str8 text, const UI_TextStyle *style)
{
    (void) ui_text_node(ui, 0, ui_text_block(ui, text, style));
}

static void ui_text_wrap(Arena *arena, UI_TextBlock *block, f32 width);

// O bloco de um texto rico de leitura, com as quebras e os grifos.
static UI_TextBlock *ui_rich_block(UI_State *ui, Str8 text, const UI_TextStyle *style,
                                   const UI_RichText *rich)
{
    UI_TextBlock *block =
        ui_text_block_rich(ui, text, style, rich->style, rich->first_paragraph, rich);
    block->breaks = rich->breaks;
    block->break_count = rich->breaks != nullptr ? rich->break_count : 0;
    block->marks = rich->marks;
    block->mark_count = rich->marks != nullptr ? rich->mark_count : 0;
    return block;
}

void ui_rich_text(UI_State *ui, UI_Id id, Str8 text, const UI_TextStyle *style,
                  const UI_RichText *rich)
{
    ASSERT(ui != nullptr && style != nullptr && rich != nullptr);
    UI_Node *node = ui_text_node(ui, id, ui_rich_block(ui, text, style, rich));
    node->axis[UI_AXIS_X].kind = UI_SIZE_GROW;
    node->axis[UI_AXIS_X].value = 1.0f;
}

i64 ui_rich_text_hit(UI_State *ui, UI_Id id, Str8 text, const UI_TextStyle *style,
                     const UI_RichText *rich, V2 point)
{
    ASSERT(ui != nullptr && style != nullptr && rich != nullptr);
    Rect rect = ui_rect(ui, id);
    if (rect_is_empty(rect) || !rect_contains(rect, point)) {
        return -1;
    }
    UI_TextBlock *block = ui_rich_block(ui, text, style, rich);
    ui_text_wrap(ui->frame_arena, block, rect_width(rect));
    f32 row = (point.y - rect.y0) / block->line_height;
    if (row < 0.0f || (u32) row >= block->line_count) {
        return -1;
    }
    const UI_TextLine *line = &block->lines[(u32) row];
    const Font_Glyph *glyphs = block->run.glyphs;
    f32 x = point.x - rect.x0;
    f32 origin = line->end > line->begin ? glyphs[line->begin].x : 0.0f;
    f32 extra = 0.0f;
    for (u32 g = line->begin; g < line->end; g++) {
        bool space = ui_glyph_is_space(&glyphs[g]);
        f32 left = line->x + glyphs[g].x - origin + extra;
        f32 width = glyphs[g].advance + (space ? line->gap : 0.0f);
        if (x >= left && x < left + width) {
            return glyphs[g].byte_offset;
        }
        extra += space ? line->gap : 0.0f;
    }
    return -1;
}

static f32 ui_text_ref_left(const UI_TextBlock *block, u32 l, u32 r);
static u32 ui_text_line_of_glyph(const UI_TextBlock *block, u32 g);

void ui_rich_text_ref_rects(UI_State *ui, Str8 text, const UI_TextStyle *style,
                            const UI_RichText *rich, f32 width, Rect *out)
{
    ASSERT(ui != nullptr && style != nullptr && rich != nullptr && width > 0.0f);
    for (u32 r = 0; r < rich->ref_count; r++) {
        out[r] = (Rect) {0};
    }
    if (rich->ref_count == 0) {
        return;
    }
    UI_TextBlock *block = ui_rich_block(ui, text, style, rich);
    ui_text_wrap(ui->frame_arena, block, ui_px(ui, width));
    f32 dp = 1.0f / ui->scale;
    for (u32 r = 0; r < block->ref_count; r++) {
        u32 g = block->ref_glyph[r];
        u32 l = g != UINT32_MAX ? ui_text_line_of_glyph(block, g) : UINT32_MAX;
        if (l == UINT32_MAX) {
            continue;
        }
        f32 left = block->lines[l].x + ui_text_ref_left(block, l, r);
        f32 top = (f32) l * block->line_height;
        out[r] = (Rect) {left * dp, top * dp, (left + block->ref_runs[r].width) * dp,
                         (top + block->line_height) * dp};
    }
}

// ---- Quebra de linhas (passo 3) ------------------------------------------------------------

static void ui_text_push_line(UI_TextBlock *block, u32 paragraph, u32 begin, u32 end, f32 width,
                              bool ellipsis)
{
    block->lines[block->line_count++] = (UI_TextLine) {
        .begin = begin, .end = end, .paragraph = paragraph, .width = width, .ellipsis = ellipsis};
}

// Quebra gulosa por palavras do parágrafo [begin, end), a primeira linha em `first_width` (o
// recuo do texto rico) e as outras em `width`. Cada linha avança pelo menos um glifo.
static void ui_text_wrap_words(UI_TextBlock *block, u32 paragraph, u32 begin, u32 end, f32 width,
                               f32 first_width)
{
    const Font_Run *run = &block->run;
    u32 start = begin;
    do {
        f32 limit = (start == begin ? first_width : width) + UI_LAYOUT_EPSILON;
        f32 origin = start < end ? run->glyphs[start].x : 0.0f;
        u32 line_end = start; // fim da última palavra que entrou
        u32 next = end;       // onde começa a linha seguinte
        u32 i = start;
        for (;;) {
            u32 word = i;
            while (word < end && ui_glyph_is_space(&run->glyphs[word])) {
                word++;
            }
            if (word == end) {
                break; // só espaços até o fim: ficam pendurados nesta linha
            }
            u32 word_end = word;
            while (word_end < end && !ui_glyph_is_space(&run->glyphs[word_end])) {
                word_end++;
            }
            if (line_end == start) {
                // Primeira palavra da linha: entra se couber; se não, quebra entre glifos,
                // sempre com pelo menos um glifo para a linha andar.
                u32 fit = word + 1;
                while (fit < word_end && ui_glyph_right(&run->glyphs[fit]) - origin <= limit) {
                    fit++;
                }
                line_end = fit;
                if (fit < word_end) {
                    next = fit;
                    break;
                }
            } else if (ui_glyph_right(&run->glyphs[word_end - 1]) - origin <= limit) {
                line_end = word_end;
            } else {
                next = word; // os espaços antes da palavra ficam no fim desta linha
                break;
            }
            i = word_end;
        }
        ui_text_push_line(block, paragraph, start, line_end, ui_text_span(run, start, line_end),
                          false);
        start = next;
    } while (start < end);
}

// Parágrafo [begin, end) numa linha só, cortado com "…" se não couber e o estilo pedir.
static void ui_text_wrap_none(UI_TextBlock *block, u32 paragraph, u32 begin, u32 end, f32 width)
{
    const Font_Run *run = &block->run;
    u32 visible_end = ui_text_visible_end(run, begin, end);
    f32 natural = ui_text_span(run, begin, visible_end);
    if (!block->ellipsis || visible_end == begin || natural <= width + UI_LAYOUT_EPSILON) {
        ui_text_push_line(block, paragraph, begin, visible_end, natural, false);
        return;
    }
    // Glifos que cabem antes das reticências; espaços logo antes delas ficam de fora.
    f32 room = width - block->ellipsis_width + UI_LAYOUT_EPSILON;
    f32 origin = run->glyphs[begin].x;
    u32 cut = begin;
    for (u32 i = begin; i < visible_end; i++) {
        if (ui_glyph_is_space(&run->glyphs[i])) {
            continue;
        }
        if (ui_glyph_right(&run->glyphs[i]) - origin > room) {
            break;
        }
        cut = i + 1;
    }
    ui_text_push_line(block, paragraph, begin, cut,
                      ui_text_span(run, begin, cut) + block->ellipsis_width, true);
}

// As linhas dadas do texto rico (UI_RichText.breaks): cada uma do byte dela ao da seguinte, e um
// '\n' sempre abre linha. Uma quebra que não corta nada (repetida, no começo ou no fim do
// parágrafo, fora de ordem) é ignorada: todo parágrafo tem ao menos uma linha, e nenhuma vazia
// sobra no fim dele.
static void ui_text_wrap_breaks(UI_TextBlock *block)
{
    const Font_Run *run = &block->run;
    u32 b = 0; // a próxima quebra dada
    u32 begin = 0;
    for (u32 p = 0; p < block->paragraph_count; p++) {
        u32 p_end = block->paragraph_end[p];
        u32 p_next = p + 1 < block->paragraph_count ? block->paragraph_byte[p + 1] : UINT32_MAX;
        u32 start = begin;
        for (;;) {
            u32 stop = p_end;
            while (b < block->break_count && block->breaks[b] < p_next) {
                u32 cut = block->breaks[b++];
                u32 at = start;
                while (at < p_end && run->glyphs[at].byte_offset < cut) {
                    at++;
                }
                if (at > start && at < p_end) {
                    stop = at;
                    break;
                }
            }
            u32 end = ui_text_visible_end(run, start, stop);
            ui_text_push_line(block, p, start, end, ui_text_span(run, start, end), false);
            start = stop;
            if (stop == p_end) {
                break;
            }
        }
        begin = p_end;
    }
}

// O lugar de cada linha do texto rico na largura `width`: o recuo da primeira linha do parágrafo,
// o alinhamento e, na justificada (menos a última linha do parágrafo), o que cada espaço entre as
// palavras ganha (até meio em: mais que isso, a linha fica no começo, sem abrir rios).
static void ui_text_place(UI_TextBlock *block, f32 width)
{
    const Font_Run *run = &block->run;
    for (u32 l = 0; l < block->line_count; l++) {
        UI_TextLine *line = &block->lines[l];
        u8 ps = block->paragraph_style[line->paragraph];
        bool first = l == 0 || block->lines[l - 1].paragraph != line->paragraph;
        bool last = l + 1 == block->line_count || block->lines[l + 1].paragraph != line->paragraph;
        f32 indent = first && (ps & UI_RICH_INDENT) != 0 ? block->indent_px : 0.0f;
        f32 free = width - indent - line->width;
        line->x = indent;
        line->gap = 0.0f;
        switch (ps & UI_RICH_ALIGN) {
        case UI_RICH_ALIGN_CENTER:
            line->x += MAX(0.0f, free * 0.5f);
            break;
        case UI_RICH_ALIGN_END:
            line->x += MAX(0.0f, free);
            break;
        case UI_RICH_ALIGN_JUSTIFY: {
            u32 spaces = 0;
            for (u32 g = line->begin; g < line->end; g++) {
                spaces += ui_glyph_is_space(&run->glyphs[g]);
            }
            if (!last && free > 0.0f && spaces > 0 &&
                free / (f32) spaces <= block->size_px * 0.5f) {
                line->gap = free / (f32) spaces;
            }
            break;
        }
        default:
            break;
        }
    }
}

static void ui_text_wrap(Arena *arena, UI_TextBlock *block, f32 width)
{
    // Por quebra de palavra cada linha tem pelo menos um glifo; parágrafos vazios, uma linha. As
    // quebras dadas somam uma linha cada.
    u32 capacity = block->paragraph_count + block->break_count;
    if (block->wrap == UI_WRAP_WORDS) {
        capacity += block->run.count;
    }
    block->lines = PUSH_ARRAY_NO_ZERO(arena, UI_TextLine, capacity);
    block->line_count = 0;
    if (block->style != nullptr && block->breaks != nullptr) {
        ui_text_wrap_breaks(block);
    } else {
        u32 begin = 0;
        for (u32 p = 0; p < block->paragraph_count; p++) {
            u32 end = block->paragraph_end[p];
            if (block->wrap == UI_WRAP_WORDS) {
                f32 first = width;
                if (block->style != nullptr && (block->paragraph_style[p] & UI_RICH_INDENT) != 0) {
                    first = MAX(1.0f, width - block->indent_px);
                }
                ui_text_wrap_words(block, p, begin, end, width, first);
            } else {
                ui_text_wrap_none(block, p, begin, end, width);
            }
            begin = end;
        }
    }
    ASSERT(block->line_count <= capacity);
    for (u32 l = 0; l < block->line_count; l++) {
        block->lines[l].x = 0.0f;
        block->lines[l].gap = 0.0f;
    }
    if (block->style != nullptr) {
        ui_text_place(block, width);
    }
}

// ---- Desenho ----------------------------------------------------------------------------

// Um glifo com a origem em (pen_x, baseline). x fracionário com subpixel: a posição é
// quantizada em 1/FONT_SUBPIXEL_STEPS px; baseline já é inteiro. Nada fora de `clip` é emitido.
static void ui_text_draw_glyph_as(const UI_State *ui, R_Frame *render, const Font_Face *face,
                                  f32 size_px, Color color, u32 glyph, f32 pen_x, f32 baseline,
                                  Rect clip)
{
    f32 steps = (f32) FONT_SUBPIXEL_STEPS;
    f32 quantized = floorf(pen_x * steps + 0.5f);
    f32 pixel = floorf(quantized / steps);
    u32 subpixel = (u32) (quantized - pixel * steps);
    Font_GlyphBitmap mask = font_cache_glyph(ui->font_cache, face, glyph, size_px, subpixel, color);
    if (mask.coverage == nullptr && mask.pixels == nullptr) {
        return;
    }
    i32 x = ui_i32(pixel) + mask.offset_x;
    i32 y = ui_i32(baseline) + mask.offset_y;
    bool outside = (f32) x >= clip.x1 || (f32) (x + mask.width) <= clip.x0 || (f32) y >= clip.y1 ||
                   (f32) (y + mask.height) <= clip.y0;
    if (!outside) {
        ui_draw_glyph(render, x, y, mask, color);
    }
}

void ui_draw_glyph(R_Frame *render, i32 x, i32 y, Font_GlyphBitmap glyph, Color color)
{
    ASSERT(render != nullptr);
    if (glyph.coverage != nullptr) {
        r_mask(render, x, y, glyph.coverage, glyph.width, glyph.height, glyph.stride, color);
        return;
    }
    if (glyph.pixels == nullptr || color_a(color) == 0) {
        return;
    }
    Bitmap image = {(u32 *) glyph.pixels, glyph.width, glyph.height, glyph.stride, glyph.id};
    bool faded = color_a(color) < 255;
    if (faded) {
        r_push_alpha(render, (f32) color_a(color) / 255.0f);
    }
    r_image(render, x, y, image, (R_Corners) {0}, false);
    if (faded) {
        r_pop_alpha(render);
    }
}

static void ui_text_draw_glyph(const UI_State *ui, R_Frame *render, const UI_TextBlock *block,
                               const Font_Face *face, u32 glyph, f32 pen_x, f32 baseline, Rect clip)
{
    ui_text_draw_glyph_as(ui, render, face, block->size_px, block->color, glyph, pen_x, baseline,
                          clip);
}

// Onde começa o número da chamada `r` na linha `l` dela, em px a partir do lugar da linha (o x do
// primeiro glifo dela mais line->x): depois do avanço do glifo, da folga e das chamadas anteriores
// do mesmo lugar (com as vírgulas).
static f32 ui_text_ref_left(const UI_TextBlock *block, u32 l, u32 r)
{
    const UI_TextLine *line = &block->lines[l];
    const Font_Glyph *glyphs = block->run.glyphs;
    u32 g = block->ref_glyph[r];
    f32 extra = 0.0f;
    for (u32 k = line->begin; k < g; k++) {
        extra += ui_glyph_is_space(&glyphs[k]) ? line->gap : 0.0f;
    }
    f32 left = glyphs[g].x - glyphs[line->begin].x + extra + ui_text_glyph_ink_advance(block, g) +
               block->ref_before_px;
    for (u32 q = r; q > 0 && block->ref_glyph[q - 1] == g; q--) {
        left += block->ref_runs[q - 1].width + block->ref_comma.width;
    }
    return left;
}

// A linha em que o glifo `g` está (UINT32_MAX: em nenhuma, um espaço pendurado no fim).
static u32 ui_text_line_of_glyph(const UI_TextBlock *block, u32 g)
{
    for (u32 l = 0; l < block->line_count; l++) {
        if (g >= block->lines[l].begin && g < block->lines[l].end) {
            return l;
        }
    }
    return UINT32_MAX;
}

// As chamadas da linha `l` (que começa em `x`, com a linha de base em `baseline`): os números
// sobrescritos na cor de cada uma, com a vírgula entre as do mesmo lugar.
static void ui_text_draw_refs(const UI_State *ui, R_Frame *render, const UI_TextBlock *block, u32 l,
                              f32 x, f32 baseline, Rect clip)
{
    const UI_TextLine *line = &block->lines[l];
    f32 raised = baseline - block->ref_raise_px;
    for (u32 r = 0; r < block->ref_count; r++) {
        u32 g = block->ref_glyph[r];
        if (g == UINT32_MAX || g < line->begin || g >= line->end) {
            continue;
        }
        f32 pen = x + ui_text_ref_left(block, l, r);
        if (r > 0 && block->ref_glyph[r - 1] == g) {
            for (u32 k = 0; k < block->ref_comma.count; k++) {
                const Font_Glyph *comma = &block->ref_comma.glyphs[k];
                ui_text_draw_glyph_as(ui, render, block->ref_font, block->ref_size_px,
                                      block->ref_comma_color, comma->glyph,
                                      pen - block->ref_comma.width + comma->x, raised, clip);
            }
        }
        const Font_Run *run = &block->ref_runs[r];
        for (u32 k = 0; k < run->count; k++) {
            ui_text_draw_glyph_as(ui, render, block->ref_font, block->ref_size_px,
                                  block->refs[r].color, run->glyphs[k].glyph,
                                  pen + run->glyphs[k].x, raised, clip);
        }
    }
}

// Os grifos do texto rico na linha `l`, que começa em `x` (px) com a linha de base em `baseline`
// e o topo em `top`: o fundo de cada um e o sublinhado, por baixo das letras.
static void ui_text_draw_marks(const UI_State *ui, R_Frame *render, const UI_TextBlock *block,
                               u32 l, f32 x, f32 top, f32 baseline)
{
    const UI_TextLine *line = &block->lines[l];
    const Font_Glyph *glyphs = block->run.glyphs;
    if (line->end <= line->begin) {
        return;
    }
    f32 origin = glyphs[line->begin].x;
    for (u32 m = 0; m < block->mark_count; m++) {
        const UI_TextMark *mark = &block->marks[m];
        f32 x0 = INFINITY;
        f32 x1 = -INFINITY;
        f32 extra = 0.0f;
        for (u32 g = line->begin; g < line->end; g++) {
            const Font_Glyph *glyph = &glyphs[g];
            bool space = ui_glyph_is_space(glyph);
            f32 left = x + glyph->x - origin + extra;
            f32 width = ui_text_glyph_ink_advance(block, g) + (space ? line->gap : 0.0f);
            if (glyph->byte_offset >= mark->begin && glyph->byte_offset < mark->end) {
                x0 = MIN(x0, left);
                x1 = MAX(x1, left + width);
            }
            extra += space ? line->gap : 0.0f;
        }
        if (x0 >= x1) {
            continue;
        }
        if (color_a(mark->fill) != 0) {
            f32 pad = ui_round(ui->scale * 2.0f);
            f32 radius = 3.0f * ui->scale;
            R_Box box = {
                .rect = {x0 - pad, top + block->line_height * 0.10f, x1 + pad,
                         top + block->line_height * 0.92f},
                .fill = mark->fill,
                .radius = {radius, radius, radius, radius},
            };
            r_box(render, &box);
        }
        if (color_a(mark->line) != 0) {
            f32 thick = MAX(1.0f, ui_round(mark->line_width * ui->scale));
            f32 y = ui_round(baseline + block->size_px * 0.16f);
            r_rect(render, (Rect) {x0, y, x1, y + thick}, mark->line);
        }
    }
}

// O sublinhado das letras com UI_RICH_UNDERLINE na linha `l` (o trecho seguido de uma vez).
static void ui_text_draw_underline(R_Frame *render, const UI_TextBlock *block, u32 l, f32 x,
                                   f32 baseline)
{
    const UI_TextLine *line = &block->lines[l];
    const Font_Glyph *glyphs = block->run.glyphs;
    if (line->end <= line->begin) {
        return;
    }
    f32 origin = glyphs[line->begin].x;
    f32 thick = MAX(1.0f, ui_round(block->size_px * 0.06f));
    f32 y = ui_round(baseline + block->size_px * 0.12f);
    f32 run_x0 = 0.0f;
    bool open = false;
    f32 extra = 0.0f;
    for (u32 g = line->begin; g <= line->end; g++) {
        bool under = g < line->end && (block->glyph_marks[g] & UI_RICH_UNDERLINE) != 0;
        f32 left = g < line->end ? x + glyphs[g].x - origin + extra : 0.0f;
        if (under && !open) {
            run_x0 = left;
            open = true;
        } else if (!under && open) {
            f32 right =
                x + glyphs[g - 1].x + ui_text_glyph_ink_advance(block, g - 1) - origin + extra;
            r_rect(render, (Rect) {run_x0, y, right, y + thick}, block->color);
            open = false;
        }
        if (g < line->end && ui_glyph_is_space(&glyphs[g])) {
            extra += line->gap;
        }
    }
}

static void ui_text_draw_glyphs(const UI_State *ui, R_Frame *render, const UI_Node *node)
{
    const UI_TextBlock *block = node->text;
    const Font_Glyph *glyphs = block->run.glyphs;
    Rect clip = node->clip;
    // O deslocamento da subárvore é inteiro: os glifos usam as mesmas máscaras de subpixel.
    f32 left = node->axis[UI_AXIS_X].pos + node->shift.x;
    f32 width = node->axis[UI_AXIS_X].size;
    // A tinta de um glifo não passa de 1 em além da caixa da linha nem do avanço: margem dos
    // descartes rápidos, feitos antes de pedir a máscara ao cache.
    f32 margin = block->size_px;
    for (u32 l = 0; l < block->line_count; l++) {
        f32 top = node->axis[UI_AXIS_Y].pos + node->shift.y + (f32) l * block->line_height;
        if (top - margin >= clip.y1) {
            break;
        }
        if (top + block->line_height + margin <= clip.y0) {
            continue;
        }
        const UI_TextLine *line = &block->lines[l];
        f32 baseline = ui_round(top + block->baseline);
        f32 free = width - line->width;
        bool rich = block->style != nullptr;
        f32 x = left + (rich ? line->x : free > 0.0f ? ui_align_offset(block->align, free) : 0.0f);
        f32 origin = line->end > line->begin ? glyphs[line->begin].x : 0.0f;
        if (rich && block->mark_count > 0) {
            ui_text_draw_marks(ui, render, block, l, x, top, baseline);
        }
        f32 extra = 0.0f;
        for (u32 g = line->begin; g < line->end; g++) {
            const Font_Glyph *glyph = &glyphs[g];
            f32 pen = x + (glyph->x - origin) + extra;
            if (ui_glyph_is_space(glyph)) {
                extra += line->gap;
            }
            if (pen - margin >= clip.x1) {
                break;
            }
            if (ui_glyph_is_space(glyph) || pen + glyph->advance + margin <= clip.x0) {
                continue;
            }
            const Font_Face *face = rich ? ui_text_face(block, block->glyph_marks[g]) : block->font;
            ui_text_draw_glyph(ui, render, block, face, glyph->glyph, pen, baseline, clip);
        }
        if (rich) {
            ui_text_draw_underline(render, block, l, x, baseline);
            if (block->ref_count > 0) {
                ui_text_draw_refs(ui, render, block, l, x, baseline, clip);
            }
        }
        if (line->ellipsis) {
            f32 pen = x + ui_text_span(&block->run, line->begin, line->end);
            if (pen - margin < clip.x1 && pen + block->ellipsis_width + margin > clip.x0) {
                ui_text_draw_glyph(ui, render, block, block->font, block->ellipsis_glyph, pen,
                                   baseline, clip);
            }
        }
    }
}

// Texto de um nó; num campo de texto, com a seleção por baixo e o cursor por cima.
static void ui_text_draw(UI_State *ui, R_Frame *render, const UI_Node *node)
{
    const UI_TextBlock *block = node->text;
    if (block->field != nullptr) {
        ui_field_draw_selection(render, node);
    }
    if (color_a(block->color) != 0 && !rect_is_empty(node->clip)) {
        ui_text_draw_glyphs(ui, render, node);
    }
    if (block->field != nullptr) {
        ui_field_draw_caret(ui, render, node);
    }
}

// ---- Ícones ---------------------------------------------------------------------------------
// Um glifo de uma fonte de ícones numa folha quadrada (o quadrado do em), posto como os
// navegadores põem um ícone de fonte numa caixa de line-height 1: o avanço centrado na
// horizontal e a caixa do em (ascendente + descendente) centrada na vertical. As duas posições
// são arredondadas para pixels inteiros (sem subpixel), e o tamanho do glifo também.

void ui_icon(UI_State *ui, u32 codepoint, const UI_IconStyle *style)
{
    ASSERT(ui != nullptr && style != nullptr && style->font != nullptr);
    ASSERT(style->size > 0.0f && isfinite(style->size));
    ASSERT(style->scale >= 0.0f && style->scale <= 1.0f && "escala do ícone fora de [0, 1]");
    u32 glyph = font_glyph_index(style->font, codepoint);
    ASSERT(glyph != 0 &&
           "a fonte de ícones não tem este glifo (o app confere os ícones ao carregar)");

    UI_Node *node = ui_node_push(ui, 0, 0);
    f32 side = ui_px(ui, style->size);
    for (u32 axis = 0; axis < UI_AXIS_COUNT; axis++) {
        node->axis[axis].kind = UI_SIZE_FIXED;
        node->axis[axis].value = side;
    }
    f32 scale = style->scale > 0.0f ? style->scale : 1.0f;
    f32 size_px = MAX(1.0f, ui_round(side * scale));
    Font_VMetrics metrics = font_vmetrics(style->font, size_px);
    UI_IconBlock *icon = PUSH_STRUCT(ui->frame_arena, UI_IconBlock);
    *icon = (UI_IconBlock) {
        .font = style->font,
        .glyph = glyph,
        .size_px = size_px,
        .advance = font_glyph_advance(style->font, glyph, size_px),
        .ascent = metrics.ascent,
        .descent = metrics.descent,
        .color = style->color,
    };
    node->icon = icon;
}

static void ui_icon_draw(const UI_State *ui, R_Frame *render, const UI_Node *node)
{
    const UI_IconBlock *icon = node->icon;
    Rect clip = node->clip;
    if (color_a(icon->color) == 0 || rect_is_empty(rect_intersect(node->rect, clip))) {
        return;
    }
    Rect box = node->rect; // pixels inteiros
    f32 pen = box.x0 + ui_round((rect_width(box) - icon->advance) * 0.5f);
    f32 em = icon->ascent + icon->descent;
    f32 baseline = box.y0 + ui_round((rect_height(box) - em) * 0.5f + icon->ascent);
    Font_GlyphBitmap mask =
        font_cache_glyph(ui->font_cache, icon->font, icon->glyph, icon->size_px, 0, icon->color);
    i32 x = ui_i32(pen) + mask.offset_x;
    i32 y = ui_i32(baseline) + mask.offset_y;
    ui_draw_glyph(render, x, y, mask, icon->color);
}

// ---- Imagens --------------------------------------------------------------------------------
// Uma imagem já no tamanho de tela, desenhada 1:1 a partir do canto do nó (r_image), recortada
// pelos ancestrais; o fade dos ancestrais esmaece a imagem inteira.

i32 ui_px_size(const UI_State *ui, f32 dp)
{
    ASSERT(ui != nullptr && ui->scale > 0.0f);
    f32 px = ui_round(dp * ui->scale);
    return px >= 1.0f && px <= 65536.0f ? (i32) px : (px > 65536.0f ? 65536 : 1);
}

void ui_image(UI_State *ui, Bitmap image, const UI_ImageStyle *style)
{
    ASSERT(ui != nullptr && style != nullptr);
    ASSERT(image.width >= 0 && image.height >= 0 && image.stride >= image.width);
    UI_Node *node = ui_node_push(ui, 0, 0);
    node->axis[UI_AXIS_X].kind = UI_SIZE_FIXED;
    node->axis[UI_AXIS_X].value = ui_px(ui, style->width);
    node->axis[UI_AXIS_Y].kind = UI_SIZE_FIXED;
    node->axis[UI_AXIS_Y].value = ui_px(ui, style->height);
    if (image.width == 0 || image.height == 0 || image.pixels == nullptr) {
        return; // sem imagem: só o espaço
    }
    f32 radius = ui_px(ui, style->radius);
    UI_ImageBlock *block = PUSH_STRUCT(ui->frame_arena, UI_ImageBlock);
    *block = (UI_ImageBlock) {
        .bitmap = image,
        .radius = {radius, radius, radius, radius},
        .opaque = style->opaque,
    };
    node->image = block;
}

static void ui_image_draw(R_Frame *render, const UI_Node *node)
{
    const UI_ImageBlock *image = node->image;
    if (rect_is_empty(node->clip)) {
        return;
    }
    r_push_clip(render, node->clip);
    r_image(render, ui_i32(node->rect.x0), ui_i32(node->rect.y0), image->bitmap, image->radius,
            image->opaque);
    r_pop_clip(render);
}
