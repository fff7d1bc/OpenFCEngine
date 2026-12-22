#ifndef FC_REWRITE_DISPLAYINIT_H
#define FC_REWRITE_DISPLAYINIT_H
#include <stdint.h>

void fc_guest_displayrelease(void);
void fc_guest_displaygdi(void);
void fc_guest_displaycaps(void);
void fc_guest_displayfill(void);
void fc_guest_displaybind(void);
void fc_guest_modeavailable(void);
void fc_guest_modeclear(void);
void fc_guest_modematch(void);
void fc_guest_modehighest(void);
void fc_guest_displaybars(void);
void fc_guest_modeselect(void);
void fc_guest_displaysetup(void);
void fc_guest_displaybuffers(void);
void fc_guest_moderecord(void);
void fc_guest_desktoplimit(void);
void fc_guest_resume_displaysetup_0(void);
void fc_guest_resume_displaysetup_1(void);
void fc_guest_resume_displaysetup_2(void);

#endif
