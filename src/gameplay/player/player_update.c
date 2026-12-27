/* Player actor update. Movement uses a finer clock than pose changes.
   Pausing or consuming the last respawn tick must not allow a shot. */
#include "player_update.h"
#include "player_form.h"
#include "player_mounts.h"
#include "player_setup.h"
#include "native_playerbody_actors.h"
#include "native_recovery.h"
#include "rewrite_form_layout.h"
#include "vitals.h"
#include "audio/game_audio.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/combat/damage.h"
#include "gameplay/combat/native_lock.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/mission_view.h"
#include "gameplay/physics/floor.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/weapons/player_fire.h"
#include "gameplay/weapons/projectile_launch.h"
#include "input/native_action.h"
#include "input/rewrite_input_layout.h"
#include "platform/records.h"
#include "rendering/effects/effect_request.h"
#include "rendering/view/camera.h"

enum {
    PLAYER_KILLS=20, PLAYER_LOSSES=22, PLAYER_FIRST_LOSS=32, PLAYER_FIRST_SCORE=36,
    PLAYER_SPECIAL_SLOT=764,
    BODY_DEBRIS=236, CAPTAIN_LOSS_TIMER=24, CAPTAIN_KILLS=60,
    SESSION_SCORE=132
};

static uint32_t player_index(uint32_t player) {
    return (uint32_t)(int8_t)fc_get_u8(player+PC_PLAYER_INDEX);
}

static int assault(void) {
    return fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)==FC_SESSION_ASSAULT;
}

static void increment(uint32_t field) {
    fc_set_u16(field,fc_get_u16(field)+1);
}

static void show_health(uint32_t actor) {
    fc_update_meter(fc_get_u32(actor+PC_ACTOR_PLAYER),0,(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH));
}

/* An indirect hit still belongs to the actor identified by the original
   source. In solo Assault that number must match the captain, in split
   play it must match the pilot in the other slot. */
static void credit_loss(uint32_t actor) {
    uint32_t source=fc_get_u32(actor+PC_ACTOR_KILLER);
    if (!source) return;
    uint32_t killer=fc_find_actor_by_id(source&FC_SOURCE_MASK);
    if (!killer) return;
    int solo=fc_get_u32(PC_PLAYER_COUNT)==1;
    uint32_t opponent=solo?fc_get_u32(PC_CAPTAIN_ACTOR):
        fc_get_u32(PC_PLAYER_ACTORS+4*(player_index(fc_get_u32(actor+PC_ACTOR_PLAYER))^1));
    if (!opponent) return;
    FcLossCredit credit=fc_loss_credit(fc_get_u16(killer+PC_ACTOR_NUMBER),
                                       fc_get_u16(opponent+PC_ACTOR_NUMBER),solo);
    if (!credit.credited) return;
    if (solo) {
        uint32_t brain=fc_get_u32(opponent+PC_ACTOR_CAPTAIN_STATE);
        increment(brain+CAPTAIN_KILLS);
        fc_set_u16(brain+CAPTAIN_LOSS_TIMER,0);
    } else increment(fc_get_u32(opponent+PC_ACTOR_PLAYER)+PLAYER_KILLS);
}

static void waiting(uint32_t actor,int enabled) {
    uint32_t field=actor+PC_ACTOR_FLAGS;
    fc_set_u32(field,fc_wait_flags(fc_get_u32(field),enabled));
}

static void restore_bands(uint32_t actor) {
    if (fc_get_u8(actor+PC_ACTOR_BANDS) && !(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS))
        fc_refresh_injury(actor,0);
}

static void prepare_respawn(uint32_t actor,int emit) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    uint32_t proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
    fc_set_u16(player+PC_PLAYER_RESPAWN,fc_respawn_delay(emit));
    waiting(actor,1);
    waiting(proxy,1);
    uint16_t health=fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    fc_set_u16(proxy+PC_ACTOR_HEALTH,health);
    fc_set_u16(actor+PC_ACTOR_HEALTH,health);
    restore_bands(actor);
    restore_bands(fc_get_u32(actor+PC_ACTOR_PROXY));
    player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if (!fc_get_u32(player+PLAYER_FIRST_LOSS))
        fc_set_u32(player+PLAYER_FIRST_LOSS,fc_get_u32(PC_MISSION_CLOCK));
    increment(player+PLAYER_LOSSES);
    credit_loss(actor);
}

/* Retain both identities while hiding the pair. In Crime War, only
   release remains active on the body and its proxy. */
void fc_player_death(uint32_t actor) {
    uint32_t marker=fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_LOSS_MARKER;
    int emit=!fc_get_u8(marker);
    fc_set_u8(marker,0);
    if (!fc_end_actor(actor,0,emit)) return;
    if (emit) {
        uint32_t center=fc_get_u32(actor+PC_ACTOR_PROXY)+PC_ACTOR_BOUND_CENTER;
        fc_launch_debris(fc_get_u32(actor+BODY_DEBRIS),fc_game_pointer(center),actor);
        fc_request_effect(actor,3,NULL,1,0);
        fc_request_effect(fc_get_u32(actor+PC_ACTOR_PROXY),9,NULL,1,0);
        if (assault()) fc_sound_event(65,actor);
    }
    fc_set_u32(actor+PC_ACTOR_ID,fc_get_u32(actor+PC_ACTOR_ID)|FC_RECOVERY_HIDDEN);
    uint32_t proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
    fc_set_u32(proxy+PC_ACTOR_ID,fc_get_u32(proxy+PC_ACTOR_ID)|FC_RECOVERY_HIDDEN);
    if (assault()) {
        prepare_respawn(actor,emit);
        return;
    }
    if (fc_get_u32(PC_PHASE)!=FC_PHASE_LEAVE) fc_trigger_exit(actor);
    show_health(actor);
    proxy=fc_get_u32(actor+PC_ACTOR_PROXY);
    fc_set_u32(actor+PC_ACTOR_METHOD,FC_ACTOR_LOST_PLAYER);
    fc_set_u32(proxy+PC_ACTOR_METHOD,FC_ACTOR_LOST_PROXY);
}

static int countdown(uint32_t field,uint32_t elapsed) {
    FcPlayerCountdown step=fc_recovery_countdown(fc_get_u16(field),elapsed);
    if (step.spent) fc_set_u16(field,step.remaining);
    return step.spent;
}

static void record_time(uint32_t player,uint32_t slot,uint32_t elapsed) {
    uint32_t form=(uint32_t)(int8_t)fc_get_u8(player+PC_PLAYER_FORM);
    uint32_t field=player+PC_PLAYER_FORM_TIME+4*form;
    fc_set_u32(field,fc_get_u32(field)+elapsed);
    if (!fc_get_u32(player+PLAYER_FIRST_SCORE) &&
        (int32_t)fc_get_u32(fc_get_u32(PC_SESSION)+SESSION_SCORE+4*slot)>0)
        fc_set_u32(player+PLAYER_FIRST_SCORE,fc_get_u32(PC_MISSION_CLOCK));
}

static void control(uint32_t actor,uint32_t player,uint32_t slot,uint32_t elapsed,uint32_t movement) {
    fc_set_u32(player+PC_PLAYER_ACTIONS,fc_actor_actions(fc_get_u32(pc_input_word(slot))));
    FcPlayerMotion result=fc_move_player(actor,elapsed,movement);
    if (result.started_change) {
        /* Only the source model is overridden. */
        uint32_t effect[19]={[17]=fc_get_u32(actor+PC_ACTOR_PROXY)+PC_ACTOR_MODEL,[18]=0x4000};
        fc_request_effect(actor,4,effect,1,0);
        fc_sound_event(21,actor);
    }
    if (result.landing_damage) {
        FcActorImpact impact={.id=fc_get_u16(actor+PC_ACTOR_NUMBER),.source=actor,
                              .amount=(uint16_t)result.landing_damage,.kind=1};
        fc_player_contact(fc_impact_message(actor,&impact,0));
    }
}

static void check_fall(uint32_t actor) {
    uint32_t support=actor;
    uint32_t floor=fc_floor_height(fc_game_pointer(actor+PC_ACTOR_X),NULL,NULL,&support);
    if ((int32_t)floor>(int32_t)(fc_get_u32(actor+PC_ACTOR_Y)+0x3800)) {
        uint32_t health=(uint32_t)(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
        fc_player_hit(actor,health+1,0);
    }
}

void fc_tick_player(uint32_t actor,uint32_t elapsed) {
    fc_set_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PLAYER_SPECIAL_SLOT,0xff);
    show_health(actor);
    if (fc_get_u8(actor+PC_ACTOR_INBOX)) fc_player_requests(actor);
    if (fc_get_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_LOSS_MARKER)) check_fall(actor);

    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    countdown(player+PC_PLAYER_EFFECT_TIME,elapsed);
    if (countdown(player+PC_PLAYER_RESPAWN,elapsed)) {
        if ((int16_t)fc_get_u16(player+PC_PLAYER_RESPAWN)<=0) {
            waiting(actor,0);
            waiting(fc_get_u32(actor+PC_ACTOR_PROXY),0);
            fc_respawn_player(actor);
        }
        return;
    }

    FcPlayerCadence step=fc_body_cadence(elapsed,fc_get_u8(actor+PC_ACTOR_MOVE_REMAINDER),
                                        fc_get_u8(actor+PC_ACTOR_POSE_REMAINDER));
    fc_set_u8(actor+PC_ACTOR_MOVE_REMAINDER,step.movement_rest);
    fc_set_u8(actor+PC_ACTOR_POSE_REMAINDER,step.pose_rest);
    uint32_t slot=player_index(player);
    if (assault()) record_time(player,slot,elapsed);
    if ((int32_t)slot<2) {
        if (fc_get_u32(PC_PHASE)==FC_PHASE_PLAY) control(actor,player,slot,elapsed,step.movement);
        /* A target lost during retention can only be replaced next tick. */
        if (!fc_get_u32(player+PC_PLAYER_TARGET)) fc_acquire_target(actor,FC_LOCK_AUTOMATIC);
    }

    fc_refresh_model_center(actor+PC_ACTOR_MODEL);
    fc_update_player_mounts(fc_get_u32(actor+PC_ACTOR_PROXY),elapsed);
    fc_tick_target(actor,elapsed);
    if (fc_get_u32(PC_PHASE)==FC_PHASE_PLAY) fc_fire_player_weapons(actor);
    fc_update_camera(actor,elapsed,step.pose);
    countdown(player+PC_PLAYER_BLINK,elapsed);
    countdown(player+PC_PLAYER_PROTECTION,elapsed);
}
