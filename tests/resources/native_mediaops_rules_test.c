#include "resources/native_mediaops.h"
#include <stdio.h>
int main(void) {
    for (uint32_t i=0;i<65536;i++) {
        uint32_t value=i*0x41020201u;
        uint32_t low=value>>8;
        if (mediaops_low(value,low)!=(value/256*256+low%256)) return 1;
        if (mediaops_flags(value)!=(value%2?0x1002000u:0x1008000u)) return 2;
        uint32_t cleared=value%256;
        if (cleared&32) cleared-=32;
        if (!(cleared&8)) cleared+=8;
        if (fc_speech_interrupted(value)!=cleared) return 3;
        uint32_t expected=(uint32_t)((uint64_t)i+4ull*value-4);
        if (mediaops_image_slot(i,value)!=expected) return 4;
    }
    puts("65536 packed bytes, blit selectors, speech masks and image offsets");
    return 0;
}
