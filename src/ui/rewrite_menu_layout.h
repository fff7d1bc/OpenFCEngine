#ifndef FC_REWRITE_MENU_LAYOUT_H
#define FC_REWRITE_MENU_LAYOUT_H

#include "gameplay/missions/native_progression.h"

/* The startup tables, original button callbacks and live overlay all read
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

/* The two loadout panels each contain three weapon icons, the matching
   cards, then a Hard/Normal/Easy row. Choices are signed halfwords. */
enum {
    PC_MENU_CHOICE_COUNT=12, PC_MENU_ROW_CHOICE=14, PC_MENU_ROW_BYTES=20,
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
