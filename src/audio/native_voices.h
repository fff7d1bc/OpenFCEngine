#ifndef FC_NATIVE_VOICES_H
#define FC_NATIVE_VOICES_H
#include <stdint.h>

enum { FC_HEARING_RADIUS=0x20000, FC_CENTER_PAN=64 };
typedef struct { uint32_t volume,raw,distance; } FcAttenuation;
typedef struct { uint32_t left,right; } FcSplitPan;

FcAttenuation fc_sound_level(uint32_t distance,uint32_t master,int split);
FcSplitPan fc_sound_pan(uint32_t left_x,uint32_t right_x);

enum { FC_VOICE_SPATIAL=0, FC_VOICE_TRANSIENT=1, FC_VOICE_RESERVED=2 };
typedef enum { FC_VOICE_TRY_FREE, FC_VOICE_SAMPLE_HEAD } FcVoiceSearch;
typedef struct { uint32_t incremented,next; } FcVoiceSerial;
typedef struct { uint32_t voice,serial; } FcVoiceHandle;

unsigned fc_voice_lane(uint8_t kind);
uint32_t fc_voice_priority(uint32_t gain,uint32_t priority);
int fc_voice_precedes(uint32_t existing,uint32_t incoming);
int fc_voice_can_replace(uint32_t existing,uint32_t incoming);
FcVoiceSearch fc_voice_search(uint32_t sample,uint8_t active,uint8_t limit);
int fc_voice_capped_victim(uint8_t kind,uint32_t owner);
uint32_t fc_voice_placed_priority(uint32_t priority,uint32_t kind);
FcVoiceSerial fc_voice_advance_serial(uint32_t current);
int fc_voice_matches(FcVoiceHandle held,uint32_t live_serial);

#endif
