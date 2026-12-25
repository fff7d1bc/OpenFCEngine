/* Model packet boundary. Keep temporary instance writes, per-call
   scratch and partial command fields observable at guest service calls. */
#include <stddef.h>
#include "rendering/rewrite_draw_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rewrite_model_layout.h"
#include "math/native_integer.h"
#include "native_modelsvc.h"
#include "rewrite_modelsvc_frame.h"
#include "rewrite_modelsvc_material.h"
#include "rewrite_modelsvc_pose.h"
#if defined(FC_DESKTOP_PLAYER)
#include "rendering/opengl/wide.h"
#endif

enum { MODEL_CAMERA=PC_VIEW, MODEL_REFLECTION_IMAGE=0x50dc44 };

static inline void model_add16(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_ADD,16),a<<16,b<<16,(a<<16)+(b<<16)<(a<<16));
}

static inline void model_finish(uint32_t f,uint32_t locals) {
    fc_frame_return(f+16);
    player_add(f+16,locals);
    g_esp+=locals;
}

void fc_guest_rgblight(void) {
    uint32_t sp=g_esp,n=MEM32(sp+4);
    uint32_t x=modelsvc_i16(n);
    uint32_t z=modelsvc_i16(n+4);
    uint32_t lx=modelsvc_word(MODEL_LIGHT);
    uint32_t y=modelsvc_i16(n+2);
    g_ecx=z*modelsvc_word(MODEL_LIGHT+8);
    uint32_t vertical=y*modelsvc_word(MODEL_LIGHT+4);
    uint32_t horizontal=x*lx+g_ecx;
    g_edx=horizontal+vertical;
    if ((int32_t)g_edx<0) {
        player_add(horizontal,vertical);
        g_eax=0x202020;
    } else {
        MEM32(sp-4)=g_edi;
        MEM32(sp-8)=g_esi;
        g_edx>>=16;
        g_eax=fc_model_lit_rgb(MEM32(sp+8),g_edx);
        g_ecx=g_eax&255;
        player_test(g_eax);
    }
    g_esp=sp+4;
}

void fc_guest_backface(void) {
    uint32_t sp=g_esp;
    FcModelCross cross=fc_model_cross(MEM32(sp+4),MEM32(sp+8),MEM32(sp+12));
    fc_frame_save_ebx_esi_edi(sp);
    g_edx=cross.second;
    g_ecx=cross.determinant;
    player_sub(cross.first,g_edx);
    g_eax=cross.backface;
    g_esp=sp+4;
}

static const FcModelFields model_fields={modelsvc_read,modelsvc_write};

/* Fragments and intact surfaces swap the packet and material registers.
   A shifted copy leaves the middle two UV pairs in partial registers
   and the final one in the low half of the pixel pointer. */
static void model_material_finish(uint32_t f,FcModelMaterialKind kind) {
    int fragment=kind==FC_MODEL_FRAGMENT;
    uint32_t packet=fragment?g_esi:g_edi,material=fragment?g_edi:g_esi;
    fc_frame_test8(g_ebx,FC_MODEL_TEXTURED);
    FcModelTexture t=fc_model_texture(&model_fields,kind,packet,material,g_ebx);
    if (g_ebx&FC_MODEL_TEXTURED) {
        uint32_t first=t.uv[0],second=t.uv[1],pixels=t.pixels;
        if (t.shifted) {
            model_add16(t.last_pair,t.last_shift);
            pixels=fc_frame_low16(pixels,second>>16);
            first=fc_frame_low16(fragment?0:t.palette,first>>16);
            second=fc_frame_low16(fragment?t.image:0,second);
        } else fc_frame_test16(0,0);
        g_eax=fragment?second:first;
        g_ecx=fragment?pixels:second;
        g_edx=fragment?first:pixels;
    }
    if (fragment) g_eax=fc_frame_low8(g_eax,1);
    fc_frame_return(f+16);
}

/* A fragment points at four projected positions followed by one normal.
   The caller's final argument advances to that normal even on refusal. */
enum { FRAGMENT_COMMAND=24, FRAGMENT_MATERIAL=28, FRAGMENT_NORMAL=32 };

static void model_fragment_geometry(void) {
    uint32_t points=g_eax;
    g_esi=modelsvc_word(FC_DRAW_CURSOR);
    g_ebp=g_esi+FC_DRAW_PACKET_BYTES;
    modelsvc_store(FC_DRAW_CURSOR,g_ebp);
    uint32_t count=g_ebx;
    g_ebx-=count==FC_MODEL_TRIANGLE?FC_MODEL_TRIANGLE:FC_MODEL_QUAD;
    if (count!=FC_MODEL_TRIANGLE && count!=FC_MODEL_QUAD) return;
    modelsvc_store(fc_draw_x(g_esi,0),g_ecx);
    modelsvc_store(fc_draw_x(g_esi,1),g_edx);
    if (count==FC_MODEL_QUAD) {
        modelsvc_store(fc_draw_x(g_esi,3),g_edi);
        modelsvc_store(fc_draw_x(g_esi,2),modelsvc_word(points+16));
        uint32_t c=modelsvc_i16(points+20);
        uint32_t d=modelsvc_i16(points+28);
        g_edx=modelsvc_i16(points+4);
        g_eax=modelsvc_i16(points+12);
        g_ecx=fc_model_quad_depth(g_edx,g_eax,c,d)-FC_MODEL_DEPTH_BIAS;
        modelsvc_store(g_esi,g_ecx);
    } else {
        modelsvc_store(fc_draw_x(g_esi,2),g_edi);
        uint32_t a=modelsvc_i16(points+4);
        g_edx=modelsvc_i16(points+20);
        uint32_t b=modelsvc_i16(points+12);
        g_ecx=a+4*(a+b+g_edx);
        g_eax=fc_model_triangle_depth(a,b,g_edx)-FC_MODEL_DEPTH_BIAS;
        modelsvc_store(g_esi,g_eax);
    }
}

static void model_fragment_colour(uint32_t f,FcModelShade shade) {
    switch (fc_model_fragment_shade(shade)) {
    case FC_MODEL_FLAT_MONO:
        g_eax=fc_frame_low8(g_eax,modelsvc_byte(g_edi+1));
        modelsvc_store8(g_esi+FC_DRAW_COLOUR,g_eax);
        break;
    case FC_MODEL_FLAT_RGB:
        g_ecx=modelsvc_word(g_edi);
        modelsvc_store(g_esi+FC_DRAW_COLOUR,g_ecx);
        break;
    case FC_MODEL_FACE_MONO:
        g_eax=MEM32(f+FRAGMENT_NORMAL);
        player_test(0);
        g_edx=modelsvc_byte(g_edi+1);
        MODELSVC_INVOKE(f,0x427ebf,FC_ENTRY(fc_guest_monoshade),g_eax,g_edx);
        modelsvc_store8(g_esi+FC_DRAW_COLOUR,g_eax);
        break;
    case FC_MODEL_FACE_RGB:
        g_ecx=modelsvc_word(g_edi);
        g_edx=MEM32(f+FRAGMENT_NORMAL);
        MODELSVC_INVOKE(f,0x427ed4,FC_ENTRY(fc_guest_rgblight),g_edx,g_ecx);
        modelsvc_store(g_esi+FC_DRAW_COLOUR,g_eax);
        break;
    case FC_MODEL_SPECIAL_RGB:
        modelsvc_store8(g_esi+FC_DRAW_BLEND,2);
        g_eax=modelsvc_word(g_edi);
        modelsvc_store(g_esi+FC_DRAW_COLOUR,g_eax);
        break;
    default: break;
    }
    model_material_finish(f,FC_MODEL_FRAGMENT);
}

static void model_fragment_shade(uint32_t f) {
    g_ebx=fc_frame_low8(g_ebx,MEM8(f+FRAGMENT_COMMAND));
    g_edi=MEM32(f+FRAGMENT_MATERIAL);
    modelsvc_store8(g_esi+FC_DRAW_BLEND,1);
    g_edx=fc_frame_low8(g_edx,g_ebx)>>4;
    FcModelShade shade=fc_model_shade(g_ebx);
    g_eax=shade;
    player_sub(g_eax,FC_MODEL_SPECIAL_RGB);
    if (shade!=FC_MODEL_KEEP_COLOUR) FC_SWITCH(0x427f90+4*g_eax);
    model_fragment_colour(f,shade);
}

static void model_fragment_allocate(uint32_t f) {
    model_fragment_geometry();
    model_fragment_shade(f);
}

static void model_fragment_points(uint32_t f,unsigned count) {
    g_ecx=modelsvc_word(g_eax);
    g_edx=modelsvc_word(g_eax+PC_POINT_BYTES);
    g_edi=modelsvc_word(g_eax+PC_POINT_BYTES*(count-1));
    model_fragment_allocate(f);
}

static void model_fragment_refused(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,0);
    fc_frame_test8(0,0);
    fc_frame_return(f+16);
}

void fc_guest_fragmaterial(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+16);
    fc_frame_save(sp);
    g_ebx=MEM32(sp+4)&255;
    MEM32(sp+16)=g_eax+4*PC_POINT_BYTES;
    g_ecx=g_ebx-FC_MODEL_TRIANGLE;
    if (fc_model_known_primitive(g_ebx)) FC_SWITCH(0x427f78+4*g_ecx);
    if (g_ebx==FC_MODEL_TRIANGLE || g_ebx==FC_MODEL_QUAD) model_fragment_points(sp-16,g_ebx);
    else model_fragment_refused(sp-16);
}

void fc_guest_resume_fragmaterial_0(void) { model_fragment_points(g_esp,FC_MODEL_TRIANGLE); }
void fc_guest_resume_fragmaterial_1(void) { model_fragment_points(g_esp,FC_MODEL_QUAD); }
void fc_guest_resume_fragmaterial_2(void) { model_fragment_allocate(g_esp); }
void fc_guest_resume_fragmaterial_3(void) { model_fragment_shade(g_esp); }
void fc_guest_resume_fragmaterial_4(void) { model_fragment_colour(g_esp,FC_MODEL_FLAT_MONO); }
void fc_guest_resume_fragmaterial_5(void) { model_fragment_colour(g_esp,FC_MODEL_FLAT_RGB); }
void fc_guest_resume_fragmaterial_6(void) { model_fragment_colour(g_esp,FC_MODEL_FACE_MONO); }
void fc_guest_resume_fragmaterial_7(void) { model_fragment_colour(g_esp,FC_MODEL_FACE_RGB); }
void fc_guest_resume_fragmaterial_8(void) { model_fragment_colour(g_esp,FC_MODEL_SPECIAL_RGB); }
void fc_guest_resume_fragmaterial_9(void) {
    modelsvc_store(g_esi+FC_DRAW_COLOUR,g_eax);
    model_material_finish(g_esp,FC_MODEL_FRAGMENT);
}
void fc_guest_resume_fragmaterial_10(void) { model_material_finish(g_esp,FC_MODEL_FRAGMENT); }
void fc_guest_resume_fragmaterial_11(void) { fc_frame_return(g_esp+16); }
void fc_guest_resume_fragmaterial_12(void) { model_fragment_refused(g_esp); }

/* The input command, packet and material table become scratch slots.
   The plain vertex loop reuses the packet slot as its colour cursor. */
enum {
    SURFACE_COMMAND=20, SURFACE_PACKET=24, SURFACE_COUNT=28, SURFACE_NORMALS=32
};

static void model_tint_channels(uint32_t green,int interleaved) {
    g_ecx=fc_frame_low8(g_ecx,fc_model_tint_channel(modelsvc_byte(green)));
    if (interleaved) modelsvc_store8(green,g_ecx);
    g_eax=fc_frame_low8(g_eax,fc_model_tint_channel(modelsvc_byte(green+1)));
    if (!interleaved) modelsvc_store8(green,g_ecx);
    modelsvc_store8(green+1,g_eax);
}

static void model_tint_intensity(uint32_t red) {
    modelsvc_store8(red,g_eax);
    g_eax=fc_frame_low8(g_eax,fc_model_tint_channel(g_eax));
    modelsvc_store8(red+2,g_eax);
    modelsvc_store8(red+1,g_eax);
}

/* Face and vertex RGB lighting pass the same pair of arguments. Only the
   vertex calls push colour before loading the normal table. The two
   register layouts trade places between plain and tinted draws. */
static void model_surface_rgb(uint32_t f,FcModelShade shade,int tinted) {
    int vertex=shade==FC_MODEL_VERTEX_RGB;
    uint32_t colour=modelsvc_word(g_esi);
    if (vertex) MEM32(f-4)=colour;
    uint32_t normals=MEM32(f+SURFACE_NORMALS);
    player_test(0);
    if (!vertex) MEM32(f-4)=colour;
    uint32_t index=modelsvc_byte(g_ebp+8+(vertex?g_ebx:0));
    uint32_t normal=normals+8*index;
    if (vertex==tinted) {
        g_eax=normal;
        g_ecx=index;
        g_edx=normals;
    } else {
        g_eax=normals;
        g_ecx=normal;
        g_edx=index;
    }
    MEM32(f-8)=normal;
    uint32_t site=vertex?(tinted?0x428dd3:0x428f1a):(tinted?0x428d37:0x428e9b);
    modelsvc_call(site,FC_ENTRY(fc_guest_rgblight),f-12,2);
}

static void model_surface_vertices(uint32_t f,FcModelShade shade,int tinted) {
    int rgb=shade==FC_MODEL_VERTEX_RGB;
    g_ebx=MEM8(f+SURFACE_COUNT)-1u;
    if ((int32_t)g_ebx<0) return;
    /* The tinted path walks the green (RGB) or blue (intensity) byte.
       Plain surfaces instead keep the start of the colour in the frame. */
    uint32_t last=fc_draw_colour(g_edi,g_ebx);
    if (tinted) g_edi=last+(rgb?2:3);
    else MEM32(f+SURFACE_PACKET)=last;
    do {
        if (rgb) model_surface_rgb(f,shade,tinted);
        else {
            g_ecx=MEM32(f+SURFACE_NORMALS);
            uint32_t intensity=modelsvc_byte(g_esi+1);
            player_test(0);
            g_eax=modelsvc_byte(g_ebp+8+g_ebx);
            g_edx=g_ecx+8*g_eax;
            MODELSVC_INVOKE(f,tinted?0x428d8a:0x428ed8,FC_ENTRY(fc_guest_monoshade),g_edx,intensity);
        }
        if (tinted) {
            if (rgb) {
                modelsvc_store(g_edi-2,g_eax);
                model_tint_channels(g_edi,1);
            } else model_tint_intensity(g_edi-2);
            g_edi-=4;
        } else {
            g_ecx=MEM32(f+SURFACE_PACKET);
            if (rgb) modelsvc_store(g_ecx,g_eax);
            else modelsvc_store8(g_ecx,g_eax);
            g_ecx-=4;
            MEM32(f+SURFACE_PACKET)=g_ecx;
        }
        g_ebx--;
    } while ((int32_t)g_ebx>=0);
    if (tinted) g_edi=MEM32(f+SURFACE_PACKET);
}

static void model_surface_finish(uint32_t f,int reload) {
    if (reload) g_ebx=fc_frame_low8(g_ebx,MEM8(f+SURFACE_COMMAND));
    model_material_finish(f,FC_MODEL_SURFACE);
}

static void model_surface(uint32_t f,FcModelShade shade,int tinted) {
    uint32_t command=fc_frame_low8(g_ebx,fc_model_surface_command(g_ebx,shade,tinted));
    int reload=0;
    switch (shade) {
    case FC_MODEL_FLAT_MONO:
        g_eax=fc_frame_low8(g_eax,modelsvc_byte(g_esi+1));
        g_ebx=command;
        modelsvc_store8(g_edi+FC_DRAW_COLOUR+tinted,g_eax);
        if (tinted) g_eax=fc_frame_low8(g_eax,fc_model_tint_channel(g_eax));
        MEM8(f+SURFACE_COMMAND)=(uint8_t)g_ebx;
        if (tinted) {
            modelsvc_store8(g_edi+FC_DRAW_COLOUR+3,g_eax);
            modelsvc_store8(g_edi+FC_DRAW_COLOUR+2,g_eax);
        }
        break;
    case FC_MODEL_FLAT_RGB: {
        uint32_t colour=modelsvc_word(g_esi);
        if (tinted) g_edx=colour;
        else g_ecx=colour;
        g_ebx=command;
        modelsvc_store(g_edi+FC_DRAW_COLOUR,colour);
        MEM8(f+SURFACE_COMMAND)=(uint8_t)g_ebx;
        if (tinted) model_tint_channels(g_edi+FC_DRAW_COLOUR+2,0);
        break;
    }
    case FC_MODEL_FACE_MONO: {
        uint32_t normals=MEM32(f+SURFACE_NORMALS);
        uint32_t intensity=modelsvc_byte(g_esi+1);
        if (!tinted) player_test(0);
        uint32_t index=modelsvc_byte(g_ebp+8);
        MEM32(f-4)=intensity;
        uint32_t normal=normals+8*index;
        if (tinted) {
            g_ebx=command;
            fc_frame_test8(g_ebx,g_ebx);
            g_eax=normal;
            g_ecx=index;
            g_edx=normals;
            MEM8(f+SURFACE_COMMAND)=(uint8_t)g_ebx;
        } else {
            g_eax=index;
            g_ecx=normals;
            g_edx=normal;
        }
        MEM32(f-8)=normal;
        modelsvc_call(tinted?0x428d0f:0x428e7b,FC_ENTRY(fc_guest_monoshade),f-12,2);
        if (tinted) model_tint_intensity(g_edi+FC_DRAW_COLOUR+1);
        else modelsvc_store8(g_edi+FC_DRAW_COLOUR,g_eax);
        break;
    }
    case FC_MODEL_FACE_RGB:
        model_surface_rgb(f,shade,tinted);
        modelsvc_store(g_edi+FC_DRAW_COLOUR,g_eax);
        if (tinted) model_tint_channels(g_edi+FC_DRAW_COLOUR+2,0);
        break;
    case FC_MODEL_VERTEX_MONO:
    case FC_MODEL_VERTEX_RGB:
        if (tinted && shade==FC_MODEL_VERTEX_MONO) {
            g_ebx=command;
            MEM8(f+SURFACE_COMMAND)=(uint8_t)g_ebx;
        }
        model_surface_vertices(f,shade,tinted);
        reload=1;
        break;
    case FC_MODEL_SPECIAL_RGB: {
        modelsvc_store8(g_edi+FC_DRAW_BLEND,2);
        uint32_t colour=modelsvc_word(g_esi);
        if (tinted) g_ecx=colour;
        else g_edx=colour;
        g_ebx=command;
        MEM8(f+SURFACE_COMMAND)=(uint8_t)g_ebx;
        modelsvc_store(g_edi+FC_DRAW_COLOUR,colour);
        if (tinted) model_tint_channels(g_edi+FC_DRAW_COLOUR+2,0);
        else reload=1;
        break;
    }
    case FC_MODEL_KEEP_COLOUR: break;
    }
    model_surface_finish(f,reload);
}

void fc_guest_modelmaterial(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebp=MEM32(sp+4);
    g_edx=MEM32(sp+12);
    g_ebx=fc_frame_low8(g_ebx,modelsvc_byte(g_ebp));
    uint32_t command=modelsvc_word(g_ebp);
    g_edi=MEM32(sp+8);
    MEM8(f+SURFACE_COMMAND)=(uint8_t)g_ebx;
    MEM8(f+SURFACE_COUNT)=g_ebx&7;
    int tinted=MEM32(sp+20)!=0;
    g_esi=g_edx+(command>>16);
    modelsvc_store8(g_edi+FC_DRAW_BLEND,1);
    if (tinted) g_ecx=fc_frame_low8(g_ecx,g_ebx)>>4;
    else g_edx=fc_frame_low8(g_edx,g_ebx)>>4;
    FcModelShade shade=fc_model_shade(g_ebx);
    g_eax=shade;
    if (shade!=FC_MODEL_KEEP_COLOUR) FC_SWITCH((tinted?0x428ff0:0x42900c)+4*g_eax);
    model_surface(f,shade,tinted);
}

void fc_guest_resume_modelmaterial_0(void) { model_surface(g_esp,FC_MODEL_FLAT_MONO,1); }
void fc_guest_resume_modelmaterial_1(void) { model_surface(g_esp,FC_MODEL_FLAT_RGB,1); }
void fc_guest_resume_modelmaterial_2(void) { model_surface(g_esp,FC_MODEL_FACE_MONO,1); }
void fc_guest_resume_modelmaterial_3(void) { model_surface(g_esp,FC_MODEL_FACE_RGB,1); }
void fc_guest_resume_modelmaterial_4(void) { model_surface(g_esp,FC_MODEL_VERTEX_MONO,1); }
void fc_guest_resume_modelmaterial_5(void) { model_surface(g_esp,FC_MODEL_VERTEX_RGB,1); }
void fc_guest_resume_modelmaterial_6(void) { model_surface(g_esp,FC_MODEL_SPECIAL_RGB,1); }
void fc_guest_resume_modelmaterial_7(void) {
    model_tint_channels(g_edi+FC_DRAW_COLOUR+2,0);
    model_surface_finish(g_esp,1);
}
void fc_guest_resume_modelmaterial_8(void) { model_surface(g_esp,FC_MODEL_FLAT_MONO,0); }
void fc_guest_resume_modelmaterial_9(void) { model_surface(g_esp,FC_MODEL_FLAT_RGB,0); }
void fc_guest_resume_modelmaterial_10(void) { model_surface(g_esp,FC_MODEL_FACE_MONO,0); }
void fc_guest_resume_modelmaterial_11(void) { model_surface(g_esp,FC_MODEL_FACE_RGB,0); }
void fc_guest_resume_modelmaterial_12(void) { model_surface(g_esp,FC_MODEL_VERTEX_MONO,0); }
void fc_guest_resume_modelmaterial_13(void) { model_surface(g_esp,FC_MODEL_VERTEX_RGB,0); }
void fc_guest_resume_modelmaterial_14(void) { model_surface(g_esp,FC_MODEL_SPECIAL_RGB,0); }
void fc_guest_resume_modelmaterial_15(void) { model_surface_finish(g_esp,1); }
void fc_guest_resume_modelmaterial_16(void) { model_surface_finish(g_esp,0); }

static uint32_t model_incident(uint32_t point,uint32_t eye) {
    uint32_t vertex=modelsvc_i16(point);
    uint32_t component=modelsvc_word(eye)-(vertex<<4);
    return (uint32_t)(int16_t)fc_asr32(component,4);
}

void fc_guest_reflectuv(void) {
    uint32_t sp=g_esp,f=sp-28;
    uint32_t point=MEM32(sp+4),normal=MEM32(sp+8),eye=MEM32(sp+12);
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    FcModelVector incident;
    incident.x=model_incident(point,eye);
    MEM32(f)=g_edi;
    incident.y=model_incident(point+2,eye+4);
    MEM32(f-4)=1;
    incident.z=model_incident(point+4,eye+8);
    g_ebx=modelsvc_i16(normal+4);
    g_edi=modelsvc_i16(normal);
    uint32_t ny=modelsvc_i16(normal+2);
    uint32_t view=sp-16,reflected=sp-8;
    MEM16(view+2)=incident.y;
    MEM16(view+4)=incident.z;
    MEM16(view)=incident.x;
    FcModelVector result=fc_model_reflect(incident,(FcModelVector){g_edi,ny,g_ebx});
    g_esi=(uint16_t)incident.y|(incident.z<<16);
    MEM16(reflected)=result.x;
    MEM16(reflected+2)=result.y;
    /* The PC subtracts a complete word here, including the two untouched
       high bytes of the short vector. Retain the resulting guest flags. */
    player_sub(result.z+incident.z,MEM32(view+4));
    MEM16(reflected+4)=result.z;
    g_eax=reflected;
    g_edx=view;
    g_ecx=MEM32(sp+20);
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    modelsvc_call(0x429208,FC_ENTRY(fc_guest_model_vector),f-20,4);
    uint32_t x=(uint32_t)(int16_t)MEM16(view);
    uint32_t y=(uint32_t)(int16_t)MEM16(view+2);
    uint32_t z=(uint32_t)(int16_t)MEM16(view+4);
    g_esi=y*y;
    uint32_t norm=fc_asr32(x*x+g_esi+z*z,12);
    g_ecx=g_edx=4096;
    if ((int32_t)norm>0) {
        g_eax=norm<<4;
        player_shift(g_eax,(norm>>28)&1);
        MODELSVC_INVOKE(f,0x429242,FC_ENTRY(fc_guest_inverse),g_eax);
        uint32_t reciprocal=fc_asr32(g_eax,4);
        x=(uint32_t)(int16_t)MEM16(view);
        z=(uint32_t)(int16_t)MEM16(view+4);
        g_ecx=4096+fc_asr32(x*reciprocal,12);
        g_edx=4096+fc_asr32(z*reciprocal,12);
    }
    g_eax=MEM32(sp+16);
    g_ecx=fc_model_atlas(g_ecx,1);
    g_edx=fc_model_atlas(g_edx,125);
    modelsvc_store8(g_eax,g_ecx);
    modelsvc_store8(g_eax+1,g_edx);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    player_add(sp-16,16);
    g_esp=sp+4;
}

static void model_reflect_vertex(uint32_t f,unsigned i) {
    static const uint32_t sites[]={0x429069,0x429095,0x4290c1,0x4290fe};
    uint32_t eye=MEM32(f+40),uv=g_esi+8+2*i;
    if (!i || i==3) MEM32(f-4)=g_ebp;
    if (!i) MEM32(f-8)=uv;
    uint32_t index=modelsvc_byte(g_edi+8+i);
    if (!i) g_ebx=fc_frame_low8(g_ebx,modelsvc_byte(g_edi));
    if (i==1 || i==2) MEM32(f-4)=g_ebp;
    if (i) MEM32(f-8)=uv;
    uint32_t normals=MEM32(f+32);
    MEM32(f-12)=eye;
    uint32_t points=MEM32(f+36);
    MEM32(f-16)=normals+8*index;
    uint32_t point=modelsvc_byte(g_edi+4+i);
    uint32_t address=points+8*point;
    MEM32(f-20)=address;
    if (i==1) {
        g_eax=address;
        g_ecx=point;
        g_edx=points;
    } else if (i==2) {
        g_edx=address;
        g_eax=point;
        g_ecx=points;
    } else {
        g_eax=points;
        g_ecx=address;
        g_edx=point;
    }
    if (!i) {
        fc_frame_test8(g_ebx,7);
        g_ebx=fc_frame_low8(g_ebx,g_ebx&7);
    } else player_test(0);
    modelsvc_call(sites[i],FC_ENTRY(fc_guest_reflectuv),f-24,5);
}

void fc_guest_reflectpacket(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebp=MEM32(sp+4);
    g_esi=MEM32(sp+12);
    g_edi=MEM32(sp+8);
    for (unsigned i=0;i<3;i++) model_reflect_vertex(f,i);
    for (unsigned i=0;i<3;i++) modelsvc_store8(g_esi+24+4*i,128);
    int quad=(uint8_t)g_ebx==4;
    if (quad) {
        model_reflect_vertex(f,3);
        modelsvc_store8(g_esi+36,128);
    }
    /* Leave the packet's incoming blend class byte alone. */
    modelsvc_store8(g_esi+4,modelsvc_byte(MODEL_REFLECTION)|(quad?0x84:0x83));
    g_eax=modelsvc_word(MODEL_REFLECTION_IMAGE);
    modelsvc_store(g_esi+16,modelsvc_word(g_eax+48)+0x4000);
    g_edx=modelsvc_word(g_eax+36)>>16;
    fc_frame_test8(g_edx,15);
    g_edx&=0xff0f;
    modelsvc_store8(g_esi+5,g_edx);
    g_ecx=modelsvc_word(g_eax+40);
    modelsvc_store(g_esi+20,g_ecx);
    g_edx=fc_frame_low8(g_edx,modelsvc_byte(g_eax+36));
    modelsvc_store8(g_esi+7,g_edx);
    fc_frame_return(sp);
}

void fc_guest_modelview(void) {
    uint32_t sp=g_esp,f=sp-16;
    g_eax=MEM32(sp+4);
    fc_frame_save(sp);
    g_esi=g_eax+PC_MATRIX_X;
    g_edx=modelsvc_word(MODEL_CAMERA);
    MEM32(f-4)=4;

    /* The three saved registers carry the world translation across
       camera composition. Restore it even for an overlapping output. */
    PcModelView view=pc_model_relative(&model_fields,g_esi,g_edx);
    g_edi=view.saved.x;
    g_ebx=view.saved.y;
    g_ebp=view.saved.z;
    g_ecx=view.last_shift;
    g_edx=MEM32(sp+8);
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_eax;
    uint32_t camera=modelsvc_word(MODEL_CAMERA);
    player_add(camera,PC_VIEW_MATRIX);
    g_eax=camera+PC_VIEW_MATRIX;
    MEM32(f-16)=g_eax;
    modelsvc_call(0x43481d,FC_ENTRY(fc_guest_transform_many),f-20,4);
    pc_model_restore(&model_fields,g_esi,(FcModelVector){g_edi,g_ebx,g_ebp});
    fc_frame_return(sp);
}

void fc_guest_modellight(void) {
    uint32_t sp=g_esp,matrix=MEM32(sp+4),light=MEM32(sp+8);
    fc_frame_save(sp);
    FcModelVector direction,axis;
    direction.x=modelsvc_word(light);
    direction.y=modelsvc_word(light+4);
    direction.z=modelsvc_word(light+8);
    g_ecx=fc_asr32(direction.x,2);
    g_edx=fc_asr32(direction.y,2);

    /* Capture the light once. Each output may overwrite a later row
       of the matrix. Preserve the three distinct column read orders. */
    axis.z=modelsvc_word(matrix+8);
    axis.y=modelsvc_word(matrix+4);
    axis.x=modelsvc_word(matrix);
    FcModelLightRow row=fc_model_light_row(axis,direction);
    uint32_t output=MEM32(sp+12);
    modelsvc_store(output,row.value);
    axis.y=modelsvc_word(matrix+16);
    axis.z=modelsvc_word(matrix+20);
    axis.x=modelsvc_word(matrix+12);
    row=fc_model_light_row(axis,direction);
    modelsvc_store(output+4,row.value);
    axis.z=modelsvc_word(matrix+32);
    axis.x=modelsvc_word(matrix+24);
    axis.y=modelsvc_word(matrix+28);
    row=fc_model_light_row(axis,direction);
    g_eax=row.y_product;
    player_shift(row.value,row.carry);
    modelsvc_store(output+8,row.value);
    fc_frame_return(sp);
}

/* ESI points at the descriptor, EBP at its channel array and EDI
   carries the signed frame. Only the final indexed translation leaves
   its sample index in EDX for the composition call. */
static uint32_t model_part_value(FcModelComponent component) {
    uint32_t raw=modelsvc_half(g_esi+pc_model_component_offset(component));
    FcModelSample sample=fc_model_sample(component,g_ebx,raw,g_edi);
    fc_frame_test8(g_ebx,sample.selector);
    if (!sample.indexed) return sample.constant;
    if (component==FC_MODEL_MOVE_Z) g_edx=sample.index;
    player_add(raw,g_edi);
    return modelsvc_i16(g_ebp+2*sample.index);
}

/* The preceding slot supplies the parent. The composition child
   transforms the local displacement, then we add the parent's origin. */
static void model_inherit_parent(uint32_t parent,uint32_t child) {
    g_edx=modelsvc_word(parent+PC_MATRIX_X);
    uint32_t x=modelsvc_word(child+PC_MATRIX_X);
    uint32_t y=modelsvc_word(child+PC_MATRIX_Y);
    modelsvc_store(child+PC_MATRIX_X,x+g_edx);
    y+=modelsvc_word(parent+PC_MATRIX_Y);
    g_eax=modelsvc_word(child+PC_MATRIX_Z);
    modelsvc_store(child+PC_MATRIX_Y,y);
    g_ecx=modelsvc_word(parent+PC_MATRIX_Z);
    g_eax+=g_ecx;
    modelsvc_store(child+PC_MATRIX_Z,g_eax);
}

void fc_guest_partpose(void) {
    uint32_t sp=g_esp,local=sp-PC_MATRIX_BYTES,f=local-16;
    fc_frame_save(local);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+16);
    g_ebx=modelsvc_byte(g_esi+PC_MODEL_SELECTORS);

    /* Rotation reads Z,Y,X and calls in X,Y,Z order. Translation is
       sampled after the rotation child, using the original selectors. */
    MEM32(sp+8)=model_part_value(FC_MODEL_TURN_Z);
    g_ecx=model_part_value(FC_MODEL_TURN_Y);
    g_eax=model_part_value(FC_MODEL_TURN_X);
    g_edx=MEM32(sp+8);
    MODELSVC_INVOKE(f,0x4283f4,FC_ENTRY(fc_guest_localbasis),g_eax,g_ecx,g_edx,local);
    MEM32(local+PC_MATRIX_X)=fc_model_displacement(model_part_value(FC_MODEL_MOVE_X));
    MEM32(local+PC_MATRIX_Y)=fc_model_displacement(model_part_value(FC_MODEL_MOVE_Y));
    MEM32(local+PC_MATRIX_Z)=fc_model_displacement(model_part_value(FC_MODEL_MOVE_Z));

    uint32_t slot=MEM32(sp+4);
    PcModelSlot part=pc_model_slot(MODEL_TRANSFORMS,slot);
    g_eax=part.offset;
    player_shift(g_eax,((3*slot)>>28)&1);
    g_ecx=local;
    g_esi=part.matrix;
    g_edi=part.parent;
    MODELSVC_INVOKE(f,0x428475,FC_ENTRY(fc_guest_transform_many),part.parent,local,part.matrix,4);
    model_inherit_parent(g_edi,g_esi);
    model_finish(f,PC_MATRIX_BYTES);
}

/* The piece reads all three output words before the first store,
   unlike model_inherit_parent. Camera and output can overlap. */
static void model_piece_origin(uint32_t f,uint32_t camera,uint32_t out) {
    uint32_t base=modelsvc_word(camera+PC_MATRIX_X);
    uint32_t tx=modelsvc_word(out+PC_MATRIX_X);
    uint32_t ty=modelsvc_word(out+PC_MATRIX_Y);
    g_ecx=modelsvc_word(out+PC_MATRIX_Z);
    modelsvc_store(out+PC_MATRIX_X,tx+base);
    g_edx=modelsvc_word(camera+PC_MATRIX_Y);
    modelsvc_store(out+PC_MATRIX_Y,ty+g_edx);
    g_eax=modelsvc_word(camera+PC_MATRIX_Z);
    g_ecx+=g_eax;
    g_edi=MEM32(f);
    modelsvc_store(out+PC_MATRIX_Z,g_ecx);
}

void fc_guest_piecepose(void) {
    uint32_t sp=g_esp,local=sp-2*PC_MATRIX_BYTES,composed=local+PC_MATRIX_BYTES,f=local-8;
    player_sub(sp,2*PC_MATRIX_BYTES);
    MEM32(local-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=local;
    MEM32(f)=g_edi;

    /* Rotate the detached motion, then apply it to the posed part.
       This translation belongs to the moving piece itself. */
    g_ecx=modelsvc_i16(g_esi+PC_PIECE_TURN_Y);
    g_edx=modelsvc_i16(g_esi+PC_PIECE_TURN_X);
    MODELSVC_INVOKE(f,0x42952a,FC_ENTRY(fc_guest_localbasis),g_edx,g_ecx,0,local);
    uint32_t x=modelsvc_i16(g_esi+PC_PIECE_X);
    uint32_t y=modelsvc_i16(g_esi+PC_PIECE_Y);
    uint32_t z=modelsvc_i16(g_esi+PC_PIECE_Z);
    MEM32(local+PC_MATRIX_X)=fc_model_displacement(x);
    MEM32(local+PC_MATRIX_Y)=fc_model_displacement(y);
    MEM32(local+PC_MATRIX_Z)=fc_model_displacement(z);
    player_shift(fc_model_displacement(z),(z>>28)&1);
    uint32_t posed_part=MEM32(sp+8);
    g_ecx=posed_part;
    g_eax=composed;
    g_edx=local;
    MODELSVC_INVOKE(f,0x429563,FC_ENTRY(fc_guest_transform_many),local,posed_part,composed,4);
    MEM32(composed+PC_MATRIX_X)+=MEM32(local+PC_MATRIX_X);
    MEM32(composed+PC_MATRIX_Y)+=MEM32(local+PC_MATRIX_Y);

    /* The camera composes last. Publish the Z addition after writing
       the arguments and before entering the composition child. */
    g_edi=MEM32(sp+16);
    g_esi=MEM32(sp+12);
    g_edx=MEM32(local+PC_MATRIX_Z);
    g_ecx=MEM32(composed+PC_MATRIX_Z);
    player_add(g_ecx,g_edx);
    g_ecx+=g_edx;
    g_eax=composed;
    MEM32(f-4)=4;
    MEM32(f-8)=g_esi;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_edi;
    MEM32(composed+PC_MATRIX_Z)=g_ecx;
    modelsvc_call(0x4295a9,FC_ENTRY(fc_guest_transform_many),f-20,4);
    model_piece_origin(f,g_edi,g_esi);
    g_esi=MEM32(local-4);
    player_add(local,2*PC_MATRIX_BYTES);
    g_esp=sp+4;
}

/* Both loops resample the descriptor after clipping. Only the low
   return byte changes. The high bit ends the list after this part. */
static int model_parts_done(void) {
    g_eax=fc_frame_low8(g_eax,modelsvc_byte(g_esi+PC_MODEL_SELECTORS));
    return fc_model_last_part(g_eax);
}

/* Attached frame slots, in bytes. Projection and clipping may update
   these slots through overlapping output buffers. */
enum {
    PREP_POINTS=16, PREP_CLIP=20, PREP_COUNT=24,
    PREP_BOUNDS=28, PREP_INSTANCE=40
};

static int model_visible(uint32_t f) {
    uint32_t features=modelsvc_word(g_edi+PC_MODEL_FEATURES);
    fc_frame_test32(features,PC_MODEL_ARTICULATED);
    g_esi=fc_model_fixed_frame(features)?0:modelsvc_i16(g_ebx+PC_SHAPE_FRAME);
    g_eax=g_ebx+PC_SHAPE_BASIS;
    MODELSVC_INVOKE(f,0x428115,FC_ENTRY(fc_guest_modelview),g_eax,MODEL_TRANSFORMS);

    /* Use the live model pointer for the box table after modelview.
       Keep the earlier frame in ESI for the rigid geometry path. */
    g_eax=modelsvc_word(g_ebx+PC_SHAPE_MODEL);
    MEM32(f-4)=1;
    MEM32(f-8)=f+PREP_BOUNDS;
    g_ecx=modelsvc_word(g_eax+PC_MODEL_BOXES);
    player_shift(g_esi<<PC_BOX_POSE_SHIFT,(g_esi>>(32-PC_BOX_POSE_SHIFT))&1);
    g_edx=pc_contact_boxes(g_ecx,g_esi);
    MEM32(f-12)=g_edx;
    MEM32(f-16)=MODEL_TRANSFORMS;
    modelsvc_call(0x428138,FC_ENTRY(fc_guest_model_local),f-20,4);
    g_eax=modelsvc_word(g_ebx+PC_SHAPE_VOLUME_RADIUS);
    g_ecx=f+PREP_BOUNDS;
    MODELSVC_INVOKE(f,0x428149,FC_ENTRY(fc_guest_clipcenter),g_ecx,g_eax);
    return fc_model_bounds_visible(g_eax);
}

/* Rigid models transform the light once, retain the selected normal
   block and project every vertex in that same animation frame. */
static void model_rigid_frame(uint32_t f) {
    MODELSVC_INVOKE(f,0x428329,FC_ENTRY(fc_guest_modellight),MODEL_TRANSFORMS,MODEL_BASE_LIGHT,MODEL_LIGHT);
    uint32_t offset=pc_model_frame_offset(g_esi);
    g_ecx=modelsvc_word(g_edi+PC_MODEL_NORMALS);
    g_edx=modelsvc_word(g_ecx+offset)+4;
    modelsvc_store(MODEL_NORMALS,g_edx);
    g_ecx=modelsvc_word(g_edi+PC_MODEL_VERTICES);
    uint32_t block=modelsvc_word(g_ecx+offset);
    g_esi=modelsvc_word(block);
    player_add(block,4);
    g_eax=block+4;
    MEM32(f-4)=g_esi;
    MEM32(f-8)=g_ebp;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=MODEL_TRANSFORMS;
    modelsvc_store(MODEL_VERTEX_BASE,g_eax);
    modelsvc_call(0x42835f,FC_ENTRY(fc_guest_model_local),f-20,4);
    g_edx=MEM32(f+PREP_CLIP);
    MODELSVC_INVOKE(f,0x42836e,FC_ENTRY(fc_guest_projectpoints),g_ebp,g_edx,g_esi);
}

/* Partpose takes the slot, descriptor, channels and live signed frame.
   The first descriptor and the loop have distinct register handoffs
   and read the channel table and frame in opposite orders. */
static void model_attached_pose(uint32_t f,int first) {
    player_test(0);
    if (first) {
        g_ecx=modelsvc_word(g_edi+PC_MODEL_POSE_CHANNELS);
        g_eax=modelsvc_i16(g_ebx+PC_SHAPE_FRAME);
        MEM32(f-4)=g_eax;
        g_edx=modelsvc_byte(g_esi+PC_MODEL_SLOT);
        g_ebp=g_edx;
        MEM32(f-8)=g_ecx;
    } else {
        g_ecx=modelsvc_i16(g_ebx+PC_SHAPE_FRAME);
        g_edx=modelsvc_word(g_edi+PC_MODEL_POSE_CHANNELS);
        g_esi+=PC_MODEL_DESCRIPTOR_BYTES;
        MEM32(f-4)=g_ecx;
        g_eax=modelsvc_byte(g_esi+PC_MODEL_SLOT);
        g_ebp=g_eax;
        MEM32(f-8)=g_edx;
    }
    MEM32(f-12)=g_esi;
    MEM32(f-16)=g_ebp;
    modelsvc_call(first?0x4281d0:0x428281,FC_ENTRY(fc_guest_partpose),f-20,4);
}

static void model_part_normals(uint32_t f,int first) {
    uint32_t start=modelsvc_byte(g_esi+PC_MODEL_NORMAL_START);
    uint32_t count=modelsvc_byte(g_esi+PC_MODEL_NORMAL_COUNT);
    PcModelRange normals=pc_model_range(PC_MODEL_NORMAL_DATA,start,count);
    g_ebp=pc_model_slot(MODEL_TRANSFORMS,g_ebp).matrix;
    player_shift(normals.offset,0);
    MEM32(f-4)=normals.count;
    uint32_t table=modelsvc_word(g_edi+PC_MODEL_NORMALS);
    MEM32(f-8)=normals.destination;
    uint32_t block=modelsvc_word(table+4);
    uint32_t data=pc_model_source(block,normals);
    g_eax=first?data:normals.offset;
    g_ecx=first?table:block;
    g_edx=first?block:data;
    MEM32(f-12)=data;
    MEM32(f-16)=g_ebp;
    modelsvc_call(first?0x428206:0x4282b7,FC_ENTRY(fc_guest_model_vector),f-20,4);
}

static void model_part_points(uint32_t f,int first) {
    uint32_t table=modelsvc_word(g_edi+PC_MODEL_VERTICES);
    uint32_t count,start;
    if (first) {
        count=modelsvc_byte(g_esi+PC_MODEL_POINT_COUNT);
        MEM32(f+PREP_COUNT)=count;
        start=modelsvc_byte(g_esi+PC_MODEL_POINT_START);
    } else {
        start=modelsvc_byte(g_esi+PC_MODEL_POINT_START);
        count=modelsvc_byte(g_esi+PC_MODEL_POINT_COUNT);
        g_ebx=count;
    }
    uint32_t projected=MEM32(f+PREP_POINTS);
    PcModelRange points=pc_model_range(projected,start,count);
    g_eax=points.offset;
    player_add(projected,g_eax);
    MEM32(f-4)=points.count;
    MEM32(f-8)=points.destination;
    g_ecx=modelsvc_word(table+4);
    g_edx=pc_model_source(g_ecx,points);
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_ebp;
    modelsvc_call(first?0x428233:0x4282e0,FC_ENTRY(fc_guest_model_local),f-20,4);

    /* The transform can replace the clip start. Only the first count
       crosses the call in scratch memory. */
    if (first) count=MEM32(f+PREP_COUNT);
    uint32_t masks=MEM32(f+PREP_CLIP);
    start=modelsvc_byte(g_esi+PC_MODEL_POINT_START);
    projected=MEM32(f+PREP_POINTS);
    PcModelClip clip=pc_model_clip(projected,masks,start);
    player_add(masks,start);
    g_eax=first?start:clip.points;
    g_ecx=first?projected:clip.masks;
    g_edx=first?clip.points:projected;
    MODELSVC_INVOKE(f,first?0x428254:0x4282fd,FC_ENTRY(fc_guest_projectpoints),clip.points,clip.masks,count);
}

/* Articulated meshes share frame-zero geometry and the base light.
   Transform each descriptor's normals and points into shared scratch. */
static void model_articulated_frame(uint32_t f) {
    uint32_t table=modelsvc_word(g_edi+PC_MODEL_VERTICES);
    uint32_t x=modelsvc_word(MODEL_BASE_LIGHT);
    uint32_t vertices=modelsvc_word(table+4);
    uint32_t y=modelsvc_word(MODEL_BASE_LIGHT+4);
    modelsvc_store(MODEL_VERTEX_BASE,vertices+4);
    uint32_t z=modelsvc_word(MODEL_BASE_LIGHT+8);
    g_esi=modelsvc_word(g_edi+PC_MODEL_HIERARCHY);
    modelsvc_store(MODEL_NORMALS,PC_MODEL_NORMAL_DATA);
    modelsvc_store(MODEL_LIGHT,x);
    modelsvc_store(MODEL_LIGHT+4,y);
    modelsvc_store(MODEL_LIGHT+8,z);
    for (int first=1;;first=0) {
        model_attached_pose(f,first);
        model_part_normals(f,first);
        model_part_points(f,first);
        if (model_parts_done()) break;
        /* The loop used the instance register for the point count. */
        if (!first) g_ebx=MEM32(f+PREP_INSTANCE);
    }
}

void fc_guest_modelprepare(void) {
    uint32_t sp=g_esp,f=sp-36;
    fc_frame_save(sp-20);
    g_ebx=MEM32(sp+4);
    g_edi=modelsvc_word(g_ebx+PC_SHAPE_MODEL);
    int visible=model_visible(f);
    if (visible) {
        /* Reload features from the original resource after clipping.
           Geometry can now choose a different path from the bounds. */
        uint32_t features=modelsvc_word(g_edi+PC_MODEL_FEATURES);
        g_eax=features;
        g_edx=modelsvc_word(MODEL_CLIP);
        g_ebp=modelsvc_word(MODEL_POINTS);
        MEM32(f+PREP_CLIP)=g_edx;
        MEM32(f+PREP_POINTS)=g_ebp;
        fc_frame_test32(features,PC_MODEL_ARTICULATED);
        if (fc_model_geometry_path(features)==FC_MODEL_PARTS) model_articulated_frame(f);
        else model_rigid_frame(f);
    }
    g_eax=fc_frame_low8(g_eax,visible);
    model_finish(f,20);
}

/* Detached pieces keep two matrices on this call's stack. The first
   holds one moving part, the second the camera-relative instance. */
enum {
    PIECE_CLIP=16, PIECE_MATRIX=20, PIECE_VIEW=PIECE_MATRIX+PC_MATRIX_BYTES,
    PIECE_INSTANCE=120, PIECE_MOTION=124
};

static void model_piece_pose(uint32_t f,int first) {
    /* Advance motion and hierarchy in lockstep. Partpose still uses
       the live instance frame for the underlying animation. */
    player_test(0);
    if (first) {
        g_eax=MEM32(f+PIECE_INSTANCE);
        g_edi=modelsvc_byte(g_esi+PC_MODEL_SLOT);
        g_ecx=modelsvc_i16(g_eax+PC_SHAPE_FRAME);
        g_edx=modelsvc_word(g_ebp+PC_MODEL_POSE_CHANNELS);
        MODELSVC_INVOKE(f,0x429382,FC_ENTRY(fc_guest_partpose),g_edi,g_esi,g_edx,g_ecx);
    } else {
        uint32_t motion=MEM32(f+PIECE_MOTION)+PC_PIECE_MOTION_BYTES;
        g_esi+=PC_MODEL_DESCRIPTOR_BYTES;
        g_edi=modelsvc_byte(g_esi+PC_MODEL_SLOT);
        MEM32(f+PIECE_MOTION)=motion;
        g_ecx=MEM32(f+PIECE_INSTANCE);
        g_eax=modelsvc_word(g_ebp+PC_MODEL_POSE_CHANNELS);
        g_edx=modelsvc_i16(g_ecx+PC_SHAPE_FRAME);
        MODELSVC_INVOKE(f,0x429451,FC_ENTRY(fc_guest_partpose),g_edi,g_esi,g_eax,g_edx);
    }

    /* Piecepose composes motion with the posed slot, then the view. */
    PcModelSlot part=pc_model_slot(MODEL_TRANSFORMS,g_edi);
    uint32_t motion=MEM32(f+PIECE_MOTION);
    player_add(part.offset,MODEL_TRANSFORMS);
    if (first) {
        g_eax=motion;
        g_ecx=f+PIECE_MATRIX;
        g_edx=part.matrix;
    } else {
        g_eax=part.matrix;
        g_ecx=motion;
        g_edx=f+PIECE_MATRIX;
    }
    MODELSVC_INVOKE(f,first?0x4293a9:0x429477,FC_ENTRY(fc_guest_piecepose),motion,part.matrix,f+PIECE_MATRIX,f+PIECE_VIEW);
}

static void model_piece_normals(uint32_t f,int first) {
    uint32_t start=modelsvc_byte(g_esi+PC_MODEL_NORMAL_START);
    uint32_t count=modelsvc_byte(g_esi+PC_MODEL_NORMAL_COUNT);
    PcModelRange normals=pc_model_range(PC_MODEL_NORMAL_DATA,start,count);
    player_shift(normals.offset,0);
    MEM32(f-4)=normals.count;
    uint32_t table=modelsvc_word(g_ebp+PC_MODEL_NORMALS);
    MEM32(f-8)=normals.destination;
    uint32_t block=modelsvc_word(table+4);
    uint32_t source=pc_model_source(block,normals);
    g_eax=first?source:f+PIECE_MATRIX;
    g_ecx=first?f+PIECE_MATRIX:block;
    g_edx=first?block:source;
    MEM32(f-12)=source;
    MEM32(f-16)=f+PIECE_MATRIX;
    modelsvc_call(first?0x4293d6:0x4294a4,FC_ENTRY(fc_guest_model_vector),f-20,4);
}

static void model_piece_points(uint32_t f,int first) {
    uint32_t start=modelsvc_byte(g_esi+PC_MODEL_POINT_START);
    g_edi=modelsvc_byte(g_esi+PC_MODEL_POINT_COUNT);
    uint32_t table=modelsvc_word(g_ebp+PC_MODEL_VERTICES);
    PcModelRange points=pc_model_range(g_ebx,start,g_edi);
    /* In the loop, normal-call cleanup is the last arithmetic observed
       by the next child. The initial descriptor shifts after cleanup. */
    if (first) player_shift(points.offset,0);
    MEM32(f-4)=points.count;
    MEM32(f-8)=points.destination;
    uint32_t block=modelsvc_word(table+4);
    uint32_t source=pc_model_source(block,points);
    g_eax=first?f+PIECE_MATRIX:source;
    g_ecx=first?block:f+PIECE_MATRIX;
    g_edx=first?source:block;
    MEM32(f-12)=source;
    MEM32(f-16)=f+PIECE_MATRIX;
    modelsvc_call(first?0x429402:0x4294d0,FC_ENTRY(fc_guest_model_local),f-20,4);

    uint32_t masks=MEM32(f+PIECE_CLIP);
    start=modelsvc_byte(g_esi+PC_MODEL_POINT_START);
    PcModelClip clip=pc_model_clip(g_ebx,masks,start);
    player_add(masks,start);
    g_eax=first?start:clip.points;
    if (first) {
        g_ecx=clip.masks;
        g_edx=clip.points;
    } else g_edx=clip.masks;
    MODELSVC_INVOKE(f,first?0x42941b:0x4294e9,FC_ENTRY(fc_guest_projectpoints),clip.points,clip.masks,g_edi);
}

void fc_guest_pieceprepare(void) {
    uint32_t sp=g_esp,f=sp-116,instance=MEM32(sp+4);
    fc_frame_save(sp-100);
    g_ebp=modelsvc_word(instance+PC_SHAPE_MODEL);
    g_ecx=f+PIECE_VIEW;
    g_eax=instance+PC_SHAPE_BASIS;
    player_add(instance,PC_SHAPE_BASIS);
    MODELSVC_INVOKE(f,0x429306,FC_ENTRY(fc_guest_modelview),g_eax,g_ecx);

    /* Detached animation starts from identity. Keep each word read
       adjacent to its store, then bind the frame-zero geometry. */
    uint32_t masks=modelsvc_word(MODEL_CLIP);
    for (unsigned i=0;i<PC_MATRIX_BYTES;i+=4)
        modelsvc_store(MODEL_TRANSFORMS+i,modelsvc_word(PC_MODEL_IDENTITY+i));
    uint32_t table=modelsvc_word(g_ebp+PC_MODEL_VERTICES);
    MEM32(f+PIECE_CLIP)=masks;
    uint32_t x=modelsvc_word(MODEL_BASE_LIGHT);
    g_ebx=modelsvc_word(MODEL_POINTS);
    uint32_t vertices=modelsvc_word(table+4);
    uint32_t y=modelsvc_word(MODEL_BASE_LIGHT+4);
    modelsvc_store(MODEL_VERTEX_BASE,vertices+4);
    g_esi=modelsvc_word(g_ebp+PC_MODEL_HIERARCHY);
    uint32_t z=modelsvc_word(MODEL_BASE_LIGHT+8);
    modelsvc_store(MODEL_LIGHT+4,y);
    modelsvc_store(MODEL_LIGHT,x);
    modelsvc_store(MODEL_NORMALS,PC_MODEL_NORMAL_DATA);
    modelsvc_store(MODEL_LIGHT+8,z);
    for (int first=1;;first=0) {
        model_piece_pose(f,first);
        model_piece_normals(f,first);
        model_piece_points(f,first);
        if (model_parts_done()) break;
    }
    model_finish(f,100);
}

/* Prepare all moving pieces before reading the submission arguments.
   Piecepackets supplies the high return bytes. Report success in AL. */
void fc_guest_piecedraw(void) {
    uint32_t sp=g_esp,f=sp-4;
    g_eax=MEM32(sp+12);
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    MODELSVC_INVOKE(f,0x4292cb,FC_ENTRY(fc_guest_pieceprepare),g_esi,g_eax);
    g_ecx=MEM32(sp+8);
    g_edx=MEM32(sp+16);
    MODELSVC_INVOKE(f,0x4292de,FC_ENTRY(fc_guest_piecepackets),g_esi,g_edx,g_ecx);
    g_eax=fc_frame_low8(g_eax,1);
    g_esi=MEM32(f);
    g_esp=sp+4;
}

static uint32_t model_divide(uint32_t numerator,uint32_t denominator,uint32_t *remainder) {
    int64_t value=(int32_t)numerator,scale=(int32_t)denominator;
    if (remainder) *remainder=scale?(uint32_t)(value%scale):0;
    return scale?(uint32_t)(value/scale):0;
}

static int model_glow_begin(uint32_t sp,uint32_t depth_slot,int star) {
    g_eax=MEM32(sp+4);
    g_ecx=modelsvc_i16(g_eax+4);
    g_edx=g_ecx-MEM32(sp+24);
    MEM32(depth_slot)=g_edx;
    if ((int32_t)g_edx<=0) return 0;
    g_esi=modelsvc_i16(g_eax);
    g_edi=modelsvc_i16(g_eax+2);
    uint32_t radius=model_divide(MEM32(sp+20)<<12,g_ecx,NULL);
    MEM32(sp+20)=radius;
    g_ebp=fc_glow_samples(radius,MEM32(sp+16),star);
    uint32_t fill=sp+(star?12:8);
    uint32_t edge=MEM32(sp+(star?8:12));
    if (star) MEM32(sp+16)=g_ebp;
    MEM32(fill)&=~255u;
    uint32_t remaining=g_ebp-1;
    do {
        g_ebx=modelsvc_word(FC_DRAW_CURSOR);
        modelsvc_store(FC_DRAW_CURSOR,g_ebx+FC_DRAW_PACKET_BYTES);
        modelsvc_store(g_ebx,MEM32(depth_slot));
        uint32_t color=MEM32(fill);
        modelsvc_store8(g_ebx+4,0x5b);
        modelsvc_store8(g_ebx+6,2);
        if (!star) {
            modelsvc_store16(g_ebx+40,g_esi);
            modelsvc_store16(g_ebx+42,g_edi);
        }
        modelsvc_store(g_ebx+24,color);
        modelsvc_store(g_ebx+32,edge);
        modelsvc_store(g_ebx+28,edge);
        modelsvc_store8(g_ebx+5,7);
    } while ((int32_t)--remaining>=0);
    g_ebx+=FC_DRAW_PACKET_BYTES*(1-g_ebp);
    return 1;
}

static FcGlowPoint model_glow_ray(uint32_t cosine,uint32_t sine,uint32_t radius) {
    FcGlowPoint ray={fc_asr32(MEM32(cosine)*radius,16),fc_asr32(MEM32(sine)*radius,16)};
    MEM32(cosine)=ray.x;
    MEM32(sine)=ray.y;
    return ray;
}

static void model_glow_pair(uint32_t dst,FcGlowPoint point) {
    modelsvc_store16(dst,point.x);
    modelsvc_store16(dst+2,point.y);
}

static void model_star_edges(uint32_t f,FcGlowPoint ray,unsigned shift) {
    uint32_t sp=f+60;
    FcGlowPoint center={g_esi,g_edi};
    FcGlowStar points[4];
    for (unsigned i=0;i<4;i++) points[i]=fc_glow_star(center,ray,shift,i);
    model_glow_pair(g_ebx-2,points[0].outer);
    MEM32(f+40)=points[0].left.x;
    MEM32(f+44)=points[0].left.y;
    model_glow_pair(g_ebx+2,points[0].left);
    MEM32(f+32)=points[0].right.x;
    MEM32(f+36)=points[0].right.y;
    model_glow_pair(g_ebx+6,points[0].right);
    MEM32(f+48)=points[1].left.x;
    MEM32(f+52)=points[1].left.y;
    /* In the second quadrant the center-edge pair precedes outer Y. */
    modelsvc_store16(g_ebp-2,points[1].outer.x);
    model_glow_pair(g_ebp+2,points[1].left);
    modelsvc_store16(g_ebp,points[1].outer.y);
    MEM32(f+20)=points[1].right.x;
    MEM32(f+28)=points[1].right.y;
    model_glow_pair(g_ebp+6,points[1].right);
    uint32_t opposite=MEM32(sp+16);
    model_glow_pair(opposite-2,points[2].outer);
    model_glow_pair(opposite+2,points[2].left);
    model_glow_pair(opposite+6,points[2].right);
    MEM32(sp+16)=opposite+FC_DRAW_PACKET_BYTES;
    uint32_t last=MEM32(f+16);
    model_glow_pair(last-2,points[3].outer);
    model_glow_pair(last+2,points[3].left);
    model_glow_pair(last+6,points[3].right);
    MEM32(f+16)=last+FC_DRAW_PACKET_BYTES;
    g_edx=fc_frame_low16(points[3].outer.y,points[3].right.y);
    g_ebx+=FC_DRAW_PACKET_BYTES;
    g_ebp+=FC_DRAW_PACKET_BYTES;
}

static void model_glow_star(uint32_t f) {
    uint32_t sp=f+60,count=g_ebp;
    uint32_t quarter=(uint32_t)((int32_t)count/4);
    MEM32(sp+8)=quarter;
    MEM32(f+20)=g_ebx+quarter*FC_DRAW_PACKET_BYTES;
    MEM32(sp+12)=g_ebx+(uint32_t)((int32_t)count/2)*FC_DRAW_PACKET_BYTES;
    g_ebp=g_ebx+(uint32_t)((int32_t)(count*3)/4)*FC_DRAW_PACKET_BYTES;
    uint32_t packed=MEM32(sp+28);
    MEM32(sp+28)=packed&255;
    g_eax=model_divide(0x20000,count,NULL);
    g_edx=quarter;
    g_ecx=fc_asr32(packed,8);
    MEM32(f+24)=g_ecx;
    MEM32(f+56)=g_eax;
    if ((int32_t)quarter<1) return;
    MEM32(f+16)=g_ebp+42;
    MEM32(sp+16)=MEM32(sp+12)+42;
    MEM32(sp+12)=g_eax;
    g_ebx+=42;
    g_ebp=MEM32(f+20)+42;
    do {
        uint32_t angle=MEM32(sp+12);
        uint32_t delta=(uint32_t)((int32_t)angle/32);
        g_edx=(int32_t)angle<0?31:0;
        g_ecx=MEM32(f+24);
        player_add(delta,g_ecx);
        g_eax=delta+g_ecx;
        MODELSVC_INVOKE(f,0x427041,FC_ENTRY(fc_guest_sincos),g_eax,sp+4,sp+24);
        FcGlowPoint ray=model_glow_ray(sp+24,sp+4,MEM32(sp+20));
        model_star_edges(f,ray,MEM32(sp+28));
        g_ecx=MEM32(sp+12)+MEM32(f+56);
        g_eax=MEM32(sp+8)-1;
        MEM32(sp+12)=g_ecx;
        MEM32(sp+8)=g_eax;
    } while (g_eax);
}

void fc_guest_glowstar(void) {
    uint32_t sp=g_esp,f=sp-60;
    fc_frame_save(sp-44);
    if (model_glow_begin(sp,f+16,1)) model_glow_star(f);
    model_finish(f,44);
}

static void model_fan_edges(uint32_t f,FcGlowPoint previous,FcGlowPoint next) {
    FcGlowPoint center={g_esi,g_edi};
    uint32_t cursors[]={g_ebx,g_ebp,MEM32(f+20),MEM32(f+24)};
    /* Finish the first edge across all quadrants before the second. */
    for (unsigned i=0;i<4;i++)
        model_glow_pair(cursors[i]-2,fc_glow_quadrant(center,previous,i));
    for (unsigned i=0;i<4;i++)
        model_glow_pair(cursors[i]+2,fc_glow_quadrant(center,next,i));
    g_ebx+=FC_DRAW_PACKET_BYTES;
    g_ebp+=FC_DRAW_PACKET_BYTES;
    MEM32(f+20)=cursors[2]+FC_DRAW_PACKET_BYTES;
    MEM32(f+24)=cursors[3]+FC_DRAW_PACKET_BYTES;
}

static void model_glow_fan(uint32_t f) {
    uint32_t sp=f+40,count=g_ebp;
    MEM32(f+16)=(uint32_t)((int32_t)count/4);
    MEM32(f+28)=g_ebx+MEM32(f+16)*FC_DRAW_PACKET_BYTES;
    MEM32(f+20)=g_ebx+(uint32_t)((int32_t)count/2)*FC_DRAW_PACKET_BYTES;
    MEM32(sp+8)=g_ebx+(uint32_t)((int32_t)(3*count)/4)*FC_DRAW_PACKET_BYTES;
    uint32_t packed=MEM32(sp+28);
    MEM32(sp+28)=packed&255;
    g_ecx=sp+24;
    g_edx=sp+12;
    g_eax=fc_asr32(packed,8);
    player_shift(g_eax,(packed>>7)&1);
    MEM32(f-4)=g_ecx;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_eax;
    MEM32(f+32)=g_eax;
    modelsvc_call(0x4272eb,FC_ENTRY(fc_guest_sincos),f-16,3);
    FcGlowPoint previous=model_glow_ray(sp+24,sp+12,MEM32(sp+20));
    g_eax=model_divide(0x20000,g_ebp,&g_edx);
    g_ecx=MEM32(f+16);
    MEM32(f+36)=g_eax;
    if ((int32_t)g_ecx<1) return;
    MEM32(f+24)=MEM32(sp+8)+46;
    MEM32(f+20)+=46;
    g_ebp=MEM32(f+28)+46;
    g_ebx+=46;
    MEM32(sp+8)=(MEM32(sp+28)+1)*g_eax+16;
    MEM32(sp+28)=g_ecx;
    do {
        g_ecx=MEM32(sp+8);
        g_edx=MEM32(f+32);
        uint32_t delta=(uint32_t)((int32_t)g_ecx/32);
        player_add(delta,g_edx);
        g_eax=delta+g_edx;
        MODELSVC_INVOKE(f,0x427387,FC_ENTRY(fc_guest_sincos),g_eax,sp+16,sp+4);
        FcGlowPoint next=model_glow_ray(sp+4,sp+16,MEM32(sp+20));
        model_fan_edges(f,previous,next);
        previous=next;
        MEM32(sp+12)=next.y;
        MEM32(sp+24)=next.x;
        g_edx=MEM32(f+36);
        g_ecx=MEM32(sp+8)+g_edx;
        g_eax=MEM32(sp+28)-1;
        MEM32(sp+8)=g_ecx;
        MEM32(sp+28)=g_eax;
    } while (g_eax);
}

void fc_guest_glowfan(void) {
#if defined(FC_DESKTOP_PLAYER)
    /* Auxiliary draws must reserve the entire fan before changing any
       packet, frame byte, register or arithmetic flag. */
    if (fc_wide_running() && !fc_wide_fan_room(MEM32(g_esp+16))) {
        g_esp+=4;
        return;
    }
#endif
    uint32_t sp=g_esp,f=sp-40;
    fc_frame_save(sp-24);
    if (model_glow_begin(sp,f+24,0)) model_glow_fan(f);
    model_finish(f,24);
}

static uint32_t model_packet_alloc(void) {
    uint32_t p=modelsvc_word(FC_DRAW_CURSOR);
    modelsvc_store(FC_DRAW_CURSOR,p+FC_DRAW_PACKET_BYTES);
    return p;
}

/* The four arguments start at +32. Several become scratch after their
   last use, including the live strip offsets at the interior resume. */
enum {
    PRIM_OUTPUT=36, PRIM_PARAMETERS=40, PRIM_BIAS=44,
    FACE_SECOND_POINT=16, FACE_FIRST_XY=20, FACE_FOURTH_POINT=24,
    FACE_LAST_INDEX=32, FACE_LAST_XY=FACE_LAST_INDEX, FACE_SECOND_XY=PRIM_PARAMETERS,
    RECT_RADIUS=32, STRIP_START_POINT=16, STRIP_START_RADIUS=32, STRIP_END_RADIUS=24,
    STRIP_START_X=PRIM_PARAMETERS, STRIP_START_Y=PRIM_BIAS
};

static uint32_t model_point_address(uint32_t base,uint32_t index) {
    return base+PC_POINT_BYTES*index;
}

static uint32_t model_extent(uint32_t parameters,uint32_t index) {
    return modelsvc_i16(parameters+4+2*index);
}

/* Winding uses the first, second and final projected vertices. Pass the
   live arguments through the PC frame and retain the overwritten slots. */
static int model_face_rejected(uint32_t f,uint32_t site,uint32_t codes,
                               uint32_t first,uint32_t second,uint32_t last) {
    MEM32(f-4)=last;
    MEM32(f-8)=second;
    MEM32(f-12)=first;
    MEM32(f+FACE_SECOND_XY)=second;
    MEM32(f+FACE_LAST_XY)=last;
    fc_frame_cmp8(codes,FC_MODEL_INSIDE_BOTH);
    modelsvc_call(site,FC_ENTRY(fc_guest_backface),f-16,3);
    return g_eax!=0;
}

static int model_triangle(uint32_t f) {
    g_edi=modelsvc_word(MODEL_CLIP);
    g_edx=modelsvc_byte(g_esi+5);
    uint32_t last=modelsvc_byte(g_esi+6);
    g_ecx=modelsvc_byte(g_esi+4);
    uint32_t codes=modelsvc_byte(g_edi+g_edx);
    MEM32(f+FACE_LAST_INDEX)=last;
    codes|=modelsvc_byte(g_edi+last);
    codes|=modelsvc_byte(g_edi+g_ecx);
    if (!fc_model_visible(FC_MODEL_TRIANGLE,codes)) return 0;

    uint32_t second=model_point_address(g_ebp,g_edx);
    g_edx=MEM32(f+FACE_LAST_INDEX);
    g_edi=model_point_address(g_ebp,g_ecx);
    g_ebx=modelsvc_word(g_edi);
    g_ebp=model_point_address(g_ebp,g_edx);
    g_ecx=modelsvc_word(g_ebp);
    MEM32(f+FACE_SECOND_POINT)=second;
    g_eax=modelsvc_word(second);
    if (model_face_rejected(f,0x42871d,codes,g_ebx,g_eax,g_ecx)) return 0;

    g_ecx=model_packet_alloc();
    modelsvc_store(fc_draw_x(g_ecx,0),g_ebx);
    modelsvc_store(fc_draw_x(g_ecx,1),MEM32(f+FACE_SECOND_XY));
    modelsvc_store(fc_draw_x(g_ecx,2),MEM32(f+FACE_LAST_XY));
    uint32_t a=modelsvc_i16(g_edi+PC_POINT_Z);
    uint32_t c=modelsvc_i16(g_ebp+PC_POINT_Z);
    uint32_t b=modelsvc_i16(MEM32(f+FACE_SECOND_POINT)+PC_POINT_Z);
    g_edx=MEM32(f+PRIM_OUTPUT);
#if defined(FC_DESKTOP_PLAYER)
    fc_wide_face_depth(g_ecx,a,b,c,c,MEM32(f+PRIM_BIAS));
#endif
    modelsvc_store(g_ecx,fc_model_triangle_depth(a,b,c)-MEM32(f+PRIM_BIAS));
    modelsvc_store8(g_ecx+FC_DRAW_COMMAND,modelsvc_byte(g_esi));
    modelsvc_store(g_edx,g_ecx);
    return 1;
}

static int model_quad(uint32_t f) {
    g_ecx=modelsvc_word(MODEL_CLIP);
    g_edi=modelsvc_byte(g_esi+6);
    g_edx=modelsvc_byte(g_esi+5);
    uint32_t last=modelsvc_byte(g_esi+7);
    g_ebx=modelsvc_byte(g_esi+4);
    MEM32(f+FACE_LAST_INDEX)=last;
    uint32_t codes=modelsvc_byte(g_ecx+last);
    codes|=modelsvc_byte(g_ecx+g_edi);
    codes|=modelsvc_byte(g_ecx+g_edx);
    codes|=modelsvc_byte(g_ecx+g_ebx);
    if (!fc_model_visible(FC_MODEL_QUAD,codes)) return 0;

    uint32_t second=model_point_address(g_ebp,g_edx);
    uint32_t fourth=model_point_address(g_ebp,MEM32(f+FACE_LAST_INDEX));
    g_ebx=model_point_address(g_ebp,g_ebx);
    g_eax=modelsvc_word(g_ebx);
    MEM32(f+FACE_SECOND_POINT)=second;
    g_ecx=modelsvc_word(second);
    MEM32(f+FACE_FOURTH_POINT)=fourth;
    g_edx=modelsvc_word(fourth);
    MEM32(f+FACE_FIRST_XY)=g_eax;
    if (model_face_rejected(f,0x4287f6,codes,g_eax,g_ecx,g_edx)) return 0;

    uint32_t packet=model_packet_alloc();
    modelsvc_store(fc_draw_x(packet,0),MEM32(f+FACE_FIRST_XY));
    modelsvc_store(fc_draw_x(packet,1),MEM32(f+FACE_SECOND_XY));
    modelsvc_store(fc_draw_x(packet,3),MEM32(f+FACE_LAST_XY));
    /* Only fetch the third point after the other three stores. */
    uint32_t third=model_point_address(g_ebp,g_edi);
    modelsvc_store(fc_draw_x(packet,2),modelsvc_word(third));
    uint32_t c=modelsvc_i16(third+PC_POINT_Z);
    uint32_t b=modelsvc_i16(MEM32(f+FACE_SECOND_POINT)+PC_POINT_Z);
    uint32_t a=modelsvc_i16(g_ebx+PC_POINT_Z);
    uint32_t d=modelsvc_i16(MEM32(f+FACE_FOURTH_POINT)+PC_POINT_Z);
    uint32_t bias=MEM32(f+PRIM_BIAS);
    g_ecx=fc_model_quad_depth(a,b,c,d)-bias;
    g_edx=MEM32(f+PRIM_OUTPUT);
#if defined(FC_DESKTOP_PLAYER)
    fc_wide_face_depth(packet,a,b,c,d,bias);
#endif
    modelsvc_store(packet,g_ecx);
    g_ecx=fc_frame_low8(g_ecx,modelsvc_byte(g_esi));
    modelsvc_store8(packet+FC_DRAW_COMMAND,g_ecx);
    modelsvc_store(g_edx,packet);
    return 1;
}

static int model_billboard(uint32_t f,uint32_t shape) {
    int rectangle=shape==FC_MODEL_RECTANGLE;
    uint32_t clip=modelsvc_word(MODEL_CLIP);
    uint32_t index=modelsvc_byte(g_esi+4);
    if (rectangle) {
        g_edx=clip;
        g_ecx=index;
    } else g_ecx=clip;
    if (!fc_model_visible(shape,modelsvc_byte(clip+index))) return 0;

    g_ecx=model_packet_alloc();
    modelsvc_store8(g_ecx+FC_DRAW_COMMAND,modelsvc_byte(g_esi));
    uint32_t point=model_point_address(g_ebp,modelsvc_byte(g_esi+4));
    uint32_t z=rectangle?modelsvc_i16(point+PC_POINT_Z):0;
    uint32_t x=modelsvc_i16(point+PC_POINT_X);
    uint32_t y=modelsvc_i16(point+PC_POINT_Y);
    if (!rectangle) z=modelsvc_i16(point+PC_POINT_Z);
    modelsvc_store(g_ecx,z-MEM32(f+PRIM_BIAS));
    uint32_t width=modelsvc_byte(g_esi+6);
    uint32_t rx=fc_model_radius(model_extent(MEM32(f+PRIM_PARAMETERS),width),z);
    uint32_t ry=rx;
    if (rectangle) {
        uint32_t height=modelsvc_byte(g_esi+7);
        MEM32(f+RECT_RADIUS)=rx;
        ry=fc_model_radius(model_extent(MEM32(f+PRIM_PARAMETERS),height),z);
    }
    FcModelBillboard board=fc_model_billboard((FcModelXY){x,y},rx,ry);
    /* Each path publishes the same winding in a different halfword order. */
    static const uint8_t order[2][8]={{6,0,4,2,7,5,3,1},{4,6,0,2,3,1,7,5}};
    for (unsigned i=0;i<8;i++) {
        unsigned lane=order[rectangle][i],vertex=lane/2;
        if (lane&1) modelsvc_store16(fc_draw_y(g_ecx,vertex),board.corner[vertex].y);
        else modelsvc_store16(fc_draw_x(g_ecx,vertex),board.corner[vertex].x);
    }
    g_edx=rectangle?MEM32(f+PRIM_OUTPUT):board.corner[0].y;
    modelsvc_store(MEM32(f+PRIM_OUTPUT),g_ecx);
    return 1;
}

/* The zero-length strip is still visible to subsequent material processing.
   Read each endpoint again for the opposite side, including on direct resume. */
static int model_strip_edges(uint32_t f) {
    modelsvc_store16(fc_draw_x(g_edi,0),modelsvc_half(g_ebp+PC_POINT_X)+g_eax);
    modelsvc_store16(fc_draw_x(g_edi,1),modelsvc_half(g_ebp+PC_POINT_X)-g_eax);
    modelsvc_store16(fc_draw_y(g_edi,0),modelsvc_half(g_ebp+PC_POINT_Y)+MEM32(f+STRIP_START_Y));
    modelsvc_store16(fc_draw_y(g_edi,1),modelsvc_half(g_ebp+PC_POINT_Y)-MEM32(f+STRIP_START_Y));
    g_edx=MEM32(f+PRIM_OUTPUT);
    modelsvc_store16(fc_draw_x(g_edi,2),modelsvc_half(g_ebx+PC_POINT_X)-g_ecx);
    modelsvc_store16(fc_draw_x(g_edi,3),modelsvc_half(g_ebx+PC_POINT_X)+g_ecx);
    g_ecx=fc_frame_low16(g_ecx,modelsvc_half(g_ebx+PC_POINT_Y)-g_esi);
    modelsvc_store16(fc_draw_y(g_edi,2),g_ecx);
    modelsvc_store16(fc_draw_y(g_edi,3),modelsvc_half(g_ebx+PC_POINT_Y)+g_esi);
    modelsvc_store(g_edx,g_edi);
    return 1;
}

static int model_strip(uint32_t f) {
    uint32_t end_index=modelsvc_byte(g_esi+5);
    g_edx=modelsvc_byte(g_esi+4);
    uint32_t clip=modelsvc_word(MODEL_CLIP);
    g_ecx=modelsvc_byte(clip+end_index);
    g_ecx|=modelsvc_byte(clip+g_edx);
    if (!fc_model_visible(FC_MODEL_STRIP,g_ecx)) return 0;
    g_edi=model_packet_alloc();
    modelsvc_store8(g_edi+FC_DRAW_COMMAND,modelsvc_byte(g_esi));
    g_ebx=model_point_address(g_ebp,modelsvc_byte(g_esi+5));
    g_ebp=model_point_address(g_ebp,modelsvc_byte(g_esi+4));
    uint32_t i0=modelsvc_byte(g_esi+6);
    MEM32(f+STRIP_START_POINT)=g_ebp;
    uint32_t w0=model_extent(MEM32(f+PRIM_PARAMETERS),i0);
    uint32_t z0=modelsvc_i16(g_ebp+PC_POINT_Z);
    uint32_t i1=modelsvc_byte(g_esi+7);
    uint32_t z1=modelsvc_i16(g_ebx+PC_POINT_Z);
    MEM32(f+STRIP_START_RADIUS)=fc_model_radius(w0,z0);
    uint32_t w1=model_extent(MEM32(f+PRIM_PARAMETERS),i1);
    MEM32(f+STRIP_END_RADIUS)=fc_model_radius(w1,z1);
    modelsvc_store(g_edi,fc_ray_midpoint(z0,z1)-MEM32(f+PRIM_BIAS));

    FcModelXY start,end;
    start.x=modelsvc_i16(g_ebp+PC_POINT_X);
    end.y=modelsvc_i16(g_ebx+PC_POINT_Y);
    start.y=modelsvc_i16(g_ebp+PC_POINT_Y);
    end.x=modelsvc_i16(g_ebx+PC_POINT_X);
    uint32_t r0=MEM32(f+STRIP_START_RADIUS),r1=MEM32(f+STRIP_END_RADIUS);
    FcModelStrip offsets=fc_model_strip_offsets(start,end,r0,r1);
    MEM32(f+STRIP_START_X)=g_eax=offsets.start.x;
    MEM32(f+STRIP_START_Y)=offsets.start.y;
    g_ecx=offsets.end.x;
    g_esi=offsets.end.y;
    return model_strip_edges(f);
}

static void model_fan_primitive(uint32_t f) {
    g_edx=modelsvc_word(MODEL_CLIP);
    g_ecx=modelsvc_byte(g_esi+4);
    if (!fc_model_visible(FC_MODEL_FAN,modelsvc_byte(g_edx+g_ecx))) return;
    g_edi=MEM32(f+PRIM_PARAMETERS);
    MEM32(f-4)=0;
    MEM32(f-8)=MEM32(f+PRIM_BIAS);
    uint32_t extent=modelsvc_byte(g_esi+8);
    player_shift(g_eax>>16,(g_eax>>15)&1);
    MEM32(f-12)=model_extent(g_edi,extent);
    g_edx=modelsvc_word(g_esi+4);
    MEM32(f-16)=g_eax>>16;
    MEM32(f-20)=modelsvc_word(g_esi+8);
    g_eax=model_point_address(g_ebp,g_ecx);
    MEM32(f-24)=g_edx;
    MEM32(f-28)=g_eax;
    modelsvc_call(0x428be2,FC_ENTRY(fc_guest_glowfan),f-32,7);
}

static void model_primitive(uint32_t f,uint32_t shape) {
    int made=0;
    switch (shape) {
    case FC_MODEL_TRIANGLE: made=model_triangle(f); break;
    case FC_MODEL_QUAD: made=model_quad(f); break;
    case FC_MODEL_SQUARE:
    case FC_MODEL_RECTANGLE: made=model_billboard(f,shape); break;
    case FC_MODEL_STRIP: made=model_strip(f); break;
    case FC_MODEL_FAN: model_fan_primitive(f); break;
    }
    /* A fan emits its own materials and leaves the caller's slot alone. */
    g_eax=made;
    model_finish(f,12);
}

void fc_guest_modelprimitive(void) {
#if defined(FC_DESKTOP_PLAYER)
    if (!fc_wide_packet_room()) {
        g_eax=0;
        g_esp+=4;
        return;
    }
#endif
    uint32_t sp=g_esp;
    fc_frame_save(sp-12);
    g_esi=MEM32(sp+4);
    g_ebp=modelsvc_word(MODEL_POINTS);
    g_eax=modelsvc_word(g_esi);
    uint32_t shape=fc_model_command(g_eax).shape;
    g_ecx=shape-FC_MODEL_TRIANGLE;
    if (fc_model_known_primitive(shape)) FC_SWITCH(0x428bf4+4*g_ecx);
    model_primitive(sp-28,shape);
}

void fc_guest_resume_modelprimitive_0(void) { model_primitive(g_esp,FC_MODEL_TRIANGLE); }
void fc_guest_resume_modelprimitive_1(void) { model_primitive(g_esp,FC_MODEL_QUAD); }
void fc_guest_resume_modelprimitive_2(void) { model_primitive(g_esp,FC_MODEL_SQUARE); }
void fc_guest_resume_modelprimitive_3(void) { model_primitive(g_esp,FC_MODEL_RECTANGLE); }
void fc_guest_resume_modelprimitive_4(void) { model_primitive(g_esp,FC_MODEL_STRIP); }
/* Only this continuation enters with a packet and both offsets already live. */
void fc_guest_resume_modelprimitive_5(void) {
    uint32_t f=g_esp;
    g_eax=model_strip_edges(f);
    model_finish(f,12);
}
void fc_guest_resume_modelprimitive_6(void) { model_primitive(g_esp,FC_MODEL_FAN); }

/* The first argument becomes the primitive's output slot. Ordinary
   commands count down in the frame and pass tint, whereas piece draws
   keep normals in that slot and take a selection mask instead of tint. */
enum {
    PACKETS_BIAS=16, PACKETS_POINTS=20, PACKETS_REMAINING=24,
    PACKETS_NORMALS=PACKETS_REMAINING, PACKETS_PARAMETERS=28, PACKETS_MATERIALS=32,
    PACKETS_EYE=36, PACKETS_MATRIX=48, PACKETS_INSTANCE=88,
    PACKETS_OUTPUT=PACKETS_INSTANCE, PACKETS_TINT=92, PACKETS_SELECTION=PACKETS_TINT,
    PACKETS_GROUPS=96
};

/* Both producers use the instance transform's inverse to express the eye
   in model space. Piece selection keeps the normal table in the frame and
   temporarily uses the free register for the instance's vertical offset. */
static void model_packet_camera(uint32_t f,int masked) {
    fc_frame_test8(g_eax,FC_MODEL_CAMERA);
    g_ecx=modelsvc_word(MODEL_VERTEX_BASE);
    g_edx=f+PACKETS_MATRIX;
    g_eax=g_ebx+PC_SHAPE_BASIS;
    MEM32(f-4)=g_edx;
    MEM32(f-8)=g_eax;
    MEM32(f+PACKETS_POINTS)=g_ecx;
    modelsvc_call(masked?0x429656:0x428522,FC_ENTRY(fc_guest_transpose),f-12,2);

    uint32_t camera=modelsvc_word(MODEL_CAMERA);
    uint32_t x=modelsvc_word(g_ebx+PC_SHAPE_ORIGIN);
    if (masked) g_ebp=modelsvc_word(g_ebx+PC_SHAPE_ORIGIN+4);
    MEM32(f+PACKETS_EYE)=modelsvc_word(camera)-x;
    uint32_t cy=modelsvc_word(camera+4);
    uint32_t y=masked?g_ebp:modelsvc_word(g_ebx+PC_SHAPE_ORIGIN+4);
    uint32_t z=modelsvc_word(g_ebx+PC_SHAPE_ORIGIN+8);
    MEM32(f+PACKETS_EYE+4)=cy-y;
    uint32_t cz=modelsvc_word(camera+8);
    MEM32(f+PACKETS_EYE+8)=cz-z;
    player_sub(cz,z);
    g_ecx=g_edx=f+PACKETS_EYE;
    g_eax=f+PACKETS_MATRIX;
    MODELSVC_INVOKE(f,masked?0x429695:0x428561,FC_ENTRY(fc_guest_transform_one),g_eax,g_edx,g_ecx);

    uint32_t flags=modelsvc_word(g_esi+12);
    modelsvc_store8(MODEL_REFLECTION,(flags>>26)&8);
    MEM32(f+PACKETS_EYE)=fc_asr32(MEM32(f+PACKETS_EYE),2);
    MEM32(f+PACKETS_EYE+4)=g_ecx=fc_asr32(MEM32(f+PACKETS_EYE+4),2);
    MEM32(f+PACKETS_EYE+8)=g_eax=fc_asr32(MEM32(f+PACKETS_EYE+8),2);
}

/* Reflection owns the first packet. Duplicate just the command byte,
   depth and corners, leaving the other bytes in the second slot intact. */
static void model_packet_overlay(uint32_t f,int masked) {
    g_esi=model_packet_alloc();
    player_add(g_esi,FC_DRAW_PACKET_BYTES);
    modelsvc_store8(g_esi+FC_DRAW_COMMAND,modelsvc_byte(MEM32(f+PACKETS_OUTPUT)+FC_DRAW_COMMAND));
    modelsvc_store(g_esi,modelsvc_word(MEM32(f+PACKETS_OUTPUT)));
    for (unsigned i=0;i<4;i++)
        modelsvc_store(fc_draw_x(g_esi,i),modelsvc_word(fc_draw_x(MEM32(f+PACKETS_OUTPUT),i)));

    uint32_t points=MEM32(f+PACKETS_POINTS),packet=MEM32(f+PACKETS_OUTPUT);
    uint32_t normals=masked?MEM32(f+PACKETS_NORMALS):g_ebp;
    g_eax=masked?packet:points;
    g_ecx=masked?g_ebx+4:packet;
    g_edx=masked?normals:g_ebx+4;
    MODELSVC_INVOKE(f,masked?0x4297a5:0x42864d,FC_ENTRY(fc_guest_reflectpacket),
                    g_ebx+4,g_edi,packet,normals,points,f+PACKETS_EYE);
    MEM32(f+PACKETS_OUTPUT)=g_esi;
}

static void model_packet_command(uint32_t f,int masked) {
    uint32_t word=modelsvc_word(g_edi);
    g_eax=fc_model_command(word).group_mask;
    g_ecx=MEM32(f+PACKETS_GROUPS);
    fc_frame_test32(g_ecx,g_eax);
    if (!(g_ecx&g_eax)) return;
    if (masked) {
        FcModelPiece piece=fc_model_piece(g_ebp);
        g_ecx=piece.bit;
        g_esi=piece.mask;
        g_eax=piece.word;
        g_edx=MEM32(f+PACKETS_SELECTION);
        uint32_t selected=modelsvc_word(g_edx+4*g_eax);
        fc_frame_test32(selected,g_esi);
        if (!(selected&g_esi)) return;
    }
    uint32_t params=MEM32(f+PACKETS_PARAMETERS),bias=MEM32(f+PACKETS_BIAS);
    g_eax=masked?bias:params;
    g_ecx=masked?params:f+PACKETS_OUTPUT;
    g_edx=masked?f+PACKETS_OUTPUT:bias;
    MODELSVC_INVOKE(f,masked?0x42972c:0x4285d8,FC_ENTRY(fc_guest_modelprimitive),g_edi,f+PACKETS_OUTPUT,params,bias);
    if (!g_eax) return;
    /* The primitive may have overwritten the command. Read it again. */
    g_eax=modelsvc_word(g_edi);
    fc_frame_test8(g_eax>>8,FC_MODEL_REFLECT>>8);
    if (fc_model_command(g_eax).reflected) model_packet_overlay(f,masked);

    uint32_t tint=masked?0:MEM32(f+PACKETS_TINT);
    uint32_t normals=masked?MEM32(f+PACKETS_NORMALS):g_ebp;
    uint32_t packet=MEM32(f+PACKETS_OUTPUT),materials=MEM32(f+PACKETS_MATERIALS);
    g_eax=masked?materials:tint;
    g_ecx=masked?packet:materials;
    g_edx=masked?normals:packet;
    MODELSVC_INVOKE(f,masked?0x4297c3:0x42866a,FC_ENTRY(fc_guest_modelmaterial),
                    g_edi,packet,materials,normals,tint);
}

static void model_packets(uint32_t sp,int masked) {
    uint32_t f=sp-84;
    if (masked) g_edx=modelsvc_word(MODEL_NORMALS);
    fc_frame_save(sp-68);
    g_ebx=MEM32(f+PACKETS_INSTANCE);
    g_esi=modelsvc_word(g_ebx+PC_SHAPE_MODEL);
    if (masked) MEM32(f+PACKETS_NORMALS)=g_edx;
    else g_ebp=modelsvc_word(MODEL_NORMALS);
    g_ecx=0;
    uint32_t materials=modelsvc_word(g_esi+PC_MODEL_MATERIALS);
    g_edi=modelsvc_word(g_esi+PC_MODEL_LINKS)+4;
    uint32_t features=modelsvc_word(g_esi+PC_MODEL_FEATURES);
    MEM32(f+PACKETS_MATERIALS)=materials;
    MEM32(f+PACKETS_POINTS)=0;
    uint32_t frame=fc_model_fixed_frame(features)?0:modelsvc_i16(g_ebx+PC_SHAPE_FRAME);
    uint32_t table=modelsvc_word(g_esi+PC_MODEL_RADII);
    MEM32(f+PACKETS_BIAS)=FC_MODEL_DEPTH_BIAS;
    MEM32(f+PACKETS_PARAMETERS)=modelsvc_word(table+4+4*frame);
    g_eax=modelsvc_byte(g_ebx+PC_SHAPE_DRAW_FLAGS);
    uint32_t bias=fc_model_depth_bias(g_eax);
    if (bias!=FC_MODEL_DEPTH_BIAS) MEM32(f+PACKETS_BIAS)=bias;
    if (g_eax&FC_MODEL_CAMERA) model_packet_camera(f,masked);
    /* Keep the command cursor. The camera call can change which table
       supplies the count, so fetch that pointer again here. */
    g_edx=modelsvc_word(g_esi+PC_MODEL_LINKS);
    uint32_t count=modelsvc_word(g_edx);
    if (masked) {
        for (g_ebp=count;(int32_t)g_ebp>0;g_ebp--) {
            model_packet_command(f,1);
            g_edi+=MODEL_COMMAND_BYTES;
        }
    } else {
        g_eax=count;
        if ((int32_t)g_eax>0) {
            MEM32(f+PACKETS_REMAINING)=count;
            do {
                model_packet_command(f,0);
                g_edi+=MODEL_COMMAND_BYTES;
                g_eax=--MEM32(f+PACKETS_REMAINING);
            } while (g_eax);
        }
    }
    model_finish(f,68);
}

void fc_guest_modelpackets(void) { model_packets(g_esp,0); }

void fc_guest_piecepackets(void) { model_packets(g_esp,1); }
