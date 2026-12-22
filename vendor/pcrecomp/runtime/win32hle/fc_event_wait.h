/* Included once by the Windows event service, under the guest machine
   lock. Use a distinct identity for every allocation. Guest handles and
   even heap addresses may be reused while a waiter is asleep. */
#ifndef FC_EVENT_WAIT_H
#define FC_EVENT_WAIT_H
typedef struct { int manual, signaled; uint64_t id; } hevent;
static uint64_t event_id;

static void close_event(void *event) {
    free(event);
    winport_event_notify();
}

static uint64_t event_identity(uint32_t handle) {
    const hevent *event=hle_handle_obj(handle,HLE_H_EVENT);
    return event?event->id:0;
}

/* The asset reader waits for work. The startup worker waits for one of
   two events. Leave mixed objects, wait-all, and host overrides alone. */
typedef struct { uint64_t ids[2]; } FcEventWait;
static int watch_events(FcEventWait *wait,int n,const uint32_t *handles,int all) {
    if (all || hle_wait_hook || n<1 || n>2) return 0;
    for (int i=0;i<n;++i) {
        wait->ids[i]=event_identity(handles[i]);
        if (!wait->ids[i]) return 0;
    }
    return 1;
}

static void park_for_event(uint32_t timeout_ms) {
    uint64_t ticket=winport_event_ticket();
    hle_block_begin();
    winport_event_wait(ticket,timeout_ms);
    hle_block_end();
}
#endif
