/* Stack, register and memory boundary for the effect and map routines. */
#ifndef FC_REWRITE_MESH_FRAME_H
#define FC_REWRITE_MESH_FRAME_H
#include "rewrite_transfer.h"
#include "rewrite_child_call.h"
#include "rewrite_mesh.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t mesh_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t mesh_word(uint32_t p) { return mesh_read(p,4); }
static inline uint32_t mesh_byte(uint32_t p) { return mesh_read(p,1); }
static inline uint32_t mesh_half(uint32_t p) { return mesh_read(p,2); }
static inline uint32_t mesh_i16(uint32_t p) { return fc_frame_signed16(mesh_half(p)); }
static inline uint32_t mesh_i8(uint32_t p) { return fc_frame_signed8(mesh_byte(p)); }

static inline void mesh_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void mesh_store(uint32_t p,uint32_t v) { mesh_write(p,v,4); }
static inline void mesh_store16(uint32_t p,uint32_t v) { mesh_write(p,v,2); }
static inline void mesh_store8(uint32_t p,uint32_t v) { mesh_write(p,v,1); }

/* Some packed colors straddle two stack words. Read bytes so the
 * compiler never has to assume that a 32-bit pointer is aligned. */
static inline uint32_t mesh_color(uint32_t p) {
    return (uint32_t)MEM8(p)|((uint32_t)MEM8(p+1)<<8)|
           ((uint32_t)MEM8(p+2)<<16)|((uint32_t)MEM8(p+3)<<24);
}

static inline void mesh_copy(uint32_t dst,uint32_t src,unsigned count) {
    for (unsigned i=0;i<count;++i) mesh_store(dst+4*i,mesh_word(src+4*i));
}

static inline void mesh_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}
#endif
