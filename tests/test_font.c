// test_font.c — testes do módulo de fontes (src/font).
//
// Com o Inter embutido: carga, métricas, cmap, kerning (valores de referência conferidos com
// o HarfBuzz 0.57, recurso 'kern' ligado e os demais desligados), shaping, rasterização de
// glifos e cache. Com uma fonte sintética montada aqui byte a byte: o que o Inter não usa
// (cmap formato 4, loca curta, hmtx com menos métricas que glifos, compostos com escala e
// matriz, casamento de pontos, ciclos, profundidade, ClassDef formato 1, outros
// ValueFormats). E robustez: prefixos truncados e milhares de mutações do arquivo.

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"

#include "test.h"

#include "fuzz_corpus.inc"
#include "fuzz_font.inc"

#include <stdlib.h>

static const u8 inter_regular[] = {
#embed "../assets/fonts/Inter-Regular.ttf"
};
static const u8 inter_medium[] = {
#embed "../assets/fonts/Inter-Medium.ttf"
};
static const u8 inter_semibold[] = {
#embed "../assets/fonts/Inter-SemiBold.ttf"
};
static const u8 noto_emoji[] = {
#embed "../assets/fonts/NotoColorEmoji-Regular.ttf"
};
static const u8 last_resort[] = {
#embed "../assets/fonts/LastResortHE-Regular.ttf"
};
static const u8 noto_symbols2[] = {
#embed "../assets/fonts/NotoSansSymbols2-Regular.ttf"
};

#define UNITS_PER_EM 2048.0f // Inter: com size_px = 2048, 1 px = 1 unidade

// Valores de referência por peso. Kerning e larguras em unidades da fonte.
typedef struct Weight {
    const char *name;
    Str8 file;
    i32 kern_to, kern_av, kern_va, kern_ty, kern_at, kern_lt, kern_yo, kern_lower_av;
    f32 width_questoes, width_avatar, width_phrase, width_menu, width_digits;
} Weight;

static Weight test_weights[3];

static void test_weights_init(void)
{
    test_weights[0] = (Weight) {
        "Inter Regular",
        str8(inter_regular, sizeof(inter_regular)),
        -160,
        -140,
        -104,
        -128,
        -174,
        -197,
        -157,
        -30,
        9205,
        16586,
        60286,
        63498,
        22198,
    };
    test_weights[1] = (Weight) {
        "Inter Medium", str8(inter_medium, sizeof(inter_medium)),
        -160,           -147,
        -110,           -128,
        -177,           -193,
        -179,           -32,
        9332,           16768,
        60751,          63947,
        22573,
    };
    test_weights[2] = (Weight) {
        "Inter SemiBold",
        str8(inter_semibold, sizeof(inter_semibold)),
        -160,
        -154,
        -116,
        -128,
        -179,
        -190,
        -202,
        -34,
        9459,
        16948,
        61216,
        64396,
        22940,
    };
}

#define TEXT_PHRASE S8("Questões de Língua Portuguesa — ação, coração, você, à, É…")
#define TEXT_MENU   S8("Hoje  Edital  Notas  Questões  Materiais  Evolução  Configurações")

static Font_Face *load_or_fail(Arena *arena, Str8 file, Str8 name)
{
    Font_LoadResult result = font_face_load(arena, file, name);
    if (result.face == nullptr) {
        fprintf(stderr, "falha ao carregar %.*s: %.*s\n", (int) name.len, (const char *) name.data,
                (int) result.error.len, (const char *) result.error.data);
    }
    return result.face;
}

static u32 glyph_of(const Font_Face *face, u32 codepoint)
{
    return font_glyph_index(face, codepoint);
}

static i32 kern_units(const Font_Face *face, u32 left, u32 right)
{
    return (i32) font_kerning(face, glyph_of(face, left), glyph_of(face, right), UNITS_PER_EM);
}

static f64 bitmap_area(Font_GlyphBitmap bitmap)
{
    u64 sum = 0;
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = 0; x < bitmap.width; x++) {
            sum += bitmap.coverage[y * bitmap.stride + x];
        }
    }
    return (f64) sum / 255.0;
}

// Centro de massa da cobertura, em pixels relativos à origem do glifo.
static V2 bitmap_centroid(Font_GlyphBitmap bitmap)
{
    f64 sum = 0.0;
    f64 sx = 0.0;
    f64 sy = 0.0;
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = 0; x < bitmap.width; x++) {
            f64 c = bitmap.coverage[y * bitmap.stride + x];
            sum += c;
            sx += c * (x + 0.5);
            sy += c * (y + 0.5);
        }
    }
    if (sum == 0.0) {
        return v2(0.0f, 0.0f);
    }
    return v2((f32) (sx / sum) + (f32) bitmap.offset_x, (f32) (sy / sum) + (f32) bitmap.offset_y);
}

// Verifica que a máscara é um retângulo cheio (todos os pixels 255).
static bool bitmap_is_full(Font_GlyphBitmap bitmap)
{
    if (bitmap.coverage == nullptr) {
        return false;
    }
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = 0; x < bitmap.width; x++) {
            if (bitmap.coverage[y * bitmap.stride + x] != 255) {
                return false;
            }
        }
    }
    return true;
}

// ---- Carga e métricas ----------------------------------------------------------------------

TEST(test_load_inter)
{
    Arena *arena = arena_create(0);
    for (u32 w = 0; w < ARRAY_COUNT(test_weights); w++) {
        Str8 name = str8_cstr(test_weights[w].name);
        Font_LoadResult result = font_face_load(arena, test_weights[w].file, name);
        CHECK(result.face != nullptr);
        CHECK(result.error.len == 0);
        if (result.face != nullptr) {
            CHECK_STR8(font_face_name(result.face), name);
            CHECK_EQ_INT(result.face->units_per_em, 2048);
            // 2859: os glifos que o cmap alcança (sem as alternativas da GSUB, que o app não
            // aplica: scripts/recortar_fontes.py); 2937 no arquivo original.
            CHECK_EQ_INT(result.face->glyph_count, 2859);
            CHECK_EQ_INT(result.face->cmap_format, FONT_CMAP_GROUPS);
            CHECK_EQ_INT(result.face->kern_lookup_count, 3);
            CHECK_EQ_INT(result.face->kern_subtable_count, 5);
        }
    }
    arena_destroy(arena);
}

TEST(test_load_rejects_garbage)
{
    Arena *arena = arena_create(0);
    u64 before = arena_pos(arena);
    static const u8 otto[16] = {'O', 'T', 'T', 'O'};
    static const u8 ttc[16] = {'t', 't', 'c', 'f'};
    static const u8 zeros[64] = {0};
    static const u8 no_tables[12] = {0x00, 0x01, 0x00, 0x00};
    static const u8 short_directory[12] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x09};
    const Str8 files[] = {
        str8(nullptr, 0),
        str8(otto, sizeof(otto)),
        str8(ttc, sizeof(ttc)),
        str8(zeros, sizeof(zeros)),
        str8(no_tables, sizeof(no_tables)),
        str8(short_directory, sizeof(short_directory)),
    };
    for (u32 i = 0; i < ARRAY_COUNT(files); i++) {
        Font_LoadResult result = font_face_load(arena, files[i], S8("lixo"));
        CHECK(result.face == nullptr);
        CHECK(result.error.len > 0);
    }
    // A face recusada não deixa nada na arena além das mensagens.
    CHECK(arena_pos(arena) - before < 1024);
    arena_destroy(arena);
}

TEST(test_vertical_metrics)
{
    Arena *arena = arena_create(0);
    Font_Face *face = load_or_fail(arena, test_weights[0].file, S8("Inter"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    // Inter liga USE_TYPO_METRICS: sTypoAscender 1984, sTypoDescender -494, sTypoLineGap 0.
    Font_VMetrics m = font_vmetrics(face, UNITS_PER_EM);
    CHECK_NEAR(m.ascent, 1984.0, 1e-3);
    CHECK_NEAR(m.descent, 494.0, 1e-3);
    CHECK_NEAR(m.line_gap, 0.0, 1e-6);
    CHECK_NEAR(m.line_height, 2478.0, 1e-3);
    Font_VMetrics small = font_vmetrics(face, 14.0f);
    CHECK_NEAR(small.ascent, 1984.0 * 14.0 / 2048.0, 1e-4);
    CHECK_NEAR(small.descent, 494.0 * 14.0 / 2048.0, 1e-4);
    CHECK(small.line_height == small.ascent + small.descent + small.line_gap);
    arena_destroy(arena);
}

// ---- cmap --------------------------------------------------------------------------------

TEST(test_glyph_index)
{
    Arena *arena = arena_create(0);
    for (u32 w = 0; w < ARRAY_COUNT(test_weights); w++) {
        Font_Face *face = load_or_fail(arena, test_weights[w].file, S8("Inter"));
        if (face == nullptr) {
            CHECK(false);
            continue;
        }
        static const u32 present[] = {'A', 0xE1, 0xE7, 0xE3, 0xC9, 0x2026, 0x2014, ' ', 0x1F852};
        for (u32 i = 0; i < ARRAY_COUNT(present); i++) {
            CHECK(glyph_of(face, present[i]) != 0);
        }
        CHECK(glyph_of(face, 'A') != glyph_of(face, 0xC1)); // 'A' e 'Á' são glifos distintos
        // O Inter 4.1 não tem U+FFFD: o caractere de substituição cai no .notdef (glifo 0),
        // que tem contorno visível (uma caixa) e avanço.
        CHECK_EQ_INT(glyph_of(face, UTF8_REPLACEMENT_CHAR), 0);
        CHECK_EQ_INT(glyph_of(face, 0x10FFFD), 0);
        CHECK_EQ_INT(glyph_of(face, 0x110000), 0);
        CHECK_EQ_INT(glyph_of(face, 0xFFFFFFFF), 0);
        CHECK_EQ_INT(glyph_of(face, 0x0378), 0); // não atribuído

        // A tabela direta dá o mesmo resultado que a busca binária no cmap.
        bool same = true;
        for (u32 c = 0; c < FONT_CMAP_DIRECT_COUNT; c++) {
            same = same && face->cmap_direct[c] == font_cmap_lookup(face, c);
        }
        CHECK(same);
    }
    arena_destroy(arena);
}

// Desabilita os registros de cmap de formato 12 numa cópia da fonte, forçando o formato 4.
static void cmap_disable_format12(u8 *file, u64 len)
{
    Str8 data = str8(file, len);
    u32 table_count = font_u16(data, 4);
    for (u32 i = 0; i < table_count; i++) {
        u64 record = 12 + 16 * (u64) i;
        if (font_u32(data, record) != FONT_TAG('c', 'm', 'a', 'p')) {
            continue;
        }
        u64 cmap = font_u32(data, record + 8);
        u32 count = font_u16(data, cmap + 2);
        for (u32 k = 0; k < count; k++) {
            u64 at = cmap + 4 + 8 * (u64) k;
            u64 subtable = cmap + font_u32(data, at + 4);
            if (font_u16(data, subtable) == 12) {
                file[at + 2] = 0x00; // encodingID 99: não reconhecido
                file[at + 3] = 99;
            }
        }
    }
}

TEST(test_cmap_format4_matches_format12)
{
    Arena *arena = arena_create(0);
    u8 *copy = PUSH_ARRAY_NO_ZERO(arena, u8, sizeof(inter_regular));
    memcpy(copy, inter_regular, sizeof(inter_regular));
    cmap_disable_format12(copy, sizeof(inter_regular));
    Font_Face *full = load_or_fail(arena, test_weights[0].file, S8("formato 12"));
    Font_Face *bmp = load_or_fail(arena, str8(copy, sizeof(inter_regular)), S8("formato 4"));
    if (full == nullptr || bmp == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    CHECK_EQ_INT(bmp->cmap_format, FONT_CMAP_SEGMENTS);
    u32 mismatches = 0;
    for (u32 c = 0; c <= 0xFFFF; c++) {
        mismatches += glyph_of(full, c) != glyph_of(bmp, c);
    }
    CHECK_EQ_INT(mismatches, 0);
    CHECK_EQ_INT(glyph_of(bmp, 0x1F852), 0); // fora do BMP o formato 4 não mapeia nada
    arena_destroy(arena);
}

// ---- Avanços e kerning -----------------------------------------------------------------------

TEST(test_advances)
{
    Arena *arena = arena_create(0);
    Font_Face *face = load_or_fail(arena, test_weights[0].file, S8("Inter"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    CHECK_NEAR(font_glyph_advance(face, glyph_of(face, ' '), UNITS_PER_EM), 576.0, 1e-3);
    CHECK_NEAR(font_glyph_advance(face, glyph_of(face, 'A'), UNITS_PER_EM), 1413.0, 1e-3);
    CHECK_NEAR(font_glyph_advance(face, glyph_of(face, 'A'), 14.0f), 1413.0 * 14.0 / 2048.0, 1e-4);
    CHECK(font_glyph_advance(face, 0, 14.0f) > 0.0f);      // .notdef
    CHECK(font_glyph_advance(face, 99999, 14.0f) == 0.0f); // glifo inexistente
    arena_destroy(arena);
}

TEST(test_kerning)
{
    Arena *arena = arena_create(0);
    for (u32 w = 0; w < ARRAY_COUNT(test_weights); w++) {
        const Weight *weight = &test_weights[w];
        Font_Face *face = load_or_fail(arena, weight->file, str8_cstr(weight->name));
        if (face == nullptr) {
            CHECK(false);
            continue;
        }
        CHECK_EQ_INT(kern_units(face, 'T', 'o'), weight->kern_to);
        CHECK_EQ_INT(kern_units(face, 'A', 'V'), weight->kern_av);
        CHECK_EQ_INT(kern_units(face, 'V', 'a'), weight->kern_va);
        CHECK_EQ_INT(kern_units(face, 'T', 'y'), weight->kern_ty);
        CHECK_EQ_INT(kern_units(face, 'A', 'T'), weight->kern_at);
        CHECK_EQ_INT(kern_units(face, 'L', 'T'), weight->kern_lt);
        CHECK_EQ_INT(kern_units(face, 'Y', 'o'), weight->kern_yo);
        CHECK_EQ_INT(kern_units(face, 'a', 'v'), weight->kern_lower_av);
        CHECK_EQ_INT(kern_units(face, 'T', 0xF4), weight->kern_to); // "Tô" usa a classe de 'o'
        CHECK_EQ_INT(kern_units(face, 'o', 'o'), 0);
        CHECK_EQ_INT(kern_units(face, 'H', 'H'), 0);
        CHECK_EQ_INT(kern_units(face, 'n', 'o'), 0);
        CHECK(font_kerning(face, glyph_of(face, 'T'), glyph_of(face, 'o'), 14.0f) < 0.0f);
        CHECK(font_kerning(face, 99999, glyph_of(face, 'o'), 14.0f) == 0.0f);
        CHECK(font_kerning(face, glyph_of(face, 'T'), 99999, 14.0f) == 0.0f);
    }
    arena_destroy(arena);
}

// ---- Shaping -------------------------------------------------------------------------------

TEST(test_shape_and_measure)
{
    Arena *arena = arena_create(0);
    for (u32 w = 0; w < ARRAY_COUNT(test_weights); w++) {
        const Weight *weight = &test_weights[w];
        Font_Face *face = load_or_fail(arena, weight->file, str8_cstr(weight->name));
        if (face == nullptr) {
            CHECK(false);
            continue;
        }
        Font_Run run = font_shape(arena, face, UNITS_PER_EM, S8("Questões"));
        CHECK_EQ_INT(run.count, 8);
        CHECK(run.width == font_measure(face, UNITS_PER_EM, S8("Questões")));
        CHECK_NEAR(run.width, weight->width_questoes, 1e-3);
        if (run.count == 8) {
            CHECK_EQ_INT(run.glyphs[0].codepoint, 'Q');
            CHECK_EQ_INT(run.glyphs[5].codepoint, 0xF5); // õ
            CHECK_EQ_INT(run.glyphs[5].byte_offset, 5);
            CHECK_EQ_INT(run.glyphs[6].byte_offset, 7); // õ ocupa dois bytes
            CHECK(run.glyphs[0].x == 0.0f);
            Font_Glyph last = run.glyphs[7];
            CHECK_NEAR(last.x + last.advance, run.width, 1e-2);
        }

        struct {
            Str8 text;
            f32 width;
            u32 count;
        } cases[] = {
            {S8("AVATAR Tô Vá Ty"), weight->width_avatar, 15},
            {TEXT_PHRASE, weight->width_phrase, 58},
            {TEXT_MENU, weight->width_menu, 65},
            {S8("0123456789  00:00:00"), weight->width_digits, 20},
        };
        for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
            Font_Run r = font_shape(arena, face, UNITS_PER_EM, cases[i].text);
            CHECK_EQ_INT(r.count, cases[i].count);
            CHECK_NEAR(r.width, cases[i].width, 1e-3);
            // Mesma largura em qualquer tamanho, bit a bit.
            static const f32 sizes[] = {12.0f, 13.5f, 14.0f, 15.0f, 22.0f, 26.0f, 16.875f, 52.0f};
            for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
                Font_Run sized = font_shape(arena, face, sizes[s], cases[i].text);
                CHECK(sized.width == font_measure(face, sizes[s], cases[i].text));
            }
        }
    }
    arena_destroy(arena);
}

TEST(test_shape_controls_and_invalid_utf8)
{
    Arena *arena = arena_create(0);
    Font_Face *face = load_or_fail(arena, test_weights[0].file, S8("Inter"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    // Controles C0, DEL e C1 (U+0085) não geram glifo nem avanço; o kerning liga T e o.
    Str8 with_controls = S8("\tT\r\n\x7F\xC2\x85o\x01");
    Font_Run run = font_shape(arena, face, 14.0f, with_controls);
    CHECK_EQ_INT(run.count, 2);
    CHECK(run.width == font_measure(face, 14.0f, S8("To")));
    CHECK(run.width == font_measure(face, 14.0f, with_controls));
    if (run.count == 2) {
        CHECK_EQ_INT(run.glyphs[0].byte_offset, 1);
        CHECK_EQ_INT(run.glyphs[1].byte_offset, 7);
    }

    // UTF-8 inválido vira U+FFFD (no Inter, o .notdef).
    Str8 invalid = S8("a\xFF"
                      "b\xE2\x82"
                      "c\xC0\xAF");
    run = font_shape(arena, face, 14.0f, invalid);
    static const u32 expected[] = {'a', 0xFFFD, 'b', 0xFFFD, 'c', 0xFFFD, 0xFFFD};
    CHECK_EQ_INT(run.count, ARRAY_COUNT(expected));
    for (u32 i = 0; i < run.count && i < ARRAY_COUNT(expected); i++) {
        CHECK_EQ_INT(run.glyphs[i].codepoint, expected[i]);
    }
    if (run.count > 1) {
        CHECK_EQ_INT(run.glyphs[1].glyph, 0);
        CHECK(run.glyphs[1].advance > 0.0f);
    }
    CHECK(run.width == font_measure(face, 14.0f, invalid));

    // Vazio e só controles.
    run = font_shape(arena, face, 14.0f, S8(""));
    CHECK(run.count == 0 && run.width == 0.0f && run.glyphs == nullptr);
    run = font_shape(arena, face, 14.0f, S8("\n\n\t"));
    CHECK(run.count == 0 && run.width == 0.0f);
    CHECK(font_measure(face, 14.0f, S8("")) == 0.0f);
    arena_destroy(arena);
}

// ---- Rasterização e cache ------------------------------------------------------------------

TEST(test_raster_glyphs)
{
    Arena *arena = arena_create(0);
    Font_Face *face = load_or_fail(arena, test_weights[0].file, S8("Inter"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    Font_Cache *cache = font_cache_create(0);
    const f32 size = 102.4f; // 0,05 px por unidade
    const f64 scale = 0.05;

    // 'o': caixa (104, -24)-(1124, 1132), área 507873 unidades²; a cobertura é simétrica.
    Font_GlyphBitmap o = font_cache_glyph(cache, face, glyph_of(face, 'o'), size, 0, 0xFF000000u);
    CHECK(o.coverage != nullptr && o.width > 0 && o.height > 0);
    CHECK_EQ_INT(o.offset_x, 5);   // floor(104 · 0,05)
    CHECK_EQ_INT(o.offset_y, -57); // floor(-1132 · 0,05)
    CHECK_EQ_INT(o.width, 57 - 5);
    CHECK_EQ_INT(o.height, 2 - -57); // ceil(24 · 0,05) = 2
    CHECK_NEAR(bitmap_area(o), 507873.0 * scale * scale, 507873.0 * scale * scale * 0.005);
    V2 centroid = bitmap_centroid(o);
    CHECK_NEAR(centroid.x, (104.0 + 1124.0) / 2.0 * scale, 0.05);
    CHECK_NEAR(centroid.y, -(1132.0 - 24.0) / 2.0 * scale, 0.05);

    // 'l': a haste (158, 0)-(338, 1490); área 268200 unidades².
    Font_GlyphBitmap l = font_cache_glyph(cache, face, glyph_of(face, 'l'), size, 0, 0xFF000000u);
    CHECK_NEAR(bitmap_area(l), 268200.0 * scale * scale, 0.5);
    CHECK_EQ_INT(l.offset_x, 7);
    CHECK_EQ_INT(l.width, 17 - 7);
    CHECK_EQ_INT(l.offset_y, -75); // floor(-1490 · 0,05) = -74,5 → -75
    CHECK_EQ_INT(l.height, 75);

    // 'á' é composto ('a' + acento): a área é a soma das partes (que não se sobrepõem).
    Str8 aacute = font_glyph_data(face, glyph_of(face, 0xE1));
    CHECK(aacute.len >= 10 && font_i16(aacute, 0) < 0);
    Font_GlyphBitmap composite =
        font_cache_glyph(cache, face, glyph_of(face, 0xE1), size, 0, 0xFF000000u);
    Font_GlyphBitmap a = font_cache_glyph(cache, face, glyph_of(face, 'a'), size, 0, 0xFF000000u);
    f64 expected = (549545.0 + 51156.0) * scale * scale;
    CHECK_NEAR(bitmap_area(composite), expected, expected * 0.005);
    CHECK(bitmap_area(composite) > bitmap_area(a) + 100.0);
    CHECK(composite.offset_y < a.offset_y - 15); // o acento sobe acima da altura-x
    CHECK_EQ_INT(composite.offset_x, a.offset_x);

    // Espaço: sem contorno.
    Font_GlyphBitmap space =
        font_cache_glyph(cache, face, glyph_of(face, ' '), size, 0, 0xFF000000u);
    CHECK(space.coverage == nullptr && space.width == 0 && space.height == 0);

    // .notdef tem contorno (é o que aparece no lugar de U+FFFD).
    Font_GlyphBitmap notdef = font_cache_glyph(cache, face, 0, 14.0f, 0, 0xFF000000u);
    CHECK(notdef.coverage != nullptr && bitmap_area(notdef) > 10.0);

    // Glifo inexistente e tamanhos inválidos: máscara vazia.
    CHECK(font_cache_glyph(cache, face, 99999, 14.0f, 0, 0xFF000000u).coverage == nullptr);
    CHECK(font_cache_glyph(cache, face, glyph_of(face, 'o'), 0.0f, 0, 0xFF000000u).coverage ==
          nullptr);
    CHECK(font_cache_glyph(cache, face, glyph_of(face, 'o'), -3.0f, 0, 0xFF000000u).coverage ==
          nullptr);
    CHECK(font_cache_glyph(cache, face, glyph_of(face, 'o'), NAN, 0, 0xFF000000u).coverage ==
          nullptr);
    CHECK(font_cache_glyph(cache, face, glyph_of(face, 'o'), 1e9f, 0, 0xFF000000u).coverage ==
          nullptr);
    font_cache_destroy(cache);
    arena_destroy(arena);
}

TEST(test_subpixel_offset)
{
    Arena *arena = arena_create(0);
    Font_Face *face = load_or_fail(arena, test_weights[0].file, S8("Inter"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    Font_Cache *cache = font_cache_create(0);

    // 'l' é o retângulo (158, 0)-(338, 1490). Numa linha cheia, cada coluna c recebe a
    // sobreposição exata de [c, c + 1) com a haste deslocada de subpixel / 4 px.
    const f64 scale = 14.0 / 2048.0;
    u32 l = glyph_of(face, 'l');
    for (u32 s = 0; s < FONT_SUBPIXEL_STEPS; s++) {
        Font_GlyphBitmap b = font_cache_glyph(cache, face, l, 14.0f, s, 0xFF000000u);
        f64 shift = (f64) s / FONT_SUBPIXEL_STEPS;
        f64 left = 158.0 * scale + shift;
        f64 right = 338.0 * scale + shift;
        CHECK_EQ_INT(b.offset_x, (i32) floor(left));
        CHECK_EQ_INT(b.width, (i32) ceil(right) - (i32) floor(left));
        i32 row = b.height / 2;
        for (i32 c = 0; c < b.width; c++) {
            f64 px = (f64) (b.offset_x + c);
            f64 overlap = MAX(0.0, MIN(px + 1.0, right) - MAX(px, left));
            i32 expected = (i32) (overlap * 255.0 + 0.5);
            CHECK(abs((i32) b.coverage[row * b.stride + c] - expected) <= 1);
        }
    }

    // Glifo grande e curvo: o centro de massa anda subpixel / 4 px e a área não muda.
    u32 o = glyph_of(face, 'o');
    Font_GlyphBitmap base = font_cache_glyph(cache, face, o, 102.4f, 0, 0xFF000000u);
    V2 base_centroid = bitmap_centroid(base);
    f64 base_area = bitmap_area(base);
    for (u32 s = 1; s < FONT_SUBPIXEL_STEPS; s++) {
        Font_GlyphBitmap shifted = font_cache_glyph(cache, face, o, 102.4f, s, 0xFF000000u);
        V2 centroid = bitmap_centroid(shifted);
        CHECK_NEAR(centroid.x - base_centroid.x, (f64) s / FONT_SUBPIXEL_STEPS, 0.01);
        CHECK_NEAR(centroid.y, base_centroid.y, 0.005);
        CHECK_NEAR(bitmap_area(shifted), base_area, base_area * 0.001);
    }
    font_cache_destroy(cache);
    arena_destroy(arena);
}

TEST(test_cache)
{
    Arena *arena = arena_create(0);
    Font_Face *regular = load_or_fail(arena, test_weights[0].file, S8("Regular"));
    Font_Face *medium = load_or_fail(arena, test_weights[1].file, S8("Medium"));
    if (regular == nullptr || medium == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    u32 glyph = glyph_of(regular, 'g');

    Font_Cache *cache = font_cache_create(0);
    Font_GlyphBitmap first = font_cache_glyph(cache, regular, glyph, 14.0f, 1, 0xFF000000u);
    Font_GlyphBitmap again = font_cache_glyph(cache, regular, glyph, 14.0f, 1, 0xFF000000u);
    CHECK(first.coverage != nullptr && first.coverage == again.coverage);
    // Tamanhos que caem no mesmo 1/64 px usam a mesma máscara; chaves diferentes, não.
    CHECK(font_cache_glyph(cache, regular, glyph, 14.004f, 1, 0xFF000000u).coverage ==
          first.coverage);
    CHECK(font_cache_glyph(cache, regular, glyph, 14.02f, 1, 0xFF000000u).coverage !=
          first.coverage);
    CHECK(font_cache_glyph(cache, regular, glyph, 14.0f, 2, 0xFF000000u).coverage !=
          first.coverage);
    CHECK(font_cache_glyph(cache, medium, glyph, 14.0f, 1, 0xFF000000u).coverage != first.coverage);
    // Dentro do orçamento, o quadro seguinte mantém tudo.
    font_cache_begin_frame(cache);
    CHECK(font_cache_glyph(cache, regular, glyph, 14.0f, 1, 0xFF000000u).coverage ==
          first.coverage);

    // Muitas entradas: a tabela cresce (carga máxima 1/2) e todas continuam encontráveis.
    const u8 *masks[1500];
    for (u32 i = 0; i < ARRAY_COUNT(masks); i++) {
        masks[i] = font_cache_glyph(cache, regular, 1 + i, 9.0f + (f32) (i % 7), i % 4, 0xFF000000u)
                       .coverage;
    }
    CHECK(cache->slot_count >= 4 * FONT_CACHE_INITIAL_SLOTS);
    CHECK(2 * cache->used_count <= cache->slot_count);
    bool stable = true;
    for (u32 i = 0; i < ARRAY_COUNT(masks); i++) {
        stable = stable &&
                 font_cache_glyph(cache, regular, 1 + i, 9.0f + (f32) (i % 7), i % 4, 0xFF000000u)
                         .coverage == masks[i];
    }
    CHECK(stable);
    font_cache_destroy(cache);

    // Orçamento minúsculo: o quadro seguinte começa com o cache vazio, e a máscara refeita é
    // igual à anterior.
    cache = font_cache_create(1);
    first = font_cache_glyph(cache, regular, glyph, 14.0f, 0, 0xFF000000u);
    u8 copy[4096];
    u64 bytes = (u64) first.stride * (u64) first.height;
    CHECK(bytes <= sizeof(copy));
    memcpy(copy, first.coverage, MIN(bytes, sizeof(copy)));
    CHECK(font_cache_glyph(cache, regular, glyph, 14.0f, 0, 0xFF000000u).coverage ==
          first.coverage);
    CHECK_EQ_INT(cache->used_count, 1);
    font_cache_begin_frame(cache);
    CHECK_EQ_INT(cache->used_count, 0);
    CHECK_EQ_INT(arena_pos(cache->arena) - cache->base,
                 sizeof(Font_CacheSlot) * FONT_CACHE_INITIAL_SLOTS);
    Font_GlyphBitmap redone = font_cache_glyph(cache, regular, glyph, 14.0f, 0, 0xFF000000u);
    CHECK_EQ_INT(cache->used_count, 1);
    CHECK(redone.width == first.width && redone.height == first.height);
    CHECK(memcmp(redone.coverage, copy, MIN(bytes, sizeof(copy))) == 0);
    font_cache_destroy(cache);
    font_cache_destroy(nullptr);
    arena_destroy(arena);
}

// ---- Fonte sintética -------------------------------------------------------------------------

typedef struct Bytes {
    u8 data[8192];
    u32 len;
} Bytes;

static void put_u8(Bytes *b, u32 value)
{
    ASSERT(b->len < sizeof(b->data));
    b->data[b->len++] = (u8) value;
}
static void put_u16(Bytes *b, u32 value)
{
    put_u8(b, (value >> 8u) & 0xFFu);
    put_u8(b, value & 0xFFu);
}
static void put_i16(Bytes *b, i32 value) { put_u16(b, (u32) value & 0xFFFFu); }
static void put_u32(Bytes *b, u32 value)
{
    put_u16(b, value >> 16u);
    put_u16(b, value & 0xFFFFu);
}
static void put_bytes(Bytes *b, const Bytes *other)
{
    for (u32 i = 0; i < other->len; i++) {
        put_u8(b, other->data[i]);
    }
}
static void patch_u16(Bytes *b, u32 at, u32 value)
{
    b->data[at] = (u8) (value >> 8u);
    b->data[at + 1] = (u8) value;
}

typedef struct SynthPoint {
    i32 x, y;
    bool on;
} SynthPoint;

// Glifo simples com flags e coordenadas na forma mais curta (deltas de 1 byte com sinal na
// flag, repetidos ou de 2 bytes) e flags iguais consecutivas comprimidas com REPEAT.
static void put_simple_glyph(Bytes *b, const SynthPoint *points, const u32 *ends, u32 contours)
{
    u32 count = ends[contours - 1] + 1;
    i32 x_min = points[0].x, x_max = points[0].x, y_min = points[0].y, y_max = points[0].y;
    for (u32 i = 1; i < count; i++) {
        x_min = MIN(x_min, points[i].x);
        x_max = MAX(x_max, points[i].x);
        y_min = MIN(y_min, points[i].y);
        y_max = MAX(y_max, points[i].y);
    }
    put_i16(b, (i32) contours);
    put_i16(b, x_min);
    put_i16(b, y_min);
    put_i16(b, x_max);
    put_i16(b, y_max);
    for (u32 c = 0; c < contours; c++) {
        put_u16(b, ends[c]);
    }
    put_u16(b, 0); // sem instruções

    u8 flags[64];
    Bytes xs = {0};
    Bytes ys = {0};
    i32 px = 0;
    i32 py = 0;
    for (u32 i = 0; i < count; i++) {
        i32 dx = points[i].x - px;
        i32 dy = points[i].y - py;
        u8 flag = points[i].on ? FONT_POINT_ON_CURVE : 0;
        if (dx == 0) {
            flag |= FONT_POINT_X_SAME_OR_POSITIVE;
        } else if (dx > -256 && dx < 256) {
            flag |= FONT_POINT_X_SHORT | (dx > 0 ? FONT_POINT_X_SAME_OR_POSITIVE : 0);
            put_u8(&xs, (u32) (dx > 0 ? dx : -dx));
        } else {
            put_i16(&xs, dx);
        }
        if (dy == 0) {
            flag |= FONT_POINT_Y_SAME_OR_POSITIVE;
        } else if (dy > -256 && dy < 256) {
            flag |= FONT_POINT_Y_SHORT | (dy > 0 ? FONT_POINT_Y_SAME_OR_POSITIVE : 0);
            put_u8(&ys, (u32) (dy > 0 ? dy : -dy));
        } else {
            put_i16(&ys, dy);
        }
        flags[i] = flag;
        px = points[i].x;
        py = points[i].y;
    }
    for (u32 i = 0; i < count;) {
        u32 run = 1;
        while (i + run < count && flags[i + run] == flags[i]) {
            run++;
        }
        if (run > 1) {
            put_u8(b, flags[i] | FONT_POINT_REPEAT);
            put_u8(b, run - 1);
        } else {
            put_u8(b, flags[i]);
        }
        i += run;
    }
    put_bytes(b, &xs);
    put_bytes(b, &ys);
}

typedef struct SynthComponent {
    u32 glyph;
    u32 flags; // sem MORE (posto automaticamente)
    i32 arg1, arg2;
    f32 matrix[4]; // conforme a flag de escala; F2Dot14
} SynthComponent;

static void put_f2dot14(Bytes *b, f32 value) { put_i16(b, (i32) lroundf(value * 16384.0f)); }

static void put_composite_glyph(Bytes *b, const SynthComponent *components, u32 count)
{
    put_i16(b, -1);
    for (u32 i = 0; i < 4; i++) {
        put_i16(b, 0); // caixa (não usada pelo leitor)
    }
    for (u32 i = 0; i < count; i++) {
        const SynthComponent *c = &components[i];
        put_u16(b, c->flags | (i + 1 < count ? FONT_COMPONENT_MORE : 0));
        put_u16(b, c->glyph);
        if ((c->flags & FONT_COMPONENT_ARGS_ARE_WORDS) != 0) {
            put_i16(b, c->arg1);
            put_i16(b, c->arg2);
        } else {
            put_u8(b, (u32) c->arg1 & 0xFFu);
            put_u8(b, (u32) c->arg2 & 0xFFu);
        }
        if ((c->flags & FONT_COMPONENT_SCALE) != 0) {
            put_f2dot14(b, c->matrix[0]);
        } else if ((c->flags & FONT_COMPONENT_XY_SCALE) != 0) {
            put_f2dot14(b, c->matrix[0]);
            put_f2dot14(b, c->matrix[3]);
        } else if ((c->flags & FONT_COMPONENT_TWO_BY_TWO) != 0) {
            for (u32 k = 0; k < 4; k++) {
                put_f2dot14(b, c->matrix[k]);
            }
        }
    }
}

enum {
    SYNTH_NOTDEF,
    SYNTH_RECT,            // retângulo (0,0)-(400,100): deltas longos, curtos e repetidos
    SYNTH_SQUIRCLE,        // só pontos fora da curva nos cantos de (0,0)-(100,100)
    SYNTH_OFF_START,       // contorno que começa fora da curva + contorno com flags repetidas
    SYNTH_SCALED,          // RECT com escala 0,5, argumentos em bytes (10, 20)
    SYNTH_XY_SCALED,       // RECT com escalas (0,5; 1,5), argumentos em words (-300, 1000)
    SYNTH_ROTATED,         // RECT com matriz 2x2 de rotação de 90°
    SYNTH_POINT_MATCH,     // componente por casamento de pontos (ignorado) + RECT em (0, 500)
    SYNTH_CYCLE,           // composto que referencia a si mesmo
    SYNTH_TOO_MANY_POINTS, // mais pontos que o maxp permite
    // Cadeia de compostos SYNTH_CHAIN_9 → SYNTH_CHAIN_9 + 1 → ... → SYNTH_CHAIN_LAST → RECT:
    // a partir do primeiro são 9 níveis de compostos (passa do limite); do segundo, 8 (no
    // limite).
    SYNTH_CHAIN_9,
};
enum {
    SYNTH_CHAIN_8 = SYNTH_CHAIN_9 + 1
};
enum {
    SYNTH_CHAIN_LAST = SYNTH_CHAIN_9 + 8
};
// Os glifos coloridos, sem contorno: o desenho é o da COLR (synth_build_colr).
enum {
    SYNTH_COLOR_GRAPH = SYNTH_CHAIN_LAST + 1, // versão 1 com ClipBox: camadas, cores, degradê
                                              // linear, transformação e composição (SRC_IN)
    SYNTH_COLOR_LAYERS,                       // versão 0: RECT na cor 0, SQUIRCLE na do texto
    SYNTH_COLOR_CYCLE,                        // versão 1: um PaintColrGlyph de si mesmo
    SYNTH_COLOR_SWEEP,                        // versão 1 sem ClipBox: rotação e o cônico
    SYNTH_GLYPH_COUNT
};

#define SYNTH_UNITS_PER_EM 1000
#define SYNTH_MAX_POINTS   16

typedef struct SynthFont {
    Bytes file;
    u32 table_offsets[16]; // na ordem de synth_table_tags
    u32 glyf_glyph_offsets[SYNTH_GLYPH_COUNT + 1];
} SynthFont;

static const char *const synth_table_tags[] = {"GPOS", "cmap", "glyf", "head", "hhea",
                                               "hmtx", "loca", "maxp", "COLR", "CPAL"};

static void synth_build_glyf(Bytes *glyf, u32 *offsets)
{
    for (u32 g = 0; g < SYNTH_GLYPH_COUNT; g++) {
        offsets[g] = glyf->len;
        if (g == SYNTH_RECT) {
            SynthPoint p[] = {{0, 0, true}, {0, 100, true}, {400, 100, true}, {400, 0, true}};
            put_simple_glyph(glyf, p, (u32[]) {3}, 1);
        } else if (g == SYNTH_SQUIRCLE) {
            SynthPoint p[] = {{0, 0, false}, {0, 100, false}, {100, 100, false}, {100, 0, false}};
            put_simple_glyph(glyf, p, (u32[]) {3}, 1);
        } else if (g == SYNTH_OFF_START) {
            SynthPoint p[] = {
                // Começa fora da curva (colinear: a quadrática é uma reta) e termina na curva.
                {50, 0, false},
                {100, 0, true},
                {100, 100, true},
                {0, 100, true},
                {0, 0, true},
                // Pontos colineares na base: a mesma flag cinco vezes (REPEAT).
                {200, 0, true},
                {220, 0, true},
                {240, 0, true},
                {260, 0, true},
                {280, 0, true},
                {300, 0, true},
                {300, 100, true},
                {200, 100, true},
            };
            put_simple_glyph(glyf, p, (u32[]) {4, 12}, 2);
        } else if (g == SYNTH_SCALED) {
            SynthComponent c = {
                SYNTH_RECT, FONT_COMPONENT_ARGS_ARE_XY | FONT_COMPONENT_SCALE, 10, 20, {0.5f}};
            put_composite_glyph(glyf, &c, 1);
        } else if (g == SYNTH_XY_SCALED) {
            SynthComponent c = {SYNTH_RECT,
                                FONT_COMPONENT_ARGS_ARE_XY | FONT_COMPONENT_ARGS_ARE_WORDS |
                                    FONT_COMPONENT_XY_SCALE,
                                -300,
                                1000,
                                {0.5f, 0.0f, 0.0f, 1.5f}};
            put_composite_glyph(glyf, &c, 1);
        } else if (g == SYNTH_ROTATED) {
            // (x, y) → (-y, x): xscale 0, scale01 1, scale10 -1, yscale 0.
            SynthComponent c = {SYNTH_RECT,
                                FONT_COMPONENT_ARGS_ARE_XY | FONT_COMPONENT_TWO_BY_TWO,
                                0,
                                0,
                                {0.0f, 1.0f, -1.0f, 0.0f}};
            put_composite_glyph(glyf, &c, 1);
        } else if (g == SYNTH_POINT_MATCH) {
            SynthComponent c[] = {
                {SYNTH_RECT, 0, 0, 2, {0}},
                {SYNTH_RECT,
                 FONT_COMPONENT_ARGS_ARE_XY | FONT_COMPONENT_ARGS_ARE_WORDS,
                 0,
                 500,
                 {0}},
            };
            put_composite_glyph(glyf, c, 2);
        } else if (g == SYNTH_CYCLE) {
            SynthComponent c = {SYNTH_CYCLE, FONT_COMPONENT_ARGS_ARE_XY, 0, 0, {0}};
            put_composite_glyph(glyf, &c, 1);
        } else if (g >= SYNTH_CHAIN_9 && g <= SYNTH_CHAIN_LAST) {
            SynthComponent c = {
                g == SYNTH_CHAIN_LAST ? SYNTH_RECT : g + 1, FONT_COMPONENT_ARGS_ARE_XY, 0, 0, {0}};
            put_composite_glyph(glyf, &c, 1);
        } else if (g == SYNTH_TOO_MANY_POINTS) {
            SynthPoint p[SYNTH_MAX_POINTS + 1];
            for (u32 i = 0; i < ARRAY_COUNT(p); i++) {
                p[i] = (SynthPoint) {(i32) (i * 10), (i32) (i % 2) * 50, true};
            }
            put_simple_glyph(glyf, p, (u32[]) {SYNTH_MAX_POINTS}, 1);
        }
        if (glyf->len % 2 != 0) {
            put_u8(glyf, 0); // loca curta exige deslocamentos pares
        }
    }
    offsets[SYNTH_GLYPH_COUNT] = glyf->len;
}

// cmap formato 4: 'A' → RECT por idDelta; 'B'..'D' → SQUIRCLE, OFF_START, SCALED pelo
// glyphIdArray (idRangeOffset); segmento final 0xFFFF.
static void synth_build_cmap(Bytes *cmap)
{
    put_u16(cmap, 0);
    put_u16(cmap, 1);
    put_u16(cmap, 3);
    put_u16(cmap, 1);
    put_u32(cmap, 12);
    u32 start = cmap->len;
    put_u16(cmap, 4);
    put_u16(cmap, 0); // length, corrigido abaixo
    put_u16(cmap, 0);
    put_u16(cmap, 6); // segCountX2
    put_u16(cmap, 4);
    put_u16(cmap, 1);
    put_u16(cmap, 2);
    put_u16(cmap, 'A'); // endCode
    put_u16(cmap, 'D');
    put_u16(cmap, 0xFFFF);
    put_u16(cmap, 0);
    put_u16(cmap, 'A'); // startCode
    put_u16(cmap, 'B');
    put_u16(cmap, 0xFFFF);
    put_u16(cmap, (u32) (SYNTH_RECT - 'A') & 0xFFFFu); // idDelta
    put_u16(cmap, 0);
    put_u16(cmap, 1);
    put_u16(cmap, 0); // idRangeOffset: o segmento 1 aponta 4 bytes adiante, para o glyphIdArray
    put_u16(cmap, 4);
    put_u16(cmap, 0);
    put_u16(cmap, SYNTH_SQUIRCLE); // glyphIdArray
    put_u16(cmap, SYNTH_OFF_START);
    put_u16(cmap, SYNTH_SCALED);
    patch_u16(cmap, start + 2, cmap->len - start);
}

// GPOS com 'latn' → 'kern' → lookups [1, 0, 1] (repetido de propósito: conta uma vez).
// Lookup 0: formato 1 (A,B) -50 com ValueFormat1 XPlacement|XAdvance e ValueFormat2 XAdvance;
// depois formato 2 com ClassDef formato 1. Lookup 1: formato 1 com ValueFormat1 0x000F.
// Glifos: A = RECT (1), B = SQUIRCLE (2), C = OFF_START (3), D = SCALED (4).
static void synth_build_gpos(Bytes *gpos)
{
    put_u16(gpos, 1);
    put_u16(gpos, 0);
    put_u16(gpos, 0); // ScriptList, FeatureList e LookupList: corrigidos abaixo
    put_u16(gpos, 0);
    put_u16(gpos, 0);
    // ScriptList: 1 registro 'latn' → Script em +8.
    patch_u16(gpos, 4, gpos->len);
    put_u16(gpos, 1);
    put_u32(gpos, FONT_TAG('l', 'a', 't', 'n'));
    put_u16(gpos, 8);
    // Script: defaultLangSys em +4, sem outros LangSys.
    put_u16(gpos, 4);
    put_u16(gpos, 0);
    // LangSys: lookupOrder, requiredFeatureIndex, 1 recurso (o 0).
    put_u16(gpos, 0);
    put_u16(gpos, 0xFFFF);
    put_u16(gpos, 1);
    put_u16(gpos, 0);
    // FeatureList: 1 registro 'kern' → Feature em +8.
    patch_u16(gpos, 6, gpos->len);
    put_u16(gpos, 1);
    put_u32(gpos, FONT_TAG('k', 'e', 'r', 'n'));
    put_u16(gpos, 8);
    // Feature: params, 3 índices de lookup.
    put_u16(gpos, 0);
    put_u16(gpos, 3);
    put_u16(gpos, 1);
    put_u16(gpos, 0);
    put_u16(gpos, 1);
    // LookupList: 2 lookups.
    u32 lookup_list = gpos->len;
    patch_u16(gpos, 8, lookup_list);
    put_u16(gpos, 2);
    put_u16(gpos, 0); // corrigidos abaixo
    put_u16(gpos, 0);

    // Lookup 0: tipo 2, 2 subtabelas.
    u32 lookup0 = gpos->len;
    patch_u16(gpos, lookup_list + 2, lookup0 - lookup_list);
    put_u16(gpos, 2);
    put_u16(gpos, 0);
    put_u16(gpos, 2);
    put_u16(gpos, 0);
    put_u16(gpos, 0);
    // Subtabela formato 1.
    u32 sub = gpos->len;
    patch_u16(gpos, lookup0 + 6, sub - lookup0);
    put_u16(gpos, 1);
    put_u16(gpos, 0); // coverage
    put_u16(gpos, 0x0005);
    put_u16(gpos, 0x0004);
    put_u16(gpos, 1);
    put_u16(gpos, 0); // pairSet
    patch_u16(gpos, sub + 2, gpos->len - sub);
    put_u16(gpos, 1); // Coverage formato 1: {A}
    put_u16(gpos, 1);
    put_u16(gpos, SYNTH_RECT);
    patch_u16(gpos, sub + 10, gpos->len - sub);
    put_u16(gpos, 1); // PairSet: (B) XPlacement 7, XAdvance -50, XAdvance do 2º 9
    put_u16(gpos, SYNTH_SQUIRCLE);
    put_i16(gpos, 7);
    put_i16(gpos, -50);
    put_i16(gpos, 9);
    // Subtabela formato 2.
    sub = gpos->len;
    patch_u16(gpos, lookup0 + 8, sub - lookup0);
    put_u16(gpos, 2);
    put_u16(gpos, 0); // coverage
    put_u16(gpos, 0x0004);
    put_u16(gpos, 0x0000);
    put_u16(gpos, 0); // classDef1
    put_u16(gpos, 0); // classDef2
    put_u16(gpos, 3);
    put_u16(gpos, 2);
    static const i32 matrix[3][2] = {{0, 0}, {-7, -20}, {0, -30}};
    for (u32 c1 = 0; c1 < 3; c1++) {
        for (u32 c2 = 0; c2 < 2; c2++) {
            put_i16(gpos, matrix[c1][c2]);
        }
    }
    patch_u16(gpos, sub + 2, gpos->len - sub);
    put_u16(gpos, 2); // Coverage formato 2: {A}, {C}
    put_u16(gpos, 2);
    put_u16(gpos, SYNTH_RECT);
    put_u16(gpos, SYNTH_RECT);
    put_u16(gpos, 0);
    put_u16(gpos, SYNTH_OFF_START);
    put_u16(gpos, SYNTH_OFF_START);
    put_u16(gpos, 1);
    patch_u16(gpos, sub + 8, gpos->len - sub);
    put_u16(gpos, 1); // ClassDef1 formato 1: A → 1, B → 0, C → 2
    put_u16(gpos, SYNTH_RECT);
    put_u16(gpos, 3);
    put_u16(gpos, 1);
    put_u16(gpos, 0);
    put_u16(gpos, 2);
    patch_u16(gpos, sub + 10, gpos->len - sub);
    put_u16(gpos, 1); // ClassDef2 formato 1: B → 1, C → 1, D → 0
    put_u16(gpos, SYNTH_SQUIRCLE);
    put_u16(gpos, 3);
    put_u16(gpos, 1);
    put_u16(gpos, 1);
    put_u16(gpos, 0);

    // Lookup 1: tipo 2, formato 1 com ValueFormat1 0x000F (XPla, YPla, XAdv, YAdv).
    u32 lookup1 = gpos->len;
    patch_u16(gpos, lookup_list + 4, lookup1 - lookup_list);
    put_u16(gpos, 2);
    put_u16(gpos, 0);
    put_u16(gpos, 1);
    put_u16(gpos, 8);
    sub = gpos->len;
    put_u16(gpos, 1);
    put_u16(gpos, 0); // coverage
    put_u16(gpos, 0x000F);
    put_u16(gpos, 0x0000);
    put_u16(gpos, 1);
    put_u16(gpos, 0); // pairSet
    patch_u16(gpos, sub + 2, gpos->len - sub);
    put_u16(gpos, 1);
    put_u16(gpos, 1);
    put_u16(gpos, SYNTH_RECT);
    patch_u16(gpos, sub + 10, gpos->len - sub);
    put_u16(gpos, 2); // (B) -5 e (C) -3 no XAdvance
    put_u16(gpos, SYNTH_SQUIRCLE);
    put_i16(gpos, 100);
    put_i16(gpos, 200);
    put_i16(gpos, -5);
    put_i16(gpos, 300);
    put_u16(gpos, SYNTH_OFF_START);
    put_i16(gpos, 100);
    put_i16(gpos, 200);
    put_i16(gpos, -3);
    put_i16(gpos, 300);
}

static void put_u24(Bytes *b, u32 value)
{
    put_u8(b, (value >> 16u) & 0xFFu);
    put_u16(b, value & 0xFFFFu);
}
static void patch_u24(Bytes *b, u32 at, u32 value)
{
    b->data[at] = (u8) (value >> 16u);
    patch_u16(b, at + 1, value & 0xFFFFu);
}
static void patch_u32(Bytes *b, u32 at, u32 value)
{
    patch_u16(b, at, value >> 16u);
    patch_u16(b, at + 2, value & 0xFFFFu);
}

// Uma pintura que aponta para a filha (Offset24 logo depois do formato): a filha vem em seguida
// e o deslocamento é corrigido por synth_child.
static u32 synth_paint(Bytes *b, u32 format)
{
    u32 at = b->len;
    put_u8(b, format);
    put_u24(b, 0);
    return at;
}
static void synth_child(Bytes *b, u32 paint, u32 field)
{
    patch_u24(b, paint + field, b->len - paint);
}

// PaintGlyph(glyph) → PaintSolid(cor).
static void synth_glyph_solid(Bytes *b, u32 glyph, u32 color, bool var)
{
    u32 paint = synth_paint(b, 10);
    put_u16(b, glyph);
    synth_child(b, paint, 1);
    put_u8(b, var ? 3 : 2);
    put_u16(b, color);
    put_u16(b, 0x4000); // alfa 1,0
    if (var) {
        put_u32(b, 0); // varIndexBase (sem variação)
    }
}

// ColorLine de duas paradas: preto (2) em 0 e branco (3) em 1.
static void synth_color_line(Bytes *b)
{
    put_u8(b, 0); // pad
    put_u16(b, 2);
    put_u16(b, 0);
    put_u16(b, 2);
    put_u16(b, 0x4000);
    put_u16(b, 0x4000);
    put_u16(b, 3);
    put_u16(b, 0x4000);
}

// COLR versão 1 com os quatro glifos coloridos (veja o enum) e a CPAL de 4 cores: 0 azul,
// 1 vermelho, 2 preto, 3 branco.
static void synth_build_colr(Bytes *colr, Bytes *cpal)
{
    put_u16(colr, 1);
    put_u16(colr, 1);  // numBaseGlyphRecords (versão 0)
    put_u32(colr, 34); // baseGlyphRecordsOffset
    put_u32(colr, 40); // layerRecordsOffset
    put_u16(colr, 2);  // numLayerRecords
    put_u32(colr, 48); // baseGlyphListOffset
    put_u32(colr, 0);  // layerListOffset, clipListOffset: corrigidos abaixo
    put_u32(colr, 0);
    put_u32(colr, 0); // varIndexMapOffset
    put_u32(colr, 0); // itemVariationStoreOffset
    // Versão 0: SYNTH_COLOR_LAYERS = RECT na cor 0 + SQUIRCLE na cor do texto.
    put_u16(colr, SYNTH_COLOR_LAYERS);
    put_u16(colr, 0);
    put_u16(colr, 2);
    put_u16(colr, SYNTH_RECT);
    put_u16(colr, 0);
    put_u16(colr, SYNTH_SQUIRCLE);
    put_u16(colr, 0xFFFF);
    // BaseGlyphList (em 48): GRAPH, CYCLE, SWEEP, em ordem de glifo.
    const u32 list = 48;
    put_u32(colr, 3);
    const u32 bases[] = {SYNTH_COLOR_GRAPH, SYNTH_COLOR_CYCLE, SYNTH_COLOR_SWEEP};
    for (u32 i = 0; i < 3; i++) {
        put_u16(colr, bases[i]);
        put_u32(colr, 0);
    }
    // LayerList: 3 camadas.
    const u32 layers = colr->len;
    patch_u32(colr, 18, layers);
    put_u32(colr, 3);
    for (u32 i = 0; i < 3; i++) {
        put_u32(colr, 0);
    }
    // ClipList: a caixa (0, 0)-(400, 400) do GRAPH.
    const u32 clips = colr->len;
    patch_u32(colr, 22, clips);
    put_u8(colr, 1);
    put_u32(colr, 1);
    put_u16(colr, SYNTH_COLOR_GRAPH);
    put_u16(colr, SYNTH_COLOR_GRAPH);
    put_u24(colr, 12);
    put_u8(colr, 1);
    put_i16(colr, 0);
    put_i16(colr, 0);
    put_i16(colr, 400);
    put_i16(colr, 400);

    // GRAPH: PaintColrLayers das 3 camadas.
    patch_u32(colr, list + 4 + 2, colr->len - list);
    put_u8(colr, 1);
    put_u8(colr, 3);
    put_u32(colr, 0);
    // Camada 0: RECT em vermelho (PaintVarSolid).
    patch_u32(colr, layers + 4, colr->len - layers);
    synth_glyph_solid(colr, SYNTH_RECT, 1, true);
    // Camada 1: PaintTransform (translação de 200 para cima) → RECT → degradê linear de preto
    // (x = 0) a branco (x = 400).
    patch_u32(colr, layers + 8, colr->len - layers);
    u32 transform = synth_paint(colr, 12);
    put_u24(colr, 0); // transformOffset
    synth_child(colr, transform, 4);
    const u32 affine[6] = {0x10000, 0, 0, 0x10000, 0, 200u << 16u};
    for (u32 i = 0; i < 6; i++) {
        put_u32(colr, affine[i]);
    }
    synth_child(colr, transform, 1);
    u32 glyph = synth_paint(colr, 10);
    put_u16(colr, SYNTH_RECT);
    synth_child(colr, glyph, 1);
    u32 linear = synth_paint(colr, 4);
    const i32 points[6] = {0, 0, 400, 0, 0, 100};
    for (u32 i = 0; i < 6; i++) {
        put_i16(colr, points[i]);
    }
    synth_child(colr, linear, 1);
    synth_color_line(colr);
    // Camada 2: composição SRC_IN da fonte (SQUIRCLE em azul) no fundo (RECT em branco): fica o
    // azul onde os dois se cruzam; o branco some.
    patch_u32(colr, layers + 12, colr->len - layers);
    u32 composite = colr->len;
    put_u8(colr, 32);
    put_u24(colr, 0);
    put_u8(colr, 5);
    put_u24(colr, 0);
    patch_u24(colr, composite + 1, colr->len - composite);
    synth_glyph_solid(colr, SYNTH_SQUIRCLE, 0, false);
    patch_u24(colr, composite + 5, colr->len - composite);
    synth_glyph_solid(colr, SYNTH_RECT, 3, false);

    // CYCLE: PaintColrGlyph de si mesmo.
    patch_u32(colr, list + 4 + 6 + 2, colr->len - list);
    put_u8(colr, 11);
    put_u16(colr, SYNTH_COLOR_CYCLE);

    // SWEEP: PaintRotateAroundCenter (90° em volta de (200, 50)) → RECT → o cônico de 0° a 360°
    // em volta de (200, 50) (os ângulos com o viés de 1,0: -1,0 = 0° e 1,0 = 360°).
    patch_u32(colr, list + 4 + 12 + 2, colr->len - list);
    u32 rotate = synth_paint(colr, 26);
    put_u16(colr, 0x2000);
    put_i16(colr, 200);
    put_i16(colr, 50);
    synth_child(colr, rotate, 1);
    glyph = synth_paint(colr, 10);
    put_u16(colr, SYNTH_RECT);
    synth_child(colr, glyph, 1);
    u32 sweep = synth_paint(colr, 8);
    put_i16(colr, 200);
    put_i16(colr, 50);
    put_u16(colr, 0xC000);
    put_u16(colr, 0x4000);
    synth_child(colr, sweep, 1);
    synth_color_line(colr);

    // CPAL: 4 cores numa paleta, em BGRA.
    put_u16(cpal, 0);
    put_u16(cpal, 4);
    put_u16(cpal, 1);
    put_u16(cpal, 4);
    put_u32(cpal, 14);
    put_u16(cpal, 0);
    const u32 bgra[4] = {0xFF0000FFu, 0x0000FFFFu, 0x000000FFu, 0xFFFFFFFFu};
    for (u32 i = 0; i < 4; i++) {
        put_u32(cpal, bgra[i]);
    }
}

static void synth_font_build(SynthFont *font)
{
    Bytes tables[ARRAY_COUNT(synth_table_tags)] = {0};
    Bytes *gpos = &tables[0], *cmap = &tables[1], *glyf = &tables[2], *head = &tables[3];
    Bytes *hhea = &tables[4], *hmtx = &tables[5], *loca = &tables[6], *maxp = &tables[7];

    synth_build_gpos(gpos);
    synth_build_cmap(cmap);
    synth_build_glyf(glyf, font->glyf_glyph_offsets);
    synth_build_colr(&tables[8], &tables[9]);

    put_u32(head, 0x00010000);
    put_u32(head, 0x00010000);
    put_u32(head, 0);
    put_u32(head, 0x5F0F3CF5);
    put_u16(head, 0);
    put_u16(head, SYNTH_UNITS_PER_EM);
    for (u32 i = 0; i < 16; i++) {
        put_u8(head, 0); // created, modified
    }
    put_i16(head, -400); // caixa da fonte
    put_i16(head, 0);
    put_i16(head, 400);
    put_i16(head, 1200);
    put_u16(head, 0);
    put_u16(head, 8);
    put_i16(head, 2);
    put_i16(head, 0); // indexToLocFormat: curto
    put_i16(head, 0);

    put_u32(hhea, 0x00010000);
    put_i16(hhea, 800);
    put_i16(hhea, -200);
    put_i16(hhea, 90);
    for (u32 i = 0; i < 12; i++) {
        put_u16(hhea, 0);
    }
    put_u16(hhea, 3); // numberOfHMetrics: os glifos seguintes usam o avanço do glifo 2

    static const u32 advances[3] = {500, 450, 600};
    for (u32 g = 0; g < SYNTH_GLYPH_COUNT; g++) {
        if (g < 3) {
            put_u16(hmtx, advances[g]);
        }
        put_i16(hmtx, 0);
    }
    for (u32 g = 0; g <= SYNTH_GLYPH_COUNT; g++) {
        put_u16(loca, font->glyf_glyph_offsets[g] / 2);
    }

    put_u32(maxp, 0x00010000);
    put_u16(maxp, SYNTH_GLYPH_COUNT);
    put_u16(maxp, SYNTH_MAX_POINTS); // maxPoints
    put_u16(maxp, 2);                // maxContours
    put_u16(maxp, 8);                // maxCompositePoints
    put_u16(maxp, 1);                // maxCompositeContours
    for (u32 i = 0; i < 9; i++) {
        put_u16(maxp, 1);
    }

    Bytes *file = &font->file;
    *file = (Bytes) {0};
    u32 count = ARRAY_COUNT(synth_table_tags);
    put_u32(file, 0x00010000);
    put_u16(file, count);
    put_u16(file, 0);
    put_u16(file, 0);
    put_u16(file, 0);
    u32 offset = 12 + 16 * count;
    for (u32 t = 0; t < count; t++) {
        const char *tag = synth_table_tags[t];
        put_u32(file, FONT_TAG(tag[0], tag[1], tag[2], tag[3]));
        put_u32(file, 0);
        put_u32(file, offset);
        put_u32(file, tables[t].len);
        font->table_offsets[t] = offset;
        offset += (tables[t].len + 3) & ~3u;
    }
    for (u32 t = 0; t < count; t++) {
        put_bytes(file, &tables[t]);
        while (file->len % 4 != 0) {
            put_u8(file, 0);
        }
    }
}

static u32 synth_table_offset(const SynthFont *font, const char *tag)
{
    for (u32 t = 0; t < ARRAY_COUNT(synth_table_tags); t++) {
        if (strcmp(synth_table_tags[t], tag) == 0) {
            return font->table_offsets[t];
        }
    }
    UNREACHABLE();
}

static SynthFont synth_font;

// Os glifos coloridos da fonte sintética (synth_build_colr), a 100 px: 1 px = 10 unidades.
TEST(test_synthetic_color)
{
    if (synth_font.file.len == 0) {
        synth_font_build(&synth_font);
    }
    Arena *arena = arena_create(0);
    Font_Face *face =
        load_or_fail(arena, str8(synth_font.file.data, synth_font.file.len), S8("sintética"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    Font_Cache *cache = font_cache_create(0);
    font_cache_begin_frame(cache);
    CHECK(font_glyph_is_color(face, SYNTH_COLOR_GRAPH));
    CHECK(font_glyph_is_color(face, SYNTH_COLOR_LAYERS));
    CHECK(!font_glyph_is_color(face, SYNTH_RECT));
    // O retângulo comum continua máscara.
    Font_GlyphBitmap rect = font_cache_glyph(cache, face, SYNTH_RECT, 100.0f, 0, 0xFF000000u);
    CHECK(rect.coverage != nullptr && rect.pixels == nullptr);

    // GRAPH: a ClipBox (0, 0)-(400, 400): 40 × 40 px a partir de (0, -40).
    Font_GlyphBitmap g = font_cache_glyph(cache, face, SYNTH_COLOR_GRAPH, 100.0f, 0, 0xFF000000u);
    CHECK(g.pixels != nullptr && g.coverage == nullptr);
    CHECK(g.offset_x == 0 && g.offset_y == -40 && g.width == 40 && g.height == 40);
    if (g.pixels != nullptr && g.width == 40 && g.height == 40) {
        // A camada 0: o RECT vermelho embaixo (y 0 a 100: linhas 30 a 40).
        CHECK_EQ_INT(g.pixels[35 * 40 + 25], 0xFFFF0000u);
        // A camada 2: o azul onde o SQUIRCLE cruza o RECT; o branco do fundo some.
        CHECK_EQ_INT(g.pixels[35 * 40 + 5], 0xFF0000FFu);
        // A camada 1: o degradê, 200 acima (linhas 10 a 20), de preto a branco.
        u32 left = g.pixels[15 * 40 + 0] & 0xFFu;
        u32 middle = g.pixels[15 * 40 + 20] & 0xFFu;
        u32 right = g.pixels[15 * 40 + 39] & 0xFFu;
        CHECK(left < 8 && right > 247 && middle > 120 && middle < 140);
        CHECK_EQ_INT(g.pixels[15 * 40 + 20] >> 24u, 255);
        // Entre as camadas e fora delas: transparente.
        CHECK_EQ_INT(g.pixels[25 * 40 + 20], 0);
        CHECK_EQ_INT(g.pixels[0], 0);
    }

    // LAYERS (versão 0, sem ClipBox: a caixa dos contornos, 40 × 10 px): o RECT azul e o SQUIRCLE
    // na cor do texto, que entra na chave do cache.
    Font_GlyphBitmap green =
        font_cache_glyph(cache, face, SYNTH_COLOR_LAYERS, 100.0f, 0, 0xFF00FF00u);
    Font_GlyphBitmap red =
        font_cache_glyph(cache, face, SYNTH_COLOR_LAYERS, 100.0f, 0, 0xFFFF0000u);
    CHECK(green.pixels != nullptr && red.pixels != nullptr && green.pixels != red.pixels);
    CHECK(green.width == 40 && green.height == 10 && green.offset_y == -10);
    CHECK(font_cache_glyph(cache, face, SYNTH_COLOR_LAYERS, 100.0f, 0, 0xFF00FF00u).pixels ==
          green.pixels);
    if (green.pixels != nullptr && red.pixels != nullptr && green.width == 40) {
        CHECK_EQ_INT(green.pixels[5 * 40 + 5], 0xFF00FF00u);
        CHECK_EQ_INT(red.pixels[5 * 40 + 5], 0xFFFF0000u);
        CHECK_EQ_INT(green.pixels[5 * 40 + 25], 0xFF0000FFu);
        CHECK_EQ_INT(red.pixels[5 * 40 + 25], 0xFF0000FFu);
    }
    // A cor do texto pela metade: o verde a 50% sobre o azul.
    Font_GlyphBitmap half =
        font_cache_glyph(cache, face, SYNTH_COLOR_LAYERS, 100.0f, 0, 0x8000FF00u);
    if (half.pixels != nullptr && half.width == 40) {
        u32 p = half.pixels[5 * 40 + 5];
        CHECK_EQ_INT(p >> 24u, 255);
        CHECK_NEAR((f64) (p >> 8u & 0xFFu), 128.0, 2.0);
        CHECK_NEAR((f64) (p & 0xFFu), 127.0, 2.0);
    }

    // CYCLE: o PaintColrGlyph de si mesmo para no limite, sem desenho.
    Font_GlyphBitmap cycle = font_cache_glyph(cache, face, SYNTH_COLOR_CYCLE, 100.0f, 0, 0);
    CHECK(cycle.pixels == nullptr && cycle.coverage == nullptr);

    // SWEEP (sem ClipBox): o RECT girado 90° em volta de (200, 50) vai de x 150 a 250 e de y -150
    // a 250: 10 × 40 px a partir de (15, -25). O cônico corre no espaço de antes da rotação.
    Font_GlyphBitmap sweep = font_cache_glyph(cache, face, SYNTH_COLOR_SWEEP, 100.0f, 0, 0);
    CHECK(sweep.pixels != nullptr);
    CHECK_EQ_INT(sweep.offset_x, 15);
    CHECK_EQ_INT(sweep.offset_y, -25);
    CHECK_EQ_INT(sweep.width, 10);
    CHECK_EQ_INT(sweep.height, 40);
    if (sweep.pixels != nullptr && sweep.width == 10 && sweep.height == 40) {
        // Em cima do centro (195, 205): perto de 0°, quase preto; embaixo (195, -95): perto de
        // 180°, cinza médio.
        u32 top = sweep.pixels[4 * 10 + 4];
        u32 bottom = sweep.pixels[34 * 10 + 4];
        CHECK_EQ_INT(top >> 24u, 255);
        CHECK((top & 0xFFu) < 10);
        CHECK((bottom & 0xFFu) > 115 && (bottom & 0xFFu) < 135);
    }
    font_cache_destroy(cache);
    arena_destroy(arena);
}

TEST(test_synthetic_font)
{
    synth_font_build(&synth_font);
    Arena *arena = arena_create(0);
    Font_Face *face =
        load_or_fail(arena, str8(synth_font.file.data, synth_font.file.len), S8("sintética"));
    if (face == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    CHECK_EQ_INT(face->cmap_format, FONT_CMAP_SEGMENTS);
    CHECK(!face->loca_long);

    // Sem OS/2: métricas da hhea.
    Font_VMetrics m = font_vmetrics(face, 100.0f);
    CHECK_NEAR(m.ascent, 80.0, 1e-4);
    CHECK_NEAR(m.descent, 20.0, 1e-4);
    CHECK_NEAR(m.line_gap, 9.0, 1e-4);

    // cmap formato 4: idDelta, idRangeOffset e codepoints sem glifo.
    CHECK_EQ_INT(glyph_of(face, 'A'), SYNTH_RECT);
    CHECK_EQ_INT(glyph_of(face, 'B'), SYNTH_SQUIRCLE);
    CHECK_EQ_INT(glyph_of(face, 'C'), SYNTH_OFF_START);
    CHECK_EQ_INT(glyph_of(face, 'D'), SYNTH_SCALED);
    CHECK_EQ_INT(glyph_of(face, 'E'), 0);
    CHECK_EQ_INT(glyph_of(face, '@'), 0);
    CHECK_EQ_INT(glyph_of(face, 0xFFFF), 0);
    CHECK_EQ_INT(glyph_of(face, 0x10000), 0);

    // hmtx: glifos além de numberOfHMetrics usam o último avanço.
    CHECK_NEAR(font_glyph_advance(face, SYNTH_RECT, 1000.0f), 450.0, 1e-4);
    CHECK_NEAR(font_glyph_advance(face, SYNTH_SQUIRCLE, 1000.0f), 600.0, 1e-4);
    CHECK_NEAR(font_glyph_advance(face, SYNTH_TOO_MANY_POINTS, 1000.0f), 600.0, 1e-4);

    // Kerning: a primeira subtabela que se aplica vence dentro do lookup; lookups somam; o
    // lookup repetido no recurso conta uma vez.
    CHECK_NEAR(font_kerning(face, SYNTH_RECT, SYNTH_SQUIRCLE, 1000.0f), -55.0, 1e-4);
    CHECK_NEAR(font_kerning(face, SYNTH_RECT, SYNTH_OFF_START, 1000.0f), -23.0, 1e-4);
    CHECK_NEAR(font_kerning(face, SYNTH_RECT, SYNTH_SCALED, 1000.0f), -7.0, 1e-4);
    CHECK_NEAR(font_kerning(face, SYNTH_OFF_START, SYNTH_SQUIRCLE, 1000.0f), -30.0, 1e-4);
    CHECK_NEAR(font_kerning(face, SYNTH_SQUIRCLE, SYNTH_RECT, 1000.0f), 0.0, 1e-6);
    CHECK_NEAR(font_kerning(face, SYNTH_RECT, SYNTH_RECT, 1000.0f), -7.0, 1e-4);

    // Shaping com o kerning (posições em unidades, size = unitsPerEm).
    Font_Run run = font_shape(arena, face, 1000.0f, S8("ABC"));
    CHECK_EQ_INT(run.count, 3);
    if (run.count == 3) {
        CHECK_NEAR(run.glyphs[1].x, 450.0 - 55.0, 1e-3);
        CHECK_NEAR(run.glyphs[2].x, 450.0 - 55.0 + 600.0 + 0.0, 1e-3); // B→C: sem kerning
        CHECK_NEAR(run.width, 450.0 - 55.0 + 600.0 + 600.0, 1e-3);
    }

    // Glifos, com 0,1 px por unidade (size 100): 10 unidades = 1 pixel.
    Font_Cache *cache = font_cache_create(0);
    Font_GlyphBitmap b = font_cache_glyph(cache, face, SYNTH_RECT, 100.0f, 0, 0xFF000000u);
    CHECK(bitmap_is_full(b) && b.width == 40 && b.height == 10);
    CHECK(b.offset_x == 0 && b.offset_y == -10);

    // Só pontos fora da curva: 4 arcos com pontos médios implícitos; área 8333,3 unidades².
    // Medida a 1 px por unidade, onde o erro do achatamento (cordas por dentro) é desprezível.
    b = font_cache_glyph(cache, face, SYNTH_SQUIRCLE, 1000.0f, 0, 0xFF000000u);
    CHECK_NEAR(bitmap_area(b), 8333.333, 8333.333 * 0.005);
    CHECK(b.width == 100 && b.height == 100);

    // Contorno que começa fora da curva (quadrado de 100) + retângulo de pontos repetidos.
    b = font_cache_glyph(cache, face, SYNTH_OFF_START, 100.0f, 0, 0xFF000000u);
    CHECK_NEAR(bitmap_area(b), 200.0, 0.01);
    CHECK(b.width == 30 && b.height == 10);

    // Escala 0,5 com deslocamento em bytes (10, 20): (10,20)-(210,70) → 20 x 5 px em (1, -7).
    b = font_cache_glyph(cache, face, SYNTH_SCALED, 100.0f, 0, 0xFF000000u);
    CHECK(bitmap_is_full(b) && b.width == 20 && b.height == 5);
    CHECK(b.offset_x == 1 && b.offset_y == -7);

    // Escalas (0,5; 1,5) com deslocamento em words (-300, 1000): (-300,1000)-(-100,1150).
    b = font_cache_glyph(cache, face, SYNTH_XY_SCALED, 100.0f, 0, 0xFF000000u);
    CHECK(bitmap_is_full(b) && b.width == 20 && b.height == 15);
    CHECK(b.offset_x == -30 && b.offset_y == -115);

    // Rotação de 90°: (x, y) → (-y, x): (-100, 0)-(0, 400).
    b = font_cache_glyph(cache, face, SYNTH_ROTATED, 100.0f, 0, 0xFF000000u);
    CHECK(bitmap_is_full(b) && b.width == 10 && b.height == 40);
    CHECK(b.offset_x == -10 && b.offset_y == -40);

    // Casamento de pontos é ignorado; o outro componente fica em (0, 500)-(400, 600).
    b = font_cache_glyph(cache, face, SYNTH_POINT_MATCH, 100.0f, 0, 0xFF000000u);
    CHECK(bitmap_is_full(b) && b.width == 40 && b.height == 10);
    CHECK(b.offset_x == 0 && b.offset_y == -60);

    // Ciclo, profundidade demais e pontos demais: glifo inválido vira vazio.
    CHECK(font_cache_glyph(cache, face, SYNTH_CYCLE, 100.0f, 0, 0xFF000000u).coverage == nullptr);
    CHECK(font_cache_glyph(cache, face, SYNTH_CHAIN_9, 100.0f, 0, 0xFF000000u).coverage == nullptr);
    CHECK(font_cache_glyph(cache, face, SYNTH_TOO_MANY_POINTS, 100.0f, 0, 0xFF000000u).coverage ==
          nullptr);
    b = font_cache_glyph(cache, face, SYNTH_CHAIN_8, 100.0f, 0, 0xFF000000u);
    CHECK(bitmap_is_full(b) && b.width == 40 && b.height == 10);
    CHECK(font_cache_glyph(cache, face, SYNTH_NOTDEF, 100.0f, 0, 0xFF000000u).coverage == nullptr);
    font_cache_destroy(cache);
    arena_destroy(arena);
}

// Carrega uma variante corrompida da fonte sintética e devolve a mensagem de erro.
static Str8 synth_load_error(Arena *arena, const Bytes *file)
{
    Font_LoadResult result = font_face_load(arena, str8(file->data, file->len), S8("variante"));
    return result.face == nullptr ? result.error : S8("");
}

TEST(test_load_errors)
{
    synth_font_build(&synth_font);
    Arena *arena = arena_create(0);
    u32 head = synth_table_offset(&synth_font, "head");
    u32 maxp = synth_table_offset(&synth_font, "maxp");
    u32 hhea = synth_table_offset(&synth_font, "hhea");
    u32 loca = synth_table_offset(&synth_font, "loca");

    Bytes variant = synth_font.file;
    patch_u16(&variant, head + 18, 0); // unitsPerEm 0
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("unitsPerEm impossível")));

    variant = synth_font.file;
    patch_u16(&variant, maxp + 4, 0); // numGlyphs 0
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("numGlyphs é zero")));

    variant = synth_font.file;
    patch_u16(&variant, loca + 2 * 3, 0x7FFF); // loca além do fim da glyf
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("tabela loca aponta")));

    variant = synth_font.file;
    patch_u16(&variant, hhea + 34, 0); // numberOfHMetrics 0
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("numberOfHMetrics")));

    variant = synth_font.file;
    patch_u16(&variant, head + 50, 2); // indexToLocFormat desconhecido
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("indexToLocFormat")));

    variant = synth_font.file;
    variant.data[12 + 16 * 3] = 'x'; // a tag 'head' some do diretório
    CHECK(str8_equal(synth_load_error(arena, &variant), S8("tabela obrigatória 'head' ausente")));

    variant = synth_font.file;
    variant.data[12 + 16 * 1 + 8] = 0x7F; // deslocamento do cmap fora do arquivo
    CHECK(str8_equal(synth_load_error(arena, &variant),
                     S8("tabela 'cmap' fora dos limites do arquivo")));

    variant = synth_font.file;
    patch_u16(&variant, hhea + 4, 0); // ascender, descender e lineGap zerados: altura de linha 0
    patch_u16(&variant, hhea + 6, 0);
    patch_u16(&variant, hhea + 8, 0);
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("métricas verticais")));

    // Sem nenhuma subtabela Unicode utilizável.
    variant = synth_font.file;
    u32 cmap = synth_table_offset(&synth_font, "cmap");
    patch_u16(&variant, cmap + 6, 7); // encoding (3,7)
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("cmap sem subtabela")));

    // Segmentos do formato 4 fora de ordem: subtabela inválida.
    variant = synth_font.file;
    patch_u16(&variant, cmap + 12 + 14, 'Z'); // endCode[0] > endCode[1]
    CHECK(str8_starts_with(synth_load_error(arena, &variant), S8("cmap sem subtabela")));
    arena_destroy(arena);
}

// ---- Robustez ------------------------------------------------------------------------------

// Copia `data` para o fim exato de um bloco de arena recém-alocado: qualquer leitura depois
// do último byte cai na zona vermelha do ASan logo após o bloco.
static u8 *copy_to_block_end(Arena **out_arena, const u8 *data, u64 len)
{
    u64 size = MAX(len, 1);
    Arena *arena = arena_create(ARENA_FIRST_POS + size);
    u64 free_bytes = arena->current->capacity - arena->current->pos;
    ASSERT(free_bytes >= size);
    (void) arena_push_no_zero(arena, free_bytes - size, 1);
    u8 *copy = arena_push_no_zero(arena, size, 1);
    if (len > 0) {
        memcpy(copy, data, len);
    }
    *out_arena = arena;
    return copy;
}

// Usa a face como o app usaria: rasteriza alguns glifos e faz shaping de uma frase. O cache
// tem orçamento de 1 byte: begin_frame o esvazia, e nenhuma chave de uma face anterior (cujo
// endereço a próxima carga reaproveita) sobrevive.
static void exercise_face(const Font_Face *face, Font_Cache *cache, Arena *arena)
{
    static const u32 codepoints[] = {'A', 'a', 0xC9, 0xE7, 0x2026, 'o', 'l', '1', 0xE3, 'T'};
    font_cache_begin_frame(cache);
    for (u32 i = 0; i < ARRAY_COUNT(codepoints); i++) {
        u32 glyph = font_glyph_index(face, codepoints[i]);
        (void) font_cache_glyph(cache, face, glyph, 14.0f, i % FONT_SUBPIXEL_STEPS, 0xFF000000u);
        (void) font_glyph_advance(face, glyph, 14.0f);
    }
    for (u32 glyph = 0; glyph < face->glyph_count; glyph += 587) {
        (void) font_cache_glyph(cache, face, glyph, 22.0f, 0, 0xFF000000u);
    }
    TempArena temp = temp_begin(arena);
    Font_Run run = font_shape(arena, face, 13.5f, TEXT_PHRASE);
    f32 width = font_measure(face, 13.5f, TEXT_PHRASE);
    CHECK(run.width == width || (isnan(run.width) && isnan(width)));
    (void) font_vmetrics(face, 15.0f);
    temp_end(temp);
}

TEST(test_truncated_files)
{
    Arena *arena = arena_create(0);
    Font_Cache *cache = font_cache_create(1);
    Str8 file = test_weights[0].file;

    // Posições: o diretório inteiro byte a byte e, em cada tabela, início, início + 1, meio,
    // fim - 1 e fim.
    u64 positions[600];
    u32 count = 0;
    u32 table_count = font_u16(file, 4);
    for (u64 p = 0; p <= 12 + 16 * (u64) table_count && count < 400; p++) {
        positions[count++] = p;
    }
    for (u32 t = 0; t < table_count; t++) {
        u64 offset = font_u32(file, 12 + 16 * (u64) t + 8);
        u64 length = font_u32(file, 12 + 16 * (u64) t + 12);
        u64 candidates[] = {offset, offset + 1, offset + length / 2, offset + length - 1,
                            offset + length};
        for (u32 c = 0; c < ARRAY_COUNT(candidates) && count < ARRAY_COUNT(positions); c++) {
            positions[count++] = MIN(candidates[c], file.len);
        }
    }

    u32 loaded = 0;
    for (u32 i = 0; i < count; i++) {
        Arena *block = nullptr;
        u8 *copy = copy_to_block_end(&block, file.data, positions[i]);
        TempArena temp = temp_begin(arena);
        Font_LoadResult result = font_face_load(arena, str8(copy, positions[i]), S8("truncada"));
        if (result.face != nullptr) {
            loaded++;
            exercise_face(result.face, cache, arena);
        } else {
            CHECK(result.error.len > 0);
        }
        temp_end(temp);
        arena_destroy(block);
    }
    // Cortar só as tabelas finais (que o leitor não usa) mantém a fonte carregável.
    CHECK(loaded > 0 && loaded < count);
    font_cache_destroy(cache);
    arena_destroy(arena);
}

// Regiões onde as mutações se concentram: estruturas cujos campos mudam o caminho do leitor.
typedef struct Region {
    u64 begin, end;
} Region;

TEST(test_mutated_files)
{
    Arena *arena = arena_create(0);
    Str8 original = test_weights[0].file;
    Arena *block = nullptr;
    u8 *file = copy_to_block_end(&block, original.data, original.len);
    Font_Face *pristine = load_or_fail(arena, original, S8("original"));
    if (pristine == nullptr) {
        CHECK(false);
        arena_destroy(block);
        arena_destroy(arena);
        return;
    }

    Region regions[32];
    u32 region_count = 0;
    u32 table_count = font_u16(original, 4);
    regions[region_count++] = (Region) {0, 12 + 16 * (u64) table_count};
    static const char *const hot_tables[] = {"head", "maxp", "hhea", "OS/2",
                                             "cmap", "loca", "GPOS"};
    for (u32 i = 0; i < ARRAY_COUNT(hot_tables); i++) {
        Str8 table;
        if (font_find_table(original, table_count, hot_tables[i], &table) == FONT_TABLE_FOUND) {
            u64 offset = (u64) (table.data - original.data);
            regions[region_count++] = (Region) {offset, offset + MIN(table.len, 2048)};
            if (table.len > 2048) {
                regions[region_count++] = (Region) {offset, offset + table.len};
            }
        }
    }
    // Os dados dos glifos que exercise_face rasteriza.
    static const u32 glyph_codepoints[] = {'A', 'a', 0xC9, 0xE7, 0x2026, 'o'};
    for (u32 i = 0; i < ARRAY_COUNT(glyph_codepoints); i++) {
        Str8 data = font_glyph_data(pristine, font_glyph_index(pristine, glyph_codepoints[i]));
        u64 offset = (u64) (data.data - original.data);
        regions[region_count++] = (Region) {offset, offset + data.len};
    }
    regions[region_count++] = (Region) {0, original.len};

    Font_Cache *cache = font_cache_create(1);
    u64 seed = 0x5EED;
    u32 loaded = 0;
    enum {
        MUTATIONS = 2000
    };
    for (u32 iteration = 0; iteration < MUTATIONS; iteration++) {
        u64 changed_at[6];
        u8 changed_byte[6];
        u32 changes = 1 + (u32) ((seed = hash_u64(seed + 1)) % 6);
        for (u32 c = 0; c < changes; c++) {
            seed = hash_u64(seed + 1);
            const Region *region = &regions[seed % region_count];
            u64 at = region->begin + (seed >> 8u) % (region->end - region->begin);
            changed_at[c] = at;
            changed_byte[c] = file[at];
            switch ((seed >> 40u) % 4) {
            case 0:
                file[at] = (u8) (seed >> 48u);
                break;
            case 1:
                file[at] ^= (u8) (1u << ((seed >> 48u) % 8));
                break;
            case 2:
                file[at] = (seed >> 48u) % 2 == 0 ? 0x00 : 0xFF;
                break;
            default:
                file[at] = (u8) (file[at] + 1);
                break;
            }
        }
        TempArena temp = temp_begin(arena);
        Font_LoadResult result = font_face_load(arena, str8(file, original.len), S8("mutante"));
        if (result.face != nullptr) {
            loaded++;
            exercise_face(result.face, cache, arena);
        }
        temp_end(temp);
        for (u32 c = changes; c-- > 0;) {
            file[changed_at[c]] = changed_byte[c];
        }
    }
    CHECK(memcmp(file, original.data, original.len) == 0);
    CHECK(loaded > MUTATIONS / 10); // boa parte das mutações ainda carrega e é exercitada
    font_cache_destroy(cache);
    arena_destroy(block);
    arena_destroy(arena);
}

// O corpus mínimo do fuzzer (tests/fuzz/font/, ./build.sh fuzz font) pelo mesmo alvo dele.
// A reserva e as sequências de emoji: o Inter com a Noto Sans Symbols 2, o Noto Color Emoji e o
// último recurso de reserva, na ordem do app.
TEST(test_fallback_and_emoji)
{
    Arena *arena = arena_create(0);
    Font_Face *inter = load_or_fail(arena, test_weights[0].file, S8("Inter"));
    Font_Face *symbols =
        load_or_fail(arena, str8(noto_symbols2, sizeof(noto_symbols2)), S8("Símbolos"));
    Font_Face *emoji = load_or_fail(arena, str8(noto_emoji, sizeof(noto_emoji)), S8("Emoji"));
    Font_Face *resort = load_or_fail(arena, str8(last_resort, sizeof(last_resort)), S8("Último"));
    if (inter == nullptr || emoji == nullptr || symbols == nullptr || resort == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    const Font_Face *chain[] = {symbols, emoji, resort};
    font_face_set_fallbacks(inter, chain, ARRAY_COUNT(chain));
    const u32 shift = FONT_GLYPH_FALLBACK_SHIFT;

    // O que o Inter tem continua dele; o ✔ e o ✘ (texto por padrão) vêm dos símbolos (reserva 1),
    // o ✅ (emoji por padrão) da fonte colorida (2), e o que ninguém tem, do último recurso (3).
    u32 a = font_glyph_index(inter, 'a');
    CHECK(a != 0 && a >> shift == 0);
    u32 check = font_glyph_index(inter, 0x2714u);
    CHECK_EQ_INT(check >> shift, 1);
    CHECK_EQ_INT(check & 0xFFFFu, font_glyph_index(symbols, 0x2714u));
    CHECK_EQ_INT(font_glyph_index(inter, 0x2718u) >> shift, 1);
    CHECK_EQ_INT(font_glyph_index(inter, 0x2705u) >> shift, 2);
    CHECK_EQ_INT(font_glyph_index(inter, 0x05D0u) >> shift, 3); // א: o glifo do bloco hebraico
    CHECK_EQ_INT(font_glyph_index(inter, 0x0378u) >> shift, 3); // não atribuído: o do último
    CHECK(!font_glyph_is_color(inter, a) && !font_glyph_is_color(inter, check));
    CHECK(font_glyph_is_color(inter, font_glyph_index(inter, 0x2705u)));
    // Sem o último recurso, o que ninguém tem é o .notdef.
    font_face_set_fallbacks(inter, chain, 2);
    CHECK_EQ_INT(font_glyph_index(inter, 0x0378u), 0);
    font_face_set_fallbacks(inter, chain, ARRAY_COUNT(chain));
    // O avanço e a máscara são os da reserva (a mesma vaga do cache); sem kerning entre faces.
    CHECK(font_glyph_advance(inter, check, 20.0f) ==
          font_glyph_advance(symbols, check & 0xFFFFu, 20.0f));
    CHECK(font_kerning(inter, a, check, 20.0f) == 0.0f);
    Font_Cache *cache = font_cache_create(0);
    font_cache_begin_frame(cache);
    Font_GlyphBitmap through = font_cache_glyph(cache, inter, check, 20.0f, 0, 0xFF000000u);
    Font_GlyphBitmap direct =
        font_cache_glyph(cache, symbols, check & 0xFFFFu, 20.0f, 0, 0xFF000000u);
    CHECK(through.coverage != nullptr && through.coverage == direct.coverage);
    CHECK(through.pixels == nullptr);
    // O glifo colorido vem em pixels, o mesmo com qualquer cor do texto (o Noto não a usa).
    u32 done = font_glyph_index(inter, 0x2705u);
    Font_GlyphBitmap color = font_cache_glyph(cache, inter, done, 20.0f, 0, 0xFF000000u);
    CHECK(color.pixels != nullptr && color.coverage == nullptr && color.id != 0);
    CHECK(font_cache_glyph(cache, inter, done, 20.0f, 0, 0xFFFF0000u).pixels == color.pixels);
    // Um número de reserva que a face não tem é um glifo inválido: sem avanço e sem máscara.
    CHECK(font_glyph_advance(inter, 6u << shift | 3u, 20.0f) == 0.0f);
    CHECK(font_cache_glyph(cache, inter, 6u << shift | 3u, 20.0f, 0, 0xFF000000u).coverage ==
          nullptr);
    font_cache_destroy(cache);

    // Os invisíveis.
    static const u32 ignorable[] = {0xADu, 0x200Bu, 0x200Du, 0x2060u, 0xFE0Fu, 0xFEFFu, 0xE0041u};
    static const u32 visible[] = {'a', 0xACu, 0x2714u, 0x20E3u, 0x1F3FBu, 0xFFFDu, 0x1F600u};
    for (u32 i = 0; i < ARRAY_COUNT(ignorable); i++) {
        CHECK(font_is_ignorable(ignorable[i]));
        CHECK(!font_is_ignorable(visible[i]));
    }

    // As sequências viram um glifo só (colorido); os invisíveis soltos, nenhum.
    static const struct {
        const char *text;
        u32 glyphs;
    } cases[] = {
        {"1\xEF\xB8\x8F\xE2\x83\xA3", 1},                        // 1️⃣ (o keycap)
        {"\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x92\xBB", 1},     // 👨‍💻 (ZWJ)
        {"\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD", 1},                 // 👍🏽 (o tom de pele)
        {"\xE2\x9D\xA4\xEF\xB8\x8F", 1},                         // ❤️ (o Inter tem o ❤ de texto)
        {"\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7", 1},                 // 🇧🇷 (o par de indicadores)
        {"\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7\xF0\x9F\x87\xA7", 2}, // 🇧🇷 e um indicador sozinho
        {"\xF0\x9F\x8F\xB4\xF3\xA0\x81\xA7\xF3\xA0\x81\xA2\xF3\xA0\x81\xA5\xF3\xA0\x81\xAE"
         "\xF3\xA0\x81\xA7\xF3\xA0\x81\xBF",
         1},                      // a bandeira da Inglaterra (a figura com as tags)
        {"a\xF0\x9F\x8F\xBD", 2}, // o tom de pele solto: a amostra de cor
        {"a\xEF\xB8\x8F"
         "b\xE2\x80\x8D",
         2}, // o seletor e o ZWJ soltos
        {"a\xE2\x80\x8D"
         "b",
         2}, // ZWJ entre letras: o emoji não forma
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 text = str8_cstr(cases[i].text);
        Font_Run run = font_shape(arena, inter, 20.0f, text);
        CHECK_EQ_INT(run.count, cases[i].glyphs);
        CHECK(run.width == font_measure(inter, 20.0f, text));
        for (u32 g = 0; g < run.count; g++) {
            CHECK(run.glyphs[g].glyph != 0);
        }
        if (cases[i].glyphs == 1) {
            CHECK(font_glyph_is_color(inter, run.glyphs[0].glyph));
        }
    }

    // O keycap: a ligadura do emoji, que cobre os 7 bytes.
    u64 size = 0;
    u32 keycap = font_glyph_at(inter, S8("1\xEF\xB8\x8F\xE2\x83\xA3!"), &size);
    CHECK_EQ_INT(size, 7);
    CHECK(keycap >> shift == 2 && keycap != (font_glyph_index(emoji, '1') | 2u << shift));
    // O tom de pele é outra figura.
    u32 thumbs = font_glyph_at(inter, S8("\xF0\x9F\x91\x8D"), &size);
    CHECK_EQ_INT(size, 4);
    u32 toned = font_glyph_at(inter, S8("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD"), &size);
    CHECK(toned != thumbs && toned >> shift == 2);
    CHECK_EQ_INT(size, 8);
    // A bandeira da Inglaterra cobre os 28 bytes; sem o cancelamento, a figura e as tags soltas.
    CHECK(font_glyph_at(inter, str8_cstr(cases[6].text), &size) >> shift == 2);
    CHECK_EQ_INT(size, 28);
    // O ❤ sem seletor é o do Inter; com o U+FE0F, o do emoji; com o seletor de texto, o do Inter.
    u32 heart = font_glyph_at(inter, S8("\xE2\x9D\xA4"), &size);
    CHECK(heart != 0 && heart >> shift == 0);
    CHECK_EQ_INT(font_glyph_at(inter, S8("\xE2\x9D\xA4\xEF\xB8\x8F"), &size) >> shift, 2);
    CHECK_EQ_INT(size, 6);
    Font_Run run = font_shape(arena, inter, 20.0f, S8("\xE2\x9D\xA4\xEF\xB8\x8E"));
    CHECK(run.count == 1 && run.glyphs[0].glyph == heart);
    // O ✔ com o U+FE0F é o colorido; o ✅ com o seletor de texto continua o colorido (nenhuma
    // fonte de texto o tem).
    CHECK_EQ_INT(font_glyph_at(inter, S8("\xE2\x9C\x94\xEF\xB8\x8F"), &size) >> shift, 2);
    CHECK_EQ_INT(font_glyph_at(inter, S8("\xE2\x9C\x85\xEF\xB8\x8E"), &size) >> shift, 2);
    // As posições do Inter não mudam com um símbolo no meio: o avanço da reserva vira unidades
    // dele.
    run = font_shape(arena, inter, 20.0f,
                     S8("a\xE2\x9C\x94"
                        "b"));
    CHECK_EQ_INT(run.count, 3);
    if (run.count == 3) {
        CHECK_EQ_INT(run.glyphs[2].byte_offset, 4);
        CHECK_NEAR(run.glyphs[2].x - run.glyphs[1].x, run.glyphs[1].advance, 0.0001f);
        CHECK_NEAR(run.glyphs[1].advance, font_glyph_advance(inter, check, 20.0f), 0.01f);
    }
    arena_destroy(arena);
}

// O desenho do Noto Color Emoji: o 😀 a 32 px, com as cores dele e a caixa da ClipBox.
TEST(test_color_emoji_render)
{
    Arena *arena = arena_create(0);
    Font_Face *emoji = load_or_fail(arena, str8(noto_emoji, sizeof(noto_emoji)), S8("Emoji"));
    if (emoji == nullptr) {
        CHECK(false);
        arena_destroy(arena);
        return;
    }
    Font_Cache *cache = font_cache_create(0);
    font_cache_begin_frame(cache);
    u32 grin = font_glyph_index(emoji, 0x1F600u);
    Font_GlyphBitmap g = font_cache_glyph(cache, emoji, grin, 32.0f, 0, 0xFF000000u);
    // ClipBox (64, -192)-(1184, 896) em 1024 unidades: 35 × 34 px a partir de (2, -28).
    CHECK(g.pixels != nullptr);
    CHECK_EQ_INT(g.offset_x, 2);
    CHECK_EQ_INT(g.offset_y, -28);
    CHECK_EQ_INT(g.width, 35);
    CHECK_EQ_INT(g.height, 34);
    if (g.pixels != nullptr) {
        // O canto é transparente; o meio da testa, amarelo opaco (vermelho e verde altos).
        CHECK_EQ_INT(g.pixels[0], 0);
        u32 forehead = g.pixels[7 * g.stride + 18];
        CHECK_EQ_INT(forehead >> 24u, 255);
        CHECK((forehead >> 16u & 0xFFu) > 200 && (forehead >> 8u & 0xFFu) > 150 &&
              (forehead & 0xFFu) < 120);
    }
    // Subpixel e tamanho dão outros desenhos; o mesmo pedido, o mesmo.
    CHECK(font_cache_glyph(cache, emoji, grin, 32.0f, 2, 0xFF000000u).pixels != g.pixels);
    CHECK(font_cache_glyph(cache, emoji, grin, 32.0f, 0, 0xFF000000u).pixels == g.pixels);
    // Um glifo de camada (sem desenho próprio na COLR) não é colorido.
    CHECK(!font_glyph_is_color(emoji, 1));
    font_cache_destroy(cache);
    arena_destroy(arena);
}

static void test_fuzz_font_one(void *user, const u8 *data, u64 size)
{
    fuzz_font_input(user, data, size);
}

TEST(test_fuzz_corpus)
{
    Arena *arena = arena_create(0);
    Fuzz_Font font;
    fuzz_font_init(&font);
    CHECK(fuzz_corpus_replay(arena, "tests/fuzz/font", test_fuzz_font_one, &font) >= 4);
    fuzz_font_free(&font);
    arena_destroy(arena);
}

int main(void)
{
    test_weights_init();
    RUN_TEST(test_load_inter);
    RUN_TEST(test_load_rejects_garbage);
    RUN_TEST(test_vertical_metrics);
    RUN_TEST(test_glyph_index);
    RUN_TEST(test_cmap_format4_matches_format12);
    RUN_TEST(test_advances);
    RUN_TEST(test_kerning);
    RUN_TEST(test_shape_and_measure);
    RUN_TEST(test_shape_controls_and_invalid_utf8);
    RUN_TEST(test_fallback_and_emoji);
    RUN_TEST(test_color_emoji_render);
    RUN_TEST(test_raster_glyphs);
    RUN_TEST(test_subpixel_offset);
    RUN_TEST(test_cache);
    RUN_TEST(test_synthetic_font);
    RUN_TEST(test_synthetic_color);
    RUN_TEST(test_load_errors);
    RUN_TEST(test_truncated_files);
    RUN_TEST(test_mutated_files);
    RUN_TEST(test_fuzz_corpus);
    scratch_release_thread();
    return test_finish("font");
}
