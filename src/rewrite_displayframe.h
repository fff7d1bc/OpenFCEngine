#ifndef FC_REWRITE_DISPLAYFRAME_H
#define FC_REWRITE_DISPLAYFRAME_H
#include <stdint.h>

void fc_guest_clientbounds(void);
void fc_guest_clientupdate(void);
void fc_guest_registerwindow(void);
void fc_guest_createwindow(void);
void fc_guest_openwindow(void);
void fc_guest_displayclose(void);
void fc_guest_lockback(void);
void fc_guest_unlockback(void);
void fc_guest_lockfront(void);
void fc_guest_unlockfront(void);
void fc_guest_presentframe(void);
void fc_guest_copyframe(void);
void fc_guest_fillback(void);
void fc_guest_textureupload(void);
void fc_guest_cursorshow(void);
void fc_guest_cursorhide(void);
void fc_guest_cursorstate(void);
void fc_guest_resume_clientupdate_0(void);
void fc_guest_resume_presentframe_0(void);

#endif
