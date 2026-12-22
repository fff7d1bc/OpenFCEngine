#ifndef FC_REWRITE_AREASVC_FRAME_H
#define FC_REWRITE_AREASVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_areasvc.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "native_health.h"
#include "math/native_vector.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t areasvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t areasvc_word(uint32_t p) { return areasvc_read(p,4); }
static inline uint32_t areasvc_byte(uint32_t p) { return areasvc_read(p,1); }
static inline uint32_t areasvc_half(uint32_t p) { return areasvc_read(p,2); }
static inline uint32_t areasvc_i16(uint32_t p) { return fc_frame_signed16(areasvc_half(p)); }
static inline uint32_t areasvc_i8(uint32_t p) { return fc_frame_signed8(areasvc_byte(p)); }

static inline void areasvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void areasvc_store(uint32_t p,uint32_t v) { areasvc_write(p,v,4); }
static inline void areasvc_store16(uint32_t p,uint32_t v) { areasvc_write(p,v,2); }
static inline void areasvc_store8(uint32_t p,uint32_t v) { areasvc_write(p,v,1); }

/* Keep both observable reads. Each coordinate product uses its own
   signed 64-bit intermediate and truncates to 16.16 before addition. */
static inline uint32_t areasvc_square(uint32_t address) {
    uint32_t component=areasvc_word(address);
    return fc_fixed_product(component,areasvc_word(address));
}
static inline int areasvc_contact(uint32_t distance_squared,uint32_t radius_squared) {
    player_sub(distance_squared,radius_squared);
    return fc_area_contact(distance_squared,radius_squared);
}

static inline void areasvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Every area callback consumes its target through the current actor or
   request. */
static inline void areasvc_callback(uint32_t site,uint32_t address,uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    (void)site;
    uint32_t target=areasvc_word(address);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) {
        MEM32(slot)=RECOMP_RETADDR;
        g_esp=slot;
        child();
        g_cur_func=parent;
    } else g_eax=0;
    if (pop) {
        player_add(g_esp,4*pop);
        g_esp+=4*pop;
    }
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use areasvc_call directly for arguments mixed with field reads. */
#define AREASVC_INVOKE(...) FC_FRAME_INVOKE(areasvc_call,__VA_ARGS__)
#endif
