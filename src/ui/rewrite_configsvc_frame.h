#ifndef FC_REWRITE_CONFIGSVC_FRAME_H
#define FC_REWRITE_CONFIGSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_configsvc.h"

/* Explicit stack accesses stay on the guest stack. Dynamic pointers, including
   aliases to caller storage, use these same width-aware operations. */
static inline uint32_t config_read(uint32_t p,unsigned width) {
    uint32_t v=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return v;
}
static inline uint32_t cfg_byte(uint32_t p) { return config_read(p,1); }
static inline uint32_t cfg_word(uint32_t p) { return config_read(p,4); }
static inline uint32_t cfg_low8(uint32_t high,uint32_t v) { return (high&0xffffff00u)|(v&255); }
static inline uint32_t cfg_high8(uint32_t high,uint32_t v) { return (high&0xffff00ffu)|((v&255)<<8); }
static inline void config_write(uint32_t p,uint32_t v,unsigned width) {
    if (width==4) MEM32(p)=v;
    else if (width==2) MEM16(p)=v=(uint16_t)v;
    else MEM8(p)=v=(uint8_t)v;
}
static inline void cfg_store(uint32_t p,uint32_t v) { config_write(p,v,4); }
static inline void cfg_store8(uint32_t p,uint32_t v) { config_write(p,v,1); }
static inline void cfg_cmp8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void cfg_test8(uint32_t v) {
    player_flags(FK_NARROW(FK_TEST,24),v<<24,v<<24,0);
}
static inline uint32_t cfg_mask(uint32_t v,uint32_t mask) {
    player_flags(FK_TEST,v,mask,0);
    return v&mask;
}

static inline void cfg_event(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void cfg_dispatch(void (*child)(void),uint32_t imported) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)imported;
    child();
    g_cur_func=parent;
}
static inline void cfg_args(uint32_t top,const uint32_t *args,unsigned n) {
    for (unsigned i=n;i;i--) MEM32(top-4*(n-i+1))=args[i-1];
    g_esp=top-4*n;
}
static inline void cfg_cdecl(uint32_t top,uint32_t site,void (*child)(void),
                             const uint32_t *args,unsigned n) {
    cfg_args(top,args,n);
    cfg_event(site,0);
    cfg_dispatch(child,0);
    cfg_event(site,1);
    if (n) {
        player_add(g_esp,4*n);
        g_esp+=4*n;
    }
}
#define CONFIG_CALL(top,site,child,...) do { \
    const uint32_t config_values[]={__VA_ARGS__}; \
    cfg_cdecl((top),(site),(child),config_values,sizeof config_values/sizeof *config_values); \
} while(0)

/* Only the direct memory form re-reads the IAT at the call instruction.
   Register-indirect calls reuse the saved target in ESI. The import bridge
   owns stdcall cleanup, including the nine arguments for key creation. */
static inline void cfg_stdcall(uint32_t top,uint32_t site,uint32_t slot,
                               const uint32_t *args,unsigned n) {
    cfg_args(top,args,n);
    cfg_event(site,0);
    uint32_t target=slot?cfg_word(slot):g_esi;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) cfg_dispatch(child,target);
    else g_eax=0;
    cfg_event(site,1);
}
#define CONFIG_IMPORT_CALL(top,site,slot,...) do { \
    const uint32_t config_values[]={__VA_ARGS__}; \
    cfg_stdcall((top),(site),(slot),config_values,sizeof config_values/sizeof *config_values); \
} while(0)
#endif
