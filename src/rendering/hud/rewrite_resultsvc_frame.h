#ifndef FC_REWRITE_RESULTSVC_FRAME_H
#define FC_REWRITE_RESULTSVC_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_resultsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif
#if defined(FC_DESKTOP_PLAYER)
#include "rendering/opengl/wide.h"
#endif

static inline uint32_t resultsvc_read(uint32_t p,unsigned width) {
    uint32_t value=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return value;
}
static inline uint32_t rs_word(uint32_t p) { return resultsvc_read(p,4); }
static inline uint32_t rs_byte(uint32_t p) { return resultsvc_read(p,1); }
static inline uint32_t rs_half(uint32_t p) { return resultsvc_read(p,2); }
static inline uint32_t rs_i16(uint32_t p) { return (uint32_t)(int16_t)rs_half(p); }
static inline uint32_t rs_i8(uint32_t p) { return (uint32_t)(int8_t)rs_byte(p); }
static inline uint32_t rs_low(uint32_t reg,uint32_t v) { return (reg&0xffff0000u)|(v&65535); }
static inline uint32_t rs_al(uint32_t reg,uint32_t v) { return (reg&0xffffff00u)|(v&255); }
static inline void resultsvc_write(uint32_t p,uint32_t v,unsigned width) {
    if (width==4) MEM32(p)=v;
    else if (width==2) MEM16(p)=v=(uint16_t)v;
    else MEM8(p)=v=(uint8_t)v;
}
static inline void rs_store(uint32_t p,uint32_t v) { resultsvc_write(p,v,4); }
static inline void rs_store16(uint32_t p,uint32_t v) { resultsvc_write(p,v,2); }
static inline void rs_store8(uint32_t p,uint32_t v) { resultsvc_write(p,v,1); }

static inline void rs_compare8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void rs_compare16(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,16),a<<16,b<<16,(uint16_t)a<(uint16_t)b);
}
static inline void rs_test8(uint32_t a) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,a<<24,0);
}
static inline void rs_test16(uint32_t a) {
    player_flags(FK_NARROW(FK_TEST,16),a<<16,a<<16,0);
}

static inline void rs_save(uint32_t top) {
    MEM32(top-4)=g_ebx;
    MEM32(top-8)=g_ebp;
    MEM32(top-12)=g_esi;
    MEM32(top-16)=g_edi;
}
static inline void rs_restore(uint32_t top) {
    g_edi=MEM32(top-16);
    g_esi=MEM32(top-12);
    g_ebp=MEM32(top-8);
    g_ebx=MEM32(top-4);
}

static inline void resultsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    (void)site;
    MEM32(slot)=RECOMP_RETADDR;
    g_esp=slot;
    child();
    g_cur_func=parent;
    if (pop) {
        player_add(g_esp,4*pop);
        g_esp+=4*pop;
    }
}

/* The callee may overwrite its argument words. Keep them on the guest
   stack until the next real push reuses the space. */
#define RESULTSVC_INVOKE(frame,site,child,...) do { \
    const uint32_t fc_fields[]={__VA_ARGS__}; \
    unsigned fc_count=sizeof fc_fields/sizeof *fc_fields; \
    uint32_t fc_top=(frame); \
    for (unsigned fc_i=fc_count;fc_i;--fc_i) \
        MEM32(fc_top-4*(fc_count+1-fc_i))=fc_fields[fc_i-1]; \
    resultsvc_call((site),(child),fc_top-4*(fc_count+1),fc_count); \
} while(0)

static inline void rs_side(int side) {
#if defined(FC_DESKTOP_PLAYER)
    fc_wide_hud_next(side);
#else
    (void)side;
#endif
}
static inline int rs_second_view(void) {
#if defined(FC_DESKTOP_PLAYER)
    return MEM8(0x511f54) && MEM32(0x499b24)==1;
#else
    return 0;
#endif
}
#endif
