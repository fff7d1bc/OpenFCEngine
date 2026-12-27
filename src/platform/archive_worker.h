#ifndef FC_ARCHIVE_WORKER_H
#define FC_ARCHIVE_WORKER_H
#include <stdint.h>

/* One archive and at most one read. Keep both the open file and the
   destination alive until finish returns true. Only the game thread
   calls this interface. The worker never touches game state. */
void fc_archive_worker_start(void);
void fc_archive_worker_submit(uint32_t offset,void *destination,uint32_t bytes);
/* Zero polls, a positive value sets a millisecond timeout, -1 drains. */
int fc_archive_worker_finish(int timeout,uint32_t *actual);
void fc_archive_worker_stop(void);

#endif
