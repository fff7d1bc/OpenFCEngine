/* Returning PC services. Each caller still chooses its resolver site,
   miss policy and stack cleanup. Tail jumps don't use this contract. */
#ifndef FC_REWRITE_SERVICE_CALL_H
#define FC_REWRITE_SERVICE_CALL_H
#include "rewrite_transfer.h"

typedef struct {
    void (*boundary)(uint32_t site,unsigned after);
    void (*indirect)(uint32_t target);
} FcServiceTrace;

static inline void fc_service_boundary(FcServiceTrace trace,uint32_t site,unsigned after) {
    if (trace.boundary) trace.boundary(site,after);
}

/* Entry and target resolution can change both owner and ESP. Capture the
   owner here and publish the decremented ESP before storing the sentinel.
   A direct call has no indirect target to report. */
static inline void fc_service_dispatch(FcServiceTrace trace,void (*child)(void),uint32_t target) {
    uint32_t owner=g_cur_func;
    fc_frame_push(RECOMP_RETADDR);
    if (target && trace.indirect) trace.indirect(target);
    child();
    g_cur_func=owner;
}

/* Already-pushed arguments are live on entry, including resumed calls. */
static inline void fc_service_direct(FcServiceTrace trace,uint32_t site,void (*child)(void)) {
    fc_service_boundary(trace,site,0);
    fc_service_dispatch(trace,child,0);
    fc_service_boundary(trace,site,1);
}

/* cdecl callers pop their arguments after the exit observer has seen
   the stack left by the child. Passing zero words still sets ESP. */
static inline void fc_service_cdecl(FcServiceTrace trace,uint32_t frame,uint32_t site,
                                    void (*child)(void),const uint32_t *args,unsigned words) {
    fc_frame_arguments(frame,args,words);
    fc_service_direct(trace,site,child);
    fc_frame_drop_words(words);
}

/* Entry precedes the live slot read. A miss still has an exit event,
   but no call, stack push or target observation. */
static inline void fc_service_resolved(FcServiceTrace trace,uint32_t site,uint32_t target,
                                       void (*child)(void)) {
    if (child) fc_service_dispatch(trace,child,target);
    else g_eax=0;
    fc_service_boundary(trace,site,1);
}

#endif
