/* Component, patrol and aircraft policy without live PC memory or callbacks.
   The combat-aim, compound-linked, compound-update and combat-flight
   fixtures cover the actual fields and order of calls. */
#include "gameplay/combat/native_combat.h"
#include "gameplay/actors/native_compound.h"
#include "gameplay/combat/native_cadence.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include <assert.h>

static void commands(void) {
    for (unsigned code=0;code<=255;++code) {
        enum FcPoseCommand command=fc_pose_command(code);
        if (code>=41 && code<=44) {
            assert(command==FC_POSE_AIM);
            assert(fc_pose_field(code)==code-40);
        } else if (code==45) assert(command==FC_POSE_ENABLE);
        else if (code==46) assert(command==FC_POSE_MODEL);
        else assert(command==FC_POSE_SKIP);
    }
    assert(fc_pose_command(0x129)==FC_POSE_SKIP);
    assert(fc_pose_command(UINT32_MAX)==FC_POSE_SKIP);
    for (unsigned type=0;type<=255;++type)
    for (int slot=-1;slot<=255;++slot)
        assert(fc_pose_model_slot(type,slot,FC_COMPONENT_MODEL_COUNT)==
               (type==30 && slot>=0 && slot<=3));
}

static void modes(void) {
    for (unsigned flags=0;flags<=255;++flags) {
        assert(fc_component_tracks(flags)==!!(flags&5));
        assert(fc_pose_enable(flags,0,4)==(flags|4));
        assert(fc_pose_enable(flags,1,4)==(flags&251));
        assert(fc_pose_enable(flags,255,4)==(flags&251));
        enum FcPoseAction action=fc_pose_action(flags);
        switch (flags&7) {
        case 1: assert(action==((flags&16)?FC_POSE_CADENCE:FC_POSE_SCAN)); break;
        case 2: case 3: assert(action==FC_POSE_SPIN); break;
        default: assert(action==FC_POSE_HOLD); break;
        }
    }
    /* A resumed disable carries the mask in the caller's register. */
    assert(fc_pose_enable(0x20,0,0x84)==0xa4);
}

static void rates(void) {
    for (int rate=INT16_MIN;rate<=INT16_MAX;++rate) {
        int scaled=16*rate/218;
        assert(fc_component_rate(rate,FC_COMPONENT_TRACK_DIVISOR)==
               (uint32_t)(scaled/16-(scaled%16<0)));
        scaled=16*rate/300;
        assert(fc_component_rate(rate,FC_COMPONENT_SPIN_DIVISOR)==
               (uint32_t)(scaled/16-(scaled%16<0)));
        assert(fc_pose_movement(rate,0x80000001u)==(uint32_t)((int64_t)rate*0x80000001u));
        assert(fc_pose_scan_range(rate)==(uint32_t)(rate*16));
    }
}

static void targets(void) {
    const uint32_t identity=0xabcd0123u;
    assert(fc_cadence_same_generation(identity,identity));
    for (unsigned i=0;i<32;++i)
        assert(!fc_cadence_same_generation(identity,identity^(1u<<i)));

    assert(FC_POSE_SCAN_PERIOD==1500);
    assert(fc_pose_countdown(FC_POSE_SCAN_PERIOD,1499)==1);
    assert(fc_pose_countdown(FC_POSE_SCAN_PERIOD,1500)==0);
    assert(fc_pose_countdown(FC_POSE_SCAN_PERIOD,1501)==65535);
    for (unsigned elapsed=0;elapsed<=UINT16_MAX;++elapsed) {
        uint16_t remaining=fc_pose_countdown(1,elapsed);
        assert(remaining==(65537-elapsed)%65536);
        assert(fc_pose_scan_due((int16_t)remaining)==(remaining==0 || remaining>=32768));
    }
    for (unsigned length=99;length<=101;++length) {
        FcPoseDistance d=fc_pose_distance(length,25,20,55);
        assert(d.separation==length-45 && d.in_range==(length<100));
    }
    FcPoseDistance d=fc_pose_distance(5,9,10,-13);
    assert(d.separation==(uint32_t)-14 && d.in_range);
    d=fc_pose_distance(0x80000000u,1,0,0);
    assert(d.separation==INT32_MAX && !d.in_range);
    d=fc_pose_distance(0,0x80000000u,0,0);
    assert(d.separation==0x80000000u && d.in_range);
}

static void yaw(void) {
    for (unsigned heading=0;heading<4096;++heading) {
        assert(fc_pose_reverse(heading)==(heading+2048)%4096);
        for (int offset=-2047;offset<=2048;++offset) {
            uint32_t wanted=(heading+offset)&4095;
            FcPoseYaw target=fc_pose_limit_yaw(heading,wanted);
            int clipped=offset<-768?-768:offset>768?768:offset;
            assert(target.arc==(uint32_t)offset);
            assert(target.yaw==(heading+4096+clipped)%4096);
        }
    }
    /* Inclusive endpoints retain even an unmasked input. */
    assert(fc_pose_limit_yaw(0,4096+768).yaw==4096+768);
    assert(fc_pose_limit_yaw(0,-768).yaw==(uint32_t)-768);
    assert((fc_pose_advance(4095,3,2)&4095)==1);
    assert((fc_pose_advance(1,-3,9)&4095)==4094);
    assert(fc_pose_advance(0,2048,UINT32_MAX)==UINT32_MAX);
}

static void pitch(void) {
    assert(fc_pose_pitch(1)==UINT32_MAX);
    assert(fc_pose_pitch(UINT32_MAX)==0);
    assert(fc_pose_pitch(0x80000000u)==(uint32_t)-512);
    for (int angle=-1024;angle<=1024;++angle) {
        uint32_t fixed=(uint32_t)(-angle*4096);
        uint32_t expected=(uint32_t)(angle<-512?-512:angle>512?512:angle);
        assert(fc_pose_pitch(fixed)==expected);
        assert(fc_pose_pitch(fixed-4095)==expected);
    }
    FcPoseRange axis=fc_pose_range(128,64);
    assert(!axis.rotated && axis.main==128 && axis.side==1 && axis.side_term==15);
    FcPoseRange diagonal=fc_pose_range(-65,-128);
    assert(diagonal.rotated && diagonal.diagonal==2080 && diagonal.weighted==2208);
    assert(diagonal.main==128 && !diagonal.side && diagonal.side_term==15);
}

static void aircraft_clocks(void) {
    /* A reused actor slot can have the same low half of its ID. Both
       controllers compare all 32 bits but own separate pointer pairs. */
    assert(PC_AIRCRAFT_CADENCE+PC_CADENCE_TARGET==184);
    assert(PC_AIRCRAFT_CADENCE+PC_CADENCE_TARGET_ID==188);
    assert(PC_AIRCRAFT_TARGET==200 && PC_AIRCRAFT_TARGET_ID==204);
    assert(PC_AIRCRAFT_MOVEMENT_TIMER==256 && PC_AIRCRAFT_SEARCH_TIMER==258);
    assert(PC_AIRCRAFT_RESET_TIMER==256);
    for (unsigned mode=0;mode<=255;++mode)
        assert(fc_flight_cycles(mode)==(mode==0 || mode==1));
    assert(!fc_flight_due(fc_flight_countdown(7,7)));
    assert(fc_flight_due(fc_flight_countdown(7,8)));
    assert(!fc_flight_due(fc_flight_countdown(0x8000,1)));
    assert(fc_flight_due(fc_flight_countdown(0,0x10001)));

    for (unsigned word=0;word<=UINT16_MAX;++word) {
        uint32_t draw=0xfedc0000u|word;
        assert(fc_flight_search_delay(draw)==900+word%512);
        assert(fc_flight_outside_delay(draw)==1200+word%2048);
        int32_t interval=word<32768?(int32_t)word:(int32_t)word-65536;
        assert(fc_flight_orphan_delay(interval)==(interval>1200?interval:1200));
        /* Signed interval, unsigned quotient and addition to the entire
           incoming word, including cases that wrap the high half. */
        uint32_t base=0xffff0000u|word;
        for (int sample=0;sample<256;++sample) {
            uint32_t bonus=(uint32_t)(sample*interval)/1024;
            assert(fc_flight_delay(base,0x1234ff00u|sample)==base+bonus);
        }
    }

    static const uint16_t delays[]={2100,1950,1800,1650,1500,1350,1200,1050,900,750};
    for (unsigned level=0;level<10;++level) {
        assert(fc_flight_landing_periods(level)==14-level);
        assert(fc_flight_landing_delay(level)==delays[level]);
    }
}

static void pursuit(void) {
    assert(PC_AIRCRAFT_LIMIT_X==270 && PC_AIRCRAFT_LIMIT_Z==268);
    for (unsigned kind=0;kind<=255;++kind) {
        assert(fc_flight_goal(kind,1)==FC_FLIGHT_TARGET);
        assert(fc_flight_goal(kind,0)==(kind==37?FC_FLIGHT_STORED_GOAL:FC_FLIGHT_ORPHAN));
    }
    /* Each axis includes both endpoints. A negative fraction already
       rounds away from the origin. Cross the word and sign boundaries. */
    for (int limit=0;limit<=INT16_MAX;++limit) {
        uint32_t high=UINT32_MAX+limit*256+255;
        uint32_t low=0x80000000u-limit*256;
        FcFlightAxis plus=fc_flight_axis(high,UINT32_MAX);
        FcFlightAxis minus=fc_flight_axis(low,0x80000000u);
        assert(plus.delta==(uint32_t)limit && minus.delta==(uint32_t)-limit);
        assert(plus.distance==(uint32_t)limit && plus.distance==minus.distance);
        assert(fc_flight_within(plus,limit) && fc_flight_within(minus,limit));
        assert(!fc_flight_within(fc_flight_axis(high+1,UINT32_MAX),limit));
        assert(!fc_flight_within(fc_flight_axis(low-1,0x80000000u),limit));
    }
    assert(!fc_flight_within(fc_flight_axis(0,0),-1));
    assert(fc_flight_axis(0,0x80000000u).distance==8388608);
}

static void altitude(void) {
    /* A negative floor and unequal spans. Only the exact lower edge and
       points below it take full upward lift. At the preferred height
       start the upper interval, even though its error is zero. */
    static const struct {
        int32_t y,edge,fixed,slope;
    } cases[]={
        {-40961,-40960, 6144,0}, {-40960,-40960, 6144,0}, {-40959,-40960,0,6143},
        {-32769,-40960,0,0},     {-32768,-16384,0,0},     {-32767,-16384,0,-1},
        {-16385,-16384,0,-6144}, {-16384,-16384,-6144,0}, {-16383,-16384,-6144,0}
    };
    for (unsigned i=0;i<sizeof cases/sizeof *cases;i++) {
        FcFlightBand band=fc_flight_band(-32768,0,cases[i].y);
        assert((int32_t)band.preferred==-32768 && band.lower==(cases[i].y<-32768));
        FcFlightCorrection lift=fc_flight_correction(band,band.lower?-512:1024);
        assert((int32_t)lift.edge==cases[i].edge && lift.fixed_lift==cases[i].fixed);
        if (lift.fixed_lift) continue;
        uint32_t fraction=fc_fixed_product(lift.error,band.lower?8*65536:4*65536);
        assert((int32_t)lift.error==-32768-cases[i].y);
        assert((int32_t)fc_flight_slope(fraction)==cases[i].slope);
    }

    /* Compare after adding a signed halfword to the floor, even when
       that crosses the sign bit. A zero-width upper interval saturates. */
    FcFlightBand wrapped=fc_flight_band(0x7ffffff0u,1,INT32_MIN);
    assert(wrapped.preferred==0x80000000u && !wrapped.lower);
    assert(fc_flight_correction(wrapped,1).fixed_lift==-6144);
    assert(fc_flight_band(0x80000000u,-1,0).lower);
    assert(fc_flight_slope(0x80000000u)==0);
    assert(fc_flight_slope(0x80000020u)==3);
}

static void steering(void) {
    /* The dead zone includes both endpoints. Pitch is limited only
       outside its endpoints. At -32768 both comparisons still run. */
    for (int sign=-1;sign<=1;sign+=2) {
        for (int n=511;n<=513;n++)
            assert((int32_t)fc_flight_vertical(sign*n)==(n==513?sign*n:0));
        for (int n=32767;n<=32769;n++) {
            FcFlightPitch pitch=fc_flight_pitch(sign*n);
            assert(pitch.value==sign*(n>32768?32768:n));
            assert(pitch.compared==(sign*n<-32768?-32768:32768));
        }
    }
    assert(fc_flight_vertical(INT32_MIN)==0);
    assert(fc_flight_vertical(INT32_MIN+1)==0x80000001u);
    for (int y=-17;y<=17;y++) {
        assert((int32_t)fc_flight_bank_y(y)==y-y/4);
        FcFlightTilt tilt=fc_flight_tilt(20,y-20);
        assert((int32_t)tilt.combined==y && (int32_t)tilt.loss==y/8);
        assert((int32_t)tilt.damped==y-y/8);
    }
    FcFlightTilt wrap=fc_flight_tilt(INT32_MAX,1);
    assert(wrap.combined==0x80000000u && wrap.damped==0x90000000u);
}

static void cruise(void) {
    /* The previous up vector sets the gain. At this speed the unscaled
       step is 873 for forward travel and -874 for reverse travel. */
    assert(fc_flight_cruise(0,27962,8)==54);
    assert(fc_flight_cruise(32768,27962,8)==463);
    assert(fc_flight_cruise(-32768,27962,8)==463);
    assert(fc_flight_cruise(65536,27962,8)==873);
    assert(fc_flight_cruise(65536,-27962,8)==(uint32_t)-874);
    /* Exercise truncation of negative loss and both wrapping products. */
    assert(fc_flight_cruise(65673,131072,1)==514);
    assert(fc_flight_cruise(65536,0x40000001,4)==0);
    assert(fc_flight_cruise(65536,0x40000000,1)==(uint32_t)-4194304);
    assert(fc_flight_cruise(0x80000000u,131072,1)==32);
}

static void patrol_cycle(void) {
    assert(!fc_patrol_keeps_action(39,40));
    assert(fc_patrol_keeps_action(40,40));
    assert(fc_patrol_keeps_action(41,40));
    assert(!fc_patrol_keeps_action(42,40));
    assert(fc_patrol_keeps_action(255,254));
    assert(!fc_patrol_keeps_action(0,255));
    for (unsigned mode=0;mode<=255;++mode)
        assert(fc_patrol_speed_and_cadence(mode)==(mode<7 || mode>8));

    assert(fc_patrol_clip_event(0)==FC_PATROL_NO_EVENT);
    assert(fc_patrol_clip_event(1)==FC_PATROL_CHECK_CADENCE);
    assert(fc_patrol_clip_event(2)==FC_PATROL_DISPATCH);
    assert(fc_patrol_clip_event(3)==FC_PATROL_END);
    assert(fc_patrol_clip_event(4)==FC_PATROL_NO_EVENT);
    /* Lower 1 must not run a cadence check before the higher dispatch. */
    uint32_t packed=(2u<<6)|1;
    assert(fc_patrol_clip_event(packed)==FC_PATROL_NO_EVENT);
    assert(fc_patrol_clip_event(packed>>6)==FC_PATROL_DISPATCH);
    assert(fc_patrol_clip_event(UINT32_MAX)==FC_PATROL_NO_EVENT);
}

int main(void) {
    commands();
    modes();
    rates();
    patrol_cycle();
    targets();
    yaw();
    pitch();
    aircraft_clocks();
    pursuit();
    altitude();
    steering();
    cruise();
    return 0;
}
