#ifndef FC_GAME_AUDIO_H
#define FC_GAME_AUDIO_H
#include <stdint.h>

/* The saved movie volume also controls the PC radio channel. */
void fc_set_effects_volume(int value);
void fc_set_music_volume(int value);
int fc_effects_volume(void);
int fc_music_volume(void);

#endif
