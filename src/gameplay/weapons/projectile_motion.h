#ifndef FC_PROJECTILE_MOTION_H
#define FC_PROJECTILE_MOTION_H
#include <stdint.h>

void fc_advance_split(uint32_t shell,uint32_t elapsed);
void fc_advance_mine(uint32_t mine,uint32_t elapsed);
#endif
