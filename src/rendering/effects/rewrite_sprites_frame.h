/* Preserve nested calls and the order of guest reads and writes for sprite services. */
#ifndef FC_REWRITE_SPRITES_FRAME_H
#define FC_REWRITE_SPRITES_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_sprites.h"

static inline uint32_t sprites_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t sprites_word(uint32_t p) { return sprites_read(p,4); }
static inline uint32_t sprites_byte(uint32_t p) { return sprites_read(p,1); }
static inline uint32_t sprites_half(uint32_t p) { return sprites_read(p,2); }
static inline uint32_t sprites_i16(uint32_t p) { return fc_frame_signed16(sprites_half(p)); }
static inline uint32_t sprites_i8(uint32_t p) { return fc_frame_signed8(sprites_byte(p)); }

static inline void sprites_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void sprites_store(uint32_t p,uint32_t v) { sprites_write(p,v,4); }
static inline void sprites_store16(uint32_t p,uint32_t v) { sprites_write(p,v,2); }
static inline void sprites_store8(uint32_t p,uint32_t v) { sprites_write(p,v,1); }

/* Unaligned re-reads in the projection scratch overlap adjacent fields. */
static inline uint32_t sprites_stack_word(uint32_t p) {
    uint32_t v=MEM8(p);
    v|=(uint32_t)MEM8(p+1)<<8;
    v|=(uint32_t)MEM8(p+2)<<16;
    return v|((uint32_t)MEM8(p+3)<<24);
}

static inline void sprites_copy(uint32_t dst,uint32_t src,uint32_t count,unsigned width) {
    for (uint32_t j=0;j<count;++j) {
        uint32_t v=sprites_read(src+j*width,width);
        sprites_write(dst+j*width,v,width);
    }
}

static inline void sprites_fill(uint32_t dst,uint32_t value,uint32_t count) {
    for (uint32_t j=0;j<count;++j) sprites_store(dst+4*j,value);
}

static inline void sprites_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use sprites_call directly for arguments mixed with field reads. */
#define SPRITES_INVOKE(...) FC_FRAME_INVOKE(sprites_call,__VA_ARGS__)
#endif
