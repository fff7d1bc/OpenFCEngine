#ifndef FC_NATIVE_LOCK_H
#define FC_NATIVE_LOCK_H
#include <stdint.h>
/* One player lock. Actor references are opaque identifiers. */
enum { FC_LOCK_RADIUS=0x18000,FC_LOCK_PICK=0xf9ee,FC_LOCK_KEEP=0xe804,
       FC_LOCK_INELIGIBLE=0x20005,FC_LOCK_LOST=0x20001 };

typedef struct {
    uint32_t dot,scale,magnitude,projection;
} FcLockProjection;
int fc_lock_less(uint32_t a,uint32_t b);
int fc_lock_axis(uint32_t delta,uint32_t limit);
enum FcFacingTest { FC_LOCK_UNRESTRICTED, FC_LOCK_NEAR, FC_LOCK_TEST_DIRECTION };
enum FcFacingTest fc_lock_facing(uint32_t distance,uint32_t cutoff);
FcLockProjection fc_lock_project(uint32_t distance,uint32_t dx,uint32_t dz,
                                 uint32_t facing_x,uint32_t facing_z);

/* A probe can change the active list, so the scan rereads count after
   each candidate. The radius stays fixed. Only a strictly shorter
   nonnegative distance replaces the current best. */
typedef struct {
    uint32_t (*count)(void);
    uint32_t (*candidate)(uint32_t index);
    uint32_t (*team)(uint32_t actor);
    uint32_t (*identity)(uint32_t actor);
    uint32_t (*flags)(uint32_t actor);
    uint32_t (*range)(uint32_t source,uint32_t target,uint32_t index,uint32_t best,
                      uint32_t maximum,uint32_t cutoff,uint32_t team,uint32_t flags);
} FcLockList;
typedef struct { uint32_t winner,examined,count; } FcLockScan;

FcLockScan fc_scan_locks(const FcLockList *list,uint32_t source,uint32_t exclude,
                         uint32_t maximum,uint32_t cutoff);

enum { FC_LOCK_CYCLE=0, FC_LOCK_AUTOMATIC=1 };
typedef struct { int remember_current,clear_on_success; } FcLockCycle;
FcLockCycle fc_lock_cycle(uint8_t automatic,uint32_t current);

/* Probe only as far as necessary. A dead actor or a reused slot must
   never reach the range test. Handles have no meaning outside the caller. */
typedef struct { uint32_t current,recorded; } FcLockIdentity;
typedef struct {
    uint32_t (*flags)(uint32_t slot);
    FcLockIdentity (*identity)(uint32_t player,uint32_t slot);
    uint32_t (*range)(uint32_t actor,uint32_t player,uint32_t slot);
} FcLockProbe;
int fc_lock_expired(const FcLockProbe *probe,uint32_t actor,uint32_t player,uint32_t target);
#endif
