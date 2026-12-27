/* A retirement script can change an objective count. A separate
   scheduled condition reads that count and can start the end delay. */
#include "platform/records.h"
#include "rewrite_schedule_layout.h"
#include "rewrite_schedule.h"
#include "rewrite_expression.h"

static uint32_t size(void *ctx) {
    (void)ctx;
    return fc_get_u32(PC_RULE_COUNT);
}
static uint32_t read_rule(void *ctx,uint32_t row,FcRuleField field) {
    return fc_get_u32(pc_rule_field(*(const uint32_t *)ctx,row,field));
}
static void write_rule(void *ctx,uint32_t row,FcRuleField field,uint32_t value) {
    fc_set_u32(pc_rule_field(*(const uint32_t *)ctx,row,field),value);
}
static uint32_t predicate(void *ctx,uint32_t row,uint32_t program,uint32_t expired,uint32_t period) {
    (void)ctx;
    (void)row;
    (void)expired;
    (void)period;
    return fc_run_expression(program,0,UINT32_MAX,0);
}
static void action(void *ctx,uint32_t row,uint32_t program,uint32_t condition) {
    (void)ctx;
    (void)row;
    (void)condition;
    fc_run_expression(program,0,UINT32_MAX,0);
}

void fc_update_mission_schedule(uint32_t elapsed) {
    /* A program can change the end of the pass. The original table
       remains bound for every condition and action in this update. */
    uint32_t count=fc_get_u32(PC_RULE_COUNT);
    if ((int32_t)count<=0) return;
    uint32_t base=fc_get_u32(PC_RULE_TABLE);
    const FcMissionRules rules={&base,size,read_rule,write_rule,predicate,action};
    fc_schedule_rules(&rules,elapsed,count);
}
