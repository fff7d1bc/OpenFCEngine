#ifndef FC_PLATFORMS_H
#define FC_PLATFORMS_H
#include <stdint.h>

/* Standalone checks for support registration and removal. */
void fc_register_support(uint32_t actor,uint8_t material);
void fc_unregister_support(uint32_t actor);
#endif
