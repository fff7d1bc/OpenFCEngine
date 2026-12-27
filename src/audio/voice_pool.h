#ifndef FC_VOICE_POOL_H
#define FC_VOICE_POOL_H
#include "mixer.h"
#include "native_voices.h"
#include "native_soundsvc.h"

enum { FC_VOICE_CAPACITY=24, FC_VARIANT_CAPACITY=4 };

typedef struct FcVoice FcVoice;
typedef struct {
    uint8_t key,borrowed;
    uint32_t bytes;
    FcAudioBuffer buffer;
} FcSampleVariant;

typedef struct {
    FcSampleVariant variant[FC_VARIANT_CAPACITY];
    uint8_t count,cursor,active,priority,limit,loop,group,prefix;
    FcVoice *first;
} FcSample;

typedef struct { FcVoice *prev,*next; } FcVoiceLinks;

struct FcVoice {
    FcSample *sample;
    FcSampleVariant *variant;
    FcAudioBuffer buffer;
    uint32_t priority,serial;
    uint8_t slot,kind,gain,requested,pan;
    FcVoice **owner;
    FcVoiceLinks lane,by_sample;
};

typedef struct {
    FcVoice voices[FC_VOICE_CAPACITY];
    FcVoice *free,*lanes[3];
    uint32_t next_serial;
    uint8_t duck;
    FcSample samples[FC_SOUND_GROUPS];
    uint8_t count,next_prefix;
    uint8_t events[FC_SOUND_COMMON],requests[FC_SOUND_COMMON];
    uint8_t shared[FC_SOUND_ALIAS_LIMIT-FC_SOUND_COMMON];
} FcVoicePool;

extern FcVoicePool fc_audio_pool;

void fc_voice_pool_begin(void);
void fc_samples_clear(void);
void fc_samples_reset(void);
int fc_load_sample(uint8_t header[12],const uint8_t *wave,uint32_t bytes);
int fc_load_wave(uint8_t *dictionary,uint32_t bytes,uint32_t key,const uint8_t *wave,uint32_t size);
FcSample *fc_sample_lookup(uint32_t event,int request);
FcVoice *fc_take_voice(uint32_t gain,uint32_t priority,unsigned kind,FcSample *sample);
FcVoice *fc_reserve_voice(void);
void fc_stop_voice(FcVoice *voice);
void fc_voice_rescore(FcVoice *voice,uint32_t priority);
FcVoiceHandle fc_hold_voice(const FcVoice *voice);
FcVoice *fc_held_voice(FcVoiceHandle handle);
void fc_release_voice(FcVoiceHandle *handle);
int fc_play_variant(FcSample *sample,FcVoice *voice,uint32_t pan,uint32_t gain);
void fc_stop_sample(FcVoice *voice);
void fc_voice_levels(FcVoice *voice,uint32_t pan,uint32_t gain);
void fc_duck_voices(void);
void fc_restore_voices(void);
#endif
