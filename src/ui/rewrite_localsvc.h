#ifndef FC_REWRITE_LOCALSVC_H
#define FC_REWRITE_LOCALSVC_H
#include <stdint.h>

void fc_guest_hassession(void);
void fc_guest_sessionready(void);
void fc_guest_leavesession(void);
void fc_guest_sessionbit(void);
void fc_guest_sessionlocked(void);
void fc_guest_markready(void);
void fc_guest_clearready(void);
void fc_guest_sendready(void);
void fc_guest_sendsetup(void);
void fc_guest_locksession(void);
void fc_guest_session_clock_60hz(void);
void fc_guest_closesession(void);
void fc_guest_sessionwait(void);
void fc_guest_drainnotices(void);
void fc_guest_sessionnotice(void);
void fc_guest_resume_sessionnotice_0(void);
void fc_guest_resume_sessionnotice_1(void);
void fc_guest_sessionhost(void);
void fc_guest_initsession(void);
void fc_guest_resetsession(void);
void fc_guest_postnotice(void);

#endif
