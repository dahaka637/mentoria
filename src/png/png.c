// png.c — implementação do módulo png (ver png.h).
//
// Organização:
//   - este arquivo: inteiros big-endian, CRC-32, Adler-32, as tabelas do deflate usadas nos
//     dois sentidos e o formato PNG em si (assinatura, chunks, IHDR, filtros por linha);
//   - png_deflate.c: compressor zlib (LZ77 por tabela de hash + Huffman fixo);
//   - png_inflate.c: descompressor zlib completo, escrito para entrada não confiável.

#include "png/png.h"

#include <stdlib.h>

// ---- Inteiros big-endian (a ordem de bytes do PNG e do zlib) -----------------------------

static inline u32 png_read_be32(const u8 *p)
{
    return ((u32) p[0] << 24u) | ((u32) p[1] << 16u) | ((u32) p[2] << 8u) | (u32) p[3];
}

static inline void png_write_be32(u8 *p, u32 value)
{
    p[0] = (u8) (value >> 24u);
    p[1] = (u8) (value >> 16u);
    p[2] = (u8) (value >> 8u);
    p[3] = (u8) value;
}

// ---- CRC-32 (ISO 3309; o mesmo do PNG e do zlib, em forma refletida) ---------------------
//
// A tabela sai inteira em tempo de compilação. O CRC é linear sobre GF(2): a entrada n é o
// XOR das entradas das potências de 2 presentes em n, e a entrada 2^k é o próprio polinômio
// avançado 7 − k passos (os k primeiros passos só deslocam o bit até a posição 0).

#define PNG_CRC_POLY    0xEDB88320u
#define PNG_CRC_STEP(c) (((c) >> 1u) ^ (((c) & 1u) != 0 ? PNG_CRC_POLY : 0u))

static constexpr u32 png_crc_pow2_7 = PNG_CRC_POLY;
static constexpr u32 png_crc_pow2_6 = PNG_CRC_STEP(png_crc_pow2_7);
static constexpr u32 png_crc_pow2_5 = PNG_CRC_STEP(png_crc_pow2_6);
static constexpr u32 png_crc_pow2_4 = PNG_CRC_STEP(png_crc_pow2_5);
static constexpr u32 png_crc_pow2_3 = PNG_CRC_STEP(png_crc_pow2_4);
static constexpr u32 png_crc_pow2_2 = PNG_CRC_STEP(png_crc_pow2_3);
static constexpr u32 png_crc_pow2_1 = PNG_CRC_STEP(png_crc_pow2_2);
static constexpr u32 png_crc_pow2_0 = PNG_CRC_STEP(png_crc_pow2_1);
static_assert(png_crc_pow2_0 == 0x77073096u, "entrada 1 da tabela clássica do CRC-32");

#define PNG_CRC_BIT(n, k) ((((n) >> k##u) & 1u) != 0 ? png_crc_pow2_##k : 0u)
#define PNG_CRC_ENTRY(n)                                                             \
    (PNG_CRC_BIT(n, 0) ^ PNG_CRC_BIT(n, 1) ^ PNG_CRC_BIT(n, 2) ^ PNG_CRC_BIT(n, 3) ^ \
     PNG_CRC_BIT(n, 4) ^ PNG_CRC_BIT(n, 5) ^ PNG_CRC_BIT(n, 6) ^ PNG_CRC_BIT(n, 7))
#define PNG_CRC_ENTRIES4(n) \
    PNG_CRC_ENTRY(n), PNG_CRC_ENTRY((n) + 1u), PNG_CRC_ENTRY((n) + 2u), PNG_CRC_ENTRY((n) + 3u)
#define PNG_CRC_ENTRIES16(n)                                                     \
    PNG_CRC_ENTRIES4(n), PNG_CRC_ENTRIES4((n) + 4u), PNG_CRC_ENTRIES4((n) + 8u), \
        PNG_CRC_ENTRIES4((n) + 12u)
#define PNG_CRC_ENTRIES64(n)                                                          \
    PNG_CRC_ENTRIES16(n), PNG_CRC_ENTRIES16((n) + 16u), PNG_CRC_ENTRIES16((n) + 32u), \
        PNG_CRC_ENTRIES16((n) + 48u)

static constexpr u32 png_crc_table[256] = {
    PNG_CRC_ENTRIES64(0u),
    PNG_CRC_ENTRIES64(64u),
    PNG_CRC_ENTRIES64(128u),
    PNG_CRC_ENTRIES64(192u),
};

static u32 png_crc32(const u8 *data, u64 len);

u32 png_crc32_of(Str8 data) { return png_crc32(data.data, data.len); }

static u32 png_crc32(const u8 *data, u64 len)
{
    u32 crc = 0xFFFFFFFFu;
    for (u64 i = 0; i < len; i++) {
        crc = png_crc_table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8u);
    }
    return crc ^ 0xFFFFFFFFu;
}

// ---- Adler-32 (RFC 1950) -----------------------------------------------------------------

#define PNG_ADLER_MOD 65521u
// Maior bloco que dá para somar antes de reduzir sem estourar 32 bits (o NMAX do zlib).
#define PNG_ADLER_BLOCK 5552u

static u32 png_adler32(const u8 *data, u64 len)
{
    u32 a = 1;
    u32 b = 0;
    u64 done = 0;
    while (done < len) {
        u64 block_end = done + MIN(len - done, (u64) PNG_ADLER_BLOCK);
        for (u64 i = done; i < block_end; i++) {
            a += data[i];
            b += a;
        }
        a %= PNG_ADLER_MOD;
        b %= PNG_ADLER_MOD;
        done = block_end;
    }
    return (b << 16u) | a;
}

// ---- Tabelas do deflate (RFC 1951, 3.2.5 e 3.2.6) ----------------------------------------

#define PNG_DEFLATE_END_OF_BLOCK    256u
#define PNG_DEFLATE_FIRST_LENGTH    257u // símbolo do menor comprimento
#define PNG_DEFLATE_LENGTH_SYMBOLS  29u  // 257..285
#define PNG_DEFLATE_DIST_SYMBOLS    30u
#define PNG_DEFLATE_FIXED_LITLEN    288u // o código fixo cobre 0..287 (286 e 287 nunca são válidos)
#define PNG_DEFLATE_FIXED_DIST      32u  // idem para distâncias (30 e 31 nunca são válidos)
#define PNG_DEFLATE_FIXED_DIST_BITS 5u
#define PNG_DEFLATE_MAX_CODE_BITS   15u

static constexpr u16 png_length_base[PNG_DEFLATE_LENGTH_SYMBOLS] = {
    3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23,  27,
    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
};
static constexpr u8 png_length_extra[PNG_DEFLATE_LENGTH_SYMBOLS] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
};
static constexpr u16 png_dist_base[PNG_DEFLATE_DIST_SYMBOLS] = {
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
};
static constexpr u8 png_dist_extra[PNG_DEFLATE_DIST_SYMBOLS] = {
    0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
    6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
};

// Comprimentos do código fixo de literais/comprimentos (RFC 1951, 3.2.6).
static void png_fixed_litlen_lengths(u8 lengths[static PNG_DEFLATE_FIXED_LITLEN])
{
    for (u32 symbol = 0; symbol < PNG_DEFLATE_FIXED_LITLEN; symbol++) {
        lengths[symbol] = symbol < 144 ? 8 : (symbol < 256 ? 9 : (symbol < 280 ? 7 : 8));
    }
}

// Inverte a ordem dos `count` bits baixos de `code`: o deflate grava os bits de um código de
// Huffman a partir do mais significativo, e todo o resto a partir do menos significativo.
static u32 png_reverse_bits(u32 code, u32 count)
{
    u32 reversed = 0;
    for (u32 i = 0; i < count; i++) {
        reversed = (reversed << 1u) | ((code >> i) & 1u);
    }
    return reversed;
}

#include "png/png_deflate.c"
#include "png/png_inflate.c"

// ---- Formato PNG -------------------------------------------------------------------------

#define PNG_SIGNATURE_SIZE 8u
#define PNG_CHUNK_OVERHEAD 12u // tamanho (4) + tipo (4) + CRC (4)
#define PNG_CHUNK_MAX_SIZE 0x7FFFFFFFu
#define PNG_IHDR_SIZE      13u

static constexpr u8 png_signature[PNG_SIGNATURE_SIZE] = {0x89, 'P',  'N',  'G',
                                                         '\r', '\n', 0x1A, '\n'};

enum : u8 {
    PNG_COLOR_RGB = 2,
    PNG_COLOR_RGBA = 6,
};

typedef enum : u8 {
    PNG_FILTER_NONE,
    PNG_FILTER_SUB,
    PNG_FILTER_UP,
    PNG_FILTER_AVERAGE,
    PNG_FILTER_PAETH,
    PNG_FILTER_COUNT
} PNG_Filter;

// Preditor de Paeth (especificação PNG, 9.4): dos vizinhos a (esquerda), b (acima) e
// c (acima à esquerda), o mais próximo de p = a + b − c, com empates resolvidos na ordem
// a, b, c. As distâncias saem já simplificadas (p − a = b − c etc.) e a escolha sem desvios,
// o que deixa o compilador vetorizar o laço do filtro na codificação.
static inline u8 png_paeth(u8 a, u8 b, u8 c)
{
    i32 pa = abs((i32) b - (i32) c);
    i32 pb = abs((i32) a - (i32) c);
    i32 pc = abs((i32) a + (i32) b - 2 * (i32) c);
    u8 b_or_c = pb <= pc ? b : c;
    return pa <= pb && pa <= pc ? a : b_or_c;
}

// ---- Codificação ---------------------------------------------------------------------------

// Custo de um byte filtrado na heurística de escolha do filtro: |byte lido como i8|.
static inline u32 png_filter_cost(u8 value) { return value < 128u ? value : 256u - value; }

// Filtra `row` (`len` bytes, `bpp` por pixel: 3 no RGB, 4 no RGBA) com `filter`, sendo `prior` a
// linha de cima (zeros na primeira), e escreve o resultado em `out`. Devolve a soma dos custos dos
// bytes filtrados (no máximo 128 · 4 · PNG_MAX_DIMENSION, cabe em u32). Os três buffers são
// distintos; o `restrict` dispensa o teste de sobreposição que impediria o GCC de vetorizar em -O2.
static u32 png_filter_row(PNG_Filter filter, const u8 *restrict row, const u8 *restrict prior,
                          u32 len, u32 bpp, u8 *restrict out)
{
    ASSERT(len >= bpp);
    switch (filter) {
    case PNG_FILTER_NONE:
        memcpy(out, row, len);
        break;
    case PNG_FILTER_SUB:
        memcpy(out, row, bpp);
        for (u32 i = bpp; i < len; i++) {
            out[i] = (u8) (row[i] - row[i - bpp]);
        }
        break;
    case PNG_FILTER_UP:
        for (u32 i = 0; i < len; i++) {
            out[i] = (u8) (row[i] - prior[i]);
        }
        break;
    case PNG_FILTER_AVERAGE:
        for (u32 i = 0; i < bpp; i++) {
            out[i] = (u8) (row[i] - (prior[i] >> 1u));
        }
        for (u32 i = bpp; i < len; i++) {
            out[i] = (u8) (row[i] - (((u32) row[i - bpp] + prior[i]) >> 1u));
        }
        break;
    case PNG_FILTER_PAETH:
        // Sem vizinhos à esquerda, o Paeth prevê o byte de cima.
        for (u32 i = 0; i < bpp; i++) {
            out[i] = (u8) (row[i] - prior[i]);
        }
        for (u32 i = bpp; i < len; i++) {
            out[i] = (u8) (row[i] - png_paeth(row[i - bpp], prior[i], prior[i - bpp]));
        }
        break;
    case PNG_FILTER_COUNT:
        UNREACHABLE();
    }
    u32 cost = 0;
    for (u32 i = 0; i < len; i++) {
        cost += png_filter_cost(out[i]);
    }
    return cost;
}

// Escolhe o filtro da linha pela menor soma de custos (no empate, o de menor número) e
// escreve em `dest` o byte do filtro seguido da linha filtrada. `candidates` tem espaço para
// PNG_FILTER_COUNT linhas de `len` bytes.
static void png_filter_select(const u8 *row, const u8 *prior, u32 len, u32 bpp, u8 *candidates,
                              u8 *dest)
{
    u32 best = PNG_FILTER_NONE;
    u32 best_cost = UINT32_MAX;
    for (u32 filter = 0; filter < PNG_FILTER_COUNT; filter++) {
        u32 cost = png_filter_row((PNG_Filter) filter, row, prior, len, bpp,
                                  candidates + (u64) filter * len);
        if (cost < best_cost) {
            best_cost = cost;
            best = filter;
        }
    }
    dest[0] = (u8) best;
    memcpy(dest + 1, candidates + (u64) best * len, len);
}

static u8 *png_write_chunk(u8 *out, const char type[static 4], const u8 *data, u32 len)
{
    png_write_be32(out, len);
    memcpy(out + 4, type, 4);
    if (len > 0) {
        memcpy(out + 8, data, len);
    }
    png_write_be32(out + 8 + len, png_crc32(out + 4, (u64) len + 4));
    return out + PNG_CHUNK_OVERHEAD + len;
}

// RGB (`alpha` falso) ou RGBA (o byte alto vira o alfa, não pré-multiplicado).
static Str8 png_encode_as(Arena *arena, Bitmap image, bool alpha)
{
    ASSERT(image.pixels != nullptr);
    ASSERT(image.width > 0 && image.height > 0 && image.stride >= image.width);
    ASSERT(image.width <= PNG_MAX_DIMENSION && image.height <= PNG_MAX_DIMENSION);
    ASSERT((u64) image.width * (u64) image.height <= (u64) PNG_MAX_PIXELS);

    TempArena scratch = scratch_begin(&arena, 1);
    const u32 width = (u32) image.width;
    const u32 height = (u32) image.height;
    const u32 bpp = alpha ? 4u : 3u;
    const u32 row_len = width * bpp;
    const u64 raw_len = (u64) height * (1u + row_len);

    // Linhas filtradas, cada uma precedida do byte do filtro: a entrada do zlib.
    // shortcut: a imagem filtrada inteira (~3 bytes por pixel) fica em memória antes da
    // compressão; comprimir em fluxo, com janela deslizante, se capturas perto de
    // PNG_MAX_PIXELS passarem a importar.
    u8 *raw = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, raw_len);
    u8 *row = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, row_len);
    u8 *prior = PUSH_ARRAY(scratch.arena, u8, row_len); // zeros: a linha acima da primeira
    u8 *candidates = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, (u64) PNG_FILTER_COUNT * row_len);
    for (u32 y = 0; y < height; y++) {
        const Color *pixels = image.pixels + (u64) y * (u64) image.stride;
        for (u32 x = 0; x < width; x++) {
            row[bpp * x + 0] = color_r(pixels[x]);
            row[bpp * x + 1] = color_g(pixels[x]);
            row[bpp * x + 2] = color_b(pixels[x]);
            if (alpha) {
                row[bpp * x + 3] = color_a(pixels[x]);
            }
        }
        png_filter_select(row, prior, row_len, bpp, candidates, raw + (u64) y * (1u + row_len));
        u8 *swap = prior;
        prior = row;
        row = swap;
    }

    u64 zlib_capacity = png_zlib_bound(raw_len);
    u8 *zlib = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, zlib_capacity);
    u64 zlib_len = png_zlib_compress(scratch.arena, raw, raw_len, zlib, zlib_capacity);
    ASSERT(zlib_len <= PNG_CHUNK_MAX_SIZE);

    u8 ihdr[PNG_IHDR_SIZE];
    png_write_be32(ihdr, width);
    png_write_be32(ihdr + 4, height);
    ihdr[8] = 8;                                      // bits por canal
    ihdr[9] = alpha ? PNG_COLOR_RGBA : PNG_COLOR_RGB; // tipo de cor
    ihdr[10] = 0;                                     // compressão: deflate
    ihdr[11] = 0;                                     // filtros: os cinco filtros por linha
    ihdr[12] = 0;                                     // sem entrelaçamento

    u64 file_len = PNG_SIGNATURE_SIZE + (PNG_CHUNK_OVERHEAD + PNG_IHDR_SIZE) +
                   (PNG_CHUNK_OVERHEAD + zlib_len) + PNG_CHUNK_OVERHEAD;
    u8 *file = PUSH_ARRAY_NO_ZERO(arena, u8, file_len);
    memcpy(file, png_signature, PNG_SIGNATURE_SIZE);
    u8 *at = file + PNG_SIGNATURE_SIZE;
    at = png_write_chunk(at, "IHDR", ihdr, PNG_IHDR_SIZE);
    at = png_write_chunk(at, "IDAT", zlib, (u32) zlib_len);
    at = png_write_chunk(at, "IEND", nullptr, 0);
    ASSERT(at == file + file_len);

    scratch_end(scratch);
    return str8(file, file_len);
}

Str8 png_encode(Arena *arena, Bitmap image) { return png_encode_as(arena, image, false); }

Str8 png_encode_rgba(Arena *arena, Bitmap image) { return png_encode_as(arena, image, true); }

// ---- Decodificação -------------------------------------------------------------------------

typedef struct PNG_Chunk {
    const u8 *type; // 4 letras ASCII
    const u8 *data;
    u32 len;
} PNG_Chunk;

typedef struct PNG_Header {
    u32 width;
    u32 height;
    u32 channels; // 3 (RGB) ou 4 (RGBA)
} PNG_Header;

static PNG_Decoded png_decode_error(Str8 message) { return (PNG_Decoded) {.error = message}; }

static bool png_chunk_is(PNG_Chunk chunk, const char type[static 4])
{
    return memcmp(chunk.type, type, 4) == 0;
}

// Lê o chunk que começa em `*pos` (há pelo menos um byte ali), verificando limites, tipo e
// CRC, e avança `*pos` para o seguinte. Devolve a mensagem de erro, vazia em caso de sucesso.
static Str8 png_read_chunk(Arena *arena, Str8 file, u64 *pos, PNG_Chunk *chunk)
{
    u64 remaining = file.len - *pos;
    if (remaining < PNG_CHUNK_OVERHEAD) {
        return S8("arquivo truncado");
    }
    const u8 *start = file.data + *pos;
    u32 len = png_read_be32(start);
    if (len > PNG_CHUNK_MAX_SIZE) {
        return S8("tamanho de chunk inválido");
    }
    if (remaining - PNG_CHUNK_OVERHEAD < len) {
        return S8("arquivo truncado");
    }
    const u8 *type = start + 4;
    for (u32 i = 0; i < 4; i++) {
        bool letter = (type[i] >= 'A' && type[i] <= 'Z') || (type[i] >= 'a' && type[i] <= 'z');
        if (!letter) {
            return S8("tipo de chunk inválido");
        }
    }
    if (png_crc32(type, (u64) len + 4) != png_read_be32(type + 4 + len)) {
        return str8_fmt(arena, "CRC incorreto no chunk %.4s", (const char *) type);
    }
    *chunk = (PNG_Chunk) {.type = type, .data = type + 4, .len = len};
    *pos += PNG_CHUNK_OVERHEAD + len;
    return (Str8) {0};
}

static Str8 png_parse_header(Arena *arena, PNG_Chunk chunk, PNG_Header *header)
{
    if (chunk.len != PNG_IHDR_SIZE) {
        return S8("IHDR com tamanho inválido");
    }
    u32 width = png_read_be32(chunk.data);
    u32 height = png_read_be32(chunk.data + 4);
    u8 depth = chunk.data[8];
    u8 color = chunk.data[9];
    u8 compression = chunk.data[10];
    u8 filter = chunk.data[11];
    u8 interlace = chunk.data[12];
    if (width == 0 || height == 0) {
        return str8_fmt(arena, "dimensões inválidas (%u x %u)", width, height);
    }
    if (width > PNG_MAX_DIMENSION || height > PNG_MAX_DIMENSION ||
        (u64) width * height > (u64) PNG_MAX_PIXELS) {
        return str8_fmt(arena, "imagem grande demais (%u x %u)", width, height);
    }
    if (color != PNG_COLOR_RGB && color != PNG_COLOR_RGBA) {
        return str8_fmt(arena, "tipo de cor não suportado (%u)", color);
    }
    if (depth != 8) {
        return str8_fmt(arena, "profundidade de bits não suportada (%u)", depth);
    }
    if (compression != 0) {
        return S8("método de compressão inválido");
    }
    if (filter != 0) {
        return S8("método de filtro inválido");
    }
    if (interlace == 1) {
        return S8("imagem entrelaçada não suportada");
    }
    if (interlace != 0) {
        return S8("método de entrelaçamento inválido");
    }
    *header = (PNG_Header) {width, height, color == PNG_COLOR_RGBA ? 4u : 3u};
    return (Str8) {0};
}

// Desfaz os filtros no lugar. `raw` tem `height` linhas de 1 + row_len bytes, cada uma
// começando pelo tipo do filtro; `zero_row` (row_len zeros) faz o papel da linha acima da
// primeira.
static Str8 png_unfilter(Arena *arena, u8 *raw, u32 height, u32 row_len, u32 bpp,
                         const u8 *zero_row)
{
    const u8 *prior = zero_row;
    for (u32 y = 0; y < height; y++) {
        u8 *line = raw + (u64) y * (1u + row_len);
        u8 *row = line + 1;
        switch (line[0]) {
        case PNG_FILTER_NONE:
            break;
        case PNG_FILTER_SUB:
            for (u32 i = bpp; i < row_len; i++) {
                row[i] = (u8) (row[i] + row[i - bpp]);
            }
            break;
        case PNG_FILTER_UP:
            for (u32 i = 0; i < row_len; i++) {
                row[i] = (u8) (row[i] + prior[i]);
            }
            break;
        case PNG_FILTER_AVERAGE:
            for (u32 i = 0; i < bpp; i++) {
                row[i] = (u8) (row[i] + (prior[i] >> 1u));
            }
            for (u32 i = bpp; i < row_len; i++) {
                row[i] = (u8) (row[i] + (((u32) row[i - bpp] + prior[i]) >> 1u));
            }
            break;
        case PNG_FILTER_PAETH:
            for (u32 i = 0; i < bpp; i++) {
                row[i] = (u8) (row[i] + prior[i]);
            }
            for (u32 i = bpp; i < row_len; i++) {
                row[i] = (u8) (row[i] + png_paeth(row[i - bpp], prior[i], prior[i - bpp]));
            }
            break;
        default:
            return str8_fmt(arena, "tipo de filtro inválido (%u) na linha %u", line[0], y);
        }
        prior = row;
    }
    return (Str8) {0};
}

bool png_peek_size(Str8 file, i32 *width, i32 *height)
{
    // A assinatura e o primeiro chunk, que png_decode exige que seja o IHDR.
    if (file.len < PNG_SIGNATURE_SIZE + 8 + PNG_IHDR_SIZE ||
        memcmp(file.data, png_signature, PNG_SIGNATURE_SIZE) != 0) {
        return false;
    }
    const u8 *ihdr = file.data + PNG_SIGNATURE_SIZE;
    if (png_read_be32(ihdr) != PNG_IHDR_SIZE || memcmp(ihdr + 4, "IHDR", 4) != 0) {
        return false;
    }
    u32 w = png_read_be32(ihdr + 8);
    u32 h = png_read_be32(ihdr + 12);
    if (w == 0 || h == 0 || w > (u32) INT32_MAX || h > (u32) INT32_MAX) {
        return false;
    }
    *width = (i32) w;
    *height = (i32) h;
    return true;
}

PNG_Decoded png_decode(Arena *arena, Str8 file)
{
    if (file.len < PNG_SIGNATURE_SIZE ||
        memcmp(file.data, png_signature, PNG_SIGNATURE_SIZE) != 0) {
        return png_decode_error(S8("assinatura PNG inválida"));
    }

    // Percorre os chunks validando estrutura e ordem; os IDATs são consecutivos, então basta
    // lembrar onde a sequência começa e termina para juntá-los depois.
    enum : u8 {
        IDAT_NOT_SEEN,
        IDAT_RUNNING,
        IDAT_DONE
    } idat_state = IDAT_NOT_SEEN;
    PNG_Header header = {0};
    u64 idat_begin = 0;
    u64 idat_end = 0;
    u64 idat_size = 0;
    u64 pos = PNG_SIGNATURE_SIZE;
    for (bool first = true;; first = false) {
        if (pos == file.len) {
            return png_decode_error(S8("IEND ausente"));
        }
        u64 chunk_pos = pos;
        PNG_Chunk chunk = {0};
        Str8 error = png_read_chunk(arena, file, &pos, &chunk);
        if (error.len > 0) {
            return png_decode_error(error);
        }
        if (first) {
            if (!png_chunk_is(chunk, "IHDR")) {
                return png_decode_error(S8("o primeiro chunk não é IHDR"));
            }
            error = png_parse_header(arena, chunk, &header);
            if (error.len > 0) {
                return png_decode_error(error);
            }
            continue;
        }
        if (png_chunk_is(chunk, "IDAT")) {
            if (idat_state == IDAT_DONE) {
                return png_decode_error(S8("IDATs não consecutivos"));
            }
            if (idat_state == IDAT_NOT_SEEN) {
                idat_begin = chunk_pos;
                idat_state = IDAT_RUNNING;
            }
            idat_end = pos;
            idat_size += chunk.len; // limitado pelo tamanho do arquivo
            continue;
        }
        if (idat_state == IDAT_RUNNING) {
            idat_state = IDAT_DONE;
        }
        if (png_chunk_is(chunk, "IEND")) {
            if (chunk.len != 0) {
                return png_decode_error(S8("IEND com dados"));
            }
            break; // bytes depois do IEND não fazem parte da imagem e ficam ignorados
        }
        if (png_chunk_is(chunk, "IHDR")) {
            return png_decode_error(S8("IHDR repetido"));
        }
        // PLTE é opcional em RGB e RGBA (só uma sugestão de paleta) e fica ignorado; os
        // demais críticos (primeira letra maiúscula) mudariam a interpretação da imagem.
        bool critical = (chunk.type[0] & 0x20u) == 0;
        if (critical && !png_chunk_is(chunk, "PLTE")) {
            return png_decode_error(
                str8_fmt(arena, "chunk crítico desconhecido (%.4s)", (const char *) chunk.type));
        }
    }
    if (idat_state == IDAT_NOT_SEEN) {
        return png_decode_error(S8("IDAT ausente"));
    }

    TempArena scratch = scratch_begin(&arena, 1);
    u8 *compressed = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, idat_size);
    u64 compressed_len = 0;
    for (u64 at = idat_begin; at < idat_end;) {
        u32 len = png_read_be32(file.data + at); // já validado no primeiro passo
        if (len > 0) {
            memcpy(compressed + compressed_len, file.data + at + 8, len);
        }
        compressed_len += len;
        at += PNG_CHUNK_OVERHEAD + len;
    }
    ASSERT(compressed_len == idat_size);

    // Os limites de PNG_MAX_* mantêm estes tamanhos bem abaixo de 2^32.
    const u32 row_len = header.width * header.channels;
    const u64 raw_len = (u64) header.height * (1u + row_len);
    u8 *raw = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, raw_len);
    Str8 error = png_zlib_decompress(compressed, compressed_len, raw, raw_len);
    if (error.len == 0) {
        const u8 *zero_row = PUSH_ARRAY(scratch.arena, u8, row_len);
        error = png_unfilter(arena, raw, header.height, row_len, header.channels, zero_row);
    }
    if (error.len > 0) {
        scratch_end(scratch);
        return png_decode_error(error);
    }

    u64 pixel_count = (u64) header.width * header.height;
    Color *pixels = PUSH_ARRAY_NO_ZERO(arena, Color, pixel_count);
    for (u32 y = 0; y < header.height; y++) {
        const u8 *src = raw + (u64) y * (1u + row_len) + 1;
        Color *dest = pixels + (u64) y * header.width;
        if (header.channels == 4) {
            for (u32 x = 0; x < header.width; x++, src += 4) {
                dest[x] = color_rgba(src[0], src[1], src[2], src[3]);
            }
        } else {
            for (u32 x = 0; x < header.width; x++, src += 3) {
                dest[x] = color_rgba(src[0], src[1], src[2], 0xFF);
            }
        }
    }
    scratch_end(scratch);

    return (PNG_Decoded) {
        .bitmap = {.pixels = pixels,
                   .width = (i32) header.width,
                   .height = (i32) header.height,
                   .stride = (i32) header.width},
    };
}
