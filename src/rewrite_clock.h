/* This clock receives a finite scaled performance counter. An unmasked
 * exception would signal a broken setup. Preserve the normal floor path. */
#ifndef FC_REWRITE_CLOCK_H
#define FC_REWRITE_CLOCK_H
#include <stdlib.h>

void hle_fatal(const char *fmt,...);

static inline void fc_clock_reject(uint32_t site) {
    hle_fatal("unsupported PC clock exception at %08x",site);
    abort();
}
#endif
