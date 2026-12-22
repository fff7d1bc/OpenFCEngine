#include "actor_dispatch_rules.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/ai/native_capture_policy.h"

enum FcProjectileAction fc_split_mine_action(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return FC_PROJECTILE_SIZE;
    case FC_ACTOR_INIT_METHOD: return FC_PROJECTILE_INIT;
    case FC_ACTOR_TICK_METHOD: return FC_PROJECTILE_TICK;
    case FC_ACTOR_DEATH_METHOD: return FC_PROJECTILE_DEATH;
    case FC_ACTOR_RELEASE_METHOD: return FC_PROJECTILE_IGNORE;
    case FC_HIT_PACKET: return FC_PROJECTILE_PACKET;
    case FC_ACTOR_QUERY_METHOD: return FC_PROJECTILE_QUERY;
    case FC_HIT_CONTACT: return FC_PROJECTILE_CONTACT;
    default: return FC_PROJECTILE_COMMON;
    }
}

enum FcLinkedModelAction fc_linked_model_action(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return FC_LINK_SIZE;
    case FC_ACTOR_INIT_METHOD: return FC_LINK_INIT;
    case FC_ACTOR_TICK_METHOD: return FC_LINK_TICK;
    case FC_HIT_PACKET: return FC_LINK_PACKET;
    case FC_ACTOR_QUERY_METHOD: return FC_LINK_PAIR_QUERY;
    case FC_HIT_CONTACT: return FC_LINK_CONTACT;
    case FC_HIT_IMPACT: return FC_LINK_IMPACT;
    default: return FC_LINK_COMMON;
    }
}

enum FcFlightStop fc_flight_stop(uint8_t movement) {
    switch (movement) {
    case FC_AIRCRAFT_WAIT_RESET: return FC_STOP_FORWARD;
    case FC_AIRCRAFT_FALLING: return FC_STOP_KEEP_FALLING;
    default: return FC_STOP_CHOOSE;
    }
}

/* Command 4 resets on zero as well as underflow. The pursuit
   and strategy countdowns wait until the stored value is negative. */
bool fc_captain_reset_due(uint16_t remaining) {
    return remaining==0 || fc_flight_due(remaining);
}

enum FcContactQuery fc_pad_query(uint8_t mode) {
    enum FcGrantAction action=fc_grant_contact(mode).action;
    if (action==FC_GRANT_IGNORE) return FC_NO_USE_QUERY;
    return action==FC_GRANT_OPEN ? FC_QUERY_ACTOR : FC_QUERY_ACTOR_AND_PLAYERS;
}

FcPadResult fc_pad_result(uint32_t eligibility) {
    /* A skipped check supplies zero. Even a failed check lets the
       other actor continue to contact geometry. */
    return (FcPadResult){.try_grant=(uint8_t)eligibility!=0,.pair_result=1};
}

enum FcContactQuery fc_trigger_query(uint8_t flags) {
    if (flags&FC_TRIGGER_DISABLED) return FC_NO_USE_QUERY;
    return flags&FC_TRIGGER_ONCE_PER_TICK ? FC_QUERY_ACTOR_AND_PLAYERS : FC_QUERY_ACTOR;
}

uint32_t fc_trigger_same_tick(uint32_t response,uint8_t current_flags) {
    /* The attached trigger's geometry result can use all 32 bits. */
    return current_flags&FC_TRIGGER_ONCE_PER_TICK ? 0 : response;
}

/* Only authored classes have catalog slots. The gaps include the player
   proxy and compound parts, whose owners install their callbacks. */
unsigned fc_catalog_slot(uint32_t actor_class) {
    if (actor_class>=8 && actor_class<=14) return 3+(actor_class-8);
    if (actor_class>=25 && actor_class<=38) return 12+(actor_class-25);
    switch (actor_class) {
    case FC_CLASS_PLAYER: return 0;
    case FC_CLASS_ANIMATED: return 1;
    case 6: return 2;
    case 16: return 10;
    case FC_CLASS_CARRIER: return 11;
    case FC_CATALOG_CLASSES: return 26; /* activation center */
    default: return 27;
    }
}

/* The catalog maps one-based authored classes to a selector. The five
   aiming variants and two contact triggers each share one handler. */
enum FcActorHandler fc_catalog_handler(uint32_t selector) {
    switch (selector) {
    case 0: return FC_ACTOR_PLAYER;
    case 1: return FC_ACTOR_ANIMATED;
    case 2: case 3: case 17: case 20: case 23: return FC_ACTOR_AIMING;
    case 4: return FC_ACTOR_FLIGHT;
    case 5: return FC_ACTOR_MOVING_SUPPORT;
    case 6: return FC_ACTOR_LINKED_MODEL;
    case 7: return FC_ACTOR_FIXED_SUPPORT;
    case 8: return FC_ACTOR_CLASS_13;
    case 9: case 25: return FC_ACTOR_TRIGGER;
    case 10: return FC_ACTOR_PICKUP;
    case 11: return FC_ACTOR_CARRIER;
    case 12: return FC_ACTOR_PLATFORM;
    case 13: return FC_ACTOR_RIG;
    case 14: return FC_ACTOR_FIELD;
    case 15: return FC_ACTOR_SQUAD;
    case 16: return FC_ACTOR_TELEPORT;
    case 18: return FC_ACTOR_FORCE;
    case 19: return FC_ACTOR_SUPPLY_PAD;
    case 21: return FC_ACTOR_VIDEO;
    case 22: return FC_ACTOR_MARKER;
    case 24: return FC_ACTOR_STRATEGIST;
    case 26: return FC_ACTOR_ACTIVATION_CENTER;
    default: return FC_ACTOR_NONE;
    }
}

FcLinkedMethods fc_linked_methods(uint32_t method) {
    switch (method) {
    case FC_ACTOR_SIZE_METHOD: return (FcLinkedMethods){FC_PILOT_SIZE,FC_BODY_SIZE,FC_PART_SIZE};
    case FC_ACTOR_INIT_METHOD: return (FcLinkedMethods){FC_PILOT_INIT,FC_BODY_INIT,FC_PART_INIT};
    case FC_ACTOR_DRAW_METHOD: return (FcLinkedMethods){FC_PILOT_EMPTY,FC_BODY_DRAW,FC_PART_EMPTY};
    case FC_ACTOR_DEATH_METHOD: return (FcLinkedMethods){FC_PILOT_DEATH,FC_BODY_STOP,FC_PART_COMMON};
    case FC_ACTOR_RELEASE_METHOD: return (FcLinkedMethods){FC_PILOT_RELEASE,FC_BODY_COMMON,FC_PART_RELEASE};
    case FC_ACTOR_TICK_METHOD: return (FcLinkedMethods){FC_PILOT_TICK,FC_BODY_EMPTY,FC_PART_EMPTY};
    case FC_HIT_PACKET: return (FcLinkedMethods){FC_PILOT_HIT,FC_BODY_EMPTY,FC_PART_DAMAGE};
    case FC_ACTOR_QUERY_METHOD: return (FcLinkedMethods){FC_PILOT_DIFFERENT,FC_BODY_DIFFERENT,FC_PART_DIFFERENT};
    case FC_HIT_CONTACT: case FC_HIT_IMPACT:
        return (FcLinkedMethods){FC_PILOT_CONTACT,FC_BODY_CONTACT,FC_PART_CONTACT};
    default: return (FcLinkedMethods){FC_PILOT_COMMON,FC_BODY_COMMON,FC_PART_COMMON};
    }
}

enum FcPartResponse fc_part_response(enum FcPartAction action,uint8_t flags) {
    if (!fc_part_attached(flags)) return FC_PART_LOCAL;
    switch (action) {
    case FC_PART_DAMAGE: return FC_PART_IGNORE;
    case FC_PART_CONTACT: return FC_PART_FORWARD;
    case FC_PART_RELEASE:
    case FC_PART_AFTER_UNLINK: return FC_PART_MARK_OWNER_DYING;
    default: return FC_PART_LOCAL;
    }
}

enum FcActorHandler fc_part_owner(uint8_t owner_class) {
    switch (owner_class) {
    case FC_CLASS_CARRIER: return FC_ACTOR_CARRIER;
    case FC_CLASS_SQUAD: return FC_ACTOR_SQUAD;
    default: return FC_ACTOR_NONE;
    }
}

FcPlayerPacket fc_pilot_damage_packet(int32_t result) {
    if (result<=0) return (FcPlayerPacket){0,0};
    return (FcPlayerPacket){(uint32_t)result,FC_ACTOR_HIT};
}

uint16_t fc_pilot_undo_common_damage(uint16_t current,FcPlayerPacket packet) {
    return (uint16_t)(current+packet.amount);
}
