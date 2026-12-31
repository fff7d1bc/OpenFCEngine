#ifndef FC_REPLAY_STORAGE_H
#define FC_REPLAY_STORAGE_H
#include <stdint.h>
#include <wchar.h>

enum { REPLAY_BYTES=256*1024*1024 };

/* Native directory snapshot. Each subsequent open must verify the exact
   file and parent identities. No pointer or handle survives the scan. */
typedef struct {
    wchar_t file[256];
    char date[20];
    uint64_t size, modified, file_id, directory_id;
    uint32_t volume, legacy;
} fc_replay_file;
_Static_assert(sizeof(fc_replay_file)==(sizeof(wchar_t)==2?576:1088),"replay file snapshot");

enum { FC_DELETE_FAILED, FC_DELETE_DONE, FC_DELETE_LEDGER_ERROR };

/* REFRESH means publication succeeded but reopening did not. */
enum { FC_SAVE_FAILED, FC_SAVE_DONE, FC_SAVE_REFRESH };

#endif
