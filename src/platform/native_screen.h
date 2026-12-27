/* Deterministic output geometry and timing, shared by the SDL presenter
   and standalone checks. All viewport coordinates count output pixels. */
#ifndef FC_NATIVE_SCREEN_H
#define FC_NATIVE_SCREEN_H

#include "display_mode.h"
#include <math.h>
#include <stdint.h>

typedef enum {
    FC_SCALE_SHARP, FC_SCALE_SMOOTH, FC_SCALE_CRT, FC_SCALE_NEAREST, FC_SCALE_INTEGER,
    FC_SCALE_COUNT
} FcScale;

typedef struct {
    FcDisplayPixels source;
    FcMenuView destination;
    int prescale;
} FcPictureLayout;

/* Original gameplay may request whole pixels. Other pictures, including
   the 640 by 480 menu, use the whole fitted area. */
static inline FcPictureLayout fc_picture_layout(FcDisplayPixels src,FcDisplayPixels out,FcScale filter) {
    FcPictureLayout result={.source=src};
    if (src.w<=0 || src.h<=0 || out.w<=0 || out.h<=0) return result;
    int sx=out.w/src.w,sy=out.h/src.h;
    int whole=sx<sy?sx:sy;
    FcDisplayPixels size;
    if (src.w==640 && src.h==480) {
        size=fc_classic_fit(out.w,out.h,filter==FC_SCALE_INTEGER);
    } else if (filter==FC_SCALE_INTEGER && whole) {
        size=(FcDisplayPixels){src.w*whole,src.h*whole};
    } else if ((int64_t)src.w*out.h<(int64_t)src.h*out.w) {
        size=(FcDisplayPixels){(int)((int64_t)out.h*src.w/src.h),out.h};
    } else {
        size=(FcDisplayPixels){out.w,(int)((int64_t)out.w*src.h/src.w)};
    }
    result.destination=(FcMenuView){(out.w-size.w)/2,(out.h-size.h)/2,size.w,size.h};
    if ((filter==FC_SCALE_SHARP || filter==FC_SCALE_CRT) &&
        (size.w!=src.w*whole || size.h!=src.h*whole)) result.prescale=whole;
    return result;
}

static inline int fc_screen_clamp(int value,int limit) {
    return value<0?0:value>=limit?limit-1:value;
}

/* Software gameplay maps the last whole window point to the last pixel.
   Menu edges instead follow the same rounding used to draw each button. */
static inline int fc_picture_coordinate(float point,int window,int output,
                                        int offset,int extent,int units) {
    int pixel=(int)point;
    if (window>0) pixel=(int)((int64_t)pixel*output/window);
    if (extent<=0) return pixel;
    if (window>0 && output>0) {
        int edge=(int)((int64_t)(offset+extent)*window/output);
        if ((int)point>=edge-1) return units-1;
    }
    int cell=(int)(((int64_t)pixel-offset)*units/extent);
    return fc_screen_clamp(cell,units);
}

typedef struct { int x,y; } FcScreenPoint;

static inline FcScreenPoint fc_picture_pointer(FcPictureLayout shown,FcDisplayPixels window,
                                                  FcDisplayPixels output,float x,float y,int original) {
    if (window.w<=0 || window.h<=0) window=(FcDisplayPixels){0};
    FcDisplayPixels src=shown.source;
    if (!original && src.w==640 && src.h==480 && window.w && output.w>1 && output.h>1) {
        FcMenuView v=fc_menu_view(output.w,output.h);
        return (FcScreenPoint){
            fc_screen_clamp(fc_menu_cell(x,window.w,output.w,v.x,v.w,640),640),
            fc_screen_clamp(fc_menu_cell(y,window.h,output.h,v.y,v.h,480),480)
        };
    }
    FcMenuView v=shown.destination;
    if (v.w<=0 || v.h<=0) v=(FcMenuView){0};
    return (FcScreenPoint){fc_picture_coordinate(x,window.w,output.w,v.x,v.w,src.w),
                             fc_picture_coordinate(y,window.h,output.h,v.y,v.h,src.h)};
}

/* The bottom third of each source row is darkened in CRT mode. */
static inline FcMenuView fc_scanline(FcPictureLayout shown,int line) {
    FcMenuView v=shown.destination;
    int h=shown.source.h;
    int64_t end=(int64_t)(line+1)*v.h;
    int top=(int)((3*end-v.h)/(3*h));
    int bottom=(int)(end/h);
    return (FcMenuView){v.x,v.y+top,v.w,bottom>top?bottom-top:1};
}

typedef struct {
    uint64_t previous_deadline,previous_present;
    double mean_seconds;
    int intervals,refresh,stable;
} FcPresentationClock;

/* Measure work after the previous present. A slow frame can increase its
   refresh count immediately. Require a second of headroom to lower it.
   Loading stalls are excluded from the estimate. */
static inline uint64_t fc_presentation_deadline(FcPresentationClock *clock,uint64_t now,
                                                uint64_t frequency,int refresh,int max_fps) {
    clock->refresh=refresh;
    if (!clock->previous_present || !frequency) {
        clock->intervals=1;
        clock->previous_deadline=now;
        return now;
    }
    double seconds=(now-clock->previous_present)/(double)frequency;
    if (seconds<0.1) {
        double old=clock->mean_seconds;
        clock->mean_seconds=old>0?old*0.9+seconds*0.1:seconds;
    }
    double interval=1.0/refresh;
    int minimum=max_fps>0?(int)(refresh/(double)max_fps+0.25):1;
    int maximum=refresh/20;
    if (minimum<1) minimum=1;
    if (maximum<1) maximum=1;
    int target=(int)ceil(clock->mean_seconds/interval-0.6);
    if (target<minimum) target=minimum;
    if (target>maximum) target=maximum;
    if (target<clock->intervals) {
        clock->stable++;
        if (clock->stable*clock->intervals<refresh) target=clock->intervals;
        else clock->stable=0;
    } else clock->stable=0;
    clock->intervals=target;

    uint64_t deadline=clock->previous_deadline+(uint64_t)(target*interval*frequency);
    if (deadline<=now || deadline-now>=frequency) deadline=now;
    clock->previous_deadline=deadline;
    return deadline;
}

#endif
