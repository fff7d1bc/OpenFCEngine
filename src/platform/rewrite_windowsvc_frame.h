#ifndef FC_REWRITE_WINDOWSVC_FRAME_H
#define FC_REWRITE_WINDOWSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_windowsvc.h"
#include "native_windowsvc.h"
#include "rewrite_display.h"

/* Hardware code is available only in the isolated PC comparison. A
   preview object must have no references to retired driver methods. */
#define WV_HAS_STOCK 0
#ifndef WV_SELECT_DISPLAY
#define WV_SELECT_DISPLAY(pc) fc_select_software_display()
#endif

static inline void wv_compare_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void wv_test_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void wv_test_al(void) {
    wv_test_byte(g_eax,g_eax);
}
static inline uint32_t wv_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t wv_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void wv_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void wv_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void wv_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void wv_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void wv_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void wv_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    wv_arguments(base,args,n);
    wv_boundary(site,0);
    wv_dispatch(child,0);
    wv_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
#define WV_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    wv_call(frame,site,child,arguments,count,count); \
} while(0)
#define WV_NOARGS(frame,site,child) wv_call(frame,site,child,NULL,0,0)

static inline void wv_method(uint32_t site,uint32_t addr) {
    wv_boundary(site,0);
    uint32_t target=wv_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) wv_dispatch(child,target);
    else g_eax=0;
    wv_boundary(site,1);
}
#define WV_SLOT(frame,site,addr,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    wv_arguments(frame,arguments,sizeof arguments/sizeof *arguments); \
    wv_method(site,addr); \
} while(0)

/* The cleanup body jumps to the COM service with its own caller's
   return still exposed. No new guest frame or restore of g_cur_func. */
static inline void wv_com_tail(void) {
    wv_boundary(0x405a5a,0);
    uint32_t target=wv_word(0x514760);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t service=RECOMP_RESOLVE_SITE(target);
    if (service) {
        service();
    } else if (target!=RECOMP_RETADDR &&
               (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))) recomp_itail_miss(target);
    wv_boundary(0x405a5a,1);
}

/* Production uses the original message values. Trace and differential
   builds also observe the authenticated table slot, including fallbacks. */
static inline void wv_table(uint32_t address) {
    (void)address;
}
#endif
