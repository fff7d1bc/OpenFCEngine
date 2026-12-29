/* Mission transitions use zero-based slots and difficulties. The final
   completion marker is one greater than the last playable index. */
#ifndef FC_NATIVE_PROGRESSION_H
#define FC_NATIVE_PROGRESSION_H
#include <stdint.h>

enum {
    FC_MENU_ASSAULT=0, FC_MENU_CAMPAIGN=1, FC_LAX_SLOT=6,
    FC_CAMPAIGN_SLOTS=8, FC_ASSAULT_SLOTS=6, FC_ASSAULT_REQUIRED=5,
    FC_ASSAULT_LEVELS=10, FC_LAST_DIFFICULTY=FC_ASSAULT_LEVELS-1
};

/* The session's game type and menu's mode use different encodings. */
enum { FC_SESSION_ASSAULT=1 };
enum FcMissionPhase {
    FC_PHASE_OPEN=1, FC_PHASE_LOADING=2, FC_PHASE_PLAY=4, FC_PHASE_LEAVE=5,
    FC_PHASE_RETRY=6, FC_PHASE_SUCCESS=7, FC_PHASE_PAUSE=8,
    FC_PHASE_OUTRO=10, FC_PHASE_RESULT=11, FC_PHASE_ALT_RESULT=12,
    FC_PHASE_BOARD=13, FC_PHASE_RELOAD=14
};
enum FcMissionStatus {
    FC_STATUS_SUCCESS=0, FC_STATUS_DEFEAT=1, FC_STATUS_RETRY=2,
    FC_STATUS_LEAVE=3, FC_STATUS_OTHER=4
};

enum FcFinishAction {
    FC_FINISH_LEAVE, FC_FINISH_RETRY, FC_FINISH_RELOAD, FC_FINISH_OUTRO,
    FC_FINISH_COMPARE, FC_FINISH_OTHER
};
static inline enum FcFinishAction fc_finish_action(uint32_t phase) {
    switch (phase) {
    case FC_PHASE_LEAVE: return FC_FINISH_LEAVE;
    case FC_PHASE_RETRY: return FC_FINISH_RETRY;
    case FC_PHASE_RELOAD: return FC_FINISH_RELOAD;
    case FC_PHASE_SUCCESS: return FC_FINISH_OUTRO;
    case FC_PHASE_RESULT:
    case FC_PHASE_ALT_RESULT: return FC_FINISH_COMPARE;
    default: return FC_FINISH_OTHER;
    }
}

/* The board latches a loss on equality and advances the live level on a
   solo win. The later mission status is the opposite bit. Only Crime War
   interprets status zero as the condition for campaign advancement. */
static inline int fc_assault_won(uint32_t a,uint32_t b) {
    return a!=b;
}

#endif
