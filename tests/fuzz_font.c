// fuzz_font.c — fuzzer de cobertura do leitor de TrueType (diretório, cmap, glyf e loca, hmtx,
// kerning da GPOS), da moldagem e da rasterização dos glifos com o cache, com o libFuzzer do Clang
// sob AddressSanitizer e UBSan: ./build.sh fuzz font [segundos]. O alvo e o formato da entrada
// estão em fuzz_font.inc (o test_font.c repassa o corpus versionado em tests/fuzz/font/ por ele).

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"

#include "fuzz_font.inc"

static Fuzz_Font fuzz_font;

// A assinatura e a ligação externa são as que o libFuzzer chama.
// NOLINTBEGIN(misc-use-internal-linkage, readability-non-const-parameter)
int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerTestOneInput(const u8 *data, size_t size);

int LLVMFuzzerInitialize(int *argc, char ***argv)
// NOLINTEND(misc-use-internal-linkage, readability-non-const-parameter)
{
    (void) argc;
    (void) argv;
    fuzz_font_init(&fuzz_font);
    return 0;
}

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
    fuzz_font_input(&fuzz_font, data, size);
    return 0;
}
