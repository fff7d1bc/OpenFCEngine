/* Asynchronous reader. There is one application worker. A mission
   can retire its owner without terminating that worker. Preserve every
   shared read and publication in order, even when two reads normally agree.
   The host's existing event, I/O and worker adapters remain responsible for
   scheduling. These functions add no synchronization or timeout policy. */
#include "rewrite_readersvc_frame.h"

/* Count the NUL too. The separator is appended by scanning the actual
   copied directory again. Both copies use dwords then residual bytes. */
static uint32_t rdr_string_extent(uint32_t source) {
    uint32_t n=0;
    while (n!=UINT32_MAX && rdr_byte(source+n++)) {}
    return n;
}
static void rdr_copy_phase(uint32_t site,uint32_t dest,uint32_t source,
                           uint32_t count,uint32_t width) {
    (void)site;
    for (uint32_t i=0;i<count;i++) {
        if (width==4) rdr_store(dest,rdr_word(source));
        else rdr_store8(dest,rdr_byte(source));
        dest+=width;
        source+=width;
    }
}
static void rdr_copy_name(uint32_t dest,uint32_t source,uint32_t length,
                          uint32_t words_pc,uint32_t bytes_pc) {
    uint32_t whole=length&~3u;
    rdr_copy_phase(words_pc,dest,source,length/4,4);
    rdr_copy_phase(bytes_pc,dest+whole,source+whole,length&3,1);
}

void fc_guest_readerstart(void) {
    uint32_t sp=g_esp,top=sp-12;
    MEM32(sp-4)=g_ecx;  /* reused for the worker id output */
    MEM32(sp-8)=g_esi;
    MEM32(top)=g_edi;
    rdr_call(top,0x415e73,FC_ENTRY(fc_guest_installinit),NULL,0);
    rdr_call(top,0x415e78,FC_ENTRY(fc_guest_installdir),NULL,0);
    uint32_t install=g_eax;
    rdr_copy_name(RDR_DIRECTORY,install,rdr_string_extent(install),0x415e9b,0x415ea5);
    uint32_t separator=0x48af84;
    g_edx=rdr_string_extent(separator);
    uint32_t end=RDR_DIRECTORY+rdr_string_extent(RDR_DIRECTORY)-1;
    rdr_copy_name(end,separator,g_edx,0x415eca,0x415ed2);
    g_edi=end+g_edx;
    g_eax=g_ecx=0;
    player_flags(FK_TEST,g_edx,3,0);
    g_esi=rdr_word(RDR_CREATE_EVENT);
    RDR_INDIRECT(top,0x415eda,0,0,0,0,0x48af88);
    rdr_store(RDR_WAKE,g_eax);
    RDR_INDIRECT(top,0x415eec,0,0,0,0,0x48af78);
    rdr_store(RDR_EXIT,g_eax);
    /* Neither event result gates startup. RUN becomes visible before
       the CRT sees the callback address and its id output pointer. */
    g_eax=sp-4;
    rdr_store(RDR_RUN,1);
    RDR_CALL(top,0x415f12,FC_ENTRY(fc_guest_threadstart),0,0x1000,RDR_WORKER_PC,0,0,g_eax);
    rdr_store(RDR_THREAD,g_eax);
    g_edi=MEM32(top);
    g_esi=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Seek status does not gate fread. Reacquire the stream and both buffer
   fields after seek, then resolve the mutable callback only after fread.
   The completion receives (actual bytes, 0), even for a short read. */
static void rdr_read_request(uint32_t top) {
    g_ecx=rdr_word(RDR_OFFSET);
    RDR_CALL(top,0x415f5d,FC_ENTRY(fc_guest_filemove),g_eax,g_ecx,0);
    g_edx=rdr_word(RDR_REQUEST);
    g_eax=rdr_word(RDR_AMOUNT);
    g_ecx=rdr_word(RDR_DEST);
    RDR_CALL(top,0x415f7b,FC_ENTRY(fc_guest_readitems),g_ecx,1,g_eax,g_edx);
    RDR_INDIRECT(top,0x415f86,RDR_CALLBACK,g_eax,0);
}
void fc_guest_readerworker(void) {
    uint32_t sp=g_esp;
    g_eax=rdr_word(RDR_RUN);
    player_test(g_eax);
    if (g_eax) {
        MEM32(sp-4)=g_esi;
        g_esi=rdr_word(RDR_WAIT);
        do {
            g_eax=rdr_word(RDR_WAKE);
            RDR_INDIRECT(sp-4,0x415f48,0,g_eax,UINT32_MAX);
            /* Shutdown signals this same event. Inspect the request first:
               RUN is only polled again after any callback has returned. */
            g_eax=rdr_word(RDR_REQUEST);
            player_test(g_eax);
            if (g_eax) rdr_read_request(sp-4);
            g_eax=rdr_word(RDR_RUN);
            player_test(g_eax);
        } while (g_eax);
        g_esi=MEM32(sp-4);
    }
    g_edx=rdr_word(RDR_EXIT);
    RDR_INDIRECT(sp,0x415fa0,RDR_SET_EVENT,g_edx);
    g_eax=0;
    player_test(0);
    g_esp=sp+8;  /* stdcall worker, one unused thread parameter */
}

/* Process shutdown, distinct from mission close. The historic timeout
   does not establish a successful join. The handles are closed regardless. */
void fc_guest_readerstop(void) {
    uint32_t sp=g_esp,top=sp-4;
    player_test(0);
    MEM32(top)=g_esi;
    rdr_store(RDR_RUN,0);
    rdr_store(RDR_REQUEST,0);
    g_eax=rdr_word(RDR_WAKE);
    RDR_INDIRECT(top,0x415fc3,RDR_SET_EVENT,g_eax);
    g_ecx=rdr_word(RDR_EXIT);
    RDR_INDIRECT(top,0x415fd5,RDR_WAIT,g_ecx,5000);
    g_edx=rdr_word(RDR_WAKE);
    g_esi=rdr_word(RDR_CLOSE);
    RDR_INDIRECT(top,0x415fe8,0,g_edx);
    g_eax=rdr_word(RDR_EXIT);
    RDR_INDIRECT(top,0x415ff0,0,g_eax);
    g_ecx=rdr_word(RDR_THREAD);
    RDR_INDIRECT(top,0x415ff9,0,g_ecx);
    g_esi=MEM32(top);
    g_esp=sp+4;
}

void fc_guest_readeropen(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    RDR_CALL(sp,0x41600a,FC_ENTRY(fc_guest_streamopen),g_eax,0x4867d4);
    rdr_store(RDR_ACTIVE_STREAM,g_eax);
    if (!g_eax) g_eax=UINT32_MAX;
    player_test(g_eax);
    g_esp=sp+4;
}
void fc_guest_readerclose(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    RDR_CALL(sp,0x416025,FC_ENTRY(fc_guest_streamclose),g_eax);
    g_eax=0;
    player_test(0);
    g_esp=sp+4;
}

void fc_guest_readersignal(void) {
    uint32_t sp=g_esp;
    uint32_t size=MEM32(sp+12);
    g_eax=MEM32(sp+4);
    g_ecx=MEM32(sp+8);
    rdr_store(RDR_AMOUNT,size);
    g_edx=rdr_word(RDR_WAKE);
    rdr_store(RDR_REQUEST,g_eax);
    g_eax=MEM32(sp+16);
    rdr_store(RDR_DEST,g_ecx);
    g_ecx=MEM32(sp+20);
    rdr_store(RDR_OFFSET,g_eax);
    rdr_store(RDR_CALLBACK,g_ecx);
    RDR_INDIRECT(sp,0x416067,RDR_SET_EVENT,g_edx);
    g_eax=0;
    player_test(0);
    g_esp=sp+4;
}

/* This routine ignores its argument and reloads the global after each
   operation. Restore the saved position even when a prior tell failed. */
void fc_guest_readerlength(void) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=rdr_word(RDR_ACTIVE_STREAM);
    player_test(g_eax);
    if (g_eax) {
        MEM32(sp-4)=g_edi;
        MEM32(top)=g_esi;
        RDR_CALL(top,0x41607d,FC_ENTRY(fc_guest_filetell),g_eax);
        g_esi=g_eax;
        g_eax=rdr_word(RDR_ACTIVE_STREAM);
        RDR_CALL(top,0x416091,FC_ENTRY(fc_guest_filemove),g_eax,0,2);
        g_ecx=rdr_word(RDR_ACTIVE_STREAM);
        RDR_CALL(top,0x4160a0,FC_ENTRY(fc_guest_filetell),g_ecx);
        g_edx=rdr_word(RDR_ACTIVE_STREAM);
        g_edi=g_eax;
        RDR_CALL(top,0x4160b4,FC_ENTRY(fc_guest_filemove),g_edx,g_esi,0);
        g_eax=g_edi;
        g_esi=MEM32(top);
        g_edi=MEM32(sp-4);
    }
    g_esp=sp+4;
}

void fc_guest_readeralloc(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    if (g_esi) {
        g_eax=rdr_wrapped_size(g_esi);
        player_test(g_esi);
        RDR_CALL(sp-4,0x4160e1,FC_ENTRY(fc_guest_heaprequest),g_eax);
    } else g_eax=0;
    if (g_eax) {
        rdr_store(g_eax,g_esi);
        player_add(g_eax,4);
        g_eax+=4;
    } else player_test(0);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_readerfree(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    if (g_eax) {
        player_add(g_eax,0xfffffffcu);
        g_eax-=4;
        RDR_CALL(sp,0x41610c,FC_ENTRY(fc_guest_heaprelease),g_eax);
    } else player_test(0);
    g_esp=sp+4;
}

/* OUTPUT and FREE are singly linked lists. Appending to an empty list
   retains EAX. Only delivery owns and clears the incoming next link. */
static void rdr_append(uint32_t list) {
    g_ecx=rdr_word(list);
    if (!g_ecx) rdr_store(list,g_edx);
    else {
        while ((g_eax=rdr_word(g_ecx+PC_READ_NEXT))!=0) g_ecx=g_eax;
        rdr_store(g_ecx+PC_READ_NEXT,g_edx);
    }
}

void fc_guest_readerrecycle(void) {
    g_edx=MEM32(g_esp+4);
    rdr_store(g_edx+PC_READ_REFERENCES,0);
    rdr_append(RDR_FREE);
    player_test(0);
    g_esp+=4;
}

#ifdef FC_DESKTOP_PLAYER
extern unsigned fc_load_limit(void);
extern void fc_load_taken(unsigned delivered);
#endif

/* Increment and publish four before writing zero. The opposite endpoint
   can be running in the worker. Never collapse this into a modulo store. */
static void rdr_advance_local(uint32_t address) {
    ++g_eax;
    player_sub(g_eax,RDR_CAPACITY);
    rdr_store(address,g_eax);
    if (g_eax==RDR_CAPACITY) rdr_store(address,0);
}
static void rdr_submit_pending(uint32_t top) {
    g_ecx=rdr_word(RDR_FREE);
    while (g_ecx) {
        uint32_t next=rdr_word(g_ecx+PC_READ_NEXT);
        rdr_store(RDR_FREE,next);
        rdr_store(g_ecx+PC_READ_NEXT,0);
        g_eax=rdr_word(RDR_PENDING_TAIL);
        rdr_store(rdr_slot(RDR_PENDING,g_eax),g_ecx);
        rdr_advance_local(RDR_PENDING_TAIL);
        g_ecx=rdr_word(RDR_FREE);
    }
    g_ecx=rdr_word(RDR_PENDING_HEAD);
    uint32_t first=rdr_word(rdr_slot(RDR_PENDING,g_ecx));
    player_sub(first,0);
    if (first && !rdr_nonzero(rdr_byte(RDR_BUSY)))
        rdr_call(top,0x416aed,FC_ENTRY(fc_guest_readerschedule),NULL,0);
}
/* Preserve the distinct exit registers and final comparison if a tape
   limit interrupts us before the next ready slot is polled. */
static void rdr_deliver_one(void) {
    rdr_store(rdr_slot(RDR_READY,g_eax),0);
    rdr_advance_local(RDR_READY_HEAD);
    rdr_store(g_edx+PC_READ_NEXT,0);
    rdr_append(RDR_OUTPUT);
    player_sub(0,0);
}
static void rdr_drain_ready(void) {
#ifdef FC_DESKTOP_PLAYER
    unsigned limit=fc_load_limit(),delivered=0;
    if (!limit) return;
#endif
    for (;;) {
        g_eax=rdr_word(RDR_READY_HEAD);
        g_edx=rdr_word(rdr_slot(RDR_READY,g_eax));
        player_sub(g_edx,0);
        if (!g_edx) break;
#ifdef FC_DESKTOP_PLAYER
        ++delivered;
#endif
        rdr_deliver_one();
#ifdef FC_DESKTOP_PLAYER
        if (rdr_delivery_limit(delivered,limit)) break;
#endif
    }
#ifdef FC_DESKTOP_PLAYER
    if (delivered) fc_load_taken(delivered);
#endif
}
void fc_guest_readerpump(void) {
    uint32_t sp=g_esp;
    g_eax=fc_frame_low8(g_eax,rdr_byte(RDR_STOP));
    MEM32(sp-4)=g_ebx;
    g_esp=sp-4;
    g_ebx=0;
    if (!rdr_nonzero(g_eax)) rdr_submit_pending(sp-4);
    /* 416af2. The diagnostic wait is after submission and before testing
       the low byte, even on a submit-only visit. */
    if (rdr_nonzero(MEM8(sp+4))) rdr_drain_ready();
    g_eax=rdr_word(RDR_OUTPUT);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Unlike the main-thread pump, this path reloads the cursor after
   publishing it. A shutdown can make OWNER negative before scheduling. */
static int rdr_can_schedule(void) {
    g_eax=rdr_word(RDR_PENDING_HEAD);
    g_ecx=0;
    g_eax=rdr_word(rdr_slot(RDR_PENDING,g_eax));
    player_sub(g_eax,0);
    if (!g_eax || rdr_nonzero(rdr_byte(RDR_STOP))) return 0;
    uint32_t owner=rdr_word(RDR_OWNER);
    player_sub(owner,0);
    return rdr_enabled(owner);
}
void fc_guest_readerschedule(void) {
    uint32_t sp=g_esp;
    if (rdr_can_schedule()) {
        uint32_t head=rdr_word(RDR_PENDING_HEAD);
        rdr_store(rdr_slot(RDR_PENDING,head),0);
        rdr_store(RDR_PENDING_HEAD,rdr_word(RDR_PENDING_HEAD)+1);
        if (rdr_word(RDR_PENDING_HEAD)==RDR_CAPACITY) rdr_store(RDR_PENDING_HEAD,0);
        uint32_t saved=rdr_word(RDR_POSITION);
        rdr_store(RDR_INFLIGHT,g_eax);
        uint32_t buffer=rdr_word(RDR_INFLIGHT);
        player_add(g_eax,PC_READ_PAYLOAD);
        uint32_t payload=g_eax+PC_READ_PAYLOAD;
        rdr_store(buffer+PC_READ_POSITION,saved);
        g_ecx=rdr_word(RDR_POSITION);
        g_edx=rdr_word(RDR_SIZE);
        g_eax=rdr_word(RDR_OWNER);
        rdr_store8(RDR_BUSY,1);
        RDR_CALL(sp,0x416be5,FC_ENTRY(fc_guest_readersignal),g_eax,payload,g_edx,g_ecx,RDR_COMPLETE_PC);
    }
    g_esp=sp+4;
}

/* Keep the worker frame live at each observation. The size load precedes
   publication of the calculated endpoint to EBX, even if it wraps. */
static uint32_t rdr_live_size(uint32_t next) {
    g_ebp=rdr_word(RDR_FILE_SIZE);
    g_ebx=next;
    return g_ebp;
}
static uint32_t rdr_live_phase(void) { return rdr_word(RDR_PHASE); }
static uint32_t rdr_live_resource(void) { return rdr_word(RDR_LOOP); }
static uint8_t rdr_live_seen(void) {
    g_eax=rdr_byte(RDR_SEEN);
    return (uint8_t)g_eax;
}
static const FcReaderSession rdr_live={
    rdr_live_size,rdr_live_phase,rdr_live_resource,rdr_live_seen
};

static FcReadAction rdr_check_completion(uint32_t sp) {
    g_esi=MEM32(sp+4);
    uint32_t expected=rdr_word(RDR_SIZE);
    g_eax=rdr_status(expected,g_esi,expected==g_esi?MEM32(sp+8):0);
    g_ebx=rdr_word(RDR_INFLIGHT);
    g_ecx=rdr_word(RDR_POSITION);
    g_edx=1;
    uint32_t saved=rdr_word(g_ebx+PC_READ_POSITION);
    FcReadResult result=rdr_completion(&rdr_live,g_ecx,saved,g_esi,g_eax);
    if (result.action==FC_READ_PROMOTE) {
        rdr_store(RDR_PHASE,1);
        rdr_store8(RDR_STOP,1);
    } else if (result.action==FC_READ_FINISH) {
        rdr_store8(RDR_STOP,1);
        rdr_store(RDR_RANGE,0);
    }
    g_eax=result.status;
    return result.action;
}
static void rdr_recycle_current(uint32_t top,uint32_t site) {
    g_edx=rdr_word(RDR_INFLIGHT);
    RDR_CALL(top,site,FC_ENTRY(fc_guest_readerrecycle),g_edx);
}
static void rdr_advance_position(void) {
    uint32_t limited=rdr_word(RDR_RANGE);
    g_ecx+=g_esi;
    rdr_store(RDR_POSITION,g_ecx);
    if (limited && g_ecx==rdr_word(RDR_END)) {
        rdr_store(RDR_RANGE,0);
        rdr_store8(RDR_STOP,1);
    }
}
/* A repeated loop marker is discarded. The first is delivered like
   other data. A disabled loop leaves the marker state untouched. */
static int rdr_discard_marker(uint32_t top) {
    g_eax=rdr_word(RDR_INFLIGHT);
    g_ebx=fc_frame_low8(g_ebx,0);
    g_ecx=rdr_word(g_eax+PC_READ_PAYLOAD)==RDR_RVWS;
    g_eax=g_ecx;
    FcReadMarker marker=rdr_marker(&rdr_live,g_ecx);
    if (marker==FC_READ_DATA) return 0;
    if (marker==FC_READ_FIRST_MARKER) {
        rdr_store8(RDR_SEEN,1);
        return 0;
    }
    rdr_byte_test(g_eax);
    rdr_store8(RDR_STOP,1);
    g_ebx=fc_frame_low8(g_ebx,1);
    rdr_recycle_current(top,0x416cda);
    return 1;
}
static void rdr_publish_ready(void) {
    uint32_t tail=rdr_word(RDR_READY_TAIL);
    rdr_store(rdr_slot(RDR_READY,tail),rdr_word(RDR_INFLIGHT));
    g_ecx=rdr_word(RDR_READY_TAIL)+1;
    rdr_store(RDR_READY_TAIL,g_ecx);
    g_eax=rdr_word(RDR_READY_TAIL);
    if (g_eax==RDR_CAPACITY) rdr_store(RDR_READY_TAIL,0);
}
void fc_guest_readercomplete(void) {
    const uint32_t sp=g_esp,top=sp-16;
    g_eax=rdr_word(RDR_OWNER);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(top)=g_edi;
    g_esp=top;
    g_edi=0;
    player_sub(g_eax,0);
    if (!rdr_enabled(g_eax)) {
        /* Quiescing. Do not follow, clear or recycle the old pointer. */
        rdr_store8(RDR_BUSY,0);
    } else {
        if (rdr_check_completion(sp)==FC_READ_RECYCLE) {
            player_sub(g_eax,0);
            rdr_recycle_current(top,0x416d26);
        } else {
            rdr_advance_position();
            if (!rdr_discard_marker(top)) rdr_publish_ready();
        }
        /* The original frees the busy flag before it tries to resubmit.
           The next helper rechecks owner. Nothing here guarantees a join. */
        g_eax=fc_frame_low8(g_eax,rdr_byte(RDR_STOP));
        rdr_store(RDR_INFLIGHT,0);
        rdr_byte_test(g_eax);
        rdr_store8(RDR_BUSY,0);
        if (!(uint8_t)g_eax) rdr_call(top,0x416d44,FC_ENTRY(fc_guest_readerschedule),NULL,0);
    }
    g_edi=MEM32(top);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}
