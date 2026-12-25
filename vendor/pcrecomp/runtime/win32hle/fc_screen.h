#ifndef FC_PC_SCREEN_H
#define FC_PC_SCREEN_H

#include <SDL3/SDL.h>

extern int (*fc_menu_paint)(SDL_Renderer *,SDL_Texture *,const SDL_Rect *,int,int);

/* The PC surface owns the palette, blits, cursor and Windows messages.
   At a pump it offers the player the event translator. At a refresh it
   offers either the current game scene or the fitted software surface. */
typedef struct {
    /* Called before binding the window or creating menu textures. The
       player can reject a device which cannot draw its HD scene. */
    int (*accept_renderer)(SDL_Renderer *);
    void (*events)(void (*deliver)(SDL_Event),int (*consume)(const SDL_Event *));
    /* Once per pump, after queued events and before presentation. The
       headless player also polls to advance scripts and playback. */
    void (*poll)(void);
    int (*defer)(int flip,int unchanged,Uint32 elapsed);
    int (*scene)(int covered,int bpp,int w,int h,int output_w,int output_h);
    /* Only the Original gameplay picture uses the saved scaling filter. */
    int (*original_play)(void);
    /* Optional adjusted copy of the current 640 x 480 RGB565 frame. */
    const Uint8 *(*software_picture)(void);
    /* Return true when a modal has drawn its backdrop and controls. */
    int (*modal)(SDL_Renderer *,SDL_Texture *,const SDL_Rect *,int,int);
    void (*show)(SDL_Renderer *);
} FcScreenPlayer;

extern FcScreenPlayer fc_screen_player;

/* A host without the desktop player can supply its own polling hook.
   Never run both routes, even during startup without an SDL window. */
static inline void fc_screen_pump_input(SDL_Window *window,void (*deliver)(SDL_Event),
                                        int (*consume)(const SDL_Event *),void (*fallback)(void)){
    if(window){
        if(fc_screen_player.events)fc_screen_player.events(deliver,consume);
        else{
            SDL_Event event;
            while(SDL_PollEvent(&event))deliver(event);
        }
    }
    if(fc_screen_player.poll)fc_screen_player.poll();
    else if(fallback)fallback();
}

#endif
