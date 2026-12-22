#ifndef FC_REWRITE_DISPLAYINIT_FRAME_H
#define FC_REWRITE_DISPLAYINIT_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_displayinit.h"
#include "native_displayinit.h"

static inline uint32_t di_low(uint32_t word,uint32_t byte) {
    return (word&~255u)|(byte&255u);
}
static inline void di_compare_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void di_test_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void di_test_al(void) {
    di_test_byte(g_eax,g_eax);
}
static inline uint32_t di_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t di_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void di_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void di_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void di_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void di_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void di_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void di_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    di_arguments(base,args,n);
    di_boundary(site,0);
    di_dispatch(child,0);
    di_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
#define DI_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    di_call(frame,site,child,arguments,count,count); \
} while(0)
#define DI_NOARGS(frame,site,child) di_call(frame,site,child,NULL,0,0)

/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void di_method(uint32_t site,uint32_t addr,int cached) {
    di_boundary(site,0);
    uint32_t target=cached?addr:di_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) di_dispatch(child,target);
    else g_eax=0;
    di_boundary(site,1);
}
#define DI_TRANSFER(frame,site,addr,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    di_arguments(frame,arguments,sizeof arguments/sizeof *arguments); \
    di_method(site,addr,cached); \
} while(0)
#define DI_SLOT(frame,site,addr,...) DI_TRANSFER(frame,site,addr,0,__VA_ARGS__)
#define DI_CACHED(frame,site,addr,...) DI_TRANSFER(frame,site,addr,1,__VA_ARGS__)
#endif
