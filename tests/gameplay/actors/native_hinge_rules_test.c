/* Value-level checks. The PC fixtures additionally enforce record,
   stack, callback and continuation order. */
#include "gameplay/actors/native_hinge.h"
#include <assert.h>

static void deployment_and_bounds(void) {
    for (int32_t n=INT16_MIN;n<=INT16_MAX;n++) {
        int32_t size=n<0?-n:n,sign=n<0?-1:1;
        uint32_t rate=fc_deploy_rate(n);
        assert(fc_hinge_world(n)==(uint32_t)(n*16));
        assert(rate==(uint32_t)(sign*(size*16/300)));
        assert(fc_deploy_needs_minimum(n,rate)==(n>=1 && n<=18));
        assert(fc_deploy_period(n)==(uint32_t)(1+sign*(size*4096/218)));
        assert(fc_trigger_half(n)==(uint32_t)(sign*(size/2)));
    }
    /* Far startup reverses the signed travel, including at a wrap.
       M1a1's 204-unit Z offset and 409 speed resolve to 3264 and 21. */
    FcDeployAxis far=fc_deploy_from_far(0xfffffff0u,fc_hinge_world(204));
    assert(far.anchor==3248 && far.travel==0u-3264 && fc_deploy_rate(409)==21);
    far=fc_deploy_from_far(7,fc_hinge_world(-3));
    assert(far.anchor==0u-41 && far.travel==48);
    for (unsigned i=0;i<7;i++) {
        assert(fc_deploy_clip(i,14)==(i==5?15:14));
        assert(fc_deploy_clip(i,255)==255);
    }

    assert(fc_trigger_point(0)==255 && fc_trigger_point(1)==0 && fc_trigger_point(255)==254);
    /* Each horizontal square alone is below 256. The sum crosses
       256, while the separate Y remainder cannot increase the radius. */
    FcTriggerBounds b=fc_trigger_bounds(-12,15,12);
    assert(b.z_squared==144 && b.planar==1 && !b.vertical && b.volume==1);
    b=fc_trigger_bounds(-16384,-16384,-16384);
    assert(b.planar==2097152 && b.vertical==1048576 && b.volume==3145728);
}

static void reward_pad(void) {
    FcGrant open=fc_grant_contact(FC_GRANT_IDLE);
    assert(open.action==FC_GRANT_OPEN && !fc_grant_show_item(open.next));
    /* Only the first event counts, even when the next one says close. */
    FcGrantEvent armed=fc_grant_event(1u|(1u<<1)|(2u<<7));
    assert(armed.change && armed.mode==2 && fc_grant_show_item(armed.mode));
    FcGrant award=fc_grant_contact(armed.mode);
    assert(award.action==FC_GRANT_START_TIMER && award.next==FC_GRANT_ACTIVE);
    assert(fc_grant_show_item(award.next) && fc_grant_due(award.timer));
    assert(fc_grant_due(fc_grant_countdown(award.timer,0)));
    assert(!fc_grant_due(401) && !fc_grant_due(399));
    assert(fc_grant_countdown(400,65537)==399 && fc_grant_countdown(0,1)==65535);
    assert(!fc_grant_show_item(FC_GRANT_CLOSING));
    FcGrantEvent closed=fc_grant_event(2u<<1);
    assert(closed.change && closed.mode==4 && !fc_grant_show_item(closed.mode));
    assert(!fc_grant_delay(-1).enabled && !fc_grant_delay(INT16_MIN).enabled);
    assert(fc_grant_delay(0).enabled && fc_grant_rearm(0,0).reset);
    FcGrantDelay delay=fc_grant_delay(120);
    assert(delay.enabled && delay.ticks==36000);
    FcGrantRearm next=fc_grant_rearm(delay.ticks,8);
    assert(!next.reset && next.remaining==35992);
    assert(fc_grant_rearm(next.remaining,35992).reset);
    assert(fc_grant_rearm(next.remaining,35993).reset);
    assert(!fc_grant_rearm(0x80000000u,1).reset);
    for (unsigned i=0;i<=255;i++) {
        assert(fc_grant_show_item(i)==(i==2 || i==5));
        FcGrantSpin spin=fc_grant_spin(i,3);
        assert(spin.reverse==(i>=16));
        assert(fc_hinge_angle(4091,spin.step)==(i>=16?4043:7));
    }
    for (unsigned event=0;event<64;event++) {
        FcGrantEvent first=fc_grant_event(0xffffff81u|(event<<1));
        assert(first.payload==event && first.change==(event==1 || event==2));
    }
}

static void aiming(void) {
    assert(fc_hinge_aim(0,90,0x8000)==FC_HINGE_SPIN);
    assert(fc_hinge_aim(1,-1,0x8000)==FC_HINGE_SPIN);
    assert(fc_hinge_aim(1,0,0x8000)==FC_HINGE_HOLD);
    assert(fc_hinge_aim(1,0,0x4000)==FC_HINGE_TRACK);
    for (unsigned home=0;home<4096;home+=17) {
        for (int delta=-2047;delta<=2048;delta++) {
            uint32_t target=(4096+(int)home+delta)%4096;
            uint32_t distance=fc_hinge_distance(target,home);
            assert(distance==(uint32_t)delta);
            int limited=delta<-768?-768:delta>768?768:delta;
            assert(fc_hinge_limit_yaw(target,home)==(4096+(int)home+limited)%4096u);
            int step=delta<-21?-21:delta>21?21:delta;
            uint32_t move=fc_hinge_motion(distance,7,3);
            assert(fc_hinge_angle(home,move)==(4096+(int)home+step)%4096u);
        }
    }
    assert(fc_hinge_limit_yaw(UINT32_MAX,0)==UINT32_MAX);
    assert(fc_hinge_motion(8,UINT32_MAX,2)==0u-2);
    assert(fc_hinge_motion(-8,UINT32_MAX,2)==2);
    assert(fc_hinge_motion(-8,0x80000001u,2)==0u-2);
    /* Negate before scaling. Even a single fractional step below
       zero rounds down to -1. Pitch stops at the nearer vertical limit. */
    assert(fc_hinge_elevation(1)==UINT32_MAX);
    assert(fc_hinge_elevation(-1)==0);
    assert(fc_hinge_elevation(511*4096)==0u-511);
    assert(fc_hinge_elevation(513*4096)==0u-512);
    assert(fc_hinge_elevation(-513*4096)==512);
    assert(fc_hinge_elevation(0x80000000u)==0u-512);
}

static void speed_and_basis(void) {
    /* 11/4 truncates to 2. Equality at the upper cutoff uses a
       five-unit divisor, so it actually overshoots level pitch. */
    assert(fc_hinge_speed(11,1).pitch==1024);
    assert(fc_hinge_speed(11,2).pitch==1024);
    assert(fc_hinge_speed(11,3).pitch==820);
    assert(fc_hinge_speed(11,9).pitch==0u-409);
    assert(fc_hinge_speed(11,10).pitch==0);
    assert(fc_hinge_speed(11,10).upper==9);
    assert(fc_hinge_speed(0,0).pitch==1024);
    assert(fc_hinge_speed(-9,-5).upper==0u-6);
    assert(fc_hinge_speed(-9,-5).pitch==0);
    /* Truncate the products separately. A single shift after adding
       the two halves would incorrectly produce 1 for forward. */
    FcHingeAxes pair=fc_hinge_rotate(1,1,32768,32768);
    assert(!pair.up && !pair.forward);
    pair=fc_hinge_rotate(-1,1,32768,32768);
    assert(pair.up==UINT32_MAX && pair.forward==UINT32_MAX);
    pair=fc_hinge_rotate(3,-27,65536,0);
    assert(pair.up==27 && pair.forward==3);
    FcHingeRange r=fc_hinge_range(-128,64);
    assert(!r.diagonal && r.parts.major==128 && r.parts.correction==15);
    r=fc_hinge_range(-65,128);
    assert(r.diagonal && r.weighted==9600 && r.parts.major==128 && r.parts.correction==15);
    r=fc_hinge_range(0x80000000u,3);
    assert(!r.diagonal && r.parts.major==3);
}

static void firing(void) {
    /* Staging needs a later animation event. Event 2 arms a commit
       while holding yaw. A subsequent event 3 clears only the hold. */
    uint32_t packet=2|(3<<6);
    FcHingeEvent first=fc_hinge_event(packet),second=fc_hinge_event(packet>>6);
    assert(first.advance && first.yaw==FC_HINGE_FREEZE);
    assert(!second.advance && second.yaw==FC_HINGE_RELEASE);
    assert(fc_hinge_fire(0x8000,2)==FC_HINGE_COMMIT);
    assert(fc_hinge_fire(0x8000,1)==FC_HINGE_WAIT);
    assert(fc_hinge_fire(0x8000,0)==FC_HINGE_BLOCKED);
    assert(fc_hinge_fire(0,0)==FC_HINGE_PROBE);
    for (unsigned event=0;event<64;event++) {
        FcHingeEvent signal=fc_hinge_event(event|(2<<6));
        assert(signal.advance==(event==1 || event==2));
        assert((signal.yaw==FC_HINGE_FREEZE)==(event==2));
        assert((signal.yaw==FC_HINGE_RELEASE)==(event==3));
    }
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        assert(fc_hinge_staged(flags)==!!(flags&128));
        assert(fc_hinge_pose(flags)==(flags&2?FC_HINGE_SPEED:flags&32?FC_HINGE_FIXED:FC_HINGE_AIM));
        assert(fc_hinge_weapon(flags)==(flags&4?FC_HINGE_DISABLED:flags&8?FC_HINGE_PARENT:FC_HINGE_COMPONENT));
    }
}

int main(void) {
    deployment_and_bounds();
    reward_pad();
    aiming();
    speed_and_basis();
    firing();
    return 0;
}
