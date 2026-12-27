/* Travelling pulses split into four shaded quads. Electric strands can
   switch between paired quads and single clipped lines at each joint. */
#include "platform/rewrite_display_layout.h"
#include "effect_pass.h"
#include "record_pool.h"
#include "rewrite_ribbon_layout.h"
#include "rewrite_strand_layout.h"
#include "trail_projection.h"
#include "rendering/models/native_modelsvc.h"
#include "rendering/view/native_viewclip.h"
#include "rendering/view/scene_effects.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/scene.h"

enum { BEAM_RANGE=0x20000, BOLT_EDGE=0x4a2aac };

#ifdef FC_DESKTOP_PLAYER
/* Split-screen admission is wider than its visible window. Thin lines
   must also survive the HD scene's pixel rounding in both axes. */
static int beam_visible(uint32_t packet,unsigned count) {
    int width=fc_get_u8(PC_SPLIT)?1280:2560,margin=fc_scene_wide();
    unsigned outside=15;
    for (unsigned i=0;i<count;i++) {
        int x=(int16_t)fc_get_u16(fc_draw_x(packet,i)),y=(int16_t)fc_get_u16(fc_draw_y(packet,i));
        outside&=(x < -margin) | ((x>=width+margin)<<1) | ((y<0)<<2) | ((y>=1920)<<3);
    }
    if (outside) return 0;
    if (count==2)
        return (fc_get_u16(fc_draw_x(packet,0))>>2)!=(fc_get_u16(fc_draw_x(packet,1))>>2) &&
               (fc_get_u16(fc_draw_y(packet,0))>>2)!=(fc_get_u16(fc_draw_y(packet,1))>>2);
    return 1;
}

static struct fc_light_position midpoint(uint32_t start) {
    int32_t p[6];
    memcpy(p,fc_game_pointer(start),sizeof p);
    return (struct fc_light_position){((int64_t)p[0]+p[3])/2,((int64_t)p[1]+p[4])/2,
                                      ((int64_t)p[2]+p[5])/2};
}
#endif

static int near_eye(uint32_t point,const void *eye,uint32_t parent) {
    uint32_t delta[3];
    memcpy(delta,eye,sizeof delta);
    for (unsigned j=0;j<3;j++) {
        uint32_t origin=parent?fc_get_u32(parent+52+4*j):0;
        delta[j]=fc_get_u32(point+4*j)+origin-delta[j];
    }
    return (int32_t)fc_vector_length(delta)<BEAM_RANGE;
}

static uint32_t reserve(void) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    return packet;
}

static void vertex(uint32_t packet,unsigned index,uint32_t x,uint32_t y) {
    fc_set_u16(fc_draw_x(packet,index),x);
    fc_set_u16(fc_draw_y(packet,index),y);
}

typedef struct { uint32_t xy; int16_t depth; } BoltTip;
static int project_tip(uint32_t source,BoltTip *tip) {
    uint32_t camera=fc_get_u32(PC_VIEW),delta[3],view[3];
    for (unsigned i=0;i<3;i++)
        delta[i]=fc_get_u32(source+4*i)-fc_get_u32(camera+PC_VIEW_EYE+4*i);
    fc_transform_point(fc_game_pointer(camera+PC_VIEW_MATRIX),delta,view);
    int16_t packed[4]={0};
    for (unsigned i=0;i<3;i++) packed[i]=(int16_t)(view[i]>>4);
    uint8_t mask;
    fc_project_points(packed,&mask,1);
    if (mask!=FC_MODEL_INSIDE_BOTH) return 0;
    memcpy(&tip->xy,packed,sizeof tip->xy);
    tip->depth=packed[2];
    return 1;
}

static void bolt_half(uint32_t xy,const FcLineGeometry *line,int flip,uint32_t edge,uint32_t centre) {
    uint32_t x=xy&65535,y=xy>>16,mx=line->midpoint&65535,my=line->midpoint>>16;
    uint32_t dx=flip?0u-line->dy:line->dy,dy=flip?0u-line->dx:line->dx;
    uint32_t packet=reserve();
    vertex(packet,0,x,y);
    vertex(packet,1,x+dx,y+dy);
    vertex(packet,2,mx+dx,my+dy);
    vertex(packet,3,mx,my);
    fc_set_u32(fc_draw_colour(packet,0),edge);
    fc_set_u32(fc_draw_colour(packet,1),0);
    fc_set_u32(fc_draw_colour(packet,2),0);
    fc_set_u32(fc_draw_colour(packet,3),centre);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x5c);
    fc_set_u8(packet+FC_DRAW_FORMAT,7);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    fc_set_u32(packet,(int16_t)line->depth);
}

static void draw_bolt(uint32_t bolt,const void *eye) {
    if (!near_eye(bolt+16,eye,0) && !near_eye(bolt+28,eye,0)) return;
    BoltTip a,b;
    if (!project_tip(bolt+16,&a) || !project_tip(bolt+28,&b)) return;
    FcLineGeometry line=fc_line_geometry(a.xy,b.xy,a.depth,b.depth,(int16_t)fc_get_u16(bolt+68));
    uint32_t edge=fc_get_u32(BOLT_EDGE)&0xffffff00u,centre=fc_get_u32(bolt+64);
#ifdef FC_DESKTOP_PLAYER
    uint32_t first=fc_get_u32(FC_DRAW_CURSOR);
#endif
    for (unsigned end=0;end<2;end++)
        for (int flip=0;flip<2;flip++) bolt_half(end?b.xy:a.xy,&line,flip,edge,centre);
#ifdef FC_DESKTOP_PLAYER
    for (unsigned i=0;i<4;i++) if (beam_visible(first+i*FC_DRAW_PACKET_BYTES,4)) {
        fc_light_emit(FC_LIGHT_LASER,midpoint(bolt+16),0,centre);
        break;
    }
#endif
}

void fc_draw_bolts(const void *eye) {
    for (uint32_t bolt=fc_get_u32(PC_BOLT_POOL+PC_RECORD_ACTIVE);bolt;bolt=fc_get_u32(bolt+PC_RECORD_NEXT))
        draw_bolt(bolt,eye);
}

static void widths(uint32_t strand,unsigned count) {
    int16_t from=(int16_t)fc_get_u16(fc_get_u32(strand+PC_STRAND_HEAD)+PC_STRAND_ENDPOINT_RADIUS);
    int16_t to=(int16_t)fc_get_u16(fc_get_u32(strand+PC_STRAND_TAIL)+PC_STRAND_ENDPOINT_RADIUS);
    uint32_t step=fc_strand_width_step(from,to,count),radius=(uint32_t)from<<4;
    for (unsigned i=0;i<count;i++) {
        unsigned previous=i?i-1:0,next=i+1<count?i+1:i;
        /* The first joint of a zero-length strand still samples slot 1. */
        if (!i) next=1;
        uint8_t clip=fc_get_u8(PC_TRAIL_CLIP+i)|fc_get_u8(PC_TRAIL_CLIP+previous)|
                     fc_get_u8(PC_TRAIL_CLIP+next);
        if (!(clip&1)) fc_trail_joint(i,previous,next,radius);
        radius+=step;
        if ((int32_t)radius<0) radius=0;
    }
}

static void strand_light(uint32_t strand,uint32_t start,uint32_t packet,unsigned vertices) {
#ifdef FC_DESKTOP_PLAYER
    uint16_t flags=fc_get_u16(strand+PC_STRAND_FLAGS);
    if ((flags&(FC_STRAND_RETIRE_WHEN_EMPTY|FC_STRAND_PERIODIC|FC_STRAND_ATTACHED))!=
        FC_STRAND_RETIRE_WHEN_EMPTY || !fc_get_u16(strand+PC_STRAND_MOTION)) return;
    uint32_t head=fc_get_u32(strand+PC_STRAND_HEAD),tail=fc_get_u32(strand+PC_STRAND_TAIL);
    if (!head || !tail || !!fc_get_u32(head)!=!!fc_get_u32(tail) || !beam_visible(packet,vertices)) return;
    fc_light_emit(FC_LIGHT_ELECTRIC,midpoint(start),0,fc_get_u32(fc_draw_colour(packet,0)));
#else
    (void)strand; (void)start; (void)packet; (void)vertices;
#endif
}

static void thin_stroke(uint32_t strand,uint32_t row,unsigned index,int16_t depth) {
    uint32_t point=fc_trail_point(index);
    FcClipPoint a,b;
    memcpy(&a,fc_game_pointer(point),sizeof a);
    memcpy(&b,fc_game_pointer(point+PC_POINT_BYTES),sizeof b);
    /* Extend along the dominant axis, choosing vertical on ties. The
       clipped first point stays in the projection list even on rejection. */
    if ((int32_t)fc_get_u32(PC_DISPLAY_RENDERER)<=0) {
        int dx=(int16_t)(b.x-a.x),dy=(int16_t)(b.y-a.y);
        if ((dx<0?-dx:dx)>(dy<0?-dy:dy)) a.x+=dx<0?-1:1;
        else a.y+=dy<0?-1:1;
    }
    int visible=fc_clip_line(&a,&b,fc_get_u8(PC_SPLIT));
    memcpy(fc_game_pointer(point),&a,sizeof a);
    if (!visible) return;
    uint32_t packet=reserve();
    fc_set_u32(packet,depth);
    fc_set_u8(packet+FC_DRAW_COMMAND,0x32);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    vertex(packet,0,a.x,a.y);
    vertex(packet,1,b.x,b.y);
    fc_set_u8(packet+FC_DRAW_COLOUR,0);
    for (unsigned i=0;i<3;i++) fc_set_u8(packet+FC_DRAW_COLOUR+1+i,fc_get_u8(row+PC_STRAND_ROW_RGB+i));
    strand_light(strand,fc_get_u32(row+PC_STRAND_ROW_POINTS)+12*index,packet,2);
}

static int corner(uint32_t packet,unsigned vertex_index,unsigned sample,int side) {
    uint32_t point=fc_trail_point(sample);
    int16_t x=fc_get_u16(point)+side*fc_get_u16(PC_TRAIL_X+2*sample);
    int16_t y=fc_get_u16(point+2)+side*fc_get_u16(PC_TRAIL_Y+2*sample);
    vertex(packet,vertex_index,x,y);
    return x<2560 && y<1920;
}

/* The halves have opposite winding. The visibility test uses the full
   display width even for a split view. A rejected packet leaves its XY
   fields in place for the next producer. */
static void thick_stroke(uint32_t strand,uint32_t row,unsigned index,int16_t depth,int plus) {
    uint32_t packet=reserve();
    int visible=corner(packet,0,index,0);
    if (plus) {
        visible|=corner(packet,1,index+1,0);
        visible|=corner(packet,2,index+1,1);
        visible|=corner(packet,3,index,1);
    } else {
        visible|=corner(packet,1,index,-1);
        visible|=corner(packet,2,index+1,-1);
        visible|=corner(packet,3,index+1,0);
    }
    if (!visible) {
        fc_set_u32(FC_DRAW_CURSOR,packet);
        return;
    }
    fc_set_u8(packet+FC_DRAW_COMMAND,0x5c);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    fc_set_u8(packet+FC_DRAW_COLOUR,0);
    for (unsigned i=0;i<4;i++) {
        int lit=i==0 || i==(plus?1u:3u);
        for (unsigned j=0;j<3;j++)
            fc_set_u8(fc_draw_colour(packet,i)+1+j,lit?fc_get_u8(row+PC_STRAND_ROW_RGB+j):0);
    }
    fc_set_u32(packet,depth);
    strand_light(strand,fc_get_u32(row+PC_STRAND_ROW_POINTS)+12*index,packet,4);
}

static void draw_row(uint32_t strand,uint32_t row,const void *eye) {
    int16_t segments=(int16_t)fc_get_u16(row+PC_STRAND_ROW_SEGMENTS);
    if (segments<0) return;
    uint32_t points=fc_get_u32(row+PC_STRAND_ROW_POINTS);
    int local=(fc_get_u8(strand+PC_STRAND_FLAGS)&FC_STRAND_ATTACHED)!=0;
    uint32_t parent=local?fc_get_u32(fc_get_u32(strand+PC_STRAND_HEAD)):0;
    if (!near_eye(points,eye,parent) && !near_eye(points+12*segments,eye,parent)) return;
    uint32_t camera=fc_get_u32(PC_VIEW);
    unsigned count=segments+1;
    for (unsigned i=0;i<count;i++) for (unsigned j=0;j<3;j++) {
        uint32_t origin=local?0:fc_get_u32(camera+PC_VIEW_EYE+4*j);
        uint32_t position=fc_get_u32(points+12*i+4*j)-origin;
        fc_set_u16(fc_trail_point(i)+2*j,fc_shift_signed(position,4));
    }
    fc_project_trail(camera,parent+4,local,count);
    widths(strand,count);
    for (unsigned i=0;i+1<count;i++) {
        if ((fc_get_u8(PC_TRAIL_CLIP+i)|fc_get_u8(PC_TRAIL_CLIP+i+1))&1) continue;
        int16_t a=(int16_t)fc_get_u16(fc_trail_point(i)+PC_POINT_Z);
        int16_t b=(int16_t)fc_get_u16(fc_trail_point(i+1)+PC_POINT_Z);
        int16_t depth=(int16_t)(fc_shift_signed((uint32_t)(a+b),1)-256);
        if (fc_get_u16(PC_TRAIL_X+2*i) || fc_get_u16(PC_TRAIL_Y+2*i)) {
            thick_stroke(strand,row,i,depth,0);
            thick_stroke(strand,row,i,depth,1);
        } else thin_stroke(strand,row,i,depth);
    }
}

void fc_draw_strands(const void *eye) {
    for (uint32_t strand=fc_get_u32(PC_STRANDS);strand;strand=fc_get_u32(strand+PC_STRAND_NEXT)) {
        if (!fc_get_u32(strand+PC_STRAND_HEAD) && !fc_get_u32(strand+PC_STRAND_TAIL)) {
            fc_draw_strokes(strand,eye);
            continue;
        }
        if (fc_get_u16(strand+PC_STRAND_FLAGS)&FC_STRAND_HIDDEN) continue;
        int16_t rows=(int16_t)fc_get_u16(strand+PC_STRAND_ROW_COUNT);
        for (int i=0;i<rows;i++) draw_row(strand,fc_get_u32(strand+PC_STRAND_ROWS)+i*PC_STRAND_ROW_BYTES,eye);
    }
}
