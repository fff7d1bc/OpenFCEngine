/* Aiming, firing and the cadence outcome belong to a single shot. The
   target identity is checked before any sound, socket lookup or draw. */
#include "actor_fire.h"
#include "native_projectile.h"
#include "projectile_launch.h"
#include "rewrite_dispatch_layout.h"
#include "weapon_beam.h"
#include "weapon_effects.h"
#include "audio/game_audio.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "math/native_rng.h"
#include "math/native_vector.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/bolt.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/model_draw.h"

typedef struct {
    uint32_t weapon,actor,parent,target,config,flags;
    uint32_t origin[3],direction[3],point[3];
    uint32_t spawned;
    int commit,source_effect,point_effect;
} ActorShot;

static uint8_t reject(const ActorShot *shot) {
    if (shot->commit) {
        uint32_t weapon=shot->weapon;
        fc_set_u16(weapon+PC_CADENCE_SHOTS,fc_get_u16(weapon+PC_CADENCE_SHOTS)+1);
        fc_set_u8(weapon+PC_CADENCE_PENDING,0);
        uint8_t correction=fc_random_primary()-56;
        fc_set_u16(weapon+PC_CADENCE_TICKS,fc_get_u16(weapon+PC_CADENCE_TICKS)-correction);
    }
    return 0;
}

static void finish_effects(const ActorShot *shot) {
    uint32_t placement[19]={0};
    uint8_t *fields=(uint8_t *)placement;
    if (shot->source_effect) {
        if (!shot->spawned) {
            memcpy(placement+4,shot->origin,sizeof shot->origin);
            fields[73]=4;
        }
        uint8_t id=fc_get_u8(shot->config+PC_SHOT_SOURCE_EFFECT);
        fc_request_effect(shot->spawned,id,shot->spawned?NULL:placement,0,0);
    }
    if (shot->point_effect) {
        memcpy(placement+4,shot->point,sizeof shot->point);
        placement[0]=2048;
        fields[73]=5;
        fc_request_effect(0,fc_get_u8(shot->config+PC_SHOT_POINT_EFFECT),placement,0,0);
    }
}

static uint8_t accept(const ActorShot *shot) {
    if (shot->commit) {
        uint32_t weapon=shot->weapon;
        int16_t charges=fc_get_u16(weapon+PC_CADENCE_CHARGES);
        fc_set_u8(weapon+PC_CADENCE_PENDING,0);
        if (charges>=0) fc_set_u16(weapon+PC_CADENCE_CHARGES,charges-1);
        finish_effects(shot);
    }
    /* Probing an accepted shot also plays the sound. */
    uint32_t z=fc_get_u32(shot->actor+PC_ACTOR_Z);
    uint32_t x=fc_get_u32(shot->actor+PC_ACTOR_X);
    fc_sound_point(fc_get_u8(shot->config+PC_FIRE_SOUND),x,z);
    return 1;
}

static FcFieldLaunch field_launch(ActorShot *shot) {
    return (FcFieldLaunch){
        .amount=shot->config+PC_SHOT_AMOUNT,.slot=shot->config+PC_FIRE_DESCRIPTORS,
        .source=shot->actor,.flags=shot->flags,.position=shot->origin
    };
}

static void launch_projectile(ActorShot *shot) {
    uint32_t config=shot->config,weapon=shot->weapon;
    uint8_t kind=fc_get_u8(config+PC_FIRE_ACTION);
    uint32_t model=fc_get_u32(config+PC_FIRE_DESCRIPTORS);
    FcShotLaunch launch={
        .spec=fc_shot_spec(config+PC_SHOT_AMOUNT),
        .model=model?fc_get_u32(model):0,.source=shot->actor,
        .target=fc_request_uses_target(kind)?shot->target:0,.flags=shot->flags,
        .options=(fc_get_u16(weapon+PC_CADENCE_FLAGS)>>12)&3,
        .position=shot->origin,.direction=shot->direction,
        .subtype=kind,.selector=fc_get_u8(weapon+PC_CADENCE_FIELD),
        .operand=fc_get_u16(weapon+PC_CADENCE_VALUE),
        .effect=fc_get_u8(config+PC_SHOT_SOURCE_EFFECT)
    };
    shot->spawned=fc_launch_shot(&launch);
}

static void launch_segment(ActorShot *shot) {
    uint32_t target=shot->target;
    if (!fc_cast_ray(shot->origin,fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),shot->point,NULL,1)) {
        memcpy(shot->point,fc_game_pointer(target+PC_ACTOR_X),sizeof shot->point);
        uint8_t kind=fc_get_u8(shot->config+PC_FIRE_SEGMENT_KIND);
        fc_apply_weapon_impact(shot->actor,target,shot->config+PC_SHOT_AMOUNT,kind);
    }
    shot->source_effect=0;
    fc_emit_bolt(320,96,0x30000,0x08087f00,shot->origin,shot->point);
    shot->point_effect=fc_get_u8(shot->config+PC_SHOT_POINT_EFFECT)!=0;
}

static void request_at_socket(ActorShot *shot,int point) {
    uint32_t amount=fc_get_u32(shot->weapon+PC_CADENCE_CONFIG)+PC_SHOT_AMOUNT;
    uint8_t socket=fc_get_u8(shot->weapon+PC_CADENCE_SOCKET);
    uint32_t model=shot->actor+PC_ACTOR_MODEL;
    if (point) fc_shot_point(shot->actor,shot->parent,shot->target,model,socket,amount);
    else fc_shot_chain(shot->actor,shot->target,model,socket,amount);
    shot->source_effect=0;
}

static uint8_t deliver(ActorShot *shot) {
    uint32_t config=shot->config;
    uint8_t kind=fc_get_u8(config+PC_FIRE_ACTION);
    switch (kind) {
    case 8: case 9:
        if (shot->commit) {
            FcFieldLaunch launch=field_launch(shot);
            if (kind==9) {
                if (!shot->target) return reject(shot);
                uint32_t reach=(uint32_t)(int16_t)fc_get_u16(config+PC_SHOT_REACH)<<4;
                uint32_t rate=(uint32_t)(int16_t)fc_get_u16(config+PC_SHOT_PREDICTION_RATE)<<4;
                fc_high_arc(rate,shot->direction,shot->origin,
                            fc_game_pointer(shot->target+PC_ACTOR_BOUND_CENTER),reach);
            }
            shot->spawned=fc_launch_mine(&launch,shot->direction,kind==9);
        }
        break;
    case 10: case FC_ACTION_STRAND:
        if (kind==FC_ACTION_STRAND) shot->source_effect=0;
        if (shot->commit)
            fc_fire_weapon_impact(shot->weapon,shot->actor,shot->origin,shot->target,
                                  kind==FC_ACTION_STRAND?8:1);
        break;
    case FC_ACTION_SEGMENT:
        if (shot->commit) {
            if (!shot->target) return reject(shot);
            launch_segment(shot);
        }
        break;
    case 13:
        if (shot->commit) {
            uint32_t live=fc_get_u32(shot->weapon+PC_CADENCE_CONFIG);
            fc_area_effect(shot->actor,live+PC_SHOT_AMOUNT,0);
            shot->source_effect=0;
        }
        break;
    case FC_ACTION_POINT: case 17:
        if (shot->commit) request_at_socket(shot,kind==FC_ACTION_POINT);
        break;
    default:
        /* Even a probe checks for a wall before accepting a projectile. */
        if (shot->target && fc_cast_ray(shot->origin,fc_game_pointer(shot->target+PC_ACTOR_BOUND_CENTER),
                                        NULL,NULL,1)) return reject(shot);
        if (shot->commit) launch_projectile(shot);
        break;
    }
    return accept(shot);
}

static int blinking(uint32_t target) {
    uint8_t kind=fc_get_u8(target+PC_ACTOR_CLASS);
    if (kind==FC_CLASS_PLAYER_PROXY) target=fc_get_u32(target+PC_PROXY_OWNER);
    else if (kind!=FC_CLASS_PLAYER) return 0;
    uint32_t state=fc_get_u32(target+PC_ACTOR_PLAYER);
    return (int16_t)fc_get_u16(state+PC_PLAYER_BLINK)>0;
}

static void aim(ActorShot *shot,enum FcShotAim mode) {
    uint32_t target=shot->target;
    if (!target || mode==FC_SHOT_FORWARD) {
        memcpy(shot->direction,fc_game_pointer(shot->actor+PC_ACTOR_FORWARD),sizeof shot->direction);
    } else if (mode==FC_SHOT_LEAD && !blinking(target)) {
        uint32_t speed=fc_get_u32(target+PC_MOTION_SPEED);
        uint32_t reach=(uint32_t)(int16_t)fc_get_u16(shot->config+PC_SHOT_REACH)<<4;
        uint32_t rate=(uint32_t)(int16_t)fc_get_u16(shot->config+PC_SHOT_PREDICTION_RATE)<<4;
        fc_lead_point(shot->origin,shot->direction,rate,reach,fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),
                      fc_game_pointer(target+PC_MOTION_DIRECTION),speed);
    } else {
        FcVector delta={
            fc_get_u32(target+PC_ACTOR_BOUND_CENTER)-shot->origin[0],
            fc_get_u32(target+PC_ACTOR_CENTER_Y)-shot->origin[1],
            fc_get_u32(target+PC_ACTOR_CENTER_Z)-shot->origin[2]
        };
        fc_normalize(&delta,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
        shot->direction[0]=delta.x;
        shot->direction[1]=delta.y;
        shot->direction[2]=delta.z;
    }
}

static int aligned(ActorShot *shot) {
    uint32_t flags=shot->weapon+PC_CADENCE_FLAGS;
    uint32_t *d=shot->direction;
    if (fc_get_u8(flags)&FC_AIM_JITTER_Y) d[1]+=(fc_random_primary()&8191)-4096;
    if (fc_get_u8(flags)&FC_AIM_JITTER_XZ) {
        uint32_t draw=fc_random_primary();
        d[0]+=(draw&8191)-4096;
        d[2]+=((draw>>16)&8191)-4096;
    }
    uint16_t checks=fc_get_u16(flags);
    if (!(checks&FC_AIM_CHECKS)) return 1;
    uint32_t basis=shot->actor+PC_ACTOR_FORWARD;
    FcVector facing={fc_get_u32(basis),fc_get_u32(basis+4),fc_get_u32(basis+8)};
    int32_t dot=fc_dot(facing,(FcVector){d[0],d[1],d[2]}).sum;
    return !fc_action_alignment(checks,dot).rejected;
}

uint8_t fc_fire_actor_weapon(uint32_t weapon,uint32_t actor,uint32_t parent,uint8_t commit) {
    ActorShot shot={.weapon=weapon,.actor=actor,.parent=parent,.commit=commit};
    uint32_t target=shot.target=fc_get_u32(weapon+PC_CADENCE_TARGET);
    if (fc_actor_link(target,weapon+PC_CADENCE_TARGET_ID)==FC_ACTOR_LINK_STALE)
        return reject(&shot);
    int8_t socket=fc_get_u8(weapon+PC_CADENCE_SOCKET);
    fc_model_socket(actor+PC_ACTOR_MODEL,socket,shot.origin);
    shot.flags=fc_action_packet(fc_get_u16(weapon+PC_CADENCE_FLAGS));
    shot.config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
    uint8_t effect=fc_get_u8(shot.config+PC_SHOT_SOURCE_EFFECT);
    shot.source_effect=effect!=0;
    uint8_t kind=fc_get_u8(shot.config+PC_FIRE_ACTION);
    FcShotRoute route=fc_actor_shot_route(kind);
    switch (route.aim) {
    case FC_SHOT_SPLIT: case FC_SHOT_SHELL_BURST: case FC_SHOT_SPAWN_SEVEN:
        if (commit) {
            FcFieldLaunch launch=field_launch(&shot);
            if (route.aim==FC_SHOT_SHELL_BURST) shot.spawned=fc_launch_burst(&launch);
            else if (route.aim==FC_SHOT_SPAWN_SEVEN) shot.spawned=fc_launch_split(&launch,target,NULL,0,0);
            else {
                if (!target) return reject(&shot);
                shot.spawned=fc_launch_split(&launch,target,fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),
                                             kind,effect);
            }
        }
        return accept(&shot);
    case FC_SHOT_MOVING_MINE:
        if (fc_get_u32(actor+PC_MOTION_SPEED)) {
            if (commit) {
                FcFieldLaunch launch=field_launch(&shot);
                shot.spawned=fc_launch_mine(&launch,NULL,0);
            }
            return accept(&shot);
        }
        aim(&shot,route.aim);
        break;
    case FC_SHOT_TARGET: case FC_SHOT_LEAD: case FC_SHOT_FORWARD:
        aim(&shot,route.aim);
        break;
    case FC_SHOT_REUSE_DIRECTION: case FC_SHOT_SPREAD:
        /* No shipped actor weapon selects these cases. There is no
           authored direction, so the initialized zero vector remains. */
        break;
    }
    if (!aligned(&shot)) return reject(&shot);
    return deliver(&shot);
}
