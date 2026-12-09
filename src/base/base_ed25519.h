// base_ed25519.h — a verificação de assinaturas Ed25519 (RFC 8032, a pura, sem contexto): o
// atualizador confere com ela que um release foi publicado pelo dono do MentorIA (a chave
// pública dele vai no programa; a privada fica com ele, fora do repositório).
//
// Só a verificação: quem assina é o build, pelo openssl (docs/versoes.md, "A assinatura"). Os dados
// são públicos (a mensagem, a assinatura, a chave), então nada aqui precisa de tempo constante.
//
// Recusa o que a RFC manda recusar: o S fora de [0, L), a chave ou o R com o y fora de [0, p) e o
// ponto que não está na curva.

#ifndef BASE_ED25519_H
#define BASE_ED25519_H

#define ED25519_KEY_BYTES       32u
#define ED25519_SIGNATURE_BYTES 64u

// true se `signature` é a assinatura de `message` pela chave pública `key`.
[[nodiscard]] bool ed25519_verify(const u8 signature[ED25519_SIGNATURE_BYTES], Str8 message,
                                  const u8 key[ED25519_KEY_BYTES]);

#endif // BASE_ED25519_H
