#ifndef FC_NATIVE_FATALMSG_H
#define FC_NATIVE_FATALMSG_H

#include <stdint.h>

enum {
    FM_PATH_CAPACITY=260, FM_PATH_DISPLAY=59,
    FM_MESSAGE_AREA=160, FM_TEXT_PREFIX=26, FM_PROGRAM_FALLBACK=23,
    FM_TABLE_ROWS=18, FM_ROW_SIZE=8
};

/* A candidate word may contain a zero byte or an isolated high bit.
   Inspect bytes of the second load explicitly before shortening the copy. */
static inline int fm_zero_candidate(uint32_t value) {
    return (((value+0x7efefeffu)^~value)&0x81010100u)!=0;
}
static inline unsigned fm_nonzero_prefix(uint32_t word) {
    for (unsigned n=0;n<4;n++) {
        if (!(word&255u)) return n;
        word>>=8;
    }
    return 4;
}
static inline uint32_t fm_keep_prefix(uint32_t word,unsigned n) {
    return n>=4?word:word&((1u<<(8*n))-1u);
}
static inline uint32_t fm_path_skip(uint32_t length) {
    return length>FM_PATH_DISPLAY?length-FM_PATH_DISPLAY:0;
}
#endif
