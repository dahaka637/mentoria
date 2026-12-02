// base_arena.c — implementação das arenas (ver base_arena.h).

#include <stdckdint.h>
#include <stdlib.h>

#if defined(__SANITIZE_ADDRESS__)
#    include <sanitizer/asan_interface.h>
#endif

struct ArenaBlock {
    ArenaBlock *prev;
    u64 base_pos; // posição global do primeiro byte deste bloco
    u64 capacity; // tamanho total do bloco, cabeçalho incluído
    u64 pos;      // deslocamento do próximo byte livre, a partir do início do bloco
};

#define ARENA_BLOCK_HEADER_SIZE ALIGN_UP_POW2((u64) sizeof(ArenaBlock), (u64) ARENA_DEFAULT_ALIGN)
// O próprio struct Arena mora no primeiro bloco, logo após o cabeçalho.
#define ARENA_FIRST_POS \
    (ARENA_BLOCK_HEADER_SIZE + ALIGN_UP_POW2((u64) sizeof(Arena), (u64) ARENA_DEFAULT_ALIGN))

// Sob o AddressSanitizer, a parte livre de cada bloco fica envenenada: ler além da última
// alocação ou usar memória já devolvida (arena_pop_to, temp_end, scratch_end) é acusado na hora,
// como seria com malloc e free. Sem o ASan, estas funções não fazem nada.
static inline void arena_poison(ArenaBlock *block, u64 begin, u64 end)
{
#if defined(__SANITIZE_ADDRESS__)
    ASAN_POISON_MEMORY_REGION((u8 *) block + begin, end - begin);
#else
    (void) block, (void) begin, (void) end;
#endif
}

static inline void arena_unpoison(ArenaBlock *block, u64 begin, u64 end)
{
#if defined(__SANITIZE_ADDRESS__)
    ASAN_UNPOISON_MEMORY_REGION((u8 *) block + begin, end - begin);
#else
    (void) block, (void) begin, (void) end;
#endif
}

static ArenaBlock *arena_block_alloc(u64 capacity, u64 base_pos)
{
    ArenaBlock *block = malloc(capacity);
    if (block == nullptr) {
        base_fatal("sem memória: falha ao alocar %llu bytes", (unsigned long long) capacity);
    }
    block->prev = nullptr;
    block->base_pos = base_pos;
    block->capacity = capacity;
    block->pos = ARENA_BLOCK_HEADER_SIZE;
    arena_poison(block, ARENA_BLOCK_HEADER_SIZE, capacity);
    return block;
}

Arena *arena_create(u64 block_size)
{
    if (block_size == 0) {
        block_size = ARENA_DEFAULT_BLOCK_SIZE;
    }
    // Garante espaço útil razoável no primeiro bloco mesmo com tamanhos minúsculos.
    block_size = MAX(block_size, ARENA_FIRST_POS + KB(4));

    ArenaBlock *block = arena_block_alloc(block_size, 0);
    arena_unpoison(block, ARENA_BLOCK_HEADER_SIZE, ARENA_FIRST_POS);
    Arena *arena = (Arena *) ((u8 *) block + ARENA_BLOCK_HEADER_SIZE);
    arena->current = block;
    arena->block_size = block_size;
    arena->spare = nullptr;
    block->pos = ARENA_FIRST_POS;
    return arena;
}

void arena_destroy(Arena *arena)
{
    if (arena == nullptr) {
        return;
    }
    free(arena->spare);
    // O struct Arena vive dentro do primeiro bloco: leia `current` antes de liberar.
    ArenaBlock *block = arena->current;
    while (block != nullptr) {
        ArenaBlock *prev = block->prev;
        free(block);
        block = prev;
    }
}

// Deslocamento (a partir do início do bloco) do primeiro endereço alinhado em `align`
// depois da posição atual.
static u64 arena_block_aligned_start(const ArenaBlock *block, u64 align)
{
    uintptr_t base = (uintptr_t) block;
    uintptr_t aligned = ALIGN_UP_POW2(base + (uintptr_t) block->pos, (uintptr_t) align);
    return (u64) (aligned - base);
}

// Um bloco que sai da arena: vira a reserva se é o maior visto e cabe em ARENA_SPARE_MAX (a de
// antes volta ao malloc); senão, volta ele.
static void arena_spare_keep(Arena *arena, ArenaBlock *block)
{
    ArenaBlock *spare = arena->spare;
    if (block->capacity > ARENA_SPARE_MAX ||
        (spare != nullptr && spare->capacity >= block->capacity)) {
        free(block);
        return;
    }
    free(spare);
    arena_poison(block, ARENA_BLOCK_HEADER_SIZE, block->capacity);
    block->prev = nullptr;
    arena->spare = block;
}

void *arena_push_no_zero(Arena *arena, u64 size, u64 align)
{
    ASSERT(arena != nullptr);
    ASSERT(IS_POW2(align));

    ArenaBlock *block = arena->current;
    u64 start = arena_block_aligned_start(block, align);
    u64 end = 0;
    if (ckd_add(&end, start, size) || end > block->capacity) {
        u64 needed = 0;
        if (ckd_add(&needed, size, align) || ckd_add(&needed, needed, ARENA_BLOCK_HEADER_SIZE)) {
            base_fatal("alocação grande demais: %llu bytes", (unsigned long long) size);
        }
        u64 capacity = MAX(arena->block_size, needed);
        u64 base_pos = block->base_pos + block->capacity;
        ArenaBlock *fresh = arena->spare;
        if (fresh != nullptr && fresh->capacity >= needed) {
            arena->spare = nullptr; // a reserva serve: sem malloc (já está toda envenenada)
            fresh->base_pos = base_pos;
            fresh->pos = ARENA_BLOCK_HEADER_SIZE;
        } else {
            fresh = arena_block_alloc(capacity, base_pos);
        }
        fresh->prev = block;
        arena->current = fresh;
        block = fresh;
        start = arena_block_aligned_start(block, align);
        end = start + size;
        ASSERT(end <= block->capacity);
    }
    arena_unpoison(block, start, end);
    block->pos = end;
    return (u8 *) block + start;
}

void *arena_push(Arena *arena, u64 size, u64 align)
{
    void *result = arena_push_no_zero(arena, size, align);
    memset(result, 0, size);
    return result;
}

void *arena_push_array_no_zero(Arena *arena, u64 elem_size, u64 count, u64 align)
{
    u64 size = 0;
    if (ckd_mul(&size, elem_size, count)) {
        base_fatal("alocação de array estoura 64 bits: %llu x %llu", (unsigned long long) elem_size,
                   (unsigned long long) count);
    }
    return arena_push_no_zero(arena, size, align);
}

void *arena_push_array(Arena *arena, u64 elem_size, u64 count, u64 align)
{
    u64 size = 0;
    if (ckd_mul(&size, elem_size, count)) {
        base_fatal("alocação de array estoura 64 bits: %llu x %llu", (unsigned long long) elem_size,
                   (unsigned long long) count);
    }
    return arena_push(arena, size, align);
}

u64 arena_pos(const Arena *arena)
{
    ASSERT(arena != nullptr);
    return arena->current->base_pos + arena->current->pos;
}

void arena_pop_to(Arena *arena, u64 pos)
{
    ASSERT(arena != nullptr);
    ASSERT(pos <= arena_pos(arena));
    pos = MAX(pos, ARENA_FIRST_POS);

    // Libera os blocos que começam inteiramente depois de `pos`. O struct Arena mora no
    // primeiro bloco, que nunca é liberado; mesmo assim, `current` é gravado antes dos free
    // para que nenhuma escrita em `arena` dependa de um bloco já liberado.
    ArenaBlock *block = arena->current;
    while (block->prev != nullptr && block->base_pos + ARENA_BLOCK_HEADER_SIZE > pos) {
        block = block->prev;
    }
    ArenaBlock *doomed = arena->current;
    arena->current = block;
    while (doomed != block) {
        ArenaBlock *prev = doomed->prev;
        arena_spare_keep(arena, doomed);
        doomed = prev;
    }

    u64 local = pos - block->base_pos;
    u64 min_local = block->prev == nullptr ? ARENA_FIRST_POS : ARENA_BLOCK_HEADER_SIZE;
    u64 old_pos = block->pos;
    block->pos = CLAMP(local, min_local, block->capacity);
    if (block->pos < old_pos) {
        arena_poison(block, block->pos, old_pos);
    }
}

void arena_clear(Arena *arena) { arena_pop_to(arena, 0); }

TempArena temp_begin(Arena *arena) { return (TempArena) {arena, arena_pos(arena)}; }

void temp_end(TempArena temp) { arena_pop_to(temp.arena, temp.pos); }

// ---- Rascunho ------------------------------------------------------------------

#define SCRATCH_ARENA_COUNT 2
// Menor que uma página enorme (2 MiB): com as páginas enormes transparentes do Linux ligadas, a
// primeira escrita num bloco de 4 MiB trazia 2 MiB residentes mesmo à thread que usa pouco
// rascunho (a do banco, a segunda arena da linha principal). O temporário maior ganha um bloco do
// tamanho dele, e a reserva da arena o guarda para a próxima vez.
#define SCRATCH_BLOCK_SIZE MB(1)

static thread_local Arena *scratch_arenas[SCRATCH_ARENA_COUNT];

TempArena scratch_begin(Arena *const *conflicts, u32 conflict_count)
{
    ASSERT(conflict_count == 0 || conflicts != nullptr);
    for (u32 i = 0; i < SCRATCH_ARENA_COUNT; i++) {
        if (scratch_arenas[i] == nullptr) {
            scratch_arenas[i] = arena_create(SCRATCH_BLOCK_SIZE);
        }
        bool in_use = false;
        for (u32 j = 0; j < conflict_count; j++) {
            if (conflicts[j] == scratch_arenas[i]) {
                in_use = true;
                break;
            }
        }
        if (!in_use) {
            return temp_begin(scratch_arenas[i]);
        }
    }
    UNREACHABLE();
}

u32 scratch_release_thread(void)
{
    u32 released = 0;
    for (u32 i = 0; i < SCRATCH_ARENA_COUNT; i++) {
        released += scratch_arenas[i] != nullptr;
        arena_destroy(scratch_arenas[i]);
        scratch_arenas[i] = nullptr;
    }
    return released;
}
