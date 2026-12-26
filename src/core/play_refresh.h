#ifndef FC_PLAY_REFRESH_H
#define FC_PLAY_REFRESH_H

/* A completed game picture has its own cadence. The host's throttle for
   ordinary surface writes can discard the next picture after a late draw.
   One input sample owns both cameras and the final request to present. */
typedef struct {
    unsigned unlocked;
    int tactical,requested;
} FcPlayRefresh;

enum { FC_FRAME_LEFT=1, FC_FRAME_RIGHT=2, FC_FRAME_BOTH=3 };

static inline void fc_play_unlock(FcPlayRefresh *r,int split,unsigned view) {
    if(!split)r->unlocked=FC_FRAME_BOTH;
    else if(view==0)r->unlocked=FC_FRAME_LEFT;
    else if(view==1)r->unlocked|=FC_FRAME_RIGHT;
    else r->unlocked=0;
}

static inline int fc_play_refresh_due(FcPlayRefresh r,int unchanged) {
    return !unchanged && r.requested && !r.tactical && r.unlocked==FC_FRAME_BOTH;
}
#endif
