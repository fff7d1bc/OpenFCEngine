#include "player_fire.h"
#include "ammunition.h"
#include "native_projectile.h"
#include "projectile_launch.h"
#include "rewrite_dispatch_layout.h"
#include "rewrite_field_layout.h"
#include "weapon_effects.h"
#include "audio/game_audio.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/combat/native_lock.h"
#include "gameplay/player/player_state.h"
#include "input/native_action.h"
#include "math/native_vector.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/model_draw.h"
#include "rendering/view/camera.h"

static void muzzle_effect(uint32_t actor,uint32_t player,uint32_t variant,uint32_t child,
                          uint32_t model,unsigned side) {
    if (child && (fc_get_u8(variant+PC_VARIANT_FLAGS)&4))
        fc_store_actor_link(player+PC_WEAPON_PENDING,player+PC_WEAPON_GENERATION,child);
    uint32_t data[19]={0};
    fc_model_socket(fc_get_u32(actor+PC_ACTOR_PROXY)+PC_ACTOR_MODEL,side,data+4);
    uint8_t effect=fc_get_u8(variant+PC_SHOT_SOURCE_EFFECT);
    if (!effect) return;
    if (child) {
        fc_request_effect(child,effect,NULL,1,0);
    } else {
        data[17]=model;
        ((uint8_t *)data)[73]=100;
        fc_request_effect(0,effect,data,1,0);
    }
}

static int request_shot(uint32_t actor,unsigned slot) {
    if ((int32_t)(fc_get_u32(PC_CADENCE_CAPACITY)-fc_get_u32(PC_ACTIVE_COUNT))<10) return 0;
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int16_t boost=fc_get_u16(pc_ammo(player,slot,FC_AMMO_BOOST));
    unsigned side=(boost>0 ? boost : fc_get_u8(pc_ammo(player,slot,FC_AMMO_PRIMARY)))&1;
    uint32_t model=player+PC_SHOT_PLAYER_MODEL+side*PC_SHOT_PLAYER_MODEL_BYTES;
    uint32_t origin[3],point[3],direction[3]={0};
    fc_model_socket(model,0,origin);
    uint32_t weapon=fc_weapon_definition(fc_get_u8(pc_weapon_id(player,slot)));
    if (slot==FC_WEAPON_HEAVY) fc_set_u16(player+PC_WEAPON_HEAVY_TIMER+2*side,132);

    /* Aim at the original center. The sound can remove the target or
       replace it before prediction, and prediction can replace it again. */
    uint32_t target=fc_get_u32(player+PC_PLAYER_TARGET);
    for (unsigned i=0;i<3;i++)
        point[i]=target ? fc_get_u32(target+PC_ACTOR_BOUND_CENTER+4*i)
                        : origin[i]+fc_get_u32(actor+PC_MOTION_FACING_X+4*i);
    boost=fc_get_u16(pc_ammo(player,slot,FC_AMMO_BOOST));
    uint32_t variant=pc_variant(weapon,fc_ready_bank(boost));
    uint8_t kind=fc_get_u8(variant+PC_VARIANT_KIND);
    fc_sound_event(fc_get_u8(variant+PC_VARIANT_SOUND),actor);
    if (kind==2 && !fc_get_u32(player+PC_PLAYER_TARGET)) kind=1;
    if (fc_request_uses_direction(kind)) {
        FcVector v={point[0]-origin[0],point[1]-origin[1],point[2]-origin[2]};
        fc_normalize(&v,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
        direction[0]=v.x;
        direction[1]=v.y;
        direction[2]=v.z;
    }
    uint32_t flags=(fc_get_u8(variant+PC_VARIANT_FLAGS)&1)?0x80201:0x201;
    uint32_t amount=variant+PC_SHOT_AMOUNT;
    uint32_t descriptor=weapon+PC_WEAPON_DESCRIPTOR_A;
    uint32_t child=0;
    FcRequest route=fc_request_route(fc_request_selector(kind));
    switch (route) {
    case FC_REQUEST_MOVING: {
        uint8_t effect=0;
        if (kind==2) {
            target=fc_get_u32(player+PC_PLAYER_TARGET);
            uint32_t speed=fc_get_u32(target+PC_MOTION_SPEED);
            uint32_t reach=(uint32_t)(int16_t)fc_get_u16(variant+PC_SHOT_REACH)<<4;
            int16_t rate=fc_get_u16(variant+PC_SHOT_PREDICTION_RATE);
            fc_lead_point(origin,direction,rate,reach,point,fc_game_pointer(target+PC_MOTION_DIRECTION),speed);
            target=fc_get_u32(player+PC_PLAYER_TARGET);
        } else {
            target=fc_request_uses_target(kind)?fc_get_u32(player+PC_PLAYER_TARGET):0;
            effect=fc_get_u8(variant+PC_SHOT_SOURCE_EFFECT);
        }
        uint32_t options=fc_request_options(fc_get_u8(variant+PC_VARIANT_FLAGS));
        uint32_t ref=fc_get_u32(descriptor);
        FcShotLaunch shot={
            .spec=fc_shot_spec(amount),.model=ref?fc_get_u32(ref):0,
            .source=fc_get_u32(actor+PC_ACTOR_PROXY),.target=target,.flags=flags,.options=options,
            .position=origin,.direction=direction,.subtype=kind,.selector=255,.effect=effect
        };
        child=fc_launch_shot(&shot);
        break;
    }
    case FC_REQUEST_DROP: case FC_REQUEST_ARC:
    case FC_REQUEST_ALTERNATE: case FC_REQUEST_TIMED: case FC_REQUEST_BURST: {
        if (route==FC_REQUEST_ARC) {
            uint32_t gravity=(uint32_t)(int16_t)fc_get_u16(variant+PC_SHOT_REACH)<<4;
            uint32_t rate=(uint32_t)(int16_t)fc_get_u16(variant+PC_SHOT_PREDICTION_RATE)<<4;
            fc_high_arc(rate,direction,origin,point,gravity);
        }
        int arc=route==FC_REQUEST_ALTERNATE;
        uint8_t effect=arc?fc_get_u8(variant+PC_SHOT_SOURCE_EFFECT):0;
        if (arc || route==FC_REQUEST_TIMED) target=fc_get_u32(player+PC_PLAYER_TARGET);
        FcFieldLaunch launch={
            .amount=amount,.slot=descriptor,.source=fc_get_u32(actor+PC_ACTOR_PROXY),
            .flags=flags,.position=origin
        };
        if (route==FC_REQUEST_BURST) child=fc_launch_burst(&launch);
        else if (route==FC_REQUEST_ARC) child=fc_launch_mine(&launch,direction,1);
        else if (route==FC_REQUEST_DROP) {
            /* Only lobbed mines have an aim. An ordinary drop inherits
               the proxy's motion, or starts at rest if it is stationary. */
            child=fc_launch_mine(&launch,NULL,0);
        } else child=fc_launch_split(&launch,target,arc?point:NULL,arc?kind:0,effect);
        break;
    }
    case FC_REQUEST_FLASH:
        fc_shot_flash(actor,amount);
        return 1;
    case FC_REQUEST_QUEUE:
        player=fc_get_u32(actor+PC_ACTOR_PLAYER);
        fc_shot_chain(actor,fc_get_u32(player+PC_PLAYER_TARGET),model,0,amount);
        return 1;
    case FC_REQUEST_AREA:
        return fc_area_effect(actor,amount,variant);
    case FC_REQUEST_DEFAULT:
        break;
    }
    muzzle_effect(actor,player,variant,child,model,side);
    return 1;
}

/* The third slot can retire all live peers matching an earlier generation. */
static void retire_group(uint32_t player,uint32_t pending) {
    uint16_t number=fc_get_u16(pending+PC_ACTOR_NUMBER);
    uint8_t kind=fc_get_u8(pending+PC_ACTOR_CLASS);
    for (uint32_t peer=fc_get_u32(PC_ACTOR_HEAD);peer;peer=fc_get_u32(peer+PC_ACTOR_NEXT)) {
        if (!fc_get_u32(peer+PC_ACTOR_ID) || fc_get_u16(peer+PC_ACTOR_NUMBER)!=number ||
            fc_get_u8(peer+PC_ACTOR_CLASS)!=kind) continue;
        if (kind==FC_CLASS_MINE) fc_set_u32(peer+PC_MINE_REMAINING,0);
        else fc_set_u16(peer+PC_ACTOR_HEALTH,0xffff);
    }
    fc_set_u32(player+PC_WEAPON_PENDING,0);
}

void fc_trigger_weapon(uint32_t actor,unsigned slot) {
    if (slot>=FC_WEAPON_SLOTS) return;
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if (slot==FC_WEAPON_SPECIAL) {
        uint32_t pending=fc_get_u32(player+PC_WEAPON_PENDING);
        enum FcActorLink link=fc_actor_link(pending,player+PC_WEAPON_GENERATION);
        if (link==FC_ACTOR_LINK_MATCH) {
            retire_group(player,pending);
            return;
        }
        if (link==FC_ACTOR_LINK_STALE) fc_set_u32(player+PC_WEAPON_PENDING,0);
    }
    uint32_t cooldown=pc_weapon_cooldown(player,slot);
    if ((int32_t)fc_get_u32(cooldown)>0) return;
    int16_t count=fc_get_u16(pc_ammo(player,slot,FC_AMMO_BOOST));
    enum FcAmmoBank bank=fc_ready_bank(count);
    if (bank==FC_AMMO_PRIMARY) {
        count=fc_get_u16(pc_ammo(player,slot,bank));
        if (count<=0) {
            fc_sound_event(13,actor);
            return;
        }
    }
    if (count==5) fc_sound_event(14,actor);
    uint32_t weapon=fc_weapon_definition(fc_get_u8(pc_weapon_id(player,slot)));
    uint32_t variant=pc_variant(weapon,bank);
    if (fc_trigger_special(fc_get_u8(variant+PC_VARIANT_KIND)))
        fc_fire_special(actor,slot,fc_get_u8(variant+PC_VARIANT_SPECIAL));
    else if (!request_shot(actor,slot)) return;

    /* Charge the sampled count but advance the live timers. The last boost
       pays its own delay before the primary burst and descriptor return. */
    int8_t side=fc_get_u8(player+PC_PLAYER_INDEX);
    FcShotCost cost=fc_shot_cost(count,bank,fc_get_u8(PC_PLAYER_OVERRIDE+side));
    uint32_t rounds=pc_ammo(player,slot,bank);
    fc_set_u16(rounds,cost.remaining);
    uint32_t burst_at=pc_weapon_burst(player,slot);
    FcBurstStep burst=fc_burst_step(fc_get_u8(burst_at));
    fc_set_u8(burst_at,burst.countdown);
    if (burst.reload) fc_set_u8(burst_at,fc_get_u8(variant+PC_VARIANT_BURST));
    int16_t delay=fc_get_u16(pc_weapon_delay(variant,burst));
    fc_set_u32(cooldown,fc_get_u32(cooldown)+delay);
    if (!cost.restore_primary) return;
    fc_set_u16(rounds,0);
    fc_set_u8(burst_at,fc_get_u8(pc_variant(weapon,FC_AMMO_PRIMARY)+PC_VARIANT_BURST));
    uint32_t first=fc_get_u32(weapon+PC_WEAPON_DESCRIPTOR_A);
    uint32_t second=fc_get_u32(weapon+PC_WEAPON_DESCRIPTOR_B);
    fc_set_u32(weapon+PC_WEAPON_DESCRIPTOR_B,first);
    fc_set_u32(weapon+PC_WEAPON_DESCRIPTOR_A,second);
}

void fc_fire_player_weapons(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if (fc_player_map_open(player)) return;
    /* Each latch sees the current actions. Gun and heavy use the first sample. */
    uint32_t actions=fc_player_actions(player);
    fc_sample_latch(actions,player+PC_PLAYER_USE_LATCH);
    fc_sample_latch(fc_player_actions(player),player+PC_PLAYER_TARGET_LATCH);
    fc_sample_latch(fc_player_actions(player),player+PC_PLAYER_SPECIAL_LATCH);
    if (fc_player_pressed(player,PC_PLAYER_TARGET_LATCH)) fc_acquire_target(actor,FC_LOCK_CYCLE);
    if (actions&FC_PLAYER_GUN) fc_trigger_weapon(actor,FC_WEAPON_GUN);
    if (actions&FC_PLAYER_HEAVY) fc_trigger_weapon(actor,FC_WEAPON_HEAVY);
    if (fc_player_latch_state(player,PC_PLAYER_SPECIAL_LATCH)==fc_get_u8(player+PC_WEAPON_LATCH))
        fc_trigger_weapon(actor,FC_WEAPON_SPECIAL);
}
