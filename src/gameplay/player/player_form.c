/* The action word kept for weapons differs from the one used by the
   movement step. Turning into a hovercraft does not cancel a held shot. */
#include "player_form.h"
#include "player_motion.h"
#include "native_form.h"
#include "rewrite_form_layout.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/active_roster.h"
#include "gameplay/physics/player_contact.h"
#include "rendering/models/animation.h"
#include "audio/game_audio.h"
#include "platform/records.h"

static void consume_displacement(uint32_t actor,uint32_t player) {
    uint32_t offset=player+PC_PLAYER_DISPLACEMENT_X;
    if (!fc_get_u32(offset) && !fc_get_u32(offset+4) && !fc_get_u32(offset+8)) return;
    for (unsigned i=0;i<3;i++) {
        uint32_t point=actor+PC_ACTOR_X+4*i;
        fc_set_u32(point,fc_get_u32(point)+fc_get_u32(offset+4*i));
    }
    fc_set_u32(offset+8,0);
    fc_set_u32(offset+4,0);
    fc_set_u32(offset,0);
}

/* Failure to accept a new request leaves any pending change intact. */
static void request_change(uint32_t actor,uint32_t player) {
    if (fc_get_u8(player+PC_PLAYER_FORM_DIRECTION) || fc_get_u32(PC_SELECTION_FOCUS)
        || fc_get_u8(player+PC_PLAYER_LOSS_MARKER)) return;
    if (fc_get_u8(player+PC_PLAYER_FORM_BLOCKED)) fc_sound_event(42,actor);
    else fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,1u-fc_get_u8(player+PC_PLAYER_FORM));
}

static bool start_change(uint32_t actor,uint32_t player,uint32_t proxy) {
    if (fc_get_u8(player+PC_PLAYER_FORM)==fc_get_u8(player+PC_PLAYER_REQUESTED_FORM))
        return false;
    FcFormAnimation motion=fc_form_start(fc_get_u32(player+PC_PLAYER_FORM_BLEND));
    fc_set_u8(player+PC_PLAYER_FORM_DIRECTION,motion.direction);
    fc_clip_select(proxy+PC_PROXY_ANIMATION,motion.proxy,motion.direction,0);
    fc_clip_select(actor+PC_MOTION_ANIMATION,motion.body,motion.direction,0);
    if (motion.direction==1) {
        fc_set_u8(player+PC_PLAYER_FORM,FC_FORM_HOVER);
        fc_set_u16(player+PC_PLAYER_HOVER_TURN,0);
    }
    fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,fc_get_u8(player+PC_PLAYER_FORM));
    return true;
}

static void finish_change(uint32_t actor,uint32_t player,uint32_t proxy,FcFormStep step) {
    FcFormAnimation motion=fc_form_idle(step.reverse?FC_FORM_WALKER:FC_FORM_HOVER);
    fc_set_u32(player+PC_PLAYER_FORM_BLEND,step.end);
    fc_set_u8(player+PC_PLAYER_FORM_DIRECTION,0);
    fc_clip_select(proxy+PC_PROXY_ANIMATION,motion.proxy,1,0);
    /* Only the hover clip sees the previous idle time and form marker. */
    if (!step.reverse) fc_clip_select(actor+PC_MOTION_ANIMATION,motion.body,1,0);
    fc_set_u16(actor+PC_ACTOR_FORM_MARKER,0);
    fc_set_u16(player+PC_PLAYER_HOVER_IDLE,0);
    if (step.reverse) {
        fc_clip_select(actor+PC_MOTION_ANIMATION,motion.body,1,0);
        fc_set_u8(player+PC_PLAYER_FORM,FC_FORM_WALKER);
        fc_set_u8(player+PC_PLAYER_REQUESTED_FORM,FC_FORM_WALKER);
        fc_follow_sound(255,actor);
    }
}

static void change_shape(uint32_t actor,uint32_t player,uint32_t proxy,FcFormStep step) {
    fc_set_u32(player+PC_PLAYER_FORM_BLEND,step.raw);
    if (step.complete) finish_change(actor,player,proxy,step);
    fc_refresh_player_shape(actor,fc_get_u32(player+PC_PLAYER_FORM_BLEND));

    uint32_t height=fc_form_height(fc_get_u32(player+PC_PLAYER_FORM_BLEND));
    int16_t previous=(int16_t)fc_get_u16(actor+PC_ACTOR_FORM_HEIGHT);
    fc_set_u16(actor+PC_ACTOR_FORM_HEIGHT,height);
    fc_set_u32(actor+PC_ACTOR_Y,fc_get_u32(actor+PC_ACTOR_Y)+height-previous);
    if (fc_get_u8(player+PC_PLAYER_FORM_DIRECTION)) {
        fc_clip_step(actor,proxy+PC_PROXY_ANIMATION,fc_get_u32(player+PC_PLAYER_FORM_BLEND),0);
        fc_clip_step(actor,actor+PC_MOTION_ANIMATION,fc_get_u32(player+PC_PLAYER_FORM_BLEND),0);
    }
    fc_frame_bounds(proxy+PC_ACTOR_MODEL,(uint32_t)(int16_t)fc_get_u16(proxy+PC_PROXY_FRAME));
    fc_frame_bounds(actor+PC_ACTOR_MODEL,(uint32_t)(int16_t)fc_get_u16(actor+PC_MOTION_FRAME));
    fc_set_u32(player+PC_PLAYER_ACTIONS,fc_get_u32(player+PC_PLAYER_ACTIONS)&FC_FORM_RETAIN);
}

static uint32_t restrict_input(uint32_t actor,uint32_t player,uint32_t actions) {
    uint32_t focus=fc_get_u32(PC_SELECTION_FOCUS);
    if (!focus) {
        int16_t delay=(int16_t)fc_get_u16(player+PC_PLAYER_EFFECT_TIME);
        uint32_t current=fc_get_u32(actor+PC_ACTOR_PLAYER);
        if (delay<=0 && !fc_get_u8(current+PC_PLAYER_LOSS_MARKER)) return actions;
    } else if (fc_get_u32(player+PC_PLAYER_ACTIONS)&FC_INPUT_MAP) {
        fc_retire_actor(focus);
        fc_set_u32(player+PC_PLAYER_MAP_STATE,3);
        fc_set_u32(PC_SELECTION_FOCUS,0);
    }
    fc_set_u32(player+PC_PLAYER_ACTIONS,fc_get_u32(player+PC_PLAYER_ACTIONS)&FC_FORM_LIMITED);
    return actions&FC_FORM_LIMITED;
}

FcPlayerMotion fc_move_player(uint32_t actor,uint32_t elapsed,uint32_t steps) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
    consume_displacement(actor,player);
    FcFormInput input=fc_form_input(fc_get_u32(player+PC_PLAYER_ACTIONS),
                                    fc_get_u8(player+PC_PLAYER_SUPPRESS_INPUT));
    if (input.toggle) request_change(actor,player);
    bool started=start_change(actor,player,proxy);
    uint8_t direction=fc_get_u8(player+PC_PLAYER_FORM_DIRECTION);
    if (direction) {
        FcFormStep step=fc_form_step(fc_get_u32(player+PC_PLAYER_FORM_BLEND),elapsed,direction);
        change_shape(actor,player,proxy,step);
        input.local&=FC_FORM_LIMITED;
    }
    uint32_t actions=fc_mover_actions(restrict_input(actor,player,input.local));
    uint32_t damage=fc_get_u8(player+PC_PLAYER_FORM)==FC_FORM_HOVER
        ?fc_hover_player(actor,elapsed,steps,actions)
        :fc_walk_player(actor,steps,actions);
    return (FcPlayerMotion){damage,started};
}
