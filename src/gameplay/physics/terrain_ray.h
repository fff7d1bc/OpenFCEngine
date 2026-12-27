#ifndef FC_TERRAIN_RAY_H
#define FC_TERRAIN_RAY_H
#include "native_segment.h"

/* Packed XYZ points, also usable directly in a mission record. A nonzero
   mode includes floors. Return material in the high byte, surface kind
   in the low byte, or zero on miss. Write optional outputs only on hit. */
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode);
/* Use the same entry wall for player beams and their aiming line.
   As above, the low byte identifies the surface. */
uint32_t fc_cast_player_beam(const uint32_t origin[3],const uint32_t aim[3],uint32_t hit[3]);
/* All edges of one footprint share the wall selection threshold. */
uint32_t fc_cast_footprint(FcWallSelection *walls,const void *start,const void *end,void *hit);
#endif
