// font_math.c — a tabela MATH do OpenType (fórmulas matemáticas) e a caixa dos glifos.
//
// Carga (font_math_load): guarda as fatias das subtabelas usadas — MathConstants, as
// subtabelas de MathGlyphInfo (correção itálica, acento superior, kerns de canto) e
// MathVariants. Nada é copiado nem indexado: cada consulta faz uma busca binária na Coverage
// da subtabela e lê o registro. Uma subtabela ausente, fora dos limites ou pequena demais fica
// vazia, e as consultas a ela respondem "nada" (zero, nenhuma variante): a face continua
// valendo para texto. Leituras são todas verificadas (font_u16 e companhia), e as contagens
// vêm limitadas ao que cabe na fatia, então nenhuma consulta lê fora nem trabalha mais que o
// tamanho da tabela.

// MathConstants: 4 campos de 16 bits, 51 MathValueRecord (valor + deslocamento de Device, 4
// bytes) e RadicalDegreeBottomRaisePercent no fim (214 bytes).
#define FONT_MATH_CONSTANTS_SIZE 214u

// Subtabela apontada por um Offset16 a partir do início de `table` (vazia se o deslocamento
// é 0 ou cai fora).
static Str8 font_math_sub(Str8 table, u64 offset_at)
{
    u32 offset = font_u16(table, offset_at);
    return offset == 0 ? (Str8) {nullptr, 0} : font_tail(table, offset);
}

static void font_math_load(Font_Face *face, Str8 math)
{
    // Cabeçalho: versão 1.0 e os deslocamentos de MathConstants, MathGlyphInfo, MathVariants.
    if (math.len < 10 || font_u16(math, 0) != 1) {
        return;
    }
    Str8 constants = font_math_sub(math, 4);
    if (constants.len >= FONT_MATH_CONSTANTS_SIZE) {
        face->math_constants = font_slice(constants, 0, FONT_MATH_CONSTANTS_SIZE);
    }
    Str8 glyph_info = font_math_sub(math, 6);
    face->math_italics = font_math_sub(glyph_info, 0);
    face->math_top_accents = font_math_sub(glyph_info, 2);
    face->math_kerns = font_math_sub(glyph_info, 6);
    face->math_variants = font_math_sub(math, 8);
}

// Índice do glifo na Coverage (formatos 1 e 2), por busca binária. Os registros precisam
// estar em ordem crescente, como manda a especificação; fora de ordem a busca só erra a
// resposta (as leituras continuam verificadas).
static bool font_coverage_find(Str8 coverage, u32 glyph, u32 *index)
{
    u32 format = font_u16(coverage, 0);
    u32 count = font_u16(coverage, 2);
    u32 record_size = format == 1 ? 2 : (format == 2 ? 6 : 0);
    if (record_size == 0 || !font_fits(coverage, 4, (u64) record_size * count)) {
        return false;
    }
    u32 lo = 0;
    u32 hi = count;
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        u64 record = 4 + (u64) record_size * mid;
        u32 first = font_u16(coverage, record);
        u32 last = format == 1 ? first : font_u16(coverage, record + 2);
        if (glyph < first) {
            hi = mid;
        } else if (glyph > last) {
            lo = mid + 1;
        } else {
            *index = format == 1 ? mid : font_u16(coverage, record + 4) + (glyph - first);
            return true;
        }
    }
    return false;
}

// Subtabelas no formato {Offset16 coverage, uint16 count, registros[count]} (correção itálica,
// acento superior, kerns): a posição do registro do glifo, ou 0 se ele não está nela.
static u64 font_math_record(Str8 table, u32 glyph, u32 record_size)
{
    u32 index = 0;
    if (!font_coverage_find(font_math_sub(table, 0), glyph, &index) ||
        index >= font_u16(table, 2)) {
        return 0;
    }
    u64 at = 4 + (u64) record_size * index;
    return font_fits(table, at, record_size) ? at : 0;
}

bool font_math_present(const Font_Face *face)
{
    ASSERT(face != nullptr);
    return face->math_constants.len > 0;
}

f32 font_math_constant(const Font_Face *face, Font_MathConstant which, f32 size_px)
{
    ASSERT(face != nullptr && which < FONT_MATH_CONSTANT_COUNT);
    Str8 table = face->math_constants;
    f32 scale = font_scale(face, size_px);
    if (which <= FONT_MATH_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN) {
        return (f32) font_i16(table, 2 * (u64) which);
    }
    if (which < FONT_MATH_MATH_LEADING) { // as duas alturas mínimas, uint16
        return (f32) font_u16(table, 2 * (u64) which) * scale;
    }
    if (which == FONT_MATH_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT) {
        return (f32) font_i16(table, FONT_MATH_CONSTANTS_SIZE - 2);
    }
    return (f32) font_i16(table, 8 + 4 * (u64) (which - FONT_MATH_MATH_LEADING)) * scale;
}

f32 font_math_italic_correction(const Font_Face *face, u32 glyph, f32 size_px)
{
    ASSERT(face != nullptr);
    u64 at = font_math_record(face->math_italics, glyph, 4);
    return at == 0 ? 0.0f : (f32) font_i16(face->math_italics, at) * font_scale(face, size_px);
}

bool font_math_top_accent(const Font_Face *face, u32 glyph, f32 size_px, f32 *x)
{
    ASSERT(face != nullptr && x != nullptr);
    u64 at = font_math_record(face->math_top_accents, glyph, 4);
    if (at == 0) {
        return false;
    }
    *x = (f32) font_i16(face->math_top_accents, at) * font_scale(face, size_px);
    return true;
}

f32 font_math_kern(const Font_Face *face, u32 glyph, Font_MathCorner corner, f32 height,
                   f32 size_px)
{
    ASSERT(face != nullptr && corner < 4);
    Str8 info = face->math_kerns;
    u64 record = font_math_record(info, glyph, 8);
    if (record == 0) {
        return 0.0f;
    }
    // MathKern (deslocamento a partir do início da MathKernInfo): heightCount,
    // correctionHeight[heightCount] e kernValues[heightCount + 1], todos MathValueRecord. Vale o
    // kern do primeiro degrau cuja altura passa de `height`.
    Str8 kern = font_math_sub(info, record + 2 * (u64) corner);
    u32 count = font_u16(kern, 0);
    if (!font_fits(kern, 2, 8 * (u64) count + 4)) {
        return 0.0f;
    }
    f32 scale = font_scale(face, size_px);
    u32 step = 0;
    while (step < count && height >= (f32) font_i16(kern, 2 + 4 * (u64) step) * scale) {
        step++;
    }
    return (f32) font_i16(kern, 2 + 4 * (u64) count + 4 * (u64) step) * scale;
}

f32 font_math_min_connector_overlap(const Font_Face *face, f32 size_px)
{
    ASSERT(face != nullptr);
    return (f32) font_u16(face->math_variants, 0) * font_scale(face, size_px);
}

Font_MathConstruction font_math_construction(Arena *arena, const Font_Face *face, u32 glyph,
                                             bool vertical, f32 size_px)
{
    ASSERT(arena != nullptr && face != nullptr);
    Font_MathConstruction result = {0};
    Str8 variants = face->math_variants;
    u32 index = 0;
    u32 vertical_count = font_u16(variants, 6);
    u32 count = vertical ? vertical_count : font_u16(variants, 8);
    if (!font_coverage_find(font_math_sub(variants, vertical ? 2 : 4), glyph, &index) ||
        index >= count) {
        return result;
    }
    u64 offset_at = 10 + 2 * ((u64) index + (vertical ? 0 : vertical_count));
    Str8 construction = font_math_sub(variants, offset_at);
    f32 scale = font_scale(face, size_px);

    // MathGlyphConstruction: Offset16 da GlyphAssembly, variantCount e os registros
    // {variantGlyph, advanceMeasurement}. Variantes com glifo inexistente são puladas.
    u32 variant_count = MIN(font_u16(construction, 2), FONT_MATH_MAX_VARIANTS);
    if (font_fits(construction, 4, 4 * (u64) variant_count) && variant_count > 0) {
        result.variants = PUSH_ARRAY_NO_ZERO(arena, Font_MathVariant, variant_count);
        for (u32 i = 0; i < variant_count; i++) {
            u32 variant = font_u16(construction, 4 + 4 * (u64) i);
            if (variant < face->glyph_count) {
                result.variants[result.variant_count++] = (Font_MathVariant) {
                    .glyph = variant,
                    .advance = (f32) font_u16(construction, 6 + 4 * (u64) i) * scale,
                };
            }
        }
    }

    // GlyphAssembly: italicsCorrection (MathValueRecord), partCount e as peças {glyphID,
    // startConnectorLength, endConnectorLength, fullAdvance, partFlags}. Peça com glifo
    // inexistente invalida a montagem inteira.
    Str8 assembly = font_math_sub(construction, 0);
    u32 part_count = font_u16(assembly, 4);
    if (part_count == 0 || part_count > FONT_MATH_MAX_PARTS ||
        !font_fits(assembly, 6, 10 * (u64) part_count)) {
        return result;
    }
    Font_MathPart *parts = PUSH_ARRAY_NO_ZERO(arena, Font_MathPart, part_count);
    for (u32 i = 0; i < part_count; i++) {
        u64 at = 6 + 10 * (u64) i;
        u32 part = font_u16(assembly, at);
        if (part >= face->glyph_count) {
            return result;
        }
        parts[i] = (Font_MathPart) {
            .glyph = part,
            .start_connector = (f32) font_u16(assembly, at + 2) * scale,
            .end_connector = (f32) font_u16(assembly, at + 4) * scale,
            .full_advance = (f32) font_u16(assembly, at + 6) * scale,
            .extender = (font_u16(assembly, at + 8) & 1u) != 0,
        };
    }
    result.parts = parts;
    result.part_count = part_count;
    result.assembly_italic_correction = (f32) font_i16(assembly, 0) * scale;
    return result;
}

// ---- Caixa dos glifos ------------------------------------------------------------------

Font_GlyphBox font_glyph_box(const Font_Face *face, u32 glyph, f32 size_px)
{
    ASSERT(face != nullptr);
    face = font_resolve(face, &glyph);
    // Cabeçalho do glifo na glyf: numberOfContours, xMin, yMin, xMax, yMax.
    Str8 data = font_glyph_data(face, glyph);
    if (data.len < 10) {
        return (Font_GlyphBox) {0};
    }
    f32 scale = font_scale(face, size_px);
    return (Font_GlyphBox) {
        .x_min = (f32) font_i16(data, 2) * scale,
        .y_min = (f32) font_i16(data, 4) * scale,
        .x_max = (f32) font_i16(data, 6) * scale,
        .y_max = (f32) font_i16(data, 8) * scale,
    };
}
