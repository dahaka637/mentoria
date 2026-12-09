// mentoria_dados.c — a libmentoria-dados (docs/arquitetura.md, "Bibliotecas e executáveis"): a
// base, o markdown, o png, o jpeg, o banco (com o SQLite ligado junto, sem exportar nada dele), a
// importação e a parte da atualização automática que não depende da janela, numa unidade de
// compilação só (o inlining de sempre). A base existe uma vez só por processo, aqui: a interface e
// os executáveis usam a desta biblioteca, então o nível do log, o arquivo de log, o gancho do erro
// fatal e as arenas de rascunho de cada thread não se duplicam.
//
// Exportação: só as funções declaradas nos cabeçalhos públicos abaixo. No Linux a unidade é
// compilada com -fvisibility=hidden, e o pragma dá a visibilidade padrão às declarações deles; no
// Windows (onde a visibilidade não exporta nada), o build.sh monta o .def com as funções declaradas
// nesses mesmos cabeçalhos (-aux-info do GCC), e o check compara as duas listas.

#ifndef _WIN32
#    pragma GCC visibility push(default)
#endif
#include "base/base.h"
#include "markdown/markdown.h"
#include "png/png.h"
#include "jpeg/jpeg.h"
#include "db/db.h"
#include "import/import.h"
#include "atualizacao/atualizacao.h"
#include "targets/mentoria_bibliotecas.h"
#ifndef _WIN32
#    pragma GCC visibility pop
#endif

#include "base/base.c"
#include "markdown/markdown.c" // notas; o db confere as imagens delas
#include "db/db.c"
#include "png/png.c"
#include "jpeg/jpeg.c"
#include "import/import.c"
#include "atualizacao/atualizacao.c"

const char *mentoria_dados_abi(void) { return MENTORIA_DADOS_ABI; }
