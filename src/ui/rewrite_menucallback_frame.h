#ifndef FC_REWRITE_MENUCALLBACK_FRAME_H
#define FC_REWRITE_MENUCALLBACK_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_menucallback.h"
#include "native_menucallback.h"

#if defined(FC_DESKTOP_PLAYER)
extern int fc_custom_cycle(void);
#endif

static inline uint32_t mc_u16(uint32_t address) {
    uint32_t value=MEM16(address);
    return value;
}
static inline void mc_store_half(uint32_t address,uint32_t value) {
    MEM16(address)=(uint16_t)value;
}
static inline void mc_cmp_word(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,16),a<<16,b<<16,(uint16_t)a<(uint16_t)b);
}
static inline unsigned mc_nonzero(void) {
    return recomp_cond_cf(g_flag_k,g_flag_a,g_flag_b,CC_NE,g_flag_cf);
}
static inline void mc_compare_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void mc_test_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void mc_test_al(void) {
    mc_test_byte(g_eax,g_eax);
}
static inline uint32_t mc_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t mc_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline uint32_t mc_i16(uint32_t p) {
    return (uint32_t)(int16_t)mc_u16(p);
}
static inline uint32_t mc_i8(uint32_t p) {
    return (uint32_t)(int8_t)mc_byte(p);
}
static inline void mc_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void mc_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void mc_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void mc_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void mc_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void mc_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    mc_arguments(base,args,n);
    mc_boundary(site,0);
    mc_dispatch(child,0);
    mc_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
#define MC_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    mc_call(frame,site,child,arguments,count,count); \
} while(0)
#define MC_NOARGS(frame,site,child) mc_call(frame,site,child,NULL,0,0)

/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void mc_method(uint32_t site,uint32_t addr,int cached) {
    mc_boundary(site,0);
    uint32_t target=cached?addr:mc_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) mc_dispatch(child,target);
    else g_eax=0;
    mc_boundary(site,1);
}
#define MC_TRANSFER(frame,site,addr,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    mc_arguments(frame,arguments,sizeof arguments/sizeof *arguments); \
    mc_method(site,addr,cached); \
} while(0)
#define MC_SLOT(frame,site,addr,...) MC_TRANSFER(frame,site,addr,0,__VA_ARGS__)
#define MC_CACHED(frame,site,addr,...) MC_TRANSFER(frame,site,addr,1,__VA_ARGS__)
#endif
