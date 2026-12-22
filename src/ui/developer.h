#ifndef FC_PREVIEW_DEVELOPER_H
#define FC_PREVIEW_DEVELOPER_H
#include <stdint.h>
enum {
    FC_DEV_PROTECT=1, FC_DEV_HEAL, FC_DEV_AMMO, FC_DEV_UNLIMITED,
    FC_DEV_POINTS, FC_DEV_ENEMY_POINTS, FC_DEV_FRIENDLY, FC_DEV_ENEMY,
    FC_DEV_CLEAR,
    /* Append new commands. Existing numbers are recorded in .fcr files. */
    FC_DEV_BOOST=10, FC_DEV_LAST=FC_DEV_BOOST
};
/* Recordings use a canonical positive decimal command, without padding. */
static inline unsigned fc_dev_recorded_action(const char *digits) {
    if(!digits || *digits=='0') return 0;
    unsigned id=0;
    for(;*digits;digits++) {
        if(*digits<'0' || *digits>'9') return 0;
        id=id*10u+(unsigned)(*digits-'0');
        if(id>FC_DEV_LAST) return 0;
    }
    return id;
}
/* UI/update calls must hold the guest machine lock, on its gameplay thread.
 * Player actions address local slot zero. No assist is persisted. */
int fc_dev_apply(unsigned action);
int fc_dev_on(unsigned action);
int fc_dev_boost_counts(unsigned counts[3]);
void fc_dev_reset(void);
void fc_dev_update(void);
void fc_dev_unlock(uint8_t p[68]);
/* Player damage and tank damage have separate protection checks. */
int fc_dev_block_player(uint32_t actor);
int fc_dev_block_tank(uint32_t actor);
#endif
