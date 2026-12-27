/* A single world interleaves gameplay and effect draws. The literal
   sequences here are from an independent model of the PC arithmetic. */
#include "math/native_rng.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_seed(uint32_t seed,uint32_t first,uint32_t last,
                       uint32_t second,uint32_t final) {
    fc_random_seed(seed);
    const FcRandomState *s=fc_random_state();
    assert(s->stream[0].cursor==20 && s->stream[1].cursor==20);
    assert(s->stream[0].word[0]==first && s->stream[0].word[19]==last);
    assert(s->stream[1].word[0]==second && s->stream[1].word[19]==final);
    assert(s->scalar==final);
}

static void sequences(void) {
    static const uint32_t words[2][20]={
        {18672577,297389177,1025451270,1203227715,1942185853,566196971,
         572451740,469655620,1499602615,953069113,152059218,153736996,
         434864431,879641076,850138384,1067116397,1389348282,1186881743,
         2093341265,562052054},
        {1775792072,9628098,758169561,1535334076,196312980,897373068,
         371500995,1082261136,376422662,48856172,786929650,1722329324,
         1256870555,1574265993,1690013311,1435002755,1849947475,798971059,
         91343922,1913973096}
    };
    static const struct { unsigned stream; uint32_t value; } draws[]={
        {0,1587503324u},{0,2390730442u},{1,2672142657u},{1,100972020u},
        {1,2574763131u},{0,1205554320u},{0,2976851606u},{1,227122836u},
        {1,1535974775u},{0,3457846839u},{0,2055692704u}
    };
    fc_random_seed(1111);
    const FcRandomState *s=fc_random_state();
    FcRandomState expected={.scalar=1913973096};
    for(unsigned j=0;j<2;j++){
        memcpy(expected.stream[j].word,words[j],sizeof words[j]);
        expected.stream[j].cursor=20;
    }
    assert(!memcmp(&expected,s,sizeof expected));
    for(unsigned i=0;i<sizeof draws/sizeof *draws;i++){
        unsigned j=draws[i].stream;
        uint32_t word=j?fc_random_secondary():fc_random_primary();
        assert(word==draws[i].value);
        expected.stream[j].word[--expected.stream[j].cursor]=word;
        assert(!memcmp(&expected,s,sizeof expected));
    }
}

static void wraparound(void) {
    /* Independently index the lags, including the first draw from 20
       and the subsequent draws from 0. Exercise carry out of bit 31. */
    FcRandomStream ring={.cursor=20};
    uint32_t expected[20];
    for(unsigned i=0;i<20;i++)ring.word[i]=expected[i]=UINT32_MAX-i;
    for(unsigned i=0;i<100;i++){
        unsigned slot=19-i%20,lag=slot<17?slot+3:slot-17;
        FcDraw draw=fc_draw(&ring);
        assert(draw.slot==slot && ring.cursor==slot);
        assert(draw.previous==expected[slot] && draw.addend==expected[lag]);
        expected[slot]+=expected[lag];
        assert(draw.value==expected[slot] && !memcmp(ring.word,expected,sizeof expected));
    }
}

int main(void) {
    const FcRandomState *s=fc_random_state();
    assert(s->scalar==0x89696798u);
    assert(!s->stream[0].cursor && !s->stream[1].cursor);
    assert(!fc_random_primary() && !fc_random_secondary());
    sequences();
    check_seed(0,0,0,0,0);
    for(unsigned i=0;i<50;i++)assert(!fc_random_primary() && !fc_random_secondary());
    check_seed(0x7fffffffu,2147483647,2147483647,2147483647,2147483647);
    check_seed(0x80000000u,2147466842,1503215068,1538024568,1324430690);
    check_seed(0x80001234u,78303813,897615091,144214262,242379845);
    check_seed(UINT32_MAX,2147466840,2003941035,1250939344,1362924826);
    sequences();
    wraparound();
    puts("PASS 40 seed steps, both random streams, lag wraps and reseeding");
    return 0;
}
