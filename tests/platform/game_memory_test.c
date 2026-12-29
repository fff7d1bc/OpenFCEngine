#include "platform/records.h"
#include <assert.h>
#include <stdio.h>

uint32_t fc_game_block_size(uint32_t bytes);
uint32_t fc_game_buffer_size(uint32_t bytes);
uint32_t fc_game_allocate_buffer(uint32_t bytes);
void fc_game_release_buffer(uint32_t address);

/* Check both ends of the 32-bit range using independent wide arithmetic. */
static void check_size(uint32_t bytes) {
    uint64_t expected=bytes?((uint64_t)bytes+15)/16*16:16;
    if (expected>UINT64_C(0xffffffe0)) expected=0;
    assert(fc_game_block_size(bytes)==expected);
    uint64_t prefixed=(uint64_t)bytes+4;
    if (!bytes || prefixed>UINT64_C(0xffffffe0)) prefixed=0;
    assert(fc_game_buffer_size(bytes)==prefixed);
}

int main(void) {
    for (uint32_t i=0;i<65536;i++) {
        check_size(i);
        check_size(UINT32_MAX-i);
        check_size(i<<16);
    }
    puts("196608 aligned and length-prefixed allocation sizes");
    /* A large mission buffer and the initial resource slab have distinct
       key ranges, whichever one is allocated first. No storage is needed
       between the two ranges. */
    for (unsigned large_first=0;large_first<2;large_first++) {
        assert(fc_game_storage_begin());
        uint32_t mission=large_first?fc_game_allocate_buffer(0x2d0000):0;
        uint32_t resource=fc_game_allocate(244);
        if (!large_first) mission=fc_game_allocate_buffer(0x2d0000);
        assert(resource==0x10401410 && mission==0x10900014);
        assert(!fc_game_pointer(0x10500000) && !fc_game_pointer(0x108fffff));
        assert(fc_game_readable(mission,0x2d0000));
        /* Grow past the first slab while the mission is live. */
        uint32_t next=resource;
        for (unsigned i=0;i<32;++i) {
            uint32_t key=fc_game_allocate(32768-16);
            assert(key>next && fc_game_readable(key,32768-16));
            next=key;
        }
        assert(next>=mission+0x2d0000);
        fc_game_release_buffer(mission);
        assert(fc_game_allocate_buffer(0x2d0000)==mission);
        assert(fc_game_readable(resource,244) && fc_game_readable(next,32768-16));
        fc_game_storage_end();
    }

    for (unsigned pass=0;pass<2;pass++) {
        unsigned char *world=fc_game_storage_begin();
        assert(world && !fc_game_storage_begin());
        assert(fc_game_pointer(FC_WORLD_START)==world && !world[111]);
        world[111]=255;
        uint32_t field=FC_WORLD_START+65535;
        fc_set_u32(field,UINT32_C(0x543210fe));
        assert(fc_get_u8(field)==0xfe && fc_get_u16(field+1)==0x3210);
        fc_set_u16(field,0x89ab);
        fc_set_u8(field+2,0xcd);
        assert(fc_get_u32(field)==UINT32_C(0x54cd89ab));
        assert(!fc_game_readable(0,1) && !fc_game_readable(FC_WORLD_START,0));
        assert(fc_game_readable(FC_WORLD_START,FC_WORLD_BYTES));
        assert(!fc_game_readable(FC_WORLD_START,FC_WORLD_BYTES+1));
        assert(!fc_game_readable(FC_WORLD_START+FC_WORLD_BYTES-1,2));
        assert(!fc_game_readable(UINT32_MAX,1) && !fc_game_readable(FC_WORLD_START,SIZE_MAX));
        assert(!fc_game_allocate(UINT32_MAX) && !fc_game_allocate_buffer(0));
        assert(!fc_game_allocate_buffer(UINT32_MAX));
        uint32_t first=fc_game_allocate(244);
        uint32_t second=fc_game_allocate(400);
        assert(first==0x10401410 && second==0x10401550);
        fc_game_release(first);
        uint32_t buffer=fc_game_allocate_buffer(240);
        assert(buffer==first+4 && *(uint32_t *)fc_game_pointer(buffer-4)==240);
        fc_game_release_buffer(buffer);
        uint32_t a=fc_game_allocate(65536),b=fc_game_allocate(32768);
        assert(fc_game_readable(a,65536) && fc_game_readable(a+65535,1));
        assert(!fc_game_readable(b-17,2));
        uint8_t *large=fc_game_pointer(a);
        large[65535]=7;
        assert(fc_game_pointer(a+65535)==large+65535);
        fc_game_release(a);
        assert(!fc_game_readable(a,4) && !fc_game_pointer(a));
        assert(fc_game_allocate(65536)==a && !((uint8_t *)fc_game_pointer(a))[65535]);
        assert(fc_game_draw_scratch(128000) && !fc_game_draw_scratch(128000));
        assert(fc_game_readable(FC_DRAW_SCRATCH+127999,1));
        assert(!fc_game_readable(FC_DRAW_SCRATCH+128000,1));
        fc_game_clear_scratch();
        assert(!fc_game_pointer(FC_DRAW_SCRATCH));
        fc_game_storage_end();
        assert(!fc_game_pointer(second) && !fc_game_pointer(FC_WORLD_START));
    }
    return 0;
}
