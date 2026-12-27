#ifndef FC_MIXER_H
#define FC_MIXER_H
#include <stdint.h>

/* A voice owns one buffer. Duplicates share the sample bytes but advance
   independently. Zero denotes an empty slot in the PC sample catalogue. */
typedef uint32_t FcAudioBuffer;

int fc_mixer_open(void);
FcAudioBuffer fc_pcm_create(uint32_t bytes,unsigned channels,unsigned bits,unsigned rate);
FcAudioBuffer fc_pcm_duplicate(FcAudioBuffer original);
void fc_pcm_release(FcAudioBuffer buffer);
int fc_pcm_upload(FcAudioBuffer buffer,uint32_t offset,const void *samples,uint32_t bytes);
int fc_pcm_rewind(FcAudioBuffer buffer);
int fc_pcm_play(FcAudioBuffer buffer,int loop);
void fc_pcm_stop(FcAudioBuffer buffer);
int fc_pcm_levels(FcAudioBuffer buffer,uint32_t gain,uint32_t pan);
int fc_pcm_cursor(FcAudioBuffer buffer,uint32_t *position);

/* The game scales a signed level to hundredths of a decibel. Keep the
   32-bit multiplication wrap and both divisions toward zero. */
static inline int fc_sample_db(uint32_t value,int pan){
    int scaled=(int32_t)(value*(pan?20000u:10000u))/127;
    int db=(scaled-10000)/6;
    int ceiling=pan?10000:0;
    return db< -10000?-10000:db>ceiling?ceiling:db;
}
#endif
