/* Run with SDL's dummy video driver. Keep the first window alive so
   looking up ID 1 cannot accidentally find the game window. */
#include <assert.h>
#include <stdio.h>
#include <SDL3/SDL_main.h>
#include "platform/game_window.h"
#include <stddef.h>

_Static_assert(sizeof(SDL_Event)==128 && offsetof(SDL_WindowEvent,windowID)==16 &&
    offsetof(SDL_KeyboardEvent,windowID)==16 && offsetof(SDL_TextEditingEvent,windowID)==16 &&
    offsetof(SDL_TextEditingCandidatesEvent,windowID)==16 && offsetof(SDL_TextInputEvent,windowID)==16 &&
    offsetof(SDL_MouseMotionEvent,windowID)==16 && offsetof(SDL_MouseButtonEvent,windowID)==16 &&
    offsetof(SDL_MouseWheelEvent,windowID)==16,"event storage and common window ID");
_Static_assert(SDL_EVENT_WINDOW_FIRST==0x202 && SDL_EVENT_WINDOW_LAST==0x21a,
    "SDL window event range");

static void check_events(Uint32 id,int expected){
    SDL_Event events[]={
        {.window={.type=SDL_EVENT_WINDOW_FIRST,.windowID=id}},
        {.window={.type=SDL_EVENT_WINDOW_LAST,.windowID=id}},
        {.window={.type=SDL_EVENT_WINDOW_FOCUS_LOST,.windowID=id}},
        {.window={.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED,.windowID=id}},
        {.key={.type=SDL_EVENT_KEY_DOWN,.windowID=id}},
        {.key={.type=SDL_EVENT_KEY_UP,.windowID=id}},
        {.edit_candidates={.type=SDL_EVENT_TEXT_EDITING_CANDIDATES,.windowID=id}},
        {.text={.type=SDL_EVENT_TEXT_INPUT,.windowID=id}},
        {.edit={.type=SDL_EVENT_TEXT_EDITING,.windowID=id}},
        {.motion={.type=SDL_EVENT_MOUSE_MOTION,.windowID=id}},
        {.button={.type=SDL_EVENT_MOUSE_BUTTON_DOWN,.windowID=id}},
        {.button={.type=SDL_EVENT_MOUSE_BUTTON_UP,.windowID=id}},
        {.wheel={.type=SDL_EVENT_MOUSE_WHEEL,.windowID=id}},
    };
    for(size_t i=0;i<SDL_arraysize(events);i++)assert(fc_game_event(&events[i])==expected);
    assert(fc_game_event(&(SDL_Event){.type=SDL_EVENT_QUIT}));
    assert(fc_game_event(&(SDL_Event){.type=SDL_EVENT_GAMEPAD_ADDED}));
    assert(fc_game_event(&(SDL_Event){.type=SDL_EVENT_DISPLAY_ADDED}));
}

static unsigned consumed,received;
static int consume(SDL_Event const *event){
    if(event->type!=SDL_EVENT_KEY_DOWN)return 0;
    assert(event->key.windowID==fc_game_window_id());
    consumed++;
    return 1;
}
static void deliver(SDL_Event event){
    /* Close the other window, type into this window, then close this one.
       Only one close should arrive even with an application quit queued. */
    if(event.type==SDL_EVENT_QUIT)received++;
    else assert(!fc_is_window_event(event.type) && event.type!=SDL_EVENT_KEY_DOWN);
}
static int unbind(const SDL_Event *event){
    assert(event->type==SDL_EVENT_KEY_DOWN);
    fc_bind_game_window(NULL);
    return 1;
}

static void check_pump(Uint32 other,Uint32 game){
    SDL_Event events[]={
        {.window={.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED,.windowID=other}},
        {.key={.type=SDL_EVENT_KEY_DOWN,.windowID=other}},
        {.key={.type=SDL_EVENT_KEY_DOWN,.windowID=game}},
        {.window={.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED,.windowID=game}},
        {.type=SDL_EVENT_QUIT},
    };
    SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
    consumed=received=0;
    for(size_t i=0;i<SDL_arraysize(events);i++)assert(SDL_PushEvent(&events[i]));
    fc_pump_game_events(deliver,consume);
    assert(consumed==1 && received==1);
    /* With a second window open there is no SDL_EVENT_QUIT. */
    assert(SDL_PushEvent(&events[0]));
    fc_pump_game_events(deliver,consume);
    assert(received==1);
    assert(SDL_PushEvent(&events[3]));
    fc_pump_game_events(deliver,consume);
    assert(received==2);

    /* A callback that ends the binding must leave the next event queued. */
    SDL_Window *window=fc_game_window();
    assert(SDL_PushEvent(&events[2]));
    assert(SDL_PushEvent(&events[4]));
    fc_pump_game_events(deliver,unbind);
    assert(!fc_game_window() && received==2 && SDL_HasEvent(SDL_EVENT_QUIT));
    fc_bind_game_window(window);
    SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
}

static SDL_Window *open_window(void){
    SDL_Window *w=SDL_CreateWindow("test",320,240,SDL_WINDOW_HIDDEN);
    assert(w && SDL_GetWindowID(w));
    return w;
}

int main(void){
    SDL_SetMainReady();
    assert(!fc_game_window() && !fc_game_window_id());
    assert(SDL_Init(SDL_INIT_VIDEO));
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
        check_pump(other_id,id);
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
