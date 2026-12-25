/* A spawn point accepts requests and later makes attempts. The mission's
   actor factory decides which attempts actually create anything. */
#include "gameplay/missions/native_spawns.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint16_t live, limit, remaining, flags;
    uint16_t time, period;
    unsigned queued, periodic;
} Point;

static uint16_t read_field(void *context, FcSpawnField field) {
    Point *p = context;
    switch (field) {
    case FC_SPAWN_LIMIT: return p->limit;
    case FC_SPAWN_LIVE: return p->live;
    case FC_SPAWN_REMAINING: return p->remaining;
    case FC_SPAWN_TIME: return p->time;
    case FC_SPAWN_PERIOD: return p->period;
    case FC_SPAWN_LOW_FLAGS: return p->flags & 255;
    case FC_SPAWN_FLAGS:
    case FC_SPAWN_FIRST_QUEUE:
    case FC_SPAWN_SECOND_QUEUE: return p->flags;
    default: assert(0); return 0;
    }
}

static void write_field(void *context, FcSpawnField field, uint16_t value) {
    Point *p = context;
    switch (field) {
    case FC_SPAWN_FLAGS: p->flags = value; break;
    case FC_SPAWN_LOW_FLAGS: p->flags = (p->flags & 0xff00) | (value & 255); break;
    case FC_SPAWN_TIME: p->time = value; break;
    default: assert(0);
    }
}

static void attempt(void *context, FcSpawnSource source, uint16_t left,
                    uint16_t period, uint16_t time) {
    Point *p = context;
    if (source == FC_PERIODIC) {
        assert(left == 1 && period == p->period && time == UINT16_MAX);
        assert(p->time == period - 1);
        ++p->periodic;
        return;
    }
    assert(source == (p->queued ? FC_QUEUE_SECOND : FC_QUEUE_FIRST));
    assert(left == 1 && period == 0 && time == 0);
    ++p->queued;
}

/* Hell's Gate enables objective turrets. This invented point starts
   inhibited and has five units left on its old countdown. */
static void enable_point(void) {
    Point p = {.limit=1, .remaining=2, .flags=1, .time=5, .period=8};
    FcSpawnRecord record = {&p, read_field, write_field, attempt};
    assert(FC_SPAWN_SET_ENABLED == 70);
    fc_spawn_update(&record, 6);
    assert(p.time == 5 && !p.periodic);
    FcSpawnAdmission change = fc_spawn_apply(&record, FC_SPAWN_SET_ENABLED, 1);
    assert(change.status == FC_SPAWN_ENABLE && p.time == 0 && !p.flags);
    fc_spawn_update(&record, 0);
    assert(!p.queued && !p.periodic);
    printf("After enable, timer %u -> %u attempts\n", (unsigned)p.time, p.periodic);
    fc_spawn_update(&record, 1);
    assert(!p.queued && p.periodic == 1 && p.time == 7);
    printf("One unit later -> %u periodic attempt, timer %u\n", p.periodic, (unsigned)p.time);
    change = fc_spawn_apply(&record, FC_SPAWN_SET_ENABLED, 1);
    assert(change.status == FC_SPAWN_UNCHANGED && p.time == 7);
    fc_spawn_update(&record, 7);
    assert(p.periodic == 1 && p.time == 0);
    fc_spawn_update(&record, 1);
    assert(p.periodic == 2 && p.time == 7);
}

static void queued_orders(void) {
    Point p = {.live=1, .limit=1, .remaining=10};
    FcSpawnRecord record = {&p, read_field, write_field, attempt};
    FcSpawnAdmission request = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 1);
    assert(request.status == FC_SPAWN_FULL && !p.flags);
    p.live = p.remaining = 0;
    request = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 1);
    assert(request.status == FC_SPAWN_EXHAUSTED && !p.flags);

    p.remaining = 10;
    request = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 1);
    assert(request.status == FC_SPAWN_QUEUED && p.flags == 0x100);
    request = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 0);
    assert(request.status == FC_SPAWN_QUEUED && p.flags == 0x1100);
    assert(!p.queued && !p.periodic && !p.live);

    /* A different actor filled the last slot between request and service. */
    p.live = 1;
    fc_spawn_update(&record, 1);
    assert(p.queued == 2 && !p.periodic && !p.flags);
    fc_spawn_update(&record, 1);
    assert(p.queued == 2 && !p.periodic && !p.flags);
    printf("Point filled after two orders -> %u queued attempts\n", p.queued);
}

static void inhibit_keeps_queue(void) {
    Point p = {.limit=1, .remaining=1, .period=8};
    FcSpawnRecord record = {&p, read_field, write_field, attempt};
    assert(FC_SPAWN_REQUEST == 71);
    FcSpawnAdmission request = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 1);
    assert(request.status == FC_SPAWN_QUEUED);
    FcSpawnAdmission change = fc_spawn_apply(&record, FC_SPAWN_SET_ENABLED, 0);
    assert(change.status == FC_SPAWN_INHIBIT && p.flags == 0x101);
    fc_spawn_update(&record, 1);
    assert(p.queued == 1 && !p.periodic && p.flags == 1 && !p.time);
}

static void packed_counts(void) {
    Point p = {.limit=1, .remaining=1};
    FcSpawnRecord record = {&p, read_field, write_field, attempt};
    /* Incrementing 15 in the first queue sets the low bit of the
       second, even if it was already set. Preserve the low flags. */
    for (unsigned second=0; second<=1; ++second) {
        p.flags = (second<<12) | 0x0f05;
        FcSpawnAdmission a = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 1);
        assert(a.status == FC_SPAWN_QUEUED && a.queue == FC_QUEUE_FIRST && a.increment == 16);
        assert(a.packed == 0x1005 && p.flags == 0x1005);
    }
    /* The second queue can spill beyond the stored 16 bits. */
    p.flags = 0xf105;
    FcSpawnAdmission a = fc_spawn_apply(&record, FC_SPAWN_REQUEST, 0);
    assert(a.status == FC_SPAWN_QUEUED && a.queue == FC_QUEUE_SECOND);
    assert(a.increment == 16 && a.packed == 0x10105 && p.flags == 0x0105);
}

static void change_queues(void *context, FcSpawnSource source, uint16_t left,
                          uint16_t period, uint16_t time) {
    Point *p = context;
    assert(p->queued < 3 && !period && !time);
    assert(source == (p->queued < 2 ? FC_QUEUE_FIRST : FC_QUEUE_SECOND));
    assert(left == (p->queued ? 1 : 2));
    if (!p->queued) p->flags = 0x1001;
    ++p->queued;
}

static void queue_snapshots(void) {
    /* The first attempt clears the first queue and adds a second-queue
       request. Finish both original attempts before reading queue two. */
    Point p = {.flags=0x0201};
    FcSpawnRecord record = {&p, read_field, write_field, change_queues};
    fc_spawn_update(&record, 1);
    assert(p.queued == 3 && p.flags == 1);
}

typedef struct {
    uint32_t keys[3];
    unsigned selected, admitted_mask, finished;
    FcSpawnRegistry *change;
} Scan;

static uint32_t select_slot(void *context, uint32_t index) {
    Scan *s = context;
    assert(index < 3 && s->selected == index && s->finished == index);
    ++s->selected;
    return s->keys[index];
}

static void admit(void *context) {
    Scan *s = context;
    assert(s->selected == s->finished + 1);
    unsigned bit = 1u << s->finished;
    assert(!(s->admitted_mask & bit));
    s->admitted_mask |= bit;
    if (s->change && s->selected == 1) {
        s->keys[1] = 8;
        s->change->count = 1;
    }
}

static void finish(void *context, uint32_t remaining) {
    Scan *s = context;
    assert(s->selected == s->finished + 1 && remaining == 3 - s->selected);
    ++s->finished;
}

static void registry(void) {
    Scan scan = {.keys={7,8,8}};
    FcSpawnRegistry list = {.context=&scan, .count=3, .select=select_slot,
                            .admit=admit, .finish=finish};
    /* A matching ID ends the walk immediately. A group can admit both. */
    fc_spawn_visit(&list, FC_LOOKUP_ID, 8);
    assert(scan.selected == 2 && scan.admitted_mask == 2 && scan.finished == 1);
    scan = (Scan){.keys={7,8,8}};
    fc_spawn_visit(&list, FC_LOOKUP_GROUP, 8);
    assert(scan.selected == 3 && scan.admitted_mask == 6 && scan.finished == 3);

    /* The first admission changes the next key and shrinks the list.
       This pass sees the new key but keeps the original length. */
    scan = (Scan){.keys={8,7,8}, .change=&list};
    fc_spawn_visit(&list, FC_LOOKUP_GROUP, 8);
    assert(scan.selected == 3 && scan.admitted_mask == 7 && scan.finished == 3);
    assert(list.count == 1);
    scan = (Scan){0};
    list.count = UINT32_MAX;
    fc_spawn_visit(&list, FC_LOOKUP_GROUP, 0);
    assert(!scan.selected);

    /* Service uses the argument as elapsed time. All three slots here
       deliberately reference one countdown. */
    Point p = {.limit=1, .remaining=1, .time=9};
    list.count = 3;
    list.record = (FcSpawnRecord){&p, read_field, write_field, attempt};
    fc_spawn_visit(&list, FC_SERVICE_ALL, 2);
    assert(!scan.admitted_mask && scan.finished == 3 && p.time == 3);
}

int main(void) {
    enable_point();
    queued_orders();
    inhibit_keeps_queue();
    packed_counts();
    queue_snapshots();
    registry();
    return 0;
}
