#ifndef FC_GAME_MEMORY_H
#define FC_GAME_MEMORY_H

#include <stdint.h>
#include <stddef.h>

/* Objects in the shared game arena use 32-bit offsets on both hosts.
   Direct allocations accept zero and reserve at least one aligned unit. */
#define FC_GAME_MAX_BYTES UINT32_C(0xffffffe0)
static inline uint32_t fc_game_block_size(uint32_t bytes) {
    if (bytes>FC_GAME_MAX_BYTES) return 0;
    return bytes?(bytes+15u)&~15u:16u;
}

/* Pool payloads have a four-byte length prefix. Empty payloads have no
   block. Reject overflow before adding the prefix and rounding up. */
static inline uint32_t fc_game_buffer_size(uint32_t bytes) {
    return bytes && bytes<=FC_GAME_MAX_BYTES-4?bytes+4:0;
}

uint32_t fc_game_allocate(uint32_t bytes);
void fc_game_release(uint32_t address);
uint32_t fc_game_allocate_buffer(uint32_t bytes);
void fc_game_release_buffer(uint32_t address);

/* A record key is a byte offset, never a native pointer. Only live
   regions have backing storage. The upper half indexes the region and
   the lower half selects a byte in it. The game loop owns mutations. */
enum {
    /* The first record page contains menu data and controls. There is
       no allocation below it for code, loaded modules or call stacks. */
    FC_WORLD_START=0x480000,
    FC_WORLD_BYTES=0x522000-FC_WORLD_START,
    FC_DRAW_SCRATCH=0x70000000,
    FC_RECORD_PAGES=32768
};

typedef struct {
    uint8_t *base;
    uint32_t available;
} FcRecordPage;
extern FcRecordPage fc_record_pages[FC_RECORD_PAGES];

/* Use on known live records. Validate untrusted offsets and ranges with
   fc_game_readable before following them, including in the renderer. */
static inline void *fc_game_pointer(uint32_t key) {
    if (key>=0x80000000u) return NULL;
    uint8_t *base=fc_record_pages[key>>16].base;
    return base?base+(key&65535u):NULL;
}

static inline int fc_game_readable(uint32_t key,size_t count) {
    return key<0x80000000u && count && count<=UINT32_MAX &&
           (key&65535u)+(uint64_t)count<=fc_record_pages[key>>16].available;
}

void *fc_game_storage_begin(void);
void fc_game_storage_end(void);
int fc_game_draw_scratch(uint32_t size);
void fc_game_clear_scratch(void);
#endif
