/* Preserve nested calls and the order of guest reads and writes for sound services. */
#ifndef FC_REWRITE_SOUNDSVC_FRAME_H
#define FC_REWRITE_SOUNDSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_soundsvc.h"

static inline uint32_t soundsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t soundsvc_word(uint32_t p) { return soundsvc_read(p,4); }
static inline uint32_t soundsvc_byte(uint32_t p) { return soundsvc_read(p,1); }
static inline uint32_t soundsvc_half(uint32_t p) { return soundsvc_read(p,2); }
static inline uint32_t soundsvc_i16(uint32_t p) { return fc_frame_signed16(soundsvc_half(p)); }
static inline uint32_t soundsvc_i8(uint32_t p) { return fc_frame_signed8(soundsvc_byte(p)); }

static inline void soundsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void soundsvc_store(uint32_t p,uint32_t v) { soundsvc_write(p,v,4); }
static inline void soundsvc_store16(uint32_t p,uint32_t v) { soundsvc_write(p,v,2); }
static inline void soundsvc_store8(uint32_t p,uint32_t v) { soundsvc_write(p,v,1); }

static inline void soundsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use soundsvc_call directly for arguments mixed with field reads. */
#define SOUNDSVC_INVOKE(...) FC_FRAME_INVOKE(soundsvc_call,__VA_ARGS__)
#endif
