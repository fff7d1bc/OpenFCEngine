#ifndef FC_NATIVE_ANGLES_H
#define FC_NATIVE_ANGLES_H
#include <stdint.h>

/* Phase is a 12-bit turn. Samples are unsigned quarter-wave
 * magnitudes in 16.16 units, including +1 at the upper endpoint. */
typedef struct { uint32_t sine,cosine; } FcSinCos;
FcSinCos fc_orient_wave(uint32_t sine,uint32_t cosine,unsigned quadrant);

/* Each bearing uses a different octant layout and precision. Preserve
 * the remainder and final operands as well as the angle in the PC ABI. */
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
uint32_t fc_bearing_high(uint32_t first,uint32_t second);
uint32_t fc_bearing_sector(unsigned sector,uint32_t offset);
#endif
