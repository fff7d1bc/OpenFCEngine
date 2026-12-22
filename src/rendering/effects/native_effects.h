/* Shared PC effect rules. The two RGB ramps on a glow are independent.
 * A point receives caller-selected steps from its particle emitter. */
#ifndef FC_NATIVE_EFFECTS_H
#define FC_NATIVE_EFFECTS_H
#include <stdint.h>

typedef struct {
    uint32_t (*read)(uint32_t address,unsigned width);
    void (*write)(uint32_t address,unsigned width,uint32_t value);
} FcEffectFields;

typedef struct { uint32_t rate,remainder; } FcEffectSlope;
typedef struct { uint32_t amount,negative_product; } FcGlowStep;
typedef struct { uint32_t sum; int reached; } FcColorChange;
typedef struct {
    uint32_t dy,dz,growth;
    uint16_t old_radius;
} FcGlowMovement;
typedef struct {
    uint32_t budget;
    unsigned lane;
    uint8_t before,after;
    int exhausted;
} FcFade;

int fc_valid_period(uint16_t period);
FcEffectSlope fc_effect_slope(int delta,uint16_t period);
FcGlowStep fc_glow_step(uint16_t rate,uint32_t ticks);
FcGlowMovement fc_move_glow(const FcEffectFields *fields,uint32_t node,uint32_t scaled_time);
FcColorChange fc_change_color(uint8_t current,uint32_t delta,uint8_t limit);
uint8_t fc_particle_limit(uint8_t flags,unsigned lane,int reverse);
FcFade fc_fade_point(const FcEffectFields *fields,uint32_t point,uint32_t budget);
#endif
