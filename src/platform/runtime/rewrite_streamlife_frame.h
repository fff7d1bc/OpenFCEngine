#ifndef FC_REWRITE_STREAMLIFE_FRAME_H
#define FC_REWRITE_STREAMLIFE_FRAME_H
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_streamlife.h"
#include "native_streamlife.h"

static inline uint32_t sl_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
/* A byte array of inherited file flags precedes the dword handles.
   Neither the block nor the handle cursor has an alignment guarantee.
   Keep the single 32-bit operand on x86, including in the observer. */
typedef struct __attribute__((packed,may_alias)) { uint32_t value; } SlPacked;
#ifndef SL_PACKED_AT
#define SL_PACKED_AT(p) ADDR(p)
#endif
static inline uint32_t sl_inherited_word(uint32_t p) {
    const volatile SlPacked *slot=(const volatile SlPacked *)SL_PACKED_AT(p);
    uint32_t value=slot->value;
    return value;
}
static inline void sl_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline uint32_t sl_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void sl_put_byte(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void sl_byte_flags(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}
static inline uint32_t sl_low(uint32_t hi,uint32_t byte) {
    return (hi & ~255u)|(byte&255u);
}
static inline void sl_boundary(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}
static inline void sl_dispatch(void (*child)(void),uint32_t target) {
    uint32_t owner=g_cur_func;
    g_esp-=4;
    MEM32(g_esp)=RECOMP_RETADDR;
    (void)target;
    child();
    g_cur_func=owner;
}
static inline void sl_arguments(uint32_t frame,const uint32_t *args,unsigned n) {
    g_esp=frame-4*n;
    for (unsigned i=n;i;i--) MEM32(g_esp+4*(i-1))=args[i-1];
}
static inline void sl_drop(unsigned n) {
    if (n) {
        player_add(g_esp,4*n);
        g_esp+=4*n;
    }
}
static inline void sl_child(uint32_t frame,uint32_t site,void (*child)(void),
                              const uint32_t *args,unsigned n) {
    sl_arguments(frame,args,n);
    sl_boundary(site,0);
    sl_dispatch(child,0);
    sl_boundary(site,1);
    sl_drop(n);
}
#define SL_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    sl_child(frame,site,child,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
static inline void sl_direct(uint32_t frame,uint32_t site,void (*child)(void)) {
    sl_child(frame,site,child,NULL,0);
}

/* Only the direct memory form loads a slot at the transfer. The two
   register forms use their live EBX or EDI. Imports own argument cleanup. */
static inline void sl_indirect(uint32_t frame,uint32_t site,uint32_t slot,uint32_t cached,
                                 const uint32_t *args,unsigned n) {
    sl_arguments(frame,args,n);
    sl_boundary(site,0);
    uint32_t target=slot?sl_word(slot):cached;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) sl_dispatch(child,target);
    else g_eax=0;
    sl_boundary(site,1);
}
#define SL_SERVICE(frame,site,slot,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    sl_indirect(frame,site,slot,cached,arguments,sizeof arguments/sizeof *arguments); \
} while(0)

static inline void sl_query(uint32_t frame,uint32_t site,uint32_t slot) {
    sl_indirect(frame,site,slot,0,NULL,0);
}
#endif
