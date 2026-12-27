/* Mission objects keep stable 32-bit offsets. Free spans occupy the odd
   boundary pairs. Fixed pools keep their own last-in, first-out lists. */
#include "game_pool.h"
#include "native_pool.h"
#include "platform/records.h"
#include <string.h>

static struct {
    uint32_t base,capacity,table,last,cursor;
    uint32_t small,medium,large;
} arena;

static uint32_t *boundaries(void) { return fc_game_pointer(arena.table); }

int fc_arena_begin(void) {
    arena.base=0;
    arena.table=fc_game_allocate_buffer(0x810);
    arena.capacity=arena.table ? 0x2d0000 : 0;
    while (arena.capacity) {
        arena.base=fc_game_allocate_buffer(arena.capacity);
        if (arena.base) break;
        arena.capacity-=4096;
    }
    return arena.base!=0;
}

void fc_arena_end(void) {
    fc_game_release_buffer(arena.base);
    fc_game_release_buffer(arena.table);
    arena.base=arena.table=0;
}

int fc_arena_crowded(void) {
    return fc_pool_pressure(arena.last,386);
}

uint32_t fc_pool_create(uint32_t count,uint32_t width,uint32_t kind) {
    FcPoolLayout layout=fc_pool_layout(count,width);
    uint32_t pool=fc_pool_alloc(layout.bytes,kind);
    if (!pool) return 0;
    fc_set_u32(pool,layout.stride);
    fc_set_u32(pool+4,pool+layout.bytes);
    fc_set_u32(pool+8,count);
    fc_set_u32(pool+12,count);
    uint32_t first=0;
    for (uint32_t i=0;i<count;i++) {
        uint32_t slot=pool+20+i*layout.stride;
        fc_set_u32(slot,first);
        first=slot;
    }
    fc_set_u32(pool+16,first);
    return pool;
}

uint32_t fc_pool_take(uint32_t pool) {
    uint32_t slot=fc_get_u32(pool+16);
    if (slot) {
        fc_set_u32(pool+16,fc_get_u32(slot));
        fc_set_u32(pool+12,fc_get_u32(pool+12)-1);
    }
    return slot;
}

void fc_pool_return(uint32_t pool,uint32_t record) {
    fc_set_u32(record,fc_get_u32(pool+16));
    fc_set_u32(pool+16,record);
    fc_set_u32(pool+12,fc_get_u32(pool+12)+1);
}

void fc_arena_reset(void) {
    memset(fc_game_pointer(arena.base),0,arena.capacity);
    uint32_t *table=boundaries();
    table[0]=table[1]=arena.base;
    table[2]=table[3]=arena.base+arena.capacity;
    arena.last=3;
    arena.cursor=1;
    /* Allocation and release orders differ. Both affect later offsets. */
    arena.large=fc_pool_create(150,360,2);
    arena.small=fc_pool_create(400,252,2);
    arena.medium=fc_pool_create(150,280,2);
}

void fc_arena_release_pools(void) {
    fc_pool_free(arena.small);
    fc_pool_free(arena.medium);
    fc_pool_free(arena.large);
}

static void remove_pair(uint32_t index) {
    uint32_t *slot=boundaries()+index;
    memmove(slot,slot+2,(arena.last-index-1)*sizeof *slot);
    arena.last-=2;
}

static uint32_t take_span(uint32_t bytes,int high) {
    uint32_t start=high ? arena.cursor-2 : arena.cursor;
    uint32_t stop=high ? 1 : arena.last;
    FcArenaFit fit=fc_arena_fit(fc_get_u32,arena.table,start,stop,bytes,high);
    if (fit.index==UINT32_MAX) {
        start=high ? arena.last-2 : 1;
        fit=fc_arena_fit(fc_get_u32,arena.table,start,arena.cursor,bytes,high);
    }
    uint32_t index=fit.index;
    if (index==UINT32_MAX) return 0;
    uint32_t *pair=boundaries()+index;
    uint32_t prefix;
    if (high) {
        pair[1]-=bytes;
        prefix=pair[1];
    } else {
        arena.cursor=index;
        prefix=pair[0];
        pair[0]+=bytes;
    }
    fc_set_u32(prefix,bytes);
    if (pair[0]==pair[1] && arena.last>3) {
        remove_pair(index);
        if (high && (int32_t)arena.cursor>=(int32_t)(index+2)) arena.cursor-=2;
    }
    return prefix+4;
}

enum PoolRoute { HEAP, FROM_HIGH, FROM_LOW, FIXED };

uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    if (!bytes || kind>FIXED) return 0;
    if (kind==HEAP) {
        uint32_t block=fc_game_allocate_buffer(bytes);
        if (block) return block;
        kind=FROM_LOW;
    } else if (kind==FIXED) {
        /* The largest pool is a last resort regardless of stride. */
        const uint32_t pools[]={arena.small,arena.medium,arena.large};
        for (unsigned i=0;i<3;i++) {
            uint32_t pool=pools[i];
            if (i<2 && (int32_t)bytes>(int32_t)fc_get_u32(pool)) continue;
            if ((int32_t)fc_get_u32(pool+12)>0) return fc_pool_take(pool);
        }
        kind=FROM_HIGH;
    }
    uint32_t extent=fc_arena_extent(bytes);
    uint32_t block=take_span(extent,kind==FROM_HIGH);
    return block ? block : fc_game_allocate_buffer(extent-4);
}

static void return_span(uint32_t prefix) {
    uint32_t index=fc_arena_boundary(fc_get_u32,arena.table,arena.last,prefix).index;
    uint32_t *table=boundaries();
    uint32_t limit=prefix+fc_get_u32(prefix);
    int left=prefix==table[index],right=limit==table[index+1];
    if (left && right) {
        /* Retain the outer markers. A complete interior release merges
           adjacent holes and eliminates one pair of boundaries. */
        if (!index) table[1]=prefix;
        else if (index==arena.last-1) table[index]=limit;
        else {
            remove_pair(index);
            if ((int32_t)arena.cursor>=(int32_t)index) arena.cursor-=2;
        }
    } else if (left && index) table[index]=limit;
    else if (right && index+1<arena.last) table[index+1]=prefix;
    else {
        fc_arena_insert_pair(table,index,arena.last,prefix,limit);
        arena.last+=2;
        if ((int32_t)arena.cursor>(int32_t)index) arena.cursor+=2;
    }
}

void fc_pool_free(uint32_t block) {
    /* Include the pool header itself, as required at mission shutdown. */
    const uint32_t pools[]={arena.small,arena.large,arena.medium};
    for (unsigned i=0;i<3;i++) {
        uint32_t pool=pools[i];
        if ((int32_t)block>=(int32_t)pool && (int32_t)block<(int32_t)fc_get_u32(pool+4)) {
            fc_pool_return(pool,block);
            return;
        }
    }
    uint32_t *table=boundaries();
    if ((int32_t)block>=(int32_t)table[0] && (int32_t)block<(int32_t)table[arena.last])
        return_span(block-4);
    else fc_game_release_buffer(block);
}
