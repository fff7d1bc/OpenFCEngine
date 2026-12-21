#ifndef FC_NATIVE_PLAYERBODY_ACTORS_H
#define FC_NATIVE_PLAYERBODY_ACTORS_H
#include <stdint.h>

typedef struct {
    uint32_t movement,pose;
    uint8_t movement_rest,pose_rest;
} FcPlayerCadence;

FcPlayerCadence fc_body_cadence(uint32_t delta,uint8_t movement,uint8_t pose);
uint32_t fc_body_mesh_mask(uint32_t blend,int proxy);
uint32_t fc_body_glow_level(uint32_t count,uint32_t current,uint32_t phase);
uint32_t fc_body_arrow_height(uint32_t blend);
uint32_t fc_body_arrow_color(uint32_t intensity);
uint32_t fc_body_arrow_depth(int16_t first,int16_t second);
uint32_t fc_body_beam_end(uint32_t position,uint32_t axis);
#endif
