// base_arena.h — alocação por arenas.
//
// Toda memória dinâmica do programa vem de arenas: alocar é avançar um ponteiro e liberar é
// voltar a uma posição anterior (ou zerar a arena inteira). Não há free individual, então
// vazamento e double free não existem por construção. Padrão de uso:
//
//   - uma arena permanente por subsistema (vive enquanto o subsistema vive);
//   - uma arena por quadro, zerada no início de cada quadro;
//   - arenas de rascunho (scratch) para temporários dentro de uma função.
//
// Implementação: lista de blocos obtidos com malloc. Ponteiros devolvidos continuam válidos
// até a posição ser liberada (os blocos nunca se movem). Falta de memória é erro fatal. Liberar
// volta os blocos ao malloc, menos um: o maior dos liberados, até ARENA_SPARE_MAX, fica de reserva
// para o próximo bloco que faltar (um temporário grande que vai e volta a cada uso, como a imagem
// de uma nota ou um quadro grande, não paga malloc, free e as faltas de página toda vez).
// Sob o AddressSanitizer, a parte livre dos blocos fica envenenada: acessar além da última
// alocação ou memória já liberada (arena_pop_to, temp_end, scratch_end) é acusado na hora.

#ifndef BASE_ARENA_H
#define BASE_ARENA_H

typedef struct ArenaBlock ArenaBlock;

typedef struct Arena {
    ArenaBlock *current;
    u64 block_size;    // tamanho padrão dos blocos novos
    ArenaBlock *spare; // um bloco liberado, guardado para o próximo que faltar (nullptr: nenhum)
} Arena;

#define ARENA_DEFAULT_BLOCK_SIZE MB(1)
#define ARENA_DEFAULT_ALIGN      alignof(max_align_t)
#define ARENA_SPARE_MAX          MB(64) // a reserva não guarda bloco maior que isso

// block_size 0 usa ARENA_DEFAULT_BLOCK_SIZE.
[[nodiscard]] Arena *arena_create(u64 block_size);
void arena_destroy(Arena *arena);

// Memória zerada. `align` precisa ser potência de 2.
[[nodiscard]] void *arena_push(Arena *arena, u64 size, u64 align);
[[nodiscard]] void *arena_push_no_zero(Arena *arena, u64 size, u64 align);

// Versões com verificação de estouro em elem_size * count (estouro é erro fatal).
[[nodiscard]] void *arena_push_array(Arena *arena, u64 elem_size, u64 count, u64 align);
[[nodiscard]] void *arena_push_array_no_zero(Arena *arena, u64 elem_size, u64 count, u64 align);

#define PUSH_ARRAY(arena, T, count) \
    ((T *) arena_push_array((arena), sizeof(T), (u64) (count), alignof(T)))
#define PUSH_ARRAY_NO_ZERO(arena, T, count) \
    ((T *) arena_push_array_no_zero((arena), sizeof(T), (u64) (count), alignof(T)))
#define PUSH_STRUCT(arena, T) PUSH_ARRAY(arena, T, 1)

// Posição atual; arena_pop_to libera tudo o que foi alocado depois dela.
u64 arena_pos(const Arena *arena);
void arena_pop_to(Arena *arena, u64 pos);
void arena_clear(Arena *arena);

// Região temporária: tudo alocado entre temp_begin e temp_end é liberado em temp_end.
typedef struct TempArena {
    Arena *arena;
    u64 pos;
} TempArena;

TempArena temp_begin(Arena *arena);
void temp_end(TempArena temp);

// Arenas de rascunho por thread. Passe as arenas que o chamador já está usando para
// resultados (ex.: a arena de saída de uma função) para receber uma arena diferente delas.
// Sempre feche com scratch_end na mesma função.
TempArena scratch_begin(Arena *const *conflicts, u32 conflict_count);
static inline void scratch_end(TempArena temp) { temp_end(temp); }

// Libera as arenas de rascunho da thread atual (chamar no encerramento do programa) e diz quantas
// havia (0: a thread nunca usou rascunho).
u32 scratch_release_thread(void);

#endif // BASE_ARENA_H
