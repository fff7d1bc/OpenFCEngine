#ifndef FC_INSTALLED_MOVIE_H
#define FC_INSTALLED_MOVIE_H
#include "platform/game_files.h"
#include "ui/install_settings.h"

#define FC_CRIME_RULES_MOVIE "cwrules.mpg"
#define FC_ASSAULT_RULES_MOVIE "multibrf.mpg"

/* Prefer the game installation, then the original Video directory.
   Retain the PC path limit for each probe independently. */
static inline int fc_installed_movie(const char *name,char *resolved,size_t capacity) {
    if (!name || !*name) return 0;
    char request[264];
    if (fc_install_path(request,sizeof request,FC_PATH_MOVIES,name) &&
        fc_game_movie_path(request,resolved,capacity)) return 1;
    return fc_install_path(request,sizeof request,FC_PATH_MEDIA_VIDEO,name) &&
           fc_game_movie_path(request,resolved,capacity);
}

static inline int fc_movie_panel(unsigned width,unsigned height) {
    return width==512 && height==288;
}
#endif
