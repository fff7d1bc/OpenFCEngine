#ifndef FC_REWRITE_LINKSTATE_H
#define FC_REWRITE_LINKSTATE_H
#include <stdint.h>

void fc_guest_framebegin(void);
void fc_guest_framepose(void);
void fc_guest_triggerstart(void);
void fc_guest_retireactor(void);
void fc_guest_coordbase(void);
void fc_guest_actorremains(void);
#endif
