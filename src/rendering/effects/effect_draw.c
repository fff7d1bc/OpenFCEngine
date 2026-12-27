/* All producers in one viewport use the same eye. Bucket heads are
   live and sampled only as their pass begins. */
#include "effect_pass.h"
#include "effect_pose.h"
#include "effect_request.h"
#include "native_cloud.h"
#include "rewrite_cloud_layout.h"
#include "ribbon.h"
#include "ring.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "rendering/models/glow.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/native_packed.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/wide.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/scene_effects.h"

enum {
    DRAW_RANGE=0x20000,
    GLOW_CORE=120, GLOW_EDGE=124, GLOW_FLAGS=140, GLOW_CAP=142, GLOW_STEP=143, GLOW_ANGLE=144
};

static int in_range(uint32_t position,const uint32_t eye[3],uint32_t radius) {
    uint32_t delta[3];
    for (unsigned i=0;i<3;i++) delta[i]=fc_get_u32(position+4*i)-eye[i];
    return (int32_t)(fc_vector_length(delta)-radius)<DRAW_RANGE;
}

static void camera_position(uint32_t camera,uint32_t position,uint32_t out[3]) {
    uint32_t delta[3];
    for (unsigned i=0;i<3;i++)
        delta[i]=fc_get_u32(position+4*i)-fc_get_u32(camera+PC_VIEW_EYE+4*i);
    fc_transform_point(fc_game_pointer(camera+PC_VIEW_MATRIX),delta,out);
}

static void draw_models(const uint32_t eye[3]) {
    uint32_t attributes=0;
    for (uint32_t link=fc_get_u32(PC_FX_ATTACHMENTS);link;link=fc_get_u32(link)) {
        uint32_t model=fc_get_u32(link+PC_FX_LINK_SOURCE);
        if (!model || !(fc_get_u8(link+PC_FX_LINK_FLAGS)&2)) continue;
        if (!in_range(model+40,eye,fc_get_u32(model+64))) continue;
        uint8_t u=fc_get_u8(link+PC_FX_LINK_U_SHIFT),v=fc_get_u8(link+PC_FX_LINK_V_SHIFT);
        if (u || v) fc_set_model_uv(u,v);
        fc_wide_model(model,&attributes,fc_get_u8(link+PC_FX_LINK_GROUPS));
        /* The model pass can change an override or replace the source. */
        if (fc_get_u8(link+PC_FX_LINK_U_SHIFT) || fc_get_u8(link+PC_FX_LINK_V_SHIFT))
            fc_set_model_uv(0,0);
        model=fc_get_u32(link+PC_FX_LINK_SOURCE);
        if (fc_get_u8(model+PC_SHAPE_DRAW_FLAGS)&16) fc_cast_model_shadow(model);
    }
}

static void draw_cell(uint32_t cloud,uint32_t cell,uint8_t flag,const uint32_t view[12]) {
    FcProjectedPoint point={0};
    uint8_t mask;
    fc_model_batch(FC_MODEL_LOCAL,view,fc_game_pointer(cell+PC_CELL_X),&point,1);
    fc_project_points(&point,&mask,1);
    /* Stock cloud acceptance uses the full width in split view too.
       Only horizontal misses can enter the extra display margin. */
    if ((uint16_t)point.x>=2560) {
#ifdef FC_DESKTOP_PLAYER
        fc_wide_cloud(cloud,cell,&point,flag);
#endif
        return;
    }
    if ((uint16_t)point.y>=1920 || point.z<=256) return;
    unsigned size=fc_cloud_size(fc_get_u16(cell+PC_CELL_AGE_SIZE));
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    fc_set_u8(packet+FC_DRAW_BLEND,fc_cloud_blend(fc_get_u8(cloud+PC_CLOUD_DRAW)));
    fc_set_u8(packet+FC_DRAW_COMMAND,flag|0x35);
    fc_set_u16(fc_draw_x(packet,1),size);
    fc_set_u16(fc_draw_y(packet,1),size);
    fc_set_u8(packet+FC_DRAW_COLOUR+1,fc_get_u8(cell+PC_CELL_RED));
    fc_set_u8(packet+FC_DRAW_COLOUR+2,fc_get_u8(cell+PC_CELL_GREEN));
    fc_set_u8(packet+FC_DRAW_COLOUR+3,fc_get_u8(cell+PC_CELL_BLUE));
    fc_set_u16(fc_draw_x(packet,0),point.x/4);
    fc_set_u16(fc_draw_y(packet,0),point.y/4);
    fc_set_u32(packet,point.z-256);
}

static void draw_clouds(const uint32_t eye[3]) {
    uint32_t cloud=fc_get_u32(pc_fx_bucket(FC_BUCKET_CLOUD));
    for (;cloud;cloud=fc_get_u32(cloud+PC_FX_NEXT)) {
        if (fc_get_u8(cloud+PC_FX_FLAGS)&FC_FX_DEFER) continue;
        uint8_t flag=fc_get_u8(cloud+PC_CLOUD_DRAW)&8;
        uint32_t cell=fc_get_u32(cloud+PC_CLOUD_ACTIVE);
        int attached=fc_get_u8(cloud+PC_FX_POLICY_HIGH)&1;
        uint32_t pose=attached?fc_effect_source_pose(cloud):0;
        uint32_t origin=attached?pose+36:cloud+40;
        if (!in_range(origin,eye,0)) continue;
        uint32_t camera=fc_get_u32(PC_VIEW),view[12];
        const void *basis=fc_game_pointer(camera+PC_VIEW_MATRIX);
        if (attached) fc_transform_points(basis,fc_game_pointer(pose),view,3);
        else memcpy(view,basis,9*sizeof *view);
        camera_position(camera,origin,view+9);
        for (;cell;cell=fc_get_u32(cell+PC_CELL_NEXT)) draw_cell(cloud,cell,flag,view);
    }
}

#ifdef FC_DESKTOP_PLAYER
static void glow_light(enum fc_light_kind kind,uint32_t owner,uint32_t pose,uint32_t first) {
    int radius=(int16_t)fc_get_u16(owner+PC_FX_WIDTH)*16;
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t actor=link && !fc_get_u8(link+PC_FX_LINK_KIND)?fc_get_u32(link+PC_FX_LINK_OWNER):0;
    int shell=actor && fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_SPLIT;
    uint32_t colour=fc_light_fan_color(fc_get_u32(fc_draw_colour(first,0)),
                                       fc_get_u32(fc_draw_colour(first,1)),shell);
    struct fc_light_position position={(int32_t)fc_get_u32(pose+36),(int32_t)fc_get_u32(pose+40),
                                       (int32_t)fc_get_u32(pose+44)};
    fc_light_emit(kind,position,radius,colour);
}
#endif

static void draw_glow(uint32_t owner,const uint32_t eye[3]) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t model=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    uint32_t pose=fc_effect_anchor(model,fc_get_u16(owner+PC_FX_POLICY),0,link,owner+PC_FX_POSE);
    uint32_t width=(uint32_t)(int16_t)fc_get_u16(owner+PC_FX_WIDTH);
    uint32_t radius=width<<4;
    if (!in_range(pose+36,eye,radius)) return;
    uint32_t view[3];
    camera_position(fc_get_u32(PC_VIEW),pose+36,view);
    FcProjectedPoint point={(int16_t)(view[0]>>4),(int16_t)(view[1]>>4),(int16_t)(view[2]>>4),0};
    enum FcPointClip clip=fc_clip_point(&point,radius,FC_PACKED_CENTER);
#ifdef FC_DESKTOP_PLAYER
    if (clip==FC_POINT_OUTSIDE) {
        uint32_t first=fc_wide_glow(owner,&point);
        if (first) glow_light(FC_LIGHT_WIDE_GLOW,owner,pose,first);
    }
#endif
    if (clip!=FC_POINT_INSIDE) return;
    uint8_t mask;
    fc_project_points(&point,&mask,1);
    unsigned flags=fc_get_u16(owner+GLOW_FLAGS);
    int star=(flags&6)==4;
    uint32_t phase=0;
    if (flags&6) phase=((uint32_t)(int16_t)fc_get_u16(owner+GLOW_ANGLE)<<8)|fc_get_u8(owner+GLOW_STEP);
#ifdef FC_DESKTOP_PLAYER
    uint32_t first=fc_get_u32(FC_DRAW_CURSOR);
#endif
    fc_draw_glow(star?FC_GLOW_STAR:FC_GLOW_FAN,&point,fc_get_u32(owner+GLOW_CORE),
                 fc_get_u32(owner+GLOW_EDGE),fc_get_u8(owner+GLOW_CAP),width,512,phase);
#ifdef FC_DESKTOP_PLAYER
    uint32_t end=fc_get_u32(FC_DRAW_CURSOR);
    if (!star && end>first) {
        fc_wide_flash_depth(first,end,owner,point.z);
        glow_light(FC_LIGHT_GLOW,owner,pose,first);
    }
#endif
}

void fc_draw_effects(unsigned slot) {
    uint32_t eye[3],guide=fc_get_u32(PC_ACTIVATION_CENTER);
    if (guide) memcpy(eye,fc_game_pointer(guide+PC_ACTOR_X),sizeof eye);
    else fc_effect_center(slot,eye);
    fc_draw_strands(eye);
    fc_draw_bolts(eye);
    fc_draw_area_pulses();
    draw_models(eye);
    fc_draw_fragments(fc_get_u32(pc_fx_bucket(FC_BUCKET_PIECES)),eye);
    fc_draw_rings(fc_get_u32(pc_fx_bucket(FC_BUCKET_RING)),eye);
    draw_clouds(eye);
    for (uint32_t glow=fc_get_u32(pc_fx_bucket(FC_BUCKET_GLOW));glow;glow=fc_get_u32(glow+PC_FX_NEXT))
        if (!(fc_get_u8(glow+PC_FX_FLAGS)&FC_FX_DEFER)) draw_glow(glow,eye);
    fc_draw_ribbons(fc_get_u32(pc_fx_bucket(FC_BUCKET_RIBBON)),eye);
}
