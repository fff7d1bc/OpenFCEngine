#ifndef FC_REWRITE_MEDIAOPS_H
#define FC_REWRITE_MEDIAOPS_H
#include <stdint.h>

void fc_guest_imageat(void);
void fc_guest_blitimage(void);
void fc_guest_speechmatchescurrent(void);
void fc_guest_interruptspeech(void);
void fc_guest_interruptunlessheld(void);
void fc_guest_deletegdiobjects(void);
void fc_guest_resetmissionarena(void);

#endif
