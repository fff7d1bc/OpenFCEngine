/* Binary64 guest clock arithmetic. Never set the host floating-point mode. */
#ifndef FC_NATIVE_CLOCKSVC_H
#define FC_NATIVE_CLOCKSVC_H
#include <stdint.h>

/* Force the precision of the preview's stored doubles on an x87 host.
   These boundaries prevent multiplying an unrounded sum or contracting
   the two tick factors into one constant. */
static inline double clocksvc_binary64(double value) {
    volatile double rounded=value;
    return rounded;
}

static inline double clocksvc_counter(uint32_t high,uint32_t low,double high_unit) {
    int64_t upper=high;
    if (high>INT32_MAX) upper-=INT64_C(1)<<32;
    return clocksvc_binary64(clocksvc_binary64(upper*high_unit)+(double)low);
}

static inline double clocksvc_product(double elapsed,double first,double second) {
    return clocksvc_binary64(clocksvc_binary64(elapsed*first)*second);
}

/* FILD retains an exact signed value beside a rounded double. Compare
   against that same rounded representation before checking bounds, since
   the nearest double to INT64_MAX is already outside the cast range.
   The integer-indefinite fallback models a masked invalid FISTP and avoids
   invoking C's undefined conversion outside the representable range. */
static inline int64_t clocksvc_chop(double value,int64_t exact) {
    if (value==clocksvc_binary64((double)exact)) return exact;
    if (!(value>=-0x1p63 && value<0x1p63)) return INT64_MIN;
    return (int64_t)value;
}
#endif
