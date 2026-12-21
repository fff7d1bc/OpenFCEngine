#ifndef FC_REWRITE_FILE_LAYOUT_H
#define FC_REWRITE_FILE_LAYOUT_H
#include "native_filesvc.h"

/* PC file service state. Streams are indexed by pointer. A separate
   paged table owns numeric descriptors. Both tables can change under
   guest calls, so each reload remains at the original call boundary. */
enum {
    PC_STREAM_STATIC=0x495408, PC_STREAM_OUT=PC_STREAM_STATIC+FC_STREAM_BYTES,
    PC_STREAM_ERR=PC_STREAM_OUT+FC_STREAM_BYTES,
    PC_STREAM_TABLE=0x512fc4, PC_STREAM_COUNT=0x513fe0,
    PC_STREAM_ATTEMPTS=0x4cd6a8,
    PC_FD_PAGES=0x512ec0, PC_FD_LIMIT=0x512fc0, PC_FD_NONE=0x4958b8,
    PC_FILE_GET_TYPE=0x514554, PC_FILE_LAST_ERROR=0x5145f0
};

/* Stream fields are 32-bit words. LEFT is bytes available to read or
   space left to write. CAPACITY is bytes. Some callers inspect just
   the low flag byte. AUX is freed only after a successful close. */
enum {
    PC_STREAM_CURSOR=0, PC_STREAM_LEFT=4, PC_STREAM_BUFFER=8, PC_STREAM_FLAGS=12,
    PC_STREAM_FD=16, PC_STREAM_SCRATCH=20, PC_STREAM_CAPACITY=24, PC_STREAM_AUX=28,
    PC_STREAM_FIRST_LOCK=28, PC_STREAM_LOCK=FC_STREAM_BYTES,
    PC_STREAM_HEAP_BYTES=PC_STREAM_LOCK+24
};

/* Open descriptor handle and lock generation are 32-bit. FLAGS and
   LOOKAHEAD each occupy one byte, followed by two untouched bytes. */
enum {
    PC_FD_HANDLE=0, PC_FD_FLAGS=4, PC_FD_LOOKAHEAD=5,
    PC_FD_LOCK_GENERATION=8, PC_FD_LOCK=12
};
#endif
