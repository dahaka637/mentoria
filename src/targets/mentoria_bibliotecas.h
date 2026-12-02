// mentoria_bibliotecas.h — a identidade das bibliotecas do MentorIA (docs/arquitetura.md,
// "Bibliotecas e executáveis"): a versão do programa e a versão de ABI de cada biblioteca, que os
// executáveis conferem ao partir.
//
// A versão de ABI é um resumo (os 16 primeiros dígitos do SHA-256) dos cabeçalhos públicos da
// biblioteca, que o build.sh calcula e passa ao compilador (MENTORIA_DADOS_ABI e
// MENTORIA_INTERFACE_ABI; a da interface inclui a dos dados, cujos tipos ela usa): qualquer mudança
// num cabeçalho muda a versão, sem ninguém precisar lembrar de trocar um número. A biblioteca
// devolve a versão com que foi compilada; o executável compara com a dele. Os executáveis e as
// bibliotecas vão sempre juntos (o RUNPATH e a pasta do .exe apontam para as do mesmo build):
// versões diferentes são uma instalação misturada, e o programa recusa partir, com a mensagem de
// mentoria_abi_compare. Essa mensagem só cobre a troca entre builds com as mesmas funções: faltar
// uma biblioteca, ou faltar nela uma função que o programa usa (um build em que a API ganhou uma
// função), é antes do main, no carregador do sistema, que recusa o programa e diz o que falta (no
// Linux, "error while loading shared libraries" ou "symbol lookup error ... undefined symbol" e o
// código 127, porque o release resolve tudo na partida, com BIND_NOW; no Windows, a caixa do
// sistema).
//
// A versão do programa (MENTORIA_VERSAO, "0.1.0") também vem do build.sh (VERSAO), a mesma no
// app (APP_VERSION), nos recursos do .exe e nas mensagens.

#ifndef MENTORIA_BIBLIOTECAS_H
#define MENTORIA_BIBLIOTECAS_H

#if !defined(MENTORIA_DADOS_ABI) || !defined(MENTORIA_INTERFACE_ABI) || !defined(MENTORIA_VERSAO)
#    error "o build.sh define MENTORIA_VERSAO, MENTORIA_DADOS_ABI e MENTORIA_INTERFACE_ABI"
#endif

#include "base/base.h"

#include <stdio.h> // snprintf

#ifdef _WIN32
#    define MENTORIA_DADOS_ARQUIVO     "mentoria-dados.dll"
#    define MENTORIA_INTERFACE_ARQUIVO "mentoria-interface.dll"
#else
#    define MENTORIA_DADOS_ARQUIVO     "libmentoria-dados.so"
#    define MENTORIA_INTERFACE_ARQUIVO "libmentoria-interface.so"
#endif

// A versão de ABI com que cada biblioteca foi compilada (um texto estático dela).
const char *mentoria_dados_abi(void);
const char *mentoria_interface_abi(void);

// true se a biblioteca `file` carregada (ABI `loaded`) tem a ABI deste executável (`expected`: os
// mesmos cabeçalhos públicos; dois builds que só mudam um .c passam, e são compatíveis); senão
// false, com a explicação em `message`.
static inline bool mentoria_abi_compare(const char *file, const char *loaded, const char *expected,
                                        char *message, u64 size)
{
    if (strcmp(loaded, expected) == 0) {
        return true;
    }
    snprintf(message, size,
             "a biblioteca %s carregada é de outro build (ABI %s; este programa espera a %s): "
             "instale o MentorIA inteiro de novo, os programas e as bibliotecas vão juntos",
             file, loaded, expected);
    return false;
}

// Uma função por biblioteca: quem não carrega a interface (a ferramenta dos agentes) não a chama, e
// a static inline que ninguém chama não chega a ser compilada (nem a referência à biblioteca).
static inline bool mentoria_dados_abi_check(char *message, u64 size)
{
    return mentoria_abi_compare(MENTORIA_DADOS_ARQUIVO, mentoria_dados_abi(), MENTORIA_DADOS_ABI,
                                message, size);
}

static inline bool mentoria_interface_abi_check(char *message, u64 size)
{
    return mentoria_abi_compare(MENTORIA_INTERFACE_ARQUIVO, mentoria_interface_abi(),
                                MENTORIA_INTERFACE_ABI, message, size);
}

#endif // MENTORIA_BIBLIOTECAS_H
