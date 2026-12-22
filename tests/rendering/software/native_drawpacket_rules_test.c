#include "rendering/software/native_drawpacket.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>

static int floor_div(int a,int d) {
    return a/d - (a%d<0);
}
static void projection(void) {
    FcDpProjection modes[11];
    for (unsigned i=0;i<11;++i) modes[i]=fc_dp_projection(i);
    for (int x=-32768;x<=32767;++x) {
        int quarter=floor_div(x,4),half=floor_div(x,2);
        int expected[10]={
            floor_div(x,8),floor_div(x+quarter,8),floor_div(x-quarter,4),x/5,
            quarter,floor_div(x+quarter,4),floor_div(x+half,4),2*x/5,
            x/2-floor_div(x,16),half
        };
        for (unsigned j=0;j<10;j++)
            assert(fc_dp_project((uint32_t)x,modes[j])==(uint32_t)expected[j]);
        assert(fc_dp_project((uint32_t)x,modes[10])==(uint32_t)x);
        for (unsigned b=0;b<=15;++b)
            assert(fc_dp_asr((uint32_t)x,b)==(uint32_t)floor_div(x,1<<b));
    }
}
static void palette(void) {
    for (unsigned value=0;value<256;value++) {
        unsigned clamped=value>248?248:value<7?7:value;
        assert(fc_dp_lit_channel(value)==clamped);
        assert(fc_dp_shade(value)==(value>=128?31:value/4));
        for (unsigned j=0;j<32;++j) {
            unsigned v=value*j/32;
            assert(fc_dp_intensity(value,j)==(v>31?31:v));
        }
    }
    for (unsigned r=0;r<256;++r)
        for (unsigned g=0;g<256;++g)
            for (unsigned b=0;b<256;++b) {
                unsigned v=r+g+b;
                assert(fc_dp_luma(r,g,b)==(v+4*v+g)/16);
            }
}
static void sorting(void) {
    assert(!fc_dp_bucket(0,0x80000000u,8));
    for (int base=-256;base<=256;base+=16)
        for (int key=base;key<=base+4096;key++)
            for (unsigned b=1;b<16;b++)
                assert(fc_dp_bucket(key,base,b)==(key?1+(unsigned)(key-base)/(1u<<b):0));
}
static void orientation(void) {
    for (unsigned single=0;single<=1;++single) {
        assert(fc_dp_orientation(-6,31,12,31,12,31,single)==0x80000000u);
        assert(fc_dp_orientation(12,31,-6,31,-6,31,single)==0);
        assert(fc_dp_orientation(0,0,1,1,1,0,single)==0x3f800000u);
        assert(fc_dp_orientation(1,0,1,1,0,0,single)==0xbf800000u);
    }
    for (int n=5000;n<=16000;n+=125) {
        int64_t a=(int64_t)n*(n+2),b=(int64_t)(n+1)*(n+1);
        assert(fc_dp_orientation(n,n+1,0,0,n+1,n+2,0)==0xbf800000u);
        volatile float x=(float)a,y=(float)b;
        assert(fc_dp_orientation(n,n+1,0,0,n+1,n+2,1)==fc_dp_fbits(x-y));
    }
    assert(fc_dp_orientation(5000,5001,0,0,5001,5002,1)==0);
}

/* Literal outcomes for flag off, then flag on with blend 0, 1, 2, 3.
   Out-of-range blend bytes use the same path as zero. */
typedef struct {
    enum FcDpBlendInput input;
    FcDpRoute off,on[4];
} DrawCases;

static void check_draws(uint8_t style,uint8_t level,uint8_t format,
                        enum FcDpSource source,const DrawCases *cases) {
    enum FcDpBlendInput input=(style&8)?cases->input:FC_DP_NO_BLEND;
    assert(fc_dp_textured(style)==(source!=FC_DP_SOLID));
    FcDpMaterial m=fc_dp_material(style,format);
    assert(m.level==level && m.source==source);
    assert(fc_dp_save_level(m)==(source==FC_DP_INDEX8));
    assert(m.blend==input);
    assert(m.bank_mode==(cases->off.draw==FC_DP_RASTER_BANK?cases->off.mode:0));
    for (unsigned blend=0;blend<256;++blend) {
        FcDpRoute want=input==FC_DP_NO_BLEND?cases->off:cases->on[blend<4?blend:0];
        FcDpRoute got=fc_dp_route(m,blend);
        if (got.draw!=want.draw || got.mode!=want.mode)
            fprintf(stderr,"style %02x format %02x blend %02x expected draw %d mode %u got draw %d mode %u\n",
                    style,format,blend,want.draw,want.mode,got.draw,got.mode);
        assert(got.draw==want.draw && got.mode==want.mode);
    }
}
static void drawing(void) {
    static const DrawCases flat={FC_DP_SAVE_BLEND,{FC_DP_POLY_FLAT,0},
        {{FC_DP_POLY_TINT,0},{FC_DP_POLY_FLAT,0},{FC_DP_POLY_TINT,0},{FC_DP_POLY_TINT,0}}};
    static const DrawCases shade={FC_DP_SAVE_BLEND,{FC_DP_POLY_SHADE,0},
        {{FC_DP_RASTER_COLOUR,1},{FC_DP_POLY_SHADE,0},{FC_DP_RASTER_COLOUR,0},{FC_DP_RASTER_COLOUR,1}}};
    static const DrawCases fixed={FC_DP_DIRECT_BLEND,{FC_DP_RASTER_BANK,2},
        {{FC_DP_RASTER_BANK,3},{FC_DP_RASTER_BANK,3},{FC_DP_RASTER_BANK,4},{FC_DP_RASTER_BANK,5}}};
    static const DrawCases modulate={FC_DP_SAVE_BLEND,{FC_DP_SPAN_MODULATE,0},
        {{FC_DP_RASTER_TINT,7},{FC_DP_SPAN_MODULATE,0},{FC_DP_RASTER_TINT,6},{FC_DP_RASTER_TINT,7}}};
    static const DrawCases shaded={FC_DP_DIRECT_BLEND,{FC_DP_RASTER_BANK,8},
        {{FC_DP_RASTER_BANK,9},{FC_DP_RASTER_BANK,9},{FC_DP_RASTER_BANK,10},{FC_DP_RASTER_BANK,11}}};
    static const DrawCases light={FC_DP_SAVE_BLEND,{FC_DP_RASTER_LIGHT,12},
        {{FC_DP_POLY_TEXTURE,0},{FC_DP_RASTER_LIGHT,12},{FC_DP_RASTER_LIGHT_ADD,13},{FC_DP_POLY_TEXTURE,0}}};
    static const DrawCases bytes={FC_DP_SAVE_BLEND,{FC_DP_SPAN_BYTE,0},
        {{FC_DP_RASTER_TINT,7},{FC_DP_SPAN_BYTE,0},{FC_DP_RASTER_TINT,6},{FC_DP_RASTER_TINT,7}}};
    static const DrawCases packed={.off={FC_DP_SPAN_NIBBLES,0}};
    static const DrawCases unknown={.off={FC_DP_SKIP,0}};
    static const struct {
        uint8_t level;
        const DrawCases *solid,*indexed;
    } rows[]={
        {0x00,&flat,&fixed}, {0x10,&flat,&fixed}, {0x20,&flat,&fixed},
        {0x30,&flat,&modulate}, {0x40,&flat,&shaded}, {0x50,&shade,&light},
        {0x60,&flat,&bytes}, {0x70,&flat,&bytes}
    };
    for (unsigned i=0;i<sizeof rows/sizeof rows[0];++i) {
        uint8_t level=rows[i].level;
        for (unsigned low=0;low<16;++low) {
            uint8_t style=level|low;
            check_draws(style,level,0,FC_DP_SOLID,rows[i].solid);
            check_draws(style,level,3,FC_DP_SOLID,rows[i].solid);
            check_draws(style,level,7,FC_DP_SOLID,rows[i].solid);
            style|=0x80;
            check_draws(style,level,3,FC_DP_INDEX4,&packed);
            check_draws(style,level,7,FC_DP_INDEX8,rows[i].indexed);
            check_draws(style,level,0,FC_DP_UNSUPPORTED,&unknown);
            check_draws(style,level,0x83,FC_DP_UNSUPPORTED,&unknown);
            check_draws(style,level,0x87,FC_DP_UNSUPPORTED,&unknown);
            check_draws(style,level,255,FC_DP_UNSUPPORTED,&unknown);
        }
    }
}
/* A quad using an eight-bit texture. Keep the texture and light level
   fixed while changing just the blend request and selector. */
static void blend_example(void) {
    const uint8_t style=0xa4,format=7;
    FcDpMaterial plain=fc_dp_material(style,format);
    FcDpMaterial requested=fc_dp_material(style|8,format);
    FcDpRoute off=fc_dp_route(plain,0);
    FcDpRoute zero=fc_dp_route(requested,0);
    FcDpRoute one=fc_dp_route(requested,1);
    assert(off.draw==FC_DP_RASTER_BANK && off.mode==2);
    assert(zero.draw==FC_DP_RASTER_BANK && zero.mode==3);
    assert(one.draw==FC_DP_RASTER_BANK && one.mode==3);
    printf("8-bit quad, blend flag off -> mode %u\n",off.mode);
    printf("Same quad, flag on and selector 0 -> mode %u\n",zero.mode);
    printf("Same quad, flag on and selector 1 -> mode %u\n",one.mode);
}

int main(void) {
    projection();
    palette();
    sorting();
    orientation();
    drawing();
    blend_example();
    return 0;
}
