/* Fixed pools and the arena have different headers. Each arena block
   includes its own length. Fixed records share the pool header. */
#include "native_pool.h"
#include <string.h>

FcPoolLayout fc_pool_layout(uint32_t count,uint32_t width) {
    uint32_t stride=(width+3)&~3u;
    return (FcPoolLayout){stride,20+count*stride};
}

uint32_t fc_arena_extent(uint32_t payload) {
    return (payload+7)&~3u;
}

int fc_pool_pressure(uint32_t last,uint32_t threshold) {
    /* Pressure measures fragmentation, even with ample free bytes. */
    return (int32_t)last>=(int32_t)threshold;
}

/* Keep the occupied prefix and move everything after it, including
   the final boundary. The source and destination can overlap. */
void fc_arena_insert_pair(uint32_t *table,uint32_t index,uint32_t last,
                          uint32_t first,uint32_t limit) {
    uint32_t *pair=table+index+1;
    memmove(pair+2,pair,(last-index)*sizeof *pair);
    pair[0]=first;
    pair[1]=limit;
}

/* Free pairs begin at odd indices. Return the first fit on this leg.
   Callers wrap only when needed. Forward excludes the limit. Reverse includes it. */
FcArenaFit fc_arena_fit(FcPoolRead read,uint32_t table,uint32_t start,
                        uint32_t stop,uint32_t bytes,int descending) {
    uint32_t i=start;
    while (descending?(int32_t)i>=(int32_t)stop:(int32_t)i<(int32_t)stop) {
        uint32_t slot=table+i*4;
        uint32_t end=read(slot+4);
        uint32_t span=end-read(slot);
        if ((int32_t)span>=(int32_t)bytes) return (FcArenaFit){i,slot,span};
        i+=descending?-2u:2u;
    }
    return (FcArenaFit){UINT32_MAX,table+i*4,0};
}

/* The last entry marks the end of the arena. Search through the
   preceding entry and prefer the later equal boundary. */
FcArenaBoundary fc_arena_boundary(FcPoolRead read,uint32_t table,
                                  uint32_t last,uint32_t address) {
    uint32_t lo=0,hi=last-1;
    while ((int32_t)(hi-lo)>1) {
        uint32_t middle=(uint32_t)((int32_t)(hi+lo)/2);
        if ((int32_t)read(table+4*middle)>(int32_t)address) hi=middle;
        else lo=middle;
    }
    uint32_t bound=read(table+4*hi);
    uint32_t index=(int32_t)bound<=(int32_t)address?hi:lo;
    return (FcArenaBoundary){index,hi,bound};
}

/* The two resource visitors have distinct miss conventions. Preserve
   both the last inspected header and the cursor after that record. */
FcChunkSearch fc_pool_chunk(FcPoolRead read,uint32_t base,uint32_t length,
                            uint32_t tag,uint32_t id) {
    uint32_t last=0,cursor=base;
    while (cursor-base<length) {
        last=cursor;
        if (read(cursor+8)==id && read(cursor)==tag)
            return (FcChunkSearch){last,cursor,1};
        cursor+=read(cursor+4);
    }
    return (FcChunkSearch){last,cursor,0};
}
