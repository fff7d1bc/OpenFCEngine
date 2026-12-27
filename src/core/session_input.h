/* The screen polls after events. The game publishes after keyboard binding,
   even on the first update or during the tactical map. Both use the same
   player selection and visit state. */
#ifndef FC_SESSION_INPUT_H
#define FC_SESSION_INPUT_H
#include "ui/rewrite_menu_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "ui/local_play.h"
#include "platform/records.h"
#include "play_session.h"
#include "gameplay/rewrite_session_layout.h"
#include "input/rewrite_input_layout.h"

static int cursor(void){return !updates || fc_get_u32(PC_PHASE)!=FC_PHASE_PLAY;}

#ifdef FC_DESKTOP_PLAYER
static int session_live_play(void){
    return visit.active && visit.live && fc_get_u32(PC_PHASE)==FC_PHASE_PLAY;
}
static int session_local_play(void){
    return !reader.file && !visit.leaving && session_live_play();
}
#endif
#include "input/escape.h"

#ifdef FC_DESKTOP_PLAYER
#include "input/native_action.h"
#include "rendering/scene.h"
static int local_player_input(void){
    /* Local missions always publish the pad to player one. The save
       count and split flag can still describe the last visit on load. */
    return !reader.file && visit.active && !visit.leaving &&
           (int32_t)fc_get_u32(FC_LOCAL_ROLE)<0;
}
static int direct_player_input(void){
    return fc_pad_direct() && local_player_input();
}
static int pa_results_input(void){
    return visit.live && local_player_input() &&
           fc_get_u32(PC_PHASE)==FC_PHASE_BOARD && fc_get_u8(PC_SAVE_MODE)==FC_MENU_ASSAULT;
}

static void session_poll_input(void){
    release_unfocused();
    if(!reader.file)fc_watch_library_poll();
    if(!fc_pad_enabled())return;
    static uint32_t last_pad;
    uint32_t now=(uint32_t)SDL_GetTicks();
    if(now-last_pad<4)return;
    last_pad=now;
    fc_pad_mode mode=cursor()?FC_PAD_MENU:FC_PAD_PLAY;
    if(reader.file)mode=FC_PAD_OFF;
    /* Once Start is accepted, a D-pad press belongs to the coming
       map. Do not synthesize menu arrows into the keyboard sample.
       The global update count is already nonzero on later maps. */
    else if(fc_pad_direct() && !visit.active && fc_get_u8(PC_MENU_ACTIVE) && fc_get_u32(PC_MENU_CARD))
        mode=FC_PAD_LOADING;
    else if(direct_player_input() && !visit.live)
        mode=visit.play_input?FC_PAD_PLAY:FC_PAD_LOADING;
    else if(mode==FC_PAD_MENU && fc_frontend_setup())mode=FC_PAD_SETUP;
    else if(pa_results_input())mode=FC_PAD_RESULTS;
    fc_pad_pump(mode);
}

void fc_session_publish_input(void){
    if(fc_wide_running())return;
    /* Keyboard bindings have resolved. Merge physical input once before
       recording, including when the map has suspended world updates.
       Never substitute live input for a recorded action. */
    if(direct_player_input()){
        unsigned actions=0;
        if(fc_get_u32(PC_PHASE)==FC_PHASE_PLAY){
            /* The first publication precedes visit_update(). Sample the
               controller here even if the 4 ms menu poll is still fresh.
               Pause and the tactical map stay within the same visit. */
            if(!visit.play_input){
                visit.play_input=1;
                if(!visit.live)fc_pad_begin_play();
            }
            actions=fc_pad_actions_for(FC_PAD_PLAY);
        }else if(pa_results_input())actions=fc_pad_actions_for(FC_PAD_RESULTS);
        if(actions){
            uint32_t first=pc_input_word(0);
            fc_set_u32(first,fc_get_u32(first)|actions);
        }
    }
    tape_publish();
    /* A Classic or narrow camera needs the auxiliary side packets only
       on the input that may open Pause. The replay viewer arms its own
       selected tick, independently of any recorded button presses. */
    if(!reader.file){
        uint32_t buttons=fc_get_u32(pc_input_word(0));
        if(fc_get_u8(PC_SPLIT))buttons|=fc_get_u32(pc_input_word(1));
        fc_scene_compare_arm(fc_get_u32(PC_PHASE)==FC_PHASE_PLAY && (buttons&FC_INPUT_ESCAPE));
    }
}
#endif
#endif
