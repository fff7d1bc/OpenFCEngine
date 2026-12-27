#include "platform/records.h"
#include "native_timer.h"
#include "rewrite_timer.h"
#include "gameplay/rewrite_session_layout.h"

static uint32_t read_slot(void *context,unsigned slot) {
    return fc_get_u32(*(const uint32_t *)context+4*slot);
}
static void write_slot(void *context,unsigned slot,uint32_t value) {
    fc_set_u32(*(const uint32_t *)context+4*slot,value);
}

void fc_update_script_timers(uint32_t elapsed) {
    /* A timer can alias the pointer to its own bank. Bind it once. */
    uint32_t base=fc_get_u32(PC_SCRIPT_TIMERS);
    const FcTimerBank bank={&base,read_slot,write_slot};
    fc_advance_mission_timers(&bank,elapsed);
}
