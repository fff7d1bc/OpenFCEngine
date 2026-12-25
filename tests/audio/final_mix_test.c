/* Synthetic game output. No audio device or installed files. */
#include "audio/final_mix.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_attack(void){
    FcPeakLimiter p;
    fc_peak_reset(&p);
    for(unsigned i=0;i<FC_PEAK_FRAMES;i++){
        FcStereo out=fc_peak_push(&p,(FcStereo){0.25f,-0.125f});
        assert(!out.left && !out.right);
    }
    float last=1;
    for(int i=0;i<FC_PEAK_FRAMES;i++){
        FcStereo out=fc_peak_push(&p,i==0?(FcStereo){6,-1.5f}:(FcStereo){0,0});
        float gain=out.left*4;
        assert(out.left==-2*out.right);
        assert(gain<=last && last-gain<=1.0f/FC_PEAK_FRAMES);
        last=gain;
    }
    FcStereo loud=fc_peak_push(&p,(FcStereo){0,0});
    assert(loud.left>0.95f && loud.left<1 && loud.left==-4*loud.right);
    /* A reset drops the old tail as well as the old attenuation. */
    fc_peak_push(&p,(FcStereo){-14,0});
    fc_peak_reset(&p);
    for(int i=0;i<FC_PEAK_FRAMES;i++){
        FcStereo s=fc_peak_push(&p,(FcStereo){0,-0.2f});
        assert(!s.left && !s.right);
    }
    assert(fc_peak_push(&p,(FcStereo){0}).right==-0.2f);
}

int main(void){
    check_attack();
    enum { FRAMES=19500 };
    static float block[2*FRAMES];
    static int16_t one[2*FRAMES],pieces[2*FRAMES],original[2*FRAMES];
    for(int f=0;f<FRAMES;f++){
        block[2*f]=f<250 ? 0.4f : f<1200 ? 11.0f : f<2000 ? -7.0f : 0.235f;
        block[2*f+1]=f<900 ? -0.5f : f<1600 ? 13 : f<2080 ? -8 : -0.45f;
    }
    FcPeakLimiter p;
    fc_peak_reset(&p);
    fc_stereo_output(NULL,block,0.5f,original,FRAMES);
    assert(original[500]==32767 && original[4001]==-32768);
    fc_stereo_output(&p,block,0.5f,one,FRAMES);
    fc_peak_reset(&p);
    for(int f=0;f<FRAMES;){
        int n=(f%197)+1;
        if(n>FRAMES-f)n=FRAMES-f;
        fc_stereo_output(&p,block+2*f,0.5f,pieces+2*f,n);
        f+=n;
    }
    assert(!memcmp(one,pieces,sizeof one));
    fc_peak_reset(&p);
    for(int i=0;i<2*FRAMES;i+=2){
        FcStereo s=fc_peak_push(&p,(FcStereo){block[i]*0.5f,block[i+1]*0.5f});
        assert(fabsf(s.left)<1 && fabsf(s.right)<1);
        assert(fc_sample_s16(s.left)==one[i] && fc_sample_s16(s.right)==one[i+1]);
        if(i>=2*FC_PEAK_FRAMES && (i<2*250 || i>2*12000)){
            assert(one[i]==original[i-2*FC_PEAK_FRAMES]);
            assert(one[i+1]==original[i+1-2*FC_PEAK_FRAMES]);
        }
    }
    assert(p.gain==1 && p.sum==FC_PEAK_FRAMES);
    puts("Linked stereo peak control, delay, recovery, reset and block boundaries PASS");
}
