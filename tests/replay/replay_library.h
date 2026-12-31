#ifndef FC_REPLAY_LIBRARY_H
#define FC_REPLAY_LIBRARY_H
#include <stdio.h>
#include "replay/replay_storage.h"
#include "replay_note.h"

enum { FC_REPLAY_MARK_LIMIT=128 };
enum fc_replay_status {
    FC_REPLAY_READY, FC_REPLAY_INCOMPLETE, FC_REPLAY_DAMAGED, FC_REPLAY_LOAD_FAILED
};

/* Observe a single browser selection in the replay fixtures. The native
   file adapter receives only the embedded directory snapshot. */
typedef struct {
    fc_replay_file source;
    char archive[16], sha[65];
    uint32_t saved, status, mode, slot, players, level, custom, assisted, ticks;
} fc_replay_entry;
_Static_assert(sizeof(fc_replay_entry)==(sizeof(wchar_t)==2?696:1208),"viewer entry");

typedef struct {
    uint32_t tick;
    uint64_t elapsed; /* 300 units per second, derived from input deltas */
    char text[FC_REPLAY_NOTE_MAX+1];
} fc_replay_mark;
typedef struct {
    uint32_t ticks;
    uint32_t custom_bytes; /* Local hint for the viewer, never stored in a recording. */
    uint64_t elapsed;
    unsigned count, total; /* retained bookmarks and total present */
    fc_replay_mark marks[FC_REPLAY_MARK_LIMIT];
} fc_replay_details;

int fc_replay_delete(const fc_replay_entry *entry,FILE *pin);
#endif
