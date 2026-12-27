/* A synthetic flight over flat terrain. Start where the target selection
   example leaves off. Run real steering, bank history, travel and pose
   for both aircraft classes. Watch what the embedded gun sees. */
#include "gameplay/weapons/impact.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/combat/actor_search.h"
#include "rendering/models/animation.h"
#include "gameplay/physics/floor.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "math/native_rng.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/ai/rewrite_flight.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "math/native_angles.h"
#include "gameplay/ai/sky_captain.h"
#include "math/native_math.h"
#include "math/native_bank.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "resources/native_lifetime.h"

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
enum {
    PLANE=0x2000, TARGET=0x2200, MODEL=0x2400, BOXES=0x2500,
    TABLE=0x3000, ELAPSED=8, ID=0x12340037, REUSED=0x56780037,
    POSITION=PLANE+PC_ACTOR_X, DIRECTION=PLANE+PC_AIRCRAFT_DIRECTION,
    BANK=PLANE+PC_AIRCRAFT_BANK, BASIS=PLANE+PC_ACTOR_BASIS,
    GUN=PLANE+PC_AIRCRAFT_CADENCE, GOAL=PLANE+PC_AIRCRAFT_GOAL,
    COURSE=PLANE+PC_AIRCRAFT_TARGET, SAVED_ID=PLANE+PC_AIRCRAFT_TARGET_ID
};
static uint32_t memory[PC_ACTOR_HEAD/4+1];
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
static unsigned draws,homes,weapons,poses,commands,pitches;
static uint32_t previous_up,command,prior_bank[3];
static void check_vector(uint32_t p,FcVector v) {
    assert(fc_get_u32(p)==v.x && fc_get_u32(p+4)==v.y && fc_get_u32(p+8)==v.z);
}

/* Generate the integer normalization table independently of installed data. */
static void normalization_table(void) {
    fc_set_u32(PC_NORM_TABLE,TABLE);
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        fc_set_u16(TABLE+2*i,fc_norm_table_entry(root,(int)fc_bit_index(root)-10));
    }
}
static void setup(unsigned kind) {
    memset(memory+PLANE/4,0,TABLE-PLANE);
    draws=homes=weapons=poses=commands=pitches=0;
    fc_set_u8(PLANE+PC_ACTOR_CLASS,kind);
    fc_set_u32(PLANE+PC_ACTOR_ID,1);
    fc_set_u32(PLANE+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+PC_MODEL_CONTACT_BOXES,BOXES);
    fc_set_u16(PLANE+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT,288);
    fc_set_u32(PLANE+PC_ACTOR_Y,57344);
    fc_set_u32(DIRECTION+8,65536);
    fc_set_u32(PLANE+PC_AIRCRAFT_UP_Y,32768);
    fc_set_u32(BANK,4000);
    fc_set_u32(BANK+4,(uint32_t)-35);
    fc_set_u32(BANK+8,(uint32_t)-7000);
    fc_set_u32(PLANE+PC_AIRCRAFT_SPEED,fc_flight_speed(9600));
    fc_set_u16(PLANE+PC_AIRCRAFT_STEERING,12288);
    fc_set_u16(PLANE+PC_AIRCRAFT_LOWER,3072);
    fc_set_u16(PLANE+PC_AIRCRAFT_HEIGHT,4096);
    fc_set_u16(PLANE+PC_AIRCRAFT_UPPER,6144);
    fc_set_u32(PLANE+PC_AIRCRAFT_LOWER_SCALE,fc_flight_reciprocal(1024));
    fc_set_u32(PLANE+PC_AIRCRAFT_UPPER_SCALE,fc_flight_reciprocal(2048));
    fc_set_u16(PLANE+PC_AIRCRAFT_SEARCH_TIMER,2*ELAPSED);
    fc_set_u16(PLANE+PC_AIRCRAFT_MOVEMENT_TIMER,2*ELAPSED);
    fc_set_u16(PLANE+PC_AIRCRAFT_LIMIT_X,512);
    fc_set_u16(PLANE+PC_AIRCRAFT_LIMIT_Z,256);
    fc_set_u32(COURSE,TARGET);
    fc_set_u32(TARGET+PC_ACTOR_ID,ID);
    fc_set_u32(SAVED_ID,ID);
    fc_set_u32(TARGET+PC_ACTOR_X,262144);
    fc_set_u32(TARGET+PC_ACTOR_Z,(uint32_t)-131072);
    fc_set_u32(GUN+PC_CADENCE_CONFIG,1);
}

void fc_test_flight_vector(uint32_t actor,const uint32_t destination[3],
                           const uint32_t vector[3],int ready) {
    assert(actor==PLANE);
    if (!ready) {
        ++command;
        uint32_t source=homes?GOAL:TARGET+PC_ACTOR_X;
        for (unsigned i=0;i<3;i++) assert(destination[i]==fc_get_u32(source+4*i));
        assert(fc_get_u32(COURSE)==(homes?0:TARGET) && fc_get_u32(SAVED_ID)==ID);
        return;
    }
    assert(command==1 && commands==poses);
    ++commands;
    assert(vector[0]==expected->command.x && vector[1]==expected->command.y);
    assert(vector[2]==expected->command.z);
    /* Check every lane before damping, then compare the actual published
       bank after the flight-specific Y adjustment. */
    uint32_t input[]={expected->command.x,expected->command.y,expected->command.z};
    fc_smooth_vector_history(input,prior_bank);
    if (expected==&first)
        assert(prior_bank[0]==4536 && prior_bank[1]==741 && prior_bank[2]==0u-6018);
    check_vector(BANK,(FcVector){prior_bank[0],fc_flight_bank_y(prior_bank[1]),prior_bank[2]});
    ++pitches;
    /* The next step limits pitch before normalizing this exact vector.
       Check the limited component and independently predict all three
       components that travel and the embedded weapon must observe. */
    FcVector direction={fc_get_u32(DIRECTION),fc_get_u32(DIRECTION+4),fc_get_u32(DIRECTION+8)};
    FcFlightPitch pitch=fc_flight_pitch((int32_t)direction.y);
    assert(pitch.value==expected->pitch);
    direction.y=(uint32_t)pitch.value;
    assert(fc_normalize(&direction,fc_game_pointer(fc_get_u32(PC_NORM_TABLE))));
    assert(direction.x==expected->direction.x && direction.y==expected->direction.y &&
           direction.z==expected->direction.z);
}

uint32_t fc_random_primary(void) {
    static const unsigned words[]={1026,1021};
    assert(draws<2 && !homes && fc_get_u32(COURSE)==TARGET);
    return words[draws++];
}
void fc_test_home_goal(uint32_t actor,int complete) {
    assert(actor==PLANE && fc_get_u32(COURSE)==TARGET && fc_get_u32(SAVED_ID)==ID);
    assert(fc_get_u32(TARGET+PC_ACTOR_ID)==REUSED);
    if (!complete) return;
    assert(draws==2 && fc_get_u32(COURSE)==TARGET);
    check_vector(GOAL,(FcVector){128,0,-96});
    ++homes;
}
uint32_t fc_flight_height(uint32_t position) {
    assert(position==POSITION);
    return (uint32_t)-4608; /* model clearance brings the floor to zero */
}
static void check_travel(void) {
    check_vector(BANK,expected->bank);
    check_vector(DIRECTION,expected->direction);
    check_vector(POSITION,expected->position);
}
uint8_t fc_update_cadence(uint32_t controller,uint32_t elapsed,uint32_t actor,
                          uint32_t parent,uint32_t commit) {
    assert(controller==GUN && elapsed==ELAPSED && actor==PLANE);
    assert(!parent && commit==1 && !homes && poses==weapons);
    check_travel(); /* the weapon sees travel but still sees the previous pose */
    assert(fc_get_u32(PLANE+PC_AIRCRAFT_UP_Y)==previous_up);
    ++weapons;
    return 0;
}
void fc_test_aircraft_step(uint32_t actor,uint32_t elapsed) {
    assert(actor==PLANE && elapsed==ELAPSED);
}
void fc_test_flight_up(uint32_t actor,const uint32_t up[3]) {
    assert(actor==PLANE && up[1]==fc_get_u32(BANK+4)+8192);
}
void fc_model_point(const void *pose,const void *point,void *out) {
    assert(poses+1==weapons+homes);
    check_travel();
    uint32_t direction[]={expected->direction.x,expected->direction.y,expected->direction.z};
    uint32_t up[]={expected->bank.x,expected->bank.y+8192,expected->bank.z};
    uint32_t basis[9];
    fc_orientation(FC_FORWARD_UP,direction,up,basis,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    for (unsigned i=0;i<9;i++) assert(fc_get_u32(BASIS+4*i)==basis[i]);
    assert((int32_t)fc_get_u32(PLANE+PC_AIRCRAFT_UP_Y)==expected->up_y);
    check_vector(PLANE+PC_ACTOR_FORWARD,expected->direction);
    ++poses;
    assert(pose==fc_game_pointer(PLANE+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(pc_contact_boxes(BOXES,0)));
    assert(out==fc_game_pointer(PLANE+PC_ACTOR_BOUND_CENTER));
}

/* Initialization, landing and captain decisions are outside this motion test. */
uint32_t fc_common_actor_method(FcActorMessage message) { (void)message; abort(); }
void fc_init_cadence(uint32_t settings,uint32_t weapon) {
    (void)settings; (void)weapon; abort();
}
void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,
               volatile uint32_t *sine,volatile uint32_t *cosine) {
    (void)phase; (void)quarter; (void)sine; (void)cosine; abort();
}
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    (void)header; (void)state; (void)forward; (void)index; abort();
}
void fc_set_captain_aim(uint32_t actor,uint32_t target) { (void)actor; (void)target; abort(); }
void fc_refresh_captain_goal(uint32_t actor) { (void)actor; abort(); }
void fc_choose_captain_orders(uint32_t actor) { (void)actor; abort(); }
void fc_retire_actor(uint32_t actor) { (void)actor; abort(); }
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    (void)instance; (void)frame; abort();
}
void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode) {
    (void)selector; (void)actor; (void)overrides; (void)mask; (void)mode;
    abort();
}
void fc_refresh_injury(uint32_t actor,int32_t previous) { (void)actor; (void)previous; abort(); }
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    (void)actor; (void)state; (void)elapsed; (void)selector; abort();
}
uint32_t fc_find_target(uint32_t source,FcTargetQuery query) {
    (void)source; (void)query; abort();
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    (void)point; (void)normal; (void)material; (void)support;
    abort();
}
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    (void)program; (void)event; (void)initial; (void)owner; abort();
}

static void tick(const Sample *sample) {
    expected=sample;
    previous_up=fc_get_u32(PLANE+PC_AIRCRAFT_UP_Y);
    command=0;
    for (unsigned i=0;i<3;i++) prior_bank[i]=fc_get_u32(BANK+4*i);
    unsigned before=poses;
    fc_update_aircraft(PLANE,ELAPSED);
    assert(poses==before+1 && commands==poses && pitches==poses);
    assert(fc_get_u32(PLANE+PC_ACTOR_ID)==1 && fc_get_u32(SAVED_ID)==ID);
    assert(fc_get_u32(COURSE)==(homes?0:TARGET));
}

static void pursue(unsigned kind) {
    setup(kind);
    tick(&first);
    tick(&following);
    assert(!draws && !homes && weapons==2);
    unsigned remaining=kind==FC_CLASS_CAPTAIN?2*ELAPSED:0;
    assert(fc_get_u16(PLANE+PC_AIRCRAFT_SEARCH_TIMER)==remaining);
    assert(fc_get_u16(PLANE+PC_AIRCRAFT_MOVEMENT_TIMER)==remaining);
    printf("%s at (0,57344,0) -> (212,57437,2163) -> (%d,%d,%d)\n",
           kind==FC_CLASS_CAPTAIN?"Sky Captain":"Aircraft",
           (int32_t)fc_get_u32(POSITION),(int32_t)fc_get_u32(POSITION+4),(int32_t)fc_get_u32(POSITION+8));
}

static void reused_slot(void) {
    setup(FC_CLASS_AIRCRAFT);
    tick(&first);
    fc_set_u32(TARGET+PC_ACTOR_ID,REUSED);
    tick(&returning);
    assert(draws==2 && homes==1 && weapons==1);
    assert(fc_get_u8(PLANE+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_RETURNING);
    printf("Replace the target after tick one -> return home, position (%d,%d,%d)\n",
           (int32_t)fc_get_u32(POSITION),(int32_t)fc_get_u32(POSITION+4),(int32_t)fc_get_u32(POSITION+8));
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
    fc_set_u32(PLANE+PC_ACTOR_Y,1);
    fc_set_u32(DIRECTION+8,0);
    fc_set_u32(DIRECTION+4,(uint32_t)-65536);
    tick(&down);
    setup(FC_CLASS_CAPTAIN);
    fc_set_u32(PLANE+PC_ACTOR_Y,81920);
    fc_set_u32(DIRECTION+8,0);
    fc_set_u32(DIRECTION+4,65536);
    tick(&up);
}

int main(void) {
    for (unsigned i=0;i*65536<sizeof memory;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t *)memory+i*65536,sizeof memory-i*65536};
    normalization_table();
    pursue(FC_CLASS_AIRCRAFT);
    pursue(FC_CLASS_CAPTAIN);
    reused_slot();
    steep_flight();
    return 0;
}
