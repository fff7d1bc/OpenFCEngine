#include <assert.h>
#include <stdio.h>
#include "gameplay/combat/native_health.h"
#include "gameplay/actors/actor_dispatch_rules.h"
#include "gameplay/actors/native_schedsvc.h"
#include "gameplay/player/native_playerbody.h"
#include "gameplay/player/native_recovery.h"
#include "rendering/hud/native_meter.h"
#include "gameplay/actors/rewrite_actor_layout.h"

static void check_health_options(void) {
    /* Scale by exact fractions independent of the production percentages. */
    for (int32_t base=INT16_MIN;base<=INT16_MAX;base++) {
        int32_t bonus=fc_coop_health_bonus(base);
        assert(bonus==(base<0?-((-base)>>1):base>>1));
        for (int coop=0;coop<=1;coop++) {
            int32_t start=base+coop*bonus;
            const int32_t scaled[]={start,5*start/4,3*start/2,32767,start/100};
            const int32_t factor[]={100,125,150,0,1};
            for (unsigned option=0;option<5;option++) {
                FcInitialHealth result=fc_initial_health((uint32_t)start,option);
                assert(result.limit==(scaled[option]>32767?32767:scaled[option]));
                assert(result.protect==(option==3));
                assert(result.hundredths==(uint32_t)(option==3?3276700:factor[option]*start));
            }
        }
    }
    assert(fc_initial_health(101+fc_coop_health_bonus(101),1).limit==188);
    assert(fc_initial_health(UINT32_C(0x80000000),1).limit==-21474836);
}

static void check_meter(void) {
    FcMeter start=fc_meter_create(33,100);
    assert(start.threshold==33 && start.state==FC_METER_LOW);
    assert(start.scale==62914 && start.current==33);
    assert(fc_meter_promotes(33,33));
    assert(!fc_meter_promotes(32,33));
    assert(fc_meter_drop(2,0)==FC_METER_WARN);
    assert(fc_meter_drop(1,0)==FC_METER_DRAINED);
    assert(fc_meter_drop(1,1)==FC_METER_UNCHANGED);
    assert(fc_meter_drop(255,0)==FC_METER_UNCHANGED);
    assert(fc_meter_create(0,0).scale==0);
    assert(fc_meter_create(0,0).state==FC_METER_EMPTY);
    assert(fc_meter_promotes(0,0));
    assert(fc_meter_create(0,-3).state==FC_METER_HIGH);
    for (int n=INT16_MIN;n<=INT16_MAX;n++) {
        uint32_t v=fc_meter_amount((uint32_t)n);
        assert(v==(uint32_t)(n<0?0:n));
        assert(fc_initial_band(v,100)==(n<=0?0:n<=100?1:2));
        assert(fc_meter_promotes(v,100)==(n>=100));
    }
    assert(pc_player_meter(500,0)==584 && pc_player_meter(500,1)==604);
    assert(pc_player_meter(0,UINT32_MAX)==64);
}

static void check_injury_bands(void) {
    /* Zero alone does not trigger a death callback. Both the active
       pass and the terminal clip path test the sign of a halfword. */
    for (unsigned hp=0;hp<=UINT16_MAX;hp++)
        assert(fc_actor_dying((uint16_t)hp)==(hp>=32768));

    /* Check both neighbors and equality at every actor threshold.
       Compare by cross multiplication, including collapsed bands. */
    for (int maximum=INT16_MIN;maximum<=INT16_MAX;maximum++) {
        int limits[3];
        for (int i=0;i<3;i++) {
            int amount=(i+1)*maximum;
            limits[i]=amount/4-(amount%4<0);
        }
        for (int i=0;i<3;i++)
        for (int hp=limits[i]-1;hp<=limits[i]+1;hp++) {
            unsigned band=4*hp<=maximum?0:2*(hp+1)<=maximum?1:4*(hp+1)<=3*maximum?2:3;
            FcHealthReading reading=fc_health_band(hp,maximum);
            assert(reading.band==band && reading.threshold==limits[band<2?band:2]);
        }
    }

    /* Direct calls have signed word arguments. Tripling the maximum
       can cross either end of the range before division by four. */
    assert(fc_health_band(0x1ffffffe,0x2aaaaaaa).band==FC_HEALTH_BAND_HIGH);
    FcHealthReading wrapped=fc_health_band(0x1ffffffe,0x2aaaaaab);
    assert(wrapped.band==FC_HEALTH_BAND_CLEAR && wrapped.threshold==-0x20000000);
    wrapped=fc_health_band(0,-0x40000000);
    assert(wrapped.band==FC_HEALTH_BAND_HIGH && wrapped.threshold==0x10000000);
    assert(fc_health_band(INT32_MIN,INT32_MIN).band==FC_HEALTH_BAND_CRITICAL);
    assert(fc_health_band(INT32_MAX,INT32_MAX).band==FC_HEALTH_BAND_CLEAR);

    for (unsigned before=0;before<4;before++)
    for (unsigned after=0;after<4;after++) {
        assert(!fc_injury_requested(0,before,after));
        assert(fc_injury_requested(0x80000000u,before,after)==(before!=after));
    }
    assert(fc_injury_requested(1,0x10002,2));
    assert(FC_ACTOR_INJURY_PENDING==0x4000);
}

static void check_display(void) {
    /* A full local bar is 96 pixels. A negative opposing value can reach
       the draw call, while the local extent clamps after byte narrowing. */
    FcMeter initial=fc_meter_create(300,300);
    uint32_t product=initial.current*initial.scale;
    assert(fc_meter_fill(product,1).extent==96);
    for (unsigned i=0;i<65536;i++) {
        int32_t signed_word=i<32768?(int32_t)i:(int32_t)i-65536;
        int32_t low=i%256<128?(int32_t)(i%256):(int32_t)(i%256)-256;
        FcMeterFill peer=fc_meter_fill(i<<16,0),own=fc_meter_fill(i<<16,1);
        assert(peer.rounded==(uint32_t)signed_word && peer.extent==low);
        assert(own.rounded==peer.rounded && own.extent==(low<0?0:low));
        assert(own.carry==1);
    }
    assert(fc_meter_fill(32768,1).extent==1 && fc_meter_fill(32768,1).carry==0);
    assert(fc_meter_fill(32767,1).extent==0);
    FcMeterColour full=fc_meter_colour(600,600,1);
    assert(full.ratio==65536 && full.red==64 && full.green==127 && full.blue==64);
    FcMeterColour half=fc_meter_colour(300,600,1);
    assert(half.ratio==32768 && half.red==95 && half.green==79 && half.blue==32);
    FcMeterColour empty=fc_meter_colour(-1,600,1);
    assert(!empty.ratio && empty.red==127 && empty.green==31 && !empty.blue);
    assert((int32_t)fc_meter_colour(-1,600,0).ratio==-109);
    assert(!fc_meter_colour(50,0,1).ratio);
    assert(fc_opposing_warning(33,100) && !fc_opposing_warning(33,99));
}

static void check_hits(void) {
    for (unsigned amount=0;amount<=UINT16_MAX;amount++) {
        assert(fc_hit_positive(FC_HIT_PACKET,amount)==(amount!=0));
        assert(fc_hit_positive(FC_HIT_CONTACT,amount)==(amount!=0 && amount<=32767));
        assert(fc_hit_positive(FC_HIT_IMPACT,amount)==(amount!=0 && amount<=32767));
    }
    for (unsigned k=0;k<=UINT8_MAX;k++) {
        FcHitEffect effect=fc_hit_effect(k);
        assert(effect.mark==((k/2)%16)*16);
        assert(effect.update_kind==(k>=2));
        assert(effect.start_effect==(k==16));
    }
    assert(fc_health_award(80,100,21).proposed==101);
    assert(fc_health_award(80,100,21).applied==100);
    assert(fc_health_award(-1,100,1).applied==0);
    assert(fc_health_award(32767,32767,INT32_MAX).applied==-2147450882);
}

/* A packet first runs the common actor hit. The player adds that amount
   back to the health left by the script. Only then do player protections
   apply. A later pass decides between injury, death and no notice. */
static void final_hit(void) {
    static const struct {
        int amount,script_bonus,protection,restored,final;
        enum FcActiveEvent event;
    } cases[]={
        {10,0, 0,10, 0,FC_ACTIVE_SIGNAL},
        {11,0, 0,10,-1,FC_ACTIVE_DEATH},
        {11,0, 1,10,10,FC_ACTIVE_SIGNAL},
        {11,0,-1,10,-1,FC_ACTIVE_DEATH},
        {11,3, 0,13, 2,FC_ACTIVE_SIGNAL},
        {11,3, 1,13,13,FC_ACTIVE_SIGNAL}
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        FcPlayerPacket packet=fc_pilot_damage_packet(cases[i].amount);
        uint16_t after_script=(uint16_t)(10-cases[i].amount+cases[i].script_bonus);
        uint16_t restored=fc_pilot_undo_common_damage(after_script,packet);
        assert(restored==cases[i].restored);
        FcPlayerDeduction loss=fc_player_deduction(restored,packet.amount,cases[i].protection);
        assert(loss.apply==(cases[i].protection<=0));
        assert((int16_t)loss.remaining==cases[i].final);
        /* Supply a pending injury independently of the hit indicator. */
        FcActiveUpdate update=fc_active_update(loss.remaining,FC_ACTOR_INJURY_PENDING);
        assert(update.event==cases[i].event);
        if (cases[i].protection>=0)
            printf("Hit %d, script +%d, protection %s -> %d health, %s\n",
                   cases[i].amount,cases[i].script_bonus,cases[i].protection?"on":"off",
                   (int16_t)loss.remaining,update.event==FC_ACTIVE_DEATH?"death":"pending injury");
        if (update.event==FC_ACTIVE_SIGNAL)
            assert(fc_active_update(loss.remaining,update.flags).event==FC_ACTIVE_NONE);
    }
    assert(fc_active_update(0,FC_ACTOR_HIT).event==FC_ACTIVE_NONE);
    assert(fc_player_deduction(0xcafe000au,11,0).remaining==0xcafdffffu);
}

static void check_feedback(void) {
    const uint32_t amounts[]={0,1,7,9,10,11,100,65535,419431,838861,UINT32_MAX};
    const int16_t maxima[]={-23,1,100,600,1250,32767};
    const int16_t prior[]={-32768,-1,0,1,449,450,511,512,32767};
    for (unsigned a=0;a<sizeof amounts/sizeof *amounts;a++)
    for (unsigned m=0;m<sizeof maxima/sizeof *maxima;m++)
    for (unsigned p=0;p<sizeof prior/sizeof *prior;p++) {
        uint32_t amount=amounts[a];
        FcDamageFeedback f=fc_damage_feedback(amount,maxima[m],prior[p]);
        int64_t product=((uint64_t)amount*0x1400)&UINT32_MAX;
        if (product>INT32_MAX) product-=INT64_C(0x100000000);
        int64_t result=product/maxima[m]+prior[p];
        if (result>INT32_MAX) result-=INT64_C(0x100000000);
        if (result<INT32_MIN) result+=INT64_C(0x100000000);
        unsigned positive=result>0?(unsigned)result:0;
        assert(f.stored==(positive<450?positive:450));
        assert(fc_damage_shake(f,0)==(positive<512?positive:512));
        assert(fc_damage_shake(f,2)==(positive<512?positive/2:256));
    }
    FcDamageFeedback separate=fc_damage_feedback(9,100,1);
    assert(separate.stored==450 && separate.shake==461);
    assert(fc_damage_shake(separate,1)==230);
}

static void check_recovery(void) {
    const uint32_t elapsed[]={0,1,7,150,1199,1200,1201,65536,UINT32_MAX};
    for (unsigned raw=0;raw<=UINT16_MAX;raw++) {
        int32_t signed_value=raw>=32768?(int32_t)raw-65536:(int32_t)raw;
        FcRespawnPose pose=fc_respawn_pose((int16_t)raw);
        assert(pose.alternate==(raw>=32768));
        assert(pose.heading==(raw>=32768?65536-raw:raw));
        for (unsigned i=0;i<sizeof elapsed/sizeof *elapsed;i++) {
            FcPlayerCountdown step=fc_recovery_countdown(raw,elapsed[i]);
            assert(step.spent==(signed_value>0));
            int64_t after=signed_value;
            if (signed_value>0) after-=elapsed[i];
            assert(step.remaining==(uint16_t)after);
        }
        for (int solo=0;solo<2;solo++) {
            FcLossCredit credit=fc_loss_credit(raw,13,solo);
            assert(credit.credited==(raw%16384==13));
            assert(credit.first==(solo?13:raw%16384));
            assert(credit.second==(solo?raw%16384:13));
            assert(!fc_loss_credit(raw,0x400d,solo).credited);
        }
    }
    FcPlayerCountdown expired=fc_recovery_countdown(2,7);
    assert(expired.spent && expired.remaining==65531);
    assert(!fc_recovery_countdown(expired.remaining,7).spent);
    assert(fc_wait_flags(0x80000000,1)==0x800000a5);
    assert(fc_wait_flags(0x800001a5,0)==0x80000100);
    assert(fc_respawn_delay(0)==150 && fc_respawn_delay(42)==1200);
}

int main(void) {
    check_health_options();
    check_meter();
    check_injury_bands();
    check_display();
    check_hits();
    final_hit();
    check_feedback();
    check_recovery();
}
