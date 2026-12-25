#ifndef FC_PC_SCREEN_H
#define FC_PC_SCREEN_H

#include <SDL3/SDL.h>

/* The PC surface owns the palette, blits, cursor and Windows messages.
   At a pump it offers the player the event translator. At a refresh it
   offers either the current game scene or the fitted software surface. */
typedef struct {
    /* Called before binding the window or creating menu textures. The
       player can reject a device which cannot draw its HD scene. */
    int (*accept_renderer)(SDL_Renderer *);
    void (*events)(void (*deliver)(SDL_Event),int (*consume)(const SDL_Event *));
    int (*defer)(int flip,int unchanged,Uint32 elapsed);
    int (*scene)(int covered,int bpp,int w,int h,int output_w,int output_h);
    void (*show)(SDL_Renderer *);
} FcScreenPlayer;

extern FcScreenPlayer fc_screen_player;

#endif
