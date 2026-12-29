/* One roster and a live pulse. Actor hits can change the remaining
   targets, enable the forward projection or disable further links. */
#include "active_slots.h"
#include "record_setup.h"
#include "gameplay/weapons/area_pulse.h"
#include "dome_queries.h"
#include "resources/game_pool.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "strand_queries.h"
#include "audio/game_audio.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include <assert.h>

enum {
    PULSE=TEST_RECORD(0x5000), DOME=TEST_RECORD(0x5200), OWNER=TEST_RECORD(0x5400), PLAYER=TEST_RECORD(0x5800),
    A=TEST_RECORD(0x5c00), B=TEST_RECORD(0x6000), X=0x1100, Y=0x2200, Z=0x3300,
    FIRST=1<<2, LAST=1<<11, BOTH=FIRST|LAST
};
enum Change { KEEP, SHRINK, GROW, DISABLE_LINKS, ENABLE_PROJECTION };
typedef struct {
    int bound_x,bound_z,target_x;
    unsigned flags,pending,count;
    enum Change change;
    unsigned remaining;
    const char *order; /* A/B denote direct or linked hits, L denotes a link. */
} Contact;

/* Strict radius 4096 and strict outer box 8192. Only one actor can try
   the pending endpoints. A perpendicular direction is admissible. */
static const Contact cases[]={
    {4095,0,4096,0,FIRST,1,KEEP,0,"ALA"},
    {4096,0,4096,0,FIRST,1,KEEP,0,"LA"},
    {8191,0,4096,0,LAST,1,KEEP,LAST,""},
    {-8192,0,4096,0,FIRST,2,KEEP,0,"BLB"},
    {8192,0,4096,0,BOTH,1,KEEP,0,""},
    {0,0,4096,0,BOTH,0,KEEP,0,""},
    {4096,0,-4096,0,BOTH,2,KEEP,BOTH,"B"},
    {4096,0,4096,0,BOTH,2,KEEP,LAST,"LAB"},
    {4096,0,0,0,BOTH,1,KEEP,0,"LALA"},
    {4096,-1,-4096,4,FIRST,2,KEEP,0,"BLB"},
    {4096,0,-4096,4,FIRST,1,KEEP,0,"LA"},
    {4096,0,4096,0,FIRST,1,GROW,0,"LAB"},
    {0,0,4096,0,FIRST,2,SHRINK,0,"ALA"},
    {0,0,4096,0,FIRST,1,DISABLE_LINKS,FIRST,"A"},
    {4096,0,4096,0,BOTH,1,ENABLE_PROJECTION,0,"LALA"}
};
static struct {
    unsigned hits,links,turns,received,cues,releases,used;
    uint32_t values[512];
    char order[128];
    enum Change change;
} seen;
static void record(uint32_t value) {
    assert(seen.used<512);
    seen.values[seen.used++]=value;
}
void fc_release_dome(uint32_t dome) {
    assert(dome==DOME && !seen.releases);
    ++seen.releases;
}
void fc_pool_free(uint32_t state) {
    assert(state==PULSE && seen.releases==1);
    ++seen.releases;
}
void fc_repeat_sound(uint32_t actor,uint32_t event) {
    assert(actor==OWNER);
    seen.cues=event;
}
uint32_t fc_fixed_endpoint(const volatile uint32_t point[3],uint16_t width,
                           uint16_t radius,uint16_t flags) {
    assert(!width && !flags);
    record(radius);
    for (unsigned i=0;i<3;i++) record(point[i]);
    return 17;
}
uint32_t fc_actor_endpoint(uint32_t actor,uint32_t model,uint8_t selector,
                           uint16_t width,uint16_t radius,uint16_t flags) {
    assert(!model && selector==255 && !width && radius==24 && !flags);
    record(actor);
    return 29;
}
uint32_t fc_build_strand(uint32_t head,uint32_t tail,FcStrandStyle style) {
    assert(head==17);
    if (style.segments==32) {
        assert(tail==29);
        seen.order[seen.hits+seen.links++]='L';
    } else {
        assert(tail==17);
        if (style.segments==8) ++seen.turns;
        else { assert(style.segments==4);++seen.received; }
    }
    record(style.segments);
    return 1;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert(target==FC_ACTOR_ANIMATED && message.method==FC_HIT_IMPACT);
    assert(message.actor==A || message.actor==B);
    assert(message.impact && message.impact->id==17 && message.impact->source==OWNER);
    assert(message.impact->kind==8 && !message.extra);
    record(message.actor);
    record(message.impact->amount);
    seen.order[seen.hits+seen.links]=message.actor==A?'A':'B';
    if (!seen.hits++) switch (seen.change) {
    case KEEP: break;
    case SHRINK: fc_test_set_active_count(1); break;
    case GROW: fc_test_set_active_count(2); break;
    case DISABLE_LINKS: fc_set_u16(PULSE+PC_PULSE_FLAGS,PC_PULSE_ACTIVE); break;
    case ENABLE_PROJECTION: fc_set_u8(DOME+PC_DOME_FLAGS,FC_DOME_FORWARD); break;
    }
    return 0;
}

static void actor(uint32_t key,int bx,int bz,int tx) {
    fc_set_u32(key+PC_ACTOR_METHOD,FC_ACTOR_ANIMATED);
    fc_set_u32(key+PC_ACTOR_ID,key);
    fc_set_u8(key+PC_ACTOR_CLASS,5);
    fc_set_u8(key+PC_ACTOR_TEAM,2);
    fc_set_u32(key+PC_ACTOR_X,X+tx);
    fc_set_u32(key+PC_ACTOR_Y,Y+4096);
    fc_set_u32(key+PC_ACTOR_Z,Z);
    fc_set_u32(key+PC_ACTOR_BOUND_CENTER,X+bx);
    fc_set_u32(key+PC_ACTOR_CENTER_Y,Y);
    fc_set_u32(key+PC_ACTOR_CENTER_Z,Z+bz);
}
static void setup(Contact c) {
    fc_test_world_clear();
    fc_test_reset_active();
    memset(&seen,0,sizeof seen);
    seen.change=c.change;
    fc_set_u16(PC_AREA_LAST,UINT16_MAX);
    fc_set_u32(PC_PULSE_SLOTS,PULSE);
    fc_set_u32(PULSE+PC_PULSE_DOME,DOME);
    fc_set_u8(DOME+PC_DOME_FLAGS,c.flags);
    fc_set_u32(PULSE+PC_PULSE_OWNER,OWNER);
    fc_set_u32(PULSE+PC_PULSE_OWNER_ID,123);
    fc_set_u32(OWNER+PC_ACTOR_ID,123);
    fc_set_u16(OWNER+PC_ACTOR_NUMBER,17);
    fc_set_u8(OWNER+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
    fc_set_u8(OWNER+PC_ACTOR_TEAM,1);
    fc_set_u32(OWNER+PC_ACTOR_PLAYER,PLAYER);
    fc_set_u32(OWNER+48,65536);
    fc_set_u32(OWNER+76,65536);
    fc_set_u32(OWNER+56,0u-65536);
    fc_set_u32(OWNER+PC_ACTOR_X,X);
    fc_set_u32(OWNER+PC_ACTOR_Y,Y-4096);
    fc_set_u32(OWNER+PC_ACTOR_Z,Z);
    fc_set_u16(PULSE+PC_PULSE_RADIUS,256);
    fc_set_u16(PULSE+PC_PULSE_VELOCITY,16);
    fc_set_u16(PULSE+PC_PULSE_BOX_LIMIT,512);
    fc_set_u16(PULSE+PC_PULSE_AMOUNT,22);
    fc_set_u16(PULSE+PC_PULSE_FLAGS,PC_PULSE_ACTIVE|PC_PULSE_LINKS);
    for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;i++) {
        uint32_t point=PULSE+PC_PULSE_ENDPOINTS+PC_ENDPOINT_BYTES*i;
        fc_set_u8(point+PC_ENDPOINT_FLAGS,0xa0|((c.pending>>i)&1));
        fc_set_u32(point+PC_ENDPOINT_DY,i==2?0u-65536:65536);
    }
    fc_test_set_active_count(c.count);
    fc_test_set_active_slot(0,A);
    fc_test_set_active_slot(1,B);
    actor(A,c.bound_x,c.bound_z,c.target_x);
    actor(B,2048,1024,4096);
}
static unsigned pending(void) {
    unsigned bits=0;
    for (unsigned i=0;i<PC_PULSE_ENDPOINT_COUNT;i++) {
        uint32_t state=PULSE+PC_PULSE_FIRST_ENDPOINT_FLAGS+PC_ENDPOINT_BYTES*i;
        bits|=(fc_get_u8(state)&1u)<<i;
    }
    return bits;
}
int main(void) {
    assert(fc_test_world_begin());
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        setup(cases[i]);
        /* The sweep drops the stale reference but keeps its saved identity. */
        const uint32_t node=TEST_RECORD(0x7000);
        fc_set_u32(PC_AREA_POINTS+PC_AREA_LIST_FIRST,node);
        fc_set_u32(node+PC_AREA_SOURCE,OWNER);
        fc_set_u32(node+PC_AREA_SOURCE_ID,0x10000+123);
        fc_tick_area_weapons(0);
        assert(!strcmp(seen.order,cases[i].order));
        assert(pending()==cases[i].remaining);
        assert(!fc_get_u32(node+PC_AREA_SOURCE));
        assert(fc_get_u32(node+PC_AREA_SOURCE_ID)==0x10000+123);
        assert(!seen.turns && !seen.cues && !seen.releases);
    }
    setup(cases[5]);
    fc_set_u32(PC_MISSION_CLOCK,20);
    fc_set_u32(PULSE+PC_PULSE_WEAPON_SLOT,2);
    fc_set_u32(PULSE+PC_PULSE_INTERVAL,7);
    fc_set_u16(pc_ammo(PLAYER,2,FC_AMMO_BOOST),1);
    fc_random_seed(1);
    fc_tick_area_weapons(8);
    assert(seen.turns==12 && seen.cues==50);
    assert(fc_get_u32(PULSE+PC_PULSE_NEXT_DRAIN)==27);
    assert(!fc_get_u16(pc_ammo(PLAYER,2,FC_AMMO_BOOST)));
    assert(!(fc_get_u8(PULSE+PC_PULSE_FLAGS)&PC_PULSE_ACTIVE));
    fc_tick_area_weapons(8);
    assert(!fc_get_u16(PULSE+PC_PULSE_RADIUS));
    fc_set_u32(OWNER+PC_ACTOR_ID,124);
    fc_tick_area_weapons(8);
    assert(seen.releases==2 && !fc_get_u32(PC_PULSE_SLOTS));
    fc_game_storage_end();
    return 0;
}
