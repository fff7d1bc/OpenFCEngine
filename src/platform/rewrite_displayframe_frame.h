#ifndef FC_REWRITE_DISPLAYFRAME_FRAME_H
#define FC_REWRITE_DISPLAYFRAME_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_displayframe.h"
#include "native_displayframe.h"
#include "rewrite_display.h"

#ifndef FC_DISPLAYFRAME_SELECT
#define FC_DISPLAYFRAME_SELECT() fc_select_software_display()
#endif

/* Unaligned pixel rows are legitimate, including an odd left edge.
   Packed guest transfers preserve the original width and order even on
   hosts with stricter alignment. */
#ifndef DF_PACKED_AT
#define DF_PACKED_AT(p,n) ((void *)ADDR(p))
#endif
typedef struct __attribute__((packed,may_alias)) { uint16_t v; } DfPixel;
typedef struct __attribute__((packed,may_alias)) { uint32_t v; } DfPair;
typedef struct __attribute__((packed,may_alias)) { uint64_t v; } DfQuad;
#define DF_PIXEL(p) (((volatile DfPixel*)DF_PACKED_AT(p,2))->v)
#define DF_PAIR(p) (((volatile DfPair*)DF_PACKED_AT(p,4))->v)
#define DF_QUAD(p) (((volatile DfQuad*)DF_PACKED_AT(p,8))->v)
static inline uint32_t df_color(uint32_t p) {
    uint32_t value=DF_PIXEL(p);
    return value;
}
static inline void df_texel(uint32_t p,uint32_t value) {
    DF_PIXEL(p)=(uint16_t)value;
}
#ifndef DF_MIRROR32
#define DF_MIRROR32(p) MEM32(p)
#endif
static inline void df_copy_hook(uint32_t frame,int done) {
    (void)frame;
    (void)done;
}

static inline uint32_t df_low(uint32_t word,uint32_t byte) {
    return (word&~255u)|(byte&255u);
}
static inline void df_compare_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_CMP,24),a<<24,b<<24,(uint8_t)a<(uint8_t)b);
}
static inline void df_test_byte(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline void df_test_al(void) {
    df_test_byte(g_eax,g_eax);
}
static inline uint32_t df_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t df_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void df_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void df_store_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void df_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void df_arguments(uint32_t base,const uint32_t *args,unsigned n) {
    g_esp=base-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void df_dispatch(void (*child)(void),uint32_t target) {
    uint32_t parent=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=parent;
}
static inline void df_call(uint32_t base,uint32_t site,void (*child)(void),
                           const uint32_t *args,unsigned n,unsigned drop) {
    df_arguments(base,args,n);
    df_boundary(site,0);
    df_dispatch(child,0);
    df_boundary(site,1);
    if (drop) {
        player_add(g_esp,4*drop);
        g_esp+=4*drop;
    }
}
#define DF_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    const unsigned count=sizeof arguments/sizeof *arguments; \
    df_call(frame,site,child,arguments,count,count); \
} while(0)
#define DF_NOARGS(frame,site,child) df_call(frame,site,child,NULL,0,0)

/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void df_method(uint32_t site,uint32_t addr,int cached) {
    df_boundary(site,0);
    uint32_t target=cached?addr:df_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) df_dispatch(child,target);
    else g_eax=0;
    df_boundary(site,1);
}
#define DF_TRANSFER(frame,site,addr,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    df_arguments(frame,arguments,sizeof arguments/sizeof *arguments); \
    df_method(site,addr,cached); \
} while(0)
#define DF_SLOT(frame,site,addr,...) DF_TRANSFER(frame,site,addr,0,__VA_ARGS__)
#define DF_CACHED(frame,site,addr,...) DF_TRANSFER(frame,site,addr,1,__VA_ARGS__)
#endif
