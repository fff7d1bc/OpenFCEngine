/* Independent vehicle-rule checks with no actor memory or runtime RNG. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/ai/native_travel.h"

static void junctions(void) {
    FcRouteExits exits=fc_route_exits(0x0471ffff,0x7d2b);
    assert(exits.node[0]==17 && exits.node[1]==799);
    assert(exits.node[2]==FC_NODE_UNUSED && exits.node[3]==500);
    assert(FC_NODE_CLOSED==2 && FC_ROUTE_PENDING==-1 && FC_ROUTE_NO_SUCCESSOR==-2);
    assert(FC_ROUTE_UNUSED==-4 && FC_ROUTE_BLOCKED==-3);
    assert(fc_route_revisit(0,0xfe)==-2);
    assert(fc_route_revisit(1,0xfe)==-1);
    assert(fc_route_revisit(0,1)==FC_ROUTE_EVALUATE);
    assert(fc_route_revisit(1,1)==FC_ROUTE_EVALUATE);

    for (unsigned mode=0;mode<16;mode++) {
        uint32_t flags=fc_route_set_mode(0xcf123456,mode);
        assert((flags&0xf0ffffff)==0xc0123456 && fc_route_mode(flags)==mode);
        /* Modes 9 through 15 reuse the selectors for 1 through 7.
           Mode 8 is a separate disabled selector. */
        unsigned selector=fc_route_selector(mode);
        assert(selector+(mode>8?8:0)==mode);
        unsigned policy=fc_route_policy(mode);
        enum FcRouteMethod method=fc_route_method(policy);
        switch (selector) {
        case 0:
            assert(policy==0 && method==FC_ROUTE_DRAW);
            break;
        case 6:
            assert(policy==(mode==6?2u:4u) && method==FC_ROUTE_TO_NODE);
            break;
        case 7: case 8:
            assert(policy==5 && method==FC_ROUTE_DISABLED);
            break;
        default:
            assert(policy==(mode<8?1u:3u) && method==FC_ROUTE_TO_ACTOR);
        }
        int inverted=mode>=9 && mode<=13;
        assert((int32_t)fc_route_projection(2,-3,4,5,mode)==(inverted?7:-7));
        if (fc_route_command(mode+1)==FC_ROUTE_MODE) assert(method!=FC_ROUTE_DISABLED);
    }
    assert(fc_route_direction_score(1,0)==31 && fc_route_direction_score(0,0)==32);
    assert(fc_route_direction_score(1,32)==UINT32_MAX && fc_route_direction_score(0,32)==64);
    assert(fc_route_load(67,0xf2)==16);
    assert(fc_route_load(1,0x0f)==0);
    assert(fc_route_load(UINT32_MAX,1)==UINT32_MAX);
}

/* Upper case visits an exit, lower case publishes it, '*' draws. */
typedef struct {
    int32_t scores[4],best;
    uint32_t draws[3];
    unsigned used,events;
    int leader,mutate;
    char log[16];
} Selection;
static FcRouteOffer observe(void *context,unsigned exit) {
    Selection *s=context;
    assert(exit<4 && s->events<15);
    s->log[s->events++]=(char)('A'+exit);
    return (FcRouteOffer){s->scores[exit],s->best};
}
static uint32_t draw(void *context) {
    Selection *s=context;
    assert(s->used<3 && s->events<15);
    s->log[s->events++]='*';
    if (s->mutate) s->scores[0]=13;
    return s->draws[s->used++];
}
static void choose(void *context,unsigned exit) {
    Selection *s=context;
    assert(exit<4 && s->events<15);
    s->log[s->events++]=(char)('a'+exit);
    s->leader=(int)exit;
    s->best=s->scores[exit];
}
static int check(Selection s,const char *expected,int leader) {
    s.best=FC_ROUTE_UNUSED;
    s.leader=-1;
    FcRouteBallot ballot={&s,observe,draw,choose};
    fc_route_rank(&ballot);
    assert(!strcmp(s.log,expected));
    assert(s.leader==leader);
    return s.leader;
}
static void ballots(void) {
    check((Selection){.scores={INT32_MIN,-4,-3,-2}},"DCBA",-1);
    check((Selection){.scores={-2,-3,-4,-1}},"DdCBA",3);
    check((Selection){.scores={-1,-1,-1,-1},.draws={1,2,3}},"DdC*B*bA*",1);
    check((Selection){.scores={1,2,3,4}},"DdCBA",3);
    check((Selection){.scores={INT32_MAX,2,1,0}},"DdCcBbAa",0);
    check((Selection){.scores={7,7,-1,7},.draws={0,UINT32_MAX}},"DdCB*bA*",1);
    check((Selection){.scores={-2,1,2,2},.draws={3},.mutate=1},"DdC*BAa",0);
}

/* A tank arrives with four links A..D in file order. A returns along the
   last segment, B is closed. In random mode only C and D draw scores. */
static void four_exits(void) {
    Selection s={0};
    s.scores[0]=fc_route_revisit(0,0);
    s.scores[1]=FC_ROUTE_BLOCKED;
    s.scores[2]=(int32_t)fc_route_load(60,1);
    s.scores[3]=(int32_t)fc_route_load(30,0);
    assert(s.scores[2]==30 && s.scores[3]==30);
    /* The ballot reads D first. An even tie draw switches to C. */
    s.draws[0]=0;
    int even=check(s,"DdC*cBA",2);
    s.draws[0]=1;
    int odd=check(s,"DdC*BA",3);
    printf("C and D tied at %d -> even draw takes %c, odd draw takes %c\n",
           (int)s.scores[2],'A'+even,'A'+odd);
    /* With C empty the same score draws need no tie breaker. */
    s.scores[2]=(int32_t)fc_route_load(60,0);
    int clear=check(s,"DdCcBA",2);
    printf("Traffic clears on C -> take %c without a tie draw\n",'A'+clear);
}

static void traffic(void) {
    /* The other half of the byte can change between the read and write.
       Only the nibble computed from the first read is carried forward. */
    for (unsigned byte=0;byte<256;byte++) {
        unsigned count=byte%16;
        FcRouteTraffic leave=fc_route_traffic(byte,0);
        FcRouteTraffic enter=fc_route_traffic(byte,1);
        assert(leave.write==(count!=0) && enter.write==(count!=15));
        if (leave.write) assert(fc_route_update_traffic(0x5d,leave)==0x50+count-1);
        if (enter.write) assert(fc_route_update_traffic(0xa6,enter)==0xa0+count+1);
        /* Leaving then entering the very same node changes an empty
           slot to one. A full slot is decremented before the increment. */
        uint8_t tail=leave.write?fc_route_update_traffic(byte,leave):byte;
        enter=fc_route_traffic(tail,1);
        assert(enter.write && fc_route_update_traffic(tail,enter)==(count?byte:byte+1));
    }
}

static void crossing(void) {
    assert(fc_route_motion(0xffffffaf)==FC_ROUTE_DRIVE);
    assert(fc_route_motion(0x11)==FC_ROUTE_RISING);
    assert(fc_route_motion(0x40)==FC_ROUTE_DESCENDING);
    assert(fc_route_motion(0x50)==FC_ROUTE_PARKED);
    assert(!fc_route_progress(511,2).crossed);
    assert(fc_route_progress(512,2).crossed);
    assert(fc_route_progress(513,2).distance==2);
    assert(fc_route_progress(255,-1).crossed);
    assert(!fc_route_progress(UINT32_MAX,0).crossed);
    assert(fc_route_progress(UINT32_MAX,-1).distance==UINT32_MAX);
    assert(fc_route_progress(0x80000000,INT16_MIN).distance==0xff800000);
    assert(!fc_route_progress(0x80000000,INT16_MIN).crossed);
}

static void turns(void) {
    /* The turn fits within half of either segment and the distance
       still to travel on the current one. */
    assert(fc_route_turn(11,4,15)==5);
    assert(fc_route_turn(11,4,9)==4);
    assert(fc_route_turn(11,8,9)==3);
    assert(fc_route_turn(11,12,9)==0);
    /* Both half-turns have the same masked yaw. The raw difference
       determines the bank sign until the turn crosses that boundary. */
    assert(fc_route_bank(2048)==0u-768);
    assert(fc_route_bank(-2048)==768);
    assert(fc_route_bank(2049)==767);
    assert(fc_route_bank(-2049)==0u-767);
    FcRouteYaw positive=fc_route_yaw(0,2048);
    FcRouteYaw negative=fc_route_yaw(2048,0);
    assert(positive.change==2048 && negative.change==2048);
    assert(positive.difference==2048 && negative.difference==-2048);
    assert(fc_route_yaw(4090,12).change==18);
    assert(fc_route_yaw(12,4090).change==-18);
}

static void corner_speed(void) {
    /* drive_corner_rate uses a 12-bit yaw gap. Both directions must
       produce the same reduction, even near the half-turn boundary. */
    for (uint32_t gap=0;gap<4096;gap++) {
        uint32_t other=4096-gap;
        uint32_t shorter=gap<other?gap:other;
        FcRouteYaw yaw=fc_route_yaw(0,(int16_t)gap);
        assert(yaw.gap==gap);
        assert(yaw.change==(gap<=2048?(int32_t)gap:-(int32_t)other));
        uint32_t turn=fc_drive_limit(yaw.gap);
        assert(turn==(shorter<1024?shorter:1024));

        /* With a speed factor of 2048 out of 4096, a 45-degree bend
           takes the target from 100 to 75. At 90 degrees it reaches 50. */
        uint32_t factor=fc_drive_corner_factor(turn,4096-2048);
        uint32_t target=fc_fixed_product(factor,100);
        assert(target==100*(2048-turn)/2048);
        if (shorter==512) assert(target==75);
        if (shorter>=1024) assert(target==50);
    }
    assert(fc_route_corner_action(0)==FC_CORNER_KEEP);
    assert(fc_route_corner_action(FC_ROUTE_APPROACH)==FC_CORNER_ENTER);
    assert(fc_route_corner_action(FC_ROUTE_DEPART)==FC_CORNER_ENTER);
    assert(fc_route_corner_action(FC_ROUTE_TURN_SPEED|FC_ROUTE_DEPART)==FC_CORNER_KEEP);
    assert(fc_route_corner_action(FC_ROUTE_TURN_SPEED)==FC_CORNER_LEAVE);
}

static void steering(void) {
    /* The reciprocal is rounded before multiplying. Even 3 / 6 is
       a step below one half. Odd lengths first lose their low bit. */
    assert(fc_route_fraction(3,6)==32767);
    assert(fc_route_fraction(3,7)==32767);
    assert(fc_route_fraction(-3,6)==(uint32_t)-32767);
    assert(fc_route_fraction(3,-6)==(uint32_t)-32767);
    assert(fc_route_fraction(-3,-6)==32767);
    assert(fc_route_fraction(7,0)==0 && fc_route_fraction(7,1)==0);

    FcTravelTurn turn=fc_travel_turn(4095,0,1);
    assert(turn.distance==4095 && turn.raw==4096);
    turn=fc_travel_turn(0,4095,1);
    assert(turn.distance==4095 && turn.raw==UINT32_MAX);
    turn=fc_travel_turn(0,2048,1);
    assert(turn.distance==2048 && turn.raw==6);
}

static void velocity(void) {
    uint32_t step=fc_drive_step(20,8).step;
    assert(step==10);
    assert(fc_drive_adjust((FcDriveSpeed){100,75},step)==90);
    assert(fc_drive_adjust((FcDriveSpeed){80,75},step)==75);
    assert(fc_drive_adjust((FcDriveSpeed){70,75},step)==75);
    assert(fc_drive_adjust((FcDriveSpeed){75,75},step)==75);
    assert(fc_drive_adjust((FcDriveSpeed){5,-10},step)==0);
    assert(fc_drive_adjust((FcDriveSpeed){-20,-5},step)==0u-10);
}

int main(void) {
    junctions();
    four_exits();
    ballots();
    traffic();
    crossing();
    turns();
    corner_speed();
    steering();
    velocity();
    return 0;
}
