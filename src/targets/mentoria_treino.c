// mentoria_treino.c — o headless sobre as bibliotecas: o motor do treino do PGO (build.sh,
// pgo_treino; docs/arquitetura.md, "PGO"). As capturas rodam por ele para os contadores caírem nas
// funções da libmentoria-interface e da libmentoria-dados que vão no pacote: o Clang dá às funções
// static o nome da unidade em que foram compiladas, e o perfil do headless de unidade única não
// serviria a elas. Só a API pública das bibliotecas (sem o --evolucao-exemplo, que preenche o
// interior do app); nunca entra no pacote.

#define HEADLESS_SOBRE_BIBLIOTECAS 1
#include "platform/headless/platform_headless.c"
