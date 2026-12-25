#include "native_spawns.h"

static int at_capacity(uint16_t live,uint16_t limit) {
    return (live ^ 0x8000u)>=(limit ^ 0x8000u);
}

FcSpawnAdmission fc_spawn_apply(const FcSpawnRecord *record,uint32_t method,uint32_t value) {
    void *ctx=record->context;
    FcSpawnAdmission a={0};
    if (method==FC_SPAWN_SET_ENABLED) {
        if (!value) {
            a.status=FC_SPAWN_INHIBIT;
            a.flags=record->read(ctx,FC_SPAWN_LOW_FLAGS);
            record->write(ctx,FC_SPAWN_LOW_FLAGS,a.flags|1);
        } else {
            a.flags=record->read(ctx,FC_SPAWN_FLAGS);
            a.status=FC_SPAWN_UNCHANGED;
            if (a.flags&1) {
                a.status=FC_SPAWN_ENABLE;
                record->write(ctx,FC_SPAWN_TIME,0);
                record->write(ctx,FC_SPAWN_FLAGS,a.flags&0xfffe);
            }
        }
        return a;
    }
    if (method!=FC_SPAWN_REQUEST) return a;

    a.live=record->read(ctx,FC_SPAWN_LIVE);
    a.limit=record->read(ctx,FC_SPAWN_LIMIT);
    if (at_capacity(a.live,a.limit)) a.status=FC_SPAWN_FULL;
    else if (!record->read(ctx,FC_SPAWN_REMAINING)) a.status=FC_SPAWN_EXHAUSTED;
    else {
        /* Increment only the selected queue. At 15 the first one can
         * spill a bit into the second. Preserve the full result until
         * publication. Clamping or adding to the entire word differs. */
        a.status=FC_SPAWN_QUEUED;
        a.flags=record->read(ctx,FC_SPAWN_FLAGS);
        a.queue=value?FC_QUEUE_FIRST:FC_QUEUE_SECOND;
        unsigned shift=a.queue==FC_QUEUE_FIRST?FC_QUEUE_FIRST_SHIFT:FC_QUEUE_SECOND_SHIFT;
        a.increment=1u+((a.flags>>shift)&FC_QUEUE_MASK);
        a.packed=(a.flags&~(FC_QUEUE_MASK<<shift))|(a.increment<<shift);
        record->write(ctx,FC_SPAWN_FLAGS,(uint16_t)a.packed);
    }
    return a;
}

static void service_queue(const FcSpawnRecord *r,FcSpawnSource source,unsigned shift,FcSpawnField field) {
    unsigned n=(r->read(r->context,field)>>shift)&FC_QUEUE_MASK;
    for (;n;n--) r->attempt(r->context,source,n,0,0);
}

void fc_spawn_update(const FcSpawnRecord *r,uint16_t elapsed) {
    void *ctx=r->context;
    /* Each queue snapshots its own length. The first can change the
     * second. A queued attempt is serviced even if the periodic route
     * is inhibited or the last attempt filled the remaining capacity. */
    service_queue(r,FC_QUEUE_FIRST,FC_QUEUE_FIRST_SHIFT,FC_SPAWN_FIRST_QUEUE);
    service_queue(r,FC_QUEUE_SECOND,FC_QUEUE_SECOND_SHIFT,FC_SPAWN_SECOND_QUEUE);
    uint16_t live=r->read(ctx,FC_SPAWN_LIVE);
    uint16_t flags=r->read(ctx,FC_SPAWN_FLAGS);
    r->write(ctx,FC_SPAWN_FLAGS,flags&255);
    uint16_t limit=r->read(ctx,FC_SPAWN_LIMIT);
    flags=r->read(ctx,FC_SPAWN_FLAGS);
    if (at_capacity(live,limit) || !r->read(ctx,FC_SPAWN_REMAINING) || (flags&1)) return;

    uint16_t due=r->read(ctx,FC_SPAWN_TIME)-elapsed;
    r->write(ctx,FC_SPAWN_TIME,due);
    due=r->read(ctx,FC_SPAWN_TIME);
    if (due&0x8000) {
        uint16_t period=r->read(ctx,FC_SPAWN_PERIOD);
        r->write(ctx,FC_SPAWN_TIME,(uint16_t)(period+due));
        r->attempt(ctx,FC_PERIODIC,1,period,due);
    }
}

void fc_spawn_visit(const FcSpawnRegistry *list,FcSpawnSelection which,uint32_t argument) {
    uint32_t count=list->count;
    if (count>INT32_MAX) return;
    for (uint32_t i=0;i<count;i++) {
        uint32_t key=list->select(list->context,i);
        if (which==FC_SERVICE_ALL) fc_spawn_update(&list->record,(uint16_t)argument);
        else if (key==argument) {
            list->admit(list->context);
            if (which==FC_LOOKUP_ID) break;
        }
        list->finish(list->context,count-i-1);
    }
}
