#ifndef FC_REWRITE_HUDSVC_FRAME_H
#define FC_REWRITE_HUDSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_hudsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t hudsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t hudsvc_word(uint32_t p) { return hudsvc_read(p,4); }
static inline uint32_t hudsvc_byte(uint32_t p) { return hudsvc_read(p,1); }
static inline uint32_t hudsvc_half(uint32_t p) { return hudsvc_read(p,2); }
static inline uint32_t hudsvc_i16(uint32_t p) { return fc_frame_signed16(hudsvc_half(p)); }
static inline uint32_t hudsvc_i8(uint32_t p) { return fc_frame_signed8(hudsvc_byte(p)); }

static inline void hudsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void hudsvc_store(uint32_t p,uint32_t v) { hudsvc_write(p,v,4); }
static inline void hudsvc_store16(uint32_t p,uint32_t v) { hudsvc_write(p,v,2); }
static inline void hudsvc_store8(uint32_t p,uint32_t v) { hudsvc_write(p,v,1); }

static inline void hudsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use hudsvc_call directly for arguments mixed with field reads. */
#define HUDSVC_INVOKE(...) FC_FRAME_INVOKE(hudsvc_call,__VA_ARGS__)

/* These flags are visible at the next child boundary or at return. */
static inline void hud_zero(void) { player_test(g_eax=0); }
#endif
