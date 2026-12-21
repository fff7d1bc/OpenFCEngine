/* Per-actor firing decisions, independent of the PC image. The clock
   covers one interval per update, including when a large tick crosses
   both a shot and the following rest. */
#ifndef FC_NATIVE_CADENCE_H
#define FC_NATIVE_CADENCE_H
#include <stdint.h>

enum {
    FC_CADENCE_ALTERNATE=0x20, FC_CADENCE_PRIORITY=0x40,
    FC_CADENCE_DISABLED=0x100, FC_CADENCE_REFRESH=0x4000,
    FC_CADENCE_NOTIFY_LOSS=0x8000, FC_CADENCE_SCRIPT_BLOCK=0x100000,
    FC_CADENCE_SCRIPT_NUMBER=0x3fff, FC_CADENCE_HALF_TURN=2048
};

/* The command classifier also observes the two skipped codes in this
   range. Other unknown commands bypass the classifier altogether. */
enum { FC_CADENCE_FIRST_COMMAND=30, FC_CADENCE_LAST_COMMAND=38 };
enum FcCadenceCommand {
    FC_CADENCE_ENABLE, FC_CADENCE_AIM, FC_CADENCE_SELECT, FC_CADENCE_SKIP
};
typedef struct { enum FcCadenceCommand command; int classified; } FcCadenceInstruction;
static inline FcCadenceInstruction fc_cadence_command(uint32_t code) {
    if (code<FC_CADENCE_FIRST_COMMAND || code>FC_CADENCE_LAST_COMMAND)
        return (FcCadenceInstruction){FC_CADENCE_SKIP,0};
    if (code==FC_CADENCE_FIRST_COMMAND) return (FcCadenceInstruction){FC_CADENCE_ENABLE,1};
    if (code<=35) return (FcCadenceInstruction){FC_CADENCE_AIM,1};
    if (code==FC_CADENCE_LAST_COMMAND) return (FcCadenceInstruction){FC_CADENCE_SELECT,1};
    return (FcCadenceInstruction){FC_CADENCE_SKIP,1};
}

/* The reserve is checked before consuming commands or touching timers.
   The signed test follows a wrapping subtraction. */
typedef struct { uint32_t available; int allowed; } FcCadenceRoom;
static inline FcCadenceRoom fc_cadence_room(uint32_t capacity,uint32_t active) {
    uint32_t available=capacity-active;
    return (FcCadenceRoom){available,(int32_t)available>=10};
}

/* Compare signed halfwords after storing and rereading elapsed time.
   The trigger is the authored interval, even when it is negative.
   A rest finishes a burst without queuing a shot on that same tick. */
enum FcCadenceAction { FC_CADENCE_WAIT, FC_CADENCE_SHOT, FC_CADENCE_REARM };
typedef struct {
    enum FcCadenceAction action;
    uint16_t remaining;
    int alternate;
} FcCadenceStep;
static inline FcCadenceStep fc_cadence_step(int16_t shots,int16_t ticks,int16_t trigger,
                                            uint16_t flags) {
    if (ticks<trigger) return (FcCadenceStep){FC_CADENCE_WAIT,(uint16_t)shots,0};
    if (shots<=0) return (FcCadenceStep){FC_CADENCE_REARM,0,0};
    return (FcCadenceStep){FC_CADENCE_SHOT,(uint16_t)(shots-1),(flags&FC_CADENCE_ALTERNATE)!=0};
}

/* Alternation subtracts the old byte from 1, including sockets outside
   the usual pair. Dispatch interprets the resulting byte as signed. */
static inline uint8_t fc_cadence_next_socket(uint8_t previous) {
    return (uint8_t)(1-previous);
}

/* Called only for a due shot or rest. Negative intervals draw once, even for -1.
   Keep the full random duration until the clock is written back. */
typedef uint32_t (*FcCadenceDraw)(void *,enum FcCadenceAction action,uint32_t span);
typedef struct { uint32_t ticks,half; int randomized; } FcCadenceDelay;
static inline FcCadenceDelay fc_cadence_delay(enum FcCadenceAction action,int16_t interval,
                                               FcCadenceDraw draw,void *context) {
    if (interval>=0) return (FcCadenceDelay){(uint32_t)interval,0,0};
    uint32_t span=0u-(uint32_t)interval;
    uint32_t half=span/2;
    return (FcCadenceDelay){draw(context,action,span)%span+half,half,1};
}

/* Only rearming clips leftover time, using the next shot's signed
   interval. Equality and smaller remainders skip the second store. */
static inline int fc_cadence_clip_remainder(int16_t ticks,int16_t next_shot) {
    return ticks>next_shot;
}

/* Countdown zero is still waiting. Only a strictly negative value
   starts a requested scan. An idle refresh stops at zero instead. */
enum FcCadenceScan { FC_CADENCE_COUNTING, FC_CADENCE_CLAMP, FC_CADENCE_SEARCH };
static inline enum FcCadenceScan fc_cadence_scan(int16_t countdown,int requested) {
    if (countdown>=0) return FC_CADENCE_COUNTING;
    return requested?FC_CADENCE_SEARCH:FC_CADENCE_CLAMP;
}

/* Retention and acquisition compare all 32 bits. The smaller actor
   number used by scripts cannot identify a reused actor slot. */
static inline int fc_cadence_same_generation(uint32_t live,uint32_t saved) {
    return live==saved;
}

/* A persistent search can retain a target on a miss. On a hit it must
   compare both the pointer and the generation before skipping the script
   and stores. Ordinary searches always publish their result. */
enum FcCadenceRetention {
    FC_CADENCE_CLEAR, FC_CADENCE_KEEP, FC_CADENCE_VERIFY, FC_CADENCE_PUBLISH
};
static inline enum FcCadenceRetention fc_cadence_retention(int found,uint8_t flags_high) {
    int persistent=(flags_high&(FC_CADENCE_REFRESH>>8))!=0;
    if (!found) return persistent?FC_CADENCE_KEEP:FC_CADENCE_CLEAR;
    return persistent?FC_CADENCE_VERIFY:FC_CADENCE_PUBLISH;
}

/* The lookup can run scripts that change both the policy and the target.
   Ask again after a miss. A pending shot without a target field bypasses
   this entire sequence, including validation. */
enum FcCadenceQuery {
    FC_CADENCE_VALIDATE, FC_CADENCE_MUST_REFRESH, FC_CADENCE_LOOKUP,
    FC_CADENCE_MAY_RETAIN, FC_CADENCE_HAS_TARGET
};
typedef int (*FcCadenceCheck)(void *,enum FcCadenceQuery);
static inline int fc_cadence_aim(uint8_t field,FcCadenceCheck check,void *context) {
    if (!field) return 1;
    if (check(context,FC_CADENCE_VALIDATE) && !check(context,FC_CADENCE_MUST_REFRESH)) return 1;
    if (check(context,FC_CADENCE_LOOKUP)) return 1;
    return check(context,FC_CADENCE_MAY_RETAIN) && check(context,FC_CADENCE_HAS_TARGET);
}
#endif
