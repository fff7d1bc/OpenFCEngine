/* One read-only guide to the 1998 Windows edition. Describe lasting
 * differences here. Regressions fixed during development belong in the
 * build record. The layout test checks every visible line and hit box. */
#include "core/app_title.h"

struct pc_note {
    const char *heading;
    const char *lines[4];
};
struct pc_topic {
    const char *name;
    struct pc_note notes[3];
};
static const struct pc_topic pc_topics[]={
    {"OVERVIEW",{
        {"MISSIONS AND RULES",{
            "CRIME WAR AND PRECINCT ASSAULT KEEP THE PC",
            "MAPS, RULES AND GAME SPEED, EVEN IN HD.",
            "NETWORK PLAY IS UNAVAILABLE IN OPENFCENGINE."}},
        {"CLOSEST TO THE PC LOOK",{
            "OPEN PREFERENCES > DISPLAY AND CHOOSE",
            "480P ORIGINAL FOR RESOLUTION. RETURN TO",
            "PREFERENCES AND CHOOSE SAVE CHANGES."}},
        {"WHAT STILL CHANGES",{
            "EVEN IN CLASSIC YOU GET THE RESTORED MINI",
            "GUN FLASH, NEW MENUS, MODERN GAMEPAD SUPPORT",
            "AND A NEW SAVE FORMAT. CLASSIC ALSO WORKS",
            "AT EVERY HD RESOLUTION."}}
    }},
    {"VISUAL FIXES",{
        {"MINI GUN   /   ALL RESOLUTIONS",{
            "THE PC GAME COULD HIDE THE MUZZLE FLASH",
            "EVEN IN THE MIDDLE OF THE SCREEN. YOU CAN",
            "NOW SEE THE ORIGINAL FLASH IN BOTH PRESETS."}},
        {"URBAN JUNGLE LIFTS   /   HD ONLY",{
            "AS YOU TURNED, THE WALL BEHIND A LIFT COULD",
            "CUT THROUGH ITS PLATFORM. ALL HD MODES FIX",
            "THIS, INCLUDING CLASSIC. THE WALL CAN STILL",
            "SHOW THROUGH AT 480P ORIGINAL."}},
        {"OUTPOST SIGNS   /   HD ONLY",{
            "AS THE CAMERA TURNED, PART OF A PURCHASE",
            "SIGN COULD SHOW THROUGH A HIGHER WALKWAY.",
            "BOTH HD PRESETS KEEP THE LEDGE IN FRONT.",
            "THE SIGN AND PURCHASE AREA STAY IN PLACE."}}
    }},
    {"APPEARANCE",{
        {"CLASSIC",{
            "THE DEFAULT PRESET KEEPS THE ORIGINAL",
            "TEXTURES, CENTERED HUD AND CLASSIC SHADOWS.",
            "BOTH PRESETS USE THE SAME SHARP MENUS.",
            "YOUR DISPLAY SETTINGS STAY IN PLACE."}},
        {"ENHANCED   /   HD PRESET",{
            "ENHANCED ADDS SURFACE SHADOWS AND MOVES",
            "THE HUD TO THE EDGES IN WIDESCREEN.",
            "ALL FIVE HD EFFECTS ARE ON IN ENHANCED.",
            "WORLD TEXTURES USE 4X UPSCALING IN HD."}},
        {"SCREENSHOTS",{
            "PAUSE > COMPARE APPEARANCE FREEZES THE GAME.",
            "TAB SWAPS THE ORIGINAL AND HD VIEWS.",
            "CHOOSE THE HD SIZE AND EFFECTS IN SETTINGS.",
            "P SAVES ONE PNG. SHIFT+P SAVES BOTH VIEWS."}}
    }},
    {"DISPLAY",{
        {"ORIGINAL AND HD",{
            "480P ORIGINAL USES THE PC SOFTWARE VIEW AT",
            "640 X 480. CHOOSE 720P, 1080P OR 2160P FOR",
            "HD. FOR 4K SELECT 2160P AND 16:9. CHECK THE",
            "GAME VIEW BEFORE SAVING IN PREFERENCES."}},
        {"WIDESCREEN",{
            "KEEP 4:3 OR CHOOSE 16:9 OR 16:10 IN HD.",
            "BOTH SPLIT-SCREEN PLAYERS SEE MORE TO THE",
            "SIDES IN WIDESCREEN. THE TACTICAL MAP AND",
            "MOVIES KEEP THEIR ORIGINAL SHAPE."}},
        {"WINDOWS AND MONITORS",{
            "WINDOWED FITS THE AVAILABLE DESKTOP.",
            "BORDERLESS FILLS THE CURRENT MONITOR. F11",
            "SWITCHES BETWEEN WINDOWED AND YOUR LAST",
            "FULLSCREEN OR BORDERLESS MODE."}}
    }},
    {"MENUS / SOUND",{
        {"MENUS IN BOTH PRESETS",{
            "OPEN PREFERENCES IN THE MAIN MENU OR PAUSE.",
            "SAVE CHANGES APPLIES YOUR EDITS. BACK LETS",
            "YOU DISCARD THEM. CHANGE RESOLUTION AND",
            "ASPECT RATIO FROM THE MAIN MENU."}},
        {"HELP AND MOVIES",{
            "HELP OPENS THE RULES AND DEFAULT KEYS FIRST.",
            "PLAY RULES VIDEO USES THE ORIGINAL MOVIE",
            "WHEN INSTALLED. BRIEFING PLAYS DIRECTLY."}},
        {"AUDIO",{
            "A NEW MIXER PLAYS THE ORIGINAL RECORDINGS.",
            "SOME EFFECTS MAY SOUND CRISPER THAN IN 1998.",
            "ZERO SOUND FX ALSO MUTES MENU CLICKS.",
            "SPEECH HAS ITS OWN VOLUME CONTROL."}}
    }},
    {"CONTROLS",{
        {"KEYBOARD AND GAMEPAD",{
            "USE BOTH AT ONCE. CONTROLS.TXT SETS THE KEYS.",
            "CONNECT A PAD ANYTIME. PRESS ITS D-PAD TO",
            "SWITCH IN AUTO. THE CLASSIC BUTTON LAYOUT",
            "IS INDEPENDENT OF CLASSIC APPEARANCE."}},
        {"GAMEPAD OPTIONS",{
            "PREFERENCES > CONTROLS > STICK MOVEMENT SETS",
            "MOVE, TURN AND STRAFE FOR EACH STICK. REMAP",
            "BUTTONS SETS L3 AND R3 CLICKS. Y CLEARS A ROW.",
            "BOTH BUTTON PRESETS USE R3 FOR MAP."}},
        {"PAUSE AND MAP",{
            "BRIEF ESC TAPS NOW REACH THE NEXT GAME UPDATE.",
            "ALT-TAB SWITCHES WINDOWS WITHOUT OPENING THE",
            "MAP. TAB ALONE STILL USES YOUR KEY BINDING."}}
    }},
    {"SAVE GAMES",{
        {"SEPARATE PROGRESS",{
            "OPENFCENGINE USES ITS OWN PROFILE BESIDE THE",
            "GAME. THE ORIGINAL SAVE.CFG STAYS UNTOUCHED.",
            "OLD SAVES DO NOT APPEAR IN LOAD GAME."}},
        {"TWENTY SHARED SLOTS",{
            "EACH SLOT HOLDS YOUR CRIME WAR AND PRECINCT",
            "ASSAULT PROGRESS TOGETHER. SAVING KEEPS YOUR",
            "SETUP BETWEEN MISSIONS. LOAD AND CHOOSE",
            "START TO CONTINUE."}},
        {"BACKING UP",{
            "BACK UP OPENFCENGINE-PROFILE FOR YOUR SAVES",
            "AND SETTINGS. OLDER INSTALLS MAY STILL USE",
            "OPENFC-PREVIEW-PROFILE. KEEP ANY SEPARATE",
            "DEVELOPER PROFILE FOLDER TOO."}}
    }},
    {"CUSTOM MAPS",{
        {"A SEPARATE MAP LIST",{
            "MAP NOW CYCLES THROUGH CRIME WAR, PRECINCT",
            "ASSAULT AND CUSTOM. CUSTOM LETS YOU ADD MAPS",
            "WHILE KEEPING THE ORIGINAL MISSIONS IN PLACE."}},
        {"ADDING MAPS",{
            "PUT COMPILED PC PRECINCT ASSAULT MAPS IN",
            "MODS/CUSTOM_MISSIONS BESIDE THE GAME.",
            "KEEP THEIR NAMES. CHOOSE REFRESH TO RESCAN."}},
        {"TEMPORARY UNLOCKS",{
            "ALL EQUIPMENT AND SKY CAPTAIN LEVELS 1-10",
            "ARE OPEN IN CUSTOM. SAVE GAME KEEPS YOUR",
            "PROGRESS FROM BEFORE YOU ENTERED CUSTOM."}}
    }},
    {"RECORDINGS",{
        {"OPTIONAL MATCH RECORDING",{
            "RECORD MATCHES IS OFF BY DEFAULT. CHOOSE",
            "ASK OR ALWAYS IN PREFERENCES AND SAVE.",
            "ASK PROMPTS BEFORE A MATCH. EACH RECORDED",
            "MISSION GETS ITS OWN FILE."}},
        {"WATCH AND ANNOTATE",{
            "SPACE, ESC OR START PAUSES A REPLAY.",
            "IN VIEW FRAME, LEFT GOES BACK FIVE SECONDS.",
            "STEP WITH SHIFT+LEFT OR RIGHT. N ADDS A NOTE.",
            "C OPENS COMPARE. NOTES SAVE TO A COPY."}},
        {"FRAME REPORTS",{
            "F8 SAVES A REPORT IN OPENFCENGINE-LOGS AND",
            "MARKS AN ACTIVE RECORDING. USE F9 IF F8 IS",
            "BOUND TO A GAME ACTION. DURING A REPLAY,",
            "F8 PAUSES AND ADDS A BOOKMARK."}}
    }},
    {"TEST TOOLS",{
        {"UNLOCK ALL FOR TESTING",{
            "LOAD GAME OFFERS A SHORTCUT TO BOTH MODES,",
            "ALL SKY CAPTAIN LEVELS AND EXTRA EQUIPMENT.",
            "ORDINARY PLAY KEEPS THE PC UNLOCK RULES."}},
        {"OPTIONAL ASSISTS",{
            "PAUSE > DEVELOPER TOOLS > PLAYER TOOLS",
            "SHOWS BOOST AMMO. BOOST WEAPONS REFILLS IT",
            "IN BOTH MODES. IN PRECINCT ASSAULT YOU CAN",
            "ADD POINTS OR PROTECT EITHER TEAM'S TANKS."}},
        {"KEEPING SAVES SEPARATE",{
            "ASSISTED PROGRESS USES DEVELOPER SAVES.",
            "LOAD AN ORDINARY SAVE OR CHOOSE NEW GAME",
            "TO RETURN TO NORMAL PLAY. RECORDING ALONE",
            "LEAVES YOU ON ORDINARY SAVES."}}
    }}
};

/* The last button returns to Help. Keep the last topic visible while
 * the pointer or D-pad is on Back. No game or preference state is read. */
enum { PC_TOPICS=SDL_arraysize(pc_topics), PC_LINE=48 };
_Static_assert(PC_TOPICS<=10 && PC_TOPICS+1<=FC_MAX_ROWS,"PC guide row count");
static fc_panel pc_guide={
    "OPENFCENGINE","CHANGES FROM THE ORIGINAL 1998 WINDOWS GAME",PC_TOPICS+1,0,{0},0
};
static int pc_topic;
static void init_pc_guide(void){
    for(int i=0;i<PC_TOPICS;i++)pc_guide.labels[i]=pc_topics[i].name;
    pc_guide.labels[PC_TOPICS]="BACK TO HELP";
    pc_guide.focus=pc_topic=0;
}
static SDL_Rect pc_guide_box(int row){
    return (SDL_Rect){46,84+30*row+(row==PC_TOPICS?8:0),156,26};
}
static void guide_line(int y,const char *s,int scale,int step,int max,uint32_t color){
    int n=SDL_min((int)strlen(s),max);
    text_at(460+(n*step-scale)/2,y,s,scale,step,n,color);
}
static void paint_pc_guide(int pad){
    panel_frame(&pc_guide,3,0);
    for(int i=0;i<pc_guide.rows;i++)
        control_button(pc_guide_box(i),pc_guide.labels[i],i==pc_guide.focus,0);
    rect(430,169,2,665,CV_LINE);
    const struct pc_topic *page=&pc_topics[pc_topic];
    for(int i=0;i<3;i++){
        const struct pc_note *note=&page->notes[i];
        int y=192+224*i;
        guide_line(y,note->heading,3,19,37,CV_GOLD);
        for(int j=0;j<4 && note->lines[j];j++){
            const char *line=note->lines[j];
            guide_line(y+46+39*j,line,2,15,PC_LINE,CV_ICE);
        }
    }
    rect(96,858,1088,2,CV_LINE);
    const char *footer=pc_guide.focus==PC_TOPICS?"ENTER / A   BACK TO HELP    ESC / B   BACK":
                       pad?"D-PAD   MOVE     A   NEXT     B   BACK":
                           "ARROWS   MOVE    ENTER   NEXT    ESC   BACK";
    control_text(365,892,540,footer,2,CV_BLUE);
    control_text(927,892,508,FC_PC_APP_BUILD_TITLE,2,CV_WATER);
}
void fc_panel_pc_guide(void){
    if(active)return;
    init_pc_guide();
    fc_panel_show(&pc_guide);
}
