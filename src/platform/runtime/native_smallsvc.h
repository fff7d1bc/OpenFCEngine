/* Geometry of the small-block heap shared by the PC runtime. */
#ifndef FC_NATIVE_SMALLSVC_H
#define FC_NATIVE_SMALLSVC_H
#include <stdint.h>

enum {
    SMALL_HEAD=0x4958e0, SMALL_ACTIVE=0x497900, SMALL_SPARES=0x4cd718,
    SMALL_HEAP=0x512ebc, SMALL_CREATE=0x514544, SMALL_DESTROY=0x514548,
    SMALL_HEAP_FREE=0x51457c, SMALL_HEAP_ALLOC=0x514580,
    SMALL_RELEASE=0x514584, SMALL_RESERVE=0x5145d8,
    SMALL_TABLE_SIZE=0x2020, SMALL_PAGES=1024, SMALL_BURST=16,
    SMALL_BLOCK_SIZE=16, SMALL_SLOTS=240, SMALL_HINT=241,
    SMALL_PAGE_SIZE=4096, SMALL_DATA=256, SMALL_BYTES=0x400000,
    SMALL_COMMIT=0x10000, SMALL_MARKS=8, SMALL_LINKS=24
};

static inline uint32_t small_record(uint32_t region,uint32_t page) {
    return region+SMALL_LINKS+8*page;
}
static inline uint32_t small_reserved(uint32_t page) {
    return page<SMALL_BURST?SMALL_SLOTS:UINT32_MAX;
}
static inline uint32_t small_lo(uint32_t original,uint32_t low) {
    return (original&0xffffff00u)|(low&255);
}
#endif
