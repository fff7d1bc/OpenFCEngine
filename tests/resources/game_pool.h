#ifndef FC_GAME_POOL_H
#define FC_GAME_POOL_H
#include <stdint.h>

/* Standalone fixtures use these adapters to the Rust mission arena. */
int fc_arena_begin(void);
void fc_arena_end(void);
void fc_arena_reset(void);
void fc_arena_release_pools(void);
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind);
void fc_pool_free(uint32_t block);
uint32_t fc_pool_create(uint32_t count,uint32_t width,uint32_t kind);
uint32_t fc_pool_take(uint32_t pool);
void fc_pool_return(uint32_t pool,uint32_t record);
#endif
