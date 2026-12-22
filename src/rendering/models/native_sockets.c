/* PC model attachment selection and fixed-point displacement. */
#include "native_sockets.h"
#include "math/native_vector.h"

FcSizeField fc_size_field(uint32_t family) {
    switch (family) {
    case 0x57:case 0x58:case 0x59:return FC_SIZE_BASE;
    case 0x5c:return FC_SIZE_WIDE;
    case 0x5d:return FC_SIZE_TALL;
    case 0x5e:return FC_SIZE_BYTE;
    default:return FC_SIZE_NONE;
    }
}

uint32_t fc_vertex_index(uint32_t random,uint32_t count) {
    return ((random&4095)*count)>>12;
}

uint32_t fc_radial_product(uint32_t component,uint32_t distance) {
    return fc_shift_signed(component,4)*(uint32_t)(int16_t)distance;
}

uint32_t fc_socket_scale(uint32_t base,uint32_t scale) {
    return 0u-(uint32_t)(int16_t)base*(uint32_t)(int16_t)scale;
}

uint32_t fc_socket_sample(uint32_t random,uint32_t negative_angle) {
    uint32_t range=0u-(uint32_t)(int16_t)negative_angle;
    return range?random%range:0;
}
