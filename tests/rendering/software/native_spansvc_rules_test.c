/* Independent integer rules. This test needs only a C17 compiler. */
#include "rendering/software/native_spansvc.h"
#include "math/native_integer.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned long long checks;
static void check32(uint32_t actual,uint32_t expected,const char *label) {
    ++checks;
    if (actual!=expected) {
        fprintf(stderr,"%s got %08x expected %08x\n",label,actual,expected);
        exit(1);
    }
}
static void check_rgb(FcSpanRgb value,int r,int g,int b) {
    check32(value.r,(uint32_t)r,"red");
    check32(value.g,(uint32_t)g,"green");
    check32(value.b,(uint32_t)b,"blue");
}
static int clamp(int k) { return k<0?0:k>31?31:k; }
static uint32_t rgb(unsigned wide,int r,int g,int b) {
    return (uint32_t)(clamp(b)+(wide?2:1)*(clamp(g)*32+clamp(r)*1024));
}
static uint32_t independent_high(uint32_t a,uint32_t b) {
    int64_t m=(int64_t)(int32_t)a*(int32_t)b;
    int64_t divisor=INT64_C(4294967296);
    int64_t hi=m/divisor;
    if (m<0 && m%divisor) --hi;
    return (uint32_t)hi;
}
static void products(void) {
    uint32_t seed=0x30435512;
    static const uint32_t values[]={0,1,2,4,0x7fff,0x8000,0x8001,0xffff,
        0x7fffffff,0x80000000,0x80000001,0xfffffffc,0xfffffffe,0xffffffff};
    for (unsigned j=0;j<sizeof values/sizeof values[0];j++) {
        for (unsigned k=0;k<sizeof values/sizeof values[0];k++) {
            uint32_t a=values[j],b=values[k];
            check32(fc_span_high_product(a,b),independent_high(a,b),"boundary product");
        }
    }
    for (unsigned n=1;n<4000;n++) {
        uint32_t factor=(1u<<30)/n;
        for (unsigned k=0;k<32;k++) {
            seed=1664525u*seed+1013904223u;
            uint32_t value=seed;
            uint32_t high=independent_high(value,factor);
            check32(fc_span_high_product(value,factor),high,"high");
            check32(fc_span_weight(value,factor),((high+(high&1))*4u),"weighted step");
            uint32_t edge=independent_high((value%65536u)*65536u,factor);
            check32(fc_span_slope(value,factor),((edge+(edge&1))*4u),"integer step");
            check32(fc_asr32(value,16),(value>>16)|(value>>31?0xffff0000u:0),"signed integer");
            uint32_t u=value,v=~(seed*7u);
            uint32_t local_u=(u/4194304)%256,local_v=(v/4194304)%256;
            check32(fc_span_uv(u,v,0),256*local_v+local_u,"byte texture");
            check32(fc_span_uv(u,v,1),256*local_v|(u/4194304),"lit texture");
            check32(fc_span_nibble_addr(u,v),128*local_v+local_u/2,"half-byte texture");
            check32(fc_span_index(value%256,u),local_u%2?value%16:(value%256)/16,"nibble order");
        }
    }
}
static void colours(unsigned wide) {
    for (unsigned raw=0;raw<65536;raw++) {
        unsigned parts=raw/(wide?2:1);
        int r=(parts/1024)%32,g=(parts/32)%32,b=raw%32;
        FcSpanRgb colour=fc_span_unpack(raw,wide);
        check_rgb(colour,r,g,b);
        check32(fc_span_pack(colour,wide),rgb(wide,r,g,b),"marker-free pack");
        check32(fc_span_separate(raw,wide),rgb(wide,r,0,b)+
                rgb(wide,0,g,0)*(wide?65536u:32768u),"green lane");
        for (unsigned j=0;j<8;j++) {
            unsigned other=(j*10007u+raw*243u+0x5421u)%65536;
            unsigned div=other/(wide?2:1);
            int dr=(div/1024)%32,dg=(div/32)%32,db=other%32;
            FcSpanRgb delta=fc_span_rgb(dr,dg,db);
            check32(fc_span_mix(raw,other,wide),rgb(wide,(r+dr)/2,(g+dg)/2,(b+db)/2),"mix");
            check32(fc_span_change(raw,delta,0,wide),rgb(wide,r+dr,g+dg,b+db),"add");
            check32(fc_span_change(raw,delta,1,wide),rgb(wide,r-dr,g-dg,b-db),"subtract");
            FcSpanRgb gain=fc_span_rgb(8*dr,8*dg,8*db);
            check_rgb(fc_span_limit(fc_span_scale(colour,gain,7)),clamp(r*dr/16),
                      clamp(g*dg/16),clamp(b*db/16));
        }
    }
    for (int c=0;c<=31;c++) for (int gain=0;gain<64;gain++) {
        FcSpanRgb base=fc_span_rgb(c,c,c),light=fc_span_rgb(gain,gain,gain);
        int result=c*gain/32;
        check_rgb(fc_span_scale(base,light,5),result,result,result);
        for (int background=0;background<=31;background++) {
            uint32_t dst=rgb(wide,background,background,background);
            check32(fc_span_change(dst,fc_span_scale(base,light,5),0,wide),
                    rgb(wide,background+result,background+result,background+result),"tint add");
            check32(fc_span_change(dst,fc_span_scale(base,light,5),1,wide),
                    rgb(wide,background-result,background-result,background-result),"tint subtract");
        }
    }
}
int main(void) {
    products();
    colours(0);
    colours(1);
    printf("arithmetic %llu\n",checks);
    return 0;
}
