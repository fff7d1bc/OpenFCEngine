/* A beam can stop at a socket, a random point on the visible half of
   a target, or a wall. Only an actor shot clamps to the weapon's reach. */
#include "weapon_beam.h"
#include "rewrite_dispatch_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/physics/terrain_ray.h"
#include "math/native_rng.h"
#include "math/native_vector.h"
#include "math/normal_table.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/strand.h"
#include "rendering/models/model_draw.h"

uint32_t fc_beam_definition(unsigned bank,uint32_t config) {
    uint8_t code=fc_get_u8(config+PC_SHOT_SOURCE_EFFECT);
    if (!code) return 0;
    uint32_t def=fc_get_u32(pc_shot_effect(bank,code));
    return def && fc_get_u8(def+PC_FX_DEF_KIND)==FC_STRAND_EFFECT?def:0;
}

static uint32_t scatter_radius(enum FcShotSource source,uint32_t config,uint32_t custom,uint32_t target) {
    if (source==FC_SHOT_BY_ACTOR || !custom) {
        int16_t spread=fc_get_u16(config+PC_SHOT_SPREAD);
        if (fc_action_spread(spread,custom!=0)==FC_SCATTER_WEAPON) return spread;
    }
    if (custom) {
        FcEffectRadius effect=fc_action_effect_radius(fc_get_u16(custom+PC_STRAND_DEF_RADIUS));
        if (!effect.use_target) return effect.radius;
        /* A custom player effect uses the full volume field here.
           The other paths read the model's signed halfword radius. */
        if (source==FC_SHOT_BY_PLAYER)
            return fc_action_half_radius(fc_get_u32(target+PC_SHOT_TARGET_VOLUME)).radius;
    }
    return fc_action_half_radius((int16_t)fc_get_u16(target+PC_SHOT_TARGET_RADIUS)).radius;
}

static FcShotScatter scatter_offset(uint32_t radius) {
    uint32_t sine,cosine,second_sine,second_cosine;
    fc_sincos(fc_random_primary()&4095,pc_quarter_wave(),&sine,&cosine);
    fc_sincos(fc_random_primary()&4095,pc_quarter_wave(),&second_sine,&second_cosine);
    return fc_action_scatter(radius,sine,cosine,second_sine,second_cosine);
}

static uint32_t scatter_beam(FcWeaponBeam *beam,uint32_t weapon,uint32_t target,uint32_t radius) {
    FcShotScatter offset=scatter_offset(radius);
    uint32_t center=target+PC_ACTOR_BOUND_CENTER;
    uint32_t x=fc_get_u32(center),y=fc_get_u32(center+4),z=fc_get_u32(center+8);
    FcVector delta={beam->origin[0]-x,beam->origin[1]-y,beam->origin[2]-z};
    beam->show_hit=1;
    if (weapon) {
        uint32_t square=fc_fixed_product(delta.x,delta.x)+fc_fixed_product(delta.y,delta.y)
                       +fc_fixed_product(delta.z,delta.z);
        uint32_t config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
        int16_t length=fc_get_u16(config+PC_SHOT_REACH);
        if (fc_action_reach(square,length).clamp) {
            uint32_t inverse=fc_inverse_root(square,fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
            uint32_t scale=fc_fixed_product(inverse,(uint32_t)length<<4);
            beam->point[0]=beam->origin[0]-fc_fixed_product(scale,delta.x);
            beam->point[1]=beam->origin[1]-fc_fixed_product(scale,delta.y);
            beam->point[2]=beam->origin[2]-fc_fixed_product(scale,delta.z);
            return 0;
        }
    }
    uint32_t dot=fc_dot(delta,(FcVector){offset.x,offset.y,offset.z}).sum;
    int reverse=fc_action_reverse(dot);
    beam->point[0]=reverse?x-offset.x:x+offset.x;
    beam->point[1]=reverse?y-offset.y:y+offset.y;
    beam->point[2]=reverse?z-offset.z:z+offset.z;
    return target;
}

uint32_t fc_aim_beam(FcWeaponBeam *beam,enum FcShotSource source,uint32_t weapon,
                     uint32_t config,uint32_t actor,uint32_t target) {
    uint32_t custom=beam->custom;
    beam->source_effect=custom?fc_get_u8(custom+PC_FX_DEF_SUCCESSOR):fc_get_u8(config+PC_SHOT_SOURCE_EFFECT);
    beam->show_hit=0;
    FcShotTarget aim={.targeted=target!=0,.custom=custom!=0};
    if (target && custom) aim.socket=fc_get_u8(custom+PC_STRAND_DEF_SOCKET);
    else if (target && source==FC_SHOT_BY_PLAYER) aim.kind=fc_get_u8(config+PC_VARIANT_KIND);
    switch (fc_action_endpoint(source,aim)) {
    case FC_ENDPOINT_FORWARD: {
        uint32_t facing=actor+(source==FC_SHOT_BY_PLAYER?PC_MOTION_FACING_X:PC_MOTION_DIRECTION);
        int16_t reach=fc_get_u16(config+PC_SHOT_REACH);
        for (unsigned i=0;i<3;i++)
            beam->point[i]=beam->origin[i]+fc_action_forward(fc_get_u32(facing+4*i),reach);
        break;
    }
    case FC_ENDPOINT_SOCKET:
        fc_model_socket(target+PC_ACTOR_MODEL,aim.socket,beam->point);
        break;
    case FC_ENDPOINT_CENTER:
        memcpy(beam->point,fc_game_pointer(target+PC_ACTOR_BOUND_CENTER),sizeof beam->point);
        break;
    case FC_ENDPOINT_EFFECT: case FC_ENDPOINT_WEAPON:
        return scatter_beam(beam,weapon,target,scatter_radius(source,config,custom,target));
    }
    return target;
}

void fc_draw_beam(const FcWeaponBeam *beam,enum FcShotSource source) {
    uint32_t custom=beam->custom;
    uint16_t width=custom?fc_get_u16(custom+PC_STRAND_DEF_WIDTH):24;
    uint32_t head=fc_fixed_endpoint(beam->origin,0,width,0);
    uint16_t end=source==FC_SHOT_BY_ACTOR?16:0;
    if (custom) end=(fc_get_u8(custom+PC_STRAND_DEF_FLAGS)&FC_STRAND_ZERO_END_WIDTH)?0:width;
    uint32_t tail=fc_fixed_endpoint(beam->point,0,end,0);
    FcStrandStyle style={32,1,127,127,255,682,16384,-12288,0,0,0,1};
    if (custom) style=fc_strand_style(custom);
    fc_build_strand(head,tail,style);
}

void fc_apply_weapon_impact(uint32_t source,uint32_t target,uint32_t amount,uint8_t kind) {
    FcActorImpact hit={.id=fc_get_u16(source+PC_ACTOR_NUMBER),.source=source,
                       .amount=fc_get_u16(amount),.kind=kind};
    fc_actor_dispatch(fc_get_u32(target+PC_ACTOR_METHOD),fc_impact_message(target,&hit,0));
}

static void beam_effects(const FcWeaponBeam *beam,uint32_t weapon,uint32_t actor) {
    uint32_t placement[19]={768};
    uint8_t *fields=(uint8_t *)placement;
    if (beam->show_hit) {
        uint8_t id=fc_get_u8(fc_get_u32(weapon+PC_CADENCE_CONFIG)+PC_SHOT_POINT_EFFECT);
        if (id) {
            memcpy(placement+4,beam->point,sizeof beam->point);
            fields[73]=4;
            fc_request_effect(0,id,placement,0,0);
        }
    }
    if (beam->source_effect) {
        uint32_t model=actor+PC_ACTOR_MODEL;
        int8_t socket=fc_get_u8(weapon+PC_CADENCE_SOCKET);
        fc_model_socket(model,socket,placement+4);
        placement[0]=768;
        placement[17]=model;
        fields[72]=0;
        fields[73]=101;
        fc_request_effect(0,beam->source_effect,placement,0,0);
    }
}

void fc_fire_weapon_impact(uint32_t weapon,uint32_t actor,const uint32_t origin[3],
                           uint32_t target,uint8_t kind) {
    FcWeaponBeam beam={0};
    memcpy(beam.origin,origin,sizeof beam.origin);
    uint32_t config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
    if (fc_get_u8(config+PC_FIRE_ACTION)==FC_ACTION_STRAND)
        beam.custom=fc_beam_definition(0,config);
    target=fc_aim_beam(&beam,FC_SHOT_BY_ACTOR,weapon,config,actor,target);
    uint32_t point[3];
    if (fc_cast_ray(beam.origin,beam.point,point,NULL,1)) {
        memcpy(beam.point,point,sizeof point);
        beam.show_hit=1;
    } else if (target) {
        config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
        fc_apply_weapon_impact(actor,target,config+PC_SHOT_AMOUNT,kind);
    }
    config=fc_get_u32(weapon+PC_CADENCE_CONFIG);
    if (fc_get_u8(config+PC_FIRE_ACTION)==FC_ACTION_STRAND) fc_draw_beam(&beam,FC_SHOT_BY_ACTOR);
    beam_effects(&beam,weapon,actor);
}
