// mentoria_headless.c — executável sem janela: renderiza telas do app em arquivos PNG. Usado para
// conferir a interface sem abrir janela (agentes, testes, comparação entre sistemas). Não depende
// de SDL. Ferramenta de desenvolvimento, fora da distribuição: continua em unidade única, com todos
// os módulos dentro (o --evolucao-exemplo usa o interior do app, tests/fixture_evolucao.h).

#include "base/base.c"
#include "markdown/markdown.c" // notas; o db confere as imagens delas
#include "db/db.c"
#include "png/png.c"
#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c" // fórmulas das notas
#include "svg/svg.c"   // desenhos das notas
#include "render/render.c"
#include "jpeg/jpeg.c" // miniaturas
#include "import/import.c"
#include "atualizacao/atualizacao.c"
#include "ui/ui.c"
#include "app/app.c"
#include "platform/headless/platform_headless.c"
