/* Actor messages and the remaining animation, damage and construction services. */
#include "rendering/effects/actor_effects.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/combat/damage.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/animation.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/physics/vehicle_pose.h"
#include "gameplay/physics/floor.h"
#include "rendering/opengl/wide.h"
#include "gameplay/ai/rewrite_navigation.h"
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/player/vitals.h"
#include "rendering/models/native_packed.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "math/native_math.h"
#include "math/native_rng.h"
#include "native_actorsvc.h"
#include "platforms.h"
#include "math/native_integer.h"
#include "actor_callbacks.h"
#include "actor_dispatch_rules.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/scripts/native_commands.h"
#include "rewrite_actor_layout.h"
#include "mounted_part.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include "core/play_session.h"
#include "math/rewrite_angles.h"
#include "math/native_geometry.h"

#ifndef FC_TEST_ORDERED
/* Shared method behaviors for ordinary actors. Query arguments retain
   the complete data word, including negative values. */
uint32_t fc_common_actor_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 160;
    case FC_ACTOR_INIT_METHOD:
        fc_initialize_actor(message);
        return 0;
    case FC_ACTOR_DRAW_METHOD:
        if (fc_get_u8(actor+PC_ACTOR_FLAGS)&0x20) return 0;
        return fc_draw_actor(actor,1);
    case FC_ACTOR_DEATH_METHOD:
        return fc_end_actor(actor,1,1);
    case FC_HIT_PACKET:
        return fc_actor_packet(actor,message.packet);
    case FC_HIT_CONTACT: case FC_HIT_IMPACT:
        fc_actor_contact(message);
        return 0;
    case 12:
        return fc_query_actor(actor,message.argument);
    case 15: {
        uint32_t x=fc_get_u32(actor+0x78);
        uint32_t z=fc_get_u32(actor+0x80);
        return fc_asr32(fc_heading(z,x,pc_bearing_knots()),12)&4095;
    }
    case FC_ACTOR_QUERY_METHOD: case 16: return 1;
    case FC_ACTOR_RELEASE_METHOD: case FC_ACTOR_TICK_METHOD:
    case 7: case 8: case 13: return 0;
    default: return UINT32_MAX;
    }
}

#endif

uint32_t fc_query_actor(uint32_t actor,uint32_t field) {
    switch (field) {
    case 0: return (uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
    case 1: return fc_get_u32(actor+PC_ACTOR_X);
    case 2: return fc_get_u32(actor+PC_ACTOR_Y);
    case 3: return fc_get_u32(actor+PC_ACTOR_Z);
    case 4: return fc_get_u32(actor+132);
    case 5: {
        /* Both player slots participate even in a single-player game. */
        uint32_t nearest=INT32_MAX;
        for (uint32_t slot=PC_PLAYER_ACTORS;slot<PC_PLAYER_ACTORS+8;slot+=4) {
            uint32_t player=fc_get_u32(slot);
            uint32_t gap=fc_separation(fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER),
                                       fc_game_pointer(player+PC_ACTOR_BOUND_CENTER));
            uint32_t radii=fc_get_u32(fc_get_u32(slot)+104);
            gap-=radii+fc_get_u32(actor+104);
            if ((int32_t)gap<(int32_t)nearest) nearest=gap;
        }
        return (int32_t)nearest<0?0:nearest;
    }
    case 7: return fc_get_u8(actor+PC_ACTOR_GROUP);
    case 8: return fc_get_u8(actor+PC_ACTOR_TEAM);
    default: return 0;
    }
}

#include "rewrite_part_layout.h"

static void initialize_carrier(FcActorMessage message) {
    fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
    uint32_t actor=message.actor;
    uint32_t definition=fc_actor_definition(message);
    uint32_t bank=fc_actor_references(message);
    uint32_t model_slot=fc_get_u32(bank+PC_PART_MODEL_SLOTS);
    uint32_t child=fc_create_part(actor,definition,0,model_slot,0);
    fc_set_u32(actor+PC_ACTOR_PARTS,child);
    fc_set_u32(actor+PC_ANIMATED_CADENCE,0);
    fc_set_u32(child+PC_ACTOR_FLAGS,fc_get_u32(child+PC_ACTOR_FLAGS)|FC_PART_SPAWN_FLAG);
    fc_queue_actor_effect(fc_get_u32(actor+PC_ACTOR_PARTS));
}

static void initialize_squad(FcActorMessage message) {
    fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
    uint32_t actor=message.actor;
    uint32_t definition=fc_actor_definition(message);
    for (unsigned i=0;i<FC_COMMAND_PART_LIMIT;i++) {
        uint32_t slot=actor+PC_ACTOR_PARTS+4*i;
        uint32_t offset=PC_PART_MODEL_SLOTS+i*PC_PART_MODEL_STRIDE;
        uint32_t bank=fc_actor_references(message);
        if (!fc_get_u32(bank+offset)) {
            fc_set_u32(slot,0);
            continue;
        }
        /* The first slot inherits the initial cadence. Later armed
           sockets read both the bank and definition after the change. */
        if (i && fc_part_uses_cadence(fc_get_u8(definition+PC_OWNER_DEF_PART_FLAGS+i))) {
            uint32_t cadence=definition+PC_SQUAD_DEF_CADENCE+i*PC_SQUAD_CADENCE_STRIDE;
            fc_init_cadence(cadence,actor+PC_ANIMATED_CADENCE);
        }
        bank=fc_actor_references(message);
        uint32_t child=fc_create_part(actor,definition,i,fc_get_u32(bank+offset),1);
        fc_set_u32(slot,child);
        fc_set_u32(child+PC_ACTOR_FLAGS,fc_get_u32(child+PC_ACTOR_FLAGS)|FC_PART_SPAWN_FLAG);
    }
    /* The published span includes unused slots. */
    fc_set_u8(actor+PC_SQUAD_PART_COUNT,FC_COMMAND_PART_LIMIT);
    fc_set_u32(actor+PC_ANIMATED_CADENCE,0);
}

/* The hit flag store precedes the second slot read. A band check sees
   the old signed health as an argument and the new health on the part. */
static void svc_share_damage(uint32_t parent,uint32_t slot,uint32_t part) {
    uint32_t flags=fc_get_u32(parent+PC_ACTOR_FLAGS);
    uint32_t child=fc_get_u32(part+PC_ACTOR_FLAGS);
    fc_set_u32(part+PC_ACTOR_FLAGS,fc_part_hit_flags(flags,child,FC_ACTOR_HIT));
    part=fc_get_u32(slot);
    int check=fc_get_u8(part+PC_ACTOR_BANDS) &&
              !(fc_get_u32(part+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS);
    uint32_t previous=check?(uint32_t)(int16_t)fc_get_u16(part+PC_ACTOR_HEALTH):0;
    fc_set_u16(part+PC_ACTOR_HEALTH,fc_get_u16(parent+PC_ACTOR_HEALTH));
    if (check) {
        uint32_t current=fc_get_u32(slot);
        fc_refresh_injury(current,previous);
    }
}

uint32_t fc_single_part_owner_method(FcActorMessage message) {
    uint32_t actor=message.actor,slot=actor+PC_ACTOR_PARTS;
    switch (fc_part_owner_action(message.method)) {
    case FC_OWNER_SIZE: return PC_CARRIER_BYTES;
    case FC_OWNER_INIT:
        initialize_carrier(message);
        return 0;
    case FC_OWNER_DRAW: {
        if (fc_get_u8(actor+PC_ACTOR_FLAGS)&FC_COMMAND_HIDDEN) return 0;
        fc_common_actor_method(message);
        message.actor=fc_get_u32(slot);
        if (message.actor) fc_common_actor_method(message);
        return 0;
    }
    case FC_OWNER_TICK: {
        fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
        uint32_t part=fc_get_u32(slot);
        if (part) {
            /* The carrier copies health before the part step even if
               detached. This tick does not request a band check. */
            fc_set_u16(part+PC_ACTOR_HEALTH,fc_get_u16(actor+PC_ACTOR_HEALTH));
            part=fc_get_u32(slot);
            fc_update_mounted_part(part,message.argument);
        }
        return 0;
    }
    case FC_OWNER_DAMAGE: {
        fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
        uint32_t part=fc_get_u32(slot);
        if (part) svc_share_damage(actor,slot,part);
        return 0;
    }
    case FC_OWNER_RELEASE: {
        /* Mark the part for the active pass and leave its link intact. */
        uint32_t part=fc_get_u32(slot);
        if (part) fc_set_u16(part+PC_ACTOR_HEALTH,FC_CARRIER_RELEASE_HEALTH);
        break;
    }
    case FC_OWNER_COMMON: break;
    }
    return fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
}

#include "native_actor_selection.h"

/* Every child call may change the span or links before the next slot.
   The tick visits detached parts too. The health pass skips them. */
static void svc_squad_parts(FcActorMessage message,enum FcPartOwnerAction action) {
    uint32_t actor=message.actor;
    for (int32_t i=0;fc_squad_in_span(i,fc_get_u8(actor+PC_SQUAD_PART_COUNT));++i) {
        uint32_t slot=actor+PC_ACTOR_PARTS+4*i;
        uint32_t part=fc_get_u32(slot);
        if (!part) continue;
        switch (action) {
        case FC_OWNER_DRAW:
            message.actor=part;
            fc_common_actor_method(message);
            break;
        case FC_OWNER_TICK:
            fc_update_mounted_part(part,message.argument);
            break;
        case FC_OWNER_RELEASE:
            if (fc_roster_member(fc_get_u32(part+PC_ACTOR_ID)))
                fc_retire_actor(part);
            /* Clear the original slot even if release replaced its link. */
            fc_set_u32(slot,0);
            break;
        case FC_OWNER_DAMAGE:
            if (fc_part_attached(fc_get_u8(part+PC_HINGE_FLAGS)))
                svc_share_damage(actor,slot,part);
            break;
        default: break;
        }
    }
}

/* A Dreadnought in Precinct Assault and the objective turrets in
   Hell's Gate both use class 28. The template supplies the parts. */
uint32_t fc_multi_part_owner_method(FcActorMessage message) {
    enum FcPartOwnerAction action=fc_part_owner_action(message.method);
    switch (action) {
    case FC_OWNER_SIZE: return PC_SQUAD_BYTES;
    case FC_OWNER_INIT:
        initialize_squad(message);
        return 0;
    case FC_OWNER_DRAW:
        if (fc_get_u8(message.actor+PC_ACTOR_FLAGS)&FC_COMMAND_HIDDEN) return 0;
        fc_common_actor_method(message);
        svc_squad_parts(message,FC_OWNER_DRAW);
        return 0;
    case FC_OWNER_TICK: case FC_OWNER_DAMAGE:
        fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
        if (action==FC_OWNER_TICK) svc_squad_parts(message,FC_OWNER_TICK);
        svc_squad_parts(message,FC_OWNER_DAMAGE);
        return 0;
    case FC_OWNER_RELEASE:
        svc_squad_parts(message,FC_OWNER_RELEASE);
        break;
    case FC_OWNER_COMMON: break;
    }
    return fc_actor_dispatch(FC_ACTOR_ANIMATED,message);
}

#include "gameplay/ai/rewrite_route_layout.h"
enum { PC_CENTER_ROUTE=160, PC_CENTER_BYTES=288, FC_CENTER_DORMANT=0x40 };

static void svc_center_position(uint32_t actor,uint32_t model) {
    if (model) {
        uint32_t index=(uint32_t)(int16_t)fc_get_u16(actor+0x70);
        uint32_t frames=fc_get_u32(model+0x34);
        uint32_t position=frames+8+(index<<4);
        fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(position),fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
    } else {
        for (unsigned i=0;i<12;i+=4)
            fc_set_u32(actor+PC_ACTOR_BOUND_CENTER+i,fc_get_u32(actor+PC_ACTOR_X+i));
    }
}

static void svc_center_init(FcActorMessage message) {
    uint32_t actor=message.actor;
    fc_common_actor_method(message);
    uint32_t descriptor=fc_actor_definition(message);
    for (unsigned i=0;i<4;i++)
        fc_set_u8(actor+PC_CENTER_SETTINGS+i,fc_get_u8(descriptor+0x38+i));
    uint32_t refs=fc_actor_references(message);
    uint32_t graph=fc_get_u32(refs+0x18);
    fc_start_route(descriptor+0x24,actor+PC_CENTER_ROUTE,graph,actor);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)&0x7fffffff;
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
    svc_center_position(actor,model);
    if (!(fc_get_u8(actor+PC_CENTER_ROUTE+PC_ROUTE_FLAGS)&FC_CENTER_DORMANT))
        fc_set_u32(PC_ACTIVATION_CENTER,actor);
}

static void svc_center_tick(uint32_t actor,uint32_t elapsed) {
    if (fc_get_u8(actor+PC_ACTOR_INBOX)) fc_consume_byte_command(actor,115,PC_CENTER_PRESET);
    if (fc_update_route(actor+PC_CENTER_ROUTE,elapsed,actor))
        svc_center_position(actor,fc_get_u32(actor+PC_ACTOR_MODEL));
    uint32_t owner=fc_get_u32(PC_ACTIVATION_CENTER);
    int dormant=fc_get_u8(actor+PC_CENTER_ROUTE+PC_ROUTE_FLAGS)&FC_CENTER_DORMANT;
    if (owner==actor) {
        if (dormant) fc_set_u32(PC_ACTIVATION_CENTER,0);
    } else if (!dormant) fc_set_u32(PC_ACTIVATION_CENTER,actor);
}

uint32_t fc_activation_center_method(FcActorMessage message) {
    switch (fc_center_route(message.method).action) {
    case FC_CENTER_SIZE: return PC_CENTER_BYTES;
    case FC_CENTER_INIT:
        svc_center_init(message);
        return 0;
    case FC_CENTER_EMPTY: return 0;
    case FC_CENTER_RELEASE:
        if (fc_get_u32(PC_ACTIVATION_CENTER)==message.actor) fc_set_u32(PC_ACTIVATION_CENTER,0);
        break;
    case FC_CENTER_TICK:
        svc_center_tick(message.actor,message.argument);
        return 0;
    case FC_CENTER_COMMON: break;
    }
    return fc_common_actor_method(message);
}
