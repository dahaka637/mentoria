// fuzz_svg.c — fuzzer de cobertura do módulo de desenhos (o XML, o CSS, os caminhos, os degradês,
// os marcadores, o texto e o desenho inteiro), com o libFuzzer do Clang sob AddressSanitizer e
// UBSan: ./build.sh fuzz svg [segundos]. O alvo e o formato da entrada estão em fuzz_svg.inc (o
// test_svg.c repassa o corpus versionado em tests/fuzz/svg/ por ele).

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"
#include "svg/svg.c"

#include "fuzz_svg.inc"

static Fuzz_Svg fuzz_svg;

// A assinatura e a ligação externa são as que o libFuzzer chama.
// NOLINTBEGIN(misc-use-internal-linkage, readability-non-const-parameter)
int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerTestOneInput(const u8 *data, size_t size);

int LLVMFuzzerInitialize(int *argc, char ***argv)
// NOLINTEND(misc-use-internal-linkage, readability-non-const-parameter)
{
    (void) argc;
    (void) argv;
    fuzz_svg_init(&fuzz_svg);
    return 0;
}

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
    fuzz_svg_input(&fuzz_svg, data, size);
    return 0;
}
