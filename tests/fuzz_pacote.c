// fuzz_pacote.c — fuzzer de cobertura dos leitores dos pacotes da atualização (o tar.gz e o zip,
// src/atualizacao/), com o libFuzzer do Clang sob AddressSanitizer e UBSan: ./build.sh fuzz pacote
// [segundos]. O alvo está em fuzz_pacote.inc (o test_atualizacao.c repassa o corpus versionado em
// tests/fuzz/pacote/ por ele).

#include "base/base.h"
#include "base/base.c"
#include "png/png.c"
#include "atualizacao/atualizacao.c"

#include "fuzz_pacote.inc"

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
    fuzz_pacote_input(fuzz_arena, data, size);
    return 0;
}
