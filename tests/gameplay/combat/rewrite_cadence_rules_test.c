/* Actor fire control, independent of the runtime and game data.
   The records below are offset witnesses, never live memory views. */
#include "active_slots.h"
#include <assert.h>
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include "gameplay/combat/cadence.h"
#include "gameplay/combat/actor_search.h"
#include "gameplay/combat/targeting.h"
#include "actor_fire.h"
#include "platform/records.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct {
    uint8_t key,action;
    int16_t charges,reserved,burst,rest,shot;
    int16_t amount,spread,mine_radius,speed,acceleration,reach,mine_lifetime;
    uint8_t point_effect,source_effect,other[2],channel,last;
    uint32_t descriptors[4];
} FireConfig;
_Static_assert(sizeof(FireConfig)==PC_FIRE_CONFIG_BYTES,"fire config size");
FIELD(FireConfig,key,PC_FIRE_KEY);
FIELD(FireConfig,action,PC_FIRE_ACTION);
FIELD(FireConfig,charges,PC_FIRE_CHARGES);
FIELD(FireConfig,burst,PC_FIRE_BURST_SIZE);
FIELD(FireConfig,rest,PC_FIRE_REST_TICKS);
FIELD(FireConfig,shot,PC_FIRE_SHOT_TICKS);
FIELD(FireConfig,amount,PC_SHOT_AMOUNT);
FIELD(FireConfig,spread,PC_SHOT_SPREAD);
FIELD(FireConfig,mine_radius,PC_SHOT_MINE_RADIUS);
FIELD(FireConfig,speed,PC_SHOT_PREDICTION_RATE);
FIELD(FireConfig,acceleration,PC_SHOT_ACCELERATION);
FIELD(FireConfig,reach,PC_SHOT_REACH);
FIELD(FireConfig,mine_lifetime,PC_SHOT_MINE_LIFETIME);
FIELD(FireConfig,point_effect,PC_SHOT_POINT_EFFECT);
FIELD(FireConfig,source_effect,PC_SHOT_SOURCE_EFFECT);
FIELD(FireConfig,channel,PC_SHOT_CHANNEL);
FIELD(FireConfig,descriptors,PC_FIRE_DESCRIPTORS);

typedef struct {
    int16_t key;
    uint16_t flags;
    uint8_t mode,field;
    int16_t value,acquire,retain,range,period;
} Aim;
FIELD(Aim,key,PC_AIM_KEY);
FIELD(Aim,flags,PC_AIM_FLAGS);
FIELD(Aim,mode,PC_AIM_SCAN_MODE);
FIELD(Aim,field,PC_AIM_FIELD);
FIELD(Aim,value,PC_AIM_VALUE);
FIELD(Aim,acquire,PC_AIM_ACQUIRE_ARC);
FIELD(Aim,retain,PC_AIM_RETAIN_ARC);
FIELD(Aim,range,PC_AIM_RANGE);
FIELD(Aim,period,PC_AIM_PERIOD);

typedef struct {
    uint32_t config;
    uint8_t flags[2],field,mode;
    int16_t value,range;
    int32_t acquire,retain;
    int16_t period,countdown;
    uint32_t target,id;
    int16_t charges;
    uint8_t pending;
    int8_t socket;
    int16_t ticks,shots;
} Control;
_Static_assert(sizeof(Control)==PC_CADENCE_BYTES,"control size");
#define CONTROL(member,name) FIELD(Control,member,PC_CADENCE_##name)
CONTROL(config,CONFIG);
CONTROL(flags,FLAGS);
CONTROL(flags[1],FLAGS_HIGH);
CONTROL(field,FIELD);
CONTROL(mode,SCAN_MODE);
CONTROL(value,VALUE);
CONTROL(range,RANGE);
CONTROL(acquire,ACQUIRE);
CONTROL(retain,RETAIN);
CONTROL(period,PERIOD);
CONTROL(countdown,COUNTDOWN);
CONTROL(target,TARGET);
CONTROL(id,TARGET_ID);
CONTROL(charges,CHARGES);
CONTROL(pending,PENDING);
CONTROL(socket,SOCKET);
CONTROL(ticks,TICKS);
CONTROL(shots,SHOTS);

/* Urban Jungle class 8, template Csac 18. The gun has one shot per
   burst and no delay between shots. Stop at the fire request. */
enum { ACTOR=0x10000, AIM=0x10100, CONTROL=0x10200 };
static uint8_t records[65536],active[65536],config[65536],angles[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={records,sizeof records}, [0x50]={active,sizeof active},
    [0x4a]={config,sizeof config}, [0x48]={angles,sizeof angles}
};
static unsigned requests;

uint8_t fc_fire_actor_weapon(uint32_t w,uint32_t a,uint32_t p,uint8_t commit) {
    assert(w==CONTROL && a==ACTOR && !p && commit==1);
    assert(fc_get_u8(w+PC_CADENCE_PENDING) && !fc_get_u16(w+PC_CADENCE_SHOTS));
    ++requests;
    return 1;
}
uint32_t fc_random_primary(void) { abort(); }
void fc_test_compact(uint32_t actor,unsigned slot) { (void)actor; (void)slot; abort(); }
uint32_t fc_target_distance(uint32_t a,uint32_t t,uint32_t radius,uint32_t cutoff) {
    (void)a; (void)t; (void)radius; (void)cutoff; abort();
}
uint32_t fc_find_target(uint32_t source,FcTargetQuery query) { (void)source; (void)query; abort(); }
uint32_t fc_run_expression(uint32_t script,uint32_t event,uint32_t number,uint32_t source) {
    (void)script; (void)event; (void)number; (void)source; abort();
}

int main(void) {
    assert(pc_shot_field(0x1000,PC_SHOT_ACCELERATION)==0x1008);
    assert(pc_shot_field(0x1000,PC_SHOT_MINE_LIFETIME)==0x100c);
    assert(pc_shot_field(0x1000,PC_SHOT_CHANNEL)==0x1012);
    assert(pc_fire_config(0)==0x4a2cb8 && pc_fire_config(16)==PC_CADENCE_CONFIG_COUNT);
    assert(PC_CADENCE_SCRIPT==156);
    fc_test_set_active_limit(10);
    fc_set_u16(AIM+PC_AIM_KEY,3);
    fc_set_u16(AIM+PC_AIM_PERIOD,32);
    fc_init_cadence(AIM,CONTROL);
    assert(fc_get_u32(CONTROL)==pc_fire_config(UINT32_MAX));
    uint32_t row=pc_fire_config(0);
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,1);
    fc_set_u8(row+PC_FIRE_KEY,3);
    fc_set_u8(row+PC_FIRE_ACTION,1);
    fc_set_u16(row+PC_FIRE_CHARGES,1);
    fc_set_u16(row+PC_FIRE_BURST_SIZE,1);
    fc_set_u16(row+PC_FIRE_REST_TICKS,601);
    fc_init_cadence(AIM,CONTROL);
    assert(fc_get_u32(CONTROL)==row && fc_get_u16(CONTROL+PC_CADENCE_PERIOD)==601);
    fc_set_u16(CONTROL+PC_CADENCE_SHOTS,0);
    assert(!fc_update_cadence(CONTROL,600,ACTOR,0,1));
    assert(!requests && !fc_get_u16(CONTROL+PC_CADENCE_SHOTS));
    puts("600 units -> wait");
    assert(!fc_update_cadence(CONTROL,1,ACTOR,0,1));
    assert(!requests && fc_get_u16(CONTROL+PC_CADENCE_SHOTS)==1);
    assert(!fc_get_u16(CONTROL+PC_CADENCE_TICKS));
    puts("601 units -> refill");
    assert(fc_update_cadence(CONTROL,0,ACTOR,0,1));
    assert(requests==1);
    puts("Next eligible call with 0 extra units -> shot ready");
}
