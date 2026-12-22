/* Run the collision and scheduling rules without a guest or renderer. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "gameplay/physics/native_contact_bounds.h"
#include "gameplay/actors/native_schedsvc.h"
#include "rendering/view/native_view_grid.h"
#include "rendering/view/rewrite_view_layout.h"

static void pulse(void) {
    for (unsigned tick=0;tick<1024;++tick) {
        unsigned n=(tick%512)/8;
        unsigned level=n<32?n+8:71-n;
        if (level>31) level=31;
        FcPalettePulse p=fc_actor_pulse(tick);
        assert(p.level==level && p.half==level/2);
        assert(p.full==level*0x80000u);
        assert(p.pulse==level*0x800u);
        assert(p.tint==((level*65536u+(level/2)*257u)*2048u));
    }
}

static void areas(void) {
    for (unsigned a=0;a<256;++a)
        for (unsigned b=0;b<256;++b) {
            unsigned origin=a+256*b;
            FcContactArea s=fc_contact_area(origin,b,a,1);
            assert(s.width==20 && s.height==20 && s.z==4*a && s.x==4*b);
            FcContactArea r=fc_contact_area(origin,b,a,0);
            unsigned border=4*(a<b?a:b),end=4*(a>b?a:b)+20;
            assert(r.z==border && r.x==border && r.width==end-border && r.height==end-border);
        }
    FcContactArea r=fc_contact_area(0x87f90411,40,1,0);
    assert(r.z==68 && r.x==4 && r.width==112 && r.height==32);
}

static void visible_edge(void) {
    for (int position=-32;position<=32;++position)
        for (int camera=-31;camera<=31;++camera)
            for (int radius=0;radius<=16;++radius) {
                int edge=camera;
                if (edge<position-radius) edge=position-radius;
                if (edge>position+radius) edge=position+radius;
                assert(fc_contact_edge(position,camera,radius)==(uint32_t)edge);
            }
    /* The original signed comparison treats abs(INT_MIN) as negative. */
    assert(fc_contact_edge(0x80000000u,0,1)==0);
    assert(fc_contact_edge(0xffffffffu,0,0)==0xffffffffu);
    for (uint32_t x=0;x<16;++x)
        for (uint32_t z=0;z<16;++z) {
            uint32_t bit=1u<<(15-(x%4)*4-(z%4));
            assert(fc_contact_bit(x*32768,z*32768)==bit);
            assert(fc_contact_bit(x*32768+32767,z*32768+32767)==bit);
        }
}

static void view_grid(void) {
    /* Different origins and a single visible bit make swapped axes visible.
       Tile (1,3), cell (2,1) within that tile, relative to (7,11). */
    FcContactArea area=fc_contact_area((7u<<8)|11u,0,0,1);
    uint32_t x=8*131072+2*32768, z=14*131072+32768;
    uint32_t row=fc_view_tile(x,7),column=fc_view_tile(z,11);
    assert(row==1 && column==3 && fc_contact_bit(x,z)==0x40);
    assert(pc_view_record(0,row,column)==0x50dc80+160);
    assert(pc_view_record(1,row,column)==0x50dc80+660);
    assert(fc_view_cell(x,area.x)==6 && fc_view_cell(z,area.z)==13);
    assert(fc_view_tile(UINT32_MAX,0)==UINT32_MAX);
    assert(fc_view_cell(-32769,0)==(uint32_t)-2);
    assert(!fc_view_contains(-1,20) && !fc_view_contains(0,-1));
    assert(fc_view_contains(19,20) && !fc_view_contains(20,20));
    /* A center just outside the grid may still be visible. */
    uint32_t outside=(area.x+area.height)*32768;
    assert(!fc_view_contains(fc_view_cell(outside,area.x),area.height));
    assert(fc_view_tile(fc_contact_edge(outside,x,1),7)==4);
    for (uint32_t flags=0;flags<512;flags++) {
        assert(fc_contact_eligible(flags,0)==((flags&0x104)==0x100));
        assert(fc_contact_eligible(flags,1)==((flags&4)==0));
    }
    assert(pc_grid_node(1)==0x4a31c0);
    assert(pc_grid_node(256)==PC_VIEW_CENTERS);
}

static void active_events(void) {
    for (unsigned hp=0;hp<=UINT16_MAX;hp++) {
        FcActiveUpdate event=fc_active_update(hp,0xdeadffff);
        if (hp>32767) assert(event.event==FC_ACTIVE_DEATH && event.flags==0xdeadffff);
        else assert(event.event==FC_ACTIVE_SIGNAL && event.flags==0xdeadbfff);
        event=fc_active_update(hp,0xffbb33aa);
        assert(event.event==(hp>32767?FC_ACTIVE_DEATH:FC_ACTIVE_NONE));
        assert(event.flags==0xffbb33aa);
    }
    /* The next actor can inherit the upper half from a death callback.
       Combine damage marks and ignore the unrelated low nibble. */
    for (unsigned byte=0;byte<256;++byte)
        assert(fc_actor_signal_channel(0x9fe5ffffu,byte)==0x9fe50000u+2*(byte/16));
    uint8_t marks=fc_hit_effect(2).mark|fc_hit_effect(16).mark;
    assert(fc_actor_signal_channel(0x1234fedc,marks|15)==0x12340012);

    /* Death leaves the notice intact. If health subsequently reaches
       zero, consume it once and preserve all the other actor flags. */
    FcActiveUpdate step=fc_active_update(UINT16_MAX,FC_ACTOR_HIT|FC_ACTOR_INJURY_PENDING);
    assert(step.event==FC_ACTIVE_DEATH);
    step=fc_active_update(0,step.flags);
    assert(step.event==FC_ACTIVE_SIGNAL && step.flags==FC_ACTOR_HIT);
    assert(fc_active_update(0,step.flags).event==FC_ACTIVE_NONE);
}

static unsigned checks,match;
static int player_matches(unsigned slot) {
    assert(slot==checks++);
    return (match>>slot)&1;
}
static void ownership(void) {
    for (match=0;match<8;match++) {
        checks=0;
        enum FcOrderOwner recipient=fc_request_owner(match&4,player_matches);
        assert(recipient==(match&4?FC_ORDER_CPU:match&1?FC_ORDER_FIRST:
                           match&2?FC_ORDER_SECOND:FC_ORDER_NONE));
        assert(checks==(match&4?0u:match&1?1u:2u));
    }
    assert(fc_release_owner(1,1)==FC_ORDER_CPU);
    assert(fc_release_owner(1,0)==FC_ORDER_FIRST);
    assert(fc_release_owner(0,1)==FC_ORDER_FIRST);
    assert(fc_release_owner(0,0)==FC_ORDER_SECOND);
    for (unsigned kind=0;kind<256;kind++) {
        FcOrderCategory category=fc_order_category(kind);
        assert(category.valid==(kind>=1 && kind<=4));
        assert(category.index==kind-1u);
    }
}

typedef struct {
    uint16_t left,live;
    unsigned mode,program,n;
    char log[16];
} Spawn;
static void record(Spawn *s,char c) {
    assert(s->n+1<sizeof s->log);
    s->log[s->n++]=c;
}
static void remaining(void *ctx,uint16_t value) {
    Spawn *s=ctx;
    record(s,'u');
    s->left=value;
}
static void increment(void *ctx) {
    Spawn *s=ctx;
    record(s,'i');
    s->live++;
}
static uint32_t mode(void *ctx) {
    Spawn *s=ctx;
    record(s,'m');
    return s->mode;
}
static void account(void *ctx) { record(ctx,'p'); }
static void create(void *ctx) {
    Spawn *s=ctx;
    record(s,'c');
    s->program=987;
}
static void action(void *ctx) {
    Spawn *s=ctx;
    assert(s->program==987);
    record(s,'a');
}
static void commit(void) {
    Spawn s={0};
    FcActorOrder ops={&s,remaining,increment,mode,account,create,action};
    for (unsigned budget=0;budget<=UINT16_MAX;budget++) {
        int uses=budget>0 && budget<=32767;
        s=(Spawn){.left=budget,.live=65535,.mode=1};
        fc_commit_order(&ops,s.left);
        assert(!strcmp(s.log,uses?"uimpca":"impca"));
        assert(s.left==budget-uses && !s.live);
    }
    s=(Spawn){.left=2,.mode=2};
    fc_commit_order(&ops,s.left);
    assert(!strcmp(s.log,"uimca") && s.left==1 && s.live==1);
    /* A saved continuation at the creation stage must never account
       for the actor twice or overwrite a previously consumed use. */
    s=(Spawn){.left=9,.live=2,.mode=1};
    fc_finish_order(&ops);
    assert(!strcmp(s.log,"ca") && s.left==9 && s.live==2);
}

static void pair_approach(void) {
    /* Test the mask bits independently, including mixed ownership.
       A query by itself never requests a geometry test. */
    assert(!fc_pair_candidate(0x800000));
    assert(!fc_pair_candidate(~0x2200u));
    assert(fc_pair_candidate(0x200) && fc_pair_candidate(0x2000));
    assert(fc_pair_in_range(16383) && !fc_pair_in_range(16384));
    assert(fc_pair_in_range(0x80000000u) && !fc_pair_in_range(0x7fffffffu));
    const uint32_t first=0x800240,second=0x40002000;
    FcPairApproach a=fc_pair_approach(first|second,6144);
    assert(!a.remember && !a.test_shapes && a.nearest_gap==6144);
    a=fc_pair_approach(first|second,6143);
    assert(a.remember && !a.test_shapes && a.nearest_gap==6143);
    a=fc_pair_approach(first|second,0);
    assert(a.remember && !a.test_shapes && a.nearest_gap==0);
    a=fc_pair_approach(first|second,UINT32_MAX);
    assert(a.remember && a.test_shapes && a.nearest_gap==0);
    a=fc_pair_approach(0x40002040,UINT32_MAX);
    assert(!a.remember && !a.test_shapes && a.nearest_gap==UINT32_MAX);
    assert(!fc_pair_approach(0x240,0).remember);
    assert(!fc_pair_approach(0x40000200,0).remember);
    assert(fc_pair_approach(0x200,0x80000000u).test_shapes);
    assert(fc_pair_other_hit(0x82010003u)==0x00038201);
    for (unsigned i=0;i<32;++i) {
        uint32_t bit=1u<<i;
        assert(fc_pair_other_hit(bit)==(1u<<(i^16)));
    }
}

/* Suppose the reverse pass found parts 1 and 2 of the first model
   against part 3 of the second. Both need a matching forward hit. */
static void contact_masks(void) {
    uint32_t shift=fc_contact_part_shift(FC_BOXES_SECOND,3);
    uint32_t forward=fc_contact_projection_bit(3);
    FcContactPair one=fc_contact_confirm_pair(forward,1,3,shift);
    FcContactPair two=fc_contact_confirm_pair(forward,2,3,shift);
    assert(!fc_contact_confirm_pair(fc_contact_projection_bit(2),2,3,shift).hits);
    uint32_t hit=one.hits|two.hits;
    uint32_t reply=fc_pair_other_hit(hit);
    assert(hit==0x60001000 && reply==0x10006000);
    printf("Parts 1 and 2 touch part 3. First actor sees %04x | %04x, second sees %04x | %04x.\n",
           (unsigned)(hit>>16),(unsigned)(hit&0xffff),(unsigned)(reply>>16),(unsigned)(reply&0xffff));
}

int main(void) {
    pair_approach();
    contact_masks();
    pulse();
    active_events();
    ownership();
    commit();
    areas();
    visible_edge();
    view_grid();
    return 0;
}
