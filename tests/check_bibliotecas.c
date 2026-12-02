// check_bibliotecas.c — confere as bibliotecas de verdade (docs/arquitetura.md, "Bibliotecas e
// executáveis"), ligado a elas como os executáveis da distribuição (não em unidade única): o
// ./build.sh check o roda no Linux (libmentoria-*.so) e no Wine (mentoria-*.dll).
//
// - A versão de ABI das duas bibliotecas carregadas é a deste build.
// - As arenas de rascunho são de cada thread também atravessando a biblioteca: a variável
//   thread_local mora na libmentoria-dados (no Windows, a TLS nativa da DLL), e quatro threads
//   vivas ao mesmo tempo recebem quatro arenas diferentes, cada uma estável dentro da sua thread e
//   devolvida por scratch_release_thread.
// - Uma conta da biblioteca de dados funciona pelo executável (o banco em memória abre e fecha).
//
// Sai com 0 e uma linha de resumo; com 1 e o que falhou.

#include "app/app.h"
#include "base/base.h"
#include "db/db.h"
#include "targets/mentoria_bibliotecas.h"

#include <pthread.h>
#include <stdio.h>

#define CHECK_THREADS 4

static int check_failures;

static void check_that(bool ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "check_bibliotecas: falhou: %s\n", what);
        check_failures++;
    }
}

typedef struct CheckThread {
    pthread_barrier_t *barrier;
    Arena *first;  // a arena de rascunho da thread, na primeira chamada
    Arena *second; // e na segunda (a mesma)
    bool written;  // a memória dela aceitou uma escrita e devolveu o que foi escrito
} CheckThread;

static void *check_thread(void *data)
{
    CheckThread *t = data;
    TempArena scratch = scratch_begin(nullptr, 0);
    t->first = scratch.arena;
    u8 *bytes = PUSH_ARRAY(scratch.arena, u8, KB(64));
    for (u32 i = 0; i < KB(64); i++) {
        bytes[i] = (u8) i;
    }
    // Todas vivas ao mesmo tempo: os endereços não podem ter sido reaproveitados.
    (void) pthread_barrier_wait(t->barrier);
    t->written = bytes[KB(64) - 1] == (u8) (KB(64) - 1);
    scratch_end(scratch);
    TempArena again = scratch_begin(nullptr, 0);
    t->second = again.arena;
    scratch_end(again);
    (void) pthread_barrier_wait(t->barrier);
    scratch_release_thread();
    return nullptr;
}

int main(void)
{
    char message[512];
    check_that(mentoria_dados_abi_check(message, sizeof message), "a ABI da biblioteca de dados");
    check_that(mentoria_interface_abi_check(message, sizeof message), "a ABI da interface");
    check_that(app_screen_slug(APP_SCREEN_CRONOGRAMA).len > 0, "uma função da interface");

    TempArena main_scratch = scratch_begin(nullptr, 0);
    pthread_barrier_t barrier;
    check_that(pthread_barrier_init(&barrier, nullptr, CHECK_THREADS) == 0, "a barreira");
    CheckThread threads[CHECK_THREADS] = {0};
    pthread_t ids[CHECK_THREADS];
    for (u32 i = 0; i < CHECK_THREADS; i++) {
        threads[i].barrier = &barrier;
        check_that(pthread_create(&ids[i], nullptr, check_thread, &threads[i]) == 0, "uma thread");
    }
    for (u32 i = 0; i < CHECK_THREADS; i++) {
        (void) pthread_join(ids[i], nullptr);
    }
    (void) pthread_barrier_destroy(&barrier);
    for (u32 i = 0; i < CHECK_THREADS; i++) {
        check_that(threads[i].first != nullptr && threads[i].first == threads[i].second,
                   "a arena de rascunho é a mesma dentro da thread");
        check_that(threads[i].first != main_scratch.arena,
                   "a arena de rascunho da thread não é a da principal");
        check_that(threads[i].written, "a memória da arena de rascunho");
        for (u32 j = 0; j < i; j++) {
            check_that(threads[i].first != threads[j].first,
                       "duas threads vivas com a mesma arena de rascunho");
        }
    }
    TempArena main_again = scratch_begin(nullptr, 0);
    check_that(main_again.arena == main_scratch.arena, "a arena de rascunho da principal mudou");
    scratch_end(main_again);
    scratch_end(main_scratch);

    Arena *arena = arena_create(0);
    Str8 error = {0};
    Db *db = db_open(arena, S8(":memory:"), &error);
    check_that(db != nullptr, "o banco em memória (pela biblioteca de dados)");
    db_close(db);
    arena_destroy(arena);
    scratch_release_thread();

    if (check_failures > 0) {
        return 1;
    }
    printf("bibliotecas: ABI %s e %s, rascunho de %u threads separado\n", mentoria_dados_abi(),
           mentoria_interface_abi(), CHECK_THREADS);
    return 0;
}
