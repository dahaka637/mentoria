// jpeg_idct.c — IDCT inteira dos blocos 8×8, no tamanho cheio e reduzida a 4×4, 2×2 e 1×1.
// Incluído por jpeg.c.
//
// São os algoritmos do jpeg-6b (jidctint.c, a "islow", e jidctred.c), que a libjpeg-turbo mantém,
// com as mesmas constantes e o mesmo arredondamento: a saída é igual à dela byte a byte. Duas
// passadas separáveis (colunas e depois linhas), constantes de 13 bits e 2 bits extras de
// precisão entre as passadas. As reduzidas calculam só as amostras do tamanho menor a partir
// dos coeficientes de baixa frequência (o termo 4 e, na 2×2, os pares acima de 0 não entram).
//
// Forma: cada passada trata as 8 colunas (depois as linhas) de uma vez, num laço sem desvios
// que o compilador vetoriza; a primeira grava o resultado transposto, para a segunda ler cada
// termo de todas as linhas em sequência. A libjpeg pula colunas e linhas sem AC; aqui só o bloco
// inteiro sem AC (comum no croma) sai direto, e o resultado é o mesmo, porque esses atalhos são
// exatos.
//
// Aritmética: as contas da libjpeg em inteiros de 32 bits com sinal, feitas em u32. Em
// complemento de dois, soma, subtração e multiplicação dão os mesmos bits com ou sem sinal; em
// u32, o estouro dá a volta (definido) em vez de ser comportamento indefinido. Dados reais nunca
// estouram (as SIMD da libjpeg-turbo também usam 32 bits), então o resultado é o dela; um arquivo
// hostil (coeficientes e tabela de 16 bits no limite) dá amostras erradas, saturadas, e nada pior.

#define JPEG_CONST_BITS 13u
#define JPEG_PASS1_BITS 2u

// Constantes em ponto fixo de 13 bits: round(x · 2^13).
#define JPEG_FIX_0_211164243 1730u
#define JPEG_FIX_0_298631336 2446u
#define JPEG_FIX_0_390180644 3196u
#define JPEG_FIX_0_509795579 4176u
#define JPEG_FIX_0_541196100 4433u
#define JPEG_FIX_0_601344887 4926u
#define JPEG_FIX_0_720959822 5906u
#define JPEG_FIX_0_765366865 6270u
#define JPEG_FIX_0_850430095 6967u
#define JPEG_FIX_0_899976223 7373u
#define JPEG_FIX_1_061594337 8697u
#define JPEG_FIX_1_175875602 9633u
#define JPEG_FIX_1_272758580 10426u
#define JPEG_FIX_1_451774981 11893u
#define JPEG_FIX_1_501321110 12299u
#define JPEG_FIX_1_847759065 15137u
#define JPEG_FIX_1_961570560 16069u
#define JPEG_FIX_2_053119869 16819u
#define JPEG_FIX_2_172734803 17799u
#define JPEG_FIX_2_562915447 20995u
#define JPEG_FIX_3_072711026 25172u
#define JPEG_FIX_3_624509785 29692u

// Divide o valor com sinal (em complemento de dois nos bits de `value`) por 2^shift,
// arredondando (o DESCALE da libjpeg). O deslocamento é feito sobre value + 2^31, que não tem
// sinal, e o excesso volta a ser descontado.
static inline i32 jpeg_descale(u32 value, u32 shift)
{
    u32 biased = (value + (1u << (shift - 1u))) ^ 0x80000000u;
    return (i32) (biased >> shift) - (i32) (1u << (31u - shift));
}

// Amostra final: a IDCT dá valores centrados em zero.
static inline u8 jpeg_idct_sample(i32 value)
{
    value += 128;
    return value < 0 ? 0 : (value > 255 ? 255 : (u8) value);
}

// Coeficiente vezes quantização: cabe em i32 (|−32768 · 65535| < 2^31).
static inline u32 jpeg_dequantize(const i16 *coef, const u16 *quant, u32 index)
{
    return (u32) ((i32) coef[index] * (i32) quant[index]);
}

// Bloco sem nenhum AC: todas as amostras valem o DC (exatamente o que as duas passadas dariam).
static bool jpeg_idct_dc_only(const i16 coef[static 64], const u16 quant[static 64], u8 *out,
                              u32 stride, u32 size)
{
    u32 any = 0;
    for (u32 i = 1; i < 64; i++) {
        any |= (u16) coef[i];
    }
    if (any != 0) {
        return false;
    }
    u8 sample = jpeg_idct_sample(
        jpeg_descale(jpeg_dequantize(coef, quant, 0) << JPEG_PASS1_BITS, JPEG_PASS1_BITS + 3));
    for (u32 y = 0; y < size; y++) {
        memset(out + (u64) y * stride, sample, size);
    }
    return true;
}

// ---- 8×8 ---------------------------------------------------------------------------------------

// IDCT de 8 pontos (figura 8 do Loeffler, Ligtenberg e Moschytz, como no jidctint.c) em 8
// vetores de uma vez: in[k * 8 + i] é o termo k do vetor i, e out[n * 8 + i], a amostra n dele,
// ainda sem a divisão final (que muda de uma passada para a outra). Sem o `restrict`, o GCC em
// -O2 não vetoriza o laço (precisaria conferir a sobreposição): 1,7× mais lento.
static void jpeg_idct8_pass(const u32 in[restrict static 64], u32 out[restrict static 64])
{
    for (u32 i = 0; i < 8; i++) {
        // Parte par: a rotação é sqrt(2)·c(−6).
        u32 z1 = (in[16 + i] + in[48 + i]) * JPEG_FIX_0_541196100;
        u32 tmp2 = z1 - in[48 + i] * JPEG_FIX_1_847759065;
        u32 tmp3 = z1 + in[16 + i] * JPEG_FIX_0_765366865;
        u32 tmp0 = (in[i] + in[32 + i]) << JPEG_CONST_BITS;
        u32 tmp1 = (in[i] - in[32 + i]) << JPEG_CONST_BITS;
        u32 tmp10 = tmp0 + tmp3;
        u32 tmp13 = tmp0 - tmp3;
        u32 tmp11 = tmp1 + tmp2;
        u32 tmp12 = tmp1 - tmp2;

        // Parte ímpar.
        u32 in1 = in[8 + i];
        u32 in3 = in[24 + i];
        u32 in5 = in[40 + i];
        u32 in7 = in[56 + i];
        u32 z3 = in7 + in3;
        u32 z4 = in5 + in1;
        u32 z5 = (z3 + z4) * JPEG_FIX_1_175875602;
        z1 = 0u - (in7 + in1) * JPEG_FIX_0_899976223;
        u32 z2 = 0u - (in5 + in3) * JPEG_FIX_2_562915447;
        z3 = z5 - z3 * JPEG_FIX_1_961570560;
        z4 = z5 - z4 * JPEG_FIX_0_390180644;
        tmp0 = in7 * JPEG_FIX_0_298631336 + z1 + z3;
        tmp1 = in5 * JPEG_FIX_2_053119869 + z2 + z4;
        tmp2 = in3 * JPEG_FIX_3_072711026 + z2 + z3;
        tmp3 = in1 * JPEG_FIX_1_501321110 + z1 + z4;

        out[i] = tmp10 + tmp3;
        out[8 + i] = tmp11 + tmp2;
        out[16 + i] = tmp12 + tmp1;
        out[24 + i] = tmp13 + tmp0;
        out[32 + i] = tmp13 - tmp0;
        out[40 + i] = tmp12 - tmp1;
        out[48 + i] = tmp11 - tmp2;
        out[56 + i] = tmp10 - tmp3;
    }
}

static void jpeg_idct_8x8(const i16 coef[static 64], const u16 quant[static 64], u8 *out,
                          u32 stride)
{
    if (jpeg_idct_dc_only(coef, quant, out, stride, 8)) {
        return;
    }
    // Colunas: a[k * 8 + c] é o termo k da coluna c, e b[r * 8 + c], a linha r dela. Para as
    // linhas, a transposta: a[k * 8 + r] é o termo k da linha r, e b[x * 8 + r], a amostra x.
    u32 a[64];
    u32 b[64];
    for (u32 i = 0; i < 64; i++) {
        a[i] = jpeg_dequantize(coef, quant, i);
    }
    jpeg_idct8_pass(a, b);
    for (u32 r = 0; r < 8; r++) {
        for (u32 c = 0; c < 8; c++) {
            a[c * 8 + r] = (u32) jpeg_descale(b[r * 8 + c], JPEG_CONST_BITS - JPEG_PASS1_BITS);
        }
    }
    jpeg_idct8_pass(a, b);
    for (u32 r = 0; r < 8; r++) {
        u8 *line = out + (u64) r * stride;
        for (u32 x = 0; x < 8; x++) {
            line[x] =
                jpeg_idct_sample(jpeg_descale(b[x * 8 + r], JPEG_CONST_BITS + JPEG_PASS1_BITS + 3));
        }
    }
}

// ---- 4×4 (redução 1/2) -------------------------------------------------------------------------

// As 4 saídas são outer_even ± outer_odd (0 e 3) e inner_even ± inner_odd (1 e 2). O termo 4
// não contribui para elas.
typedef struct JPEG_Idct4 {
    u32 outer_even;
    u32 outer_odd;
    u32 inner_even;
    u32 inner_odd;
} JPEG_Idct4;

static inline JPEG_Idct4 jpeg_idct4_1d(u32 in0, u32 in1, u32 in2, u32 in3, u32 in5, u32 in6,
                                       u32 in7)
{
    u32 tmp0 = in0 << (JPEG_CONST_BITS + 1);
    u32 tmp2 = in2 * JPEG_FIX_1_847759065 - in6 * JPEG_FIX_0_765366865;
    return (JPEG_Idct4) {
        .outer_even = tmp0 + tmp2,
        .outer_odd = in3 * JPEG_FIX_0_899976223 + in1 * JPEG_FIX_2_562915447 -
                     in7 * JPEG_FIX_0_509795579 - in5 * JPEG_FIX_0_601344887,
        .inner_even = tmp0 - tmp2,
        .inner_odd = in5 * JPEG_FIX_1_451774981 + in1 * JPEG_FIX_1_061594337 -
                     in7 * JPEG_FIX_0_211164243 - in3 * JPEG_FIX_2_172734803,
    };
}

static void jpeg_idct_4x4(const i16 coef[static 64], const u16 quant[static 64], u8 *out,
                          u32 stride)
{
    if (jpeg_idct_dc_only(coef, quant, out, stride, 4)) {
        return;
    }
    u32 work[8 * 4]; // transposto: work[c * 4 + r]; a coluna 4 sai mas não é usada
    for (u32 c = 0; c < 8; c++) {
        JPEG_Idct4 col = jpeg_idct4_1d(
            jpeg_dequantize(coef, quant, c), jpeg_dequantize(coef, quant, 8 + c),
            jpeg_dequantize(coef, quant, 16 + c), jpeg_dequantize(coef, quant, 24 + c),
            jpeg_dequantize(coef, quant, 40 + c), jpeg_dequantize(coef, quant, 48 + c),
            jpeg_dequantize(coef, quant, 56 + c));
        const u32 shift = JPEG_CONST_BITS - JPEG_PASS1_BITS + 1;
        work[c * 4 + 0] = (u32) jpeg_descale(col.outer_even + col.outer_odd, shift);
        work[c * 4 + 1] = (u32) jpeg_descale(col.inner_even + col.inner_odd, shift);
        work[c * 4 + 2] = (u32) jpeg_descale(col.inner_even - col.inner_odd, shift);
        work[c * 4 + 3] = (u32) jpeg_descale(col.outer_even - col.outer_odd, shift);
    }
    for (u32 r = 0; r < 4; r++) {
        JPEG_Idct4 row = jpeg_idct4_1d(work[r], work[4 + r], work[8 + r], work[12 + r],
                                       work[20 + r], work[24 + r], work[28 + r]);
        const u32 shift = JPEG_CONST_BITS + JPEG_PASS1_BITS + 3 + 1;
        u8 *line = out + (u64) r * stride;
        line[0] = jpeg_idct_sample(jpeg_descale(row.outer_even + row.outer_odd, shift));
        line[1] = jpeg_idct_sample(jpeg_descale(row.inner_even + row.inner_odd, shift));
        line[2] = jpeg_idct_sample(jpeg_descale(row.inner_even - row.inner_odd, shift));
        line[3] = jpeg_idct_sample(jpeg_descale(row.outer_even - row.outer_odd, shift));
    }
}

// ---- 2×2 (redução 1/4) e 1×1 (redução 1/8) ------------------------------------------------------

// Termo ímpar da IDCT de 2 pontos; os pares acima de 0 não contribuem.
static inline u32 jpeg_idct2_odd(u32 in1, u32 in3, u32 in5, u32 in7)
{
    return in5 * JPEG_FIX_0_850430095 + in1 * JPEG_FIX_3_624509785 - in7 * JPEG_FIX_0_720959822 -
           in3 * JPEG_FIX_1_272758580;
}

static void jpeg_idct_2x2(const i16 coef[static 64], const u16 quant[static 64], u8 *out,
                          u32 stride)
{
    if (jpeg_idct_dc_only(coef, quant, out, stride, 2)) {
        return;
    }
    u32 work[8 * 2]; // transposto: work[c * 2 + r]; as colunas 2, 4 e 6 saem mas não são usadas
    for (u32 c = 0; c < 8; c++) {
        u32 even = jpeg_dequantize(coef, quant, c) << (JPEG_CONST_BITS + 2);
        u32 odd = jpeg_idct2_odd(
            jpeg_dequantize(coef, quant, 8 + c), jpeg_dequantize(coef, quant, 24 + c),
            jpeg_dequantize(coef, quant, 40 + c), jpeg_dequantize(coef, quant, 56 + c));
        const u32 shift = JPEG_CONST_BITS - JPEG_PASS1_BITS + 2;
        work[c * 2 + 0] = (u32) jpeg_descale(even + odd, shift);
        work[c * 2 + 1] = (u32) jpeg_descale(even - odd, shift);
    }
    for (u32 r = 0; r < 2; r++) {
        u32 even = work[r] << (JPEG_CONST_BITS + 2);
        u32 odd = jpeg_idct2_odd(work[2 + r], work[6 + r], work[10 + r], work[14 + r]);
        const u32 shift = JPEG_CONST_BITS + JPEG_PASS1_BITS + 3 + 2;
        u8 *line = out + (u64) r * stride;
        line[0] = jpeg_idct_sample(jpeg_descale(even + odd, shift));
        line[1] = jpeg_idct_sample(jpeg_descale(even - odd, shift));
    }
}

static void jpeg_idct_1x1(const i16 coef[static 64], const u16 quant[static 64], u8 *out,
                          [[maybe_unused]] u32 stride)
{
    // A média do bloco: um oitavo do DC.
    out[0] = jpeg_idct_sample(jpeg_descale(jpeg_dequantize(coef, quant, 0), 3));
}
