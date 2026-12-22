/* The renderer owns the internal resolution. These are SDL client bounds.
   Keep the desktop mode intact even when switching monitors. */
#include <stdio.h>
#include "platform/game_window.h"
#include <SDL.h>
#include "win32hle.h"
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
    if(!window || current!=FC_WINDOWED ||
       (SDL_GetWindowFlags(window)&(SDL_WINDOW_MINIMIZED|SDL_WINDOW_MAXIMIZED)))return;
    SDL_GetWindowPosition(window,&normal.x,&normal.y);
    SDL_GetWindowSize(window,&normal.w,&normal.h);
}

static int display_for(SDL_Rect rect){
    /* Work with signed desktop coordinates. Forget positions on unplugged screens. */
    int count=SDL_GetNumVideoDisplays(),best=-1,area=0;
    for(int i=0;i<count;i++){
        SDL_Rect bounds,part;
        if(!SDL_GetDisplayBounds(i,&bounds) && SDL_IntersectRect(&rect,&bounds,&part)
           && part.w*part.h>area){area=part.w*part.h;best=i;}
    }
    return best;
}
static void place(int monitor,int restore){
    SDL_Rect work;
    if(SDL_GetDisplayUsableBounds(monitor,&work) && SDL_GetDisplayBounds(monitor,&work))return;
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
        int cw,ch,pw=0,ph=0;
        SDL_GetWindowSize(window,&cw,&ch);
        SDL_Renderer *renderer=SDL_GetRenderer(window);
        if(renderer)SDL_GetRendererOutputSize(renderer,&pw,&ph);
        if(pw>0 && ph>0 && cw>0 && ch>0){
            w=(rw*cw+pw/2)/pw;h=(rh*ch+ph/2)/ph;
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
    SDL_SetWindowSize(window,w,h);
    SDL_SetWindowPosition(window,x,y);
    fprintf(stderr,"window placement screen=%d requested=%dx%d client=%dx%d at=%d,%d work=%dx%d\n",
            monitor,rw,rh,w,h,x,y,work.w,work.h);
}

void fc_window_set(int mode,int height,int aspect){
    aspect=fc_display_aspect(height,aspect);
    int changed=height!=resolution || aspect!=ratio;
    resolution=height;ratio=aspect;
    if(!window){current=mode;return;}
    if(mode==current && !changed)return;
    int monitor=SDL_GetWindowDisplayIndex(window);
    if(monitor<0)monitor=0;
    SDL_Rect bounds;
    if(mode==FC_BORDERLESS && SDL_GetDisplayBounds(monitor,&bounds)<0){
        fprintf(stderr,"window missing display bounds, using fullscreen\n");
        mode=FC_FULLSCREEN;
    }
    remember_normal();
    if(SDL_GetWindowFlags(window)&SDL_WINDOW_MAXIMIZED)SDL_RestoreWindow(window);
    if(current==FC_FULLSCREEN)hle_screen_fullscreen(0);
    if(current==FC_BORDERLESS){
        SDL_SetWindowBordered(window,SDL_TRUE);
        SDL_SetWindowResizable(window,SDL_TRUE);
    }
    current=mode;
    if(mode!=FC_WINDOWED)previous=mode;
    if(mode==FC_BORDERLESS){
        /* An ordinary undecorated window, no SDL fullscreen focus policy. */
        SDL_SetWindowResizable(window,SDL_FALSE);
        SDL_SetWindowBordered(window,SDL_FALSE);
        SDL_SetWindowPosition(window,bounds.x,bounds.y);
        SDL_SetWindowSize(window,bounds.w,bounds.h);
    }else{
        place(monitor,!changed && normal.w>0);
        if(mode==FC_FULLSCREEN)hle_screen_fullscreen(1);
    }
    fprintf(stderr,"window mode=%s screen=%d\n",fc_window_name(current),monitor);
}

void fc_window_init(fc_profile_store *store,int mode,int height,int aspect){
    settings=store;
    window=fc_game_window();
    if(!window){current=mode;return;}
    resolution=height;ratio=fc_display_aspect(height,aspect);
    int restore=0,monitor=-1;
    if(settings && fc_profile_window(settings,&normal,0)==FC_PROFILE_OK){
        monitor=display_for((SDL_Rect){normal.x,normal.y,normal.w,normal.h});
        restore=monitor>=0;
    }
    if(monitor<0)monitor=SDL_GetWindowDisplayIndex(window);
    place(monitor<0?0:monitor,restore);
    fc_window_set(mode,height,aspect);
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
