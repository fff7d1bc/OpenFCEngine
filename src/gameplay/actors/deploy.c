/* Class 27. Travel follows the authored world-space path. An exposed
   weapon can turn its basis independently of that path. */
#include "actor_callbacks.h"
#include "interactions.h"
#include "native_compound.h"
#include "native_hinge.h"
#include "rewrite_hinge_frame.h"
#include "audio/game_audio.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/combat/rewrite_cadence_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/weapons/actor_fire.h"
#include "gameplay/weapons/impact.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"

enum {
    HIDDEN, EXTENDING, EXPOSED, RETRACTING, DYING, FINISHED
};
enum {
    MANUAL=1, CONCEAL=2, TRACK_TARGET=4, SPIN=16, WAIT_FOR_FRAME=128,
    TARGET=PC_DEPLOY_WEAPON+PC_CADENCE_TARGET, FILTER=PC_DEPLOY_WEAPON+PC_CADENCE_FLAGS,
    ATTACK=PC_DEPLOY_CLIPS+4, GROUPS=PC_DEPLOY_CLIPS+5, DEATH=PC_DEPLOY_CLIPS+6
};

static uint32_t animations(uint32_t actor) {
    return fc_get_u32(fc_get_u32(actor+PC_ACTOR_MODEL)+PC_MODEL_ANIMATIONS);
}

static void initialize_path(uint32_t actor,uint32_t def) {
    uint32_t direction=actor+PC_MOTION_DIRECTION;
    fc_set_u32(direction,fc_hinge_world(fc_get_u16(def+PC_DEPLOY_DEF_X)));
    fc_set_u32(direction+4,fc_hinge_world(fc_get_u16(def+PC_DEPLOY_DEF_Y)));
    uint8_t flags=fc_get_u8(actor+PC_DEPLOY_FLAGS);
    fc_set_u32(direction+8,fc_hinge_world(fc_get_u16(def+PC_DEPLOY_DEF_Z)));
    for (unsigned j=0;j<12;j+=4) {
        uint32_t origin=fc_get_u32(actor+PC_ACTOR_X+j);
        if (flags&FC_DEPLOY_START_FAR) {
            FcDeployAxis far=fc_deploy_from_far(origin,fc_get_u32(direction+j));
            origin=far.anchor;
            fc_set_u32(actor+PC_ACTOR_X+j,origin);
            fc_set_u32(direction+j,far.travel);
        }
        fc_set_u32(actor+PC_DEPLOY_ANCHOR+j,origin);
    }
    fc_set_u32(actor+PC_DEPLOY_PROGRESS,0);
    for (unsigned j=0;j<12;j+=4)
        fc_set_u32(actor+PC_DEPLOY_PATH+j,fc_get_u32(direction+j));
    fc_set_u32(actor+PC_DEPLOY_LENGTH,fc_vector_length(fc_game_pointer(direction)));
}

static void initialize_deployment(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t def=fc_actor_definition(message);
    int32_t rank=fc_surface_rank((int8_t)fc_get_u8(def+PC_DEPLOY_DEF_LAYER));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    fc_set_u32(actor+PC_ACTOR_Y,floor+fc_hinge_world(fc_get_u16(def+PC_DEPLOY_DEF_HEIGHT)));
    fc_set_u16(actor+PC_DEPLOY_YAW,fc_get_u16(def+PC_DEPLOY_DEF_YAW));
    int16_t yaw=fc_get_u16(def+PC_DEPLOY_DEF_YAW);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());

    uint32_t rate=fc_deploy_rate(fc_get_u16(def+PC_DEPLOY_DEF_SPEED));
    fc_set_u32(actor+PC_DEPLOY_RATE,rate);
    if (fc_deploy_needs_minimum(fc_get_u16(def+PC_DEPLOY_DEF_SPEED),rate))
        fc_set_u32(actor+PC_DEPLOY_RATE,1);
    fc_set_u32(actor+PC_MOTION_SPEED,0);
    fc_set_u8(actor+PC_DEPLOY_FLAGS,fc_get_u8(def+PC_DEPLOY_DEF_FLAGS));
    uint16_t period=fc_deploy_period(fc_get_u16(def+PC_DEPLOY_DEF_PERIOD));
    fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,period);
    fc_set_u16(actor+PC_DEPLOY_HIDDEN_PERIOD,period);
    fc_set_u16(actor+PC_DEPLOY_EXPOSED_PERIOD,fc_deploy_period(fc_get_u16(def+PC_DEPLOY_DEF_SECOND_PERIOD)));
    fc_set_u8(actor+PC_DEPLOY_FLAGS,fc_get_u8(def+PC_DEPLOY_DEF_FLAGS));
    fc_set_u8(actor+PC_DEPLOY_ANIM_RATE,0);
    for (unsigned j=0;j<FC_DEPLOY_CLIPS;++j)
        fc_set_u8(actor+PC_DEPLOY_CLIPS+j,fc_deploy_clip(j,fc_get_u8(def+PC_DEPLOY_DEF_CLIPS+j)));
    initialize_path(actor,def);
    fc_set_u8(actor+PC_DEPLOY_STATE,HIDDEN);
    if (fc_get_u8(actor+PC_DEPLOY_FLAGS)&CONCEAL)
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|128);
    uint32_t clips=animations(actor);
    if (clips) fc_clip_initialize(clips,actor+PC_MOTION_ANIMATION,1,0);
    fc_init_cadence(def+PC_DEPLOY_DEF_WEAPON,actor+PC_DEPLOY_WEAPON);
    if (fc_get_u8(actor+PC_DEPLOY_FLAGS)&FC_DEPLOY_SAVE_CHANNEL) {
        uint8_t channel=fc_get_u8(actor+PC_ACTOR_CHANNEL);
        fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
        fc_set_u8(actor+PC_DEPLOY_CHANNEL,channel);
    }
}

static void change_state(uint32_t actor,unsigned next) {
    unsigned previous=fc_get_u8(actor+PC_DEPLOY_STATE);
    if (next==previous) return;
    uint8_t flags=fc_get_u8(actor+PC_DEPLOY_FLAGS);
    if ((flags&CONCEAL) && (previous==HIDDEN || next==HIDDEN)) {
        uint32_t mask=fc_get_u32(actor+PC_ACTOR_FLAGS);
        fc_set_u32(actor+PC_ACTOR_FLAGS,next==HIDDEN?mask|129:mask&~129u);
    }
    if (previous==EXPOSED && (flags&(SPIN|TRACK_TARGET))) {
        for (unsigned j=0;j<12;j+=4)
            fc_set_u32(actor+PC_MOTION_DIRECTION+j,fc_get_u32(actor+PC_DEPLOY_PATH+j));
    }
    if (animations(actor)) {
        uint8_t clip=fc_get_u8(actor+PC_DEPLOY_CLIPS+fc_deployment_clip(next));
        fc_clip_select(actor+PC_MOTION_ANIMATION,clip,1,next==EXPOSED);
    }
    fc_set_u8(actor+PC_DEPLOY_STATE,next);
    if (next==EXTENDING || next==RETRACTING) {
        int32_t speed=fc_get_u32(actor+PC_DEPLOY_RATE);
        fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,18000);
        fc_set_u32(actor+PC_MOTION_SPEED,speed>0?(uint32_t)speed:0);
        return;
    }
    int16_t delay=fc_get_u16(actor+(next==HIDDEN?PC_DEPLOY_HIDDEN_PERIOD:PC_DEPLOY_EXPOSED_PERIOD));
    unsigned duration=delay>0?delay:0;
    flags=fc_get_u8(actor+PC_DEPLOY_FLAGS);
    if (duration && fc_deployment_jitter(next,flags,duration)) {
        /* A one-tick exposed delay consumes the draw without a remainder. */
        uint32_t draw=fc_random_primary();
        if (duration>1) duration+=draw%(duration>>1);
    }
    fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,duration);
    fc_set_u32(actor+PC_MOTION_SPEED,0);
}

static void read_commands(uint32_t actor) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t code=fc_get_u8(slot+PC_MESSAGE_COMMAND);
        if (!code) break;
        uint8_t value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        if (code==85) {
            int next=fc_deployment_request(value,fc_get_u8(actor+PC_DEPLOY_STATE));
            if (next) change_state(actor,next);
        } else if (code==86) fc_set_u8(actor+PC_DEPLOY_ANIM_RATE,value);
        else { ++i; continue; }
        fc_remove_message(actor,i);
    }
}

static void update_center(uint32_t actor) {
    int16_t frame=fc_get_u16(actor+PC_ACTOR_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static void update_sound(uint32_t actor) {
    if (!(fc_get_u8(actor+PC_DEPLOY_FLAGS)&FC_DEPLOY_SAVE_CHANNEL)) return;
    uint8_t state=fc_get_u8(actor+PC_DEPLOY_STATE);
    uint8_t channel=fc_get_u8(actor+PC_DEPLOY_CHANNEL);
    if (state==EXTENDING || state==RETRACTING) fc_set_u8(actor+PC_ACTOR_CHANNEL,channel);
    else if (channel && (fc_get_u32(actor+PC_ACTOR_FLAGS)&0x400000)) {
        fc_stop_actor_sound((int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE));
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
        fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
        fc_set_u32(actor+PC_ACTOR_FLAGS,flags&~0x400000u);
    }
}

static void move(uint32_t actor,uint32_t elapsed,uint8_t state) {
    uint32_t rate=fc_get_u32(actor+PC_DEPLOY_RATE);
    if ((int32_t)rate<=0) {
        uint32_t packet=fc_clip_step(actor,actor+PC_MOTION_ANIMATION,elapsed,0);
        state=fc_get_u8(actor+PC_DEPLOY_STATE);
        if ((state==EXTENDING || state==RETRACTING) && (packet&1))
            fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,0);
        return;
    }
    uint32_t position=fc_get_u32(actor+PC_DEPLOY_PROGRESS);
    uint32_t span=fc_get_u32(actor+PC_DEPLOY_LENGTH);
    uint32_t step=elapsed*rate;
    if (state==RETRACTING) step=0u-step;
    /* Landing exactly on an endpoint leaves the timer running until
       the next step attempts to cross it. */
    if (state==RETRACTING?(int32_t)(position+step)<0:(int32_t)(position+step)>(int32_t)span) {
        step=(state==RETRACTING?0:span)-position;
        fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,0);
    }
    position+=step;
    fc_set_u32(actor+PC_DEPLOY_PROGRESS,position);
    FcDeploymentPosition pos=fc_deployment_position(position,span);
    fc_step(fc_game_pointer(actor+PC_DEPLOY_ANCHOR),fc_game_pointer(actor+PC_DEPLOY_PATH),
            pos.fraction,fc_game_pointer(actor+PC_ACTOR_X),FC_STEP_FULL);
    if (animations(actor)) {
        uint32_t distance=(int32_t)step<0?0u-step:step;
        fc_clip_step(actor,actor+PC_MOTION_ANIMATION,distance,0);
    }
}

static void aim(uint32_t actor,uint32_t elapsed) {
    uint8_t flags=fc_get_u8(actor+PC_DEPLOY_FLAGS);
    uint32_t wanted;
    if (flags&SPIN) wanted=fc_get_u16(actor+PC_DEPLOY_YAW)-2048u;
    else if ((flags&TRACK_TARGET) && fc_get_u32(actor+TARGET)) {
        uint32_t target=fc_get_u32(actor+TARGET);
        uint32_t dx=fc_get_u32(target+PC_ACTOR_BOUND_CENTER)-fc_get_u32(actor+PC_ACTOR_BOUND_CENTER);
        uint32_t dz=fc_get_u32(target+PC_ACTOR_CENTER_Z)-fc_get_u32(actor+PC_ACTOR_CENTER_Z);
        wanted=fc_heading(dz,dx,pc_bearing_knots())>>12;
    } else return;
    wanted&=4095;
    uint32_t yaw=(int16_t)fc_get_u16(actor+PC_DEPLOY_YAW);
    if (wanted==yaw) return;
    FcDeploymentTurn turn=fc_deployment_turn(wanted,yaw,elapsed);
    yaw=(yaw+turn.step)&4095;
    fc_set_u16(actor+PC_DEPLOY_YAW,yaw);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());
    update_center(actor);
    for (unsigned j=0;j<12;j+=4)
        fc_set_u32(actor+PC_MOTION_DIRECTION+j,fc_get_u32(actor+PC_ACTOR_FORWARD+j));
}

static uint32_t play(uint32_t actor,uint32_t elapsed) {
    uint32_t interval=fc_deployment_interval(elapsed,fc_get_u8(actor+PC_DEPLOY_ANIM_RATE));
    return fc_clip_step(actor,actor+PC_MOTION_ANIMATION,interval,0);
}

static void attack(uint32_t actor,uint32_t elapsed) {
    uint32_t weapon=actor+PC_DEPLOY_WEAPON;
    if (!animations(actor)) fc_update_cadence(weapon,elapsed,actor,0,1);
    else {
        unsigned event=(play(actor,elapsed)>>1)&63;
        if (fc_get_u32(weapon+PC_CADENCE_CONFIG)) {
            if (event==2) fc_fire_actor_weapon(weapon,actor,actor,1);
            else if (event==1 && (int16_t)fc_get_u16(actor+PC_DEPLOY_COUNTDOWN)>0 &&
                     fc_get_u8(actor+PC_MOTION_CLIP_INDEX)!=fc_get_u8(actor+ATTACK) &&
                     fc_update_cadence(weapon,elapsed,actor,0,0))
                fc_clip_select(actor+PC_MOTION_ANIMATION,fc_get_u8(actor+ATTACK),1,1);
        }
    }
    aim(actor,elapsed);
}

/* Check for a target from the deployed position. If the clip must
   finish first, the original game keeps that position and filter
   through the rest of the tick. */
static void detect(uint32_t actor,uint32_t elapsed) {
    uint32_t saved[3];
    for (unsigned i=0;i<3;++i) {
        uint32_t axis=actor+PC_ACTOR_X+4*i;
        saved[i]=fc_get_u32(axis);
        fc_set_u32(axis,saved[i]+fc_get_u32(actor+PC_DEPLOY_PATH+4*i));
    }
    uint16_t filter=fc_get_u16(actor+FILTER);
    fc_set_u16(actor+FILTER,filter&~7u);
    if (!fc_update_cadence(actor+PC_DEPLOY_WEAPON,elapsed,actor,0,0))
        fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,0);
    else {
        if (fc_get_u8(actor+PC_DEPLOY_FLAGS)&WAIT_FOR_FRAME) {
            uint32_t clip=fc_get_u32(actor+PC_MOTION_DESCRIPTOR);
            if (fc_get_u16(actor+PC_MOTION_FRAME)!=fc_get_u16(clip+PC_CLIP_LAST)) return;
        }
        change_state(actor,EXTENDING);
    }
    fc_set_u16(actor+FILTER,fc_get_u16(actor+FILTER)|(filter&7));
    for (unsigned i=0;i<3;++i)
        fc_set_u32(actor+PC_ACTOR_X+4*i,saved[i]);
}

static void advance_state(uint32_t actor,uint32_t elapsed) {
    if (fc_get_u8(actor+PC_ACTOR_INBOX)) read_commands(actor);
    uint16_t left=fc_get_u16(actor+PC_DEPLOY_COUNTDOWN);
    if ((fc_get_u8(actor+PC_DEPLOY_FLAGS)&MANUAL) && (int16_t)left>0) return;
    left-=elapsed;
    fc_set_u16(actor+PC_DEPLOY_COUNTDOWN,left);
    if ((int16_t)left>0) return;
    switch (fc_get_u8(actor+PC_DEPLOY_STATE)) {
    case HIDDEN: detect(actor,elapsed); break;
    case EXTENDING: change_state(actor,EXPOSED); break;
    case EXPOSED:
        if (fc_get_u8(actor+PC_MOTION_CLIP_INDEX)!=fc_get_u8(actor+ATTACK))
            change_state(actor,RETRACTING);
        break;
    case RETRACTING: change_state(actor,HIDDEN); break;
    }
}

static void update_deployment(uint32_t actor,uint32_t elapsed) {
    if (fc_get_u8(actor+PC_DEPLOY_STATE)==DYING) {
        uint32_t packet=fc_clip_step(actor,actor+PC_MOTION_ANIMATION,elapsed,0);
        fc_frame_bounds(actor+PC_ACTOR_MODEL,(int16_t)fc_get_u16(actor+PC_MOTION_FRAME));
        if ((packet&~1u)==6) {
            fc_set_u16(actor+PC_ACTOR_HEALTH,65535);
            fc_set_u8(actor+PC_DEPLOY_STATE,FINISHED);
        }
        return;
    }
    advance_state(actor,elapsed);
    uint8_t state=fc_get_u8(actor+PC_DEPLOY_STATE);
    switch (state) {
    case HIDDEN: if (animations(actor)) play(actor,elapsed); break;
    case EXTENDING: case RETRACTING: move(actor,elapsed,state); break;
    case EXPOSED: attack(actor,elapsed); break;
    }
    if (animations(actor))
        fc_frame_bounds(actor+PC_ACTOR_MODEL,(int16_t)fc_get_u16(actor+PC_MOTION_FRAME));
    update_center(actor);
    update_sound(actor);
}

static int stop(uint32_t actor) {
    uint8_t state=fc_get_u8(actor+PC_DEPLOY_STATE);
    if (state==DYING) return 1;
    if (state==FINISHED || !animations(actor)) return 0;
    uint8_t animation=fc_get_u8(actor+DEATH);
    if (animation==255) return 0;
    fc_clip_select(actor+PC_MOTION_ANIMATION,animation,1,1);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    uint8_t selector=fc_get_u8(actor+PC_ACTOR_BANDS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags|1);
    uint8_t mask=fc_impact_damage_mask(fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND));
    fc_set_u16(actor+PC_ACTOR_HEALTH,1);
    fc_set_u8(actor+PC_DEPLOY_STATE,DYING);
    fc_emit_impact(selector,actor,NULL,mask,0);
    return 1;
}

uint32_t fc_deployable_actor_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 276;
    case FC_ACTOR_INIT_METHOD: initialize_deployment(message); return 0;
    case FC_ACTOR_TICK_METHOD: update_deployment(actor,message.argument); return 0;
    case FC_ACTOR_DRAW_METHOD: return fc_draw_actor(actor,fc_get_u8(actor+GROUPS));
    case 16: return fc_get_u8(actor+GROUPS);
    case FC_ACTOR_DEATH_METHOD:
        if (stop(actor)) return 0;
        break;
    }
    return fc_common_actor_method(message);
}
