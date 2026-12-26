/* Replace selected UI imports before the guest can create a virtual popup.
   Only dialog 166 still needs the old procedure (mission teardown). */
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_menu_layout.h"
#include "replay/replay_session.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "platform/game_window.h"
#include "audio/audio_device.h"
#include <SDL3/SDL.h>
#include "win32hle.h"
#include "frontend.h"
#include "core/live_report.h"
#include "gameplay/missions/mission_slots.h"
#include "rewrite_setup_layout.h"
#include "maps/custom.h"
#include "video/movie.h"
#include "profile.h"
#include "platform/display_mode.h"
#include "developer.h"
#include "rendering/scene.h"
#include "platform/window_mode.h"
#include "rendering/opengl/appearance.h"
#include "rendering/opengl/texture_mode.h"
#include "mainmenu.h"
#include "input/pad.h"
#include "key_guide.h"
#include "picture_choices.h"

static int automatic;
static int writable;
static fc_profile_store profile,development;
static int assisted,dev_store;
int fc_assisted_progress(void){return assisted;}
static const char *scales[]={"sharp","smooth","crt","nearest","integer"};

/* Both PA selectors read this fixed 3 x 5 table, independently of the
   three secret-item flags. Outside Custom only a fully unlocked developer
   setup may expose the two campaign-only choices. Keep saves unchanged. */
static void select_setup(int developer,const uint8_t *progress) {
    assisted=developer;
    int all=developer && fc_all_options_available(progress);
    MEM8(pc_pa_fusion_flag())=all;
    MEM8(pc_pa_plasma_flag())=all;
}

enum { PC_GEAR_COMMIT=0x40c2d0, PC_RESTORE_MENU=0x40c7b0 };

/* Custom temporarily borrows a PA slot. Keep the shared CW/PA record
   from entry for Save Game and restore it before the stock PA -> CW
   callback runs. It must survive menu redraws, teardown and retries. */
static struct {
    uint8_t progress[FC_PROFILE_PROGRESS_BYTES],fusion,plasma;
    uint32_t carry[FC_CARRY_COUNT],level,second_option;
    int assisted,valid;
} draft;
static const uint8_t *pre_custom_progress(const uint8_t *live){
    /* Audio is a preference shared across all three MAP choices. */
    draft.progress[FC_SAVE_EFFECTS]=live[FC_SAVE_EFFECTS];
    draft.progress[FC_SAVE_MUSIC]=live[FC_SAVE_MUSIC];
    return draft.progress;
}
static void restore_draft(int redraw){
    if(!draft.valid)return;
    uint32_t w=MEM32(PC_SESSION);
    uint8_t *p=hle_ptr(PC_PROGRESS);
    memcpy(p,pre_custom_progress(p),sizeof draft.progress);
    MEM8(pc_pa_fusion_flag())=draft.fusion;
    MEM8(pc_pa_plasma_flag())=draft.plasma;
    assisted=draft.assisted;
    for(unsigned i=0;i<FC_CARRY_COUNT;i++)MEM32(pc_session_carry(w,i))=draft.carry[i];
    MEM32(w+PC_SESSION_LEVEL)=draft.level;
    MEM32(w+PC_SESSION_OPTION_TWO)=draft.second_option;
    for(unsigned i=0;i<3;i++)MEM32(w+PC_SESSION_REWARDS+i*4)=p[FC_SAVE_REWARDS+i];
    draft.valid=0;
    fc_custom_leave();
    if(redraw)hle_call_guest(PC_RESTORE_MENU,0,NULL);
    fprintf(stderr,"custom restored pa=%u level=%u assisted=%d\n",p[FC_SAVE_PA],p[FC_SAVE_SELECTED+p[FC_SAVE_PA]]+1,assisted);
}
int fc_custom_cycle(void){
    if(fc_custom_active()){
        restore_draft(1);
        return 0;
    }
    if(MEM8(PC_SAVE_MODE))return 0;
    uint32_t w=MEM32(PC_SESSION);
    uint8_t *p=hle_ptr(PC_PROGRESS);
    /* Like the PC Save handler, collect the current selector positions.
       MAP may have reset them since the previous progress publication. */
    p[FC_SAVE_PLAYERS]=MEM32(PC_PLAYER_COUNT);
    for(uint32_t player=0;player<2;player++)hle_call_guest(PC_GEAR_COMMIT,1,&player);
    memcpy(draft.progress,p,sizeof draft.progress);
    draft.fusion=MEM8(pc_pa_fusion_flag());
    draft.plasma=MEM8(pc_pa_plasma_flag());
    draft.assisted=assisted;
    for(unsigned i=0;i<FC_CARRY_COUNT;i++)draft.carry[i]=MEM32(pc_session_carry(w,i));
    draft.level=MEM32(w+PC_SESSION_LEVEL);
    draft.second_option=MEM32(w+PC_SESSION_OPTION_TWO);
    draft.valid=1;
    fc_custom_enter();
    _Static_assert((int)FC_CUSTOM_SLOT<FC_ASSAULT_SLOTS,"Custom slot");
    fc_prepare_custom_slot(p,FC_CUSTOM_SLOT);
    MEM8(pc_pa_fusion_flag())=MEM8(pc_pa_plasma_flag())=1;
    assisted=0;
    hle_call_guest(PC_RESTORE_MENU,0,NULL);
    fc_custom_focus();
    fprintf(stderr,"custom entered players=%u\n",p[FC_SAVE_PLAYERS]);
    return 1;
}
int fc_custom_blocks_button(uint32_t address){
    if(!fc_custom_active())return 0;
    /* Stock PA map icons, movie and an unavailable Start. */
    return (address>=PC_MENU_PA_BUTTONS && address<=PC_MENU_PA_MOVIE) ||
           (address==PC_MENU_START_BUTTON && !fc_custom_count());
}
void fc_custom_result(void){
    if(!fc_custom_active() || MEM8(PC_SAVE_MODE) || MEM8(PC_SAVE_PA)!=FC_CUSTOM_SLOT)return;
    /* A PA win has already incremented the live Sky Captain level. Holding
       the selected difficulty here bypasses the stock progression branch
       and victory movies without touching the result or reload request. */
    uint32_t w=MEM32(PC_SESSION);
    if(w && MEM8(PC_SAVE_PLAYERS)==1){
        MEM32(w+PC_SESSION_LEVEL)=MEM8(PC_SAVE_SELECTED+FC_CUSTOM_SLOT);
        fprintf(stderr,"custom result level=%u\n",MEM32(w+PC_SESSION_LEVEL)+1);
    }
}

static int choose(fc_panel panel) {
    for(;;) {
        int action=fc_panel_show(&panel);
        if(action<FC_REVERSE) return action;
    }
}
/* Decode an accepted setting once. While the mouse is held, the wheel
 * or a navigation key can move focus away from the clicked row. */
static int setting_row(int action,int *direction){
    *direction=action/FC_REVERSE==1?-1:1;
    return action%FC_REVERSE;
}
static void notice(const char *title,const char *body){
    choose((fc_panel){title,body,1,0,{"OK"},0});
}
static const char *record_label(int policy){
    return policy==FC_RECORD_ASK?"ASK":policy==FC_RECORD_ALWAYS?"ALWAYS":"OFF";
}
static int record_step(int policy,int direction){
    /* The on-disk values predate Ask. Present Off, Ask, Always in order. */
    if(policy==FC_RECORD_ASK)return direction>0?FC_RECORD_ALWAYS:FC_RECORD_OFF;
    if(policy==FC_RECORD_ALWAYS)return direction>0?FC_RECORD_OFF:FC_RECORD_ASK;
    return direction>0?FC_RECORD_ASK:FC_RECORD_ALWAYS;
}
static int confirm_recording(int continuation){
    /* Only a manual start asks. Retries and the second half of LAX
       retain the answer, and replay tools keep their own input stream. */
    if(continuation || automatic || fc_record_policy()!=FC_RECORD_ASK)return 1;
    if(fc_custom_active() && MEM32(PC_PLAYER_COUNT)!=1){
        fc_record_answer(0);
        return 1;
    }
    int choice=choose((fc_panel){"RECORD THIS MATCH?",
        "SAVE INPUTS AND EVENTS FOR REPLAY.\nTHIS CHOICE INCLUDES AUTOMATIC RETRIES.",3,0,
        {"RECORD MATCH","PLAY WITHOUT RECORDING","BACK"},0});
    if(choice<0 || choice==2 || fc_window_close_requested())return 0;
    fc_record_answer(choice==0);
    return 1;
}
/* Cancel Start before leaving setup. A later guest open failure would
   also run the previous mission's result handler. */
int fc_mission_start_ok(int continuation){
    unsigned campaign=!!MEM8(PC_SAVE_MODE);
    const char *name=continuation?"Lax2":fc_slot_file(campaign,MEM8(PC_SAVE_PA+campaign));
    if(fc_custom_active() || fc_custom_digest(name)){
        const char *reason=campaign || continuation || MEM8(PC_SAVE_PA)!=FC_CUSTOM_SLOT?
            "INVALID CUSTOM SELECTION.":fc_custom_prepare();
        if(!reason){
            if(!confirm_recording(continuation)){fc_custom_release();return 0;}
            /* MODE updates the live player count first. The guest would
               publish it to the save block only after the archive opens. */
            if(fc_custom_active())MEM8(PC_SAVE_PLAYERS)=MEM32(PC_PLAYER_COUNT);
            return 1;
        }
        fprintf(stderr,"custom unavailable reason=%s\n",reason);
        if(!automatic){
            char body[160];
            snprintf(body,sizeof body,"%s\nCHOOSE REFRESH AND SELECT A PA MAP.",reason);
            notice("CUSTOM MISSION UNAVAILABLE",body);
        }
        return 0;
    }
    const char *problem=fc_mission_problem(name);
    if(!problem)return confirm_recording(continuation);
    fprintf(stderr,"mission unavailable file=missions/%s reason=%s\n",name?name:"unknown",problem);
    if(!automatic){
        char body[180];
        snprintf(body,sizeof body,"MISSIONS/%s\n%s\nCHOOSE ANOTHER MAP OR RESTORE THIS FILE.",
                 name?name:"?",problem);
        notice("MISSION UNAVAILABLE",body);
    }
    return 0;
}

static int help_page(int campaign,int video){
    const char *rules=campaign?
        "FOLLOW THE RADAR TO YOUR NEXT OBJECTIVE.\n"
        "COMPLETE THE MISSION TO UNLOCK THE NEXT AREA.\n"
        "SAVE AT THE MENU TO KEEP YOUR PROGRESS.\n"
        "LOAD A SAVE AND CHOOSE START TO CONTINUE.":
        "GET ONE TANK TO THE HEART OF THE ENEMY BASE TO WIN.\n"
        "CLEAR ITS PATH AND DEFEND YOUR OWN BASE.\n"
        "USE ACTION AT A PAD TO BUY UNITS.\n"
        "EACH SPECIAL COSTS 50 POINTS. ONE OF EACH AT A TIME.";
    char text[400];
    snprintf(text,sizeof text,"%s\n" FC_PANEL_HEADING "DEFAULT KEYS\n"
             "ARROWS  MOVE AND TURN     Q/W  STEP SIDEWAYS\n"
             "Z  FIRE     A  ACTION     SPACE  JUMP\n"
             "TAB  MAP     E  CAMERA     ESC  PAUSE",rules);
    fc_panel guide={campaign?"CRIME WAR":"PRECINCT ASSAULT",text,3,video?0:1,
        {video?"PLAY RULES VIDEO":"RULES VIDEO UNAVAILABLE","CHANGES FROM THE 1998 PC GAME","BACK"},video?0u:1u};
    for(;;){
        int action=choose(guide);
        if(action!=1)return action==0 && video;
        fc_panel_pc_guide();
        guide.focus=1;
    }
}

/* Help and PA Briefing request the same clip. Only the Help button
   opens the guide. Automatic clips and Briefing still play directly. */
static const char *help_movie,*movie_captures;
static int (*movie_input)(void);
void fc_help_requested(int campaign) {
    help_movie=campaign?"cwrules.mpg":"multibrf.mpg";
}
void fc_movie_request(unsigned path,unsigned file,unsigned x,unsigned y,unsigned w,unsigned h) {
    if(fc_watching())return;
    const char *name=hle_ptr(file);
    int help=!automatic && w==512 && h==288 && help_movie && name && !SDL_strcasecmp(name,help_movie);
    help_movie=NULL;
    /* A close during the logo queues WM_CLOSE. The guest can request the
       intro before the message pump gets a chance to dispatch it. */
    if(!name || fc_window_close_requested())return;
    char host[2048];
    int found=path && hle_host_path(hle_ptr(path),host,sizeof host);
    int campaign=help && !SDL_strcasecmp(name,"cwrules.mpg");
    if(help && found && !help_page(campaign,1))return;
    if(found && fc_movie_play(name,host,x,y,w,h,MEM32(0x4a1d38),movie_input,movie_captures))return;
    fprintf(stderr,"movie unavailable=%s reason=%s\n",name,found?"playback":"missing");
    /* Automatic logos and debriefs must never add a modal. */
    if(automatic || w!=512 || h!=288)return;
    if(help){
        fprintf(stderr,"help missing=%s guide=%s\n",name,campaign?"cw":"pa");
        help_page(campaign,0);
    }else{
        char body[180];
        snprintf(body,sizeof body,"%s %s\nCOPY THE ORIGINAL PC FILE TO THE MOVIES FOLDER.",
                 found?"CANNOT PLAY":"MISSING",name);
        notice("BRIEFING",body);
    }
}
static const char *pa_maps[]={"PROVING GROUND","URBAN JUNGLE","HOLLYWOOD KEYS","VENICE BEACH","LA CANTINA","BUG HUNT"};
static const char *cw_maps[]={"GRIFFITH PARK","ZUMA BEACH","LA BREA TAR PITS","VENICE BEACH","HELL'S GATE PRISON","STUDIO CITY","LAX SPACEPORT","LONG BEACH"};
const char *fc_district_label(int campaign,unsigned slot){
    if(campaign)return slot<FC_CAMPAIGN_SLOTS?cw_maps[slot]:"CRIME WAR";
    return slot<FC_ASSAULT_SLOTS?pa_maps[slot]:"PRECINCT ASSAULT";
}
static int appearance=FC_LOOK_CLASSIC,pad_requested;
/* Saved display settings and the current renderer can differ.
   The aspect ratio alone says nothing about HD availability. */
static int scene_height,scene_aspect,applied_height,applied_aspect;
static FcDisplayPixels game_view(int height,int aspect){
    return height?fc_hd_target(height,aspect):(FcDisplayPixels){640,480};
}
static int display_pending(int height,int aspect){
    /* Selecting Original after a failed HD launch keeps the running view. */
    if(!height)return applied_height && fc_scene_active();
    return height!=applied_height || aspect!=applied_aspect;
}
static fc_profile_status controller_status,upscaling_status;
static const char *const pad_buttons[]={
    [FC_PAD_A]="A",[FC_PAD_B]="B",[FC_PAD_X]="X",[FC_PAD_Y]="Y",
    [FC_PAD_LB]="LB",[FC_PAD_RB]="RB",[FC_PAD_LT]="LT",[FC_PAD_RT]="RT",
    [FC_PAD_BACK]="BACK",[FC_PAD_OLD_TILT]="R STICK L/R",
    [FC_PAD_L3]="L3 CLICK",[FC_PAD_R3]="R3 CLICK"
};
_Static_assert(SDL_arraysize(pad_buttons)==FC_PAD_CONTROLS,"missing control label");
static void controls_in_pause(void);
static void preferences(int paused);
static const fc_pad_layout layouts[]={FC_PAD_LAYOUT_DEFAULT,FC_PAD_LAYOUT_CLASSIC};
static int button_preset(const fc_pad_layout *layout){
    for(unsigned i=0;i<SDL_arraysize(layouts);i++)
        if(!memcmp(layout->binding,layouts[i].binding,sizeof layout->binding))return (int)i;
    return 2;
}
static const char *layout_name(const fc_pad_layout *layout){
    static const char *const names[]={"DEFAULT","CLASSIC","CUSTOM"};
    return names[button_preset(layout)];
}
static char mission[56];
int fc_appearance(void){return appearance;}
void fc_visit_label(unsigned difficulty){
    unsigned pa=MEM8(PC_SAVE_PA),cw=MEM8(PC_SAVE_CW);
    if(MEM8(PC_SAVE_MODE))
        snprintf(mission,sizeof mission,"CRIME WAR    %s",cw<FC_CAMPAIGN_SLOTS?cw_maps[cw]:"");
    else if(fc_custom_digest(fc_slot_file(0,pa))){
        const char *name=fc_custom_name(fc_custom_index());
        char short_name[32];
        if(name && strchr(name,'?')){
            snprintf(short_name,sizeof short_name,"MAP %d",fc_custom_index()+1);
            name=short_name;
        }
        if(MEM8(PC_SAVE_PLAYERS)==1)
            snprintf(mission,sizeof mission,"CUSTOM  %.22s  SKY CAPTAIN LEVEL %u",name?name:"",difficulty+1);
        else snprintf(mission,sizeof mission,"CUSTOM  %.32s  2 PLAYER",name?name:"");
    }else if(MEM8(PC_SAVE_PLAYERS)==2)
        snprintf(mission,sizeof mission,"%s    2 PLAYER",pa<FC_ASSAULT_SLOTS?pa_maps[pa]:"PRECINCT ASSAULT");
    else
        snprintf(mission,sizeof mission,"%s    SKY CAPTAIN LEVEL %u",pa<FC_ASSAULT_SLOTS?pa_maps[pa]:"PRECINCT ASSAULT",difficulty+1);
    /* A player filename can resemble an error or another log field. The
       visit already carries the digest needed for matching recordings. */
    if(fc_custom_digest(fc_slot_file(0,pa)))
        fprintf(stderr,"live label=CUSTOM selection=%d level=%u\n",fc_custom_index()+1,difficulty+1);
    else fprintf(stderr,"live label=%s\n",mission);
}
const char *fc_mission(void){return mission;}
static int controller_override(void){
    const char *force=SDL_getenv("OPENFC_CONTROLLER");
    return force && !strcmp(force,"1");
}
static int save_preferences(fc_profile_preferences edits){
    /* A player can change the other effects without touching upscaling.
     * If that changes the implicit default, preserve the visible choice
     * in the same transaction so the next launch keeps it. */
    if(edits.save_presentation && upscaling_status==FC_PROFILE_EMPTY &&
       edits.texture!=fc_look_default_texture(edits.look))
        edits.save_upscaling=1;
    /* Earlier versions stored an enabled keyboard adapter as just the
     * presentation bit. Pin a new installation's method when that bit
     * first gets written, even via the pause appearance comparison. */
    if(edits.save_presentation && !edits.save_controller &&
       controller_status==FC_PROFILE_EMPTY && (edits.pad || pad_requested)){
        edits.save_controller=1;
        edits.direct=fc_pad_direct();
        fc_pad_get_layout(&edits.layout);
    }
    fc_profile_status status=writable?fc_profile_write_preferences(&profile,edits):FC_PROFILE_IO;
    if(status!=FC_PROFILE_OK){
        fprintf(stderr,"preferences save failed reason=%s\n",fc_profile_status_string(status));
        notice("PREFERENCES",status==FC_PROFILE_PARTIAL || profile.unrecovered?
            "SOME FILES MAY HAVE CHANGED. ACTIVE SETTINGS UNCHANGED.\nCHECK THE PROFILE FOLDER. RETRY IN PREFERENCES.":
            "COULD NOT SAVE PREFERENCES. NO CHANGES APPLIED.\nCHECK THE PROFILE FOLDER AND RETRY.");
        return 0;
    }
    if(edits.save_controller)controller_status=FC_PROFILE_OK;
    if(edits.save_upscaling)upscaling_status=FC_PROFILE_OK;
    return 1;
}
static void apply_appearance(int value,int pad){
    if(pad_requested!=pad){
        pad_requested=pad;
        fc_pad_request(pad);
        /* A pad-only player can save a preference during a forced
         * launch. Keep the active connection until the next launch. */
        if((!controller_override() || !fc_pad_enabled()) && fc_pad_init(fc_game_window())<0)
            notice("CONTROLLER","UNAVAILABLE. CHECK THE CONTROLLER AND RETRY.");
    }
    appearance=value;
    fprintf(stderr,"appearance applied=%d controller=%d\n",value,pad);
}
/* Changing only a detail leaves the original look and controller records
 * untouched. Keep both values in the draft for a failed-write retry. */
static void edit_appearance(fc_profile_preferences *edits,int look,int pad){
    edits->pad=pad;
    edits->look=look&FC_LOOK_ALL;
    edits->details=fc_look_details(look);
    edits->visuals=look&FC_LOOK_EXTRAS;
    edits->save_presentation=((appearance^look)&FC_LOOK_ALL)!=0 || pad!=pad_requested;
    edits->save_details=fc_look_details(appearance^look)!=0;
    edits->save_visuals=((appearance^look)&FC_LOOK_EXTRAS)!=0;
}
static void save_comparison(int look,int texture){
    fc_profile_preferences edits={
        .save_upscaling=texture!=fc_scene_texture(),.texture=texture
    };
    edit_appearance(&edits,look,pad_requested);
    int changed=edits.save_presentation || edits.save_details || edits.save_visuals;
    if(!changed && !edits.save_upscaling)return;
    if(!save_preferences(edits))return;
    if(changed)apply_appearance(look,pad_requested);
    if(edits.save_upscaling)fc_scene_set_texture(texture);
}
static void compare_appearance(void){
    /* Only save after an actual preview. A blind preset switch here
       could discard the player's custom choices before the first HD frame. */
    const char *body,*reason;
    char pending[168];
    if(fc_scene_active() || fc_scene_can_switch()){
        int target=appearance,texture=fc_scene_texture();
        int keep=fc_panel_compare(&target,&texture);
        if(keep>0)save_comparison(target,texture);
        /* Preparing a different texture size for a picture may have
           replaced sheets. Restore the live set before resuming. */
        fc_scene_prepare_textures();
        if(keep>=0)return;
        reason="frame";
        body="THIS FRAME CANNOT BE PREVIEWED.\n"
             "RETURN TO GAMEPLAY AND PAUSE WITH THE MAP CLOSED.";
    }else if(!scene_height){
        reason="original";
        body="HD COMPARISON UNAVAILABLE AT THIS SETTING.\n"
             "SELECT 720P OR HIGHER IN DISPLAY AND RESTART.";
    }else if(display_pending(scene_height,scene_aspect)){
        reason="restart";
        snprintf(pending,sizeof pending,
            "RUNNING AT 480P  4:3 WITH CLASSIC SHADOWS.\n"
            "SAVED FOR NEXT LAUNCH    %s  %s\n"
            "QUIT THE GAME AND REOPEN TO COMPARE IN HD.",
            resolution[scene_height],aspect_name(scene_height,scene_aspect));
        body=pending;
    }else{
        reason="fallback";
        body=FC_PANEL_HEADING "HD UNAVAILABLE. RUNNING AT 480P WITH CLASSIC SHADOWS.\n"
             "CHECK GRAPHICS DRIVER SUPPORT AND RESTART.\n"
             "YOUR HD SETTINGS ARE STILL SAVED.";
    }
    fprintf(stderr,"appearance comparison unavailable reason=%s saved=%d aspect=%d look=%d\n",
            reason,scene_height,scene_aspect,appearance);
    choose((fc_panel){"COMPARE APPEARANCE",body,1,0,{"BACK TO PAUSE"},0});
}
static void assist_menu(int pa){
    static const struct assist_item {
        const char *name;
        unsigned action;
        int toggle;
    } player_tools[]={
        {"PROTECT PLAYER",FC_DEV_PROTECT,1},{"RESTORE HEALTH",FC_DEV_HEAL,0},
        {"REFILL AMMO",FC_DEV_AMMO,0},{"UNLIMITED AMMO",FC_DEV_UNLIMITED,1},
        {"BOOST WEAPONS",FC_DEV_BOOST,0}
    },pa_tools[]={
        {"ADD 100 POINTS",FC_DEV_POINTS,0},{"ADD 100 ENEMY POINTS",FC_DEV_ENEMY_POINTS,0},
        {"PROTECT OUR TANKS",FC_DEV_FRIENDLY,1},{"PROTECT ENEMY TANKS",FC_DEV_ENEMY,1}
    };
    const struct assist_item *items=pa?pa_tools:player_tools;
    int count=pa?SDL_arraysize(pa_tools):SDL_arraysize(player_tools);
    const char *message=fc_custom_active()?"CUSTOM MISSIONS DO NOT CHANGE SAVED PROGRESS.":
                                          "ASSISTS USE SEPARATE DEVELOPER SAVES.";
    fc_panel menu={pa?"PA TOOLS":"PLAYER TOOLS",NULL,count+1,0,{NULL},0};
    menu.labels[count]="BACK";
    for(;;){
        char labels[FC_MAX_ROWS][40],body[160];
        unsigned rounds[3];
        menu.body=message;
        if(!pa && fc_dev_boost_counts(rounds)){
            snprintf(body,sizeof body,"%s\nBOOST AMMO    GUN %u    HEAVY %u    SPECIAL %u",
                     message,rounds[0],rounds[1],rounds[2]);
            menu.body=body;
        }
        for(int i=0;i<count;i++){
            snprintf(labels[i],sizeof labels[i],"%s%s",items[i].name,
                     items[i].toggle ? (fc_dev_on(items[i].action)?"  ON":"  OFF") : "");
            menu.labels[i]=labels[i];
        }
        int which=choose(menu);
        if(which<0 || which>=count)return;
        unsigned action=items[which].action;
        menu.focus=which;
        if(!dev_store || !fc_assist_command(action)){
            message="UNAVAILABLE FOR THIS PLAYER OR MISSION.";
            continue;
        }
        assisted=1;
        message=action==FC_DEV_POINTS || action==FC_DEV_ENEMY_POINTS?"100 POINTS ADDED.":
                  action==FC_DEV_BOOST?"WEAPONS BOOSTED UNTIL BOOST AMMO RUNS OUT.":
                  action==FC_DEV_AMMO?"NORMAL AMMO REFILLED.":
                  action==FC_DEV_HEAL?"HEALTH RESTORED.":
                  fc_custom_active()?"ASSIST CHANGED FOR THIS MATCH.":"ASSIST CHANGED. DEVELOPER SAVES ACTIVE.";
    }
}
static void developer_tools(void){
    fc_panel menu={"DEVELOPER TOOLS","TOGGLES RESET WHEN YOU LEAVE THE MISSION.",5,0,
                   {"PLAYER TOOLS","PRECINCT ASSAULT TOOLS","ADD REPLAY BOOKMARK","CLEAR TOGGLES","BACK"},0};
    const char *hint="CHANGES APPLY TO THE NEXT MISSION OR RETRY.";
    if(fc_record_status()!=1)menu.body=hint;
    for(;;){
        int active=fc_record_status()==1;
        char record[40];
        menu.inactive=(MEM8(PC_SAVE_MODE)?2u:0);
        snprintf(record,sizeof record,"RECORD MATCHES    %s",record_label(fc_record_policy()));
        menu.labels[2]=active?"ADD REPLAY BOOKMARK":record;
        int choice=choose(menu);
        if(choice<0 || choice==4)return;
        menu.focus=choice;
        if(choice<2)assist_menu(choice);
        if(choice==2){
            if(active){
                fc_record_bookmark();
                menu.body=fc_record_status()==1?"BOOKMARK ADDED TO THIS RECORDING.":"RECORDING FAILED.";
            }else{
                int policy=record_step(fc_record_policy(),1);
                if(writable && fc_profile_recording(&profile,&policy,1)==FC_PROFILE_OK){
                    fc_record_configure(policy);
                    menu.body=hint;
                }
                else notice("RECORDING","CANNOT SAVE RECORDING PREFERENCE.");
            }
        }
        if(choice==3){
            fc_assist_command(FC_DEV_CLEAR);
            menu.body="TOGGLES OFF. GRANTED POINTS AND SUPPLIES REMAIN.";
        }
    }
}
int fc_leave_mission(void) {
    fc_panel_pause_begin();
    for(;;){
        int status=fc_record_status();
        const char *body=fc_custom_active() && MEM8(PC_SAVE_PLAYERS)!=1?"RECORDING REQUIRES ONE PLAYER.":
            status<0?"RECORDING STOPPED. CHECK FREE SPACE AND PERMISSIONS.":
            status?"RECORDING THIS MATCH. BOOKMARK IN DEVELOPER TOOLS.":
            fc_record_policy()==FC_RECORD_ASK?"NOT RECORDING THIS MATCH. ASK IS ON.":
            fc_record_policy()==FC_RECORD_ALWAYS?"RECORDING STARTS NEXT MISSION.":"RECORDING OFF. ENABLE IN DEVELOPER TOOLS.";
        char title[304],display[64]="",texture[64]="";
        if(display_pending(scene_height,scene_aspect)){
            int current=fc_scene_active()?applied_height:0;
            snprintf(display,sizeof display,"\n" FC_PANEL_HEADING "NOW  %s %s    RESTART FOR  %s %s",
                     current?resolution[current]:"480P",aspect_name(current,applied_aspect),
                     resolution[scene_height],aspect_name(scene_height,scene_aspect));
        }else if(scene_height && !fc_scene_active())
            snprintf(display,sizeof display,"\n" FC_PANEL_HEADING "HD UNAVAILABLE. RUNNING AT 480P.");
        int sticks=fc_pad_report_shortcut();
        const char *reports=fc_report_status(sticks,fc_pad_report_key()==SDL_SCANCODE_F9);
        if(fc_scene_active() && fc_scene_texture()!=FC_TEXTURE_ORIGINAL)
            snprintf(texture,sizeof texture,"\n" FC_PANEL_HEADING "TEXTURE UPSCALING    %s",
                     fc_panel_texture_name(fc_scene_texture()));
        snprintf(title,sizeof title,"%s\n%s\n%s%s%s",mission,body,reports,display,texture);
        int action=choose((fc_panel){"GAME PAUSED",title,6,0,
            {"RESUME","LEAVE MISSION","COMPARE APPEARANCE","CONTROLS","DEVELOPER TOOLS","PREFERENCES"},0});
        if(action==2)compare_appearance();
        else if(action==3)controls_in_pause();
        else if(action==4)developer_tools();
        else if(action==5)preferences(1);
        else {fc_panel_pause_end();return action==1;}
    }
}
static void message(void) {
    const char *title=ASTR(2)?ASTR(2):"";
    const char *body=ASTR(1)?ASTR(1):"";
    uint32_t buttons=A32(3)&15;
    fprintf(stderr,"[MessageBox] %s: %s\n",title,body);
    int is_new=!strcmp(title,"New Game");
    int is_quit=!strcmp(title,"Quit FutureCop");
    int value=1;
    if(automatic) {
        value=(buttons==4 || buttons==3)?(is_quit?6:7):(buttons?2:1);
    } else if(buttons==4 || buttons==3 || buttons==1 || buttons==5 || buttons==2) {
        const char *accept=is_new?"NEW GAME":is_quit?"QUIT":buttons==5?"RETRY":buttons==1?"OK":"YES";
        const char *text=is_new?"RESET SETUP? THEN CHOOSE START TO PLAY.":is_quit?"EXIT FUTURE COP?":body;
        int ok=choose((fc_panel){title,text,2,1,{accept,"CANCEL"},0})==0;
        if(buttons==4 || buttons==3) value=ok?6:7;
        else if(buttons==2) value=ok?4:3;
        else value=ok?(buttons==5?4:1):2;
    } else {
        notice(title,body);
    }
    if(is_new && value==6){restore_draft(0);select_setup(0,NULL);}
    fprintf(stderr,"message result=%d\n",value);
    RET(value,4);
}
static int scale_index(const char *scale) {
    for(int i=0;i<5;i++) if(!strcmp(scale,scales[i])) return i;
    return 0;
}
static int video_probe;
extern void (*fc_window_toggle)(void);
static void report_display(int saved,int index,int bars,int mode){
    fprintf(stderr,"display saved=%d fullscreen=%d scaling=%s bars=%d mode=%s\n",
            saved,mode==FC_FULLSCREEN,scales[index],bars,fc_window_name(mode));
    if(!saved && !automatic)notice("PREFERENCES","COULD NOT SAVE DISPLAY SETTINGS.");
}
static void remember(const char *scale,int bars,int fullscreen){
    if(fc_watching())return;
    (void)fullscreen;
    int index=scale_index(scale),mode=fc_window_mode();
    int saved=writable && fc_profile_write_display(&profile,mode,index,bars)==FC_PROFILE_OK;
    report_display(saved,index,bars,mode);
}
static void toggle_display(void){
    if(fc_watching())return;
    int bars;
    hle_screen_settings_hook=NULL;
    fc_window_shortcut();
    hle_screen_settings_hook=remember;
    const char *scale=hle_screen_settings(&bars,NULL);
    remember(scale,bars,0);
}
void fc_display_close(void){fc_panel_close();fc_window_close();}
static int speech_level=100,peak_limiter;
static void apply_mix(int speech,int limiter){
    speech_level=speech;
    peak_limiter=limiter;
    fc_audio_speech_level(speech);
    fc_audio_peak_control(limiter);
    fprintf(stderr,"mix settings speech=%d limiter=%d\n",speech,limiter);
}
static void restore_mix(void){
    int speech=100,limiter=0;
    if(writable)fc_profile_mix(&profile,&speech,&limiter,0);
    apply_mix(speech,limiter);
}
static fc_camera_options saved_camera[2];
static int same_cameras(const fc_camera_options a[2],const fc_camera_options b[2]){
    return fc_camera_equal(a[0],b[0]) && fc_camera_equal(a[1],b[1]);
}
static void apply_camera(const fc_camera_options players[2]){
    for(unsigned i=0;i<2;i++){
        saved_camera[i]=players[i];
        fc_camera_set(i,players[i]);
    }
}
static void restore_camera(void){
    fc_camera_options players[2]={fc_camera_defaults(),fc_camera_defaults()};
    fc_profile_status status=writable?fc_profile_camera(&profile,players,0):FC_PROFILE_EMPTY;
    if(status!=FC_PROFILE_OK && status!=FC_PROFILE_EMPTY)
        fprintf(stderr,"camera settings unreadable status=%d\n",status);
    apply_camera(players);
}
/* A camera button press only updates live state. At visit close write
   changed remembered views together, preserving every other saved choice.
   Never turn this automatic write into a repair of missing, damaged or
   externally changed preferences. An unsuccessful write stays pending. */
void fc_frontend_flush_camera(void){
    if(!writable || fc_watching())return;
    fc_profile_preferences edits={.camera={saved_camera[0],saved_camera[1]}};
    for(unsigned i=0;i<2;i++){
        fc_camera_options live=fc_camera_get(i);
        if(saved_camera[i].start==FC_CAMERA_REMEMBER && live.start==FC_CAMERA_REMEMBER &&
           live.last!=saved_camera[i].last){
            edits.camera[i].last=live.last;
            edits.save_camera=1;
        }
    }
    if(!edits.save_camera)return;
    fc_camera_options disk[2];
    if(fc_profile_camera(&profile,disk,0)!=FC_PROFILE_OK || !same_cameras(saved_camera,disk)){
        fprintf(stderr,"camera memory skipped, profile unavailable or changed\n");
        return;
    }
    fc_profile_status status=fc_profile_write_preferences(&profile,edits);
    if(status!=FC_PROFILE_OK){
        fprintf(stderr,"camera memory save failed reason=%s\n",fc_profile_status_string(status));
        return;
    }
    memcpy(saved_camera,edits.camera,sizeof saved_camera);
    fprintf(stderr,"camera memory saved p1=%u p2=%u\n",saved_camera[0].last,saved_camera[1].last);
}
void fc_display_restore(void) {
    int fs=0,s=0,bars=1;
    int effects,music;
    restore_mix();
    if(writable && fc_profile_read_audio(&profile,&effects,&music)==FC_PROFILE_OK) {
        const char *path="SOFTWARE\\Electronic Arts\\Future Cop\\Settings";
        hle_reg_set_dword(0x80000002,path,"SfxVolume",effects);
        hle_reg_set_dword(0x80000002,path,"MusicVolume",music);
        fprintf(stderr,"audio restored effects=%d music=%d\n",effects,music);
    }
    if(writable && fc_profile_read_display(&profile,&fs,&s,&bars)==FC_PROFILE_OK) {
        hle_screen_scale(scales[s]);
        hle_screen_bars(bars);
        fprintf(stderr,"display restored fullscreen=%d scaling=%s bars=%d mode=%s\n",
                fs==FC_FULLSCREEN,scales[s],bars,fc_window_name(fs));
    }
    fc_window_init(writable && !video_probe?&profile:NULL,fs,applied_height,applied_aspect);
    if(fc_watching())fc_window_read_only();
    fc_window_toggle=toggle_display;
    hle_screen_settings_hook=remember;
}
/* Linked recordings compare the complete progress record on every retry.
 * A pause edit is local to the player. Update the mixer now, and publish
 * the two progress bytes only on returning to the main menu. */
static struct { int pending,effects,music; } pause_volume;
void fc_preferences_return_to_menu(void){
    if(!pause_volume.pending)return;
    MEM8(PC_SAVE_EFFECTS)=pause_volume.effects;
    MEM8(PC_SAVE_MUSIC)=pause_volume.music;
    pause_volume.pending=0;
}
static void audio_apply(uint32_t effects,uint32_t music,int paused){
    pause_volume.effects=effects;
    pause_volume.music=music;
    pause_volume.pending=1;
    if(!paused)fc_preferences_return_to_menu();
    hle_call_guest(0x4329f0,1,&effects);
    hle_call_guest(0x432a20,1,&music);
    fprintf(stderr,"audio applied effects=%u music=%u\n",MEM32(0x4a1d30),MEM32(0x4a1d34));
}
static int volume_percent(int value){
    return (value*100+63)/127;
}
static int volume_at_step(int step,int original){
    /* Two levels can display the same percentage. Returning to the
       original setting should keep its exact level, including 63 at 50%. */
    if(volume_percent(original)==step*5)return original;
    return (step*127+10)/20;
}
void fc_video_start(int probe,const char *logs){
    video_probe=probe;
    if(writable)fc_profile_scene(&profile,&scene_height,&scene_aspect,0);
    fc_profile_status prior=writable?fc_profile_presentation(&profile,&appearance,&pad_requested,0):FC_PROFILE_IO;
    int details=0;
    fc_profile_status saved=writable?fc_profile_details(&profile,&details,0):FC_PROFILE_EMPTY;
    if(saved!=FC_PROFILE_OK && saved!=FC_PROFILE_EMPTY)
        fprintf(stderr,"HD details unreadable status=%d\n",saved);
    int visuals=0;
    saved=writable?fc_profile_visuals(&profile,&visuals,0):FC_PROFILE_EMPTY;
    if(saved!=FC_PROFILE_OK && saved!=FC_PROFILE_EMPTY)
        fprintf(stderr,"Visual options unreadable status=%d\n",saved);
    appearance=(appearance&FC_LOOK_ALL)|details|visuals;
    if(probe && getenv("FC_LOOK_TEST")){
        int n=atoi(getenv("FC_LOOK_TEST"));
        if(fc_valid_visuals((uint32_t)n&~(FC_LOOK_ALL|FC_LOOK_DETAIL_MASK)))appearance=n;
    }
    int texture=FC_TEXTURE_ORIGINAL;
    upscaling_status=writable?fc_profile_upscaling(&profile,&texture,0):FC_PROFILE_EMPTY;
    if(upscaling_status==FC_PROFILE_EMPTY)texture=fc_look_default_texture(appearance);
    else if(upscaling_status!=FC_PROFILE_OK)
        fprintf(stderr,"texture upscaling unreadable status=%d\n",upscaling_status);
    fc_scene_set_texture(texture);
    /* A saved Off stays off. An enabled pre-Direct profile with no
     * controller record still sends the original fixed keys. A fresh
     * game, or enabling a pad for the first time, uses mixed input. */
    int interactive=!automatic || fc_watching();
    int direct=interactive && !(prior==FC_PROFILE_OK && pad_requested);
    const char *force=SDL_getenv("OPENFC_CONTROLLER");
    if(interactive && prior==FC_PROFILE_EMPTY && (!force || strcmp(force,"0")))pad_requested=1;
    fc_pad_layout layout=FC_PAD_LAYOUT_DEFAULT;
    controller_status=writable?fc_profile_controller(&profile,&direct,&layout,0):FC_PROFILE_IO;
    if(controller_status!=FC_PROFILE_OK && controller_status!=FC_PROFILE_EMPTY)
        fprintf(stderr,"controller settings unreadable status=%d\n",controller_status);
    fc_pad_set_layout(&layout);
    fc_pad_configure(direct,FC_PAD_AUTO);
    fprintf(stderr,"appearance loaded=%d controller=%d\n",appearance,pad_requested);
    if(direct)fprintf(stderr,"controller input=direct device=auto deadzone=%u buttons=%s sticks=%u,%u\n",
                      layout.deadzone,layout_name(&layout),layout.left_stick,layout.right_stick);
    else if(pad_requested || controller_override())
        fprintf(stderr,"controller input=keyboard device=auto deadzone=25 buttons=FIXED-KEYS\n");
    fc_pad_request(pad_requested);
    applied_height=scene_height;
    applied_aspect=scene_aspect;
    fc_scene_request(scene_height,scene_aspect,probe,logs);
}
/* Pages share a draft. Only the Preferences screen can commit it. */
typedef struct {
    int mode,scale,bars,height,aspect;
    int look,texture,pad,record,effects,music;
    int direct;
    SDL_JoystickID device;
    fc_pad_layout layout;
    int speech,limiter;
    fc_camera_options camera[2];
} options;
/* Restore only the editable draft. Window placement, keyboard files,
   save slots and existing recordings do not belong to Preferences. */
static options preference_defaults(void){
    return (options){.mode=FC_WINDOWED,.bars=1,.look=FC_LOOK_CLASSIC,
                     .texture=FC_TEXTURE_ORIGINAL,.pad=1,.direct=1,.device=FC_PAD_AUTO,
                     .layout=FC_PAD_LAYOUT_DEFAULT,.record=FC_RECORD_OFF,.effects=63,.music=63,.speech=100,
                     .camera={fc_camera_defaults(),fc_camera_defaults()}};
}
static int changed(const options *a,const options *b){
    return a->mode!=b->mode || a->scale!=b->scale || a->bars!=b->bars ||
           a->height!=b->height || a->aspect!=b->aspect || a->look!=b->look || a->texture!=b->texture ||
           a->pad!=b->pad || a->direct!=b->direct || !fc_pad_same_layout(&a->layout,&b->layout) ||
           (a->device!=b->device && (b->pad || controller_override())) || a->record!=b->record ||
           a->effects!=b->effects || a->music!=b->music ||
           a->speech!=b->speech || a->limiter!=b->limiter || !same_cameras(a->camera,b->camera);
}
static int restart(const options *o){
    /* A draft can apply live. A saved but refused target still needs a restart. */
    if((o->height!=scene_height || o->aspect!=scene_aspect) && fc_scene_can_switch())return 0;
    return display_pending(o->height,o->aspect);
}
static void display_restart_notice(const options *o){
    int current=fc_scene_active()?applied_height:0;
    char details[168],stay[40];
    snprintf(details,sizeof details,
        "SAVED FOR NEXT LAUNCH    %s  %s\n"
        "QUIT THE GAME AND OPEN IT AGAIN TO APPLY.\n%s",
        resolution[o->height],aspect_name(o->height,o->aspect),
        !o->height?"480P USES CLASSIC SHADOWS AND ORIGINAL TEXTURES.":
        !current?"480P KEEPS CLASSIC SHADOWS UNTIL YOU RESTART.":
        "STARTING A MISSION WILL KEEP THE CURRENT VIEW.");
    snprintf(stay,sizeof stay,"CONTINUE AT %s  %s",current?resolution[current]:"480P",aspect_name(current,applied_aspect));
    fprintf(stderr,"display restart required active=%d saved=%d aspect=%d\n",current,o->height,o->aspect);
    choose((fc_panel){"RESTART REQUIRED",details,1,0,{stay},0});
}
static int save_options(const options *o,const options *initial,int reset,int paused){
    int enabling_aa=(o->look&FC_LOOK_AA) && !(appearance&FC_LOOK_AA);
    fc_pad_layout saved;
    fc_pad_get_layout(&saved);
    fc_profile_preferences edits={
        .save_scene=!paused && (o->height!=scene_height || o->aspect!=scene_aspect),
        .height=o->height,.aspect=o->aspect,
        .save_recording=!paused && o->record!=fc_record_policy(),.record=o->record,
        .save_audio=o->effects!=initial->effects || o->music!=initial->music,
        .effects=o->effects,.music=o->music,
        .save_mix=o->speech!=speech_level || o->limiter!=peak_limiter,
        .speech=o->speech,.limiter=o->limiter,
        .save_camera=!same_cameras(initial->camera,o->camera),.camera={o->camera[0],o->camera[1]},
        .save_controller=o->direct!=fc_pad_direct() || !fc_pad_same_layout(&saved,&o->layout),
        .direct=o->direct,.layout=o->layout,
        .save_upscaling=o->texture!=fc_scene_texture(),.texture=o->texture,
        .save_display=!paused || o->scale!=initial->scale || o->bars!=initial->bars,
        .mode=o->mode,.scale=o->scale,.bars=o->bars
    };
    edit_appearance(&edits,o->look,o->pad);
    fc_profile_preferences writes=edits;
    if(reset){
        /* Replace even values which fell back to defaults on read.
           A failed or discarded draft leaves all live settings alone. */
        writes.save_scene=writes.save_recording=writes.save_audio=writes.save_mix=1;
        writes.save_presentation=writes.save_controller=writes.save_upscaling=writes.save_details=1;
        writes.save_visuals=writes.save_camera=1;
    }
    fc_profile_retry_preferences(&profile,&writes);
    if(paused){
        /* These drafts describe the retained frame and current recording.
           A failed save from setup can still have different values. */
        writes.save_scene=writes.save_recording=0;
        writes.save_display=edits.save_display;
    }
    if(!save_preferences(writes))return 0;
    if(writes.save_camera)apply_camera(o->camera);
    if(edits.save_scene){
        scene_height=o->height;scene_aspect=o->aspect;
        fprintf(stderr,"scene saved height=%d aspect=%d\n",scene_height,scene_aspect);
        if(fc_scene_change(scene_height,scene_aspect)){
            applied_height=scene_height;
            applied_aspect=scene_aspect;
            if(!scene_height)fc_window_keep_for_original();
        }
    }
    if(edits.save_recording)fc_record_configure(o->record);
    if(edits.save_audio)audio_apply(o->effects,o->music,paused);
    if(edits.save_mix)apply_mix(o->speech,o->limiter);
    if(edits.save_presentation || edits.save_details || edits.save_visuals)apply_appearance(o->look,o->pad);
    if(edits.save_upscaling)fc_scene_set_texture(o->texture);
    if(paused && (edits.save_upscaling || o->look!=initial->look))fc_scene_prepare_textures();
    /* With input disabled the last SDL reference can expire at panel exit. */
    SDL_JoystickID device=fc_pad_enabled()?o->device:FC_PAD_AUTO;
    if(o->direct!=fc_pad_direct() || device!=fc_pad_choice() || !fc_pad_same_layout(&saved,&o->layout)){
        fc_pad_set_layout(&o->layout);
        fc_pad_configure(o->direct,device);
        fprintf(stderr,"controller input=%s device=%s deadzone=%u buttons=%s sticks=%u,%u\n",o->direct?"direct":"keyboard",
                device==FC_PAD_AUTO?"auto":"session",o->layout.deadzone,
                o->direct?layout_name(&o->layout):"FIXED-KEYS",o->layout.left_stick,o->layout.right_stick);
    }
    if(edits.save_display){
        report_display(1,o->scale,o->bars,o->mode);
        hle_screen_scale(scales[o->scale]);
        hle_screen_bars(o->bars);
    }
    if(paused)return 1;
    hle_screen_settings_hook=NULL;
    fc_window_set(o->mode,o->height,o->aspect);
    hle_screen_settings_hook=remember;
    if(restart(o))display_restart_notice(o);
    else if(!o->height && enabling_aa)
        notice("MSAA NEEDS HD",fc_scene_can_switch()?
            "480P DOES NOT SUPPORT MSAA.\nCHOOSE 720P OR HIGHER IN DISPLAY AND SAVE.":
            "480P DOES NOT SUPPORT MSAA.\nCHOOSE 720P OR HIGHER IN DISPLAY AND RESTART.");
    else if(enabling_aa && !fc_scene_active())
        notice("MSAA UNAVAILABLE","HD UNAVAILABLE. RUNNING AT 480P.\nMSAA AND HD EFFECTS ARE INACTIVE.");
    return 1;
}

typedef struct {
    SDL_JoystickID id;
    int available,enabled,direct,testing,start_held,deadzone;
    const fc_pad_layout *layout;
    fc_pad_meter meter;
    fc_pad_info info;
    char device[48],body[240],options[220];
} pad_draft;
static void preview_label(char line[56],const char *name){
    if(!name)return;
    if(strlen(line)+strlen(name)+2>=56)return;
    strcat(line,"  ");
    strcat(line,name);
}
static int live_auto(const pad_draft *d){
    return d->id==FC_PAD_AUTO && (d->enabled || controller_override()) &&
           fc_pad_enabled() && fc_pad_choice()==FC_PAD_AUTO;
}
static fc_control_view controller_view(fc_controls_page page,const pad_draft *d){
    return (fc_control_view){.page=page,.direct=d->direct,.layout=d->layout,.info=&d->info,
            .follow_auto=live_auto(d)};
}
static int refresh_controls(void *context){
    pad_draft *d=context;
    fc_pad_info info;
    fc_pad_monitor(d->id,d->deadzone,d->direct?d->layout->right_stick:FC_STICK_OFF,d->testing?&d->meter:NULL,&info);
    if(d->testing){
        if(info.instance!=d->info.instance){
            /* Closing on unplug is intentional. A deliberate switch with
             * both devices still present can keep the live meter open. */
            if(d->info.connected){
                SDL_Gamepad *old=SDL_GetGamepadFromID(d->info.instance);
                if(!old || !SDL_GamepadConnected(old))return -1;
            }
        }else if(info.start_held && !d->start_held){
            fc_panel_click();
            return -1;
        }
        d->start_held=info.start_held;
    }
    char name[70];
    if(!d->available)strcpy(name,"CONTROLLER SEARCH UNAVAILABLE");
    else if(info.connected && info.count==1)snprintf(name,sizeof name,"%s",info.name);
    else if(info.connected)snprintf(name,sizeof name,"PAD %d OF %d   %s",info.ordinal,info.count,info.name);
    else if(d->id==FC_PAD_AUTO)strcpy(name,"NO GAMEPAD DETECTED");
    else strcpy(name,"PAD DISCONNECTED");
    if(d->id==FC_PAD_AUTO)strcpy(d->device,"AUTO");
    else if(!info.connected)strcpy(d->device,"OFFLINE");
    else snprintf(d->device,sizeof d->device,"PAD %d",info.ordinal);
    char body[sizeof d->body];
    const char *status=d->testing?(d->direct?layout_name(d->layout):"LEGACY KEYS"):
        controller_override() && !d->enabled?"ON FOR THIS SESSION":
        !d->enabled?"KEYBOARD ONLY":!d->direct?"PAD SENDS KEYS":
        info.connected?"GAMEPAD AND KEYBOARD":"KEYBOARD ACTIVE";
    snprintf(body,sizeof body,"%.48s    /    %s",name,status);
    int update=strcmp(d->body,body) || info.instance!=d->info.instance ||
        (d->testing && (info.held!=d->info.held || info.buttons!=d->info.buttons ||
            info.stick_active!=d->info.stick_active ||
            info.right_stick_active!=d->info.right_stick_active ||
            memcmp(info.percent,d->info.percent,sizeof info.percent) || strcmp(info.input,d->info.input)));
    d->info=info;
    strcpy(d->body,body);
    snprintf(d->options,sizeof d->options,"%.55s\n%s\n%s",name,
        !info.connected?"CONNECT A PAD OR USE A STEAM GAMEPAD LAYOUT.":
        d->id!=FC_PAD_AUTO?"DEVICE CHOICE LASTS UNTIL QUIT.":
        live_auto(d)?"AUTO FOLLOWS THE PAD YOU USE.":
        d->enabled?"SAVE CHANGES TO USE AUTO.":"TURN GAMEPAD ON TO USE AUTO.",
        d->direct?"KEYBOARD AND GAMEPAD WORK TOGETHER.":
                  "LEGACY MODE SENDS FIXED KEYS VIA CONTROLS.TXT.");
    return update;
}
static void test_controller(pad_draft *d){
    if(!d->available || (!d->info.connected && d->id!=FC_PAD_AUTO)){
        notice("TEST GAMEPAD","CONNECT A PAD OR CHOOSE AUTO IN GAMEPAD OPTIONS.");return;
    }
    pad_draft trial=*d;
    trial.testing=1;
    trial.start_held=d->info.start_held;
    if(refresh_controls(&trial)<0)return;
    fc_control_view view=controller_view(FC_CONTROLS_TEST,&trial);
    fc_panel test={"TEST GAMEPAD",trial.body,1,0,{"BACK TO CONTROLS"},0};
    fc_panel_controls(&test,&view,refresh_controls,&trial);
}
static fc_key_binding gameplay_key(unsigned player,unsigned index){
    uint32_t row=0x511c20+128*player+8*index;
    return (fc_key_binding){MEM32(row),MEM32(row+4)};
}
int fc_gameplay_uses_f8(int split){
    for(unsigned p=0;p<(split?2u:1u);p++)for(unsigned i=0;i<FC_KEY_ROWS;i++){
        fc_key_binding key=gameplay_key(p,i);
        if(!key.type && key.code==0x77)return 1;
    }
    return 0;
}
static void keyboard_guide(int split){
    /* Read the same live tables the game polls. MODE updates the setup
       selector before publishing the save byte used by a running mission. */
    unsigned players=split?2:1;
    fc_key_binding keys[2][FC_KEY_ROWS];
    for(unsigned player=0;player<players;player++)for(unsigned i=0;i<FC_KEY_ROWS;i++)
        keys[player][i]=gameplay_key(player,i);
    fc_key_guide guide;
    unsigned shared=fc_key_guide_fill(&guide,players,keys);
    if(video_probe){
        fprintf(stderr,"keyboard guide forward=%s turn-left=%s action=%s map=%s players=%u shared=%u",
                guide.name[0][0],guide.name[0][3],guide.name[0][5],guide.name[0][8],players,shared);
        if(split)fprintf(stderr," p2-forward=%s p2-gun=%s p2-target=%s",
                         guide.name[1][0],guide.name[1][4],guide.name[1][13]);
        fputc('\n',stderr);
    }
    char caption[96];
#if FC_KEY_IMPORT
    fc_key_caption(caption,players,fc_key_sources);
#else
    fc_key_caption(caption,players,NULL);
#endif
    fc_control_view view={.page=FC_CONTROLS_KEYBOARD,.keyboard=&guide,.report_f9=fc_gameplay_uses_f8(split)};
    fc_panel p={"KEYBOARD",caption,1,0,{"BACK TO CONTROLS"},0};
    fc_panel_controls(&p,&view,NULL,NULL);
}
static void controls_in_pause(void){
    fc_pad_layout layout;
    fc_pad_get_layout(&layout);
    pad_draft pad={.direct=fc_pad_direct(),.layout=&layout};
    fc_control_view view=controller_view(FC_CONTROLS_PAUSE,&pad);
    view.report_shortcut=fc_pad_report_shortcut();
    view.report_f9=fc_pad_report_key()==SDL_SCANCODE_F9;
    char body[80];
    snprintf(body,sizeof body,"KEYBOARD ACTIVE    /    GAMEPAD %s",
             !fc_pad_enabled()?"OFF":pad.direct?layout_name(&layout):"LEGACY KEYS");
    fc_panel guide={"CONTROLS",body,2,0,{"KEYBOARD","BACK TO PAUSE"},0};
    while(fc_panel_controls(&guide,&view,NULL,NULL)==0)keyboard_guide(MEM8(PC_SAVE_PLAYERS)==2);
}
static void choose_pad_preset(fc_pad_layout *layout){
    fc_panel menu={"BUTTON PRESET","PREVIEW THE BUTTONS BEFORE CHOOSING A LAYOUT.",
                   3,button_preset(layout),{"DEFAULT","CLASSIC","KEEP CURRENT BUTTONS"},0};
    pad_draft d={.direct=1,.layout=layout};
    fc_control_view view=controller_view(FC_CONTROLS_PRESET,&d);
    int preset=fc_panel_controls(&menu,&view,NULL,NULL);
    if(preset==0 || preset==1)
        memcpy(layout->binding,layouts[preset].binding,sizeof layout->binding);
}
static const char *binding_label(const fc_pad_layout *layout,int action){
    int control=fc_pad_control(layout,action);
    return control<0?"UNMAPPED":pad_buttons[control];
}
static void edit_pad_buttons(fc_pad_layout *layout,SDL_JoystickID device){
    int first=-1,focus=0;
    char result[56]="";
    for(;;){
        fc_pad_info info;
        fc_pad_preview(device,layout->deadzone,&info);
        const char *hint=result[0]?result:"SELECT AN ACTION TO ASSIGN A BUTTON. SET DIRECTIONS IN STICK MOVEMENT.";
        char prompt[96];
        if(first>=0){
            if(!info.connected)hint="PICK A SECOND ROW TO SWAP BUTTONS. ESC CANCELS.";
            else if(info.count==1)hint="PRESS A BUTTON, CLICK A STICK OR CHOOSE A ROW TO SWAP.";
            else{
                snprintf(prompt,sizeof prompt,"PAD %d   %.30s   /   PRESS A BUTTON OR PICK A ROW TO SWAP.",
                         info.ordinal,info.name);
                hint=prompt;
            }
        }else if(!result[0] && info.count>1 && device==FC_PAD_AUTO &&
                 fc_pad_enabled() && fc_pad_choice()==FC_PAD_AUTO){
            hint="USE THE D-PAD TO SWITCH PADS. SELECT AN ACTION TO ASSIGN A BUTTON.";
        }
        char labels[FC_PAD_ACTIONS][36];
        fc_panel p={"REMAP BUTTONS",hint,FC_REMAP_ITEMS,focus,{0},0};
        fc_control_view view={.page=FC_CONTROLS_REMAP,.listening=first>=0};
        for(int i=0;i<FC_PAD_ACTIONS;i++){
            snprintf(labels[i],sizeof labels[i],"%c %-13s     %-11s",first==i?'>':' ',
                     fc_pad_action_name(i),binding_label(layout,i));
            p.labels[i]=labels[i];
            p.labels[FC_UNMAP+i]="UNMAP";
            if(fc_pad_control(layout,i)<0 || (first>=0 && first!=i))p.inactive|=1u<<(FC_UNMAP+i);
        }
        p.labels[FC_REMAP_BACK]=first<0?"BACK TO CONTROLS":"CANCEL";
        int next=first>=0 && info.connected?fc_panel_bind_input(&p,&view,info.instance):
                                           fc_panel_controls(&p,&view,NULL,NULL);
        if(next==FC_BACK || next==FC_REMAP_BACK){
            if(first<0)return;
            first=-1;result[0]=0;continue;
        }
        if(next>=FC_UNMAP && next<FC_REMAP_ITEMS){
            focus=next-FC_UNMAP;
            if(!fc_pad_unbind(layout,focus))return;
            snprintf(result,sizeof result,"%s  UNMAPPED",fc_pad_action_name(focus));
            fprintf(stderr,"controller draft action=%d control=none via=unmap\n",focus);
            first=-1;
            continue;
        }
        if(first<0){focus=first=next;continue;}
        int other;
        if(next>=FC_BUTTON){
            int control=next-FC_BUTTON;
            if(control>=FC_PAD_CONTROLS)return;
            other=layout->binding[control];
            if(!fc_pad_bind(layout,first,control))return;
        }else{
            other=next;
            if(!fc_pad_swap_actions(layout,first,other))return;
        }
        int control=fc_pad_control(layout,first);
        snprintf(result,sizeof result,"%s  %s",fc_pad_action_name(first),binding_label(layout,first));
        if(other!=FC_PAD_UNUSED && other!=first){
            preview_label(result,"/");
            preview_label(result,fc_pad_action_name(other));
            preview_label(result,binding_label(layout,other));
        }else if(other==FC_PAD_UNUSED && (control==FC_PAD_L3 || control==FC_PAD_R3)){
            preview_label(result,fc_gameplay_uses_f8(MEM32(PC_PLAYER_COUNT)==2)?
                          "/ F9 FOR FRAME REPORTS":"/ F8 FOR FRAME REPORTS");
        }
        fprintf(stderr,"controller draft action=%d control=%d via=%s\n",
                first,control,next>=FC_BUTTON?"press":"swap");
        first=-1;
    }
}
static pad_draft controller_info(const options *o){
    pad_draft d={.id=o->device,.available=fc_pad_scan_begin(),
                 .enabled=o->pad,.direct=o->direct,.layout=&o->layout,
                 .deadzone=o->direct?o->layout.deadzone:25};
    refresh_controls(&d);
    return d;
}
static void stick_movement(fc_pad_layout *layout){
    int focus=0;
    fc_control_view view={.page=FC_CONTROLS_STICKS,.direct=1,.layout=layout};
    for(;;){
        unsigned old=layout->binding[FC_PAD_OLD_TILT];
        fc_panel menu={"STICK MOVEMENT","SET EACH STICK FOR PLAY. CHANGE L3 AND R3 CLICKS IN REMAP BUTTONS.",
                       3,focus,{fc_stick_name(layout->left_stick),
                         old==FC_PAD_UNUSED?fc_stick_name(layout->right_stick):fc_pad_action_name(old),
                         "BACK TO CONTROLS"},0};
        int next=fc_panel_controls(&menu,&view,NULL,NULL);
        if(next==FC_BACK || next==2)return;
        int dir;
        focus=setting_row(next,&dir);
        if(focus==1 && old!=FC_PAD_UNUSED){
            char prompt[128];
            snprintf(prompt,sizeof prompt,"LEFT AND RIGHT BOTH TRIGGER %s.\nCLEAR THAT BINDING TO CHANGE MOVEMENT?",
                     fc_pad_action_name(old));
            if(choose((fc_panel){"REPLACE STICK TILT?",prompt,2,1,{"CLEAR TILT","CANCEL"},0})!=0)continue;
            layout->binding[FC_PAD_OLD_TILT]=FC_PAD_UNUSED;
        }
        uint8_t *role=focus?&layout->right_stick:&layout->left_stick;
        *role=(*role+FC_STICK_ROLES+dir)%FC_STICK_ROLES;
    }
}
static void gamepad_options(options *o){
    int focus=0;
    for(;;){
        pad_draft d=controller_info(o);
        char deadzone[44];
        snprintf(deadzone,sizeof deadzone,"%u%%",o->layout.deadzone);
        fc_panel menu={"GAMEPAD OPTIONS",d.options,5,focus,
            {"DEVICE","STICK DEAD ZONE","LEGACY KEYS",
             "RESET LAYOUT","BACK TO CONTROLS"},o->direct?0:1u<<1};
        /* Reserve room for PAD and a positive device number during hotplug. */
        fc_panel_values values={.cells=sizeof "PAD 2147483647"-1,.row={d.device,deadzone,o->direct?"OFF":"ON"}};
        int next=fc_panel_settings(&menu,&values,refresh_controls,&d);
        if(next==FC_BACK || next==4)return;
        int dir;
        focus=setting_row(next,&dir);
        if(focus==0)o->device=fc_pad_cycle(o->device,dir);
        if(focus==1){
            int n=o->layout.deadzone+dir*5;
            o->layout.deadzone=n>40?10:n<10?40:n;
        }
        if(focus==2)o->direct=!o->direct;
        if(next==3 && choose((fc_panel){"RESET LAYOUT",
                "RESTORE DEFAULT BUTTONS, STICK MOVEMENT\nAND THE 25% DEAD ZONE?",
                2,1,{"RESET","CANCEL"},0})==0){
            fc_pad_defaults(&o->layout);
            o->direct=1;
        }
    }
}
static void controller_settings(options *o){
    int focus=0;
    for(;;){
        pad_draft d=controller_info(o);
        char preset[40];
        snprintf(preset,sizeof preset,"BUTTONS   %s",o->direct?layout_name(&o->layout):"LEGACY KEYS");
        fc_panel menu={"CONTROLS",d.body,8,focus,
             {controller_override()?(o->pad?"GAMEPAD DEFAULT   ON":"GAMEPAD DEFAULT   OFF"):
                  (o->pad?"GAMEPAD   ON":"GAMEPAD   OFF"),
              preset,"REMAP BUTTONS","TEST GAMEPAD","STICK MOVEMENT","GAMEPAD OPTIONS",
              "KEYBOARD","BACK TO PREFERENCES"},0};
        fc_control_view view=controller_view(FC_CONTROLS_HOME,&d);
        int choice=fc_panel_controls(&menu,&view,refresh_controls,&d);
        if(choice==FC_BACK || choice==7)return;
        focus=menu.focus;
        if(choice==0){
            o->pad=!o->pad;
            /* Let a newly enabled pad finish navigating the draft. Keep
             * the old controls available until Save or Discard. */
            if(o->pad && !fc_pad_enabled()){
                fc_pad_request(1);
                if(fc_pad_init(fc_game_window())<0)
                    notice("CONTROLS","COULD NOT START GAMEPAD INPUT.");
            }
        }else if(choice==1 || choice==2 || choice==4){
            if(!o->direct){
                if(choose((fc_panel){"LEGACY KEYS",
                        "USE GAMEPAD BUTTONS INSTEAD OF SENDING KEYS?\nYOUR KEYBOARD WILL KEEP WORKING.",
                        2,0,{"USE GAMEPAD BUTTONS","CANCEL"},0})!=0)continue;
                o->direct=1;
            }
            if(choice==1)choose_pad_preset(&o->layout);
            else if(choice==2)edit_pad_buttons(&o->layout,o->device);
            else stick_movement(&o->layout);
        }else if(choice==3)test_controller(&d);
        else if(choice==6)keyboard_guide(MEM32(PC_PLAYER_COUNT)==2);
        else if(choice==5)gamepad_options(o);
    }
}
/* Both display pages share one draft. Evaluate availability from
   its resolution and aspect, never from the renderer still on screen.
   A disabled row retains the user's HD choice, including the edge HUD. */
enum display_row {
    VIDEO_WINDOW, VIDEO_SIZE, VIDEO_RATIO, VIDEO_SCALING, VIDEO_BARS,
    VIDEO_PRESET, VIDEO_HUD, VIDEO_SHADOWS, VIDEO_FILTER, VIDEO_UPSCALE,
    VIDEO_EDGES, VIDEO_PICTURE, VIDEO_BACK, VIDEO_ROWS
};
_Static_assert((int)VIDEO_ROWS<=FC_MAX_ROWS,"display settings and Back");

static const enum fc_look_action display_actions[VIDEO_ROWS]={
    [VIDEO_PRESET]=FC_EDIT_PRESET, [VIDEO_HUD]=FC_EDIT_HUD, [VIDEO_SHADOWS]=FC_EDIT_SHADOWS,
    [VIDEO_FILTER]=FC_EDIT_FILTER, [VIDEO_UPSCALE]=FC_EDIT_UPSCALING, [VIDEO_EDGES]=FC_EDIT_MSAA
};

/* Resizing changes the current output, while the draft and its status
   stay fixed until the player edits a setting. */
typedef struct { char text[128]; fc_display_view view; } display_info;
static void display_size(void *context){
    display_info *info=context;
    fc_scene_display now=fc_scene_sizes();
    const char *mode=fc_window_name(fc_window_mode());
    if(now.hd)
        snprintf(info->text,sizeof info->text,"NOW   %s    HD %s  %dX%d    VIEW  %dX%d",
                 mode,now.driver,now.game.w,now.game.h,now.view.w,now.view.h);
    else
        snprintf(info->text,sizeof info->text,"NOW   %s    SOFTWARE  %dX%d    %s%sOUTPUT  %dX%d",
                 mode,now.game.w,now.game.h,now.driver?now.driver:"",now.driver?" ":"",now.view.w,now.view.h);
    SDL_strupr(info->text);
}
static const unsigned display_pickers=(1u<<VIDEO_WINDOW)|(1u<<VIDEO_SIZE)|(1u<<VIDEO_RATIO)|
    (1u<<VIDEO_SCALING)|(1u<<VIDEO_PRESET)|(1u<<VIDEO_UPSCALE);
static void display_settings(const options *o,int focus,int paused,display_info *info,
                             fc_panel *menu,fc_panel_values *values){
    static const char *const tips[VIDEO_ROWS]={
        [VIDEO_WINDOW]="BORDERLESS FILLS THE MONITOR. F11 SWITCHES IN PLAY.",
        [VIDEO_SIZE]="480P ORIGINAL USES THE CPU. HD USES THE GPU.",
        [VIDEO_RATIO]="CHOOSE THE SHAPE OF THE GAME VIEW.",
        [VIDEO_SCALING]="F12 CYCLES THE FIVE FILTERS DURING 480P PLAY.",
        [VIDEO_BARS]="BLACK OR BLURRED BORDERS AROUND MENUS AND 480P PLAY.",
        [VIDEO_PRESET]="CLASSIC AND ENHANCED BOTH USE HD GPU RENDERING.",
        [VIDEO_HUD]="MOVE THE HUD TO THE SIDES OF THE WIDESCREEN VIEW.",
        [VIDEO_SHADOWS]="SURFACE SHADOWS FOLLOW THE GROUND BELOW EACH UNIT.",
        [VIDEO_FILTER]="SOFT FILTERING BLENDS NEARBY PIXELS DURING PLAY.",
        [VIDEO_UPSCALE]="ENLARGE WORLD TEXTURES WHEN THE MISSION LOADS.",
        [VIDEO_EDGES]="4X MSAA SMOOTHS EDGES AND USES MORE VIDEO MEMORY.",
        [VIDEO_PICTURE]="BRIGHTNESS, SCREEN FLASH, LIGHTING AND HD EFFECTS.",
        [VIDEO_BACK]="CHOOSE SAVE CHANGES IN PREFERENCES TO APPLY."
    };
    FcDisplayPixels target=game_view(o->height,o->aspect);
    info->view=(fc_display_view){.width=target.w,.height=target.h,.first_hd=VIDEO_PRESET,.locked=paused,
        .aspect=aspect_name(o->height,o->aspect),.pickers=display_pickers};
    info->view.status=restart(o)?"RESTART REQUIRED AFTER SAVING IN PREFERENCES.":
        o->height && !fc_scene_active() && !fc_scene_can_switch()?
            "HD UNAVAILABLE. RUNNING AT 480P.":
        !o->height && !strcmp(scales[o->scale],"integer")?
            "INTEGER USES WHOLE 640X480 STEPS. BORDERS MAY APPEAR.":
        !o->height?"480P IS 4:3. CHOOSE 720P OR HIGHER FOR WIDESCREEN AND HD EFFECTS.":
        !o->aspect?"4:3 KEEPS THE HUD CENTERED. CHOOSE 16:9 OR 16:10 FOR WIDESCREEN.":
        "SAVE CHANGES IN PREFERENCES TO APPLY.";
    display_size(info);
    *menu=(fc_panel){"DISPLAY",info->text,VIDEO_ROWS,focus,{
        "WINDOW MODE","RESOLUTION","ASPECT RATIO","480P SCALING","SIDE BARS",
        "HD PRESET","HUD","SHADOWS","TEXTURE FILTERING","TEXTURE UPSCALING",
        "EDGES","PICTURE OPTIONS"},0};
    *values=(fc_panel_values){.page=FC_SETTINGS_DISPLAY,.row={
        fc_window_name(o->mode),resolution[o->height],aspect_name(o->height,o->aspect),
        scales[o->scale],o->bars?"BLUR":"BLACK"},.hints=tips,.resized=display_size,
        .display=&info->view};
    if(!o->height)menu->inactive|=1u<<VIDEO_RATIO;
    else menu->inactive|=1u<<VIDEO_SCALING;
    for(int row=VIDEO_PRESET;row<VIDEO_PICTURE;row++){
        values->row[row]=look_value(o->look,o->texture,display_actions[row]);
        if(!o->height || (row==VIDEO_HUD && !o->aspect))
            menu->inactive|=1u<<row;
    }
    if(paused){
        /* Keep the swapchain and the retained gameplay image intact. */
        menu->inactive|=(1u<<VIDEO_WINDOW)|(1u<<VIDEO_SIZE)|(1u<<VIDEO_RATIO);
        info->view.status="CHANGE WINDOW MODE, RESOLUTION AND ASPECT RATIO IN THE MAIN MENU.";
    }
}

/* Every picker has the same input rules. Highlighting an option never
   changes the draft. Select explicitly, or return without changing it. */
static int pick_option(const char *title,const char *current,const char *hint,
                       const char *const *labels,int count,int selected){
    char details[144];
    snprintf(details,sizeof details,"SELECTED   %s\n%s",current,hint);
    fc_panel menu={title,details,count+1,selected>=0?selected:count,{0},0};
    for(int i=0;i<count;i++)menu.labels[i]=labels[i];
    menu.labels[count]="CANCEL";
    fc_panel_values values={.page=FC_SETTINGS_PICKER,.selected=selected};
    int choice=fc_panel_settings(&menu,&values,NULL,NULL);
    return choice>=0 && choice<count?choice:-1;
}
static void picture_options(options *o){
    enum { BRIGHTNESS, FLASH, GLOWS, LIGHTS, UNITS, WALLS, FIRE, BACK, ROWS };
    static const char *const levels[]={"-4","-3","-2","-1","DEFAULT","+1","+2","+3","+4"};
    _Static_assert(SDL_arraysize(levels)==2*FC_BRIGHT_STEPS+1,"brightness levels");
    static const enum fc_look_action effect[ROWS]={
        [GLOWS]=FC_EDIT_GLOWS,[LIGHTS]=FC_EDIT_LIGHTS,
        [UNITS]=FC_EDIT_ACTORS,[WALLS]=FC_EDIT_BARRIERS,[FIRE]=FC_EDIT_FIRE
    };
    static const char *const descriptions[ROWS]={
        "ADJUST LIGHT AND DARK TONES", "DIM FULL-SCREEN FLASHES",
        "BLEND GLOWS INTO UNEVEN GROUND", "LIGHT THE GROUND AND WALLS",
        "LET WEAPONS LIGHT NEARBY UNITS", "NEEDS DYNAMIC LIGHTS OR UNIT LIGHTING",
        "SOFTEN FLAMES AT THE GROUND"
    };
    const char *const tips[ROWS]={
        o->height?"ADJUST WORLD TEXTURES. THE HUD STAYS THE SAME.":
                  "AT 480P THIS CHANGES THE WHOLE GAME PICTURE.",
        "REDUCES THE BRIGHT FLASH WHEN YOU RESPAWN.",
        "FADE SHARP EDGES WHERE GLOWS MEET UNEVEN GROUND.",
        "FLASHES AND FIRE LIGHT NEARBY SURFACES.",
        "WORKS WITH OR WITHOUT DYNAMIC LIGHTS ON THE GROUND.",
        "REDUCES LIGHT SPILL THROUGH VISIBLE SOLID WALLS.",
        "FADE THE EDGE WHERE A FLAME MEETS THE TERRAIN.",
        "SAVE CHANGES IN PREFERENCES TO APPLY."
    };
    char subtitle[80];
    FcDisplayPixels frame=game_view(o->height,o->aspect);
    snprintf(subtitle,sizeof subtitle,"GAME VIEW    %dX%d    %s",frame.w,frame.h,
             aspect_name(o->height,o->aspect));
    int focus=BRIGHTNESS;
    while(!fc_window_close_requested()){
        int level=fc_brightness(o->look);
        fc_display_view view={.first_hd=GLOWS,.descriptions=descriptions,
            .brightness=level,.pickers=1u<<BRIGHTNESS,
            .status=o->height?"ENHANCED TURNS ON ALL FIVE HD EFFECTS. VISIBILITY STAYS AS SET.":
                              "CHOOSE 720P OR HIGHER IN DISPLAY TO USE THE HD EFFECTS."};
        fc_panel menu={"PICTURE OPTIONS",subtitle,ROWS,focus,{
            "BRIGHTNESS","SCREEN FLASH","SOFT GLOWS","DYNAMIC LIGHTS","UNIT LIGHTING","WALLS BLOCK LIGHT",
            "SOFT FIRE EDGES","BACK TO DISPLAY"},0};
        fc_panel_values values={.page=FC_SETTINGS_DISPLAY,.display=&view,.hints=tips,
            .row={levels[level+FC_BRIGHT_STEPS],o->look&FC_LOOK_DIM_FLASH?"REDUCED":"NORMAL"}};
        for(int i=GLOWS;i<BACK;i++){
            values.row[i]=look_value(o->look,o->texture,effect[i]);
            if(!o->height || (i==WALLS && !fc_light_receivers(o->look)))menu.inactive|=1u<<i;
        }
        int choice=fc_panel_settings(&menu,&values,NULL,NULL);
        if(choice<0 || fc_window_close_requested())break;
        int direction;
        focus=setting_row(choice,&direction);
        if(focus>=BACK)break;
        if(focus==BRIGHTNESS){
            int n=pick_option("BRIGHTNESS",values.row[BRIGHTNESS],
                "DARKER     -4      DEFAULT      +4     BRIGHTER",
                levels,SDL_arraysize(levels),level+FC_BRIGHT_STEPS);
            if(n>=0)o->look=fc_with_brightness(o->look,n-FC_BRIGHT_STEPS);
        }else if(focus==FLASH)o->look^=FC_LOOK_DIM_FLASH;
        else fc_look_adjust(effect[focus],direction,0,&o->look,&o->texture);
    }
}
static void display_choice(options *o,int row,const char *title,const char *current){
    /* All three aspect choices show the pixels they would render. 2160p
       alone is only the height and 480p always uses the classic shape. */
    int choice;
    switch(row){
    case VIDEO_WINDOW:{
        const char *modes[]={fc_window_name(FC_WINDOWED),fc_window_name(FC_FULLSCREEN),
                            fc_window_name(FC_BORDERLESS)};
        choice=pick_option(title,current,"BORDERLESS FILLS THE MONITOR WITHOUT A FRAME.",
                           modes,SDL_arraysize(modes),o->mode);
        if(choice>=0)o->mode=choice;
        break;
    }
    case VIDEO_SIZE:
    case VIDEO_RATIO:{
        int size=row==VIDEO_SIZE;
        char lines[FC_RES_COUNT+FC_RATIO_COUNT][36];
        const char *names[SDL_arraysize(lines)];
        int n=size?FC_RES_COUNT:FC_RATIO_COUNT;
        for(int i=0;i<n;i++){
            int height=size?i:o->height,aspect=size?o->aspect:i;
            FcDisplayPixels pixels=game_view(height,aspect);
            snprintf(lines[i],sizeof lines[i],"%-13s %4dX%-4d",size?resolution[i]:ratios[i],
                     pixels.w,pixels.h);
            names[i]=lines[i];
        }
        choice=pick_option(title,current,size?"480P ORIGINAL USES SOFTWARE. HD USES THE GPU.":
                           "THE GAME FITS THIS VIEW INSIDE YOUR WINDOW.",
                           names,n,size?o->height:o->aspect);
        if(choice>=0){
            if(size)o->height=choice;
            else o->aspect=choice;
        }
        break;
    }
    case VIDEO_SCALING:
        choice=pick_option(title,current,"HOW THE ORIGINAL 640X480 IMAGE FILLS THE VIEW.",
                           scales,SDL_arraysize(scales),o->scale);
        if(choice>=0)o->scale=choice;
        break;
    case VIDEO_PRESET:{
        const char *presets[]={"CLASSIC","ENHANCED"};
        int preset=fc_look_preset_index(o->look,o->texture);
        choice=pick_option(title,current,"BOTH USE THE HD RENDERER. CHOOSE 480P FOR ORIGINAL.",
                           presets,SDL_arraysize(presets),preset);
        if(choice>=0 && choice!=preset)fc_look_apply_preset(choice,&o->look,&o->texture);
        break;
    }
    case VIDEO_UPSCALE:{
        const char *names[FC_TEXTURE_CHOICES];
        for(int i=0;i<FC_TEXTURE_CHOICES;i++)names[i]=fc_panel_texture_name(fc_texture_choices[i]);
        choice=pick_option(title,current,"LARGER TEXTURES USE MORE VIDEO MEMORY.",
                           names,FC_TEXTURE_CHOICES,fc_texture_choice_index(o->texture));
        if(choice>=0)o->texture=fc_texture_choices[choice];
        break;
    }
    case VIDEO_BARS:o->bars=!o->bars;break;
    case VIDEO_PICTURE:picture_options(o);break;
    default:fc_look_adjust(display_actions[row],1,0,&o->look,&o->texture);break;
    }
}

/* Same order and names as the seven camera notices during play. */
static const char *const camera_names[]={
    "STANDARD CAMERA","CLOSE-UP CAMERA","STANDARD SIDE CAMERA","CLOSE-UP SIDE CAMERA",
    "SKY CAMERA","CROWD CONTROL CAMERA","CROWD CONTROL SIDE CAMERA","REMEMBER LAST"
};
_Static_assert(SDL_arraysize(camera_names)==FC_CAMERA_REMEMBER+1,"camera picker choices");
static void camera_settings(options *o,int *player){
    int focus=CAM_PLAYER;
    while(!fc_window_close_requested()){
        fc_camera_options *c=&o->camera[*player];
        char last[64];
        snprintf(last,sizeof last,"REMEMBERED VIEW    %s",camera_names[c->last]);
        const char *hints[CAM_ROWS]={
            [CAM_PLAYER]="SELECT TO SWITCH BETWEEN PLAYER 1 AND PLAYER 2.",
            [CAM_START]=c->start==FC_CAMERA_REMEMBER?last:
                "YOUR STARTING VIEW CAN BE OUTSIDE THE CYCLE.",
            [CAM_MISSION]=c->allow_mission?"MISSIONS CAN SWITCH YOUR CAMERA DURING PLAY.":
                "IGNORE CAMERA SWITCHES REQUESTED BY MISSIONS.",
            [CAM_RESET]="RESTORE CAMERA DEFAULTS FOR THIS PLAYER ONLY.",
            [CAM_BACK]="CHOOSE SAVE CHANGES IN PREFERENCES TO APPLY."
        };
        fc_panel menu={"CAMERA","SAVE IN PREFERENCES. THE STARTING CAMERA APPLIES NEXT MISSION.",
            CAM_ROWS,focus,{"EDIT PLAYER","STARTING CAMERA","ALLOW MISSION CHANGES",
                [CAM_RESET]=*player?"RESET PLAYER 2":"RESET PLAYER 1",
                [CAM_BACK]="BACK TO PREFERENCES"},0};
        for(unsigned i=0;i<FC_CAMERA_COUNT;i++){
            menu.labels[CAM_CYCLE+i]=camera_names[i];
            hints[CAM_CYCLE+i]=c->cycle==(1u<<i)?"CHECK ANOTHER CAMERA BEFORE REMOVING THIS ONE.":
                c->cycle&(1u<<i)?"SELECT TO REMOVE THIS VIEW FROM THE CYCLE.":
                                  "SELECT TO ADD THIS VIEW TO THE CYCLE.";
        }
        fc_panel_values values={.page=FC_SETTINGS_CAMERA,.camera_cycle=c->cycle,.hints=hints,
            .row={*player?"PLAYER 2":"PLAYER 1",camera_names[c->start],c->allow_mission?"ON":"OFF"}};
        int choice=fc_panel_settings(&menu,&values,NULL,NULL);
        if(choice<0 || choice>=CAM_BACK || fc_window_close_requested())break;
        focus=choice;
        if(choice==CAM_PLAYER)*player=!*player;
        else if(choice==CAM_START){
            int n=pick_option("STARTING CAMERA",values.row[CAM_START],
                              "REMEMBER LAST USES YOUR LAST MANUAL CHOICE.",
                              camera_names,SDL_arraysize(camera_names),c->start);
            if(n>=0)c->start=n;
        }else if(choice==CAM_MISSION)c->allow_mission=!c->allow_mission;
        else if(choice==CAM_RESET){
            if(choose((fc_panel){"RESET CAMERA?",*player?"RESTORE PLAYER 2 CAMERA DEFAULTS?":
                       "RESTORE PLAYER 1 CAMERA DEFAULTS?",2,1,{"RESET CAMERA","CANCEL"},0})==0)
                *c=fc_camera_defaults();
        }else if(choice>=CAM_CYCLE && choice<CAM_RESET){
            unsigned mask=c->cycle^(1u<<(choice-CAM_CYCLE));
            if(mask)c->cycle=mask;
        }
    }
}
static int recording_choice(int policy){
    const int choices[]={FC_RECORD_OFF,FC_RECORD_ASK,FC_RECORD_ALWAYS};
    const char *names[SDL_arraysize(choices)];
    int current=0;
    for(unsigned i=0;i<SDL_arraysize(choices);i++){
        names[i]=record_label(choices[i]);
        if(choices[i]==policy)current=i;
    }
    int i=pick_option("RECORD MATCHES",names[current],"ASK PROMPTS BEFORE STARTING EACH MATCH.",
                      names,SDL_arraysize(choices),current);
    return i<0?policy:choices[i];
}
static void home_settings(const options *o,int focus,int dirty,int paused,display_info *display,
                          char details[PREF_DEFAULTS][64],fc_panel *menu,fc_panel_values *values){
    FcDisplayPixels pixels=game_view(o->height,o->aspect);
    snprintf(details[PREF_DISPLAY],64,"%s    %dX%d    %s    %s",fc_window_name(o->mode),
             pixels.w,pixels.h,aspect_name(o->height,o->aspect),
             o->height?fc_look_preset(o->look,o->texture):"ORIGINAL");
    snprintf(details[PREF_CONTROLS],64,"KEYBOARD    GAMEPAD %s",
             !o->pad?"OFF":o->direct?layout_name(&o->layout):"LEGACY KEYS");
    snprintf(details[PREF_AUDIO],64,"EFFECTS %d%%    MUSIC %d%%    SPEECH %d%%",
             volume_percent(o->effects),volume_percent(o->music),o->speech);
    snprintf(details[PREF_RECORD],64,"%s    %s",record_label(o->record),
             paused?"CHANGE IN THE MAIN MENU":o->record==FC_RECORD_ASK?"ASK BEFORE EACH MATCH":
             o->record==FC_RECORD_ALWAYS?"SAVE EACH MATCH SEPARATELY":"NO AUTOMATIC REPLAYS");
    snprintf(details[PREF_CAMERA],64,"P1  %s    P2  %s",camera_names[o->camera[0].start],
             camera_names[o->camera[1].start]);
    const char *status=profile.unrecovered?FC_PANEL_HEADING "SOME FILES MAY HAVE CHANGED. RETRY SAVE IN MAIN MENU.":
        !paused && restart(o)?(dirty?FC_PANEL_HEADING "RESTART REQUIRED AFTER SAVING CHANGES.":
                               FC_PANEL_HEADING "RESTART REQUIRED. QUIT AND REOPEN THE GAME."):
        dirty?FC_PANEL_HEADING "UNSAVED CHANGES":
        paused?"SAVE CHANGES BEFORE YOU RESUME.":"CHANGES APPLY WHEN YOU SAVE.";
    display_size(display);
    *menu=(fc_panel){"PREFERENCES",display->text,PREF_ROWS,focus,
        {"DISPLAY","CONTROLS","AUDIO","RECORD MATCHES","CAMERA","RESTORE DEFAULTS","SAVE CHANGES",
         paused?"BACK TO PAUSE":"BACK"},paused?(1u<<PREF_RECORD)|(1u<<PREF_DEFAULTS):0};
    *values=(fc_panel_values){.page=FC_SETTINGS_HOME,.status=status,.resized=display_size};
    for(int row=0;row<PREF_DEFAULTS;row++)values->row[row]=details[row];
}
static void edit_preferences(int paused){
    int bars;
    int scale=scale_index(hle_screen_settings(&bars,NULL));
    options o={fc_window_mode(),scale,bars,scene_height,scene_aspect,
               appearance,fc_scene_texture(),pad_requested,fc_record_policy(),MEM8(PC_SAVE_EFFECTS),MEM8(PC_SAVE_MUSIC),
               fc_pad_direct(),fc_pad_choice(),FC_PAD_LAYOUT_DEFAULT,speech_level,peak_limiter,
               {fc_camera_get(0),fc_camera_get(1)}};
    if(paused){
        o.height=fc_scene_active()?applied_height:0;
        o.aspect=applied_aspect;
        if(pause_volume.pending){
            o.effects=pause_volume.effects;
            o.music=pause_volume.music;
        }
    }
    fc_pad_get_layout(&o.layout);
    const options initial=o;
    fprintf(stderr,"audio current effects=%d music=%d\n",o.effects,o.music);
    int page=PREF_ROOT,focus=0,reset=0,player=0;
    for(;;){
        char effect[16],music[16],speech[16],details[PREF_DEFAULTS][64];
        fc_audio_view audio;
        display_info display;
        fc_panel menu;
        fc_panel_values values;
        /* Setup owns full file recovery. A clean paused page may have
           no way to retry the failed writes (e.g. scene or recording). */
        int retry=profile.unrecovered && !paused;
        int dirty=reset || retry || changed(&initial,&o);
        switch(page){
        case PREF_DISPLAY:
            display_settings(&o,focus,paused,&display,&menu,&values);
            break;
        case PREF_CAMERA:
        case PREF_CONTROLS:
            if(page==PREF_CAMERA)camera_settings(&o,&player);
            else controller_settings(&o);
            focus=page;
            page=PREF_ROOT;
            continue;
        case PREF_AUDIO:
            snprintf(effect,sizeof effect,"%d%%",volume_percent(o.effects));
            snprintf(music,sizeof music,"%d%%",volume_percent(o.music));
            snprintf(speech,sizeof speech,"%d%%",o.speech);
            menu=(fc_panel){"AUDIO","100% SPEECH IS THE ORIGINAL LEVEL.",5,focus,
                {"SOUND FX","MUSIC","SPEECH","PEAK LIMITER"},0};
            audio=(fc_audio_view){.step={(o.effects*20+63)/127,(o.music*20+63)/127,o.speech/10},
                                  .dragging=-1};
            values=(fc_panel_values){.page=FC_SETTINGS_AUDIO,.audio=&audio,
                .row={effect,music,speech,o.limiter?"ON":"OFF"}};
            break;
        default:
            home_settings(&o,focus,dirty,paused,&display,details,&menu,&values);
            break;
        }
        int back=menu.rows-1, settings=back-(page==PREF_ROOT);
        if(page!=PREF_ROOT)menu.labels[back]="BACK TO PREFERENCES";
        int choice=fc_panel_settings(&menu,&values,NULL,&display);
        if(fc_window_close_requested())return;
        focus=menu.focus;
        if(choice==FC_BACK || choice==back){
            if(page!=PREF_ROOT){focus=page;page=PREF_ROOT;continue;}
            if(!dirty)return;
            int leave=choose((fc_panel){"UNSAVED CHANGES",
                             retry?"DISCARD WILL LEAVE FILES AS THEY ARE. RETRY SAVE?":!paused && restart(&o)?
                             "RESTART REQUIRED AFTER SAVING CHANGES.":"SAVE YOUR CHANGES BEFORE LEAVING?",3,0,
                             {"SAVE CHANGES","DISCARD CHANGES","KEEP EDITING"},0});
            if(leave==1)return;
            if(leave!=0)continue;
            choice=settings;
        }
        if(page==PREF_ROOT && choice==settings){
            if(save_options(&o,&initial,reset,paused))return;
            continue;
        }
        int dir;
        int row=setting_row(choice,&dir);
        if(row>=settings)continue;
        switch(page){
        case PREF_ROOT:
            if(row==PREF_RECORD)o.record=choice<FC_REVERSE?recording_choice(o.record):record_step(o.record,dir);
            else if(row==PREF_DEFAULTS){
                if(choice<FC_REVERSE && choose((fc_panel){"RESTORE DEFAULTS?",
                    "RESET DISPLAY, APPEARANCE, CONTROLS, AUDIO,\nCAMERA AND RECORDING? SAVES AND REPLAYS STAY.\nCHOOSE SAVE CHANGES TO APPLY.",
                    2,1,{"RESTORE DEFAULTS","CANCEL"},0})==0){
                    o=preference_defaults();
                    reset=1;
                }
                if(fc_window_close_requested())return;
            }
            else if(choice<FC_REVERSE){page=row;focus=0;}
            break;
        case PREF_DISPLAY:
            display_choice(&o,row,menu.labels[row],values.row[row]);
            break;
        case PREF_CONTROLS:
            break;
        case PREF_AUDIO:
            if(row<2){
                int step=row==audio.dragging?audio.position:SDL_clamp(audio.step[row]+dir,0,20);
                const options base=reset?preference_defaults():initial;
                if(!row)o.effects=volume_at_step(step,base.effects);
                else o.music=volume_at_step(step,base.music);
            }else if(row==audio.dragging)o.speech=audio.position*10;
            else if(row==2)o.speech=SDL_clamp(o.speech+10*dir,0,200);
            else if(row==3)o.limiter=!o.limiter;
            break;
        }
    }
}
static void preferences(int paused){
    edit_preferences(paused);
    fc_pad_request(pad_requested);
    if(!pad_requested && !controller_override())fc_pad_shutdown();
    fc_pad_scan_end();
}
static void progress_slots(void);
#include "rewrite_dialog.h"
static void ui_dialog(void) {
    unsigned id=A32(1);
    if(!fc_dialog_pair(id,A32(3))) {
        fprintf(stderr,"frontend rejected dialog=%u callback=%08x\n",id,(unsigned)A32(3));
        RET(0,5);
    }
    if(id==166) {
        for(const win32hle_shim *s=win32hle_user32;s->name;s++)
            if(!strcmp(s->name,"DialogBoxParamA")) {s->fn(); return;}
        hle_fatal("missing pause dialog handler");
    }
    fprintf(stderr,"frontend dialog=%u\n",id);
    if(id==163) {
        extern int fc_replay_load(void);
        if(fc_replay_load()){ RET(0,5); }
        MEM8(0x499628)=0;
        if(!automatic) progress_slots();
    } else if(id==101) {
        if(!automatic)preferences(0);
    } else if(id==167 || id==168) {
        if(!automatic) notice("NETWORK PLAY","OPENFCENGINE SUPPORTS LOCAL PLAY ONLY.");
    } else {
        fprintf(stderr,"unsupported frontend id=%u\n",id);
        if(!automatic) notice("FUTURE COP","THIS OPTION IS UNAVAILABLE.");
    }
    RET(0,5);
}
static const win32hle_shim ui_shims[]={
    {"MessageBoxA",message},{"DialogBoxParamA",ui_dialog},{NULL,NULL}
};
static uint32_t local_dialog;
int fc_dialog_bound(void) {
    return local_dialog && local_dialog==hle_resolve("DialogBoxParamA") &&
           local_dialog==MEM32(0x514654);
}
void fc_register_ui(int automated,int (*input)(void),const char *logs) {
    automatic=automated;
    movie_input=input;
    movie_captures=logs;
    writable=fc_profile_init(&profile)==FC_PROFILE_OK;
    dev_store=fc_profile_init_development(&development)==FC_PROFILE_OK;
    fprintf(stderr,"profile main=%s developer=%s\n",
            writable?strrchr(profile.directory,'/')+1:"unavailable",
            dev_store?strrchr(development.directory,'/')+1:"unavailable");
    int enabled=0;
    if(writable && fc_profile_recording(&profile,&enabled,0)==FC_PROFILE_OK)
        fc_record_configure(enabled);
    restore_camera();
    fc_mainmenu_init(logs);
    fc_panel_init(logs!=NULL,input,logs);
    /* The compiled import must resolve to this host before the guest starts.
       Keep the existing registration order and all synthetic addresses. */
    local_dialog=0;
    if(!hle_resolve("DialogBoxParamA") && ui_shims[1].fn==ui_dialog &&
       !strcmp(ui_shims[1].name,"DialogBoxParamA") && win32hle_register(ui_shims)==2)
        local_dialog=hle_resolve("DialogBoxParamA");
}

/* The guest gathered the active setup. In Custom only the snapshot from
   entry belongs in a save. Never enter WM_INITDIALOG for resource 163
   because even Load can truncate the old save.cfg. */
static void progress_slots(void){
    if(!writable || MEM32(0x498d00)!=PC_PROGRESS || MEM8(0x498d10)>1){
        notice("PROFILE","PLAYER PROFILE UNAVAILABLE.");
        return;
    }
    int load=MEM8(0x498d10);
    int from_custom=!load && fc_custom_active();
    if(from_custom && !draft.valid){
        notice("PROFILE","SAVED PROGRESS UNAVAILABLE.");
        return;
    }
    uint8_t *guest=hle_ptr(PC_PROGRESS);
    int dev=draft.valid?draft.assisted:assisted;
    fc_panel menu={load?"LOAD GAME":"SAVE GAME","",load?8:6,0,
                   {NULL,NULL,NULL,NULL,NULL,"BACK",NULL,"UNLOCK ALL FOR TESTING"},0};
    unsigned page=0;
    for(;;){
        fc_profile_store *store=dev?&development:&profile;
        if(dev && !dev_store){notice("DEVELOPER SAVES","DEVELOPER PROFILE UNAVAILABLE.");return;}
        menu.labels[6]=dev?"SHOW ORDINARY SAVES":"SHOW DEVELOPER SAVES";
        menu.title=dev?(load?"LOAD DEVELOPER SAVE":"SAVE DEVELOPER GAME"):(load?"LOAD GAME":"SAVE GAME");
        char labels[4][96],pages[40];
        fc_profile_data entries[4];
        fc_profile_status status[4];
        menu.inactive=0;
        int valid=0;
        for(int i=0;i<4;i++){
            unsigned slot=page*4+i+1;
            status[i]=fc_profile_load(store,slot,entries+i);
            if(status[i]==FC_PROFILE_OK){
                const uint8_t *state=entries[i].progress;
                char summary[32];
                if(state[FC_SAVE_MODE]) snprintf(summary,sizeof summary,"CW %s",cw_maps[state[FC_SAVE_CW]]);
                else snprintf(summary,sizeof summary,"PA %s L%d",pa_maps[state[FC_SAVE_PA]],state[FC_SAVE_SELECTED+state[FC_SAVE_PA]]+1);
                const char *date=strrchr(entries[i].label,'|');
                snprintf(labels[i],sizeof labels[i],"%02u  %-21s %.5s",slot,summary,
                        date && strlen(date)>11 ? date+7 : "");
                valid++;
            }else{
                int empty=status[i]==FC_PROFILE_EMPTY;
                snprintf(labels[i],sizeof labels[i],"%02u   %s",slot,empty?"EMPTY":"UNAVAILABLE");
                if(!empty || load) menu.inactive|=1u<<i;
            }
            menu.labels[i]=labels[i];
        }
        snprintf(pages,sizeof pages,"<   PAGE %u OF 5   >",page+1);
        menu.labels[4]=pages;
        menu.body=load?(valid?"SELECT SAVED PROGRESS.":"NO SAVED GAMES AVAILABLE ON THIS PAGE."):
                  from_custom?"SAVE CRIME WAR AND PRECINCT ASSAULT PROGRESS.":
                  "SAVE PROGRESS AND EQUIPMENT IN A SLOT.";
        int selected=fc_panel_show(&menu);
        if(selected==FC_BACK || selected==5) return;
        if(load && selected==6){dev=!dev;page=0;menu.focus=0;continue;}
        if(load && selected==7){
            if(!dev_store || !fc_profile_progress_supported(guest)){
                notice("DEVELOPER TOOLS","DEVELOPER SETUP UNAVAILABLE.");continue;
            }
            if(choose((fc_panel){"UNLOCK ALL","ALL MAPS, LEVELS AND WEAPONS.\nUSE SEPARATE DEVELOPER SAVES?",2,1,{"UNLOCK","CANCEL"},0})!=0)continue;
            restore_draft(0);
            fc_dev_unlock(guest); select_setup(1,guest); MEM8(0x499628)=1;
            fprintf(stderr,"development unlocked all\n");
            return;
        }
        if(selected>=FC_REVERSE || selected==4){
            if(selected>=FC_REVERSE)fc_panel_click();
            page=(page+((selected>=FC_REVERSE && selected<2*FC_REVERSE)?4:1))%5;
            menu.focus=0;
            continue;
        }
        unsigned slot=page*4+selected+1;
        fc_profile_status result;
        const uint8_t *record=guest;
        if(load){
            fc_profile_data current;
            result=fc_profile_load(store,slot,&current);
            if(result==FC_PROFILE_OK){
                restore_draft(0);
                memcpy(guest,current.progress,sizeof current.progress);
            }
        }else{
            int replace=status[selected]==FC_PROFILE_OK;
            if(replace && choose((fc_panel){"OVERWRITE","REPLACE THE SAVED PROGRESS IN THIS SLOT?",
                        2,1,{"OVERWRITE","CANCEL"},0})!=0) continue;
            if(from_custom)record=pre_custom_progress(guest);
            result=fc_profile_save(store,slot,record,replace);
        }
        if(result!=FC_PROFILE_OK) {
            fprintf(stderr,"profile failure slot=%u reason=%s\n",slot,fc_profile_status_string(result));
            notice("PROFILE",load?"CANNOT LOAD THIS SLOT.":"COULD NOT SAVE PROGRESS.");
            return;
        }
        if(load)select_setup(dev,guest);
        MEM8(0x499628)=1;
        fprintf(stderr,"progress %s slot=%u mode=%d pa=%d cw=%d\n",
            load?"loaded":"saved",slot,record[3],record[0],record[1]);
        return;
    }
}
