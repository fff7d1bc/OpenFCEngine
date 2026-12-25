#ifndef FC_WINDOW_MODE_H
#define FC_WINDOW_MODE_H
#include "ui/profile.h"
void fc_window_init(fc_profile_store *store,int mode,int height,int aspect);
void fc_window_read_only(void);
void fc_window_keep_for_original(void);
void fc_window_set(int mode,int height,int aspect);
void fc_window_shortcut(void);
void fc_window_close(void);
int fc_window_close_requested(void);
int fc_window_mode(void);
const char *fc_window_name(int mode);
#endif
