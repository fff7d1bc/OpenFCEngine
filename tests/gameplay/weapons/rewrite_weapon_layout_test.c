#include "gameplay/weapons/rewrite_weapon_layout.h"
#include <assert.h>

int main(void) {
    assert(PC_WEAPON_LIMIT==6 && PC_WEAPON_COUNT==0x4c9870);
    for (unsigned row=0;row<6;row++) {
        uint32_t base=0x4c9678+84*row;
        uint32_t entry=pc_weapon_definition(row);
        assert(entry+PC_WEAPON_ID==base);
        assert(pc_variant(entry,FC_AMMO_PRIMARY)+PC_VARIANT_KIND==base+4);
        assert(pc_variant(entry,FC_AMMO_BOOST)+PC_VARIANT_KIND==base+36);
        assert(entry+PC_WEAPON_DESCRIPTOR_A==base+68 && entry+PC_WEAPON_DESCRIPTOR_B==base+80);
    }
    assert(pc_weapon_definition(6)==PC_WEAPON_COUNT);
    uint32_t player=400, definition=200;
    for (unsigned i=0;i<FC_WEAPON_SLOTS;i++) {
        assert(pc_weapon_id(player,i)==544+i);
        assert(pc_weapon_burst(player,i)==547+i);
        assert(pc_weapon_cooldown(player,i)==520+4*i);
        assert(pc_ammo(player,i,FC_AMMO_PRIMARY)==532+2*i);
        assert(pc_ammo(player,i,FC_AMMO_BOOST)==538+2*i);
    }
    assert(pc_weapon_id(player,3)==pc_weapon_burst(player,0));
    assert(pc_ammo(player,3,FC_AMMO_PRIMARY)==pc_ammo(player,0,FC_AMMO_BOOST));
    assert(pc_ammo(player,3,FC_AMMO_BOOST)==pc_weapon_id(player,0));
    assert(pc_variant(definition,FC_AMMO_PRIMARY)+PC_VARIANT_START==206);
    assert(pc_variant(definition,FC_AMMO_PRIMARY)+PC_VARIANT_CAPACITY==208);
    assert(pc_variant(definition,FC_AMMO_BOOST)+PC_VARIANT_START==238);
    assert(pc_variant(definition,FC_AMMO_BOOST)+PC_VARIANT_CAPACITY==240);
    /* A last boosted round still takes its delay from the selected variant.
       The restored burst for the next shot belongs to the primary. */
    uint32_t boosted=pc_variant(definition,fc_ready_bank(1));
    FcShotCost last=fc_shot_cost(1,FC_AMMO_BOOST,0);
    assert(last.restore_primary && !last.remaining);
    assert(pc_weapon_delay(boosted,fc_burst_step(1))==244);
    assert(pc_weapon_delay(boosted,fc_burst_step(2))==246);
    uint32_t next=pc_variant(definition,fc_ready_bank(last.remaining));
    assert(next+PC_VARIANT_BURST==210);
    assert(pc_weapon_delay(next,fc_burst_step(1))==212);
    assert(pc_weapon_delay(next,fc_burst_step(2))==214);
    return 0;
}
