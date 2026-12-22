/* CRT scope tables consist of an enclosing level, optional filter and
   the finalizer or handler. A separate table maps faults to signals. */
#ifndef FC_NATIVE_SEHSVC_H
#define FC_NATIVE_SEHSVC_H
#include <stdint.h>

static inline int sehsvc_unwinding(uint32_t flags) {
    return (flags&6u)!=0;
}
static inline uint32_t sehsvc_slot(uint32_t table,uint32_t index) {
    return table+12u*index;
}
/* The floating-signal range is signed. Pointer comparisons in the
   independent status lookup remain unsigned. */
static inline int sehsvc_before(uint32_t i,uint32_t limit) {
    return (i^0x80000000u)<(limit^0x80000000u);
}
static inline int sehsvc_filter_result(uint32_t disposition) {
    return !disposition?0:(disposition>>31)?-1:1;
}

typedef struct {
    uint32_t reason,site;
} SehSignalRoute;

/* Float statuses arrive out of numeric order. The unknown case shares
   the stack-check call site and preserves the prior per-thread reason. */
static inline SehSignalRoute sehsvc_float_route(uint32_t code) {
    switch (code) {
    case 0xc000008e: return (SehSignalRoute){0x83,0x47d0c3}; /* division by zero */
    case 0xc0000090: return (SehSignalRoute){0x81,0x47d0ef}; /* invalid operation */
    case 0xc0000091: return (SehSignalRoute){0x84,0x47d11b}; /* overflow */
    case 0xc0000093: return (SehSignalRoute){0x85,0x47d147}; /* underflow */
    case 0xc000008d: return (SehSignalRoute){0x82,0x47d173}; /* denormal */
    case 0xc000008f: return (SehSignalRoute){0x86,0x47d19f}; /* inexact */
    case 0xc0000092: return (SehSignalRoute){0x8a,0x47d1cb}; /* stack check */
    default: return (SehSignalRoute){0,0x47d1cb};
    }
}
#endif
