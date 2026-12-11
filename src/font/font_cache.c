// font_cache.c — rasterização de glifos e cache das máscaras.
//
// Rasterização: contorno em unidades da fonte → escala size_px / unitsPerEm, x deslocado em
// subpixel_x / FONT_SUBPIXEL_STEPS px, y invertido. A máscara é a caixa dos pontos com floor
// nos mínimos e ceil nos máximos (o antisserrilhado das bordas nunca é cortado), e o
// contorno é preenchido por raster_fill.
//
// O glifo colorido (font_colr.c) sai em pixels, desenhado uma vez por tamanho e subpixel como a
// máscara.
//
// Cache: tabela de hash com endereçamento aberto (sondagem linear), chaveada por (face,
// glifo, tamanho em 1/64 px, subpixel, cor do texto). A cor só entra na chave do glifo colorido
// que a usa (a entrada 0xFFFF da paleta); os outros ficam na chave de cor 0, e o que a usa deixa
// lá uma marca que manda procurar pela cor. Tabela, máscaras e pixels moram na arena do cache;
// quando o uso dela passa do orçamento, font_cache_begin_frame esvazia tudo de uma vez. As faces
// precisam viver mais que o cache (a chave guarda o endereço da face).

#define FONT_CACHE_DEFAULT_BUDGET MB(32)
#define FONT_CACHE_INITIAL_SLOTS  1024u

// Tamanhos são quantizados em passos de 1/64 px.
#define FONT_SIZE_STEPS 64.0f

// Erro máximo do achatamento das curvas dos glifos, em pixels. As cordas ficam do lado de
// dentro da curva, então o erro tira cobertura das bordas curvas. Medido no Inter de 12 a
// 52 px contra uma referência quase exata: com 0,2 px (o padrão do raster) os pixels de
// borda erram 7 níveis em média e até 57; com 0,025 px, 1 nível em média e até 7, por cerca
// de 12% a mais de tempo de rasterização que 0,05 px.
#define FONT_FLATTEN_TOLERANCE 0.025f

// Limites de segurança contra contornos absurdos (fontes malformadas, compostos com escalas
// grandes): tamanhos acima de FONT_MAX_SIZE_PX e máscaras com lado acima de
// FONT_GLYPH_MAX_SIDE viram glifo vazio. Texto de interface fica muito abaixo disso.
#define FONT_MAX_SIZE_PX    2048.0f
#define FONT_GLYPH_MAX_SIDE 2048.0f

typedef struct Font_CacheSlot {
    const Font_Face *face; // nullptr: vaga livre
    u32 glyph;
    u32 size_steps; // tamanho em 1/64 px
    u32 subpixel;
    Color foreground;     // a cor do texto da chave (0 nos glifos que não a usam)
    bool foreground_used; // na chave de cor 0: o glifo usa a cor do texto (procure pela cor)
    Font_GlyphBitmap bitmap;
} Font_CacheSlot;

struct Font_Cache {
    Arena *arena;
    u64 base;   // posição da arena logo depois deste struct: esvaziar volta até aqui
    u64 budget; // bytes da arena (tabela + máscaras) antes de esvaziar
    Font_CacheSlot *slots;
    u32 slot_count; // potência de 2
    u32 used_count;
};

// ---- Rasterização --------------------------------------------------------------------------

static Font_GlyphBitmap font_glyph_render(Arena *arena, const Font_Face *face, u32 glyph,
                                          f32 size_px, u32 subpixel)
{
    Font_GlyphBitmap bitmap = {0};
    TempArena scratch = scratch_begin(&arena, 1);
    Font_Outline outline;
    if (!font_outline_decode(face, glyph, scratch.arena, &outline) || outline.point_count == 0) {
        scratch_end(scratch);
        return bitmap;
    }

    // Caixa dos pontos em pixels relativos à origem do glifo (y para baixo). Os pontos de
    // controle entram na conta: a curva fica dentro do polígono deles.
    f32 scale = font_scale(face, size_px);
    f32 shift = (f32) subpixel / (f32) FONT_SUBPIXEL_STEPS;
    f32 min_x = INFINITY;
    f32 min_y = INFINITY;
    f32 max_x = -INFINITY;
    f32 max_y = -INFINITY;
    for (u32 i = 0; i < outline.point_count; i++) {
        f32 x = outline.points[i].x * scale + shift;
        f32 y = -outline.points[i].y * scale;
        min_x = MIN(min_x, x);
        max_x = MAX(max_x, x);
        min_y = MIN(min_y, y);
        max_y = MAX(max_y, y);
    }
    f32 x0 = floorf(min_x);
    f32 y0 = floorf(min_y);
    f32 width = ceilf(max_x) - x0;
    f32 height = ceilf(max_y) - y0;
    // Comparações escritas para que NaN também caia fora.
    bool sane = width > 0.0f && height > 0.0f && width <= FONT_GLYPH_MAX_SIDE &&
                height <= FONT_GLYPH_MAX_SIDE && fabsf(x0) <= 1e6f && fabsf(y0) <= 1e6f;
    if (sane) {
        i32 w = (i32) width;
        i32 h = (i32) height;
        u8 *coverage = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) w * (u64) h);
        Raster_Path path;
        raster_path_begin(&path, scratch.arena, FONT_FLATTEN_TOLERANCE);
        // Pixels da máscara: x·scale + shift − x0 e −y·scale − y0 (y para baixo).
        font_outline_emit(&outline, &path,
                          (Raster_Affine) {scale, 0.0f, 0.0f, -scale, shift - x0, -y0});
        raster_fill(&path, coverage, w, h, w);
        bitmap = (Font_GlyphBitmap) {
            .coverage = coverage,
            .width = w,
            .height = h,
            .stride = w,
            .offset_x = (i32) x0,
            .offset_y = (i32) y0,
        };
    }
    scratch_end(scratch);
    return bitmap;
}

// ---- Cache -----------------------------------------------------------------------------------

static void font_cache_reset(Font_Cache *cache)
{
    arena_pop_to(cache->arena, cache->base);
    cache->slot_count = FONT_CACHE_INITIAL_SLOTS;
    cache->slots = PUSH_ARRAY(cache->arena, Font_CacheSlot, cache->slot_count);
    cache->used_count = 0;
}

Font_Cache *font_cache_create(u64 budget_bytes)
{
    Arena *arena = arena_create(MB(1));
    Font_Cache *cache = PUSH_STRUCT(arena, Font_Cache);
    cache->arena = arena;
    cache->base = arena_pos(arena);
    cache->budget = budget_bytes == 0 ? FONT_CACHE_DEFAULT_BUDGET : budget_bytes;
    font_cache_reset(cache);
    return cache;
}

void font_cache_destroy(Font_Cache *cache)
{
    if (cache != nullptr) {
        arena_destroy(cache->arena); // o próprio struct mora nela
    }
}

void font_cache_begin_frame(Font_Cache *cache)
{
    ASSERT(cache != nullptr);
    if (arena_pos(cache->arena) - cache->base > cache->budget) {
        font_cache_reset(cache);
    }
}

static u64 font_cache_hash(const Font_Face *face, u32 glyph, u32 size_steps, u32 subpixel,
                           Color foreground)
{
    u64 key = (u64) glyph | (u64) size_steps << 32u;
    // Faces são alinhadas a 8 bytes e subpixel < 4: endereço + subpixel não colide.
    return hash_u64(key ^ hash_u64((u64) (uintptr_t) face + subpixel) ^ (u64) foreground << 7u);
}

// Primeira vaga da sequência de sondagem que contém a chave ou está livre.
static Font_CacheSlot *font_cache_probe(const Font_Cache *cache, const Font_Face *face, u32 glyph,
                                        u32 size_steps, u32 subpixel, Color foreground)
{
    u32 mask = cache->slot_count - 1;
    u32 i = (u32) font_cache_hash(face, glyph, size_steps, subpixel, foreground) & mask;
    for (;;) {
        Font_CacheSlot *slot = &cache->slots[i];
        if (slot->face == nullptr ||
            (slot->face == face && slot->glyph == glyph && slot->size_steps == size_steps &&
             slot->subpixel == subpixel && slot->foreground == foreground)) {
            return slot;
        }
        i = (i + 1) & mask;
    }
}

// Dobra a tabela (carga máxima de 1/2). A tabela antiga fica na arena até o próximo
// esvaziamento e conta para o orçamento.
static void font_cache_grow(Font_Cache *cache)
{
    const Font_CacheSlot *old_slots = cache->slots;
    u32 old_count = cache->slot_count;
    cache->slot_count = old_count * 2;
    cache->slots = PUSH_ARRAY(cache->arena, Font_CacheSlot, cache->slot_count);
    for (u32 i = 0; i < old_count; i++) {
        const Font_CacheSlot *old = &old_slots[i];
        if (old->face != nullptr) {
            *font_cache_probe(cache, old->face, old->glyph, old->size_steps, old->subpixel,
                              old->foreground) = *old;
        }
    }
}

// Guarda `entry` na vaga da chave dela (nova ou a mesma de antes).
static Font_CacheSlot *font_cache_insert(Font_Cache *cache, const Font_CacheSlot *entry)
{
    if (2 * (cache->used_count + 1) > cache->slot_count) {
        font_cache_grow(cache);
    }
    Font_CacheSlot *slot = font_cache_probe(cache, entry->face, entry->glyph, entry->size_steps,
                                            entry->subpixel, entry->foreground);
    if (slot->face == nullptr) {
        cache->used_count++;
    }
    *slot = *entry;
    return slot;
}

Font_GlyphBitmap font_cache_glyph(Font_Cache *cache, const Font_Face *face, u32 glyph, f32 size_px,
                                  u32 subpixel_x, Color foreground)
{
    ASSERT(cache != nullptr && face != nullptr);
    ASSERT(subpixel_x < FONT_SUBPIXEL_STEPS);
    face = font_resolve(face, &glyph); // a chave é a face que tem o glifo
    if (glyph >= face->glyph_count || !(size_px > 0.0f && size_px <= FONT_MAX_SIZE_PX)) {
        return (Font_GlyphBitmap) {0};
    }
    u32 size_steps = (u32) (size_px * FONT_SIZE_STEPS + 0.5f);
    if (size_steps == 0) {
        return (Font_GlyphBitmap) {0};
    }

    Font_CacheSlot *slot = font_cache_probe(cache, face, glyph, size_steps, subpixel_x, 0);
    if (slot->face != nullptr) {
        if (!slot->foreground_used) {
            return slot->bitmap;
        }
        slot = font_cache_probe(cache, face, glyph, size_steps, subpixel_x, foreground);
        if (slot->face != nullptr) {
            return slot->bitmap;
        }
    }
    f32 size = (f32) size_steps / FONT_SIZE_STEPS;
    Font_CacheSlot entry = {
        .face = face,
        .glyph = glyph,
        .size_steps = size_steps,
        .subpixel = subpixel_x,
    };
    if (!font_colr_render(cache->arena, face, glyph, size, subpixel_x, foreground, &entry.bitmap,
                          &entry.foreground_used)) {
        entry.bitmap = font_glyph_render(cache->arena, face, glyph, size, subpixel_x);
    }
    if (entry.foreground_used && foreground != 0) {
        // A marca na chave de cor 0, e o desenho na chave da cor.
        Font_CacheSlot marker = entry;
        marker.bitmap = (Font_GlyphBitmap) {0};
        (void) font_cache_insert(cache, &marker);
        entry.foreground = foreground;
    }
    return font_cache_insert(cache, &entry)->bitmap;
}
