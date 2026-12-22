#ifndef FC_REWRITE_THREADSVC_FRAME_H
#define FC_REWRITE_THREADSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_threadsvc.h"
#include "native_threadsvc.h"

static inline uint32_t thread_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline void thread_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static const FcServiceTrace thread_calls={0};

static inline void thread_child(uint32_t frame,uint32_t site,void (*child)(void),
                              const uint32_t *args,unsigned n) {
    fc_service_cdecl(thread_calls,frame,site,child,args,n);
}
#define THREAD_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    thread_child(frame,site,child,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
static inline void thread_direct(uint32_t frame,uint32_t site,void (*child)(void)) {
    thread_child(frame,site,child,NULL,0);
}

/* OS calls load the live IAT. The optional finalizer uses its EAX
   target with no arguments. A thread exiting through the HLE never
   reaches the after-call marker. The PC can still return in fixtures. */
static inline void thread_indirect(uint32_t frame,uint32_t site,uint32_t slot,uint32_t cached,
                                 const uint32_t *args,unsigned n) {
    fc_frame_arguments(frame,args,n);
    fc_service_boundary(thread_calls,site,0);
    uint32_t target=slot?thread_word(slot):cached;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    fc_service_resolved(thread_calls,site,target,child);
}
#define THREAD_SERVICE(frame,site,slot,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    thread_indirect(frame,site,slot,cached,arguments,sizeof arguments/sizeof *arguments); \
} while(0)

static inline void thread_query(uint32_t frame,uint32_t site,uint32_t slot) {
    thread_indirect(frame,site,slot,0,NULL,0);
}
#endif
