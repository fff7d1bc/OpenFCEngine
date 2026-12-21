#ifndef FC_NATIVE_DISPLAYINIT_H
#define FC_NATIVE_DISPLAYINIT_H
#include <stdint.h>
#include <limits.h>

/* Original device selection. Preview window and rendering policy belongs
   to the surrounding display implementation, outside these PC rules. */
enum { DI_MODES=11, DI_DEFAULT=4, DI_RECORDS=25, DI_DESC_SIZE=108 };
static inline uint32_t di_mode_offset(uint32_t index) {
    return 20u*index;
}
static inline uint32_t di_storage_bits(uint32_t bits) {
    return bits==15?16:bits;
}
static inline uint32_t di_half_margin(uint32_t available,uint32_t wanted) {
    uint32_t gap=available-wanted;
    return (gap>>1)|(gap&0x80000000u);
}
static inline uint32_t di_style(uint32_t previous,int full) {
    return full?((previous&0xffb8ffffu)|0x80880000u)
               :((previous&0x7f30ffffu)|0x00ca0000u);
}
static inline uint32_t di_cooperation(int full,int hardware) {
    return full && hardware?0x51u:8u;
}
static inline int di_flip_chain(int full,int hardware,int system) {
    return full && hardware && !system;
}
static inline uint32_t di_mask565(uint32_t red,uint32_t green,uint32_t blue) {
    return red==0xf800 && green==0x7e0 && blue==0x1f;
}
static inline uint32_t di_desktop_bits(uint32_t bits,uint32_t planes,uint32_t *flags) {
    int64_t value=(int64_t)(int32_t)bits*(int32_t)planes;
    uint32_t overflow=value<INT32_MIN || value>INT32_MAX;
    *flags=(*flags&~0x801u)|(overflow?0x801u:0);
    return (uint32_t)value;
}
#endif
