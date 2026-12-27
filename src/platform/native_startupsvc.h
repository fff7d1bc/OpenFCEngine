#ifndef FC_NATIVE_STARTUPSVC_H
#define FC_NATIVE_STARTUPSVC_H
#include <stdint.h>

enum { SU_WIDTH=640, SU_HEIGHT=480, SU_DEPTH=16, SU_MOVIE_HEIGHT=398, SU_MOVIE_OFFSET=41 };

static inline uint32_t su_low(uint32_t word,uint32_t low) {
    return (word&0xffffff00u)|(uint8_t)low;
}

static inline int su_positive(uint32_t mode,uint32_t base) {
    return (int32_t)mode>(int32_t)base;
}
static inline int su_archive_retry(uint32_t status,uint8_t pending,uint8_t base) {
    return !(uint8_t)status && pending!=base;
}
#endif
