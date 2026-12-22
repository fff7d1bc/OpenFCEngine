/* Value-level tests. The paired PC fixtures check field widths, stack
   reuse, callback order and the registers that survive each child. */
#include "gameplay/combat/native_areasvc.h"
#include "math/native_vector.h"
#include <assert.h>

#define LENGTH(a) (sizeof (a)/sizeof (a)[0])

static int64_t signed_word(uint32_t value) {
    return value<=INT32_MAX?value:(int64_t)value-INT64_C(4294967296);
}
static int64_t floor_div(int64_t value,int divisor) {
    return value/divisor-(value%divisor<0);
}

static void deadlines(void) {
    const uint32_t ticks[]={0,1,16,17,50,150,INT32_MAX,0x80000000u,UINT32_MAX};
    for (unsigned i=0;i<LENGTH(ticks);++i)
    for (unsigned j=0;j<LENGTH(ticks);++j) {
        uint32_t start=ticks[i],elapsed=ticks[j];
        FcAreaDeadline next=fc_area_deadline(start,elapsed);
        int active=start<=INT32_MAX;
        uint32_t end=active?(uint32_t)((int64_t)start-elapsed):start;
        assert(next.tick==active && next.remaining==end);
        assert(next.expired==(active && end>INT32_MAX));
        if (next.expired) {
            FcAreaDeadline again=fc_area_deadline(end,elapsed);
            assert(!again.tick && !again.expired && again.remaining==end);
        }
    }
}

static void contacts(void) {
    /* All possible sums of two signed 16-bit radii, including the
       negative limits produced by the wrapped square. */
    for (int64_t radius=-65536;radius<=65534;++radius) {
        int64_t square=signed_word((uint32_t)(radius*radius));
        uint32_t limit=(uint32_t)floor_div(square,256);
        assert(fc_area_radius_squared((uint32_t)radius)==limit);
        assert(fc_area_contact(limit-1,limit));
        assert(!fc_area_contact(limit,limit));
        assert(!fc_area_contact(limit+1,limit));
        assert(fc_area_contact(0,limit)==(square>=256));
    }
    /* Two small squares can sum to a whole unit before truncation.
       The PC truncates each term first. Equality is a miss. */
    uint32_t distance=fc_fixed_product(200,200)+fc_fixed_product(-200,-200);
    assert(distance==0 && fc_area_contact(distance,fc_area_radius_squared(16)));
    assert(!fc_area_contact(fc_fixed_product(4096,4096),fc_area_radius_squared(128+128)));
    assert(fc_area_contact(fc_fixed_product(4095,4095),fc_area_radius_squared(128+128)));
}

static void projections(void) {
    const uint32_t values[]={0,1,15,16,17,2048,4095,4096,65536,0x12345678,INT32_MAX,
                             0x80000000u,0x80000001u,-65536,-32768,-17,-16,-15,-1};
    for (unsigned i=0;i<LENGTH(values);++i) {
        uint32_t dot=values[i];
        assert(fc_chain_uses_tail(dot)==(signed_word(dot)>=0));
        assert(fc_chain_past_head(dot)==(signed_word(dot)>0));
        for (unsigned j=0;j<LENGTH(values);++j) {
            uint32_t scale=values[j];
            int64_t product=signed_word(dot)*signed_word(scale);
            assert(fc_fixed_product(dot,scale)==(uint32_t)floor_div(product,65536));
            uint32_t packed=(uint32_t)(floor_div(signed_word(dot),16)*signed_word(scale));
            FcAreaProjection flow=fc_area_project(dot,scale);
            assert(flow.value==(uint32_t)floor_div(signed_word(packed),4096));
            assert(flow.carry==(packed/2048)%2);
        }
    }
}

/* Work in wider signed units, narrowing only at the two PC boundaries. */
static uint32_t pulse_term(int64_t a,int64_t b) {
    return (uint32_t)floor_div(signed_word((uint32_t)(a*b)),4096);
}

static void pulse_contacts(void) {
    /* A center 3,200 units away is on the exclusive edge for r=3,001,
       a=200. Squaring 3,201 directly would deliver an extra hit. */
    FcPulseRange edge=fc_pulse_range(3200*16,0,0,200,6002,pulse_term(3001,3001));
    assert(edge.distance_squared==2500 && edge.reach_squared==2500);
    assert(!fc_area_contact(edge.distance_squared,edge.reach_squared));
    assert(fc_area_contact(edge.distance_squared,pulse_term(3201,3201)));
    FcPulseRange inside=fc_pulse_range(3200*16-1,0,0,200,6002,pulse_term(3001,3001));
    assert(fc_area_contact(inside.distance_squared,inside.reach_squared));

    static const int32_t deltas[][4]={
        {0,0,0,0}, {1,-1,15,1}, {-16,16,-17,-1},
        {65535,-65535,65536,4096}, {INT32_MIN,INT32_MAX,1,INT16_MIN},
        {1048576,741456,-741456,INT16_MAX}
    };
    for (unsigned i=0;i<LENGTH(deltas);++i) {
        const int32_t *d=deltas[i];
        int64_t x=floor_div(d[0],16),y=floor_div(d[1],16),z=floor_div(d[2],16);
        uint32_t xy=pulse_term(x,x)+pulse_term(y,y);
        for (int32_t r=INT16_MIN;r<=INT16_MAX;++r) {
            uint32_t square=fc_area_dot_term(r,r);
            assert(square==pulse_term(r,r));
            FcPulseRange result=fc_pulse_range(d[0],d[1],d[2],d[3],2*r,square);
            assert(result.xy_squared==xy && result.z==(uint32_t)z);
            assert(result.distance_squared==xy+pulse_term(z,z));
            assert(result.reach_squared==square+pulse_term(2*r+d[3],d[3]));
        }
    }
}

static void counters(void) {
    for (unsigned i=0;i<256;++i) {
        FcPointHit hit=fc_point_after_hit(i);
        assert(hit.write==!!(i&4));
        assert(hit.flags==((i&4)?i|8:i));
        FcChainWall wall=fc_chain_wall(i);
        assert(wall.remaining==(i+255)%256);
        assert(wall.issue==(i==0 || i>128));
    }
    /* First impact fires, five are skipped, then the seventh fires. */
    uint8_t wait=0;
    for (unsigned impact=1;impact<=19;++impact) {
        FcChainWall wall=fc_chain_wall(wait);
        assert(wall.issue==(impact%6==1));
        wait=wall.issue?FC_CHAIN_WALL_DELAY:wall.remaining;
    }
}

static unsigned reads;
static uint32_t remembered(uint32_t chain,unsigned slot) {
    assert(chain==42 && slot==reads && slot<10);
    ++reads;
    return 100+slot;
}

static void targets(void) {
    for (unsigned count=0;count<256;++count)
    for (unsigned candidate=0;candidate<=10;++candidate) {
        reads=0;
        enum FcChainTarget result=fc_chain_target(42,count,100+candidate,remembered);
        if (count>=10) assert(result==FC_CHAIN_FULL && !reads);
        else if (candidate<count) assert(result==FC_CHAIN_REPEAT && reads==candidate+1);
        else assert(result==FC_CHAIN_NEW && reads==count);
    }
}

int main(void) {
    deadlines();
    contacts();
    pulse_contacts();
    projections();
    counters();
    targets();
    return 0;
}
