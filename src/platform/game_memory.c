/* Engine-owned world, mission buffers and drawing scratch.
   Record links and some replay-era data depend on allocation order.
   Keep the first-fit region order and deterministic small-block reuse
   while each region lives in ordinary, independently allocated storage. */
#include "game_memory.h"
#include <stdlib.h>
#include <string.h>

enum {
    PAGE_SIZE_BYTES=65536,
    /* A reused record can retain part of a link in its spare fields.
       Early replay checksums include those bytes. Give the first slab
       and the mission buffers their original keys, leaving the gap
       between them unmapped. */
    FIRST_PAGE=0x1040, BUFFER_PAGE=0x1090, LAST_PAGE=FC_DRAW_SCRATCH/65536,
    SLAB_BYTES=1024*1024,
    /* Retain the first resource key used in recordings. */
    FIRST_RECORD=0x1400,
    MAX_SMALL=32768,
    BIN_COUNT=39
};

FcRecordPage fc_record_pages[FC_RECORD_PAGES];

typedef struct {
    uint32_t bytes;
    uint32_t in_use;
    uint32_t bin;
    uint32_t key;
} Block;
_Static_assert(sizeof(Block)==16,"resource alignment");

static struct {
    uint32_t free_head[BIN_COUNT];
    uint32_t cursor,limit;
} blocks;

static unsigned pages_for(uint32_t bytes) {
    return 1+(bytes-1)/PAGE_SIZE_BYTES;
}

static void *add_region(unsigned page,uint32_t bytes) {
    if (!bytes || pages_for(bytes)>FC_RECORD_PAGES-page) return NULL;
    unsigned count=pages_for(bytes);
    for (unsigned i=0;i<count;++i)
        if (fc_record_pages[page+i].base) return NULL;
    uint8_t *storage=calloc(1,bytes);
    if (!storage) return NULL;
    for (unsigned i=0;i<count;++i) {
        uint32_t skip=i*PAGE_SIZE_BYTES;
        fc_record_pages[page+i]=(FcRecordPage){storage+skip,bytes-skip};
    }
    return storage;
}

/* Return the number of pages reclaimed. Caller supplies a region start. */
static unsigned remove_region(unsigned page) {
    FcRecordPage *first=&fc_record_pages[page];
    if (!first->base) return 0;
    unsigned count=pages_for(first->available);
    free(first->base);
    memset(first,0,count*sizeof *first);
    return count;
}

void *fc_game_storage_begin(void) {
    return add_region(FC_WORLD_START/PAGE_SIZE_BYTES,FC_WORLD_BYTES);
}

int fc_game_draw_scratch(uint32_t size) {
    return add_region(FC_DRAW_SCRATCH/PAGE_SIZE_BYTES,size)!=NULL;
}

void fc_game_clear_scratch(void) {
    remove_region(FC_DRAW_SCRATCH/PAGE_SIZE_BYTES);
}

void fc_game_storage_end(void) {
    fc_game_clear_scratch();
    remove_region(FC_WORLD_START/PAGE_SIZE_BYTES);
    for (unsigned page=FIRST_PAGE;page<LAST_PAGE;) {
        unsigned count=remove_region(page);
        page+=count?count:1;
    }
    memset(&blocks,0,sizeof blocks);
}

static uint32_t reserve_records(uint32_t bytes) {
    unsigned need=pages_for(bytes),page=BUFFER_PAGE;
    while (page+need<=LAST_PAGE) {
        unsigned end=page+need,scan=page;
        while (scan<end && !fc_record_pages[scan].base) ++scan;
        if (scan==end)
            return add_region(page,need*PAGE_SIZE_BYTES)?page*PAGE_SIZE_BYTES:0;
        page=scan+pages_for(fc_record_pages[scan].available);
    }
    return 0;
}

/* The first sizes are multiples of 16. Above 128, split each doubling
   of capacity into quarters so internal padding stays bounded. */
static unsigned size_bin(uint32_t bytes,uint32_t *stride) {
    unsigned bin=0;
    uint32_t step=16;
    *stride=32;
    while (*stride<bytes) {
        if (*stride==step*8) step*=2;
        *stride+=step;
        ++bin;
    }
    return bin;
}

static uint32_t small_record(unsigned bin,uint32_t stride) {
    uint32_t next=blocks.free_head[bin];
    if (next) {
        memcpy(&blocks.free_head[bin],fc_game_pointer(next+sizeof(Block)),sizeof next);
        return next;
    }
    if (stride>blocks.limit-blocks.cursor) {
        if (!blocks.limit) {
            if (!add_region(FIRST_PAGE,SLAB_BYTES)) return 0;
            blocks.cursor=FIRST_PAGE*PAGE_SIZE_BYTES+FIRST_RECORD;
            blocks.limit=FIRST_PAGE*PAGE_SIZE_BYTES+SLAB_BYTES;
        } else {
            uint32_t slab=reserve_records(SLAB_BYTES);
            if (!slab) return 0;
            blocks.cursor=slab;
            blocks.limit=slab+SLAB_BYTES;
        }
    }
    uint32_t key=blocks.cursor;
    blocks.cursor+=stride;
    return key;
}

uint32_t fc_game_allocate(uint32_t bytes) {
    uint32_t size=fc_game_block_size(bytes);
    if (!size || size>FC_DRAW_SCRATCH-sizeof(Block)) return 0;
    uint32_t total=size+sizeof(Block),offset;
    unsigned bin=BIN_COUNT;
    if (total<=MAX_SMALL) {
        uint32_t stride;
        bin=size_bin(total,&stride);
        offset=small_record(bin,stride);
    } else offset=reserve_records(total);
    if (!offset) return 0;
    Block *block=fc_game_pointer(offset);
    *block=(Block){size,1,bin,offset};
    return offset+sizeof *block;
}

void fc_game_release(uint32_t address) {
    if (address<FIRST_PAGE*PAGE_SIZE_BYTES+sizeof(Block) ||
        address>=FC_DRAW_SCRATCH || address%16) return;
    uint32_t start=address-sizeof(Block);
    Block *block=fc_game_pointer(start);
    if (!block || block->key!=start || block->in_use!=1 || block->bin>BIN_COUNT) return;
    block->in_use=0;
    if (block->bin==BIN_COUNT) {
        remove_region(start/PAGE_SIZE_BYTES);
        return;
    }
    uint32_t *head=&blocks.free_head[block->bin];
    memcpy(fc_game_pointer(address),head,sizeof *head);
    *head=start;
}

uint32_t fc_game_allocate_buffer(uint32_t bytes) {
    uint32_t size=fc_game_buffer_size(bytes);
    if (!size) return 0;
    uint32_t block=fc_game_allocate(size);
    if (!block) return 0;
    memcpy(fc_game_pointer(block),&bytes,sizeof bytes);
    return block+4;
}

void fc_game_release_buffer(uint32_t address) {
    if (address>=4) fc_game_release(address-4);
}
