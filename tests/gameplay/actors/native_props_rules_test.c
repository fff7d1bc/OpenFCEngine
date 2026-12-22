/* A four-frame prop with no countdown or reflection. Use the same
   authored rate and script argument, then compare the frame clocks. */
#include "gameplay/actors/native_props.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include <assert.h>
#include <stdio.h>

static void animation_example(void) {
    uint8_t authored=fc_props_cadence(1);
    FcPropRate edit=fc_props_script_rate(1);
    uint8_t scripted=(uint8_t)edit.interval;
    assert(authored==255 && !edit.paused && edit.interval==300 && scripted==44);

    FcPropFrame initial=fc_props_frame(88,4,authored,0);
    FcPropFrame changed=fc_props_frame(88,4,scripted,0);
    assert(initial.frame==0 && changed.frame==2);
    printf("Rate 1 at creation gives %u ticks per frame. Command %u with value 1 "
           "stores the low byte of %u (%u ticks). At tick 88 the two loops "
           "show frames %u and %u.\n",
           (unsigned)authored,(unsigned)FC_PROP_ANIMATION_RATE,(unsigned)edit.interval,
           (unsigned)scripted,(unsigned)initial.frame,(unsigned)changed.frame);
}

static void rates(void) {
    for (unsigned rate=0;rate<=UINT8_MAX;rate++)
        assert(fc_props_cadence(rate)==(rate==0?0:rate==1?255:300/rate));

    /* A paused animation keeps the old byte. A nonzero rate above
       300 actively writes zero. Division truncates towards zero. */
    assert(fc_props_script_rate(0).paused);
    FcPropRate fast=fc_props_script_rate(301);
    assert(!fast.paused && fast.interval==0 && fast.remainder==300);
    FcPropRate negative=fc_props_script_rate(-7);
    assert(!negative.paused && (uint8_t)negative.interval==214 && negative.remainder==6);
    for (int32_t rate=INT16_MIN;rate<=INT16_MAX;rate++) {
        if (!rate) continue;
        FcPropRate result=fc_props_script_rate(rate);
        assert(!result.paused && (int32_t)result.interval==(int64_t)300/rate);
        assert((int32_t)result.remainder==(int64_t)300%rate);
    }
}

static void countdown(void) {
    /* A rate of one starts at 255. Even a visit on a multiple of
       eight can switch frames without subtracting anything. */
    FcPropCountdown start=fc_props_countdown((uint8_t)fc_props_cadence(1),0,0);
    assert(start.remaining==255 && start.frame==1);
    assert(fc_props_countdown(240,0,0).frame==0);
    assert(fc_props_countdown(241,0,0).frame==1);

    /* Exactly zero and a wrapped subtraction both expire. Only frame
       one goes back to zero. A different starting frame goes to one. */
    FcPropCountdown exact=fc_props_countdown(2,2,1);
    FcPropCountdown wrapped=fc_props_countdown(1,2,1);
    assert(exact.remaining==0 && exact.frame==0);
    assert(wrapped.remaining==255 && wrapped.frame==0);
    assert(fc_props_countdown(3,2,2).frame==2);
    assert(fc_props_countdown(2,2,2).frame==1);
    for (unsigned ticks=1;ticks<256;ticks++) {
        for (unsigned step=0;step<8;step++) {
            unsigned left=(ticks+256-step)%256;
            for (unsigned frame=0;frame<4;frame++) {
                FcPropCountdown next=fc_props_countdown(ticks,step,frame);
                assert(next.remaining==left);
                assert(next.frame==((left>=1 && left<=240)?frame:(frame!=1)));
            }
        }
    }
}

static void cells(void) {
    /* X selects a row and Z a column. Each cell has a head and a stamp. */
    const uint32_t size=1u<<17;
    uint32_t index=fc_props_cell_index(2*size-1,3*size,5);
    assert(index==8);
    assert(pc_prop_cell(100,index)+PC_PROP_CELL_HEAD==164);
    assert(pc_prop_cell(100,index)+PC_PROP_CELL_STAMP==168);
    assert(fc_props_cell_index(UINT32_MAX,0,5)==0u-5);
    assert(fc_props_cell_index(0,UINT32_MAX,5)==UINT32_MAX);
}

int main(void) {
    assert(FC_PROP_LIFETIME==25 && FC_PROP_ANIMATION_RATE==26 && FC_PROP_VISIBILITY==27);
    animation_example();
    rates();
    countdown();
    cells();
}
