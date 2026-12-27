#include "actor_callbacks.h"

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    switch (target) {
#define FC_CALL_METHOD(kind,function) case kind: return function(message);
    FC_ACTOR_HANDLERS(FC_CALL_METHOD)
#undef FC_CALL_METHOD
    default: return 0;
    }
}
