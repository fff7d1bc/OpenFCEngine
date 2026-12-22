/* Material and packet storage can overlap. Keep the PC transfer widths
   and order visible to the caller, including repeated palette stores. */
#ifndef FC_REWRITE_MODELSVC_MATERIAL_H
#define FC_REWRITE_MODELSVC_MATERIAL_H
#include "native_modelsvc.h"
#include "rendering/rewrite_draw_layout.h"

enum { FC_MODEL_UV_SHIFT=0x4a0750 };
typedef enum { FC_MODEL_SURFACE, FC_MODEL_FRAGMENT } FcModelMaterialKind;
typedef struct {
    uint32_t (*read)(uint32_t address,unsigned width);
    void (*write)(uint32_t address,uint32_t value,unsigned width);
} FcModelFields;

/* Preserve the two packed UV words and the operands of the final
   halfword addition. The last shift can differ from the first. */
typedef struct {
    uint32_t image,palette,pixels,uv[2];
    uint32_t last_pair,last_shift;
    int shifted;
} FcModelTexture;

static inline FcModelTexture fc_model_texture(const FcModelFields *io,FcModelMaterialKind kind,
                                               uint32_t packet,uint32_t material,uint8_t command) {
    FcModelTexture t={0};
    int fragment=kind==FC_MODEL_FRAGMENT;
    if (!fragment || !(command&FC_MODEL_TEXTURED))
        io->write(packet+FC_DRAW_COMMAND,command,1);
    if (!(command&FC_MODEL_TEXTURED)) return t;

    t.image=io->read(material+12,4);
    if (fragment) {
        t.palette=io->read(t.image+48,4);
        io->write(packet+FC_DRAW_PALETTE,t.palette,4);
    }
    io->write(packet+FC_DRAW_FORMAT,(io->read(t.image+36,4)>>16)&15,1);
    t.pixels=io->read(t.image+40,4);
    io->write(packet+FC_DRAW_PIXELS,t.pixels,4);
    io->write(packet+FC_DRAW_SLOT,io->read(t.image+36,1),1);
    if (!fragment) {
        t.palette=io->read(t.image+48,4);
        io->write(packet+FC_DRAW_PALETTE,t.palette,4);
        uint32_t offset=fc_model_surface_palette_offset(command);
        if (offset) {
            t.palette+=offset;
            io->write(packet+FC_DRAW_PALETTE,t.palette,4);
        }
    }

    uint32_t shift=io->read(FC_MODEL_UV_SHIFT,2);
    if (!shift) {
        for (unsigned i=0;i<2;i++) {
            t.uv[i]=io->read(material+4+4*i,4);
            io->write(packet+FC_DRAW_UV+4*i,t.uv[i],4);
        }
        if (fragment) io->write(packet+FC_DRAW_COMMAND,command,1);
        return t;
    }
    /* Each addition wraps within one UV pair. The fragment announces
       its command immediately before storing the last shifted pair. */
    t.shifted=1;
    for (unsigned i=0;i<4;i++) {
        uint32_t pair=io->read(material+4+2*i,2);
        if (i) shift=io->read(FC_MODEL_UV_SHIFT,2);
        if (i==3) {
            t.last_pair=pair;
            t.last_shift=shift;
            if (fragment) io->write(packet+FC_DRAW_COMMAND,command,1);
        }
        uint32_t value=(uint16_t)(pair+shift);
        t.uv[i/2]|=value<<(16*(i&1));
        io->write(fc_draw_uv(packet,i),value,2);
    }
    return t;
}
#endif
