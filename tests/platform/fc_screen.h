#ifndef FC_SCREEN_H
#define FC_SCREEN_H

#include <SDL3/SDL.h>

/* The window owns the renderer and its textures. A menu can paint over
   the current software picture or take over the entire output. */
typedef int (*FcScreenPaint)(SDL_Renderer *,SDL_Texture *,const SDL_Rect *,int,int);
typedef struct {
    int (*accept_renderer)(SDL_Renderer *renderer);
    int (*cursor)(void);
    int (*opening_input)(const SDL_Event *event);
    int (*input_filter)(const SDL_Event *event,int key);
    int (*mouse)(int *x,int *y,int action);
    int (*wheel)(int steps);
    void (*toggle)(void);
    void (*settings_changed)(const char *scale,int bars,int fullscreen);

    /* Each pump samples the session even when no window is open. Frame
       observation precedes both HD drawing and the software upload. */
    void (*poll)(void);
    int (*defer)(int flip,int unchanged,Uint32 elapsed);
    void (*frame)(const Uint8 *pixels,int width,int height,int pitch,int bits);
    int (*scene)(int width,int height,int output_width,int output_height);
    int (*original_play)(void);
    const Uint8 *(*software_picture)(void);
    FcScreenPaint modal,paint;
    void (*retire_setup)(SDL_Renderer *renderer);
    void (*show)(SDL_Renderer *renderer);
} FcScreenPlayer;

extern FcScreenPlayer fc_screen_player;

int fc_screen_open(const char *title,int headless);
void fc_screen_close(void);
SDL_Window *fc_screen_window(void);
void fc_screen_present(void);

int fc_screen_scale(const char *name);
void fc_screen_bars(int enabled);
const char *fc_screen_settings(int *bars,int *fullscreen);

#endif
