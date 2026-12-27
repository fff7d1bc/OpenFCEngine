#ifndef FC_REWRITE_PROPS_H
#define FC_REWRITE_PROPS_H
#include <stdint.h>

/* Definition points into a mission file or an immediate wreckage record.
   A supplied pose replaces the authored transform and scaling. */
int fc_create_prop(const void *definition,uint32_t model,uint32_t duration,uint32_t pose);
void fc_update_prop_voices(uint32_t elapsed);
void fc_update_props(uint32_t z,uint32_t x,uint32_t fields);
#endif
