// fuzz_jpeg.c — fuzzer de cobertura do decodificador de JPEG (baseline e progressivo, a redução na
// IDCT), com o libFuzzer do Clang sob AddressSanitizer e UBSan: ./build.sh fuzz jpeg [segundos]. O
// alvo está em fuzz_jpeg.inc (o test_jpeg.c repassa o corpus versionado em tests/fuzz/jpeg/ por
// ele); o dicionário, fuzz_jpeg.dict.

#include "base/base.h"
#include "base/base.c"
#include "jpeg/jpeg.c"

#include "fuzz_jpeg.inc"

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
    fuzz_jpeg_input(fuzz_arena, data, size);
    return 0;
}
