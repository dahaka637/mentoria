// fuzz_pacote.inc — o alvo do fuzzer dos pacotes da atualização (tests/fuzz_pacote.c), também
// repassado pelo test_atualizacao.c em cada arquivo do corpus mínimo versionado
// (tests/fuzz/pacote/).
//
// Entrada: um byte de opções e o resto. Com o bit 0 ligado, o resto é um tar cru, embrulhado aqui
// num gzip de blocos guardados (sem compressão), com o CRC e o tamanho certos: sem isso, quase toda
// mutação para no inflate e o fuzzer não chega ao leitor do tar. A leitura termina em erro (a
// mensagem em UTF-8) ou num pacote dentro dos limites, que é conferido pelo SHA256SUMS dele; a
// lista de resumos e a assinatura também passam pelos leitores deles.

#define FUZZ_PACOTE_RAIZ "MentorIA-9.9.9-linux-x86_64"

// `tar` num gzip de blocos deflate guardados (até 65535 bytes cada), na arena.
static Str8 fuzz_pacote_gzip(Arena *arena, Str8 tar)
{
    u64 blocks = tar.len / 65535u + 1u;
    u64 total = 10u + tar.len + blocks * 5u + 8u;
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, total);
    static const u8 header[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3};
    memcpy(out, header, sizeof(header));
    u64 at = sizeof(header);
    u64 done = 0;
    do {
        u64 take = MIN(tar.len - done, 65535u);
        out[at++] = done + take == tar.len ? 1u : 0u; // BFINAL, BTYPE 00
        out[at++] = (u8) (take & 0xFFu);
        out[at++] = (u8) (take >> 8u);
        out[at++] = (u8) (~take & 0xFFu);
        out[at++] = (u8) ((~take >> 8u) & 0xFFu);
        memcpy(out + at, tar.data + done, take);
        at += take;
        done += take;
    } while (done < tar.len);
    u32 crc = png_crc32_of(tar);
    u32 size = (u32) tar.len;
    u8 tail[8];
    for (u32 k = 0; k < 4; k++) {
        tail[k] = (u8) (crc >> (8u * k));
        tail[4u + k] = (u8) (size >> (8u * k));
    }
    ASSERT(at + sizeof(tail) == total);
    memcpy(out + at, tail, sizeof(tail));
    return str8(out, total);
}

static void fuzz_pacote_input(Arena *arena, const u8 *data, u64 size)
{
    if (size == 0) {
        return;
    }
    TempArena temp = temp_begin(arena);
    Str8 bytes = str8(data + 1, size - 1);
    if ((data[0] & 1u) != 0) {
        bytes = fuzz_pacote_gzip(temp.arena, bytes);
    }
    Atu_Pacote pacote = {0};
    Str8 error = {0};
    if (atu_pacote_ler(temp.arena, bytes, S8(FUZZ_PACOTE_RAIZ), &pacote, &error)) {
        ASSERT(pacote.total > 0 && pacote.total <= ATU_ENTRADAS_MAX);
        u64 total = 0;
        for (u32 i = 0; i < pacote.total; i++) {
            const Atu_Entrada *e = &pacote.entradas[i];
            ASSERT(e->caminho.len > 0 && utf8_is_valid(e->caminho));
            Str8 c = e->caminho;
            ASSERT(!str8_equal(c, S8("..")) && !str8_starts_with(c, S8("../")) &&
                   !str8_ends_with(c, S8("/..")) && str8_find(c, S8("/../"), 0) >= c.len);
            ASSERT(e->caminho.data[0] != '/' && (!e->pasta || e->dados.len == 0));
            total += e->dados.len;
        }
        ASSERT(total <= ATU_TOTAL_MAX);
        if (!atu_pacote_confere(temp.arena, &pacote, &error)) {
            ASSERT(error.len > 0 && utf8_is_valid(error));
        }
    } else {
        ASSERT(error.len > 0 && utf8_is_valid(error));
    }
    // Os mesmos bytes como lista de resumos e como assinatura: nada cai.
    u8 digest[SHA256_DIGEST_BYTES];
    (void) atu_somas_resumo(bytes, S8("bin/mentoria"), digest);
    static const Atu_Chave key = {"teste", {1}};
    (void) atu_assinatura_confere(S8("x"), bytes, &key, 1);
    temp_end(temp);
}
