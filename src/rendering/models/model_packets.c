/* A model command selects a group, primitive and material. A detached
   piece additionally selects a bit counted from the end of the list. */
#include "model_internal.h"
#include "glow.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "rendering/opengl/wide.h"

enum { MODEL_REFLECTION_IMAGE=0x50dc44 };

static uint32_t depth(uint32_t point) {
    return fc_model_i16(point+PC_POINT_Z);
}
static uint32_t extent(uint32_t parameters,unsigned index) {
    return fc_model_i16(parameters+4+2*index);
}
static FcModelXY xy(uint32_t point) {
    return (FcModelXY){fc_model_i16(point),fc_model_i16(point+2)};
}

static uint32_t polygon(uint32_t command,const uint32_t *points,unsigned count,uint32_t bias) {
    /* Both windings use the final vertex. A quad's third coordinate is
       fetched after the other three stores, even on overlapping data. */
    unsigned last=count-1;
    uint32_t first=fc_get_u32(points[0]),second=fc_get_u32(points[1]),end=fc_get_u32(points[last]);
    if (fc_model_cross(first,second,end).backface) return 0;
    uint32_t packet=fc_model_allocate_packet();
    fc_set_u32(fc_draw_x(packet,0),first);
    fc_set_u32(fc_draw_x(packet,1),second);
    fc_set_u32(fc_draw_x(packet,last),end);
    if (count==4) fc_set_u32(fc_draw_x(packet,2),fc_get_u32(points[2]));
    uint32_t a=depth(points[0]),b=depth(points[1]),c=depth(points[2]),d=depth(points[last]);
    fc_wide_face_depth(packet,a,b,c,d,bias);
    uint32_t z=count==3?fc_model_triangle_depth(a,b,c):fc_model_quad_depth(a,b,c,d);
    fc_set_u32(packet,z-bias);
    fc_set_u8(packet+FC_DRAW_COMMAND,fc_get_u8(command));
    return packet;
}

static void billboard(uint32_t packet,uint32_t command,uint32_t point,uint32_t parameters,
                      uint32_t bias,int rectangle) {
    uint32_t z=depth(point);
    FcModelXY center=xy(point);
    fc_set_u32(packet,z-bias);
    uint32_t width=extent(parameters,fc_get_u8(command+6));
    uint32_t rx=fc_model_radius(width,z);
    uint32_t ry=rectangle?fc_model_radius(extent(parameters,fc_get_u8(command+7)),z):rx;
    FcModelBillboard board=fc_model_billboard(center,rx,ry);
    for (unsigned i=0;i<4;i++) {
        fc_set_u16(fc_draw_x(packet,i),board.corner[i].x);
        fc_set_u16(fc_draw_y(packet,i),board.corner[i].y);
    }
}

static void strip(uint32_t packet,uint32_t command,uint32_t a,uint32_t b,uint32_t parameters,uint32_t bias) {
    uint32_t za=depth(a),zb=depth(b);
    uint32_t ra=fc_model_radius(extent(parameters,fc_get_u8(command+6)),za);
    uint32_t rb=fc_model_radius(extent(parameters,fc_get_u8(command+7)),zb);
    fc_set_u32(packet,fc_ray_midpoint(za,zb)-bias);
    FcModelStrip offset=fc_model_strip_offsets(xy(a),xy(b),ra,rb);
    /* Collapsed strips still receive the original material. */
    fc_set_u16(fc_draw_x(packet,0),fc_get_u16(a)+offset.start.x);
    fc_set_u16(fc_draw_x(packet,1),fc_get_u16(a)-offset.start.x);
    fc_set_u16(fc_draw_y(packet,0),fc_get_u16(a+2)+offset.start.y);
    fc_set_u16(fc_draw_y(packet,1),fc_get_u16(a+2)-offset.start.y);
    fc_set_u16(fc_draw_x(packet,2),fc_get_u16(b)-offset.end.x);
    fc_set_u16(fc_draw_x(packet,3),fc_get_u16(b)+offset.end.x);
    fc_set_u16(fc_draw_y(packet,2),fc_get_u16(b+2)-offset.end.y);
    fc_set_u16(fc_draw_y(packet,3),fc_get_u16(b+2)+offset.end.y);
}

static uint32_t primitive(uint32_t command,uint32_t parameters,uint32_t bias) {
    if (!fc_wide_packet_room()) return 0;
    uint32_t base=fc_get_u32(MODEL_POINTS),word=fc_get_u32(command);
    unsigned shape=fc_model_command(word).shape;
    if (!fc_model_known_primitive(shape)) return 0;
    int face=shape==FC_MODEL_TRIANGLE || shape==FC_MODEL_QUAD;
    unsigned count=face?shape:shape==FC_MODEL_STRIP?2:1;
    uint32_t clip=fc_get_u32(MODEL_CLIP),codes=0,points[4];
    for (unsigned i=0;i<count;i++) {
        uint32_t index=fc_get_u8(command+4+i);
        codes|=fc_get_u8(clip+index);
        points[i]=base+PC_POINT_BYTES*index;
    }
    if (!fc_model_visible(shape,codes)) return 0;
    if (face) return polygon(command,points,count,bias);
    if (shape==FC_MODEL_FAN) {
        uint32_t radius=extent(parameters,fc_get_u8(command+8));
        fc_draw_glow(FC_GLOW_FAN,fc_game_pointer(points[0]),fc_get_u32(command+4),
                     fc_get_u32(command+8),word>>16,radius,bias,0);
        return 0;
    }
    uint32_t packet=fc_model_allocate_packet();
    fc_set_u8(packet+FC_DRAW_COMMAND,fc_get_u8(command));
    uint32_t first=base+PC_POINT_BYTES*fc_get_u8(command+4);
    if (shape==FC_MODEL_STRIP) {
        uint32_t second=base+PC_POINT_BYTES*fc_get_u8(command+5);
        strip(packet,command,first,second,parameters,bias);
    } else billboard(packet,command,first,parameters,bias,shape==FC_MODEL_RECTANGLE);
    return packet;
}

typedef struct {
    uint32_t pose,points,normals,eye[3];
} Reflection;

static void camera(Reflection *view,uint32_t instance,uint32_t model) {
    view->points=fc_get_u32(MODEL_VERTEX_BASE);
    uint32_t inverse[9],position=fc_get_u32(PC_VIEW);
    fc_transpose(fc_game_pointer(view->pose),inverse);
    for (unsigned i=0;i<3;i++)
        view->eye[i]=fc_get_u32(position+4*i)-fc_get_u32(instance+PC_SHAPE_ORIGIN+4*i);
    fc_transform_point(inverse,view->eye,view->eye);
    fc_set_u8(MODEL_REFLECTION,(fc_get_u32(model+PC_MODEL_FEATURES)>>26)&8);
    for (unsigned i=0;i<3;i++) view->eye[i]=fc_asr32(view->eye[i],2);
}

static uint32_t incident(uint32_t point,uint32_t eye) {
    uint32_t component=eye-(fc_model_i16(point)<<4);
    return (uint32_t)(int16_t)fc_asr32(component,4);
}

static void reflected_uv(const Reflection *view,uint32_t command,uint32_t packet,unsigned i) {
    uint32_t point=view->points+8*fc_get_u8(command+4+i);
    uint32_t normal=view->normals+8*fc_get_u8(command+8+i);
    FcModelVector in={incident(point,view->eye[0]),incident(point+2,view->eye[1]),
                      incident(point+4,view->eye[2])};
    FcModelVector n={fc_model_i16(normal),fc_model_i16(normal+2),fc_model_i16(normal+4)};
    FcModelVector out=fc_model_reflect(in,n);
    int16_t local[4]={(int16_t)out.x,(int16_t)out.y,(int16_t)out.z,0},rotated[4];
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(view->pose),local,rotated,1);
    uint32_t x=rotated[0],y=rotated[1],z=rotated[2];
    uint32_t norm=fc_asr32(x*x+y*y+z*z,12);
    uint32_t u=4096,v=4096;
    if ((int32_t)norm>0) {
        const uint16_t *table=fc_game_pointer(fc_get_u32(PC_NORM_TABLE));
        uint32_t scale=fc_asr32(fc_inverse_root(norm<<4,table),4);
        u+=fc_asr32(x*scale,12);
        v+=fc_asr32(z*scale,12);
    }
    fc_set_u8(fc_draw_uv(packet,i),fc_model_atlas(u,1));
    fc_set_u8(fc_draw_uv(packet,i)+1,fc_model_atlas(v,125));
}

/* The reflection owns the first packet. Duplicate just the depth, command
   and corners in the following slot for the original surface. */
static uint32_t overlay(const Reflection *view,uint32_t command,uint32_t packet) {
    uint32_t surface=fc_model_allocate_packet();
    fc_set_u8(surface+FC_DRAW_COMMAND,fc_get_u8(packet+FC_DRAW_COMMAND));
    fc_set_u32(surface,fc_get_u32(packet));
    for (unsigned i=0;i<4;i++) fc_set_u32(fc_draw_x(surface,i),fc_get_u32(fc_draw_x(packet,i)));
    int quad=(fc_get_u8(command)&7)==4;
    for (unsigned i=0;i<3;i++) reflected_uv(view,command,packet,i);
    for (unsigned i=0;i<3;i++) fc_set_u8(fc_draw_colour(packet,i),128);
    if (quad) {
        reflected_uv(view,command,packet,3);
        fc_set_u8(fc_draw_colour(packet,3),128);
    }
    fc_set_u8(packet+FC_DRAW_COMMAND,fc_get_u8(MODEL_REFLECTION)|(quad?0x84:0x83));
    uint32_t image=fc_get_u32(MODEL_REFLECTION_IMAGE);
    fc_set_u32(packet+FC_DRAW_PALETTE,fc_get_u32(image+48)+FC_MODEL_RGB_PALETTE);
    fc_set_u8(packet+FC_DRAW_FORMAT,(fc_get_u32(image+36)>>16)&15);
    fc_set_u32(packet+FC_DRAW_PIXELS,fc_get_u32(image+40));
    fc_set_u8(packet+FC_DRAW_SLOT,fc_get_u8(image+36));
    return surface;
}

static void packets(uint32_t instance,int tinted,uint32_t groups,int masked,uint32_t selection) {
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    Reflection view={.pose=instance+PC_SHAPE_BASIS,.normals=fc_get_u32(MODEL_NORMALS)};
    uint32_t materials=fc_get_u32(model+PC_MODEL_MATERIALS);
    uint32_t command=fc_get_u32(model+PC_MODEL_LINKS)+4;
    uint32_t features=fc_get_u32(model+PC_MODEL_FEATURES);
    uint32_t frame=fc_model_fixed_frame(features)?0:fc_model_i16(instance+PC_SHAPE_FRAME);
    uint32_t table=fc_get_u32(model+PC_MODEL_RADII);
    uint32_t parameters=fc_get_u32(table+pc_model_frame_offset(frame));
    uint8_t flags=fc_get_u8(instance+PC_SHAPE_DRAW_FLAGS);
    uint32_t bias=fc_model_depth_bias(flags);
    if (flags&FC_MODEL_CAMERA) camera(&view,instance,model);
    uint32_t remaining=fc_get_u32(fc_get_u32(model+PC_MODEL_LINKS));
    for (;(int32_t)remaining>0;remaining--,command+=MODEL_COMMAND_BYTES) {
        if (!(groups&fc_model_command(fc_get_u32(command)).group_mask)) continue;
        if (masked) {
            FcModelPiece piece=fc_model_piece(remaining);
            if (!(fc_get_u32(selection+4*piece.word)&piece.mask)) continue;
        }
        uint32_t packet=primitive(command,parameters,bias);
        if (!packet) continue;
        /* Emitting geometry may change the command before shading. */
        if (fc_model_command(fc_get_u32(command)).reflected) packet=overlay(&view,command,packet);
        fc_model_surface(command,packet,materials,view.normals,tinted);
    }
}

void fc_model_packets(uint32_t instance,int tinted,uint32_t groups) {
    packets(instance,tinted,groups,0,0);
}
void fc_model_piece_packets(uint32_t instance,uint32_t selection,uint32_t groups) {
    packets(instance,0,groups,1,selection);
}
