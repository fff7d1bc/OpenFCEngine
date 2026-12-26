#ifndef FC_FRONTEND_H
#define FC_FRONTEND_H
#include "panel.h"
void fc_register_ui(int automated, int (*input)(void),const char *logs);
int fc_dialog_bound(void);
void fc_video_start(int probe,const char *logs);
void fc_display_restore(void);
void fc_display_close(void);
int fc_frontend_key(int scancode,int down,SDL_Keymod modifiers);
int fc_gameplay_uses_f8(int split);
int fc_frontend_setup(void);
void fc_preferences_return_to_menu(void);
/* Called at the end of live visits only, never by replay playback. */
void fc_frontend_flush_camera(void);
const char *fc_district_label(int campaign,unsigned slot);
int fc_frontend_replay_target(int loaded,int finished,int *x,int *y);
void fc_frontend_blur(void);
int fc_leave_mission(void);
int fc_record_policy(void);
void fc_record_configure(int policy);
void fc_record_answer(int yes);
int fc_record_status(void);
void fc_record_bookmark(void);
int fc_assist_command(unsigned id);
int fc_assisted_progress(void);
void fc_help_requested(int campaign);
#endif
