/* Class 31 force fields move on routes independently of their on/off
   cycle. An enabled field adds a smoothed displacement to each pilot. */
#include "actor_callbacks.h"
#include "force_release.h"
#include "native_actorsvc.h"
#include "audio/game_audio.h"
#include "gameplay/ai/rewrite_navigation.h"
#include "gameplay/ai/rewrite_travel.h"
#include "gameplay/combat/native_combat.h"
#include "gameplay/combat/rewrite_force_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/native_form.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/scripts/native_commands.h"
#include "math/native_bank.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "rendering/models/native_packed.h"

static int16_t signed_half(uint32_t key) {
    return (int16_t)fc_get_u16(key);
}

static void clear_history(uint32_t field,int include_z) {
    for (unsigned i=0;i<PC_FORCE_VECTORS;i++) {
        uint32_t history=pc_force_history(field,i);
        fc_set_u32(history,0);
        fc_set_u32(history+4,0);
        if (include_z) fc_set_u32(history+8,0);
    }
}

static void initialize(FcActorMessage message) {
    uint32_t actor=message.actor;
    fc_common_actor_method(message);
    uint32_t source=fc_actor_definition(message);
    uint32_t y=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),-1);
    fc_set_u32(actor+PC_ACTOR_CENTER_Y,y);
    fc_set_u32(actor+PC_ACTOR_Y,y);
    uint32_t graph=fc_get_u32(fc_actor_references(message)+PC_FORCE_BUNDLE_GRAPH);
    fc_start_route(source+PC_FORCE_DEF_ROUTE,actor+PC_FORCE_ROUTE,graph,actor);
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)&0x7fffffffu);
    if (!fc_get_u32(fc_actor_references(message)+PC_FORCE_BUNDLE_GRAPH)) {
        y=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),-1);
        fc_set_u32(actor+PC_ACTOR_Y,y+((uint32_t)signed_half(source+PC_FORCE_DEF_HEIGHT)<<4));
    }
    fc_set_u16(actor+PC_FORCE_RADIUS,fc_get_u16(source+PC_FORCE_DEF_RADIUS));
    fc_set_u16(actor+PC_FORCE_GAIN,fc_force_gain(signed_half(source+PC_FORCE_DEF_GAIN)));
    for (unsigned i=0;i<2;i++)
        fc_set_u16(actor+PC_FORCE_ON_TIME+2*i,fc_force_period(signed_half(source+PC_FORCE_DEF_PERIODS+2*i)));
    fc_set_u8(actor+PC_FORCE_CURVE,fc_get_u8(source+PC_FORCE_DEF_CURVE));
    fc_set_u8(actor+PC_FORCE_SHAPE,fc_get_u8(source+PC_FORCE_DEF_SHAPE));
    uint16_t on=fc_get_u16(actor+PC_FORCE_ON_TIME);
    fc_set_u16(actor+PC_FORCE_TIMER,on);
    uint8_t flags=fc_get_u8(source+PC_FORCE_DEF_FLAGS)|PC_FORCE_ON;
    if (on && fc_get_u16(actor+PC_FORCE_OFF_TIME)) flags|=PC_FORCE_ALTERNATE;
    fc_set_u8(actor+PC_FORCE_FLAGS,flags);
    clear_history(actor,1);
    int32_t radius=signed_half(actor+PC_FORCE_RADIUS);
    fc_set_u8(actor+PC_FORCE_CHANNEL,fc_get_u8(actor+PC_ACTOR_CHANNEL));
    fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
    fc_set_u32(actor+PC_FORCE_SCALE,radius?0x10000000/radius:0);
}

/* Enabling or disabling clears X and Y, even on a repeated command.
   Z survives until a new interval. The last command in this tick wins. */
static void read_commands(uint32_t field) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(field,i);
        uint8_t code=fc_get_u8(slot);
        if (!code) break;
        if (code!=PC_FORCE_ENABLE_COMMAND) { ++i; continue; }
        uint8_t flags=fc_get_u8(field+PC_FORCE_FLAGS)&~PC_FORCE_ENABLED;
        if (fc_get_u8(slot+PC_MESSAGE_ARGUMENT)) flags|=PC_FORCE_ENABLED;
        fc_set_u8(field+PC_FORCE_FLAGS,flags);
        clear_history(field,0);
        fc_remove_message(field,i);
    }
}

static uint8_t advance_clock(uint32_t field,uint32_t elapsed) {
    uint8_t flags=fc_get_u8(field+PC_FORCE_FLAGS);
    if (flags&PC_FORCE_ALTERNATE) {
        /* Zero still belongs to the old interval. On expiry begin a
           complete interval, even if a large step crossed both. */
        uint16_t remaining=fc_get_u16(field+PC_FORCE_TIMER)-elapsed;
        if ((int16_t)remaining<0) {
            flags^=PC_FORCE_ON;
            fc_set_u8(field+PC_FORCE_FLAGS,flags);
            remaining=fc_get_u16(field+((flags&PC_FORCE_ON)?PC_FORCE_ON_TIME:PC_FORCE_OFF_TIME));
            if (flags&PC_FORCE_ON) clear_history(field,1);
        }
        fc_set_u16(field+PC_FORCE_TIMER,remaining);
    }
    return flags;
}

static uint32_t radial(const uint32_t offset[3],uint32_t direction[3],int16_t gain) {
    uint32_t length=fc_vector_length(offset);
    if ((int32_t)length<=3) {
        /* At the origin a repelling field pushes along an X/Y diagonal. */
        if (gain<=0) direction[0]=direction[1]=65536;
    } else {
        uint32_t scale=0x80000000u/(length>>1);
        for (unsigned i=0;i<3;i++) direction[i]=fc_fixed16(scale,offset[i]);
    }
    return length;
}

static void impulse(uint32_t field,uint32_t elapsed,const uint32_t offset[3],uint32_t out[3]) {
    uint8_t shape=fc_get_u8(field+PC_FORCE_SHAPE);
    uint8_t curve=fc_get_u8(field+PC_FORCE_CURVE);
    if (curve>FC_FORCE_RISE_SQUARED) return;
    int16_t radius=signed_half(field+PC_FORCE_RADIUS),gain=signed_half(field+PC_FORCE_GAIN);
    uint32_t distance,dir[3]={0};
    if (shape==PC_FORCE_RADIAL) distance=radial(offset,dir,gain);
    else if (shape==PC_FORCE_ALONG_X || shape==PC_FORCE_ALONG_Z) {
        unsigned axis=shape==PC_FORCE_ALONG_X?0:2;
        uint32_t transverse=fc_magnitude32(offset[2-axis]);
        if ((int32_t)fc_asr32(transverse,4)>radius) return;
        distance=fc_magnitude32(offset[axis]);
        dir[axis]=(int32_t)offset[axis]>0?65536:0xffff0000u;
    } else return;
    if ((int32_t)fc_asr32(distance,4)>radius) return;
    uint32_t weight=fc_force_curve((enum FcForceCurve)curve,fc_get_u32(field+PC_FORCE_SCALE),distance);
    uint32_t strength=fc_fixed16((uint32_t)gain,weight);
    fc_scale_point(dir,fc_asr32(strength*elapsed,4),FC_SCALE_XYZ);
    memcpy(out,dir,sizeof dir);
}

static uint32_t release_axis(uint32_t speed,enum FcReleaseLimit limit,
                             uint32_t elapsed) {
    if (limit==FC_RELEASE_FREE) return speed;
    /* A limit replaces a larger negative impulse with a positive value. */
    uint32_t bound=limit==FC_RELEASE_STEP?elapsed:limit==FC_RELEASE_ONE?1:0;
    return fc_force_overshoot(speed,bound)?bound:speed;
}

static void apply_to_players(uint32_t field,uint32_t elapsed,uint8_t flags,
                             const FcFieldRelease *release) {
    /* The two clamps share the most recent separation, even when the
       second pilot fails the hover check. Before either qualifies, a
       zero request damps the last impulse and the earlier actors in
       this pass can still limit its horizontal components. */
    uint32_t offset[3]={0};
    int has_offset=0;
    uint32_t count=fc_get_u32(PC_PLAYER_COUNT);
    if (count>PC_FORCE_VECTORS) return;
    while (count) {
        uint32_t slot=--count;
        uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*slot);
        if (!actor) continue;
        uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
        uint32_t request[3]={0};
        if (!(flags&PC_FORCE_REQUIRE_HOVER_BLEND) || fc_get_u32(player+PC_PLAYER_FORM_BLEND)==FC_FORM_UNIT) {
            for (unsigned i=0;i<3;i++)
                offset[i]=fc_get_u32(field+PC_ACTOR_X+4*i)-fc_get_u32(actor+PC_ACTOR_X+4*i);
            if (!(flags&PC_FORCE_INCLUDE_Y)) offset[1]=0;
            has_offset=1;
            impulse(field,elapsed,offset,request);
        }
        uint32_t *history=fc_game_pointer(pc_force_history(field,slot));
        fc_smooth_vector_history(request,history);
        if (signed_half(field+PC_FORCE_GAIN)>0) {
            if (has_offset) {
                for (unsigned i=0;i<3;i++)
                    if (fc_force_overshoot(history[i],offset[i])) history[i]=offset[i];
            } else if (release) {
                history[0]=release_axis(history[0],release->x,elapsed);
                history[2]=release_axis(history[2],release->z,elapsed);
            }
        }
        for (unsigned i=0;i<3;i++) {
            if (i==1 && !(flags&PC_FORCE_INCLUDE_Y)) continue;
            uint32_t pending=player+PC_PLAYER_DISPLACEMENT_X+4*i;
            fc_set_u32(pending,fc_get_u32(pending)+history[i]);
        }
    }
}

static void move_field(uint32_t actor,uint32_t elapsed) {
    uint32_t route=actor+PC_FORCE_ROUTE;
    if (!fc_get_u32(route+PC_ROUTE_GRAPH) || !fc_update_route(route,elapsed,actor)) return;
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t center=actor+PC_ACTOR_BOUND_CENTER;
    if (model) {
        uint32_t frame=(uint32_t)signed_half(actor+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
        uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
        fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),fc_game_pointer(pc_contact_boxes(boxes,frame)),
                       fc_game_pointer(center));
    } else {
        for (unsigned i=0;i<12;i+=4) fc_set_u32(center+i,fc_get_u32(actor+PC_ACTOR_X+i));
    }
}

static void update(uint32_t actor,uint32_t elapsed,const FcFieldRelease *release) {
    read_commands(actor);
    uint8_t flags=advance_clock(actor,elapsed);
    uint8_t channel=fc_get_u8(actor+PC_FORCE_CHANNEL);
    if ((flags&PC_FORCE_ACTIVE_MASK)==PC_FORCE_ACTIVE_MASK) {
        fc_set_u8(actor+PC_ACTOR_CHANNEL,channel);
        apply_to_players(actor,elapsed,flags,release);
    } else if (channel && (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_CHANNEL_ACTIVE)) {
        fc_stop_actor_sound((int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE));
        fc_set_u8(actor+PC_ACTOR_CHANNEL,0);
        fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)&~FC_ACTOR_CHANNEL_ACTIVE);
    }
    move_field(actor,elapsed);
}

uint32_t fc_force_field_method(FcActorMessage message) {
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_FORCE_BYTES;
    case FC_ACTOR_INIT_METHOD: initialize(message); return 0;
    case FC_ACTOR_TICK_METHOD: update(message.actor,message.argument,message.field_release); return 0;
    default: return fc_common_actor_method(message);
    }
}
