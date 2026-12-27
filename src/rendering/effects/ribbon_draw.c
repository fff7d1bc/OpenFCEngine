/* A live trail has a synthetic tip before the first leaf. A draining
   trail starts at the leaf itself. Keep both passes in the same order. */
#include "ribbon_internal.h"
#include "native_effectsvc.h"
#include "native_strand.h"
#include "rewrite_sprite_layout.h"
#include "trail_projection.h"
#include "rendering/models/native_modelsvc.h"
#include "rendering/models/native_packed.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/project_points.h"
#include "rendering/view/rewrite_view_layout.h"

enum { TRAIL_TIP=0x4a2c08, TRAIL_SKIP_RANGE=1, TRAIL_RANGE=0x20000 };

static int in_range(uint32_t pose,const void *eye) {
    uint32_t delta[3];
    memcpy(delta,eye,sizeof delta);
    for (unsigned j=0;j<3;j++)
        delta[j]=fc_get_u32(pose+PC_RIBBON_ORIGIN+4*j)-delta[j];
    return (int32_t)fc_vector_length(delta)<TRAIL_RANGE;
}

static void pack(unsigned index,const uint32_t world[3],uint32_t camera,int local) {
    for (unsigned j=0;j<3;j++) {
        uint32_t origin=local?0:fc_get_u32(camera+PC_VIEW_EYE+4*j);
        fc_set_u16(fc_trail_point(index)+2*j,fc_ribbon_packed(world[j],origin));
    }
}

/* The joint needs both neighboring points. A rejected joint leaves the
   old offset in place, even if a segment on one side will be drawn. */
static void widths(uint32_t sample,unsigned count) {
    for (unsigned i=0;i<count;i++,sample=fc_get_u32(sample+PC_LEAF_NEXT)) {
        unsigned previous=i?i-1:0,next=i+1<count?i+1:i;
        unsigned clip=fc_get_u8(PC_TRAIL_CLIP+i)|fc_get_u8(PC_TRAIL_CLIP+previous)|
                      fc_get_u8(PC_TRAIL_CLIP+next);
        if (!fc_ribbon_clip(clip)) continue;
        uint32_t radius=(int16_t)fc_get_u16(sample+PC_LEAF_RADIUS);
        fc_trail_joint(i,previous,next,radius<<4);
    }
}

static void texture(uint32_t packet,uint32_t material) {
    uint32_t id=fc_get_u32(material+PC_RIBBON_SHEET);
    uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(id));
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(sheet+PC_SPRITE_SHEET_PALETTE)+FC_MODEL_RGB_PALETTE);
    fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(sheet+PC_SPRITE_SHEET_FORMAT)>>16)&15);
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(sheet+PC_SPRITE_SHEET_PIXELS));
    fc_set_u8(packet+FC_DRAW_SLOT,id);
    for (unsigned axis=0;axis<2;axis++) {
        unsigned start=fc_get_u8(material+(axis?PC_RIBBON_V:PC_RIBBON_U));
        unsigned size=fc_get_u8(material+(axis?PC_RIBBON_V_SIZE:PC_RIBBON_U_SIZE));
        unsigned end=fc_ribbon_uv(start,size);
        fc_set_u8(fc_draw_uv(packet,axis?1:3)+axis,start);
        fc_set_u8(fc_draw_uv(packet,0)+axis,start);
        fc_set_u8(fc_draw_uv(packet,2+axis)+axis,end);
        fc_set_u8(fc_draw_uv(packet,1+axis)+axis,end);
    }
}

static void colour(uint32_t packet,unsigned vertex,uint32_t leaf) {
    uint32_t dest=fc_draw_colour(packet,vertex)+1;
    for (unsigned i=0;i<3;i++)
        fc_set_u8(dest+i,leaf?fc_get_u8(leaf+PC_LEAF_RED+i):0);
}

static int vertices(uint32_t packet,unsigned index,enum FcRibbonFace face) {
    int visible=0;
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    for (unsigned i=0;i<4;i++) {
        unsigned sample=index+i/2;
        uint32_t p=fc_trail_point(sample);
        int side=fc_ribbon_side(face,i);
        int16_t x=fc_get_u16(p)+side*fc_get_u16(PC_TRAIL_X+2*sample);
        int16_t y=fc_get_u16(p+2)+side*fc_get_u16(PC_TRAIL_Y+2*sample);
        fc_set_u16(fc_draw_x(packet,i),x);
        fc_set_u16(fc_draw_y(packet,i),y);
        if (fc_ribbon_visible_x(x) && fc_ribbon_visible_y(y)) visible=1;
    }
    if (!visible) fc_set_u32(FC_DRAW_CURSOR,packet);
    return visible;
}

static void quad(uint32_t packet,uint32_t material,uint32_t sample,uint32_t next,uint32_t depth) {
    fc_set_u8(packet+FC_DRAW_COMMAND,0x5c|FC_MODEL_TEXTURED);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    texture(packet,material);
    colour(packet,0,sample);
    colour(packet,1,sample);
    colour(packet,2,next);
    colour(packet,3,next);
    fc_set_u32(packet,depth);
    fc_set_u8(packet+FC_DRAW_COLOUR,0);
}

/* The center line is colored and both outer edges are black. Only a
   visible positive half starts the second packet. Keep the leading
   colour byte on the first half if the second half is rejected. */
static void split(uint32_t first,unsigned index,uint32_t sample,uint32_t next,uint32_t depth) {
    fc_set_u8(first+FC_DRAW_COMMAND,0x5c);
    fc_set_u8(first+FC_DRAW_BLEND,2);
    colour(first,0,0);
    colour(first,1,sample);
    colour(first,2,next);
    colour(first,3,0);
    fc_set_u32(first,depth);

    uint32_t second=fc_get_u32(FC_DRAW_CURSOR);
    if (!vertices(second,index,FC_RIBBON_NEGATIVE)) return;
    fc_set_u8(second+FC_DRAW_COMMAND,0x5c);
    fc_set_u8(second+FC_DRAW_BLEND,2);
    colour(second,0,sample);
    colour(second,1,0);
    colour(second,2,0);
    colour(second,3,next);
    fc_set_u8(second+FC_DRAW_COLOUR,0);
    fc_set_u32(second,depth);
    fc_set_u8(first+FC_DRAW_COLOUR,0);
}

static void segments(uint32_t owner,uint32_t sample,unsigned count,const uint32_t tip[3]) {
    uint16_t flags=fc_get_u16(owner+PC_RIBBON_FLAGS);
    enum FcRibbonMaterial style=fc_ribbon_material(flags,(int8_t)fc_get_u8(owner+PC_RIBBON_TEXTURE));
    for (unsigned i=0;i+1<count;i++,sample=fc_get_u32(sample+PC_LEAF_NEXT)) {
        uint8_t bits=fc_get_u8(PC_TRAIL_CLIP+i)|fc_get_u8(PC_TRAIL_CLIP+i+1);
        if (!fc_ribbon_clip(bits)) continue;
        uint32_t next=fc_get_u32(sample+PC_LEAF_NEXT);
        int16_t a=(int16_t)fc_get_u16(fc_trail_point(i)+PC_POINT_Z);
        int16_t b=(int16_t)fc_get_u16(fc_trail_point(i+1)+PC_POINT_Z);
        uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
        uint32_t depth=fc_ribbon_packet_depth(fc_ribbon_depth(a,b));
        if (style==FC_RIBBON_UNTEXTURED) {
            if (vertices(packet,i,FC_RIBBON_POSITIVE)) split(packet,i,sample,next,depth);
        } else {
            int8_t frame=style==FC_RIBBON_ANIMATED?(int8_t)fc_get_u8((next?next:sample)+PC_LEAF_FRAME):(int)style;
            if (vertices(packet,i,FC_RIBBON_FULL))
                quad(packet,pc_ribbon_material(frame),sample,next,depth);
        }
        if (sample==TRAIL_TIP && fc_get_u32(FC_DRAW_CURSOR)>packet) {
            struct fc_light_position position={(int32_t)tip[0],(int32_t)tip[1],(int32_t)tip[2]};
            fc_light_trail(owner,position,fc_get_u32(fc_draw_colour(packet,1))&0xffffff00u,packet);
        }
    }
}

static void draw(uint32_t owner,const void *eye) {
    uint32_t leaf=fc_get_u32(owner+PC_RIBBON_FIRST_LEAF);
    if (!leaf) return;
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    uint16_t policy=fc_get_u16(owner+PC_FX_POLICY);
    uint32_t anchor=fc_effect_anchor(source,policy,1,link,owner+PC_FX_POSE);
    uint32_t pose=fc_effect_source_pose(owner);
    if (!(fc_get_u8(owner+PC_FX_MODE)&TRAIL_SKIP_RANGE) && !in_range(pose?pose:anchor,eye)) return;

    int local=policy&RIBBON_LOCAL_POLICY;
    uint32_t camera=fc_get_u32(PC_VIEW),tip[3]={0},first=leaf;
    unsigned count=0;
    if (!(fc_get_u16(owner+PC_RIBBON_FLAGS)&FC_RIBBON_NO_EMISSION)) {
        first=TRAIL_TIP;
        fc_set_u16(first+PC_LEAF_RADIUS,fc_get_u16(owner+PC_FX_WIDTH));
        for (unsigned c=0;c<3;c++)
            fc_set_u8(first+PC_LEAF_RED+c,fc_get_u8(pc_ribbon_color(owner,0,c)));
        fc_set_u32(first+PC_LEAF_NEXT,leaf);
        ribbon_tip(owner,fc_game_pointer(pose),tip);
        pack(count++,tip,camera,local);
    }
    for (;leaf;leaf=fc_get_u32(leaf+PC_LEAF_NEXT)) {
        if (fc_get_u8(leaf+PC_LEAF_FLAGS)&FC_LEAF_MARKED) break;
        pack(count++,fc_game_pointer(leaf+PC_LEAF_X),camera,local);
    }
    if (count<2) return;
    fc_project_trail(camera,pose,local,count);
    widths(first,count);
    segments(owner,first,count,tip);
}

void fc_draw_ribbons(uint32_t owner,const void *eye) {
    for (;owner;owner=fc_get_u32(owner+PC_FX_NEXT))
        if (!(fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER)) draw(owner,eye);
}
