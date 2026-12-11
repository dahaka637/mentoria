// font_gsub.c — ligaduras da tabela GSUB: o que as sequências de emoji usam (font_glyph_at).
//
// Carga: escolhe o script 'latn' (na falta dele, 'DFLT') e o LangSys padrão dele, como a GPOS;
// junta os lookups dos recursos 'ccmp', 'liga' e 'rlig' sem repetição e em ordem crescente de
// índice; de cada lookup tipo 4 — ou tipo 7 (extensão) apontando para o tipo 4 — guarda as
// subtabelas LigatureSubst de formato 1 cujo cabeçalho cabe na tabela. As outras substituições
// (inclusive as contextuais, tipos 5 e 6) ficam de fora: no Noto Color Emoji, elas só trocam as
// sequências inválidas (um indicador regional sem par, uma bandeira de região desconhecida) pelo
// glifo da bandeira desconhecida; sem elas, essas saem como os caracteres soltos.
//
// Aplicação (font_gsub_ligate): os lookups em ordem; em cada um, da esquerda para a direita, a
// primeira subtabela cuja Coverage tem o glifo da posição e, no LigatureSet dele, a primeira
// ligadura cujos componentes vêm em seguida (a ordem de preferência da fonte) troca os glifos dela
// pelo glifo da ligadura; sem ligadura, a posição anda um glifo. As leituras dentro das
// subtabelas são todas verificadas: uma ligadura que aponta para fora não se aplica.

// Subtabelas de ligadura aproveitadas por face (o Noto Color Emoji usa 2).
#define FONT_LIG_MAX_SUBTABLES 64u

// Tipos de lookup usados.
enum {
    FONT_GSUB_LIGATURE = 4,
    FONT_GSUB_EXTENSION = 7,
};

static void font_gsub_load(Font_Face *face, Arena *arena, Str8 gsub)
{
    // Cabeçalho 1.x: scriptListOffset, featureListOffset e lookupListOffset em 4, 6 e 8.
    if (gsub.len < 10 || font_u16(gsub, 0) != 1) {
        return;
    }
    Str8 scripts = font_tail(gsub, font_u16(gsub, 4));
    Str8 features = font_tail(gsub, font_u16(gsub, 6));
    Str8 lookups = font_tail(gsub, font_u16(gsub, 8));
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
    static const u32 tags[] = {FONT_TAG('c', 'c', 'm', 'p'), FONT_TAG('l', 'i', 'g', 'a'),
                               FONT_TAG('r', 'l', 'i', 'g')};
    bool within_limits = font_layout_mark_lookups(lang_sys, features, tags, ARRAY_COUNT(tags),
                                                  lookup_count, wanted, &visits);

    Str8 subtables[FONT_LIG_MAX_SUBTABLES];
    Font_Lookup lig_lookups[FONT_LIG_MAX_SUBTABLES];
    u32 subtable_count = 0;
    u32 lig_lookup_count = 0;
    for (u32 i = 0; i < lookup_count && within_limits; i++) {
        if (!wanted[i]) {
            continue;
        }
        // Lookup: lookupType, lookupFlag, subTableCount e os deslocamentos das subtabelas.
        Str8 lookup = font_tail(lookups, font_u16(lookups, 2 + 2 * (u64) i));
        u32 type = font_u16(lookup, 0);
        u32 count = font_u16(lookup, 4);
        if ((type != FONT_GSUB_LIGATURE && type != FONT_GSUB_EXTENSION) ||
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
            if (type == FONT_GSUB_EXTENSION) {
                // Extensão: substFormat 1, extensionLookupType, extensionOffset (32 bits).
                if (font_u16(data, 0) != 1 || font_u16(data, 2) != FONT_GSUB_LIGATURE) {
                    continue;
                }
                data = font_tail(data, font_u32(data, 4));
            }
            // LigatureSubstFormat1: substFormat, coverageOffset, ligatureSetCount e os
            // deslocamentos dos LigatureSet.
            u32 set_count = font_u16(data, 4);
            if (font_u16(data, 0) != 1 || font_u16(data, 2) == 0 ||
                !font_fits(data, 6, 2 * (u64) set_count)) {
                continue;
            }
            if (subtable_count == FONT_LIG_MAX_SUBTABLES) {
                within_limits = false;
                break;
            }
            subtables[subtable_count++] = data;
        }
        if (subtable_count > first_subtable) {
            lig_lookups[lig_lookup_count++] = (Font_Lookup) {
                .first_subtable = first_subtable,
                .subtable_count = subtable_count - first_subtable,
            };
        }
    }
    scratch_end(scratch);

    // GSUB patológica: a face fica sem ligaduras em vez de ficar com parte delas.
    if (!within_limits || subtable_count == 0) {
        return;
    }
    face->lig_subtables = PUSH_ARRAY_NO_ZERO(arena, Str8, subtable_count);
    memcpy(face->lig_subtables, subtables, sizeof(Str8) * subtable_count);
    face->lig_subtable_count = subtable_count;
    face->lig_lookups = PUSH_ARRAY_NO_ZERO(arena, Font_Lookup, lig_lookup_count);
    memcpy(face->lig_lookups, lig_lookups, sizeof(Font_Lookup) * lig_lookup_count);
    face->lig_lookup_count = lig_lookup_count;
}

// A ligadura da subtabela que começa em glyphs[0], entre os `count` glifos: true com o glifo
// dela e quantos ela consome.
static bool font_gsub_ligature(const Font_Face *face, Str8 subtable, const u32 *glyphs, u32 count,
                               u32 *result, u32 *used)
{
    u32 index = 0;
    if (!font_coverage_find(font_tail(subtable, font_u16(subtable, 2)), glyphs[0], &index) ||
        index >= font_u16(subtable, 4)) {
        return false;
    }
    // LigatureSet: ligatureCount e os deslocamentos; Ligature: ligatureGlyph, componentCount e
    // os componentes depois do primeiro.
    Str8 set = font_tail(subtable, font_u16(subtable, 6 + 2 * (u64) index));
    u32 ligatures = font_u16(set, 0);
    for (u32 k = 0; k < ligatures; k++) {
        Str8 ligature = font_tail(set, font_u16(set, 2 + 2 * (u64) k));
        u32 components = font_u16(ligature, 2);
        if (components == 0 || components > count ||
            !font_fits(ligature, 4, 2 * ((u64) components - 1))) {
            continue;
        }
        bool match = true;
        for (u32 c = 1; c < components && match; c++) {
            match = font_u16(ligature, 4 + 2 * ((u64) c - 1)) == glyphs[c];
        }
        u32 glyph = font_u16(ligature, 0);
        if (match && glyph < face->glyph_count) {
            *result = glyph;
            *used = components;
            return true;
        }
    }
    return false;
}

static u32 font_gsub_ligate(const Font_Face *face, u32 *glyphs, u32 count)
{
    for (u32 l = 0; l < face->lig_lookup_count; l++) {
        const Font_Lookup *lookup = &face->lig_lookups[l];
        u32 out = 0;
        for (u32 at = 0; at < count;) {
            u32 result = glyphs[at];
            u32 used = 1;
            for (u32 s = 0; s < lookup->subtable_count; s++) {
                if (font_gsub_ligature(face, face->lig_subtables[lookup->first_subtable + s],
                                       glyphs + at, count - at, &result, &used)) {
                    break;
                }
            }
            glyphs[out++] = result;
            at += used;
        }
        count = out;
    }
    return count;
}
