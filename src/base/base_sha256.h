// base_sha256.h — SHA-256 (FIPS 180-4): o resumo de 32 bytes que identifica um conteúdo. Serve para
// guardar um arquivo pelo que ele é, e não pelo nome que tinha (o PDF de um pedido de análise fica
// em arquivos/editais/<resumo>.pdf, brain/API/banco-de-dados.md, "Os pedidos"), e para conferir que
// uma cópia chegou inteira.
//
// Pode ser alimentado aos pedaços (um arquivo lido em blocos): sha256_begin, sha256_update quantas
// vezes for preciso e sha256_end. sha256_digest faz tudo de uma vez.

#ifndef BASE_SHA256_H
#define BASE_SHA256_H

#define SHA256_DIGEST_BYTES 32u
#define SHA256_HEX_BYTES    64u // o resumo em hexadecimal minúsculo

typedef struct Sha256 {
    u32 state[8];
    u64 length;   // bytes já recebidos
    u8 block[64]; // o bloco em montagem
    u32 used;     // bytes ocupados em block
} Sha256;

void sha256_begin(Sha256 *sha);
void sha256_update(Sha256 *sha, const void *data, u64 size);
// Termina o resumo em `digest`; depois disso, `sha` só serve de novo após sha256_begin.
void sha256_end(Sha256 *sha, u8 digest[SHA256_DIGEST_BYTES]);

void sha256_digest(Str8 data, u8 digest[SHA256_DIGEST_BYTES]);

// Os 64 dígitos hexadecimais minúsculos do resumo, na arena (com '\0' depois, fora do tamanho).
[[nodiscard]] Str8 sha256_hex(Arena *arena, const u8 digest[SHA256_DIGEST_BYTES]);

#endif // BASE_SHA256_H
