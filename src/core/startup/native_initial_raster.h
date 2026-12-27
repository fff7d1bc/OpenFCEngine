#ifndef FC_NATIVE_INITIAL_RASTER_H
#define FC_NATIVE_INITIAL_RASTER_H

#include <stdint.h>
#include <string.h>
#include "platform/game_memory.h"

static inline void fc_init_raster(unsigned char *image) {
    enum { width=640, height=480 };
    const uint32_t extent[]={width, height};
    const float clip[]={0, 0, width, height};
    memcpy(image + (0x48c988 - FC_WORLD_START),extent,sizeof extent);
    memcpy(image + (0x48c990 - FC_WORLD_START),clip,sizeof clip);
}

#endif
