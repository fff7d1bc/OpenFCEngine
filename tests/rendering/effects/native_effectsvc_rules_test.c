/* Rules independent of the PC dispatch table and asset memory. */
#include "rendering/effects/native_effectsvc.h"
#include "math/native_integer.h"
#include <assert.h>

static void ranges(void) {
    for (unsigned i=0;i<256;i++) {
        assert(fc_effect_queues(i)==((i&4) && !(i&1)));
        assert(fc_effect_bank_offset(0,i|0x8c1a5400)==4*i);
        assert(fc_effect_bank_offset(1,i|0x8c1a5400)==1024+4*i);
        assert(fc_effect_slot_index(0x00400000u,i)==0x40000000u+i);
        assert(fc_effect_bank_offset(0x00400000u,i)==4*i);
        assert(fc_effect_slot_index(UINT32_MAX,i)==UINT32_C(0xffffff00)+i);
    }
    assert(fc_effect_within_range(0x1ffff));
    assert(!fc_effect_within_range(0x20000));
    assert(fc_effect_within_range(UINT32_MAX));
    FcEffectFalloff fixed=fc_effect_falloff(50,2048);
    assert(fixed.multiplier==104857600);
    assert(fc_fixed_product(fixed.multiplier,2048)==50u<<16);
    FcEffectFalloff annulus=fc_effect_falloff(50,13088);
    assert(annulus.multiplier==16408000);
    assert((fc_fixed_product(annulus.multiplier,13088)>>16)==49);
    assert(fc_effect_falloff(50,-13088).multiplier==0u-annulus.multiplier);
    assert(fc_effect_falloff(-50,-13088).multiplier==annulus.multiplier);
    assert(fc_effect_projection(8192,8192,4096)==4096);
    assert(fc_effect_projection(8192,8192,(uint32_t)-4096)==(uint32_t)-4096);
}

static void expiry(void) {
    FcEffectCountdown step=fc_effect_countdown(29,28,0);
    assert(step.tick && step.difference==1 && !step.expired);
    step=fc_effect_countdown(29,29,0);
    assert(step.tick && !step.difference && step.expired);
    assert(!fc_effect_countdown(0,1,0).tick);
    assert(fc_effect_countdown(0,1,1).expired);
    assert(!fc_effect_countdown(0xffff,1,1).tick);
    assert(fc_effect_period(407)==29);
    assert(!fc_effect_countdown(1,32770,0).expired);
}

static void lifetime(void) {
    for (int limit=-32768;limit<32768;limit++) {
        FcEffectLimit count=fc_effect_limit((int16_t)limit);
        assert(count.decrement==(limit>0) && count.publish==(limit!=1));
        assert(count.remaining==limit-(limit>0));
        assert(fc_effect_period(limit)==(((uint32_t)limit*300u)>>12));
    }
    for (int i=0;i<256;i++) {
        FcEffectRepeat step=fc_effect_repeat((int8_t)i);
        int positive=i && i<128;
        assert(step.decrement==positive && step.last==(i==1));
        assert(step.remaining==i-positive);
        for (int delay=-1;delay<=1;delay++) {
            assert(fc_effect_may_defer((int8_t)i,delay)==(i<128 || delay==1));
            assert(fc_effect_deferred_done(i,delay)==(i==255 || delay<=0));
        }
        for (int j=0;j<256;j++) {
            enum FcEffectStop stop=fc_effect_stop_policy(i,j);
            assert(stop==((i&16)?FC_FX_FORCE_STOP:(j&4)?FC_FX_ASK_STOP:FC_FX_KEEP));
        }
    }
    assert(FC_FX_REMOVE==1 && FC_FX_DELAY_DONE==2 && FC_FX_RENEW==4 && FC_FX_DEFER==8);
    assert(FC_FX_NO_REPEAT==UINT8_MAX && FC_FX_NO_DELAY==UINT16_MAX);
}

static void cancellation(void) {
    for (unsigned mode=0;mode<256;mode++) {
        assert(fc_effect_cancel_action(FC_FX_CANCEL_BY_ID,mode)==
               ((mode&4)?FC_FX_CANCEL_STOP:FC_FX_CANCEL_MARK));
        assert(fc_effect_cancel_action(FC_FX_CANCEL_BY_ACTOR,mode)==
               ((mode&4)?FC_FX_CANCEL_STOP:FC_FX_CANCEL_KEEP));
    }
}

static void listener_selection(void) {
    for (unsigned i=0;i<256;i++) {
        int direct=(i>=61 && i<=68) || (i>=100 && i<=118);
        assert(fc_effect_local_cue(i|0xab00)==direct);
    }
    assert(fc_effect_first_listener(3,4));
    assert(!fc_effect_first_listener(3,3));
    assert(!fc_effect_first_listener(4,3));
    assert(!fc_effect_first_listener(0x20000,0x22000));
    assert(fc_effect_first_listener(0x1ffff,0x20000));
}

int main(void) {
    ranges();
    expiry();
    lifetime();
    cancellation();
    listener_selection();
    return 0;
}
