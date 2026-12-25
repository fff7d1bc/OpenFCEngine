/* Link this translation unit in place of the archive's dsound.o. Reuse the
   pinned mixer and its lock without modifying the reference checkout. */
#include <SDL3/SDL.h>
#include "video/movie.h"
#include "replay/replay_session.h"
#include "audio_device.h"
#include "menu_audio.h"

static int instrument;
void fc_audio_instrument(void){instrument=1;}
static int open_output(int rate,FcAudioMixer mixer){
    return fc_audio_device_open(rate,mixer,instrument);
}

/* Stock Cwav effects are all 16-bit mono. The PC gain curve has an
   audible floor even at zero. Silence these and menu chimes at the endpoint.
   The 8-bit voice and music buffers retain the game's own controls. */
static SDL_AtomicInt effects_muted;
int fc_effects_muted(void){
    return SDL_GetAtomicInt(&effects_muted);
}
void fc_effects_level(int value){
    SDL_SetAtomicInt(&effects_muted,value<=0);
    if(instrument) fprintf(stderr,"effects level=%d\n",value);
}
/* Speech gain follows spatial attenuation, ducking and pan. The offset
   starts at zero even if a player has no saved audio preferences. */
static SDL_AtomicInt speech_offset;
void fc_audio_speech_level(int percent){
    SDL_SetAtomicInt(&speech_offset,SDL_clamp(percent,0,200)-100);
}
static float buffer_gain(int speech,int channels,int bits){
    if(speech)return (100+SDL_GetAtomicInt(&speech_offset))*0.01f;
    if(channels==1 && bits==16 && fc_effects_muted())return 0.0f;
    return 1.0f;
}
#define FC_BUFFER_GAIN(b) buffer_gain((b)->speech,(b)->channels,(b)->bits)
#define FC_OPEN_OUTPUT open_output
#define FC_PACK_STEREO fc_audio_pack
#include "dsound.c"
#undef FC_PACK_STEREO
#undef FC_OPEN_OUTPUT
#undef FC_BUFFER_GAIN

void fc_audio_speech_buffer(uint32_t buffer){
    if(!buffer)return;
    pthread_mutex_lock(&g_mix);
    dsbuf *b=buf_of(buffer);
    if(b)b->speech=1;
    pthread_mutex_unlock(&g_mix);
}

void fc_audio_shutdown(void){
    g_audio_ok=0;
    fc_audio_device_close();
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
    return audio_open() && fc_audio_begin_movie(hz);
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
        }else if(b->speech){
            voice++; if(b->volume>voice_max) voice_max=b->volume;
        }else if(b->channels==1 && b->bits==16){
            fx++; if(b->volume>fx_max) fx_max=b->volume;
        }else other++;
    }
    pthread_mutex_unlock(&g_mix);
    FcAudioStats output=fc_audio_device_stats();
    fprintf(stderr,"mix point=%s visit=%u tick=%u ms=%u pcm=%d fx=%u music=%u voice=%u other=%u fx_db100=%d music_db100=%d voice_db100=%d gap_ms=%d late=%d\n",
            point,visit_id,tick,(unsigned)SDL_GetTicks(),output.frames,fx,music,voice,other,fx_max,music_max,voice_max,
            output.longest_ms,output.late_callbacks);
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
