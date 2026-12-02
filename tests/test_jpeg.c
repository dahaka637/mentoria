// test_jpeg.c — testes do módulo jpeg: a saída comparada com a do Pillow (libjpeg-turbo) em
// arquivos de referência (baseline e progressivos, cinza e cor, todas as subamostragens,
// dimensões ímpares, reinício, RGB pela Adobe, tabelas de 16 bits), também reduzida a 1/2, 1/4 e
// 1/8; formatos fora do escopo; arquivos forjados, truncados e corrompidos; e uma varredura
// determinística de mutações (rodada sob ASan/UBSan pelo build.sh).
//
// Os arquivos ficam em tests/dados/jpeg/ (gerados por tests/dados/jpeg/gerar.py; ver o README de
// lá): <nome>.jpg e a saída esperada do Pillow, <nome>.png no tamanho cheio e <nome>-<n>.png
// reduzida por n; das duas imagens do tamanho das miniaturas, só o CRC-32 dos pixels (tabela
// abaixo). As referências são lidas em tempo de execução, com o caminho relativo à raiz do
// repositório, de onde o build.sh roda os testes; os arquivos que os testes alteram byte a byte
// vêm embutidos.
//
// Tolerância: zero. A IDCT, a ampliação do croma e a conversão de cor fazem as mesmas contas
// inteiras da libjpeg-turbo, então cada byte tem de ser igual.
//
// Para uma varredura de mutações mais longa (fora do ./build.sh check), passe o número de
// mutações por base: out/test/clang/test_jpeg --mutacoes 200000

#include "base/base.h"
#include "base/base.c"
#include "png/png.c"
#include "jpeg/jpeg.c"

#include "test.h"

#include "fuzz_corpus.inc"
#include "fuzz_jpeg.inc"

#include <stdlib.h>

#define TEST_DIR       "tests/dados/jpeg/"
#define TEST_TOLERANCE 0

static u32 test_mutations_per_base = 1500;

// Bases dos testes de estrutura, de truncamento e de mutações.
static const u8 test_base_420[] = {
#embed "dados/jpeg/base-420.jpg"
};
static const u8 test_prog_420[] = {
#embed "dados/jpeg/prog-420.jpg"
};
static const u8 test_reinicio_420[] = {
#embed "dados/jpeg/reinicio-420.jpg"
};
static const u8 test_prog_reinicio[] = {
#embed "dados/jpeg/prog-reinicio.jpg"
};
static const u8 test_cinza[] = {
#embed "dados/jpeg/cinza.jpg"
};
static const u8 test_mista[] = {
#embed "dados/jpeg/mista.jpg"
};
static const u8 test_prog_script[] = {
#embed "dados/jpeg/prog-script.jpg"
};
static const u8 test_ids_rgb[] = {
#embed "dados/jpeg/ids-rgb.jpg"
};
static const u8 test_dqt16[] = {
#embed "dados/jpeg/dqt16.jpg"
};

typedef struct TestBase {
    const char *name;
    Str8 file;
} TestBase;

static const TestBase test_bases[] = {
    {"base-420", {test_base_420, sizeof(test_base_420)}},
    {"prog-420", {test_prog_420, sizeof(test_prog_420)}},
    {"reinicio-420", {test_reinicio_420, sizeof(test_reinicio_420)}},
    {"prog-reinicio", {test_prog_reinicio, sizeof(test_prog_reinicio)}},
    {"cinza", {test_cinza, sizeof(test_cinza)}},
    {"mista", {test_mista, sizeof(test_mista)}},
    {"prog-script", {test_prog_script, sizeof(test_prog_script)}},
    {"ids-rgb", {test_ids_rgb, sizeof(test_ids_rgb)}},
    {"dqt16", {test_dqt16, sizeof(test_dqt16)}},
};

// A base de nome `name`.
static Str8 test_base(const char *name)
{
    for (u32 i = 0; i < ARRAY_COUNT(test_bases); i++) {
        if (strcmp(test_bases[i].name, name) == 0) {
            return test_bases[i].file;
        }
    }
    UNREACHABLE();
}

// ---- Utilitários -------------------------------------------------------------------------------

static u64 test_random(u64 *state)
{
    *state += 0x9E3779B97F4A7C15ull;
    return hash_u64(*state);
}

#define TEST_BYTES(...) ((Str8) {(const u8[]) {__VA_ARGS__}, sizeof((const u8[]) {__VA_ARGS__})})

static bool test_read_file(Arena *arena, const char *path, Str8 *out)
{
    FILE *file = fopen(path, "rb");
    if (file == nullptr) {
        return false;
    }
    bool ok = fseek(file, 0, SEEK_END) == 0;
    long size = ok ? ftell(file) : -1;
    ok = size >= 0 && fseek(file, 0, SEEK_SET) == 0;
    if (ok) {
        u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, (u64) size + 1);
        ok = fread(data, 1, (size_t) size, file) == (size_t) size;
        *out = str8(data, (u64) size);
    }
    fclose(file);
    return ok;
}

// Um arquivo de tests/dados/jpeg/. Sem ele o teste não tem como rodar: erro fatal.
static Str8 test_jpeg(Arena *arena, const char *name)
{
    Str8 file = {0};
    const char *path = str8_to_cstr(arena, str8_fmt(arena, TEST_DIR "%s.jpg", name));
    if (!test_read_file(arena, path, &file)) {
        base_fatal("não deu para ler %s (rode da raiz do repositório)", path);
    }
    return file;
}

// file[0, at) + insert + file[at + removed, fim), alocado em `arena`.
static Str8 test_splice(Arena *arena, Str8 file, u64 at, u64 removed, Str8 insert)
{
    ASSERT(at + removed <= file.len);
    u64 len = file.len - removed + insert.len;
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, len + 1);
    if (at > 0) {
        memcpy(data, file.data, at);
    }
    if (insert.len > 0) {
        memcpy(data + at, insert.data, insert.len);
    }
    if (file.len > at + removed) {
        memcpy(data + at + insert.len, file.data + at + removed, file.len - at - removed);
    }
    return str8(data, len);
}

// Cópia com o byte `at` trocado por `value`.
static Str8 test_patch(Arena *arena, Str8 file, u64 at, u8 value)
{
    return test_splice(arena, file, at, 1, str8(&value, 1));
}

// Posição do 0xFF do primeiro segmento `marker` antes da primeira varredura (ou do primeiro SOS),
// seguindo os tamanhos a partir do SOI; file.len se não houver.
static u64 test_segment_at(Str8 file, u8 marker)
{
    for (u64 pos = 2; pos + 4 <= file.len && file.data[pos] == 0xFF;) {
        u8 code = file.data[pos + 1];
        if (code == marker) {
            return pos;
        }
        if (code == JPEG_SOS) {
            break;
        }
        pos += 2 + jpeg_read_be16(file.data + pos + 2);
    }
    return file.len;
}

// Uma varredura inteira, do SOS ao fim dos dados dela.
typedef struct TestScanRange {
    u64 begin;
    u64 end;
    const u8 *header; // Ns, componentes, Ss, Se, Ah/Al
} TestScanRange;

// A varredura de índice `index` (0 = a primeira); begin == end == 0 se não houver.
static TestScanRange test_scan_at(Str8 file, u32 index)
{
    u64 pos = 2;
    for (u32 seen = 0;;) {
        u8 marker = jpeg_next_marker(file, &pos);
        if (marker == 0 || marker == JPEG_EOI) {
            return (TestScanRange) {0};
        }
        u64 begin = pos - 2;
        Str8 segment = {0};
        if (jpeg_read_segment(file, &pos, &segment).len > 0) {
            return (TestScanRange) {0};
        }
        if (marker != JPEG_SOS) {
            continue;
        }
        u8 next = 0;
        do { // os dados seguem até um marcador que não seja RSTn
            next = jpeg_next_marker(file, &pos);
        } while (next >= JPEG_RST0 && next <= JPEG_RST7);
        u64 end = next == 0 ? file.len : pos - 2;
        if (seen++ == index) {
            return (TestScanRange) {begin, end, segment.data};
        }
        pos = end;
    }
}

static bool test_bitmap_is_zero(Bitmap bitmap)
{
    return bitmap.pixels == nullptr && bitmap.width == 0 && bitmap.height == 0 &&
           bitmap.stride == 0;
}

// A decodificação falhou com uma mensagem que contém `fragment` e devolveu o bitmap zerado.
static void test_expect_error(Arena *arena, Str8 file, const char *fragment, int line)
{
    JPEG_Decoded decoded = jpeg_decode(arena, file, 0, 0);
    Str8 needle = str8_cstr(fragment);
    bool found = decoded.error.len > 0 && str8_find(decoded.error, needle, 0) < decoded.error.len;
    if (!found) {
        fprintf(stderr, "%s:%d: esperado erro com \"%s\", veio \"%.*s\"\n", __FILE__, line,
                fragment, (int) decoded.error.len, (const char *) decoded.error.data);
    }
    CHECK(found && test_bitmap_is_zero(decoded.bitmap));
}

#define TEST_EXPECT_ERROR(arena, file, fragment) test_expect_error(arena, file, fragment, __LINE__)

static bool test_same_pixels(Bitmap a, Bitmap b)
{
    if (a.width != b.width || a.height != b.height || a.pixels == nullptr || b.pixels == nullptr) {
        return false;
    }
    for (i32 y = 0; y < a.height; y++) {
        if (memcmp(a.pixels + (i64) y * a.stride, b.pixels + (i64) y * b.stride,
                   (u64) a.width * sizeof(Color)) != 0) {
            return false;
        }
    }
    return true;
}

// A decodificação dá exatamente `reference`.
static void test_expect_same(Arena *arena, Str8 file, Bitmap reference, int line)
{
    JPEG_Decoded decoded = jpeg_decode(arena, file, 0, 0);
    bool same = decoded.error.len == 0 && test_same_pixels(decoded.bitmap, reference);
    if (!same) {
        fprintf(stderr, "%s:%d: imagem diferente da original (erro: \"%.*s\")\n", __FILE__, line,
                (int) decoded.error.len, (const char *) decoded.error.data);
    }
    CHECK(same);
}

#define TEST_EXPECT_SAME(arena, file, reference) test_expect_same(arena, file, reference, __LINE__)

// ---- Referências do Pillow ---------------------------------------------------------------------

// Casos com a saída esperada em PNG (tamanho cheio e as reduções em que o lado tem pelo menos
// um pixel por bloco, as que o draft do Pillow faz).
static const char *const test_png_references[] = {
    "base-444",     "base-422",     "base-420",           "base-440",    "mista",
    "croma-maior",  "cinza",        "cinza-2x2",          "prog-420",    "prog-444",
    "prog-cinza",   "reinicio-420", "prog-reinicio",      "rgb",         "ids-rgb",
    "adobe-ycc",    "dqt16",        "sequencial-3-scans", "prog-script", "minusculo-420",
    "estreito-422", "pixel",        "preenchimento",
};

// CRC-32 dos bytes RGB da saída do Pillow (linha a linha), em 1/1, 1/2, 1/4 e 1/8; o gerar.py
// imprime estas linhas.
typedef struct TestCrcReference {
    const char *name;
    u32 crc[4];
} TestCrcReference;

static const TestCrcReference test_crc_references[] = {
    {"mq-320x180", {0x8E107425, 0x777C02F4, 0x4294B994, 0x516A7EB2}},
    {"hq-480x360-prog", {0x3E2F991B, 0x37EE684B, 0x2EC2CB2A, 0xB77F6452}},
};

// Pede exatamente o tamanho da redução por `reduction` (1 = tamanho cheio).
static JPEG_Decoded test_decode_reduced(Arena *arena, Str8 file, u32 reduction)
{
    if (reduction == 1) {
        return jpeg_decode(arena, file, 0, 0);
    }
    JPEG_Decoded full = jpeg_decode(arena, file, 0, 0);
    i32 r = (i32) reduction;
    return jpeg_decode(arena, file, (full.bitmap.width + r - 1) / r,
                       (full.bitmap.height + r - 1) / r);
}

// A maior diferença num canal (256 se as dimensões diferem).
static u32 test_max_difference(Bitmap got, Bitmap expected)
{
    if (got.width != expected.width || got.height != expected.height) {
        return 256;
    }
    u32 worst = 0;
    for (i32 y = 0; y < got.height; y++) {
        for (i32 x = 0; x < got.width; x++) {
            Color a = got.pixels[y * got.stride + x];
            Color b = expected.pixels[y * expected.stride + x];
            for (u32 shift = 0; shift < 32; shift += 8) {
                i32 diff = (i32) ((a >> shift) & 0xFFu) - (i32) ((b >> shift) & 0xFFu);
                worst = MAX(worst, (u32) abs(diff));
            }
        }
    }
    return worst;
}

static u32 test_rgb_crc(Arena *arena, Bitmap bitmap)
{
    u64 len = (u64) bitmap.width * (u64) bitmap.height * 3;
    u8 *rgb = PUSH_ARRAY_NO_ZERO(arena, u8, len);
    u8 *at = rgb;
    for (i32 y = 0; y < bitmap.height; y++) {
        for (i32 x = 0; x < bitmap.width; x++) {
            Color c = bitmap.pixels[y * bitmap.stride + x];
            *at++ = color_r(c);
            *at++ = color_g(c);
            *at++ = color_b(c);
        }
    }
    return png_crc32(rgb, len);
}

TEST(test_reference_png)
{
    Arena *arena = arena_create(0);
    for (u32 i = 0; i < ARRAY_COUNT(test_png_references); i++) {
        TempArena temp = temp_begin(arena);
        const char *name = test_png_references[i];
        Str8 file = test_jpeg(arena, name);
        JPEG_Decoded full = jpeg_decode(arena, file, 0, 0);
        if (full.error.len > 0) {
            fprintf(stderr, "    %s: %.*s\n", name, (int) full.error.len, full.error.data);
        }
        CHECK(full.error.len == 0);
        for (u32 reduction = 1; reduction <= 8 && full.error.len == 0; reduction *= 2) {
            if ((i32) reduction > full.bitmap.width || (i32) reduction > full.bitmap.height) {
                continue;
            }
            JPEG_Decoded got = test_decode_reduced(arena, file, reduction);
            Str8 path = reduction == 1 ? str8_fmt(arena, TEST_DIR "%s.png", name)
                                       : str8_fmt(arena, TEST_DIR "%s-%u.png", name, reduction);
            Str8 png = {0};
            CHECK(test_read_file(arena, str8_to_cstr(arena, path), &png));
            PNG_Decoded expected = png_decode(arena, png);
            CHECK(expected.error.len == 0);
            u32 worst = test_max_difference(got.bitmap, expected.bitmap);
            if (worst > TEST_TOLERANCE) {
                fprintf(stderr, "    %s 1/%u: diferença máxima %u (%dx%d, esperado %dx%d)\n", name,
                        reduction, worst, got.bitmap.width, got.bitmap.height,
                        expected.bitmap.width, expected.bitmap.height);
            }
            CHECK(worst <= TEST_TOLERANCE);
        }
        temp_end(temp);
    }
    arena_destroy(arena);
}

TEST(test_reference_crc)
{
    Arena *arena = arena_create(0);
    for (u32 i = 0; i < ARRAY_COUNT(test_crc_references); i++) {
        TestCrcReference reference = test_crc_references[i];
        Str8 file = test_jpeg(arena, reference.name);
        for (u32 k = 0; k < 4; k++) {
            u32 reduction = 1u << k;
            JPEG_Decoded got = test_decode_reduced(arena, file, reduction);
            CHECK(got.error.len == 0);
            u32 crc = got.error.len == 0 ? test_rgb_crc(arena, got.bitmap) : 0;
            if (crc != reference.crc[k]) {
                fprintf(stderr, "    %s 1/%u: CRC %08X, esperado %08X\n", reference.name, reduction,
                        crc, reference.crc[k]);
            }
            CHECK(crc == reference.crc[k]);
        }
    }
    arena_destroy(arena);
}

// ---- Redução -----------------------------------------------------------------------------------

TEST(test_reduction_choice)
{
    Arena *arena = arena_create(0);
    Str8 file = test_base("base-420"); // 37 × 29
    struct {
        i32 min_w, min_h, want_w, want_h;
    } cases[] = {
        {0, 0, 37, 29},     // sem mínimo: tamanho cheio
        {19, 15, 19, 15},   // 1/2 dá exatamente
        {20, 15, 37, 29},   // nem 1/2 dá 20 de largura
        {19, 16, 37, 29},   // nem 1/2 dá 16 de altura
        {1, 1, 5, 4},       // 1/8 basta
        {5, 0, 5, 4},       // um lado zero não restringe
        {0, 5, 10, 8},      // 1/8 dá 4 de altura; 1/4 dá 8
        {100, 100, 37, 29}, // maior que a imagem: tamanho cheio
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        JPEG_Decoded d = jpeg_decode(arena, file, cases[i].min_w, cases[i].min_h);
        CHECK(d.error.len == 0);
        CHECK_EQ_INT(d.bitmap.width, cases[i].want_w);
        CHECK_EQ_INT(d.bitmap.height, cases[i].want_h);
        CHECK_EQ_INT(d.bitmap.stride, d.bitmap.width);
    }
    // Um pixel reduzido a 1/8 continua com um pixel.
    JPEG_Decoded pixel = jpeg_decode(arena, test_jpeg(arena, "pixel"), 1, 1);
    CHECK(pixel.error.len == 0 && pixel.bitmap.width == 1 && pixel.bitmap.height == 1);
    arena_destroy(arena);
}

// ---- Fora do escopo ----------------------------------------------------------------------------

TEST(test_unsupported)
{
    Arena *arena = arena_create(0);
    TEST_EXPECT_ERROR(arena, test_jpeg(arena, "aritmetico"), "codificação aritmética");
    TEST_EXPECT_ERROR(arena, test_jpeg(arena, "sem-perdas"), "sem perdas");
    TEST_EXPECT_ERROR(arena, test_jpeg(arena, "12-bits"), "amostras de 12 bits");
    TEST_EXPECT_ERROR(arena, test_jpeg(arena, "411"), "fator de amostragem 4x1 não suportado");
    TEST_EXPECT_ERROR(arena, test_jpeg(arena, "cmyk"), "4 componentes não suportados");
    arena_destroy(arena);
}

// ---- Arquivos forjados -------------------------------------------------------------------------

TEST(test_rejects_structure)
{
    Arena *arena = arena_create(0);
    Str8 base = test_base("base-420");
    u64 sof = test_segment_at(base, JPEG_SOF0);
    u64 sos = test_segment_at(base, JPEG_SOS);
    u64 dqt = test_segment_at(base, JPEG_DQT);
    CHECK(sof < base.len && sos < base.len && dqt < base.len);
    u64 sof_len = 2 + jpeg_read_be16(base.data + sof + 2);
    u64 data = sos + 2 + jpeg_read_be16(base.data + sos + 2); // começo dos dados da varredura

    TEST_EXPECT_ERROR(arena, (Str8) {0}, "não é um JPEG");
    TEST_EXPECT_ERROR(arena, TEST_BYTES(0xFF), "não é um JPEG");
    TEST_EXPECT_ERROR(arena, TEST_BYTES(0x89, 'P', 'N', 'G'), "não é um JPEG");
    TEST_EXPECT_ERROR(arena, TEST_BYTES(0xFF, 0xD8), "sem o marcador EOI");
    TEST_EXPECT_ERROR(arena, TEST_BYTES(0xFF, 0xD8, 0xFF, 0xD9), "arquivo sem quadro (SOF)");
    TEST_EXPECT_ERROR(arena, str8_chop(base, 2), "sem o marcador EOI");
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, 2, 0, TEST_BYTES(0xFF, 0xD8)),
                      "SOI repetido");
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, base.len - sos, TEST_BYTES(0xFF, 0xD9)),
                      "arquivo sem varredura (SOS)");
    // Segmento que passa do fim do arquivo.
    TEST_EXPECT_ERROR(arena, str8_prefix(base, dqt + 10), "arquivo truncado");

    // Quadro (SOF0: P, altura, largura, Nf e, por componente, id, HV, Tq).
    TEST_EXPECT_ERROR(
        arena, test_splice(arena, base, sof + sof_len, 0, str8_substr(base, sof, sof + sof_len)),
        "mais de um quadro");
    Str8 no_height = test_patch(arena, test_patch(arena, base, sof + 5, 0), sof + 6, 0);
    TEST_EXPECT_ERROR(arena, no_height, "pelo DNL");
    Str8 no_width = test_patch(arena, test_patch(arena, base, sof + 7, 0), sof + 8, 0);
    TEST_EXPECT_ERROR(arena, no_width, "largura zero");
    Str8 wide = test_patch(arena, test_patch(arena, base, sof + 7, 0x23), sof + 8, 0x28);
    TEST_EXPECT_ERROR(arena, wide, "imagem grande demais (9000 x 29)");
    // 8192 × 2049: cada lado dentro do limite, o total (16 Mi + 8192 pixels) não.
    Str8 huge = test_splice(arena, base, sof + 5, 4, TEST_BYTES(0x08, 0x01, 0x20, 0x00));
    TEST_EXPECT_ERROR(arena, huge, "imagem grande demais (8192 x 2049)");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 4, 12), "amostras de 12 bits");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 9, 2), "2 componentes não suportados");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 3, (u8) (sof_len - 1)),
                      "SOF com tamanho inválido");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 11, 0x32),
                      "fator de amostragem 3x2 não suportado");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 11, 0x02),
                      "fator de amostragem inválido");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 11, 0x25),
                      "fator de amostragem inválido");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 12, 4),
                      "tabela de quantização inválida no SOF");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 12, 3),
                      "tabela de quantização 3 não definida");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 13, base.data[sof + 10]),
                      "componente repetido no SOF");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 1, 0xC3), "sem perdas");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 1, 0xC5), "hierárquico");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 1, 0xCA), "codificação aritmética");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sof + 1, 0xC8),
                      "marcador desconhecido (0xC8)");
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sof, sof_len, (Str8) {0}),
                      "varredura (SOS) antes do quadro (SOF)");

    // Tabelas.
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, dqt + 4, 0x20),
                      "tabela de quantização inválida (DQT)");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, dqt + 4, 0x04),
                      "tabela de quantização inválida (DQT)");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, dqt + 3, 66), "DQT com tamanho inválido");
    // DHT DC 0 com 3 códigos de 1 bit; com 2 (o segundo seria só de uns); com símbolo 16; classe 2.
    Str8 overfull = TEST_BYTES(0xFF, 0xC4, 0x00, 0x16, 0x00, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                               0, 0, 0, 0, 1, 2);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, overfull),
                      "mais códigos do que cabem");
    Str8 all_ones = TEST_BYTES(0xFF, 0xC4, 0x00, 0x15, 0x00, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                               0, 0, 0, 0, 1);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, all_ones),
                      "mais códigos do que cabem");
    Str8 dc_symbol = TEST_BYTES(0xFF, 0xC4, 0x00, 0x14, 0x00, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                0, 0, 0, 16);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, dc_symbol),
                      "DC com símbolo inválido");
    Str8 bad_class =
        TEST_BYTES(0xFF, 0xC4, 0x00, 0x14, 0x20, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, bad_class),
                      "tabela de Huffman inválida (DHT)");
    Str8 short_dht = TEST_BYTES(0xFF, 0xC4, 0x00, 0x0C, 0x00, 1, 0, 0, 0, 0, 0, 0, 0, 0);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, short_dht),
                      "DHT com tamanho inválido");
    Str8 counts_beyond =
        TEST_BYTES(0xFF, 0xC4, 0x00, 0x13, 0x00, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, counts_beyond),
                      "DHT com tamanho inválido");
    Str8 short_dri = TEST_BYTES(0xFF, 0xDD, 0x00, 0x05, 0x00, 0x01, 0x00);
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, short_dri),
                      "DRI com tamanho inválido");

    // Varredura (SOS: Ns e, por componente, id e tabelas; depois Ss, Se e Ah/Al).
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sos + 4, 0), "SOS com tamanho inválido");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sos + 4, 2), "SOS com tamanho inválido");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sos + 5, 9),
                      "componente 9 do SOS não está no quadro");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sos + 7, base.data[sos + 5]),
                      "componente repetido no SOS");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sos + 6, 0x30),
                      "tabela de Huffman não definida");
    TEST_EXPECT_ERROR(arena, test_patch(arena, base, sos + 6, 0x04),
                      "tabela de Huffman inválida no SOS");

    // Dados da varredura.
    Str8 cut = test_splice(arena, base, data + 20, base.len - data - 20, TEST_BYTES(0xFF, 0xD9));
    TEST_EXPECT_ERROR(arena, cut, "dados da imagem truncados");
    u8 ones[128];
    for (u32 i = 0; i < ARRAY_COUNT(ones); i += 2) {
        ones[i] = 0xFF; // 0xFF 0x00: oito bits 1 (nenhum código é só de uns)
        ones[i + 1] = 0x00;
    }
    Str8 bad_code = test_splice(arena, base, data, base.len - 2 - data, str8(ones, sizeof(ones)));
    TEST_EXPECT_ERROR(arena, bad_code, "código de Huffman inválido");

    // Marcadores.
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xF7, 0x00, 0x02)),
                      "marcador desconhecido (0xF7)");
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xDE, 0x00, 0x02)),
                      "hierárquico");
    TEST_EXPECT_ERROR(arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xE1, 0x00, 0x01)),
                      "segmento com tamanho inválido");

    // Reinício: o RST esperado é o seguinte do ciclo, e tem de estar lá.
    Str8 restart = test_base("reinicio-420");
    u64 rst = str8_find(restart, TEST_BYTES(0xFF, 0xD0), 0);
    CHECK(rst < restart.len);
    TEST_EXPECT_ERROR(arena, test_patch(arena, restart, rst + 1, 0xD1), "reinício fora de ordem");
    TEST_EXPECT_ERROR(arena, test_patch(arena, restart, rst + 1, 0xD9),
                      "faltou o marcador de reinício");

    // Progressivo: parâmetros de varredura e o limite de varreduras.
    Str8 prog = test_base("prog-420");
    TestScanRange first = test_scan_at(prog, 0);
    CHECK(first.end > first.begin);
    u64 spectral = first.begin + 4 + 1 + 2 * (u64) prog.data[first.begin + 4];
    TEST_EXPECT_ERROR(arena, test_patch(arena, prog, spectral + 1, 5),
                      "progressiva inválidos (Ss 0, Se 5, Ah 0, Al 1)");
    TEST_EXPECT_ERROR(arena, test_patch(arena, prog, spectral + 2, 0x0E), "progressiva inválidos");
    TEST_EXPECT_ERROR(arena, test_patch(arena, prog, spectral + 2, 0x20), "progressiva inválidos");
    TEST_EXPECT_ERROR(arena, test_patch(arena, prog, spectral, 1), "progressiva inválidos");
    TestScanRange refine = {0};
    for (u32 i = 0; (refine = test_scan_at(prog, i)).end > 0; i++) {
        u32 count = refine.header[0];
        const u8 *p = refine.header + 1 + 2 * (u64) count;
        if (count == 3 && p[0] == 0 && p[2] == 0x10) {
            break; // refinamento do DC dos três componentes
        }
    }
    CHECK(refine.end > refine.begin);
    Str8 scan = str8_substr(prog, refine.begin, refine.end);
    Str8List copies = {0};
    for (u32 i = 0; i < JPEG_MAX_SCANS; i++) {
        str8_list_push(arena, &copies, scan);
    }
    u32 original_scans = 0;
    while (test_scan_at(prog, original_scans).end > 0) {
        original_scans++;
    }
    // Repetir o refinamento do DC é inócuo (cada um ORa o mesmo bit) até o limite.
    Str8 many = str8_list_join(arena, &copies, (Str8) {0});
    u64 fit = (u64) (JPEG_MAX_SCANS - original_scans) * scan.len;
    Str8 at_limit = test_splice(arena, prog, refine.end, 0, str8_prefix(many, fit));
    JPEG_Decoded limit = jpeg_decode(arena, at_limit, 0, 0);
    CHECK(limit.error.len == 0);
    Str8 over_limit = test_splice(arena, prog, refine.end, 0, str8_prefix(many, fit + scan.len));
    TEST_EXPECT_ERROR(arena, over_limit, "varreduras demais");
    arena_destroy(arena);
}

// O que a norma permite (ou a libjpeg tolera) e não muda a imagem.
TEST(test_accepts_variations)
{
    Arena *arena = arena_create(0);
    Str8 base = test_base("base-420");
    JPEG_Decoded original = jpeg_decode(arena, base, 0, 0);
    CHECK(original.error.len == 0);
    Bitmap reference = original.bitmap;
    u64 sos = test_segment_at(base, JPEG_SOS);
    u64 dqt = test_segment_at(base, JPEG_DQT);

    TEST_EXPECT_SAME(arena, test_splice(arena, base, base.len, 0, TEST_BYTES(0, 0x11, 0xFF, 0xD8)),
                     reference); // lixo depois do EOI
    TEST_EXPECT_SAME(arena, test_splice(arena, base, dqt, 0, TEST_BYTES(0x00, 0x11, 0x22)),
                     reference); // lixo entre segmentos
    TEST_EXPECT_SAME(arena, test_splice(arena, base, dqt, 0, TEST_BYTES(0xFF, 0xFF, 0xFF)),
                     reference); // preenchimento antes de um marcador
    TEST_EXPECT_SAME(
        arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xFE, 0x00, 0x05, 'o', 'l', 'a')),
        reference); // COM
    TEST_EXPECT_SAME(arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xEF, 0x00, 0x03, 7)),
                     reference); // APP15
    TEST_EXPECT_SAME(arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xD3)),
                     reference); // RSTn solto fora de uma varredura
    TEST_EXPECT_SAME(arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0x01)),
                     reference); // TEM
    TEST_EXPECT_SAME(arena,
                     test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xDC, 0x00, 0x04, 0x00, 29)),
                     reference); // DNL
    TEST_EXPECT_SAME(
        arena, test_splice(arena, base, sos, 0, TEST_BYTES(0xFF, 0xDD, 0x00, 0x04, 0x00, 0x00)),
        reference); // DRI zero: sem reinício
    arena_destroy(arena);
}

// ---- Truncados ---------------------------------------------------------------------------------

TEST(test_truncated)
{
    Arena *arena = arena_create(0);
    u32 decodes = 0;
    u32 failures = 0;
    for (u32 b = 0; b < ARRAY_COUNT(test_bases); b++) {
        Str8 file = test_bases[b].file;
        // Todo prefixo perde ao menos o EOI final: tem de ser erro, com o bitmap zerado.
        for (u64 len = 0; len < file.len; len++) {
            TempArena temp = temp_begin(arena);
            JPEG_Decoded d = jpeg_decode(arena, str8_prefix(file, len), 0, len % 3 == 0 ? 0 : 3);
            decodes++;
            if (d.error.len == 0 || !test_bitmap_is_zero(d.bitmap)) {
                if (failures++ < 3) {
                    fprintf(stderr, "    %s cortado em %llu bytes não deu erro\n",
                            test_bases[b].name, (unsigned long long) len);
                }
            }
            temp_end(temp);
        }
    }
    CHECK_EQ_INT(failures, 0);
    CHECK(decodes > 5000);
    arena_destroy(arena);
}

// As dimensões pelo quadro, sem decodificar: as mesmas da decodificação; sem o segmento do quadro
// inteiro (o arquivo cortado antes dele ou no meio), false; e uma bomba anunciada (65535 × 65535) é
// lida sem custar memória, para quem chama recusar.
TEST(test_peek_size)
{
    Arena *arena = arena_create(0);
    for (u32 b = 0; b < ARRAY_COUNT(test_bases); b++) {
        Str8 file = test_bases[b].file;
        JPEG_Decoded decoded = jpeg_decode(arena, file, 0, 0);
        i32 width = 0;
        i32 height = 0;
        CHECK(jpeg_peek_size(file, &width, &height));
        CHECK_EQ_INT(width, decoded.bitmap.width);
        CHECK_EQ_INT(height, decoded.bitmap.height);
        u64 sof = MIN(test_segment_at(file, JPEG_SOF0),
                      MIN(test_segment_at(file, JPEG_SOF1), test_segment_at(file, JPEG_SOF2)));
        CHECK(sof < file.len);
        u64 end = sof + 2 + jpeg_read_be16(file.data + sof + 2); // o segmento inteiro do SOF
        for (u64 len = 0; len < end; len++) {
            CHECK(!jpeg_peek_size(str8_prefix(file, len), &width, &height));
        }
        CHECK(jpeg_peek_size(str8_prefix(file, end), &width, &height));
        Str8 bomb = test_splice(arena, file, 0, 0, (Str8) {0});
        memset((u8 *) bomb.data + sof + 5, 0xFF, 4); // altura e largura
        CHECK(jpeg_peek_size(bomb, &width, &height) && width == 65535 && height == 65535);
    }
    i32 width = 0;
    i32 height = 0;
    CHECK(!jpeg_peek_size(S8("\x89PNG\r\n\x1A\n"), &width, &height));
    CHECK(!jpeg_peek_size(S8("\xFF\xD8\xFF\xD9"), &width, &height)); // SOI e EOI, sem quadro
    arena_destroy(arena);
}

// ---- Varredura de mutações ---------------------------------------------------------------------

static volatile u32 test_sink;

// Todo arquivo mutado termina em erro (com o bitmap zerado) ou numa imagem com dimensões
// dentro dos limites. Cada pixel é lido: o ASan acusa um bitmap menor que o anunciado.
static bool test_mutation_outcome_ok(JPEG_Decoded decoded)
{
    if (decoded.error.len > 0) {
        return test_bitmap_is_zero(decoded.bitmap);
    }
    Bitmap b = decoded.bitmap;
    if (b.pixels == nullptr || b.width < 1 || b.height < 1 || b.width > JPEG_MAX_DIMENSION ||
        b.height > JPEG_MAX_DIMENSION || b.stride != b.width) {
        return false;
    }
    u32 mix = 0;
    for (u64 i = 0; i < (u64) b.width * (u64) b.height; i++) {
        mix ^= b.pixels[i];
    }
    test_sink ^= mix;
    return true;
}

// Uma mutação aleatória de `file`, alocada em `arena`.
static Str8 test_mutate(Arena *arena, Str8 file, u64 *rng)
{
    u64 sos = test_segment_at(file, JPEG_SOS);
    u32 count = 1 + (u32) (test_random(rng) % 4);
    Str8 out = test_splice(arena, file, 0, 0, (Str8) {0});
    u8 *data = (u8 *) out.data;
    switch (test_random(rng) % 7) {
    case 0: // bytes trocados em qualquer lugar
        for (u32 k = 0; k < count; k++) {
            data[test_random(rng) % file.len] = (u8) test_random(rng);
        }
        return out;
    case 1: // bytes trocados nos segmentos antes da primeira varredura (tabelas, quadro)
        for (u32 k = 0; k < count; k++) {
            data[2 + test_random(rng) % (sos - 2)] = (u8) test_random(rng);
        }
        return out;
    case 2: // bits invertidos depois do primeiro SOS (dados e varreduras seguintes)
        for (u32 k = 0; k < count; k++) {
            data[sos + test_random(rng) % (file.len - sos)] ^= (u8) (1u << (test_random(rng) % 8));
        }
        return out;
    case 3: { // truncado, com o EOI recolocado (varreduras pela metade)
        u64 len = 2 + test_random(rng) % (file.len - 2);
        return test_splice(arena, str8_prefix(file, len), len, 0, TEST_BYTES(0xFF, 0xD9));
    }
    case 4: { // um byte inserido ou apagado
        u64 at = 2 + test_random(rng) % (file.len - 2);
        u8 value = (u8) test_random(rng);
        bool insert = test_random(rng) % 2 == 0;
        return test_splice(arena, file, at, insert ? 0 : 1, insert ? str8(&value, 1) : (Str8) {0});
    }
    case 5: { // um trecho copiado para outro lugar (segmentos e varreduras repetidos)
        u64 begin = 2 + test_random(rng) % (file.len - 2);
        u64 len = 1 + test_random(rng) % MIN(file.len - begin, (u64) 300);
        u64 at = 2 + test_random(rng) % (file.len - 2);
        return test_splice(arena, file, at, 0, str8_substr(file, begin, begin + len));
    }
    default: { // tamanho de um segmento ou campo de 16 bits alterado
        u64 at = 2 + test_random(rng) % (sos - 2);
        data[at] = (u8) (data[at] + (test_random(rng) % 2 == 0 ? 1 : 0xFF));
        return out;
    }
    }
}

TEST(test_decode_mutations)
{
    Arena *arena = arena_create(0);
    u64 rng = 0x1BADB002ull;
    u32 failures = 0;
    u32 accepted = 0;
    u32 decodes = 0;
    for (u32 b = 0; b < ARRAY_COUNT(test_bases); b++) {
        Str8 file = test_bases[b].file;
        for (u32 iteration = 0; iteration < test_mutations_per_base; iteration++) {
            TempArena temp = temp_begin(arena);
            Str8 input = test_mutate(arena, file, &rng);
            // Reduções também: as IDCTs menores e a ampliação nelas.
            u64 pick = test_random(&rng);
            i32 min_w = pick % 3 == 0 ? 0 : (i32) ((pick >> 8u) % 40);
            i32 min_h = pick % 3 == 0 ? 0 : (i32) ((pick >> 16u) % 30);
            JPEG_Decoded decoded = jpeg_decode(arena, input, min_w, min_h);
            decodes++;
            if (decoded.error.len == 0) {
                accepted++;
            }
            if (!test_mutation_outcome_ok(decoded)) {
                if (failures++ < 3) {
                    fprintf(stderr, "    mutação %u da base %s: resultado inconsistente\n",
                            iteration, test_bases[b].name);
                }
            }
            temp_end(temp);
        }
    }
    CHECK_EQ_INT(failures, 0);
    CHECK_EQ_INT(decodes, ARRAY_COUNT(test_bases) * test_mutations_per_base);
    // Os dois desfechos aparecem: muitos erros, mas também mutações aceitas (bits nos dados).
    CHECK(accepted > 0 && accepted < decodes);
    fprintf(stderr, "    %u decodificações, %u aceitas\n", decodes, accepted);
    arena_destroy(arena);
}

// O corpus mínimo do fuzzer (tests/fuzz/jpeg/, ./build.sh fuzz jpeg) pelo mesmo alvo dele.
static void test_fuzz_jpeg_one(void *user, const u8 *data, u64 size)
{
    fuzz_jpeg_input(user, data, size);
}

TEST(test_fuzz_corpus)
{
    Arena *arena = arena_create(0);
    CHECK(fuzz_corpus_replay(arena, "tests/fuzz/jpeg", test_fuzz_jpeg_one, arena) >= 10);
    arena_destroy(arena);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--mutacoes") == 0 && i + 1 < argc) {
            test_mutations_per_base = (u32) strtoul(argv[++i], nullptr, 10);
        }
    }
    RUN_TEST(test_reference_png);
    RUN_TEST(test_reference_crc);
    RUN_TEST(test_reduction_choice);
    RUN_TEST(test_unsupported);
    RUN_TEST(test_rejects_structure);
    RUN_TEST(test_accepts_variations);
    RUN_TEST(test_truncated);
    RUN_TEST(test_peek_size);
    RUN_TEST(test_decode_mutations);
    RUN_TEST(test_fuzz_corpus);
    scratch_release_thread();
    return test_finish("jpeg");
}
