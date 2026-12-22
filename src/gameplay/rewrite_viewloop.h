#ifndef FC_REWRITE_VIEWLOOP_H
#define FC_REWRITE_VIEWLOOP_H
#include <stdint.h>

void fc_guest_triggerexit(void);
void fc_guest_flashrange(void);
void fc_guest_panmap(void);
void fc_guest_singleview(void);
void fc_guest_viewfade(void);
void fc_guest_flashrect(void);
void fc_guest_splitview(void);
void fc_guest_pausemenu(void);
void fc_guest_framefinish(void);
void fc_guest_resume_pausemenu_0(void);
void fc_guest_resume_pausemenu_1(void);

#endif
