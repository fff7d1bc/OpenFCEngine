#ifndef FC_REPLAY_RETENTION_H
#define FC_REPLAY_RETENTION_H
#include "replay_library.h"

/* Off until the owner explicitly selects a limit in Replays. Older files
   are never discovered from a directory scan or added retroactively.
   Only an absent ledger means OFF by default. Busy or invalid policy
   returns UNKNOWN for the limit and -1 for potentially tracked matches. */
#define FC_RETENTION_UNKNOWN (~0u)
unsigned fc_retention_limit(void);
int fc_retention_set(unsigned limit);
int fc_retention_tracked(const fc_replay_entry *e);
int fc_retention_keep(const fc_replay_entry *e);

/* Live writer only. A setting change invalidates every outstanding ticket.
   The close routine consumes the stream, returning the normal fclose result. */
uint64_t fc_retention_start(void);
int fc_retention_close(uint64_t ticket,FILE *writer,const char *path,unsigned bytes);
#endif
