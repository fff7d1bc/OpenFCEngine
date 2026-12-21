/* Player losses and the Precinct Assault reset. Expiry is separate from
   active play. A tick spent waiting cannot also move or fire. */
#ifndef FC_NATIVE_RECOVERY_H
#define FC_NATIVE_RECOVERY_H
#include <stdint.h>

enum {
    FC_RECOVERY_HIDDEN=0x800000, FC_RECOVERY_WAIT=0xa5,
    FC_RECOVERY_NORMAL=1200, FC_RECOVERY_BRIEF=150
};
typedef struct { uint16_t remaining; int spent; } FcPlayerCountdown;
static inline FcPlayerCountdown fc_recovery_countdown(uint16_t prior,uint32_t elapsed) {
    if ((int16_t)prior<=0) return (FcPlayerCountdown){prior,0};
    return (FcPlayerCountdown){(uint16_t)(prior-elapsed),1};
}

/* Preserve the sign and first write of the requested heading for the
   adapter. The sign selects the form, including the -32768 case. */
typedef struct { uint16_t heading; int alternate; } FcRespawnPose;
static inline FcRespawnPose fc_respawn_pose(int16_t requested) {
    return (FcRespawnPose){(uint16_t)(requested<0?-(int32_t)requested:requested),requested<0};
}

typedef struct { uint32_t first,second; int credited; } FcLossCredit;
static inline FcLossCredit fc_loss_credit(uint16_t source,uint16_t target,int single) {
    /* Mask only the resolved source. The target still contains its tags.
       Preserve the operand order for the caller's final comparison. */
    uint32_t number=source&0x3fff;
    return (FcLossCredit){single?target:number,single?number:target,number==target};
}

/* Enter and leave the wait on both actors. Other callbacks can modify
   flags while waiting, so clearing uses the latest value on each actor. */
static inline uint32_t fc_wait_flags(uint32_t flags,int waiting) {
    return waiting ? flags|FC_RECOVERY_WAIT : flags&~(uint32_t)FC_RECOVERY_WAIT;
}
static inline uint16_t fc_respawn_delay(uint8_t show_effects) {
    return show_effects?FC_RECOVERY_NORMAL:FC_RECOVERY_BRIEF;
}
#endif
