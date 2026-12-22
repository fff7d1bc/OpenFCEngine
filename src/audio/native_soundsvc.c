#include "native_soundsvc.h"

FcSoundAlias fc_sound_alias(uint32_t event) {
    if (!event || event>=FC_SOUND_ALIAS_LIMIT) return FC_SOUND_SKIP;
    return event<FC_SOUND_COMMON?FC_SOUND_LOCAL:FC_SOUND_SHARED;
}

uint32_t fc_sound_header_priority(uint32_t priority) {
    return priority<1?1:priority>10?10:priority;
}

uint32_t fc_sound_elapsed(uint32_t now,uint32_t previous) {
    /* Subtract on the wrapping game clock before checking the sign. */
    uint32_t elapsed=now-previous;
    if ((int32_t)elapsed<0) return 0;
    return elapsed>FC_SOUND_MAX_ELAPSED?FC_SOUND_MAX_ELAPSED:elapsed;
}

FcSoundChannelStep fc_sound_channel_step(uint32_t remaining,uint32_t deferral,uint32_t elapsed) {
    if (!remaining) return (FcSoundChannelStep){0,deferral,0};
    if (deferral) return (FcSoundChannelStep){remaining,deferral-1,0};
    remaining-=elapsed;
    return (FcSoundChannelStep){remaining,0,(int32_t)remaining<=0};
}
