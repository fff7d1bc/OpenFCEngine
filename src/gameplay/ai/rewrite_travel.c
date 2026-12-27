/* Vehicle movement, contacts, and capture on a simulation tick. */
#include "rendering/models/animation.h"
#include "gameplay/player/player_state.h"
#include "gameplay/physics/vehicle_pose.h"
#include "gameplay/physics/floor.h"
#include "rewrite_travel.h"
#include "rewrite_navigation.h"
#include "gameplay/actors/rewrite_patrol_layout.h"
#include "gameplay/actors/rewrite_animated_layout.h"
#include "gameplay/actors/native_actorsvc.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_linkstate.h"
#include "math/native_rng.h"
#include "native_travel.h"
#include "native_capture_policy.h"
#include "rewrite_capture_layout.h"
#include "rewrite_aircraft_layout.h"
#include "native_route_policy.h"
#include "math/native_vector.h"
#include "platform/records.h"
#include "math/rewrite_vector.h"
#include "math/rewrite_angles.h"
#include "math/native_geometry.h"

/* Distance and angle arithmetic wraps at 32 bits after sign extension. */
static uint32_t signed_half(uint32_t key) { return (int16_t)fc_get_u16(key); }

static void refresh_center(uint32_t actor) {
    uint32_t pose=signed_half(actor+PC_ANIMATED_MODEL_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    uint32_t point=pc_contact_boxes(boxes,pose);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(point),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

void fc_request_patrol_clip(uint32_t actor,uint32_t clip) {
    if (fc_get_u8(actor+PC_PATROL_REQUESTED_CLIP)==clip) return;
    uint32_t attack=fc_get_u8(actor+PC_PATROL_ATTACK_CLIP);
    fc_set_u8(actor+PC_PATROL_REQUESTED_CLIP,clip);
    fc_set_u8(actor+PC_PATROL_ACTION,clip==attack);
    /* Keep the requested clip in the record. Only the animation receives
       the random variation, and repeated requests consume no new draw. */
    if (clip==58) {
        clip=fc_travel_clip(fc_random_primary());
        if (fc_travel_clear(clip)) fc_set_u32(actor+PC_ACTOR_REMAINS,0);
    }
    fc_clip_select(actor+PC_PATROL_ANIMATION,clip,1,1);
}

void fc_turn_patrol(uint32_t actor,uint32_t heading,uint32_t elapsed) {
    FcTravelTurn turn=fc_travel_turn(signed_half(actor+PC_PATROL_YAW),heading,elapsed);
    if ((int32_t)turn.distance<=64) return;
    uint32_t yaw=turn.raw&4095;
    fc_set_u16(actor+PC_PATROL_YAW,yaw);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());
    refresh_center(actor);
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_VEHICLE_DIRECTION_X+i*4,fc_get_u32(actor+PC_ACTOR_FORWARD+i*4));
    if (fc_get_u8(actor+PC_PATROL_ACTION)) return;
    fc_request_patrol_clip(actor,fc_get_u8(actor+PC_PATROL_TURN_CLIP));
    fc_clip_step(actor,actor+PC_PATROL_ANIMATION,elapsed,0);
    uint32_t frame=signed_half(actor+PC_PATROL_FRAME);
    fc_frame_bounds(actor+PC_ACTOR_MODEL,frame);
}

/* Consumed commands shift the next pair into the same slot.
   Other commands stay in the queue for their own controllers. */
static void route_commands(uint32_t route,uint32_t actor) {
    for (unsigned i=0;i<4;) {
        uint32_t pair=actor+PC_ACTOR_INBOX+2*i;
        uint32_t code=fc_get_u8(pair);
        if (!code) break;
        uint32_t value=fc_get_u8(pair+1);
        switch (fc_route_command(code)) {
        case FC_ROUTE_MODE: {
            uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
            fc_set_u32(route+PC_ROUTE_FLAGS,fc_route_set_mode(flags,code-1));
            fc_set_u16(route+PC_ROUTE_SELECTOR,value);
            break;
        }
        case FC_ROUTE_HOLD: {
            uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
            if (!value) {
                fc_set_u32(route+PC_ROUTE_FLAGS,flags|FC_ROUTE_STOP);
                fc_set_u32(actor+PC_VEHICLE_SPEED,0);
            } else {
                fc_set_u16(route+PC_ROUTE_TARGET_SPEED,fc_get_u16(route+PC_ROUTE_SPEED));
                fc_set_u32(route+PC_ROUTE_FLAGS,flags&~(uint32_t)FC_ROUTE_STOP);
            }
            break;
        }
        case FC_ROUTE_GATE: {
            uint32_t graph=fc_get_u32(route+PC_ROUTE_GRAPH);
            uint32_t slot=pc_route_node(graph,value)+PC_NODE_LINKS;
            uint32_t flags=fc_get_u8(slot);
            fc_set_u8(slot,code==21?flags|FC_NODE_CLOSED:flags&~(uint32_t)FC_NODE_CLOSED);
            break;
        }
        case FC_ROUTE_SPEED:
            fc_set_u16(route+PC_ROUTE_SPEED,fc_route_rate(value)>>4);
            break;
        default: ++i; continue;
        }
        fc_remove_message(actor,i);
    }
}

static int32_t remaining(uint32_t route) {
    uint32_t length=signed_half(route+PC_ROUTE_LENGTH)<<8;
    return (int32_t)(length-fc_get_u32(route+PC_ROUTE_PROGRESS));
}

/* On a shared link the nearer actor receives the impulse. At a junction
   compare link direction. A forwarded collision uses the leading actor
   even when this reverses the pair and both callback arguments coincide. */
static uint32_t exchange_speed(uint32_t actor,uint32_t other) {
    uint32_t route=actor+PC_ANIMATED_ROUTE,peer=other+PC_ANIMATED_ROUTE;
    uint32_t current=fc_get_u16(route+PC_ROUTE_CURRENT);
    int swap=fc_get_u16(peer+PC_ROUTE_CURRENT)==current ?
        remaining(peer)<remaining(route) : fc_get_u16(peer+PC_ROUTE_PREVIOUS)==current;
    uint32_t front=swap?other:actor,back=swap?actor:other;
    uint32_t ahead=front+PC_ANIMATED_ROUTE,behind=back+PC_ANIMATED_ROUTE;
    uint32_t rear=fc_get_u16(behind+PC_ROUTE_CURRENT);
    if (rear!=fc_get_u16(ahead+PC_ROUTE_CURRENT) && rear!=fc_get_u16(ahead+PC_ROUTE_PREVIOUS))
        return front;
    uint32_t impulse=fc_get_u32(back+PC_VEHICLE_SPEED);
    uint32_t speed=fc_get_u32(front+PC_VEHICLE_SPEED)+fc_shift_signed(impulse,1);
    fc_set_u32(front+PC_VEHICLE_SPEED,speed);
    uint32_t limit=signed_half(ahead+PC_ROUTE_SPEED)<<1;
    if ((int32_t)speed>(int32_t)limit) fc_set_u32(front+PC_VEHICLE_SPEED,limit);
    fc_set_u16(ahead+PC_ROUTE_TIMER,(uint16_t)-300);
    /* A self-contact must halve the new speed, after applying the clamp. */
    fc_set_u32(back+PC_VEHICLE_SPEED,fc_shift_signed(fc_get_u32(back+PC_VEHICLE_SPEED),1));
    fc_set_u16(behind+PC_ROUTE_TIMER,300);
    return front;
}

void fc_vehicle_encounter(FcActorMessage message) {
    uint32_t actor=message.actor,other=message.argument;
    uint32_t flags=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS);
    if ((flags&0xc0000000u)==FC_ROUTE_FALLING) {
        fc_set_u16(actor+PC_ACTOR_HEALTH,65535);
        fc_set_u32(actor+PC_ANIMATED_ROUTE_FLAGS,flags|0xc0000000u);
    }
    if (!(flags&8) && fc_get_u32(other+PC_ACTOR_FLAGS)>>31) {
        if (!(flags&FC_ROUTE_STOP) && (int16_t)fc_get_u16(other+PC_ANIMATED_ROUTE+PC_ROUTE_TIMER)>=0)
            message.actor=exchange_speed(actor,other);
        if (!(flags&128)) return;
    }
    fc_common_actor_method(message);
}

/* On unrelated links leave a short retry timer without copying speed. */
static void follow_vehicle(uint32_t actor,uint32_t other) {
    uint32_t route=actor+PC_ANIMATED_ROUTE,peer=other+PC_ANIMATED_ROUTE;
    if (fc_get_u32(peer+PC_ROUTE_GRAPH)==fc_get_u32(route+PC_ROUTE_GRAPH)) {
        uint32_t next=fc_get_u16(peer+PC_ROUTE_CURRENT);
        uint32_t current=fc_get_u16(route+PC_ROUTE_CURRENT);
        if (next==current) {
            if (remaining(peer)>=remaining(route)) return;
        } else if (current!=fc_get_u16(peer+PC_ROUTE_PREVIOUS) && fc_get_u16(route+PC_ROUTE_NEXT)!=next) {
            fc_set_u16(route+PC_ROUTE_TIMER,1);
            return;
        }
    }
    uint32_t half=fc_shift_signed(fc_get_u32(other+PC_VEHICLE_SPEED),1);
    uint32_t limit=fc_get_u16(route+PC_ROUTE_SPEED);
    fc_set_u16(route+PC_ROUTE_TARGET_SPEED,half);
    if ((int16_t)half>(int16_t)limit) fc_set_u16(route+PC_ROUTE_TARGET_SPEED,limit);
    fc_set_u16(route+PC_ROUTE_TIMER,300);
    if ((int16_t)fc_get_u16(peer+PC_ROUTE_TIMER)>0) fc_set_u16(peer+PC_ROUTE_TIMER,1);
}

static void follow_block(uint32_t actor,int32_t alignment,int32_t length) {
    uint32_t route=actor+PC_ANIMATED_ROUTE;
    if (alignment>=0xf600 && length<0x4000) {
        if (fc_get_u8(actor+PC_ACTOR_CLASS)==26) {
            uint32_t limit=signed_half(route+PC_ROUTE_SPEED);
            fc_set_u16(route+PC_ROUTE_TIMER,300);
            fc_set_u16(route+PC_ROUTE_TARGET_SPEED,fc_shift_signed(limit,2));
        } else {
            fc_set_u16(route+PC_ROUTE_TARGET_SPEED,0);
            fc_set_u16(route+PC_ROUTE_TIMER,300);
        }
    } else {
        uint32_t speed=fc_shift_signed(fc_get_u32(actor+PC_VEHICLE_SPEED),1);
        speed+=fc_shift_signed(signed_half(route+PC_ROUTE_SPEED),2);
        fc_set_u16(route+PC_ROUTE_TIMER,300);
        fc_set_u16(route+PC_ROUTE_TARGET_SPEED,speed);
    }
}

enum { PC_VEHICLE_CONTACT=136, PC_VEHICLE_SEPARATION=144 };
void fc_follow_contact(uint32_t actor) {
    int16_t separation=(int16_t)fc_get_u16(actor+PC_VEHICLE_SEPARATION);
    uint32_t flags=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS);
    if (separation>=0x4000 || (flags&0x48) || (flags&0xc0000000u)==FC_ROUTE_FALLING) return;
    uint32_t other=fc_get_u32(actor+PC_VEHICLE_CONTACT);
    uint32_t offset[3];
    for (unsigned i=0;i<3;i++)
        offset[i]=fc_get_u32(other+PC_ACTOR_BOUND_CENTER+4*i)-fc_get_u32(actor+PC_ACTOR_BOUND_CENTER+4*i);
    uint32_t dy=fc_magnitude32(offset[1]);
    dy+=signed_half(actor+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    dy-=signed_half(other+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    if ((int32_t)dy>0x1400) return;
    FcVector delta={offset[0],offset[1],offset[2]};
    uint32_t dot=fc_dot(pc_vector_at(actor+PC_VEHICLE_DIRECTION_X),delta).sum;
    uint32_t length=fc_vector_length(offset);
    int32_t alignment=(int32_t)fc_follow_alignment(dot,length).projection;
    if (alignment<=0xf600 && (separation>=0x2000 || alignment<=0x8000)) return;
    if (fc_get_u32(other+PC_ACTOR_FLAGS)>>31) follow_vehicle(actor,other);
    else follow_block(actor,alignment,(int32_t)length);
}

/* The pad and the point use different comparisons at signed overflow.
   Both require horizontal and vertical clearance, except for a captain
   taking a point, where altitude is ignored. */
static int inside_capture(enum FcCaptureSite site,uint32_t point,uint32_t entrant,uint32_t radius) {
    uint32_t x=fc_get_u32(point+PC_CAPTURE_X)-fc_get_u32(entrant+PC_CAPTURE_X);
    uint32_t z=fc_get_u32(point+PC_CAPTURE_Z)-fc_get_u32(entrant+PC_CAPTURE_Z);
    uint32_t flat=fc_distance_value(fc_distance2(x,z));
    if (!fc_capture_limit(site,flat,radius).inside) return 0;
    if (site==FC_CAPTURE_POINT && fc_capture_admission(fc_get_u8(entrant+PC_ACTOR_CLASS))==FC_CAPTURE_FLAT)
        return 1;
    uint32_t y=fc_get_u32(point+PC_CAPTURE_Y)-fc_get_u32(entrant+PC_CAPTURE_Y);
    uint32_t distance=fc_distance_value(fc_distance2(y,flat));
    return fc_capture_limit(site,distance,radius).inside;
}

void fc_touch_grant(uint32_t pad,uint32_t entrant) {
    FcGrant grant=fc_grant_contact(fc_get_u8(pad+PC_GRANT_MODE));
    if (grant.action==FC_GRANT_IGNORE) return;
    uint32_t radius=grant.action==FC_GRANT_OPEN?fc_capture_radius(signed_half(pad+PC_GRANT_TRIGGER),0)
                                               :fc_get_u32(pad+PC_CAPTURE_RADIUS);
    radius+=fc_get_u32(entrant+PC_CAPTURE_RADIUS);
    if (!inside_capture(FC_CAPTURE_PAD,pad,entrant,radius)) return;
    if (grant.action==FC_GRANT_START_TIMER) {
        fc_set_u8(pad+PC_GRANT_MODE,grant.next);
        fc_set_u16(pad+PC_GRANT_TIMER,grant.timer);
        /* A proxy can store a null recipient here. A point would reject it. */
        if (fc_get_u8(entrant+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) entrant=fc_get_u32(entrant+PC_PROXY_OWNER);
        fc_set_u32(pad+PC_GRANT_ACTOR,entrant);
    } else {
        fc_clip_select(pad+PC_GRANT_CLIP,1,1,1);
        fc_set_u8(pad+PC_GRANT_MODE,grant.next);
    }
}

static uint32_t capture_actor(uint32_t entrant) {
    switch (fc_capture_admission(fc_get_u8(entrant+PC_ACTOR_CLASS))) {
    case FC_CAPTURE_DIRECT: case FC_CAPTURE_FLAT: return entrant;
    case FC_CAPTURE_CHECK_OWNER:
        entrant=fc_get_u32(entrant+PC_PROXY_OWNER);
        if (!entrant) return 0;
        break;
    case FC_CAPTURE_CHECK_PLAYER: break;
    default: return 0;
    }
    /* A player or proxy owner must match a live unblocked slot. */
    for (uint32_t slot=PC_PLAYER_ACTORS;slot<PC_CAPTAIN_ACTOR;slot+=4) {
        uint32_t actor=fc_get_u32(slot);
        if (!actor) continue;
        FcCaptureNumber id=fc_capture_number(fc_get_u16(entrant+PC_ACTOR_NUMBER));
        if (id.slot!=fc_get_u16(actor+PC_ACTOR_NUMBER)) continue;
        uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
        if (fc_player_pressed(player,PC_PLAYER_USE_LATCH)) return entrant;
    }
    return 0;
}

static void capture_colors(uint32_t point,uint32_t first,uint32_t team) {
    uint32_t pair=fc_get_u32(point+PC_CAPTURE_PAIR);
    FcCaptureOwner owner=fc_capture_owner(first,team);
    fc_set_u8(point+PC_ACTOR_TEAM,team);
    fc_set_u8(point+PC_CAPTURE_SIDE,owner.side);
    fc_set_u8(pair+PC_ACTOR_TEAM,team);
    fc_set_u8(point+PC_CAPTURE_SELECTOR_A,4);
    fc_set_u8(point+PC_CAPTURE_SELECTOR_B,4);
    uint32_t other=fc_get_u8(point+PC_CAPTURE_TEAMS+owner.opponent);
    fc_set_u16(point+PC_CAPTURE_OPPONENT_A,other);
    fc_set_u16(point+PC_CAPTURE_OPPONENT_B,other);
    fc_set_u8(point+PC_ACTOR_MARKER_STYLE,fc_get_u8(point+PC_CAPTURE_MARKER_STYLES+owner.index));
    /* The paired models change together. U and V wrap independently. */
    for (unsigned j=0;j<2;j++) {
        uint32_t step=fc_get_u8(point+PC_CAPTURE_UV_STEPS+j);
        uint32_t value=fc_get_u8(point+PC_ACTOR_U_SHIFT+j);
        pair=fc_get_u32(point+PC_CAPTURE_PAIR);
        uint32_t shift=fc_capture_uv_shift(owner,value,step);
        fc_set_u8(point+PC_ACTOR_U_SHIFT+j,shift);
        fc_set_u8(pair+PC_ACTOR_U_SHIFT+j,shift);
    }
    fc_set_u32(point+PC_ACTOR_FLAGS,fc_get_u32(point+PC_ACTOR_FLAGS)&~1u);
}

static void capture_cpu(uint32_t entrant,unsigned points) {
    uint32_t scores=fc_get_u32(PC_SESSION);
    uint32_t counter=pc_capture_counter(scores,PC_SESSION_POINTS,1);
    fc_set_u32(counter,fc_get_u32(counter)+points);
    scores=fc_get_u32(PC_SESSION);
    counter=pc_capture_counter(scores,PC_CAPTURE_TOTALS,1);
    fc_set_u32(counter,fc_get_u32(counter)+points);
    uint32_t stats=fc_get_u32(fc_get_u32(PC_CAPTAIN_ACTOR)+PC_ACTOR_CAPTAIN_STATE);
    fc_set_u16(stats+PC_CPU_CAPTURE_COUNT,fc_get_u16(stats+PC_CPU_CAPTURE_COUNT)+1);
    stats=fc_get_u32(fc_get_u32(PC_CAPTAIN_ACTOR)+PC_ACTOR_CAPTAIN_STATE);
    fc_set_u16(stats+PC_CAPTAIN_COUNTDOWN,0);
    uint32_t id=fc_capture_number(fc_get_u16(entrant+PC_ACTOR_NUMBER)).captain;
    if (id==fc_get_u16(fc_get_u32(PC_CAPTAIN_ACTOR)+PC_ACTOR_NUMBER)) {
        /* Sky Captain took the point in person. Script global 56 carries
           one pending event, subject to replacement before the next check. */
        fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_EVENT,FC_CAPTURE_PERSONAL_EVENT);
    }
}

typedef struct {
    uint32_t entrant;
    uint32_t selected;
} Capture;
static uint32_t capture_slot(enum FcCaptureRecipient recipient) {
    return recipient==FC_CAPTURE_CAPTAIN?PC_CAPTAIN_ACTOR:pc_order_player(recipient);
}
static int capture_team(void *context,enum FcCaptureRecipient recipient) {
    Capture *capture=context;
    uint32_t actor=fc_get_u32(capture_slot(recipient));
    capture->selected=actor;
    return actor?(int)fc_get_u8(actor+PC_ACTOR_TEAM):FC_CAPTURE_NO_TEAM;
}
static void capture_credit(void *context,enum FcCaptureRecipient recipient,unsigned points) {
    Capture *capture=context;
    if (recipient==FC_CAPTURE_CAPTAIN) {
        capture_cpu(capture->entrant,points);
        return;
    }
    /* Refetch both the slot and the session between awards. Either can
       alias a just-updated counter in shared session data. */
    uint32_t slot=capture_slot(recipient);
    uint32_t data=fc_get_u32(capture->selected+PC_ACTOR_PLAYER);
    uint32_t scores=fc_get_u32(PC_SESSION);
    uint32_t counter=pc_capture_counter(scores,PC_SESSION_POINTS,(uint32_t)(int8_t)fc_get_u8(data+PC_PLAYER_INDEX));
    fc_set_u32(counter,fc_get_u32(counter)+points);
    uint32_t actor=fc_get_u32(slot);
    scores=fc_get_u32(PC_SESSION);
    data=fc_get_u32(actor+PC_ACTOR_PLAYER);
    counter=pc_capture_counter(scores,PC_CAPTURE_TOTALS,(uint32_t)(int8_t)fc_get_u8(data+PC_PLAYER_INDEX));
    fc_set_u32(counter,fc_get_u32(counter)+points);
    data=fc_get_u32(fc_get_u32(slot)+PC_ACTOR_PLAYER);
    fc_set_u16(data+PC_PLAYER_CAPTURE_COUNT,fc_get_u16(data+PC_PLAYER_CAPTURE_COUNT)+1);
}

void fc_touch_capture_point(uint32_t point,uint32_t entrant) {
    if (fc_get_u8(point+PC_CAPTURE_SIDE)) return;
    uint32_t first=fc_get_u8(point+PC_CAPTURE_TEAMS);
    uint32_t team=fc_get_u8(entrant+PC_ACTOR_TEAM);
    if (team!=first && team!=fc_get_u8(point+PC_CAPTURE_TEAMS+1)) return;
    entrant=capture_actor(entrant);
    if (!entrant) return;
    uint32_t radius=fc_capture_radius(signed_half(point+PC_CAPTURE_TRIGGER),fc_get_u32(entrant+PC_CAPTURE_RADIUS));
    if (!inside_capture(FC_CAPTURE_POINT,point,entrant,radius)) return;
    team=fc_get_u8(entrant+PC_ACTOR_TEAM);
    capture_colors(point,first,team);
    Capture capture={.entrant=entrant};
    FcCaptureScoring scoring={&capture,capture_team,capture_credit};
    fc_capture_score(&scoring,fc_get_u32(PC_PLAYER_COUNT),team);
    uint32_t script=fc_get_u32(point+PC_CAPTURE_SCRIPT);
    if (script && fc_get_u8(script) && (fc_get_u32(point+PC_ACTOR_FLAGS)&FC_CAPTURE_SCRIPT_FLAG)) {
        uint32_t id=fc_capture_number(fc_get_u16(entrant+PC_ACTOR_NUMBER)).script;
        fc_run_expression(script,0,id,point);
    }
}

/* Timer expiry restores the authored rate only when elapsed overshoots.
   An exact zero leaves the old target in place. */
static void drive_timer(uint32_t route,uint32_t elapsed) {
    uint32_t timer=signed_half(route+PC_ROUTE_TIMER);
    if (!timer) return;
    uint32_t left=fc_magnitude32(timer)-elapsed;
    if (left>>31) {
        uint32_t speed=signed_half(route+PC_ROUTE_SPEED);
        if (fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_TURN_SPEED)
            speed=fc_fixed_product(signed_half(route+PC_ROUTE_SPEED_FACTOR)<<4,speed);
        fc_set_u16(route+PC_ROUTE_TARGET_SPEED,speed);
        left=0;
    }
    fc_set_u16(route+PC_ROUTE_TIMER,timer>>31?0u-left:left);
}

/* This tick uses the preceding target. A running timer permits braking
   while it prevents acceleration. */
static uint32_t drive_speed(uint32_t route,uint32_t actor,uint32_t elapsed) {
    FcDriveSpeed speed;
    speed.target=(int16_t)fc_get_u16(route+PC_ROUTE_TARGET_SPEED);
    speed.actual=(int32_t)fc_get_u32(actor+PC_VEHICLE_SPEED);
    uint32_t velocity=(uint32_t)speed.actual;
    if (speed.actual>speed.target ||
        (speed.actual<speed.target && !fc_get_u16(route+PC_ROUTE_TIMER))) {
        unsigned rate=speed.actual>speed.target?PC_ROUTE_DECEL:PC_ROUTE_ACCEL;
        FcDriveStep change=fc_drive_step(signed_half(route+rate),elapsed);
        velocity=fc_drive_adjust(speed,change.step);
    }
    fc_set_u32(actor+PC_VEHICLE_SPEED,velocity);
    return velocity*elapsed;
}

static void drive_enter_turn(uint32_t route,uint32_t flags) {
    int16_t next=(int16_t)fc_get_u16(route+PC_ROUTE_NEXT_YAW);
    int16_t start=(int16_t)fc_get_u16(route+PC_ROUTE_START_YAW);
    FcRouteYaw yaw=fc_route_yaw(start,next);
    if (!yaw.gap) return;
    if (flags&FC_ROUTE_QUARTER_SPEED) {
        uint32_t base=signed_half(route+PC_ROUTE_SPEED);
        fc_set_u16(route+PC_ROUTE_TARGET_SPEED,fc_shift_signed(base,2));
    } else {
        int32_t reduction=4096-(int32_t)signed_half(route+PC_ROUTE_SPEED_FACTOR);
        if (reduction>0) {
            uint32_t scale=fc_drive_corner_factor(fc_drive_limit(yaw.gap),(uint32_t)reduction);
            uint32_t base=signed_half(route+PC_ROUTE_SPEED);
            fc_set_u16(route+PC_ROUTE_TARGET_SPEED,fc_fixed_product(scale,base));
        }
        flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    }
    fc_set_u32(route+PC_ROUTE_FLAGS,flags|FC_ROUTE_TURN_SPEED);
}

/* Only after moving, select the target for the following tick. An unheld
   target below one eighth of base speed returns to base immediately. */
static void drive_corner_rate(uint32_t route) {
    uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    switch (fc_route_corner_action(flags)) {
    case FC_CORNER_ENTER: drive_enter_turn(route,flags); break;
    case FC_CORNER_LEAVE:
        fc_set_u32(route+PC_ROUTE_FLAGS,flags&~(uint32_t)FC_ROUTE_TURN_SPEED);
        fc_set_u16(route+PC_ROUTE_TARGET_SPEED,fc_get_u16(route+PC_ROUTE_SPEED));
        break;
    case FC_CORNER_KEEP: break;
    }
    uint32_t base=signed_half(route+PC_ROUTE_SPEED);
    int16_t target=(int16_t)fc_get_u16(route+PC_ROUTE_TARGET_SPEED);
    if (target<(int16_t)fc_shift_signed(base,3) && !fc_get_u16(route+PC_ROUTE_TIMER))
        fc_set_u16(route+PC_ROUTE_TARGET_SPEED,base);
}

static void drive_end(uint32_t route,uint32_t actor) {
    if ((int16_t)fc_get_u16(route+PC_ROUTE_NEXT)==FC_ROUTE_NO_SUCCESSOR &&
        (fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_RETIRE_AT_END)) {
        fc_retire_actor(actor);
    } else {
        fc_set_u32(route+PC_ROUTE_FLAGS,fc_get_u32(route+PC_ROUTE_FLAGS)|FC_ROUTE_STOP);
        fc_set_u32(actor+PC_VEHICLE_SPEED,0);
        fc_set_u32(route+PC_ROUTE_PROGRESS,signed_half(route+PC_ROUTE_LENGTH)<<8);
    }
}

static void drive_pitch(uint32_t route) {
    uint32_t pitch=signed_half(route+PC_ROUTE_PITCH),ignored;
    fc_sincos(pitch,pc_quarter_wave(),&ignored,fc_game_pointer(route+PC_ROUTE_DIRECTION_Y));
}
static void drive_yaw(uint32_t route) {
    uint32_t yaw=signed_half(route+PC_ROUTE_YAW);
    fc_sincos(yaw,pc_quarter_wave(),fc_game_pointer(route+PC_ROUTE_DIRECTION_X),fc_game_pointer(route+PC_ROUTE_DIRECTION_Z));
}
static void set_pitch(uint32_t route) {
    uint32_t pitch=fc_get_u16(route+PC_ROUTE_NEXT_PITCH);
    fc_set_u16(route+PC_ROUTE_START_PITCH,pitch);
    fc_set_u16(route+PC_ROUTE_PITCH,pitch);
}
static void set_yaw(uint32_t route) {
    uint32_t yaw=fc_get_u16(route+PC_ROUTE_NEXT_YAW);
    fc_set_u16(route+PC_ROUTE_START_YAW,yaw);
    fc_set_u16(route+PC_ROUTE_YAW,yaw);
}

/* Wrecks can inherit a patrol's fractional step. A carrier clears
   that history on drive entry. An ordinary vehicle only clears it
   when it plans a new segment or works out a change of heading. */
static void drive_maneuver(uint32_t actor) {
    if (fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_ANIMATED) fc_wreckage_motion(0);
}

/* An unplanned crossing needs an immediate facing. A preplanned bend
   continues the turn across the junction. */
static int drive_refresh(uint32_t route,uint32_t actor,uint32_t *changes) {
    if ((int16_t)fc_get_u16(route+PC_ROUTE_NEXT)<0) {
        drive_maneuver(actor);
        fc_plan_route_segment(route,actor,0);
        if ((int16_t)fc_get_u16(route+PC_ROUTE_NEXT)<0) return 0;
        *changes|=FC_ROUTE_FACED;
        return 1;
    }
    uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    if (flags&FC_ROUTE_SNAP) {
        if (fc_get_u16(route+PC_ROUTE_NEXT_PITCH)!=fc_get_u16(route+PC_ROUTE_PITCH) &&
            !(flags&FC_ROUTE_LOCK_PITCH)) {
            set_pitch(route);
            drive_pitch(route);
            *changes|=FC_ROUTE_FACED;
        }
        if (fc_get_u16(route+PC_ROUTE_NEXT_YAW)!=fc_get_u16(route+PC_ROUTE_YAW) &&
            !(fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_LOCK_YAW)) {
            set_yaw(route);
            drive_yaw(route);
            *changes|=FC_ROUTE_FACED;
        }
        if (*changes&FC_ROUTE_FACED) drive_maneuver(actor);
    }
    flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    if ((flags&FC_ROUTE_TURN)==FC_ROUTE_APPROACH)
        fc_set_u32(route+PC_ROUTE_FLAGS,(flags&~(uint32_t)FC_ROUTE_APPROACH)|FC_ROUTE_DEPART);
    return 1;
}

static void drive_reverse(uint32_t route,uint32_t actor) {
    uint32_t yaw=(fc_get_u16(route+PC_ROUTE_NEXT_YAW)-2048)&4095;
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());
    refresh_center(actor);
    fc_vehicle_pose(actor);
    if (!(fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_LOCK_YAW)) {
        uint32_t x=fc_get_u32(actor+PC_VEHICLE_DIRECTION_X);
        uint32_t z=fc_get_u32(actor+PC_VEHICLE_DIRECTION_Z);
        uint32_t angle=(fc_heading(z,x,pc_bearing_knots())>>12)&4095;
        fc_set_u16(route+PC_ROUTE_NEXT_YAW,angle);
        set_yaw(route);
    }
}

/* Leave and enter separately even when both refer to the same node. */
static void drive_occupancy(uint32_t route,uint32_t index,int entering) {
    if (index>>31) return;
    uint32_t graph=fc_get_u32(route+PC_ROUTE_GRAPH);
    if ((int32_t)index>=(int32_t)signed_half(graph+PC_ROUTE_COUNT)) return;
    uint32_t slot=pc_route_node(graph,index)+PC_NODE_TAIL;
    FcRouteTraffic traffic=fc_route_traffic(fc_get_u8(slot),entering);
    if (traffic.write) fc_set_u8(slot,fc_route_update_traffic(fc_get_u8(slot),traffic));
}

/* Return the unused distance after moving the route's origin. The model
   callback can change the pending link before traffic and history roll. */
static uint32_t drive_advance(uint32_t route,uint32_t actor,uint32_t *changes) {
    for (unsigned i=0;i<6;i+=2) {
        uint32_t delta=fc_get_u16(route+PC_ROUTE_DX+i);
        fc_set_u16(route+PC_ROUTE_X+i,fc_get_u16(route+PC_ROUTE_X+i)+delta);
    }
    for (unsigned i=0;i<12;i+=4) fc_set_u32(actor+PC_VEHICLE_DIRECTION_X+i,fc_get_u32(route+PC_ROUTE_NEXT_X+i));
    for (unsigned i=0;i<6;i+=2) fc_set_u16(route+PC_ROUTE_DX+i,fc_get_u16(route+PC_ROUTE_NEXT_DX+i));
    if (fc_get_u16(route+PC_ROUTE_PREVIOUS)==fc_get_u16(route+PC_ROUTE_NEXT) &&
        (fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_REVERSE)) {
        drive_reverse(route,actor);
        *changes|=FC_ROUTE_MOVED|FC_ROUTE_FACED;
    }
    drive_occupancy(route,signed_half(route+PC_ROUTE_CURRENT),0);
    drive_occupancy(route,signed_half(route+PC_ROUTE_NEXT),1);
    uint32_t current=fc_get_u16(route+PC_ROUTE_CURRENT);
    uint32_t prior=fc_get_u16(route+PC_ROUTE_PREVIOUS);
    fc_set_u16(route+PC_ROUTE_PREVIOUS,current);
    uint32_t next=fc_get_u16(route+PC_ROUTE_NEXT);
    uint32_t length=signed_half(route+PC_ROUTE_LENGTH)<<8;
    fc_set_u16(route+PC_ROUTE_OLDER,prior);
    uint32_t carry=fc_get_u32(route+PC_ROUTE_PROGRESS)-length;
    fc_set_u16(route+PC_ROUTE_CURRENT,next);
    fc_set_u16(route+PC_ROUTE_NEXT,FC_ROUTE_PENDING);
    fc_set_u16(route+PC_ROUTE_LENGTH,fc_get_u16(route+PC_ROUTE_NEXT_LENGTH));
    fc_set_u32(route+PC_ROUTE_PROGRESS,0);
    if ((int32_t)carry<=0 || (fc_get_u8(route+PC_ROUTE_FLAGS)&FC_ROUTE_STOP)) return 0;
    fc_set_u32(route+PC_ROUTE_PROGRESS,carry);
    return carry;
}

static void drive_position(uint32_t route,uint32_t actor) {
    uint32_t length=signed_half(route+PC_ROUTE_LENGTH);
    uint32_t fraction=fc_drive_fraction(length,fc_get_u32(route+PC_ROUTE_PROGRESS));
    if (fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_RIG) fc_wreckage_motion(fraction);
    for (unsigned axis=0;axis<3;++axis) {
        uint32_t delta=signed_half(route+PC_ROUTE_DX+2*axis);
        uint32_t position=fc_fixed_product(fraction,delta)+(signed_half(route+PC_ROUTE_X+2*axis)<<8);
        if (axis==1 && !(fc_get_u8(route+PC_ROUTE_FLAGS)&FC_ROUTE_ASCEND))
            position+=signed_half(route+PC_ROUTE_HEIGHT)<<4;
        fc_set_u32(actor+PC_ACTOR_X+4*axis,position);
    }
}

static uint32_t drive_after_node(uint32_t route,uint32_t actor,uint32_t flags) {
    uint32_t progress=fc_get_u32(route+PC_ROUTE_PROGRESS);
    uint32_t extent=signed_half(route+PC_ROUTE_TURN_EXTENT);
    uint32_t changes=0;
    if ((int32_t)fc_shift_signed(progress,8)>=(int32_t)extent) {
        if (!(flags&FC_ROUTE_SNAP)) {
            if (!(flags&FC_ROUTE_LOCK_YAW)) set_yaw(route);
            if (!(flags&FC_ROUTE_LOCK_PITCH)) set_pitch(route);
        }
        fc_set_u32(route+PC_ROUTE_FLAGS,flags&~(uint32_t)FC_ROUTE_TURN);
        if (flags&FC_ROUTE_ENABLE_BANK) {
            fc_set_u16(route+PC_ROUTE_BANK_AMOUNT,0);
            fc_set_u16(route+PC_ROUTE_BANK,0);
        }
    } else {
        changes=FC_ROUTE_MOVED|FC_ROUTE_FACED;
        if (!(flags&FC_ROUTE_SNAP)) fc_sample_route_corner(route,progress,actor);
    }
    flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    if (!(flags&FC_ROUTE_SNAP)) {
        if (changes || !(flags&FC_ROUTE_LOCK_PITCH) || !(flags&FC_ROUTE_LOCK_YAW))
            drive_maneuver(actor);
        if (!(flags&FC_ROUTE_LOCK_PITCH)) drive_pitch(route);
        if (!(fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_LOCK_YAW)) drive_yaw(route);
    }
    return changes;
}

static uint32_t drive_before_node(uint32_t route,uint32_t actor,uint32_t flags) {
    uint32_t gap=(uint32_t)remaining(route);
    if ((flags&FC_ROUTE_TURN)==FC_ROUTE_APPROACH &&
        (int32_t)fc_shift_signed(gap,8)<(int32_t)signed_half(route+PC_ROUTE_TURN_EXTENT)) {
        if (flags&FC_ROUTE_SNAP) return 0;
        drive_maneuver(actor);
        fc_sample_route_corner(route,0u-gap,actor);
        /* Approaching a node, yaw lock gates both components. */
        if (!(fc_get_u32(route+PC_ROUTE_FLAGS)&FC_ROUTE_LOCK_YAW)) {
            drive_pitch(route);
            drive_yaw(route);
        }
        return FC_ROUTE_MOVED|FC_ROUTE_FACED;
    }
    if ((int16_t)fc_get_u16(route+PC_ROUTE_NEXT)<0) {
        drive_maneuver(actor);
        fc_plan_route_segment(route,actor,1);
    }
    return 0;
}

static uint32_t drive_route(uint32_t route,uint32_t elapsed,uint32_t actor) {
    if (fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_CARRIER) fc_wreckage_motion(0);
    drive_timer(route,elapsed);
    uint32_t distance=drive_speed(route,actor,elapsed);
    if ((int32_t)distance<=0) return 0;
    uint32_t progress=fc_get_u32(route+PC_ROUTE_PROGRESS)+distance;
    uint32_t changes=0;
    fc_set_u32(route+PC_ROUTE_PROGRESS,progress);
    /* One tick can cross several links. An exact boundary carries no
       distance and skips interpolation and the next approach decision. */
    while (fc_route_progress(progress,(int16_t)fc_get_u16(route+PC_ROUTE_LENGTH)).crossed) {
        if (!drive_refresh(route,actor,&changes)) {
            drive_end(route,actor);
            return 0;
        }
        progress=drive_advance(route,actor,&changes);
        if (!progress) {
            drive_corner_rate(route);
            return changes;
        }
    }
    drive_position(route,actor);
    changes|=FC_ROUTE_MOVED;
    uint32_t flags=fc_get_u32(route+PC_ROUTE_FLAGS);
    if ((flags&FC_ROUTE_TURN)==FC_ROUTE_DEPART) changes|=drive_after_node(route,actor,flags);
    else changes|=drive_before_node(route,actor,flags);
    drive_corner_rate(route);
    return changes;
}

uint32_t fc_update_route(uint32_t route,uint32_t elapsed,uint32_t actor) {
    if (fc_get_u8(actor+PC_ACTOR_INBOX)) route_commands(route,actor);
    if (fc_route_motion(fc_get_u8(route+PC_ROUTE_FLAGS))==FC_ROUTE_DRIVE)
        return drive_route(route,elapsed,actor);
    if ((int16_t)fc_get_u16(route+PC_ROUTE_HEIGHT)>0)
        return (uint32_t)fc_update_route_altitude(route,elapsed,actor);
    return 0;
}

static void travel_fall(uint32_t actor,uint32_t elapsed,uint32_t changes) {
    uint32_t tilt=fc_get_u32(actor+PC_FALL_PITCH);
    uint32_t cadence=actor+PC_ANIMATED_CADENCE;
    fc_set_u8(cadence+PC_CADENCE_FLAGS_HIGH,fc_get_u8(cadence+PC_CADENCE_FLAGS_HIGH)|1);
    tilt=(tilt+elapsed*2)&4095;
    fc_set_u32(actor+PC_FALL_PITCH,fc_drive_pitch(tilt));
    uint32_t rate=fc_get_u16(actor+PC_FALL_RATE);
    uint32_t speed=fc_get_u32(actor+PC_FALL_SPEED);
    uint32_t roll=(rate*elapsed+fc_get_u16(actor+PC_FALL_ROLL))&4095;
    fc_set_u32(actor+PC_FALL_SPEED,speed+fc_shift_signed(elapsed,1));
    fc_set_u16(actor+PC_FALL_ROLL,roll);
    uint32_t surface=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,NULL);
    uint32_t distance=elapsed*fc_get_u32(actor+PC_FALL_SPEED);
    uint32_t floor=surface+fc_shift_signed(fc_get_u32(actor+PC_CAPTURE_RADIUS),1);
    uint32_t y=fc_get_u32(actor+PC_ACTOR_Y);
    if ((int32_t)(y-distance)<(int32_t)floor) {
        distance=y-floor;
        fc_set_u16(actor+PC_ACTOR_HEALTH,65535);
        fc_set_u32(actor+PC_ANIMATED_ROUTE_FLAGS,fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS)|0xc0000000u);
    }
    if (!changes) fc_set_u32(actor+PC_ACTOR_Y,y-distance);
    uint32_t offset=actor+PC_ANIMATED_ROUTE+PC_ROUTE_HEIGHT;
    fc_set_u16(offset,fc_get_u16(offset)-fc_shift_signed(distance,4));
}

uint32_t fc_move_vehicle(uint32_t actor,uint32_t elapsed) {
    uint32_t changes=fc_update_route(actor+PC_ANIMATED_ROUTE,elapsed,actor);
    uint32_t flags=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS);
    if ((flags&0xc0000000u)==FC_ROUTE_FALLING) {
        travel_fall(actor,elapsed,changes);
        changes=FC_ROUTE_FACED;
    }
    if (!changes) return 0;
    if ((changes&FC_ROUTE_FACED) || (flags&FC_ROUTE_REFRESH_POSE))
        fc_vehicle_pose(actor);
    refresh_center(actor);
    return changes;
}
