/* Exercise a mission and its descriptors with actual world storage.
   The arena and the three fixed pools have distinct reuse policies. */
#include "mission_pool.h"
#include "resources/descriptor_list.h"
#include "platform/records.h"
#include <assert.h>

static void spans(void) {
    assert(!fc_pool_alloc(0,1) && !fc_pool_alloc(8,4));
    uint32_t first=fc_pool_alloc(7,2),last=fc_pool_alloc(10,1);
    assert(first<last && fc_get_u32(first-4)==12 && fc_get_u32(last-4)==16);
    fc_set_u32(first,7);
    fc_pool_free(first);
    assert(fc_pool_alloc(7,2)==first && fc_get_u32(first)==7);
    fc_pool_free(last);
    assert(fc_pool_alloc(10,1)==last);
    uint32_t fallback=fc_pool_alloc(0x300000,2);
    assert(fallback && fc_get_u32(fallback-4)==0x300000);
    fc_pool_free(fallback);
    assert(!fc_game_readable(fallback,1));
    fc_pool_free(first);
    fc_pool_free(last);

    uint32_t blocks[390];
    for (unsigned i=0;i<390;i++) blocks[i]=fc_pool_alloc(4,2);
    assert(!fc_arena_crowded());
    for (unsigned i=1;i<390;i+=2) fc_pool_free(blocks[i]);
    assert(fc_arena_crowded());
    for (unsigned i=0;i<390;i+=2) fc_pool_free(blocks[i]);
    assert(!fc_arena_crowded());
}

static void fixed(void) {
    uint32_t pool=fc_pool_create(2,7,2);
    assert(fc_get_u32(pool)==8 && fc_get_u32(pool+8)==2);
    uint32_t a=fc_pool_take(pool),b=fc_pool_take(pool);
    assert(a==b+8 && b==pool+20 && !fc_pool_take(pool));
    fc_pool_return(pool,a);
    fc_pool_return(pool,b);
    assert(fc_pool_take(pool)==b && fc_pool_take(pool)==a);
    fc_pool_free(pool);

    /* Small requests exhaust every fixed list in turn, then use a high
       arena span. A returned medium record wins over a fresh large one. */
    uint32_t slots[701];
    for (unsigned i=0;i<701;i++) {
        slots[i]=fc_pool_alloc(252,3);
        assert(slots[i]);
    }
    assert(slots[0]-slots[1]==252);
    assert(slots[400]-slots[401]==280);
    assert(slots[550]-slots[551]==360);
    assert(fc_get_u32(slots[700]-4)==256);
    fc_pool_free(slots[411]);
    fc_pool_free(slots[566]);
    assert(fc_pool_alloc(252,3)==slots[411]);
    assert(fc_pool_alloc(300,3)==slots[566]);
    for (unsigned i=701;i;i--) fc_pool_free(slots[i-1]);
}

static uint32_t make_entry(uint32_t tag,uint32_t id) {
    uint32_t p=fc_pool_alloc(64,2);
    fc_set_u32(p,p+48);
    fc_set_u32(p+PC_RESOURCE_TAG,tag);
    fc_set_u32(p+PC_RESOURCE_ID,id);
    return p;
}

static void descriptors(void) {
    uint32_t first=make_entry(1,2),last=make_entry(2,2);
    fc_register_rpns(first);
    fc_add_descriptor(last);
    assert(fc_get_u32(PC_RPNS_BASE)==first+48 && fc_get_u32(PC_DESCRIPTOR_HEAD)==first);
    assert(fc_get_u32(first+PC_RESOURCE_NEXT)==last && fc_get_u32(last+PC_RESOURCE_PREVIOUS)==first);
    uint32_t duplicate=make_entry(2,2);
    assert(fc_has_descriptor(duplicate));
    fc_discard_duplicate(duplicate);
    assert(fc_find_descriptor(2,2)==last);
    uint32_t incoming=make_entry(1,2);
    fc_register_rpns(incoming);
    assert(fc_get_u32(PC_RPNS_BASE)==incoming+48 && fc_find_descriptor(1,2)==incoming);
    assert(fc_get_u32(PC_DESCRIPTOR_HEAD)==last && !fc_get_u32(last+PC_RESOURCE_PREVIOUS));
    assert(fc_get_u32(PC_DESCRIPTOR_TAIL)==incoming && fc_get_u32(incoming+PC_RESOURCE_PREVIOUS)==last);
    fc_clear_descriptors();
    assert(!fc_get_u32(PC_DESCRIPTOR_HEAD) && !fc_get_u32(PC_DESCRIPTOR_TAIL));
}

static void chunks(void) {
    uint32_t storage=fc_pool_alloc(34,2),base=storage+1;
    for (unsigned i=0;i<2;i++) {
        uint32_t at=base+16*i;
        fc_set_u32(at,0x1234);
        fc_set_u32(at+4,16);
        fc_set_u32(at+8,i+1);
    }
    assert(fc_chunk_header(base,32,0x1234,2)==base+16);
    assert(fc_chunk_body(base,32,0x1234,1)==base+12);
    assert(fc_chunk_header(base,32,0x4567,1)==base+16);
    assert(fc_chunk_body(base,32,0x4567,1)==base+44);
    assert(!fc_chunk_body(base,32,0x1234,0));
    assert(!fc_chunk_header(base,27,0x1234,2));
    assert(!fc_chunk_body(base,31,0x1234,2));
    fc_set_u32(base+4,0);
    assert(!fc_chunk_header(base,32,0x1234,1));
    assert(!fc_chunk_body(base,32,0x1234,2));
    fc_set_u32(base+4,UINT32_MAX);
    assert(!fc_chunk_header(base,32,0x1234,2));
    fc_pool_free(storage);
}

int main(void) {
    uint32_t first=0;
    for (unsigned visit=0;visit<3;visit++) {
        assert(fc_game_storage_begin());
        assert(fc_arena_begin());
        for (unsigned level=0;level<2;level++) {
            fc_arena_reset();
            uint32_t probe=fc_pool_alloc(4,2);
            if (first) assert(probe==first);
            else first=probe;
            assert(!fc_get_u32(probe));
            fc_set_u32(probe,17);
            spans();
            fixed();
            descriptors();
            chunks();
            fc_arena_release_pools();
        }
        fc_arena_end();
        assert(!fc_game_pointer(first));
        fc_game_storage_end();
    }
    return 0;
}
