#ifndef FC_NATIVE_WINDOWSVC_H
#define FC_NATIVE_WINDOWSVC_H
#include <stdint.h>

enum {
    WV_DESTROY=2, WV_MOVE=3, WV_SIZE=5, WV_ACTIVATE=6, WV_SETFOCUS=7, WV_KILLFOCUS=8,
    WV_PAINT=15, WV_CLOSE=16, WV_ACTIVATEAPP=0x1c, WV_KEYDOWN=0x100,
    WV_SYSKEYDOWN=0x104, WV_SYSKEYUP=0x105, WV_SYSCOMMAND=0x112,
    WV_TIMER=0x113, WV_MOUSEMOVE=0x200, WV_LEFTDOWN=0x201, WV_LEFTUP=0x202,
    WV_RIGHTDOWN=0x204, WV_RIGHTUP=0x205, WV_MIDDLEDOWN=0x207, WV_MIDDLEUP=0x208,
    WV_USER=0x400
};
enum {
    WV_ALT=0x12, WV_ESCAPE=0x1b, WV_SPACE=0x20, WV_LEFTWIN=0x5b, WV_RIGHTWIN=0x5c,
    WV_KEYMENU=0xf100, WV_SCREENSAVE=0xf140, WV_MINIMIZE=0xf020
};
static inline uint32_t wv_low(uint32_t word,uint32_t low) {
    return (word&0xffffff00u)|(uint8_t)low;
}
static inline int wv_fullscreen_key(uint32_t key) {
    return key==WV_LEFTWIN || key==WV_RIGHTWIN || key==WV_ESCAPE;
}
static inline int wv_system_key(uint32_t key) {
    return key==WV_ALT || key==WV_ESCAPE;
}
/* Compare the entire system command, including the low four bits. */
static inline int wv_suppress_command(uint32_t code,int full) {
    return code==WV_KEYMENU || (full && (code==WV_MINIMIZE || code==WV_SCREENSAVE));
}
static inline uint32_t wv_active(uint32_t state) {
    return (uint16_t)state!=0;
}
/* The original takes a 32-bit absolute value before signed division.
   NEG of 0x80000000 keeps the bit pattern and a negative remainder. */
static inline uint32_t wv_profile_draw(uint32_t draw) {
    uint32_t magnitude=(int32_t)draw<0?0u-draw:draw;
    return (uint32_t)((int32_t)magnitude%1000);
}
#endif
