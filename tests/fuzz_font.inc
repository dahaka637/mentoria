// fuzz_font.inc — o alvo do fuzzer de fontes (tests/fuzz_font.c), também repassado pelo test_font.c
// em cada arquivo do corpus mínimo versionado (tests/fuzz/font/).
//
// Uma fonte inteira não cabe no tamanho das entradas do libFuzzer; a entrada são trocas de bytes
// numa fonte real e o texto a moldar. As fontes: o Inter Italic recortado (920 glifos, cmap, glyf
// composto, kerning na GPOS) e o Noto Color Emoji (as ligaduras da GSUB das sequências, a COLRv1 e
// a CPAL: os glifos coloridos). Entrada: um
// byte com o número de trocas (o resto da divisão por 17: até 16) e a fonte (o quociente: par, o
// Inter; ímpar, o emoji); cada troca são 4 bytes: a tabela (o índice no diretório, módulo o número
// de tabelas; 255 = o diretório), o deslocamento de 16 bits dentro dela (módulo o tamanho) e o byte
// novo; o resto é o texto (UTF-8 qualquer). A fonte mutada é carregada; se carrega, o texto é
// moldado e medido nela sozinha e com a reserva (o Inter mutado com o emoji intacto de reserva, ou
// o Inter intacto com o emoji mutado), e cada glifo rasterizado em dois tamanhos com o cache de
// glifos (os coloridos desenhados pelo grafo da COLR): os sanitizers acusam leitura fora dos
// limites e comportamento indefinido, e o alvo confere que as medidas saem finitas.

static const u8 fuzz_font_inter[] = {
#embed "../assets/fonts/Inter-Italic.ttf"
};
static const u8 fuzz_font_emoji[] = {
#embed "../assets/fonts/NotoColorEmoji-Regular.ttf"
};

typedef struct Fuzz_FontFile {
    const u8 *original;
    u64 size;
    u8 *file;       // a cópia em que as trocas são feitas (e desfeitas)
    u32 tables;     // tabelas no diretório
    u64 offset[64]; // início e tamanho de cada uma
    u64 length[64];
} Fuzz_FontFile;

typedef struct Fuzz_Font {
    Arena *arena;
    Fuzz_FontFile files[2]; // o Inter Italic e o Noto Color Emoji
    Font_Face *intact[2];   // as mesmas, sem trocas
} Fuzz_Font;

static u64 fuzz_font_be32(const u8 *p)
{
    return (u64) p[0] << 24u | (u64) p[1] << 16u | (u64) p[2] << 8u | p[3];
}

static void fuzz_font_file_init(Fuzz_Font *f, Fuzz_FontFile *file, const u8 *original, u64 size)
{
    *file = (Fuzz_FontFile) {.original = original, .size = size};
    file->file = PUSH_ARRAY_NO_ZERO(f->arena, u8, size);
    memcpy(file->file, original, size);
    file->tables = MIN((u32) original[4] << 8u | original[5], 64u);
    for (u32 i = 0; i < file->tables; i++) {
        const u8 *record = original + 12 + 16 * (u64) i;
        file->offset[i] = fuzz_font_be32(record + 8);
        file->length[i] = MAX(fuzz_font_be32(record + 12), 1u);
        ASSERT(file->offset[i] + file->length[i] <= size);
    }
}

static void fuzz_font_init(Fuzz_Font *f)
{
    *f = (Fuzz_Font) {.arena = arena_create(MB(8))};
    fuzz_font_file_init(f, &f->files[0], fuzz_font_inter, sizeof(fuzz_font_inter));
    fuzz_font_file_init(f, &f->files[1], fuzz_font_emoji, sizeof(fuzz_font_emoji));
    for (u32 i = 0; i < 2; i++) {
        Str8 bytes = str8(f->files[i].original, f->files[i].size);
        f->intact[i] = font_face_load(f->arena, bytes, S8("intacta")).face;
        ASSERT(f->intact[i] != nullptr);
    }
}

// O libFuzzer nunca libera (o processo sai); o teste que repassa o corpus, sim.
[[maybe_unused]] static void fuzz_font_free(Fuzz_Font *f) { arena_destroy(f->arena); }

// Molda e mede `text` em `face` (com as reservas que ela tiver) e rasteriza cada glifo.
static void fuzz_font_run(Arena *arena, const Font_Face *face, Str8 text)
{
    const f32 sizes[2] = {13.0f, 37.5f};
    // Um cache por moldagem: a chave dele é o endereço da face, que a próxima entrada pode repetir.
    Font_Cache *cache = font_cache_create(MB(2));
    font_cache_begin_frame(cache);
    for (u32 s = 0; s < 2; s++) {
        Font_VMetrics metrics = font_vmetrics(face, sizes[s]);
        ASSERT(isfinite(metrics.ascent) && isfinite(metrics.descent) &&
               isfinite(metrics.line_height));
        Font_Run run = font_shape(arena, face, sizes[s], text);
        ASSERT(isfinite(run.width) && run.count <= text.len);
        ASSERT(font_measure(face, sizes[s], text) == run.width);
        for (u32 i = 0; i < run.count; i++) {
            const Font_Glyph *g = &run.glyphs[i];
            ASSERT(isfinite(g->x) && isfinite(g->advance) && g->byte_offset < text.len);
            Font_GlyphBitmap mask =
                font_cache_glyph(cache, face, g->glyph, sizes[s], i % 4u, 0xFF000000u);
            ASSERT(mask.coverage == nullptr || mask.pixels == nullptr);
            ASSERT((mask.coverage == nullptr && mask.pixels == nullptr) ||
                   (mask.width > 0 && mask.height > 0 && mask.stride >= mask.width));
        }
    }
    font_cache_destroy(cache);
}

static void fuzz_font_input(Fuzz_Font *f, const u8 *data, u64 size)
{
    if (size == 0) {
        return;
    }
    u32 wanted = data[0] % 17u;
    u32 which = data[0] / 17u % 2u; // 0: o Inter; 1: o emoji
    Fuzz_FontFile *file = &f->files[which];
    u64 at = 1;
    u64 changed[16];
    u32 changes = 0;
    for (; changes < wanted && at + 4 <= size; changes++, at += 4) {
        u32 table = data[at];
        u64 where = (u64) data[at + 1] << 8u | data[at + 2];
        if (table == 255u) {
            where %= 12u + 16u * (u64) file->tables; // o cabeçalho e o diretório
        } else {
            table %= file->tables;
            where = file->offset[table] + where % file->length[table];
        }
        changed[changes] = where;
        file->file[where] = data[at + 3];
    }
    TempArena temp = temp_begin(f->arena);
    Font_LoadResult result =
        font_face_load(temp.arena, str8(file->file, file->size), S8("mutante"));
    if (result.face != nullptr) {
        Str8 text = str8(data + at, MIN(size - at, 256u));
        fuzz_font_run(temp.arena, result.face, text);
        // Com a reserva: o Inter mutado com o emoji intacto, ou o Inter intacto com o emoji
        // mutado (as ligaduras dele), desfeita antes de a face mutada sair da arena.
        if (which == 0) {
            const Font_Face *fallback = f->intact[1];
            font_face_set_fallbacks(result.face, &fallback, 1);
            fuzz_font_run(temp.arena, result.face, text);
        } else {
            const Font_Face *fallback = result.face;
            font_face_set_fallbacks(f->intact[0], &fallback, 1);
            fuzz_font_run(temp.arena, f->intact[0], text);
            font_face_set_fallbacks(f->intact[0], nullptr, 0);
        }
    } else {
        ASSERT(result.error.len > 0 && utf8_is_valid(result.error));
    }
    temp_end(temp);
    for (u32 i = 0; i < changes; i++) {
        file->file[changed[i]] = file->original[changed[i]];
    }
}
