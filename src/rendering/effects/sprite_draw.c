/* Project the visible cells after terrain. Billboards use a center and
   two extents. Oriented sprites have a center and four packed corners. */
#include "sprites.h"
#include "native_sprite_draw.h"
#include "rewrite_sprite_layout.h"
#include "platform/records.h"
#include "rendering/models/native_modelsvc.h"
#include "rendering/models/native_packed.h"
#include "rendering/view/project_points.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/wide.h"
#include "math/rewrite_angles.h"

enum {
    GROUP_COUNT=0, GROUP_SHIFT=1, GROUP_PALETTE=4, GROUP_FRAMES=8,
    FRAME_DX=2, FRAME_DY=3, FRAME_WIDTH=4, FRAME_HEIGHT=5, FRAME_BANK=6,
    SPRITE_PAGES=0x50e0d8
};
typedef struct { uint32_t group,frame; } SpriteFrame;

static uint32_t clock_now(void) { return fc_get_u32(PC_SPRITE_CLOCK); }

static SpriteFrame material(uint32_t node) {
    int32_t key=(int16_t)fc_get_u16(node+PC_SPRITE_KEY);
    if (!fc_sprite_animated(key)) {
        uint32_t table=fc_get_u32(PC_SPRITE_BITMAPS)+PC_SPRITE_BITMAP_HEADER;
        return (SpriteFrame){0,table+PC_SPRITE_BITMAP_BYTES*(uint32_t)key};
    }
    uint32_t group=fc_get_u32(PC_SPRITE_ANIMATIONS)+4+12*(uint32_t)~key;
    uint32_t age=clock_now()-fc_get_u32(node+PC_SPRITE_STARTED);
    int16_t interval=fc_get_u16(node+PC_SPRITE_INTERVAL);
    int32_t index=fc_sprite_frame_index(age,interval,fc_get_u8(group+GROUP_COUNT));
    return (SpriteFrame){group,fc_get_u32(group+GROUP_FRAMES)+8u*index};
}

static void bind(uint32_t packet,uint32_t node,SpriteFrame image) {
    unsigned flags=fc_get_u8(node+PC_SPRITE_FLAGS);
    fc_set_u8(packet+FC_DRAW_COMMAND,fc_sprite_packet_kind(flags));
    fc_set_u8(packet+FC_DRAW_BLEND,fc_sprite_blend(flags));
    uint32_t frame=image.frame;
    uint32_t bank=fc_get_u8(frame+(image.group?FRAME_BANK:PC_SPRITE_BITMAP_BANK));
    FcSpriteTexture texture=fc_sprite_texture(bank);
    fc_set_u8(packet+FC_DRAW_SLOT,texture.slot);
    if (texture.sheet) {
        uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(bank));
        fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(sheet+PC_SPRITE_SHEET_PALETTE)+FC_MODEL_RGB_PALETTE);
        fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(sheet+PC_SPRITE_SHEET_FORMAT)>>16)&15);
        fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(sheet+PC_SPRITE_SHEET_PIXELS));
    } else {
        fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(SPRITE_PAGES+4*bank));
        fc_set_u8(packet+FC_DRAW_FORMAT,7);
        fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(image.group+GROUP_PALETTE));
    }
    for (unsigned i=0;i<3;i++)
        fc_set_u8(fc_draw_colour(packet,0)+1+i,fc_get_u8(node+PC_SPRITE_RED+i));
    /* UV endpoints are inclusive. A zero extent wraps in the low byte. */
    unsigned u=fc_get_u8(frame),v=fc_get_u8(frame+1);
    unsigned width=fc_get_u8(frame+(image.group?FRAME_WIDTH:PC_SPRITE_BITMAP_WIDTH));
    unsigned height=fc_get_u8(frame+(image.group?FRAME_HEIGHT:PC_SPRITE_BITMAP_HEIGHT));
    for (unsigned i=0;i<4;i++) {
        fc_set_u8(fc_draw_uv(packet,i),(i==0 || i==3)?u:u+width-1);
        fc_set_u8(fc_draw_uv(packet,i)+1,i<2?v:v+height-1);
    }
}

static uint32_t reserve(uint32_t depth) {
    uint32_t packet=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    fc_set_u32(packet,depth-FC_MODEL_DEPTH_BIAS);
    return packet;
}

static void rotated(uint32_t packet,uint32_t node,SpriteFrame image,const int16_t projected[8]) {
    uint32_t sine,cosine;
    int16_t angle=fc_get_u16(node+PC_SPRITE_ANGLE);
    fc_sincos(angle,pc_quarter_wave(),&sine,&cosine);
    uint32_t width=projected[4],height=projected[5];
    if (image.group) {
        uint8_t shift=fc_get_u8(image.group+GROUP_SHIFT);
        width=fc_sprite_frame_radius(projected[4],fc_get_u8(image.frame+FRAME_WIDTH),shift);
        height=fc_sprite_frame_radius(projected[4],fc_get_u8(image.frame+FRAME_HEIGHT),shift);
    }
    FcSpriteAxes a=fc_sprite_axes(width,height,fc_asr32(sine,4),fc_asr32(cosine,4));
    for (unsigned i=0;i<4;i++) {
        int left=i==0 || i==3,top=i<2;
        uint32_t x=projected[0]+(left?0u-a.along_x:a.along_x)+(top?a.across_x:0u-a.across_x);
        uint32_t y=projected[1]+(left?0u-a.along_y:a.along_y)+(top?0u-a.across_y:a.across_y);
        fc_set_u16(fc_draw_x(packet,i),x);
        fc_set_u16(fc_draw_y(packet,i),y);
    }
}

static void rectangle(uint32_t packet,SpriteFrame image,const int16_t projected[8]) {
    uint32_t x=projected[0],y=projected[1],width=projected[4],height=projected[5];
    uint32_t left=x-width,right=x+width,top=y-height,bottom=y+height;
    if (image.group) {
        /* Only the unrotated crop includes bearings. The scale of both
           axes comes from projected width, including non-square frames. */
        uint8_t shift=fc_get_u8(image.group+GROUP_SHIFT);
        uint32_t half=fc_asr32(width,1);
        left=x+fc_sprite_scale(fc_get_u8(image.frame+FRAME_DX),width,shift)-half;
        top=y+fc_sprite_scale(fc_get_u8(image.frame+FRAME_DY),width,shift)-half;
        right=left+fc_sprite_scale(fc_get_u8(image.frame+FRAME_WIDTH),width,shift);
        bottom=top+fc_sprite_scale(fc_get_u8(image.frame+FRAME_HEIGHT),width,shift);
    }
    for (unsigned i=0;i<4;i++) {
        fc_set_u16(fc_draw_x(packet,i),i==0 || i==3?left:right);
        fc_set_u16(fc_draw_y(packet,i),i<2?top:bottom);
    }
}

static uint32_t xy(const int16_t *point) {
    return (uint16_t)point[0]|((uint32_t)(uint16_t)point[1]<<16);
}

/* Leave straddling quads to the original pass. Drawing them twice would
   change the brightness of translucent decals at the edge. */
static int in_margin(const int16_t *corner) {
    int right=2*fc_projection_center(fc_get_u8(PC_SPLIT));
    int left_only=1,right_only=1;
    for (unsigned i=0;i<4;i++) {
        left_only&=corner[4*i]<0;
        right_only&=corner[4*i]>=right;
    }
    return left_only || right_only;
}

static void draw(uint32_t node,uint32_t row,uint32_t column,int margin_only) {
    uint32_t view=fc_get_u32(PC_VIEW);
    FcSpriteOrigin origin=fc_sprite_origin(row,column,fc_get_u32(view),fc_get_u32(view+4),fc_get_u32(view+8));
    unsigned flags=fc_get_u8(node+PC_SPRITE_FLAGS);
    int billboard=flags&FC_SPRITE_BILLBOARD;
    unsigned count=billboard?1:FC_SPRITE_POINT_COUNT;
    uint16_t input[4*FC_SPRITE_POINT_COUNT]={0};
    int16_t projected[4*FC_SPRITE_POINT_COUNT]={0};
    for (unsigned i=0;i<count;i++) {
        uint32_t point=node+PC_SPRITE_POINTS+PC_SPRITE_POINT_BYTES*i;
        input[4*i]=fc_get_u16(point)+origin.x;
        input[4*i+1]=fc_get_u16(point+2)+origin.y;
        input[4*i+2]=fc_get_u16(point+4)+origin.z;
    }
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(view+PC_VIEW_MATRIX),input,projected,count);
    enum FcFrustum test=billboard?FC_PACKED_CENTER:FC_PACKED_VOLUME;
    if (fc_clip_point(projected,fc_get_u32(node+PC_SPRITE_BOUND),test)!=FC_POINT_INSIDE) return;

    uint32_t packet;
    SpriteFrame image;
    if (billboard) {
        image=material(node);
        projected[4]=fc_get_u16(node+PC_SPRITE_WIDTH);
        projected[5]=fc_get_u16(node+PC_SPRITE_HEIGHT);
        fc_project_quad(projected);
        packet=reserve(projected[2]);
        if (flags&FC_SPRITE_ROTATED) rotated(packet,node,image,projected);
        else rectangle(packet,image,projected);
        if (fc_sprite_blend(flags)==2) fc_light_sprite(node,row,column);
    } else {
        uint8_t mask[4];
        int16_t *corner=projected+4;
        fc_project_points(corner,mask,4);
        uint8_t clip=mask[0]|mask[1]|mask[2]|mask[3];
        if (!fc_model_visible(FC_MODEL_QUAD,clip)) return;
        if (!(flags&FC_SPRITE_TWO_SIDED) &&
            fc_model_cross(xy(corner),xy(corner+4),xy(corner+8)).backface) return;
        if (margin_only && (!in_margin(corner) || !fc_wide_packet_room())) return;
        image=material(node);
        /* Depth averages the center and first three corners. */
        packet=reserve(fc_model_quad_depth(projected[2],corner[2],corner[6],corner[10]));
        for (unsigned i=0;i<4;i++) fc_set_u32(fc_draw_x(packet,i),xy(corner+4*i));
    }
    bind(packet,node,image);
}

static void draw_cell(uint32_t column,uint32_t row,uint32_t mask,int margin_only) {
    uint32_t cell=fc_get_u32(PC_SPRITE_STRIDE)*row+column;
    uint32_t head=fc_get_u32(fc_get_u32(PC_SPRITE_GRID)+4*cell);
    for (uint32_t node=head;node;node=fc_get_u32(node+PC_SPRITE_NEXT)) {
        int32_t expiry=fc_get_u32(node+PC_SPRITE_EXPIRY);
        if (margin_only) {
            /* Leave temporary sprites, managed effects and billboard
               light callbacks entirely to the original sprite walk. */
            if (!fc_sprite_permanent(expiry)) continue;
            if (fc_get_u8(node+PC_SPRITE_FLAGS)&(FC_SPRITE_BILLBOARD|FC_SPRITE_PROTECTED)) continue;
        } else if (!fc_sprite_live(expiry,clock_now)) continue;
        if (mask&(uint32_t)(int16_t)fc_get_u16(node+PC_SPRITE_MASK)) draw(node,row,column,margin_only);
    }
}

void fc_draw_margin_decals(uint32_t column,uint32_t row,uint32_t mask) {
    if (!fc_get_u32(PC_SPRITE_GRID) || column>=fc_get_u32(PC_SPRITE_STRIDE) ||
        row>=fc_get_u32(PC_SPRITE_ROWS)) return;
    draw_cell(column,row,mask,1);
}

void fc_draw_sprites(uint32_t column,uint32_t row,uint32_t visibility) {
    if (!fc_get_u32(PC_SPRITE_GRID)) return;
    uint32_t limit=fc_get_u32(PC_SPRITE_LAST_GC)+FC_SPRITE_COLLECT_INTERVAL;
    if ((int32_t)clock_now()>(int32_t)limit) {
        fc_collect_sprites();
        fc_set_u32(PC_SPRITE_LAST_GC,clock_now());
    }
    for (unsigned i=0;i<FC_VIEW_TILES;i++) {
        for (unsigned j=0;j<FC_VIEW_TILES;j++,visibility+=PC_VIEW_TILE_BYTES) {
            uint32_t mask=fc_get_u32(visibility);
            if (mask) draw_cell(column+j,row+i,mask,0);
        }
    }
}
