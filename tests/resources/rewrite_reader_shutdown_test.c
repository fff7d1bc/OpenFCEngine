/* Host stand-ins for the one worker and the machine-yielding wait. */
#include <assert.h>
#include <stdint.h>
enum { HLE_H_THREAD=5 };
static unsigned reads,lookups,done_checks,waits;
static int handle_ok,done,finish;
static uint32_t result;
static uint32_t handle(uint32_t addr) {
    assert(addr==0x4a0194);
    ++reads;
    return 0x118;
}
#define MEM32(p) handle(p)
static void *hle_handle_obj(uint32_t h,int type) {
    assert(h==0x118 && type==HLE_H_THREAD);
    ++lookups;
    return handle_ok?&done:0;
}
static int hle_thread_done(uint32_t h) {
    assert(h==0x118 && handle_ok);
    ++done_checks;
    return done;
}
static uint32_t hle_wait(int count,const uint32_t *h,int all,uint32_t timeout) {
    assert(count==1 && *h==0x118 && !all && timeout==5000);
    assert(!done && handle_ok);
    ++waits;
    done=finish;
    return result;
}
#include "resources/rewrite_reader_shutdown.h"

int main(void) {
    /* Entry, worker wake, nonzero guest status and all three closes
       must not even consult the handle table. */
    assert(fc_reader_trace_exit(0x415fd5,0,0)==FC_READER_NO_WAIT);
    assert(fc_reader_trace_exit(0x415f48,1,0)==FC_READER_NO_WAIT);
    assert(fc_reader_trace_exit(0x415fd5,1,258)==FC_READER_NO_WAIT);
    assert(fc_reader_trace_exit(0x415fd5,1,UINT32_MAX)==FC_READER_NO_WAIT);
    assert(fc_reader_trace_exit(0x415fe8,1,0)==FC_READER_NO_WAIT);
    assert(fc_reader_trace_exit(0x415ff0,1,0)==FC_READER_NO_WAIT);
    assert(fc_reader_trace_exit(0x415ff9,1,0)==FC_READER_NO_WAIT);
    assert(!(reads|lookups|done_checks|waits));

    assert(fc_reader_trace_exit(0x415fd5,1,0)==FC_READER_INCOMPLETE);
    assert(reads==1 && lookups==1 && !done_checks && !waits);
    handle_ok=done=1;
    assert(fc_reader_trace_exit(0x415fd5,1,0)==FC_READER_COMPLETE);
    assert(done_checks==1 && !waits);
    done=0;
    finish=1;
    assert(fc_reader_trace_exit(0x415fd5,1,0)==FC_READER_DRAINED);
    assert(waits==1 && done_checks==3);

    /* A spurious success, a timeout and a wait error remain failures.
       A worker finishing after the deadline cannot rescue the trace. */
    done=finish=0;
    assert(fc_reader_trace_exit(0x415fd5,1,0)==FC_READER_INCOMPLETE);
    result=258;
    finish=1;
    assert(fc_reader_trace_exit(0x415fd5,1,0)==FC_READER_INCOMPLETE);
    done=0;
    result=UINT32_MAX;
    assert(fc_reader_trace_exit(0x415fd5,1,0)==FC_READER_INCOMPLETE);
    assert(reads==6 && lookups==6 && waits==4);
    return 0;
}
