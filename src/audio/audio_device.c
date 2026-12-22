/* One output device shared by the software mixer and the movie player.
   The device owns the audio thread. Never wait for it with a mixer lock. */
#include <limits.h>
#include <stdio.h>
#include <SDL.h>
#include "audio_device.h"
#include "video/movie.h"
#include "replay/replay_session.h"

static SDL_AudioDeviceID device;
static FcAudioMixer mix_samples;
static int instrument,output_rate;
static SDL_AudioStream *movie;
static unsigned movie_frames;
static SDL_atomic_t muted,frames,longest_ms,late_calls;
static Uint32 previous_callback;

void fc_watch_silence(int silent){
    SDL_AtomicSet(&muted,!!silent);
}

static void SDLCALL fill(void *user,Uint8 *stream,int bytes){
    if(instrument){
        Uint32 now=SDL_GetTicks();
        if(previous_callback){
            Uint32 gap=now-previous_callback;
            if(gap>(Uint32)SDL_AtomicGet(&longest_ms))SDL_AtomicSet(&longest_ms,(int)gap);
            if(gap>50)SDL_AtomicAdd(&late_calls,1);
        }
        previous_callback=now;
    }
    /* Always advance game buffer cursors, including during films and
       silent replay seeks. A movie supplies the final sound while active. */
    mix_samples(user,stream,bytes);
    if(instrument)SDL_AtomicAdd(&frames,bytes/4);
    if(movie){
        int n=SDL_AudioStreamGet(movie,stream,bytes);
        if(n<0)n=0;
        movie_frames+=n/4;
        SDL_memset(stream+n,0,bytes-n);
    }
    if(SDL_AtomicGet(&muted))SDL_memset(stream,0,bytes);
}

FcAudioStats fc_audio_device_stats(void){
    return (FcAudioStats){SDL_AtomicGet(&frames),SDL_AtomicGet(&longest_ms),
                          SDL_AtomicGet(&late_calls)};
}

static SDL_AudioDeviceID try_open(int rate){
    SDL_AudioSpec want={.freq=rate,.format=AUDIO_S16SYS,.channels=2,.samples=1024,.callback=fill};
    if(SDL_InitSubSystem(SDL_INIT_AUDIO))return 0;
    SDL_AudioDeviceID id=SDL_OpenAudioDevice(NULL,0,&want,NULL,0);
    if(!id)SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return id;
}

int fc_audio_device_open(int rate,FcAudioMixer mixer,int measure){
    if(!mixer || rate<=0 || device)return 0;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS,"1");
    device=try_open(rate);
    if(!device){
        /* Missing hardware must not stop music and voice cursors. */
        fprintf(stderr,"[dsound] no audio device (%s): silent\n",SDL_GetError());
        SDL_setenv("SDL_AUDIODRIVER","dummy",1);
        device=try_open(rate);
        if(!device){
            fprintf(stderr,"[dsound] no audio: %s\n",SDL_GetError());
            return 0;
        }
    }
    mix_samples=mixer;
    output_rate=rate;
    instrument=measure;
    previous_callback=0;
    SDL_AtomicSet(&frames,0);
    SDL_AtomicSet(&longest_ms,0);
    SDL_AtomicSet(&late_calls,0);
    SDL_PauseAudioDevice(device,0);
    fprintf(stderr,"[dsound] %s, %d Hz\n",SDL_GetCurrentAudioDriver(),rate);
    return 1;
}

/* Return ownership of the pause only to the caller that suspended a
   playing device. A nested viewer panel must not undo the outer pause. */
int fc_watch_hold_audio(int hold){
    if(!device)return 0;
    if(hold && SDL_GetAudioDeviceStatus(device)!=SDL_AUDIO_PLAYING)return 0;
    SDL_PauseAudioDevice(device,hold);
    return 1;
}

int fc_audio_begin_movie(int rate){
    if(!device || movie || rate<=0)return 0;
    SDL_AudioStream *s=SDL_NewAudioStream(AUDIO_F32SYS,2,rate,AUDIO_S16SYS,2,output_rate);
    if(!s)return 0;
    SDL_LockAudioDevice(device);
    movie_frames=0;
    movie=s;
    SDL_UnlockAudioDevice(device);
    return 1;
}

int fc_movie_audio_put(const float *stereo,int count){
    if(!movie || !stereo || count<0 || count>INT_MAX/(int)(2*sizeof(float)))return 0;
    SDL_LockAudioDevice(device);
    int ok=!SDL_AudioStreamPut(movie,stereo,count*2*sizeof(float));
    SDL_UnlockAudioDevice(device);
    return ok;
}

unsigned fc_movie_audio_close(void){
    if(!movie)return 0;
    SDL_LockAudioDevice(device);
    SDL_AudioStream *s=movie;
    movie=NULL;
    unsigned played=movie_frames;
    SDL_UnlockAudioDevice(device);
    SDL_FreeAudioStream(s);
    return played;
}

void fc_audio_device_close(void){
    if(!device)return;
    SDL_CloseAudioDevice(device);
    device=0;
    /* The callback has stopped. Cover early exits during playback. */
    if(movie)SDL_FreeAudioStream(movie);
    movie=NULL;
    mix_samples=NULL;
    SDL_AtomicSet(&muted,0);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    if(instrument)fprintf(stderr,"audio output closed\n");
}
