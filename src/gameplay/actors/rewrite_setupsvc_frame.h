#ifndef FC_REWRITE_SETUPSVC_FRAME_H
#define FC_REWRITE_SETUPSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_setupsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t setupsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    fc_setupsvc_trace_operand(p,value,width,0);
#endif
    return value;
}
static inline uint32_t setupsvc_word(uint32_t p) { return setupsvc_read(p,4); }
static inline uint32_t setupsvc_byte(uint32_t p) { return setupsvc_read(p,1); }
static inline uint32_t setupsvc_half(uint32_t p) { return setupsvc_read(p,2); }
static inline uint32_t setupsvc_i16(uint32_t p) { return fc_frame_signed16(setupsvc_half(p)); }
static inline uint32_t setupsvc_i8(uint32_t p) { return fc_frame_signed8(setupsvc_byte(p)); }

static inline void setupsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    fc_setupsvc_trace_operand(p,v,width,1);
#endif
}
static inline void setupsvc_store(uint32_t p,uint32_t v) { setupsvc_write(p,v,4); }
static inline void setupsvc_store16(uint32_t p,uint32_t v) { setupsvc_write(p,v,2); }
static inline void setupsvc_store8(uint32_t p,uint32_t v) { setupsvc_write(p,v,1); }

static inline void setupsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    FcChildObserver observe=fc_setupsvc_trace_child;
#else
    FcChildObserver observe=NULL;
#endif
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use setupsvc_call directly for arguments mixed with field reads. */
#define SETUPSVC_INVOKE(...) FC_FRAME_INVOKE(setupsvc_call,__VA_ARGS__)

/* Setup helpers expose the original scratch flags to child frames. */
static inline void setup_zero(void) { player_test(g_eax=0); }
static inline void setup_reject(void) { player_test(g_eax=UINT32_MAX); }
static inline void setup_test8(uint32_t a,uint32_t b) { fc_frame_test8(a,b); }
#endif
