/* Sequential archive input for the resource parser. The worker reads
   only into private storage. The game thread publishes each completed
   block, handles seeks and changes phase before delivering the FIFO. */
#include "archive_reader.h"
#include "archive_io.h"
#include "native_readersvc.h"
#include "platform/archive_worker.h"
#include <string.h>

#ifdef FC_DESKTOP_PLAYER
extern unsigned fc_load_limit(void);
extern void fc_load_taken(unsigned delivered);
#endif

_Static_assert((int)RDR_CAPACITY==(int)FC_MUSIC_SLOTS,"one queue slot per read buffer");

FcReadStream fc_read_stream;
static FcReadBlock *pool;
static uint32_t pool_address;
static FcReadQueue pending,ready;
static uint32_t available;
/* One task covers the current consecutive run of pending nodes. Never
   publish bytes past an EOF, range boundary or repeated loop marker. */
static struct {
    uint32_t blocks;
    uint8_t data[RDR_CAPACITY*FC_MUSIC_CHUNK_BYTES];
} batch;

void fc_reader_start(void) {
    fc_archive_worker_start();
}

static void drain_file(void) {
    fc_archive_begin_close();
    if (batch.blocks) {
        uint32_t ignored;
        fc_archive_worker_finish(-1,&ignored);
        batch.blocks=0;
    }
    fc_archive_close();
}

void fc_reader_close(void) {
    drain_file();
    available=0;
    pool=NULL;
    pool_address=0;
    fc_read_stream=(FcReadStream){0};
    pending=(FcReadQueue){0};
    ready=(FcReadQueue){0};
}

void fc_reader_stop(void) {
    fc_reader_close();
    fc_archive_worker_stop();
}

void fc_reader_reset(uint32_t address,FcReadBlock *blocks) {
    fc_reader_close();
    pool=blocks;
    pool_address=address;
    fc_read_stream=(FcReadStream){.resource=UINT32_MAX-1,.seen=1,.range=1};
    for (unsigned i=0;i<RDR_CAPACITY;i++) {
        pool[i].next=available;
        pool[i].consumed=pool[i].references=0;
        available=address+i*sizeof *pool;
    }
}

static FcReadBlock *block(uint32_t node) {
    uint32_t offset=node-pool_address;
    assert(offset%sizeof *pool==0 && offset/sizeof *pool<RDR_CAPACITY);
    return &pool[offset/sizeof *pool];
}

uint32_t fc_reader_open(const char *path) {
    if (batch.blocks) drain_file();
    fc_read_stream.length=fc_archive_open(path);
    return fc_read_stream.length;
}

static void append(uint32_t *head,uint32_t node) {
    while (*head) head=&block(*head)->next;
    *head=node;
}

void fc_reader_recycle(uint32_t node) {
    /* A final device acknowledgement may follow mission close. */
    if (!pool) return;
    block(node)->references=0;
    append(&available,node);
}

static void submit(void) {
    if (batch.blocks || fc_read_stream.stopped || !fc_archive_ready()) return;
    unsigned count=rdr_count(&pending);
    if (!count) return;
    uint32_t offset=fc_read_stream.position;
    block(pending.nodes[pending.head])->position=offset;
    batch.blocks=count;
    fc_archive_worker_submit(offset,batch.data,count*FC_MUSIC_CHUNK_BYTES);
}

static uint32_t file_size(uint32_t next) { (void)next; return fc_read_stream.length; }
static uint32_t phase(void) { return fc_read_stream.phase; }
static uint32_t resource(void) { return fc_read_stream.resource; }
static uint8_t seen(void) { return fc_read_stream.seen; }
static const FcReaderSession session={file_size,phase,resource,seen};

static int complete_block(uint32_t node,uint32_t actual) {
    uint32_t position=fc_read_stream.position;
    uint32_t saved=block(node)->position;
    uint32_t status=rdr_status(FC_MUSIC_CHUNK_BYTES,actual,0);
    FcReadResult result=rdr_completion(&session,position,saved,actual,status);
    if (result.action==FC_READ_RECYCLE) {
        fc_reader_recycle(node);
        return 0;
    }
    if (result.action==FC_READ_PROMOTE) {
        fc_read_stream.phase=1;
        fc_read_stream.stopped=1;
    } else if (result.action==FC_READ_FINISH) {
        fc_read_stream.stopped=1;
        fc_read_stream.range=0;
    }
    position+=actual;
    fc_read_stream.position=position;
    if (fc_read_stream.range && position==fc_read_stream.data_base) {
        fc_read_stream.range=0;
        fc_read_stream.stopped=1;
    }
    uint32_t tag;
    memcpy(&tag,block(node)->payload,sizeof tag);
    FcReadMarker marker=rdr_marker(&session,tag==RDR_RVWS);
    if (marker==FC_READ_REPEAT_MARKER) {
        fc_read_stream.stopped=1;
        fc_reader_recycle(node);
        return 0;
    }
    if (marker==FC_READ_FIRST_MARKER) fc_read_stream.seen=1;
    rdr_push(&ready,node);
    return !fc_read_stream.stopped;
}

int fc_reader_busy(void) { return batch.blocks!=0; }
unsigned fc_reader_ready_count(void) { return rdr_count(&ready); }

int fc_reader_wait(unsigned timeout_ms) {
    uint32_t actual;
    if (!batch.blocks) return 1;
    if (!fc_archive_worker_finish((int)timeout_ms,&actual)) return 0;
    for (unsigned i=0;i<batch.blocks;i++) {
        uint32_t node=rdr_pop(&pending);
        if (i) block(node)->position=fc_read_stream.position;
        uint32_t count=actual<FC_MUSIC_CHUNK_BYTES?actual:FC_MUSIC_CHUNK_BYTES;
        memcpy(block(node)->payload,batch.data+i*FC_MUSIC_CHUNK_BYTES,count);
        actual-=count;
        if (!complete_block(node,count)) break;
    }
    batch.blocks=0;
    submit();
    return 1;
}

static void deliver_ready(void) {
    unsigned delivered=0;
#ifdef FC_DESKTOP_PLAYER
    unsigned limit=fc_load_limit();
    if (!limit) return;
#else
    unsigned limit=RDR_CAPACITY;
#endif
    for (;;) {
        uint32_t node=rdr_pop(&ready);
        if (!node) break;
        block(node)->next=0;
        append(&fc_read_stream.output,node);
        if (rdr_delivery_limit(++delivered,limit)) break;
    }
#ifdef FC_DESKTOP_PLAYER
    if (delivered) fc_load_taken(delivered);
#endif
}

uint32_t fc_reader_pump(int deliver) {
    /* Submit-only visits run inside the parser. Keep its file and phase
       stable until the next consuming visit, including at shared EOF. */
    if (deliver) fc_reader_wait(0);
    if (!fc_read_stream.stopped) {
        while (available) {
            uint32_t node=available;
            available=block(node)->next;
            block(node)->next=0;
            rdr_push(&pending,node);
        }
        submit();
    }
    if (deliver) deliver_ready();
    return fc_read_stream.output;
}
