#ifndef FC_REPLAY_BOOKMARKS_H
#define FC_REPLAY_BOOKMARKS_H
#include "replay_library.h"
#include <stdio.h>
#include <string.h>

/* Keep the time index five seconds deeper than the ten-second picture
   cache. If a rewind goes beyond the retained images we still know
   exactly which input to seek to. Store one tick per clock unit, plus
   the last complete picture at or before the boundary. */
enum { FC_WATCH_BACK_UNITS=5*300, FC_WATCH_HISTORY=3*FC_WATCH_BACK_UNITS+1 };
typedef struct {
    uint64_t elapsed;
    unsigned tick;
} fc_watch_point;
typedef struct {
    fc_watch_point pictures[FC_WATCH_HISTORY];
    unsigned first,count,latest,previous;
} fc_watch_history;

static inline void fc_watch_remember(fc_watch_history *h,unsigned tick,uint64_t elapsed){
    /* A second picture at the same clock is still a valid pause point. */
    if(tick<=h->latest)return;
    h->previous=h->latest;
    h->latest=tick;
    unsigned tail=(h->first+h->count)%FC_WATCH_HISTORY;
    if(h->count){
        const fc_watch_point *last=&h->pictures[(tail+FC_WATCH_HISTORY-1)%FC_WATCH_HISTORY];
        if(elapsed<=last->elapsed)return;
    }
    while(h->count>1){
        unsigned next=(h->first+1)%FC_WATCH_HISTORY;
        if(elapsed-h->pictures[next].elapsed<FC_WATCH_HISTORY-1)break;
        h->first=next;
        --h->count;
    }
    h->pictures[tail]=(fc_watch_point){elapsed,tick};
    ++h->count;
}

/* A selected bookmark names an exact input even if it drew nothing.
   Stepping and rewinding stop only on complete pictures. */
static inline int fc_watch_picture_due(unsigned tick,unsigned target,unsigned selected){
    return target && (tick==target || (!selected && tick>target));
}

/* Clamp short visits to their first picture. The tactical map may have
   consumed more inputs since the last draw. Count that time too. */
static inline fc_watch_point fc_watch_back(const fc_watch_history *h,unsigned tick,uint64_t elapsed){
    fc_watch_point back={0};
    for(unsigned i=0;i<h->count;i++){
        const fc_watch_point *p=&h->pictures[(h->first+i)%FC_WATCH_HISTORY];
        if(p->tick>=tick || p->elapsed>elapsed || (back.tick && elapsed-p->elapsed<FC_WATCH_BACK_UNITS))break;
        back=*p;
    }
    return back;
}

/* A restarted viewer sees the earlier edits in time order. The owner
   keeps the unsaved originals separately and writes them only once. */
static inline int fc_watch_pending(fc_replay_details *d,const fc_replay_mark *marks,unsigned count){
    if(!count)return 1;
    if(count>FC_REPLAY_MARK_LIMIT || d->total>FC_REPLAY_MARK_LIMIT-count || d->count!=d->total)return 0;
    for(unsigned i=0;i<count;i++){
        unsigned j=d->count;
        while(j && d->marks[j-1].tick>marks[i].tick){
            d->marks[j]=d->marks[j-1];
            --j;
        }
        d->marks[j]=marks[i];
        d->count++;
        d->total++;
    }
    return 1;
}

/* Bookmark rows start at one. Zero means no selection. A bookmark saved
   before the first input can only be shown on the first frame. */
static inline unsigned fc_watch_mark_tick(const fc_replay_details *d,unsigned row){
    if(!row)return 0;
    unsigned tick=d->marks[row-1].tick;
    return tick?tick:1;
}

/* The pause panel borrows notes from this viewer's starting list. */
typedef struct {
    const char *note;
    unsigned next_row;
} fc_pause_bookmarks;

static inline fc_pause_bookmarks fc_watch_bookmarks_at(const fc_replay_details *d,
                                                       unsigned tick,unsigned selected){
    fc_pause_bookmarks pause={0};
    for(unsigned row=1;row<=d->count;row++){
        const fc_replay_mark *mark=&d->marks[row-1];
        if(mark->tick<=tick){
            /* Play to Mark shows only the chosen row, even if it is blank.
               An ordinary pause shows the last note for this frame. */
            if((!selected || selected==row) && fc_watch_mark_tick(d,row)==tick &&
               mark->text[0] && !mark->text[FC_REPLAY_NOTE_MAX])pause.note=mark->text;
            continue;
        }

        /* Next Bookmark stops once per tick. Adding a note keeps the
           plain bookmark, so prefer the first note on that next tick. */
        if(!pause.next_row)pause.next_row=row;
        else if(mark->tick!=d->marks[pause.next_row-1].tick)break;
        if(mark->text[0]){
            pause.next_row=row;
            break;
        }
    }
    return pause;
}

/* The menu face has 55 cells per line. Notes use at most two lines. */
static inline void wrap_note(char text[104],const char *note){
    size_t n=strlen(note),split=50;
    if(n<=50){snprintf(text,104,"%s\n",note);return;}
    while(split>n-51 && split>25 && note[split]!=' ')--split;
    if(note[split]!=' ')split=50;
    snprintf(text,104,"%.*s\n%s",(int)split,note,note+split+(note[split]==' '));
}

#endif
