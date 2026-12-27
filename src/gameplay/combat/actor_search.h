#ifndef FC_ACTOR_SEARCH_H
#define FC_ACTOR_SEARCH_H
#include "gameplay/physics/native_segment.h"

/* field and value are the authored selector and operand. Mode determines
   whether range, angular cutoff and line of sight take part in the search. */
typedef struct {
    uint32_t field,value,mode,range,cutoff;
    uint8_t prefer_priority;
} FcTargetQuery;

uint32_t fc_find_target(uint32_t source,FcTargetQuery query);
#endif
