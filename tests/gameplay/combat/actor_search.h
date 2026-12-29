#ifndef FC_ACTOR_SEARCH_H
#define FC_ACTOR_SEARCH_H
#include <stddef.h>
#include <stdint.h>

enum FcSearchMode {
    FC_SEARCH_FIRST=0, FC_SEARCH_RANGE=1, FC_SEARCH_RANDOM=2,
    FC_SEARCH_VISIBLE=3, FC_SEARCH_SELF=6
};

/* field and value are the authored selector and operand. Mode determines
   whether range, angular cutoff and line of sight take part in the search. */
typedef struct {
    uint32_t field,value,mode,range,cutoff;
    uint8_t prefer_priority;
} FcTargetQuery;
_Static_assert(sizeof(FcTargetQuery)==24 && _Alignof(FcTargetQuery)==4 &&
               offsetof(FcTargetQuery,prefer_priority)==20,"target selector layout");

uint32_t fc_find_target(uint32_t source,FcTargetQuery query);
#endif
