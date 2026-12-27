/* Actor fire control. A burst, a target search and a pending shot have
   independent clocks. The player has a separate weapon controller. */
#include "cadence.h"
#include "actor_search.h"
#include "native_cadence.h"
#include "native_combat.h"
#include "rewrite_cadence_layout.h"
#include "targeting.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/weapons/actor_fire.h"
#include "math/native_angles.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

static int32_t config_index(uint32_t key) {
    int32_t count=(int32_t)fc_get_u32(PC_CADENCE_CONFIG_COUNT);
    for (int32_t i=0;i<count;i++)
        if (fc_get_u8(pc_fire_config(i)+PC_FIRE_KEY)==key) return i;
    return -1;
}

static uint32_t cutoff(uint32_t arc) {
    /* Signed division truncates toward zero. A negative half-angle or
       a half-angle of at least 180 degrees imposes no facing restriction. */
    uint32_t half=(uint32_t)((int16_t)fc_get_u16(arc)/2);
    if (half>=FC_CADENCE_HALF_TURN) return 0xffff0000u;
    uint32_t sine,cosine;
    fc_sincos(half,pc_quarter_wave(),&sine,&cosine);
    return cosine;
}

void fc_init_cadence(uint32_t settings,uint32_t weapon) {
    int16_t key=(int16_t)fc_get_u16(settings+PC_AIM_KEY);
    if (key<0) {
        fc_set_u32(weapon+PC_CADENCE_CONFIG,0);
        return;
    }
    /* During initial setup an unknown key reads the slot just before
       the table. Reselecting a weapon later ignores an unknown key. */
    fc_set_u32(weapon+PC_CADENCE_CONFIG,pc_fire_config(config_index(key)));
    fc_set_u16(weapon+PC_CADENCE_FLAGS,fc_get_u16(settings+PC_AIM_FLAGS));
    fc_set_u8(weapon+PC_CADENCE_FIELD,fc_get_u8(settings+PC_AIM_FIELD));
    fc_set_u16(weapon+PC_CADENCE_VALUE,fc_get_u16(settings+PC_AIM_VALUE));
    fc_set_u8(weapon+PC_CADENCE_SCAN_MODE,fc_get_u8(settings+PC_AIM_SCAN_MODE));
    fc_set_u32(weapon+PC_CADENCE_ACQUIRE,cutoff(settings+PC_AIM_ACQUIRE_ARC));
    fc_set_u32(weapon+PC_CADENCE_RETAIN,cutoff(settings+PC_AIM_RETAIN_ARC));
    fc_set_u16(weapon+PC_CADENCE_RANGE,fc_get_u16(settings+PC_AIM_RANGE));
    FcCadenceTime time=fc_cadence_time((int16_t)fc_get_u16(settings+PC_AIM_PERIOD));
    fc_set_u16(weapon+PC_CADENCE_COUNTDOWN,0);
    uint32_t config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
    fc_set_u16(weapon+PC_CADENCE_PERIOD,time.whole);
    uint16_t charges=fc_get_u16(config+PC_FIRE_CHARGES);
    fc_set_u32(weapon+PC_CADENCE_TARGET,0);
    fc_set_u16(weapon+PC_CADENCE_CHARGES,charges);
    fc_set_u32(weapon+PC_CADENCE_TARGET_ID,0);
    fc_set_u8(weapon+PC_CADENCE_PENDING,0);
    fc_set_u8(weapon+PC_CADENCE_SOCKET,0);
    fc_set_u16(weapon+PC_CADENCE_TICKS,fc_get_u16(config+PC_FIRE_SHOT_TICKS));
    fc_set_u16(weapon+PC_CADENCE_SHOTS,fc_get_u16(config+PC_FIRE_BURST_SIZE));
}

static void commands(uint32_t weapon,uint32_t actor) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t position=pc_inbox_slot(actor,i);
        uint8_t code=fc_get_u8(position);
        if (!code) break;
        uint8_t value=fc_get_u8(position+PC_MESSAGE_ARGUMENT);
        switch (fc_cadence_command(code).command) {
        case FC_CADENCE_ENABLE: {
            uint16_t flags=fc_get_u16(weapon+PC_CADENCE_FLAGS);
            fc_set_u16(weapon+PC_CADENCE_FLAGS,value?flags&~FC_CADENCE_DISABLED:flags|FC_CADENCE_DISABLED);
            break;
        }
        case FC_CADENCE_AIM:
            fc_set_u8(weapon+PC_CADENCE_FIELD,code-FC_CADENCE_FIRST_COMMAND);
            fc_set_u16(weapon+PC_CADENCE_VALUE,value);
            break;
        case FC_CADENCE_SELECT: {
            int32_t index=config_index(value);
            if (index>=0) {
                uint32_t config=pc_fire_config(index);
                fc_set_u32(weapon+PC_CADENCE_CONFIG,config);
                fc_set_u16(weapon+PC_CADENCE_CHARGES,fc_get_u16(config+PC_FIRE_CHARGES));
            }
            break;
        }
        case FC_CADENCE_SKIP:
            ++i;
            continue;
        }
        fc_remove_message(actor,i);
    }
}

static uint32_t random_delay(void *context,enum FcCadenceAction action,uint32_t span) {
    (void)context; (void)action; (void)span;
    return fc_random_primary();
}

/* One interval per call. After the rest interval, reloading the burst
   does not also consume the first shot, even with a zero shot interval. */
static void advance_burst(uint32_t weapon,uint32_t config,uint16_t elapsed,uint16_t flags) {
    int16_t shots=(int16_t)fc_get_u16(weapon+PC_CADENCE_SHOTS);
    uint32_t clock=weapon+PC_CADENCE_TICKS;
    uint16_t ticks=fc_get_u16(clock)+elapsed;
    fc_set_u16(clock,ticks);
    int16_t interval=(int16_t)fc_get_u16(config+(shots>0?PC_FIRE_SHOT_TICKS:PC_FIRE_REST_TICKS));
    FcCadenceStep step=fc_cadence_step(shots,(int16_t)ticks,interval,flags);
    if (step.action==FC_CADENCE_WAIT) return;
    if (step.action==FC_CADENCE_SHOT) {
        if (step.alternate) {
            uint32_t socket=weapon+PC_CADENCE_SOCKET;
            fc_set_u8(socket,fc_cadence_next_socket(fc_get_u8(socket)));
        }
        fc_set_u16(weapon+PC_CADENCE_SHOTS,step.remaining);
        interval=(int16_t)fc_get_u16(config+PC_FIRE_SHOT_TICKS);
    }
    FcCadenceDelay delay=fc_cadence_delay(step.action,interval,random_delay,NULL);
    fc_set_u16(clock,fc_get_u16(clock)-delay.ticks);
    if (step.action==FC_CADENCE_SHOT) {
        fc_set_u8(weapon+PC_CADENCE_PENDING,1);
        return;
    }
    int16_t next=(int16_t)fc_get_u16(config+PC_FIRE_SHOT_TICKS);
    if (fc_cadence_clip_remainder((int16_t)fc_get_u16(clock),next)) fc_set_u16(clock,next);
    fc_set_u16(weapon+PC_CADENCE_SHOTS,fc_get_u16(config+PC_FIRE_BURST_SIZE));
}

static int search_due(uint32_t weapon,uint16_t elapsed,int requested) {
    uint32_t clock=weapon+PC_CADENCE_COUNTDOWN;
    uint16_t remaining=fc_get_u16(clock)-elapsed;
    fc_set_u16(clock,remaining);
    enum FcCadenceScan action=fc_cadence_scan((int16_t)remaining,requested);
    if (action==FC_CADENCE_CLAMP) fc_set_u16(clock,0);
    return action==FC_CADENCE_SEARCH;
}

static void announce_target(uint32_t source,uint32_t target) {
    uint32_t script=fc_get_u32(source+PC_CADENCE_SCRIPT);
    if (!script || !fc_get_u8(script) || (fc_get_u32(source+PC_ACTOR_FLAGS)&FC_CADENCE_SCRIPT_BLOCK)) return;
    uint32_t number=target?fc_get_u16(target+PC_ACTOR_NUMBER)&FC_CADENCE_SCRIPT_NUMBER:0;
    int dead=(int16_t)fc_get_u16(source+PC_ACTOR_HEALTH)<0;
    fc_run_expression(script,dead,number,source);
}

static uint32_t reach(uint32_t weapon) {
    return (uint32_t)(int16_t)fc_get_u16(weapon+PC_CADENCE_RANGE)<<4;
}

static int matches(uint32_t weapon,uint32_t target) {
    return fc_cadence_same_generation(fc_get_u32(target+PC_ACTOR_ID),fc_get_u32(weapon+PC_CADENCE_TARGET_ID));
}

static int validate_target(uint32_t weapon,uint32_t source) {
    uint32_t target=fc_get_u32(weapon+PC_CADENCE_TARGET);
    if (!target) return 0;
    if (!matches(weapon,target) ||
        (int32_t)fc_target_distance(source,target,reach(weapon),fc_get_u32(weapon+PC_CADENCE_RETAIN))<0)
        fc_set_u32(weapon+PC_CADENCE_TARGET,0);
    if (!fc_get_u32(weapon+PC_CADENCE_TARGET) && (fc_get_u16(weapon+PC_CADENCE_FLAGS)&FC_CADENCE_NOTIFY_LOSS))
        announce_target(source,0);
    return fc_get_u32(weapon+PC_CADENCE_TARGET)!=0;
}

static int acquire_target(uint32_t weapon,uint32_t source,uint16_t elapsed) {
    uint32_t target=0;
    if (search_due(weapon,elapsed,1)) {
        fc_set_u16(weapon+PC_CADENCE_COUNTDOWN,fc_get_u16(weapon+PC_CADENCE_PERIOD));
        FcTargetQuery search={
            .field=fc_get_u8(weapon+PC_CADENCE_FIELD),
            .value=(uint32_t)(int16_t)fc_get_u16(weapon+PC_CADENCE_VALUE),
            .mode=fc_get_u8(weapon+PC_CADENCE_SCAN_MODE),
            .range=reach(weapon),.cutoff=fc_get_u32(weapon+PC_CADENCE_ACQUIRE),
            .prefer_priority=!!(fc_get_u16(weapon+PC_CADENCE_FLAGS)&FC_CADENCE_PRIORITY)
        };
        target=fc_find_target(source,search);
    }
    enum FcCadenceRetention policy=fc_cadence_retention(target!=0,fc_get_u8(weapon+PC_CADENCE_FLAGS_HIGH));
    if (!target) {
        if (policy==FC_CADENCE_CLEAR) fc_set_u32(weapon+PC_CADENCE_TARGET,0);
        return 0;
    }
    if (policy!=FC_CADENCE_VERIFY || target!=fc_get_u32(weapon+PC_CADENCE_TARGET) || !matches(weapon,target)) {
        /* Scripts can replace the actor in a slot. Publish its generation
           after the notification, even if the lookup saw a different ID. */
        announce_target(source,target);
        fc_set_u32(weapon+PC_CADENCE_TARGET,target);
        fc_set_u32(weapon+PC_CADENCE_TARGET_ID,fc_get_u32(target+PC_ACTOR_ID));
    }
    return 1;
}

typedef struct { uint32_t weapon,source; uint16_t elapsed; } CadenceTick;
static int check_aim(void *context,enum FcCadenceQuery query) {
    const CadenceTick *tick=context;
    uint32_t weapon=tick->weapon;
    switch (query) {
    case FC_CADENCE_VALIDATE: return validate_target(weapon,tick->source);
    case FC_CADENCE_MUST_REFRESH:
    case FC_CADENCE_MAY_RETAIN: return (fc_get_u16(weapon+PC_CADENCE_FLAGS)&FC_CADENCE_REFRESH)!=0;
    case FC_CADENCE_LOOKUP: return acquire_target(weapon,tick->source,tick->elapsed);
    case FC_CADENCE_HAS_TARGET: return fc_get_u32(weapon+PC_CADENCE_TARGET)!=0;
    }
    return 0;
}

uint8_t fc_update_cadence(uint32_t weapon,uint32_t elapsed,uint32_t actor,uint32_t parent,uint32_t commit) {
    uint32_t capacity=fc_get_u32(PC_CADENCE_CAPACITY),active=fc_get_u32(PC_ACTIVE_COUNT);
    if (!fc_cadence_room(capacity,active).allowed || !fc_get_u32(weapon+PC_CADENCE_CONFIG)) return 0;
    if (parent) commands(weapon,parent);
    commands(weapon,actor);
    uint32_t config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
    if (!fc_get_u8(config+PC_FIRE_ACTION)) return 0;
    uint16_t flags=fc_get_u16(weapon+PC_CADENCE_FLAGS);
    if ((flags&FC_CADENCE_DISABLED) || !fc_get_u16(weapon+PC_CADENCE_CHARGES)) return 0;

    /* A pending shot freezes the burst clock until dispatch accepts or
       cancels it. Only a tick without a shot ages an idle refresh. */
    if (!fc_get_u8(weapon+PC_CADENCE_PENDING)) {
        advance_burst(weapon,config,elapsed,flags);
        if (!fc_get_u8(weapon+PC_CADENCE_PENDING)) {
            if (flags&FC_CADENCE_REFRESH) search_due(weapon,elapsed,0);
            return 0;
        }
    }
    CadenceTick tick={weapon,actor,(uint16_t)elapsed};
    if (!fc_cadence_aim(fc_get_u8(weapon+PC_CADENCE_FIELD),check_aim,&tick)) return 0;
    return fc_fire_actor_weapon(weapon,actor,parent,(uint8_t)commit);
}
