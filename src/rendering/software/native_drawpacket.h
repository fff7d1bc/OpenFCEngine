#ifndef FC_NATIVE_DRAWPACKET_H
#define FC_NATIVE_DRAWPACKET_H
/* The PC packet format uses 32-bit modular arithmetic, 16-bit signed
   positions and byte extents. RGB565 is the active preview surface. */
#include <stdint.h>
#include "math/native_integer.h"
#include <string.h>

static inline uint32_t fc_dp_al(uint32_t value,uint32_t byte) {
    return (value&0xffffff00u)|(uint8_t)byte;
}
static inline uint32_t fc_dp_ax(uint32_t value,uint32_t lo) {
    return (value&0xffff0000u)|(uint16_t)lo;
}
static inline uint32_t fc_dp_asr(uint32_t n,unsigned shift) {
    return fc_asr32(n,shift&31);
}
static inline uint32_t fc_dp_fifth(uint32_t n) {
    return (uint32_t)((int32_t)n/5);
}
static inline uint32_t fc_dp_fbits(float f) {
    uint32_t bits;
    memcpy(&bits,&f,4);
    return bits;
}
/* Six signed halfwords convert exactly. Keep the signs on any zero
   products. A negative zero also chooses the reversed vertex order.
   Stock CW=007f rounds both products to binary32 before subtracting.
   The current preview keeps the exact integer products in binary64. */
static inline uint32_t fc_dp_orientation(int32_t x0,int32_t y0,int32_t x1,int32_t y1,
                                         int32_t x2,int32_t y2,unsigned single) {
    double a=(double)(x0-x1)*(double)(y2-y1);
    double b=(double)(x2-x1)*(double)(y0-y1);
    if (single) {
        volatile float left=(float)a,right=(float)b;
        a=left;
        b=right;
    }
    return fc_dp_fbits((float)(a-b));
}
static inline uint32_t fc_dp_lit_channel(uint32_t colour) {
    return colour<7?7:(colour>248?248:colour);
}
static inline uint32_t fc_dp_shade(uint32_t byte) {
    return (byte>127?127:byte)>>2;
}
static inline uint32_t fc_dp_intensity(uint32_t shade,uint32_t amount) {
    uint32_t value=(shade*amount)>>5;
    return value>31?31:value;
}
static inline uint32_t fc_dp_luma(uint32_t r,uint32_t g,uint32_t b) {
    return (5*(r+b)+6*g)>>4;
}
static inline uint32_t fc_dp_bucket(uint32_t key,uint32_t low,uint32_t shift) {
    return key?fc_dp_asr(key-low,shift)+1:0;
}

/* A packet starts in quarter pixels. Choose the shift once for half,
   native or double size. A zero shift selects the fractional formulas,
   which round negative coordinates differently across display modes. */
typedef struct { unsigned scale,shift; } FcDpProjection;
static inline FcDpProjection fc_dp_projection(unsigned scale) {
    unsigned shift=0;
    switch (scale) {
    case 0: shift=3; break;
    case 4: shift=2; break;
    case 9: shift=1; break;
    }
    return (FcDpProjection){scale,shift};
}
static inline uint32_t fc_dp_project_fraction(uint32_t v,uint32_t scale) {
    switch (scale) {
    case 1: return fc_dp_asr(v+fc_dp_asr(v,2),3);
    case 2: return fc_dp_asr(v-fc_dp_asr(v,2),2);
    case 3: return fc_dp_fifth(v);
    case 5: return fc_dp_asr(v+fc_dp_asr(v,2),2);
    case 6: return fc_dp_asr(v+fc_dp_asr(v,1),2);
    case 7: return fc_dp_fifth(v*2);
    case 8: return (uint32_t)((int32_t)v/2)-fc_dp_asr(v,4);
    default: return v;
    }
}
static inline uint32_t fc_dp_project(uint32_t v,FcDpProjection p) {
    return p.shift ? fc_dp_asr(v,p.shift) : fc_dp_project_fraction(v,p.scale);
}

/* Style at packet +4 gates the format read at +5. Keep the level bits
   in place. Format 7 borrows the count byte for that level before a
   possible blend read at +6. A direct blend leaves the index byte
   alone. A saved blend replaces it for the rest of the draw. */
enum FcDpSource { FC_DP_SOLID, FC_DP_INDEX4, FC_DP_INDEX8, FC_DP_UNSUPPORTED };
enum FcDpBlendInput { FC_DP_NO_BLEND, FC_DP_DIRECT_BLEND, FC_DP_SAVE_BLEND };
enum { FC_DP_FIXED_BANK=2, FC_DP_SHADED_BANK=8, FC_DP_LIGHT_LEVEL=0x50 };
typedef struct {
    enum FcDpSource source;
    enum FcDpBlendInput blend;
    uint8_t level,bank_mode;
} FcDpMaterial;

static inline int fc_dp_textured(uint8_t style) {
    return (style&0x80)!=0;
}
static inline FcDpMaterial fc_dp_material(uint8_t style,uint8_t format) {
    FcDpMaterial m={.source=FC_DP_SOLID,.blend=FC_DP_NO_BLEND,.level=style&0x70};
    if (fc_dp_textured(style)) {
        if (format==3) m.source=FC_DP_INDEX4;
        else if (format==7) {
            m.source=FC_DP_INDEX8;
            if (m.level<=0x20) m.bank_mode=FC_DP_FIXED_BANK;
            else if (m.level==0x40) m.bank_mode=FC_DP_SHADED_BANK;
        } else m.source=FC_DP_UNSUPPORTED;
    }
    if ((style&8) && (m.source==FC_DP_SOLID || m.source==FC_DP_INDEX8))
        m.blend=m.bank_mode?FC_DP_DIRECT_BLEND:FC_DP_SAVE_BLEND;
    return m;
}
static inline int fc_dp_save_level(FcDpMaterial m) {
    return m.source==FC_DP_INDEX8;
}

/* Polygon and span names match the drawing workers. Only raster draws
   have a mode number. The adapter binds the selected span to a surface. */
enum FcDpDraw {
    FC_DP_SKIP,
    FC_DP_POLY_FLAT, FC_DP_POLY_SHADE, FC_DP_POLY_TINT, FC_DP_POLY_TEXTURE,
    FC_DP_SPAN_NIBBLES, FC_DP_SPAN_BYTE, FC_DP_SPAN_MODULATE,
    FC_DP_RASTER_COLOUR, FC_DP_RASTER_BANK, FC_DP_RASTER_TINT,
    FC_DP_RASTER_LIGHT, FC_DP_RASTER_LIGHT_ADD
};
typedef struct { enum FcDpDraw draw; uint32_t mode; } FcDpRoute;

static inline FcDpRoute fc_dp_route(FcDpMaterial m,uint8_t blend) {
    if (m.source==FC_DP_UNSUPPORTED) return (FcDpRoute){FC_DP_SKIP,0};
    if (m.source==FC_DP_INDEX4) return (FcDpRoute){FC_DP_SPAN_NIBBLES,0};

    /* With blend enabled, both 0 and 1 select marker transparency in
       the bank modes. Disabling blend chooses the base mode instead. */
    if (m.bank_mode) {
        unsigned mode=m.bank_mode;
        if (m.blend!=FC_DP_NO_BLEND) mode+=blend==2?2:blend==3?3:1;
        return (FcDpRoute){FC_DP_RASTER_BANK,mode};
    }

    /* Outside the bank modes only blend 1 behaves like an unset flag. */
    int mixed=m.blend!=FC_DP_NO_BLEND && blend!=1;
    if (m.source==FC_DP_SOLID) {
        if (m.level!=FC_DP_LIGHT_LEVEL)
            return (FcDpRoute){mixed?FC_DP_POLY_TINT:FC_DP_POLY_FLAT,0};
        if (mixed) return (FcDpRoute){FC_DP_RASTER_COLOUR,blend==2?0:1};
        return (FcDpRoute){FC_DP_POLY_SHADE,0};
    }
    if (m.level==FC_DP_LIGHT_LEVEL) {
        if (!mixed) return (FcDpRoute){FC_DP_RASTER_LIGHT,12};
        if (blend==2) return (FcDpRoute){FC_DP_RASTER_LIGHT_ADD,13};
        return (FcDpRoute){FC_DP_POLY_TEXTURE,0};
    }
    if (mixed) return (FcDpRoute){FC_DP_RASTER_TINT,blend==2?6:7};
    return (FcDpRoute){m.level==0x30?FC_DP_SPAN_MODULATE:FC_DP_SPAN_BYTE,0};
}
#endif
