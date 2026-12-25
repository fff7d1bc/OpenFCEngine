/* One playback stream shared by the software mixer and the movie player.
   The device owns the audio thread. Never wait for it with a mixer lock. */
#include <limits.h>
#include <stdio.h>
#include <SDL3/SDL.h>
#include "audio_device.h"
#include "final_mix.h"
#include "video/movie.h"
#include "replay/replay_session.h"

enum { FRAME_BYTES = 2 * sizeof(int16_t), MIX_FRAMES = 8192 };
static SDL_AudioStream *device;
static FcAudioMixer mix_samples;
static int instrument,output_rate;
static SDL_AudioStream *movie;
static unsigned movie_frames;
static int movie_ready;
static SDL_AtomicInt muted,frames,longest_ms,late_calls;
static Uint64 previous_callback;

/* Only the callback touches the envelope while the device is open. */
static SDL_AtomicInt peak_control;
static FcPeakLimiter limiter;
static int limiting;

void fc_audio_peak_control(int enabled){
    SDL_SetAtomicInt(&peak_control,!!enabled);
}

void fc_audio_pack(const float *mix,float gain,int16_t *pcm,int count){
    int active=SDL_GetAtomicInt(&peak_control);
    if(active && !limiting)fc_peak_reset(&limiter);
    limiting=active;
    fc_stereo_output(active?&limiter:NULL,mix,gain,pcm,count);
}

void fc_watch_silence(int silent){
    SDL_SetAtomicInt(&muted,!!silent);
}

static void record_callback_gap(void){
    Uint64 now=SDL_GetTicks();
    if(previous_callback){
        Uint64 gap=now-previous_callback;
        if(gap>(Uint64)SDL_GetAtomicInt(&longest_ms))
            SDL_SetAtomicInt(&longest_ms,gap>INT_MAX?INT_MAX:(int)gap);
        if(gap>50)SDL_AddAtomicInt(&late_calls,1);
    }
    previous_callback=now;
}

/* SDL asks for more input bytes with the stream lock held. Supply only
   the missing frames. Any conversion to the hardware format happens
   downstream of the game's stereo mix. */
static void SDLCALL fill(void *user,SDL_AudioStream *output,int needed,int total){
    (void)user;
    (void)total;
    if(instrument)record_callback_gap();
    /* The stream lock protects this scratch space. Keep the device clock
       continuous when a long request needs more than one scratch block. */
    static int16_t pcm[MIX_FRAMES*2];
    int first_frame=0;
    while(needed>0){
        int bytes=needed<(int)sizeof pcm?needed:(int)sizeof pcm;
        bytes=(bytes+FRAME_BYTES-1)/FRAME_BYTES*FRAME_BYTES;
        /* Always advance game buffer cursors, including during movies
           and silent replay seeks. Movies supply the final audible mix. */
        mix_samples(first_frame,(Uint8 *)pcm,bytes);
        first_frame+=bytes/FRAME_BYTES;
        if(instrument)SDL_AddAtomicInt(&frames,bytes/FRAME_BYTES);
        int playing_movie=movie && movie_ready;
        if(playing_movie){
            int n=SDL_GetAudioStreamData(movie,pcm,bytes);
            if(n<0)n=0;
            movie_frames+=n/FRAME_BYTES;
            SDL_memset((Uint8 *)pcm+n,0,bytes-n);
        }
        int silent=SDL_GetAtomicInt(&muted);
        if(silent)SDL_memset(pcm,0,bytes);
        /* Samples hidden by a cutscene or seek must never resurface. */
        if(silent || playing_movie)limiting=0;
        if(!SDL_PutAudioStreamData(output,pcm,bytes))return;
        needed-=bytes;
    }
}

FcAudioStats fc_audio_device_stats(void){
    return (FcAudioStats){SDL_GetAtomicInt(&frames),SDL_GetAtomicInt(&longest_ms),
                          SDL_GetAtomicInt(&late_calls)};
}

static SDL_AudioStream *try_open(int rate){
    SDL_AudioSpec want={.freq=rate,.format=SDL_AUDIO_S16,.channels=2};
    if(!SDL_InitSubSystem(SDL_INIT_AUDIO))return NULL;
    SDL_AudioStream *out=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&want,fill,NULL);
    if(!out)SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return out;
}

int fc_audio_device_open(int rate,FcAudioMixer mixer,int measure){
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
    mix_samples=mixer;
    limiting=0;
    output_rate=rate;
    instrument=measure;
    previous_callback=0;
    SDL_SetAtomicInt(&frames,0);
    SDL_SetAtomicInt(&longest_ms,0);
    SDL_SetAtomicInt(&late_calls,0);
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

int fc_audio_begin_movie(int rate){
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
    return 1;
}

double fc_movie_audio_period_seconds(void){
    SDL_AudioSpec format;
    int period;
    if(!movie || !SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(device),&format,&period)
       || period<=0 || format.freq<=0)return 0;
    /* The hardware may use a different clock from the software mixer. */
    return (double)period/format.freq;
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
    mix_samples=NULL;
    SDL_SetAtomicInt(&muted,0);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    if(instrument)fprintf(stderr,"audio output closed\n");
}
