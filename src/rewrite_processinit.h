#ifndef FC_REWRITE_PROCESSINIT_H
#define FC_REWRITE_PROCESSINIT_H
#include <stdint.h>

void fc_guest_crtboot(void);
void fc_guest_processexit(void);
void fc_guest_quickexit(void);
void fc_guest_exitdispatch(void);
void fc_guest_crtcallbacks(void);
void fc_guest_workerentry(void);
void fc_guest_workerfilter(void);
void fc_guest_workerabort(void);
void fc_guest_resume_workerentry_0(void);
void fc_guest_processentry(void);
void fc_guest_resume_processentry_0(void);
void fc_guest_processfilter(void);
void fc_guest_processabort(void);
void fc_guest_resume_processentry_1(void);
void fc_guest_resume_processentry_2(void);

#endif
