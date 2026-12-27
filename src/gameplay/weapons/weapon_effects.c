#include "weapon_effects.h"
#include "loadout.h"
#include "native_projectile.h"
#include "projectile_launch.h"
#include "rewrite_area_layout.h"
#include "rewrite_dispatch_layout.h"
#include "rewrite_pulse_layout.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/record_pool.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "rendering/models/model_draw.h"

void fc_shot_flash(uint32_t actor,uint32_t amount) {
    uint32_t bank=fc_matches_player_impact(actor);
    uint8_t id=fc_get_u8(pc_shot_field(amount,PC_SHOT_SOURCE_EFFECT));
    uint32_t effect=fc_request_effect(actor,id,NULL,bank,0);
    if (!effect) return;
    uint32_t item=fc_get_u32(effect+32);
    if (fc_get_u8(item+4)==92) fc_set_u16(item+46,fc_get_u16(amount));
}

static void pulse_amount(uint32_t pulse,uint32_t amount) {
    uint16_t goal=fc_get_u16(amount+2);
    fc_set_u16(pulse+PC_PULSE_GOAL,goal);
    uint16_t limit=fc_get_u16(amount+4);
    fc_set_u16(pulse+PC_PULSE_BOX_LIMIT,limit);
    if ((int16_t)limit<(int16_t)goal)
        fc_set_u16(pulse+PC_PULSE_BOX_LIMIT,fc_area_limit(goal).value);
    fc_set_u16(pulse+PC_PULSE_AMOUNT,fc_get_u16(amount));
}

static uint32_t owner_pulse(uint32_t actor,uint32_t amount) {
    for (unsigned i=0;i<PC_PULSE_SLOT_COUNT;i++) {
        uint32_t pulse=fc_get_u32(PC_PULSE_SLOTS+4*i);
        if (pulse && fc_get_u32(pulse+PC_PULSE_OWNER)==actor) return pulse;
    }
    uint32_t pulse=fc_reserve_pulse(actor,0);
    if (pulse) pulse_amount(pulse,amount);
    return pulse;
}

int fc_area_effect(uint32_t actor,uint32_t amount,uint32_t variant) {
    uint32_t pulse=owner_pulse(actor,amount);
    if (!pulse) return 0;
    uint32_t flags=pulse+PC_PULSE_FLAGS;
    uint32_t now=fc_get_u32(PC_MISSION_CLOCK);
    if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER || !variant) {
        fc_set_u16(flags,fc_get_u16(flags)|PC_PULSE_ACTIVE);
        fc_set_u32(pulse+PC_PULSE_DEADLINE,now+120);
        return 0;
    }
    if (fc_area_available(now,fc_get_u32(pulse+PC_PULSE_DEADLINE)))
        fc_set_u16(flags,fc_get_u16(flags)^PC_PULSE_ACTIVE);
    uint32_t expiry=fc_get_u32(PC_MISSION_CLOCK)+60;
    int active=fc_get_u8(flags)&PC_PULSE_ACTIVE;
    fc_set_u32(pulse+PC_PULSE_DEADLINE,expiry);
    if (!active) return 0;

    /* Only an active player pulse commits the request. Boost enables
       links on the pulse and removes the forward gate on the dome. */
    int16_t interval=fc_get_u16(variant+PC_VARIANT_INTERVAL);
    uint32_t slot=fc_get_u32(pulse+PC_PULSE_WEAPON_SLOT);
    fc_set_u32(pulse+PC_PULSE_INTERVAL,interval);
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int16_t boost=fc_get_u16(pc_ammo(player,slot,FC_AMMO_BOOST));
    uint32_t dome=fc_get_u32(pulse+PC_PULSE_DOME);
    if (boost>0) fc_set_u8(flags,fc_get_u8(flags)|PC_PULSE_LINKS);
    else fc_set_u16(flags,fc_get_u16(flags)&~PC_PULSE_LINKS);
    uint8_t mask=fc_get_u8(dome+PC_DOME_FLAGS);
    fc_set_u8(dome+PC_DOME_FLAGS,boost>0?mask&~FC_DOME_FORWARD:mask|FC_DOME_FORWARD);
    pulse_amount(pulse,variant+PC_SHOT_AMOUNT);
    return 1;
}

static void chain_basis(uint32_t target,uint32_t model,uint32_t amount,
                        const uint32_t origin[3],uint32_t basis[9]) {
    if (!target) {
        for (unsigned i=0;i<9;i++) basis[i]=fc_get_u32(model+4+4*i);
        return;
    }
    uint32_t direction[3];
    int16_t rate=fc_get_u16(pc_shot_field(amount,PC_SHOT_PREDICTION_RATE));
    if (rate>0) {
        uint32_t speed=fc_get_u32(target+PC_MOTION_SPEED);
        uint32_t reach=(uint32_t)(int16_t)fc_get_u16(pc_shot_field(amount,PC_SHOT_REACH))<<4;
        fc_lead_point(origin,direction,(uint32_t)rate<<4,reach,fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),
                      fc_game_pointer(target+PC_MOTION_DIRECTION),speed);
    } else {
        uint32_t center=target+PC_ACTOR_BOUND_CENTER;
        FcVector v={fc_get_u32(center)-origin[0],fc_get_u32(center+4)-origin[1],
                    fc_get_u32(center+8)-origin[2]};
        fc_normalize(&v,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
        direction[0]=v.x;
        direction[1]=v.y;
        direction[2]=v.z;
    }
    fc_orientation(FC_FORWARD,direction,NULL,basis,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
}

static uint32_t start_chain(uint32_t actor,uint32_t target,uint32_t model,uint8_t socket,uint32_t amount) {
    if (!model || (socket&128)) return 0;
    uint32_t chain=fc_take_record(PC_AREA_CHAINS);
    if (!chain) return 0;
    uint32_t data[19]={0};
    ((uint8_t *)data)[73]=12;
    fc_model_socket(model,socket,data+4);
    for (unsigned i=0;i<3;i++) fc_set_u32(chain+PC_AREA_ORIGIN+4*i,data[4+i]);
    chain_basis(target,model,amount,data+4,data+7);

    /* Each change resolves the bank and slot from the current records. */
    uint32_t id=pc_shot_field(amount,PC_SHOT_SOURCE_EFFECT);
    uint32_t bank=fc_matches_player_impact(actor);
    uint32_t slot=PC_FX_MODES+fc_effect_bank_offset(bank,fc_get_u8(id));
    fc_set_u8(slot,fc_get_u8(slot)&~4);
    bank=fc_matches_player_impact(actor);
    slot=PC_FX_MODES+fc_effect_bank_offset(bank,fc_get_u8(id));
    fc_set_u8(slot,fc_get_u8(slot)|1);
    fc_set_u32(chain+PC_AREA_CALLBACK,FC_FX_CHAIN);
    fc_set_u32(chain+PC_AREA_HANDLER,chain);
    if (!fc_request_effect(0,fc_get_u8(id),data,bank,chain+PC_AREA_HANDLER)) {
        fc_set_u8(chain+PC_CHAIN_FLAGS,1);
        return 0;
    }
    fc_set_u8(chain+PC_CHAIN_IMPACT_KIND,fc_get_u8(amount+19));
    fc_set_u16(chain+PC_AREA_AMOUNT,fc_get_u16(amount));
    fc_set_u32(chain+PC_AREA_SOURCE,actor);
    uint8_t impact=fc_get_u8(pc_shot_field(amount,PC_SHOT_POINT_EFFECT));
    fc_set_u8(chain+PC_CHAIN_FLAGS,0);
    fc_set_u8(chain+PC_AREA_IMPACT_EFFECT,impact);
    fc_set_u8(chain+PC_CHAIN_TARGET_COUNT,0);
    if (actor) fc_set_u32(chain+PC_AREA_SOURCE_ID,fc_get_u32(actor+PC_ACTOR_ID));
    fc_set_u8(chain+PC_CHAIN_WALL_WAIT,0);
    return chain;
}

void fc_shot_chain(uint32_t actor,uint32_t target,uint32_t model,uint8_t socket,uint32_t amount) {
    uint32_t chain=fc_get_u32(PC_AREA_CHAINS+PC_AREA_LIST_FIRST);
    while (chain) {
        if (fc_get_u32(chain+PC_AREA_SOURCE)==actor && !(fc_get_u8(chain+PC_CHAIN_FLAGS)&2)) break;
        chain=fc_get_u32(chain+PC_AREA_NEXT);
    }
    if (!chain) chain=start_chain(actor,target,model,socket,amount);
    if (!chain) return;
    fc_set_u32(chain+PC_AREA_REMAINING,150);
    fc_set_u32(chain+PC_AREA_RECIPIENT,target);
    if (target) fc_set_u32(chain+PC_AREA_RECIPIENT_ID,fc_get_u32(target+PC_ACTOR_ID));
}
