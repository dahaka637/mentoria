// jpeg_huffman.c — leitura de bits, tabelas de Huffman e decodificação entrópica dos blocos
// (sequencial e as quatro passadas do progressivo). Incluído por jpeg.c.
//
// Os coeficientes saem em ordem natural (linha a linha), já com o zigue-zague desfeito, e ainda
// quantizados: a IDCT multiplica pela tabela.

// ---- Leitura de bits ---------------------------------------------------------------------------
//
// Os dados de uma varredura são bytes com "byte stuffing": 0xFF 0x00 vale 0xFF; 0xFF seguido de
// outro byte é um marcador (RSTn no meio, ou o próximo segmento no fim), possivelmente depois de
// bytes 0xFF de preenchimento. A leitura nunca passa de um marcador: dali em diante entram zeros,
// contados em `padding`, e consumir um deles quer dizer que os dados acabaram antes da hora (um
// codificador correto completa o último byte com uns, e nunca precisa de bits além dele).

typedef struct JPEG_Bits {
    const u8 *data;
    u64 len;
    u64 pos;     // próximo byte a ler; nunca passa do 0xFF de um marcador
    u64 buffer;  // bits ainda não consumidos, alinhados à esquerda
    u32 count;   // bits válidos em `buffer`
    u32 padding; // quantos zeros inventados (depois do marcador) já entraram no buffer
    bool at_marker;
} JPEG_Bits;

static JPEG_Bits jpeg_bits_start(Str8 file, u64 pos)
{
    return (JPEG_Bits) {.data = file.data, .len = file.len, .pos = pos};
}

static inline u64 jpeg_read_be64(const u8 *p)
{
    u64 value = 0;
    for (u32 i = 0; i < 8; i++) {
        value = (value << 8u) | p[i];
    }
    return value;
}

// Algum dos 8 bytes de `word` é 0xFF (o teste clássico de byte zero, sobre o complemento).
static inline bool jpeg_has_ff(u64 word)
{
    u64 inverted = ~word;
    return ((inverted - 0x0101010101010101ull) & ~inverted & 0x8080808080808080ull) != 0;
}

// Completa o buffer até pelo menos 56 bits.
static void jpeg_bits_fill(JPEG_Bits *bits)
{
    // Caminho rápido: os 8 próximos bytes existem e nenhum é 0xFF. Entram de uma vez os bytes
    // inteiros que cabem; os bits do byte seguinte que sobram abaixo de `count` são os mesmos que
    // a próxima leitura vai pôr ali, então o OR não os estraga.
    if (!bits->at_marker && bits->len - bits->pos >= 8) {
        u64 word = jpeg_read_be64(bits->data + bits->pos);
        if (!jpeg_has_ff(word)) {
            u32 bytes = (63u - bits->count) >> 3u;
            bits->buffer |= word >> bits->count;
            bits->pos += bytes;
            bits->count += 8 * bytes;
            return;
        }
    }
    while (bits->count <= 56) {
        u32 byte = 0;
        if (!bits->at_marker) {
            if (bits->pos < bits->len && bits->data[bits->pos] != 0xFF) {
                byte = bits->data[bits->pos++];
            } else if (bits->pos + 1 < bits->len && bits->data[bits->pos + 1] == 0x00) {
                byte = 0xFF;
                bits->pos += 2;
            } else {
                bits->at_marker = true; // marcador, preenchimento ou fim do arquivo
            }
        }
        if (bits->at_marker) {
            bits->padding += 8;
        }
        bits->buffer |= (u64) byte << (56u - bits->count);
        bits->count += 8;
    }
}

// Os dados acabaram antes da hora (algum zero inventado foi consumido).
static inline bool jpeg_bits_overrun(const JPEG_Bits *bits) { return bits->padding > bits->count; }

// Os 16 próximos bits, sem consumir.
static inline u32 jpeg_bits_peek16(JPEG_Bits *bits)
{
    if (bits->count < 16) {
        jpeg_bits_fill(bits);
    }
    return (u32) (bits->buffer >> 48u);
}

static inline void jpeg_bits_skip(JPEG_Bits *bits, u32 count)
{
    ASSERT(count <= bits->count && count < 64);
    bits->buffer <<= count;
    bits->count -= count;
}

// Os `count` (0 a 16) próximos bits, como inteiro sem sinal.
static inline u32 jpeg_bits_get(JPEG_Bits *bits, u32 count)
{
    if (count == 0) {
        return 0;
    }
    if (bits->count < count) {
        jpeg_bits_fill(bits);
    }
    u32 value = (u32) (bits->buffer >> (64u - count));
    jpeg_bits_skip(bits, count);
    return value;
}

// Lê `size` (0 a 15) bits e os estende para o valor com sinal (F.2.2.1 da norma): os valores
// com o bit alto zerado são os negativos.
static inline i32 jpeg_bits_signed(JPEG_Bits *bits, u32 size)
{
    if (size == 0) {
        return 0;
    }
    i32 value = (i32) jpeg_bits_get(bits, size);
    return value < (i32) (1u << (size - 1u)) ? value - (i32) (1u << size) + 1 : value;
}

// ---- Tabelas de Huffman ----------------------------------------------------------------------
//
// Códigos canônicos de até 16 bits. Os de até JPEG_FAST_BITS bits saem de uma consulta só; os
// mais longos, comparando os 16 próximos bits com o limite de cada comprimento.

#define JPEG_FAST_BITS 9u

typedef struct JPEG_Huffman {
    u16 fast[1u << JPEG_FAST_BITS]; // (comprimento << 8) | símbolo; 0 = código mais longo
    u32 limit[17];  // [n]: limite exclusivo dos códigos de n bits, alinhado à esquerda em 16 bits
    i32 offset[17]; // [n]: índice do símbolo = código de n bits + offset[n]
    u8 symbols[256];
    bool defined;
} JPEG_Huffman;

// Monta a tabela a partir das contagens por comprimento (`counts[n]`, n = 1..16) e dos símbolos.
// Recusa o que a libjpeg recusa: mais códigos do que cabem num comprimento, inclusive o código
// só de uns, que a norma proíbe.
static bool jpeg_huffman_build(JPEG_Huffman *table, const u8 counts[static 17], const u8 *symbols,
                               u32 symbol_count)
{
    ASSERT(symbol_count <= 256);
    *table = (JPEG_Huffman) {.defined = true};
    memcpy(table->symbols, symbols, symbol_count);
    u32 code = 0;
    u32 index = 0;
    for (u32 length = 1; length <= 16; length++) {
        if (code + counts[length] >= (1u << length)) {
            return false;
        }
        table->offset[length] = (i32) index - (i32) code;
        for (u32 i = 0; i < counts[length]; i++, code++, index++) {
            if (length <= JPEG_FAST_BITS) {
                // Todas as continuações de 9 bits deste código levam a ele.
                u32 shift = JPEG_FAST_BITS - length;
                for (u32 fill = 0; fill < (1u << shift); fill++) {
                    table->fast[(code << shift) | fill] = (u16) ((length << 8u) | symbols[index]);
                }
            }
        }
        table->limit[length] = code << (16u - length);
        code <<= 1u;
    }
    ASSERT(index == symbol_count);
    return true;
}

// O próximo símbolo, ou -1 se os bits não formam código nenhum da tabela. Sempre em linha: é
// chamada a cada coeficiente, e fora de linha (o Clang a deixa assim em -O2) o buffer de bits sai
// dos registradores a cada chamada (8 % mais lento no todo).
[[gnu::always_inline]] static inline i32 jpeg_huffman_decode(JPEG_Bits *bits,
                                                             const JPEG_Huffman *table)
{
    u32 peek = jpeg_bits_peek16(bits);
    u32 entry = table->fast[peek >> (16u - JPEG_FAST_BITS)];
    if (entry != 0) {
        jpeg_bits_skip(bits, entry >> 8u);
        return (i32) (entry & 0xFFu);
    }
    for (u32 length = JPEG_FAST_BITS + 1; length <= 16; length++) {
        if (peek < table->limit[length]) {
            jpeg_bits_skip(bits, length);
            return table->symbols[(i32) (peek >> (16u - length)) + table->offset[length]];
        }
    }
    return -1;
}

// ---- Blocos ------------------------------------------------------------------------------------

// Zigue-zague → ordem natural.
static constexpr u8 jpeg_natural_order[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

// Os coeficientes são i16, como na libjpeg; dados corrompidos podem passar disso, e a conta
// volta ao intervalo pelos 16 bits baixos (o mesmo valor que a libjpeg guarda num JCOEF), lidos
// em complemento de dois sem conversão dependente da implementação.
static inline i16 jpeg_i16_from_bits(u32 bits)
{
    return (i16) ((i32) (bits & 0x7FFFu) - (i32) (bits & 0x8000u));
}

static inline i16 jpeg_wrap_i16(i32 value) { return jpeg_i16_from_bits((u32) value); }

#define JPEG_ERROR_HUFFMAN S8("código de Huffman inválido")
#define JPEG_ERROR_INDEX   S8("coeficiente além do fim do bloco")

// Diferença do DC (F.2.2.1): o símbolo é o tamanho, e os bits seguintes, o valor.
static inline Str8 jpeg_decode_dc_diff(JPEG_Bits *bits, const JPEG_Huffman *table, i32 *diff)
{
    i32 size = jpeg_huffman_decode(bits, table);
    if (size < 0) {
        return JPEG_ERROR_HUFFMAN;
    }
    *diff = jpeg_bits_signed(bits, (u32) size); // a DHT garante símbolo DC <= 15
    return (Str8) {0};
}

// Bloco sequencial inteiro (F.2.2).
static Str8 jpeg_decode_block_sequential(JPEG_Bits *bits, i16 block[static 64],
                                         const JPEG_Huffman *dc, const JPEG_Huffman *ac,
                                         i32 *dc_pred)
{
    memset(block, 0, 64 * sizeof(block[0]));
    i32 diff = 0;
    Str8 error = jpeg_decode_dc_diff(bits, dc, &diff);
    if (error.len > 0) {
        return error;
    }
    *dc_pred = jpeg_wrap_i16(*dc_pred + diff);
    block[0] = (i16) *dc_pred; // já reduzido a 16 bits
    for (u32 k = 1; k < 64;) {
        i32 symbol = jpeg_huffman_decode(bits, ac);
        if (symbol < 0) {
            return JPEG_ERROR_HUFFMAN;
        }
        u32 run = (u32) symbol >> 4u;
        u32 size = (u32) symbol & 15u;
        if (size == 0) {
            if (run != 15) {
                break; // EOB
            }
            k += 16; // ZRL: 16 zeros
            continue;
        }
        k += run;
        if (k > 63) {
            return JPEG_ERROR_INDEX;
        }
        block[jpeg_natural_order[k]] = (i16) jpeg_bits_signed(bits, size); // |valor| < 2^15
        k++;
    }
    return (Str8) {0};
}

// Progressivo, DC, primeira passada (G.1.2.1): a diferença, deslocada por Al.
static Str8 jpeg_decode_dc_first(JPEG_Bits *bits, i16 block[static 64], const JPEG_Huffman *dc,
                                 i32 *dc_pred, u32 al)
{
    i32 diff = 0;
    Str8 error = jpeg_decode_dc_diff(bits, dc, &diff);
    if (error.len > 0) {
        return error;
    }
    *dc_pred = jpeg_wrap_i16(*dc_pred + diff);
    block[0] = jpeg_wrap_i16(*dc_pred * (i32) (1u << al)); // Al <= 13: cabe em i32
    return (Str8) {0};
}

// Progressivo, DC, refinamento: um bit a mais de precisão.
static void jpeg_decode_dc_refine(JPEG_Bits *bits, i16 block[static 64], u32 al)
{
    if (jpeg_bits_get(bits, 1) != 0) {
        block[0] = jpeg_i16_from_bits((u32) block[0] | (1u << al));
    }
}

// Progressivo, AC, primeira passada (G.1.2.2): a faixa [ss, se], com séries de EOB que
// atravessam blocos.
static Str8 jpeg_decode_ac_first(JPEG_Bits *bits, i16 block[static 64], const JPEG_Huffman *ac,
                                 u32 ss, u32 se, u32 al, u32 *eobrun)
{
    if (*eobrun > 0) {
        (*eobrun)--;
        return (Str8) {0};
    }
    for (u32 k = ss; k <= se;) {
        i32 symbol = jpeg_huffman_decode(bits, ac);
        if (symbol < 0) {
            return JPEG_ERROR_HUFFMAN;
        }
        u32 run = (u32) symbol >> 4u;
        u32 size = (u32) symbol & 15u;
        if (size == 0) {
            if (run < 15) {
                // EOBn: este bloco e mais 2^run − 1 + (run bits) blocos acabam aqui.
                *eobrun = (1u << run) + jpeg_bits_get(bits, run) - 1;
                break;
            }
            k += 16; // ZRL
            continue;
        }
        k += run;
        if (k > se) {
            return JPEG_ERROR_INDEX;
        }
        i32 value = jpeg_bits_signed(bits, size);
        block[jpeg_natural_order[k]] = jpeg_wrap_i16(value * (i32) (1u << al));
        k++;
    }
    return (Str8) {0};
}

// Bit de correção de um coeficiente já diferente de zero: se vier 1 e o bit Al ainda não estiver
// ligado, a magnitude cresce de 2^Al.
static inline void jpeg_refine_nonzero(JPEG_Bits *bits, i16 *coef, u32 al)
{
    if (jpeg_bits_get(bits, 1) != 0 && ((u32) *coef & (1u << al)) == 0) {
        i32 bit = (i32) (1u << al);
        *coef = jpeg_wrap_i16(*coef + (*coef >= 0 ? bit : -bit));
    }
}

// Progressivo, AC, refinamento (G.1.2.3), na mesma estrutura do decode_mcu_AC_refine da libjpeg:
// os zeros da série contam só os coeficientes ainda zerados, e todo coeficiente já diferente de
// zero no caminho recebe um bit de correção.
static Str8 jpeg_decode_ac_refine(JPEG_Bits *bits, i16 block[static 64], const JPEG_Huffman *ac,
                                  u32 ss, u32 se, u32 al, u32 *eobrun)
{
    const i32 bit = (i32) (1u << al);
    u32 k = ss;
    if (*eobrun == 0) {
        for (; k <= se; k++) {
            i32 symbol = jpeg_huffman_decode(bits, ac);
            if (symbol < 0) {
                return JPEG_ERROR_HUFFMAN;
            }
            i32 run = (i32) ((u32) symbol >> 4u);
            u32 size = (u32) symbol & 15u;
            i32 value = 0;
            if (size != 0) {
                if (size != 1) {
                    return S8("coeficiente de refinamento com tamanho diferente de 1");
                }
                value = jpeg_bits_get(bits, 1) != 0 ? bit : -bit;
            } else if (run != 15) {
                // EOBn: o resto deste bloco cai no tratamento da série, logo abaixo.
                *eobrun = (1u << (u32) run) + jpeg_bits_get(bits, (u32) run);
                break;
            }
            // Avança sobre os já diferentes de zero (corrigindo cada um) e `run` zeros; o
            // coeficiente novo, se houver, vai no zero seguinte.
            for (; k <= se; k++) {
                i16 *coef = &block[jpeg_natural_order[k]];
                if (*coef != 0) {
                    jpeg_refine_nonzero(bits, coef, al);
                } else if (--run < 0) {
                    break;
                }
            }
            if (value != 0) {
                if (k > se) {
                    return JPEG_ERROR_INDEX;
                }
                block[jpeg_natural_order[k]] = (i16) value;
            }
        }
    }
    if (*eobrun > 0) {
        // Dentro de uma série de EOB: só os bits de correção do resto da faixa.
        for (; k <= se; k++) {
            i16 *coef = &block[jpeg_natural_order[k]];
            if (*coef != 0) {
                jpeg_refine_nonzero(bits, coef, al);
            }
        }
        (*eobrun)--;
    }
    return (Str8) {0};
}
