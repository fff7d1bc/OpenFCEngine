#ifndef FC_CADENCE_H
#define FC_CADENCE_H
#include <stdint.h>

void fc_init_cadence(uint32_t settings,uint32_t weapon);
/* A mounted weapon may ask whether a shot is ready without committing it.
   A parent, if present, sends commands before the actor carrying the gun. */
uint8_t fc_update_cadence(uint32_t weapon,uint32_t elapsed,uint32_t actor,
                          uint32_t parent,uint32_t commit);
#endif
