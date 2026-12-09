// atualizacao_chaves.inc — as chaves públicas Ed25519 em que o programa confia para atualizar
// sozinho (docs/versoes.md, "A assinatura"): o release vale se o SHA256SUMS.sig traz a assinatura
// de uma delas. A privada fica com o dono, fora do repositório; ./build.sh chave cria o par e
// escreve aqui a pública. Para trocar de chave sem deixar ninguém para trás, a versão que traz a
// nova vai assinada pelas duas, e a antiga sai numa versão seguinte. Sem nenhuma chave, o app só
// avisa das versões novas, como antes.
//
// Incluída dentro de atu_chaves (atualizacao.c). A última entrada é a sentinela (um vetor vazio
// não existe em C).
static const Atu_Chave ATU_CHAVES[] = {
#ifdef ATU_CHAVE_DE_TESTE
    // Só nas builds do teste de ponta a ponta (ATUALIZACAO_TESTE_CHAVE no build.sh, os 32 bytes).
    {"teste", {ATU_CHAVE_DE_TESTE}},
#endif
    {"mentoria-1", {0xe9, 0xbb, 0x51, 0x8c, 0xa7, 0xbf, 0xa8, 0x23, 0x16, 0x4a, 0x2f,
                    0x9e, 0xd2, 0x88, 0x6d, 0xdd, 0x92, 0x7d, 0xe7, 0xc4, 0x6d, 0x61,
                    0x5b, 0x49, 0x43, 0x9e, 0xe6, 0x63, 0xcd, 0xe9, 0x07, 0x56}},
    {nullptr, {0}}, // sentinela
};
