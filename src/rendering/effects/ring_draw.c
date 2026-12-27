/* Area flashes project a dome from their own pose. A ring effect may
   instead choose a dome, or reflect one radial strip into up to eight
   octants. Both passes preserve the source packet order. */
#include "ring.h"
#include "ring_internal.h"
#include "effect_pose.h"
#include "native_effectsvc.h"
#include "rewrite_effect_layout.h"
#include "rewrite_dome_layout.h"
#include "rewrite_sprite_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "math/native_geometry.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/models/native_modelsvc.h"
#include "rendering/models/native_packed.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/project_points.h"
#include "rendering/view/rewrite_view_layout.h"

enum { ADDITIVE=4, BRIGHT=8, SCREEN_ALIGNED=32, OCTANT_FLIPS=0x48b780 };
typedef struct { int16_t x,y,z,pad; } PackedPoint;
typedef struct { int16_t x,z; } ArcPoint;
typedef struct { uint16_t channel[3],delta[3]; } Ramp;

static uint32_t reserve(void) {
    uint32_t p=fc_get_u32(FC_DRAW_CURSOR);
    fc_set_u32(FC_DRAW_CURSOR,p+FC_DRAW_PACKET_BYTES);
    return p;
}

static void camera_pose(uint32_t pose,uint32_t basis,uint32_t out[12]) {
    uint32_t camera=fc_get_u32(PC_VIEW),delta[3];
    for (unsigned j=0;j<3;j++)
        delta[j]=fc_get_u32(pose+36+4*j)-fc_get_u32(camera+PC_VIEW_EYE+4*j);
    const void *matrix=fc_game_pointer(camera+PC_VIEW_MATRIX);
    fc_transform_point(matrix,delta,out+9);
    if (basis) fc_transform_points(matrix,fc_game_pointer(basis),out,3);
    else memcpy(out,matrix,9*sizeof *out);
}

static uint32_t color(const Ramp *ramp) {
    uint32_t rgb=0;
    for (unsigned j=0;j<3;j++) rgb|=((ramp->channel[j]>>4)&255u)<<(8+8*j);
    return rgb;
}

/* Signed selectors reflect a generating arc into the requested patch.
   Each packed vertex keeps its spare word. */
static void patch_points(uint32_t points,uint32_t source,int count,const FcDomePatch *patch) {
    for (int i=0;i<count;i++,points+=8,source+=8) {
        for (unsigned j=0;j<3;j++) {
            int lane=j==1?1:j==0?(int8_t)patch->x:(int8_t)patch->z;
            int16_t value=(int16_t)fc_get_u16(source+2*lane);
            fc_set_u16(points+2*j,fc_dome_component(value,(int16_t)patch->scale[j]));
        }
    }
}

static void dome_face(uint32_t face,uint32_t points,uint32_t masks,uint32_t from,uint32_t to) {
    unsigned corners=fc_get_u8(face)==4?4:3;
    uint32_t vertex[4],clip=0;
    for (unsigned i=0;i<corners;i++) {
        int index=(int8_t)fc_get_u8(face+1+i);
        vertex[i]=points+8*index;
        clip|=fc_get_u8(masks+index);
    }
    if (clip!=0xc0) return;
    uint32_t depth=fc_get_u16(vertex[0]+4);
    for (unsigned i=1;i<corners;i++) depth=fc_dome_depth(depth,fc_get_u16(vertex[i]+4));
    uint32_t packet=reserve();
    fc_set_u8(packet+FC_DRAW_COMMAND,0x58+corners);
    fc_set_u8(packet+FC_DRAW_BLEND,2);
    if (corners==4) fc_set_u32(fc_draw_colour(packet,3),from);
    fc_set_u32(fc_draw_colour(packet,0),from);
    fc_set_u32(fc_draw_colour(packet,2),to);
    fc_set_u32(fc_draw_colour(packet,1),to);
    /* The shared projection and packet lists can overlap. The fourth
       corner is transferred first, then each remaining halfword. */
    if (corners==4) {
        fc_set_u16(fc_draw_x(packet,3),fc_get_u16(vertex[3]));
        fc_set_u16(fc_draw_y(packet,3),fc_get_u16(vertex[3]+2));
    }
    for (unsigned i=0;i<3;i++) {
        fc_set_u16(fc_draw_x(packet,i),fc_get_u16(vertex[i]));
        uint16_t y=fc_get_u16(vertex[i]+2);
        if (i==2) fc_set_u8(packet+FC_DRAW_FORMAT,7);
        fc_set_u16(fc_draw_y(packet,i),y);
    }
    fc_set_u32(packet,(uint32_t)(int16_t)depth-256);
}

static void draw_dome(uint32_t dome,uint32_t pose,uint16_t radius,uint32_t start,uint32_t end) {
    unsigned mode=fc_get_u8(dome+PC_DOME_FLAGS);
    FcDomePatch patches[16];
    unsigned count=fc_dome_patches(radius,mode,patches);
    int vertices=(int16_t)fc_get_u16(dome+PC_DOME_VERTEX_COUNT);
    if (vertices<=0) return;
    uint32_t source=fc_get_u32(dome+PC_DOME_VERTICES);
    uint32_t points=fc_get_u32(dome+PC_DOME_POINTS);
    uint32_t masks=fc_get_u32(dome+PC_DOME_MASKS);
    uint32_t view[12];
    camera_pose(pose,mode&FC_DOME_USE_BASIS?pose:0,view);
    for (unsigned i=0;i<count;i++)
        patch_points(points+8*i*vertices,source,vertices,&patches[i]);
    void *list=fc_game_pointer(points);
    fc_model_batch(FC_MODEL_LOCAL,view,list,list,count*vertices);
    fc_project_points(list,fc_game_pointer(masks),count*vertices);

    uint8_t rows=fc_get_u8(dome+PC_DOME_ROW_STEPS),columns=fc_get_u8(dome+PC_DOME_COLUMN_STEPS);
    Ramp ramp;
    for (unsigned j=0;j<3;j++) {
        unsigned a=(start>>(8*j))&255,b=(end>>(8*j))&255;
        ramp.channel[j]=a*16;
        ramp.delta[j]=fc_dome_gradient(a,b,(int8_t)columns);
    }
    /* A half dome skips its first bands without spending the gradient. */
    uint8_t remaining=mode&FC_DOME_HALF_COLUMN_STEPS?rows*columns:0;
    uint32_t from=0,to=0,face=fc_get_u32(dome+PC_DOME_FACES);
    int faces=(int16_t)fc_get_u16(dome+PC_DOME_FACE_COUNT),started=0;
    for (int i=0;i<faces;i++,face+=5) {
        if ((int8_t)--remaining<0) {
            remaining=rows-1;
            from=color(&ramp);
            for (unsigned j=0;j<3;j++) ramp.channel[j]+=ramp.delta[j];
            to=color(&ramp);
            started=1;
        }
        if (!started) continue;
        for (unsigned j=0;j<count;j++)
            dome_face(face,points+8*j*vertices,masks+j*vertices,from,to);
    }
}

void fc_draw_area_pulses(void) {
    for (uint32_t slot=PC_PULSE_SLOTS;slot<PC_PULSE_SLOT_END;slot+=4) {
        uint32_t pulse=fc_get_u32(slot);
        if (!pulse || !(fc_get_u8(pulse+PC_PULSE_FLAGS)&PC_PULSE_ACTIVE)) continue;
        uint32_t source=pulse+PC_PULSE_COLOR;
        int draws=(int8_t)fc_get_u8(pulse+PC_PULSE_FLASH_DRAWS);
        if (draws>0) {
            fc_set_u8(pulse+PC_PULSE_FLASH_DRAWS,draws-1);
            source=pulse+PC_PULSE_FLASH_COLOR;
        }
        draw_dome(fc_get_u32(pulse+PC_PULSE_DOME),pulse+PC_PULSE_BASIS,
                  fc_get_u16(pulse+PC_PULSE_RADIUS),0,fc_get_u32(source));
    }
}

static void strip_vertices(uint32_t packet,const PackedPoint points[6],unsigned outer) {
    static const unsigned index[][4]={{0,1,2,3},{5,2,1,4}};
    for (unsigned j=0;j<4;j++) {
        const PackedPoint *p=&points[index[outer][j]];
        fc_set_u16(fc_draw_x(packet,j),p->x);
        fc_set_u16(fc_draw_y(packet,j),p->y);
    }
}

static void texture(uint32_t ring,uint32_t packet) {
    uint32_t sheet=fc_get_u32(fc_draw_sheet_slot(5));
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(sheet+PC_SPRITE_SHEET_PALETTE)+FC_MODEL_RGB_PALETTE);
    fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(sheet+PC_SPRITE_SHEET_FORMAT)>>16)&15);
    fc_set_u8(packet+FC_DRAW_SLOT,5);
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(sheet+PC_SPRITE_SHEET_PIXELS));
    fc_set_u8(packet+FC_DRAW_COMMAND,0xac);
    uint32_t u=fc_get_u8(ring+U),v=fc_get_u8(ring+V);
    uint32_t right=fc_ring_side(u,fc_get_u8(ring+TILE_WIDTH));
    uint32_t bottom=fc_ring_side(v,fc_get_u8(ring+TILE_HEIGHT));
    for (unsigned j=0;j<4;j++) {
        fc_set_u8(fc_draw_uv(packet,j),j<2?right:u);
        fc_set_u8(fc_draw_uv(packet,j)+1,j==0 || j==3?v:bottom);
    }
    fc_set_u8(packet+FC_DRAW_COLOUR,64);
}

static void strip(uint32_t ring,unsigned flags,unsigned segments,PackedPoint points[6]) {
    uint8_t codes[6];
    unsigned count=flags&DOUBLE_SEGMENTS?6:4,mask=0;
    fc_project_points(points,codes,count);
    for (unsigned i=0;i<count;i++) mask|=codes[i];
    if (mask!=0xc0) return;
    unsigned bands=count==6?2:1;
    if (flags&TEXTURED) {
        /* The textured inner strip sorts at the segment count. Its
           outer strip uses the mean projected depth of its own corners. */
        for (unsigned i=0;i<bands;i++) {
            uint32_t packet=reserve();
            texture(ring,packet);
            strip_vertices(packet,points,i);
            uint32_t depth=i?fc_ring_average(points[5].z,points[2].z,points[1].z,points[4].z):
                             (uint32_t)(int16_t)segments;
            fc_set_u32(packet,depth);
        }
        return;
    }
    uint32_t depths[6];
    for (unsigned i=0;i<count;i++) depths[i]=(uint32_t)points[i].z;
    int16_t depth=(int16_t)(fc_ring_nearest(depths,count)-256);
    uint32_t inner=fc_get_u32(ring+COLOR-1),rim=fc_get_u32(ring+COLOR+3);
    if (flags&ADDITIVE) {
        inner&=0xffffff00u;
        rim&=0xffffff00u;
    }
    for (unsigned i=0;i<bands;i++) {
        uint32_t packet=reserve();
        fc_set_u8(packet+FC_DRAW_COMMAND,(flags&(ADDITIVE|BRIGHT))?0x5c:0x54);
        fc_set_u8(packet+FC_DRAW_BLEND,flags&ADDITIVE?2:1);
        fc_set_u8(packet+FC_DRAW_FORMAT,7);
        fc_set_u32(fc_draw_colour(packet,0),inner);
        fc_set_u32(fc_draw_colour(packet,1),rim);
        fc_set_u32(fc_draw_colour(packet,2),rim);
        fc_set_u32(fc_draw_colour(packet,3),inner);
        strip_vertices(packet,points,i);
        fc_set_u32(packet,(uint32_t)depth);
    }
}

static void arc(ArcPoint p[6],uint32_t angle,int16_t radius,int16_t width,int end,int doubled) {
    static const unsigned index[][3]={{0,1,4},{3,2,5}};
    uint32_t x,z;
    fc_sincos(angle,pc_quarter_wave(),&x,&z);
    x=fc_shift_signed(x,4);
    z=fc_shift_signed(z,4);
    for (int j=0;j<(doubled?3:2);j++) {
        int16_t size=(int16_t)(radius+j*width);
        p[index[end][j]]=(ArcPoint){fc_dome_component(x,size),fc_dome_component(z,size)};
    }
}

static void draw_ring(uint32_t ring,uint32_t pose,int16_t radius,unsigned flags) {
    uint32_t view[12];
    camera_pose(pose,pose,view);
    if (flags&SCREEN_ALIGNED) memcpy(view,fc_game_pointer(ring+PC_FX_POSE),36);
    int divisions=(int16_t)fc_get_u16(ring+DIVISIONS);
    FcRingLayout layout=fc_ring_layout((int32_t)fc_shift_signed((uint32_t)divisions,3),flags);
    if ((int32_t)layout.segments<=0) return;
    int16_t width=(int16_t)fc_get_u16(ring+BAND_WIDTH);
    uint32_t angle=0;
    int doubled=(flags&DOUBLE_SEGMENTS)!=0;
    unsigned count=doubled?6:4;
    for (unsigned i=0;i<layout.segments;i++) {
        ArcPoint radial[6];
        arc(radial,angle,radius,width,0,doubled);
        angle=i==layout.wrap?512:angle+layout.step;
        arc(radial,angle,radius,width,1,doubled);
        for (unsigned j=0;j<layout.octants;j++) {
            uint32_t flip=fc_get_u32(OCTANT_FLIPS+4*j);
            PackedPoint points[6];
            for (unsigned k=0;k<count;k++) {
                int x=flip&4?radial[k].z:radial[k].x;
                int z=flip&4?radial[k].x:radial[k].z;
                points[k]=(PackedPoint){flip&1?-x:x,0,flip&2?-z:z,0};
            }
            fc_model_batch(FC_MODEL_LOCAL,view,points,points,count);
            strip(ring,flags,layout.segments,points);
        }
    }
}

void fc_draw_rings(uint32_t ring,const void *eye) {
    for (;ring;ring=fc_get_u32(ring+PC_FX_NEXT)) {
        if (fc_get_u8(ring+PC_FX_FLAGS)&FC_FX_DEFER) continue;
        uint16_t flags=fc_get_u16(ring+OPTIONS),policy=fc_get_u16(ring+PC_FX_POLICY);
        uint32_t link=fc_get_u32(ring+PC_FX_ATTACHMENT);
        uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
        uint32_t pose=fc_effect_anchor(source,policy,flags&SPHERICAL?policy&4:1,link,ring+PC_FX_POSE);
        int16_t radius=(int16_t)fc_get_u16(ring+PC_FX_WIDTH);
        uint32_t delta[3];
        memcpy(delta,eye,sizeof delta);
        for (unsigned j=0;j<3;j++) delta[j]=fc_get_u32(pose+36+4*j)-delta[j];
        uint32_t distance=fc_vector_length(delta)-((uint32_t)radius<<4);
        if ((int32_t)distance>=0x20000) continue;
        if (flags&SPHERICAL)
            draw_dome(fc_get_u32(ring+DOME),pose,radius,fc_get_u32(ring+COLOR),fc_get_u32(ring+COLOR+4));
        else draw_ring(ring,pose,radius,flags);
    }
}
