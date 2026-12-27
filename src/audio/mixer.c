/* One SDL playback device serves effects, speech, the music ring, menu
   clicks and movies. The game thread publishes PCM and voice changes.
   The callback advances the same voices under a single mixer lock. */
#include "mixer.h"
#include "audio_device.h"
#include "menu_audio.h"
#include "resample.h"
#include "video/movie.h"
#include "replay/replay_session.h"
#include "ui/panel.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OUT_RATE=44100, MAX_BUFFERS=256, MAX_CLICKS=4, BLOCK_FRAMES=8192 };

typedef struct {
    unsigned owners;
    uint8_t bytes[];
} SampleData;

typedef struct {
    FcAudioBuffer id;
    SampleData *data;
    uint32_t bytes;
    int channels,bits,rate,block;
    int playing,looping,speech;
    double pos,pos0;       /* next source frame and start of this request */
    int first_frame,laps;  /* device offset at start, and wraps since then */
    int mixed;             /* pos0 still describes the current request */
    int volume,pan;
    float left,right;
} MixerVoice;

typedef struct {
    int16_t *mono;
    unsigned next,count;
} MenuClick;

static SDL_Mutex *mixer_lock;
static MixerVoice voices[MAX_BUFFERS];
static MenuClick clicks[MAX_CLICKS];
static int output_open=-1,measure_audio;
static Uint64 mix_at;
static int mix_frames;

void fc_audio_instrument(void){measure_audio=1;}

/* The PC gain curve has an audible floor even at zero. Silence mono
   16-bit effects and menu clicks at the endpoint. Radio and positional
   speech share a separate adjustment after attenuation and panning. */
static SDL_AtomicInt effects_muted,speech_offset;
int fc_effects_muted(void){
    return SDL_GetAtomicInt(&effects_muted);
}
void fc_effects_level(int value){
    SDL_SetAtomicInt(&effects_muted,value<=0);
    if(measure_audio)fprintf(stderr,"effects level=%d\n",value);
}
void fc_audio_speech_level(int percent){
    SDL_SetAtomicInt(&speech_offset,SDL_clamp(percent,0,200)-100);
}
static float buffer_gain(const MixerVoice *voice){
    if(voice->speech)return (100+SDL_GetAtomicInt(&speech_offset))*0.01f;
    if(voice->channels==1 && voice->bits==16 && fc_effects_muted())return 0.0f;
    return 1.0f;
}

static void gains(MixerVoice *v){
    float gain=v->volume<=-10000?0.0f:powf(10.0f,(float)v->volume/2000.0f);
    float l=1.0f,r=1.0f;
    if(v->pan<0)r=v->pan<=-10000?0.0f:powf(10.0f,(float)v->pan/2000.0f);
    if(v->pan>0)l=v->pan>=10000?0.0f:powf(10.0f,(float)-v->pan/2000.0f);
    v->left=gain*l;
    v->right=gain*r;
}

static void mix_voice(MixerVoice *v,float *out,int first_frame,int frames){
    uint32_t length=v->bytes/(uint32_t)v->block;
    if(!length)return;
    float gain=buffer_gain(v);
    float left=v->left*gain,right=v->right*gain;
    fc_pcm pcm={v->data->bytes,length,v->block,v->bits,v->looping};
    double step=(double)v->rate/OUT_RATE;
    /* A device request may span several mixer blocks. A voice starting
       between blocks contributes only from its own first frame. */
    if(!first_frame || !v->mixed){
        v->pos0=v->pos;
        v->first_frame=first_frame;
        v->laps=0;
        v->mixed=1;
    }
    for(int f=0;f<frames;f++){
        uint32_t at=(uint32_t)v->pos;
        if(at>=length){
            if(!v->looping){
                v->playing=0;
                v->pos=0;
                break;
            }
            v->pos-=length;
            v->laps++;
            at=(uint32_t)v->pos;
            if(at>=length){v->pos=0;at=0;}
        }
        double frac=v->pos-at;
        float l=fc_interpolate(&pcm,at,frac,0);
        float r=v->channels>1?fc_interpolate(&pcm,at,frac,1):l;
        out[2*f]+=l*left;
        out[2*f+1]+=r*right;
        v->pos+=step;
    }
}

static void mix(int first_frame,uint8_t *stream,int len){
    int frames=len/4;
    static float sum[2*BLOCK_FRAMES];
    if(frames>BLOCK_FRAMES)frames=BLOCK_FRAMES;
    memset(sum,0,sizeof(float)*2*(size_t)frames);
    SDL_LockMutex(mixer_lock);
    /* Slot order fixes the order of floating point additions. */
    for(unsigned i=0;i<MAX_BUFFERS;i++){
        MixerVoice *v=&voices[i];
        if(v->data && v->playing)mix_voice(v,sum,first_frame,frames);
    }
    if(!first_frame)mix_at=SDL_GetPerformanceCounter();
    mix_frames=first_frame+frames;
    for(unsigned i=0;i<MAX_CLICKS;i++){
        MenuClick *c=&clicks[i];
        for(int f=0;f<frames && c->next<c->count;f++){
            float s=c->mono[c->next++]/32768.0f;
            sum[2*f]+=s;
            sum[2*f+1]+=s;
        }
    }
    SDL_UnlockMutex(mixer_lock);
    fc_audio_pack(sum,1.0f,(int16_t *)stream,frames);
}

int fc_mixer_open(void){
    if(output_open>=0)return output_open;
    output_open=0;
    mixer_lock=SDL_CreateMutex();
    if(!mixer_lock)return 0;
    fc_filter_init();
    output_open=fc_audio_device_open(OUT_RATE,mix,measure_audio);
    return output_open;
}

/* Keep a generation with each slot so a released voice cannot stop
   the next occupant. Call only while holding mixer_lock. */
static MixerVoice *find_voice(FcAudioBuffer id){
    MixerVoice *v=&voices[(id-1u)%MAX_BUFFERS];
    return v->data && v->id==id?v:NULL;
}

static FcAudioBuffer insert_voice(MixerVoice v){
    for(unsigned i=0;i<MAX_BUFFERS;i++)if(!voices[i].data){
        FcAudioBuffer id=voices[i].id;
        id=id?id+MAX_BUFFERS:i+1;
        v.id=id?id:i+1;
        voices[i]=v;
        return v.id;
    }
    return 0;
}

FcAudioBuffer fc_pcm_create(uint32_t bytes,unsigned channels,unsigned bits,unsigned rate){
    if(channels<1 || channels>2 || (bits!=8 && bits!=16) || rate>65535 || !fc_mixer_open())return 0;
    SampleData *data=malloc(sizeof *data+(size_t)bytes);
    if(!data)return 0;
    data->owners=1;
    memset(data->bytes,bits==8?128:0,bytes);
    MixerVoice v={.data=data,.bytes=bytes,.channels=(int)channels,.bits=(int)bits,
                  .rate=(int)rate,.block=(int)(channels*bits/8),.left=1,.right=1};
    SDL_LockMutex(mixer_lock);
    FcAudioBuffer id=insert_voice(v);
    SDL_UnlockMutex(mixer_lock);
    if(!id)free(data);
    return id;
}

FcAudioBuffer fc_pcm_duplicate(FcAudioBuffer original){
    if(!mixer_lock)return 0;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(original);
    FcAudioBuffer id=0;
    if(v){
        MixerVoice copy=*v;
        copy.playing=copy.mixed=0;
        copy.pos=0;
        id=insert_voice(copy);
        if(id)++copy.data->owners;
    }
    SDL_UnlockMutex(mixer_lock);
    return id;
}

static void release_voice(MixerVoice *v){
    if(!--v->data->owners)free(v->data);
    v->data=NULL;
}

void fc_pcm_release(FcAudioBuffer buffer){
    if(!mixer_lock)return;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v)release_voice(v);
    SDL_UnlockMutex(mixer_lock);
}

int fc_pcm_upload(FcAudioBuffer buffer,uint32_t offset,const void *samples,uint32_t bytes){
    if(!mixer_lock || !samples)return 0;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    int ok=v && offset<v->bytes && bytes<=v->bytes;
    if(ok){
        uint32_t first=SDL_min(bytes,v->bytes-offset);
        memcpy(v->data->bytes+offset,samples,first);
        if(first<bytes)memcpy(v->data->bytes,(const uint8_t *)samples+first,bytes-first);
    }
    SDL_UnlockMutex(mixer_lock);
    return ok;
}

int fc_pcm_rewind(FcAudioBuffer buffer){
    if(!mixer_lock)return 0;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v){
        v->pos=0;
        v->mixed=0;
    }
    SDL_UnlockMutex(mixer_lock);
    return v!=NULL;
}

int fc_pcm_play(FcAudioBuffer buffer,int loop){
    if(!mixer_lock)return 0;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v){
        if(!v->playing)v->mixed=0;
        v->playing=1;
        v->looping=loop!=0;
    }
    SDL_UnlockMutex(mixer_lock);
    return v!=NULL;
}

void fc_pcm_stop(FcAudioBuffer buffer){
    if(!mixer_lock)return;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v)v->playing=0;
    SDL_UnlockMutex(mixer_lock);
}

int fc_pcm_levels(FcAudioBuffer buffer,uint32_t gain,uint32_t pan){
    if(!mixer_lock)return 0;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v){
        v->volume=fc_sample_db(gain,0);
        v->pan=fc_sample_db(pan,1);
        gains(v);
    }
    SDL_UnlockMutex(mixer_lock);
    return v!=NULL;
}

void fc_audio_speech_buffer(uint32_t buffer){
    if(!mixer_lock)return;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v)v->speech=1;
    SDL_UnlockMutex(mixer_lock);
}

/* Interpolate the play position in bytes between device requests. Cap it
   at the last frame actually read, even after a rate change or a wrap. */
static uint32_t cursor(const MixerVoice *v){
    if(!v->bytes)return 0;
    double pos=v->pos;
    if(v->playing && v->mixed && mix_frames){
        double out=(double)(SDL_GetPerformanceCounter()-mix_at)*OUT_RATE/
                   (double)SDL_GetPerformanceFrequency();
        if(out>mix_frames)out=mix_frames;
        out=out>v->first_frame?out-v->first_frame:0;
        double length=(double)(v->bytes/(uint32_t)v->block);
        pos=v->pos0+out*v->rate/OUT_RATE;
        double end=v->pos+length*v->laps;
        if(pos>end)pos=end;
        if(pos>=length && length>0)pos=fmod(pos,length);
    }
    return ((uint32_t)pos*(uint32_t)v->block)%v->bytes;
}

int fc_pcm_cursor(FcAudioBuffer buffer,uint32_t *position){
    if(!mixer_lock || !position)return 0;
    SDL_LockMutex(mixer_lock);
    MixerVoice *v=find_voice(buffer);
    if(v)*position=cursor(v);
    SDL_UnlockMutex(mixer_lock);
    return v!=NULL;
}

/* The PC menu samples are mono at 11,025 Hz. Prepare exactly four device
   frames per input byte and queue only the completed clip. */
int fc_ui_sound(const uint8_t *samples,unsigned length){
    if(!samples || !length || length>6000 || !fc_mixer_open())return -1;
    fc_pcm pcm={samples,length,1,8,0};
    int16_t *converted=malloc(4*length*sizeof *converted);
    if(!converted)return -1;
    for(unsigned i=0;i<length*4;i++){
        float s=32768.0f*fc_interpolate(&pcm,i/4,(i%4)*0.25,0);
        converted[i]=(int16_t)(s>32767?32767:s< -32768?-32768:s);
    }
    SDL_LockMutex(mixer_lock);
    int id=-1;
    for(int i=0;i<MAX_CLICKS;i++)if(!clicks[i].mono){
        id=i;
        clicks[i]=(MenuClick){converted,0,length*4};
        break;
    }
    SDL_UnlockMutex(mixer_lock);
    if(id<0)free(converted);
    return id;
}

static void close_click(int stream){
    if(!mixer_lock || stream<0 || stream>=MAX_CLICKS)return;
    SDL_LockMutex(mixer_lock);
    free(clicks[stream].mono);
    clicks[stream]=(MenuClick){0};
    SDL_UnlockMutex(mixer_lock);
}

static int menu_stream=-1;

/* A setup or panel click replaces the previous chime and leaves the
   gameplay voices alone. Zero stops the current chime. */
int fc_play_menu_sound(unsigned id) {
    if (menu_stream>=0) {
        close_click(menu_stream);
        menu_stream=-1;
    }
    if (!id) return 1;
    if (id<154 || id>162) return 0;
    if (fc_effects_muted()) return 1;
    unsigned length=0;
    menu_stream=fc_menu_effect(id,&length);
    fprintf(stderr,"[audio] UI resource=%u frames=%u stream=%d\n",id,length,menu_stream);
    return menu_stream>=0;
}
void fc_panel_click(void) {
    /* A replay viewer suspends its entire mixer. Never queue a delayed
       click to be heard when the recorded game resumes. */
    if (!fc_watching()) fc_play_menu_sound(154);
}

int fc_movie_audio_open(int hz){
    return fc_mixer_open() && fc_audio_begin_movie(hz);
}

void fc_audio_shutdown(void){
    /* Close joins the callback. Waiting with the mixer locked would
       deadlock if SDL had already entered its request handler. */
    fc_audio_device_close();
    output_open=-1;
    if(!mixer_lock)return;
    for(unsigned i=0;i<MAX_BUFFERS;i++)if(voices[i].data)release_voice(&voices[i]);
    for(unsigned i=0;i<MAX_CLICKS;i++)close_click((int)i);
    menu_stream=-1;
    SDL_DestroyMutex(mixer_lock);
    mixer_lock=NULL;
    mix_frames=0;
}

void fc_audio_mark(const char *point,unsigned tick,unsigned visit_id){
    if(!measure_audio)return;
    unsigned fx=0,music=0,voice=0,other=0;
    int fx_max=-10001,music_max=-10001,voice_max=-10001;
    if(mixer_lock)SDL_LockMutex(mixer_lock);
    for(unsigned i=0;i<MAX_BUFFERS;i++){
        const MixerVoice *v=&voices[i];
        if(!v->data || !v->playing)continue;
        if(v->channels==2 && v->bits==8 && v->rate==14260){
            music++; if(v->volume>music_max)music_max=v->volume;
        }else if(v->speech){
            voice++; if(v->volume>voice_max)voice_max=v->volume;
        }else if(v->channels==1 && v->bits==16){
            fx++; if(v->volume>fx_max)fx_max=v->volume;
        }else other++;
    }
    if(mixer_lock)SDL_UnlockMutex(mixer_lock);
    FcAudioStats output=fc_audio_device_stats();
    fprintf(stderr,"mix point=%s visit=%u tick=%u ms=%u pcm=%d fx=%u music=%u voice=%u other=%u fx_db100=%d music_db100=%d voice_db100=%d gap_ms=%d late=%d\n",
            point,visit_id,tick,(unsigned)SDL_GetTicks(),output.frames,fx,music,voice,other,fx_max,music_max,voice_max,
            output.longest_ms,output.late_callbacks);
}
void fc_audio_snapshot(void){
    unsigned buffers=0,active=0,bytes=0,streams=0;
    if(mixer_lock)SDL_LockMutex(mixer_lock);
    for(unsigned i=0;i<MAX_BUFFERS;i++)if(voices[i].data){
        buffers++;
        bytes+=voices[i].bytes;
        active+=voices[i].playing;
    }
    for(unsigned i=0;i<MAX_CLICKS;i++)streams+=clicks[i].mono!=NULL;
    if(mixer_lock)SDL_UnlockMutex(mixer_lock);
    fprintf(stderr,"buffers=%u voices=%u audio_bytes=%u streams=%u ",buffers,active,bytes,streams);
}
