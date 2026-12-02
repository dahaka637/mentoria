// fuzz_importar.c — fuzzer de cobertura das importações (import_json: todos os formatos que os
// agentes gravam), com o libFuzzer do Clang sob AddressSanitizer e UBSan: ./build.sh fuzz importar
// [segundos].
//
// O banco é um só, em memória, com o edital de verdade importado (para que os cronogramas, os
// materiais e as questões passem da forma e cheguem às regras que leem o banco); o alvo, em
// fuzz_importar.inc (o test_agente.c repassa o corpus versionado em tests/fuzz/importar/ por ele),
// desfaz cada entrada no fim: o banco não cresce. O dicionário, fuzz_importar.dict.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c"
#include "png/png.c"
#include "jpeg/jpeg.c"
#include "db/db.c"
#include "import/import.c"

static const u8 FUZZ_EDITAL[] = {
#embed "../dados/editais/concordia-2026-analista-gestao-administrativa.json"
};

#include "fuzz_importar.inc"

static Arena *fuzz_arena;
static Db *fuzz_db;

static void fuzz_setup(void)
{
    ASSERT(sqlite3_initialize() == SQLITE_OK);
    fuzz_arena = arena_create(MB(8));
    Str8 error = {0};
    fuzz_db = db_open(fuzz_arena, S8(":memory:"), &error);
    ASSERT(fuzz_db != nullptr);
    ASSERT(db_import_edital(fuzz_db, fuzz_arena, str8(FUZZ_EDITAL, sizeof FUZZ_EDITAL), nullptr,
                            &error));
}

// A assinatura e a ligação externa são as que o libFuzzer chama.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const u8 *data, size_t size);

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
    if (fuzz_db == nullptr) {
        fuzz_setup();
    }
    fuzz_importar_input(fuzz_db, fuzz_arena, data, size);
    return 0;
}
