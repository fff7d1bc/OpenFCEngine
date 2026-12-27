/* A fragment has a single normal even where the intact surface lights
   each vertex. Preserve the untouched bytes of reused packet slots. */
#include "model_internal.h"

static uint32_t read_field(uint32_t key,unsigned width) {
    return width==4?fc_get_u32(key):width==2?fc_get_u16(key):fc_get_u8(key);
}
static void write_field(uint32_t key,uint32_t value,unsigned width) {
    if (width==4) fc_set_u32(key,value);
    else if (width==2) fc_set_u16(key,value);
    else fc_set_u8(key,value);
}
const FcModelFields fc_model_fields={read_field,write_field};

static uint32_t light(const void *normal,uint32_t colour,int rgb) {
    int16_t vector[3];
    memcpy(vector,normal,sizeof vector);
    uint32_t dot=0;
    for (unsigned i=0;i<3;i++) dot+=vector[i]*fc_get_u32(MODEL_LIGHT+4*i);
    if ((int32_t)dot<0) return rgb?0x202020:32;
    if (rgb) return fc_model_lit_rgb(colour,dot>>16);
    uint32_t level=32+fc_asr32((dot>>16)*colour,12);
    return (int32_t)level>255?255:level;
}

static void write_colour(uint32_t field,uint32_t value,int rgb,int tinted) {
    if (rgb) {
        fc_set_u32(field,value);
        if (tinted) {
            fc_set_u8(field+2,fc_model_tint_channel(fc_get_u8(field+2)));
            fc_set_u8(field+3,fc_model_tint_channel(fc_get_u8(field+3)));
        }
    } else if (tinted) {
        fc_set_u8(field+1,value);
        fc_set_u8(field+3,fc_model_tint_channel(value));
        fc_set_u8(field+2,fc_model_tint_channel(value));
    } else fc_set_u8(field,value);
}

void fc_model_surface(uint32_t command,uint32_t packet,uint32_t materials,uint32_t normals,int tinted) {
    uint32_t word=fc_get_u32(command);
    uint32_t material=materials+(word>>16);
    FcModelShade shade=fc_model_shade(word);
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    if (shade!=FC_MODEL_KEEP_COLOUR) {
        if (shade==FC_MODEL_SPECIAL_RGB) fc_set_u8(packet+FC_DRAW_BLEND,2);
        int rgb=(shade&1) || shade==FC_MODEL_SPECIAL_RGB;
        int lit=shade>=FC_MODEL_FACE_MONO && shade<=FC_MODEL_VERTEX_RGB;
        int vertex=shade==FC_MODEL_VERTEX_MONO || shade==FC_MODEL_VERTEX_RGB;
        unsigned count=vertex?word&7:1;
        /* Vertex colours are written last to first. Re-read the material
           for each sample because the records can share storage. */
        while (count) {
            unsigned i=--count;
            uint32_t value=rgb?fc_get_u32(material):fc_get_u8(material+1);
            if (lit) value=light(fc_game_pointer(normals+8*fc_get_u8(command+8+i)),value,rgb);
            write_colour(fc_draw_colour(packet,i),value,rgb,tinted);
        }
    }
    uint8_t style=fc_model_surface_command(word,shade,tinted);
    fc_model_texture(&fc_model_fields,FC_MODEL_SURFACE,packet,material,style);
}

int fc_draw_fragment(unsigned corners,uint8_t command,uint32_t material,const FcProjectedPoint points[5]) {
    if (corners!=FC_MODEL_TRIANGLE && corners!=FC_MODEL_QUAD) return 0;
    uint32_t packet=fc_model_allocate_packet();
    for (unsigned i=0;i<corners;i++) {
        fc_set_u16(fc_draw_x(packet,i),points[i].x);
        fc_set_u16(fc_draw_y(packet,i),points[i].y);
    }
    uint32_t a=points[0].z,b=points[1].z,c=points[2].z;
    uint32_t z=corners==3?fc_model_triangle_depth(a,b,c):fc_model_quad_depth(a,b,c,points[3].z);
    fc_set_u32(packet,z-FC_MODEL_DEPTH_BIAS);
    fc_set_u8(packet+FC_DRAW_BLEND,1);
    FcModelShade shade=fc_model_fragment_shade(fc_model_shade(command));
    if (shade!=FC_MODEL_KEEP_COLOUR) {
        if (shade==FC_MODEL_SPECIAL_RGB) fc_set_u8(packet+FC_DRAW_BLEND,2);
        int rgb=(shade&1) || shade==FC_MODEL_SPECIAL_RGB;
        uint32_t value=rgb?fc_get_u32(material):fc_get_u8(material+1);
        if (shade==FC_MODEL_FACE_MONO || shade==FC_MODEL_FACE_RGB)
            value=light(points+4,value,rgb);
        write_colour(packet+FC_DRAW_COLOUR,value,rgb,0);
    }
    fc_model_texture(&fc_model_fields,FC_MODEL_FRAGMENT,packet,material,command);
    return 1;
}
