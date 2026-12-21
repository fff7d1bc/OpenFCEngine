#ifndef FC_NATIVE_ENVSVC_H
#define FC_NATIVE_ENVSVC_H
#include <stdint.h>

/* Byte rules for the retail argument parser. The third field says
   whether to skip the second member of a repeated quote pair. */
typedef struct {
    uint32_t slashes;
    unsigned copy,toggle,skip;
} EnvQuote;
static inline EnvQuote env_quoted_slashes(uint32_t count,int in_quotes,int follows_quote) {
    unsigned escaped=count&1;
    unsigned pair=!escaped && in_quotes && follows_quote;
    EnvQuote q={count/2,escaped || pair,!escaped,pair};
    return q;
}
static inline int env_separator(unsigned ch) { return ch==9 || ch==32; }
static inline unsigned env_byte_class(unsigned byte_bits,unsigned wide_bits,
                                      unsigned byte_mask,unsigned wide_mask) {
    return ((byte_bits & byte_mask & 255) | (wide_bits & wide_mask & 65535))!=0;
}
static inline uint32_t env_locale_result(unsigned lane) {
    static const uint32_t pages[]={0x411,0x804,0x412,0x404};
    return lane<4?pages[lane]:0;
}
#endif
