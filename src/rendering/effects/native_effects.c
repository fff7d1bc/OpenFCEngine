/* A short period turns a ramp off. The signed difference fits in
 * [-255,255] for a channel and [0,765] for the serial fade budget.
 * Rates are narrowed before deciding whether to exchange the bounds. */
#include "native_effects.h"
#include "math/native_vector.h"

int fc_valid_period(uint16_t period) {
    return period>=16 && period<=INT16_MAX;
}

FcEffectSlope fc_effect_slope(int delta,uint16_t period) {
    if (!fc_valid_period(period)) return (FcEffectSlope){0};
    int32_t n=delta*4096;
    return (FcEffectSlope){(uint32_t)(n/period),(uint32_t)(n%period)};
}

static uint32_t extend(uint16_t value) {
    return (value^32768u)-32768u;
}

FcGlowStep fc_glow_step(uint16_t rate,uint32_t ticks) {
    /* The product wraps at 32 bits. Division rounds toward zero,
     * including the interval -299 through -1. */
    uint32_t n=extend(rate)*ticks;
    uint32_t negative=n>>31;
    uint32_t amount=negative ? 0u-((0u-n)/300) : n/300;
    return (FcGlowStep){amount,negative};
}

FcGlowMovement fc_move_glow(const FcEffectFields *f,uint32_t node,uint32_t scaled_time) {
    /* Service gravity first. Motion uses the updated 16-bit Y velocity.
     * Position and radius use different fixed point scales. */
    uint32_t gravity=extend(f->read(node+0x9a,2));
    if (gravity) {
        uint32_t vy=f->read(node+0x96,2);
        f->write(node+0x96,2,vy+fc_shift_signed(gravity*scaled_time,12));
    }
    uint32_t dx=fc_shift_signed(extend(f->read(node+0x94,2))*scaled_time,8);
    uint32_t x=f->read(node+0x58,4);
    uint32_t y=f->read(node+0x5c,4);
    uint32_t z=f->read(node+0x60,4);
    f->write(node+0x58,4,x+dx);
    uint32_t dy=fc_shift_signed(extend(f->read(node+0x96,2))*scaled_time,8);
    f->write(node+0x5c,4,y+dy);
    uint32_t dz=fc_shift_signed(extend(f->read(node+0x98,2))*scaled_time,8);
    f->write(node+0x60,4,z+dz);
    uint32_t growth=fc_shift_signed(extend(f->read(node+0x66,2))*scaled_time,12);
    uint16_t radius=f->read(node+0x12,2);
    f->write(node+0x12,2,radius+growth);
    return (FcGlowMovement){dy,dz,growth,radius};
}

FcColorChange fc_change_color(uint8_t current,uint32_t delta,uint8_t limit) {
    /* Only moving channels test a limit. Equality counts as contact.
     * Discard overshoot even when the channel reverses direction. */
    uint32_t sum=delta+current;
    uint32_t value=sum^0x80000000u,end=limit^0x80000000u;
    return (FcColorChange){sum,delta && (delta>>31 ? value<=end : value>=end)};
}

uint8_t fc_particle_limit(uint8_t flags,unsigned lane,int reverse) {
    return reverse ? flags^(8u<<lane) : flags|(1u<<lane);
}

FcFade fc_fade_point(const FcEffectFields *f,uint32_t point,uint32_t budget) {
    /* Red gates the whole serial fade, including green and blue.
     * Spend the signed budget in BGR order and stop on equality. */
    uint8_t red=f->read(point+0x15,1);
    if (!red) return (FcFade){0};
    for (unsigned lane=2;;lane--) {
        uint32_t p=point+0x15+lane;
        uint8_t value=lane?f->read(p,1):red;
        if (value) {
            int done=(budget>>31) || budget<=value;
            uint8_t after=done ? value-budget : 0;
            f->write(p,1,after);
            if (done || !lane) return (FcFade){budget,lane,value,after,done};
            budget-=value;
        }
    }
}
