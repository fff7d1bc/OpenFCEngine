#ifndef FC_AUDIO_WORLD_H
#define FC_AUDIO_WORLD_H
#include <stdint.h>

typedef struct { uint32_t x,z; } FcAudioPoint;
typedef struct { uint8_t one_listener,selected; } FcAudioView;

FcAudioView fc_audio_current_view(void);
uint32_t fc_audio_player(unsigned slot);
uint8_t fc_audio_side(uint32_t actor);
FcAudioPoint fc_audio_position(uint32_t actor);
uint32_t fc_audio_generation(uint32_t actor);
uint32_t fc_audio_now(void);
uint32_t fc_audio_rotated_x(FcAudioPoint delta,uint32_t heading);
void fc_audio_forget_catalogues(void);
void fc_audio_release_catalogues(void);
#endif
