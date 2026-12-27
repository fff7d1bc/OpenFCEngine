#ifndef FC_LOCAL_SOCKETS_H
#define FC_LOCAL_SOCKETS_H
#include <stdint.h>

/* Read an effect attachment in the model's own coordinate system. */
void fc_local_socket(uint32_t instance,uint8_t selector,uint8_t alternate,
                     volatile uint32_t point[3]);
#endif
