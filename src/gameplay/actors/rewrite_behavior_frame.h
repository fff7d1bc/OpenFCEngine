/* Keep script 43b19d inside its tracked child even on nested actor updates. */
#ifndef FC_REWRITE_BEHAVIOR_FRAME_H
#define FC_REWRITE_BEHAVIOR_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_behavior.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t behavior_read(uint32_t p,unsigned width) {
    uint32_t value=width==4?MEM32(p):width==2?MEM16(p):MEM8(p);
    return value;
}
static inline uint32_t behavior_word(uint32_t p) { return behavior_read(p,4); }
static inline uint32_t behavior_byte(uint32_t p) { return behavior_read(p,1); }
static inline uint32_t behavior_half(uint32_t p) { return behavior_read(p,2); }
static inline uint32_t behavior_i16(uint32_t p) { return (uint32_t)(int16_t)behavior_half(p); }
static inline uint32_t behavior_i8(uint32_t p) { return (uint32_t)(int8_t)behavior_byte(p); }
static inline uint32_t behavior_lo(uint32_t word,uint32_t v) { return (word&0xffff0000u)|(v&65535); }
static inline uint32_t behavior_al(uint32_t word,uint32_t v) { return (word&0xffffff00u)|(v&255); }

static inline void behavior_write(uint32_t p,uint32_t v,unsigned width) {
    if (width==4) MEM32(p)=v;
    else if (width==2) MEM16(p)=v=(uint16_t)v;
    else MEM8(p)=v=(uint8_t)v;
}
static inline void behavior_store(uint32_t p,uint32_t v) { behavior_write(p,v,4); }
static inline void behavior_store16(uint32_t p,uint32_t v) { behavior_write(p,v,2); }
static inline void behavior_store8(uint32_t p,uint32_t v) { behavior_write(p,v,1); }

/* A packed actor word straddles the age and queued response fields.
   Report the complete value as one read even though only AL survives. */
static inline uint32_t behavior_packed_motion(uint32_t p) {
#ifdef FC_PACKED_MOTION_READ
    uint32_t v=FC_PACKED_MOTION_READ(p);
#else
    uint32_t v=MEM8(p);
    for (unsigned i=1;i<4;++i) v|=(uint32_t)MEM8(p+i)<<(8*i);
#endif
    return v;
}

static inline void behavior_copy(uint32_t dst,uint32_t src,unsigned count) {
    for (unsigned i=0;i<count;++i) behavior_store(dst+4*i,behavior_word(src+4*i));
}

static inline void behavior_save(uint32_t sp) {
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
}

static inline void behavior_return(uint32_t sp) {
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static inline void behavior_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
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

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use behavior_call directly for arguments mixed with field reads. */
#define BEHAVIOR_INVOKE(frame,site,child,...) do { \
    const uint32_t fc_fields[]={__VA_ARGS__}; \
    unsigned fc_count=sizeof fc_fields/sizeof *fc_fields; \
    uint32_t fc_top=(frame); \
    for (unsigned fc_i=fc_count;fc_i;--fc_i) \
        MEM32(fc_top-4*(fc_count+1-fc_i))=fc_fields[fc_i-1]; \
    behavior_call((site),(child),fc_top-4*(fc_count+1),fc_count); \
} while(0)
#endif
