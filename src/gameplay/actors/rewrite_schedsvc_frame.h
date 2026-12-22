#ifndef FC_REWRITE_SCHEDSVC_FRAME_H
#define FC_REWRITE_SCHEDSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_schedsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t schedsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t schedsvc_word(uint32_t p) { return schedsvc_read(p,4); }
static inline uint32_t schedsvc_byte(uint32_t p) { return schedsvc_read(p,1); }
static inline uint32_t schedsvc_half(uint32_t p) { return schedsvc_read(p,2); }
static inline uint32_t schedsvc_i16(uint32_t p) { return fc_frame_signed16(schedsvc_half(p)); }
static inline uint32_t schedsvc_i8(uint32_t p) { return fc_frame_signed8(schedsvc_byte(p)); }

static inline void schedsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void schedsvc_store(uint32_t p,uint32_t v) { schedsvc_write(p,v,4); }
static inline void schedsvc_store16(uint32_t p,uint32_t v) { schedsvc_write(p,v,2); }
static inline void schedsvc_store8(uint32_t p,uint32_t v) { schedsvc_write(p,v,1); }

static inline void schedsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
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
static inline void schedsvc_callback(uint32_t site,uint32_t address,uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    (void)site;
    uint32_t target=schedsvc_word(address);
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
   Use schedsvc_call directly for arguments mixed with field reads. */
#define SCHEDSVC_INVOKE(...) FC_FRAME_INVOKE(schedsvc_call,__VA_ARGS__)
#endif
