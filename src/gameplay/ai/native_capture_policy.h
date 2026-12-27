/* Admission, ownership and credit for contact with a capture point.
   A trigger pad has its own admission modes and distance comparison. */
#ifndef FC_NATIVE_CAPTURE_POLICY_H
#define FC_NATIVE_CAPTURE_POLICY_H
#include "gameplay/actors/actor_class.h"
#include "native_travel.h"

enum FcCaptureAdmission {
    FC_CAPTURE_REJECT, FC_CAPTURE_DIRECT, FC_CAPTURE_FLAT,
    FC_CAPTURE_CHECK_PLAYER, FC_CAPTURE_CHECK_OWNER
};
static inline enum FcCaptureAdmission fc_capture_admission(uint8_t kind) {
    switch (kind) {
    case FC_CLASS_ANIMATED: return FC_CAPTURE_DIRECT;
    case FC_CLASS_CAPTAIN: return FC_CAPTURE_FLAT;
    case FC_CLASS_PLAYER: return FC_CAPTURE_CHECK_PLAYER;
    case FC_CLASS_PLAYER_PROXY: return FC_CAPTURE_CHECK_OWNER;
    default: return FC_CAPTURE_REJECT;
    }
}

/* Slot admission compares every bit. Only the entrant is masked when
   testing for a personal captain capture. Scripts retain bit 14. */
enum { FC_CAPTURE_SCRIPT_MASK=0x7fff, FC_CAPTURE_SCRIPT_FLAG=0x100000 };
typedef struct { uint16_t slot,captain,script; } FcCaptureNumber;
static inline FcCaptureNumber fc_capture_number(uint16_t number) {
    return (FcCaptureNumber){number,number&0x3fff,number&FC_CAPTURE_SCRIPT_MASK};
}

/* Both radii are exclusive. The point checks the sign of a wrapping
   subtraction. The pad performs a signed comparison, even on overflow. */
enum FcCaptureSite { FC_CAPTURE_POINT, FC_CAPTURE_PAD };
typedef struct { uint32_t difference; int inside; } FcCaptureLimit;
static inline FcCaptureLimit fc_capture_limit(enum FcCaptureSite site,uint32_t distance,
                                              uint32_t radius) {
    uint32_t gap=distance-radius;
    int inside=site==FC_CAPTURE_POINT?(int)(gap>>31):(int32_t)distance<(int32_t)radius;
    return (FcCaptureLimit){gap,inside};
}

/* Admission checks the touching actor's team. Ownership is determined
   again after resolving a proxy, falling back to side two on mismatch.
   Both descriptor lookups are zero-based, while side is one-based. */
typedef struct { uint8_t side,opponent,index; } FcCaptureOwner;
static inline FcCaptureOwner fc_capture_owner(uint8_t first_team,uint8_t resolved_team) {
    unsigned side=fc_capture_side(first_team,resolved_team);
    return (FcCaptureOwner){side,2-side,side-1};
}
static inline uint8_t fc_capture_uv_shift(FcCaptureOwner owner,uint8_t value,uint8_t step) {
    return (uint8_t)(value+step*owner.side);
}

/* Read team membership immediately before credit. A captain match in
   single player is exclusive. Otherwise both matching slots receive
   credit, rechecking the second slot after a first award. */
enum FcCaptureRecipient { FC_CAPTURE_FIRST, FC_CAPTURE_SECOND, FC_CAPTURE_CAPTAIN };
enum { FC_CAPTURE_NO_TEAM=-1, FC_CAPTURE_PERSONAL_EVENT=6 };
typedef struct {
    void *context;
    int (*team)(void *,enum FcCaptureRecipient recipient); /* 0..255 or no team */
    void (*credit)(void *,enum FcCaptureRecipient recipient,unsigned points);
} FcCaptureScoring;
static inline void fc_capture_score(const FcCaptureScoring *scores,uint32_t players,uint8_t team) {
    if (players==1 && scores->team(scores->context,FC_CAPTURE_CAPTAIN)==team) {
        scores->credit(scores->context,FC_CAPTURE_CAPTAIN,1);
        return;
    }
    if (scores->team(scores->context,FC_CAPTURE_FIRST)==team)
        scores->credit(scores->context,FC_CAPTURE_FIRST,1);
    if (scores->team(scores->context,FC_CAPTURE_SECOND)==team)
        scores->credit(scores->context,FC_CAPTURE_SECOND,1);
}

/* The trigger update consumes 400 as the first grant tick. Opening
   instead starts a clip before publishing mode one. */
enum FcGrantAction { FC_GRANT_IGNORE, FC_GRANT_OPEN, FC_GRANT_START_TIMER };
enum { FC_GRANT_READY=2 };
typedef struct { enum FcGrantAction action; uint8_t next; uint16_t timer; } FcGrant;
static inline FcGrant fc_grant_contact(uint8_t mode) {
    if (!mode) return (FcGrant){FC_GRANT_OPEN,1,0};
    if (mode==FC_GRANT_READY) return (FcGrant){FC_GRANT_START_TIMER,5,400};
    return (FcGrant){FC_GRANT_IGNORE,mode,0};
}
#endif
