/* Keep actor VM entry and return on the original child boundary. */
#ifndef FC_REWRITE_COMBAT_FRAME_H
#define FC_REWRITE_COMBAT_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_combat.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t combat_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t combat_word(uint32_t p) { return combat_read(p,4); }
static inline uint32_t combat_byte(uint32_t p) { return combat_read(p,1); }
static inline uint32_t combat_half(uint32_t p) { return combat_read(p,2); }
static inline uint32_t combat_i16(uint32_t p) { return fc_frame_signed16(combat_half(p)); }
static inline uint32_t combat_i8(uint32_t p) { return fc_frame_signed8(combat_byte(p)); }

static inline void combat_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void combat_store(uint32_t p,uint32_t v) { combat_write(p,v,4); }
static inline void combat_store16(uint32_t p,uint32_t v) { combat_write(p,v,2); }
static inline void combat_store8(uint32_t p,uint32_t v) { combat_write(p,v,1); }

static inline void combat_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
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
   Use combat_call directly for arguments mixed with field reads. */
#define COMBAT_INVOKE(...) FC_FRAME_INVOKE(combat_call,__VA_ARGS__)
#endif
