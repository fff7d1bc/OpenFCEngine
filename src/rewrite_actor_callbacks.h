#ifndef FC_REWRITE_ACTOR_CALLBACKS_H
#define FC_REWRITE_ACTOR_CALLBACKS_H
#include "native_routersvc.h"

/* Templates and factory requests store 32-bit callback identities. */
static inline uint32_t pc_actor_callback(enum FcActorHandler handler) {
    switch (handler) {
    case FC_ACTOR_NONE: return 0;
    case FC_ACTOR_PLAYER: return 0x446800;
    case FC_ACTOR_ANIMATED: return 0x424e60;
    case FC_ACTOR_AIMING: return 0x41bc60;
    case FC_ACTOR_FLIGHT: return 0x420240;
    case FC_ACTOR_MOVING_SUPPORT: return 0x4301e0;
    case FC_ACTOR_LINKED_MODEL: return 0x41ce30;
    case FC_ACTOR_FIXED_SUPPORT: return 0x430810;
    case FC_ACTOR_CLASS_13: return 0x41cc90;
    case FC_ACTOR_TRIGGER: return 0x41f4c0;
    case FC_ACTOR_PICKUP: return 0x41e470;
    case FC_ACTOR_CARRIER: return 0x425710;
    case FC_ACTOR_PLATFORM: return 0x41dd00;
    case FC_ACTOR_RIG: return 0x41aac0;
    case FC_ACTOR_FIELD: return 0x41d130;
    case FC_ACTOR_SQUAD: return 0x426080;
    case FC_ACTOR_TELEPORT: return 0x41f230;
    case FC_ACTOR_FORCE: return 0x4265c0;
    case FC_ACTOR_SUPPLY_PAD: return 0x41ebb0;
    case FC_ACTOR_VIDEO: return 0x430990;
    case FC_ACTOR_MARKER: return 0x430e70;
    case FC_ACTOR_STRATEGIST: return 0x421090;
    case FC_ACTOR_ACTIVATION_CENTER: return 0x426380;
    case FC_ACTOR_PLAYER_PROXY: return 0x4479f0;
    case FC_ACTOR_COMPOUND_PART: return 0x4253c0;
    }
    return 0;
}

/* These factories supply a callback directly. None of these classes
   occupies a catalog slot. A linked model is a separate case, see
   component_links, where the parent supplies the descriptor. */
static inline uint32_t pc_constructed_callback(unsigned actor_class) {
    switch (actor_class) {
    case FC_CLASS_SHOT: return 0x422ce0;
    case FC_CLASS_BREAKUP: return 0x429910;
    case FC_CLASS_SPLIT: return 0x423a90;
    case FC_CLASS_MINE: return 0x424080;
    case FC_CLASS_PLAYER_PROXY: return pc_actor_callback(FC_ACTOR_PLAYER_PROXY);
    case FC_CLASS_COMPOUND_PART: return pc_actor_callback(FC_ACTOR_COMPOUND_PART);
    case FC_CLASS_REMAINS: return 0x41fc20;
    default: return 0;
    }
}
#endif
