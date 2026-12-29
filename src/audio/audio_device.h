#ifndef FC_AUDIO_DEVICE_H
#define FC_AUDIO_DEVICE_H

#include <stdint.h>

/* Called while the output is locked. The result is the number of
   complete stereo frames read from the movie converter. */
typedef unsigned (*FcAudioRequest)(int bytes,int playing_movie);
int fc_audio_device_open(int rate,FcAudioRequest request,int measure);
void fc_audio_device_close(void);
int fc_audio_submit(const int16_t *pcm,int bytes);
int fc_movie_audio_read(int16_t *pcm,int bytes);

/* A successful open returns the hardware period, or zero when unknown. */
int fc_audio_begin_movie(int rate,double *period_seconds);

#endif
