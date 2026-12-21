/* Current descriptor mode is a single flag in a 36-byte slot. Preserve
   all other flags, including any EOF or append bit left by the caller. */
#ifndef FC_NATIVE_FILESIZE_H
#define FC_NATIVE_FILESIZE_H
#include "native_filesvc.h"
#include <stdint.h>

enum { FSZ_TEXT=0x4000, FSZ_BINARY=0x8000, FSZ_PAGE=4096, FSZ_LOCAL=FSZ_PAGE+4 };
enum FszChange { FSZ_NO_CHANGE, FSZ_EXTEND, FSZ_TRUNCATE };

static inline uint32_t fsz_previous_mode(uint32_t flags) {
    return flags&FC_FD_TEXT?FSZ_TEXT:FSZ_BINARY;
}
static inline uint32_t fsz_changed_flags(uint32_t flags,uint32_t mode) {
    if (mode==FSZ_BINARY) return flags&~(unsigned)FC_FD_TEXT;
    if (mode==FSZ_TEXT) return flags|FC_FD_TEXT;
    return flags;
}
static inline enum FszChange fsz_change(uint32_t delta) {
    /* The signed decision follows the 32-bit subtraction, including wrap. */
    return !delta?FSZ_NO_CHANGE:delta>>31?FSZ_TRUNCATE:FSZ_EXTEND;
}
static inline uint32_t fsz_chunk(uint32_t remaining) {
    return remaining<FSZ_PAGE?remaining:FSZ_PAGE;
}
#endif
