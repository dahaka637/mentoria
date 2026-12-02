// base_sha256.c — SHA-256 de FIPS 180-4 (ver base_sha256.h), em C puro: bloco de 64 bytes, 64
// rodadas, o comprimento em bits no fim.

static const u32 SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

static inline u32 sha256_rotr(u32 x, u32 n) { return (x >> n) | (x << (32u - n)); }

// Uma rodada de compressão sobre o bloco de 64 bytes.
static void sha256_block(u32 state[8], const u8 block[64])
{
    u32 w[64];
    for (u32 i = 0; i < 16; i++) {
        const u8 *p = block + (u64) i * 4u;
        w[i] = (u32) p[0] << 24u | (u32) p[1] << 16u | (u32) p[2] << 8u | (u32) p[3];
    }
    for (u32 i = 16; i < 64; i++) {
        u32 s0 = sha256_rotr(w[i - 15], 7) ^ sha256_rotr(w[i - 15], 18) ^ (w[i - 15] >> 3u);
        u32 s1 = sha256_rotr(w[i - 2], 17) ^ sha256_rotr(w[i - 2], 19) ^ (w[i - 2] >> 10u);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u32 a = state[0], b = state[1], c = state[2], d = state[3];
    u32 e = state[4], f = state[5], g = state[6], h = state[7];
    for (u32 i = 0; i < 64; i++) {
        u32 s1 = sha256_rotr(e, 6) ^ sha256_rotr(e, 11) ^ sha256_rotr(e, 25);
        u32 ch = (e & f) ^ (~e & g);
        u32 t1 = h + s1 + ch + SHA256_K[i] + w[i];
        u32 s0 = sha256_rotr(a, 2) ^ sha256_rotr(a, 13) ^ sha256_rotr(a, 22);
        u32 maj = (a & b) ^ (a & c) ^ (b & c);
        u32 t2 = s0 + maj;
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

void sha256_begin(Sha256 *sha)
{
    ASSERT(sha != nullptr);
    static const u32 initial[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                   0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    *sha = (Sha256) {};
    memcpy(sha->state, initial, sizeof(initial));
}

void sha256_update(Sha256 *sha, const void *data, u64 size)
{
    ASSERT(sha != nullptr && (data != nullptr || size == 0) && sha->used < 64);
    const u8 *bytes = data;
    sha->length += size;
    while (size > 0) {
        u64 take = MIN(size, (u64) (64u - sha->used));
        memcpy(sha->block + sha->used, bytes, take);
        sha->used += (u32) take;
        bytes += take;
        size -= take;
        if (sha->used == 64) {
            sha256_block(sha->state, sha->block);
            sha->used = 0;
        }
    }
}

void sha256_end(Sha256 *sha, u8 digest[SHA256_DIGEST_BYTES])
{
    ASSERT(sha != nullptr && digest != nullptr && sha->used < 64);
    // O comprimento em bits (os bytes nunca chegam a 2^61: é o limite do formato).
    ASSERT(sha->length < ((u64) 1 << 61u));
    u64 bits = sha->length * 8u;
    // O bit 1 depois da mensagem, zeros até sobrarem 8 bytes no bloco e o comprimento neles.
    sha->block[sha->used++] = 0x80;
    if (sha->used > 56) {
        memset(sha->block + sha->used, 0, 64u - sha->used);
        sha256_block(sha->state, sha->block);
        sha->used = 0;
    }
    memset(sha->block + sha->used, 0, 56u - sha->used);
    for (u32 i = 0; i < 8; i++) {
        sha->block[56 + i] = (u8) (bits >> (56u - 8u * i));
    }
    sha256_block(sha->state, sha->block);
    for (u32 i = 0; i < 8; i++) {
        digest[4 * i + 0] = (u8) (sha->state[i] >> 24u);
        digest[4 * i + 1] = (u8) (sha->state[i] >> 16u);
        digest[4 * i + 2] = (u8) (sha->state[i] >> 8u);
        digest[4 * i + 3] = (u8) sha->state[i];
    }
    sha->used = 0;
}

void sha256_digest(Str8 data, u8 digest[SHA256_DIGEST_BYTES])
{
    Sha256 sha;
    sha256_begin(&sha);
    sha256_update(&sha, data.data, data.len);
    sha256_end(&sha, digest);
}

Str8 sha256_hex(Arena *arena, const u8 digest[SHA256_DIGEST_BYTES])
{
    ASSERT(arena != nullptr && digest != nullptr);
    static const char digits[] = "0123456789abcdef";
    u8 *text = PUSH_ARRAY_NO_ZERO(arena, u8, SHA256_HEX_BYTES + 1);
    for (u32 i = 0; i < SHA256_DIGEST_BYTES; i++) {
        text[(u64) i * 2u] = (u8) digits[digest[i] >> 4u];
        text[(u64) i * 2u + 1u] = (u8) digits[digest[i] & 0xFu];
    }
    text[SHA256_HEX_BYTES] = 0;
    return str8(text, SHA256_HEX_BYTES);
}
