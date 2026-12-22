/* The PC tests the square first, then the circle, then the field of view.
   Range excludes the exact boundary. Facing admits an exact match. */
#include "native_lock.h"
#include "math/native_vector.h"
#include "math/native_integer.h"

int fc_lock_less(uint32_t a,uint32_t b) {
    return (a^0x80000000u)<(b^0x80000000u);
}
int fc_lock_axis(uint32_t delta,uint32_t limit) {
    if (fc_lock_less(limit,delta)) return 1;
    return fc_lock_less(delta,0u-limit)?-1:0;
}
enum FcFacingTest fc_lock_facing(uint32_t distance,uint32_t cutoff) {
    /* After the range test, an all-around scan and a very short
       distance each skip the direction read and its division. */
    if (!fc_lock_less(0xffff0000u,cutoff)) return FC_LOCK_UNRESTRICTED;
    return distance<=8 ? FC_LOCK_NEAR : FC_LOCK_TEST_DIRECTION;
}
FcLockProjection fc_lock_project(uint32_t distance,uint32_t dx,uint32_t dz,
                                 uint32_t facing_x,uint32_t facing_z) {
    /* Only reached for a positive distance greater than eight. Multiply
       the magnitude first so negative dots retain the PC rounding. */
    uint32_t dot=fc_fixed_product(dx,facing_x)+fc_fixed_product(dz,facing_z);
    uint32_t scale=0x80000000u/(distance>>1);
    uint32_t magnitude=fc_fixed_product(fc_magnitude32(dot),scale);
    return (FcLockProjection){dot,scale,magnitude,dot>>31?0u-magnitude:magnitude};
}

FcLockScan fc_scan_locks(const FcLockList *list,uint32_t source,uint32_t exclude,
                         uint32_t maximum,uint32_t cutoff) {
    uint32_t limit=maximum;
    FcLockScan scan={0,0,list->count()};
    while (fc_lock_less(scan.examined,scan.count)) {
        uint32_t target=list->candidate(scan.examined);
        uint32_t team=list->team(source);
        uint32_t other=list->team(target);
        if (other!=team && fc_lock_less(0,list->identity(target)) && target!=exclude && target!=source) {
            uint32_t flags=list->flags(target);
            if (!(flags&FC_LOCK_INELIGIBLE)) {
                uint32_t d=list->range(source,target,scan.examined,limit,maximum,cutoff,other,flags);
                /* Keep the first candidate on a tie. Every probe uses
                   the original radius, independent of the current best. */
                if (!(d>>31) && fc_lock_less(d,limit)) {
                    scan.winner=target;
                    limit=d;
                }
            }
        }
        ++scan.examined;
        scan.count=list->count();
    }
    return scan;
}

FcLockCycle fc_lock_cycle(uint8_t automatic,uint32_t current) {
    /* Cycling skips the current occupant even on a miss. An automatic
       search with no lock first discards any stale exclusion. */
    return (FcLockCycle){!automatic || !current,automatic!=0};
}

int fc_lock_expired(const FcLockProbe *probe,uint32_t actor,uint32_t player,uint32_t target) {
    if (!target) return 0;
    /* A retained lock tolerates flag 4, unlike a fresh selection. */
    if (probe->flags(target)&FC_LOCK_LOST) return 1;
    FcLockIdentity id=probe->identity(player,target);
    if (id.current!=id.recorded) return 1;
    return probe->range(actor,player,target)>>31;
}
