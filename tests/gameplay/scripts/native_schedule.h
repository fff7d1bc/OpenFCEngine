/* Mission record scheduling. All inputs are PC-width words. Access to
 * records and execution of the two programs belongs to the caller. */
#ifndef FC_NATIVE_SCHEDULE_H
#define FC_NATIVE_SCHEDULE_H
#include <stdint.h>

typedef enum {
    FC_USES, FC_PERIOD, FC_COUNTDOWN, FC_CONDITION, FC_ACTION_PROGRAM
} FcRuleField;
#endif
