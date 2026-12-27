/* A sound alias selects a sample. Its playback channel and the free
   voice pool have separate lifetimes. No audio device is needed here. */
#include <assert.h>
#include "audio/native_soundsvc.h"
#include "audio/voice_pool.h"

static void aliases(void) {
    assert(FC_SOUND_EVENT_LIMIT==69 && FC_SOUND_REQUEST_LIMIT==71);
    for (unsigned event=0;event<256;event++) {
        FcSoundAlias group=fc_sound_alias(event);
        if (event==0 || event>=130) assert(group==FC_SOUND_SKIP);
        else if (event<70) assert(group==FC_SOUND_LOCAL);
        else assert(group==FC_SOUND_SHARED);
    }
    assert(fc_sound_alias(UINT32_MAX)==FC_SOUND_SKIP);
    for (unsigned raw=0;raw<256;raw++) {
        uint32_t expected=raw==0?1:raw>10?10:raw;
        assert(fc_sound_header_priority(raw)==expected);
    }
}

static void pools(void) {
    assert(FC_VOICE_CAPACITY==24 && FC_VARIANT_CAPACITY==4);
    assert(FC_SOUND_GROUPS==130 && FC_SOUND_BUDGET==8);
}

static void channel_clock(void) {
    assert(fc_sound_elapsed(5,UINT32_MAX-2)==8);
    assert(fc_sound_elapsed(5,6)==0);
    assert(fc_sound_elapsed(300,0)==300 && fc_sound_elapsed(301,0)==300);
    assert(fc_sound_elapsed(INT32_MAX,0)==300);
    assert(fc_sound_elapsed(0x80000000u,0)==0);

    /* A deferral costs one service pass, even across a long stall. */
    FcSoundChannelStep step=fc_sound_channel_step(30,1,300);
    assert(step.deferral==0 && step.remaining==30 && !step.expired);
    step=fc_sound_channel_step(step.remaining,step.deferral,29);
    assert(step.remaining==1 && !step.expired);
    step=fc_sound_channel_step(step.remaining,step.deferral,1);
    assert(step.remaining==0 && step.expired);
    step=fc_sound_channel_step(0,0,1);
    assert(!step.expired); /* no second retirement */
    step=fc_sound_channel_step(1,0,2);
    assert(step.remaining==UINT32_MAX && step.expired);
}

int main(void) {
    assert(fc_sound_volume(INT32_MIN)==0 && fc_sound_volume(INT32_MAX)==127);
    for (int level=-1;level<=255;level++)
        assert(fc_sound_volume(level)==(level<0 ? 0 : level<128 ? level : 127));
    aliases();
    pools();
    channel_clock();
    return 0;
}
