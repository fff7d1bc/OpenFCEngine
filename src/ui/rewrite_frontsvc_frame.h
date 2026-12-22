#ifndef FC_REWRITE_FRONTSVC_FRAME_H
#define FC_REWRITE_FRONTSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_frontsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t frontsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t frontsvc_word(uint32_t p) { return frontsvc_read(p,4); }
static inline uint32_t frontsvc_byte(uint32_t p) { return frontsvc_read(p,1); }
static inline uint32_t frontsvc_half(uint32_t p) { return frontsvc_read(p,2); }
static inline uint32_t frontsvc_i16(uint32_t p) { return fc_frame_signed16(frontsvc_half(p)); }
static inline uint32_t frontsvc_i8(uint32_t p) { return fc_frame_signed8(frontsvc_byte(p)); }

static inline void frontsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void frontsvc_store(uint32_t p,uint32_t v) { frontsvc_write(p,v,4); }
static inline void frontsvc_store16(uint32_t p,uint32_t v) { frontsvc_write(p,v,2); }
static inline void frontsvc_store8(uint32_t p,uint32_t v) { frontsvc_write(p,v,1); }

static inline void frontsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use frontsvc_call directly for arguments mixed with field reads. */
#define FRONTSVC_INVOKE(...) FC_FRAME_INVOKE(frontsvc_call,__VA_ARGS__)

/* These flags are visible at the next child boundary or at return. */
static inline void menu_zero(void) { player_test(g_eax=0); }
#endif
