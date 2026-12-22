/* Value-level animation checks do not require a clip, model or script. */
#include <assert.h>
#include <limits.h>
#include "rendering/models/rewrite_anim_layout.h"

static void selection(void) {
    const uint32_t requests[]={0,1,2,3,UINT32_MAX,INT32_MAX,UINT32_C(0x80000000)};
    for (unsigned i=0;i<sizeof requests/sizeof *requests;i++) {
        uint32_t request=requests[i];
        FcClipStart choice=fc_clip_start(request);
        int forward=request && request<=INT32_MAX;
        assert(choice.direction==(forward?1:255) && choice.use_last==forward);
        assert(choice.carry==(request==2));
    }
    for (unsigned op=0;op<256;op++) {
        FcFrameCommand action=fc_frame_command(op);
        assert(action==(op==50?FC_SELECT_CLIP:op==51?FC_RESUME_FRAME:op==52?FC_HOLD_FRAME:FC_PASS));
        assert(fc_clip_mode(op)==(!op?FC_CLIP_STILL:op==3?FC_CLIP_ABSOLUTE:FC_CLIP_CLOCKED));
        assert(fc_clip_end(op)==(op==0?FC_CLIP_FOLLOW:op==1?FC_CLIP_BOUNCE:
                                 op==2?FC_CLIP_FINISH:FC_CLIP_CONTINUE));
        for (unsigned flags=0;flags<256;flags++) {
            uint8_t expected=flags;
            if (op==51) expected&=~2;
            if (op==52) expected|=2;
            assert(fc_frame_flags(action,flags)==expected);
        }
        assert(fc_clip_reverse(op)==(uint8_t)(256-op));
        assert(pc_clip_successor(op)==(op==0?0:op==1?8:9));
    }
    for (unsigned i=0;i<4;i++) assert(pc_inbox_slot(0x8000,i)==0x800c+2*i);
}

static void advancing(void) {
    assert(!fc_clip_due(60,60) && fc_clip_due(61,60));
    assert(!fc_clip_due(UINT32_MAX,60) && fc_clip_due(0,UINT32_MAX));
    assert(!fc_clip_due(0x80000000,INT32_MAX));
    /* One successor can consume the remainder of an earlier clip. */
    FcClipAdvance a=fc_clip_advance(141,70,9,1);
    assert(a.frame==10 && a.remainder==71 && fc_clip_past_end(a.frame,9,1));
    assert(fc_clip_start(2).carry && fc_clip_due(a.remainder,70));
    a=fc_clip_advance(a.remainder,70,15,-1);
    assert(a.frame==14 && a.remainder==1 && !fc_clip_due(a.remainder,70));
    for (int n=INT16_MIN;n<=INT16_MAX;n++) {
        assert(fc_anim_descending((uint16_t)n,0)==(n>0));
        assert(fc_anim_descending(0,(uint16_t)n)==(n<0));
        assert(fc_clip_end_sum((uint16_t)n,19)==(uint16_t)(n+19));
        for (int step=-1;step<=1;step+=2) {
            FcClipAdvance advance=fc_clip_advance(0,1,(uint16_t)n,step);
            assert(advance.frame==(uint16_t)(n+step) && advance.remainder==UINT32_MAX);
            /* The frame wraps, but the past-end test adds before narrowing. */
            int in_range=n+step>=INT16_MIN && n+step<=INT16_MAX;
            assert(fc_clip_past_end((int16_t)advance.frame,n,step)==in_range);
            assert(!fc_clip_past_end(n,n,step));
        }
    }
}

static void timing_and_events(void) {
    for (int draw=0;draw<256;draw++) {
        unsigned sample=draw%64;
        assert(fc_clip_choice(draw)==(sample<22?0:sample<43?1:2));
        for (int delta=0;delta<128;delta++) {
            int v=(128-draw)*delta;
            int extra=v<0?-((-v+511)/512):v/512;
            assert(fc_clip_jitter(delta,draw)==(uint32_t)(delta+extra));
        }
    }
    assert(fc_clip_sample(7,4,32768)==UINT32_MAX-1);
    assert(fc_clip_sample(4,7,32768)==1);
    for (unsigned cursor=0;cursor<64;cursor++) {
        assert(fc_event_fits(cursor)==(cursor<26));
        for (unsigned event=0;event<64;event++) {
            unsigned word=(event<<10)|0x3ff;
            assert(fc_event_payload(word,cursor)==(event<<(cursor%32)));
        }
    }
    assert(fc_event_fits(UINT32_MAX));
}
int main(void) {
    selection();
    advancing();
    timing_and_events();
    return 0;
}
