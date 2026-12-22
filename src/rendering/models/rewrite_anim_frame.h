#ifndef FC_REWRITE_ANIM_FRAME_H
#define FC_REWRITE_ANIM_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "rewrite_anim.h"

static inline uint32_t anim_read(uint32_t p,unsigned width) {
    uint32_t v=fc_frame_load(p,width);
    return v;
}
static inline uint32_t get_word(uint32_t p) {return anim_read(p,4);}
static inline uint32_t get_byte(uint32_t p) {return anim_read(p,1);}
static inline uint32_t get_short(uint32_t p) {return anim_read(p,2);}
static inline uint32_t signed_short(uint32_t p) {return (get_short(p)^32768u)-32768u;}
static inline void anim_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void set_word(uint32_t p,uint32_t v) {anim_write(p,v,4);}
static inline void set_short(uint32_t p,uint32_t v) {anim_write(p,v,2);}
static inline void set_byte(uint32_t p,uint32_t v) {anim_write(p,v,1);}
static inline uint32_t byte_low(uint32_t old,uint32_t b) {return (old&~255u)|b;}
static inline uint32_t short_low(uint32_t old,uint32_t s) {return (old&~65535u)|s;}
#endif
