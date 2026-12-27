/* Custom setup and recording use the same PC cells. Keep the reads,
   writes and calls at their respective menu and archive boundaries. */
#ifndef FC_REWRITE_SETUP_LAYOUT_H
#define FC_REWRITE_SETUP_LAYOUT_H
#include "rewrite_menu_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/weapons/native_weapon.h"

/* These campaign-only entries live in the Assault selection table.
   The last offset is the menu row within a shelf, not a weapon ID. */
static inline uint32_t pc_pa_fusion_flag(void) {
    return pc_menu_weapon_shelf(FC_WEAPON_HEAVY,FC_MENU_ASSAULT,0)+3;
}
static inline uint32_t pc_pa_plasma_flag(void) {
    return pc_menu_weapon_shelf(FC_WEAPON_SPECIAL,FC_MENU_ASSAULT,0)+2;
}

/* The order of these surviving session words is part of the recording. */
static const unsigned fc_carry_words[]={25,26,27,28,40,41,42,43};
enum { FC_CARRY_COUNT=sizeof fc_carry_words/sizeof *fc_carry_words };
static inline uint32_t pc_session_carry(uint32_t world,unsigned index) {
    return world+4*fc_carry_words[index];
}
#endif
