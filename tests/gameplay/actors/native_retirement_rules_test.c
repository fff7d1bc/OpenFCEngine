/* Actor retirement guards, damage attribution and wreckage rules. */
#include <assert.h>
#include "gameplay/scripts/native_commands.h"
#include "wreckage_queries.h"
#include "gameplay/weapons/impact.h"

static void check_damage_channels(void) {
    /* Death and patrol impact requests both read a single kind byte.
       The low nibble has no effect on any of the four damage channels. */
    for (unsigned kind=0;kind<=UINT8_MAX;kind++)
        assert(fc_impact_damage_mask((uint8_t)kind)==2*(kind/16));
}

/* The exhaustive descriptor, rotation and reset cases live next
   to the Rust implementation. Check the C observation boundary too. */
static void check_wreckage(void) {
    fc_begin_wreckage_tick();
    fc_wreckage_motion(73);
    fc_test_wreckage_samples(1,41,0xabfe);
    assert(fc_wreckage_tag(FC_ACTOR_AIMING,0,0,0)==1);
    assert(fc_wreckage_tag(FC_ACTOR_CARRIER,0,41,0)==254);
    fc_wreckage_rotation(0x120,1,4096,0);
    assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==32);
    assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,-1,0,0));
    fc_begin_wreckage_tick();
    assert(!fc_wreckage_tag(FC_ACTOR_CARRIER,0,41,0));
    assert(!fc_wreckage_tag(FC_ACTOR_AIMING,0,0,0));
    assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0));
}

int main(void) {
    check_wreckage();
    check_damage_channels();
    assert(FC_CLASS_REMAINS==23);
}
