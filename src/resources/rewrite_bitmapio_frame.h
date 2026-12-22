#ifndef FC_REWRITE_BITMAPIO_FRAME_H
#define FC_REWRITE_BITMAPIO_FRAME_H
#include "core/abi/rewrite_transfer.h"
#include "core/abi/rewrite_service_call.h"
#include "rewrite_bitmapio.h"
#include "native_bitmapio.h"

static inline uint32_t bio_word(uint32_t p) {
    uint32_t value=MEM32(p);
    return value;
}
/* The BMP file header contains unaligned 32-bit values. Source and
   destination rows can also begin at odd byte offsets. Never widen a
   pixel read to cover an extra pixel or split a recorded operand. */
typedef struct __attribute__((packed,may_alias)) { uint32_t value; } BioDword;
typedef struct __attribute__((packed,may_alias)) { uint16_t value; } BioPixel;
#ifndef BIO_PACKED_AT
#define BIO_PACKED_AT(p,n) ADDR(p)
#endif
static inline uint32_t bio_file_word(uint32_t p) {
    return ((const volatile BioDword *)BIO_PACKED_AT(p,4))->value;
}
static inline uint32_t bio_pixel(uint32_t p) {
    uint32_t value=((const volatile BioPixel *)BIO_PACKED_AT(p,2))->value;
    return value;
}
static inline void bio_set_pixel(uint32_t p,uint32_t value) {
    ((volatile BioPixel *)BIO_PACKED_AT(p,2))->value=(uint16_t)value;
}
static inline void bio_put(uint32_t p,uint32_t value) {
    MEM32(p)=value;
}
static inline uint32_t bio_byte(uint32_t p) {
    uint32_t value=MEM8(p);
    return value;
}
static inline void bio_clear(uint32_t site,uint32_t dest,unsigned count) {
    g_eax=0;
    g_ecx=count;
    g_edi=dest;
    player_test(0);
    (void)site;
    for (unsigned i=0;i<count;i++) MEM32(dest+4*i)=0;
    g_edi=dest+4*count;
    g_ecx=0;
}
static const FcServiceTrace bio_calls={0};

static inline void bio_child(uint32_t frame,uint32_t site,void (*child)(void),
                              const uint32_t *args,unsigned n) {
    fc_service_cdecl(bio_calls,frame,site,child,args,n);
}
#define BIO_CALL(frame,site,child,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    bio_child(frame,site,child,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
/* A DirectDraw method uses the caller's live vtable register. The
   imported SetRect uses the same stdcall transport with a fixed slot.
   The Release resume enters with its argument already on the stack. */
static inline void bio_transfer(uint32_t site,uint32_t slot) {
    fc_service_boundary(bio_calls,site,0);
    uint32_t target=bio_word(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    fc_service_resolved(bio_calls,site,target,child);
}
static inline void bio_service(uint32_t frame,uint32_t site,uint32_t slot,
                               const uint32_t *args,unsigned n) {
    fc_frame_arguments(frame,args,n);
    bio_transfer(site,slot);
}
#define BIO_SERVICE(frame,site,slot,...) do { \
    const uint32_t arguments[]={__VA_ARGS__}; \
    bio_service(frame,site,slot,arguments,sizeof arguments/sizeof *arguments); \
} while(0)
#endif
