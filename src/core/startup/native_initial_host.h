#ifndef FC_NATIVE_INITIAL_HOST_H
#define FC_NATIVE_INITIAL_HOST_H

#include <stdint.h>
#include <string.h>
#include "platform/game_memory.h"

static inline void fc_init_host(unsigned char *image) {
    /* Texture coordinates use Q16. Clip against the inclusive limits of
       the reference view in quarter pixels, with reversed horizontal sign. */
    const float texture_unit=65536.0f;
    const float limits[]={-(640*4-1),480*4-1};
    memcpy(image + (0x4845f0 - FC_WORLD_START),&texture_unit,sizeof texture_unit);
    memcpy(image + (0x484660 - FC_WORLD_START),limits,sizeof limits);
}

#endif
