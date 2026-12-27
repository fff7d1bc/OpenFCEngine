/* Synthetic, offline PCM checks. */
#include "audio/resample.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if(!(expr)){ \
    fprintf(stderr,"resample failure at line %d: %s\n",__LINE__,#expr); \
    exit(EXIT_FAILURE); \
} } while(0)

static void check_dc_and_channels(void){
    uint8_t sample[]={0,255};
    fc_pcm stereo={sample,1,2,8,0};
    /* Deliberately unaligned 16-bit stereo with a padding byte per frame. */
    uint8_t packed[1+5*80];
    memset(packed,0x55,sizeof packed);
    for(int i=0;i<80;i++){
        int16_t pair[]={-24576,8192};
        memcpy(packed+1+5*i,pair,sizeof pair);
    }
    fc_pcm wide={packed+1,80,5,16,0};
    for(int loop=0;loop<=1;loop++){
        stereo.loop=wide.loop=loop;
        for(int p=0;p<FC_PHASES;p++){
            double f=(double)p/FC_PHASES;
            CHECK(fabs(fc_interpolate(&stereo,0,f,0)+1.0)<2e-6);
            CHECK(fabs(fc_interpolate(&stereo,0,f,1)-127.0/128)<2e-6);
            CHECK(fabs(fc_interpolate(&wide,40,f,0)+0.75)<2e-6);
            CHECK(fabs(fc_interpolate(&wide,40,f,1)-0.25)<2e-6);
        }
    }
}

static void check_boundaries(void){
    /* Compare a three-frame buffer to explicit padding long enough for every
       tap. Short loops must wrap repeatedly on both sides of the cursor. */
    uint8_t tiny[]={128,4,128,112,128,235};
    uint8_t extended[2*(2*FC_TAPS+3)];
    fc_pcm small={tiny,3,2,8,0}, full={extended,2*FC_TAPS+3,2,8,0};
    double phases[]={0,0.125,0.5,0.96,nextafter(1.0,0.0)};
    for(int loop=0;loop<=1;loop++){
        small.loop=loop;
        for(int i=-FC_TAPS;i<3+FC_TAPS;i++){
            int j=loop?(i%3+3)%3:(i<0?0:i>2?2:i);
            memcpy(extended+2*(i+FC_TAPS),tiny+2*j,2);
        }
        for(unsigned i=0;i<3;i++){
            for(size_t p=0;p<sizeof phases/sizeof phases[0];p++){
                CHECK(fc_interpolate(&small,i,phases[p],0)==0);
                CHECK(fabs(fc_interpolate(&small,i,phases[p],1)-
                           fc_interpolate(&full,i+FC_TAPS,phases[p],1))<2e-6);
            }
        }
        CHECK(fc_interpolate(&small,2,nextafter(1.0,0.0),1)==
              fc_interpolate(&small,loop?0:2,0,1));
    }
}

static void check_tone(unsigned rate,int bits){
    /* Each stock rate is divisible by five. One second of a 2/5-rate
       tone and its 3/5-rate image span integer cycles at the output.
       Projection onto the original phase also detects a shifted cursor. */
    enum { OUT=44100, FRAMES=100 };
    const double tau=6.2831853071795864769, gain=0.6;
    int16_t signed_pcm[FRAMES];
    uint8_t unsigned_pcm[FRAMES];
    for(unsigned i=0;i<FRAMES;i++){
        double input=gain*sin(tau*2*(i%5)/5);
        signed_pcm[i]=(int16_t)lround(input*32768);
        unsigned_pcm[i]=(uint8_t)(128+lround(input*128));
    }
    fc_pcm sound={bits==8?unsigned_pcm:(const uint8_t *)signed_pcm,FRAMES,bits/8,bits,1};
    double pass=0,quadrature=0,image_sin=0,image_cos=0,error=0,held_error=0;
    for(unsigned i=0;i<OUT;i++){
        unsigned index=i*rate;
        unsigned at=index/OUT%FRAMES;
        double frac=(double)(index%OUT)/OUT;
        double angle=tau*(index%(5*OUT))/(5*OUT);
        double expected=gain*sin(2*angle);
        double held=fc_interpolate(&sound,at,0,0);
        double out=fc_interpolate(&sound,at,frac,0);
        pass+=out*sin(2*angle);
        quadrature+=out*cos(2*angle);
        image_sin+=out*sin(3*angle);
        image_cos+=out*cos(3*angle);
        error+=(out-expected)*(out-expected);
        held_error+=(held-expected)*(held-expected);
    }
    double image=hypot(image_sin,image_cos)/pass;
    CHECK(fabs(2*pass/OUT-gain)<0.004);
    CHECK(fabs(2*quadrature/OUT)<0.0001);
    CHECK(image<0.001);
    CHECK(error<held_error*0.0001);
    printf("%u Hz %d-bit, gain %.6f, image relative to tone %.8f\n",rate,bits,2*pass/OUT,image);
}

int main(void){
    fc_filter_init();
    check_dc_and_channels();
    check_boundaries();
    check_tone(11025,8);
    check_tone(14260,8);
    check_tone(22050,8);
    check_tone(22050,16);
    puts("PASS resampling, channels, finite edges, short loops, phase and imaging");
    return 0;
}
