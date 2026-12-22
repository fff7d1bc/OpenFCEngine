/* Link this translation unit in place of the archive's dsound.o. Reuse the
   pinned mixer and its lock without modifying the reference checkout. */
#include <SDL2/SDL.h>
#include "video/movie.h"
#include "replay/replay_session.h"
static int instrument;
static SDL_AudioCallback original_callback;
static SDL_atomic_t mixed_frames, longest_ms, late_callbacks;
static Uint32 previous_callback;

void fc_audio_instrument(void) { instrument=1; }
static void SDLCALL counted_callback(void *user,Uint8 *stream,int len){
    Uint32 now=SDL_GetTicks();
    if(previous_callback) {
        Uint32 gap=now-previous_callback;
        if(gap>(Uint32)SDL_AtomicGet(&longest_ms)) SDL_AtomicSet(&longest_ms,(int)gap);
        if(gap>50) SDL_AtomicAdd(&late_callbacks,1);
    }
    previous_callback=now;
    original_callback(user,stream,len);
    SDL_AtomicAdd(&mixed_frames,len/4); /* pinned stereo 16-bit device */
}
/* Use the existing device, including backends that permit one open.
   The guest mixer must still advance its cursors during a modal clip.
   SDL serializes this callback against SDL_LockAudioDevice. */
static SDL_AudioStream *movie_stream;
static unsigned movie_frames;
static SDL_atomic_t watch_silent;
void fc_watch_silence(int silent){
    SDL_AtomicSet(&watch_silent,!!silent);
}
static void SDLCALL play_callback(void *user,Uint8 *stream,int len){
    if(instrument) counted_callback(user,stream,len);
    else original_callback(user,stream,len);
    if(movie_stream){
        int n=SDL_AudioStreamGet(movie_stream,stream,len);
        if(n<0)n=0;
        movie_frames+=n/4;
        SDL_memset(stream+n,0,len-n);
    }
    /* Seeking and playback at other speeds still consume the same samples.
       Silence the final signed PCM, leaving all guest and movie cursors live. */
    if(SDL_AtomicGet(&watch_silent))SDL_memset(stream,0,len);
}
static SDL_AudioDeviceID observed_open(const char *name,int capture,const SDL_AudioSpec *want,SDL_AudioSpec *have,int flags){
    SDL_AudioSpec copy=*want;
    original_callback=want->callback;
    copy.callback=play_callback;
    return SDL_OpenAudioDevice(name,capture,&copy,have,flags);
}
/* Stock Cwav effects are all 16-bit mono. The PC gain curve has an
   audible floor even at zero. Silence just this family at the endpoint.
   The 8-bit voice and music buffers retain the game's own controls. */
static SDL_atomic_t effects_muted;
void fc_effects_level(int value){
    SDL_AtomicSet(&effects_muted,value<=0);
    if(instrument) fprintf(stderr,"effects level=%d\n",value);
}
#define FC_MUTE_BUFFER(b) ((b)->channels==1 && (b)->bits==16 && SDL_AtomicGet(&effects_muted))
#define SDL_OpenAudioDevice observed_open
#include "dsound.c"
#undef SDL_OpenAudioDevice
#undef FC_MUTE_BUFFER

/* Preserve the current music position while another window or a viewer
   pause panel has control. Never unpause a device we did not suspend. */
int fc_watch_hold_audio(int hold){
    if(!g_dev)return 0;
    if(hold && SDL_GetAudioDeviceStatus(g_dev)!=SDL_AUDIO_PLAYING)return 0;
    SDL_PauseAudioDevice(g_dev,hold);
    return 1;
}

/* A menu effect is already fully decoded here. Queue it at the device rate
   so the host stream never repeats the 11,025 Hz samples. The stream
   consumes exactly four output frames per input byte, with no tail. */
int fc_ui_sound(const uint8_t *samples,unsigned length){
    if(!length || length>6000)return -1;
    int id=hle_audio_stream_open(OUT_RATE,1);
    if(id<0)return -1;
    fc_pcm pcm={samples,length,1,8,0};
    int16_t converted[4*6000];
    for(unsigned i=0;i<length*4;i++){
        float s=32768.0f*fc_interpolate(&pcm,i/4,(i%4)*0.25,0);
        converted[i]=(int16_t)(s>32767?32767:s< -32768?-32768:s);
    }
    hle_audio_stream_push(id,converted,(int)length*4);
    return id;
}

int fc_movie_audio_open(int hz){
    if(!audio_open() || !g_dev)return 0;
    SDL_AudioStream *s=SDL_NewAudioStream(AUDIO_F32SYS,2,hz,AUDIO_S16SYS,2,OUT_RATE);
    if(!s)return 0;
    SDL_LockAudioDevice(g_dev);
    movie_frames=0;
    movie_stream=s;
    SDL_UnlockAudioDevice(g_dev);
    return 1;
}
int fc_movie_audio_put(const float *stereo,int frames){
    SDL_LockAudioDevice(g_dev);
    int ok=!SDL_AudioStreamPut(movie_stream,stereo,frames*2*sizeof(float));
    SDL_UnlockAudioDevice(g_dev);
    return ok;
}
unsigned fc_movie_audio_close(void){
    SDL_LockAudioDevice(g_dev);
    SDL_AudioStream *s=movie_stream;
    movie_stream=NULL;
    unsigned frames=movie_frames;
    SDL_UnlockAudioDevice(g_dev);
    SDL_FreeAudioStream(s);
    return frames;
}

void fc_audio_mark(const char *point,unsigned tick,unsigned visit_id){
    if(!instrument) return;
    unsigned fx=0,music=0,voice=0,other=0;
    int fx_max=-10001,music_max=-10001,voice_max=-10001;
    pthread_mutex_lock(&g_mix);
    for(unsigned i=0;i<MAX_BUFS;i++) {
        dsbuf *b=g_buf[i];
        if(!b || !b->playing || b->primary) continue;
        if(b->channels==2 && b->bits==8 && b->rate==14260){
            music++; if(b->volume>music_max) music_max=b->volume;
        }else if(b->channels==1 && b->bits==8 && b->rate==22050){
            voice++; if(b->volume>voice_max) voice_max=b->volume;
        }else if(b->channels==1 && b->bits==16){
            fx++; if(b->volume>fx_max) fx_max=b->volume;
        }else other++;
    }
    pthread_mutex_unlock(&g_mix);
    fprintf(stderr,"mix point=%s visit=%u tick=%u ms=%u pcm=%d fx=%u music=%u voice=%u other=%u fx_db100=%d music_db100=%d voice_db100=%d gap_ms=%d late=%d\n",
            point,visit_id,tick,SDL_GetTicks(),SDL_AtomicGet(&mixed_frames),fx,music,voice,other,fx_max,music_max,voice_max,
            SDL_AtomicGet(&longest_ms),SDL_AtomicGet(&late_callbacks));
}
void fc_audio_snapshot(void) {
    unsigned buffers=0,voices=0,bytes=0,streams=0;
    pthread_mutex_lock(&g_mix);
    for(unsigned i=0;i<MAX_BUFS;i++) if(g_buf[i]) {
        buffers++;
        bytes+=g_buf[i]->bytes;
        voices+=g_buf[i]->playing && !g_buf[i]->primary;
    }
    for(unsigned i=0;i<MAX_STREAMS;i++) streams+=g_stream[i].used!=0;
    pthread_mutex_unlock(&g_mix);
    fprintf(stderr,"buffers=%u voices=%u audio_bytes=%u streams=%u ",buffers,voices,bytes,streams);
}
