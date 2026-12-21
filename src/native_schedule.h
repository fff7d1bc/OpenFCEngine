/* Mission record scheduling. All inputs are PC-width words. Access to
 * records and execution of the two programs belongs to the caller. */
#ifndef FC_NATIVE_SCHEDULE_H
#define FC_NATIVE_SCHEDULE_H
#include <stdint.h>

typedef enum {
    FC_USES, FC_PERIOD, FC_COUNTDOWN, FC_CONDITION, FC_ACTION_PROGRAM
} FcRuleField;

/* A negative period requests a full interval before the first test.
   The sign belongs to the scaled 32-bit value. Even zero takes a draw
   on the other path, keeping later random events in step. */
typedef struct {
    uint32_t scaled,period;
    int take_draw;
} FcRuleStart;

static inline FcRuleStart fc_rule_start(uint32_t units) {
    uint32_t scaled=units*5u;
    int negative=scaled>INT32_MAX;
    return (FcRuleStart){scaled,negative?0u-scaled:scaled,!negative};
}

typedef struct {
    void *context;
    uint32_t (*size)(void *);
    uint32_t (*read)(void *,uint32_t row,FcRuleField field);
    void (*write)(void *,uint32_t row,FcRuleField field,uint32_t value);
    uint32_t (*test)(void *,uint32_t row,uint32_t program,uint32_t expired,uint32_t period);
    void (*fire)(void *,uint32_t row,uint32_t program,uint32_t condition);
} FcMissionRules;

typedef struct {
    uint32_t visited,limit;
} FcScheduleEnd;

FcScheduleEnd fc_schedule_rules(const FcMissionRules *rules,uint32_t elapsed,uint32_t count);
#endif
