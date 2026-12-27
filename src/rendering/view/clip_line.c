/* Clip the reticle, stroke and beam endpoints in quarter pixels.
   The renderer also consumes the mutated points on a second-pass reject. */
#include "native_viewclip.h"
#include <string.h>

static void clip_x(FcClipPoint *p,const ViewClipCrossings *v,int right) {
    if (p->x<0) {
        p->x=0;
        p->y=(int16_t)(int64_t)v->left;
    } else if (p->x>right) {
        p->x=(int16_t)right;
        p->y=(int16_t)(int64_t)v->right;
    }
}

static void clip_y(FcClipPoint *p,const ViewClipCrossings *v) {
    if (p->y<0) {
        p->x=(int16_t)(int64_t)v->top;
        p->y=0;
    } else if (p->y>VC_HEIGHT_MAX) {
        p->x=(int16_t)(int64_t)v->bottom;
        p->y=VC_HEIGHT_MAX;
    }
}

int fc_clip_line(FcClipPoint *a,FcClipPoint *b,uint8_t split) {
    int right=(int)viewclip_limit(split);
    ViewClipCrossings v;
    for (int pass=0;;++pass) {
        FcClipBounds x=fc_clip_bounds(a->x,b->x,a->x>b->x);
        FcClipBounds y=fc_clip_bounds(a->y,b->y,a->y>b->y);
        if (fc_clip_offscreen(x,y)) return 0;
        switch (fc_clip_window(x,y,right)) {
        case VC_REJECT: return 0;
        case VC_ACCEPT: return 1;
        default: break;
        }
        if (a->x==b->x) {
            a->y=(int16_t)fc_clip_axis(a->y,VC_HEIGHT_MAX);
            b->y=(int16_t)fc_clip_axis(b->y,VC_HEIGHT_MAX);
            return 1;
        }
        if (a->y==b->y) {
            a->x=(int16_t)fc_clip_axis(a->x,right);
            b->x=(int16_t)fc_clip_axis(b->x,right);
            return 1;
        }
        if (pass) {
            clip_y(a,&v);
            clip_y(b,&v);
            return 1;
        }
        /* Even in split view the original uses the full-width crossing.
           Reclassify after truncation. A diagonal can become horizontal,
           vertical or wholly off-screen before either y edge is clipped. */
        v=viewclip_crossings(a->x,a->y,a->x-b->x,a->y-b->y,
                             -VC_FULL_WIDTH_MAX,VC_HEIGHT_MAX,0);
        clip_x(a,&v,right);
        clip_x(b,&v,right);
    }
}

/* The points can be unaligned fields in different packed records. */
int fc_clip_packed_line(void *first,void *second,uint8_t split) {
    FcClipPoint a,b;
    memcpy(&a,first,sizeof a);
    memcpy(&b,second,sizeof b);
    int visible=fc_clip_line(&a,&b,split);
    memcpy(first,&a,sizeof a);
    memcpy(second,&b,sizeof b);
    return visible;
}
