#ifndef FC_REWRITE_SCHEDULE_H
#define FC_REWRITE_SCHEDULE_H
#include <stdint.h>
/* Standalone host fixtures can exercise this pass in isolation. */
void fc_update_mission_schedule(uint32_t elapsed);
#endif
