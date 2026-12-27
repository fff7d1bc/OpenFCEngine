/* Walking and running are synchronized to the animation. In particular,
   a jump can be prepared on one step and launched by a later clip. */
#include "player_motion.h"
#include "player_step.h"
#include "audio/game_audio.h"
#include "gameplay/physics/terrain_ray.h"
#include "input/native_action.h"
#include "math/native_bank.h"
#include "math/native_math.h"
#include "math/normal_table.h"
#include "rendering/models/animation.h"

enum { WAIT_FOR_CLIP=16, WAIT_FOR_JUMP=32 };
enum { CONTINUE, END_CLIP, START_JUMP };
typedef struct {
    uint32_t clip;
    unsigned transition;
    uint32_t normal[3];
} WalkStep;

static uint32_t walk_intent(uint32_t actor,uint32_t player,uint32_t actions) {
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    uint8_t flags=fc_get_u8(actor+PC_MOTION_FLAGS);
    if (!(actions&FC_PLAYER_JUMP) || (actions&FC_PLAYER_USE) || !fc_walk_jump_probe(mode)
        || (flags&FC_WALK_STEEP)) return fc_walk_request(actions);

    /* A step just ahead changes launch height and preparation time. */
    uint32_t point[]={
        fc_get_u32(actor+PC_ACTOR_X)+fc_shift_signed(fc_get_u32(actor+PC_MOTION_FACING_X),3),
        fc_get_u32(actor+PC_ACTOR_Y)+65536,
        fc_get_u32(actor+PC_ACTOR_Z)+fc_shift_signed(fc_get_u32(actor+PC_MOTION_FACING_Z),3)
    };
    uint32_t support=0;
    uint32_t floor=fc_floor_height(point,NULL,NULL,&support);
    int32_t rise=(int32_t)(floor-fc_get_u32(actor+PC_ACTOR_Y));
    if (rise<=0xae1) return FC_WALK_FAST_PREPARE;
    if (rise>0x2333 && !(fc_get_u8(player+PC_PLAYER_JUMP_FLAGS)&1))
        fc_set_u8(actor+PC_MOTION_FLAGS,fc_get_u8(actor+PC_MOTION_FLAGS)|FC_WALK_REDUCE_LIFT);
    return FC_WALK_JUMP_PREPARE;
}

static unsigned clip_options(uint32_t actor) {
    return fc_get_u8(fc_get_u32(actor+PC_MOTION_DESCRIPTOR)+PC_CLIP_OPTIONS);
}

static unsigned walk_admit(uint32_t actor,uint32_t intent,uint32_t actions) {
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS);
    if (!(flags&FC_WALK_AIRBORNE) && fc_walk_steering(mode) && !intent) {
        mode=FC_WALK_IDLE;
        fc_set_u8(actor+PC_MOTION_MODE,mode);
    }
    if (flags&(FC_WALK_AIRBORNE|FC_WALK_STEEP)) flags&=~WAIT_FOR_JUMP;
    if (!mode && !(intent&31)) flags&=~(WAIT_FOR_CLIP|WAIT_FOR_JUMP|FC_WALK_LANDED);
    fc_set_u8(actor+PC_MOTION_FLAGS,flags);
    unsigned transition=(flags&WAIT_FOR_CLIP)?END_CLIP:(flags&WAIT_FOR_JUMP)?START_JUMP:CONTINUE;
    if ((actions&FC_PLAYER_JUMP) && mode==FC_WALK_FORWARD && !transition) return START_JUMP;
    FcWalkChange change=fc_walk_change(mode,intent,flags,clip_options(actor)&2,
                                       fc_get_u8(actor+PC_MOTION_CLIP_INDEX));
    if (change.consume_landing) {
        transition=END_CLIP;
        fc_set_u8(actor+PC_MOTION_FLAGS,flags&~FC_WALK_LANDED);
    }
    if (change.commit) fc_set_u8(actor+PC_MOTION_MODE,intent&31);
    return transition;
}

static uint32_t walk_turn(uint32_t actor,uint32_t intent) {
    unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS)&~FC_WALK_LANDED;
    fc_set_u8(actor+PC_MOTION_FLAGS,flags);
    unsigned clip=0;
    if (!(flags&FC_WALK_AIRBORNE) && (intent&96)) {
        uint32_t amount=(intent&64)?32:0u-32;
        uint32_t turn=fc_walk_turn(amount,fc_get_u32(actor+PC_MOTION_SPEED));
        fc_set_u16(actor+PC_ACTOR_HEADING,fc_get_u16(actor+PC_ACTOR_HEADING)+turn);
        clip=(int32_t)turn>0?15:14;
    }
    if (fc_get_u8(actor+PC_MOTION_TURN_QUEUED)) {
        unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
        if (mode!=(intent&31) && fc_walk_steering(mode)) fc_set_u8(actor+PC_MOTION_MODE,0);
        fc_turn_from_contact(actor);
        fc_set_u8(actor+PC_MOTION_TURN_QUEUED,0);
    }
    face_heading(actor);
    fc_set_u32(actor+PC_MOTION_FACING_Y,0);
    return clip;
}

static void walk_idle(uint32_t actor,uint32_t intent,WalkStep *step) {
    if (intent) {
        fc_set_u8(actor+PC_MOTION_IDLE,0);
        return;
    }
    uint8_t delay=fc_get_u8(actor+PC_MOTION_IDLE)+1;
    fc_set_u8(actor+PC_MOTION_IDLE,delay);
    if (!delay || (fc_get_u8(actor+PC_MOTION_CLIP_INDEX) && fc_get_u8(actor+PC_MOTION_CLIP)==16)) {
        fc_set_u8(actor+PC_MOTION_IDLE,0);
        step->clip=16;
    }
}

static FcWalkProfile walk_profile(uint32_t actor,uint32_t intent,WalkStep *step) {
    unsigned delay=fc_get_u8(actor+PC_MOTION_DELAY);
    if (delay) fc_set_u8(actor+PC_MOTION_DELAY,--delay);
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS);
    if ((flags&FC_WALK_USING) && mode!=FC_WALK_USE_JUMP) {
        fc_player_stance(actor,0);
        flags=fc_get_u8(actor+PC_MOTION_FLAGS)&~FC_WALK_USING;
        fc_set_u8(actor+PC_MOTION_FLAGS,flags);
    }
    if (flags&FC_WALK_AIRBORNE) {
        step->clip=fc_get_u8(actor+PC_MOTION_CLIP);
        FcWalkProfile air={0};
        if (delay==1 && mode==FC_WALK_JUMP_RISE) {
            air.thrust=fc_walk_air_lift(flags);
            fc_set_u8(actor+PC_MOTION_FLAGS,flags&~FC_WALK_REDUCE_LIFT);
        }
        return air;
    }
    if (mode==FC_WALK_JUMP_RISE || mode>=FC_WALK_MODE_COUNT) return (FcWalkProfile){0};
    FcWalkProfile profile=fc_walk_profile(mode,0);
    if (mode==FC_WALK_IDLE) {
        walk_idle(actor,intent,step);
        return profile;
    }
    step->clip=profile.clip;
    if (mode==FC_WALK_JUMP_LAUNCH) fc_set_u8(actor+PC_MOTION_DELAY,profile.delay);
    if (profile.advance_to) fc_set_u8(actor+PC_MOTION_MODE,profile.advance_to);
    if (mode==FC_WALK_USE_JUMP) {
        if (!(flags&FC_WALK_USING)) fc_player_stance(actor,1);
        fc_set_u8(actor+PC_MOTION_FLAGS,fc_get_u8(actor+PC_MOTION_FLAGS)|FC_WALK_USING);
    }
    return profile;
}

static void walk_velocity(uint32_t actor,uint32_t player,FcWalkProfile profile,uint32_t actions) {
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    unsigned diagonal=(mode>=FC_WALK_SLOW_FORWARD && mode<=FC_WALK_BACK && !(actions&FC_PLAYER_JUMP))
                       ?fc_diagonal_direction(actions):0;
    uint32_t force[3]={0,profile.lift[fc_get_u8(player+PC_PLAYER_JUMP_FLAGS)&1],0};
    fc_walk_force(actor,profile.thrust,profile.lateral,diagonal,force);
    int pushed=fc_apply_player_push(actor,force);
    uint32_t base=player+PC_PLAYER_VELOCITY_X;
    uint32_t x=fc_get_u32(base)+force[0];
    uint32_t y=fc_get_u32(base+4)+force[1];
    uint32_t z=fc_get_u32(base+8)+force[2];
    if ((int32_t)y < -0xc0000) y=0u-0xc0000;
    if (!pushed && profile.brake) {
        uint32_t pilot=fc_get_u32(actor+PC_ACTOR_PLAYER);
        int8_t surface=(int8_t)fc_get_u8(pilot+PC_PLAYER_SURFACE_FACTOR);
        if (fc_walk_stopped(fc_largest_component((FcVector){x,y,z}),surface)) x=y=z=0;
    }
    fc_set_u32(base,x);
    fc_set_u32(base+4,y);
    fc_set_u32(base+8,z);
}

static FcVector walk_position(uint32_t actor,uint32_t player) {
    FcVector previous=advance_position(actor,player);
    if ((int32_t)fc_get_u32(player+PC_PLAYER_VELOCITY_Y)>16) {
        /* Only a rising unit needs a segment query at its upper extent. */
        uint32_t start[]={previous.x,previous.y+0x24c0,previous.z};
        uint32_t end[]={fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Y)+0x24c0,
                        fc_get_u32(actor+PC_ACTOR_Z)};
        if (fc_cast_ray(start,end,NULL,NULL,1)&7) {
            uint32_t velocity=player+PC_PLAYER_VELOCITY_X;
            fc_set_u32(velocity+4,0);
            fc_set_u32(velocity,(uint32_t)((int32_t)fc_get_u32(velocity)/2));
            fc_set_u32(velocity+8,(uint32_t)((int32_t)fc_get_u32(velocity+8)/2));
        }
    }
    return previous;
}

static uint32_t walk_support(uint32_t actor,uint32_t player,WalkStep *step) {
    uint32_t point[]={fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Y)+0xccc,
                      fc_get_u32(actor+PC_ACTOR_Z)};
    uint32_t material=0,support=0;
    uint32_t floor=fc_floor_height(point,step->normal,&material,&support);
    uint32_t pilot=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if (fc_get_u8(pilot+PC_PLAYER_SUPPORT_LATCH)) {
        fc_set_u32(pilot+PC_PLAYER_VELOCITY_Y,0);
        floor=fc_get_u32(actor+PC_ACTOR_Y)-192;
    }
    apply_support(actor,support,material);
    uint32_t *history=fc_game_pointer(player+PC_PLAYER_NORMAL_X);
    fc_smooth_vector_history(step->normal,history);
    FcVector normal={history[0],history[1],history[2]};
    if (fc_normalize(&normal,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)))) {
        history[0]=normal.x;
        history[1]=normal.y;
        history[2]=normal.z;
    }
    return floor;
}

/* Cancel a step over a ledge when the previous support is still close
   enough. Retain the original floor normal for the jump decision. */
static bool walk_ledge(uint32_t actor,uint32_t player,FcVector previous,WalkStep *step) {
    if (!fc_walk_jump_retry(fc_get_u8(actor+PC_MOTION_MODE))
        || (fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_STEEP)
        || fc_get_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_SUPPORT_LATCH)) return false;
    fc_set_u8(actor+PC_MOTION_MODE,FC_WALK_IDLE);
    step->clip=0;
    uint32_t point[]={previous.x,previous.y+0xccc,previous.z};
    uint32_t material=0,support=0;
    uint32_t floor=fc_floor_height(point,NULL,&material,&support);
    if (fc_walk_above_floor(fc_get_u32(actor+PC_ACTOR_Y),floor)) return false;
    fc_set_u32(actor+PC_ACTOR_X,previous.x);
    fc_set_u32(actor+PC_ACTOR_Y,previous.y);
    fc_set_u32(actor+PC_ACTOR_Z,previous.z);
    material&=~0xc0u;
    if (material) fc_step_on_surface(actor,material);
    fc_set_u32(player+PC_PLAYER_VELOCITY_X,0);
    fc_set_u32(player+PC_PLAYER_VELOCITY_Z,0);
    return true;
}

static uint32_t walk_landing(uint32_t actor,uint32_t player,FcVector previous,WalkStep *step) {
    uint32_t floor=walk_support(actor,player,step);
    uint32_t height=fc_get_u32(actor+PC_ACTOR_Y);
    uint32_t damage=0;
    if ((int32_t)floor>(int32_t)height) {
        unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS);
        uint32_t vertical=fc_get_u32(player+PC_PLAYER_VELOCITY_Y);
        if (flags&FC_WALK_AIRBORNE) {
            fc_set_u8(actor+PC_MOTION_FLAGS,(flags&~FC_WALK_AIRBORNE)|FC_WALK_LANDED);
            fc_set_u32(player+PC_PLAYER_VELOCITY_Y,0);
            uint32_t impact=0u-vertical;
            if ((int32_t)impact>(int32_t)fc_walk_impact_limit(clip_options(actor))) {
                fc_set_u8(actor+PC_MOTION_MODE,FC_WALK_HARD_LANDING);
                damage=fc_landing_damage(actor,impact);
            }
        } else if (fc_get_u8(actor+PC_MOTION_MODE)==FC_WALK_JUMP_RISE && (int32_t)vertical < -64) {
            fc_set_u32(player+PC_PLAYER_VELOCITY_Y,0);
        }
    } else if (fc_walk_above_floor(height,floor)) {
        if (!walk_ledge(actor,player,previous,step))
            fc_set_u8(actor+PC_MOTION_FLAGS,fc_get_u8(actor+PC_MOTION_FLAGS)|FC_WALK_AIRBORNE);
        return 0;
    }
    fc_set_u32(actor+PC_ACTOR_Y,floor);
    return damage;
}

static void walk_contact(uint32_t actor,uint32_t clip) {
    if (fc_get_u8(actor+PC_MOTION_MODE)==FC_WALK_RUN_RISE) {
        unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS);
        if (!(flags&FC_WALK_LANDED)) fc_set_u8(actor+PC_MOTION_FLAGS,flags|FC_WALK_AIRBORNE);
    }
    resolve_contacts(actor);
    if (clip!=fc_get_u8(actor+PC_MOTION_CLIP) || (clip && !fc_get_u8(actor+PC_MOTION_CLIP_INDEX))) {
        fc_clip_select(actor+PC_MOTION_ANIMATION,clip,1,1);
        fc_set_u8(actor+PC_MOTION_CLIP,clip);
    }
}

static uint32_t walk_rate(uint32_t actor,uint32_t player) {
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    if (fc_walk_fixed_rate(mode)) return 160;
    uint32_t x=fc_get_u32(player+PC_PLAYER_VELOCITY_X);
    uint32_t y=fc_get_u32(player+PC_PLAYER_VELOCITY_Y);
    uint32_t z=fc_get_u32(player+PC_PLAYER_VELOCITY_Z);
    uint32_t speed=fc_root_q16(fc_fixed_product(x,x)+fc_fixed_product(y,y)+fc_fixed_product(z,z));
    uint32_t pilot=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int8_t material=(int8_t)fc_get_u8(pilot+PC_PLAYER_SURFACE_FACTOR);
    uint32_t rate=fc_shift_signed(speed,8);
    if (material) rate*=4u-material;
    uint32_t minimum=fc_walk_minimum_rate(mode);
    return (int32_t)rate<(int32_t)minimum?minimum:rate;
}

static unsigned walk_slope(uint32_t actor,WalkStep *step) {
    uint32_t slope[]={step->normal[0],step->normal[2]};
    unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS)&~FC_WALK_STEEP;
    if ((int32_t)fc_planar(slope)>0xa000) flags|=FC_WALK_STEEP;
    fc_set_u8(actor+PC_MOTION_FLAGS,flags);
    if (step->transition!=START_JUMP || (flags&FC_WALK_AIRBORNE)) return step->transition;
    if (!(flags&FC_WALK_STEEP)) {
        int16_t frame=(int16_t)fc_get_u16(actor+PC_MOTION_FRAME);
        fc_clip_select(actor+PC_MOTION_ANIMATION,fc_walk_jump_frame(frame),1,1);
        fc_set_u8(actor+PC_MOTION_MODE,FC_WALK_RUN_LAUNCH);
        fc_set_u8(actor+PC_MOTION_FLAGS,fc_get_u8(actor+PC_MOTION_FLAGS)&~(WAIT_FOR_CLIP|WAIT_FOR_JUMP));
    }
    return CONTINUE;
}

static void walk_animate(uint32_t actor,uint32_t rate,unsigned transition) {
    uint32_t result=fc_clip_step(actor,actor+PC_MOTION_ANIMATION,rate,transition);
    unsigned flags=fc_get_u8(actor+PC_MOTION_FLAGS);
    if (result&1) fc_set_u8(actor+PC_MOTION_FLAGS,flags&~WAIT_FOR_CLIP);
    else if (transition) fc_set_u8(actor+PC_MOTION_FLAGS,flags|(8u<<transition));

    /* The completion bit precedes six-bit sound IDs, low ID first.
       Even a zero between two events reaches the sound loop. */
    for (uint32_t event=result>>1;event;event>>=6) fc_sound_loop(event&63,actor);
    if (clip_options(actor)&4) {
        unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
        if (mode==FC_WALK_JUMP_PREPARE || mode==FC_WALK_FAST_PREPARE)
            fc_set_u8(actor+PC_MOTION_MODE,mode+1);
    }
    if (!fc_get_u8(actor+PC_MOTION_CLIP_INDEX) && (result&1)) {
        fc_set_u8(actor+PC_MOTION_MODE,FC_WALK_IDLE);
        fc_sound_loop(39,actor);
    }
}

uint32_t fc_walk_player(uint32_t actor,uint32_t steps,uint32_t actions) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t intent=walk_intent(actor,player,actions);
    uint32_t damage=0;
    while ((int32_t)steps>0) {
        WalkStep step={0};
        step.transition=walk_admit(actor,intent,actions);
        step.clip=walk_turn(actor,intent);
        FcWalkProfile profile=walk_profile(actor,intent,&step);
        walk_velocity(actor,player,profile,actions);
        FcVector previous=walk_position(actor,player);
        damage+=walk_landing(actor,player,previous,&step);
        walk_contact(actor,step.clip);
        uint32_t rate=walk_rate(actor,player);
        walk_animate(actor,rate,walk_slope(actor,&step));
        --steps;
    }
    publish_movement(actor,player);
    fc_frame_bounds(actor+PC_ACTOR_MODEL,(uint32_t)(int16_t)fc_get_u16(actor+PC_MOTION_FRAME));
    return damage;
}
