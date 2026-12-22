#ifndef FC_NATIVE_GAMEEVENTS_H
#define FC_NATIVE_GAMEEVENTS_H
#include <stdbool.h>
#include <stdint.h>
#include "math/native_integer.h"
#include "gameplay/combat/native_lock.h"
#include "actor_dispatch_rules.h"

/* Class 21 retains -1 and -2. More negative headings request a yaw
   limit and store the magnitude, including the 0x8000 bit pattern. */
typedef struct { uint16_t home; bool limit_yaw; } FcSocketHeading;
static inline FcSocketHeading ev_socket_heading(int16_t authored) {
    bool limit=authored < -2;
    return (FcSocketHeading){(uint16_t)(limit ? -authored : authored),limit};
}

/* Detached parts skip the second write, keeping any existing 0x200000.
   Either detachment or control bit 6 clears the two actor flags that
   would break a player's lock. */
typedef struct {
    uint32_t first, linked;
    bool attached, clear_lock_loss;
} FcSocketFlags;
static inline FcSocketFlags ev_socket_flags(uint32_t actor,uint8_t control) {
    bool attached=fc_part_attached(control);
    uint32_t first=actor|0x800000u;
    return (FcSocketFlags){first,first|0x200000u,attached,!attached || (control&0x40)};
}
static inline uint32_t ev_socket_lock_flags(uint32_t actor,bool clear_lock_loss) {
    return clear_lock_loss ? actor&~(uint32_t)FC_LOCK_LOST : actor|1u;
}

static inline uint32_t ev_socket_rate(int32_t authored) {
    /* The first step truncates toward zero. It must precede the shift. */
    return fc_asr32((uint32_t)(authored/218),4);
}

static inline uint32_t ev_endpoint_product(uint32_t offset,uint32_t scale) {
    /* Coordinates lose four fractional bits before the 32-bit product.
     * The caller uses product bit seven for the final guest carry. */
    return fc_asr32(offset,4)*scale;
}
#endif
