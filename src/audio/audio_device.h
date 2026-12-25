#ifndef FC_AUDIO_DEVICE_H
#define FC_AUDIO_DEVICE_H

#include <stdint.h>

/* Interleaved signed 16-bit stereo. A single device request may need
   several calls. first_frame is the output offset in that request. */
typedef void (*FcAudioMixer)(int first_frame,uint8_t *pcm,int bytes);
typedef struct {
    int frames, longest_ms, late_callbacks;
} FcAudioStats;

int fc_audio_device_open(int rate,FcAudioMixer mixer,int measure);
void fc_audio_device_close(void);
void fc_audio_peak_control(int enabled);
void fc_audio_speech_level(int percent);
void fc_audio_speech_buffer(uint32_t buffer);
void fc_audio_pack(const float *mix,float gain,int16_t *pcm,int frames);
FcAudioStats fc_audio_device_stats(void);
int fc_audio_begin_movie(int rate);

/* End the player session after the last movie and replay bookkeeping. */
void fc_audio_shutdown(void);

#endif
