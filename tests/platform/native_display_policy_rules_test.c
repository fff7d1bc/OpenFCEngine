/* Logical display coordinates and submission rules. */
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include "platform/native_display_policy.h"

#define COUNT(array) (sizeof(array)/sizeof *(array))

static void coordinates(void) {
    const int32_t values[]={
        INT32_MIN,INT32_MIN+1,-0x40000000,-640,-10,-1,0,1,2,3,480,640,
        1080,3840,0x3fffffff,0x40000000,INT32_MAX
    };
    for (unsigned i=0;i<COUNT(values);i++) for (unsigned j=0;j<COUNT(values);j++) {
        int64_t a=values[i],b=values[j];
        assert(fc_display_less(a,b)==(a<b));
        assert(fc_display_last_pixel(a,b)==(uint32_t)(a+b-1));
        FcDisplayWindowMode mode=fc_display_window_mode(a,b);
        assert(mode.index==(uint32_t)(a>b?b:a));
        assert(mode.limited==(a>b));
    }
    assert(fc_display_last_pixel(20,640)==659);
}

static void modes(void) {
    assert(FC_WINDOW_MODE==4 && FC_WORK_WIDTH==640 && FC_WORK_HEIGHT==480);
    for (unsigned i=0;i<256;i++) {
        uint32_t status=0xcafeba00u+i;
        assert(fc_display_mode_accepted(0,status));
        assert(fc_display_mode_accepted(1,status)==(i==1));
    }
    /* Windowed desktops smaller than the first mode retain limit -1. */
    FcDisplayWindowMode small=fc_display_window_mode(4,UINT32_MAX);
    assert(small.index==UINT32_MAX && small.limited);
    assert(!fc_display_mode_accepted(small.limited,0));
    FcDisplayWindowMode exact=fc_display_window_mode(4,4);
    assert(exact.index==4 && !exact.limited);
    assert(fc_display_mode_accepted(exact.limited,0));
}

static void submissions(void) {
    for (unsigned i=0;i<27;i++) {
        int active=i%3,suspended=i/3%3,clear=i/9;
        FcDisplaySubmission submission=fc_display_submit(active,suspended,clear);
        assert(submission.code==(active?0u:15u));
        if (!active || suspended) assert(submission.action==FC_DISPLAY_SKIP);
        else if (clear) assert(submission.action==FC_DISPLAY_PRESENT_CLEAR);
        else assert(submission.action==FC_DISPLAY_PRESENT_ONLY);
    }
}

int main(void) {
    coordinates();
    modes();
    submissions();
    return 0;
}
