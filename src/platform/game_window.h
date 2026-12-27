#ifndef FC_GAME_WINDOW_H
#define FC_GAME_WINDOW_H

#include <SDL3/SDL.h>

/* The screen owns the window. Bind it before installing any event watches.
   Remove the watches before unbinding with NULL or replacing the window. */
void fc_bind_game_window(SDL_Window *window);
SDL_Window *fc_game_window(void);
SDL_WindowID fc_game_window_id(void);
#include "input/desktop_events.h"
void fc_main_window_init(uint32_t width,uint32_t height);
static inline bool fc_is_window_event(Uint32 type){
    return type>=SDL_EVENT_WINDOW_FIRST && type<=SDL_EVENT_WINDOW_LAST;
}
int fc_game_event(const SDL_Event *event);
void fc_pump_game_events(void (*deliver)(SDL_Event),int (*consume)(const SDL_Event *));

#endif
