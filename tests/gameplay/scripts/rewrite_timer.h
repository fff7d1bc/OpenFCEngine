#ifndef FC_REWRITE_TIMER_H
#define FC_REWRITE_TIMER_H
#include <stdint.h>
/* Standalone host fixtures can exercise this pass in isolation. */
void fc_update_script_timers(uint32_t elapsed);
#endif
