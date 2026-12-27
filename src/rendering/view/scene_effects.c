/* Project the camera's directional lamp, actor shadows and thin strands. */
#include "rendering/models/rewrite_model_layout.h"
#include "platform/rewrite_display_layout.h"
#include "scene_effects.h"
#include "math/transform_layout.h"
#include "native_viewclip.h"
#include "native_projectsvc.h"
#include "project_points.h"
#include "rewrite_view_layout.h"
#include "gameplay/physics/floor.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "rendering/effects/native_strand.h"
#include "rendering/effects/rewrite_strand_layout.h"
#include "rendering/models/native_packed.h"
#include "rendering/opengl/shadow.h"
#include "rendering/rewrite_draw_layout.h"

void fc_transform_lamp(void) {
    uint32_t camera=fc_get_u32(PC_VIEW);
    fc_transform_point(fc_game_pointer(camera+PC_VIEW_MATRIX),
                       fc_game_pointer(PC_LAMP_DIRECTION),fc_game_pointer(MODEL_BASE_LIGHT));
}

typedef struct { int16_t x,y,z,pad; } PackedPoint;

static PackedPoint relative_point(uint32_t camera,uint32_t x,uint32_t y,uint32_t z) {
    uint32_t eye=camera+PC_VIEW_EYE;
    return (PackedPoint){
        (int16_t)fc_shift_signed(x-fc_get_u32(eye),4),
        (int16_t)fc_shift_signed(y-fc_get_u32(eye+4),4),
        (int16_t)fc_shift_signed(z-fc_get_u32(eye+8),4),0
    };
}

static void project(uint32_t camera,PackedPoint *points,uint8_t *masks,unsigned count) {
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(camera+PC_VIEW_MATRIX),points,points,count);
    fc_project_points(points,masks,count);
}

static uint32_t reserve_packet(void) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    return packet;
}

static uint32_t coordinates(PackedPoint p) {
    return (uint16_t)p.x|((uint32_t)(uint16_t)p.y<<16);
}

/* A strand can be visible even when its first endpoint is out of range. */
static int close_to_eye(uint32_t point,const uint32_t eye[3]) {
    uint32_t delta[3];
    for (unsigned j=0;j<3;j++) delta[j]=fc_get_u32(point+4*j)-eye[j];
    return (int32_t)fc_vector_length(delta)<0x20000;
}

/* Software drawing nudges the first endpoint one unit toward the
   second along the longer axis. Ties advance Y, even at zero length. */
static void nudge(PackedPoint *p,const PackedPoint *next) {
    int dx=(int16_t)(next->x-p->x),dy=(int16_t)(next->y-p->y);
    if ((dx<0?-dx:dx)>(dy<0?-dy:dy)) p->x+=dx<0?-1:1;
    else p->y+=dy<0?-1:1;
}

enum { STROKE_BATCH=100 };

static void stroke_batch(uint32_t row,uint32_t source,int segments) {
    uint32_t camera=fc_get_u32(PC_VIEW);
    PackedPoint points[STROKE_BATCH];
    uint8_t masks[STROKE_BATCH];
    for (int i=0;i<=segments;i++) {
        uint32_t p=source+12*i;
        points[i]=relative_point(camera,fc_get_u32(p),fc_get_u32(p+4),fc_get_u32(p+8));
    }
    project(camera,points,masks,segments+1);
    for (int i=0;i<segments;i++) {
        if ((masks[i]|masks[i+1])&1) continue;
        PackedPoint from=points[i],to=points[i+1];
        if ((int32_t)fc_get_u32(PC_DISPLAY_RENDERER)<=0) nudge(&from,&to);
        if (!fc_clip_packed_line(&from,&to,fc_get_u8(PC_SPLIT))) continue;
        uint32_t packet=reserve_packet();
        fc_set_u32(packet,(uint32_t)from.z);
        fc_set_u8(packet+FC_DRAW_COMMAND,0x32);
        fc_set_u8(packet+FC_DRAW_BLEND,2);
        fc_set_u32(fc_draw_x(packet,0),coordinates(from));
        fc_set_u32(fc_draw_x(packet,1),coordinates(to));
        fc_set_u32(packet+FC_DRAW_COLOUR,fc_get_u32(row+PC_STRAND_ROW_RGB)<<8);
    }
}

static void stroke_row(uint32_t row,const uint32_t eye[3]) {
    int segments=(int16_t)fc_get_u16(row+PC_STRAND_ROW_SEGMENTS);
    if (segments<0) return;
    uint32_t source=fc_get_u32(row+PC_STRAND_ROW_POINTS);
    if (!close_to_eye(source,eye) && !close_to_eye(source+12*segments,eye)) return;
    /* Share the endpoint at each boundary when projecting a long row. */
    while (segments>=STROKE_BATCH) {
        stroke_batch(row,source,STROKE_BATCH-1);
        source+=12*(STROKE_BATCH-1);
        segments-=STROKE_BATCH-1;
    }
    stroke_batch(row,source,segments);
}

void fc_draw_strokes(uint32_t strand,const void *eye) {
    if (fc_get_u16(strand+PC_STRAND_FLAGS)&FC_STRAND_HIDDEN) return;
    int rows=(int16_t)fc_get_u16(strand+PC_STRAND_ROW_COUNT);
    if (rows<=0) return;
    uint32_t origin[3];
    memcpy(origin,eye,sizeof origin);
    uint32_t row=fc_get_u32(strand+PC_STRAND_ROWS);
    for (int i=0;i<rows;i++,row+=PC_STRAND_ROW_BYTES) stroke_row(row,origin);
}

/* Two triangles for each edge of the shadow. Both use the same
   expanded midpoint and retain the original depth bias. */
static void shadow_fan(const PackedPoint points[5],uint32_t intensity) {
    PackedPoint center=points[4];
    uint32_t shade=intensity*0x01010100u|255;
    for (unsigned i=0;i<4;i++) {
        PackedPoint a=points[i],b=points[(i+1)&3];
        PackedPoint joint={
            (int16_t)fc_projection_arc(center.x,a.x,b.x),
            (int16_t)fc_projection_arc(center.y,a.y,b.y),
            (int16_t)fc_shift_signed((uint32_t)(a.z+b.z),1),0
        };
        for (unsigned second=0;second<2;second++) {
            uint32_t packet=reserve_packet();
            fc_set_u8(packet+FC_DRAW_COMMAND,0x5b);
            fc_set_u8(packet+FC_DRAW_BLEND,3);
            fc_set_u32(fc_draw_colour(packet,0),shade);
            fc_set_u32(fc_draw_colour(packet,1),255);
            fc_set_u32(fc_draw_colour(packet,2),255);
            fc_set_u8(packet+FC_DRAW_FORMAT,7);
            fc_set_u32(fc_draw_x(packet,0),coordinates(center));
            fc_set_u32(fc_draw_x(packet,1),coordinates(second?joint:a));
            fc_set_u32(fc_draw_x(packet,2),coordinates(second?b:joint));
            fc_set_u32(packet,fc_projection_shadow_key(center.z,second?b.z:a.z,joint.z));
        }
    }
}

void fc_cast_model_shadow(uint32_t model) {
    uint32_t support=0;
    uint32_t floor=fc_floor_height(fc_game_pointer(model+40),NULL,NULL,
                                   fc_get_u8(model+74)&32?&support:NULL);
    int16_t height=(int16_t)fc_shift_signed(fc_get_u32(model+44)-floor,4);
    if (height<-16) return;
    uint32_t strength=(int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0?96:64;
    uint32_t half=fc_shift_signed((uint32_t)height,1);
    uint32_t intensity=strength-fc_shift_signed(half*strength,11);
    if ((int32_t)intensity<0) return;

    uint32_t frame=(int16_t)fc_get_u16(model+72);
    uint32_t box=fc_get_u32(fc_get_u32(model)+52)+16*frame;
    int x=(int16_t)fc_get_u16(box+8),z=(int16_t)fc_get_u16(box+12);
    int dx=(int16_t)fc_get_u16(box+14),dz=(int16_t)fc_get_u16(box+18);
    dx+=dx/4;
    dz+=dz/4;
    PackedPoint points[]={
        {x-dx,0,z,0},{x,0,z-dz,0},{x+dx,0,z,0},{x,0,z+dz,0},{x,0,z,0}
    };
    uint32_t world[5][3];
    fc_model_batch(FC_MODEL_WORLD,fc_game_pointer(model+4),points,world,5);
    uint32_t camera=fc_get_u32(PC_VIEW);
    for (unsigned i=0;i<5;i++)
        points[i]=relative_point(camera,world[i][0],floor,world[i][2]);
    uint8_t masks[5];
    project(camera,points,masks,5);
    if ((masks[0]|masks[1]|masks[2]|masks[3])!=192) return;
    fc_shadow_cast(model,world,floor,support,intensity);
    shadow_fan(points,intensity);
}
