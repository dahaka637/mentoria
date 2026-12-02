// png_deflate.c — compressor zlib (RFC 1950) com deflate (RFC 1951): LZ77 guloso por tabela
// de hash com cadeias limitadas, emitido num único bloco de Huffman fixo.
//
// Parte do módulo png, incluída por png.c (de onde vêm o Adler-32 e as tabelas do deflate).
// Feito para capturas de interface: depois dos filtros do PNG, as áreas lisas viram longas
// sequências de zeros que o LZ77 reduz a poucos bits, e o código fixo dispensa contar
// frequências e transmitir árvores. A saída depende só dos bytes de entrada.

#define PNG_DEFLATE_WINDOW    32768u // maior distância de um casamento
#define PNG_DEFLATE_MIN_MATCH 3u
#define PNG_DEFLATE_MAX_MATCH 258u
#define PNG_DEFLATE_HASH_BITS 15u
#define PNG_DEFLATE_HASH_SIZE (1u << PNG_DEFLATE_HASH_BITS)
// Posições examinadas por busca de casamento. Medido em capturas reais: 32 economiza ~0,7% dos
// bytes e custa ~13% mais tempo de compressão.
#define PNG_DEFLATE_MAX_CHAIN 16u
// Dentro de um casamento só as últimas posições entram na tabela: são as mais próximas do que
// vem depois (distância curta custa menos bits), e inserir cada posição de uma longa
// sequência repetida custaria tempo sem ganho.
#define PNG_DEFLATE_TAIL_INSERT 4u

// Cabeçalho zlib: CM = 8 (deflate), CINFO = 7 (janela de 32 KiB), FLEVEL = 1 ("rápido"), sem
// dicionário; FCHECK completa CMF·256 + FLG até um múltiplo de 31.
#define PNG_ZLIB_CMF      0x78u
#define PNG_ZLIB_FLG_BASE (1u << 6u)
#define PNG_ZLIB_FLG \
    (PNG_ZLIB_FLG_BASE | ((31u - (PNG_ZLIB_CMF * 256u + PNG_ZLIB_FLG_BASE) % 31u) % 31u))
static_assert((PNG_ZLIB_CMF * 256u + PNG_ZLIB_FLG) % 31u == 0);

// Maior fluxo zlib possível para `len` bytes de entrada. No código fixo nenhum símbolo gasta
// mais de 9 bits por byte que representa: um literal custa 8 ou 9; um casamento de 3 bytes,
// no máximo 7 + 5 + 13 = 25 ≤ 27; um maior, no máximo 8 + 5 + 5 + 13 = 31 ≤ 36. Somam-se o
// cabeçalho do bloco (3 bits), o fim de bloco (7 bits) e os 2 + 4 bytes do zlib.
static u64 png_zlib_bound(u64 len) { return 2u + (9u * len + 3u + 7u + 7u) / 8u + 4u; }

// ---- Escrita de bits ---------------------------------------------------------------------

typedef struct PNG_BitWriter {
    u8 *data;
    u64 capacity;
    u64 len;
    u64 bits;      // bits pendentes; o próximo a sair é o bit 0
    u32 bit_count; // quantos bits pendentes (menos de 32 entre chamadas)
} PNG_BitWriter;

// Acrescenta os `count` (≤ 32) bits baixos de `value`, que não tem bits acima deles.
static inline void png_bit_writer_put(PNG_BitWriter *writer, u64 value, u32 count)
{
    writer->bits |= value << writer->bit_count;
    writer->bit_count += count;
    if (writer->bit_count >= 32) {
        ASSERT(writer->capacity - writer->len >= 4);
        u8 *out = writer->data + writer->len;
        out[0] = (u8) writer->bits;
        out[1] = (u8) (writer->bits >> 8u);
        out[2] = (u8) (writer->bits >> 16u);
        out[3] = (u8) (writer->bits >> 24u);
        writer->len += 4;
        writer->bits >>= 32u;
        writer->bit_count -= 32;
    }
}

// Completa o último byte com zeros e grava os bits pendentes.
static void png_bit_writer_flush(PNG_BitWriter *writer)
{
    while (writer->bit_count > 0) {
        ASSERT(writer->len < writer->capacity);
        writer->data[writer->len++] = (u8) writer->bits;
        writer->bits >>= 8u;
        writer->bit_count = writer->bit_count > 8 ? writer->bit_count - 8 : 0;
    }
}

// ---- Compressor --------------------------------------------------------------------------

typedef struct PNG_Deflate {
    PNG_BitWriter writer;
    u32 *head; // [PNG_DEFLATE_HASH_SIZE] posição mais recente com cada hash
    u32 *prev; // [PNG_DEFLATE_WINDOW] posição anterior com o mesmo hash, por posição % janela
    u16 litlen_code[PNG_DEFLATE_FIXED_LITLEN]; // código fixo, já na ordem de bits do fluxo
    u8 litlen_bits[PNG_DEFLATE_FIXED_LITLEN];
    u8 dist_code[PNG_DEFLATE_DIST_SYMBOLS]; // idem para distâncias (todas de 5 bits)
    u8 length_symbol[PNG_DEFLATE_MAX_MATCH - PNG_DEFLATE_MIN_MATCH + 1]; // comprimento − 3
    // Distância − 1 → símbolo: d < 256 em [d]; acima disso os intervalos dos símbolos são
    // múltiplos de 128, então [256 + d / 128] basta (a mesma tabela do zlib).
    u8 dist_symbol[512];
} PNG_Deflate;

static void png_deflate_init_tables(PNG_Deflate *deflate)
{
    // Códigos canônicos do código fixo (RFC 1951, 3.2.2).
    u8 lengths[PNG_DEFLATE_FIXED_LITLEN];
    png_fixed_litlen_lengths(lengths);
    u32 length_count[PNG_DEFLATE_MAX_CODE_BITS + 1] = {0};
    for (u32 symbol = 0; symbol < PNG_DEFLATE_FIXED_LITLEN; symbol++) {
        length_count[lengths[symbol]]++;
    }
    u32 next_code[PNG_DEFLATE_MAX_CODE_BITS + 1] = {0};
    u32 code = 0;
    for (u32 bits = 1; bits <= PNG_DEFLATE_MAX_CODE_BITS; bits++) {
        code = (code + length_count[bits - 1]) << 1u;
        next_code[bits] = code;
    }
    for (u32 symbol = 0; symbol < PNG_DEFLATE_FIXED_LITLEN; symbol++) {
        u32 bits = lengths[symbol];
        deflate->litlen_code[symbol] = (u16) png_reverse_bits(next_code[bits]++, bits);
        deflate->litlen_bits[symbol] = (u8) bits;
    }
    for (u32 symbol = 0; symbol < PNG_DEFLATE_DIST_SYMBOLS; symbol++) {
        deflate->dist_code[symbol] = (u8) png_reverse_bits(symbol, PNG_DEFLATE_FIXED_DIST_BITS);
    }

    // Em ordem crescente, para que 258 fique com o símbolo 285 (sem bits extras) em vez de
    // 284 + 31.
    for (u32 symbol = 0; symbol < PNG_DEFLATE_LENGTH_SYMBOLS; symbol++) {
        u32 first = png_length_base[symbol] - PNG_DEFLATE_MIN_MATCH;
        u32 count = 1u << png_length_extra[symbol];
        ASSERT(first + count <= ARRAY_COUNT(deflate->length_symbol));
        for (u32 i = first; i < first + count; i++) {
            deflate->length_symbol[i] = (u8) symbol;
        }
    }
    for (u32 symbol = 0; symbol < PNG_DEFLATE_DIST_SYMBOLS; symbol++) {
        u32 first = png_dist_base[symbol] - 1u;
        u32 count = 1u << png_dist_extra[symbol];
        for (u32 d = first; d < first + count; d++) {
            deflate->dist_symbol[d < 256 ? d : 256 + (d >> 7u)] = (u8) symbol;
        }
    }
}

static inline void png_deflate_emit_literal(PNG_Deflate *deflate, u32 symbol)
{
    png_bit_writer_put(&deflate->writer, deflate->litlen_code[symbol],
                       deflate->litlen_bits[symbol]);
}

static inline u32 png_deflate_dist_symbol(const PNG_Deflate *deflate, u32 distance)
{
    u32 d = distance - 1;
    return deflate->dist_symbol[d < 256 ? d : 256 + (d >> 7u)];
}

// Um casamento inteiro (até 8 + 5 + 5 + 13 = 31 bits) sai numa única escrita.
static inline void png_deflate_emit_match(PNG_Deflate *deflate, u32 length, u32 distance)
{
    u32 length_symbol = deflate->length_symbol[length - PNG_DEFLATE_MIN_MATCH];
    u32 dist_symbol = png_deflate_dist_symbol(deflate, distance);
    u32 litlen = PNG_DEFLATE_FIRST_LENGTH + length_symbol;

    u64 value = deflate->litlen_code[litlen];
    u32 count = deflate->litlen_bits[litlen];
    value |= (u64) (length - png_length_base[length_symbol]) << count;
    count += png_length_extra[length_symbol];
    value |= (u64) deflate->dist_code[dist_symbol] << count;
    count += PNG_DEFLATE_FIXED_DIST_BITS;
    value |= (u64) (distance - png_dist_base[dist_symbol]) << count;
    count += png_dist_extra[dist_symbol];
    png_bit_writer_put(&deflate->writer, value, count);
}

static inline u32 png_deflate_hash(const u8 *p)
{
    u32 key = (u32) p[0] | ((u32) p[1] << 8u) | ((u32) p[2] << 16u);
    return (key * 0x9E3779B1u) >> (32u - PNG_DEFLATE_HASH_BITS);
}

// Registra `pos` (com pelo menos 3 bytes a partir dela) como a ocorrência mais recente do seu
// hash e devolve a ocorrência anterior.
static inline u32 png_deflate_insert(PNG_Deflate *deflate, const u8 *data, u32 pos)
{
    u32 hash = png_deflate_hash(data + pos);
    u32 previous = deflate->head[hash];
    deflate->prev[pos & (PNG_DEFLATE_WINDOW - 1u)] = previous;
    deflate->head[hash] = pos;
    return previous;
}

// Quantos bytes iniciais de `a` e `b` coincidem, até `limit`.
static inline u32 png_common_prefix(const u8 *a, const u8 *b, u32 limit)
{
    u32 n = 0;
    while (limit - n >= 8) {
        u64 x;
        u64 y;
        memcpy(&x, a + n, 8);
        memcpy(&y, b + n, 8);
        if (x != y) {
            break;
        }
        n += 8;
    }
    while (n < limit && a[n] == b[n]) {
        n++;
    }
    return n;
}

typedef struct PNG_Match {
    u32 length; // 0 quando não há casamento de pelo menos 3 bytes
    u32 distance;
} PNG_Match;

// Maior casamento para os bytes em `pos` (há pelo menos 3 até `len`) entre as posições
// anteriores com o mesmo hash, a partir de `candidate`; no empate fica a mais próxima.
static inline PNG_Match png_deflate_longest_match(const PNG_Deflate *deflate, const u8 *data,
                                                  u32 len, u32 pos, u32 candidate)
{
    PNG_Match best = {0, 0};
    const u32 limit = MIN(PNG_DEFLATE_MAX_MATCH, len - pos);
    const u32 oldest = pos > PNG_DEFLATE_WINDOW ? pos - PNG_DEFLATE_WINDOW : 0;
    const u8 *here = data + pos;
    u32 best_length = PNG_DEFLATE_MIN_MATCH - 1;
    for (u32 step = 0; step < PNG_DEFLATE_MAX_CHAIN; step++) {
        if (candidate >= pos || candidate < oldest) {
            break;
        }
        const u8 *there = data + candidate;
        // O byte logo depois do melhor casamento até aqui decide rápido se este pode superá-lo.
        if (there[best_length] == here[best_length]) {
            u32 length = png_common_prefix(there, here, limit);
            if (length > best_length) {
                best_length = length;
                best = (PNG_Match) {length, pos - candidate};
                if (length == limit) {
                    break;
                }
            }
        }
        // A cadeia só anda para trás; um elo que não recua veio de uma posição já
        // sobrescrita na janela circular (ou da tabela ainda vazia).
        u32 next = deflate->prev[candidate & (PNG_DEFLATE_WINDOW - 1u)];
        if (next >= candidate) {
            break;
        }
        candidate = next;
    }
    return best;
}

// Vale emitir o casamento (de pelo menos 3 bytes) em vez dos literais? A partir de 4 bytes
// sempre (no máximo 31 bits contra pelo menos 32). Com 3 bytes depende da distância: os bits
// extras dela podem igualar ou passar os 24 a 27 bits dos literais, então a decisão compara os
// custos exatos.
static inline bool png_deflate_match_pays(const PNG_Deflate *deflate, const u8 *data, u32 pos,
                                          PNG_Match match)
{
    if (match.length > PNG_DEFLATE_MIN_MATCH) {
        return true;
    }
    u32 literal_bits = (u32) deflate->litlen_bits[data[pos]] + deflate->litlen_bits[data[pos + 1]] +
                       deflate->litlen_bits[data[pos + 2]];
    u32 match_bits = deflate->litlen_bits[PNG_DEFLATE_FIRST_LENGTH] + PNG_DEFLATE_FIXED_DIST_BITS +
                     png_dist_extra[png_deflate_dist_symbol(deflate, match.distance)];
    return match_bits < literal_bits;
}

// Comprime `data` como um fluxo zlib completo em `out`, que precisa ter pelo menos
// png_zlib_bound(len) bytes. Usa `scratch` para as tabelas. Devolve o tamanho do fluxo.
static u64 png_zlib_compress(Arena *scratch, const u8 *data, u64 len, u8 *out, u64 capacity)
{
    ASSERT(len <= UINT32_MAX); // posições cabem em u32
    ASSERT(capacity >= png_zlib_bound(len));

    PNG_Deflate *deflate = PUSH_STRUCT(scratch, PNG_Deflate);
    deflate->head = PUSH_ARRAY(scratch, u32, PNG_DEFLATE_HASH_SIZE);
    deflate->prev = PUSH_ARRAY(scratch, u32, PNG_DEFLATE_WINDOW);
    deflate->writer = (PNG_BitWriter) {.data = out, .capacity = capacity};
    png_deflate_init_tables(deflate);

    png_bit_writer_put(&deflate->writer, PNG_ZLIB_CMF, 8);
    png_bit_writer_put(&deflate->writer, PNG_ZLIB_FLG, 8);
    png_bit_writer_put(&deflate->writer, 1u | (1u << 1u), 3); // BFINAL = 1, BTYPE = 01 (fixo)

    const u32 end = (u32) len;
    u32 pos = 0;
    while (pos < end) {
        PNG_Match match = {0, 0};
        if (end - pos >= PNG_DEFLATE_MIN_MATCH) {
            u32 candidate = png_deflate_insert(deflate, data, pos);
            match = png_deflate_longest_match(deflate, data, end, pos, candidate);
        }
        bool use_match = match.length >= PNG_DEFLATE_MIN_MATCH &&
                         png_deflate_match_pays(deflate, data, pos, match);
        if (!use_match) {
            png_deflate_emit_literal(deflate, data[pos]);
            pos++;
            continue;
        }
        png_deflate_emit_match(deflate, match.length, match.distance);
        u32 match_end = pos + match.length;
        u32 insert_begin = MAX(pos + 1, match_end - MIN(match.length, PNG_DEFLATE_TAIL_INSERT));
        u32 insert_end = MIN(match_end, end - (PNG_DEFLATE_MIN_MATCH - 1));
        for (u32 at = insert_begin; at < insert_end; at++) {
            (void) png_deflate_insert(deflate, data, at);
        }
        pos = match_end;
    }
    png_deflate_emit_literal(deflate, PNG_DEFLATE_END_OF_BLOCK);
    png_bit_writer_flush(&deflate->writer);

    u64 deflate_end = deflate->writer.len;
    ASSERT(capacity - deflate_end >= 4);
    png_write_be32(out + deflate_end, png_adler32(data, len));
    return deflate_end + 4;
}
