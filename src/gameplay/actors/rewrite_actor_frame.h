/* Cdecl transport for native actors. Keep the controller and script
 * witnesses inside the same child boundary as the original observer. */
#ifndef FC_REWRITE_ACTOR_FRAME_H
#define FC_REWRITE_ACTOR_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_actors.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t actor_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    fc_actors_trace_operand(p,value,width,0);
#endif
    return value;
}
static inline uint32_t actor_word(uint32_t p) { return actor_read(p,4); }
static inline uint32_t actor_byte(uint32_t p) { return actor_read(p,1); }
static inline uint32_t actor_half(uint32_t p) { return actor_read(p,2); }
static inline uint32_t actor_i16(uint32_t p) { return fc_frame_signed16(actor_half(p)); }
static inline uint32_t actor_i8(uint32_t p) { return fc_frame_signed8(actor_byte(p)); }
static inline uint32_t actor_lo(uint32_t word,uint32_t v) { return fc_frame_low16(word,v); }
static inline uint32_t actor_al(uint32_t word,uint32_t v) { return fc_frame_low8(word,v); }

static inline void actor_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    fc_actors_trace_operand(p,v,width,1);
#endif
}
static inline void actor_store(uint32_t p,uint32_t v) { actor_write(p,v,4); }
static inline void actor_store16(uint32_t p,uint32_t v) { actor_write(p,v,2); }
static inline void actor_store8(uint32_t p,uint32_t v) { actor_write(p,v,1); }

/* The first two layer indices are negative floor-query sentinels. */
static inline void actor_layer(uint32_t layer) {
    if (!layer) player_test(g_eax=0xffffffffu);
    else if (layer==1) {
        player_sub(layer,1);
        g_eax=0xfffffffeu;
    } else {
        player_sub(layer,2);
        g_eax=layer-2;
    }
}

static inline void actor_save(uint32_t sp) { fc_frame_save(sp); }

static inline void actor_return(uint32_t sp) { fc_frame_return(sp); }

static inline void actor_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    fc_actors_trace_child(site,0);
#else
    (void)site;
#endif
    MEM32(slot)=RECOMP_RETADDR;
    g_esp=slot;
    child();
    g_cur_func=parent;
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
    fc_actors_trace_child(site,1);
#endif
    if (pop) {
        player_add(g_esp,4*pop);
        g_esp+=4*pop;
    }
}
#endif
