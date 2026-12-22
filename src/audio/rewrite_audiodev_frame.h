#ifndef FC_REWRITE_AUDIODEV_FRAME_H
#define FC_REWRITE_AUDIODEV_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_audiodev.h"

/* A pointer passed by the guest can refer to an argument or a local in the
   caller's frame. Only explicit ESP addresses bypass the field recorder. */
static inline uint32_t ad_read(uint32_t p,unsigned n) {
    uint32_t value=fc_frame_load(p,n);
    return value;
}
static inline uint32_t ad_word(uint32_t p) { return ad_read(p,4); }
static inline uint32_t ad_half(uint32_t p) { return ad_read(p,2); }
static inline uint32_t ad_byte(uint32_t p) { return ad_read(p,1); }
static inline uint32_t ad_sbyte(uint32_t p) { return fc_frame_signed8(ad_read(p,1)); }
static inline void ad_write(uint32_t p,uint32_t v,unsigned n) {
    v=fc_frame_store(p,v,n);
}
static inline void ad_store(uint32_t p,uint32_t value) { ad_write(p,value,4); }
static inline void ad_store8(uint32_t p,uint32_t value) { ad_write(p,value,1); }
static inline void ad_store16(uint32_t p,uint32_t value) { ad_write(p,value,2); }
static inline void ad_test8(uint32_t value) { fc_frame_test8(value,value); }
static inline void ad_event(uint32_t site,unsigned after) {
    (void)site; (void)after;
}
static inline void ad_args(uint32_t top,const uint32_t *args,unsigned n) {
    for (unsigned i=n;i;i--) MEM32(top-4*(n-i+1))=args[i-1];
    g_esp=top-4*n;
}
static inline void ad_invoke(void (*child)(void),uint32_t method) {
    uint32_t owner=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)method;
    child();
    g_cur_func=owner;
}
static inline void ad_call(uint32_t site,void (*child)(void),unsigned cleanup) {
    ad_event(site,0);
    ad_invoke(child,0);
    ad_event(site,1);
    if (cleanup) {
        player_add(g_esp,cleanup);
        g_esp+=cleanup;
    }
}
/* The two calls via 460ce4 and 460cea use the original stdcall import
   thunks. The normal direct calls keep caller cleanup, including flags. */
#define AD_DIRECT(top,site,child,callee_pops,...) do { \
    const uint32_t ad_values[]={0,__VA_ARGS__}; \
    unsigned ad_count=sizeof ad_values/sizeof *ad_values-1; \
    ad_args((top),ad_values+1,ad_count); \
    ad_call((site),(child),(callee_pops)?0:4*ad_count); \
} while(0)
#define AD_CALL(top,site,child,...) AD_DIRECT(top,site,child,0,__VA_ARGS__)
#define AD_THUNK(top,site,child,...) AD_DIRECT(top,site,child,1,__VA_ARGS__)

/* Read the method from the live vtable only after the argument pushes.
   The runtime shim owns the return word and all argument cleanup. */
static inline void ad_method(uint32_t site,uint32_t slot) {
    ad_event(site,0);
    uint32_t target=ad_word(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) ad_invoke(child,target);
    else g_eax=0;
    ad_event(site,1);
}
#define AD_METHOD(top,site,slot,...) do { \
    const uint32_t ad_values[]={__VA_ARGS__}; \
    ad_args((top),ad_values,sizeof ad_values/sizeof *ad_values); \
    ad_method((site),(slot)); \
} while(0)
#endif
