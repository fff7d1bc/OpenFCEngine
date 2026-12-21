/* Interpolate the game's PCM at the existing DirectSound cursor. Every
   stock source runs below the 44.1 kHz mix rate. No delay line or extra
   cursor advancement: reads are centered on the current source time. */
#ifndef FC_RESAMPLE_H
#define FC_RESAMPLE_H
#include <math.h>
#include <stdint.h>
#include <string.h>

enum { FC_HALF=24, FC_TAPS=2*FC_HALF, FC_PHASES=1024 };
static float fc_weights[FC_PHASES][FC_TAPS];

/* Run once before starting the audio device. A Blackman-windowed sinc
   keeps the original passband and suppresses copies above source Nyquist.
   Normalize every fractional position to retain the same DC gain. */
static void fc_filter_init(void) {
    const double pi=3.14159265358979323846;
    for(unsigned p=1;p<FC_PHASES;p++){
        double sum=0,coeff[FC_TAPS];
        for(int i=0;i<FC_TAPS;i++){
            double x=pi*(i-(FC_HALF-1)-(double)p/FC_PHASES);
            double w=0.42+0.5*cos(x/FC_HALF)+0.08*cos(2*x/FC_HALF);
            coeff[i]=(sin(x)/x)*w;
            sum+=coeff[i];
        }
        for(int i=0;i<FC_TAPS;i++)fc_weights[p][i]=(float)(coeff[i]/sum);
    }
}

typedef struct {
    const uint8_t *data;
    uint32_t frames;
    int block,bits,loop;
} fc_pcm;

/* The streaming buffers are circular. Finite sounds extend their endpoints
   for interpolation only. Never read the start of a one-shot at its tail. */
static inline uint32_t fc_source_index(const fc_pcm *pcm,int64_t index){
    if(index>=0 && index<pcm->frames)return (uint32_t)index;
    if(!pcm->loop)return index<0?0:pcm->frames-1;
    index%=pcm->frames;
    return (uint32_t)(index<0?index+pcm->frames:index);
}
static inline float fc_raw_sample(const uint8_t *p,int bits){
    if(bits==8)return ((int)*p-128)*(1.0f/128);
    int16_t v;
    memcpy(&v,p,sizeof v);
    return v*(1.0f/32768);
}
static inline float fc_interpolate(const fc_pcm *pcm,uint32_t at,double frac,int ch){
    const uint8_t *base=pcm->data+ch*(pcm->bits/8);
    unsigned phase=(unsigned)(frac*FC_PHASES+0.5);
    if(phase==0 || phase==FC_PHASES){
        if(phase)at=fc_source_index(pcm,(int64_t)at+1);
        return fc_raw_sample(base+(size_t)at*pcm->block,pcm->bits);
    }
    const float *weights=fc_weights[phase];
    int64_t start=(int64_t)at-(FC_HALF-1);
    float sum=0;
    if(start>=0 && start+FC_TAPS<=pcm->frames){
        /* No per-tap wrapping or format decisions in the common cases. */
        const uint8_t *p=base+(size_t)start*pcm->block;
        if(pcm->bits==8){
            for(int i=0;i<FC_TAPS;i++)sum+=weights[i]*fc_raw_sample(p+(size_t)i*pcm->block,8);
        }else{
            for(int i=0;i<FC_TAPS;i++)sum+=weights[i]*fc_raw_sample(p+(size_t)i*pcm->block,16);
        }
    }else{
        for(int i=0;i<FC_TAPS;i++){
            size_t index=fc_source_index(pcm,start+i);
            sum+=weights[i]*fc_raw_sample(base+index*pcm->block,pcm->bits);
        }
    }
    return sum;
}
#endif
