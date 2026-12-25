/* Mission spawn descriptors. A registry has a fixed length for one pass,
 * but each slot is resolved when visited. A callback can change the next
 * slot, the active descriptor's fields or its outstanding requests. */
#ifndef FC_NATIVE_SPAWNS_H
#define FC_NATIVE_SPAWNS_H
#include <stdint.h>

/* Mission script methods. Paying for an order updates the session queues.
   A request here is a separate step, subject to the spawn point's limits. */
enum { FC_SPAWN_SET_ENABLED=0x46, FC_SPAWN_REQUEST=0x47 };

typedef enum {
    FC_SPAWN_LIMIT, FC_SPAWN_LIVE, FC_SPAWN_REMAINING,
    FC_SPAWN_TIME, FC_SPAWN_PERIOD, FC_SPAWN_FLAGS, FC_SPAWN_LOW_FLAGS,
    FC_SPAWN_FIRST_QUEUE, FC_SPAWN_SECOND_QUEUE
} FcSpawnField;
typedef enum { FC_QUEUE_FIRST, FC_QUEUE_SECOND, FC_PERIODIC } FcSpawnSource;

/* The two request counts live in the high byte of the point's flags.
   A zero payload (including a PA Dreadnought request) selects the second.
   Periodic attempts have no queue. */
enum { FC_QUEUE_FIRST_SHIFT=8, FC_QUEUE_SECOND_SHIFT=12, FC_QUEUE_MASK=15 };

typedef struct {
    void *context;
    uint16_t (*read)(void *ctx,FcSpawnField field);
    void (*write)(void *ctx,FcSpawnField field,uint16_t value);
    void (*attempt)(void *ctx,FcSpawnSource source,uint16_t left,uint16_t period,uint16_t time);
} FcSpawnRecord;

typedef enum {
    FC_SPAWN_UNKNOWN, FC_SPAWN_INHIBIT, FC_SPAWN_UNCHANGED, FC_SPAWN_ENABLE,
    FC_SPAWN_FULL, FC_SPAWN_EXHAUSTED, FC_SPAWN_QUEUED
} FcSpawnStatus;
typedef struct {
    FcSpawnStatus status;
    uint16_t live,limit,flags;
    FcSpawnSource queue; /* valid for FC_SPAWN_QUEUED */
    uint32_t increment,packed;
} FcSpawnAdmission;

/* Lookup by ID stops on the first match, before finish. Group lookup
   visits every match. Service treats the argument as elapsed time and
   updates every point, regardless of its key. */
typedef enum { FC_LOOKUP_ID, FC_LOOKUP_GROUP, FC_SERVICE_ALL } FcSpawnSelection;
typedef struct {
    void *context;
    uint32_t count;
    uint32_t (*select)(void *ctx,uint32_t index);
    void (*admit)(void *ctx);
    void (*finish)(void *ctx,uint32_t remaining);
    FcSpawnRecord record;
} FcSpawnRegistry;

FcSpawnAdmission fc_spawn_apply(const FcSpawnRecord *record,uint32_t method,uint32_t value);
void fc_spawn_update(const FcSpawnRecord *record,uint16_t elapsed);
void fc_spawn_visit(const FcSpawnRegistry *list,FcSpawnSelection which,uint32_t argument);
#endif
