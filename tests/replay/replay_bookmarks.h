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

/* The viewer knows the duration from the browser's inspection. During its
   own validation pass, map each half-unit of the timeline to the first
   input at or after that time. A long recording costs the same as a short
   one. Neither seeking nor a hover needs to touch the playback stream. */
enum { FC_WATCH_TRACK=1000 };
typedef struct {
    fc_watch_point point[FC_WATCH_TRACK+1],last;
    uint64_t duration;
    unsigned ticks,next;
} fc_watch_timeline;
fc_watch_timeline *fc_watch_index(void);

typedef struct {
    fc_watch_point pictures[FC_WATCH_HISTORY];
    unsigned first,count,latest,previous;
} fc_watch_history;

void fc_watch_remember(fc_watch_history *h,unsigned tick,uint64_t elapsed);
int fc_watch_picture_due(unsigned tick,unsigned target,unsigned selected);
fc_watch_point fc_watch_back(const fc_watch_history *h,unsigned tick,uint64_t elapsed);
int fc_watch_pending(fc_replay_details *d,const fc_replay_mark *marks,unsigned count);
unsigned fc_watch_mark_tick(const fc_replay_details *d,unsigned row);

/* The pause panel borrows notes from this viewer's starting list. */
typedef struct {
    const char *note;
    unsigned next_row;
} fc_pause_bookmarks;

fc_pause_bookmarks fc_watch_bookmarks_at(const fc_replay_details *d,unsigned tick,unsigned selected);

#endif
