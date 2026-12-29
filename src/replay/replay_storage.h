#ifndef FC_REPLAY_STORAGE_H
#define FC_REPLAY_STORAGE_H
#include <stdint.h>
#include <wchar.h>

/* Pinned directory entries shared by the OS file services and the Rust replay library. */
enum { FC_REPLAY_LIMIT=512, REPLAY_BYTES=256*1024*1024 };

/* Snapshot only. Never transfer a pointer or open handle to the viewer.
   mode is 0 for PA and 1 for Crime War, slot is zero based. */
typedef struct {
    wchar_t file[256];
    char date[20], archive[16], sha[65], exe[65];
    uint64_t size, modified, file_id, directory_id;
    uint32_t volume;
    unsigned legacy, saved, status, mode, slot, players, level, custom, assisted, has_carry, ticks;
} fc_replay_entry;

/* Allocate this table once on the heap or in static storage. */
typedef struct {
    unsigned count, omitted, errors;
    fc_replay_entry entries[FC_REPLAY_LIMIT];
} fc_replay_catalog;

enum { FC_DELETE_FAILED, FC_DELETE_DONE, FC_DELETE_LEDGER_ERROR };

/* REFRESH means publication succeeded but reopening did not. */
enum { FC_SAVE_FAILED, FC_SAVE_DONE, FC_SAVE_REFRESH };

#endif
