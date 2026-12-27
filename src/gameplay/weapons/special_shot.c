/* Player beams keep the selected target and ammunition bank through
   the sound callback. Socket parity comes from the updated counts. */
#include "player_fire.h"
#include "ammunition.h"
#include "rewrite_dispatch_layout.h"
#include "weapon_beam.h"
#include "weapon_effects.h"
#include "audio/game_audio.h"
#include "gameplay/combat/damage.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/player/player_state.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include "rendering/effects/bolt.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/strand.h"
#include "rendering/models/model_draw.h"

static void chain_link(uint32_t target,uint32_t other,uint32_t custom) {
    uint16_t width=custom?fc_get_u16(custom+PC_STRAND_DEF_WIDTH):48;
    uint32_t first=fc_actor_endpoint(target,0,255,0,width,0);
    uint16_t end=custom && (fc_get_u8(custom+PC_STRAND_DEF_FLAGS)&FC_STRAND_ZERO_END_WIDTH)?0:width;
    uint32_t second=fc_actor_endpoint(other,0,255,0,end,0);
    FcStrandStyle style={6,1,127,127,255,1200,32767,-6144,0,0,0,1};
    if (custom) {
        style=fc_strand_style(custom);
        style.segments=(int16_t)fc_asr32((uint32_t)style.segments,1);
    }
    fc_build_strand(first,second,style);
}

static int chain_near(uint32_t target,uint32_t other) {
    for (unsigned i=0;i<3;i++) {
        uint32_t offset=PC_ACTOR_BOUND_CENTER+4*i;
        uint32_t delta=fc_get_u32(other+offset)-fc_get_u32(target+offset);
        if ((int32_t)fc_magnitude32(delta)>=32768) return 0;
    }
    return 1;
}

static void chain_strike(uint32_t actor,uint32_t target,uint32_t amount,uint32_t custom) {
    if (!target) return;
    uint8_t team=fc_get_u8(actor+PC_ACTOR_TEAM);
    uint32_t draw=fc_random_primary();
    int32_t count=fc_get_u32(PC_ACTIVE_COUNT);
    if (count<=0) return;
    int32_t index=draw%(uint32_t)count;
    unsigned hits=0;
    for (int32_t visited=0;visited<count;visited++) {
        uint32_t other=fc_get_u32(PC_ACTIVE_SLOTS+4*index);
        if ((int32_t)fc_get_u32(other+PC_ACTOR_ID)>0 && other!=target &&
            fc_get_u8(other+PC_ACTOR_TEAM)!=team && !(fc_get_u8(other+PC_ACTOR_FLAGS)&1)) {
            if (chain_near(target,other)) {
                if (hits==2) return;
                ++hits;
                /* Both links start at the initial target. Damage and
                   the active roster are live after each strand. */
                chain_link(target,other,custom);
                fc_apply_weapon_impact(actor,other,amount,8);
            }
            count=fc_get_u32(PC_ACTIVE_COUNT);
        }
        if (++index>=count) index=0;
    }
}

typedef struct {
    uint32_t actor,state,target,config,model;
    uint8_t parity,kind;
    int boosted,blocked;
    FcWeaponBeam beam;
} SpecialShot;

static void contact(SpecialShot *shot) {
    FcWeaponBeam *beam=&shot->beam;
    uint32_t point[3];
    /* The player tests the surface type alone. Actor shots test the
       entire result, which includes the material in the high byte. */
    shot->blocked=(uint8_t)fc_cast_player_beam(beam->origin,beam->point,point)!=0;
    if (shot->blocked) {
        memcpy(beam->point,point,sizeof point);
        beam->show_hit=1;
        return;
    }
    uint32_t config=shot->config,target=shot->target;
    if (fc_get_u8(config+PC_VARIANT_KIND)==FC_ACTION_POINT) return;
    int16_t spread=shot->boosted?(int16_t)fc_get_u16(config+PC_SHOT_SPREAD):0;
    if (spread>0) {
        const uint32_t *position=target?fc_game_pointer(target+PC_ACTOR_X):beam->point;
        int16_t amount=fc_get_u16(config+PC_SHOT_AMOUNT);
        fc_area_damage(position,amount,(uint32_t)spread<<4,shot->actor);
        if (!target) return;
        uint32_t flags=fc_get_u32(target+PC_ACTOR_FLAGS);
        if (!(flags&0x200000) || (flags&FC_ACTOR_REJECT_HITS)) return;
    }
    if (target) fc_apply_weapon_impact(shot->actor,target,config+PC_SHOT_AMOUNT,shot->kind);
}

static void visual(SpecialShot *shot) {
    FcWeaponBeam *beam=&shot->beam;
    uint32_t actor=shot->actor,amount=shot->config+PC_SHOT_AMOUNT;
    switch (fc_get_u8(shot->config+PC_VARIANT_KIND)) {
    case FC_ACTION_STRAND:
        fc_draw_beam(beam,FC_SHOT_BY_PLAYER);
        if (shot->boosted && !shot->blocked) chain_strike(actor,shot->target,amount,beam->custom);
        break;
    case 10:
        fc_set_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_MUZZLE,shot->parity);
        break;
    case FC_ACTION_SEGMENT: {
        uint32_t colour=fc_get_u32(shot->boosted?0x48c854:0x48c858);
        uint32_t speed=(shot->boosted?0x60000:0x30000)+(fc_random_primary()&0x1f000);
        fc_emit_bolt(shot->boosted?768:512,48,speed,colour,beam->origin,beam->point);
        break;
    }
    case FC_ACTION_POINT:
        fc_shot_point(actor,actor,shot->target,shot->state+PC_SHOT_PLAYER_MODEL,0,amount);
        beam->show_hit=0;
        beam->source_effect=0;
        break;
    }
}

static void effects(const SpecialShot *shot) {
    uint32_t placement[19]={0};
    uint8_t *fields=(uint8_t *)placement;
    if (shot->beam.show_hit) {
        memcpy(placement+4,shot->beam.point,sizeof shot->beam.point);
        placement[0]=2048;
        fields[73]=5;
        uint8_t code=fc_get_u8(shot->config+PC_SHOT_POINT_EFFECT);
        if (code) fc_request_effect(0,code,placement,1,0);
    }
    if (shot->beam.source_effect) {
        placement[17]=shot->model;
        fields[72]=0;
        fields[73]=96;
        fc_request_effect(0,shot->beam.source_effect,placement,1,0);
    }
}

void fc_fire_special(uint32_t actor,unsigned slot,uint8_t effect) {
    uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint8_t id=fc_get_u8(pc_weapon_id(state,slot));
    SpecialShot shot={.actor=actor,.state=state,.kind=effect,.target=fc_get_u32(state+PC_PLAYER_TARGET)};
    uint32_t definition=fc_weapon_definition(id);
    uint32_t count=pc_ammo(state,slot,FC_AMMO_BOOST);
    enum FcAmmoBank bank=fc_ready_bank(fc_get_u16(count));
    shot.boosted=bank==FC_AMMO_BOOST;
    shot.config=pc_variant(definition,bank);
    fc_repeat_sound(actor,fc_get_u8(shot.config+PC_VARIANT_SOUND));
    int16_t remaining=fc_get_u16(count);
    if (fc_ready_bank(remaining)==FC_AMMO_PRIMARY)
        remaining=fc_get_u8(pc_ammo(state,slot,FC_AMMO_PRIMARY));
    shot.parity=remaining&1;
    shot.model=state+PC_SHOT_PLAYER_MODEL;
    if (fc_get_u8(shot.config+PC_VARIANT_KIND)==FC_ACTION_STRAND)
        shot.beam.custom=fc_beam_definition(1,shot.config);
    else shot.model+=shot.parity*PC_SHOT_PLAYER_MODEL_BYTES;
    fc_model_socket(shot.model,0,shot.beam.origin);
    fc_aim_beam(&shot.beam,FC_SHOT_BY_PLAYER,0,shot.config,actor,shot.target);
    contact(&shot);
    visual(&shot);
    effects(&shot);
}
