#ifndef FC_PLATFORM_DISPLAY_H
#define FC_PLATFORM_DISPLAY_H

#include "surface.h"

/* PC software surfaces are independent of the window's output size. */
int fc_display_open_buffers(int32_t width,int32_t height,int set_mode);
void fc_display_close_buffers(void);
void fc_display_lock_back(void);
void fc_display_unlock_back(void);
void fc_display_fill(uint32_t color);
void fc_display_clear_back(uint32_t color);
int fc_display_blit(const FcSurface *source,int32_t x,int32_t y,int32_t width);
uint32_t fc_display_present(int clear,uint32_t color);
void fc_display_update_client(void);
void fc_display_pick_resolution(void);
int fc_display_setup(uint32_t width,uint32_t height,uint8_t full,uint8_t system);
int fc_display_select(uint8_t full);
uint32_t fc_display_start(void);
uint32_t fc_display_status(void);
void fc_display_bars(void);

#endif
