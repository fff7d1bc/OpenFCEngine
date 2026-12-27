#ifndef FC_NATIVE_READERSVC_H
#define FC_NATIVE_READERSVC_H
#include <stdint.h>
#include <assert.h>

/* Decisions common to streaming, setup and mission transitions. The
   original EOF comparison tests unsigned 32-bit equality. */
enum { RDR_CAPACITY=4, RDR_SHORT=5, RDR_STALE=0xdead, RDR_RVWS=0x53575652 };
/* A node is always on exactly one of the free, pending, ready, output
   and held lists. A zero slot is empty, including after a cursor wraps. */
typedef struct {
    uint32_t nodes[RDR_CAPACITY];
    unsigned head,tail;
} FcReadQueue;

static inline void rdr_push(FcReadQueue *queue,uint32_t node) {
    assert(node && !queue->nodes[queue->tail]);
    queue->nodes[queue->tail]=node;
    queue->tail=(queue->tail+1)%RDR_CAPACITY;
}

static inline uint32_t rdr_pop(FcReadQueue *queue) {
    uint32_t node=queue->nodes[queue->head];
    if (node) {
        queue->nodes[queue->head]=0;
        queue->head=(queue->head+1)%RDR_CAPACITY;
    }
    return node;
}

static inline unsigned rdr_count(const FcReadQueue *queue) {
    if (queue->head>=RDR_CAPACITY) return RDR_CAPACITY+1;
    unsigned n=0;
    while (n<RDR_CAPACITY && queue->nodes[(queue->head+n)%RDR_CAPACITY]) ++n;
    return n;
}
static inline uint32_t rdr_status(uint32_t requested,uint32_t count,uint32_t status) {
    return requested==count ? status : RDR_SHORT;
}
static inline int rdr_shared_end(uint32_t phase,uint32_t status) {
    return phase==0 && status==0;
}
/* A seek can supersede an outstanding read. Check the current position
   before consulting the archive length and the phase at exact EOF. */
typedef struct {
    uint32_t (*file_size)(uint32_t next_position);
    uint32_t (*phase)(void);
    uint32_t (*resource)(void);
    uint8_t (*seen)(void);
} FcReaderSession;

typedef enum {
    FC_READ_RECYCLE, FC_READ_ADVANCE, FC_READ_PROMOTE, FC_READ_FINISH
} FcReadAction;

typedef struct {
    FcReadAction action;
    uint32_t status;
} FcReadResult;

static inline FcReadResult rdr_completion(const FcReaderSession *live,
                                         uint32_t position,uint32_t saved_position,
                                         uint32_t bytes,uint32_t status) {
    if (position!=saved_position) return (FcReadResult){FC_READ_RECYCLE,RDR_STALE};
    uint32_t next=position+bytes;
    if (next!=live->file_size(next))
        return (FcReadResult){status?FC_READ_RECYCLE:FC_READ_ADVANCE,status};

    /* The final short block and even an exact-end error are accepted.
       A clean first pass alone promotes phase and retains the range. */
    if (rdr_shared_end(live->phase(),status)) return (FcReadResult){FC_READ_PROMOTE,0};
    return (FcReadResult){FC_READ_FINISH,0};
}

typedef enum { FC_READ_DATA, FC_READ_FIRST_MARKER, FC_READ_REPEAT_MARKER } FcReadMarker;
static inline FcReadMarker rdr_marker(const FcReaderSession *live,int is_marker) {
    if (!is_marker || live->resource()==UINT32_MAX) return FC_READ_DATA;
    return live->seen()?FC_READ_REPEAT_MARKER:FC_READ_FIRST_MARKER;
}

static inline int rdr_delivery_limit(unsigned delivered,unsigned limit) {
    /* Four allows the entire ready queue to drain. */
    return limit<RDR_CAPACITY && delivered==limit;
}
#endif
