#ifndef FC_REWRITE_DISPLAYDRV_H
#define FC_REWRITE_DISPLAYDRV_H
#include <stdint.h>

void fc_guest_presentclear(void);
void fc_guest_presentonly(void);
void fc_guest_patternbank(void);
void fc_guest_restorebanks(void);
void fc_guest_displaypause(void);
void fc_guest_displayresume(void);
void fc_guest_desktopsetup(void);

#endif
