/* Link the mission allocator to both the C caller and Rust's fixture
   callbacks. Other tests may provide their own deliberately small pools. */
#ifndef FC_TEST_MISSION_POOL_H
#define FC_TEST_MISSION_POOL_H
#include "resources/game_pool.h"

uint32_t real_pool_alloc(uint32_t bytes,uint32_t kind);
void real_pool_free(uint32_t key);
uint32_t real_pool_take(uint32_t pool);
void real_pool_return(uint32_t pool,uint32_t key);
int real_arena_crowded(void);

uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {return real_pool_alloc(bytes,kind);}
void fc_pool_free(uint32_t key) {real_pool_free(key);}
uint32_t fc_pool_take(uint32_t pool) {return real_pool_take(pool);}
void fc_pool_return(uint32_t pool,uint32_t key) {real_pool_return(pool,key);}
int fc_arena_crowded(void) {return real_arena_crowded();}
#endif
