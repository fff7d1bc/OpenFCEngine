#ifndef FC_DESKTOP_PATHS_H
#define FC_DESKTOP_PATHS_H
#ifndef _WIN32
#include <stddef.h>

/* Resolve the actual launched program, including a symlink launch. The
   viewer starts a second copy of this same binary for isolated playback. */
int fc_executable_path(char *dest,size_t capacity);
#endif
#endif
