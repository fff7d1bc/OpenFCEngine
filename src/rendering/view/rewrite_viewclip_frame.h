#ifndef FC_REWRITE_VIEWCLIP_FRAME_H
#define FC_REWRITE_VIEWCLIP_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_viewclip.h"
#include "native_viewclip.h"
#include <string.h>

static inline uint32_t vc_i16(uint32_t value) { return fc_frame_signed16(value); }
static inline void vc_test16(uint32_t value) { fc_frame_test16(value,value); }

static inline uint32_t vc_observe(uint32_t p,uint32_t value,unsigned n,unsigned store) {
    (void)p;
    (void)n;
    (void)store;
    return value;
}
static inline uint32_t vc_word(uint32_t p) {
    return vc_observe(p,MEM32(p),4,0);
}
static inline uint32_t vc_half(uint32_t p) {
    return vc_observe(p,MEM16(p),2,0);
}
static inline uint8_t vc_byte(uint32_t p) {
    return (uint8_t)vc_observe(p,MEM8(p),1,0);
}
static inline void vc_set_word(uint32_t p,uint32_t value) {
    MEM32(p)=value;
    (void)vc_observe(p,value,4,1);
}
static inline void vc_set_half(uint32_t p,uint32_t value) {
    MEM16(p)=(uint16_t)value;
    (void)vc_observe(p,(uint16_t)value,2,1);
}
static inline float vc_float(uint32_t word) {
    float x;
    memcpy(&x,&word,sizeof x);
    return x;
}
static inline uint32_t vc_bits(float value) {
    uint32_t bits;
    memcpy(&bits,&value,sizeof bits);
    return bits;
}

#ifdef RECOMP_X87_RING
static inline void vc_fp_space(void) {}
static inline void vc_push(double value) { fp_push_ring(value,0); }
static inline void vc_drop(void) { (void)fp_pop_ring(); }
#else
/* Four temporaries are simultaneously live at the slope computation.
   The array ABI clears its vacated tail on each pop. */
static inline void vc_fp_space(void) {
    for (unsigned i=4;i<8;i++) {
        g_st[i]=0.;
        g_st_i64[i]=0;
    }
}
static inline void vc_push(double value) { fp_push_impl(g_st,&g_fp_top,value); }
static inline void vc_drop(void) { (void)fp_pop_impl(g_st,&g_fp_top); }
#endif

static inline void vc_cast(uint32_t site) {
    uint32_t parent=g_cur_func;
    (void)site;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    FC_ENTRY(fc_guest_trunctoi64)();
    g_cur_func=parent;
}
#ifndef FC_VIEWCLIP_CUT
#define FC_VIEWCLIP_CUT(pc) ((void)0)
#endif
#endif
