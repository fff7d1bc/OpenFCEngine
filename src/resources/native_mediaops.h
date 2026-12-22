#ifndef FC_NATIVE_MEDIAOPS_H
#define FC_NATIVE_MEDIAOPS_H
#include <stdint.h>
#include "audio/native_speech.h"

static inline uint32_t mediaops_low(uint32_t word,uint32_t byte) {
    return (word&0xffffff00u)|(byte&255);
}
static inline uint32_t mediaops_flags(uint32_t selector) {
    return (selector&1)?0x01002000u:0x01008000u;
}
static inline uint32_t mediaops_image_slot(uint32_t table,uint32_t one_based) {
    return table+4u*(one_based-1);
}

#endif
