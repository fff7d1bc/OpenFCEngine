#ifndef FC_INSTALL_SETTINGS_H
#define FC_INSTALL_SETTINGS_H

#include <stddef.h>
#include <stdint.h>

void fc_install_reset(void);
void fc_install_restore_audio(uint8_t effects, uint8_t music);

#ifndef FC_DESKTOP_PLAYER
/* These settings live for one launch. The profile owns persistent desktop
   preferences. A menu close can also remember the movie level in memory. */
typedef struct {
    uint8_t effects, music, movie;
} FcInstallLevels;

typedef struct {
    uint32_t resolution, software;
    uint8_t coloring_off, fullscreen, debug_text, processor;
    uint8_t player[16];
} FcInstallPreferences;

typedef struct {
    FcInstallLevels levels;
    FcInstallPreferences preferences;
    int recovering, player_saved;
} FcInstallSettings;

FcInstallSettings fc_install_settings(void);
void fc_install_save_levels(FcInstallLevels levels);
void fc_install_save_preferences(FcInstallPreferences preferences);
void fc_install_set_recovery(int recovering);

typedef enum {
    FC_PATH_GAME,
    FC_PATH_MISSIONS,
    FC_PATH_MOVIES,
    FC_PATH_MEDIA_MISSIONS,
    FC_PATH_MEDIA_VIDEO
} FcInstallDirectory;

/* A null name requests the directory. Return zero without modifying the
   destination if the directory is unknown or the path would not fit. */
int fc_install_path(char *dest,size_t capacity,FcInstallDirectory directory,const char *name);

#endif
#endif
