#ifndef FC_VITALS_H
#define FC_VITALS_H
#include <stdint.h>

void fc_clear_player_overrides(void);
void fc_reset_meter(uint32_t meter);
void fc_initialize_meter(uint32_t meter,uint32_t current,uint32_t limit);
void fc_update_meter(uint32_t player,unsigned index,uint32_t amount);
void fc_refresh_injury(uint32_t actor,int32_t previous);
#endif
