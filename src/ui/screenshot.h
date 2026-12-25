#ifndef FC_SCREENSHOT_H
#define FC_SCREENSHOT_H
#include <SDL3/SDL.h>

/* Borrow full-size, top-left frames on the UI thread. Use 1-32 ASCII
   letters, digits, '-' or '_' per label. Pass NULL for a single PNG. */
int fc_save_screenshots(SDL_Surface *primary,const char *label,SDL_Surface *other,const char *other_label);
#endif
