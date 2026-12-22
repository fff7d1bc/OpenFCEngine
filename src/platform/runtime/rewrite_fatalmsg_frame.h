#ifndef FC_REWRITE_FATALMSG_FRAME_H
#define FC_REWRITE_FATALMSG_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_fatalmsg.h"
#include "native_fatalmsg.h"
#include <stdio.h>

/* Padded-copy outputs can start at any address. The PC uses a single
   dword even there, preserving access width and reload order. */
#ifndef FM_WORD
typedef struct __attribute__((packed,may_alias)) { uint32_t word; } FmWord;
#define FM_WORD(p) (((volatile FmWord *)ADDR(p))->word)
#endif

static inline uint32_t fm_observe(uint32_t address,uint32_t value,unsigned width,unsigned store) {
    (void)address;
    (void)width;
    (void)store;
    return value;
}
static inline uint32_t fm_word(uint32_t address) {
    return fm_observe(address,FM_WORD(address),4,0);
}
static inline uint32_t fm_byte(uint32_t address) {
    return fm_observe(address,MEM8(address),1,0);
}
static inline void fm_put_byte(uint32_t address,uint8_t value) {
    MEM8(address)=value;
    (void)fm_observe(address,value,1,1);
}
static inline void fm_put_word(uint32_t address,uint32_t value) {
    FM_WORD(address)=value;
    (void)fm_observe(address,value,4,1);
}
static inline void fm_copy(uint32_t count,unsigned width) {
    recomp_rep_movs(g_edi,g_esi,count,width,1);
    g_esi+=count*width;
    g_edi+=count*width;
}
static const FcServiceTrace fm_calls={0};

static inline void fm_call(uint32_t site,void (*child)(void)) {
    fc_service_direct(fm_calls,site,child);
}
/* Cached service addresses are actual live registers. Calling through a
   cache never re-reads the IAT. Indirect memory calls read the selected
   slot only after recording the caller's entry snapshot. */
static inline void fm_method(uint32_t site,uint32_t addr,int cached) {
    fc_service_boundary(fm_calls,site,0);
    uint32_t target=cached?addr:fm_word(addr);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (!child && (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target)))
        fprintf(stderr,"ICALL: unresolved VA 0x%08X from 0x%08X\n",target,g_cur_func);
    fc_service_resolved(fm_calls,site,target,child);
}
static inline void fm_slot(uint32_t site,uint32_t address) {
    fm_method(site,address,0);
}
static inline void fm_cached(uint32_t site,uint32_t target) {
    fm_method(site,target,1);
}
#endif
