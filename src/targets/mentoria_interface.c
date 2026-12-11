// mentoria_interface.c — a libmentoria-interface (docs/arquitetura.md, "Bibliotecas e
// executáveis"): raster, font, render, ui, math, svg e o app (com as fontes embutidas), numa
// unidade de compilação só. A base, o banco, o markdown e as imagens vêm da libmentoria-dados.
//
// Exportação: só app.h (e a versão de ABI). Os cabeçalhos dos outros módulos entram antes do
// pragma, então as funções deles ficam escondidas (-fvisibility=hidden no Linux; fora do .def no
// Windows).

#include "base/base.h"
#include "db/db.h"
#include "markdown/markdown.h"
#include "png/png.h"
#include "jpeg/jpeg.h"
#include "raster/raster.h"
#include "font/font.h"
#include "render/render.h"
#include "ui/ui.h"
#include "math/math.h"
#include "svg/svg.h"
#ifndef _WIN32
#    pragma GCC visibility push(default)
#endif
#include "app/app.h"
#include "targets/mentoria_bibliotecas.h"
#ifndef _WIN32
#    pragma GCC visibility pop
#endif

#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c" // fórmulas das notas
#include "svg/svg.c"   // desenhos das notas
#include "render/render.c"
#include "ui/ui.c"
#include "app/app.c"

const char *mentoria_interface_abi(void) { return MENTORIA_INTERFACE_ABI; }
