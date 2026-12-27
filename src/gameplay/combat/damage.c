#include "damage.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/player/vitals.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "rendering/effects/native_effectsvc.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/view/native_view.h"
#if defined(FC_DESKTOP_PLAYER)
#include "ui/developer.h"
#endif

/* Optional tank protection suppresses just the subtraction. The injury
   band, killer, hit bit and script checks still see the resulting health. */
static uint16_t after_damage(uint32_t actor,uint16_t current,uint16_t amount) {
#if defined(FC_DESKTOP_PLAYER)
    if (fc_dev_block_tank(actor)) return current;
#else
    (void)actor;
#endif
    return current-amount;
}

static void hit_script(uint32_t actor,uint32_t program,uint32_t id) {
    int dead=fc_actor_dying(fc_get_u16(actor+PC_ACTOR_HEALTH));
    fc_run_expression(program,dead,id,actor);
}

uint32_t fc_actor_packet(uint32_t actor,const FcDamagePacket *packet) {
    uint16_t amount=packet->amount;
    if (!amount) return 0;
    uint16_t previous=fc_get_u16(actor+PC_ACTOR_HEALTH);
    uint16_t next=after_damage(actor,previous,amount);
    fc_set_u16(actor+PC_ACTOR_HEALTH,next);
    if (fc_actor_dying(next)) {
        uint32_t source=packet->source;
        if (source) fc_set_u32(actor+PC_ACTOR_KILLER,fc_get_u32(source+PC_ACTOR_ID));
    } else if (fc_get_u8(actor+PC_ACTOR_BANDS) &&
               !(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS)) {
        fc_refresh_injury(actor,(int16_t)previous);
    }
    /* The injury callback can change the flags, program and health. */
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    uint32_t program=fc_get_u32(actor+PC_ACTOR_HIT_SCRIPT);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags|FC_ACTOR_HIT);
    if (program) hit_script(actor,program,packet->id&0x7fff);
    return amount;
}

static void mark_impact(uint32_t actor,FcHitEffect effect) {
    if (effect.update_kind)
        fc_set_u8(actor+PC_ACTOR_DAMAGE_KIND,fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND)|effect.mark);
}
static void mark_contact(uint32_t actor) {
    fc_set_u8(actor+PC_ACTOR_DAMAGE_KIND,fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND)&15);
}

void fc_actor_contact(FcActorMessage message) {
    uint32_t actor=message.actor,other=message.argument;
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    if (flags&FC_ACTOR_REJECT_HITS) return;
    const FcActorImpact *hit=message.method==FC_HIT_IMPACT?message.impact:NULL;
    uint16_t amount=hit?hit->amount:fc_get_u16(other+PC_ACTOR_CONTACT_DAMAGE);
    uint32_t id=hit?hit->id:fc_get_u16(other+PC_ACTOR_NUMBER);
    if (!fc_hit_positive(FC_HIT_CONTACT,amount)) return;

    uint16_t previous=fc_get_u16(actor+PC_ACTOR_HEALTH);
    uint16_t next=after_damage(actor,previous,amount);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags|FC_ACTOR_HIT);
    fc_set_u16(actor+PC_ACTOR_HEALTH,next);
    if (hit) mark_impact(actor,fc_hit_effect(hit->kind));
    else mark_contact(actor);
    if (fc_actor_dying(next)) {
        if (!hit) fc_set_u32(actor+PC_ACTOR_KILLER,fc_get_u32(other+PC_ACTOR_ID));
        else if (hit->source)
            fc_set_u32(actor+PC_ACTOR_KILLER,fc_get_u32(hit->source+PC_ACTOR_ID)|FC_IMPACT_ID_TAG);
    } else if (fc_get_u8(actor+PC_ACTOR_BANDS) && !(flags&FC_ACTOR_SKIP_BANDS)) {
        fc_refresh_injury(actor,(int16_t)previous);
    }
    uint32_t program=fc_get_u32(actor+PC_ACTOR_HIT_SCRIPT);
    if (program) hit_script(actor,program,id&0x7fff);
}

/* Protection and camera feedback belong to each player separately. */
static void reduce_health(uint32_t actor,uint32_t amount) {
    uint16_t previous=fc_get_u16(actor+PC_ACTOR_HEALTH);
    if ((int32_t)amount<=0) return;
    uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int8_t index=(int8_t)fc_get_u8(state+PC_PLAYER_INDEX);
    if (fc_get_u8(PC_PLAYER_OVERRIDE+index)) return;
#ifdef FC_DESKTOP_PLAYER
    if (fc_dev_block_player(actor)) return;
#endif
    int16_t shield=(int16_t)fc_get_u16(state+PC_PLAYER_PROTECTION);
    FcPlayerDeduction loss=fc_player_deduction(previous,amount,shield);
    if (!loss.apply) return;

    uint32_t proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
    fc_set_u16(actor+PC_ACTOR_HEALTH,loss.remaining);
    fc_set_u16(proxy+PC_ACTOR_HEALTH,loss.remaining);
    int16_t maximum=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    state=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int16_t impact=(int16_t)fc_get_u16(state+PC_PLAYER_IMPACT);
    FcDamageFeedback feedback=fc_damage_feedback(amount,maximum,impact);
    fc_set_u16(state+PC_PLAYER_IMPACT,feedback.stored);
    uint32_t mode=fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE);
    fc_shake_view(actor,fc_damage_shake(feedback,mode!=0));
    if (fc_get_u8(actor+PC_ACTOR_BANDS) && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS))
        fc_refresh_injury(actor,(int16_t)previous);
}

void fc_player_hit(uint32_t actor,uint32_t amount,uint32_t id) {
    if (fc_get_u8(actor+PC_ACTOR_FLAGS)&FC_ACTOR_REJECT_HITS) return;
    reduce_health(actor,amount);
    if (fc_actor_dying(fc_get_u16(actor+PC_ACTOR_HEALTH))) fc_set_u32(actor+PC_ACTOR_KILLER,id);
    if ((int32_t)amount>0) {
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
        uint32_t proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
        fc_set_u32(actor+PC_ACTOR_FLAGS,flags|FC_ACTOR_HIT);
        fc_set_u32(proxy+PC_ACTOR_FLAGS,fc_get_u32(proxy+PC_ACTOR_FLAGS)|FC_ACTOR_HIT);
    }
    /* The packet script already saw temporary health. The player script
       sees the resolved source number and health after protection. */
    if (fc_get_u32(actor+PC_ACTOR_HIT_SCRIPT)) {
        uint32_t source=fc_find_actor_by_id(id&FC_SOURCE_MASK);
        uint32_t number=source?(fc_get_u16(source+PC_ACTOR_NUMBER)&0x3fff):UINT32_MAX;
        hit_script(actor,fc_get_u32(actor+PC_ACTOR_HIT_SCRIPT),number);
    }
    if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)<=1 ||
        fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)) return;
    /* In Crime War the full amount reaches each occupied partner slot.
       A callback can replace either slot or the owner's private state. */
    for (int i=0;i<2;++i) {
        uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
        if ((int8_t)fc_get_u8(state+PC_PLAYER_INDEX)==i) continue;
        uint32_t partner=fc_get_u32(PC_PLAYER_ACTORS+4*i);
        if (partner) reduce_health(partner,amount);
    }
}

void fc_player_contact(FcActorMessage message) {
    uint32_t actor=message.actor,id;
    uint16_t amount;
    if (message.method==FC_HIT_IMPACT) {
        const FcActorImpact *hit=message.impact;
        id=hit->source?(fc_get_u32(hit->source+PC_ACTOR_ID)|FC_IMPACT_ID_TAG):0;
        amount=hit->amount;
        FcHitEffect effect=fc_hit_effect(hit->kind);
        if (effect.start_effect) {
            uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
            fc_set_u16(state+PC_PLAYER_EFFECT_TIME,FC_IMPACT_EFFECT_TIME);
            fc_start_impact_effect(actor);
        }
        mark_impact(actor,effect);
    } else {
        uint32_t other=message.argument;
        if (fc_get_u8(other+PC_ACTOR_FLAGS)&0x40) return;
        id=fc_get_u32(other+PC_ACTOR_ID);
        amount=fc_get_u16(other+PC_ACTOR_CONTACT_DAMAGE);
        mark_contact(actor);
    }
    if (fc_hit_positive(FC_HIT_CONTACT,amount)) fc_player_hit(actor,amount,id);
}

/* Nested blasts see the current cone and ring gates. Their callbacks can
   also clear a gate while an outer pass is still walking the roster. */
enum {
    CONE_X=0x4a13c0, CONE_Z=0x4a13c4, CONE_THRESHOLD=0x4a13cc,
    EFFECT_INNER=0x4a13e8, EFFECT_CONE=0x4a13ec, EFFECT_PLANES=0x4a13f0,
    BOUND_RADIUS=104
};

static int between_planes(uint32_t actor,const volatile uint32_t origin[3]) {
    uint8_t planes=fc_get_u8(EFFECT_PLANES);
    if (!(planes&1)) return 1;
    uint32_t radius=fc_get_u32(actor+BOUND_RADIUS)+4096;
    uint32_t y=fc_get_u32(actor+PC_ACTOR_CENTER_Y);
    if ((int32_t)(y+radius)<(int32_t)origin[1]) return 0;
    return (planes&2) || (int32_t)(y-radius)<=(int32_t)origin[1];
}

static int in_cone(uint32_t actor,const volatile uint32_t origin[3],uint32_t distance) {
    if (!fc_get_u8(EFFECT_CONE)) return 1;
    uint32_t z=fc_get_u32(actor+PC_ACTOR_Z)-origin[2];
    uint32_t sum=fc_effect_projection(z,distance,(int16_t)fc_get_u16(CONE_Z));
    uint32_t x=fc_get_u32(actor+PC_ACTOR_X)-origin[0];
    sum+=fc_effect_projection(x,distance,(int16_t)fc_get_u16(CONE_X));
    return (int32_t)sum>=(int16_t)fc_get_u16(CONE_THRESHOLD);
}

void fc_area_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,uint32_t source) {
    FcEffectFalloff falloff=fc_effect_falloff(power,radius);
    /* Latch the source, team filter and count. Coordinates, recipients
       and spatial gates are live again after every callback. */
    FcDamagePacket packet={.source=source,.flags=(int32_t)fc_get_u32(EFFECT_INNER)>0};
    if (source) packet.id=fc_get_u16(source+PC_ACTOR_NUMBER);
    int32_t count=(int32_t)fc_get_u32(PC_ACTIVE_COUNT);
    for (int32_t i=0;i<count;++i) {
        uint32_t actor=fc_get_u32(PC_ACTIVE_SLOTS+4u*i);
        if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) continue;
        if (fc_get_u32(actor+PC_ACTOR_FLAGS)&0x200080) continue;
        uint32_t distance=fc_ground_distance(origin,fc_game_pointer(actor+PC_ACTOR_X));
        if ((int32_t)distance>=(int32_t)radius ||
            (int32_t)distance<(int32_t)fc_get_u32(EFFECT_INNER)) continue;
        if (!between_planes(actor,origin) || !in_cone(actor,origin,distance)) continue;
        packet.amount=fc_fixed_product(falloff.multiplier,radius-distance)>>16;
        if (packet.amount)
            fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),fc_packet_message(actor,&packet));
    }
}

void fc_ring_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,
                    uint32_t inner,uint32_t source,uint8_t planes) {
    fc_set_u32(EFFECT_INNER,inner);
    fc_set_u8(EFFECT_PLANES,planes|1);
    fc_area_damage(origin,power,radius,source);
    fc_set_u8(EFFECT_PLANES,0);
    fc_set_u32(EFFECT_INNER,0);
}

void fc_cone_damage(const volatile uint32_t origin[3],uint32_t power,uint32_t radius,
                    uint32_t inner,const volatile uint32_t direction[3],uint32_t threshold,
                    uint32_t source) {
    fc_set_u16(CONE_X,fc_asr32(direction[0],4));
    fc_set_u16(CONE_Z,fc_asr32(direction[2],4));
    fc_set_u16(CONE_THRESHOLD,fc_asr32(threshold,4));
    fc_set_u32(EFFECT_INNER,inner);
    fc_set_u8(EFFECT_CONE,1);
    fc_area_damage(origin,power,radius,source);
    fc_set_u8(EFFECT_CONE,0);
    fc_set_u32(EFFECT_INNER,0);
}
