#ifndef FC_EFFECT_UPDATE_H
#define FC_EFFECT_UPDATE_H
#include <stdint.h>

void fc_stop_effect(uint32_t owner);
/* A true result asks the caller to unlink and release the owner. */
int fc_age_effect(uint32_t owner,uint32_t elapsed);
void fc_update_proximity(void);
#endif
