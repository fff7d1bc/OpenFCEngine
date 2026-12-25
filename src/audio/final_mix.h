/* The mixer produces 44.1 kHz stereo. Keep source playback cursors on the
   device clock even when we delay the audible signal to tame an attack. */
#ifndef FC_FINAL_MIX_H
#define FC_FINAL_MIX_H
#include <math.h>
#include <stdint.h>

enum { FC_PEAK_FRAMES = 64 };  /* 1.45 ms at the mixer rate */

typedef struct { float left, right; } FcStereo;
typedef struct {
    FcStereo delay[FC_PEAK_FRAMES];
    float gains[FC_PEAK_FRAMES];
    double sum;
    float gain;
    unsigned next;
} FcPeakLimiter;

static inline void fc_peak_reset(FcPeakLimiter *p){
    *p=(FcPeakLimiter){.sum=FC_PEAK_FRAMES,.gain=1};
    for(unsigned i=0;i<FC_PEAK_FRAMES;i++)p->gains[i]=1;
}

/* A single envelope preserves the direction of a sound. A peak lowers
   the target immediately. Recover at about 6 dB per 48 ms. Average the
   next 64 targets to fade down *before* a peak instead of flattening
   the first loud cycle. Even if every step is a release, gain can grow
   by at most (1 + 1/3072)^64 < 1.022 between input and output. A 0.975
   ceiling therefore leaves room for the whole attack. */
static inline FcStereo fc_peak_push(FcPeakLimiter *p,FcStereo in){
    float peak=fmaxf(fabsf(in.left),fabsf(in.right));
    float target=peak>0.975f ? 0.975f/peak : 1.0f;
    p->gain=fminf(target,p->gain+p->gain/3072.0f);
    unsigned i=p->next;
    FcStereo out=p->delay[i];
    p->delay[i]=in;
    p->sum+=(double)p->gain-p->gains[i];
    p->gains[i]=p->gain;
    p->next=(i+1)%FC_PEAK_FRAMES;
    float gain=(float)(p->sum/FC_PEAK_FRAMES);
    return (FcStereo){out.left*gain,out.right*gain};
}

static inline int16_t fc_sample_s16(float sample){
    float v=sample*32767.0f;
    return (int16_t)(v>32767.0f ? 32767 : v< -32768.0f ? -32768 : v);
}

/* A null limiter preserves the original conversion including truncation. */
static inline void fc_stereo_output(FcPeakLimiter *p,const float *mix,
                                     float master,int16_t *out,int frames){
    for(int i=0;i<frames;i++,mix+=2,out+=2){
        FcStereo s={mix[0]*master,mix[1]*master};
        if(p)s=fc_peak_push(p,s);
        out[0]=fc_sample_s16(s.left);
        out[1]=fc_sample_s16(s.right);
    }
}
#endif
