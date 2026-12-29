#ifndef FC_NATIVE_MISSIONLIFE_H
#define FC_NATIVE_MISSIONLIFE_H
#include <stdint.h>

static inline uint32_t ms_low(uint32_t word,uint32_t low) {
    return (word&0xffffff00u)|(uint8_t)low;
}

/* The stream reports units of 1/1024. The multiply wraps before the
   signed division. A negative product rounds towards zero first. */
typedef struct { uint32_t bias,scaled,pixels; } MSProgress;
static inline MSProgress ms_meter(uint32_t reported) {
    uint32_t product=200u*reported;
    uint32_t bias=(product&0x80000000u) ? 1023u : 0u;
    uint32_t scaled=bias ? 0u : product/1024u;
    return (MSProgress){bias,scaled,scaled>200 ? 200 : scaled};
}

/* 300 clock units per second divided by eight gives a nominal 37.5 updates
   per second. A slow frame can advance by more, up to 60 units. The guide
   can override the elapsed value with a positive count of five-unit steps.
   Signed wrapping elapsed values remain live. */
enum { FC_MISSION_MIN_STEP=8, FC_MISSION_MAX_STEP=60 };
static inline int ms_wait_for_clock(uint32_t sample,uint32_t previous) {
    return (int32_t)(sample-previous)<FC_MISSION_MIN_STEP;
}
static inline uint32_t ms_guide_ticks(uint32_t count) {
    return 5u*(uint8_t)count;
}
static inline int ms_at_limit(uint32_t ticks) {
    return (int32_t)ticks>=FC_MISSION_MAX_STEP;
}
static inline uint32_t ms_cheat_digit(uint32_t digits,uint32_t command) {
    return 4*digits+command-1;
}

/* Resource types are stored as numeric four-character keys. The caller
   also observes the last key compared with an unknown record. */
#define MS_TYPE(a,b,c,d) ((uint32_t)(a)<<24|(uint32_t)(b)<<16|(uint32_t)(c)<<8|(uint32_t)(d))
enum {
    MS_CACT=MS_TYPE('C','a','c','t'), MS_CATL=MS_TYPE('C','a','t','l'),
    MS_CBMP=MS_TYPE('C','b','m','p'), MS_CCTR=MS_TYPE('C','c','t','r'),
    MS_CDCS=MS_TYPE('C','d','c','s'), MS_CFNT=MS_TYPE('C','f','n','t'),
    MS_CFUN=MS_TYPE('C','f','u','n'), MS_CNET=MS_TYPE('C','n','e','t'),
    MS_CNON=MS_TYPE('C','n','o','n'), MS_COBJ=MS_TYPE('C','o','b','j'),
    MS_CPTC=MS_TYPE('C','p','t','c'), MS_CPYR=MS_TYPE('C','p','y','r'),
    MS_CSAC=MS_TYPE('C','s','a','c'), MS_CSFX=MS_TYPE('C','s','f','x'),
    MS_CSHD=MS_TYPE('C','s','h','d'), MS_CTIL=MS_TYPE('C','t','i','l'),
    MS_CTOS=MS_TYPE('C','t','o','s'), MS_CWAV=MS_TYPE('C','w','a','v'),
    MS_RPNS=MS_TYPE('R','P','N','S')
};
#undef MS_TYPE
static inline uint32_t ms_last_key(uint32_t tag) {
    static const uint32_t pairs[][2]={
        {MS_CACT,MS_CATL}, {MS_CBMP,MS_CCTR}, {MS_CDCS,MS_CFNT}, {MS_CFUN,MS_CNET},
        {MS_CNON,MS_COBJ}, {MS_CPTC,MS_CPYR}, {MS_CSAC,MS_CSFX}, {MS_CSHD,MS_CTIL}
    };
    for (unsigned i=0;i<sizeof pairs/sizeof *pairs;i++) {
        if (tag<=pairs[i][1]) return pairs[i][tag==pairs[i][1]];
    }
    return tag==MS_CTOS || tag==MS_CWAV ? tag : MS_RPNS;
}
#endif
