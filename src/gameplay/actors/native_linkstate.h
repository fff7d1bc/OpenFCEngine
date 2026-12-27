#ifndef FC_NATIVE_LINKSTATE_H
#define FC_NATIVE_LINKSTATE_H
#include <stdint.h>
#include "actor_catalog.h"

/* A blocked script skips the hook read. The other values are the
   mode argument passed to a nonzero hook. */
enum FcRetirementScript {
    FC_RETIRE_SCRIPT_COMMAND=0, FC_RETIRE_SCRIPT_DEFAULT=1, FC_RETIRE_SCRIPT_BLOCKED
};
enum FcRetirementScript fc_retirement_script(uint32_t flags);

/* A zero duration skips prop creation. If creation fails, use fresh
   actor flags to prepare the replacement descriptor. */
enum { FC_REMAINS_TIME=18000 };
uint32_t fc_remains_duration(uint32_t flags);
uint32_t fc_remains_descriptor_flags(uint32_t flags);
/* Old recordings include the low byte observed in the team field of
   an inert wreck. It is not a new affiliation for the defeated actor. */
void fc_begin_wreckage_tick(void);
void fc_wreckage_motion(uint32_t value);
void fc_wreckage_rotation(uint32_t basis,uint32_t yaw,uint32_t pitch,uint32_t roll);
void fc_wreckage_script(enum FcRetirementScript mode);
void fc_wreckage_shell_trace(void);
void fc_wreckage_impact(uint32_t part,uint32_t effect);
uint8_t fc_wreckage_tag(enum FcActorHandler kind,int impact,uint32_t part,uint32_t view_x);
uint32_t fc_frame_mode(uint32_t flags);
#endif
