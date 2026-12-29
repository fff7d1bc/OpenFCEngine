#ifndef FC_MENU_AUDIO_H
#define FC_MENU_AUDIO_H

#include <stdio.h>
#include <stdint.h>

typedef enum {
    FC_AUDIO_READY,
    FC_AUDIO_MISMATCH,
    FC_AUDIO_UNREADABLE,
    FC_AUDIO_CHECK_FAILED
} FcAudioStatus;

int fc_sample_digest(unsigned char *bytes, unsigned size, char actual[65]);
#ifndef FC_DESKTOP_PLAYER
int fc_ui_sound(const uint8_t *samples,unsigned length);
int fc_play_menu_sound(unsigned id);
#endif

#endif
