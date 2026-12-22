#ifndef FC_REWRITE_MENUOPS_FRAME_H
#define FC_REWRITE_MENUOPS_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_menuops.h"
#include "native_menuops.h"
#include "platform/rewrite_desktop.h"

#if defined(FC_DESKTOP_PLAYER) || defined(FC_MENUOPS_PREVIEW)
extern int fc_mission_start_ok(int);
extern int fc_custom_blocks_button(unsigned);
#endif
#ifndef FC_MENUOPS_CLOCK_SOURCE
#define MO_VOICE(site,value) ((void)0)
#define MO_SOUND(site,value) ((void)0)
#define FC_MENUOPS_CLOCK_SOURCE(pc,value) do { MO_VOICE(pc,value); MO_SOUND(pc,value); } while (0)
#endif

static inline uint32_t mo_u16(uint32_t address) {
    uint32_t value=MEM16(address);
    return value;
}
static inline void mo_compare_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void mo_test_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void mo_test_al(void) {
    mo_test_byte(g_eax,g_eax);
}
static inline uint32_t mo_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t mo_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline uint32_t mo_i8(uint32_t p) {
    return (uint32_t)(int8_t)mo_byte(p);
}
static inline void mo_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void mo_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void mo_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void mo_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void mo_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void mo_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    mo_arguments(base,args,n);
    mo_boundary(site,0);
    mo_dispatch(child,0);
    mo_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
/* The local poll is already a native boundary without a generated
   entry adapter. It checks the negative role before touching any transport. */
static inline void mo_poll(void) {
    fc_local_poll();
}

static inline void mo_drop(unsigned words) {
    player_add(g_esp,4*words);
    g_esp+=4*words;
}
#define MO_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    mo_call(frame,site,child,arguments,count,count); \
} while(0)
/* Some callbacks leave the argument block in place until the next
   field read or an independently reachable continuation. */
#define MO_PENDING(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    mo_call(frame,site,child,arguments,sizeof arguments/sizeof *arguments,0); \
} while(0)
#define MO_NOARGS(frame,site,child) mo_call(frame,site,child,NULL,0,0)

/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void mo_method(uint32_t site,uint32_t addr,int cached) {
    mo_boundary(site,0);
    uint32_t target=cached?addr:mo_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) mo_dispatch(child,target);
    else g_eax=0;
    mo_boundary(site,1);
}
#define MO_TRANSFER(frame,site,addr,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    mo_arguments(frame,arguments,sizeof arguments/sizeof *arguments); \
    mo_method(site,addr,cached); \
} while(0)
#define MO_SLOT(frame,site,addr,...) MO_TRANSFER(frame,site,addr,0,__VA_ARGS__)
#define MO_CACHED(frame,site,addr,...) MO_TRANSFER(frame,site,addr,1,__VA_ARGS__)
#endif
