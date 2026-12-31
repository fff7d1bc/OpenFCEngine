#ifndef FC_LIBRARY_CHECK_H
#define FC_LIBRARY_CHECK_H

#include "replay/replay_library.h"
enum { REPLAY_LINE=1024 };
int fc_copy_replay_notes(FILE *source,FILE *dest,const fc_replay_mark *marks,unsigned count);

/* The catalog only checks header and tail. The selection uses the full
   playback validator. The caller closes the verified read-only stream. */
typedef void (*fc_replay_visit)(void *context,const fc_replay_entry *rows,
                                unsigned count,unsigned omitted,unsigned errors);
/* The rows are borrowed only during this callback. Return the number of
   files skipped for size before ranking, separate from omitted and errors. */
unsigned fc_replay_scan(void *context,fc_replay_visit visit);
FILE *fc_replay_open(const fc_replay_entry *entry);
int fc_describe_replay(FILE *file,fc_replay_entry *entry,int header_only);
/* Pass the pin for this entry. Validation fills the browser's details in
   one pass and leaves the stream open at its original position. */
int fc_replay_inspect(FILE *pin,const fc_replay_entry *entry,fc_replay_details *details);

/* Hold the selected file through the confirmation, including unfinished
   or damaged recordings. Delete consumes that pin even on failure. */
FILE *fc_replay_pin(const fc_replay_entry *entry);
/* Publish a separate saved-*.fcr. The input and existing copies never change.
   Only tick and text are read from each mark. The output entry is optional.
   Retry only FAILED. REFRESH means the copy was published but the catalog
   entry is unavailable. Only the volume and file ID are returned for refocusing. */
int fc_replay_save(const fc_replay_entry *entry,const fc_replay_mark *marks,
                   unsigned count,fc_replay_entry *saved);
#endif
