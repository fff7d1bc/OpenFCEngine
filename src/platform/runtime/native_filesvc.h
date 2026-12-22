#ifndef FC_NATIVE_FILESVC_H
#define FC_NATIVE_FILESVC_H
#include "math/native_integer.h"

/* The local PC runtime keeps 32 file handles per page and 36 bytes per
   descriptor. The page calculation also occurs after unlocking a seek. */
enum {
    FC_FD_SLOTS=32, FC_FD_SLOT_WORDS=9, FC_FD_BYTES=4*FC_FD_SLOT_WORDS,
    FC_FD_PAGE_BYTES=FC_FD_BYTES*FC_FD_SLOTS, FC_FD_MAX=2048,
    FC_STREAM_BYTES=32, FC_STATIC_STREAMS=20,
    FC_FD_OPEN=1, FC_FD_EOF=2, FC_FD_CRLF=4, FC_FD_PIPE=8,
    FC_FD_PRIVATE=16, FC_FD_APPEND=32, FC_FD_DEVICE=64, FC_FD_TEXT=128, FC_FD_LOOKAHEAD_EMPTY=10,
    FC_IO_READ=1, FC_IO_WRITE=2, FC_IO_UNBUFFERED=4, FC_IO_OWN=8,
    FC_IO_EOF=16, FC_IO_ERROR=32, FC_IO_STRING=64, FC_IO_UPDATE=128,
    FC_IO_USER=256, FC_IO_CUSTOM=1024, FC_IO_TEMP=4096, FC_IO_CTRLZ=8192, FC_IO_COMMIT=0x4000,
    FC_IO_DEFAULT=4096, FC_IO_SMALL=512,
    FC_EBADF=9, FC_EINVAL=22, FC_ENOMEM=8, FC_EACCES=13
};

static inline uint32_t fc_fd_page(uint32_t fd) {
    return fc_asr32(fd,5);
}
static inline uint32_t fc_fd_slot(uint32_t fd) {
    return fd&(FC_FD_SLOTS-1);
}
static inline uint32_t fc_fd_slot_words(uint32_t fd) {
    return fc_fd_slot(fd)*FC_FD_SLOT_WORDS;
}
static inline uint32_t fc_fd_slot_bytes(uint32_t fd) {
    return fc_fd_slot(fd)*FC_FD_BYTES;
}

/* Index-based locks and shutdown compare signed stream indices. The
   pointer-based lock instead checks both ends of the static table. */
static inline int fc_stream_static_index(uint32_t index) {
    return (index>>31) || index<FC_STATIC_STREAMS;
}

/* The descriptor-open path compares the entire OS result. Standard
   handles pass only the low byte. Keep those policies distinct. */
static inline uint32_t fc_fd_kind(uint32_t type) {
    switch (type) {
    case 2: return FC_FD_DEVICE;
    case 3: return FC_FD_PIPE;
    default: return 0;
    }
}

/* Explicit table entries have priority over the two ranges. */
static inline uint32_t fc_file_error_fallback(uint32_t code) {
    if (code-19u<=36-19) return FC_EACCES;
    if (code-188u<=202-188) return FC_ENOMEM;
    return FC_EINVAL;
}

static inline uint32_t fc_file_byte(uint32_t dest,uint32_t value) {
    return (dest&0xffffff00u)|(value&255);
}
/* STORAGE also counts the inline scratch bytes for unbuffered I/O.
   Bulk output uses only BUFFERED. Bulk input will consume either. */
enum {
    FC_IO_BUFFERED=FC_IO_OWN|FC_IO_USER,
    FC_IO_STORAGE=FC_IO_BUFFERED|FC_IO_UNBUFFERED,
    FC_IO_MODES=FC_IO_READ|FC_IO_WRITE|FC_IO_UPDATE
};

static inline int fc_file_default_buffer(uint32_t flags) {
    return (flags&(FC_IO_OWN|FC_IO_CUSTOM))==FC_IO_OWN;
}
static inline uint64_t fc_file_position(uint32_t lo,uint32_t hi) {
    return (uint64_t)hi<<32|lo;
}
static inline uint32_t fc_file_low(uint64_t position) {
    return (uint32_t)position;
}
static inline uint32_t fc_file_high(uint64_t position) {
    return (uint32_t)(position>>32);
}

/* Text input compacts CRLF in place. A CR at the end of the current
   block requires a separate read before choosing the lookahead action. */
typedef enum { FC_TEXT_BYTE, FC_TEXT_END, FC_TEXT_CR, FC_TEXT_BOUNDARY } FcTextInput;
static inline FcTextInput fc_file_text_input(uint8_t byte,int has_next) {
    if (byte==26) return FC_TEXT_END;
    if (byte!='\r') return FC_TEXT_BYTE;
    return has_next?FC_TEXT_CR:FC_TEXT_BOUNDARY;
}

/* An LF just past the physical read limit is left for the next read
   unless that would deliver an empty logical block. Pipes cannot rewind. */
enum FcFileLookahead {
    FC_FILE_LF, FC_FILE_SAVE_BYTE, FC_FILE_REWIND_LF, FC_FILE_REWIND_OTHER
};
static inline enum FcFileLookahead fc_file_lookahead(uint32_t status,unsigned byte,int empty) {
    if (status&(FC_FD_PIPE|FC_FD_DEVICE))
        return byte=='\n'?FC_FILE_LF:FC_FILE_SAVE_BYTE;
    if (byte!='\n') return FC_FILE_REWIND_OTHER;
    return empty?FC_FILE_LF:FC_FILE_REWIND_LF;
}

/* The output stage checks capacity after each source byte. A final LF
   may use byte 1025. Source and destination are live, so emit inserted
   CRs individually and in order, even when the buffers overlap. */
enum { FC_TEXT_BLOCK=1024, FC_TEXT_MAX=FC_TEXT_BLOCK+1 };
typedef struct {
    void *context;
    uint8_t (*take)(void *);
    void (*put)(void *,uint32_t offset,uint8_t byte,int inserted);
} FcTextOutput;

static inline uint32_t fc_file_text_stage(const FcTextOutput *out,uint32_t remaining) {
    uint32_t n=0;
    while (remaining && n<FC_TEXT_BLOCK) {
        uint8_t byte=out->take(out->context);
        if (byte=='\n') out->put(out->context,n++,'\r',1);
        out->put(out->context,n++,byte,0);
        --remaining;
    }
    return n;
}

/* Once any bytes were submitted successfully, deduct all staged CRs,
   including those from a later short or failed write. This can wrap. */
static inline uint32_t fc_file_text_written(uint32_t physical,uint32_t inserted) {
    return physical-inserted;
}

/* Reading from an inactive or string stream fails quietly. A writer
   sets the error bit instead. On the way back to writing, a reader
   must have hit EOF. Both read-to-write paths first clear LEFT. */
typedef enum {
    FC_STREAM_DENIED, FC_STREAM_READY, FC_STREAM_READING,
    FC_STREAM_WRITING, FC_STREAM_AFTER_EOF
} FcStreamAccess;

static inline FcStreamAccess fc_file_begin_read(uint32_t flags) {
    if (!(flags&FC_IO_MODES) || (flags&FC_IO_STRING)) return FC_STREAM_DENIED;
    return flags&FC_IO_WRITE?FC_STREAM_WRITING:FC_STREAM_READY;
}
static inline FcStreamAccess fc_file_begin_write(uint32_t flags) {
    if (!(flags&(FC_IO_WRITE|FC_IO_UPDATE)) || (flags&FC_IO_STRING)) return FC_STREAM_DENIED;
    if (!(flags&FC_IO_READ)) return FC_STREAM_READY;
    return flags&FC_IO_EOF?FC_STREAM_AFTER_EOF:FC_STREAM_READING;
}

/* Once a write has returned, recheck the stream's current flags.
   Only a complete flush of an update stream clears its direction. */
typedef enum { FC_FLUSH_KEEP, FC_FLUSH_CLEAR_WRITE, FC_FLUSH_ERROR } FcFileFlush;
static inline FcFileFlush fc_file_flush(uint32_t requested,uint32_t written,uint32_t flags) {
    if (written!=requested) return FC_FLUSH_ERROR;
    return flags&FC_IO_UPDATE?FC_FLUSH_CLEAR_WRITE:FC_FLUSH_KEEP;
}

/* Plan the next nonempty item transfer. Buffered input includes inline
   scratch bytes. Buffered output excludes them. The caller must not
   inspect the available count until the corresponding flags allow it. */
typedef struct {
    uint32_t buffered_bytes;
    int direct;
} FcFileTransfer;

static inline FcFileTransfer fc_file_transfer(uint32_t remaining,uint32_t block,
                                              uint32_t available) {
    if (available)
        return (FcFileTransfer){remaining<available?remaining:available,0};
    return (FcFileTransfer){0,remaining>=block};
}

/* Compute the request only after any required output flush. A zero
   block size requests the full remainder. */
static inline uint32_t fc_file_request(uint32_t remaining,uint32_t block) {
    return block?remaining-remaining%block:remaining;
}

/* A positive short read continues. Only a zero or an error stops the
   item loop. On output, count short writes before reporting failure. */
static inline uint32_t fc_file_read_stop(uint32_t received) {
    if (!received) return FC_IO_EOF;
    return received==UINT32_MAX?FC_IO_ERROR:0;
}
typedef enum { FC_OUTPUT_FAILED, FC_OUTPUT_SHORT, FC_OUTPUT_FULL } FcFileOutput;
static inline FcFileOutput fc_file_output(uint32_t requested,uint32_t written) {
    if (written==UINT32_MAX) return FC_OUTPUT_FAILED;
    return written<requested?FC_OUTPUT_SHORT:FC_OUTPUT_FULL;
}

/* The unit is nonzero for partial transfers. Keep the trailing byte
   count separately even though the public result counts whole items. */
typedef struct { uint32_t whole,partial; } FcFileItems;
static inline FcFileItems fc_file_items(uint32_t bytes,uint32_t unit) {
    return (FcFileItems){bytes/unit,bytes%unit};
}
#endif
