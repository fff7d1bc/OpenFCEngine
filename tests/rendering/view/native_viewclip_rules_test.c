/* Independent projected intersection checks. No guest or renderer. */
#include <stdint.h>
int fc_clip_packed_line(void *first,void *second,uint8_t split);
#include <assert.h>
#include <fenv.h>
#include <stdio.h>
#include <string.h>

typedef struct { int16_t x,y; } FcClipPoint;
_Static_assert(sizeof(FcClipPoint)==4,"packed projected point");
typedef struct {
    double left;
    float slope,right,top,bottom;
} ViewClipCrossings;
ViewClipCrossings fc_check_crossings(int32_t x,int32_t y,int32_t dx,int32_t dy,int single);

static int coordinate(uint32_t *state) {
    *state=*state*1664525u+1013904223u;
    return (int)(*state>>16)-32768;
}
static void same_float(float actual,float expected) {
    assert(!memcmp(&actual,&expected,sizeof actual));
}
static void same_double(double actual,double expected) {
    assert(!memcmp(&actual,&expected,sizeof actual));
}

/* Compute explicit per-operation rounding at the same precision as
   each PC control word, using the opposite direction for the slope. */
static ViewClipCrossings clip(int x,int y,int x2,int y2,int single) {
    int dx=x2-x,dy=y2-y;
    assert(dx && dy);
    ViewClipCrossings v=fc_check_crossings(x,y,-dx,-dy,single);
    volatile float m=(float)((double)dy/dx);
    same_float(v.slope,m);
    if (single) {
        volatile float delta=m*x;
        volatile float intercept=y-delta;
        volatile float full=m*2559.f;
        volatile float bottom=1919.f-intercept;
        same_double(v.left,intercept);
        same_float(v.top,-intercept/m);
        same_float(v.right,intercept+full);
        same_float(v.bottom,bottom/m);
    } else {
        volatile double delta=(double)m*x;
        volatile double intercept=y-delta;
        volatile double full=(double)m*2559.;
        volatile double bottom=1919.-intercept;
        same_double(v.left,intercept);
        same_float(v.top,(float)(-intercept/m));
        same_float(v.right,(float)(intercept+full));
        same_float(v.bottom,(float)(bottom/m));
    }
    return v;
}

static void packed_endpoints(void) {
    unsigned char left[6],right[6];
    for (unsigned split=0;split<2;++split) {
        FcClipPoint a={-4,120},b={2690,120};
        memset(left,0x99,sizeof left);
        memset(right,0x55,sizeof right);
        memcpy(left+1,&a,sizeof a);
        memcpy(right+1,&b,sizeof b);
        assert(fc_clip_packed_line(left+1,right+1,split));
        memcpy(&a,left+1,sizeof a);
        memcpy(&b,right+1,sizeof b);
        assert(a.x==0 && b.x==(split?1279:2559) && a.y==120 && b.y==120);
        assert(left[0]==0x99 && left[5]==0x99 && right[0]==0x55 && right[5]==0x55);
        a=(FcClipPoint){20,-60};
        b=(FcClipPoint){20,2300};
        assert(fc_clip_packed_line(&a,&b,split) && a.y==0 && b.y==1919);
        a=(FcClipPoint){-200,400};
        b=(FcClipPoint){400,-200};
        assert(fc_clip_packed_line(&a,&b,split));
        assert(a.x==0 && a.y==200 && b.x==200 && b.y==0);
        a=(FcClipPoint){-1,-1};
        b=(FcClipPoint){-2,600};
        assert(!fc_clip_packed_line(&a,&b,split));
    }
}

int main(void) {
    packed_endpoints();
    int mode=fegetround();
    for (int single=0;single<=1;single++) {
        ViewClipCrossings split=clip(500,1400,1864,36,single);
        assert(split.top==1900.f && split.right==-659.f);
        assert((int)clip(-121,606,484,646,single).left==(single?614:613));
        assert((int)clip(-536,2388,1290,1226,single).bottom==(single?200:201));
        (void)clip(-32768,32767,32767,-32768,single);
        (void)clip(-32768,1111,32767,1112,single);
        (void)clip(1279,5,1280,32767,single);
        (void)clip(-32768,-32768,-32767,32767,single);
        (void)clip(0,0,1,-1,single);
    }
    uint32_t state=0x5bc24;
    unsigned different=0;
    for (unsigned i=0;i<131072;i++) {
        int x=coordinate(&state);
        int y=coordinate(&state);
        int x2=coordinate(&state);
        int y2=coordinate(&state);
        if (x==x2) x2=~x;
        if (y==y2) y2=~y;
        ViewClipCrossings normal=clip(x,y,x2,y2,0);
        ViewClipCrossings single=clip(x,y,x2,y2,1);
        different+=(normal.left!=single.left);
    }
    assert(different>120000);
    assert(fegetround()==mode);
    puts("131072 binary64 and 131072 binary32 line projections");
    return 0;
}
