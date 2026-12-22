/* Run with SDL's dummy video driver. Keep the first window alive so
   looking up ID 1 cannot accidentally find the game window. */
#include <assert.h>
#include <stdio.h>
#include "platform/game_window.h"

static void check_events(Uint32 id,int expected){
    SDL_Event events[]={
        {.window={.type=SDL_WINDOWEVENT,.windowID=id,.event=SDL_WINDOWEVENT_FOCUS_LOST}},
        {.window={.type=SDL_WINDOWEVENT,.windowID=id,.event=SDL_WINDOWEVENT_CLOSE}},
        {.key={.type=SDL_KEYDOWN,.windowID=id}},
        {.key={.type=SDL_KEYUP,.windowID=id}},
        {.text={.type=SDL_TEXTINPUT,.windowID=id}},
        {.edit={.type=SDL_TEXTEDITING,.windowID=id}},
        {.motion={.type=SDL_MOUSEMOTION,.windowID=id}},
        {.button={.type=SDL_MOUSEBUTTONDOWN,.windowID=id}},
        {.button={.type=SDL_MOUSEBUTTONUP,.windowID=id}},
        {.wheel={.type=SDL_MOUSEWHEEL,.windowID=id}},
    };
    for(size_t i=0;i<SDL_arraysize(events);i++)assert(fc_game_event(&events[i])==expected);
    assert(fc_game_event(&(SDL_Event){.type=SDL_QUIT}));
    assert(fc_game_event(&(SDL_Event){.type=SDL_CONTROLLERDEVICEADDED}));
    assert(fc_game_event(&(SDL_Event){.type=SDL_DISPLAYEVENT}));
}

static SDL_Window *open_window(void){
    SDL_Window *w=SDL_CreateWindow("test",0,0,320,240,SDL_WINDOW_HIDDEN);
    assert(w && SDL_GetWindowID(w));
    return w;
}

int main(void){
    SDL_SetMainReady();
    assert(!fc_game_window() && !fc_game_window_id());
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    SDL_Window *other=open_window();
    Uint32 other_id=SDL_GetWindowID(other),old_id=0;
    for(int pass=0;pass<2;pass++){
        SDL_Window *game=open_window();
        Uint32 id=SDL_GetWindowID(game);
        assert(id!=other_id && id!=old_id);
        fc_bind_game_window(game);
        assert(fc_game_window()==game);
        assert(fc_game_window_id()==id);
        check_events(id,1);
        check_events(other_id,0);
        check_events(old_id,0);
        printf("game=%u other=%u previous=%u\n",id,other_id,old_id);
        old_id=id;
        fc_bind_game_window(NULL);
        SDL_DestroyWindow(game);
        assert(!fc_game_window() && !fc_game_window_id());
    }
    SDL_DestroyWindow(other);
    SDL_Quit();
    /* A headless start never initializes the SDL video driver. */
    fc_bind_game_window(NULL);
    assert(!fc_game_window() && !fc_game_window_id());
    check_events(0,0);
    check_events(old_id,0);
    return 0;
}
