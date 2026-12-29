#ifndef FC_GAME_FILES_H
#define FC_GAME_FILES_H

#include <stdio.h>

/* Resolve PC data under the selected game directory. A component with
   multiple case-insensitive matches is ambiguous (-1), never a hit (1). */
int fc_resolve_game_path(const char *file,char *path,size_t capacity);
FILE *fc_game_fdopen(int fd);

#ifndef FC_DESKTOP_PLAYER
/* Standalone callers also exercise the Rust file owner. */
enum { FC_GAME_PATH_CAPACITY=1024 };
int fc_game_file_path(const char *requested,char *path,size_t capacity);
unsigned fc_game_files_open(void);
#endif

#endif
