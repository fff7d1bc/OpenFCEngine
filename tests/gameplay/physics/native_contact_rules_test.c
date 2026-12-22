#include <assert.h>
#include "gameplay/physics/native_contact.h"
#include "gameplay/player/native_locomotion.h"
#include "gameplay/physics/native_support.h"
#include "gameplay/physics/rewrite_contact_layout.h"

static void check_ring(void) {
    uint8_t count=0;
    unsigned slots[8]={0};
    for (unsigned i=0;i<256;i++) {
        FcContactInsert entry=fc_contact_insert(count);
        assert(entry.slot==i%8);
        slots[entry.slot]=i;
        count=entry.next;
        assert(count==(i+1)%256);
        assert(fc_contact_count(count)==(count<8?count:8));
        if (count==10) {
            const unsigned order[]={8,9,2,3,4,5,6,7};
            for (unsigned j=0;j<8;j++) assert(slots[j]==order[j]);
        }
    }
    assert(!fc_contact_count(count));
    assert(pc_contact_ring(0)==0x50e2e0 && pc_contact_ring(1)==0x50e324);
    assert(pc_contact_entry(pc_contact_ring(1),7)+8==PC_CONTACT_RING_END);
    assert(PC_CONTACT_RING_END==0x50e368);
}

static void check_boundaries(void) {
    assert(!fc_inside_extent(10,10) && !fc_inside_extent(-10,10));
    assert(fc_inside_extent(9,10) && fc_inside_extent(-9,10));
    assert(fc_inside_extent(0x80000000u,1));
    assert(!fc_inside_extent(0x80000000u,0x80000000u));
    /* Support uses inclusive edges and a 16:1 conversion. */
    assert(fc_inside_support_extent(64,3,1) && fc_inside_support_extent(32,3,1));
    assert(!fc_inside_support_extent(65,3,1) && !fc_inside_support_extent(31,3,1));
    assert(!fc_contact_separation(20,0,10,10));
    assert((int32_t)fc_contact_separation(19,0,10,10)<0);
    /* The diagonal approximation truncates 16 * 181 / 128 to 22. */
    assert(!fc_contact_separation(-16,16,11,11));
    assert(fc_contact_separation(16,-16,11,12)==UINT32_MAX);
    assert(fc_contact_height(-20,10)==10);
    assert(fc_contact_height(19,10)==9 && fc_contact_height(-19,10)==9);
    FcContact c=fc_contact_direction((FcVector){1,-1,2},0,1,2,3);
    assert(c.inside_x && c.inside_z && c.push.x==0x1200 && c.push.z==0x1200 && !c.push.y);
    c=fc_contact_direction((FcVector){1,-1,-3},0,1,2,3);
    assert(c.inside_x && !c.inside_z && !c.push.x && c.push.z==0u-0x2400);
    c=fc_contact_direction((FcVector){1,-1,-3},0x400,0,2,3);
    assert(!c.inside_x && !c.inside_z && c.push.x==0x4000 && c.push.y==0u-0x4000);
}

static void check_boxes(void) {
    assert(!fc_contact_first_box(0) && !fc_contact_first_box(1));
    assert(fc_contact_first_box(2)==1 && fc_contact_first_box(8)==1);
    assert(!fc_contact_first_box(UINT32_MAX));
    assert(pc_contact_boxes(0x200,0)==0x208);
    assert(pc_contact_boxes(0x200,3)==0x238);
    assert(pc_contact_boxes(0x200,-1)==0x1f8);
    /* Center -32, half-extent 16 and three world units of padding. */
    assert(fc_contact_point_axis(-50,-2,1,3) && fc_contact_point_axis(-14,-2,1,3));
    assert(!fc_contact_point_axis(-51,-2,1,3) && !fc_contact_point_axis(-13,-2,1,3));
    assert(!fc_contact_point_axis(-32,-2,0,0));
    assert(fc_contact_point_axis(0x80000000u,0,1,0));

    assert((FC_FIRST_RADIAL|FC_SECOND_RADIAL)==0x10001);
    assert(!fc_contact_single_hit(FC_BOXES_FIRST,UINT32_MAX));
    assert(!fc_contact_single_hit(FC_BOXES_SECOND,UINT32_MAX));
    assert(fc_contact_single_hit(FC_BOXES_FIRST,0)==0x80000001u);
    assert(fc_contact_single_hit(FC_BOXES_SECOND,0)==0x00018000u);
    for (unsigned first=0;first<8;first++) {
        uint32_t first_bit=0x80000000u>>first;
        assert(fc_contact_single_hit(FC_BOXES_FIRST,first)==(first_bit|1));
        for (unsigned second=0;second<8;second++) {
            uint32_t second_bit=0x8000u>>second;
            uint32_t projection=second_bit<<16;
            uint32_t shift=fc_contact_part_shift(FC_BOXES_SECOND,second);
            assert(fc_contact_single_hit(FC_BOXES_SECOND,second)==(second_bit|0x10000));
            /* A reverse hit is insufficient if only other pairs passed. */
            assert(!fc_contact_confirm_pair(0,first,second,shift).hits);
            assert(!fc_contact_confirm_pair(~projection,first,second,shift).hits);
            FcContactPair pair=fc_contact_confirm_pair(projection,first,second,shift);
            assert(pair.first==first_bit && pair.hits==(first_bit|second_bit));
        }
    }
    /* A saved projection index of 2 still selects bit 29 when the
       independent output shift has reached 10. */
    FcContactPair pair=fc_contact_confirm_pair(0x20000000u,1,2,10);
    assert(pair.first==0x40000000 && pair.hits==0x40000400);
    /* Keep PC variable shift semantics even for a nonstandard index. */
    assert(fc_contact_single_hit(FC_BOXES_FIRST,32)==0x80000001u);
    assert(fc_contact_single_hit(FC_BOXES_SECOND,16)==0x80010000u);
}

static void check_transport(void) {
    /* No player input. A translating platform followed by a quarter
       turn moves the rider from (110,210) to (120,193). */
    FcCarryAxis x=fc_carry_axis(110,100,110);
    FcCarryAxis z=fc_carry_axis(210,200,203);
    assert(x.delta==10 && x.position==120 && z.delta==3 && z.position==213);
    assert(fc_carry_axis(x.position,10,10).position==120);
    assert(fc_carry_axis(z.position,10,-10).position==193);
    assert(fc_carry_axis(0xfffffffe,0xffffffff,2).position==1);
    assert(fc_carry_turn(-1,0)==1 && fc_carry_turn(4095,0)==0u-4095);
    assert(FC_SUPPORT_UNSAMPLED==9999);
    for (int32_t i=INT16_MIN;i<=INT16_MAX;i++) {
        uint32_t turn=fc_carry_turn(i,1024);
        FcRiderHeading r=fc_carry_heading(256,turn);
        assert(r.combined==(uint16_t)(1280-i));
        assert(r.heading==(unsigned)(1280-i+32768)%4096);
    }
}

int main(void) {
    check_ring();
    check_boundaries();
    check_boxes();
    check_transport();
}
