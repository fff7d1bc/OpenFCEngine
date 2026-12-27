/* A capture point or turret owns an aiming component. Some definitions
   give it a linked base and a second gun. The two guns share a descriptor
   during creation but have independent aiming and firing clocks. */
#include "aiming.h"
#include "actor_callbacks.h"
#include "actor_dispatch_rules.h"
#include "actor_factory.h"
#include "actor_lifecycle.h"
#include "actor_class.h"
#include "rewrite_component_layout.h"
#include "native_compound.h"
#include "platforms.h"
#include "gameplay/ai/rewrite_capture_layout.h"
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/combat/cadence.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_euler.h"
#include "math/rewrite_angles.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include "platform/records.h"

enum {
    MOUNT_FIRST=32, MOUNT_SECOND=33, SECOND_GUN_YAW=66,
    CAPTURE_SLOTS=72, CAPTURE_CONDITION=78,
    TWO_GUN_CLASS=33, GUN_CLASS=6, HIDE_BASE=64, HIDE_GUN=128
};

static void add_flags(uint32_t actor,uint32_t flags) {
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|flags);
}

/* Retarget the shared request for the second gun. Its class prevents
   recursive construction of another base. Restore the definition but
   leave the resource selections in the request for the caller. */
static void second_gun(FcActorMessage message,uint32_t definition) {
    uint32_t actor=message.actor;
    uint16_t yaw=fc_get_u16(definition+PC_COMPONENT_DEF_YAW);
    fc_set_u16(definition+PC_COMPONENT_DEF_YAW,fc_get_u16(definition+SECOND_GUN_YAW));
    uint32_t refs=fc_actor_references(message);
    for (unsigned i=0;i<16;i+=4) fc_set_u32(refs+4+i,fc_get_u32(refs+36+i));
    fc_set_u8(definition+PC_COMPONENT_DEF_CLASS,GUN_CLASS);
    uint32_t extra=message.setup?fc_create_setup_actor(message.setup):fc_create_actor(message.argument);
    fc_set_u32(actor+PC_COMPONENT_EXTRA,extra);
    fc_set_u16(definition+PC_COMPONENT_DEF_YAW,yaw);
    fc_set_u8(definition+PC_COMPONENT_DEF_CLASS,TWO_GUN_CLASS);
    if (!extra) return;
    uint32_t base=fc_get_u32(actor+PC_COMPONENT_LINK);
    fc_set_u32(extra+PC_COMPONENT_EXTRA,actor);
    fc_set_u32(extra+PC_COMPONENT_LINK,base);
    add_flags(extra,0x800000);
    fc_model_socket(base+PC_ACTOR_MODEL,1,fc_game_pointer(extra+PC_ACTOR_X));
    fc_place_aiming_center(extra);
}

static void build_base(FcActorMessage message,uint32_t definition,uint8_t first) {
    uint32_t actor=message.actor;
    uint32_t refs=fc_actor_references(message);
    uint8_t second=fc_get_u8(definition+MOUNT_SECOND);
    uint8_t flags=fc_get_u8(definition+PC_COMPONENT_DEF_FLAGS);
    fc_set_u8(definition+MOUNT_FIRST,flags&HIDE_BASE?0:first);
    fc_set_u8(definition+MOUNT_SECOND,0);
    FcActorRequest child={
        .target=FC_ACTOR_LINKED_MODEL,
        .link={definition,fc_get_u32(refs+24),fc_get_u32(refs+32)}
    };
    uint32_t base=fc_create_local_actor(&child);
    fc_set_u32(actor+PC_COMPONENT_LINK,base);
    if (base) {
        fc_set_u32(base+PC_LINKED_PARENT,actor);
        add_flags(base,0xa00000);
        add_flags(actor,0x800000);
    }
    if (base && fc_get_u8(definition+PC_COMPONENT_DEF_CLASS)==TWO_GUN_CLASS)
        second_gun(message,definition);
    else fc_set_u32(actor+PC_COMPONENT_EXTRA,0);
    fc_set_u8(definition+MOUNT_SECOND,second);
    if (fc_get_u8(definition+PC_COMPONENT_DEF_CLASS)==FC_CLASS_CAPTURE) {
        /* Team, actor and route step for each side. */
        for (unsigned i=0;i<6;i++) fc_set_u8(actor+PC_CAPTURE_TEAMS+i,fc_get_u8(definition+CAPTURE_SLOTS+i));
        fc_set_u16(actor+PC_CAPTURE_TRIGGER,fc_get_u16(definition+CAPTURE_CONDITION));
        fc_set_u8(actor+PC_CAPTURE_SIDE,0);
        add_flags(actor,1);
    }
}

static void model_slots(FcActorMessage message,uint32_t definition) {
    uint32_t actor=message.actor;
    fc_set_u32(actor+PC_COMPONENT_LINK,0);
    fc_set_u32(actor+PC_COMPONENT_EXTRA,0);
    if (fc_get_u8(definition+PC_COMPONENT_DEF_CLASS)!=FC_COMPONENT_MODEL_CLASS) return;
    uint32_t refs=fc_actor_references(message);
    for (unsigned i=0;i<FC_COMPONENT_MODEL_COUNT;i++) {
        uint32_t object=fc_get_u32(refs+(i?16+8*i:8));
        fc_set_u32(pc_component_model(actor,i),object?fc_get_u32(object):0);
    }
}

static void configure_pose(uint32_t actor,uint32_t definition) {
    uint8_t options=fc_get_u8(definition+PC_COMPONENT_DEF_FLAGS);
    uint8_t mode=0;
    if (options&FC_COMPONENT_AIM_CADENCE) mode|=FC_POSE_USE_CADENCE;
    if (options&FC_COMPONENT_AIM_PITCH) mode|=FC_POSE_AIM_PITCH;
    fc_set_u8(actor+PC_COMPONENT_FLAGS,mode);
    int16_t yaw=(int16_t)fc_get_u16(definition+PC_COMPONENT_DEF_YAW);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,(uint32_t)yaw,0,0,pc_quarter_wave());
    fc_set_u16(actor+PC_COMPONENT_PITCH,0);
    fc_set_u16(actor+PC_COMPONENT_HOME,yaw);
    fc_set_u16(actor+PC_COMPONENT_YAW,yaw);
    int16_t rate=(int16_t)fc_get_u16(definition+PC_COMPONENT_DEF_RATE);
    if (fc_component_tracks(options)) {
        fc_set_u16(actor+PC_COMPONENT_RATE,fc_component_rate(rate,FC_COMPONENT_TRACK_DIVISOR));
        fc_set_u16(actor+PC_COMPONENT_RANGE,fc_get_u16(definition+PC_COMPONENT_DEF_RANGE));
        fc_set_u8(actor+PC_COMPONENT_FLAGS,mode|FC_POSE_TRACKING);
        fc_set_u16(actor+PC_COMPONENT_COUNTDOWN,0);
        fc_set_u32(actor+PC_COMPONENT_SCAN_TARGET,0);
        fc_set_u8(actor+PC_COMPONENT_FIELD,fc_get_u8(definition+PC_COMPONENT_DEF_FIELD));
        fc_set_u16(actor+PC_COMPONENT_VALUE,fc_get_u16(definition+PC_COMPONENT_DEF_VALUE));
        /* Tracking wins. The shared definition also loses its spin bit. */
        if (options&FC_COMPONENT_SPIN)
            fc_set_u8(definition+PC_COMPONENT_DEF_FLAGS,options&~FC_COMPONENT_SPIN);
    } else if (options&FC_COMPONENT_SPIN) {
        fc_set_u16(actor+PC_COMPONENT_RATE,fc_component_rate(rate,FC_COMPONENT_SPIN_DIVISOR));
        fc_set_u16(actor+PC_COMPONENT_SPIN_ANGLE,yaw);
        fc_set_u8(actor+PC_COMPONENT_FLAGS,mode|FC_POSE_SPINNING);
    }
}

static void anchor(uint32_t actor,uint32_t definition) {
    uint32_t base=fc_get_u32(actor+PC_COMPONENT_LINK);
    if (base) fc_model_socket(base+PC_ACTOR_MODEL,0,fc_game_pointer(actor+PC_ACTOR_X));
    else {
        int32_t layer=(int8_t)fc_get_u8(definition+PC_COMPONENT_DEF_LAYER);
        int32_t rank=layer==0?-1:layer==1?-2:layer-2;
        uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
        uint32_t offset=(uint32_t)(int16_t)fc_get_u16(definition+PC_COMPONENT_DEF_HEIGHT)<<4;
        fc_set_u32(actor+PC_ACTOR_Y,floor+offset);
    }
    fc_init_cadence(definition+PC_COMPONENT_DEF_CADENCE,actor+PC_COMPONENT_CADENCE);
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    if (model) {
        uint32_t clip=fc_get_u32(model+PC_COMPONENT_MODEL_ANIM);
        if (clip) fc_clip_initialize(clip,actor+PC_COMPONENT_ANIMATION,1,0);
        fc_place_aiming_center(actor);
    }
    if (fc_get_u8(definition+PC_COMPONENT_DEF_FLAGS)&FC_COMPONENT_SUPPORT) {
        fc_register_support(actor,0);
        fc_set_u8(actor+PC_COMPONENT_FLAGS,fc_get_u8(actor+PC_COMPONENT_FLAGS)|FC_POSE_SUPPORT);
    }
    if (fc_get_u8(definition+PC_COMPONENT_DEF_FLAGS)&FC_COMPONENT_LIMIT_YAW)
        fc_set_u8(actor+PC_COMPONENT_FLAGS,fc_get_u8(actor+PC_COMPONENT_FLAGS)|FC_POSE_LIMIT_YAW);
}

static void assemble(FcActorMessage message) {
    uint32_t actor=message.actor;
    uint32_t definition=fc_actor_definition(message);
    uint8_t first=fc_get_u8(definition+MOUNT_FIRST);
    if (fc_get_u8(definition+PC_COMPONENT_DEF_FLAGS)&HIDE_GUN) fc_set_u8(definition+MOUNT_FIRST,0);
    fc_common_actor_method(message);
    if (fc_component_builds_link(fc_get_u8(definition+PC_COMPONENT_DEF_CLASS)))
        build_base(message,definition,first);
    else model_slots(message,definition);
    fc_set_u8(definition+MOUNT_FIRST,first);
    configure_pose(actor,definition);
    anchor(actor,definition);
}

static void component_capture_players(uint32_t team) {
    for (unsigned index=0;index<2;index++) {
        uint32_t slot=PC_PLAYER_ACTORS+4*index;
        uint32_t player=fc_get_u32(slot);
        if (!player) continue;
        uint32_t control=fc_get_u32(player+PC_ACTOR_PLAYER);
        if (!control || fc_get_u8(player+PC_ACTOR_TEAM)!=team) continue;
        int8_t id=(int8_t)fc_get_u8(control+PC_PLAYER_INDEX);
        uint32_t scores=fc_get_u32(PC_SESSION);
        uint32_t stat=pc_capture_counter(scores,PC_SESSION_POINTS,id);
        fc_set_u32(stat,fc_get_u32(stat)+1);
        player=fc_get_u32(slot);
        scores=fc_get_u32(PC_SESSION);
        control=fc_get_u32(player+PC_ACTOR_PLAYER);
        id=(int8_t)fc_get_u8(control+PC_PLAYER_INDEX);
        stat=pc_capture_counter(scores,PC_CAPTURE_TOTALS,id);
        fc_set_u32(stat,fc_get_u32(stat)+1);
        uint32_t rival=fc_get_u32(PC_CAPTAIN_ACTOR);
        if (rival) {
            uint32_t ai=fc_get_u32(rival+PC_ACTOR_CAPTAIN_STATE);
            fc_set_u16(ai+56,fc_get_u16(ai+56)+1);
            fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_EVENT,8);
        } else {
            rival=fc_get_u32(PC_PLAYER_ACTORS+4*(index^1));
            control=fc_get_u32(rival+PC_ACTOR_PLAYER);
            fc_set_u16(control+16,fc_get_u16(control+16)+1);
        }
    }
}

/* Releasing a captured point credits the opposing team. This is separate
   from the original capture. The opponent counters immediately precede
   the capture counters on both player and captain records. */
static void component_capture_score(uint32_t actor,uint32_t team) {
    uint32_t captain=fc_get_u32(PC_PLAYER_COUNT)==1?fc_get_u32(PC_CAPTAIN_ACTOR):0;
    if (!captain || fc_get_u8(captain+PC_ACTOR_TEAM)!=team) {
        component_capture_players(team);
        return;
    }
    uint32_t totals=fc_get_u32(PC_SESSION);
    fc_set_u32(totals+PC_SESSION_CPU_POINTS,fc_get_u32(totals+PC_SESSION_CPU_POINTS)+1);
    totals=fc_get_u32(PC_SESSION);
    uint32_t count=pc_capture_counter(totals,PC_CAPTURE_TOTALS,1);
    fc_set_u32(count,fc_get_u32(count)+1);
    uint32_t player=fc_get_u32(PC_PLAYER_ACTORS);
    uint32_t control=fc_get_u32(player+PC_ACTOR_PLAYER);
    fc_set_u16(control+16,fc_get_u16(control+16)+1);
    captain=fc_get_u32(PC_CAPTAIN_ACTOR);
    uint32_t ai=fc_get_u32(captain+PC_ACTOR_CAPTAIN_STATE);
    fc_set_u16(ai+24,0);
    uint32_t saved=fc_get_u32(actor+PC_ACTOR_KILLER);
    uint32_t killer=fc_find_actor_by_id(saved&FC_SOURCE_MASK);
    if (killer) {
        uint32_t source=fc_get_u16(killer+PC_ACTOR_NUMBER)&0x3fff;
        captain=fc_get_u32(PC_CAPTAIN_ACTOR);
        if (source==fc_get_u16(captain+PC_ACTOR_NUMBER))
            fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_EVENT,7);
    }
}

static void component_detach(uint32_t actor) {
    if (fc_get_u8(actor+PC_COMPONENT_FLAGS)&FC_POSE_SUPPORT)
        fc_unregister_support(actor);
    if (fc_get_u8(actor+PC_ACTOR_CLASS)!=FC_CLASS_CAPTURE) return;
    unsigned side=fc_get_u8(actor+PC_CAPTURE_SIDE);
    if (side && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&0x4000000)) {
        uint32_t team=fc_get_u8(actor+PC_CAPTURE_TEAMS+(side==1));
        component_capture_score(actor,team);
    }
}

static void component_mirror(uint32_t actor,uint32_t slot) {
    uint32_t part=fc_get_u32(slot);
    if (!part) return;
    uint32_t parent=fc_get_u32(actor+PC_ACTOR_FLAGS);
    uint32_t child=fc_get_u32(part+PC_ACTOR_FLAGS);
    fc_set_u32(part+PC_ACTOR_FLAGS,fc_component_tint(parent,child));
    part=fc_get_u32(slot);
    fc_set_u16(part+PC_ACTOR_HEALTH,fc_get_u16(actor+PC_ACTOR_HEALTH));
}

static void component_mark(uint32_t part) {
    if (part) fc_set_u32(part+PC_ACTOR_FLAGS,fc_get_u32(part+PC_ACTOR_FLAGS)|8);
}

uint32_t fc_aiming_component_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_COMPONENT_BYTES;
    case FC_ACTOR_INIT_METHOD:
        assemble(message);
        return 0;
    case FC_ACTOR_DEATH_METHOD:
        component_mark(fc_get_u32(actor+PC_COMPONENT_LINK));
        component_mark(fc_get_u32(actor+PC_COMPONENT_EXTRA));
        break;
    case FC_ACTOR_RELEASE_METHOD:
        component_detach(actor);
        break;
    case FC_ACTOR_TICK_METHOD:
        fc_advance_aiming_component(actor,message.argument);
        return 0;
    case FC_HIT_PACKET: case FC_HIT_CONTACT: case FC_HIT_IMPACT:
        fc_common_actor_method(message);
        component_mirror(actor,actor+PC_COMPONENT_LINK);
        component_mirror(actor,actor+PC_COMPONENT_EXTRA);
        return 0;
    case FC_ACTOR_QUERY_METHOD:
        /* Capture can change both links before checking contact. */
        if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_CLASS_CAPTURE)
            fc_touch_capture_point(actor,message.argument);
        return fc_get_u32(actor+PC_COMPONENT_LINK)!=message.argument &&
               fc_get_u32(actor+PC_COMPONENT_EXTRA)!=message.argument;
    }
    return fc_common_actor_method(message);
}
