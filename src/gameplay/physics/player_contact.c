/* Player collision uses a compact local footprint and four previous
   world corners. Preserve both when switching between walker and hover. */
#include "player_contact.h"
#include "rewrite_contact_layout.h"
#include "rewrite_motion_layout.h"
#include "native_contact.h"
#include "native_contactpose.h"
#include "terrain_ray.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/models/native_packed.h"
#include "math/native_math.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

enum { HISTORY_CORNERS=32, PLAYER_ROLL=0xf0 };

static uint32_t signed_half(uint32_t address) {
    return (uint32_t)(int16_t)fc_get_u16(address);
}

static uint32_t frame_box(uint32_t model,uint32_t instance) {
    uint32_t frame=signed_half(instance+PC_SHAPE_FRAME);
    return pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
}

void fc_refresh_player_shape(uint32_t actor,uint32_t blend) {
    uint32_t instance=actor+PC_ACTOR_MODEL;
    uint32_t base=frame_box(fc_get_u32(instance+PC_SHAPE_MODEL),instance);
    uint32_t x=signed_half(base+PC_BOX_CENTER),z=signed_half(base+PC_BOX_CENTER+4);
    uint32_t rx=signed_half(base+PC_BOX_EXTENT),rz=signed_half(base+PC_BOX_EXTENT+4);
    FcFootprint shape=fc_footprint(x,z,rx,rz,blend);
    uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t history=state+PC_PLAYER_SUPPORT_HISTORY;
    for (unsigned i=0;i<4;i++) {
        uint32_t point=history+8*i;
        uint32_t dx=(i==1 || i==2)?shape.radius_x:0u-shape.radius_x;
        uint32_t dz=i<2?shape.radius_z:0u-shape.radius_z;
        fc_set_u16(point,shape.center_x+dx);
        fc_set_u16(point+2,shape.center_y);
        fc_set_u16(point+4,shape.center_z+dz);
    }
    fc_model_batch(FC_MODEL_WORLD,fc_game_pointer(instance+PC_SHAPE_BASIS),
                   fc_game_pointer(history),fc_game_pointer(history+HISTORY_CORNERS),4);

    uint32_t collider=state+PC_PLAYER_COLLIDER;
    fc_set_u16(collider+PC_SHAPE_HEIGHT,shape.height);
    uint32_t box=fc_get_u32(state+PC_PLAYER_BOX)+PC_BOX_FIRST;
    fc_set_u16(box+PC_BOX_CENTER,x);
    fc_set_u16(box+PC_BOX_CENTER+2,shape.height+shape.padding);
    fc_set_u16(box+PC_BOX_EXTENT+4,shape.radius_z);
    fc_set_u16(box+PC_BOX_EXTENT,shape.radius_x);
    fc_set_u16(box+PC_BOX_CENTER+4,shape.center_z);
    fc_set_u16(box+PC_BOX_EXTENT+2,shape.height-shape.padding);
    uint32_t radius=fc_root_q16(fc_shift_signed(shape.volume,8));
    fc_set_u32(collider+PC_SHAPE_VOLUME_RADIUS,radius);
    fc_set_u16(box+PC_BOX_VOLUME_RADIUS,fc_shift_signed(radius,4));
    uint32_t flat=fc_root_q16(fc_shift_signed(shape.area,8))>>4;
    fc_set_u16(collider+PC_SHAPE_RADIUS,flat);
    fc_set_u16(box+PC_BOX_RADIUS,flat);
}

static void accumulate(uint32_t field,uint32_t value) {
    fc_set_u32(field,fc_get_u32(field)+value);
}

static void radial_push(uint32_t actor,uint32_t other) {
    uint32_t delta[2]={fc_get_u32(other+PC_SHAPE_X)-fc_get_u32(actor+PC_ACTOR_X),
                       fc_get_u32(other+PC_SHAPE_Z)-fc_get_u32(actor+PC_ACTOR_Z)};
    uint32_t distance=fc_planar(delta);
    uint32_t reach=fc_get_u32(other+PC_SHAPE_VOLUME_RADIUS)
                  +fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
    uint32_t step=fc_contact_clamp(distance,reach)*fc_get_u32(PC_MISSION_DELTA);
    fc_scale_point(delta,step<<1,FC_SCALE_XY);
    accumulate(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_PUSH_X,delta[0]);
    accumulate(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_PUSH_Z,delta[1]);
}

static void part_push(uint32_t actor,uint32_t box,uint32_t basis,
                      const uint32_t inverse[9],uint32_t flags) {
    /* The model format narrows to halfwords before each rotation.
       Outside the vertical interval a tilted box can push horizontally. */
    int16_t offset[4]={0},local[4],world[4];
    for (unsigned i=0;i<3;i++) {
        uint32_t center=fc_get_u32(actor+PC_ACTOR_BOUND_CENTER+4*i);
        uint32_t origin=fc_get_u32(basis+PC_BASIS_ORIGIN+4*i);
        offset[i]=(int16_t)fc_shift_signed(center-origin,4);
    }
    fc_model_batch(FC_MODEL_VECTOR,inverse,offset,local,1);
    FcVector delta={
        local[0]-signed_half(box+PC_BOX_CENTER),
        local[1]-signed_half(box+PC_BOX_CENTER+2),
        local[2]-signed_half(box+PC_BOX_CENTER+4)
    };
    int inside=fc_inside_extent(delta.y,signed_half(box+PC_BOX_EXTENT+2));
    uint32_t rx=inside?signed_half(box+PC_BOX_EXTENT):0;
    uint32_t rz=inside?signed_half(box+PC_BOX_EXTENT+4):0;
    FcContact c=fc_contact_direction(delta,flags,inside,rx,rz);
    uint16_t push[4]={c.push.x,c.push.y,c.push.z,0};
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(basis),push,world,1);
    uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t x=fc_get_u32(state+PC_PLAYER_PUSH_X),z=fc_get_u32(state+PC_PLAYER_PUSH_Z);
    fc_set_u32(state+PC_PLAYER_PUSH_X,x+((uint32_t)world[0]<<4));
    fc_set_u32(state+PC_PLAYER_PUSH_Z,z+((uint32_t)world[2]<<4));
}

void fc_queue_contact(uint32_t actor,uint32_t other,uint32_t hits,uint32_t flags) {
    if (hits&FC_SECOND_RADIAL) radial_push(actor,other);
    else {
        uint32_t basis=other+PC_SHAPE_BASIS;
        uint32_t table=fc_get_u32(fc_get_u32(other+PC_SHAPE_MODEL)+PC_MODEL_CONTACT_BOXES);
        uint32_t box=pc_contact_boxes(table,signed_half(other+PC_SHAPE_FRAME));
        uint32_t inverse[9];
        fc_transpose(fc_game_pointer(basis),inverse);
        uint32_t count=fc_get_u32(table+PC_BOX_COUNT);
        uint32_t bit=1u<<FC_SECOND_PART_TOP;
        for (uint32_t i=0;bit && (int32_t)i<(int32_t)count;i++,bit>>=1) {
            if (hits&bit) part_push(actor,box,basis,inverse,flags);
            box+=fc_get_u32(table+PC_BOX_STRIDE);
        }
    }
    /* Even an empty part mask requests a response before steering. */
    uint32_t turn=actor+PC_MOTION_TURN_QUEUED;
    fc_set_u8(turn,fc_get_u8(turn)|0x10);
}

static void contact_axes(uint32_t actor) {
    uint32_t *axes=fc_game_pointer(actor+PC_ACTOR_BASIS);
    uint32_t roll=signed_half(actor+PLAYER_ROLL);
    if (roll) {
        uint32_t yaw=signed_half(actor+PC_ACTOR_HEADING);
        fc_rotate_axes(axes,FC_WORLD_ROTATION,yaw,0,roll,pc_quarter_wave());
    } else {
        /* Use the full facing vector, including vertical motion. */
        for (unsigned i=0;i<3;i++) axes[6+i]=fc_get_u32(actor+PC_MOTION_FACING_X+4*i);
        axes[3]=0; axes[4]=65536; axes[5]=0;
        fc_cross(axes+3,axes+6,axes);
    }
}

typedef struct {
    uint32_t corner[4][3],hit[8][3],surface[8];
} Sweep;

static void cast_edges(uint32_t actor,uint32_t history,Sweep *sweep) {
    contact_axes(actor);
    fc_model_batch(FC_MODEL_WORLD,fc_game_pointer(actor+PC_ACTOR_BASIS),
                   fc_game_pointer(history),sweep->corner,4);
    FcWallSelection walls=fc_begin_footprint();
    for (unsigned i=0;i<4;i++) {
        const void *from=fc_game_pointer(history+HISTORY_CORNERS+12*i);
        sweep->surface[i]=fc_cast_footprint(&walls,from,sweep->corner[i],sweep->hit[i])&7;
    }
    for (unsigned i=0;i<4;i++) {
        sweep->surface[4+i]=fc_cast_footprint(&walls,sweep->corner[i],
                                             sweep->corner[(i+1)&3],sweep->hit[4+i])&7;
    }
}

static void apply_sweep(uint32_t actor,uint32_t history,uint32_t contacts,const Sweep *sweep) {
    /* A clear step still advances the previous corners for the next sweep-> */
    memcpy(fc_game_pointer(history+HISTORY_CORNERS),sweep->corner,sizeof sweep->corner);
    uint32_t x=0,z=0;
    for (unsigned i=0;i<4;i++) {
        x+=sweep->corner[i][0];
        z+=sweep->corner[i][2];
    }
    x=fc_shift_signed(x,2);
    z=fc_shift_signed(z,2);
    /* Last ray cast wins for each surface. Actor contact doubles each
       wall response once, regardless of how many actors touched us. */
    uint32_t seen=0;
    for (int i=7;i>=0;i--) {
        unsigned surface=sweep->surface[i];
        uint32_t marked=fc_mark_surface(seen,surface);
        if (marked==seen) continue;
        seen=marked;
        fc_set_u8(actor+PC_MOTION_TURN_QUEUED,surface);
        uint32_t dx=x-sweep->hit[i][0],dz=z-sweep->hit[i][2];
        FcWallProjection wall=fc_wall_projection(surface,dx,dz);
        uint32_t strength=contacts?2:1;
        accumulate(history+PC_HISTORY_PUSH_X,strength*fc_surface_step(wall.x));
        accumulate(history+PC_HISTORY_PUSH_Z,strength*fc_surface_step(wall.z));
    }
}

void fc_sweep_player(uint32_t actor,uint32_t contacts) {
    uint32_t history=fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_SUPPORT_HISTORY;
    Sweep sweep;
    cast_edges(actor,history,&sweep);
    apply_sweep(actor,history,contacts,&sweep);
}
