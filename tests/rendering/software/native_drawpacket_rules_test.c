/* Hold the eight-bit quad and light level fixed. Does selector zero
   disable blending? Ask the same material selector used at draw time. */
#include <assert.h>
#include <stdio.h>
#include <stdint.h>

int32_t fc_test_draw_mode(uint8_t style,uint8_t format,uint8_t blend);

int main(void) {
    const uint8_t style=0xa4,format=7;
    int32_t off=fc_test_draw_mode(style,format,0);
    int32_t zero=fc_test_draw_mode(style|8,format,0);
    int32_t one=fc_test_draw_mode(style|8,format,1);
    assert(off==2 && zero==3 && one==3);
    printf("8-bit quad, blend flag off -> mode %d\n",off);
    printf("Same quad, flag on and selector 0 -> mode %d\n",zero);
    printf("Same quad, flag on and selector 1 -> mode %d\n",one);
    return 0;
}
