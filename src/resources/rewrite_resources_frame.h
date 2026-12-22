/* Keep the selected world bank visible at the original call boundary. */
#ifndef FC_REWRITE_RESOURCES_FRAME_H
#define FC_REWRITE_RESOURCES_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_resources.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t resources_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t resources_word(uint32_t p) { return resources_read(p,4); }
static inline uint32_t resources_byte(uint32_t p) { return resources_read(p,1); }
static inline uint32_t resources_half(uint32_t p) { return resources_read(p,2); }
static inline uint32_t resources_i16(uint32_t p) { return fc_frame_signed16(resources_half(p)); }
static inline uint32_t resources_i8(uint32_t p) { return fc_frame_signed8(resources_byte(p)); }

static inline void resources_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void resources_store(uint32_t p,uint32_t v) { resources_write(p,v,4); }
static inline void resources_store16(uint32_t p,uint32_t v) { resources_write(p,v,2); }
static inline void resources_store8(uint32_t p,uint32_t v) { resources_write(p,v,1); }

static inline void resources_copy(uint32_t dst,uint32_t src,unsigned count) {
    for (unsigned i=0;i<count;++i) resources_store(dst+4*i,resources_word(src+4*i));
}

static inline void resources_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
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
   Use resources_call directly for arguments mixed with field reads. */
#define RESOURCES_INVOKE(...) FC_FRAME_INVOKE(resources_call,__VA_ARGS__)
#endif
