#ifndef FC_NATIVE_ANGLES_H
#define FC_NATIVE_ANGLES_H
#include <stdint.h>

/* Phase is a 12-bit turn. Samples are unsigned quarter-wave
 * magnitudes in 16.16 units, including +1 at the upper endpoint. */
typedef struct { uint32_t sine,cosine; } FcSinCos;
FcSinCos fc_orient_wave(uint32_t sine,uint32_t cosine,unsigned quadrant);

/* Samples in the quarter-wave table are magnitudes at half scale.
   Both destinations may name the same word. Publish cosine last. */
void fc_sincos(uint32_t phase,const volatile uint16_t *quarter,
               volatile uint32_t *sine,volatile uint32_t *cosine);
uint32_t fc_sine_value(uint32_t phase,const volatile uint16_t *quarter);

/* Short and fine bearings use different octant layouts and precision. */
typedef struct {
    uint32_t quotient,remainder;
} FcShortRatio;
typedef struct {
    uint32_t numerator,reciprocal;
    unsigned sector;
    int inverted;
} FcBearingRatio;
uint32_t fc_angle_magnitude(uint32_t value);
int fc_steeper(uint32_t x,uint32_t y);
FcShortRatio fc_short_ratio(uint32_t minor,uint32_t major);
FcBearingRatio fc_bearing_ratio(uint32_t x,uint32_t y);
uint32_t fc_bearing_sector(unsigned sector,uint32_t offset);

/* A full turn spans 256 coarse units or 2^24 fine units. The signed
   interpolation index can land beyond either end of the central knots.
   The anchor must point inside the larger table, including its neighbors. */
uint32_t fc_coarse_heading(uint32_t x,uint32_t y);
uint32_t fc_heading(uint32_t x,uint32_t y,const volatile uint32_t *knots);
#endif
