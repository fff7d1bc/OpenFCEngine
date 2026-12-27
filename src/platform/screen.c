/* SDL desktop window, presentation policy and session input. */
#include "screen_internal.h"
#include "game_window.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FcScreenPlayer fc_screen_player;

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_ThreadID thread;
    int video,cursor,fullscreen;
    FcScreenImage image;
    FcPictureLayout shown;
    Uint32 published,presented,last_present,last_pump;
    int dirty;
    FcPresentationClock clock;
    int max_fps,trace;
} Screen;

static Screen screen;
static FcScale scale;
static int blur_bars=1;
static const char *const filters[FC_SCALE_COUNT]={"sharp","smooth","crt","nearest","integer"};

SDL_Window *fc_screen_window(void) { return screen.window; }

int fc_screen_desktop(int *width,int *height) {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return 0;
    SDL_DisplayID display=screen.window?SDL_GetDisplayForWindow(screen.window):0;
    if (!display) display=SDL_GetPrimaryDisplay();
    const SDL_DisplayMode *desktop=SDL_GetDesktopDisplayMode(display);
    if (!desktop) return 0;
    *width=desktop->w;
    *height=desktop->h;
    return 1;
}

int fc_screen_scale(const char *name) {
    if (!name) return 0;
    for (unsigned i=0;i<FC_SCALE_COUNT;i++) {
        if (strcmp(name,filters[i])) continue;
        scale=(FcScale)i;
        return 1;
    }
    return 0;
}

void fc_screen_bars(int enabled) { blur_bars=!!enabled; }

const char *fc_screen_settings(int *bars,int *fullscreen) {
    if (bars) *bars=blur_bars;
    if (fullscreen) *fullscreen=screen.fullscreen;
    return filters[scale];
}

void fc_screen_invalidate(void) { screen.dirty=1; }

static void changed(void) {
    fc_screen_invalidate();
    if (fc_screen_player.settings_changed)
        fc_screen_player.settings_changed(filters[scale],blur_bars,screen.fullscreen);
}

void fc_screen_fullscreen(int enabled) {
    screen.fullscreen=!!enabled;
    if (screen.window) SDL_SetWindowFullscreen(screen.window,screen.fullscreen);
    changed();
}

void fc_screen_toggle(void) {
    if (fc_screen_player.toggle) fc_screen_player.toggle();
    else fc_screen_fullscreen(!screen.fullscreen);
}

static int original(void) {
    return !fc_screen_player.original_play || fc_screen_player.original_play();
}

void fc_screen_next_scale(void) {
    if (!original()) return;
    scale=(FcScale)((scale+1)%FC_SCALE_COUNT);
    fprintf(stderr,"[screen] scaling: %s\n",filters[scale]);
    changed();
}

static FcDisplayPixels output_size(void) {
    FcDisplayPixels output={0};
    SDL_GetCurrentRenderOutputSize(screen.renderer,&output.w,&output.h);
    return output;
}

void fc_screen_pointer(float point_x,float point_y,int *x,int *y) {
    FcPictureLayout view=screen.shown;
    if (!view.source.w || !view.source.h)
        view.source=(FcDisplayPixels){screen.image.width,screen.image.height};
    FcDisplayPixels window={0};
    SDL_GetWindowSize(screen.window,&window.w,&window.h);
    FcDisplayPixels output=output_size();
    int gameplay=view.source.w!=640 || view.source.h!=480 || original();
    FcScreenPoint p=fc_picture_pointer(view,window,output,point_x,point_y,gameplay);
    *x=p.x;
    *y=p.y;
}

static void wait_for_refresh(void) {
    SDL_DisplayID id=SDL_GetDisplayForWindow(screen.window);
    const SDL_DisplayMode *mode=SDL_GetCurrentDisplayMode(id);
    int refresh=mode && mode->refresh_rate>=1?(int)(mode->refresh_rate+0.5f):60;
    Uint64 frequency=SDL_GetPerformanceFrequency();
    Uint64 begin=SDL_GetPerformanceCounter();
    Uint64 due=fc_presentation_deadline(&screen.clock,begin,frequency,refresh,screen.max_fps);
    if (begin>=due) return;
    /* Leave the last 200 microseconds to the high-resolution counter. */
    Uint64 margin=frequency/5000;
    if (due-begin>margin) {
        double seconds=(due-begin-margin)/(double)frequency;
        SDL_DelayNS((Uint64)(seconds*1e9));
    }
    while (SDL_GetPerformanceCounter()<due) {}
}

static void trace_present(int flip) {
    static Uint32 start,previous,frames,flips,longest,late;
    Uint32 now=(Uint32)SDL_GetTicks();
    if (!frames) start=now;
    if (previous) {
        Uint32 gap=now-previous;
        if (gap>longest) longest=gap;
        if (flip && gap*(Uint32)screen.clock.refresh>1500u*screen.clock.intervals) late++;
    }
    previous=now;
    frames++;
    flips+=!!flip;
    if (now-start<5000) return;
    fprintf(stderr,"[screen] %.1f frames/s, %u flips, max gap %u ms, %d intervals at %d Hz, %u late\n",
            frames*1000.0/(now-start),flips,longest,screen.clock.intervals,screen.clock.refresh,late);
    frames=flips=longest=late=0;
}

static int defer(int flip,int unchanged,Uint32 now) {
    Uint32 elapsed=now-screen.last_present;
    if (fc_screen_player.defer) return fc_screen_player.defer(flip,unchanged,elapsed);
    return !flip && elapsed<(unchanged?250u:15u);
}

static void refresh(int flip) {
    FcScreenImage image=screen.image;
    if (!image.pixels) return;
    screen.shown.source=(FcDisplayPixels){image.width,image.height};
    Uint32 now=(Uint32)SDL_GetTicks();
    if (defer(flip,!screen.dirty && screen.presented==screen.published,now)) return;
    screen.last_present=now;
    screen.presented=screen.published;
    screen.dirty=0;
    if (fc_screen_player.frame)
        fc_screen_player.frame(image.pixels,image.width,image.height,image.pitch,16);
    if (!screen.renderer) return;

    FcDisplayPixels output=output_size();
    FcScale filter=original()?scale:FC_SCALE_SHARP;
    screen.shown=fc_picture_layout((FcDisplayPixels){image.width,image.height},output,filter);
    SDL_SetRenderDrawColor(screen.renderer,0,0,0,255);
    /* A completed HD pass owns the swap. It does not use software frame
       pacing, scaling, or the menu texture. */
    if (fc_screen_player.scene && fc_screen_player.scene(image.width,image.height,output.w,output.h))
        return;
    fc_screen_draw_pixels(screen.renderer,image,screen.shown,output,filter,blur_bars);
    if (flip) wait_for_refresh();
    if (fc_screen_player.show) fc_screen_player.show(screen.renderer);
    else SDL_RenderPresent(screen.renderer);
    if (flip) screen.clock.previous_present=SDL_GetPerformanceCounter();
    if (screen.trace) trace_present(flip);
}

void fc_screen_bind_surface(const Uint8 *pixels,int width,int height,int pitch) {
    if (pixels) screen.image=(FcScreenImage){pixels,width,height,pitch};
    else screen.image.pixels=NULL;
    screen.published++;
}

void fc_screen_publish_surface(const Uint8 *pixels,int flip) {
    screen.image.pixels=pixels;
    screen.published++;
    if (!screen.renderer || SDL_GetCurrentThreadID()!=screen.thread) return;
    Uint32 now=(Uint32)SDL_GetTicks();
    if (defer(flip,0,now)) return;
    /* Pumping between input samples keeps the loading screen responsive.
       Recheck eligibility afterwards because an event can change focus. */
    if (now-screen.last_pump>=100) {
        SDL_PumpEvents();
        screen.last_pump=now;
    }
    refresh(flip);
}

void fc_screen_present(void) {
    if (!screen.renderer || SDL_GetCurrentThreadID()==screen.thread) refresh(1);
}

void fc_screen_pump(void) {
    if (screen.window) {
        int visible=fc_screen_player.cursor && fc_screen_player.cursor();
        if (visible!=screen.cursor) {
            if (visible) SDL_ShowCursor();
            else SDL_HideCursor();
            screen.cursor=visible;
        }
        fc_pump_game_events(fc_screen_event,fc_screen_player.opening_input);
    }
    if (fc_screen_player.poll) fc_screen_player.poll();
    refresh(0);
}

static SDL_Renderer *make_renderer(SDL_Window *window) {
    const char *hint=SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    int try_gl=fc_screen_player.accept_renderer && hint && !SDL_strcasecmp(hint,"gpu");
    const char *request=NULL;
    for (;;) {
        SDL_Renderer *renderer=SDL_CreateRenderer(window,request);
        int last=request && !strcmp(request,"software");
        if (renderer) {
            SDL_SetDefaultTextureScaleMode(renderer,SDL_SCALEMODE_NEAREST);
            if (SDL_GetHintBoolean(SDL_HINT_RENDER_VSYNC,true)) SDL_SetRenderVSync(renderer,1);
            if (!fc_screen_player.accept_renderer || fc_screen_player.accept_renderer(renderer))
                return renderer;
            const char *name=SDL_GetRendererName(renderer);
            fprintf(stderr,"[screen] renderer %s rejected, %s\n",name,SDL_GetError());
            last=!strcmp(name,"software");
            try_gl=!strcmp(name,"gpu");
            SDL_DestroyRenderer(renderer);
        } else fprintf(stderr,"[screen] renderer unavailable, %s\n",SDL_GetError());
        if (last) return NULL;
        request=try_gl?"opengl":"software";
        try_gl=0;
    }
}

void fc_screen_close(void) {
    fc_screen_player=(FcScreenPlayer){0};
    fc_screen_release_pixels();
    if (screen.renderer) SDL_DestroyRenderer(screen.renderer);
    if (screen.window) SDL_DestroyWindow(screen.window);
    if (screen.video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    screen=(Screen){0};
}

int fc_screen_open(const char *title,int headless) {
    screen.image=(FcScreenImage){NULL,640,480,0};
    screen.dirty=1;
    /* SDL ticks can start at zero. The first frame and event pump are
       immediately eligible even when startup is faster than 15 ms. */
    Uint32 now=(Uint32)SDL_GetTicks();
    screen.last_present=now-250;
    screen.last_pump=now-100;
    if (headless) return 0;
    const char *limit=getenv("FC_MAX_FPS");
    screen.max_fps=limit?atoi(limit):60;
    screen.trace=getenv("FC_PRESENT_TRACE")!=NULL;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS,"1");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) goto failed;
    screen.video=1;
    screen.thread=SDL_GetCurrentThreadID();
    screen.window=SDL_CreateWindow(title,1280,960,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!screen.window) goto failed;
    screen.renderer=make_renderer(screen.window);
    if (!screen.renderer) goto failed;
    SDL_HideCursor();
    fprintf(stderr,"[screen] %s, renderer %s, scaling %s (F12), fullscreen F11\n",
            SDL_GetCurrentVideoDriver(),SDL_GetRendererName(screen.renderer),filters[scale]);
    return 0;
failed:
    fprintf(stderr,"[screen] cannot open window, %s\n",SDL_GetError());
    fc_screen_close();
    return -1;
}
