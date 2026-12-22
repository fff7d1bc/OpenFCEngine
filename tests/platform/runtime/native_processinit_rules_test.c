/* Independent byte and packed startup information rules. */
#include "platform/runtime/native_processinit.h"
#include <stdio.h>

int main(void) {
    for (unsigned i=0;i<65536;i++) {
        uint32_t v=i*65536u+(65535u-i);
        CrtVersion version=processinit_version(v);
        if (version.major!=v%256 || version.minor!=v/256%256 ||
            version.pair!=version.major*256+version.minor || version.build!=i)
            return 1;
        if (processinit_byte(v,i)!=v-v%256+i%256) return 2;
        if (processinit_separator(i)!=((i%256-1)<32)) return 3;
        if (processinit_show(v,i|0xc3b20000u)!=(i%2?10:i)) return 4;
    }
    puts("65536 packed versions, byte inserts, separators and window modes");
    return 0;
}
