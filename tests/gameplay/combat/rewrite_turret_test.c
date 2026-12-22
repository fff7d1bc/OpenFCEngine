/* A stale target triggers a script just before a turret fires. Run the
   class method, pose, inbox and weapon updates. The script, projectile
   dispatcher and model calls below stand in for the rest of the game. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_funcs.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/actors/rewrite_compound.h"
#include "gameplay/combat/native_cadence.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/combat/rewrite_combat.h"
#include "rendering/models/rewrite_anim.h"

uint32_t g_eax,g_ebx,g_ecx,g_edx,g_ebp,g_esp,g_esi,g_edi,g_cur_func;
ptrdiff_t g_mem_base;
static uint32_t ram[0x600000/4];
enum {
    FRAME=0x10000, TURRET=0x20000, FIRE=TURRET+PC_COMPONENT_CADENCE,
    OLD=0x21000, NEW=0x22000, MODEL=0x23000, CONFIG=0x24000,
    SCRIPT=0x25000, TABLE=0x26000
};
static uint32_t arg(unsigned n) { return MEM32(g_esp+4*n); }
static unsigned commands,weapons,scripts,shots,angles,transforms,captures;
static int stale;

void FC_ENTRY(fc_guest_poseupdate)(void) { fc_guest_poseupdate(); }
void FC_ENTRY(fc_guest_posecommands)(void) { fc_guest_posecommands(); }
void FC_ENTRY(fc_guest_cadencecommands)(void) { fc_guest_cadencecommands(); }
void FC_ENTRY(fc_guest_remove_pair)(void) {
    assert(arg(1)==TURRET && arg(2)==0);
    if (!commands++) {
        assert(!(MEM8(TURRET+PC_COMPONENT_FLAGS)&FC_POSE_INHIBITED));
        /* Model and weapon were absent on entry. The weapon's enable
           message becomes the first slot when the pose message goes. */
        MEM32(TURRET+PC_ACTOR_MODEL)=MODEL;
        MEM32(FIRE+PC_CADENCE_CONFIG)=CONFIG;
    } else {
        assert(commands==2 && !(MEM16(FIRE+PC_CADENCE_FLAGS)&FC_CADENCE_DISABLED));
    }
    fc_guest_remove_pair();
}
void FC_ENTRY(fc_guest_cadenceupdate)(void) {
    assert(commands && arg(1)==FIRE && arg(3)==TURRET && !arg(4) && arg(5)==1);
    ++weapons;
    fc_guest_cadenceupdate();
}
/* The stale generation causes a loss script once the shot is ready.
   Install a new target and turn on tracking before the tick resumes. */
void FC_ENTRY(fc_guest_mission_expression)(void) {
    assert(arg(1)==SCRIPT && !arg(2) && !arg(3) && arg(4)==TURRET);
    assert(commands==2 && weapons==3 && !MEM32(TURRET+PC_COMPONENT_TARGET));
    assert(MEM8(FIRE+PC_CADENCE_PENDING) && !MEM16(FIRE+PC_CADENCE_SHOTS));
    ++scripts;
    MEM8(TURRET+PC_COMPONENT_FLAGS)=FC_POSE_TRACKING|FC_POSE_USE_CADENCE;
    MEM32(TURRET+PC_COMPONENT_TARGET)=NEW;
    MEM32(TURRET+PC_COMPONENT_TARGET_ID)=stale?19:0x10013;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_actordispatch)(void) {
    assert(scripts==1 && arg(1)==FIRE && arg(2)==TURRET && !arg(3) && arg(4)==1);
    assert(MEM32(FIRE+PC_CADENCE_TARGET)==NEW);
    assert(MEM32(FIRE+PC_CADENCE_TARGET_ID)==(stale?19u:0x10013u));
    ++shots;
    g_eax=1;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_heading)(void) {
    assert(shots==1 && !stale && arg(1)==300 && arg(2)==50); /* dz, dx */
    ++angles;
    g_eax=40u<<12;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_worldbasis)(void) {
    assert(angles==1 && arg(1)==MEM16(TURRET+PC_COMPONENT_YAW));
    assert(!arg(2) && !arg(3) && arg(4)==TURRET+PC_ACTOR_BASIS);
    MEM32(TURRET+PC_COMPONENT_FORWARD)=123;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_model_point)(void) {
    assert(arg(1)==TURRET+PC_ACTOR_BASIS && arg(2)==pc_contact_boxes(TABLE,2));
    assert(arg(3)==TURRET+PC_ACTOR_BOUND_CENTER);
    ++transforms;
    g_esp+=4;
}
void FC_ENTRY(fc_guest_capturepoint)(void) {
    assert(arg(1)==TURRET && arg(2)==NEW);
    ++captures;
    MEM32(TURRET+PC_COMPONENT_LINK)=NEW;
    g_esp+=4;
}

#define UNREACHED(child) void child(void) { assert(0); }
UNREACHED(FC_ENTRY(fc_guest_segmentmake))
UNREACHED(FC_ENTRY(fc_guest_common_actor_method))
UNREACHED(FC_ENTRY(fc_guest_find_actor_by_id))
UNREACHED(FC_ENTRY(fc_guest_floorunlink))
UNREACHED(FC_ENTRY(fc_guest_selectactor))
UNREACHED(FC_ENTRY(fc_guest_length))
UNREACHED(FC_ENTRY(fc_guest_clip_step))
UNREACHED(FC_ENTRY(fc_guest_frame_bounds))
UNREACHED(FC_ENTRY(fc_guest_rng_draw_primary))
UNREACHED(FC_ENTRY(fc_guest_lock_range))
UNREACHED(FC_ENTRY(fc_guest_cadencetarget))
UNREACHED(FC_ENTRY(fc_guest_framebegin))
UNREACHED(FC_ENTRY(fc_guest_cadenceindex))

static uint32_t send_method(unsigned method,unsigned value) {
    g_esp=FRAME;
    MEM32(FRAME+4)=method;
    MEM32(FRAME+8)=TURRET;
    MEM32(FRAME+12)=value;
    fc_guest_aiming_component_method();
    assert(g_esp==FRAME+4);
    return g_eax;
}
static void burst(unsigned elapsed,int reused) {
    memset(ram,0,sizeof ram);
    commands=weapons=scripts=shots=angles=transforms=captures=0;
    stale=reused;
    MEM8(TURRET+PC_ACTOR_CLASS)=FC_CLASS_TURRET;
    MEM8(TURRET+PC_COMPONENT_FLAGS)=FC_POSE_INHIBITED;
    MEM16(TURRET+PC_COMPONENT_RATE)=3;
    MEM16(TURRET+PC_COMPONENT_FRAME)=2;
    MEM32(MODEL+PC_MODEL_CONTACT_BOXES)=TABLE;
    MEM32(TURRET+PC_ACTOR_BOUND_CENTER)=20;
    MEM32(TURRET+PC_ACTOR_BOUND_CENTER+8)=100;
    MEM32(NEW+PC_ACTOR_BOUND_CENTER)=70;
    MEM32(NEW+PC_ACTOR_BOUND_CENTER+8)=400;
    MEM32(NEW+PC_ACTOR_ID)=0x10013;
    MEM32(OLD+PC_ACTOR_ID)=0x1000a;
    MEM32(TURRET+PC_COMPONENT_TARGET)=OLD;
    MEM32(TURRET+PC_COMPONENT_TARGET_ID)=10;
    MEM32(TURRET+PC_CADENCE_SCRIPT)=SCRIPT;
    MEM8(SCRIPT)=1;
    MEM32(PC_CADENCE_CAPACITY)=10;
    MEM16(FIRE+PC_CADENCE_CHARGES)=1;
    MEM8(FIRE+PC_CADENCE_FIELD)=1;
    MEM16(FIRE+PC_CADENCE_FLAGS)=FC_CADENCE_DISABLED|FC_CADENCE_NOTIFY_LOSS;
    MEM8(CONFIG+PC_FIRE_ACTION)=1;
    MEM16(CONFIG+PC_FIRE_REST_TICKS)=601;
    MEM16(CONFIG+PC_FIRE_BURST_SIZE)=1;
    MEM16(CONFIG+PC_FIRE_SHOT_TICKS)=0;
    /* Missing model, then missing configuration, both suppress the weapon. */
    MEM32(FIRE+PC_CADENCE_CONFIG)=CONFIG;
    send_method(FC_ACTOR_TICK_METHOD,1);
    MEM32(FIRE+PC_CADENCE_CONFIG)=0;
    MEM32(TURRET+PC_ACTOR_MODEL)=MODEL;
    send_method(FC_ACTOR_TICK_METHOD,1);
    MEM32(TURRET+PC_ACTOR_MODEL)=0;
    assert(!weapons && !commands);

    MEM8(pc_inbox_slot(TURRET,0))=FC_POSE_ENABLE_COMMAND;
    MEM8(pc_inbox_slot(TURRET,0)+PC_MESSAGE_ARGUMENT)=1;
    MEM8(pc_inbox_slot(TURRET,1))=FC_CADENCE_FIRST_COMMAND;
    MEM8(pc_inbox_slot(TURRET,1)+PC_MESSAGE_ARGUMENT)=1;
    MEM16(FIRE+PC_CADENCE_TICKS)=592;
    send_method(FC_ACTOR_TICK_METHOD,8);
    assert(commands==2 && weapons==1 && !MEM8(TURRET+PC_ACTOR_INBOX));
    assert(MEM16(FIRE+PC_CADENCE_TICKS)==600 && !MEM16(FIRE+PC_CADENCE_SHOTS));
    assert(!MEM8(FIRE+PC_CADENCE_PENDING));
    send_method(FC_ACTOR_TICK_METHOD,1);
    assert(!MEM16(FIRE+PC_CADENCE_TICKS) && MEM16(FIRE+PC_CADENCE_SHOTS)==1);
    assert(!MEM8(FIRE+PC_CADENCE_PENDING) && !scripts && !shots && !angles);
    if (!elapsed) puts("At 600 the turret waits. At 601 the burst refills without firing.");
    send_method(FC_ACTOR_TICK_METHOD,elapsed);
    assert(scripts==1 && shots==1 && angles==!reused && transforms==!reused);
    assert(MEM16(TURRET+PC_COMPONENT_YAW)==(reused?0:3*elapsed));
    assert(MEM32(TURRET+PC_COMPONENT_DIRECTION)==(reused?0:123));
    printf("Next call, elapsed %u, callback target %s, aim requests %u, yaw %u\n",
           elapsed,reused?"stale":"live",angles,(unsigned)MEM16(TURRET+PC_COMPONENT_YAW));
}
int main(void) {
    g_mem_base=(ptrdiff_t)ram;
    burst(0,0);
    burst(8,0);
    burst(8,1);
    assert(send_method(FC_ACTOR_QUERY_METHOD,NEW)==1 && !captures);
    MEM8(TURRET+PC_ACTOR_CLASS)=FC_CLASS_CAPTURE;
    assert(!send_method(FC_ACTOR_QUERY_METHOD,NEW) && captures==1);
    return 0;
}
