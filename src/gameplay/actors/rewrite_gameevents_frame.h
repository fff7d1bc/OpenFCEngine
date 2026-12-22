#ifndef FC_REWRITE_GAMEEVENTS_FRAME_H
#define FC_REWRITE_GAMEEVENTS_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_gameevents.h"
#include "native_gameevents.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t ev_read(uint32_t p,unsigned width) {
    uint32_t v=fc_frame_load(p,width);
    return v;
}
static inline uint32_t ev_word(uint32_t p) { return ev_read(p,4); }
static inline uint32_t ev_half(uint32_t p) { return ev_read(p,2); }
static inline uint32_t ev_byte(uint32_t p) { return ev_read(p,1); }
static inline uint32_t ev_i16(uint32_t p) { return fc_frame_signed16(ev_half(p)); }
static inline uint32_t ev_i8(uint32_t p) { return fc_frame_signed8(ev_byte(p)); }
static inline void ev_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void ev_put(uint32_t p,uint32_t v) { ev_write(p,v,4); }
static inline void ev_put16(uint32_t p,uint32_t v) { ev_write(p,v,2); }
static inline void ev_put8(uint32_t p,uint32_t v) { ev_write(p,v,1); }

/* Read the callback address *after* observing its frame. The real actor
 * table can replace the method between hits. No call is folded across it. */
static inline void ev_invoke(uint32_t frame,uint32_t site,recomp_func_t child,unsigned count,
                             const uint32_t *args) {
    uint32_t parent=g_cur_func;
    g_esp=frame-4*count;
    for (unsigned i=count;i>0;--i) MEM32(g_esp+4*(i-1))=args[i-1];
    (void)site;
    if (!child) {
        uint32_t target=ev_word(g_edi+4);
        RECOMP_ICALL_TRACE(target);
        child=RECOMP_RESOLVE_SITE(target);
    }
    if (child) {
        g_esp-=4;
        MEM32(g_esp)=RECOMP_RETADDR;
        child();
        g_cur_func=parent;
    } else g_eax=0;
    if (count) {
        player_add(g_esp,4*count);
        g_esp+=4*count;
    }
}
#define EV_CALL(frame,site,child,...) do { \
    const uint32_t ev_args[]={__VA_ARGS__}; \
    ev_invoke((frame),(site),(child),sizeof ev_args/sizeof *ev_args,ev_args); \
} while(0)
static inline uint32_t ev_shift4(uint32_t v) {
    player_shift(v<<4,(v>>28)&1);
    return v<<4;
}
static inline void ev_copy_words(uint32_t dst,uint32_t src,unsigned count) {
    for (unsigned i=0;i<count;++i) ev_put(dst+4*i,ev_word(src+4*i));
}
static inline uint32_t ev_save4(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    return sp-16;
}
static inline void ev_done4(uint32_t f) {
    fc_frame_return(f+16);
}
#endif
