/* Both cameras share one simulation tick. Map inputs, contact selection,
   scene passes and submissions retain their separate timing. */
#include "mission_view.h"
#include "native_viewloop.h"
#include "rewrite_session_layout.h"
#include "gameplay/actors/active_roster.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/rewrite_motion_layout.h"
#include "gameplay/player/player_state.h"
#include "gameplay/missions/regions.h"
#include "gameplay/missions/rewrite_spawns.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "gameplay/scripts/rewrite_timer.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/view/scene_view.h"
#include "rendering/view/scene_effects.h"
#include "rendering/view/camera.h"
#include "rendering/effects/effect_pass.h"
#include "rendering/hud/hud.h"
#include "rendering/software/submit.h"
#include "rendering/rewrite_draw_layout.h"
#include "platform/records.h"
#include "platform/mission_clock.h"
#include "ui/local_play.h"
#include "input/native_action.h"
#include "input/rewrite_input_layout.h"
#include "audio/game_audio.h"
#include "core/play_session.h"

unsigned fc_replay_map_clock(unsigned live);

static uint32_t player_actor(unsigned slot) {
    return fc_get_u32(PC_PLAYER_ACTORS+4*slot);
}
static uint32_t pilot(uint32_t actor) {
    return fc_get_u32(actor+PC_ACTOR_PLAYER);
}

static void center_map(uint32_t player,uint32_t actor) {
    for (unsigned i=0;i<12;i+=4)
        fc_set_u32(player+PC_PLAYER_MAP_CENTER+i,fc_get_u32(actor+PC_ACTOR_X+i));
}

static void toggle_map(unsigned slot,int split) {
    uint32_t actor=player_actor(slot),player=pilot(actor);
    fc_sample_latch(fc_player_actions(player),player+PC_PLAYER_MAP_LATCH);
    if (split) player=pilot(actor);
    if (!fc_player_pressed(player,PC_PLAYER_MAP_LATCH) || fc_get_u32(PC_PHASE)!=FC_PHASE_PLAY ||
        fc_get_u8(player+PC_PLAYER_MAP_GATE)!=255) return;
    if (!split) fc_sound_event(62,player_actor(0));
    fc_set_u16(player+PC_PLAYER_MAP_SPEED_X,0);
    fc_set_u16(player+PC_PLAYER_MAP_SPEED_Z,0);
    center_map(player,split?actor:player_actor(0));
    int open=!fc_player_map_open(player);
    fc_player_set_map_open(player,open);
    if (split) {
        uint32_t session=fc_get_u32(PC_SESSION);
        if (!open || (fc_get_u32(session+PC_SESSION_MODE)==1 && fc_get_u32(session+PC_SESSION_PLAYERS)==2))
            fc_sound_event(62,actor);
    }
}

static int tactical(unsigned slot) {
    uint32_t actor=player_actor(slot);
    return !(fc_get_u32(actor+PC_ACTOR_FLAGS)&0x01000000u) && fc_player_map_open(pilot(actor));
}

/* Reversing clears velocity. The new speed wraps at 16 bits before its
   one-sided limit is applied. */
static void accelerate(uint32_t speed,int positive,int negative) {
    int16_t old=(int16_t)fc_get_u16(speed);
    if (!positive && !negative) { fc_set_u16(speed,0); return; }
    if (positive?old<0:old>0) old=0;
    int step=fc_get_u16(PC_MISSION_DELTA);
    int16_t next=(int16_t)(positive?old+step:old-step);
    if (positive?next>512:next<-512) next=positive?512:-512;
    fc_set_u16(speed,next);
}

static void pan_map(unsigned slot) {
    uint32_t actor=player_actor(slot);
#ifdef FC_DESKTOP_PLAYER
    fc_session_map(1);
#endif
    uint32_t player=pilot(actor),center=player+PC_PLAYER_MAP_CENTER;
    if (fc_player_actions(player)&FC_PLAYER_USE) center_map(player,actor);
    uint32_t held=fc_actor_actions(fc_get_u32(pc_input_word(slot)));
    fc_player_set_actions(player,held);
    accelerate(player+PC_PLAYER_MAP_SPEED_Z,held&FC_INPUT_TURN_RIGHT,held&FC_INPUT_TURN_LEFT);
    accelerate(player+PC_PLAYER_MAP_SPEED_X,held&FC_INPUT_BACKWARD,held&FC_INPUT_FORWARD);
    uint32_t delta=fc_get_u32(PC_MISSION_DELTA);
    uint32_t dz=vl_xstep(fc_get_u16(player+PC_PLAYER_MAP_SPEED_Z),delta);
    fc_set_u32(center+8,fc_get_u32(center+8)+dz);
    uint32_t dx=vl_xstep(fc_get_u16(player+PC_PLAYER_MAP_SPEED_X),delta);
    fc_set_u32(center,fc_get_u32(center)+dx);
    fc_draw_radar(actor,actor+PC_ACTOR_X,actor+PC_MOTION_FACING_X);
    fc_draw_tactical(actor,center);
}

/* A callback can change the elapsed time. Reload it for each stage. */
static void update_world(int split) {
    if (fc_get_u8(PC_MISSION_FROZEN)) {
        fc_clock_resume(&fc_mission_clock,fc_monotonic_us());
        uint32_t now=fc_play_ticks(&fc_mission_clock,fc_monotonic_us());
        now=fc_replay_map_clock(now);
        fc_set_u32(PC_MISSION_CLOCK,now);
        fc_set_u32(PC_MISSION_ACCOUNTED,now);
        fc_enable_sound(1);
    }
    fc_set_u8(PC_MISSION_FROZEN,0);
    fc_update_script_timers(fc_get_u32(PC_MISSION_DELTA));
    fc_select_roster(split?FC_TWO_CENTERS:FC_ONE_CENTER);
    fc_process_actor_commands();
    fc_broadcast_active(FC_ACTOR_TICK_METHOD,fc_get_u32(PC_MISSION_DELTA),0);
    fc_update_regions(fc_get_u32(PC_MISSION_DELTA));
    fc_process_active();
    fc_tick_effects(fc_get_u32(PC_MISSION_DELTA));
}

static void after_views(void) {
    fc_notify_nearest();
    fc_service_spawns(fc_get_u32(PC_MISSION_DELTA));
    fc_update_mission_schedule(fc_get_u32(PC_MISSION_DELTA));
    fc_sweep_actors();
    fc_set_u32(PC_MISSION_PAUSED,0);
}

static void hold_world(int split,unsigned maps) {
    if (!fc_get_u8(PC_MISSION_FROZEN)) {
        fc_clock_pause(&fc_mission_clock,fc_monotonic_us());
        fc_clear_sound();
        unsigned slot=0;
        if (split) {
            /* Submission may have changed the mission descriptor. */
            uint32_t session=fc_get_u32(PC_SESSION);
            slot=fc_get_u32(session+PC_SESSION_MODE)
                ?fc_get_u8(pilot(player_actor(0))+PC_PLAYER_MAP_GATE)!=0:!(maps&1);
        }
        fc_sound_event(62,player_actor(slot));
    }
    fc_set_u8(PC_MISSION_FROZEN,1);
    fc_set_u32(PC_MISSION_PAUSED,1);
}

static void submit_solo(int map) {
    if (map) pan_map(0);
    else {
        uint32_t basis[9];
        fc_transform_lamp();
        fc_prepare_view(0,player_actor(0),basis);
        fc_prepare_contacts();
        fc_draw_view(0,player_actor(0),basis);
        fc_view_fade(0,1);
        uint32_t guide=fc_get_u32(PC_ACTIVATION_CENTER);
        if (!guide || !fc_get_u8(guide+PC_CENTER_HIDE_HUD)) fc_draw_hud(player_actor(0));
    }
    fc_submit_view(0);
}

/* Test the parent bit before masking the pair. For a pre-masked parent,
   the child stays masked after the camera pass too. */
static int mask_peer(unsigned slot) {
    uint32_t actor=player_actor(slot);
    if (!actor || (int16_t)fc_get_u16(pilot(actor)+PC_PLAYER_BLINK)<=0) return 0;
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags|32);
    uint32_t child=fc_get_u32(actor+PC_ACTOR_PROXY);
    fc_set_u32(child+PC_ACTOR_FLAGS,fc_get_u32(child+PC_ACTOR_FLAGS)|32);
    return !(flags&32);
}
static void unmask_peer(unsigned slot) {
    uint32_t actor=player_actor(slot),child=fc_get_u32(actor+PC_ACTOR_PROXY);
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)&~32u);
    fc_set_u32(child+PC_ACTOR_FLAGS,fc_get_u32(child+PC_ACTOR_FLAGS)&~32u);
}

/* Advance per submission. A notice expiring on the left still draws
   there, then disappears before the right camera. */
static void notice(void) {
    uint32_t before=fc_get_u32(PC_MISSION_NOTICE);
    if ((int32_t)before<=0) return;
    uint32_t next=before-vl_half_time(fc_get_u32(PC_MISSION_DELTA));
    fc_set_u32(PC_MISSION_NOTICE,(int32_t)next<0?0:next);
    int urgent=(fc_get_u8(FC_LOCAL_ROLE)&64)!=0;
    uint32_t ticks=fc_notice_ticks((uint32_t)(fc_monotonic_us()/1000u));
    uint32_t x=vl_notice_x(urgent,fc_get_u8(PC_SPLIT)!=0);
    fc_draw_text(fc_game_pointer(urgent?0x487404u:0x4873f0u),x,120,vl_notice_color(ticks));
}

static void select_camera(unsigned slot) {
    fc_select_camera(fc_player_camera_id(pilot(player_actor(slot))));
}

static void submit_split(unsigned slot,int map,const uint32_t basis[9]) {
    int restore=0;
    if (player_actor(slot)) {
        restore=mask_peer(1-slot);
        select_camera(slot);
        fc_transform_lamp();
        if (map) {
            pan_map(slot);
            if (!slot && fc_get_u8(PC_SPLIT)) fc_draw_panel(1,318,0,2,480,0);
        } else {
            fc_draw_view(slot,player_actor(slot),basis);
            fc_draw_hud(player_actor(slot));
        }
    }
    fc_view_fade(slot,!fc_get_u8(PC_SPLIT));
    notice();
    if (!slot && restore) unmask_peer(1);
    fc_draw_radio(slot);
    if (slot) {
        fc_update_radio(1);
        if (restore) unmask_peer(0);
    }
    fc_submit_view(slot);
}

static void submit_pair(unsigned maps,int hold) {
    uint32_t basis[2][9]={{0}};
    for (unsigned slot=0;slot<2;slot++) {
        uint32_t actor=player_actor(slot);
        if (actor && !(maps&(1u<<slot))) fc_prepare_view(slot,actor,basis[slot]);
    }
    if (!hold) fc_prepare_contacts();
    if (player_actor(0)) {
        submit_split(0,maps&1,basis[0]);
        submit_split(1,maps&2,basis[1]);
    }
    select_camera(0);
}

/* Both players inhabit the same world. Building a view is part of the
   tick because effects such as muzzle flashes consume gameplay randomness.
   A host redraw must reuse the completed picture, never repeat this work. */
void fc_run_world_tick(void) {
    int split=fc_get_u32(PC_PLAYER_COUNT)!=1;
    toggle_map(0,split);
    if (split) toggle_map(1,1);
    unsigned maps=tactical(0);
    if (split) maps|=tactical(1)<<1;

    int hold=maps!=0;
    if (hold && split) {
        uint32_t session=fc_get_u32(PC_SESSION);
        hold=vl_freeze_local(fc_get_u32(session+PC_SESSION_MODE),fc_get_u32(FC_LOCAL_ROLE));
    }
    if (!hold) update_world(split);

    if (split) submit_pair(maps,hold);
    else submit_solo(maps);

    if (hold) hold_world(split,maps);
    else after_views();
}
