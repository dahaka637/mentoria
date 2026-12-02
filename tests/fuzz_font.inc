// fuzz_font.inc — o alvo do fuzzer de fontes (tests/fuzz_font.c), também repassado pelo test_font.c
// em cada arquivo do corpus mínimo versionado (tests/fuzz/font/).
//
// Uma fonte inteira não cabe no tamanho das entradas do libFuzzer; a entrada são trocas de bytes
// numa fonte real (Inter Italic, recortada: 920 glifos, cmap, glyf composto, kerning na GPOS) e o
// texto a moldar. Entrada: um byte com o número de trocas (até 16); cada troca são 4 bytes: a
// tabela (o índice no diretório, módulo o número de tabelas; 255 = o diretório), o deslocamento de
// 16 bits dentro dela (módulo o tamanho) e o byte novo; o resto é o texto (UTF-8 qualquer). A
// fonte mutada é carregada; se carrega, o texto é moldado e medido, e cada glifo rasterizado em
// dois tamanhos com o cache de glifos: os sanitizers acusam leitura fora dos limites e
// comportamento indefinido, e o alvo confere que as medidas saem finitas.

static const u8 fuzz_font_file[] = {
#embed "../assets/fonts/Inter-Italic.ttf"
};

typedef struct Fuzz_Font {
    Arena *arena;
    u8 *file;       // a cópia em que as trocas são feitas (e desfeitas)
    u32 tables;     // tabelas no diretório
    u64 offset[64]; // início e tamanho de cada uma
    u64 length[64];
} Fuzz_Font;

static u64 fuzz_font_be32(const u8 *p)
{
    return (u64) p[0] << 24u | (u64) p[1] << 16u | (u64) p[2] << 8u | p[3];
}

static void fuzz_font_init(Fuzz_Font *f)
{
    *f = (Fuzz_Font) {.arena = arena_create(MB(4))};
    f->file = PUSH_ARRAY_NO_ZERO(f->arena, u8, sizeof(fuzz_font_file));
    memcpy(f->file, fuzz_font_file, sizeof(fuzz_font_file));
    f->tables = MIN((u32) fuzz_font_file[4] << 8u | fuzz_font_file[5], 64u);
    for (u32 i = 0; i < f->tables; i++) {
        const u8 *record = fuzz_font_file + 12 + 16 * (u64) i;
        f->offset[i] = fuzz_font_be32(record + 8);
        f->length[i] = MAX(fuzz_font_be32(record + 12), 1u);
        ASSERT(f->offset[i] + f->length[i] <= sizeof(fuzz_font_file));
    }
}

// O libFuzzer nunca libera (o processo sai); o teste que repassa o corpus, sim.
[[maybe_unused]] static void fuzz_font_free(Fuzz_Font *f) { arena_destroy(f->arena); }

static void fuzz_font_input(Fuzz_Font *f, const u8 *data, u64 size)
{
    if (size == 0) {
        return;
    }
    u32 wanted = data[0] % 17u;
    u64 at = 1;
    u64 changed[16];
    u32 changes = 0;
    for (; changes < wanted && at + 4 <= size; changes++, at += 4) {
        u32 table = data[at];
        u64 where = (u64) data[at + 1] << 8u | data[at + 2];
        if (table == 255u) {
            where %= 12u + 16u * (u64) f->tables; // o cabeçalho e o diretório
        } else {
            table %= f->tables;
            where = f->offset[table] + where % f->length[table];
        }
        changed[changes] = where;
        f->file[where] = data[at + 3];
    }
    TempArena temp = temp_begin(f->arena);
    Font_LoadResult result =
        font_face_load(temp.arena, str8(f->file, sizeof(fuzz_font_file)), S8("mutante"));
    if (result.face != nullptr) {
        Str8 text = str8(data + at, MIN(size - at, 256u));
        const f32 sizes[2] = {13.0f, 37.5f};
        // Um cache por entrada: a chave dele é o endereço da face, que a próxima pode repetir.
        Font_Cache *cache = font_cache_create(MB(2));
        font_cache_begin_frame(cache);
        for (u32 s = 0; s < 2; s++) {
            Font_VMetrics metrics = font_vmetrics(result.face, sizes[s]);
            ASSERT(isfinite(metrics.ascent) && isfinite(metrics.descent) &&
                   isfinite(metrics.line_height));
            Font_Run run = font_shape(temp.arena, result.face, sizes[s], text);
            ASSERT(isfinite(run.width) && run.count <= text.len);
            ASSERT(font_measure(result.face, sizes[s], text) == run.width);
            for (u32 i = 0; i < run.count; i++) {
                const Font_Glyph *g = &run.glyphs[i];
                ASSERT(isfinite(g->x) && isfinite(g->advance) && g->byte_offset < text.len);
                Font_GlyphBitmap mask =
                    font_cache_glyph(cache, result.face, g->glyph, sizes[s], i % 4u);
                ASSERT(mask.coverage == nullptr ||
                       (mask.width > 0 && mask.height > 0 && mask.stride >= mask.width));
            }
        }
        font_cache_destroy(cache);
    } else {
        ASSERT(result.error.len > 0 && utf8_is_valid(result.error));
    }
    temp_end(temp);
    for (u32 i = 0; i < changes; i++) {
        f->file[changed[i]] = fuzz_font_file[changed[i]];
    }
}
