/* Scalar policy checks independent of CPU fixture transport. */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include "resources/native_readersvc.h"
#include "resources/archive_reader.h"

_Static_assert(PC_READ_NEXT==0,"next");
_Static_assert(PC_READ_POSITION==4,"position");
_Static_assert(PC_READ_REFERENCES==12,"references");
_Static_assert(PC_READ_PAYLOAD==16,"payload");
_Static_assert(sizeof(FcReadBlock)==0x6014,"block stride");

/* Track skipped reads and their order. A guard may be the last thing
   keeping a stale owner from being observed after shutdown. */
static uint32_t size,phase,resource,seen,expected_next;
static unsigned observed;
static uint32_t file_size(uint32_t next) {
    assert(next==expected_next);
    observed=observed*10+1;
    return size;
}
static uint32_t file_phase(void) { observed=observed*10+2; return phase; }
static uint32_t file_resource(void) { observed=observed*10+3; return resource; }
static uint8_t file_seen(void) { observed=observed*10+4; return (uint8_t)seen; }
static const FcReaderSession live={file_size,file_phase,file_resource,file_seen};

static void check_completion(void) {
    const uint32_t offsets[]={0,1,0x10000,0x7fffffff,0xffffa000,UINT32_MAX};
    const uint32_t counts[]={0,1,0x5fff,0x6000,0x6001,UINT32_MAX};
    const uint32_t statuses[]={0,5,0xdead,0x80000000,UINT32_MAX};
    for (unsigned i=0;i<6;i++) for (unsigned j=0;j<6;j++)
    for (unsigned k=0;k<5;k++) for (unsigned branch=0;branch<12;branch++) {
        uint32_t at=offsets[i],actual=counts[j],callback=statuses[k];
        uint32_t saved=at+(branch&1);
        expected_next=at+actual;
        size=expected_next+(branch/4)-1;
        phase=branch&2 ? UINT32_MAX : 0;
        observed=0;
        uint32_t status=rdr_status(0x6000,actual,callback);
        FcReadResult reply=rdr_completion(&live,at,saved,actual,status);

        uint32_t error=actual==0x6000?callback:5;
        if (saved!=at) {
            assert(!observed && reply.action==FC_READ_RECYCLE && reply.status==0xdead);
        } else if (size==expected_next) {
            assert(observed==12 && reply.status==0);
            assert(reply.action==(!phase && !error ? FC_READ_PROMOTE : FC_READ_FINISH));
        } else {
            assert(observed==1 && reply.status==error);
            assert(reply.action==(error?FC_READ_RECYCLE:FC_READ_ADVANCE));
        }
    }
}

static void check_markers(void) {
    for (unsigned m=0;m<2;m++) for (unsigned active=0;active<3;active++)
    for (seen=0;seen<512;seen++) {
        resource=active-1;
        observed=0;
        FcReadMarker result=rdr_marker(&live,m);
        if (!m || !active) {
            assert(result==FC_READ_DATA && observed==(m?3u:0u));
        } else {
            assert(observed==34);
            assert(result==(seen%256 ? FC_READ_REPEAT_MARKER : FC_READ_FIRST_MARKER));
        }
    }
}

int main(void) {
    check_completion();
    check_markers();
    for (unsigned i=0;i<65536;i++) {
        uint32_t index=i&3;
        FcReadQueue queue={.head=index,.tail=index};
        for (unsigned j=1;j<=RDR_CAPACITY;j++) {
            rdr_push(&queue,i+j);
            assert(rdr_count(&queue)==j);
        }
        for (unsigned j=1;j<=RDR_CAPACITY;j++) {
            assert(rdr_pop(&queue)==i+j);
            assert(rdr_count(&queue)==RDR_CAPACITY-j);
        }
        assert(!rdr_pop(&queue) && queue.head==index && queue.tail==index);
        unsigned status=i&255,phase=i>>8;
        assert(rdr_shared_end(phase,status)==(i==0));
        for (unsigned n=0;n<8;n++) {
            uint32_t requested=0x5ff9+n;
            assert(rdr_status(requested,0x6000,status)==(n==7?status:5));
        }
    }
    for (unsigned count=1;count<=8;count++) {
        for (unsigned limit=0;limit<8;limit++) {
            int stop=count==limit && count<=3;
            assert(rdr_delivery_limit(count,limit)==stop);
        }
    }
    puts("65536 ring and EOF probes, 524288 reads, 64 delivery probes");
    return 0;
}
