/* Class 95 mission regions. The camera and actor service use the same
   dimensions but different boundary rules and independent flag bits. */
#ifndef FC_NATIVE_REGION_H
#define FC_NATIVE_REGION_H
#include "gameplay/actors/actor_class.h"
#include "rendering/effects/native_generation.h"
#include "math/native_integer.h"

enum {
    FC_REGION_RETIRE_ACTOR=1, FC_REGION_REPEAT=2, FC_REGION_CHECK_PLAYER=4,
    FC_REGION_DISABLED=0x10, FC_REGION_CAMERA=0x40,
    FC_REGION_COMMAND=124, FC_REGION_PLAYER_FILTER=UINT16_MAX,
    FC_REGION_SCRIPT_MASK=0x7fff, FC_REGION_RETRY_TICKS=600
};

/* Message 124 uses the entire argument. Re-enabling clears the delay
   without cancelling a pending removal. */
enum FcRegionCommand { FC_REGION_DISABLE, FC_REGION_ENABLE, FC_REGION_REMOVE };
static inline enum FcRegionCommand fc_region_command(uint32_t value) {
    if (value==0) return FC_REGION_DISABLE;
    if (value==1) return FC_REGION_ENABLE;
    return FC_REGION_REMOVE;
}

/* Authored lengths are halved toward zero. Stored centers omit eight
   low world bits and half-extents omit four. */
static inline int32_t fc_region_half_extent(int16_t length) {
    return length/2;
}
static inline uint32_t fc_region_center(int16_t center) {
    return (uint32_t)center<<8;
}
static inline uint32_t fc_region_extent(int16_t half) {
    return (uint32_t)half<<4;
}

/* Contact tests the sign after both wrapping subtractions. The camera
   compares the signed gap against the signed extent and accepts equality.
   At overflow, changing one of these into the other also changes admission. */
typedef struct { uint32_t gap,extent; int inside; } FcRegionAxis;
static inline FcRegionAxis fc_region_contact_axis(uint32_t point,int16_t center,
                                                  int16_t half,uint32_t radius) {
    uint32_t extent=fc_region_extent(half);
    uint32_t gap=fc_magnitude32(fc_region_center(center)-point)-extent-radius;
    return (FcRegionAxis){gap,extent,(int32_t)gap<0};
}
static inline FcRegionAxis fc_region_camera_axis(uint32_t gap,int16_t half) {
    uint32_t extent=fc_region_extent(half);
    return (FcRegionAxis){gap,extent,(int32_t)gap<=(int32_t)extent};
}

/* A filter of -1 takes the player path. Every other filter is signed,
   while the actor number keeps both tag bits and is unsigned. Only the
   later script argument loses bit 15. */
static inline int fc_region_matches(uint16_t number,int16_t filter) {
    return (int32_t)number==filter;
}
static inline int fc_region_candidate(uint8_t kind) {
    return kind!=FC_CLASS_PLAYER_PROXY && kind!=FC_CLASS_COMPOUND_PART;
}
typedef struct { uint32_t distance,sign; } FcRegionDistance;
static inline FcRegionDistance fc_region_distance(uint32_t dx,uint32_t dz) {
    uint32_t sign=fc_asr32(fc_magnitude32(dx)|fc_magnitude32(dz),31);
    return (FcRegionDistance){fc_selection_distance(dx,dz).distance,sign};
}
static inline int fc_region_nearer(FcRegionDistance candidate,uint32_t best) {
    return (int32_t)candidate.distance<(int32_t)best;
}

/* Equality reuses the saved actor for one last update. Only the low
   halfword of elapsed time participates in the subsequent store. */
static inline int fc_region_scan_due(uint16_t delay,uint32_t elapsed) {
    return (int32_t)elapsed>delay;
}
static inline uint16_t fc_region_countdown(uint16_t delay,uint32_t elapsed) {
    return (uint16_t)(delay-elapsed);
}
static inline uint16_t fc_region_scan_interval(uint32_t random) {
    return FC_REGION_RETRY_TICKS+(random&63);
}

/* The post-callback flags decide whether this contact consumes the
   region. Keep the shifted byte used for the caller's flag test. */
typedef struct { uint8_t test,remove; } FcRegionContact;
static inline FcRegionContact fc_region_after_contact(uint8_t flags) {
    return (FcRegionContact){(uint8_t)~flags>>1,!(flags&FC_REGION_REPEAT)};
}
#endif
