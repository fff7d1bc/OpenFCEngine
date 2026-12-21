#ifndef FC_NATIVE_VIEWLOOP_H
#define FC_NATIVE_VIEWLOOP_H
#include <stdint.h>

/* Arithmetic is in the guest's 32-bit modular domain. Sign comparisons
   explicitly select the signed width of each operand. */
static inline uint32_t vl_low(uint32_t old,uint32_t byte) {
    return (old&~255u)|(byte&255u);
}
static inline uint32_t vl_half(uint32_t old,uint32_t half) {
    return (old&~65535u)|(half&65535u);
}
static inline uint32_t vl_half_time(uint32_t delta) {
    return (uint32_t)((int32_t)delta/2);
}
static inline uint32_t vl_decay(uint32_t level,uint32_t delta) {
    uint32_t next=level-vl_half_time(delta)-delta;
    return (int32_t)next>0?next:0;
}
static inline uint32_t vl_flash_power(uint32_t range) {
    if ((int32_t)range<0x6000) return 360;
    uint32_t loss=(range-0x6000u)>>8;
    return loss<360?360-loss:0;
}
static inline uint32_t vl_xstep(uint32_t speed,uint32_t delta) {
    return (uint32_t)(int16_t)speed*delta*4u;
}
static inline uint32_t vl_shade(uint32_t value) {
    return (value>255?255:value)/2;
}
static inline uint32_t vl_packed(uint32_t red,uint32_t green,uint32_t blue) {
    return ((red&255u)<<8)|((green&255u)<<16)|(blue<<24);
}
static inline int vl_freeze_local(uint32_t mission,uint32_t session) {
    return !mission && (int32_t)session<0;
}
static inline uint32_t vl_notice_x(int urgent,int compact) {
    return urgent?(compact?12:114):(compact?38:120);
}
static inline uint32_t vl_notice_color(uint32_t pulse) {
    return (pulse&63)<31?1:12;
}
#endif
