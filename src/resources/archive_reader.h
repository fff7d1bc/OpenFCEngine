#ifndef FC_ARCHIVE_READER_H
#define FC_ARCHIVE_READER_H
#include "audio/native_music.h"
#include <stddef.h>
#include <stdint.h>

/* The resource parser and sound packets hold offsets into the same
   four allocations. Retain the trailing word in the block stride. */
typedef struct {
    uint32_t next,position,consumed,references;
    uint8_t payload[FC_MUSIC_CHUNK_BYTES];
    uint32_t reserved;
} FcReadBlock;

enum {
    PC_READ_NEXT=offsetof(FcReadBlock,next),
    PC_READ_POSITION=offsetof(FcReadBlock,position),
    PC_READ_REFERENCES=offsetof(FcReadBlock,references),
    PC_READ_PAYLOAD=offsetof(FcReadBlock,payload)
};

/* The parser and audio service can change the next position or suspend
   reads. A suspended stream still delivers blocks that are ready. */
typedef struct {
    uint32_t phase,length,position,resource,data_base,output;
    uint8_t stopped,seen,range;
} FcReadStream;
extern FcReadStream fc_read_stream;

/* The worker persists across missions. Reopening at the shared-data
   boundary retains the same four nodes. */
void fc_reader_start(void);
void fc_reader_stop(void);
void fc_reader_reset(uint32_t address,FcReadBlock *blocks);
uint32_t fc_reader_open(const char *path);
void fc_reader_close(void);
void fc_reader_recycle(uint32_t node);
uint32_t fc_reader_pump(int deliver);

/* Replay observes the same completed blocks and can wait for an
   outstanding read without removing anything from the queue. */
unsigned fc_reader_ready_count(void);
int fc_reader_busy(void);
int fc_reader_wait(unsigned timeout_ms);

#endif
