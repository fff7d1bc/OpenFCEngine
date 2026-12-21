#ifndef FC_NATIVE_LINKSTATE_H
#define FC_NATIVE_LINKSTATE_H
#include <stdint.h>
#include "native_actor_class.h"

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
uint32_t fc_frame_mode(uint32_t flags);
#endif
