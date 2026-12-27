#ifndef FC_GAME_FILES_H
#define FC_GAME_FILES_H

#include <stdio.h>

/* Resolve PC data under the selected game directory. A component with
   multiple case-insensitive matches is ambiguous (-1), never a hit (1). */
enum { FC_GAME_PATH_CAPACITY=1024 };
int fc_game_file_path(const char *requested,char *path,size_t capacity);
int fc_game_movie_path(const char *requested,char *path,size_t capacity);
FILE *fc_game_open(const char *requested);
void fc_game_close(FILE *file);
int fc_game_exists(const char *requested);
unsigned fc_game_files_open(void);

/* Called only on a successful open, with the canonical archive name. */
void fc_visit_archive(const char *name);

#endif
