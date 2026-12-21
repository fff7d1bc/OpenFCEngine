#ifndef FC_REWRITE_SEHSVC_H
#define FC_REWRITE_SEHSVC_H
#include <stdint.h>

void fc_guest_globalunwind(void);
void fc_guest_collisionunwind(void);
void fc_guest_scopeunwind(void);
void fc_guest_recordtransfer(void);
void fc_guest_scopehandler(void);
void fc_guest_signalfilter(void);
void fc_guest_signallookup(void);
void fc_guest_unwindtail(void);
void fc_guest_resume_globalunwind_0(void);
void fc_guest_resume_scopehandler_0(void);
void fc_guest_resume_scopehandler_1(void);

#endif
