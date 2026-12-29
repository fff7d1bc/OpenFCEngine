#ifndef FC_PLATFORM_DISPLAY_H
#define FC_PLATFORM_DISPLAY_H

#include <stdint.h>

/* PC software surfaces are independent of the window's output size. */
void fc_display_fill(uint32_t color);
int fc_display_setup(uint32_t width,uint32_t height,uint8_t full,uint8_t system);
uint32_t fc_display_status(void);

#endif
