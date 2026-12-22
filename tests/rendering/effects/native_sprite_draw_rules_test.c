/* Sprite timing, color and projection without the PC image or a renderer. */
#include "rendering/effects/native_sprite_draw.h"
#include <assert.h>

#define COUNT(a) (sizeof(a)/sizeof((a)[0]))

/* Use wide arithmetic, explicitly reducing a word before floor division. */
static int64_t word(int64_t value) {
    uint32_t bits=(uint32_t)value;
    return bits<=INT32_MAX?bits:(int64_t)bits-(INT64_C(1)<<32);
}

static uint32_t floor_shift(int64_t value,unsigned n) {
    int64_t divisor=INT64_C(1)<<(n%32);
    int64_t v=word(value);
    return (uint32_t)(v/divisor-(v%divisor<0));
}

static void setup(void) {
    static const uint32_t draws[]={0,1,4095,4096,0x76540abc,UINT32_MAX};
    for (int i=INT16_MIN;i<=INT16_MAX;i++) {
        assert(fc_sprite_diameter(i)==(unsigned)(i<40?80:2*i));
        assert(fc_sprite_interval(i)==(i?300/i:-1));
        for (unsigned j=0;j<COUNT(draws);j++) {
            int64_t amplitude=-(int64_t)i;
            uint32_t expected=floor_shift(amplitude*(draws[j]%4096),12);
            assert(fc_sprite_random_angle(draws[j],i)==expected);
        }
    }
}

static void colors(void) {
    static const int16_t times[]={INT16_MIN,-1,0,1,15,16,17,257,INT16_MAX};
    for (unsigned i=0;i<COUNT(times);i++) {
        int duration=times[i];
        for (int change=-255;change<=765;change++) {
            FcSpriteRate color=fc_sprite_color_rate(change,duration);
            if (duration<16) assert(!color.rate && !color.remainder);
            else {
                int scaled=4096*change;
                assert(color.rate==(uint32_t)(scaled/duration));
                assert(color.remainder==(uint32_t)(scaled-duration*(scaled/duration)));
            }
        }
        for (unsigned bits=0;bits<=UINT16_MAX;bits++) {
            enum FcSpriteFade fade=fc_sprite_fade(bits,duration);
            if (duration<1 || !(bits&48)) assert(fade==FC_SPRITE_NO_FADE);
            else assert(fade==(bits&256?FC_SPRITE_DRAIN:FC_SPRITE_INTERPOLATE));
        }
    }
    static const int32_t deltas[]={INT32_MIN,-256,-2,-1,0,1,2,256,INT32_MAX};
    for (unsigned i=0;i<COUNT(deltas);i++) {
        int32_t delta=deltas[i];
        for (int from=0;from<256;from++) for (int to=0;to<256;to++) {
            int64_t sum=word((int64_t)from+delta),expected=sum;
            if (delta>0 && sum>to) expected=to;
            if (delta<0 && sum<to) expected=to;
            FcSpriteColor color=fc_sprite_color_step(from,to,delta);
            assert(color.sum==(uint32_t)sum && color.value==(uint32_t)expected);
        }
    }
}

static unsigned reads;
static int32_t now;
static uint32_t clock_value(void) { ++reads;return (uint32_t)now; }
static uint8_t protected_entry(uint32_t node) { assert(node==1);return 64; }

static void lifetime(void) {
    static const int32_t ticks[]={INT32_MIN,-123,-1,0,1,99,100,INT32_MAX};
    static const int16_t intervals[]={INT16_MIN,-13,-1,0,1,17,INT16_MAX};
    for (unsigned i=0;i<COUNT(ticks);i++) for (unsigned j=0;j<COUNT(ticks);j++) {
        now=ticks[i];
        int32_t expiry=ticks[j];
        reads=0;
        assert(fc_sprite_visit(1,expiry,protected_entry,clock_value)==FC_SPRITE_STOP_CELL);
        assert(!reads);
        assert(fc_sprite_live(expiry,clock_value)==(expiry<0 || now<expiry));
        assert(reads==(expiry>=0));

        int64_t age=word((int64_t)now-ticks[j]);
        for (unsigned k=0;k<COUNT(intervals);k++) {
            int interval=intervals[k];
            int64_t frame=interval?word(age/interval):0;
            for (int count=0;count<256;count++) {
                int64_t expected=count?frame-(frame/count)*count:0;
                assert(fc_sprite_frame_index(age,interval,count)==expected);
            }
        }
    }
    assert(fc_sprite_frame_index(19,-4,3)==-1);
    assert(fc_sprite_frame_index(0x80000000u,-1,3)==-2);
}

static void geometry(void) {
    static const int32_t values[]={INT32_MIN,-131073,-65537,-17,-1,0,3,16,65535,131072,INT32_MAX};
    for (unsigned i=0;i<COUNT(values);i++) for (unsigned j=0;j<COUNT(values);j++) {
        int64_t x=values[i],z=values[j];
        FcSpriteOrigin origin=fc_sprite_origin(x,z,z,x,x);
        assert(origin.x==floor_shift(131072*x-z,4));
        assert(origin.y==floor_shift(-x,4));
        assert(origin.z==floor_shift(131072*z-x,4));
        for (unsigned shift=0;shift<256;shift++) {
            assert(fc_sprite_scale(x,z,shift)==floor_shift(x*z,shift));
            int16_t size=(int16_t)x;
            uint8_t pixels=(uint8_t)z;
            uint32_t scaled=floor_shift(size*pixels,shift);
            assert(fc_sprite_frame_radius(size,pixels,shift)==floor_shift(scaled,1));
        }
        int64_t sine=values[(j+1)%COUNT(values)],cosine=values[(i+2)%COUNT(values)];
        FcSpriteAxes a=fc_sprite_axes(x,z,sine,cosine);
        assert(a.along_x==floor_shift(x*cosine,12) && a.along_y==floor_shift(x*sine,12));
        assert(a.across_x==floor_shift(z*sine,12) && a.across_y==floor_shift(z*cosine,12));
    }
}

static void packet(void) {
    for (unsigned i=0;i<256;i++) {
        for (unsigned j=0;j<4;j++) assert(fc_sprite_clip_union(i<<(8*j))==i);
        static const uint8_t command[]={0x84,0xbc,0xbc,0xbc};
        static const uint8_t blend[]={1,2,3,2};
        unsigned type=(i>>4)&3;
        assert(fc_sprite_packet_kind(i)==(i&2 && type==0?0x8c:command[type]));
        assert(fc_sprite_blend(i)==blend[type]);
        FcSpriteTexture texture=fc_sprite_texture(i);
        assert(texture.sheet==(i<=10));
        assert(texture.slot==(uint8_t)(i<=10?i:i-117));
    }
    assert(fc_sprite_clip_union(0x80000040)==0xc0);
    assert(fc_sprite_clip_union(0x01008040)==0xc1);
    assert(fc_sprite_texture(UINT32_MAX).sheet);
    assert(!fc_sprite_texture(256).sheet);
}

int main(void) {
    setup();
    colors();
    lifetime();
    geometry();
    packet();
    return 0;
}
