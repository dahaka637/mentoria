// font_ttf.c — carga da face TrueType: diretório de tabelas, validação das tabelas
// obrigatórias (head, maxp, hhea, hmtx, loca, glyf, cmap) e opcionais (OS/2, GPOS, GSUB, MATH,
// COLR, CPAL), métricas e mapeamento de caracteres (cmap formatos 4, 12 e 13, com tabela direta
// para codepoints baixos).
//
// Tudo o que as outras partes leem sem verificar de novo (tamanhos das tabelas, loca dentro
// da glyf, ordem dos grupos do cmap) é validado aqui; qualquer violação recusa a fonte.

// ---- Erros de carga -----------------------------------------------------------------------

typedef struct Font_Error {
    char message[192];
} Font_Error;

BASE_PRINTF_FORMAT(2, 3) static bool font_fail(Font_Error *error, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(error->message, sizeof(error->message), fmt, args);
    va_end(args);
    return false;
}

// ---- Diretório de tabelas ----------------------------------------------------------------

typedef enum : u8 {
    FONT_TABLE_FOUND,
    FONT_TABLE_MISSING,
    FONT_TABLE_OUT_OF_BOUNDS,
} Font_TableStatus;

// `name` tem exatamente 4 caracteres ("head", "OS/2"). Se a tag se repete, vale a primeira.
static Font_TableStatus font_find_table(Str8 file, u32 table_count, const char *name, Str8 *table)
{
    u32 tag = FONT_TAG(name[0], name[1], name[2], name[3]);
    *table = (Str8) {nullptr, 0};
    for (u32 i = 0; i < table_count; i++) {
        u64 record = 12 + 16 * (u64) i;
        if (font_u32(file, record) != tag) {
            continue;
        }
        u64 offset = font_u32(file, record + 8);
        u64 length = font_u32(file, record + 12);
        if (!font_fits(file, offset, length)) {
            return FONT_TABLE_OUT_OF_BOUNDS;
        }
        *table = str8(file.data + offset, length);
        return FONT_TABLE_FOUND;
    }
    return FONT_TABLE_MISSING;
}

static bool font_require_table(Str8 file, u32 table_count, const char *name, Str8 *table,
                               Font_Error *error)
{
    switch (font_find_table(file, table_count, name, table)) {
    case FONT_TABLE_FOUND:
        return true;
    case FONT_TABLE_MISSING:
        return font_fail(error, "tabela obrigatória '%s' ausente", name);
    case FONT_TABLE_OUT_OF_BOUNDS:
        return font_fail(error, "tabela '%s' fora dos limites do arquivo", name);
    }
    UNREACHABLE();
}

// Ausente é aceito (fica vazia); presente mas fora do arquivo é erro.
static bool font_optional_table(Str8 file, u32 table_count, const char *name, Str8 *table,
                                Font_Error *error)
{
    if (font_find_table(file, table_count, name, table) == FONT_TABLE_OUT_OF_BOUNDS) {
        return font_fail(error, "tabela '%s' fora dos limites do arquivo", name);
    }
    return true;
}

// ---- cmap ----------------------------------------------------------------------------------
// Formato 4: segCountX2 em 6; endCode[] em 14; reservedPad; startCode[], idDelta[],
// idRangeOffset[] e glyphIdArray[] em seguida. Formatos 12 e 13: numGroups em 12; grupos
// {startCharCode, endCharCode, startGlyphID} de 12 bytes a partir de 16 (no 13, o grupo inteiro
// vai para startGlyphID: a fonte do último recurso, um glifo por bloco).

static u32 font_cmap4_segment_count(Str8 cmap) { return font_u16(cmap, 6) / 2u; }

// Índices fora da fonte viram .notdef. Recebe a contagem por valor: dentro dos laços da
// tabela direta, o compilador não precisa reler a face a cada escrita.
static u32 font_glyph_or_notdef(u64 glyph, u32 glyph_count)
{
    return glyph < glyph_count ? (u32) glyph : 0;
}

// Campos de um segmento do formato 4, lidos uma vez.
typedef struct Font_CmapSegment {
    u32 start;
    u32 end;
    u32 delta;
    u32 range_offset;
    u64 range_offset_at; // posição do próprio idRangeOffset: a base do deslocamento
} Font_CmapSegment;

static inline Font_CmapSegment font_cmap4_segment(Str8 cmap, u32 index)
{
    u64 segments = font_cmap4_segment_count(cmap);
    u64 at = 2 * (u64) index;
    u64 range_offset_at = 16 + 6 * segments + at;
    return (Font_CmapSegment) {
        .start = font_u16(cmap, 16 + 2 * segments + at),
        .end = font_u16(cmap, 14 + at),
        .delta = font_u16(cmap, 16 + 4 * segments + at),
        .range_offset = font_u16(cmap, range_offset_at),
        .range_offset_at = range_offset_at,
    };
}

// Glifo de um codepoint que está dentro do segmento.
static u32 font_cmap4_glyph(Str8 cmap, u32 glyph_count, const Font_CmapSegment *segment,
                            u32 codepoint)
{
    if (segment->range_offset == 0) {
        return font_glyph_or_notdef((codepoint + segment->delta) & 0xFFFFu, glyph_count);
    }
    // O deslocamento é relativo à posição do idRangeOffset: costuma cair no glyphIdArray, mas
    // pode apontar para qualquer lugar da subtabela (a leitura é verificada).
    u64 at =
        segment->range_offset_at + segment->range_offset + 2 * (u64) (codepoint - segment->start);
    u32 glyph = font_u16(cmap, at);
    return glyph == 0 ? 0 : font_glyph_or_notdef((glyph + segment->delta) & 0xFFFFu, glyph_count);
}

// Campos de um grupo do formato 12.
typedef struct Font_CmapGroup {
    u32 start;
    u32 end;
    u32 start_glyph;
} Font_CmapGroup;

static inline Font_CmapGroup font_cmap12_group(Str8 cmap, u32 index)
{
    u64 at = 16 + 12 * (u64) index;
    return (Font_CmapGroup) {font_u32(cmap, at), font_u32(cmap, at + 4), font_u32(cmap, at + 8)};
}

static u32 font_cmap12_glyph(const Font_Face *face, const Font_CmapGroup *group, u32 codepoint)
{
    u64 glyph = group->start_glyph;
    if (face->cmap_format == FONT_CMAP_GROUPS) {
        glyph += codepoint - group->start;
    }
    return font_glyph_or_notdef(glyph, face->glyph_count);
}

// Busca binária: os segmentos e grupos foram validados em ordem crescente e sem sobreposição.
static u32 font_cmap_lookup(const Font_Face *face, u32 codepoint)
{
    Str8 cmap = face->cmap;
    if (face->cmap_format != FONT_CMAP_SEGMENTS) {
        u32 count = font_u32(cmap, 12);
        u32 lo = 0;
        u32 hi = count;
        while (lo < hi) { // primeiro grupo com endCharCode >= codepoint
            u32 mid = lo + (hi - lo) / 2;
            if (font_u32(cmap, 16 + 12 * (u64) mid + 4) < codepoint) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        if (lo == count) {
            return 0;
        }
        Font_CmapGroup group = font_cmap12_group(cmap, lo);
        return codepoint < group.start ? 0 : font_cmap12_glyph(face, &group, codepoint);
    }

    if (codepoint > 0xFFFFu) {
        return 0;
    }
    u32 count = font_cmap4_segment_count(cmap);
    u32 lo = 0;
    u32 hi = count;
    while (lo < hi) { // primeiro segmento com endCode >= codepoint
        u32 mid = lo + (hi - lo) / 2;
        if (font_u16(cmap, 14 + 2 * (u64) mid) < codepoint) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo == count) {
        return 0;
    }
    Font_CmapSegment segment = font_cmap4_segment(cmap, lo);
    return codepoint < segment.start
               ? 0
               : font_cmap4_glyph(cmap, face->glyph_count, &segment, codepoint);
}

// Valida a subtabela candidata e devolve a fatia com o tamanho declarado (vazia se inválida).
static Str8 font_cmap_validate(Str8 cmap, u64 offset, u16 format)
{
    Str8 table = font_tail(cmap, offset);
    if (format == 12 || format == 13) {
        u64 length = font_u32(table, 4);
        u64 group_count = font_u32(table, 12);
        if (length < 16 || length > table.len || 16 + 12 * group_count > length) {
            return (Str8) {nullptr, 0};
        }
        u64 next = 0; // menor início aceito para o próximo grupo
        for (u64 i = 0; i < group_count; i++) {
            u64 start = font_u32(table, 16 + 12 * i);
            u64 end = font_u32(table, 20 + 12 * i);
            if (start < next || end < start || end > UTF8_MAX_CODEPOINT) {
                return (Str8) {nullptr, 0};
            }
            next = end + 1;
        }
        return font_slice(table, 0, length);
    }

    u64 length = font_u16(table, 2);
    u32 segment_count_x2 = font_u16(table, 6);
    u64 segments = segment_count_x2 / 2u;
    if (length < 16 || length > table.len || segment_count_x2 == 0 || segment_count_x2 % 2 != 0 ||
        16 + 8 * segments > length) {
        return (Str8) {nullptr, 0};
    }
    u64 next = 0;
    for (u64 i = 0; i < segments; i++) {
        u64 end = font_u16(table, 14 + 2 * i);
        u64 start = font_u16(table, 16 + 2 * segments + 2 * i);
        if (start < next || end < start) {
            return (Str8) {nullptr, 0};
        }
        next = end + 1;
    }
    return font_slice(table, 0, length);
}

// Escolhe o formato 12 com (3,10) ou (0,4), ou o 13 com (0,6) (a fonte do último recurso); senão o
// formato 4 com (3,1) ou (0,3).
static bool font_cmap_select(Font_Face *face, Str8 cmap, Font_Error *error)
{
    u32 record_count = font_u16(cmap, 2);
    if (!font_fits(cmap, 4, 8 * (u64) record_count)) {
        return font_fail(error, "tabela cmap truncada");
    }
    u32 best_rank = 0;
    for (u32 i = 0; i < record_count; i++) {
        u64 record = 4 + 8 * (u64) i;
        u16 platform = font_u16(cmap, record);
        u16 encoding = font_u16(cmap, record + 2);
        u64 offset = font_u32(cmap, record + 4);
        u16 format = font_u16(font_tail(cmap, offset), 0);
        bool full_unicode = (platform == 3 && encoding == 10) || (platform == 0 && encoding == 4);
        bool bmp_unicode = (platform == 3 && encoding == 1) || (platform == 0 && encoding == 3);
        bool ranges = format == 13 && platform == 0 && encoding == 6;
        u32 rank =
            (format == 12 && full_unicode) || ranges ? 2 : (format == 4 && bmp_unicode ? 1 : 0);
        if (rank <= best_rank) {
            continue;
        }
        Str8 table = font_cmap_validate(cmap, offset, format);
        if (table.len > 0) {
            face->cmap = table;
            face->cmap_format = format == 12   ? FONT_CMAP_GROUPS
                                : format == 13 ? FONT_CMAP_RANGES
                                               : FONT_CMAP_SEGMENTS;
            best_rank = rank;
        }
    }
    if (best_rank == 0) {
        return font_fail(error, "cmap sem subtabela Unicode válida (formato 4, 12 ou 13)");
    }
    return true;
}

// Preenche a tabela direta percorrendo segmentos ou grupos (validados em ordem crescente,
// então o resultado é o mesmo da busca binária).
static void font_cmap_fill_direct(Font_Face *face, Arena *arena)
{
    u16 *direct = PUSH_ARRAY(arena, u16, FONT_CMAP_DIRECT_COUNT);
    Str8 cmap = face->cmap;
    u32 glyph_count = face->glyph_count;
    if (face->cmap_format != FONT_CMAP_SEGMENTS) {
        u32 count = font_u32(cmap, 12);
        for (u32 i = 0; i < count; i++) {
            Font_CmapGroup group = font_cmap12_group(cmap, i);
            if (group.start >= FONT_CMAP_DIRECT_COUNT) {
                break;
            }
            u32 end = MIN(group.end, FONT_CMAP_DIRECT_COUNT - 1);
            for (u32 c = group.start; c <= end; c++) {
                direct[c] = (u16) font_cmap12_glyph(face, &group, c);
            }
        }
    } else {
        u32 count = font_cmap4_segment_count(cmap);
        for (u32 i = 0; i < count; i++) {
            Font_CmapSegment segment = font_cmap4_segment(cmap, i);
            if (segment.start >= FONT_CMAP_DIRECT_COUNT) {
                break;
            }
            u32 end = MIN(segment.end, FONT_CMAP_DIRECT_COUNT - 1);
            for (u32 c = segment.start; c <= end; c++) {
                direct[c] = (u16) font_cmap4_glyph(cmap, glyph_count, &segment, c);
            }
        }
    }
    face->cmap_direct = direct;
}

// ---- Carga ---------------------------------------------------------------------------------

static bool font_face_parse(Font_Face *face, Arena *arena, Str8 file, Font_Error *error)
{
    if (file.len < 12) {
        return font_fail(error, "arquivo pequeno demais para ser uma fonte (%llu bytes)",
                         (unsigned long long) file.len);
    }
    u32 signature = font_u32(file, 0);
    if (signature == FONT_TAG('O', 'T', 'T', 'O')) {
        return font_fail(error, "contornos CFF (OTF) não são suportados; use a versão TrueType");
    }
    if (signature == FONT_TAG('t', 't', 'c', 'f')) {
        return font_fail(error, "coleções de fontes (TTC) não são suportadas");
    }
    if (signature != 0x00010000u && signature != FONT_TAG('t', 'r', 'u', 'e')) {
        return font_fail(error, "não é uma fonte TrueType (assinatura 0x%08X)", signature);
    }
    u32 table_count = font_u16(file, 4);
    if (!font_fits(file, 12, 16 * (u64) table_count)) {
        return font_fail(error, "diretório de tabelas fora dos limites do arquivo");
    }

    Str8 head, maxp, hhea, hmtx, loca, glyf, cmap, os2, gpos, gsub, math, colr, cpal;
    if (!font_require_table(file, table_count, "head", &head, error) ||
        !font_require_table(file, table_count, "maxp", &maxp, error) ||
        !font_require_table(file, table_count, "hhea", &hhea, error) ||
        !font_require_table(file, table_count, "hmtx", &hmtx, error) ||
        !font_require_table(file, table_count, "loca", &loca, error) ||
        !font_require_table(file, table_count, "glyf", &glyf, error) ||
        !font_require_table(file, table_count, "cmap", &cmap, error) ||
        !font_optional_table(file, table_count, "OS/2", &os2, error) ||
        !font_optional_table(file, table_count, "GPOS", &gpos, error) ||
        !font_optional_table(file, table_count, "GSUB", &gsub, error) ||
        !font_optional_table(file, table_count, "MATH", &math, error) ||
        !font_optional_table(file, table_count, "COLR", &colr, error) ||
        !font_optional_table(file, table_count, "CPAL", &cpal, error)) {
        return false;
    }

    // head: magicNumber em 12, unitsPerEm em 18, indexToLocFormat em 50.
    if (head.len < 54 || font_u32(head, 12) != 0x5F0F3CF5u) {
        return font_fail(error, "tabela head inválida");
    }
    u32 units_per_em = font_u16(head, 18);
    if (units_per_em < 16 || units_per_em > 16384) {
        return font_fail(error, "unitsPerEm impossível (%u)", units_per_em);
    }
    i32 loca_format = font_i16(head, 50);
    if (loca_format != 0 && loca_format != 1) {
        return font_fail(error, "indexToLocFormat desconhecido (%d)", loca_format);
    }

    // maxp 1.0 (TrueType): numGlyphs em 4; maxPoints, maxContours, maxCompositePoints e
    // maxCompositeContours em 6, 8, 10 e 12.
    if (maxp.len < 32 || font_u32(maxp, 0) != 0x00010000u) {
        return font_fail(error, "tabela maxp inválida (exigida a versão 1.0, de TrueType)");
    }
    u32 glyph_count = font_u16(maxp, 4);
    if (glyph_count == 0) {
        return font_fail(error, "numGlyphs é zero");
    }

    // hhea: ascender, descender e lineGap em 4, 6 e 8; numberOfHMetrics em 34.
    if (hhea.len < 36 || font_u16(hhea, 0) != 1) {
        return font_fail(error, "tabela hhea inválida");
    }
    u32 hmetric_count = font_u16(hhea, 34);
    if (hmetric_count == 0 || hmetric_count > glyph_count) {
        return font_fail(error, "numberOfHMetrics impossível (%u para %u glifos)", hmetric_count,
                         glyph_count);
    }
    if (hmtx.len < 4 * (u64) hmetric_count) {
        return font_fail(error, "tabela hmtx menor que numberOfHMetrics");
    }

    // loca: numGlyphs + 1 deslocamentos crescentes, todos dentro da glyf.
    bool loca_long = loca_format == 1;
    if (loca.len < (loca_long ? 4u : 2u) * ((u64) glyph_count + 1)) {
        return font_fail(error, "tabela loca menor que numGlyphs + 1 entradas");
    }
    u64 previous = 0;
    for (u32 i = 0; i <= glyph_count; i++) {
        u64 offset =
            loca_long ? font_u32(loca, 4 * (u64) i) : 2 * (u64) font_u16(loca, 2 * (u64) i);
        if (offset < previous || offset > glyf.len) {
            return font_fail(error, "tabela loca aponta para fora da glyf (glifo %u)", i);
        }
        previous = offset;
    }

    // Métricas verticais: as tipográficas da OS/2 quando USE_TYPO_METRICS (fsSelection bit 7)
    // está ligado; senão, as da hhea. OS/2: fsSelection em 62, sTypoAscender, sTypoDescender
    // e sTypoLineGap em 68, 70 e 72 (presentes desde a versão 0, de 78 bytes).
    i32 ascent = font_i16(hhea, 4);
    i32 descent = -(i32) font_i16(hhea, 6);
    i32 line_gap = font_i16(hhea, 8);
    if (os2.len > 0) {
        if (os2.len < 78) {
            return font_fail(error, "tabela OS/2 truncada (%llu bytes)",
                             (unsigned long long) os2.len);
        }
        if ((font_u16(os2, 62) & (1u << 7u)) != 0) {
            ascent = font_i16(os2, 68);
            descent = -(i32) font_i16(os2, 70);
            line_gap = font_i16(os2, 72);
        }
    }
    if (ascent + descent + line_gap <= 0) {
        return font_fail(error, "métricas verticais impossíveis (ascent %d, descent %d, gap %d)",
                         ascent, descent, line_gap);
    }

    face->file = file;
    face->glyf = glyf;
    face->loca = loca;
    face->hmtx = hmtx;
    face->units_per_em = units_per_em;
    face->glyph_count = glyph_count;
    face->hmetric_count = hmetric_count;
    face->loca_long = loca_long;
    face->ascent = ascent;
    face->descent = descent;
    face->line_gap = line_gap;
    face->max_points = MAX(font_u16(maxp, 6), font_u16(maxp, 10));
    face->max_contours = MAX(font_u16(maxp, 8), font_u16(maxp, 12));

    if (!font_cmap_select(face, cmap, error)) {
        return false;
    }
    font_cmap_fill_direct(face, arena);
    font_gpos_load(face, arena, gpos);
    font_gsub_load(face, arena, gsub);
    font_math_load(face, math);
    font_colr_load(face, arena, colr, cpal);
    return true;
}

Font_LoadResult font_face_load(Arena *arena, Str8 file, Str8 name)
{
    ASSERT(arena != nullptr);
    u64 start = arena_pos(arena);
    Font_Face *face = PUSH_STRUCT(arena, Font_Face);
    Font_Error error = {0};
    if (!font_face_parse(face, arena, file, &error)) {
        // Nada da face fica na arena; só a mensagem.
        arena_pop_to(arena, start);
        return (Font_LoadResult) {nullptr, str8_copy(arena, str8_cstr(error.message))};
    }
    face->name = str8_copy(arena, name);
    return (Font_LoadResult) {face, (Str8) {nullptr, 0}};
}

// ---- Consultas -----------------------------------------------------------------------------

Str8 font_face_name(const Font_Face *face)
{
    ASSERT(face != nullptr);
    return face->name;
}

static f32 font_scale(const Font_Face *face, f32 size_px)
{
    return size_px / (f32) face->units_per_em;
}

Font_VMetrics font_vmetrics(const Font_Face *face, f32 size_px)
{
    ASSERT(face != nullptr);
    f32 scale = font_scale(face, size_px);
    Font_VMetrics metrics = {
        .ascent = (f32) face->ascent * scale,
        .descent = (f32) face->descent * scale,
        .line_gap = (f32) face->line_gap * scale,
    };
    metrics.line_height = metrics.ascent + metrics.descent + metrics.line_gap;
    return metrics;
}

// ---- Reserva (font.h, "Reserva") --------------------------------------------------------------

void font_face_set_fallbacks(Font_Face *face, const Font_Face *const *fallbacks, u32 count)
{
    ASSERT(face != nullptr && count <= FONT_FALLBACK_MAX && (count == 0 || fallbacks != nullptr));
    for (u32 i = 0; i < count; i++) {
        ASSERT(fallbacks[i] != nullptr && fallbacks[i] != face);
        face->fallbacks[i] = fallbacks[i];
    }
    face->fallback_count = count;
}

// O índice de `glyph` da reserva `slot` (0 = a própria face). O .notdef continua 0.
static u32 font_glyph_encode(u32 glyph, u32 slot)
{
    return glyph == 0 ? 0 : glyph | slot << FONT_GLYPH_FALLBACK_SHIFT;
}

// A face de um índice de glifo de `face` e, em *glyph, o glifo nela: a reserva do número dos bits
// altos. Um número sem reserva fica como está: fora dos glifos da face (uma face tem no máximo
// 65535), ele é inválido como qualquer outro (avanço 0, máscara vazia).
static const Font_Face *font_resolve(const Font_Face *face, u32 *glyph)
{
    u32 slot = *glyph >> FONT_GLYPH_FALLBACK_SHIFT;
    if (slot == 0 || slot > face->fallback_count) {
        return face;
    }
    *glyph &= (1u << FONT_GLYPH_FALLBACK_SHIFT) - 1u;
    return face->fallbacks[slot - 1];
}

// O glifo do caractere só na cmap da própria face.
static u32 font_glyph_own(const Font_Face *face, u32 codepoint)
{
    if (codepoint < FONT_CMAP_DIRECT_COUNT) {
        return face->cmap_direct[codepoint];
    }
    return font_cmap_lookup(face, codepoint);
}

u32 font_glyph_index(const Font_Face *face, u32 codepoint)
{
    ASSERT(face != nullptr);
    u32 glyph = font_glyph_own(face, codepoint);
    for (u32 i = 0; glyph == 0 && i < face->fallback_count; i++) {
        glyph = font_glyph_encode(font_glyph_own(face->fallbacks[i], codepoint), i + 1);
    }
    return glyph;
}

// Avanço em unidades da fonte. Glifos além de numberOfHMetrics usam o último avanço.
static u32 font_advance_units(const Font_Face *face, u32 glyph)
{
    if (glyph >= face->glyph_count) {
        return 0;
    }
    u32 metric = MIN(glyph, face->hmetric_count - 1);
    return font_u16(face->hmtx, 4 * (u64) metric);
}

f32 font_glyph_advance(const Font_Face *face, u32 glyph, f32 size_px)
{
    ASSERT(face != nullptr);
    face = font_resolve(face, &glyph);
    return (f32) font_advance_units(face, glyph) * font_scale(face, size_px);
}
