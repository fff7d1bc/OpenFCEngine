#ifndef FC_REWRITE_HEAPSVC_FRAME_H
#define FC_REWRITE_HEAPSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_heapsvc.h"
#include "native_heapsvc.h"

static inline uint32_t heap_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
static inline uint32_t heap_mark(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void heap_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void heap_set_mark(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline uint32_t heap_save(uint32_t top) {
    MEM32(top-4)=g_ebx;
    MEM32(top-8)=g_ebp;
    MEM32(top-12)=g_esi;
    MEM32(top-16)=g_edi;
    return top-16;
}
static inline void heap_restore(uint32_t frame) {
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
}
static const FcServiceTrace heap_calls={0};

static inline void heap_child(uint32_t frame,uint32_t site,void (*child)(void),
                              const uint32_t *args,unsigned n) {
    fc_service_cdecl(heap_calls,frame,site,child,args,n);
}
#define HEAP_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    heap_child(frame,site,child,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
static inline void heap_direct(uint32_t frame,uint32_t site,void (*child)(void)) {
    heap_child(frame,site,child,NULL,0);
}

/* Read a live IAT slot at the call unless the caller retained a register
   target. Heap imports pop their own arguments. A failure callback uses
   cdecl, so its one argument remains live at the after-call boundary. */
static inline void heap_indirect(uint32_t frame,uint32_t site,uint32_t slot,uint32_t cached,
                                 const uint32_t *args,unsigned n) {
    fc_frame_arguments(frame,args,n);
    fc_service_boundary(heap_calls,site,0);
    uint32_t target=slot?heap_word(slot):cached;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    fc_service_resolved(heap_calls,site,target,child);
}
#define HEAP_SERVICE(frame,site,slot,cached,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    heap_indirect(frame,site,slot,cached,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
static inline void heap_lock(uint32_t frame,uint32_t site) {
    HEAP_CALL(frame,site,FC_ENTRY(fc_guest_crtlock),9);
}
static inline void heap_unlock(uint32_t frame,uint32_t site) {
    HEAP_CALL(frame,site,FC_ENTRY(fc_guest_crtunlock),9);
}
#endif
