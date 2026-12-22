/* Observer only. The reader signals RDR_EXIT before the CRT releases its
   thread state. ExitProcess can otherwise close a partly written trace.
   Let the worker complete while its handle is still valid, after the
   guest wait returned but before another service has been resolved.
   hle_wait releases the machine while blocked. Never wait on an event
   or consume a signal, and never turn a failed guest wait into success. */
#ifndef FC_REWRITE_READER_SHUTDOWN_H
#define FC_REWRITE_READER_SHUTDOWN_H
#include "rewrite_reader_layout.h"

enum FcReaderExit {
    FC_READER_NO_WAIT,
    FC_READER_COMPLETE,
    FC_READER_DRAINED,
    FC_READER_INCOMPLETE
};

static inline enum FcReaderExit fc_reader_trace_exit(uint32_t site,unsigned after,uint32_t status) {
    if (site!=0x415fd5 || !after || status!=0) return FC_READER_NO_WAIT;
    uint32_t worker=MEM32(RDR_THREAD);
    if (!hle_handle_obj(worker,HLE_H_THREAD)) return FC_READER_INCOMPLETE;
    if (hle_thread_done(worker)) return FC_READER_COMPLETE;
    if (hle_wait(1,&worker,0,5000)!=0 || !hle_thread_done(worker)) return FC_READER_INCOMPLETE;
    return FC_READER_DRAINED;
}
#endif
