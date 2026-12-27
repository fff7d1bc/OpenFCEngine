#ifndef FC_REWRITE_CONFIGSVC_H
#define FC_REWRITE_CONFIGSVC_H
#include "install_settings.h"

void fc_config_load_preferences(void);
void fc_config_load_bindings(void);
void fc_config_save_preferences(void);
uint32_t fc_config_data_path(FcInstallDirectory directory,uint32_t name);

void fc_config_reset_progress(int restore_audio);
uint32_t fc_config_mission_path(uint32_t name);

#endif
