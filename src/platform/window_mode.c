/* The renderer owns the internal resolution. These are SDL client bounds.
   Keep the desktop mode intact even when switching monitors. */
#include <stdio.h>
#include "platform/game_window.h"
#include <SDL3/SDL.h>
#include "platform/fc_screen.h"
#include "window_mode.h"
#include "display_mode.h"


static SDL_Window *window;
static fc_profile_store *settings;
static fc_window_rect normal;
static int current,previous=FC_FULLSCREEN;
static int resolution,ratio;

const char *fc_window_name(int mode){
    static const char *names[]={"WINDOWED","FULLSCREEN","BORDERLESS"};
    return names[mode];
}
int fc_window_mode(void){return current;}

static void remember_normal(void){
    if(!window || current!=FC_WINDOWED)return;
    /* Two shortcuts can be queued together. Save the restored rectangle
       only after the desktop has applied it, never the old borderless size. */
    if(!SDL_SyncWindow(window) ||
       (SDL_GetWindowFlags(window)&(SDL_WINDOW_MINIMIZED|SDL_WINDOW_MAXIMIZED)))return;
    int x,y,w,h;
    if(SDL_GetWindowPosition(window,&x,&y) && SDL_GetWindowSize(window,&w,&h) && w>0 && h>0){
        normal.x=x;normal.y=y;normal.w=w;normal.h=h;
    }
}

static SDL_DisplayID display_for(SDL_Rect rect){
    /* Work with signed desktop coordinates. Forget positions on unplugged screens. */
    int count=0;
    SDL_DisplayID *displays=SDL_GetDisplays(&count),best=0;
    int64_t area=0;
    for(int i=0;i<count;i++){
        SDL_Rect bounds,part;
        if(SDL_GetDisplayBounds(displays[i],&bounds) && SDL_GetRectIntersection(&rect,&bounds,&part)
           && (int64_t)part.w*part.h>area){area=(int64_t)part.w*part.h;best=displays[i];}
    }
    SDL_free(displays);
    return best;
}
static bool request_bounds(int x,int y,int w,int h){
    if(!SDL_SetWindowSize(window,w,h))
        fprintf(stderr,"window size request failed: %s\n",SDL_GetError());
    if(SDL_SetWindowPosition(window,x,y))return true;
    /* For example, Wayland can leave placement entirely to the compositor. */
    fprintf(stderr,"window position left to desktop: %s\n",SDL_GetError());
    return false;
}
static void place(SDL_DisplayID monitor,int restore,int fullscreen){
    SDL_Rect work;
    if(!SDL_GetDisplayUsableBounds(monitor,&work) && !SDL_GetDisplayBounds(monitor,&work))return;
    int top=0,left=0,bottom=0,right=0;
    SDL_GetWindowBordersSize(window,&top,&left,&bottom,&right);
    int available_w=work.w-left-right,available_h=work.h-top-bottom;
    if(available_w<1 || available_h<1)return;

    /* Original keeps the familiar 2x client. HD uses physical pixels.
       Prefer the last manual rectangle only for the same requested size. */
    FcDisplayPixels requested=fc_window_target(resolution,ratio);
    int rw=requested.w,rh=requested.h;
    int w=rw,h=rh;
    if(restore && normal.requested_w==rw && normal.requested_h==rh){
        w=normal.w;h=normal.h;
    }else{
        /* Until the move is applied the renderer measures the old display.
           Backing pixel density is independent of desktop UI scaling. */
        const SDL_DisplayMode *target=NULL;
        if(monitor!=SDL_GetDisplayForWindow(window) &&
           (SDL_GetWindowFlags(window)&SDL_WINDOW_HIGH_PIXEL_DENSITY))
            target=SDL_GetDesktopDisplayMode(monitor);
        if(target && target->pixel_density>0){
            w=(int)(rw/target->pixel_density+0.5f);
            h=(int)(rh/target->pixel_density+0.5f);
        }else{
            int cw,ch,pw=0,ph=0;
            SDL_GetWindowSize(window,&cw,&ch);
            SDL_Renderer *renderer=SDL_GetRenderer(window);
            if(renderer)SDL_GetCurrentRenderOutputSize(renderer,&pw,&ph);
            if(pw>0 && ph>0 && cw>0 && ch>0){
                w=(rw*cw+pw/2)/pw;h=(rh*ch+ph/2)/ph;
            }
        }
    }
    if(w>available_w || h>available_h){
        if((int64_t)w*available_h>(int64_t)h*available_w){
            h=(int)((int64_t)h*available_w/w);w=available_w;
        }else{
            w=(int)((int64_t)w*available_h/h);h=available_h;
        }
    }
    w=SDL_max(w,1);h=SDL_max(h,1);
    int x=work.x+left,y=work.y+top;
    x+=restore?SDL_clamp(normal.x-x,0,available_w-w):(available_w-w)/2;
    y+=restore?SDL_clamp(normal.y-y,0,available_h-h):(available_h-h)/2;
    normal=(fc_window_rect){x,y,w,h,rw,rh};
    fprintf(stderr,"window placement screen=%u requested=%dx%d client=%dx%d at=%d,%d work=%dx%d\n",
            monitor,rw,rh,w,h,x,y,work.w,work.h);
    /* SDL3 can queue an asynchronous move. A desktop fullscreen request
       selects its display from the window's current position. Wait only
       when the pending move needs to cross a display boundary. */
    if(request_bounds(x,y,w,h) && fullscreen && SDL_GetDisplayForWindow(window)!=monitor &&
       !SDL_SyncWindow(window))
        fprintf(stderr,"window move pending at fullscreen: %s\n",SDL_GetError());
}

static void apply_mode(int mode,SDL_DisplayID monitor,int restore,int opening){
    if(!monitor)monitor=SDL_GetPrimaryDisplay();
    SDL_Rect bounds={0};
    if(mode==FC_BORDERLESS && !SDL_GetDisplayBounds(monitor,&bounds)){
        fprintf(stderr,"window missing display bounds, using fullscreen\n");
        mode=FC_FULLSCREEN;
    }
    if(SDL_GetWindowFlags(window)&SDL_WINDOW_MAXIMIZED)SDL_RestoreWindow(window);
    if(current==FC_FULLSCREEN)fc_screen_fullscreen(0);
    if(current==FC_BORDERLESS){
        SDL_SetWindowBordered(window,true);
        SDL_SetWindowResizable(window,true);
    }
    current=mode;
    if(mode!=FC_WINDOWED)previous=mode;
    /* At startup the saved rectangle already identifies the monitor.
       Never replace it with a readback of the initial SDL window. */
    if(opening || mode!=FC_BORDERLESS)place(monitor,restore,mode==FC_FULLSCREEN);
    if(mode==FC_BORDERLESS){
        /* An ordinary undecorated window, no SDL fullscreen focus policy. */
        SDL_SetWindowResizable(window,false);
        SDL_SetWindowBordered(window,false);
        request_bounds(bounds.x,bounds.y,bounds.w,bounds.h);
    }else if(mode==FC_FULLSCREEN)fc_screen_fullscreen(1);
    fprintf(stderr,"window mode=%s screen=%u\n",fc_window_name(current),monitor);
}

/* The software picture fits the existing client. Record its new requested
   size without resizing the client or losing a manual window placement. */
void fc_window_keep_for_original(void){
    resolution=FC_RES_ORIGINAL;
    ratio=FC_RATIO_4_3;
    FcDisplayPixels request=fc_window_target(resolution,ratio);
    normal.requested_w=request.w;
    normal.requested_h=request.h;
}

void fc_window_set(int mode,int height,int aspect){
    aspect=fc_display_aspect(height,aspect);
    int changed=height!=resolution || aspect!=ratio;
    resolution=height;ratio=aspect;
    if(!window){current=mode;return;}
    if(mode==current && !changed)return;
    remember_normal();
    apply_mode(mode,SDL_GetDisplayForWindow(window),!changed && normal.w>0,0);
}

void fc_window_init(fc_profile_store *store,int mode,int height,int aspect){
    settings=store;
    current=FC_WINDOWED;previous=FC_FULLSCREEN;
    normal=(fc_window_rect){0};
    window=fc_game_window();
    if(!window){current=mode;return;}
#ifdef _WIN32
    /* Borderless fills the monitor. Keep the Windows popup style used
       before SDL3 so the taskbar can stay behind it. Respect overrides. */
    SDL_SetHintWithPriority("SDL_BORDERLESS_WINDOWED_STYLE","0",SDL_HINT_DEFAULT);
#endif
    resolution=height;ratio=fc_display_aspect(height,aspect);
    int restore=0;
    SDL_DisplayID monitor=0;
    if(settings && fc_profile_window(settings,&normal,0)==FC_PROFILE_OK){
        monitor=display_for((SDL_Rect){normal.x,normal.y,normal.w,normal.h});
        restore=monitor!=0;
    }
    if(!monitor)monitor=SDL_GetDisplayForWindow(window);
    apply_mode(mode,monitor,restore,1);
}
/* A viewer can restore the same monitor and bounds as its owner, but
   never publishes interim child-window geometry on return. */
void fc_window_read_only(void){settings=NULL;}
void fc_window_close(void){
    if(window && settings){
        remember_normal();
        if(normal.w && fc_profile_window(settings,&normal,1)!=FC_PROFILE_OK)
            fprintf(stderr,"could not save window placement\n");
    }
    settings=NULL;
    window=NULL;
}
void fc_window_shortcut(void){
    fc_window_set(current==FC_WINDOWED?previous:FC_WINDOWED,resolution,ratio);
}
