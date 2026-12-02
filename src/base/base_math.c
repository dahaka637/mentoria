// base_math.c — o que base_math.h não resolve inline: os ids de conteúdo das imagens.

#include <stdatomic.h>

static atomic_uint_fast64_t bitmap_id_last = 0;

u64 bitmap_id_new(void) { return (u64) atomic_fetch_add(&bitmap_id_last, 1u) + 1u; }
