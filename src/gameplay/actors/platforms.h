#ifndef FC_PLATFORMS_H
#define FC_PLATFORMS_H
#include <stdint.h>

/* Floor queries visit supports in registration order. Unlink replaces
   the removed actor with the last live entry and its material. */
void fc_register_support(uint32_t actor,uint8_t material);
void fc_unregister_support(uint32_t actor);
#endif
