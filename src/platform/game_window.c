#include "game_window.h"

static SDL_Window *game;
static Uint32 game_id;

void fc_bind_game_window(SDL_Window *window){
    game=window;
    game_id=window?SDL_GetWindowID(window):0;
}
SDL_Window *fc_game_window(void){return game;}
Uint32 fc_game_window_id(void){return game_id;}

/* Use the ID captured on the window thread. Event watches can run on a
   different thread and focus can change before a queued event is read.
   Application quit, display changes and device events have no window. */
int fc_game_event(const SDL_Event *event){
    Uint32 id;
    switch(event->type){
    case SDL_WINDOWEVENT: id=event->window.windowID;break;
    case SDL_KEYDOWN: case SDL_KEYUP: id=event->key.windowID;break;
    case SDL_TEXTEDITING: id=event->edit.windowID;break;
    case SDL_TEXTINPUT: id=event->text.windowID;break;
    case SDL_MOUSEMOTION: id=event->motion.windowID;break;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: id=event->button.windowID;break;
    case SDL_MOUSEWHEEL: id=event->wheel.windowID;break;
    default: return 1;
    }
    return game_id && id==game_id;
}
