#ifndef FC_ACTOR_METHODS_FRAME_H
#define FC_ACTOR_METHODS_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "actor_methods.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t routersvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t routersvc_word(uint32_t p) { return routersvc_read(p,4); }
static inline uint32_t routersvc_byte(uint32_t p) { return routersvc_read(p,1); }
static inline uint32_t routersvc_half(uint32_t p) { return routersvc_read(p,2); }
static inline uint32_t routersvc_i16(uint32_t p) { return fc_frame_signed16(routersvc_half(p)); }
static inline uint32_t routersvc_i8(uint32_t p) { return fc_frame_signed8(routersvc_byte(p)); }

static inline void routersvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void routersvc_store(uint32_t p,uint32_t v) { routersvc_write(p,v,4); }
static inline void routersvc_store16(uint32_t p,uint32_t v) { routersvc_write(p,v,2); }
static inline void routersvc_store8(uint32_t p,uint32_t v) { routersvc_write(p,v,1); }

static inline void routersvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use routersvc_call directly for arguments mixed with field reads. */
#define ROUTERSVC_INVOKE(...) FC_FRAME_INVOKE(routersvc_call,__VA_ARGS__)

/* Route helpers expose the original scratch flags to child frames. */
static inline void router_zero(void) { player_test(g_eax=0); }
static inline void router_reject(void) { player_test(g_eax=UINT32_MAX); }
#endif
