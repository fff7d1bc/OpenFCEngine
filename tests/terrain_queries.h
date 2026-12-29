#ifndef FC_TERRAIN_QUERIES_H
#define FC_TERRAIN_QUERIES_H
#include <stdint.h>
#include <stddef.h>

typedef struct { int32_t limit; } FcWallSelection;
static inline FcWallSelection fc_begin_footprint(void) {
    return (FcWallSelection){0};
}

typedef uint32_t (*FloorFn)(const volatile uint32_t *, volatile uint32_t *,
                            volatile uint32_t *, volatile uint32_t *);
typedef uint32_t (*RankedFn)(const volatile uint32_t *,int32_t);
typedef uint32_t (*RayFn)(const void *,const void *,void *,void *,uint32_t);
typedef uint32_t (*FootprintFn)(FcWallSelection *,const void *,const void *,void *);

/* Select individual doubles. Null keeps the real terrain query. */
void fc_test_terrain(FloorFn,RankedFn,RayFn,FootprintFn);
uint32_t fc_cast_footprint(FcWallSelection *,const void *,const void *,void *);
#endif
