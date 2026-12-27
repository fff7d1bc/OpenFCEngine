#ifndef FC_EFFECT_DOME_H
#define FC_EFFECT_DOME_H
#include <stdint.h>

uint32_t fc_create_dome(int16_t requested,uint8_t mode);
void fc_release_dome(uint32_t dome);
#endif
