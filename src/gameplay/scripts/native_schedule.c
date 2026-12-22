#include "native_schedule.h"

static int positive(uint32_t n) {
    return n && n<=INT32_MAX;
}

static void service(const FcMissionRules *r,uint32_t i,uint32_t dt) {
    void *ctx=r->context;
    if(!r->read(ctx,i,FC_USES))return;
    /* This is the rule's own timer. Only a strictly negative result
     * after 32-bit wrap triggers a test. Zero waits for another update. */
    uint32_t time_left=r->read(ctx,i,FC_COUNTDOWN)-dt;
    r->write(ctx,i,FC_COUNTDOWN,time_left);
    if(!(time_left>>31))return;

    /* An overdue rule catches up once per update. It can stay overdue,
     * even if its condition fails or its period is zero. */
    uint32_t period=r->read(ctx,i,FC_PERIOD);
    r->write(ctx,i,FC_COUNTDOWN,time_left+period);
    uint32_t condition=r->read(ctx,i,FC_CONDITION);
    uint32_t result=r->test(ctx,i,condition,time_left,period);
    if(!result)return;

    /* The predicate can select a different action, and that action can
     * replace the repeat count. Negative counts repeat indefinitely. */
    uint32_t action=r->read(ctx,i,FC_ACTION_PROGRAM);
    r->fire(ctx,i,action,result);
    uint32_t remaining=r->read(ctx,i,FC_USES);
    if(positive(remaining))r->write(ctx,i,FC_USES,remaining-1);
}

FcScheduleEnd fc_schedule_rules(const FcMissionRules *rules,uint32_t elapsed,uint32_t count) {
    uint32_t i=0;
    while(positive(count) && i<count) {
        service(rules,i,elapsed);
        /* A program can change the end of this pass. The table itself
         * stays bound to its starting address for the duration. */
        count=rules->size(rules->context);
        ++i;
    }
    return (FcScheduleEnd){i,count};
}
