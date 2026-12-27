#ifndef FC_MISSION_REGIONS_H
#define FC_MISSION_REGIONS_H
#include <stdint.h>

/* Returns true when the encounter consumes the region. */
int fc_region_contact(uint32_t region,uint32_t actor);
void fc_update_regions(uint32_t elapsed);
#endif
