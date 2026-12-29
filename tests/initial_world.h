#ifndef FC_INITIAL_WORLD_H
#define FC_INITIAL_WORLD_H
#include "platform/game_memory.h"

/* An exclusive first record page (64 KiB), cleared by world creation. */
void fc_initial_values(uint8_t *world);

void fc_init_language(uint8_t *world);
void fc_init_controls(uint8_t *world);
void fc_geo_math(uint8_t *world);
void fc_geo_views(uint8_t *world);
void fc_geo_terrain(uint8_t *world);
void fc_init_geometry(uint8_t *world);
#endif
