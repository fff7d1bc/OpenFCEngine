/* One playback stream shared by the software mixer and the movie player.
   The device owns the audio thread. Never wait for it with a mixer lock. */
#include <limits.h>
#include <stdio.h>
#include <SDL3/SDL.h>
#include "audio_device.h"
#include "video/movie.h"
#include "replay/replay_session.h"

static SDL_AudioStream *device;
static FcAudioRequest request;
static int instrument,output_rate;
static SDL_AudioStream *movie;
static unsigned movie_frames;
static int movie_ready;

/* SDL holds the output stream lock for this entire callback, pinning
   both the device and any movie converter until request returns. */
static void SDLCALL fill(void *user,SDL_AudioStream *output,int needed,int total){
    (void)user;
    (void)output;
    (void)total;
    movie_frames+=request(needed,movie && movie_ready);
}

int fc_audio_submit(const int16_t *pcm,int bytes){
    return SDL_PutAudioStreamData(device,pcm,bytes);
}

int fc_movie_audio_read(int16_t *pcm,int bytes){
    return SDL_GetAudioStreamData(movie,pcm,bytes);
}

static SDL_AudioStream *try_open(int rate){
    SDL_AudioSpec want={.freq=rate,.format=SDL_AUDIO_S16,.channels=2};
    if(!SDL_InitSubSystem(SDL_INIT_AUDIO))return NULL;
    SDL_AudioStream *out=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&want,fill,NULL);
    if(!out)SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return out;
}

int fc_audio_device_open(int rate,FcAudioRequest mixer,int measure){
    if(!mixer || rate<=0 || device)return 0;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS,"1");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"1024");
    device=try_open(rate);
    if(!device){
        /* Missing hardware must not stop music and voice cursors. */
        fprintf(stderr,"[dsound] no audio device (%s): silent\n",SDL_GetError());
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER,"dummy",SDL_HINT_OVERRIDE);
        device=try_open(rate);
        if(!device){
            fprintf(stderr,"[dsound] no audio: %s\n",SDL_GetError());
            return 0;
        }
    }
    request=mixer;
    output_rate=rate;
    instrument=measure;
    if(!SDL_ResumeAudioStreamDevice(device)){
        fprintf(stderr,"[dsound] resume failed: %s\n",SDL_GetError());
        fc_audio_device_close();
        return 0;
    }
    fprintf(stderr,"[dsound] %s, %d Hz\n",SDL_GetCurrentAudioDriver(),rate);
    return 1;
}

/* Return ownership of the pause only to the caller that suspended a
   playing device. A nested viewer panel must not undo the outer pause. */
int fc_watch_hold_audio(int hold){
    if(!device)return 0;
    if(hold)return !SDL_AudioStreamDevicePaused(device) && SDL_PauseAudioStreamDevice(device);
    return SDL_ResumeAudioStreamDevice(device);
}

static double movie_period(void){
    SDL_AudioSpec format;
    int period;
    if(!movie || !SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(device),&format,&period)
       || period<=0 || format.freq<=0)return 0;
    /* The hardware may use a different clock from the software mixer. */
    return (double)period/format.freq;
}

int fc_audio_begin_movie(int rate,double *period_seconds){
    if(!period_seconds)return 0;
    *period_seconds=0;
    if(!device || movie || rate<=0)return 0;
    SDL_AudioSpec from={.freq=rate,.format=SDL_AUDIO_F32,.channels=2};
    SDL_AudioSpec to={.freq=output_rate,.format=SDL_AUDIO_S16,.channels=2};
    SDL_AudioStream *s=SDL_CreateAudioStream(&from,&to);
    if(!s)return 0;
    if(!SDL_LockAudioStream(device)){
        SDL_DestroyAudioStream(s);
        return 0;
    }
    movie_frames=0;
    movie_ready=0;
    movie=s;
    SDL_UnlockAudioStream(device);
    *period_seconds=movie_period();
    return 1;
}

int fc_movie_audio_put(const float *stereo,int count){
    if(!movie || !stereo || count<0 || count>INT_MAX/(int)(2*sizeof(float)))return 0;
    /* Only the game thread starts, feeds and closes movies. The stream
       serializes writes against reads by the playback callback. */
    return SDL_PutAudioStreamData(movie,stereo,count*2*sizeof(float));
}

int fc_movie_audio_start(void){
    if(!movie || !SDL_LockAudioStream(device))return 0;
    movie_ready=1;
    SDL_UnlockAudioStream(device);
    return 1;
}

int fc_movie_audio_pending(void){
    return movie && SDL_GetAudioStreamQueued(movie)>0;
}

unsigned fc_movie_audio_close(void){
    if(!movie || !SDL_LockAudioStream(device))return 0;
    SDL_AudioStream *s=movie;
    movie=NULL;
    unsigned played=movie_frames;
    SDL_UnlockAudioStream(device);
    SDL_DestroyAudioStream(s);
    return played;
}

void fc_audio_device_close(void){
    if(!device)return;
    SDL_DestroyAudioStream(device);
    device=NULL;
    /* The callback has stopped. Cover early exits during playback. */
    if(movie)SDL_DestroyAudioStream(movie);
    movie=NULL;
    request=NULL;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    if(instrument)fprintf(stderr,"audio output closed\n");
}
