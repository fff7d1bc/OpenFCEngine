#ifndef FC_REPLAY_LIBRARY_H
#define FC_REPLAY_LIBRARY_H
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#include "replay_note.h"

enum { FC_REPLAY_LIMIT=512, FC_REPLAY_MARK_LIMIT=128 };
enum fc_replay_status { FC_REPLAY_READY, FC_REPLAY_INCOMPLETE, FC_REPLAY_DAMAGED };

/* Snapshot only. Never transfer a pointer or open handle to the viewer.
   mode is 0 for PA and 1 for Crime War, slot is zero based. */
typedef struct {
    wchar_t file[256];
    char date[20], archive[16], sha[65], exe[65];
    uint64_t size, modified, file_id, directory_id;
    uint32_t volume;
    unsigned legacy, saved, status, mode, slot, players, level, custom, assisted, has_carry, ticks;
} fc_replay_entry;

/* Allocate this table once on the heap or in static storage. */
typedef struct {
    unsigned count, omitted, errors;
    fc_replay_entry entries[FC_REPLAY_LIMIT];
} fc_replay_catalog;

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

/* The catalog only checks header and tail. The selection uses the full
   playback validator. The caller closes the verified read-only stream. */
void fc_replay_scan(fc_replay_catalog *catalog);
FILE *fc_replay_open(const fc_replay_entry *entry);
int fc_replay_validate(FILE *file);
int fc_replay_read_header(FILE *file,fc_replay_entry *entry);
/* Pass the pin for this entry. Validation fills the browser's details in
   one pass and leaves the stream open at its original position. */
int fc_replay_inspect(FILE *pin,const fc_replay_entry *entry,fc_replay_details *details);

/* Hold the selected file through the confirmation, including unfinished
   or damaged recordings. Delete consumes that pin even on failure. */
FILE *fc_replay_pin(const fc_replay_entry *entry);
enum { FC_DELETE_FAILED, FC_DELETE_DONE, FC_DELETE_LEDGER_ERROR };
int fc_replay_delete(const fc_replay_entry *entry,FILE *pin);

/* Publish a separate saved-*.fcr. The input and existing copies never change.
   Only tick and text are read from each mark. The output entry is optional.
   Retry only FAILED. REFRESH means the copy was published but the catalog
   entry is unavailable. Only volume and file_id are returned for refocusing. */
enum { FC_SAVE_FAILED, FC_SAVE_DONE, FC_SAVE_REFRESH };
int fc_replay_save(const fc_replay_entry *entry,const fc_replay_mark *marks,
                   unsigned count,fc_replay_entry *saved);
#endif
