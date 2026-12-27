/* Signed division rounds toward zero. The separate right shifts used
   for drag and airborne impulses round downward. Preserve wrapping at
   the same intermediate scales for negative and extreme inputs. */
#include "native_movement.h"

static uint32_t divide(uint32_t value,unsigned divisor) {
    return value>>31 ? 0u-(0u-value)/divisor:value/divisor;
}
static int positive(uint32_t v) { return v && !(v>>31); }

uint32_t fc_other_slot(uint32_t slot) { return 1u-slot; }

FcMotionRequest fc_motion_request(uint32_t x,uint32_t z,uint32_t amount,
                                  uint32_t strafe,uint32_t diagonal) {
    uint32_t forward=x;
    if (strafe) {
        x=z;
        z=0u-forward;
    } else if (diagonal) {
        amount=divide(181u*amount,256);
        if (positive(amount)!=(diagonal==1)) {
            x-=z;
            z+=forward;
        } else {
            x+=z;
            z-=forward;
        }
    }
    return (FcMotionRequest){x,z,amount,fc_fixed_product(x,amount),fc_fixed_product(z,amount)};
}

uint32_t fc_surface_request(uint32_t requested,uint32_t response) {
    return response?divide(5u*response*requested,128):requested;
}

int fc_unsupported_action(uint32_t action) {
    return action==11 || action==12 || action==14 || action==16;
}

uint32_t fc_slope_strength(uint32_t horizontal) {
    if (horizontal>>31 || horizontal<0x4ccc) return 0;
    uint32_t excess=horizontal-0x4ccc;
    uint32_t square=fc_fixed_product(excess,excess);
    return 40u*fc_fixed_product(square,excess);
}

FcSupport fc_slope_support(uint32_t x,uint32_t y,uint32_t z,uint32_t response) {
    uint32_t adjustment=response?4u-response:0;
    x+=divide(x*adjustment,4);
    z+=divide(z*adjustment,4);
    if (y>>31) y=0;
    y=y<=0xd999?y+0x2666u:0x10000u;
    uint32_t friction=adjustment?divide((0u-3u*adjustment)<<13,32):0xffffa000u;
    return (FcSupport){x,y,z,fc_fixed_product(y,0x9800),fc_shift_signed(friction,2)};
}

uint32_t fc_horizontal_drag(uint32_t v,uint32_t drag) {
    return fc_shift_signed(fc_shift_signed(v,2)*drag,12);
}
uint32_t fc_vertical_drag(uint32_t v) {
    return fc_shift_signed((0u-3u*fc_shift_signed(v,2))<<11,12);
}
uint32_t fc_velocity_loss(uint32_t v) { return divide(v,8); }

void fc_impulse_airborne(const FcImpulseOps *io,uint32_t pending,uint32_t x) {
    uint32_t y=io->read(pending+4);
    io->write(pending,fc_shift_signed(x,1));
    uint32_t z=io->read(pending+8);
    io->write(pending+4,fc_shift_signed(y,1));
    io->write(pending+8,fc_shift_signed(z,1));
}

FcImpulseForce fc_impulse_force(const FcImpulseOps *io,uint32_t pending,
                                const volatile uint32_t *force,int reduced) {
    uint32_t contribution=fc_shift_signed(io->read(pending),reduced?1:0);
    uint32_t before=*force;
    return (FcImpulseForce){before,contribution,before+contribution};
}

FcImpulseZ fc_impulse_damp(const FcImpulseOps *io,uint32_t pending,uint32_t velocity) {
    /* Loss is one eighth rounded toward zero. The PC publishes even
       the positive Y values it immediately clears in a second store. */
    uint32_t x=io->read(velocity);
    io->write(velocity,x-fc_velocity_loss(x));
    uint32_t y=io->read(velocity+4);
    y-=fc_velocity_loss(y);
    io->write(velocity+4,y);
    if (positive(y) && y>FC_IMPULSE_Y_LIMIT) io->write(velocity+4,0);

    uint32_t z=io->read(velocity+8);
    uint32_t loss=fc_velocity_loss(z);
    io->write(pending+8,0);
    io->write(pending+4,0);
    io->write(pending,0);
    return (FcImpulseZ){z,loss,z-loss};
}
