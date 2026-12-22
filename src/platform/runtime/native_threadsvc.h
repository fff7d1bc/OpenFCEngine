#ifndef FC_NATIVE_THREADSVC_H
#define FC_NATIVE_THREADSVC_H
#include <stdint.h>

/* Thread records use four-byte guest addresses on either host. */
enum {
    THREAD_RECORD_BYTES=0x74,
    THREAD_ID=0, THREAD_HANDLE=4, THREAD_RANDOM_STATE=0x14,
    THREAD_ROUTINE=0x48, THREAD_ARGUMENT=0x4c, THREAD_EXCEPTION_LIST=0x50
};

static inline uint32_t thread_next_seed(uint32_t seed) {
    return seed*UINT32_C(214013)+UINT32_C(2531011);
}
static inline uint32_t thread_random_value(uint32_t seed) {
    return (seed>>16)&0x7fffu;
}

/* Six pointers in the record own optional allocations. The other
   fields, including the exception table and worker argument, are borrowed. */
static inline unsigned thread_owned_field(unsigned n) {
    static const unsigned offsets[]={0x24,0x28,0x30,0x38,0x40,0x44};
    return offsets[n];
}
#endif
