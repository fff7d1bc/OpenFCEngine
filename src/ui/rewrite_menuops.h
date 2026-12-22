#ifndef FC_REWRITE_MENUOPS_H
#define FC_REWRITE_MENUOPS_H
#include <stdint.h>

void fc_guest_missionresult(void);
void fc_guest_loadingcard(void);
void fc_guest_nextstage(void);
void fc_guest_selectedmission(void);
void fc_guest_menuatlas(void);
void fc_guest_menuinit(void);
void fc_guest_menuidle(void);
void fc_guest_menuclose(void);
void fc_guest_menurelease(void);
void fc_guest_redrawmenu(void);
void fc_guest_drawpanel(void);
void fc_guest_menuaction(void);
void fc_guest_launchmission(void);
void fc_guest_scanpanel(void);
void fc_guest_pressbutton(void);
void fc_guest_dispatchmenu(void);
void fc_guest_menumouse(void);
void fc_guest_frontend(void);
void fc_guest_refreshmenu(void);
void fc_guest_repaintpanel(void);
void fc_guest_consume_pending_weapon_rows(void);
void fc_guest_drawprogress(void);
void fc_guest_setprogress(void);
void fc_guest_resume_menuaction_0(void);
void fc_guest_resume_refreshmenu_0(void);

#endif
