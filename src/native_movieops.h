#ifndef FC_NATIVE_MOVIEOPS_H
#define FC_NATIVE_MOVIEOPS_H
#include <stdint.h>

static inline uint32_t movieops_low(uint32_t word,uint32_t byte) {
    return (word&0xffffff00u)|(byte&255);
}
/* AL is the predicate. The high three bytes still identify the control. */
static inline uint32_t movieops_active(uint32_t control,uint32_t flags) {
    return control?movieops_low(control,flags&1):0;
}
static inline int movieops_terminal(uint32_t code) {
    return code==1 || code==2;
}
static inline unsigned movieops_copy_count(unsigned copies,unsigned width) {
    return width==4 ? copies/4 : copies%4;
}
#endif
