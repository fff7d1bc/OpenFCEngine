/* A synthetic mixer on SDL's silent driver exercises both sound sources. */
#include <assert.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "audio/audio_device.h"
int fc_test_audio_frames(void);
void fc_watch_silence(int silent);
#include "video/movie.h"
#include "replay/replay_session.h"

enum { UNCHECKED, COLD, STEADY, BYPASS };
static SDL_AtomicInt fills,period_bytes,continuations,expected;
enum { OBSERVE_CLOSE=1, CLOSE_IN_CALLBACK, CLOSE_COMPLETE };
static SDL_AtomicInt final_callback;
typedef void (*FcAudioMixer)(int first_frame,int16_t *pcm,int frames,int reset);
void fc_audio_mix_settings(int percent,int limiter);
int fc_test_audio_open(int rate,FcAudioMixer mixer,int measure);
void fc_test_audio_close(void);
void fc_test_audio_pack(const float *mix,int16_t *pcm,int frames,int reset);
static void mix(int first_frame,int16_t *pcm,int frames,int reset){
    int bytes=4*frames;
    if(first_frame){
        assert(first_frame==8192 && bytes==8192*4);
        SDL_AddAtomicInt(&continuations,1);
    }
    assert(bytes>0 && bytes%4==0);
    SDL_SetAtomicInt(&period_bytes,bytes);
    static float samples[2*8192];
    for(int i=0;i<bytes/2;i++)samples[i]=1.25f;
    fc_test_audio_pack(samples,pcm,frames,reset);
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
    if(SDL_CompareAndSwapAtomicInt(&final_callback,OBSERVE_CLOSE,CLOSE_IN_CALLBACK)){
        /* Let the game thread enter close while this callback still owns
           its block. The close must wait before destroying movie state. */
        SDL_Delay(80);
        SDL_SetAtomicInt(&final_callback,CLOSE_COMPLETE);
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
    fc_audio_mix_settings(100,1);
    SDL_SetAtomicInt(&expected,COLD);
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"1024",SDL_HINT_OVERRIDE));
    assert(!fc_watch_hold_audio(1));
    fc_test_audio_close();
    double period=-1,unused=-1;
    assert(!fc_audio_begin_movie(22050,&period));
    assert(!fc_movie_audio_start() && !fc_movie_audio_pending());
    assert(period==0);
    assert(!fc_test_audio_open(44100,NULL,1));
    assert(fc_test_audio_open(44100,mix,1));
    assert(SDL_strcmp(SDL_GetCurrentAudioDriver(),"dummy")==0);
    assert(!fc_test_audio_open(44100,mix,1));
    wait_for_mix();
    assert(fc_test_audio_frames()>0);
    assert(fc_watch_hold_audio(1) && !fc_watch_hold_audio(1));
    assert(!fc_audio_begin_movie(22050,NULL));
    assert(fc_audio_begin_movie(22050,&period));
    assert(!fc_audio_begin_movie(22050,&unused) && unused==0);
    static float stereo[8192];
    assert(fc_movie_audio_put(stereo,4096));
    assert(period==1024.0/44100);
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
    fc_audio_mix_settings(100,0);
    check_resume(BYPASS);
    fc_audio_mix_settings(100,1);
    check_resume(COLD);
    /* Close with a movie still active, then reopen into ordinary audio. */
    assert(fc_audio_begin_movie(44100,&period));
    assert(fc_movie_audio_start());
    check_resume(UNCHECKED);
    SDL_SetAtomicInt(&final_callback,OBSERVE_CLOSE);
    assert(fc_watch_hold_audio(0));
    for(unsigned i=0;i<1000 && SDL_GetAtomicInt(&final_callback)==OBSERVE_CLOSE;i++)SDL_Delay(1);
    assert(SDL_GetAtomicInt(&final_callback)>=CLOSE_IN_CALLBACK);
    fc_test_audio_close();
    assert(SDL_GetAtomicInt(&final_callback)==CLOSE_COMPLETE);
    fc_test_audio_close();
    assert(!SDL_WasInit(SDL_INIT_AUDIO));
    /* A device may negotiate a longer period. Advancing the playback
       cursor twice for that period makes its first half appear played. */
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"2048",SDL_HINT_OVERRIDE));
    SDL_SetAtomicInt(&expected,COLD);
    assert(fc_test_audio_open(44100,mix,1));
    wait_for_mix();
    assert(SDL_GetAtomicInt(&period_bytes)==2048*4);
    fc_test_audio_close();
    assert(!SDL_GetAtomicInt(&continuations));
    /* One negotiated request, two scratch blocks, one playback clock. */
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"16384",SDL_HINT_OVERRIDE));
    SDL_SetAtomicInt(&expected,UNCHECKED);
    assert(fc_test_audio_open(44100,mix,1));
    assert(fc_audio_begin_movie(44100,&period));
    assert(period==16384.0/44100);
    for(int i=0;i<4;i++)assert(fc_movie_audio_put(stereo,4096));
    wait_for_mix();
    assert(fc_movie_audio_pending()); /* No partial reads during prefill. */
    assert(fc_movie_audio_start());
    wait_for_mix();
    assert(!fc_movie_audio_pending());
    assert(fc_movie_audio_close()==16384);
    fc_test_audio_close();
    assert(SDL_GetAtomicInt(&continuations)>=1);
    assert(SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"1024",SDL_HINT_OVERRIDE));
    /* Keep an unrelated user's subsystem reference on a second start. */
    assert(SDL_InitSubSystem(SDL_INIT_AUDIO));
    SDL_SetAtomicInt(&expected,COLD);
    assert(fc_test_audio_open(44100,mix,0));
    wait_for_mix();
    assert(!fc_test_audio_frames());
    fc_test_audio_close();
    assert(SDL_WasInit(SDL_INIT_AUDIO));
    SDL_Quit();
    return 0;
}
