// fuzz_png.c — fuzzer de cobertura do decodificador de PNG (e do inflate), com o libFuzzer do Clang
// sob AddressSanitizer e UBSan: ./build.sh fuzz png [segundos]. O alvo está em fuzz_png.inc (o
// test_png.c repassa o corpus versionado em tests/fuzz/png/ por ele); o dicionário,
// fuzz_png.dict.

#include "base/base.h"
#include "base/base.c"
#include "png/png.c"

#include "fuzz_png.inc"

static Arena *fuzz_arena;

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
    return 0;
}

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
    fuzz_png_input(fuzz_arena, data, size);
    return 0;
}
