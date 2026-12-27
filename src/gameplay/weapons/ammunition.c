#include "ammunition.h"
#include "rewrite_weapon_layout.h"
#include "platform/records.h"

/* Weapons are loaded in mission order. Equal IDs select the first row. */
uint32_t fc_weapon_definition(uint8_t id) {
    int32_t count=(int32_t)fc_get_u32(PC_WEAPON_COUNT);
    for (int32_t i=0;i<count && i<PC_WEAPON_LIMIT;++i) {
        uint32_t row=pc_weapon_definition(i);
        if (fc_get_u8(row+PC_WEAPON_ID)==id) return row;
    }
    return 0;
}

static int32_t capacity(uint32_t player,uint32_t weapon,enum FcAmmoBank bank) {
    uint32_t variant=pc_variant(weapon,bank);
    int16_t base=(int16_t)fc_get_u16(variant+PC_VARIANT_CAPACITY);
    unsigned side=fc_get_u8(player+PC_PLAYER_INDEX);
    uint32_t session=fc_get_u32(PC_SESSION);
    unsigned option=fc_get_u32(pc_weapon_option(session,side));
    return (int32_t)fc_supply_scale(base,option).scaled;
}

void fc_boost_slot(uint32_t actor,unsigned slot) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t weapon=fc_weapon_definition(fc_get_u8(pc_weapon_id(player,slot)));
    if (!weapon) return;
    uint32_t count=pc_ammo(player,slot,FC_AMMO_BOOST);

    /* A fresh boost swaps the two active descriptors. Picking up another
       boost while rounds remain only tops up the same bank. */
    if (fc_ready_bank((int16_t)fc_get_u16(count))==FC_AMMO_PRIMARY) {
        uint32_t boost=pc_variant(weapon,FC_AMMO_BOOST);
        fc_set_u8(pc_weapon_burst(player,slot),fc_get_u8(boost+PC_VARIANT_BURST));
        uint32_t first=fc_get_u32(weapon+PC_WEAPON_DESCRIPTOR_A);
        uint32_t other=fc_get_u32(weapon+PC_WEAPON_DESCRIPTOR_B);
        fc_set_u32(weapon+PC_WEAPON_DESCRIPTOR_B,first);
        fc_set_u32(weapon+PC_WEAPON_DESCRIPTOR_A,other);
    }
    fc_set_u16(count,capacity(player,weapon,FC_AMMO_BOOST));
}

int fc_refill_slot(uint32_t actor,unsigned slot,int32_t amount) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t weapon=fc_weapon_definition(fc_get_u8(pc_weapon_id(player,slot)));
    if (!weapon) return 0;
    int32_t limit=capacity(player,weapon,FC_AMMO_PRIMARY);
    uint32_t count=pc_ammo(player,slot,FC_AMMO_PRIMARY);
    FcAmmoRefill refill=fc_ammo_refill((int16_t)fc_get_u16(count),limit,amount);
    if (refill.fill) fc_set_u16(count,limit);
    else if (refill.add) fc_set_u16(count,refill.subtotal);
    return refill.already_full;
}
