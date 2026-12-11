// font.c — implementação do módulo de fontes (ver font.h): tipos internos compartilhados, o
// leitor big-endian verificado e as partes, na ordem em que entram na unidade de compilação:
//
//   font_ttf.c    diretório de tabelas, validação e carga da face, métricas, cmap
//   font_glyf.c   contornos dos glifos (simples e compostos) da tabela glyf
//   font_gpos.c   kerning de pares da tabela GPOS
//   font_gsub.c   ligaduras da tabela GSUB (as sequências de emoji)
//   font_shape.c  o glifo de cada trecho (reserva, sequências) e o texto em uma linha
//   font_cache.c  rasterização dos glifos e cache das máscaras (e dos glifos coloridos)
//   font_colr.c   glifos coloridos (COLR e CPAL) desenhados na pintura do raster
//   font_math.c   tabela MATH (fórmulas) e caixa dos glifos

#include "font/font.h"
#include "raster/raster.h"

#include <stdio.h>

// ---- Leitor verificado ------------------------------------------------------------------
// O arquivo da fonte é entrada não confiável. Toda leitura passa por estas funções, que
// verificam os limites da fatia: fora dela, devolvem 0 (fatias: vazias). Onde um valor fora
// dos limites significa estrutura inválida, quem lê verifica antes com font_fits.
//
// Cada leitura faz a verificação completa ali mesmo, inclusive data.data != nullptr (que o
// invariante de Str8 já implica quando len > 0): a garantia não depende de nada fora dela.

static inline bool font_fits(Str8 data, u64 at, u64 size)
{
    return data.data != nullptr && at <= data.len && size <= data.len - at;
}

static inline u8 font_u8(Str8 data, u64 at)
{
    if (data.data == nullptr || at >= data.len) {
        return 0;
    }
    return data.data[at];
}

static inline u16 font_u16(Str8 data, u64 at)
{
    if (data.data == nullptr || at >= data.len || data.len - at < 2) {
        return 0;
    }
    return (u16) ((u32) data.data[at] << 8u | (u32) data.data[at + 1]);
}

// Complemento de dois feito com aritmética (a conversão direta de u16 para i16 fora do
// intervalo depende da implementação).
static inline i16 font_i16(Str8 data, u64 at)
{
    i32 value = font_u16(data, at);
    return (i16) (value >= 0x8000 ? value - 0x10000 : value);
}

static inline u32 font_u32(Str8 data, u64 at)
{
    if (data.data == nullptr || at >= data.len || data.len - at < 4) {
        return 0;
    }
    const u8 *p = data.data + at;
    return (u32) p[0] << 24u | (u32) p[1] << 16u | (u32) p[2] << 8u | (u32) p[3];
}

// [at, at + size), ou vazia se não couber.
static inline Str8 font_slice(Str8 data, u64 at, u64 size)
{
    if (!font_fits(data, at, size)) {
        return (Str8) {nullptr, 0};
    }
    return str8(data.data + at, size);
}

// [at, fim): subtabelas apontadas por deslocamento, cujo tamanho não é declarado.
static inline Str8 font_tail(Str8 data, u64 at)
{
    if (data.data == nullptr || at >= data.len) {
        return (Str8) {nullptr, 0};
    }
    return str8(data.data + at, data.len - at);
}

#define FONT_TAG(a, b, c, d) ((u32) (a) << 24u | (u32) (b) << 16u | (u32) (c) << 8u | (u32) (d))

// ---- Tipos internos -------------------------------------------------------------------

// Codepoints abaixo deste limite são resolvidos por uma tabela direta preenchida na carga:
// latim, grego, cirílico, pontuação geral (travessões, aspas, reticências), moedas,
// símbolos de letras e setas.
#define FONT_CMAP_DIRECT_COUNT 0x2200u

typedef enum : u8 {
    FONT_CMAP_SEGMENTS = 4, // formato 4: segmentos do BMP
    FONT_CMAP_GROUPS = 12,  // formato 12: grupos de 32 bits
    FONT_CMAP_RANGES = 13,  // formato 13: grupos de 32 bits, todo o grupo num glifo só
} Font_CmapFormat;

// Marca "glifo fora da cobertura" nos vetores do kerning.
#define FONT_KERN_NONE 0xFFFFu

// Subtabela PairPos (GPOS tipo 2) pronta para consulta. Os vetores indexados por glifo
// substituem as buscas na Coverage e nas ClassDef (ver font_gpos.c).
typedef struct Font_KernSubtable {
    Str8 data;         // a subtabela inteira
    u16 *first;        // [glyph_count] formato 1: índice na Coverage; formato 2: classe 1;
                       // FONT_KERN_NONE se o glifo não está na Coverage
    u16 *second_class; // [glyph_count] formato 2: classe 2 (0 = padrão); nullptr no formato 1
    u32 record_size;   // formato 1: PairValueRecord (com o glifo); formato 2: Class2Record
    u32 x_advance;     // posição do XAdvance do primeiro valor no registro; FONT_KERN_NONE
                       // se o ValueFormat1 não tem XAdvance
    u16 format;        // 1 (pares de glifos) ou 2 (pares de classes)
    u16 class2_count;  // formato 2
} Font_KernSubtable;

// Lookup (de kerning ou de ligaduras): as subtabelas [first_subtable, first_subtable +
// subtable_count) da lista da face.
typedef struct Font_Lookup {
    u32 first_subtable;
    u32 subtable_count;
} Font_Lookup;

struct Font_Face {
    Str8 name;
    Str8 file;

    // Fatias validadas contra o arquivo na carga.
    Str8 glyf;
    Str8 loca;
    Str8 hmtx;
    Str8 cmap; // a subtabela escolhida

    u32 units_per_em;
    u32 glyph_count;
    u32 hmetric_count; // numberOfHMetrics
    bool loca_long;    // indexToLocFormat 1 (deslocamentos de 32 bits)
    Font_CmapFormat cmap_format;
    u16 *cmap_direct; // [FONT_CMAP_DIRECT_COUNT] glifo de cada codepoint baixo

    // Métricas verticais escolhidas na carga, em unidades da fonte (descent positivo).
    i32 ascent;
    i32 descent;
    i32 line_gap;

    // Limites do maxp para um contorno (glifo simples ou composto inteiro).
    u32 max_points;
    u32 max_contours;

    // Kerning: lookups em ordem crescente de índice na LookupList.
    Font_Lookup *kern_lookups;
    u32 kern_lookup_count;
    Font_KernSubtable *kern_subtables;
    u32 kern_subtable_count;

    // Ligaduras (font_gsub.c): lookups em ordem crescente de índice na LookupList; cada subtabela
    // é uma LigatureSubst de formato 1 com o cabeçalho conferido.
    Font_Lookup *lig_lookups;
    u32 lig_lookup_count;
    Str8 *lig_subtables;
    u32 lig_subtable_count;

    // Reservas (font_face_set_fallbacks), na ordem da consulta.
    const Font_Face *fallbacks[FONT_FALLBACK_MAX];
    u32 fallback_count;

    // Glifos coloridos (font_colr.c): as listas da COLR com os cabeçalhos conferidos (vazias se
    // ausentes ou inválidas) e a paleta 0 da CPAL.
    Str8 colr_bases; // BaseGlyphList (versão 1)
    u32 colr_base_count;
    Str8 colr_layers; // LayerList
    u32 colr_layer_count;
    Str8 colr_clips; // ClipList
    u32 colr_clip_count;
    Str8 colr_v0_bases; // BaseGlyphRecords (versão 0)
    u32 colr_v0_base_count;
    Str8 colr_v0_layers; // LayerRecords
    u32 colr_v0_layer_count;
    Color *palette;
    u32 palette_count;

    // Tabela MATH (font_math.c): fatias das subtabelas usadas, vazias se ausentes ou inválidas.
    Str8 math_constants;
    Str8 math_italics;     // MathItalicsCorrectionInfo
    Str8 math_top_accents; // MathTopAccentAttachment
    Str8 math_kerns;       // MathKernInfo
    Str8 math_variants;    // MathVariants
};

// ---- Interface entre as partes -------------------------------------------------------------

// font_gpos.c: prepara o kerning da face a partir da tabela GPOS (vazia se ausente).
// Estruturas inválidas dentro dela são ignoradas: a face fica com o kerning que sobrou.
static void font_gpos_load(Font_Face *face, Arena *arena, Str8 gpos);

// font_gsub.c: guarda as ligaduras da GSUB (nada se ausente; o que for inválido fica de fora).
static void font_gsub_load(Font_Face *face, Arena *arena, Str8 gsub);

// font_gsub.c: reduz `glyphs` (da própria face) pelas ligaduras dela; devolve quantos sobram.
static u32 font_gsub_ligate(const Font_Face *face, u32 *glyphs, u32 count);

// font_math.c: guarda as subtabelas da MATH (nada se ausente ou inválida).
static void font_math_load(Font_Face *face, Str8 math);

// font_math.c: o índice de `glyph` numa tabela Coverage (formatos 1 e 2); false se não está.
static bool font_coverage_find(Str8 coverage, u32 glyph, u32 *index);

// font_colr.c: guarda as listas da COLR e a paleta da CPAL (nada se ausentes; o que for inválido
// fica de fora).
static void font_colr_load(Font_Face *face, Arena *arena, Str8 colr, Str8 cpal);

// font_colr.c: true se o glifo da própria face tem desenho na COLR.
static bool font_colr_has(const Font_Face *face, u32 glyph);

// font_colr.c: desenha o glifo colorido da própria face em `arena` (false: ele não é colorido).
static bool font_colr_render(Arena *arena, const Font_Face *face, u32 glyph, f32 size_px,
                             u32 subpixel, Color foreground, Font_GlyphBitmap *out,
                             bool *used_foreground);

#include "font/font_ttf.c"
#include "font/font_glyf.c"
#include "font/font_gpos.c"
#include "font/font_gsub.c"
#include "font/font_shape.c"
#include "font/font_cache.c"
#include "font/font_colr.c"
#include "font/font_math.c"
