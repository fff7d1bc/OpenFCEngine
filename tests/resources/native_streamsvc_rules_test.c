/* The HUD and the in-world screen both take the current speech image.
   The same game clock can sample two adjacent frames if playback began
   one clock unit earlier on one machine. */
#include <stdint.h>
enum { FC_RADIO_INTERVAL=30 };
int32_t fc_test_radio_index(uint32_t elapsed);
#include <assert.h>
#include <stdio.h>

int main(void) {
    uint32_t start=1000;
    uint32_t origin=start-FC_RADIO_INTERVAL;
    assert(fc_test_radio_index(start-origin)==0);
    assert(fc_test_radio_index(start+29-origin)==0);
    assert(fc_test_radio_index(start+30-origin)==1);
    /* A clock subtraction wraps. A time before the origin uses signed
       division truncated towards zero. */
    assert(fc_test_radio_index(0u-1)==-1);
    assert(fc_test_radio_index(0u-30)==-2);
    assert(fc_test_radio_index(12u-(UINT32_MAX-17))==0);
    for (int i=0;i<256;i++) {
        int elapsed=30*(i+1);
        assert(fc_test_radio_index(elapsed-1)==i-1);
        assert(fc_test_radio_index(elapsed)==i);
        assert(fc_test_radio_index(elapsed+1)==i);
    }

    uint32_t now=start+180;
    int a=fc_test_radio_index(now-origin);
    int b=fc_test_radio_index(now-(origin+1));
    assert(a==6 && b==5);
    printf("At clock %u the clip started at %u shows frame %d. "
           "Starting it at %u shows frame %d.\n",
           (unsigned)now,(unsigned)start,a,(unsigned)start+1,b);
    return 0;
}
