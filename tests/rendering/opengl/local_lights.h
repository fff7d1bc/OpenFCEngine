#ifndef FC_LOCAL_LIGHTS_H
#define FC_LOCAL_LIGHTS_H
#include <math.h>
#include <stdint.h>

/* Observations of accepted effects in one camera. Positions and radii
   are in terrain units. Colour uses the draw packet's R, G, B bytes. */
enum fc_light_kind { FC_LIGHT_FLASH, FC_LIGHT_BEACON, FC_LIGHT_GLOW,
                     FC_LIGHT_WIDE_GLOW, FC_LIGHT_TRAIL, FC_LIGHT_FLAME,
                     FC_LIGHT_BURN, FC_LIGHT_LASER, FC_LIGHT_ELECTRIC, FC_LIGHT_KINDS };
struct fc_light_position {int32_t x,y,z;};

/* Two vec4 uniforms per light and one bit per light on a receiver. The
   GL 3.3 minimum still accommodates the 96 existing shadow transforms. */
enum { FC_LIGHT_LIMIT=12, FC_TILE_UNITS=8192 };
struct fc_light_source {
    struct fc_light_position center;
    float reach,rgb[3],rise;
    enum fc_light_kind kind;
};
struct fc_light_pass {
    struct fc_light_position eye;
    unsigned count;
    struct fc_light_source sources[FC_LIGHT_LIMIT];
    float basis[3][3]; /* Camera axes in world space, stored by world component. */
};

#endif
