/* Desktop fixture callbacks and the SDL conventions used by Rust. */
#include "platform/fc_screen.h"
#include <stddef.h>

FcScreenPlayer fc_screen_player;

_Static_assert(sizeof(FcScreenPlayer)==18*sizeof(void *) &&
    offsetof(FcScreenPlayer,frame)==10*sizeof(void *) &&
    offsetof(FcScreenPlayer,paint)==15*sizeof(void *),"screen callback layout");
_Static_assert(SDL_PIXELFORMAT_RGB565==0x15151002u && SDL_PIXELFORMAT_XRGB8888==0x16161804u &&
    SDL_TEXTUREACCESS_STREAMING==1 && SDL_TEXTUREACCESS_TARGET==2 &&
    SDL_SCALEMODE_NEAREST==0 && SDL_SCALEMODE_LINEAR==1 && SDL_BLENDMODE_BLEND==1,
    "software screen texture formats");
_Static_assert(SDL_INIT_VIDEO==0x20 && SDL_WINDOW_RESIZABLE==0x20 &&
    SDL_WINDOW_MINIMIZED==0x40 && SDL_WINDOW_MAXIMIZED==0x80 &&
    SDL_WINDOW_HIGH_PIXEL_DENSITY==0x2000,"SDL window flags");

/* Keep these SDL conventions in sync with input/scan.rs and device.rs. */
_Static_assert(SDL_SCANCODE_A==4 && SDL_SCANCODE_RETURN==40 && SDL_SCANCODE_KP_ENTER==88 &&
               SDL_SCANCODE_LCTRL==224 && SDL_SCANCODE_RGUI==231 &&
               SDL_KMOD_CTRL==0xc0 && SDL_KMOD_ALT==0x300 && SDL_KMOD_GUI==0xc00,
               "physical keyboard identifiers");
_Static_assert(SDL_BUTTON_LEFT==1 && SDL_BUTTON_MIDDLE==2 && SDL_BUTTON_RIGHT==3,
               "mouse button identifiers");
