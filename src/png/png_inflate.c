// png_inflate.c — descompressor zlib (RFC 1950) com inflate completo (RFC 1951): blocos
// armazenados, de Huffman fixo e de Huffman dinâmico.
//
// Parte do módulo png, incluída por png.c (de onde vêm o Adler-32 e as tabelas do deflate).
// A entrada não é confiável: cada leitura de bits é verificada, as árvores de Huffman são
// validadas como na RFC 1951 (e como fazem o zlib e o puff), distâncias antes do início e
// saída maior ou menor que a esperada viram erro. A saída inteira fica em memória, então a
// janela de 32 KiB é a própria saída.

// Códigos de até PNG_INFLATE_FAST_BITS bits saem de uma consulta à tabela; os mais longos
// (raros) são decodificados bit a bit pelo método canônico.
#define PNG_INFLATE_FAST_BITS           9u
#define PNG_INFLATE_FAST_SIZE           (1u << PNG_INFLATE_FAST_BITS)
#define PNG_INFLATE_MAX_LITLEN          286u // HLIT máximo de um bloco dinâmico
#define PNG_INFLATE_MAX_DIST            30u  // HDIST máximo
#define PNG_INFLATE_CODE_LENGTH_SYMBOLS 19u

typedef struct PNG_Huffman {
    // Próximos FAST_BITS bits do fluxo → (comprimento << 12) | símbolo; 0 quando o código é
    // mais longo que FAST_BITS ou não existe.
    u16 fast[PNG_INFLATE_FAST_SIZE];
    u16 counts[PNG_DEFLATE_MAX_CODE_BITS + 1]; // quantos códigos de cada comprimento
    u16 symbols[PNG_DEFLATE_FIXED_LITLEN];     // símbolos em ordem canônica (comprimento, valor)
} PNG_Huffman;

typedef enum : u8 {
    PNG_HUFFMAN_COMPLETE,
    PNG_HUFFMAN_INCOMPLETE, // sobra espaço de código (inclui o caso sem nenhum código)
    PNG_HUFFMAN_OVERSUBSCRIBED,
} PNG_HuffmanShape;

// Monta o decodificador para os `count` comprimentos (0 = símbolo ausente, no máximo 15).
// Num código super-inscrito a tabela fica inutilizável; quem chama decide o que aceitar.
static PNG_HuffmanShape png_huffman_build(PNG_Huffman *huffman, const u8 *lengths, u32 count)
{
    ASSERT(count <= ARRAY_COUNT(huffman->symbols));
    memset(huffman->counts, 0, sizeof(huffman->counts));
    for (u32 symbol = 0; symbol < count; symbol++) {
        ASSERT(lengths[symbol] <= PNG_DEFLATE_MAX_CODE_BITS);
        huffman->counts[lengths[symbol]]++;
    }
    huffman->counts[0] = 0;

    // Desigualdade de Kraft: cada comprimento dobra o espaço de códigos e consome os usados.
    i32 left = 1;
    for (u32 bits = 1; bits <= PNG_DEFLATE_MAX_CODE_BITS; bits++) {
        left = 2 * left - huffman->counts[bits];
        if (left < 0) {
            return PNG_HUFFMAN_OVERSUBSCRIBED;
        }
    }

    u32 offsets[PNG_DEFLATE_MAX_CODE_BITS + 1] = {0};
    for (u32 bits = 1; bits < PNG_DEFLATE_MAX_CODE_BITS; bits++) {
        offsets[bits + 1] = offsets[bits] + huffman->counts[bits];
    }
    for (u32 symbol = 0; symbol < count; symbol++) {
        if (lengths[symbol] != 0) {
            huffman->symbols[offsets[lengths[symbol]]++] = (u16) symbol;
        }
    }

    // Códigos canônicos curtos na tabela rápida, indexada pelos bits na ordem do fluxo (o
    // código invertido) e repetida para cada valor possível dos bits seguintes.
    memset(huffman->fast, 0, sizeof(huffman->fast));
    u32 code = 0;
    u32 index = 0;
    for (u32 bits = 1; bits <= PNG_INFLATE_FAST_BITS; bits++) {
        for (u32 i = 0; i < huffman->counts[bits]; i++) {
            u16 entry = (u16) ((bits << 12u) | huffman->symbols[index++]);
            for (u32 slot = png_reverse_bits(code++, bits); slot < PNG_INFLATE_FAST_SIZE;
                 slot += 1u << bits) {
                huffman->fast[slot] = entry;
            }
        }
        code <<= 1u;
    }
    return left > 0 ? PNG_HUFFMAN_INCOMPLETE : PNG_HUFFMAN_COMPLETE;
}

// Um código incompleto só é aceito quando todos os comprimentos são 0 ou 1, ou seja, com no
// máximo um código (de 1 bit), o caso que a RFC 1951 prevê para distâncias.
static bool png_huffman_acceptable(const PNG_Huffman *huffman, PNG_HuffmanShape shape)
{
    if (shape == PNG_HUFFMAN_COMPLETE) {
        return true;
    }
    if (shape == PNG_HUFFMAN_OVERSUBSCRIBED) {
        return false;
    }
    for (u32 bits = 2; bits <= PNG_DEFLATE_MAX_CODE_BITS; bits++) {
        if (huffman->counts[bits] != 0) {
            return false;
        }
    }
    return true;
}

typedef struct PNG_Inflate {
    const u8 *in;
    u64 in_len;
    u64 in_pos; // próximo byte de `in` ainda não carregado em `bits`
    u64 bits;   // bits carregados e não consumidos; o próximo é o bit 0, acima de bit_count é 0
    u32 bit_count;
    u8 *out;
    u64 out_len;
    u64 out_pos;
    Str8 error; // o primeiro erro encontrado
} PNG_Inflate;

static bool png_inflate_fail(PNG_Inflate *inflate, Str8 message)
{
    if (inflate->error.len == 0) {
        inflate->error = message;
    }
    return false;
}

static bool png_inflate_fail_truncated(PNG_Inflate *inflate)
{
    return png_inflate_fail(inflate, S8("fluxo deflate truncado"));
}

static inline void png_inflate_refill(PNG_Inflate *inflate)
{
    while (inflate->bit_count <= 56 && inflate->in_pos < inflate->in_len) {
        inflate->bits |= (u64) inflate->in[inflate->in_pos++] << inflate->bit_count;
        inflate->bit_count += 8;
    }
}

static inline void png_inflate_consume(PNG_Inflate *inflate, u32 count)
{
    inflate->bits >>= count;
    inflate->bit_count -= count;
}

// Lê `count` (até 16) bits, o primeiro no bit 0 do valor.
static inline bool png_inflate_bits(PNG_Inflate *inflate, u32 count, u32 *value)
{
    if (inflate->bit_count < count) {
        png_inflate_refill(inflate);
        if (inflate->bit_count < count) {
            return png_inflate_fail_truncated(inflate);
        }
    }
    *value = (u32) inflate->bits & ((1u << count) - 1u);
    png_inflate_consume(inflate, count);
    return true;
}

// Decodificação canônica bit a bit (como o puff do zlib), para códigos longos ou inválidos.
// Invariante: `code` nunca fica abaixo de `first`, então a subtração sem sinal é segura.
static bool png_inflate_symbol_slow(PNG_Inflate *inflate, const PNG_Huffman *huffman, u32 *symbol)
{
    u32 code = 0;
    u32 first = 0;
    u32 index = 0;
    for (u32 bits = 1; bits <= PNG_DEFLATE_MAX_CODE_BITS; bits++) {
        if (bits > inflate->bit_count) {
            return png_inflate_fail_truncated(inflate);
        }
        code |= (u32) (inflate->bits >> (bits - 1)) & 1u;
        u32 count = huffman->counts[bits];
        if (code - first < count) {
            *symbol = huffman->symbols[index + (code - first)];
            png_inflate_consume(inflate, bits);
            return true;
        }
        index += count;
        first = (first + count) << 1u;
        code <<= 1u;
    }
    return png_inflate_fail(inflate, S8("código de Huffman inválido"));
}

static inline bool png_inflate_symbol(PNG_Inflate *inflate, const PNG_Huffman *huffman, u32 *symbol)
{
    if (inflate->bit_count < PNG_DEFLATE_MAX_CODE_BITS) {
        png_inflate_refill(inflate);
    }
    // Perto do fim os bits ausentes valem 0: a consulta só vale se o código couber nos reais.
    u32 entry = huffman->fast[inflate->bits & (PNG_INFLATE_FAST_SIZE - 1u)];
    if (entry == 0) {
        return png_inflate_symbol_slow(inflate, huffman, symbol);
    }
    u32 bits = entry >> 12u;
    if (bits > inflate->bit_count) {
        return png_inflate_fail_truncated(inflate);
    }
    *symbol = entry & 0xFFFu;
    png_inflate_consume(inflate, bits);
    return true;
}

// Descarta os bits até a fronteira de byte e devolve à entrada os bytes inteiros já
// carregados, para ler bytes diretamente (bloco armazenado, Adler-32).
static void png_inflate_align_to_byte(PNG_Inflate *inflate)
{
    png_inflate_consume(inflate, inflate->bit_count & 7u);
    inflate->in_pos -= inflate->bit_count / 8;
    inflate->bits = 0;
    inflate->bit_count = 0;
}

static bool png_inflate_stored(PNG_Inflate *inflate)
{
    png_inflate_align_to_byte(inflate);
    if (inflate->in_len - inflate->in_pos < 4) {
        return png_inflate_fail_truncated(inflate);
    }
    const u8 *header = inflate->in + inflate->in_pos;
    u32 len = (u32) header[0] | ((u32) header[1] << 8u);
    u32 nlen = (u32) header[2] | ((u32) header[3] << 8u);
    if ((len ^ 0xFFFFu) != nlen) {
        return png_inflate_fail(inflate, S8("bloco armazenado com LEN e NLEN inconsistentes"));
    }
    inflate->in_pos += 4;
    if (inflate->in_len - inflate->in_pos < len) {
        return png_inflate_fail_truncated(inflate);
    }
    if (inflate->out_len - inflate->out_pos < len) {
        return png_inflate_fail(inflate, S8("dados descomprimidos maiores que o esperado"));
    }
    if (len > 0) {
        memcpy(inflate->out + inflate->out_pos, inflate->in + inflate->in_pos, len);
    }
    inflate->in_pos += len;
    inflate->out_pos += len;
    return true;
}

// Copia `length` bytes que começam `distance` bytes antes de `dest`. Com distância menor que
// o comprimento as regiões se sobrepõem e o trecho se repete com período `distance`; cada
// cópia então dobra o trecho periódico já escrito, sem sobreposição dentro de um memcpy.
static inline void png_inflate_copy_match(u8 *dest, u32 distance, u32 length)
{
    if (distance >= length) {
        memcpy(dest, dest - distance, length);
        return;
    }
    if (distance == 1) {
        memset(dest, dest[-1], length);
        return;
    }
    u32 period = distance;
    while (length > 0) {
        u32 chunk = MIN(length, period);
        memcpy(dest, dest - period, chunk);
        dest += chunk;
        length -= chunk;
        period += chunk;
    }
}

static bool png_inflate_block(PNG_Inflate *inflate, const PNG_Huffman *litlen,
                              const PNG_Huffman *dist)
{
    for (;;) {
        u32 symbol = 0;
        if (!png_inflate_symbol(inflate, litlen, &symbol)) {
            return false;
        }
        if (symbol < PNG_DEFLATE_END_OF_BLOCK) {
            if (inflate->out_pos == inflate->out_len) {
                return png_inflate_fail(inflate, S8("dados descomprimidos maiores que o esperado"));
            }
            inflate->out[inflate->out_pos++] = (u8) symbol;
            continue;
        }
        if (symbol == PNG_DEFLATE_END_OF_BLOCK) {
            return true;
        }
        symbol -= PNG_DEFLATE_FIRST_LENGTH;
        if (symbol >= PNG_DEFLATE_LENGTH_SYMBOLS) {
            return png_inflate_fail(inflate, S8("símbolo de comprimento inválido"));
        }
        u32 extra = 0;
        if (!png_inflate_bits(inflate, png_length_extra[symbol], &extra)) {
            return false;
        }
        u32 length = png_length_base[symbol] + extra;

        u32 dist_symbol = 0;
        if (!png_inflate_symbol(inflate, dist, &dist_symbol)) {
            return false;
        }
        if (dist_symbol >= PNG_DEFLATE_DIST_SYMBOLS) {
            return png_inflate_fail(inflate, S8("código de distância inválido"));
        }
        if (!png_inflate_bits(inflate, png_dist_extra[dist_symbol], &extra)) {
            return false;
        }
        u32 distance = png_dist_base[dist_symbol] + extra;
        if (distance > inflate->out_pos) {
            return png_inflate_fail(inflate, S8("distância antes do início dos dados"));
        }
        if (length > inflate->out_len - inflate->out_pos) {
            return png_inflate_fail(inflate, S8("dados descomprimidos maiores que o esperado"));
        }
        png_inflate_copy_match(inflate->out + inflate->out_pos, distance, length);
        inflate->out_pos += length;
    }
}

static void png_inflate_fixed_tables(PNG_Huffman *litlen, PNG_Huffman *dist)
{
    u8 lengths[PNG_DEFLATE_FIXED_LITLEN];
    png_fixed_litlen_lengths(lengths);
    PNG_HuffmanShape shape = png_huffman_build(litlen, lengths, PNG_DEFLATE_FIXED_LITLEN);
    ASSERT(shape == PNG_HUFFMAN_COMPLETE);
    memset(lengths, PNG_DEFLATE_FIXED_DIST_BITS, PNG_DEFLATE_FIXED_DIST);
    shape = png_huffman_build(dist, lengths, PNG_DEFLATE_FIXED_DIST);
    ASSERT(shape == PNG_HUFFMAN_COMPLETE);
}

// Lê o cabeçalho de um bloco dinâmico (RFC 1951, 3.2.7) e monta as duas árvores.
static bool png_inflate_dynamic_tables(PNG_Inflate *inflate, PNG_Huffman *litlen, PNG_Huffman *dist)
{
    u32 hlit = 0;
    u32 hdist = 0;
    u32 hclen = 0;
    if (!png_inflate_bits(inflate, 5, &hlit) || !png_inflate_bits(inflate, 5, &hdist) ||
        !png_inflate_bits(inflate, 4, &hclen)) {
        return false;
    }
    hlit += 257;
    hdist += 1;
    hclen += 4;
    if (hlit > PNG_INFLATE_MAX_LITLEN || hdist > PNG_INFLATE_MAX_DIST) {
        return png_inflate_fail(inflate, S8("bloco dinâmico com códigos demais"));
    }

    // Comprimentos do código dos comprimentos, numa ordem fixa (os mais prováveis primeiro).
    static constexpr u8 order[PNG_INFLATE_CODE_LENGTH_SYMBOLS] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15,
    };
    u8 code_length_lengths[PNG_INFLATE_CODE_LENGTH_SYMBOLS] = {0};
    for (u32 i = 0; i < hclen; i++) {
        u32 value = 0;
        if (!png_inflate_bits(inflate, 3, &value)) {
            return false;
        }
        code_length_lengths[order[i]] = (u8) value;
    }
    // O código dos comprimentos precisa ser completo (o zlib exige o mesmo).
    PNG_Huffman code_lengths;
    PNG_HuffmanShape shape =
        png_huffman_build(&code_lengths, code_length_lengths, PNG_INFLATE_CODE_LENGTH_SYMBOLS);
    if (shape != PNG_HUFFMAN_COMPLETE) {
        return png_inflate_fail(inflate, S8("árvore de Huffman dos comprimentos inválida"));
    }

    // Os comprimentos das duas árvores formam uma sequência só; repetições podem atravessar
    // a fronteira entre elas, mas não o fim.
    const u32 total = hlit + hdist;
    u8 lengths[PNG_INFLATE_MAX_LITLEN + PNG_INFLATE_MAX_DIST] = {0};
    for (u32 i = 0; i < total;) {
        u32 symbol = 0;
        if (!png_inflate_symbol(inflate, &code_lengths, &symbol)) {
            return false;
        }
        if (symbol < 16) {
            lengths[i++] = (u8) symbol;
            continue;
        }
        u32 extra = 0;
        u32 repeat = 0;
        u8 value = 0;
        if (symbol == 16) {
            if (i == 0) {
                return png_inflate_fail(inflate, S8("repetição sem comprimento anterior"));
            }
            value = lengths[i - 1];
            if (!png_inflate_bits(inflate, 2, &extra)) {
                return false;
            }
            repeat = 3 + extra;
        } else if (symbol == 17) {
            if (!png_inflate_bits(inflate, 3, &extra)) {
                return false;
            }
            repeat = 3 + extra;
        } else {
            if (!png_inflate_bits(inflate, 7, &extra)) {
                return false;
            }
            repeat = 11 + extra;
        }
        if (repeat > total - i) {
            return png_inflate_fail(inflate, S8("repetição além do fim dos comprimentos"));
        }
        memset(lengths + i, value, repeat);
        i += repeat;
    }
    if (lengths[PNG_DEFLATE_END_OF_BLOCK] == 0) {
        return png_inflate_fail(inflate, S8("bloco sem código de fim"));
    }

    shape = png_huffman_build(litlen, lengths, hlit);
    if (!png_huffman_acceptable(litlen, shape)) {
        return png_inflate_fail(inflate, shape == PNG_HUFFMAN_OVERSUBSCRIBED
                                             ? S8("árvore de Huffman super-inscrita")
                                             : S8("árvore de Huffman incompleta"));
    }
    shape = png_huffman_build(dist, lengths + hlit, hdist);
    if (!png_huffman_acceptable(dist, shape)) {
        return png_inflate_fail(inflate, shape == PNG_HUFFMAN_OVERSUBSCRIBED
                                             ? S8("árvore de Huffman super-inscrita")
                                             : S8("árvore de Huffman incompleta"));
    }
    return true;
}

static bool png_inflate_blocks(PNG_Inflate *inflate);

static bool png_inflate_stream(PNG_Inflate *inflate)
{
    if (inflate->in_len < 2) {
        return png_inflate_fail_truncated(inflate);
    }
    u32 cmf = inflate->in[0];
    u32 flg = inflate->in[1];
    if ((cmf & 0x0Fu) != 8) {
        return png_inflate_fail(inflate, S8("método de compressão zlib não suportado"));
    }
    if ((cmf >> 4u) > 7) {
        return png_inflate_fail(inflate, S8("janela zlib inválida"));
    }
    if ((cmf * 256u + flg) % 31u != 0) {
        return png_inflate_fail(inflate, S8("cabeçalho zlib corrompido"));
    }
    if ((flg & 0x20u) != 0) {
        return png_inflate_fail(inflate, S8("dicionário zlib não suportado"));
    }
    inflate->in_pos = 2;
    if (!png_inflate_blocks(inflate)) {
        return false;
    }
    if (inflate->in_len - inflate->in_pos < 4) {
        return png_inflate_fail_truncated(inflate);
    }
    u32 stored_adler = png_read_be32(inflate->in + inflate->in_pos);
    if (inflate->in_len - inflate->in_pos > 4) {
        return png_inflate_fail(inflate, S8("dados extras depois do fluxo zlib"));
    }
    if (inflate->out_pos != inflate->out_len) {
        return png_inflate_fail(inflate, S8("dados descomprimidos menores que o esperado"));
    }
    if (png_adler32(inflate->out, inflate->out_len) != stored_adler) {
        return png_inflate_fail(inflate, S8("Adler-32 incorreto"));
    }
    return true;
}

// Os blocos deflate (RFC 1951) a partir de inflate->in_pos, até o último; termina alinhado ao
// byte seguinte ao fluxo (in_pos).
static bool png_inflate_blocks(PNG_Inflate *inflate)
{
    PNG_Huffman litlen;
    PNG_Huffman dist;
    PNG_Huffman fixed_litlen;
    PNG_Huffman fixed_dist;
    bool fixed_ready = false;
    for (bool final = false; !final;) {
        u32 header = 0;
        if (!png_inflate_bits(inflate, 3, &header)) {
            return false;
        }
        final = (header & 1u) != 0;
        switch (header >> 1u) {
        case 0:
            if (!png_inflate_stored(inflate)) {
                return false;
            }
            break;
        case 1:
            // Montadas uma vez por fluxo: um fluxo hostil pode ter milhões de blocos fixos.
            if (!fixed_ready) {
                png_inflate_fixed_tables(&fixed_litlen, &fixed_dist);
                fixed_ready = true;
            }
            if (!png_inflate_block(inflate, &fixed_litlen, &fixed_dist)) {
                return false;
            }
            break;
        case 2:
            if (!png_inflate_dynamic_tables(inflate, &litlen, &dist) ||
                !png_inflate_block(inflate, &litlen, &dist)) {
                return false;
            }
            break;
        default:
            return png_inflate_fail(inflate, S8("tipo de bloco deflate inválido"));
        }
    }
    png_inflate_align_to_byte(inflate);
    return true;
}

// Descomprime o fluxo zlib `in` em exatamente `out_len` bytes em `out`. Devolve a mensagem de
// erro, vazia em caso de sucesso.
static Str8 png_zlib_decompress(const u8 *in, u64 in_len, u8 *out, u64 out_len)
{
    PNG_Inflate inflate = {.in = in, .in_len = in_len, .out = out, .out_len = out_len};
    if (!png_inflate_stream(&inflate)) {
        ASSERT(inflate.error.len > 0);
        return inflate.error;
    }
    return (Str8) {0};
}

Str8 png_zlib_inflate(Str8 in, u8 *out, u64 out_len)
{
    return png_zlib_decompress(in.data, in.len, out, out_len);
}

Str8 png_deflate_inflate(Str8 in, u8 *out, u64 out_len, u64 *consumed)
{
    ASSERT(consumed != nullptr);
    PNG_Inflate inflate = {.in = in.data, .in_len = in.len, .out = out, .out_len = out_len};
    *consumed = 0;
    if (!png_inflate_blocks(&inflate)) {
        ASSERT(inflate.error.len > 0);
        return inflate.error;
    }
    if (inflate.out_pos != inflate.out_len) {
        return S8("dados descomprimidos menores que o esperado");
    }
    *consumed = inflate.in_pos;
    return (Str8) {0};
}
