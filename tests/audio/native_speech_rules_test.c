/* Device, portrait, priority and timeout cases without game data. */
#include "audio/native_speech.h"
#include <assert.h>
#include <limits.h>

static void states(void) {
    assert(FC_SPEECH_TIMEOUT==3000 && FC_SPEECH_CAPACITY==8);
    assert(FC_SPEECH_IMAGE==2 && FC_SPEECH_BUSY==112);
    for (unsigned flags=0;flags<=255;flags++) {
        unsigned ready=(flags&4) && !(flags&8), active=flags&48;
        enum FcSpeechFrame frame=fc_speech_frame(flags);
        assert(frame==(ready?(active?FC_SPEECH_ADVANCE:FC_SPEECH_START):FC_SPEECH_EMPTY));
        assert(fc_speech_loaded(flags)==((flags&191)|4));
        assert(fc_speech_interrupted(flags)==((flags&223)|8));
        assert(fc_speech_idle(flags)==!(flags&112));
        assert(fc_speech_restarted(flags)==(flags&247));
        FcSpeechRelease voice=fc_speech_release(flags,FC_SPEECH_VOICE);
        FcSpeechRelease portrait=fc_speech_release(flags,FC_SPEECH_PORTRAIT);
        assert(voice.cleared==(flags&239) && voice.finish==!(flags&32));
        assert(portrait.cleared==(flags&223) && portrait.finish==!(flags&16));
        for (int count=-1;count<=9;count++) {
            enum FcSpeechPriority priority=fc_speech_priority(count,flags);
            if (count<=0 && !(flags&112)) assert(priority==FC_SPEECH_ORDINARY);
            else assert(priority==((flags&64)?FC_SPEECH_REPLACE:FC_SPEECH_STOP));
        }
    }
}

static void repeated_taunt(void) {
    /* A script chose line 50 again. An idle, finished voice need not
       load new audio. Clearing only FINISHED lets the next frame play. */
    const uint8_t done=FC_SPEECH_READY|FC_SPEECH_FINISHED;
    assert(fc_speech_frame(done)==FC_SPEECH_EMPTY && fc_speech_idle(done));
    assert(fc_speech_reuses_stream(50,50));
    assert(fc_speech_frame(fc_speech_restarted(done))==FC_SPEECH_START);
    assert(!fc_speech_reuses_stream(51,50));
    assert(!fc_speech_reuses_stream(50,0x10032));
    assert(!fc_speech_idle(done|FC_SPEECH_VOICE));
    assert(!fc_speech_idle(done|FC_SPEECH_PORTRAIT));
    assert(!fc_speech_idle(done|FC_SPEECH_LOADING));
    assert(fc_speech_frame(fc_speech_restarted(FC_SPEECH_FINISHED))==FC_SPEECH_EMPTY);
}

static void requests(void) {
    for (int n=INT16_MIN;n<=INT16_MAX;n++) {
        assert(fc_speech_room(n)==(n<8));
        assert(fc_speech_previous(n)==(n<1?7:(uint32_t)(n-1)));
        for (unsigned first=0;first<8;first++)
            assert(fc_speech_tail(first,(uint32_t)n)==(first+65536+n)%8);
        assert(fc_speech_actor(n,0)==(n>0?FC_SPEECH_REJECT:FC_SPEECH_NEEDS_IDLE));
        assert(fc_speech_actor(n,1)==(n>0?FC_SPEECH_INTERRUPT:FC_SPEECH_APPEND));
        assert(fc_speech_actor(n,255)==fc_speech_actor(n,1));
    }
}

static void expiry(void) {
    for (int now=-4000;now<4000;now++) {
        assert(fc_speech_time(now-1,now)==FC_SPEECH_PAST);
        assert(fc_speech_time(now,now)==FC_SPEECH_CURRENT);
        assert(fc_speech_time(now+3000,now)==FC_SPEECH_CURRENT);
        assert(fc_speech_time(now+3001,now)==FC_SPEECH_FAR);
        assert(fc_speech_watchdog(now-1,now));
        assert(!fc_speech_watchdog(now,now));
        assert(!fc_speech_watchdog(now+1,now));
    }
    /* The upper check wins when the signed endpoint wraps. */
    assert(fc_speech_time(0,INT32_MAX)==FC_SPEECH_FAR);
    assert(fc_speech_time(0x80000000,INT32_MAX)==FC_SPEECH_PAST);
    assert(fc_speech_watchdog(0x80000000,INT32_MAX));
    assert(!fc_speech_watchdog(INT32_MAX,0x80000000));
}

int main(void) {
    states();
    repeated_taunt();
    requests();
    expiry();
    return 0;
}
