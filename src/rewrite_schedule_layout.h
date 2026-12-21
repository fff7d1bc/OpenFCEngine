/* The table pointer is captured on entry, the count remains live. */
#ifndef FC_REWRITE_SCHEDULE_LAYOUT_H
#define FC_REWRITE_SCHEDULE_LAYOUT_H
#include "native_schedule.h"

enum {
    PC_RULE_TABLE=0x4a28d8, PC_RULE_COUNT=0x4a28dc,
    PC_RULE_BYTES=20, PC_RULE_PERIOD=4
};
static inline uint32_t pc_rule_field(uint32_t table,uint32_t row,FcRuleField field) {
    static const uint8_t offsets[]={
        [FC_USES]=0, [FC_PERIOD]=PC_RULE_PERIOD, [FC_COUNTDOWN]=8,
        [FC_CONDITION]=12, [FC_ACTION_PROGRAM]=16
    };
    return table+row*PC_RULE_BYTES+offsets[field];
}
/* The loader and its resumptions carry a cursor to the period word. */
static inline uint32_t pc_rule_from_period(uint32_t cursor,FcRuleField field) {
    return pc_rule_field(cursor-PC_RULE_PERIOD,0,field);
}
#endif
