/* Independent integer checks for legacy display choices. */
#include <assert.h>
#include <stdio.h>
#include "platform/native_displayinit.h"

static void margins(void) {
    for (unsigned w=0;w<4096;w++) for (unsigned requested=0;requested<4096;requested++) {
        int32_t difference=(int32_t)w-(int32_t)requested;
        int32_t expected=(difference-(difference<0))/2;
        assert((int32_t)di_half_margin(w,requested)==expected);
    }
    assert(di_half_margin(0,0x80000000u)==0xc0000000u);
    assert(di_half_margin(0x80000000u,1)==0x3fffffffu);
    assert(di_half_margin(0,0xffffffffu)==0);
}
static void policies(void) {
    assert(DI_MODES==11 && DI_DEFAULT==4 && DI_RECORDS==25 && DI_DESC_SIZE==108);
    for (unsigned i=0;i<DI_MODES;i++) assert(di_mode_offset(i)==20*i);
    for (uint32_t upper=0;upper<65536;upper++) {
        uint32_t previous=upper*0x10001u;
        uint32_t full=di_style(previous,1),window=di_style(previous,0);
        assert((full&0xffff)==upper && (window&0xffff)==upper);
        assert((full>>16)==((upper&~0x47u)|0x8088));
        assert((window>>16)==((upper&~0x80cfu)|0xca));
        assert(di_storage_bits(upper)==(upper==15?16:upper));
        assert(di_mask565(upper,0x7e0,31)==(upper==0xf800));
        assert(di_mask565(0xf800,upper,31)==(upper==0x7e0));
        assert(di_mask565(0xf800,0x7e0,upper)==(upper==31));
    }
    for (int i=0;i<27;i++) {
        int full=i%3,hardware=i/3%3,system=i/9;
        assert(di_cooperation(full,hardware)==((full==0 || hardware==0)?8u:81u));
        assert(di_flip_chain(full,hardware,system)==(full!=0 && hardware!=0 && system==0));
    }
}
static void metrics(void) {
    int32_t values[]={0,1,-1,8,16,24,32,-32,65535,-65535,65536,INT32_MAX,INT32_MIN};
    for (unsigned i=0;i<13;i++) for (unsigned j=0;j<13;j++) {
        int32_t wanted;
        int overflow=__builtin_mul_overflow(values[i],values[j],&wanted);
        for (unsigned state=0;state<4096;state++) {
            uint32_t flags=state;
            assert(di_desktop_bits(values[i],values[j],&flags)==(uint32_t)wanted);
            assert((flags&0x801u)==(overflow?0x801u:0));
            assert((flags&~0x801u)==(state&~0x801u));
        }
    }
}
int main(void) {
    margins();
    policies();
    metrics();
    puts("16777216 margin pairs, 65536 styles and masks, 692224 metric flags");
    return 0;
}
