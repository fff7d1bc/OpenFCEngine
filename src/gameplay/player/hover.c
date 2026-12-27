/* Hover steering ramps up over several movement steps. Drag rises late
   in an idle stretch. Both timers keep the original signed 16-bit wrap. */
#include "player_motion.h"
#include "player_step.h"
#include "audio/game_audio.h"

enum { HOVER_JUMP=19, VELOCITY_LIMIT=0x92147 };

static void hover_begin(uint32_t actor,uint32_t player,uint32_t elapsed,FcMotionCommand command) {
    unsigned mode=command.intent&31;
    fc_set_u8(actor+PC_MOTION_MODE,mode);
    int16_t idle=mode?0:(int16_t)(fc_get_u16(player+PC_PLAYER_HOVER_IDLE)+elapsed);
    fc_set_u16(player+PC_PLAYER_HOVER_IDLE,idle>2048?2048:idle);
    fc_follow_sound(command.event,actor);
}

static uint32_t hover_turn(uint32_t actor,uint32_t player,uint32_t elapsed,unsigned intent) {
    unsigned turn=intent&96;
    int16_t rate=(int16_t)fc_get_u16(player+PC_PLAYER_HOVER_TURN);
    if (!turn) rate=0;
    else {
        int right=turn&64;
        if (right?rate<0:rate>0) rate=0;
        rate=(int16_t)((uint32_t)rate+(right?elapsed:0u-elapsed));
    }
    rate=(int16_t)fc_turn_rate(rate);
    fc_set_u16(player+PC_PLAYER_HOVER_TURN,rate);
    unsigned queued=fc_get_u8(actor+PC_MOTION_TURN_QUEUED);
    uint32_t heading=fc_get_u16(actor+PC_ACTOR_HEADING);
    fc_set_u16(actor+PC_ACTOR_HEADING,heading+fc_shift_signed((uint32_t)rate,queued?3:1));
    uint32_t drag=fc_hover_drag((int16_t)fc_get_u16(player+PC_PLAYER_HOVER_IDLE));
    if (queued) {
        drag=0x6000;
        unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
        if (mode!=(intent&31) && mode && mode<=FC_WALK_RIGHT) fc_set_u8(actor+PC_MOTION_MODE,0);
        fc_turn_from_contact(actor);
        fc_set_u8(actor+PC_MOTION_TURN_QUEUED,0);
    }
    face_heading(actor);
    return drag;
}

static void hover_slope(uint32_t player,uint32_t drag,uint32_t force[3]) {
    uint32_t up=fc_get_u32(player+PC_PLAYER_NORMAL_Y);
    uint32_t slope[]={fc_get_u32(player+PC_PLAYER_NORMAL_X),fc_get_u32(player+PC_PLAYER_NORMAL_Z)};
    uint32_t length=fc_planar(slope),excess,square;
    fc_scale_point(slope,fc_hover_slope(length,&excess,&square),FC_SCALE_XY);
    FcSupport support=fc_slope_support(slope[0],up,slope[1],0);
    force[0]+=fc_fixed_product(support.support,support.x);
    force[1]+=fc_fixed_product(support.support,support.y);
    force[2]+=fc_fixed_product(support.support,support.z);
    force[1]-=fc_fixed_product(drag,fc_get_u32(player+PC_PLAYER_VELOCITY_Y));
}

static void hover_velocity(uint32_t actor,uint32_t player,uint32_t drag,int brake,
                           uint32_t force[3]) {
    uint32_t key=player+PC_PLAYER_VELOCITY_X;
    force[0]-=fc_fixed_product(drag,fc_get_u32(key));
    force[2]-=fc_fixed_product(drag,fc_get_u32(key+8));
    force[1]-=0x9800;
    int pushed=fc_apply_player_push(actor,force);
    for (unsigned i=0;i<3;i++) fc_set_u32(key+4*i,fc_get_u32(key+4*i)+force[i]);
    if ((int32_t)fc_get_u32(key+4)< -0xc0000) fc_set_u32(key+4,-0xc0000u);
    uint32_t velocity[]={fc_get_u32(key),fc_get_u32(key+8)};
    if ((int32_t)fc_planar(velocity)>VELOCITY_LIMIT) {
        fc_scale_point(velocity,VELOCITY_LIMIT,FC_SCALE_XY);
        fc_set_u32(key,velocity[0]);
        fc_set_u32(key+8,velocity[1]);
    }
    if (brake && !pushed) {
        FcVector motion={fc_get_u32(key),fc_get_u32(key+4),fc_get_u32(key+8)};
        if ((int32_t)fc_largest_component(motion)<0x2000) memset(fc_game_pointer(key),0,12);
    }
}

static void hover_drive(uint32_t actor,uint32_t player,uint32_t actions,uint32_t drag) {
    static const int32_t thrust[]={
        [FC_WALK_SLOW_FORWARD]=0x3333, [FC_WALK_SLOW_BACK]=-0x3333,
        [FC_WALK_FORWARD]=0x6666,      [FC_WALK_BACK]=-0x6666,
        [FC_WALK_SLOW_LEFT]=-0x1000,  [FC_WALK_SLOW_RIGHT]=0x1000,
        [FC_WALK_LEFT]=-0x2000,       [FC_WALK_RIGHT]=0x2000
    };
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    uint32_t speed=mode<=FC_WALK_RIGHT?(uint32_t)thrust[mode]:0;
    int strafe=mode>=FC_WALK_SLOW_LEFT && mode<=FC_WALK_RIGHT;
    int airborne=fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE;
    if (mode==HOVER_JUMP && !airborne) drag=0x2666;
    unsigned diagonal=(mode>=1 && mode<=4)?fc_diagonal_direction(actions):0;
    fc_set_u32(actor+PC_MOTION_FACING_Y,0);
    uint32_t force[3]={0},side[3];
    fc_hover_force(actor,speed,strafe,diagonal,force);
    /* Thrust projects onto the ground with the coarse product used by
       models. Velocity at the end of the step uses the full product. */
    const uint32_t *normal=fc_game_pointer(player+PC_PLAYER_NORMAL_X);
    fc_cross(normal,force,side);
    fc_cross(side,normal,force);
    if (!airborne) hover_slope(player,drag,force);
    hover_velocity(actor,player,drag,mode==FC_WALK_IDLE && !airborne,force);
}

static int hover_retry_edge(uint32_t actor,uint32_t player,FcVector previous,uint32_t floor) {
    unsigned mode=fc_get_u8(actor+PC_MOTION_MODE);
    if (mode!=FC_WALK_SLOW_FORWARD && mode!=FC_WALK_SLOW_BACK) return 0;
    uint32_t start[]={previous.x,previous.y+0xccc,previous.z},surface=0,support=0;
    fc_set_u8(actor+PC_MOTION_MODE,0);
    uint32_t retry=fc_floor_height(start,NULL,&surface,&support);
    if (!fc_hover_retry(fc_get_u32(actor+PC_ACTOR_Y),floor,retry)) return 0;
    fc_set_u32(actor+PC_ACTOR_X,previous.x);
    fc_set_u32(actor+PC_ACTOR_Y,previous.y);
    fc_set_u32(actor+PC_ACTOR_Z,previous.z);
    surface&=~0xc0u;
    if (surface) fc_step_on_surface(actor,surface);
    fc_set_u32(player+PC_PLAYER_VELOCITY_X,0);
    fc_set_u32(player+PC_PLAYER_VELOCITY_Z,0);
    return 1;
}

static uint32_t hover_position(uint32_t actor,uint32_t player) {
    FcVector previous=advance_position(actor,player);
    uint32_t point[]={fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Y)+0xccc,
                      fc_get_u32(actor+PC_ACTOR_Z)};
    uint32_t material=0,support=0;
    uint32_t floor=fc_floor_height(point,fc_game_pointer(player+PC_PLAYER_NORMAL_X),&material,&support);
    floor+=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_FORM_HEIGHT);
    apply_support(actor,support,material);

    uint32_t height=fc_get_u32(actor+PC_ACTOR_Y);
    uint32_t damage=0;
    if ((int32_t)floor>(int32_t)height) {
        uint8_t flags=fc_get_u8(actor+PC_MOTION_FLAGS);
        if (flags&FC_WALK_AIRBORNE) {
            fc_set_u8(actor+PC_MOTION_FLAGS,(flags&~FC_WALK_AIRBORNE)|FC_WALK_LANDED);
            uint32_t vertical=fc_get_u32(player+PC_PLAYER_VELOCITY_Y);
            if ((int32_t)vertical<0) fc_set_u32(player+PC_PLAYER_VELOCITY_Y,0);
            if ((int32_t)(0u-vertical)>0x50000) {
                fc_set_u8(actor+PC_MOTION_MODE,FC_WALK_HARD_LANDING);
                damage=fc_landing_damage(actor,0u-vertical);
            }
        }
        fc_set_u32(actor+PC_ACTOR_Y,floor);
    } else if ((int32_t)(height-floor)<0xcc) {
        fc_set_u32(actor+PC_ACTOR_Y,floor);
    } else if (!hover_retry_edge(actor,player,previous,floor)) {
        fc_set_u8(actor+PC_MOTION_FLAGS,fc_get_u8(actor+PC_MOTION_FLAGS)|FC_WALK_AIRBORNE);
    }
    return damage;
}

static void hover_contact(uint32_t actor,uint32_t player) {
    if (!(fc_get_u8(actor+PC_MOTION_FLAGS)&FC_WALK_AIRBORNE))
        fc_project_hover_velocity(fc_game_pointer(player+PC_PLAYER_NORMAL_X),
                                  fc_game_pointer(player+PC_PLAYER_VELOCITY_X));
    resolve_contacts(actor);
}

uint32_t fc_hover_player(uint32_t actor,uint32_t elapsed,uint32_t steps,uint32_t actions) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    FcMotionCommand command=fc_hover_command(actions);
    hover_begin(actor,player,elapsed,command);
    uint32_t damage=0;
    while ((int32_t)steps>0) {
        uint32_t drag=hover_turn(actor,player,elapsed,command.intent);
        hover_drive(actor,player,actions,drag);
        damage+=hover_position(actor,player);
        hover_contact(actor,player);
        --steps;
    }
    publish_movement(actor,player);
    return damage;
}
