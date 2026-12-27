/* Value-level cases for budget, reservations and outpost priority. */
#include "gameplay/ai/sky_captain_rules.h"
#include <assert.h>

static int least(int a,int b) { return a<b?a:b; }

static void claims(void) {
    for (unsigned policy=0;policy<2;policy++) {
        /* Visit the higher pair of slots first on the ordinary route.
           The alternate route exchanges the two pairs. Within each
           pair, the odd numbered post always comes first. */
        for (unsigned i=0;i<4;i++) {
            unsigned slot=fc_sky_claim_slot(policy,i);
            assert(slot<4 && (slot&1)==!(i&1));
            assert((slot>>1)==((i<2)^policy));
        }
        for (unsigned taken=0;taken<16;taken++) {
            for (int initial=-1;initial<=200;initial++) {
                int funds=initial;
                unsigned acquired=0,missed=0,neutral=0;
                for (unsigned i=0;i<4;i++) {
                    if (!(taken&(1u<<i))) ++neutral;
                }
                for (unsigned i=0;i<4;i++) {
                    unsigned slot=fc_sky_claim_slot(policy,i);
                    unsigned owner=(taken>>slot)&1;
                    enum FcSkyPostAction action=fc_sky_post_action(owner,funds,FC_SKY_OUTPOST_PRICE);
                    if (action==FC_POST_OWNED) { assert(owner); continue; }
                    assert(!owner);
                    if (action==FC_POST_MISSED) { ++missed; continue; }
                    acquired|=1u<<slot;
                    funds=fc_sky_signed(fc_sky_debit((uint32_t)funds,FC_SKY_OUTPOST_PRICE));
                    if (funds<FC_SKY_OUTPOST_PRICE) break;
                }
                assert(funds==initial-30*least(initial/30,(int)neutral));
                assert(missed==(initial<30?neutral:0));
                if (!taken && initial==100) {
                    assert(funds==10);
                    assert(acquired==(policy?0x0b:0x0e));
                }
                /* Patrol, with no qualifying friendly Dreadnought.
                   Four claims leave enough to order one at 170. */
                if (!taken && (initial==169 || initial==170)) {
                    assert(acquired==15 && funds==initial-120);
                    FcSkyPatrolOrder order=fc_sky_patrol_special((uint32_t)funds);
                    assert(order.paid==(initial==170));
                    assert(order.balance==(order.paid?0u:49u));
                }
            }
        }
    }
    assert(fc_sky_post_action(0,29,25)==FC_POST_CLAIM);
    assert(fc_sky_post_action(0,30,31)==FC_POST_MISSED);
    assert(fc_sky_post_action(2,-1,30)==FC_POST_OWNED);
    assert(fc_sky_debit(0,30)==UINT32_MAX-29);
}

static void reservations(void) {
    const FcSkyDraw kinds[]={FC_SKY_ESCORT_GROUND,FC_SKY_ESCORT_AIR,
                             FC_SKY_PATROL_GROUND,FC_SKY_PATROL_HOME};
    for (int d=0;d<10;d++) {
        for (unsigned p=0;p<3;p++)
            assert(fc_sky_bypass_counter(p,d)==(p<2 && d<(p?8:6)));
        for (int count=0;count<=21;count++) {
            FcSkyPatrolGate gate=fc_sky_patrol_gate(d,count);
            assert(gate.capacity==20-count && gate.minimum==(uint32_t)(d+6));
            assert(gate.allowed==(count+d<=14));
            for (unsigned k=0;k<4;k++) for (int r=0;r<16;r++) for (int e=3;e<=4;e++) {
                FcSkyReservation order=fc_sky_reservation(kinds[k],d,r,e,count);
                int request[4]={5+d/4+(r%8),2+d/4+(r%4),d+4+d/4+(r%8),d+6+(r%4)+(e==4?6:0)};
                int n=least(request[k],20-count);
                assert(order.capacity==20-count && order.units==n);
                assert(order.patrol==(k>=2));
                assert(order.minimum==(k==0?7:k==1?4:d+6));
                assert(order.cost==(uint32_t)(k==3?n:2*n));
            }
        }
    }
}

static FcSkyRank dreadnought,tank;
static unsigned reads;
static FcSkyRank read_home(const FcSkyRank *ranks,FcSkyChoice key) {
    assert(!ranks);
    assert(reads<2 && key==(reads?FC_SKY_HOME_5:FC_SKY_HOME_28));
    ++reads;
    return key==FC_SKY_HOME_28?dreadnought:tank;
}

static void ground_alerts(void) {
    /* Difficulty is zero based. At level 10 an alert can lead to a
       reservation if there is capacity and a point left to spend. */
    dreadnought=(FcSkyRank){1,0x23fff};
    tank=(FcSkyRank){2,0x1ffff};
    reads=0;
    assert(!fc_sky_ground_alert(8,0,read_home) && reads==0);
    assert(fc_sky_ground_alert(9,0,read_home) && reads==1);
    dreadnought.score++;
    reads=0;
    assert(fc_sky_ground_alert(9,0,read_home) && reads==2);
    tank.score++;
    reads=0;
    assert(!fc_sky_ground_alert(9,0,read_home) && reads==2);
    /* An empty rank cannot qualify even with a small leftover score. */
    dreadnought=tank=(FcSkyRank){0,0};
    reads=0;
    assert(!fc_sky_ground_alert(9,0,read_home) && reads==2);
    tank=(FcSkyRank){2,-1};
    reads=0;
    assert(fc_sky_ground_alert(10,0,read_home) && reads==2);
}

static void defenses(void) {
    assert(FC_SKY_SPECIAL_PRICE==50);
    const uint32_t funds[]={0,49,50,51,INT32_MAX,INT32_MAX+1u,UINT32_MAX};
    for (unsigned i=0;i<sizeof funds/sizeof *funds;++i) {
        FcSkyPatrolOrder order=fc_sky_patrol_special(funds[i]);
        bool paid=funds[i]>=50 && funds[i]<=INT32_MAX;
        assert(order.paid==paid && order.balance==funds[i]-(paid?50u:0u));
    }
    for (int r=0;r<16;r++) {
        int threshold=65+r%8;
        assert(!fc_sky_defense_special(threshold,r));
        assert(fc_sky_defense_special(threshold+1,r));
        assert(fc_sky_defense_special(UINT32_MAX,r));
        for (int air=0;air<=21;air++) for (int funds=-4;funds<75;funds++) {
            int n=least(r%4,20-air);
            int limited=2*n>funds-5;
            FcSkyPostDefense post=fc_sky_post_defense(r,air,funds);
            assert(post.limited==limited && post.cost==(uint32_t)(2*n));
            assert(post.available==(uint32_t)(funds-5));
            assert(post.units==(limited?(funds-5)/2:n));
            assert(fc_sky_seed_air(r,air,funds)==least(least(1+r%2,20-air),funds));
            for (int q=0;q<3;q++) {
                int capped=least(least(r%4+4+q,20-air),funds);
                assert(fc_sky_defend_air(q,r,air,funds)==capped-4+2*q);
            }
        }
    }
}

int main(void) {
    claims();
    reservations();
    ground_alerts();
    defenses();
    return 0;
}
