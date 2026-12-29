#ifndef FC_PROFILE_STORE_H
#define FC_PROFILE_STORE_H
#include <stdint.h>

/* File service boundary shared with the Rust profile store. */
#define FC_PROFILE_PATH_BYTES 4096u

typedef enum fc_profile_status {
    FC_PROFILE_OK = 0,
    FC_PROFILE_EMPTY,
    FC_PROFILE_CORRUPT,
    FC_PROFILE_UNSUPPORTED,
    FC_PROFILE_IO,
    FC_PROFILE_INVALID,
    FC_PROFILE_EXISTS,
    FC_PROFILE_PARTIAL
} fc_profile_status;

typedef struct fc_profile_store {
    char directory[FC_PROFILE_PATH_BYTES]; /* absolute UTF-8, executable-local */
    uint32_t initialized;
    unsigned unrecovered; /* settings to reconcile on the next full Save */
} fc_profile_store;

#endif
