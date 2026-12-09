// base_sha512.h — SHA-512 (FIPS 180-4): o resumo de 64 bytes. Serve à assinatura Ed25519
// (base_ed25519.h), que o usa por dentro.
//
// Pode ser alimentado aos pedaços: sha512_begin, sha512_update quantas vezes for preciso e
// sha512_end. sha512_digest faz tudo de uma vez.

#ifndef BASE_SHA512_H
#define BASE_SHA512_H

#define SHA512_DIGEST_BYTES 64u

typedef struct Sha512 {
    u64 state[8];
    u64 length;    // bytes já recebidos
    u8 block[128]; // o bloco em montagem
    u32 used;      // bytes ocupados em block
} Sha512;

void sha512_begin(Sha512 *sha);
void sha512_update(Sha512 *sha, const void *data, u64 size);
// Termina o resumo em `digest`; depois disso, `sha` só serve de novo após sha512_begin.
void sha512_end(Sha512 *sha, u8 digest[SHA512_DIGEST_BYTES]);

void sha512_digest(Str8 data, u8 digest[SHA512_DIGEST_BYTES]);

#endif // BASE_SHA512_H
