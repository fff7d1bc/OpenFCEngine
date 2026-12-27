#ifndef FC_PLAYBACK_H
#define FC_PLAYBACK_H
#include "voice_pool.h"

void fc_playback_begin(void);
void fc_music_free(void);
int fc_music_start(void);
void fc_music_stop(void);
void fc_music_tick(void);
uint32_t fc_music_queued(void);

void fc_bind_speech(uint32_t key,uint32_t actor);
int fc_speech_matches(uint32_t key);
int fc_speech_load(uint32_t key,uint32_t bytes,const void *data);
int fc_speech_start(void);
void fc_speech_stop(void);
void fc_speech_tick(void);
FcVoice *fc_speech_voice(void);
void fc_speech_levels(uint32_t actor,uint8_t *gain,uint8_t *pan);
#endif
