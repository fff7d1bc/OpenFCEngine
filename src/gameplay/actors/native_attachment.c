#include "native_attachment.h"
#include "math/native_vector.h"

static uint32_t limited(int32_t value,int32_t maximum) {
    return (uint32_t)(value>maximum?maximum:value< -maximum?-maximum:value);
}

uint32_t fc_attachment_pitch(uint32_t heading) {
    return limited((int32_t)fc_shift_signed(0u-heading,12),400);
}

uint32_t fc_attachment_yaw(uint32_t heading,uint32_t base) {
    int32_t angle=(int32_t)((fc_shift_signed(heading,12)-base)&4095);
    return limited(angle>2048?angle-4096:angle,128);
}

uint32_t fc_attachment_step(uint32_t current,uint32_t requested) {
    return current+limited((int32_t)(requested-current),24);
}

/* Both segments meet at 88 ticks. Keep the two integer slopes. */
uint32_t fc_attachment_recoil(uint32_t remaining) {
    return remaining>88?(remaining-132)<<4:0u-(remaining<<3);
}

static uint32_t reciprocal(uint32_t v) {
    return v?0x80000000u/v:0;
}

FcArc fc_attachment_arc(uint32_t speed,uint32_t gravity,uint32_t distance,uint32_t height) {
    uint32_t square=fc_fixed_product(speed,speed);
    uint32_t force=fc_fixed_product(distance,gravity);
    uint32_t raw=fc_fixed_product(force,reciprocal(fc_shift_signed(square,1)));
    uint32_t coefficient=(uint32_t)((int32_t)raw/2);
    uint32_t ratio=fc_fixed_product(reciprocal(distance>>1),height>>31?0u-height:height);
    uint32_t term=coefficient+(height>>31?0u-ratio:ratio);
    return (FcArc){coefficient,term,fc_fixed_product(term,coefficient)};
}

uint32_t fc_attachment_lead(uint32_t component,uint32_t rate) {
    return fc_shift_signed(component*rate,10);
}
