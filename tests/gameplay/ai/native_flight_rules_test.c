/* Aircraft setup, home selection and Sky Captain recovery. */
#include "gameplay/ai/native_flight.h"
#include <assert.h>
#include <stddef.h>

#define COUNT(a) (sizeof(a)/sizeof((a)[0]))

static void properties(void) {
    /* Velocity truncates toward zero. The interval uses an arithmetic
       shift, so a fractional negative result rounds down instead. */
    for (int32_t value=INT16_MIN;value<=INT16_MAX;++value) {
        int32_t ticks=value*300;
        int32_t interval=(ticks-(ticks<0?255:0))/256;
        assert(fc_flight_interval(value)==(uint32_t)interval);
        assert(fc_flight_speed(value)==(uint32_t)(value*4096/300));
    }

    /* The altitude spans are differences of two signed halfwords. Inverted
       limits produce a large unsigned divisor and a zero quotient. */
    for (int32_t span=-65535;span<=65535;++span) {
        uint32_t reciprocal=span>0?0x10000000u/(uint32_t)span:0;
        assert(fc_flight_reciprocal(span)==reciprocal);
    }
}

static void spawn(void) {
    for (unsigned movement=0;movement<=UINT8_MAX;++movement) {
        assert(fc_flight_initial_movement(movement)==(movement==2?1:movement));
        assert(fc_flight_uses_pursuit_interval(movement)==(movement==0));
    }

    /* The two altitude options are independent of X/Z overrides and
       repositioning. Setting both selects the high start. */
    static const enum FcFlightAltitude heights[]={
        FC_FLIGHT_AT_HEIGHT, FC_FLIGHT_ABOVE_HEIGHT,
        FC_FLIGHT_ON_FLOOR, FC_FLIGHT_ABOVE_HEIGHT
    };
    for (unsigned flags=0;flags<=UINT8_MAX;++flags) {
        assert((flags&FC_FLIGHT_SPAWN_AT_GOAL)==(flags&1));
        assert((flags&FC_FLIGHT_SPAWN_OVERRIDE_XZ)==(flags&8));
        assert(fc_flight_spawn_altitude(flags)==heights[(flags>>1)&3]);
    }
}

static void home_selection(void) {
    for (unsigned movement=0;movement<=UINT8_MAX;++movement)
        assert(fc_flight_home_checks_class(movement)==(movement!=3));
    for (unsigned kind=0;kind<=UINT8_MAX;++kind)
        assert(fc_flight_class_roams(kind)==(kind!=37));

    static const int32_t radii[]={INT16_MIN,-9,-1,0,1,7,8,INT16_MAX};
    for (size_t i=0;i<COUNT(radii);++i) {
        for (int32_t sample=0;sample<2048;++sample) {
            int32_t delta=(sample-1024)*radii[i];
            uint32_t expected=(uint32_t)((delta-(delta<0?7:0))/8);
            assert(fc_flight_offset(sample,radii[i])==expected);
            assert(fc_flight_offset(0xfffff800u|sample,radii[i])==expected);
        }
    }
}

static void thresholds(void) {
    /* A negative odd threshold rounds down when halved. */
    for (int32_t limit=INT16_MIN;limit<=INT16_MAX;++limit) {
        int32_t half=(limit-(limit<0))/2;
        assert(fc_flight_threshold(limit,0)==(uint32_t)limit);
        assert(fc_flight_threshold(limit,1)==(uint32_t)half);
        assert(fc_flight_threshold(limit,2)==(uint32_t)half);
        assert(fc_flight_threshold(limit,3)==(uint32_t)limit);
    }
    /* An odd smaller component contributes its upper half to range. */
    assert(fc_flight_range(83,16341).range==16383);
    assert(fc_flight_range(-1,-16383).range==16384);
    assert(fc_flight_at_home(16383) && !fc_flight_at_home(16384));
    assert(fc_flight_at_home(UINT32_MAX));
}

static void destinations(void) {
    /* A failed query ignores the output word. A tied pickup preserves
       the old goal, yet steering is still checked before testing the tie. */
    static const struct {
        uint32_t home;
        bool found;
        uint32_t pickup;
        FcFlightRecovery action;
        bool steering,clock;
    } cases[]={
        {81919,false,UINT32_MAX,FC_FLIGHT_GO_HOME,true,false},
        {81920,false,0,FC_FLIGHT_GO_HOME,false,false},
        {54000,true,0,FC_FLIGHT_HEAL,true,true},
        {54000,true,4095,FC_FLIGHT_HEAL,true,true},
        {54000,true,4096,FC_FLIGHT_SEEK_PICKUP,true,false},
        {54000,true,53999,FC_FLIGHT_SEEK_PICKUP,true,false},
        {54000,true,54000,FC_FLIGHT_KEEP_GOAL,true,true},
        {54000,true,54001,FC_FLIGHT_KEEP_GOAL,true,true},
        {54000,true,81920,FC_FLIGHT_KEEP_GOAL,false,true},
        {90000,true,81919,FC_FLIGHT_SEEK_PICKUP,true,false},
        {90000,true,81920,FC_FLIGHT_SEEK_PICKUP,false,false},
        {90000,true,UINT32_MAX,FC_FLIGHT_HEAL,true,true}
    };
    for (unsigned i=0;i<COUNT(cases);++i) {
        FcFlightApproach a=fc_flight_approach(cases[i].home,cases[i].found,cases[i].pickup);
        assert(a.action==cases[i].action && a.check_steering==cases[i].steering);
        assert(fc_flight_service_strategy(a.action)==cases[i].clock);
    }
}

static void timing(void) {
    /* Both heals clear the timer. Only a positive ordinary delta makes
       strategy immediately due. A zero result is still waiting. */
    assert(!fc_flight_due(fc_flight_countdown(0,0)));
    assert(fc_flight_due(fc_flight_countdown(0,8)));
    assert(!fc_flight_due(fc_flight_countdown(8,8)));
    static const uint32_t elapsed[]={0,1,8,32768,65535,65536,UINT32_MAX};
    for (unsigned word=0;word<=UINT16_MAX;++word)
    for (unsigned i=0;i<COUNT(elapsed);++i) {
        uint32_t left=(word+65536-elapsed[i]%65536)%65536;
        uint16_t timer=fc_flight_countdown(word,elapsed[i]);
        assert(timer==left && fc_flight_due(timer)==(left>=32768));
    }
    for (unsigned level=0;level<10;++level) {
        uint32_t base=848-80*level;
        assert(fc_flight_cooldown(level)==base);
        assert(fc_flight_boost(level)==(level<4?4u:level<8?3u:2u));
        for (unsigned mode=0;mode<4;++mode)
        for (unsigned draw=0;draw<512;++draw) {
            FcFlightReload r=fc_flight_reload(base,mode,draw);
            assert(r.jitter==draw%(mode==2?32:256));
            assert(r.delay==(mode==2?base-r.jitter:base+r.jitter));
        }
    }
}

/* Follow a single decision clock across two updates. The next interval
   uses the mode from before the decision, even if strategy changes it. */
static void strategy_clock(void) {
    assert(!fc_flight_service_strategy(FC_FLIGHT_GO_HOME));
    assert(fc_flight_service_strategy(FC_FLIGHT_KEEP_GOAL));
    uint16_t timer=fc_flight_countdown(8,8);
    assert(!fc_flight_due(timer));
    timer=fc_flight_countdown(timer,1);
    assert(timer==UINT16_MAX && fc_flight_due(timer));
    assert(!fc_flight_due(fc_flight_countdown(0x8000,1)));

    uint32_t base=fc_flight_cooldown(7); /* displayed level 8 */
    FcFlightReload patrol=fc_flight_reload(base,FC_SKY_PATROL,35);
    FcFlightReload defense=fc_flight_reload(base,FC_SKY_DEFEND,35);
    assert(base==288 && patrol.delay==323 && defense.delay==285);
}

int main(void) {
    properties();
    spawn();
    home_selection();
    thresholds();
    destinations();
    timing();
    strategy_clock();
    return 0;
}
