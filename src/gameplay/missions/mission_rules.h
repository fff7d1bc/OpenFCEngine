#ifndef FC_MISSION_RULES_H
#define FC_MISSION_RULES_H
#include <stdint.h>

void fc_split_explosion(uint32_t actor,uint32_t extra);
/* A recognised code consumes the input even if its action is disabled. */
int fc_apply_code(uint32_t digits,unsigned player);
#endif
