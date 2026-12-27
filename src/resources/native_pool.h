#ifndef FC_NATIVE_POOL_H
#define FC_NATIVE_POOL_H
#include <stdint.h>

/* The reader takes an offset into the arena or fixed pool. */
typedef uint32_t (*FcPoolRead)(uint32_t address);
typedef struct { uint32_t stride,bytes; } FcPoolLayout;
typedef struct { uint32_t index,slot,available; } FcArenaFit;
typedef struct { uint32_t index,upper,bound; } FcArenaBoundary;
typedef struct { uint32_t header,cursor,matched; } FcChunkSearch;

FcPoolLayout fc_pool_layout(uint32_t count,uint32_t width);
uint32_t fc_arena_extent(uint32_t payload);
int fc_pool_pressure(uint32_t last,uint32_t threshold);
void fc_arena_insert_pair(uint32_t *table,uint32_t index,uint32_t last,
                          uint32_t first,uint32_t limit);
FcArenaFit fc_arena_fit(FcPoolRead read,uint32_t table,uint32_t start,
                        uint32_t stop,uint32_t bytes,int descending);
FcArenaBoundary fc_arena_boundary(FcPoolRead read,uint32_t table,
                                  uint32_t last,uint32_t address);
FcChunkSearch fc_pool_chunk(FcPoolRead read,uint32_t base,uint32_t length,
                            uint32_t tag,uint32_t id);
#endif
