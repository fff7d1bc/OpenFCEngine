#ifndef FC_FLOOR_H
#define FC_FLOOR_H
#include <stdint.h>
#include <stddef.h>

/* Optional outputs. A platform search runs only if support is supplied.
   No terrain sample clears material and leaves normal and support intact. */
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support);
/* Rank -2 selects the bottom, -1 the top, and 0..2 index from the bottom. */
uint32_t fc_ranked_floor(const volatile uint32_t point[3],int32_t rank);

void fc_local_point(const volatile uint32_t pose[12],const volatile uint32_t point[3],
                    volatile uint32_t out[3]);
#endif
