#include "game_window.h"

static SDL_Window *game;
static SDL_WindowID game_id;

void fc_bind_game_window(SDL_Window *window){
    game=window;
    game_id=window?SDL_GetWindowID(window):0;
}
SDL_Window *fc_game_window(void){return game;}
SDL_WindowID fc_game_window_id(void){return game_id;}

/* Use the ID captured on the window thread. Event watches can run on a
   different thread and focus can change before a queued event is read.
   Application quit, display changes and device events have no window. */
int fc_game_event(const SDL_Event *event){
    SDL_WindowID id;
    if(fc_is_window_event(event->type))return game_id && event->window.windowID==game_id;
    switch(event->type){
    case SDL_EVENT_TEXT_EDITING_CANDIDATES: id=event->edit_candidates.windowID;break;
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: id=event->key.windowID;break;
    case SDL_EVENT_TEXT_EDITING: id=event->edit.windowID;break;
    case SDL_EVENT_TEXT_INPUT: id=event->text.windowID;break;
    case SDL_EVENT_MOUSE_MOTION: id=event->motion.windowID;break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: id=event->button.windowID;break;
    case SDL_EVENT_MOUSE_WHEEL: id=event->wheel.windowID;break;
    default: return 1;
    }
    return game_id && id==game_id;
}

void fc_pump_game_events(void (*deliver)(SDL_Event),int (*consume)(const SDL_Event *)){
    int closing=0;
    SDL_Event event;
    while(game && SDL_PollEvent(&event)){
        if(!fc_game_event(&event))continue;
        /* SDL only requests application quit on the last window. Closing
           this window must also work if another window remains open. */
        if(event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            event.type=SDL_EVENT_QUIT;
        if(event.type==SDL_EVENT_QUIT){
            if(closing)continue;
            closing=1;
        }
        if(!consume || !consume(&event))deliver(event);
    }
}
