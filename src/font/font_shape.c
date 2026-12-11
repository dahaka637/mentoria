// font_shape.c — o glifo de cada trecho do texto (a reserva, os invisíveis e as sequências de
// emoji: font_glyph_at) e o texto em uma linha: um glifo por caractere ou sequência, com kerning
// entre glifos consecutivos da mesma face. font_shape e font_measure percorrem o texto com o mesmo
// cursor, e as posições são acumuladas em unidades da face principal (inteiros; as medidas de uma
// reserva são convertidas, arredondadas, para elas) e só convertidas para pixels no fim: a largura
// é exatamente a mesma nas duas funções.

// ---- Invisíveis e sequências de emoji ------------------------------------------------------

// Default_Ignorable_Code_Point (DerivedCoreProperties.txt do Unicode 16), em intervalos.
static const u32 font_ignorable_ranges[][2] = {
    {0x00ADu, 0x00ADu},   {0x034Fu, 0x034Fu}, {0x061Cu, 0x061Cu},   {0x115Fu, 0x1160u},
    {0x17B4u, 0x17B5u},   {0x180Bu, 0x180Fu}, {0x200Bu, 0x200Fu},   {0x202Au, 0x202Eu},
    {0x2060u, 0x206Fu},   {0x3164u, 0x3164u}, {0xFE00u, 0xFE0Fu},   {0xFEFFu, 0xFEFFu},
    {0xFFA0u, 0xFFA0u},   {0xFFF0u, 0xFFF8u}, {0x1BCA0u, 0x1BCA3u}, {0x1D173u, 0x1D17Au},
    {0xE0000u, 0xE0FFFu},
};

bool font_is_ignorable(u32 codepoint)
{
    if (codepoint < 0xADu) {
        return false; // o caminho do texto comum
    }
    for (u32 i = 0; i < ARRAY_COUNT(font_ignorable_ranges); i++) {
        if (codepoint >= font_ignorable_ranges[i][0] && codepoint <= font_ignorable_ranges[i][1]) {
            return true;
        }
    }
    return false;
}

// Emoji_Presentation (emoji-data.txt do Unicode 17), em intervalos: os caracteres que são emoji por
// padrão (✅ 💡 ⭐). Os outros que têm desenho de emoji (✔ ❤ ☺ ™) são texto sem o seletor U+FE0F.
static const u32 font_emoji_presentation_ranges[][2] = {
    {0x231Au, 0x231Bu},   {0x23E9u, 0x23ECu},   {0x23F0u, 0x23F0u},   {0x23F3u, 0x23F3u},
    {0x25FDu, 0x25FEu},   {0x2614u, 0x2615u},   {0x2648u, 0x2653u},   {0x267Fu, 0x267Fu},
    {0x2693u, 0x2693u},   {0x26A1u, 0x26A1u},   {0x26AAu, 0x26ABu},   {0x26BDu, 0x26BEu},
    {0x26C4u, 0x26C5u},   {0x26CEu, 0x26CEu},   {0x26D4u, 0x26D4u},   {0x26EAu, 0x26EAu},
    {0x26F2u, 0x26F3u},   {0x26F5u, 0x26F5u},   {0x26FAu, 0x26FAu},   {0x26FDu, 0x26FDu},
    {0x2705u, 0x2705u},   {0x270Au, 0x270Bu},   {0x2728u, 0x2728u},   {0x274Cu, 0x274Cu},
    {0x274Eu, 0x274Eu},   {0x2753u, 0x2755u},   {0x2757u, 0x2757u},   {0x2795u, 0x2797u},
    {0x27B0u, 0x27B0u},   {0x27BFu, 0x27BFu},   {0x2B1Bu, 0x2B1Cu},   {0x2B50u, 0x2B50u},
    {0x2B55u, 0x2B55u},   {0x1F004u, 0x1F004u}, {0x1F0CFu, 0x1F0CFu}, {0x1F18Eu, 0x1F18Eu},
    {0x1F191u, 0x1F19Au}, {0x1F1E6u, 0x1F1FFu}, {0x1F201u, 0x1F201u}, {0x1F21Au, 0x1F21Au},
    {0x1F22Fu, 0x1F22Fu}, {0x1F232u, 0x1F236u}, {0x1F238u, 0x1F23Au}, {0x1F250u, 0x1F251u},
    {0x1F300u, 0x1F320u}, {0x1F32Du, 0x1F335u}, {0x1F337u, 0x1F37Cu}, {0x1F37Eu, 0x1F393u},
    {0x1F3A0u, 0x1F3CAu}, {0x1F3CFu, 0x1F3D3u}, {0x1F3E0u, 0x1F3F0u}, {0x1F3F4u, 0x1F3F4u},
    {0x1F3F8u, 0x1F43Eu}, {0x1F440u, 0x1F440u}, {0x1F442u, 0x1F4FCu}, {0x1F4FFu, 0x1F53Du},
    {0x1F54Bu, 0x1F54Eu}, {0x1F550u, 0x1F567u}, {0x1F57Au, 0x1F57Au}, {0x1F595u, 0x1F596u},
    {0x1F5A4u, 0x1F5A4u}, {0x1F5FBu, 0x1F64Fu}, {0x1F680u, 0x1F6C5u}, {0x1F6CCu, 0x1F6CCu},
    {0x1F6D0u, 0x1F6D2u}, {0x1F6D5u, 0x1F6D8u}, {0x1F6DCu, 0x1F6DFu}, {0x1F6EBu, 0x1F6ECu},
    {0x1F6F4u, 0x1F6FCu}, {0x1F7E0u, 0x1F7EBu}, {0x1F7F0u, 0x1F7F0u}, {0x1F90Cu, 0x1F93Au},
    {0x1F93Cu, 0x1F945u}, {0x1F947u, 0x1F9FFu}, {0x1FA70u, 0x1FA7Cu}, {0x1FA80u, 0x1FA8Au},
    {0x1FA8Eu, 0x1FAC6u}, {0x1FAC8u, 0x1FAC8u}, {0x1FACDu, 0x1FADCu}, {0x1FADFu, 0x1FAEAu},
    {0x1FAEFu, 0x1FAF8u},
};

static bool font_is_emoji_presentation(u32 codepoint)
{
    u32 lo = 0;
    u32 hi = ARRAY_COUNT(font_emoji_presentation_ranges);
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        if (font_emoji_presentation_ranges[mid][1] < codepoint) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < ARRAY_COUNT(font_emoji_presentation_ranges) &&
           codepoint >= font_emoji_presentation_ranges[lo][0];
}

// Controles C0, DEL e C1 não geram glifo nem avanço.
static bool font_is_control(u32 codepoint)
{
    return codepoint < 0x20u || (codepoint >= 0x7Fu && codepoint <= 0x9Fu);
}

// Caracteres de uma sequência de emoji, no máximo (as mais longas do Unicode, as famílias com os
// tons de pele, têm 10).
#define FONT_SEQUENCE_MAX 16u

enum : u32 {
    FONT_ZWJ = 0x200Du,
    FONT_KEYCAP = 0x20E3u,
    FONT_TEXT_SELECTOR = 0xFE0Eu,
    FONT_EMOJI_SELECTOR = 0xFE0Fu,
};

// Regional_Indicator: um par forma uma bandeira (🇧 + 🇷 = 🇧🇷).
static bool font_is_regional(u32 c) { return c >= 0x1F1E6u && c <= 0x1F1FFu; }

static bool font_is_variation_selector(u32 c)
{
    return (c >= 0xFE00u && c <= 0xFE0Fu) || (c >= 0xE0100u && c <= 0xE01EFu);
}

// O que faz do caractere anterior um emoji: o seletor de emoji, o tom de pele, o keycap e as tags
// (as bandeiras das subdivisões).
static bool font_is_emoji_extension(u32 c)
{
    return c == FONT_EMOJI_SELECTOR || (c >= 0x1F3FBu && c <= 0x1F3FFu) || c == FONT_KEYCAP ||
           (c >= 0xE0020u && c <= 0xE007Fu);
}

// O glifo colorido da sequência `cps` na primeira face da cadeia que a desenha em cor: os
// caracteres, menos os seletores de variação (as ligaduras da fonte de emoji não os levam; as tags
// das bandeiras das regiões, sim), todos na cmap dela, reduzidos pelas ligaduras a um glifo com
// desenho na COLR. 0 se nenhuma.
static u32 font_color_glyph(const Font_Face *face, const u32 *cps, u32 count)
{
    for (u32 slot = 0; slot <= face->fallback_count; slot++) {
        const Font_Face *used = slot == 0 ? face : face->fallbacks[slot - 1];
        if (used->colr_base_count == 0 && used->colr_v0_base_count == 0) {
            continue;
        }
        u32 glyphs[FONT_SEQUENCE_MAX];
        u32 n = 0;
        bool missing = false;
        for (u32 i = 0; i < count && !missing; i++) {
            if (font_is_variation_selector(cps[i])) {
                continue;
            }
            glyphs[n] = font_glyph_own(used, cps[i]);
            missing = glyphs[n++] == 0;
        }
        if (missing || n == 0 || font_gsub_ligate(used, glyphs, n) != 1 ||
            !font_colr_has(used, glyphs[0])) {
            continue;
        }
        return font_glyph_encode(glyphs[0], slot);
    }
    return 0;
}

u32 font_glyph_at(const Font_Face *face, Str8 text, u64 *size)
{
    ASSERT(face != nullptr && size != nullptr && text.len > 0);
    UTF8Decode first = utf8_decode(text.data, text.len);
    *size = first.size;
    // A sequência: o primeiro caractere (com o par, se ele é um indicador regional: a bandeira), os
    // seletores e as extensões de emoji depois dele e cada figura unida por ZWJ, com as dela.
    u32 cps[FONT_SEQUENCE_MAX];
    u32 count = 0;
    cps[count++] = first.codepoint;
    bool emoji = false;      // pede a apresentação de emoji
    bool text_style = false; // o seletor U+FE0E pede a de texto
    u64 at = first.size;
    if (font_is_regional(first.codepoint) && at < text.len) {
        UTF8Decode next = utf8_decode(text.data + at, text.len - at);
        if (font_is_regional(next.codepoint)) {
            cps[count++] = next.codepoint;
            at += next.size;
            emoji = true;
        }
    }
    while (at < text.len && count < FONT_SEQUENCE_MAX) {
        UTF8Decode next = utf8_decode(text.data + at, text.len - at);
        u32 c = next.codepoint;
        if (c == FONT_ZWJ) {
            u64 after = at + next.size;
            if (after >= text.len || count + 2 > FONT_SEQUENCE_MAX) {
                break;
            }
            UTF8Decode joined = utf8_decode(text.data + after, text.len - after);
            if (joined.codepoint <= 0x20u || font_is_control(joined.codepoint) ||
                font_is_ignorable(joined.codepoint)) {
                break;
            }
            cps[count++] = FONT_ZWJ;
            cps[count++] = joined.codepoint;
            at = after + joined.size;
            emoji = true;
            continue;
        }
        bool extension = font_is_emoji_extension(c);
        if (!extension && !font_is_variation_selector(c)) {
            break;
        }
        cps[count++] = c;
        at += next.size;
        emoji = emoji || extension;
        text_style = text_style || c == FONT_TEXT_SELECTOR;
    }
    // Em emoji (pedido pela sequência ou pelo caractere, que é emoji por padrão): a sequência
    // inteira; se ela não forma um glifo colorido, o primeiro caractere colorido, e o resto fica
    // para as chamadas seguintes (o tom de pele solto aparece como a amostra de cor, como o Unicode
    // recomenda). Senão, o caractere da primeira face da cadeia que o tem.
    if (!text_style && (emoji || font_is_emoji_presentation(first.codepoint))) {
        if (count > 1) {
            u32 glyph = font_color_glyph(face, cps, count);
            if (glyph != 0) {
                *size = at;
                return glyph;
            }
        }
        u32 glyph = font_color_glyph(face, cps, 1);
        if (glyph != 0) {
            return glyph;
        }
    }
    return font_glyph_index(face, first.codepoint);
}

// ---- Texto em uma linha ----------------------------------------------------------------------

typedef struct Font_LineCursor {
    const Font_Face *face;
    Str8 text;
    u64 at;       // próximo byte a decodificar
    u32 previous; // glifo anterior (válido se has_previous)
    bool has_previous;
    i64 pen; // fim do avanço do último glifo, em unidades da face principal
} Font_LineCursor;

typedef struct Font_LineGlyph {
    u32 glyph;
    u32 codepoint;
    u64 byte_offset;
    i64 origin;  // unidades da face principal, kerning incluso
    u32 advance; // unidades da face principal
} Font_LineGlyph;

// `units` de `from` nas unidades de `to` (arredondado).
static i64 font_units_convert(i64 units, const Font_Face *from, const Font_Face *to)
{
    if (from == to) {
        return units;
    }
    i64 scaled = units * (i64) to->units_per_em;
    i64 half = (i64) from->units_per_em / 2;
    return (scaled >= 0 ? scaled + half : scaled - half) / (i64) from->units_per_em;
}

// O avanço e o kerning de glifos de `face` (da reserva, inclusive) nas unidades dela.
static u32 font_line_advance(const Font_Face *face, u32 glyph)
{
    const Font_Face *used = font_resolve(face, &glyph);
    return (u32) font_units_convert(font_advance_units(used, glyph), used, face);
}

static i64 font_line_kerning(const Font_Face *face, u32 left, u32 right)
{
    if (left >> FONT_GLYPH_FALLBACK_SHIFT != right >> FONT_GLYPH_FALLBACK_SHIFT) {
        return 0;
    }
    const Font_Face *used = font_resolve(face, &left);
    (void) font_resolve(face, &right);
    return font_units_convert(font_kerning_units(used, left, right), used, face);
}

// Próximo caractere visível a partir de *at (UTF-8 inválido vira U+FFFD): os controles e os
// invisíveis ficam para trás.
static bool font_next_visible(Str8 text, u64 *at, u32 *codepoint)
{
    while (*at < text.len) {
        UTF8Decode decoded = utf8_decode(text.data + *at, text.len - *at);
        if (!font_is_control(decoded.codepoint) && !font_is_ignorable(decoded.codepoint)) {
            *codepoint = decoded.codepoint;
            return true;
        }
        *at += decoded.size;
    }
    return false;
}

static bool font_line_next(Font_LineCursor *cursor, Font_LineGlyph *out)
{
    u32 codepoint = 0;
    if (!font_next_visible(cursor->text, &cursor->at, &codepoint)) {
        return false;
    }
    const Font_Face *face = cursor->face;
    u64 byte_offset = cursor->at;
    u64 size = 0;
    u32 glyph = font_glyph_at(face, font_tail(cursor->text, byte_offset), &size);
    cursor->at += size;
    i64 origin = cursor->pen;
    if (cursor->has_previous) {
        origin += font_line_kerning(face, cursor->previous, glyph);
    }
    u32 advance = font_line_advance(face, glyph);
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

    // Um glifo por caractere visível, no máximo (uma sequência de emoji junta vários).
    u32 count = 0;
    u32 codepoint = 0;
    for (u64 at = 0; font_next_visible(text, &at, &codepoint);) {
        UTF8Decode decoded = utf8_decode(text.data + at, text.len - at);
        at += decoded.size;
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
    ASSERT(run.count <= count);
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
