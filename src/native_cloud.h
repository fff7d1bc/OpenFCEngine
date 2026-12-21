#ifndef FC_NATIVE_CLOUD_H
#define FC_NATIVE_CLOUD_H
#include <stdint.h>
#include "native_effects.h"
uint32_t fc_effect_duration(uint32_t fixed);

/* A cell carries its draw size above a 13-bit clock. Zero in the
   clock disables timed retirement. A zero size draws as one. */
enum {
    FC_CLOUD_SIZE_SHIFT=13, FC_CLOUD_TIME_MASK=(1u<<FC_CLOUD_SIZE_SHIFT)-1,
    FC_CLOUD_SIZE_MASK=UINT16_MAX^FC_CLOUD_TIME_MASK,
    FC_CLOUD_SIZE_MAX=FC_CLOUD_SIZE_MASK>>FC_CLOUD_SIZE_SHIFT,
    FC_CLOUD_LIMIT=700, FC_CLOUD_SKIP_FLOOR=2
};
static inline unsigned fc_cloud_size(uint16_t packed) {
    unsigned size=packed>>FC_CLOUD_SIZE_SHIFT;
    return size?size:1;
}
static inline unsigned fc_cloud_blend(uint8_t mode) {
    return (mode&16)?2u:(mode&32)?3u:1u;
}
typedef struct { uint32_t remaining; uint16_t packed; int expired; } FcCloudAge;
FcCloudAge fc_cloud_age(uint16_t packed,uint32_t elapsed);

/* Stagger colour and floor queries by the cell's index in this visit.
   The colour step accounts for all four frames at once. */
enum { FC_CLOUD_TINT_PERIOD=4, FC_CLOUD_FLOOR_PERIOD=8 };
static inline int fc_cloud_tint_due(uint32_t phase) {
    return !(phase&(FC_CLOUD_TINT_PERIOD-1));
}
static inline int fc_cloud_floor_due(uint32_t phase) {
    return !(phase&(FC_CLOUD_FLOOR_PERIOD-1));
}
static inline FcGlowStep fc_cloud_tint_step(uint16_t rate,uint32_t elapsed) {
    return fc_glow_step(rate,elapsed*FC_CLOUD_TINT_PERIOD);
}
enum FcCloudTintMode { FC_CLOUD_RGB, FC_CLOUD_BUDGET, FC_CLOUD_REVERSIBLE };
typedef struct {
    enum FcCloudTintMode mode;
    int red,green,blue;   /* Direction relative to each authored rate, or zero to hold. */
} FcCloudTint;
enum FcCloudTintMode fc_cloud_tint_mode(uint8_t flags);
FcCloudTint fc_cloud_tint(uint8_t flags,uint8_t mask);

uint32_t fc_cloud_component(uint32_t axis,uint32_t scale);
uint32_t fc_cloud_random_magnitude(uint32_t random,uint32_t bound);
uint32_t fc_cloud_rate(uint32_t scale,uint32_t reciprocal);
uint32_t fc_cloud_interpolate(uint32_t base,uint32_t delta,uint32_t random);

typedef struct {
    uint32_t velocity,delta;
} FcCloudMotion;
uint32_t fc_cloud_ticks(uint32_t units);
FcCloudMotion fc_cloud_motion(int16_t velocity,int16_t target,int16_t weight,
                              uint32_t gravity,uint32_t step);

uint32_t fc_cloud_gravity(uint32_t speed,int8_t ratio);
uint32_t fc_cloud_inherit(uint32_t v,uint32_t scale);
uint32_t fc_cloud_spin(uint32_t v,uint32_t span);
#endif
