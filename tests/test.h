// test.h — mini framework de testes (sem dependências).
//
// Cada arquivo tests/test_<módulo>.c é um executável: inclui os módulos que testa, este
// cabeçalho, define funções TEST(...) e as chama com RUN_TEST(...) no main. Uma verificação
// que falha não interrompe o teste; o resumo no fim decide o código de saída.

#ifndef TEST_H
#define TEST_H

#include <stdio.h>
#include <stdlib.h> // getenv, strtol
#include <time.h>   // clock: TEST_TIMES

static int test_failure_count = 0;
static int test_check_count = 0;

#define TEST(name) static void name(void)

// Fatias: com TEST_SHARD=k/n no ambiente, só os RUN_TEST de ordem ≡ k (mod n) rodam (o build.sh
// roda as suítes longas em n processos ao mesmo tempo). Sem a variável, ou com um valor que não
// serve, todos. Com TEST_TIMES no ambiente, cada linha traz o tempo de CPU do teste; com
// TEST_ONLY=nome, só o teste desse nome roda (a fatia não conta).
static int test_shard = -1;
static int test_shard_count = 1;
static int test_run_order = 0;

static bool test_shard_take(void)
{
    if (test_shard < 0) {
        test_shard = 0;
        const char *value = getenv("TEST_SHARD");
        char *slash = nullptr;
        char *end = nullptr;
        long k = value != nullptr ? strtol(value, &slash, 10) : -1;
        long n =
            slash != nullptr && slash != value && *slash == '/' ? strtol(slash + 1, &end, 10) : 0;
        if (end != nullptr && end != slash + 1 && *end == '\0' && n >= 1 && n <= 64 && k >= 0 &&
            k < n) {
            test_shard = (int) k;
            test_shard_count = (int) n;
        }
    }
    return test_run_order++ % test_shard_count == test_shard;
}

#define RUN_TEST(name)                                                                        \
    do {                                                                                      \
        const char *test_only = getenv("TEST_ONLY");                                          \
        if (test_only != nullptr ? strcmp(test_only, #name) != 0 : !test_shard_take()) {      \
            break;                                                                            \
        }                                                                                     \
        int failures_before = test_failure_count;                                             \
        clock_t test_started = clock();                                                       \
        name();                                                                               \
        fprintf(stderr, "  %s %s", test_failure_count == failures_before ? "ok  " : "FALHA",  \
                #name);                                                                       \
        if (getenv("TEST_TIMES") != nullptr) {                                                \
            fprintf(stderr, " · %.2f s", (double) (clock() - test_started) / CLOCKS_PER_SEC); \
        }                                                                                     \
        fputc('\n', stderr);                                                                  \
    } while (0)

#define CHECK(condition)                                                                  \
    do {                                                                                  \
        test_check_count++;                                                               \
        if (!(condition)) {                                                               \
            test_failure_count++;                                                         \
            fprintf(stderr, "%s:%d: CHECK falhou: %s\n", __FILE__, __LINE__, #condition); \
        }                                                                                 \
    } while (0)

#define CHECK_EQ_INT(actual, expected)                                                           \
    do {                                                                                         \
        test_check_count++;                                                                      \
        long long check_a = (long long) (actual);                                                \
        long long check_e = (long long) (expected);                                              \
        if (check_a != check_e) {                                                                \
            test_failure_count++;                                                                \
            fprintf(stderr, "%s:%d: CHECK_EQ_INT falhou: %s == %lld, esperado %lld\n", __FILE__, \
                    __LINE__, #actual, check_a, check_e);                                        \
        }                                                                                        \
    } while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                             \
    do {                                                                                    \
        test_check_count++;                                                                 \
        double check_a = (double) (actual);                                                 \
        double check_e = (double) (expected);                                               \
        if (!(check_a >= check_e - (double) (tolerance) &&                                  \
              check_a <= check_e + (double) (tolerance))) {                                 \
            test_failure_count++;                                                           \
            fprintf(stderr, "%s:%d: CHECK_NEAR falhou: %s == %.6f, esperado %.6f ± %.6f\n", \
                    __FILE__, __LINE__, #actual, check_a, check_e, (double) (tolerance));   \
        }                                                                                   \
    } while (0)

#define CHECK_STR8(actual, expected)                                                         \
    do {                                                                                     \
        test_check_count++;                                                                  \
        Str8 check_a = (actual);                                                             \
        Str8 check_e = (expected);                                                           \
        if (!str8_equal(check_a, check_e)) {                                                 \
            test_failure_count++;                                                            \
            /* A string vazia ({}) tem o ponteiro nulo, que o %.*s não aceita nem com 0. */  \
            fprintf(stderr, "%s:%d: CHECK_STR8 falhou: %s == \"%.*s\", esperado \"%.*s\"\n", \
                    __FILE__, __LINE__, #actual, (int) check_a.len,                          \
                    check_a.len > 0 ? (const char *) check_a.data : "", (int) check_e.len,   \
                    check_e.len > 0 ? (const char *) check_e.data : "");                     \
        }                                                                                    \
    } while (0)

// Imprime o resumo e devolve o código de saída do processo.
static inline int test_finish(const char *suite)
{
    fprintf(stderr, "%s: %d verificações, %d falhas\n", suite, test_check_count,
            test_failure_count);
    return test_failure_count == 0 ? 0 : 1;
}

#endif // TEST_H
