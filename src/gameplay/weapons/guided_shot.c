/* Guided projectiles keep their source and target generations separately.
   All coordinates and products wrap in the game's fixed-point units. */
#include "impact.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "projectile_launch.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/actors/native_actorsvc.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/combat/actor_search.h"
#include "gameplay/combat/damage.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/terrain_ray.h"
#include "math/native_bank.h"
#include "math/native_geometry.h"
#include "math/native_math.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"
#include "rendering/models/rewrite_anim_layout.h"

static uint32_t signed_half(uint32_t key) {
    return (uint32_t)(int16_t)fc_get_u16(key);
}

static const volatile uint16_t *roots(void) {
    return fc_game_pointer(fc_get_u32(PC_NORM_TABLE));
}

static FcVector vector_at(uint32_t key) {
    return (FcVector){fc_get_u32(key),fc_get_u32(key+4),fc_get_u32(key+8)};
}

static void normalize(uint32_t point[3]) {
    FcVector v={point[0],point[1],point[2]};
    fc_normalize(&v,roots());
    point[0]=v.x;
    point[1]=v.y;
    point[2]=v.z;
}

static uint32_t child_target(uint32_t child) {
    return child?fc_get_u32(child+PC_FLIGHT_TARGET):0;
}

/* Authored searches can use the shot itself. The enemy scan requires
   its source and excludes the recipient of the previous shot. */
static uint32_t select_target(uint32_t shot,uint32_t previous,int companion) {
    uint8_t selector=fc_get_u8(shot+PC_FLIGHT_SELECTOR);
    uint32_t source=fc_get_u32(shot+PC_FLIGHT_SOURCE);
    uint32_t range=signed_half(shot+PC_FLIGHT_RANGE)<<8;
    if (selector!=FC_FLIGHT_ENEMY_SCAN) {
        uint32_t operand=signed_half(shot+PC_FLIGHT_OPERAND);
        FcTargetQuery query={selector,operand,1,range,0xffff0000u,0};
        return fc_find_target(source?source:shot,query);
    }
    if (!source) return 0;
    if (fc_get_u8(source+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY)
        source=fc_get_u32(source+PC_PROXY_OWNER);
    return fc_nearest_target(source,child_target(previous),range,companion?40000u:UINT32_MAX);
}

/* Reacquisition precedes source generation validation. Use the nominal
   value directly here, then its scaled value during acceleration. */
static void reacquire(uint32_t shot) {
    unsigned mask=fc_impact_damage_mask(fc_get_u8(shot+PC_ACTOR_DAMAGE_KIND));
    fc_emit_impact(fc_get_u8(shot+PC_IMPACT_SELECTOR),shot,NULL,mask,FC_IMPACT_VARIANT_MODE);
    uint32_t target=select_target(shot,shot,0);
    if (!target) {
        fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        return;
    }
    fc_set_u16(shot+PC_FLIGHT_TIMER,FC_FLIGHT_GUIDANCE_TICKS);
    fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    fc_set_u32(shot+PC_FLIGHT_TARGET_ID,fc_get_u32(target+PC_ACTOR_ID));
    fc_set_u32(shot+PC_FLIGHT_TARGET,target);
    fc_set_u32(shot+PC_FLIGHT_SPEED,signed_half(shot+PC_FLIGHT_NOMINAL));
}

static uint32_t refresh_shot(uint32_t shot,uint32_t elapsed) {
    uint32_t model=fc_get_u32(shot+PC_ACTOR_MODEL);
    if (model && fc_get_u32(model+PC_FLIGHT_MODEL_ANIM)) {
        uint32_t clip=fc_get_u32(shot+PC_FLIGHT_CLIP);
        uint8_t kind=fc_get_u8(clip+PC_CLIP_KIND);
        uint32_t speed=kind==2?fc_get_u32(shot+PC_FLIGHT_SPEED):0;
        fc_clip_step(shot,shot+PC_FLIGHT_ANIM,fc_flight_animation(kind,speed,elapsed),0);
        fc_frame_bounds(shot+PC_ACTOR_MODEL,signed_half(shot+PC_FLIGHT_ANIM_FRAME));
    }
    uint32_t owner=fc_get_u32(shot+PC_FLIGHT_SOURCE);
    if (fc_actor_link(owner,shot+PC_FLIGHT_SOURCE_ID)==FC_ACTOR_LINK_STALE)
        fc_set_u32(shot+PC_FLIGHT_SOURCE,0);
    uint32_t spawn[]={signed_half(shot+PC_FLIGHT_SPAWN_X)<<8,
                      signed_half(shot+PC_FLIGHT_SPAWN_Y)<<8,
                      signed_half(shot+PC_FLIGHT_SPAWN_Z)<<8};
    return fc_separation(spawn,fc_game_pointer(shot+PC_ACTOR_X));
}

static int companion_direction(uint32_t shot,uint32_t target,unsigned index,
                               uint32_t direction[3]) {
    uint32_t from=shot+PC_ACTOR_BOUND_CENTER,to=target+PC_ACTOR_BOUND_CENTER;
    uint32_t x=fc_get_u32(to)-fc_get_u32(from);
    uint32_t y=fc_get_u32(to+4)-fc_get_u32(from+4);
    uint32_t z=fc_get_u32(to+8)-fc_get_u32(from+8);
    FcFlightSpread offset=fc_flight_spread(index,x,y,z);
    FcVector v={offset.x,offset.y,offset.z};
    fc_normalize(&v,roots());
    if ((int32_t)fc_dot(vector_at(shot+PC_FLIGHT_FORWARD),v).sum<=FC_FLIGHT_VIEW_LIMIT)
        return 0;
    direction[0]=v.x;
    direction[1]=v.y;
    direction[2]=v.z;
    return 1;
}

static void split_shot(uint32_t shot) {
    /* The three companions share characteristics. Each search can
       change the model, owner and options used by the next launch. */
    FcShotSpec spec={
        .rate=fc_get_u16(shot+PC_FLIGHT_NOMINAL),
        .amount=fc_get_u16(shot+PC_ACTOR_CONTACT_DAMAGE),
        .acceleration=fc_get_u16(shot+PC_FLIGHT_ACCELERATION),
        .reach=fc_get_u16(shot+PC_FLIGHT_RANGE)<<4,
        .spread=fc_shift_signed(signed_half(shot+PC_FLIGHT_BLAST),4),
        .bands=fc_get_u8(shot+PC_IMPACT_SELECTOR)
    };
    uint32_t previous=0;
    for (unsigned i=0;i<FC_FLIGHT_CHILDREN;i++) {
        FcFlightCompanion child=fc_flight_companion(i);
        uint32_t target=select_target(shot,child.exclude_previous?previous:shot,1);
        if (!target) {
            target=child_target(child.fallback_previous?previous:shot);
            if (!target) break;
        }
        uint32_t position[3],direction[3];
        memcpy(position,fc_game_pointer(shot+PC_ACTOR_X),sizeof position);
        if (!companion_direction(shot,target,i,direction)) break;
        FcShotLaunch launch={
            .spec=spec,.model=fc_get_u32(shot+PC_ACTOR_MODEL),
            .source=fc_get_u32(shot+PC_FLIGHT_SOURCE),.target=target,
            .flags=fc_get_u32(shot+PC_ACTOR_FLAGS),.options=fc_get_u32(shot+PC_FLIGHT_OPTIONS),
            .position=position,.direction=direction,.subtype=FC_PROJECTILE_CHILD
        };
        previous=fc_launch_shot(&launch);
        if (previous) {
            uint8_t effect=fc_get_u8(shot+PC_FLIGHT_CHILD_EFFECT);
            if (effect) fc_request_effect(previous,effect,NULL,1,0);
        }
    }
    fc_set_u8(shot+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_CHILD);
}

static uint32_t accelerate(uint32_t shot,uint32_t elapsed) {
    uint32_t acceleration=signed_half(shot+PC_FLIGHT_ACCELERATION);
    uint32_t limit=signed_half(shot+PC_FLIGHT_NOMINAL)<<4;
    uint32_t speed=fc_get_u32(shot+PC_FLIGHT_SPEED);
    if (acceleration && (int32_t)speed<(int32_t)limit) {
        FcFlightRate rate=fc_flight_rate(speed,elapsed,acceleration,limit);
        speed=rate.capped?rate.limit:rate.candidate;
        fc_set_u32(shot+PC_FLIGHT_SPEED,speed);
    }
    /* Guidance can reduce speed this tick. Preserve the step already earned. */
    return elapsed*speed;
}

static void lift(uint32_t shot) {
    uint32_t rise=fc_get_u32(shot+PC_ACTOR_Y)-(signed_half(shot+PC_FLIGHT_SPAWN_Y)<<8);
    if ((int32_t)rise>0x4000) fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    uint32_t *direction=fc_game_pointer(shot+PC_FLIGHT_DIRECTION);
    direction[1]=fc_flight_lift(direction[1]).vertical;
    normalize(direction);
    fc_cross(direction,fc_game_pointer(shot+PC_ACTOR_BASIS),fc_game_pointer(shot+PC_FLIGHT_BANK));
}

static void age_guidance(uint32_t shot,uint32_t elapsed) {
    uint16_t left=fc_get_u16(shot+PC_FLIGHT_TIMER)-elapsed;
    fc_set_u16(shot+PC_FLIGHT_TIMER,left);
    /* A long step can expire this signed timer only once. */
    if ((int16_t)left>=0) return;
    FcFlightDecay decay=fc_flight_decay(fc_get_u32(shot+PC_FLIGHT_SPEED));
    fc_set_u32(shot+PC_FLIGHT_SPEED,decay.speed);
    fc_set_u16(shot+PC_FLIGHT_NOMINAL,decay.nominal);
    fc_set_u16(shot+PC_FLIGHT_TIMER,left+FC_FLIGHT_DECAY_TICKS);
    if ((int32_t)decay.speed<16) fc_set_u16(shot+PC_ACTOR_HEALTH,UINT16_MAX);
}

static uint32_t aim_at(uint32_t shot,uint32_t target,uint32_t elapsed,
                       uint32_t predicted[3],uint32_t aim[3]) {
    memcpy(predicted,fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),3*sizeof *predicted);
    if (fc_flight_predict(fc_get_u32(target+PC_ACTOR_ID),fc_get_u32(shot+PC_ACTOR_ID))) {
        uint32_t advance=fc_get_u32(target+PC_MOTION_SPEED)*elapsed;
        fc_step(predicted,fc_game_pointer(target+PC_MOTION_DIRECTION),advance,predicted,FC_STEP_COARSE);
    }
    for (unsigned i=0;i<3;i++) aim[i]=predicted[i]-fc_get_u32(shot+PC_ACTOR_X+4*i);
    uint32_t distance=fc_guidance(aim);

    /* A close protected player drops guidance for subsequent ticks.
       This tick still steers toward the predicted position. */
    if ((int32_t)distance<FC_FLIGHT_PLAYER_DISTANCE) {
        uint8_t kind=fc_get_u8(target+PC_ACTOR_CLASS);
        if (kind==FC_CLASS_PLAYER || kind==FC_CLASS_PLAYER_PROXY) {
            uint32_t base=kind==FC_CLASS_PLAYER_PROXY?fc_get_u32(target+PC_PROXY_OWNER):target;
            uint32_t player=fc_get_u32(base+PC_ACTOR_PLAYER);
            if ((int16_t)fc_get_u16(player+PC_PLAYER_BLINK)>0)
                fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        }
    }
    if (fc_get_u32(shot+PC_FLIGHT_MODE)==FC_GUIDANCE_BIASED) {
        aim[1]+=FC_FLIGHT_BIAS_Y;
        distance=fc_guidance(aim);
    }
    return distance;
}

static void bank_toward(uint32_t shot,const uint32_t aim[3]) {
    uint32_t *direction=fc_game_pointer(shot+PC_FLIGHT_DIRECTION);
    uint32_t turn[]={aim[0]-direction[0],aim[1]-direction[1]+0x2000,aim[2]-direction[2]};
    fc_smooth_vector_history(aim,direction);
    normalize(direction);
    normalize(turn);
    fc_wreckage_motion(turn[0]);
    fc_smooth_vector_history(turn,fc_game_pointer(shot+PC_FLIGHT_BANK));
}

static int track(uint32_t shot,uint32_t elapsed,uint32_t *step,uint32_t predicted[3]) {
    age_guidance(shot,elapsed);
    uint32_t target=fc_get_u32(shot+PC_FLIGHT_TARGET);
    if (fc_actor_link(target,shot+PC_FLIGHT_TARGET_ID)!=FC_ACTOR_LINK_MATCH) {
        fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        return 0;
    }
    uint32_t aim[3];
    uint32_t distance=aim_at(shot,target,elapsed,predicted,aim);
    FcFlightAim steering=fc_flight_aim(*step,distance);
    *step=steering.step;
    switch (steering.steering) {
    case FC_FLIGHT_BLEND: bank_toward(shot,aim); break;
    case FC_FLIGHT_RELEASE: fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT); break;
    case FC_FLIGHT_ALIGN: memcpy(fc_game_pointer(shot+PC_FLIGHT_DIRECTION),aim,sizeof aim); break;
    }
    return 1;
}

static void field_clearance(uint32_t shot,const uint32_t *predicted) {
    if (fc_get_u32(shot+PC_FLIGHT_MODE)==FC_GUIDANCE_BIASED)
        fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    if (!predicted) return;
    uint32_t dz=fc_get_u32(shot+PC_ACTOR_Z)-predicted[2];
    uint32_t dx=fc_get_u32(shot+PC_ACTOR_X)-predicted[0];
    if ((int32_t)fc_distance_value(fc_distance2(dz,dx))<=FC_FLIGHT_FIELD_NEAR) return;
    uint32_t field=fc_flight_height(shot+PC_ACTOR_X);
    FcFlightClearance clearance=fc_flight_clearance(fc_get_u32(shot+PC_ACTOR_Y),field);
    if (!clearance.raise) return;
    FcFlightDecay decay=fc_flight_decay(fc_get_u32(shot+PC_FLIGHT_SPEED));
    fc_set_u32(shot+PC_ACTOR_Y,clearance.raised_y);
    fc_set_u32(shot+PC_FLIGHT_SPEED,decay.speed);
    fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_BIASED);
}

static void travel(uint32_t shot,uint32_t step,const uint32_t *predicted) {
    uint32_t *position=fc_game_pointer(shot+PC_ACTOR_X);
    const uint32_t *previous=fc_game_pointer(shot+PC_FLIGHT_PREVIOUS);
    fc_step(position,fc_game_pointer(shot+PC_FLIGHT_DIRECTION),step,position,FC_STEP_COARSE);
    if (fc_get_u8(shot+PC_FLIGHT_SUBTYPE)==FC_PROJECTILE_FIELD)
        field_clearance(shot,predicted);
    uint32_t hit[3];
    if (fc_cast_ray(previous,position,hit,NULL,0)) {
        memcpy(position,hit,sizeof hit);
        fc_set_u16(shot+PC_ACTOR_HEALTH,UINT16_MAX);
    } else {
        uint32_t floor=fc_floor_height(position,NULL,NULL,NULL);
        if ((int32_t)position[1]>=(int32_t)floor) return;
        for (unsigned i=0;i<3;i++) position[i]=fc_flight_midpoint(previous[i],position[i]);
        fc_set_u16(shot+PC_ACTOR_HEALTH,UINT16_MAX);
    }
}

static void orient(uint32_t shot,uint32_t elapsed) {
    uint32_t hint[]={fc_get_u32(shot+PC_FLIGHT_BANK),fc_get_u32(shot+PC_FLIGHT_BANK+4)+0x20000,
                     fc_get_u32(shot+PC_FLIGHT_BANK+8)};
    uint32_t *basis=fc_game_pointer(shot+PC_ACTOR_BASIS);
    const uint32_t *direction=fc_game_pointer(shot+PC_FLIGHT_DIRECTION);
    if (fc_get_u8(shot+PC_FLIGHT_OPTIONS)&FC_FLIGHT_SPIN) {
        uint32_t angle=fc_flight_spin(fc_get_u16(shot+PC_FLIGHT_SPIN),elapsed);
        fc_set_u16(shot+PC_FLIGHT_SPIN,angle);
        fc_rotate_axes(basis,FC_WORLD_ROTATION,0,0,angle,pc_quarter_wave());
        uint32_t frame[9];
        fc_orientation(FC_FORWARD_UP,direction,hint,frame,roots());
        fc_transform_points(frame,basis,basis,3);
    } else fc_orientation(FC_FORWARD_UP,direction,hint,basis,roots());

    uint32_t model=fc_get_u32(shot+PC_ACTOR_MODEL);
    uint32_t bounds=fc_get_u32(model+PC_FLIGHT_MODEL_BOUNDS);
    uint32_t point=bounds+signed_half(shot+PC_FLIGHT_FRAME)*PC_FLIGHT_BOUND_STRIDE+PC_FLIGHT_BOUND_POINT;
    fc_model_point(basis,fc_game_pointer(point),fc_game_pointer(shot+PC_ACTOR_BOUND_CENTER));
}

static void advance_shot(uint32_t shot,uint32_t elapsed) {
    if (fc_get_u32(shot+PC_FLIGHT_MODE)==FC_GUIDANCE_REACQUIRE) reacquire(shot);
    uint32_t distance=refresh_shot(shot,elapsed);
    if (fc_flight_splits(fc_get_u8(shot+PC_FLIGHT_SUBTYPE),distance)) split_shot(shot);
    if (fc_flight_out_of_range(distance,(int16_t)fc_get_u16(shot+PC_FLIGHT_RANGE)))
        fc_set_u16(shot+PC_ACTOR_HEALTH,UINT16_MAX);
    if ((int16_t)fc_get_u16(shot+PC_ACTOR_HEALTH)>=0) {
        memcpy(fc_game_pointer(shot+PC_FLIGHT_PREVIOUS),fc_game_pointer(shot+PC_ACTOR_X),
               3*sizeof(uint32_t));
        uint32_t step=accelerate(shot,elapsed);
        enum FcFlightStage stage=fc_flight_stage(fc_get_u32(shot+PC_FLIGHT_MODE));
        uint32_t predicted[3];
        int tracking=0;
        if (stage==FC_FLIGHT_LIFT) lift(shot);
        else if (stage==FC_FLIGHT_TRACK) tracking=track(shot,elapsed,&step,predicted);
        if (stage<=FC_FLIGHT_ADVANCE) travel(shot,step,tracking?predicted:NULL);
    }
    /* An expired or stopped shot still publishes its pose and bounds. */
    orient(shot,elapsed);
}

enum { PC_SHOT_PART_OWNER=236, PC_SHOT_TRIGGER_FLAGS=160 };
static uint8_t shot_class(uint32_t actor) { return fc_get_u8(actor+PC_ACTOR_CLASS); }
static uint8_t shot_team(uint32_t actor) { return fc_get_u8(actor+PC_ACTOR_TEAM); }
static uint16_t shot_number(uint32_t actor) { return fc_get_u16(actor+PC_ACTOR_NUMBER); }
static uint32_t proxy_owner(uint32_t proxy) { return fc_get_u32(proxy+PC_PROXY_OWNER); }
static uint32_t part_owner(uint32_t part) { return fc_get_u32(part+PC_SHOT_PART_OWNER); }

static void shot_contact(uint32_t shot,uint32_t other) {
    if (shot_class(other)==FC_CLASS_CONTACT_TRIGGER &&
        (fc_get_u8(other+PC_SHOT_TRIGGER_FLAGS)&FC_SHOT_TRIGGER_PASS)) return;
    if (fc_get_u8(shot+PC_FLIGHT_SUBTYPE)!=FC_PROJECTILE_FIELD) {
        fc_set_u16(shot+PC_ACTOR_HEALTH,UINT16_MAX);
        return;
    }
    int16_t health=(int16_t)fc_get_u16(other+PC_ACTOR_HEALTH);
    int16_t strength=(int16_t)fc_get_u16(other+PC_ACTOR_CONTACT_DAMAGE);
    fc_set_u32(shot+PC_FLIGHT_MODE,FC_GUIDANCE_REACQUIRE);
    uint32_t remaining=fc_get_u16(shot+PC_ACTOR_HEALTH)-fc_contact_cost(health,strength);
    fc_set_u16(shot+PC_ACTOR_HEALTH,remaining);
}

/* Scale area damage by distance from the launch point. The three
   squares round separately and the final strength wraps to 16 bits. */
static int16_t shot_strength(uint32_t shot) {
    if (!(fc_get_u8(shot+PC_FLIGHT_OPTIONS)&FC_SHOT_FALLOFF))
        return (int16_t)fc_get_u16(shot+PC_ACTOR_CONTACT_DAMAGE);
    uint32_t x=fc_shot_world((int16_t)fc_get_u16(shot+PC_FLIGHT_SPAWN_X));
    x-=fc_get_u32(shot+PC_ACTOR_X);
    uint32_t y=fc_shot_world((int16_t)fc_get_u16(shot+PC_FLIGHT_SPAWN_Y));
    uint32_t z=fc_shot_world((int16_t)fc_get_u16(shot+PC_FLIGHT_SPAWN_Z));
    z-=fc_get_u32(shot+PC_ACTOR_Z);
    y-=fc_get_u32(shot+PC_ACTOR_Y);
    FcShotTerms terms=fc_shot_terms(x,y,z);
    int16_t strength=(int16_t)fc_get_u16(shot+PC_ACTOR_CONTACT_DAMAGE);
    uint32_t distance=fc_root_q16(terms.z+terms.y+terms.x);
    int16_t range=(int16_t)fc_get_u16(shot+PC_FLIGHT_RANGE);
    return (int16_t)(strength-fc_shot_falloff(strength,distance,range).loss);
}

static void shot_area(uint32_t shot) {
    if ((int16_t)fc_get_u16(shot+PC_FLIGHT_BLAST)<=0) return;
    int16_t strength=shot_strength(shot);
    if (strength<=0) return;
    uint32_t radius=fc_shot_world((int16_t)fc_get_u16(shot+PC_FLIGHT_BLAST));
    uint32_t source=fc_get_u32(shot+PC_FLIGHT_SOURCE);
    fc_area_damage(fc_game_pointer(shot+PC_ACTOR_X),(uint32_t)strength,radius,source);
}

uint32_t fc_shot_method(FcActorMessage message) {
    uint32_t shot=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_FLIGHT_BYTES;
    case FC_ACTOR_INIT_METHOD:
        fc_initialize_shot(shot,message.request);
        return 0;
    case FC_ACTOR_TICK_METHOD:
        advance_shot(shot,message.argument);
        return 0;
    case FC_ACTOR_QUERY_METHOD: {
        static const FcShotActors actors={
            shot_class,shot_team,shot_number,proxy_owner,part_owner
        };
        uint32_t source=fc_get_u32(shot+PC_FLIGHT_SOURCE);
        return fc_shot_filter(&actors,shot,source,message.argument).decision==FC_SHOT_ACCEPT;
    }
    case FC_HIT_CONTACT:
        shot_contact(shot,message.argument);
        return 0;
    case FC_HIT_PACKET: {
        uint32_t source=message.packet->source;
        if (!source) return 0;
        uint32_t flags=message.packet->flags;
        if ((flags&FC_SHOT_PACKET_CHECK_TEAM) && shot_team(source)==shot_team(shot))
            return 0;
        fc_common_actor_method(message);
        return 0;
    }
    case FC_ACTOR_RELEASE_METHOD: return 0;
    case FC_ACTOR_DEATH_METHOD:
        shot_area(shot);
        break;
    }
    return fc_common_actor_method(message);
}
