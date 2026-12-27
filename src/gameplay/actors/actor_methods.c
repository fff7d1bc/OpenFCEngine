/* Each instance selects a method independently of its authored class.
   Forwarded messages keep their complete payload through nested calls. */
#include "rendering/models/player_draw.h"
#include "gameplay/player/player_setup.h"
#include "gameplay/player/player_update.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/combat/damage.h"
#include "rendering/models/animation.h"
#include "resources/game_pool.h"
#include "actor_callbacks.h"
#include "actor_dispatch_rules.h"
#include "rewrite_actor_layout.h"
#include "rewrite_component_layout.h"
#include "rewrite_hinge_frame.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include "native_actorsvc.h"
#include "gameplay/combat/native_health.h"

uint32_t fc_remains_method(FcActorMessage message) {
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 160;
    case FC_ACTOR_INIT_METHOD:
        fc_initialize_remains(message.actor,message.request);
        return 0;
    case FC_ACTOR_DEATH_METHOD: case FC_ACTOR_TICK_METHOD: return 0;
    default: return fc_common_actor_method(message);
    }
}

/* An authored class 11 model and the child created by build_base
   share this handler. Only the child has an aiming component as parent. */
uint32_t fc_linked_model_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    enum FcLinkedModelAction action=fc_linked_model_action(message.method);
    switch (action) {
    case FC_LINK_SIZE: return PC_LINKED_BYTES;
    case FC_LINK_INIT:
        fc_initialize_link(message);
        return 0;
    case FC_LINK_PAIR_QUERY: {
        uint32_t parent=fc_get_u32(actor+PC_LINKED_PARENT);
        int unrelated=parent!=message.argument;
        if (parent && fc_get_u32(parent+PC_COMPONENT_EXTRA)==message.argument) unrelated=0;
        return unrelated;
    }
    case FC_LINK_TICK: {
        uint32_t shape=actor+PC_ACTOR_MODEL;
        uint32_t model=fc_get_u32(shape);
        if (fc_get_u32(model+PC_COMPONENT_MODEL_ANIM)) {
            fc_clip_step(actor,actor+PC_LINKED_ANIMATION,message.argument,0);
            uint32_t frame=(uint32_t)(int16_t)fc_get_u16(actor+PC_LINKED_ANIM_FRAME);
            fc_frame_bounds(shape,frame);
        }
        return 0;
    }
    case FC_LINK_PACKET: case FC_LINK_CONTACT: case FC_LINK_IMPACT: {
        uint32_t parent=fc_get_u32(actor+PC_LINKED_PARENT);
        switch (fc_linked_model_hit(action,parent!=0)) {
        case FC_LINK_COMMON_HIT: return fc_common_actor_method(message);
        case FC_LINK_IGNORE_PACKET: return 0;
        case FC_LINK_CALL_PARENT:
            message.actor=parent;
            fc_aiming_component_method(message);
            return 0;
        }
        break;
    }
    case FC_LINK_COMMON: break;
    }
    return fc_common_actor_method(message);
}

/* Only a live squad searches a signed span for the first matching part.
   A carrier clears the single slot without checking its contents. */
static void part_unlink(uint32_t actor) {
    uint32_t parent=fc_get_u32(actor+PC_HINGE_PARENT);
    if (fc_get_u8(parent+PC_ACTOR_CLASS)!=FC_CLASS_SQUAD) {
        fc_set_u32(parent+PC_ACTOR_PARTS,0);
        return;
    }
    if (!fc_get_u32(parent+PC_ACTOR_ID)) return;
    int8_t count=(int8_t)fc_get_u8(parent+PC_SQUAD_PART_COUNT);
    for (int32_t i=0;fc_squad_in_span(i,count);++i) {
        uint32_t slot=parent+PC_ACTOR_PARTS+4*(uint32_t)i;
        if (fc_get_u32(slot)==actor) {
            fc_set_u32(slot,0);
            break;
        }
    }
}

uint32_t fc_compound_part_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    enum FcPartAction action=fc_linked_methods(message.method).part;
    switch (action) {
    case FC_PART_SIZE: return 240;
    case FC_PART_INIT:
        fc_initialize_part(actor,message.request);
        return 0;
    case FC_PART_DIFFERENT: return fc_get_u32(actor+PC_HINGE_PARENT)!=message.argument;
    case FC_PART_RELEASE:
        part_unlink(actor);
        /* A cleared slot can alias the flags or parent pointer. */
        /* fall through */
    case FC_PART_AFTER_UNLINK: case FC_PART_DAMAGE: case FC_PART_CONTACT: {
        uint8_t flags=fc_get_u8(actor+PC_HINGE_FLAGS);
        switch (fc_part_response(action,flags)) {
        case FC_PART_MARK_OWNER_DYING: {
            uint32_t parent=fc_get_u32(actor+PC_HINGE_PARENT);
            fc_set_u16(parent+PC_ACTOR_HEALTH,UINT16_MAX);
            break;
        }
        case FC_PART_FORWARD: {
            message.actor=fc_get_u32(actor+PC_HINGE_PARENT);
            uint8_t type=fc_get_u8(message.actor+PC_ACTOR_CLASS);
            fc_actor_dispatch(fc_part_owner(type),message);
            return 0;
        }
        case FC_PART_IGNORE: return 0;
        case FC_PART_LOCAL: break;
        }
        break;
    }
    case FC_PART_EMPTY: return 0;
    case FC_PART_COMMON: break;
    }
    return fc_common_actor_method(message);
}

static void pilot_hit(FcActorMessage message) {
    uint32_t actor=message.actor;
    if (message.packet->source==actor) return;
    FcPlayerPacket packet=fc_pilot_damage_packet((int32_t)fc_common_actor_method(message));
    if (!packet.amount) return;

    /* Common damage can run scripts that replace the proxy or source.
       Undo only the health change before player protection and co-op sharing. */
    uint32_t proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
    uint32_t flags=fc_get_u32(proxy+PC_ACTOR_FLAGS);
    fc_set_u32(proxy+PC_ACTOR_FLAGS,flags|packet.proxy_mark);
    uint16_t health=fc_get_u16(actor+PC_ACTOR_HEALTH);
    fc_set_u16(actor+PC_ACTOR_HEALTH,fc_pilot_undo_common_damage(health,packet));
    uint32_t source=message.packet->source;
    uint32_t id=source?fc_get_u32(source+PC_ACTOR_ID):0;
    fc_player_hit(actor,packet.amount,id);
}

/* Class 1 owns player state. Its class 18 proxy has a separate handler. */
uint32_t fc_player_mech_method(FcActorMessage message) {
    uint32_t actor=message.actor,other=message.argument;
    switch (fc_linked_methods(message.method).player) {
    case FC_PILOT_SIZE: return 244;
    case FC_PILOT_INIT:
        fc_initialize_player(message);
        return 0;
    case FC_PILOT_DIFFERENT:
        return fc_get_u32(actor+PC_ACTOR_SUPPORT)!=other &&
               fc_get_u32(actor+PC_ACTOR_PROXY)!=other;
    case FC_PILOT_TICK:
        fc_tick_player(actor,other);
        return 0;
    case FC_PILOT_DEATH:
        fc_player_death(actor);
        return 0;
    case FC_PILOT_RELEASE: {
        uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
        if (state) {
            fc_pool_free(state);
            fc_set_u32(actor+PC_ACTOR_PLAYER,0);
        }
        return 0;
    }
    case FC_PILOT_HIT:
        pilot_hit(message);
        return 0;
    case FC_PILOT_EMPTY: return 0;
    case FC_PILOT_CONTACT:
        fc_player_contact(message);
        return 0;
    case FC_PILOT_COMMON: break;
    }
    return fc_common_actor_method(message);
}

uint32_t fc_player_proxy_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (fc_linked_methods(message.method).proxy) {
    case FC_BODY_SIZE: return 184;
    case FC_BODY_INIT:
        fc_initialize_proxy(actor,message.request);
        return 0;
    case FC_BODY_DIFFERENT: return fc_get_u32(actor+PC_PROXY_OWNER)!=message.argument;
    case FC_BODY_DRAW: {
        uint32_t owner=fc_get_u32(actor+PC_PROXY_OWNER);
        if (fc_get_u8(owner+PC_ACTOR_FLAGS)&32) return 0;
        fc_draw_player_proxy(actor);
        return 5;
    }
    case FC_BODY_CONTACT:
        message.actor=fc_get_u32(actor+PC_PROXY_OWNER);
        fc_player_contact(message);
        return 0;
    case FC_BODY_EMPTY: return 0;
    case FC_BODY_STOP:
        if (fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)==1) return 0;
        break;
    case FC_BODY_COMMON: break;
    }
    return fc_common_actor_method(message);
}

/* After campaign loss the player and proxy forward only the later
   sweep release. */
uint32_t fc_lost_player_method(FcActorMessage message) {
    return message.method==FC_ACTOR_RELEASE_METHOD?fc_player_mech_method(message):0;
}
uint32_t fc_lost_proxy_method(FcActorMessage message) {
    return message.method==FC_ACTOR_RELEASE_METHOD?fc_common_actor_method(message):0;
}
