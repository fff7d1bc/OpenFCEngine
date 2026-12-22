#ifndef FC_REWRITE_VOICES_H
#define FC_REWRITE_VOICES_H
#include <stdint.h>

void fc_guest_audio_prepare(void);
void fc_guest_audio_pan(void);
void fc_guest_audio_rotate(void);
void fc_guest_voice_stop(void);
void fc_guest_voice_unlink(void);
void fc_guest_voice_link(void);
void fc_guest_voice_stop_if(void);
void fc_guest_voice_alloc(void);
void fc_guest_voice_take(void);
void fc_guest_voice_place(void);
void fc_guest_voice_bind(void);
void fc_guest_voice_valid(void);
void fc_guest_voice_release(void);
void fc_guest_association_add(void);
void fc_guest_resolve_sound_alias(void);
void fc_guest_association_rank(void);
void fc_guest_association_move(void);

#endif
