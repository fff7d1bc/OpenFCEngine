#ifndef FC_REWRITE_READER_LAYOUT_H
#define FC_REWRITE_READER_LAYOUT_H

/* Stream ownership is shared with the resource parser. Each pool node
   has 32-bit links, file byte position and reference count. Its data
   starts 16 bytes in. The allocation stride is larger than this prefix
   plus the requested payload. The separate allocation wrapper's 4-byte
   length prefix is unrelated to these fields. */
enum {
    PC_READ_NEXT=0, PC_READ_POSITION=4, PC_READ_REFERENCES=12, PC_READ_PAYLOAD=16
};

/* Process event handles and the one worker request are independent of
   stream ownership. In particular RDR_ACTIVE_STREAM is used only by the
   length query, RDR_REQUEST by the worker and RDR_OWNER by the rings. */
enum {
    RDR_REQUEST=0x4a0078, RDR_DEST=0x4a007c, RDR_AMOUNT=0x4a0080,
    RDR_OFFSET=0x4a0084, RDR_CALLBACK=0x4a0088, RDR_ACTIVE_STREAM=0x4a008c,
    RDR_DIRECTORY=0x4a0090, RDR_THREAD=0x4a0194, RDR_RUN=0x4a0198,
    RDR_WAKE=0x4a019c, RDR_EXIT=0x4a01a0,
    RDR_PENDING_HEAD=0x4a0318, RDR_PENDING=0x4a0320,
    RDR_READY_HEAD=0x4a0334, RDR_READY_TAIL=0x4a0338, RDR_PHASE=0x4a0348,
    RDR_INFLIGHT=0x4a0364, RDR_OWNER=0x4a0370, RDR_FILE_SIZE=0x4a0374,
    RDR_POSITION=0x4a0378, RDR_LOOP=0x4a037c, RDR_FREE=0x4a0380,
    RDR_OUTPUT=0x4a0384, RDR_SIZE=0x4a038c, RDR_STOP=0x4a0390,
    RDR_SEEN=0x4a03ac, RDR_END=0x4a03bc, RDR_PENDING_TAIL=0x4a03c4,
    RDR_RANGE=0x4a03d4, RDR_BUSY=0x4a03d8, RDR_READY=0x4a03f0,
    RDR_CREATE_EVENT=0x514588, RDR_CLOSE=0x51459c,
    RDR_SET_EVENT=0x5145a0, RDR_WAIT=0x5145b0,
    RDR_WORKER_PC=0x415f30, RDR_COMPLETE_PC=0x416bf0
};

/* STOP, SEEN and BUSY are single bytes. Other ring cursors, slots,
   owner and file positions are 32-bit words. LOOP is the parser's
   current resource ID. END is the parser's data base. */
#endif
