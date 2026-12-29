#ifndef FC_WRECKAGE_H
#define FC_WRECKAGE_H
#include <stdint.h>

/* Wrecks can inherit a motion sample from earlier in the tick. */
void fc_begin_wreckage_tick(void);
/* Standalone host checks only. */
void fc_wreckage_motion(uint32_t value);
void fc_wreckage_rotation(uint32_t basis,uint32_t yaw,uint32_t pitch,uint32_t roll);
#endif
