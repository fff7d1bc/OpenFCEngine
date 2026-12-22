#include "native_locomotion.h"
#include "input/native_action.h"
#include "math/native_integer.h"

#include "math/native_vector.h"

uint32_t fc_map_inset(uint32_t limit,int upper) {
    return upper?limit-2048:limit+2048;
}

int fc_outside_cell(uint32_t value,uint32_t edge,int upper) {
    int32_t a=(int32_t)value,b=(int32_t)edge;
    return upper?a>b:a<b;
}

FcCrossProducts fc_cross_products(uint32_t ay,uint32_t bz,uint32_t az,uint32_t by) {
    return (FcCrossProducts){fc_fixed_product(ay,bz),fc_fixed_product(az,by)};
}

uint32_t fc_contact_separation(uint32_t dx,uint32_t dz,uint32_t radius,uint32_t other) {
    FcApproximation d=fc_distance2(dx,dz);
    return d.major+d.correction-radius-other;
}

uint32_t fc_contact_height(uint32_t dy,uint32_t height) {
    return fc_magnitude32(dy)-height;
}

/* Forward wins over reverse, and right wins over left. Hover gives
   jump priority over travel. Walking considers it only after travel. */
static uint32_t movement_request(uint32_t actions,int hovering) {
    uint32_t mode=0;
    int slow=(actions&FC_PLAYER_USE)!=0;
    int jump=(actions&FC_PLAYER_JUMP)!=0;
    if (hovering && jump) mode=19;
    else if (actions&FC_INPUT_FORWARD) mode=slow?1:3;
    else if (actions&FC_INPUT_BACKWARD) mode=slow?2:4;
    else if (slow && jump) mode=9;
    else if (actions&FC_INPUT_STEP_RIGHT) mode=slow?6:8;
    else if (actions&FC_INPUT_STEP_LEFT) mode=slow?5:7;
    if (actions&FC_INPUT_TURN_RIGHT) mode|=64;
    else if (actions&FC_INPUT_TURN_LEFT) mode|=32;
    return mode;
}

FcMotionCommand fc_hover_command(uint32_t actions) {
    uint32_t mode=movement_request(actions,1);
    return (FcMotionCommand){mode,mode==19?42u:mode?41u:40u};
}

uint32_t fc_hover_drag(int16_t idle) {
    unsigned extra=idle>0x700?(unsigned)idle-0x700:0;
    return 0xccc+(extra*0x5334>>8);
}

int32_t fc_turn_rate(int16_t accumulated) {
    return accumulated < -96 ? -96 : accumulated > 96 ? 96 : accumulated;
}

unsigned fc_diagonal_direction(uint32_t actions) {
    if (actions&FC_INPUT_STEP_RIGHT) return 1;
    return (actions&FC_INPUT_STEP_LEFT)?2:0;
}

uint32_t fc_hover_slope(uint32_t length,uint32_t *excess,uint32_t *square) {
    /* The hover drive uses a softer cubic ramp than walking. */
    *excess=(int32_t)length>=0x4000?length-0x4000:0;
    *square=fc_fixed_product(*excess,*excess);
    return fc_fixed_product(*square,*excess)<<5;
}

int fc_hover_retry(uint32_t y,uint32_t floor,uint32_t retry_floor) {
    /* The second comparison still measures against the first floor. */
    return (int32_t)retry_floor>(int32_t)y || (int32_t)(y-floor)<0x333;
}

/* The three launches have different horizontal thrust, vertical
   impulses, clips and successor states. Pose-only steps inherit thrust
   on a resumed step. A normal new step starts with zero thrust. */
FcWalkProfile fc_walk_profile(uint32_t mode,uint32_t inherited_thrust) {
    FcWalkProfile p={.thrust=inherited_thrust};
    switch (mode) {
    case FC_WALK_SLOW_FORWARD: p.thrust=0xa000; p.clip=6; break;
    case FC_WALK_SLOW_BACK: p.thrust=0u-0xa000; p.clip=7; break;
    case FC_WALK_FORWARD: p.thrust=0x18000; p.clip=8; break;
    case FC_WALK_BACK: p.thrust=0u-0x18000; p.clip=9; break;
    case FC_WALK_SLOW_LEFT: p.thrust=0u-0xa000; p.clip=1; p.lateral=true; break;
    case FC_WALK_SLOW_RIGHT: p.thrust=0xa000; p.clip=2; p.lateral=true; break;
    case FC_WALK_LEFT: p.thrust=0u-0x10000; p.clip=10; p.lateral=true; break;
    case FC_WALK_RIGHT: p.thrust=0x10000; p.clip=11; p.lateral=true; break;
    case FC_WALK_USE_JUMP: p.brake=true; p.clip=3; break;
    case FC_WALK_JUMP_PREPARE: p.clip=4; break;
    case FC_WALK_JUMP_LAUNCH:
        p.advance_to=FC_WALK_JUMP_RISE;
        p.delay=10;
        p.clip=4;
        p.lift[0]=0x78000;
        p.lift[1]=0xa0000;
        break;
    case FC_WALK_RUN_LAUNCH:
        p.advance_to=FC_WALK_RUN_RISE;
        p.thrust=0x18000;
        p.clip=8;
        p.lift[0]=0x64000;
        p.lift[1]=0x85555;
        break;
    case FC_WALK_RUN_RISE: p.clip=8; break;
    case FC_WALK_FAST_LAUNCH:
        p.advance_to=FC_WALK_FAST_RISE;
        p.thrust=0x40000;
        p.clip=17;
        p.lift[0]=0x58000;
        p.lift[1]=0x75555;
        break;
    case FC_WALK_FAST_PREPARE:
    case FC_WALK_FAST_RISE: p.clip=17; break;
    case FC_WALK_HARD_LANDING: p.brake=true; p.clip=5; break;
    case FC_WALK_IDLE: p.brake=true; break;
    }
    return p;
}

FcWalkChange fc_walk_change(uint8_t mode,uint32_t request,uint8_t flags,
                            bool wait_for_landing,uint8_t clip_index) {
    /* The low five bits select travel. A turn alone is stationary.
       Consuming a landing and adopting the request are separate writes. */
    uint8_t travel=request&31;
    bool landed=(flags&FC_WALK_LANDED)!=0;
    if (wait_for_landing)
        return (FcWalkChange){landed,landed && travel!=0};
    if (travel==mode || (!clip_index && !landed))
        return (FcWalkChange){false,true};
    return (FcWalkChange){true,false};
}

uint32_t fc_walk_air_lift(uint8_t flags) {
    return flags&FC_WALK_REDUCE_LIFT ? 0 : 0x1cccc;
}

uint32_t fc_walk_impact_limit(uint8_t clip_flags) {
    return clip_flags&16 ? 0x80000 : 0x50000;
}

bool fc_walk_above_floor(uint32_t y,uint32_t floor) {
    /* Tests first compare the signed positions and then the wrapped
       difference. The exact boundary belongs to airborne movement. */
    return (int32_t)floor<=(int32_t)y && (int32_t)(y-floor)>=0x333;
}

uint32_t fc_walk_request(uint32_t actions) {
    return movement_request(actions,0);
}

int fc_walk_jump_probe(uint32_t mode) {
    return mode!=3 && mode!=13 && mode!=14;
}

int fc_walk_steering(uint32_t mode) {
    return (mode>=1 && mode<=8) || mode==14;
}

uint32_t fc_walk_turn(uint32_t turn,uint32_t speed) {
    return turn-fc_shift_signed(speed*turn,9);
}

int fc_walk_stopped(uint32_t largest,int8_t surface) {
    int32_t threshold=surface?512*surface:0x8000;
    return (int32_t)largest<threshold;
}

int fc_walk_fixed_rate(uint32_t mode) {
    return mode==9 || mode==10 || mode==11 || mode==12 || mode==15 || mode==17 || mode==18;
}

int fc_walk_jump_retry(uint32_t mode) {
    return mode==1 || mode==2 || mode==5;
}

uint32_t fc_walk_minimum_rate(uint32_t mode) {
    if (mode==14) return 0x300;
    if (mode>=1 && mode<=4) return 0x100;
    return 30;
}

uint32_t fc_walk_jump_frame(int32_t frame) {
    return (frame>=2 && frame<=5) || (frame>=18 && frame<=31)?55:54;
}
