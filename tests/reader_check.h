#ifndef FC_READER_CHECK_H
#define FC_READER_CHECK_H
#include <stdint.h>
#include <stddef.h>

enum { FC_MUSIC_CHUNK_BYTES=0x6000 };

typedef struct {
    uint32_t next,position,consumed,references;
    uint8_t payload[FC_MUSIC_CHUNK_BYTES];
    uint32_t reserved;
} FcReadBlock;

_Static_assert(sizeof(FcReadBlock)==0x6014,"block stride");

typedef struct {
    uint32_t phase,position,ready;
    uint8_t busy,stopped,seen,range;
} FcReadState;

FcReadState fc_test_read_state(void);
uint32_t fc_test_read_open(uint32_t pool,const char *path);
void fc_test_read_seek(uint32_t position,uint32_t resource,uint32_t base);
void fc_test_read_close(void);
int fc_test_read_wait(int timeout);
uint32_t fc_test_read_pump(int deliver);
void fc_test_read_return(uint32_t node);
void fc_test_read_acknowledge(uint32_t packet);

/* One stream is active, first global data and then the chosen mission.
   Only the reader submits reads or replaces the file. */
uint32_t fc_archive_open(const char *requested);
int fc_archive_ready(void);
uint32_t fc_archive_read(uint32_t offset,void *destination,uint32_t amount);

/* Stop taking new requests before draining an in-flight read. The stream
   remains valid for that read until the game thread collects its result. */
int fc_archive_begin_close(void);
void fc_archive_close(void);

/* One archive and at most one read. Keep both the open file and the
   destination alive until finish returns true. Only the game thread
   calls this interface. The worker never touches game state. */
void fc_archive_worker_start(void);
void fc_archive_worker_submit(uint32_t offset,void *destination,uint32_t bytes);
/* Zero polls, a positive value sets a millisecond timeout, -1 drains. */
int fc_archive_worker_finish(int timeout,uint32_t *actual);
void fc_archive_worker_stop(void);

#endif
