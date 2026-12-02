// jpeg.c — implementação do módulo jpeg (ver jpeg.h).
//
// Organização:
//   - este arquivo: marcadores e segmentos (SOF, DHT, DQT, DRI, SOS, APP0, APP14), o laço das
//     varreduras e a saída (IDCT de cada componente, ampliação do croma, conversão de cor);
//   - jpeg_huffman.c: leitura de bits, tabelas de Huffman e decodificação dos blocos;
//   - jpeg_idct.c: IDCT inteira 8×8 e as reduzidas.
//
// Duas etapas: todas as varreduras enchem um buffer com os coeficientes de todos os blocos (o
// progressivo precisa dele, e o sequencial com várias varreduras também), e só no EOI a saída
// sai dele. Os nomes seguem a norma (ITU-T T.81): Ss, Se, Ah e Al da varredura, H e V da
// amostragem, MCU.

#include "jpeg/jpeg.h"

#include "jpeg/jpeg_huffman.c"
#include "jpeg/jpeg_idct.c"

#define JPEG_MAX_COMPONENTS 3
// Os progressivos reais têm umas 10 varreduras; um arquivo hostil com milhares de varreduras
// vazias (séries de EOB que cobrem a imagem inteira) faria o laço girar à toa.
#define JPEG_MAX_SCANS 256

enum : u8 {
    JPEG_TEM = 0x01,
    JPEG_SOF0 = 0xC0, // baseline
    JPEG_SOF1 = 0xC1, // sequencial estendido
    JPEG_SOF2 = 0xC2, // progressivo
    JPEG_SOF3 = 0xC3, // sem perdas
    JPEG_DHT = 0xC4,
    JPEG_JPG = 0xC8,
    JPEG_SOF9 = 0xC9,
    JPEG_DAC = 0xCC,
    JPEG_SOF15 = 0xCF,
    JPEG_RST0 = 0xD0,
    JPEG_RST7 = 0xD7,
    JPEG_SOI = 0xD8,
    JPEG_EOI = 0xD9,
    JPEG_SOS = 0xDA,
    JPEG_DQT = 0xDB,
    JPEG_DNL = 0xDC,
    JPEG_DRI = 0xDD,
    JPEG_DHP = 0xDE,
    JPEG_EXP = 0xDF,
    JPEG_APP0 = 0xE0,
    JPEG_APP14 = 0xEE,
    JPEG_APP15 = 0xEF,
    JPEG_COM = 0xFE,
};

typedef void JPEG_Idct(const i16 coef[static 64], const u16 quant[static 64], u8 *out, u32 stride);

typedef struct JPEG_Component {
    u8 id;
    u32 h, v;           // fatores de amostragem (1 ou 2)
    u32 quant_index;    // Tq do SOF
    bool quant_latched; // a tabela é copiada na primeira varredura do componente, como na libjpeg
    u16 quant[64];      // ordem natural
    u32 blocks_w, blocks_h;           // blocos guardados (as MCUs completas)
    u32 scan_blocks_w, scan_blocks_h; // blocos que cobrem o componente (varredura só dele)
    i16 *coefs;                       // blocks_w · blocks_h blocos de 64, linha a linha
    i32 dc_pred;
    // Saída, na escala pedida:
    u32 scaled;           // lado do bloco depois da IDCT: 8, 4, 2 ou 1
    u32 width, height;    // amostras reais (sem as dos blocos de completar)
    u32 h_ratio, v_ratio; // ampliação até a saída: 1 ou 2
    u8 *plane;            // scan_blocks_w · scaled por scan_blocks_h · scaled
    u32 stride;
} JPEG_Component;

typedef struct JPEG_Decoder {
    Arena *arena; // do resultado e das mensagens de erro
    Arena *work;  // de rascunho: coeficientes e planos
    Str8 file;
    bool frame_seen;
    bool progressive;
    u32 width, height;
    u32 component_count;
    JPEG_Component components[JPEG_MAX_COMPONENTS];
    u32 max_h, max_v;
    u32 mcus_x, mcus_y; // MCUs das varreduras entrelaçadas
    u16 quant[4][64];   // ordem natural
    bool quant_defined[4];
    JPEG_Huffman huffman[2][4]; // [0 = DC, 1 = AC][Th]
    u32 restart_interval;       // em MCUs; 0 = sem reinício
    u32 scan_count;
    bool jfif;
    bool adobe;
    u8 adobe_transform;
} JPEG_Decoder;

typedef enum : u8 {
    JPEG_SCAN_SEQUENTIAL,
    JPEG_SCAN_DC_FIRST,
    JPEG_SCAN_DC_REFINE,
    JPEG_SCAN_AC_FIRST,
    JPEG_SCAN_AC_REFINE,
} JPEG_ScanKind;

typedef struct JPEG_Scan {
    JPEG_ScanKind kind;
    u32 count;
    JPEG_Component *components[JPEG_MAX_COMPONENTS];
    const JPEG_Huffman *dc[JPEG_MAX_COMPONENTS];
    const JPEG_Huffman *ac[JPEG_MAX_COMPONENTS];
    u32 ss, se, ah, al;
} JPEG_Scan;

static inline u32 jpeg_read_be16(const u8 *p) { return ((u32) p[0] << 8u) | p[1]; }

static inline u32 jpeg_div_ceil(u32 a, u32 b) { return (a + b - 1) / b; }

// ---- Marcadores e segmentos --------------------------------------------------------------------

// O próximo marcador a partir de `*pos`, pulando bytes 0xFF de preenchimento e o lixo que um
// codificador deixe depois dos dados de uma varredura (a libjpeg também pula, com um aviso).
// Deixa `*pos` depois do código; devolve 0 se o arquivo acabou antes.
static u8 jpeg_next_marker(Str8 file, u64 *pos)
{
    for (u64 i = *pos; i + 1 < file.len; i++) {
        if (file.data[i] != 0xFF) {
            continue;
        }
        u8 code = file.data[i + 1];
        if (code == 0x00) {
            i++; // 0xFF dentro dos dados de uma varredura
        } else if (code != 0xFF) {
            *pos = i + 2;
            return code;
        }
    }
    *pos = file.len;
    return 0;
}

// O conteúdo do segmento que começa em `*pos` (depois do código do marcador), sem o campo de
// tamanho; avança `*pos` para depois dele.
static Str8 jpeg_read_segment(Str8 file, u64 *pos, Str8 *segment)
{
    if (file.len - *pos < 2) {
        return S8("arquivo truncado");
    }
    u32 len = jpeg_read_be16(file.data + *pos);
    if (len < 2) {
        return S8("segmento com tamanho inválido");
    }
    if (file.len - *pos < len) {
        return S8("arquivo truncado");
    }
    *segment = str8(file.data + *pos + 2, len - 2);
    *pos += len;
    return (Str8) {0};
}

static Str8 jpeg_read_dqt(JPEG_Decoder *d, Str8 segment)
{
    for (u64 at = 0; at < segment.len;) {
        u32 precision = segment.data[at] >> 4u;
        u32 index = segment.data[at] & 15u;
        at++;
        if (precision > 1 || index > 3) {
            return S8("tabela de quantização inválida (DQT)");
        }
        u32 size = precision == 0 ? 64 : 128;
        if (segment.len - at < size) {
            return S8("DQT com tamanho inválido");
        }
        for (u32 i = 0; i < 64; i++) {
            const u8 *p = segment.data + at;
            d->quant[index][jpeg_natural_order[i]] =
                (u16) (precision == 0 ? p[i] : jpeg_read_be16(p + 2 * (u64) i));
        }
        d->quant_defined[index] = true;
        at += size;
    }
    return (Str8) {0};
}

static Str8 jpeg_read_dht(JPEG_Decoder *d, Str8 segment)
{
    for (u64 at = 0; at < segment.len;) {
        if (segment.len - at < 17) {
            return S8("DHT com tamanho inválido");
        }
        u32 table_class = segment.data[at] >> 4u;
        u32 index = segment.data[at] & 15u;
        if (table_class > 1 || index > 3) {
            return S8("tabela de Huffman inválida (DHT)");
        }
        u8 counts[17] = {0};
        u32 total = 0;
        for (u32 length = 1; length <= 16; length++) {
            counts[length] = segment.data[at + length];
            total += counts[length];
        }
        at += 17;
        if (total > 256 || segment.len - at < total) {
            return S8("DHT com tamanho inválido");
        }
        const u8 *symbols = segment.data + at;
        // O símbolo DC é o tamanho da diferença: até 15 bits (a libjpeg recusa o resto).
        for (u32 i = 0; table_class == 0 && i < total; i++) {
            if (symbols[i] > 15) {
                return S8("tabela de Huffman DC com símbolo inválido");
            }
        }
        if (!jpeg_huffman_build(&d->huffman[table_class][index], counts, symbols, total)) {
            return S8("tabela de Huffman com mais códigos do que cabem");
        }
        at += total;
    }
    return (Str8) {0};
}

// APP0 do JFIF e APP14 da Adobe: só o que decide o espaço de cor (as mesmas condições da libjpeg).
static void jpeg_read_app(JPEG_Decoder *d, u8 marker, Str8 segment)
{
    if (marker == JPEG_APP0 && segment.len >= 14 && memcmp(segment.data, "JFIF\0", 5) == 0) {
        d->jfif = true;
    } else if (marker == JPEG_APP14 && segment.len >= 12 && memcmp(segment.data, "Adobe", 5) == 0) {
        d->adobe = true;
        d->adobe_transform = segment.data[11];
    }
}

static Str8 jpeg_read_frame(JPEG_Decoder *d, u8 marker, Str8 segment)
{
    if (d->frame_seen) {
        return S8("mais de um quadro (SOF)");
    }
    if (segment.len < 6) {
        return S8("SOF com tamanho inválido");
    }
    u32 precision = segment.data[0];
    u32 height = jpeg_read_be16(segment.data + 1);
    u32 width = jpeg_read_be16(segment.data + 3);
    u32 count = segment.data[5];
    if (precision != 8) {
        return str8_fmt(d->arena, "amostras de %u bits não suportadas (só 8)", precision);
    }
    if (height == 0) {
        return S8("altura definida depois, pelo DNL: não suportado");
    }
    if (width == 0) {
        return S8("largura zero");
    }
    if (width > JPEG_MAX_DIMENSION || height > JPEG_MAX_DIMENSION ||
        (u64) width * height > (u64) JPEG_MAX_PIXELS) {
        return str8_fmt(d->arena, "imagem grande demais (%u x %u)", width, height);
    }
    if (count != 1 && count != 3) {
        return str8_fmt(d->arena, "%u componentes não suportados (só 1, cinza, ou 3, cor)", count);
    }
    if (segment.len != 6 + 3 * count) {
        return S8("SOF com tamanho inválido");
    }

    d->frame_seen = true;
    d->progressive = marker == JPEG_SOF2;
    d->width = width;
    d->height = height;
    d->component_count = count;
    d->max_h = 1;
    d->max_v = 1;
    for (u32 i = 0; i < count; i++) {
        const u8 *p = segment.data + 6 + 3 * (u64) i;
        JPEG_Component *c = &d->components[i];
        c->id = p[0];
        c->h = p[1] >> 4u;
        c->v = p[1] & 15u;
        c->quant_index = p[2];
        if (c->h < 1 || c->h > 4 || c->v < 1 || c->v > 4) {
            return S8("fator de amostragem inválido");
        }
        if (c->h > 2 || c->v > 2) {
            return str8_fmt(d->arena, "fator de amostragem %ux%u não suportado (só 1 e 2)", c->h,
                            c->v);
        }
        if (c->quant_index > 3) {
            return S8("tabela de quantização inválida no SOF");
        }
        for (u32 j = 0; j < i; j++) {
            if (d->components[j].id == c->id) {
                return S8("componente repetido no SOF");
            }
        }
        d->max_h = MAX(d->max_h, c->h);
        d->max_v = MAX(d->max_v, c->v);
    }

    // Numa varredura entrelaçada, cada MCU tem H × V blocos de cada componente e cobre
    // 8·Hmax × 8·Vmax pixels; numa varredura de um componente só, a MCU é um bloco e a varredura
    // cobre só os blocos com amostras do componente (A.2 da norma). Um quadro de um componente
    // só tem varreduras do segundo tipo.
    d->mcus_x = jpeg_div_ceil(width, 8 * d->max_h);
    d->mcus_y = jpeg_div_ceil(height, 8 * d->max_v);
    for (u32 i = 0; i < count; i++) {
        JPEG_Component *c = &d->components[i];
        c->scan_blocks_w = jpeg_div_ceil(jpeg_div_ceil(width * c->h, d->max_h), 8);
        c->scan_blocks_h = jpeg_div_ceil(jpeg_div_ceil(height * c->v, d->max_v), 8);
        c->blocks_w = count == 1 ? c->scan_blocks_w : d->mcus_x * c->h;
        c->blocks_h = count == 1 ? c->scan_blocks_h : d->mcus_y * c->v;
        c->coefs = PUSH_ARRAY(d->work, i16, (u64) c->blocks_w * c->blocks_h * 64);
    }
    return (Str8) {0};
}

static Str8 jpeg_read_scan_header(JPEG_Decoder *d, Str8 segment, JPEG_Scan *scan)
{
    if (!d->frame_seen) {
        return S8("varredura (SOS) antes do quadro (SOF)");
    }
    if (++d->scan_count > JPEG_MAX_SCANS) {
        return S8("varreduras demais");
    }
    u32 count = segment.len > 0 ? segment.data[0] : 0;
    if (count < 1 || count > d->component_count || segment.len != 4 + 2 * (u64) count) {
        return S8("SOS com tamanho inválido");
    }
    *scan = (JPEG_Scan) {.count = count};
    for (u32 i = 0; i < count; i++) {
        u8 id = segment.data[1 + 2 * i];
        u32 dc = segment.data[2 + 2 * i] >> 4u;
        u32 ac = segment.data[2 + 2 * i] & 15u;
        JPEG_Component *c = nullptr;
        for (u32 j = 0; j < d->component_count; j++) {
            if (d->components[j].id == id) {
                c = &d->components[j];
            }
        }
        if (c == nullptr) {
            return str8_fmt(d->arena, "componente %u do SOS não está no quadro", id);
        }
        for (u32 j = 0; j < i; j++) {
            if (scan->components[j] == c) {
                return S8("componente repetido no SOS");
            }
        }
        if (dc > 3 || ac > 3) {
            return S8("tabela de Huffman inválida no SOS");
        }
        scan->components[i] = c;
        scan->dc[i] = &d->huffman[0][dc];
        scan->ac[i] = &d->huffman[1][ac];
    }
    const u8 *p = segment.data + 1 + 2 * (u64) count;
    scan->ss = p[0];
    scan->se = p[1];
    scan->ah = p[2] >> 4u;
    scan->al = p[2] & 15u;

    bool needs_dc = true;
    bool needs_ac = true;
    if (!d->progressive) {
        // Ss, Se, Ah e Al não valem nada no sequencial (a libjpeg só avisa).
        scan->kind = JPEG_SCAN_SEQUENTIAL;
    } else {
        // As mesmas regras da libjpeg (G.1.1.1.1 da norma).
        bool dc_scan = scan->ss == 0;
        bool valid = dc_scan ? scan->se == 0 : scan->se >= scan->ss && scan->se <= 63 && count == 1;
        valid = valid && (scan->ah == 0 || scan->al == scan->ah - 1) && scan->al <= 13;
        if (!valid) {
            return str8_fmt(d->arena,
                            "parâmetros de varredura progressiva inválidos (Ss %u, Se %u, Ah %u, "
                            "Al %u)",
                            scan->ss, scan->se, scan->ah, scan->al);
        }
        if (dc_scan) {
            scan->kind = scan->ah == 0 ? JPEG_SCAN_DC_FIRST : JPEG_SCAN_DC_REFINE;
        } else {
            scan->kind = scan->ah == 0 ? JPEG_SCAN_AC_FIRST : JPEG_SCAN_AC_REFINE;
        }
        needs_dc = scan->kind == JPEG_SCAN_DC_FIRST;
        needs_ac = !dc_scan;
    }
    for (u32 i = 0; i < count; i++) {
        if ((needs_dc && !scan->dc[i]->defined) || (needs_ac && !scan->ac[i]->defined)) {
            return S8("varredura usa tabela de Huffman não definida");
        }
        JPEG_Component *c = scan->components[i];
        if (!c->quant_latched) {
            if (!d->quant_defined[c->quant_index]) {
                return str8_fmt(d->arena, "tabela de quantização %u não definida", c->quant_index);
            }
            memcpy(c->quant, d->quant[c->quant_index], sizeof(c->quant));
            c->quant_latched = true;
        }
    }
    return (Str8) {0};
}

// ---- Varreduras --------------------------------------------------------------------------------

// Fim de um intervalo de reinício: os bits que sobraram são descartados e o próximo marcador
// tem de ser o RSTn esperado (n = 0..7, em ciclo).
static Str8 jpeg_restart(Str8 file, JPEG_Bits *bits, u32 expected)
{
    u64 pos = bits->pos;
    u8 marker = jpeg_next_marker(file, &pos);
    if (marker < JPEG_RST0 || marker > JPEG_RST7) {
        return S8("dados da imagem truncados (faltou o marcador de reinício)");
    }
    if (marker != JPEG_RST0 + expected) {
        return S8("marcador de reinício fora de ordem");
    }
    *bits = jpeg_bits_start(file, pos);
    return (Str8) {0};
}

static Str8 jpeg_decode_block(JPEG_Bits *bits, const JPEG_Scan *scan, u32 index, i16 *block,
                              u32 *eobrun)
{
    JPEG_Component *c = scan->components[index];
    switch (scan->kind) {
    case JPEG_SCAN_SEQUENTIAL:
        return jpeg_decode_block_sequential(bits, block, scan->dc[index], scan->ac[index],
                                            &c->dc_pred);
    case JPEG_SCAN_DC_FIRST:
        return jpeg_decode_dc_first(bits, block, scan->dc[index], &c->dc_pred, scan->al);
    case JPEG_SCAN_DC_REFINE:
        jpeg_decode_dc_refine(bits, block, scan->al);
        return (Str8) {0};
    case JPEG_SCAN_AC_FIRST:
        return jpeg_decode_ac_first(bits, block, scan->ac[index], scan->ss, scan->se, scan->al,
                                    eobrun);
    case JPEG_SCAN_AC_REFINE:
        return jpeg_decode_ac_refine(bits, block, scan->ac[index], scan->ss, scan->se, scan->al,
                                     eobrun);
    }
    UNREACHABLE();
}

// Os dados da varredura, a partir de `*pos` (logo depois do SOS); deixa `*pos` onde eles acabam.
static Str8 jpeg_decode_scan(JPEG_Decoder *d, const JPEG_Scan *scan, u64 *pos)
{
    bool interleaved = scan->count > 1;
    ASSERT(scan->count >= 1 && scan->components[0] != nullptr);
    u32 mcus_x = interleaved ? d->mcus_x : scan->components[0]->scan_blocks_w;
    u32 mcus_y = interleaved ? d->mcus_y : scan->components[0]->scan_blocks_h;
    u64 mcu_count = (u64) mcus_x * mcus_y;
    JPEG_Bits bits = jpeg_bits_start(d->file, *pos);
    u32 eobrun = 0;
    u32 restart = 0;
    for (u32 i = 0; i < scan->count; i++) {
        scan->components[i]->dc_pred = 0;
    }
    for (u64 mcu = 0; mcu < mcu_count; mcu++) {
        if (d->restart_interval > 0 && mcu > 0 && mcu % d->restart_interval == 0) {
            Str8 error = jpeg_restart(d->file, &bits, restart);
            if (error.len > 0) {
                return error;
            }
            restart = (restart + 1) & 7u;
            eobrun = 0;
            for (u32 i = 0; i < scan->count; i++) {
                scan->components[i]->dc_pred = 0;
            }
        }
        u32 mcu_x = (u32) (mcu % mcus_x);
        u32 mcu_y = (u32) (mcu / mcus_x);
        for (u32 i = 0; i < scan->count; i++) {
            JPEG_Component *c = scan->components[i];
            u32 blocks_x = interleaved ? c->h : 1;
            u32 blocks_y = interleaved ? c->v : 1;
            for (u32 y = 0; y < blocks_y; y++) {
                for (u32 x = 0; x < blocks_x; x++) {
                    u32 block_x = mcu_x * blocks_x + x;
                    u32 block_y = mcu_y * blocks_y + y;
                    ASSERT(block_x < c->blocks_w && block_y < c->blocks_h);
                    i16 *block = c->coefs + ((u64) block_y * c->blocks_w + block_x) * 64;
                    Str8 error = jpeg_decode_block(&bits, scan, i, block, &eobrun);
                    if (error.len > 0) {
                        return error;
                    }
                }
            }
        }
        if (jpeg_bits_overrun(&bits)) {
            return S8("dados da imagem truncados");
        }
    }
    *pos = bits.pos;
    return (Str8) {0};
}

// Percorre o arquivo inteiro, do SOI ao EOI, decodificando cada varredura.
static Str8 jpeg_read(JPEG_Decoder *d)
{
    u64 pos = 2; // depois do SOI
    for (;;) {
        u8 marker = jpeg_next_marker(d->file, &pos);
        if (marker == 0) {
            return S8("arquivo truncado (sem o marcador EOI)");
        }
        if (marker == JPEG_EOI) {
            break; // o que vier depois não faz parte da imagem
        }
        if (marker == JPEG_TEM || (marker >= JPEG_RST0 && marker <= JPEG_RST7)) {
            continue; // marcadores sem segmento; fora de uma varredura, não dizem nada
        }
        if (marker == JPEG_SOI) {
            return S8("SOI repetido");
        }
        Str8 segment = {0};
        Str8 error = jpeg_read_segment(d->file, &pos, &segment);
        if (error.len > 0) {
            return error;
        }
        switch (marker) {
        case JPEG_SOF0:
        case JPEG_SOF1:
        case JPEG_SOF2:
            error = jpeg_read_frame(d, marker, segment);
            break;
        case JPEG_SOF3:
            return S8("JPEG sem perdas não suportado");
        case JPEG_DHT:
            error = jpeg_read_dht(d, segment);
            break;
        case JPEG_DQT:
            error = jpeg_read_dqt(d, segment);
            break;
        case JPEG_DRI:
            if (segment.len != 2) {
                return S8("DRI com tamanho inválido");
            }
            d->restart_interval = jpeg_read_be16(segment.data);
            break;
        case JPEG_SOS: {
            JPEG_Scan scan = {0};
            error = jpeg_read_scan_header(d, segment, &scan);
            if (error.len == 0) {
                error = jpeg_decode_scan(d, &scan, &pos);
            }
            break;
        }
        case JPEG_DHP:
        case JPEG_EXP:
            return S8("JPEG hierárquico não suportado");
        case JPEG_COM:
        case JPEG_DNL: // só vale com altura zero no SOF, que é recusada
        case JPEG_DAC: // condicionamento da codificação aritmética, que é recusada no SOF
            break;
        default:
            if (marker > JPEG_SOF3 && marker <= JPEG_SOF15 && marker != JPEG_JPG) {
                return marker < JPEG_SOF9 ? S8("JPEG hierárquico não suportado")
                                          : S8("codificação aritmética não suportada");
            }
            if (marker >= JPEG_APP0 && marker <= JPEG_APP15) {
                jpeg_read_app(d, marker, segment);
                break;
            }
            return str8_fmt(d->arena, "marcador desconhecido (0x%02X)", marker);
        }
        if (error.len > 0) {
            return error;
        }
    }
    if (!d->frame_seen) {
        return S8("arquivo sem quadro (SOF)");
    }
    if (d->scan_count == 0) {
        return S8("arquivo sem varredura (SOS)");
    }
    return (Str8) {0};
}

// ---- Saída -------------------------------------------------------------------------------------

// As ampliações e a conversão de cor trabalham numa linha por vez, em laços sem desvios sobre
// ponteiros `restrict`: assim o GCC e o Clang os vetorizam em -O2.

// Ampliação 2× na horizontal (h2v1_fancy_upsample da libjpeg): cada amostra vira duas, com a
// vizinha mais próxima pesando 1/4; nas bordas, a amostra se repete. `width` >= 3.
static void jpeg_upsample_h2v1(const u8 *restrict in, u32 width, u8 *restrict out)
{
    out[0] = in[0];
    out[1] = (u8) ((3u * in[0] + in[1] + 2) >> 2u);
    for (u64 x = 1; x + 1 < width; x++) {
        u32 mid = 3u * in[x];
        out[2 * x] = (u8) ((mid + in[x - 1] + 1) >> 2u);
        out[2 * x + 1] = (u8) ((mid + in[x + 1] + 2) >> 2u);
    }
    out[2 * width - 2] = (u8) ((3u * in[width - 1] + in[width - 2] + 1) >> 2u);
    out[2 * width - 1] = in[width - 1];
}

// 2× nas duas direções (h2v2_fancy_upsample): 3/4 da linha mais próxima e 1/4 da outra, depois o
// mesmo na horizontal, ou seja, pesos 9, 3, 3 e 1 sobre 16. `sums` tem width + 2 posições: as
// somas verticais, com a primeira e a última repetidas nas pontas.
static void jpeg_upsample_h2v2(const u8 *restrict near, const u8 *restrict far, u32 width,
                               u16 *restrict sums, u8 *restrict out)
{
    for (u64 x = 0; x < width; x++) {
        sums[x + 1] = (u16) (3u * near[x] + far[x]);
    }
    sums[0] = sums[1];
    sums[width + 1] = sums[width];
    for (u64 x = 0; x < width; x++) {
        u32 mid = 3u * sums[x + 1];
        out[2 * x] = (u8) ((mid + sums[x] + 8) >> 4u);
        out[2 * x + 1] = (u8) ((mid + sums[x + 2] + 7) >> 4u);
    }
}

// 2× na vertical (h1v2_fancy_upsample): `bias` é 1 na linha de cima do par e 2 na de baixo.
static void jpeg_upsample_h1v2(const u8 *restrict near, const u8 *restrict far, u32 width, u32 bias,
                               u8 *restrict out)
{
    for (u32 x = 0; x < width; x++) {
        out[x] = (u8) ((3u * near[x] + far[x] + bias) >> 2u);
    }
}

// Sem interpolação (a libjpeg na redução 1/8 e com até 2 amostras na linha): cada amostra vira
// duas.
static void jpeg_upsample_h2_box(const u8 *restrict in, u32 width, u8 *restrict out)
{
    for (u64 x = 0; x < width; x++) {
        out[2 * x] = in[x];
        out[2 * x + 1] = in[x];
    }
}

// Linha `y` do componente na escala da saída, ampliada se for preciso (em `temp`, com 2 · width
// amostras; `sums` com width + 2). Como na libjpeg: sem interpolação na redução 1/8 (`fancy`
// falso) e, na horizontal, com até 2 amostras.
static const u8 *jpeg_component_row(const JPEG_Component *c, u32 y, bool fancy, u8 *temp, u16 *sums)
{
    u32 row = c->v_ratio == 2 ? y >> 1u : y;
    const u8 *near = c->plane + (u64) row * c->stride;
    // Na ampliação vertical, a outra linha é a de cima nas linhas pares da saída e a de baixo
    // nas ímpares, repetindo a primeira e a última linha reais nas bordas.
    bool upper = (y & 1u) == 0;
    u32 other = upper ? (row > 0 ? row - 1 : 0) : MIN(row + 1, c->height - 1);
    const u8 *far = c->plane + (u64) other * c->stride;
    bool fancy_h = fancy && c->width > 2;
    if (c->h_ratio == 2 && c->v_ratio == 2 && fancy_h) {
        jpeg_upsample_h2v2(near, far, c->width, sums, temp);
    } else if (c->h_ratio == 2 && fancy_h) {
        jpeg_upsample_h2v1(near, c->width, temp);
    } else if (c->h_ratio == 2) {
        jpeg_upsample_h2_box(near, c->width, temp);
    } else if (c->v_ratio == 2 && fancy) {
        jpeg_upsample_h1v2(near, far, c->width, upper ? 1 : 2, temp);
    } else {
        return near;
    }
    return temp;
}

static inline u32 jpeg_clamp(i32 value)
{
    return (u32) (value < 0 ? 0 : (value > 255 ? 255 : value));
}

// (value + 2^15) / 2^16 arredondado para baixo, para |value| < 2^24, sem deslocar inteiro com
// sinal: o deslocamento é feito sobre value + 2^24, que é positivo.
static inline i32 jpeg_round_shift16(i32 value)
{
    return (i32) ((u32) (value + 0x1008000) >> 16u) - 256;
}

// YCbCr → RGB (JFIF) em ponto fixo de 16 bits, com as constantes e o arredondamento da libjpeg
// (jdcolor.c): 91881 = 1,402 · 2^16, 22554 = 0,34414 · 2^16, 46802 = 0,71414 · 2^16 e
// 116130 = 1,772 · 2^16.
static void jpeg_ycc_to_rgb(const u8 *restrict y, const u8 *restrict cb, const u8 *restrict cr,
                            u32 width, Color *restrict out)
{
    for (u32 x = 0; x < width; x++) {
        i32 luma = y[x];
        i32 b = cb[x] - 128;
        i32 r = cr[x] - 128;
        u32 red = jpeg_clamp(luma + jpeg_round_shift16(91881 * r));
        u32 green = jpeg_clamp(luma + jpeg_round_shift16(-22554 * b - 46802 * r));
        u32 blue = jpeg_clamp(luma + jpeg_round_shift16(116130 * b));
        out[x] = 0xFF000000u | (red << 16u) | (green << 8u) | blue;
    }
}

static void jpeg_gray_to_rgb(const u8 *restrict y, u32 width, Color *restrict out)
{
    for (u32 x = 0; x < width; x++) {
        out[x] = 0xFF000000u | (y[x] * 0x010101u);
    }
}

static void jpeg_rgb_to_rgb(const u8 *restrict r, const u8 *restrict g, const u8 *restrict b,
                            u32 width, Color *restrict out)
{
    for (u32 x = 0; x < width; x++) {
        out[x] = 0xFF000000u | ((u32) r[x] << 16u) | ((u32) g[x] << 8u) | b[x];
    }
}

// A maior redução (8, 4 ou 2) que ainda dá o mínimo pedido; 1 se nenhuma der.
static u32 jpeg_choose_reduction(u32 width, u32 height, i32 min_width, i32 min_height)
{
    if (min_width == 0 && min_height == 0) {
        return 1;
    }
    for (u32 reduction = 8; reduction > 1; reduction >>= 1u) {
        if (jpeg_div_ceil(width, reduction) >= (u32) min_width &&
            jpeg_div_ceil(height, reduction) >= (u32) min_height) {
            return reduction;
        }
    }
    return 1;
}

static Bitmap jpeg_output(JPEG_Decoder *d, u32 reduction)
{
    // Cada componente passa pela IDCT do tamanho que o leva mais perto da saída: o da luma
    // (8 / redução), dobrado enquanto a subamostragem nas duas direções deixar (o croma 4:2:0
    // reduzido a 1/2 sai da IDCT 8×8 já no tamanho da luma). É a escolha da libjpeg-turbo.
    const u32 min_scaled = 8 / reduction;
    const u32 out_w = jpeg_div_ceil(d->width, reduction);
    const u32 out_h = jpeg_div_ceil(d->height, reduction);
    u8 *temp[JPEG_MAX_COMPONENTS] = {0};
    u32 sums_len = 0;
    for (u32 i = 0; i < d->component_count; i++) {
        JPEG_Component *c = &d->components[i];
        u32 scaled = min_scaled;
        while (scaled < 8 && (d->max_h * min_scaled) % (c->h * scaled * 2) == 0 &&
               (d->max_v * min_scaled) % (c->v * scaled * 2) == 0) {
            scaled *= 2;
        }
        c->scaled = scaled;
        c->width = jpeg_div_ceil(d->width * c->h * scaled, d->max_h * 8);
        c->height = jpeg_div_ceil(d->height * c->v * scaled, d->max_v * 8);
        c->h_ratio = d->max_h * min_scaled / (c->h * scaled);
        c->v_ratio = d->max_v * min_scaled / (c->v * scaled);
        ASSERT(c->h_ratio * c->h * scaled == d->max_h * min_scaled && c->h_ratio <= 2);
        ASSERT(c->v_ratio * c->v * scaled == d->max_v * min_scaled && c->v_ratio <= 2);
        ASSERT(c->width <= c->scan_blocks_w * scaled && c->height <= c->scan_blocks_h * scaled);
        ASSERT(c->width * c->h_ratio >= out_w && c->height * c->v_ratio >= out_h);

        JPEG_Idct *idct = scaled == 8   ? jpeg_idct_8x8
                          : scaled == 4 ? jpeg_idct_4x4
                          : scaled == 2 ? jpeg_idct_2x2
                                        : jpeg_idct_1x1;
        c->stride = c->scan_blocks_w * scaled;
        c->plane = PUSH_ARRAY_NO_ZERO(d->work, u8, (u64) c->stride * c->scan_blocks_h * scaled);
        for (u32 by = 0; by < c->scan_blocks_h; by++) {
            for (u32 bx = 0; bx < c->scan_blocks_w; bx++) {
                const i16 *block = c->coefs + ((u64) by * c->blocks_w + bx) * 64;
                idct(block, c->quant,
                     c->plane + ((u64) by * scaled * c->stride + (u64) bx * scaled), c->stride);
            }
        }
        if (c->h_ratio > 1 || c->v_ratio > 1) {
            temp[i] = PUSH_ARRAY_NO_ZERO(d->work, u8, 2 * (u64) c->width);
            sums_len = MAX(sums_len, c->width + 2);
        }
    }

    // 3 componentes: YCbCr, salvo se o arquivo disser RGB (as regras da libjpeg, nesta ordem:
    // JFIF manda YCbCr; o APP14 da Adobe diz pela transformação; sem os dois, identificadores
    // 'R', 'G', 'B').
    bool rgb = false;
    if (d->component_count == 3 && !d->jfif) {
        rgb = d->adobe ? d->adobe_transform == 0
                       : (d->components[0].id == 'R' && d->components[1].id == 'G' &&
                          d->components[2].id == 'B');
    }
    const bool fancy = min_scaled > 1;
    u16 *sums = sums_len > 0 ? PUSH_ARRAY_NO_ZERO(d->work, u16, sums_len) : nullptr;
    Color *pixels = PUSH_ARRAY_NO_ZERO(d->arena, Color, (u64) out_w * out_h);
    for (u32 y = 0; y < out_h; y++) {
        const u8 *rows[JPEG_MAX_COMPONENTS] = {0};
        for (u32 i = 0; i < d->component_count; i++) {
            rows[i] = jpeg_component_row(&d->components[i], y, fancy, temp[i], sums);
        }
        Color *out = pixels + (u64) y * out_w;
        ASSERT(rows[0] != nullptr);
        if (d->component_count == 1) {
            jpeg_gray_to_rgb(rows[0], out_w, out);
        } else if (rgb) {
            jpeg_rgb_to_rgb(rows[0], rows[1], rows[2], out_w, out);
        } else {
            ASSERT(rows[1] != nullptr && rows[2] != nullptr);
            jpeg_ycc_to_rgb(rows[0], rows[1], rows[2], out_w, out);
        }
    }
    return (Bitmap) {
        .pixels = pixels, .width = (i32) out_w, .height = (i32) out_h, .stride = (i32) out_w};
}

bool jpeg_peek_size(Str8 file, i32 *width, i32 *height)
{
    if (file.len < 2 || file.data[0] != 0xFF || file.data[1] != JPEG_SOI) {
        return false;
    }
    u64 pos = 2;
    for (;;) {
        u8 marker = jpeg_next_marker(file, &pos);
        if (marker == 0 || marker == JPEG_EOI || marker == JPEG_SOS) {
            return false;
        }
        if (marker == JPEG_TEM || (marker >= JPEG_RST0 && marker <= JPEG_RST7)) {
            continue;
        }
        Str8 segment = {0};
        if (jpeg_read_segment(file, &pos, &segment).len > 0) {
            return false;
        }
        if (marker == JPEG_SOF0 || marker == JPEG_SOF1 || marker == JPEG_SOF2) {
            u32 h = segment.len >= 5 ? jpeg_read_be16(segment.data + 1) : 0;
            u32 w = segment.len >= 5 ? jpeg_read_be16(segment.data + 3) : 0;
            if (w == 0 || h == 0) {
                return false;
            }
            *width = (i32) w;
            *height = (i32) h;
            return true;
        }
    }
}

JPEG_Decoded jpeg_decode(Arena *arena, Str8 file, i32 min_width, i32 min_height)
{
    ASSERT(min_width >= 0 && min_height >= 0);
    if (file.len < 2 || file.data[0] != 0xFF || file.data[1] != JPEG_SOI) {
        return (JPEG_Decoded) {.error = S8("não é um JPEG (falta o marcador SOI)")};
    }
    TempArena scratch = scratch_begin(&arena, 1);
    JPEG_Decoder *d = PUSH_STRUCT(scratch.arena, JPEG_Decoder);
    d->arena = arena;
    d->work = scratch.arena;
    d->file = file;
    JPEG_Decoded result = {.error = jpeg_read(d)};
    if (result.error.len == 0) {
        u32 reduction = jpeg_choose_reduction(d->width, d->height, min_width, min_height);
        result.bitmap = jpeg_output(d, reduction);
    }
    scratch_end(scratch);
    return result;
}
