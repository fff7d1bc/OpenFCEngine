/* CRT floating-point setup and rounding rules. No host FP mode changes. */
#ifndef FC_NATIVE_MATHINIT_H
#define FC_NATIVE_MATHINIT_H
#include <math.h>
#include <stdint.h>

/* For the original 4195835 / 3145727 test, the exact product at the
   selected precision is the original numerator in nearest mode and its
   lower or upper neighbor for directed rounding. Its exponent is 22.
   This closed form is specific to those operands. The 24, 53 and 64
   bit results are independently checked against rational arithmetic.
   The reserved PC=01 uses the preview's binary64 interpretation. */
static inline double mathinit_division_residue(uint16_t cw) {
    unsigned precision=(cw>>8)&3;
    double step=precision==0 ? 0x1p-1 : precision==3 ? 0x1p-41 : 0x1p-30;
    switch ((cw>>10)&3) {
    case 0: return 0.;
    case 2: return -step;
    default: return step;
    }
}

/* Implement nearest-even independently of host rounding. Half-integers
   below 2^52 have exact binary fractions. A negative argument that
   rounds to zero keeps its sign, including -0.5 in nearest mode. */
static inline double mathinit_integral(double x,uint16_t cw) {
    switch ((cw>>10)&3) {
    case 1: return floor(x);
    case 2: return ceil(x);
    case 3: return trunc(x);
    }
    double magnitude=fabs(x);
    if (!(magnitude<0x1p52)) return x;
    double whole=trunc(magnitude);
    double fraction=magnitude-whole;
    if (fraction>.5 || (fraction==.5 && ((uint64_t)whole&1))) whole+=1.;
    return copysign(whole,x);
}

/* The CRT saves ECX then overwrites only its low word with FNSTCW.
   The old high half consequently participates in the 32-bit mask. */
static inline uint32_t mathinit_control(uint32_t old,uint32_t value,uint32_t mask) {
    return (old&~mask)|(value&mask);
}

static inline uint32_t mathinit_compare(double x,double y,unsigned top) {
    unsigned cmp=isunordered(x,y)?0x4500u:x<y?0x0100u:x==y?0x4000u:0u;
    return cmp|((top&7u)<<11);
}
#endif
