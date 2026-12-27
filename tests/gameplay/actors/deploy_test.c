/* A retracting gun can test its target from the other end of its path.
   Callbacks inspect that position and can update the weapon filter. */
#include <assert.h>
#include "audio/game_audio.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_hinge_frame.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/physics/floor.h"
#include "gameplay/weapons/actor_fire.h"
#include "gameplay/weapons/impact.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"

enum { ACTOR=0x10000,MODEL=0x10200,CLIP=0x10300,BOXES=0x10400,
       REQUEST=0x10500,DEF=0x10600,WEAPON=ACTOR+PC_DEPLOY_WEAPON };
static uint8_t arena[65536],angles[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x48]={angles,sizeof angles}
};
static unsigned draws,events,probes,commits,fired,elapsed,selected,sounds,impacts;
uint32_t fc_random_primary(void) { ++draws; return 13; }
uint32_t fc_common_actor_method(FcActorMessage m) {
    assert(m.actor==ACTOR);
    if (m.method==FC_ACTOR_INIT_METHOD) fc_set_u32(m.argument+8,DEF);
    return 17;
}
uint8_t fc_draw_actor(uint32_t actor,uint8_t groups) { assert(actor==ACTOR); return groups; }
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank) {
    assert(point[0]==100 && point[2]==300 && rank==-2);
    return 40;
}
void fc_model_point(const void *pose,const void *point,void *out) {
    assert(pose==fc_game_pointer(ACTOR+44) && point==fc_game_pointer(BOXES+8));
    assert(out==fc_game_pointer(ACTOR+92));
}
void fc_stop_actor_sound(int index) {
    assert(index==-2);
    fc_set_u32(ACTOR+36,0x400002);
    ++sounds;
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    assert(header==CLIP && state==ACTOR+200 && forward && !index);
}
void fc_init_cadence(uint32_t config,uint32_t weapon) {
    assert(config==DEF+36 && weapon==WEAPON);
    fc_set_u8(ACTOR+33,31);
}
uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    assert(state==ACTOR+200 && request==1);
    selected=index;
    if (index==5 || index==8) assert(flags);
    return 0;
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t ticks,uint32_t selector) {
    assert(actor==ACTOR && state==ACTOR+200 && !selector);
    elapsed=ticks;
    return events;
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    assert(instance==ACTOR+40 && frame==UINT32_MAX);
}
uint8_t fc_update_cadence(uint32_t weapon,uint32_t ticks,uint32_t actor,uint32_t parent,uint32_t commit) {
    assert(weapon==WEAPON && actor==ACTOR && ticks==1 && !parent);
    if (commit) ++commits;
    else {
        if (!fc_get_u8(actor+220)) {
            assert(fc_get_u32(actor+80)==110 && fc_get_u16(weapon+4)==0x10);
            fc_set_u16(weapon+4,0x22);
        } else fc_set_u8(actor+272,5);
        ++probes;
    }
    return 1;
}
uint8_t fc_fire_actor_weapon(uint32_t weapon,uint32_t actor,uint32_t parent,uint8_t commit) {
    assert(weapon==WEAPON && actor==ACTOR && parent==ACTOR && commit);
    ++fired;
    return 1;
}
void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode) {
    assert(actor==ACTOR && !overrides && !mode && selector==42 && mask==30);
    assert(fc_get_u16(actor+28)==1 && fc_get_u8(actor+220)==4);
    ++impacts;
}
static void reset(void) {
    memset(arena,0,sizeof arena);
    fc_set_u32(ACTOR+40,MODEL);
    fc_set_u32(MODEL+16,CLIP);
    fc_set_u32(MODEL+52,BOXES);
    fc_set_u32(ACTOR+204,CLIP);
    fc_set_u16(ACTOR+212,65535);
    fc_set_u32(ACTOR+80,100);
    fc_set_u32(ACTOR+88,300);
    fc_set_u32(ACTOR+244,100);
    fc_set_u32(ACTOR+256,10);
    fc_set_u32(ACTOR+240,10);
    fc_set_u32(ACTOR+232,5);
    fc_set_u32(WEAPON,DEF);
    fc_set_u16(WEAPON+4,0x15);
    events=0;
}
static uint32_t send(unsigned method) {
    unsigned arg=method==FC_ACTOR_INIT_METHOD?REQUEST:1;
    return fc_deployable_actor_method(fc_actor_message(method,ACTOR,arg,0));
}
static void tick(void) { assert(!send(FC_ACTOR_TICK_METHOD)); }
int main(void) {
    reset();
    fc_set_u8(DEF+52,8|64);
    fc_set_u8(DEF+53,1);
    fc_set_u16(DEF+54,2);
    fc_set_u16(DEF+58,3);
    fc_set_u16(DEF+60,-2);
    fc_set_u16(DEF+62,1);
    fc_set_u16(DEF+64,1);
    fc_set_u8(DEF+75,4);
    assert(send(FC_ACTOR_SIZE_METHOD)==276 && !send(FC_ACTOR_INIT_METHOD));
    assert(fc_get_u32(ACTOR+80)==68 && fc_get_u32(ACTOR+84)==88 && fc_get_u32(ACTOR+88)==348);
    assert(fc_get_u32(ACTOR+256)==32 && fc_get_u32(ACTOR+232)==1);
    assert(!fc_get_u8(ACTOR+33) && fc_get_u8(ACTOR+275)==31);
    assert(send(16)==5 && send(FC_ACTOR_DRAW_METHOD)==5);

    /* A missed final frame retains the displaced position and the
       callback's filter. A match merges back only the low three bits. */
    reset();
    fc_set_u8(ACTOR+221,128);
    tick();
    assert(probes==1 && fc_get_u32(ACTOR+80)==110 && fc_get_u16(WEAPON+4)==0x22);
    reset();
    fc_set_u8(ACTOR+221,128);
    fc_set_u16(CLIP+6,65535);
    tick();
    assert(probes==2 && fc_get_u32(ACTOR+80)==104 && fc_get_u16(WEAPON+4)==0x27);
    assert(fc_get_u8(ACTOR+220)==1 && fc_get_u16(ACTOR+226)==18000);
    tick();
    assert(fc_get_u32(ACTOR+236)==10 && fc_get_u16(ACTOR+226)==17999 && elapsed==5);
    tick();
    assert(fc_get_u32(ACTOR+236)==10 && !fc_get_u16(ACTOR+226) && !elapsed);
    fc_set_u16(ACTOR+224,1);
    tick();
    assert(fc_get_u8(ACTOR+220)==2 && fc_get_u16(ACTOR+226)==1 && draws==1);

    /* Commands compact in place. Manual mode freezes a positive timer. */
    reset();
    fc_set_u8(ACTOR+221,1|64);
    fc_set_u8(ACTOR+275,77);
    fc_set_u16(ACTOR+12,0x1254);
    fc_set_u16(ACTOR+14,0x0155);
    fc_set_u16(ACTOR+16,0x2056);
    tick();
    assert(fc_get_u16(ACTOR+12)==0x1254 && !fc_get_u8(ACTOR+14) && fc_get_u8(ACTOR+230)==32);
    assert(fc_get_u16(ACTOR+226)==18000 && fc_get_u8(ACTOR+33)==77);
    fc_set_u8(ACTOR+220,2);
    fc_set_u8(ACTOR+34,-2);
    fc_set_u32(ACTOR+36,0x400000);
    fc_set_u8(ACTOR+272,9);
    events=2;
    tick();
    assert(sounds==1 && fc_get_u32(ACTOR+36)==2 && !fc_get_u8(ACTOR+33));
    assert(elapsed==2 && probes==3 && selected==5);
    events=4;
    tick();
    assert(fired==1);
    fc_set_u32(MODEL+16,0);
    tick();
    assert(commits==1);

    reset();
    fc_set_u8(ACTOR+274,8);
    fc_set_u8(ACTOR+32,42);
    fc_set_u8(ACTOR+25,0xf0);
    assert(!send(FC_ACTOR_DEATH_METHOD) && !send(FC_ACTOR_DEATH_METHOD));
    assert(impacts==1 && selected==8);
    events=7;
    tick();
    assert(fc_get_u16(ACTOR+28)==65535 && fc_get_u8(ACTOR+220)==5);
    assert(send(FC_ACTOR_DEATH_METHOD)==17);
    return 0;
}
