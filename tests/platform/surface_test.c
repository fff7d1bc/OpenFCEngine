/* Check clipped transfers against an immutable source, including copies
   between overlapping regions of a single padded surface. */
#include "platform/surface.h"
#include "platform/software_modes.h"
#include <assert.h>
#include <limits.h>
#include <string.h>

enum { WIDTH=7, HEIGHT=5, PITCH=18, BYTES=HEIGHT*PITCH };

static void transfer(int x,int y,int left,int top,int width,int height,int same) {
    uint8_t input[BYTES],output[BYTES],expected[BYTES];
    for (unsigned i=0;i<BYTES;i++) input[i]=(uint8_t)(2*i+1);
    memset(output,0x55,BYTES);
    if (same) memcpy(output,input,BYTES);
    memcpy(expected,output,BYTES);
    for (int j=0;j<HEIGHT;j++) for (int i=0;i<WIDTH;i++) {
        int64_t u=(int64_t)i-x,v=(int64_t)j-y;
        int64_t a=left+u,b=top+v;
        if (u>=0 && v>=0 && u<width && v<height && a>=0 && b>=0 && a<WIDTH && b<HEIGHT)
            memcpy(expected+j*PITCH+2*i,input+b*PITCH+2*a,2);
    }
    FcSurface from={input,WIDTH,HEIGHT,PITCH},to={output,WIDTH,HEIGHT,PITCH};
    fc_surface_copy(&to,x,y,same?&to:&from,(FcSurfaceRect){left,top,width,height});
    assert(!memcmp(output,expected,BYTES));
}

int main(void) {
    assert(!fc_surface_pitch(-1) && !fc_surface_pitch(0) && !fc_surface_pitch(INT_MAX));
    assert(!fc_surface_size(8193,1) && !fc_surface_size(1,8193));
    assert(!fc_surface_size(16,INT_MIN) && !fc_surface_size(1,0));
    assert(fc_surface_size(8192,8192)==134217728);
    for (int w=1;w<=8192;w++) {
        assert(fc_surface_pitch(w)==4*((w+1)/2));
        assert(fc_surface_size(w,9)==36u*((w+1)/2));
    }

    uint8_t pixels[BYTES+2];
    FcSurface dst={pixels+1,WIDTH,HEIGHT,PITCH};
    for (unsigned pass=0;pass<2;pass++) {
        uint16_t color=pass?0xb7e5:0;
        memset(pixels,0x3c,sizeof pixels);
        fc_surface_fill(&dst,color);
        for (int y=0;y<HEIGHT;y++) {
            for (int x=0;x<WIDTH;x++)
                assert(!memcmp(dst.pixels+y*PITCH+2*x,&color,2));
            for (int i=2*WIDTH;i<PITCH;i++) assert(dst.pixels[y*PITCH+i]==0x3c);
        }
        assert(pixels[0]==0x3c && pixels[BYTES+1]==0x3c);
    }
    for (int same=0;same<=1;same++) {
        for (int y=-6;y<=6;y++) for (int x=-8;x<=8;x++)
            for (int j=-1;j<3;j++) for (int i=-1;i<4;i++) {
                transfer(x,y,i,j,WIDTH,HEIGHT,same);
                transfer(x,y,i,j,3,2,same);
                transfer(x,y,i,j,INT_MAX,INT_MAX,same);
            }
        transfer(INT_MIN,0,0,0,INT_MAX,1,same);
        transfer(0,0,INT_MIN,INT_MAX,INT_MAX,INT_MAX,same);
        transfer(0,0,1,1,-1,2,same);
        transfer(0,INT_MAX,0,0,1,1,same);
    }

    assert(fc_software_has_800(1920,1080) && fc_software_has_800(640,480));
    assert(fc_software_has_800(0,0) && fc_software_has_800(4096,2160));
    assert(!fc_software_has_800(1280,854) && !fc_software_has_800(1728,1117));
    for (unsigned request=0;request<11;request++) {
        assert(fc_software_resolution(request,0)==4);
        assert(fc_software_resolution(request,1)==(request<=4?4u:5u));
    }
    return 0;
}
