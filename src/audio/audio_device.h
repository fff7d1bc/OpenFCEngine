#ifndef FC_AUDIO_DEVICE_H
#define FC_AUDIO_DEVICE_H

#include <stdint.h>

/* The software mixer fills interleaved stereo, signed 16-bit samples. */
typedef void (*FcAudioMixer)(void *user,uint8_t *pcm,int bytes);
typedef struct {
    int frames, longest_ms, late_callbacks;
} FcAudioStats;

int fc_audio_device_open(int rate,FcAudioMixer mixer,int measure);
void fc_audio_device_close(void);
FcAudioStats fc_audio_device_stats(void);
int fc_audio_begin_movie(int rate);

/* End the player session after the last movie and replay bookkeeping. */
void fc_audio_shutdown(void);

#endif
