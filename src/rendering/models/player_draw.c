/* Player models, the cooperative marker, twin beacons and muzzle flash. */
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "player_draw.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/player/native_playerbody_actors.h"
#include "gameplay/player/player_state.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/muzzle_policy.h"
#include "rendering/models/glow.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/wide.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/native_projectsvc.h"
#include "rendering/view/project_points.h"
#include "rendering/view/rewrite_view_layout.h"

typedef struct { int16_t x,y,z,pad; } PackedPoint;

static struct fc_light_position light_position(const uint32_t point[3]) {
    return (struct fc_light_position){ (int32_t)point[0],(int32_t)point[1],(int32_t)point[2] };
}

static void camera_offset(uint32_t camera,const uint32_t world[3],uint32_t relative[3]) {
    for (unsigned j=0;j<3;j++)
        relative[j]=world[j]-fc_get_u32(camera+PC_VIEW_EYE+4*j);
}

static PackedPoint narrow(const uint32_t point[3]) {
    return (PackedPoint){
        (int16_t)fc_shift_signed(point[0],4),
        (int16_t)fc_shift_signed(point[1],4),
        (int16_t)fc_shift_signed(point[2],4),0
    };
}

static void corner(uint32_t packet,unsigned vertex,uint32_t x,uint32_t y) {
    fc_set_u16(fc_draw_x(packet,vertex),x);
    fc_set_u16(fc_draw_y(packet,vertex),y);
}

/* Both radii are projected at their own endpoint's depth. */
static void flash_corners(uint32_t packet,PackedPoint start,PackedPoint end) {
    uint32_t x=end.y-start.y,y=start.x-end.x;
    FcApproximation distance=fc_distance2(x,y);
    uint32_t length=distance.major+distance.correction;
    uint32_t first=fc_projection_radius(fc_get_u32(PC_FLASH_STYLE+8),start.z);
    uint32_t last=fc_projection_radius(fc_get_u32(PC_FLASH_STYLE+12),end.z);
    FcBeamOffset a=fc_projection_beam(first,x,y,length);
    FcBeamOffset b=fc_projection_beam(last,x,y,length);
    corner(packet,0,start.x+a.x,start.y+a.y);
    corner(packet,1,start.x-a.x,start.y-a.y);
    corner(packet,2,end.x-b.x,end.y-b.y);
    corner(packet,3,end.x+b.x,end.y+b.y);
}

static void flash_texture(uint32_t packet) {
    uint8_t sheet=fc_get_u8(PC_FLASH_STYLE+20);
    uint32_t image=fc_get_u32(fc_draw_sheet_slot(sheet));
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(image+48)+0x4000);
    fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(image+36)>>16)&15);
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(image+40));
    fc_set_u8(packet+FC_DRAW_SLOT,sheet);
    static const unsigned offsets[]={16,19,18,19,18,17,16,17};
    for (unsigned i=0;i<8;i++)
        fc_set_u8(packet+FC_DRAW_UV+i,fc_get_u8(PC_FLASH_STYLE+offsets[i]));
}

/* The startup flash is a single blended, textured strip. Its socket
   illuminates the scene even if the far end passes through a wall. */
static void flash_strip(const uint32_t start[3],const uint32_t end[3]) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
#if FC_MUZZLE_DIAGNOSTICS
    unsigned serial=fc_muzzle_begin(start,end,PC_FLASH_STYLE);
#endif
    uint32_t camera=fc_get_u32(PC_VIEW),relative[3];
    camera_offset(camera,start,relative);
    PackedPoint points[2];
    points[0]=narrow(relative);
    camera_offset(camera,end,relative);
    points[1]=narrow(relative);
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(camera+PC_VIEW_MATRIX),points,points,2);
    uint8_t masks[2];
    fc_project_points(points,masks,2);
    if ((masks[0]|masks[1])&1) goto done;

    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    flash_corners(packet,points[0],points[1]);
#if FC_MUZZLE_DIAGNOSTICS
    fc_muzzle_corners(serial,packet);
#endif
#if FC_MUZZLE_POLICY != 0
    int visible=fc_muzzle_viewport(packet);
#else
    int visible=fc_muzzle_original_corner(packet);
#endif
    if (!visible) {
        fc_set_u32(FC_DRAW_CURSOR,packet);
        goto done;
    }
    fc_set_u8(packet+FC_DRAW_COMMAND,0xdc);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    uint32_t a=fc_get_u32(PC_FLASH_STYLE)&0xffffff00u,b=fc_get_u32(PC_FLASH_STYLE+4);
    fc_set_u32(fc_draw_colour(packet,0),a);
    fc_set_u32(fc_draw_colour(packet,1),a);
    fc_set_u32(fc_draw_colour(packet,2),b);
    fc_set_u32(fc_draw_colour(packet,3),b);
    flash_texture(packet);
    uint32_t depth=fc_shift_signed((uint32_t)(points[0].z+points[1].z),1)-200;
    fc_set_u32(packet,(uint32_t)(int16_t)depth);
    fc_muzzle_gain(packet,PC_FLASH_STYLE);
done:
#if FC_MUZZLE_DIAGNOSTICS
    fc_muzzle_end(serial,packet);
#endif
    if (fc_get_u32(FC_DRAW_CURSOR)==packet+FC_DRAW_PACKET_BYTES)
        fc_light_emit(FC_LIGHT_FLASH,light_position(start),0,
                      fc_get_u32(fc_draw_colour(packet,3))&0xffffff00u);
}

/* A negative selector disables the effect entirely, including the RNG
   draw. Column selection stays before the renderer's visibility checks. */
static void muzzle(uint32_t player) {
    int selected=(int8_t)fc_get_u8(player+PC_PLAYER_MUZZLE);
    if (selected<0) return;
    uint32_t model=player+PC_SHOT_PLAYER_MODEL+PC_SHOT_PLAYER_MODEL_BYTES*selected,start[3],end[3];
    fc_model_socket(model,0,start);
    for (unsigned j=0;j<3;j++)
        end[j]=fc_body_beam_end(start[j],fc_get_u32(model+0x1c+4*j));
    unsigned column=fc_random_primary()%3;
    fc_set_u32(PC_FLASH_UV,fc_get_u32(PC_FLASH_FRAMES+4*column));
    flash_strip(start,end);
}

/* The cooperative marker has a quadrilateral shaft and three triangles.
   Leave the unused vertex and colour slots intact. */
static void arrow_packets(const PackedPoint points[7],uint32_t intensity) {
    static const uint8_t vertices[4][4]={{0,1,2,3},{4,0,5},{5,0,1},{5,1,6}};
    uint32_t depth=fc_body_arrow_depth(points[0].z,points[1].z);
    uint32_t color=fc_body_arrow_color(intensity);
    for (unsigned face=0;face<4;face++) {
        unsigned count=face?3:4;
        uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
        fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
        fc_set_u32(packet,depth);
        fc_set_u8(packet+FC_DRAW_COMMAND,0x38+count);
        fc_set_u8(packet+FC_DRAW_BLEND,2);
        fc_set_u32(packet+FC_DRAW_COLOUR,color);
        for (unsigned i=0;i<count;i++) {
            PackedPoint point=points[vertices[face][i]];
            corner(packet,i,point.x,point.y);
        }
    }
}

static void marker(uint32_t actor,uint32_t player) {
    if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)<=1 ||
        fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)) return;
    uint32_t span=fc_get_u32(PC_PLAYER_SEPARATION);
    if ((int32_t)span<0x1a000) return;
    uint32_t intensity=(int32_t)((span-0x1a000u)<<8)/192;
    if (!intensity) return;
    uint32_t slot=(int8_t)fc_get_u8(player+PC_PLAYER_INDEX);
    uint32_t peer=fc_get_u32(PC_PLAYER_ACTORS+4-4*slot);
    uint32_t blend=fc_get_u32(player+PC_PLAYER_FORM_BLEND);
    uint32_t center[]={fc_get_u32(actor+PC_ACTOR_X),
                       fc_get_u32(actor+PC_ACTOR_Y)+fc_body_arrow_height(blend),
                       fc_get_u32(actor+PC_ACTOR_Z)};
    uint32_t dx=fc_get_u32(peer+PC_ACTOR_X)-center[0];
    uint32_t dz=fc_get_u32(peer+PC_ACTOR_Z)-center[2];
    uint32_t yaw=fc_heading(dz,dx,pc_bearing_knots());
    uint32_t pose[12],view[12],camera=fc_get_u32(PC_VIEW);
    fc_rotate_axes(pose,FC_ATTACHMENT_ROTATION,fc_shift_signed(yaw,12),0,0,pc_quarter_wave());
    camera_offset(camera,center,pose+9);
    fc_transform_points(fc_game_pointer(camera+PC_VIEW_MATRIX),pose,view,4);
    PackedPoint points[7];
    fc_model_batch(FC_MODEL_LOCAL,view,fc_game_pointer(PC_PLAYER_ARROW),points,7);
    if (fc_clip_point(points,0x400,FC_PACKED_VOLUME)!=FC_POINT_INSIDE) return;
    uint8_t masks[7];
    fc_project_points(points,masks,7);
    arrow_packets(points,intensity);
}

static void beacons(uint32_t model) {
    uint32_t animation=fc_get_u32(fc_get_u32(model)+8);
    uint32_t count=fc_get_u8(animation+12),phase=0;
    for (unsigned i=0;i<2;i++) {
        uint32_t level=fc_body_glow_level(count,fc_get_u8(animation+13),phase);
        fc_set_u8(PC_BEACON_COLOUR+2,0);
        fc_set_u8(PC_BEACON_COLOUR+3,0);
        fc_set_u8(PC_BEACON_COLOUR+1,level);
        uint32_t socket[3],relative[3],rotated[3];
        fc_model_socket(model,fc_get_u8(PC_BEACON_SOCKETS+i),socket);
        uint32_t camera=fc_get_u32(PC_VIEW);
        camera_offset(camera,socket,relative);
        fc_transform_point(fc_game_pointer(camera+PC_VIEW_MATRIX),relative,rotated);
        PackedPoint point=narrow(rotated);
        if (fc_clip_point(&point,0x400,FC_PACKED_CENTER)!=FC_POINT_INSIDE) continue;
        uint8_t mask;
        fc_project_points(&point,&mask,1);
        uint32_t first=fc_get_u32(FC_DRAW_CURSOR);
        fc_draw_glow(FC_GLOW_FAN,&point,fc_get_u32(PC_BEACON_COLOUR),
                     fc_get_u32(PC_BEACON_EDGE_COLOUR),4,64,512,0);
        if (fc_get_u32(FC_DRAW_CURSOR)>first)
            fc_light_emit(FC_LIGHT_BEACON,light_position(socket),0,fc_get_u32(fc_draw_colour(first,0)));
        /* Offset the second sample only after requesting the first fan. */
        phase+=count>>1;
    }
}

void fc_draw_player_proxy(uint32_t proxy) {
    uint32_t actor=fc_get_u32(proxy+PC_PROXY_OWNER);
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if ((int16_t)fc_get_u16(player+PC_PLAYER_RESPAWN)>0) return;

    int blinking=(int16_t)fc_get_u16(player+PC_PLAYER_BLINK)>0;
    uint32_t offset=blinking?(fc_get_u32(PC_MISSION_CLOCK)>>2)&63:fc_get_u8(actor+PC_ACTOR_V_SHIFT);
    fc_set_model_uv(fc_get_u8(actor+PC_ACTOR_U_SHIFT),offset);
    uint32_t blend=fc_get_u32(player+PC_PLAYER_FORM_BLEND);
    const void *attributes=fc_game_pointer(proxy+PC_ACTOR_FLAGS);
    fc_wide_model(actor+PC_ACTOR_MODEL,fc_game_pointer(actor+PC_ACTOR_FLAGS),fc_body_mesh_mask(blend,0));
    fc_wide_model(proxy+PC_ACTOR_MODEL,attributes,fc_body_mesh_mask(blend,1));
    fc_wide_model(player+PC_SHOT_PLAYER_MODEL,attributes,1);
    fc_wide_model(player+PC_SHOT_PLAYER_MODEL+PC_SHOT_PLAYER_MODEL_BYTES,attributes,1);
    fc_set_model_uv(0,0);
    fc_wide_model(player+PC_PLAYER_GUN_MODEL,attributes,1);
    marker(actor,player);
    beacons(player+PC_PLAYER_GUN_MODEL);
    muzzle(player);
}
