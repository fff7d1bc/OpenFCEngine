#ifndef FC_REWRITE_TRANSFER_H
#define FC_REWRITE_TRANSFER_H
#include "gameplay/player/rewrite_player_frame.h"

/* Ordinary PC field accesses. Each caller reports the single captured
   value to its own observer after the access. A field can alias the
   stack. Explicit saved registers below bypass the field observers. */
static inline uint32_t fc_frame_load(uint32_t address,unsigned width) {
    if (width==4) return MEM32(address);
    if (width==2) return MEM16(address);
    return MEM8(address);
}
static inline uint32_t fc_frame_store(uint32_t address,uint32_t value,unsigned width) {
    if (width==4) MEM32(address)=value;
    else if (width==2) MEM16(address)=value=(uint16_t)value;
    else MEM8(address)=value=(uint8_t)value;
    return value;
}

/* Partial register writes preserve the other bits of the same word. */
static inline uint32_t fc_frame_low8(uint32_t word,uint32_t value) {
    return (word&0xffffff00u)|(value&0xffu);
}
static inline uint32_t fc_frame_low16(uint32_t word,uint32_t value) {
    return (word&0xffff0000u)|(value&0xffffu);
}
static inline uint32_t fc_frame_signed8(uint32_t value) {
    return ((value&0xffu)^0x80u)-0x80u;
}
static inline uint32_t fc_frame_signed16(uint32_t value) {
    return ((value&0xffffu)^0x8000u)-0x8000u;
}

/* The deferred flags retain both operands left-aligned. Compare the
   low lanes before the shift so the borrow ignores unrelated high bits. */
static inline void fc_frame_cmp8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void fc_frame_cmp16(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,16),a<<16,b<<16,(uint16_t)a<(uint16_t)b);
}
static inline void fc_frame_test8(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void fc_frame_test16(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,16),a<<16,b<<16,0);
}

/* A single-value TEST must evaluate its input only once. */
static inline void fc_frame_test_value8(uint32_t value) {
    fc_frame_test8(value,value);
}
static inline void fc_frame_test_value16(uint32_t value) {
    fc_frame_test16(value,value);
}
static inline void fc_frame_test32(uint32_t a,uint32_t b) {
    player_flags(FK_TEST,a,b,0);
}

/* Short prologues and their returns have different layouts. The
   three-register form leaves EBP live. A single ESI return takes its
   argument from the top of the original frame. */
static inline void fc_frame_save_ebx_esi_edi(uint32_t sp) {
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
}
static inline void fc_frame_return_esi(uint32_t sp) {
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static inline void fc_frame_push(uint32_t value) {
    g_esp-=4;
    MEM32(g_esp)=value;
}
static inline uint32_t fc_frame_pop(void) {
    uint32_t value=MEM32(g_esp);
    g_esp+=4;
    return value;
}

/* These arguments already exist in an array. Keep the high-to-low
   store order even if the source overlaps guest storage. */
static inline void fc_frame_arguments(uint32_t frame,const uint32_t *args,unsigned words) {
    g_esp=frame-4*words;
    for (unsigned i=words;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}

/* A byte adjustment always publishes the arithmetic flags. A caller
   with zero argument words skips the adjustment and preserves flags. */
static inline void fc_frame_drop_bytes(uint32_t bytes) {
    player_add(g_esp,bytes);
    g_esp+=bytes;
}
static inline void fc_frame_drop_words(unsigned words) {
    if (words) fc_frame_drop_bytes(4*words);
}

/* This frame uses EBX, EBP, ESI, EDI in push order. Keep the saved
   words live in guest memory across callbacks. Some callers restore
   registers before advancing the stack or executing a separate return. */
static inline void fc_frame_save(uint32_t sp) {
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
}
static inline void fc_frame_restore(uint32_t sp) {
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
}
static inline void fc_frame_return(uint32_t sp) {
    fc_frame_restore(sp);
    g_esp=sp+4;
}
/* Snapshot every argument before the first guest write. Calls can
   read their own stack slots. Push from the last field down and leave
   the return slot to the family-specific observer and child call. */
#define FC_FRAME_INVOKE(invoke,frame,site,child,...) do { \
    const uint32_t fc_fields[]={__VA_ARGS__}; \
    unsigned fc_count=sizeof fc_fields/sizeof *fc_fields; \
    uint32_t fc_top=(frame); \
    for (unsigned fc_i=fc_count;fc_i;--fc_i) \
        MEM32(fc_top-4*(fc_count+1-fc_i))=fc_fields[fc_i-1]; \
    invoke((site),(child),fc_top-4*(fc_count+1),fc_count); \
} while(0)
#endif
