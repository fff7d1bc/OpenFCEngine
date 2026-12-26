#ifndef FC_PRESENTATION_H
#define FC_PRESENTATION_H

#include <stdio.h>

/* These are host timestamps from input sampling to the return from the
   presenter. The compositor and display may still have the picture queued.
   Differences of unsigned microseconds survive a counter wrap. */
typedef struct {
    unsigned update,tape,delta,hd,image;
    unsigned sample,draw,scene,unlock,hook,begin,end;
} FcOutputFrame;

typedef struct {
    FcOutputFrame frame,last,worst;
    unsigned armed,linked,intervals,repeats,missed,unavailable;
    unsigned under23,over30,over33,over50,shortest,longest;
    unsigned previous,before,after,following,sample_gap,hook_gap;
    unsigned max_work,work_update,max_output,output_update;
} FcOutputTiming;

/* A menu, map or display transition breaks the current pair. The visit
   still owns its counts and its worst completed interval. */
static inline void fc_output_break(FcOutputTiming *t) {
    t->armed=t->linked=t->previous=t->following=0;
}

static inline void fc_output_return(FcOutputTiming *t,unsigned image,
                                     unsigned begin,unsigned end) {
    if(!t->armed)return;
    t->armed=0;
    if(!image){
        t->unavailable++;
        fc_output_break(t);
        return;
    }
    FcOutputFrame f=t->frame;
    f.image=image;
    f.begin=begin;
    f.end=end;
    if(t->linked && f.hd!=t->last.hd)fc_output_break(t);
    if(t->linked){
        if(f.image==t->last.image){
            t->repeats++;
            return;
        }
        t->missed+=f.image-t->last.image-1;
        unsigned gap=f.end-t->last.end;
        if(!t->intervals || gap<t->shortest)t->shortest=gap;
        t->intervals++;
        t->under23+=gap<23000;
        t->over30+=gap>30000;
        t->over33+=gap>33000;
        t->over50+=gap>50000;
        if(t->following)t->after=gap;
        t->following=gap>t->longest;
        if(t->following){
            t->longest=gap;
            t->worst=f;
            t->before=t->previous;
            t->after=0;
            t->sample_gap=f.sample-t->last.sample;
            t->hook_gap=f.hook-t->last.hook;
        }
        t->previous=gap;
        if(f.unlock-f.sample>t->max_work){
            t->max_work=f.unlock-f.sample;
            t->work_update=f.update;
        }
        if(f.end-f.hook>t->max_output){
            t->max_output=f.end-f.hook;
            t->output_update=f.update;
        }
    }
    t->last=f;
    t->linked=1;
}

/* Keep the hot path free of logging and allocations. A long interval
   followed by a short one can disappear in a whole-visit average. */
static inline void fc_output_report(const FcOutputTiming *t,unsigned id) {
    if(!t->intervals && !t->unavailable && !t->repeats)return;
    fprintf(stderr,"visit-output id=%u intervals=%u min_us=%u max_us=%u under23=%u over30=%u over33=%u over50=%u "
            "repeated=%u missed=%u unavailable=%u max_work_us=%u work_update=%u max_output_us=%u output_update=%u\n",
            id,t->intervals,t->shortest,t->longest,t->under23,t->over30,t->over33,t->over50,
            t->repeats,t->missed,t->unavailable,t->max_work,t->work_update,t->max_output,t->output_update);
    if(!t->longest)return;
    const FcOutputFrame *f=&t->worst;
    fprintf(stderr,"visit-output-peak id=%u update=%u tape=%u delta=%u hd=%u image=%u "
            "before_us=%u gap_us=%u after_us=%u sample_gap_us=%u hook_gap_us=%u "
            "build_us=%u scene_us=%u software_us=%u unlock_hook_us=%u hook_call_us=%u call_us=%u\n",
            id,f->update,f->tape,f->delta,f->hd,f->image,t->before,t->longest,t->after,
            t->sample_gap,t->hook_gap,f->draw-f->sample,f->scene-f->draw,f->unlock-f->scene,
            f->hook-f->unlock,f->begin-f->hook,f->end-f->begin);
}
#endif
