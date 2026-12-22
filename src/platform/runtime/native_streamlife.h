#ifndef FC_NATIVE_STREAMLIFE_H
#define FC_NATIVE_STREAMLIFE_H
#include "native_filesvc.h"

enum { SL_DEFAULT_COUNT=512 };
static inline uint32_t sl_stream_count(uint32_t requested) {
    if (!requested) return SL_DEFAULT_COUNT;
    return fc_stream_static_index(requested)?FC_STATIC_STREAMS:requested;
}
static inline uint32_t sl_inherit_count(uint32_t requested) {
    /* Negative signed counts are preserved locally. The loop skips them. */
    return (requested>>31) || requested<FC_FD_MAX?requested:FC_FD_MAX;
}
static inline uint32_t sl_kind(uint32_t type) {
    return fc_fd_kind((uint8_t)type);
}
static inline uint32_t sl_std_handle_id(uint32_t index) {
    return (uint32_t)-10-index;
}

/* The caller has already checked for the invalid handle before reading
   any flag byte. Inherited pipes bypass the OS file type query. */
typedef enum { SL_SKIP_HANDLE, SL_COPY_HANDLE, SL_QUERY_TYPE } SlHandle;
static inline SlHandle sl_inherit_action(uint32_t flags) {
    if (!(flags&FC_FD_OPEN)) return SL_SKIP_HANDLE;
    return flags&FC_FD_PIPE?SL_COPY_HANDLE:SL_QUERY_TYPE;
}

/* Mode one counts successes on all active streams. Mode zero flushes
   writers only and reports any failure. A slot can go inactive between
   inspection and acquiring its lock, so decide from the new flags. */
typedef enum {
    SL_INACTIVE, SL_COUNT_SUCCESS, SL_CHECK_WRITER, SL_SKIP_READER, SL_BAD_MODE
} SlFlush;
static inline SlFlush sl_flush_action(uint32_t mode,uint32_t current_flags) {
    if (!(current_flags&FC_IO_MODES)) return SL_INACTIVE;
    if (mode==1) return SL_COUNT_SUCCESS;
    if (mode) return SL_BAD_MODE;
    return current_flags&FC_IO_WRITE?SL_CHECK_WRITER:SL_SKIP_READER;
}

/* The temporary console buffers remain cached. Releasing one detaches
   caller-owned storage but keeps the stream in write mode. Apply both
   transitions to the live flags after allocation or flush. */
static inline uint32_t sl_attach_flags(uint32_t flags) {
    return flags|FC_IO_TEMP|FC_IO_USER|FC_IO_WRITE;
}
static inline uint32_t sl_detach_flags(uint32_t flags) {
    return flags&~(uint32_t)(FC_IO_TEMP|FC_IO_USER);
}
#endif
