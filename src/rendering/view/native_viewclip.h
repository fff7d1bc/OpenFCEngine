/* Signed projected endpoints and the four crossing values used by the PC. */
#ifndef FC_NATIVE_VIEWCLIP_H
#define FC_NATIVE_VIEWCLIP_H
#include "native_projection.h"

typedef struct { int16_t x,y; } FcClipPoint;
_Static_assert(sizeof(FcClipPoint)==4,"packed projected point");
int fc_clip_line(FcClipPoint *first,FcClipPoint *second,uint8_t split);
int fc_clip_packed_line(void *first,void *second,uint8_t split);

enum {
    VC_FULL_WIDTH_MAX=FC_PROJECT_WIDTH-1, VC_HALF_WIDTH_MAX=FC_PROJECT_WIDTH/2-1,
    VC_HEIGHT_MAX=FC_PROJECT_HEIGHT-1
};
enum ViewLineDecision {
    VC_ACCEPT, VC_REJECT, VC_VERTICAL, VC_HORIZONTAL, VC_PROJECT_X, VC_PROJECT_Y,
    VC_PARTIAL
};
typedef struct { int32_t low,high; } FcClipBounds;
static inline FcClipBounds fc_clip_bounds(int32_t first,int32_t second,int reverse) {
    return reverse?(FcClipBounds){second,first}:(FcClipBounds){first,second};
}

/* The right edge is supplied by the active view. Preserve the early
   rejection before fetching it, and classify again after the x pass. */
static inline int fc_clip_offscreen(FcClipBounds x,FcClipBounds y) {
    return y.high<0 || y.low>VC_HEIGHT_MAX || x.high<0;
}
static inline enum ViewLineDecision fc_clip_window(FcClipBounds x,FcClipBounds y,int32_t right) {
    if (x.low>right) return VC_REJECT;
    if (y.low>=0 && y.high<=VC_HEIGHT_MAX && x.low>=0 && x.high<=right) return VC_ACCEPT;
    return VC_PARTIAL;
}
static inline uint32_t fc_clip_axis(int32_t value,uint32_t limit) {
    if (value<0) return 0;
    return value>(int32_t)limit?limit:(uint32_t)value;
}
typedef struct {
    double left;
    float slope,right,top,bottom;
} ViewClipCrossings;

static inline uint32_t viewclip_limit(uint8_t split) {
    return split?VC_HALF_WIDTH_MAX:VC_FULL_WIDTH_MAX;
}

static inline double viewclip_precision(double value,int single) {
    if (single) {
        volatile float short_value=(float)value;
        return short_value;
    }
    volatile double normal=value;
    return normal;
}

/* The caller has already eliminated zero deltas along both axes.
   The slope and three crossings are stored as floats. The y intercept
   stays live in the x87 unit through the choice of the first edge.
   Even a half-width layout uses the full-width factor at this step. */
static inline ViewClipCrossings viewclip_crossings(int32_t x,int32_t y,
        int32_t dx,int32_t dy,double minus_width,double height,int single) {
    ViewClipCrossings v;
    double slope=viewclip_precision((double)dy/(double)dx,1);
    v.slope=(float)slope;
    double rise=viewclip_precision(x*slope,single);
    v.left=viewclip_precision(y-rise,single);
    double width_rise=viewclip_precision(minus_width*slope,single);
    double top_delta=viewclip_precision(height-v.left,single);
    v.top=(float)-viewclip_precision(v.left/slope,single);
    v.right=(float)viewclip_precision(v.left-width_rise,single);
    v.bottom=(float)viewclip_precision(top_delta/slope,single);
    return v;
}
#endif
