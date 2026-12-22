/* The host fixtures exercise both PC editions. These tests use signed
   division with explicit rounding to check the fixed-point rules. */
#include "gameplay/weapons/native_dispatchsvc.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include <assert.h>
#include <stdio.h>

#define COUNT(a) (sizeof (a)/sizeof (a)[0])

static int64_t signed32(uint32_t word) {
    return word<=INT32_MAX?word:(int64_t)word-INT64_C(4294967296);
}
static int64_t floor_div(int64_t value,int divisor) {
    return value/divisor-(value%divisor<0);
}

static void aim_and_packet(void) {
    /* These are boundary values of a signed, fixed-point dot product.
       Test the directions against their actual bits in a mission. */
    const struct { int32_t dot; uint16_t bit; int strict_reject; } arcs[]={
        {INT32_MIN,2,1},{-60547,2,1},{-60546,4,1},{0,4,1},{60546,4,1},
        {60547,1,1},{61999,1,1},{62000,1,0},{INT32_MAX,1,0}
    };
    for (uint32_t mode=0;mode<=UINT16_MAX;mode++) {
        uint32_t packet=0;
        if (mode&0x80) packet+=0x80000;
        if (mode&0x200) packet+=0x200;
        if (!(mode&0x400)) packet++;
        assert(fc_action_packet(mode)==packet);
        for (unsigned i=0;i<COUNT(arcs);i++) {
            FcShotAlignment aim=fc_action_alignment((uint16_t)mode,arcs[i].dot);
            if (mode&0x800) {
                assert(!aim.direction);
                assert(aim.rejected==arcs[i].strict_reject);
            } else {
                assert(aim.direction==arcs[i].bit);
                assert(aim.rejected==((mode&arcs[i].bit)!=0));
            }
        }
    }
}

static void points(void) {
    for (unsigned i=0;i<256;i++) {
        assert(pc_shot_effect(0,i)==0x510c00+4*i);
        assert(pc_shot_effect(1,i)==0x511000+4*i);
        FcShotTarget target={.socket=i,.kind=12,.custom=1};
        assert(fc_action_endpoint(FC_SHOT_BY_ACTOR,target)==FC_ENDPOINT_FORWARD);
        assert(fc_action_endpoint(FC_SHOT_BY_PLAYER,target)==FC_ENDPOINT_FORWARD);
        target.targeted=1;
        assert(fc_action_endpoint(FC_SHOT_BY_ACTOR,target)==
               (i<4?FC_ENDPOINT_SOCKET:FC_ENDPOINT_WEAPON));
        assert(fc_action_endpoint(FC_SHOT_BY_PLAYER,target)==
               (i<4?FC_ENDPOINT_SOCKET:FC_ENDPOINT_EFFECT));
        target.custom=0;
        target.kind=i;
        assert(fc_action_endpoint(FC_SHOT_BY_ACTOR,target)==FC_ENDPOINT_WEAPON);
        assert(fc_action_endpoint(FC_SHOT_BY_PLAYER,target)==
               (i==12?FC_ENDPOINT_CENTER:FC_ENDPOINT_WEAPON));
    }
}

static void radii_and_reach(void) {
    for (int32_t i=INT16_MIN;i<=INT16_MAX;i++) {
        assert(fc_action_spread(i,0)==(i?FC_SCATTER_WEAPON:FC_SCATTER_HALF));
        assert(fc_action_spread(i,1)==(i?FC_SCATTER_WEAPON:FC_SCATTER_EFFECT));
        FcEffectRadius effect=fc_action_effect_radius(i);
        assert(effect.use_target==(i<0));
        if (i>=0) assert(effect.radius==(uint32_t)(16*i));
        FcHalfRadius half=fc_action_half_radius(i);
        assert(half.radius==(uint32_t)floor_div(i,2) && half.carry==(i%2!=0));

        uint32_t limit=(uint32_t)(i*i/4096)*16;
        uint32_t distances[]={limit-1,limit,limit+1,limit+15,limit+16,INT32_MAX,0x80000000u};
        for (unsigned j=0;j<COUNT(distances);j++) {
            uint32_t distance=distances[j];
            FcShotReach reach=fc_action_reach(distance,i);
            assert(reach.limit==limit && reach.distance==distance/16*16);
            assert(reach.clamp==(signed32(distance)>=(int64_t)limit+16));
        }
    }
}

/* The planar products wrap before the division by 4096. The final
   products instead divide before wrapping. Check both kinds of overflow. */
static void scatter(void) {
    const uint32_t v[]={0,1,-1,3,-5,8191,16384,-32769,65534,65536,-65536,
                        0x12345678,INT32_MAX,0x80000000u,0x80000001u};
    for (unsigned i=0;i<COUNT(v);i++) {
        uint32_t radius=v[i];
        assert(fc_action_reverse(radius)==(signed32(radius)<0));
        FcHalfRadius half=fc_action_half_radius(radius);
        assert(half.radius==(uint32_t)floor_div(signed32(radius),2));
        assert(half.carry==radius%2);
        for (unsigned j=0;j<COUNT(v);j++) {
            int64_t first=floor_div(signed32(v[j]),4);
            int64_t other=floor_div(signed32(v[(j+1)%COUNT(v)]),4);
            int64_t facing=floor_div(signed32(v[j]),16);
            uint32_t product=(uint32_t)(facing*signed32(radius));
            assert(fc_action_forward(v[j],radius)==(uint32_t)floor_div(signed32(product),256));
            for (unsigned k=0;k<COUNT(v);k++) {
                uint32_t z=v[(k+2)%COUNT(v)];
                int64_t plane=floor_div(signed32(v[k]),4);
                int64_t x=floor_div(signed32((uint32_t)(first*plane)),4096);
                int64_t y=floor_div(signed32((uint32_t)(other*plane)),4096);
                FcShotScatter offset=fc_action_scatter(radius,v[j],v[(j+1)%COUNT(v)],z,v[k]);
                assert(offset.sine==(uint32_t)first && offset.cosine==(uint32_t)other);
                assert(offset.plane==(uint32_t)plane && offset.side==(uint32_t)y);
                assert(offset.x==(uint32_t)floor_div(x*signed32(radius),65536));
                assert(offset.y==(uint32_t)floor_div(y*signed32(radius),65536));
                assert(offset.z==(uint32_t)floor_div(signed32(z)*signed32(radius),65536));
            }
        }
    }
}

int main(void) {
    aim_and_packet();
    points();
    radii_and_reach();
    scatter();
    for (unsigned strict=0;strict<=1;strict++) {
        uint16_t flags=FC_AIM_FRONT|(strict?FC_AIM_STRICT:0);
        for (int dot=61999;dot<=62000;dot++) {
            FcShotAlignment aim=fc_action_alignment(flags,dot);
            printf("Front excluded, strict aim %s, alignment %d -> %s\n",
                   strict?"on":"off",dot,aim.rejected?"reject":"pass the angle check");
        }
    }
}
