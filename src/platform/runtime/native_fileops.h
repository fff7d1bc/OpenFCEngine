#ifndef FC_NATIVE_FILEOPS_H
#define FC_NATIVE_FILEOPS_H
#include "native_filesvc.h"

/* A mode string sets two different sets of flags. The open request
   controls the file handle. The stream retains buffering and commit
   policy after that request has returned. Both are 32-bit words. */
enum {
    FC_OPEN_WRITE=1, FC_OPEN_UPDATE=2, FC_OPEN_ACCESS=3,
    FC_OPEN_APPEND=8, FC_OPEN_RANDOM=0x10, FC_OPEN_SEQUENTIAL=0x20,
    FC_OPEN_DELETE=0x40, FC_OPEN_PRIVATE=0x80,
    FC_OPEN_CREATE=0x100, FC_OPEN_TRUNCATE=0x200, FC_OPEN_EXCLUSIVE=0x400,
    FC_OPEN_DISPOSITION=FC_OPEN_CREATE|FC_OPEN_TRUNCATE|FC_OPEN_EXCLUSIVE,
    FC_OPEN_SHORT_LIVED=0x1000, FC_OPEN_TEXT=0x4000, FC_OPEN_BINARY=0x8000,
    FC_OPEN_ENCODING=FC_OPEN_TEXT|FC_OPEN_BINARY
};

typedef struct {
    uint32_t open,stream;
    /* Preserve complete words when resuming an existing scan. */
    uint32_t commit_seen,hint_seen,scanning;
} FcFileMode;

typedef enum {
    FC_MODE_UPDATE, FC_MODE_BINARY, FC_MODE_TEXT, FC_MODE_COMMIT, FC_MODE_NO_COMMIT,
    FC_MODE_SEQUENTIAL, FC_MODE_RANDOM, FC_MODE_SHORT_LIVED, FC_MODE_DELETE,
    FC_MODE_STOP, FC_MODE_SKIP
} FcFileOption;

/* Mode letters are case-sensitive. Preserve the parser slot as well as
   the operation, since the former survives in EBX across the open call. */
typedef struct { FcFileOption option; unsigned slot; } FcFileSuffix;
static inline FcFileSuffix fc_file_suffix(unsigned ch) {
    switch (ch) {
    case '+': return (FcFileSuffix){FC_MODE_UPDATE,0};
    case 'D': return (FcFileSuffix){FC_MODE_DELETE,1};
    case 'R': return (FcFileSuffix){FC_MODE_RANDOM,2};
    case 'S': return (FcFileSuffix){FC_MODE_SEQUENTIAL,3};
    case 'T': return (FcFileSuffix){FC_MODE_SHORT_LIVED,4};
    case 'b': return (FcFileSuffix){FC_MODE_BINARY,5};
    case 'c': return (FcFileSuffix){FC_MODE_COMMIT,6};
    case 'n': return (FcFileSuffix){FC_MODE_NO_COMMIT,7};
    case 't': return (FcFileSuffix){FC_MODE_TEXT,8};
    default:  return (FcFileSuffix){FC_MODE_STOP,9};
    }
}

/* The CRT deny flags become the Win32 access allowed to another handle. */
enum { FC_SHARE_READ=1, FC_SHARE_WRITE=2, FC_SHARE_INVALID=4 };
static inline unsigned fc_file_share(uint32_t deny) {
    switch (deny) {
    case 0x10: return 0;
    case 0x20: return FC_SHARE_READ;
    case 0x30: return FC_SHARE_WRITE;
    case 0x40: return FC_SHARE_READ|FC_SHARE_WRITE;
    default:   return FC_SHARE_INVALID;
    }
}

static inline FcFileMode fc_file_mode(unsigned first,uint32_t defaults) {
    FcFileMode mode={.stream=defaults};
    switch (first) {
    case 'a':
        mode.open=FC_OPEN_WRITE|FC_OPEN_CREATE|FC_OPEN_APPEND;
        mode.stream|=FC_IO_WRITE;
        break;
    case 'w':
        mode.open=FC_OPEN_WRITE|FC_OPEN_CREATE|FC_OPEN_TRUNCATE;
        mode.stream|=FC_IO_WRITE;
        break;
    case 'r':
        mode.stream|=FC_IO_READ;
        break;
    default:
        return mode;
    }
    mode.scanning=1;
    return mode;
}

/* The first suffix in each group wins. A duplicate terminates scanning
   but keeps the valid prefix. The caller still fetches one more byte. */
static inline void fc_file_option(FcFileMode *mode,FcFileOption option) {
    switch (option) {
    case FC_MODE_UPDATE:
        if (mode->open&FC_OPEN_UPDATE) break;
        mode->open=(mode->open&~(uint32_t)FC_OPEN_WRITE)|FC_OPEN_UPDATE;
        mode->stream=(mode->stream&~(uint32_t)(FC_IO_READ|FC_IO_WRITE))|FC_IO_UPDATE;
        return;
    case FC_MODE_BINARY:
    case FC_MODE_TEXT:
        if (mode->open&FC_OPEN_ENCODING) break;
        mode->open|=option==FC_MODE_BINARY?FC_OPEN_BINARY:FC_OPEN_TEXT;
        return;
    case FC_MODE_COMMIT:
    case FC_MODE_NO_COMMIT:
        if (mode->commit_seen) break;
        mode->commit_seen=1;
        if (option==FC_MODE_COMMIT) mode->stream|=FC_IO_COMMIT;
        else mode->stream&=~(uint32_t)FC_IO_COMMIT;
        return;
    case FC_MODE_SEQUENTIAL:
    case FC_MODE_RANDOM:
        if (mode->hint_seen) break;
        mode->hint_seen=1;
        mode->open|=option==FC_MODE_SEQUENTIAL?FC_OPEN_SEQUENTIAL:FC_OPEN_RANDOM;
        return;
    case FC_MODE_SHORT_LIVED:
    case FC_MODE_DELETE: {
        uint32_t bit=option==FC_MODE_SHORT_LIVED?FC_OPEN_SHORT_LIVED:FC_OPEN_DELETE;
        if (mode->open&bit) break;
        mode->open|=bit;
        return;
    }
    case FC_MODE_SKIP: return;
    case FC_MODE_STOP: break;
    }
    mode->scanning=0;
}

/* The lower-level open entry is also called directly, including with
   flag combinations a mode string cannot produce. */
static inline uint8_t fc_file_initial_flags(uint32_t flags,uint32_t default_mode) {
    uint8_t status=flags&FC_OPEN_PRIVATE ? FC_FD_PRIVATE : 0;
    if (!(flags&FC_OPEN_BINARY) && ((flags&FC_OPEN_TEXT) || default_mode!=FC_OPEN_BINARY))
        status|=FC_FD_TEXT;
    return status;
}

static inline uint32_t fc_file_access(uint32_t flags) {
    switch (flags&FC_OPEN_ACCESS) {
    case 0: return 0x80000000u;
    case FC_OPEN_WRITE: return 0x40000000u;
    case FC_OPEN_UPDATE: return 0xc0000000u;
    default: return 0;
    }
}

typedef enum {
    FC_CREATE_NEW=1, FC_CREATE_ALWAYS=2, FC_OPEN_EXISTING=3,
    FC_OPEN_ALWAYS=4, FC_TRUNCATE_EXISTING=5
} FcFileDisposition;

static inline FcFileDisposition fc_file_disposition(uint32_t flags) {
    if (flags&FC_OPEN_CREATE) {
        if (flags&FC_OPEN_EXCLUSIVE) return FC_CREATE_NEW;
        return flags&FC_OPEN_TRUNCATE?FC_CREATE_ALWAYS:FC_OPEN_ALWAYS;
    }
    return flags&FC_OPEN_TRUNCATE?FC_TRUNCATE_EXISTING:FC_OPEN_EXISTING;
}

enum {
    FC_FILE_WRITABLE=0x80, FC_FILE_DELETE_ACCESS=0x10000,
    FC_ATTR_READ_ONLY=1, FC_ATTR_NORMAL=0x80, FC_ATTR_TEMPORARY=0x100,
    FC_ATTR_DELETE_ON_CLOSE=0x4000000, FC_ATTR_SEQUENTIAL=0x8000000,
    FC_ATTR_RANDOM=0x10000000
};

static inline uint32_t fc_file_attributes(uint32_t flags,uint32_t permissions) {
    uint32_t attributes=FC_ATTR_NORMAL;
    if ((flags&FC_OPEN_CREATE) && !(permissions&FC_FILE_WRITABLE)) attributes=FC_ATTR_READ_ONLY;
    if (flags&FC_OPEN_DELETE) attributes|=FC_ATTR_DELETE_ON_CLOSE;
    if (flags&FC_OPEN_SHORT_LIVED) attributes|=FC_ATTR_TEMPORARY;
    if (flags&FC_OPEN_SEQUENTIAL) attributes|=FC_ATTR_SEQUENTIAL;
    else if (flags&FC_OPEN_RANDOM) attributes|=FC_ATTR_RANDOM;
    return attributes;
}
#endif
