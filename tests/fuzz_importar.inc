// fuzz_importar.inc — o alvo do fuzzer das importações (tests/fuzz_importar.c), também repassado
// pelo test_agente.c em cada arquivo do corpus mínimo versionado (tests/fuzz/importar/).
//
// A entrada é o arquivo JSON, importado (import_json, todos os formatos) num lote que se desfaz no
// fim (o caminho do `validar`), com os arquivos citados numa pasta que não existe. Recusada, o
// motivo vem em UTF-8 e não vazio; aceita, o resumo também; e o banco volta ao de partida.

static void fuzz_importar_input(Db *db, Arena *arena, const u8 *data, u64 size)
{
    u64 pos = arena_pos(arena);
    Str8 error = {0};
    Str8 summary = {0};
    ASSERT(db_batch_begin(db, arena, &error));
    bool ok = import_json(db, arena, str8(data, size), S8("/nao-existe/fuzz.json"),
                          S8("2026-11-27 12:00:00"), &summary, &error);
    if (ok) {
        ASSERT(utf8_is_valid(summary));
    } else {
        ASSERT(error.len > 0 && utf8_is_valid(error));
    }
    ASSERT(db_batch_end(db, arena, false, &error)); // desfaz: o banco de partida volta
    arena_pop_to(arena, pos);
}
