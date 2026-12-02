// base_win32.c — a parte da base que inclui <windows.h>: uma unidade de compilação separada, que o
// build.sh junta a todo alvo do Windows (docs/convencoes.md). Os arquivos (base_file_win32.c) e os
// processos (base_process_win32.c, que usa o file_wide do primeiro).
// O Windows mínimo do programa (o 10: docs/arquitetura.md, "Compatibilidade"), antes do primeiro
// cabeçalho: as APIs dele (GetDpiForWindow) só são declaradas com ele, e o padrão do mingw-w64 muda
// (0x0A00 no do Arch, 0x0601 no do MSYS2).
#define _WIN32_WINNT 0x0A00

#include "base/base_file_win32.c"
#include "base/base_process_win32.c"
