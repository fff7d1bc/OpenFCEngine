#ifndef FC_MISSION_RULES_H
#define FC_MISSION_RULES_H
#include <stdint.h>

/* A recognised code consumes the input even if its action is disabled. */
int fc_apply_code(uint32_t digits,unsigned player);
#endif
