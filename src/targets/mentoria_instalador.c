// mentoria_instalador.c — o instalador e o desinstalador do Windows (desinstalar.exe; com o pacote
// no fim, MentorIA-X.Y.Z-windows-x86_64-instalador.exe; docs/versoes.md, "O instalador do
// Windows"). Um programa à parte, sem as bibliotecas: ele roda antes delas existirem no computador
// e depois de saírem. Esta unidade junta a base, o png (o deflate do zip) e a parte da atualização
// que lê, confere e instala o pacote; o resto (o sistema, as janelas, o registro e os atalhos) está
// em platform/instalador_win32.c, uma unidade separada com <windows.h>.

#include "base/base.h"
#include "png/png.h"
#include "atualizacao/atualizacao.h"
#include "platform/instalador_win32.h"

#include "base/base.c"
#include "png/png.c"
#include "atualizacao/atualizacao.c"

int main(int argc, char **argv) { return instalador_main(argc, argv); }
