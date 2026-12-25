/* A synthetic flight over flat terrain. Start where the target selection
   example leaves off. Run real steering, bank history, travel and pose
   for both aircraft classes. Watch what the embedded gun sees. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/rewrite_flight.h"
#include "gameplay/combat/rewrite_combat.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "math/native_math.h"
#include "math/rewrite_adapter.h"
#include "math/rewrite_spatial.h"
#include "math/rewrite_vector.h"
#include "resources/native_lifetime.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_cur_func;
ptrdiff_t g_mem_base;
enum {
    STACK=0x1000, PLANE=0x2000, TARGET=0x2200, MODEL=0x2400, BOXES=0x2500,
    TABLE=0x3000, ROOT_TABLE=0x4a2b58, ELAPSED=8, ID=0x12340037, REUSED=0x56780037,
    POSITION=PLANE+PC_ACTOR_X, DIRECTION=PLANE+PC_AIRCRAFT_DIRECTION,
    BANK=PLANE+PC_AIRCRAFT_BANK, BASIS=PLANE+PC_ACTOR_BASIS,
    GUN=PLANE+PC_AIRCRAFT_CADENCE, GOAL=PLANE+PC_AIRCRAFT_GOAL,
    COURSE=PLANE+PC_AIRCRAFT_TARGET, SAVED_ID=PLANE+PC_AIRCRAFT_TARGET_ID
};
static uint32_t memory[ROOT_TABLE/4+1];
typedef struct {
    FcVector command,bank;
    int32_t pitch;
    FcVector direction,position;
    int32_t up_y;
} Sample;

/* Both classes first pursue the same target. On the next tick its
   slot can still contain that target, or a new ID with identical low bits. */
static const Sample first={
    {6144,3072,-3072}, {4536,556,-6018}, 2688,
    {6408,2803,65148}, {212,57437,2163}, 56943
};
static const Sample following={
    {6138,3037,-3123}, {4936,882,-5295}, 2555,
    {12950,5274,64022}, {923,57726,5679}, 55368
};
static const Sample returning={
    {-252,3037,-6777}, {3339,882,-6208}, 5110,
    {6847,5683,64926}, {588,57749,5729}, 60300
};
static const Sample *expected;
static unsigned draws,homes,weapons,poses,commands;
static uint32_t previous_up;
static uint32_t arg(unsigned n) { return MEM32(g_esp+4*n); }
static void check_vector(uint32_t p,FcVector v) {
    assert(MEM32(p)==v.x && MEM32(p+4)==v.y && MEM32(p+8)==v.z);
}

/* Generate the normalization table with the same integer operations as
   fc_guest_normtableinit. No data or random seed from the game is needed. */
static void normalization_table(void) {
    MEM32(ROOT_TABLE)=TABLE;
    for (unsigned i=0;i<1024;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        MEM16(TABLE+2*i)=fc_norm_table_entry(root,(int)fc_bit_index(root)-10);
    }
}
static void setup(unsigned kind) {
    memset(memory+PLANE/4,0,TABLE-PLANE);
    draws=homes=weapons=poses=commands=0;
    MEM8(PLANE+PC_ACTOR_CLASS)=kind;
    MEM32(PLANE+PC_ACTOR_ID)=1;
    MEM32(PLANE+PC_ACTOR_MODEL)=MODEL;
    MEM32(MODEL+PC_MODEL_CONTACT_BOXES)=BOXES;
    MEM16(PLANE+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)=288;
    MEM32(PLANE+PC_ACTOR_Y)=57344;
    MEM32(DIRECTION+8)=65536;
    MEM32(PLANE+PC_AIRCRAFT_UP_Y)=32768;
    MEM32(BANK)=4000;
    MEM32(BANK+4)=(uint32_t)-35;
    MEM32(BANK+8)=(uint32_t)-7000;
    MEM32(PLANE+PC_AIRCRAFT_SPEED)=fc_flight_speed(9600);
    MEM16(PLANE+PC_AIRCRAFT_STEERING)=12288;
    MEM16(PLANE+PC_AIRCRAFT_LOWER)=3072;
    MEM16(PLANE+PC_AIRCRAFT_HEIGHT)=4096;
    MEM16(PLANE+PC_AIRCRAFT_UPPER)=6144;
    MEM32(PLANE+PC_AIRCRAFT_LOWER_SCALE)=fc_flight_reciprocal(1024);
    MEM32(PLANE+PC_AIRCRAFT_UPPER_SCALE)=fc_flight_reciprocal(2048);
    MEM16(PLANE+PC_AIRCRAFT_SEARCH_TIMER)=2*ELAPSED;
    MEM16(PLANE+PC_AIRCRAFT_MOVEMENT_TIMER)=2*ELAPSED;
    MEM16(PLANE+PC_AIRCRAFT_LIMIT_X)=512;
    MEM16(PLANE+PC_AIRCRAFT_LIMIT_Z)=256;
    MEM32(COURSE)=TARGET;
    MEM32(SAVED_ID)=MEM32(TARGET+PC_ACTOR_ID)=ID;
    MEM32(TARGET+PC_ACTOR_X)=262144;
    MEM32(TARGET+PC_ACTOR_Z)=(uint32_t)-131072;
    MEM32(GUN+PC_CADENCE_CONFIG)=1;
}

void FC_ENTRY(fc_guest_distance3)(void) { fc_guest_distance3(); }
void FC_ENTRY(fc_guest_exponent)(void) { fc_guest_exponent(); }
void FC_ENTRY(fc_guest_inverse)(void) { fc_guest_inverse(); }
void FC_ENTRY(fc_guest_cross)(void) { fc_guest_cross(); }
void FC_ENTRY(fc_guest_capvector)(void) { fc_guest_capvector(); }
void FC_ENTRY(fc_guest_normalize)(void) {
    /* The pitch limit applies before normalizing the direction. */
    if (arg(1)==DIRECTION) assert((int32_t)MEM32(DIRECTION+4)==expected->pitch);
    fc_guest_normalize();
}
void FC_ENTRY(fc_guest_scale_xyz)(void) { fc_guest_scale_xyz(); }

void FC_ENTRY(fc_guest_rng_draw_primary)(void) {
    static const unsigned words[]={1026,1021};
    assert(draws<2 && !homes && MEM32(COURSE)==TARGET);
    g_eax=words[draws++];
    g_esp+=4;
}
void FC_ENTRY(fc_guest_homepoint)(void) {
    assert(arg(1)==PLANE && MEM32(COURSE)==TARGET && MEM32(SAVED_ID)==ID);
    assert(MEM32(TARGET+PC_ACTOR_ID)==REUSED);
    fc_guest_homepoint();
    assert(draws==2 && MEM32(COURSE)==TARGET);
    check_vector(GOAL,(FcVector){128,0,-96});
    ++homes;
}
void FC_ENTRY(fc_guest_ground_separation)(void) {
    uint32_t source=homes?GOAL:TARGET+PC_ACTOR_X;
    assert(arg(2)==POSITION);
    for (unsigned i=0;i<12;i+=4) assert(MEM32(arg(1)+i)==MEM32(source+i));
    assert(MEM32(COURSE)==(homes?0:TARGET) && MEM32(SAVED_ID)==ID);
    fc_guest_ground_separation();
}
void FC_ENTRY(fc_guest_flightheight)(void) {
    assert(arg(1)==POSITION);
    g_eax=(uint32_t)-4608; /* model clearance brings the floor to zero */
    g_esp+=4;
}
void FC_ENTRY(fc_guest_smooth_vector_history)(void) {
    assert(arg(2)==BANK && commands==poses);
    ++commands;
    check_vector(arg(1),expected->command);
    fc_guest_smooth_vector_history();
    if (expected==&first) check_vector(BANK,(FcVector){4536,741,-6018});
}
static void check_travel(void) {
    check_vector(BANK,expected->bank);
    check_vector(DIRECTION,expected->direction);
    check_vector(POSITION,expected->position);
    assert(MEM32(PLANE+PC_AIRCRAFT_UP_Y)==previous_up);
}
void FC_ENTRY(fc_guest_cadenceupdate)(void) {
    assert(arg(1)==GUN && arg(2)==ELAPSED && arg(3)==PLANE);
    assert(!arg(4) && arg(5)==1 && !homes && poses==weapons);
    check_travel(); /* the weapon sees travel but still sees the previous pose */
    ++weapons;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_forward_up)(void) {
    assert(arg(1)==DIRECTION && arg(3)==BASIS && poses+1==weapons+homes);
    check_travel();
    assert(MEM32(arg(2)+4)==MEM32(BANK+4)+8192);
    fc_guest_forward_up();
}
void FC_ENTRY(fc_guest_model_point)(void) {
    assert(arg(1)==BASIS && arg(2)==pc_contact_boxes(BOXES,0));
    assert(arg(3)==PLANE+PC_ACTOR_BOUND_CENTER);
    assert((int32_t)MEM32(PLANE+PC_AIRCRAFT_UP_Y)==expected->up_y);
    check_vector(PLANE+PC_ACTOR_FORWARD,expected->direction);
    ++poses;
    g_esp+=4;
}

#define UNREACHED(child) void child(void) { abort(); }
UNREACHED(FC_ENTRY(fc_guest_frame_bounds))
UNREACHED(FC_ENTRY(fc_guest_impactrequest))
UNREACHED(FC_ENTRY(fc_guest_healthrefresh))
UNREACHED(FC_ENTRY(fc_guest_clip_step))
UNREACHED(FC_ENTRY(fc_guest_find_actor_by_id))
UNREACHED(FC_ENTRY(fc_guest_selectactor))
UNREACHED(FC_ENTRY(fc_guest_floorquery))
UNREACHED(FC_ENTRY(fc_guest_mission_expression))
UNREACHED(FC_ENTRY(fc_guest_advance_coarse))

static void tick(const Sample *sample) {
    expected=sample;
    g_esp=STACK;
    MEM32(STACK+4)=FC_ACTOR_TICK_METHOD;
    MEM32(STACK+8)=PLANE;
    MEM32(STACK+12)=ELAPSED;
    previous_up=MEM32(PLANE+PC_AIRCRAFT_UP_Y);
    unsigned before=poses;
    fc_guest_flightstep();
    assert(g_esp==STACK+4 && poses==before+1 && commands==poses);
    assert(MEM32(PLANE+PC_ACTOR_ID)==1 && MEM32(SAVED_ID)==ID);
    assert(MEM32(COURSE)==(homes?0:TARGET));
}

static void pursue(unsigned kind) {
    setup(kind);
    tick(&first);
    tick(&following);
    assert(!draws && !homes && weapons==2);
    unsigned remaining=kind==FC_CLASS_CAPTAIN?2*ELAPSED:0;
    assert(MEM16(PLANE+PC_AIRCRAFT_SEARCH_TIMER)==remaining);
    assert(MEM16(PLANE+PC_AIRCRAFT_MOVEMENT_TIMER)==remaining);
    printf("%s at (0,57344,0) -> (212,57437,2163) -> (%d,%d,%d)\n",
           kind==FC_CLASS_CAPTAIN?"Sky Captain":"Aircraft",
           (int32_t)MEM32(POSITION),(int32_t)MEM32(POSITION+4),(int32_t)MEM32(POSITION+8));
}

static void reused_slot(void) {
    setup(FC_CLASS_AIRCRAFT);
    tick(&first);
    MEM32(TARGET+PC_ACTOR_ID)=REUSED;
    tick(&returning);
    assert(draws==2 && homes==1 && weapons==1);
    assert(MEM8(PLANE+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_RETURNING);
    printf("Replace the target after tick one -> return home, position (%d,%d,%d)\n",
           (int32_t)MEM32(POSITION),(int32_t)MEM32(POSITION+4),(int32_t)MEM32(POSITION+8));
}

static void steep_flight(void) {
    /* The negative step crosses the floor. The weapon must see Y=0.
       On the climb, a downward command does not cancel the old pitch. */
    static const Sample down={
        {6144,6144,-3072}, {4536,1132,-6018}, -32768,
        {12030,-64160,-6015}, {399,0,-200}, 12528
    };
    static const Sample up={
        {6144,-3072,-3072}, {4536,-597,-6018}, 32768,
        {12030,64160,-6015}, {399,84050,-200}, -11196
    };
    setup(FC_CLASS_AIRCRAFT);
    MEM32(PLANE+PC_ACTOR_Y)=1;
    MEM32(DIRECTION+8)=0;
    MEM32(DIRECTION+4)=(uint32_t)-65536;
    tick(&down);
    setup(FC_CLASS_CAPTAIN);
    MEM32(PLANE+PC_ACTOR_Y)=81920;
    MEM32(DIRECTION+8)=0;
    MEM32(DIRECTION+4)=65536;
    tick(&up);
}

int main(void) {
    g_mem_base=(ptrdiff_t)memory;
    normalization_table();
    pursue(FC_CLASS_AIRCRAFT);
    pursue(FC_CLASS_CAPTAIN);
    reused_slot();
    steep_flight();
    return 0;
}
