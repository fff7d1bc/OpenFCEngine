#ifndef FC_REWRITE_FILEOPS_FRAME_H
#define FC_REWRITE_FILEOPS_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_fileops.h"

/* Explicit stack accesses stay on the guest stack. Dynamic pointers, including
   aliases to caller storage, use these same width-aware operations. */
static inline uint32_t fo_read(uint32_t p,unsigned width) {
    uint32_t v=fc_frame_load(p,width);
    return v;
}
static inline uint32_t fo_byte(uint32_t p) { return fo_read(p,1); }
static inline uint32_t fo_word(uint32_t p) { return fo_read(p,4); }
static inline uint32_t fo_high8(uint32_t high,uint32_t v) { return (high&0xffff00ffu)|((v&255)<<8); }
static inline void fo_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void fo_store(uint32_t p,uint32_t v) { fo_write(p,v,4); }
static inline void fo_store8(uint32_t p,uint32_t v) { fo_write(p,v,1); }
static inline void fo_test8(uint32_t v) { fc_frame_test8(v,v); }
static inline uint32_t fo_mask(uint32_t v,uint32_t mask) {
    player_flags(FK_TEST,v,mask,0);
    return v&mask;
}

static inline void fo_fail(void) { g_eax=UINT32_MAX; player_test(g_eax); }
static inline void fo_finish(uint32_t sp) { g_esp=sp+4; }

static inline void fo_event(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void fo_dispatch(void (*child)(void),uint32_t imported) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)imported;
    child();
    g_cur_func=parent;
}
static inline void fo_args(uint32_t top,const uint32_t *args,unsigned n) {
    for (unsigned i=n;i;i--) MEM32(top-4*(n-i+1))=args[i-1];
    g_esp=top-4*n;
}
static inline void fo_cdecl(uint32_t top,uint32_t site,void (*child)(void),
                             const uint32_t *args,unsigned n) {
    fo_args(top,args,n);
    fo_event(site,0);
    fo_dispatch(child,0);
    fo_event(site,1);
    if (n) {
        player_add(g_esp,4*n);
        g_esp+=4*n;
    }
}
#define FO_CALL(top,site,child,...) do { \
    const uint32_t fo_values[]={__VA_ARGS__}; \
    fo_cdecl((top),(site),(child),fo_values,sizeof fo_values/sizeof *fo_values); \
} while(0)

/* Only the direct memory form re-reads the IAT at the call instruction.
   Register-indirect calls reuse the saved target in ESI. The import bridge
   owns stdcall cleanup, including seven arguments for CreateFileA. */
static inline void fo_stdcall(uint32_t top,uint32_t site,uint32_t slot,
                               const uint32_t *args,unsigned n) {
    fo_args(top,args,n);
    fo_event(site,0);
    uint32_t target=slot?fo_word(slot):g_esi;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) fo_dispatch(child,target);
    else g_eax=0;
    fo_event(site,1);
}
#define FO_IAT(top,site,slot,...) do { \
    const uint32_t fo_values[]={__VA_ARGS__}; \
    fo_stdcall((top),(site),(slot),fo_values,sizeof fo_values/sizeof *fo_values); \
} while(0)
#endif
