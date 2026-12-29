/* Exercise the parser-facing reader with a controlled file and clock.
   A completion can be held until a seek, close or shutdown. */
#include "reader_check.h"
#include "resources/archive_reader.h"
#include "platform/game_memory.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void fc_reader_stop(void);

enum { BASE=0x200000, CHUNK=FC_MUSIC_CHUNK_BYTES };
static FcReadBlock blocks[4];
static uint8_t bytes[6*CHUNK];
static unsigned running,opened,closing,done,drains,read_count,length;
static unsigned limit,taken;
FcRecordPage fc_record_pages[FC_RECORD_PAGES];

unsigned fc_load_limit(unsigned ready) {
    assert(ready==fc_test_read_state().ready);
    return limit;
}
void fc_load_taken(unsigned count) {
    assert(count && count<=limit);
    taken+=count;
}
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
    read_count=done=taken=0;
    limit=4;
    length=size;
    for (unsigned i=0;i<6;i++) memset(bytes+i*CHUNK,'a'+i,CHUNK);
    memset(blocks,0xa5,sizeof blocks);
    assert(fc_test_read_open(BASE,"data")==size);
    assert(!fc_test_read_pump(0) && fc_test_read_state().busy);
    assert(!fc_test_read_wait(5) && !fc_test_read_state().ready);
    assert(offset==0 && wanted==4*CHUNK);
}

static void boundaries(void) {
    prepare(2*CHUNK);
    done=1;
    assert(!fc_test_read_pump(0) && !fc_test_read_state().phase && fc_test_read_state().busy);
    assert(fc_test_read_wait(1) && !fc_test_read_state().busy);
    assert(fc_test_read_state().stopped && fc_test_read_state().phase==1 && fc_test_read_state().range);
    assert(fc_test_read_state().ready==2 && !fc_test_read_pump(0));
    assert(fc_test_read_pump(1)==node(3) && blocks[3].next==node(2) && !blocks[2].next);
    assert(blocks[3].position==0 && blocks[2].position==CHUNK);
    assert(blocks[3].payload[0]=='a' && blocks[2].payload[CHUNK-1]=='b');
    assert(blocks[1].payload[0]==0xa5);
    length=CHUNK+7;
    /* The device retains both delivered shared blocks across the switch. */
    blocks[3].references=blocks[2].references=1;
    fc_test_read_return(node(3));
    fc_test_read_return(node(2));
    assert(fc_test_read_open(0,"mission")==length);
    assert(!fc_test_read_pump(0) && wanted==2*CHUNK);
    assert(fc_test_read_pump(1)==node(1));
    assert(blocks[1].next==node(0) && !blocks[0].next);
    assert(blocks[0].payload[6]=='b' && blocks[0].payload[7]==0xa5);
    assert(fc_test_read_state().stopped && !fc_test_read_state().range && fc_test_read_state().position==length);
    assert(!fc_test_read_state().busy);
}

static void markers_and_seeks(void) {
    prepare(sizeof bytes);
    fc_test_read_seek(0,UINT32_MAX-1,0);
    memcpy(bytes,"RVWS",4);
    memcpy(bytes+2*CHUNK,"RVWS",4);
    done=1;
    assert(fc_test_read_wait(1) && fc_test_read_state().ready==2);
    assert(fc_test_read_state().seen && fc_test_read_state().stopped && fc_test_read_state().position==3*CHUNK);
    assert(blocks[0].payload[0]==0xa5 && !blocks[1].references);
    fc_test_read_seek(0,UINT32_MAX,0);
    assert(!fc_test_read_pump(0) && wanted==2*CHUNK);
    fc_test_read_seek(4*CHUNK,UINT32_MAX,0);
    assert(fc_test_read_wait(1) && fc_test_read_state().busy && read_count==3);
    assert(offset==4*CHUNK && wanted==CHUNK);
    assert(!blocks[0].references);
    assert(fc_test_read_wait(1) && !fc_test_read_state().busy && fc_test_read_state().ready==3);
    assert(fc_test_read_state().position==5*CHUNK);
    fc_test_read_seek(5*CHUNK,UINT32_MAX,6*CHUNK);
    assert(!fc_test_read_pump(0) && wanted==CHUNK);
    assert(fc_test_read_wait(1) && !fc_test_read_state().busy && fc_test_read_state().ready==4);
    assert(fc_test_read_state().stopped && !fc_test_read_state().range);
    limit=0;
    assert(!fc_test_read_pump(1) && fc_test_read_state().ready==4 && !taken);
    limit=2;
    assert(fc_test_read_pump(1)==node(3) && fc_test_read_state().ready==2 && taken==2);
    assert(blocks[3].next==node(2) && !blocks[2].next);
    assert(fc_test_read_pump(1)==node(3) && !fc_test_read_state().ready && taken==4);
    assert(blocks[3].next==node(2) && blocks[2].next==node(1) && blocks[1].next==node(0));
}

static void shutdown(void) {
    for (unsigned i=0;i<128;i++) {
        prepare(sizeof bytes);
        if (i%2) fc_test_read_close();
        fc_reader_stop();
        fc_test_read_acknowledge(node(1));
        assert(!opened && !running && !fc_test_read_state().busy && !fc_test_read_state().ready);
        assert(drains==i+1 && blocks[3].payload[0]==0xa5);
        fc_reader_stop();
        fc_archive_worker_start();
    }
    assert(!fc_test_read_open(BASE,"missing") && !fc_test_read_pump(1) && !fc_test_read_state().busy);
    fc_reader_stop();
}

int main(void) {
    for (unsigned i=0;i<sizeof blocks;i+=65536)
        fc_record_pages[(BASE+i)>>16]=(FcRecordPage){(uint8_t *)blocks+i,sizeof blocks-i};
    fc_archive_worker_start();
    boundaries();
    markers_and_seeks();
    shutdown();
    puts("PASS archive boundaries, stale seek, loop markers and 128 drained restarts");
    return 0;
}
