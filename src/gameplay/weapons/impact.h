#ifndef FC_IMPACT_H
#define FC_IMPACT_H

#include "native_projectile.h"

/* Mode zero selects the alternate effect. Other modes apply the damage
   channels. Variant mode also allows a random choice on channel zero.
   Optional placement overrides are borrowed only during this call. */
void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode);
#endif
