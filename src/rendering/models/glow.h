#ifndef FC_DRAW_GLOW_H
#define FC_DRAW_GLOW_H
#include <stdint.h>

enum FcGlowStyle { FC_GLOW_FAN, FC_GLOW_STAR };

/* The high 24 phase bits give the angular offset. The low byte selects
   the first fan edge or the shift of a star's inner vertices. */
void fc_draw_glow(enum FcGlowStyle style,const void *projected,
                  uint32_t primary,uint32_t secondary,uint32_t cap,
                  uint32_t size,uint32_t bias,uint32_t phase);

#endif
