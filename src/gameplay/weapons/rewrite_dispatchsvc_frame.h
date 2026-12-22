#ifndef FC_REWRITE_DISPATCHSVC_FRAME_H
#define FC_REWRITE_DISPATCHSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_dispatchsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t dispatchsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t dispatchsvc_word(uint32_t p) { return dispatchsvc_read(p,4); }
static inline uint32_t dispatchsvc_byte(uint32_t p) { return dispatchsvc_read(p,1); }
static inline uint32_t dispatchsvc_half(uint32_t p) { return dispatchsvc_read(p,2); }
static inline uint32_t dispatchsvc_i16(uint32_t p) { return fc_frame_signed16(dispatchsvc_half(p)); }
static inline uint32_t dispatchsvc_i8(uint32_t p) { return fc_frame_signed8(dispatchsvc_byte(p)); }

static inline void dispatchsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void dispatchsvc_store(uint32_t p,uint32_t v) { dispatchsvc_write(p,v,4); }
static inline void dispatchsvc_store16(uint32_t p,uint32_t v) { dispatchsvc_write(p,v,2); }
static inline void dispatchsvc_store8(uint32_t p,uint32_t v) { dispatchsvc_write(p,v,1); }

static inline void dispatchsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* The actor supplies the current target. */
static inline void dispatchsvc_callback(uint32_t site,uint32_t address,uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    (void)site;
    uint32_t target=dispatchsvc_word(address);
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
   Use dispatchsvc_call directly for arguments mixed with field reads. */
#define DISPATCHSVC_INVOKE(...) FC_FRAME_INVOKE(dispatchsvc_call,__VA_ARGS__)

/* Effect requests read alternating color fields into two wider
   registers. The upper parts remain visible to the next call. */
static inline void dispatchsvc_effect_fields(uint32_t f) {
    g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_edi+68));
    g_edx=fc_frame_low16(g_edx,dispatchsvc_half(g_edi+66));
    MEM32(f-4)=1;
    MEM32(f-8)=0;
    MEM32(f-12)=0;
    MEM32(f-16)=g_ecx;
    g_ecx=fc_frame_low16(g_ecx,dispatchsvc_half(g_edi+64));
    MEM32(f-20)=g_edx;
    g_edx=fc_frame_low16(g_edx,dispatchsvc_half(g_edi+62));
    MEM32(f-24)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_edi+61));
    MEM32(f-28)=g_edx;
    g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(g_edi+60));
    MEM32(f-32)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,dispatchsvc_byte(g_edi+59));
    MEM32(f-36)=g_edx;
    g_edx=dispatchsvc_i16(g_edi+56);
    MEM32(f-40)=g_ecx;
    MEM32(f-44)=g_edx;
    g_ecx=dispatchsvc_i16(g_edi+54);
    MEM32(f-48)=g_ecx;
}
#endif
