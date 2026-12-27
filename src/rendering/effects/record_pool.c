/* Bolts, point effects, chains and ribbon leaves each use a pool with
   one intrusive link per record. Acquisition prepends to the active list.
   Returning the first active record has no previous record. */
#include "record_pool.h"
#include "native_ribbon.h"
#include "rewrite_ribbon_layout.h"
#include "resources/game_pool.h"
#include "platform/records.h"

int fc_create_record_pool(uint32_t pool,uint32_t stride,unsigned count) {
    if (stride<4 || !count || count>UINT32_MAX/stride) return 0;
    FcRibbonPool layout=fc_ribbon_pool(count,stride);
    uint32_t first=fc_pool_alloc(layout.bytes,1);
    fc_set_u32(pool+PC_RECORD_STORAGE,first);
    if (!first) return 0;
    uint32_t node=first;
    for (unsigned i=0;i<layout.links;i++,node+=stride)
        fc_set_u32(node+PC_RECORD_NEXT,node+stride);
    fc_set_u32(node+PC_RECORD_NEXT,0);
    fc_set_u32(pool+PC_RECORD_FREE,first);
    fc_set_u32(pool+PC_RECORD_ACTIVE,0);
    return 1;
}

void fc_release_record_pool(uint32_t pool) {
    uint32_t records=fc_get_u32(pool+PC_RECORD_STORAGE);
    if (!records) return;
    fc_pool_free(records);
    fc_set_u32(pool+PC_RECORD_STORAGE,0);
}

uint32_t fc_take_record(uint32_t pool) {
    uint32_t node=fc_get_u32(pool+PC_RECORD_FREE);
    if (!node) return 0;
    fc_set_u32(pool+PC_RECORD_FREE,fc_get_u32(node+PC_RECORD_NEXT));
    fc_set_u32(node+PC_RECORD_NEXT,fc_get_u32(pool+PC_RECORD_ACTIVE));
    fc_set_u32(pool+PC_RECORD_ACTIVE,node);
    return node;
}

void fc_return_record(uint32_t pool,uint32_t previous,uint32_t record) {
    uint32_t link=previous ? previous+PC_RECORD_NEXT : pool+PC_RECORD_ACTIVE;
    fc_set_u32(link,fc_get_u32(record+PC_RECORD_NEXT));
    fc_set_u32(record+PC_RECORD_NEXT,fc_get_u32(pool+PC_RECORD_FREE));
    fc_set_u32(pool+PC_RECORD_FREE,record);
}
