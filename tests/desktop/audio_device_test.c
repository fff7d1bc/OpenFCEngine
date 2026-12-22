/* A synthetic mixer on SDL's silent driver exercises both sound sources. */
#include <assert.h>
#include <SDL.h>
#include "audio/audio_device.h"
#include "video/movie.h"
#include "replay/replay_session.h"

static SDL_atomic_t fills;
static void mix(void *user,uint8_t *pcm,int bytes){
    (void)user;
    assert(bytes>0 && bytes%4==0);
    SDL_memset(pcm,1,bytes);
    SDL_AtomicAdd(&fills,1);
}
static void wait_for_mix(void){
    int before=SDL_AtomicGet(&fills);
    for(unsigned i=0;i<800 && SDL_AtomicGet(&fills)<before+3;i++)SDL_Delay(5);
    assert(SDL_AtomicGet(&fills)>=before+3);
}
int main(void){
    SDL_SetMainReady();
    assert(!fc_watch_hold_audio(1));
    fc_audio_device_close();
    assert(!fc_audio_begin_movie(22050));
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
    fc_watch_silence(1);
    assert(fc_watch_hold_audio(0));
    wait_for_mix();
    assert(fc_movie_audio_close()>0 && !fc_movie_audio_close());
    assert(!fc_movie_audio_put(stereo,1));
    fc_watch_silence(0);
    wait_for_mix();
    assert(fc_audio_begin_movie(44100));
    fc_audio_device_close();
    fc_audio_device_close();
    assert(!SDL_WasInit(SDL_INIT_AUDIO));
    /* Keep an unrelated user's subsystem reference on a second start. */
    assert(SDL_InitSubSystem(SDL_INIT_AUDIO)==0);
    assert(fc_audio_device_open(44100,mix,0));
    wait_for_mix();
    assert(!fc_audio_device_stats().frames);
    fc_audio_device_close();
    assert(SDL_WasInit(SDL_INIT_AUDIO));
    SDL_Quit();
    return 0;
}
