// font_shape.c — texto em uma linha: cada codepoint vira um glifo, com kerning entre glifos
// consecutivos. font_shape e font_measure percorrem o texto com o mesmo cursor, e as posições
// são acumuladas em unidades da fonte (inteiros, sem erro de arredondamento) e só convertidas
// para pixels no fim: a largura é exatamente a mesma nas duas funções.

typedef struct Font_LineCursor {
    const Font_Face *face;
    Str8 text;
    u64 at;       // próximo byte a decodificar
    u32 previous; // glifo anterior (válido se has_previous)
    bool has_previous;
    i64 pen; // fim do avanço do último glifo, em unidades da fonte
} Font_LineCursor;

typedef struct Font_LineGlyph {
    u32 glyph;
    u32 codepoint;
    u64 byte_offset;
    i64 origin;  // unidades da fonte, kerning incluso
    u32 advance; // unidades da fonte
} Font_LineGlyph;

// Controles C0, DEL e C1 não geram glifo nem avanço.
static bool font_is_control(u32 codepoint)
{
    return codepoint < 0x20u || (codepoint >= 0x7Fu && codepoint <= 0x9Fu);
}

// Próximo codepoint que gera glifo a partir de *at (UTF-8 inválido vira U+FFFD).
static bool font_next_codepoint(Str8 text, u64 *at, u32 *codepoint, u64 *byte_offset)
{
    while (*at < text.len) {
        u64 offset = *at;
        UTF8Decode decoded = utf8_decode(text.data + offset, text.len - offset);
        *at += decoded.size;
        if (!font_is_control(decoded.codepoint)) {
            *codepoint = decoded.codepoint;
            *byte_offset = offset;
            return true;
        }
    }
    return false;
}

static bool font_line_next(Font_LineCursor *cursor, Font_LineGlyph *out)
{
    u32 codepoint = 0;
    u64 byte_offset = 0;
    if (!font_next_codepoint(cursor->text, &cursor->at, &codepoint, &byte_offset)) {
        return false;
    }
    const Font_Face *face = cursor->face;
    u32 glyph = font_glyph_index(face, codepoint);
    i64 origin = cursor->pen;
    if (cursor->has_previous) {
        origin += font_kerning_units(face, cursor->previous, glyph);
    }
    u32 advance = font_advance_units(face, glyph);
    cursor->pen = origin + advance;
    cursor->previous = glyph;
    cursor->has_previous = true;
    *out = (Font_LineGlyph) {glyph, codepoint, byte_offset, origin, advance};
    return true;
}

Font_Run font_shape(Arena *arena, const Font_Face *face, f32 size_px, Str8 text)
{
    ASSERT(arena != nullptr && face != nullptr);
    ASSERT(text.len <= UINT32_MAX); // byte_offset é u32

    u32 count = 0;
    u32 codepoint = 0;
    u64 byte_offset = 0;
    for (u64 at = 0; font_next_codepoint(text, &at, &codepoint, &byte_offset);) {
        count++;
    }
    Font_Run run = {0};
    if (count == 0) {
        return run;
    }

    run.glyphs = PUSH_ARRAY_NO_ZERO(arena, Font_Glyph, count);
    f32 scale = font_scale(face, size_px);
    Font_LineCursor cursor = {.face = face, .text = text};
    Font_LineGlyph step;
    while (font_line_next(&cursor, &step)) {
        run.glyphs[run.count++] = (Font_Glyph) {
            .glyph = step.glyph,
            .codepoint = step.codepoint,
            .byte_offset = (u32) step.byte_offset,
            .x = (f32) step.origin * scale,
            .advance = (f32) step.advance * scale,
        };
    }
    ASSERT(run.count == count);
    run.width = (f32) cursor.pen * scale;
    return run;
}

f32 font_measure(const Font_Face *face, f32 size_px, Str8 text)
{
    ASSERT(face != nullptr);
    Font_LineCursor cursor = {.face = face, .text = text};
    Font_LineGlyph step;
    while (font_line_next(&cursor, &step)) {
    }
    return (f32) cursor.pen * font_scale(face, size_px);
}
