#ifndef FC_NATIVE_SHAPE_H
#define FC_NATIVE_SHAPE_H
#include <stdint.h>

typedef struct {
    uint8_t count,vertex[4];
} FcDomeFace;

FcDomeFace fc_dome_face(uint32_t upper,uint32_t lower,int apex);
uint32_t fc_dome_component(uint32_t coordinate,uint32_t scale);

typedef struct {
    uint32_t attenuation,remainder,carry;
} FcRingFade;
FcRingFade fc_ring_fade(uint32_t duration,uint32_t peak);
int fc_ring_divisions(int requested);

uint32_t fc_ring_outer(uint32_t distance,uint32_t width,uint32_t flags);

typedef struct {
    uint32_t countdown,advance;
} FcRingClock;
typedef struct {
    uint32_t tile,row,column;
} FcRingTile;
FcRingClock fc_ring_clock(int16_t remaining);
FcRingTile fc_ring_tile(int16_t index,int16_t cycle,int16_t columns);
uint32_t fc_ring_rotate(uint32_t old,uint32_t rate,uint32_t elapsed);
uint32_t fc_ring_delta(uint32_t rate,uint32_t elapsed);

/* Pulse domes share these flags with the endpoint generator.
   HALF_COLUMN_STEPS changes the color gradient and the X angle limit.
   FORWARD removes the negative Z half and gates contacts by direction. */
enum {
    FC_DOME_HALF_COLUMN_STEPS=1, FC_DOME_POSITIVE_Y=2,
    FC_DOME_FORWARD=4, FC_DOME_USE_BASIS=8, FC_DOME_SHAPED=16
};

/* A patch reflects one generating arc into a pair of octants. */
typedef struct {
    uint16_t scale[3];
    uint8_t x,z;
} FcDomePatch;
unsigned fc_dome_patches(uint16_t radius,unsigned mode,FcDomePatch out[16]);
uint32_t fc_dome_gradient(unsigned start,unsigned end,int steps);
uint32_t fc_dome_depth(uint32_t first,uint32_t other);

typedef struct {
    uint32_t step,segments,octants,wrap;
} FcRingLayout;
FcRingLayout fc_ring_layout(int divisions,uint32_t flags);
uint32_t fc_ring_nearest(const uint32_t *depths,unsigned count);
uint32_t fc_ring_average(int16_t a,int16_t b,int16_t c,int16_t d);
uint32_t fc_ring_side(uint32_t channel,uint32_t extent);
#endif
