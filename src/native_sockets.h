#ifndef FC_NATIVE_SOCKETS_H
#define FC_NATIVE_SOCKETS_H
#include <stdint.h>

typedef enum {
    FC_SIZE_NONE, FC_SIZE_BASE, FC_SIZE_WIDE, FC_SIZE_TALL, FC_SIZE_BYTE
} FcSizeField;

FcSizeField fc_size_field(uint32_t family);
uint32_t fc_vertex_index(uint32_t random,uint32_t count);
uint32_t fc_radial_product(uint32_t component,uint32_t distance);
uint32_t fc_socket_scale(uint32_t base,uint32_t scale);
uint32_t fc_socket_sample(uint32_t random,uint32_t negative_angle);
#endif
