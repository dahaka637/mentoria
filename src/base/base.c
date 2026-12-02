// base.c — implementação da camada base (incluída uma vez por unidade de compilação).

#include "base/base.h"

#include "base/base_log.c"
#include "base/base_math.c"
#include "base/base_arena.c"
#include "base/base_string.c"
#include "base/base_sha256.c"
#ifndef _WIN32
#    include "base/base_file_posix.c"    // no Windows, base_win32.c: uma unidade separada
#    include "base/base_process_posix.c" // idem
#endif
