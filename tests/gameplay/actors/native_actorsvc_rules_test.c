#include <assert.h>
#include "gameplay/actors/native_actorsvc.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/actors/actor_dispatch_rules.h"
#include "gameplay/actors/rewrite_part_layout.h"

enum { SHOT=1, SOURCE, OTHER };
static uint8_t kinds[4],teams[4];
static uint16_t numbers[4];
static unsigned team_reads,number_reads;

static uint8_t actor_class(uint32_t actor) {
    assert(actor<=OTHER);
    return kinds[actor];
}
static uint8_t team(uint32_t actor) {
    assert(actor==(team_reads?SHOT:OTHER));
    ++team_reads;
    return teams[actor];
}
static uint16_t number(uint32_t actor) {
    assert(actor==(number_reads?SOURCE:OTHER));
    ++number_reads;
    return numbers[actor];
}
static uint32_t proxy_owner(uint32_t actor) {
    assert(actor==SOURCE && kinds[actor]==18);
    return 40;
}
static uint32_t part_owner(uint32_t actor) {
    assert(actor==SOURCE && kinds[actor]==21);
    return 41;
}
static void check_filter(uint32_t source,uint32_t other,enum FcShotDecision decision,
                         uint16_t detail,unsigned team_count,unsigned number_count) {
    static const FcShotActors actors={actor_class,team,number,proxy_owner,part_owner};
    team_reads=number_reads=0;
    FcShotFilter result=fc_shot_filter(&actors,SHOT,source,other);
    assert(result.decision==decision && result.detail==detail);
    assert(team_reads==team_count && number_reads==number_count);
}
static void check_candidates(void) {
    /* A rejected parent can be outside the set safe to dereference. */
    kinds[SOURCE]=18;
    check_filter(SOURCE,40,FC_SHOT_PARENT,18,0,0);
    kinds[SOURCE]=21;
    check_filter(SOURCE,41,FC_SHOT_PARENT,21,0,0);

    kinds[OTHER]=2;
    teams[SHOT]=teams[OTHER]=255;
    check_filter(SOURCE,OTHER,FC_SHOT_SAME_TEAM,255,2,0);
    check_filter(0,OTHER,FC_SHOT_SAME_TEAM,255,2,0);
    teams[OTHER]=0;
    check_filter(0,OTHER,FC_SHOT_ACCEPT,0,2,0);
    numbers[SOURCE]=0xc123;
    numbers[OTHER]=0x123;
    check_filter(SOURCE,OTHER,FC_SHOT_SAME_NUMBER,0xc000,2,2);
    numbers[OTHER]=0x124;
    check_filter(SOURCE,OTHER,FC_SHOT_ACCEPT,0,2,2);

    /* Other classes need no team lookup. Ignore either number tag
       independently and keep every one of the fourteen identity bits. */
    kinds[OTHER]=7;
    for (unsigned bit=0;bit<16;++bit) {
        uint16_t change=1u<<bit;
        numbers[OTHER]=numbers[SOURCE]^change;
        if (bit>=14) check_filter(SOURCE,OTHER,FC_SHOT_SAME_NUMBER,change,0,2);
        else check_filter(SOURCE,OTHER,FC_SHOT_ACCEPT,0,0,2);
    }
    check_filter(0,0,FC_SHOT_SOURCE,0,0,0);
}

static void check_falloff(int16_t strength,uint32_t distance,int16_t range,
                          uint32_t loss,uint32_t remainder) {
    FcShotFalloff result=fc_shot_falloff(strength,distance,range);
    assert(result.loss==loss && result.remainder==remainder);
}
static void check_blast(void) {
    for (int32_t n=INT16_MIN;n<=INT16_MAX;++n)
        assert(fc_shot_world(n)==(uint32_t)(n*256));
    /* Three sub-unit squares round down independently. */
    FcShotTerms terms=fc_shot_terms(255,-255,255);
    assert(!terms.x && !terms.y && !terms.z);
    terms=fc_shot_terms(-511,INT32_MIN,INT32_MAX);
    assert(terms.x==3 && !terms.y && terms.z==0xffff0000u);

    check_falloff(25,255,3,0,0);
    check_falloff(25,0x8ff,3,66,2);
    check_falloff(200,0x4000,64,200,0);
    check_falloff(200,0x4100,64,203,8);
    check_falloff(200,0x1000,-1,0,3200);
    check_falloff(-1,256,3,0x55555555,0);
    check_falloff(-1,256,-1,1,0);
    check_falloff(INT16_MAX,UINT32_MAX,127,0x2020306,7);
    check_falloff(INT16_MAX,256,0,0,0);
}

static void check_terminal(void) {
    /* The three class 5 bytes overlap one attachment pointer on classes
       20 and 28. The route and clock precede that class-specific tail. */
    assert(PC_TERMINAL_CLIP==344 && PC_ANIMATED_COLOR==345 && PC_TERMINAL_STATE==346);
    assert(PC_ACTOR_PARTS==344 && PC_ANIMATED_BYTES==348);
    assert(PC_ANIMATED_CLOCK+PC_ANIM_FRAME==212 && PC_ANIMATED_ROUTE_FLAGS==280);
    assert(fc_terminal_death(0)==FC_TERMINAL_START);
    assert(fc_terminal_death(1)==FC_TERMINAL_HOLD);
    for (unsigned state=2;state<=UINT8_MAX;state++)
        assert(fc_terminal_death(state)==FC_TERMINAL_DELEGATE);
    for (unsigned kind=0;kind<=UINT8_MAX;kind++) {
        assert(fc_terminal_event(kind,6)==(kind==5));
        assert(fc_terminal_event(kind,7)==(kind==5));
    }
    for (unsigned packet=0;packet<=UINT8_MAX;packet++) {
        assert(fc_terminal_event(5,packet)==(packet==6 || packet==7));
        assert(!fc_terminal_event(5,0x100|packet));
        assert(!fc_terminal_event(5,0x80000000u|packet));
    }
}

static void check_fall(void) {
    assert(PC_ANIMATED_ROUTE+PC_ROUTE_HEIGHT==258);
    assert(PC_ANIMATED_ROUTE+PC_ROUTE_PITCH==304 && PC_ANIMATED_ROUTE+PC_ROUTE_BANK_AMOUNT==310);
    assert(PC_FALL_RATE==170 && PC_FALL_SPEED==172 && PC_FALL_PITCH==176 && PC_FALL_ROLL==180);
    assert(fc_fall_admission(0)==FC_FALL_DRAW);
    assert(fc_fall_admission(1)==FC_FALL_HOLD_ZERO);
    assert(fc_fall_admission(2)==FC_FALL_SKIP && fc_fall_admission(3)==FC_FALL_SKIP);
    for (unsigned draw=0;draw<16;draw++) {
        assert(fc_fall_accepted(draw)==(draw<=11));
        assert(fc_fall_accepted(0xfffffff0u|draw)==(draw<=11));
    }
    /* Check every signed bank angle and all low-bit outcomes of the
       second draw. The extra write occurs only at zero, for +2 and +4. */
    for (int32_t bank=INT16_MIN;bank<=INT16_MAX;bank++) {
        for (unsigned draw=0;draw<4;draw++) {
            FcFallStep step=fc_fall_step(bank,0xfffffffcu|draw);
            int rate=draw+1;
            int reverse=bank>2048 || (bank==0 && (rate==1 || rate==3));
            assert(step.rate==(uint32_t)(reverse?-rate:rate));
            assert(step.repeat==(bank==0 && (rate==2 || rate==4)));
        }
    }
}

static void check_part_definitions(void) {
    /* A request and its local class 21 definition occupy 68 bytes.
       The socket writes a position just before the actor flags. */
    assert(PC_PART_REQUEST_BYTES==16 && PC_PART_FACTORY_BYTES==68);
    assert(PC_PART_REQUEST_METHOD==0 && PC_PART_REQUEST_HOOKS==12);
    assert(PC_HINGE_BUNDLE==4 && PC_HINGE_DEFINITION==8);
    assert(PC_HINGE_DEF_POSITION==8 && PC_PART_DEF_ACTOR_FLAGS==20);
    assert(PC_HINGE_DEF_SPEED==36 && PC_HINGE_DEF_HEADING==40);
    assert(PC_HINGE_DEF_SOCKET==42 && PC_HINGE_DEF_FLAGS==43);
    assert(PC_HINGE_DEF_MODEL_SLOT==44 && PC_HINGE_DEF_PARENT==48);
    assert(PC_HINGE_FLAGS==232 && PC_HINGE_PARENT==236);
    assert(PC_PART_DEF_NUMBER==0 && PC_PART_DEF_CLASS==4);
    assert(PC_PART_DEF_HEALTH==24 && PC_PART_DEF_CONTACT_DAMAGE==26);
    assert(PC_PART_DEF_TEAM==28 && PC_PART_DEF_GROUP==29 && PC_PART_DEF_BYTE_30==30);
    assert(PC_PART_DEF_DAMAGE_KIND==31 && PC_PART_DEF_BANDS==32 && PC_PART_DEF_CHANNEL==33);
    assert(PC_PART_DEF_ROUTE_FIRST==34 && PC_PART_DEF_ROUTE_SECOND==35);
    assert(PC_OWNER_DEF_SPEED==72 && PC_OWNER_DEF_HEADING==74 && PC_OWNER_DEF_PART_FLAGS==76);
    assert(PC_CARRIER_DEF_BANDS==77 && PC_SQUAD_DEF_BANDS==80);
    assert(PC_PART_MODEL_SLOTS==32 && PC_PART_MODEL_STRIDE==8);
    assert(PC_SQUAD_DEF_CADENCE==68 && PC_SQUAD_CADENCE_STRIDE==16);
    assert(PC_SQUAD_PART_COUNT==115 && PC_ACTOR_PARTS==344 && FC_COMMAND_PART_LIMIT==4);
    assert(PC_CARRIER_BYTES==348 && PC_SQUAD_BYTES==360);

    for (int32_t speed=INT16_MIN;speed<=INT16_MAX;speed++)
        assert(fc_part_speed(speed)==(uint32_t)(speed*256));
    for (unsigned byte=0;byte<=UINT8_MAX;byte++) {
        assert(fc_part_damage_kind(byte)==byte%16);
        assert(fc_part_uses_cadence(byte)==!(byte&4));
        assert(fc_carrier_socket(byte)==((byte%8==2 || byte%8==3)?2u:0u));
    }
    assert(FC_PART_SPAWN_FLAG==16);
    for (unsigned i=0;i<32;i++) {
        uint32_t bit=1u<<i;
        assert(fc_part_inherited_flags(bit)==((i==13 || i==31)?0:bit));
    }
    assert(fc_part_inherited_flags(UINT32_MAX)==0x7fffdfff);
}

static void check_part_owners(void) {
    static const enum FcPartOwnerAction actions[]={
        FC_OWNER_COMMON,FC_OWNER_SIZE,FC_OWNER_INIT,FC_OWNER_DRAW,FC_OWNER_COMMON,
        FC_OWNER_RELEASE,FC_OWNER_TICK,FC_OWNER_COMMON,FC_OWNER_COMMON,FC_OWNER_DAMAGE,
        FC_OWNER_COMMON,FC_OWNER_DAMAGE,FC_OWNER_COMMON,FC_OWNER_COMMON,FC_OWNER_DAMAGE
    };
    for (unsigned i=0;i<=UINT8_MAX;i++) {
        assert(fc_part_owner_action(i)==(i<=14?actions[i]:FC_OWNER_COMMON));
        assert(fc_part_owner_action(i|0x100)==FC_OWNER_COMMON);
        assert(fc_part_attached(i)==!(i%2));
        for (unsigned slot=0;slot<=127;slot++)
            assert(fc_squad_in_span(slot,i)==(i<128 && slot<i));
    }
    assert(fc_part_owner_action(UINT32_MAX)==FC_OWNER_COMMON);
    assert(FC_CARRIER_RELEASE_HEALTH==0xffff && fc_actor_dying(FC_CARRIER_RELEASE_HEALTH));
    /* Toggle each unrelated bit in both records. Copy the hit bit in
       both directions, including when it already matches. */
    for (unsigned i=0;i<32;i++) {
        uint32_t bit=1u<<i;
        for (unsigned hit=0;hit<2;hit++) {
            uint32_t parent=(~bit&0xfdffffffu)|(hit<<25);
            assert(fc_part_hit_flags(parent,bit,FC_ACTOR_HIT)==((bit&0xfdffffffu)|(hit<<25)));
            assert(fc_part_hit_flags(parent,~bit,FC_ACTOR_HIT)==((~bit&0xfdffffffu)|(hit<<25)));
        }
    }
}

int main(void) {
    check_candidates();
    assert(fc_contact_cost(INT16_MIN,1)==2);
    assert(fc_contact_cost(3,-1)==3);
    assert(fc_contact_cost(2,INT16_MAX)==INT16_MAX);
    check_blast();
    check_terminal();
    check_fall();
    check_part_definitions();
    check_part_owners();
    return 0;
}
