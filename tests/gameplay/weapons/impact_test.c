/* Exercise real actor death and impact IDs. A callback may replace a
   definition or change the effect bank for a subsequent channel. */
#include <assert.h>
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "wreckage_queries.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/weapons/impact.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"

enum { ACTOR=0x10000,SHOT=0x10200,FIRST=0x10400,SECOND=0x10420,SLOT=0x4a0f70+4*15 };
static uint8_t arena[65536],world[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x4a]={world,sizeof world}
};
static unsigned requests,tags,lookups,retired,remains;
static uint8_t records[5],banks[5],wrecks[5];
static int swap_on_send,inspect_placement;

static uint32_t draws(void) {
    return FC_RING_WORDS-fc_random_snapshot().stream[0].cursor;
}
static void observe_impact(uint32_t part,uint32_t effect) {
    assert(fc_wreckage_tag(FC_ACTOR_CARRIER,0,part,0)==effect);
    assert(part==ACTOR && tags==requests);
    wrecks[tags++]=effect;
}
void fixture_emit_impact(uint8_t selector,uint32_t actor,const void *data,uint16_t mask,uint32_t mode) {
    fc_emit_impact(selector,actor,data,mask,mode);
}
uint32_t fc_check_end_actor(uint32_t actor);
_Bool fc_check_player_loss(uint32_t actor,_Bool effects);
uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *overrides,uint32_t bank,uint32_t handler) {
    assert(owner==ACTOR && !handler && requests<5 && code<256);
    banks[requests]=bank;
    records[requests++]=code;
    if (swap_on_send) {
        fc_set_u32(SLOT,SECOND);
        fc_set_u8(ACTOR+22,FC_CLASS_PLAYER);
    }
    if (inspect_placement) {
        const uint32_t *p=overrides;
        assert(p && ((const uint8_t *)p)[73]==2);
        assert(p[1]==6 && p[2]==UINT32_MAX && p[3]==0x80000000);
        assert(p[16]==0xcafe);
        assert(!fc_check_end_actor(ACTOR));
        fc_set_u32(ACTOR+116,0x10001);
    } else assert(!overrides);
    /* Allocation failure must not trigger a retry for an existing ID. */
    return 0;
}
uint32_t fc_find_actor_by_id(uint32_t identity) {
    assert(!identity && (fc_get_u32(ACTOR+36)&0x01000010)==0x01000010);
    ++lookups;
    return SHOT;
}
uint32_t fc_create_remains(uint32_t actor) {
    assert(actor==ACTOR && !retired);
    ++remains;
    return 0;
}
void fc_retire_actor(uint32_t actor) {
    assert(actor==ACTOR && remains==1);
    ++retired;
}

static void reset(void) {
    memset(arena,0,sizeof arena);
    fc_set_u32(SLOT,FIRST);
    fc_set_u8(ACTOR+22,FC_CLASS_COMPOUND_PART);
    requests=lookups=retired=remains=tags=0;
    fc_random_seed(7); /* First the normal choice, then the alternate. */
    swap_on_send=inspect_placement=0;
}

static void channels(void) {
    for (unsigned mask=0;mask<32;mask++) {
        for (unsigned ids=0;ids<32;ids++) {
            reset();
            for (unsigned i=0;i<5;i++)
                if (ids&(1u<<i)) fc_set_u8(FIRST+4+4*i,i+1);
            fc_emit_impact(15,ACTOR,NULL,mask|0xffe0,1);
            unsigned selected=mask&ids,count=0;
            if (!selected) selected=ids&1;
            for (unsigned i=0;i<5;i++) {
                if (!(selected&(1u<<i))) continue;
                assert(records[count]==i+1 && wrecks[count]==i+1 && !banks[count]);
                ++count;
            }
            assert(count==requests && count==tags && !draws());
        }
    }
}

static void live_ids(void) {
    for (unsigned policy=0;policy<256;policy++) {
        for (unsigned bit=0;bit<2;bit++) {
            reset();
            fc_random_seed(bit?1:7);
            fc_set_u8(FIRST+24,policy);
            fc_set_u8(FIRST+4,3);
            fc_set_u8(FIRST+26,6);
            fc_emit_impact(15,ACTOR,NULL,1,2);
            assert(draws()==!(policy&1) && requests==1);
            assert(records[0]==((draws() && bit)?6:3));
        }
    }
    reset();
    fc_set_u8(FIRST+26,7);
    fc_emit_impact(15,ACTOR,NULL,1,2);
    assert(requests==1 && draws()==2 && records[0]==7);

    reset();
    swap_on_send=1;
    fc_set_u8(FIRST+8,11);
    fc_set_u8(FIRST+12,12);
    fc_set_u8(SECOND+12,14);
    fc_emit_impact(15,ACTOR,NULL,6,2);
    assert(requests==2 && !draws() && tags==1 && wrecks[0]==11);
    assert(records[0]==11 && records[1]==14 && !banks[0] && banks[1]);

    reset();
    fc_set_u8(FIRST+4,8);
    fc_set_u8(FIRST+26,9);
    fc_emit_impact(15,ACTOR,NULL,1,0);
    fc_emit_impact(15,ACTOR,NULL,1,0x100);
    assert(requests==2 && records[0]==9 && records[1]==8 && !draws());
    fc_set_u32(SLOT,0);
    fc_emit_impact(15,ACTOR,NULL,1,2);
    assert(requests==2 && !draws());
    fc_set_u32(ACTOR+36,0x40000);
    fc_emit_impact(15,ACTOR,NULL,1,0);
    assert(requests==3 && !records[2]);
    fc_set_u8(ACTOR+32,77);
    fc_emit_impact(15,ACTOR,NULL,1,2);
    assert(requests==4 && records[3]==77 && !draws());
}

/* The pilot handles recovery. A quiet loss still notifies the remains
   factory, but it cannot request an explosion or unlink the pilot. */
static void quiet_loss(void) {
    reset();
    fc_set_u32(ACTOR+140,0x40000000);
    fc_set_u32(ACTOR+116,0x1234);
    fc_set_u8(ACTOR+32,15);
    assert(fc_check_player_loss(ACTOR,0));
    assert(!fc_check_end_actor(ACTOR));
    assert(lookups==1 && remains==1 && !retired && !requests && !draws());
}

static void shot_death(void) {
    reset();
    fc_set_u32(ACTOR+140,0x40000000);
    fc_set_u8(ACTOR+32,15);
    fc_set_u8(ACTOR+25,0x10);
    fc_set_u8(FIRST+8,26);
    fc_set_u8(SHOT+22,FC_CLASS_SHOT);
    fc_set_u16(SHOT+26,0xcafe);
    fc_set_u32(SHOT+120,6);
    fc_set_u32(SHOT+124,UINT32_MAX);
    fc_set_u32(SHOT+128,0x80000000);
    inspect_placement=1;
    assert(fc_check_end_actor(ACTOR));
    assert(!fc_check_end_actor(ACTOR));
    assert(lookups==1 && remains==1 && retired==1 && requests==1 && records[0]==26 && !draws());
}
int main(void) {
    fc_trace_wreckage(NULL,observe_impact);
    channels();
    live_ids();
    quiet_loss();
    shot_death();
    return 0;
}
