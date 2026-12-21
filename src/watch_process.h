#ifndef FC_WATCH_PROCESS_H
#define FC_WATCH_PROCESS_H
#include "replay_library.h"
#include <string.h>

enum fc_watch_result {
    FC_WATCH_FAILED, FC_WATCH_MISSING, FC_WATCH_INCOMPATIBLE,
    FC_WATCH_STOPPED, FC_WATCH_ENDED, FC_WATCH_NO_PICTURE
};
/* The owner publishes one annotated file, even if the viewer stopped early. */
typedef struct {
    unsigned count,drift;
    fc_replay_mark marks[FC_REPLAY_MARK_LIMIT];
} fc_watch_edits;

/* Bookmark rows start at one. Zero means no selection. A bookmark saved
   before the first input can only be shown on the first frame. */
static inline unsigned fc_watch_mark_tick(const fc_replay_details *d,unsigned row){
    if(!row)return 0;
    unsigned tick=d->marks[row-1].tick;
    return tick?tick:1;
}

/* The pause panel borrows its note from the open recording. New marks
   become available for browsing when the player opens the saved copy. */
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
/* Zero plays from the beginning. A one-based bookmark distinguishes
   multiple notes on the same input, including a pre-play bookmark. */
int fc_watch_launch(const fc_replay_entry *entry,const fc_replay_details *details,
                    unsigned selected,fc_watch_edits *edits);
#endif
