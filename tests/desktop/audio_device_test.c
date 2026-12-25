/* A synthetic mixer on SDL's silent driver exercises both sound sources. */
#include <assert.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "audio/audio_device.h"
#include "video/movie.h"
#include "replay/replay_session.h"

enum { UNCHECKED, COLD, STEADY, BYPASS };
static SDL_AtomicInt fills,period_bytes,continuations,expected;
static void mix(int first_frame,uint8_t *pcm,int bytes){
    if(first_frame){
        assert(first_frame==8192 && bytes==8192*4);
        SDL_AddAtomicInt(&continuations,1);
    }
    assert(bytes>0 && bytes%4==0);
    SDL_SetAtomicInt(&period_bytes,bytes);
    static float samples[2*8192];
    for(int i=0;i<bytes/2;i++)samples[i]=1.25f;
    fc_audio_pack(samples,1,(int16_t *)pcm,bytes/4);
    int check=SDL_GetAtomicInt(&expected);
    if(check!=UNCHECKED){
        int16_t *out=(int16_t *)pcm;
        assert(bytes>=65*4);
        if(check==COLD)SDL_SetAtomicInt(&expected,STEADY);
        for(int i=0;i<bytes/2;i++){
            if(check==COLD && i<128)assert(!out[i]);
            else if(check==BYPASS)assert(out[i]==32767);
            else assert(out[i]>30000 && out[i]<32767);
        }
    }
    SDL_AddAtomicInt(&fills,1);
}
static void wait_for_mix(void){
    int before=SDL_GetAtomicInt(&fills);
    for(unsigned i=0;i<800 && SDL_GetAtomicInt(&fills)<before+3;i++)SDL_Delay(5);
    assert(SDL_GetAtomicInt(&fills)>=before+3);
}
static void check_resume(int check){
    SDL_SetAtomicInt(&expected,check);
    assert(fc_watch_hold_audio(0));
    wait_for_mix();
    assert(fc_watch_hold_audio(1));
}
int main(void){
    SDL_SetMainReady();
    fc_audio_peak_control(1);
    SDL_SetAtomicInt(&expected,COLD);
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"1024",SDL_HINT_OVERRIDE));
    assert(!fc_watch_hold_audio(1));
    fc_audio_device_close();
    assert(!fc_audio_begin_movie(22050));
    assert(!fc_movie_audio_start() && !fc_movie_audio_pending());
    assert(fc_movie_audio_period_seconds()==0);
    assert(!fc_audio_device_open(44100,NULL,1));
    assert(fc_audio_device_open(44100,mix,1));
    assert(SDL_strcmp(SDL_GetCurrentAudioDriver(),"dummy")==0);
    assert(!fc_audio_device_open(44100,mix,1));
    wait_for_mix();
    assert(fc_audio_device_stats().frames>0);
    assert(fc_watch_hold_audio(1) && !fc_watch_hold_audio(1));
    assert(fc_audio_begin_movie(22050) && !fc_audio_begin_movie(22050));
    static float stereo[8192];
    assert(fc_movie_audio_put(stereo,4096));
    assert(fc_movie_audio_period_seconds()==1024.0/44100);
    assert(fc_movie_audio_start());
    check_resume(UNCHECKED);
    assert(fc_movie_audio_close()>0 && !fc_movie_audio_close());
    assert(!fc_movie_audio_put(stereo,1));
    /* A movie or a silent seek drops the old tail exactly once. Subsequent
       blocks must start with the sustained signal, without periodic gaps. */
    check_resume(COLD);
    fc_watch_silence(1);
    check_resume(UNCHECKED);
    fc_watch_silence(0);
    check_resume(COLD);
    fc_audio_peak_control(0);
    check_resume(BYPASS);
    fc_audio_peak_control(1);
    check_resume(COLD);
    /* Close with a movie still active, then reopen into ordinary audio. */
    assert(fc_audio_begin_movie(44100));
    assert(fc_movie_audio_start());
    check_resume(UNCHECKED);
    fc_audio_device_close();
    fc_audio_device_close();
    assert(!SDL_WasInit(SDL_INIT_AUDIO));
    /* A device may negotiate a longer period. Advancing the DirectSound
       cursor twice for that period makes its first half appear played. */
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"2048",SDL_HINT_OVERRIDE));
    SDL_SetAtomicInt(&expected,COLD);
    assert(fc_audio_device_open(44100,mix,1));
    wait_for_mix();
    assert(SDL_GetAtomicInt(&period_bytes)==2048*4);
    fc_audio_device_close();
    assert(!SDL_GetAtomicInt(&continuations));
    /* One negotiated request, two scratch blocks, one playback clock. */
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"16384",SDL_HINT_OVERRIDE));
    SDL_SetAtomicInt(&expected,UNCHECKED);
    assert(fc_audio_device_open(44100,mix,1));
    assert(fc_audio_begin_movie(44100));
    assert(fc_movie_audio_period_seconds()==16384.0/44100);
    for(int i=0;i<4;i++)assert(fc_movie_audio_put(stereo,4096));
    wait_for_mix();
    assert(fc_movie_audio_pending()); /* No partial reads during prefill. */
    assert(fc_movie_audio_start());
    wait_for_mix();
    assert(!fc_movie_audio_pending());
    assert(fc_movie_audio_close()==16384);
    fc_audio_device_close();
    assert(SDL_GetAtomicInt(&continuations)>=1);
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"1024",SDL_HINT_OVERRIDE));
    /* Keep an unrelated user's subsystem reference on a second start. */
    assert(SDL_InitSubSystem(SDL_INIT_AUDIO));
    SDL_SetAtomicInt(&expected,COLD);
    assert(fc_audio_device_open(44100,mix,0));
    wait_for_mix();
    assert(!fc_audio_device_stats().frames);
    fc_audio_device_close();
    assert(SDL_WasInit(SDL_INIT_AUDIO));
    SDL_Quit();
    return 0;
}
