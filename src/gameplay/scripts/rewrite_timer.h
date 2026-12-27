#ifndef FC_REWRITE_TIMER_H
#define FC_REWRITE_TIMER_H
#include <stdint.h>
enum { FC_TIMER_ENTRY = 0x457510 };
void fc_update_script_timers(uint32_t elapsed, uint32_t frame);
void fc_guest_timer(void);
#endif
