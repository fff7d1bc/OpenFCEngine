#ifndef FC_REWRITE_MENU_LAYOUT_H
#define FC_REWRITE_MENU_LAYOUT_H

#include "gameplay/missions/native_progression.h"

/* A panel can add a caption from the bitmap atlas. Button actions live
   in separate records, even though their field has the same offset. */
typedef enum {
    FC_MENU_CAPTION_NONE, FC_MENU_CAPTION_LEFT, FC_MENU_CAPTION_RIGHT
} FcMenuCaption;
enum { PC_MENU_PANEL_CAPTION=32 };

/* Buttons store a game action. No pointer is stored in the packed record. */
typedef enum {
    FC_MENU_NONE, FC_MENU_NEW, FC_MENU_LOAD, FC_MENU_SAVE,
    FC_MENU_HOST, FC_MENU_JOIN, FC_MENU_SETTINGS, FC_MENU_HELP, FC_MENU_QUIT,
    FC_MENU_PLAYERS, FC_MENU_MODE, FC_MENU_MOVIE, FC_MENU_START, FC_MENU_LEAVE,
    FC_MENU_GEAR_ONE, FC_MENU_GEAR_TWO, FC_MENU_DIFFICULTY_ONE,
    FC_MENU_DIFFICULTY_TWO, FC_MENU_MAP, FC_MENU_BRIEF, FC_MENU_LEVEL
} FcMenuAction;

/* The main menu, window events and the mission launcher share these
   records. An active menu can show a full-screen card instead of buttons. */
enum {
    PC_MENU_CARD=0x499a7c, PC_MENU_ACTIVE=0x499a9c, /* u8 */
    PC_MENU_ATLAS=0x499aa4, PC_MENU_PATH=0x4cdb00, PC_MENU_RESTORE=0x512064
};

enum {
    PC_MENU_RUNNING=0x486248, PC_MENU_MODE_ENABLED=0x4875e4, /* bytes */
    PC_MENU_PREFERENCES_RESULT=0x4995f8, PC_MENU_ACTION=0x499aa8,
    PC_MENU_BUTTON_BACKING=28, PC_MENU_BUTTON_ACTION=32, PC_MENU_BUTTON_DIRTY=40,
    PC_MENU_PANEL_BUTTONS=12, PC_MENU_PANEL_BUTTON_COUNT=16,
    PC_MENU_PANEL_ROWS=20, PC_MENU_PANEL_ROW_COUNT=24, PC_MENU_PANEL_BACKINGS=28
};

/* The startup tables, menu actions and live overlay all read
   these records. A page picks four panels. A button embeds a picture row
   eight bytes in, so its flags are at byte 24. */
enum {
    PC_MENU_BUTTON_BYTES=44, PC_MENU_BUTTON_ROW=8,
    PC_MENU_ROW_FLAGS=16, PC_MENU_BUTTON_FLAGS=PC_MENU_BUTTON_ROW+PC_MENU_ROW_FLAGS,
    PC_MENU_PAGE_BYTES=24, PC_MENU_MAP_PANEL=12,
    PC_MENU_CW_SOLO=0x4888c8, PC_MENU_CW_TWO=PC_MENU_CW_SOLO+PC_MENU_PAGE_BYTES,
    PC_MENU_PA_SOLO=PC_MENU_CW_TWO+PC_MENU_PAGE_BYTES,
    PC_MENU_PA_TWO=PC_MENU_PA_SOLO+PC_MENU_PAGE_BYTES,
    /* The two legacy network pages use the opposite mode order. */
    PC_MENU_PA_NETWORK=PC_MENU_PA_TWO+PC_MENU_PAGE_BYTES,
    PC_MENU_CW_NETWORK=PC_MENU_PA_NETWORK+PC_MENU_PAGE_BYTES
};

enum {
    PC_MENU_MAIN_BUTTONS=0x4877a8,
    PC_MENU_START_BUTTON=PC_MENU_MAIN_BUTTONS+11*PC_MENU_BUTTON_BYTES,
    PC_MENU_WEAPON_ARROWS=6, PC_MENU_GEAR_PER_PLAYER=PC_MENU_WEAPON_ARROWS+2,
    PC_MENU_GEAR_P1=0x487e88,
    PC_MENU_GEAR_P2=PC_MENU_GEAR_P1+PC_MENU_GEAR_PER_PLAYER*PC_MENU_BUTTON_BYTES,
    PC_MENU_LEVEL_BUTTONS=0x488848
};

/* A map panel has one button per stock map, then the movie button.
   The title and sidebar form a separate pair of picture rows. */
enum {
    PC_MENU_CW_PANEL=0x48878c, PC_MENU_PA_PANEL=0x488768,
    PC_MENU_CW_BUTTONS=0x4884a0, PC_MENU_PA_BUTTONS=0x488630,
    PC_MENU_CW_MOVIE=PC_MENU_CW_BUTTONS+FC_CAMPAIGN_SLOTS*PC_MENU_BUTTON_BYTES,
    PC_MENU_PA_MOVIE=PC_MENU_PA_BUTTONS+FC_ASSAULT_SLOTS*PC_MENU_BUTTON_BYTES,
    PC_MENU_PA_LAST_MAP=PC_MENU_PA_MOVIE-PC_MENU_BUTTON_BYTES,
    PC_MENU_CW_TITLE=0x488228, PC_MENU_PA_TITLE=0x488200
};

/* The six PA rows precede the campaign rows. A lookup by button
   uses an unsigned index. A selection from a save is a signed byte. */
enum {
    PC_MENU_ASSAULT_ROWS=0x488250, PC_MENU_MAP_BYTES=24,
    PC_MENU_CAMPAIGN_ROWS=PC_MENU_ASSAULT_ROWS+FC_ASSAULT_SLOTS*PC_MENU_MAP_BYTES,
    PC_MENU_PA_WEAPONS=0x487610, PC_MENU_CW_WEAPONS=0x487620
};
static inline uint32_t pc_menu_map_row(int campaign,uint32_t index) {
    return (campaign?PC_MENU_CAMPAIGN_ROWS:PC_MENU_ASSAULT_ROWS)+PC_MENU_MAP_BYTES*index;
}
/* Three groups of five choices. PA always uses its single unlock table. */
static inline uint32_t pc_menu_weapon_shelf(unsigned group,int campaign,uint32_t progress) {
    return (campaign?PC_MENU_CW_WEAPONS+15u*progress:PC_MENU_PA_WEAPONS)+5u*group;
}

/* The two loadout panels each contain three weapon icons, the matching
   cards, then a Hard/Normal/Easy row. Choices are signed halfwords. */
enum {
    PC_MENU_CHOICE_COUNT=12, PC_MENU_ROW_CHOICE=14, PC_MENU_ROW_BYTES=20,
    PC_MENU_LEVEL=0x488800, PC_MENU_LEVEL_SIDE=PC_MENU_LEVEL+PC_MENU_ROW_BYTES,
    PC_MENU_WEAPON_ICONS=0x487c48, PC_MENU_LOADOUT_BYTES=224,
    PC_MENU_CARD_OFFSET=3*PC_MENU_ROW_BYTES,
    PC_MENU_DIFFICULTY_P1=PC_MENU_WEAPON_ICONS+6*PC_MENU_ROW_BYTES,
    PC_MENU_DIFFICULTY_P2=PC_MENU_DIFFICULTY_P1+PC_MENU_LOADOUT_BYTES
};
static inline uint32_t pc_menu_sidebar(int campaign) {
    return (campaign?PC_MENU_CW_TITLE:PC_MENU_PA_TITLE)+PC_MENU_ROW_BYTES;
}
static inline uint32_t pc_menu_weapon_icon(unsigned player,unsigned group) {
    return PC_MENU_WEAPON_ICONS+PC_MENU_LOADOUT_BYTES*player+PC_MENU_ROW_BYTES*group;
}

static inline uint32_t pc_menu_status_row(unsigned player) {
    return pc_menu_weapon_icon(player,0)+10*PC_MENU_ROW_BYTES;
}

/* Two parallel arrays indexed by player, then gun/heavy/special. A press
   marks a row pending even if the search wraps to the same weapon.
   The separate change flag records the comparison used for commit and sound. */
enum {
    PC_MENU_WEAPON_ICON_PTRS=0x488988,
    PC_MENU_WEAPON_PENDING=0x499ab0, PC_MENU_WEAPON_CHANGED=0x499ab8
};
static inline uint32_t pc_menu_weapon_slot(unsigned player,unsigned group) {
    return 3*player+group;
}
static inline uint32_t pc_menu_weapon_icon_pointer(unsigned slot) {
    return PC_MENU_WEAPON_ICON_PTRS+4*slot;
}

#endif
