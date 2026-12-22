#ifndef FC_REWRITE_STREAMSVC_FRAME_H
#define FC_REWRITE_STREAMSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_streamsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t streamsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t streamsvc_word(uint32_t p) { return streamsvc_read(p,4); }
static inline uint32_t streamsvc_byte(uint32_t p) { return streamsvc_read(p,1); }
static inline uint32_t streamsvc_half(uint32_t p) { return streamsvc_read(p,2); }
static inline uint32_t streamsvc_i16(uint32_t p) { return fc_frame_signed16(streamsvc_half(p)); }
static inline uint32_t streamsvc_i8(uint32_t p) { return fc_frame_signed8(streamsvc_byte(p)); }

static inline void streamsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void streamsvc_store(uint32_t p,uint32_t v) { streamsvc_write(p,v,4); }
static inline void streamsvc_store16(uint32_t p,uint32_t v) { streamsvc_write(p,v,2); }
static inline void streamsvc_store8(uint32_t p,uint32_t v) { streamsvc_write(p,v,1); }

static inline void streamsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    (void)site;
    MEM32(slot)=RECOMP_RETADDR;
    g_esp=slot;
    child();
    g_cur_func=parent;
    if (pop) {
        player_add(g_esp,4*pop);
        g_esp+=4*pop;
    }
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use streamsvc_call directly for arguments mixed with field reads. */
#define STREAMSVC_INVOKE(...) FC_FRAME_INVOKE(streamsvc_call,__VA_ARGS__)
#endif
