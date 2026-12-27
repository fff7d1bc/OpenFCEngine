/* One local mission, from the queued archive through both views to the
   result consumed by the front end. The same clock drives both players. */
#include "mission_run.h"
#include "mission_rules.h"
#include "native_frame_wait.h"
#include "native_missionlife.h"
#include "native_progression.h"
#include "audio/game_audio.h"
#include "core/play_session.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_linkstate.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/rewrite_props.h"
#include "gameplay/actors/rewrite_teleport_layout.h"
#include "gameplay/mission_view.h"
#include "gameplay/player/player_state.h"
#include "gameplay/player/vitals.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/scripts/rewrite_messages.h"
#include "gameplay/weapons/loadout.h"
#include "input/keyboard_actions.h"
#include "math/native_rng.h"
#include "platform/display.h"
#include "platform/rewrite_display_layout.h"
#include "platform/game_files.h"
#include "platform/mission_clock.h"
#include "platform/player_exit.h"
#include "platform/records.h"
#include "platform/window_events.h"
#include "rendering/effects/animation_channels.h"
#include "rendering/effects/effect_lifetime.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/effects/sprites.h"
#include "rendering/effects/strand.h"
#include "rendering/hud/hud.h"
#include "rendering/software/submit.h"
#include "rendering/view/camera.h"
#include "rendering/view/rewrite_view_layout.h"
#include "resources/actor_data.h"
#include "resources/descriptor_list.h"
#include "resources/game_pool.h"
#include "resources/game_stream.h"
#include "resources/level_terrain.h"
#include "resources/mission_catalogue.h"
#include "resources/mission_data.h"
#include "resources/rewrite_resource_layout.h"
#include "ui/local_play.h"
#include "ui/menu.h"

enum {
    MS_PATH=0x499668, MS_INPUT=0x4996c0, MS_RESULTS=0x4996d4,
    MS_MENU_KEYS=0x4996e0, MS_EXIT_AGE=0x499730, MS_SCORE=0x511d20,
    MS_SAMPLE_AUX=0x511e54, MS_SLOTS=0x511e60, MS_MAPPED=0x511fa8
};

static void reset_views(void) {
    fc_set_u32(PC_CAPTAIN_ACTOR,0);
    fc_set_u32(PC_MISSION_ACCOUNTED,0);
    for (unsigned i=0;i<2;++i) {
        fc_set_u16(MS_EXIT_AGE+2*i,0);
        fc_set_u16(pc_player_flash(i),0);
        fc_set_u32(MS_MENU_KEYS+8*i,65536);
        fc_set_u32(MS_MENU_KEYS+8*i+4,2);
    }
}

static uint32_t mapped_loadout(uint32_t choice) {
    switch (choice) {
    case 0: return 26;
    case 1: return 28;
    case 2: return 29;
    case 3: return 30;
    case 5: return 50;
    default: return 0;
    }
}

static void begin_mission(uint32_t archive) {
    fc_set_u32(0x511fb0,0);
    fc_set_u32(MS_RESULTS,0);
    fc_set_u32(MS_INPUT+4,0);
    fc_set_u32(MS_INPUT,0);
    fc_set_u8(PC_MISSION_FROZEN,0);
    fc_set_u32(0x511fb4,0);
    uint32_t loadout=fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_LOADOUT);
    fc_set_u32(MS_MAPPED,mapped_loadout(loadout));
    fc_set_u32(PC_ACTIVATION_CENTER,0);
    fc_set_u32(MS_PATH,archive);
    fc_arena_reset();
    memset(fc_game_pointer(MS_SLOTS),0,32*sizeof(uint32_t));
    fc_set_u32(PC_PLAYER_ACTORS,0);
    fc_set_u32(PC_MISSION_PAUSED,0);
    fc_reset_resource_queue();
    fc_set_u32(PC_PLAYER_ACTORS+4,0);
    fc_stream_colours();
    fc_reset_level_catalogues();

    uint32_t seed=fc_clock_start(&fc_mission_clock,fc_monotonic_us());
    if ((int32_t)fc_get_u32(FC_LOCAL_ROLE)>=0)
        fc_player_fatal("Network missions are unavailable");
    fc_set_u32(PC_MISSION_NOTICE,UINT32_MAX);
    fc_begin_level_math();
    fc_random_seed(fc_session_seed(seed));
    fc_clear_player_overrides();
    fc_reset_fire_configs();
    fc_initialize_scripts();
    fc_begin_level_data();
    fc_reset_hud();
    fc_stream_open(fc_game_pointer(archive));
    fc_set_u32(PC_MISSION_COUNTDOWN,0);
    fc_begin_level_entities();
    fc_begin_effects();
    fc_reset_strands();
    fc_reset_shortcuts();
}

/* A control record can pause the queue before any later record is
   relocated. Invalid resources abort loading before dependent actors run. */
static int drain_resources(void) {
    fc_poll_resource_queue();
    for (uint32_t item;(item=fc_take_resource())!=0;) {
        switch (fc_get_u32(item+PC_RESOURCE_TAG)) {
        case MS_CNON: break;
        case MS_CCTR:
            switch (fc_get_u32(item+PC_RESOURCE_ID)) {
            case 0: fc_set_u32(PC_PHASE,FC_PHASE_LOADING); break;
            case 1: fc_set_u32(PC_PHASE,FC_PHASE_PLAY); break;
            }
            fc_pool_free(item);
            break;
        case MS_CACT: if (!fc_setup_actor(item)) goto reject; break;
        case MS_CBMP: fc_register_bitmap(item); break;
        case MS_CDCS: fc_load_sprite_sequence(item); break;
        case MS_CFNT: fc_register_font(item); break;
        case MS_CFUN: fc_load_level_rules(item); break;
        case MS_CNET: fc_load_route_graph(item); break;
        case MS_COBJ: if (!fc_load_model(item)) goto reject; break;
        case MS_CPTC: fc_load_level_grid(item); break;
        case MS_CPYR: fc_load_pyramid(item); break;
        case MS_CSAC: if (!fc_load_actor_template(item)) goto reject; break;
        case MS_CSFX: if (!fc_load_effect_batch(item)) goto reject; break;
        case MS_CATL:
        case MS_CTIL: if (!fc_load_level_section(item)) goto reject; break;
        case MS_RPNS: fc_register_rpns(item); break;
        case MS_CSHD:
        case MS_CWAV: fc_audio_resource(item); break;
        case MS_CTOS: fc_load_stream_index(item); break;
        default: fc_pool_free(item); break;
        }
    }
    return 1;
reject:
    fc_reject_resource_queue();
    return 0;
}

static int load_mission(void) {
    fc_set_u32(PC_MISSION_ACCOUNTED,0);
    fc_set_u32(PC_MISSION_CLOCK,0);
    fc_set_u32(PC_MISSION_DELTA,FC_MISSION_MIN_STEP);
    fc_process_events();
    while (fc_get_u32(PC_PHASE)!=FC_PHASE_PLAY) {
        fc_menu_progress(ms_meter(fc_stream_progress()).pixels);
        if (!drain_resources()) return 0;
    }
    fc_display_clear_back(0);
    fc_update_radio(0);
    fc_display_clear_back(0);
    fc_enable_sound(1);
    for (unsigned i=0;i<2;++i) {
        uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*i);
        if (actor && !fc_load_player_ammo(actor)) {
            fc_reject_resource_queue();
            return 0;
        }
    }
    if (fc_get_u32(PC_ACTIVATION_CENTER)) fc_frame_players();
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_STATUS,FC_STATUS_DEFEAT);
    return 1;
}

static void release_mission(void) {
    fc_enable_sound(0);
    fc_stream_interrupt();
    fc_reset_samples();
    fc_set_u32(fc_get_u32(PC_SESSION)+0x60,0);
    uint32_t results=fc_get_u32(MS_RESULTS);
    if (results) fc_pool_free(results);
    fc_drain_strands();
    fc_end_effects();
    fc_release_fragments();
    fc_stream_close();
    fc_stop_scripts();
    fc_end_level_entities();
    fc_clear_actors();
    fc_end_level_data();
    fc_clear_descriptors();
    fc_reset_samples();
    fc_end_level_math();
    fc_arena_release_pools();
}

/* The stream can complete before its associated speech. Both must finish
   before the mission can report success. */
static int finish_outro(void) {
    fc_set_u32(PC_PHASE,FC_PHASE_OUTRO);
    while (fc_get_u32(PC_PHASE)==FC_PHASE_OUTRO || fc_speech_active()) {
        uint32_t now=fc_get_u32(PC_MISSION_CLOCK);
        uint32_t previous=fc_get_u32(PC_MISSION_ACCOUNTED);
        fc_set_u32(PC_MISSION_ACCOUNTED,now);
        fc_set_u32(PC_MISSION_DELTA,now-previous);
        fc_display_present(1,0);
        if (!drain_resources()) return 0;
    }
    return 1;
}

static uint32_t mission_result(void) {
    switch (fc_finish_action(fc_get_u32(PC_PHASE))) {
    case FC_FINISH_LEAVE: return FC_STATUS_LEAVE;
    case FC_FINISH_RETRY:
    case FC_FINISH_RELOAD: return FC_STATUS_RETRY;
    case FC_FINISH_OUTRO:
        if (!fc_get_u32(PC_MISSION_COUNTDOWN) && !finish_outro()) return FC_STATUS_LEAVE;
        return FC_STATUS_SUCCESS;
    case FC_FINISH_COMPARE: {
        uint32_t session=fc_get_u32(PC_SESSION);
        return fc_assault_won(fc_get_u32(session+PC_SESSION_RESULT_A),
                              fc_get_u32(session+PC_SESSION_RESULT_B));
    }
    default: return FC_STATUS_OTHER;
    }
}

#if defined(FC_DESKTOP_PLAYER)
void fc_wait_live_frame(void);
#endif
/* Playback can revise the play clock between these two samples. Re-sample
   both after a short frame, even when the host missed its requested wake. */
static void tick_mission(void) {
    fc_session_tick();
    uint32_t elapsed;
    for (;;) {
        fc_set_u32(PC_MISSION_CLOCK,fc_play_ticks(&fc_mission_clock,fc_monotonic_us()));
        fc_session_clock();
        fc_set_u32(MS_SAMPLE_AUX,fc_real_ticks(&fc_mission_clock,fc_monotonic_us()));
        uint32_t sample=fc_get_u32(PC_MISSION_CLOCK);
        uint32_t previous=fc_get_u32(PC_MISSION_ACCOUNTED);
        elapsed=sample-previous;
        if (!ms_wait_for_clock(sample,previous)) break;
#if defined(FC_DESKTOP_PLAYER)
        if (fc_frame_early(elapsed)) fc_wait_live_frame();
#endif
    }
    uint32_t guide=fc_get_u32(PC_ACTIVATION_CENTER);
    if (guide && fc_get_u8(guide+PC_CENTER_SETTINGS)) {
        uint8_t steps=fc_get_u8(guide+PC_CENTER_SETTINGS+1);
        if (steps) elapsed=ms_guide_ticks(steps);
    }
    fc_set_u32(PC_MISSION_DELTA,ms_at_limit(elapsed)?FC_MISSION_MAX_STEP:elapsed);
    fc_sample_players();
    fc_set_u32(PC_MISSION_ACCOUNTED,fc_get_u32(PC_MISSION_CLOCK));
    fc_service_actor_messages(fc_get_u32(PC_MISSION_DELTA));
    fc_tick_materials(fc_get_u32(PC_MISSION_DELTA));
    fc_tick_surfaces(fc_get_u32(PC_MISSION_DELTA));
    fc_publish_actor_palette();
}

static void sample_menu_key(unsigned index) {
    uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*index);
    uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
    fc_sample_latch(fc_player_actions(state),MS_MENU_KEYS+8*index);
}

static void pause_menu(void) {
    if (fc_get_u32(PC_PLAYER_COUNT)==1) fc_update_radio(1);
    sample_menu_key(0);
    if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)>1) sample_menu_key(1);
    if (fc_get_u32(MS_MENU_KEYS+4) &&
        (fc_get_u32(PC_PLAYER_COUNT)==1 || fc_get_u32(MS_MENU_KEYS+12))) return;

    fc_stream_interrupt();
    uint32_t phase=fc_get_u32(PC_PHASE);
    fc_set_u32(PC_PHASE,FC_PHASE_PAUSE);
    fc_set_u32(PC_MISSION_PAUSED,1);
    fc_enable_sound(0);
    if (!fc_get_u8(PC_MISSION_FROZEN)) fc_clock_pause(&fc_mission_clock,fc_monotonic_us());
    if ((int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0) fc_display_status();

    uint32_t width=fc_get_u32(PC_DISPLAY_WIDTH),height=fc_get_u32(PC_DISPLAY_HEIGHT);
    int resize=width!=640 || height!=480;
    if (resize || (int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0)
        fc_display_setup(640,480,fc_get_u8(PC_DISPLAY_FULL),1);
    fc_display_fill(fc_get_u8(PC_DISPLAY_RGB565)?0x8410:0x1c2a);
    fc_process_events();
    int quit=fc_session_pause();
    if (!quit && resize) fc_display_setup(width,height,fc_get_u8(PC_DISPLAY_FULL),1);
    fc_process_events();
    if (!quit && (int32_t)fc_get_u32(PC_DISPLAY_RENDERER)>0) fc_display_status();
    if (!quit) fc_select_hud_font();

    /* Resuming a modal menu resamples play time without a map override. */
    if (!fc_get_u8(PC_MISSION_FROZEN)) fc_clock_resume(&fc_mission_clock,fc_monotonic_us());
    uint32_t now=fc_play_ticks(&fc_mission_clock,fc_monotonic_us());
    fc_set_u32(PC_MISSION_CLOCK,now);
    fc_set_u32(PC_MISSION_ACCOUNTED,now);
    if (fc_get_u32(PC_PHASE)==FC_PHASE_ALT_RESULT) return;
    if (quit) phase=FC_PHASE_LEAVE;
    fc_set_u32(PC_PHASE,phase);
    if (phase!=FC_PHASE_LEAVE && phase!=FC_PHASE_ALT_RESULT && !fc_get_u8(PC_MISSION_FROZEN)) {
        fc_enable_sound(1);
        fc_set_u32(PC_MISSION_PAUSED,0);
    }
}

static void mark_actor(uint32_t actor) {
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|128);
}

static void advance_countdown(void) {
    if (fc_get_u8(PC_MISSION_FROZEN) || fc_get_u32(PC_PHASE)!=FC_PHASE_PLAY) return;
    fc_stream_service();
    uint32_t remaining=fc_get_u32(PC_MISSION_COUNTDOWN);
    if ((int32_t)remaining<=0) return;
    remaining-=fc_get_u32(PC_MISSION_DELTA);
    fc_set_u32(PC_MISSION_COUNTDOWN,remaining);
    if ((int32_t)remaining>0) return;
    fc_set_u32(PC_MISSION_COUNTDOWN,UINT32_MAX);
    if (fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)!=FC_SESSION_ASSAULT) {
        fc_set_u32(PC_PHASE,FC_PHASE_RESULT);
        return;
    }
    for (unsigned i=0;i<2;++i) {
        uint32_t slot=PC_PLAYER_ACTORS+4*i;
        uint32_t actor=fc_get_u32(slot);
        if (!actor) continue;
        fc_sound_loop(39,actor);
        mark_actor(fc_get_u32(slot));
        mark_actor(fc_get_u32(fc_get_u32(slot)+PC_ACTOR_PROXY));
    }
    fc_set_u32(PC_PHASE,FC_PHASE_BOARD);
}

static void finish_frame(void) {
    advance_countdown();
    drain_resources();
    fc_display_present(0,0);
}

static void shortcut(unsigned player,uint32_t slot) {
    uint32_t command=fc_read_shortcuts();
    uint32_t input=MS_INPUT+4*player;
    switch (command) {
    case 1: case 2: case 3: case 4:
        fc_set_u32(input,ms_cheat_digit(fc_get_u32(input),command));
        break;
    case 5:
        if (fc_apply_code(fc_get_u32(input),player)) {
            fc_sound_event(9,fc_get_u32(slot));
            fc_sound_event(21,fc_get_u32(slot));
        } else fc_set_u32(input,0);
        break;
    case 6: fc_set_u32(input,0); break;
    }
}

/* The camera supplies heading in both views. The listener follows the
   guide while one is active and the player otherwise. */
static void update_audio(void) {
    fc_update_prop_voices(fc_get_u32(PC_MISSION_DELTA));
    unsigned player=0;
    for (;player<2;++player) {
        uint32_t slot=PC_PLAYER_ACTORS+4*player;
        uint32_t actor=fc_get_u32(slot);
        if (!actor) break;
        uint32_t state=fc_get_u32(actor+PC_ACTOR_PLAYER);
        fc_select_camera(fc_player_camera_id(state));
        uint32_t guide=fc_get_u32(PC_ACTIVATION_CENTER);
        uint32_t heading=fc_get_u32(fc_get_u32(PC_VIEW)+PC_VIEW_YAW);
        actor=guide?guide:fc_get_u32(slot);
        fc_set_listener(player,fc_game_pointer(actor+PC_ACTOR_X),heading);
        if ((int32_t)fc_get_u32(FC_LOCAL_ROLE)<0) shortcut(player,slot);
    }
    fc_audio_tick(player);
}

static void play_mission(void) {
    fc_set_u32(PC_MISSION_DELTA,FC_MISSION_MIN_STEP);
    fc_set_u32(PC_FRAME_SERIAL,0);
    fc_clock_seek(&fc_mission_clock,fc_monotonic_us(),0);
    fc_set_u32(PC_MISSION_ACCOUNTED,0u-fc_get_u32(PC_MISSION_DELTA));
    fc_set_u32(MS_SAMPLE_AUX,0);
    fc_set_u32(PC_MISSION_CLOCK,0);
    fc_set_u8(PC_SPLIT,fc_get_u32(PC_PLAYER_COUNT)==2);
    for (;;) {
        uint32_t phase=fc_get_u32(PC_PHASE);
        if (phase!=FC_PHASE_PLAY && phase!=FC_PHASE_BOARD && phase!=FC_PHASE_PAUSE) return;
        fc_set_u32(PC_FRAME_SERIAL,fc_get_u32(PC_FRAME_SERIAL)+1);
        fc_begin_wreckage_tick();
        fc_process_events();
        tick_mission();
        if (fc_get_u32(PC_PLAYER_COUNT)==1) fc_single_view();
        else fc_split_view();
        update_audio();
        if (fc_get_u32(PC_PHASE)==FC_PHASE_BOARD) {
            fc_set_u32(MS_SCORE,fc_get_u32(FC_LOCAL_ROLE)&15);
            fc_results_board();
            fc_submit_packets(1);
        }
        pause_menu();
        phase=fc_get_u32(PC_PHASE);
        if (phase==FC_PHASE_PLAY || phase==FC_PHASE_BOARD) finish_frame();
    }
}

void fc_run_mission(uint32_t archive) {
    fc_session_start();
    fc_set_u32(PC_PLAYER_COUNT,0);
    reset_views();
    fc_set_u32(PC_PHASE,FC_PHASE_OPEN);
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_STATUS,FC_STATUS_OTHER);
    if (!fc_game_exists(fc_game_pointer(archive))) return;

    begin_mission(archive);
    if (load_mission()) {
        fc_drain_actor_effects();
        if (fc_menu_close()) {
            fc_select_hud_font();
            play_mission();
        } else fc_set_u32(PC_PHASE,FC_PHASE_LEAVE);
    }
    fc_session_phase();
    uint32_t status=mission_result();
    fc_set_u32(fc_get_u32(PC_SESSION)+PC_SESSION_STATUS,status);
    release_mission();
}
