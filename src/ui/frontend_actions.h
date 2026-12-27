#ifndef FC_FRONTEND_ACTIONS_H
#define FC_FRONTEND_ACTIONS_H

enum FcPrompt { FC_START_OVER, FC_QUIT_GAME };
enum FcNotice { FC_MISSING_MISSION, FC_DISPLAY_FAILED, FC_3D_FAILED, FC_LOADED, FC_SAVED };
/* Only interactive confirmation can replace the current progress.
   Automated visits must still be able to quit. */
static inline int fc_prompt_accepted(enum FcPrompt prompt,int automated,int selection) {
    return automated ? prompt==FC_QUIT_GAME : selection==0;
}
int fc_confirm_action(enum FcPrompt prompt);
void fc_explain(enum FcNotice reason);
void fc_edit_preferences(void);
void fc_network_notice(int host);
int fc_progress_slots(int load);

#endif
