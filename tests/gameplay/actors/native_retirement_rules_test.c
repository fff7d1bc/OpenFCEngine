/* Actor retirement guards, damage attribution and wreckage rules. */
#include <assert.h>
#include "gameplay/scripts/native_commands.h"
#include "gameplay/actors/native_compound.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/weapons/native_projectile.h"

static void check_end(void) {
    /* A guard from initialization is sufficient even with bit 4 clear.
       Hit protection and bit 4 alone still permit the first request. */
    const uint32_t low[]={0,0x10,0x80,0x90,0xffffff};
    for (unsigned high=0;high<=UINT8_MAX;high++)
    for (unsigned i=0;i<sizeof low/sizeof *low;i++) {
        uint32_t flags=(high<<24)|low[i];
        FcActorEnd end=fc_actor_end(flags);
        assert(end.start==!(high&1));
        assert(end.flags==((high&1)?flags:flags|0x01000010));
        FcActorEnd repeat=fc_actor_end(end.flags);
        assert(!repeat.start && repeat.flags==end.flags);
    }
}

static void check_killer(void) {
    const uint32_t ids[]={0,1,0x10000,0x20000000,0x3fffffff};
    for (unsigned tag=0;tag<4;tag++)
    for (unsigned i=0;i<sizeof ids/sizeof *ids;i++) {
        FcKillerLookup killer=fc_killer_lookup((tag<<30)|ids[i]);
        assert(killer.lookup==(tag!=0 || ids[i]!=0));
        assert(killer.identity==ids[i]);
    }
}

static void check_damage_channels(void) {
    /* Death and patrol impact requests both read a single kind byte.
       The low nibble has no effect on any of the four damage channels. */
    for (unsigned kind=0;kind<=UINT8_MAX;kind++)
        assert(fc_impact_damage_mask((uint8_t)kind)==2*(kind/16));
}

static void check_remains(void) {
    const uint32_t duration[]={0,0,18000,UINT32_MAX};
    const uint32_t descriptor[]={209,209,213,213};
    for (unsigned flags=0;flags<=UINT16_MAX;flags++) {
        unsigned choice=(flags>>11)&3;
        assert(fc_remains_duration(flags)==duration[choice]);
        uint32_t replacement=fc_remains_descriptor_flags(flags);
        assert(replacement==descriptor[choice]);
        assert(replacement&FC_ACTOR_REJECT_HITS);
        assert(fc_remains_duration(flags|0xffff0000u)==duration[choice]);
        assert(fc_remains_descriptor_flags(flags|0xffff0000u)==replacement);
    }
    assert(FC_CLASS_REMAINS==23);
}

static void check_retire(void) {
    for (unsigned high=0;high<=UINT8_MAX;high++) {
        uint32_t flags=high<<24;
        enum FcRetirementScript mode=fc_retirement_script(flags);
        if (high&8) assert(mode==FC_RETIRE_SCRIPT_BLOCKED);
        else assert(mode==((high&4)?0:1));
        assert(fc_retirement_script(flags|0xffffff)==mode);
    }
    assert(fc_retirement_script(FC_COMMAND_RETIRING)==FC_RETIRE_SCRIPT_COMMAND);
    assert(fc_retirement_script(FC_COMMAND_RETIRING|FC_COMMAND_RETIRE_EXTRA)==FC_RETIRE_SCRIPT_BLOCKED);
    assert(fc_retirement_script(FC_ACTOR_CHANNEL_ACTIVE)==FC_RETIRE_SCRIPT_DEFAULT);
}

static void check_rotation(void) {
    /* Axis mask uses yaw 1, pitch 2, roll 4. A whole revolution
       has no phase. Only the low byte of a basis key is visible. */
    const uint8_t expected[8]={73,32,92,92,0,0,92,92};
    for (uint32_t axes=0;axes<8;++axes) {
        uint32_t yaw=axes&1?3063:4096;
        uint32_t pitch=axes&2?92:4096;
        uint32_t roll=axes&4?512:4096;
        fc_wreckage_motion(73);
        fc_wreckage_rotation(0x120,yaw,pitch,roll);
        assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==expected[axes]);
    }
}

static void check_wreckage(void) {
    for (unsigned i=0;i<256;++i) {
        fc_begin_wreckage_tick();
        assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0));
        assert(!fc_wreckage_tag(FC_ACTOR_CARRIER,0,41,0));
        fc_wreckage_motion(0x10000u+i);
        fc_wreckage_impact(41,0xab00u+255-i);
        assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==i);
        assert(!fc_wreckage_tag(FC_ACTOR_AIMING,0,0,0));
        fc_wreckage_script(FC_RETIRE_SCRIPT_DEFAULT);
        assert(fc_wreckage_tag(FC_ACTOR_AIMING,0,0,0)==1);
        assert(!fc_wreckage_tag(FC_ACTOR_AIMING,1,0,0));
        assert(fc_wreckage_tag(FC_ACTOR_CARRIER,0,41,0)==255-i);
        assert(fc_wreckage_tag(FC_ACTOR_RIG,0,0,0x200u+i)==i);
        assert(!fc_wreckage_tag(FC_ACTOR_CARRIER,0,42,0));
        assert(!fc_wreckage_tag(FC_ACTOR_CARRIER,1,41,0));
        assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,1,0,0));
        assert(!fc_wreckage_tag(FC_ACTOR_RIG,1,0,i));
        assert(!fc_wreckage_tag(FC_ACTOR_ANIMATED,0,41,1));
        fc_wreckage_shell_trace();
        assert(fc_wreckage_tag(FC_ACTOR_AIMING,0,0,0)==1);
        if (i&1) {
            fc_wreckage_script(FC_RETIRE_SCRIPT_COMMAND);
            assert(!fc_wreckage_tag(FC_ACTOR_AIMING,0,0,0));
        }
        assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==16);
        assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,1,0,0));
        assert(fc_wreckage_tag(FC_ACTOR_CARRIER,0,41,0)==255-i);
        fc_wreckage_motion(0x10000u+i);
        assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==i);
    }
}

int main(void) {
    check_rotation();
    check_wreckage();
    check_end();
    check_killer();
    check_damage_channels();
    check_remains();
    check_retire();
}
