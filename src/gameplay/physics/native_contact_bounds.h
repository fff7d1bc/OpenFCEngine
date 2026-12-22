/* Shapes shared by pickup, walking, contact and moving support code. */
#ifndef FC_NATIVE_CONTACT_BOUNDS_H
#define FC_NATIVE_CONTACT_BOUNDS_H
#include "math/native_integer.h"

/* The open volume excludes both faces. Subtraction and magnitude wrap
   before the signed comparison, including the INT32_MIN difference. */
static inline int fc_inside_extent(uint32_t delta,uint32_t extent) {
    return (int32_t)fc_magnitude32(delta)<(int32_t)extent;
}

/* One compact box unit spans 16 world units. The extra radius is
   already in world units. Both faces are open. */
static inline int fc_contact_point_axis(uint32_t point,uint32_t center,
                                        uint32_t extent,uint32_t extra) {
    return fc_inside_extent(point-(center<<4),(extent<<4)+extra);
}

/* A lone box participates directly. On a compound model, box zero
   encloses the parts and must never produce a hit on its own. */
static inline unsigned fc_contact_first_box(uint32_t count) {
    return (int32_t)count>1;
}

enum FcBoxModels {
    FC_BOXES_NEITHER=0, FC_BOXES_FIRST=1, FC_BOXES_SECOND=2,
    FC_BOXES_BOTH=FC_BOXES_FIRST|FC_BOXES_SECOND
};
/* The returned mask puts the first model in the high half and the
   second model in the low half. Radial contact uses the bottom bit of
   each half. Part numbers count down from the top, including box zero. */
enum {
    FC_FIRST_RADIAL=1u<<16, FC_SECOND_RADIAL=1,
    FC_FIRST_PART_TOP=31, FC_SECOND_PART_TOP=15
};
static inline uint32_t fc_contact_part_shift(enum FcBoxModels model,uint32_t part) {
    return (model==FC_BOXES_FIRST ? FC_FIRST_PART_TOP : FC_SECOND_PART_TOP)-part;
}
static inline uint32_t fc_contact_single_hit(enum FcBoxModels model,uint32_t part) {
    if ((int32_t)part<0) return 0;
    uint32_t radial=model==FC_BOXES_FIRST ? FC_SECOND_RADIAL : FC_FIRST_RADIAL;
    return radial|(1u<<(fc_contact_part_shift(model,part)&31));
}

/* Each axis test reports its own target model from bit 31 down. */
static inline uint32_t fc_contact_projection_bit(uint32_t part) {
    return 1u<<((FC_FIRST_PART_TOP-part)&31);
}
/* Given a reverse hit, require the same pair in the forward projection.
   The second part's projection index and output shift advance separately.
   Keep both inputs because the live cursor can differ from its saved slot. */
typedef struct { uint32_t first,hits; } FcContactPair;
static inline FcContactPair fc_contact_confirm_pair(uint32_t forward,uint32_t first,
                                                     uint32_t second,uint32_t second_shift) {
    if (!(forward&fc_contact_projection_bit(second))) return (FcContactPair){0,0};
    uint32_t high=fc_contact_projection_bit(first);
    return (FcContactPair){high,high|(1u<<(second_shift&31))};
}

enum { FC_CONTACT_SLOTS=8 };
typedef struct { uint8_t slot, next; } FcContactInsert;
static inline FcContactInsert fc_contact_insert(uint8_t cursor) {
    return (FcContactInsert){cursor%FC_CONTACT_SLOTS,(uint8_t)(cursor+1)};
}
/* Scan physical slots from zero, even after the cursor has wrapped.
   The peer in a two-player session is a separate ninth candidate. */
static inline unsigned fc_contact_count(unsigned reported) {
    return reported>FC_CONTACT_SLOTS ? FC_CONTACT_SLOTS : reported;
}

/* The actor is carried only if it stayed on this support. Translation
   uses the new support position. Rotation then takes the difference
   between the rotated and original offsets from the previous tick. */
enum { FC_SUPPORT_UNSAMPLED=9999, FC_YAW_MASK=4095 };
typedef struct { uint32_t delta,position; } FcCarryAxis;
static inline FcCarryAxis fc_carry_axis(uint32_t rider,uint32_t previous,uint32_t current) {
    uint32_t delta=current-previous;
    return (FcCarryAxis){delta,rider+delta};
}
static inline uint32_t fc_carry_turn(int16_t previous,uint32_t heading) {
    return heading-(uint32_t)previous;
}
typedef struct { uint16_t combined, heading; } FcRiderHeading;
static inline FcRiderHeading fc_carry_heading(uint16_t rider,uint32_t turn) {
    uint16_t combined=(uint16_t)(rider+turn);
    return (FcRiderHeading){combined,combined&FC_YAW_MASK};
}
#endif
