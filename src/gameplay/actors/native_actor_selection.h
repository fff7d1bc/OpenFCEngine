/* The selected array drives gameplay in both camera modes. Its order is
   roster order. Overflow narrows the range and repeats the whole pass. */
#ifndef FC_NATIVE_ACTOR_SELECTION_H
#define FC_NATIVE_ACTOR_SELECTION_H
#include "actor_class.h"
#include "gameplay/combat/native_health.h"

enum FcSelectionView { FC_ONE_CENTER, FC_TWO_CENTERS };
enum {
    FC_SELECTION_NORMAL=200, FC_SELECTION_PAIRED=254, FC_SELECTION_EXTENDED=300,
    FC_SELECTION_RADIUS=0x38000, FC_SELECTION_STEP=0x4000, FC_SELECTION_STOP=0x20000,
    FC_SELECTION_NEAR=0x22000, FC_SELECTION_INTERVAL=300,
    FC_ACTOR_FORCE_ACTIVE=8, FC_ACTOR_PERIODIC=0x00100000, FC_ACTOR_SELECTED=0x20000000
};

/* A roster broadcast includes negative identities. Updates and inbox
   processing on the selected array require a positive identity. */
static inline int fc_roster_member(uint32_t id) {
    return id!=0;
}
static inline int fc_active_identity(uint32_t id) {
    return id && id<=INT32_MAX;
}

static inline unsigned fc_selection_capacity(enum FcSelectionView view,uint32_t mode,
                                             uint32_t configured_players) {
    if (mode==1) return FC_SELECTION_PAIRED;
    if (configured_players!=2) return FC_SELECTION_NORMAL;
    return view==FC_ONE_CENTER?FC_SELECTION_EXTENDED:FC_SELECTION_PAIRED;
}

static inline int fc_selection_near(uint32_t distance) {
    return (int32_t)distance<FC_SELECTION_NEAR;
}
static inline uint32_t fc_selection_closer(uint32_t first,uint32_t second) {
    return (int32_t)second<(int32_t)first?second:first;
}

typedef struct {
    uint32_t flags;
    int selected;
} FcActorAdmission;

/* The selected flag records a successful range test. The actor can still
   miss this update if its slot would overflow the array. Only entries in
   the final active list with positive IDs receive a tick. */
static inline FcActorAdmission fc_select_actor(uint32_t flags,uint32_t distance,uint32_t radius) {
    if ((flags&FC_ACTOR_FORCE_ACTIVE) || (int32_t)distance<(int32_t)radius)
        return (FcActorAdmission){(flags&~FC_ACTOR_HIT)|FC_ACTOR_SELECTED,1};
    return (FcActorAdmission){flags&~FC_ACTOR_SELECTED,0};
}

typedef struct { uint32_t radius; int restart; } FcSelectionRetry;
static inline FcSelectionRetry fc_tighten_selection(uint32_t radius) {
    uint32_t reduced=radius-FC_SELECTION_STEP;
    return (FcSelectionRetry){reduced,(int32_t)reduced>FC_SELECTION_STOP};
}

typedef struct { uint32_t deadline; int due; } FcSelectionTick;
static inline FcSelectionTick fc_selection_tick(uint32_t now,uint32_t deadline) {
    if ((int32_t)now<(int32_t)deadline) return (FcSelectionTick){deadline,0};
    return (FcSelectionTick){now+FC_SELECTION_INTERVAL,1};
}

static inline int fc_selection_script(uint32_t due,uint32_t flags) {
    return due && (flags&FC_ACTOR_PERIODIC);
}
static inline int fc_selection_candidate(uint32_t actor_class) {
    return actor_class!=FC_CLASS_CAPTURE;
}
#endif
