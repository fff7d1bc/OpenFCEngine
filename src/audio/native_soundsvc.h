#ifndef FC_NATIVE_SOUNDSVC_H
#define FC_NATIVE_SOUNDSVC_H
#include <stdint.h>

enum {
    FC_SOUND_GROUPS=130, FC_SOUND_UNASSIGNED=255,

    /* Registration accepts local aliases 1..69. Lookup takes an exclusive
       limit from each caller. At 70 the shared table overrides that limit. */
    FC_SOUND_EVENT_LIMIT=69, FC_SOUND_REQUEST_LIMIT=71,
    FC_SOUND_COMMON=70, FC_SOUND_ALIAS_LIMIT=130,
    FC_SOUND_PER_PLAYER=3, FC_SOUND_LIFETIME=30, FC_SOUND_BUDGET=8,
    FC_SOUND_MAX_ELAPSED=300
};

static inline int fc_sound_volume(int value) {
    return value<0 ? 0 : value>127 ? 127 : value;
}

typedef enum { FC_SOUND_SKIP, FC_SOUND_LOCAL, FC_SOUND_SHARED } FcSoundAlias;
FcSoundAlias fc_sound_alias(uint32_t event);
uint32_t fc_sound_header_priority(uint32_t priority);
uint32_t fc_sound_elapsed(uint32_t now,uint32_t previous);

/* A deferred channel spends an invocation before it can consume elapsed
   time. Expiry is distinct from the original signed remaining value. */
typedef struct {
    uint32_t remaining,deferral;
    int expired;
} FcSoundChannelStep;
FcSoundChannelStep fc_sound_channel_step(uint32_t remaining,uint32_t deferral,uint32_t elapsed);
#endif
