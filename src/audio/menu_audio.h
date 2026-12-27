#ifndef FC_MENU_AUDIO_H
#define FC_MENU_AUDIO_H

#include <stdio.h>
#include <stdint.h>

/* The installed player opens a fresh binary stream for every attempt.
   The reader configures it before any seeks. The caller closes it. */
typedef enum {
    FC_AUDIO_READY,
    FC_AUDIO_MISMATCH,
    FC_AUDIO_UNREADABLE,
    FC_AUDIO_CHECK_FAILED
} FcAudioStatus;

FcAudioStatus fc_read_installed_data(FILE *file, const char **digest);
FcAudioStatus fc_check_menu_samples(unsigned char *bytes, unsigned size, const char *expected);
int fc_menu_effect(unsigned id,unsigned *length);
int fc_ui_sound(const uint8_t *samples,unsigned length);
int fc_effects_muted(void);
int fc_play_menu_sound(unsigned id);

#endif
