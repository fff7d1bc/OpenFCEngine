#ifndef FC_MENU_CHIME_H
#define FC_MENU_CHIME_H
#include "audio/menu_audio.h"

/* Samples 154 through 162 come from the installed PC menu sound bank.
   The player-count selector shares the ordinary click. */
typedef enum {
    FC_CHIME_PRESS, FC_CHIME_START, FC_CHIME_LEVEL, FC_CHIME_REJECT,
    FC_CHIME_OPTION, FC_CHIME_WEAPON, FC_CHIME_MODE, FC_CHIME_PLAYERS,
    FC_CHIME_UNCHANGED
} FcMenuChime;
static inline int fc_menu_chime(FcMenuChime event) {
    static const unsigned char samples[]={154,157,161,155,156,162,159,154,160};
    if ((unsigned)event>=sizeof samples) return 0;
    return fc_play_menu_sound(samples[event]);
}
#endif
