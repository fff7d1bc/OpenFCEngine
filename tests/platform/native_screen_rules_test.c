/* Presentation geometry and refresh choice without a display or clock. */
#include "platform/native_screen.h"
#include <assert.h>

static void fitted_picture(void) {
    FcDisplayPixels original={640,480};
    FcPictureLayout sharp=fc_picture_layout(original,(FcDisplayPixels){1920,1080},FC_SCALE_SHARP);
    assert(sharp.destination.x==240 && sharp.destination.y==0);
    assert(sharp.destination.w==1440 && sharp.destination.h==1080 && sharp.prescale==2);
    FcPictureLayout crt=fc_picture_layout(original,(FcDisplayPixels){1920,1080},FC_SCALE_CRT);
    assert(crt.prescale==2);
    for (int line=0;line<480;line++) {
        FcMenuView stripe=fc_scanline(crt,line);
        assert(stripe.x==240 && stripe.w==1440 && stripe.h>=1);
        assert(stripe.y==(3*line+2)*1080/1440);
        int bottom=(line+1)*1080/480;
        assert(stripe.h==(bottom>stripe.y?bottom-stripe.y:1));
    }
    FcPictureLayout whole=fc_picture_layout(original,(FcDisplayPixels){1920,1080},FC_SCALE_INTEGER);
    assert(whole.destination.x==320 && whole.destination.y==60);
    assert(whole.destination.w==1280 && whole.destination.h==960 && !whole.prescale);
    FcPictureLayout small=fc_picture_layout(original,(FcDisplayPixels){480,272},FC_SCALE_INTEGER);
    assert(small.destination.w==362 && small.destination.h==272 && !small.prescale);
    FcPictureLayout low=fc_picture_layout((FcDisplayPixels){512,384},(FcDisplayPixels){1366,768},FC_SCALE_SHARP);
    assert(low.destination.x==171 && low.destination.w==1024 && low.destination.h==768 && !low.prescale);
}

static void pointer_mapping(void) {
    FcDisplayPixels original={640,480},window={1280,720},output={2560,1440};
    FcPictureLayout previous=fc_picture_layout(original,(FcDisplayPixels){640,480},FC_SCALE_NEAREST);
    /* Setup responds to a resize before the next presentation. Every
       fractional edge must land on the button which owns that cell. */
    for (int j=0;j<480;j++) {
        FcScreenPoint p=fc_picture_pointer(previous,window,output,640,1.5f*j,0);
        assert(p.x==320 && p.y==j);
    }
    for (int i=0;i<640;i++) {
        FcScreenPoint p=fc_picture_pointer(previous,window,output,160+1.5f*i,360,0);
        assert(p.x==i && p.y==240);
    }
    FcScreenPoint left=fc_picture_pointer(previous,window,output,8,-10,0);
    FcScreenPoint right=fc_picture_pointer(previous,window,output,1279,720,0);
    assert(!left.x && !left.y && right.x==639 && right.y==479);
    FcPictureLayout current=fc_picture_layout(original,output,FC_SCALE_INTEGER);
    FcScreenPoint last=fc_picture_pointer(current,window,output,1119,719,1);
    assert(last.x==639 && last.y==479);
    FcScreenPoint first=fc_picture_pointer(current,window,output,160,0,1);
    assert(!first.x && !first.y);
}

static void timing(void) {
    FcPresentationClock clock={0};
    uint64_t start=1000000;
    assert(fc_presentation_deadline(&clock,start,1000000,60,60)==start);
    clock.previous_present=start;
    assert(fc_presentation_deadline(&clock,start+2000,1000000,60,60)==start+16666);
    clock=(FcPresentationClock){.previous_present=start,.previous_deadline=start,.intervals=1};
    assert(fc_presentation_deadline(&clock,start+2000,1000000,120,60)==start+16666);
    assert(clock.intervals==2);
    /* A stall longer than 100 ms cannot lower the refresh rate. */
    uint64_t stalled=start+1000000;
    assert(fc_presentation_deadline(&clock,stalled,1000000,120,60)==stalled);
    assert(clock.intervals==2 && clock.mean_seconds==0.002);
    /* Two refreshes at 60 Hz need 30 consecutive short frames before
       returning to a single refresh. */
    for (int i=1;i<=30;i++) {
        clock.previous_present=clock.previous_deadline;
        uint64_t now=clock.previous_present+2000;
        uint64_t due=fc_presentation_deadline(&clock,now,1000000,60,0);
        assert(due>=now && clock.intervals==(i==30?1:2));
    }
}

int main(void) {
    fitted_picture();
    pointer_mapping();
    timing();
    return 0;
}
