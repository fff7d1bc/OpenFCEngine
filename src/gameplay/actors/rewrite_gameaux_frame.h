#ifndef FC_REWRITE_GAMEAUX_FRAME_H
#define FC_REWRITE_GAMEAUX_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_gameaux.h"

static inline uint32_t aux_read(uint32_t p,unsigned n) {
    uint32_t v=fc_frame_load(p,n);
    return v;
}
static inline uint32_t aux_word(uint32_t p) { return aux_read(p,4); }
static inline uint32_t aux_half(uint32_t p) { return aux_read(p,2); }
static inline uint32_t aux_byte(uint32_t p) { return aux_read(p,1); }
static inline uint32_t aux_i16(uint32_t p) { return fc_frame_signed16(aux_half(p)); }
static inline uint32_t aux_i8(uint32_t p) { return fc_frame_signed8(aux_byte(p)); }
static inline void aux_write(uint32_t p,uint32_t v,unsigned n) {
    v=fc_frame_store(p,v,n);
}
static inline void aux_store(uint32_t p,uint32_t v) { aux_write(p,v,4); }
static inline void aux_store16(uint32_t p,uint32_t v) { aux_write(p,v,2); }
static inline void aux_store8(uint32_t p,uint32_t v) { aux_write(p,v,1); }
static inline void aux_test8(uint32_t x) { fc_frame_test8(x,x); }
static inline void aux_call(uint32_t sp,uint32_t site,recomp_func_t child,unsigned count,
                            const uint32_t *args) {
    uint32_t parent=g_cur_func;
    g_esp=sp-4*count;
    for (unsigned i=count;i>0;--i) MEM32(g_esp+4*(i-1))=args[i-1];
    (void)site;
    if (!child) {
        uint32_t target=site==0x44ac6d ? g_eax : aux_word(g_ebx+4);
        RECOMP_ICALL_TRACE(target);
        child=RECOMP_RESOLVE_SITE(target);
    }
    if (child) {
        g_esp-=4;
        MEM32(g_esp)=RECOMP_RETADDR;
        child();
        g_cur_func=parent;
    } else g_eax=0;
    player_add(g_esp,4*count);
    g_esp+=4*count;
}
#define AUX_CALL(frame,site,child,...) do { \
    const uint32_t fc_args[]={__VA_ARGS__}; \
    aux_call((frame),(site),(child),sizeof fc_args/sizeof *fc_args,fc_args); \
} while(0)
#endif
