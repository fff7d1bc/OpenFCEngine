/* Class 26 patrols share a route and weapon controller with animated
   vehicles. Their own state selects the clip, speed and reaction to hits. */
#include "actor_callbacks.h"
#include "force_release.h"
#include "actor_lifecycle.h"
#include "interactions.h"
#include "native_compound.h"
#include "native_setupsvc.h"
#include "rewrite_animated_layout.h"
#include "rewrite_patrol_layout.h"
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/physics/vehicle_pose.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/weapons/actor_fire.h"
#include "gameplay/weapons/impact.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/native_vector.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/animation.h"

enum {
    TARGET=PC_PATROL_CADENCE+PC_CADENCE_TARGET, TARGET_ID=PC_PATROL_CADENCE+PC_CADENCE_TARGET_ID,
    CHARGES=PC_PATROL_CADENCE+PC_CADENCE_CHARGES, RANGE=PC_PATROL_CADENCE+PC_CADENCE_RANGE,
    LIMIT=PC_ANIMATED_ROUTE+PC_ROUTE_SPEED, SPEED=PC_ANIMATED_ROUTE+PC_ROUTE_TARGET_SPEED,
    FLAGS=PC_ANIMATED_ROUTE_FLAGS, GOAL=PC_ANIMATED_ROUTE+PC_ROUTE_SELECTOR,
    CURRENT=PC_ANIMATED_ROUTE+PC_ROUTE_CURRENT, NEXT=PC_ANIMATED_ROUTE+PC_ROUTE_NEXT,
    PREVIOUS=PC_ANIMATED_ROUTE+PC_ROUTE_PREVIOUS, YAW=PC_ANIMATED_ROUTE+PC_ROUTE_YAW,
    SAVED_TARGET=PC_ANIMATED_ROUTE+PC_ROUTE_TARGET, SAVED_ID=PC_ANIMATED_ROUTE+PC_ROUTE_TARGET_ID,
    BASE_SPEED=344, STOP_DISTANCE=346, GROUPS=355
};

static void full_speed(uint32_t actor) {
    uint16_t speed=fc_get_u16(actor+BASE_SPEED);
    fc_set_u16(actor+LIMIT,speed);
    fc_set_u16(actor+SPEED,speed);
}

static void cruising_speed(uint32_t actor) {
    if (!(fc_get_u8(actor+PC_PATROL_FLAGS)&1))
        fc_set_u16(actor+LIMIT,fc_patrol_limit(fc_get_u16(actor+BASE_SPEED)));
    int16_t limit=fc_get_u16(actor+LIMIT);
    if ((int16_t)fc_get_u16(actor+SPEED)>limit) fc_set_u16(actor+SPEED,limit);
}

static void initialize_patrol(FcActorMessage message) {
    fc_animated_actor_method(message);
    uint32_t actor=message.actor;
    fc_set_u8(actor+PC_PATROL_REQUESTED_CLIP,0);
    fc_clip_select(actor+PC_PATROL_ANIMATION,0,1,0);
    uint32_t profile=fc_actor_definition(message);
    int16_t range=fc_get_u16(actor+RANGE);
    fc_set_u8(actor+PC_PATROL_FLAGS,fc_get_u8(profile+79));
    fc_set_u8(actor+PC_PATROL_MODE,fc_get_u8(profile+72));
    fc_set_u8(actor+PC_PATROL_ACTION,0);
    fc_set_u8(actor+GROUPS,fc_get_u8(profile+73)|1);
    fc_set_u8(actor+PC_PATROL_ATTACK_CLIP,fc_get_u8(profile+74));
    fc_set_u8(actor+PC_PATROL_SLOW_CLIP,fc_get_u8(profile+75));
    uint16_t speed=fc_get_u16(actor+LIMIT);
    fc_set_u8(actor+PC_PATROL_FAST_CLIP,fc_get_u8(profile+76));
    fc_set_u16(actor+BASE_SPEED,speed);
    fc_set_u8(actor+PC_PATROL_TURN_CLIP,fc_get_u8(profile+78));
    /* One draw even when the authored range is zero. */
    uint32_t draw=fc_random_primary();
    uint32_t half=(int32_t)range>>1;
    uint8_t mode=fc_get_u8(actor+PC_PATROL_MODE);
    fc_set_u16(actor+STOP_DISTANCE,(uint32_t)range-(half?draw%half:0));
    if (!mode || mode==3) cruising_speed(actor);
}

static int pursue(uint32_t actor,uint32_t target,uint8_t mode) {
    if (!target || mode==2 || (int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH)<5) return 0;
    uint32_t previous=fc_get_u32(actor+TARGET);
    if (!previous || (previous!=target && mode!=1)) {
        fc_set_u32(actor+TARGET,target);
        fc_set_u32(actor+TARGET_ID,fc_get_u32(target+PC_ACTOR_ID));
        uint32_t flags=fc_get_u32(actor+FLAGS);
        if (fc_patrol_redirect((flags>>24)&15)) {
            fc_set_u32(actor+FLAGS,fc_patrol_command(flags,2));
            fc_set_u16(actor+GOAL,fc_get_u16(target+PC_ACTOR_NUMBER)&0x7fff);
        }
    }
    fc_set_u8(actor+PC_PATROL_MODE,1);
    full_speed(actor);
    return 1;
}

static int seek_refuge(uint32_t actor) {
    int16_t current=fc_get_u16(actor+CURRENT);
    uint32_t graph=fc_get_u32(actor+PC_ANIMATED_ROUTE+PC_ROUTE_GRAPH);
    uint32_t origin=pc_route_node(graph,current);
    int16_t count=fc_get_u16(graph+PC_ROUTE_COUNT);
    int chosen=-1;
    uint32_t best=0x7fff0000;
    /* The backwards search keeps the higher slot on an exact tie. */
    for (int i=count-1;i>=0;i--) {
        uint32_t node=pc_route_node(graph,i);
        if ((fc_get_u8(node)&3)!=1) continue;
        uint32_t cost=fc_patrol_cost(fc_get_u16(origin+PC_NODE_X),fc_get_u16(origin+PC_NODE_Z),
                                     fc_get_u16(node+PC_NODE_X),fc_get_u16(node+PC_NODE_Z));
        if (cost<best) {
            best=cost;
            chosen=i;
        }
    }
    if (chosen<0) return 0;
    uint32_t flags=fc_get_u32(actor+FLAGS);
    fc_set_u16(actor+GOAL,chosen);
    fc_set_u8(actor+PC_PATROL_MODE,6);
    fc_set_u32(actor+FLAGS,fc_patrol_command(flags,6));
    full_speed(actor);
    return 1;
}

static int change_mode(uint32_t actor,unsigned command,uint32_t target) {
    uint8_t mode=fc_get_u8(actor+PC_PATROL_MODE);
    if (mode==FC_PATROL_DYING || mode==8) return 0;
    switch (command) {
    case 0:
        fc_set_u8(actor+PC_PATROL_MODE,0);
        cruising_speed(actor);
        fc_set_u32(actor+FLAGS,fc_patrol_command(fc_get_u32(actor+FLAGS),0));
        break;
    case 1: return pursue(actor,target,mode);
    case 5: fc_set_u16(actor+SPEED,0); break;
    case 6: return seek_refuge(actor);
    case 7: {
        fc_set_u8(actor+PC_PATROL_MODE,FC_PATROL_DYING);
        fc_request_patrol_clip(actor,58);
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)|1;
        uint8_t mask=fc_impact_damage_mask(fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND));
        uint8_t selector=fc_get_u8(actor+PC_ACTOR_BANDS);
        fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
        fc_emit_impact(selector,actor,NULL,mask,0);
        break;
    }
    }
    return 1;
}

static void commands(uint32_t actor) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t command=fc_get_u8(slot+PC_MESSAGE_COMMAND);
        if (!command) break;
        uint8_t value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        if (command==90) {
            /* The new mode is visible to the policy check itself. */
            fc_set_u8(actor+PC_PATROL_MODE,value);
            change_mode(actor,value,0);
        } else if (command==91) {
            uint8_t flags=fc_get_u8(actor+PC_PATROL_FLAGS);
            fc_set_u8(actor+PC_PATROL_FLAGS,value?flags&254:flags|254);
            if (!value) full_speed(actor);
        } else {
            ++i;
            continue;
        }
        fc_remove_message(actor,i);
    }
}

static int accept_attacker(uint32_t actor,uint32_t attacker,enum FcRigSlot slot) {
    uint32_t incumbent=fc_get_u32(actor+(slot==FC_RIG_SAVED?SAVED_TARGET:TARGET));
    if (!incumbent) return fc_rig_priority(slot,0,0,0).accept;
    uint8_t source=fc_get_u8(attacker+PC_ACTOR_DAMAGE_KIND);
    uint8_t previous=fc_get_u8(incumbent+PC_ACTOR_DAMAGE_KIND);
    return fc_rig_priority(slot,1,source,previous).accept;
}

static void react(uint32_t actor,uint32_t attacker) {
    if (!actor || !attacker) return;
    int16_t health=fc_get_u16(actor+PC_ACTOR_HEALTH);
    if (!fc_rig_can_react(health) || (int32_t)fc_get_u32(attacker+PC_ACTOR_ID)<0) return;
    if (fc_get_u8(attacker+PC_ACTOR_TEAM)==fc_get_u8(actor+PC_ACTOR_TEAM) || !fc_get_u16(actor+CHARGES)) return;
    uint8_t mode=fc_get_u8(actor+PC_PATROL_MODE);
    if (mode==FC_RIG_HOLD_TARGET_MODE && fc_get_u32(actor+TARGET)) return;
    FcRigResponse response=fc_rig_response(health,mode,fc_get_u8(actor+PC_PATROL_FLAGS));
    switch (response.action) {
    case FC_RIG_RETREAT:
        if (response.check!=FC_RIG_NO_CHECK && !accept_attacker(actor,attacker,response.check)) return;
        change_mode(actor,1,attacker);
        fc_set_u8(actor+PC_PATROL_MODE,FC_RIG_RETREAT_MODE);
        fc_set_u32(actor+FLAGS,fc_rig_retreat_flags(fc_get_u32(actor+FLAGS)));
        fc_set_u32(actor+SAVED_TARGET,attacker);
        fc_set_u16(actor+GOAL,fc_get_u16(attacker+PC_ACTOR_NUMBER)&0x7fff);
        fc_set_u32(actor+SAVED_ID,fc_get_u32(attacker+PC_ACTOR_ID));
        full_speed(actor);
        break;
    case FC_RIG_ENGAGE: change_mode(actor,1,attacker); break;
    case FC_RIG_RETARGET:
        if (accept_attacker(actor,attacker,response.check)) {
            fc_set_u32(actor+TARGET,attacker);
            fc_set_u32(actor+TARGET_ID,fc_get_u32(attacker+PC_ACTOR_ID));
        }
        break;
    case FC_RIG_KEEP: break;
    }
}

static int directed_effect(uint32_t actor,uint32_t placement[19]) {
    uint32_t killer=fc_get_u32(actor+PC_ACTOR_KILLER);
    if (!killer) return 0;
    uint32_t source=fc_find_actor_by_id(killer&FC_SOURCE_MASK);
    if (!source) return 0;
    uint8_t kind=fc_get_u8(source+PC_ACTOR_CLASS);
    if (kind!=FC_CLASS_PLAYER && kind!=FC_CLASS_PLAYER_PROXY) return 0;
    if (fc_get_u32(actor+PC_ACTOR_KILLER)&FC_IMPACT_ID_TAG) return 0;
    FcVector direction={
        fc_get_u32(actor+PC_ACTOR_BOUND_CENTER)-fc_get_u32(source+PC_ACTOR_BOUND_CENTER),
        fc_get_u32(actor+PC_ACTOR_CENTER_Y)-fc_get_u32(source+PC_ACTOR_CENTER_Y),
        fc_get_u32(actor+PC_ACTOR_CENTER_Z)-fc_get_u32(source+PC_ACTOR_CENTER_Z)
    };
    fc_normalize(&direction,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    ((uint8_t *)placement)[73]=2;
    placement[1]=direction.x;
    placement[2]=direction.y;
    placement[3]=direction.z;
    placement[16]=50;
    return 1;
}

static void finish_patrol(uint32_t actor,const void *placement) {
    uint8_t code=fc_actor_effect_code(actor);
    if (!placement) fc_set_u8(actor+PC_ACTOR_BANDS,0);
    fc_request_effect(actor,code?code:91,placement,0,0);
    if (placement) fc_set_u8(actor+PC_ACTOR_BANDS,0);
    fc_end_actor(actor,1,1);
}

static void stop_patrol(uint32_t actor) {
    uint32_t placement[19]={0};
    if (directed_effect(actor,placement)) {
        finish_patrol(actor,placement);
        return;
    }
    uint8_t mask=fc_impact_damage_mask(fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND));
    if (!mask && (int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH)<=-4*(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH)) {
        finish_patrol(actor,NULL);
        return;
    }
    if (mask==8) {
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|1);
        fc_set_u8(actor+PC_PATROL_MODE,FC_PATROL_DYING);
        fc_request_patrol_clip(actor,42);
        fc_request_effect(actor,210,NULL,0,0);
        return;
    }
    if (mask==4) {
        unsigned draw=fc_random_primary()&3;
        fc_request_patrol_clip(actor,draw==0?66:draw==1?68:65);
    }
    change_mode(actor,7,0);
}

static void face_target(uint32_t actor,uint32_t target,uint32_t elapsed) {
    uint32_t dx=fc_get_u32(target+PC_ACTOR_BOUND_CENTER)-fc_get_u32(actor+PC_ACTOR_BOUND_CENTER);
    uint32_t dz=fc_get_u32(target+PC_ACTOR_CENTER_Z)-fc_get_u32(actor+PC_ACTOR_CENTER_Z);
    uint32_t heading=(fc_heading(dz,dx,pc_bearing_knots())>>12)&4095;
    int16_t yaw=fc_get_u16(actor+PC_PATROL_YAW);
    if (fc_magnitude32(heading-yaw)>64) {
        fc_turn_patrol(actor,heading,elapsed);
    } else {
        uint8_t attack=fc_get_u8(actor+PC_PATROL_ATTACK_CLIP);
        if (fc_get_u8(actor+PC_PATROL_REQUESTED_CLIP)!=attack) fc_request_patrol_clip(actor,attack);
    }
}

static void stopped(uint32_t actor,uint32_t target,int32_t distance,uint32_t elapsed) {
    if ((int16_t)fc_get_u16(actor+NEXT)<-1) {
        if (fc_get_u8(actor+PC_PATROL_MODE)!=5) change_mode(actor,5,target);
        if (target) face_target(actor,target,elapsed);
        else fc_request_patrol_clip(actor,0);
        return;
    }
    if ((int16_t)fc_get_u16(actor+SPEED)>0) {
        int16_t direction=fc_get_u16(actor+YAW);
        if (direction!=(int16_t)fc_get_u16(actor+PC_PATROL_YAW)) {
            fc_turn_patrol(actor,direction,elapsed);
            int16_t yaw=fc_get_u16(actor+PC_PATROL_YAW);
            direction=fc_get_u16(actor+YAW);
            if (fc_magnitude32(yaw-direction)<=64) fc_set_u16(actor+PC_PATROL_YAW,direction);
        } else {
            fc_set_u32(actor+FLAGS,fc_get_u32(actor+FLAGS)&~(uint32_t)FC_ROUTE_STOP);
            fc_set_u32(actor+PC_PATROL_SPEED,0);
            fc_vehicle_pose(actor);
            fc_request_patrol_clip(actor,fc_get_u8(actor+PC_PATROL_SLOW_CLIP));
        }
        return;
    }
    uint8_t mode=fc_get_u8(actor+PC_PATROL_MODE);
    if (mode==5) return;
    if (target && distance<=16*(int16_t)fc_get_u16(actor+RANGE)) {
        if (fc_get_u8(actor+PC_PATROL_ACTION)!=2) face_target(actor,target,elapsed);
        return;
    }
    if (mode==1) change_mode(actor,0,target);
    fc_set_u16(actor+SPEED,fc_get_u16(actor+LIMIT));
}

static void running(uint32_t actor,uint32_t target,int32_t distance,uint32_t elapsed) {
    uint8_t mode=fc_get_u8(actor+PC_PATROL_MODE);
    if (fc_patrol_can_engage(mode) && target && distance<=16*(int16_t)fc_get_u16(actor+STOP_DISTANCE)
        && !(fc_get_u8(actor+PC_PATROL_FLAGS)&128)) {
        if (fc_get_u32(actor+PC_PATROL_SPEED)) {
            fc_set_u16(actor+SPEED,0);
        } else {
            if (!mode) change_mode(actor,1,target);
            fc_set_u32(actor+FLAGS,fc_get_u32(actor+FLAGS)|FC_ROUTE_STOP);
            fc_set_u32(actor+PC_PATROL_SPEED,0);
            fc_set_u16(actor+SPEED,0);
            fc_set_u16(actor+PC_PATROL_YAW,fc_get_u16(actor+YAW));
            face_target(actor,target,elapsed);
        }
        return;
    }
    if (!fc_get_u16(actor+SPEED)) fc_set_u16(actor+SPEED,fc_get_u16(actor+LIMIT));
}

static void check_retreat(uint32_t actor) {
    if (fc_get_u8(actor+PC_PATROL_FLAGS)&FC_RIG_NO_RETREAT) return;
    if ((int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH)>=5) return;
    uint8_t mode=fc_get_u8(actor+PC_PATROL_MODE);
    if (mode==FC_PATROL_DYING || mode==4 || mode==6 || change_mode(actor,6,0)) return;
    uint32_t flags=fc_get_u32(actor+FLAGS);
    unsigned command=(flags>>24)&15;
    if (command>=1 && command<=6) fc_set_u32(actor+FLAGS,fc_patrol_command(flags,command+8));
    fc_set_u8(actor+PC_PATROL_MODE,2);
    full_speed(actor);
}

enum PatrolOrder { KEEP_ORDER, RESUME_ROUTE, PURSUE_TARGET };

static enum PatrolOrder update_mode(uint32_t actor,uint32_t target) {
    enum PatrolOrder order=KEEP_ORDER;
    check_retreat(actor);
    switch (fc_get_u8(actor+PC_PATROL_MODE)) {
    case 0:
        if (target) {
            change_mode(actor,1,target);
            order=PURSUE_TARGET;
        }
        if (!fc_get_u16(actor+SPEED)) fc_set_u16(actor+SPEED,fc_get_u16(actor+LIMIT));
        break;
    case 1:
        if (!target) {
            change_mode(actor,0,0);
            order=RESUME_ROUTE;
        }
        break;
    case 2:
        if (!fc_get_u32(actor+SAVED_TARGET)) {
            change_mode(actor,0,0);
            order=RESUME_ROUTE;
        } else if ((int32_t)fc_get_u32(actor+PC_PATROL_SPEED)<(int16_t)fc_get_u16(actor+BASE_SPEED))
            full_speed(actor);
        break;
    case 3: {
        uint32_t flags=fc_get_u32(actor+FLAGS);
        if (flags&0x0f000000u) fc_set_u32(actor+FLAGS,fc_patrol_command(flags,0));
        break;
    }
    case 5:
        if (target) {
            change_mode(actor,1,target);
            order=PURSUE_TARGET;
        } else {
            uint32_t flags=fc_get_u32(actor+FLAGS);
            if (!(flags&FC_ROUTE_STOP)) {
                if (!fc_get_u32(actor+PC_PATROL_SPEED)) fc_set_u32(actor+FLAGS,flags|FC_ROUTE_STOP);
                if (fc_get_u16(actor+SPEED)) fc_set_u16(actor+SPEED,0);
            }
        }
        break;
    case 6:
        if (fc_get_u16(actor+PREVIOUS)==fc_get_u16(actor+GOAL)) {
            if ((int16_t)fc_get_u16(actor+CHARGES)>=0) {
                uint32_t config=fc_get_u32(actor+PC_PATROL_CADENCE);
                fc_set_u16(actor+CHARGES,fc_get_u16(config+4));
            }
            fc_set_u16(actor+PC_ACTOR_HEALTH,fc_get_u16(actor+PC_ACTOR_MAX_HEALTH));
            change_mode(actor,0,0);
            order=RESUME_ROUTE;
        }
        break;
    }
    return order;
}

static int movement_clip(uint32_t actor,int has_target) {
    uint8_t current=fc_get_u8(actor+PC_PATROL_REQUESTED_CLIP);
    uint8_t desired;
    if (fc_get_u8(actor+FLAGS)&FC_ROUTE_STOP) {
        if (current==fc_get_u8(actor+PC_PATROL_TURN_CLIP)) return 0;
        desired=has_target?fc_get_u8(actor+PC_PATROL_ATTACK_CLIP):0;
    } else {
        int fast=fc_get_u8(actor+PC_PATROL_FLAGS)&1;
        if (!fast) {
            int16_t base=fc_get_u16(actor+BASE_SPEED);
            int32_t threshold=(base>>2)+2;
            fast=(int32_t)fc_get_u32(actor+PC_PATROL_SPEED)>threshold;
        }
        desired=fc_get_u8(actor+(fast?PC_PATROL_FAST_CLIP:PC_PATROL_SLOW_CLIP));
    }
    if (desired==current) return 0;
    fc_request_patrol_clip(actor,desired);
    return 1;
}

static void move_patrol(uint32_t actor,uint32_t elapsed,FcFieldRelease *release) {
    fc_move_vehicle(actor,elapsed);
    if (fc_get_u8(actor+PC_PATROL_MODE)!=6 && !fc_get_u16(actor+CHARGES)) change_mode(actor,6,0);
    uint32_t target=fc_get_u32(actor+TARGET);
    int32_t distance=0;
    if (target && fc_get_u32(target+PC_ACTOR_ID)==fc_get_u32(actor+TARGET_ID)) {
        uint32_t delta[3];
        for (unsigned i=0;i<3;i++) {
            uint32_t offset=PC_ACTOR_BOUND_CENTER+4*i;
            delta[i]=fc_get_u32(target+offset)-fc_get_u32(actor+offset);
        }
        uint32_t radii=fc_get_u32(target+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS)
                      +fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
        distance=fc_vector_length(delta)-radii;
    } else target=0;
    if (fc_get_u32(actor+FLAGS)&FC_ROUTE_STOP) stopped(actor,target,distance,elapsed);
    else running(actor,target,distance,elapsed);
    /* Keep this tick's target decision through both policy changes and
       clip selection. A steering callback can have changed the records. */
    enum PatrolOrder order=update_mode(actor,target);
    int changed=movement_clip(actor,target!=0);
    /* A final route or target order limits residual X at the next
       force field. A later clip request supersedes that order. */
    if (release && !changed) {
        if (order==PURSUE_TARGET) release->x=FC_RELEASE_ONE;
        if (order==RESUME_ROUTE) release->x=FC_RELEASE_STOP;
    }
}

static uint32_t advance_clip(uint32_t actor,uint32_t elapsed) {
    uint8_t clip=fc_get_u8(actor+PC_PATROL_REQUESTED_CLIP);
    if (fc_get_u8(actor+PC_PATROL_ACTION) &&
        !fc_patrol_keeps_action(clip,fc_get_u8(actor+PC_PATROL_ATTACK_CLIP)))
        fc_set_u8(actor+PC_PATROL_ACTION,0);
    if (clip==fc_get_u8(actor+PC_PATROL_TURN_CLIP)) elapsed*=21;
    else if (!fc_get_u8(actor+PC_PATROL_ACTION) && fc_patrol_speed_and_cadence(fc_get_u8(actor+PC_PATROL_MODE)))
        elapsed*=fc_get_u32(actor+PC_PATROL_SPEED);
    return fc_clip_step(actor,actor+PC_PATROL_ANIMATION,elapsed,0);
}

static void tick_patrol(uint32_t actor,uint32_t elapsed,FcFieldRelease *release) {
    commands(actor);
    uint32_t weapon=actor+PC_PATROL_CADENCE;
    /* Bit zero reports completion. Compare the entire remaining word
       on each pass, even with multiple six-bit messages. */
    for (uint32_t events=advance_clip(actor,elapsed)>>1;events;events>>=6) {
        switch (fc_patrol_clip_event(events)) {
        case FC_PATROL_NO_EVENT: break;
        case FC_PATROL_END: fc_end_actor(actor,1,1); return;
        case FC_PATROL_DISPATCH:
            fc_set_u8(actor+PC_PATROL_ACTION,1);
            fc_fire_actor_weapon(weapon,actor,actor,1);
            break;
        case FC_PATROL_CHECK_CADENCE:
            if (fc_update_cadence(weapon,elapsed,actor,0,0)) {
                uint8_t attack=fc_get_u8(actor+PC_PATROL_ATTACK_CLIP);
                fc_set_u8(actor+PC_PATROL_ACTION,2);
                fc_clip_select(actor+PC_PATROL_ANIMATION,attack+1,1,1);
            }
            break;
        }
    }
    fc_frame_bounds(actor+PC_ACTOR_MODEL,(int16_t)fc_get_u16(actor+PC_PATROL_FRAME));
    if (!fc_get_u8(actor+PC_PATROL_ACTION) && fc_patrol_speed_and_cadence(fc_get_u8(actor+PC_PATROL_MODE)))
        fc_update_cadence(weapon,elapsed,actor,0,1);
    if (fc_get_u8(actor+PC_PATROL_MODE)!=FC_PATROL_DYING) move_patrol(actor,elapsed,release);
}

uint32_t fc_patrol_actor_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 360;
    case FC_ACTOR_INIT_METHOD: initialize_patrol(message); return 0;
    case 13: fc_follow_contact(actor); return 0;
    case FC_HIT_CONTACT:
        if (fc_get_u8(actor+PC_PATROL_MODE)!=FC_PATROL_DYING) {
            fc_vehicle_encounter(message);
            react(actor,message.argument);
        }
        return 0;
    case FC_HIT_IMPACT:
        if (fc_get_u8(actor+PC_PATROL_MODE)!=FC_PATROL_DYING) {
            fc_common_actor_method(message);
            react(actor,message.impact->source);
        }
        return 0;
    case FC_HIT_PACKET: {
        if (fc_get_u8(actor+PC_PATROL_MODE)==FC_PATROL_DYING) return actor;
        uint32_t damage=fc_common_actor_method(message);
        if ((int32_t)damage>0) react(actor,message.packet->source);
        return damage;
    }
    case FC_ACTOR_DEATH_METHOD:
        if (fc_get_u8(actor+PC_PATROL_MODE)!=FC_PATROL_DYING) stop_patrol(actor);
        return 0;
    case FC_ACTOR_TICK_METHOD: tick_patrol(actor,message.argument,message.field_release); return 0;
    case FC_ACTOR_DRAW_METHOD: return fc_draw_actor(actor,fc_get_u8(actor+GROUPS));
    case 16: return fc_get_u8(actor+GROUPS);
    case 12:
        if (message.argument==6) return (int16_t)fc_get_u16(actor+GOAL);
        break;
    }
    return fc_common_actor_method(message);
}
