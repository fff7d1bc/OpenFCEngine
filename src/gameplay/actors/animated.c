/* Animated vehicles share their motion and firing controller with
   carriers and squads. Only class 5 stores terminal animation state. */
#include "actor_callbacks.h"
#include "force_release.h"
#include "actor_dispatch_rules.h"
#include "native_actorsvc.h"
#include "platforms.h"
#include "rewrite_animated_layout.h"
#include "gameplay/combat/cadence.h"
#include "core/play_session.h"
#include "gameplay/ai/native_route_policy.h"
#include "gameplay/ai/rewrite_navigation.h"
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/combat/native_cadence.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/physics/vehicle_pose.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/weapons/impact.h"
#include "math/native_rng.h"
#include "platform/records.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"

static void initialize_vehicle(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t def=fc_actor_definition(message);
    fc_init_cadence(def+PC_ANIMATED_DEF_CADENCE,actor+PC_ANIMATED_CADENCE);
    uint32_t bundle=fc_actor_references(message);
    uint32_t graph=fc_get_u32(bundle+PC_ANIMATED_BUNDLE_GRAPH);
    fc_start_route(def+PC_ANIMATED_DEF_ROUTE,actor+PC_ANIMATED_ROUTE,graph,actor);
    fc_vehicle_pose(actor);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    /* This reset also precedes installation of a derived class's first
       attachment, which shares storage with the terminal animation. */
    fc_set_u8(actor+PC_TERMINAL_STATE,FC_TERMINAL_READY);
    if (fc_get_u32(model+PC_ANIMATED_MODEL_CLIPS)) {
        uint32_t clip=0;
        if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_ANIMATED) {
            fc_set_u8(actor+PC_TERMINAL_CLIP,fc_get_u8(def+PC_ANIMATED_DEF_TERMINAL));
            fc_set_u8(actor+PC_ANIMATED_COLOR,fc_get_u8(def+PC_ANIMATED_DEF_COLOR)|1);
            clip=fc_get_u8(def+PC_ANIMATED_DEF_CLIP);
        }
        fc_clip_initialize(fc_get_u32(model+PC_ANIMATED_MODEL_CLIPS),actor+PC_ANIMATED_CLOCK,1,clip);
    }
    int16_t frame=fc_get_u16(actor+PC_ANIMATED_MODEL_FRAME);
    model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
    if (fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS)&FC_ROUTE_PLATFORM) fc_register_support(actor,0);
}

static void try_fall(uint32_t actor) {
    uint32_t phase=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS)>>30;
    enum FcFallAdmission action=fc_fall_admission(phase);
    if (action==FC_FALL_HOLD_ZERO) fc_set_u16(actor+PC_ACTOR_HEALTH,0);
    if (action!=FC_FALL_DRAW || !fc_fall_accepted(fc_random_primary())) return;

    uint32_t flags=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS);
    uint32_t high=actor+PC_ANIMATED_CADENCE+PC_CADENCE_FLAGS_HIGH;
    fc_set_u8(high,fc_get_u8(high)|(FC_CADENCE_DISABLED>>8));
    uint32_t route=actor+PC_ANIMATED_ROUTE;
    int16_t pitch=fc_get_u16(route+PC_ROUTE_PITCH);
    fc_set_u32(actor+PC_FALL_SPEED,0);
    fc_set_u32(actor+PC_ANIMATED_ROUTE_FLAGS,flags|FC_ROUTE_FALLING);
    uint16_t bank=fc_get_u16(route+PC_ROUTE_BANK_AMOUNT);
    fc_set_u32(actor+PC_FALL_PITCH,pitch);
    fc_set_u16(actor+PC_FALL_ROLL,bank);
    /* The initial roll is already visible before the second draw. */
    uint32_t draw=fc_random_primary();
    FcFallStep step=fc_fall_step((int16_t)fc_get_u16(route+PC_ROUTE_BANK_AMOUNT),draw);
    fc_set_u16(actor+PC_FALL_RATE,step.rate);
    flags=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS);
    fc_set_u32(actor+PC_ANIMATED_ROUTE_FLAGS,flags&~(uint32_t)FC_FALL_CLEAR_FLAGS);
    fc_set_u16(actor+PC_ACTOR_HEALTH,0);
}

static int terminal_active(uint32_t actor) {
    return fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_ANIMATED &&
           fc_get_u8(actor+PC_TERMINAL_STATE)==FC_TERMINAL_PLAYING;
}

static int vehicle_model(uint32_t actor) {
    if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_ANIMATED) return 0;
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    return fc_get_u32(model+PC_ANIMATED_MODEL_CLIPS)!=0;
}

static void vehicle_hit(FcActorMessage message) {
    uint32_t actor=message.actor;
    if (terminal_active(actor)) return;
    if (message.method==FC_HIT_CONTACT) {
        fc_vehicle_encounter(message);
    } else {
        fc_common_actor_method(message);
    }
    /* The hit can change the route and health before this test. */
    if (!(fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS)&FC_ROUTE_CAN_FALL) ||
        !fc_actor_dying(fc_get_u16(actor+PC_ACTOR_HEALTH))) return;
    int16_t height=(int16_t)fc_get_u16(actor+PC_ANIMATED_ROUTE+PC_ROUTE_HEIGHT);
    if (height>0) try_fall(actor);
}

/* A missing terminal clip delegates without reading the state byte. */
static int vehicle_terminal(uint32_t actor) {
    if (!vehicle_model(actor)) return 0;
    uint32_t clip=fc_get_u8(actor+PC_TERMINAL_CLIP);
    if (clip==FC_TERMINAL_NO_CLIP) return 0;
    enum FcTerminalAction action=fc_terminal_death(fc_get_u8(actor+PC_TERMINAL_STATE));
    if (action==FC_TERMINAL_DELEGATE) return 0;
    if (action!=FC_TERMINAL_START) {
        fc_set_u16(actor+PC_ACTOR_HEALTH,FC_TERMINAL_HEALTH);
        return 1;
    }
    uint32_t route=fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS)|FC_ROUTE_STOP;
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)|FC_TERMINAL_ACTOR_FLAG;
    fc_set_u16(actor+PC_ACTOR_HEALTH,FC_TERMINAL_HEALTH);
    fc_set_u8(actor+PC_TERMINAL_STATE,FC_TERMINAL_PLAYING);
    fc_set_u32(actor+PC_ANIMATED_ROUTE_FLAGS,route);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
    fc_clip_select(actor+PC_ANIMATED_CLOCK,clip,1,FC_FRAME_INITIAL);
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND);
    uint8_t selector=fc_get_u8(actor+PC_IMPACT_SELECTOR);
    fc_emit_impact(selector,actor,NULL,fc_impact_damage_mask(kind),0);
    return 1;
}

static void vehicle_commands(uint32_t actor) {
    if (!terminal_active(actor)) return;
    unsigned index=0;
    while (index<FC_INBOX_SIZE) {
        uint32_t code=fc_get_u8(pc_inbox_slot(actor,index));
        if (!code) break;
        if (fc_frame_command(code)!=FC_PASS) {
            /* Compact in place, then inspect the same slot again. */
            fc_remove_message(actor,index);
        } else {
            ++index;
        }
    }
}

static int vehicle_frame(uint32_t actor,uint32_t elapsed) {
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    if (!fc_get_u32(model+PC_ANIMATED_MODEL_CLIPS)) return 0;
    uint32_t clock=actor+PC_ANIMATED_CLOCK;
    uint32_t clip=fc_get_u32(clock+PC_ANIM_CLIP);
    if (fc_get_u8(clip+PC_CLIP_KIND)!=1) elapsed*=fc_get_u32(actor+PC_VEHICLE_SPEED);
    vehicle_commands(actor);
    uint32_t packet=fc_clip_step(actor,clock,elapsed,0);
    uint32_t frame=(int16_t)fc_get_u16(clock+PC_ANIM_FRAME);
    fc_frame_bounds(actor+PC_ACTOR_MODEL,frame);
    /* Both children precede the class and state recheck. Completion
       restores negative health and skips firing and motion this tick. */
    if (!fc_terminal_event(fc_get_u8(actor+PC_ACTOR_CLASS),packet)) return 0;
    if (fc_get_u8(actor+PC_TERMINAL_STATE)!=FC_TERMINAL_PLAYING) return 0;
    fc_set_u16(actor+PC_ACTOR_HEALTH,UINT16_MAX);
    fc_set_u8(actor+PC_TERMINAL_STATE,FC_TERMINAL_DONE);
    return 1;
}

static void vehicle_tick(uint32_t actor,uint32_t elapsed,FcFieldRelease *release) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_animated_tick(actor);
#endif
    if (vehicle_frame(actor,elapsed)) return;
    uint32_t cadence=actor+PC_ANIMATED_CADENCE;
    if (fc_get_u32(cadence+PC_CADENCE_CONFIG))
        fc_update_cadence(cadence,elapsed,actor,0,1);
    fc_field_after_vehicle(release,fc_move_vehicle(actor,elapsed));
}

static void vehicle_release(uint32_t actor) {
    int16_t index=(int16_t)fc_get_u16(actor+PC_ANIMATED_ROUTE+PC_ROUTE_CURRENT);
    if (index>=0) {
        uint32_t graph=fc_get_u32(actor+PC_ANIMATED_ROUTE+PC_ROUTE_GRAPH);
        if (index<(int16_t)fc_get_u16(graph+PC_ROUTE_COUNT)) {
            uint32_t tail=pc_route_node(graph,index)+PC_NODE_TAIL;
            FcRouteTraffic traffic=fc_route_traffic(fc_get_u8(tail),0);
            if (traffic.write) {
                uint8_t flags=fc_get_u8(tail)&0xf0;
                fc_set_u8(tail,fc_route_update_traffic(flags,traffic));
            }
        }
    }
    if (fc_get_u32(actor+PC_ANIMATED_ROUTE_FLAGS)&FC_ROUTE_PLATFORM)
        fc_unregister_support(actor);
}

/* The class 5 handler also drives a carrier or squad's main body. Only
   class 5 owns terminal animation state at the parts offset. */
uint32_t fc_animated_actor_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_ANIMATED_BYTES;
    case FC_ACTOR_INIT_METHOD:
        initialize_vehicle(message);
        return 0;
    case FC_HIT_PACKET: case FC_HIT_IMPACT: case FC_HIT_CONTACT:
        vehicle_hit(message);
        return 0;
    case FC_ACTOR_DEATH_METHOD:
        if (vehicle_terminal(actor)) return 0;
        break;
    case 13:
        fc_follow_contact(actor);
        return 0;
    case FC_ACTOR_TICK_METHOD:
        vehicle_tick(actor,message.argument,message.field_release);
        return 0;
    case 12:
        if (message.argument==6) return (int16_t)fc_get_u16(actor+PC_ANIMATED_ROUTE+PC_ROUTE_SELECTOR);
        break;
    case FC_ACTOR_DRAW_METHOD:
        if (vehicle_model(actor)) {
            return fc_draw_actor(actor,fc_get_u8(actor+PC_ANIMATED_COLOR));
        }
        break;
    case FC_ACTOR_RELEASE_METHOD:
        vehicle_release(actor);
        break;
    case 15: return (int16_t)fc_get_u16(actor+PC_ANIMATED_ROUTE+PC_ROUTE_YAW);
    case 16: return vehicle_model(actor)?fc_get_u8(actor+PC_ANIMATED_COLOR):1;
    }
    return fc_common_actor_method(message);
}
