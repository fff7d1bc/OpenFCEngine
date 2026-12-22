/* Bounded scalar checks. No process, driver or message API is called. */
#include "platform/native_windowsvc.h"
#include <assert.h>
#include <stdio.h>

static void check_draw(uint32_t value) {
    int64_t number=value;
    if (number>INT32_MAX) number-=INT64_C(1)<<32;
    if (number<0 && number!=INT32_MIN) number=-number;
    int64_t remainder=number-1000*(number/1000);
    assert(wv_profile_draw(value)==(uint32_t)remainder);
}

int main(void) {
    uint32_t draws=0,commands=0,states=0;
    for (uint32_t i=0;i<65536;i++) {
        check_draw(i);
        check_draw(0u-i);
        check_draw(0x80000000u+i);
        check_draw(0x7fffffffu-i);
        draws+=4;
        for (unsigned high=0;high<2;high++) {
            uint32_t message=i|(high?0xf1230000u:0);
            unsigned block_key=0,system=0,command=0,fullscreen=0;
            switch (message) {
            case 27: case 91: case 92: block_key=1; break;
            }
            switch (message) {
            case 18: case 27: system=1; break;
            }
            switch (message) {
            case 0xf100: command=1; fullscreen=1; break;
            case 0xf020: case 0xf140: fullscreen=1; break;
            }
            assert((unsigned)wv_fullscreen_key(message)==block_key);
            assert((unsigned)wv_system_key(message)==system);
            assert((unsigned)wv_suppress_command(message,0)==command);
            assert((unsigned)wv_suppress_command(message,0x80)==fullscreen);
            commands+=2;
            assert(wv_active(message)==(i!=0));
            uint32_t changed=wv_low(message,message>>8);
            assert(changed/256==message/256 && changed%256==i/256);
            ++states;
        }
    }
    printf("%u random residues, %u command states and %u key/activation pairs\n",
           draws,commands,states);
    return 0;
}
