// base_core.h — tipos fundamentais, macros e verificação de invariantes.
//
// Tudo o que o resto do código assume sobre a linguagem e o compilador mora aqui.

#ifndef BASE_CORE_H
#define BASE_CORE_H

#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L
#    error "Este projeto exige C23 (-std=c23)."
#endif

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// ---- Configuração de build ---------------------------------------------------

// 1 em builds de depuração (sanitizers, checagens extras). Definido pelo build.sh.
#ifndef BUILD_DEBUG
#    define BUILD_DEBUG 0
#endif

// ---- Tipos -------------------------------------------------------------------

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;
typedef float f32;
typedef double f64;

static_assert(sizeof(void *) == 8, "apenas alvos de 64 bits são suportados");
static_assert(sizeof(f32) == 4 && sizeof(f64) == 8);
static_assert((u8) -1 == 255);

// ---- Atributos dependentes do compilador -------------------------------------

// Verificação de formato estilo printf. No mingw, o printf de C99 vem da própria
// mingw-w64 (__USE_MINGW_ANSI_STDIO=1), cujo arquétipo no GCC é gnu_printf.
#if defined(__MINGW32__) && !defined(__clang__)
#    define BASE_PRINTF_FORMAT(fmt_index, args_index) \
        [[gnu::format(gnu_printf, fmt_index, args_index)]]
#else
#    define BASE_PRINTF_FORMAT(fmt_index, args_index) [[gnu::format(printf, fmt_index, args_index)]]
#endif

// ---- Macros utilitárias ------------------------------------------------------

#define ARRAY_COUNT(array) (sizeof(array) / sizeof((array)[0]))

// Atenção: avaliam os argumentos mais de uma vez; não passe expressões com efeito colateral.
#define MIN(a, b)        ((a) < (b) ? (a) : (b))
#define MAX(a, b)        ((a) > (b) ? (a) : (b))
#define CLAMP(x, lo, hi) (MIN(MAX((x), (lo)), (hi)))

#define KB(n) ((u64) (n) << 10u)
#define MB(n) ((u64) (n) << 20u)
#define GB(n) ((u64) (n) << 30u)

#define IS_POW2(x)          ((x) != 0 && ((x) & ((x) - 1)) == 0)
#define ALIGN_UP_POW2(x, a) (((x) + ((a) - 1)) & ~((a) - 1))

#define CONCAT_INNER(a, b) a##b
#define CONCAT(a, b)       CONCAT_INNER(a, b)

// Executa o corpo uma única vez: `begin` antes, `end` depois.
// Não use `break`, `return` ou `goto` para sair do corpo — `end` seria pulado (o check confere
// os UI_NODE: scripts/conferir_defer_loop.py).
// Os módulos que expõem escopos com esta macro verificam o equilíbrio no fim do quadro.
#define DEFER_LOOP(begin, end)                                                                 \
    for (int CONCAT(defer_loop_, __LINE__) = ((begin), 0); CONCAT(defer_loop_, __LINE__) == 0; \
         CONCAT(defer_loop_, __LINE__) = 1, (end))

// ---- Invariantes -------------------------------------------------------------

// ASSERT verifica invariantes do próprio programa (bugs) e fica ligado também em release:
// falhar cedo e com mensagem é melhor do que corromper estado. Dados vindos de fora
// (arquivos, fontes, eventos, banco) nunca são verificados com ASSERT — são validados e
// devolvidos como erro.
[[noreturn]] void base_assert_failed(const char *expression, const char *file, int line,
                                     const char *function);

#define ASSERT(condition) \
    ((condition) ? (void) 0 : base_assert_failed(#condition, __FILE__, __LINE__, __func__))

#define UNREACHABLE() base_assert_failed("código inalcançável", __FILE__, __LINE__, __func__)

#endif // BASE_CORE_H
