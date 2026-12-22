/* Preserve nested calls and the order of guest reads and writes for model services. */
#ifndef FC_REWRITE_MODELSVC_FRAME_H
#define FC_REWRITE_MODELSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_child_call.h"
#include "rewrite_modelsvc.h"
#ifndef FC_SWITCH
#define FC_SWITCH(address) ((void)0)
#endif

static inline uint32_t modelsvc_read(uint32_t p,unsigned width) {
    uint32_t value=fc_frame_load(p,width);
    return value;
}
static inline uint32_t modelsvc_word(uint32_t p) { return modelsvc_read(p,4); }
static inline uint32_t modelsvc_byte(uint32_t p) { return modelsvc_read(p,1); }
static inline uint32_t modelsvc_half(uint32_t p) { return modelsvc_read(p,2); }
static inline uint32_t modelsvc_i16(uint32_t p) { return fc_frame_signed16(modelsvc_half(p)); }
static inline uint32_t modelsvc_i8(uint32_t p) { return fc_frame_signed8(modelsvc_byte(p)); }

static inline void modelsvc_write(uint32_t p,uint32_t v,unsigned width) {
    v=fc_frame_store(p,v,width);
}
static inline void modelsvc_store(uint32_t p,uint32_t v) { modelsvc_write(p,v,4); }
static inline void modelsvc_store16(uint32_t p,uint32_t v) { modelsvc_write(p,v,2); }
static inline void modelsvc_store8(uint32_t p,uint32_t v) { modelsvc_write(p,v,1); }

static inline void modelsvc_call(uint32_t site,void (*child)(void),uint32_t slot,unsigned pop) {
    FcChildObserver observe=NULL;
    fc_frame_call(site,child,slot,pop,observe);
}

/* Calls whose arguments are complete before the first push. Keep the
   guest frame until the child returns, including its argument writes.
   Use modelsvc_call directly for arguments mixed with field reads. */
#define MODELSVC_INVOKE(...) FC_FRAME_INVOKE(modelsvc_call,__VA_ARGS__)
#endif
