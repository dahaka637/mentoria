// font_gpos.c — kerning de pares da tabela GPOS (recurso 'kern').
//
// Carga: escolhe o script 'latn' (na falta dele, 'DFLT') e o LangSys padrão dele; junta os
// lookups dos recursos 'kern' sem repetição e em ordem crescente de índice (a ordem de
// aplicação do OpenType); de cada lookup tipo 2 — ou tipo 9 (extensão) apontando para o tipo
// 2 — aproveita as subtabelas PairPos de formato 1 e 2 que forem válidas. Para cada uma monta
// vetores indexados por glifo com o índice na Coverage (formato 1) ou a classe (formato 2):
// a consulta não faz busca na Coverage nem nas ClassDef, só a busca binária no PairSet do
// formato 1.
//
// Consulta: em cada lookup vale a primeira subtabela que se aplica ao par (formato 1: o
// segundo glifo está no PairSet do primeiro; formato 2: o primeiro glifo está na Coverage);
// os lookups se somam. O valor é o XAdvance do primeiro glifo; o ValueFormat2 só conta para o
// tamanho dos registros.

// Subtabelas de kerning aproveitadas por face. Fontes reais têm poucas (o Inter tem 5); o
// limite segura a memória dos vetores por glifo.
#define FONT_KERN_MAX_SUBTABLES 64u

// Trabalho máximo da carga (da GPOS e da GSUB): referências a lookups lidas nos recursos mais
// subtabelas examinadas. Fontes reais ficam em dezenas; o limite impede que uma tabela maliciosa
// com referências repetidas torne a carga lenta.
#define FONT_LAYOUT_MAX_VISITS 4096u

// Tipos de lookup usados.
enum {
    FONT_GPOS_PAIR_ADJUSTMENT = 2,
    FONT_GPOS_EXTENSION = 9,
};

// Campos do ValueRecord, na ordem em que aparecem.
enum : u32 {
    FONT_VALUE_X_PLACEMENT = 0x0001,
    FONT_VALUE_Y_PLACEMENT = 0x0002,
    FONT_VALUE_X_ADVANCE = 0x0004,
};

// Bytes de um ValueRecord: 2 por bit ligado entre os 8 definidos.
static u32 font_value_record_size(u32 value_format)
{
    u32 fields = 0;
    for (u32 bit = 0; bit < 8; bit++) {
        fields += (value_format >> bit) & 1u;
    }
    return 2 * fields;
}

// Posição do XAdvance dentro do ValueRecord, ou FONT_KERN_NONE se o formato não o tem.
static u32 font_value_x_advance(u32 value_format)
{
    if ((value_format & FONT_VALUE_X_ADVANCE) == 0) {
        return FONT_KERN_NONE;
    }
    return font_value_record_size(value_format & (FONT_VALUE_X_PLACEMENT | FONT_VALUE_Y_PLACEMENT));
}

// Marca em out[glifo] o índice de cada glifo da Coverage. Exige glifos em ordem estritamente
// crescente (formato 1) ou intervalos ordenados sem sobreposição (formato 2), como manda a
// especificação: assim o trabalho é limitado pelo número de glifos da fonte.
static bool font_coverage_build(Str8 coverage, u32 glyph_count, u16 *out)
{
    u32 format = font_u16(coverage, 0);
    u32 count = font_u16(coverage, 2);
    u32 next = 0; // menor glifo aceito na próxima entrada
    if (format == 1) {
        if (!font_fits(coverage, 4, 2 * (u64) count)) {
            return false;
        }
        for (u32 i = 0; i < count; i++) {
            u32 glyph = font_u16(coverage, 4 + 2 * (u64) i);
            if (glyph < next) {
                return false;
            }
            next = glyph + 1;
            if (glyph < glyph_count) {
                out[glyph] = (u16) i;
            }
        }
        return true;
    }
    if (format == 2) {
        if (!font_fits(coverage, 4, 6 * (u64) count)) {
            return false;
        }
        for (u32 i = 0; i < count; i++) {
            u64 record = 4 + 6 * (u64) i;
            u32 start = font_u16(coverage, record);
            u32 end = font_u16(coverage, record + 2);
            u32 index = font_u16(coverage, record + 4);
            if (start < next || end < start || index + (end - start) >= FONT_KERN_NONE) {
                return false;
            }
            next = end + 1;
            for (u32 glyph = start; glyph <= end && glyph < glyph_count; glyph++) {
                out[glyph] = (u16) (index + (glyph - start));
            }
        }
        return true;
    }
    return false;
}

// Escreve em out[glifo] a classe de cada glifo listado na ClassDef; os outros ficam como estão
// (quem chama inicia com a classe 0). Mesmas exigências de ordem da Coverage.
static bool font_classdef_build(Str8 classdef, u32 glyph_count, u16 *out)
{
    u32 format = font_u16(classdef, 0);
    if (format == 1) {
        u32 start = font_u16(classdef, 2);
        u32 count = font_u16(classdef, 4);
        if (!font_fits(classdef, 6, 2 * (u64) count)) {
            return false;
        }
        for (u32 i = 0; i < count && start + i < glyph_count; i++) {
            out[start + i] = font_u16(classdef, 6 + 2 * (u64) i);
        }
        return true;
    }
    if (format == 2) {
        u32 count = font_u16(classdef, 2);
        if (!font_fits(classdef, 4, 6 * (u64) count)) {
            return false;
        }
        u32 next = 0;
        for (u32 i = 0; i < count; i++) {
            u64 record = 4 + 6 * (u64) i;
            u32 start = font_u16(classdef, record);
            u32 end = font_u16(classdef, record + 2);
            u16 value = font_u16(classdef, record + 4);
            if (start < next || end < start) {
                return false;
            }
            next = end + 1;
            for (u32 glyph = start; glyph <= end && glyph < glyph_count; glyph++) {
                out[glyph] = value;
            }
        }
        return true;
    }
    return false;
}

// PairPos: posFormat, coverageOffset, valueFormat1, valueFormat2; formato 1 segue com
// pairSetCount e pairSetOffsets[]; formato 2 com classDef1Offset, classDef2Offset,
// class1Count, class2Count e a matriz de Class2Records a partir do byte 16.
static bool font_kern_subtable_build(Font_KernSubtable *subtable, Str8 data, u32 glyph_count,
                                     Arena *arena)
{
    u32 format = font_u16(data, 0);
    u32 coverage_offset = font_u16(data, 2);
    if ((format != 1 && format != 2) || coverage_offset == 0 || !font_fits(data, 0, 16)) {
        return false;
    }
    u32 value_format1 = font_u16(data, 4);
    u32 value_size =
        font_value_record_size(value_format1) + font_value_record_size(font_u16(data, 6));
    *subtable = (Font_KernSubtable) {
        .data = data,
        .format = (u16) format,
        .x_advance = font_value_x_advance(value_format1),
    };

    u16 *first = PUSH_ARRAY_NO_ZERO(arena, u16, glyph_count);
    memset(first, 0xFF, sizeof(u16) * glyph_count); // FONT_KERN_NONE
    if (!font_coverage_build(font_tail(data, coverage_offset), glyph_count, first)) {
        return false;
    }
    subtable->first = first;

    if (format == 1) {
        u32 pair_set_count = font_u16(data, 8);
        if (!font_fits(data, 10, 2 * (u64) pair_set_count)) {
            return false;
        }
        subtable->record_size = 2 + value_size; // secondGlyph + os dois ValueRecords
        for (u32 glyph = 0; glyph < glyph_count; glyph++) {
            if (first[glyph] != FONT_KERN_NONE && first[glyph] >= pair_set_count) {
                first[glyph] = FONT_KERN_NONE; // índice de cobertura sem PairSet
            }
        }
        return true;
    }

    u32 class1_count = font_u16(data, 12);
    u32 class2_count = font_u16(data, 14);
    subtable->record_size = value_size;
    subtable->class2_count = (u16) class2_count;
    if (class1_count == 0 || class2_count == 0 ||
        !font_fits(data, 16, (u64) class1_count * class2_count * value_size)) {
        return false;
    }
    // Deslocamento 0 numa ClassDef: todos os glifos na classe 0.
    u32 classdef1_offset = font_u16(data, 8);
    u32 classdef2_offset = font_u16(data, 10);
    TempArena scratch = scratch_begin(&arena, 1);
    u16 *class1 = PUSH_ARRAY(scratch.arena, u16, glyph_count);
    bool valid = classdef1_offset == 0 ||
                 font_classdef_build(font_tail(data, classdef1_offset), glyph_count, class1);
    for (u32 glyph = 0; glyph < glyph_count; glyph++) {
        if (first[glyph] != FONT_KERN_NONE) {
            first[glyph] = class1[glyph] < class1_count ? class1[glyph] : (u16) FONT_KERN_NONE;
        }
    }
    scratch_end(scratch);
    u16 *second = PUSH_ARRAY(arena, u16, glyph_count);
    valid = valid && (classdef2_offset == 0 ||
                      font_classdef_build(font_tail(data, classdef2_offset), glyph_count, second));
    subtable->second_class = second;
    return valid;
}

// LangSys padrão do script `tag` (na ScriptList da GPOS ou da GSUB); vazio se o script não existe
// ou não tem LangSys padrão.
static Str8 font_layout_lang_sys(Str8 scripts, u32 tag)
{
    u32 count = font_u16(scripts, 0);
    for (u32 i = 0; i < count; i++) {
        u64 record = 2 + 6 * (u64) i;
        if (!font_fits(scripts, record, 6)) {
            break;
        }
        if (font_u32(scripts, record) == tag) {
            Str8 script = font_tail(scripts, font_u16(scripts, record + 4));
            u32 default_offset = font_u16(script, 0);
            return default_offset == 0 ? (Str8) {nullptr, 0} : font_tail(script, default_offset);
        }
    }
    return (Str8) {nullptr, 0};
}

// Marca em wanted[] os lookups dos recursos do LangSys (inclusive o obrigatório) cuja etiqueta
// está em `tags`. Devolve false se o limite de trabalho estourou.
static bool font_layout_mark_lookups(Str8 lang_sys, Str8 features, const u32 *tags, u32 tag_count,
                                     u32 lookup_count, bool *wanted, u32 *visits)
{
    u32 feature_count = font_u16(features, 0);
    u32 required = font_u16(lang_sys, 2); // 0xFFFF: nenhum
    u32 index_count = font_u16(lang_sys, 4);
    for (u32 i = 0; i <= index_count; i++) {
        u32 feature_index = i < index_count ? font_u16(lang_sys, 6 + 2 * (u64) i) : required;
        u64 record = 2 + 6 * (u64) feature_index;
        bool listed = false;
        for (u32 t = 0; t < tag_count && !listed; t++) {
            listed = font_u32(features, record) == tags[t];
        }
        if (feature_index >= feature_count || !listed) {
            continue;
        }
        Str8 feature = font_tail(features, font_u16(features, record + 4));
        u32 count = font_u16(feature, 2);
        for (u32 k = 0; k < count; k++) {
            if (++*visits > FONT_LAYOUT_MAX_VISITS) {
                return false;
            }
            u32 lookup = font_u16(feature, 4 + 2 * (u64) k);
            if (lookup < lookup_count) {
                wanted[lookup] = true;
            }
        }
    }
    return true;
}

static void font_gpos_load(Font_Face *face, Arena *arena, Str8 gpos)
{
    // Cabeçalho 1.x: scriptListOffset, featureListOffset e lookupListOffset em 4, 6 e 8.
    if (gpos.len < 10 || font_u16(gpos, 0) != 1) {
        return;
    }
    Str8 scripts = font_tail(gpos, font_u16(gpos, 4));
    Str8 features = font_tail(gpos, font_u16(gpos, 6));
    Str8 lookups = font_tail(gpos, font_u16(gpos, 8));
    Str8 lang_sys = font_layout_lang_sys(scripts, FONT_TAG('l', 'a', 't', 'n'));
    if (lang_sys.len == 0) {
        lang_sys = font_layout_lang_sys(scripts, FONT_TAG('D', 'F', 'L', 'T'));
    }
    u32 lookup_count = font_u16(lookups, 0);
    if (lang_sys.len == 0 || lookup_count == 0 || !font_fits(lookups, 2, 2 * (u64) lookup_count)) {
        return;
    }

    TempArena scratch = scratch_begin(&arena, 1);
    bool *wanted = PUSH_ARRAY(scratch.arena, bool, lookup_count);
    u32 visits = 0;
    static const u32 kern[] = {FONT_TAG('k', 'e', 'r', 'n')};
    bool within_limits = font_layout_mark_lookups(lang_sys, features, kern, ARRAY_COUNT(kern),
                                                  lookup_count, wanted, &visits);

    Font_KernSubtable subtables[FONT_KERN_MAX_SUBTABLES];
    Font_Lookup kern_lookups[FONT_KERN_MAX_SUBTABLES];
    u32 subtable_count = 0;
    u32 kern_lookup_count = 0;
    u64 start = arena_pos(arena);
    for (u32 i = 0; i < lookup_count && within_limits; i++) {
        if (!wanted[i]) {
            continue;
        }
        // Lookup: lookupType, lookupFlag, subTableCount e os deslocamentos das subtabelas.
        Str8 lookup = font_tail(lookups, font_u16(lookups, 2 + 2 * (u64) i));
        u32 type = font_u16(lookup, 0);
        u32 count = font_u16(lookup, 4);
        if ((type != FONT_GPOS_PAIR_ADJUSTMENT && type != FONT_GPOS_EXTENSION) ||
            !font_fits(lookup, 6, 2 * (u64) count)) {
            continue;
        }
        u32 first_subtable = subtable_count;
        for (u32 s = 0; s < count && within_limits; s++) {
            if (++visits > FONT_LAYOUT_MAX_VISITS) {
                within_limits = false;
                break;
            }
            Str8 data = font_tail(lookup, font_u16(lookup, 6 + 2 * (u64) s));
            if (type == FONT_GPOS_EXTENSION) {
                // Extensão: posFormat 1, extensionLookupType, extensionOffset (32 bits).
                if (font_u16(data, 0) != 1 || font_u16(data, 2) != FONT_GPOS_PAIR_ADJUSTMENT) {
                    continue;
                }
                data = font_tail(data, font_u32(data, 4));
            }
            if (subtable_count == FONT_KERN_MAX_SUBTABLES) {
                within_limits = false;
                break;
            }
            u64 mark = arena_pos(arena);
            if (font_kern_subtable_build(&subtables[subtable_count], data, face->glyph_count,
                                         arena)) {
                subtable_count++;
            } else {
                arena_pop_to(arena, mark);
            }
        }
        if (subtable_count > first_subtable) {
            kern_lookups[kern_lookup_count++] = (Font_Lookup) {
                .first_subtable = first_subtable,
                .subtable_count = subtable_count - first_subtable,
            };
        }
    }
    scratch_end(scratch);

    if (!within_limits) {
        // GPOS patológica: a face fica sem kerning em vez de ficar com parte dele.
        arena_pop_to(arena, start);
        return;
    }
    if (subtable_count == 0) {
        return;
    }
    face->kern_subtables = PUSH_ARRAY_NO_ZERO(arena, Font_KernSubtable, subtable_count);
    memcpy(face->kern_subtables, subtables, sizeof(Font_KernSubtable) * subtable_count);
    face->kern_subtable_count = subtable_count;
    face->kern_lookups = PUSH_ARRAY_NO_ZERO(arena, Font_Lookup, kern_lookup_count);
    memcpy(face->kern_lookups, kern_lookups, sizeof(Font_Lookup) * kern_lookup_count);
    face->kern_lookup_count = kern_lookup_count;
}

// ---- Consulta --------------------------------------------------------------------------

// true se a subtabela se aplica ao par; nesse caso, *value recebe o XAdvance (0 se ausente).
static bool font_kern_subtable_apply(const Font_KernSubtable *subtable, u32 left, u32 right,
                                     i32 *value)
{
    u32 first = subtable->first[left];
    if (first == FONT_KERN_NONE) {
        return false;
    }
    Str8 table = subtable->data;
    u64 record = 0;
    if (subtable->format == 1) {
        // PairSet: pairValueCount e registros {secondGlyph, valor 1, valor 2} ordenados.
        table = font_tail(table, font_u16(table, 10 + 2 * (u64) first));
        u32 lo = 0;
        u32 hi = font_u16(table, 0);
        bool found = false;
        while (lo < hi) {
            u32 mid = lo + (hi - lo) / 2;
            u64 at = 2 + (u64) mid * subtable->record_size;
            u32 glyph = font_u16(table, at);
            if (glyph < right) {
                lo = mid + 1;
            } else if (glyph > right) {
                hi = mid;
            } else {
                record = at + 2;
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    } else {
        u32 second = subtable->second_class[right];
        if (second >= subtable->class2_count) {
            return false;
        }
        record = 16 + ((u64) first * subtable->class2_count + second) * subtable->record_size;
    }
    *value =
        subtable->x_advance == FONT_KERN_NONE ? 0 : font_i16(table, record + subtable->x_advance);
    return true;
}

static i32 font_kerning_units(const Font_Face *face, u32 left, u32 right)
{
    if (left >= face->glyph_count || right >= face->glyph_count) {
        return 0;
    }
    i32 total = 0;
    for (u32 l = 0; l < face->kern_lookup_count; l++) {
        const Font_Lookup *lookup = &face->kern_lookups[l];
        for (u32 s = 0; s < lookup->subtable_count; s++) {
            i32 value = 0;
            if (font_kern_subtable_apply(&face->kern_subtables[lookup->first_subtable + s], left,
                                         right, &value)) {
                total += value;
                break;
            }
        }
    }
    return total;
}

f32 font_kerning(const Font_Face *face, u32 left_glyph, u32 right_glyph, f32 size_px)
{
    ASSERT(face != nullptr);
    // Só entre glifos da mesma face (a principal ou a mesma reserva).
    if (left_glyph >> FONT_GLYPH_FALLBACK_SHIFT != right_glyph >> FONT_GLYPH_FALLBACK_SHIFT) {
        return 0.0f;
    }
    const Font_Face *used = font_resolve(face, &left_glyph);
    (void) font_resolve(face, &right_glyph);
    return (f32) font_kerning_units(used, left_glyph, right_glyph) * font_scale(used, size_px);
}
