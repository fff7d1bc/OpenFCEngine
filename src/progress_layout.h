/* The same 68 progress bytes travel through saves, recorded visits and
   the live menu. Opaque bytes stay in their original positions. */
#ifndef FC_PROGRESS_LAYOUT_H
#define FC_PROGRESS_LAYOUT_H
#include "native_progression.h"

enum {
    FC_SAVE_PA=0, FC_SAVE_CW=1, FC_SAVE_UNLOCKED=2, FC_SAVE_MODE=3,
    FC_SAVE_REWARDS=4,                 /* three weapon unlocks */
    FC_SAVE_RANK=7, FC_SAVE_SELECTED=13, /* one of each per PA slot */
    FC_SAVE_PLAYERS=19, FC_SAVE_OPTION=20, /* two player modifiers */
    FC_SAVE_GUN=22, FC_SAVE_HEAVY=24, FC_SAVE_SPECIAL=26,
    FC_SAVE_COMPLETE=36, FC_SAVE_EFFECTS=37, FC_SAVE_MUSIC=38,
    FC_SAVE_BYTES=68
};

static inline int fc_loadout_valid(uint32_t gun,uint32_t heavy,uint32_t special) {
    return (gun<=3 || gun==5) && (heavy==16 || (heavy>=18 && heavy<=21)) &&
           special>=32 && special<=36;
}

/* Session loadouts are full words. Keep the saved choice intact if a
   slot has not been initialized yet, including the inactive second player. */
static inline void fc_snapshot_loadout(uint8_t *p,unsigned player,
                                       uint32_t gun,uint32_t heavy,uint32_t special) {
    if (player>=2 || !fc_loadout_valid(gun,heavy,special)) return;
    p[FC_SAVE_GUN+player]=(uint8_t)gun;
    p[FC_SAVE_HEAVY+player]=(uint8_t)heavy;
    p[FC_SAVE_SPECIAL+player]=(uint8_t)special;
}
static inline int fc_progress_indices_valid(const uint8_t *p) {
    if (!p || p[FC_SAVE_PA]>=FC_ASSAULT_SLOTS || p[FC_SAVE_CW]>=FC_CAMPAIGN_SLOTS ||
        p[FC_SAVE_UNLOCKED]>FC_CAMPAIGN_SLOTS || p[FC_SAVE_MODE]>FC_MENU_CAMPAIGN ||
        p[FC_SAVE_PLAYERS]<1 || p[FC_SAVE_PLAYERS]>2 || p[FC_SAVE_COMPLETE]>1) return 0;
    for (unsigned i=0;i<FC_ASSAULT_SLOTS;++i)
        if (p[FC_SAVE_RANK+i]>FC_ASSAULT_LEVELS || p[FC_SAVE_SELECTED+i]>FC_LAST_DIFFICULTY)
            return 0;
    for (unsigned i=0;i<2;++i) {
        unsigned gun=p[FC_SAVE_GUN+i], heavy=p[FC_SAVE_HEAVY+i], special=p[FC_SAVE_SPECIAL+i];
        if (p[FC_SAVE_OPTION+i]>3 || !fc_loadout_valid(gun,heavy,special)) return 0;
    }
    return 1;
}

/* The developer menu and temporary Custom setup grant the same three
   weapons. Neither operation changes the equipped weapons. */
static inline void fc_grant_rewards(uint8_t *p) {
    for (unsigned i=0;i<3;i++) p[FC_SAVE_REWARDS+i]=1;
}
static inline void fc_unlock_progress(uint8_t *p) {
    if (!p) return;
    if (p[FC_SAVE_PA]>=FC_ASSAULT_SLOTS) p[FC_SAVE_PA]=0;
    if (p[FC_SAVE_CW]>=FC_CAMPAIGN_SLOTS) p[FC_SAVE_CW]=0;
    p[FC_SAVE_UNLOCKED]=FC_CAMPAIGN_SLOTS;
    fc_grant_rewards(p);
    for (unsigned i=0;i<FC_ASSAULT_SLOTS;i++) {
        p[FC_SAVE_RANK+i]=FC_ASSAULT_LEVELS;
        if (p[FC_SAVE_SELECTED+i]>FC_LAST_DIFFICULTY) p[FC_SAVE_SELECTED+i]=0;
    }
    p[FC_SAVE_COMPLETE]=1;
}
static inline int fc_all_options_available(const uint8_t *p) {
    if (!p || p[FC_SAVE_UNLOCKED]!=FC_CAMPAIGN_SLOTS) return 0;
    for (unsigned i=0;i<3;i++) if (!p[FC_SAVE_REWARDS+i]) return 0;
    /* The test setup includes the bonus map. Stock completion only checks
       the first five ranks. */
    for (unsigned i=0;i<FC_ASSAULT_SLOTS;i++)
        if (p[FC_SAVE_RANK+i]!=FC_ASSAULT_LEVELS) return 0;
    return 1;
}
static inline void fc_prepare_custom_slot(uint8_t *p,unsigned slot) {
    p[FC_SAVE_PA]=(uint8_t)slot;
    fc_grant_rewards(p);
    p[FC_SAVE_RANK+slot]=FC_ASSAULT_LEVELS;
    p[FC_SAVE_SELECTED+slot]=0;
}
#endif
