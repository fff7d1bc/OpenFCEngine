#ifndef FC_REWRITE_VIEWLOOP_FRAME_H
#define FC_REWRITE_VIEWLOOP_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_viewloop.h"
#include "native_viewloop.h"

#if defined(FC_DESKTOP_PLAYER)
extern unsigned fc_replay_map_clock(unsigned live);
#endif

static inline uint32_t vl_u16(uint32_t address) {
    uint32_t value=MEM16(address);
    return value;
}
static inline void vl_store_half(uint32_t address,uint32_t value) {
    MEM16(address)=(uint16_t)value;
}
static inline void vl_test_word(uint32_t a) { fc_frame_test16(a,a); }
static inline void vl_test_al(void) {
    fc_frame_test8(g_eax,g_eax);
}
static inline uint32_t vl_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t vl_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline uint32_t vl_i16(uint32_t p) { return fc_frame_signed16(vl_u16(p)); }
static inline uint32_t vl_i8(uint32_t p) { return fc_frame_signed8(vl_byte(p)); }
static inline void vl_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void vl_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void vl_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void vl_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    fc_frame_arguments(base,args,n);
    vl_boundary(site,0);
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    child();
    g_cur_func=parent;
    vl_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
#define VL_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    vl_call(frame,site,child,arguments,count,count); \
} while(0)
#define VL_NOARGS(frame,site,child) vl_call(frame,site,child,NULL,0,0)

static inline void vl_save(uint32_t p) {
    fc_frame_save(p+16);
    g_esp=p;
}
static inline void vl_restore(uint32_t p) {
    fc_frame_restore(p+16);
    g_esp=p+16;
}
#ifndef FC_VIEWLOOP_CLOCK_SOURCE
#define VL_VOICE(site,value) ((void)0)
#define VL_SOUND(site,value) ((void)0)
#define FC_VIEWLOOP_CLOCK_SOURCE(site,value) do { VL_VOICE(site,value); VL_SOUND(site,value); } while (0)
#endif
#endif
