#ifndef FC_EFFECT_REQUEST_H
#define FC_EFFECT_REQUEST_H
#include <stdint.h>

/* An immediate request borrows the optional placement record for the
   duration of the call. A queued actor request stores its ID instead. */
uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *overrides,
                           uint32_t bank,uint32_t handler);
uint32_t fc_attach_effect(uint32_t owner,uint32_t code,uint32_t bank,
                          const void *overrides,uint32_t handler,int force);
uint32_t fc_spawn_effect(uint32_t link,uint32_t parent,uint32_t code,
                         const void *overrides,uint32_t bank);
void fc_effect_center(uint32_t player,volatile uint32_t point[3]);
#endif
