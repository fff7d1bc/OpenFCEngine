#ifndef FC_NATIVE_PROPS_H
#define FC_NATIVE_PROPS_H
#include <stdint.h>

/* EX_EDIT_PROP takes a prop number, one of these commands and a value.
   A zero value removes the prop, pauses animation or hides it respectively. */
enum { FC_PROP_LIFETIME=25, FC_PROP_ANIMATION_RATE=26, FC_PROP_VISIBILITY=27 };
enum {
    FC_PROP_REFLECT=0x04, FC_PROP_PAUSED=0x08, FC_PROP_HIDDEN=0x10,
    FC_PROP_COUNTDOWN=0x20, FC_PROP_HAS_SOUND=0x40, FC_PROP_SWING=0x80,
    FC_PROP_HZ=300
};

/* Creation treats rate 1 specially. A script divides by the signed rate
   and stores just the low byte. Pausing keeps the old interval, even
   though a nonzero rate can also produce a zero interval. */
uint32_t fc_props_cadence(uint32_t rate);
typedef struct { uint32_t interval,remainder; int paused; } FcPropRate;
static inline FcPropRate fc_props_script_rate(int32_t rate) {
    if (!rate) return (FcPropRate){.paused=1};
    return (FcPropRate){(uint32_t)(FC_PROP_HZ/rate),(uint32_t)(FC_PROP_HZ%rate),0};
}

/* A running countdown subtracts the low three mission clock bits on
   each visit. The byte wraps before the expiry test. Changing frame
   triggers a fresh random delay after this byte has been stored. */
typedef struct { uint8_t remaining; uint32_t frame; } FcPropCountdown;
static inline FcPropCountdown fc_props_countdown(uint8_t ticks,uint8_t step,uint32_t frame) {
    uint8_t remaining=(uint8_t)(ticks-step);
    if (!remaining || remaining>240) frame=frame==1?0:1;
    return (FcPropCountdown){remaining,frame};
}

typedef struct { uint32_t bits,last; } FcPropMask;
FcPropMask fc_props_mask(uint32_t z,uint32_t x,uint32_t z0,uint32_t z1,uint32_t x0,uint32_t x1);
uint32_t fc_props_swing(uint32_t degrees);
uint32_t fc_props_scale(uint32_t amount,uint32_t draw);
uint32_t fc_props_cell_index(uint32_t x,uint32_t z,uint32_t columns);

typedef struct { uint32_t period,frame,value; } FcPropFrame;
unsigned fc_props_slot(uint32_t available);
FcPropFrame fc_props_frame(uint32_t now,uint32_t count,uint32_t rate,int reflect);
uint32_t fc_props_phase(uint32_t now,uint32_t speed);
uint32_t fc_props_offset(uint32_t phase,uint32_t amplitude);
#endif
