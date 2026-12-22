/* Independent display arithmetic and device behavior with no guest
   memory, display driver or operating system. */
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
        uint32_t delta=a<b?(uint32_t)(b-a):0;
        assert(fc_display_less(a,b)==(a<b));
        assert(fc_display_clip_pixels(a,b)==delta);
        assert(fc_display_last_pixel(a,b)==(uint32_t)(a+b-1));
        assert(fc_display_row_bytes(a,b)==(uint32_t)(2*(b-a)));
        FcDisplayWindowMode mode=fc_display_window_mode(a,b);
        assert(mode.index==(uint32_t)(a>b?b:a));
        assert(mode.limited==(a>b));
    }
    /* A negative monitor origin can leave all pixels visible. */
    assert(fc_display_clip_pixels(-5,-1920)==0);
    assert(fc_display_clip_pixels(-1920,-5)==1915);
    assert(fc_display_last_pixel(20,640)==659);
    assert(fc_display_row_bytes(20,660)==1280);
    assert(fc_display_row_bytes(1,0)==0xfffffffeu);
    assert(!fc_display_less(0,fc_display_row_bytes(0,0x40000000)));
}

static void modes(void) {
    for (unsigned i=0;i<256;i++) {
        uint32_t status=0xcafeba00u+i;
        assert(fc_display_mode_accepted(0,status));
        assert(fc_display_mode_accepted(1,status)==(i==1));
        assert(fc_display_scan(i,0)==(i==1?FC_DISPLAY_PROBE:FC_DISPLAY_SCAN_NEXT));
        assert(fc_display_scan(i,1)==(i==1?FC_DISPLAY_PROBE:FC_DISPLAY_FALLBACK));
    }
    /* Windowed desktops smaller than the first mode retain limit -1. */
    FcDisplayWindowMode small=fc_display_window_mode(4,UINT32_MAX);
    assert(small.index==UINT32_MAX && small.limited);
    assert(!fc_display_mode_accepted(small.limited,0));
    FcDisplayWindowMode exact=fc_display_window_mode(4,4);
    assert(exact.index==4 && !exact.limited);
    assert(fc_display_mode_accepted(exact.limited,0));
}

static void buffers(void) {
    for (unsigned i=0;i<64;i++) {
        unsigned full=i%4,hardware=i/4%4,system=i/16;
        int linked=full && hardware && !system;
        FcDisplayPrimary p=fc_display_primary(full,hardware,system);
        assert(p.flags==(linked?0x21u:1u));
        assert(p.caps==(linked?0x218u:0x200u));
        assert(p.back_count==(unsigned)linked);
        assert(fc_display_warn_mode(p,0x8876024eu)==!linked);
        assert(!fc_display_warn_mode(p,0x8876024du));
        assert(!fc_display_warn_mode(p,0));
    }
}

typedef struct {
    uint32_t first,restore,retry;
    unsigned count;
} SurfaceCalls;

static uint32_t create_device(void *context,FcDisplayStep step) {
    SurfaceCalls *calls=context;
    if (!calls->count++) {
        assert(step==FC_DISPLAY_FIRST);
        return calls->first;
    }
    assert(calls->count==2 && step==FC_DISPLAY_RETRY);
    return calls->retry;
}

static uint32_t call_surface(void *context,FcDisplayStep step) {
    SurfaceCalls *calls=context;
    switch (calls->count++) {
    case 0:
        assert(step==FC_DISPLAY_FIRST);
        return calls->first;
    case 1:
        assert(step==FC_DISPLAY_RESTORE);
        return calls->restore;
    default:
        assert(calls->count==3 && step==FC_DISPLAY_RETRY);
        return calls->retry;
    }
}

static void recovery(void) {
    const uint32_t lost=0x887601c2u;
    const uint32_t replies[]={0,1,15,0x100u,lost,lost-1,lost+1,0x80000000u,UINT32_MAX};
    assert(fc_display_lock_flags(0)==1 && fc_display_lock_flags(1)==33);
    for (unsigned i=0;i<COUNT(replies);i++)
    for (unsigned j=0;j<COUNT(replies);j++)
    for (unsigned k=0;k<COUNT(replies);k++) {
        SurfaceCalls calls={replies[i],replies[j],replies[k],0};
        assert(fc_display_create_device(create_device,&calls)==(!calls.first || !calls.retry));
        assert(calls.count==(calls.first?2u:1u));
        calls.count=0;
        unsigned steps=1;
        int front=15,back=15,flip=1,publish=0;
        if (!calls.first) {
            front=back=0;
            publish=1;
        } else if (calls.first==lost) {
            steps=calls.restore?2:3;
            if (calls.restore || calls.retry) {
                front=0;
                flip=0;
            }
        }
        FcDisplayLock a=fc_display_lock(1,call_surface,&calls);
        assert(calls.count==steps && a.code==(unsigned)front && a.publish==publish);
        calls.count=0;
        FcDisplayLock b=fc_display_lock(0,call_surface,&calls);
        assert(calls.count==steps && b.code==(unsigned)back && b.publish==publish);
        calls.count=0;
        assert(fc_display_flip(call_surface,&calls)==flip);
        assert(calls.count==steps);
    }
}

typedef struct {
    uint32_t back,front,ignored;
    FcDisplayCopyStep seen[5];
    unsigned count;
} CopyCalls;
static uint32_t copy_step(void *context,FcDisplayCopyStep step) {
    CopyCalls *calls=context;
    assert(calls->count<COUNT(calls->seen));
    calls->seen[calls->count++]=step;
    if (step==FC_DISPLAY_LOCK_BACK) return calls->back;
    if (step==FC_DISPLAY_LOCK_FRONT) return calls->front;
    return calls->ignored;
}

static void copies(void) {
    const uint32_t replies[]={0,1,15,0x100u,UINT32_MAX};
    for (unsigned i=0;i<COUNT(replies);i++)
    for (unsigned j=0;j<COUNT(replies);j++)
    for (unsigned k=0;k<COUNT(replies);k++) {
        CopyCalls calls={.back=replies[i],.front=replies[j],.ignored=replies[k]};
        int copied=fc_display_copy(copy_step,&calls);
        assert(copied==(!calls.front && !calls.back));
        assert(calls.seen[0]==FC_DISPLAY_LOCK_BACK);
        if (calls.back) {
            assert(calls.count==1);
            continue;
        }
        assert(calls.seen[1]==FC_DISPLAY_LOCK_FRONT);
        if (calls.front) {
            assert(calls.count==3 && calls.seen[2]==FC_DISPLAY_ABORT_BACK);
            continue;
        }
        assert(calls.count==5 && calls.seen[2]==FC_DISPLAY_COPY_RECT);
        assert(calls.seen[3]==FC_DISPLAY_UNLOCK_FRONT);
        assert(calls.seen[4]==FC_DISPLAY_UNLOCK_BACK);
    }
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
    assert(FC_DISPLAY_CURSOR_RETRIES==25);
    for (int i=-27;i<=27;i++) assert(fc_display_cursor_visible(i)==(i>=0));
    assert(!fc_display_cursor_visible(INT32_MIN));
    assert(fc_display_cursor_visible(INT32_MAX));
}

int main(void) {
    coordinates();
    modes();
    buffers();
    recovery();
    copies();
    submissions();
    return 0;
}
