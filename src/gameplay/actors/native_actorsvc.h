#ifndef FC_NATIVE_ACTORSVC_H
#define FC_NATIVE_ACTORSVC_H
#include <stdint.h>
#include "actor_class.h"
#include "gameplay/combat/native_health.h"

/* Activation centers can ignore several different messages. The selector
   distinguishes those groups even when each returns the same empty result.
   Out-of-range methods delegate without selecting a group. */
enum FcCenterAction {
    FC_CENTER_SIZE, FC_CENTER_INIT, FC_CENTER_EMPTY, FC_CENTER_RELEASE,
    FC_CENTER_TICK, FC_CENTER_COMMON
};
enum { FC_CENTER_UNCLASSIFIED=UINT8_MAX };
typedef struct { enum FcCenterAction action; uint8_t selector; } FcCenterRoute;

static inline FcCenterRoute fc_center_route(uint32_t method) {
    switch (method) {
    case 1: return (FcCenterRoute){FC_CENTER_SIZE,0};
    case 2: return (FcCenterRoute){FC_CENTER_INIT,1};
    case 3: case 4: return (FcCenterRoute){FC_CENTER_EMPTY,2};
    case 5: return (FcCenterRoute){FC_CENTER_RELEASE,3};
    case 6: return (FcCenterRoute){FC_CENTER_TICK,4};
    case 10: case 11: return (FcCenterRoute){FC_CENTER_EMPTY,5};
    case 13: case 14: return (FcCenterRoute){FC_CENTER_EMPTY,6};
    case 7: case 8: case 9: case 12: return (FcCenterRoute){FC_CENTER_COMMON,7};
    default: return (FcCenterRoute){FC_CENTER_COMMON,FC_CENTER_UNCLASSIFIED};
    }
}

/* Actor handles are opaque. Read only the fields needed to decide this
   contact. A proxy and an attached part have different owner links. */
typedef struct {
    uint8_t (*actor_class)(uint32_t actor);
    uint8_t (*team)(uint32_t actor);
    uint16_t (*number)(uint32_t actor);
    uint32_t (*proxy_owner)(uint32_t proxy);
    uint32_t (*part_owner)(uint32_t part);
} FcShotActors;
enum FcShotDecision {
    FC_SHOT_ACCEPT, FC_SHOT_PARENT, FC_SHOT_SAME_TEAM, FC_SHOT_SAME_NUMBER, FC_SHOT_SOURCE
};
typedef struct {
    enum FcShotDecision decision;
    uint16_t detail;  /* class, team or unmasked number XOR on rejection */
} FcShotFilter;
enum {
    FC_SHOT_TRIGGER_PASS=8,
    FC_SHOT_NUMBER_MASK=0x3fff, FC_SHOT_PACKET_CHECK_TEAM=1, FC_SHOT_FALLOFF=1
};

/* Team exclusion applies only to another shot, even without a source.
   The source number ignores two tag bits. The final comparison uses
   the original source handle, never its parent. */
static inline FcShotFilter fc_shot_filter(const FcShotActors *actors,uint32_t shot,
                                           uint32_t source,uint32_t candidate) {
    if (source) {
        uint8_t kind=actors->actor_class(source);
        if ((kind==FC_CLASS_PLAYER_PROXY && actors->proxy_owner(source)==candidate) ||
            (kind==FC_CLASS_COMPOUND_PART && actors->part_owner(source)==candidate))
            return (FcShotFilter){FC_SHOT_PARENT,kind};
    }
    if (actors->actor_class(candidate)==FC_CLASS_SHOT) {
        uint8_t team=actors->team(candidate);
        if (team==actors->team(shot)) return (FcShotFilter){FC_SHOT_SAME_TEAM,team};
    }
    if (source) {
        uint16_t number=actors->number(candidate);
        uint16_t difference=number^actors->number(source);
        if (!(difference&FC_SHOT_NUMBER_MASK)) return (FcShotFilter){FC_SHOT_SAME_NUMBER,difference};
    }
    return (FcShotFilter){source==candidate?FC_SHOT_SOURCE:FC_SHOT_ACCEPT,0};
}

uint32_t fc_contact_cost(int16_t health,int16_t strength);

/* Spawn coordinates and the blast radius omit eight low world bits.
   Retain the separately rounded terms for nested area-effect services. */
static inline uint32_t fc_shot_world(int16_t value) {
    return (uint32_t)value<<8;
}
typedef struct { uint32_t x,y,z; } FcShotTerms;
FcShotTerms fc_shot_terms(uint32_t x,uint32_t y,uint32_t z);
typedef struct { uint32_t loss,remainder; } FcShotFalloff;
FcShotFalloff fc_shot_falloff(int16_t strength,uint32_t distance,int16_t range);

/* Only class 5 with an available terminal clip can intercept death.
   The first request starts it. Repeated requests restore one health
   without replaying the clip or its effects. */
enum FcTerminalState { FC_TERMINAL_READY, FC_TERMINAL_PLAYING, FC_TERMINAL_DONE };
enum FcTerminalAction { FC_TERMINAL_START, FC_TERMINAL_HOLD, FC_TERMINAL_DELEGATE };
enum { FC_TERMINAL_NO_CLIP=UINT8_MAX, FC_TERMINAL_HEALTH=1, FC_TERMINAL_ACTOR_FLAG=1 };
static inline enum FcTerminalAction fc_terminal_death(uint8_t state) {
    switch (state) {
    case FC_TERMINAL_READY: return FC_TERMINAL_START;
    case FC_TERMINAL_PLAYING: return FC_TERMINAL_HOLD;
    default: return FC_TERMINAL_DELEGATE;
    }
}

/* The clock's low bit can vary. Any extra event in the packet prevents
   completion. Recheck the live state only for a matching packet. */
static inline int fc_terminal_event(uint8_t actor_class,uint32_t packet) {
    return actor_class==FC_CLASS_ANIMATED && (packet==6 || packet==7);
}

enum {
    FC_ROUTE_CAN_FALL=0x2000, FC_ROUTE_PLATFORM=0x4000,
    FC_ROUTE_FALLING=0x40000000, FC_FALL_CLEAR_FLAGS=5,
    FC_FALL_DRAW_MASK=15, FC_FALL_ACCEPTED_COUNT=12
};
/* The two high route bits are a phase. Only phase zero consumes a
   draw. A new hit during the fall restores zero health. */
enum FcFallAdmission { FC_FALL_DRAW, FC_FALL_HOLD_ZERO, FC_FALL_SKIP };
static inline enum FcFallAdmission fc_fall_admission(unsigned phase) {
    if (!phase) return FC_FALL_DRAW;
    return phase==1?FC_FALL_HOLD_ZERO:FC_FALL_SKIP;
}
static inline int fc_fall_accepted(uint32_t draw) {
    return (draw&FC_FALL_DRAW_MASK)<FC_FALL_ACCEPTED_COUNT;
}
typedef struct { uint32_t rate; int repeat; } FcFallStep;
FcFallStep fc_fall_step(int16_t bank,uint32_t draw);

/* Classes 20 and 28 recognize the same methods. Their handlers differ
   in when they copy health, step a part and release a link. */
enum FcPartOwnerAction {
    FC_OWNER_SIZE, FC_OWNER_INIT, FC_OWNER_DRAW, FC_OWNER_TICK,
    FC_OWNER_DAMAGE, FC_OWNER_RELEASE, FC_OWNER_COMMON
};
enum FcPartOwnerAction fc_part_owner_action(uint32_t method);

enum { FC_PART_SPAWN_FLAG=0x10, FC_CARRIER_RELEASE_HEALTH=UINT16_MAX };
int fc_part_uses_cadence(uint8_t flags);
unsigned fc_carrier_socket(uint8_t flags);

/* Only the low damage-kind nibble passes to the new part. The factory
   filters two actor flags before the common initializer runs. */
static inline uint8_t fc_part_damage_kind(uint8_t kind) {
    return kind&15;
}
static inline uint32_t fc_part_inherited_flags(uint32_t flags) {
    return flags&~(0x80000000u|0x2000u);
}
static inline uint32_t fc_part_speed(int16_t units) {
    return (uint32_t)units<<8;
}

/* Both owners copy just the hit bit. The squad retains the test and
   set mask across continuations. The clear mask is fixed. */
static inline uint32_t fc_part_hit_flags(uint32_t parent,uint32_t child,uint32_t mask) {
    return (parent&mask)?child|mask:child&~(uint32_t)FC_ACTOR_HIT;
}

/* Signed descriptor rates truncate toward zero before halfword storage. */
static inline uint32_t fc_force_gain(int16_t input) {
    return (uint32_t)((int32_t)input*256/300);
}
static inline uint32_t fc_force_period(int16_t input) {
    return (uint32_t)((int32_t)input*300/256);
}
#endif
