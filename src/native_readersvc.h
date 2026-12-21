#ifndef FC_NATIVE_READERSVC_H
#define FC_NATIVE_READERSVC_H
#include <stdint.h>

/* Decisions common to streaming, setup and mission transitions. The
   original comparisons use unsigned 32-bit words except for the negative
   owner check. EOF here means equality, not crossing an endpoint. */
enum { RDR_CAPACITY=4, RDR_SHORT=5, RDR_STALE=0xdead, RDR_RVWS=0x53575652 };
static inline int rdr_enabled(uint32_t owner) { return owner<0x80000000u; }
static inline uint32_t rdr_slot(uint32_t base,uint32_t index) {
    return base+index*4;
}
static inline uint32_t rdr_status(uint32_t requested,uint32_t count,uint32_t status) {
    return requested==count ? status : RDR_SHORT;
}
static inline int rdr_shared_end(uint32_t phase,uint32_t status) {
    return phase==0 && status==0;
}
/* These are live observations, not a snapshot. Retirement can race a
   completion. A stale position must not query the file length. A block
   that misses the exact endpoint must not query the parser phase. */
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
    /* At four, continue the ordinary polling path. A new node can arrive
       in a vacated slot while the current batch is being drained. */
    return limit<RDR_CAPACITY && delivered==limit;
}
static inline uint32_t rdr_wrapped_size(uint32_t size) {
    return size+4u;
}
#endif
