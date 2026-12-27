#include "install_settings.h"
#include <string.h>

/* C: maps to the installation. The installed player also uses the working
   directory for media. Preserve the separator added after each root. */
int fc_install_path(char *dest,size_t capacity,FcInstallDirectory directory,const char *name) {
    const char *prefix;
    switch (directory) {
    case FC_PATH_GAME:           prefix="C:\\\\"; break;
    case FC_PATH_MISSIONS:       prefix="C:\\\\Missions\\"; break;
    case FC_PATH_MOVIES:         prefix="C:\\\\Movies\\"; break;
    case FC_PATH_MEDIA_MISSIONS: prefix=".\\\\FCopLAPD\\Missions\\"; break;
    case FC_PATH_MEDIA_VIDEO:    prefix=".\\\\Video\\"; break;
    default: return 0;
    }
    const size_t base=strlen(prefix);
    if (!dest || capacity<=base) return 0;
    if (!name) name="";
    size_t n=0;
    while (n<capacity-base && name[n]) ++n;
    if (n==capacity-base) return 0;
    /* A caller can use the previous result as the new name. */
    memmove(dest+base,name,n+1);
    memcpy(dest,prefix,base);
    return 1;
}

static FcInstallSettings settings;

void fc_install_reset(void) {
    settings=(FcInstallSettings){
        .levels={63,63,63},
        .preferences.resolution=4
    };
}

const FcInstallSettings *fc_install_settings(void) {
    return &settings;
}

void fc_install_restore_audio(uint8_t effects,uint8_t music) {
    settings.levels.effects=effects;
    settings.levels.music=music;
}

void fc_install_save_levels(FcInstallLevels levels) {
    settings.levels=levels;
}

void fc_install_save_preferences(FcInstallPreferences preferences) {
    settings.preferences=preferences;
    settings.player_saved=1;
}

void fc_install_set_recovery(int recovering) {
    settings.recovering=recovering;
}
