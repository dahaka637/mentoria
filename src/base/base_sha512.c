// base_sha512.c — SHA-512 de FIPS 180-4 (ver base_sha512.h), em C puro: bloco de 128 bytes, 80
// rodadas, o comprimento em bits (128) no fim. As constantes são as da norma: os 64 primeiros bits
// das partes fracionárias das raízes cúbicas dos 80 primeiros primos (e, no estado inicial, das
// raízes quadradas dos 8 primeiros).

static const u64 SHA512_K[80] = {
    0x428a2f98d728ae22ull, 0x7137449123ef65cdull, 0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
    0x3956c25bf348b538ull, 0x59f111f1b605d019ull, 0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
    0xd807aa98a3030242ull, 0x12835b0145706fbeull, 0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
    0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull, 0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
    0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull, 0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
    0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull, 0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
    0x983e5152ee66dfabull, 0xa831c66d2db43210ull, 0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
    0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull, 0x06ca6351e003826full, 0x142929670a0e6e70ull,
    0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull, 0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
    0x650a73548baf63deull, 0x766a0abb3c77b2a8ull, 0x81c2c92e47edaee6ull, 0x92722c851482353bull,
    0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull, 0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
    0xd192e819d6ef5218ull, 0xd69906245565a910ull, 0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
    0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull, 0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
    0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull, 0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
    0x748f82ee5defb2fcull, 0x78a5636f43172f60ull, 0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
    0x90befffa23631e28ull, 0xa4506cebde82bde9ull, 0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
    0xca273eceea26619cull, 0xd186b8c721c0c207ull, 0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
    0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull, 0x113f9804bef90daeull, 0x1b710b35131c471bull,
    0x28db77f523047d84ull, 0x32caab7b40c72493ull, 0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
    0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull, 0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull,
};

static inline u64 sha512_rotr(u64 x, u32 n) { return (x >> n) | (x << (64u - n)); }

// Uma rodada de compressão sobre o bloco de 128 bytes.
static void sha512_block(u64 state[8], const u8 block[128])
{
    u64 w[80];
    for (u32 i = 0; i < 16; i++) {
        const u8 *p = block + (u64) i * 8u;
        u64 v = 0;
        for (u32 k = 0; k < 8; k++) {
            v = v << 8u | p[k];
        }
        w[i] = v;
    }
    for (u32 i = 16; i < 80; i++) {
        u64 s0 = sha512_rotr(w[i - 15], 1) ^ sha512_rotr(w[i - 15], 8) ^ (w[i - 15] >> 7u);
        u64 s1 = sha512_rotr(w[i - 2], 19) ^ sha512_rotr(w[i - 2], 61) ^ (w[i - 2] >> 6u);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u64 a = state[0], b = state[1], c = state[2], d = state[3];
    u64 e = state[4], f = state[5], g = state[6], h = state[7];
    for (u32 i = 0; i < 80; i++) {
        u64 s1 = sha512_rotr(e, 14) ^ sha512_rotr(e, 18) ^ sha512_rotr(e, 41);
        u64 ch = (e & f) ^ (~e & g);
        u64 t1 = h + s1 + ch + SHA512_K[i] + w[i];
        u64 s0 = sha512_rotr(a, 28) ^ sha512_rotr(a, 34) ^ sha512_rotr(a, 39);
        u64 maj = (a & b) ^ (a & c) ^ (b & c);
        u64 t2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

void sha512_begin(Sha512 *sha)
{
    ASSERT(sha != nullptr);
    static const u64 initial[8] = {
        0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull, 0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
        0x510e527fade682d1ull, 0x9b05688c2b3e6c1full, 0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull};
    *sha = (Sha512) {};
    memcpy(sha->state, initial, sizeof(initial));
}

void sha512_update(Sha512 *sha, const void *data, u64 size)
{
    ASSERT(sha != nullptr && (data != nullptr || size == 0) && sha->used < 128);
    const u8 *bytes = data;
    sha->length += size;
    while (size > 0) {
        u64 take = MIN(size, (u64) (128u - sha->used));
        memcpy(sha->block + sha->used, bytes, take);
        sha->used += (u32) take;
        bytes += take;
        size -= take;
        if (sha->used == 128) {
            sha512_block(sha->state, sha->block);
            sha->used = 0;
        }
    }
}

void sha512_end(Sha512 *sha, u8 digest[SHA512_DIGEST_BYTES])
{
    ASSERT(sha != nullptr && digest != nullptr && sha->used < 128);
    // O comprimento em bits num campo de 128 (os bytes nunca chegam a 2^61: os 64 de cima são 0).
    ASSERT(sha->length < ((u64) 1 << 61u));
    u64 bits = sha->length * 8u;
    // O bit 1 depois da mensagem, zeros até sobrarem 16 bytes no bloco e o comprimento neles.
    sha->block[sha->used++] = 0x80;
    if (sha->used > 112) {
        memset(sha->block + sha->used, 0, 128u - sha->used);
        sha512_block(sha->state, sha->block);
        sha->used = 0;
    }
    memset(sha->block + sha->used, 0, 120u - sha->used);
    for (u32 i = 0; i < 8; i++) {
        sha->block[120 + i] = (u8) (bits >> (56u - 8u * i));
    }
    sha512_block(sha->state, sha->block);
    for (u32 i = 0; i < 8; i++) {
        for (u32 k = 0; k < 8; k++) {
            digest[8 * i + k] = (u8) (sha->state[i] >> (56u - 8u * k));
        }
    }
    sha->used = 0;
}

void sha512_digest(Str8 data, u8 digest[SHA512_DIGEST_BYTES])
{
    Sha512 sha;
    sha512_begin(&sha);
    sha512_update(&sha, data.data, data.len);
    sha512_end(&sha, digest);
}
