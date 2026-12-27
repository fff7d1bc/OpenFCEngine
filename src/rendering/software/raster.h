#ifndef FC_SOFTWARE_RASTER_H
#define FC_SOFTWARE_RASTER_H

#include <stdint.h>

/* Packet materials choose the mode. Groups of four are a base palette,
   marker blending, additive light and subtractive light, in that order. */
enum FcRasterMode {
    FC_RASTER_ADD, FC_RASTER_SUBTRACT,
    FC_RASTER_TEXTURE, FC_RASTER_MARKER, FC_RASTER_TEXTURE_ADD, FC_RASTER_TEXTURE_SUBTRACT,
    FC_RASTER_TINT_ADD, FC_RASTER_TINT_SUBTRACT,
    FC_RASTER_BANK, FC_RASTER_BANK_MARKER, FC_RASTER_BANK_ADD, FC_RASTER_BANK_SUBTRACT,
    FC_RASTER_LIT, FC_RASTER_LIT_ADD, FC_RASTER_WHITE
};

typedef struct {
    int16_t x,y;
    uint16_t level,red,green,blue;
    float u,v;
} FcRasterVertex;

/* RGB565 destination, byte pitch, indexed texture and little-endian palette.
   The multiplication table has one row of 32 products per light level. */
typedef struct {
    uint8_t *pixels;
    uint32_t pitch;
    int32_t width,height;
    const uint8_t *texture,*palette,*multiply;
    /* Plain textures wrap over a full page unless the owner supplies
       a shorter span of rows. Clamp V at both ends of those spans. */
    unsigned texture_rows;
} FcRasterTarget;

void fc_raster_polygon(const FcRasterTarget *target,enum FcRasterMode mode,
                       const FcRasterVertex *vertices,unsigned count);
#endif
