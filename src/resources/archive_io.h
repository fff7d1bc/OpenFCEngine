#ifndef FC_ARCHIVE_IO_H
#define FC_ARCHIVE_IO_H

#include <stdint.h>

/* One stream is active, first global data and then the chosen mission.
   Only the reader submits reads or replaces the file. */
uint32_t fc_archive_open(const char *requested);
int fc_archive_ready(void);
uint32_t fc_archive_read(uint32_t offset,void *destination,uint32_t amount);

/* Stop taking new requests before draining an in-flight read. The stream
   remains valid for that read until the game thread collects its result. */
int fc_archive_begin_close(void);
void fc_archive_close(void);

#endif
