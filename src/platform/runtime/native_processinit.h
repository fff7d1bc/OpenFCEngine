/* Win32 CRT process version fields and command-line byte semantics. */
#ifndef FC_NATIVE_PROCESSINIT_H
#define FC_NATIVE_PROCESSINIT_H
#include <stdint.h>

typedef struct {
    uint32_t major,minor,pair,build;
} CrtVersion;
static inline CrtVersion processinit_version(uint32_t packed) {
    uint32_t major=packed&255,minor=(packed>>8)&255;
    return (CrtVersion){major,minor,major*256+minor,packed>>16};
}
static inline uint32_t processinit_byte(uint32_t word,uint32_t byte) {
    return (word&0xffffff00u)|(byte&255);
}
static inline int processinit_separator(uint32_t value) {
    uint8_t c=(uint8_t)value;
    return c>0 && c<=32;
}
static inline uint32_t processinit_show(uint32_t flags,uint32_t mode) {
    return (flags&1)?mode&0xffff:10;
}
#endif
