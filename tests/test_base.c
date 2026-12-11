// test_base.c — testes da camada base (também no Windows, pelo Wine: os arquivos de base_file.h).

#include "base/base.h"
#include "base/base.c"

#include "test.h"

#include <stdlib.h>   // getenv
#include <string.h>   // memcmp, strcmp
#include <sys/stat.h> // mkfifo
#include <unistd.h>   // getpid (o mingw-w64 também tem)

TEST(test_arena_alignment_and_zeroing)
{
    Arena *arena = arena_create(0);
    u8 *a = arena_push(arena, 3, 1);
    u64 *b = PUSH_STRUCT(arena, u64);
    void *c = arena_push(arena, 10, 64);
    CHECK(a != nullptr);
    CHECK(((uintptr_t) b % alignof(u64)) == 0);
    CHECK(((uintptr_t) c % 64) == 0);
    CHECK(*b == 0);

    // Memória reaproveitada depois de pop volta zerada em arena_push.
    u64 mark = arena_pos(arena);
    u8 *dirty = arena_push(arena, 128, 1);
    memset(dirty, 0xAB, 128);
    arena_pop_to(arena, mark);
    u8 *clean = arena_push(arena, 128, 1);
    CHECK(clean == dirty);
    bool all_zero = true;
    for (int i = 0; i < 128; i++) {
        all_zero = all_zero && clean[i] == 0;
    }
    CHECK(all_zero);
    arena_destroy(arena);
}

// Sob o AddressSanitizer, só o que foi alocado e ainda não foi devolvido pode ser acessado:
// a sobra do bloco e a memória liberada por pop/temp_end ficam envenenadas.
TEST(test_arena_asan_poisoning)
{
#if defined(__SANITIZE_ADDRESS__)
    Arena *arena = arena_create(KB(8));
    u8 *a = arena_push(arena, 13, 1);
    CHECK(!__asan_address_is_poisoned(a + 12));
    CHECK(__asan_address_is_poisoned(a + 13)); // logo depois da alocação

    TempArena temp = temp_begin(arena);
    u8 *b = arena_push(arena, 64, 16);
    u8 *far = arena_push(arena, KB(16), 16); // num bloco novo
    CHECK(!__asan_address_is_poisoned(b + 63) && !__asan_address_is_poisoned(far));
    temp_end(temp);
    CHECK(__asan_address_is_poisoned(b));
    CHECK(__asan_address_is_poisoned(a + 13));
    CHECK(!__asan_address_is_poisoned(a + 12));

    u8 *again = arena_push(arena, 64, 16);
    CHECK(again == b && !__asan_address_is_poisoned(b + 63));
    arena_clear(arena);
    CHECK(__asan_address_is_poisoned(a));
    arena_destroy(arena);
#endif
}

TEST(test_arena_blocks_and_pop)
{
    Arena *arena = arena_create(KB(8));
    u64 start = arena_pos(arena);

    // Força vários blocos, inclusive um maior que o tamanho padrão.
    u8 *small = arena_push(arena, KB(6), 16);
    u8 *big = arena_push(arena, KB(64), 16);
    u8 *after = arena_push(arena, 100, 16);
    memset(big, 0x5A, KB(64));
    CHECK(small != nullptr && big != nullptr && after != nullptr);
    CHECK(big[KB(64) - 1] == 0x5A);
    CHECK(arena_pos(arena) > start + KB(70));

    u64 mid = arena_pos(arena);
    (void) arena_push(arena, KB(32), 16);
    arena_pop_to(arena, mid);
    CHECK_EQ_INT(arena_pos(arena), mid);

    arena_clear(arena);
    CHECK_EQ_INT(arena_pos(arena), start);

    // Depois de limpar, a arena continua utilizável.
    u32 *values = PUSH_ARRAY(arena, u32, 1000);
    values[999] = 7;
    CHECK(values[999] == 7);
    arena_destroy(arena);
}

// Um bloco liberado fica de reserva (o maior, até ARENA_SPARE_MAX): o próximo que faltar o
// reaproveita, no mesmo endereço e sem malloc, e ele fica envenenado enquanto espera; o maior que o
// teto volta ao malloc. A reserva sai com a arena (o LeakSanitizer confere).
TEST(test_arena_spare_block)
{
    Arena *arena = arena_create(KB(8));
    u64 mark = arena_pos(arena);
    u8 *big = arena_push(arena, KB(512), 16);
    memset(big, 1, KB(512));
    arena_pop_to(arena, mark);
#if defined(__SANITIZE_ADDRESS__)
    CHECK(__asan_address_is_poisoned(big));
#endif
    u8 *again = arena_push(arena, KB(300), 16); // cabe na reserva
    CHECK(again == big);
    CHECK(again[0] == 0 && again[KB(300) - 1] == 0); // arena_push zera
    // Dois blocos liberados de uma vez: fica o maior.
    u8 *second = arena_push(arena, KB(900), 16);
    arena_clear(arena);
    CHECK(arena->spare != nullptr && arena_pos(arena) == mark);
    u8 *reused = arena_push(arena, KB(800), 16);
    CHECK(reused == second);
    // Maior que o teto: não é guardado.
    arena_clear(arena);
    ArenaBlock *kept = arena->spare;
    (void) arena_push(arena, ARENA_SPARE_MAX + KB(4), 16);
    arena_clear(arena);
    CHECK(arena->spare == kept || arena->spare == nullptr);
    arena_destroy(arena);
}

TEST(test_temp_and_scratch)
{
    Arena *arena = arena_create(0);
    u64 before = arena_pos(arena);
    TempArena temp = temp_begin(arena);
    (void) arena_push(arena, 1000, 8);
    temp_end(temp);
    CHECK_EQ_INT(arena_pos(arena), before);

    TempArena s1 = scratch_begin(nullptr, 0);
    TempArena s2 = scratch_begin(&s1.arena, 1);
    CHECK(s1.arena != s2.arena);
    // Conflito com uma arena que não é de rascunho não impede nada.
    Arena *conflicts[2] = {arena, s1.arena};
    TempArena s3 = scratch_begin(conflicts, 2);
    CHECK(s3.arena != s1.arena);
    scratch_end(s3);
    scratch_end(s2);
    scratch_end(s1);
    arena_destroy(arena);
}

TEST(test_str8_basics)
{
    Str8 s = S8("  olá mundo \n");
    CHECK_STR8(str8_trim(s), S8("olá mundo"));
    CHECK_STR8(str8_substr(S8("abcdef"), 2, 4), S8("cd"));
    CHECK_STR8(str8_substr(S8("abc"), 2, 100), S8("c"));
    CHECK_STR8(str8_substr(S8("abc"), 5, 1), S8(""));
    CHECK_STR8(str8_prefix(S8("abc"), 10), S8("abc"));
    CHECK_STR8(str8_skip(S8("abc"), 10), S8(""));
    CHECK_STR8(str8_chop(S8("abc"), 1), S8("ab"));
    CHECK_STR8(str8_chop(S8("abc"), 9), S8(""));
    CHECK(str8_starts_with(S8("concurso"), S8("con")));
    CHECK(!str8_starts_with(S8("co"), S8("con")));
    CHECK(str8_ends_with(S8("edital.pdf"), S8(".pdf")));
    CHECK_EQ_INT(str8_find(S8("abcabc"), S8("ca"), 0), 2);
    CHECK_EQ_INT(str8_find(S8("abcabc"), S8("abc"), 1), 3);
    CHECK_EQ_INT(str8_find(S8("abc"), S8("x"), 0), 3);
    CHECK_EQ_INT(str8_find(S8("abc"), S8("abcd"), 0), 3);

    // Strings vazias (inclusive com ponteiro nulo) são seguras em todas as operações.
    Str8 empty = {nullptr, 0};
    CHECK(str8_equal(empty, S8("")));
    CHECK_STR8(str8_trim(empty), S8(""));
    CHECK_STR8(str8_substr(empty, 0, 5), S8(""));
    CHECK_EQ_INT(str8_find(empty, S8("a"), 0), 0);
    CHECK_STR8(str8_cstr(nullptr), S8(""));
}

TEST(test_str8_alloc)
{
    Arena *arena = arena_create(0);
    Str8 copy = str8_copy(arena, S8("prova"));
    CHECK_STR8(copy, S8("prova"));
    CHECK(copy.data[copy.len] == 0);
    CHECK(strcmp(str8_to_cstr(arena, S8("x")), "x") == 0);

    CHECK_STR8(str8_fmt(arena, "%d-%s-%.2f", 42, "ok", 1.5), S8("42-ok-1.50"));

    Str8List list = {0};
    str8_list_push(arena, &list, S8("a"));
    str8_list_push(arena, &list, S8("bc"));
    str8_list_push(arena, &list, S8(""));
    CHECK_STR8(str8_list_join(arena, &list, S8(", ")), S8("a, bc, "));
    Str8List none = {0};
    CHECK_STR8(str8_list_join(arena, &none, S8(", ")), S8(""));
    arena_destroy(arena);
}

TEST(test_str8_path_join)
{
    Arena *arena = arena_create(0);
    // O separador é o que a pasta já usa, também dentro do nome (o que valia era só a /).
    CHECK_STR8(str8_path_join(arena, S8("C:\\mentoria-teste"), S8("backup")),
               S8("C:\\mentoria-teste\\backup"));
    CHECK_STR8(str8_path_join(arena, S8("C:\\dados"), S8("brain/memoria/diario")),
               S8("C:\\dados\\brain\\memoria\\diario"));
    CHECK_STR8(str8_path_join(arena, S8("/home/dono/.local/share/concurseiro"), S8("brain")),
               S8("/home/dono/.local/share/concurseiro/brain"));
    CHECK_STR8(str8_path_join(arena, S8("C:/dados"), S8("arquivos/editais")),
               S8("C:/dados/arquivos/editais"));
    // A pasta que já termina no separador não ganha outro; a última barra decide.
    CHECK_STR8(str8_path_join(arena, S8("C:\\"), S8("x.db")), S8("C:\\x.db"));
    CHECK_STR8(str8_path_join(arena, S8("C:/a\\b"), S8("c/d")), S8("C:/a\\b\\c\\d"));
    // Sem separador na pasta, a /; a \ de um nome do Linux fica (é um caractere de nome).
    CHECK_STR8(str8_path_join(arena, S8("dados"), S8("brain")), S8("dados/brain"));
    CHECK_STR8(str8_path_join(arena, S8("/tmp"), S8("a\\b")), S8("/tmp/a\\b"));
    Str8 alone = str8_path_join(arena, (Str8) {}, S8("brain"));
    CHECK_STR8(alone, S8("brain"));
    CHECK(alone.data[alone.len] == 0);
    arena_destroy(arena);
}

TEST(test_str8_parse)
{
    i64 v = 0;
    CHECK(str8_to_i64(S8("0"), &v) && v == 0);
    CHECK(str8_to_i64(S8("-17"), &v) && v == -17);
    CHECK(str8_to_i64(S8("+8"), &v) && v == 8);
    CHECK(str8_to_i64(S8("9223372036854775807"), &v) && v == INT64_MAX);
    CHECK(str8_to_i64(S8("-9223372036854775808"), &v) && v == INT64_MIN);
    CHECK(!str8_to_i64(S8("9223372036854775808"), &v));
    CHECK(!str8_to_i64(S8("-9223372036854775809"), &v));
    CHECK(!str8_to_i64(S8(""), &v));
    CHECK(!str8_to_i64(S8("-"), &v));
    CHECK(!str8_to_i64(S8("12a"), &v));
    CHECK(!str8_to_i64(S8(" 1"), &v));

    f64 f = 0;
    CHECK(str8_to_f64(S8("1.25"), &f) && f == 1.25);
    CHECK(str8_to_f64(S8("-2e3"), &f) && f == -2000.0);
    CHECK(!str8_to_f64(S8("inf"), &f));
    CHECK(!str8_to_f64(S8("nan"), &f));
    CHECK(!str8_to_f64(S8("0x10"), &f));
    CHECK(!str8_to_f64(S8("1.5x"), &f));
    CHECK(!str8_to_f64(S8("1e999"), &f));
    CHECK(!str8_to_f64(S8(""), &f));
}

TEST(test_utf8_decode)
{
    struct {
        const char *bytes;
        u64 len;
        u32 codepoint;
        u32 size;
    } cases[] = {
        {"A", 1, 'A', 1},
        {"\xC3\xA7", 2, 0xE7, 2},                          // ç
        {"\xE2\x80\xA6", 3, 0x2026, 3},                    // …
        {"\xF0\x9F\x93\x9A", 4, 0x1F4DA, 4},               // 📚
        {"\x80", 1, UTF8_REPLACEMENT_CHAR, 1},             // continuação solta
        {"\xC0\xAF", 2, UTF8_REPLACEMENT_CHAR, 1},         // forma longa demais
        {"\xE0\x80\x80", 3, UTF8_REPLACEMENT_CHAR, 1},     // forma longa demais
        {"\xED\xA0\x80", 3, UTF8_REPLACEMENT_CHAR, 1},     // surrogate
        {"\xF4\x90\x80\x80", 4, UTF8_REPLACEMENT_CHAR, 1}, // acima de U+10FFFF
        {"\xF5\x80", 2, UTF8_REPLACEMENT_CHAR, 1},
        {"\xE2\x82", 2, UTF8_REPLACEMENT_CHAR, 2}, // truncada: maior subparte válida
        {"\xE2\x82\x41", 3, UTF8_REPLACEMENT_CHAR, 2},
        {"\xF0\x9F\x93", 3, UTF8_REPLACEMENT_CHAR, 3},
    };
    for (u64 i = 0; i < ARRAY_COUNT(cases); i++) {
        UTF8Decode d = utf8_decode((const u8 *) cases[i].bytes, cases[i].len);
        CHECK_EQ_INT(d.codepoint, cases[i].codepoint);
        CHECK_EQ_INT(d.size, cases[i].size);
    }
}

// A troca do inválido por U+FFFD (a saída de uma CLI em Latin-1, um surrogate vindo de um escape
// do JSON) e o corte por bytes sem partir um caractere.
TEST(test_utf8_repair_and_clip)
{
    Arena *arena = arena_create(0);
    Str8 good = S8("café, ação");
    Str8 same = str8_utf8_repair(arena, good);
    CHECK(same.data == good.data && same.len == good.len); // válido: sem cópia
    CHECK_STR8(str8_utf8_repair(arena, S8("caf\xE9")), S8("caf\xEF\xBF\xBD"));
    Str8 surrogate = str8_utf8_repair(arena, S8("a\xED\xA0\x80"
                                                "b"));
    CHECK(utf8_is_valid(surrogate));
    CHECK(str8_starts_with(surrogate, S8("a\xEF\xBF\xBD")) && str8_ends_with(surrogate, S8("b")));
    CHECK_STR8(str8_utf8_repair(arena, S8("fim\xC3")), S8("fim\xEF\xBF\xBD")); // cortado
    CHECK_STR8(str8_clip(S8("a\xC3\xA1"), 2), S8("a"));
    CHECK_STR8(str8_clip(S8("a\xC3\xA1"), 3), S8("a\xC3\xA1"));
    CHECK_STR8(str8_clip(S8("\xE2\x80\xA6x"), 2), S8(""));
    CHECK_STR8(str8_clip(S8("abc"), 0), S8(""));
    CHECK_STR8(str8_clip(S8("abc"), 9), S8("abc"));
    arena_destroy(arena);
}

TEST(test_utf8_roundtrip)
{
    // Todos os codepoints válidos codificam e decodificam de volta para si mesmos.
    bool ok = true;
    for (u32 cp = 0; cp <= UTF8_MAX_CODEPOINT; cp++) {
        if (cp >= 0xD800 && cp <= 0xDFFF) {
            continue;
        }
        u8 buf[4];
        u32 n = utf8_encode(cp, buf);
        UTF8Decode d = utf8_decode(buf, n);
        ok = ok && d.codepoint == cp && d.size == n;
    }
    CHECK(ok);

    u8 buf[4];
    CHECK_EQ_INT(utf8_encode(0xD800, buf), 3);
    CHECK_EQ_INT(utf8_decode(buf, 3).codepoint, UTF8_REPLACEMENT_CHAR);
    CHECK_EQ_INT(utf8_encode(0x110000, buf), 3);

    CHECK(utf8_is_valid(S8("Questões de Língua Portuguesa — 2026")));
    CHECK(utf8_is_valid(S8("\xEF\xBF\xBD")));
    CHECK(!utf8_is_valid(S8("abc\xFF")));
    CHECK(!utf8_is_valid(S8("\xE2\x82")));
}

TEST(test_hash)
{
    CHECK(hash_str8(S8("hoje"), 0) == hash_str8(S8("hoje"), 0));
    CHECK(hash_str8(S8("hoje"), 0) != hash_str8(S8("hoje"), 1));
    CHECK(hash_str8(S8("hoje"), 0) != hash_str8(S8("hojf"), 0));
    CHECK(hash_str8(S8(""), 0) != hash_str8(S8(""), 1));
    CHECK(hash_u64(1) != hash_u64(2));
}

TEST(test_math)
{
    Rect a = rect_xywh(0, 0, 10, 10);
    Rect b = rect_xywh(5, 5, 10, 10);
    Rect i = rect_intersect(a, b);
    CHECK(i.x0 == 5 && i.y0 == 5 && i.x1 == 10 && i.y1 == 10);
    CHECK(rect_is_empty(rect_intersect(a, rect_xywh(20, 20, 1, 1))));
    CHECK(rect_contains(a, v2(0, 0)));
    CHECK(!rect_contains(a, v2(10, 5)));

    CHECK_EQ_INT(f32_round_to_i32(2.5f), 3);
    CHECK_EQ_INT(f32_round_to_i32(-2.5f), -3);
    CHECK_EQ_INT(f32_round_to_i32(1e20f), INT32_MAX);
    CHECK_EQ_INT(f32_round_to_i32(NAN), 0);

    CHECK(color_hex(0x123456) == 0xFF123456u);
    CHECK(color_with_alpha(color_hex(0x123456), 0.5f) == 0x80123456u);
    CHECK(color_mix(color_hex(0x000000), color_hex(0xFFFFFF), 0.5f) == 0xFF808080u);
}

TEST(test_trigonometry)
{
    // Contra a libm em f64: o erro fica no arredondamento do f32 em toda a faixa usada.
    f64 worst_sin = 0.0;
    f64 worst_cos = 0.0;
    for (i32 i = -200000; i <= 200000; i++) {
        f32 x = (f32) i * 0.0005f; // de −100 a 100 radianos
        f32 s, c;
        f32_sincos(x, &s, &c);
        worst_sin = MAX(worst_sin, fabs((f64) s - sin((f64) x)));
        worst_cos = MAX(worst_cos, fabs((f64) c - cos((f64) x)));
    }
    CHECK(worst_sin < 4e-7);
    CHECK(worst_cos < 4e-7);
    CHECK(f32_sin(0.0f) == 0.0f && f32_cos(0.0f) == 1.0f);
    CHECK_NEAR(f32_sin(F32_PI / 2.0f), 1.0, 1e-7);
    CHECK_NEAR(f32_sin(99999.0f), sin(99999.0), 1e-5);
    f32 s, c;
    f32_sincos(INFINITY, &s, &c);
    CHECK(isnan(s) && isnan(c));
    CHECK(isnan(f32_sin(NAN)));

    f64 worst_atan = 0.0;
    for (i32 a = -400; a <= 400; a++) {
        for (i32 b = -400; b <= 400; b += 7) {
            f32 y = (f32) a * 0.37f;
            f32 x = (f32) b * 0.53f;
            worst_atan = MAX(worst_atan, fabs((f64) f32_atan2(y, x) - atan2((f64) y, (f64) x)));
        }
    }
    CHECK(worst_atan < 4e-7);
    CHECK(f32_atan2(0.0f, 0.0f) == 0.0f);
    CHECK_NEAR(f32_atan2(1.0f, 0.0f), 1.5707963267949, 1e-7);
    CHECK_NEAR(f32_atan2(0.0f, -1.0f), 3.14159265358979, 1e-7);
    CHECK_NEAR(f32_atan2(-1.0f, -1.0f), -2.35619449019234, 1e-7);
    CHECK_NEAR(f32_atan2(1e-30f, 1e30f), 0.0, 1e-7);
    CHECK(isnan(f32_atan2(NAN, 1.0f)));
}

TEST(test_fold_search)
{
    // Letras latinas sem caixa nem acento; o resto fica.
    CHECK(utf8_fold('A') == 'a' && utf8_fold(0xC7) == 'c' && utf8_fold(0xE3) == 'a');
    CHECK(utf8_fold(0x141) == 'l' && utf8_fold(0x17F) == 's' && utf8_fold(0xDF) == 's');
    CHECK(utf8_fold(0xD7) == 0xD7 && utf8_fold(0x152) == 0x152 && utf8_fold(0x2026) == 0x2026);
    CHECK(utf8_fold('1') == '1');
    u64 begin = 0;
    u64 end = 0;
    CHECK(str8_find_folded(S8("Modalidades de licitação"), S8("LICITACAO"), &begin, &end));
    CHECK_EQ_INT(begin, 15);
    CHECK_EQ_INT(end, 26);
    CHECK(str8_find_folded(S8("Ação"), S8("ÇÃ"), &begin, &end) && begin == 1 && end == 5);
    CHECK(str8_find_folded(S8("crase"), S8("crase"), &begin, &end) && begin == 0 && end == 5);
    CHECK(!str8_find_folded(S8("Licitações"), S8("licitacao"), &begin, &end));
    CHECK(!str8_find_folded(S8("abc"), S8(""), &begin, &end));
    // O primeiro caractere acentuado no texto e na agulha; a agulha maior que o texto; uma agulha
    // longa (o caminho geral) e uma sequência inválida no meio.
    CHECK(str8_find_folded(S8("É ela"), S8("e"), &begin, &end) && begin == 0 && end == 2);
    CHECK(str8_find_folded(S8("crase"), S8("Ásé"), &begin, &end) && begin == 2 && end == 5);
    CHECK(!str8_find_folded(S8("ab"), S8("abc"), &begin, &end));
    CHECK(str8_find_folded(S8("a\xFF"
                              "b crase"),
                           S8("CRASE"), &begin, &end) &&
          begin == 4);
    {
        u8 long_needle[300];
        memset(long_needle, 'x', sizeof long_needle);
        u8 hay[310];
        memset(hay, 'X', sizeof hay);
        CHECK(str8_find_folded(str8(hay, sizeof hay), str8(long_needle, sizeof long_needle), &begin,
                               &end) &&
              begin == 0 && end == 300);
    }
    CHECK(!str8_find_folded(S8(""), S8("a"), &begin, &end));
    CHECK(!str8_find_folded(S8("ab"), S8("abc"), &begin, &end));
}

// Os acentos decompostos (NFD) viram a letra pronta (NFC), como o Python compõe.
TEST(test_compose)
{
    Arena *arena = arena_create(0);
    // "Ação, ÂNGULO, Último, über, Ç" em NFD.
    Str8 nfd = S8("Ac\xCC\xA7"
                  "a\xCC\x83o, A\xCC\x82NGULO, U\xCC\x81ltimo, u\xCC\x88"
                  "ber, C\xCC\xA7");
    CHECK_STR8(str8_compose(arena, nfd), S8("Ação, ÂNGULO, Último, über, Ç"));
    // O texto sem acento combinante volta o mesmo, sem cópia.
    Str8 plain = S8("Licitação e contratos");
    CHECK(str8_compose(arena, plain).data == plain.data);
    // Sem letra pronta (q com til), sem letra antes (no começo, depois de outro acento ou de uma
    // letra que já é pronta), o acento fica; bytes inválidos ficam como estavam.
    CHECK_STR8(str8_compose(arena, S8("q\xCC\x83 \xCC\x81"
                                      "a a\xCC\x81\xCC\x81 \xC3\xA1\xCC\x81")),
               S8("q\xCC\x83 \xCC\x81"
                  "a \xC3\xA1\xCC\x81 \xC3\xA1\xCC\x81"));
    CHECK_STR8(str8_compose(arena, S8("\xFF"
                                      "e\xCC\x81\xCC")),
               S8("\xFF\xC3\xA9\xCC"));
    CHECK_STR8(str8_compose(arena, S8("\xCC\x81")), S8("\xCC\x81"));
    // Letras de fora do português, do Latin-1 e do Latin Extended-A.
    CHECK_STR8(str8_compose(arena, S8("y\xCC\x88 Y\xCC\x88 s\xCC\x8C g\xCC\xA7 o\xCC\x8B")),
               S8("ÿ Ÿ š ģ ő"));
    arena_destroy(arena);
}

// ---- Log (base_log.h) -------------------------------------------------------------------------

typedef struct TestSink {
    u32 calls;
    LogLevel level;
    char line[LOG_LINE_MAX + 1];
    u64 len;
} TestSink;

static void test_sink(void *user, LogLevel level, const char *line, u64 len)
{
    TestSink *sink = user;
    sink->calls++;
    sink->level = level;
    sink->len = MIN(len, (u64) LOG_LINE_MAX);
    memcpy(sink->line, line, sink->len);
}

// O destino extra recebe a linha inteira, a mesma do stderr; abaixo do nível mínimo, nada; uma
// mensagem longa demais é cortada com "…" sem partir um caractere.
TEST(test_log_sink)
{
    TestSink sink = {0};
    log_set_sink(test_sink, &sink);
    log_set_min_level(LOG_LEVEL_INFO);
    LOG_DEBUG("não chega");
    CHECK_EQ_INT(sink.calls, 0);
    LOG_WARN("banco %s: %d", "ocupado", 3);
    CHECK_EQ_INT(sink.calls, 1);
    CHECK(sink.level == LOG_LEVEL_WARN);
    CHECK_STR8(str8((const u8 *) sink.line, sink.len), S8("[aviso] banco ocupado: 3\n"));

    Arena *arena = arena_create(0);
    char *long_text = PUSH_ARRAY(arena, char, 3 * LOG_LINE_MAX); // zerado: termina em '\0'
    for (u32 i = 0; i + 2 < 3 * LOG_LINE_MAX; i += 2) {
        long_text[i] = (char) 0xC3; // "ç" repetido: o corte cai entre os dois bytes de algum
        long_text[i + 1] = (char) 0xA7;
    }
    LOG_ERROR("%s", long_text);
    CHECK_EQ_INT(sink.calls, 2);
    CHECK(sink.len <= LOG_LINE_MAX);
    Str8 got = str8((const u8 *) sink.line, sink.len);
    CHECK(str8_starts_with(got, S8("[erro] ")));
    CHECK(str8_ends_with(got, S8("ç…\n")));
    log_set_sink(nullptr, nullptr);
    log_set_min_level(BUILD_DEBUG ? LOG_LEVEL_DEBUG : LOG_LEVEL_INFO);
    LOG_INFO("depois de desligado");
    CHECK_EQ_INT(sink.calls, 2);
    arena_destroy(arena);
}

// ---- Arquivos (base_file.h) -------------------------------------------------------------------
// Numa pasta temporária própria, com acentos no nome (no Windows, o caminho passa pelas APIs
// largas: é o que este teste confere no Wine).

// "<pasta temporária>/mentoria-base-<pid>-ção".
static Str8 test_file_root(Arena *arena)
{
    const char *names[] = {"TMPDIR", "TEMP", "TMP"};
    const char *dir = "/tmp";
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        const char *value = getenv(names[i]);
        if (value != nullptr && value[0] != '\0') {
            dir = value;
            break;
        }
    }
    return str8_fmt(arena, "%s/mentoria-base-%d-ção", dir, (int) getpid());
}

static Str8 test_path(Arena *arena, Str8 root, const char *name)
{
    return str8_fmt(arena, "%.*s/%s", (int) root.len, (const char *) root.data, name);
}

// Os nomes de `dir`, em ordem, separados por vírgula ("" se a listagem falhar).
static Str8 test_list(Arena *arena, Str8 dir)
{
    Str8List names = {0};
    Str8 error = {0};
    if (!file_list_dir(arena, dir, &names, &error)) {
        return S8("");
    }
    Str8 *sorted = PUSH_ARRAY(arena, Str8, names.count + 1u);
    u64 count = 0;
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        u64 at = count++;
        while (at > 0 &&
               strcmp(str8_to_cstr(arena, sorted[at - 1]), str8_to_cstr(arena, node->string)) > 0) {
            sorted[at] = sorted[at - 1];
            at--;
        }
        sorted[at] = node->string;
    }
    Str8List joined = {0};
    for (u64 i = 0; i < count; i++) {
        str8_list_push(arena, &joined, sorted[i]);
    }
    return str8_list_join(arena, &joined, S8(","));
}

TEST(test_file_dirs_and_atomic_write)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    Str8 deep = test_path(arena, root, "a/bê/c");
    CHECK(file_make_dirs(arena, deep, &error));
    CHECK(file_make_dirs(arena, deep, &error)); // a que já existe não é erro
    u64 free_bytes = 0;
    CHECK(file_disk_free(arena, deep, &free_bytes, &error) && free_bytes > 0);
    CHECK(!file_disk_free(arena, test_path(arena, root, "não/existe"), &free_bytes, &error));
    FileInfo info = {0};
    CHECK(file_info(arena, deep, &info, &error) && info.kind == FILE_KIND_DIRECTORY);
    CHECK(file_info(arena, test_path(arena, root, "nada"), &info, &error) &&
          info.kind == FILE_KIND_MISSING);

    // Gravar, ler de volta, gravar por cima: sem temporário sobrando ao lado.
    Str8 file = test_path(arena, root, "árvore.txt");
    CHECK(file_write_atomic(arena, file, S8("primeira versão"), &error));
    Str8 read = {0};
    CHECK(file_read_all(arena, file, KB(1), &read, &error));
    CHECK_STR8(read, S8("primeira versão"));
    CHECK(file_write_atomic(arena, file, S8("segunda"), &error));
    CHECK(file_read_all(arena, file, KB(1), &read, &error));
    CHECK_STR8(read, S8("segunda"));
    CHECK(file_info(arena, file, &info, &error) && info.kind == FILE_KIND_REGULAR &&
          info.size == 7);
    CHECK_STR8(test_list(arena, root), S8("a,árvore.txt"));
    // Vazio também é um arquivo.
    Str8 empty = test_path(arena, root, "vazio");
    CHECK(file_write_atomic(arena, empty, S8(""), &error));
    CHECK(file_read_all(arena, empty, 0, &read, &error) && read.len == 0);

    // O limite: o byte a mais de file_read_upto e o erro de file_read_all.
    CHECK(file_read_upto(arena, file, 3, &read, &error));
    CHECK_STR8(read, S8("segu"));
    CHECK(!file_read_all(arena, file, 6, &read, &error));
    CHECK_STR8(error, S8("o arquivo passa de 6 bytes"));
    CHECK(!file_read_all(arena, test_path(arena, root, "nada"), KB(1), &read, &error));
    CHECK_STR8(error, S8(FILE_ERROR_NOT_FOUND));
    CHECK(!file_read_all(arena, deep, KB(1), &read, &error));
    CHECK_STR8(error, S8(FILE_ERROR_DIRECTORY));

    // Um arquivo no caminho de uma pasta.
    CHECK(!file_make_dirs(arena, test_path(arena, root, "árvore.txt/x"), &error));
    CHECK(error.len > 0);

    // Trocar de nome por cima e apagar (o que não existe não é erro).
    Str8 other = test_path(arena, root, "outro.txt");
    CHECK(file_write_atomic(arena, other, S8("outro"), &error));
    CHECK(file_rename(arena, other, file, &error));
    CHECK(file_read_all(arena, file, KB(1), &read, &error));
    CHECK_STR8(read, S8("outro"));
    CHECK(file_delete(arena, file, &error));
    CHECK(file_delete(arena, file, &error));
    CHECK(file_delete(arena, empty, &error));

    // Pastas: a com conteúdo não se apaga; vazias, de dentro para fora.
    CHECK(!file_remove_dir(arena, test_path(arena, root, "a"), &error));
    CHECK(file_remove_dir(arena, deep, &error));
    CHECK(file_remove_dir(arena, test_path(arena, root, "a/bê"), &error));
    CHECK(file_remove_dir(arena, test_path(arena, root, "a"), &error));
    CHECK(file_remove_dir(arena, test_path(arena, root, "a"), &error)); // já não existe
    CHECK_STR8(test_list(arena, root), S8(""));
    CHECK(file_remove_dir(arena, root, &error));
    Str8List names = {0};
    CHECK(!file_list_dir(arena, root, &names, &error) && names.count == 0);
    arena_destroy(arena);
}

// A cópia em blocos (maior que um bloco de 64 KiB, com o último pela metade) e a listagem.
TEST(test_file_copy_and_list)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    CHECK(file_make_dirs(arena, root, &error));
    u64 size = KB(64) * 3u + 123u;
    u8 *bytes = PUSH_ARRAY(arena, u8, size);
    for (u64 i = 0; i < size; i++) {
        bytes[i] = (u8) (i * 7u + i / 251u);
    }
    Str8 from = test_path(arena, root, "origem.bin");
    Str8 to = test_path(arena, root, "cópia.bin");
    CHECK(file_write_atomic(arena, from, str8(bytes, size), &error));
    CHECK(file_write_atomic(arena, to, S8("velho"), &error));
    CHECK(file_copy(arena, from, to, &error)); // por cima do que havia
    Str8 read = {0};
    CHECK(file_read_all(arena, to, MB(1), &read, &error));
    CHECK(read.len == size && memcmp(read.data, bytes, size) == 0);
    CHECK(!file_copy(arena, test_path(arena, root, "nada"), to, &error));
    CHECK_STR8(error, S8(FILE_ERROR_NOT_FOUND));
    CHECK(file_read_all(arena, to, MB(1), &read, &error) && read.len == size); // intacto

    // Muitos nomes (mais que um lote da listagem) e nenhum temporário das gravações.
    for (u32 i = 0; i < 40; i++) {
        const char *name = str8_to_cstr(arena, str8_fmt(arena, "n%02u", i));
        CHECK(file_write_atomic(arena, test_path(arena, root, name), S8("x"), &error));
    }
    Str8List names = {0};
    CHECK(file_list_dir(arena, root, &names, &error));
    CHECK_EQ_INT(names.count, 42);
    bool dots = false;
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        dots = dots || str8_equal(node->string, S8(".")) || str8_equal(node->string, S8("..")) ||
               str8_find(node->string, S8(".tmp-"), 0) < node->string.len;
        if (!dots) {
            CHECK(file_delete(arena, test_path(arena, root, str8_to_cstr(arena, node->string)),
                              &error));
        }
    }
    CHECK(!dots);
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}

// O caminho resolvido: absoluto, sem "..", com o nome gravado no disco (no Windows, que acha o
// arquivo com outra caixa, o gravado; no Linux, outra caixa é outro arquivo).
TEST(test_file_real_path)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    CHECK(file_make_dirs(arena, test_path(arena, root, "Pasta Ação"), &error));
    Str8 file = test_path(arena, root, "Pasta Ação/Nota.md");
    CHECK(file_write_atomic(arena, file, S8("x"), &error));
    Str8 real = {0};
    Str8 dots = test_path(arena, root, "Pasta Ação/../Pasta Ação/Nota.md");
    CHECK(file_real_path(arena, dots, &real, &error));
    CHECK(str8_ends_with(real, S8("Ação/Nota.md")) || str8_ends_with(real, S8("Ação\\Nota.md")));
    CHECK(str8_find(real, S8(".."), 0) == real.len);
    Str8 other_case = test_path(arena, root, "pasta ação/nota.md");
#ifdef _WIN32
    CHECK(file_real_path(arena, other_case, &real, &error));
    CHECK(str8_ends_with(real, S8("\\Pasta Ação\\Nota.md")));
#else
    CHECK(!file_real_path(arena, other_case, &real, &error));
    CHECK_STR8(error, S8(FILE_ERROR_NOT_FOUND));
#endif
    CHECK(file_real_path(arena, test_path(arena, root, "Pasta Ação"), &real, &error));
    CHECK(file_delete(arena, file, &error));
    CHECK(file_remove_dir(arena, test_path(arena, root, "Pasta Ação"), &error));
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}

// O nome de cada componente vem da entrada, inclusive quando a pasta anterior é um link.
// Dentro da pasta: só com o separador do sistema logo depois e algo depois dele. No POSIX a barra
// invertida é parte do nome ("dados\fora" é uma pasta irmã de "dados": a confinação do MCP
// restrito a aceitava como dentro); no Windows, ela separa.
TEST(test_file_path_within)
{
    CHECK(file_path_within(S8("/a/dados/x"), S8("/a/dados")));
    CHECK(file_path_within(S8("/a/dados/x/y.json"), S8("/a/dados")));
    CHECK(!file_path_within(S8("/a/dados"), S8("/a/dados")));
    CHECK(!file_path_within(S8("/a/dados/"), S8("/a/dados")));
    CHECK(!file_path_within(S8("/a/dadosx/y"), S8("/a/dados")));
    CHECK(!file_path_within(S8("/a/dad"), S8("/a/dados")));
    CHECK(!file_path_within(S8("/a/dados/x"), (Str8) {}));
    CHECK(file_path_within(S8("/x"), S8("/")));
    CHECK(!file_path_within(S8("/"), S8("/")));
#ifdef _WIN32
    CHECK(file_path_within(S8("C:\\a\\dados\\x"), S8("C:\\a\\dados")));
    CHECK(file_path_within(S8("C:\\a\\dados/x"), S8("C:\\a\\dados")));
    CHECK(file_path_within(S8("C:\\x"), S8("C:\\")));
    CHECK(file_path_within(S8("/a/dados\\fora"), S8("/a/dados")));
#else
    CHECK(!file_path_within(S8("/a/dados\\fora/y.json"), S8("/a/dados")));
    CHECK(!file_path_within(S8("/a/dados\\"), S8("/a/dados")));
#endif
}

TEST(test_file_entry_name)
{
    Arena *arena = arena_create(0);
    Str8 error = {}, name = {};
    Str8 root = test_file_root(arena);
    Str8 folder = test_path(arena, root, "Pasta Ação");
    Str8 file = test_path(arena, root, "Pasta Ação/Foto.png");
    CHECK(file_make_dirs(arena, folder, &error));
    CHECK(file_write_atomic(arena, file, S8("x"), &error));
    CHECK(file_entry_name(arena, folder, &name, &error));
    CHECK_STR8(name, S8("Pasta Ação"));
    CHECK(file_entry_name(arena, test_path(arena, root, "pasta ação"), &name, &error));
    CHECK_STR8(name, S8("Pasta Ação"));
    CHECK(file_entry_name(arena, test_path(arena, root, "Pasta Ação/foto.png"), &name, &error));
    CHECK_STR8(name, S8("Foto.png"));
    CHECK(file_entry_name(arena, file, &name, &error));
    CHECK_STR8(name, S8("Foto.png"));
    CHECK(!file_entry_name(arena, test_path(arena, root, "Pasta Ação/ausente"), &name, &error));
    CHECK_STR8(error, S8(FILE_ERROR_NOT_FOUND));
#ifndef _WIN32
    Str8 link = test_path(arena, root, "atalho");
    CHECK(symlink("Pasta Ação", str8_to_cstr(arena, link)) == 0);
    CHECK(file_entry_name(arena, link, &name, &error));
    CHECK_STR8(name, S8("atalho"));
    CHECK(file_entry_name(arena, test_path(arena, root, "atalho/foto.png"), &name, &error));
    CHECK_STR8(name, S8("Foto.png"));
    CHECK(file_delete(arena, link, &error));
#endif
    CHECK(file_delete(arena, file, &error));
    CHECK(file_remove_dir(arena, folder, &error));
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}

// Acrescentar (o log em arquivo): cria o arquivo, só para o usuário no POSIX, e cada pedaço vai
// para o fim, depois do que já havia; numa pasta que não existe, o erro, sem criar nada.
TEST(test_file_append)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    CHECK(file_make_dirs(arena, root, &error));
    Str8 log = test_path(arena, root, "diário.log");
    CHECK(file_append(arena, log, S8("primeira\n"), &error));
    CHECK(file_append(arena, log, S8(""), &error));
    CHECK(file_append(arena, log, S8("segunda, com ção\n"), &error));
    Str8 read = {0};
    CHECK(file_read_all(arena, log, KB(1), &read, &error));
    CHECK_STR8(read, S8("primeira\nsegunda, com ção\n"));
#ifndef _WIN32
    struct stat st = {0};
    CHECK(stat(str8_to_cstr(arena, log), &st) == 0 && (st.st_mode & 0777u) == 0600u);
#endif
    CHECK(!file_append(arena, test_path(arena, root, "nada/x.log"), S8("x"), &error));
    CHECK(error.len > 0);
    CHECK(!file_append(arena, root, S8("x"), &error)); // uma pasta
    CHECK_STR8(test_list(arena, root), S8("diário.log"));
    CHECK(file_delete(arena, log, &error));
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}

// A vigia (o -wal de um banco, que nasce na primeira gravação): a criação e a gravação do arquivo
// vigiado acordam a espera (uma rajada conta como uma); outro arquivo da pasta, não, nem recomeça
// o prazo (um processo grava nele sem parar enquanto a espera de 200 ms corre); encerrada, a
// espera volta logo, agora e depois; numa pasta que não existe, não há vigia.
TEST(test_file_watch)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    CHECK(file_make_dirs(arena, root, &error));
    Str8 wal = test_path(arena, root, "banco.db-wal");
    Str8 other = test_path(arena, root, "outro.txt");
    FileWatch *watch = file_watch_open(arena, wal, &error);
    ASSERT(watch != nullptr);
    CHECK(file_append(arena, other, S8("x"), &error));
    CHECK(file_watch_wait(watch, 50) == FILE_WATCH_TIMEOUT);
#ifndef _WIN32
    {
        Str8 script = str8_fmt(arena,
                               "i=0; while [ $i -lt 150 ]; do echo x >> '%.*s'; i=$((i+1)); "
                               "sleep 0.01; done",
                               (int) other.len, (const char *) other.data);
        Str8 argv[] = {S8("sh"), S8("-c"), script};
        Process *writer = process_start(arena, &(ProcessOptions) {.argv = argv, .argc = 3}, &error);
        CHECK(writer != nullptr);
        u64 start = process_clock_us();
        CHECK(file_watch_wait(watch, 200) == FILE_WATCH_TIMEOUT);
        CHECK(process_clock_us() - start < 1000000u); // o gravador segue por mais de 1,5 s
        i32 code = -1;
        CHECK(writer != nullptr && process_wait(writer, &code) && code == 0);
        if (writer != nullptr) {
            process_close(writer);
        }
    }
#endif
    for (u32 i = 0; i < 50; i++) {
        CHECK(file_append(arena, wal, S8("pagina"), &error));
    }
    CHECK(file_watch_wait(watch, 5000) == FILE_WATCH_CHANGED);
    // O resto da rajada (o Windows guarda os avisos entre um pedido e o seguinte) e depois o
    // silêncio.
    u32 rest = 0;
    while (rest < 100 && file_watch_wait(watch, 50) == FILE_WATCH_CHANGED) {
        rest++;
    }
    CHECK(rest < 100);
    CHECK(file_append(arena, wal, S8("mais"), &error));
    CHECK(file_watch_wait(watch, 5000) == FILE_WATCH_CHANGED);
    file_watch_cancel(watch);
    CHECK(file_watch_wait(watch, -1) == FILE_WATCH_CLOSED);
    CHECK(file_watch_wait(watch, -1) == FILE_WATCH_CLOSED);
    file_watch_close(watch);
    CHECK(file_watch_open(arena, test_path(arena, root, "nada/banco.db-wal"), &error) == nullptr);
    CHECK(error.len > 0);
    CHECK(file_delete(arena, wal, &error));
    CHECK(file_delete(arena, other, &error));
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}

#ifndef _WIN32
// Um FIFO não trava a leitura: é recusado pelo tipo, antes de qualquer byte (o open não bloqueia).
TEST(test_file_fifo)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    CHECK(file_make_dirs(arena, root, &error));
    Str8 fifo = test_path(arena, root, "fifo");
    CHECK(mkfifo(str8_to_cstr(arena, fifo), 0600) == 0);
    FileInfo info = {0};
    CHECK(file_info(arena, fifo, &info, &error) && info.kind == FILE_KIND_OTHER);
    Str8 read = {0};
    CHECK(!file_read_all(arena, fifo, KB(1), &read, &error));
    CHECK_STR8(error, S8(FILE_ERROR_NOT_REGULAR));
    CHECK(!file_copy(arena, fifo, test_path(arena, root, "x"), &error));
    CHECK(!file_append(arena, fifo, S8("x"), &error)); // sem leitor: ENXIO, sem travar
    CHECK(file_delete(arena, fifo, &error));
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}
#endif

// O resumo de `data` em hexadecimal, de uma vez só.
// ---- Processos (base_process.h) ---------------------------------------------------------------

// Lê toda a saída de `process` (até 4 KB).
static Str8 test_process_output(Arena *arena, Process *process)
{
    u8 *buffer = PUSH_ARRAY(arena, u8, KB(4));
    u64 len = 0;
    for (;;) {
        i64 got = process_read(process, buffer + len, KB(4) - len);
        if (got <= 0 || len + (u64) got >= KB(4)) {
            break;
        }
        len += (u64) got;
    }
    return str8(buffer, len);
}

static bool test_has(Str8 text, const char *needle)
{
    return str8_find(text, str8_cstr(needle), 0) < text.len;
}

// Um filho que devolve a entrada enquanto a lê (o eco): com uma entrada maior que o cano, quem
// escreve tudo antes de ler trava os dois. A entrada vai aos poucos enquanto a saída é lida; e a
// leitura com prazo devolve PROCESS_READ_TIMEOUT sem perder o que vem depois.
TEST(test_process_large_io)
{
    constexpr u64 SIZE = 2000000u;          // maior que os canos e o que o filho guarda
    Arena *arena = arena_create(4u * SIZE); // a entrada e a saída no primeiro bloco
    Str8 error = {0};
    u8 *input = PUSH_ARRAY_NO_ZERO(arena, u8, SIZE);
    for (u64 i = 0; i < SIZE; i++) {
        input[i] = (i % 61u) == 60u ? (u8) '\n' : (u8) ('a' + i % 26u);
    }
#ifdef _WIN32
    Str8 echo[] = {S8("findstr.exe"), S8("/r"), S8("^")};
    Str8 late[] = {S8("cmd.exe"), S8("/c"), S8("ping -n 2 127.0.0.1 >nul & echo tarde")};
#else
    // O `timeout` desfaz o impasse de um conserto que volte atrás: o teste falha em vez de travar.
    Str8 echo[] = {S8("timeout"), S8("20"), S8("cat")};
    Str8 late[] = {S8("sh"), S8("-c"), S8("sleep 0.4; echo tarde")};
#endif
    Process *p = process_start(
        arena, &(ProcessOptions) {.argv = echo, .argc = 3, .input = str8(input, SIZE)}, &error);
    CHECK(p != nullptr);
    if (p != nullptr) {
        u64 total = 0;
        u64 letters = 0;
        u8 buffer[8192];
        for (;;) {
            i64 got = process_read(p, buffer, sizeof(buffer));
            if (got <= 0) {
                break;
            }
            for (i64 i = 0; i < got; i++) {
                letters += buffer[i] >= 'a' && buffer[i] <= 'z';
            }
            total += (u64) got;
        }
        i32 code = -1;
        CHECK(process_wait(p, &code) && code == 0);
        CHECK(total >= SIZE);                     // tudo voltou (o Windows põe \r antes do \n)
        CHECK_EQ_INT(letters, SIZE - SIZE / 61u); // e nada se perdeu
        process_close(p);
    }
    p = process_start(arena, &(ProcessOptions) {.argv = late, .argc = 3}, &error);
    CHECK(p != nullptr);
    if (p != nullptr) {
        u8 buffer[64];
        u64 before = process_clock_us();
        CHECK_EQ_INT(process_read_timeout(p, buffer, sizeof(buffer), 50), PROCESS_READ_TIMEOUT);
        u64 waited = process_clock_us() - before;
        CHECK(waited >= 40000u && waited < 2000000u);
        u64 len = 0;
        for (;;) {
            i64 got = process_read_timeout(p, buffer + len, sizeof(buffer) - len, 5000);
            if (got <= 0) {
                break;
            }
            len += (u64) got;
        }
        CHECK(test_has(str8(buffer, len), "tarde"));
        i32 code = -1;
        CHECK(process_wait(p, &code) && code == 0);
        process_close(p);
    }
    arena_destroy(arena);
}

// A saída padrão e a de erro juntas, a entrada escrita, o código de saída; o executável que não
// existe; a pasta de trabalho; o .cmd pelo cmd.exe (Windows); o lançamento solto; matar.
TEST(test_process)
{
    Arena *arena = arena_create(0);
    Str8 error = {0};
    Str8 root = test_file_root(arena);
    CHECK(file_make_dirs(arena, root, &error));
    i32 code = -1;
#ifdef _WIN32
    Str8 echo[] = {S8("cmd.exe"), S8("/c"), S8("echo oi& exit 3")};
    Process *p = process_start(arena, &(ProcessOptions) {.argv = echo, .argc = 3}, &error);
    CHECK(p != nullptr);
    CHECK(test_has(test_process_output(arena, p), "oi"));
    CHECK(process_wait(p, &code) && code == 3);
    process_close(p);
    // Um .cmd com um argumento com espaço.
    Str8 script = test_path(arena, root, "eco ção.cmd");
    CHECK(file_write_atomic(arena, script, S8("@echo [%~1]\r\n"), &error));
    Str8 run[] = {script, S8("ola mundo")};
    p = process_start(arena, &(ProcessOptions) {.argv = run, .argc = 2}, &error);
    CHECK(p != nullptr);
    CHECK(test_has(test_process_output(arena, p), "[ola mundo]"));
    CHECK(process_wait(p, &code) && code == 0);
    process_close(p);
    // O & e o | chegam como texto (entre aspas o cmd.exe não os interpreta); o % (que ele
    // expandiria mesmo entre aspas) é recusado com o motivo, antes de rodar.
    Str8 quoted = test_path(arena, root, "aspas.cmd");
    CHECK(file_write_atomic(arena, quoted, S8("@echo \"%~1\"\r\n"), &error));
    Str8 meta[] = {quoted, S8("a&b|c")};
    p = process_start(arena, &(ProcessOptions) {.argv = meta, .argc = 2}, &error);
    CHECK(p != nullptr);
    if (p != nullptr) {
        CHECK(test_has(test_process_output(arena, p), "\"a&b|c\""));
        CHECK(process_wait(p, &code) && code == 0);
        process_close(p);
    }
    Str8 percent[] = {quoted, S8("x%PATH%y")};
    p = process_start(arena, &(ProcessOptions) {.argv = percent, .argc = 2}, &error);
    CHECK(p == nullptr);
    CHECK(test_has(error, "não passa pelo cmd.exe"));
    CHECK(file_delete(arena, quoted, &error));
    CHECK(file_delete(arena, script, &error));
    Str8 missing[] = {S8("C:\\nao\\existe.exe")};
#else
    Str8 shell[] = {S8("/bin/sh"), S8("-c"),
                    S8("printf 'oi\\n'; cat; echo erro 1>&2; pwd; exit 3")};
    Process *p = process_start(
        arena, &(ProcessOptions) {.argv = shell, .argc = 3, .input = S8("abc\n"), .cwd = root},
        &error);
    CHECK(p != nullptr);
    if (p != nullptr) {
        Str8 out = test_process_output(arena, p);
        CHECK(str8_starts_with(out, S8("oi\nabc\nerro\n")));
        CHECK(test_has(out, "mentoria-base-"));
        CHECK(process_wait(p, &code) && code == 3);
        process_close(p);
    }
    // O PATH; e matar: o filho morre pelo sinal.
    Str8 sleeper[] = {S8("sh"), S8("-c"), S8("sleep 30")};
    p = process_start(arena, &(ProcessOptions) {.argv = sleeper, .argc = 3}, &error);
    CHECK(p != nullptr);
    if (p != nullptr) {
        CHECK(process_alive(process_pid(p)));
        CHECK(process_kill_tree(process_pid(p)));
        CHECK(process_wait(p, &code) && code == 128 + 15);
        CHECK(!process_alive(process_pid(p)));
        process_close(p);
    }
    // Solto: o neto grava o arquivo sozinho e não fica como filho.
    Str8 flag = test_path(arena, root, "solto.txt");
    Str8 loose[] = {S8("/bin/sh"), S8("-c"), S8("echo ok > solto.txt")};
    CHECK(process_start(arena,
                        &(ProcessOptions) {.argv = loose, .argc = 3, .cwd = root, .detach = true},
                        &error) == nullptr);
    CHECK_EQ_INT(error.len, 0);
    FileInfo info = {0};
    for (u32 i = 0; i < 200 && (!file_info(arena, flag, &info, &error) ||
                                info.kind != FILE_KIND_REGULAR || info.size == 0);
         i++) {
        struct timespec pause = {.tv_nsec = 10000000L}; // 10 ms
        nanosleep(&pause, nullptr);
    }
    CHECK(info.kind == FILE_KIND_REGULAR);
    CHECK(file_delete(arena, flag, &error));
    Str8 relative[] = {S8("sh")};
    CHECK(process_start(arena, &(ProcessOptions) {.argv = relative, .argc = 1, .detach = true},
                        &error) == nullptr);
    CHECK_STR8(error, S8("para lançar solto, o executável precisa do caminho"));
    Str8 missing[] = {S8("/nao/existe/programa")};
#endif
    p = process_start(arena, &(ProcessOptions) {.argv = missing, .argc = 1}, &error);
    CHECK(p == nullptr);
    CHECK(test_has(error, "o executável não existe"));
    CHECK(process_current_pid() > 0);
    CHECK(file_remove_dir(arena, root, &error));
    arena_destroy(arena);
}

static Str8 test_sha256_hex(Arena *arena, Str8 data)
{
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(data, digest);
    return sha256_hex(arena, digest);
}

TEST(test_sha256_nist)
{
    Arena *arena = arena_create(0);
    // Os exemplos de FIPS 180-2 (apêndice B) e o vazio (NIST, "SHA-256 example values").
    CHECK_STR8(test_sha256_hex(arena, S8("abc")),
               S8("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK_STR8(test_sha256_hex(arena, S8("")),
               S8("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    CHECK_STR8(
        test_sha256_hex(arena, S8("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
        S8("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    CHECK_STR8(
        test_sha256_hex(arena, S8("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
                                  "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")),
        S8("cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"));
    // Um milhão de "a", alimentado em pedaços de 1000 bytes.
    u8 *a = PUSH_ARRAY_NO_ZERO(arena, u8, 1000);
    memset(a, 'a', 1000);
    Sha256 sha;
    sha256_begin(&sha);
    for (u32 i = 0; i < 1000; i++) {
        sha256_update(&sha, a, 1000);
    }
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_end(&sha, digest);
    CHECK_STR8(sha256_hex(arena, digest),
               S8("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
    arena_destroy(arena);
}

// Os 64 bytes em hexadecimal minúsculo.
static Str8 test_hex(Arena *arena, const u8 *bytes, u32 count)
{
    static const char digits[] = "0123456789abcdef";
    u8 *text = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) count * 2u);
    for (u32 i = 0; i < count; i++) {
        text[(u64) i * 2u] = (u8) digits[bytes[i] >> 4u];
        text[(u64) i * 2u + 1u] = (u8) digits[bytes[i] & 0xFu];
    }
    return str8(text, (u64) count * 2u);
}

static Str8 test_sha512_hex(Arena *arena, Str8 data)
{
    u8 digest[SHA512_DIGEST_BYTES];
    sha512_digest(data, digest);
    return test_hex(arena, digest, SHA512_DIGEST_BYTES);
}

TEST(test_sha512_nist)
{
    Arena *arena = arena_create(0);
    // Os exemplos de FIPS 180-2 (apêndice C), o vazio e um milhão de "a" (em pedaços de 1000).
    CHECK_STR8(test_sha512_hex(arena, S8("abc")),
               S8("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                  "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));
    CHECK_STR8(test_sha512_hex(arena, S8("")),
               S8("cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
                  "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e"));
    CHECK_STR8(
        test_sha512_hex(arena, S8("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmn"
                                  "hijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")),
        S8("8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
           "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909"));
    u8 *a = PUSH_ARRAY_NO_ZERO(arena, u8, 1000);
    memset(a, 'a', 1000);
    Sha512 sha;
    sha512_begin(&sha);
    for (u32 i = 0; i < 1000; i++) {
        sha512_update(&sha, a, 1000);
    }
    u8 digest[SHA512_DIGEST_BYTES];
    sha512_end(&sha, digest);
    CHECK_STR8(test_hex(arena, digest, SHA512_DIGEST_BYTES),
               S8("e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973eb"
                  "de0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b"));
    // Em volta dos limites do bloco de 128 bytes (o comprimento ocupa os 16 últimos), de uma vez e
    // aos pedaços (os valores, do hashlib do Python).
    u8 data[300];
    for (u32 i = 0; i < sizeof(data); i++) {
        data[i] = (u8) (i * 37u + 11u);
    }
    static const struct {
        u32 size;
        const char *hex;
    } cases[] = {
        {111, "4d1db900250c96436052fbca79c13acbf378aad9c35b87d94c3803264df61fd2"
              "2cbd327c8938d024db372abf4208934ee09367d571d6c670bf74ee07b83e7506"},
        {112, "dfb715ca3478a894302ace39c42d1d6646e1044f2247a6274d8b42d155d2fdbe"
              "7017195e85cfba96bedc51f84c44638978a540039ff09c64cef6c0c5ccc8f7b6"},
        {113, "604b00570a65f49111782330fd36bef680bcc58e13288cbec1b8554e81de17b0"
              "5f53e1293d33673872d0d48a57aba35f539643a3b8210d2bef35531f2b441451"},
        {127, "f93a0e7465b294188e8aa2b1cc2e98bc8d5115d46f51c7a9ec599b9d9f96a80f"
              "ef6a4f226b648c89bd9eac23b3d64264898b568d915c66666c44cd0319e2ef56"},
        {128, "0b4815d35f9d07b1a30de2790e1be2a720234295cd7b4d9e9af51719ff90019f"
              "1fe6d4e402a7dcc4177085023dc460ab743dad9b2c1dda42662bda5d3b2e155b"},
        {129, "1809db04d02717483e04bc4333a14308bd2d0213ba7bf2c63f11eb1b8a0af825"
              "2e67fd104fd466fb95f945539824d8e4183155fa5ced0bee3dad46d9384a0bd5"},
        {240, "4093151dceded504178ee4106aa5e15c02989d297d0916f78a9e3bc43d1a4419"
              "f00b1e007b1c309f45331e427095f0c1253057e52bbd08dbda7fe4e8827f92f4"},
        {300, "ddbe2ce66a8112ce9a18335aca0c7bbf14bbc8102281e28fdc2d7d9b8d99957d"
              "14182c566d3faeac4f40c6cae9b5c87d8e4d4d12dac695a79641b952955f1dee"},
    };
    for (u32 c = 0; c < ARRAY_COUNT(cases); c++) {
        Str8 expected = str8_cstr(cases[c].hex);
        CHECK_STR8(test_sha512_hex(arena, str8(data, cases[c].size)), expected);
        for (u32 piece = 1; piece <= 130; piece += 43) {
            sha512_begin(&sha);
            for (u32 at = 0; at < cases[c].size; at += piece) {
                sha512_update(&sha, data + at, MIN(piece, cases[c].size - at));
            }
            sha512_end(&sha, digest);
            CHECK_STR8(test_hex(arena, digest, SHA512_DIGEST_BYTES), expected);
        }
    }
    arena_destroy(arena);
}

// Os bytes de `hex` (dígitos minúsculos, comprimento par) em `out`.
static void test_unhex(const char *hex, u8 *out)
{
    for (u64 i = 0; hex[2u * i] != 0; i++) {
        u32 v = 0;
        for (u64 k = 0; k < 2; k++) {
            char c = hex[2u * i + k];
            v = v * 16u + (u32) (c <= '9' ? c - '0' : c - 'a' + 10);
        }
        out[i] = (u8) v;
    }
}

TEST(test_ed25519)
{
    // Os vetores da RFC 8032 (seção 7.1, os três primeiros) e um do openssl (chave nova, 1000
    // bytes): a assinatura vale; um bit trocado na mensagem, na assinatura ou na chave, não.
    static const struct {
        const char *key;
        const char *message;
        const char *signature;
    } cases[] = {
        {"d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
         "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
         "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
        {"3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
         "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
         "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"},
        {"fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
         "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac"
         "18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
        {"803a0a518c7bf93dbd2005ae25197b1bd9137174949ce3a9ef18ef06578a2f75", nullptr,
         "c2317af3ac4b83e1b024c840007a2b1a23780dd9a21c9ba712f468f0b22c0494"
         "b555643163543093245edb0645d8d138a39d5780350ed13f6655479c06000405"},
    };
    u8 long_message[1000];
    for (u32 i = 0; i < sizeof(long_message); i++) {
        long_message[i] = (u8) ((i * 37u + 11u) % 256u);
    }
    for (u32 c = 0; c < ARRAY_COUNT(cases); c++) {
        u8 key[32];
        u8 signature[64];
        u8 short_message[8];
        test_unhex(cases[c].key, key);
        test_unhex(cases[c].signature, signature);
        Str8 message = str8(long_message, sizeof(long_message));
        if (cases[c].message != nullptr) {
            test_unhex(cases[c].message, short_message);
            message = str8(short_message, strlen(cases[c].message) / 2u);
        }
        CHECK(ed25519_verify(signature, message, key));
        if (message.len > 0) {
            u8 changed[1000];
            memcpy(changed, message.data, message.len);
            changed[message.len - 1] ^= 1u;
            CHECK(!ed25519_verify(signature, str8(changed, message.len), key));
        }
        CHECK(!ed25519_verify(signature, str8(long_message, 3), key));
        for (u32 bit = 0; bit < 512; bit += 61) {
            signature[bit / 8] ^= (u8) (1u << (bit % 8));
            CHECK(!ed25519_verify(signature, message, key));
            signature[bit / 8] ^= (u8) (1u << (bit % 8));
        }
        key[5] ^= 0x10u;
        CHECK(!ed25519_verify(signature, message, key));
    }
    // S fora de [0, L): o mesmo S somado a L (a assinatura "maleável") é recusado.
    u8 key[32];
    u8 signature[64];
    test_unhex(cases[1].key, key);
    test_unhex(cases[1].signature, signature);
    u8 message = 0x72;
    static const u8 l[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                             0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                             0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};
    u32 carry = 0;
    for (u32 i = 0; i < 32; i++) {
        u32 sum = (u32) signature[32 + i] + l[i] + carry;
        signature[32 + i] = (u8) (sum & 0xFFu);
        carry = sum >> 8u;
    }
    CHECK(!ed25519_verify(signature, str8(&message, 1), key));
    // Uma chave com o y fora de [0, p) (p mesmo) e uma que não é ponto da curva.
    test_unhex(cases[1].signature, signature);
    u8 bad[32];
    memset(bad, 0xFF, sizeof(bad));
    bad[0] = 0xED;
    bad[31] = 0x7F;
    CHECK(!ed25519_verify(signature, str8(&message, 1), bad));
    memset(bad, 0, sizeof(bad));
    bad[0] = 2; // y = 2: (y² − 1)/(d·y² + 1) não tem raiz
    CHECK(!ed25519_verify(signature, str8(&message, 1), bad));
}

TEST(test_sha256_pieces)
{
    Arena *arena = arena_create(0);
    // Em volta dos limites do bloco (55, 56, 63, 64, 65 bytes e dois blocos), aos pedaços de
    // tamanhos variados, o resumo é o mesmo de uma vez só.
    u8 data[200];
    for (u32 i = 0; i < sizeof(data); i++) {
        data[i] = (u8) (i * 37u + 11u);
    }
    static const u32 sizes[] = {0, 1, 55, 56, 57, 63, 64, 65, 119, 120, 128, 200};
    for (u32 s = 0; s < ARRAY_COUNT(sizes); s++) {
        u8 whole[SHA256_DIGEST_BYTES];
        sha256_digest(str8(data, sizes[s]), whole);
        for (u32 piece = 1; piece <= 70; piece += 23) {
            Sha256 sha;
            sha256_begin(&sha);
            for (u32 at = 0; at < sizes[s]; at += piece) {
                sha256_update(&sha, data + at, MIN(piece, sizes[s] - at));
            }
            u8 split[SHA256_DIGEST_BYTES];
            sha256_end(&sha, split);
            CHECK(memcmp(whole, split, SHA256_DIGEST_BYTES) == 0);
        }
    }
    // 55 bytes cabem com o comprimento num bloco só; 56 pedem um segundo (vetores conferidos com o
    // sha256sum do coreutils e o hashlib do Python).
    CHECK_STR8(test_sha256_hex(arena, str8(data, 55)),
               S8("2900465fcb533e05a158fd2b3be0e5e3b03740d83060aa3580e0d98a96bf2384"));
    CHECK_STR8(test_sha256_hex(arena, str8(data, 56)),
               S8("31454ff48ef36af2f08fd511bdc37d9d5855ac23e992e5ff5445cb6b7674a674"));
    arena_destroy(arena);
}

int main(void)
{
    RUN_TEST(test_arena_alignment_and_zeroing);
    RUN_TEST(test_process);
    RUN_TEST(test_process_large_io);
    RUN_TEST(test_arena_blocks_and_pop);
    RUN_TEST(test_arena_asan_poisoning);
    RUN_TEST(test_temp_and_scratch);
    RUN_TEST(test_arena_spare_block);
    RUN_TEST(test_str8_basics);
    RUN_TEST(test_str8_alloc);
    RUN_TEST(test_str8_path_join);
    RUN_TEST(test_str8_parse);
    RUN_TEST(test_utf8_decode);
    RUN_TEST(test_utf8_roundtrip);
    RUN_TEST(test_utf8_repair_and_clip);
    RUN_TEST(test_hash);
    RUN_TEST(test_math);
    RUN_TEST(test_trigonometry);
    RUN_TEST(test_fold_search);
    RUN_TEST(test_compose);
    RUN_TEST(test_log_sink);
    RUN_TEST(test_file_dirs_and_atomic_write);
    RUN_TEST(test_file_copy_and_list);
    RUN_TEST(test_file_real_path);
    RUN_TEST(test_file_path_within);
    RUN_TEST(test_file_entry_name);
    RUN_TEST(test_file_append);
    RUN_TEST(test_file_watch);
#ifndef _WIN32
    RUN_TEST(test_file_fifo);
#endif
    RUN_TEST(test_sha256_nist);
    RUN_TEST(test_sha256_pieces);
    RUN_TEST(test_sha512_nist);
    RUN_TEST(test_ed25519);
    scratch_release_thread();
    return test_finish("base");
}
