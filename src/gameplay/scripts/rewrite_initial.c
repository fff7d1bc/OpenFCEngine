/* A write to a bank can change the address used by the next write. */
#include "platform/records.h"
#include "math/native_rng.h"
#include "native_initial.h"
#include "rewrite_expression.h"
#include "gameplay/rewrite_session_layout.h"

static const uint32_t mission_banks[]={
    [FC_INITIAL_GLOBAL]=PC_SESSION, [FC_INITIAL_SAMPLE]=PC_SCRIPT_SAMPLES,
    [FC_INITIAL_USER]=PC_SCRIPT_USERS, [FC_INITIAL_TIMER]=PC_SCRIPT_TIMERS
};

static uint32_t mission_draw(unsigned ordinal) {
    (void)ordinal;
    return fc_random_primary();
}
static void mission_set(FcInitialBank bank,unsigned index,uint32_t value) {
    uint32_t array=fc_get_u32(mission_banks[bank]);
    fc_set_u32(array+index*4,value);
}
static void bind_variables(void) {
    /* Reference zero follows the clock. Scripts set the end countdown
       through reference two. Bind addresses, keeping both values live. */
    static const uint32_t links[]={PC_MISSION_CLOCK,0x511f5c,PC_MISSION_COUNTDOWN,PC_PENDING_SOUND};
    for (unsigned i=0;i<4;i++) {
        uint32_t session=fc_get_u32(PC_SESSION);
        fc_set_u32(session+PC_SESSION_REFERENCES+4*i,links[i]);
    }
}
static void script_inhibit(uint8_t value) {
    fc_set_u8(PC_EXPR_INHIBIT,value);
}

void fc_initialize_scripts(void) {
    const FcMissionStartup init={mission_draw,mission_set,bind_variables,script_inhibit};
    fc_initialize_mission(&init);
}
void fc_stop_scripts(void) {
    script_inhibit(1);
}
