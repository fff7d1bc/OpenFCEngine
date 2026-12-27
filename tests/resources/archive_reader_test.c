/* Exercise the parser-facing reader with a controlled file and clock.
   A completion can be held until a seek, close or shutdown. */
#include "resources/archive_reader.h"
#include "resources/archive_io.h"
#include "platform/archive_worker.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { BASE=0x200000, CHUNK=FC_MUSIC_CHUNK_BYTES };
static FcReadBlock blocks[4];
static uint8_t bytes[6*CHUNK];
static unsigned running,opened,closing,done,drains,read_count,length;
static void *destination;
static uint32_t offset,wanted;

void fc_archive_worker_start(void) { assert(!running); running=1; }
void fc_archive_worker_stop(void) {
    assert(!opened && !destination);
    running=0;
}
void fc_archive_worker_submit(uint32_t at,void *buffer,uint32_t amount) {
    assert(running && opened && !closing && !destination);
    assert(amount && amount<=4*CHUNK && amount%CHUNK==0);
    offset=at;
    wanted=amount;
    destination=buffer;
    ++read_count;
}
int fc_archive_worker_finish(int timeout,uint32_t *actual) {
    assert(running && opened && destination);
    if (timeout<0) {
        assert(closing);
        ++drains;
    } else if (!done) return 0;
    uint32_t n=offset<length?length-offset:0;
    *actual=n<wanted?n:wanted;
    if (*actual) memcpy(destination,bytes+offset,*actual);
    destination=NULL;
    return 1;
}
uint32_t fc_archive_open(const char *path) {
    assert(!destination && !closing);
    opened=strcmp(path,"missing")!=0;
    return opened?length:0;
}
int fc_archive_ready(void) { return opened && !closing; }
int fc_archive_begin_close(void) { closing=1; return opened; }
void fc_archive_close(void) {
    assert(!destination);
    opened=closing=0;
}

static uint32_t node(unsigned i) { return BASE+i*sizeof *blocks; }
static void prepare(unsigned size) {
    read_count=done=0;
    length=size;
    for (unsigned i=0;i<6;i++) memset(bytes+i*CHUNK,'a'+i,CHUNK);
    memset(blocks,0xa5,sizeof blocks);
    fc_reader_reset(BASE,blocks);
    assert(fc_reader_open("data")==size);
    assert(!fc_reader_pump(0) && fc_reader_busy());
    assert(!fc_reader_wait(5) && !fc_reader_ready_count());
    assert(offset==0 && wanted==4*CHUNK);
}

static void boundaries(void) {
    prepare(2*CHUNK);
    done=1;
    assert(!fc_reader_pump(0) && !fc_read_stream.phase && fc_reader_busy());
    assert(fc_reader_wait(1) && !fc_reader_busy());
    assert(fc_read_stream.stopped && fc_read_stream.phase==1 && fc_read_stream.range);
    assert(fc_reader_ready_count()==2 && !fc_reader_pump(0));
    assert(fc_reader_pump(1)==node(3) && blocks[3].next==node(2) && !blocks[2].next);
    assert(blocks[3].position==0 && blocks[2].position==CHUNK);
    assert(blocks[3].payload[0]=='a' && blocks[2].payload[CHUNK-1]=='b');
    assert(blocks[1].payload[0]==0xa5);
    length=CHUNK+7;
    assert(fc_reader_open("mission")==length);
    fc_read_stream.phase=2;
    fc_read_stream.stopped=0;
    fc_read_stream.position=fc_read_stream.output=0;
    assert(!fc_reader_pump(0) && wanted==2*CHUNK);
    assert(fc_reader_pump(1)==node(1));
    assert(blocks[1].next==node(0) && !blocks[0].next);
    assert(blocks[0].payload[6]=='b' && blocks[0].payload[7]==0xa5);
    assert(fc_read_stream.stopped && !fc_read_stream.range && fc_read_stream.position==length);
    assert(!fc_reader_busy());
}

static void markers_and_seeks(void) {
    prepare(sizeof bytes);
    fc_read_stream.seen=0;
    memcpy(bytes,"RVWS",4);
    memcpy(bytes+2*CHUNK,"RVWS",4);
    done=1;
    assert(fc_reader_wait(1) && fc_reader_ready_count()==2);
    assert(fc_read_stream.seen && fc_read_stream.stopped && fc_read_stream.position==3*CHUNK);
    assert(blocks[0].payload[0]==0xa5 && !blocks[1].references);
    fc_read_stream.stopped=0;
    fc_read_stream.resource=UINT32_MAX;
    fc_read_stream.position=0;
    assert(!fc_reader_pump(0) && wanted==2*CHUNK);
    fc_read_stream.position=4*CHUNK;
    assert(fc_reader_wait(1) && fc_reader_busy() && read_count==3);
    assert(offset==4*CHUNK && wanted==CHUNK);
    assert(!blocks[0].references);
    assert(fc_reader_wait(1) && !fc_reader_busy() && fc_reader_ready_count()==3);
    assert(fc_read_stream.position==5*CHUNK);
    fc_read_stream.data_base=6*CHUNK;
    assert(!fc_reader_pump(0) && wanted==CHUNK);
    assert(fc_reader_wait(1) && !fc_reader_busy() && fc_reader_ready_count()==4);
    assert(fc_read_stream.stopped && !fc_read_stream.range);
    assert(fc_reader_pump(1)==node(3) && !fc_reader_ready_count());
    assert(blocks[3].next==node(2) && blocks[2].next==node(1) && blocks[1].next==node(0));
}

static void shutdown(void) {
    for (unsigned i=0;i<128;i++) {
        prepare(sizeof bytes);
        if (i%2) fc_reader_close();
        fc_reader_stop();
        fc_reader_recycle(node(1));
        assert(!opened && !running && !fc_reader_busy() && !fc_reader_ready_count());
        assert(drains==i+1 && blocks[3].payload[0]==0xa5);
        fc_reader_stop();
        fc_reader_start();
    }
    fc_reader_reset(BASE,blocks);
    assert(!fc_reader_open("missing") && !fc_reader_pump(1) && !fc_reader_busy());
    fc_reader_stop();
}

int main(void) {
    fc_reader_start();
    boundaries();
    markers_and_seeks();
    shutdown();
    puts("PASS archive boundaries, stale seek, loop markers and 128 drained restarts");
    return 0;
}
