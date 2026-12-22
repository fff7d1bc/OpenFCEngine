#ifndef FC_NATIVE_STARTUPSVC_H
#define FC_NATIVE_STARTUPSVC_H
#include <stdint.h>

enum { SU_WIDTH=640, SU_HEIGHT=480, SU_DEPTH=16, SU_MOVIE_HEIGHT=398, SU_MOVIE_OFFSET=41 };

static inline uint32_t su_low(uint32_t word,uint32_t low) {
    return (word&0xffffff00u)|(uint8_t)low;
}

/* The paired byte scanner orders unsigned bytes. Equality stops only
   on a matching terminator. The key pointer advances after a matched
   odd byte, including an odd-byte terminator. */
typedef struct {
    uint32_t relation;
    unsigned finished,advance;
} SuPairStep;
static inline SuPairStep su_name_step(uint8_t present,uint8_t key,uint8_t stop,unsigned odd) {
    if (present!=key)
        return (SuPairStep){present<key?UINT32_MAX:1,1,0};
    return (SuPairStep){0,present==stop,odd?2u:0u};
}
static inline int su_positive(uint32_t mode,uint32_t base) {
    return (int32_t)mode>(int32_t)base;
}
static inline int su_archive_retry(uint32_t status,uint8_t pending,uint8_t base) {
    return !(uint8_t)status && pending!=base;
}
#endif
