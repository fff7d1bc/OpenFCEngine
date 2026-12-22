#ifndef FC_REPLAY_VIEWER_H
#define FC_REPLAY_VIEWER_H
#include "replay_library.h"

enum fc_watch_result {
    FC_WATCH_FAILED, FC_WATCH_MISSING, FC_WATCH_INCOMPATIBLE,
    FC_WATCH_STOPPED, FC_WATCH_ENDED, FC_WATCH_NO_PICTURE
};
/* The owner publishes one annotated file, even if the viewer stopped early. */
typedef struct {
    unsigned count,drift;
    fc_replay_mark marks[FC_REPLAY_MARK_LIMIT];
} fc_watch_edits;

/* Zero plays from the beginning. A one-based bookmark distinguishes
   multiple notes on the same input, including a pre-play bookmark. */
int fc_watch_launch(const fc_replay_entry *entry,const fc_replay_details *details,
                    unsigned selected,fc_watch_edits *edits);
#endif
