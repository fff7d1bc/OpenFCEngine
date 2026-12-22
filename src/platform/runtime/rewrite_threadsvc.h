#ifndef FC_REWRITE_THREADSVC_H
#define FC_REWRITE_THREADSVC_H
#include <stdint.h>

void fc_guest_threadstart(void);
void fc_guest_threadfinish(void);
void fc_guest_threadrand(void);
void fc_guest_threadboot(void);
void fc_guest_threaddefaults(void);
void fc_guest_threadstate(void);
void fc_guest_threadcleanup(void);

#endif
