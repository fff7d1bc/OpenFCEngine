/* Adapt the packed PC settings and menu arguments to the desktop session.
   Profile files are owned by the frontend. */
#include "input/rewrite_input_layout.h"
#include "platform/rewrite_display_layout.h"
#include "audio/game_audio.h"
#include "ui/frontend_actions.h"
#include "install_settings.h"
#include "rewrite_configsvc.h"
#include "rewrite_menu_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "platform/records.h"
#include <string.h>
#include "key_import.h"
#include "platform/game_files.h"

enum {
    CFG_DEFAULT_NAME=0x4875bc, CFG_PERSON=0x511de0,
    CFG_PROCESSOR=0x48ce0e,
    CFG_SCRATCH=0x499760, CFG_PATH_CAPACITY=264,
    CFG_PRESETS=0x4a01b0
};

void fc_config_load_preferences(void) {
    const FcInstallSettings *settings=fc_install_settings();
    const FcInstallPreferences *prefs=&settings->preferences;
    /* The initial translated name occupies nine bytes including its NUL.
       A name saved in the current session owns all sixteen bytes. */
    if (settings->player_saved) {
        for (unsigned i=0;i<sizeof prefs->player;i++) fc_set_u8(CFG_PERSON+i,prefs->player[i]);
    } else {
        for (unsigned i=0;i<9;i++) fc_set_u8(CFG_PERSON+i,fc_get_u8(CFG_DEFAULT_NAME+i));
    }
    fc_set_u8(PC_DISPLAY_DESATURATE,prefs->coloring_off);
    fc_set_u32(PC_DISPLAY_RENDERER,(uint8_t)prefs->software);
    fc_set_u32(PC_DISPLAY_REQUEST,prefs->resolution);
    fc_set_u8(PC_DISPLAY_FULL,prefs->fullscreen);
    fc_set_u8(PC_DISPLAY_DEBUG_TEXT,prefs->debug_text);
    fc_set_u8(CFG_PROCESSOR,prefs->processor);
}

void fc_config_save_preferences(void) {
    /* Software is saved as a full word but read back as one byte. */
    FcInstallPreferences prefs;
    prefs.coloring_off=fc_get_u8(PC_DISPLAY_DESATURATE);
    prefs.resolution=fc_get_u32(PC_DISPLAY_REQUEST);
    prefs.fullscreen=fc_get_u8(PC_DISPLAY_FULL);
    prefs.debug_text=fc_get_u8(PC_DISPLAY_DEBUG_TEXT);
    prefs.software=fc_get_u32(PC_DISPLAY_RENDERER);
    prefs.processor=fc_get_u8(CFG_PROCESSOR);
    for (unsigned i=0;i<sizeof prefs.player;i++) prefs.player[i]=fc_get_u8(CFG_PERSON+i);
    fc_install_save_preferences(prefs);
}

/* Existing file and movie readers consume the same shared path buffer.
   A failed composition must never reopen the previous file. */
uint32_t fc_config_data_path(FcInstallDirectory directory,uint32_t name) {
    char *path=fc_game_pointer(CFG_SCRATCH);
    const char *file=name?fc_game_pointer(name):NULL;
    if (!fc_install_path(path,CFG_PATH_CAPACITY,directory,file)) path[0]=0;
    return CFG_SCRATCH;
}

_Static_assert(FC_KEY_ROWS+1==PC_PRESET_ROWS, "one reserved pair per preset");
fc_key_source fc_key_sources[PC_INPUT_PLAYERS];

static int cfg_key_lookup(unsigned type,const char *name,uint32_t *code) {
    uint32_t first=type?PC_PAD_NAMES:PC_KEY_NAMES;
    uint32_t end=type?PC_UNKNOWN_KEY:PC_DEVICE_NAMES;
    for (uint32_t p=first;p<end;p+=PC_BINDING_BYTES) {
        if (!strcmp(name,fc_game_pointer(fc_get_u32(p)))) {
            *code=fc_get_u32(p+4);
            return 1;
        }
    }
    return 0;
}

/* Reproduce PC text mode on both hosts. Keep lone CR bytes, translate
   CRLF to one byte and leave Ctrl-Z at EOF for both player sets. */
static int cfg_key_line(FILE *file,char text[FC_KEY_CHUNK]) {
    unsigned used=0;
    memset(text,0xff,FC_KEY_CHUNK);
    while (used<FC_KEY_CHUNK-1) {
        int ch=fgetc(file);
        if (ch==EOF) break;
        if (ch==0x1a) {
            ungetc(ch,file);
            break;
        }
        if (ch=='\r') {
            int next=fgetc(file);
            if (next=='\n') ch=next;
            else if (next!=EOF) ungetc(next,file);
        }
        text[used++]=(char)ch;
        if (ch=='\n') break;
    }
    text[used]=0;
    return used!=0;
}

/* Use the game's case-resolved, read-only stream. Keep each complete set
   private until all rows pass, including the last row without a newline.
   Limit work on a corrupt file with no line breaks. */
void fc_config_load_bindings(void) {
    static const char *const names[]={
        "loaded","missing","empty","absent","incomplete","invalid","read-error"
    };
    FILE *file=fc_game_open("controls.txt");
    unsigned reads=0;
    for (unsigned player=0;player<PC_INPUT_PLAYERS;player++) {
        fc_key_set set={0};
        fc_key_source source=FC_KEYS_MISSING;
        if (file) {
            while (set.rows<FC_KEY_ROWS && reads<256) {
                ++reads;
                char text[FC_KEY_CHUNK];
                if (!cfg_key_line(file,text)) break;
                fc_key_chunk(&set,text,cfg_key_lookup);
            }
            source=fc_key_result(&set,player);
            if (ferror(file) || (reads==256 && set.rows<FC_KEY_ROWS)) source=FC_KEYS_READ_ERROR;
            if (player && fc_key_sources[0]==FC_KEYS_EMPTY) source=FC_KEYS_EMPTY;
        }
        fc_key_sources[player]=source;
        uint32_t dest=pc_key_row(player,0);
        if (source==FC_KEYS_LOADED) {
            for (unsigned i=0;i<FC_KEY_ROWS;i++) {
                fc_set_u32(dest+PC_BINDING_BYTES*i,set.keys[i].type);
                fc_set_u32(dest+PC_BINDING_BYTES*i+4,set.keys[i].code);
            }
        } else {
            /* Only the first player's keyboard preset uses the arrows. */
            uint32_t preset=fc_get_u32(CFG_PRESETS+4*player);
            uint32_t base=pc_key_preset(player,preset);
            for (unsigned i=0;i<2*PC_PRESET_ROWS;i++)
                fc_set_u32(dest+4*i,fc_get_u32(base+4*i));
            if (!player && !preset)
                for (unsigned i=0;i<FC_KEY_ROWS;i++) fc_set_u32(dest+PC_BINDING_BYTES*i+4,fc_preview_keys[i]);
        }
    }
    if (file) fc_game_close(file);
    else fprintf(stderr,"keyboard defaults=preview reason=no-controls-file\n");
    fprintf(stderr,"keyboard import p1=%s p2=%s\n",names[fc_key_sources[0]],names[fc_key_sources[1]]);
}

/* Progress is a packed profile shared by menus, replay and missions.
   A new game keeps preference bytes and the reserved regions untouched. */
void fc_config_reset_progress(int restore_audio) {
    fc_set_u8(PC_SAVE_MODE,FC_MENU_CAMPAIGN);
    fc_set_u8(PC_SAVE_PA,1);
    fc_set_u8(PC_SAVE_CW,0);
    fc_set_u8(PC_SAVE_UNLOCKED,0);
    for (unsigned group=0;group<3;group++) fc_set_u8(PC_SAVE_REWARDS+group,0);
    for (unsigned slot=0;slot<FC_ASSAULT_SLOTS;slot++) {
        fc_set_u8(PC_SAVE_RANK+slot,0);
        fc_set_u8(PC_SAVE_SELECTED+slot,0);
    }
    fc_set_u32(PC_PLAYER_COUNT,1);
    fc_set_u8(PC_SAVE_PLAYERS,1);
    for (unsigned player=0;player<PC_INPUT_PLAYERS;player++) {
        fc_set_u8(PC_SAVE_OPTION+player,1);
        fc_set_u8(PC_SAVE_GUN+player,0);
        fc_set_u8(PC_SAVE_HEAVY+player,16);
        fc_set_u8(PC_SAVE_SPECIAL+player,32);
    }
    fc_set_u8(PC_SAVE_COMPLETE,0);
    fc_set_u32(PC_MENU_ACTION,0);
    if (restore_audio) {
        const FcInstallLevels levels=fc_install_settings()->levels;
        fc_set_u8(PC_SAVE_EFFECTS,levels.effects);
        fc_set_u8(PC_SAVE_MUSIC,levels.music);
        fc_set_u8(PC_SAVE_EFFECTS+2,levels.movie);
        fc_set_effects_volume(levels.effects);
        fc_set_music_volume(levels.music);
        fc_set_movie_volume(levels.movie);
        fc_set_u8(PC_PROGRESS+40,fc_get_u8(PC_DISPLAY_DESATURATE));
    }
}

uint32_t fc_config_mission_path(uint32_t name) {
    for (unsigned media=0;media<2;media++) {
        uint32_t path=fc_config_data_path(media?FC_PATH_MEDIA_MISSIONS:FC_PATH_MISSIONS,name);
        if (fc_game_exists(fc_game_pointer(path))) return path;
    }
    fc_explain(FC_MISSING_MISSION);
    return 0;
}
