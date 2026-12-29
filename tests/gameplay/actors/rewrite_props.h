#ifndef FC_REWRITE_PROPS_H
#define FC_REWRITE_PROPS_H
#include <stdint.h>

/* The definition is a mission record key. Wreckage is created directly
   from its source actor by the simulation. */
int fc_create_mission_prop(uint32_t definition,uint32_t model);
void fc_update_prop_voices(uint32_t elapsed);
void fc_update_props(uint32_t z,uint32_t x,uint32_t fields);
#endif
