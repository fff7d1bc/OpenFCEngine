#ifndef FC_REWRITE_READERSVC_FRAME_H
#define FC_REWRITE_READERSVC_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_readersvc.h"
#include "native_readersvc.h"

#include "rewrite_reader_layout.h"

static inline uint32_t rdr_word(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static inline uint32_t rdr_byte(uint32_t p) {
    uint32_t v=MEM8(p);
    return v;
}
static inline void rdr_store(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline void rdr_store8(uint32_t p,uint32_t value) {
    MEM8(p)=(uint8_t)value;
}
static inline void rdr_byte_test(uint32_t value) { fc_frame_test8(value,value); }
static inline uint32_t rdr_nonzero(uint32_t value) {
    fc_frame_cmp8(value,0);
    return (uint8_t)value;
}

static const FcServiceTrace rdr_calls={0};

static inline void rdr_call(uint32_t frame,uint32_t site,void (*child)(void),
                            const uint32_t *args,unsigned n) {
    fc_service_cdecl(rdr_calls,frame,site,child,args,n);
}
#define RDR_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    rdr_call(frame,site,child,arguments,sizeof arguments/sizeof *arguments); \
} while(0)

/* With a zero slot the caller has cached the IAT entry in ESI. Otherwise
   the actual operand is read after the pre-call marker, including the
   mutable completion target. Only that callback is caller-cleaned. */
static inline void rdr_transfer(uint32_t frame,uint32_t site,uint32_t slot,
                                const uint32_t *args,unsigned n) {
    fc_frame_arguments(frame,args,n);
    fc_service_boundary(rdr_calls,site,0);
    uint32_t target=slot?rdr_word(slot):g_esi;
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    fc_service_resolved(rdr_calls,site,target,child);
    if (slot==RDR_CALLBACK) fc_frame_drop_words(n);
}
#define RDR_INDIRECT(frame,site,slot,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    rdr_transfer(frame,site,slot,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
#endif
