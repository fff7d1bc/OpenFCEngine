#ifndef FC_REWRITE_INITSVC_FRAME_H
#define FC_REWRITE_INITSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_initsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t initsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t initsvc_word(uint32_t p) { return initsvc_read(p,4); }
static inline uint32_t initsvc_byte(uint32_t p) { return initsvc_read(p,1); }
static inline uint32_t initsvc_half(uint32_t p) { return initsvc_read(p,2); }
static inline uint32_t initsvc_i16(uint32_t p) { return fc_frame_signed16(initsvc_half(p)); }
static inline uint32_t initsvc_i8(uint32_t p) { return fc_frame_signed8(initsvc_byte(p)); }

static inline void initsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void initsvc_store(uint32_t p,uint32_t v) { initsvc_write(p,v,4); }
static inline void initsvc_store16(uint32_t p,uint32_t v) { initsvc_write(p,v,2); }
static inline void initsvc_store8(uint32_t p,uint32_t v) { initsvc_write(p,v,1); }

static inline void initsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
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

/* The actor or effect supplies the current target. */
static inline void initsvc_callback(uint32_t site,uint32_t address,uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    (void)site;
    uint32_t target=initsvc_word(address);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) {
        MEM32(slot)=RECOMP_RETADDR;
        g_esp=slot;
        child();
        g_cur_func=parent;
    } else g_eax=0;
    if (pop) {
        player_add(g_esp,4*pop);
        g_esp+=4*pop;
    }
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use initsvc_call directly for arguments mixed with field reads. */
#define INITSVC_INVOKE(...) FC_FRAME_INVOKE(initsvc_call,__VA_ARGS__)
#endif
