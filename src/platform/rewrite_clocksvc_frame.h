#ifndef FC_REWRITE_CLOCKSVC_FRAME_H
#define FC_REWRITE_CLOCKSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_clocksvc.h"
#include "native_clocksvc.h"
#include <string.h>

static inline uint32_t clk_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline void clk_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}

/* Actual queries transfer one double. The observer publishes low and
   high words in that order using the captured bytes, never by rereading. */
static inline void clk_observe_double(uint32_t p,double value,unsigned write) {
    (void)p; (void)value; (void)write;
}
#ifndef FC_CLOCKSVC_DOUBLE
#define FC_CLOCKSVC_DOUBLE(p) ((void *)ADDR(p))
#endif
static inline double clk_read(uint32_t p) {
    double value;
    memcpy(&value,FC_CLOCKSVC_DOUBLE(p),sizeof value);
    clk_observe_double(p,value,0);
    return value;
}
static inline void clk_write(uint32_t p,double value) {
    memcpy(FC_CLOCKSVC_DOUBLE(p),&value,sizeof value);
    clk_observe_double(p,value,1);
}

static inline void clk_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void clk_invoke(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void clk_call(uint32_t site,void (*child)(void)) {
    clk_boundary(site,0);
    clk_invoke(child,0);
    clk_boundary(site,1);
}
static inline void clk_query(uint32_t site,uint32_t slot) {
    clk_boundary(site,0);
    uint32_t target=clk_word(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) clk_invoke(child,target);
    else g_eax=0;
    clk_boundary(site,1);
}

/* Guest calls share their live x87 stack. The scalar implementation
   clears its vacated tail on each pop. The ring simply moves its head. */
#ifdef RECOMP_X87_RING
static inline void clk_scratch(unsigned n) { (void)n; }
static inline void clk_push(double value) { fp_push_ring(value,0); }
static inline double clk_pop(void) { return fp_pop_ring(); }
#define CLK_TOP() g_stp[0]
#else
static inline void clk_scratch(unsigned n) {
    for (unsigned i=8-n;i<8;i++) {
        g_st[i]=0.;
        g_st_i64[i]=0;
    }
}
static inline void clk_push(double value) { fp_push_impl(g_st,&g_fp_top,value); }
static inline double clk_pop(void) { return fp_pop_impl(g_st,&g_fp_top); }
#define CLK_TOP() g_st[0]
#endif
#endif
