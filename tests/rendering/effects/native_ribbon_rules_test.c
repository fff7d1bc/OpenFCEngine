/* Ribbon rules without guest memory. The PC fixtures check field access,
   child calls, register values and continuations separately. */
#include "rendering/effects/native_ribbon.h"
#include <assert.h>

#define COUNT(a) (sizeof (a)/sizeof (a)[0])

static void methods(void) {
    const enum FcRibbonAction expected[]={
        FC_RIBBON_START,FC_RIBBON_IGNORE,FC_RIBBON_RELAY,FC_RIBBON_RELAY,
        FC_RIBBON_RELAY,FC_RIBBON_RELAY,FC_RIBBON_ACCEPT,FC_RIBBON_STOP,
        FC_RIBBON_MARK,FC_RIBBON_IGNORE,FC_RIBBON_RELEASE
    };
    for (unsigned i=0;i<COUNT(expected);++i) assert(fc_ribbon_action(i)==expected[i]);
    for (unsigned i=11;i<256;++i) assert(fc_ribbon_action(i)==FC_RIBBON_RELAY);
    assert(fc_ribbon_action(0x10007)==FC_RIBBON_RELAY);
    assert(fc_ribbon_action(UINT32_MAX)==FC_RIBBON_RELAY);

    assert(FC_RIBBON_DRAIN==0x2001);
    for (unsigned flags=0;flags<=UINT16_MAX;++flags) {
        FcRibbonStop stop=fc_ribbon_stop(fc_ribbon_action(7),flags);
        FcRibbonStop mark=fc_ribbon_stop(fc_ribbon_action(8),flags);
        assert(stop.acknowledge && stop.remove==!!(flags&0x4000));
        assert(!mark.acknowledge && !mark.remove);
    }
}

static void pools(void) {
    const uint32_t counts[]={0,1,2,40,0x7fffffff,0x80000000u,0x80000001u,UINT32_MAX};
    for (unsigned i=0;i<COUNT(counts);i++) {
        uint32_t n=counts[i];
        FcRibbonPool pool=fc_ribbon_pool(n,48);
        assert(pool.bytes==(uint32_t)((uint64_t)n*48));
        assert(pool.links==(n>1 && n<=0x80000000u?n-1:0));
    }
}

static void sprites(void) {
    for (int radius=INT16_MIN;radius<=INT16_MAX;++radius) {
        uint32_t width=(uint32_t)(radius*32);
        assert(fc_ribbon_sprite_action(width,true)==FC_RIBBON_UPDATE_SPRITE);
        assert(fc_ribbon_sprite_action(width,false)==
               (radius>40?FC_RIBBON_RETRY_SPRITE:FC_RIBBON_WAIT));
    }
    assert(fc_ribbon_sprite_action(1281,false)==FC_RIBBON_RETRY_SPRITE);
    for (int frames=0;frames<=UINT8_MAX;frames++) {
        assert(fc_ribbon_template_duration(frames,-1)==(uint32_t)-frames);
        assert(fc_ribbon_template_duration(frames,75)==(uint32_t)frames*75);
    }
}

/* Floor the signed product, including negative values between -1 and 0. */
static void jitter(void) {
    const int16_t strengths[]={INT16_MIN,-4096,-257,-1,0,1,19,4096,INT16_MAX};
    for (int sample=-2048;sample<=2047;++sample)
    for (unsigned i=0;i<COUNT(strengths);i++) {
        uint32_t draw=(uint32_t)sample<<20;
        int n=sample*strengths[i];
        uint32_t expected=(uint32_t)(n/4096-(n%4096<0));
        assert(fc_ribbon_jitter(draw,strengths[i])==expected);
        assert(fc_ribbon_jitter(draw|0xfffff,strengths[i])==expected);
    }
}

/* Interpret a wrapped 32-bit product as signed. Round down by dividing
   and correcting for a negative remainder. */
static int64_t signed_word(uint32_t value) {
    return value<=INT32_MAX?(int64_t)value:(int64_t)value-INT64_C(4294967296);
}
static int32_t rounded(int64_t product,int divisor) {
    int64_t n=signed_word((uint32_t)product);
    return (int32_t)(n/divisor-(n%divisor<0));
}

static void spacing(void) {
    const int16_t gaps[]={INT16_MIN,-1,0,1,16,INT16_MAX};
    for (int low=INT16_MIN;low<=INT16_MAX;low++)
    for (unsigned i=0;i<COUNT(gaps);i++) {
        uint32_t distance=0x9a7f0000u|(uint16_t)low;
        uint32_t spacing=0x13570000u|(uint16_t)gaps[i];
        FcRibbonSpacing step=fc_ribbon_spacing(distance,spacing);
        assert(step.take==(low>=gaps[i]));
        assert(step.remaining==(step.take?distance-spacing:distance));
    }
    /* A failed take still spends the gap. A later attempt can succeed. */
    FcRibbonSpacing first=fc_ribbon_spacing(10,0x45670005u);
    assert(first.take && first.remaining==0xba990005u);
    FcRibbonSpacing second=fc_ribbon_spacing(first.remaining,5);
    assert(second.take && second.remaining==0xba990000u);
    assert(!fc_ribbon_spacing(second.remaining,5).take);
}

static void clocks(void) {
    const int8_t counts[]={INT8_MIN,-1,0,1,4,INT8_MAX};
    for (int n=INT8_MIN;n<=INT8_MAX;n++) {
        FcRibbonCountdown life=fc_ribbon_countdown(n);
        assert(life.decrement==(n>0) && life.mark==(n==1));
        assert(life.remaining==(n>0?n-1:n));
        for (int current=0;current<=UINT8_MAX;current++)
        for (unsigned i=0;i<COUNT(counts);i++) {
            FcRibbonFrame frame=fc_ribbon_frame(current,n,counts[i]);
            int next=current<127?current+1:current-255;
            assert(frame.advanced==next && frame.end==n+counts[i]);
            assert(frame.wrap==(next>=n+counts[i]));
        }
    }
}

static void colors(void) {
    const int32_t increments[]={INT32_MIN,-300,-1,0,1,128,300,INT32_MAX};
    for (int a=0;a<=UINT8_MAX;a++) {
        assert(fc_ribbon_tint_target(a)==(a<2?FC_RIBBON_TO_NEXT:
                                           a==2?FC_RIBBON_TO_BLACK:FC_RIBBON_FADED));
        for (int b=0;b<=UINT8_MAX;b++) {
            assert(fc_ribbon_expired(a,b)==(a+b==6));
            for (unsigned i=0;i<COUNT(increments);i++) {
                int32_t delta=increments[i];
                FcRibbonColor step=fc_ribbon_color(a,(uint32_t)delta,b);
                int64_t sum=signed_word((uint32_t)((int64_t)a+delta));
                bool pending=(delta>0 && sum<b) || (delta<0 && sum>b);
                assert(step.pending==pending && step.sum==(uint32_t)sum);
                assert(step.value==(!delta?a:pending?(uint8_t)sum:b));
            }
        }
    }
    const int16_t times[]={INT16_MIN,0,1,15,16,17,75,INT16_MAX};
    for (unsigned i=0;i<COUNT(times);i++) {
        int32_t time=times[i];
        FcRibbonFade fade=fc_ribbon_fade(201,7,time);
        int32_t total=time<16?0:-194*4096;
        assert(fade.scaled==(uint32_t)total);
        assert(fade.rate==(time?(uint32_t)(total/time):0));
        assert(fade.remainder==(time?(uint32_t)(total%time):0));
    }
}

static void motion(void) {
    const int16_t rates[]={INT16_MIN,-4096,-257,-1,0,1,257,4096,INT16_MAX};
    const uint32_t times[]={0,1,16,4095,65535,65536,98301,0xffff0000u,UINT32_MAX};
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        assert(fc_ribbon_motion_flags(flags,0,0,0)==flags);
        assert(fc_ribbon_motion_flags(flags,-1,0,0)==(flags|0x8000));
        assert(fc_ribbon_motion_flags(flags,0,1,0)==(flags|0x8000));
        assert(fc_ribbon_motion_flags(flags,0,0,INT16_MIN)==(flags|0x8000));
    }
    for (unsigned i=0;i<COUNT(rates);i++) {
        int rate=rates[i];
        for (int speed=INT16_MIN;speed<=INT16_MAX;speed++) {
            int after=speed-rounded(speed*rate,4096);
            assert(fc_ribbon_damp(speed,rate)==(uint16_t)after);
        }
        for (unsigned j=0;j<COUNT(times);j++) {
            uint32_t time=times[j];
            int16_t width_time=(int16_t)time;
            int width=width_time?rate*4096/width_time:0;
            assert(fc_ribbon_width(rate,width_time)==(uint32_t)width);
            int32_t distance=rounded((int64_t)time*rate,4096);
            for (unsigned k=0;k<COUNT(rates);k++) {
                FcRibbonTravel travel=fc_ribbon_travel(time,rate,rates[k]);
                assert(travel.distance==(uint32_t)distance && travel.swept==(distance>rates[k]));
            }
            int64_t frames=(int64_t)time*rate,world=frames*16;
            assert(fc_ribbon_tint_step(rate,time)==(uint32_t)rounded(frames,256));
            assert(fc_ribbon_accumulate(rate,time*16)==(uint32_t)rounded(world,4096));
            assert(fc_ribbon_position(0x7fffffffu,rate,time*16)==
                   0x7fffffffu+(uint32_t)rounded(world,256));
        }
    }
}

static int signed_half(int value) {
    int half=(uint16_t)value;
    return half<32768?half:half-65536;
}

static void projection(void) {
    const uint32_t values[]={0,1,15,16,17,0x7fffffffu,0x80000000u,0x8000000fu,0xfffffff0u,UINT32_MAX};
    for (unsigned i=0;i<COUNT(values);i++)
    for (unsigned j=0;j<COUNT(values);j++) {
        int64_t delta=(int64_t)values[i]-values[j];
        assert(fc_ribbon_packed(values[i],values[j])==(uint32_t)rounded(delta,16));
    }

    /* A halfword subtraction wraps before normalization. The depth
       average keeps its full range through the bias, then wraps. */
    const int16_t endpoints[]={INT16_MIN,INT16_MIN+1,-1,0,1,INT16_MAX};
    for (int first=INT16_MIN;first<=INT16_MAX;first++)
    for (unsigned j=0;j<COUNT(endpoints);j++) {
        int second=endpoints[j];
        FcRibbonNormal normal=fc_ribbon_normal(first,second,second,first/2);
        assert(normal.x==signed_half(first/2-second));
        assert(normal.y==signed_half(first-second));
        int sum=first+second;
        int biased=sum/2-(sum%2<0)-256;
        uint32_t depth=fc_ribbon_depth(first,second);
        assert(depth==(uint32_t)biased);
        assert(fc_ribbon_packet_depth(depth)==(uint32_t)signed_half(biased));
    }
}

static void faces(void) {
    const int sides[][4]={{1,-1,-1,1},{1,0,0,1},{0,-1,-1,0}};
    const enum FcRibbonFace face[]={FC_RIBBON_FULL,FC_RIBBON_POSITIVE,FC_RIBBON_NEGATIVE};
    for (unsigned i=0;i<COUNT(face);i++)
    for (unsigned j=0;j<4;j++) assert(fc_ribbon_side(face[i],j)==sides[i][j]);
    for (int v=INT16_MIN;v<=INT16_MAX;v++) {
        assert(fc_ribbon_visible_x(v)==(v<2560));
        assert(fc_ribbon_visible_y(v)==(v<1920));
    }
    for (unsigned a=0;a<=UINT8_MAX;a++)
    for (unsigned b=0;b<=UINT8_MAX;b++) {
        bool horizontal=(a&64) || (b&64),vertical=(a&128) || (b&128);
        bool clear=!(a%64) && !(b%64);
        assert(fc_ribbon_clip(a|b)==(horizontal && vertical && clear));
    }
}

static void materials(void) {
    assert(FC_RIBBON_PRIMARY==0 && FC_RIBBON_SECONDARY==1);
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        bool split=flags&4;
        assert(fc_ribbon_material(flags,-1)==(split?FC_RIBBON_UNTEXTURED:FC_RIBBON_ANIMATED));
        assert(fc_ribbon_material(flags,1)==(split?FC_RIBBON_UNTEXTURED:FC_RIBBON_SECONDARY));
    }
    for (int key=INT8_MIN;key<=INT8_MAX;key++) {
        enum FcRibbonMaterial expected=key<0?FC_RIBBON_ANIMATED:
                                         key==1?FC_RIBBON_SECONDARY:FC_RIBBON_PRIMARY;
        assert(fc_ribbon_material(0x2000,key)==expected);
        assert(fc_ribbon_material(0x2004,key)==FC_RIBBON_UNTEXTURED);
    }
    for (unsigned start=0;start<=UINT8_MAX;start++)
    for (unsigned length=0;length<=UINT8_MAX;length++)
        assert(fc_ribbon_uv(start,length)==(start+length+255)%256);
}

int main(void) {
    methods();
    pools();
    sprites();
    jitter();
    spacing();
    clocks();
    colors();
    motion();
    projection();
    faces();
    materials();
    return 0;
}
