/* Run a real rule through the host scheduler and expression evaluator. */
#include <assert.h>
#include <stdio.h>
#include "script_queries.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "platform/records.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint8_t page[65536], globals[65536];
enum { TABLE=0x4a1000 };
static uint32_t field(FcRuleField key) {
    return fc_get_u32(pc_rule_field(TABLE,0,key));
}

/* Why can a mission keep running after its third objective?
   An invented event counts it, but a separate rule must come due and
   start an end delay. These programs, slots and times are test data. */
enum { EVENT, CONDITION, ACTION };
#define LITERAL(n) (0x80u + (n))
static const uint8_t script[][8]={
    [EVENT]     = { LITERAL(7), EX_INC_USER, 0 },
    [CONDITION] = { LITERAL(7), EX_READ_USER, LITERAL(2), EX_GREATER, 0 },
    [ACTION]    = { LITERAL(1), LITERAL(11), EX_SET_GLOBAL,
                    LITERAL(19), LITERAL(1), EX_SET_REFERENCE, 0 }
};

enum {
    PROGRAMS=0x4a3000, SESSION=0x4a5000, USERS=0x4a6000,
    OBJECTIVES=USERS+4*7, RESULT=SESSION+4*11, DELAY=0x4a7000
};
static unsigned checks, fires;

static uint32_t evaluate(uint32_t program) {
    assert(program<=ACTION);
    uint32_t key=PROGRAMS+program*sizeof script[0];
    return fc_test_program_run(key,0,UINT32_MAX,0,NULL);
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    assert(!event && initial==UINT32_MAX && !owner);
    assert(field(FC_COUNTDOWN)==3 && field(FC_USES)==1);
    if (program==CONDITION) ++checks;
    else {
        assert(program==ACTION);
        ++fires;
    }
    return evaluate(program);
}
static void step(uint32_t elapsed,uint32_t timer,unsigned tests,unsigned actions) {
    fc_update_mission_schedule(elapsed);
    assert(field(FC_COUNTDOWN)==timer && checks==tests && fires==actions);
    assert(field(FC_USES)==1-fires);
    assert(fc_get_u32(RESULT)==fires && fc_get_u32(DELAY)==fires*19);
    printf("%u objectives, elapsed %u -> timer %u, checks %u, actions %u\n",
           (unsigned)fc_get_u32(OBJECTIVES),(unsigned)elapsed,(unsigned)timer,checks,fires);
}
static void delayed_objective(void) {
    fc_record_pages[TABLE>>16]=(FcRecordPage){page,sizeof page};
    fc_record_pages[PC_SESSION>>16]=(FcRecordPage){globals,sizeof globals};
    memcpy(fc_game_pointer(PROGRAMS),script,sizeof script);
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(PC_SCRIPT_USERS,USERS);
    fc_set_u32(SESSION+PC_SESSION_REFERENCES+4,DELAY);
    fc_set_u32(PC_RULE_COUNT,1);
    fc_set_u32(PC_RULE_TABLE,TABLE);
    fc_set_u32(pc_rule_field(TABLE,0,FC_USES),1);
    fc_set_u32(pc_rule_field(TABLE,0,FC_PERIOD),4);
    fc_set_u32(pc_rule_field(TABLE,0,FC_COUNTDOWN),1);
    fc_set_u32(pc_rule_field(TABLE,0,FC_CONDITION),CONDITION);
    fc_set_u32(pc_rule_field(TABLE,0,FC_ACTION_PROGRAM),ACTION);
    evaluate(EVENT);
    evaluate(EVENT);
    assert(fc_get_u32(OBJECTIVES)==2);
    step(2,3,1,0); /* 1 - 2 = -1. Reload to 3, then 2 > 2 fails. */
    evaluate(EVENT);
    assert(fc_get_u32(OBJECTIVES)==3);
    step(3,0,1,0); /* 3 - 3 = 0. No condition check yet. */
    step(1,3,2,1); /* 0 - 1 = -1. Now 3 > 2 passes. */
    step(4,3,2,1); /* Single use spent. The rule stays idle. */
}

int main(void) {
    delayed_objective();
    return 0;
}
