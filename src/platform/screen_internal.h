#ifndef FC_SCREEN_INTERNAL_H
#define FC_SCREEN_INTERNAL_H

#include "fc_screen.h"
#include "native_screen.h"

void fc_screen_event(SDL_Event event);
void fc_screen_invalidate(void);
void fc_screen_next_scale(void);
void fc_screen_toggle(void);
void fc_screen_pointer(float point_x,float point_y,int *x,int *y);

typedef struct {
    const Uint8 *pixels;
    int width,height,pitch;
} FcScreenImage;

void fc_screen_draw_pixels(SDL_Renderer *renderer,FcScreenImage image,FcPictureLayout layout,
                           FcDisplayPixels output,FcScale filter,int bars);
void fc_screen_release_pixels(void);

#endif
