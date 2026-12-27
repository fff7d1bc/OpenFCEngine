/* Message handlers for split shells and mines. */
#include "projectile_motion.h"
#include "projectile_launch.h"
#include "rewrite_field_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_dispatch_rules.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_actorsvc.h"
#include "gameplay/combat/damage.h"
#include "gameplay/missions/mission_rules.h"
#include "math/native_geometry.h"
#include "math/normal_table.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"

static void projectile_model_point(uint32_t actor) {
    uint32_t frame=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t point=pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(point),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static void projectile_packet(FcActorMessage message) {
    uint32_t source=message.packet->source;
    if (!source) return;
    if (message.packet->flags&FC_SHOT_PACKET_CHECK_TEAM) {
        uint8_t team=fc_get_u8(source+PC_ACTOR_TEAM);
        if (team==fc_get_u8(message.actor+PC_ACTOR_TEAM)) return;
    }
    fc_common_actor_method(message);
}

static void split_advance(FcActorMessage message) {
    uint32_t actor=message.actor;
    fc_advance_split(actor,message.argument);
    /* Choose a basis from X and Y. The ground test uses X and Z. */
    uint32_t x=fc_get_u32(actor+PC_MOTION_DIRECTION);
    uint32_t y=fc_get_u32(actor+PC_MOTION_DIRECTION+4);
    uint32_t magnitude=fc_magnitude32(x)+fc_magnitude32(y);
    FcBasis kind=(int32_t)magnitude<16?FC_SIDE_AXIS:FC_FORWARD;
    fc_orientation(kind,fc_game_pointer(actor+PC_MOTION_DIRECTION),NULL,
                   fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(fc_get_u32(PC_NORM_TABLE)));
    uint32_t distance=fc_ground_distance(fc_game_pointer(actor+PC_ACTOR_X),
                                         fc_game_pointer(actor+PC_SPLIT_SOURCE_CENTER));
    if ((int32_t)distance>0x58000) fc_retire_actor(actor);
    projectile_model_point(actor);
}

uint32_t fc_split_effect_method(FcActorMessage message) {
    uint32_t actor=message.actor,other=message.argument;
    switch (fc_split_mine_action(message.method)) {
    case FC_PROJECTILE_SIZE: return PC_SPLIT_BYTES;
    case FC_PROJECTILE_INIT:
        fc_initialize_split(actor,message.request);
        return 0;
    case FC_PROJECTILE_TICK:
        split_advance(message);
        return 0;
    case FC_PROJECTILE_QUERY: {
        uint16_t number=fc_get_u16(actor+PC_ACTOR_NUMBER);
        return number!=fc_get_u16(other+PC_ACTOR_NUMBER) && fc_get_u32(actor+PC_SPLIT_SOURCE)!=other;
    }
    case FC_PROJECTILE_CONTACT:
        fc_set_u16(actor+PC_ACTOR_HEALTH,UINT16_MAX);
        return 0;
    case FC_PROJECTILE_DEATH:
        fc_split_explosion(actor,message.extra);
        return fc_common_actor_method(message);
    case FC_PROJECTILE_PACKET:
        projectile_packet(message);
        return 0;
    case FC_PROJECTILE_IGNORE: return 0;
    case FC_PROJECTILE_COMMON: break;
    }
    return fc_common_actor_method(message);
}

static void mine_detonate(FcActorMessage message) {
    uint32_t actor=message.actor;
    uint32_t owner=fc_get_u32(actor+PC_MINE_OWNER);
    uint32_t radius=fc_get_u32(actor+PC_MINE_BLAST_RADIUS);
    uint32_t damage=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_CONTACT_DAMAGE);
    fc_area_damage(fc_game_pointer(actor+PC_ACTOR_X),damage,radius,owner);
    /* Area damage can run other actors. Use the current radius. */
    radius=fc_get_u32(actor+PC_MINE_BLAST_RADIUS);
    fc_set_u32(actor+PC_FIELD_CLEARANCE,fc_asr32(radius,1));
    fc_common_actor_method(message);
}

uint32_t fc_mine_method(FcActorMessage message) {
    uint32_t actor=message.actor,other=message.argument;
    switch (fc_split_mine_action(message.method)) {
    case FC_PROJECTILE_SIZE: return PC_MINE_BYTES;
    case FC_PROJECTILE_INIT:
        fc_initialize_mine(actor,message.request);
        return 0;
    case FC_PROJECTILE_TICK:
        fc_advance_mine(actor,other);
        projectile_model_point(actor);
        return 0;
    case FC_PROJECTILE_QUERY: {
        uint32_t owner=fc_get_u32(actor+PC_MINE_OWNER);
        if (owner) {
            uint32_t number=fc_get_u16(owner+PC_ACTOR_NUMBER);
            if (number==fc_get_u16(other+PC_ACTOR_NUMBER)) return 0;
        }
        return fc_get_u8(other+PC_ACTOR_CLASS)!=FC_CLASS_MINE;
    }
    case FC_PROJECTILE_CONTACT:
        fc_set_u16(actor+PC_ACTOR_HEALTH,UINT16_MAX);
        return 0;
    case FC_PROJECTILE_PACKET:
        projectile_packet(message);
        return 0;
    case FC_PROJECTILE_DEATH:
        mine_detonate(message);
        return 0;
    case FC_PROJECTILE_IGNORE: return 0;
    case FC_PROJECTILE_COMMON: break;
    }
    return fc_common_actor_method(message);
}
