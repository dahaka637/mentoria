// fuzz_math.c — fuzzer de cobertura do módulo de matemática e da leitura da tabela MATH, com o
// libFuzzer do Clang sob AddressSanitizer e UBSan: ./build.sh fuzz math [segundos].
//
// Entrada: um byte de opções (bit 0: estilo de exibição; bit 1: corromper a tabela MATH); se
// corromper, um byte com o número de trocas (até 16) e as trocas (deslocamento de 16 bits dentro
// da tabela e o byte novo); o resto é o LaTeX. Os sanitizers acusam leitura fora dos limites,
// estouro e comportamento indefinido; o alvo confere ainda que as medidas saem finitas e que
// todo erro vem com mensagem e posição dentro do texto.

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c"

static const u8 math_font_file[] = {
#embed "../assets/fonts/ConcurseiroMatematica.ttf"
};

static Arena *fuzz_arena;
static Font_Face *fuzz_face;
static u8 *fuzz_file; // cópia da fonte para as trocas
static u64 fuzz_math_offset;
static u64 fuzz_math_length;

// A assinatura e a ligação externa são as que o libFuzzer chama.
// NOLINTBEGIN(misc-use-internal-linkage, readability-non-const-parameter)
int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerTestOneInput(const u8 *data, size_t size);

int LLVMFuzzerInitialize(int *argc, char ***argv)
// NOLINTEND(misc-use-internal-linkage, readability-non-const-parameter)
{
    (void) argc;
    (void) argv;
    fuzz_arena = arena_create(MB(4));
    Str8 file = str8(math_font_file, sizeof(math_font_file));
    Font_LoadResult result = font_face_load(fuzz_arena, file, S8("matemática"));
    ASSERT(result.face != nullptr && font_math_present(result.face));
    fuzz_face = result.face;
    fuzz_file = PUSH_ARRAY_NO_ZERO(fuzz_arena, u8, file.len);
    memcpy(fuzz_file, file.data, file.len);
    u32 count = (u32) file.data[4] << 8u | file.data[5];
    for (u32 i = 0; i < count; i++) {
        const u8 *record = file.data + 12 + 16 * (u64) i;
        if (memcmp(record, "MATH", 4) == 0) {
            fuzz_math_offset = (u64) record[8] << 24u | (u64) record[9] << 16u |
                               (u64) record[10] << 8u | record[11];
            fuzz_math_length = (u64) record[12] << 24u | (u64) record[13] << 16u |
                               (u64) record[14] << 8u | record[15];
        }
    }
    ASSERT(fuzz_math_length > 0);
    return 0;
}

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
    if (size == 0) {
        return 0;
    }
    u8 options = data[0];
    u64 at = 1;
    TempArena temp = temp_begin(fuzz_arena);
    const Font_Face *face = fuzz_face;
    u64 changed[16];
    u32 changes = 0;
    if ((options & 2u) != 0 && at < size) {
        u32 wanted = data[at++] % 17u; // até 16 trocas
        for (; changes < wanted && at + 3 <= size; changes++, at += 3) {
            changed[changes] =
                fuzz_math_offset + ((u64) data[at] << 8u | data[at + 1]) % fuzz_math_length;
            fuzz_file[changed[changes]] = data[at + 2];
        }
        Font_LoadResult result =
            font_face_load(fuzz_arena, str8(fuzz_file, sizeof(math_font_file)), S8("mutante"));
        face = result.face;
    }
    if (face != nullptr) {
        Str8 latex = str8(data + at, size - at);
        Math_Layout layout = math_layout(fuzz_arena, face, latex, (options & 1u) != 0);
        ASSERT(isfinite(layout.width) && isfinite(layout.height) && isfinite(layout.depth));
        for (u32 i = 0; i < layout.glyph_count; i++) {
            ASSERT(isfinite(layout.glyphs[i].x) && isfinite(layout.glyphs[i].y));
        }
        if (layout.error.len > 0) {
            ASSERT(layout.error_offset <= latex.len && layout.glyph_count == 0);
            // A mensagem vai para a tela: de um texto UTF-8, sai UTF-8.
            ASSERT(!utf8_is_valid(latex) || utf8_is_valid(layout.error));
        }
        ASSERT(layout.glyph_count + layout.rect_count <= MATH_MAX_ITEMS);
    }
    for (u32 i = 0; i < changes; i++) {
        fuzz_file[changed[i]] = math_font_file[changed[i]];
    }
    temp_end(temp);
    return 0;
}
