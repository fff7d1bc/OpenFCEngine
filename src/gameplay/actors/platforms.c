/* Actors that contribute a walkable surface. The carrier's model bounds
   are live inputs to floor queries, including during an update. */
#include "platforms.h"
#include "gameplay/player/player_state.h"
#include "actor_callbacks.h"
#include "interactions.h"
#include "native_hinge.h"
#include "native_moving_platform.h"
#include "native_world.h"
#include "rewrite_actor_order.h"
#include "rewrite_hinge_frame.h"
#include "rewrite_moving_platform_layout.h"
#include "audio/game_audio.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/physics/floor.h"
#include "gameplay/scripts/actor_inbox.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"

static uint32_t support_slot(uint32_t index) {
    return PC_PLATFORM_SUPPORT_LIST+PC_PLATFORM_SUPPORT_BYTES*index;
}

void fc_register_support(uint32_t actor,uint8_t material) {
    uint32_t count=fc_get_u32(PC_PLATFORM_SUPPORT_COUNT);
    if (count==FC_PLATFORM_SUPPORTS) return;
    uint32_t slot=support_slot(count);
    fc_set_u32(slot,actor);
    fc_set_u8(slot+PC_PLATFORM_SUPPORT_MATERIAL,material);
    fc_set_u32(PC_PLATFORM_SUPPORT_COUNT,count+1);
}

void fc_unregister_support(uint32_t actor) {
    int32_t count=fc_get_u32(PC_PLATFORM_SUPPORT_COUNT);
    for (int32_t i=0;i<count;i++) {
        uint32_t slot=support_slot(i);
        if (fc_get_u32(slot)!=actor) continue;
        fc_set_u32(PC_PLATFORM_SUPPORT_COUNT,--count);
        if (i<count) {
            uint32_t tail=support_slot(count);
            fc_set_u32(slot,fc_get_u32(tail));
            /* The material was written as a byte but the whole word moves. */
            fc_set_u32(slot+PC_PLATFORM_SUPPORT_MATERIAL,fc_get_u32(tail+PC_PLATFORM_SUPPORT_MATERIAL));
        } else fc_set_u32(slot,0);
        return;
    }
}

static void update_center(uint32_t actor,int16_t frame) {
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static void rotate_platform(uint32_t actor,unsigned mode,uint32_t angle) {
    uint32_t heading=mode==FC_PLATFORM_TURN_FIRST?0:fc_get_u32(actor+PC_PLATFORM_HEADING);
    FcPlatformAngles angles=fc_platform_angles(mode,heading,angle);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,angles.first,
                   angles.second,angles.third,pc_quarter_wave());
}

static void initialize_turn(uint32_t actor,uint32_t def,unsigned mode) {
    uint32_t heading=0;
    if (mode==FC_PLATFORM_TURN_FIRST) {
        heading=(int16_t)fc_get_u16(def+PC_PLATFORM_DEF_HEADING);
        fc_set_u32(actor+PC_PLATFORM_FROM_ANGLE,heading);
        heading=fc_get_u16(def+PC_PLATFORM_DEF_HEADING);
    } else {
        fc_set_u32(actor+PC_PLATFORM_FROM_ANGLE,0);
        fc_set_u32(actor+PC_PLATFORM_HEADING,(int16_t)fc_get_u16(def+PC_PLATFORM_DEF_HEADING));
    }
    uint32_t travel=fc_get_u32(def+PC_PLATFORM_DEF_TRAVEL);
    fc_set_u32(actor+PC_PLATFORM_TO_ANGLE,fc_platform_end_angle(mode,heading,travel));
    if (fc_get_u8(def+PC_PLATFORM_DEF_FLAGS)&FC_PLATFORM_START_FAR) {
        uint32_t angle=fc_get_u32(actor+PC_PLATFORM_TO_ANGLE);
        fc_set_u32(actor+PC_PLATFORM_ANGLE,angle);
        fc_set_u8(actor+PC_PLATFORM_DIRECTION,1);
        rotate_platform(actor,mode,angle);
    } else {
        uint32_t angle=fc_get_u32(actor+PC_PLATFORM_FROM_ANGLE);
        fc_set_u8(actor+PC_PLATFORM_DIRECTION,0);
        fc_set_u32(actor+PC_PLATFORM_ANGLE,angle);
    }
    update_center(actor,fc_get_u16(actor+PC_PLATFORM_FRAME));
}

static void initialize_linear(uint32_t actor,uint32_t def) {
    if ((int32_t)fc_get_u32(actor+PC_PLATFORM_SPEED)<=0) fc_set_u32(actor+PC_PLATFORM_SPEED,0);
    if (fc_get_u32(def+PC_PLATFORM_DEF_TRAVEL)>>31)
        fc_set_u32(actor+PC_PLATFORM_SPEED,0u-fc_get_u32(actor+PC_PLATFORM_SPEED));
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_PLATFORM_FROM_X+4*i,fc_get_u32(actor+PC_ACTOR_X+4*i));
    /* Even a far start publishes the bounds of the starting pose first. */
    update_center(actor,fc_get_u16(actor+PC_PLATFORM_FRAME));
    uint8_t mode=fc_get_u8(actor+PC_PLATFORM_MODE);
    if (mode==FC_PLATFORM_LIFT) {
        uint32_t x=fc_get_u32(actor+PC_PLATFORM_FROM_X);
        uint32_t z=fc_get_u32(actor+PC_PLATFORM_FROM_Z);
        uint32_t y=fc_get_u32(actor+PC_PLATFORM_FROM_Y);
        fc_set_u32(actor+PC_PLATFORM_TO_X,x);
        fc_set_u32(actor+PC_PLATFORM_TO_Z,z);
        fc_set_u32(actor+PC_PLATFORM_TO_Y,y+fc_get_u32(def+PC_PLATFORM_DEF_TRAVEL));
    } else if (fc_platform_motion(mode)==FC_PLATFORM_SLIDE) {
        uint32_t axis=actor+(mode==FC_PLATFORM_SLIDE_FIRST?PC_ACTOR_BASIS:PC_PLATFORM_THIRD);
        uint32_t travel=fc_get_u32(def+PC_PLATFORM_DEF_TRAVEL);
        fc_step(fc_game_pointer(actor+PC_ACTOR_X),fc_game_pointer(axis),travel,
                fc_game_pointer(actor+PC_PLATFORM_TO_X),FC_STEP_FULL);
    }
    if (fc_get_u8(def+PC_PLATFORM_DEF_FLAGS)&FC_PLATFORM_START_FAR) {
        fc_set_u8(actor+PC_PLATFORM_DIRECTION,1);
        for (unsigned i=0;i<3;i++)
            fc_set_u32(actor+PC_ACTOR_X+4*i,fc_get_u32(actor+PC_PLATFORM_TO_X+4*i));
    } else fc_set_u8(actor+PC_PLATFORM_DIRECTION,0);
}

static void initialize_platform(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor,def=fc_actor_definition(message);
    int32_t rank=fc_surface_rank((int8_t)fc_get_u8(def+PC_PLATFORM_DEF_LAYER));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    fc_set_u32(actor+PC_ACTOR_Y,floor+fc_hinge_world(fc_get_u16(def+PC_PLATFORM_DEF_HEIGHT)));
    int16_t yaw=fc_get_u16(def+PC_PLATFORM_DEF_HEADING);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());
    uint32_t speed=fc_platform_rate(fc_get_u32(def+PC_PLATFORM_DEF_RATE));
    uint8_t loop=fc_get_u8(actor+PC_ACTOR_CHANNEL);
    fc_set_u32(actor+PC_PLATFORM_SPEED,speed);
    fc_set_u8(actor+PC_PLATFORM_MODE,fc_get_u8(def+PC_PLATFORM_DEF_MODE));
    uint8_t stop=fc_get_u8(def+PC_PLATFORM_DEF_STOP);
    fc_set_u8(actor+PC_PLATFORM_LOOP,loop);
    uint8_t mode=fc_get_u8(actor+PC_PLATFORM_MODE);
    fc_set_u8(actor+PC_PLATFORM_STOP,stop);
    fc_set_u8(actor+PC_PLATFORM_FLAGS,fc_get_u8(def+PC_PLATFORM_DEF_FLAGS));
    if (fc_platform_motion(mode)==FC_PLATFORM_ROTATE) initialize_turn(actor,def,mode);
    else initialize_linear(actor,def);
    if (fc_get_u8(actor+PC_PLATFORM_FLAGS)&FC_PLATFORM_FLOOR) fc_register_support(actor,0);
    if (fc_get_u8(actor+PC_PLATFORM_FLAGS)&FC_PLATFORM_REVERSE_START) {
        uint8_t direction=fc_get_u8(actor+PC_PLATFORM_DIRECTION);
        fc_set_u8(actor+PC_PLATFORM_DIRECTION,fc_platform_reverse_start(direction));
    } else fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
}

/* The movement sound follows an attempted step, including an angle
   increment or height change that rounds to zero. */
static int turn(uint32_t actor,uint8_t direction,uint32_t movement) {
    uint32_t angle=fc_get_u32(actor+PC_PLATFORM_ANGLE);
    uint32_t target=fc_get_u32(actor+(direction?PC_PLATFORM_TO_ANGLE:PC_PLATFORM_FROM_ANGLE));
    if (angle==target) return 0;
    uint32_t delta,distance,sign;
    uint32_t next=fc_angle_advance(angle,target,movement,&delta,&distance,&sign);
    if (next!=angle) {
        uint8_t flags=fc_get_u8(actor+PC_PLATFORM_FLAGS);
        fc_set_u32(actor+PC_PLATFORM_ANGLE,next);
        if ((flags&FC_PLATFORM_BOUNCE) && next==target)
            fc_set_u8(actor+PC_PLATFORM_DIRECTION,fc_platform_bounce(direction));
        rotate_platform(actor,fc_get_u8(actor+PC_PLATFORM_MODE),next);
        update_center(actor,fc_get_u16(actor+PC_PLATFORM_FRAME));
    }
    return 1;
}

static void slide_axis(uint32_t coordinate,uint32_t target,uint32_t step) {
    uint32_t value=fc_get_u32(coordinate)+step;
    fc_set_u32(coordinate,value);
    if (fc_platform_passed(value,target,step)) fc_set_u32(coordinate,target);
}

static int slide(uint32_t actor,uint8_t mode,uint8_t direction,uint32_t movement) {
    uint32_t x=fc_get_u32(actor+(direction?PC_PLATFORM_TO_X:PC_PLATFORM_FROM_X));
    uint32_t z=fc_get_u32(actor+(direction?PC_PLATFORM_TO_Z:PC_PLATFORM_FROM_Z));
    if (x==fc_get_u32(actor+PC_ACTOR_X) && z==fc_get_u32(actor+PC_ACTOR_Z)) return 0;
    uint32_t axis=actor+(mode==FC_PLATFORM_SLIDE_THIRD?PC_PLATFORM_THIRD:PC_ACTOR_BASIS);
    uint32_t dx=fc_fixed16(movement,fc_get_u32(axis));
    uint32_t dz=fc_fixed16(movement,fc_get_u32(axis+8));
    slide_axis(actor+PC_ACTOR_X,x,dx);
    slide_axis(actor+PC_ACTOR_Z,z,dz);
    if ((fc_get_u8(actor+PC_PLATFORM_FLAGS)&FC_PLATFORM_BOUNCE) &&
        fc_get_u32(actor+PC_ACTOR_X)==x && fc_get_u32(actor+PC_ACTOR_Z)==z) {
        uint8_t live=fc_get_u8(actor+PC_PLATFORM_DIRECTION);
        fc_set_u8(actor+PC_PLATFORM_DIRECTION,fc_platform_bounce(live));
    }
    update_center(actor,fc_get_u16(actor+PC_PLATFORM_FRAME));
    return 1;
}

static int rise(uint32_t actor,uint8_t direction,uint32_t velocity,uint32_t elapsed) {
    uint32_t height=fc_get_u32(actor+PC_ACTOR_Y);
    uint32_t target=fc_get_u32(actor+(direction?PC_PLATFORM_TO_Y:PC_PLATFORM_FROM_Y));
    if (height==target) return 0;
    FcPlatformLift lift=fc_platform_lift(height,target,velocity,elapsed);
    if (lift.height!=height) {
        uint8_t flags=fc_get_u8(actor+PC_PLATFORM_FLAGS);
        fc_set_u32(actor+PC_ACTOR_Y,lift.height);
        if ((flags&FC_PLATFORM_BOUNCE) && lift.height==target)
            fc_set_u8(actor+PC_PLATFORM_DIRECTION,fc_platform_bounce(direction));
        update_center(actor,fc_get_u16(actor+PC_PLATFORM_FRAME));
    }
    return 1;
}

static void platform_sound(uint32_t actor,int moving) {
    if (moving) {
        if (!(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_PLATFORM_PLAYING) &&
            !fc_get_u8(actor+PC_ACTOR_CHANNEL)) {
            uint8_t sound=fc_get_u8(actor+PC_PLATFORM_LOOP);
            if (sound) fc_set_u8(actor+PC_ACTOR_CHANNEL,sound);
        }
        for (unsigned i=0;i<3;i++)
            fc_set_u32(actor+PC_PLATFORM_LAST_AXIS+4*i,fc_get_u32(actor+PC_PLATFORM_THIRD+4*i));
        return;
    }
    if (fc_get_u8(actor+PC_ACTOR_CHANNEL)) fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
    if (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_PLATFORM_PLAYING) {
        fc_stop_actor_sound((int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE));
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)&~(uint32_t)FC_PLATFORM_PLAYING;
        uint8_t stop=fc_get_u8(actor+PC_PLATFORM_STOP);
        fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
        if (stop) fc_sound_point(stop,fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Z));
    }
}

static void move_platform(uint32_t actor,uint32_t elapsed) {
    if (fc_get_u8(actor+PC_ACTOR_INBOX))
        fc_consume_byte_command(actor,FC_PLATFORM_DIRECTION_COMMAND,PC_PLATFORM_DIRECTION);
    uint8_t direction=fc_get_u8(actor+PC_PLATFORM_DIRECTION);
    uint32_t velocity=fc_platform_velocity(fc_get_u32(actor+PC_PLATFORM_SPEED),direction);
    uint8_t mode=fc_get_u8(actor+PC_PLATFORM_MODE);
    int moving;
    switch (fc_platform_motion(mode)) {
    case FC_PLATFORM_ROTATE: moving=turn(actor,direction,velocity*elapsed); break;
    case FC_PLATFORM_SLIDE: moving=slide(actor,mode,direction,velocity*elapsed); break;
    case FC_PLATFORM_RISE: moving=rise(actor,direction,velocity,elapsed); break;
    default:
        /* An unknown mode skips all six motion paths. Its sound gate
           retains the low byte of the original actor key. */
        moving=(uint8_t)actor!=0;
        break;
    }
    platform_sound(actor,moving);
}

uint32_t fc_moving_platform_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_PLATFORM_BYTES;
    case FC_ACTOR_INIT_METHOD: initialize_platform(message); return 0;
    case FC_ACTOR_TICK_METHOD: move_platform(actor,message.argument); return 0;
    case FC_ACTOR_RELEASE_METHOD:
        if (fc_get_u8(actor+PC_PLATFORM_FLAGS)&FC_PLATFORM_FLOOR) fc_unregister_support(actor);
        break;
    }
    return fc_common_actor_method(message);
}

enum {
    LIFT_STOPS=160, LIFT_DWELLS=172, LIFT_UP=184, LIFT_DOWN=188,
    LIFT_COUNTDOWN=192, LIFT_WAIT=196, LIFT_FLAGS=198, LIFT_MATERIAL=199,
    LIFT_COUNT=200, LIFT_CURRENT=201, LIFT_TARGET=202, LIFT_DIRECTION=203,
    LIFT_LOOP=204, LIFT_STOP=205, LIFT_RISING=1, LIFT_DESCENDING=2
};

static void initialize_lift(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor,def=fc_actor_definition(message);
    fc_set_u8(actor+LIFT_COUNT,fc_get_u8(def+36));
    /* Heights, dwell times and travel speeds use different units. Even
       an unused stop is initialized from its signed halfword. */
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+LIFT_STOPS+4*i,fc_hinge_world(fc_get_u16(def+38+2*i)));
    for (unsigned i=0;i<3;i++) {
        int16_t dwell=fc_get_u16(def+44+2*i);
        fc_set_u32(actor+LIFT_DWELLS+4*i,dwell*256/218);
    }
    fc_set_u32(actor+LIFT_UP,(int16_t)fc_get_u16(def+50)*16/300);
    int16_t down=fc_get_u16(def+52);
    fc_set_u8(actor+LIFT_DIRECTION,LIFT_RISING);
    fc_set_u32(actor+LIFT_DOWN,down*16/300);
    fc_set_u8(actor+LIFT_FLAGS,fc_get_u8(def+56));
    fc_set_u8(actor+LIFT_MATERIAL,fc_get_u8(def+57));
    fc_set_u8(actor+LIFT_STOP,fc_get_u8(def+58));
    uint8_t first=fc_get_u8(def+37);
    fc_set_u8(actor+LIFT_CURRENT,first-1);
    fc_set_u8(actor+LIFT_TARGET,first);
    uint8_t loop=fc_get_u8(actor+PC_ACTOR_CHANNEL);
    int8_t next=fc_get_u8(actor+LIFT_TARGET);
    fc_set_u8(actor+LIFT_LOOP,loop);
    int8_t count=fc_get_u8(actor+LIFT_COUNT);
    fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
    if (next>=count) {
        uint8_t stop=fc_get_u8(actor+LIFT_CURRENT);
        fc_set_u8(actor+LIFT_DIRECTION,LIFT_DESCENDING);
        fc_set_u8(actor+LIFT_TARGET,stop-1);
    }
    int8_t index=fc_get_u8(actor+LIFT_CURRENT);
    uint32_t wait=fc_get_u8(actor+LIFT_FLAGS)&5?1:fc_get_u32(actor+LIFT_DWELLS+4*index);
    fc_set_u32(actor+LIFT_COUNTDOWN,wait);
    fc_set_u16(actor+LIFT_WAIT,0);
    fc_register_support(actor,fc_get_u8(def+57));
    int16_t heading=fc_get_u16(def+54);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,heading,0,0,pc_quarter_wave());
    uint32_t floor=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
    for (int i=0;i<(int8_t)fc_get_u8(actor+LIFT_COUNT);i++) {
        uint32_t stop=actor+LIFT_STOPS+4*i;
        fc_set_u32(stop,fc_get_u32(stop)+floor);
    }
    index=fc_get_u8(actor+LIFT_CURRENT);
    uint32_t height=fc_get_u32(actor+LIFT_STOPS+4*index);
    int16_t frame=fc_get_u16(actor+PC_ACTOR_FRAME);
    fc_set_u32(actor+PC_ACTOR_Y,height);
    update_center(actor,frame);
}

static void lift_command(uint32_t actor,uint32_t value) {
    if (value>10) {
        /* Direct placement updates the model center immediately. */
        int16_t frame=fc_get_u16(actor+PC_ACTOR_FRAME);
        uint32_t target=value-11;
        fc_set_u32(actor+LIFT_COUNTDOWN,UINT32_MAX);
        fc_set_u8(actor+LIFT_TARGET,target);
        fc_set_u32(actor+PC_ACTOR_Y,fc_get_u32(actor+LIFT_STOPS+4*target));
        update_center(actor,frame);
        return;
    }
    if (value) {
        uint32_t target=value-1;
        if ((int32_t)fc_get_u32(actor+LIFT_COUNTDOWN)<=0) return;
        uint32_t current=(int8_t)fc_get_u8(actor+LIFT_CURRENT);
        if (current==target) return;
        fc_set_u8(actor+LIFT_TARGET,target);
        fc_set_u8(actor+LIFT_DIRECTION,fc_lift_direction(current,target));
    }
    fc_set_u32(actor+LIFT_COUNTDOWN,UINT32_MAX);
}

static void lift_commands(uint32_t actor) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t command=fc_get_u8(slot+PC_MESSAGE_COMMAND);
        if (!command) break;
        uint8_t value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        if (command==82) lift_command(actor,value);
        else if (command==83) {
            uint8_t flags=fc_get_u8(actor+LIFT_FLAGS);
            fc_set_u8(actor+LIFT_FLAGS,value?flags&~2u:flags|2u);
        } else {
            ++i;
            continue;
        }
        fc_remove_message(actor,i);
    }
}

static int passenger(uint32_t actor) {
    for (unsigned i=0;i<2;i++) {
        uint32_t player=fc_get_u32(pc_order_player(i));
        if (!player || fc_get_u32(player+PC_ACTOR_SUPPORT)!=actor) continue;
        uint32_t state=fc_get_u32(player+PC_ACTOR_PLAYER);
        if (fc_player_pressed(state,PC_PLAYER_USE_LATCH)) return 1;
    }
    return 0;
}

static int lift_ready(uint32_t actor,uint8_t flags,uint32_t elapsed) {
    if (flags&2) return 0;
    int16_t wait=fc_get_u16(actor+LIFT_WAIT);
    if (wait>0) {
        fc_set_u16(actor+LIFT_WAIT,wait-1);
        return 0;
    }
    int aboard=passenger(actor);
    uint32_t countdown=fc_get_u32(actor+LIFT_COUNTDOWN);
    if ((int32_t)countdown<0) return 1;
    if (flags&5) {
        if (!aboard || (flags&4)) return 0;
    } else if (countdown) {
        countdown-=elapsed;
        fc_set_u32(actor+LIFT_COUNTDOWN,countdown);
        if ((int32_t)countdown>0) return 0;
    } else if (!aboard) return 0;
    fc_set_u32(actor+LIFT_COUNTDOWN,UINT32_MAX);
    return 1;
}

static void arrive(uint32_t actor,int32_t stop,uint8_t flags,uint8_t sound) {
    fc_set_u32(actor+PC_ACTOR_Y,fc_get_u32(actor+LIFT_STOPS+4*stop));
    uint32_t wait=flags&5?1:fc_get_u32(actor+LIFT_DWELLS+4*stop);
    fc_set_u32(actor+LIFT_COUNTDOWN,wait);
    fc_set_u8(actor+LIFT_CURRENT,stop);
    if (sound) {
        uint32_t state=fc_get_u32(actor+PC_ACTOR_FLAGS);
        fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
        if (state&FC_PLATFORM_PLAYING) {
            fc_stop_actor_sound((int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE));
            fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)&~(uint32_t)FC_PLATFORM_PLAYING);
        }
    }
    uint8_t end=fc_get_u8(actor+LIFT_STOP);
    if (end) fc_sound_point(end,fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Z));
}

static void move_lift(uint32_t actor,uint32_t elapsed) {
    if (fc_get_u8(actor+PC_ACTOR_INBOX)) lift_commands(actor);
    uint8_t flags=fc_get_u8(actor+LIFT_FLAGS);
    if (!lift_ready(actor,flags,elapsed)) return;
    uint8_t sound=fc_get_u8(actor+LIFT_LOOP);
    int rising=fc_get_u8(actor+LIFT_DIRECTION)==LIFT_RISING;
    int32_t target=(int8_t)fc_get_u8(actor+LIFT_TARGET);
    fc_set_u8(actor+PC_ACTOR_CHANNEL,sound);
    uint32_t rate=fc_get_u32(actor+(rising?LIFT_UP:LIFT_DOWN));
    uint32_t height=fc_lift_height(fc_get_u32(actor+PC_ACTOR_Y),rate,elapsed,rising);
    fc_set_u32(actor+PC_ACTOR_Y,height);
    if (fc_lift_reached(height,fc_get_u32(actor+LIFT_STOPS+4*target),rising)) {
        int8_t next=target+(rising?1:-1);
        int reverse=rising?next>=(int8_t)fc_get_u8(actor+LIFT_COUNT):next<0;
        fc_set_u8(actor+LIFT_TARGET,next);
        if (reverse) {
            fc_set_u8(actor+LIFT_DIRECTION,rising?LIFT_DESCENDING:LIFT_RISING);
            fc_set_u8(actor+LIFT_TARGET,target+(rising?-1:1));
        }
    }
    if (target!=(int8_t)fc_get_u8(actor+LIFT_TARGET)) arrive(actor,target,flags,sound);
    update_center(actor,fc_get_u16(actor+PC_ACTOR_FRAME));
}

uint32_t fc_moving_support_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 208;
    case FC_ACTOR_INIT_METHOD: initialize_lift(message); return 0;
    case FC_ACTOR_RELEASE_METHOD:
        fc_unregister_support(actor);
        fc_common_actor_method(message);
        return 0;
    case FC_HIT_CONTACT: {
        int16_t wait=fc_get_u16(actor+LIFT_WAIT);
        if (wait<20) fc_set_u16(actor+LIFT_WAIT,wait+1);
        fc_common_actor_method(message);
        return 0;
    }
    case FC_ACTOR_TICK_METHOD: move_lift(actor,message.argument); return 0;
    default: return fc_common_actor_method(message);
    }
}

static void initialize_fixed(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor,def=fc_actor_definition(message);
    int16_t pitch=fc_get_u16(def+38),yaw=fc_get_u16(def+36);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,pitch,0,pc_quarter_wave());
    uint32_t floor=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
    fc_set_u32(actor+PC_ACTOR_Y,floor+fc_hinge_world(fc_get_u16(def+40)));
    uint8_t material=fc_get_u8(def+42);
    fc_set_u8(actor+160,material);
    fc_register_support(actor,material);
    update_center(actor,fc_get_u16(actor+PC_ACTOR_FRAME));
}

uint32_t fc_fixed_support_method(FcActorMessage message) {
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 164;
    case FC_ACTOR_INIT_METHOD: initialize_fixed(message); return 0;
    case FC_ACTOR_RELEASE_METHOD:
        fc_unregister_support(message.actor);
        fc_common_actor_method(message);
        return 0;
    case FC_ACTOR_TICK_METHOD: return 0;
    case FC_HIT_CONTACT:
        fc_common_actor_method(message);
        return 0;
    default: return fc_common_actor_method(message);
    }
}
