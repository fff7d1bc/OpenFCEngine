#ifndef FC_NATIVE_HEAPSVC_H
#define FC_NATIVE_HEAPSVC_H
#include "native_smallsvc.h"

/* PC heap request sizes are unsigned 32-bit quantities. Zero becomes
   a single byte before rounding. A calloc product wraps before the
   size test. Realloc frees a nonzero pointer on a zero request. */
#define HEAP_MAX_REQUEST UINT32_C(0xffffffe0)
static inline uint32_t heap_round_bytes(uint32_t n) {
    return (n+SMALL_BLOCK_SIZE-1u)&~(SMALL_BLOCK_SIZE-1u);
}
static inline uint32_t heap_array_bytes(uint32_t count,uint32_t unit) {
    uint32_t n=count*unit;
    return n>HEAP_MAX_REQUEST?n:heap_round_bytes(n?n:1);
}
static inline int heap_use_small(uint32_t n,uint32_t cutoff,int resizing) {
    return resizing?n<cutoff:n<=cutoff;
}
static inline uint32_t heap_copy_bytes(uint32_t slots,uint32_t requested) {
    uint32_t available=slots*SMALL_BLOCK_SIZE;
    return available<requested?available:requested;
}
/* Exit slots are four-byte guest addresses. A moved registration vector
   retains only complete slots preceding the insertion point. */
static inline uint32_t exit_offset(uint32_t old_base,uint32_t old_cursor) {
    return (old_cursor-old_base)&~3u;
}
#endif
