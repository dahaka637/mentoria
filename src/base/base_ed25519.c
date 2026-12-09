// base_ed25519.c — a verificação Ed25519 (ver base_ed25519.h), na forma da TweetNaCl: um elemento
// do corpo de p = 2^255 − 19 em 16 pedaços de 16 bits com sinal (i64, folga para somar sem
// propagar), os pontos em coordenadas estendidas (X, Y, Z, T) e a multiplicação por escalar bit a
// bit. As contas com sinal não usam deslocamento nem máscara (a divisão arredondada para baixo faz
// o papel do deslocamento aritmético): nada depende do que o C deixa a cargo do compilador.

typedef i64 Ed_Fe[16];

// d = −121665/121666, 2d, o ponto base (x, y) e √−1, em pedaços de 16 bits (do menos
// significativo).
static const Ed_Fe ED_D = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
                           0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
static const Ed_Fe ED_D2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
                            0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
static const Ed_Fe ED_X = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
                           0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
static const Ed_Fe ED_Y = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
                           0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};
static const Ed_Fe ED_SQRT_M1 = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
                                 0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};
static const Ed_Fe ED_ZERO = {0};
static const Ed_Fe ED_ONE = {1};

// A ordem do grupo, L = 2^252 + 27742317777372353535851937790883648493, em bytes (do menos
// significativo).
static const i64 ED_L[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                             0xa2, 0xde, 0xf9, 0xde, 0x14, 0,    0,    0,    0,    0,    0,
                             0,    0,    0,    0,    0,    0,    0,    0,    0,    0x10};

// v / d arredondado para baixo (d > 0): o deslocamento aritmético, sem depender do compilador.
static inline i64 ed_floor_div(i64 v, i64 d)
{
    i64 q = v / d;
    return (v % d != 0 && v < 0) ? q - 1 : q;
}

static void ed_copy(Ed_Fe o, const Ed_Fe a) { memcpy(o, a, sizeof(Ed_Fe)); }

// Leva cada pedaço a [0, 2^16), o transbordo do último volta ao primeiro vezes 38 (2^256 ≡ 38).
static void ed_carry(Ed_Fe o)
{
    for (u32 i = 0; i < 16; i++) {
        o[i] += 65536;
        i64 c = ed_floor_div(o[i], 65536);
        if (i < 15) {
            o[i + 1] += c - 1;
        } else {
            o[0] += 38 * (c - 1);
        }
        o[i] -= c * 65536;
    }
}

// Os 32 bytes do elemento, reduzido de vez a [0, p).
static void ed_fe_pack(u8 out[32], const Ed_Fe n)
{
    Ed_Fe t;
    ed_copy(t, n);
    ed_carry(t);
    ed_carry(t);
    ed_carry(t);
    for (u32 pass = 0; pass < 2; pass++) {
        // m = t − p, pedaço a pedaço com o empréstimo; sem empréstimo no fim, t ≥ p e fica m.
        Ed_Fe m;
        m[0] = t[0] - 0xffed;
        for (u32 i = 1; i < 15; i++) {
            i64 borrow = m[i - 1] < 0 ? 1 : 0;
            m[i] = t[i] - 0xffff - borrow;
            m[i - 1] += borrow * 65536;
        }
        i64 borrow = m[14] < 0 ? 1 : 0;
        m[15] = t[15] - 0x7fff - borrow;
        m[14] += borrow * 65536;
        if (m[15] >= 0) {
            ed_copy(t, m);
        }
    }
    for (u64 i = 0; i < 16; i++) {
        u64 v = (u64) t[i];
        out[2u * i] = (u8) (v & 0xffu);
        out[2u * i + 1u] = (u8) (v >> 8u);
    }
}

// O elemento dos 32 bytes (o bit de cima, que é o sinal do x num ponto, fica de fora).
static void ed_fe_unpack(Ed_Fe o, const u8 n[32])
{
    for (u64 i = 0; i < 16; i++) {
        o[i] = (i64) ((u32) n[2u * i] | (u32) n[2u * i + 1u] << 8u);
    }
    o[15] %= 32768;
}

static bool ed_fe_equal(const Ed_Fe a, const Ed_Fe b)
{
    u8 x[32];
    u8 y[32];
    ed_fe_pack(x, a);
    ed_fe_pack(y, b);
    return memcmp(x, y, 32) == 0;
}

// O bit mais baixo do elemento reduzido (o "sinal" do x).
static u32 ed_fe_parity(const Ed_Fe a)
{
    u8 x[32];
    ed_fe_pack(x, a);
    return x[0] & 1u;
}

static void ed_fe_add(Ed_Fe o, const Ed_Fe a, const Ed_Fe b)
{
    for (u32 i = 0; i < 16; i++) {
        o[i] = a[i] + b[i];
    }
}

static void ed_fe_sub(Ed_Fe o, const Ed_Fe a, const Ed_Fe b)
{
    for (u32 i = 0; i < 16; i++) {
        o[i] = a[i] - b[i];
    }
}

static void ed_fe_mul(Ed_Fe o, const Ed_Fe a, const Ed_Fe b)
{
    i64 t[31] = {0};
    for (u32 i = 0; i < 16; i++) {
        for (u32 j = 0; j < 16; j++) {
            t[i + j] += a[i] * b[j];
        }
    }
    for (u32 i = 0; i < 15; i++) {
        t[i] += 38 * t[i + 16];
    }
    for (u32 i = 0; i < 16; i++) {
        o[i] = t[i];
    }
    ed_carry(o);
    ed_carry(o);
}

static void ed_fe_square(Ed_Fe o, const Ed_Fe a) { ed_fe_mul(o, a, a); }

// a^(p − 2): o inverso.
static void ed_fe_invert(Ed_Fe o, const Ed_Fe a)
{
    Ed_Fe c;
    ed_copy(c, a);
    for (i32 k = 253; k >= 0; k--) {
        ed_fe_square(c, c);
        if (k != 2 && k != 4) {
            ed_fe_mul(c, c, a);
        }
    }
    ed_copy(o, c);
}

// a^((p − 5) / 8) = a^(2^252 − 3): a raiz quadrada da descompressão.
static void ed_fe_pow2523(Ed_Fe o, const Ed_Fe a)
{
    Ed_Fe c;
    ed_copy(c, a);
    for (i32 k = 250; k >= 0; k--) {
        ed_fe_square(c, c);
        if (k != 1) {
            ed_fe_mul(c, c, a);
        }
    }
    ed_copy(o, c);
}

// p += q (as fórmulas unificadas de Edwards torcida, coordenadas estendidas).
static void ed_point_add(Ed_Fe p[4], Ed_Fe q[4])
{
    Ed_Fe a, b, c, d, t, e, f, g, h;
    ed_fe_sub(a, p[1], p[0]);
    ed_fe_sub(t, q[1], q[0]);
    ed_fe_mul(a, a, t);
    ed_fe_add(b, p[0], p[1]);
    ed_fe_add(t, q[0], q[1]);
    ed_fe_mul(b, b, t);
    ed_fe_mul(c, p[3], q[3]);
    ed_fe_mul(c, c, ED_D2);
    ed_fe_mul(d, p[2], q[2]);
    ed_fe_add(d, d, d);
    ed_fe_sub(e, b, a);
    ed_fe_sub(f, d, c);
    ed_fe_add(g, d, c);
    ed_fe_add(h, b, a);
    ed_fe_mul(p[0], e, f);
    ed_fe_mul(p[1], h, g);
    ed_fe_mul(p[2], g, f);
    ed_fe_mul(p[3], e, h);
}

static void ed_point_swap(Ed_Fe p[4], Ed_Fe q[4], u32 bit)
{
    if (bit == 0) {
        return;
    }
    for (u32 i = 0; i < 4; i++) {
        Ed_Fe t;
        ed_copy(t, p[i]);
        ed_copy(p[i], q[i]);
        ed_copy(q[i], t);
    }
}

// Os 32 bytes do ponto: o y, com o sinal do x no bit de cima.
static void ed_point_pack(u8 out[32], Ed_Fe p[4])
{
    Ed_Fe zi, tx, ty;
    ed_fe_invert(zi, p[2]);
    ed_fe_mul(tx, p[0], zi);
    ed_fe_mul(ty, p[1], zi);
    ed_fe_pack(out, ty);
    out[31] = (u8) (out[31] ^ (ed_fe_parity(tx) << 7u));
}

// p = s·q (s em 32 bytes, do menos significativo); q é usado como acumulador.
static void ed_scalar_mult(Ed_Fe p[4], Ed_Fe q[4], const u8 s[32])
{
    ed_copy(p[0], ED_ZERO);
    ed_copy(p[1], ED_ONE);
    ed_copy(p[2], ED_ONE);
    ed_copy(p[3], ED_ZERO);
    for (i32 i = 255; i >= 0; i--) {
        u32 bit = (u32) (s[i / 8] >> (u32) (i % 8)) & 1u;
        ed_point_swap(p, q, bit);
        ed_point_add(q, p);
        ed_point_add(p, p);
        ed_point_swap(p, q, bit);
    }
}

// p = s·B.
static void ed_scalar_base(Ed_Fe p[4], const u8 s[32])
{
    Ed_Fe q[4];
    ed_copy(q[0], ED_X);
    ed_copy(q[1], ED_Y);
    ed_copy(q[2], ED_ONE);
    ed_fe_mul(q[3], ED_X, ED_Y);
    ed_scalar_mult(p, q, s);
}

// x (64 pedaços de 8 bits com sinal) módulo L, em r (32 bytes).
static void ed_mod_l(u8 r[32], i64 x[64])
{
    for (i32 i = 63; i >= 32; i--) {
        i64 carry = 0;
        i32 j = i - 32;
        for (; j < i - 12; j++) {
            x[j] += carry - 16 * x[i] * ED_L[j - (i - 32)];
            carry = ed_floor_div(x[j] + 128, 256);
            x[j] -= carry * 256;
        }
        x[j] += carry;
        x[i] = 0;
    }
    i64 carry = 0;
    for (u32 j = 0; j < 32; j++) {
        x[j] += carry - ed_floor_div(x[31], 16) * ED_L[j];
        carry = ed_floor_div(x[j], 256);
        x[j] -= carry * 256;
    }
    for (u32 j = 0; j < 32; j++) {
        x[j] -= carry * ED_L[j];
    }
    for (u32 i = 0; i < 32; i++) {
        i64 high = ed_floor_div(x[i], 256);
        x[i + 1] += high;
        r[i] = (u8) (x[i] - high * 256);
    }
}

// Os 64 bytes de um resumo SHA-512 módulo L.
static void ed_reduce(u8 out[32], const u8 digest[64])
{
    i64 x[64];
    for (u32 i = 0; i < 64; i++) {
        x[i] = digest[i];
    }
    ed_mod_l(out, x);
}

// O S da assinatura (32 bytes) está em [0, L)?
static bool ed_scalar_canonical(const u8 s[32])
{
    for (i32 i = 31; i >= 0; i--) {
        if ((i64) s[i] != ED_L[i]) {
            return (i64) s[i] < ED_L[i];
        }
    }
    return false; // igual a L
}

// O ponto −A da chave (os 32 bytes do y e o sinal do x), conferido: o y em [0, p), um x que existe
// (a curva) e o x = 0 só com o sinal 0.
static bool ed_point_unpack_negated(Ed_Fe r[4], const u8 key[32])
{
    Ed_Fe t, chk, num, den, den2, den4, den6;
    ed_copy(r[2], ED_ONE);
    ed_fe_unpack(r[1], key);
    u8 canonical[32];
    ed_fe_pack(canonical, r[1]);
    if (memcmp(canonical, key, 31) != 0 || canonical[31] != (key[31] & 0x7fu)) {
        return false; // o y não estava reduzido
    }
    ed_fe_square(num, r[1]);
    ed_fe_mul(den, num, ED_D);
    ed_fe_sub(num, num, r[2]); // y² − 1
    ed_fe_add(den, r[2], den); // d·y² + 1
    ed_fe_square(den2, den);
    ed_fe_square(den4, den2);
    ed_fe_mul(den6, den4, den2);
    ed_fe_mul(t, den6, num);
    ed_fe_mul(t, t, den);
    ed_fe_pow2523(t, t);
    ed_fe_mul(t, t, num);
    ed_fe_mul(t, t, den);
    ed_fe_mul(t, t, den);
    ed_fe_mul(r[0], t, den);
    ed_fe_square(chk, r[0]);
    ed_fe_mul(chk, chk, den);
    if (!ed_fe_equal(chk, num)) {
        ed_fe_mul(r[0], r[0], ED_SQRT_M1);
    }
    ed_fe_square(chk, r[0]);
    ed_fe_mul(chk, chk, den);
    if (!ed_fe_equal(chk, num)) {
        return false; // não há x: o ponto não está na curva
    }
    u32 sign = (u32) key[31] >> 7u;
    if (ed_fe_equal(r[0], ED_ZERO) && sign == 1) {
        return false;
    }
    if (ed_fe_parity(r[0]) == sign) {
        ed_fe_sub(r[0], ED_ZERO, r[0]); // o negativo: −A
    }
    ed_fe_mul(r[3], r[0], r[1]);
    return true;
}

bool ed25519_verify(const u8 signature[ED25519_SIGNATURE_BYTES], Str8 message,
                    const u8 key[ED25519_KEY_BYTES])
{
    ASSERT(signature != nullptr && key != nullptr && (message.data != nullptr || message.len == 0));
    const u8 *r_bytes = signature;
    const u8 *s_bytes = signature + 32;
    if (!ed_scalar_canonical(s_bytes)) {
        return false;
    }
    Ed_Fe minus_a[4];
    if (!ed_point_unpack_negated(minus_a, key)) {
        return false;
    }
    // h = SHA-512(R ‖ A ‖ M) mod L; a assinatura vale se S·B − h·A codifica R.
    Sha512 sha;
    sha512_begin(&sha);
    sha512_update(&sha, r_bytes, 32);
    sha512_update(&sha, key, 32);
    sha512_update(&sha, message.data, message.len);
    u8 digest[SHA512_DIGEST_BYTES];
    sha512_end(&sha, digest);
    u8 h[32];
    ed_reduce(h, digest);
    Ed_Fe p[4];
    ed_scalar_mult(p, minus_a, h);
    Ed_Fe sb[4];
    ed_scalar_base(sb, s_bytes);
    ed_point_add(p, sb);
    u8 encoded[32];
    ed_point_pack(encoded, p);
    return memcmp(encoded, r_bytes, 32) == 0;
}
