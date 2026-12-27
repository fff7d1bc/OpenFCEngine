/* Camera records use 4096 units per turn and 16.16 world coordinates.
   A selected view is shared by the renderer and positional audio. */
#include "camera.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "native_camera.h"
#include "native_view.h"
#include "rewrite_view_layout.h"
#include "platform/records.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/missions/native_region.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/player/camera_options.h"
#include "gameplay/player/player_state.h"
#include "math/native_rng.h"
#include "math/native_vector.h"
#include "math/rewrite_angles.h"
#include "math/native_geometry.h"
#include "resources/mission_data.h"

enum {
    TRANSFORM_FIRST=9, TRANSFORM_COUNT=8, GRANT_PRESET=17
};

static uint32_t byte(uint32_t key) { return (int8_t)fc_get_u8(key); }
static uint32_t half(uint32_t key) { return (int16_t)fc_get_u16(key); }
static uint32_t player_of(uint32_t actor) { return fc_get_u32(actor+PC_ACTOR_PLAYER); }

static void point(uint32_t v[3],uint32_t key) {
    for (unsigned i=0;i<3;i++) v[i]=fc_get_u32(key+4*i);
}

void fc_shake_view(uint32_t actor,uint32_t impulse) {
    uint32_t key=player_of(actor)+PC_PLAYER_SHAKE;
    int16_t previous=(int16_t)fc_get_u16(key);
    if (previous<=255) fc_set_u16(key,previous+fc_view_kick(impulse));
}

void fc_sample_latch(uint32_t buttons,uint32_t latch) {
    int held=(buttons&fc_get_u32(latch))!=0;
    FcActionSample sample=fc_action_sample(held,fc_get_u32(latch+4));
    if (sample.write) fc_set_u32(latch+4,sample.state);
}

void fc_select_camera(uint32_t slot) {
    uint32_t view=fc_get_u32(PC_VIEW_HEAD);
    while (view && fc_get_u32(view+PC_VIEW_ID)!=slot) view=fc_get_u32(view+PC_VIEW_NEXT);
    fc_set_u32(PC_VIEW,view);
}

static void orient(uint32_t yaw,uint32_t pitch) {
    uint32_t view=fc_get_u32(PC_VIEW);
    void *basis=fc_game_pointer(view+PC_VIEW_BASIS);
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,pitch,0,pc_quarter_wave());
    fc_invert_pose(basis,fc_game_pointer(view+PC_VIEW_MATRIX));
    fc_set_u32(view+PC_VIEW_ROLL,0);
    fc_set_u32(view+PC_VIEW_PITCH,pitch);
    fc_set_u32(view+PC_VIEW_YAW,yaw);
}

static void place(const uint32_t position[3]) {
    uint32_t view=fc_get_u32(PC_VIEW),matrix=view+PC_VIEW_MATRIX;
    for (unsigned i=0;i<3;i++) fc_set_u32(view+4*i,position[i]);
    for (unsigned i=0;i<3;i++) fc_set_u32(view+PC_VIEW_EYE+4*i,position[i]);
    uint32_t transformed[3];
    fc_transform_point(fc_game_pointer(matrix),position,transformed);
    for (unsigned i=0;i<3;i++) fc_set_u32(matrix+36+4*i,0u-transformed[i]);
}

static void viewpoint(const uint32_t anchor[3],uint32_t heading,uint32_t yaw,uint32_t pitch,
                      uint32_t height,uint32_t motion,uint32_t out[3],uint32_t player) {
    uint32_t sine,cosine,tilt,level;
    fc_sincos(heading,pc_quarter_wave(),&sine,&cosine);
    uint32_t v[3];
    point(v,motion);
    FcViewOffset offset=fc_view_offset(anchor[1],v[0],v[1],v[2],height,
                                      half(player+PC_PLAYER_CAMERA_RISE),fc_get_u32(player+PC_PLAYER_FORM_BLEND));
    if (fc_get_u32(PC_ACTIVATION_CENTER)) offset.x=offset.y=offset.z=0;
    fc_sincos(pitch,pc_quarter_wave(),&tilt,&level);
    FcViewOrbit orbit=fc_view_orbit(offset,level,tilt,sine,cosine);
    fc_sincos(yaw,pc_quarter_wave(),&sine,&cosine);
    out[0]=anchor[0]+orbit.front+orbit.side-fc_fixed_product(sine,orbit.radius);
    out[1]=offset.height;
    out[2]=anchor[2]+orbit.along_z-orbit.along_x-fc_fixed_product(cosine,orbit.radius);
}

static void sample(const uint32_t anchor[3],uint32_t player,uint32_t heading,uint32_t entry,
                   uint32_t out[3]) {
    viewpoint(anchor,heading,heading+half(entry+PC_PRESET_YAW),half(entry+PC_PRESET_PITCH),
              fc_get_u32(entry+PC_PRESET_HEIGHT),entry+PC_PRESET_OFFSET,out,player);
}

void fc_prepare_camera_heights(void) {
    if ((int32_t)fc_get_u32(pc_camera_preset(0)+PC_PRESET_HEIGHT)>=0) return;
    for (unsigned i=0;i<9;i++) {
        uint32_t entry=pc_camera_preset(i);
        fc_set_u32(entry+PC_PRESET_HEIGHT,fc_camera_pitch(half(entry+PC_PRESET_PITCH)).height);
    }
}

void fc_start_camera(uint32_t actor,unsigned mode) {
    uint32_t player=player_of(actor);
    uint32_t slot=fc_create_camera();
    fc_set_u8(player+PC_PLAYER_CAMERA_ID,slot);
    fc_select_camera((int8_t)slot);
    fc_player_reset_camera_search(player);
    uint32_t choice=pc_camera_mode(mode);
    uint32_t entry=pc_camera_preset(byte(fc_get_u32(choice+PC_MODE_CHOICES)+1));
    int fixed=mode && (fc_get_u32(choice+PC_MODE_FLAGS)&FC_CAMERA_FIXED_YAW);
    uint32_t heading=fixed?0u-1024:half(actor+PC_ACTOR_HEADING);
    uint32_t anchor[3],position[3];
    point(anchor,actor+PC_ACTOR_X);
    sample(anchor,player,heading,entry,position);
    orient(heading+half(entry+PC_PRESET_YAW),half(entry+PC_PRESET_PITCH));
    place(position);
    point(anchor,entry+PC_PRESET_OFFSET);
    for (unsigned i=0;i<3;i++) fc_set_u32(player+PC_PLAYER_CAMERA_CHASE+4*i,anchor[i]);
    fc_set_u32(player+PC_PLAYER_CAMERA_HEIGHT,fc_get_u32(actor+PC_ACTOR_Y));
    fc_set_u32(player+PC_PLAYER_CAMERA_SPEED,0);
    fc_set_u8(player+PC_PLAYER_MUZZLE,255);
    fc_set_u8(player+PC_PLAYER_MAP_GATE,255);
}

/* Both players follow the same pilot. The paired opening places the eye
   before rotating the view, and keeps the pilot's yaw for orientation. */
void fc_frame_players(void) {
    uint32_t center=fc_get_u32(PC_ACTIVATION_CENTER);
    uint32_t entry=pc_camera_preset(byte(center+PC_CENTER_PRESET)-1);
    uint32_t heading=half(center+PC_CENTER_ROUTE+PC_ROUTE_YAW);
    for (unsigned i=0;i<2;i++) {
        uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*i);
        if (!actor) continue;
        uint32_t player=player_of(actor),anchor[3],position[3];
        point(anchor,center+PC_ACTOR_X);
        sample(anchor,player,heading,entry,position);
        fc_select_camera(fc_player_camera_id(player));
        place(position);
        orient(heading,half(entry+PC_PRESET_PITCH));
        fc_player_reset_camera_search(player);
    }
}

/* The two Crowd Control views use X and Z only, including regions whose
   collision response was disabled by a script. */
static int inside_region(uint32_t actor) {
    uint32_t margin=fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
    for (uint32_t region=fc_get_u32(PC_REGION_HEAD);region;region=fc_get_u32(region+PC_REGION_NEXT)) {
        if (!(fc_get_u8(region+PC_REGION_FLAGS)&FC_REGION_CAMERA)) continue;
        uint32_t x=fc_view_gap(fc_get_u32(actor+PC_ACTOR_X),half(region+PC_REGION_X),margin);
        if (!fc_region_camera_axis(x,half(region+PC_REGION_HALF_X)).inside) continue;
        uint32_t z=fc_view_gap(fc_get_u32(actor+PC_ACTOR_Z),half(region+PC_REGION_Z),margin);
        if (fc_region_camera_axis(z,half(region+PC_REGION_HALF_Z)).inside) return 1;
    }
    return 0;
}

static unsigned camera_mode(uint32_t actor,uint32_t player) {
    fc_sample_latch(fc_player_actions(player),player+PC_PLAYER_CAMERA_LATCH);
    int manual=fc_player_pressed(player,PC_PLAYER_CAMERA_LATCH) && !fc_player_map_open(player);
    fc_camera_options options=fc_camera_defaults();
    unsigned mode=fc_get_u8(player+PC_PLAYER_CAMERA_MODE);
    unsigned index=fc_get_u8(player+PC_PLAYER_INDEX);
    if (manual && fc_camera_custom_controls())
        options=fc_camera_for_player(index);
    if (manual) {
        /* Script profiles above six can advance beyond seven. */
        mode=options.cycle==FC_CAMERA_ALL?(uint8_t)(mode+1):fc_camera_next(options,mode);
        if (mode==FC_CAMERA_COUNT) mode=0;
        fc_player_change_camera(player,mode);
    }
    if (mode>=FC_CAMERA_CROWD && mode<FC_CAMERA_COUNT && !inside_region(actor)) {
        if (!manual && fc_camera_custom_controls()) options=fc_camera_for_player(index);
        mode=fc_camera_outside(options);
        fc_set_u8(player+PC_PLAYER_CAMERA_MODE,mode);
    }
    /* Ignore board dismissal and fallback to a view outside the cycle. */
    if (manual && options.start==FC_CAMERA_REMEMBER && mode!=options.last &&
        mode<FC_CAMERA_COUNT && (options.cycle&(1u<<mode)) && fc_get_u32(PC_PHASE)==FC_PHASE_PLAY)
        fc_camera_remember(index,mode);
    return mode;
}

static uint32_t camera_height(uint32_t actor,uint32_t player,uint32_t delta,uint32_t steps) {
    uint32_t y=fc_get_u32(actor+PC_ACTOR_Y),anchor=fc_get_u32(player+PC_PLAYER_CAMERA_HEIGHT);
    uint32_t error=y-anchor,speed=0;
    if (error) {
        uint32_t drive=fc_height_drive(error).drive;
        speed=fc_get_u32(player+PC_PLAYER_CAMERA_SPEED);
        if ((speed^drive)>>31) speed=0;
        if ((int32_t)steps>0) speed+=steps*drive;
        y=anchor+fc_height_offset(error,speed,delta);
    }
    fc_set_u32(player+PC_PLAYER_CAMERA_SPEED,speed);
    fc_set_u32(player+PC_PLAYER_CAMERA_HEIGHT,y);
    return y;
}

/* Shorten the tested line above the level ceiling by repeatedly halving
   its far end. A boundary hit also needs the reverse test. */
static int blocked(const uint32_t origin[3],uint32_t target[3]) {
    uint32_t hit[3];
    if ((int32_t)origin[1]<0x8000) {
        for (;;) {
            uint32_t mid=fc_shift_signed(target[1]+origin[1],1);
            if ((int32_t)mid<=0x8000) break;
            for (unsigned i=0;i<3;i++) target[i]=fc_shift_signed(target[i]+origin[i],1);
        }
    }
    uint32_t result=fc_cast_ray(target,origin,hit,NULL,1);
    if (result&0x8000) {
        result=fc_cast_ray(origin,hit,NULL,NULL,1);
        if (result&0x8000) return 0;
    }
    return result!=0;
}

/* Try up to eight consecutive presets, consuming exactly one draw. */
static uint32_t choose(uint32_t player,uint32_t heading,const uint32_t center[3]) {
    unsigned index=(fc_random_primary()&(TRANSFORM_COUNT-1))+TRANSFORM_FIRST;
    for (unsigned i=0;i<TRANSFORM_COUNT;i++) {
        uint32_t position[3];
        sample(center,player,heading,pc_camera_preset(index),position);
        if (!blocked(center,position)) return index;
        if (++index>=TRANSFORM_FIRST+TRANSFORM_COUNT) index=TRANSFORM_FIRST;
    }
    return UINT32_MAX;
}

static void advance_clock(uint32_t player,uint32_t flags,uint32_t delta) {
    uint32_t t=fc_get_u16(player+PC_PLAYER_CAMERA_RISE);
    int rising=flags&(FC_CAMERA_RISE|FC_CAMERA_REGION);
    int16_t value=rising?t+delta:t-delta;
    if (rising) {
        int limit=flags&FC_CAMERA_RISE?256:300;
        if (value>limit) value=limit;
    } else if (value<0) value=0;
    fc_set_u16(player+PC_PLAYER_CAMERA_RISE,value);
    int16_t wait=half(player+PC_PLAYER_CAMERA_HOLD);
    if (wait>0) fc_set_u16(player+PC_PLAYER_CAMERA_HOLD,wait-delta);
}

typedef struct {
    uint32_t player,heading,choices,anchor[3],center[3];
} CameraTarget;

static int probe(const CameraTarget *target,uint32_t index) {
    uint32_t position[3],entry=pc_camera_preset(byte(target->choices+index));
    sample(target->anchor,target->player,target->heading,entry,position);
    return blocked(target->center,position);
}

/* Retry the preferred preset after the delay before trying the next
   alternative. A failed trial with an otherwise clear view keeps it. */
static void retry(const CameraTarget *target,uint32_t delta) {
    uint32_t player=target->player;
    int obstruction=probe(target,byte(player+PC_PLAYER_CAMERA_ACTIVE));
    if (!obstruction && fc_get_u8(player+PC_PLAYER_CAMERA_ACTIVE)==1) {
        fc_set_u16(player+PC_PLAYER_CAMERA_RETRY,0);
        return;
    }
    int16_t elapsed=fc_get_u16(player+PC_PLAYER_CAMERA_RETRY)+delta;
    fc_set_u16(player+PC_PLAYER_CAMERA_RETRY,elapsed);
    if (elapsed<=120) return;
    fc_set_u16(player+PC_PLAYER_CAMERA_RETRY,0);
    if (fc_get_u8(player+PC_PLAYER_CAMERA_ACTIVE)!=1 && !probe(target,1)) {
        fc_player_reset_camera_search(player);
        return;
    }
    if (!obstruction) return;
    int8_t next=fc_get_u8(player+PC_PLAYER_CAMERA_ALTERNATE)+1;
    if ((int8_t)fc_get_u8(target->choices+next)<0) next=2;
    fc_set_u8(player+PC_PLAYER_CAMERA_ALTERNATE,next);
    if (!probe(target,next)) fc_set_u8(player+PC_PLAYER_CAMERA_ACTIVE,next);
    else fc_set_u16(player+PC_PLAYER_CAMERA_RETRY,120);
}

static uint32_t turn(uint32_t current,uint32_t target,uint32_t limit) {
    int forward=(int32_t)target>(int32_t)current;
    uint32_t distance=forward?target-current:current-target;
    if ((int32_t)distance<=(int32_t)limit) return target;
    return forward?current+limit:current-limit;
}

static uint32_t yaw_step(uint32_t current,uint32_t target,uint32_t delta) {
    current=((current+2048)&4095)-2048;
    target=((target+2048)&4095)-2048;
    int32_t difference=current-target;
    if (difference>=2048) target+=4096;
    if (difference<=-2048) target-=4096;
    return turn(current,target,fc_shift_signed(delta<<10,8));
}

static void chase(uint32_t player,uint32_t offset,uint32_t delta) {
    uint32_t step[3],origin=player+PC_PLAYER_CAMERA_CHASE;
    for (unsigned i=0;i<3;i++)
        step[i]=fc_get_u32(offset+4*i)-fc_get_u32(origin+4*i);
    uint32_t distance=fc_guidance(step),limit=fc_shift_signed((5*delta)<<8,4);
    if ((int32_t)distance<(int32_t)limit) {
        for (unsigned i=0;i<3;i++) fc_set_u32(origin+4*i,fc_get_u32(offset+4*i));
    } else {
        fc_scale_point(step,limit,FC_SCALE_XYZ);
        for (unsigned i=0;i<3;i++) fc_set_u32(origin+4*i,fc_get_u32(origin+4*i)+step[i]);
    }
}

static void shake(uint32_t player,uint32_t delta,uint32_t position[3]) {
    int16_t kick=half(player+PC_PLAYER_SHAKE);
    if (!kick) return;
    uint32_t span=1u<<fc_bit_index(kick>255?255:kick);
    uint32_t midpoint=(int32_t)span/2;
    uint32_t view=fc_get_u32(PC_VIEW);
    for (unsigned i=0;i<2;i++) {
        uint32_t noise=((fc_random_primary()&(span-1))-midpoint)<<3;
        uint32_t axis=view+PC_VIEW_BASIS+(i?0:12);
        fc_step(position,fc_game_pointer(axis),noise,position,FC_STEP_FULL);
    }
    if (kick>0) fc_set_u16(player+PC_PLAYER_SHAKE,kick>(int32_t)delta?kick-delta:0);
}

static void follow(CameraTarget *target,uint32_t mode,uint32_t delta,uint32_t steps) {
    uint32_t choice=pc_camera_mode(mode);
    uint32_t flags=fc_get_u32(choice+PC_MODE_FLAGS),player=target->player;
    target->choices=fc_get_u32(choice+PC_MODE_CHOICES);
    advance_clock(player,flags,delta);
    if (flags&FC_CAMERA_FIXED_YAW) target->heading=0u-1024;
    if (flags&FC_CAMERA_PROBE) retry(target,delta);

    uint32_t entry=pc_camera_preset(byte(target->choices+byte(player+PC_PLAYER_CAMERA_ACTIVE)));
    uint32_t view=fc_get_u32(PC_VIEW);
    uint32_t yaw=fc_get_u32(view+PC_VIEW_YAW),pitch=fc_get_u32(view+PC_VIEW_PITCH);
    uint32_t desired=fc_camera_angle(yaw,target->heading+half(entry+PC_PRESET_YAW),steps).value;
    yaw=yaw_step(yaw,desired,delta);
    desired=fc_camera_angle(pitch,half(entry+PC_PRESET_PITCH),steps).value;
    pitch=turn(pitch,desired,fc_shift_signed(delta<<9,8));
    chase(player,entry+PC_PRESET_OFFSET,delta);
    uint32_t position[3];
    viewpoint(target->anchor,target->heading,yaw,pitch,fc_camera_pitch(pitch).height,
              player+PC_PLAYER_CAMERA_CHASE,position,player);
    orient(yaw,pitch);
    fc_step(position,fc_game_pointer(view+PC_VIEW_FORWARD),half(player+PC_PLAYER_CAMERA_RISE)<<7,position,FC_STEP_FULL);
    shake(player,delta,position);
    place(position);
}

/* A supply pad wins over a form change. Failed searches store -1, so a
   sustained change cannot consume another random draw on the next tick.
   A mission guide may hide this choice without cancelling it. */
static void update_override(const CameraTarget *target) {
    uint32_t player=target->player,field=player+PC_PLAYER_CAMERA_OVERRIDE;
    if (fc_get_u16(player+PC_PLAYER_GRANT_LATCH)) {
        fc_set_u8(field,GRANT_PRESET);
    } else if (fc_get_u8(player+PC_PLAYER_FORM_DIRECTION) &&
               fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)!=FC_SESSION_ASSAULT) {
        if (!fc_get_u8(field)) fc_set_u8(field,choose(player,target->heading,target->center));
    } else fc_set_u8(field,0);
}

void fc_update_camera(uint32_t actor,uint32_t delta,uint32_t steps) {
    uint32_t player=player_of(actor);
    unsigned mode=camera_mode(actor,player);
    CameraTarget target={.player=player,.heading=half(actor+PC_ACTOR_HEADING)};
    point(target.anchor,actor+PC_ACTOR_X);
    point(target.center,actor+PC_ACTOR_BOUND_CENTER);
    target.anchor[1]=camera_height(actor,player,delta,steps);
    update_override(&target);

    uint32_t fixed=fc_get_u32(PC_ACTIVATION_CENTER);
    int8_t special=byte(player+PC_PLAYER_CAMERA_OVERRIDE);
    if (fixed) {
        mode=byte(fixed+PC_CENTER_PRESET)-1;
        target.heading=half(fixed+PC_CENTER_ROUTE+PC_ROUTE_YAW);
        point(target.anchor,fixed+PC_ACTOR_X);
        point(target.center,fixed+PC_ACTOR_X);
        special=0;
    }
    uint32_t previous=fc_get_u32(PC_VIEW);
    fc_select_camera(fc_player_camera_id(player));
    if (special>0) {
        uint32_t position[3],entry=pc_camera_preset(special);
        sample(target.center,player,target.heading,entry,position);
        orient(target.heading+half(entry+PC_PRESET_YAW),half(entry+PC_PRESET_PITCH));
        place(position);
    } else follow(&target,mode,delta,steps);
    fc_set_u32(PC_VIEW,previous);
}
