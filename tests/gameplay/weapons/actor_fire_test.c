/* Exercise actor probes and commits, player point shots and live chain
   damage. Positions deliberately differ from model contact centers. */
#include "active_slots.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "audio/game_audio.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/combat/damage.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/physics/terrain_ray.h"
#include "actor_fire.h"
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/player_fire.h"
void fc_test_fire_special(uint32_t actor,unsigned slot,uint8_t effect);
#include "projectile_requests.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "math/native_rng.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "strand_queries.h"

enum {
    ACTOR=0x10000,TARGET=0x10200,WEAPON=0x10400,CONFIG=0x10500,STATE=0x10600,
    EXTRA=0x10a00,SECOND=0x10c00,THIRD=0x10e00,DEFINITION=PC_WEAPON_TABLE,BOOST=DEFINITION+36,
    ROOTS=0x12000,CUSTOM=0x13000
};
static uint8_t arena[65536],weapons[65536],world[65536],active[65536],effects[65536],angles[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x4c]={weapons,sizeof weapons},[0x4a]={world,sizeof world},[0x50]={active,sizeof active},
    [0x51]={effects,sizeof effects},[0x48]={angles,sizeof angles}
};
static unsigned draws,sounds,launches,rays,blocked,hits,strands,points,requests,actor_links;
static uint32_t model,last_point;
static uint8_t action;

uint32_t fc_random_primary(void) { ++draws; return 60; }
void fc_sound_point(uint32_t code,uint32_t x,uint32_t z) {
    assert(code==50 && x==10 && z==30);
    ++sounds;
}
void fc_model_socket(uint32_t instance,uint32_t slot,void *out) {
    assert(!slot);
    model=instance;
    memcpy(out,(uint32_t[]){4,5,6},12);
}
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    assert(((const uint32_t *)start)[0]==4 && !height && mode==1);
    last_point=((const uint32_t *)end)[0];
    ++rays;
    if (blocked && hit) memcpy(hit,(uint32_t[]){40,50,60},12);
    return blocked;
}
static unsigned beam_casts;
uint32_t fc_cast_player_beam(const uint32_t origin[3],const uint32_t aim[3],uint32_t hit[3]) {
    ++beam_casts;
    return fc_cast_ray(origin,aim,hit,NULL,1);
}
FcShotSpec fc_shot_spec(uint32_t amount) {
    assert(amount==CONFIG+12);
    return (FcShotSpec){.amount=14};
}
uint32_t fc_launch_shot(const FcShotLaunch *launch) {
    assert(launch->spec.amount==14 && launch->source==ACTOR && launch->subtype==action);
    assert(launch->position[0]==4 && launch->position[1]==5 && launch->position[2]==6);
    assert(launch->target==(action==3?TARGET:0));
    if (action==15) assert(!(launch->direction[0]|launch->direction[1]|launch->direction[2]));
    ++launches;
    return 0;
}
uint32_t fc_launch_split(const FcFieldLaunch *l,uint32_t t,const volatile uint32_t p[3],uint8_t k,uint8_t e) {
    (void)l; (void)t; (void)p; (void)k; (void)e; abort();
}
uint32_t fc_launch_mine(const FcFieldLaunch *l,const volatile uint32_t v[3],int absolute) {
    (void)l; (void)v; (void)absolute; abort();
}
uint32_t fc_launch_burst(const FcFieldLaunch *l) { (void)l; abort(); }
void fc_high_arc(uint32_t speed,volatile uint32_t out[3],const volatile uint32_t origin[3],
                 const volatile uint32_t target[3],uint32_t gravity) {
    (void)speed; (void)out; (void)origin; (void)target; (void)gravity; abort();
}
void fc_lead_point(const volatile uint32_t origin[3],volatile uint32_t out[3],uint32_t speed,uint32_t reach,
                   const volatile uint32_t target[3],const volatile uint32_t direction[3],uint32_t motion) {
    (void)origin; (void)out; (void)speed; (void)reach; (void)target; (void)direction; (void)motion; abort();
}
void fc_repeat_sound(uint32_t actor,uint32_t event) {
    assert(actor==ACTOR && event==13);
    fc_set_u16(STATE+138,0);
    fc_set_u32(STATE+108,0);
}
uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *placement,uint32_t bank,uint32_t handler) {
    assert(!owner && !handler && placement && bank==1);
    const uint8_t *p=placement;
    if (p[73]==5) assert(code==77 && ((const uint32_t *)p)[4]==(blocked?40:10));
    else assert(p[73]==96 && code==82 && ((const uint32_t *)p)[17]==STATE+376);
    ++requests;
    return 0;
}
void fc_shot_point(uint32_t source,uint32_t parent,uint32_t target,uint32_t instance,uint8_t socket,uint32_t amount) {
    assert(source==ACTOR && parent==ACTOR && target==TARGET && !socket);
    assert(amount==BOOST+12 && instance==STATE+376);
    ++points;
}
void fc_shot_chain(uint32_t actor,uint32_t target,uint32_t instance,uint8_t socket,uint32_t amount) {
    (void)actor; (void)target; (void)instance; (void)socket; (void)amount; abort();
}
int fc_area_effect(uint32_t actor,uint32_t amount,uint32_t variant) {
    (void)actor; (void)amount; (void)variant; abort();
}
void fc_emit_bolt(uint32_t span,int16_t width,uint32_t speed,uint32_t colour,
                  const volatile uint32_t start[3],const volatile uint32_t end[3]) {
    (void)span; (void)width; (void)speed; (void)colour; (void)start; (void)end; abort();
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage m) {
    assert(!target && m.method==14 && m.impact->kind==8 && m.impact->source==ACTOR);
    assert(m.actor==(hits==0?TARGET:hits==1?EXTRA:SECOND) && m.impact->amount==44+hits);
    ++hits;
    return 0;
}
uint32_t fc_fixed_endpoint(const volatile uint32_t p[3],uint16_t w,uint16_t r,uint16_t flags) {
    assert(!w && r==22 && !flags);
    return p[0];
}
uint32_t fc_actor_endpoint(uint32_t actor,uint32_t instance,uint8_t selector,uint16_t w,uint16_t r,uint16_t flags) {
    assert(!instance && selector==255 && !w && r==22 && !flags);
    assert(actor==(actor_links%2?(actor_links==1?EXTRA:SECOND):TARGET));
    ++actor_links;
    return actor;
}
uint32_t fc_build_strand(uint32_t head,uint32_t tail,FcStrandStyle style) {
    if (head==TARGET) {
        assert(style.segments==12 && tail!=TARGET);
        fc_set_u16(BOOST+12,44+hits);
    } else assert(head==4 && style.segments==25 && tail==(blocked?40:10));
    ++strands;
    return 0;
}
static void actor_fire(void) {
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    fc_set_u32(WEAPON,CONFIG);
    fc_set_u32(WEAPON+PC_CADENCE_TARGET,TARGET);
    fc_set_u32(WEAPON+PC_CADENCE_TARGET_ID,7);
    fc_set_u16(WEAPON+PC_CADENCE_CHARGES,1);
    fc_set_u8(WEAPON+PC_CADENCE_PENDING,1);
    fc_set_u16(WEAPON+PC_CADENCE_TICKS,80);
    fc_set_u8(CONFIG+1,action=3);
    fc_set_u8(CONFIG+28,50);
    fc_set_u32(ACTOR+80,10);
    fc_set_u32(ACTOR+88,30);
    fc_set_u32(TARGET+PC_ACTOR_ID,0x10007);
    fc_set_u32(TARGET+92,10);
    /* A reused slot fails before reading the muzzle. Only a committed
       rejection consumes a random draw and reschedules the burst. */
    assert(!fc_fire_actor_weapon(WEAPON,ACTOR,0,0));
    assert(!model && !draws && !rays && !sounds && !launches);
    assert(fc_get_u8(WEAPON+PC_CADENCE_PENDING) && !fc_get_u16(WEAPON+PC_CADENCE_SHOTS));
    assert(fc_get_u16(WEAPON+PC_CADENCE_TICKS)==80);
    assert(!fc_fire_actor_weapon(WEAPON,ACTOR,0,1));
    assert(!model && draws==1 && !rays && !sounds && !launches);
    assert(!fc_get_u8(WEAPON+PC_CADENCE_PENDING) && fc_get_u16(WEAPON+PC_CADENCE_SHOTS)==1);
    assert(fc_get_u16(WEAPON+PC_CADENCE_TICKS)==76 && fc_get_u16(WEAPON+PC_CADENCE_CHARGES)==1);
    assert(fc_get_u32(WEAPON+PC_CADENCE_TARGET)==TARGET && fc_get_u32(WEAPON+PC_CADENCE_TARGET_ID)==7);
    fc_set_u32(WEAPON+PC_CADENCE_TARGET_ID,0x10007);
    blocked=1;
    assert(!fc_fire_actor_weapon(WEAPON,ACTOR,0,0));
    assert(!sounds && rays==1 && draws==1 && last_point==10);
    blocked=0;
    assert(fc_fire_actor_weapon(WEAPON,ACTOR,0,0));
    assert(sounds==1 && !launches && fc_get_u16(WEAPON+PC_CADENCE_CHARGES)==1);
    assert(fc_fire_actor_weapon(WEAPON,ACTOR,0,1));
    assert(sounds==2 && launches==1 && !fc_get_u16(WEAPON+PC_CADENCE_CHARGES));
    /* With no target, the last saved ID no longer blocks untargeted fire. */
    fc_set_u32(WEAPON+PC_CADENCE_TARGET,0);
    fc_set_u8(CONFIG+1,action=15);
    assert(fc_fire_actor_weapon(WEAPON,ACTOR,0,1));
    assert(launches==2 && fc_get_u16(WEAPON+PC_CADENCE_CHARGES)==65535);
    fc_set_u8(CONFIG+1,action=9);
    assert(!fc_fire_actor_weapon(WEAPON,ACTOR,0,1));
    assert(draws==2 && fc_get_u16(WEAPON+PC_CADENCE_CHARGES)==65535);
}
/* The two forward vectors produce exactly 61999 and 62000 after the
   per-axis fixed products. Probe a forward shot without spending it. */
static void angles_at_limit(void) {
    fc_set_u8(CONFIG+1,7);
    fc_set_u32(ACTOR+68,63742);
    for (unsigned strict=0;strict<=1;strict++) {
        fc_set_u16(WEAPON+4,1|(strict?0x800:0));
        for (int dot=61999;dot<=62000;dot++) {
            fc_set_u32(ACTOR+72,dot==61999?363:444);
            int pass=fc_fire_actor_weapon(WEAPON,ACTOR,0,0);
            assert(pass==(strict && dot==62000));
            printf("Front excluded, strict aim %s, alignment %d -> %s\n",
                   strict?"on":"off",dot,pass?"pass the angle check":"reject");
        }
    }
    assert(draws==2 && launches==2 && sounds==4);
}
static void special(unsigned kind) {
    fc_set_u32(ACTOR+172,STATE);
    fc_set_u32(STATE+108,TARGET);
    fc_set_u16(STATE+138,2);
    fc_set_u16(STATE+132,1);
    fc_set_u8(STATE+144,7);
    fc_set_u8(BOOST,kind);
    fc_set_u8(BOOST+28,13);
    fc_set_u16(BOOST+12,44);
    fc_set_u8(BOOST+26,77);
    fc_set_u8(BOOST+27,81);
    unsigned before=beam_casts;
    fc_test_fire_special(ACTOR,0,8);
    assert(beam_casts==before+1);
}
int main(void) {
    actor_fire();
    angles_at_limit();
    fc_set_u32(PC_WEAPON_COUNT,1);
    fc_set_u8(DEFINITION,7);
    special(14);
    assert(model==STATE+376+76 && points==1 && !requests && !hits);
    fc_set_u32(pc_shot_effect(1,81),CUSTOM);
    fc_set_u8(CUSTOM+4,0x58);
    fc_set_u8(CUSTOM+21,82);
    fc_set_u8(CUSTOM+30,255);
    fc_set_u16(CUSTOM+54,25);
    fc_set_u16(CUSTOM+72,22);
    fc_test_set_active_count(3);
    for (unsigned i=0;i<3;i++) {
        uint32_t extra=EXTRA+512*i;
        fc_test_set_active_slot(i,extra);
        fc_set_u32(extra+8,1+i);
        fc_set_u8(extra+24,1);
    }
    special(11);
    assert(model==STATE+376 && hits==3 && strands==3 && actor_links==4 && requests==2);
    blocked=1;
    special(11);
    assert(hits==3 && strands==4 && actor_links==4 && requests==4);
    return 0;
}
